// android_auto - an Android Auto head unit on the MMI: a stock phone with
// the Android Auto app, plugged into the car's USB port, streams its
// projected screen to us.
//
//   phone (Android Auto)  --USB, AOA bulk-->  aoa_host  -->  session
//                                                            --> native (DM642)
//
// The phone's 800x480 H.264 goes to the screen as it comes, through the
// DM642 with the unit's video path set for 800 in RAM while the video runs
// (native.h, common/v800/native800.h). Guidance and system sounds play on
// the car's speakers and the car's microphone goes to the phone
// (car_audio.h); media stays on Bluetooth. Until the video comes, and after it, the screen is a
// CPU-drawn status page: a checklist of the connection steps (done / in
// progress / failed) with a hint for the current one, the details (phone,
// TLS, channels, frames, ping), how the previous session ended and the last
// lines of the log. The main knob, turned during the video, switches
// io-media's picture rectangle (full, inset, auto, whole).
//
// Threads: io-usb's callback thread queues the bytes from bulk IN; the
// session thread runs aa::Session on them (TLS, protocol, acks, the frames
// into native); native's own "hw" thread runs the stream; the USB manager
// thread (aoa_host) handles devices; main draws.
//
// Runs until the SD card is pulled or it gets SIGTERM/INT/HUP.
// Writes <sd>/var/android_auto.log (the previous run's: android_auto.prev.log).
//
// usage: android_auto <sd_path> [audio=0|1|all] [video=800|off] [rect=full|inset|auto|whole]
//                     [sizein=0|1] [frame_kb=N] [fps=N] [gps=0|1] [night=auto|day|night]
//   audio=1     (default) offer Android Auto's guidance and system sounds,
//               played on the car's navigation announcement output
//               (car_audio.h); media is not offered, so the phone plays it
//               over Bluetooth. audio=sys offers system sounds only,
//               audio=all also media (counted and dropped), audio=0 none
//   mic=0|1     the car's microphone for the phone (default 1)
//   speech_conn=N speech_dev=N speech_gain=% prebuf=ms mic_card=N mic_chan=N
//               mic_conn=N mic_gain=%: car audio settings (car_audio.h)
//   video=off   count the video and drop it (default 800: on the screen)
//   rect=       io-media's picture rectangle at the start (default inset)
//   sizein=0    leave the capture at 720 samples a line (default 1: 800)
//   frame_kb=N  frames padded to N KB, bigger ones dropped (default 160)
//   fps=N       video=off only: ack video frames at most N per second
//               (default 0 = at once); with video the stream paces the acks
//   gps=0       offer Android Auto no location (default 1: the car's GPS fix
//               from ndr, common/cargps, each new one while it is valid;
//               the phone's own GPS is never used then)
//   night=      Android Auto's night mode (default auto: Audi's map view
//               from the HMI overlay's NIGHT line while it is connected, else
//               the car's light signal DA01.0C0D, else the car's GPS time and
//               position, night from sunset + 15 min to sunrise - 15 min, as
//               the phone app's NightMode.kt; day until the first fix);
//               day / night: fixed
#include "types.h"
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <atomic>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#include <csignal>
#include <sys/stat.h>
#include <unistd.h>

#include "aoa_host.h"
#include "camera.h"
#include "cargps.h"
#include "car_audio.h"
#include "ctrl.h"
#include "swipe.h"
#include "hub.h"
#include "sun.h"
#include "native.h"
#include "rgi.h"
#include "takeover.h"
#include "mono_cond.h"
#include "session.h"
#include "unit_cfg.h"
#include "vehicle.h"

extern "C" {
#include "cpumon.h"
#include "font_big.h"
#include "ipc.h"
#include "font_small.h"
#include "log.h"
#include "screen.h"
}
#include "quit.h"

namespace {

constexpr unsigned kCpuWindowMs = 10000;
constexpr unsigned kCpuWarnPct = 50;
constexpr unsigned kStatsEveryMs = 10000;
constexpr unsigned kSessionTickMs = 50;
constexpr usize   kRxQueueMax = 8u << 20;   // bytes waiting for the session thread
constexpr unsigned kNightCheckMs = 10000;   // day / night worked out this often
constexpr unsigned kAlertWaitMs = 2500;    // after a TLS alert: the phone may drop the link itself
constexpr unsigned kHeldAckMs = 5;          // a video ack held by the stream: checked this often
constexpr unsigned kHmiLogMirrorMs = 30000; // /tmp/{aa-hmi,lsd_aa}.log -> SD every 30 s

// Identification for the AOA handshake: what the Android Auto app expects
// from a head unit (aasdk's AccessoryModeQueryFactory). Model
// "Android Auto" is what makes the phone start Android Auto.
const aoa_host::Config kUsb = {
	{"Android", "Android Auto", "Android Auto", "2.0.1", "https://github.com/dspl1236/MMI3G-Toolkit",
	 "MMI3G-AA-0001"},
	nullptr,
	kSessionTickMs,
};

// Android Auto's night mode: from vehicle lights (DA01.0C0D), fallback to
// GPS time/position (Auto), or fixed.
enum class Night : u8 { Auto, Day, Night };
enum class KeyMode : u8 { Aa, Rect, Off };
enum class DriveSide : u8 { Auto, Lhd, Rhd };

struct Options {
	Options()
	{
		cfg.version_minor = 6;
		cfg.location = true;
		cfg.gear = true;
		cfg.nav_status = true;
		cfg.media_status = true;
		cfg.touch_screen = false;
		// guidance and system sounds come to the car (car_audio.h); media
		// is not offered, so the phone plays music over Bluetooth
		cfg.audio_media = false;
		cfg.audio_guidance = true;
		cfg.mic = true;
	}
	aa::Config cfg;
	caraudio::Config car_audio;
	native::Options video;
	Night night = Night::Auto;
	KeyMode keys = KeyMode::Aa;
	bool keys_log = false;
	bool swipe = true;              // the touch pad's swipes as D-pad (aa_hmi "T" lines)
	swipe::Config swipe_cfg;
	DriveSide drive = DriveSide::Auto;
	bool hmi = false;
	u16 ctrl_port = ctrl::kDefaultPort;
};

struct InputEv {
	enum class Kind : u8 { Key, Rotary, Focus };
	Kind kind = Kind::Key;
	u32 keycode = 0;
	bool down = false;
	i32 delta = 0;
};

ctrl::Server ctrl_srv;
ctrl::KeyMap ctrl_keymap;

std::mutex g_hmi_log_mu;
std::string g_out_dir;
bool g_hmi_mode = false;

void mirror_one_log(const char *src_path, const std::string &dst_path, i64 &last_size, bool force)
{
	struct stat st;
	if (::stat(src_path, &st) != 0)
		return;
	i64 cur_size = (i64)st.st_size;
	if (!force && cur_size == last_size)
		return;
	FILE *in = std::fopen(src_path, "rb");
	if (in == nullptr)
		return;
	FILE *out = std::fopen(dst_path.c_str(), "wb");
	if (out == nullptr) {
		std::fclose(in);
		return;
	}
	u8 buf[4096];
	usize n;
	while ((n = std::fread(buf, 1, sizeof(buf), in)) > 0) {
		if (std::fwrite(buf, 1, n, out) != n)
			break;
	}
	std::fflush(out);
	std::fclose(out);
	std::fclose(in);
	last_size = cur_size;
}

void mirror_hmi_logs(bool force = false)
{
	std::lock_guard<std::mutex> lock(g_hmi_log_mu);
	if (!g_hmi_mode || g_out_dir.empty())
		return;
	static i64 last_aa_hmi = -1;
	static i64 last_lsd_aa = -1;
	mirror_one_log("/tmp/aa-hmi.log", g_out_dir + "/aa-hmi.log", last_aa_hmi, force);
	mirror_one_log("/tmp/lsd_aa.log", g_out_dir + "/lsd_aa.log", last_lsd_aa, force);
}

// The car's fix in Android Auto's units; altitude only with a 3D fix,
// bearing only while moving (ndr's heading is 0 parked).
aa::Location to_location(const cargps::Fix &f)
{
	aa::Location l;
	l.lat_e7 = f.lat_e7();
	l.lon_e7 = f.lon_e7();
	l.accuracy_mm = f.accuracy_mm();
	l.speed_mm_s = f.speed_mm_s();
	if (f.fix >= 3)
		l.altitude_cm = f.altitude_cm();
	if (f.moving())
		l.bearing_e6 = f.bearing_e6();
	return l;
}

// --- what the screen shows (written by the other threads) -----------------

struct Status {
	aoa_host::State usb = aoa_host::State::NoStack;
	std::string     usb_detail = "starting";
	aa::Phase       phase = aa::Phase::Idle;
	aa::Phase       last_phase = aa::Phase::Idle;  // the last before Failed
	std::string     phase_detail;
	std::string     last_end;              // how the previous session ended
	aa::Stats       stats;
	unsigned        fps10 = 0;             // video frames/s x10 over the last window
	unsigned        kbps = 0;
	unsigned        held_pct = 0;          // video acks held back by pacing, % (last second)
	unsigned        wait_avg = 0;          // their average wait, ms
	unsigned        version = 0;           // bumped on every change
	char            pace_label[16] = "";   // "25 fps" or "off"
};

std::mutex status_lock;
Status     status;

template <class F>
void update(F &&f)
{
	std::lock_guard<std::mutex> lock(status_lock);
	f(status);
	status.version++;
}

Status snapshot()
{
	std::lock_guard<std::mutex> lock(status_lock);
	return status;
}

// The last log lines, for the screen (log_set_tap; must not log).
constexpr usize      kTailLines = 7;
std::mutex            tail_lock;
std::deque<std::string> tail;
std::atomic<unsigned> tail_version{0};

void tail_tap(const char *line)
{
	std::lock_guard<std::mutex> lock(tail_lock);
	tail.emplace_back(line);
	if (tail.size() > kTailLines)
		tail.pop_front();
	tail_version++;
}

std::deque<std::string> tail_snapshot()
{
	std::lock_guard<std::mutex> lock(tail_lock);
	return tail;
}

// --- the session thread ---------------------------------------------------

class App : public aoa_host::Client, public aa::Host {
public:
	App(const Options &o, std::string cert, std::string key)
		: opt_(o), cert_(std::move(cert)), key_(std::move(key)),
		  nav_rht_(o.cfg.left_hand_drive) {}

	bool start()
	{
		try {
			thread_ = std::thread([this] { run(); });
		} catch (const std::system_error &e) {
			log_msg("session thread: %s", e.what());
			return false;
		}
		return true;
	}
	void stop()
	{
		{
			std::lock_guard<std::mutex> lock(lock_);
			stopping_ = true;
		}
		cond_.notify();
		if (thread_.joinable())
			thread_.join();
	}

	// aoa_host::Client (manager / usbd threads)
	void state(aoa_host::State s, const char *detail) override
	{
		update([&](Status &st) {
			st.usb = s;
			st.usb_detail = detail;
		});
	}
	void opened() override { post(Ev::Open); }
	void closed(const char *) override { post(Ev::Close); }
	void rx(const u8 *p, usize n) override
	{
		{
			std::lock_guard<std::mutex> lock(lock_);
			if (rx_bytes_ + n > kRxQueueMax) {
				if (!rx_overflow_)
					log_msg("session: rx queue over %zu bytes, dropping (session will fail)", kRxQueueMax);
				rx_overflow_ = true;
				return;
			}
			rx_.emplace_back(p, p + n);
			rx_bytes_ += n;
		}
		cond_.notify();
	}

	// aa::Host (session thread)
	void send(const u8 *p, usize n) override
	{
		if (!aoa_host::send(p, n))
			log_msg("session: %zu bytes not sent (no link / queue full)", n);
	}
	void phase(aa::Phase p, const std::string &detail) override
	{
		update([&](Status &st) {
			st.phase = p;
			if (p != aa::Phase::Failed)
				st.last_phase = p;
			st.phase_detail = detail;
		});
		if (p == aa::Phase::Running)
			ctrl_srv.set_session(true);
		else if (p == aa::Phase::Ended || p == aa::Phase::Failed)
			ctrl_srv.set_session(false);
	}
	void video(const u8 *p, usize n, u64, bool config) override  // also counted in aa::Stats
	{
		if (config)
			native::config(p, n);
		else
			native::frame(p, n);
	}
	void nav(const aa::NavEvent &ev) override
	{
		if (ev.has & aa::kNavTurn) {
			u8 buf[rgi::kMaxBytes];
			int n = rgi::maneuver(ev.maneuver, ev.exit, ev.angle, nav_rht_, buf);
			log_msg("nav: turn maneuver=%d exit=%d angle=%d rgi=%s road='%s'", (int)ev.maneuver,
			        (int)ev.exit, (int)ev.angle, rgi::format_csv(buf, n).c_str(), ev.road.c_str());
		} else if (ev.has & aa::kNavStatus) {
			log_msg("nav: status=%d", (int)ev.status);
		}
		ctrl_srv.push_nav(ev);
	}
	void audio(u8 ch, const u8 *p, usize n) override
	{
		caraudio::Stream st = ch == aa::kChGuidanceAudio ? caraudio::kGuidance
		                    : ch == aa::kChSystemAudio   ? caraudio::kSystem
		                                                 : caraudio::kStreams;
		if (st == caraudio::kStreams || n < 2)
			return;
		// S16 LE, which is the SH-4's own order; the payload may be unaligned
		std::vector<i16> &v = pcm_tmp_;
		v.resize(n / 2);
		std::memcpy(v.data(), p, v.size() * 2);
		caraudio::speech(st, v.data(), v.size());
	}
	void audio_stop(u8 ch) override
	{
		if (ch == aa::kChGuidanceAudio)
			caraudio::speech_end(caraudio::kGuidance);
		else if (ch == aa::kChSystemAudio)
			caraudio::speech_end(caraudio::kSystem);
	}
	void mic(bool open) override
	{
		{
			std::lock_guard<std::mutex> lock(lock_);
			mic_q_.clear();
		}
		caraudio::mic_open(open);
	}
	// the mic thread: samples for the session thread
	void mic_in(const i16 *p, usize n)
	{
		{
			std::lock_guard<std::mutex> lock(lock_);
			if (mic_q_.size() + n > kMicQueueMax) {
				mic_dropped_ += n;
				return;
			}
			mic_q_.insert(mic_q_.end(), p, p + n);
		}
		cond_.notify();
	}
	void media_status(const aa::MediaStatus &ms) override
	{
		ctrl_srv.push_media_status(ms);
	}
	void media_meta(const aa::MediaMeta &mm) override
	{
		ctrl_srv.push_media_meta(mm);
	}
	bool video_focus_req(u32 mode, u32 reason) override
	{
		if (mode == 2 && ctrl_srv.has_client()) {
			log_msg("ctrl: phone requested native video focus (reason %u) -> HIDE", (unsigned)reason);
			ctrl_srv.send_line("HIDE\n");   // send_line writes verbatim
			return true;
		}
		return false;
	}
	void post_input(const InputEv &ev)
	{
		{
			std::lock_guard<std::mutex> lock(lock_);
			if (inputs_.size() < 64)
				inputs_.push_back(ev);
		}
		cond_.notify();
	}
	unsigned now_ms() override { return log_ms(); }
	// NIGHT from the HMI overlay (ctrl thread); the session thread picks it up
	void set_hmi_night(bool night)
	{
		hmi_night_.store(night ? 1 : 0);
		cond_.notify();
	}

private:
	enum class Ev { Open, Close };

	void post(Ev e)
	{
		{
			std::lock_guard<std::mutex> lock(lock_);
			events_.push_back(e);
		}
		cond_.notify();
	}

	void open_session()
	{
		update([](Status &st) {
			st.stats = aa::Stats();
			st.last_phase = aa::Phase::Idle;
			st.fps10 = st.kbps = 0;
		});
		nav_rht_ = opt_.cfg.left_hand_drive;
		last_report_ = last_log_ = log_ms();
		last_frames_ = last_bytes_ = last_held_ = last_wait_sum_ = 0;
		log_held_ = log_frames_ = log_wait_sum_ = 0;
		session_.reset(new aa::Session(opt_.cfg, *this));
		session_->start(cert_, key_);
	}

	void close_session(const char *why)
	{
		if (!session_)
			return;
		const aa::Stats &s = session_->stats();
		log_msg("session: closed (%s) in phase %s: %llu video frames, %llu KB video, "
		        "%llu KB audio, %u pings sent / %u answered, %u recoveries from lost USB data "
		        "(%u records)", why, aa::phase_name(session_->phase()),
		        (unsigned long long)s.video_frames, (unsigned long long)(s.video_bytes >> 10),
		        (unsigned long long)((s.audio_bytes[0] + s.audio_bytes[1] + s.audio_bytes[2]) >> 10),
		        s.pings_sent, s.pongs, (unsigned)s.recoveries, (unsigned)s.records_lost);
		if (s.mic_opens > 0 || s.mic_bytes > 0)
			log_msg("session: microphone opened %u times, %llu ms sent", (unsigned)s.mic_opens,
			        (unsigned long long)(s.mic_bytes / 32));
		u64 frames = s.video_frames;
		std::string error = s.error;
		bool mic_was_open = session_->mic_open();
		session_.reset();
		if (mic_was_open)
			caraudio::mic_open(false);
		ctrl_srv.set_session(false);
		native::session_end(why);
		mirror_hmi_logs(true);
		update([&](Status &st) {
			if (st.phase != aa::Phase::Failed)
				st.phase = aa::Phase::Idle;
			st.phase_detail = why;
			char end[200];
			std::snprintf(end, sizeof(end), "got to %s, %llu video frames - %s%s%s",
			              aa::phase_name(st.last_phase), frames, why, error.empty() ? "" : ": ",
			              error.c_str());
			st.last_end = end;
		});
	}

	void report(unsigned now)
	{
		const aa::Stats &s = session_->stats();
		unsigned dt = now - last_report_;
		u64 frames = s.video_frames - last_frames_, bytes = s.video_bytes - last_bytes_;
		u64 held = s.acks_held - last_held_, wait_sum = s.ack_wait_ms_sum - last_wait_sum_;
		unsigned fps10 = dt ? (unsigned)(frames * 10000 / dt) : 0;
		unsigned kbps = dt ? (unsigned)(bytes * 8 / dt) : 0;
		if (now - last_log_ >= kStatsEveryMs && session_->phase() == aa::Phase::Running) {
			last_log_ = now;
			log_msg("stats: video %llu frames, %u.%u fps, %u kbit/s; audio %llu/%llu/%llu KB; "
			        "rtt %u ms, pings %u/%u, phone's pings %u; out queue %zu B; %llu locations",
			        (unsigned long long)s.video_frames, fps10 / 10, fps10 % 10, kbps,
			        (unsigned long long)(s.audio_bytes[0] >> 10), (unsigned long long)(s.audio_bytes[1] >> 10),
			        (unsigned long long)(s.audio_bytes[2] >> 10), s.last_rtt_ms, s.pongs, s.pings_sent,
			        s.pings_answered, aoa_host::out_pending(), (unsigned long long)s.locations);
			// pacing over the last window: acks held / frames, average and
			// max wait; frame age now (growing = queueing on the phone)
			log_msg("pace: %u fps cap, %llu of %llu acks held, avg %llu ms, max %u ms; frame age +%u ms "
			        "(max +%u ms)",
			        opt_.cfg.video_fps, (unsigned long long)(s.acks_held - log_held_),
			        (unsigned long long)(s.video_frames - log_frames_),
			        (unsigned long long)(s.acks_held > log_held_
			                                 ? (s.ack_wait_ms_sum - log_wait_sum_) / (s.acks_held - log_held_)
			                                 : 0),
			        s.ack_wait_ms_max, s.age_ms, s.age_ms_max);
			log_held_ = s.acks_held;
			log_frames_ = s.video_frames;
			log_wait_sum_ = s.ack_wait_ms_sum;
		}
		if (dt >= 1000) {
			last_report_ = now;
			last_frames_ = s.video_frames;
			last_bytes_ = s.video_bytes;
			last_held_ = s.acks_held;
			last_wait_sum_ = s.ack_wait_ms_sum;
		}
		update([&](Status &st) {
			st.stats = s;
			if (dt >= 1000) {
				st.fps10 = fps10;
				st.kbps = kbps;
				st.held_pct = frames ? (unsigned)(held * 100 / frames) : 0;
				st.wait_avg = held ? (unsigned)(wait_sum / held) : 0;
			}
		});
	}

	// Each new car fix, while valid, to the session (which sends it once
	// the phone has asked for locations). A change of validity is logged.
	void feed_location()
	{
		cargps::Latest l;
		if (!cargps::latest(l) || l.seq == gps_seq_)
			return;
		gps_seq_ = l.seq;
		const cargps::Fix &f = l.fix;
		if (f.time_valid()) {
			// the satellites' time, carried on by the monotonic clock
			// through tunnels and lost fixes
			if (!have_utc_)
				log_msg("night: GPS time %04u-%02u-%02u %02u:%02u:%02u UTC", f.year, f.month, f.day, f.hour,
				        f.minute, f.second);
			have_utc_ = true;
			utc_base_s_ = f.utc_s();
			utc_base_ms_ = l.read_ms;
			lat_ = f.lat_e6 / 1e6;
			lon_ = f.lon_e6 / 1e6;
		}
		if (!opt_.cfg.location)
			return;
		int valid = f.valid() ? 1 : 0;
		if (valid != gps_valid_) {
			gps_valid_ = valid;
			if (valid)
				log_msg("gps: the car has a fix (%uD, %u satellites, HDOP %u.%u): positions go to "
				        "Android Auto", f.fix, f.sats_used, f.hdop_d10 / 10, f.hdop_d10 % 10);
			else
				log_msg("gps: the car has no fix (fix %u, status 0x%x, %u satellites): no positions "
				        "until it does", f.fix, f.status, f.sats_used);
		}
		if (valid)
			session_->set_location(to_location(f));
	}

	// Day or night for Android Auto: prefer live vehicle lights (DA01.0C0D),
	// fall back to car GPS time/position, checked regularly and on change.
	void follow_night()
	{
		unsigned now = log_ms();
		// Audi's map (its day/night/automatic setting and the car's light
		// signal, from the HMI overlay) first, while the overlay is there
		int hmi = hmi_night_.load();
		std::optional<bool> hnight;
		if (opt_.night == Night::Auto && hmi >= 0 && ctrl_srv.has_client())
			hnight = hmi != 0;
		std::optional<bool> vnight = opt_.night == Night::Auto && !hnight ? vehicle::night_mode() : std::nullopt;
		std::optional<bool> outside = hnight ? hnight : vnight;
		NightSrc outside_src = hnight ? NightSrc::Hmi : NightSrc::Vehicle;
		if (night_src_ == NightSrc::None || (outside.has_value() && night_src_ != outside_src) ||
		    (!outside.has_value() && (night_src_ == NightSrc::Hmi || night_src_ == NightSrc::Vehicle)) ||
		    (outside.has_value() && *outside != night_) || now - night_checked_ >= kNightCheckMs) {
			night_checked_ = now;
			NightSrc src = opt_.night != Night::Auto ? NightSrc::Fixed
			             : outside.has_value()       ? outside_src
			             : have_utc_                 ? NightSrc::Gps
			                                         : NightSrc::NoTime;
			bool night = opt_.night == Night::Night;
			i64 utc = utc_base_s_ + (i64)((now - utc_base_ms_) / 1000), rise = 0, set = 0;
			bool sun = src == NightSrc::Gps && cargps::sun_times(utc, lat_, lon_, rise, set);
			if (src == NightSrc::Hmi || src == NightSrc::Vehicle)
				night = *outside;
			else if (src == NightSrc::Gps)
				night = cargps::is_night(utc, lat_, lon_);
			if (src != night_src_ || night != night_) {
				if (src == NightSrc::Fixed)
					log_msg("night: %s (fixed by night=)", night ? "night" : "day");
				else if (src == NightSrc::Hmi)
					log_msg("night: %s (Audi's map, from the HMI)", night ? "night" : "day");
				else if (src == NightSrc::Vehicle)
					log_msg("night: %s (vehicle DA01.0C0D)", night ? "night" : "day");
				else if (src == NightSrc::NoTime)
					log_msg("night: day until vehicle lights or GPS time arrive");
				else if (!sun)
					log_msg("night: no sunrise or sunset at %.2f, %.2f today: day", lat_, lon_);
				else
					log_msg("night: %s: %s UTC at %.2f, %.2f; sunrise %s, sunset %s UTC, switching %d min "
					        "after sunset and before sunrise", night ? "night" : "day", hhmm(utc).c_str(),
					        lat_, lon_, hhmm(rise).c_str(), hhmm(set).c_str(), cargps::kNightMarginS / 60);
			}
			night_src_ = src;
			night_ = night;
		}
		if (session_)
			session_->set_night(night_);
	}

	void follow_vehicle()
	{
		if (!session_)
			return;
		u32 ds = vehicle::aa_driving_status();
		session_->set_driving_status(ds);
		std::optional<bool> rev = vehicle::in_reverse();
		if (rev.has_value()) {
			u32 g = *rev ? aa::kGearReverse
			      : vehicle::moving().value_or(true) ? aa::kGearDrive
			                                         : aa::kGearPark;
			session_->set_gear(g);
		}
	}

	static std::string hhmm(i64 utc_s)
	{
		char b[8];
		i64 d = (utc_s % 86400 + 86400) % 86400;
		std::snprintf(b, sizeof(b), "%02d:%02d", (int)(d / 3600), (int)(d % 3600 / 60));
		return b;
	}

	void run()
	{
		cpumon_name_thread("session");
		std::deque<std::vector<u8>> rx;
		std::deque<Ev> events;
		std::deque<InputEv> inputs;
		std::vector<i16> mic;
		for (;;) {
			{
				std::unique_lock<std::mutex> lock(lock_);
				// a held video ack may be due before the next tick
				unsigned wait = session_ ? session_->ms_to_next(kSessionTickMs) : kSessionTickMs;
				if (session_ && session_->video_unacked() > 0)
					wait = std::min(wait, kHeldAckMs);   // the stream may take it soon
				cond_.wait_ms(lock, wait,
				              [this] {
					              return stopping_ || !rx_.empty() || !events_.empty() || !inputs_.empty() ||
					                     !mic_q_.empty();
				              });
				if (stopping_)
					break;
				rx.swap(rx_);
				events.swap(events_);
				inputs.swap(inputs_);
				mic.swap(mic_q_);
				rx_bytes_ = 0;
			}
			// open before its data (the phone says nothing before our
			// VERSION_REQUEST, so data never comes first), close after it
			if (!events.empty())
				reconnect_at_ = 0;   // the link opened or went: nothing to wait for
			if (reconnect_at_ != 0 && (int)(log_ms() - reconnect_at_) >= 0) {
				reconnect_at_ = 0;
				log_msg("session: the phone kept the link after the TLS alert, reconnecting");
				aoa_host::reconnect("session failed");
			}
			for (Ev e : events)
				if (e == Ev::Open) {
					close_session("a new link");
					open_session();
				}
			if (session_) {
				for (const std::vector<u8> &b : rx)
					session_->rx(b.data(), b.size());
				for (const InputEv &iv : inputs) {
					if (iv.kind == InputEv::Kind::Rotary)
						session_->rotary(iv.delta);
					else if (iv.kind == InputEv::Kind::Focus)
						session_->set_video_focus(iv.down);
					else
						session_->key(iv.keycode, iv.down);
				}
				if (!mic.empty())
					session_->mic_data(mic.data(), mic.size(), (u64)log_ms() * 1000u);
			}
			mic.clear();
			for (Ev e : events)
				if (e == Ev::Close)
					close_session("USB link closed");
			rx.clear();
			events.clear();
			inputs.clear();
			if (session_) {
				session_->tick();
				feed_location();
				follow_night();
				follow_vehicle();
				if (native::idr_wanted())
					session_->request_idr();
				while (session_->video_unacked() > 0 && native::may_ack())
					session_->ack_video();
				report(log_ms());
				aa::Phase ph = session_->phase();
				if (ph == aa::Phase::Failed || ph == aa::Phase::Ended) {
					bool failed = ph == aa::Phase::Failed;
					std::string why = session_->stats().error.empty()
					                      ? aa::phase_name(ph)
					                      : session_->stats().error;
					bool told = session_->alert_sent();
					close_session(why.c_str());
					if (failed && told) {
						// give the phone the chance to end its session and
						// re-enumerate; reopening the link at once leaves it
						// sending records of the old session
						reconnect_at_ = log_ms() + kAlertWaitMs;
						if (reconnect_at_ == 0)
							reconnect_at_ = 1;
						log_msg("session: waiting up to %u ms for the phone to drop the link",
						        kAlertWaitMs);
					} else if (failed) {
						aoa_host::reconnect("session failed");
					}
				}
			}
		}
		if (session_)
			session_->bye();
		close_session("stopping");
	}

	Options     opt_;
	std::string cert_, key_;
	std::thread thread_;

	std::mutex                       lock_;
	MonoCond                         cond_;
	bool                             stopping_ = false;
	std::deque<std::vector<u8>> rx_;
	usize                           rx_bytes_ = 0;
	bool                             rx_overflow_ = false;
	std::deque<Ev>                   events_;
	std::deque<InputEv>              inputs_;
	std::vector<i16>                 mic_q_;
	u64                              mic_dropped_ = 0;
	static constexpr usize           kMicQueueMax = 16000;   // 1 s
	std::vector<i16>                 pcm_tmp_;               // session thread

	// session thread only
	std::unique_ptr<aa::Session> session_;
	bool nav_rht_ = true;
	unsigned last_report_ = 0, last_log_ = 0;
	unsigned reconnect_at_ = 0;   // log_ms() of a deferred aoa_host::reconnect, 0 = none
	u64 last_frames_ = 0, last_bytes_ = 0, last_held_ = 0, last_wait_sum_ = 0;
	u64 log_held_ = 0, log_frames_ = 0, log_wait_sum_ = 0;
	u32 gps_seq_ = 0;
	int gps_valid_ = -1;               // -1: nothing logged yet
	bool have_utc_ = false;            // the GPS time has been seen with a fix
	i64 utc_base_s_ = 0;               // that time (UTC seconds) ...
	unsigned utc_base_ms_ = 0;         // ... at this log_ms()
	f64 lat_ = 0, lon_ = 0;            // the last fix with a time
	enum class NightSrc : u8 { None, Fixed, Hmi, Vehicle, NoTime, Gps };
	std::atomic<int> hmi_night_{-1};   // NIGHT from the HMI overlay: -1 none yet, 0 day, 1 night
	NightSrc night_src_ = NightSrc::None;
	unsigned night_checked_ = 0;
	bool night_ = false;
};

// --- the screen -------------------------------------------------------------

constexpr u32 kBg = 0xFF101820u;
constexpr u32 kText = 0xFFE8E8E8u;
constexpr u32 kDim = 0xFF8A929Eu;
constexpr int      kMargin = 16;

u32 bar_colour(const Status &s)
{
	if (s.phase == aa::Phase::Failed)
		return 0xFFA03028u;
	if (s.phase == aa::Phase::Running)
		return s.stats.video_started ? 0xFF2E8E4Au : 0xFF2F6FA8u;
	if (s.usb == aoa_host::State::Open || s.usb == aoa_host::State::Switching)
		return 0xFFB07A10u;
	return 0xFF3A4452u;
}

std::string title(const Status &s)
{
	if (s.phase == aa::Phase::Failed)
		return "Android Auto: failed";
	if (s.phase == aa::Phase::Running)
		return s.stats.video_started ? "Android Auto: streaming" : "Android Auto: connected";
	if (s.phase != aa::Phase::Idle)
		return std::string("Android Auto: ") + aa::phase_name(s.phase);
	if (s.usb == aoa_host::State::Switching)
		return "Phone found, switching...";
	if (s.usb == aoa_host::State::Open)
		return "Accessory open";
	return "Android Auto: waiting for phone";
}

// The connection steps, in order. done_steps() says how many are done.
struct Step {
	const char *name;
	const char *hint;      // what to do while it is the current step
	const char *fail_hint; // what to try when the session failed in it
};
const Step kSteps[] = {
	{"Phone on USB", "Plug the phone into the car's USB port (a data cable), unlock it",
	 "Check the head unit certificate in aa/ on the card (make sd)"},
	{"Accessory mode", "Unlock the phone and accept any Android Auto prompt on it",
	 "Unplug and replug the phone"},
	{"Protocol version", "Waiting for the phone's VERSION_RESPONSE",
	 "The phone refused protocol 1.1 (see the log)"},
	{"TLS handshake", "Encrypting the link (a few seconds on this CPU)",
	 "TLS failed: the phone may refuse the certificate (see the log)"},
	{"Service discovery", "Waiting for the phone to ask for our services",
	 "Check the phone's screen for an Android Auto prompt"},
	{"Video channel open", "Waiting for the phone to open the video channel",
	 "The phone refused a service: see the log"},
	{"Video arriving", "Unlock the phone; video starts when Android Auto projects",
	 "See the log"},
};
constexpr int kNumSteps = sizeof(kSteps) / sizeof(kSteps[0]);

int done_steps(const Status &s)
{
	bool failed = s.phase == aa::Phase::Failed;
	aa::Phase p = failed ? s.last_phase : s.phase;
	if (p == aa::Phase::Idle)
		return s.usb == aoa_host::State::Open ? 2 : s.usb == aoa_host::State::Switching ? 1 : 0;
	int n = 2;                           // a session runs only on an open link
	if (p >= aa::Phase::Handshake)
		n = 3;
	if (p >= aa::Phase::Discovery)
		n = 4;
	if (p >= aa::Phase::Running)
		n = 5;
	if (n == 5 && (s.stats.open_channels & (1u << aa::kChVideo)))
		n = 6;
	if (n == 6 && s.stats.video_frames > 0)
		n = 7;
	return n;
}

void line(struct canvas *c, int x, int &y, u32 colour, const char *fmt, ...)
	__attribute__((format(printf, 5, 6)));
void line(struct canvas *c, int x, int &y, u32 colour, const char *fmt, ...)
{
	char buf[160];
	va_list ap;
	va_start(ap, fmt);
	std::vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	text_draw(c, &font_small, x, y, buf, -1, colour);   // clipped at the screen's edge
	y += font_small.h + 6;
}

constexpr u32 kGood = 0xFF5CCB7Au;
constexpr u32 kBusy = 0xFFF0C040u;
constexpr u32 kBad = 0xFFFF8070u;

void render(struct canvas *c, const Status &s, const std::deque<std::string> &log_tail, unsigned step_s)
{
	canvas_fill(c, 0, 0, c->w, c->h, kBg);
	canvas_fill(c, 0, 0, c->w, 52, bar_colour(s));
	std::string t = title(s);
	text_draw(c, &font_big, kMargin, (52 - font_big.h) / 2, t.c_str(), -1, kText);

	// left: the steps
	const int pitch = font_small.h + 6;
	const int col2 = kMargin + 25 * font_small.w;
	bool failed = s.phase == aa::Phase::Failed;
	int done = done_steps(s);
	int y = 64;
	for (int i = 0; i < kNumSteps; i++) {
		const char *mark = "·";
		u32 colour = kDim;
		if (i < done) {
			mark = "√";
			colour = kGood;
		} else if (i == done) {
			mark = failed ? "✗" : "•";
			colour = failed ? kBad : kBusy;
		}
		text_draw(c, &font_small, kMargin, y, mark, -1, colour);
		text_draw(c, &font_small, kMargin + 2 * font_small.w, y, kSteps[i].name, -1,
		          i <= done ? kText : kDim);
		y += pitch;
	}
	const int steps_bottom = y;

	// right: the details
	const aa::Stats &st = s.stats;
	y = 64;
	line(c, col2, y, kText, "USB: %s - %s", aoa_host::state_name(s.usb), s.usb_detail.c_str());
	line(c, col2, y, kText, "Session: %s%s%s", aa::phase_name(s.phase), s.phase_detail.empty() ? "" : " - ",
	     s.phase_detail.c_str());
	if (!st.phone.empty())
		line(c, col2, y, kText, "Phone: %s", st.phone.c_str());
	if (!st.suite.empty())
		line(c, col2, y, kText, "TLS: %s (%u ms)", st.suite.c_str(), st.handshake_ms);
	if (st.open_channels != 0) {
		char ch[64] = "";
		for (int i = 1; i < 32; i++)
			if (st.open_channels & (1u << i))
				std::snprintf(ch + std::strlen(ch), sizeof(ch) - std::strlen(ch), " %d", i);
		line(c, col2, y, kText, "Channels open:%s", ch);
	}
	if (st.video_session >= 0 || st.video_frames > 0) {
		line(c, col2, y, kText, "Video: %llu frames, %u.%u fps, %u kbit/s",
		     (unsigned long long)st.video_frames, s.fps10 / 10, s.fps10 % 10, s.kbps);
		line(c, col2, y, kText, "Pacing: %s, %u %% held (%u ms), age +%u ms", s.pace_label, s.held_pct,
		     s.wait_avg, st.age_ms);
		std::string v = native::state();
		line(c, col2, y, kText, "Screen: %s", v.c_str());
	}
	if (st.audio_bytes[0] + st.audio_bytes[1] + st.audio_bytes[2] > 0)
		line(c, col2, y, kText, "Audio (dropped): %llu / %llu / %llu KB",
		     (unsigned long long)(st.audio_bytes[0] >> 10), (unsigned long long)(st.audio_bytes[1] >> 10),
		     (unsigned long long)(st.audio_bytes[2] >> 10));
	if (st.pings_sent > 0)
		line(c, col2, y, kText, "Ping: %u ms, %u of %u answered", st.last_rtt_ms, st.pongs, st.pings_sent);

	// below: error, hint, previous session, the log
	y = std::max(y, steps_bottom) + 4;
	if (!st.error.empty())
		line(c, kMargin, y, kBad, "Error: %s", st.error.c_str());
	if (done < kNumSteps) {
		const Step &step = kSteps[done];
		if (failed)
			line(c, kMargin, y, kBad, "Try: %s", step.fail_hint);
		else
			line(c, kMargin, y, kBusy, "Now: %s (%u s)", step.hint, step_s);
	}
	if (!s.last_end.empty())
		line(c, kMargin, y, kDim, "Previous session: %s", s.last_end.c_str());

	const int bottom = c->h - font_small.h - 8;
	int room = (bottom - y - 4) / pitch;
	if (room > 0 && !log_tail.empty()) {
		canvas_fill(c, kMargin, y, c->w - 2 * kMargin, 1, kDim);
		y += 4;
		usize first = log_tail.size() > (usize)room ? log_tail.size() - room : 0;
		for (usize i = first; i < log_tail.size(); i++) {
			const std::string &l = log_tail[i];
			bool bad = l.find("FAIL") != std::string::npos || l.find("fail") != std::string::npos ||
			           l.find("error") != std::string::npos;
			line(c, kMargin, y, bad ? kBad : kDim, "%s", l.c_str());
		}
	}

	int self = 0, unit = 0, high = 0;
	cpumon_now(&self, &unit, &high);
	y = bottom;
	line(c, kMargin, y, kDim, "CPU: android_auto %d %%, unit %d %%%s   %u s   pull the SD card to end", self,
	     unit, high ? " - HIGH" : "", log_ms() / 1000);
}

// --- start-up ----------------------------------------------------------------

void keep(const char *dir, const char *old_name, const char *new_name)
{
	char from[256], to[256];

	std::snprintf(from, sizeof(from), "%s/%s", dir, old_name);
	std::snprintf(to, sizeof(to), "%s/%s", dir, new_name);
	if (access(from, F_OK) != 0)
		return;
	unlink(to);
	rename(from, to);
}

std::string slurp(const std::string &path)
{
	std::string s;
	FILE *f = std::fopen(path.c_str(), "rb");
	if (f == nullptr)
		return s;
	char buf[4096];
	usize n;
	while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0)
		s.append(buf, n);
	std::fclose(f);
	return s;
}

bool parse_args(int argc, char *argv[], Options &o)
{
	for (int i = 2; i < argc; i++) {
		const char *a = argv[i];
		if (std::strcmp(a, "audio=all") == 0) {
			o.cfg.audio = true;
			o.cfg.audio_media = true;
		} else if (std::strcmp(a, "audio=sys") == 0) {
			o.cfg.audio = true;
			o.cfg.audio_guidance = false;
		} else if (std::strncmp(a, "audio=", 6) == 0)
			o.cfg.audio = a[6] != '0';
		else if (std::strncmp(a, "mic=", 4) == 0)
			o.cfg.mic = a[4] != '0';
		else if (std::strncmp(a, "speech_conn=", 12) == 0)
			o.car_audio.out_conn = std::atoi(a + 12);
		else if (std::strncmp(a, "speech_dev=", 11) == 0)
			o.car_audio.out_dev = std::atoi(a + 11);
		else if (std::strncmp(a, "speech_gain=", 12) == 0)
			o.car_audio.gain = (unsigned)std::atoi(a + 12);
		else if (std::strncmp(a, "prebuf=", 7) == 0)
			o.car_audio.prebuf_ms = (unsigned)std::atoi(a + 7);
		else if (std::strncmp(a, "mic_card=", 9) == 0)
			o.car_audio.mic_card = std::atoi(a + 9);
		else if (std::strncmp(a, "mic_chan=", 9) == 0)
			o.car_audio.mic_chan = (unsigned)std::atoi(a + 9);
		else if (std::strncmp(a, "mic_conn=", 9) == 0)
			o.car_audio.mic_conn = std::atoi(a + 9);
		else if (std::strncmp(a, "mic_gain=", 9) == 0)
			o.car_audio.mic_gain = (unsigned)std::atoi(a + 9);
		else if (std::strcmp(a, "night=auto") == 0)
			o.night = Night::Auto;
		else if (std::strcmp(a, "night=day") == 0)
			o.night = Night::Day;
		else if (std::strcmp(a, "night=night") == 0)
			o.night = Night::Night;
		else if (std::strncmp(a, "fps=", 4) == 0 && std::atoi(a + 4) >= 0 && std::atoi(a + 4) <= 60)
			o.cfg.video_fps = (unsigned)std::atoi(a + 4);
		else if (std::strcmp(a, "video=800") == 0 || std::strcmp(a, "video=off") == 0)
			o.video.on = a[6] == '8';
		else if (std::strncmp(a, "rect=", 5) == 0) {
			if (!v800::parse_rect(a + 5, o.video.rect))
				return false;
		} else if (std::strncmp(a, "sizein=", 7) == 0)
			o.video.size_in = a[7] != '0';
		else if (std::strncmp(a, "gps=", 4) == 0)
			o.cfg.location = a[4] != '0';
		else if (std::strncmp(a, "frame_kb=", 9) == 0 && std::atoi(a + 9) >= 32 && std::atoi(a + 9) <= 512)
			o.video.frame_kb = (u32)std::atoi(a + 9);
		else if (std::strncmp(a, "lead_ms=", 8) == 0 && std::atoi(a + 8) >= 150 && std::atoi(a + 8) <= 1000)
			o.video.lead_ms = (unsigned)std::atoi(a + 8);
		else if (std::strncmp(a, "lowlat=", 7) == 0)
			o.video.lowlat = a[7] != '0';
		else if (std::strncmp(a, "tff=", 4) == 0)
			o.video.tff = a[4] != '0';
		else if (std::strncmp(a, "delay1=", 7) == 0)
			o.video.delay1 = a[7] != '0';
		else if (std::strncmp(a, "touch=", 6) == 0)
			o.cfg.touch_screen = a[6] != '0';
		else if (std::strncmp(a, "hmi=", 4) == 0) {
			o.hmi = a[4] != '0';
			o.video.hmi_owned = o.hmi;
		}
		else if (std::strncmp(a, "ctrl=", 5) == 0 && std::atoi(a + 5) >= 0 && std::atoi(a + 5) <= 65535)
			o.ctrl_port = (u16)std::atoi(a + 5);
		else if (std::strcmp(a, "keys=aa") == 0)
			o.keys = KeyMode::Aa;
		else if (std::strcmp(a, "keys=rect") == 0)
			o.keys = KeyMode::Rect;
		else if (std::strcmp(a, "keys=off") == 0)
			o.keys = KeyMode::Off;
		else if (std::strncmp(a, "keys_log=", 9) == 0)
			o.keys_log = a[9] != '0';
		else if (std::strncmp(a, "swipe=", 6) == 0)
			o.swipe = a[6] != '0';
		else if (std::strncmp(a, "swipe_px=", 9) == 0 && std::atoi(a + 9) > 0) {
			o.swipe_cfg.min_px_x = std::atoi(a + 9);
			o.swipe_cfg.min_px_y = o.swipe_cfg.min_px_x * 7 / 12;   // the screen's 480 / 800 ~ 7 / 12
		} else if (std::strncmp(a, "swipe_flip=", 11) == 0) {
			o.swipe_cfg.flip_x = std::strchr(a + 11, 'x') != nullptr;
			o.swipe_cfg.flip_y = std::strchr(a + 11, 'y') != nullptr;
		}
		else if (std::strcmp(a, "drive=auto") == 0)
			o.drive = DriveSide::Auto;
		else if (std::strcmp(a, "drive=lhd") == 0)
			o.drive = DriveSide::Lhd;
		else if (std::strcmp(a, "drive=rhd") == 0)
			o.drive = DriveSide::Rhd;
		else if (std::strcmp(a, "tls=chacha") == 0)
			o.cfg.tls_chacha_only = true;
		else if (std::strcmp(a, "tls=all") == 0)
			o.cfg.tls_chacha_only = false;
		else
			return false;
	}
	return true;
}

} // namespace

static App *the_app = nullptr;                // for teardown, once started
static KeyMode g_key_mode = KeyMode::Aa;
static bool g_swipe_on = true;                // swipe=, set before the ctrl server starts
static std::mutex g_swipe_mu;                 // the ctrl thread feeds it, the main loop times it out
static swipe::Detector g_swipe;

static u32 map_hw_key(buttons::Key k)
{
	switch (k) {
	case buttons::Key::MainKnob:        return aa::kKeyEnter;
	case buttons::Key::Back:            return aa::kKeyBack;
	case buttons::Key::Menu:            return aa::kKeyHome;
	case buttons::Key::Nav:             return aa::kKeyNav;
	case buttons::Key::Media:           return aa::kKeyMedia;
	case buttons::Key::Radio:           return aa::kKeyRadio;
	case buttons::Key::Tel:             return aa::kKeyTel;
	case buttons::Key::Next:            return aa::kKeyNext;
	case buttons::Key::Prev:            return aa::kKeyPrev;
	case buttons::Key::SoftTopLeft:     return aa::kKeyUp;
	case buttons::Key::SoftTopRight:    return aa::kKeyDown;
	case buttons::Key::SoftBottomRight: return aa::kKeyRight;
	default:                            return 0;
	}
}

static void on_button(const buttons::Event &e)
{
	if (!native::active() || ctrl_srv.has_client() || g_key_mode == KeyMode::Off)
		return;
	if (g_key_mode == KeyMode::Rect) {
		if (e.key == buttons::Key::MainKnob && e.action == buttons::Action::Turn && e.detents != 0)
			native::next_rect();
		return;
	}
	if (the_app == nullptr)
		return;
	if (e.action == buttons::Action::Turn && e.key == buttons::Key::MainKnob && e.detents != 0) {
		InputEv iv;
		iv.kind = InputEv::Kind::Rotary;
		iv.delta = e.detents;
		the_app->post_input(iv);
		return;
	}
	if (e.action == buttons::Action::Press && e.key == buttons::Key::SoftBottomLeft) {
		native::next_rect();
		return;
	}
	if (e.action == buttons::Action::Press) {
		u32 kc = map_hw_key(e.key);
		if (kc != 0) {
			InputEv iv;
			iv.kind = InputEv::Kind::Key;
			iv.keycode = kc;
			iv.down = true;
			the_app->post_input(iv);
			iv.down = false;
			the_app->post_input(iv);
		}
	}
}

// One log line per stroke (never per move: SD writes are slow), then the
// D-pad press for a swipe. Called with a stroke the detector closed.
static void swipe_done(const swipe::Stroke &s)
{
	if (!s.ended || the_app == nullptr)
		return;
	log_msg("touchpad: %s (dx %d, dy %d, %u moves, %u ms, %s, %s, %s)",
	        s.dir == swipe::Dir::None ? "ignored" : swipe::dir_name(s.dir),
	        (int)s.dx, (int)s.dy, (unsigned)s.moves, (unsigned)s.ms,
	        s.by_segments ? "segments" : "points", s.had_down ? "down" : "no down",
	        s.by_idle ? "idle end" : "up");
	u32 kc = s.dir == swipe::Dir::Up ? aa::kKeyUp
	       : s.dir == swipe::Dir::Down ? aa::kKeyDown
	       : s.dir == swipe::Dir::Left ? aa::kKeyLeft
	       : s.dir == swipe::Dir::Right ? aa::kKeyRight : 0;
	if (kc == 0)
		return;
	InputEv p;
	p.kind = InputEv::Kind::Key;
	p.keycode = kc;
	p.down = true;
	the_app->post_input(p);
	p.down = false;
	the_app->post_input(p);
}

static void on_ctrl_cmd(const ctrl::Cmd &c)
{
	if (c.type == ctrl::CmdType::Quit) {
		log_msg("ctrl: QUIT received");
		quit::request(quit::Reason::Done);
		return;
	}
	if (the_app == nullptr)
		return;
	switch (c.type) {
	case ctrl::CmdType::Shown: {
		log_msg("ctrl: SHOWN %d", (int)c.a);
		native::set_visible(c.a != 0);
		InputEv iv;
		iv.kind = InputEv::Kind::Focus;
		iv.down = c.a != 0;
		the_app->post_input(iv);
		break;
	}
	case ctrl::CmdType::Night:
		the_app->set_hmi_night(c.a != 0);
		break;
	case ctrl::CmdType::AudioMgmt:
		caraudio::am_event(c.text, c.a, c.b);
		break;
	case ctrl::CmdType::Rotary: {
		i32 n = c.b <= 0 ? 1 : c.b > 8 ? 8 : c.b;
		InputEv iv;
		iv.kind = InputEv::Kind::Rotary;
		iv.delta = c.a == 0 ? n : -n;
		the_app->post_input(iv);
		break;
	}
	case ctrl::CmdType::KeyPress:
	case ctrl::CmdType::KeyRelease: {
		u32 kc = ctrl_keymap.lookup(c.code);
		if (kc != 0) {
			InputEv iv;
			iv.kind = InputEv::Kind::Key;
			iv.keycode = kc;
			iv.down = c.type == ctrl::CmdType::KeyPress;
			the_app->post_input(iv);
		}
		break;
	}
	case ctrl::CmdType::Touch: {
		if (!g_swipe_on)
			break;
		u32 now = log_ms();
		swipe::Stroke st;
		{
			std::lock_guard<std::mutex> lock(g_swipe_mu);
			if (c.code == 'D')
				g_swipe.down(c.a, c.b, now);
			else if (c.code == 'M')
				g_swipe.move(c.c, c.d, c.a, c.b, now);
			else if (c.code == 'U')
				st = g_swipe.up(c.a, c.b, now);
		}
		swipe_done(st);
		break;
	}
	case ctrl::CmdType::Joystick: {
		u32 kc = ctrl_keymap.joy_key(c.a);
		if (kc != 0) {
			InputEv p;
			p.kind = InputEv::Kind::Key;
			p.keycode = kc;
			p.down = true;
			the_app->post_input(p);
			p.down = false;
			the_app->post_input(p);
		}
		break;
	}
	default:
		break;
	}
}

static bool screen_up = false;          // our displayable is registered

// quit::finish() or quit's hard path (the screen back only: the main thread
// may still be using everything else).
static void teardown(bool hard)
{
	if (hard) {
		native::hard_revert();        // the unit's video path back to 720
		screen_release();
		return;
	}
	ctrl_srv.stop();
	mirror_hmi_logs(true);
	if (the_app != nullptr)
		the_app->stop();              // says bye-bye while the link is up
	caraudio::stop();                 // after the session thread: it feeds the speech
	native::shutdown();               // the stream ends, the video path back to 720
	aoa_host::stop();
	if (screen_up) {
		if (camera::active())
			screen_no_show_on_close();
		screen_close();
	}
	vehicle::stop();
	camera::stop();
	cargps::stop();
	cpumon_stop();
}

int main(int argc, char *argv[])
{
	char path[256];
	Options opt;
	opt.cfg.video_fps = 0;                // video=off: ack at once (25 made the phone queue)

	if (argc < 2 || !parse_args(argc, argv, opt)) {
		std::fprintf(stderr, "usage: %s <sd_path> [audio=0|1|all] [video=800|off] [rect=full|inset|auto|whole] "
		             "[sizein=0|1] [lowlat=0|1] [tff=0|1] [delay1=0|1] [touch=0|1] [hmi=0|1] [keys=aa|rect|off] "
		             "[keys_log=0|1] [swipe=0|1] [swipe_px=N] [swipe_flip=x|y|xy] [drive=auto|lhd|rhd] [tls=chacha|all] [ctrl=0|PORT] [frame_kb=N] "
		             "[lead_ms=N] [fps=N] [gps=0|1] [night=auto|day|night]\n", argv[0]);
		return 2;
	}
	std::signal(SIGPIPE, SIG_IGN);
	g_key_mode = opt.keys;
	g_swipe_on = opt.swipe;
	g_swipe = swipe::Detector(opt.swipe_cfg);
	const char *sd_path = argv[1];
	const char *out_dir = var_dir(sd_path);
	{
		std::lock_guard<std::mutex> lock(g_hmi_log_mu);
		g_out_dir = out_dir;
		g_hmi_mode = opt.hmi;
	}
	keep(out_dir, "android_auto.log", "android_auto.prev.log");
	if (opt.hmi) {
		keep(out_dir, "aa-hmi.log", "aa-hmi.prev.log");
		keep(out_dir, "lsd_aa.log", "lsd_aa.prev.log");
	}
	std::snprintf(path, sizeof(path), "%s/android_auto.log", out_dir);
	if (log_open(path) != 0)
		std::fprintf(stderr, "android_auto: cannot open %s, logging to stdout only\n", path);
	log_set_tap(tail_tap);
	if (opt.drive == DriveSide::Auto) {
		bool lhd = true;
		std::string derr = unit_cfg::read_lhd(lhd);
		if (derr.empty()) {
			opt.cfg.left_hand_drive = lhd;
			log_msg("drive: %s (from MMI3GApplication)", lhd ? "LHD" : "RHD");
		} else {
			opt.cfg.left_hand_drive = true;
			log_msg("drive: LHD fallback (%s)", derr.c_str());
		}
	} else {
		opt.cfg.left_hand_drive = (opt.drive == DriveSide::Lhd);
		log_msg("drive: %s (forced)", opt.cfg.left_hand_drive ? "LHD" : "RHD");
	}
	ctrl_srv.set_default_rht(opt.cfg.left_hand_drive);
	std::string acks_str = opt.cfg.video_fps
	    ? ("paced to " + std::to_string(opt.cfg.video_fps) + " fps")
	    : "at once";
	log_msg("android_auto start, pid=%d, protocol %u.%u, audio %s, video acks %s, location %s, "
	        "night %s",
	        getpid(), opt.cfg.version_major, opt.cfg.version_minor,
	        !opt.cfg.audio ? "off"
	        : opt.cfg.audio_media ? "all (media dropped, guidance and system to the car)"
	        : opt.cfg.audio_guidance ? "guidance and system to the car (media stays on Bluetooth)"
	                                 : "system sounds to the car (the phone plays the rest)",
	        acks_str.c_str(), opt.cfg.location ? "the car's GPS" : "none",
	        opt.night == Night::Auto ? "from the GPS time" : opt.night == Night::Day ? "day" : "night");
	quit::Config qc;
	qc.sd_path = sd_path;                     // no watchdog: runs until SD pull / signal
	qc.cleanup = teardown;
	quit::start(qc);
	cpumon_name_thread("main");
	cpumon_start(kCpuWindowMs, kCpuWarnPct);
	aa::Tls::set_debug(1);            // mbedTLS errors into the log
	{
		std::string chk = aa::chachapoly_self_check();
		log_msg("tls: chachapoly check: %s", chk.empty() ? "ok" : chk.c_str());
	}

	camera::start();                  // before the video: its switch videos wait for the camera
	vehicle::start();                 // live lights, driving status, gear (read-only ch4/ch5)
	if (opt.cfg.location || opt.night == Night::Auto)
		cargps::start();                  // positions, and fallback time for night mode
	opt.video.sd_path = sd_path;
	native::set_video_cb([](bool on) { ctrl_srv.set_video(on); });
	std::string verr = native::start(opt.video);
	if (!verr.empty())
		log_msg("FAIL video: %s; the video is counted and dropped", verr.c_str());
	opt.cfg.video_ack_by_host = opt.video.on && verr.empty();
	if (opt.keys != KeyMode::Off) {
		buttons::Hub &hub = *new buttons::Hub;   // never freed (buttons/hub.h)
		hub.set_logging(opt.keys_log);
		hub.subscribe(on_button, "android_auto");
		hub.listen();
	}
	if (opt.ctrl_port != 0) {
		std::string cerr = ctrl_srv.start(opt.ctrl_port, on_ctrl_cmd);
		if (!cerr.empty())
			log_msg("WARN ctrl: %s", cerr.c_str());
	}

	std::string cert = slurp(std::string(sd_path) + "/aa/headunit.crt");
	std::string key = slurp(std::string(sd_path) + "/aa/headunit.key");
	if (cert.empty() || key.empty())
		log_msg("FAIL: no head unit certificate in aa/ on the card (make sd puts it there)");
	else
		log_msg("head unit certificate: %zu + %zu bytes", cert.size(), key.size());

	bool shown = false;
	if (opt.hmi) {
		log_msg("screen: hmi=1 (headless, HMI owns display)");
		screen_up = false;
		native::screen_released(true);
	} else {
		// our first show would cover the rear camera
		while (camera::active() && !quit::stopping())
			usleep(100 * 1000);
		screen_set_partial(1);
		shown = screen_open() == 0;
		screen_up = shown;
		if (!shown)
			log_msg("FAIL screen; running headless (log only)");
		native::screen_released(!shown);
	}
	camera::Takeover takeover;

	update([&](Status &st) {
		if (opt.cfg.video_ack_by_host)
			std::snprintf(st.pace_label, sizeof(st.pace_label), "by the stream");
		else if (opt.cfg.video_fps)
			std::snprintf(st.pace_label, sizeof(st.pace_label), "%u fps", opt.cfg.video_fps);
		else
			std::snprintf(st.pace_label, sizeof(st.pace_label), "off");
	});
	App app(opt, cert, key);
	the_app = &app;
	{
		caraudio::Config ac = opt.car_audio;
		ac.speech = opt.cfg.audio && (opt.cfg.audio_guidance || opt.cfg.audio_media);
		ac.mic = opt.cfg.mic;
		if (ac.speech || ac.mic)
			caraudio::start(
			    ac, [](const std::string &l) { return ctrl_srv.send_line(l); },
			    [](const i16 *p, usize n) {
				    if (the_app != nullptr)
					    the_app->mic_in(p, n);
			    });
	}
	aoa_host::Config usb = kUsb;
	usb.sd_path = sd_path;
	bool running = !cert.empty() && !key.empty() && app.start() && aoa_host::start(usb, app);
	if (!running)
		update([](Status &st) {
			st.phase = aa::Phase::Failed;
			st.stats.error = "no head unit certificate on the card (aa/headunit.crt, .key)";
		});

	unsigned last_version = ~0u, last_tail = ~0u, last_draw = 0;
	unsigned last_hmi_mirror = log_ms();
	int last_done = -1;
	int last_sent_done = -1;
	bool last_sent_failed = false;
	unsigned step_t0 = 0;
	bool was_ctrl_connected = false;
	while (!quit::stopping()) {
		if (opt.hmi) {
			bool now_connected = ctrl_srv.has_client();
			if (was_ctrl_connected && !now_connected) {
				log_msg("ctrl: client disconnected while hmi=1; hiding video");
				native::set_visible(false);
				caraudio::hmi_gone();
			}
			was_ctrl_connected = now_connected;
			if (log_ms() - last_hmi_mirror >= kHmiLogMirrorMs) {
				last_hmi_mirror = log_ms();
				mirror_hmi_logs(false);
			}
		}
		// the video takes the screen (vout replaces what the layer manager
		// shows); the status page comes back when it ends
		if (shown && native::active() && screen_up) {
			log_msg("screen: closed for the video");
			screen_close();
			screen_up = false;
			native::screen_released(true);
		} else if (shown && !native::active() && !screen_up) {
			log_msg("screen: back after the video");
			native::screen_released(false);
			screen_up = screen_open() == 0;
			if (!screen_up) {
				log_msg("FAIL screen: could not open it again; headless from now on");
				shown = false;
				native::screen_released(true);
			}
			last_version = ~0u;               // redraw
		}
		using Action = camera::Takeover::Action;
		switch (takeover.tick(screen_up, camera::active(), camera::clear(), log_ms())) {
		case Action::Retake:
			log_msg("screen: the rear camera has gone: back");
			screen_show_again();
			break;
		case Action::ShowAgain:
			screen_show_again();
			break;
		case Action::GiveBack:
			log_msg("screen: the rear camera started as the screen came back: the camera goes first");
			screen_give_back_to_camera();
			break;
		case Action::None:
			break;
		}
		if (g_swipe_on) {
			// a stroke with no up ends after swipe.h's idle_ms
			swipe::Stroke st;
			{
				std::lock_guard<std::mutex> lock(g_swipe_mu);
				st = g_swipe.idle(log_ms());
			}
			swipe_done(st);
		}
		Status s = snapshot();
		unsigned tv = tail_version.load();
		int done = done_steps(s);
		bool failed = s.phase == aa::Phase::Failed;
		if (done != last_done) {
			last_done = done;
			step_t0 = log_ms();
		}
		if (done != last_sent_done || failed != last_sent_failed) {
			// aa_hmi's connect-a-phone page shows the steps (ctrl PROGRESS)
			last_sent_done = done;
			last_sent_failed = failed;
			int cur = done < kNumSteps ? done : kNumSteps - 1;
			ctrl_srv.push_progress(done, kNumSteps, failed,
			                       done >= kNumSteps && !failed ? "Connected" : kSteps[cur].name);
		}
		if (screen_up && (s.version != last_version || tv != last_tail || log_ms() - last_draw >= 1000)) {
			last_version = s.version;
			last_tail = tv;
			last_draw = log_ms();
			render(screen_canvas(), s, tail_snapshot(), (log_ms() - step_t0) / 1000);
			screen_present();
		}
		usleep(100 * 1000);
	}

	quit::finish();
	the_app = nullptr;
	log_set_tap(nullptr);
	log_msg("android_auto exit (stop reason: %s)", quit::name(quit::poll()));
	log_close();
	return 0;
}

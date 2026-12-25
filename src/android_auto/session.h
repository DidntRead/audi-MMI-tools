// session.h - one Android Auto session, head unit side: everything between
// "the accessory's bulk pipes are open" and "the phone has gone".
//
//   1. VERSION_REQUEST (1.1) -> the phone's VERSION_RESPONSE
//   2. TLS handshake in ENCAPSULATED_SSL messages (tls.h), then
//      AUTH_COMPLETE; everything after this is encrypted
//   3. SERVICE_DISCOVERY_REQUEST (the phone's name) -> our services:
//      video sink (H.264 Baseline 800x480 30 fps), optionally three audio
//      sinks (media 48 kHz stereo, guidance + system 16 kHz mono), sensors
//      (driving status, night mode, optionally location), input (touch
//      screen 800x480 + keys)
//   4. the phone opens each channel (CHANNEL_OPEN_REQUEST -> OK), sets up
//      each media sink (SETUP -> CONFIG ready, max 1 unacked), starts it
//      and streams; every media message is acked. Video frames are acked
//      no faster than Config::video_fps (ack pacing): the phone sends the
//      next frame only after the ack, so it can't send faster than that
//      (Android Auto offers only 30 and 60 fps; the DM642 path wants a
//      steady 25)
//   5. pings both ways, audio / navigation / video focus always granted,
//      sensors: driving status fixed at parked (unrestricted), night mode
//      from set_night() (day until the app says otherwise), sent again on
//      every change; with Config::location, each set_location() once the
//      phone has asked for it
//   6. touch input from the app (touch()), in video pixels
//
// Pure C++ over tls.h: no USB, no threads. The app feeds it the bytes from
// bulk IN (rx), calls tick() regularly and gets back what to write to bulk
// OUT and the media through Host. One thread at a time.
//
// Message ids and field numbers: aasdk's aap_protobuf/*.proto
// (docs/android-auto.md).
#ifndef ANDROID_AUTO_SESSION_H
#define ANDROID_AUTO_SESSION_H

#include <cstddef>
#include "types.h"
#include <string>
#include <vector>

#include "aa_types.h"
#include "frame.h"
#include "tls.h"

namespace aa {

enum class Phase {
	Idle,        // not started
	Version,     // VERSION_REQUEST sent
	Handshake,   // TLS
	Discovery,   // AUTH_COMPLETE sent, waiting for SERVICE_DISCOVERY_REQUEST
	Running,     // services advertised; channels open as the phone wants
	Ended,       // the phone said bye-bye
	Failed,      // see Stats::error
};
const char *phase_name(Phase p);

// VideoCodecResolutionType for a w x h video: 1 = 800x480, 2 = 1280x720,
// 3 = 1920x1080, 4 = 2560x1440, 5 = 3840x2160; 0: not one of them.
unsigned video_resolution(unsigned w, unsigned h);

struct Config {
	u16    version_major = 1;
	u16    version_minor = 6;
	bool        audio = true;          // advertise the three audio sinks
	// With audio: also media and guidance (false: system sounds only, so
	// the phone plays music and navigation itself; open-headunit's Self
	// Mode does the same, the phone app's Android Auto mode too).
	bool        audio_media = true;
	// With audio: also the guidance sink (16 kHz mono), without media.
	bool        audio_guidance = false;
	// Microphone data: the phone's MICROPHONE_REQUEST open is answered
	// and mic_data() is sent (false: answered, and nothing comes).
	bool        mic = false;
	unsigned    dpi = 140;
	unsigned    ping_ms = 1000;
	// Video frame acks at most this many per second, held back in tick()
	// until due (0: acked at once, as every other media message).
	unsigned    video_fps = 25;
	// Video frames are not acked by the session: the app acks each one
	// with ack_video() when it can take the next (video_fps then unused).
	// The phone sends the next frame only after the ack (max unacked 1).
	bool        video_ack_by_host = false;
	// Pixels of the 800x480 video the phone leaves black (VideoConfiguration
	// width_margin / height_margin): the car UI is drawn in the rest,
	// centred unless ui_config is set.
	unsigned    margin_w = 0, margin_h = 0;
	// Also send VideoConfiguration ui_config (field 11) with margins right
	// margin_w / bottom margin_h: Android Auto then puts its UI area in the
	// top-left corner instead of centring it.
	bool        ui_config = false;
	// VideoConfiguration pixel_aspect_ratio_e4 (field 8), 0 = not sent.
	unsigned    pixel_aspect_e4 = 0;
	// The video Android Auto sends, also the touch screen's size: one of
	// video_resolution()'s sizes (others fall back to 800x480).
	unsigned    video_w = 800, video_h = 480;
	// Advertise a touchscreen in InputSourceService (false for rotary-only MMI UI).
	bool        touch_screen = true;
	// Driver position in ServiceDiscoveryResponse (field 6: 0 = left, 1 = right).
	bool        left_hand_drive = true;
	// Offer only ChaCha20-Poly1305 TLS ciphersuites (default true; tls=all
	// selects AES-128-GCM with MBEDTLS_GCM_LARGE_TABLE).
	bool        tls_chacha_only = true;
	std::string display_name = "MMI 3G+";
	// Offer a location sensor (SENSOR_LOCATION): the app feeds positions
	// with Session::set_location().
	bool        location = false;
	// Offer gear sensor (8), Navigation Status (ch 9), Media Status (ch 10).
	// Default false keeps existing test_session --pb wire compatibility with aasdk.
	bool        gear = false;
	bool        nav_status = false;
	bool        media_status = false;
};

// One position for Android Auto (LocationData.proto's units). kNone: the
// field is left out.
struct Location {
	static constexpr i32 kNone = (-2147483647 - 1);
	i32 lat_e7 = 0, lon_e7 = 0;      // 1e-7 degree
	u32 accuracy_mm = 0;             // 0: left out
	i32 altitude_cm = kNone;
	i32 speed_mm_s = kNone;
	i32 bearing_e6 = kNone;          // 1e-6 degree, clockwise from north
};

// TouchEvent.proto PointerAction
enum class Touch : unsigned {
	Down = 0,
	Up = 1,
	Moved = 2,
	PointerDown = 5,
	PointerUp = 6,
};

struct Pointer {
	unsigned x, y;     // video pixels, 0..video_w-1 x 0..video_h-1
	unsigned id;
};

struct Stats {
	std::string phone;               // device_name from the discovery request
	std::string label;               // label_text
	std::string suite;               // TLS version + cipher suite
	std::string error;               // why Failed
	u32    open_channels = 0;   // bit n: channel n opened
	i32     video_session = -1;  // from START, -1 none yet
	bool        video_started = false;
	u64    video_frames = 0, video_bytes = 0, video_configs = 0;
	// ack pacing: frame acks that had to wait for their turn, and how long
	u64    acks_held = 0, ack_wait_ms_sum = 0;
	unsigned    ack_wait_ms_max = 0;
	// Frame age: our arrival time minus the phone's timestamp, relative to
	// the smallest seen (the phone's clock is its own, so only changes
	// mean something). Growing = frames wait longer on the phone side.
	unsigned    age_ms = 0, age_ms_max = 0;
	u64    audio_bytes[3] = {};  // media, guidance, system
	u64    rx_bytes = 0, tx_bytes = 0, rx_frames = 0;
	unsigned    pings_sent = 0, pongs = 0, pings_answered = 0;
	unsigned    last_rtt_ms = 0;
	unsigned    handshake_ms = 0;    // the TLS handshake, from the first ClientHello
	unsigned    unknown = 0;         // messages we had no handler for
	unsigned    touches = 0;         // touch reports sent
	u32         keys = 0;            // key reports sent
	u32         rotaries = 0;        // rotary reports sent
	u32         nav_msgs = 0;        // navigation status messages received
	u32         media_msgs = 0;      // media status/metadata messages received
	u64    locations = 0;       // positions sent (set_location)
	u32    recoveries = 0;      // times back in step after lost USB data
	u32    records_lost = 0;    // TLS records skipped in those
	u64    mic_bytes = 0;       // microphone PCM sent
	u32    mic_opens = 0;       // MICROPHONE_REQUEST open
};

class Host {
public:
	virtual ~Host() = default;
	// Bytes for bulk OUT, in order.
	virtual void send(const u8 *p, usize n) = 0;
	virtual void phase(Phase, const std::string & /*detail*/) {}
	// H.264 Annex-B: codec config (SPS/PPS) or a frame, ts in us (0 if none).
	virtual void video(const u8 *, usize, u64 /*ts_us*/, bool /*config*/) {}
	// PCM on one of the audio channels.
	virtual void audio(u8 /*channel*/, const u8 *, usize) {}
	// The phone's STOP on an audio channel: the piece is over.
	virtual void audio_stop(u8 /*channel*/) {}
	// The phone opens (true) or closes its microphone.
	virtual void mic(bool /*open*/) {}
	// Navigation status / turn / distance / destination / current road (ch 9).
	virtual void nav(const NavEvent &) {}
	// Media playback status and metadata (ch 10).
	virtual void media_status(const MediaStatus &) {}
	virtual void media_meta(const MediaMeta &) {}
	// Phone's audio focus request (control msg 18).
	virtual void audio_focus_req(u32 /*type*/) {}
	// Phone's video focus request (video ch msg 0x8007). Return true to grant
	// VIDEO_FOCUS_NATIVE (mode 2) and switch back to the car's native UI.
	virtual bool video_focus_req(u32 /*mode*/, u32 /*reason*/) { return false; }
	// Milliseconds, monotonic (pings, handshake time).
	virtual unsigned now_ms() = 0;
};

class Session {
public:
	Session(const Config &cfg, Host &host);

	// Sets up TLS with the head unit certificate and sends VERSION_REQUEST.
	// false: Failed (Stats::error says why).
	bool start(const std::string &cert_pem, const std::string &key_pem);
	// Bytes read from bulk IN, any boundaries.
	void rx(const u8 *p, usize n);
	// Pings and paced video acks; call at least every ms_to_next() ms.
	void tick();
	// ms until tick() has something due (a held video ack), at most limit.
	unsigned ms_to_next(unsigned limit) const;
	// Tell the phone we are going (BYEBYE_REQUEST), if the session is up.
	void bye();
	// Whether the session failed after sending the phone a TLS alert (a
	// record from the phone would not decrypt): the phone may end its
	// session and re-enumerate by itself.
	bool alert_sent() const { return alert_sent_; }
	// A touch event (INPUT_REPORT): every pointer down, `index` the one the
	// action is about (PointerDown / PointerUp). Ignored until the phone
	// has opened the input channel.
	void touch(Touch action, unsigned index, const Pointer *p, usize n);
	// A key event (INPUT_REPORT field 4) or rotary detent delta (field 6).
	void key(u32 keycode, bool down, bool longpress = false);
	void rotary(i32 delta);
	// With Config::video_ack_by_host: video frames received and not yet
	// acked, and the ack for the oldest of them.
	unsigned video_unacked() const { return host_unacked_; }
	void ack_video();
	// Ask the phone for a new IDR: video focus native, then projected
	// again (unsolicited). The phone restarts its encoder, which starts
	// with an IDR [unverified]. Ignored until the video channel is open.
	void request_idr();
	// 16 kHz mono S16 from the car's microphone; sent only while the phone
	// has the microphone open (Config::mic).
	void mic_data(const i16 *p, usize n, u64 ts_us);
	bool mic_open() const { return mic_open_; }
	// Video focus notification (true = projected, false = native).
	void set_video_focus(bool projected);
	// Audio focus notification (control msg 19).
	void set_audio_focus(u32 state);
	// Night mode for Android Auto (its dark map and UI). Kept for the
	// phone's sensor request; once it has asked, a change is sent at once.
	void set_night(bool night);
	// Driving status bitmask (0 = unrestricted, 31 = fully restricted).
	void set_driving_status(u32 status);
	// Gear (kGearDrive/kGearPark/kGearReverse), sent when Config::gear is enabled.
	void set_gear(u32 gear);
	// A new position (Config::location). Sent at once if the phone has
	// asked for locations, else dropped: an old position is no use later.
	void set_location(const Location &l);

	Phase phase() const { return phase_; }
	const Stats &stats() const { return stats_; }

	// For tests: the service discovery response we send.
	std::vector<u8> discovery_response() const;

private:
	void set_phase(Phase p, const std::string &detail);
	void fail(const std::string &why);
	void send_msg(u8 ch, u8 flags, u16 id, const u8 *body, usize n);
	void send_msg(u8 ch, u8 flags, u16 id, const std::vector<u8> &body)
	{
		send_msg(ch, flags, id, body.data(), body.size());
	}
	void on_frame(const aap::Frame &f);
	void on_message(u8 ch, u8 flags, const std::vector<u8> &m);
	void on_control(u16 id, const u8 *p, usize n);
	void on_handshake(const u8 *p, usize n);
	void on_channel_open(u8 ch, const u8 *p, usize n);
	void on_media(u8 ch, u16 id, const u8 *p, usize n);
	void on_sensor(u16 id, const u8 *p, usize n);
	void on_input(u16 id, const u8 *p, usize n);
	void on_nav(u16 id, const u8 *p, usize n);
	void on_media_status(u16 id, const u8 *p, usize n);
	void send_night();
	void send_driving_status();
	void send_gear();
	void send_video_focus(u64 mode = 1, bool unsolicited = false);
	void ack_media(u8 ch);
	void video_frame_in(u64 ts_us);
	void send_due_acks();
	bool channel_known(u8 ch) const;
	void log_unknown(u8 ch, u16 id, usize n);

	Config         cfg_;
	Host          &host_;
	Tls            tls_;
	aap::Decoder   decoder_;
	aap::Assembler assembler_;
	Phase          phase_ = Phase::Idle;
	Stats          stats_;
	i32        media_session_[256];
	bool       mic_open_ = false;
	unsigned       handshake_t0_ = 0;
	unsigned       last_ping_ = 0;
	unsigned       last_pong_ = 0;
	bool           pong_warned_ = false;
	bool           night_ = false;
	bool           night_asked_ = false; // the phone's SENSOR_REQUEST for night mode came
	u32            driving_status_ = 0;
	bool           driving_asked_ = false;
	u32            gear_ = 0;
	bool           gear_known_ = false;
	bool           gear_asked_ = false;
	bool           location_asked_ = false;
	// ack pacing (times in us of now_ms())
	unsigned       host_unacked_ = 0;   // video_ack_by_host: frames the app hasn't acked
	unsigned       acks_due_ = 0;       // video frame acks held back
	u64       next_ack_us_ = 0;    // when the first of them is due
	u64       held_since_us_ = 0;  // when it arrived
	bool           age_known_ = false;
	i64        age_min_ = 0;
	std::vector<u8> plain_;     // scratch: a frame's plaintext
	// the last bulk IN reads (size, now_ms()), for the decrypt failure log
	static constexpr unsigned kRxRing = 12;
	u32            rx_ring_n_[kRxRing] = {};
	unsigned       rx_ring_ms_[kRxRing] = {};
	unsigned       rx_ring_pos_ = 0;
	// encrypted frames before our TLS handshake ended: left over from the
	// phone's previous session on this link (dropped, counted)
	unsigned       stale_frames_ = 0;
	unsigned       stale_since_ = 0;
	usize          stale_bytes_ = 0;
	bool           alert_sent_ = false;
	void log_decrypt_fail(const aap::Frame &f);
	bool           recovering_ = false;  // after a record failed: skipping to the next good one
	unsigned       recover_t0_ = 0;
	unsigned       recover_tries_ = 0;
	u64            recover_skipped0_ = 0;
	void begin_recovery();
	void end_recovery(unsigned lost);
	void give_up_recovery(const char *why);
};

} // namespace aa

#endif

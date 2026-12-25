// car_audio.cpp - see car_audio.h.
#include "car_audio.h"

#include "mono_cond.h"
#include "pcm.h"
#include "types.h"

#include <cstring>
#include <ctime>
#include <mutex>
#include <thread>
#include <vector>

#include <sys/asoundlib.h>

// In sdk/include/sys/asoundlib.h too; repeated for an mmi-sdk image built
// before it was added there (the unit's libasound.so.2 exports it).
extern "C" ssize_t snd_pcm_plugin_read(snd_pcm_t *handle, void *buffer, size_t size);  // types-ok

extern "C" {
#include "cpumon.h"
#include "log.h"
}

namespace caraudio {

namespace {

constexpr usize kFragSamples = 1024;       // 46 ms at 22050 Hz
constexpr unsigned kAheadMs = 200;         // written ahead of the clock at most
constexpr unsigned kEndQuietMs = 120;      // no data for this long: what is queued plays
constexpr unsigned kConnWaitMs = 1500;     // for the connection before playing anyway
constexpr unsigned kOpenTries = 10;        // 100 ms apart, while SSSProcess has the device
constexpr unsigned kQueueSeconds = 12;
constexpr usize kMicChunk = 320;           // 20 ms at 16 kHz per message to the phone
constexpr unsigned kMicLevelsMs = 2000;    // when the channel levels are logged

enum class ConnState { None, Asked, Started, Faded };

const char *conn_name(ConnState s)
{
	switch (s) {
	case ConnState::None:    return "none";
	case ConnState::Asked:   return "asked";
	case ConnState::Started: return "started";
	case ConnState::Faded:   return "faded in";
	}
	return "?";
}

struct State {
	Config  cfg;
	LineOut am;
	MicOut  mic_out;

	std::mutex mu;
	MonoCond   out_cond, mic_cond;
	bool       quitting = false;
	bool       running = false;

	pcm::SpeechQueue *q[kStreams] = {};
	pcm::Resampler   *rs[kStreams] = {};
	unsigned          last_push[kStreams] = {};
	u64               in_samples[kStreams] = {};

	bool      mic_on = false;
	ConnState out_conn = ConnState::None;
	ConnState mic_conn = ConnState::None;

	std::thread out_thr, mic_thr;
};

State g;

void nap(unsigned ms)
{
	struct timespec ts = {(time_t)(ms / 1000), (long)(ms % 1000) * 1000000L};
	nanosleep(&ts, nullptr);
}

// true: aa_hmi got it (an answer may come)
bool send_am(char kind, int conn)
{
	if (conn <= 0 || !g.am)
		return false;
	char b[32];
	std::snprintf(b, sizeof(b), "AM %c %d\n", kind, conn);
	return g.am(b);
}

const char *why_name(int why)
{
	switch (why) {
	case 0:                          return "not set";
	case SND_PCM_PARAMS_BAD_MODE:    return "bad mode";
	case SND_PCM_PARAMS_BAD_START:   return "bad start mode";
	case SND_PCM_PARAMS_BAD_STOP:    return "bad stop mode";
	case SND_PCM_PARAMS_BAD_FORMAT:  return "bad format";
	case SND_PCM_PARAMS_BAD_RATE:    return "bad rate";
	case SND_PCM_PARAMS_BAD_VOICES:  return "bad voices";
	case SND_PCM_PARAMS_NO_CHANNEL:  return "no channel (in use?)";
	}
	return "?";
}

// Opens and sets up one io-audio device for S16_LE: with a bounded
// fragment count first (mmi3g-endgame found io-audio wants one), then with
// hello5's unbounded one, which worked on this unit for playback. nullptr
// on failure, logged when `loud`.
snd_pcm_t *open_dev(int card, int dev, bool capture, u32 rate, unsigned voices, int frag_bytes,
                    const char *what, bool loud)
{
	snd_pcm_t *h = nullptr;
	int rc = snd_pcm_open(&h, card, dev, capture ? SND_PCM_OPEN_CAPTURE : SND_PCM_OPEN_PLAYBACK);
	if (rc < 0) {
		if (loud)
			log_msg("%s: open card %d device %d: %s", what, card, dev, snd_strerror(rc));
		return nullptr;
	}
	snd_pcm_plugin_set_disable(h, PLUGIN_DISABLE_MMAP);
	static const int kFragsMax[] = {4, -1};
	int channel = capture ? SND_PCM_CHANNEL_CAPTURE : SND_PCM_CHANNEL_PLAYBACK;
	for (usize t = 0; t < sizeof(kFragsMax) / sizeof(kFragsMax[0]); t++) {
		snd_pcm_channel_params_t p;
		std::memset(&p, 0, sizeof(p));
		p.channel = channel;
		p.mode = SND_PCM_MODE_BLOCK;
		p.interleave = 1;
		p.format = SND_PCM_SFMT_S16_LE;
		p.rate = (i32)rate;
		p.voices = (i32)voices;
		p.start_mode = SND_PCM_START_DATA;
		p.stop_mode = SND_PCM_STOP_STOP;
		p.frag_size = frag_bytes;
		p.frags_min = 1;
		p.frags_max = kFragsMax[t];
		rc = snd_pcm_plugin_params(h, &p);
		if (rc < 0) {
			log_msg("%s: card %d device %d: params (%u Hz, %u ch, frags_max %d) refused: %s, "
			        "why %d (%s)", what, card, dev, (unsigned)rate, voices, kFragsMax[t],
			        snd_strerror(rc), p.why_failed, why_name(p.why_failed));
			continue;
		}
		rc = snd_pcm_plugin_prepare(h, channel);
		if (rc < 0) {
			log_msg("%s: card %d device %d: prepare: %s", what, card, dev, snd_strerror(rc));
			break;
		}
		log_msg("%s: card %d device %d open: %u Hz, %u ch, %d-byte fragments, frags_max %d", what,
		        card, dev, (unsigned)rate, voices, frag_bytes, kFragsMax[t]);
		return h;
	}
	snd_pcm_close(h);
	return nullptr;
}

// --- speech out ---

// With g.mu held: whether a piece can start (the queue's own rule).
bool speech_ready()
{
	for (int s = 0; s < kStreams; s++) {
		usize have = g.q[s]->queued();
		usize prebuf = (usize)g.cfg.out_rate * g.cfg.prebuf_ms / 1000;
		if (have > 0 && (have >= prebuf || g.q[s]->ended()))
			return true;
	}
	return false;
}

void play_piece()
{
	const Config &c = g.cfg;
	snd_pcm_t *h = nullptr;
	for (unsigned i = 0; i < kOpenTries && h == nullptr; i++) {
		h = open_dev(c.out_card, c.out_dev, false, c.out_rate, 1, (int)(kFragSamples * 2), "speech",
		             i == 0 || i + 1 == kOpenTries);
		if (h == nullptr)
			nap(100);
	}
	if (h == nullptr) {
		std::lock_guard<std::mutex> lock(g.mu);
		usize lost = g.q[0]->queued() + g.q[1]->queued();
		g.q[0]->clear();
		g.q[1]->clear();
		log_msg("speech: no device, %zu samples (%u ms) dropped", lost,
		        (unsigned)(lost * 1000 / c.out_rate));
		return;
	}
	unsigned t0 = log_ms();
	{
		std::lock_guard<std::mutex> lock(g.mu);
		g.out_conn = ConnState::Asked;
	}
	bool asked = send_am('R', c.out_conn);
	// wait for the connection: written before it, the start would be lost
	unsigned conn_ms = 0;
	ConnState got = ConnState::None;
	{
		std::unique_lock<std::mutex> lock(g.mu);
		g.out_cond.wait_ms(lock, asked ? kConnWaitMs : 0, [] {
			return g.quitting || g.out_conn == ConnState::Started || g.out_conn == ConnState::Faded;
		});
		got = g.out_conn;
		conn_ms = log_ms() - t0;
	}
	if (!asked)
		log_msg("speech: no aa_hmi to ask for connection %d, playing without it", c.out_conn);
	else if (got != ConnState::Started && got != ConnState::Faded)
		log_msg("speech: connection %d not up after %u ms (%s), playing anyway", c.out_conn, conn_ms,
		        conn_name(got));

	i16 a[kFragSamples], b[kFragSamples], mix[kFragSamples];
	unsigned start = log_ms();
	u64 written = 0, real = 0;
	unsigned short_writes = 0;
	for (;;) {
		bool ha, hb;
		{
			std::lock_guard<std::mutex> lock(g.mu);
			if (g.quitting)
				break;
			ha = g.q[kGuidance]->pull(a, kFragSamples);
			hb = g.q[kSystem]->pull(b, kFragSamples);
		}
		if (!ha && !hb)
			break;
		bool any = false;
		for (usize i = 0; i < kFragSamples; i++) {
			i32 x = (ha ? a[i] : 0) + (hb ? b[i] : 0);
			x = x * (i32)c.gain / 100;
			mix[i] = (i16)(x > 32767 ? 32767 : x < -32768 ? -32768 : x);
			any = any || mix[i] != 0;
		}
		if (any)
			real += kFragSamples;
		isize w = snd_pcm_plugin_write(h, mix, sizeof(mix));
		if (w < (isize)sizeof(mix)) {
			short_writes++;
			snd_pcm_plugin_prepare(h, SND_PCM_CHANNEL_PLAYBACK);
		}
		written += kFragSamples;
		// stay at most kAheadMs ahead of the clock (the device may take
		// more than it plays)
		unsigned played_ms = (unsigned)(written * 1000 / c.out_rate);
		unsigned el = log_ms() - start;
		if (played_ms > el + kAheadMs)
			nap(played_ms - el - kAheadMs / 2);
	}
	snd_pcm_plugin_playback_drain(h);
	snd_pcm_close(h);
	send_am('X', c.out_conn);
	ConnState end;
	{
		std::lock_guard<std::mutex> lock(g.mu);
		end = g.out_conn;
		g.out_conn = ConnState::None;
	}
	log_msg("speech: piece of %u ms (%u ms of sound), connection %d %s after %u ms, %s at the end, "
	        "%u short writes", (unsigned)(written * 1000 / c.out_rate),
	        (unsigned)(real * 1000 / c.out_rate), c.out_conn, conn_name(got), conn_ms, conn_name(end),
	        short_writes);
}

void out_loop()
{
	cpumon_name_thread("speech");
	for (;;) {
		{
			std::unique_lock<std::mutex> lock(g.mu);
			for (;;) {
				if (g.quitting)
					return;
				unsigned now = log_ms();
				for (int s = 0; s < kStreams; s++)
					if (g.q[s]->queued() > 0 && !g.q[s]->ended() &&
					    now - g.last_push[s] >= kEndQuietMs)
						g.q[s]->end();
				if (speech_ready())
					break;
				g.out_cond.wait_ms(lock, 50, [] { return g.quitting; });
			}
		}
		play_piece();
	}
}

// --- microphone in ---

void capture()
{
	const Config &c = g.cfg;
	int cards[2] = {c.mic_card, -1};
	if (c.mic_card < 0) {
		cards[0] = 1;   // pcmC1D0c in the firmware's SSS and PSS configs
		cards[1] = 0;   // where MMI-3G-Plus-reloaded found it
	}
	usize frame_bytes = 2 * c.mic_voices;
	int frag = (int)(128 * frame_bytes);          // 128 frames, as SSSProcess reads
	snd_pcm_t *h = nullptr;
	int card = -1;
	for (int k = 0; k < 2 && h == nullptr; k++) {
		if (cards[k] < 0)
			continue;
		h = open_dev(cards[k], c.mic_dev, true, c.mic_rate, c.mic_voices, frag, "mic", true);
		card = cards[k];
	}
	if (h == nullptr) {
		log_msg("mic: no capture device, the phone gets no sound");
		std::unique_lock<std::mutex> lock(g.mu);
		while (!g.quitting && g.mic_on)
			g.mic_cond.wait_ms(lock, 500, [] { return g.quitting || !g.mic_on; });
		return;
	}
	{
		std::lock_guard<std::mutex> lock(g.mu);
		g.mic_conn = ConnState::Asked;
	}
	send_am('R', c.mic_conn);

	std::vector<i16> buf((usize)frag / 2), one, out;
	pcm::Resampler rs(c.mic_rate, 16000);
	pcm::Levels levels;
	bool levels_logged = false;
	unsigned t0 = log_ms();
	u64 reads = 0, sent = 0;
	unsigned errors = 0;
	for (;;) {
		{
			std::lock_guard<std::mutex> lock(g.mu);
			if (g.quitting || !g.mic_on)
				break;
		}
		isize rd = snd_pcm_plugin_read(h, buf.data(), (usize)frag);
		if (rd < (isize)frame_bytes) {
			if (++errors == 1 || errors % 50 == 0)
				log_msg("mic: read returned %d (%u errors)", (int)rd, errors);
			if (errors > 200)
				break;
			snd_pcm_plugin_prepare(h, SND_PCM_CHANNEL_CAPTURE);
			nap(5);
			continue;
		}
		reads++;
		usize frames = (usize)rd / frame_bytes;
		levels.add(buf.data(), frames, c.mic_voices);
		one.clear();
		pcm::pick_channel(buf.data(), frames, c.mic_voices, c.mic_chan, one);
		rs.run(one.data(), one.size(), out);
		if (out.size() >= kMicChunk) {
			pcm::gain(out, c.mic_gain);
			if (g.mic_out)
				g.mic_out(out.data(), out.size());
			sent += out.size();
			out.clear();
		}
		if (!levels_logged && log_ms() - t0 >= kMicLevelsMs) {
			levels_logged = true;
			char line[160];
			usize lp = 0;
			for (unsigned ch = 0; ch < levels.voices() && lp + 12 < sizeof(line); ch++)
				lp += (usize)std::snprintf(line + lp, sizeof(line) - lp, " %u:%u", ch, levels.mean(ch));
			line[lp] = 0;
			log_msg("mic: mean level per channel over %u ms (0-based, sending %u):%s",
			        log_ms() - t0, c.mic_chan, line);
		}
	}
	snd_pcm_close(h);
	send_am('X', c.mic_conn);
	ConnState conn;
	{
		std::lock_guard<std::mutex> lock(g.mu);
		conn = g.mic_conn;
		g.mic_conn = ConnState::None;
	}
	log_msg("mic: card %d closed after %u ms: %llu reads, %llu ms sent, %u read errors, "
	        "connection %d %s", card, log_ms() - t0, (unsigned long long)reads,
	        (unsigned long long)(sent / 16), errors, c.mic_conn, conn_name(conn));
}

void mic_loop()
{
	cpumon_name_thread("mic");
	for (;;) {
		{
			std::unique_lock<std::mutex> lock(g.mu);
			while (!g.quitting && !g.mic_on)
				g.mic_cond.wait_ms(lock, 1000, [] { return g.quitting || g.mic_on; });
			if (g.quitting)
				return;
		}
		capture();
	}
}

} // namespace

void start(const Config &cfg, LineOut am, MicOut mic)
{
	if (g.running)
		return;
	g.cfg = cfg;
	g.am = std::move(am);
	g.mic_out = std::move(mic);
	usize cap = (usize)cfg.out_rate * kQueueSeconds;
	usize prebuf = (usize)cfg.out_rate * cfg.prebuf_ms / 1000;
	usize idle = (usize)cfg.out_rate * cfg.idle_ms / 1000;
	for (int s = 0; s < kStreams; s++) {
		g.q[s] = new pcm::SpeechQueue(prebuf, idle, cap);
		g.rs[s] = new pcm::Resampler(16000, cfg.out_rate);
	}
	g.quitting = false;
	try {
		if (cfg.speech)
			g.out_thr = std::thread(out_loop);
		if (cfg.mic)
			g.mic_thr = std::thread(mic_loop);
	} catch (const std::system_error &e) {
		log_msg("car audio: thread: %s", e.what());
	}
	g.running = true;
	log_msg("car audio: speech %s (card %d device %d, %u Hz, connection %d, prebuf %u ms, idle %u ms), "
	        "mic %s (card %s device %d, %u Hz x %u, channel %u, connection %d)",
	        cfg.speech ? "on" : "off", cfg.out_card, cfg.out_dev, (unsigned)cfg.out_rate, cfg.out_conn,
	        cfg.prebuf_ms, cfg.idle_ms, cfg.mic ? "on" : "off",
	        cfg.mic_card < 0 ? "1 then 0" : std::to_string(cfg.mic_card).c_str(), cfg.mic_dev,
	        (unsigned)cfg.mic_rate, cfg.mic_voices, cfg.mic_chan, cfg.mic_conn);
}

void stop()
{
	if (!g.running)
		return;
	{
		std::lock_guard<std::mutex> lock(g.mu);
		g.quitting = true;
	}
	g.out_cond.notify();
	g.mic_cond.notify();
	if (g.out_thr.joinable())
		g.out_thr.join();
	if (g.mic_thr.joinable())
		g.mic_thr.join();
	g.running = false;
}

void speech(Stream s, const i16 *p, usize n)
{
	if (!g.running || !g.cfg.speech || s < 0 || s >= kStreams || n == 0)
		return;
	std::vector<i16> conv;
	conv.reserve(n * g.cfg.out_rate / 16000 + 2);
	{
		std::lock_guard<std::mutex> lock(g.mu);
		g.rs[s]->run(p, n, conv);
		usize dropped = g.q[s]->push(conv.data(), conv.size());
		g.last_push[s] = log_ms();
		g.in_samples[s] += n;
		if (dropped > 0)
			log_msg("speech: queue full, %zu samples dropped", dropped);
	}
	g.out_cond.notify();
}

void speech_end(Stream s)
{
	if (!g.running || s < 0 || s >= kStreams)
		return;
	{
		std::lock_guard<std::mutex> lock(g.mu);
		g.q[s]->end();
	}
	g.out_cond.notify();
}

void mic_open(bool on)
{
	if (!g.running || !g.cfg.mic)
		return;
	{
		std::lock_guard<std::mutex> lock(g.mu);
		g.mic_on = on;
	}
	g.mic_cond.notify();
}

void am_event(const std::string &ev, int conn, int arg)
{
	if (!g.running)
		return;
	ConnState to = ConnState::None;
	if (ev == "START")
		to = ConnState::Started;
	else if (ev == "FADED")
		to = ConnState::Faded;
	else if (ev != "STOP" && ev != "PAUSE" && ev != "ERROR")
		return;
	bool ours = false;
	{
		std::lock_guard<std::mutex> lock(g.mu);
		ConnState *st = conn == g.cfg.out_conn ? &g.out_conn : conn == g.cfg.mic_conn ? &g.mic_conn : nullptr;
		// callbacks for every client's connections come: only ours count,
		// and only while we hold them
		if (st != nullptr && *st != ConnState::None) {
			ours = true;
			if (!(to == ConnState::Started && *st == ConnState::Faded))
				*st = to;
		}
	}
	if (ours) {
		if (ev == "ERROR" || ev == "STOP" || ev == "PAUSE")
			log_msg("car audio: connection %d: %s%s", conn, ev.c_str(),
			        ev == "ERROR" ? (" " + std::to_string(arg)).c_str() : "");
		g.out_cond.notify();
	}
}

void hmi_gone()
{
	if (!g.running)
		return;
	std::lock_guard<std::mutex> lock(g.mu);
	if (g.out_conn != ConnState::None)
		g.out_conn = ConnState::Asked;   // aa_hmi released it; asked again next piece
	if (g.mic_conn != ConnState::None)
		g.mic_conn = ConnState::Asked;
}

} // namespace caraudio

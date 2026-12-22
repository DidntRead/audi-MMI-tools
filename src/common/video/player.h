// player.h - one io-media trackplayer graph through our own client
// (common/iom.c, the calls testapp-file makes): an audio output, one input
// URL, play, and its events turned into numbers.
#ifndef COMMON_PLAYER_H
#define COMMON_PLAYER_H

#include "types.h"
#include <functional>
#include <mutex>
#include <string>
#include <vector>

struct iom_video_props;   // common/iom.h

struct PlayStats {
	unsigned playing_ms = 0;       // first STATUS state 4 (playing), after play()
	unsigned first_time_ms = 0;    // first TIME event
	unsigned time_events = 0;
	i64 max_pos_ms = -1;
	unsigned error_events = 0;
	std::string first_error;
	bool input_eof = false, finished = false;
};

// One io-media event, for the dump after an error (Player::recent_events).
struct PlayEvent {
	unsigned at_ms = 0;            // log_ms() when read
	u32 type = 0;
	i64 a = 0, b = 0;          // TIME: position, total; STATUS: state, speed;
	                               // ERROR: iom_errno, value
};

class Player {
public:
	static constexpr unsigned kEventHistory = 16;

	~Player() { close(); }

	// The outputs open() tries, in order (default: TDM2_20, TDM3_20,
	// TDM1_51_SAD, all unheard in the car; docs/platform-notes.md 9). Call
	// before open().
	void set_outputs(std::vector<std::string> outputs) { outputs_ = std::move(outputs); }
	// Create graph <name>, attach the first output that works and the input.
	// "" or what failed (with io-media's iom_errno).
	std::string open(const std::string &name, const std::string &url);
	std::string play();
	// Play speed, 1000 = normal (open() sets 1000). Any time, playing or not.
	// "" or what failed.
	std::string set_speed(int speed);
	// io-media's video devctls (common/iom.h): EOK, an errno value, or
	// ENODEV with no graph.
	int video_status(u8 out[12]);
	int video_info(u8 out[68]);
	int set_video_props(const struct iom_video_props &p);
	// Read and log the events waiting. on_time(ms since play, position ms)
	// for every TIME event.
	void poll(const std::function<void(unsigned, i64)> &on_time);
	void close();

	const PlayStats &stats() const { return st_; }
	// Live playback clock from io-media TIME events (thread-safe).
	bool has_time() const;
	// Latest TIME position, interpolated by up to 300 ms since it arrived; -1 if none.
	i64 play_pos_ms(unsigned now_ms) const;
	// ms since the last TIME event that advanced position; 0 if none yet.
	unsigned time_stall_ms(unsigned now_ms) const;
	// The last kEventHistory events, oldest first.
	std::vector<PlayEvent> recent_events() const;
	// "TIME 12.3 s of 3600.0 s", "STATUS state 4 speed 1000", ...
	static std::string describe(const PlayEvent &e);
	const std::string &name() const { return name_; }
	const char *output() const { return output_.empty() ? nullptr : output_.c_str(); }

private:
	struct iom_state;
	std::string fail(const char *what, int rc);
	void event(u32 type, const u8 *p, u32 len,
	           const std::function<void(unsigned, i64)> &on_time);

	void remember(u32 type, i64 a, i64 b);

	PlayEvent events_[kEventHistory];
	unsigned events_n_ = 0;
	iom_state *g_ = nullptr;
	std::string name_;
	std::vector<std::string> outputs_;
	std::string output_;
	unsigned t_play_ = 0;
	bool blind_ = false;
	PlayStats st_;
	mutable std::mutex pos_mu_;
	bool has_time_ = false;
	i64 last_pos_ms_ = -1;
	unsigned last_pos_at_ms_ = 0;
	unsigned last_pos_change_ms_ = 0;
};

#endif

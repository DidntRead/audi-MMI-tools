// ctrl.h - loopback TCP control socket (127.0.0.1:37001) speaking the
// mmi3g-endgame line protocol, so a future HMI overlay (Phase 2) can drive
// Android Auto input/focus/audio and receive session/video/nav/media state.
//
// Standalone: when no client is connected, send_line() is a cheap no-op and
// android_auto keeps running under runner normally.
#ifndef ANDROID_AUTO_CTRL_H
#define ANDROID_AUTO_CTRL_H

#include "aa_types.h"
#include "types.h"

#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

namespace ctrl {

constexpr u16 kDefaultPort = 37001;

// Default HMI keycode -> AA keycode mapping (matching mmi3g-endgame).
struct KeyMap {
	u32 keys[64] = {};
	const char *joy = "UURRDDDL";

	KeyMap();
	u32 lookup(i32 hmi_code) const
	{
		return (hmi_code >= 0 && hmi_code < 64) ? keys[hmi_code] : 0;
	}
	u32 joy_key(i32 dir) const;
};

enum class CmdType : u8 {
	None,
	KeyPress,
	KeyRelease,
	Rotary,
	Joystick,
	Shown,
	Quit,
	SrcAnswer,
	AudioMgmt,  // "AM <ev> <conn> [<arg>]": Audi's audio management on a connection, text = ev, a = conn, b = arg
	Touch,      // "T D x y" / "T M x1 y1 x2 y2" / "T U x y": code 'D'|'M'|'U', a/b = (end) x/y, c/d = M's start
	Night,      // "NIGHT 0|1": Audi's map is in day (0) or night (1) view, a = 0|1
};

struct Cmd {
	CmdType type = CmdType::None;
	i32 code = 0;
	i32 a = 0;
	i32 b = 0;
	i32 c = 0;
	i32 d = 0;
	i64 stamp = -1;
	std::string text;
};

// Parse one line from the HMI client (without trailing '\n'; '\r' tolerated).
bool parse_line(const std::string &line, Cmd &out);

// Outbound line formatters (each includes trailing '\n').
std::string sanitize_text(const std::string &src, usize cap = 96);
std::string fmt_nav_status(i32 status);
std::string fmt_nav_turn(const u8 *rgi, int n, const std::string &road);
std::string fmt_nav_dist(i32 dist_m);
std::string fmt_nav_dest(i32 dest_m, i32 dest_s);
std::string fmt_nav_road(const std::string &road);
std::string fmt_media_state(const aa::MediaStatus &ms);
// "PROGRESS <done> <total> <failed 0|1> <text>\n": the connection steps for
// aa_hmi's connect-a-phone page (text: the current or failed step's name).
std::string fmt_progress(int done, int total, bool failed, const std::string &text);
std::string fmt_media_meta(const aa::MediaMeta &mm);

// Deduplicates the 5 NAV* lines; a new NAVSTATUS clears the others.
class NavCache {
public:
	// Returns true if `line` differs from the cached line for `slot` (0..4).
	bool update(int slot, const std::string &line);
	void clear();
	std::string get(int slot) const;

	static constexpr int kSlots = 5;

private:
	std::string lines_[kSlots];
};

class Server {
public:
	using CmdHandler = std::function<void(const Cmd &)>;

	Server() = default;
	~Server();
	Server(const Server &) = delete;
	Server &operator=(const Server &) = delete;

	// Listen on 127.0.0.1:port (port=0 picks an ephemeral port for tests).
	// Returns "" on success or an error string.
	std::string start(u16 port, CmdHandler on_cmd);
	void stop();

	u16 bound_port() const { return port_; }
	bool has_client() const { return client_up_.load(); }

	// Thread-safe state updates and outbound line send.
	// Writes line verbatim: end a command with '\n' (aa_hmi reads lines; the
	// " " key acks have none on purpose, aa_hmi strips leading spaces).
	// Returns false without a client.
	bool send_line(const std::string &line);
	void set_session(bool up);
	void set_video(bool up);
	void set_default_rht(bool rht);
	void push_nav(const aa::NavEvent &ev);
	void push_media_status(const aa::MediaStatus &ms);
	void push_media_meta(const aa::MediaMeta &mm);
	void push_progress(int done, int total, bool failed, const std::string &text);

private:
	void run();
	void serve_client(int fd);
	void write_raw(int fd, const char *p, usize n);
	void replay_state(int fd);
	void close_client();

	CmdHandler on_cmd_;
	int listen_fd_ = -1;
	u16 port_ = 0;
	std::atomic<bool> stopping_{false};
	std::atomic<bool> client_up_{false};
	std::thread thread_;

	std::mutex mu_;
	int client_fd_ = -1;
	bool session_up_ = false;
	bool video_up_ = false;
	std::string progress_;        // the last PROGRESS line, replayed on connect
	bool default_rht_ = true;
	bool nav_rht_ = true;
	NavCache nav_cache_;
};

} // namespace ctrl

#endif

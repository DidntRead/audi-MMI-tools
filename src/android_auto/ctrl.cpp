// ctrl.cpp - see ctrl.h.
#include "ctrl.h"

#include "rgi.h"

extern "C" {
#include "log.h"
}

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/select.h>
#include <unistd.h>
#ifdef __QNXNTO__
#include <dlfcn.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#endif

namespace ctrl {
namespace sock {

#ifdef __QNXNTO__
constexpr int kAfInet = 2;
constexpr int kSockStream = 1;
constexpr int kSolSocket = 0xffff;
constexpr int kSoReuseAddr = 0x0004;
constexpr int kIpProtoTcp = 6;
constexpr int kTcpNoDelay = 0x01;
constexpr int kShutRdWr = 2;

using SockLen = i32;
struct SockAddrIn {
	u8 sin_len;
	u8 sin_family;
	u16 sin_port;
	u32 sin_addr;
	i8 sin_zero[8];
};
static_assert(sizeof(SockAddrIn) == 16, "QNX sockaddr_in size");

inline u16 be16(u16 v) { return (u16)((v >> 8) | (v << 8)); }
constexpr u32 kLoopbackBe = 0x0100007fu;

struct Api {
	int (*socket)(int, int, int) = nullptr;
	int (*setsockopt)(int, int, int, const void *, SockLen) = nullptr;
	int (*bind)(int, const void *, SockLen) = nullptr;
	int (*listen)(int, int) = nullptr;
	int (*getsockname)(int, void *, SockLen *) = nullptr;
	int (*accept)(int, void *, SockLen *) = nullptr;
	int (*shutdown)(int, int) = nullptr;
	isize (*send)(int, const void *, usize, int) = nullptr;
	isize (*recv)(int, void *, usize, int) = nullptr;
};

Api g_api;
void *g_lib = nullptr;
std::string g_err;
bool g_tried = false;

std::string load()
{
	if (g_tried)
		return g_err;
	g_tried = true;
	const char *paths[] = {"libsocket.so.2", "/lib/libsocket.so.2", "/usr/lib/libsocket.so.2"};
	for (const char *p : paths) {
		g_lib = ::dlopen(p, RTLD_NOW | RTLD_LOCAL);
		if (g_lib != nullptr)
			break;
	}
	if (g_lib == nullptr) {
		const char *e = ::dlerror();
		g_err = std::string("ctrl dlopen libsocket.so.2: ") + (e ? e : "failed");
		return g_err;
	}
	auto sym = [&](auto &fn, const char *name) -> bool {
		void *p = ::dlsym(g_lib, name);
		if (p == nullptr) {
			const char *e = ::dlerror();
			g_err = std::string("ctrl dlsym ") + name + ": " + (e ? e : "missing");
			return false;
		}
		std::memcpy(&fn, &p, sizeof(fn));
		return true;
	};
	if (!sym(g_api.socket, "socket") ||
	    !sym(g_api.setsockopt, "setsockopt") ||
	    !sym(g_api.bind, "bind") ||
	    !sym(g_api.listen, "listen") ||
	    !sym(g_api.getsockname, "getsockname") ||
	    !sym(g_api.accept, "accept") ||
	    !sym(g_api.shutdown, "shutdown") ||
	    !sym(g_api.send, "send") ||
	    !sym(g_api.recv, "recv"))
		return g_err;
	return "";
}

inline void fill_loopback(SockAddrIn &a, u16 port)
{
	std::memset(&a, 0, sizeof(a));
	a.sin_len = (u8)sizeof(a);
	a.sin_family = (u8)kAfInet;
	a.sin_port = be16(port);
	a.sin_addr = kLoopbackBe;
}
inline u16 addr_port(const SockAddrIn &a) { return be16(a.sin_port); }

inline int socket(int domain, int type, int proto) { return g_api.socket(domain, type, proto); }
inline int setsockopt(int fd, int level, int opt, const void *val, SockLen len)
{
	return g_api.setsockopt(fd, level, opt, val, len);
}
inline int bind(int fd, const void *addr, SockLen len) { return g_api.bind(fd, addr, len); }
inline int listen(int fd, int backlog) { return g_api.listen(fd, backlog); }
inline int getsockname(int fd, void *addr, SockLen *len) { return g_api.getsockname(fd, addr, len); }
inline int accept(int fd, void *addr, SockLen *len) { return g_api.accept(fd, addr, len); }
inline int shutdown(int fd, int how) { return g_api.shutdown(fd, how); }
inline isize send(int fd, const void *buf, usize len, int flags) { return g_api.send(fd, buf, len, flags); }
inline isize recv(int fd, void *buf, usize len, int flags) { return g_api.recv(fd, buf, len, flags); }
#else
constexpr int kAfInet = AF_INET;
constexpr int kSockStream = SOCK_STREAM;
constexpr int kSolSocket = SOL_SOCKET;
constexpr int kSoReuseAddr = SO_REUSEADDR;
constexpr int kIpProtoTcp = IPPROTO_TCP;
constexpr int kTcpNoDelay = TCP_NODELAY;
constexpr int kShutRdWr = SHUT_RDWR;

using SockLen = socklen_t;
using SockAddrIn = struct sockaddr_in;

inline std::string load() { return ""; }
inline void fill_loopback(SockAddrIn &a, u16 port)
{
	std::memset(&a, 0, sizeof(a));
	a.sin_family = AF_INET;
	a.sin_port = htons(port);
	a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
}
inline u16 addr_port(const SockAddrIn &a) { return ntohs(a.sin_port); }

inline int socket(int domain, int type, int proto) { return ::socket(domain, type, proto); }
inline int setsockopt(int fd, int level, int opt, const void *val, SockLen len)
{
	return ::setsockopt(fd, level, opt, val, len);
}
inline int bind(int fd, const void *addr, SockLen len) { return ::bind(fd, (const struct sockaddr *)addr, len); }
inline int listen(int fd, int backlog) { return ::listen(fd, backlog); }
inline int getsockname(int fd, void *addr, SockLen *len) { return ::getsockname(fd, (struct sockaddr *)addr, len); }
inline int accept(int fd, void *addr, SockLen *len) { return ::accept(fd, (struct sockaddr *)addr, len); }
inline int shutdown(int fd, int how) { return ::shutdown(fd, how); }
inline isize send(int fd, const void *buf, usize len, int flags) { return ::send(fd, buf, len, flags); }
inline isize recv(int fd, void *buf, usize len, int flags) { return ::recv(fd, buf, len, flags); }
#endif

} // namespace sock

namespace {

void strip_crlf(std::string &s)
{
	while (!s.empty() && (s.back() == '\r' || s.back() == '\n'))
		s.pop_back();
}

int send_flags()
{
#ifdef MSG_NOSIGNAL
	return MSG_NOSIGNAL;
#else
	return 0;
#endif
}

} // namespace

KeyMap::KeyMap()
{
	keys[1] = aa::kKeyRadio;
	keys[2] = aa::kKeyMedia;
	keys[4] = aa::kKeyTel;
	keys[5] = aa::kKeyNav;
	keys[8] = aa::kKeyHome;     // SETUP, older panels (short press; long press stays in the HMI)
	keys[9] = aa::kKeyHome;
	keys[11] = aa::kKeyMic;
	keys[13] = aa::kKeyPrev;
	keys[14] = aa::kKeyNext;
	keys[15] = aa::kKeyBack;
	keys[17] = aa::kKeyEnter;
	keys[18] = aa::kKeyMic;
	// 16 (the volume knob's press) and 20 / 21 (the steering wheel's roller
	// presses, one is its mute) stay with the stock HMI, which mutes
	// (aa_hmi passes them through)
	keys[34] = aa::kKeyHome;    // MENU (short press; long press stays in the HMI)
}

u32 KeyMap::joy_key(i32 dir) const
{
	if (joy == nullptr || joy[0] == '-' || dir < 1 || dir > 8)
		return 0;
	if ((i32)std::strlen(joy) < dir)
		return 0;
	switch (joy[dir - 1]) {
	case 'U': return aa::kKeyUp;
	case 'D': return aa::kKeyDown;
	case 'L': return aa::kKeyLeft;
	case 'R': return aa::kKeyRight;
	}
	return 0;
}

bool parse_line(const std::string &raw, Cmd &out)
{
	out = Cmd();
	std::string line = raw;
	strip_crlf(line);
	if (line.empty())
		return false;

	if (line.size() >= 3 && line[0] == 'K' && line[1] == ' ') {
		char kind = line[2];
		const char *p = line.size() > 4 ? line.c_str() + 4 : "";
		char *e = nullptr;
		long code = std::strtol(p, &e, 10);
		long a = 0, b = 0;
		long stamp = -1;
		if (e != nullptr && *e != '\0') {
			const char *p2 = e;
			a = std::strtol(p2, &e, 10);
			if (e != nullptr && *e != '\0') {
				const char *p3 = e;
				b = std::strtol(p3, &e, 10);
				if (e != nullptr && *e != '\0')
					stamp = std::strtol(e, &e, 10);
			}
		}
		out.code = (i32)code;
		out.a = (i32)a;
		out.b = (i32)b;
		out.stamp = (i64)stamp;
		switch (kind) {
		case 'P': out.type = CmdType::KeyPress; return true;
		case 'R': out.type = CmdType::KeyRelease; return true;
		case 'T': out.type = CmdType::Rotary; return true;
		case 'M': out.type = CmdType::Joystick; return true;
		default: return false;
		}
	}
	if (line.size() >= 3 && line[0] == 'T' && line[1] == ' ') {
		char kind = line[2];
		int v[4] = {-1, -1, -1, -1};
		int n = std::sscanf(line.c_str() + 3, "%d %d %d %d", &v[0], &v[1], &v[2], &v[3]);
		out.type = CmdType::Touch;
		out.code = kind;
		if ((kind == 'D' || kind == 'U') && n >= 2) {
			out.a = v[0];
			out.b = v[1];
			return true;
		}
		if (kind == 'U' && n < 2) {         // an up without a point: keep the last move's
			out.a = out.b = -1;
			return true;
		}
		if (kind == 'M' && n == 4) {
			out.c = v[0];
			out.d = v[1];
			out.a = v[2];
			out.b = v[3];
			return true;
		}
		out = Cmd();
		return false;
	}
	if (line == "QUIT") {
		out.type = CmdType::Quit;
		return true;
	}
	if (line.compare(0, 6, "SHOWN ") == 0) {
		out.type = CmdType::Shown;
		out.a = std::atoi(line.c_str() + 6) != 0 ? 1 : 0;
		return true;
	}
	if (line.compare(0, 6, "NIGHT ") == 0) {
		const char *v = line.c_str() + 6;
		if ((v[0] != '0' && v[0] != '1') || (v[1] != 0 && v[1] != '\r'))
			return false;
		out.type = CmdType::Night;
		out.a = v[0] - '0';
		return true;
	}
	if (line.compare(0, 4, "SRC ") == 0) {
		out.type = CmdType::SrcAnswer;
		out.text = line.substr(4);
		while (!out.text.empty() && out.text.back() == ' ')
			out.text.pop_back();
		return true;
	}
	if (line.compare(0, 3, "AM ") == 0) {
		char ev[32] = {};
		int conn = 0, arg = 0;
		int got = std::sscanf(line.c_str() + 3, "%31s %d %d", ev, &conn, &arg);
		if (got >= 2) {
			out.type = CmdType::AudioMgmt;
			out.text = ev;
			out.a = conn;
			out.b = got == 3 ? arg : 0;
			return true;
		}
		return false;
	}
	return false;
}

std::string sanitize_text(const std::string &src, usize cap)
{
	std::string dst;
	usize n = src.size() < cap ? src.size() : cap;
	dst.reserve(n);
	for (usize i = 0; i < n; i++) {
		u8 c = (u8)src[i];
		dst.push_back(c < 0x20 ? ' ' : (char)c);
	}
	return dst;
}

std::string fmt_nav_status(i32 status)
{
	char b[48];
	std::snprintf(b, sizeof(b), "NAVSTATUS %d\n", (int)status);
	return b;
}

std::string fmt_nav_turn(const u8 *rgi_bytes, int n, const std::string &road)
{
	return "NAVTURN " + rgi::format_csv(rgi_bytes, n) + " " + sanitize_text(road, 96) + "\n";
}

std::string fmt_nav_dist(i32 dist_m)
{
	char b[48];
	std::snprintf(b, sizeof(b), "NAVDIST %d\n", (int)dist_m);
	return b;
}

std::string fmt_nav_dest(i32 dest_m, i32 dest_s)
{
	char b[64];
	std::snprintf(b, sizeof(b), "NAVDEST %d %d\n", (int)dest_m, (int)dest_s);
	return b;
}

std::string fmt_nav_road(const std::string &road)
{
	return "NAVROAD " + sanitize_text(road, 96) + "\n";
}

std::string fmt_media_state(const aa::MediaStatus &ms)
{
	char b[256];
	std::string src = sanitize_text(ms.source, 120);
	std::snprintf(b, sizeof(b), "AAM STATE %d %d %d %d %d\t%s\n", (int)ms.state, (int)ms.pos_s,
	              (int)ms.shuffle, (int)ms.repeat, (int)ms.rating, src.c_str());
	return b;
}

std::string fmt_media_meta(const aa::MediaMeta &mm)
{
	char hdr[48];
	std::snprintf(hdr, sizeof(hdr), "AAM META %d\t", (int)mm.duration_s);
	return std::string(hdr) + sanitize_text(mm.song, 120) + "\t" + sanitize_text(mm.artist, 120) +
	       "\t" + sanitize_text(mm.album, 120) + "\t" + sanitize_text(mm.playlist, 120) + "\n";
}

bool NavCache::update(int slot, const std::string &line)
{
	if (slot < 0 || slot >= kSlots)
		return false;
	if (lines_[slot] == line)
		return false;
	if (slot == 0)
		clear();
	lines_[slot] = line;
	return true;
}

void NavCache::clear()
{
	for (std::string &s : lines_)
		s.clear();
}

std::string NavCache::get(int slot) const
{
	if (slot < 0 || slot >= kSlots)
		return "";
	return lines_[slot];
}

// --- Server ----------------------------------------------------------------

Server::~Server()
{
	stop();
}

std::string Server::start(u16 port, CmdHandler on_cmd)
{
	stop();
	on_cmd_ = std::move(on_cmd);
	std::string err = sock::load();
	if (!err.empty())
		return err;
	listen_fd_ = sock::socket(sock::kAfInet, sock::kSockStream, 0);
	if (listen_fd_ < 0)
		return std::string("ctrl socket: ") + std::strerror(errno);
	if (listen_fd_ >= FD_SETSIZE) {
		::close(listen_fd_);
		listen_fd_ = -1;
		return "ctrl socket: fd >= FD_SETSIZE";
	}
	int one = 1;
	sock::setsockopt(listen_fd_, sock::kSolSocket, sock::kSoReuseAddr, &one, (sock::SockLen)sizeof(one));

	sock::SockAddrIn a;
	sock::fill_loopback(a, port);
	if (sock::bind(listen_fd_, &a, (sock::SockLen)sizeof(a)) < 0) {
		std::string berr = std::string("ctrl bind: ") + std::strerror(errno);
		::close(listen_fd_);
		listen_fd_ = -1;
		return berr;
	}
	if (sock::listen(listen_fd_, 2) < 0) {
		std::string lerr = std::string("ctrl listen: ") + std::strerror(errno);
		::close(listen_fd_);
		listen_fd_ = -1;
		return lerr;
	}
	sock::SockLen alen = (sock::SockLen)sizeof(a);
	if (sock::getsockname(listen_fd_, &a, &alen) == 0)
		port_ = sock::addr_port(a);
	else
		port_ = port;

	stopping_ = false;
	thread_ = std::thread([this] { run(); });
	log_msg("ctrl: listening on 127.0.0.1:%u", (unsigned)port_);
	return "";
}

void Server::stop()
{
	stopping_ = true;
	close_client();
	if (thread_.joinable())
		thread_.join();
	if (listen_fd_ >= 0) {
		::close(listen_fd_);
		listen_fd_ = -1;
	}
	port_ = 0;
}

void Server::close_client()
{
	std::lock_guard<std::mutex> lock(mu_);
	if (client_fd_ >= 0) {
		sock::shutdown(client_fd_, sock::kShutRdWr);
		::close(client_fd_);
		client_fd_ = -1;
	}
	client_up_ = false;
}

void Server::write_raw(int fd, const char *p, usize n)
{
	usize sent = 0;
	while (sent < n) {
		isize r = sock::send(fd, p + sent, n - sent, send_flags());
		if (r <= 0)
			break;
		sent += (usize)r;
	}
}

bool Server::send_line(const std::string &line)
{
	std::lock_guard<std::mutex> lock(mu_);
	if (client_fd_ < 0 || line.empty())
		return false;
	write_raw(client_fd_, line.data(), line.size());
	return true;
}

void Server::replay_state(int fd)
{
	std::lock_guard<std::mutex> lock(mu_);
	if (session_up_)
		write_raw(fd, "SESSION 1\n", 10);
	if (video_up_)
		write_raw(fd, "VIDEO 1\n", 8);
	if (!progress_.empty())
		write_raw(fd, progress_.data(), progress_.size());
	for (int i = 0; i < NavCache::kSlots; i++) {
		std::string l = nav_cache_.get(i);
		if (!l.empty())
			write_raw(fd, l.data(), l.size());
	}
}

void Server::set_session(bool up)
{
	bool changed = false;
	{
		std::lock_guard<std::mutex> lock(mu_);
		if (session_up_ != up) {
			session_up_ = up;
			changed = true;
			if (!up) {
				video_up_ = false;
				nav_cache_.clear();
				nav_rht_ = default_rht_;
			}
			if (client_fd_ >= 0)
				write_raw(client_fd_, up ? "SESSION 1\n" : "SESSION 0\n", 10);
		}
	}
	(void)changed;
}

void Server::set_video(bool up)
{
	std::lock_guard<std::mutex> lock(mu_);
	if (video_up_ == up)
		return;
	video_up_ = up;
	if (client_fd_ >= 0)
		write_raw(client_fd_, up ? "VIDEO 1\n" : "VIDEO 0\n", 8);
}

void Server::set_default_rht(bool rht)
{
	std::lock_guard<std::mutex> lock(mu_);
	default_rht_ = rht;
	nav_rht_ = rht;
}

void Server::push_nav(const aa::NavEvent &ev)
{
	std::lock_guard<std::mutex> lock(mu_);
	auto emit = [&](int slot, const std::string &line) {
		if (nav_cache_.update(slot, line) && client_fd_ >= 0)
			write_raw(client_fd_, line.data(), line.size());
	};
	u8 rgi_buf[rgi::kMaxBytes];
	if (ev.has & aa::kNavStatus) {
		emit(0, fmt_nav_status(ev.status));
		if (ev.status == aa::kNavRerouting) {
			int n = rgi::recalc(rgi_buf);
			emit(1, fmt_nav_turn(rgi_buf, n, ""));
		}
	}
	if (ev.has & aa::kNavTurn) {
		int n = rgi::maneuver(ev.maneuver, ev.exit, ev.angle, nav_rht_, rgi_buf);
		emit(1, fmt_nav_turn(rgi_buf, n, ev.road));
	}
	if (ev.has & aa::kNavDist)
		emit(2, fmt_nav_dist(ev.dist_m));
	if (ev.has & aa::kNavDest)
		emit(3, fmt_nav_dest(ev.dest_m, ev.dest_s));
	if (ev.has & aa::kNavRoad)
		emit(4, fmt_nav_road(ev.cur_road));
}

std::string fmt_progress(int done, int total, bool failed, const std::string &text)
{
	char b[48];
	std::snprintf(b, sizeof(b), "PROGRESS %d %d %d ", done, total, failed ? 1 : 0);
	std::string l(b);
	for (char ch : text)
		l.push_back(ch == '\n' || ch == '\r' ? ' ' : ch);
	l.push_back('\n');
	return l;
}

void Server::push_progress(int done, int total, bool failed, const std::string &text)
{
	std::string l = fmt_progress(done, total, failed, text);
	std::lock_guard<std::mutex> lock(mu_);
	progress_ = l;
	if (client_fd_ >= 0)
		write_raw(client_fd_, l.data(), l.size());
}

void Server::push_media_status(const aa::MediaStatus &ms)
{
	send_line(fmt_media_state(ms));
}

void Server::push_media_meta(const aa::MediaMeta &mm)
{
	send_line(fmt_media_meta(mm));
}

void Server::run()
{
	while (!stopping_) {
		if (listen_fd_ < 0 || listen_fd_ >= FD_SETSIZE)
			break;
		fd_set rfds;
		FD_ZERO(&rfds);
		FD_SET(listen_fd_, &rfds);
		struct timeval tv = {0, 100 * 1000};
		int r = ::select(listen_fd_ + 1, &rfds, nullptr, nullptr, &tv);
		if (r <= 0 || !FD_ISSET(listen_fd_, &rfds))
			continue;
		int fd = sock::accept(listen_fd_, nullptr, nullptr);
		if (fd < 0)
			continue;
		if (fd >= FD_SETSIZE) {
			::close(fd);
			continue;
		}
		int one = 1;
		sock::setsockopt(fd, sock::kIpProtoTcp, sock::kTcpNoDelay, &one, (sock::SockLen)sizeof(one));
		{
			std::lock_guard<std::mutex> lock(mu_);
			if (client_fd_ >= 0) {
				::close(client_fd_);
				client_fd_ = -1;
			}
			client_fd_ = fd;
			client_up_ = true;
		}
		log_msg("ctrl: client connected");
		replay_state(fd);
		serve_client(fd);
		{
			std::lock_guard<std::mutex> lock(mu_);
			if (client_fd_ == fd) {
				::close(client_fd_);
				client_fd_ = -1;
				client_up_ = false;
			}
		}
		log_msg("ctrl: client disconnected");
	}
}

void Server::serve_client(int fd)
{
	std::string line;
	char buf[256];
	while (!stopping_) {
		if (fd < 0 || fd >= FD_SETSIZE)
			break;
		fd_set rfds;
		FD_ZERO(&rfds);
		FD_SET(fd, &rfds);
		struct timeval tv = {0, 100 * 1000};
		int r = ::select(fd + 1, &rfds, nullptr, nullptr, &tv);
		if (r < 0) {
			if (errno == EINTR)
				continue;
			break;
		}
		if (r == 0)
			continue;
		isize n = sock::recv(fd, buf, sizeof(buf), 0);
		if (n <= 0)
			break;
		for (isize i = 0; i < n; i++) {
			if (buf[i] == '\n') {
				if (line.size() >= 2 && line[0] == 'K' && line[1] == ' ')
					send_line(" ");
				Cmd cmd;
				if (parse_line(line, cmd) && on_cmd_)
					on_cmd_(cmd);
				line.clear();
			} else if (line.size() < 600) {
				line.push_back(buf[i]);
			}
		}
	}
}

} // namespace ctrl

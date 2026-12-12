// hello14 - can a native app read the car's own GPS? Read only: it reads
// ndr's GPS nodes and writes nothing to any device.
//
// The chain (mmi3g-srv-starter.cfg, ndr's strings): the u-blox receiver on
// /dev/ser2 -> vdev-flexgps -> /dev/flexgps -> ndr, which publishes every
// value as a node under /dev/ndr/name/sensor/GPS/ (= /dev/navi/sensor/GPS/,
// ids in /etc/hfs.cfg). /dev/flexgps itself is ndr's: never opened here.
//
// How ndr serves a node [inferred: ndr 0x08094fca read_name, 0x08094d64
// read_ID]: read() returns the node's bytes from the file offset; pread() is
// refused (ENOSYS: "read special type requested", the reason hello11 could not
// read ReverseGear); a read without O_NONBLOCK waits for the node's next
// update. hello14 only reads with O_NONBLOCK, from offset 0 each time.
//
// 1. Inventory: the GPS directory's entries, each node's stat, one read of
//    each node in the debug tree (hex text?) -> hello14.log.
// 2. Sampling, every kSampleMs until the time is up or the card is pulled:
//    every node read again; a change goes to var/hello14/gps.bin and gps.txt;
//    every 10 s one line per node that changed -> hello14.log.
// The screen shows the decoded values live. A knob click (either way) logs a
// MARK with the current values, for "tunnel in", "tunnel out", "stopped".
//
// usage: hello14 <sd_path> [seconds, default 1200]
#include "types.h"

extern "C" {
#include "lmgr.h"
#include "log.h"
#include "ipc.h"
}
#include "quit.h"

#include "camera.h"
#include "gps.h"
#include "ui.h"

#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {

constexpr unsigned kDefaultS = 1200;
constexpr unsigned kSampleMs = 200;
constexpr unsigned kWindowMs = 10000;
constexpr unsigned kScreenMs = 1000;
constexpr unsigned kStuckMs = 3000;    // one read this long: ndr blocked it
constexpr usize kMaxBytes = 1024;
constexpr const char *kFooter = "hello14 - read only. Knob click = MARK. Pull the SD card to stop.";

struct NodeState {
	int fd = -1;
	bool dead = false;                  // read error: not read again
	std::vector<u8> last;
	u32 reads = 0, changes = 0, empty = 0, eagain = 0;
	u32 win_changes = 0;
	unsigned first_ms = 0, last_change_ms = 0;
	std::string error;
};

const char *sd_path;
std::string out_dir;

std::mutex mu;                          // nodes and the queues
std::vector<NodeState> nodes(gps::kNodeCount);
std::vector<u8> bin_q;                  // -> gps.bin: u32 ms, u16 node, u16 length, bytes
std::vector<std::string> txt_q;         // -> gps.txt
u32 rounds = 0;
std::atomic<int> reading{-1};           // the node being read, -1: none
std::atomic<unsigned> read_since{0};
std::atomic<unsigned> clicks{0};
std::atomic<bool> stopping{false};

void on_key(int, u32, const u8 *buf, int n, void *)
{
	if (n > 7 && (buf[6] != 0 || buf[7] != 0))
		clicks++;
}

bool sleep_quit(unsigned ms)
{
	unsigned t0 = log_ms();
	while (!quit::stopping()) {
		unsigned now = log_ms();
		if (now - t0 >= ms)
			return false;
		unsigned left = ms - (now - t0);
		usleep((left > 50 ? 50 : left) * 1000);
	}
	return true;
}

std::string node_path(const char *dir, const char *name)
{
	return std::string(dir) + "/" + name;
}

// ---- 1. inventory ----

void list_dir(const char *dir)
{
	DIR *d = opendir(dir);
	if (d == nullptr) {
		log_msg("inventory: opendir %s: %s", dir, std::strerror(errno));
		return;
	}
	std::string names;
	int count = 0;
	while (struct dirent *e = readdir(d)) {
		if (std::strcmp(e->d_name, ".") == 0 || std::strcmp(e->d_name, "..") == 0)
			continue;
		names += (count++ ? " " : "") + std::string(e->d_name);
	}
	closedir(d);
	log_msg("inventory: %s: %d entries: %s", dir, count, names.c_str());
}

// One O_NONBLOCK read of a node, from offset 0; -1 and errno on failure.
isize read_once(const std::string &path, u8 *buf, usize size)
{
	int fd = open(path.c_str(), O_RDONLY | O_NONBLOCK);
	if (fd < 0)
		return -1;
	isize n = read(fd, buf, size);
	int err = errno;
	close(fd);
	errno = err;
	return n;
}

void inventory()
{
	log_msg("== inventory");
	list_dir("/dev/ndr/name/sensor");
	list_dir(gps::kDir);
	for (usize i = 0; i < gps::kNodeCount; i++) {
		const gps::Node &nd = gps::kNodes[i];
		std::string p = node_path(gps::kDir, nd.name);
		struct stat st;
		if (stat(p.c_str(), &st) != 0) {
			log_msg("inventory: %s (0x%08x): stat: %s", nd.name, (unsigned)nd.id, std::strerror(errno));
			continue;
		}
		u8 b[kMaxBytes];
		std::string dbg = node_path(gps::kDebugDir, nd.name);
		reading = (int)i;
		read_since = log_ms();
		isize n = read_once(dbg, b, sizeof(b) - 1);
		reading = -1;
		std::string dtext;
		if (n < 0) {
			dtext = std::strerror(errno);
		} else {
			b[n] = 0;
			bool printable = true;
			for (isize k = 0; k < n; k++)
				if ((b[k] < 0x20 || b[k] > 0x7e) && b[k] != '\n')
					printable = false;
			dtext = std::to_string(n) + " B" +
			        (printable ? ": \"" + std::string((const char *)b) + "\"" : ": " + gps::hex(b, (usize)n, 48));
		}
		log_msg("inventory: %s (0x%08x): mode 0%o, size %lld; debug: %s", nd.name, (unsigned)nd.id,
		        (unsigned)st.st_mode, (long long)st.st_size, dtext.c_str());
	}
}

// ---- 2. sampling ----

void open_all()
{
	std::lock_guard<std::mutex> lock(mu);
	for (usize i = 0; i < gps::kNodeCount; i++) {
		NodeState &s = nodes[i];
		std::string p = node_path(gps::kDir, gps::kNodes[i].name);
		s.fd = open(p.c_str(), O_RDONLY | O_NONBLOCK);
		if (s.fd < 0) {
			s.dead = true;
			s.error = std::string("open: ") + std::strerror(errno);
			log_msg("sample: %s: %s", gps::kNodes[i].name, s.error.c_str());
		}
	}
}

// One node, from offset 0. The bytes, or false (errno set; EAGAIN: nothing yet).
bool sample(usize i, std::vector<u8> &out)
{
	NodeState &s = nodes[i];         // fd only: this thread's
	if (lseek(s.fd, 0, SEEK_SET) != 0) {
		// no lseek: a fresh open starts at 0
		close(s.fd);
		s.fd = open(node_path(gps::kDir, gps::kNodes[i].name).c_str(), O_RDONLY | O_NONBLOCK);
		if (s.fd < 0)
			return false;
	}
	u8 b[kMaxBytes];
	reading = (int)i;
	read_since = log_ms();
	isize n = read(s.fd, b, sizeof(b));
	reading = -1;
	if (n < 0)
		return false;
	out.assign(b, b + n);
	return true;
}

void put_u32(std::vector<u8> &v, u32 x)
{
	for (int k = 0; k < 4; k++)
		v.push_back((u8)(x >> (8 * k)));
}

void sampler_thread()
{
	open_all();
	while (!stopping) {
		unsigned t0 = log_ms();
		for (usize i = 0; i < gps::kNodeCount && !stopping; i++) {
			if (nodes[i].dead)
				continue;
			std::vector<u8> v;
			bool ok = sample(i, v);
			int err = errno;
			unsigned ms = log_ms();
			const char *name = gps::kNodes[i].name;
			std::lock_guard<std::mutex> lock(mu);
			NodeState &s = nodes[i];
			s.reads++;
			if (!ok) {
				if (err == EAGAIN) {
					s.eagain++;
					continue;
				}
				s.dead = true;
				s.error = std::strerror(err);
				log_msg("sample: %s: read: %s: not read again", name, s.error.c_str());
				continue;
			}
			if (v.empty()) {
				s.empty++;
				continue;
			}
			if (s.changes > 0 && v == s.last)
				continue;
			if (s.changes == 0) {
				s.first_ms = ms;
				log_msg("sample: %s: first value, %zu bytes: %s = %s", name, v.size(),
				        gps::hex(v.data(), v.size(), 64).c_str(),
				        gps::describe(name, v.data(), v.size(), 48).c_str());
			}
			s.changes++;
			s.win_changes++;
			s.last_change_ms = ms;
			s.last = v;
			put_u32(bin_q, ms);
			bin_q.push_back((u8)i);
			bin_q.push_back((u8)(i >> 8));
			bin_q.push_back((u8)v.size());
			bin_q.push_back((u8)(v.size() >> 8));
			bin_q.insert(bin_q.end(), v.begin(), v.end());
			char line[160];
			std::snprintf(line, sizeof(line), "[%7u ms] %-24s %3zu B ", ms, name, v.size());
			txt_q.push_back(line + gps::hex(v.data(), v.size()) + "  | " +
			                gps::describe(name, v.data(), v.size(), 48));
		}
		{
			std::lock_guard<std::mutex> lock(mu);
			rounds++;
		}
		unsigned took = log_ms() - t0;
		if (took < kSampleMs)
			usleep((kSampleMs - took) * 1000);
	}
	for (NodeState &s : nodes)
		if (s.fd >= 0)
			close(s.fd);
}

void writer_thread()
{
	FILE *bin = std::fopen((out_dir + "/gps.bin").c_str(), "wb");
	FILE *txt = std::fopen((out_dir + "/gps.txt").c_str(), "w");
	bool last = false;
	while (!last) {
		last = stopping;
		usleep(1000 * 1000);
		std::vector<u8> b;
		std::vector<std::string> t;
		{
			std::lock_guard<std::mutex> lock(mu);
			b.swap(bin_q);
			t.swap(txt_q);
		}
		if (bin != nullptr && !b.empty()) {
			std::fwrite(b.data(), 1, b.size(), bin);
			std::fflush(bin);
		}
		if (txt != nullptr && !t.empty()) {
			for (const std::string &s : t)
				std::fprintf(txt, "%s\n", s.c_str());
			std::fflush(txt);
		}
	}
	for (FILE *f : {bin, txt})
		if (f != nullptr)
			std::fclose(f);
}

// ---- screen and log ----

// Under mu. The node's value as the screen shows it.
std::string value_of(const char *name, usize max_bytes = 12)
{
	for (usize i = 0; i < gps::kNodeCount; i++) {
		if (std::strcmp(gps::kNodes[i].name, name) != 0)
			continue;
		const NodeState &s = nodes[i];
		if (s.dead)
			return "(" + s.error + ")";
		if (s.last.empty())
			return "-";
		return gps::describe(name, s.last.data(), s.last.size(), max_bytes);
	}
	return "?";
}

std::string live()
{
	std::lock_guard<std::mutex> lock(mu);
	std::string t;
	for (const char *n : {"Latitude", "Longitude", "Height", "Speed", "Heading", "Fix",
	                      "SatellitesUsed", "SatellitesVisible", "HDOP", "Time", "Date",
	                      "AntennaState"})
		t += std::string(n) + ": " + value_of(n) + "\n";
	u32 alive = 0, changed = 0;
	for (const NodeState &s : nodes) {
		alive += s.dead ? 0 : 1;
		changed += s.changes > 0 ? 1 : 0;
	}
	char b[120];
	std::snprintf(b, sizeof(b), "\n%u of %zu nodes readable, %u with a value; %u rounds; %u marks",
	              alive, gps::kNodeCount, changed, rounds, clicks.load());
	return t + b;
}

bool shown = false;

// Our screen, unless the HMI shows the camera (never hide it).
void screen(const std::string &text)
{
	if (camera::active()) {
		if (shown) {
			ui::hide();
			shown = false;
			log_msg("screen: hidden, the camera is up");
		}
		return;
	}
	if (!camera::clear())
		return;
	ui::show("hello14: the car's GPS (ndr)", text, kFooter);
	shown = true;
}

void release_screen()
{
	int cids[3] = {40, 16, 19};
	if (lm_open() != 0)
		return;
	lm_unregister_displayable(40);
	log_msg("restore: lm_show_displayables(0, {40,16,19}): rc=%d", lm_show_displayables(0, cids, 3));
	lm_close();
}

void restore_screen()
{
	ui::hide();
	release_screen();
}

void log_window(unsigned span_ms)
{
	std::lock_guard<std::mutex> lock(mu);
	std::string changed;
	for (usize i = 0; i < gps::kNodeCount; i++) {
		NodeState &s = nodes[i];
		if (s.win_changes == 0)
			continue;
		changed += (changed.empty() ? "" : ", ") + std::string(gps::kNodes[i].name) + " x" +
		           std::to_string(s.win_changes);
		s.win_changes = 0;
	}
	log_msg("window %.1f s: %u rounds; changed: %s", (f64)span_ms / 1000.0, rounds,
	        changed.empty() ? "nothing" : changed.c_str());
	log_msg("  Latitude %s", value_of("Latitude", 16).c_str());
	log_msg("  Longitude %s", value_of("Longitude", 16).c_str());
}

void log_all(const char *why)
{
	std::lock_guard<std::mutex> lock(mu);
	log_msg("%s", why);
	for (usize i = 0; i < gps::kNodeCount; i++)
		log_msg("  %-24s %s", gps::kNodes[i].name, value_of(gps::kNodes[i].name, 48).c_str());
}

void summary()
{
	log_msg("== summary");
	std::lock_guard<std::mutex> lock(mu);
	for (usize i = 0; i < gps::kNodeCount; i++) {
		const NodeState &s = nodes[i];
		if (s.dead && s.reads == 0) {
			log_msg("  %-24s never read: %s", gps::kNodes[i].name, s.error.c_str());
			continue;
		}
		f64 per_s = 0;
		if (s.changes > 1 && s.last_change_ms > s.first_ms)
			per_s = (f64)(s.changes - 1) * 1000.0 / (f64)(s.last_change_ms - s.first_ms);
		log_msg("  %-24s %u reads, %u changes (%.2f/s), %u empty, %u EAGAIN%s%s", gps::kNodes[i].name,
		        s.reads, s.changes, per_s, s.empty, s.eagain, s.dead ? ", stopped: " : "",
		        s.dead ? s.error.c_str() : "");
	}
}

} // namespace

int main(int argc, char *argv[])
{
	if (argc < 2) {
		std::fprintf(stderr, "usage: %s <sd_path> [seconds]\n", argv[0]);
		return 2;
	}
	sd_path = argv[1];
	unsigned run_s = argc > 2 ? (unsigned)std::strtoul(argv[2], nullptr, 10) : kDefaultS;
	if (run_s == 0)
		run_s = kDefaultS;
	out_dir = std::string(var_dir(sd_path)) + "/hello14";
	mkdir(out_dir.c_str(), 0777);
	std::string logpath = std::string(var_dir(sd_path)) + "/hello14.log";
	if (log_open(logpath.c_str()) != 0)
		std::fprintf(stderr, "hello14: cannot open %s, logging to stdout only\n", logpath.c_str());
	log_msg("hello14 start, pid=%d, %u s", (int)getpid(), run_s);
	quit::Config qc;
	qc.sd_path = sd_path;
	qc.run_ms = run_s * 1000;
	qc.watchdog_s = run_s + 60;
	qc.cleanup = [](bool hard) { hard ? release_screen() : restore_screen(); };
	quit::start(qc);
	ipc_subscribe(8, on_key, nullptr, "hello14");
	camera::start();

	screen("Reading what the GPS nodes are ...");
	inventory();

	std::vector<std::thread> threads;
	try {
		threads.emplace_back(writer_thread);
		threads.emplace_back(sampler_thread);
	} catch (const std::system_error &e) {
		log_msg("FAIL thread: %s", e.what());
	}

	log_msg("== sampling every %u ms", kSampleMs);
	unsigned win_at = log_ms(), shown_at = 0, marks = 0;
	bool stuck_logged = false;
	while (!quit::stopping()) {
		unsigned now = log_ms();
		if (now - shown_at >= kScreenMs) {
			screen(live());
			shown_at = now;
		}
		if (now - win_at >= kWindowMs) {
			log_window(now - win_at);
			win_at = now;
		}
		while (marks < clicks) {
			marks++;
			char why[40];
			std::snprintf(why, sizeof(why), "MARK %u (knob click)", marks);
			log_all(why);
		}
		// Fresh time, read after `reading`: `now` is older than the screen
		// redraw, and the sampler may have set read_since after it.
		int r = reading;
		unsigned since = read_since, t = log_ms();
		if (r >= 0 && (int)(t - since) >= (int)kStuckMs && !stuck_logged) {
			log_msg("STUCK: a read of %s has waited %u ms", gps::kNodes[r].name, t - since);
			stuck_logged = true;
		}
		if (sleep_quit(100))
			break;
	}

	log_all("== last values");
	summary();
	stopping = true;
	for (std::thread &t : threads)
		t.join();
	camera::stop();
	quit::finish();
	log_msg("hello14 exit (stop: %s)", quit::name(quit::poll()));
	log_close();
	return 0;
}

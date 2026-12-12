// cargps.cpp - see cargps.h. How ndr answers a read: docs/vehicle-data.md
// §4.1 (O_NONBLOCK returns the current value; the offset moves on, so each
// read starts with lseek to 0).
#include "cargps.h"

#include <atomic>
#include <cerrno>
#include <cstring>
#include <mutex>
#include <system_error>
#include <thread>

#include <fcntl.h>
#include <unistd.h>

#include "mono_cond.h"

extern "C" {
#include "cpumon.h"
#include "log.h"
}

namespace cargps {

namespace {

constexpr const char *kNode = "/dev/ndr/name/sensor/GPS/AllGps";
constexpr unsigned kReadEveryMs = 250;
constexpr unsigned kRetryMs = 5000;

std::mutex   lock_;
MonoCond     cond_;
bool         stopping_ = false;
std::thread  thread_;
Latest       latest_;
bool         have_ = false;

void run()
{
	cpumon_name_thread("cargps");
	int fd = -1;
	bool warned = false, logged_first = false;
	u32 last_time = 0;
	u32 seq = 0;
	unsigned wait = 0;
	for (;;) {
		{
			std::unique_lock<std::mutex> l(lock_);
			cond_.wait_ms(l, wait, [] { return stopping_; });
			if (stopping_)
				break;
		}
		wait = kReadEveryMs;
		if (fd < 0) {
			fd = open(kNode, O_RDONLY | O_NONBLOCK);
			if (fd < 0) {
				if (!warned)
					log_msg("cargps: %s: %s (trying again every %u s)", kNode, strerror(errno),
					        kRetryMs / 1000);
				warned = true;
				wait = kRetryMs;
				continue;
			}
		}
		u8 b[kAllGpsLen + 8];
		isize n = -1;
		if (lseek(fd, 0, SEEK_SET) == 0)
			n = read(fd, b, sizeof(b));
		if (n < 0) {
			log_msg("cargps: read: %s (open again)", strerror(errno));
			close(fd);
			fd = -1;
			wait = kRetryMs;
			continue;
		}
		Fix f;
		if (!parse_all_gps(b, (usize)n, f)) {
			if (!warned)
				log_msg("cargps: AllGps is %d bytes, not %u: not used", (int)n, kAllGpsLen);
			warned = true;
			wait = kRetryMs;
			continue;
		}
		if (seq != 0 && f.time == last_time)
			continue;                    // ndr writes once a second
		last_time = f.time;
		if (!logged_first) {
			logged_first = true;
			log_msg("cargps: first record: fix %u, %u satellites, HDOP %u.%u, %s", f.fix,
			        f.sats_used, f.hdop_d10 / 10, f.hdop_d10 % 10, f.valid() ? "valid" : "not valid");
		}
		std::lock_guard<std::mutex> l(lock_);
		latest_.fix = f;
		latest_.seq = ++seq;
		latest_.read_ms = log_ms();
		have_ = true;
	}
	if (fd >= 0)
		close(fd);
}

} // namespace

void start()
{
	std::lock_guard<std::mutex> l(lock_);
	if (thread_.joinable())
		return;
	stopping_ = false;
	try {
		thread_ = std::thread(run);
	} catch (const std::system_error &e) {
		log_msg("cargps: thread: %s", e.what());
	}
}

void stop()
{
	{
		std::lock_guard<std::mutex> l(lock_);
		stopping_ = true;
	}
	cond_.notify();
	if (thread_.joinable())
		thread_.join();
}

bool latest(Latest &out)
{
	std::lock_guard<std::mutex> l(lock_);
	if (!have_)
		return false;
	out = latest_;
	return true;
}

} // namespace cargps

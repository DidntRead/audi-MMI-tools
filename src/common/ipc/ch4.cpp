// ch4.cpp - see ch4.h.
#include "ch4.h"

extern "C" {
#include "ipc.h"
#include "log.h"
}

#include <atomic>
#include <mutex>

namespace ipc4 {

namespace {

// Every fifth telegram missing after this many: dev-ipc would be sharing
// them between readers, not copying them, and MMI3GApplication would miss
// ours. Stop reading.
constexpr u32 kGapCheckAfter = 20;

struct Sub {
	int id;
	const char *name;
	Handler h;
	StopHandler on_stop;
};

// Lock order:
//   - start_mu_ serializes subscribe()/unsubscribe() calls (never taken by on_raw).
//   - on_raw runs under ipc.c's internal mutex, and acquires smu_ then mu_.
//   - Therefore ipc_subscribe()/ipc_unsubscribe() must NEVER be called while
//     holding smu_ or mu_.
std::mutex start_mu_;

std::mutex mu_;                         // protects stats_
Stats stats_;

std::mutex smu_;                        // protects subs_; held during callbacks
std::vector<Sub> subs_;
int next_id_ = 1;

int ipc_sub_ = 0;                       // ipc_subscribe(4) id; protected by start_mu_
std::atomic<bool> stopped_gaps_{false};

Splitter splitter_;                     // ch4 reader thread only
std::vector<Telegram> telegrams_;       // ch4 reader thread only

void on_raw(int, u32 now, const u8 *buf, int n, void *)
{
	if (buf == nullptr || n <= 0)
		return;
	telegrams_.clear();
	splitter_.feed(buf, (usize)n, telegrams_);

	{
		std::lock_guard<std::mutex> lock(smu_);
		for (const Sub &s : subs_)
			if (s.h)
				s.h(now, buf, (usize)n, telegrams_);
	}

	bool gaps = splitter_.telegrams() >= kGapCheckAfter &&
	            splitter_.gaps() * 5 > splitter_.telegrams();
	{
		std::lock_guard<std::mutex> lock(mu_);
		stats_.telegrams = splitter_.telegrams();
		stats_.gaps = splitter_.gaps();
		stats_.missing = splitter_.missing();
		stats_.skipped = splitter_.skipped();
		if (gaps)
			stats_.state = "stopped: gaps";
	}
	if (gaps) {
		stopped_gaps_ = true;
		log_msg("ipc4: ch4 STOP: %u gaps (%u telegrams missing) in %u telegrams: dev-ipc "
		        "shares them between readers, MMI3GApplication would miss ours",
		        splitter_.gaps(), splitter_.missing(), splitter_.telegrams());
		ipc_stop(4, "ipc4: gaps");
		std::lock_guard<std::mutex> lock(smu_);
		for (const Sub &s : subs_)
			if (s.on_stop)
				s.on_stop("gaps");
	}
}

} // namespace

int subscribe(Handler h, const char *name, StopHandler on_stop)
{
	if (!h)
		return -1;
	std::lock_guard<std::mutex> slock(start_mu_);
	if (stopped_gaps_)
		return -1;

	int id;
	{
		std::lock_guard<std::mutex> lock(smu_);
		id = next_id_++;
		subs_.push_back(Sub{id, name, std::move(h), std::move(on_stop)});
	}

	if (ipc_sub_ <= 0) {
		splitter_ = Splitter();
		int sub = ipc_subscribe(4, on_raw, nullptr, "ipc4");
		if (sub < 0) {
			{
				std::lock_guard<std::mutex> lock(smu_);
				for (usize i = 0; i < subs_.size(); i++) {
					if (subs_[i].id == id) {
						subs_.erase(subs_.begin() + (isize)i);
						break;
					}
				}
			}
			std::lock_guard<std::mutex> lock(mu_);
			stats_.state = ipc_state(4);
			return -1;
		}
		ipc_sub_ = sub;
		std::lock_guard<std::mutex> lock(mu_);
		stats_.state = "reading";
	}
	return id;
}

void unsubscribe(int id)
{
	if (id <= 0)
		return;
	std::lock_guard<std::mutex> slock(start_mu_);
	bool empty = false;
	{
		std::lock_guard<std::mutex> lock(smu_);
		for (usize i = 0; i < subs_.size(); i++) {
			if (subs_[i].id == id) {
				subs_.erase(subs_.begin() + (isize)i);
				break;
			}
		}
		empty = subs_.empty();
	}
	if (empty && ipc_sub_ > 0) {
		int old = ipc_sub_;
		ipc_sub_ = 0;
		ipc_unsubscribe(old);
		std::lock_guard<std::mutex> lock(mu_);
		if (!stopped_gaps_)
			stats_.state = "stopped";
	}
}

Stats stats()
{
	std::lock_guard<std::mutex> lock(mu_);
	return stats_;
}

} // namespace ipc4

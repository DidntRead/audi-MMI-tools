// ch5.cpp - see ch5.h.
#include "ch5.h"

extern "C" {
#include "ipc.h"
}

#include <mutex>

namespace ipc5 {

namespace {

struct Sub {
	int id;
	const char *name;
	Handler h;
};

// Lock order mirrors ch4.cpp: start_mu_ is never taken by on_raw;
// ipc_subscribe()/ipc_unsubscribe() are never called while holding smu_ or mu_.
std::mutex start_mu_;

std::mutex mu_;                         // protects stats_
Stats stats_;

std::mutex smu_;                        // protects subs_; held during callbacks
std::vector<Sub> subs_;
int next_id_ = 1;

int ipc_sub_ = 0;                       // ipc_subscribe(5) id; protected by start_mu_

Splitter splitter_;                     // ch5 reader thread only
std::vector<Record> records_;           // ch5 reader thread only

void on_raw(int, u32 now, const u8 *buf, int n, void *)
{
	if (buf == nullptr || n <= 0)
		return;
	records_.clear();
	splitter_.feed(buf, (usize)n, records_);

	{
		std::lock_guard<std::mutex> lock(mu_);
		stats_.records = splitter_.records();
		stats_.skipped = splitter_.skipped();
	}

	std::lock_guard<std::mutex> lock(smu_);
	for (const Sub &s : subs_)
		if (s.h)
			s.h(now, buf, (usize)n, records_);
}

} // namespace

int subscribe(Handler h, const char *name)
{
	if (!h)
		return -1;
	std::lock_guard<std::mutex> slock(start_mu_);

	int id;
	{
		std::lock_guard<std::mutex> lock(smu_);
		id = next_id_++;
		subs_.push_back(Sub{id, name, std::move(h)});
	}

	if (ipc_sub_ <= 0) {
		splitter_ = Splitter();
		int sub = ipc_subscribe(5, on_raw, nullptr, "ipc5");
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
			stats_.state = ipc_state(5);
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
		stats_.state = "stopped";
	}
}

Stats stats()
{
	std::lock_guard<std::mutex> lock(mu_);
	return stats_;
}

} // namespace ipc5

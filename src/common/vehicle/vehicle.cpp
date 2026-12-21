// vehicle.cpp - see vehicle.h.
#include "vehicle.h"

#include "camera.h"

extern "C" {
#include "ipc.h"
#include "log.h"
}

#include <mutex>
#include <vector>

namespace vehicle {

namespace {

struct Sub {
	int id;
	u32 mask;
	const char *name;
	Handler h;
};

std::mutex mu;                          // protects tracker_
Tracker tracker_;

std::mutex smu;                         // protects subs_; held during callbacks
std::vector<Sub> subs_;
int next_id_ = 1;

ch5::Splitter ch5_splitter_;            // ch5 reader thread only
std::vector<ch5::Record> ch5_recs_;     // ch5 reader thread only

int ch4_sub_ = 0;                       // camera::subscribe_ch4 id
int ch5_sub_ = 0;                       // ipc_subscribe(5) id
bool started_ = false;

void deliver(u32 chg, const State &snap)
{
	if (chg == 0)
		return;
	std::lock_guard<std::mutex> lock(smu);
	for (const Sub &s : subs_)
		if (s.h && (chg & s.mask) != 0)
			s.h(chg & s.mask, snap);
}

void on_ch4(u32 ms, const u8 *, usize, const std::vector<ipc4::Telegram> &ts)
{
	if (ts.empty())
		return;
	u32 chg = 0;
	State snap;
	{
		std::lock_guard<std::mutex> lock(mu);
		for (const ipc4::Telegram &t : ts)
			chg |= tracker_.feed_ch4(t, ms);
		if (chg != 0)
			snap = tracker_.state();
	}
	deliver(chg, snap);
}

void on_ch5(int, u32 ms, const u8 *buf, int n, void *)
{
	if (buf == nullptr || n <= 0)
		return;
	ch5_recs_.clear();
	ch5_splitter_.feed(buf, (usize)n, ch5_recs_);
	u32 chg = 0;
	State snap;
	{
		std::lock_guard<std::mutex> lock(mu);
		for (const ch5::Record &r : ch5_recs_)
			chg |= tracker_.feed_ch5(r, ms);
		tracker_.set_ch5_skipped(ch5_splitter_.skipped());
		if (chg != 0)
			snap = tracker_.state();
	}
	deliver(chg, snap);
}

} // namespace

void start()
{
	if (started_)
		return;
	{
		std::lock_guard<std::mutex> lock(mu);
		tracker_ = Tracker();
	}
	ch5_splitter_ = ch5::Splitter();
	ch4_sub_ = camera::subscribe_ch4(on_ch4, "vehicle");
	ch5_sub_ = ipc_subscribe(5, on_ch5, nullptr, "vehicle");
	if (ch5_sub_ < 0) {
		log_msg("vehicle: no ch5 (%s): ch4 only", ipc_state(5));
		ch5_sub_ = 0;
	}
	started_ = true;
}

void stop()
{
	if (!started_)
		return;
	if (ch4_sub_ > 0) {
		camera::unsubscribe_ch4(ch4_sub_);
		ch4_sub_ = 0;
	}
	if (ch5_sub_ > 0) {
		ipc_unsubscribe(ch5_sub_);
		ch5_sub_ = 0;
	}
	started_ = false;
}

State snapshot()
{
	std::lock_guard<std::mutex> lock(mu);
	return tracker_.state();
}

const char *ch5_state()
{
	return ipc_state(5);
}

int subscribe(Handler h, u32 mask, const char *name)
{
	std::lock_guard<std::mutex> lock(smu);
	int id = next_id_++;
	subs_.push_back(Sub{id, mask, name, std::move(h)});
	return id;
}

void unsubscribe(int id)
{
	std::lock_guard<std::mutex> lock(smu);
	for (usize i = 0; i < subs_.size(); i++) {
		if (subs_[i].id == id) {
			subs_.erase(subs_.begin() + (isize)i);
			return;
		}
	}
}

} // namespace vehicle

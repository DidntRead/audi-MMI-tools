// vehicle.cpp - see vehicle.h.
#include "vehicle.h"

#include "ch4.h"
#include "ch5.h"

extern "C" {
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

int ch4_sub_ = 0;                       // ipc4::subscribe id
int ch5_sub_ = 0;                       // ipc5::subscribe id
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

void on_ch5(u32 ms, const u8 *, usize, const std::vector<ipc5::Record> &recs)
{
	u32 chg = 0;
	State snap;
	{
		std::lock_guard<std::mutex> lock(mu);
		for (const ipc5::Record &r : recs)
			chg |= tracker_.feed_ch5(r, ms);
		tracker_.set_ch5_skipped(ipc5::stats().skipped);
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
	ch4_sub_ = ipc4::subscribe(on_ch4, "vehicle");
	if (ch4_sub_ < 0) {
		log_msg("vehicle: no ch4 (%s): ch5 only", ipc4::stats().state);
		ch4_sub_ = 0;
	}
	ch5_sub_ = ipc5::subscribe(on_ch5, "vehicle");
	if (ch5_sub_ < 0) {
		log_msg("vehicle: no ch5 (%s): ch4 only", ipc5::stats().state);
		ch5_sub_ = 0;
	}
	started_ = true;
}

void stop()
{
	if (!started_)
		return;
	if (ch4_sub_ > 0) {
		ipc4::unsubscribe(ch4_sub_);
		ch4_sub_ = 0;
	}
	if (ch5_sub_ > 0) {
		ipc5::unsubscribe(ch5_sub_);
		ch5_sub_ = 0;
	}
	started_ = false;
}

State snapshot()
{
	std::lock_guard<std::mutex> lock(mu);
	return tracker_.state();
}

std::optional<bool> night_mode()
{
	std::lock_guard<std::mutex> lock(mu);
	return tracker_.state().night_mode();
}

std::optional<u8> illumination_pct()
{
	std::lock_guard<std::mutex> lock(mu);
	return tracker_.state().illumination_pct();
}

std::optional<bool> moving()
{
	std::lock_guard<std::mutex> lock(mu);
	return tracker_.state().moving();
}

std::optional<f32> speed_kmh()
{
	std::lock_guard<std::mutex> lock(mu);
	return tracker_.state().speed_kmh();
}

std::optional<bool> in_reverse()
{
	std::lock_guard<std::mutex> lock(mu);
	return tracker_.state().in_reverse();
}

Gear gear()
{
	std::lock_guard<std::mutex> lock(mu);
	return tracker_.state().gear_enum();
}

u32 aa_driving_status()
{
	std::lock_guard<std::mutex> lock(mu);
	return tracker_.state().aa_driving_status();
}

std::optional<bool> engine_running()
{
	std::lock_guard<std::mutex> lock(mu);
	return tracker_.state().engine_running();
}

std::optional<u8> blower_level()
{
	std::lock_guard<std::mutex> lock(mu);
	return tracker_.state().blower_level();
}

std::optional<f32> unit_temp_c()
{
	std::lock_guard<std::mutex> lock(mu);
	return tracker_.state().unit_temp_c();
}

std::optional<f32> board_temp_c()
{
	std::lock_guard<std::mutex> lock(mu);
	return tracker_.state().board_temp_c();
}

std::optional<Clock> car_clock()
{
	std::lock_guard<std::mutex> lock(mu);
	return tracker_.state().car_clock();
}

std::optional<Consumption> avg_consumption()
{
	std::lock_guard<std::mutex> lock(mu);
	return tracker_.state().avg_consumption();
}

std::optional<Consumption> period_avg_consumption()
{
	std::lock_guard<std::mutex> lock(mu);
	return tracker_.state().period_avg_consumption();
}

std::optional<Consumption> inst_consumption()
{
	std::lock_guard<std::mutex> lock(mu);
	return tracker_.state().inst_consumption();
}

std::optional<u8> tank_level_pct()
{
	std::lock_guard<std::mutex> lock(mu);
	return tracker_.state().tank_level_pct();
}

std::optional<bool> low_fuel()
{
	std::lock_guard<std::mutex> lock(mu);
	return tracker_.state().low_fuel();
}

std::optional<Distance> range()
{
	std::lock_guard<std::mutex> lock(mu);
	return tracker_.state().range();
}

std::optional<Distance> odometer()
{
	std::lock_guard<std::mutex> lock(mu);
	return tracker_.state().odometer();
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

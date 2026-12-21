// test_vehicle.cpp - host unit tests for src/common/ipc (ipc5.h) and src/common/vehicle (signals.h).
#include "types.h"
#include "check.h"
#include "ipc4.h"
#include "ipc5.h"
#include "signals.h"

#include <cstring>
#include <vector>

namespace {

ipc4::Telegram make_most(u8 fblock, u8 inst, u16 fct, u16 op, const std::vector<u8> &payload)
{
	ipc4::Telegram t;
	t.counter = 1;
	t.type = 1;
	t.body = {0x00, fblock, inst, (u8)(fct >> 8), (u8)fct, (u8)op, (u8)(op >> 8),
	          (u8)payload.size(), (u8)(payload.size() >> 8), 0xFF};
	t.body.insert(t.body.end(), payload.begin(), payload.end());
	return t;
}

ipc4::Telegram make_bap(u8 lsg, u8 fid, const std::vector<u8> &payload)
{
	std::vector<u8> stream = {lsg, fid, (u8)payload.size(), (u8)(payload.size() >> 8)};
	stream.insert(stream.end(), payload.begin(), payload.end());
	return make_most(ipc4::kBapFblock, 0x01, ipc4::kBapFct, vehicle::kMostOpStatus, stream);
}

std::vector<u8> make_ch5_bytes(u8 tag, u8 subtag, const std::vector<u8> &payload, u16 ts)
{
	std::vector<u8> v = {tag, subtag, (u8)payload.size(), (u8)(payload.size() >> 8)};
	v.insert(v.end(), payload.begin(), payload.end());
	v.push_back((u8)ts);
	v.push_back((u8)(ts >> 8));
	return v;
}

void test_ch5_splitter()
{
	ipc5::Splitter sp;
	std::vector<ipc5::Record> out;

	// Real RIZ + REV + TEMPERATURE records from docs/vehicle-data.md §3.3
	std::vector<u8> r1 = make_ch5_bytes(0x02, 0x01, {0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}, 100);
	std::vector<u8> r2 = make_ch5_bytes(0x03, 0x01, {0x01, 0x00, 0x00, 0x00}, 200);
	std::vector<u8> r3 = make_ch5_bytes(0x0f, 0x03,
	                                    {0xea, 0x01, 0x78, 0x00, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}, 300);

	std::vector<u8> stream;
	// Leading garbage bytes (unknown tags 0x55, 0xAA) to verify resync
	stream.push_back(0x55);
	stream.push_back(0xAA);
	stream.insert(stream.end(), r1.begin(), r1.end());
	stream.insert(stream.end(), r2.begin(), r2.end());
	stream.insert(stream.end(), r3.begin(), r3.end());

	// Feed 1 byte at a time to exercise split-read handling
	for (u8 b : stream)
		sp.feed(&b, 1, out);

	CHECK_EQ(out.size(), 3);
	CHECK_EQ(sp.records(), 3);
	CHECK_EQ(sp.skipped(), 2);

	CHECK_EQ(out[0].tag, 0x02);
	CHECK_EQ(out[0].subtag, 0x01);
	CHECK_EQ(out[0].ts, 100);
	CHECK_EQ(out[0].payload.size(), 8);

	CHECK_EQ(out[1].tag, 0x03);
	CHECK_EQ(out[1].ts, 200);
	CHECK_EQ(out[1].payload.size(), 4);

	CHECK_EQ(out[2].tag, 0x0f);
	CHECK_EQ(out[2].subtag, 0x03);
	CHECK_EQ(out[2].ts, 300);
	CHECK_EQ(out[2].payload.size(), 16);

	CHECK_STR(ipc5::tag_name(0x02), "RIZ");
	CHECK_STR(ipc5::tag_name(0x0f), "TEMPERATURE");
	CHECK_STR(ipc5::tag_name(0x99), "?");
}

void test_ch4_signals()
{
	vehicle::Tracker tr;

	// Night mode: DA01.0C0D
	u32 c = tr.feed_ch4(make_most(0xDA, 0x01, 0x0C0D, 0x0C, {0x51, 0x64}), 1000);
	CHECK_EQ(c, vehicle::kChgNight);
	CHECK(tr.state().night.known);
	CHECK(tr.state().night.active);
	CHECK_EQ(tr.state().night.illum_pct, 0x51);
	CHECK_EQ(tr.state().night.illum2_pct, 0x64);

	// Duplicate value: no change flag, updates incremented
	c = tr.feed_ch4(make_most(0xDA, 0x01, 0x0C0D, 0x0C, {0x51, 0x64}), 1100);
	CHECK_EQ(c, 0);
	CHECK_EQ(tr.state().night.updates, 2);

	// Error op (0x0F): ignored
	c = tr.feed_ch4(make_most(0xDA, 0x01, 0x0C0D, 0x0F, {0x00, 0x64}), 1200);
	CHECK_EQ(c, 0);
	CHECK(tr.state().night.active);

	// Lights off
	c = tr.feed_ch4(make_most(0xDA, 0x01, 0x0C0D, 0x0C, {0x00, 0x64}), 1300);
	CHECK_EQ(c, vehicle::kChgNight);
	CHECK(!tr.state().night.active);

	// Driving state: DA01.0C10 (3.03 km/h, fwd, moving, >3 km/h)
	c = tr.feed_ch4(make_most(0xDA, 0x01, 0x0C10, 0x0C,
	                          {0x01, 0x2f, 0x01, 0x01, 0x00, 0x02, 0, 0, 0, 0x02, 0x02}), 2000);
	CHECK((c & vehicle::kChgDriving) != 0);
	CHECK((c & vehicle::kChgGear) != 0);
	CHECK_EQ(tr.state().driving.speed_ckmh, 303);
	CHECK_EQ(tr.state().speed_mm_s(), 841); // 303 * 25 / 9 = 841
	CHECK(tr.state().is_moving());
	CHECK(!tr.state().is_standstill());
	CHECK(tr.state().driving.above_3kmh);
	CHECK(!tr.state().driving.above_15kmh);
	CHECK_EQ(tr.state().aa_driving_status(), vehicle::kDriveFullyRestricted);
	CHECK(!tr.state().gear.reverse);
	CHECK(tr.state().gear_enum() == vehicle::Gear::Forward);

	// Above 15 km/h (15.41 km/h = 0x0605)
	c = tr.feed_ch4(make_most(0xDA, 0x01, 0x0C10, 0x0C,
	                          {0x06, 0x05, 0x01, 0x01, 0x02, 0x02, 0, 0, 0, 0x02, 0x02}), 2100);
	CHECK((c & vehicle::kChgDriving) != 0);
	CHECK(tr.state().driving.above_15kmh);

	// Reverse + standstill
	c = tr.feed_ch4(make_most(0xDA, 0x01, 0x0C10, 0x0C,
	                          {0x00, 0x00, 0x02, 0x02, 0x00, 0x00, 0, 0, 0, 0x00, 0x00}), 2200);
	CHECK((c & vehicle::kChgGear) != 0);
	CHECK(tr.state().is_standstill());
	CHECK_EQ(tr.state().aa_driving_status(), vehicle::kDriveUnrestricted);
	CHECK(tr.state().gear.reverse);
	CHECK(tr.state().gear_enum() == vehicle::Gear::Reverse);

	// Internal unit temperature: FB01.0D06 (0x74 = 116 -> 16 C; 0x85 = 133 -> 33 C; 0x5a = 90 -> -10 C)
	c = tr.feed_ch4(make_most(0xFB, 0x01, 0x0D06, 0x0C, {0x74}), 3000);
	CHECK_EQ(c, vehicle::kChgUnitTemp);
	CHECK(tr.state().unit_temp.known);
	CHECK_EQ(tr.state().unit_temp.raw, 0x74);
	CHECK_EQ(tr.state().unit_temp.temp_c, 16);

	c = tr.feed_ch4(make_most(0xFB, 0x01, 0x0D06, 0x0C, {0x85}), 3100);
	CHECK_EQ(c, vehicle::kChgUnitTemp);
	CHECK_EQ(tr.state().unit_temp.temp_c, 33);

	c = tr.feed_ch4(make_most(0xFB, 0x01, 0x0D06, 0x0C, {0x5a}), 3200);
	CHECK_EQ(tr.state().unit_temp.temp_c, -10);

	// Sound info: DA01.0C0E (blower 12, engine on, reverse active)
	c = tr.feed_ch4(make_most(0xDA, 0x01, 0x0C0E, 0x0C, {12, 1, 0, 2, 0}), 4000);
	CHECK((c & vehicle::kChgEngine) != 0);
	CHECK(tr.state().engine.running);
	CHECK_EQ(tr.state().engine.blower, 12);
	CHECK(tr.state().gear.c0e_reverse);

	// Clamp: DA01.0C0A
	c = tr.feed_ch4(make_most(0xDA, 0x01, 0x0C0A, 0x0C, {0, 2, 2, 0, 0, 0, 7, 0, 0, 0, 0, 0}), 4100);
	CHECK_EQ(c, vehicle::kChgEngine);
	CHECK_EQ(tr.state().engine.clamp_b1, 2);
	CHECK_EQ(tr.state().engine.clamp_b2, 2);
	CHECK_EQ(tr.state().engine.clamp_b6, 7);

	// Cluster distance counter: DD01.0405
	c = tr.feed_ch4(make_most(0xDD, 0x01, 0x0405, 0x0C, {0x08, 0x42}), 4200);
	CHECK_EQ(c, vehicle::kChgDriving);
	CHECK_EQ(tr.state().wheels.dist_b0, 0x08);
	CHECK_EQ(tr.state().wheels.dist_counter, 0x42);

	// BAP clock: 11.11 (10:15:07)
	c = tr.feed_ch4(make_bap(0x11, 0x11, {0x0a, 0x0f, 0x07}), 5000);
	CHECK_EQ(c, vehicle::kChgClock);
	CHECK(tr.state().clock.known);
	CHECK_EQ(tr.state().clock.hour, 10);
	CHECK_EQ(tr.state().clock.minute, 15);
	CHECK_EQ(tr.state().clock.second, 7);

	// BAP steering trajectory: 0A.1F
	c = tr.feed_ch4(make_bap(0x0A, 0x1F, {0x00, 0x10, 0x12, 0x02, 0x34, 0x04}), 5100);
	CHECK_EQ(c, vehicle::kChgSteering);
	CHECK(tr.state().steering.traj_known);
	CHECK_EQ(tr.state().steering.traj_side, 0x10);
	CHECK_EQ(tr.state().steering.traj_r1, 0x0212);
	CHECK_EQ(tr.state().steering.traj_r2, 0x0434);

	// TankInfo: DA01.0C11 (normal then low-fuel warning)
	c = tr.feed_ch4(make_most(0xDA, 0x01, 0x0C11, 0x0C, {0x01, 0x01}), 5200);
	CHECK_EQ(c, vehicle::kChgFuel);
	CHECK(tr.state().fuel.tank_info_known);
	CHECK(!tr.state().fuel.low_fuel_warn);
	CHECK(!tr.state().fuel.tank_fault);

	c = tr.feed_ch4(make_most(0xDA, 0x01, 0x0C11, 0x0C, {0x02, 0x01}), 5300);
	CHECK_EQ(c, vehicle::kChgFuel);
	CHECK(tr.state().fuel.low_fuel_warn);
	CHECK(!tr.state().fuel.tank_fault);

	// BAP 0F.27 BCTanklevel: 64% valid, 0x65 (101) ignored
	c = tr.feed_ch4(make_bap(0x0F, 0x27, {64}), 5400);
	CHECK_EQ(c, vehicle::kChgFuel);
	CHECK(tr.state().fuel.tank_pct_known);
	CHECK_EQ(tr.state().fuel.tank_pct, 64);
	CHECK((tr.state().fuel.bc_fids_seen & ((u64)1 << 0x27)) != 0);

	c = tr.feed_ch4(make_bap(0x0F, 0x27, {0x65}), 5450);
	CHECK_EQ(c, 0);
	CHECK_EQ(tr.state().fuel.tank_pct, 64);

	// BAP 0F.16 BCCurrentRange: 520 km (0x0208 LE, unit 1), invalid 0x4000 ignored
	c = tr.feed_ch4(make_bap(0x0F, 0x16, {0x08, 0x02, 0x01}), 5500);
	CHECK_EQ(c, vehicle::kChgFuel);
	CHECK(tr.state().fuel.range_known);
	CHECK_EQ(tr.state().fuel.range, 520);
	CHECK_EQ(tr.state().fuel.range_unit, 1);

	c = tr.feed_ch4(make_bap(0x0F, 0x16, {0x00, 0x40, 0x01}), 5550);
	CHECK_EQ(c, 0);
	CHECK_EQ(tr.state().fuel.range, 520);

	// BAP 0F.17 BCCurrentDistance (odometer): 123456 km (0x0001E240 LE, unit 1), > 0x400000 ignored
	c = tr.feed_ch4(make_bap(0x0F, 0x17, {0x40, 0xe2, 0x01, 0x00, 0x01}), 5600);
	CHECK_EQ(c, vehicle::kChgFuel);
	CHECK(tr.state().fuel.odometer_known);
	CHECK_EQ(tr.state().fuel.odometer, 123456);
	CHECK_EQ(tr.state().fuel.odometer_unit, 1);

	c = tr.feed_ch4(make_bap(0x0F, 0x17, {0x01, 0x00, 0x40, 0x00, 0x01}), 5650);
	CHECK_EQ(c, 0);
	CHECK_EQ(tr.state().fuel.odometer, 123456);

	// BAP 0F.15 / 0F.18 / 0F.1C / 0F.20 consumption (0.1 units) + 0F.24 refuel time
	c = tr.feed_ch4(make_bap(0x0F, 0x15, {78, 0x00, 0x01}), 5700); // 7.8 l/100km
	CHECK_EQ(c, vehicle::kChgFuel);
	CHECK(tr.state().fuel.inst_cons_known);
	CHECK_EQ(tr.state().fuel.inst_cons, 78);
	CHECK_EQ(tr.state().fuel.inst_cons_unit, 1);

	c = tr.feed_ch4(make_bap(0x0F, 0x18, {65, 0x00, 0x01}), 5710); // 6.5 ST
	CHECK_EQ(c, vehicle::kChgFuel);
	CHECK_EQ(tr.state().fuel.st_avg_cons, 65);

	c = tr.feed_ch4(make_bap(0x0F, 0x1C, {71, 0x00, 0x01}), 5720); // 7.1 LT
	CHECK_EQ(c, vehicle::kChgFuel);
	CHECK_EQ(tr.state().fuel.lt_avg_cons, 71);

	c = tr.feed_ch4(make_bap(0x0F, 0x20, {82, 0x00, 0x02}), 5730); // 8.2 km/l CY
	CHECK_EQ(c, vehicle::kChgFuel);
	CHECK_EQ(tr.state().fuel.cy_avg_cons, 82);
	CHECK_EQ(tr.state().fuel.cy_avg_unit, 2);

	c = tr.feed_ch4(make_bap(0x0F, 0x24, {0x2c, 0x01}), 5740); // 300
	CHECK_EQ(c, vehicle::kChgFuel);
	CHECK(tr.state().fuel.refuel_time_known);
	CHECK_EQ(tr.state().fuel.refuel_time, 300);

	// BAP 0F.2A & 0F.2B (0.01 units, unit 1=l/100km, 2=km/l, 3=mpg; 0xfffd=overflow;
	// 0xfff1..0xfffc, 0xfffe, 0xffff and unit 0 ignored)
	c = tr.feed_ch4(make_bap(0x0F, 0x2A, {0x01, 0x3d, 0x23}), 5800); // 90.21 l/100km
	CHECK_EQ(c, vehicle::kChgFuel);
	CHECK(tr.state().fuel.stat_cur_known);
	CHECK_EQ(tr.state().fuel.stat_cur_unit, 1);
	CHECK_EQ(tr.state().fuel.stat_cur_cons, 0x233d);

	c = tr.feed_ch4(make_bap(0x0F, 0x2A, {0x01, 0xff, 0xff}), 5810);
	CHECK_EQ(c, 0);
	c = tr.feed_ch4(make_bap(0x0F, 0x2A, {0x00, 0x52, 0x03}), 5812);
	CHECK_EQ(c, 0);
	CHECK_EQ(tr.state().fuel.stat_cur_cons, 0x233d);

	c = tr.feed_ch4(make_bap(0x0F, 0x2B, {0x94, 0x03, 0x01, 0x52, 0x03}), 5820); // 8.50 l/100km
	CHECK_EQ(c, vehicle::kChgFuel);
	CHECK(tr.state().fuel.stat_avg_known);
	CHECK_EQ(tr.state().fuel.stat_trip, 0x94);
	CHECK_EQ(tr.state().fuel.stat_val_cnt, 0x03);
	CHECK_EQ(tr.state().fuel.stat_avg_unit, 1);
	CHECK_EQ(tr.state().fuel.stat_avg_cons, 850);

	// 0xfffd = overflow (>max), accepted; 0xfff5 / 0xfffe ignored
	c = tr.feed_ch4(make_bap(0x0F, 0x2B, {0x94, 0x04, 0x01, 0xfd, 0xff}), 5825);
	CHECK_EQ(c, vehicle::kChgFuel);
	CHECK_EQ(tr.state().fuel.stat_avg_cons, vehicle::kBcStatOverflow);

	c = tr.feed_ch4(make_bap(0x0F, 0x2B, {0x94, 0x05, 0x01, 0xf5, 0xff}), 5830);
	CHECK_EQ(c, 0);
	c = tr.feed_ch4(make_bap(0x0F, 0x2B, {0x94, 0x05, 0x01, 0xfe, 0xff}), 5832);
	CHECK_EQ(c, 0);
	CHECK_EQ(tr.state().fuel.stat_avg_cons, vehicle::kBcStatOverflow);
}

void test_ch5_signals()
{
	vehicle::Tracker tr;

	// RIZ: stationary then moving
	ipc5::Record riz;
	riz.tag = ipc5::kTagRiz;
	riz.subtag = 0x01;
	riz.payload = {0x04, 0x00, 0, 0, 0, 0, 0, 0};
	u32 c = tr.feed_ch5(riz, 100);
	CHECK((c & vehicle::kChgNewTag) != 0);
	CHECK((c & vehicle::kChgDriving) != 0);
	CHECK(tr.state().wheels.riz_known);
	CHECK_EQ(tr.state().wheels.pulses[0], 4);
	CHECK(!tr.state().wheels.moving);
	CHECK(tr.state().is_standstill());

	// Same value again: still stationary, no new tag
	c = tr.feed_ch5(riz, 200);
	CHECK_EQ(c, 0);

	// Wheel counter advances -> moving
	riz.payload[0] = 0x05;
	c = tr.feed_ch5(riz, 300);
	CHECK_EQ(c, vehicle::kChgDriving);
	CHECK(tr.state().wheels.moving);
	CHECK(tr.state().is_moving());

	// REV: forwards then backwards; ch5 REV must not clobber ch4 0C0E reverse
	ipc5::Record rev;
	rev.tag = ipc5::kTagRev;
	rev.subtag = 0x01;
	rev.payload = {0x01, 0, 0, 0};
	c = tr.feed_ch5(rev, 400);
	CHECK((c & vehicle::kChgGear) != 0);
	CHECK(!tr.state().gear.reverse);

	rev.payload[0] = 0x02;
	c = tr.feed_ch5(rev, 500);
	CHECK_EQ(c, vehicle::kChgGear);
	CHECK(tr.state().gear.reverse);

	// 0C0E says reverse while stationary and ch5 REV says fwd -> stays reverse
	tr.feed_ch4(make_most(0xDA, 0x01, 0x0C0E, 0x0C, {5, 1, 0, 2, 0}), 520);
	rev.payload[0] = 0x01;
	tr.feed_ch5(rev, 540);
	CHECK(tr.state().gear.reverse);
	// 0C10 also says reverse, then 0C0E returns to fwd while 0C10 lags -> clears reverse
	tr.feed_ch4(make_most(0xDA, 0x01, 0x0C10, 0x0C,
	                      {0x00, 0x00, 0x02, 0x02, 0x00, 0x00, 0, 0, 0, 0, 0}), 550);
	tr.feed_ch4(make_most(0xDA, 0x01, 0x0C0E, 0x0C, {5, 1, 0, 1, 0}), 560);
	CHECK(!tr.state().gear.reverse);

	// TEMPERATURE: ch0 = 490 (49.0 C), ch1 = 120 (12.0 C)
	ipc5::Record tmp;
	tmp.tag = ipc5::kTagTemperature;
	tmp.subtag = 0x03;
	tmp.payload = {0xea, 0x01, 0x78, 0x00, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
	c = tr.feed_ch5(tmp, 600);
	CHECK((c & vehicle::kChgEnvironment) != 0);
	CHECK(tr.state().env.ch0_known);
	CHECK_EQ(tr.state().env.ch0_d10, 490);
	CHECK(tr.state().env.ch1_known);
	CHECK_EQ(tr.state().env.ch1_d10, 120);

	// Negative temp (-5.5 C = -55 = 0xFFC9)
	tmp.payload[2] = 0xc9;
	tmp.payload[3] = 0xff;
	c = tr.feed_ch5(tmp, 700);
	CHECK_EQ(c, vehicle::kChgEnvironment);
	CHECK_EQ(tr.state().env.ch1_d10, -55);

	// GearPosition (10 bytes, byte 9 = gear)
	ipc5::Record gp;
	gp.tag = ipc5::kTagGearPosition;
	gp.payload = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0x05};
	c = tr.feed_ch5(gp, 800);
	CHECK((c & vehicle::kChgGear) != 0);
	CHECK(tr.state().gear.gear_pos_known);
	CHECK_EQ(tr.state().gear.gear_pos_raw, 0x05);

	// BrakeLightESP + STR_ANGLE + GYRO + 3DAcceleration
	ipc5::Record brk;
	brk.tag = ipc5::kTagBrakeLightEsp;
	brk.payload = {0x01, 0x02};
	c = tr.feed_ch5(brk, 900);
	CHECK((c & vehicle::kChgBrake) != 0);
	CHECK_EQ(tr.state().brake.esp_raw[0], 0x01);

	ipc5::Record str;
	str.tag = ipc5::kTagStrAngle;
	str.payload = {0x11, 0x22, 0x33};
	c = tr.feed_ch5(str, 950);
	CHECK((c & vehicle::kChgSteering) != 0);
	CHECK(tr.state().steering.angle_known);

	ipc5::Record gyro;
	gyro.tag = ipc5::kTagGyro;
	gyro.payload = {1, 2, 3, 4, 5, 6};
	c = tr.feed_ch5(gyro, 1000);
	CHECK((c & vehicle::kChgImu) != 0);
	CHECK_EQ(tr.state().imu.gyro_updates, 1);
}

void test_convenience_getters()
{
	vehicle::Tracker tr;
	const vehicle::State &s = tr.state();

	// Nothing known yet -> std::nullopt
	CHECK(!s.night_mode().has_value());
	CHECK(!s.illumination_pct().has_value());
	CHECK(!s.moving().has_value());
	CHECK(!s.speed_kmh().has_value());
	CHECK(!s.in_reverse().has_value());
	CHECK(!s.engine_running().has_value());
	CHECK(!s.blower_level().has_value());
	CHECK(!s.unit_temp_c().has_value());
	CHECK(!s.board_temp_c().has_value());
	CHECK(!s.car_clock().has_value());
	CHECK(!s.avg_consumption().has_value());
	CHECK(!s.period_avg_consumption().has_value());
	CHECK(!s.inst_consumption().has_value());
	CHECK(!s.tank_level_pct().has_value());
	CHECK(!s.low_fuel().has_value());
	CHECK(!s.range().has_value());
	CHECK(!s.odometer().has_value());

	// Unit temp fallback: FB01.0D06 first (1 C), then overridden by ch5 ch1 (0.1 C)
	tr.feed_ch4(make_most(0xFB, 0x01, 0x0D06, 0x0C, {120}), 100); // 20 C
	CHECK(s.unit_temp_c().has_value());
	CHECK_EQ((int)(*s.unit_temp_c() * 10.0f), 200);

	ipc5::Record tmp;
	tmp.tag = ipc5::kTagTemperature;
	tmp.subtag = 0x03;
	tmp.payload = {0x90, 0x01, 0xcf, 0x00, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}; // ch0=40.0, ch1=20.7
	tr.feed_ch5(tmp, 200);
	CHECK_EQ((int)(*s.unit_temp_c() * 10.0f + 0.5f), 207);
	CHECK(s.board_temp_c().has_value());
	CHECK_EQ((int)(*s.board_temp_c() * 10.0f + 0.5f), 400);

	// Night, driving, gear, engine, clock
	tr.feed_ch4(make_most(0xDA, 0x01, 0x0C0D, 0x0C, {0x61, 0x64}), 300);
	CHECK(*s.night_mode());
	CHECK_EQ(*s.illumination_pct(), 0x61);

	tr.feed_ch4(make_most(0xDA, 0x01, 0x0C10, 0x0C,
	                      {0x05, 0xdc, 0x01, 0x01, 0x02, 0x02, 0, 0, 0, 0, 0}), 310); // 15.00 km/h
	CHECK(*s.moving());
	CHECK_EQ((int)(*s.speed_kmh() * 100.0f + 0.5f), 1500);
	CHECK(!*s.in_reverse());

	tr.feed_ch4(make_most(0xDA, 0x01, 0x0C0E, 0x0C, {7, 1, 0, 2, 0}), 320);
	CHECK(*s.in_reverse());
	CHECK(*s.engine_running());
	CHECK_EQ(*s.blower_level(), 7);

	tr.feed_ch4(make_bap(0x11, 0x11, {20, 42, 15}), 330);
	CHECK(s.car_clock().has_value());
	CHECK_EQ(s.car_clock()->hour, 20);
	CHECK_EQ(s.car_clock()->minute, 42);

	// Consumption fallback: 0F.2B first, then 0F.2A overrides avg_consumption()
	tr.feed_ch4(make_bap(0x0F, 0x2B, {1, 2, 1, 0xfd, 0xff}), 400); // overflow
	CHECK(s.period_avg_consumption().has_value());
	CHECK(s.period_avg_consumption()->overflow);
	CHECK(s.avg_consumption().has_value());
	CHECK(s.avg_consumption()->overflow);
	CHECK_STR(vehicle::unit_name(s.avg_consumption()->unit), "l/100km");

	tr.feed_ch4(make_bap(0x0F, 0x2A, {1, 0x4e, 0x03}), 410); // 846 -> 8.46 l/100km
	CHECK(!s.avg_consumption()->overflow);
	CHECK_EQ((int)(s.avg_consumption()->value * 100.0f + 0.5f), 846);
	CHECK(s.avg_consumption()->unit == vehicle::ConsUnit::LPer100Km);

	tr.feed_ch4(make_bap(0x0F, 0x15, {12, 0, 4}), 420); // 1.2 l/h
	CHECK(s.inst_consumption().has_value());
	CHECK_EQ((int)(s.inst_consumption()->value * 10.0f + 0.5f), 12);
	CHECK_STR(vehicle::unit_name(s.inst_consumption()->unit), "l/h");

	// Tank, low fuel, range, odometer
	tr.feed_ch4(make_most(0xDA, 0x01, 0x0C11, 0x0C, {2, 1}), 430);
	CHECK(*s.low_fuel());
	tr.feed_ch4(make_bap(0x0F, 0x27, {18}), 435);
	CHECK_EQ(*s.tank_level_pct(), 18);
	tr.feed_ch4(make_bap(0x0F, 0x16, {0x96, 0x00, 0x01}), 440); // 150 km
	CHECK_EQ(s.range()->value, 150);
	CHECK_STR(vehicle::unit_name(s.range()->unit), "km");
	tr.feed_ch4(make_bap(0x0F, 0x17, {0x40, 0xe2, 0x01, 0x00, 0x02}), 445); // 123456 mi
	CHECK_EQ(s.odometer()->value, 123456);
	CHECK_STR(vehicle::unit_name(s.odometer()->unit), "mi");
}

} // namespace

int main()
{
	test_ch5_splitter();
	test_ch4_signals();
	test_ch5_signals();
	test_convenience_getters();
	CHECK_DONE();
}

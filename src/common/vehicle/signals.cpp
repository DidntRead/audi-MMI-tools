// signals.cpp - see signals.h.
#include "signals.h"

#include <cstring>

namespace vehicle {

namespace {

u16 be16(const u8 *p)
{
	return (u16)(((u16)p[0] << 8) | (u16)p[1]);
}

u16 le16(const u8 *p)
{
	return (u16)((u16)p[0] | ((u16)p[1] << 8));
}

u32 le32(const u8 *p)
{
	return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

bool valid_stat_cons(u16 v)
{
	// Matches lsd.jxe CombiProcessor.e(I)Z: 0..0xfff0 valid (0.01 units), 0xfffd overflow.
	return v <= 0xfff0u || v == kBcStatOverflow;
}

bool mark_tag(Stats &s, u8 tag)
{
	if (tag < 32) {
		u32 bit = 1u << tag;
		if ((s.ch5_tags_low & bit) == 0) {
			s.ch5_tags_low |= bit;
			return true;
		}
		return false;
	}
	if (tag == ipc5::kTagTimeDate && !s.ch5_tag_timedate) {
		s.ch5_tag_timedate = true;
		return true;
	}
	if (tag == ipc5::kTagProtocol && !s.ch5_tag_protocol) {
		s.ch5_tag_protocol = true;
		return true;
	}
	return false;
}

bool update_reverse(GearState &g, u32 ms)
{
	bool known = g.c0e_known || g.c10_known || g.rev_known;
	// Precedence: ch4 0C0E > ch4 0C10 > ch5 REV.
	// In V850app.bin v1341, 0C10 byte 2 and ch5 REV share the same wheel-direction
	// bit (MOST 0x0E05 byte 1 bit 5), which can lag while stationary; 0C0E byte 3
	// comes from MOST 0x0E06 byte 6 (APS/reverse state) and switches immediately.
	bool rev = g.c0e_known ? g.c0e_reverse
		: (g.c10_known ? g.c10_reverse : (g.rev_known && g.rev_reverse));
	bool changed = (g.known != known) || (g.reverse != rev);
	g.known = known;
	g.reverse = rev;
	if (known)
		g.ms = ms;
	return changed;
}

} // namespace

u32 Tracker::feed_ch4(const ipc4::Telegram &t, u32 ms)
{
	st_.stats.ch4_telegrams++;
	if (t.type != 1)
		return 0;
	ipc4::Most m;
	if (!ipc4::parse_most(t.body, m))
		return 0;
	if (ipc4::is_bap(m)) {
		std::vector<ipc4::BapFn> fns;
		ipc4::parse_bap(m.payload, fns);
		u32 chg = 0;
		for (const ipc4::BapFn &f : fns)
			chg |= feed_bap(f, ms);
		return chg;
	}
	return feed_most(m, ms);
}

u32 Tracker::feed_most(const ipc4::Most &m, u32 ms)
{
	if (m.inst != 0x01 || m.op != kMostOpStatus)
		return 0;
	const std::vector<u8> &p = m.payload;

	if (m.fblock == kFblockCar) {
		if (m.fct == kFctInteriorLight && !p.empty()) {
			bool active = p[0] != 0;
			u8 p2 = p.size() >= 2 ? p[1] : 0;
			bool changed = !st_.night.known || st_.night.active != active ||
			               st_.night.illum_pct != p[0] || st_.night.illum2_pct != p2;
			st_.night.known = true;
			st_.night.active = active;
			st_.night.illum_pct = p[0];
			st_.night.illum2_pct = p2;
			st_.night.updates++;
			st_.night.ms = ms;
			return changed ? kChgNight : 0;
		}
		if (m.fct == kFctDrivingState && p.size() >= 6) {
			u16 spd = be16(p.data());
			u8 dir = p[2];
			u8 mot = p[3];
			bool a15 = p[4] == 2;
			bool a3 = p[5] == 2;
			bool d_chg = !st_.driving.known || st_.driving.speed_ckmh != spd ||
			             st_.driving.direction != dir || st_.driving.motion != mot ||
			             st_.driving.above_15kmh != a15 || st_.driving.above_3kmh != a3;
			st_.driving.known = true;
			st_.driving.speed_ckmh = spd;
			st_.driving.direction = dir;
			st_.driving.motion = mot;
			st_.driving.above_15kmh = a15;
			st_.driving.above_3kmh = a3;
			usize copy_n = p.size() < sizeof(st_.driving.raw) ? p.size() : sizeof(st_.driving.raw);
			std::memcpy(st_.driving.raw, p.data(), copy_n);
			st_.driving.raw_len = (u8)copy_n;
			st_.driving.updates++;
			st_.driving.ms = ms;

			u32 chg = d_chg ? kChgDriving : 0;
			if (dir == 1 || dir == 2) {
				bool rev = dir == 2;
				bool src_chg = !st_.gear.c10_known || st_.gear.c10_reverse != rev;
				st_.gear.c10_known = true;
				st_.gear.c10_reverse = rev;
				if (update_reverse(st_.gear, ms) || src_chg)
					chg |= kChgGear;
			}
			return chg;
		}
		if (m.fct == kFctSoundInfo && p.size() >= 4) {
			bool run = p[1] == 1;
			u8 blow = p[0];
			bool e_chg = !st_.engine.c0e_known || st_.engine.running != run ||
			             st_.engine.blower != blow;
			st_.engine.c0e_known = true;
			st_.engine.running = run;
			st_.engine.blower = blow;
			st_.engine.c0e_ms = ms;

			u32 chg = e_chg ? kChgEngine : 0;
			if (p[3] == 1 || p[3] == 2) {
				bool rev = p[3] == 2;
				bool src_chg = !st_.gear.c0e_known || st_.gear.c0e_reverse != rev;
				st_.gear.c0e_known = true;
				st_.gear.c0e_reverse = rev;
				if (update_reverse(st_.gear, ms) || src_chg)
					chg |= kChgGear;
			}
			return chg;
		}
		if (m.fct == kFctClampEnergy && p.size() >= 7) {
			bool changed = !st_.engine.clamp_known || st_.engine.clamp_b1 != p[1] ||
			               st_.engine.clamp_b2 != p[2] || st_.engine.clamp_b6 != p[6];
			st_.engine.clamp_known = true;
			st_.engine.clamp_b1 = p[1];
			st_.engine.clamp_b2 = p[2];
			st_.engine.clamp_b6 = p[6];
			st_.engine.clamp_ms = ms;
			return changed ? kChgEngine : 0;
		}
		if (m.fct == kFctTankInfo && p.size() >= 2) {
			bool low = p[0] == 2;
			bool flt = p[1] == 2;
			bool changed = !st_.fuel.tank_info_known || st_.fuel.tank_warn_raw != p[0] ||
			               st_.fuel.tank_status_raw != p[1];
			st_.fuel.tank_info_known = true;
			st_.fuel.low_fuel_warn = low;
			st_.fuel.tank_fault = flt;
			st_.fuel.tank_warn_raw = p[0];
			st_.fuel.tank_status_raw = p[1];
			st_.fuel.updates++;
			st_.fuel.ms = ms;
			return changed ? kChgFuel : 0;
		}
		return 0;
	}

	if (m.fblock == kFblockCluster && m.fct == kFctDistCounter && p.size() >= 2) {
		bool changed = !st_.wheels.dist_known || st_.wheels.dist_counter != p[1] ||
		               st_.wheels.dist_b0 != p[0];
		st_.wheels.dist_known = true;
		st_.wheels.dist_b0 = p[0];
		st_.wheels.dist_counter = p[1];
		st_.wheels.dist_updates++;
		st_.wheels.dist_ms = ms;
		return changed ? kChgDriving : 0;
	}

	if (m.fblock == kFblockTemp && m.fct == kFctUnitTemp && !p.empty()) {
		u8 raw = p[0];
		i16 tc = (i16)raw - 100;
		bool changed = !st_.unit_temp.known || st_.unit_temp.raw != raw;
		st_.unit_temp.known = true;
		st_.unit_temp.raw = raw;
		st_.unit_temp.temp_c = tc;
		st_.unit_temp.updates++;
		st_.unit_temp.ms = ms;
		return changed ? kChgUnitTemp : 0;
	}

	return 0;
}

u32 Tracker::feed_bap(const ipc4::BapFn &f, u32 ms)
{
	if (f.lsg == kBapLsgClock && f.fid == kBapFidClockTime && f.payload.size() >= 3) {
		bool changed = !st_.clock.known || st_.clock.hour != f.payload[0] ||
		               st_.clock.minute != f.payload[1] || st_.clock.second != f.payload[2];
		st_.clock.known = true;
		st_.clock.hour = f.payload[0];
		st_.clock.minute = f.payload[1];
		st_.clock.second = f.payload[2];
		st_.clock.ms = ms;
		return changed ? kChgClock : 0;
	}
	if (f.lsg == kBapLsgParkAid && f.fid == kBapFidSteerTraj && f.payload.size() >= 6) {
		u8 side = f.payload[1];
		u16 r1 = le16(f.payload.data() + 2);
		u16 r2 = le16(f.payload.data() + 4);
		bool changed = !st_.steering.traj_known || st_.steering.traj_side != side ||
		               st_.steering.traj_r1 != r1 || st_.steering.traj_r2 != r2;
		st_.steering.traj_known = true;
		st_.steering.traj_side = side;
		st_.steering.traj_r1 = r1;
		st_.steering.traj_r2 = r2;
		st_.steering.traj_updates++;
		st_.steering.traj_ms = ms;
		return changed ? kChgSteering : 0;
	}
	if (f.lsg == kBapLsgBc) {
		const std::vector<u8> &p = f.payload;
		bool changed = false;
		if (f.fid < 64) {
			u64 bit = (u64)1 << f.fid;
			if ((st_.fuel.bc_fids_seen & bit) == 0) {
				st_.fuel.bc_fids_seen |= bit;
				changed = true;
			}
		}
		switch (f.fid) {
		case kBapFidBcCons:
			if (p.size() >= 3) {
				u16 v = le16(p.data());
				u8 u = p[2];
				if (v <= 0x0fffu && u >= 1 && u <= 4) {
					if (!st_.fuel.inst_cons_known || st_.fuel.inst_cons != v ||
					    st_.fuel.inst_cons_unit != u)
						changed = true;
					st_.fuel.inst_cons_known = true;
					st_.fuel.inst_cons = v;
					st_.fuel.inst_cons_unit = u;
				}
			}
			break;

		case kBapFidBcRange:
			if (p.size() >= 3) {
				u16 v = le16(p.data());
				u8 u = p[2];
				if (v <= 0x3fffu && (u == 1 || u == 2)) {
					if (!st_.fuel.range_known || st_.fuel.range != v ||
					    st_.fuel.range_unit != u)
						changed = true;
					st_.fuel.range_known = true;
					st_.fuel.range = v;
					st_.fuel.range_unit = u;
				}
			}
			break;

		case kBapFidBcMileage:
			if (p.size() >= 5) {
				u32 v = le32(p.data());
				u8 u = p[4];
				if (v <= 0x400000u && (u == 1 || u == 2)) {
					if (!st_.fuel.odometer_known || st_.fuel.odometer != v ||
					    st_.fuel.odometer_unit != u)
						changed = true;
					st_.fuel.odometer_known = true;
					st_.fuel.odometer = v;
					st_.fuel.odometer_unit = u;
				}
			}
			break;

		case kBapFidBcStAvg:
			if (p.size() >= 3) {
				u16 v = le16(p.data());
				u8 u = p[2];
				if (v <= 0x0fffu && u >= 1 && u <= 4) {
					if (!st_.fuel.st_avg_known || st_.fuel.st_avg_cons != v ||
					    st_.fuel.st_avg_unit != u)
						changed = true;
					st_.fuel.st_avg_known = true;
					st_.fuel.st_avg_cons = v;
					st_.fuel.st_avg_unit = u;
				}
			}
			break;

		case kBapFidBcLtAvg:
			if (p.size() >= 3) {
				u16 v = le16(p.data());
				u8 u = p[2];
				if (v <= 0x0fffu && u >= 1 && u <= 4) {
					if (!st_.fuel.lt_avg_known || st_.fuel.lt_avg_cons != v ||
					    st_.fuel.lt_avg_unit != u)
						changed = true;
					st_.fuel.lt_avg_known = true;
					st_.fuel.lt_avg_cons = v;
					st_.fuel.lt_avg_unit = u;
				}
			}
			break;

		case kBapFidBcCyAvg:
			if (p.size() >= 3) {
				u16 v = le16(p.data());
				u8 u = p[2];
				if (v <= 0x0fffu && u >= 1 && u <= 4) {
					if (!st_.fuel.cy_avg_known || st_.fuel.cy_avg_cons != v ||
					    st_.fuel.cy_avg_unit != u)
						changed = true;
					st_.fuel.cy_avg_known = true;
					st_.fuel.cy_avg_cons = v;
					st_.fuel.cy_avg_unit = u;
				}
			}
			break;

		case kBapFidBcRefuel:
			if (p.size() >= 2) {
				u16 v = le16(p.data());
				if (v <= 0x3fffu) {
					if (!st_.fuel.refuel_time_known || st_.fuel.refuel_time != v)
						changed = true;
					st_.fuel.refuel_time_known = true;
					st_.fuel.refuel_time = v;
				}
			}
			break;

		case kBapFidBcTankLvl:
			if (!p.empty() && p[0] <= 100) {
				if (!st_.fuel.tank_pct_known || st_.fuel.tank_pct != p[0])
					changed = true;
				st_.fuel.tank_pct_known = true;
				st_.fuel.tank_pct = p[0];
			}
			break;

		case kBapFidBcStatCur:
			if (p.size() >= 3) {
				u8 u = p[0];
				u16 v = le16(p.data() + 1);
				if (u >= 1 && u <= 3 && valid_stat_cons(v)) {
					if (!st_.fuel.stat_cur_known || st_.fuel.stat_cur_unit != u ||
					    st_.fuel.stat_cur_cons != v)
						changed = true;
					st_.fuel.stat_cur_known = true;
					st_.fuel.stat_cur_unit = u;
					st_.fuel.stat_cur_cons = v;
				}
			}
			break;

		case kBapFidBcStatAvg:
			if (p.size() >= 5) {
				u8 trip = p[0];
				u8 cnt = p[1];
				u8 u = p[2];
				u16 v = le16(p.data() + 3);
				if (u >= 1 && u <= 3 && valid_stat_cons(v)) {
					if (!st_.fuel.stat_avg_known || st_.fuel.stat_trip != trip ||
					    st_.fuel.stat_val_cnt != cnt || st_.fuel.stat_avg_unit != u ||
					    st_.fuel.stat_avg_cons != v)
						changed = true;
					st_.fuel.stat_avg_known = true;
					st_.fuel.stat_trip = trip;
					st_.fuel.stat_val_cnt = cnt;
					st_.fuel.stat_avg_unit = u;
					st_.fuel.stat_avg_cons = v;
				}
			}
			break;

		default:
			break;
		}
		st_.fuel.updates++;
		st_.fuel.ms = ms;
		return changed ? kChgFuel : 0;
	}
	return 0;
}

u32 Tracker::feed_ch5(const ipc5::Record &r, u32 ms)
{
	st_.stats.ch5_records++;
	u32 chg = mark_tag(st_.stats, r.tag) ? kChgNewTag : 0;
	const std::vector<u8> &p = r.payload;

	switch (r.tag) {
	case ipc5::kTagGyro:
		if (p.size() >= 6) {
			std::memcpy(st_.imu.gyro_raw, p.data(), 6);
			st_.imu.gyro_known = true;
			st_.imu.gyro_updates++;
			chg |= kChgImu;
		}
		break;

	case ipc5::kTagRiz: {
		bool moved = false;
		u16 next[4] = {};
		for (int i = 0; i < 4; i++) {
			if ((usize)(i * 2 + 2) <= p.size())
				next[i] = le16(p.data() + i * 2);
			if (st_.wheels.riz_known && (r.subtag & (1u << i)) != 0 &&
			    next[i] != st_.wheels.pulses[i])
				moved = true;
		}
		bool state_chg = !st_.wheels.riz_known || st_.wheels.moving != moved ||
		                 st_.wheels.valid_mask != r.subtag;
		st_.wheels.riz_known = true;
		st_.wheels.valid_mask = r.subtag;
		for (int i = 0; i < 4; i++)
			st_.wheels.pulses[i] = next[i];
		st_.wheels.moving = moved;
		st_.wheels.riz_updates++;
		st_.wheels.riz_ms = ms;
		if (state_chg)
			chg |= kChgDriving;
		break;
	}

	case ipc5::kTagRev: {
		bool any = false;
		bool rev = false;
		for (int i = 0; i < 4; i++) {
			u8 v = (usize)i < p.size() ? p[(usize)i] : 0;
			st_.gear.rev_wheels[i] = v;
			if (!any && (r.subtag & (1u << i)) != 0 && (v == 1 || v == 2)) {
				any = true;
				rev = (v == 2);
			}
		}
		st_.gear.rev_mask = r.subtag;
		if (any) {
			bool src_chg = !st_.gear.rev_known || st_.gear.rev_reverse != rev;
			st_.gear.rev_known = true;
			st_.gear.rev_reverse = rev;
			if (update_reverse(st_.gear, ms) || src_chg)
				chg |= kChgGear;
		}
		break;
	}

	case ipc5::kTagStrAngle:
		if (p.size() >= 3) {
			bool changed = !st_.steering.angle_known ||
			               std::memcmp(st_.steering.angle_raw, p.data(), 3) != 0;
			std::memcpy(st_.steering.angle_raw, p.data(), 3);
			st_.steering.angle_known = true;
			st_.steering.angle_updates++;
			st_.steering.angle_ms = ms;
			if (changed)
				chg |= kChgSteering;
		}
		break;

	case ipc5::kTagBrakeLightEsp:
		if (p.size() >= 2) {
			bool changed = !st_.brake.esp_known ||
			               st_.brake.esp_raw[0] != p[0] || st_.brake.esp_raw[1] != p[1];
			st_.brake.esp_raw[0] = p[0];
			st_.brake.esp_raw[1] = p[1];
			st_.brake.esp_known = true;
			st_.brake.esp_updates++;
			st_.brake.esp_ms = ms;
			if (changed)
				chg |= kChgBrake;
		}
		break;

	case ipc5::kTagTractionBrake:
		if (!p.empty()) {
			bool changed = !st_.brake.traction_known || st_.brake.traction_raw != p[0];
			st_.brake.traction_raw = p[0];
			st_.brake.traction_known = true;
			st_.brake.traction_updates++;
			if (changed)
				chg |= kChgBrake;
		}
		break;

	case ipc5::kTagOutsideTemp:
		if (!p.empty()) {
			bool changed = !st_.env.outside8_known || st_.env.outside8_raw != p[0];
			st_.env.outside8_raw = p[0];
			st_.env.outside8_known = true;
			if (changed)
				chg |= kChgEnvironment;
		}
		break;

	case ipc5::kTagRainSens:
		if (!p.empty()) {
			bool changed = !st_.env.rain_known || st_.env.rain_raw != p[0];
			st_.env.rain_raw = p[0];
			st_.env.rain_known = true;
			if (changed)
				chg |= kChgEnvironment;
		}
		break;

	case ipc5::kTagWiper:
		if (!p.empty()) {
			bool changed = !st_.env.wiper_known || st_.env.wiper_raw != p[0];
			st_.env.wiper_raw = p[0];
			st_.env.wiper_known = true;
			if (changed)
				chg |= kChgEnvironment;
		}
		break;

	case ipc5::kTagRevGear:
		if (!p.empty()) {
			bool changed = !st_.gear.rev_gear_known || st_.gear.rev_gear_raw != p[0];
			st_.gear.rev_gear_raw = p[0];
			st_.gear.rev_gear_known = true;
			st_.gear.ms = ms;
			if (changed)
				chg |= kChgGear;
		}
		break;

	case ipc5::kTagSpeedoPulse:
		if (p.size() >= 2) {
			u16 v = le16(p.data());
			bool changed = !st_.wheels.speedo_known || st_.wheels.speedo_pulses != v;
			st_.wheels.speedo_pulses = v;
			st_.wheels.speedo_known = true;
			st_.wheels.speedo_updates++;
			if (changed)
				chg |= kChgDriving;
		}
		break;

	case ipc5::kTagGearPosition:
		if (p.size() >= 10) {
			bool changed = !st_.gear.gear_pos_known || st_.gear.gear_pos_raw != p[9];
			st_.gear.gear_pos_raw = p[9];
			st_.gear.gear_pos_known = true;
			st_.gear.ms = ms;
			if (changed)
				chg |= kChgGear;
		}
		break;

	case ipc5::kTagTemperature:
		if (p.size() >= 4) {
			bool changed = false;
			if ((r.subtag & 0x01) != 0) {
				i16 ch0 = (i16)le16(p.data());
				if (!st_.env.ch0_known || st_.env.ch0_d10 != ch0)
					changed = true;
				st_.env.ch0_known = true;
				st_.env.ch0_d10 = ch0;
			}
			if ((r.subtag & 0x02) != 0) {
				i16 ch1 = (i16)le16(p.data() + 2);
				if (!st_.env.ch1_known || st_.env.ch1_d10 != ch1)
					changed = true;
				st_.env.ch1_known = true;
				st_.env.ch1_d10 = ch1;
			}
			st_.env.temp_subtag = r.subtag;
			st_.env.temp_updates++;
			st_.env.temp_ms = ms;
			if (changed)
				chg |= kChgEnvironment;
		}
		break;

	case ipc5::kTagAccel3d:
		if (p.size() >= 14) {
			std::memcpy(st_.imu.accel_raw, p.data(), 14);
			st_.imu.accel_known = true;
			st_.imu.accel_updates++;
			chg |= kChgImu;
		}
		break;

	default:
		break;
	}

	return chg;
}

} // namespace vehicle

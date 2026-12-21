// signals.h - decoded vehicle state from /dev/ipc/ch4 (MOST / BAP) and
// /dev/ipc/ch5 (ndr vehicle signals), docs/vehicle-data.md §3 and §5.
// Pure: no car APIs, tested on the host (tests/test_vehicle.cpp).
#ifndef VEHICLE_SIGNALS_H
#define VEHICLE_SIGNALS_H

#include "ipc4.h"
#include "ipc5.h"
#include "types.h"

#include <optional>

namespace vehicle {

// Change bitmask returned by Tracker::feed_* and delivered to subscribers.
constexpr u32 kChgNight       = 1u << 0;
constexpr u32 kChgDriving     = 1u << 1;
constexpr u32 kChgGear        = 1u << 2;
constexpr u32 kChgUnitTemp    = 1u << 3;
constexpr u32 kChgEnvironment = 1u << 4;
constexpr u32 kChgBrake       = 1u << 5;
constexpr u32 kChgSteering    = 1u << 6;
constexpr u32 kChgEngine      = 1u << 7;
constexpr u32 kChgClock       = 1u << 8;
constexpr u32 kChgImu         = 1u << 9;
constexpr u32 kChgNewTag      = 1u << 10;
constexpr u32 kChgFuel        = 1u << 11;

// MOST function blocks / functions on ch4 (docs/vehicle-data.md §5.1-5.3).
constexpr u8  kFblockCar     = 0xDA;
constexpr u8  kFblockCluster = 0xDD;
constexpr u8  kFblockTemp    = 0xFB;
constexpr u16 kMostOpStatus  = 0x0C;

constexpr u16 kFctClampEnergy   = 0x0C0A;
constexpr u16 kFctInteriorLight = 0x0C0D;
constexpr u16 kFctSoundInfo     = 0x0C0E;
constexpr u16 kFctDrivingState  = 0x0C10;
constexpr u16 kFctTankInfo      = 0x0C11;
constexpr u16 kFctDistCounter   = 0x0405;
constexpr u16 kFctUnitTemp      = 0x0D06;

constexpr u8  kBapLsgParkAid    = 0x0A;
constexpr u8  kBapFidSteerTraj  = 0x1F;
constexpr u8  kBapLsgBc         = 0x0F;
constexpr u8  kBapFidBcCons     = 0x15;
constexpr u8  kBapFidBcRange    = 0x16;
constexpr u8  kBapFidBcMileage  = 0x17;
constexpr u8  kBapFidBcStAvg    = 0x18;
constexpr u8  kBapFidBcLtAvg    = 0x1C;
constexpr u8  kBapFidBcCyAvg    = 0x20;
constexpr u8  kBapFidBcRefuel   = 0x24;
constexpr u8  kBapFidBcTankLvl  = 0x27;
constexpr u8  kBapFidBcStatCur  = 0x2A;
constexpr u8  kBapFidBcStatAvg  = 0x2B;
constexpr u16 kBcStatOverflow   = 0xfffdu; // >max / infinite consumption (e.g. idling)
constexpr u8  kBapLsgClock      = 0x11;
constexpr u8  kBapFidClockTime  = 0x11;

// Android Auto DrivingStatus bitmask (DrivingStatus.proto).
constexpr u32 kDriveUnrestricted    = 0;
constexpr u32 kDriveFullyRestricted = 0x1Fu;

enum class Gear : u8 {
	Unknown,
	Forward,
	Reverse,
};

enum class ConsUnit : u8 {
	Unknown,
	LPer100Km,
	KmPerL,
	Mpg,
	LPerH,
};

enum class DistUnit : u8 {
	Unknown,
	Km,
	Mi,
};

inline const char *unit_name(ConsUnit u)
{
	switch (u) {
	case ConsUnit::LPer100Km: return "l/100km";
	case ConsUnit::KmPerL:    return "km/l";
	case ConsUnit::Mpg:       return "mpg";
	case ConsUnit::LPerH:     return "l/h";
	default:                  return "?";
	}
}

inline const char *unit_name(DistUnit u)
{
	switch (u) {
	case DistUnit::Km: return "km";
	case DistUnit::Mi: return "mi";
	default:           return "?";
	}
}

struct Consumption {
	f32 value = 0.0f;          // scaled (0.01 for 0F.2A/2B, 0.1 for 0F.15/18/1C/20)
	ConsUnit unit = ConsUnit::Unknown;
	bool overflow = false;     // true on kBcStatOverflow (0xfffd, >max / idling)
};

struct Distance {
	u32 value = 0;
	DistUnit unit = DistUnit::Unknown;
};

struct Night {
	bool known = false;
	bool active = false;       // byte0 != 0 (HMI externLightActive, §5.2)
	u8 illum_pct = 0;          // byte0: illumination level (%)
	u8 illum2_pct = 0;         // byte1: second percentage (0 if 1-byte payload)
	u32 updates = 0;
	u32 ms = 0;
};

struct Driving {
	bool known = false;
	u16 speed_ckmh = 0;        // DA01.0C10 bytes 0-1 (u16 BE): 0.01 km/h at threshold crossing
	u8 direction = 0;          // byte 2: 1 = forwards, 2 = reverse
	u8 motion = 0;             // byte 3: 1 = moving, 2 = standstill
	bool above_15kmh = false;  // byte 4 == 2
	bool above_3kmh = false;   // byte 5 == 2
	u8 raw[11] = {};
	u8 raw_len = 0;
	u32 updates = 0;
	u32 ms = 0;
};

struct Wheels {
	bool riz_known = false;
	u8 valid_mask = 0;         // ch5 RIZ subtag: bit n = wheel n valid
	u16 pulses[4] = {};        // 4 x u16 LE pulse counters
	bool moving = false;       // true when any valid wheel counter advanced
	u32 riz_updates = 0;
	u32 riz_ms = 0;

	bool speedo_known = false;
	u16 speedo_pulses = 0;     // ch5 SpeedoPulse (0x0D)
	u32 speedo_updates = 0;

	bool dist_known = false;
	u8 dist_b0 = 0;            // ch4 DD01.0405 byte 0
	u8 dist_counter = 0;       // ch4 DD01.0405 byte 1 (wraps at 255)
	u32 dist_updates = 0;
	u32 dist_ms = 0;
};

struct GearState {
	bool known = false;
	bool reverse = false;      // combined: 0C0E > 0C10 > ch5 REV

	// Per-source readings for validation.
	// Note: 0C10 byte 2 and ch5 REV share the same IOC source bit (MOST 0x0E05
	// byte 1 bit 5, wheel rotation direction); 0C0E byte 3 is MOST 0x0E06 byte 6
	// (AudioParkingSystemActive / reverse gear state).
	bool c10_known = false, c10_reverse = false;      // ch4 DA01.0C10 byte 2 == 2
	bool c0e_known = false, c0e_reverse = false;      // ch4 DA01.0C0E byte 3 == 2
	bool rev_known = false, rev_reverse = false;      // ch5 REV (0x03) valid wheel == 2
	u8 rev_mask = 0;
	u8 rev_wheels[4] = {};
	bool rev_gear_known = false;
	u8 rev_gear_raw = 0;                              // ch5 RevGear (0x0C) byte 0
	bool gear_pos_known = false;
	u8 gear_pos_raw = 0;                              // ch5 GearPosition (0x0E) byte 9
	u32 ms = 0;
};

struct UnitTemp {
	bool known = false;
	u8 raw = 0;                // ch4 FB01.0D06 byte 0
	i16 temp_c = 0;            // (i16)raw - 100 [confirmed: tracks ch5 TEMPERATURE ch1]
	u32 updates = 0;
	u32 ms = 0;
};

struct Environment {
	bool ch1_known = false;
	i16 ch1_d10 = 0;           // ch5 TEMPERATURE (0x0F) ch1, 0.1 degC (on-board temp, shared with FB01.0D06)
	bool ch0_known = false;
	i16 ch0_d10 = 0;           // ch5 TEMPERATURE (0x0F) ch0, 0.1 degC (on-board ADC ch3 NTC thermistor)
	u8 temp_subtag = 0;
	u32 temp_updates = 0;
	u32 temp_ms = 0;

	bool outside8_known = false;
	u8 outside8_raw = 0;       // ch5 OutsideTemp (0x08) byte 0
	bool rain_known = false;
	u8 rain_raw = 0;           // ch5 RainSens (0x09) byte 0
	bool wiper_known = false;
	u8 wiper_raw = 0;          // ch5 Wiper (0x0A) byte 0
};

struct Brake {
	bool esp_known = false;
	u8 esp_raw[2] = {};        // ch5 BrakeLightESP (0x06)
	u32 esp_updates = 0;
	u32 esp_ms = 0;

	bool traction_known = false;
	u8 traction_raw = 0;       // ch5 TractionBrake (0x07)
	u32 traction_updates = 0;
};

struct Steering {
	bool angle_known = false;
	u8 angle_raw[3] = {};      // ch5 STR_ANGLE (0x04)
	u32 angle_updates = 0;
	u32 angle_ms = 0;

	bool traj_known = false;
	u8 traj_side = 0;          // ch4 BAP 0A.1F byte 1 (0x10 / 0x20)
	u16 traj_r1 = 0;           // bytes 2-3 (u16 LE)
	u16 traj_r2 = 0;           // bytes 4-5 (u16 LE)
	u32 traj_updates = 0;
	u32 traj_ms = 0;
};

struct Engine {
	bool c0e_known = false;
	bool running = false;      // ch4 DA01.0C0E byte 1 == 1 (IOC collapses MOST 0x0E06 RPM to rpm != 0)
	u8 blower = 0;             // ch4 DA01.0C0E byte 0 (MOST 0x0E06 byte 4: cabin blower/noise level)
	u32 c0e_ms = 0;

	bool clamp_known = false;
	u8 clamp_b1 = 0;           // ch4 DA01.0C0A byte 1 (02 running -> 01 off)
	u8 clamp_b2 = 0;           // byte 2
	u8 clamp_b6 = 0;           // byte 6
	u32 clamp_ms = 0;
};

struct Clock {
	bool known = false;
	u8 hour = 0, minute = 0, second = 0;   // ch4 BAP 11.11
	u32 ms = 0;
};

// Fuel, range, consumption, and odometer from DA01.0C11 (TankInfo) and
// BAP LSG 0x0F (Board Computer, DF 4.3, MMI3GApplication 0x0837c652).
struct Fuel {
	// DA01.0C11 TankInfo (SPHCarService::ATST_TankInfo @ 0x083c33ec)
	bool tank_info_known = false;
	bool low_fuel_warn = false;            // byte 0 == 2 (KBI_Tankwarnung)
	bool tank_fault = false;               // byte 1 == 2 (KBI_FStatus_Tank)
	u8 tank_warn_raw = 0;
	u8 tank_status_raw = 0;

	// BAP 0F.27 BCTanklevel (0..100 %)
	bool tank_pct_known = false;
	u8 tank_pct = 0;

	// BAP 0F.16 BCCurrentRange (u16 LE <= 0x3fff; unit: 1=km, 2=mi)
	bool range_known = false;
	u16 range = 0;
	u8 range_unit = 0;

	// BAP 0F.17 BCCurrentDistance / odometer (u32 LE <= 0x400000; unit: 1=km, 2=mi)
	bool odometer_known = false;
	u32 odometer = 0;
	u8 odometer_unit = 0;

	// BAP 0F.15 / 0F.18 / 0F.1C / 0F.20 consumption (0.1 units, u16 LE <= 0x0fff;
	// unit: 1=l/100km, 2=km/l, 3=mpg, 4=l/h)
	bool inst_cons_known = false;
	u16 inst_cons = 0;
	u8 inst_cons_unit = 0;

	bool st_avg_known = false;
	u16 st_avg_cons = 0;
	u8 st_avg_unit = 0;

	bool lt_avg_known = false;
	u16 lt_avg_cons = 0;
	u8 lt_avg_unit = 0;

	bool cy_avg_known = false;
	u16 cy_avg_cons = 0;
	u8 cy_avg_unit = 0;

	// BAP 0F.24 BCCYTimeToRefuel (u16 LE <= 0x3fff)
	bool refuel_time_known = false;
	u16 refuel_time = 0;

	// BAP 0F.2A BCStatisticCurrentAverageConsumption (0.01 units, u16 LE <= 0xfff0
	// or kBcStatOverflow 0xfffd; unit: 1=l/100km, 2=km/l, 3=mpg)
	bool stat_cur_known = false;
	u8 stat_cur_unit = 0;
	u16 stat_cur_cons = 0;

	// BAP 0F.2B BCStatisticAverageConsumption (trip, val_cnt, unit 1..3, 0.01 units)
	bool stat_avg_known = false;
	u8 stat_trip = 0;
	u8 stat_val_cnt = 0;
	u8 stat_avg_unit = 0;
	u16 stat_avg_cons = 0;

	u64 bc_fids_seen = 0;                  // bitmask of BAP 0F.* FIDs observed (< 64)
	u32 updates = 0;
	u32 ms = 0;
};

struct Imu {
	bool gyro_known = false;
	u8 gyro_raw[6] = {};       // ch5 GYRO (0x01)
	u32 gyro_updates = 0;

	bool accel_known = false;
	u8 accel_raw[14] = {};     // ch5 3DAcceleration (0x10)
	u32 accel_updates = 0;
};

struct Stats {
	u32 ch4_telegrams = 0;
	u32 ch5_records = 0;
	u32 ch5_skipped = 0;
	u32 ch5_tags_low = 0;      // bit tag for tags 0x00..0x1F
	bool ch5_tag_timedate = false;
	bool ch5_tag_protocol = false;
};

struct State {
	Night       night;
	Driving     driving;
	Wheels      wheels;
	GearState   gear;
	UnitTemp    unit_temp;
	Environment env;
	Brake       brake;
	Steering    steering;
	Engine      engine;
	Clock       clock;
	Fuel        fuel;
	Imu         imu;
	Stats       stats;

	// ---- Android Auto & high-level helpers ----

	bool is_moving() const
	{
		if (driving.known)
			return driving.motion == 1;
		return wheels.riz_known && wheels.moving;
	}

	bool is_standstill() const
	{
		if (driving.known)
			return driving.motion == 2;
		return wheels.riz_known && !wheels.moving;
	}

	// Android Auto DrivingStatus (unrestricted when parked/unknown).
	u32 aa_driving_status() const
	{
		return is_moving() ? kDriveFullyRestricted : kDriveUnrestricted;
	}

	// Android Auto speed in mm/s (from DA01.0C10's 0.01 km/h snapshot).
	i32 speed_mm_s() const
	{
		return (i32)((i64)driving.speed_ckmh * 25 / 9);
	}

	Gear gear_enum() const
	{
		if (!gear.known)
			return Gear::Unknown;
		return gear.reverse ? Gear::Reverse : Gear::Forward;
	}

	// ---- Ergonomic last-known-data getters (std::nullopt until received) ----

	std::optional<bool> night_mode() const
	{
		if (!night.known)
			return std::nullopt;
		return night.active;
	}

	std::optional<u8> illumination_pct() const
	{
		if (!night.known)
			return std::nullopt;
		return night.illum_pct;
	}

	std::optional<bool> moving() const
	{
		if (driving.known)
			return driving.motion == 1;
		if (wheels.riz_known)
			return wheels.moving;
		return std::nullopt;
	}

	// Last known DA01.0C10 threshold-crossing speed in km/h.
	std::optional<f32> speed_kmh() const
	{
		if (!driving.known)
			return std::nullopt;
		return (f32)driving.speed_ckmh / 100.0f;
	}

	std::optional<bool> in_reverse() const
	{
		if (!gear.known)
			return std::nullopt;
		return gear.reverse;
	}

	std::optional<bool> engine_running() const
	{
		if (!engine.c0e_known)
			return std::nullopt;
		return engine.running;
	}

	std::optional<u8> blower_level() const
	{
		if (!engine.c0e_known)
			return std::nullopt;
		return engine.blower;
	}

	// Internal MMI unit temp in deg C (prefers 0.1 C ch5 ch1, falls back to 1 C FB01.0D06).
	std::optional<f32> unit_temp_c() const
	{
		if (env.ch1_known)
			return (f32)env.ch1_d10 / 10.0f;
		if (unit_temp.known)
			return (f32)unit_temp.temp_c;
		return std::nullopt;
	}

	// On-board ADC NTC temperature (ch5 TEMPERATURE ch0) in deg C.
	std::optional<f32> board_temp_c() const
	{
		if (!env.ch0_known)
			return std::nullopt;
		return (f32)env.ch0_d10 / 10.0f;
	}

	std::optional<Clock> car_clock() const
	{
		if (!clock.known)
			return std::nullopt;
		return clock;
	}

	// Live statistic average consumption (prefers 0F.2A, falls back to 0F.2B).
	std::optional<Consumption> avg_consumption() const
	{
		if (fuel.stat_cur_known)
			return make_stat_cons(fuel.stat_cur_cons, fuel.stat_cur_unit);
		if (fuel.stat_avg_known)
			return make_stat_cons(fuel.stat_avg_cons, fuel.stat_avg_unit);
		return std::nullopt;
	}

	// Periodic 300 s statistic average consumption (BAP 0F.2B).
	std::optional<Consumption> period_avg_consumption() const
	{
		if (!fuel.stat_avg_known)
			return std::nullopt;
		return make_stat_cons(fuel.stat_avg_cons, fuel.stat_avg_unit);
	}

	// Instantaneous consumption (BAP 0F.15).
	std::optional<Consumption> inst_consumption() const
	{
		if (!fuel.inst_cons_known)
			return std::nullopt;
		return make_bc_cons(fuel.inst_cons, fuel.inst_cons_unit);
	}

	std::optional<u8> tank_level_pct() const
	{
		if (!fuel.tank_pct_known)
			return std::nullopt;
		return fuel.tank_pct;
	}

	std::optional<bool> low_fuel() const
	{
		if (!fuel.tank_info_known)
			return std::nullopt;
		return fuel.low_fuel_warn;
	}

	std::optional<Distance> range() const
	{
		if (!fuel.range_known)
			return std::nullopt;
		return Distance{fuel.range, to_dist_unit(fuel.range_unit)};
	}

	std::optional<Distance> odometer() const
	{
		if (!fuel.odometer_known)
			return std::nullopt;
		return Distance{fuel.odometer, to_dist_unit(fuel.odometer_unit)};
	}

private:
	static DistUnit to_dist_unit(u8 u)
	{
		if (u == 1)
			return DistUnit::Km;
		if (u == 2)
			return DistUnit::Mi;
		return DistUnit::Unknown;
	}

	static ConsUnit to_cons_unit(u8 u)
	{
		switch (u) {
		case 1: return ConsUnit::LPer100Km;
		case 2: return ConsUnit::KmPerL;
		case 3: return ConsUnit::Mpg;
		case 4: return ConsUnit::LPerH;
		default: return ConsUnit::Unknown;
		}
	}

	static Consumption make_stat_cons(u16 raw, u8 unit)
	{
		if (raw == kBcStatOverflow)
			return Consumption{0.0f, to_cons_unit(unit), true};
		return Consumption{(f32)raw / 100.0f, to_cons_unit(unit), false};
	}

	static Consumption make_bc_cons(u16 raw, u8 unit)
	{
		return Consumption{(f32)raw / 10.0f, to_cons_unit(unit), false};
	}
};

class Tracker {
public:
	// Feed one ch4 telegram; returns bitmask of kChg* flags.
	u32 feed_ch4(const ipc4::Telegram &t, u32 ms);
	// Feed one ch5 record; returns bitmask of kChg* flags.
	u32 feed_ch5(const ipc5::Record &r, u32 ms);
	void set_ch5_skipped(u32 skipped) { st_.stats.ch5_skipped = skipped; }

	const State &state() const { return st_; }

private:
	u32 feed_most(const ipc4::Most &m, u32 ms);
	u32 feed_bap(const ipc4::BapFn &f, u32 ms);

	State st_;
};

} // namespace vehicle

#endif

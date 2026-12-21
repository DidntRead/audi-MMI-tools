// vehicle_test - live validation display for src/common/vehicle (and cargps).
// Read only: subscribes to camera's ch4 reader, ipc ch5, ndr AllGps, and ch8
// (main knob click = MARK in the log). Hides the screen while the rear camera
// is active and restores it once camera::clear() is true.
//
// usage: vehicle_test <sd_path> [seconds, default 3600]
#include "types.h"

#include "camera.h"
#include "cargps.h"
#include "quit.h"
#include "sun.h"
#include "ui.h"
#include "vehicle.h"

extern "C" {
#include "ch8.h"
#include "ipc.h"
#include "log.h"
}

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include <unistd.h>

namespace {

constexpr unsigned kDefaultRunS = 3600;
constexpr unsigned kLoopMs = 250;
constexpr unsigned kDrawEveryMs = 500;
constexpr unsigned kSummaryEveryMs = 10000;

std::atomic<unsigned> g_marks{0};
std::atomic<u32> g_pending_chg{0};
bool g_knob_down = false;               // ch8 reader thread only

void on_key(int, u32, const u8 *buf, int n, void *)
{
	bool down = ch8_held(buf, n, CH8_MAIN_KNOB_PRESS) != 0;
	if (down && !g_knob_down)
		g_marks++;
	g_knob_down = down;
}

void on_vehicle_change(u32 chg, const vehicle::State &)
{
	g_pending_chg.fetch_or(chg);
}

std::string fmt_temp_d10(i16 d10)
{
	char b[24];
	int whole = d10 / 10;
	int frac = d10 < 0 ? -(d10 % 10) : (d10 % 10);
	if (d10 < 0 && whole == 0)
		std::snprintf(b, sizeof(b), "-0.%d C", frac);
	else
		std::snprintf(b, sizeof(b), "%d.%d C", whole, frac);
	return b;
}

std::string fmt_tags(const vehicle::Stats &st)
{
	std::string s;
	for (u8 tag = 1; tag < 32; tag++) {
		if ((st.ch5_tags_low & (1u << tag)) != 0) {
			if (!s.empty())
				s += ' ';
			s += vehicle::ch5::tag_name(tag);
		}
	}
	if (st.ch5_tag_timedate) {
		if (!s.empty())
			s += ' ';
		s += "TIMEDATE";
	}
	if (st.ch5_tag_protocol) {
		if (!s.empty())
			s += ' ';
		s += "PROTOCOL";
	}
	return s.empty() ? "none" : s;
}

std::string fmt_summary(const vehicle::State &v, const cargps::Latest &g, bool has_gps)
{
	char b[320];
	std::string ut = v.unit_temp.known
		? (std::to_string(v.unit_temp.temp_c) + "C(0x" + ipc4::hex(&v.unit_temp.raw, 1) + ")")
		: "-";
	std::string night = v.night.known
		? (std::string(v.night.active ? "ON" : "off") + "(" + std::to_string(v.night.illum_pct) + "%)")
		: "-";
	std::string ch1_t = v.env.ch1_known ? fmt_temp_d10(v.env.ch1_d10) : "-";
	std::string gps_spd = (has_gps && g.fix.valid())
		? (std::to_string(g.fix.speed_ckmh / 100) + "." +
		   (g.fix.speed_ckmh % 100 < 10 ? "0" : "") + std::to_string(g.fix.speed_ckmh % 100))
		: "-";
	std::snprintf(b, sizeof(b),
	              "utemp=%s night=%s mov=%s rev=%s 0C10=%u.%02u ch1=%s gps=%s ch4=%u ch5=%u tags=0x%08x",
	              ut.c_str(), night.c_str(),
	              v.driving.known ? (v.is_moving() ? "yes" : "no") : (v.wheels.riz_known ? (v.wheels.moving ? "w:yes" : "w:no") : "-"),
	              v.gear.known ? (v.gear.reverse ? "REV" : "fwd") : "-",
	              (unsigned)(v.driving.speed_ckmh / 100), (unsigned)(v.driving.speed_ckmh % 100),
	              ch1_t.c_str(), gps_spd.c_str(),
	              v.stats.ch4_telegrams, v.stats.ch5_records, v.stats.ch5_tags_low);
	return b;
}

std::vector<std::string> build_lines(const vehicle::State &v, const cargps::Latest &g,
                                     bool has_gps, const camera::Ch4Stats &c4)
{
	std::vector<std::string> lines;
	char b[160];

	// 1. Unit temp (FB01.0D06)
	if (v.unit_temp.known) {
		std::snprintf(b, sizeof(b), "Unit temp (FB01.0D06): %d C  (raw 0x%02x, %u upd)",
		              (int)v.unit_temp.temp_c, (unsigned)v.unit_temp.raw, v.unit_temp.updates);
	} else {
		std::snprintf(b, sizeof(b), "Unit temp (FB01.0D06): waiting...");
	}
	lines.emplace_back(b);

	// 2. Night / Lights + GPS sun
	std::string sun_s = "-";
	if (has_gps && g.fix.time_valid()) {
		bool sn = cargps::is_night(g.fix.utc_s(), (f64)g.fix.lat_e6 / 1e6, (f64)g.fix.lon_e6 / 1e6);
		sun_s = sn ? "night" : "day";
	}
	if (v.night.known) {
		std::snprintf(b, sizeof(b), "Night (DA01.0C0D):    %s  (illum %u%% / %u%%, %u upd) | sun=%s",
		              v.night.active ? "NIGHT" : "DAY", (unsigned)v.night.illum_pct,
		              (unsigned)v.night.illum2_pct, v.night.updates, sun_s.c_str());
	} else {
		std::snprintf(b, sizeof(b), "Night (DA01.0C0D):    waiting (on change) | sun=%s", sun_s.c_str());
	}
	lines.emplace_back(b);

	// 3. AA DrivingStatus
	std::snprintf(b, sizeof(b), "AA DrivingStatus:     %s (0x%02x) | moving=%s standstill=%s",
	              v.aa_driving_status() == vehicle::kDriveUnrestricted ? "UNRESTRICTED" : "RESTRICTED",
	              (unsigned)v.aa_driving_status(),
	              v.is_moving() ? "yes" : "no", v.is_standstill() ? "yes" : "no");
	lines.emplace_back(b);

	// 4. Driving state (DA01.0C10)
	if (v.driving.known) {
		std::snprintf(b, sizeof(b), "Drive (DA01.0C10):    %u.%02u km/h | dir=%u mot=%u | >3=%s >15=%s",
		              (unsigned)(v.driving.speed_ckmh / 100), (unsigned)(v.driving.speed_ckmh % 100),
		              (unsigned)v.driving.direction, (unsigned)v.driving.motion,
		              v.driving.above_3kmh ? "yes" : "no", v.driving.above_15kmh ? "yes" : "no");
	} else {
		std::snprintf(b, sizeof(b), "Drive (DA01.0C10):    waiting...");
	}
	lines.emplace_back(b);

	// 5. Wheel pulses (ch5 RIZ)
	if (v.wheels.riz_known) {
		std::string w;
		for (int i = 0; i < 4; i++) {
			char wb[16];
			if ((v.wheels.valid_mask & (1u << i)) != 0)
				std::snprintf(wb, sizeof(wb), "w%d=%u ", i, (unsigned)v.wheels.pulses[i]);
			else
				std::snprintf(wb, sizeof(wb), "w%d=- ", i);
			w += wb;
		}
		std::snprintf(b, sizeof(b), "Wheels (ch5 RIZ):     m=0x%02x %s| mov=%s",
		              (unsigned)v.wheels.valid_mask, w.c_str(), v.wheels.moving ? "yes" : "no");
	} else {
		std::snprintf(b, sizeof(b), "Wheels (ch5 RIZ):     waiting...");
	}
	lines.emplace_back(b);

	// 6. SpeedoPulse & DD01.0405 distance counter
	std::string sp = v.wheels.speedo_known ? std::to_string(v.wheels.speedo_pulses) : "-";
	std::string dc = v.wheels.dist_known
		? ("b0=0x" + ipc4::hex(&v.wheels.dist_b0, 1) + " cnt=" + std::to_string(v.wheels.dist_counter))
		: "-";
	std::snprintf(b, sizeof(b), "Speedo / Dist:        ch5 0x0D=%s | DD01.0405 %s", sp.c_str(), dc.c_str());
	lines.emplace_back(b);

	// 7. Gear / Reverse
	const char *g_all = !v.gear.known ? "-" : (v.gear.reverse ? "REVERSE" : "FWD");
	const char *g_c10 = !v.gear.c10_known ? "-" : (v.gear.c10_reverse ? "rev" : "fwd");
	const char *g_c0e = !v.gear.c0e_known ? "-" : (v.gear.c0e_reverse ? "rev" : "fwd");
	const char *g_rev = !v.gear.rev_known ? "-" : (v.gear.rev_reverse ? "rev" : "fwd");
	std::snprintf(b, sizeof(b), "Gear / Reverse:       %s | 0C10=%s 0C0E=%s ch5REV=%s",
	              g_all, g_c10, g_c0e, g_rev);
	lines.emplace_back(b);

	// 8. Gear raw (ch5 RevGear & GearPosition)
	std::string rg = v.gear.rev_gear_known ? ("0x" + ipc4::hex(&v.gear.rev_gear_raw, 1)) : "-";
	std::string gp = v.gear.gear_pos_known ? ("0x" + ipc4::hex(&v.gear.gear_pos_raw, 1)) : "-";
	std::snprintf(b, sizeof(b), "Gear raw (ch5):       RevGear(0x0C)=%s | GearPos(0x0E b9)=%s",
	              rg.c_str(), gp.c_str());
	lines.emplace_back(b);

	// 9. Unit temps (ch5 0x0F) & OutsideTemp (0x08)
	std::string t_ch1 = v.env.ch1_known ? fmt_temp_d10(v.env.ch1_d10) : "-";
	std::string t_ch0 = v.env.ch0_known ? fmt_temp_d10(v.env.ch0_d10) : "-";
	std::string t_o8 = v.env.outside8_known ? ("0x" + ipc4::hex(&v.env.outside8_raw, 1)) : "-";
	std::snprintf(b, sizeof(b), "Temps (ch5 0x0F):     ch1=%s | ch0=%s (sub=0x%02x) | 0x08=%s",
	              t_ch1.c_str(), t_ch0.c_str(), (unsigned)v.env.temp_subtag, t_o8.c_str());
	lines.emplace_back(b);

	// 10. Rain / Wiper
	std::string rn = v.env.rain_known ? ("0x" + ipc4::hex(&v.env.rain_raw, 1)) : "-";
	std::string wp = v.env.wiper_known ? ("0x" + ipc4::hex(&v.env.wiper_raw, 1)) : "-";
	std::snprintf(b, sizeof(b), "Rain / Wiper (ch5):   Rain(0x09)=%s | Wiper(0x0A)=%s",
	              rn.c_str(), wp.c_str());
	lines.emplace_back(b);

	// 11. Brake
	std::string brk = v.brake.esp_known ? ipc4::hex(v.brake.esp_raw, 2) : "-";
	std::string trc = v.brake.traction_known ? ("0x" + ipc4::hex(&v.brake.traction_raw, 1)) : "-";
	std::snprintf(b, sizeof(b), "Brake (ch5):          ESP(0x06)=%s | Traction(0x07)=%s",
	              brk.c_str(), trc.c_str());
	lines.emplace_back(b);

	// 12. Steering
	std::string sa = v.steering.angle_known ? ipc4::hex(v.steering.angle_raw, 3) : "-";
	char st_traj[48] = "-";
	if (v.steering.traj_known)
		std::snprintf(st_traj, sizeof(st_traj), "side=0x%02x r1=%u r2=%u",
		              (unsigned)v.steering.traj_side, (unsigned)v.steering.traj_r1,
		              (unsigned)v.steering.traj_r2);
	std::snprintf(b, sizeof(b), "Steering:             STR(0x04)=%s | BAP 0A.1F %s", sa.c_str(), st_traj);
	lines.emplace_back(b);

	// 13. Engine / Clamp
	char eng[48] = "-";
	if (v.engine.c0e_known)
		std::snprintf(eng, sizeof(eng), "run=%s blower=%u",
		              v.engine.running ? "yes" : "no", (unsigned)v.engine.blower);
	char clm[48] = "-";
	if (v.engine.clamp_known)
		std::snprintf(clm, sizeof(clm), "%02x %02x b6=%02x",
		              (unsigned)v.engine.clamp_b1, (unsigned)v.engine.clamp_b2,
		              (unsigned)v.engine.clamp_b6);
	std::snprintf(b, sizeof(b), "Engine / Clamp:       0C0E %s | 0C0A %s", eng, clm);
	lines.emplace_back(b);

	// 14. Car clock
	if (v.clock.known)
		std::snprintf(b, sizeof(b), "Car clock (BAP 11.11): %02u:%02u:%02u",
		              (unsigned)v.clock.hour, (unsigned)v.clock.minute, (unsigned)v.clock.second);
	else
		std::snprintf(b, sizeof(b), "Car clock (BAP 11.11): -");
	lines.emplace_back(b);

	// 15. GPS (cargps)
	if (has_gps && g.fix.valid()) {
		std::snprintf(b, sizeof(b), "GPS (ndr AllGps):     %uD %u sats | %u.%02u km/h | hdg %u.%u | HDOP %u.%u",
		              (unsigned)g.fix.fix, (unsigned)g.fix.sats_used,
		              (unsigned)(g.fix.speed_ckmh / 100), (unsigned)(g.fix.speed_ckmh % 100),
		              (unsigned)(g.fix.heading_d10 / 10), (unsigned)(g.fix.heading_d10 % 10),
		              (unsigned)(g.fix.hdop_d10 / 10), (unsigned)(g.fix.hdop_d10 % 10));
	} else if (has_gps) {
		std::snprintf(b, sizeof(b), "GPS (ndr AllGps):     no fix (fix=%u, sats=%u)",
		              (unsigned)g.fix.fix, (unsigned)g.fix.sats_used);
	} else {
		std::snprintf(b, sizeof(b), "GPS (ndr AllGps):     waiting...");
	}
	lines.emplace_back(b);

	// 16. IMU
	std::snprintf(b, sizeof(b), "IMU (ch5):            gyro=%u upd | accel=%u upd",
	              v.imu.gyro_updates, v.imu.accel_updates);
	lines.emplace_back(b);

	// 17. Links
	std::snprintf(b, sizeof(b), "Links: ch4=%s (%u tg, %u gaps) | ch5=%s (%u rec, %u skip)",
	              c4.state, v.stats.ch4_telegrams, c4.gaps,
	              vehicle::ch5_state(), v.stats.ch5_records, v.stats.ch5_skipped);
	lines.emplace_back(b);

	// 18. ch5 tags seen
	std::string tags = fmt_tags(v.stats);
	if (tags.size() > 74)
		tags.resize(74);
	std::snprintf(b, sizeof(b), "ch5 tags: %s", tags.c_str());
	lines.emplace_back(b);

	lines.emplace_back("");
	lines.emplace_back("Read-only. Press main knob = MARK in log. Pull SD card to stop.");
	return lines;
}

} // namespace

int main(int argc, char *argv[])
{
	if (argc < 2) {
		std::fprintf(stderr, "usage: vehicle_test <sd_path> [seconds]\n");
		return 2;
	}
	unsigned run_s = kDefaultRunS;
	if (argc >= 3) {
		i64 v = (i64)std::strtol(argv[2], nullptr, 10);
		if (v > 0 && v <= 86400)
			run_s = (unsigned)v;
	}

	char log_path[256];
	std::snprintf(log_path, sizeof(log_path), "%s/vehicle_test.log", var_dir(argv[1]));
	log_open(log_path);
	log_msg("vehicle_test: start (run_s=%u)", run_s);

	quit::Config qc;
	qc.sd_path = argv[1];
	qc.run_ms = run_s * 1000;
	qc.watchdog_s = run_s + 20;
	qc.cleanup = [](bool hard) {
		ui::hide();
		if (!hard) {
			vehicle::stop();
			cargps::stop();
			camera::stop();
		}
	};
	quit::start(qc);

	camera::start(true);
	vehicle::start();
	cargps::start();

	int veh_sub = vehicle::subscribe(on_vehicle_change, ~vehicle::kChgImu, "vehicle_test");
	int key_sub = ipc_subscribe(8, on_key, nullptr, "vehicle_test");
	if (key_sub < 0)
		log_msg("vehicle_test: no ch8 (%s): knob marks unavailable", ipc_state(8));

	unsigned start_ms = log_ms();
	unsigned last_draw = 0;
	unsigned last_summary = start_ms;
	unsigned seen_marks = 0;
	bool screen_shown = false;

	bool last_moving = false;
	bool last_a3 = false;
	bool last_a15 = false;
	bool drive_logged = false;

	while (!quit::stopping()) {
		unsigned now = log_ms();
		vehicle::State v = vehicle::snapshot();
		cargps::Latest g;
		bool has_gps = cargps::latest(g);
		camera::Ch4Stats c4 = camera::ch4_stats();

		// Log notable state transitions (never per-packet)
		u32 chg = g_pending_chg.exchange(0);
		if ((chg & vehicle::kChgUnitTemp) != 0 && v.unit_temp.known) {
			log_msg("utemp: %d C (raw 0x%02x, %u upd)",
			        (int)v.unit_temp.temp_c, (unsigned)v.unit_temp.raw, v.unit_temp.updates);
		}
		if ((chg & vehicle::kChgNight) != 0 && v.night.known) {
			log_msg("night: %s (illum %u%% / %u%%)",
			        v.night.active ? "NIGHT" : "DAY",
			        (unsigned)v.night.illum_pct, (unsigned)v.night.illum2_pct);
		}
		if ((chg & vehicle::kChgGear) != 0) {
			log_msg("gear: %s (0C10=%s 0C0E=%s REV=%s RevGear=0x%02x GearPos=0x%02x)",
			        !v.gear.known ? "-" : (v.gear.reverse ? "REVERSE" : "FWD"),
			        !v.gear.c10_known ? "-" : (v.gear.c10_reverse ? "rev" : "fwd"),
			        !v.gear.c0e_known ? "-" : (v.gear.c0e_reverse ? "rev" : "fwd"),
			        !v.gear.rev_known ? "-" : (v.gear.rev_reverse ? "rev" : "fwd"),
			        (unsigned)v.gear.rev_gear_raw, (unsigned)v.gear.gear_pos_raw);
		}
		if ((chg & vehicle::kChgDriving) != 0 && v.driving.known) {
			bool mov = v.is_moving();
			if (!drive_logged || mov != last_moving ||
			    v.driving.above_3kmh != last_a3 || v.driving.above_15kmh != last_a15) {
				drive_logged = true;
				last_moving = mov;
				last_a3 = v.driving.above_3kmh;
				last_a15 = v.driving.above_15kmh;
				log_msg("drive: %u.%02u km/h moving=%s >3=%s >15=%s",
				        (unsigned)(v.driving.speed_ckmh / 100), (unsigned)(v.driving.speed_ckmh % 100),
				        mov ? "yes" : "no", v.driving.above_3kmh ? "yes" : "no",
				        v.driving.above_15kmh ? "yes" : "no");
			}
		}
		if ((chg & vehicle::kChgNewTag) != 0) {
			log_msg("ch5: tags seen (0x%08x): %s", v.stats.ch5_tags_low, fmt_tags(v.stats).c_str());
		}

		// Knob mark
		unsigned m = g_marks.load();
		bool marked = false;
		if (m != seen_marks) {
			seen_marks = m;
			marked = true;
			log_msg("MARK #%u: %s", m, fmt_summary(v, g, has_gps).c_str());
		}

		// Periodic summary
		if (now - last_summary >= kSummaryEveryMs) {
			last_summary = now;
			log_msg("summary: %s", fmt_summary(v, g, has_gps).c_str());
		}

		// Rear camera always wins the screen
		if (camera::active() || !camera::clear()) {
			if (screen_shown) {
				ui::hide();
				screen_shown = false;
				log_msg("vehicle_test: screen hidden for rear camera");
			}
		} else if (!screen_shown || marked || now - last_draw >= kDrawEveryMs) {
			last_draw = now;
			unsigned sec = (now - start_ms) / 1000;
			char title[80];
			std::snprintf(title, sizeof(title), "vehicle_test  %02u:%02u  [MARK %u]",
			              sec / 60, sec % 60, seen_marks);
			if (ui::show_list(title, build_lines(v, g, has_gps, c4)) >= 0)
				screen_shown = true;
		}

		usleep(kLoopMs * 1000);
	}

	if (key_sub > 0)
		ipc_unsubscribe(key_sub);
	vehicle::unsubscribe(veh_sub);
	log_msg("vehicle_test: done (%s)", fmt_summary(vehicle::snapshot(), cargps::Latest{}, false).c_str());
	quit::finish();
	log_close();
	return 0;
}

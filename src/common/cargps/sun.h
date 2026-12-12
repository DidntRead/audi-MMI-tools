// sun.h - day or night from the time and place, for Android Auto's night
// mode: night from sunset + 15 min until sunrise - 15 min, the rule of the
// phone app's NightMode.kt (NOAA's approximation, about a minute off).
// Pure: tests/test_cargps.cpp.
#ifndef CARGPS_SUN_H
#define CARGPS_SUN_H

#include "types.h"
#include "fix.h"

#include <cmath>

namespace cargps {

constexpr i32 kNightMarginS = 15 * 60;

// Sunrise and sunset (seconds since 1970, UTC) of the UTC day holding utc_s
// at lat / lon (degrees, east positive). False where the sun doesn't rise
// or set that day (polar day or night).
inline bool sun_times(i64 utc_s, f64 lat, f64 lon, i64 &rise_s, i64 &set_s)
{
	constexpr f64 kPi = 3.14159265358979323846;
	i64 day = utc_s >= 0 ? utc_s / 86400 : (utc_s - 86399) / 86400;
	i64 midnight = day * 86400;
	// day of the year, 0-based (DAY_OF_YEAR - 1 in NightMode.kt)
	i32 y = (i32)(1970 + day / 366);            // at most one year low
	while (days_from_civil(y + 1, 1, 1) <= day)
		y++;
	i64 doy = day - days_from_civil(y, 1, 1);

	f64 g = 2 * kPi / 365 * (f64)doy;
	f64 eot = 229.18 * (0.000075 + 0.001868 * std::cos(g) - 0.032077 * std::sin(g) -
	                    0.014615 * std::cos(2 * g) - 0.040849 * std::sin(2 * g));
	f64 decl = 0.006918 - 0.399912 * std::cos(g) + 0.070257 * std::sin(g) - 0.006758 * std::cos(2 * g) +
	           0.000907 * std::sin(2 * g) - 0.002697 * std::cos(3 * g) + 0.00148 * std::sin(3 * g);
	f64 la = lat * kPi / 180;
	f64 x = std::cos(90.833 * kPi / 180) / (std::cos(la) * std::cos(decl)) - std::tan(la) * std::tan(decl);
	if (!(x >= -1 && x <= 1))
		return false;
	f64 ha = std::acos(x) * 180 / kPi;
	rise_s = midnight + (i64)((720 - 4 * (lon + ha) - eot) * 60);
	set_s = midnight + (i64)((720 - 4 * (lon - ha) - eot) * 60);
	return true;
}

// Night: before sunrise - 15 min or from sunset + 15 min. Where the sun
// doesn't rise or set: day (NightMode.kt does the same).
inline bool is_night(i64 utc_s, f64 lat, f64 lon)
{
	i64 rise, set;
	if (!sun_times(utc_s, lat, lon, rise, set))
		return false;
	return utc_s < rise - kNightMarginS || utc_s >= set + kNightMarginS;
}

} // namespace cargps

#endif

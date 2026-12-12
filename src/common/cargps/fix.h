// fix.h - the car's GPS fix from ndr's AllGps node, and the same fix in the
// units Android Auto's LocationData wants. Pure: tests/test_cargps.cpp.
//
// AllGps (/dev/ndr/name/sensor/GPS/AllGps, docs/vehicle-data.md §4.1) is a
// 56-byte record, little endian:
//
//   +0  u32 time (ndr's clock, ms)      +4  u16 status (0 with a fix)
//   +6  u8 antenna, u8 quality          +8  s32 latitude, 1e-6 degree
//   +12 s32 longitude, 1e-6 degree      +16 s32 height, dm
//   +20 s32 speed, 0.01 km/h            +24 u16 heading, 0.1 degree from north
//   +26 u16 year, u8 month, u8 day      +30 u8 hour, minute, second (UTC)
//   +33 u8 fix (3 = 3D)                 +34 u16 HDOP, PDOP, VDOP (tenths)
//   +40 u16 satellites used, visible    +44 u16 horizontal, vertical error
//   +48 s16 north, east, vertical speed (cm/s, vertical positive down)
//   +54 2 bytes zero
//
// This is the raw receiver position: no dead reckoning, no map matching.
#ifndef CARGPS_FIX_H
#define CARGPS_FIX_H

#include "types.h"

namespace cargps {

constexpr unsigned kAllGpsLen = 56;

struct Fix {
	u32 time = 0;              // ndr's clock, ms
	u16 status = 0xffff;
	u8 fix = 0;                // 2 = 2D, 3 = 3D
	i32 lat_e6 = 0, lon_e6 = 0;
	i32 height_dm = 0;
	i32 speed_ckmh = 0;        // 0.01 km/h
	u16 heading_d10 = 0;       // 0.1 degree, clockwise from north
	u16 hdop_d10 = 0;
	u16 sats_used = 0;
	u16 year = 0;              // the receiver's date and time, UTC
	u8 month = 0, day = 0, hour = 0, minute = 0, second = 0;

	// A position worth sending: ndr's status 0, a 2D or 3D fix, not 0/0.
	bool valid() const { return status == 0 && fix >= 2 && (lat_e6 != 0 || lon_e6 != 0); }

	// Android Auto's LocationData units.
	i32 lat_e7() const { return lat_e6 * 10; }
	i32 lon_e7() const { return lon_e6 * 10; }
	i32 altitude_cm() const { return height_dm * 10; }
	i32 speed_mm_s() const { return (i32)((i64)speed_ckmh * 25 / 9); }   // 0.01 km/h -> mm/s
	i32 bearing_e6() const { return (i32)heading_d10 * 100000; }
	// Heading means something only while moving (ndr gives 0 parked).
	bool moving() const { return speed_ckmh >= 100; }                     // 1 km/h
	// Horizontal accuracy from the HDOP times ~5 m of receiver error, at
	// least 5 m [inferred: a typical figure for a single-frequency
	// receiver; the record's own "horizontal error" has no known unit].
	u32 accuracy_mm() const { return (u32)(hdop_d10 < 10 ? 10 : hdop_d10) * 500; }

	// The date and time are the satellites' (UTC, to the second) only with
	// a fix: before the first one the receiver may hold a stale or default
	// time. Also checked for a sane calendar date from 2024 on.
	bool time_valid() const
	{
		return valid() && year >= 2024 && year < 2100 && month >= 1 && month <= 12 && day >= 1 &&
		       day <= 31 && hour < 24 && minute < 60 && second < 61;
	}
	// Seconds since 1970-01-01 UTC (meaningful when time_valid()).
	i64 utc_s() const;
};

// Days since 1970-01-01 of a proleptic Gregorian date (Howard Hinnant's
// days_from_civil).
inline i64 days_from_civil(i32 y, u32 m, u32 d)
{
	y -= m <= 2;
	i32 era = (y >= 0 ? y : y - 399) / 400;
	u32 yoe = (u32)(y - era * 400);
	u32 doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1;
	u32 doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
	return (i64)era * 146097 + (i64)doe - 719468;
}

inline i64 Fix::utc_s() const
{
	return days_from_civil(year, month, day) * 86400 + hour * 3600 + minute * 60 + second;
}

inline u16 le16(const u8 *p)
{
	return (u16)(p[0] | p[1] << 8);
}

inline u32 le32(const u8 *p)
{
	return (u32)p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24;
}

// False for anything but a whole AllGps record.
inline bool parse_all_gps(const u8 *p, usize n, Fix &f)
{
	if (p == nullptr || n != kAllGpsLen)
		return false;
	f.time = le32(p);
	f.status = le16(p + 4);
	f.lat_e6 = (i32)le32(p + 8);
	f.lon_e6 = (i32)le32(p + 12);
	f.height_dm = (i32)le32(p + 16);
	f.speed_ckmh = (i32)le32(p + 20);
	f.heading_d10 = le16(p + 24);
	f.fix = p[33];
	f.hdop_d10 = le16(p + 34);
	f.sats_used = le16(p + 40);
	f.year = le16(p + 26);
	f.month = p[28];
	f.day = p[29];
	f.hour = p[30];
	f.minute = p[31];
	f.second = p[32];
	return true;
}

// The car's fix on the receiver's USB link, at the end of a VIDEO_ACKS
// (src/audi_stream_receiver/proto.h; Proto.kt reads it), little endian:
//
//   age_ms u16 (since the MMI read the record, 0xffff: older), fix u8 (0:
//   not valid()), sats u8, lat_e7 s32, lon_e7 s32, accuracy_mm u32,
//   altitude_cm s32, speed_mm_s s32, bearing_e6 s32 (-1: not moving)
constexpr unsigned kWireLen = 28;

inline void put_le32(u8 *p, u32 v)
{
	p[0] = (u8)v;
	p[1] = (u8)(v >> 8);
	p[2] = (u8)(v >> 16);
	p[3] = (u8)(v >> 24);
}

inline void encode_wire(const Fix &f, u32 age_ms, u8 *out)
{
	u16 age = age_ms > 0xffff ? 0xffff : (u16)age_ms;
	out[0] = (u8)age;
	out[1] = (u8)(age >> 8);
	out[2] = f.valid() ? f.fix : 0;
	out[3] = f.sats_used > 0xff ? 0xff : (u8)f.sats_used;
	put_le32(out + 4, (u32)f.lat_e7());
	put_le32(out + 8, (u32)f.lon_e7());
	put_le32(out + 12, f.accuracy_mm());
	put_le32(out + 16, (u32)f.altitude_cm());
	put_le32(out + 20, (u32)f.speed_mm_s());
	put_le32(out + 24, (u32)(f.moving() ? f.bearing_e6() : -1));
}

} // namespace cargps

#endif

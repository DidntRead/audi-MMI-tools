// gps.cpp - see gps.h.
#include "gps.h"

#include <cstdio>
#include <cstring>

namespace gps {

const Node kNodes[] = {
	{"LowLevel", 0x0002101d},
	{"Latitude", 0x0002100a},
	{"Longitude", 0x0002100b},
	{"Height", 0x0002100c},
	{"Heading", 0x0002100d},
	{"Speed", 0x0002100e},
	{"Time", 0x0002100f},
	{"Date", 0x00021010},
	{"Fix", 0x00021011},
	{"HDOP", 0x00021012},
	{"PDOP", 0x00021013},
	{"VDOP", 0x00021014},
	{"AntennaState", 0x00021015},
	{"SignalQuality", 0x00021016},
	{"SatellitesUsed", 0x00021017},
	{"SatellitesVisible", 0x00021018},
	{"HorizontalPositionError", 0x00021019},
	{"VerticalPositionError", 0x0002101a},
	{"AllGps", 0x0002101b},
	{"SatelliteInfo", 0x0002101c},
	{"NorthSpeed", 0x00021021},
	{"EastSpeed", 0x00021022},
	{"VerticalSpeed", 0x00021023},
};
const usize kNodeCount = sizeof(kNodes) / sizeof(kNodes[0]);

namespace {

u32 le32(const u8 *p)
{
	return (u32)p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24;
}

struct Scale {
	const char *label;
	f64 deg_per_unit;
};

// 1e-7 / 1e-6 degrees (u-blox, NMEA-derived), milliarcseconds, and the
// binary angle where 2^31 is 180 degrees
const Scale kScales[] = {
	{"1e-7", 1e-7},
	{"1e-6", 1e-6},
	{"mas", 1.0 / 3600000.0},
	{"2^31", 180.0 / 2147483648.0},
};

} // namespace

Record record(const u8 *p, usize n)
{
	Record r;
	if (p == nullptr || n != 12)
		return r;
	r.ok = true;
	r.time = le32(p);
	r.status = p[4];
	r.b5 = p[5];
	r.b6 = p[6];
	r.b7 = p[7];
	r.value = (i32)le32(p + 8);
	return r;
}

std::string angle_candidates(i32 v, Angle a)
{
	f64 limit = a == Angle::Latitude ? 90.0 : 180.0;
	std::string out;
	for (const Scale &s : kScales) {
		f64 deg = (f64)v * s.deg_per_unit;
		if (deg > limit || deg < -limit)
			continue;
		char b[48];
		std::snprintf(b, sizeof(b), "%s%s: %.7f", out.empty() ? "" : "  ", s.label, deg);
		out += b;
	}
	return out;
}

std::string hex(const u8 *p, usize n, usize max_bytes)
{
	usize shown = max_bytes != 0 && n > max_bytes ? max_bytes : n;
	std::string s;
	char b[4];
	for (usize i = 0; i < shown; i++) {
		std::snprintf(b, sizeof(b), i ? " %02x" : "%02x", p[i]);
		s += b;
	}
	if (shown < n)
		s += " ..";
	return s;
}

std::string describe(const char *name, const u8 *p, usize n, usize max_bytes)
{
	Record r = record(p, n);
	char b[200];
	if (r.ok && (std::strcmp(name, "Latitude") == 0 || std::strcmp(name, "Longitude") == 0)) {
		Angle a = name[1] == 'a' ? Angle::Latitude : Angle::Longitude;
		std::snprintf(b, sizeof(b), "st %u, %d = %s", (unsigned)r.status, (int)r.value,
		              angle_candidates(r.value, a).c_str());
		return b;
	}
	if (r.ok && std::strcmp(name, "Height") == 0) {
		// dm, if it is like ndr's own height check ("GPS bad Height %ldm" = value / 10)
		std::snprintf(b, sizeof(b), "st %u, %d (dm? = %.1f m)", (unsigned)r.status,
		              (int)r.value, (f64)r.value / 10.0);
		return b;
	}
	if (n > 4) {
		// the time first, then the rest as it is
		std::snprintf(b, sizeof(b), "%u B: %s", (unsigned)n, hex(p + 4, n - 4, max_bytes).c_str());
		return b;
	}
	std::snprintf(b, sizeof(b), "%u B: %s", (unsigned)n, hex(p, n, max_bytes).c_str());
	return b;
}

} // namespace gps

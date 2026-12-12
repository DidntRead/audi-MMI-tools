// test_cargps.cpp - AllGps records and the wire form (src/common/cargps/fix.h).
#include "types.h"
#include "check.h"
#include "fix.h"

#include <cstring>

namespace {

void put16(u8 *p, u16 v)
{
	p[0] = (u8)v;
	p[1] = (u8)(v >> 8);
}

void put32(u8 *p, u32 v)
{
	put16(p, (u16)v);
	put16(p + 2, (u16)(v >> 16));
}

u32 get32(const u8 *p)
{
	return cargps::le32(p);
}

// A made-up drive: 3D fix, 14 satellites, HDOP 0.9, 62.49 km/h at 106.7°.
void record(u8 *b)
{
	std::memset(b, 0, cargps::kAllGpsLen);
	put32(b, 123456);                 // ndr's time
	put16(b + 4, 0);                  // status
	b[6] = 1;                         // antenna
	b[7] = 4;                         // quality
	put32(b + 8, 48123456);           // 48.123456°
	put32(b + 12, (u32)-3654321);     // -3.654321°
	put32(b + 16, 2163);              // 216.3 m
	put32(b + 20, 6249);              // 62.49 km/h
	put16(b + 24, 1067);              // 106.7°
	put16(b + 26, 2026);
	b[28] = 12;
	b[29] = 12;
	b[30] = 11;
	b[31] = 22;
	b[32] = 33;
	b[33] = 3;                        // 3D
	put16(b + 34, 9);                 // HDOP 0.9
	put16(b + 36, 15);
	put16(b + 38, 12);
	put16(b + 40, 14);                // used
	put16(b + 42, 15);                // visible
}

void test_parse()
{
	u8 b[cargps::kAllGpsLen];
	record(b);
	cargps::Fix f;
	CHECK(cargps::parse_all_gps(b, sizeof(b), f));
	CHECK_EQ(f.time, 123456u);
	CHECK_EQ(f.status, 0);
	CHECK_EQ(f.fix, 3);
	CHECK_EQ(f.lat_e6, 48123456);
	CHECK_EQ(f.lon_e6, -3654321);
	CHECK_EQ(f.height_dm, 2163);
	CHECK_EQ(f.speed_ckmh, 6249);
	CHECK_EQ(f.heading_d10, 1067);
	CHECK_EQ(f.hdop_d10, 9);
	CHECK_EQ(f.sats_used, 14);
	CHECK(f.valid());
	CHECK(f.moving());

	cargps::Fix g;
	CHECK(!cargps::parse_all_gps(b, sizeof(b) - 1, g));
	CHECK(!cargps::parse_all_gps(nullptr, sizeof(b), g));
}

void test_valid()
{
	u8 b[cargps::kAllGpsLen];
	record(b);
	cargps::Fix f;
	b[33] = 1;                        // no fix
	CHECK(cargps::parse_all_gps(b, sizeof(b), f));
	CHECK(!f.valid());
	b[33] = 2;                        // 2D is enough
	cargps::parse_all_gps(b, sizeof(b), f);
	CHECK(f.valid());
	put16(b + 4, 1);                  // ndr's status not 0
	cargps::parse_all_gps(b, sizeof(b), f);
	CHECK(!f.valid());
	record(b);
	put32(b + 8, 0);
	put32(b + 12, 0);                 // 0/0: nothing yet
	cargps::parse_all_gps(b, sizeof(b), f);
	CHECK(!f.valid());
	CHECK(!cargps::Fix().valid());
}

void test_units()
{
	u8 b[cargps::kAllGpsLen];
	record(b);
	cargps::Fix f;
	cargps::parse_all_gps(b, sizeof(b), f);
	CHECK_EQ(f.lat_e7(), 481234560);
	CHECK_EQ(f.lon_e7(), -36543210);
	CHECK_EQ(f.altitude_cm(), 21630);
	CHECK_EQ(f.speed_mm_s(), 17358);  // 62.49 km/h = 17.358 m/s
	CHECK_EQ(f.bearing_e6(), 106700000);
	CHECK_EQ(f.accuracy_mm(), 5000u); // HDOP under 1: 5 m
	f.hdop_d10 = 25;
	CHECK_EQ(f.accuracy_mm(), 12500u);
	f.speed_ckmh = 99;
	CHECK(!f.moving());
	f.lat_e6 = 90000000;              // the extremes fit in 1e-7 as int32
	f.lon_e6 = -180000000;
	CHECK_EQ(f.lat_e7(), 900000000);
	CHECK_EQ(f.lon_e7(), -1800000000);
}

void test_wire()
{
	u8 b[cargps::kAllGpsLen];
	record(b);
	cargps::Fix f;
	cargps::parse_all_gps(b, sizeof(b), f);
	u8 w[cargps::kWireLen];
	cargps::encode_wire(f, 300, w);
	CHECK_EQ(cargps::le16(w), 300);
	CHECK_EQ(w[2], 3);
	CHECK_EQ(w[3], 14);
	CHECK_EQ((i32)get32(w + 4), 481234560);
	CHECK_EQ((i32)get32(w + 8), -36543210);
	CHECK_EQ(get32(w + 12), 5000u);
	CHECK_EQ((i32)get32(w + 16), 21630);
	CHECK_EQ((i32)get32(w + 20), 17358);
	CHECK_EQ((i32)get32(w + 24), 106700000);

	// parked: no bearing; old: age capped; not valid: fix 0
	f.speed_ckmh = 0;
	f.fix = 1;
	cargps::encode_wire(f, 70000, w);
	CHECK_EQ(cargps::le16(w), 0xffff);
	CHECK_EQ(w[2], 0);
	CHECK_EQ((i32)get32(w + 24), -1);
}

} // namespace

int main()
{
	test_parse();
	test_valid();
	test_units();
	test_wire();
	CHECK_DONE();
}

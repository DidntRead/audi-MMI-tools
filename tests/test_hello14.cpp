// test_hello14.cpp - the GPS node table and record decoding (src/hello14/gps.h).
#include "types.h"
#include "check.h"
#include "gps.h"

#include <string>

namespace {

void test_nodes()
{
	CHECK_EQ(gps::kNodeCount, 23);       // /etc/hfs.cfg's sensor/GPS lines
	CHECK_STR(gps::kNodes[1].name, "Latitude");
	CHECK_EQ(gps::kNodes[1].id, 0x0002100a);
	CHECK_STR(gps::kNodes[gps::kNodeCount - 1].name, "VerticalSpeed");
}

void test_record()
{
	// time 0x01020304, status 0, three unknown bytes, value 500612345
	const u8 lat[12] = {0x04, 0x03, 0x02, 0x01, 0x00, 0xaa, 0xbb, 0xcc, 0xf9, 0x9b, 0xd6, 0x1d};
	gps::Record r = gps::record(lat, sizeof(lat));
	CHECK(r.ok);
	CHECK_EQ(r.time, 0x01020304);
	CHECK_EQ(r.status, 0);
	CHECK_EQ(r.b5, 0xaa);
	CHECK_EQ(r.b7, 0xcc);
	CHECK_EQ(r.value, 500603897);
	CHECK(!gps::record(lat, 11).ok);
	CHECK(!gps::record(nullptr, 12).ok);

	const u8 neg[12] = {0, 0, 0, 0, 1, 0, 0, 0, 0xff, 0xff, 0xff, 0xff};
	r = gps::record(neg, sizeof(neg));
	CHECK_EQ(r.value, -1);
	CHECK_EQ(r.status, 1);
}

void test_angles()
{
	// 50.06 degrees as 1e-7: 1e-6 would be 500.6, out of range for a latitude
	std::string s = gps::angle_candidates(500600000, gps::Angle::Latitude);
	CHECK(s.find("1e-7: 50.0600000") != std::string::npos);
	CHECK(s.find("1e-6") == std::string::npos);
	CHECK(s.find("2^31") != std::string::npos);  // 41.96 degrees: possible too
	// as a longitude 1e-6 (500.6) is still out, mas (139.06) is in
	s = gps::angle_candidates(500600000, gps::Angle::Longitude);
	CHECK(s.find("mas: 139.0555556") != std::string::npos);
	CHECK(s.find("1e-6") == std::string::npos);
	CHECK(gps::angle_candidates(-199980000, gps::Angle::Longitude).find("1e-7: -19.9980000") !=
	      std::string::npos);
	CHECK(gps::angle_candidates(2147483647, gps::Angle::Latitude).find("1e-7") == std::string::npos);
}

void test_describe()
{
	const u8 lat[12] = {1, 0, 0, 0, 0, 0, 0, 0, 0x40, 0x4b, 0x4c, 0x00};   // 5000000
	std::string d = gps::describe("Latitude", lat, sizeof(lat));
	CHECK(d.find("st 0, 5000000 = 1e-7: 0.5000000") == 0);
	d = gps::describe("Height", lat, sizeof(lat));
	CHECK(d.find("500000.0 m") != std::string::npos);
	const u8 fix[6] = {1, 2, 3, 4, 3, 0};
	CHECK(gps::describe("Fix", fix, sizeof(fix)) == "6 B: 03 00");
	CHECK(gps::describe("Fix", fix, 3) == "3 B: 01 02 03");
	CHECK(gps::hex(fix, 6, 2) == "01 02 ..");
	CHECK(gps::hex(fix, 0) == "");
}

} // namespace

int main()
{
	test_nodes();
	test_record();
	test_angles();
	test_describe();
	CHECK_DONE();
}

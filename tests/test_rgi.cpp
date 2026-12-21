// test_rgi.cpp - host unit tests for Android Auto maneuver -> Audi RGI bytes.
#include "check.h"
#include "aa_types.h"
#include "rgi.h"

#include <vector>

namespace {

std::vector<u8> conv(int type, int exit_num, int angle, bool &rht)
{
	u8 b[rgi::kMaxBytes] = {};
	int n = rgi::maneuver(type, exit_num, angle, rht, b);
	return std::vector<u8>(b, b + n);
}

void test_basic_turns()
{
	bool rht = true;
	CHECK(conv(aa::kManStraight, 0, 0, rht) == std::vector<u8>({rgi::kTurn, 0x00}));
	CHECK(conv(aa::kManSlightLeft, 0, 0, rht) == std::vector<u8>({rgi::kTurn, 0x20}));
	CHECK(conv(aa::kManSlightRight, 0, 0, rht) == std::vector<u8>({rgi::kTurn, 0xe0}));
	CHECK(conv(aa::kManLeft, 0, 0, rht) == std::vector<u8>({rgi::kTurn, 0x40}));
	CHECK(conv(aa::kManRight, 0, 0, rht) == std::vector<u8>({rgi::kTurn, 0xc0}));
	CHECK(conv(aa::kManSharpLeft, 0, 0, rht) == std::vector<u8>({rgi::kTurn, 0x60}));
	CHECK(conv(aa::kManSharpRight, 0, 0, rht) == std::vector<u8>({rgi::kTurn, 0xa0}));
	CHECK(conv(aa::kManOnRampLeft, 0, 0, rht) == std::vector<u8>({rgi::kTurn, 0x40}));
	CHECK(conv(aa::kManOnRampRight, 0, 0, rht) == std::vector<u8>({rgi::kTurn, 0xc0}));
	CHECK(conv(aa::kManUTurnLeft, 0, 0, rht) == std::vector<u8>({rgi::kUTurn, 0x40}));
	CHECK(conv(aa::kManUTurnRight, 0, 0, rht) == std::vector<u8>({rgi::kUTurn, 0xc0}));
	CHECK(conv(aa::kManKeepLeft, 0, 0, rht) == std::vector<u8>({rgi::kFork2, 0x40, 0xff}));
	CHECK(conv(aa::kManForkRight, 0, 0, rht) == std::vector<u8>({rgi::kFork2, 0xc0, 0xff}));
	CHECK(conv(aa::kManOffRampLeft, 0, 0, rht) == std::vector<u8>({rgi::kExitLeft, 0x40, 0x40}));
	CHECK(conv(aa::kManOffRampRight, 0, 0, rht) == std::vector<u8>({rgi::kExitRight, 0xc0, 0xc0}));
	CHECK(conv(aa::kManMergeLeft, 0, 0, rht) == std::vector<u8>({rgi::kChangeLane, 0x40}));
	CHECK(conv(aa::kManMergeRight, 0, 0, rht) == std::vector<u8>({rgi::kChangeLane, 0xc0}));
	CHECK(conv(aa::kManDestination, 0, 0, rht) == std::vector<u8>({rgi::kArrived}));
	CHECK(conv(aa::kManDestinationLeft, 0, 0, rht) == std::vector<u8>({rgi::kArrived}));
	CHECK(conv(aa::kManFerryBoat, 0, 0, rht) == std::vector<u8>({rgi::kFollowStreet, 0xff}));
	CHECK(conv(aa::kManUnknown, 0, 0, rht) == std::vector<u8>({rgi::kFollowStreet, 0xff}));

	u8 rc[rgi::kMaxBytes] = {};
	int rn = rgi::recalc(rc);
	CHECK_EQ(rn, 2);
	CHECK_EQ(rc[0], rgi::kRecalcRoute);
	CHECK_EQ(rc[1], 0x00);
	std::string csv = rgi::format_csv(rc, rn);
	CHECK_STR(csv.c_str(), "10,0");
}

void test_roundabouts()
{
	bool rht = true;
	CHECK(conv(aa::kManRoundaboutEnter, 0, 0, rht) == std::vector<u8>({rgi::kPrepareRoundabout, 0x00}));
	// No exit and no angle -> prepare roundabout
	CHECK(conv(aa::kManRoundaboutCcw, 0, 0, rht) == std::vector<u8>({rgi::kPrepareRoundabout, 0x00}));
	CHECK(rht);

	// CCW exit 2, angle 180 (RHT): straight through roundabout
	auto r1 = conv(aa::kManRoundaboutCcw, 2, 180, rht);
	CHECK(rht);
	CHECK(r1.size() >= 3u);
	CHECK_EQ(r1[0], rgi::kRoundaboutRht);
	CHECK_EQ(r1[1], rgi::roundabout_dir(50));
	CHECK_EQ(r1[2], 0x80); // entry stub

	// CW exit 1, angle 90 (LHT): flips rht to false
	auto r2 = conv(aa::kManRoundaboutCw, 1, 90, rht);
	CHECK(!rht);
	CHECK(r2.size() >= 3u);
	CHECK_EQ(r2[0], rgi::kRoundaboutLht);
	CHECK_EQ(r2[1], rgi::roundabout_dir(75));
	CHECK_EQ(r2[2], 0x80);

	// EXIT preserves LHT state, no entry stub
	auto r3 = conv(aa::kManRoundaboutExit, 3, 270, rht);
	CHECK(!rht);
	CHECK(r3.size() >= 2u);
	CHECK_EQ(r3[0], rgi::kRoundaboutLht);
	CHECK_EQ(r3[1], rgi::roundabout_dir(25));
	CHECK(r3.size() < 3u || r3[2] != 0x80);

	// Boundary angles fallback to exit * 90 (capped at 300 for exit >= 4)
	auto r4 = conv(aa::kManRoundaboutCcwAngle, 5, 360, rht);
	CHECK(rht);
	CHECK(r4.size() <= rgi::kMaxBytes);
	CHECK_EQ(r4[0], rgi::kRoundaboutRht);
	CHECK_EQ(r4[1], rgi::roundabout_dir(300 * 100 / 360));

	// Large exit count must never overflow kMaxBytes
	auto r5 = conv(aa::kManRoundaboutCcw, 50, 300, rht);
	CHECK(r5.size() <= rgi::kMaxBytes);
}

void test_roundabout_dir()
{
	CHECK_EQ(rgi::roundabout_dir(0), 0x90);
	CHECK_EQ(rgi::roundabout_dir(50), 0x00);
	CHECK_EQ(rgi::roundabout_dir(100), 0x80);
}

} // namespace

int main()
{
	test_basic_turns();
	test_roundabouts();
	test_roundabout_dir();
	CHECK_DONE();
}

// rgi.cpp - see rgi.h.
#include "rgi.h"

#include "aa_types.h"

#include <cstdio>

namespace rgi {
namespace {

const u8 kSectorMax[15] = {9, 15, 21, 28, 33, 40, 46, 53, 60, 65, 72, 77, 85, 90, 99};

int put2(u8 *out, u8 sym, u8 dir)
{
	out[0] = sym;
	out[1] = dir;
	return 2;
}

int roundabout(u8 *out, int exit_num, int angle, bool rht, bool entry)
{
	int n = 0;

	if (angle <= 0 || angle >= 360) {
		if (exit_num <= 0)
			return 0;
		angle = exit_num >= 4 ? 300 : exit_num * 90;
	}
	int pos = angle * 100 / 360;
	u8 exit_dir = roundabout_dir(rht ? pos : 100 - pos);
	out[n++] = rht ? kRoundaboutRht : kRoundaboutLht;
	out[n++] = exit_dir;
	if (entry)
		out[n++] = 0x80;
	for (int i = 1; i < exit_num && n < (int)kMaxBytes; i++) {
		int k = rht ? i : exit_num - i;
		int a = angle * k / exit_num;
		pos = a * 100 / 360;
		u8 d = roundabout_dir(rht ? pos : 100 - pos);
		if (d == exit_dir || d == 0x80)
			continue;
		int j = 2;
		for (; j < n && out[j] != d; j++)
			;
		if (j < n)
			continue;
		out[n++] = d;
	}
	return n;
}

} // namespace

u8 roundabout_dir(int percent)
{
	int s = 0;
	for (; s < 15 && percent > kSectorMax[s]; s++)
		;
	s = s < 15 ? s + 1 : 0;
	return (u8)(((s << 4) - 128) & 0xf0);
}

int recalc(u8 *out)
{
	return put2(out, kRecalcRoute, 0x00);
}

int maneuver(int type, int exit_num, int angle, bool &rht, u8 *out)
{
	int n;

	switch (type) {
	case aa::kManKeepLeft:
	case aa::kManForkLeft:
		n = put2(out, kFork2, 0x40);
		out[n++] = 0xff;
		return n;
	case aa::kManKeepRight:
	case aa::kManForkRight:
		n = put2(out, kFork2, 0xc0);
		out[n++] = 0xff;
		return n;
	case aa::kManSlightLeft:
	case aa::kManOnRampSlightLeft:
		return put2(out, kTurn, 0x20);
	case aa::kManSlightRight:
	case aa::kManOnRampSlightRight:
		return put2(out, kTurn, 0xe0);
	case aa::kManLeft:
	case aa::kManOnRampLeft:
		return put2(out, kTurn, 0x40);
	case aa::kManRight:
	case aa::kManOnRampRight:
		return put2(out, kTurn, 0xc0);
	case aa::kManSharpLeft:
	case aa::kManOnRampSharpLeft:
		return put2(out, kTurn, 0x60);
	case aa::kManSharpRight:
	case aa::kManOnRampSharpRight:
		return put2(out, kTurn, 0xa0);
	case aa::kManUTurnLeft:
	case aa::kManOnRampUTurnLeft:
		return put2(out, kUTurn, 0x40);
	case aa::kManUTurnRight:
	case aa::kManOnRampUTurnRight:
		return put2(out, kUTurn, 0xc0);
	case aa::kManOffRampSlightLeft:
	case aa::kManOffRampLeft:
		n = put2(out, kExitLeft, 0x40);
		out[n++] = 0x40;
		return n;
	case aa::kManOffRampSlightRight:
	case aa::kManOffRampRight:
		n = put2(out, kExitRight, 0xc0);
		out[n++] = 0xc0;
		return n;
	case aa::kManMergeLeft:
		return put2(out, kChangeLane, 0x40);
	case aa::kManMergeRight:
		return put2(out, kChangeLane, 0xc0);
	case aa::kManRoundaboutEnter:
		return put2(out, kPrepareRoundabout, 0x00);
	case aa::kManRoundaboutCw:
	case aa::kManRoundaboutCwAngle:
		rht = false;
		n = roundabout(out, exit_num, angle, false, true);
		return n ? n : put2(out, kPrepareRoundabout, 0x00);
	case aa::kManRoundaboutCcw:
	case aa::kManRoundaboutCcwAngle:
		rht = true;
		n = roundabout(out, exit_num, angle, true, true);
		return n ? n : put2(out, kPrepareRoundabout, 0x00);
	case aa::kManRoundaboutExit:
		n = roundabout(out, exit_num, angle, rht, false);
		if (n)
			return n;
		break;
	case aa::kManStraight:
		return put2(out, kTurn, 0x00);
	case aa::kManDestination:
	case aa::kManDestinationStraight:
	case aa::kManDestinationLeft:
	case aa::kManDestinationRight:
		out[0] = kArrived;
		return 1;
	}
	return put2(out, kFollowStreet, 0xff);
}

std::string format_csv(const u8 *rgi, int n)
{
	std::string s;
	for (int i = 0; i < n; i++) {
		char b[8];
		std::snprintf(b, sizeof(b), i ? ",%u" : "%u", (unsigned)rgi[i]);
		s += b;
	}
	return s;
}

} // namespace rgi

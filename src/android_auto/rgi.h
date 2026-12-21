// rgi.h - convert Android Auto navigation maneuvers to Audi RGI cluster
// arrow byte sequences (ported from mmi3g-endgame/src/aad/rgi.h).
#ifndef ANDROID_AUTO_RGI_H
#define ANDROID_AUTO_RGI_H

#include "types.h"

#include <string>

namespace rgi {

constexpr usize kMaxBytes = 32;

enum Symbol : u8 {
	kArrived = 3,
	kRecalcRoute = 10,
	kFollowStreet = 11,
	kChangeLane = 12,
	kTurn = 13,
	kExitRight = 15,
	kExitLeft = 16,
	kFork2 = 19,
	kRoundaboutRht = 21,
	kRoundaboutLht = 22,
	kUTurn = 25,
	kPrepareRoundabout = 29,
};

// Map a percentage around a roundabout (0..100) to an RGI direction nibble.
u8 roundabout_dir(int percent);

// Write a route-recalculation symbol (2 bytes) into out[0..kMaxBytes).
int recalc(u8 *out);

// Convert an AA maneuver (aa::kMan*) into RGI bytes in out[0..kMaxBytes).
// `rht` tracks right-hand vs left-hand traffic across roundabout exit events.
int maneuver(int type, int exit_num, int angle, bool &rht, u8 *out);

// Format n RGI bytes as comma-separated decimal values (e.g. "13,192").
std::string format_csv(const u8 *rgi, int n);

} // namespace rgi

#endif

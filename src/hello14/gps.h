// gps.h - ndr's GPS nodes (/dev/ndr/name/sensor/GPS/<name>) and what their
// bytes may mean. Pure: tests/test_hello14.cpp.
//
// ndr fills one node per value from the receiver's 0x1b0-byte NormGpsData
// (CProcessGPS_hfs, ndr 0x0805df58, one writer per id 0x0805d260..). Latitude,
// Longitude and Height are 12-byte records [inferred: the writers at
// 0x0805d260 / 0x0805d2d4 / 0x0805d348 hand 12 bytes to the node]:
//
//   +0 time u32 (ndr's clock), +4 status u8 (0 = valid?), +5..+7 ?, +8 value i32
//
// The others' layout is not known: hello14 logs their bytes as they are.
// The unit of the angles isn't known either, so a value is shown in every
// scale that gives a possible angle.
#ifndef HELLO14_GPS_H
#define HELLO14_GPS_H

#include "types.h"

#include <string>
#include <vector>

namespace gps {

constexpr const char *kDir = "/dev/ndr/name/sensor/GPS";
constexpr const char *kDebugDir = "/dev/ndr/debug/name/sensor/GPS";

struct Node {
	const char *name;
	u32 id;                       // /etc/hfs.cfg
};

// /etc/hfs.cfg's sensor/GPS lines, in its order.
extern const Node kNodes[];
extern const usize kNodeCount;

// A 12-byte record (see above); ok false for any other length.
struct Record {
	bool ok = false;
	u32 time = 0;
	u8 status = 0;
	u8 b5 = 0, b6 = 0, b7 = 0;
	i32 value = 0;
};
Record record(const u8 *p, usize n);

enum class Angle { Latitude, Longitude };

// The value in degrees in each candidate unit that gives a possible angle,
// e.g. "1e-7: 50.0612345  mas: 13.9058". Empty if none does.
std::string angle_candidates(i32 v, Angle a);

// One short line for the screen: the record decoded where the layout is
// known, else the bytes in hex (at most max_bytes of them).
std::string describe(const char *name, const u8 *p, usize n, usize max_bytes = 16);

std::string hex(const u8 *p, usize n, usize max_bytes = 0);   // 0: all

} // namespace gps

#endif

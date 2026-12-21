// ch5.h - /dev/ipc/ch5, the IOC's vehicle-signal stream to ndr
// (docs/vehicle-data.md §3). Pure: no car APIs, tested on the host
// (tests/test_vehicle.cpp).
//
// Record layout (ndr CProcessCh5::interpretBuffer @ 0x08063208, P1001 rev 51):
//
//   tag u8 | subtag u8 | len u16 LE | payload[len] | ts u16 LE
//
// ts is the IOC's millisecond clock (wraps at 65536).
#ifndef VEHICLE_CH5_H
#define VEHICLE_CH5_H

#include "types.h"

#include <vector>

namespace vehicle {
namespace ch5 {

constexpr u8 kTagGyro          = 0x01;
constexpr u8 kTagRiz           = 0x02;
constexpr u8 kTagRev           = 0x03;
constexpr u8 kTagStrAngle      = 0x04;
constexpr u8 kTagExtGyro       = 0x05;
constexpr u8 kTagBrakeLightEsp = 0x06;
constexpr u8 kTagTractionBrake = 0x07;
constexpr u8 kTagOutsideTemp   = 0x08;
constexpr u8 kTagRainSens      = 0x09;
constexpr u8 kTagWiper         = 0x0a;
constexpr u8 kTagCurvetronic   = 0x0b;
constexpr u8 kTagRevGear       = 0x0c;
constexpr u8 kTagSpeedoPulse   = 0x0d;
constexpr u8 kTagGearPosition  = 0x0e;
constexpr u8 kTagTemperature   = 0x0f;
constexpr u8 kTagAccel3d       = 0x10;
constexpr u8 kTagAccel3dHr     = 0x11;
constexpr u8 kTagTimeDate      = 0xf0;
constexpr u8 kTagProtocol      = 0xff;

// dev-ipc messages are at most 256 bytes (docs/vehicle-data.md §2.2).
constexpr usize kMaxPayload = 256;

const char *tag_name(u8 tag);
bool tag_known(u8 tag);

struct Record {
	u8 tag = 0;
	u8 subtag = 0;
	u16 ts = 0;
	std::vector<u8> payload;
};

// Byte stream -> records. Reads may split or join records; if the stream
// loses sync (an unknown tag or a length past kMaxPayload), bytes are
// skipped one at a time until a plausible header lines up.
class Splitter {
public:
	void feed(const u8 *p, usize n, std::vector<Record> &out);

	u32 records() const { return records_; }
	u32 skipped() const { return skipped_; }

private:
	std::vector<u8> buf_;
	u32 records_ = 0;
	u32 skipped_ = 0;
};

} // namespace ch5
} // namespace vehicle

#endif

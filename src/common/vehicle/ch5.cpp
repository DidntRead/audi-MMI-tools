// ch5.cpp - see ch5.h.
#include "ch5.h"

namespace vehicle {
namespace ch5 {

const char *tag_name(u8 tag)
{
	switch (tag) {
	case kTagGyro:          return "GYRO";
	case kTagRiz:           return "RIZ";
	case kTagRev:           return "REV";
	case kTagStrAngle:      return "STR_ANGLE";
	case kTagExtGyro:       return "ExternalGYRO";
	case kTagBrakeLightEsp: return "BrakeLightESP";
	case kTagTractionBrake: return "TractionBrake";
	case kTagOutsideTemp:   return "OutsideTemp";
	case kTagRainSens:      return "RainSens";
	case kTagWiper:         return "Wiper";
	case kTagCurvetronic:   return "CURVETRONIC";
	case kTagRevGear:       return "RevGear";
	case kTagSpeedoPulse:   return "SpeedoPulse";
	case kTagGearPosition:  return "GearPosition";
	case kTagTemperature:   return "TEMPERATURE";
	case kTagAccel3d:       return "3DAcceleration";
	case kTagAccel3dHr:     return "3DAccelerationHr";
	case kTagTimeDate:      return "TIMEDATE";
	case kTagProtocol:      return "PROTOCOL";
	default:                return "?";
	}
}

bool tag_known(u8 tag)
{
	return (tag >= kTagGyro && tag <= kTagAccel3dHr) ||
	       tag == kTagTimeDate || tag == kTagProtocol;
}

void Splitter::feed(const u8 *p, usize n, std::vector<Record> &out)
{
	if (p == nullptr || n == 0)
		return;
	buf_.insert(buf_.end(), p, p + n);

	usize at = 0;
	while (at + 4 <= buf_.size()) {
		u8 tag = buf_[at];
		usize len = (usize)buf_[at + 2] | ((usize)buf_[at + 3] << 8);
		if (!tag_known(tag) || len > kMaxPayload) {
			at++;
			skipped_++;
			continue;
		}
		usize need = 4 + len + 2;
		if (at + need > buf_.size())
			break;
		Record r;
		r.tag = tag;
		r.subtag = buf_[at + 1];
		r.payload.assign(buf_.begin() + (isize)(at + 4),
		                 buf_.begin() + (isize)(at + 4 + len));
		r.ts = (u16)((u16)buf_[at + 4 + len] | ((u16)buf_[at + 5 + len] << 8));
		out.push_back(r);
		records_++;
		at += need;
	}
	if (at > 0)
		buf_.erase(buf_.begin(), buf_.begin() + (isize)at);
}

} // namespace ch5
} // namespace vehicle

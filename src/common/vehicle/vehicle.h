// vehicle.h - live vehicle signals for any app, read only:
//
//   ch4  ipc4::subscribe() (common/ipc ch4 hub, splitter + gap guard):
//        night/lights (DA01.0C0D), driving state (DA01.0C10), engine/blower/reverse
//        (DA01.0C0E), clamp (DA01.0C0A), tank warning (DA01.0C11), distance counter
//        (DD01.0405), unit temp (FB01.0D06), board computer fuel/range/consumption/
//        odometer (BAP 0F.*), car clock (BAP 11.11), reverse steering trajectory (BAP 0A.1F)
//   ch5  ipc5::subscribe() (common/ipc ch5 hub + splitter):
//        wheel pulses (RIZ, SpeedoPulse), wheel direction (REV), reverse/gear
//        (RevGear, GearPosition), internal temps (TEMPERATURE, OutsideTemp),
//        brake, steering angle, rain/wiper, internal gyro & accelerometer
//
// Standalone: does not require camera::start(). GPS lives in common/cargps.
//
// Pure parsers and state: ipc4.h, ipc5.h, signals.h (tests/test_vehicle.cpp).
// Background and addresses: docs/vehicle-data.md.
#ifndef VEHICLE_VEHICLE_H
#define VEHICLE_VEHICLE_H

#include "signals.h"
#include "types.h"

#include <functional>

namespace vehicle {

void start();
void stop();

// Thread-safe copy of the latest decoded vehicle state.
State snapshot();

// Change observer: called on the ch4 or ch5 reader thread when any flag in
// `mask` changes. Default mask excludes high-rate IMU (gyro/accel) updates.
// Keep callbacks short, never block, never subscribe/unsubscribe inside one.
using Handler = std::function<void(u32 changed, const State &state)>;
int  subscribe(Handler h, u32 mask = ~kChgImu, const char *name = nullptr);
void unsubscribe(int id);

} // namespace vehicle

#endif

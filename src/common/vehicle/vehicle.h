// vehicle.h - live vehicle signals for any app, read only:
//
//   ch4  camera::subscribe_ch4() (reusing camera's ipc4::Splitter and gap guard):
//        night/lights (DA01.0C0D), driving state (DA01.0C10), engine/blower/reverse
//        (DA01.0C0E), clamp (DA01.0C0A), distance counter (DD01.0405), oil temp
//        (FB01.0D06), car clock (BAP 11.11), reverse steering trajectory (BAP 0A.1F)
//   ch5  ipc_subscribe(5) (never opens /dev/ipc/ch5 directly):
//        wheel pulses (RIZ, SpeedoPulse), wheel direction (REV), reverse/gear
//        (RevGear, GearPosition), outside & unit temp (TEMPERATURE, OutsideTemp),
//        brake, steering angle, rain/wiper, internal gyro & accelerometer
//
// Call camera::start() before or alongside vehicle::start() so ch4 telegrams
// flow. Without camera::start() (or if ch4 is unavailable), ch5 signals still
// work. GPS lives in common/cargps.
//
// Pure parsers and state: ch5.h, signals.h (tests/test_vehicle.cpp).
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

// ipc_state(5): "not started", "reading", "no open", ...
const char *ch5_state();

// Change observer: called on the ch4 or ch5 reader thread when any flag in
// `mask` changes. Default mask excludes high-rate IMU (gyro/accel) updates.
// Keep callbacks short, never block, never subscribe/unsubscribe inside one.
using Handler = std::function<void(u32 changed, const State &state)>;
int  subscribe(Handler h, u32 mask = ~kChgImu, const char *name = nullptr);
void unsubscribe(int id);

} // namespace vehicle

#endif

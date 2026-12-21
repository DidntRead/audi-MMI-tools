# common/vehicle

Shared, read-only vehicle data library for the MMI 3G+ (`VEHICLE` group in
`src/common/common.mk`, depends on `IPC`). Decodes vehicle signals from
`/dev/ipc/ch4` and `/dev/ipc/ch5` based on
[docs/vehicle-data.md](../../../docs/vehicle-data.md).

## Sources

- **ch4** via `ipc4::subscribe()` ([common/ipc](../ipc/README.md), standalone —
  does not require `camera::start()`):
  - `DA01.0C0D` — night mode / illumination level (HMI `externLightActive`)
  - `DA01.0C10` — driving state (speed at threshold crossings, moving/standstill, >3 / >15 km/h, direction)
  - `DA01.0C0E` — engine running, blower level, reverse (`AudioParkingSystemActive`)
  - `DA01.0C0A` — clamp / energy state
  - `DA01.0C11` — tank warning / tank status (`KBI_Tankwarnung`, `KBI_FStatus_Tank`)
  - `DD01.0405` — cluster distance pulse counter
  - `FB01.0D06` — internal MMI unit temperature (`raw - 100` °C `[confirmed]`)
  - `BAP 0F.*` — board computer (DF 4.3): tank level % (`0F.27`), range (`0F.16`),
    odometer (`0F.17`), instantaneous/ST/LT/cycle consumption (`0F.15`/`18`/`1C`/`20`),
    time to refuel (`0F.24`), statistic current/average consumption (`0F.2A`/`2B`)
  - `BAP 11.11` — car clock (`hh:mm:ss`)
  - `BAP 0A.1F` — reverse steering trajectory
- **ch5** via `ipc5::subscribe()` ([common/ipc](../ipc/README.md)):
  - Emitted by `V850app.bin` v1341 (`0x08adde`): `GYRO` (`0x01`), `RIZ` (`0x02`, wheel 0),
    `REV` (`0x03`, wheel 0), `TEMPERATURE` (`0x0F`, two on-board sensors: ch0 ADC NTC, ch1
    digital sensor shared with `FB01.0D06`), `3DAcceleration` (`0x10`).
  - Parsed for completeness (supported by `ndr`, never emitted by `V850app.bin` v1341):
    `SpeedoPulse` (`0x0D`), `RevGear` (`0x0C`), `GearPosition` (`0x0E`), `OutsideTemp` (`0x08`),
    `BrakeLightESP` (`0x06`), `TractionBrake` (`0x07`), `STR_ANGLE` (`0x04`),
    `RainSens` (`0x09`), `Wiper` (`0x0A`).

GPS (`SENSOR_LOCATION`) stays in `src/common/cargps/`.

## Usage

```cpp
vehicle::start();

if (auto night = vehicle::night_mode()) { /* true = headlights on */ }
if (auto rev = vehicle::in_reverse(); rev.value_or(false)) { /* reversing */ }
if (auto c = vehicle::avg_consumption(); c && !c->overflow) {
    printf("%.2f %s\n", c->value, vehicle::unit_name(c->unit));
}
if (auto t = vehicle::unit_temp_c()) { /* internal unit temp in C */ }

// Or take one consistent snapshot and call the same getters on it:
vehicle::State s = vehicle::snapshot();
if (auto spd = s.speed_kmh()) { ... }

vehicle::stop();
```

## Files

- `signals.h` / `signals.cpp` — pure `vehicle::State` and `vehicle::Tracker`.
- `vehicle.h` / `vehicle.cpp` — live `ipc4`/`ipc5` subscriptions, thread-safe `snapshot()`, and change callbacks.
- `tests/test_vehicle.cpp` — host unit tests (ASan/UBSan).

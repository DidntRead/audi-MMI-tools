# common/vehicle

Shared, read-only vehicle data library for the MMI 3G+ (`VEHICLE` group in
`src/common/common.mk`). Decodes vehicle signals from `/dev/ipc/ch4` and
`/dev/ipc/ch5` based on [docs/vehicle-data.md](../../../docs/vehicle-data.md).

## Sources

- **ch4** via `camera::subscribe_ch4()` (reuses `common/camera`'s
  `ipc4::Splitter` and gap guard; callers should call `camera::start()`):
  - `DA01.0C0D` — night mode / illumination level (HMI `externLightActive`)
  - `DA01.0C10` — driving state (speed at threshold crossings, moving/standstill, >3 / >15 km/h, direction)
  - `DA01.0C0E` — engine running, blower level, reverse (`AudioParkingSystemActive`)
  - `DA01.0C0A` — clamp / energy state
  - `DD01.0405` — cluster distance pulse counter
  - `FB01.0D06` — internal MMI unit temperature (`raw - 100` °C `[confirmed]`)
  - `BAP 11.11` — car clock (`hh:mm:ss`)
  - `BAP 0A.1F` — reverse steering trajectory
- **ch5** via `ipc_subscribe(5)` (never opens `/dev/ipc/ch5` directly):
  - Emitted by `V850app.bin` v1341 (`0x08adde`): `GYRO` (`0x01`), `RIZ` (`0x02`, wheel 0),
    `REV` (`0x03`, wheel 0), `TEMPERATURE` (`0x0F`, two on-board sensors: ch0 ADC NTC, ch1
    digital sensor shared with `FB01.0D06`), `3DAcceleration` (`0x10`).
  - Parsed for completeness (supported by `ndr`, never emitted by `V850app.bin` v1341):
    `SpeedoPulse` (`0x0D`), `RevGear` (`0x0C`), `GearPosition` (`0x0E`), `OutsideTemp` (`0x08`),
    `BrakeLightESP` (`0x06`), `TractionBrake` (`0x07`), `STR_ANGLE` (`0x04`),
    `RainSens` (`0x09`), `Wiper` (`0x0A`).

GPS (`SENSOR_LOCATION`) stays in `src/common/cargps/`.

## Files

- `ch5.h` / `ch5.cpp` — pure ch5 record stream splitter and tag table.
- `signals.h` / `signals.cpp` — pure `vehicle::State` and `vehicle::Tracker`.
- `vehicle.h` / `vehicle.cpp` — live subscriptions, thread-safe `snapshot()`, and change callbacks.
- `tests/test_vehicle.cpp` — host unit tests (ASan/UBSan).

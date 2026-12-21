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
  - `RIZ` (`0x02`), `SpeedoPulse` (`0x0D`) — wheel / speedo pulse counters
  - `REV` (`0x03`), `RevGear` (`0x0C`), `GearPosition` (`0x0E`) — wheel direction and gear
  - `TEMPERATURE` (`0x0F`), `OutsideTemp` (`0x08`) — internal MMI temperatures (`0x0F` `[confirmed]`), `OutsideTemp` (`0x08`, not seen on car)
  - `BrakeLightESP` (`0x06`), `TractionBrake` (`0x07`), `STR_ANGLE` (`0x04`),
    `RainSens` (`0x09`), `Wiper` (`0x0A`) — raw bytes for validation
  - `GYRO` (`0x01`), `3DAcceleration` (`0x10`) — internal IMU samples

GPS (`SENSOR_LOCATION`) stays in `src/common/cargps/`.

## Files

- `ch5.h` / `ch5.cpp` — pure ch5 record stream splitter and tag table.
- `signals.h` / `signals.cpp` — pure `vehicle::State` and `vehicle::Tracker`.
- `vehicle.h` / `vehicle.cpp` — live subscriptions, thread-safe `snapshot()`, and change callbacks.
- `tests/test_vehicle.cpp` — host unit tests (ASan/UBSan).

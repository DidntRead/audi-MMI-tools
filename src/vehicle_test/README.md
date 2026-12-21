# vehicle_test

Read-only validation app for [common/vehicle](../common/vehicle/README.md) and
[common/cargps](../common/cargps/cargps.h). Displays live vehicle signals on the
MMI screen and logs transitions and knob-click marks to `var/vehicle_test.log`.

## What it shows

- **Oil temperature** (`FB01.0D06`, `raw - 40` °C and raw hex) for comparison
  against the instrument cluster's oil temperature gauge.
- **Night mode / lights** (`DA01.0C0D` illumination %, alongside GPS sun day/night).
- **Driving status & speed** (`DA01.0C10` speed, moving/standstill, >3 / >15 km/h
  thresholds, Android Auto `DrivingStatus`, ch5 `RIZ` wheel counters, `SpeedoPulse`,
  `DD01.0405` distance counter, and GPS speed).
- **Gear / reverse** (combined reverse flag + per-source `0C10`, `0C0E`, ch5 `REV`,
  `RevGear`, `GearPosition` raw).
- **Environment & body** (ch5 `TEMPERATURE` outside & internal °C, `OutsideTemp`,
  `RainSens`, `Wiper`, `BrakeLightESP`, `TractionBrake`, `STR_ANGLE`, reverse
  steering trajectory `BAP 0A.1F`, engine/blower/clamp, car clock `BAP 11.11`, IMU).
- **Channel health** (ch4/ch5 state, counts, gaps/skipped, ch5 tags seen).

## Controls and safety

- **Read-only**: writes nothing to any IPC channel or device.
- **Rear camera**: hides the screen immediately when `camera::active()` is true
  and redraws only after `camera::clear()`.
- **Main knob click**: logs a `MARK #N` line with the current snapshot.
- **Exit**: pull the SD card (or wait for the timeout; default 3600 s).

## Usage

```sh
vehicle_test <sd_path> [seconds]
```

## State

Built and host-tested (`tests/test_vehicle.cpp`); not yet run on the car.

# vehicle_test

Read-only validation app for [common/vehicle](../common/vehicle/README.md) and
[common/cargps](../common/cargps/cargps.h). Displays live vehicle signals on the
MMI screen and logs transitions and main-knob press marks to `var/vehicle_test.log`.

## What it shows

- **Unit temperature** (`FB01.0D06`, `raw - 100` °C and raw hex).
- **Night mode / lights** (`DA01.0C0D` illumination %, alongside GPS sun day/night).
- **Driving status & speed** (`DA01.0C10` speed, moving/standstill, >3 / >15 km/h
  thresholds, Android Auto `DrivingStatus`, ch5 `RIZ` wheel counters, `SpeedoPulse`,
  `DD01.0405` distance counter, and GPS speed).
- **Gear / reverse** (combined reverse flag + per-source `0C10`, `0C0E`, ch5 `REV`,
  `RevGear`, `GearPosition` raw).
- **Fuel, range, consumption, and odometer** (`DA01.0C11` tank warning/status,
  `BAP 0F.27` tank level %, `0F.16` range, `0F.17` odometer, `0F.15`/`18`/`1C`/`20`
  consumption, `0F.24` time to refuel, `0F.2A`/`2B` statistic consumption, and all
  observed `0F.*` FIDs).
- **Environment & body** (ch5 `TEMPERATURE` ch1/ch0 internal °C, reverse steering
  trajectory `BAP 0A.1F`, engine/blower/clamp, car clock `BAP 11.11`, IMU, plus a
  compact row for any unemitted ch5 tags).
- **Channel health** (ch4/ch5 state, counts, gaps/skipped, ch5 tags seen).

## Controls and safety

- **Read-only**: writes nothing to any IPC channel or device.
- **Rear camera**: hides the screen immediately when `camera::active()` is true
  and redraws only after `camera::clear()`.
- **Main knob press**: logs a `MARK #N` line with the current snapshot.
- **Exit**: pull the SD card (or wait for the timeout; default 3600 s).

## Usage

```sh
vehicle_test <sd_path> [seconds]
```

## State

Run on the car (~18 min drive, 0–68 km/h, reversing, wipers, P/N/D, parking brake)
`[confirmed]`:

- **`FB01.0D06` is NOT engine oil temperature, and `ch5 TEMPERATURE` ch1 is NOT outside temperature.**
  Both track the same internal MMI unit temperature warming up linearly (`ch5 ch1` 15.8 → 32.7 °C
  while `FB01.0D06` stepped `0x74` → `0x85`, i.e., `raw - 100` °C, in lockstep with every integer °C
  of `ch5 ch1`), independent of real outside temperature (9 → 11.5 °C) and real engine oil
  temperature (<60 → 61 → <60 → 73 °C).
- **Only 5 tags appear on `/dev/ipc/ch5`** (`0x0001800e`: `GYRO`, `RIZ`, `REV`, `TEMPERATURE`,
  `3DAcceleration`). `STR_ANGLE`, `BrakeLightESP`, `TractionBrake`, `OutsideTemp`, `RainSens`,
  `Wiper`, `RevGear`, `SpeedoPulse`, and `GearPosition` never appeared while driving.
- **Night mode (`DA01.0C0D`)** switched cleanly (`DAY 0%` ↔ `NIGHT 97%`) with no false flips.
- **Rear camera hiding** worked: `BAP 0B.1A` hid the screen ~1.4 s before `VCAP 0`, and restored it
  ~1.2 s after `VCAP 0` freed.
- **Reverse gear precedence**: `DA01.0C0E` stayed `rev` continuously while in reverse, whereas
  `ch5 REV` (wheel rotation direction) stayed `fwd` while stationary; `common/vehicle` now prioritizes
  `0C0E`/`0C10` over `ch5 REV`.
- **Driving state (`DA01.0C10`)**: `moving`/`standstill` tracked reliably; `byte 5` flipped around
  1.0–1.9 km/h up / 0.5–0.9 km/h down, and `byte 4` around 15.1–16.8 km/h up / 4.0–4.7 km/h down.
- **Channels**: 4,878 ch4 telegrams and 35,237 ch5 records parsed with zero gaps or skipped bytes.
- **Board Computer (`BAP 0F`)**: only `0F.2A` (current statistic avg consumption) and `0F.2B`
  (periodic 300 s statistic avg consumption) broadcast passively on ch4 (`0F.15`–`0F.27` and
  `DA01.0C11` were not emitted during a 20-minute drive). Both use `0.01` units (`val / 100`,
  `0xfffd` = `>max` overflow) with unit byte `1` = `l/100km`, `2` = `km/l`, `3` = `mpg`
  (confirmed in `MMI3GApplication` `0x0837c652` and `lsd.jxe` `CombiProcessor`).

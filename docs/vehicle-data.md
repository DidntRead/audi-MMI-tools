# Vehicle data: what the MMI 3G+ reads from the car's CAN buses

Can the head unit (P1001, board rev 51) read data from the car, and how
could an app of ours get at it? This covers the path from the car's buses
through the I/O controller to the SH4, the two streams that carry car data,
what our car actually sent, and the read paths open to an app.

Every claim is labelled:

- **[confirmed]**: read from the P1001 rev 51 binaries (address given) or
  seen in data captured on the car (capture given).
- **[inferred]**: follows from confirmed facts, not exercised.
- **[unverified]** / **[unknown]**: an assumption, or not found yet.

Addresses are virtual addresses in the binary named. The Ghidra dumps are
in `third_party/decomp/P1001_rev51/` (`ndr.c`, `MMI3GApplication.c`);
`vehicle_data.recovered.c` there is a hand-cleaned version of every
function this document relies on.

---

## 1. Summary

```
 car buses (Antrieb, Komfort, Dashboard, Infotainment, Fahrwerk, Extended)
      │  CAN
      ▼
 car gateway J533 (MOST FBlock 0x31 "GATW") ── bridges a fixed subset onto MOST
      │  MOST optical ring (0x0E01..0x0E3D, BAP 0x0EA0..0x0EC4)
      ▼
 IOC: Renesas V850, V850app.bin v1341 (no CAN driver; base 0x00010040)
      │  FPGA link (PCI 10EE:9411, window 0xB0000)
      ▼
 dev-ipc ─► /dev/ipc/ch2 … ch11
      │
      ├─ ch5 ─► ndr ─► NavCore (dead reckoning)            ← 5 tags only
      │          └─► /dev/ndr/{name,id}/…, /dev/navi        (GYRO, RIZ, REV, TEMP, 3DAccel)
      │
      ├─ ch3 + ch4 ─► MMI3GApplication MOST subsystem      ← DA01, DD01, FB01, BAP (D801)
      │                (IPCD, CHBIpcProtocol)                 (frames, 0xFADE)
      ├─ ch2 ─► on/off, power (docs/power-onoff.md)
      └─ ch8 ─► knobs and buttons (src/common/buttons/README.md)
```

- **Yes, the MMI reads car data, but never raw CAN frames.** There is no
  CAN driver or CAN socket on the QNX side [confirmed: no `dev-can*` or
  CAN library in ifs-root, none in the sysinfo dump's device listing, §2],
  and `V850app.bin` v1341 has **no CAN controller driver either** [confirmed:
  zero AFCAN SFR accesses in `V850app.bin`; car signals arrive over MOST
  from the car's J533 gateway FBlock `0x31` in `0x08875a` and `0x088b2e`].
- **Driving signals on `/dev/ipc/ch5`** arrive as small tagged records,
  but `V850app.bin` v1341 **only emits 5 tags** (`GYRO`, `RIZ` wheel 0,
  `REV` wheel 0, `TEMPERATURE` with two on-board sensors, and
  `3DAcceleration`) [confirmed: `0x08adde`, `0x08ae6a`, and car test §3.3].
  The other 14 tags in `ndr` (`STR_ANGLE`, `BrakeLightESP`, `OutsideTemp`,
  `Wiper`, `SpeedoPulse`, `GearPosition`, etc.) are never emitted by this
  IOC firmware.
- **A shell `cat` of ch5 works.** sysinfo_dump.sh read 1,364 bytes in 3 s;
  they parse with no bytes left over [confirmed, §3.3].
- **Car functions (`DA01`, `DD01`, `FB01`, and BAP `D801`) come through
  MMI3GApplication's MOST layer on ch3/ch4** [confirmed, §5].
- **Arbitrary CAN messages are not reachable even by modifying the IOC
  firmware**, because the IOC only sees what the car's J533 gateway
  publishes onto the MOST ring (`0x0E01..0x0E3D` and 32 BAP channels
  `0x0EA0..0x0EC4`) [confirmed: `V850app.bin` `0x08875a`, `0x031190`].

## 2. The hardware path

| Piece | What | Source |
|---|---|---|
| IOC | Renesas V850, firmware `MuIOC/Main/51/default/V850app.bin` (589,760 B, version 1341, build string `AUDI-3G-9411-C0-Version:-T01`) plus bootloader `V850bolo.bin` | `metainfo2.txt` `[MuIOC\Main\51\default\Application]` [confirmed] |
| Bus names in the IOC | `Antrieb`, `Komfort`, `Dashboard`, `Infotainment`, `Fahrwerk`, `Extended` | strings in `V850app.bin` [confirmed] |
| Link | `/usr/bin/dev-ipc -I38 -c10 -A0xB0000 -V10EE -D9411 -vvv`: the FPGA (PCI vendor 0x10EE, device 0x9411), 10 channels | running unit, `processes.txt` [confirmed] |
| Nodes | `/dev/ipc/ch2` … `ch11`, `debug`, `onoff`, `watchdog`; `/dev/ipc/ioc/ch5 → /dev/ipc/ch5` (made by `lnAll -f -Ps`) | `ls` in the sysinfo dump; `etc/mmi3g-srv-starter.cfg` [confirmed] |

MMI3GApplication knows the sleep state of each bus separately
(`[Car][Clock] Direkt mCANBusActivity.AntriebSleep = %d`, and the same for
the other five) [confirmed: strings]. In `V850app.bin` v1341 (loaded at
`0x00010040`), those bus names (`Komfort`, `Dashboard`, `Antrieb`,
`Infotainment`, `Extended`, `Flexray`, `Fahrwerk`, `Clamp15` at `0x013d0c`)
are only logging strings (`0x093272`, `"%s on bus %s"` at `0x013b2c`) for
BAP/gateway bus status reported by the car's J533 gateway over MOST
(`0x0E30` → `DA01.0C35`) [confirmed]. The IOC has no CAN driver; all car
data arrives over the MOST optical ring [confirmed].

### 2.1 Who uses which channel

From the firmware's strings, the open files of the running unit
(`pidin_fd.txt`, which stops before MMI3GApplication), and the IOC's
11-channel IPC table (`V850app.bin` `0x0177c8` copied to `0x00224730` by
`0x071ac4`, opened in `0x071002`):

| Channel | Users | Content |
|---|---|---|
| ch1 | IOC watchdog (`0x05930c`) | internal watchdog [confirmed: `0x0177c8`] |
| ch2 | MMI3GApplication (`COnOffIPC`), MMI3GMisc; IOC `0x05934a`/`0x059a0a` | 20-byte power state frames, docs/power-onoff.md §4 [confirmed] |
| ch3 | MMI3GApplication `IPCD::init` (0x08803f60); IOC `0x071264`/`0x0717b2` | MOST subsystem control channel [confirmed] |
| ch4 | MMI3GApplication `CHBIpcProtocol` (0x08806aa4); IOC `0x07d386` | MOST subsystem message channel: `DA01`, `DD01`, `FB01`, `F601`, BAP `D801` [confirmed, §5] |
| ch5 | `ndr` reads (fd 9, `r-`), NavCore holds it write-only (fd 12, `-w`); IOC `0x08ae6a` TX / `0x08b87c` RX | **both directions.** In: 5 dead-reckoning tags (`GYRO`, `RIZ`, `REV`, `TEMPERATURE`, `3DAcceleration`) [confirmed, §3]. Out: NavCore's ADAS data, the map's predicted route (`AdasSpeedLimits`, `AdasPsdStatisticsWriter`, "ADAS-IPC: MUTE!" next to `/dev/ipc/ch5` in NavCore's strings) for the car's control units [inferred: strings]. Our apps must never write it. |
| ch6 | MMI3GMisc (`CHBJobDU`, thread `SwdlIpcDUWorkerThread`); IOC `0x05645e` | software download: KWP diagnostic jobs to a download unit [confirmed] |
| ch7 | MMI3GMisc (`CHBJobIOCBase`, `CHBJobIOCErase`); IOC `0x072122` | software download: erasing and flashing the IOC over KWP [confirmed] |
| ch8 | MMI3GApplication, MMI3GMedia, ejecthandler; IOC `0x04bbd6`/`0x04c8ba` | knobs and buttons, src/common/buttons/README.md [confirmed] |
| ch9 | MMI3GApplication (`CIOControllerPresCtrl`, thread `IOControllerIPCThread`); IOC `0x044828`/`0x04487e` | 8-byte IOC control requests/results (not vehicle telemetry) [confirmed: `0x04487e`] |
| ch10 | MMI3GMisc (`CKeyboardIPC`, `CSWDLKeyboardClient`); IOC `0x04c814`/`0x04e056` | software download for the control panel ("SWDLKeybd": keep-alive, progress bar, critical unlock) [confirmed] |
| ch11 | dev-irc; IOC `0x08b56e` | 11-byte relay of MOST gateway `0x0E33` and `0x0E34` (`0x088b2e`, `0x08a9f8`) [confirmed] |

During the 3 s capture, ch2, ch4 and ch5 delivered data; the other channels
gave nothing (no button was pressed, so ch8 was quiet too).

### 2.2 Several readers on one channel

dev-ipc gives **every reader its own copy** of each incoming message
[confirmed in code: dev-ipc rev `51`]:

- Each channel has a receive queue of 32 messages of up to 256 bytes,
  with room for 20 readers (`sub_8047D60(20, 0x100, 32)`, called per
  channel from `0x80485c0`).
- Every reader has its own cursor (12-byte slots at queue+0x18).
  `sub_80481A0` peeks at reader N's next message, and `sub_8048220`
  advances only reader N's cursor after `MsgReply` (`0x8049d20`,
  "resmgrSendReadReply"). Our `read()` takes nothing away from
  MMI3GApplication, ndr or anyone else.
- The free space of the queue is the **minimum over all open readers**
  (`sub_80482A0`). A reader that keeps the channel open but stops reading
  fills the queue after 32 messages, and then new messages are lost for
  every reader ("queueGetWritePtrExt:queueGetFreeElements = 0",
  `0x8048360`) [inferred: the writer's side of the full queue is not
  traced further]. **An app must read continuously, or close the channel.**
- Opening and closing a channel changes its client count ("Client count
  changed (ch:%u, old:%u, new:%u)", `0x8049020`).

## 3. ch5: the vehicle-signal stream

### 3.1 Record format

`ndr` opens `/dev/ipc/ioc/ch5` and hands each record to
`CProcessCh5::interpretBuffer` (`ndr` 0x08063208), a switch on the tag
[confirmed]:

```
 tag u8 | subtag u8 | len u16 LE | payload[len] | ts u16 LE
```

`ts` is the IOC's millisecond clock and wraps at 65536. ndr logs "RIZ:
JITTER IOC" when two wheel samples are not 60–150 ms apart [confirmed,
0x08061268].

### 3.2 Tags

| Tag | Handler (ndr) | Len | Payload | Where it comes from |
|---|---|---|---|---|
| 0x01 | GYRO 0x08061564 | 6 | gyro sample | the unit's own gyro (`sensor/Gyro/InternalGyro`) [inferred] |
| 0x02 | RIZ 0x08061268 | 1–8 | 4 × u16 wheel pulse counters. **subtag = bitmask of valid wheels** | car (wheel speed sensors) [inferred] |
| 0x03 | REV 0x08061f5c | 1–4 | 1 byte per wheel, same mask. **1 = forwards, 2 = backwards** (hfs handler 0x0805fa20 sets ReverseGear = byte0 == 2) | car [inferred] |
| 0x04 | STR_ANGLE 0x0806113c | 3 | steering angle | car |
| 0x05 | ExternalGYRO 0x08061828 | 8 | yaw rate from a car ECU | car |
| 0x06 | BrakeLightESP 0x08061e2c | 2 | brake light / ESP | car |
| 0x07 | TractionBrake 0x08061c98 | 1 | | car |
| 0x08 | OutsideTemp 0x08061064 | 1 | outside temperature | car |
| 0x09 | RainSens 0x0806244c | 1 | rain sensor | car |
| 0x0a | Wiper 0x080622e0 | 1 | wiper state | car |
| 0x0b | CURVETRONIC 0x08062210 | 1 | | car |
| 0x0c | RevGear 0x08061b6c | 1 | reverse gear state | car |
| 0x0d | SpeedoPulse 0x08060ee4 | 2 | u16 speedometer pulse counter, copied into all four wheel counters | car, for models without per-wheel ticks [inferred] |
| 0x0e | GearPosition 0x08061a28 | 10 | byte 9 = gear | car |
| 0x0f | TEMPERATURE 0x08062c80 | 16 | 8 × s16. Channel 1 in 0.1 °C, valid if subtag bit 1 (hfs handler 0x0805f7ac: °C = (ch1 + 5) / 10) | [unknown] which sensors |
| 0x10 | 3DAcceleration 0x08062648 | 14 | 3-axis sample | the unit's own accelerometer (`Internal3Daccelerometer`) [inferred] |
| 0x11 | 3DAccelerationHr 0x08062564 | 80 | high-rate block | the unit's own accelerometer |
| 0xf0 | TIMEDATE 0x08063044 | 7 | time and date | car (cluster clock?) |
| 0xff | PROTOCOL 0x08062f18 | 4 | ch5 protocol version | IOC |

Handler names, lengths and log tags (`IGyro`, `RizW4`, `RevW4`, `StWhe`,
`EGyro`, `BrESP`, `TrBrk`, `Tempr`, `RSens`, `WipSt`, `Curve`, `TimeD`,
`PrVer`) are [confirmed]. Field meanings beyond what the table says are
not decoded yet.

### 3.3 What our car sent

`tools/ch5dump.py` on `third_party/system-info-dump/var/sysinfo/epoch-20261004_101449/ipc/ch5.bin`:

| Tag | Records | Period | Payload | Reading |
|---|---|---|---|---|
| GYRO | 19 | 160 ms | changing | |
| 3DAcceleration | 30 | 100 ms | changing | |
| RIZ, subtag 1 | 30 | 100 ms | `04 00 00 00 00 00 00 00` | only wheel 0 valid, counter 4, **not moving** |
| REV, subtag 1 | 5 | 600 ms | `01 00 00 00` | wheel 0 forwards: **not in reverse** |
| TEMPERATURE, subtag 3 | 3 | 900 ms | `ea 01 78 00` + zeros | ch0 = 490, ch1 = 120 → **12 °C** |

All 1,364 bytes parse [confirmed]. Over a full drive (0–68 km/h,
reversing, wipers, P/N/D, parking brake), **only these same 5 tags** ever
appeared on ch5 (`GYRO`, `RIZ`, `REV`, `TEMPERATURE`, `3DAcceleration`);
`STR_ANGLE`, `BrakeLightESP`, `TractionBrake`, `OutsideTemp`, `RainSens`,
`Wiper`, `RevGear`, `SpeedoPulse` and `GearPosition` never appeared
[confirmed: vehicle_test].

`V850app.bin` v1341 confirms why: `0x08adde` initializes **only these 5
record headers**, and `0x08ae6a` (the ch5 transmitter, driven from the
periodic loop in `0x044ad6`) has only 5 callers [confirmed]:

- `0x01 GYRO` (`0x08b0b4`, subtag `0`, 6 B): internal gyro (`0x08acca`).
- `0x02 RIZ` (`0x08b0e2`, subtag hardcoded `0x01`, 8 B): wheel 0 only;
  accumulates the 11-bit wrap-around pulse counter (`b0 | ((b1 & 7) << 8)`,
  wraps at `0x800`) from MOST gateway `0x0E05` (`0x08b304`).
- `0x03 REV` (`0x08b080`, subtag hardcoded `0x01`, 4 B): wheel 0 only,
  emitted every 6th RIZ sample; bit 5 of MOST `0x0E05` byte 1 (`+ 1` →
  `1` forwards, `2` backwards). Same source bit as `DA01.0C10` byte 2.
- `0x0f TEMPERATURE` (`0x08af2c`, subtag hardcoded `0x03`, 16 B): two
  **on-board internal head-unit sensors**, not outside air temperature:
  - **ch0** (`payload[0..1]`): on-board NTC thermistor on V850 ADC ch3
    (`0x08ac56` → `0x07f172(3)` → 256-byte LUT at `0x017ea0`, −55..+127 °C,
    × 10 for 0.1 °C).
  - **ch1** (`payload[2..3]`): on-board digital sensor (`0x05158c` →
    `0x0516c6`, 8.8 fixed-point °C + 100, converted `(raw * 10 >> 8) − 1000`
    for 0.1 °C). This is the **same sensor** whose integer byte is broadcast
    on `FB01.0D06` (offset −100 °C). On the car it rose linearly from 15.8
    to 32.7 °C over 18 min while outside air was 9–11.5 °C [confirmed].
- `0x10 3DAcceleration` (`0x08aef4`, subtag `0`, 14 B): internal 3-axis
  accelerometer (`0x08ac86`).

None of the other 14 tags in `ndr` exist in `V850app.bin` v1341 [confirmed].

## 4. ndr and its file tree

`/usr/bin/ndr -hfs=/etc/hfs.cfg -e=lvm -e=disChina` (running unit
[confirmed]) decodes ch5 and the GPS, and runs two servers:

- **`/dev/ndr/cmd`, `/dev/ndr/msq`, `/dev/ndr/notify`**: NavCore's
  interface (`CLibResMgr::ndrOpen/ndrRead/ndrWrite`, all via `devctl`,
  with a version check) [confirmed: NavCore strings]. The devctl codes are
  not decoded.
- **The hfs tree**: each line of `/etc/hfs.cfg` (`0x00021006
  sensor/ReverseGear` …) becomes a node under four resource managers
  [confirmed, "hfs configure" in ndr.c]:
  - `/dev/ndr/name/<path>`, also linked as `/dev/navi`
  - `/dev/ndr/id/<id>`
  - `/dev/ndr/debug/name/<path>`, `/dev/ndr/debug/id/<id>`

  `CIDNode::read` (0x080963c8) returns the node's current value from the
  read offset. With a flag set in the open control block it renders the
  bytes as hex text instead ("0123456789ABCDEF", 3 characters per byte)
  [confirmed]. The `debug/` trees are the hex ones: a 12-byte node reads
  as 36 characters there [confirmed: hello14]. Each node is a regular
  file (mode 0100555) whose size is its record length [confirmed:
  hello14]; `/dev/ndr/name/sensor` holds `Version`, `GPS`, `Temperature`,
  `ReverseGear`, `Accelerometer`, `WheelCounter` and `Gyro`.

The vehicle nodes in `hfs.cfg`, and the ch5 tags that fill them
(`CProcessCh5_hfs::interpretBuffer`, 0x0806071c) [confirmed]:

| Node | Id | Filled from |
|---|---|---|
| `sensor/Gyro/InternalGyro` | 0x00021000 | GYRO |
| `sensor/WheelCounter/AllWheels` | 0x00021005 | RIZ |
| `sensor/ReverseGear` | 0x00021006 | REV, RevGear, GearPosition |
| `sensor/Temperature` | 0x00021008 | TEMPERATURE |
| `sensor/Accelerometer/Internal3Daccelerometer` | 0x00021009 | 3DAcceleration |
| `sensor/GPS/…` | 0x0002100a–0x00021023 | GPS receiver, not CAN |

The ReverseGear value is an 8-byte record, `time u32, status u8, flags u8,
value u8, pad`. `value` is 1 when reversing, whichever tag set it
[confirmed for REV, 0x0805fa20]. Steering angle, brake, wipers, outside
temperature and speed pulses are decoded by ndr but **have no hfs node**.
They only reach NavCore's devctl interface.

### 4.1 Reading a node, and the GPS

How ndr answers a read [inferred: `read_name` 0x08094fca, `read_id`
0x080951da, both into `read_ID` 0x08094d64]:

- `read()` returns the node's bytes from the file offset and moves the
  offset on, so a second read returns nothing until `lseek(fd, 0, SEEK_SET)`
  (or a fresh `open`).
- `pread()` is refused: any read with an extra type (`_IO_XTYPE_OFFSET`)
  logs "read special type requested" and returns ENOSYS. hello11's
  `pread()` of `sensor/ReverseGear` got ENOSYS [confirmed: hello11.log],
  which fits.
- Without `O_NONBLOCK` a read waits for the node's next update ("blocking
  on %d", the reply comes later). With `O_NONBLOCK` it returns the current
  value.

**The GPS** [inferred: `mmi3g-srv-starter.cfg`, ndr's strings]: the u-blox
receiver on `/dev/ser2` is driven by `vdev-flexgps` (`-c/dev/ser2 -b9600
-C115200 -g/etc/g5_1.7.cfg`), which serves `/dev/flexgps`. ndr opens it ("GPS
Device opened"), converts the data to its 0x1b0-byte NormGpsData and
`CProcessGPS_hfs` (0x0805df58) writes one node per value, ids 0x0002100a to
0x00021023 in `/etc/hfs.cfg`: `Latitude`, `Longitude`, `Height`,
`Heading`, `Speed`, `Time`, `Date`, `Fix`, `HDOP`/`PDOP`/`VDOP`,
`AntennaState`, `SignalQuality`, `SatellitesUsed`/`Visible`,
`Horizontal`/`VerticalPositionError`, `AllGps`, `SatelliteInfo`,
`North`/`East`/`VerticalSpeed`, `LowLevel`.

**The GPS records** [confirmed: hello14, parked (the position checked
against the parking place, the DOPs against each other) and on a 2.5 min
drive at 20–85 km/h (speed and heading checked against the track of the
positions, 148 fixes)]. Every record
starts with a 6-byte header: a u32 timestamp in ms (ndr's clock) and a u16
status (0 with a fix). Then:

| Node | Bytes | Value after the header |
|---|---|---|
| `Latitude`, `Longitude` | 12 | 2 bytes padding, s32 in **1e-6°** |
| `Height` | 12 | 2 bytes padding, s32 in dm (2163 = 216.3 m) |
| `Speed` | 12 | 2 bytes padding, s32 in **0.01 km/h** (6249 = 62.49 km/h) |
| `Heading` | 8 | u16 in **0.1°**, clockwise from north (1067 = 106.7°); 0 while parked |
| `Time` | 12 | hour, minute, second as u8, **UTC**; 3 bytes padding |
| `Date` | 12 | u16 year, u8 month, u8 day; 2 bytes padding |
| `Fix` | 8 | u16, 3 = 3D |
| `HDOP`, `PDOP`, `VDOP` | 8 | u16 in tenths (1.5, 2.7, 2.2: PDOP² = HDOP² + VDOP²) |
| `AntennaState`, `SignalQuality` | 8 | u16 (1 and 4 with a fix) |
| `SatellitesUsed`, `SatellitesVisible` | 8 | u16 (7 and 12) |
| `Horizontal`/`VerticalPositionError` | 8 | u16 (2 and 2; unit not known) |
| `North`/`East`/`VerticalSpeed` | 8 | s16 in **cm/s**; `VerticalSpeed` is positive **downwards** (+80 while the height fell 8 dm a second). √(N² + E²) × 0.036 = `Speed` and atan2(E, N) = `Heading` within rounding on every fix |
| `AllGps` | 56 | u8 antenna, u8 quality, latitude, longitude, height, speed (s32 each), heading (u16), date (u16 + 2 × u8), time (3 × u8), u8 fix, HDOP, PDOP, VDOP, used, visible, horizontal and vertical error (u16 each), north, east, vertical speed (s16 each), 2 bytes zero |
| `SatelliteInfo` | 168 | up to 16 records of 10 bytes: u16 flags, u8 PRN, u8 SNR (dB), u16 elevation (°), u16 azimuth (°), s16 residual; 0x0d = used in the fix, 0x0c = tracked, 0x04 = visible only. The used ones add up to `SatellitesUsed`, all of them to `SatellitesVisible` |
| `LowLevel` | 48–218 | not decoded. Its status word is `0xcc00`, never 0, and byte 6 varies with the length (length = byte 6 + 22): raw receiver messages of several kinds [inferred] |

ndr rewrites every node once a second (`LowLevel` twice), with a new
timestamp even when the values stay the same, parked and driving alike.
Non-blocking reads from offset 0 never block (no read took over 3 s).
With 13–15 satellites in view the drive kept a 3D fix throughout (HDOP
0.7–1.1). What the nodes hold without reception (a tunnel) is still open
(§7).

Apps read the fix through `src/common/cargps` (`AllGps` every 250 ms).

This is the raw receiver position. NavCore's map-matched,
dead-reckoned position is not in these nodes: it leaves through
MMI3GNavigation's DSI service `SPHydraGoogle`
(`CSPHydraGoogleServer::onMatchedCarPositionUpdate`), which the Google
Earth app `gemmi_final` reads as a native DSI client [inferred: strings].

## 5. BAP and car functions: ch3 and ch4

MMI3GApplication's MOST subsystem talks to the IOC as if it were a MOST
network of logical devices:

- `IPCD::init` (0x08803f60) opens `/dev/ipc/ch3` as the control channel,
  waits up to 5 s for "external clients", then starts `CHBIpcProtocol`
  on channel 4 and sends a 9-byte start-up frame (`03 00`, timestamp u32,
  IPC version `01 03 00`) [confirmed].
- `CHBIpcProtocol::transmitTelegram` (0x08806908) prefixes each telegram
  with a running frame counter and a type byte. The receive thread checks
  the counter and a `0xFADE` end marker [confirmed: strings, code].
- The ch4 bytes captured on the car match this: `cnt u8 | 01 | len u16 |
  len−1 bytes | FA DE`, with counters 0xe6, 0xe7, 0xe8 … [confirmed:
  `ipc/ch4.bin`].
- BAP (the VAG protocol carried over CAN between control units) reaches
  the car code as a stream per control unit ("LSG"):
  `CBapCommDevCtrl::processStream` (0x081da084) reads `lsg u8`, then
  `{fid u8, len u16, payload}` repeatedly. fid 2 is the BAP config
  (major, minor) [confirmed]. Above it sit the `[Car]…` handlers: parking
  aid, rear camera (docs/rear-camera.md), climate (`CCarClimateExtCDEFHandler`),
  door locking, interior and exterior light, cluster settings
  (`BAP - sendSetLanguage`, `sendInspectionReset`, …). Each handler logs
  "LSG 0x%02x: CanBus is up/down!" [confirmed: strings].

### 5.1 Inside a ch4 telegram

Every telegram in the capture parses as one MOST-style message
[confirmed: all 13 telegrams of `ipc/ch4.bin`, no bytes left over;
parser `src/common/ipc/ipc4.h`]:

```
 00 | fblock u8 | inst u8 | fct u16 BE | op u16 LE | plen u16 LE | FF | payload[plen]
```

`op` was always `0x0C` (MOST's Status op type). The function blocks seen:

| fblock.inst / fct | Payload | Meaning |
|---|---|---|
| `D8 01` / `0x0500` | a BAP stream: `lsg u8`, then `{fid u8, len u16 LE, payload}` | the BAP carrier: what `CBapCommDevCtrl::processStream` parses [confirmed: the streams parse exactly] |
| `DA 01` / `0x0C0A` | 12 bytes | car service: ClampEnergyState (handler `FUN_083c2e40`) |
| `FB 01` / `0x0D06`, `0x0D11` | 1–2 bytes | probably a temperature (§5.3) |

Two BAP control units were talking during the capture: LSG 0x0F fid 0x2A
(a counter, `01 3d 23` → `01 bf 24` in 3 s) and **LSG 0x11 fid 0x11, the
car's clock** (`0a 0f 07`, `0a 0f 08`, `0a 0f 09`: hh mm ss, one per
second) [confirmed: capture].

MMI3GApplication's car-service controller (`CCarServicePresCtrl`) takes
fblock `DA 01` (group `0xDA01`, dispatch `FUN_083c5414` / `FUN_083c5588`)
and passes the values to the HMI through the `SPHCarService` DSI stub.
Its functions [confirmed: dispatch compares; stub slots matched to the
attribute name table at `0x864bcf4`, the order the stub's vtable uses]:

| fct | Handler | DSI attribute (stub vtable slot) |
|---|---|---|
| `0x0C0A` | ClampEnergyState `FUN_083c2e40` | SwitchOffState, BatteryChargeState, ClampSignal (`0x10`, `0x14`, `0x28`) |
| `0x0C0C` | ExteriorLight `FUN_083c2de8` | none (sets a "received" flag only) |
| **`0x0C0D`** | **InteriorLight `FUN_083c2d54`** | **externLightActive (`0x50`)** = record byte 0 != 0 (§5.2) |
| `0x0C0E` | SoundInfo_1 `FUN_083c3174` | Revolution, AudioParkingSystemActive (`0x3c`, `0x40`) |
| `0x0C11` | TankInfo `FUN_083c33ec` | `ATST_TankInfo`: `KBI_Tankwarnung` (byte 0), `KBI_FStatus_Tank` (byte 1) |
| `0x0C13` | trailer `FUN_083c2cb4` | TrailerHitched (`0x80`) |
| `0x0C36` | CrashIntensity `FUN_083c3374` | crashIntensity (`0x68`) |

### 5.2 The HMI's night map

The stock map switches between its day and night colours from **one bit
of car state: whether `DA 01` / `0x0C0D` byte 0 is non-zero**. There is no
clock, no light sensor of its own and no hysteresis in the HMI.

**The chain** [confirmed in code; Java read with `tools/j9rom.py` from
`lsd.jxe`, P1001 rev 51]:

1. MMI3GApplication, InteriorLight handler `FUN_083c2d54`: only for a
   valid status (an error status changes nothing), it reads the record's
   first element, an unsigned 8-bit number (getter `FUN_0809ecb8`,
   range-checked setter `FUN_0809ed04`), and sets the `SPHCarService`
   attribute `externLightActive` (stub slot `0x50`) to **`byte0 != 0`**.
2. Java `DSICarServiceListener.updateExternLightActive(Z, I)` →
   `navi.app.a.updateExternLightActive`: only when the validity int is 1,
   it calls `MapInterface.externLightActive(Z)`.
3. `MapInterface.externLightActive(Z)` logs
   `MapInterface#externLightActive(%1)` and calls the map context's
   `w(I)` with 1 or 0. The live context class (`navi.app.map.ab`, a
   `Context` subclass) stores the value in the static `Context.CI` and
   calls `switchMapAccordingToExternLight()` at once.
4. `Context.switchMapAccordingToExternLight()`: if the user setting
   (`Context.cI`, saved by `Context#setSetupDayNightView`) is **2 = Auto**,
   light 0 → day, light 1 → night. With Day (0) or Night (1) the light is
   ignored.
5. `Context.switchDayNight()` applies the setting: 0 → day, 1 → night,
   2 → step 4. It runs when the map starts (`ab.a()`) and when the
   setting changes (`ab.a(IZ)`), so the stored light state is used then
   too.
6. Day: `ag.b()` → `MVRequestControl#setDayView()` →
   `DSIMapViewerControl.setDayView()`, HMI model 283 = 0. Night: `ag.c()`
   → `setNightView()`, model 283 = 1. MMI3GNavigation then logs
   `updateDayNightView(%d)`. The renderer does the rest.

**What byte 0 is** [confirmed: the car logger's and hello11's ch4 logs]:
an illumination level in percent, non-zero only while the lights are on;
byte 1 is a second percentage. The function is sent only when a value
changes, never repeated.

| Situation | `0x0C0D` (byte 0 byte 1) |
|---|---|
| Daytime drive, lights off | not sent at all for 1 h 50 min, except: |
| Daytime, a dip of ~8 s while driving | `49 64` → `31 64` → `3d 64` (one step every 0.1–0.6 s, down then up), then `00 64`. The ramp fits AUTO lights in a tunnel or underpass [inferred: nobody noted it], so the stock map went dark for ~8 s too |
| Headlights switched on / off by hand | `51 64`, `52 64` while on; `00` within ~1 s of off |
| Night drive, lights on throughout | `20 5a` (32 %, 90 %) |
| Engine off at night | `21 63`, `22 64`, `23 64`, `24 64` within ~15 s |

A step that changes the level only (`3e` → `3d`) is still non-zero, so
the map's state flips only on the 0 ↔ non-zero edges.

The display's own dimming is a separate attribute, `Brightness` (slot
`0x2c`). None of the `DA 01` handlers sets it (dispatch `0x83c5414`:
`0x0C0A`, `0x0C0C`, `0x0C0D`, `0x0C0E`, `0x0C10`, `0x0C11`, `0x0C12`,
`0x0C1D`, `0x0C36`; `D9 01`: `0x0531`, `0x0540`) [confirmed in code], so it
arrives another way; its source is not traced. The map does not use it.

### 5.3 Decoded ch4 functions

What the car sent on ch4 during town driving with two reversing
manoeuvres, read with a ch4 car logger that audi_stream_receiver used to carry
(removed; it is in git history). Payloads are the bytes after the `FF`
of §5.1; BAP payloads are `lsg.fid: payload`.

| Function | Rate | Meaning |
|---|---|---|
| **`DA01.0C10`** driving state, 11 bytes | only when a threshold, standstill, or direction changes | Built in `V850app.bin` `0x08a2a2` from MOST `0x0E06` (`0x089e90`) and `0x0E05` (`0x08b304`) [confirmed]. Bytes 0–1: **speed, u16 BE, 0.01 km/h** (snapshot at the trigger). Byte 2: **direction**, `01` forwards, `02` reverse (MOST `0x0E05` byte 1 bit 5, same bit as ch5 `REV`). Byte 3: `01` moving, `02` standstill (`0x0E06` byte 5 bit 2, forced to moving above 1.00 km/h). Bytes 4–10: **7 hysteresis speed thresholds** (`00` below, `02` above; `0x089c78` evaluates `(upper_kmh, hyst_kmh)` pairs loaded from IOC EEPROM record `0x2b` in `0x08a074`; byte 4 = slot 6, bytes 5–10 = slots 0–5), which causes asymmetric up/down trip speeds (e.g. byte 4 flips up ~15 km/h and down ~4–5 km/h) [confirmed]. |
| ↳ | | Not a continuous speedometer on ch4: `V850app.bin` stores live continuous speed in RAM (`gp - 0x77dc`, updated by `0x0E06` and readable by KWP query `0x0008` in `0x089a22`), but only pushes `DA01.0C10` on state transitions. For continuous speed without writing to IPC, use GPS (`common/cargps`) or differentiate ch5 `RIZ` wheel pulses. |
| `DA01.0C0E` sound info, 5 bytes | on change | Built from MOST `0x0E06` (`0x089e90`) [confirmed]. Byte 0: `0x0E06` byte 4 (cabin climate blower / acoustic level, not engine RPM). Bytes 1–2: **`0x0E06` bytes 2–3 carry engine RPM into the IOC, but `0x089e90` collapses it to boolean `(rpm != 0)`** (`01 00` running, `00 00` off) — exact RPM is discarded by the IOC [confirmed]. Byte 3: `01` → `02` **while in reverse** (`AudioParkingSystemActive`, `0x0E06` byte 6 bit 0/2) [confirmed: matches the camera to 0.1 s and stays `02` while stationary]. Byte 4: `0x0E06` byte 6 bit 1/3 (`01`/`02`). |
| `DA01.0C0A` clamp/energy, 12 bytes | on change / every 2 s | Built from MOST `0x0E03` + `0x0E04` (`0x08a2a2`, `0x087716`, `0x08875a`) [confirmed]. Bytes 0–3: clamp bits 0–3 (`01` off, `02` on; bytes 1–2 `02 02` → `01 01` at engine off). Bytes 4–8: energy management (`0x0E04` bytes 0–2: switch-off stage, battery charge state). Bytes 9–11: `0x0E03` bytes 3–4 nibbles. |
| `DA01.0C0C`, `0x0C0F` | — | Hardcoded zeros in `V850app.bin` `0x08a2a2` (1 B and 5 B) [confirmed]. |
| `DA01.0C11` TankInfo, 2 bytes | on change | `SPHCarService::ATST_TankInfo` (`MMI3GApplication` `0x083c33ec`, from MOST `0x0E05` byte 5 bits 0–1, enabled 5 s after Kl.15 in `V850app.bin` `0x08b02a`/`0x08b304`): byte 0 = **`KBI_Tankwarnung`** (`1` normal, `2` low-fuel warning), byte 1 = **`KBI_FStatus_Tank`** (`1` normal, `2` status/fault active) [confirmed]. |
| `DA01.0C12` oil level cyclic, 15 bytes | on change / at engine off | Unpacks MOST `0x0E31` bitfields (`0x08a2a2`, `0x08a80c`): oil level / warning / status flags, **not** oil temperature [confirmed]. |
| `DA01.0C13` trailer, 1 byte | on change | MOST `0x0E32` byte 0 bit 6 (`00`/`01`) [confirmed]. |
| `DA01.0C1D` VIN, 17 bytes | on request / change | 17-character VIN assembled from three 7-byte MOST `0x0E10` frames (`0x08988a`, `0x089830`) [confirmed]. |
| `DA01.0C35` bus sleep, 1 byte | on change | MOST `0x0E30` byte 0 bits 1–6 (CAN bus sleep/activity mask) [confirmed]. |
| `DA01.0C36` crash, 1 byte | on change | MOST `0x0E03` byte 4 bits 5–7 (`0x087716`) [confirmed]. |
| `DA01.0C3D`, 9 bytes | on change | `0x08` + 8 raw bytes from MOST `0x0E3D` (`0x08a2a2`) [confirmed]. |
| **`DD01.0405`** cluster, 2 bytes | ~1.2 s in town | byte 1 is a **counter that advances only while moving** (wraps at 0xFF), probably distance pulses [inferred: almost all telegrams came while moving]. Byte 0 is `08` (from `0x03da76` in `0x03973c`), with short bursts `06 05 04 07`. |
| `DD01.0333` cluster, 6 bytes | rare | byte 1 flips `00`/`01` every few seconds |
| **`FB01.0D06`**, 1 byte | +1 every 60–100 s | **internal MMI unit temperature, offset −100 °C** (`0x0410b6`/`0x05158c`: same on-board sensor as ch5 `TEMPERATURE` ch1; over-temp at `0xC2` = 94 °C, under-temp at `0x3C` = −40 °C; observed `0x74` → `0x85` = 16 → 33 °C in exact lockstep with ch5 `TEMPERATURE` ch1, independent of engine oil temp) [confirmed]; followed by `FB01.0D11` `00 04` (`0x041226`, 2 B) |
| **BAP `D801.0500`** (32 channels) | varies by LSG | IOC relays 32 MOST gateway BAP channels (`0x0EA0..0x0EC4`, table `0x031190`, `0x091906`). LSG names in `V850app.bin` `0x093088`: `0x02` AC, `0x03` Standheater, `0x04` Seatheater, `0x05` ACC, `0x06` DRC, `0x07` RDK, `0x08` Interior light, `0x09` Exterior light, `0x0A` OPS, `0x0B` Wiper/RVC, `0x0C`/`0x0E` Door locking, `0x0F` BC (board computer), `0x10` Seat, `0x11` Clock, `0x19` SIA [confirmed]. |
| **BAP `0A.1F`** (OPS), 6 bytes | ~20 Hz, only in reverse | `00 dd aaaa bbbb`: two u16 LE values that fall smoothly from ~11000 to ~530 as the wheel turns; `dd` `10` or `20`. Looks like the **steering trajectory** (turning radii in cm, side in `dd`) [inferred] |
| BAP `0A.12`, `0A.13`, `0A.15` (OPS) | at reverse on/off | parking aid on/off (`0A.15` `f1 01` → `11 01` on, `10 00` → `00 00` off; `0A.12/13` `ff ff ff ff 00 00` / `… ee ee`) |
| BAP `0B.16`, `0B.1A` (RVC/VPS) | at reverse on/off | camera session ([rear-camera.md §3.3](rear-camera.md)); `0B.16` also took `18` and `28` while reversing |
| BAP `09.11` (Ext light), `0C.10` (Door lock) | at low speed | both toggle around the 2–3 km/h crossings of `0C10`: `09.11` is `01` below ~3 km/h, `0C.10` is `01` when coming to a stop [inferred] |
| BAP `01.1C/1D/22/23`, `02.1C/1D/22/23` (AC / AC Slave) | on change | climate / seat-heating fields changing in lockstep (`04`–`06`, `02`–`04`) alongside `01.1B/21`, `02.1B/21` (`64 00`, `69 00`) and `01.16/17` |
| BAP `0F.*` (BC, DF 3.1 / 4.3) | varies | Board computer (`MMI3GApplication` `processStatusBordcomputer` @ `0x0837c652`, HMI `lsd.jxe` `CombiProcessor` / `HybridProcessor`) [confirmed]: `0F.15` instantaneous consumption (`u16 LE` `<= 0x0fff` in `0.1` units + `u8` unit `1`=l/100km, `2`=km/l, `3`=mpg, `4`=l/h), `0F.16` range (`u16 LE` `<= 0x3fff` + `u8` unit `1`=km/`2`=mi), `0F.17` odometer (`u32 LE` `<= 0x400000` + `u8` unit `1`/`2`), `0F.18`/`1C`/`20` ST/LT/cycle avg consumption (same `0.1` layout as `0F.15`), `0F.24` time to refuel (`u16 LE` `<= 0x3fff`), `0F.27` tank level (`u8` `0..100` %, invalid `>= 0x65`), **`0F.2A`** statistic current avg consumption (`u8` unit `1`=l/100km, `2`=km/l, `3`=mpg; `u16 LE` in **`0.01` units**; valid `<= 0xfff0`, `0xfffd` = overflow/`>max`; broadcast passively on the car), **`0F.2B`** statistic avg consumption (`u8` trip, `u8` val cnt, `u8` unit `1..3`, `u16 LE` in **`0.01` units**; broadcast passively every 300 s). On a 20-minute drive on this car, only `0F.2A` and `0F.2B` appeared on ch4 (`0F.15`–`0F.27` and `DA01.0C11` were not emitted passively) [confirmed]. |
| BAP `11.11` (Clock) | 1 s | car clock (`hh mm ss`, §5.1) |

MOST `0x0E24` (`Diagnose_01`: 20-bit odometer + date/time, unpacked in
`0x049ade`) also arrives at the IOC, but is only passed to internal IOC
fault-memory timestamping (`ERMS`, `0x044dae`) and is not forwarded on ch4
or ch5 [confirmed]. **Outside air temperature does not exist** anywhere in
`V850app.bin`, `MMI3GApplication`, or `lsd.jxe` (no MOST function, no BAP
handler, no DSI attribute) [confirmed]. Engine oil temperature, coolant
temperature, and exact engine RPM are likewise absent on ch4 and ch5
[confirmed].

## 6. What an app of ours can do

| Route | Gets | Effort | Risk |
|---|---|---|---|
| **A. `read()` `/dev/ndr/debug/name/sensor/…`** (or `/dev/navi/…`) | reverse gear, wheel counters, temperature, internal gyro/accel | a shell `cat`, or `open`/`read` in C | low; ndr serves several clients [inferred] |
| **B. `read()` `/dev/ipc/ch5`**, parsed as §3.1 | everything in §3.2 the car sends | small parser (`tools/ch5dump.py` shows it) | low: every reader gets a copy (§2.2). Only a reader that stops reading with the channel open would starve ndr, which would hurt the navigation's dead reckoning. |
| **C. NavCore's `/dev/ndr/cmd`/`notify` devctl** | everything ndr decodes, with change notifications | decode the devctl protocol from NavCore's `CLibResMgr` | low once decoded |
| **D. Java: DSI persistence** (`per 3` namespace) | values the IOC maps into per 3, e.g. battery voltage (`research/ARCHITECTURE.md`) | OSGi bundle, see `modules/per3-reader` | low |
| **E. ch4 / BAP** | car function states (doors, climate, parking aid) | decode the MOST telegrams first | high: MMI3GApplication owns the protocol (frame counters, acks), so a writer would break it. Reading is safe like ch5 (§2.2) |
| **F. Other CAN messages** (RPM, coolant, oil temp, …) | only what the J533 gateway puts on MOST (e.g. raw RPM in `0x0E06`, odometer in `0x0E24`, continuous speed in `0x0E06`) — NOT arbitrary CAN IDs | patch and reflash `V850app.bin` | very high: a bad IOC image can leave the unit without power control |

For read-only apps, `src/common/vehicle` combines routes B and E safely
(via `ipc4::subscribe()` and `ipc5::subscribe()` in `src/common/ipc`), and
`src/common/cargps` covers GPS via route A.

## 7. Open questions

- What the GPS nodes hold with no reception (§4.1, a tunnel), and the
  `LowLevel` messages.
- Whether a tunnel with AUTO lights is what gives the short daytime
  `0x0C0D` ramp (§5.2).
- Whether BAP `0F.15`–`0F.27` (tank level, range, odometer, inst/ST/LT
  consumption) are supported at all by this instrument cluster (only `0F.2A`
  and `0F.2B` appeared passively during a 20-minute drive).
- Scaling of `DD01.0405`'s distance counter and ch5 `RIZ` ticks per metre.

## 8. Sources

| What | Where |
|---|---|
| ndr dump, strings resolved | `third_party/decomp/P1001_rev51/ndr.c` (`ndr.raw.c` without the resolver pass) |
| Hand-cleaned reconstruction of the functions above | `third_party/decomp/P1001_rev51/vehicle_data.recovered.c` |
| ndr Ghidra project, log, binary copy | `third_party/decomp/P1001_rev51/work/ndr/` |
| MMI3GApplication: IPCD::init 0x08803f60, CHBIpcProtocol::init 0x08806aa4, transmitTelegram 0x08806908, "/dev/ipc/ch" 0x087e0fb4, BapCommDevCtrl::processStream 0x081da084 | `third_party/decomp/P1001_rev51/MMI3GApplication.c` |
| Captures: ch2, ch4, ch5 (3 s each), processes, open files | `third_party/system-info-dump/var/sysinfo/epoch-20261004_101449/` |
| ch5 decoder | `tools/ch5dump.py` |
| HMI Java (lsd.jxe J9 ROM image) disassembler: `python3 -I tools/j9rom.py <lsd.jxe> de/audi/tghu/navi/app/map/Context switchDayNight` | `tools/j9rom.py` |
| IOC firmware | `third_party/HN+R_EU_AU_P1001/MuIOC/Main/51/default/V850app.bin` |
| Earlier V850 / per 3 research (K0942) | repo root `research/ARCHITECTURE.md`, `research/IOACTIVE_V850_REFERENCE.md`, `research/PER3_READER.md` |

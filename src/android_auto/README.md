# android_auto

Android Auto head unit: a stock phone with Android Auto, plugged into the
car's USB port, connects and streams its projected screen, and the MMI
shows it: Android Auto's own 800×480 H.264, as it comes, through the DM642
with the unit's video path set for 800 in RAM
([docs/android-auto.md §4.1](../../docs/android-auto.md), "Native 800").
Before the video, and after it, the MMI shows a status page.

- **Run:** `android_auto <sd_path> [audio=0|1|sys|all] [mic=0|1] [video=800|off]
  [rect=full|inset|auto|whole] [sizein=0|1] [lowlat=0|1] [tff=0|1] [delay1=0|1]
  [touch=0|1] [hmi=0|1] [keys=aa|rect|off] [keys_log=0|1] [drive=auto|lhd|rhd]
  [tls=chacha|all] [ctrl=0|PORT] [frame_kb=N] [lead_ms=N] [fps=N] [gps=0|1]
  [night=auto|day|night]` — runs until the
  SD card is pulled or SIGTERM/INT/HUP.
  - `audio=`: by default Android Auto's guidance and system sounds are
    offered and play on the car's speakers (Car audio below). Media is not
    offered, so the phone plays music over Bluetooth. `sys` offers system
    sounds only, `all` also media (counted and dropped), `0` none.
  - `mic=`: the car's microphone for the phone (default 1). Tuning:
    `speech_conn=`, `speech_dev=`, `speech_gain=` (%), `prebuf=` (ms),
    `mic_card=`, `mic_chan=` (0-based), `mic_conn=`, `mic_gain=` (%).
  - `night=`: `auto` (default) follows Audi's map view while the HMI
    overlay is connected (its `NIGHT 0|1` line), else live vehicle
    headlights/interior light (`DA01.0C0D` via
    [common/vehicle](../common/vehicle/vehicle.h)), else GPS
    sunrise/sunset; `day` or `night` fixed.
  - `video=off`: the video is counted and dropped, nothing is patched.
  - `rect=`: io-media's picture rectangle at the start (default `inset`);
    the bottom-left softkey (in `keys=aa` mode, or the main knob in
    `keys=rect`) goes to the next one (full → inset → auto → whole).
    Destinations in [native800.h](../common/v800/native800.h).
  - `sizein=0`: the capture stays at 720 samples a line (default 800).
  - `lowlat=`: `1` (default) applies reversible P1001 DSP low-water and
    request-threshold RAM patches; `0` disables them.
  - `tff=`: `1` (default) patches H264BP `top_field_first` 0→1 for weave
    deinterlacing; `0` leaves it untouched.
  - `touch=`: `0` (default) omits the touchscreen from `InputSourceService`
    so Android Auto uses rotary focus-ring mode; `1` advertises a touchscreen.
  - `swipe=`: `1` (default) turns the touch pad's swipes on the AA screen
    (from aa_hmi) into D-pad up/down/left/right, one step per swipe; `0` off.
    `swipe_px=N` is the minimum horizontal travel in screen pixels (default
    120; vertical is 7/12 of it), `swipe_flip=x|y|xy` mirrors an axis.
  - `hmi=`: `1` runs `android_auto` headless for Phase 2 HMI integration
    (`aa_hmi.jar` owns the screen/displayables; `android_auto` skips
    displayable 40 and toggles VCAP 0 capture only when the HMI sends
    `SHOWN 1` and the rear camera is clear). `0` (default) is standalone
    Phase 1 mode.
  - `keys=`: `aa` (default) routes `buttons::Hub` knob/panel keys to Android
    Auto (bottom-left softkey cycles `rect=`); `rect` restores
    knob-cycles-rect; `off` disables the button listener.
  - `drive=`: `auto` (default) reads LHD/RHD dynamically from
    `MMI3GApplication` (falling back to LHD); `lhd` / `rhd` forces it.
  - `tls=`: `chacha` (default) offers only ChaCha20-Poly1305 ciphersuites
    (much faster than portable AES-GCM on SH-4A); `all` enables AES suites
    too.
  - `ctrl=`: loopback TCP control port (`127.0.0.1:37001` default; `0`
    disables).
  - `frame_kb=N`: every frame padded to N KB, bigger ones dropped
    (default 160).
  - `fps=N` (`video=off` only): video acks at most N per second (default 0
    = at once). With the video on, the stream paces the acks.
- **Needs** `clips/c13_h264_480.h264` (the switch video; `make sd` copies
  it) and `aa/headunit.crt` + `.key`.
- **Output:** `var/android_auto.log` (every protocol step; `stats:`, `pace:`,
  `cpu:` and `video:` every 10 s; `v800:` for every change to the unit),
  USB slog snapshots.
- **Build:**

  ```sh
  make sd                        # app + aa/headunit.crt, .key (+ aa_hmi.jar if built)
  make aa-hmi                    # build zero-flash P1001 Java overlay build/aa_hmi.jar
  make test                      # session against a fake phone + protobuf check
  make aa-host                   # desk test: the PC is the head unit (saves + plays the video)
  make aa-host AA_HOST_ARGS="--play --location 50.0614,19.9366"   # + a fixed head unit position
  ```

  `--location LAT,LON` offers a location sensor and sends that position once
  a second (`--location-for S`: only for the first S seconds, as in a
  tunnel). It tests whether Android Auto uses the head unit's position.

  The first build fetches mbedTLS 3.6.7 and aasdk's head unit certificate
  into `third_party/` (pinned SHA-256s).

## How it works

- **The unit set for 800** ([common/v800/native800.h](../common/v800/native800.h)),
  at start, before any phone: io-media's size check, ~5 s of a 720×480 video
  at 25 fps (io-media restarts its capture), the DSP's decoder, frame pool,
  NTSC table, and (when `lowlat=1` / `tff=1`) reversible P1001 C64x
  low-water/request-threshold cave and `top_field_first` patches. At the end
  all of it goes back in reverse order (hook branch unhooked before restoring
  the cave) and a 720 video plays 2 s more (not shown). Steps and checks:
  [docs/hw-vid-research.md §3](../../docs/hw-vid-research.md).
- **Video** ([native.cpp](native.cpp)): each codec config starts an
  `HwStream` (30 fps, frames padded to `frame_kb`, 2 ms `StreamServer` tick,
  `flush_eof()` on stop); frames that arrive while it is being made are kept
  and go in first, and the newest IDR is retained (`kLastIdrMaxAgeMs = 1000`)
  to seed fast restarts. 2 s after the graph plays, the
  capture records take 800 samples a line (`SIZE_IN`, held once a second);
  io-media's picture rectangle is set. While the rear camera is up the
  stream goes on behind it, with `SIZE_IN` back at 720 and io-media's fit
  at auto for the camera; 1 s after it the picture is taken back
  (`camera::Takeover`), then 800 and the rectangle again. The switch
  videos wait for the camera to go. A frame is acked only when the
  stream is at most 100 ms ahead of its clock. When a frame had to be
  dropped, the phone is asked for an IDR (video focus native, then
  projected).
- **Location:** the car's GPS fix (ndr's `AllGps` through
  [common/cargps](../common/cargps/cargps.h)) goes to Android Auto as its
  location sensor, once a second while the fix is valid; the phone's GPS
  is never used. `gps=0` offers no location.
- **Audi's windows over the video:** the AA screen runs in context
  `CONTEXT_DVD_VIDEO_ONLY` (48), which hides the whole HMI layer, and
  switches to `CONTEXT_HMI_DVD_VIDEO` (2), the HMI layer over the video, while
  one of Audi's windows is up. Climate and seats are popins
  (`ClimateProcessor` builds them on `HMIServicePopin`); the volume window
  is a partial popup (`ToneScreenBag1` builds a `PartialPopupWidget`), kept
  by each terminal's `PartialPopupManager`, not in the popin list [inferred:
  P1001 classes]. The screen used to watch the popins only, so the volume
  window stayed hidden. It now checks popins and the partial popup slots
  (`hasVisiblePopupInSlot` 0–2) when `FwHMI` reports a popin, in
  `showPartialPopups` / `hidePartialPopups`, and every 150 ms while
  connected (`aa-hmi.log`: `Audi window up (poll: popins false, partial
  popup true)`). Climate, seats and volume now show over the video
  [confirmed: the user saw them on the car]. The volume window had no
  background of its own and was hard to read over the video [confirmed:
  the user's observation]. Its background bitmaps (`PartialPopupWidget`'s
  `COMPOSITE_BG_*`) are drawn over Audi's dark screens. A dark grey box
  (`AndroidAutoPopups.visibleBounds`, the union of the visible popups'
  bounds) now sits behind it (`popup backdrop x,y w×h`). Built, not yet
  confirmed on the car.
- **Car audio** ([car_audio.h](car_audio.h), [pcm.h](pcm.h)): built, not
  yet confirmed on the car.
  - Guidance and system sounds (16 kHz mono) are resampled to 22050 Hz,
    mixed and written to io-audio's `navi` output (card 0, device 1), the
    one Audi's navigation prompts use [inferred: the firmware's `pss.cfg`
    and SSS `default.cfg`]. A piece starts after 300 ms of sound, or at the
    phone's STOP, so short clicks play too. Gaps are filled with silence.
    The device closes after 1 s without sound, so Audi's speech process
    gets it back between prompts.
  - Each piece asks for connection 117 (`NAVI_LOW_PRIO`, as Audi's
    navigation: silent during calls) and waits up to 1.5 s for it to start.
    The music keeps playing, lowered by the amplifier [unverified on this
    unit; mmi3g-endgame's finding]. `android_auto.log`: `speech: piece of
    … ms (… ms of sound), connection 117 started after … ms`.
  - The microphone: while the phone has it open, the capture device
    `MicINRefBTNad` (8 channels, 11025 Hz; card 1, then card 0) is read
    under connection 113 (SDS uplink). Channel index 5 (microphone 1) is
    resampled to 16 kHz and sent to the phone [unverified on this unit;
    MMI-3G-Plus-reloaded found sound only on voices 5 and 6].
    `mic: mean level per channel` after 2 s shows which channel carries the
    voice; `mic_chan=` picks another.
  - The connections are asked for through aa_hmi
    (`AndroidAutoAudio`, client 13 `CLIENT_TTS_CAR`, which nothing in
    Audi's software uses): `AM R|X <conn>` out, `AM START|FADED|STOP|PAUSE|
    ERROR` back. aa_hmi releases them when android_auto goes away.
    `aa-hmi.log`: `audio: request 117`, `audio: started 117`. Without
    aa_hmi the speech plays without a connection.
- **Night mode from Audi's map:** the map's own day/night decision is
  system model 283 (0 day, 1 night): `Context.switchDayNight` takes the
  map setup (0 day, 1 night, 2 automatic) and in automatic the car's light
  signal (`MapInterface.externLightActive`, from the car service's
  `updateExternLightActive`), and `Context.z` writes the result [inferred:
  P1001 `de.audi.tghu.navi.app.map.Context`]. The overlay reads the model
  every 2 s and sends `NIGHT 0|1` on a change and on each new connection
  (`aa-hmi.log`: `map view night -> NIGHT 1`; `android_auto.log`: `night:
  night (Audi's map, from the HMI)`). The light signal from `DA01.0C0D`
  comes only when the lights change: in one 91-min run it never came, in
  another it came after ~13 min [confirmed: car logs]. Built, not yet
  confirmed on the car.
- **Night mode & vehicle sensors:** `common/vehicle` supplies live
  headlights/interior light (`DA01.0C0D`, preferred over GPS sunrise/sunset
  from [common/cargps/sun.h](../common/cargps/sun.h)), `aa_driving_status`,
  and gear (sensor 8). GPS fallback uses NOAA's approximation (night from
  sunset + 15 min to sunrise − 15 min), checked every 10 s and sent on change.
- **Driver position** ([unit_cfg.h](unit_cfg.h)): `drive=auto` streams the
  on-disk `MMI3GApplication` ELF (~64 KB buffer) to locate
  `CCarServicePresCtrl::processEvent`'s steering globals (IOC key `0x100002`,
  not persisted on SH-4) and reads those 5 bytes read-only from
  `/proc/<pid>/as`; sets `ServiceDiscoveryResponse` field 6 and default RGI
  traffic side. Falls back to LHD if unavailable or unread.
- **Control socket** ([ctrl.h](ctrl.h)): loopback TCP server on
  `127.0.0.1:37001` speaking the `mmi3g-endgame` line protocol (`SESSION`,
  `VIDEO`, `NAV*` with `NavCache` dedup, `AAM*`, inbound `K P/R/T/M`, `SHOWN`,
  `QUIT`) with state replay on connect. On QNX 6.3.2 it loads `libsocket.so.2`
  via `dlopen`/`dlsym`.
- **USB:** the AOA host from audi_stream_receiver ([common/aoa_host.cpp](../common/aoa_host.cpp)),
  announcing itself as `Android` / `Android Auto`, so the phone starts Android Auto itself.
- **Frames** ([frame.h](frame.h)) and **session** ([session.cpp](session.cpp)):
  version 1.6 default → TLS 1.2 → service discovery (non-touch when
  `touch=0`, extended keycodes) → channels (input, sensors incl. driving
  status & gear, 800×480 H.264 video, guidance and system sound sinks,
  microphone source, Navigation Status
  ch 9 with [rgi.h](rgi.h) cluster arrow converter, Media Playback Status
  ch 10) → video focus → acks and pings. Key and rotary events come from
  `buttons::Hub` ([common/buttons](../common/buttons/hub.h)) or the control
  socket. Protobufs written by hand ([common/pb.h](../common/pb.h)) after
  aasdk's `.proto` files.
- **TLS** ([tls.cpp](tls.cpp)): mbedTLS client with aasdk's certificate.
  CTR-DRBG is seeded straight from `/dev/urandom` + cycle-counter jitter
  (the unit has no `/dev/random`; `mbedtls_entropy_func` fails with
  `-0x003c`). [utctime-offset.patch](../common/mbedtls/utctime-offset.patch)
  accepts the certificate's `-0700` dates.

## Phase 2: Zero-Flash Native HMI & Cluster (DIS) Integration

`make aa-hmi` builds `build/aa_hmi.jar` (Java 1.1/1.2 bytecode version `45.3`
for IBM J9 2.3 CDC/Foundation 1.0, compiled with ECJ 4.6.1 against P1001's
`lsd.jxe` and verified by `tools/verify_aa_hmi.py`).

- **Zero-flash deployment:** Stock P1001 `/lsd/lsd.sh` checks
  `/lsd/DSITracer.jar` and puts it ahead of `/lsd/lsd.jxe` on
  `-Xbootclasspath`. During testing, `sd/aa_hmi_test.sh <sd>` launches `j9`
  with `<sd>/aa/aa_hmi.jar:/lsd/lsd.jxe` without touching flash at all;
  rebooting restores stock HMI.
- **J9 runtime on the card:** ifs-root marks `/mnt/ifs-root/j9/bin/*`
  auto-unlink, so the launcher stages them from `<sd>/aa/j9/`.
  `tools/extract_j9.py <ifs-root> build/aa_j9` extracts them from the
  firmware, and `make sd` copies `build/aa_j9/` to `aa/j9/`. The IBM
  binaries stay out of git.
- **Restarting j9:** srv-starter starts `/lsd/lsd.sh` at `<Prio>9</Prio>`
  [confirmed: `etc/mmi3g-srv-starter.cfg` of K0942; all 100 entries are in
  partition `System`]. A process spawned at RR 9 also loads at RR 9, and
  `spawn()` returns only after the load. Once the stock HMI is killed,
  NavCore, ndr and MMI3GNavigation (stock prio 10) stay READY and the unit
  sits at 100 % CPU (5–8 % before) [confirmed: slog `CPU:` lines, pidin].
  Nothing at 9 runs then: the lsd script hung in `(Loading) 9r READY`, and a
  j9 spawned held and moved to 9 stayed one thread at `9r READY` with no
  cid 16 after 45 s [confirmed: pidin of card reinserts after both runs].
  At boot the same script finishes in ~2 s at 9.
  So the launcher runs the generated lsd script at its own priority; the
  script only records j9's argv and its exported variables
  (`/tmp/j9_aa.args`, `/tmp/j9_aa.env`; the unit has no `env`). The
  launcher spawns `/tmp/j9` with `SPAWN_HOLD` (stopped before its first
  instruction), sets its thread to RR 11 (above the prio-10 processes) and
  continues it. The HMI then comes up in ~4.5 s [confirmed]. Dropping j9's
  threads that inherited 11 (3 of 36: tids 1, 11, 22; j9 gives the others
  10–16 itself) back to 9 once cid 16 registered froze the HMI on
  "Initializing radio", input dead: tids 1 and 11 at `9r READY`, the CPU
  still at 100 % with NavCore at 10r READY [confirmed: pidin, slog]. So j9's
  first thread stays at 11 [confirmed: HMI up and usable, AA entered from
  the Main Menu tile].
- **CPU after the restart:** the unit stays at 100 % for as long as the
  restarted HMI runs, AA connected or not (5–8 % before the restart).
  `hbhogs` names io-pkt-v4-hc (~64 %) and EncodeStream (~20 %), both at
  10r, while android_auto itself is at 0 % [confirmed: slog `hbhogs` and
  `CPU:` lines over a 25 min run]. EncodeStream is the native client of
  the HMI's voice encoder (`erl/voiceencoder/SocketConnectorThread`, a
  server socket in j9) on `127.0.0.1:4444`: stock, the connection is
  ESTABLISHED; after the restart EncodeStream's end sits in CLOSE_WAIT
  (the killed j9 closed its side) while 4444 listens again, so EncodeStream
  never reconnects [confirmed: `netstat -an` and `pidin fds` before and
  after]. That it spins on the closed socket is [inferred: the CPU split].
  Its stock command line is `/bin/EncodeStream -inputfile
  /dev/shmem/sss/audiostream.pcm -outputfile /dev/shmem/sss/poi_name.amr
  -parallelencode` at 10r [confirmed: `pidin arg`]; what starts it (not
  srv-starter) is open. So once the new HMI is up and `*.4444` listens
  again, the launcher stops EncodeStream (SIGTERM, then SIGKILL), waits
  2 s in case its parent starts one, and otherwise starts it again with
  its arguments at RR 10 (held spawn, as j9). After the restart the
  connection is ESTABLISHED again with EncodeStream blocked in REPLY, and
  the unit drops from 100 % to 11–34 % with the restarted HMI running
  [confirmed: `aa_state_net.txt`, `pidin` and slog `CPU:` lines of one run].
  The new HMI opened 4444 after ~34 s in that run; in another the launcher
  gave up waiting at 37 s (one `netstat` takes ~1 s at 100 % CPU), so
  EncodeStream kept spinning and `hbhogs` showed io-pkt-v4-hc at 40–53 %
  and EncodeStream at 11–15 % [confirmed: launcher log, slog]. So the wait
  now runs in a copy of the launcher (`aa_hmi --encodestream <sd>`, started
  before the exec of android_auto, no zombie): `netstat` every 3 s for up
  to 3 min (`var/aa_hmi_encodestream.log`: `port 4444 listening after N ms
  (N polls); restarting EncodeStream`, `restarted as pid N`). The slog's
  `hbhogs:` lines (written by the unit when the load stays above 95 %)
  name the busy threads. A restart from an earlier build
  left the radio with only the AMI and CD sources [confirmed: car run], so
  check the sources after it. Patching EncodeStream's read loop
  in RAM instead does not work: a write through `/proc/<pid>/as` fails with
  EFAULT [confirmed: launcher log `patch at 0x0804239a failed: Server fault
  on msg pass`]. Built, not yet confirmed on the car.
- **Domains after the restart:** the new HMI requests MMI3GApplication's
  domains again. MMI3GApplication answers at once ("Internal domain state
  >= requested domain state") but, for SDS (10), Addressbook (4), Info (7),
  Gemmi (15), Communication (14) and PostStartup (13), never stops the
  domain startup timer, and 60 s later signals `DOMAIN_STATE_ERROR` for each
  [confirmed: slog `[CDomain] requested domain (N) timed out`]. The HMI
  keeps working through them [confirmed: 2 min in native screens after the
  restart].
- **Leaving AA from the phone:** `android_auto` answers `VIDEO_FOCUS_NATIVE`
  with `HIDE` on the control socket. It was sent without a newline
  (`ctrl::Server::send_line` writes verbatim), so the overlay's `readLine`
  never saw it: the HMI stayed on the AA screen with the phone's video
  stopped and every key still going to AA, which looked like a freeze
  [confirmed: android_auto logged the HIDE, aa-hmi.log never did, its reader
  thread logged the later EOF]. With `HIDE\n` the phone's exit returns to
  the native screen, and the tile opens AA again [confirmed: aa-hmi.log
  `HIDE (inScreen=true)`, `inScreen=false`, re-entry, twice]. A SIGQUIT to this j9 (`sd/run.sh` on a card reinsert after aa_hmi)
  wrote no javacore to `/tmp` or `/lsd`.
- **Main Menu entry:** the stock "Audi connect" tile (its servers are gone)
  opens Android Auto. `AndroidAutoMenuPatch` retargets the tile's buttons on
  screen 59 (`mainGroupsWizard`: event 1350, or 1206 with bitmap 9088) to
  `EV_MENU` (1093), which `AndroidAutoSystemSMM` sends to the AA screen.
  Until the phone's video arrives that screen shows a connect-a-phone page:
  "Connect a phone by USB to start" (BACK leaves while no session is up),
  then one line with the current connection step: "Step N of 7: <step>"
  (amber), or "<step> failed - replug the phone" (red).
  `LabelWidget.setText` only stores the text; it is drawn again only by
  the protected `updateText()` (called on connect), so the steps arrived
  but the line kept its first text [confirmed: seven `PROGRESS` lines in
  aa-hmi.log, the screen unchanged]. `AndroidAutoLabels.setText` calls
  both.
  `android_auto` sends them as `PROGRESS <done> <total> <failed> <text>`
  on the control socket whenever its step model (`done_steps`, the same as
  its own status screen) changes, and replays the last one when the overlay
  connects. The video replaces the page once it arrives. Built, not yet
  confirmed on the car. The screen's conditions grey the tile out while Audi connect is
  unavailable [confirmed: the tile showed greyed out]; the patch swaps the
  tile in those condition lists for a proxy that passes visibility through
  and keeps it enabled. The wizard reads tile labels from
  `AbstractScreenFactory.getText`, so an overlay of that class (and
  `FwHMI.getText`) shows the system module's text 7126, "Audi connect", as
  "Android Auto" [confirmed: the tile reads "Android Auto"]. The stock icon is a
  globe in `efs-system/lsd/images/HMISystemD4/`: 9088 normal (silver), 9089
  dimmed, 9090 highlight (blue), 69×65 PNGs [confirmed: K0942 efs-system via
  `tools/f3swalk.py`]. `ImageRoot=/lsd/images` makes FwHMI load them by
  path. The overlay's FwHMI serves those three ids from `aa_icons/<id>.png`
  in the jar instead (own artwork: a phone casting to a screen,
  `tools/icons/aa_tile.py`, rendered by `make aa-icons`), and falls back to
  the stock image when that fails [confirmed: all three states on the
  unit, `docs/img/aa-main-menu.png` shows the highlight].
  The tile is enabled and opens AA [confirmed: aa-hmi.log `main menu: 2
  Audi connect tile(s)`, then `inScreen=true` from the tile], and without a
  phone it shows the "Connect a phone" page [confirmed].

  ![Main Menu with the Android Auto tile and the overlay's own icon, 800×480 screen grab of an emulated unit](../../docs/img/aa-main-menu.png)

- **Controls (when an AA session is up):**
  - Outside the AA screen every key is handled by the stock HMI.
  - On the AA screen every hardkey goes to Android Auto: press and release
    are forwarded as they happen, and any popin is closed. Short
    steering-wheel `PTT` triggers Google Assistant (`kKeyMic`). Keys with no
    AA keycode in `ctrl::KeyMap` (e.g. `CAR`, long `PTT`) are swallowed.
  - The mute keys stay with the stock HMI, so mute works as usual: the
    volume knob's press (HMI keycode 16 `INC_VOL_ENTER`) and the steering
    wheel's roller presses (20 `INC_ROLLER_LEFT`, 21 `INC_ROLLER_RIGHT`).
    16 used to be sent as `kKeyTogglePlay` and 21 as `kKeyMic`, so the
    wheel's mute started Google Assistant [confirmed: the user's
    observation; `key 21` in `aa-hmi.log`]. `aa-hmi.log`: `key 16 -> native
    HMI (mute)`. Built, not yet confirmed on the car.
  - The one exception is `MENU`, HMI keycode 34 [confirmed: `key 34` in
    `aa-hmi.log`; stock `ApplicationManagerGUI` binds 34 to button 14, which
    fires event 107, and state 214 takes 107 to the Main Menu (state 175)]:
    a short press sends AA `HOME` on release, a press held 800 ms opens the
    native MMI menu. Keycode 8 (`KBD_FCC_SET`, `SM_EVENT_SETUP` 111) is the
    older SETUP key, handled the same. Short and long MENU work [confirmed].
    The other keys on the AA screen log as
    17 knob, 15 BACK, 1 RADIO, 2 MEDIA, 4 TEL, 5 NAV, 7 CAR, 9/10/11/12
    soft keys [confirmed: `key N` lines, one press each]; the overlay logs each
    key pressed there.
  - Knob turns and the joystick go to AA through `AndroidAutoScreen`. The
    volume knob's turn stays with the MMI.
  - The touch pad's mode follows the current screen: `ScreenWidget` sets
    `DSIKeyPanel.setRecognizerMode` to its desired mode, **RADIO (9) by
    default**, which shows the preset popup and sends keys 43–48 instead of
    positions [confirmed: `key 43`..`key 48` on the AA screen;
    `ScreenWidget.updateRecognizerMode`]. `AndroidAutoScreen` asks for
    MAP_PANNING (6). The pad's down / up arrive as `TouchEvent` 10904 /
    10905 (`touchPadPressed` / `touchPadReleased`), its moves as
    `MoveEvent` 10464 [inferred: `KbdHandlerDSI`, `IRootWindowImpl`].
  - The touch pad: `KbdHandlerDSI` posts its DSI key-panel touches and
    moves as touch-screen events (`TouchEvent` 10901/10902, `MoveEvent`
    10464, screen-scaled), which `IRootWindowImpl` and `KeyEventDistributor`
    hand to the current screen [inferred: decompiled P1001 classes]. On the
    AA screen with a session up, `AndroidAutoScreen` forwards them as
    `T D x y` / `T M x1 y1 x2 y2` / `T U x y`; `android_auto` (`swipe.h`)
    makes a stroke a D-pad press when its dominant axis covers 120 px
    across or 70 px down, at least 1.5× the other axis, within 1 s. Taps
    and drags do nothing. One log line per stroke (`touchpad: up (dx 4,
    dy -132, 9 moves, 310 ms)` or `ignored`). In MAP_PANNING mode the pad
    sends down, moves as segments and up, and the up's own point is ~32600
    (ignored) [confirmed: `touchpad: down (dx -22, dy 142, 4 moves, 280 ms,
    segments, down, up)`]. Swipes work in all four directions [confirmed].
  - Android Auto's own exit ("Return to Audi", `VIDEO_FOCUS_NATIVE`) sends
    `HIDE` and returns to the native HMI.
  - When `aa_hmi.jar` is connected on `127.0.0.1:37001`, `ch8` hardware
    button forwarding in `android_auto` automatically yields to avoid
    double-firing.
- **Instrument cluster (DIS) turn-by-turn:** `NAVSTATUS`, `NAVTURN` (RGI
  bytes), `NAVDIST`, `NAVDEST`, and `NAVROAD` drive P1001's
  `ClusterService` (both DDP2 models and KOMO), yielding whenever stock MMI
  route guidance is active.

## Results

**Works**
- Connects on the car (Redmi Note 8 Pro): all 7 channels open, TLS in ~300–370 ms.
- Android Auto's 800×480 on screen (native 800) at ~30 fps, lag median
  ~345 ms (MMI side). CPU: app 30–40 %, the unit ~80 %.
- The IDR request: the phone sends an IDR 0.7–1.0 s after it.
- 160 KB frames at 30 fps: io-media 0–1 frames behind; from ~3 min a
  catch-up every 30–70 s, not noticed. Every start has one (io-media
  starts reading late).
- The picture rectangle: `inset` (12,0–889,480) shows the whole picture
  across the panel; `full` loses a few columns at the left, `auto` and
  `whole` leave a black band at the right.
- The rear camera while the video runs: `SIZE_IN` 720 and auto fit for the
  camera, the picture taken back ~1 s after it; the camera looks normal.
- Night mode from the car's GPS time: Android Auto turns dark.
- The car's GPS as Android Auto's location: asked for, one a second
  (log: `aa: first location sent`, the `locations` count in `stats:`).

**Built, not yet on the car**
- Phase 1 port: DSP low-latency cave & `top_field_first` (`tff=1`) patches,
  2 ms `StreamServer` tick + `flush_eof()` + retained-IDR fast restart, AA
  1.6 default with non-touch discovery, Navigation Status (ch 9) + RGI
  converter, Media Playback Status (ch 10), `buttons::Hub` key/rotary input,
  live vehicle sensors (`night_mode`, `aa_driving_status`, `gear`), dynamic
  LHD/RHD detection from `MMI3GApplication` (`drive=auto`), and the
  `127.0.0.1:37001` control socket (`dlopen("libsocket.so.2")`).
- The restart every ~7 min (io-media's 2 GiB at 160 KB a frame): its
  catch-up's IDR request was rate-limited and lost, so the new stream refused
  every frame and the screen stayed black. Now a request that comes too soon
  waits, and a stream still refusing frames for an IDR asks again every
  2.5 s (log: `IDR wanted (none came, asking again)`; the stream-ended line
  counts them as `IDR asked again`).
- Whether Maps shows the car's position (and keeps it with the phone's own
  location off).
- The end-of-run switch video: it never played before (the loop stopped on
  the quit flag at once). Nothing at the end of a run has been logged on the
  car yet; the card pull ends the log.

**Doesn't work / open**
- Records that fail TLS authentication (`aa: TLS decrypt fail … MAC
  failed`), always on a frame from the phone while the unit runs at 100 %
  CPU: once in a 91-min run, four times in ~4 min of another, twice in
  ~8 min of a third [confirmed: car logs]. Cause: the USB host side loses
  whole 512-byte packets of a bulk IN transfer [confirmed: car log]. A
  4930-byte frame (`size=4926`) arrived as a 3906-byte read, exactly 1024
  bytes short, and the next frame began at the following read
  (`next … no frame header (bytes lost, stream slipped)`). Below
  libusbdi, so android_auto can only recover from it.
- Recovery, built and host-tested, not yet on the car. Before it, each
  loss ended the session. The phone ignored the forwarded TLS alert and
  kept the link both times (`the phone kept the link after the TLS alert`).
  One of the reconnects then sat ~92 s at `phase version` until the USB
  link broke [confirmed: car log]. Now the session stays up:
  - mbedTLS's alert is undone (our outgoing sequence number goes back).
  - The decoder looks for the next encrypted frame from the byte after the
    bad frame's first. The new frame may start inside the bad one's span.
    A frame start = channel < 16, the encrypted flag, and one TLS record
    whose length is the frame size − 5.
  - That frame is decrypted with the incoming sequence number moved on by
    0–16 records.
  - Partly assembled messages are dropped. One extra video ack is sent
    (the phone keeps max 1 frame unacked), then an IDR is asked for.
  - A frame header too large after the handshake also starts a resync.
  - Log: `aa: back in step after lost USB data in … ms: N record(s)
    skipped …`. `session: closed` counts the recoveries.
  - It gives up after 6 frames that fail, or 3 s, with
    `lost USB data: …`. Then the old path runs: alert, 2.5 s wait,
    reconnect.
- Reconnect storm: after a failure, the phone kept its session on the
  accessory link [confirmed: car logs]. Every reopened link got
  `VERSION_RESPONSE`, then within ~150 ms a record of the old session, and
  failed (245 times in ~25 s, 84 in ~46 s). A new session now drops
  encrypted frames that come before its own handshake ends, for up to 8 s
  (`aa: encrypted frame … left over from the phone's previous session`).
- Cluster guidance showed only the compass, with a blank street and a
  wrong arrival time [confirmed: the user saw the cluster]. The log showed
  `currentViewMode: COMPASS, favoredViewMode: MOST, rgiValid: true,
  mostValid: false` on every `NAVTURN` [confirmed: aa-hmi.log]. Three
  causes and fixes in the overlay's cluster classes (built, not yet
  confirmed on the car):
  - The cluster favours the map (MOST). Audi's map is not ready under
    Android Auto. Stock `ClusterViewMode` then stays in the compass,
    although from RGI it would stay in RGI. Now it switches to RGI when
    the map is not ready.
  - Street: model 525 picks the turn's street (152) only while the bar
    graph shows near the turn. Otherwise it picks the current street (520),
    which Android Auto leaves empty. The phone does send the turn's street
    (`nav: turn … road='…'`). Under external guidance 525 now follows the
    turn's street alone.
  - Arrival time: it came from `System.currentTimeMillis()`, which is 1970
    after a cold boot. It now uses `SysApp.getCurrentTime()`, the HMI clock
    that stock `TripHandler` uses for its own ETA [inferred: P1001 classes].
  - Arrow: the cluster takes the string only as `{220, length, bytes…}`
    (mmi3g-endgame's MMI3GApplication notes: byte 0 must be 0xdc). P1001's
    `ClusterService.updateRGIString` adds no header; it passes the array on
    and makes `{220, 0, 0}` of an empty one [confirmed: P1001 bytecode], so
    NavCore's strings come framed [inferred]. The overlay sent the bare
    string (`13,192`). It now sends `220,2,13,192`; MMI-3G-Plus-reloaded
    sends the same frame and sees the arrows on its car. The first 20
    different strings Audi's own navigation sends are logged as `stock rgi
    …` in `aa-hmi.log`, to check the format. Built, not yet confirmed on
    the car.
- Stock, without the 800 setup, the DM642 shows nothing from an 800-wide coded picture.
- Ack pacing at a fixed 25 fps makes the phone queue frames (4–7 fps, growing lag).
- Once, the rear camera stopped working at the end of a run
  (docs/rear-camera.md §9); why is open.
- The first ~20 s are slow (phone side).
- Knob/button input is wired, though the stock HMI still receives panel keys
  until the Phase 2 HMI hook.

Details: [docs/android-auto.md](../../docs/android-auto.md).

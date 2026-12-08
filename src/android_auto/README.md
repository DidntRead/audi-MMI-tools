# android_auto

Android Auto head unit: a stock phone with Android Auto, plugged into the
car's USB port, connects and streams its projected screen, and the MMI
shows it: Android Auto's own 800×480 H.264, as it comes, through the DM642
with the unit's video path set for 800 in RAM
([docs/android-auto.md §4.1](../../docs/android-auto.md), "Native 800").
Before the video, and after it, the MMI shows a status page.

- **Run:** `android_auto <sd_path> [audio=0|1] [video=800|off]
  [rect=auto|whole|wide] [sizein=0|1] [frame_kb=N] [fps=N]` — runs until the
  SD card is pulled or SIGTERM/INT/HUP.
  - `video=off`: the video is counted and dropped, nothing is patched.
  - `rect=`: io-media's picture rectangle at the start (default `whole`);
    the main knob, turned while the video runs, goes to the next one
    (auto → whole → wide).
  - `sizein=0`: the capture stays at 720 samples a line (default 800).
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
  make sd                        # app + aa/headunit.crt, .key on the card (runner menu)
  make test                      # session against a fake phone + protobuf check
  make aa-host                   # desk test: the PC is the head unit (saves + plays the video)
  ```

  The first build fetches mbedTLS 3.6.7 and aasdk's head unit certificate
  into `third_party/` (pinned SHA-256s).

## How it works

- **The unit set for 800** ([common/v800/native800.h](../common/v800/native800.h)),
  at start, before any phone: io-media's size check, ~5 s of a 720×480 video
  at 25 fps (io-media restarts its capture), the DSP's decoder, frame pool and
  NTSC table. At the end all of it goes back and a 720 video plays 2 s more
  (not shown). Steps and checks: [docs/hw-vid-research.md §3](../../docs/hw-vid-research.md).
- **Video** ([native.cpp](native.cpp)): each codec config starts an
  `HwStream` (30 fps, frames padded to `frame_kb`); frames that arrive while
  it is being made are kept and go in first (Android Auto's first IDR
  follows its codec config at once). 2 s after the graph plays, the
  capture records take 800 samples a line (`SIZE_IN`, held once a second);
  io-media's picture rectangle is set. A frame is acked only when the
  stream is at most 100 ms ahead of its clock. When a frame had to be
  dropped, the phone is asked for an IDR (video focus native, then
  projected).
- **USB:** the AOA host from audi_stream_receiver ([common/aoa_host.cpp](../common/aoa_host.cpp)),
  announcing itself as `Android` / `Android Auto`, so the phone starts Android Auto itself.
- **Frames** ([frame.h](frame.h)) and **session** ([session.cpp](session.cpp)):
  version 1.1 → TLS 1.2 → service discovery → channels (input, sensors,
  800×480 H.264 video, audio sinks) → video focus → acks and pings.
  Protobufs written by hand ([common/pb.h](../common/pb.h)) after aasdk's `.proto` files.
- **TLS** ([tls.cpp](tls.cpp)): mbedTLS client with aasdk's certificate.
  CTR-DRBG is seeded straight from `/dev/urandom` + cycle-counter jitter
  (the unit has no `/dev/random`; `mbedtls_entropy_func` fails with
  `-0x003c`). [utctime-offset.patch](../common/mbedtls/utctime-offset.patch)
  accepts the certificate's `-0700` dates.

## Results

**Works**
- Connects on the car (Redmi Note 8 Pro): all 7 channels open, TLS in ~370 ms,
  800×480 Baseline L3.1 at ~30 fps (plays on a PC).
- CPU: app 15–26 %.

**Built, not yet on the car**
- The video on screen (native 800). Open: the picture's edges (hello13
  `zoom`), whether the phone answers the IDR request, whether io-media keeps
  up with 160 KB frames at 30 fps.

**Doesn't work / open**
- Stock, without the 800 setup, the DM642 shows nothing from an 800-wide coded picture.
- Ack pacing at a fixed 25 fps makes the phone queue frames (4–7 fps, growing lag).
- The rear camera is not handled while the video runs.
- The first ~20 s are slow (phone side).
- Maps needs the phone's own GPS (no location sensor offered).
- Touch / knob input and audio output not done.

Details: [docs/android-auto.md](../../docs/android-auto.md).

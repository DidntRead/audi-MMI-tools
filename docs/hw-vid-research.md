# 800×480 at 30 fps on the MMI 3G+: can the hardware do it?

Survey of every path that could put a full 800×480, 30 fps video picture
on this unit's panel (P1001, board E1 / rev 51). It collects the results
spread over [phone-mirroring.md](phone-mirroring.md) (§2, §4, §7.5,
§7.13, §7.14, §7.15), [android-auto.md](android-auto.md) §4.1,
[gpu-results.md](gpu-results.md) and the hello6 / hello9 / hello10
READMEs. The derivations and full byte tables stay there; this file
gives the verdict and what each path still needs.

Labels as in phone-mirroring.md:

- **[confirmed]**: read from the P1001 rev 51 binaries or measured on the car.
- **[inferred]**: follows from confirmed facts but hasn't been exercised.
- **[unverified]**: an estimate or assumption.

### The binaries

All addresses and file offsets below refer to these copies from the P1001
firmware (rev 51). Like all firmware, they are not in git; the paths are
relative to `dev/rivit_app/`. IFS = the Makefile's `FW`,
`third_party/HN+R_EU_AU_P1001/extracted/MU9411/ifs-root/51/mnt/ifs-root/`.
EFS = `third_party/decomp/P1001_rev51/work/config_survey/efs/mnt/efs-system/`
(efs-system, unpacked with `tools/f3swalk.py`).

| Binary | Path | Size (bytes) | MD5 (first 12) |
|---|---|---|---|
| io-media-nvidia | EFS `sbin/io-media-nvidia` | 3 298 076 | `6b21d49a36c6` |
| NvDspCodecs.elf (DSP image) | EFS `etc/NvDspCodecs.elf` | 2 845 012 | `f369fad5cb42` |
| NvElfLoader | IFS `sbin/NvElfLoader` | 29 265 | `de05b5f6cd21` |
| devg-NVTS | IFS `usr/bin/devg-NVTS` | 46 442 | `86848e5cc060` |
| devg-NVMiniRM | IFS `usr/bin/devg-NVMiniRM` | 581 108 | `9f9a694eb270` |
| devg-nv.so | IFS `lib/dll/devg-nv.so` | 57 344 | `d511b3023b36` |
| layermanagerV2 | IFS `usr/bin/layermanagerV2` | 237 568 | `f9315c8c97c4` |
| dev-videoctrl | IFS `usr/bin/dev-videoctrl` | 57 344 | `ca21d578504c` |

On the unit io-media-nvidia runs as `/sbin/io-media-nvidia`, a link into
`/mnt/efs-system` (ifs-root `etc/system/efs_symlinks.cfg`), and
srv-starter loads the DSP image with `NvElfLoader -f /etc/NvDspCodecs.elf`
(`etc/mmi3g-srv-starter.cfg`); the file itself is in efs-system.
The emergency image (ifs-emg) has a different, smaller io-media-nvidia
(2 096 522 bytes), and none of the offsets here apply to it. Ghidra
dumps of io-media-nvidia, layermanagerV2 and dev-videoctrl are in
`third_party/decomp/P1001_rev51/` (its README).

---

## 1. Verdict

**Not with the unit's own software. Possibly with patches, but two
hardware questions are unanswered and there is no clean way to load the
patches.**

| Path | 800×480 @ 30 | Blocker |
|---|---|---|
| DSP H.264 through stock io-media | **No** [confirmed] | io-media refuses width > 720; the DSP decoder and its video signal are 720 wide; an SPS cropped to 720 stays black |
| DSP H.264 with patched DSP image + io-media | **Maybe** | Does the GPU's media port capture an 800-sample line? Can the DSP decode 45 000 macroblocks/s? How to load the patches? (§3) |
| Software H.264 on the SH4 + GL / 2D draw | **No** [confirmed] | Decode keeps up (~38 fps), getting pixels on screen doesn't (~5 fps; GL upload froze the unit) |
| GPU "Partial Decode" (VCAP 1) | **No** [confirmed for file playback] | Nothing ever showed on VCAP 1; probably the GPU's MPEG-2 helper, never driven directly |
| **720×480 anamorphic at 30 fps** | **Closest without patches** [inferred, untested] | 720 columns stretched ×1.11 to 800; all 480 lines kept |

The practical ceiling today is a 720-wide picture stretched to the
panel. The 720×480 anamorphic stream at 30 fps (§4) gets the most out
of it and needs no unit changes.

---

## 2. Where the 720 comes from

Every hardware-decoded picture goes through this chain. Each step has its
own limit [confirmed unless marked]:

```
MP4 avc1 w×h ─> io-media check ─> DSP config ─> H.264 decoder ─> VP2 frame ─> BT.656 ─> VCAP 0 in 1 ─> layer ─> panel
                ≤ 720×576         {w,h,fps}     max 720×576      pitch 720     720×480i   capture 720    720 → 800
```

| Step | Binary | Limit | Where |
|---|---|---|---|
| Size check | `/sbin/io-media-nvidia` | width > 720 or height > 576 refused; > 25 fps refused above 480 lines | `FUN_080d1760`, file offset 0x918ea |
| Level check | io-media-nvidia | Baseline only; `level_idc` > 39 refused, so 3.1 passes | `0x080d33e0` |
| Decoder create | `/etc/NvDspCodecs.elf` (DSP) | maxWidth 720, maxHeight 576 | DSP 0x80861b58 / 0x80861b44 |
| SPS parser | NvDspCodecs.elf | `pic_width_in_mbs` ≥ 46 → error 0xB; > 1620 MBs → error; coded size > created size → error 0x2F | DSP 0x809c0300, 0x809c0328, 0x809c0498 |
| Output pitch | NvDspCodecs.elf | 720 | DSP 0x8093c568 |
| Video port | NvDspCodecs.elf | fixed TI `VPORTDIS_Params`: NTSC 858×525 (720×240 per field) or PAL 864×625 (720×288 per field), 6 frames pitch 720 | cinit 0x8096f908 / 0x8096f9a8 |
| Frame pool clear | NvDspCodecs.elf | pitch 720 / 360 hard-coded | DSP 0x80860324 / 0x80860330 |
| Capture of input 1 | io-media-nvidia, one of two renderers (§3.5) | literal width 720, height 480 (576 PAL); `/dev/videoctrl` sizes apply to the camera input only | the renderer the unit runs: file offset 0x139d86; the other one: 0x14a190, 0x14a26e, 0x14b600 |
| Media port | NV17/18 GPU, via `devg-NVMiniRM` | gets only a scale ratio `(w_in << 16) / w_out`; cannot upscale | 0x20046c, `mpStartImage_NV10` |
| Layer | `layermanagerV2` / `devg-nv.so` | scales the 720×480 capture to the 800×480 panel | — |

The DSP has **no scaler** anywhere: the decoder writes straight into the
video-port frame, the port's own scaler is off, and the only re-pitch
function (`NvMixer_Video.c`, 0x8086073c) is dead code [confirmed].

VideoStart (0x8085fd3c) rebuilds the video port on every stream: it
deletes the last channel and creates `/VP2DISPLAY` again (0x8081f2a4)
from the NTSC or PAL table, so a changed table takes effect at the next
stream. It then clears the six frames of the mixer's pool with the pool
pitch (0x80860324 / 0x80860330) × 480 or 576 lines [confirmed in the
code].

Video-port standard choice (VideoStart, 0x8085fd3c): **24 or 30 fps →
NTSC, 25 fps → PAL** [confirmed in code and on the car: the GPU's media
port is set for 488 lines at 30 fps and 576 lines at 25 fps, §3.4]. A
30 fps stream is therefore the natural fit for a 480-line picture.

---

## 3. 800×480 through the DSP: what it would take

### 3.1 The four changes (all needed together)

Details and the NTSC table fields: phone-mirroring.md §7.14.

| # | Where | Change | State |
|---|---|---|---|
| 1 | DSP image, NTSC `VPORTDIS_Params` + frame pool | picture width 720 → 800 per field, h-blank start 720 → 800 (stop stays 856), v-blank / sync x positions moved past 800, threshold 90 → 100; pool pitch 720/360 → 800/400 | fields located [confirmed]; words not written yet |
| 2 | DSP image, decoder | maxWidth 720 → 800, maxHeight 576 → 480, SPS limit 46 → 51 MBs, output pitch 720 → 800 (4 words, table in §7.14) | words checked against the unit's image and read in the running DSP over PCI, unchanged [confirmed]; `algAlloc` run in a C64x emulator: fits, internal L2 +0.5 KB [confirmed] |
| 3 | io-media, size check | file offset 0x918ea `d0 02` → `20 03` | bytes checked [confirmed] |
| 4 | io-media, capture width | the capture config's size +0x34 (heap) and the literal 0x14a26e it is copied from on a standard change; at io-media's start, 0x139d86 (§3.5) | bytes checked [confirmed]; in RAM through a PAL→NTSC restart: built in hello13 `cap800`, not yet run |

The stream must be **30 fps** (or 24) so the NTSC table is used, with
`avc1` saying 800×480. 800×480 is 1500 macroblocks, under the decoder's
hard 1620 ceiling. The 858-sample NTSC line at 27 MHz has room for 800
active samples plus EAV/SAV (8) and blanking (50) [inferred].

Side effect: the other DSP codecs still write 720-pitch pictures, so the
HMI's own video playback (DVD over MOST, files) would come out skewed
while the patched image is loaded [inferred].

### 3.2 Open hardware questions

1. **Does the media port capture an 800-sample line?** Nothing in
   software refuses it; the hardware only sees a ratio, so it most likely
   delimits the line by SAV/EAV [inferred]. Only a car test answers it:
   patch the capture width (change 4) and play today's 720-wide signal.
   Right 80 columns black or stale = good; sheared picture = the port
   counts pixels, and 800 is out. Still open: patching io-media's
   code page 0x14a000 in RAM (0x14a190, 0x14a26e, 0x14ad20 → 800, read
   back as 800 through `/proc`) changed nothing: same picture, same media
   port registers [confirmed, hello13 `cap800`]. None of those words is in
   the renderer the unit runs (§3.5), so the question was not asked.
2. **Can the DSP decode 800×480 at 30 fps?** That is 45 000 macroblocks
   a second, above Level 3's 40 500 (what the decoder is sized for). The
   most measured on the car is 720×464 at 25 fps (32 625 MB/s) and
   720×480 at 25 fps (33 750 MB/s) [confirmed]; 800×480 at 30 is
   ~1.33× that. 30 fps has only run at 720×336 (hello9 `f30`, 28 350
   MB/s) [confirmed]. The DSP also runs the audio mixer (radio, TDM
   outputs) at the same time. DM642-class parts are usually quoted for
   D1 (720×480) at 30 fps H.264 Baseline decode [unverified]; 800×480 is
   11 % more. **720×480 at 30 fps keeps up** [confirmed, hello13 `fps`]:
   a live Baseline Level 3.0 stream (40 500 MB/s, the Level 3 maximum)
   for 30 s, radio on: 0 refused, 0 skipped, lag median ~325 ms (25 fps:
   ~344 ms), no growth. 800×480 at 30 is 11 % more and untested.

The BMW CIC project, on the same DM642 but with different firmware,
patched its decoder to accept 800 wide: the screen showed only the left
720 columns, and further DSP patches for the full 800 gave line noise
(phone-mirroring.md §7.15). That is a warning for question 1, not an
answer: their capture path is not ours.

### 3.3 Getting the patches onto the unit

This is the larger obstacle. The apps never touch flash, srv-starter or
system binaries (CLAUDE.md), so the patches would have to be loaded at
run time, and both binaries resist that [confirmed unless marked]:

| Target | Tried / known | Result |
|---|---|---|
| io-media, in place via `/proc/<pid>/as` | `pwrite` to the width words | `ESRVRFAULT`: procnto never makes a private copy of a read-only page |
| io-media, the RAM page directly | code is `SHARED SYSRAM r-x` (RAM, not flash), one copy for every process; `posix_mem_offset64` returns only the file offset | reading all RAM through cached `mmap_device_memory` mappings, to find the page, freezes the unit, which reboots [confirmed]. `mem_offset64(addr, NOFD, ...)` of an own `MAP_SHARED` mapping of the file's page names the physical page io-media runs (0x14a000 → 0x5c94a000, read uncached it equals the file); words written through an uncached `mmap_device_memory` mapping are read back by `/proc/<pid>/as` at once; putting them back works, with no crash [confirmed, hello13 `page` / `cap800`] |
| A second, patched io-media beside the original | own `mountpoint`, `-B`, same env | dies at start: `Failed to open m_pNvmZlibEncoder` (8000000B), SIGSEGV; the DSP side serves one io-media |
| A patched io-media instead of the original | slay the original, start a copy from the card | not tried; srv-starter won't restart either one (`IGNORE_ALL`, `MaxProcessRestarts 0`), but io-display and mmelauncher keep dead connections, so the HMI's media likely stays broken until reboot [inferred] |
| DSP image | NvElfLoader loads it once at boot, before anything on the SD card runs, so a path link can't redirect it [inferred] | no reload command known. An app can read the running DSP's memory over PCI (§3.4) [confirmed]; writing it the same way is [inferred]. Whether NvElfLoader checks the image is unknown |

Without the RAM routes, a full 800×480 session would mean: slay the HMI's
io-media, reload the DSP with a patched image, run a patched io-media from
the card, and accept broken HMI media playback until the next reboot. With
them (§3.4), both binaries are patched where they run, and putting the old
words back undoes it [inferred].

### 3.4 Reaching the DSP and io-media in RAM

From NvElfLoader and devg-NVTS [confirmed in the binaries]:

- **The DM642 is PCI device 104c:9065.** NvElfLoader attaches it with
  `pci_attach_device` (flags `0xfd0021`: shared, search by vendor and
  device) and maps `CpuBaseAddress[0]` (a 4 MB window into DSP memory)
  and `CpuBaseAddress[1]` (the DSP's registers, 0x01800000–0x01ffffff)
  with `mmap_device_memory` (0x08044ad4). It finds the GPU the same way
  (0x0804540c), from a list of device ids (below).
- **The page register DSPP** is at BAR1 + 0x41fff8. Each access writes
  `(addr >> 22) & 0x3ff` there, then reads or writes `addr & 0x3fffff` in
  the window (NvElfLoader 0x0804339c, devg-NVTS 0x08044c4c).
- **devg-NVTS has no lock shared with other processes** around DSPP: its
  lock is a semaphore of its own (0x0804b5c8), and the shared `/dm642sem`
  only signals. Another process that moves DSPP must stop devg-NVTS
  (`SIGSTOP`) for that time and put DSPP back before it resumes. Doing so
  for a few reads holds devg-NVTS under 1 ms [confirmed, hello13 `dsp`].
- **The video port's tables** (NTSC and PAL, §2) are `.cinit` data: at
  boot they are copied to 0x808f3bb0 and 0x808f3c4c, the addresses their
  record headers name. VP2's register base 0x01cc0000 is in the DSP code
  (0x809472fc), so VP2 shows up in BAR1 at + 0x4c0000 and can be read
  with no paging at all.
- **The physical RAM** is 0x08000000–0x0fffffff, 0x40000000–0x47ffffff and
  0x50000000–0x5dbfffff (`pidin syspage=asinfo` on the car).
- **An app can read the running DSP's memory** [confirmed, hello13 `dsp`]:
  the window, and pages reached by switching DSPP with devg-NVTS stopped
  (under 1 ms), match `/etc/NvDspCodecs.elf`. The decoder words of §3.1
  change 2 (maxWidth 720, maxHeight 576, the 46-macroblock SPS limit,
  output pitch 720) and both port tables at 0x808f3bb0 / 0x808f3c4c are
  as in the image. With no video playing, VP2 shows only +0x1e8 / +0x1ec
  = 0x0fff0001.
- **The GPU's device ids** in NvElfLoader's list (0x08046f6c) are 10de:
  0170–0173, 0178, 017a, 017c, 0180–0183, 0186, 0187 and 018a. The unit's
  GPU is **10de:0187**, bus 0 devfunc 0x08, BAR0 0xd7000000 (16 MB), BAR1
  0xd8000000 (128 MB) [confirmed, hello13 `gpu`].
- **The GPU's media port** (BAR0 + 0x200400) during playback
  [confirmed, hello13 `gpu`/`fps`; meanings inferred from the values]:

  | Register | 30 fps (NTSC) | 25 fps (PAL) | Meaning |
  |---|---|---|---|
  | +0x440 / +0x444 | changes | changes | the two capture buffers' addresses |
  | +0x448 / +0x44c | 0x00000c00 | 0x00000c00 | — (same in every dump) |
  | +0x450 / +0x454 | 0x000ab900 | 0x000ca800 | buffer length: 1440 × 488 / 1440 × 576 bytes |
  | +0x468 | 0x00000402 | 0x00000401 | 2 = NTSC, 1 = PAL |
  | +0x46c | 0x80010000 | 0x80010000 | scale 1.0 |
  | +0x4f0 | 0x000005a0 | 0x000005a0 | 1440 bytes a line = 720 pixels × 2 |

  With no video the port keeps the last stream's settings. A capture
  width of 800 would show as +0x4f0 = 0x640 and +0x450 = 1600 × 488.
- **VP2's registers say nothing useful** [confirmed, hello13 `dsp`/`fps`]:
  read through BAR1 + 0x4c0000 they show a few scattered 1/2/3/7/0xf
  values that move between dumps, and none of the port table's size
  words. Either the DSP's video output isn't VP2, or these reads don't
  reach its registers [inferred].

So the DSP and io-media's code pages can both be read and written in
place on the car, with no reboot.

Writing DSP code this way has a catch: the DSP's L1P/L2 caches may hold
the old instruction words, so a word written over PCI takes effect only
once its line is reloaded [inferred]. Table data the DSP reads at stream
start is the safer first target.

### 3.5 io-media's two capture renderers

io-media-nvidia makes its capture renderer once, as a process-wide object
(pointer at 0x08363644), in the base constructor 0x0809ee60
[confirmed in the binary]:

- `NMSDK_DSP_PD` unset or not `"0"`: `new` 0xa44 bytes, constructor
  0x08179840. Its width literal is at 0x08179d86 (file offset 0x139d86,
  page 0x139000).
- `NMSDK_DSP_PD` = `"0"`: `new` 0x724 bytes, constructor 0x0818b0e0
  (`CNvRenderNEDL_VIP`), literal at file offset 0x14b600. 0x0818a800 is
  a second copy of this constructor that nothing references (its literal
  is 0x14ad20).
- Both call 0x0818a100 (width literal 0x14a190); 0x0818a1c0 (0x14a26e)
  is called from elsewhere (0x0818232e, 0x081910e8).

srv-starter starts io-media with `NMSDK_DSP_PD=1` ("PartialDecode",
mmi3g-srv-starter.cfg), so **the unit runs the 0x08179840 renderer**
[confirmed in the config].

The renderer keeps three capture configs at +0x614, 0x5c bytes each,
filled by its constructor (0x0818a100). +0x728 points at the one in use,
but only the standard handler 0x081822e0 sets it: until io-media's first
video since boot it is uninitialized heap (read as 0xfffff8ce)
[confirmed on the car]. In a config, +0x08 is the TV standard,
+0x18 / +0x1c the capture rectangle and +0x34 / +0x38 the capture size
[confirmed in the binary: 0x0818a100, 0x0818a1c0, 0x08182220]. The capture
start (0x08181f00 → 0x0817f240) makes six capture surfaces of +0x34 ×
+0x38. io-media's source/standard handler 0x081822e0 copies the width
literal (0x14a26e) into config 0 through 0x0818a1c0 and restarts the
capture **only when something changed**, e.g. the TV standard [confirmed
in the binary]. So a 30 fps stream after a 30 fps stream reuses the old
surfaces; this is why patching the code page between two NTSC streams
changed nothing. A PAL stream (25 fps) in between makes the next NTSC
stream restart the capture from the config [inferred]. The config is in
io-media's heap, writable through `/proc/<pid>/as` [inferred; hello13
`cap800`, not yet run].

---

## 4. Without patches: 720×480 anamorphic at 30 fps

The VCAP always stretches the 720-wide capture to the panel's 800. If
the phone squeezes the 800×480 picture horizontally to 720×480 (×0.9
width, height 1:1), the stretch undoes it [inferred, untested]:

- all 480 lines (today's 720×432 loses 48), the panel filled, round
  circles;
- 30 fps picks the NTSC table, which matches the 720×480 capture: no
  PAL-on-NTSC conversion, and Android Auto's 30 fps needs no frame drop on
  the phone. Two of the three candidate causes of today's uneven motion
  go away (phone-mirroring.md §7.13);
- 720×480 at 30 fps is exactly Level 3's maximum (40 500 MB/s), which
  doubles as the DSP throughput test of §3.2;
- IDRs grow ~11 % (check them against the receiver's 128 KB frame cap).

Horizontal detail is 90 % of native. For UI text that is the only loss
against a true 800×480.

What could break: the NTSC frame rate is 29.97 Hz, so a 30.000 fps
stream runs ~1 frame per 33 s ahead of the DSP's output clock; expect
either a dropped frame that often or slowly growing lag [inferred]. The
receiver's catch-up logic already handles the latter.

---

## 5. Paths ruled out

- **Software H.264 on the SH4** [confirmed]: decoding 800×480 Baseline
  runs at ~38 fps (~25 ms per P frame, ~54 ms per IDR, h264bsd). Display
  is the wall: CPU writes into the VFB and `gf_draw_blit2` give ~5 fps
  (~155 ms of draw per picture); `gf_draw_image` (BGRA, RGB565, I420)
  returns 0 and draws nothing; the first GL texture upload in that
  process froze the whole unit. Even the best case (GL upload 31 ms RGBA
  / ~15 ms RGB565, one upload in flight, plus CPU colour conversion and
  decode) is over ~50 ms per frame with the CPU full, below 20 fps and
  starving the HMI [inferred]. The test was removed from the repo.
- **Raw pixels (dirty tiles + LZ4 / DXT1) through GL** [confirmed]:
  upload ~50 MB/s with one upload in flight; full-screen motion drops to
  ~15 fps.
- **VCAP 1 "Partial Decode"** [confirmed for file playback]: black for
  every codec. Probably the GPU's MPEG-2 IDCT/MC helper
  (`mpCreateDecoderObj` in devg-NVMiniRM) [unverified]; driving it
  directly would mean a private NVIDIA API and an MPEG-2 encoder on the
  phone.
- **Anything above 720×576** (720p, 1080p): the decoder is sized for SD
  and nothing on the chain scales down. A bigger source must be scaled
  before it reaches the MMI.
- **Android Auto straight to the MMI** (`src/android_auto`): AA's
  smallest video is 800×480, so it is blocked by the same 720 limit
  (android-auto.md §4.1); with §3 done, it would become possible
  without the phone relay.

---

## 6. Suggested order

1. **720×480 anamorphic at 30 fps** (phone side only). Answers whether
   the DSP keeps up at Level 3's maximum and whether the result looks
   good enough that 800 isn't worth it.
2. **hello13** (src/hello13/README.md): the GPU's media-port registers,
   io-media's page in RAM, 720×480 at 25 and 30 fps, VP2 while streaming,
   and the media-port probe (capture 800 in RAM, today's 720 signal, put
   back afterwards). Reading the DSP's memory is done (§3.4).
3. If the port captures 800: patch the DSP's port table and decoder in
   RAM (§3.1 changes 1–2, §3.4) and test 800×480 at 30 fps end to end.

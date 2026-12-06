# hello13

What would an 800×480 picture through the DSP take
([docs/hw-vid-research.md](../../docs/hw-vid-research.md))? hello13 checks
the open questions on the car, through the unit's own PCI server and
`mmap_device_memory`, the way NvElfLoader reaches the DSP. Nothing is
written to flash. Written in C++ ([docs/cpp-apps.md](../../docs/cpp-apps.md)).

| Test | What | Question |
|---|---|---|
| `port720` | the 720×480 stream at 30 fps; 9 s in, devg-NVMiniRM's capture records get input width 800 (output stays 720), 15 s later 720 again | does the media port take 800 samples a line (`+0x4f0` = 1600 bytes, `+0x46c` = 0x80011c71)? What does today's 720 signal look like then: squeezed with a dark strip on the right, slanted, unchanged? |
| `port800` | io-media's size check and the DSP set for 800 (decoder words, frame-pool pitch, live NTSC port table, after a 25 fps kick); the 800×480 stream at 30 fps; 10 s in the same record change, 16 s later back; then all back and 720 again | does the whole 800-wide picture (green left edge, red right edge) reach the panel? |

These two run by default (about 4 minutes). Every change is in RAM, put
back at the end of its stream and on every exit path, and a reboot undoes
it in any case.

Answered (see [State](#state)); the code stays as evidence, and each runs
only when named (`hello13 <sd> cap800`) or with `all`:

| Test | What | Question |
|---|---|---|
| `gpu` | read only: the GPU's media-port registers 0x200400–0x2004ff (BAR0) | what io-media programs for the DSP's capture |
| `dsp` | read only: the DM642's VP2 registers (BAR1, 0x01cc0000); the memory window at the page devg-NVTS left; then, devg-NVTS paused, the code page, the four decoder words of the 800 patch and the live NTSC / PAL port tables, each compared with `/etc/NvDspCodecs.elf` | can an app read (and so patch) the DSP? which signal does the DSP send? |
| `page` | read only: the physical address of io-media-nvidia's capture-width page (file offset 0x14a000), from `mem_offset64` of our own mapping of the file; that one page read uncached and compared with the file | where is io-media's code page in physical RAM? |
| `fps` | a live 720×480 stream at 25, then at 30 frames a second, 30 s each; registers sampled at 12 s | does the DSP keep up at Level 3's maximum (40 500 macroblocks/s)? PAL at 25, NTSC at 30? |
| `cap800` | io-media's capture width set to 800 in its code (page 0x14a000) and in the running renderer's capture object (its heap, through `/proc`); 6 s at 25 fps so io-media restarts its capture, then the 720×480 stream at 30 fps for 25 s; all back to 720 and the stream again | does the media port take 800 (`+0x4f0` = 1600 bytes a line)? right edge black (stops at EAV) or picture slanted (counts pixels)? |
| `full800` | all four changes of docs/phone-mirroring.md §7.14: io-media's size check (page 0x91000) and capture width; after a 25 fps kick, the DSP's decoder words, frame-pool pitch and live NTSC port table written over PCI; the 800×480 stream at 30 fps for 30 s; all back, then 720 again | does an 800×480 picture reach the panel pixel for pixel? |

## How it works

- **PCI.** `pci_attach_device` with NvElfLoader's flags (`0xfd0021`:
  shared, search by vendor and device). The GPU (10de:017x/0180) at
  `PciBaseAddress[0] + CpuMemTranslation`, the DM642 (104c:9065) at
  `CpuBaseAddress[0]` (4 MB memory window) and `[1]` (the DSP's registers
  0x01800000–0x01ffffff), as NvElfLoader maps them [confirmed in the
  binary, 0x08044ad4 / 0x08045000]. `struct pci_dev_info` offsets in
  `pure.h`.
- **DSP memory.** The page register DSPP sits at BAR1 + 0x41fff8; the
  window shows DSP addresses `DSPP << 22` to `+ 4 MB` [confirmed in
  NvElfLoader 0x0804339c]. devg-NVTS writes DSPP before each of its own
  accesses and takes no lock other processes share [confirmed in
  devg-NVTS 0x08044c4c]. So `dsp` stops devg-NVTS (`SIGSTOP`) while it
  switches DSPP, puts DSPP back and resumes it (`SIGCONT`); the log says
  how long (`held` µs).
- **The port tables.** The image's `.cinit` records for the NTSC and PAL
  tables (data at 0x8096f908 / 0x8096f9a8) copy them to 0x808f3bb0 /
  0x808f3c4c at boot [confirmed in the image]. Their words name the values
  in the register dumps (`= ntsc+0x30`).
- **io-media's page.** hello13 maps the file's page `MAP_SHARED` itself;
  procnto keeps one copy of a file's code for every process, so
  `mem_offset64(addr, NOFD, ...)` gives the physical page io-media runs
  from [confirmed]. The address must lie in a `memory/ram` range of
  `pidin syspage=asinfo`, and the page, read uncached, must equal the
  file. Scanning all RAM instead (cached 1 MB `mmap_device_memory`
  mappings from 0x08000000) froze the unit, which then rebooted
  [confirmed]. The size check (page 0x91000) is written through an
  uncached mapping, 256 KB are read to push the old line out of the
  operand cache, and `/proc/<pid>/as` must read the new value back.
- **The stream.** `c13_h264_480.h264` (`make sd`): 720×480 Baseline
  Level 3.0, green stripe at the left edge, red at the right, an 80-pixel
  grid and a frame counter. `c13_h264_800.h264` is the same at 800×480
  (`level_idc` 30). Fed through VIDEO's `HwStream` at 25 or 30 frames a
  second.
- **devg-NVMiniRM's capture records.** One 0x30-byte record per capture
  buffer: +0x00 / +0x04 input width / height, +0x08 / +0x0c output, +0x14
  pitch; `mpStartImage_NV10` writes the media port from it
  (docs/hw-vid-research.md §3.4). hello13 lists devg-NVMiniRM's mappings
  (`DCMD_PROC_MAPINFO`, saved as `rm_maps.txt`), reads only its private
  writable RAM (no device memory) through `/proc/<pid>/as`, and takes the
  records that read 720 or 800 in, 720 out, the same 480 / 488 / 576
  lines in and out and the pitch the port shows (+0x448); more than 16
  matches and it writes nothing. Only the input width is written (720 →
  800), so the buffers and their length stay as they are. It is checked
  once a second while set (io-media may send `SIZE_IN` again) and put
  back to 720 15 s later.
- **DSP writes.** As the paged reads, with devg-NVTS stopped; every word
  is checked (old or new value) before any is written and read back
  after. VideoStart rebuilds the video port from the table on every
  stream, but the frame pool is cleared with the pool pitch × 576 lines
  for PAL: so `port800` writes the DSP only after its 25 fps kick, and
  puts it back before the next one.

## Reading the results

`var/hello13.log`, and in `var/hello13/`: `regs_<tag>.txt` (one dump per
sample: `port720` before, `port720_on`, `port720_off`, the same for
`port800`, plus `kick25`, `back25`, `after720`; the answered tests add
`idle`, `dsp_idle`, `fps25`, `fps30`, `cap800`, `cap720`, `full800`),
`rm_maps.txt`,
`pidin_*.txt`, `slog.txt`.

| Line | Meaning |
|---|---|
| `devg-NVMiniRM pid N: ... K record(s) with pitch 0xc00` + `record 0x...: in 720 x 488, out 720 x 488, ...` | the capture records found (one per capture buffer expected) |
| `RESULT rm 800: K of K record(s) set to 800 in` | written |
| `rm: ... back at 720 (io-media sent SIZE_IN again?)` | io-media rewrote them; hello13 sets them again |
| `RESULT <test> port: the port took the 800 (line 1600 bytes)` | the media port is programmed for 800 samples a line |
| `RESULT <test> port with 800 in: line 1600 bytes (800 wide), scale 0x80011c71` | the register values behind that |
| `RESULT rm revert: K record(s) back to 720`, `RESULT dsp revert: back`, `patch size check: back to 720` | everything put back |
| `restore: NOT everything is back` | restart the MMI |

| Seen in `port720` while set | Meaning |
|---|---|
| picture ~90 % wide, a dark strip at the right | the port counts 800 samples past the 720 picture into the blanking: it takes 800 |
| picture as before | the port stops at EAV, or the record change didn't reach it (`port` line) |
| slanted, torn, rolling | the port lost the line structure: the wider line breaks the capture |

| Seen in `port800` while set | Meaning |
|---|---|
| the whole picture, green left and red right edge, ~90 % detail | 800 wide reaches the panel (through a 720-wide buffer) |
| still cut at the right | the port stops at 720 whatever `SIZE_IN` says |
| skewed, torn, line noise | the 800-sample line doesn't fit what the port expects |

## Running

`hello13 <sd_path> [test,test,...]`, e.g. `hello13 /fs/sd0 port720`.

## State

`port720` and `port800`: built, not yet run on the car.

What the answered tests found [confirmed on the car; details in
docs/hw-vid-research.md §3]:

- `gpu`: GPU 10de:0187; the media port dump names NTSC/PAL and the
  1440-byte line.
- `dsp`: the DSP's memory can be read over PCI with devg-NVTS stopped for
  under 1 ms; the decoder words and both port tables are as in the
  image. The VP2 dumps are noise (no size words).
- `page`: `mem_offset64` finds io-media's page (one match, uncached read
  equals the file).
- `fps`: 720×480 at 25 and at 30 fps, 30 s each: 0 refused, 0 skipped,
  lag median ~344 / ~325 ms.
- `cap800`: io-media's capture-width literal (page 0x14a000) and its
  renderer's capture configs (0x08363644) don't reach the media port: the
  literal patched to 800 changed nothing through a PAL→NTSC restart, and
  the renderer's +0x728 is never set on the unit (its configs hold 0 × 0
  / 1 × 1).
- `full800`: with io-media's size check, the four decoder words, the
  frame-pool pitch and 15 NTSC table words set for 800, the 800×480 clip
  plays at 30 fps for 30 s (0 refused, no error, lag median ~327 ms) and
  shows, but only source columns ~12 to ~726, stretched to the panel;
  the media port stays at 1440 bytes a line. Everything went back, and
  720 played normally after it.

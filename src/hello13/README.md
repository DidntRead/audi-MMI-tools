# hello13

What would an 800×480 picture through the DSP take
([docs/hw-vid-research.md](../../docs/hw-vid-research.md))? hello13 checks
the open questions on the car, through the unit's own PCI server and
`mmap_device_memory`, the way NvElfLoader reaches the DSP. Nothing is
written to flash. Written in C++ ([docs/cpp-apps.md](../../docs/cpp-apps.md)).

| Test | What | Question |
|---|---|---|
| `gpu` | read only: the GPU's media-port registers 0x200400–0x2004ff (BAR0) | what io-media programs for the DSP's capture |
| `dsp` | read only: the DM642's VP2 registers (BAR1, 0x01cc0000); the memory window at the page devg-NVTS left; then, devg-NVTS paused, the code page, the four decoder words of the 800 patch and the live NTSC / PAL port tables, each compared with `/etc/NvDspCodecs.elf` | can an app read (and so patch) the DSP? which signal does the DSP send? |
| `page` | read only: the physical address of io-media-nvidia's capture-width page (file offset 0x14a000), from `mem_offset64` of our own mapping of the file; that one page read uncached and compared with the file | where is io-media's code page in physical RAM? |
| `fps` | a live 720×480 stream at 25, then at 30 frames a second, 30 s each; registers sampled at 12 s | does the DSP keep up at Level 3's maximum (40 500 macroblocks/s)? PAL at 25, NTSC at 30? |
| `cap800` | io-media's capture width set to 800 in RAM (checked through `/proc`), the 720×480 stream at 30 fps for 25 s, then back to 720 and the stream again | does the media port stop at the line's end (right edge black) or count pixels (slanted)? |

All five run by default, about 4 minutes. `cap800` changes a running
system process in RAM; it puts the width back at the end and on every exit
path, and a reboot undoes it in any case.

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
  from [inferred] (`posix_mem_offset64` gives only the file offset). The
  address must lie in a `memory/ram` range of `pidin syspage=asinfo`, and
  the page, read uncached, must equal the file. Scanning all RAM instead
  (cached 1 MB `mmap_device_memory` mappings from 0x08000000) froze the
  unit, which then rebooted [confirmed]. `cap800` writes each
  match through an uncached mapping, reads 256 KB to push the old line
  out of the operand cache, and keeps the copy that `/proc/<pid>/as`
  reads back as 800; any other copy is put back at once.
- **The stream.** `c13_h264_480.h264` (`make sd`): 720×480 Baseline
  Level 3.0, green stripe at the left edge, red at the right, an 80-pixel
  grid and a frame counter. Fed through VIDEO's `HwStream` at 25 or 30
  frames a second.

## Reading the results

`var/hello13.log`, and in `var/hello13/`: `regs_<tag>.txt` (one dump per
moment: `idle`, `dsp_idle`, `fps25`, `fps30`, `cap800`, `cap720`),
`pidin_*.txt`, `slog.txt`.

| Line | Meaning |
|---|---|
| `RESULT dsp window: ... N of M spots as in the image` | the window reads DSP memory (code spots match) |
| `RESULT dsp 0x80861b58 decoder maxWidth ...: as in the image` | the patch words are where §7.14 says, in the running DSP |
| `RESULT dsp 0x808f3bb0 NTSC port table (live)` + `ntsc` lines | the port table the DSP uses, unchanged since boot? |
| `vp2 +0x... = ... (858 x 525) = ntsc+0x..` in `regs_fps30` | the video port is set from the NTSC table: the register to change for 800 |
| `RESULT page: found; N match(es)` | io-media's page in RAM; `cap800` can run |
| `RESULT fps25` / `fps30` `lag=` | lag median/max; a `lag` that grows or `refused` > 0 at 30 = the DSP doesn't keep up |
| `patch: ... io-media now reads 800 800 800` | the RAM patch reached io-media |
| `pme` lines in `regs_cap800` vs `regs_fps30` | did io-media program 800 into the media port? |

| Seen in `cap800` | Meaning |
|---|---|
| right ~80 columns black or frozen, the rest as before | the port stops at the line's end: an 800-wide signal from a patched DSP would be captured |
| picture slanted or torn | the port counts pixels: 800 needs a matching signal or is out |
| nothing changes, `pme` the same | io-media reads the width once (at start): the patch must come before io-media starts |

## Running

`hello13 <sd_path> [test,test,...]`, e.g. `hello13 /fs/sd0 gpu,dsp,page`
(read only).

## State

All five tests ran on the car with no crash [confirmed]. Findings are in
docs/hw-vid-research.md §3.2–3.5.

- `gpu`: GPU 10de:0187 attached; the media port dump names NTSC/PAL and
  the 1440-byte line.
- `dsp`: the window and the paged reads match the image, devg-NVTS is
  stopped for under 1 ms, the decoder words and both port tables are as
  in the image. The VP2 dumps are noise (no size words).
- `page`: `mem_offset64` finds io-media's page (one match, uncached read
  equals the file).
- `fps`: 720×480 at 25 and at 30 fps, 30 s each: 0 refused, 0 skipped,
  lag median ~344 / ~325 ms. The DSP keeps up at 30.
- `cap800`: the write reached io-media (`/proc` reads 800) and was put
  back, but the picture and the media port stayed as at 720. The words
  it patches (page 0x14a000) are in the renderer the unit doesn't run
  (`NMSDK_DSP_PD=1` picks the one with its literal at 0x139d86), and the
  renderer is made once at io-media's start. So `cap800` didn't ask its
  question; changing the width needs the renderer object in io-media's
  heap instead (docs/hw-vid-research.md §3.5).

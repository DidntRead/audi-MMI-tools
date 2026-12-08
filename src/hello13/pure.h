/*
 * pure.h - hello13's parts that touch no hardware (host-tested in
 * tests/test_hello13.cpp): the PCI driver's device info, the DSP image's
 * load records, register dumps annotated with known values, the RAM ranges
 * from `pidin syspage=asinfo`, the page search, io-media's capture-width
 * page and devg-NVMiniRM's capture records.
 */
#ifndef HELLO13_PURE_H
#define HELLO13_PURE_H

#include "types.h"

#include <string>
#include <vector>

namespace pure {

// ---- QNX 6.3 struct pci_dev_info (0xd0 bytes) ----
//
// Offsets as NvElfLoader reads them (rev 51, 0x08044ad4 / 0x08045000):
// DeviceId 0x00, VendorId 0x02, BusNumber 0x08, DevFunc 0x09,
// CpuMemTranslation 0x20, PciBaseAddress[6] 0x38, CpuBaseAddress[6] 0x68,
// BaseAddressSize[6] 0x98. 64-bit fields are 4-byte aligned (QNX SH ABI).
constexpr usize kPciInfoSize = 0xd0;
constexpr u32 kPciOffDevice = 0x00, kPciOffVendor = 0x02, kPciOffBus = 0x08, kPciOffDevFunc = 0x09,
              kPciOffMemTrans = 0x20, kPciOffPciBase = 0x38, kPciOffCpuBase = 0x68,
              kPciOffSize = 0x98;

struct PciDev {
	u16 device = 0, vendor = 0;
	u8 bus = 0, devfunc = 0;
	u64 mem_translation = 0;
	u64 pci_base[6] = {};
	u64 cpu_base[6] = {};
	u32 size[6] = {};
};

PciDev parse_pci_info(const u8 *raw);   // kPciInfoSize bytes
void put_pci_ids(u8 *raw, u16 vendor, u16 device);   // what attach_device searches for

// A memory BAR's address without its flag bits (NvElfLoader masks ~0xf).
inline u64 bar_addr(u64 v) { return v & ~(u64)0xf; }

// ---- the DSP image: .nvidia.dspcode = records {u32 addr, u32 size, bytes[size]} ----

struct DspRecord {
	u32 addr = 0, size = 0;
	usize file_off = 0;     // of the bytes, in the ELF file
};

// The records of the ELF's .nvidia.dspcode section. "" or what is wrong.
std::string parse_dsp_image(const std::vector<u8> &elf, std::vector<DspRecord> &out);
// n bytes at DSP address addr, if one record holds all of them.
bool dsp_read(const std::vector<u8> &elf, const std::vector<DspRecord> &recs, u32 addr, u8 *out,
              u32 n);

// A TI C6000 .cinit record is {u32 size, u32 dest, data}: the data the DSP
// copies to dest at boot. The video-port parameter tables (cinit data at
// 0x8096f908 NTSC, 0x8096f9a8 PAL) land at the dest these headers name.
struct Cinit {
	u32 size = 0, dest = 0;
	std::vector<u8> data;
};
bool dsp_cinit(const std::vector<u8> &elf, const std::vector<DspRecord> &recs, u32 data_addr,
               Cinit &out);

// ---- register dumps ----

struct Known {
	u32 value;
	std::string name;
};

// Every word of a cinit table as a Known ("ntsc+0x30"), zero words left out.
void add_known_words(const Cinit &c, const char *name, std::vector<Known> &out);

// "w x h" read as the video port's size registers pack it: width in bits
// 0-11, height in bits 16-27.
std::string size_str(u32 w);

// One line per word of a dump: offset, value, size_str when it looks like a
// size (both halves 1..4095), and the names of known values it equals.
// Zero words are left out unless keep_zero.
std::vector<std::string> annotate(const u32 *words, usize n, u32 base_off,
                                  const std::vector<Known> &known, bool keep_zero = false);

// ---- RAM ----

struct Range {
	u64 start = 0, end = 0;   // inclusive
};

// The top-level "memory/ram" ranges of `pidin syspage=asinfo`.
std::vector<Range> parse_asinfo(const std::string &text);

// The unit's (hello10 probe on the car), for when pidin fails.
std::vector<Range> default_ram();

constexpr usize kPage = 4096;

// [a, a + n) lies inside one of the ranges.
bool in_ranges(const std::vector<Range> &ranges, u64 a, u64 n);

// ---- io-media-nvidia's code words (docs/hw-vid-research.md 3.5) ----
//
// 16-bit constant-pool words in io-media's text (file offset 0 = runtime
// 0x08040000). One IomWords set = the words of one 4 KB page.
constexpr u32 kIomTextVaddr = 0x08040000;

struct IomWords {
	const char *what;
	u32 page_off;          // file offset of the page
	u32 offs[3];           // word offsets in the page
	u32 n;                 // words used
	u16 orig;              // what each holds in the file
	u32 vaddr(u32 i) const { return kIomTextVaddr + page_off + offs[i]; }
};

// 0x0818a100 / 0x0818a1c0 / (unreferenced) 0x0818a800: the capture width
// the renderer copies into its capture object when the TV standard changes
// (0x081822e0 -> 0x0818a1c0).
constexpr IomWords kIomCapWidth = {"capture width", 0x14a000, {0x190, 0x26e, 0xd20}, 3, 720};
// FUN_080d1760, the DSP video configure: width > 720 refused.
constexpr IomWords kIomSizeCheck = {"size check", 0x91000, {0x8ea, 0, 0}, 1, 720};

// The words of a page, little endian (n of them).
void iom_words(const IomWords &w, const u8 *page, u16 out[3]);
// All n hold `want`?
bool iom_words_are(const IomWords &w, const u8 *page, u16 want);
// Set all n to v.
void iom_set_words(const IomWords &w, u8 *page, u16 v);

// ---- io-media's capture object (0x08179840's renderer, NMSDK_DSP_PD=1) ----
//
// The renderer is made once; its pointer sits at 0x08363644. Its ctor fills
// three capture configs, 0x5c bytes each from +0x614 (0x0818a100). +0x728
// points at the one in use, but only once the standard handler 0x081822e0
// has run (the first video since boot): the ctor leaves it as heap garbage.
// In a config: +0x08 TV standard (1 = PAL), +0x18 / +0x1c the capture
// rectangle's width / height, +0x34 / +0x38 the capture size (0x0818a100,
// 0x0818a1c0). The capture surfaces are made from +0x34 x +0x38 when the
// capture starts (0x0817f240).
constexpr u32 kRendererPtr = 0x08363644;
constexpr u32 kRendCapCur = 0x728, kRendCap0 = 0x614, kCapStride = 0x5c, kCapSlots = 3;
constexpr u32 kCapStd = 0x08, kCapRectW = 0x18, kCapRectH = 0x1c, kCapW = 0x34, kCapH = 0x38;

// Which config cur points at (r + 0x614 + k * 0x5c, k < 3), or -1.
int cap_slot(u32 r, u32 cur);
// Sizes that look like a capture: w 720 or 800, h 480 or 576.
bool cap_size_ok(u32 w, u32 h);
// cur is one of the renderer's configs and its sizes look like a capture?
bool cap_obj_ok(u32 r, u32 cur, u32 w, u32 h);

// ---- devg-NVMiniRM's capture records (docs/hw-vid-research.md 3.4) ----
//
// io-media's SET_IMAGE_SIZE_IN / SIZE_OUT / PARMS (handler 0x080ae890) fill
// one record per capture buffer, 0x30 apart from object + 0x180.
// mpStartImage_NV10 (0x080b3148) writes the GPU's media port from it:
// +0x4f0 = in_w * 2 (bytes taken from each line), +0x46c = 0x80000000 |
// (in_w << 16) / out_w, +0x450 = out_w * 2 * out_h, +0x448 = pitch.
constexpr u32 kRecInW = 0x00, kRecInH = 0x04, kRecOutW = 0x08, kRecOutH = 0x0c, kRecOffset = 0x10,
              kRecPitch = 0x14, kRecWords = 6, kRecStride = 0x30;
constexpr usize kRecMax = 16;

// w = kRecWords words of a record. A capture of the DSP's signal: input
// width 720 (or 800, ours), output 720 wide, input and output 480, 488 or
// 576 lines, and the pitch the media port shows (+0x448).
bool rm_rec_ok(const u32 *w, u32 pitch);
// Addresses (base + offset, 4-aligned) of the records in buf.
std::vector<u32> rm_find_recs(const u8 *buf, usize n, u32 base, u32 pitch);
// What +0x46c holds for these widths (0 if out_w is 0).
u32 pme_hscale(u32 in_w, u32 out_w);

// QNX 6.3.2 <sys/mman.h> mapping flags (DCMD_PROC_MAPINFO)
constexpr u32 kMapShareMask = 0x0000000f, kMapPrivate = 0x00000002, kMapProtWrite = 0x00000200,
              kMapPhys = 0x00010000;
// A segment worth scanning: private, writable, RAM (not device memory:
// reading the GPU's registers through /proc could disturb it), at most 16 MB.
bool rm_seg_ok(u32 flags, u64 size);

// ---- the DSP: 800 wide (docs/phone-mirroring.md 7.14) ----

// C64x MVK: 16-bit constant in bits 7..22, bits 2..6 = 01010.
bool is_mvk(u32 w);
u16 mvk_get(u32 w);
u32 mvk_set(u32 w, u16 v);

struct WordPatch {
	u32 addr;          // DSP address
	u32 old_v, new_v;
	std::string what;
};

// The decoder's four words and the frame pool's pitch (two MVKs), from the
// image, each checked: "" or what doesn't match.
std::string dsp800_code(const std::vector<u8> &elf, const std::vector<DspRecord> &recs,
                        std::vector<WordPatch> &out);

// The NTSC port table as the DSP holds it (live words from dest), turned
// 800 wide: picture width per field, h-blank start, the 720 / 360 / 736
// x positions, h-sync 736..800 -> 816..856, threshold 90 -> 100. Each old
// word checked: "" or what doesn't match.
std::string ntsc800(const std::vector<u32> &live, u32 dest, std::vector<WordPatch> &out);

// The NTSC table's default value (+0x70, VDDEFVAL: Y bits 0-7, Cb 8-15, Cr
// 16-23), what the port sends for active samples outside the picture when
// +0x10 (default value on) is 1. The image's black 0x00808010 -> v. "" or
// what doesn't match.
constexpr u32 kNtscDefOn = 0x10, kNtscDefVal = 0x70, kDefBlack = 0x00808010;
constexpr u32 kDefMagenta = 0x00deca6a;   // Y 0x6a, Cb 0xca, Cr 0xde
std::string ntsc_defval(const std::vector<u32> &live, u32 dest, u32 v, std::vector<WordPatch> &out);

// ---- the DSP's video-port frames ----
//
// The pool clear (0x808602e4) takes each frame from the port's channel
// (0x808611f8) and fills its planes line by line: Y at descriptor + 0x34,
// Cb + 0x38, Cr + 0x3c, 4:2:2 planar (each chroma plane half the Y plane).
// The descriptors live in DSP memory; they are found by that triple.
constexpr u32 kFrameY = 0x34;
struct FrameDesc {
	u32 at = 0;               // descriptor address
	u32 y = 0, cb = 0, cr = 0;
	u32 y_bytes() const { return cb - y; }
};
// Three plane addresses that look like one 4:2:2 planar frame in SDRAM.
bool frame_desc_ok(u32 y, u32 cb, u32 cr);
// Descriptors whose +0x34..+0x3c lie inside buf (DSP address base); the
// descriptor itself may start before buf.
std::vector<FrameDesc> find_frame_descs(const u8 *buf, usize n, u32 base);
// The pitch of a Y plane of this many bytes: 720 or 800 (x 480 or 576), 0 if neither.
u32 plane_pitch(u32 bytes);

// ---- picture lines (the GPU's capture buffers, the DSP's Y planes) ----

// Luma of px pixels: packed 4:2:2 (step 2; luma_index 1 for UYVY, the GPU's
// capture buffers) or planar (step 1).
std::vector<u8> line_luma(const u8 *line, usize px, usize step, int luma_index);
// First and last pixel brighter than thr (black is 16); -1 if none.
struct Lit {
	int first = -1, last = -1;
};
Lit lit_span(const std::vector<u8> &luma, u8 thr);
// "lit 0..799 of 800, left 16: 145 145 ..., right 16: ..." for the log.
std::string line_report(const std::vector<u8> &luma, u8 thr);

// ---- the GPU's register pages (ovl) ----
//
// Four 4 KB pages of BAR0: the video overlay PVIDEO (0x8000), the media port
// (0x200000), the CRTC (0x600000) and the RAMDAC / flat panel (0x680000).
// Each is read twice per state; a word that changes between the two reads
// of one state is live (a counter or status) and left out of the diff.
struct GpuPage {
	u32 off;
	const char *name;
};
constexpr GpuPage kGpuPages[] = {
	{0x008000, "PVIDEO"},
	{0x200000, "PME"},
	{0x600000, "PCRTC"},
	{0x680000, "PRAMDAC"},
};
constexpr usize kGpuPageWords = 1024;
// The NV10+ overlay's register names (xf86-video-nv, nouveau) [inferred];
// nullptr for others.
const char *nv_reg_name(u32 off);
// Words stable within each state (a1 == a2, b1 == b2) that differ between
// them, "0x008930 POINT_IN0: 0x00000000 -> 0x0000000c (lo 0 -> 12, hi 0 -> 0)".
// *live: words that changed inside a state.
std::vector<std::string> reg_diff(const u32 *a1, const u32 *a2, const u32 *b1, const u32 *b2, usize n,
                                  u32 base, unsigned *live);
// The NTSC table's h-sync word (+0x58): start in bits 0-11, stop in 16-27.
constexpr u32 kNtscHsync = 0x58;
constexpr u32 hsync_word(u32 start, u32 stop) { return start | (stop << 16); }

// ---- io-media's video rectangles (zoom) ----
//
// GETVIDEOSTATUS's 12 bytes (common/iom.h): u32 width, u32 height, u16
// aspect num, u16 den: "800x480, aspect 166/100".
std::string video_status_str(const u8 *p);
// n bytes as little-endian words, "00000320 000001e0 ..." (n / 4 words).
std::string words_str(const u8 *p, usize n);
// "auto" or "src 0,0-720,480 -> dst 0,0-800,480" for the log.
std::string rect_str(bool automatic, const i32 *src, const i32 *dst);

} // namespace pure

#endif

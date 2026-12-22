/*
 * v800_pure.h - the parts of the 800-wide video path that touch no hardware
 * (host-tested in tests/test_hello13.cpp): the PCI driver's device info,
 * the DSP image's load records and cinit tables, the RAM ranges from
 * `pidin syspage=asinfo`, io-media's code words, devg-NVMiniRM's capture
 * records and the DSP's 800 patch (docs/hw-vid-research.md).
 */
#ifndef COMMON_V800_PURE_H
#define COMMON_V800_PURE_H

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
// True if mem equals file byte-for-byte, or equals file with w's words set to alt.
// When is_alt is non-null, sets it to true iff the alt match was used.
bool iom_page_matches(const IomWords &w, const u8 *mem, const u8 *file, u16 alt,
                      bool *is_alt = nullptr);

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

// Low-latency DSP patches for H.264 BP (verified against 3G+ P1001 NvDspCodecs.elf):
//   1. Video task data-request threshold (0x808139d0): 64 KB -> 32 B
//   2. Video task DATA_AVAILABLE low-water hook (0x80813e80..0x80813e84,
//      single 32-byte L1P / 128-byte L2 cache line) ->
//      dead NvMixer_Video.c assert cave (0x808607ac..0x808607e8):
//      for H264BP (codec[33] == 0x1000) on a packet boundary (codec[72] == 0),
//      set current low-water mark (codec[50]) to 0; mid-packet and other codecs
//      keep configured low-water mark (codec[48]).
//   3. Optionally (tff=true): H264BP descriptor desc.u16[6] (top_field_first)
//      0 -> 1 on both descriptor paths (0x80862978, 0x80862e20) for clean
//      progressive weave without combing.
//   4. Optionally (delay1=true): Ittiam H.264 BP DPB display delay cap
//      16 -> 1 (0x809b5924, 0x809b592c) and picture stores count
//      delay + 3 -> delay + 7 (0x809b6438, 0x809b6444) so all 6 allocated
//      stores stay usable while cutting decoder hold from 5 to 1 frame.
// Cave words are appended before the hook branch so paged_write() populates the
// cave before redirecting execution (and revert reverses order).
std::string dsp_lowlat_code(const std::vector<u8> &elf, const std::vector<DspRecord> &recs,
                            std::vector<WordPatch> &out, bool tff = true, bool delay1 = true);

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

} // namespace pure

#endif

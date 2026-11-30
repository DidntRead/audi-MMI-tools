/*
 * pure.h - hello13's parts that touch no hardware (host-tested in
 * tests/test_hello13.cpp): the PCI driver's device info, the DSP image's
 * load records, register dumps annotated with known values, the RAM ranges
 * from `pidin syspage=asinfo`, the page search and io-media's capture-width
 * page.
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

// Offsets (page aligned) in buf where all kPage bytes equal page.
std::vector<usize> find_page(const u8 *buf, usize n, const u8 *page);

// ---- io-media-nvidia's capture width (docs/phone-mirroring.md 7.14, step 5) ----
//
// Three 16-bit constant-pool words, all in the text page at file offset
// 0x14a000 (runtime 0x0818a000: text starts at file offset 0 = 0x08040000).
constexpr u32 kIomPageFileOff = 0x14a000;
constexpr u32 kIomPageVaddr = 0x0818a000;
constexpr u32 kIomWordOff[3] = {0x190, 0x26e, 0xd20};

// The three words of a page, little endian.
void iom_words(const u8 *page, u16 out[3]);
// All three hold `want`?
bool iom_words_are(const u8 *page, u16 want);
// Set all three to v.
void iom_set_words(u8 *page, u16 v);

} // namespace pure

#endif

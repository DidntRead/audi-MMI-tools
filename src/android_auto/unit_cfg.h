// unit_cfg.h - read vehicle coding flags from the running MMI 3G+ unit.
//
// Steering wheel side (LHD/RHD) lives in IOC EEPROM persistence key 0x100002
// (namespace 3, 0 = LHD, 1 = RHD), not on the SH-4 filesystem. At boot,
// MMI3GApplication's CCarServicePresCtrl::processEvent reads key 0x100002,
// logs LEFT/RIGHT steering, stores u32 (1 = LHD, 0 = RHD) into a .data global,
// and ORs a single bit into a seen-mask byte.
//
// find_lhd_addrs*() locates those addresses dynamically from the on-disk
// MMI3GApplication ELF (streaming in 64 KB chunks so we never allocate 10 MB);
// read_lhd() reads those 5 bytes read-only from /proc/<pid>/as.
#ifndef ANDROID_AUTO_UNIT_CFG_H
#define ANDROID_AUTO_UNIT_CFG_H

#include "types.h"

#include <string>

namespace unit_cfg {

struct LhdAddrs {
	u32 lhd_addr = 0;   // u32 in MMI3GApplication .data: 1 = LHD, 0 = RHD
	u32 seen_addr = 0;  // u8  in MMI3GApplication .data: bit seen_mask set when 0x100002 read
	u8  seen_mask = 0;  // single-bit mask (0x10 on P1001)
};

// Pure SH-4 ELF decoder over an in-memory ELF image. Returns "" on success.
std::string find_lhd_addrs(const u8 *elf, usize len, LhdAddrs &out);

// Streaming SH-4 ELF decoder over a file path (~64 KB buffer). Returns "" on success.
std::string find_lhd_addrs_file(const char *path, LhdAddrs &out);

// Reads LHD/RHD from the running MMI3GApplication process (QNX only).
// Sets lhd_out = true for LHD, false for RHD. Returns "" on success.
std::string read_lhd(bool &lhd_out);

} // namespace unit_cfg

#endif

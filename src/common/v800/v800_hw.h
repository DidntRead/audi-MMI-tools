/*
 * v800_hw.h - hardware access for the 800-wide video path (hello13,
 * android_auto), all through the unit's own PCI server
 * and mmap_device_memory (as NvElfLoader does), nothing written to flash.
 *
 *  Gpu    the NV17/18's BAR0, the media port (PME) registers at
 *         0x200400-0x2004ff that capture the DSP's video signal, and any
 *         other BAR0 page (the overlay, CRTC, RAMDAC). Read only.
 *  Dm642  the DSP (PCI 104c:9065). BAR1 maps the DSP's registers
 *         (0x01800000-0x01ffffff): the video port VP2 (0x01cc0000), read
 *         only, and the page register DSPP (BAR1 + 0x41fff8). BAR0 is a
 *         4 MB window into DSP memory; DSPP picks which 4 MB.
 *         devg-NVTS sets DSPP before each of its own accesses and has no
 *         lock shared with other processes (devg-NVTS 0x08044c4c), so
 *         paged_read() stops devg-NVTS (SIGSTOP) for the few ms it needs,
 *         puts DSPP back and lets it go on (SIGCONT).
 *         paged_write() changes words the same way, each checked before
 *         and read back after.
 *  IomPage one page of io-media-nvidia's code in physical RAM: our own
 *         shared mapping of the file's page, its physical address from
 *         mem_offset64(NOFD), checked uncached against the file; patched
 *         through an uncached mapping and checked through /proc/<pid>/as.
 *         revert() is safe to call any time (also from quit's hard path).
 *  as_*   another process's memory through /proc/<pid>/as (devg-NVMiniRM's
 *         capture records) and its list of mappings.
 */
#ifndef COMMON_V800_HW_H
#define COMMON_V800_HW_H

#include "v800_pure.h"
#include "types.h"

#include <atomic>
#include <string>
#include <vector>

namespace hw {

// pidin's first pid of a process whose line contains name; -1 if none.
// out_path keeps pidin's output.
int find_pid(const char *name, const char *out_path);

// ---- the GPU's media port ----

class Gpu {
public:
	~Gpu() { close(); }
	std::string open();               // "" or what failed; logs the device
	void close();
	bool is_open() const { return pme_ != nullptr; }
	// 64 words: 0x200400..0x2004ff
	void dump(u32 out[64]) const;
	// n bytes of the GPU's memory at off, through BAR1 (the 128 MB
	// aperture; the media port's buffer addresses are offsets in it).
	// Mapped uncached for the call, read a word at a time. "" or what failed.
	std::string read_vram(u32 off, u8 *out, u32 n) const;
	// n words of BAR0 at off (page aligned), mapped uncached for the call,
	// read a word at a time. Read only. "" or what failed.
	std::string read_regs(u32 off, u32 *out, usize n) const;

private:
	void *handle_ = nullptr;
	volatile u32 *pme_ = nullptr;     // BAR0 + 0x200000, one page
	u64 regs_ = 0;                    // BAR0
	u32 regs_size_ = 0;
	u64 vram_ = 0;                    // BAR1
	u32 vram_size_ = 0;
};

constexpr u32 kPmeFirst = 0x200400;
constexpr usize kPmeWords = 64;

// ---- the DSP ----

struct DspReq {
	u32 addr;                 // DSP address
	u32 n;                    // bytes, multiple of 4
	std::vector<u8> got;      // filled by paged_read
};

class Dm642 {
public:
	~Dm642() { close(); }
	std::string open();               // "" or what failed; logs the device and BARs
	void close();
	bool is_open() const { return regs_ != nullptr; }

	u32 dspp() const;                 // the page register now
	// VP2's registers 0x01cc0000 + [0, 4 * n)
	void dump_vp2(u32 *out, usize n) const;
	// n words of the DSP's registers at addr (0x01800000..0x01ffffff),
	// through BAR1, mapped for the call. Read only. "" or what failed.
	std::string read_regs(u32 addr, u32 *out, usize n) const;
	// n bytes (multiple of 4) at window offset off of the page DSPP holds now
	void read_window(u32 off, u8 *out, u32 n) const;

	// Each request read through DSPP, with devg-NVTS (pid) stopped. DSPP is
	// put back before devg-NVTS goes on. *held_us: how long it was stopped.
	std::string paged_read(int nvts_pid, std::vector<DspReq> &reqs, unsigned *held_us);

	// Each patch: the word must hold old_v or new_v (else nothing at all is
	// written), then new_v is written (old_v if back) and read back.
	// devg-NVTS stopped as in paged_read. "" or what failed.
	std::string paged_write(int nvts_pid, const std::vector<pure::WordPatch> &patches, bool back,
	                        unsigned *held_us);

	// devg-NVTS is stopped right now (only inside paged_read); for cleanup
	static std::atomic<int> stopped_pid;

private:
	void *handle_ = nullptr;
	volatile u32 *regs_ = nullptr;    // BAR1 + 0x41f000, one page (DSPP at +0xff8)
	volatile u32 *vp2_ = nullptr;     // BAR1 + 0x4c0000, one page
	volatile u8 *win_ = nullptr;      // BAR0, kWindow bytes
	u32 win_size_ = 0;
	u64 bar1_ = 0;
	u32 bar1_size_ = 0;
};

constexpr u32 kWindow = 0x400000;     // 4 MB per DSPP page
constexpr usize kVp2Words = 256;      // 1 KB of VP2's registers

// SIGCONT to a devg-NVTS paged_read left stopped (quit's cleanup).
void resume_nvts();

// ---- one page of io-media's code (the size check) ----

class IomPage {
public:
	explicit IomPage(const pure::IomWords &w) : w_(w) {}
	const pure::IomWords &words() const { return w_; }

	// Reads the page from io-media's file, finds its physical address
	// (mem_offset64 of our own shared mapping), checks it. "" or what failed.
	std::string find(int iom_pid);
	const std::vector<u64> &matches() const { return matches_; }
	u64 patched_at() const { return active_ ? active_phys_ : 0; }

	// The words through /proc/<pid>/as.
	std::string read_live(u16 out[3]) const;

	// Write v into each match in turn until /proc/<pid>/as shows v; other
	// matches are put back at once. "" or what failed.
	std::string set(u16 v);
	// Back to the file's value where set() wrote. Safe to repeat; logs.
	std::string revert();
	bool active() const { return active_; }

private:
	std::string write_phys(u64 phys, u16 v);
	bool live_is(u16 v) const;
	const pure::IomWords &w_;
	int pid_ = -1;
	std::vector<u8> page_;
	std::vector<u64> matches_;
	u64 active_phys_ = 0;                 // physical address patched (when active_)
	std::atomic<bool> active_{false};
};

// ---- another process's memory ----

std::string as_read(int pid, u32 addr, u8 *out, usize n);
std::string as_read32(int pid, u32 addr, u32 *v);
// Written, then read back.
std::string as_write32(int pid, u32 addr, u32 v);

struct Seg {
	u64 vaddr = 0, size = 0;
	u32 flags = 0;            // QNX MAP_* / PROT_* bits (pure.h kMap*)
};
// DCMD_PROC_MAPINFO of /proc/<pid>/as
std::string as_maps(int pid, std::vector<Seg> &out);

} // namespace hw

#endif

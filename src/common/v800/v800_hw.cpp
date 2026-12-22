// v800_hw.cpp - see v800_hw.h.
extern "C" {
#include "log.h"
#include "proc.h"
}
#include "types.h"

#include "v800_hw.h"

#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <devctl.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/procfs.h>
#include <unistd.h>

// The unit's libc (lib/c/services/pci.c in openqnx); no <hw/pci.h> in the sysroot.
extern "C" {
int pci_attach(unsigned flags);
int pci_detach(unsigned handle);
void *pci_attach_device(void *handle, u32 flags, u16 idx, void *info);
int pci_detach_device(void *handle);
}

namespace hw {
namespace {

// What NvElfLoader passes (0x08044a60, 0x080454c0): PCI_SHARE |
// PCI_SEARCH_VENDEV and the INIT_* bits; devg-NVTS attaches the same way.
constexpr u32 kAttachFlags = 0xfd0021;
constexpr u16 kNvVendor = 0x10de;
// NvElfLoader's list of the GPU's device ids (0x08046f6c)
constexpr u16 kNvDevices[] = {0x170, 0x171, 0x172, 0x173, 0x178, 0x17a, 0x17c,
                               0x180, 0x181, 0x182, 0x183, 0x186, 0x187, 0x18a};
constexpr u16 kTiVendor = 0x104c, kDm642 = 0x9065;

constexpr u32 kDsppOff = 0x41fff8;             // BAR1: DSPP (NvElfLoader 0x080433fe)
constexpr u32 kVp2Off = 0x01cc0000 - 0x01800000;  // BAR1 starts at the DSP's 0x01800000
constexpr u32 kPmeOff = 0x200000;

const char *const kIomFile = "/mnt/efs-system/sbin/io-media-nvidia";

int g_pci = -1;
volatile u32 g_sink;   // keeps thrash_cache's reads

std::string errstr(const char *what)
{
	return std::string(what) + ": " + std::strerror(errno);
}

std::string pci_open()
{
	if (g_pci >= 0)
		return "";
	g_pci = pci_attach(0);
	return g_pci < 0 ? errstr("pci_attach") : "";
}

void *attach(u16 vendor, u16 device, pure::PciDev &d)
{
	u8 raw[pure::kPciInfoSize] = {};
	pure::put_pci_ids(raw, vendor, device);
	void *h = pci_attach_device(nullptr, kAttachFlags, 0, raw);
	if (h != nullptr)
		d = pure::parse_pci_info(raw);
	return h;
}

void log_dev(const char *who, const pure::PciDev &d)
{
	log_msg("%s: pci %04x:%04x bus %u devfunc 0x%02x, mem translation 0x%llx", who, d.vendor,
	        d.device, d.bus, d.devfunc, (unsigned long long)d.mem_translation);
	for (int i = 0; i < 6; i++)
		if (d.size[i] != 0)
			log_msg("%s:   BAR%d pci 0x%08llx cpu 0x%08llx size 0x%x", who, i,
			        (unsigned long long)d.pci_base[i], (unsigned long long)d.cpu_base[i], d.size[i]);
}

void *map_phys(u64 phys, usize len, int prot)
{
	void *p = mmap_device_memory(nullptr, len, prot, MAP_SHARED, phys);
	return p == MAP_FAILED ? nullptr : p;
}

// Read 256 KB of our own: evicts every line of the 32 KB operand cache, so
// nobody's cached copy of a page we wrote uncached survives.
void thrash_cache()
{
	static u8 buf[256 * 1024];
	u32 sum = 0;
	for (usize i = 0; i < sizeof(buf); i += 32)
		sum += buf[i];
	g_sink = sum;
}

} // namespace

int find_pid(const char *name, const char *out_path)
{
	char cmd[96];
	std::snprintf(cmd, sizeof(cmd), "pidin | grep %s", name);
	if (proc_shell(out_path, 5, cmd) < 0)
		return -1;
	FILE *f = std::fopen(out_path, "r");
	if (f == nullptr)
		return -1;
	char line[256];
	int pid = -1;
	while (pid < 0 && std::fgets(line, sizeof(line), f) != nullptr) {
		if (std::strncmp(line, "###", 3) == 0 || std::strstr(line, name) == nullptr ||
		    std::strstr(line, "grep") != nullptr)
			continue;
		int p = -1;
		if (std::sscanf(line, " %d", &p) == 1 && p > 0)
			pid = p;
	}
	std::fclose(f);
	return pid;
}

// ---- Gpu ----

std::string Gpu::open()
{
	if (pme_ != nullptr)
		return "";
	std::string err = pci_open();
	if (!err.empty())
		return err;
	pure::PciDev d;
	for (u16 dev : kNvDevices)
		if ((handle_ = attach(kNvVendor, dev, d)) != nullptr)
			break;
	if (handle_ == nullptr)
		return "no NVIDIA GPU (10de:017x/0180) attached";
	log_dev("gpu", d);
	// NvElfLoader maps the GPU at PciBaseAddress + CpuMemTranslation (0x08045184)
	u64 bar0 = pure::bar_addr(d.pci_base[0] + d.mem_translation);
	if (d.size[0] < kPmeOff + pure::kPage)
		return "BAR0 too small";
	pme_ = (volatile u32 *)map_phys(bar0 + kPmeOff, pure::kPage, PROT_READ | PROT_NOCACHE);
	if (pme_ == nullptr)
		return errstr("mmap_device_memory BAR0 + 0x200000");
	log_msg("gpu: BAR0 0x%08llx (cpu_base says 0x%08llx), media port page mapped",
	        (unsigned long long)bar0, (unsigned long long)pure::bar_addr(d.cpu_base[0]));
	regs_ = bar0;
	regs_size_ = d.size[0];
	vram_ = pure::bar_addr(d.pci_base[1] + d.mem_translation);
	vram_size_ = d.size[1];
	return "";
}

std::string Gpu::read_vram(u32 off, u8 *out, u32 n) const
{
	if (vram_ == 0 || vram_size_ == 0)
		return "no BAR1";
	if (off >= vram_size_ || n > vram_size_ - off || (off & 3) != 0 || (n & 3) != 0)
		return "outside BAR1";
	u32 page = off & ~(u32)(pure::kPage - 1);
	usize len = (usize)(off - page) + n;
	len = (len + pure::kPage - 1) & ~(pure::kPage - 1);
	volatile u8 *p = (volatile u8 *)map_phys(vram_ + page, len, PROT_READ | PROT_NOCACHE);
	if (p == nullptr)
		return errstr("mmap_device_memory BAR1");
	for (u32 i = 0; i < n; i += 4) {
		u32 v = *(volatile u32 *)(p + (off - page) + i);
		std::memcpy(out + i, &v, 4);
	}
	munmap_device_memory((void *)p, len);
	return "";
}

std::string Gpu::read_regs(u32 off, u32 *out, usize n) const
{
	if (regs_ == 0 || regs_size_ == 0)
		return "no BAR0";
	usize len = n * 4;
	if ((off & (pure::kPage - 1)) != 0 || off >= regs_size_ || len > regs_size_ - off)
		return "outside BAR0";
	len = (len + pure::kPage - 1) & ~(pure::kPage - 1);
	volatile u32 *p = (volatile u32 *)map_phys(regs_ + off, len, PROT_READ | PROT_NOCACHE);
	if (p == nullptr)
		return errstr("mmap_device_memory BAR0");
	for (usize i = 0; i < n; i++)
		out[i] = p[i];
	munmap_device_memory((void *)p, len);
	return "";
}

void Gpu::close()
{
	if (pme_ != nullptr)
		munmap_device_memory((void *)pme_, pure::kPage);
	pme_ = nullptr;
	if (handle_ != nullptr)
		pci_detach_device(handle_);
	handle_ = nullptr;
}

void Gpu::dump(u32 out[64]) const
{
	for (usize i = 0; i < kPmeWords; i++)
		out[i] = pme_ != nullptr ? pme_[(kPmeFirst - kPmeOff) / 4 + i] : 0;
}

// ---- Dm642 ----

std::atomic<int> Dm642::stopped_pid{-1};

std::string Dm642::open()
{
	if (regs_ != nullptr)
		return "";
	std::string err = pci_open();
	if (!err.empty())
		return err;
	pure::PciDev d;
	handle_ = attach(kTiVendor, kDm642, d);
	if (handle_ == nullptr)
		return "no DM642 (104c:9065) attached";
	log_dev("dsp", d);
	// NvElfLoader maps CpuBaseAddress[0] (memory window) and [1] (registers)
	u64 bar0 = pure::bar_addr(d.cpu_base[0]), bar1 = pure::bar_addr(d.cpu_base[1]);
	if (d.size[1] < kVp2Off + pure::kPage || d.size[0] == 0)
		return "BAR sizes unexpected";
	regs_ = (volatile u32 *)map_phys(bar1 + (kDsppOff & ~(u32)0xfff), pure::kPage,
	                                 PROT_READ | PROT_WRITE | PROT_NOCACHE);
	if (regs_ == nullptr)
		return errstr("mmap_device_memory BAR1 (DSPP)");
	vp2_ = (volatile u32 *)map_phys(bar1 + kVp2Off, pure::kPage, PROT_READ | PROT_NOCACHE);
	if (vp2_ == nullptr)
		return errstr("mmap_device_memory BAR1 (VP2)");
	win_size_ = d.size[0] < kWindow ? d.size[0] : kWindow;
	win_ = (volatile u8 *)map_phys(bar0, win_size_, PROT_READ | PROT_WRITE | PROT_NOCACHE);
	if (win_ == nullptr)
		return errstr("mmap_device_memory BAR0");
	bar1_ = bar1;
	bar1_size_ = d.size[1];
	log_msg("dsp: BAR0 window 0x%08llx (0x%x bytes), BAR1 0x%08llx; DSPP now 0x%03x",
	        (unsigned long long)bar0, win_size_, (unsigned long long)bar1, dspp());
	return "";
}

void Dm642::close()
{
	resume_nvts();
	if (regs_ != nullptr)
		munmap_device_memory((void *)regs_, pure::kPage);
	if (vp2_ != nullptr)
		munmap_device_memory((void *)vp2_, pure::kPage);
	if (win_ != nullptr)
		munmap_device_memory((void *)win_, win_size_);
	regs_ = nullptr;
	vp2_ = nullptr;
	win_ = nullptr;
	if (handle_ != nullptr)
		pci_detach_device(handle_);
	handle_ = nullptr;
}

u32 Dm642::dspp() const
{
	return regs_ != nullptr ? regs_[(kDsppOff & 0xfff) / 4] : 0;
}

void Dm642::dump_vp2(u32 *out, usize n) const
{
	for (usize i = 0; i < n && i < pure::kPage / 4; i++)
		out[i] = vp2_ != nullptr ? vp2_[i] : 0;
}

std::string Dm642::read_regs(u32 addr, u32 *out, usize n) const
{
	constexpr u32 kRegBase = 0x01800000;
	if (bar1_ == 0)
		return "not open";
	if (addr < kRegBase || (addr & 3) != 0 || addr - kRegBase + n * 4 > bar1_size_)
		return "outside BAR1";
	u32 off = addr - kRegBase;
	u32 page = off & ~(u32)(pure::kPage - 1);
	usize len = ((off - page) + n * 4 + pure::kPage - 1) & ~(pure::kPage - 1);
	volatile u32 *p = (volatile u32 *)map_phys(bar1_ + page, len, PROT_READ | PROT_NOCACHE);
	if (p == nullptr)
		return errstr("mmap_device_memory BAR1");
	for (usize i = 0; i < n; i++)
		out[i] = p[(off - page) / 4 + i];
	munmap_device_memory((void *)p, len);
	return "";
}

void Dm642::read_window(u32 off, u8 *out, u32 n) const
{
	for (u32 i = 0; i + 4 <= n && off + i + 4 <= win_size_; i += 4) {
		u32 v = *(volatile u32 *)(win_ + off + i);
		std::memcpy(out + i, &v, 4);
	}
}

std::string Dm642::paged_read(int nvts_pid, std::vector<DspReq> &reqs, unsigned *held_us)
{
	if (regs_ == nullptr || win_ == nullptr)
		return "not open";
	for (const DspReq &r : reqs)
		if ((r.addr & (kWindow - 1)) + r.n > win_size_ || (r.n & 3) != 0)
			return "a request crosses the window";
	if (nvts_pid <= 0)
		return "no devg-NVTS pid";
	volatile u32 &dspp_reg = regs_[(kDsppOff & 0xfff) / 4];
	stopped_pid = nvts_pid;
	if (kill(nvts_pid, SIGSTOP) != 0) {
		stopped_pid = -1;
		return errstr("SIGSTOP devg-NVTS");
	}
	unsigned t0 = log_us();
	u32 saved = dspp_reg;
	for (DspReq &r : reqs) {
		dspp_reg = (r.addr >> 22) & 0x3ff;
		u32 rb = dspp_reg;   // read back: the posted write is done
		(void)rb;
		r.got.resize(r.n);
		read_window(r.addr & (kWindow - 1), r.got.data(), r.n);
	}
	dspp_reg = saved;
	u32 back = dspp_reg;
	unsigned held = log_us() - t0;
	resume_nvts();
	if (held_us != nullptr)
		*held_us = held;
	if (back != saved)
		return "DSPP did not go back";
	return "";
}

std::string Dm642::paged_write(int nvts_pid, const std::vector<pure::WordPatch> &patches, bool back,
                               unsigned *held_us)
{
	if (regs_ == nullptr || win_ == nullptr)
		return "not open";
	for (const pure::WordPatch &p : patches)
		if ((p.addr & 3) != 0 || (p.addr & (kWindow - 1)) + 4 > win_size_)
			return "a word outside the window";
	if (nvts_pid <= 0)
		return "no devg-NVTS pid";
	volatile u32 &dspp_reg = regs_[(kDsppOff & 0xfff) / 4];
	auto word = [&](u32 addr) -> volatile u32 & {
		dspp_reg = (addr >> 22) & 0x3ff;
		u32 rb = dspp_reg;   // read back: the posted write is done
		(void)rb;
		return *(volatile u32 *)(win_ + (addr & (kWindow - 1)));
	};
	stopped_pid = nvts_pid;
	if (kill(nvts_pid, SIGSTOP) != 0) {
		stopped_pid = -1;
		return errstr("SIGSTOP devg-NVTS");
	}
	unsigned t0 = log_us();
	u32 saved = dspp_reg;
	std::string err;
	for (const pure::WordPatch &p : patches) {   // check all first: all or nothing
		u32 v = word(p.addr);
		if (v != p.old_v && v != p.new_v) {
			char b[160];
			std::snprintf(b, sizeof(b), "0x%08x %s holds 0x%08x (want 0x%08x or 0x%08x)", p.addr,
			              p.what.c_str(), v, p.old_v, p.new_v);
			err = b;
			break;
		}
	}
	unsigned bad = 0;
	if (err.empty()) {
		if (back) {
			for (usize i = patches.size(); i-- > 0;) {
				const pure::WordPatch &p = patches[i];
				volatile u32 &w = word(p.addr);
				w = p.old_v;
				bad += w != p.old_v;
			}
		} else {
			for (const pure::WordPatch &p : patches) {
				volatile u32 &w = word(p.addr);
				w = p.new_v;
				bad += w != p.new_v;
			}
		}
	}
	dspp_reg = saved;
	u32 dspp_back = dspp_reg;
	unsigned held = log_us() - t0;
	resume_nvts();
	if (held_us != nullptr)
		*held_us = held;
	if (err.empty() && bad != 0)
		err = std::to_string(bad) + " word(s) did not read back";
	if (err.empty() && dspp_back != saved)
		err = "DSPP did not go back";
	return err;
}

void resume_nvts()
{
	int p = Dm642::stopped_pid.exchange(-1);
	if (p > 0)
		kill(p, SIGCONT);
}

// ---- IomPage ----

std::string IomPage::find(int iom_pid)
{
	pid_ = iom_pid;
	matches_.clear();
	page_.assign(pure::kPage, 0);
	int fd = ::open(kIomFile, O_RDONLY);
	if (fd < 0)
		return errstr(kIomFile);
	isize got = pread(fd, page_.data(), pure::kPage, w_.page_off);
	if (got != (isize)pure::kPage) {
		::close(fd);
		return "short read of io-media's page";
	}
	if (!pure::iom_words_are(w_, page_.data(), w_.orig)) {
		::close(fd);
		return std::string("io-media's file doesn't hold ") + std::to_string(w_.orig) + " at the " +
		       w_.what + " word(s)";
	}

	// Our own shared mapping of the file's page: procnto keeps one copy of
	// the file's code for every process, so its physical address should be
	// io-media's. mem_offset64 with NOFD gives the physical address
	// (posix_mem_offset64 gives the file offset). No RAM scan: a cached
	// read of all RAM froze the unit.
	void *m = mmap(nullptr, pure::kPage, PROT_READ, MAP_SHARED, fd, w_.page_off);
	::close(fd);
	if (m == MAP_FAILED)
		return errstr("mmap io-media's page");
	g_sink = *(volatile const u8 *)m;   // fault it in
	off64_t phys = 0;
	usize contig = 0;
	int rc = mem_offset64(m, NOFD, pure::kPage, &phys, &contig);
	int e = errno;
	bool map_alt = false;
	bool same_file = pure::iom_page_matches(w_, (const u8 *)m, page_.data(), 800, &map_alt);
	munmap(m, pure::kPage);
	log_msg("page 0x%x (%s): mem_offset64 rc=%d (%s) phys 0x%08llx contig %u; mapping %s the file",
	        w_.page_off, w_.what, rc,
	        rc == 0 ? "ok" : std::strerror(e), (unsigned long long)phys, (unsigned)contig,
	        !same_file ? "DIFFERS FROM" : map_alt ? "already 800 vs" : "equals");
	if (rc != 0)
		return std::string("mem_offset64: ") + std::strerror(e);

	std::vector<pure::Range> ram;
	std::string asinfo = std::string("/tmp/v800_asinfo.txt");
	if (proc_shell(asinfo.c_str(), 5, "pidin syspage=asinfo") >= 0) {
		if (FILE *f = std::fopen(asinfo.c_str(), "r")) {
			std::string text;
			char b[256];
			while (std::fgets(b, sizeof(b), f) != nullptr)
				text += b;
			std::fclose(f);
			ram = pure::parse_asinfo(text);
		}
		unlink(asinfo.c_str());
	}
	if (ram.empty())
		ram = pure::default_ram();
	if ((phys & (pure::kPage - 1)) != 0 || !pure::in_ranges(ram, (u64)phys, pure::kPage))
		return "mem_offset64 gave an address outside RAM";

	// The one page, uncached (no cache lines of ours left behind)
	const u8 *p = (const u8 *)map_phys((u64)phys, pure::kPage, PROT_READ | PROT_NOCACHE);
	if (p == nullptr)
		return errstr("mmap_device_memory page");
	bool phys_alt = false;
	bool same = pure::iom_page_matches(w_, p, page_.data(), 800, &phys_alt);
	munmap_device_memory((void *)p, pure::kPage);
	log_msg("page 0x%x: 0x%08llx uncached %s io-media's file page", w_.page_off, (unsigned long long)phys,
	        !same ? "DIFFERS FROM" : phys_alt ? "already 800 vs" : "equals");
	if (!same)
		return "the physical page differs from the file";
	matches_.push_back((u64)phys);
	return "";
}

std::string IomPage::read_live(u16 out[3]) const
{
	char path[64];
	std::snprintf(path, sizeof(path), "/proc/%d/as", pid_);
	int fd = ::open(path, O_RDONLY);
	if (fd < 0)
		return errstr(path);
	std::string err;
	for (u32 i = 0; i < 3; i++)
		out[i] = 0;
	for (u32 i = 0; i < w_.n && err.empty(); i++) {
		u8 b[2] = {};
		if (pread(fd, b, 2, (off_t)w_.vaddr(i)) != 2)
			err = errstr("read /proc");
		out[i] = (u16)(b[0] | (b[1] << 8));
	}
	::close(fd);
	return err;
}

std::string IomPage::write_phys(u64 phys, u16 v)
{
	u8 *p = (u8 *)map_phys(phys, pure::kPage, PROT_READ | PROT_WRITE | PROT_NOCACHE);
	if (p == nullptr)
		return errstr("mmap_device_memory page");
	u16 before[3];
	pure::iom_words(w_, p, before);
	bool ours = true;
	for (u32 i = 0; i < w_.n; i++)
		ours = ours && (before[i] == w_.orig || before[i] == 800);
	if (!ours) {
		munmap_device_memory(p, pure::kPage);
		return "the page changed since the scan";
	}
	for (u32 i = 0; i < w_.n; i++)
		*(volatile u16 *)(p + w_.offs[i]) = v;
	bool ok = pure::iom_words_are(w_, p, v);
	munmap_device_memory(p, pure::kPage);
	thrash_cache();
	return ok ? "" : "the write did not stick";
}

std::string IomPage::set(u16 v)
{
	for (u64 m : matches_) {
		std::string err = write_phys(m, v);
		u16 live[3] = {};
		std::string rerr = err.empty() ? read_live(live) : "";
		log_msg("patch %s: 0x%08llx -> %u: %s; io-media now reads %u %u %u%s%s", w_.what,
		        (unsigned long long)m, v, err.empty() ? "written" : err.c_str(), live[0], live[1],
		        live[2], rerr.empty() ? "" : " ", rerr.c_str());
		if (err.empty() && rerr.empty() && live_is(v)) {
			active_phys_ = m;
			active_ = true;
			return "";
		}
		if (err.empty())
			write_phys(m, w_.orig);   // not io-media's copy: put it back at once
	}
	return "no RAM copy changed what io-media reads";
}

std::string IomPage::revert()
{
	if (!active_.exchange(false))
		return "";
	std::string err = write_phys(active_phys_, w_.orig);
	u16 live[3] = {};
	std::string rerr = read_live(live);
	log_msg("patch %s: back to %u at 0x%08llx: %s; io-media reads %u %u %u%s%s", w_.what, w_.orig,
	        (unsigned long long)active_phys_, err.empty() ? "ok" : err.c_str(), live[0], live[1],
	        live[2], rerr.empty() ? "" : " ", rerr.c_str());
	if (err.empty() && !live_is(w_.orig))
		err = "io-media still reads another value";
	if (!err.empty())
		active_ = true;   // still patched: cleanup tries again
	return err;
}

bool IomPage::live_is(u16 v) const
{
	u16 live[3] = {};
	if (!read_live(live).empty())
		return false;
	for (u32 i = 0; i < w_.n; i++)
		if (live[i] != v)
			return false;
	return true;
}

// ---- another process's memory: /proc/<pid>/as ----

std::string as_read(int pid, u32 addr, u8 *out, usize n)
{
	char path[64];
	std::snprintf(path, sizeof(path), "/proc/%d/as", pid);
	int fd = ::open(path, O_RDONLY);
	if (fd < 0)
		return errstr(path);
	isize got = pread(fd, out, n, (off_t)addr);
	int e = errno;
	::close(fd);
	if (got != (isize)n) {
		errno = got < 0 ? e : EIO;
		return errstr("read /proc as");
	}
	return "";
}

std::string as_read32(int pid, u32 addr, u32 *v)
{
	u8 b[4] = {};
	std::string err = as_read(pid, addr, b, 4);
	if (err.empty())
		*v = (u32)b[0] | ((u32)b[1] << 8) | ((u32)b[2] << 16) | ((u32)b[3] << 24);
	return err;
}

std::string as_write32(int pid, u32 addr, u32 v)
{
	char path[64];
	std::snprintf(path, sizeof(path), "/proc/%d/as", pid);
	int fd = ::open(path, O_RDWR);
	if (fd < 0)
		return errstr(path);
	u8 b[4] = {(u8)v, (u8)(v >> 8), (u8)(v >> 16), (u8)(v >> 24)};
	isize n = pwrite(fd, b, 4, (off_t)addr);
	int e = errno;
	::close(fd);
	if (n != 4) {
		errno = e;
		return errstr("write /proc as");
	}
	u32 back = 0;
	std::string err = as_read32(pid, addr, &back);
	if (err.empty() && back != v)
		err = "did not read back";
	return err;
}

std::string as_maps(int pid, std::vector<Seg> &out)
{
	constexpr int kMax = 512;
	static procfs_mapinfo raw[kMax];
	char path[64];
	std::snprintf(path, sizeof(path), "/proc/%d/as", pid);
	int fd = ::open(path, O_RDONLY);
	if (fd < 0)
		return errstr(path);
	int n = 0;
	int rc = devctl(fd, DCMD_PROC_MAPINFO, raw, sizeof(raw), &n);
	::close(fd);
	if (rc != EOK)
		return std::string(path) + ": MAPINFO: " + std::strerror(rc);
	out.clear();
	for (int i = 0; i < n && i < kMax; i++)
		out.push_back({(u64)raw[i].vaddr, (u64)raw[i].size, (u32)raw[i].flags});
	return "";
}

} // namespace hw

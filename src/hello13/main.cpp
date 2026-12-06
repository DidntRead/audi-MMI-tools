// hello13 - 800x480 through the DSP (docs/hw-vid-research.md)
//
// The DSP decodes and sends an 800x480 picture once it is patched in RAM,
// but the GPU's media port takes 720 samples a line: devg-NVMiniRM's
// capture record (SET_IMAGE_SIZE_IN, filled by io-media) says 720. The two
// tests run by default set that record's input width to 800 during a
// stream, keep the output at 720 (the port then scales 800 samples into
// today's 720-wide buffer: no buffer changes), and put it back 15 s later:
//
//   port720  on today's 720x480 signal (no DSP change). The register
//            path: +0x4f0 = 1600 bytes a line, +0x46c = 0x80011c71? The
//            picture squeezed with a dark strip at the right, slanted, or
//            unchanged?
//   port800  io-media's size check and the DSP set for 800 (in RAM, as
//            full800), the 800x480 stream at 30 fps, then the same record
//            change: do the clip's green left and red right edges appear?
//            Then all back, and 720 again.
//
// Answered, kept as evidence, run only when named (or with "all"):
//
//   gpu     read only: the GPU's media-port registers (0x200400-0x2004ff,
//           the capture of the DSP's video signal), idle
//   dsp     read only (devg-NVTS paused for a few ms): the DM642 over PCI.
//           VP2's registers (the video signal the DSP sends now), the
//           memory window at the page devg-NVTS left, then with DSPP
//           switched: the code page, the four decoder words of the 800
//           patch and the live NTSC / PAL port tables, each compared with
//           /etc/NvDspCodecs.elf
//   page    read only: where io-media-nvidia's capture-width page is in
//           physical RAM (mem_offset64 of our own mapping of the file),
//           that one page compared with the file
//   fps     a live 720x480 stream at 25, then 30 frames a second (Level
//           3's maximum: 40 500 macroblocks/s); lag, and the GPU's and VP2's
//           registers during each (PAL at 25, NTSC at 30?)
//   cap800  io-media's capture width 800: in its code (the page found by
//           `page`) and in the running renderer's capture object (its own
//           memory, /proc/<pid>/as). A short 25 fps stream makes io-media
//           restart its capture (it does so only when the TV standard
//           changes), then the 720x480 stream at 30 fps. Neither reaches
//           the media port on the unit.
//   full800 all four changes of docs/phone-mirroring.md 7.14: io-media's
//           size check and capture width, the DSP's decoder words, frame
//           pool pitch and NTSC port table (written over PCI), then an
//           800x480 stream at 30 fps (shown cut to ~720 columns). Then all
//           back, and 720 again.
//
// The driver films the screen and turns the main knob ONE click whenever
// the moving picture appears and at each change they see.
//
// Output: <sd>/var/hello13.log (every step, RESULT lines, the summary) and
// <sd>/var/hello13/ (register dumps, devg-NVMiniRM's mappings, pidin
// output, the system log).
//
// usage: hello13 <sd_path> [test,test,...|all]   (default: port720,port800)
#include "types.h"

extern "C" {
#include "ipc.h"
#include "lmgr.h"
#include "log.h"
#include "proc.h"
}
#include "quit.h"

#include "hw.h"
#include "hw_stream.h"
#include "csmp4.h"
#include "h264.h"
#include "pure.h"
#include "ui.h"
#include "vout.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <climits>
#include <cstdio>
#include <functional>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <sys/stat.h>
#include <unistd.h>

namespace {

constexpr unsigned kWatchdogS = 540;
constexpr unsigned kIntroMs = 12000;
constexpr unsigned kLabelMs = 7000;
constexpr unsigned kStartMs = 1000;     // play -> picture on
constexpr unsigned kPageMs = 15000;
constexpr const char *kClip720 = "c13_h264_480.h264";
constexpr const char *kClip800 = "c13_h264_800.h264";
constexpr const char *kDefaultTests = "port720,port800";
constexpr const char *kLivePath = "/dev/hello13/live.mp4";
constexpr const char *kFooter = "hello13 - 800 wide? Pull the SD card to stop.";

// DSP addresses (docs/phone-mirroring.md 7.14; cinit headers in the image)
constexpr u32 kDspText = 0x80780000;
constexpr u32 kCinitNtsc = 0x8096f908, kCinitPal = 0x8096f9a8;
struct DspWord {
	u32 addr;
	const char *what;
};
const DspWord kDecoderWords[] = {
	{0x80861b58, "decoder maxWidth 720 (MVK)"},
	{0x80861b44, "decoder maxHeight 576 (MVK)"},
	{0x809c0300, "SPS width limit 46 MBs (MVK)"},
	{0x8093c568, "output pitch 720"},
};

struct Test {
	const char *name;
	const char *title;
	const char *what;
};

const Test kTests[] = {
	{"port720", "720 video, capture 800 wide (about 1 min)",
	 "The 720x480 test video. After a few seconds the capture takes 800 samples a line (in RAM "
	 "only, put back 15 s later). Knob ONE click at each change you see. If the video or radio "
	 "stays broken afterwards, restart the MMI (MENU + main knob + top-right key)."},
	{"port800", "800x480 video, capture 800 wide (about 2.5 min)",
	 "The media service and the video processor are set for 800 wide (in RAM only, put back "
	 "afterwards). The 800x480 video, then the capture set to take 800 samples a line. Knob "
	 "ONE click at each change you see. If the video or radio stays broken afterwards, restart "
	 "the MMI (MENU + main knob + top-right key)."},
	{"gpu", "GPU media port (read only)", "Reads the GPU's capture registers. Nothing to do."},
	{"dsp", "DSP registers and memory (read only)",
	 "Reads the DSP's video port and part of its memory. The media service pauses for a few "
	 "milliseconds. Nothing to do."},
	{"page", "Find the media service's capture width in RAM (read only)",
	 "Looks up one page of the media service. Nothing to do."},
	{"fps", "720x480 video at 25, then 30 frames a second (about 1.5 min)",
	 "Two test videos, 30 s each. Turn the main knob ONE click when the moving picture appears. "
	 "Say out loud if one of them stutters, jumps or lags behind its counter."},
	{"cap800", "Capture 800 wide (about 1.5 min)",
	 "The media service is set to capture 800 wide (in RAM only, put back afterwards). A short "
	 "video at 25 frames a second first, then the 720x480 video: LOOK AT THE RIGHT EDGE. Then "
	 "the normal width and the video once more. If the video or radio stays broken afterwards, "
	 "restart the MMI (MENU + main knob + top-right key)."},
	{"full800", "800x480 at 30 frames a second (about 2 min)",
	 "The media service and the video processor are set for 800 wide (in RAM only, put back "
	 "afterwards). A short 720 video first (it may look skewed: expected), then the 800x480 "
	 "video. Then everything back and the normal video once more. If the video or radio stays "
	 "broken afterwards, restart the MMI (MENU + main knob + top-right key)."},
};

const char *sd_path;
std::mutex knob_mu;
std::vector<unsigned> knob_times;
std::vector<std::string> summary;

hw::Gpu gpu;
hw::Dm642 dsp;
hw::IomPage cap_page(pure::kIomCapWidth);    // io-media's capture width words
hw::IomPage size_page(pure::kIomSizeCheck);  // io-media's size check
u32 last_pme[hw::kPmeWords];                 // the last media port sample
bool have_pme = false;

// The renderer's capture object in io-media's memory (pure.h)
struct CapObj {
	u32 r = 0;                            // the renderer
	u32 w[pure::kCapSlots] = {};          // what each config's +0x34 held before we wrote
	u32 rect_w[pure::kCapSlots] = {};     // ... and +0x18
	bool set[pure::kCapSlots] = {};       // written by us
	std::atomic<bool> active{false};
};
CapObj cap_obj;

// DSP words written by full800, for the way back
std::vector<pure::WordPatch> dsp_applied;
std::atomic<bool> dsp_active{false};
int nvts_pid = -1;
std::vector<u8> dsp_elf;
std::vector<pure::DspRecord> dsp_recs;
std::vector<pure::Known> known;          // NTSC/PAL port table words
int iom_pid = -1;

void on_key(int, u32 ms, const u8 *, int, void *)
{
	std::lock_guard<std::mutex> lock(knob_mu);
	knob_times.push_back(ms);
}

std::vector<unsigned> knobs_since(unsigned t0)
{
	std::lock_guard<std::mutex> lock(knob_mu);
	std::vector<unsigned> out;
	for (unsigned t : knob_times)
		if (t >= t0)
			out.push_back(t - t0);
	return out;
}

std::string out_path(const char *name)
{
	return std::string(var_dir(sd_path)) + "/hello13/" + name;
}

bool sleep_quit(unsigned ms)
{
	unsigned t0 = log_ms();
	while (!quit::stopping()) {
		unsigned now = log_ms();
		if (now - t0 >= ms)
			return false;
		unsigned left = ms - (now - t0);
		usleep((left > 50 ? 50 : left) * 1000);
	}
	return true;
}

std::string hex32(u32 v)
{
	char b[16];
	std::snprintf(b, sizeof(b), "0x%08x", (unsigned)v);
	return b;
}

// ---- the DSP image (/etc/NvDspCodecs.elf on the unit) ----

std::string load_dsp_image()
{
	if (!dsp_recs.empty())
		return "";
	const char *paths[] = {"/etc/NvDspCodecs.elf", "/mnt/efs-system/etc/NvDspCodecs.elf"};
	for (const char *p : paths) {
		FILE *f = std::fopen(p, "rb");
		if (f == nullptr)
			continue;
		dsp_elf.clear();
		u8 buf[65536];
		usize n;
		while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0)
			dsp_elf.insert(dsp_elf.end(), buf, buf + n);
		std::fclose(f);
		std::string err = pure::parse_dsp_image(dsp_elf, dsp_recs);
		log_msg("dsp image %s: %u bytes, %u records%s%s", p, (unsigned)dsp_elf.size(),
		        (unsigned)dsp_recs.size(), err.empty() ? "" : ": ", err.c_str());
		if (!err.empty())
			return err;
		pure::Cinit ntsc, pal;
		if (pure::dsp_cinit(dsp_elf, dsp_recs, kCinitNtsc, ntsc))
			pure::add_known_words(ntsc, "ntsc", known);
		if (pure::dsp_cinit(dsp_elf, dsp_recs, kCinitPal, pal))
			pure::add_known_words(pal, "pal", known);
		log_msg("dsp image: NTSC table -> 0x%08x (%u bytes), PAL table -> 0x%08x (%u bytes)",
		        ntsc.dest, ntsc.size, pal.dest, pal.size);
		return "";
	}
	return "no NvDspCodecs.elf";
}

// ---- register samples: the GPU's media port and VP2 ----

// The full dump goes to the file; the log gets only the lines that matter
// (known table values, the media port's size and scale words): each log
// line is an fsync, and this runs inside the stream's poll loop.
void sample_regs(const char *tag)
{
	std::string path = out_path((std::string("regs_") + tag + ".txt").c_str());
	FILE *f = std::fopen(path.c_str(), "w");
	unsigned lines = 0;
	std::vector<std::string> keep;
	auto out = [&](const std::string &line, bool log) {
		lines++;
		if (f != nullptr)
			std::fprintf(f, "%s\n", line.c_str());
		if (log)
			keep.push_back(line);
	};
	if (gpu.is_open()) {
		u32 w[hw::kPmeWords];
		gpu.dump(w);
		std::memcpy(last_pme, w, sizeof(w));
		have_pme = true;
		out("gpu media port 0x200400:", false);
		for (const std::string &l : pure::annotate(w, hw::kPmeWords, hw::kPmeFirst - 0x200000, {})) {
			bool key = l.find("+0x448 ") == 0 || l.find("+0x450 ") == 0 || l.find("+0x468 ") == 0 ||
			           l.find("+0x46c ") == 0 || l.find("+0x4f0 ") == 0;
			out("  pme " + l, key);
		}
	}
	if (dsp.is_open()) {
		u32 w[hw::kVp2Words];
		dsp.dump_vp2(w, hw::kVp2Words);
		out("dsp VP2 0x01cc0000 (DSPP now " + hex32(dsp.dspp()) + "):", false);
		for (const std::string &l : pure::annotate(w, hw::kVp2Words, 0, known))
			out("  vp2 " + l, l.find(" = ntsc") != std::string::npos ||
			                      l.find(" = pal") != std::string::npos);
	}
	if (f != nullptr)
		std::fclose(f);
	log_msg("  %s: %u register lines -> %s", tag, lines, path.c_str());
	for (const std::string &l : keep)
		log_msg("  %s %s", tag, l.c_str());
}

// ---- gpu / dsp / page ----

bool run_gpu()
{
	std::string err = gpu.open();
	if (!err.empty()) {
		log_msg("FAIL gpu: %s", err.c_str());
		summary.push_back("gpu: " + err);
		return !quit::stopping();
	}
	sample_regs("idle");
	summary.push_back("gpu: media port read (regs_idle.txt)");
	return !sleep_quit(1000);
}

// Window check at the page devg-NVTS left: up to 8 spots of 64 bytes from
// records in that page, compared with the image.
std::string window_check()
{
	u32 page = dsp.dspp() & 0x3ff;
	u32 base = page << 22;
	unsigned tried = 0, same = 0;
	for (const pure::DspRecord &r : dsp_recs) {
		if (tried >= 8)
			break;
		if (r.size < 64 || r.addr < base || r.addr - base >= hw::kWindow ||
		    r.addr - base + 64 > hw::kWindow)
			continue;
		u8 want[64], got[64];
		pure::dsp_read(dsp_elf, dsp_recs, r.addr, want, 64);
		dsp.read_window(r.addr - base, got, 64);
		bool eq = std::memcmp(want, got, 64) == 0;
		tried++;
		same += eq;
		log_msg("  window 0x%08x: %s (first word 0x%02x%02x%02x%02x, image 0x%02x%02x%02x%02x)",
		        r.addr, eq ? "same as the image" : "differs", got[3], got[2], got[1], got[0], want[3],
		        want[2], want[1], want[0]);
	}
	char b[96];
	std::snprintf(b, sizeof(b), "DSPP 0x%03x (0x%08x): %u of %u spots as in the image", page, base,
	              same, tried);
	return b;
}

bool run_dsp()
{
	std::string err = load_dsp_image();
	if (err.empty())
		err = dsp.open();
	if (!err.empty()) {
		log_msg("FAIL dsp: %s", err.c_str());
		summary.push_back("dsp: " + err);
		return !quit::stopping();
	}
	sample_regs("dsp_idle");
	std::string w = window_check();
	log_msg("RESULT dsp window: %s", w.c_str());
	summary.push_back("dsp window: " + w);

	int nvts = hw::find_pid("devg-NVTS", out_path("pidin_nvts.txt").c_str());
	log_msg("dsp: devg-NVTS pid %d", nvts);
	pure::Cinit ntsc, pal;
	pure::dsp_cinit(dsp_elf, dsp_recs, kCinitNtsc, ntsc);
	pure::dsp_cinit(dsp_elf, dsp_recs, kCinitPal, pal);
	std::vector<hw::DspReq> reqs;
	reqs.push_back({kDspText, 64, {}});
	for (const DspWord &d : kDecoderWords)
		reqs.push_back({d.addr, 4, {}});
	if (ntsc.dest != 0)
		reqs.push_back({ntsc.dest, (ntsc.size + 3) & ~3u, {}});
	if (pal.dest != 0)
		reqs.push_back({pal.dest, (pal.size + 3) & ~3u, {}});
	unsigned held = 0;
	err = dsp.paged_read(nvts, reqs, &held);
	log_msg("RESULT dsp paged: %s, devg-NVTS stopped %u us", err.empty() ? "read" : err.c_str(), held);
	if (!err.empty()) {
		summary.push_back("dsp paged: " + err);
		return !quit::stopping();
	}
	unsigned same = 0;
	for (usize i = 0; i < reqs.size(); i++) {
		const hw::DspReq &r = reqs[i];
		std::vector<u8> want(r.n);
		bool have = false;
		if (ntsc.dest != 0 && r.addr == ntsc.dest) {
			have = true;
			std::memcpy(want.data(), ntsc.data.data(), std::min<usize>(r.n, ntsc.data.size()));
		} else if (pal.dest != 0 && r.addr == pal.dest) {
			have = true;
			std::memcpy(want.data(), pal.data.data(), std::min<usize>(r.n, pal.data.size()));
		} else {
			have = pure::dsp_read(dsp_elf, dsp_recs, r.addr, want.data(), r.n);
		}
		bool eq = have && want == r.got;
		same += eq;
		const char *what = r.addr == kDspText ? "code page start"
		                 : r.addr == ntsc.dest ? "NTSC port table (live)"
		                 : r.addr == pal.dest  ? "PAL port table (live)"
		                                       : "";
		for (const DspWord &d : kDecoderWords)
			if (d.addr == r.addr)
				what = d.what;
		u32 got0 = 0, want0 = 0;
		std::memcpy(&got0, r.got.data(), 4);
		std::memcpy(&want0, want.data(), 4);
		log_msg("RESULT dsp 0x%08x %s: %s (0x%08x, image 0x%08x)", r.addr, what,
		        eq ? "as in the image" : "DIFFERS", got0, want0);
		if ((r.addr == ntsc.dest || r.addr == pal.dest) && r.n >= 4) {
			std::vector<u32> words(r.n / 4);
			std::memcpy(words.data(), r.got.data(), r.n);
			for (const std::string &l : pure::annotate(words.data(), words.size(), 0, known))
				log_msg("  %s %s", r.addr == ntsc.dest ? "ntsc" : "pal", l.c_str());
		}
	}
	char b[96];
	std::snprintf(b, sizeof(b), "dsp paged: %u of %u as in the image, NVTS held %u us", same,
	              (unsigned)reqs.size(), held);
	summary.push_back(b);
	return !sleep_quit(1000);
}

std::string ensure_iom_pid()
{
	if (iom_pid <= 0)
		iom_pid = hw::find_pid("io-media-nvidia", out_path("pidin_iom.txt").c_str());
	return iom_pid > 0 ? "" : "no io-media-nvidia";
}

std::string ensure_page(hw::IomPage &page)
{
	if (!page.matches().empty())
		return "";
	std::string err = ensure_iom_pid();
	return err.empty() ? page.find(iom_pid) : err;
}

bool run_page()
{
	std::string err = ensure_page(cap_page);
	u16 live[3] = {};
	std::string rerr = err.empty() ? cap_page.read_live(live) : "";
	log_msg("RESULT page: %s; %u match(es); io-media pid %d reads %u %u %u%s%s",
	        err.empty() ? "found" : err.c_str(), (unsigned)cap_page.matches().size(), iom_pid, live[0],
	        live[1], live[2], rerr.empty() ? "" : " ", rerr.c_str());
	std::string s = "page: " + (err.empty() ? std::to_string(cap_page.matches().size()) + " match(es)" : err);
	for (u64 m : cap_page.matches())
		s += " " + hex32((u32)m);
	summary.push_back(s);
	return !sleep_quit(1000);
}

// ---- the renderer's capture object (io-media's memory) ----

// The renderer's address (read once).
std::string cap_obj_find()
{
	std::string err = ensure_iom_pid();
	if (err.empty() && cap_obj.r == 0) {
		u32 r = 0;
		err = hw::as_read32(iom_pid, pure::kRendererPtr, &r);
		if (err.empty() && r == 0)
			err = "no renderer yet";
		if (err.empty())
			cap_obj.r = r;
	}
	return err;
}

// Logs the three configs and which one +0x728 points at; "" or what failed.
// +0x728 is followed only when it points at one of them: it is heap garbage
// until io-media's first video since boot.
std::string cap_obj_log(const char *when)
{
	std::string err = cap_obj_find();
	u32 cur = 0;
	if (err.empty())
		err = hw::as_read32(iom_pid, cap_obj.r + pure::kRendCapCur, &cur);
	if (!err.empty()) {
		log_msg("capture object %s: %s", when, err.c_str());
		return err;
	}
	int in_use = pure::cap_slot(cap_obj.r, cur);
	std::string s;
	for (u32 k = 0; k < pure::kCapSlots && err.empty(); k++) {
		const u32 offs[5] = {pure::kCapStd, pure::kCapRectW, pure::kCapRectH, pure::kCapW, pure::kCapH};
		u32 v[5] = {};
		u32 c = cap_obj.r + pure::kRendCap0 + k * pure::kCapStride;
		for (int i = 0; i < 5 && err.empty(); i++)
			err = hw::as_read32(iom_pid, c + offs[i], &v[i]);
		char b[96];
		std::snprintf(b, sizeof(b), "; [%u]%s std %u rect %u x %u size %u x %u", (unsigned)k,
		              (int)k == in_use ? "*" : "", (unsigned)v[0], (unsigned)v[1], (unsigned)v[2],
		              (unsigned)v[3], (unsigned)v[4]);
		s += b;
	}
	log_msg("capture object %s: renderer 0x%08x, +0x728 = 0x%08x (%s)%s%s%s", when, cap_obj.r, cur,
	        in_use >= 0 ? "config in use *" : "not a config: no video since boot?", s.c_str(),
	        err.empty() ? "" : "; ", err.c_str());
	return err;
}

// +0x34 (and +0x18 when it is the same) of every config that looks like a
// capture to v; v = 0: back to what they held. The configs sit inside the
// renderer at fixed offsets, so +0x728 is never needed. Returns "" or what
// failed; *n = configs written.
std::string cap_obj_set(u32 v, unsigned *n = nullptr)
{
	if (n)
		*n = 0;
	if (v == 0 && !cap_obj.active.exchange(false))
		return "";
	std::string err = v != 0 ? cap_obj_find() : "";
	for (u32 k = 0; k < pure::kCapSlots && err.empty(); k++) {
		u32 c = cap_obj.r + pure::kRendCap0 + k * pure::kCapStride;
		if (v != 0 && !cap_obj.set[k]) {
			u32 h = 0;
			err = hw::as_read32(iom_pid, c + pure::kCapW, &cap_obj.w[k]);
			if (err.empty())
				err = hw::as_read32(iom_pid, c + pure::kCapH, &h);
			if (err.empty())
				err = hw::as_read32(iom_pid, c + pure::kCapRectW, &cap_obj.rect_w[k]);
			if (!err.empty())
				break;
			if (cap_obj.w[k] != 720 || !pure::cap_size_ok(cap_obj.w[k], h)) {
				log_msg("capture object [%u]: size %u x %u, left alone", (unsigned)k,
				        (unsigned)cap_obj.w[k], (unsigned)h);
				continue;
			}
		}
		if (v == 0 && !cap_obj.set[k])
			continue;
		bool rect = cap_obj.rect_w[k] == cap_obj.w[k];   // the rectangle follows the size
		u32 w = v != 0 ? v : cap_obj.w[k], rw = v != 0 ? v : cap_obj.rect_w[k];
		err = hw::as_write32(iom_pid, c + pure::kCapW, w);
		if (err.empty() && rect)
			err = hw::as_write32(iom_pid, c + pure::kCapRectW, rw);
		log_msg("capture object [%u]: size width -> %u, rect width %s %u: %s", (unsigned)k, w,
		        rect ? "->" : "stays", rect ? rw : cap_obj.rect_w[k], err.empty() ? "ok" : err.c_str());
		if (err.empty()) {
			cap_obj.set[k] = v != 0;
			if (n)
				(*n)++;
		}
	}
	bool any = false;
	for (u32 k = 0; k < pure::kCapSlots; k++)
		any = any || cap_obj.set[k];
	cap_obj.active = any;   // v = 0 with an error: cleanup tries again
	return err;
}

// ---- devg-NVMiniRM's capture records (pure.h) ----

struct Rm {
	int pid = -1;
	std::vector<u32> at;              // the records found
	std::atomic<bool> active{false};  // some may hold 800
	unsigned rewrites = 0;            // found back at 720 while held
};
Rm rm;

u32 pme_word(const u32 *w, u32 reg) { return w[(reg - hw::kPmeFirst) / 4]; }

std::string rec_str(u32 a)
{
	u32 w[pure::kRecWords] = {};
	std::string err;
	for (u32 i = 0; i < pure::kRecWords && err.empty(); i++)
		err = hw::as_read32(rm.pid, a + 4 * i, &w[i]);
	char b[160];
	std::snprintf(b, sizeof(b), "0x%08x: in %u x %u, out %u x %u, offset 0x%x, pitch 0x%x%s%s",
	              (unsigned)a, (unsigned)w[0], (unsigned)w[1], (unsigned)w[2], (unsigned)w[3],
	              (unsigned)w[4], (unsigned)w[5], err.empty() ? "" : ": ", err.c_str());
	return b;
}

// Scans devg-NVMiniRM's private writable RAM for the records of a capture
// with this pitch (the media port's +0x448). Its mappings go to
// rm_maps.txt.
std::string rm_find(u32 pitch)
{
	if (rm.pid <= 0)
		rm.pid = hw::find_pid("devg-NVMiniRM", out_path("pidin_rm.txt").c_str());
	if (rm.pid <= 0)
		return "no devg-NVMiniRM";
	std::vector<hw::Seg> segs;
	std::string err = hw::as_maps(rm.pid, segs);
	if (!err.empty())
		return err;
	if (FILE *f = std::fopen(out_path("rm_maps.txt").c_str(), "w")) {
		for (const hw::Seg &g : segs)
			std::fprintf(f, "0x%08llx +0x%08llx flags 0x%08x%s\n", (unsigned long long)g.vaddr,
			             (unsigned long long)g.size, (unsigned)g.flags,
			             pure::rm_seg_ok(g.flags, g.size) ? " scanned" : "");
		std::fclose(f);
	}
	rm.at.clear();
	u64 bytes = 0;
	unsigned nseg = 0, bad = 0;
	std::vector<u8> buf;
	for (const hw::Seg &g : segs) {
		if (!pure::rm_seg_ok(g.flags, g.size))
			continue;
		nseg++;
		buf.assign((usize)g.size, 0);
		for (u64 off = 0; off < g.size; off += 65536) {   // a piece that can't be read stays 0
			usize n = (usize)std::min<u64>(65536, g.size - off);
			if (!hw::as_read(rm.pid, (u32)(g.vaddr + off), buf.data() + off, n).empty())
				bad++;
		}
		bytes += g.size;
		for (u32 a : pure::rm_find_recs(buf.data(), buf.size(), (u32)g.vaddr, pitch))
			rm.at.push_back(a);
	}
	log_msg("devg-NVMiniRM pid %d: %u of %u mappings scanned (%u KB, %u pieces unreadable), "
	        "%u record(s) with pitch 0x%x", rm.pid, nseg, (unsigned)segs.size(),
	        (unsigned)(bytes >> 10), bad, (unsigned)rm.at.size(), (unsigned)pitch);
	for (u32 a : rm.at)
		log_msg("  record %s", rec_str(a).c_str());
	if (rm.at.size() > pure::kRecMax) {
		rm.at.clear();
		return "more records than capture buffers: too unsure to write";
	}
	return rm.at.empty() ? "no capture record found" : "";
}

// Every record whose input width is `from` to `to`; *n = written.
std::string rm_set(u32 from, u32 to, unsigned *n)
{
	*n = 0;
	std::string err;
	for (u32 a : rm.at) {
		u32 w = 0;
		std::string e = hw::as_read32(rm.pid, a + pure::kRecInW, &w);
		if (e.empty() && w == from)
			e = hw::as_write32(rm.pid, a + pure::kRecInW, to);
		if (e.empty() && w == from)
			(*n)++;
		if (!e.empty() && err.empty())
			err = hex32(a) + ": " + e;
	}
	return err;
}

// SIZE_IN width 800 (during a stream, so the records are there).
std::string rm_on()
{
	if (!gpu.is_open())
		return "no GPU";
	u32 w[hw::kPmeWords];
	gpu.dump(w);
	std::string err = rm_find(pme_word(w, 0x200448));
	if (!err.empty())
		return err;
	rm.rewrites = 0;
	rm.active = true;
	unsigned n = 0;
	err = rm_set(720, 800, &n);
	log_msg("RESULT rm 800: %u of %u record(s) set to 800 in%s%s", n, (unsigned)rm.at.size(),
	        err.empty() ? "" : "; ", err.c_str());
	for (u32 a : rm.at)
		log_msg("  record %s", rec_str(a).c_str());
	return err.empty() && n == 0 ? "no record held 720" : err;
}

// Once a second while on: io-media may send SIZE_IN again.
void rm_hold()
{
	if (!rm.active)
		return;
	unsigned n = 0;
	rm_set(720, 800, &n);
	if (n > 0 && rm.rewrites++ < 5)
		log_msg("rm: %u record(s) were back at 720 (io-media sent SIZE_IN again?), set to 800 again", n);
}

// Back to 720. Safe to repeat, also from quit's hard path.
std::string rm_revert()
{
	if (!rm.active.exchange(false))
		return "";
	unsigned n = 0;
	std::string err = rm_set(800, 720, &n);
	log_msg("RESULT rm revert: %u record(s) back to 720%s%s", n, err.empty() ? "" : "; ",
	        err.empty() ? "" : err.c_str());
	if (!err.empty()) {
		rm.active = true;   // cleanup tries again
		summary.push_back("rm revert: " + err);
	}
	return err;
}

// ---- the live stream ----

struct Clip {
	const char *name;
	std::vector<u8> data;
	std::vector<h264::Range> frames;
	std::vector<u8> sps, pps;
	u32 sample_size = 0;
};
Clip clip720{kClip720, {}, {}, {}, {}, 0};
Clip clip800{kClip800, {}, {}, {}, {}, 0};

std::string load_clip(Clip &clip)
{
	if (!clip.frames.empty())
		return "";
	std::string path = std::string(sd_path) + "/clips/" + clip.name;
	FILE *f = std::fopen(path.c_str(), "rb");
	if (f == nullptr)
		return path + ": " + std::strerror(errno);
	u8 buf[65536];
	usize n;
	while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0)
		clip.data.insert(clip.data.end(), buf, buf + n);
	std::fclose(f);
	clip.frames = h264::split_access_units(clip.data.data(), clip.data.size());
	usize biggest = 0;
	for (const h264::Range &r : clip.frames) {
		usize bytes = 0;
		for (const h264::Nal &nal : h264::split_annexb(clip.data.data() + r.begin, r.end - r.begin)) {
			if (nal.type() == h264::kSps && clip.sps.empty())
				clip.sps.assign(nal.p, nal.p + nal.n);
			if (nal.type() == h264::kPps && clip.pps.empty())
				clip.pps.assign(nal.p, nal.p + nal.n);
			if (nal.type() != h264::kAud)
				bytes += 4 + nal.n;
		}
		biggest = std::max(biggest, bytes);
	}
	if (clip.sps.empty() || clip.pps.empty() || clip.frames.empty())
		return path + ": no SPS/PPS or no frames";
	clip.sample_size = (u32)((biggest + csmp4::kFillerMin + 4095) / 4096 * 4096);
	log_msg("clip %s: %u frames, biggest %u bytes, sample size %u", clip.name,
	        (unsigned)clip.frames.size(), (unsigned)biggest, clip.sample_size);
	return "";
}

struct Lags {
	std::vector<i64> v;
	void add(i64 x) { v.push_back(x); }
	std::string str() const
	{
		if (v.empty())
			return "none";
		std::vector<i64> s = v;
		std::sort(s.begin(), s.end());
		char b[96];
		std::snprintf(b, sizeof(b), "%lld/%lld/%lld ms (first %lld, last %lld)", (long long)s.front(),
		              (long long)s[s.size() / 2], (long long)s.back(), (long long)v.front(),
		              (long long)v.back());
		return b;
	}
};

// The clip's frames, looped, at fps from our own thread (as the receiver's
// USB thread pushes the phone's).
class Feeder {
public:
	Feeder(HwStream &hw, const Clip &clip, unsigned fps) : hw_(hw), clip_(clip), fps_(fps) {}
	~Feeder() { stop(); }
	void start()
	{
		t0_ = log_ms();
		thread_ = std::thread([this] {
			while (!stop_) {
				u64 due = (u64)(log_ms() - t0_) * fps_ / 1000 + 1;
				while (next_ < due && !stop_) {
					const h264::Range &r = clip_.frames[next_ % clip_.frames.size()];
					if (hw_.push(clip_.data.data() + r.begin, r.end - r.begin) == live::Push::Ok)
						pushed_++;
					else
						refused_++;
					next_++;
				}
				usleep(2000);
			}
		});
	}
	void stop()
	{
		stop_ = true;
		if (thread_.joinable())
			thread_.join();
	}
	u32 pushed() const { return pushed_; }
	u32 refused() const { return refused_; }

private:
	HwStream &hw_;
	const Clip &clip_;
	unsigned fps_;
	unsigned t0_ = 0;
	u64 next_ = 0;
	std::atomic<u32> pushed_{0}, refused_{0};
	std::atomic<bool> stop_{false};
	std::thread thread_;
};

// One live stream: watch_ms on screen, the registers sampled at sample_ms.
// tick(ms since play) runs on every turn of the loop once the graph plays.
bool play_live(const Clip &clip, const char *name, unsigned fps, unsigned watch_ms, unsigned sample_ms,
               const std::function<void(unsigned)> &tick = {})
{
	static unsigned graphs;
	HwOptions o;
	o.cfg.sps = clip.sps;
	o.cfg.pps = clip.pps;
	o.cfg.fps = fps;
	o.cfg.sample_size = clip.sample_size;
	o.cfg.declared = 600 * fps;
	o.cfg.ring_frames = std::min<u32>(128, std::max<u32>(16, (8u << 20) / o.cfg.sample_size));
	o.cfg.fill = true;
	o.path = kLivePath;
	char gname[48];
	std::snprintf(gname, sizeof(gname), "hello13_%d_%u", (int)getpid(), ++graphs);
	o.graph = gname;
	o.video_after_ms = kStartMs;

	HwStream hw;
	std::string err = hw.start(o);
	if (!err.empty()) {
		log_msg("FAIL %s: %s", name, err.c_str());
		summary.push_back(std::string(name) + ": " + err);
		return !quit::stopping();
	}
	Feeder feeder(hw, clip, fps);
	feeder.start();
	Lags lags;
	auto on_time = [&](unsigned, i64 pos) {
		i64 lag = hw.lag_ms(pos);
		if (lag != INT64_MIN)
			lags.add(lag);
	};
	const unsigned t_feed = log_ms();
	unsigned t_video = 0, last_stats = 0;
	bool sampled = false, stop = false;
	while (!stop) {
		err = hw.poll(on_time);
		if (!err.empty()) {
			log_msg("FAIL %s: %s", name, err.c_str());
			break;
		}
		if (hw.video_on() && t_video == 0)
			t_video = hw.video_ms();
		unsigned now = log_ms() - t_feed;
		if (now - last_stats >= 5000) {
			last_stats = now;
			live::Stats ls = hw.stream().stats();
			log_msg("  %s t=%4.1f s: pushed %u (+%u skips), refused %u, pos %lld ms, lag %lld ms", name,
			        now / 1000.0, ls.real, ls.skips, feeder.refused(),
			        (long long)hw.player().stats().max_pos_ms,
			        lags.v.empty() ? -1LL : (long long)lags.v.back());
		}
		if (hw.playing() && tick)
			tick(log_ms() - hw.play_ms());
		if (hw.playing() && !sampled && log_ms() - hw.play_ms() >= sample_ms) {
			sampled = true;
			sample_regs(name);
		}
		if (hw.playing() && log_ms() - hw.play_ms() >= kStartMs + watch_ms)
			break;
		if (!hw.playing() && now > 10000) {
			log_msg("FAIL %s: no graph after 10 s", name);
			break;
		}
		stop = sleep_quit(20);
	}
	feeder.stop();
	hw.poll(on_time);
	unsigned t_play = hw.play_ms();
	hw.stop();
	const PlayStats &ps = hw.player().stats();
	std::vector<unsigned> knobs = t_video ? knobs_since(t_video) : std::vector<unsigned>();
	std::string ks;
	for (unsigned k : knobs) {
		char b[24];
		std::snprintf(b, sizeof(b), "%s%.1f", ks.empty() ? "" : ",", (k + (t_video - t_play)) / 1000.0);
		ks += b;
	}
	log_msg("RESULT %s: fps=%u time_events=%u pos_ms=%lld errors=%u%s%s pushed=%u refused=%u "
	        "knob=%u at_s=[%s] lag=%s",
	        name, fps, ps.time_events, (long long)ps.max_pos_ms, ps.error_events,
	        ps.error_events ? " first: " : "", ps.first_error.c_str(), feeder.pushed(),
	        feeder.refused(), (unsigned)knobs.size(), ks.c_str(), lags.str().c_str());
	char line[200];
	std::snprintf(line, sizeof(line), "%s: %u fps, TIME %u, pos %.1f s, knob %u%s, lag %s", name, fps,
	              ps.time_events, ps.max_pos_ms < 0 ? 0.0 : ps.max_pos_ms / 1000.0,
	              (unsigned)knobs.size(), ps.error_events ? ", ERRORS" : "", lags.str().c_str());
	summary.push_back(line);
	return !quit::stopping();
}

bool label(const char *title, const char *what)
{
	ui::show(title, what, kFooter);
	bool stop = sleep_quit(kLabelMs);
	ui::hide();
	return !stop;
}

bool run_fps()
{
	std::string err = load_clip(clip720);
	if (!err.empty()) {
		log_msg("FAIL fps: %s", err.c_str());
		summary.push_back("fps: " + err);
		return !quit::stopping();
	}
	if (!label("1 of 2: 25 frames a second", "The 720x480 test video, 30 s. Knob ONE click when it "
	                                          "appears. Watch the counter: smooth?"))
		return false;
	if (!play_live(clip720, "fps25", 25, 30000, 12000))
		return false;
	if (!label("2 of 2: 30 frames a second", "The same video at 30 frames a second, 30 s. Knob ONE "
	                                          "click when it appears. Smooth? Smoother than before?"))
		return false;
	return play_live(clip720, "fps30", 30, 30000, 12000);
}

// The media port's line in bytes, from the last sample: 1440 = 720 wide.
std::string pme_line()
{
	if (!have_pme)
		return "no media port sample";
	u32 pitch = last_pme[(0x4f0 - 0x400) / 4], len = last_pme[(0x450 - 0x400) / 4];
	char b[128];
	std::snprintf(b, sizeof(b), "media port line %u bytes (%u wide), buffer %u bytes (%u lines)",
	              (unsigned)pitch, (unsigned)(pitch / 2), (unsigned)len,
	              pitch != 0 ? (unsigned)(len / pitch) : 0u);
	return b;
}

// The media port's line, scale and buffer from a sample: line 1440 = 720 wide.
std::string pme_regs(const u32 *w)
{
	char b[128];
	std::snprintf(b, sizeof(b), "line %u bytes (%u wide), scale 0x%08x, buffer %u bytes",
	              (unsigned)pme_word(w, 0x2004f0), (unsigned)(pme_word(w, 0x2004f0) / 2),
	              (unsigned)pme_word(w, 0x20046c), (unsigned)pme_word(w, 0x200450));
	return b;
}

// io-media restarts its capture only when the TV standard changes
// (0x081822e0): a few seconds at 25 fps (PAL) before each 30 fps (NTSC)
// stream.
bool kick(const char *name)
{
	return play_live(clip720, name, 25, 6000, 3000);
}

void undo_capture()
{
	if (!cap_page.active() && !cap_obj.active)
		return;
	std::string e1 = cap_obj_set(0);
	std::string e2 = cap_page.revert();
	if (e1.empty() && e2.empty() && !cap_page.active() && !cap_obj.active)
		log_msg("RESULT capture width revert: back to 720");
	if (!e1.empty() || !e2.empty()) {
		std::string s = e1 + (e1.empty() || e2.empty() ? "" : "; ") + e2;
		log_msg("RESULT capture width revert: %s", s.c_str());
		summary.push_back("capture width revert: " + s);
	}
}

// io-media's capture width to 800, code and object
std::string capture_800()
{
	std::string err = ensure_page(cap_page);
	if (err.empty())
		cap_obj_log("before");   // only logged: the kick's standard change copies the code's 800 in
	if (err.empty())
		err = cap_page.set(800);
	unsigned n = 0;
	std::string obj = err.empty() ? cap_obj_set(800, &n) : "";
	if (!obj.empty() || (err.empty() && n == 0))
		log_msg("WARN capture object: %s; the code patch alone",
		        obj.empty() ? "no config set to 800" : obj.c_str());
	return err;
}

bool run_cap800()
{
	if (!gpu.is_open())
		gpu.open();
	std::string err = load_clip(clip720);
	if (err.empty())
		err = capture_800();
	if (!err.empty()) {
		log_msg("FAIL cap800: %s", err.c_str());
		summary.push_back("cap800: " + err);
		undo_capture();
		return !quit::stopping();
	}
	summary.push_back("cap800: code " + hex32((u32)cap_page.patched_at()) + " set to 800" +
	                  (cap_obj.active ? " + object" : ", object not"));
	bool go = label("1 of 3: switching", "A few seconds of video at 25 frames a second so the media "
	                                     "service restarts its capture. Nothing to do.") &&
	          kick("kick25");
	cap_obj_log("after the 25 fps stream");
	go = go && label("2 of 3: capture 800 wide",
	                 "The 720x480 video, the media service capturing 800 wide. LOOK AT THE RIGHT "
	                 "EDGE (the red stripe) and say what you see: black or frozen strip on the "
	                 "right? Picture slanted, torn or garbled? Nothing at all? Knob ONE click when "
	                 "the video appears.") &&
	     play_live(clip720, "cap800", 30, 25000, 10000);
	cap_obj_log("after the 30 fps stream");
	std::string line = pme_line();
	log_msg("RESULT cap800 port: %s", line.c_str());
	summary.push_back("cap800 port: " + line);
	undo_capture();
	if (!go)
		return false;
	return label("3 of 3: normal width again", "The video at the normal capture width, after a "
	                                            "short 25 fps one. Normal again? Knob ONE click when "
	                                            "it appears.") &&
	       kick("back25") && play_live(clip720, "cap720", 30, 12000, 6000);
}

// ---- full800 ----

std::string ensure_dsp()
{
	std::string err = load_dsp_image();
	if (err.empty())
		err = dsp.open();
	if (err.empty() && nvts_pid <= 0)
		nvts_pid = hw::find_pid("devg-NVTS", out_path("pidin_nvts.txt").c_str());
	if (err.empty() && nvts_pid <= 0)
		err = "no devg-NVTS";
	return err;
}

// The DSP words: decoder + frame pool from the image, the live NTSC table.
std::string dsp_plan(std::vector<pure::WordPatch> &out)
{
	std::string err = pure::dsp800_code(dsp_elf, dsp_recs, out);
	pure::Cinit ntsc;
	if (err.empty() && !pure::dsp_cinit(dsp_elf, dsp_recs, kCinitNtsc, ntsc))
		err = "no NTSC table in the image";
	std::vector<hw::DspReq> reqs;
	if (err.empty()) {
		reqs.push_back({ntsc.dest, (ntsc.size + 3) & ~3u, {}});
		unsigned held = 0;
		err = dsp.paged_read(nvts_pid, reqs, &held);
	}
	if (err.empty()) {
		std::vector<u32> live(reqs[0].n / 4);
		std::memcpy(live.data(), reqs[0].got.data(), reqs[0].n);
		err = pure::ntsc800(live, ntsc.dest, out);
	}
	return err;
}

void undo_dsp()
{
	if (!dsp_active.exchange(false))
		return;
	unsigned held = 0;
	std::string err = dsp.paged_write(nvts_pid, dsp_applied, true, &held);
	log_msg("RESULT dsp revert: %s (%u words, devg-NVTS stopped %u us)", err.empty() ? "back" : err.c_str(),
	        (unsigned)dsp_applied.size(), held);
	if (!err.empty()) {
		summary.push_back("dsp revert: " + err);
		dsp_active = true;   // cleanup tries again
	}
}

void undo_all()
{
	rm_revert();
	undo_dsp();
	std::string err = size_page.revert();
	if (!err.empty())
		summary.push_back("size check revert: " + err);
	undo_capture();
}

// One 30 fps stream: SIZE_IN 800 from on_ms to off_ms (since play), the
// media port sampled before, while on and after.
bool port_stream(const Clip &clip, const char *name, unsigned on_ms, unsigned off_ms, unsigned watch_ms)
{
	bool on = false, off = false, s_on = false, s_off = false;
	unsigned last_hold = 0;
	u32 base[hw::kPmeWords] = {}, with[hw::kPmeWords] = {}, back[hw::kPmeWords] = {};
	bool have_base = false, have_with = false, have_back = false;
	std::string err;
	const std::string tag_on = std::string(name) + "_on", tag_off = std::string(name) + "_off";
	auto tick = [&](unsigned t) {
		if (!on && t >= on_ms) {
			on = true;
			last_hold = t;
			if (gpu.is_open()) {
				gpu.dump(base);
				have_base = true;
			}
			err = rm_on();
			log_msg("%s: SIZE_IN width 800 at %.1f s: %s", name, t / 1000.0, err.empty() ? "set" : err.c_str());
		}
		if (on && !off && t - last_hold >= 1000) {
			last_hold = t;
			rm_hold();
		}
		if (on && !s_on && t >= on_ms + 4000) {
			s_on = true;
			sample_regs(tag_on.c_str());
			std::memcpy(with, last_pme, sizeof(with));
			have_with = have_pme;
		}
		if (on && !off && t >= off_ms) {
			off = true;
			rm_revert();
		}
		if (off && !s_off && t >= off_ms + 3000) {
			s_off = true;
			sample_regs(tag_off.c_str());
			std::memcpy(back, last_pme, sizeof(back));
			have_back = have_pme;
		}
	};
	bool go = play_live(clip, name, 30, watch_ms, on_ms > 3000 ? on_ms - 3000 : 0, tick);
	rm_revert();   // the stream ended early
	std::string verdict;
	if (!err.empty())
		verdict = "not set: " + err;
	else if (!have_with)
		verdict = "no sample while set";
	else if (pme_word(with, 0x2004f0) == 1600)
		verdict = "the port took the 800 (line 1600 bytes)";
	else
		verdict = "the port stayed at " + std::to_string(pme_word(with, 0x2004f0)) + " bytes a line";
	if (rm.rewrites > 0)
		verdict += ", io-media sent 720 again " + std::to_string(rm.rewrites) + " time(s)";
	log_msg("RESULT %s port: %s", name, verdict.c_str());
	if (have_base)
		log_msg("RESULT %s port before: %s", name, pme_regs(base).c_str());
	if (have_with)
		log_msg("RESULT %s port with 800 in: %s (expected line 1600, scale 0x%08x)", name,
		        pme_regs(with).c_str(), (unsigned)pure::pme_hscale(800, 720));
	if (have_back)
		log_msg("RESULT %s port back: %s", name, pme_regs(back).c_str());
	summary.push_back(std::string(name) + " port: " + verdict);
	return go;
}

bool run_port720()
{
	if (!gpu.is_open())
		gpu.open();
	std::string err = load_clip(clip720);
	if (!err.empty()) {
		log_msg("FAIL port720: %s", err.c_str());
		summary.push_back("port720: " + err);
		return !quit::stopping();
	}
	return label("1 of 1: 720 video, capture 800",
	             "The 720x480 test video for 32 s. About 8 s after it appears, the capture takes 800 "
	             "samples a line: the picture may shrink with a dark strip at the right, slant, tear, "
	             "or not change. About 15 s later it goes back. Knob ONE click at each change, and "
	             "say what you see.") &&
	       port_stream(clip720, "port720", 9000, 24000, 32000);
}

bool run_port800()
{
	if (!gpu.is_open())
		gpu.open();
	std::string err = load_clip(clip720);
	if (err.empty())
		err = load_clip(clip800);
	if (err.empty())
		err = ensure_dsp();
	std::vector<pure::WordPatch> plan;
	if (err.empty())
		err = dsp_plan(plan);
	if (err.empty())
		err = ensure_page(size_page);
	if (err.empty())
		err = size_page.set(800);
	if (!err.empty()) {
		log_msg("FAIL port800: %s", err.c_str());
		summary.push_back("port800: " + err);
		undo_all();
		return !quit::stopping();
	}
	// The kick runs before the DSP is touched: VideoStart rebuilds the video
	// port from the table on every stream (0x8085fd3c -> 0x8081f2a4), but the
	// frame pool is cleared with the pool pitch x 576 lines for PAL
	// (0x808602e4): an 800 pitch would run past PAL's 720-pitch frames.
	bool go = label("1 of 3: switching", "A few seconds of the 720 video at 25 frames a second so "
	                                     "the media service restarts its capture. Nothing to do.") &&
	          kick("kick25");
	if (go) {
		for (const pure::WordPatch &p : plan)
			log_msg("dsp 0x%08x %s: 0x%08x -> 0x%08x", p.addr, p.what.c_str(), p.old_v, p.new_v);
		unsigned held = 0;
		dsp_applied = plan;
		dsp_active = true;
		err = dsp.paged_write(nvts_pid, plan, false, &held);
		log_msg("RESULT dsp 800: %s (%u words, devg-NVTS stopped %u us)",
		        err.empty() ? "written" : err.c_str(), (unsigned)plan.size(), held);
		if (!err.empty() && err.find(" holds ") != std::string::npos)
			dsp_active = false;   // the check failed: nothing was written
		if (!err.empty()) {
			summary.push_back("port800: dsp " + err);
			go = false;
		} else {
			summary.push_back("port800: io-media + " + std::to_string(plan.size()) +
			                  " DSP words set for 800");
		}
	}
	go = go && label("2 of 3: 800x480 video, capture 800",
	                 "The 800x480 test video for 34 s: green stripe at the left edge, red at the "
	                 "right. First cut as before (no red edge). About 9 s after it appears the "
	                 "capture takes 800 samples a line: do both edge stripes appear, the whole "
	                 "picture a little squeezed? Slanted, torn, black? About 16 s later it goes "
	                 "back. Knob ONE click at each change.") &&
	     port_stream(clip800, "port800", 10000, 26000, 34000);
	undo_all();
	if (!go)
		return false;
	return label("3 of 3: all back", "Everything set back; the normal video after a short 25 fps "
	                                  "one. Normal again? Knob ONE click when it appears.") &&
	       kick("back25") && play_live(clip720, "after720", 30, 12000, 6000);
}

bool run_full800()
{
	if (!gpu.is_open())
		gpu.open();
	std::string err = load_clip(clip720);
	if (err.empty())
		err = load_clip(clip800);
	if (err.empty())
		err = ensure_dsp();
	std::vector<pure::WordPatch> plan;
	if (err.empty())
		err = dsp_plan(plan);
	if (err.empty())
		err = ensure_page(size_page);
	if (err.empty())
		err = size_page.set(800);
	if (err.empty())
		err = capture_800();
	if (!err.empty()) {
		log_msg("FAIL full800: %s", err.c_str());
		summary.push_back("full800: " + err);
		undo_all();
		return !quit::stopping();
	}
	// The kick runs before the DSP is touched: VideoStart rebuilds the video
	// port from the table on every stream (0x8085fd3c -> 0x8081f2a4), but the
	// frame pool is cleared with the pool pitch x 576 lines for PAL
	// (0x808602e4): an 800 pitch would run past PAL's 720-pitch frames.
	bool go = label("1 of 3: switching", "A few seconds of the 720 video at 25 frames a second so "
	                                     "the media service restarts its capture. Nothing to do.") &&
	          kick("kick25");
	if (go) {
		for (const pure::WordPatch &p : plan)
			log_msg("dsp 0x%08x %s: 0x%08x -> 0x%08x", p.addr, p.what.c_str(), p.old_v, p.new_v);
		unsigned held = 0;
		dsp_applied = plan;
		dsp_active = true;
		err = dsp.paged_write(nvts_pid, plan, false, &held);
		log_msg("RESULT dsp 800: %s (%u words, devg-NVTS stopped %u us)",
		        err.empty() ? "written" : err.c_str(), (unsigned)plan.size(), held);
		if (!err.empty() && err.find(" holds ") != std::string::npos)
			dsp_active = false;   // the check failed: nothing was written
		if (!err.empty()) {
			summary.push_back("full800: dsp " + err);
			go = false;
		} else {
			summary.push_back("full800: io-media + " + std::to_string(plan.size()) +
			                  " DSP words set for 800");
		}
	}
	go = go && label("2 of 3: 800x480 at 30 frames a second",
	                 "The 800x480 test video: green stripe at the left edge, red at the right. Is "
	                 "all of it there, sharp, not stretched? Skewed, torn, black? Knob ONE click "
	                 "when the video appears.") &&
	     play_live(clip800, "full800", 30, 30000, 12000);
	cap_obj_log("after the 800 stream");
	std::string line = pme_line();
	log_msg("RESULT full800 port: %s", line.c_str());
	summary.push_back("full800 port: " + line);
	undo_all();
	if (!go)
		return false;
	return label("3 of 3: all back", "Everything set back; the normal video after a short 25 fps "
	                                  "one. Normal again? Knob ONE click when it appears.") &&
	       kick("back25") && play_live(clip720, "after720", 30, 12000, 6000);
}

bool run_test(int n, int total, const Test &t)
{
	char title[120];
	std::snprintf(title, sizeof(title), "Test %d/%d: %s", n, total, t.title);
	log_msg("== test %d/%d %s: %s", n, total, t.name, t.title);
	ui::show(title, t.what, kFooter);
	if (sleep_quit(kLabelMs))
		return false;
	ui::hide();
	if (std::strcmp(t.name, "port720") == 0)
		return run_port720();
	if (std::strcmp(t.name, "port800") == 0)
		return run_port800();
	if (std::strcmp(t.name, "gpu") == 0)
		return run_gpu();
	if (std::strcmp(t.name, "dsp") == 0)
		return run_dsp();
	if (std::strcmp(t.name, "page") == 0)
		return run_page();
	if (std::strcmp(t.name, "fps") == 0)
		return run_fps();
	if (std::strcmp(t.name, "cap800") == 0)
		return run_cap800();
	return run_full800();
}

bool selected(const char *only, const Test &t)
{
	if (only == nullptr)
		return true;
	std::string list = std::string(",") + only + ",";
	return list.find(std::string(",") + t.name + ",") != std::string::npos;
}

// Undo what must not be left behind: devg-NVTS stopped, io-media, the DSP
// and devg-NVMiniRM patched, our displayables on screen. Safe from quit's hard path.
void release_hw()
{
	hw::resume_nvts();
	if (!dsp_active && !size_page.active() && !cap_page.active() && !cap_obj.active && !rm.active)
		return;
	undo_all();
	if (dsp_active || size_page.active() || cap_page.active() || cap_obj.active || rm.active)
		log_msg("restore: NOT everything is back (see above): restart the MMI");
}

void release_screen()
{
	int cids[3] = {40, 16, 19};
	if (lm_open() != 0)
		return;
	lm_unregister_displayable(41);
	lm_unregister_displayable(40);
	log_msg("restore: lm_show_displayables(0, {40,16,19}): rc=%d", lm_show_displayables(0, cids, 3));
	lm_close();
}

} // namespace

int main(int argc, char *argv[])
{
	if (argc < 2) {
		std::fprintf(stderr, "usage: %s <sd_path> [test,test,...]\n", argv[0]);
		return 2;
	}
	sd_path = argv[1];
	const char *only = argc > 2 && argv[2][0] ? argv[2] : kDefaultTests;
	if (std::strcmp(only, "all") == 0)
		only = nullptr;

	mkdir(out_path("").c_str(), 0777);
	std::string logpath = std::string(var_dir(sd_path)) + "/hello13.log";
	if (log_open(logpath.c_str()) != 0)
		std::fprintf(stderr, "hello13: cannot open %s, logging to stdout only\n", logpath.c_str());
	log_msg("hello13 start, pid=%d%s%s", (int)getpid(), only ? ", only: " : "", only ? only : "");
	quit::Config qc;
	qc.sd_path = sd_path;
	qc.watchdog_s = kWatchdogS;
	qc.cleanup = [](bool hard) {
		release_hw();
		if (!hard)
			ui::hide();
		release_screen();
	};
	quit::start(qc);
	ipc_subscribe(8, on_key, nullptr, "hello13");

	std::vector<const Test *> run;
	for (const Test &t : kTests)
		if (selected(only, t))
			run.push_back(&t);
	char intro[600];
	std::snprintf(intro, sizeof(intro),
	              "Park the car, radio on, and film the screen. %u test(s), each with a screen "
	              "before it. Turn the main knob ONE click "
	              "whenever the moving test video appears, and say out loud what you see.\n\nIf "
	              "the radio, the video or the screen stays broken afterwards, restart the MMI "
	              "(MENU + main knob + top-right key).",
	              (unsigned)run.size());
	ui::show("hello13: 800 wide?", intro, kFooter);
	if (!sleep_quit(kIntroMs)) {
		ui::hide();
		int n = 0;
		for (const Test *t : run)
			if (!run_test(++n, (int)run.size(), *t))
				break;
	}
	release_hw();
	vout::close_all();
	log_msg("== system log after the tests -> %s: %s", out_path("slog.txt").c_str(),
	        proc_status_str(proc_shell(out_path("slog.txt").c_str(), 30, "sloginfo")));
	log_msg("== summary");
	for (const std::string &s : summary)
		log_msg("  %s", s.c_str());
	if (!quit::stopping()) {
		ui::show_list("hello13 results (also in hello13.log)",
		              summary.empty() ? std::vector<std::string>{"no test ran"} : summary);
		sleep_quit(kPageMs);
	}
	gpu.close();
	dsp.close();
	quit::finish();
	log_msg("hello13 exit (stop: %s)", quit::name(quit::poll()));
	log_close();
	return 0;
}

// hello13 - 800x480 through the DSP (docs/hw-vid-research.md)
//
// With the DSP patched for 800, the 800x480 picture is whole, sample for
// sample, in the DSP's frames and in the GPU's capture buffers, yet the
// panel shows it without its left ~12 columns and with a black band at the
// right; a 720 signal through the same capture shows whole. io-media's
// renderer fits every video into the output with an automatic source crop
// and black bars (0x08186f80, with RenderBlackBar); the trackplayer graph
// takes a custom rectangle instead (SETVIDEOPROPERTIES, common/iom.h). Its
// destination is scaled by 720 / the stream's width, and the panel hides the
// video layer's first ~10 columns (zoom); destination 12,0-889,480 puts
// all 800 columns on the panel (fit), squeezed into a 720-sample capture
// line. The tests run by default:
//
//   ana      nothing patched: the 800 ruler squeezed to 720x480
//            (anamorphic), io-media's own fit. The detail an unpatched unit
//            gives, to compare on film with w768's G and H.
//   w768     the DSP and io-media set for 800, the 800 ruler clip: G the
//            capture 800 -> 720 with fit's rectangle, H 800 -> 768 (the
//            widest line today's buffers hold) with src 0-768, I the same
//            capture with src 0-720. Does io-media take src past 720, and
//            are the 8-pixel columns sharper at 768?
//   lag      the DSP and io-media set for 800: the 800 ruler for 60 s with
//            SIZE_IN 800 only from 20 to 40 s, then twice 15 s with SIZE_IN
//            from 3 s. Lag per 5 s window and the frames io-media has not
//            read yet: does SIZE_IN add lag, or the start (some streams lag
//            ~570 ms instead of ~330 from their first frame)?
//
// Answered, kept as evidence, run only when named (or with "all"):
//
//   fit      SIZE_IN 800 and the 800 ruler clip; every 8 s a destination:
//            A 0-889 (1:1) loses the left columns under the panel's edge,
//            B 12-889 (squeezed ~1.4 %) shows both stripes, C/D/E (moved
//            right, x2 up to 905 taken) lose the red one, F auto.
//   zoom     the 720 ruler clip: a 2x zoom, the whole capture to the whole
//            output, a quarter-size output, auto. Then the 800 ruler clip
//            (DSP and io-media set for 800): the whole capture to dst
//            0-720 and 0-800, SIZE_IN 800, auto. The devctl acts; dst
//            0-800 on the 800 signal covers ~720 panel columns (= auto's
//            band), so the panel's width needs x2 ~889; the left ~10
//            columns are lost whenever x1 is 0, the 720 clip too.
//   ovl      the 720 ruler clip, then the DSP and io-media set for 800 (as
//            full800) and the 800 ruler clip. 4 s into each: four BAR0
//            pages read twice (the overlay PVIDEO 0x8000, the media port
//            0x200000, the CRTC 0x600000, the RAMDAC / flat panel 0x680000)
//            and the stable words that differ between 720 and 800 logged.
//            Then the DSP's h-sync moved (800..856, 832..856, 816..840
//            instead of 816..856), a 25 fps kick and the 800 clip each
//            time: does the missing left edge follow the sync? Then all
//            back, and 720 again (its registers compared with the first).
//            Neither the sync nor these pages explain the crop.
//   dump720 the 720 ruler clip through capture sizes 720, 800->720, 768
//           1:1; the media port, the DSP's register blocks, the capture
//           buffers (GPU BAR1) and the DSP's own frames read back
//   dump800 the same on the 800 signal, the NTSC default value magenta:
//           all 800 columns in the frames and the buffers, magenta only
//           below the picture
//   port720 the capture record's input width 800 on today's 720 signal:
//           the port takes it live (+0x4f0 1600 bytes, +0x46c 0x80011c71)
//           and squeezes 800 samples into the 720 buffer
//   port800 the same on the patched DSP's 800x480 signal: the right edge
//           appears, the left edge doesn't, a dark band at the right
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
// The driver films the screen and says out loud what they see; the film
// is the record of what the screen showed.
//
// Output: <sd>/var/hello13.log (every step, RESULT lines, the summary) and
// <sd>/var/hello13/ (register dumps, capture buffers vram_*.uyvy, DSP Y
// planes dspframe_*.y with their index files, devg-NVMiniRM's mappings,
// pidin output, the system log).
//
// usage: hello13 <sd_path> [test,test,...|all]   (default: ana,w768,lag)
#include "types.h"

extern "C" {
#include "iom.h"
#include "lmgr.h"
#include "log.h"
#include "proc.h"
}
#include "quit.h"

#include "v800_hw.h"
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

constexpr unsigned kWatchdogS = 660;
constexpr unsigned kIntroMs = 12000;
constexpr unsigned kLabelMs = 7000;
constexpr unsigned kStartMs = 1000;     // play -> picture on
constexpr unsigned kPageMs = 15000;
constexpr const char *kClip720 = "c13_h264_480.h264";
constexpr const char *kClip800 = "c13_h264_800.h264";
constexpr const char *kClipR720 = "c13r_h264_480.h264";   // the ruler clips
constexpr const char *kClipR800 = "c13r_h264_800.h264";
// the 800 ruler squeezed to 720x480 (anamorphic): what an unpatched unit can show
constexpr const char *kClipA720 = "c13a_h264_480.h264";
constexpr const char *kDefaultTests = "ana,w768,lag";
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
	{"ana", "the 800 picture squeezed to 720, nothing patched (about 40 s)",
	 "The 800 ruler video squeezed to 720 wide, played the normal way (nothing patched), "
	 "stretched back to the screen's width. 20 s. Film the bottom bands up close for a few "
	 "seconds: are the black / white columns sharp, even, or grey and uneven in places? Are the "
	 "numbers readable?"},
	{"w768", "800 wide, 720 vs 768 samples a line (about 2 min)",
	 "The media service and the video processor set for 800 wide (in RAM only, put back "
	 "afterwards), then the 800 ruler video for 46 s: G, H and I every 12 s (the letter is in "
	 "the log). Film the bottom bands up close for a few seconds at each, then both edges: "
	 "are the black / white columns sharper than in the test before? GREEN stripe at the left "
	 "whole? RED stripe at the right whole? If the video or radio stays broken afterwards, "
	 "restart the MMI (MENU + main knob + top-right key)."},
	{"lag", "800 wide, where the lag comes from (about 2.5 min)",
	 "The media service and the video processor set for 800 wide (in RAM only, put back "
	 "afterwards), then the 800 ruler video: once for 60 s, twice more for 15 s. Nothing to "
	 "watch for: the log measures it. If the video or radio stays broken afterwards, restart "
	 "the MMI (MENU + main knob + top-right key)."},
	{"fit", "800 wide to the panel's edges (about 2.5 min)",
	 "The media service and the video processor set for 800 wide (in RAM only, put back "
	 "afterwards), then the 800 ruler video for about a minute: the picture's size and place "
	 "change every 8 s. Film straight on with both screen edges in view. Each time say out "
	 "loud: GREEN stripe at the LEFT whole? RED stripe at the right whole? A black band "
	 "anywhere? If the video or radio stays broken afterwards, restart the MMI (MENU + main "
	 "knob + top-right key)."},
	{"zoom", "the media service's own picture rectangle (about 3.5 min)",
	 "The 720 ruler video: the picture changes every 6 s (2x zoom, normal, quarter size, "
	 "normal). Then the media service and the video processor set for 800 wide (in RAM only, "
	 "put back afterwards) and the 800 ruler video for about a minute: the picture changes "
	 "every 8 s. Each time say out loud: GREEN stripe and the \"0\" at the LEFT? RED stripe at "
	 "the right? A black band anywhere? If the video or radio stays broken afterwards, restart "
	 "the MMI (MENU + main knob + top-right key)."},
	{"ovl", "the overlay's registers, 720 vs 800, and the sync (about 3 min)",
	 "The 720 ruler video, then the media service and the video processor set for 800 wide (in "
	 "RAM only, put back afterwards) and the 800 ruler video four times, each with the video "
	 "processor's sync moved. Each time: is the GREEN stripe at the left there? A black band at "
	 "the right? If the video or radio stays broken afterwards, restart the MMI (MENU + main "
	 "knob + top-right key)."},
	{"dump720", "720 ruler video, the capture read back (about 1.5 min)",
	 "The 720x480 ruler video for 28 s. The capture changes twice (squeezed, then cut at the "
	 "right) and goes back; the picture is also read straight from memory. Then a short pause "
	 "while the video processor's memory is searched. Say what you see at each change."},
	{"dump800", "800x480 ruler video, the capture read back (about 3 min)",
	 "The media service and the video processor are set for 800 wide, and the video processor's "
	 "colour outside the picture is MAGENTA instead of black (in RAM only, put back afterwards). "
	 "The 800x480 ruler video for 28 s, the capture changing as before. Any magenta at the edges? "
	 "If the video or radio stays broken afterwards, restart the MMI (MENU + main knob + "
	 "top-right key)."},
	{"port720", "720 video, capture 800 wide (about 1 min)",
	 "The 720x480 test video. After a few seconds the capture takes 800 samples a line (in RAM "
	 "only, put back 15 s later). If the video or radio stays broken afterwards, restart the "
	 "MMI (MENU + main knob + top-right key)."},
	{"port800", "800x480 video, capture 800 wide (about 2.5 min)",
	 "The media service and the video processor are set for 800 wide (in RAM only, put back "
	 "afterwards). The 800x480 video, then the capture set to take 800 samples a line. If the "
	 "video or radio stays broken afterwards, restart the MMI (MENU + main knob + top-right "
	 "key)."},
	{"gpu", "GPU media port (read only)", "Reads the GPU's capture registers. Nothing to do."},
	{"dsp", "DSP registers and memory (read only)",
	 "Reads the DSP's video port and part of its memory. The media service pauses for a few "
	 "milliseconds. Nothing to do."},
	{"page", "Find the media service's capture width in RAM (read only)",
	 "Looks up one page of the media service. Nothing to do."},
	{"fps", "720x480 video at 25, then 30 frames a second (about 1.5 min)",
	 "Two test videos, 30 s each. Say out loud if one of them stutters, jumps or lags behind its counter."},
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

// The DSP's register blocks read through BAR1 by the dump tests: the
// external memory interface (SDRAM size), the pin configuration (which
// video ports are on) and the three video ports (control, capture and
// display registers). VP2's 0x01cc0000 is in the DSP's code; VP0 / VP1 are
// TI's 0x40000 spacing [inferred].
struct DspBlock {
	u32 addr;
	usize n;           // words
	const char *name, *tag;
	bool keep_zero;    // every word to the log (small blocks)
};
const DspBlock kDspBlocks[] = {
	{0x01800000, 9, "EMIFA (GBLCTL CECTL1 CECTL0 - CECTL2 CECTL3 SDCTL SDTIM SDEXT)", "emif", true},
	{0x01b3f000, 3, "PERCFG DEVSTAT JTAGID", "cfg", true},
	{0x01c40000, 0xc0, "VP0", "vp0", false},
	{0x01c80000, 0xc0, "VP1", "vp1", false},
	{0x01cc0000, 0xc0, "VP2", "vp2b", false},
};
bool dsp_blocks = false;   // only the dump tests read them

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
		if (dsp_blocks)
			for (const DspBlock &b : kDspBlocks) {
				std::vector<u32> v(b.n);
				std::string err = dsp.read_regs(b.addr, v.data(), b.n);
				out(std::string("dsp ") + b.name + " " + hex32(b.addr) + (err.empty() ? ":" : ": " + err),
				    !err.empty());
				if (!err.empty())
					continue;
				for (const std::string &l : pure::annotate(v.data(), b.n, 0, known, b.keep_zero))
					out(std::string("  ") + b.tag + " " + l,
					    b.keep_zero || l.find(" = ntsc") != std::string::npos ||
					        l.find(" = pal") != std::string::npos || l.find(" = 800 ") != std::string::npos);
			}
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
	// rm_size (the dump tests): what each record held, and the size wanted
	std::vector<u32> orig_in, orig_out;
	u32 want_in = 0, want_out = 0;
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

// Every record to in_w x out_w (widths; heights stay). The output shrinks
// first and grows last, so a record never asks the port to upscale (it
// can't, 0x080b3bb0). Each record's own old values when in_w is 0.
// *n = records written.
std::string rm_write_size(u32 in_w, u32 out_w, unsigned *n)
{
	*n = 0;
	std::string err;
	for (usize k = 0; k < rm.at.size(); k++) {
		u32 a = rm.at[k], ci = 0, co = 0;
		u32 wi = in_w != 0 ? in_w : rm.orig_in[k], wo = in_w != 0 ? out_w : rm.orig_out[k];
		std::string e = hw::as_read32(rm.pid, a + pure::kRecInW, &ci);
		if (e.empty())
			e = hw::as_read32(rm.pid, a + pure::kRecOutW, &co);
		if (e.empty() && (ci != wi || co != wo)) {
			if (wo < co) {
				e = hw::as_write32(rm.pid, a + pure::kRecOutW, wo);
				if (e.empty())
					e = hw::as_write32(rm.pid, a + pure::kRecInW, wi);
			} else {
				e = hw::as_write32(rm.pid, a + pure::kRecInW, wi);
				if (e.empty())
					e = hw::as_write32(rm.pid, a + pure::kRecOutW, wo);
			}
			if (e.empty())
				(*n)++;
		}
		if (!e.empty() && err.empty())
			err = hex32(a) + ": " + e;
	}
	return err;
}

// The records found in this stream (a scan of devg-NVMiniRM, ~3 s): ""
// or what failed.
std::string rm_ensure()
{
	if (!rm.at.empty())
		return "";
	if (!gpu.is_open())
		return "no GPU";
	u32 w[hw::kPmeWords];
	gpu.dump(w);
	return rm_find(pme_word(w, 0x200448));
}

// The dump tests: every record to in_w x out_w; the first call keeps what
// each held, for rm_revert.
std::string rm_size(u32 in_w, u32 out_w)
{
	std::string err = rm_ensure();
	if (err.empty() && rm.orig_in.empty()) {
		for (u32 a : rm.at) {
			u32 i = 0, o = 0;
			if (err.empty())
				err = hw::as_read32(rm.pid, a + pure::kRecInW, &i);
			if (err.empty())
				err = hw::as_read32(rm.pid, a + pure::kRecOutW, &o);
			rm.orig_in.push_back(i);
			rm.orig_out.push_back(o);
		}
		if (!err.empty()) {
			rm.orig_in.clear();
			rm.orig_out.clear();
		}
	}
	if (!err.empty())
		return err;
	rm.want_in = in_w;
	rm.want_out = out_w;
	rm.rewrites = 0;
	rm.active = true;
	unsigned n = 0;
	err = rm_write_size(in_w, out_w, &n);
	log_msg("RESULT rm size: %u of %u record(s) set to %u in, %u out%s%s", n, (unsigned)rm.at.size(),
	        (unsigned)in_w, (unsigned)out_w, err.empty() ? "" : "; ", err.c_str());
	if (!rm.at.empty())
		log_msg("  record %s", rec_str(rm.at[0]).c_str());
	return err;
}

// Once a second while on: io-media may send SIZE_IN again.
void rm_hold()
{
	if (!rm.active)
		return;
	unsigned n = 0;
	if (rm.want_in != 0)
		rm_write_size(rm.want_in, rm.want_out, &n);
	else
		rm_set(720, 800, &n);
	if (n > 0 && rm.rewrites++ < 5)
		log_msg("rm: %u record(s) were changed back (io-media sent SIZE_IN again?), set again", n);
}

// Back to what the records held. Safe to repeat, also from quit's hard path.
std::string rm_revert()
{
	if (!rm.active.exchange(false))
		return "";
	unsigned n = 0;
	std::string err;
	if (!rm.orig_in.empty()) {
		err = rm_write_size(0, 0, &n);
		if (err.empty()) {
			rm.orig_in.clear();
			rm.orig_out.clear();
			rm.want_in = rm.want_out = 0;
		}
	} else {
		err = rm_set(800, 720, &n);
	}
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
Clip clipr720{kClipR720, {}, {}, {}, {}, 0};
Clip clipr800{kClipR800, {}, {}, {}, {}, 0};
Clip clipa720{kClipA720, {}, {}, {}, {}, 0};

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

// The stream play_live is running (its graph takes the video devctls).
HwStream *live_hw = nullptr;
// A custom rectangle was sent: io-media's renderer keeps it for the HMI's
// own video too, so auto goes back before we leave.
bool zoom_custom = false;

// io-media's video status and info, one line each, tagged.
void zoom_log(const char *tag)
{
	if (live_hw == nullptr)
		return;
	u8 st[12], info[68];
	int rc = live_hw->player().video_status(st);
	int rc2 = live_hw->player().video_info(info);
	log_msg("zoom %s: status %s; info %s", tag,
	        rc == EOK ? pure::video_status_str(st).c_str() : std::strerror(rc),
	        rc2 == EOK ? pure::words_str(info, sizeof(info)).c_str() : std::strerror(rc2));
}

// SETVIDEOPROPERTIES on the running graph; automatic = io-media's own fit.
bool zoom_set(const char *tag, bool automatic, const i32 *src, const i32 *dst)
{
	if (live_hw == nullptr)
		return false;
	iom_video_props p = {};
	p.flags = automatic ? 1 : 0;
	if (!automatic) {
		std::memcpy(p.src, src, sizeof(p.src));
		std::memcpy(p.dst, dst, sizeof(p.dst));
		zoom_custom = true;
	}
	int rc = live_hw->player().set_video_props(p);
	if (automatic && rc == EOK)
		zoom_custom = false;
	log_msg("RESULT zoom %s: %s: %s", tag, pure::rect_str(automatic, p.src, p.dst).c_str(),
	        rc == EOK ? "set" : std::strerror(rc));
	return rc == EOK;
}

// Auto again, through the running graph or a graph made for it.
void zoom_restore()
{
	if (!zoom_custom)
		return;
	if (live_hw != nullptr && zoom_set("restore", true, nullptr, nullptr))
		return;
	struct iom g;
	char name[48];
	std::snprintf(name, sizeof(name), "hello13_zr_%d", (int)getpid());
	int rc = iom_create(&g, name);
	if (rc == EOK) {
		iom_video_props p = {};
		p.flags = 1;
		rc = iom_set_video_props(&g, &p);
		iom_close(&g);
	}
	if (rc == EOK)
		zoom_custom = false;
	log_msg("RESULT zoom restore (own graph): %s", rc == EOK ? "auto" : std::strerror(rc));
}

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
	live_hw = &hw;
	Feeder feeder(hw, clip, fps);
	feeder.start();
	Lags lags;
	std::vector<i64> win;      // this 5 s window's lags
	auto on_time = [&](unsigned, i64 pos) {
		i64 lag = hw.lag_ms(pos);
		if (lag != INT64_MIN) {
			lags.add(lag);
			win.push_back(lag);
		}
	};
	const unsigned t_feed = log_ms();
	unsigned last_stats = 0;
	bool sampled = false, stop = false;
	while (!stop) {
		err = hw.poll(on_time);
		if (!err.empty()) {
			log_msg("FAIL %s: %s", name, err.c_str());
			break;
		}
		unsigned now = log_ms() - t_feed;
		if (now - last_stats >= 5000) {
			last_stats = now;
			live::Stats ls = hw.stream().stats();
			// frames pushed that io-media has not read yet (our ring's share
			// of the lag; the rest is inside io-media and the DSP)
			u64 served = hw.server().stats().served_end;
			i64 behind = served <= hw.stream().data_off() ? -1 :
				((i64)hw.stream().available() - (i64)served) / (i64)hw.stream().config().sample_size;
			std::sort(win.begin(), win.end());
			log_msg("  %s t=%4.1f s: pushed %u (+%u skips), refused %u, pos %lld ms, lag %lld ms "
			        "(window %lld/%lld/%lld), io-media %lld frames behind", name,
			        now / 1000.0, ls.real, ls.skips, feeder.refused(),
			        (long long)hw.player().stats().max_pos_ms,
			        lags.v.empty() ? -1LL : (long long)lags.v.back(),
			        win.empty() ? -1LL : (long long)win.front(),
			        win.empty() ? -1LL : (long long)win[win.size() / 2],
			        win.empty() ? -1LL : (long long)win.back(), (long long)behind);
			win.clear();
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
	zoom_restore();   // io-media's renderer is one for every graph
	live_hw = nullptr;
	hw.stop();
	const PlayStats &ps = hw.player().stats();
	log_msg("RESULT %s: fps=%u time_events=%u pos_ms=%lld errors=%u%s%s pushed=%u refused=%u "
	        "lag=%s",
	        name, fps, ps.time_events, (long long)ps.max_pos_ms, ps.error_events,
	        ps.error_events ? " first: " : "", ps.first_error.c_str(), feeder.pushed(),
	        feeder.refused(), lags.str().c_str());
	char line[200];
	std::snprintf(line, sizeof(line), "%s: %u fps, TIME %u, pos %.1f s%s, lag %s", name, fps,
	              ps.time_events, ps.max_pos_ms < 0 ? 0.0 : ps.max_pos_ms / 1000.0,
	              ps.error_events ? ", ERRORS" : "", lags.str().c_str());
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
	if (!label("1 of 2: 25 frames a second", "The 720x480 test video, 30 s. Watch the counter: "
	                                          "smooth?"))
		return false;
	if (!play_live(clip720, "fps25", 25, 30000, 12000))
		return false;
	if (!label("2 of 2: 30 frames a second", "The same video at 30 frames a second, 30 s. "
	                                          "Smooth? Smoother than before?"))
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
	                 "right? Picture slanted, torn or garbled? Nothing at all?") &&
	     play_live(clip720, "cap800", 30, 25000, 10000);
	cap_obj_log("after the 30 fps stream");
	std::string line = pme_line();
	log_msg("RESULT cap800 port: %s", line.c_str());
	summary.push_back("cap800 port: " + line);
	undo_capture();
	if (!go)
		return false;
	return label("3 of 3: normal width again", "The video at the normal capture width, after a "
	                                            "short 25 fps one. Normal again?") &&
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

// The DSP words: decoder + frame pool from the image, the live NTSC table;
// defval != 0: the table's default value too.
std::string dsp_plan(std::vector<pure::WordPatch> &out, u32 defval = 0)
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
		if (err.empty() && defval != 0)
			err = pure::ntsc_defval(live, ntsc.dest, defval, out);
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

void undo_hsync();

void undo_all()
{
	zoom_restore();
	rm_revert();
	undo_hsync();   // before the plan: its h-sync word must hold 816..856 again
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
	             "or not change. About 15 s later it goes back. Say what you see.") &&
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
	                 "back.") &&
	     port_stream(clip800, "port800", 10000, 26000, 34000);
	undo_all();
	if (!go)
		return false;
	return label("3 of 3: all back", "Everything set back; the normal video after a short 25 fps "
	                                  "one. Normal again?") &&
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
	                 "all of it there, sharp, not stretched? Skewed, torn, black?") &&
	     play_live(clip800, "full800", 30, 30000, 12000);
	cap_obj_log("after the 800 stream");
	std::string line = pme_line();
	log_msg("RESULT full800 port: %s", line.c_str());
	summary.push_back("full800 port: " + line);
	undo_all();
	if (!go)
		return false;
	return label("3 of 3: all back", "Everything set back; the normal video after a short 25 fps "
	                                  "one. Normal again?") &&
	       kick("back25") && play_live(clip720, "after720", 30, 12000, 6000);
}

// ---- dump720 / dump800: the pixels at both ends of the video signal ----

// One line to <sd>/var/hello13/<index>.
void index_line(const char *index, const std::string &line)
{
	if (FILE *f = std::fopen(out_path(index).c_str(), "a")) {
		std::fprintf(f, "%s\n", line.c_str());
		std::fclose(f);
	}
}

bool write_file(const std::string &path, const u8 *p, usize n)
{
	FILE *f = std::fopen(path.c_str(), "wb");
	if (f == nullptr)
		return false;
	bool ok = std::fwrite(p, 1, n, f) == n;
	return std::fclose(f) == 0 && ok;
}

constexpr u32 kReportLine = 200;   // a picture line through the colour bars

// The media port's capture buffers, read from the GPU's memory (BAR1):
// the one the port writes now (+0x440) first, then others while under
// kVramMs. Each is one frame of pitch / 2 bytes a line (the two fields
// interleave: +0x440 / +0x444 lie pitch / 2 apart), 488 lines for NTSC.
// Files vram_<tag>_<offset>.uyvy; vram_index.txt says how to read them.
void dump_capture(const char *tag, u32 out_w)
{
	constexpr unsigned kVramMs = 3000;
	if (!gpu.is_open())
		return;
	u32 w[hw::kPmeWords];
	gpu.dump(w);
	u32 pitch = pme_word(w, 0x200448), cur = pme_word(w, 0x200440);
	u32 lines = (pme_word(w, 0x200468) & 0x3ff) == 2 ? 488 : 576;   // 0x402 NTSC, 0x401 PAL
	u32 half = pitch / 2;
	if (pitch == 0 || half < out_w * 2) {
		log_msg("vram %s: pitch 0x%x too small for %u wide, not read", tag, (unsigned)pitch, (unsigned)out_w);
		return;
	}
	std::vector<u32> bases{cur};
	std::vector<u32> offs;
	for (u32 a : rm.at) {
		u32 o = 0;
		if (hw::as_read32(rm.pid, a + pure::kRecOffset, &o).empty())
			offs.push_back(o);
	}
	for (u32 o : offs)   // a field-1 address: its field 2 is half a pitch above
		if (std::find(offs.begin(), offs.end(), o - half) == offs.end() &&
		    std::find(bases.begin(), bases.end(), o) == bases.end())
			bases.push_back(o);
	std::vector<u8> buf((usize)half * lines);
	unsigned t0 = log_ms(), n = 0;
	for (u32 base : bases) {
		if (n > 0 && log_ms() - t0 >= kVramMs)
			break;
		unsigned t1 = log_ms();
		std::string err = gpu.read_vram(base, buf.data(), (u32)buf.size());
		unsigned read_ms = log_ms() - t1;
		char name[64];
		std::snprintf(name, sizeof(name), "vram_%s_%08x.uyvy", tag, (unsigned)base);
		if (err.empty() && !write_file(out_path(name), buf.data(), buf.size()))
			err = std::string("write ") + name + ": " + std::strerror(errno);
		if (!err.empty()) {
			log_msg("vram %s 0x%08x: %s", tag, (unsigned)base, err.c_str());
			break;
		}
		n++;
		const u8 *row = buf.data() + (usize)kReportLine * half;
		// the capture buffers are UYVY [confirmed: decoded colours]
		std::vector<u8> luma = pure::line_luma(row, out_w, 2, 1);
		log_msg("vram %s 0x%08x%s: %u KB in %u ms, %s; line %u (UYVY): %s", tag, (unsigned)base,
		        base == cur ? " (port now)" : "", (unsigned)(buf.size() >> 10), read_ms, name,
		        (unsigned)kReportLine, pure::line_report(luma, 40).c_str());
		char line[200];
		std::snprintf(line, sizeof(line), "%s offset 0x%08x: %u lines of %u bytes (pitch 0x%x per field, "
		              "fields interleaved), %u pixels written a line, UYVY", name, (unsigned)base,
		              (unsigned)lines, (unsigned)half, (unsigned)pitch, (unsigned)out_w);
		index_line("vram_index.txt", line);
	}
}

// The DSP's video-port frames: DSP memory searched for their descriptors
// (Y / Cb / Cr at +0x34 / +0x38 / +0x3c, pure.h) in 16 KB pieces, each
// read with devg-NVTS stopped for a few ms. SDRAM above the image first
// (the heap), then the rest of 32 MB, then internal L2. Then up to six Y
// planes to dspframe_<tag>_<k>.y.
void dsp_frames(const char *tag)
{
	constexpr u32 kChunk = 0x4000;
	constexpr unsigned kScanMs = 45000;
	constexpr usize kMaxPlanes = 6;
	if (!dsp.is_open() || nvts_pid <= 0) {
		log_msg("FAIL %s frames: no DSP", tag);
		return;
	}
	struct Region {
		u32 a, n;
	};
	const Region regions[] = {{0x80a60000, 0x82000000 - 0x80a60000},
	                          {0x80000000, 0xa60000},
	                          {0x00000000, 0x40000}};
	std::vector<pure::FrameDesc> found;
	unsigned t0 = log_ms(), held_max = 0, chunks = 0;
	u64 held_sum = 0, bytes = 0;
	std::string err;
	bool cut = false;
	for (const Region &r : regions) {
		u32 end = r.a + r.n;
		for (u32 a = r.a; a < end && !cut && err.empty(); a += kChunk) {
			u32 win_end = (a & ~(hw::kWindow - 1)) + hw::kWindow;
			u32 lim = std::min(end, win_end);
			u32 n = std::min<u32>(kChunk + 8, lim - a);   // 8 bytes over: a triple across pieces
			std::vector<hw::DspReq> reqs{{a, n & ~3u, {}}};
			unsigned held = 0;
			err = dsp.paged_read(nvts_pid, reqs, &held);
			if (!err.empty())
				break;
			chunks++;
			bytes += kChunk;
			held_sum += held;
			held_max = std::max(held_max, held);
			for (const pure::FrameDesc &d : pure::find_frame_descs(reqs[0].got.data(), reqs[0].n, a)) {
				bool dup = false;
				for (const pure::FrameDesc &e : found)
					dup = dup || e.at == d.at;
				if (!dup && found.size() < 64)
					found.push_back(d);
			}
			if (log_ms() - t0 >= kScanMs || quit::stopping())
				cut = true;
			usleep(1000);
		}
		if (cut || !err.empty())
			break;
	}
	log_msg("RESULT %s frames: %u descriptor(s); %u KB scanned (%u pieces) in %.1f s%s%s, devg-NVTS held "
	        "max %u us, total %llu ms", tag, (unsigned)found.size(), (unsigned)(bytes >> 10), chunks,
	        (log_ms() - t0) / 1000.0, cut ? " (time limit)" : "", err.empty() ? "" : (", " + err).c_str(),
	        held_max, (unsigned long long)(held_sum / 1000));
	char idx[48];
	std::snprintf(idx, sizeof(idx), "dspframes_%s.txt", tag);
	std::vector<u32> planes;
	for (const pure::FrameDesc &d : found) {
		u32 pitch = pure::plane_pitch(d.y_bytes());
		char line[160];
		std::snprintf(line, sizeof(line), "descriptor 0x%08x: Y 0x%08x Cb 0x%08x Cr 0x%08x, Y plane %u bytes (pitch %u)",
		              (unsigned)d.at, (unsigned)d.y, (unsigned)d.cb, (unsigned)d.cr, (unsigned)d.y_bytes(),
		              (unsigned)pitch);
		log_msg("  %s", line);
		index_line(idx, line);
		if (planes.size() < kMaxPlanes && std::find(planes.begin(), planes.end(), d.y) == planes.end())
			planes.push_back(d.y);
	}
	for (usize k = 0; k < planes.size() && !quit::stopping(); k++) {
		const pure::FrameDesc *d = nullptr;
		for (const pure::FrameDesc &e : found)
			if (e.y == planes[k] && d == nullptr)
				d = &e;
		u32 size = d->y_bytes();
		std::vector<u8> y(size);
		err.clear();
		for (u32 off = 0; off < size && err.empty();) {
			u32 a = d->y + off;
			u32 win_end = (a & ~(hw::kWindow - 1)) + hw::kWindow;
			u32 n = std::min({kChunk, size - off, win_end - a});   // never across a window
			std::vector<hw::DspReq> reqs{{a, n, {}}};
			unsigned held = 0;
			err = dsp.paged_read(nvts_pid, reqs, &held);
			if (err.empty())
				std::memcpy(y.data() + off, reqs[0].got.data(), n);
			off += n;
			usleep(1000);
		}
		char name[64];
		std::snprintf(name, sizeof(name), "dspframe_%s_%u.y", tag, (unsigned)k);
		if (err.empty() && !write_file(out_path(name), y.data(), y.size()))
			err = std::string("write: ") + std::strerror(errno);
		u32 pitch = pure::plane_pitch(size);
		std::string rep = "no report (pitch unknown)";
		if (err.empty() && pitch != 0 && (kReportLine + 1) * pitch <= size)
			rep = pure::line_report(pure::line_luma(y.data() + kReportLine * pitch, pitch, 1, 0), 40);
		log_msg("dsp %s Y 0x%08x -> %s: %s; line %u: %s", tag, (unsigned)d->y, name,
		        err.empty() ? "written" : err.c_str(), (unsigned)kReportLine, rep.c_str());
		char line[160];
		std::snprintf(line, sizeof(line), "%s: Y plane at 0x%08x, %u bytes, pitch %u (8-bit luma, one byte a pixel)",
		              name, (unsigned)d->y, (unsigned)size, (unsigned)pitch);
		index_line(idx, line);
	}
}

// One 30 fps stream through the capture sizes. At each step (4 s after it
// starts) the registers and the capture buffers.
bool size_stream(const Clip &clip, const char *name)
{
	struct Step {
		unsigned at;      // ms since play
		u32 in, out;      // 0: back to what the records held
		const char *tag;
	};
	const Step steps[] = {
		{0, 0, 0, "native"},
		{7000, 800, 720, "in800"},
		{14000, 768, 768, "in768"},
		{21000, 0, 0, "back"},
	};
	constexpr usize kSteps = sizeof(steps) / sizeof(steps[0]);
	constexpr unsigned kSampleMs = 4000;
	bool applied[kSteps] = {}, sampled[kSteps] = {};
	unsigned last_hold = 0;
	u32 cur_out = 720;
	std::vector<std::string> results;
	rm.at.clear();   // the records change with every stream
	auto tick = [&](unsigned t) {
		for (usize k = 0; k < kSteps; k++) {
			const Step &s = steps[k];
			std::string tagname = std::string(name) + "_" + s.tag;
			if (!applied[k] && t >= s.at) {
				applied[k] = true;
				std::string err;
				if (k > 0 && s.in != 0)
					err = rm_size(s.in, s.out);
				else if (k > 0)
					err = rm_revert();
				if (err.empty())
					cur_out = s.in != 0 ? s.out : 720;
				log_msg("%s: capture %s at %.1f s: %s", name, s.in != 0 ? (std::to_string(s.in) + " in, " +
				        std::to_string(s.out) + " out").c_str() : "as io-media set it", t / 1000.0,
				        err.empty() ? "set" : err.c_str());
				if (!err.empty())
					results.push_back(std::string(s.tag) + ": " + err);
			}
			if (applied[k] && !sampled[k] && t >= s.at + kSampleMs) {
				sampled[k] = true;
				sample_regs(tagname.c_str());
				if (have_pme)
					results.push_back(std::string(s.tag) + ": " + pme_regs(last_pme));
				if (k == 0)
					rm_ensure();   // the buffers' offsets (read only)
				dump_capture(tagname.c_str(), cur_out);
			}
		}
		if (rm.active && t - last_hold >= 1000) {
			last_hold = t;
			rm_hold();
		}
	};
	bool go = play_live(clip, name, 30, 28000, 60000, tick);
	rm_revert();   // the stream ended early
	for (const std::string &r : results) {
		log_msg("RESULT %s %s", name, r.c_str());
		summary.push_back(std::string(name) + " " + r);
	}
	return go;
}

bool run_dump720()
{
	if (!gpu.is_open())
		gpu.open();
	std::string err = load_clip(clipr720);
	if (err.empty())
		err = ensure_dsp();
	if (!err.empty()) {
		log_msg("FAIL dump720: %s", err.c_str());
		summary.push_back("dump720: " + err);
		return !quit::stopping();
	}
	dsp_blocks = true;
	bool go = label("1 of 2: 720 ruler video",
	                "The 720x480 ruler video for 28 s. About 7 s after it appears the picture is "
	                "squeezed (dark strip at the right), 7 s later cut at the right, 7 s later "
	                "normal again. Say what you see at each change.") &&
	          size_stream(clipr720, "dump720");
	if (!go)
		return false;
	ui::show("2 of 2: searching", "The video processor's memory is searched for its picture "
	         "(up to a minute). The radio may stutter. Nothing to do.", kFooter);
	dsp_frames("dump720");
	ui::hide();
	return !quit::stopping();
}

bool run_dump800()
{
	if (!gpu.is_open())
		gpu.open();
	std::string err = load_clip(clipr720);
	if (err.empty())
		err = load_clip(clipr800);
	if (err.empty())
		err = ensure_dsp();
	std::vector<pure::WordPatch> plan;
	if (err.empty())
		err = dsp_plan(plan, pure::kDefMagenta);
	if (err.empty())
		err = ensure_page(size_page);
	if (err.empty())
		err = size_page.set(800);
	if (!err.empty()) {
		log_msg("FAIL dump800: %s", err.c_str());
		summary.push_back("dump800: " + err);
		undo_all();
		return !quit::stopping();
	}
	dsp_blocks = true;
	// The kick runs before the DSP is touched (run_port800).
	bool go = label("1 of 4: switching", "A few seconds of the 720 video at 25 frames a second so "
	                                     "the media service restarts its capture. Nothing to do.") &&
	          play_live(clipr720, "kick25", 25, 6000, 3000);
	if (go) {
		for (const pure::WordPatch &p : plan) {
			log_msg("dsp 0x%08x %s: 0x%08x -> 0x%08x", p.addr, p.what.c_str(), p.old_v, p.new_v);
			known.push_back({p.new_v, "800 " + p.what});
		}
		unsigned held = 0;
		dsp_applied = plan;
		dsp_active = true;
		err = dsp.paged_write(nvts_pid, plan, false, &held);
		log_msg("RESULT dsp 800: %s (%u words, devg-NVTS stopped %u us)",
		        err.empty() ? "written" : err.c_str(), (unsigned)plan.size(), held);
		if (!err.empty() && err.find(" holds ") != std::string::npos)
			dsp_active = false;   // the check failed: nothing was written
		if (!err.empty()) {
			summary.push_back("dump800: dsp " + err);
			go = false;
		} else {
			summary.push_back("dump800: io-media + " + std::to_string(plan.size()) +
			                  " DSP words set for 800, default value magenta");
		}
	}
	go = go && label("2 of 4: 800x480 ruler video",
	                 "The 800x480 ruler video for 28 s: green stripe at the left edge, red at the "
	                 "right. About 7 s after it appears the capture takes 800 samples a line, 7 s "
	                 "later 768 one to one, 7 s later back. Any MAGENTA? Where? Say what you see "
	                 "at each change.") &&
	     size_stream(clipr800, "dump800");
	if (go) {
		ui::show("3 of 4: searching", "The video processor's memory is searched for its picture "
		         "(up to a minute). The radio may stutter. Nothing to do.", kFooter);
		dsp_frames("dump800");
		ui::hide();
	}
	undo_all();
	if (!go || quit::stopping())
		return false;
	return label("4 of 4: all back", "Everything set back; the normal video after a short 25 fps "
	                                  "one. Normal again, no magenta?") &&
	       play_live(clipr720, "back25", 25, 6000, 3000) &&
	       play_live(clipr720, "after720", 30, 12000, 6000);
}

// ---- ovl: the overlay's registers, the h-sync sweep ----

// Two reads of every GPU page, 200 ms apart (live words show up as changed).
struct GpuSnap {
	std::vector<u32> w[2];
	bool ok = false;
};
std::vector<std::pair<std::string, GpuSnap>> snaps;

const GpuSnap *find_snap(const char *tag)
{
	for (const auto &s : snaps)
		if (s.first == tag)
			return &s.second;
	return nullptr;
}

void gpu_snap(const char *tag)
{
	constexpr usize kPages = sizeof(pure::kGpuPages) / sizeof(pure::kGpuPages[0]);
	GpuSnap snap;
	std::string err;
	for (int k = 0; k < 2 && err.empty(); k++) {
		snap.w[k].assign(kPages * pure::kGpuPageWords, 0);
		for (usize p = 0; p < kPages && err.empty(); p++)
			err = gpu.read_regs(pure::kGpuPages[p].off, snap.w[k].data() + p * pure::kGpuPageWords,
			                    pure::kGpuPageWords);
		if (k == 0)
			usleep(200 * 1000);
	}
	snap.ok = err.empty();
	std::string path = out_path((std::string("gpu_") + tag + ".txt").c_str());
	FILE *f = snap.ok ? std::fopen(path.c_str(), "w") : nullptr;
	if (f != nullptr) {
		for (usize p = 0; p < kPages; p++) {
			std::fprintf(f, "%s 0x%06x (first read; '*' = changed 200 ms later):\n", pure::kGpuPages[p].name,
			             (unsigned)pure::kGpuPages[p].off);
			for (usize i = 0; i < pure::kGpuPageWords; i++) {
				u32 a = snap.w[0][p * pure::kGpuPageWords + i], b = snap.w[1][p * pure::kGpuPageWords + i];
				if (a == 0 && b == 0)
					continue;
				u32 off = pure::kGpuPages[p].off + 4 * (u32)i;
				const char *name = pure::nv_reg_name(off);
				std::fprintf(f, "  0x%06x = 0x%08x%s%s%s\n", (unsigned)off, (unsigned)a, a != b ? " *" : "",
				             name ? "  " : "", name ? name : "");
			}
		}
		std::fclose(f);
	}
	log_msg("  gpu %s: %s", tag, snap.ok ? ("4 pages read twice -> " + path).c_str() : err.c_str());
	snaps.emplace_back(tag, std::move(snap));
}

// The words that differ between two states, page by page; up to 24 lines
// to the log, all of them to gpu_diff_<a>_<b>.txt.
void gpu_diff(const char *a, const char *b)
{
	const GpuSnap *sa = find_snap(a), *sb = find_snap(b);
	if (sa == nullptr || sb == nullptr || !sa->ok || !sb->ok) {
		log_msg("RESULT ovl diff %s -> %s: no samples", a, b);
		return;
	}
	std::string path = out_path((std::string("gpu_diff_") + a + "_" + b + ".txt").c_str());
	FILE *f = std::fopen(path.c_str(), "w");
	unsigned total = 0, logged = 0, live_all = 0;
	std::string per_page;
	for (usize p = 0; p < sizeof(pure::kGpuPages) / sizeof(pure::kGpuPages[0]); p++) {
		usize o = p * pure::kGpuPageWords;
		unsigned live = 0;
		std::vector<std::string> d =
		    pure::reg_diff(sa->w[0].data() + o, sa->w[1].data() + o, sb->w[0].data() + o, sb->w[1].data() + o,
		                   pure::kGpuPageWords, pure::kGpuPages[p].off, &live);
		live_all += live;
		total += (unsigned)d.size();
		per_page += std::string(per_page.empty() ? "" : ", ") + pure::kGpuPages[p].name + " " +
		            std::to_string(d.size());
		for (const std::string &l : d) {
			if (f != nullptr)
				std::fprintf(f, "%s %s\n", pure::kGpuPages[p].name, l.c_str());
			if (logged < 24) {
				logged++;
				log_msg("  diff %s -> %s: %s %s", a, b, pure::kGpuPages[p].name, l.c_str());
			}
		}
	}
	if (f != nullptr)
		std::fclose(f);
	char line[200];
	std::snprintf(line, sizeof(line), "ovl %s -> %s: %u word(s) differ (%s), %u live", a, b, total,
	              per_page.c_str(), live_all);
	log_msg("RESULT %s -> %s", line, path.c_str());
	summary.push_back(line);
}

// The h-sync word moved from full800's 816..856 to another position, and back.
std::vector<pure::WordPatch> hs_applied;
std::atomic<bool> hs_active{false};

void undo_hsync()
{
	if (!hs_active.exchange(false))
		return;
	unsigned held = 0;
	std::string err = dsp.paged_write(nvts_pid, hs_applied, true, &held);
	log_msg("RESULT h-sync back: %s", err.empty() ? "816..856" : err.c_str());
	if (!err.empty()) {
		summary.push_back("h-sync revert: " + err);
		hs_active = true;
	}
}

std::string set_hsync(u32 addr, u32 start, u32 stop)
{
	undo_hsync();
	if (hs_active)
		return "the last h-sync is not back";
	u32 v = pure::hsync_word(start, stop);
	if (v == pure::hsync_word(816, 856))
		return "";
	hs_applied = {{addr, pure::hsync_word(816, 856), v, "ntsc h-sync start / stop"}};
	hs_active = true;
	unsigned held = 0;
	std::string err = dsp.paged_write(nvts_pid, hs_applied, false, &held);
	if (!err.empty() && err.find(" holds ") != std::string::npos)
		hs_active = false;   // nothing was written
	return err;
}

// One 800 stream with h-sync at start..stop: a 25 fps kick first (the DSP
// takes the NTSC table at the switch back to 30 fps), the GPU sampled 4 s in.
bool hsync_stream(u32 addr, u32 start, u32 stop, const char *tag, int n, int total)
{
	char title[64], what[400];
	std::snprintf(title, sizeof(title), "%d of %d: h-sync %u..%u", n, total, (unsigned)start, (unsigned)stop);
	std::snprintf(what, sizeof(what),
	              "A few seconds of a (maybe skewed) 720 video at 25 frames a second, then the 800x480 "
	              "ruler video for 10 s with the video processor's sync at %u..%u. LOOK AT THE LEFT "
	              "EDGE: green stripe, the \"0\" of the ruler? And the right: red stripe, black band?",
	              (unsigned)start, (unsigned)stop);
	if (!label(title, what) || !play_live(clipr720, "kick25", 25, 6000, 3000))
		return false;
	std::string err = set_hsync(addr, start, stop);
	log_msg("RESULT %s h-sync %u..%u: %s", tag, (unsigned)start, (unsigned)stop, err.empty() ? "set" : err.c_str());
	if (!err.empty()) {
		summary.push_back(std::string(tag) + ": " + err);
		return !quit::stopping();
	}
	bool sampled = false;
	return play_live(clipr800, tag, 30, 10000, 60000, [&](unsigned t) {
		if (!sampled && t >= 4000) {
			sampled = true;
			gpu_snap(tag);
		}
	});
}

bool run_ovl()
{
	std::string err = gpu.open();
	if (err.empty())
		err = load_clip(clipr720);
	if (err.empty())
		err = load_clip(clipr800);
	if (err.empty())
		err = ensure_dsp();
	std::vector<pure::WordPatch> plan;
	if (err.empty())
		err = dsp_plan(plan);
	u32 hs_addr = 0;
	for (const pure::WordPatch &p : plan)
		if (p.what == "ntsc h-sync start / stop")
			hs_addr = p.addr;
	if (err.empty() && hs_addr == 0)
		err = "no h-sync word in the plan";
	if (err.empty())
		err = ensure_page(size_page);
	if (!err.empty()) {
		log_msg("FAIL ovl: %s", err.c_str());
		summary.push_back("ovl: " + err);
		return !quit::stopping();
	}
	constexpr int kSteps = 7;
	bool sampled = false;
	auto snap_at4 = [&](const char *tag) {
		sampled = false;
		return [&, tag](unsigned t) {
			if (!sampled && t >= 4000) {
				sampled = true;
				gpu_snap(tag);
			}
		};
	};
	bool go = label("1 of 7: 720 ruler video", "The 720x480 ruler video for 10 s, nothing changed. "
	                                           "Green stripe at the left, red at the right: both "
	                                           "there?") &&
	          play_live(clipr720, "ovl720", 30, 10000, 60000, snap_at4("720"));
	if (!go)
		return false;
	err = size_page.set(800);
	if (err.empty()) {
		go = label("2 of 7: switching", "A few seconds of the 720 video at 25 frames a second so the "
		                                "media service restarts its capture. Nothing to do.") &&
		     play_live(clipr720, "kick25", 25, 6000, 3000);
	}
	if (go && err.empty()) {
		for (const pure::WordPatch &p : plan)
			log_msg("dsp 0x%08x %s: 0x%08x -> 0x%08x", p.addr, p.what.c_str(), p.old_v, p.new_v);
		unsigned held = 0;
		dsp_applied = plan;
		dsp_active = true;
		err = dsp.paged_write(nvts_pid, plan, false, &held);
		log_msg("RESULT dsp 800: %s (%u words, devg-NVTS stopped %u us)",
		        err.empty() ? "written" : err.c_str(), (unsigned)plan.size(), held);
		if (!err.empty() && err.find(" holds ") != std::string::npos)
			dsp_active = false;
	}
	if (!err.empty()) {
		log_msg("FAIL ovl: %s", err.c_str());
		summary.push_back("ovl: " + err);
		go = false;
	}
	go = go && label("3 of 7: 800x480 ruler video", "The 800x480 ruler video for 10 s (sync at "
	                                                "816..856, as before). LEFT EDGE: green stripe, "
	                                                "the \"0\"? RIGHT: red stripe, black band?") &&
	     play_live(clipr800, "ovl800", 30, 10000, 60000, snap_at4("800"));
	if (go)
		gpu_diff("720", "800");
	// h-sync start at the picture's end, 16 later (full800), 32 later; then
	// the 816 start with a 24-sample pulse.
	struct Hs {
		u32 start, stop;
		const char *tag;
	};
	const Hs sweep[] = {{800, 856, "hs800"}, {832, 856, "hs832"}, {816, 840, "hs816s"}};
	int n = 4;
	for (const Hs &h : sweep) {
		if (!go)
			break;
		go = hsync_stream(hs_addr, h.start, h.stop, h.tag, n++, kSteps);
		if (go)
			gpu_diff("800", h.tag);
	}
	undo_hsync();
	undo_all();
	if (!go || quit::stopping())
		return false;
	bool after = false;
	return label("7 of 7: all back", "Everything set back; the normal video after a short 25 fps "
	                                  "one. Green stripe at the left again?") &&
	       play_live(clipr720, "back25", 25, 6000, 3000) &&
	       play_live(clipr720, "after720", 30, 10000, 60000, [&](unsigned t) {
		       if (!after && t >= 4000) {
			       after = true;
			       gpu_snap("after");
			       gpu_diff("720", "after");
		       }
	       });
}

// ---- zoom: io-media's own source / destination rectangle ----

struct ZoomStep {
	unsigned at_ms;         // since play
	const char *tag;
	enum Kind { Log, Auto, Rect, SizeOn, SizeOff, Size } kind;
	i32 src[4], dst[4];
	u32 in_w = 0, out_w = 0;   // Size: the capture records' widths (rm_size)
};

// One 30 fps stream through the steps; the status is logged 1.5 s after
// each. SIZE_IN is held once a second while on.
bool zoom_stream(const Clip &clip, const char *name, const std::vector<ZoomStep> &steps, unsigned watch_ms)
{
	usize next = 0;
	unsigned logged_for = UINT_MAX, last_hold = 0;
	auto tick = [&](unsigned t) {
		if (next < steps.size() && t >= steps[next].at_ms) {
			const ZoomStep &s = steps[next];
			char tag[64];
			std::snprintf(tag, sizeof(tag), "%s %.1f s %s", name, t / 1000.0, s.tag);
			switch (s.kind) {
			case ZoomStep::Log:
				zoom_log(tag);
				break;
			case ZoomStep::Auto:
				zoom_set(tag, true, nullptr, nullptr);
				break;
			case ZoomStep::Rect:
				zoom_set(tag, false, s.src, s.dst);
				break;
			case ZoomStep::SizeOn: {
				std::string err = rm_on();
				log_msg("RESULT zoom %s: SIZE_IN width 800: %s", tag, err.empty() ? "set" : err.c_str());
				last_hold = t;
				break;
			}
			case ZoomStep::SizeOff: {
				std::string err = rm_revert();
				log_msg("RESULT zoom %s: SIZE_IN back: %s", tag, err.empty() ? "720" : err.c_str());
				break;
			}
			case ZoomStep::Size: {
				std::string err = rm_size(s.in_w, s.out_w);
				log_msg("RESULT zoom %s: capture %u in, %u out: %s", tag, (unsigned)s.in_w,
				        (unsigned)s.out_w, err.empty() ? "set" : err.c_str());
				last_hold = t;
				break;
			}
			}
			logged_for = (unsigned)next;
			next++;
		}
		if (logged_for != UINT_MAX && t >= steps[logged_for].at_ms + 1500) {
			char tag[64];
			std::snprintf(tag, sizeof(tag), "%s after %s", name, steps[logged_for].tag);
			if (steps[logged_for].kind != ZoomStep::Log)
				zoom_log(tag);
			if (steps[logged_for].kind == ZoomStep::Size && gpu.is_open()) {
				u32 w[hw::kPmeWords];
				gpu.dump(w);
				log_msg("zoom %s: port %s", tag, pme_regs(w).c_str());
			}
			logged_for = UINT_MAX;
		}
		if (rm.active && t - last_hold >= 1000) {
			last_hold = t;
			rm_hold();
		}
	};
	if (!rm.active)
		rm.at.clear();   // a new stream: its records are found again
	bool go = play_live(clip, name, 30, watch_ms, watch_ms + 60000, tick);
	rm_revert();
	return go;
}

// What the 800 runs need: the clips, the DSP, its patch plan, io-media's
// size-check page. Empty = ready.
std::string prepare_800(std::vector<pure::WordPatch> &plan)
{
	if (!gpu.is_open())
		gpu.open();
	std::string err = load_clip(clip720);
	if (err.empty())
		err = load_clip(clipr720);
	if (err.empty())
		err = load_clip(clipr800);
	if (err.empty())
		err = ensure_dsp();
	if (err.empty())
		err = dsp_plan(plan);
	if (err.empty())
		err = ensure_page(size_page);
	return err;
}

// io-media's size check and the DSP set for 800 (as full800), with the 25 fps
// kick between them. False: stop (logged and in the summary).
bool apply_800(const char *test, const char *step, const std::vector<pure::WordPatch> &plan)
{
	std::string err = size_page.set(800);
	bool go = true;
	if (err.empty())
		go = label(step, "A few seconds of the 720 video at 25 frames a second so the media service "
		                 "restarts its capture. Nothing to do.") &&
		     kick("kick25");
	if (go && err.empty()) {
		for (const pure::WordPatch &p : plan)
			log_msg("dsp 0x%08x %s: 0x%08x -> 0x%08x", p.addr, p.what.c_str(), p.old_v, p.new_v);
		unsigned held = 0;
		dsp_applied = plan;
		dsp_active = true;
		err = dsp.paged_write(nvts_pid, plan, false, &held);
		log_msg("RESULT dsp 800: %s (%u words, devg-NVTS stopped %u us)",
		        err.empty() ? "written" : err.c_str(), (unsigned)plan.size(), held);
		if (!err.empty() && err.find(" holds ") != std::string::npos)
			dsp_active = false;
	}
	if (!err.empty()) {
		log_msg("FAIL %s: %s", test, err.c_str());
		summary.push_back(std::string(test) + ": " + err);
		return false;
	}
	return go;
}

bool after_720(const char *step)
{
	return label(step, "Everything set back; the normal video after a short 25 fps one. Green stripe "
	                   "at the left, normal size?") &&
	       kick("back25") && play_live(clipr720, "after720", 30, 10000, 60000, [](unsigned t) {
		       static bool done = false;
		       if (!done && t >= 3000) {
			       done = true;
			       zoom_log("after720");
		       }
	       });
}

bool run_zoom()
{
	std::vector<pure::WordPatch> plan;
	std::string err = prepare_800(plan);
	if (!err.empty()) {
		log_msg("FAIL zoom: %s", err.c_str());
		summary.push_back("zoom: " + err);
		return !quit::stopping();
	}
	using K = ZoomStep::Kind;
	const std::vector<ZoomStep> s720 = {
		{2500, "status", K::Log, {}, {}},
		{6000, "2x zoom", K::Rect, {180, 120, 540, 360}, {0, 0, 720, 480}},
		{12000, "whole", K::Rect, {0, 0, 720, 480}, {0, 0, 720, 480}},
		{18000, "quarter", K::Rect, {0, 0, 720, 480}, {0, 0, 360, 240}},
		{24000, "auto", K::Auto, {}, {}},
	};
	bool go = label("1 of 4: 720 ruler video", "The 720x480 ruler video for 30 s. Every 6 s the "
	                                           "picture changes: 2x zoom, normal, a quarter of the "
	                                           "screen, normal. Say what you see each time.") &&
	          zoom_stream(clipr720, "zoom720", s720, 30000);
	if (!go)
		return false;
	go = apply_800("zoom", "2 of 4: switching", plan);
	// The capture holds source columns 0..719 until SIZE_IN 800 squeezes all
	// 800 into it.
	const std::vector<ZoomStep> s800 = {
		{2500, "status", K::Log, {}, {}},
		{8000, "whole", K::Rect, {0, 0, 720, 480}, {0, 0, 720, 480}},
		{16000, "dst 800", K::Rect, {0, 0, 720, 480}, {0, 0, 800, 480}},
		{24000, "whole again", K::Rect, {0, 0, 720, 480}, {0, 0, 720, 480}},
		{25000, "capture 800", K::SizeOn, {}, {}},
		{32000, "dst 800", K::Rect, {0, 0, 720, 480}, {0, 0, 800, 480}},
		{40000, "auto", K::Auto, {}, {}},
		{48000, "capture back", K::SizeOff, {}, {}},
	};
	go = go && label("3 of 4: 800x480 ruler video",
	                 "The 800x480 ruler video for 56 s. First as io-media shows it (left edge "
	                 "missing?), then every 8 s a change. At each: GREEN stripe and \"0\" at the "
	                 "left? RED stripe at the right? Black band? Squeezed?") &&
	     zoom_stream(clipr800, "zoom800", s800, 56000);
	undo_all();
	if (!go || quit::stopping())
		return false;
	return after_720("4 of 4: all back");
}

// ---- fit: the rectangle that puts all 800 columns on the panel ----
//
// From zoom: io-media scales the destination by 720 / the stream's width, so
// on the 800 signal dst x2 889 (800 * 800 / 720) reaches the panel's right
// edge, and the panel hides the video layer's first ~10 columns whenever dst
// x1 is 0. With SIZE_IN 800 the capture holds all 800 columns (src stays on
// the 720 grid). The ruler's 8-pixel black / white columns and the ticks
// every 50 count the columns lost at each edge on the film; 1:1 under `full`
// (889 * 720 / 800 = 800 panel columns for 800 source columns).
bool run_fit()
{
	std::vector<pure::WordPatch> plan;
	std::string err = prepare_800(plan);
	if (!err.empty()) {
		log_msg("FAIL fit: %s", err.c_str());
		summary.push_back("fit: " + err);
		return !quit::stopping();
	}
	if (!apply_800("fit", "1 of 3: switching", plan)) {
		undo_all();
		return false;
	}
	using K = ZoomStep::Kind;
	const i32 src[4] = {0, 0, 720, 480};
	auto rect = [&src](unsigned at, const char *tag, i32 x1, i32 x2) {
		ZoomStep s{at, tag, K::Rect, {}, {x1, 0, x2, 480}};
		std::memcpy(s.src, src, sizeof(s.src));
		return s;
	};
	const std::vector<ZoomStep> steps = {
		{3000, "capture 800", K::SizeOn, {}, {}},
		{4500, "status", K::Log, {}, {}},
		rect(6000, "A full", 0, 889),        // 1:1, left ~10 hidden?
		rect(14000, "B inset 12", 12, 889),  // squeezed 1.4 %, both stripes whole?
		rect(22000, "C shift 12", 12, 901),  // 1:1 moved right: io-media takes x2 past 889?
		rect(30000, "D shift 8", 8, 897),
		rect(38000, "E shift 16", 16, 905),
		{46000, "F auto", K::Auto, {}, {}},
		{52000, "capture back", K::SizeOff, {}, {}},
	};
	bool go = label("2 of 3: 800x480 ruler video",
	                "The 800x480 ruler video for 56 s. Every 8 s the picture changes (A to F, "
	                "the letter is in the log). At each say: GREEN stripe at the left whole? RED "
	                "stripe at the right whole? Black band at either edge? Hold the camera still, "
	                "straight on, both screen edges in the picture.") &&
	          zoom_stream(clipr800, "fit800", steps, 56000);
	undo_all();
	if (!go || quit::stopping())
		return false;
	return after_720("3 of 3: all back");
}

// ---- ana: the 800 picture squeezed to 720, nothing patched ----
//
// What an unpatched unit can show of an 800-wide source: the 800 ruler
// scaled to 720x480 (anamorphic), io-media's own fit stretching it back to
// the panel. The same 720 samples a line as w768's step G, so on film the
// 8-pixel columns should look alike; step H (768) is the only one with more.
bool run_ana()
{
	std::string err = load_clip(clipa720);
	if (!err.empty()) {
		log_msg("FAIL ana: %s", err.c_str());
		summary.push_back("ana: " + err);
		return !quit::stopping();
	}
	bool logged = false;
	return label("1 of 1: the 800 ruler squeezed to 720",
	             "Nothing patched: the 800 ruler video squeezed to 720 wide, stretched to the "
	             "screen as usual, 20 s. Film the bottom bands up close: black / white columns "
	             "even or grey in places? Numbers readable?") &&
	       play_live(clipa720, "ana720", 30, 20000, 60000, [&logged](unsigned t) {
		       if (!logged && t >= 3000) {
			       logged = true;
			       zoom_log("ana720");
		       }
	       });
}

// ---- w768: 768 samples a line, the most today's capture buffers hold 1:1 ----
//
// With SIZE_IN 800 the port squeezes the 800 columns into a 720-sample line
// (fit's B). The buffer line holds 1536 bytes, so the records can ask for
// 768 out (800 -> 768, scale 0x80010aaa) without new buffers: 768 columns
// of detail instead of 720. io-media's source rectangle is in capture
// samples, so 768 out needs src x2 768: does io-media take it, and does its
// renderer read past 720? H (src 0..720 on the 768 capture) shows what src
// means: the right 48 samples cut (red stripe gone) if it is samples.
bool run_w768()
{
	std::vector<pure::WordPatch> plan;
	std::string err = prepare_800(plan);
	if (!err.empty()) {
		log_msg("FAIL w768: %s", err.c_str());
		summary.push_back("w768: " + err);
		return !quit::stopping();
	}
	if (!apply_800("w768", "1 of 3: switching", plan)) {
		undo_all();
		return false;
	}
	using K = ZoomStep::Kind;
	auto rect = [](unsigned at, const char *tag, i32 sx2) {
		return ZoomStep{at, tag, K::Rect, {0, 0, sx2, 480}, {12, 0, 889, 480}};
	};
	auto size = [](unsigned at, const char *tag, u32 in_w, u32 out_w) {
		ZoomStep st{at, tag, K::Size, {}, {}};
		st.in_w = in_w;
		st.out_w = out_w;
		return st;
	};
	const std::vector<ZoomStep> steps = {
		size(3000, "capture 800 -> 720", 800, 720),
		{4500, "status", K::Log, {}, {}},
		rect(6000, "G 720 samples (fit B)", 720),
		size(17000, "capture 800 -> 768", 800, 768),
		rect(18000, "H 768 samples, src 768", 768),
		rect(30000, "I 768 samples, src 720", 720),
		{40000, "auto", K::Auto, {}, {}},
		{43000, "capture back", K::SizeOff, {}, {}},
	};
	bool go = label("2 of 3: 800x480 ruler video",
	                "The 800x480 ruler video for 46 s: G, then H and I every 12 s (the letter is in "
	                "the log). At each: film the bottom bands up close (columns sharper than "
	                "before?), then both edges (GREEN stripe at the left, RED at the right whole?).") &&
	          zoom_stream(clipr800, "w768", steps, 46000);
	undo_all();
	if (!go || quit::stopping())
		return false;
	return after_720("3 of 3: all back");
}

// ---- lag: where the 800 stream's lag comes from ----
//
// Most 800 streams lag ~330 ms (as 720), some ~570 ms from their first
// frame on, the 25 fps kick before them too. In those io-media's position
// 5 s in reads 250-500 ms less: it started its clock later. One 60 s stream
// with SIZE_IN 800 only from 20 to 40 s (does the lag move with it?), then
// two 15 s streams with SIZE_IN from 3 s, as android_auto runs it (does the
// start vary?). The 5 s lines give the window's lag and how many frames
// io-media has still to read (our ring's share of the lag).
bool run_lag()
{
	std::vector<pure::WordPatch> plan;
	std::string err = prepare_800(plan);
	if (!err.empty()) {
		log_msg("FAIL lag: %s", err.c_str());
		summary.push_back("lag: " + err);
		return !quit::stopping();
	}
	if (!apply_800("lag", "1 of 4: switching", plan)) {
		undo_all();
		return false;
	}
	using K = ZoomStep::Kind;
	const std::vector<ZoomStep> toggle = {
		{2500, "status", K::Log, {}, {}},
		{20000, "capture 800", K::SizeOn, {}, {}},
		{40000, "capture back", K::SizeOff, {}, {}},
	};
	const std::vector<ZoomStep> as_aa = {
		{3000, "capture 800", K::SizeOn, {}, {}},
	};
	bool go = label("2 of 4: 800x480 ruler video, 60 s",
	                "The 800x480 ruler video for 60 s; the capture changes at 20 s and back at 40 s "
	                "(the right part comes and goes). Nothing to watch for.") &&
	          zoom_stream(clipr800, "lag800", toggle, 60000);
	go = go && label("3 of 4: two short 800x480 videos",
	                 "The 800x480 ruler video twice, 15 s each. Nothing to watch for.") &&
	     zoom_stream(clipr800, "lag800b", as_aa, 15000) && zoom_stream(clipr800, "lag800c", as_aa, 15000);
	undo_all();
	if (!go || quit::stopping())
		return false;
	return after_720("4 of 4: all back");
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
	if (std::strcmp(t.name, "ana") == 0)
		return run_ana();
	if (std::strcmp(t.name, "w768") == 0)
		return run_w768();
	if (std::strcmp(t.name, "lag") == 0)
		return run_lag();
	if (std::strcmp(t.name, "fit") == 0)
		return run_fit();
	if (std::strcmp(t.name, "zoom") == 0)
		return run_zoom();
	if (std::strcmp(t.name, "ovl") == 0)
		return run_ovl();
	if (std::strcmp(t.name, "dump720") == 0)
		return run_dump720();
	if (std::strcmp(t.name, "dump800") == 0)
		return run_dump800();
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
	if (!dsp_active && !hs_active && !size_page.active() && !cap_page.active() && !cap_obj.active &&
	    !rm.active && !zoom_custom)
		return;
	undo_all();
	if (dsp_active || hs_active || size_page.active() || cap_page.active() || cap_obj.active || rm.active)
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

	std::vector<const Test *> run;
	for (const Test &t : kTests)
		if (selected(only, t))
			run.push_back(&t);
	char intro[600];
	std::snprintf(intro, sizeof(intro),
	              "Park the car, radio on, and film the screen. %u test(s), each with a screen "
	              "before it. Say out loud what you see.\n\nIf "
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

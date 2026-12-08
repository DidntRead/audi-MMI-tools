/*
 * pure.h - hello13's own parts that touch no hardware (host-tested in
 * tests/test_hello13.cpp): register dumps annotated with known values,
 * io-media's capture object, the DSP's frames, picture lines, the GPU's
 * register pages and the zoom log strings. The shared ones (PCI, DSP
 * image, RAM, io-media's words, capture records, the DSP's 800 patch) are
 * common/v800/v800_pure.h.
 */
#ifndef HELLO13_PURE_H
#define HELLO13_PURE_H

#include "types.h"
#include "v800_pure.h"

#include <string>
#include <vector>

namespace pure {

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

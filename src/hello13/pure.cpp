// pure.cpp - see pure.h.
#include "pure.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace pure {
namespace {

u32 le32(const u8 *p) { return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24); }

} // namespace

void add_known_words(const Cinit &c, const char *name, std::vector<Known> &out)
{
	for (u32 i = 0; i + 4 <= c.data.size(); i += 4) {
		u32 v = le32(&c.data[i]);
		if (v == 0)
			continue;
		char b[48];
		std::snprintf(b, sizeof(b), "%s+0x%02x", name, (unsigned)i);
		out.push_back({v, b});
	}
}

std::string size_str(u32 w)
{
	char b[32];
	std::snprintf(b, sizeof(b), "%u x %u", (unsigned)(w & 0xfff), (unsigned)((w >> 16) & 0xfff));
	return b;
}

std::vector<std::string> annotate(const u32 *words, usize n, u32 base_off,
                                  const std::vector<Known> &known, bool keep_zero)
{
	std::vector<std::string> out;
	for (usize i = 0; i < n; i++) {
		u32 v = words[i];
		if (v == 0 && !keep_zero)
			continue;
		char b[64];
		std::snprintf(b, sizeof(b), "+0x%03x = 0x%08x", (unsigned)(base_off + 4 * i), (unsigned)v);
		std::string line = b;
		u32 lo = v & 0xfff, hi = (v >> 16) & 0xfff;
		if (lo != 0 && hi != 0 && (v & 0xf000f000u) == 0)
			line += "  (" + size_str(v) + ")";
		std::string names;
		for (const Known &k : known)
			if (k.value == v)
				names += (names.empty() ? "" : ", ") + k.name;
		if (!names.empty())
			line += "  = " + names;
		out.push_back(line);
	}
	return out;
}


int cap_slot(u32 r, u32 cur)
{
	for (u32 k = 0; r != 0 && k < kCapSlots; k++)
		if (cur == r + kRendCap0 + k * kCapStride)
			return (int)k;
	return -1;
}

bool cap_size_ok(u32 w, u32 h) { return (w == 720 || w == 800) && (h == 480 || h == 576); }

bool cap_obj_ok(u32 r, u32 cur, u32 w, u32 h) { return cap_slot(r, cur) >= 0 && cap_size_ok(w, h); }

bool frame_desc_ok(u32 y, u32 cb, u32 cr)
{
	auto sdram = [](u32 a) { return a >= 0x80000000u && a < 0x84000000u && (a & 7) == 0; };
	if (!sdram(y) || !sdram(cb) || !sdram(cr) || cb <= y || cr <= cb)
		return false;
	u32 ysz = cb - y;
	return ysz >= 0x40000 && ysz <= 0x80000 && (ysz & 1) == 0 && cr - cb == ysz / 2;
}

std::vector<FrameDesc> find_frame_descs(const u8 *buf, usize n, u32 base)
{
	std::vector<FrameDesc> out;
	for (usize off = 0; off + 12 <= n; off += 4) {
		u32 y = le32(buf + off), cb = le32(buf + off + 4), cr = le32(buf + off + 8);
		if (frame_desc_ok(y, cb, cr))
			out.push_back({base + (u32)off - kFrameY, y, cb, cr});
	}
	return out;
}

u32 plane_pitch(u32 bytes)
{
	for (u32 p : {720u, 800u})
		for (u32 h : {480u, 576u})
			if (bytes == p * h)
				return p;
	return 0;
}

std::vector<u8> line_luma(const u8 *line, usize px, usize step, int luma_index)
{
	std::vector<u8> out(px);
	for (usize i = 0; i < px; i++)
		out[i] = line[i * step + (step == 2 ? (usize)luma_index : 0)];
	return out;
}

Lit lit_span(const std::vector<u8> &luma, u8 thr)
{
	Lit l;
	for (usize i = 0; i < luma.size(); i++)
		if (luma[i] > thr) {
			if (l.first < 0)
				l.first = (int)i;
			l.last = (int)i;
		}
	return l;
}

std::string line_report(const std::vector<u8> &luma, u8 thr)
{
	Lit l = lit_span(luma, thr);
	char b[96];
	std::snprintf(b, sizeof(b), "lit %d..%d of %u", l.first, l.last, (unsigned)luma.size());
	std::string s = b;
	usize k = luma.size() < 16 ? luma.size() : 16;
	s += ", left";
	for (usize i = 0; i < k; i++)
		s += " " + std::to_string(luma[i]);
	s += ", right";
	for (usize i = luma.size() - k; i < luma.size(); i++)
		s += " " + std::to_string(luma[i]);
	return s;
}

const char *nv_reg_name(u32 off)
{
	struct Name {
		u32 off;
		const char *name;
	};
	static const Name names[] = {
		{0x008100, "PVIDEO_INTR"}, {0x008140, "PVIDEO_INTR_EN"}, {0x008700, "PVIDEO_STOP"},
		{0x008704, "PVIDEO_BUFFER"}, {0x008900, "BASE0"}, {0x008904, "BASE1"}, {0x008908, "LIMIT0"},
		{0x00890c, "LIMIT1"}, {0x008910, "LUMINANCE0"}, {0x008914, "LUMINANCE1"},
		{0x008918, "CHROMINANCE0"}, {0x00891c, "CHROMINANCE1"}, {0x008920, "OFFSET0"},
		{0x008924, "OFFSET1"}, {0x008928, "SIZE_IN0"}, {0x00892c, "SIZE_IN1"}, {0x008930, "POINT_IN0"},
		{0x008934, "POINT_IN1"}, {0x008938, "DS_DX0"}, {0x00893c, "DS_DX1"}, {0x008940, "DT_DY0"},
		{0x008944, "DT_DY1"}, {0x008948, "POINT_OUT0"}, {0x00894c, "POINT_OUT1"},
		{0x008950, "SIZE_OUT0"}, {0x008954, "SIZE_OUT1"}, {0x008958, "FORMAT0"}, {0x00895c, "FORMAT1"},
		{0x008b00, "COLOR_KEY"},
	};
	for (const Name &n : names)
		if (n.off == off)
			return n.name;
	return nullptr;
}

std::vector<std::string> reg_diff(const u32 *a1, const u32 *a2, const u32 *b1, const u32 *b2, usize n,
                                  u32 base, unsigned *live)
{
	std::vector<std::string> out;
	unsigned nlive = 0;
	for (usize i = 0; i < n; i++) {
		if (a1[i] != a2[i] || b1[i] != b2[i]) {
			nlive++;
			continue;
		}
		if (a1[i] == b1[i])
			continue;
		u32 off = base + 4 * (u32)i, a = a1[i], b = b1[i];
		const char *name = nv_reg_name(off);
		char line[160];
		std::snprintf(line, sizeof(line), "0x%06x%s%s: 0x%08x -> 0x%08x (lo %u -> %u, hi %u -> %u)",
		              (unsigned)off, name ? " " : "", name ? name : "", (unsigned)a, (unsigned)b,
		              (unsigned)(a & 0xffff), (unsigned)(b & 0xffff), (unsigned)(a >> 16), (unsigned)(b >> 16));
		out.push_back(line);
	}
	if (live != nullptr)
		*live = nlive;
	return out;
}

std::string video_status_str(const u8 *p)
{
	auto le = [p](int o, int n) {
		u32 v = 0;
		for (int i = n - 1; i >= 0; i--)
			v = v << 8 | p[o + i];
		return v;
	};
	char b[80];
	std::snprintf(b, sizeof(b), "%ux%u, aspect %u/%u", (unsigned)le(0, 4), (unsigned)le(4, 4),
	              (unsigned)le(8, 2), (unsigned)le(10, 2));
	return b;
}

std::string words_str(const u8 *p, usize n)
{
	std::string out;
	for (usize i = 0; i + 4 <= n; i += 4) {
		char b[12];
		std::snprintf(b, sizeof(b), "%s%08x", i ? " " : "",
		              (unsigned)(p[i] | p[i + 1] << 8 | p[i + 2] << 16 | (u32)p[i + 3] << 24));
		out += b;
	}
	return out;
}

std::string rect_str(bool automatic, const i32 *src, const i32 *dst)
{
	if (automatic)
		return "auto";
	char b[96];
	std::snprintf(b, sizeof(b), "src %d,%d-%d,%d -> dst %d,%d-%d,%d", (int)src[0], (int)src[1],
	              (int)src[2], (int)src[3], (int)dst[0], (int)dst[1], (int)dst[2], (int)dst[3]);
	return b;
}

} // namespace pure

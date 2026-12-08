// pure.cpp - see pure.h.
#include "pure.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace pure {
namespace {

u16 le16(const u8 *p) { return (u16)(p[0] | (p[1] << 8)); }
u32 le32(const u8 *p) { return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24); }
u64 le64(const u8 *p) { return (u64)le32(p) | ((u64)le32(p + 4) << 32); }

} // namespace

PciDev parse_pci_info(const u8 *raw)
{
	PciDev d;
	d.device = le16(raw + kPciOffDevice);
	d.vendor = le16(raw + kPciOffVendor);
	d.bus = raw[kPciOffBus];
	d.devfunc = raw[kPciOffDevFunc];
	d.mem_translation = le64(raw + kPciOffMemTrans);
	for (int i = 0; i < 6; i++) {
		d.pci_base[i] = le64(raw + kPciOffPciBase + 8 * i);
		d.cpu_base[i] = le64(raw + kPciOffCpuBase + 8 * i);
		d.size[i] = le32(raw + kPciOffSize + 4 * i);
	}
	return d;
}

void put_pci_ids(u8 *raw, u16 vendor, u16 device)
{
	raw[kPciOffDevice] = (u8)device;
	raw[kPciOffDevice + 1] = (u8)(device >> 8);
	raw[kPciOffVendor] = (u8)vendor;
	raw[kPciOffVendor + 1] = (u8)(vendor >> 8);
}

std::string parse_dsp_image(const std::vector<u8> &elf, std::vector<DspRecord> &out)
{
	out.clear();
	if (elf.size() < 0x34 || std::memcmp(elf.data(), "\x7f" "ELF", 4) != 0 || elf[4] != 1 ||
	    elf[5] != 1)
		return "not a 32-bit little-endian ELF";
	u32 shoff = le32(&elf[0x20]);
	u16 shentsize = le16(&elf[0x2e]), shnum = le16(&elf[0x30]), shstrndx = le16(&elf[0x32]);
	if (shentsize < 40 || shstrndx >= shnum || (u64)shoff + (u64)shnum * shentsize > elf.size())
		return "bad section table";
	auto sh = [&](u32 i, u32 field) { return le32(&elf[shoff + i * shentsize + field * 4]); };
	u32 str_off = sh(shstrndx, 4), str_size = sh(shstrndx, 5);
	if ((u64)str_off + str_size > elf.size())
		return "bad section names";
	for (u32 i = 0; i < shnum; i++) {
		u32 name = sh(i, 0);
		if (name >= str_size)
			continue;
		const char *s = (const char *)&elf[str_off + name];
		usize left = str_size - name;
		if (std::memchr(s, 0, left) == nullptr || std::strcmp(s, ".nvidia.dspcode") != 0)
			continue;
		u32 off = sh(i, 4), size = sh(i, 5);
		if ((u64)off + size > elf.size())
			return ".nvidia.dspcode past the file's end";
		u32 p = off, end = off + size;
		while (p + 8 <= end) {
			DspRecord r;
			r.addr = le32(&elf[p]);
			r.size = le32(&elf[p + 4]);
			r.file_off = p + 8;
			if ((u64)p + 8 + r.size > end)
				return "a record runs past the section";
			out.push_back(r);
			p += 8 + r.size;
		}
		if (out.empty())
			return "no records";
		return "";
	}
	return "no .nvidia.dspcode section";
}

bool dsp_read(const std::vector<u8> &elf, const std::vector<DspRecord> &recs, u32 addr, u8 *out,
              u32 n)
{
	for (const DspRecord &r : recs)
		if (addr >= r.addr && (u64)addr + n <= (u64)r.addr + r.size) {
			std::memcpy(out, &elf[r.file_off + (addr - r.addr)], n);
			return true;
		}
	return false;
}

bool dsp_cinit(const std::vector<u8> &elf, const std::vector<DspRecord> &recs, u32 data_addr,
               Cinit &out)
{
	u8 hdr[8];
	if (!dsp_read(elf, recs, data_addr - 8, hdr, 8))
		return false;
	out.size = le32(hdr);
	out.dest = le32(hdr + 4);
	if (out.size == 0 || out.size > 0x10000)
		return false;
	out.data.resize(out.size);
	return dsp_read(elf, recs, data_addr, out.data.data(), out.size);
}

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

std::vector<Range> parse_asinfo(const std::string &text)
{
	std::vector<Range> out;
	usize pos = 0;
	while (pos < text.size()) {
		usize nl = text.find('\n', pos);
		std::string line = text.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos);
		pos = nl == std::string::npos ? text.size() : nl + 1;
		while (!line.empty() && (line.back() == '\r' || line.back() == ' '))
			line.pop_back();
		const std::string tag = "n:memory/ram";
		if (line.size() < tag.size() || line.compare(line.size() - tag.size(), tag.size(), tag) != 0)
			continue;
		usize paren = line.find(')');
		if (paren == std::string::npos)
			continue;
		const char *p = line.c_str() + paren + 1;
		char *e = nullptr;
		u64 a = std::strtoull(p, &e, 16);
		if (e == p || *e != '-')
			continue;
		p = e + 1;
		u64 b = std::strtoull(p, &e, 16);
		if (e == p || b < a)
			continue;
		out.push_back({a, b});
	}
	return out;
}

std::vector<Range> default_ram()
{
	return {{0x08000000, 0x0fffffff}, {0x40000000, 0x47ffffff}, {0x50000000, 0x5dbfffff}};
}

bool in_ranges(const std::vector<Range> &ranges, u64 a, u64 n)
{
	for (const Range &r : ranges)
		if (n != 0 && a >= r.start && a + n - 1 <= r.end && a + n - 1 >= a)
			return true;
	return false;
}

void iom_words(const IomWords &w, const u8 *page, u16 out[3])
{
	for (u32 i = 0; i < 3; i++)
		out[i] = i < w.n ? le16(page + w.offs[i]) : 0;
}

bool iom_words_are(const IomWords &w, const u8 *page, u16 want)
{
	u16 v[3];
	iom_words(w, page, v);
	for (u32 i = 0; i < w.n; i++)
		if (v[i] != want)
			return false;
	return true;
}

void iom_set_words(const IomWords &w, u8 *page, u16 v)
{
	for (u32 i = 0; i < w.n; i++) {
		page[w.offs[i]] = (u8)v;
		page[w.offs[i] + 1] = (u8)(v >> 8);
	}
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

bool rm_rec_ok(const u32 *w, u32 pitch)
{
	u32 h = w[kRecInH / 4];
	return (w[kRecInW / 4] == 720 || w[kRecInW / 4] == 800) && w[kRecOutW / 4] == 720 &&
	       w[kRecOutH / 4] == h && (h == 480 || h == 488 || h == 576) && pitch != 0 &&
	       w[kRecPitch / 4] == pitch;
}

std::vector<u32> rm_find_recs(const u8 *buf, usize n, u32 base, u32 pitch)
{
	std::vector<u32> out;
	for (usize off = 0; off + kRecWords * 4 <= n; off += 4) {
		u32 w[kRecWords];
		std::memcpy(w, buf + off, sizeof(w));
		if (rm_rec_ok(w, pitch))
			out.push_back(base + (u32)off);
	}
	return out;
}

u32 pme_hscale(u32 in_w, u32 out_w)
{
	if (out_w == 0)
		return 0;
	return 0x80000000u | (((in_w << 16) / out_w) & 0x0fffffffu);
}

bool rm_seg_ok(u32 flags, u64 size)
{
	return (flags & kMapShareMask) == kMapPrivate && (flags & kMapProtWrite) != 0 &&
	       (flags & kMapPhys) == 0 && size > 0 && size <= (16u << 20);
}

bool is_mvk(u32 w) { return (w & 0x7c) == 0x28; }
u16 mvk_get(u32 w) { return (u16)((w >> 7) & 0xffff); }
u32 mvk_set(u32 w, u16 v) { return (w & ~(0xffffu << 7)) | ((u32)v << 7); }

std::string dsp800_code(const std::vector<u8> &elf, const std::vector<DspRecord> &recs,
                        std::vector<WordPatch> &out)
{
	struct Spot {
		u32 addr;
		bool mvk;
		u16 old_v, new_v;
		const char *what;
	};
	const Spot spots[] = {
		{0x80861b58, true, 720, 800, "decoder maxWidth"},
		{0x80861b44, true, 576, 480, "decoder maxHeight"},
		{0x809c0300, true, 46, 51, "SPS width limit (macroblocks)"},
		{0x8093c568, false, 720, 800, "decoder output pitch"},
		{0x80860324, true, 720, 800, "frame pool pitch"},
		{0x80860330, true, 360, 400, "frame pool chroma pitch"},
	};
	for (const Spot &s : spots) {
		u8 b[4];
		if (!dsp_read(elf, recs, s.addr, b, 4))
			return std::string(s.what) + ": not in the image";
		u32 w = le32(b);
		WordPatch p{s.addr, w, 0, s.what};
		if (s.mvk) {
			if (!is_mvk(w) || mvk_get(w) != s.old_v)
				return std::string(s.what) + ": not MVK " + std::to_string(s.old_v);
			p.new_v = mvk_set(w, s.new_v);
		} else {
			if (w != s.old_v)
				return std::string(s.what) + ": not " + std::to_string(s.old_v);
			p.new_v = s.new_v;
		}
		out.push_back(p);
	}
	return "";
}

std::string ntsc800(const std::vector<u32> &live, u32 dest, std::vector<WordPatch> &out)
{
	struct Field {
		u32 off;
		u32 old_v, new_v;
		const char *what;
	};
	auto wh = [](u32 lo, u32 hi) { return lo | (hi << 16); };
	const Field fields[] = {
		{0x30, wh(720, 240), wh(800, 240), "field 1 picture"},
		{0x38, wh(720, 240), wh(800, 240), "field 2 picture"},
		{0x3c, wh(720, 856), wh(800, 856), "h-blank start / stop"},
		{0x40, wh(720, 1), wh(800, 1), "v-blank x (720)"},
		{0x44, wh(720, 21), wh(800, 21), "v-blank x (720)"},
		{0x48, wh(360, 263), wh(400, 263), "v-blank x (360)"},
		{0x4c, wh(360, 284), wh(400, 284), "v-blank x (360)"},
		{0x50, wh(720, 1), wh(800, 1), "v-blank x (720)"},
		{0x54, wh(360, 263), wh(400, 263), "v-blank x (360)"},
		{0x58, wh(736, 800), wh(816, 856), "h-sync start / stop"},
		{0x5c, wh(736, 4), wh(816, 4), "v-sync x (736)"},
		{0x60, wh(736, 7), wh(816, 7), "v-sync x (736)"},
		{0x7c, 90, 100, "threshold (pitch / 8)"},
	};
	for (const Field &f : fields) {
		if (f.off / 4 >= live.size())
			return "table too short";
		u32 v = live[f.off / 4];
		if (v != f.old_v && v != f.new_v) {
			char b[96];
			std::snprintf(b, sizeof(b), "ntsc+0x%02x %s: 0x%08x, not 0x%08x", (unsigned)f.off, f.what,
			              (unsigned)v, (unsigned)f.old_v);
			return b;
		}
		out.push_back({dest + f.off, f.old_v, f.new_v, std::string("ntsc ") + f.what});
	}
	return "";
}

std::string ntsc_defval(const std::vector<u32> &live, u32 dest, u32 v, std::vector<WordPatch> &out)
{
	if (kNtscDefVal / 4 >= live.size())
		return "table too short";
	if (live[kNtscDefOn / 4] != 1)
		return "ntsc+0x10 (default value on) is not 1";
	u32 w = live[kNtscDefVal / 4];
	if (w != kDefBlack && w != v) {
		char b[80];
		std::snprintf(b, sizeof(b), "ntsc+0x70 default value: 0x%08x, not 0x%08x", (unsigned)w,
		              (unsigned)kDefBlack);
		return b;
	}
	out.push_back({dest + kNtscDefVal, kDefBlack, v, "ntsc default value"});
	return "";
}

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

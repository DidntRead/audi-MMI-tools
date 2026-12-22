// v800_pure.cpp - see v800_pure.h.
#include "v800_pure.h"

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

bool iom_page_matches(const IomWords &w, const u8 *mem, const u8 *file, u16 alt, bool *is_alt)
{
	if (std::memcmp(mem, file, kPage) == 0) {
		if (is_alt != nullptr)
			*is_alt = false;
		return true;
	}
	u8 tmp[kPage];
	std::memcpy(tmp, file, kPage);
	iom_set_words(w, tmp, alt);
	if (std::memcmp(mem, tmp, kPage) == 0) {
		if (is_alt != nullptr)
			*is_alt = true;
		return true;
	}
	return false;
}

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

std::string dsp_lowlat_code(const std::vector<u8> &elf, const std::vector<DspRecord> &recs,
                            std::vector<WordPatch> &out, bool tff, bool delay1)
{
	struct Patch {
		u32 addr, old_v, new_v;
		const char *what;
	};
	// Cave words MUST precede the hook branch so paged_write() writes the
	// cave before redirecting execution; revert runs in reverse order.
	const Patch base[] = {
		{0x808607acu, 0x0213e05bu, 0x01bc22e4u, "lowlat cave: ldw codec"},
		{0x808607b0u, 0x0211a264u, 0x02001828u, "lowlat cave: mvk 48, a4"},
		{0x808607b4u, 0x020c9f83u, 0x02802428u, "lowlat cave: mvk 72, a5"},
		{0x808607b8u, 0x01907b80u, 0x030010a8u, "lowlat cave: mvk 33, a6"},
		{0x808607bcu, 0x00000000u, 0x00000000u, "lowlat cave: nop"},
		{0x808607c0u, 0x018e0ca0u, 0x008c8a64u, "lowlat cave: ldw configured mark"},
		{0x808607c4u, 0x01907078u, 0x010caa64u, "lowlat cave: ldw packet missing"},
		{0x808607c8u, 0x01906078u, 0x000cca66u, "lowlat cave: ldw codec type"},
		{0x808607ccu, 0x01bc82f4u, 0x02801928u, "lowlat cave: mvk 50, a5"},
		{0x808607d0u, 0x00002000u, 0x00002000u, "lowlat cave: nop 2"},
		{0x808607d4u, 0x023ca286u, 0x0f66dc10u, "lowlat cave: b 0x80813ea0"},
		{0x808607d8u, 0x023c22e4u, 0x00780052u, "lowlat cave: addk -4096, b0"},
		{0x808607dcu, 0x01bcc284u, 0x210000a8u, "lowlat cave: [b0] mvk 1, a2"},
		{0x808607e0u, 0x00004000u, 0xb0800028u, "lowlat cave: [!a2] mvk 0, a1"},
		{0x808607e4u, 0x0213e05bu, 0x00000000u, "lowlat cave: nop"},
		{0x808607e8u, 0x0211c264u, 0x008caa74u, "lowlat cave: stw current mark"},
		{0x80813e80u, 0x00002000u, 0x00992590u, "video task low-water hook branch"},
		{0x80813e84u, 0x02001828u, 0x00008000u, "video task low-water hook nop 5"},
		{0x808139d0u, 0x020000eau, 0x0200102au, "video task request threshold (64K -> 32 B)"},
	};
	const Patch tff_patches[] = {
		{0x80862978u, 0x0280a35au, 0x0284a35au, "H264BP path 1 top_field_first 0 -> 1"},
		{0x80862e20u, 0x0280a35au, 0x0284a35au, "H264BP path 2 top_field_first 0 -> 1"},
	};
	const Patch delay1_patches[] = {
		{0x809b5924u, 0x0200082au, 0x020000aau, "H264BP DPB delay cap 16 -> 1 (mvk b4)"},
		{0x809b592cu, 0x32000828u, 0x320000a8u, "H264BP DPB delay cap 16 -> 1 (mvk a4)"},
		{0x809b6438u, 0x02107af2u, 0x0210faf2u, "H264BP picture stores delay+3 -> delay+7 (b4)"},
		{0x809b6444u, 0x03906058u, 0x0390e058u, "H264BP picture stores delay+3 -> delay+7 (a7)"},
	};
	std::vector<WordPatch> staged;
	auto check_add = [&](const Patch &s) -> std::string {
		u8 b[4];
		if (!dsp_read(elf, recs, s.addr, b, 4))
			return std::string(s.what) + ": not in the image";
		u32 w = le32(b);
		if (w != s.old_v) {
			char msg[128];
			std::snprintf(msg, sizeof(msg), "%s at 0x%08x: 0x%08x, not 0x%08x",
			              s.what, (unsigned)s.addr, (unsigned)w, (unsigned)s.old_v);
			return msg;
		}
		staged.push_back({s.addr, s.old_v, s.new_v, s.what});
		return "";
	};
	for (const Patch &s : base) {
		std::string err = check_add(s);
		if (!err.empty())
			return err;
	}
	if (tff) {
		for (const Patch &s : tff_patches) {
			std::string err = check_add(s);
			if (!err.empty())
				return err;
		}
	}
	if (delay1) {
		for (const Patch &s : delay1_patches) {
			std::string err = check_add(s);
			if (!err.empty())
				return err;
		}
	}
	out.insert(out.end(), staged.begin(), staged.end());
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

} // namespace pure

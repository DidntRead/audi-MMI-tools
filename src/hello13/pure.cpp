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

std::vector<usize> find_page(const u8 *buf, usize n, const u8 *page)
{
	std::vector<usize> out;
	for (usize off = 0; off + kPage <= n; off += kPage) {
		if (std::memcmp(buf + off, page, 32) != 0)
			continue;
		if (std::memcmp(buf + off, page, kPage) == 0)
			out.push_back(off);
	}
	return out;
}

void iom_words(const u8 *page, u16 out[3])
{
	for (int i = 0; i < 3; i++)
		out[i] = le16(page + kIomWordOff[i]);
}

bool iom_words_are(const u8 *page, u16 want)
{
	u16 w[3];
	iom_words(page, w);
	return w[0] == want && w[1] == want && w[2] == want;
}

void iom_set_words(u8 *page, u16 v)
{
	for (u32 off : kIomWordOff) {
		page[off] = (u8)v;
		page[off + 1] = (u8)(v >> 8);
	}
}

} // namespace pure

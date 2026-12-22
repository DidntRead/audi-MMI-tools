// test_hello13.cpp - the 800-wide video path's pure parts (src/hello13/pure.h,
// src/common/v800/v800_pure.h): the PCI driver's device info, the DSP image's
// records and cinit tables, register notes, RAM ranges from pidin, the page
// search, io-media's width words and devg-NVMiniRM's capture records.
#include "types.h"
#include "check.h"
#include "pure.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

void put32(u8 *p, u32 v)
{
	for (int i = 0; i < 4; i++)
		p[i] = (u8)(v >> (8 * i));
}
void put64(u8 *p, u64 v)
{
	put32(p, (u32)v);
	put32(p + 4, (u32)(v >> 32));
}

void test_pci_info()
{
	u8 raw[pure::kPciInfoSize] = {};
	pure::put_pci_ids(raw, 0x104c, 0x9065);
	raw[pure::kPciOffBus] = 2;
	raw[pure::kPciOffDevFunc] = 0x08;
	put64(raw + pure::kPciOffMemTrans, 0x10000000);
	put64(raw + pure::kPciOffPciBase, 0xd0000008);        // prefetchable flag bit
	put64(raw + pure::kPciOffPciBase + 8, 0xd1000000);
	put64(raw + pure::kPciOffCpuBase, 0xe0000008);
	put64(raw + pure::kPciOffCpuBase + 8, 0xe1000000);
	put32(raw + pure::kPciOffSize, 0x400000);
	put32(raw + pure::kPciOffSize + 4, 0x800000);
	pure::PciDev d = pure::parse_pci_info(raw);
	CHECK_EQ(d.vendor, 0x104c);
	CHECK_EQ(d.device, 0x9065);
	CHECK_EQ(d.bus, 2);
	CHECK_EQ(d.devfunc, 0x08);
	CHECK_EQ(d.mem_translation, 0x10000000);
	CHECK_EQ(pure::bar_addr(d.cpu_base[0]), 0xe0000000);
	CHECK_EQ(d.cpu_base[1], 0xe1000000);
	CHECK_EQ(d.size[0], 0x400000);
	CHECK_EQ(d.size[1], 0x800000);
	CHECK_EQ(d.size[2], 0);
	// the GPU's address as NvElfLoader computes it
	CHECK_EQ(pure::bar_addr(d.pci_base[0] + d.mem_translation), 0xe0000000);
}

// A minimal ELF: header, .nvidia.dspcode, .shstrtab, section table.
std::vector<u8> make_elf(const std::vector<std::pair<u32, std::vector<u8>>> &records)
{
	std::vector<u8> code;
	for (const auto &r : records) {
		u8 h[8];
		put32(h, r.first);
		put32(h + 4, (u32)r.second.size());
		code.insert(code.end(), h, h + 8);
		code.insert(code.end(), r.second.begin(), r.second.end());
	}
	const char names[] = "\0.nvidia.dspcode\0.shstrtab";   // offsets 1, 17
	std::vector<u8> elf(0x34, 0);
	std::memcpy(elf.data(), "\x7f" "ELF", 4);
	elf[4] = 1;
	elf[5] = 1;
	u32 code_off = (u32)elf.size();
	elf.insert(elf.end(), code.begin(), code.end());
	u32 str_off = (u32)elf.size();
	elf.insert(elf.end(), names, names + sizeof(names));
	while (elf.size() % 4)
		elf.push_back(0);
	u32 shoff = (u32)elf.size();
	elf.resize(elf.size() + 3 * 40, 0);
	u8 *sh = &elf[shoff];
	put32(sh + 40 + 0, 1);                 // .nvidia.dspcode
	put32(sh + 40 + 16, code_off);
	put32(sh + 40 + 20, (u32)code.size());
	put32(sh + 80 + 0, 17);                // .shstrtab
	put32(sh + 80 + 16, str_off);
	put32(sh + 80 + 20, (u32)sizeof(names));
	put32(&elf[0x20], shoff);
	elf[0x2e] = 40;
	elf[0x30] = 3;
	elf[0x32] = 2;
	return elf;
}

void test_dsp_image()
{
	// a cinit record like the NTSC table: {size 0x10, dest 0x808f3bb0, data}
	std::vector<u8> cinit(8 + 16, 0);
	put32(&cinit[0], 16);
	put32(&cinit[4], 0x808f3bb0);
	put32(&cinit[8], 0x020d035a);            // 858 x 525
	put32(&cinit[12], 0);
	put32(&cinit[16], 0x00f002d0);           // 720 x 240
	put32(&cinit[20], 0x035802d0);
	std::vector<u8> text = {0x2a, 0x68, 0x01, 0x02};
	std::vector<u8> elf = make_elf({{0x8096f900, cinit}, {0x80861b58, text}});
	std::vector<pure::DspRecord> recs;
	std::string err = pure::parse_dsp_image(elf, recs);
	CHECK_STR(err.c_str(), "");
	CHECK_EQ(recs.size(), 2);
	CHECK_EQ(recs[1].addr, 0x80861b58);
	u8 w[4];
	CHECK(pure::dsp_read(elf, recs, 0x80861b58, w, 4));
	CHECK_EQ(w[0], 0x2a);
	CHECK(!pure::dsp_read(elf, recs, 0x80861b5a, w, 4));   // runs past the record
	pure::Cinit c;
	CHECK(pure::dsp_cinit(elf, recs, 0x8096f908, c));
	CHECK_EQ(c.dest, 0x808f3bb0);
	CHECK_EQ(c.size, 16);
	std::vector<pure::Known> known;
	pure::add_known_words(c, "ntsc", known);
	CHECK_EQ(known.size(), 3);                 // the zero word is left out
	CHECK_STR(known[1].name.c_str(), "ntsc+0x08");

	std::vector<u8> bad(10, 0);
	CHECK(!pure::parse_dsp_image(bad, recs).empty());
}

// The unit's own image, when the extracted firmware is on this machine.
void test_unit_image()
{
	const char *path = "third_party/decomp/P1001_rev51/work/config_survey/efs/mnt/efs-system/etc/NvDspCodecs.elf";
	FILE *f = std::fopen(path, "rb");
	if (f == nullptr) {
		std::printf("test_hello13: %s not here, unit image checks skipped\n", path);
		return;
	}
	std::vector<u8> elf;
	u8 buf[65536];
	usize n;
	while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0)
		elf.insert(elf.end(), buf, buf + n);
	std::fclose(f);
	std::vector<pure::DspRecord> recs;
	std::string err = pure::parse_dsp_image(elf, recs);
	CHECK_STR(err.c_str(), "");
	CHECK_EQ(recs.size(), 86);
	pure::Cinit ntsc, pal;
	CHECK(pure::dsp_cinit(elf, recs, 0x8096f908, ntsc));
	CHECK(pure::dsp_cinit(elf, recs, 0x8096f9a8, pal));
	CHECK_EQ(ntsc.dest, 0x808f3bb0);
	CHECK_EQ(pal.dest, 0x808f3c4c);
	CHECK_EQ(ntsc.size, 0x98);
	// the decoder words of the 800 patch (docs/phone-mirroring.md 7.14)
	const u32 want[][2] = {{0x80861b58, 0x0201682a}, {0x80861b44, 0x0201202a},
	                       {0x809c0300, 0x03001728}, {0x8093c568, 0x000002d0}};
	for (const auto &wv : want) {
		u8 b[4];
		CHECK(pure::dsp_read(elf, recs, wv[0], b, 4));
		u32 v = (u32)b[0] | ((u32)b[1] << 8) | ((u32)b[2] << 16) | ((u32)b[3] << 24);
		CHECK_EQ(v, wv[1]);
	}

	// the 800 patch, built from the image
	std::vector<pure::WordPatch> code;
	err = pure::dsp800_code(elf, recs, code);
	CHECK_STR(err.c_str(), "");
	CHECK_EQ(code.size(), 6);
	CHECK_EQ(code[0].new_v, 0x0201902a);   // maxWidth 800 (docs/phone-mirroring.md 7.14)
	CHECK_EQ(code[1].new_v, 0x0200f02a);   // maxHeight 480
	CHECK_EQ(code[2].new_v, 0x030019a8);   // 51 macroblocks
	CHECK_EQ(code[3].new_v, 0x00000320);   // pitch 800
	CHECK_EQ(code[4].old_v, 0x0201682a);   // pool pitch 720 ...
	CHECK_EQ(pure::mvk_get(code[4].new_v), 800);
	CHECK_EQ(pure::mvk_get(code[5].old_v), 360);
	CHECK_EQ(pure::mvk_get(code[5].new_v), 400);
	for (const pure::WordPatch &p : code)   // in an MVK only the constant changes
		if (pure::is_mvk(p.old_v))
			CHECK_EQ(p.old_v & ~(0xffffu << 7), p.new_v & ~(0xffffu << 7));

	// the live NTSC table = the cinit data (as the car's dsp test read it)
	std::vector<u32> live(ntsc.size / 4);
	std::memcpy(live.data(), ntsc.data.data(), ntsc.size);
	std::vector<pure::WordPatch> tab;
	err = pure::ntsc800(live, ntsc.dest, tab);
	CHECK_STR(err.c_str(), "");
	// low-latency patches on the unit's own image
	std::vector<pure::WordPatch> ll;
	err = pure::dsp_lowlat_code(elf, recs, ll, true, true);
	CHECK_STR(err.c_str(), "");
	CHECK_EQ(ll.size(), 25u);
	// cave words precede hook branch
	CHECK_EQ(ll[0].addr, 0x808607acu);
	CHECK_EQ(ll[16].addr, 0x80813e80u);
	CHECK_EQ(ll[17].addr, 0x80813e84u);
	CHECK_EQ(ll[18].addr, 0x808139d0u);
	CHECK_EQ(ll[19].addr, 0x80862978u);
	CHECK_EQ(ll[20].addr, 0x80862e20u);
	CHECK_EQ(ll[21].addr, 0x809b5924u);
	CHECK_EQ(ll[21].new_v, 0x020000aau);
	CHECK_EQ(ll[22].addr, 0x809b592cu);
	CHECK_EQ(ll[22].new_v, 0x320000a8u);
	CHECK_EQ(ll[23].addr, 0x809b6438u);
	CHECK_EQ(ll[23].new_v, 0x0210faf2u);
	CHECK_EQ(ll[24].addr, 0x809b6444u);
	CHECK_EQ(ll[24].new_v, 0x0390e058u);
	ll.clear();
	err = pure::dsp_lowlat_code(elf, recs, ll, false, true);
	CHECK_STR(err.c_str(), "");
	CHECK_EQ(ll.size(), 23u);
	ll.clear();
	err = pure::dsp_lowlat_code(elf, recs, ll, false, false);
	CHECK_STR(err.c_str(), "");
	CHECK_EQ(ll.size(), 19u);
	CHECK_EQ(tab.size(), 13);
	CHECK_EQ(tab[0].addr, 0x808f3be0);
	CHECK_EQ(tab[0].old_v, 0x00f002d0);
	CHECK_EQ(tab[0].new_v, 0x00f00320);
	CHECK_EQ(tab[9].new_v, 0x03580330);    // h-sync 816..856
	CHECK_EQ(tab[12].addr, 0x808f3bb0 + 0x7c);
	CHECK_EQ(tab[12].new_v, 100);
	// already patched: accepted (a second run after a crash)
	for (const pure::WordPatch &p : tab)
		live[(p.addr - ntsc.dest) / 4] = p.new_v;
	tab.clear();
	err = pure::ntsc800(live, ntsc.dest, tab);
	CHECK_STR(err.c_str(), "");
	// the PAL table is not the NTSC one
	std::vector<u32> pal_live(pal.size / 4);
	std::memcpy(pal_live.data(), pal.data.data(), pal.size);
	tab.clear();
	CHECK(!pure::ntsc800(pal_live, pal.dest, tab).empty());
}

void test_annotate()
{
	std::vector<pure::Known> known = {{0x020d035a, "ntsc+0x30"}, {0x00f002d0, "ntsc+0x38"},
	                                  {0x00f002d0, "ntsc+0x40"}};
	u32 words[4] = {0, 0x020d035a, 0x00f002d0, 0x80000001};
	std::vector<std::string> l = pure::annotate(words, 4, 0x200, known);
	CHECK_EQ(l.size(), 3);
	CHECK_STR(l[0].c_str(), "+0x204 = 0x020d035a  (858 x 525)  = ntsc+0x30");
	CHECK_STR(l[1].c_str(), "+0x208 = 0x00f002d0  (720 x 240)  = ntsc+0x38, ntsc+0x40");
	CHECK_STR(l[2].c_str(), "+0x20c = 0x80000001");
	CHECK_EQ(pure::annotate(words, 4, 0, {}, true).size(), 4);
	std::string sz = pure::size_str(0x035802d0);
	CHECK_STR(sz.c_str(), "720 x 856");
}

void test_asinfo()
{
	// hello10 probe on the car (pidin syspage=asinfo)
	const std::string text =
	    "### $ pidin syspage=asinfo\n"
	    "Section:asinfo offset:0x00000368 size:0x000002e0\n"
	    "    0)                0-ffffffff         o:ffff a:0010 p:100 n:memory\n"
	    "   20)          4000000-7ffffff          o:0000 a:0013 p:100 n:memory/device\n"
	    "   e0)          8000000-fffffff          o:0000 a:0017 p:100 n:memory/ram\n"
	    "  240)          8000000-8007fff          o:00e0 a:0007 p:100 n:memory/ram/sysram\n"
	    "  100)         40000000-47ffffff         o:0000 a:0017 p:100 n:memory/ram\n"
	    "  1e0)          801d108-e383003          o:0000 a:0005 p:100 n:memory/imagefs\n"
	    "  180)         50000000-5dbfffff         o:0120 a:0017 p:100 n:memory/ram\r\n"
	    "  1c0)                0-7ffffff          o:01a0 a:0005 p:100 n:memory/flash\n";
	std::vector<pure::Range> r = pure::parse_asinfo(text);
	CHECK_EQ(r.size(), 3);
	CHECK_EQ(r[0].start, 0x8000000);
	CHECK_EQ(r[0].end, 0xfffffff);
	CHECK_EQ(r[1].start, 0x40000000);
	CHECK_EQ(r[2].end, 0x5dbfffff);
	std::vector<pure::Range> d = pure::default_ram();
	CHECK_EQ(d.size(), r.size());
	for (usize i = 0; i < d.size() && i < r.size(); i++) {
		CHECK_EQ(d[i].start, r[i].start);
		CHECK_EQ(d[i].end, r[i].end);
	}
	CHECK_EQ(pure::parse_asinfo("garbage\n").size(), 0);
}

void test_in_ranges()
{
	std::vector<pure::Range> r = pure::default_ram();
	CHECK(pure::in_ranges(r, 0x08000000, pure::kPage));
	CHECK(pure::in_ranges(r, 0x0ffff000, pure::kPage));
	CHECK(!pure::in_ranges(r, 0x0ffff800, pure::kPage));   // runs past the end
	CHECK(pure::in_ranges(r, 0x5dbff000, pure::kPage));
	CHECK(!pure::in_ranges(r, 0x48000000, pure::kPage));
	CHECK(!pure::in_ranges(r, 0x00001000, pure::kPage));    // flash
	CHECK(!pure::in_ranges(r, 0x08000000, 0));
	CHECK(!pure::in_ranges({}, 0x08000000, pure::kPage));
}

void test_iom_words()
{
	const pure::IomWords &w = pure::kIomCapWidth;
	std::vector<u8> page(pure::kPage, 0xaa);
	pure::iom_set_words(w, page.data(), 720);
	CHECK(pure::iom_words_are(w, page.data(), 720));
	CHECK_EQ(page[0x190], 0xd0);
	CHECK_EQ(page[0x191], 0x02);
	CHECK_EQ(page[0x26e], 0xd0);
	CHECK_EQ(page[0xd21], 0x02);
	pure::iom_set_words(w, page.data(), 800);
	CHECK_EQ(page[0xd20], 0x20);
	CHECK_EQ(page[0xd21], 0x03);
	CHECK(pure::iom_words_are(w, page.data(), 800));
	CHECK_EQ(page[0x192], 0xaa);               // neighbours untouched
	page[0x26e] = 0;
	CHECK(!pure::iom_words_are(w, page.data(), 800));
	CHECK_EQ(w.vaddr(0), 0x0818a190);

	// one word: the others are not looked at
	const pure::IomWords &s = pure::kIomSizeCheck;
	std::vector<u8> p2(pure::kPage, 0);
	pure::iom_set_words(s, p2.data(), 720);
	CHECK(pure::iom_words_are(s, p2.data(), 720));
	CHECK_EQ(p2[0x8ea], 0xd0);
	CHECK_EQ(p2[0], 0);
	CHECK_EQ(s.vaddr(0), 0x080d18ea);

	// iom_page_matches: exact, already-800, unrelated byte change, partial word change
	std::vector<u8> mem = p2;
	bool alt = true;
	CHECK(pure::iom_page_matches(s, mem.data(), p2.data(), 800, &alt));
	CHECK(!alt);
	pure::iom_set_words(s, mem.data(), 800);
	CHECK(pure::iom_page_matches(s, mem.data(), p2.data(), 800, &alt));
	CHECK(alt);
	mem[0] = 1;
	CHECK(!pure::iom_page_matches(s, mem.data(), p2.data(), 800, &alt));
	mem = page;
	std::vector<u8> wfile(pure::kPage, 0xaa);
	pure::iom_set_words(w, wfile.data(), 720);
	mem = wfile;
	pure::iom_set_words(w, mem.data(), 800);
	CHECK(pure::iom_page_matches(w, mem.data(), wfile.data(), 800, &alt));
	CHECK(alt);
	mem[w.offs[1]] = 0;   // partial mismatch
	CHECK(!pure::iom_page_matches(w, mem.data(), wfile.data(), 800, &alt));
}

void test_unit_iom()
{
	const char *path = "third_party/decomp/P1001_rev51/work/config_survey/efs/mnt/efs-system/sbin/io-media-nvidia";
	FILE *f = std::fopen(path, "rb");
	if (f == nullptr) {
		std::printf("test_hello13: %s not here, io-media checks skipped\n", path);
		return;
	}
	for (const pure::IomWords *w : {&pure::kIomCapWidth, &pure::kIomSizeCheck}) {
		std::vector<u8> page(pure::kPage);
		CHECK_EQ(std::fseek(f, (long)w->page_off, SEEK_SET), 0);
		CHECK_EQ(std::fread(page.data(), 1, page.size(), f), page.size());
		CHECK(pure::iom_words_are(*w, page.data(), w->orig));
	}
	std::fclose(f);
}

void test_cap_obj()
{
	const u32 r = 0x0839a000;
	CHECK(pure::cap_obj_ok(r, r + 0x614, 720, 480));
	CHECK(pure::cap_obj_ok(r, r + 0x614 + 0x5c, 800, 576));
	CHECK(!pure::cap_obj_ok(r, r + 0x618, 720, 480));     // not a config
	CHECK(!pure::cap_obj_ok(r, r + 0x614, 704, 480));
	CHECK(!pure::cap_obj_ok(r, r + 0x614, 720, 488));
	CHECK(!pure::cap_obj_ok(0, 0x614, 720, 480));
	CHECK(!pure::cap_obj_ok(r, r + 0x728, 720, 480));     // +0x728 is the pointer itself
	CHECK(!pure::cap_obj_ok(r, 0xfffff8ce, 720, 480));    // unset after boot (5.12 v2)
	CHECK_EQ(pure::cap_slot(r, r + 0x6cc), 2);
	CHECK_EQ(pure::cap_slot(r, r + 0x728), -1);
	CHECK(pure::cap_size_ok(800, 480));
	CHECK(!pure::cap_size_ok(0, 0));
}

void test_rm_recs()
{
	// the unit's record during a 30 fps stream: 720 x 488 in and out, pitch 0xc00
	const u32 rec[pure::kRecWords] = {720, 488, 720, 488, 0x01512000, 0xc00};
	CHECK(pure::rm_rec_ok(rec, 0xc00));
	CHECK(!pure::rm_rec_ok(rec, 0xa00));                   // another pitch
	CHECK(!pure::rm_rec_ok(rec, 0));
	u32 r[pure::kRecWords];
	std::memcpy(r, rec, sizeof(r));
	r[0] = 800;
	CHECK(pure::rm_rec_ok(r, 0xc00));                       // ours, for the way back
	r[2] = 800;
	CHECK(!pure::rm_rec_ok(r, 0xc00));                      // output 800: not ours
	std::memcpy(r, rec, sizeof(r));
	r[1] = r[3] = 576;
	CHECK(pure::rm_rec_ok(r, 0xc00));                       // PAL
	r[3] = 488;
	CHECK(!pure::rm_rec_ok(r, 0xc00));                      // lines in != out
	r[1] = r[3] = 708;
	CHECK(!pure::rm_rec_ok(r, 0xc00));
	std::memcpy(r, rec, sizeof(r));
	r[0] = 708;
	CHECK(!pure::rm_rec_ok(r, 0xc00));                      // the camera's viewport

	// two records 0x30 apart, one 2 bytes off alignment, junk around
	std::vector<u8> buf(0x200, 0x11);
	std::memcpy(buf.data() + 0x40, rec, sizeof(rec));
	std::memcpy(buf.data() + 0x70, rec, sizeof(rec));
	std::memcpy(buf.data() + 0x102, rec, sizeof(rec));
	std::memcpy(buf.data() + 0x1e8, rec, sizeof(rec));     // ends exactly at the buffer's end
	std::vector<u32> at = pure::rm_find_recs(buf.data(), buf.size(), 0x08100000, 0xc00);
	CHECK_EQ(at.size(), 3u);
	if (at.size() == 3) {
		CHECK_EQ(at[0], 0x08100040u);
		CHECK_EQ(at[1], 0x08100070u);
		CHECK_EQ(at[2], 0x081001e8u);
	}
	CHECK(pure::rm_find_recs(buf.data(), 0x1ff, 0, 0xc00).size() == 2);

	// +0x46c as the unit shows it, and what 800 in makes of it
	CHECK_EQ(pure::pme_hscale(720, 720), 0x80010000u);
	CHECK_EQ(pure::pme_hscale(800, 720), 0x80011c71u);
	CHECK_EQ(pure::pme_hscale(800, 0), 0u);

	CHECK(pure::rm_seg_ok(0x00080302, 0x10000));            // MAP_PRIVATE|MAP_ANON, rw
	CHECK(!pure::rm_seg_ok(0x00080301, 0x10000));           // shared
	CHECK(!pure::rm_seg_ok(0x00000102, 0x10000));           // read only
	CHECK(!pure::rm_seg_ok(0x00010302, 0x1000));            // device memory
	CHECK(!pure::rm_seg_ok(0x00080302, 64u << 20));         // too big
	CHECK(!pure::rm_seg_ok(0x00080302, 0));
}

// The literal-pool words behind the register table of hw-vid-research.md 3.4.
void test_unit_rm()
{
	const char *path = "third_party/HN+R_EU_AU_P1001/extracted/MU9411/ifs-root/51/mnt/ifs-root/usr/bin/devg-NVMiniRM";
	FILE *f = std::fopen(path, "rb");
	if (f == nullptr) {
		std::printf("test_hello13: %s not here, devg-NVMiniRM checks skipped\n", path);
		return;
	}
	const u32 spots[][2] = {
		{0x080b33dc, 0x200440}, {0x080b33e0, 0x200448}, {0x080b33e4, 0x200450},
		{0x080b35d4, 0x200468}, {0x080b36ec, 0x20046c}, {0x080b3a50, 0x2004f0},
	};
	for (const auto &sp : spots) {
		u8 b[4] = {};
		CHECK_EQ(std::fseek(f, (long)(sp[0] - 0x08040000), SEEK_SET), 0);   // text at file offset 0
		CHECK_EQ(std::fread(b, 1, 4, f), 4u);
		u32 v = (u32)b[0] | ((u32)b[1] << 8) | ((u32)b[2] << 16) | ((u32)b[3] << 24);
		CHECK_EQ(v, sp[1]);
	}
	std::fclose(f);
}

void test_mvk()
{
	CHECK(pure::is_mvk(0x0201682a));
	CHECK_EQ(pure::mvk_get(0x0201682a), 720);
	CHECK_EQ(pure::mvk_set(0x0201682a, 800), 0x0201902a);
	CHECK_EQ(pure::mvk_set(0x03001728, 51), 0x030019a8);
	CHECK(!pure::is_mvk(0x000002d0));
}

void test_defval()
{
	std::vector<u32> live(0x98 / 4, 0);
	live[pure::kNtscDefOn / 4] = 1;
	live[pure::kNtscDefVal / 4] = pure::kDefBlack;
	std::vector<pure::WordPatch> out;
	CHECK(pure::ntsc_defval(live, 0x808f3bb0, pure::kDefMagenta, out).empty());
	CHECK_EQ(out.size(), 1u);
	CHECK_EQ(out[0].addr, 0x808f3c20u);
	CHECK_EQ(out[0].old_v, pure::kDefBlack);
	CHECK_EQ(out[0].new_v, pure::kDefMagenta);
	live[pure::kNtscDefVal / 4] = pure::kDefMagenta;   // already written: still the same patch
	out.clear();
	CHECK(pure::ntsc_defval(live, 0x808f3bb0, pure::kDefMagenta, out).empty());
	live[pure::kNtscDefVal / 4] = 0x12345678;
	CHECK(!pure::ntsc_defval(live, 0x808f3bb0, pure::kDefMagenta, out).empty());
	live[pure::kNtscDefVal / 4] = pure::kDefBlack;
	live[pure::kNtscDefOn / 4] = 0;
	CHECK(!pure::ntsc_defval(live, 0x808f3bb0, pure::kDefMagenta, out).empty());
}

void test_frame_descs()
{
	// 800 x 480 4:2:2 planar: Y 384000, Cb / Cr 192000 each
	const u32 y = 0x80b00000, cb = y + 800 * 480, cr = cb + 400 * 480;
	CHECK(pure::frame_desc_ok(y, cb, cr));
	CHECK(pure::frame_desc_ok(y, y + 720 * 576, y + 720 * 576 + 360 * 576));
	CHECK(!pure::frame_desc_ok(y, cb, cr + 4));          // Cr plane not half
	CHECK(!pure::frame_desc_ok(y + 2, cb + 2, cr + 2));  // not 8-aligned
	CHECK(!pure::frame_desc_ok(0x00010000, 0x00010000 + 800 * 480, 0x00010000 + 1200 * 480));
	CHECK(!pure::frame_desc_ok(y, y + 0x100, y + 0x180)); // too small for a picture
	CHECK_EQ(pure::plane_pitch(800 * 480), 800u);
	CHECK_EQ(pure::plane_pitch(720 * 480), 720u);
	CHECK_EQ(pure::plane_pitch(720 * 576), 720u);
	CHECK_EQ(pure::plane_pitch(1234), 0u);

	// a descriptor at buf + 0x40 (triple at +0x74) and one whose start lies
	// before the buffer (triple at +0x10)
	std::vector<u8> buf(0x100, 0);
	put32(&buf[0x40 + 0x34], y);
	put32(&buf[0x40 + 0x38], cb);
	put32(&buf[0x40 + 0x3c], cr);
	put32(&buf[0x10], y + 0x100000);
	put32(&buf[0x14], cb + 0x100000);
	put32(&buf[0x18], cr + 0x100000);
	std::vector<pure::FrameDesc> f = pure::find_frame_descs(buf.data(), buf.size(), 0x80c00000);
	CHECK_EQ(f.size(), 2u);
	CHECK_EQ(f[0].at, 0x80c00000u + 0x10 - 0x34);
	CHECK_EQ(f[0].y, y + 0x100000);
	CHECK_EQ(f[1].at, 0x80c00040u);
	CHECK_EQ(f[1].y_bytes(), 800u * 480);
	// the triple's last word must be inside the buffer
	CHECK_EQ(pure::find_frame_descs(buf.data(), 0x40 + 0x3c, 0x80c00000).size(), 1u);
}

void test_lines()
{
	// UYVY: chroma 0x80, luma black 16 / green-ish 145 / white 235
	std::vector<u8> uyvy;
	const u8 ys[] = {16, 16, 145, 145, 235, 200, 16, 16};
	for (u8 v : ys) {
		uyvy.push_back(0x80);
		uyvy.push_back(v);
	}
	std::vector<u8> l = pure::line_luma(uyvy.data(), 8, 2, 1);
	CHECK_EQ(l[2], 145);
	CHECK_EQ(l[5], 200);
	pure::Lit lit = pure::lit_span(l, 40);
	CHECK_EQ(lit.first, 2);
	CHECK_EQ(lit.last, 5);
	// YUYV
	std::vector<u8> yuyv;
	for (u8 v : ys) {
		yuyv.push_back(v);
		yuyv.push_back(0x80);
	}
	CHECK_EQ(pure::line_luma(yuyv.data(), 8, 2, 0)[4], 235);
	// planar, all black
	std::vector<u8> black(20, 16);
	pure::Lit none = pure::lit_span(black, 40);
	CHECK_EQ(none.first, -1);
	CHECK_EQ(none.last, -1);
	std::string rep = pure::line_report(l, 40);
	CHECK(rep.find("lit 2..5 of 8") == 0);
	CHECK(rep.find("left 16 16 145 145 235 200 16 16") != std::string::npos);
}

void test_reg_diff()
{
	// word 0 live in A, word 1 equal, word 2 differs, word 3 live in B
	const u32 a1[4] = {1, 5, 0x00000000, 7}, a2[4] = {2, 5, 0x00000000, 7};
	const u32 b1[4] = {3, 5, 0x0001000c, 7}, b2[4] = {3, 5, 0x0001000c, 8};
	unsigned live = 0;
	std::vector<std::string> d = pure::reg_diff(a1, a2, b1, b2, 4, 0x008928, &live);
	CHECK_EQ(live, 2);
	CHECK_EQ(d.size(), 1);
	CHECK_STR(d[0].c_str(), "0x008930 POINT_IN0: 0x00000000 -> 0x0001000c (lo 0 -> 12, hi 0 -> 1)");
	CHECK(pure::nv_reg_name(0x008958) != nullptr);
	CHECK(pure::nv_reg_name(0x008004) == nullptr);
	CHECK_EQ(pure::hsync_word(816, 856), 0x03580330u);
	CHECK_EQ(pure::hsync_word(736, 800), 0x032002e0u);
}

} // namespace

void test_video_strs()
{
	u8 st[12] = {};
	put32(st, 800);
	put32(st + 4, 480);
	st[8] = 166;
	st[10] = 100;
	CHECK(pure::video_status_str(st) == "800x480, aspect 166/100");
	CHECK(pure::words_str(st, 8) == "00000320 000001e0");
	CHECK(pure::words_str(st, 3).empty());
	const i32 src[4] = {0, 0, 720, 480}, dst[4] = {0, 0, 800, 480};
	CHECK(pure::rect_str(true, src, dst) == "auto");
	CHECK(pure::rect_str(false, src, dst) == "src 0,0-720,480 -> dst 0,0-800,480");
}

void test_dsp_lowlat()
{
	auto put_w = [](std::vector<u8> &v, u32 val) {
		u8 b[4];
		put32(b, val);
		v.insert(v.end(), b, b + 4);
	};
	// Synthetic records covering all low-latency patch sites
	std::vector<u8> rec_req;
	put_w(rec_req, 0x020000eau);
	std::vector<u8> rec_hook;
	put_w(rec_hook, 0x00002000u);
	put_w(rec_hook, 0x02001828u);
	std::vector<u8> rec_cave;
	const u32 cave_old[] = {
		0x0213e05bu, 0x0211a264u, 0x020c9f83u, 0x01907b80u,
		0x00000000u, 0x018e0ca0u, 0x01907078u, 0x01906078u,
		0x01bc82f4u, 0x00002000u, 0x023ca286u, 0x023c22e4u,
		0x01bcc284u, 0x00004000u, 0x0213e05bu, 0x0211c264u,
	};
	for (u32 w : cave_old)
		put_w(rec_cave, w);
	std::vector<u8> rec_tff1, rec_tff2, rec_d1, rec_d2, rec_s1, rec_s2;
	put_w(rec_tff1, 0x0280a35au);
	put_w(rec_tff2, 0x0280a35au);
	put_w(rec_d1, 0x0200082au);
	put_w(rec_d2, 0x32000828u);
	put_w(rec_s1, 0x02107af2u);
	put_w(rec_s2, 0x03906058u);

	std::vector<u8> elf = make_elf({
		{0x808139d0u, rec_req},
		{0x80813e80u, rec_hook},
		{0x808607acu, rec_cave},
		{0x80862978u, rec_tff1},
		{0x80862e20u, rec_tff2},
		{0x809b5924u, rec_d1},
		{0x809b592cu, rec_d2},
		{0x809b6438u, rec_s1},
		{0x809b6444u, rec_s2},
	});
	std::vector<pure::DspRecord> recs;
	std::string err = pure::parse_dsp_image(elf, recs);
	CHECK_STR(err.c_str(), "");
	std::vector<pure::WordPatch> out;
	err = pure::dsp_lowlat_code(elf, recs, out, true, true);
	CHECK_STR(err.c_str(), "");
	CHECK_EQ(out.size(), 25u);
	// cave before hook branch, hook branch before req threshold
	usize idx_cave = 0, idx_branch = 0;
	for (usize i = 0; i < out.size(); i++) {
		if (out[i].addr == 0x808607acu)
			idx_cave = i;
		if (out[i].addr == 0x80813e80u)
			idx_branch = i;
	}
	CHECK(idx_cave < idx_branch);
	out.clear();
	err = pure::dsp_lowlat_code(elf, recs, out, true, false);
	CHECK_STR(err.c_str(), "");
	CHECK_EQ(out.size(), 21u);
	out.clear();
	err = pure::dsp_lowlat_code(elf, recs, out, false, true);
	CHECK_STR(err.c_str(), "");
	CHECK_EQ(out.size(), 23u);
	out.clear();
	err = pure::dsp_lowlat_code(elf, recs, out, false, false);
	CHECK_STR(err.c_str(), "");
	CHECK_EQ(out.size(), 19u);

	// Mismatched old word at a delay1 site must fail without appending anything
	rec_s2[0] ^= 0xff;
	elf = make_elf({
		{0x808139d0u, rec_req},
		{0x80813e80u, rec_hook},
		{0x808607acu, rec_cave},
		{0x80862978u, rec_tff1},
		{0x80862e20u, rec_tff2},
		{0x809b5924u, rec_d1},
		{0x809b592cu, rec_d2},
		{0x809b6438u, rec_s1},
		{0x809b6444u, rec_s2},
	});
	err = pure::parse_dsp_image(elf, recs);
	CHECK_STR(err.c_str(), "");
	out.clear();
	CHECK(!pure::dsp_lowlat_code(elf, recs, out, true, true).empty());
	CHECK_EQ(out.size(), 0u);
	rec_s2[0] ^= 0xff;

	// Mismatched old word must fail without appending anything
	rec_req[0] ^= 0xff;
	elf = make_elf({
		{0x808139d0u, rec_req},
		{0x80813e80u, rec_hook},
		{0x808607acu, rec_cave},
		{0x80862978u, rec_tff1},
		{0x80862e20u, rec_tff2},
		{0x809b5924u, rec_d1},
		{0x809b592cu, rec_d2},
		{0x809b6438u, rec_s1},
		{0x809b6444u, rec_s2},
	});
	err = pure::parse_dsp_image(elf, recs);
	CHECK_STR(err.c_str(), "");
	out.clear();
	CHECK(!pure::dsp_lowlat_code(elf, recs, out, true, true).empty());
	CHECK_EQ(out.size(), 0u);
}

int main()
{
	test_pci_info();
	test_dsp_image();
	test_unit_image();
	test_dsp_lowlat();
	test_annotate();
	test_asinfo();
	test_in_ranges();
	test_iom_words();
	test_unit_iom();
	test_cap_obj();
	test_rm_recs();
	test_unit_rm();
	test_mvk();
	test_defval();
	test_frame_descs();
	test_lines();
	test_reg_diff();
	test_video_strs();
	CHECK_DONE();
}

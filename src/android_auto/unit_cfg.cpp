// unit_cfg.cpp - see unit_cfg.h.
#include "unit_cfg.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <vector>

#ifdef __QNXNTO__
#include "v800_hw.h"
#endif

namespace unit_cfg {
namespace {

constexpr const char kLeftStr[] = "CCarServicePresCtrl::processEvent LEFT steering";
constexpr const char kRightStr[] = "CCarServicePresCtrl::processEvent RIGHT steering";
constexpr usize kLeftLen = sizeof(kLeftStr) - 1;
constexpr usize kRightLen = sizeof(kRightStr) - 1;
constexpr usize kChunkSize = 64u * 1024u;
constexpr usize kOverlap = 128u;

struct Seg {
	u32 off = 0;
	u32 va = 0;
	u32 filesz = 0;
	u32 memsz = 0;
};

struct ElfLayout {
	Seg code;
	Seg data;
};

inline u16 rd16(const u8 *p)
{
	return (u16)((u16)p[0] | ((u16)p[1] << 8));
}

inline u32 rd32(const u8 *p)
{
	return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

std::string parse_ehdr_and_phdrs(const u8 *ehdr, usize ehdr_len, u64 total_len,
                                 u32 &phoff_out, u16 &phentsz_out, u16 &phnum_out)
{
	if (ehdr_len < 52)
		return "ELF header truncated";
	if (ehdr[0] != 0x7f || ehdr[1] != 'E' || ehdr[2] != 'L' || ehdr[3] != 'F')
		return "not an ELF file";
	if (ehdr[4] != 1 || ehdr[5] != 1)
		return "not ELF32 little-endian";
	u32 phoff = rd32(ehdr + 0x1c);
	u16 phentsz = rd16(ehdr + 0x2a);
	u16 phnum = rd16(ehdr + 0x2c);
	if (phentsz < 32 || phnum == 0)
		return "invalid ELF program header table";
	u64 pht_end = (u64)phoff + (u64)phentsz * (u64)phnum;
	if (pht_end > total_len)
		return "ELF program headers past end of file";
	phoff_out = phoff;
	phentsz_out = phentsz;
	phnum_out = phnum;
	return "";
}

std::string parse_pt_load(const u8 *pht, u16 phentsz, u16 phnum, u64 total_len, ElfLayout &lay)
{
	bool got_code = false, got_data = false;
	for (u16 i = 0; i < phnum; i++) {
		const u8 *ph = pht + (usize)i * (usize)phentsz;
		u32 p_type = rd32(ph + 0);
		u32 p_off = rd32(ph + 4);
		u32 p_va = rd32(ph + 8);
		u32 p_fsz = rd32(ph + 16);
		u32 p_msz = rd32(ph + 20);
		u32 p_flg = rd32(ph + 24);
		if (p_type != 1)
			continue;
		if ((u64)p_off + (u64)p_fsz > total_len)
			return "PT_LOAD segment past end of file";
		if ((p_flg & 1u) != 0 && !got_code) {
			lay.code = {p_off, p_va, p_fsz, p_msz};
			got_code = true;
		}
		if ((p_flg & 2u) != 0 && !got_data) {
			lay.data = {p_off, p_va, p_fsz, p_msz};
			got_data = true;
		}
	}
	if (!got_code || !got_data)
		return "missing code or data PT_LOAD segment";
	return "";
}

struct MovlPc {
	bool ok = false;
	u8   rn = 0;
	u32  tva = 0;
	u32  val = 0;
};

MovlPc decode_movl_pc(const u8 *win, u32 win_va, usize win_len, u32 pc, u16 insn)
{
	MovlPc r;
	if ((insn >> 12) != 0xd)
		return r;
	u32 tva = (pc & ~3u) + 4u + (u32)(insn & 0xffu) * 4u;
	if (tva < win_va || (u64)tva + 4u > (u64)win_va + (u64)win_len)
		return r;
	r.ok = true;
	r.rn = (u8)((insn >> 8) & 0xfu);
	r.tva = tva;
	r.val = rd32(win + (tva - win_va));
	return r;
}

std::string decode_window(const u8 *win, u32 win_va, usize win_len,
                          u32 pool_left_va, u32 pool_right_va,
                          const Seg &data_seg, LhdAddrs &out)
{
	u32 pool_min = std::min(pool_left_va, pool_right_va);
	u32 pc_left = 0, pc_right = 0;
	bool got_left = false, got_right = false;

	for (usize off = 0; off + 2 <= win_len; off += 2) {
		u32 pc = win_va + (u32)off;
		if (pc >= pool_min)
			break;
		u16 insn = rd16(win + off);
		MovlPc m = decode_movl_pc(win, win_va, win_len, pc, insn);
		if (!m.ok)
			continue;
		if (m.tva == pool_left_va) {
			if (got_left)
				return "multiple mov.l loads of LEFT string pool entry";
			pc_left = pc;
			got_left = true;
		}
		if (m.tva == pool_right_va) {
			if (got_right)
				return "multiple mov.l loads of RIGHT string pool entry";
			pc_right = pc;
			got_right = true;
		}
	}
	if (!got_left || !got_right)
		return "could not find mov.l loads for LEFT/RIGHT steering strings";

	// From pc_left, look ahead <= 12 bytes for mov.l rM, @rN (0x2NM2).
	u8 lhd_reg = 0xff;
	for (u32 pc = pc_left; pc < pool_min && pc <= pc_left + 12u; pc += 2) {
		usize off = pc - win_va;
		if (off + 2 > win_len)
			break;
		u16 insn = rd16(win + off);
		if ((insn & 0xf00fu) == 0x2002u) {
			lhd_reg = (u8)((insn >> 8) & 0xfu);
			break;
		}
	}
	if (lhd_reg == 0xff)
		return "could not find mov.l store after LEFT steering log";

	// From pc_right, look ahead <= 32 bytes for `or #imm, r0` (single bit),
	// then within the next 8 bytes `mov.b r0, @rM` (0x2M00).
	u8 seen_mask = 0;
	u8 seen_reg = 0xff;
	bool got_or = false;
	u32 or_pc = 0;
	for (u32 pc = pc_right; pc < pool_min && pc <= pc_right + 32u; pc += 2) {
		usize off = pc - win_va;
		if (off + 2 > win_len)
			break;
		u16 insn = rd16(win + off);
		if (!got_or) {
			if ((insn & 0xff00u) == 0xcb00u) {
				u8 imm = (u8)(insn & 0xffu);
				if (imm != 0 && (imm & (u8)(imm - 1)) == 0) {
					seen_mask = imm;
					got_or = true;
					or_pc = pc;
				}
			}
		} else {
			if (pc > or_pc + 8u)
				break;
			if ((insn & 0xf0ffu) == 0x2000u) {
				seen_reg = (u8)((insn >> 8) & 0xfu);
				break;
			}
		}
	}
	if (seen_reg == 0xff || seen_mask == 0)
		return "could not find seen-mask store after RIGHT steering log";

	// Scan backward from pc_left - 2 up to 48 bytes for mov.l loads of lhd_reg and seen_reg.
	u32 data_end = data_seg.va + data_seg.memsz;
	u32 lhd_addr = 0, seen_addr = 0;
	u32 back_limit = pc_left > win_va + 48u ? pc_left - 48u : win_va;
	for (u32 pc = pc_left; pc > back_limit; ) {
		pc -= 2;
		usize off = pc - win_va;
		if (off + 2 > win_len)
			continue;
		u16 insn = rd16(win + off);
		MovlPc m = decode_movl_pc(win, win_va, win_len, pc, insn);
		if (!m.ok)
			continue;
		if (m.val < data_seg.va || m.val >= data_end)
			continue;
		if (lhd_addr == 0 && m.rn == lhd_reg)
			lhd_addr = m.val;
		if (seen_addr == 0 && m.rn == seen_reg)
			seen_addr = m.val;
	}
	if (lhd_addr == 0 || seen_addr == 0)
		return "steering global address outside data segment";
	if ((lhd_addr & 3u) != 0)
		return "steering global address not 4-byte aligned";

	out.lhd_addr = lhd_addr;
	out.seen_addr = seen_addr;
	out.seen_mask = seen_mask;
	return "";
}

// Helper for finding a byte needle inside [base_va, base_va + len).
void scan_needle(const u8 *buf, usize len, u32 base_va, const char *needle, usize nlen,
                 std::vector<u32> &hits)
{
	if (nlen == 0 || len < nlen)
		return;
	usize pos = 0;
	while (pos + nlen <= len) {
		const void *p = std::memchr(buf + pos, (u8)needle[0], len - nlen + 1 - pos);
		if (p == nullptr)
			break;
		usize idx = (usize)((const u8 *)p - buf);
		if (std::memcmp(p, needle, nlen) == 0) {
			u32 va = base_va + (u32)idx;
			if (hits.empty() || hits.back() != va)
				hits.push_back(va);
		}
		pos = idx + 1;
	}
}

struct PoolHit {
	u32 left_va;
	u32 right_va;
};

void scan_pool_pairs(const u8 *buf, usize len, u32 base_va, u32 va_left, u32 va_right,
                     std::vector<PoolHit> &hits)
{
	// Align start to 4 bytes relative to base_va.
	usize start = (4u - (base_va & 3u)) & 3u;
	for (usize off = start; off + 4 <= len; off += 4) {
		if (rd32(buf + off) != va_left)
			continue;
		u32 lva = base_va + (u32)off;
		usize lo = off > 32 ? off - 32 : start;
		usize hi = std::min(len - 4, off + 32);
		for (usize j = lo; j <= hi; j += 4) {
			if (rd32(buf + j) == va_right) {
				u32 rva = base_va + (u32)j;
				if (hits.empty() || hits.back().left_va != lva)
					hits.push_back({lva, rva});
				break;
			}
		}
	}
}

std::string check_unique_strings(const std::vector<u32> &left_hits, const std::vector<u32> &right_hits)
{
	if (left_hits.size() != 1)
		return left_hits.empty() ? "LEFT steering string not found"
		                         : "LEFT steering string duplicated";
	if (right_hits.size() != 1)
		return right_hits.empty() ? "RIGHT steering string not found"
		                          : "RIGHT steering string duplicated";
	return "";
}

std::string check_unique_pool(const std::vector<PoolHit> &hits)
{
	if (hits.size() != 1)
		return hits.empty() ? "steering literal pool pair not found"
		                    : "steering literal pool pair duplicated";
	return "";
}

} // namespace

std::string find_lhd_addrs(const u8 *elf, usize len, LhdAddrs &out)
{
	out = LhdAddrs();
	if (elf == nullptr)
		return "null ELF buffer";
	u32 phoff = 0;
	u16 phentsz = 0, phnum = 0;
	std::string err = parse_ehdr_and_phdrs(elf, len, (u64)len, phoff, phentsz, phnum);
	if (!err.empty())
		return err;
	ElfLayout lay;
	err = parse_pt_load(elf + phoff, phentsz, phnum, (u64)len, lay);
	if (!err.empty())
		return err;

	const u8 *code = elf + lay.code.off;
	usize code_len = lay.code.filesz;

	std::vector<u32> left_hits, right_hits;
	scan_needle(code, code_len, lay.code.va, kLeftStr, kLeftLen, left_hits);
	scan_needle(code, code_len, lay.code.va, kRightStr, kRightLen, right_hits);
	err = check_unique_strings(left_hits, right_hits);
	if (!err.empty())
		return err;

	std::vector<PoolHit> pool_hits;
	scan_pool_pairs(code, code_len, lay.code.va, left_hits[0], right_hits[0], pool_hits);
	err = check_unique_pool(pool_hits);
	if (!err.empty())
		return err;

	u32 pmin = std::min(pool_hits[0].left_va, pool_hits[0].right_va);
	u32 pmax = std::max(pool_hits[0].left_va, pool_hits[0].right_va);
	u32 code_end = lay.code.va + lay.code.filesz;
	u32 win_va = pmin > lay.code.va + 256u ? pmin - 256u : lay.code.va;
	u32 win_end = (u64)pmax + 16u < (u64)code_end ? pmax + 16u : code_end;
	usize win_off = win_va - lay.code.va;
	usize win_len = win_end - win_va;
	return decode_window(code + win_off, win_va, win_len,
	                     pool_hits[0].left_va, pool_hits[0].right_va, lay.data, out);
}

std::string find_lhd_addrs_file(const char *path, LhdAddrs &out)
{
	out = LhdAddrs();
	if (path == nullptr || path[0] == '\0')
		return "empty path";
	FILE *f = std::fopen(path, "rb");
	if (f == nullptr)
		return std::string(path) + ": " + std::strerror(errno);

	auto close_ret = [&](const std::string &e) {
		std::fclose(f);
		return e;
	};

	if (std::fseek(f, 0, SEEK_END) != 0)
		return close_ret("fseek end failed");
	long fsz_l = std::ftell(f);
	if (fsz_l < 52)
		return close_ret("ELF file too small");
	u64 total_len = (u64)fsz_l;
	if (std::fseek(f, 0, SEEK_SET) != 0)
		return close_ret("fseek start failed");

	u8 ehdr[52];
	if (std::fread(ehdr, 1, sizeof(ehdr), f) != sizeof(ehdr))
		return close_ret("failed to read ELF header");
	u32 phoff = 0;
	u16 phentsz = 0, phnum = 0;
	std::string err = parse_ehdr_and_phdrs(ehdr, sizeof(ehdr), total_len, phoff, phentsz, phnum);
	if (!err.empty())
		return close_ret(err);

	usize pht_size = (usize)phentsz * (usize)phnum;
	if (pht_size > 65536u)
		return close_ret("program header table too large");
	std::vector<u8> pht(pht_size);
	if (std::fseek(f, (long)phoff, SEEK_SET) != 0 || std::fread(pht.data(), 1, pht_size, f) != pht_size)
		return close_ret("failed to read ELF program headers");

	ElfLayout lay;
	err = parse_pt_load(pht.data(), phentsz, phnum, total_len, lay);
	if (!err.empty())
		return close_ret(err);

	std::vector<u8> buf(kChunkSize + kOverlap);

	// Pass 1: find LEFT and RIGHT steering strings in code_seg.
	std::vector<u32> left_hits, right_hits;
	{
		usize carry = 0;
		u32 pos = 0;
		if (std::fseek(f, (long)lay.code.off, SEEK_SET) != 0)
			return close_ret("fseek code failed");
		while (pos < lay.code.filesz) {
			usize want = std::min((usize)(lay.code.filesz - pos), kChunkSize);
			usize got = std::fread(buf.data() + carry, 1, want, f);
			if (got == 0)
				return close_ret("short read in code segment");
			u32 base_va = lay.code.va + pos - (u32)carry;
			usize valid = carry + got;
			scan_needle(buf.data(), valid, base_va, kLeftStr, kLeftLen, left_hits);
			scan_needle(buf.data(), valid, base_va, kRightStr, kRightLen, right_hits);
			carry = std::min(valid, kOverlap);
			std::memmove(buf.data(), buf.data() + valid - carry, carry);
			pos += (u32)got;
		}
	}
	err = check_unique_strings(left_hits, right_hits);
	if (!err.empty())
		return close_ret(err);

	// Pass 2: find aligned literal pool pair pointing to both strings.
	std::vector<PoolHit> pool_hits;
	{
		usize carry = 0;
		u32 pos = 0;
		if (std::fseek(f, (long)lay.code.off, SEEK_SET) != 0)
			return close_ret("fseek code (pass 2) failed");
		while (pos < lay.code.filesz) {
			usize want = std::min((usize)(lay.code.filesz - pos), kChunkSize);
			usize got = std::fread(buf.data() + carry, 1, want, f);
			if (got == 0)
				return close_ret("short read in code segment (pass 2)");
			u32 base_va = lay.code.va + pos - (u32)carry;
			usize valid = carry + got;
			scan_pool_pairs(buf.data(), valid, base_va, left_hits[0], right_hits[0], pool_hits);
			carry = std::min(valid, kOverlap);
			std::memmove(buf.data(), buf.data() + valid - carry, carry);
			pos += (u32)got;
		}
	}
	err = check_unique_pool(pool_hits);
	if (!err.empty())
		return close_ret(err);

	// Pass 3: read the small code+pool window and decode SH-4 instructions.
	u32 pmin = std::min(pool_hits[0].left_va, pool_hits[0].right_va);
	u32 pmax = std::max(pool_hits[0].left_va, pool_hits[0].right_va);
	u32 code_end = lay.code.va + lay.code.filesz;
	u32 win_va = pmin > lay.code.va + 256u ? pmin - 256u : lay.code.va;
	u32 win_end = (u64)pmax + 16u < (u64)code_end ? pmax + 16u : code_end;
	usize win_len = win_end - win_va;
	std::vector<u8> win(win_len);
	u32 win_foff = lay.code.off + (win_va - lay.code.va);
	if (std::fseek(f, (long)win_foff, SEEK_SET) != 0 ||
	    std::fread(win.data(), 1, win_len, f) != win_len)
		return close_ret("failed to read steering instruction window");

	std::fclose(f);
	return decode_window(win.data(), win_va, win_len,
	                     pool_hits[0].left_va, pool_hits[0].right_va, lay.data, out);
}

std::string read_lhd(bool &lhd_out)
{
#ifdef __QNXNTO__
	LhdAddrs addrs;
	std::string err = find_lhd_addrs_file("/usr/apps/MMI3GApplication", addrs);
	if (!err.empty()) {
		std::string err2 = find_lhd_addrs_file("/mnt/ifs-root/usr/apps/MMI3GApplication", addrs);
		if (!err2.empty())
			return err + "; " + err2;
	}
	int pid = hw::find_pid("MMI3GApplication", "/tmp/aa_mmi_pidin.txt");
	if (pid < 0)
		return "MMI3GApplication not running";
	u8 seen = 0;
	err = hw::as_read(pid, addrs.seen_addr, &seen, 1);
	if (!err.empty())
		return err;
	if ((seen & addrs.seen_mask) == 0)
		return "MMI3GApplication has not read steering coding (0x100002) yet";
	u32 val = 0;
	err = hw::as_read32(pid, addrs.lhd_addr, &val);
	if (!err.empty())
		return err;
	if (val > 1) {
		char msg[80];
		std::snprintf(msg, sizeof(msg), "unexpected steering value 0x%x at 0x%08x",
		              (unsigned)val, (unsigned)addrs.lhd_addr);
		return msg;
	}
	lhd_out = (val != 0);
	return "";
#else
	(void)lhd_out;
	return "host build";
#endif
}

} // namespace unit_cfg

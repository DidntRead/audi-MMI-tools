// encstream.h - the in-RAM fix for EncodeStream's busy loop once the stock
// j9 is gone. Pure: no QNX calls, host-tested (tests/test_encstream.cpp).
//
// /bin/EncodeStream (the speech encoder) keeps one TCP connection to the
// HMI's port 4444 and waits there for its 'Start' byte (0x01):
//
//   do { b = 'x'; read_byte_from_socket(&b); } while (b != 1);
//
// read_byte_from_socket() calls read(sock, &b, 1) and sleeps 5 s only when
// read() returns -1. When aa_hmi stops the stock j9 the peer is gone, every
// read() returns 0 at once and the loop spins: io-pkt-v4-hc ~30-57 % and
// EncodeStream ~10 % in the firmware's hbhogs lines, the unit at 100 %.
// EncodeStream never connects again (it has no reconnect path), and
// restarting it leaves the radio with only the AMI and CD sources.
//
// The fix turns the result check
//   cmp/eq #-1,r0 ; bt  sleep_path      (ff 88 10 89)
// into
//   cmp/pl r0     ; bf  sleep_path      (15 40 10 8b)
// so a read() of 0 also takes the 5 s sleep. A read() that returns the
// byte (> 0) runs exactly as before. The branch target is unchanged.
// Code read from the US K0942 EncodeStream (read_byte_from_socket at
// 0x08042380, the check at 0x0804239a) [confirmed by disassembly];
// the car's P1001 binary is matched by the pattern, not by address.
#ifndef AA_HMI_LAUNCH_ENCSTREAM_H
#define AA_HMI_LAUNCH_ENCSTREAM_H

#include "types.h"

namespace encstream {

// read_byte_from_socket from its second instruction to the store of the
// byte; -1 = any byte (the displacement byte of a PC-relative literal load,
// which moves with the literal pool between builds).
constexpr i32 kPattern[] = {
	0x01, 0xe6,   // mov #1,r6            (read length)
	0xe6, 0x2f,   // mov.l r14,@-r15
	0x43, 0x68,   // mov r4,r8
	0x22, 0x4f,   // sts.l pr,@-r15
	-1,   0xd0,   // mov.l @(disp,pc),r0  (&sock)
	0xf4, 0x7f,   // add #-12,r15
	0xf3, 0x6e,   // mov r15,r14
	0xe3, 0x65,   // mov r14,r5
	0x02, 0x64,   // mov.l @r0,r4
	-1,   0xd0,   // mov.l @(disp,pc),r0  (read@plt)
	0x0b, 0x40,   // jsr @r0
	0x09, 0x00,   // nop
	0xff, 0x88,   // cmp/eq #-1,r0        <- patched
	0x10, 0x89,   // bt sleep_path        <- patched
	0xe0, 0x63,   // mov.b @r14,r3
	0x0c, 0x7e,   // add #12,r14
	0x30, 0x28,   // mov.b r3,@r8
};
constexpr usize kPatternLen = sizeof(kPattern) / sizeof(kPattern[0]);
constexpr usize kCheckOff = 24;   // offset of cmp/eq in the pattern
constexpr u8 kOrig[4] = {0xff, 0x88, 0x10, 0x89};
constexpr u8 kPatched[4] = {0x15, 0x40, 0x10, 0x8b};

enum class State { NotFound, Ambiguous, Stock, Patched };

struct Match {
	State state = State::NotFound;
	usize off = 0;   // offset of the 4 patched bytes in the searched text
};

inline bool match_at(const u8 *t, const u8 check[4])
{
	for (usize i = 0; i < kPatternLen; i++) {
		i32 want = kPattern[i];
		if (i >= kCheckOff && i < kCheckOff + 4)
			want = check[i - kCheckOff];
		if (want >= 0 && t[i] != (u8)want)
			return false;
	}
	return true;
}

// Searches EncodeStream's text (2-byte aligned instructions) for the
// check, stock or already patched (aa_hmi run twice in one boot).
inline Match find(const u8 *text, usize n)
{
	Match m;
	usize hits = 0;
	if (text == nullptr || n < kPatternLen)
		return m;
	for (usize i = 0; i + kPatternLen <= n; i += 2) {
		State s;
		if (match_at(text + i, kOrig))
			s = State::Stock;
		else if (match_at(text + i, kPatched))
			s = State::Patched;
		else
			continue;
		if (++hits == 1) {
			m.state = s;
			m.off = i + kCheckOff;
		}
	}
	if (hits > 1)
		m.state = State::Ambiguous;
	return m;
}

inline u32 rd32(const u8 *p) { return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24); }
inline u32 rd16(const u8 *p) { return (u32)p[0] | ((u32)p[1] << 8); }

// The executable PT_LOAD segment of a little-endian ELF32 whose header and
// program headers are in hdr[0..n) (the first page of the image). Returns
// false for anything else, or a segment over max_size bytes.
inline bool exec_segment(const u8 *hdr, usize n, u32 max_size, u32 &vaddr, u32 &size)
{
	if (hdr == nullptr || n < 52 || hdr[0] != 0x7f || hdr[1] != 'E' || hdr[2] != 'L' || hdr[3] != 'F' ||
	    hdr[4] != 1 /* ELFCLASS32 */ || hdr[5] != 1 /* ELFDATA2LSB */)
		return false;
	u32 phoff = rd32(hdr + 28), phentsize = rd16(hdr + 42), phnum = rd16(hdr + 44);
	if (phentsize < 32 || phnum == 0 || phnum > 32)
		return false;
	for (u32 i = 0; i < phnum; i++) {
		u32 o = phoff + i * phentsize;
		if (o < phoff || o > n || n - o < 32)
			return false;
		const u8 *ph = hdr + o;
		u32 type = rd32(ph), va = rd32(ph + 8), filesz = rd32(ph + 16), flags = rd32(ph + 24);
		if (type != 1 /* PT_LOAD */ || (flags & 1 /* PF_X */) == 0)
			continue;
		if (filesz == 0 || filesz > max_size)
			return false;
		vaddr = va;
		size = filesz;
		return true;
	}
	return false;
}

inline const char *state_name(State s)
{
	switch (s) {
	case State::NotFound:  return "not found";
	case State::Ambiguous: return "more than one match";
	case State::Stock:     return "stock";
	case State::Patched:   return "already patched";
	}
	return "?";
}

} // namespace encstream

#endif

#!/usr/bin/env python3
"""Disassemble methods from a J9 ROM image (the HMI's lsd.jxe -> rom.classes).

Usage: j9rom.py <rom.classes|lsd.jxe> <class> [method]
       j9rom.py <rom.classes|lsd.jxe> --find <substring>

<class> is the internal name (de/audi/tghu/navi/app/map/Context); without
[method] every method of the class is printed. --find lists classes whose
name contains the substring.

lsd.jxe is a stored zip; its rom.classes is a J9 ROM image (magic J99J).
Layout, as found in P1001's image:
    header: u32 magic, u32 version, u32 size, u32 classCount,
            srp jxe, srp toc (classCount x {srp name, srp romClass}), ...
    srp = s32 offset relative to the field itself, utf8 = u16 len + bytes
    ROM class: +0x08 srp name, +0x0c srp super, +0x1c u32 methodCount,
               constant pool at +0x68, 8 bytes per entry
    method:    srp name, srp signature, u32 modifiers, u16 maxStack,
               u16 code length in 4-byte words, u8, u8 argCount,
               u16 tempCount, code
    code:      JVM opcodes with little-endian operands; J9 additions
               0xd7 aload0getfield (prefix of getfield), 0xe7 a one-byte
               pad before invokeinterface (which has no count bytes),
               returns rewritten to 0xac-0xb0/0xe4-0xe6
Constant-pool entries are decoded by guessing (ref, string or int); good
enough to name calls, fields and strings.
"""

import array
import struct
import sys
import zipfile


def load(path):
    with open(path, 'rb') as f:
        data = f.read()
    if data[:2] == b'PK':
        with zipfile.ZipFile(path) as z:
            data = z.read('rom.classes')
    if data[:4] != b'J99J':
        sys.exit('not a J9 ROM image')
    return data


class Rom:
    def __init__(self, data):
        self.d = data
        self.classes = {}
        toc = self.srp(0x14)
        for i in range(self.u32(12)):
            e = toc + 8 * i
            self.classes[self.utf(self.srp(e))] = self.srp(e + 4)

    def u32(self, o):
        return struct.unpack_from('<I', self.d, o)[0]

    def s32(self, o):
        return struct.unpack_from('<i', self.d, o)[0]

    def u16(self, o):
        return struct.unpack_from('<H', self.d, o)[0]

    def srp(self, o):
        v = self.s32(o)
        return o + v if v else 0

    def utf(self, o):
        n = self.u16(o)
        return self.d[o + 2:o + 2 + n].decode('latin1')

    def isutf(self, p):
        if not 0 < p < len(self.d) - 2:
            return False
        n = self.u16(p)
        s = self.d[p + 2:p + 2 + n]
        return 0 < n < 400 and all(32 <= x < 127 for x in s)

    def cp(self, c, i):
        e = c + 0x68 + 8 * i
        a = self.s32(e)
        nas = self.srp(e + 4)
        if 0 <= a < 0x1000 and nas and self.isutf(self.srp(nas)) \
                and self.isutf(self.srp(nas + 4)):
            ce = c + 0x68 + 8 * a
            cn = self.utf(self.srp(ce)) if self.isutf(self.srp(ce)) else '?'
            return '%s.%s%s' % (cn.split('/')[-1], self.utf(self.srp(nas)),
                                self.utf(self.srp(nas + 4)))
        p = self.srp(e)
        if self.isutf(p):
            return repr(self.utf(p))
        return 'int %d' % a

    def methods(self, c):
        res = {}
        for o in range(c, c + self.u32(c), 4):
            a, b = self.srp(o), self.srp(o + 4)
            if self.isutf(a) and self.isutf(b) and self.utf(b).startswith('(') \
                    and 0 < self.u16(o + 14) < 5000 \
                    and self.u32(o + 8) >> 16 in range(6):
                res.setdefault(self.utf(a) + self.utf(b), o)
        return res


LEN = [1] * 256
for _op in (0x10, 0x12, 0x15, 0x16, 0x17, 0x18, 0x19, 0x36, 0x37, 0x38, 0x39,
            0x3a, 0xa9, 0xbc, 0xe7):
    LEN[_op] = 2
for _op in [0x11, 0x13, 0x14, 0x84, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8,
            0xb9, 0xbb, 0xbd, 0xc0, 0xc1, 0xc6, 0xc7] + list(range(0x99, 0xa9)):
    LEN[_op] = 3
LEN[0xc5] = 4
LEN[0xc8] = LEN[0xc9] = 5

NAMES = {
    0x01: 'aconst_null', 0x02: 'iconst_m1', 0x03: 'iconst_0', 0x04: 'iconst_1',
    0x05: 'iconst_2', 0x06: 'iconst_3', 0x07: 'iconst_4', 0x08: 'iconst_5',
    0x10: 'bipush', 0x11: 'sipush', 0x12: 'ldc', 0x13: 'ldc_w', 0x15: 'iload',
    0x19: 'aload', 0x1a: 'iload_0', 0x1b: 'iload_1', 0x1c: 'iload_2',
    0x1d: 'iload_3', 0x2a: 'aload_0', 0x2b: 'aload_1', 0x2c: 'aload_2',
    0x2d: 'aload_3', 0x32: 'aaload', 0x36: 'istore', 0x3a: 'astore',
    0x3b: 'istore_0', 0x3c: 'istore_1', 0x3d: 'istore_2', 0x3e: 'istore_3',
    0x4b: 'astore_0', 0x4c: 'astore_1', 0x4d: 'astore_2', 0x4e: 'astore_3',
    0x57: 'pop', 0x59: 'dup', 0x60: 'iadd', 0x64: 'isub', 0x7e: 'iand',
    0x80: 'ior', 0x84: 'iinc', 0x85: 'i2l', 0x99: 'ifeq', 0x9a: 'ifne',
    0x9b: 'iflt', 0x9c: 'ifge', 0x9d: 'ifgt', 0x9e: 'ifle', 0x9f: 'if_icmpeq',
    0xa0: 'if_icmpne', 0xa1: 'if_icmplt', 0xa2: 'if_icmpge',
    0xa3: 'if_icmpgt', 0xa4: 'if_icmple', 0xa5: 'if_acmpeq',
    0xa6: 'if_acmpne', 0xa7: 'goto', 0xac: 'return', 0xad: 'return1',
    0xb1: 'return', 0xb2: 'getstatic', 0xb3: 'putstatic', 0xb4: 'getfield',
    0xb5: 'putfield', 0xb6: 'invokevirtual', 0xb7: 'invokespecial',
    0xb8: 'invokestatic', 0xb9: 'invokeinterface', 0xbb: 'new',
    0xbf: 'athrow', 0xc0: 'checkcast', 0xc1: 'instanceof', 0xc6: 'ifnull',
    0xc7: 'ifnonnull', 0xd7: 'aload0getfield', 0xe7: 'invokeinterface2',
}
CPOPS = (0x13, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xbb, 0xc0,
         0xc1)


def dis(rom, c, m):
    d = rom.d
    n = rom.u16(m + 14) * 4
    code = m + 20
    pc = 0
    out = []
    while pc < n:
        op = d[code + pc]
        name = NAMES.get(op, 'op_%02x' % op)
        if op in (0xaa, 0xab):
            p = (pc + 4) & ~3
            dflt = pc + rom.s32(code + p)
            if op == 0xab:
                k = rom.u32(code + p + 4)
                pairs = ['%d->%x' % (rom.s32(code + p + 8 + 8 * j),
                                     pc + rom.s32(code + p + 12 + 8 * j))
                         for j in range(k)]
                out.append('%4x lookupswitch %s default->%x'
                           % (pc, ' '.join(pairs), dflt))
                pc = p + 8 + 8 * k
            else:
                lo, hi = rom.s32(code + p + 4), rom.s32(code + p + 8)
                t = ['%d->%x' % (lo + j, pc + rom.s32(code + p + 12 + 4 * j))
                     for j in range(hi - lo + 1)]
                out.append('%4x tableswitch %s default->%x'
                           % (pc, ' '.join(t), dflt))
                pc = p + 12 + 4 * (hi - lo + 1)
            continue
        arg = ''
        if op == 0x12:
            arg = rom.cp(c, d[code + pc + 1])
        elif op in CPOPS:
            arg = rom.cp(c, rom.u16(code + pc + 1))
        elif 0x99 <= op <= 0xa7 or op in (0xc6, 0xc7):
            arg = '->%x' % (pc + struct.unpack_from('<h', d, code + pc + 1)[0])
        elif op == 0x10:
            arg = str(struct.unpack_from('b', d, code + pc + 1)[0])
        elif op == 0x11:
            arg = str(struct.unpack_from('<h', d, code + pc + 1)[0])
        elif op == 0x84:
            arg = '%d %d' % (d[code + pc + 1],
                             struct.unpack_from('b', d, code + pc + 2)[0])
        elif LEN[op] == 2 and op != 0xe7:
            arg = str(d[code + pc + 1])
        out.append(('%4x %s %s' % (pc, name, arg)).rstrip())
        pc += LEN[op]
    while out and out[-1].endswith('op_00'):
        out.pop()
    return out


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    rom = Rom(load(sys.argv[1]))
    if sys.argv[2] == '--find':
        for k in sorted(rom.classes):
            if sys.argv[3] in k:
                print(k)
        return
    cls = sys.argv[2]
    if cls not in rom.classes:
        sys.exit('no class %s' % cls)
    c = rom.classes[cls]
    print('%s extends %s' % (cls, rom.utf(rom.srp(c + 0xc))))
    want = sys.argv[3] if len(sys.argv) > 3 else None
    for sig, m in rom.methods(c).items():
        if want and not sig.startswith(want + '('):
            continue
        print('\n== %s  (modifiers %#x)' % (sig, rom.u32(m + 8)))
        print('\n'.join(dis(rom, c, m)))


if __name__ == '__main__':
    main()

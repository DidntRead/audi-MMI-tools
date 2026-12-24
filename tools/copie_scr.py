#!/usr/bin/env python3
"""Encode or decode copie_scr.sh, the card's autorun script.

The unit's proc_scriptlauncher finds /copie_scr.sh on an inserted card,
XORs every byte with the low byte of a 32-bit keystream (seed 0x1be3ac, the
first value dropped), writes /HBpersistence/copie_scr.sh and runs it as
`ksh <decoded> <card mount path>`. XOR is symmetric: encode == decode.

    copie_scr.py <in> <out>
"""
import sys

MASK = 0xFFFFFFFF


def _step(s):
    s = ((s >> 1) | (s << 31)) & MASK
    s = (s + ((s & 0xFF0000) >> 16)) & MASK
    return (s - ((s & 0xFF00) << 8)) & MASK


def transcode(data):
    s = _step(0x1BE3AC)
    out = bytearray()
    for b in data:
        out.append(b ^ (s & 0xFF))
        s = _step(s)
    return bytes(out)


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    with open(sys.argv[1], "rb") as f:
        data = f.read()
    with open(sys.argv[2], "wb") as f:
        f.write(transcode(data))


if __name__ == "__main__":
    main()

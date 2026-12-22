#!/usr/bin/env python3
"""Extract IBM J9 2.3 runtime files (mnt/ifs-root/j9/bin/*) from an MU9411
QNX 6.3.2 ifs-root image (raw decompressed, .ifs, or firmware .zip).

MU9411 marks /mnt/ifs-root/j9/bin/j9 (and the J9 shared libraries) with the
QNX IFS auto-unlink flag (ino & 0x40000000), so /mnt/ifs-root/j9/bin/j9 is
removed immediately upon first exec at boot. Staging these files from the SD
card into /tmp/ allows restarting J9 with aa_hmi.jar without flashing.

Do NOT commit the extracted proprietary IBM binaries to git.
"""
import argparse
import os
import re
import struct
import sys
import zipfile


def ucl_nrv2b_decompress(src):
    bb = 0
    bc = 0
    ilen = 0
    out = bytearray()
    last_m_off = 1
    src_len = len(src)

    def getbit():
        nonlocal bb, bc, ilen
        if bc:
            bc -= 1
            return (bb >> bc) & 1
        if ilen >= src_len:
            raise ValueError("unexpected EOF in UCL stream")
        bb = src[ilen]
        ilen += 1
        bc = 7
        return (bb >> 7) & 1

    while True:
        while getbit():
            if ilen >= src_len:
                raise ValueError("unexpected EOF in UCL literal")
            out.append(src[ilen])
            ilen += 1
        m_off = 1
        while True:
            m_off = m_off * 2 + getbit()
            if getbit():
                break
        if m_off == 2:
            m_off = last_m_off
        else:
            if ilen >= src_len:
                raise ValueError("unexpected EOF in UCL offset")
            m_off = (m_off - 3) * 256 + src[ilen]
            ilen += 1
            if m_off == 0xFFFFFFFF:
                break
            m_off += 1
            last_m_off = m_off
        m_len = getbit()
        m_len = m_len * 2 + getbit()
        if m_len == 0:
            m_len = 1
            while True:
                m_len = m_len * 2 + getbit()
                if getbit():
                    break
            m_len += 2
        if m_off > 0xD00:
            m_len += 1
        if m_off > len(out):
            raise ValueError(f"invalid UCL back-reference {m_off} > {len(out)}")
        start = len(out) - m_off
        for i in range(m_len + 1):
            out.append(out[start + i])
    return bytes(out)


def decompress_ifs(data):
    # Already uncompressed QNX imagefs?
    if b"mnt/ifs-root/j9/bin/j9\x00" in data:
        return data
    if len(data) < 0x40:
        raise ValueError("input too small to be a QNX IFS")
    startup_sz = struct.unpack_from("<I", data, 0x20)[0]
    if startup_sz == 0 or startup_sz >= len(data):
        raise ValueError(f"invalid IFS startup_size {startup_sz:#x}")
    pos = startup_sz
    chunks = []
    while pos + 2 <= len(data):
        clen = (data[pos] << 8) | data[pos + 1]
        pos += 2
        if clen == 0:
            break
        if pos + clen > len(data):
            raise ValueError(f"truncated UCL block at {pos:#x}")
        chunks.append(ucl_nrv2b_decompress(data[pos:pos + clen]))
        pos += clen
    raw = b"".join(chunks)
    if b"mnt/ifs-root/j9/bin/j9\x00" not in raw:
        raise ValueError("decompressed image does not contain mnt/ifs-root/j9/bin/j9")
    return raw


def load_raw_ifs(path, member):
    if path.lower().endswith(".zip"):
        with zipfile.ZipFile(path, "r") as zf:
            if member is None:
                candidates = [
                    "MU9411/ifs-root/51/default/ifs-root.ifs",
                    "MU9411/ifs-root/41/default/ifs-root.ifs",
                ]
                for c in candidates:
                    if c in zf.namelist():
                        member = c
                        break
                if member is None:
                    raise ValueError("could not find MU9411 ifs-root.ifs in zip; pass --member")
            print(f"Reading {member} from {path}...")
            data = zf.read(member)
    else:
        with open(path, "rb") as f:
            data = f.read()
    return decompress_ifs(data)


def extract_j9(raw, out_dir):
    os.makedirs(out_dir, exist_ok=True)
    count = 0
    total = 0
    for m in re.finditer(rb"mnt/ifs-root/j9/bin/[^\x00]+\x00", raw):
        idx = m.start()
        if idx < 32:
            continue
        name = m.group(0)[:-1].decode("latin-1").split("/")[-1]
        _, _, ino, mode, _, _, _, off, sz = struct.unpack_from("<HHIIIIIII", raw, idx - 32)
        if (mode & 0o170000) != 0o100000:
            continue
        if off == 0 or off + sz > len(raw) or sz > 16 * 1024 * 1024:
            continue
        body = raw[off:off + sz]
        dst = os.path.join(out_dir, name)
        with open(dst, "wb") as f:
            f.write(body)
        if name == "j9" or ".so" in name:
            os.chmod(dst, 0o755)
        else:
            os.chmod(dst, 0o644)
        flag = "auto-unlink" if (ino & 0x40000000) else "keep"
        print(f"  {sz:9d}  {flag:11s}  {name}")
        count += 1
        total += sz
    if count == 0:
        raise RuntimeError("no files found under mnt/ifs-root/j9/bin/")
    if not os.path.isfile(os.path.join(out_dir, "j9")):
        raise RuntimeError("missing j9 executable after extraction")
    print(f"Extracted {count} file(s), {total} bytes ({total / (1024 * 1024):.2f} MiB) -> {out_dir}")


def main():
    ap = argparse.ArgumentParser(description="Extract IBM J9 2.3 runtime from MU9411 ifs-root")
    ap.add_argument("input", help="Path to raw decompressed ifs-root, ifs-root.ifs, or firmware .zip")
    ap.add_argument("outdir", help="Destination directory (e.g. /Volumes/APPS/aa/j9)")
    ap.add_argument("--member", default=None, help="Zip member path if input is a .zip")
    args = ap.parse_args()
    raw = load_raw_ifs(args.input, args.member)
    extract_j9(raw, args.outdir)


if __name__ == "__main__":
    main()

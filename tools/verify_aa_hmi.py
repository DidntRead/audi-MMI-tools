#!/usr/bin/env python3
"""Verify build/aa_hmi.jar bytecode compatibility for P1001 IBM J9 2.3 (CDC 1.0)."""
import struct
import sys
import zipfile

EXPECTED_CLASSES = [
    "de/audi/tghu/fwhmi/AndroidAutoLink.class",
    "de/audi/tghu/fwhmi/AndroidAutoScreen.class",
    "de/audi/tghu/system/sm/AndroidAutoSystemSMM.class",
    "de/audi/tghu/system/sm/Activator.class",
    "de/audi/tghu/fwhmi/KeyEventDistributor.class",
    "de/audi/tghu/fwhmi/FwHMI.class",
    "de/audi/tghu/navi/app/cluster/ClusterService.class",
    "de/audi/tghu/navi/app/cluster/ClusterViewMode.class",
]

# Basic CDC/Foundation 1.0 / Java 1.1 primitive/array/JDK classes that may not
# be inside lsd.jxe itself (they come from J9's jclFoun10 runtime).
JCL_PREFIXES = (
    "java/",
    "javax/",
)
FORBIDDEN_JCL = (
    "java/lang/StringBuilder",
    "java/lang/Enum",
    "java/lang/Iterable",
    "java/lang/annotation/",
    "java/util/concurrent/",
    "java/util/function/",
    "java/util/stream/",
)


def parse_class(data):
    """Return ((major, minor), set_of_referenced_class_internal_names)."""
    magic, minor, major, cp_count = struct.unpack_from(">IHHH", data, 0)
    if magic != 0xCAFEBABE:
        raise ValueError("bad class magic: 0x%x" % magic)
    off = 10
    cp = [None] * cp_count
    i = 1
    while i < cp_count:
        tag = data[off]
        off += 1
        if tag == 1:  # Utf8
            ln = struct.unpack_from(">H", data, off)[0]
            off += 2
            cp[i] = ("Utf8", data[off:off + ln].decode("utf-8", "replace"))
            off += ln
        elif tag in (3, 4):  # Integer, Float
            off += 4
        elif tag in (5, 6):  # Long, Double (takes 2 slots)
            off += 8
            i += 1
        elif tag in (7, 8, 16):  # Class, String, MethodType
            idx = struct.unpack_from(">H", data, off)[0]
            off += 2
            if tag == 7:
                cp[i] = ("Class", idx)
        elif tag in (9, 10, 11, 12, 17, 18):  # Field/Method/InterfaceMethod/NameAndType/InvokeDynamic
            off += 4
        elif tag == 15:  # MethodHandle
            off += 3
        else:
            raise ValueError("unknown constant pool tag %d at %d" % (tag, off - 1))
        i += 1

    refs = set()
    for entry in cp:
        if entry and entry[0] == "Class":
            name_entry = cp[entry[1]]
            if name_entry and name_entry[0] == "Utf8":
                name = name_entry[1]
                # Skip array descriptors like [I or [Ljava/lang/String;
                if name.startswith("["):
                    while name.startswith("["):
                        name = name[1:]
                    if name.startswith("L") and name.endswith(";"):
                        name = name[1:-1]
                    else:
                        continue
                refs.add(name)
    return (major, minor), refs


def main():
    if len(sys.argv) != 3:
        print("usage: %s <aa_hmi.jar> <p1001-unlinked.jar>" % sys.argv[0], file=sys.stderr)
        return 2
    overlay_path, base_path = sys.argv[1], sys.argv[2]

    with zipfile.ZipFile(base_path, "r") as bf:
        base_classes = {n[:-6] for n in bf.namelist() if n.endswith(".class")}

    with zipfile.ZipFile(overlay_path, "r") as of:
        overlay_names = [n for n in of.namelist() if n.endswith(".class")]
        overlay_classes = {n[:-6] for n in overlay_names}

        missing_expected = [c for c in EXPECTED_CLASSES if c not in overlay_names]
        if missing_expected:
            print("FAIL: missing expected classes:", missing_expected, file=sys.stderr)
            return 1

        known = base_classes | overlay_classes
        bad = 0
        for name in sorted(overlay_names):
            ver, refs = parse_class(of.read(name))
            if ver != (45, 3):
                print("FAIL: %s has classfile version %d.%d (expected 45.3)" % (name, ver[0], ver[1]), file=sys.stderr)
                bad += 1
            for r in sorted(refs):
                if any(r.startswith(p) for p in FORBIDDEN_JCL):
                    print("FAIL: %s references Java 5+ class %s" % (name, r), file=sys.stderr)
                    bad += 1
                elif r not in known and not any(r.startswith(p) for p in JCL_PREFIXES):
                    print("FAIL: %s references missing class %s" % (name, r), file=sys.stderr)
                    bad += 1

        if bad:
            print("FAIL: %d verification error(s)" % bad, file=sys.stderr)
            return 1
        print("OK: %d classes verified (all version 45.3, 0 missing refs)" % len(overlay_names))
    return 0


if __name__ == "__main__":
    sys.exit(main())

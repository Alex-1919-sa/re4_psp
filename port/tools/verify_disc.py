#!/usr/bin/env python3
"""Check a GameCube disc image against the decomp's config/G4BE08/build.sha1: prints the disc ID and, for main.dol and
every .rel the list names, whether the disc's copy has the expected SHA-1.

usage: verify_disc.py IMAGE.gcm [IMAGE2.gcm ...]"""
import hashlib
import os
import struct
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SHA = os.path.join(ROOT, "decomp", "config", "G4BE08", "build.sha1")


def files(f):
    f.seek(0)
    hdr = f.read(0x440)
    dol_off, fst_off, fst_size = struct.unpack(">III", hdr[0x420:0x42C])
    f.seek(dol_off)
    dh = f.read(0x100)
    offs = struct.unpack(">18I", dh[0:72])
    sizes = struct.unpack(">18I", dh[0x90:0x90 + 72])
    yield "main.dol", dol_off, max(o + s for o, s in zip(offs, sizes))
    f.seek(fst_off)
    fst = f.read(fst_size)
    n = struct.unpack(">I", fst[8:12])[0]
    strtab = n * 12

    def walk(i, end, prefix):
        while i < end:
            w0, a, b = struct.unpack(">III", fst[i * 12:i * 12 + 12])
            nm = fst[strtab + (w0 & 0xFFFFFF):].split(b"\0", 1)[0].decode("latin-1")
            if w0 >> 24:
                yield from walk(i + 1, b, prefix + nm + "/")
                i = b
            else:
                yield prefix + nm, a, b
                i += 1
    yield from walk(1, n, "")


def main():
    want = {}
    for ln in open(SHA):
        h, p = ln.split()
        want[os.path.basename(p).lower()] = h
    seen = {}
    for img in sys.argv[1:]:
        with open(img, "rb") as f:
            hdr = f.read(8)
            print("%s: %s disc %d version %d" % (os.path.basename(img), hdr[:6].decode("latin-1"), hdr[6] + 1, hdr[7]))
            for name, off, size in files(f):
                base = os.path.basename(name).lower()
                if base in want:
                    f.seek(off)
                    seen[base] = hashlib.sha1(f.read(size)).hexdigest() == want[base]
    ok = sum(seen.values())
    print("%d of %d listed files found, %d match" % (len(seen), len(want), ok))
    for b in sorted(seen):
        if not seen[b]:
            print("  MISMATCH", b)
    for b in sorted(set(want) - set(seen)):
        print("  missing", b)


if __name__ == "__main__":
    main()

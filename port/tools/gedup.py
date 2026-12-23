#!/usr/bin/env python3
"""Sidecar dedup (2026-11-20): every GE sidecar entry stored once, in DISC/ge.pak.

usage: gedup.py [DISC]            (default build/disc_act)

The same texture, model list or billboard is in many sidecars (a prop in 92 rooms; the game laid its files out for
disc seeks). After this run each <file>.ge is index-only, version 4: the same sorted {k1, k2, offset, size} rows, the
offsets into ge.pak (dvd.c reads version 3 and 4). Inputs may be version 3 (a fresh conv.py output) or version 4 (an
earlier run: read through the old pak); the pak is rebuilt from scratch, entries in first-seen order. Same keys with
different bytes (should not happen: the keys are content hashes) are both kept.

After it: cliptab.py (clip cells for the big model parts, 2026-12-11), shadowmesh.py (its entries of an earlier run are dropped here)."""
import glob
import hashlib
import os
import struct
import sys

from shadowmesh import SHADOW_K1

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
MAGIC = 0x43534547


def read_index(path):
    b = open(path, "rb").read(16)
    magic, ver, n, _ = struct.unpack("<4I", b)
    if magic != MAGIC or ver not in (3, 4):
        return None, None
    with open(path, "rb") as f:
        f.seek(16)
        rows = [struct.unpack_from("<4I", r) for r in [f.read(16) for _ in range(n)]]
    return ver, rows


def main():
    disc = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "build", "disc_act")
    pak, tmp = os.path.join(disc, "ge.pak"), os.path.join(disc, "ge.pak.tmp")
    old = open(pak, "rb") if os.path.isfile(pak) else None
    files = sorted(glob.glob(os.path.join(disc, "**", "*.ge"), recursive=True))
    where = {}                                   # (k1, k2, md5) -> pak offset
    out = open(tmp, "wb")
    plans, raw, kept = [], 0, 0
    for p in files:
        ver, rows = read_index(p)
        if ver is None:
            print("gedup: %s: not a sidecar, left alone" % p)
            continue
        src = old if ver == 4 else open(p, "rb")
        if ver == 4 and not src:
            sys.exit("gedup: %s is index-only but %s is missing" % (p, pak))
        new = []
        for k1, k2, off, size in rows:
            if k1 == SHADOW_K1:                  # shadowmesh.py makes them again
                continue
            src.seek(off)
            data = src.read(size)
            if len(data) != size:
                sys.exit("gedup: %s: entry %08x/%08x cut short" % (p, k1, k2))
            raw += size
            key = (k1, k2, hashlib.md5(data).digest())
            if key not in where:
                where[key] = out.tell()
                out.write(data)
                out.write(b"\0" * (-size % 16))   # 16-byte aligned entries (memalign reads, GE data)
                kept += size
            new.append((k1, k2, where[key], size))
        if ver == 3:
            src.close()
        plans.append((p, new))
    out.close()
    if old:
        old.close()
    for p, rows in plans:
        with open(p + ".tmp", "wb") as f:
            f.write(struct.pack("<4I", MAGIC, 4, len(rows), 0))
            f.write(b"".join(struct.pack("<4I", *r) for r in rows))
    busy = os.path.join(disc, ".pak_writing")    # stopped in here: ps2build.sh converts everything again
    open(busy, "w").close()
    os.replace(tmp, pak)
    for p, _rows in plans:
        os.replace(p + ".tmp", p)
    os.remove(busy)
    print("gedup: %d sidecars, entries %.0f MB -> ge.pak %.0f MB (%d unique)" % (len(plans), raw / 1e6, os.path.getsize(pak) / 1e6, len(where)))


if __name__ == "__main__":
    main()

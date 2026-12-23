#!/usr/bin/env python3
"""Clip chunks (2026-12-11, docs/performance.md "Device results on PS2 data"): an offline post-pass over DISC/ge.pak.

usage: cliptab.py [DISC] [--cell-tris N] [--min-tris N] [--dry]      (default build/disc_act)

The guard-band clipper (gx/guard_band_clipper.inl nr_clip_part) walked every vertex and triangle of a big part when its box left the guard
band; ~95 % of that work was triangles that needed nothing (device, PS2 data: ~9 ms a frame). This pass reorders the
clip-path triangle list (GeHead idx; strips / unindexed streams / the far list are untouched) of big rigid parts into
spatial cells (median splits by triangle centroid, <= CELL_TRIS triangles a cell) and appends a table: per cell u32 first index, u32 index count,
s16 bmin[3], s16 bmax[3] (sidecar units), then u32 cells, u32 'CHNK'; header byte `small` bit 0x02 marks it. At draw
time inside cells draw straight from idx, outside cells are skipped, straddling cells are clipped.
Idempotent: entries already carrying a table are left alone. The pak and every index (version 4) are rewritten."""
import argparse
import functools
import glob
import multiprocessing
import os
import struct
import sys

import strips

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
MAGIC = 0x43534547
CHNK = 0x4B4E4843
al16 = lambda n: (n + 15) & ~15


def vsz(col, nrm):
    return (20 if nrm else 16) if col else (14 if nrm else 10)


def chunk(blob, cell_tris, min_tris):
    """the entry with a cell table, or None when it is no big rigid GeHead part"""
    if len(blob) < 40:
        return None
    nv, ni, ni_lod, col, frac, small, flags = struct.unpack_from("<IIIBBBB", blob, 0)
    bmin = struct.unpack_from("<3h", blob, 16); bmax = struct.unpack_from("<3h", blob, 22)
    nv0 = struct.unpack_from("<I", blob, 28)[0]
    if not (3 <= nv <= 65535 and 3 <= ni < 1 << 20 and ni % 3 == 0 and ni_lod % 3 == 0 and col <= 2 and small <= 1
            and nv0 <= nv and frac <= 15 and not flags & 0x10 and all(bmin[k] <= bmax[k] for k in range(3))):
        return None
    vs = vsz(col, flags & 1)
    po = vs - (8 if col else 6)
    o_idx = 32 + al16(nv * vs) + al16(nv * 2)
    if o_idx + ni * 2 > len(blob):
        return None
    idx = struct.unpack_from("<%dH" % ni, blob, o_idx)
    if max(idx) >= nv:
        return None
    if ni // 3 <= max(cell_tris, min_tris - 1):
        return None
    pos = [struct.unpack_from("<3h", blob, 32 + v * vs + po) for v in range(nv)]
    cen = [tuple(pos[idx[t]][k] + pos[idx[t + 1]][k] + pos[idx[t + 2]][k] for k in range(3)) for t in range(0, ni, 3)]
    cells, todo = [], [list(range(ni // 3))]
    while todo:                                  # median split on the longest axis until a cell has <= cell_tris
        ts = todo.pop()
        if len(ts) <= cell_tris:
            cells.append(ts)
            continue
        ax = max(range(3), key=lambda k: max(cen[t][k] for t in ts) - min(cen[t][k] for t in ts))
        ts.sort(key=lambda t: cen[t][ax])
        h = len(ts) // 2
        todo += [ts[h:], ts[:h]]                 # depth first, low half next: neighbours stay neighbours in idx
    new, tab = [], []
    for ts in cells:
        first = len(new)
        lo, hi = [32767] * 3, [-32768] * 3
        for t in ts:
            for v in idx[3 * t:3 * t + 3]:
                new.append(v)
                for k in range(3):
                    lo[k] = min(lo[k], pos[v][k]); hi[k] = max(hi[k], pos[v][k])
        tab.append(struct.pack("<II3h3h", first, len(new) - first, *lo, *hi))
    out = bytearray(blob)
    struct.pack_into("<%dH" % ni, out, o_idx, *new)
    out[14] = small | 2                          # GeHead small: bit 0 = small part, bit 1 = cell table at the end
    out += bytes(-len(out) % 4)
    out += b"".join(tab) + struct.pack("<II", len(tab), CHNK)
    return bytes(out)


def convert(cell_tris, min_tris, data):
    """one entry -> (new bytes, its cells or 0, strips.py counters)"""
    sst = strips.new_stat()
    c = chunk(data, cell_tris, min_tris)
    cells = struct.unpack_from("<I", c, len(c) - 8)[0] if c is not None else 0
    return strips.convert(data if c is None else c, sst), cells, sst   # join-free, index-free draw streams (2026-12-19)


def self_check():
    """two triangles 10 m apart -> two cells, idx reordered, table + trailer, small bit 1"""
    vs = 10
    pos = [(0, 0, 0), (100, 0, 0), (0, 0, 100), (10000, 0, 0), (10100, 0, 0), (10000, 0, 100)]
    nv, ni = len(pos), 6
    vb = b"".join(struct.pack("<hh3h", 0, 0, *p) for p in pos)
    hdr = struct.pack("<IIIBBBB3h3hI", nv, ni, 0, 0, 0, 0, 0, 0, 0, 0, 10100, 0, 100, nv)
    idx = struct.pack("<6H", 3, 4, 5, 0, 1, 2)
    blob = hdr + vb + bytes(al16(nv * vs) - nv * vs) + bytes(al16(nv * 2)) + idx + bytes(al16(12) - 12)
    out = chunk(blob, 1, 1)
    assert out and out[14] == 2, "no table"
    n, m = struct.unpack_from("<II", out, len(out) - 8)
    assert n == 2 and m == CHNK
    o_idx = 32 + al16(nv * vs) + al16(nv * 2)
    assert struct.unpack_from("<6H", out, o_idx) == (0, 1, 2, 3, 4, 5), struct.unpack_from("<6H", out, o_idx)
    f0, c0 = struct.unpack_from("<II", out, len(out) - 8 - 40)
    assert (f0, c0) == (0, 3)
    assert chunk(out, 1, 1) is None     # idempotent: small bit 1 set -> not a candidate


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("disc", nargs="?", default=os.path.join(ROOT, "build", "disc_act"))
    ap.add_argument("--cell-tris", type=int, default=96)
    ap.add_argument("--min-tris", type=int, default=64)
    ap.add_argument("--dry", action="store_true")
    a = ap.parse_args()
    self_check()
    pak, tmp = os.path.join(a.disc, "ge.pak"), os.path.join(a.disc, "ge.pak.tmp")
    files = sorted(glob.glob(os.path.join(a.disc, "**", "*.ge"), recursive=True))
    src = open(pak, "rb")
    moved = {}                                   # (old off, old size) -> (new off, new size)
    out = None if a.dry else open(tmp, "wb")
    sst = strips.new_stat()
    plans, v3, st = [], [], {"ent": 0, "chunked": 0, "cells": 0}

    work = functools.partial(convert, a.cell_tris, a.min_tris)

    def count(r):
        data, cells, s = r
        st["ent"] += 1; st["chunked"] += cells > 0; st["cells"] += cells
        for kind, d in s.items():
            for k, v in d.items():
                sst[kind][k] += v
        return data

    for p in files:
        with open(p, "rb") as f:
            magic, ver, n, _ = struct.unpack("<4I", f.read(16))
            if magic != MAGIC or ver not in (3, 4):
                print("cliptab: %s: not a sidecar, left alone" % p)
                continue
            rows = [struct.unpack("<4I", f.read(16)) for _ in range(n)]
            if ver == 3:                         # a fresh conv.py output: the entries are in the file itself
                body = []
                for k1, k2, off, size in rows:
                    f.seek(off)
                    body.append((k1, k2, count(work(f.read(size)))))
                v3.append((p, body))
                continue
        plans.append((p, rows))

    def entries(keys):
        for off, size in keys:
            src.seek(off)
            yield src.read(size)

    keys = list(dict.fromkeys((off, size) for _p, rows in plans for _k1, _k2, off, size in rows))   # each entry once, first use first
    with multiprocessing.Pool() as pool:
        for (off, size), r in zip(keys, pool.imap(work, entries(keys), 64)):
            data = count(r)
            moved[(off, size)] = (out.tell() if out else off, len(data))
            if out:
                out.write(data); out.write(b"\0" * (-len(data) % 16))
    plans = [(p, [(k1, k2, *moved[(off, size)]) for k1, k2, off, size in rows]) for p, rows in plans]
    print("cliptab: %d entries, %d chunked, %d cells (<= %d tris a cell, parts >= %d tris); %d v4 + %d v3 sidecars" % (
        st["ent"], st["chunked"], st["cells"], a.cell_tris, a.min_tris, len(plans), len(v3)))
    print("strips: " + strips.report(sst))
    if a.dry:
        return
    out.close()
    busy = os.path.join(a.disc, ".pak_writing")  # stopped in here: ps2build.sh converts everything again
    open(busy, "w").close()
    for p, new in plans:
        with open(p, "wb") as f:
            f.write(struct.pack("<4I", MAGIC, 4, len(new), 0))
            for r in new:
                f.write(struct.pack("<4I", *r))
    os.replace(tmp, pak)
    os.remove(busy)
    for p, body in v3:                           # version 3: header, rows, then the entries (16-aligned)
        o = al16(16 + 16 * len(body))
        rows, blob = [], bytearray()
        for k1, k2, data in body:
            rows.append(struct.pack("<4I", k1, k2, o + len(blob), len(data)))
            blob += data + bytes(-len(data) % 16)
        hdr = struct.pack("<4I", MAGIC, 3, len(body), 0) + b"".join(rows)
        with open(p + ".tmp", "wb") as f:
            f.write(hdr + bytes(o - len(hdr)) + blob)
        os.replace(p + ".tmp", p)


if __name__ == "__main__":
    main()

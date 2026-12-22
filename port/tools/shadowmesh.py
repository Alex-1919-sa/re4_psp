#!/usr/bin/env python3
"""shadowmesh.py: one small mesh per character model for its cast shadow (gx/character_shadows.inl).

A shadow texel is about 35 mm, so the textured parts of a model (up to 1800 triangles) are welded into one surface and
simplified to a few dozen triangles. The result is an ordinary skinned entry (gemodel.py) without the static sections, under
the key (SHADOW_K1, k2 of the model).
Run: shadowmesh.py DISC [em/em10.drs ...], after cliptab.py (ps2build.sh). It adds them to ge.pak and the sidecars; existing
ones are replaced. shortcut: two models of one file with the same k2 share a mesh; key them by their lists if one shows."""
import glob
import multiprocessing
import os
import struct
import sys

import numpy as np

SHADOW_K1 = 0x5AAD0DE5
CELL = 65.0          # mm: about one triangle per CELL x CELL / 2 of surface
MIN_TRIS = 12        # below it a closed piece turns into a sliver
MAX_TRIS = 220       # a body; more when its outline needs them (KEEP)
TEXEL = 35.0         # mm
KEEP = 0.8           # a model over 600 mm keeps this share of its outline (common / total area) from every side
JOINT = 90.0         # mm: merge_bones
SMALL = 60.0         # mm: a model smaller than this in two directions has no shadow of its own (fingers, eyes)


def al16(x):
    return (x + 15) & ~15


def read_skin(b):
    """a skinned entry -> (frac, positions, palette index per vertex, triangles), None for other entries"""
    if len(b) < 48:
        return None
    nv, ni, nl, col, frac, _small, fl = struct.unpack_from("<IIIBBBB", b, 0)
    nv0 = struct.unpack_from("<I", b, 28)[0]
    if not fl & 0x10 or fl & 0x84 or nv != nv0:
        return None
    nrm, pv = fl & 1, 14 if fl & 1 else 10
    o = 32 + al16(nv * ((20 if nrm else 16) if col else pv)) + al16(nv * 2) + al16(ni * 2) + al16(nl * 2)
    o += (al16(nv * pv) + al16(nv * 2) if col else 0) + (al16(nv * 2) if nrm else 0)
    nf, _nl, un, st = struct.unpack_from("<4I", b, o)
    pos, pal, tris = [], [], []
    for i in range(nf):
        nw, nvert, nidx, vo, io, _po, *mats = struct.unpack_from("<6I8H", b, o + 16 + 40 * i)
        wb = (nw + 1) & ~1
        stride, base = wb + pv, len(pos)
        for v in range(nvert):
            p = vo + v * stride
            w = b[p:p + nw]
            pal.append(mats[max(range(nw), key=lambda k: w[k])])
            pos.append(struct.unpack_from("<3h", b, p + stride - 6))
        if st:
            at = base
            while b[io + 3] == 4:
                kind, n = b[io + 2], struct.unpack_from("<H", b, io)[0]
                for t in range(0, n - 2, 3 if kind == 3 else 1):
                    tris.append((at + t, at + t + 1, at + t + 2))
                at += n
                io += 4
        else:
            idx = range(nvert) if un else struct.unpack_from("<%dH" % nidx, b, io)
            tris += [tuple(base + v for v in idx[t:t + 3]) for t in range(0, nidx, 3)]
    return frac, pos, pal, tris


def weld(parts):
    """parts of one model -> its positions, their palette index, its triangles"""
    ids, pos, pal, tris = {}, [], [], set()
    for _f, p, m, t in parts:
        loc = []
        for v, xyz in enumerate(p):
            if xyz not in ids:
                ids[xyz] = len(pos)
                pos.append(xyz)
                pal.append(m[v])
            loc.append(ids[xyz])
        for a, b, c in t:
            a, b, c = loc[a], loc[b], loc[c]
            if a != b and b != c and a != c and (b, c, a) not in tris and (c, a, b) not in tris:
                tris.add((a, b, c))
    return pos, pal, sorted(tris)


def simplify(pos, tris, unit, cell=CELL, most=MAX_TRIS):
    from gemodel import _decim_lib
    P, T = np.array(pos, np.int32), np.array(tris, np.int32)
    q = P[T].astype(float) * unit
    area = np.linalg.norm(np.cross(q[:, 1] - q[:, 0], q[:, 2] - q[:, 0]), axis=1).sum() / 2
    target = min(most, max(MIN_TRIS, int(area / (cell * cell / 2))))
    if target >= len(T):
        return tris
    n, zero, fixed = len(P), np.zeros(len(P), np.int32), np.zeros(len(P), np.uint8)
    ident, out = np.arange(n, dtype=np.int32), np.empty(T.size, np.int32)
    _decim_lib().decimate(len(T), T.ctypes.data, n, P.ctypes.data, ident.ctypes.data, n, zero.ctypes.data, None, 0.0,
                          fixed.ctypes.data, target, 0, -1.0, out.ctypes.data)
    return [tuple(t) for t in out.reshape(-1, 3).tolist() if t[0] >= 0]


def outline(p, tris):
    """the texels a projected mesh covers"""
    lo = p.min(0) - TEXEL
    g = np.zeros(((np.ptp(p, axis=0) + 3 * TEXEL) / TEXEL).astype(int) + 1, bool)
    for t in tris:
        q = (p[list(t)] - lo) / TEXEL
        a, b = np.floor(q.min(0)).astype(int), np.ceil(q.max(0)).astype(int)
        x, y = np.meshgrid(np.arange(a[0], b[0]) + 0.5, np.arange(a[1], b[1]) + 0.5, indexing="ij")
        e = [(q[j, 0] - q[i, 0]) * (y - q[i, 1]) - (q[j, 1] - q[i, 1]) * (x - q[i, 0]) for i, j in ((0, 1), (1, 2), (2, 0))]
        g[a[0]:b[0], a[1]:b[1]] |= np.all([v >= 0 for v in e], 0) | np.all([v <= 0 for v in e], 0)
    return g


def shadow_tris(pos, tris, unit):
    """simplify, with more triangles while a big model's outline (front, side, top) is off"""
    P = np.array(pos) * unit
    most, last = MAX_TRIS, None
    views = [P[:, v] for v in ([0, 1], [2, 1], [0, 2])] if np.ptp(P, axis=0).max() > 600 else []
    full = [outline(p, tris) for p in views]
    while True:
        got = simplify(pos, tris, unit, most=most)
        if len(got) == last or len(got) == len(tris):
            return got
        last = len(got)
        if all((a & b).sum() >= KEEP * (a | b).sum() for a, b in zip(full, (outline(p, got) for p in views))):
            return got
        most = most * 3 // 2


def merge_bones(pos, pal, tris, unit, reach=JOINT):
    """the palette holds a matrix for every blend of bones (a knee has several). A region whose vertices all lie within `reach`
    of its border with a neighbour takes the neighbour's matrix, the shortest reach first. A forearm reaches further: it stays"""
    P, pal = np.array(pos, float) * unit, np.array(pal)
    T = np.array(tris)
    E = np.unique(np.sort(np.concatenate([T[:, [0, 1]], T[:, [1, 2]], T[:, [2, 0]]]), axis=1), axis=0)
    used = np.unique(T)
    while True:
        best = None
        a, b = pal[E[:, 0]], pal[E[:, 1]]
        cut = E[a != b]
        for m in np.unique(pal[used]):
            own = P[used[pal[used] == m]]
            side = np.concatenate([cut[pal[cut[:, 0]] == m], cut[pal[cut[:, 1]] == m][:, ::-1]])   # (its vertex, the other's)
            for to in np.unique(pal[side[:, 1]]):
                border = P[side[pal[side[:, 1]] == to][:, 1]]
                far = np.linalg.norm(own[:, None] - border[None], axis=2).min(1).max()
                if far <= reach and (best is None or far < best[0]):
                    best = (far, m, to)
        if best is None:
            return pal.tolist()
        pal[pal == best[1]] = best[2]


def batches(tris, pal):
    """as few groups of at most 8 palette matrices as a greedy pass finds"""
    out = []
    for t in sorted(tris, key=lambda t: sorted(pal[v] for v in t)):
        m = {pal[v] for v in t}
        best = min((b for b in out if len(b[0] | m) <= 8), key=lambda b: len(m - b[0]), default=None)
        if best is None:
            out.append((set(m), [t]))
        else:
            best[0].update(m)
            best[1].append(t)
    return out


def entry(entries):
    """the entries of one model's parts -> its shadow entry, or None"""
    import strips
    parts = [r for r in map(read_skin, entries) if r]
    if not parts or len({p[0] for p in parts}) != 1:
        return None
    frac, unit = parts[0][0], 0.5 ** parts[0][0]
    pos, pal, tris = weld(parts)
    if not tris:
        return None
    ext = sorted((np.ptp(np.array(pos), axis=0) * unit).tolist())
    if ext[1] < SMALL:
        return None
    tris = shadow_tris(pos, tris, unit)
    pal = merge_bones(pos, pal, tris, unit)
    recs, blobs, groups = [], [], batches(tris, pal)
    off = 32 + al16(16 + 40 * len(groups))
    for mats, ts in groups:
        mats = sorted(mats)
        nw, wb = len(mats), (len(mats) + 1) & ~1
        used = sorted({v for t in ts for v in t})
        loc = {v: i for i, v in enumerate(used)}
        s, one = strips.strips([loc[v] for t in ts for v in t])
        order = [v for x in s for v in x] + one
        vb = bytearray()
        for v in order:
            w = bytearray(wb)
            w[mats.index(pal[used[v]])] = 128
            vb += bytes(w) + struct.pack("<HH3h", 0, 0, *pos[used[v]])
        gw = [0x04040000 | len(x) for x in s] + ([0x04030000 | len(one)] if one else []) + [0x0B000000]
        io = off + al16(len(vb))
        end = io + al16(4 * len(gw))
        recs.append(struct.pack("<6I8H", nw, len(order), 3 * len(ts), off, io, end, *mats, *[0xFFFF] * (8 - nw)))
        for x in (bytes(vb), struct.pack("<%dI" % len(gw), *gw)):
            blobs.append(x + bytes(-len(x) % 16))
        off = end
    P = np.array(pos)
    head = struct.pack("<IIIBBBB3h3hI", 0, 0, 0, 0, frac, 0, 0x10, *P.min(0).tolist(), *P.max(0).tolist(), 0)
    sk = struct.pack("<4I", len(groups), 0, 1, 1) + b"".join(recs)
    return head + sk + bytes(-len(sk) % 16) + b"".join(blobs) + bytes(16)


def _job(work):
    """(pak, places of one model's entries) -> (its shadow entry or None, triangles before, after)"""
    pak, where = work
    es = []
    with open(pak, "rb") as f:
        for off, sz in where:
            f.seek(off)
            es.append(f.read(sz))
    e = entry(es)
    return e, sum(len(r[3]) for r in map(read_skin, es) if r) if e else 0, len(read_skin(e)[3]) if e else 0


def add_to_disc(disc, names):
    pak = os.path.join(disc, "ge.pak")
    files = [os.path.join(disc, n + ".ge") for n in names] or sorted(glob.glob(os.path.join(disc, "**", "*.ge"), recursive=True))
    side, models = [], {}
    for path in files:
        b = open(path, "rb").read()
        magic, ver, n, z = struct.unpack_from("<4I", b, 0)
        if ver != 4:
            sys.exit("%s: version %d, run cliptab.py first" % (path, ver))
        rows, by = [r for r in struct.iter_unpack("<4I", b[16:16 + 16 * n]) if r[0] != SHADOW_K1], {}
        for _k1, k2, off, sz in rows:
            by.setdefault(k2, []).append((off, sz))
        by = {k2: tuple(w) for k2, w in by.items()}
        models.update(dict.fromkeys(by.values()))
        side.append((path, (magic, ver, z), rows, by))
    with multiprocessing.Pool() as pool:
        made = pool.map(_job, [(pak, w) for w in models], 8)
    with open(pak, "ab") as f:
        for w, (e, _a, _b) in zip(models, made):
            if e:
                models[w] = (f.tell(), len(e))
                f.write(e)
    for path, (magic, ver, z), rows, by in side:
        rows = sorted(rows + [(SHADOW_K1, k2, *models[w]) for k2, w in by.items() if models[w]])
        with open(path + ".tmp", "wb") as g:
            g.write(struct.pack("<4I", magic, ver, len(rows), z) + b"".join(struct.pack("<4I", *r) for r in rows))
        os.replace(path + ".tmp", path)
    made = [m for m in made if m[0]]
    print("shadowmesh: %d models, %d -> %d triangles, %d KB" % (len(made), sum(m[1] for m in made), sum(m[2] for m in made),
                                                               sum(len(m[0]) for m in made) >> 10))


if __name__ == "__main__":
    add_to_disc(sys.argv[1], sys.argv[2:])

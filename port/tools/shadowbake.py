#!/usr/bin/env python3
"""NOT USED by the converter since 2026-12-20 (decals dropped, user); kept for the dynamic shadows: area_suns / wall_sun (the sun
of a room) and near_floor (ground receivers). Was: sun shadows of a PS2 room, baked offline into decal models (user 2026-12-20: the GameCube draws r100's tree shadows; the
PS2 data has none). Runtime: a few more scenery models (<= MAXPARTS parts each), one multiply pass over the shadowed ground.
1. the sun: a world-space parallel light from above in the cut of the camera area that holds the receiver (CAM;
   cam_ctrl.cpp: LightMgr.update(area No) loads LIT cut = area No; type 5 Flag bit 0 = camera space, trans_lit.cpp: those
   follow the view and are no sun); rooms without one (most: their key light is camera space): the direction the PS2
   bake lit the walls from (area-weighted fit of baked wall brightness over the wall normals; checked on r101 / r400 / r504
   against their world sun), at ELEV; neither (weak fit: interiors, even light): no decals;
2. the room's geometry (all SMD works but SMX sky / blended models) in world space; occluders = everything that is not a
   receiver (trunks, walls, leaf cards: alpha-tested), rendered into an orthographic depth map along the sun;
3. receivers = opaque upward-facing triangles; per 20 m cell a texture over the cell's receivers (TEXEL mm a texel) holds
   the colour factor: occluded texels go down to what the PS2 baked colour would be without the sun (ref * (1 - STRENGTH),
   ref = the baked brightness of sunlit ground); ground the PS2 already baked dark (roofs, interiors) stays as it is;
4. the decal = copies of the shadowed receiver triangles (LIFT mm higher), UVs into the cell textures, SMX record:
   blend 5 (multiply, the port's ge_state.inl; fog white), z test without write.
ps2body.smd_be / body_be call decals() and smx_add() for every room. Check: shadowbake.py r100 [out.png]."""
import math
import os
import struct
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import ps2swap  # noqa: E402

meshbin = ps2swap.meshbin

WORKNO = 0x80         # the decals' lowest first WorkNo (SMX ModelNo; < 0xFA, above the room's own)
MAXPARTS = 120        # cells (parts) a decal model (ps2body MERGE_PARTS: packet mode takes <= 128)
FLOOR_XZ = 3000.0     # receivers: a walkable-floor (SAT) vertex within this horizontally (mm) ...
FLOOR_DY = 1000.0     # ... and this vertically
NEAR_FLOOR = 20000.0  # cells farther from the walkable floor (SAT vertices) than this are dropped (mm)
TEXEL = 160.0         # receiver texture texel (mm)
CELL = 20480.0        # receiver cell (mm): one part and one texture each
LMAP = 80.0           # depth map texel (mm)
STRENGTH = 0.6        # colour factor in full shadow = 1 - STRENGTH
BIAS = 60.0           # depth bias (mm)
LIFT = 20.0           # decal above its receiver (mm)
UP = 0.35             # receiver: normal y >= UP
SUN_UP = 0.3          # sun: direction y >= this
ELEV = 55.0           # sun elevation (degrees) when the direction comes from the baked walls
GRAD_MIN = 0.15       # baked wall fit: gradient / mean brightness at least this, or no sun
SEEN = 0.05           # sun groups with less of their ground sunlit than this get no decals (no sun reaches it)
REF_PCT = 75          # ref = this percentile of the baked brightness of sunlit receiver texels
REF_MIN = 48.0        # ref below this (128 = 1.0): the "sunlit" ground is baked dark (night, interiors): no sun, no decals
ALPHA_CUT = 128       # alpha test (0..255)
MAXTEX = 128          # receiver texture size cap (texels); the texel grows for larger cells
_CACHE = {}


def rot(ang):
    """math_sub.cpp rotMatrixReference: Rz * Ry * Rx"""
    sx, sy, sz = (math.sin(a) for a in ang)
    cx, cy, cz = (math.cos(a) for a in ang)
    return np.array([[cz * cy, cz * sx * sy - sz * cx, cz * cx * sy + sz * sx],
                     [sz * cy, sz * sx * sy + cz * cx, sz * cx * sy - cz * sx],
                     [-sy, cy * sx, cy * cx]])


def works(smd):
    """(work, bin id, tpl id, WorkNo, 3x4 world matrix) of a PS2 SMD (flag 0 layout)"""
    out = []
    for k in range(struct.unpack_from("<H", smd, 2)[0]):
        e = 16 + 0x40 * k
        pos, ang, sc = (struct.unpack_from("<3f", smd, e + 16 * j) for j in range(3))
        m = rot(ang) * np.array(sc)[None, :]
        out.append((k, smd[e + 0x30], smd[e + 0x31], smd[e + 0x33], np.hstack([m, np.array(pos)[:, None]])))
    return out


def strips(b):
    """the BIN's triangles: (baked, shift, [(tex id, [(raw pos, raw uv, rgb or None) x 3])]) in strip winding (parity
    corrected); ADC (V1 w) restarts a strip; UVs from V1 (baked) or V2 (lit), raw s / t (256 = 1.0); baked RGB from V2"""
    version, flags, heads, blend = ps2swap.ps2_header(b)
    parts = ps2swap.ps2_parts(b)
    baked = not flags & 0x10000200 and all(v[1][2] == 1 for _, _, bt in parts for _, vs in bt for v in vs)
    out = []
    for rec, bones, batches in parts:
        for pal, vs in batches:
            start = 0
            for i in range(len(vs)):
                if vs[i][1][3] and (i == 0 or not vs[i - 1][1][3]):
                    start = i
                if i < 2 or vs[i][1][3]:
                    continue
                order = (i - 1, i - 2, i) if (i - start) & 1 else (i - 2, i - 1, i)
                out.append((rec[1], [(vs[j][0][:3], vs[j][1][:2] if baked else vs[j][2][:2], vs[j][2][:3] if baked else None)
                                     for j in order]))
    return baked, b[8], out


def cut_sun(lit, cut):
    """the strongest world-space parallel light (type byte 5, Flag bit 0 clear, no position; luma x intensity) of LIT
    cut `cut` that comes from above (y >= SUN_UP): unit vector to the light, or None"""
    if cut >= struct.unpack_from("<H", lit, 0)[0]:
        return None
    off = struct.unpack_from("<I", lit, 4 + 4 * cut)[0]
    if not off:
        return None
    best = None
    for j in range(struct.unpack_from("<I", lit, off + 4)[0]):
        L = lit[off + 0x64 + 0x70 * j:off + 0x64 + 0x70 * (j + 1)]
        v = np.array(struct.unpack_from("<3f", L, 0x2C))
        if L[1] != 5 or not np.linalg.norm(v) or struct.unpack_from("<I", L, 0x38)[0] & 1 or any(struct.unpack_from("<3f", L, 0x10)):
            continue
        v = v / np.linalg.norm(v)
        k = (L[8] * 77 + L[9] * 150 + L[10] * 29) / 256 * struct.unpack_from("<f", L, 0xC)[0]
        if v[1] >= SUN_UP and (best is None or k > best[0]):
            best = (k, v)
    return None if best is None else best[1]


def area_suns(lit, cam):
    """[(sun or None, [(xz polygon n x 2, y, height)])]: the camera areas (CAM CUT_INFO -> AREA_DATA, attr 0x80 = no light
    update) grouped by their cut's sun (the PPSSPP probe 2026-12-20: r100 play loads cuts 6 and 2, its area Nos)"""
    groups, seen = {}, set()
    for i in range(cam[5]):
        a = struct.unpack_from("<I", cam, 0x10 + 0x10 * i + 8)[0]
        if a in seen or a + 0x30 > len(cam) or cam[a + 3] & 0x80:
            continue
        seen.add(a)
        no = struct.unpack_from("<b", cam, a + 1)[0]
        h, y = struct.unpack_from("<2f", cam, a + 0x20)
        nv, pv = struct.unpack_from("<iI", cam, a + 0x28)
        if no < 0 or not 2 < nv < 256 or pv + 12 * nv > len(cam):
            continue
        L = cut_sun(lit, no)
        key = None if L is None else tuple(np.round(L, 3))
        poly = np.array([struct.unpack_from("<3f", cam, pv + 12 * j) for j in range(nv)])[:, [0, 2]]
        groups.setdefault(key, (L, []))[1].append((poly, y, h))
    return list(groups.values())


def wall_sun(geo):
    """the sun the PS2 bake lit the walls with: baked brightness ~ c0 + gx * nx + gz * nz over the baked walls
    (|ny| <= 0.3, area-weighted); (unit vector at ELEV toward (gx, gz), |g| / c0) or (None, |g| / c0) when weak"""
    N, Y, A = [], [], []
    for P, uv, t, baked, C in geo:
        if C is None:
            continue
        n = np.cross(P[1] - P[0], P[2] - P[0])
        ln = np.linalg.norm(n)
        if ln < 1e-3 or abs(n[1]) / ln > 0.3:
            continue
        N.append(n / ln)
        Y.append((C @ (77, 150, 29) / 256.0).mean())
        A.append(ln / 2)
    if len(N) < 50:
        return None, 0.0
    N, Y, w = np.array(N), np.array(Y), np.sqrt(np.array(A))
    X = np.hstack([np.ones((len(N), 1)), N[:, [0, 2]]])
    c0, gx, gz = np.linalg.lstsq(X * w[:, None], Y * w, rcond=None)[0]
    k = float(np.hypot(gx, gz) / max(c0, 1.0))
    if k < GRAD_MIN:
        return None, k
    e = math.radians(ELEV)
    return np.array([gx * math.cos(e), np.hypot(gx, gz) * math.sin(e), gz * math.cos(e)]) / np.hypot(gx, gz), k


def inside(poly, x, z):
    """point (x, z) in polygon (even-odd)"""
    px, pz = poly[:, 0], poly[:, 1]
    qx, qz = np.roll(px, 1), np.roll(pz, 1)
    hit = ((pz > z) != (qz > z)) & (x < (qx - px) * (z - pz) / np.where(qz == pz, 1e-9, qz - pz) + px)
    return bool(hit.sum() & 1)


def which_sun(groups, c):
    """index into area_suns' groups for a receiver centroid c: the area holding it (XZ, and in its height span if
    several do), else the nearest area (polygon vertices)"""
    hits = [(gi, abs(c[1] - (y + h / 2)) - h / 2) for gi, (_, polys) in enumerate(groups) for poly, y, h in polys
            if inside(poly, c[0], c[2])]
    if hits:
        return min(hits, key=lambda t: t[1])[0]
    return min(((gi, np.hypot(*(poly - c[[0, 2]]).T).min()) for gi, (_, polys) in enumerate(groups) for poly, _, _ in polys),
               key=lambda t: t[1])[0]


def textures(tpl):
    """tex(id, as stored) -> RGBA uint8 array (h, w, 4) or None, decoded on demand"""
    cache = {}

    def get(i, stored):
        if not tpl:
            return None
        if stored not in {s for _, s in cache}:
            for k, (w, h, img, _, _) in enumerate(ps2swap.ps2_textures(tpl, transpose=not stored)):
                cache[(k, stored)] = np.array(img, np.uint8).reshape(h, w, 4)
            cache.setdefault((-1, stored), None)
        return cache.get((i, stored))
    return get


def raster(P, x0, y0, nx, ny):
    """cells (centres) of the grid inside triangle P (3 x 2, grid units): (ix, iy, barycentric weights n x 3)"""
    lo = np.maximum(np.floor(P.min(0)).astype(int), (x0, y0))
    hi = np.minimum(np.ceil(P.max(0)).astype(int), (x0 + nx, y0 + ny))
    if (hi <= lo).any():
        return None
    xs, ys = np.meshgrid(np.arange(lo[0], hi[0]) + 0.5, np.arange(lo[1], hi[1]) + 0.5)
    xs, ys = xs.ravel(), ys.ravel()
    (ax, ay), (bx, by), (cx, cy) = P
    d = (by - cy) * (ax - cx) + (cx - bx) * (ay - cy)
    if abs(d) < 1e-9:
        return None
    w0 = ((by - cy) * (xs - cx) + (cx - bx) * (ys - cy)) / d
    w1 = ((cy - ay) * (xs - cx) + (ax - cx) * (ys - cy)) / d
    w2 = 1 - w0 - w1
    ins = (w0 >= -1e-6) & (w1 >= -1e-6) & (w2 >= -1e-6)
    if not ins.any():
        return None
    return xs[ins].astype(int) - x0, ys[ins].astype(int) - y0, np.stack([w0[ins], w1[ins], w2[ins]], 1)


def geometry(smd, smx):
    """[(world 3 x 3, uv 3 x 2, tex id, baked, rgb 3 x 3 or None)] of the room's works (no SMX sky / blended /
    no-depth-write models)"""
    import ps2body
    skip = set()
    for i in range(smx[1]):
        o = 0x10 + 0x90 * i
        if struct.unpack_from("<I", smx, o + 8)[0] & 0x40 or smx[o + 0xF]:
            skip.add(smx[o])
    bins = ps2body.table(smd, struct.unpack_from("<I", smd, 4)[0], len(smd))
    out, memo = [], {}
    for k, b, t, wno, m in works(smd):
        if wno in skip or b >= len(bins) or not bins[b] or t == 0xFF:
            continue
        if b not in memo:
            try:
                memo[b] = strips(bytes(smd[bins[b]:]))
            except (ValueError, struct.error, IndexError):
                memo[b] = None
        if not memo[b]:
            continue
        baked, shift, tris = memo[b]
        s = 1.0 / (1 << shift)
        for tex, tri in tris:
            P = np.array([q for q, _, _ in tri], float) * s @ m[:, :3].T + m[:, 3]
            C = np.array([c for _, _, c in tri], float) if baked else None
            out.append((P, np.array([uv for _, uv, _ in tri], float) / 256.0, tex, baked, C))
    return out


def floor_xyz(sat):
    """the PS2 SAT's vertices (cSatHeader 0x80 of cSatFiles, or one file), N x 3"""
    files = [0]
    if sat[0] == 0x80:
        first = struct.unpack_from("<I", sat, 4)[0]
        files = [struct.unpack_from("<I", sat, 4 + 4 * i)[0] for i in range((first - 4) // 4)]
    return np.array([struct.unpack_from("<3f", sat, o + 0x14 + 12 * i) for o in files
                     for i in range(struct.unpack_from("<H", sat, o + 2)[0])])


def near_floor(F, pts):
    """per point: a SAT (walkable floor) vertex within FLOOR_XZ horizontally and FLOOR_DY vertically. Decals only on
    the ground: on roofs, branches and ledges they floated in the air where the surface draws another LOD or not at all
    (user, PSP 2026-12-20)"""
    grid = {}
    for x, y, z in F:
        grid.setdefault((int(x // FLOOR_XZ), int(z // FLOOR_XZ)), []).append(y)
    grid = {k: np.array(v) for k, v in grid.items()}
    out = np.zeros(len(pts), bool)
    for i, (x, y, z) in enumerate(pts):
        gx, gz = int(x // FLOOR_XZ), int(z // FLOOR_XZ)
        for dx in (-1, 0, 1):
            for dz in (-1, 0, 1):
                h = grid.get((gx + dx, gz + dz))
                if h is not None and (np.abs(h - y) <= FLOOR_DY).any():
                    out[i] = True
                    break
            if out[i]:
                break
    return out


def floor_xz(sat):
    """XZ of the PS2 SAT's vertices (cSatHeader 0x80 of cSatFiles, or one file)"""
    files = [0]
    if sat[0] == 0x80:
        first = struct.unpack_from("<I", sat, 4)[0]
        files = [struct.unpack_from("<I", sat, 4 + 4 * i)[0] for i in range((first - 4) // 4)]
    v = [struct.unpack_from("<3f", sat, o + 0x14 + 12 * i) for o in files for i in range(struct.unpack_from("<H", sat, o + 2)[0])]
    return np.array(v)[:, [0, 2]]


def bake(room, smd, smx, lit, tpl, sat, cam):
    """-> (receiver groups [(key, x0, z0, texel, idx (H x W uint8, 15 = unchanged), [world triangles 3 x 3])], stats)"""
    geo = geometry(smd, smx)
    suns, how = area_suns(lit, cam), "world light"
    if not any(L is not None for L, _ in suns):
        L, k = wall_sun(geo)
        if L is None:
            return [], {"skip": "no sun", "wall fit": round(k, 2)}
        suns, how = [(L, [])], "baked walls %.2f" % k
    floor = floor_xz(sat)
    tex = textures(tpl)
    rec, occ, down = [], [], 0
    for P, uv, t, baked, C in geo:
        n = np.cross(P[1] - P[0], P[2] - P[0])
        ln = np.linalg.norm(n)
        if ln < 1e-6:
            continue
        img = tex(t, baked)
        cut = img is not None and (img[..., 3] < ALPHA_CUT).any()
        down += n[1] / ln <= -UP
        if not cut and abs(n[1]) / ln >= UP:      # PS2 strips: ~1 / 3 of the ground in the other winding
            rec.append((P, None if C is None else C @ (77, 150, 29) / 256.0))
        else:
            occ.append((P, uv, img if cut else None))
    if rec:
        F = floor_xyz(sat)
        ok = near_floor(F, [P.mean(0) for P, _ in rec]) if len(F) else np.zeros(len(rec), bool)
        st_off = int((~ok).sum())
        rec = [r for r, k in zip(rec, ok) if k]
    if not rec or not occ:
        return [], {"skip": "no receivers / occluders"}
    by_sun = {}
    for P, lum in rec:
        by_sun.setdefault(0 if len(suns) == 1 else which_sun(suns, P.mean(0)), []).append((P, lum))
    out, st = [], {"receivers": len(rec), "off the floor": st_off, "facing down": int(down), "occluders": len(occ), "sun from": how, "suns": []}
    for si in sorted(by_sun):
        L = suns[si][0]
        if L is None:
            continue
        out += bake_sun(si, L, by_sun[si], occ, floor, st)
    st["decal tris"] = sum(len(g[5]) for g in out)
    st["shadow texels"] = int(sum((g[4] < 15).sum() for g in out))
    return out, st


def depth_map(L, rec, occ):
    """orthographic depth map along L over the receivers' light-space footprint: (U, V, u0, v0, nu, nv, dmap)"""
    U = np.cross(L, (0.0, 1.0, 0.0))
    U /= np.linalg.norm(U)
    V = np.cross(U, L)
    R = np.array([P for P, _ in rec])
    ru, rv = R @ U, R @ V
    u0, v0 = ru.min() - 2000.0, rv.min() - 2000.0
    nu, nv = int((ru.max() + 2000.0 - u0) / LMAP) + 1, int((rv.max() + 2000.0 - v0) / LMAP) + 1
    dmap = np.full((nv, nu), -np.inf, np.float32)
    for P, uv, img in occ:
        r = raster(np.stack([(P @ U - u0) / LMAP, (P @ V - v0) / LMAP], 1), 0, 0, nu, nv)
        if r is None:
            continue
        ix, iy, w = r
        d = w @ (P @ L)
        if img is not None:
            h, wd = img.shape[:2]
            st = w @ uv
            keep = img[np.floor(st[:, 1] * h).astype(int) % h, np.floor(st[:, 0] * wd).astype(int) % wd, 3] >= ALPHA_CUT
            ix, iy, d = ix[keep], iy[keep], d[keep]
        np.maximum.at(dmap, (iy, ix), d.astype(np.float32))
    return U, V, u0, v0, nu, nv, dmap


def cover(tris, dm, L):
    """a receiver cell's texture grid: (x0, z0, texel, owner (H x W, -1 = none), occlusion 0..1, baked brightness (nan:
    lit receiver or none), per-triangle raster)"""
    U, V, u0, v0, nu, nv, dmap = dm
    A = np.array([P for P, _ in tris])
    x0, z0 = A[..., 0].min(), A[..., 2].min()
    ts = max(TEXEL, max(A[..., 0].max() - x0, A[..., 2].max() - z0) / (MAXTEX - 4))
    x0, z0 = x0 - ts, z0 - ts
    W = 1 << max(5, int(math.ceil(math.log2((A[..., 0].max() - x0) / ts + 2))))
    H = 1 << max(3, int(math.ceil(math.log2((A[..., 2].max() - z0) / ts + 2))))
    ymap = np.full((H, W), -np.inf)
    owner = np.full((H, W), -1)
    lum = np.full((H, W), np.nan)
    rs = []
    for i, (P, lm) in enumerate(tris):
        r = raster(np.stack([(P[:, 0] - x0) / ts, (P[:, 2] - z0) / ts], 1), 0, 0, W, H)
        rs.append(r)
        if r is None:
            continue
        ix, iy, w = r
        y = w @ P[:, 1]
        top = y > ymap[iy, ix]
        ymap[iy[top], ix[top]] = y[top]
        owner[iy[top], ix[top]] = i
        lum[iy[top], ix[top]] = np.nan if lm is None else (w @ lm)[top]
    occl = np.zeros((H, W))
    iy, ix = np.nonzero(owner >= 0)
    p = np.stack([x0 + (ix + 0.5) * ts, ymap[iy, ix], z0 + (iy + 0.5) * ts], 1)
    gu, gv, d = (p @ U - u0) / LMAP, (p @ V - v0) / LMAP, p @ L
    o = np.zeros(len(p))
    for du in (-1, 0, 1):
        for dv in (-1, 0, 1):
            a = np.clip((gu + du).astype(int), 0, nu - 1)
            b = np.clip((gv + dv).astype(int), 0, nv - 1)
            o += dmap[b, a] > d + BIAS
    occl[iy, ix] = o / 9.0
    return x0, z0, ts, owner, occl, lum, rs


def bake_sun(si, L, rec, occ, floor, st):
    """the receiver cells of one sun: [(key, x0, z0, texel, idx, triangles)]"""
    dm = depth_map(L, rec, occ)
    cells = {}
    for P, lm in rec:
        c = P.mean(0)
        cells.setdefault((si, int(c[0] // CELL), int(c[2] // CELL)), []).append((P, lm))
    first = {}
    for key in sorted(cells):
        A = np.array([P for P, _ in cells[key]])
        lo, hi = A.min((0, 1))[[0, 2]], A.max((0, 1))[[0, 2]]
        gap = np.hypot(*(np.maximum(np.maximum(lo - floor, floor - hi), 0).T))
        if (gap < NEAR_FLOOR).any():
            first[key] = cover(cells[key], dm, L)
    if not first:
        return []
    # ref: the baked brightness of sunlit ground; the share of the ground the sun reaches
    seen = np.concatenate([c[4][c[3] >= 0].ravel() for c in first.values()])
    lums = np.concatenate([c[5][(c[3] >= 0) & (c[4] == 0)].ravel() for c in first.values()])
    lums = lums[~np.isnan(lums)]
    ref = float(np.percentile(lums, REF_PCT)) if len(lums) else None
    share = float((seen == 0).mean())
    st["suns"].append({"sun": np.round(L, 3).tolist(), "receivers": len(rec), "sunlit": round(share, 3),
                       "ref": None if ref is None else round(ref, 1)})
    if share < SEEN or (ref is not None and ref < REF_MIN):
        return []

    def factor(occl, lum):
        fs = np.full(occl.shape, 1.0 - STRENGTH)
        if ref is not None:
            k = ~np.isnan(lum)
            fs[k] = np.clip(ref * (1.0 - STRENGTH) / np.maximum(lum[k], 1.0), 1.0 - STRENGTH, 1.0)
        return np.clip(np.rint((1.0 - occl * (1.0 - fs)) * 15), 0, 15).astype(np.uint8)

    out = []
    for key, (x0, z0, ts, owner, occl, lum, rs) in first.items():
        idx = factor(occl, lum)
        tris = cells[key]
        keep = [tris[i] for i, r in enumerate(rs)
                if r is not None and (owner[r[1], r[0]] == i).mean() >= 0.5 and (idx[r[1], r[0]] < 15).any()]
        if not keep:
            continue
        x0, z0, ts, owner, occl, lum, _ = cover(keep, dm, L)
        out.append((key, x0, z0, ts, factor(occl, lum), [P for P, _ in keep]))
    return out


def room_parts(room):
    import ps2body
    p = bytes(ps2swap.afs().get(room + ".dat"))
    n, rel, ents = ps2swap.parse_body(p, False)
    get = lambda tag: ps2swap.entry_bytes(p, ents, rel, [k for k, (t, o) in enumerate(ents) if t == tag][0])
    smd = get("SMD")
    tt = ps2body.table(smd, struct.unpack_from("<I", smd, 8)[0], len(smd))
    return smd, get("SMX"), get("LIT"), bytes(smd[tt[0]:]) if tt else b"", get("SAT"), get("CAM")   # r313 / r314: no TPL table


def result(room):
    if room not in _CACHE:
        _CACHE[room] = bake(room, *room_parts(room))
    return _CACHE[room]


def decals(room):
    """-> [(WorkNo, world position, scale, meshbin.Mesh, [(w, h, img, pal, idx)] textures)]: the cells as parts of as
    few models as MAXPARTS allows (each model instance costs CPU a frame; parts are culled by their boxes)"""
    groups, _ = result(room)
    order = sorted(groups, key=lambda g: (g[0][1] // 4, g[0][2] // 4, g[0][1], g[0][2], g[0][0]))
    blocks = {i: [g[1:] for g in order[i:i + MAXPARTS]] for i in range(0, len(order), MAXPARTS)}
    pal = [[round(i * 255 / 15)] * 3 + [255] for i in range(16)]
    smd, smx = room_parts(room)[:2]
    used = {w[3] for w in works(smd)} | {smx[0x10 + 0x90 * k] for k in range(smx[1])}
    base = max([WORKNO - 1] + [u for u in used if u < 0xFA]) + 1   # smxInit matches ModelNo == WorkNo: unused ones
    out = []
    for bi, key in enumerate(sorted(blocks)):
        cells = blocks[key]
        pts = np.concatenate([np.array(k).reshape(-1, 3) for _, _, _, _, k in cells])
        org = (pts.min(0) + pts.max(0)) / 2
        shift = 2
        scale = float(2 ** math.ceil(math.log2(max(1.0, np.abs(pts - org).max() * (1 << shift) / 32000.0))))
        vtx, tex, parts, texs = {}, {}, [], []
        for gi, (x0, z0, ts, idx, tris) in enumerate(cells):
            H, W = idx.shape
            texs.append((W, H, [pal[v] for v in idx.ravel()], pal, [int(v) for v in idx.ravel()]))
            verts = []
            for P in tris:
                for q in P:
                    raw = tuple(int(round(c)) for c in (q + (0.0, LIFT, 0.0) - org) / scale * (1 << shift))
                    st = (int(round((q[0] - x0) / (ts * W) * 256)), int(round((q[2] - z0) / (ts * H) * 256)))
                    verts.append((vtx.setdefault(raw + (0,), len(vtx)), 0, 0, tex.setdefault(st, len(tex))))
            part = meshbin.Part(0, gi, 0xFF, 0xFF, 0xFF, (0, 0, 0), 0, 0, 0, 0, 0xFF, len(tris), 0,
                                [meshbin.Prim(meshbin.OP_TRIANGLES, verts)])
            part.size = (part.stream_len() + 31) & ~31
            parts.append(part)
        inv = lambda d: [k for k, _ in sorted(d.items(), key=lambda kv: kv[1])]
        m = meshbin.Mesh(version=meshbin.VERSION_NEW, flags=meshbin.FLAG_NRM_S8 | ps2swap.FLAG_PS2_BAKED | meshbin.FLAG_TEX_S16_CLR,
                         shift=shift, n_tex=len(texs), weight_palette_num=1, weight_ext_num=0, x8=0x50,
                         heads=[meshbin.Head(0, 0xFF, 0, 0, (0.0, 0.0, 0.0))], vtx=inv(vtx), nrm=[(0, 127, 0, 0)],
                         clr=[0x808080FF], tex=inv(tex), weights=[meshbin.Weight((0, 0, 0), 1, (100, 0, 0, 0))], parts=parts,
                         blend_table=[], flip_table=None, shapes=None, fill=meshbin.FILL)
        out.append((base + bi, org, scale, m, texs))
    if base + len(out) > 0xFA:
        print("shadowbake: %s: %d of %d decal blocks dropped (WorkNo past 0xF9)" % (room, base + len(out) - 0xFA, len(out)))
        out = out[:0xFA - base]
    return out


def smx_add(room, smx):
    """the PS2 SMX with the decal's record: ModelNo WORKNO, OtType 1 (after the scenery), no lights, flag 0x40 (z test
    without write), colour white with blend 5 (multiply)"""
    ds = decals(room)
    if not ds:
        return smx
    n = smx[1]
    recs = bytearray()
    for wno, *_ in ds:
        rec = bytearray(0x90)
        rec[0:4] = bytes((wno, 0, 1, 0))
        struct.pack_into("<II", rec, 4, 0, 0x40)
        rec[0xC:0x10] = bytes((0xFF, 0xFF, 0xFF, 5))
        recs += rec
    if n + len(ds) > 0xFF:
        raise ValueError("%s: SMX records past 255" % room)
    out = bytearray(smx[:0x10 + 0x90 * n]) + recs + bytearray(smx[0x10 + 0x90 * n:])
    out[1] = n + len(ds)
    return bytes(out)


if __name__ == "__main__":
    import time
    room = sys.argv[1]
    t = time.time()
    groups, st = result(room)
    print(room, st, "%.1f s" % (time.time() - t))
    print("textures %d, %d KB at 4 bpp, %d models" % (len(groups), sum(g[4].size for g in groups) // 2048, len(decals(room))))
    for _, x0, z0, ts, idx, tris in groups[:6]:
        print("  cell x %.0f z %.0f texel %.0f %dx%d tris %d shadow %.0f%%" % (x0, z0, ts, idx.shape[1], idx.shape[0], len(tris), 100 * (idx < 15).mean()))
    if len(sys.argv) > 2:
        import zlib
        # the cells side by side, 1 px a texel (north up), for a look
        Hm = max(g[4].shape[0] for g in groups)
        sheet = np.full((Hm, sum(g[4].shape[1] + 4 for g in groups)), 255, np.uint8)
        x = 0
        for *_, i, _ in groups:
            sheet[:i.shape[0], x:x + i.shape[1]] = (i * 17)[::-1]
            x += i.shape[1] + 4
        raw = b"".join(b"\0" + bytes(r) for r in sheet)
        ch = lambda t, d: struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)
        open(sys.argv[2], "wb").write(b"\x89PNG\r\n\x1a\n" + ch(b"IHDR", struct.pack(">IIBBBBB", sheet.shape[1], sheet.shape[0], 8, 0, 0, 0, 0))
                                      + ch(b"IDAT", zlib.compress(raw, 6)) + ch(b"IEND", b""))

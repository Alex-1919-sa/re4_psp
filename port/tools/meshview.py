#!/usr/bin/env python3
"""Triangle-budget study (2026-11-13): export the biggest models of some disc files at several reduction levels, for
port/tools/meshview.html (a local three.js viewer: pick a model, drag the level, wireframe on / off).

usage: meshview.py IMAGE.gcm GLOB [GLOB...]   ->  build/meshview/data.json + index.html; then
       python3 -m http.server 8765 -d build/meshview   and open http://localhost:8765

Levels are error tolerances (model units, ~mm): collapse while the shape moves less than that. Two reducer modes per level: careful (the converter's: seams and open edges only slide along themselves, parts under
50 triangles kept) and loose (open edges free, parts down to 8 triangles reduced) and round (loose, the tolerance at most 4 % of each part's
diagonal, so small round things keep their shape). loose and round merge vertices that differ only by normal or colour
(hard shading edges, baked lighting): only texture seams stay seams. free: round, and texture seams
may move too (the texture smears there; not visible here). Pieces smaller than about half the tolerance vanish (grass
cards, straw). Models are shown in their own space,
vertex colours only (no textures), so stretched texture seams do not show."""
import json
import os
import shutil
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import gemodel  # noqa: E402
import texconv  # noqa: E402
import zlib  # noqa: E402
import hybrid  # noqa: E402
import numpy as np  # noqa: E402
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))

LEVELS = [0, 25, 50, 100, 200, 400, 800, 1600]           # tolerance in model units (~mm): gemodel._decimate tol
ROUND = 0.04                                     # "round" mode: tolerance at most 4 % of the part's diagonal
TOP = int(os.environ.get("MESHVIEW_TOP", "40"))                                        # models per run, biggest first
OUT = os.path.join(HERE, "..", "..", "build", "meshview")
models = []
TEXPRE = ""             # lod_export.py: texture name prefix of one of its parallel parts
HDR = []                                         # (file, model no, part no, 0x20-byte part header) for hairstudy.py
WORKS = {}                                       # (id(data), model offset) -> (big-endian copy of the room file, its TPL offset)
TPLS = {}                                        # disc file -> [(TPL offset, texture count, big-endian copy of it)]
TEXPNG = {}
WRAP = {}                                        # texture key -> GX wrap (s, t)
PSP = os.environ.get("MESHVIEW_PSP", "1") == "1"   # textures as the PSP samples them (CMPR -> 16-colour T4)
LOD = os.environ.get("MESHVIEW_LOD") == "1"     # far-list study: original | old grid list (_lod) | quadric (_far), side by side
HYBRID = os.environ.get("MESHVIEW_HYBRID", "1") == "1"   # LOD view: the hybrid far level (hybrid.py: trunk mesh + crown billboard)
TEXRGBA = {}                                     # png name -> (w, h, rgba bytes), for the baking
BAKE = [int(x) for x in os.environ.get("MESHVIEW_BAKE", "50,100").split(",")]   # baked levels (tolerance, model units): near / far (user, 2026-11-13)
BAKE_SIZE = 256
TURN = float(os.environ["MESHVIEW_TURN"]) if os.environ.get("MESHVIEW_TURN") else None   # optional face-turn limit (cos); off: the max-distance error keeps curves (a turn rule kept corrugated roofs)
FOLIAGE_ALPHA, FOLIAGE_TOL = 0.15, 400           # a part whose texture is >= 15 % cut out (leaves, grass): 400 mm, no curve rule


def cards(pid, idx):
    """many tiny separate pieces (grass, straw, leaf cards): >= 20 pieces, median <= 4 triangles"""
    par = list(range(max(pid) + 1))
    def f(x):
        while par[x] != x:
            par[x] = par[par[x]]; x = par[x]
        return x
    for t in range(0, len(idx) - 2, 3):
        a, b, c = f(pid[idx[t]]), f(pid[idx[t + 1]]), f(pid[idx[t + 2]])
        par[a] = b; par[f(b)] = f(c)
    n = {}
    for t in range(0, len(idx) - 2, 3):
        r = f(pid[idx[t]]); n[r] = n.get(r, 0) + 1
    v = sorted(n.values())
    return len(v) >= 20 and v[len(v) // 2] <= 4


def foliage(name, pid=None, idx=None):
    if pid is not None and cards(pid, idx):
        return True
    if not name or name not in TEXRGBA:
        return False
    w, h, b = TEXRGBA[name]
    return sum(1 for i in range(3, len(b), 4 * 7) if b[i] < 128) >= FOLIAGE_ALPHA * len(range(3, len(b), 4 * 7))                                      # (id(copy), TPL offset, texture id) -> png file name or None


from conv import be16, be32  # noqa: E402


def smd_hook(orig):
    """conv.smd: note which TPL each room model is drawn with (cSmdWork bin id / tpl id), before conv swaps it"""
    def f(d, base, size):
        flag, n = d[base + 1], be16(d, base + 2)
        bt, tt = be32(d, base + 4), be32(d, base + 8)
        w = base + 0x10
        if flag & 1:
            w += 4 + 4 * be32(d, w)
        snap = bytes(d)
        for k in range(n):
            e = w + 0x48 * k
            bid, tid = d[e + 0x24], d[e + 0x25]
            if bid == 0xFF or tid == 0xFF or not bt or not tt:
                continue
            bo, to = be32(d, base + bt + 4 * bid), be32(d, base + tt + 4 * tid)
            if bo and to and bo < size and to < size:
                WORKS.setdefault((gemodel.FILE, base + bt + bo), (snap, base + tt + to))
        return orig(d, base, size)
    return f


def tpl_hook(orig):
    """conv TPL entries: keep a big-endian copy, for models without a room work (fallback by texture count)"""
    def f(d, base, size):
        try:
            TPLS.setdefault(gemodel.FILE, []).append((base, be32(d, base + 4), bytes(d[base:base + size])))
        except IndexError:
            pass
        return orig(d, base, size)
    return f


def png(path, w, h, rgba):
    raw = b"".join(b"\0" + bytes(rgba[y * w * 4:(y + 1) * w * 4]) for y in range(h))
    ch = lambda t, b: struct.pack(">I", len(b)) + t + b + struct.pack(">I", zlib.crc32(t + b) & 0xFFFFFFFF)
    open(path, "wb").write(b"\x89PNG\r\n\x1a\n" + ch(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)) + ch(b"IDAT", zlib.compress(raw, 6)) + ch(b"IEND", b""))


def texture(snap, tb, tid):
    """TPL texture `tid` level 0 (big-endian GX) -> build/meshview/tex/N.png; None when it cannot be decoded"""
    key = (id(snap), tb, tid)
    if key in TEXPNG:
        return TEXPNG[key]
    TEXPNG[key] = None
    try:
        count, desc = be32(snap, tb + 4), be32(snap, tb + 8)
        if tid >= count:
            return None
        th, chd = be32(snap, tb + desc + 8 * tid), be32(snap, tb + desc + 8 * tid + 4)
        o = tb + th
        h, w, fmt, data = be16(snap, o), be16(snap, o + 2), be32(snap, o + 4), be32(snap, o + 8)
        if fmt not in texconv.TILE:
            return None
        pw, ph, bpp = texconv.level_dims(w, h, fmt)
        src = snap[tb + data:tb + data + pw * ph * bpp // 8]
        WRAP[key] = (be32(snap, o + 0x0C), be32(snap, o + 0x10))   # GX wrap s / t: 0 clamp, 1 repeat, 2 mirror
        if fmt == 14:
            px = texconv._cmpr_rgba(src, pw, ph)
            if PSP and not (w & (w - 1) or h & (h - 1) or w < 32 or h < 8):   # what the PSP samples: texconv.cmpr_t4's 16 colours
                from quant import quantize
                pal, ix = quantize([list(px[y * pw + x]) for y in range(h) for x in range(w)], 16)
                px = [tuple(pal[ix[y * w + x]]) if x < w and y < h else (0, 0, 0, 0) for y in range(ph) for x in range(pw)]
        else:
            v = texconv._gx_texels(src, pw, ph, fmt)
            pal = []
            if fmt in (8, 9):
                c = tb + chd
                cn, cf, cd = be16(snap, c), be32(snap, c + 4), be32(snap, c + 8)
                pal = [be16(snap, tb + cd + 2 * i) for i in range(cn)]
                fmt = {0: 3, 1: 4, 2: 5}.get(cf, 5)
                v = [pal[x] if x < len(pal) else 0 for x in v]
            def rgba(x):
                if fmt == 0: return (x * 17,) * 3 + (255,)
                if fmt == 1: return (x,) * 3 + (255,)
                if fmt == 2: return ((x & 15) * 17,) * 3 + ((x >> 4) * 17,)
                if fmt == 3: return (x & 255,) * 3 + (x >> 8,)
                if fmt == 4: return texconv._rgb565(x) + (255,)
                if fmt == 5:
                    if x & 0x8000: return ((x >> 10 & 31) * 255 // 31, (x >> 5 & 31) * 255 // 31, (x & 31) * 255 // 31, 255)
                    return ((x >> 8 & 15) * 17, (x >> 4 & 15) * 17, (x & 15) * 17, (x >> 12 & 7) * 255 // 7)
                if fmt == 6: return (x >> 16 & 255, x >> 8 & 255, x & 255, x >> 24 & 255)
                return (255, 0, 255, 255)
            px = [rgba(x) for x in v]
        flat = bytearray()
        for y in range(h):
            for x in range(w):
                flat += bytes(px[y * pw + x][:4])
        os.makedirs(os.path.join(OUT, "tex"), exist_ok=True)
        name = "tex/%s%d.png" % (TEXPRE, len([k for k in TEXPNG if TEXPNG[k]]))
        png(os.path.join(OUT, name), w, h, flat)
        TEXRGBA[name] = (w, h, bytes(flat))
        TEXPNG[key] = name
    except Exception as ex:                      # a texture the viewer cannot show is not worth stopping for
        print("meshview: texture %d: %s" % (tid, ex))
    return TEXPNG[key]


def grab(d, base, size):
    """gemodel.model hook: decode every part of this model (positions, colours, triangles)"""
    rd = lambda o: struct.unpack_from("<I", d, base + o)[0]
    pclr, ptex, ndl, pparts, flags = rd(0x0C), rd(0x10), struct.unpack_from("<H", d, base + 0x1A)[0], rd(0x1C), rd(0x20)
    shift, vtxo, nvtx = d[base + 0x28], rd(0x30), struct.unpack_from("<H", d, base + 0x38)[0]
    if not pparts or not vtxo or not ptex or not nvtx:
        return
    col = bool(flags & 0x80000000) and pclr
    vtx = bytes(d[base + vtxo:base + vtxo + nvtx * 8])
    tex = bytes(d[base + ptex:base + size])
    clr = bytes(d[base + pclr:base + size]) if col else b""
    s16 = bool(flags & 0x80000000)
    work = (gemodel.FILE, base, rd(0x24))         # resolved in export(): conv may reach the TPL after the model
    parts, p = [], pparts
    for _ in range(ndl):
        if p + 0x20 > size:
            break
        n = struct.unpack_from("<I", d, base + p + 0x18)[0]
        dl = bytes(d[base + p + 0x20:base + p + 0x20 + n])
        r = gemodel.build(dl, col, shift, vtx, tex, clr, bool(flags & 0x80000000), 1e9, keep=-2) if len(dl) == n and n >= 8 else None
        if r:
            tid = d[base + p + 0x0C]
            HDR.append((gemodel.FILE, len(models), len(parts), bytes(d[base + p:base + p + 0x20])))
            parts.append(r + (tid,))
        p += 0x20 + ((n + 31) & ~31)
    tris = sum(len(i) // 3 for _, i, _t in parts)
    if tris:
        models.append((gemodel.FILE, len([m for m in models if m[0] == gemodel.FILE]), tris, shift, vtx, clr, parts, tex, s16, work,
                       gemodel.fnv(tex[:4], gemodel.fnv(vtx[:min(4, nvtx) * 8]))))


def billboard(k2, blob=None, tag="bb"):
    """the model's baked billboards (bbbake.py build/billboards/K2.bin, the blob gx/model_renderer.inl draws far away) for the LOD view:
    the atlas as a PNG, per view its direction (model frame) and quad (u, v, x, y, z x 4, model mm); None without one.
    blob: a blob in memory instead (hybrid.py's crown), its PNG named TAG_K2"""
    path = os.path.join(HERE, "..", "..", "build", "billboards", "%08x.bin" % k2)
    if blob is None and not os.path.isfile(path):
        return None
    b = blob if blob is not None else open(path, "rb").read()
    magic, n, w, h = struct.unpack_from("<IHHH", b)
    if magic != 0x31444242:
        return None
    dirs = struct.unpack_from("<%df" % (3 * n), b, 32)
    vo = 32 + ((12 * n + 15) & ~15)
    quads = struct.unpack_from("<%df" % (20 * n), b, vo)
    co = vo + 80 * n
    pal = [b[co + 4 * i:co + 4 * i + 4] for i in range(16)]
    tx = b[co + 64:co + 64 + w * h // 2]
    flat = bytearray()
    for i in range(w * h):
        flat += pal[tx[i >> 1] >> (4 * (i & 1)) & 15]
    os.makedirs(os.path.join(OUT, "bb"), exist_ok=True)
    name = "bb/%s%08x.png" % ("" if tag == "bb" else tag + "_", k2)
    png(os.path.join(OUT, name), w, h, flat)
    return {"tex": name, "dir": [round(x, 4) for x in dirs], "quad": [round(x, 4) for x in quads], "size": struct.unpack_from("<f", b, 12)[0],
            "c": list(struct.unpack_from("<3f", b, 16))}


def export(m):
    f, no, tris, shift, vtx, clr, parts, tex, s16, (wf, wb, ntex), k2 = m
    src = WORKS.get((wf, wb))
    if not src:                                  # no room work: the file's TPL with as many textures, nearest
        c = [(abs(o - wb), o, snap) for o, n, snap in TPLS.get(wf, ()) if n == ntex]
        src = (min(c)[2], 0) if c else None
    names = [texture(src[0], src[1], tid) if src else None for _a, _b, tid in parts]
    s = 1.0 / (1 << shift)
    pos, rgb, uv, out = [], [], [], {"careful": [], "loose": [], "round": [], "free": []}
    base = []
    for triples, idx, _t in parts:               # one vertex array for the model
        base.append(len(pos) // 3)
        for ip, ic, it, inn in triples:
            x, y, z = struct.unpack_from("<hhh", vtx, ip * 8)
            pos += [round(x * s, 2), round(y * s, 2), round(z * s, 2)]
            rgb += list(clr[ic * 4:ic * 4 + 3]) if clr and ic * 4 + 4 <= len(clr) else [200, 200, 200]
            if it * 4 + 4 <= len(tex):              # s16 frac 8, or u16 frac 15 (gx.c tex_scale_offset)
                a, b = struct.unpack_from("<hh" if s16 else "<HH", tex, it * 4)
                uv += [round(a / (256.0 if s16 else 32768.0), 4), round(b / (256.0 if s16 else 32768.0), 4)]
            else:
                uv += [0, 0]
    if not any(rgb):                             # no vertex colour (lit through the material colour in the game): plain white
        rgb = [255] * len(rgb)
    lod = [[], [], [], [], []]                   # per part (4: hybrid far mesh)
    room, hmodel, hthin = f.split("/")[-1].split(".")[0], None, []
    mj = os.path.join(ROOT, "build", "lod_ps2", "meshes", "%s_%d.json" % (room, no))
    vp = os.path.join(ROOT, "build", "viewpaths", room + ".json")
    if LOD and HYBRID and os.path.isfile(mj) and os.path.isfile(vp):
        hg = json.load(open(vp))["models"].get("%s_%d" % (room, no))
        hmodel = json.load(open(mj)) if hg and hg["views"] else None
        if hmodel is not None and [len(p["idx"]) for p in hmodel["parts"]] != [len(i) for _t, i, _x in parts]:
            hmodel = None                        # not the same triangles: no hybrid, as gemodel.build: an empty far list = the part draws its full list far too
    for (triples, idx, _t), b in zip(parts, base):
        pp = [struct.unpack_from("<hhh", vtx, t[0] * 8) for t in triples]
        bmin = [min(q[k] for q in pp) for k in range(3)]
        bmax = [max(q[k] for q in pp) for k in range(3)]
        # as gemodel.build: near = BASE_KEEP of the original, far / far2 = gated shares of the original taken from near
        bone = [struct.unpack_from("<h", vtx, t[0] * 8 + 6)[0] for t in triples]
        weld = {}
        near = gemodel._decimate(list(idx), pp, [weld.setdefault((pp[v], bone[v]), len(weld)) for v in range(len(pp))], bone, gemodel.BASE_KEEP,
                                 hmax=gemodel.LOD_ERR_PX * gemodel.NEAR_DIST / gemodel.LOD_PX_PER_UNIT * (1 << shift))
        rel = 1.0 / gemodel.BASE_KEEP
        fk = min(1.0, gemodel.LOD_KEEP * rel)
        new = gemodel._far_gated(near, pp, vtx, triples, fk, gemodel.LOD_MIN_TRIS, 1 << shift, gemodel.LOD_DIST)
        far2 = gemodel._far_gated(near, pp, vtx, triples, min(1.0, gemodel.LOD2_KEEP * rel), 8, 1 << shift, gemodel.LOD2_DIST, small=True, cap=fk) or new or near
        new = new or near
        hyb = idx
        if hmodel is not None:                   # hybrid.py: thick parts as mesh (decimated to 2 px at 8 m), thin ones -> crown billboard
            P = np.array(pp, dtype=np.float64) / (1 << shift)
            thin = hybrid.thin_mask(P, idx, gemodel.LOD_DIST)
            hthin.append(thin)
            T = np.array(idx, dtype=np.int64).reshape(-1, 3)[~thin].reshape(-1).tolist()
            hyb = gemodel._decimate(T, pp, [weld.setdefault((pp[v], bone[v]), len(weld)) for v in range(len(pp))], bone, 0.01, dmin=8,
                                    hmax=gemodel.LOD_ERR_PX * gemodel.LOD_DIST / gemodel.LOD_PX_PER_UNIT * (1 << shift)) if T else []
        for k, r in enumerate((idx, near, new, far2, hyb)):
            lod[k].append([v + b for v in r])
    wraps = [WRAP.get((id(src[0]), src[1], tid), (1, 1)) if src else (1, 1) for _a, _b, tid in parts]
    hyb_bb = None
    if hmodel is not None and any(t.any() for t in hthin):
        blob = hybrid.crown(hmodel, hthin, hg["views"], hg["size_mm"], hg["centre"])
        hyb_bb = billboard(k2, blob, "crown") if blob else None
    if LOD:
        return {"baked": [], "name": "%s #%d" % (f, no), "tris": tris, "pos": pos, "rgb": rgb, "uv": uv, "tex": names, "wrap": wraps,
                "levels": [0], "idx": {"careful": [lod[0]], "loose": [lod[0]], "round": [lod[0]], "free": [lod[0]]}, "lod": lod,
                "bb": billboard(k2), "hyb": hyb_bb}
    for mode in out:
        for k in LEVELS:
            ix = []
            for (triples, idx, _t), b, nm in zip(parts, base, names):
                pp = [struct.unpack_from("<hhh", vtx, t[0] * 8) for t in triples]
                bone = [struct.unpack_from("<h", vtx, t[0] * 8 + 6)[0] for t in triples]
                weld = {}
                pid = [weld.setdefault((pp[v], bone[v]), len(weld)) for v in range(len(pp))]
                ii = idx
                if mode != "careful":                # one vertex per (position, texcoord): normal / colour differences are not seams
                    first = {}
                    ii = [first.setdefault((triples[v][0], triples[v][2]), v) for v in idx]
                t = k * (1 << shift)
                shaped = mode in ("round", "free")
                leafy = shaped and foliage(nm, pid, idx)
                if leafy:
                    t = max(t, FOLIAGE_TOL * (1 << shift))
                elif shaped:                         # small parts keep their shape: at most ROUND of the part's diagonal
                    t = min(t, ROUND * sum((max(q[i] for q in pp) - min(q[i] for q in pp)) ** 2 for i in range(3)) ** .5)
                r = idx if not k else gemodel._decimate(list(ii), pp, pid, bone, 0, loose=(mode != "careful"), tol=t, free=(mode == "free"),
                                                        sym=shaped, turn=TURN if shaped and not leafy else None)
                ix.append([v + b for v in r])
            out[mode].append(ix)
    baked = bake_model(f, no, shift, vtx, clr, tex, s16, parts, names)
    return {"baked": baked, "name": "%s #%d" % (f, no), "tris": tris, "pos": pos, "rgb": rgb, "uv": uv, "tex": names, "wrap": wraps, "levels": LEVELS, "idx": out, "lod": lod}


def bake_model(f, no, shift, vtx, clr, tex, s16, parts, names):
    """free reduction (one vertex per position: the new texture replaces the UVs) + a baked texture, per BAKE level"""
    import numpy as np
    import bake
    sc = 1.0 / (1 << shift)
    orig, red_parts = [], []
    for (triples, idx, _t), name in zip(parts, names):
        OP = np.array([struct.unpack_from("<hhh", vtx, t[0] * 8) for t in triples], float) * sc
        OUV = np.array([[a / (256.0 if s16 else 32768.0) for a in struct.unpack_from("<hh" if s16 else "<HH", tex, t[2] * 4)]
                        if t[2] * 4 + 4 <= len(tex) else [0.0, 0.0] for t in triples])
        OC = np.array([list(clr[t[1] * 4:t[1] * 4 + 3]) if clr and t[1] * 4 + 4 <= len(clr) else [255, 255, 255] for t in triples], float)
        img = None
        if name and name in TEXRGBA:
            w, h, b = TEXRGBA[name]
            img = np.frombuffer(b, np.uint8).reshape(h, w, 4)
        orig.append((OP, OUV, OC, np.array(idx, int).reshape(-1, 3), img))
        red_parts.append((triples, idx, name))
    out = []
    for tol in BAKE:
        P, T = [], []
        for triples, idx, name in red_parts:
            pp = [struct.unpack_from("<hhh", vtx, t[0] * 8) for t in triples]
            bone = [struct.unpack_from("<h", vtx, t[0] * 8 + 6)[0] for t in triples]
            weld = {}
            pid = [weld.setdefault((pp[v], bone[v]), len(weld)) for v in range(len(pp))]
            first = {}
            ii = [first.setdefault(pid[v], v) for v in idx]   # one vertex per position: no seams at all
            leafy = foliage(name, pid, idx)
            t = tol * (1 << shift)
            if leafy:
                t = max(t, FOLIAGE_TOL * (1 << shift))
            else:
                t = min(t, ROUND * sum((max(q[i] for q in pp) - min(q[i] for q in pp)) ** 2 for i in range(3)) ** .5)
            r = gemodel._decimate(list(ii), pp, pid, bone, 0, loose=True, tol=t, sym=True, turn=None if leafy else TURN)
            used = sorted(set(r))
            loc = {v: len(P) + i for i, v in enumerate(used)}
            P += [[c * sc for c in pp[v]] for v in used]
            T += [loc[v] for v in r]
        if not T:
            continue
        pos, uv, ix, img = bake.bake(np.array(P), np.array(T).reshape(-1, 3), orig, BAKE_SIZE)
        os.makedirs(os.path.join(OUT, "bake"), exist_ok=True)
        name = "bake/%s_%d_%d.png" % (f.replace("/", "_"), no, tol)
        png(os.path.join(OUT, name), BAKE_SIZE, BAKE_SIZE, img.tobytes())
        out.append({"level": tol, "pos": [round(float(x), 2) for x in pos.ravel()], "uv": [round(float(x), 5) for x in uv.ravel()],
                    "idx": [int(x) for x in ix], "tex": name})
    return out


def main():
    img, globs = sys.argv[1], sys.argv[2:]
    tmp = os.path.join(OUT, "conv_tmp")
    gemodel.model = grab
    import conv
    conv.ENTRY["SMD"] = smd_hook(conv.ENTRY["SMD"])
    conv.ENTRY["TPL"] = tpl_hook(conv.ENTRY["TPL"])
    shutil.rmtree(os.path.join(OUT, "tex"), ignore_errors=True)
    shutil.rmtree(os.path.join(OUT, "bake"), ignore_errors=True)
    shutil.rmtree(os.path.join(OUT, "bb"), ignore_errors=True)
    for g in globs:
        sys.argv = ["conv.py", img, "--out", tmp, "--only", g]
        try:
            conv.main()
        except SystemExit:
            pass
    shutil.rmtree(tmp, ignore_errors=True)
    models.sort(key=lambda m: -m[2])
    if os.environ.get("MESHVIEW_ONLY"):          # one model by its viewer name, e.g. "st1/r101.das #38"
        models[:] = [m for m in models if "%s #%d" % (m[0], m[1]) == os.environ["MESHVIEW_ONLY"]]
    data = []
    for m in models[:TOP]:
        data.append(export(m))
        if LOD:
            print("meshview: %-24s %6d tris -> near %d | far %d | far2 %d" % (data[-1]["name"], m[2], *(sum(len(i) for i in data[-1]["lod"][k]) // 3 for k in (1, 2, 3))))
            continue
        print("meshview: %-24s %6d tris -> careful %s | loose %s" % (data[-1]["name"], m[2],
              " ".join(str(sum(len(j) for j in i) // 3) for i in data[-1]["idx"]["careful"]), " ".join(str(sum(len(j) for j in i) // 3) for i in data[-1]["idx"]["loose"])) + " | round " + " ".join(str(sum(len(j) for j in i) // 3) for i in data[-1]["idx"]["round"]) + " | free " + " ".join(str(sum(len(j) for j in i) // 3) for i in data[-1]["idx"]["free"]) + " | baked " + " ".join("%d:%d" % (b["level"], len(b["idx"]) // 3) for b in data[-1]["baked"]))
    os.makedirs(OUT, exist_ok=True)
    json.dump(data, open(os.path.join(OUT, "data.json"), "w"), separators=(",", ":"))
    shutil.copy(os.path.join(HERE, "meshview.html"), os.path.join(OUT, "index.html"))
    print("meshview: %d models -> %s" % (len(data), OUT))


if __name__ == "__main__":
    main()

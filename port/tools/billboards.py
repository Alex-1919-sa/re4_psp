"""Billboard baker: one camera-facing quad per view direction a model is seen from, each with its own baked view
(used by bbbake.py, hybrid.py; png_rgba also by pvs.py). From the LOD tool, which is no longer needed to build.

build(model, views) -> ({"views", "parts", ...}, atlas (h, w, 4) uint8). model: a mesh JSON of lod_export.py. A view is the
direction FROM the model TO the camera in model coordinates (y up): [azimuth, elevation] in degrees (azimuth around y
from +x towards +z) or [x, y, z] of any length. Directions closer than merge_deg share one billboard."""
import os
import struct
import zlib

import numpy as np

SUPER = 2                 # bake at this many subpixels per texel edge
MAX_VIEWS = 4096          # views per request
MAX_BILLBOARDS = 256      # billboards per model after merging
CHECK_PX = 50             # each billboard is compared with the original at this size


def png_rgba(path, cache={}):
    """8-bit RGBA / RGB non-interlaced PNG (what tex/*.png are) -> (w, h, bytes RGBA)"""
    if path in cache:
        return cache[path]
    d = open(path, "rb").read()
    o, idat, w = 8, b"", 0
    while o < len(d):
        n, t = struct.unpack(">I4s", d[o:o + 8])
        if t == b"IHDR":
            w, h, depth, ct = struct.unpack(">IIBB", d[o + 8:o + 18])
        elif t == b"IDAT":
            idat += d[o + 8:o + 8 + n]
        o += 12 + n
    bpp = 4 if ct == 6 else 3
    raw, stride = zlib.decompress(idat), w * bpp
    out, prev = bytearray(), bytearray(stride)
    for y in range(h):
        f, row = raw[y * (stride + 1)], bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        for i in range(stride):
            a = row[i - bpp] if i >= bpp else 0
            b, c = prev[i], prev[i - bpp] if i >= bpp else 0
            if f == 1: row[i] = (row[i] + a) & 255
            elif f == 2: row[i] = (row[i] + b) & 255
            elif f == 3: row[i] = (row[i] + (a + b) // 2) & 255
            elif f == 4:
                p = a + b - c; pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                row[i] = (row[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        out += row if bpp == 4 else b"".join(bytes(row[i:i + 3]) + b"\xff" for i in range(0, stride, 3))
        prev = row
    cache[path] = (w, h, bytes(out))
    return cache[path]


def _wrap(t, mode):
    if mode == 0:
        return np.clip(t, 0, 1 - 1e-9)
    if mode == 2:
        t = np.mod(t, 2.0)
        return np.clip(np.where(t > 1, 2 - t, t), 0, 1 - 1e-9)
    return np.mod(t, 1.0)


def surface_points(model, step, textures, tex_root):
    """dense samples of the model's surface: (positions, colours 0..255, normals, part index, triangle index).
    Colour = texel, times the vertex colour when the part has one (all zero = unlit: texel only). Texels under alpha
    128 are skipped."""
    pos, col, nrm, part_of, tri_of = [], [], [], [], []
    for k, p in enumerate(model["parts"]):
        P = np.array(p["pos"], float).reshape(-1, 3)
        UV = np.array(p["uv"], float).reshape(-1, 2)
        RGB = np.array(p["rgb"], float).reshape(-1, 3)
        if not RGB.any():
            RGB = np.full_like(RGB, 255.0)
        T = np.array(p["idx"], int).reshape(-1, 3)
        if not len(T):
            continue
        a, b, c = P[T[:, 0]], P[T[:, 1]], P[T[:, 2]]
        n = np.cross(b - a, c - a)
        ln = np.linalg.norm(n, axis=1)
        edge = np.sqrt(np.maximum(((b - a) ** 2).sum(1), np.maximum(((c - a) ** 2).sum(1), ((c - b) ** 2).sum(1))))
        grid = np.clip(np.ceil(edge / step).astype(int), 1, 4096)
        tex = None
        name = p.get("texture")
        if name:
            path = name if os.path.isabs(name) else os.path.join(tex_root, name)
            if os.path.exists(path):
                if path not in textures:
                    w, h, data = png_rgba(path)
                    textures[path] = np.frombuffer(data, np.uint8).reshape(h, w, 4)
                tex = textures[path]
        ws, wt = p.get("wrap", [1, 1])
        for g in np.unique(grid):
            sel = np.nonzero((grid == g) & (ln > 0))[0]
            if not len(sel):
                continue
            i, j = np.meshgrid(np.arange(g + 1), np.arange(g + 1), indexing="ij")
            keep = i + j <= g
            w0, w1 = i[keep] / g, j[keep] / g
            w = np.stack([w0, w1, 1 - w0 - w1], 1)                      # (m, 3) lattice weights
            tri = T[sel]
            q = np.einsum("mk,tkd->tmd", w, P[tri]).reshape(-1, 3)
            uv = np.einsum("mk,tkd->tmd", w, UV[tri]).reshape(-1, 2)
            c3 = np.einsum("mk,tkd->tmd", w, RGB[tri]).reshape(-1, 3)
            nn = np.repeat(n[sel] / ln[sel, None], len(w), axis=0)
            ti = np.repeat(sel, len(w))
            if tex is not None:
                th, tw = tex.shape[:2]
                tx = np.minimum((_wrap(uv[:, 0], ws) * tw).astype(int), tw - 1)
                ty = np.minimum((_wrap(uv[:, 1], wt) * th).astype(int), th - 1)
                texel = tex[ty, tx].astype(float)
                solid = texel[:, 3] >= 128
                c3 = (c3 * texel[:, :3] / 255.0)[solid]
                q, nn, ti = q[solid], nn[solid], ti[solid]
            pos.append(q); col.append(c3); nrm.append(nn); tri_of.append(ti); part_of.append(np.full(len(q), k))
    if not pos:
        return np.zeros((0, 3)), np.zeros((0, 3)), np.zeros((0, 3)), np.zeros(0, int), np.zeros(0, int)
    return np.concatenate(pos), np.clip(np.concatenate(col), 0, 255), np.concatenate(nrm), np.concatenate(part_of), np.concatenate(tri_of)


def render(pts, col, nrm, right, up, toward, lo, size, res):
    """orthographic view. toward: unit vector from the scene to the viewer. Returns (res_y, res_x, 5) float: rgb,
    coverage, depth (position along toward of what is seen).
    lo / size: the view rectangle in (right, up) coordinates. Faces looking away are not drawn (single-sided)."""
    vis = nrm @ toward > 1e-6
    p, c = pts[vis], col[vis]
    x = np.floor((p @ right - lo[0]) / size[0] * res[0]).astype(int)
    y = np.floor((p @ up - lo[1]) / size[1] * res[1]).astype(int)
    ok = (x >= 0) & (x < res[0]) & (y >= 0) & (y < res[1])
    x, y, c, depth = x[ok], y[ok], c[ok], (p @ toward)[ok]
    img = np.zeros((res[1], res[0], 5))
    order = np.argsort(depth, kind="stable")                             # nearest to the viewer written last
    img[res[1] - 1 - y[order], x[order], :3] = c[order]
    img[res[1] - 1 - y[order], x[order], 3] = 1
    img[res[1] - 1 - y[order], x[order], 4] = depth[order]
    return img


def downsample(img, k):
    """box filter by k: colour averaged over the covered subpixels, coverage averaged"""
    h, w = img.shape[0] // k, img.shape[1] // k
    b = img[:h * k, :w * k, :4].reshape(h, k, w, k, 4)
    cover = b[..., 3].sum((1, 3))
    rgb = (b[..., :3] * b[..., 3:]).sum((1, 3)) / np.maximum(cover, 1)[..., None]
    return np.concatenate([rgb, (cover / (k * k))[..., None]], 2)


def bleed(cell):
    """Coverage -> on / off alpha, keeping the covered share (a plank thinner than a texel must not vanish: the cut
    is lowered until as many texels are on as the view covers). Transparent texels take the colour of covered
    neighbours, so filtering shows no dark fringe."""
    cover = cell[..., 3]
    share = float(cover.mean())
    cut = min(0.5, max(0.02, float(np.quantile(cover, 1 - share)))) if share > 0 else 0.5
    rgb, a = cell[..., :3].copy(), (cover >= cut) & (cover > 0)
    known = a.copy()
    for _ in range(4):
        acc, cnt = np.zeros_like(rgb), np.zeros(known.shape)
        for dy, dx in ((0, 1), (0, -1), (1, 0), (-1, 0)):
            sh = np.roll(known, (dy, dx), (0, 1))
            acc += np.roll(rgb, (dy, dx), (0, 1)) * sh[..., None]
            cnt += sh
        fill = ~known & (cnt > 0)
        rgb[fill] = acc[fill] / cnt[fill][:, None]
        known |= fill
    return np.concatenate([rgb, np.where(a, 255.0, 0.0)[..., None]], 2)


def direction(view):
    """a request view -> unit vector from the model to the camera"""
    v = [float(x) for x in view]
    if len(v) == 2:
        az, el = np.radians(v[0]), np.radians(v[1])
        d = np.array([np.cos(el) * np.cos(az), np.sin(el), np.cos(el) * np.sin(az)])
    elif len(v) == 3:
        d = np.array(v)
    else:
        raise ValueError("a view is [azimuth, elevation] or [x, y, z]")
    n = np.linalg.norm(d)
    if not np.isfinite(n) or n < 1e-9:
        raise ValueError("a view direction must be finite and not zero")
    return d / n


def merge(dirs, merge_deg):
    """Groups directions closer than merge_deg to a group's first member. -> [(mean direction, [request indices])]"""
    limit = np.cos(np.radians(merge_deg))
    groups = []
    for i, d in enumerate(dirs):
        for g in groups:
            if g[0] @ d >= limit:
                g[1].append(i)
                break
        else:
            groups.append((d, [i]))
    out = []
    for first, members in groups:
        mean = np.mean([dirs[i] for i in members], axis=0)
        n = np.linalg.norm(mean)
        out.append((mean / n if n > 1e-9 else first, members))
    return out


def view_axes(toward):
    """(right, up) of a camera looking at the model from `toward`, y kept up"""
    ref = np.array([0.0, 1.0, 0.0]) if abs(toward[1]) < 0.999 else np.array([0.0, 0.0, 1.0])
    right = np.cross(ref, toward)
    right /= np.linalg.norm(right)
    return right, np.cross(toward, right)


def build(model, views, merge_deg=15.0, cell=64, tex_root=""):
    """-> (result dict without texture path, atlas (h, w, 4) uint8)"""
    if not views or len(views) > MAX_VIEWS:
        raise ValueError("a request needs 1 to %d views" % MAX_VIEWS)
    if cell not in (16, 32, 64, 128) or not 0 <= merge_deg <= 180:
        raise ValueError("cell is 16, 32, 64 or 128; merge_deg is 0 to 180")
    groups = merge([direction(v) for v in views], merge_deg)
    if len(groups) > MAX_BILLBOARDS:
        raise ValueError("%d billboards after merging (limit %d): raise merge_deg" % (len(groups), MAX_BILLBOARDS))
    allp = np.concatenate([np.array(p["pos"], float).reshape(-1, 3) for p in model["parts"] if p["idx"]])
    extent = float(np.linalg.norm(allp.max(0) - allp.min(0)))
    pts, col, nrm = surface_points(model, extent / (cell * SUPER * 2), {}, tex_root)[:3]
    if not len(pts):
        raise ValueError("model has no drawable surface")
    cols = 1
    while cols * cols < len(groups):
        cols *= 2
    rows = 1
    while rows * cols < len(groups):
        rows *= 2
    atlas = np.zeros((rows * cell, cols * cell, 4))
    res = (cell * SUPER, cell * SUPER)
    pos, uv, idx, out_views = [], [], [], []
    for k, (toward, members) in enumerate(groups):
        right, up = view_axes(toward)
        seen = nrm @ toward > 1e-6                                       # what this view shows: its bounds are the quad
        q = pts[seen] if seen.any() else pts
        lo = np.array([(q @ right).min(), (q @ up).min()])
        size = np.maximum(np.array([(q @ right).max(), (q @ up).max()]) - lo, 1e-3)
        depth = float((q @ toward).mean())                               # the quad stands at the mean depth of what it shows
        img = render(pts, col, nrm, right, up, toward, lo, size, res)
        cx, cy = k % cols, k // cols
        texels = bleed(downsample(img, SUPER))
        atlas[cy * cell:(cy + 1) * cell, cx * cell:(cx + 1) * cell] = texels
        u0, u1 = (cx * cell + 0.5) / (cols * cell), ((cx + 1) * cell - 0.5) / (cols * cell)
        v0, v1 = (cy * cell + 0.5) / (rows * cell), ((cy + 1) * cell - 0.5) / (rows * cell)
        base = len(pos) // 3
        for x, y in ((0, 0), (1, 0), (1, 1), (0, 1)):                    # bottom-left, bottom-right, top-right, top-left
            c = right * (lo[0] + x * size[0]) + up * (lo[1] + y * size[1]) + toward * depth
            pos += [float(v) for v in c]
        uv += [u0, v1, u1, v1, u1, v0, u0, v0]
        idx += [base, base + 1, base + 2, base, base + 2, base + 3]
        out_views.append({"dir": [round(float(v), 6) for v in toward], "az": round(float(np.degrees(np.arctan2(toward[2], toward[0]))) % 360, 2),
                          "el": round(float(np.degrees(np.arcsin(np.clip(toward[1], -1, 1)))), 2), "requests": members,
                          "first_triangle": 2 * k, "difference": round(_difference(pts, col, nrm, toward, right, up, lo, size, texels), 2)})
    nv = len(pos) // 3
    bones = [bn for p in model["parts"] for bn in p["bone"]]
    lit = any(any(p["rgb"]) for p in model["parts"])
    first = 1 + max((i for p in model["parts"] for i in p["pos_id"]), default=0)
    part = {"pos": pos, "uv": uv, "rgb": [255 if lit else 0] * (3 * nv), "bone": [max(set(bones), key=bones.count) if bones else 0] * nv,
            "pos_id": list(range(first, first + nv)), "attr_id": [[first + i, 0, i, 0] for i in range(nv)], "idx": idx, "texture": None, "wrap": [0, 0]}
    name = model.get("name") or "model"
    return {"name": name + "_billboards", "triangles": len(idx) // 3, "merge_deg": merge_deg, "views": out_views, "parts": [part]}, \
        np.clip(np.round(atlas), 0, 255).astype(np.uint8)


def _difference(pts, col, nrm, toward, right, up, lo, size, texels):
    """mean colour difference (0..255, over mid grey) between the original and its billboard, seen from the billboard's
    own direction at CHECK_PX: what the bake lost to the texture size and the on / off alpha"""
    n = CHECK_PX * 2
    ref = downsample(render(pts, col, nrm, right, up, toward, lo, size, (n, n)), 2)
    h, w = texels.shape[:2]
    ys = np.minimum((np.arange(CHECK_PX) + 0.5) * h // CHECK_PX, h - 1).astype(int)
    xs = np.minimum((np.arange(CHECK_PX) + 0.5) * w // CHECK_PX, w - 1).astype(int)
    bill = texels[ys][:, xs]
    a0, a1 = (ref[..., 3:] >= 0.5).astype(float), (bill[..., 3:] >= 128).astype(float)
    return float(np.abs((ref[..., :3] * a0 + 128 * (1 - a0)) - (bill[..., :3] * a1 + 128 * (1 - a1))).mean())

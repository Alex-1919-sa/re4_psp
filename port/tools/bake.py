"""Texture baking for reduced models (2026-11-13, RE4 Lite triangle budget; user: "option 2").

A model reduced without regard to texture seams (gemodel._decimate on welded positions) gets a new UV layout and one
texture of its own: the original surface's texture x vertex colour (the baked light) is painted into it. Offline only;
needs numpy (run with: uv run --with numpy python ...).

bake(P, tris, orig, size) -> (pos, uv, idx, rgba)
  P      (K, 3) positions of the reduced mesh's vertices (model units)
  tris   (M, 3) reduced triangles (indices into P)
  orig   list of parts: (OP (n, 3) positions, OUV (n, 2) texcoords, OC (n, 3) vertex colours 0-255, OT (m, 3) triangles,
         texture (h, w, 4) uint8 or None)
  size   atlas side in texels
Steps: charts (faces grown while their normal stays within ~45 degrees of the seed's), each projected on its plane;
shelf packing at one texel density for the whole model; each atlas texel of a face is traced along the face normal to
the nearest original triangle and takes its texture x colour; empty texels next to charts are filled (gutter)."""
import numpy as np

COS_CHART = 0.7          # a face joins a chart while its normal is within ~45 degrees of the chart's seed
PAD = 2                  # texels between charts


def _normals(P, T):
    n = np.cross(P[T[:, 1]] - P[T[:, 0]], P[T[:, 2]] - P[T[:, 0]])
    a = np.linalg.norm(n, axis=1)
    return n / np.maximum(a, 1e-12)[:, None], a * 0.5


def _charts(P, T):
    n, area = _normals(P, T)
    edge = {}
    for f, (a, b, c) in enumerate(T):
        for e in ((a, b), (b, c), (c, a)):
            edge.setdefault((min(e), max(e)), []).append(f)
    adj = [[] for _ in range(len(T))]
    for fs in edge.values():
        for f in fs:
            adj[f] += [g for g in fs if g != f]
    chart = np.full(len(T), -1)
    out = []
    for seed in np.argsort(-area):
        if chart[seed] >= 0:
            continue
        cid, stack, faces = len(out), [seed], []
        chart[seed] = cid
        while stack:
            f = stack.pop()
            faces.append(f)
            for g in adj[f]:
                if chart[g] < 0 and n[g] @ n[seed] > COS_CHART:
                    chart[g] = cid
                    stack.append(g)
        out.append((faces, n[seed]))
    return out


def _basis(nrm):
    a = np.eye(3)[np.argmin(np.abs(nrm))]
    u = np.cross(nrm, a)
    u /= np.linalg.norm(u)
    return u, np.cross(nrm, u)


def _pack(sizes, side):
    """shelf packing of (w, h) boxes (texels) into side x side: positions or None"""
    order = sorted(range(len(sizes)), key=lambda i: -sizes[i][1])
    pos, x, y, shelf = [None] * len(sizes), 0, 0, 0
    for i in order:
        w, h = sizes[i]
        if w > side:
            return None
        if x + w > side:
            x, y, shelf = 0, y + shelf, 0
        if y + h > side:
            return None
        pos[i] = (x, y)
        x += w
        shelf = max(shelf, h)
    return pos


def _sampler(orig):
    """all original triangles in arrays, for the tracing"""
    A, B, C, part = [], [], [], []
    for k, (OP, OUV, OC, OT, tex) in enumerate(orig):
        A.append(OP[OT[:, 0]]); B.append(OP[OT[:, 1]]); C.append(OP[OT[:, 2]]); part.append(np.full(len(OT), k))
    A, B, C, part = (np.concatenate(x) for x in (A, B, C, part))
    lo, hi = np.minimum(np.minimum(A, B), C), np.maximum(np.maximum(A, B), C)
    return A, B, C, part, lo, hi


def _trace(X, nrm, S, orig, reach):
    """points X (n, 3) on a reduced face with normal nrm -> colours (n, 4) from the nearest original surface"""
    A, B, C, part, lo, hi = S
    blo, bhi = X.min(0) - reach, X.max(0) + reach
    cand = np.nonzero(np.all(hi >= blo, 1) & np.all(lo <= bhi, 1))[0]
    out = np.zeros((len(X), 4))
    if not len(cand):
        return out
    a, e1, e2 = A[cand], B[cand] - A[cand], C[cand] - A[cand]
    # ray X + t nrm against each candidate (Moller-Trumbore, both directions), all pairs at once
    pv = np.cross(nrm, e2)                                   # (c, 3)
    det = np.einsum("ij,ij->i", e1, pv)
    ok = np.abs(det) > 1e-9
    inv = np.where(ok, 1.0 / np.where(ok, det, 1), 0)
    tv = X[:, None, :] - a[None]                             # (n, c, 3)
    u = np.einsum("ncj,cj->nc", tv, pv) * inv
    qv = np.cross(tv, e1[None])
    v = (qv @ nrm) * inv
    t = np.einsum("ncj,cj->nc", qv, e2) * inv
    inside = ok & (u >= -1e-4) & (v >= -1e-4) & (u + v <= 1 + 1e-4)
    # outside every triangle (a vanished piece, an edge): the nearest candidate by plane distance, clamped barycentrics
    score = np.where(inside, np.abs(t), np.abs(t) + reach * 4 + 1e9 * ~ok)
    best = np.argmin(score, 1)
    r = np.arange(len(X))
    bu, bv = np.clip(u[r, best], 0, 1), np.clip(v[r, best], 0, 1)
    s = bu + bv
    bu, bv = np.where(s > 1, bu / s, bu), np.where(s > 1, bv / s, bv)
    bw = 1 - bu - bv
    gi = cand[best]
    starts = np.cumsum([0] + [len(o[3]) for o in orig])
    for k in np.unique(part[gi]):
        sel = part[gi] == k
        OP, OUV, OC, OT, tex = orig[k]
        tt = OT[gi[sel] - starts[k]]                          # the triangle inside part k
        w = np.stack([bw[sel], bu[sel], bv[sel]], 1)
        col = np.einsum("nk,nkj->nj", w, OC[tt].astype(float))
        if tex is not None:
            uv = np.einsum("nk,nkj->nj", w, OUV[tt])
            h, wd = tex.shape[:2]
            tx = (np.floor(np.mod(uv[:, 0], 1.0) * wd).astype(int)) % wd
            ty = (np.floor(np.mod(uv[:, 1], 1.0) * h).astype(int)) % h
            tc = tex[ty, tx].astype(float)
            out[sel] = np.concatenate([tc[:, :3] * col / 255.0, tc[:, 3:4]], 1)
        else:
            out[sel] = np.concatenate([col, np.full((sel.sum(), 1), 255.0)], 1)
    return out


def _dilate(img, filled, n=PAD + 2):
    for _ in range(n):
        acc = np.zeros(img.shape[:2] + (4,))
        cnt = np.zeros(img.shape[:2])
        for dy, dx in ((0, 1), (0, -1), (1, 0), (-1, 0)):
            sh = np.roll(np.roll(img, dy, 0), dx, 1)
            sf = np.roll(np.roll(filled, dy, 0), dx, 1)
            acc += sh * sf[..., None]
            cnt += sf
        grow = ~filled & (cnt > 0)
        img[grow] = acc[grow] / cnt[grow][:, None]
        filled = filled | grow
    return img


def bake(P, tris, orig, size=256, reach=None):
    P, T = np.asarray(P, float), np.asarray(tris, int).reshape(-1, 3)
    T = T[_normals(P, T)[1] > 1e-9]                          # zero-area faces: nothing to paint, no normal
    charts = _charts(P, T)
    if reach is None:
        reach = float(np.ptp(P, 0).max()) * 0.02 + 1e-3
    # each chart in its plane (model units), then one density for all
    flat = []
    for faces, nrm in charts:
        u, v = _basis(nrm)
        vs = np.unique(T[faces])
        q = np.stack([P[vs] @ u, P[vs] @ v], 1)
        flat.append((faces, nrm, vs, q - q.min(0), np.ptp(q, 0)))
    total = sum(max(s[0], 1e-3) * max(s[1], 1e-3) for *_, s in flat)
    dens = np.sqrt(size * size * 0.6 / max(total, 1e-6))
    for _ in range(60):
        boxes = [(int(np.ceil(s[0] * dens)) + 1 + PAD, int(np.ceil(s[1] * dens)) + 1 + PAD) for *_, s in flat]
        at = _pack(boxes, size)
        if at:
            break
        dens *= 0.92
    else:
        raise ValueError("charts do not fit")
    # new vertices: one per (chart, original vertex)
    pos, uv, idx = [], [], []
    img = np.zeros((size, size, 4))
    filled = np.zeros((size, size), bool)
    S = _sampler(orig)
    for (faces, nrm, vs, q, _), (ox, oy) in zip(flat, at):
        base = len(pos)
        where = {int(v): base + i for i, v in enumerate(vs)}
        tex = q * dens + np.array([ox + 0.5 + PAD / 2, oy + 0.5 + PAD / 2])
        for i, v in enumerate(vs):
            pos.append(P[v]); uv.append(tex[i] / size)
        tmap = {int(v): tex[i] for i, v in enumerate(vs)}
        for f in faces:
            a, b, c = (int(x) for x in T[f])
            idx += [where[a], where[b], where[c]]
            ta, tb, tc = tmap[a], tmap[b], tmap[c]
            x0, y0 = np.floor(np.minimum(np.minimum(ta, tb), tc)).astype(int)
            x1, y1 = np.ceil(np.maximum(np.maximum(ta, tb), tc)).astype(int)
            xs, ys = np.meshgrid(np.arange(max(x0, 0), min(x1 + 1, size)), np.arange(max(y0, 0), min(y1 + 1, size)))
            pc = np.stack([xs.ravel() + 0.5, ys.ravel() + 0.5], 1)
            d = (tb[1] - tc[1]) * (ta[0] - tc[0]) + (tc[0] - tb[0]) * (ta[1] - tc[1])
            if abs(d) < 1e-12 or not len(pc):
                continue
            l0 = ((tb[1] - tc[1]) * (pc[:, 0] - tc[0]) + (tc[0] - tb[0]) * (pc[:, 1] - tc[1])) / d
            l1 = ((tc[1] - ta[1]) * (pc[:, 0] - tc[0]) + (ta[0] - tc[0]) * (pc[:, 1] - tc[1])) / d
            l2 = 1 - l0 - l1
            m = (l0 >= -0.02) & (l1 >= -0.02) & (l2 >= -0.02)   # a little outside the edge too: no cracks between faces
            if not m.any():
                continue
            X = l0[m, None] * P[a] + l1[m, None] * P[b] + l2[m, None] * P[c]
            fn = nrm_face(P, a, b, c)
            col = np.concatenate([_trace(X[i:i + 1024], fn, S, orig, reach) for i in range(0, len(X), 1024)])
            px, py = pc[m, 0].astype(int), pc[m, 1].astype(int)
            img[py, px] = col
            filled[py, px] = True
    img = _dilate(img, filled)
    return np.array(pos), np.array(uv), np.array(idx, int), np.clip(img, 0, 255).astype(np.uint8)


def nrm_face(P, a, b, c):
    n = np.cross(P[b] - P[a], P[c] - P[a])
    ln = np.linalg.norm(n)
    return n / ln if ln > 1e-12 else np.array([0.0, 0.0, 1.0])


def _be16(d, o): return d[o] << 8 | d[o + 1]
def _be32(d, o): return d[o] << 24 | d[o + 1] << 16 | d[o + 2] << 8 | d[o + 3]


def gx_rgba(tpl, tid):
    """texture `tid` of a big-endian TPL (bytes, the palette at 0) -> level 0 as (h, w, 4) uint8, or None"""
    import texconv
    count, desc = _be32(tpl, 4), _be32(tpl, 8)
    if tid >= count or count > 4096:
        return None
    th, chd = _be32(tpl, desc + 8 * tid), _be32(tpl, desc + 8 * tid + 4)
    h, w, fmt, data = _be16(tpl, th), _be16(tpl, th + 2), _be32(tpl, th + 4), _be32(tpl, th + 8)
    if fmt in (7, 10):                           # ps2swap.pal_block: CLUT, then swizzled T8 / T4
        n, row = (256, w) if fmt == 7 else (16, w // 2)
        t = np.frombuffer(tpl[data + 4 * n:data + 4 * n + row * h], np.uint8).reshape(h // 8, row // 16, 8, 16)
        t = t.transpose(0, 2, 1, 3).reshape(h, row)
        if fmt == 10:
            t = np.stack([t & 15, t >> 4], -1).reshape(h, w)
        return np.frombuffer(tpl[data:data + 4 * n], np.uint8).reshape(n, 4)[t]
    if fmt not in texconv.TILE or not w or not h:
        return None
    pw, ph, bpp = texconv.level_dims(w, h, fmt)
    src = tpl[data:data + pw * ph * bpp // 8]
    if len(src) < pw * ph * bpp // 8:
        return None
    if fmt == 14:
        px = np.array(texconv._cmpr_rgba(src, pw, ph), np.uint8).reshape(ph, pw, 4)
        return px[:h, :w]
    v = np.array(texconv._gx_texels(src, pw, ph, fmt), np.int64)
    if fmt in (8, 9):                            # CLUT: IA8 / RGB565 / RGB5A3 entries
        cn, cf, cd = _be16(tpl, chd), _be32(tpl, chd + 4), _be32(tpl, chd + 8)
        pal = np.array([_be16(tpl, cd + 2 * i) for i in range(cn)] + [0], np.int64)
        v = pal[np.minimum(v, cn)]
        fmt = {0: 3, 1: 4, 2: 5}.get(cf, 5)
    out = np.zeros(v.shape + (4,), np.int64)
    if fmt == 0: out[:] = (v * 17)[:, None]; out[:, 3] = 255
    elif fmt == 1: out[:] = v[:, None]; out[:, 3] = 255
    elif fmt == 2: out[:, :3] = ((v & 15) * 17)[:, None]; out[:, 3] = (v >> 4) * 17
    elif fmt == 3: out[:, :3] = (v & 255)[:, None]; out[:, 3] = v >> 8
    elif fmt == 4:
        out[:, 0] = (v >> 11) * 255 // 31; out[:, 1] = (v >> 5 & 63) * 255 // 63; out[:, 2] = (v & 31) * 255 // 31; out[:, 3] = 255
    elif fmt == 5:
        o = (v & 0x8000) != 0
        out[:, 0] = np.where(o, (v >> 10 & 31) * 255 // 31, (v >> 8 & 15) * 17)
        out[:, 1] = np.where(o, (v >> 5 & 31) * 255 // 31, (v >> 4 & 15) * 17)
        out[:, 2] = np.where(o, (v & 31) * 255 // 31, (v & 15) * 17)
        out[:, 3] = np.where(o, 255, (v >> 12 & 7) * 255 // 7)
    elif fmt == 6:
        out[:, 0] = v >> 16 & 255; out[:, 1] = v >> 8 & 255; out[:, 2] = v & 255; out[:, 3] = v >> 24 & 255
    return out.reshape(ph, pw, 4)[:h, :w].astype(np.uint8)


def atlas_side(P, T, texel, top=256):
    """the atlas side (power of two, 16..top) for this mesh at `texel` model units per texel"""
    a = float(_normals(np.asarray(P, float), np.asarray(T, int).reshape(-1, 3))[1].sum()) if len(T) else 0.0
    side = 16
    while side < top and side * side * 0.5 < a / (texel * texel):
        side *= 2
    return side


def dxt1(img):
    """(h, w, 4) uint8 -> GE DXT1 bytes (1-bit alpha: texels under 128 transparent)"""
    import texconv
    h, w = img.shape[:2]
    gx = texconv._cmpr_encode(img.reshape(-1, 4).tolist(), w, h)
    return bytes(texconv.level(gx, w, h, 14))

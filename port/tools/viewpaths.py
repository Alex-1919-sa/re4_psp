#!/usr/bin/env python3
"""Billboard view study (2026-11-20): from which directions is each room object seen on the way through a room?

usage: viewpaths.py ROOM [ROOM...] | all    e.g. viewpaths.py r101 r103   -> build/viewpaths/rNNN.json + rNNN.svg
"models": per model (LOD tool mesh name) its sidecar key k2 and the billboard view vectors in its own frame (bbbake.py).

Per room:
1. Objects: the room model placements (SMD cSmdWork: Pos, Ang, Scale, BinId); each model's box from its vertices.
2. Walkable floor: the scenario collision (SAT) triangles whose normal points up (ny > FLOOR_NY).
3. Doors: the AEV door areas (doors.py), each snapped to the nearest floor triangle.
4. Paths: Dijkstra over the floor triangles (neighbours share a vertex position; step height <= STEP) between every
   pair of doors, so every way in and out of the room is walked. Sampled every SAMPLE mm.
5. Camera: over-the-shoulder, CAM_BACK behind and CAM_UP above the player, looking along the path (H_FOV, plus
   LOOK_AROUND for turning the camera). Every sample sees every object inside that cone at BB_MIN .. far (fog end).
6. Per object: the view azimuths in the object's own frame (yaw removed) and elevations; the smallest set of
   billboard directions with every observed azimuth within TOL of one (greedy interval cover on the circle); the
   switch angles between neighbouring billboards (midpoints). The billboards stand at the object's box centre.
Not modelled: occlusion (walls between camera and object), the player leaving the door-to-door routes."""
import glob
import heapq
import json
import math
import os
import shutil
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, HERE)
import conv     # noqa: E402
import doors    # noqa: E402
import gemodel  # noqa: E402
import meshview  # noqa: E402  (its model numbering = the LOD tool's mesh names)

PS2 = True                            # rooms from the PS2 disc (conv.py image "ps2"); GameCube build removed 2026-12-11
VP_DIR = "viewpaths"
OUT = os.path.join(ROOT, "build", VP_DIR)
DISC = DISC2 = "ps2"
doors.ST1 = os.path.join(OUT, "conv_doors", "st1")   # the stage 1 rooms converted by main() first: their doors (no converted disc needed)
FLOOR_NY = 0.6          # walkable: collision normal y above this
STEP = 450.0            # mm: largest height step between neighbouring floor triangles
SAMPLE = 250.0          # mm between path samples
CAM_BACK, CAM_UP, CAM_SIDE = 1500.0, 1700.0, 400.0   # over-the-shoulder camera relative to the player
H_FOV, LOOK_AROUND = 60.0, 30.0                       # degrees: half horizontal view cone + camera turning
BB_MIN = 10000.0        # mm: billboards are only drawn past this view distance (far2 starts here)
FAR = 175000.0          # mm: fog end
TOL = 22.5              # degrees: largest azimuth error a billboard may show
BB_MAX = 30000.0        # mm: bigger objects (terrain, sky shells, whole buildings rows) are never billboards
BINS = 72               # azimuth histogram bins (5 degrees)

ROOMDATA = {}           # path -> {"works": [...], "bins": {abs offset: box}, "sat": [(verts, polys)]}


from conv import be16, be32  # noqa: E402


def cur():
    return ROOMDATA.setdefault(conv.CUR_PATH, {"works": [], "bins": {}, "sat": []})


def smd_hook(orig):
    def f(d, base, size):
        try:
            flag, n = d[base + 1], be16(d, base + 2)
            bt = be32(d, base + 4)
            w = base + 0x10
            if flag & 1:
                w += 4 + 4 * be32(d, w)
            for k in range(n):
                e = w + 0x48 * k
                pos = struct.unpack_from(">3f", d, e)
                ang = struct.unpack_from(">3f", d, e + 0x0C)
                scl = struct.unpack_from(">3f", d, e + 0x18)
                bid, fl = d[e + 0x24], be32(d, e + 0x44)
                binofs = base + bt + be32(d, base + bt + 4 * bid) if bid != 0xFF and not fl & 0x10 else None
                cur()["works"].append({"no": k, "pos": pos, "ang": ang, "scale": scl, "bin": bid, "binofs": binofs, "id": id(d)})
        except Exception as ex:                  # a room without readable placements: nothing to study there
            print("viewpaths: SMD %s: %s" % (conv.CUR_PATH, ex))
        return orig(d, base, size)
    return f


NAMES = {}              # (id(d), base) -> (mesh name as lod_export / the LOD tool name it, k2 sidecar key)
COUNT = {}              # disc path -> models with triangles so far (meshview numbering)
CUTOUT = {}             # mesh name -> per part: 1 = colour + mask pair, alpha tested (part header 0x0B bit 4, gx/model_renderer.inl); cut_fractions() -> fraction of mask texels cut
CUTSRC = {}             # mesh name -> (meshview work, per part (cutout bit, mask TPL entry 0x0E, alpha ref 0x14))


def cut_fractions():
    """CUTOUT -> per part the fraction of its mask's texels the alpha test cuts (0: not cutout, 1: mask not decodable).
    Call while the load's TPLs are still in meshview (WORKS / TPLS)."""
    for name, (work, parts) in CUTSRC.items():
        wf, wb, ntex = work
        src = meshview.WORKS.get((wf, wb))
        if not src:                              # as meshview.export: the file's TPL with as many textures, nearest
            c = [(abs(o - wb), o, snap) for o, n, snap in meshview.TPLS.get(wf, ()) if n == ntex]
            src = (min(c)[2], 0) if c else None
        out = []
        for cut, at, ref in parts:
            f = 0.0
            if cut:
                t = meshview.texture(src[0], src[1], at) if src else None
                f = 1.0
                if t in meshview.TEXRGBA:
                    w, h, px = meshview.TEXRGBA[t]
                    f = sum(1 for i in range(0, w * h * 4, 4) if (px[i + 3] if px[i + 3] < 255 else px[i]) <= ref) / float(w * h)   # I4 / I8 masks: intensity is the alpha
            out.append(f)
        CUTOUT[name] = out


def model_hook():
    def f(d, base, size):
        try:
            n0, h0 = len(meshview.models), len(meshview.HDR)
            meshview.grab(d, base, size)
            if len(meshview.models) > n0:
                mv = meshview.models.pop()
                no = COUNT.get(gemodel.FILE, 0)
                COUNT[gemodel.FILE] = no + 1
                rd4 = lambda o: struct.unpack_from("<I", d, base + o)[0]
                vtxo, nvtx = rd4(0x30), struct.unpack_from("<H", d, base + 0x38)[0]
                vtx, tex = bytes(d[base + vtxo:base + vtxo + min(4, nvtx) * 8]), bytes(d[base + rd4(0x10):base + rd4(0x10) + 4])
                NAMES[(id(d), base)] = ("%s_%d" % (os.path.splitext(os.path.basename(gemodel.FILE))[0], no), gemodel.fnv(tex, gemodel.fnv(vtx)))
                CUTOUT[NAMES[(id(d), base)][0]] = [h[3][0x0B] >> 2 & 1 for h in meshview.HDR[h0:]]
                CUTSRC[NAMES[(id(d), base)][0]] = (mv[9], [(h[3][0x0B] >> 2 & 1, h[3][0x0E], h[3][0x14]) for h in meshview.HDR[h0:]])
        except Exception as ex:
            print("viewpaths: name %s: %s" % (conv.CUR_PATH, ex))
        try:
            rd = lambda o: struct.unpack_from("<I", d, base + o)[0]   # gemodel.model sees the model already little-endian
            shift, vtxo, nv = d[base + 0x28], rd(0x30), struct.unpack_from("<H", d, base + 0x38)[0]
            if vtxo and nv:
                s = 1.0 / (1 << shift)
                pts = [struct.unpack_from("<hhh", d, base + vtxo + 8 * i) for i in range(nv)]
                lo = [min(p[k] for p in pts) * s for k in range(3)]
                hi = [max(p[k] for p in pts) * s for k in range(3)]
                cur()["bins"][(id(d), base)] = (lo, hi)
        except Exception as ex:
            print("viewpaths: model %s: %s" % (conv.CUR_PATH, ex))
    return f                                     # the conversion itself is skipped (as lod_export.py): only the study's input is needed here


def sat_file(d, o):
    nv, nn, ne, _, npoly = struct.unpack_from(">5H", d, o + 2)
    v = o + 0x14
    vec = [struct.unpack_from(">3f", d, v + 12 * i) for i in range(nv + nn + ne)]
    verts, nrm = vec[:nv], vec[nv:nv + nn]
    p = v + 12 * (nv + nn + ne)
    polys = []
    for i in range(npoly):
        a, b, c, n = struct.unpack_from(">4H", d, p + 0x14 * i)
        if max(a, b, c) < nv and n < nn:
            polys.append((a, b, c, nrm[n]))
    return verts, polys


def sat_file10(d, o):
    """older SAT (version 0x10): 16-byte header (u16 nv, nn, npoly, ...), vertices, normals, 12-byte triangles"""
    nv, nn, npoly = struct.unpack_from(">3H", d, o + 2)
    vec = [struct.unpack_from(">3f", d, o + 16 + 12 * i) for i in range(nv + nn)]
    verts, nrm = vec[:nv], vec[nv:]
    p = o + 16 + 12 * (nv + nn)
    polys = []
    for i in range(npoly):
        a, b, c, n = struct.unpack_from(">4H", d, p + 12 * i)
        if max(a, b, c) < nv and n < nn:
            polys.append((a, b, c, nrm[n]))
    return verts, polys


def sat_hook(orig):
    def f(d, base, size):
        try:
            if d[base] == 0x10:
                cur()["sat"].append(sat_file10(d, base))
            elif d[base] in (0xFF, 0x20):
                cur()["sat"].append(sat_file(d, base))
            elif d[base] == 0x80:
                first = be32(d, base + 4)
                n = (first - 4) // 4 if 4 < first < size else 0
                for x in sorted({be32(d, base + 4 + 4 * i) for i in range(n)}):
                    if 0 < x < size and d[base + x] in (0xFF, 0x20):
                        cur()["sat"].append(sat_file(d, base + x))
        except Exception as ex:
            print("viewpaths: SAT %s: %s" % (conv.CUR_PATH, ex))
        return orig(d, base, size)
    return f


HOOKED = []


def load(rooms, keep=None):
    """convert the rooms with the hooks on; keep: folder to leave the files in"""
    if not HOOKED:                               # once per process (a pool worker loads several rooms)
        HOOKED.append(1)
        conv.ENTRY["SMD"] = meshview.smd_hook(smd_hook(conv.ENTRY["SMD"]))   # meshview's: the TPLs, for cut_fractions
        conv.ENTRY["TPL"] = meshview.tpl_hook(conv.ENTRY["TPL"])
        conv.ENTRY["SAT"] = sat_hook(conv.ENTRY["SAT"])
        gemodel.model = model_hook()
    tmp = keep or os.path.join(OUT, "conv_tmp_%d" % os.getpid())
    for r in rooms:
        sys.argv = ["conv.py", DISC2 if r.startswith("r3") else DISC, "--out", tmp, "--only", "*%s.das" % r]   # stage 3 is on disc 2
        try:
            conv.main()
        except SystemExit:
            pass
    if not keep:
        shutil.rmtree(tmp, ignore_errors=True)


MAX_TRI = 300000.0      # mm: longer floor triangles are catch planes (r333), not walked on
CELL = 250.0            # mm: walk grid cell
BODY = (300.0, 1500.0)  # mm above the floor: a wall overlapping this band blocks the cell


def floor_graph(sats):
    """walk grid: floor triangles rasterized onto CELL cells (one node per cell and floor height, so bridges and
    upper floors are kept apart); 8 neighbours connect when the height step <= STEP and no wall triangle crosses
    the body band in the target cell. Collision meshes meet at T-junctions, so triangle adjacency would break apart.
    -> (node positions, adjacency {n: [(m, cost)]}, floor triangles)"""
    tris, walls = [], []
    for verts, polys in sats:
        for a, b, c, n in polys:
            tr = (verts[a], verts[b], verts[c])
            if n[1] > FLOOR_NY:
                tris.append(tr)
            elif abs(n[1]) < 0.5:
                walls.append(tr)
    hts = {}                                     # cell -> [heights]
    for A, B, C in tris:
        x0, x1 = min(A[0], B[0], C[0]), max(A[0], B[0], C[0])
        z0, z1 = min(A[2], B[2], C[2]), max(A[2], B[2], C[2])
        den = (B[2] - C[2]) * (A[0] - C[0]) + (C[0] - B[0]) * (A[2] - C[2])
        if abs(den) < 1e-6 or x1 - x0 > MAX_TRI or z1 - z0 > MAX_TRI:   # r333: km-wide catch planes under the room, not floor
            continue
        hit = False
        for i in range(math.floor(x0 / CELL), math.floor(x1 / CELL) + 1):
            for k in range(math.floor(z0 / CELL), math.floor(z1 / CELL) + 1):
                x, z = (i + .5) * CELL, (k + .5) * CELL
                u = ((B[2] - C[2]) * (x - C[0]) + (C[0] - B[0]) * (z - C[2])) / den
                v = ((C[2] - A[2]) * (x - C[0]) + (A[0] - C[0]) * (z - C[2])) / den
                if u >= -1e-6 and v >= -1e-6 and u + v <= 1 + 1e-6:
                    hts.setdefault((i, k), []).append(u * A[1] + v * B[1] + (1 - u - v) * C[1])
                    hit = True
        if not hit:                              # a sliver smaller than a cell: its centroid's cell
            cx, cy, cz = (A[0] + B[0] + C[0]) / 3, (A[1] + B[1] + C[1]) / 3, (A[2] + B[2] + C[2]) / 3
            hts.setdefault((math.floor(cx / CELL), math.floor(cz / CELL)), []).append(cy)
    block = {}                                   # cell -> [(ymin, ymax)] of wall triangles crossing it
    for tr in walls:
        y0, y1 = min(p[1] for p in tr), max(p[1] for p in tr)
        cells = set()
        for p, q in ((tr[0], tr[1]), (tr[1], tr[2]), (tr[2], tr[0])):
            n = max(1, int(math.hypot(q[0] - p[0], q[2] - p[2]) / (CELL / 3)))
            for j in range(n + 1):
                cells.add((math.floor((p[0] + (q[0] - p[0]) * j / n) / CELL), math.floor((p[2] + (q[2] - p[2]) * j / n) / CELL)))
        for c in cells:
            block.setdefault(c, []).append((y0, y1))
    nodes, at = [], {}
    for c, hs in hts.items():
        lv = []
        for h in sorted(hs):
            if not lv or h - lv[-1] > 400:
                lv.append(h)
        for h in lv:
            at.setdefault(c, []).append(len(nodes))
            nodes.append(((c[0] + .5) * CELL, h, (c[1] + .5) * CELL))
    blocked = lambda c, h: any(y0 < h + BODY[1] and y1 > h + BODY[0] for y0, y1 in block.get(c, ()))
    adj = {n: [] for n in range(len(nodes))}
    for (i, k), ns in at.items():
        for di, dk in ((1, 0), (0, 1), (1, 1), (1, -1)):
            c2 = (i + di, k + dk)
            for n in ns:
                for m in at.get(c2, ()):
                    h, h2 = nodes[n][1], nodes[m][1]
                    if abs(h - h2) > STEP * (1.42 if di and dk else 1.0) * CELL / 250.0:
                        continue
                    if blocked(c2, h2) or blocked((i, k), h):
                        continue
                    w = CELL * (1.414 if di and dk else 1.0)
                    adj[n].append((m, w))
                    adj[m].append((n, w))
    return nodes, adj, tris


def nearest(cen, x, y, z):
    return min(range(len(cen)), key=lambda t: (cen[t][0] - x) ** 2 + 4 * (cen[t][1] - y) ** 2 + (cen[t][2] - z) ** 2)


def dijkstra(adj, a, b):
    dist, prev, q = {a: 0.0}, {}, [(0.0, a)]
    while q:
        d, t = heapq.heappop(q)
        if t == b:
            break
        if d > dist.get(t, 1e30):
            continue
        for u, c in adj[t]:
            if d + c < dist.get(u, 1e30):
                dist[u], prev[u] = d + c, t
                heapq.heappush(q, (d + c, u))
    if b not in dist:
        return None
    path = [b]
    while path[-1] != a:
        path.append(prev[path[-1]])
    return path[::-1]


def farthest(adj, a):
    """the path from a to the farthest cell it reaches"""
    dist, prev, q = {a: 0.0}, {}, [(0.0, a)]
    while q:
        d, t = heapq.heappop(q)
        if d > dist.get(t, 1e30):
            continue
        for u, c in adj[t]:
            if d + c < dist.get(u, 1e30):
                dist[u], prev[u] = d + c, t
                heapq.heappush(q, (d + c, u))
    path = [max(dist, key=dist.get)]
    while path[-1] != a:
        path.append(prev[path[-1]])
    return path[::-1]


def resample(pts, step):
    out = [pts[0]]
    for p, q in zip(pts, pts[1:]):
        n = max(1, int(math.dist(p, q) // step))
        out += [tuple(p[k] + (q[k] - p[k]) * i / n for k in range(3)) for i in range(1, n + 1)]
    return out


def smooth(pts, k=4):
    """moving average (the centroid chain zigzags across wide triangles)"""
    return [tuple(sum(pts[j][c] for j in range(max(0, i - k), min(len(pts), i + k + 1))) /
                  (min(len(pts), i + k + 1) - max(0, i - k)) for c in range(3)) for i in range(len(pts))]


def cover(az):
    """smallest set of directions (deg) with every observed azimuth within TOL: greedy interval cover on the circle,
    tried from every start bin -> [(centre, lo, hi)]"""
    obs = sorted({round(a) % 360 for a in az})
    if not obs:
        return []
    best = None
    for s in range(len(obs)):
        seq = [(a - obs[s]) % 360 for a in obs[s:] + obs[:s]]
        out, i = [], 0
        while i < len(seq):
            c = seq[i] + TOL
            j = i
            while j < len(seq) and seq[j] <= c + TOL:
                j += 1
            out.append(((c + obs[s]) % 360, (seq[i] + obs[s]) % 360, (seq[j - 1] + obs[s]) % 360))
            i = j
        if best is None or len(out) < len(best):
            best = out
    return best


def study(room, data, D):
    cen, adj, tris = floor_graph(data["sat"])
    rno = int(room[1:], 16)
    ds = [e for e in D.get(rno, {}).values()]
    ok = [n for n in range(len(cen)) if len(adj[n]) >= 6]   # open floor, not a cell squeezed against a wall
    starts = {}
    for e in ds:                                 # the point in front of the door (doors.approach: where the game puts Leon)
        x, y, z, _a = doors.approach(D, rno, e)
        if ok:
            starts[e["no"]] = (min(ok, key=lambda t: (cen[t][0] - x) ** 2 + 4 * (cen[t][1] - y) ** 2 + (cen[t][2] - z) ** 2), (x, y, z))
    paths = []
    nos = sorted(starts)
    for i in range(len(nos)):
        for j in range(i + 1, len(nos)):
            tr = dijkstra(adj, starts[nos[i]][0], starts[nos[j]][0])
            if tr:
                pts = smooth(resample([cen[t] for t in tr], SAMPLE / 2))[::2]
                paths.append({"from": nos[i], "to": nos[j], "pts": [[round(c) for c in p] for p in pts]})
    if not paths and ok:
        # fewer than two connected doors (a dead end, a door the AEV data does not give, or floors the grid splits): from
        # each door to the farthest point it reaches (and back, both directions are walked); no door at all: the longest
        # walk of the biggest floor (farthest from its best-connected cell, then farthest from there)
        seeds = [(starts[n][0], n) for n in nos]
        if not seeds:
            comp, best = {}, []
            for t in ok:
                if t in comp:
                    continue
                c, st = [], [t]
                comp[t] = 1
                while st:
                    x = st.pop()
                    c.append(x)
                    for u, _w in adj[x]:
                        if u not in comp:
                            comp[u] = 1
                            st.append(u)
                if len(c) > len(best):
                    best = c
            oks = set(ok)
            a = max((t for t in best if t in oks), key=lambda t: len(adj[t]), default=best[0])
            seeds = [(farthest(adj, a)[-1], "floor")]
        for a, n in seeds:
            tr = farthest(adj, a)
            if len(tr) > 1:
                pts = smooth(resample([cen[t] for t in tr], SAMPLE / 2))[::2]
                paths.append({"from": n, "to": "far", "pts": [[round(c) for c in p] for p in pts]})
    # objects
    objs = []
    for w in data["works"]:
        box = data["bins"].get((w["id"], w["binofs"])) if w["binofs"] is not None else None
        if not box:
            continue
        lo, hi = box
        sx, sy, sz = w["scale"]
        ay = w["ang"][1]
        c = [(lo[k] + hi[k]) / 2 * (sx, sy, sz)[k] for k in range(3)]
        ca, sa = math.cos(ay), math.sin(ay)
        cw = (w["pos"][0] + c[0] * ca + c[2] * sa, w["pos"][1] + c[1], w["pos"][2] - c[0] * sa + c[2] * ca)
        size = math.dist([lo[k] * (sx, sy, sz)[k] for k in range(3)], [hi[k] * (sx, sy, sz)[k] for k in range(3)])
        objs.append({"work": w["no"], "bin": w["bin"], "centre": cw, "yaw_deg": math.degrees(ay), "size": size,
                     "az": [], "el": [], "dist": [], "key": NAMES.get((w["id"], w["binofs"])),
                     "mc": [(lo[k] + hi[k]) / 2 for k in range(3)], "msize": math.dist(lo, hi)})
    for path in paths:
        P = path["pts"]
        for i, p in enumerate(P):
            q = P[min(len(P) - 1, i + 2)] if i + 2 < len(P) else p
            r = P[max(0, i - 2)]
            fx, fz = q[0] - r[0], q[2] - r[2]
            fl = math.hypot(fx, fz) or 1.0
            fx, fz = fx / fl, fz / fl
            for back in (1, -1):                 # both walking directions
                gx, gz = fx * back, fz * back
                cam = (p[0] - gx * CAM_BACK + gz * CAM_SIDE, p[1] + CAM_UP, p[2] - gz * CAM_BACK - gx * CAM_SIDE)
                for o in objs:
                    dx, dy, dz = o["centre"][0] - cam[0], o["centre"][1] - cam[1], o["centre"][2] - cam[2]
                    h = math.hypot(dx, dz)
                    if not BB_MIN <= h <= FAR:
                        continue
                    if (dx * gx + dz * gz) / h < math.cos(math.radians(H_FOV + LOOK_AROUND)):
                        continue
                    if o["size"] * 235.0 / h < 3.0:   # culled at runtime (under 3 px)
                        continue
                    # direction from the object to the camera, in the object's frame (0 = its +z, counter-clockwise)
                    az = (math.degrees(math.atan2(-dx, -dz)) - o["yaw_deg"]) % 360
                    o["az"].append(az)
                    o["el"].append(math.degrees(math.atan2(-dy, h)))
                    o["dist"].append(h)
    out = []
    for o in objs:
        if not o["az"]:
            continue
        if o["size"] > BB_MAX:
            continue
        bb = cover(o["az"])
        # switch angles: halfway between the covered ranges of neighbouring billboards (object frame, degrees)
        sw = [round(((h + ((l2 - h) % 360) / 2)) % 360, 1) for (_c, _l, h), (_c2, l2, _h2) in zip(bb, bb[1:] + bb[:1])] if len(bb) > 1 else []
        hist = [0] * BINS
        for a in o["az"]:
            hist[int(a * BINS / 360) % BINS] += 1
        out.append({"work": o["work"], "bin": o["bin"], "centre": [round(c) for c in o["centre"]], "yaw_deg": round(o["yaw_deg"], 1),
                    "size_mm": round(o["size"]), "samples": len(o["az"]), "dist_mm": [round(min(o["dist"])), round(max(o["dist"]))],
                    "elev_deg": [round(min(o["el"]), 1), round(max(o["el"]), 1)], "az_hist5": hist,
                    "billboards": [{"az_deg": round(c, 1), "covers": [round(l, 1), round(h, 1)]} for c, l, h in bb], "switch_deg": sw})
    # per model (one model can stand in several places, each turned): the views in the model's own frame
    models = {}
    for o in objs:
        if not o["az"] or o["size"] > BB_MAX or not o["key"]:
            continue
        g = models.setdefault(o["key"][0], {"k2": o["key"][1], "centre": [round(c, 1) for c in o["mc"]], "size_mm": round(o["msize"]), "az": [], "el": []})
        g["az"] += o["az"]
        g["el"] += o["el"]
    for name, g in models.items():
        views = []
        for c, l, h in cover(g["az"]):
            els = [e for a, e in zip(g["az"], g["el"]) if (a - l) % 360 <= (h - l) % 360]
            el = math.radians(sum(els) / len(els)) if els else 0.0
            a = math.radians(c)               # 0 = model +z, towards +x (as the azimuths above)
            views.append([round(math.cos(el) * math.sin(a), 4), round(math.sin(el), 4), round(math.cos(el) * math.cos(a), 4)])
        g["views"] = views
        g["samples"] = len(g.pop("az"))
        del g["el"]
    big = sum(1 for o in objs if o["size"] > BB_MAX)
    unseen = len(objs) - len(out) - big
    return {"room": room, "doors": [{"no": e["no"], "x": round(e["cx"]), "z": round(e["cz"]), "dst": "%x" % e["dst"]} for e in ds],
            "floor_tris": len(tris), "paths": paths, "objects": out, "models": models, "objects_not_seen_far": unseen, "objects_too_big": big,
            "params": {"bb_min_mm": BB_MIN, "tol_deg": TOL, "cam": [CAM_BACK, CAM_UP, CAM_SIDE], "fov_deg": H_FOV + LOOK_AROUND}}, tris


def svg(res, tris, path):
    xs = [p[0] for t in tris for p in t] or [0, 1]
    zs = [p[2] for t in tris for p in t] or [0, 1]
    x0, x1, z0, z1 = min(xs), max(xs), min(zs), max(zs)
    s = 900.0 / max(x1 - x0, z1 - z0, 1)
    X = lambda x: (x - x0) * s + 20
    Z = lambda z: (z - z0) * s + 20
    o = ['<svg xmlns="http://www.w3.org/2000/svg" width="%d" height="%d" style="background:#fff">' % (X(x1) + 40, Z(z1) + 40)]
    for t in tris:
        o.append('<polygon points="%s" fill="#ddd" stroke="none"/>' % " ".join("%.1f,%.1f" % (X(p[0]), Z(p[2])) for p in t))
    for p in res["paths"]:
        o.append('<polyline points="%s" fill="none" stroke="#2a6" stroke-width="1.5"/>' % " ".join("%.1f,%.1f" % (X(q[0]), Z(q[2])) for q in p["pts"]))
    for ob in res["objects"]:
        cx, cz = X(ob["centre"][0]), Z(ob["centre"][2])
        for b in ob["billboards"]:              # a tick per billboard direction (world frame)
            a = math.radians(b["az_deg"] + ob["yaw_deg"])
            o.append('<line x1="%.1f" y1="%.1f" x2="%.1f" y2="%.1f" stroke="#c33" stroke-width="1"/>' % (cx, cz, cx + 14 * math.sin(a), cz + 14 * math.cos(a)))
        o.append('<circle cx="%.1f" cy="%.1f" r="2.5" fill="#c33"/>' % (cx, cz))
    for d in res["doors"]:
        o.append('<rect x="%.1f" y="%.1f" width="8" height="8" fill="#26c"/><text x="%.1f" y="%.1f" font-size="11">%d</text>' % (X(d["x"]) - 4, Z(d["z"]) - 4, X(d["x"]) + 6, Z(d["z"]) - 6, d["no"]))
    o.append("</svg>")
    open(path, "w").write("\n".join(o))


def all_rooms():
    """every room file on the PS2 disc (rNNN)"""
    import ps2body
    return sorted(os.path.basename(p)[:-4] for p in ps2body.Ps2Disc().files if p.startswith("st"))


def door_room(r):
    """convert one room into conv_doors/ (its doors, for doors.py)"""
    out, sys.stdout = sys.stdout, open(os.devnull, "w")
    try:
        load([r], os.path.dirname(doors.ST1))
    finally:
        sys.stdout.close()
        sys.stdout = out


def main():
    rooms = sys.argv[1:]
    if rooms == ["all"]:
        rooms = all_rooms()
    if not rooms:
        print(__doc__)
        return 1
    os.makedirs(OUT, exist_ok=True)
    from multiprocessing import Pool
    with Pool() as p:
        p.map(door_room, [r for r in all_rooms() if r[1] == "1"], chunksize=1)
    with Pool(min(len(rooms), os.cpu_count() or 1)) as p:       # one room per process (conv and the study are pure Python)
        for line in p.imap_unordered(one, rooms):
            print(line, flush=True)


def one(r):
    """convert and study one room in this process -> its summary line"""
    ROOMDATA.clear(); NAMES.clear(); COUNT.clear(); CUTOUT.clear(); CUTSRC.clear()
    out = sys.stdout
    sys.stdout = open(os.devnull, "w")           # conv's own lines
    try:
        load([r])
    finally:
        sys.stdout.close()
        sys.stdout = out
    D = doors.doors()
    if True:
        data = next((v for k, v in ROOMDATA.items() if k.endswith(r + ".das")), None)
        if not data:
            return "viewpaths: %s: no data" % r
        res, tris = study(r, data, D)
        json.dump(res, open(os.path.join(OUT, r + ".json"), "w"), indent=0)
        svg(res, tris, os.path.join(OUT, r + ".svg"))
        nb = [len(o["billboards"]) for o in res["objects"]]
        return ("viewpaths: %s: %d placements, %d floor tris, %d doors, %d paths, %d objects seen past %.0f m (%d not, %d too big), billboards per object: %s" % (
            r, len(data["works"]), res["floor_tris"], len(res["doors"]), len(res["paths"]), len(res["objects"]), BB_MIN / 1000,
            res["objects_not_seen_far"], res["objects_too_big"], {k: nb.count(k) for k in sorted(set(nb))}))


if __name__ == "__main__":
    sys.exit(main())

#!/usr/bin/env python3
"""Triangle map (2026-11-20): top-down SVG of one frame's draws (gx/model_renderer.inl trisdump.txt) over the room layout (viewpaths.py).

usage: tdmap.py LOG ROOM OUT.svg
  LOG   game log with the frame's `tcam` / `tdump` / `tcull` lines (write the frame number into trisdump.txt in the game folder)
  ROOM  rNNN: build/viewpaths/rNNN.json gives the room objects (grey discs) and the walk paths (red)
Drawn instances: circles at the model matrix translation, area ~ triangles, colour = how it is drawn at this camera:
billboard green, mesh near blue, far orange, far2 yellow (a mesh's main level by part count), skinned red (dark red: LOD
body). Culled instances: crosses (dark grey: under ~3 px, light grey: outside the view). Hover a mark for its details.
Instances at the world origin (room meshes, their position is in the vertices) are listed below the map."""
import json
import math
import os
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", ".."))
COL = {"billboard": "#2a2", "skinned": "#d22", "skinned LOD": "#811", "near": "#36c", "far": "#e80", "far2": "#cb0"}


def read(log):
    cam, rows, culls, vis = None, [], [], {}
    for line in open(log, errors="replace"):
        line = line.split("stdout: ", 1)[-1].strip()
        w = line.split()
        if line.startswith("tcam"):
            cam = [float(w[1]), float(w[2]), float(w[3]), float(w[5]), float(w[6]), float(w[7])]
        elif line.startswith("tvis"):
            vis[int(w[1])] = int(w[2])
        elif line.startswith("tdump"):
            did = 0
            if w[1] == "id":
                did, w = int(w[2]), w[:1] + w[3:]
            lv = [int(v) for v in w[14:18]] if w[13] == "lv" else [1, 0, 0, 0]
            skin, bb = w[8] == "1", w[10] == "1"
            main = max(range(3), key=lambda i: lv[i])
            mode = "billboard" if bb else ("skinned LOD" if lv[1] else "skinned") if skin else ("near", "far", "far2")[main]
            pvs = len(w) > 21 and w[20] == "pvs" and w[21] in ("1", "2")   # 1: character, 2: rigid room candidate
            rows.append(dict(id=did, k2=w[1], x=float(w[2]), z=float(w[4]), tris=int(w[6]), depth=float(w[12]), lv=lv, mode=mode, pvs=pvs))
        elif line.startswith("tcull"):
            culls.append(dict(k2=w[1], x=float(w[2]), z=float(w[4]), why=w[5]))
    for r in rows:                               # pixels in the ID frame (gx.c idp_count); None: no ID frame in the log
        r["px"] = vis.get(r["id"]) if vis else None
    return cam, rows, culls


def main():
    log, room, out = sys.argv[1:4]
    cam, rows, culls = read(log)
    vp = json.load(open(os.path.join(ROOT, "build", "viewpaths", room + ".json")))
    names = {g["k2"]: n for n, g in vp["models"].items()}
    nm = lambda k2: names.get(int(k2, 16), k2)
    placed = [r for r in rows + culls if r["x"] or r["z"]]
    xs = [o["centre"][0] for o in vp["objects"]] + [r["x"] for r in placed] + [cam[0]]
    zs = [o["centre"][2] for o in vp["objects"]] + [r["z"] for r in placed] + [cam[2]]
    x0, x1, z0, z1 = min(xs) - 5000, max(xs) + 5000, min(zs) - 5000, max(zs) + 5000
    W = 1000
    s = W / (x1 - x0)
    H = int((z1 - z0) * s) + 1
    X = lambda x: (x - x0) * s
    Z = lambda z: (z - z0) * s                   # +z down the page
    o = ['<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 %d %d" width="100%%">' % (W, H + 220),
         '<rect width="%d" height="%d" fill="#f4f2ec"/>' % (W, H + 220)]
    for ob in vp["objects"]:
        o.append('<circle cx="%.1f" cy="%.1f" r="%.1f" fill="#ccc" fill-opacity="0.3" stroke="#aaa" stroke-width="0.5"/>' % (X(ob["centre"][0]), Z(ob["centre"][2]), max(1.5, ob["size_mm"] * s / 2)))
    for p in vp["paths"]:
        o.append('<polyline fill="none" stroke="#d00" stroke-width="1.2" stroke-opacity="0.7" points="%s"/>' % " ".join("%.1f,%.1f" % (X(q[0]), Z(q[2])) for q in p["pts"]))
    for c in culls:
        if c["x"] or c["z"]:
            x, z = X(c["x"]), Z(c["z"])
            o.append('<path d="M%.1f %.1fl5 5m0 -5l-5 5" stroke="%s" stroke-width="1.3"><title>%s culled (%s)</title></path>' % (
                x - 2.5, z - 2.5, "#666" if c["why"] == "small" else "#bbb", nm(c["k2"]), c["why"]))
    origin = []
    for r in sorted(rows, key=lambda r: -r["tris"]):
        if not r["x"] and not r["z"]:
            origin.append(r)
            continue
        occ = r["px"] == 0
        rad = max(2.5, math.sqrt(r["tris"]) * 0.35)
        o.append('<circle cx="%.1f" cy="%.1f" r="%.1f" fill="%s" fill-opacity="%s" stroke="%s" stroke-width="%s" %s><title>%s: %s, %d tris, depth %.0f, parts near/far/far2/culled %s, %s</title></circle>' % (
            X(r["x"]), Z(r["z"]), rad, COL[r["mode"]], "0.08" if occ else "0.6", COL[r["mode"]], "1.5" if occ else "0",
            'stroke-dasharray="3 2"' if occ else "", nm(r["k2"]), r["mode"], r["tris"], r["depth"], "/".join(map(str, r["lv"])),
            "occluded (0 pixels)" if occ else "%s pixels" % r["px"]))
        if r["pvs"]:
            o.append('<circle cx="%.1f" cy="%.1f" r="%.1f" fill="none" stroke="#a0c" stroke-width="2"/>' % (X(r["x"]), Z(r["z"]), rad + 2.5))
        if r["px"]:
            o.append('<text x="%.1f" y="%.1f" font-family="sans-serif" font-size="10" font-weight="bold" fill="#060" text-anchor="middle">&#10003;</text>' % (X(r["x"]), Z(r["z"]) + 3.5))
        if r["tris"] >= 800:
            o.append('<text x="%.1f" y="%.1f" font-family="sans-serif" font-size="9" fill="#222">%s %s %d</text>' % (X(r["x"]) + 7, Z(r["z"]) + 3, nm(r["k2"]), r["mode"], r["tris"]))
    cx, cz = X(cam[0]), Z(cam[2])
    fx, fz = cam[3], cam[5]
    n = math.hypot(fx, fz) or 1
    fx, fz = fx / n, fz / n
    for a in (-0.6, 0.6):                        # ~70 degree view cone, 60 m long
        c, sn = math.cos(a), math.sin(a)
        o.append('<line x1="%.1f" y1="%.1f" x2="%.1f" y2="%.1f" stroke="#000" stroke-width="1"/>' % (cx, cz, cx + (fx * c - fz * sn) * 60000 * s, cz + (fx * sn + fz * c) * 60000 * s))
    o.append('<circle cx="%.1f" cy="%.1f" r="5" fill="#000"/>' % (cx, cz))
    modes = {}
    for r in rows:
        m = modes.setdefault(r["mode"], [0, 0])
        m[0] += 1
        m[1] += r["tris"]
    tot = sum(r["tris"] for r in rows)
    lines = ["%d draws, %d tris. By mode (instances / tris): " % (len(rows), tot) + ", ".join("%s %d / %d" % (k, v[0], v[1]) for k, v in sorted(modes.items(), key=lambda x: -x[1][1])),
             "visible (check mark, pixels in the ID frame): %d draws / %d tris; occluded (dashed, drawn but 0 pixels): %d draws / %d tris" % (
                 sum(1 for r in rows if r["px"]), sum(r["tris"] for r in rows if r["px"]), sum(1 for r in rows if r["px"] == 0), sum(r["tris"] for r in rows if r["px"] == 0)),
             "occlusion bake (pvsdry.txt): %d draws / %d tris hidden (purple ring); of those visible in the ID frame (must be 0): %d" % (
                 sum(1 for r in rows if r["pvs"]), sum(r["tris"] for r in rows if r["pvs"]), sum(1 for r in rows if r["pvs"] and r["px"])),
             "culled: %d under 3 px (dark x), %d outside the view (light x)" % (sum(c["why"] == "small" for c in culls), sum(c["why"] != "small" for c in culls)),
             "colours: billboard green, near blue, far orange, far2 yellow, skinned red / dark red (LOD body); circle area ~ tris",
             "camera (black) %.0f %.0f %.0f with a 70 degree, 60 m cone; grey discs = room objects; red lines = walk paths" % tuple(cam[:3]),
             "room meshes at the world origin (not on the map): " + ", ".join("%s %s %d" % (nm(r["k2"]), r["mode"], r["tris"]) for r in origin[:8])]
    y = H + 22
    for t in lines:
        o.append('<text x="10" y="%d" font-family="sans-serif" font-size="13" fill="#222">%s</text>' % (y, t))
        y += 20
    o.append("</svg>")
    open(out, "w").write("\n".join(o))
    print("tdmap: %s (%d draws, %d tris, %d culled; pvs hidden %d, of them visible %d)" % (out, len(rows), tot, len(culls), sum(1 for r in rows if r["pvs"]), sum(1 for r in rows if r["pvs"] and r["px"])))


if __name__ == "__main__":
    main()

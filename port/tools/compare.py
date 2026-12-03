#!/usr/bin/env python3
"""Port vs Dolphin, room by room, unattended.
  compare.py port    [ROOMS] [--secs 14] [--no-link]  PPSSPP tour (tour.py), a framebuffer shot at each spawn -> build/cmp/port/rNNN.tga
  compare.py dolphin [ROOMS] [--force]                 Dolphin debug-menu spawn shots (suite.py refs) -> build/ref/dolphin/rNNN.png
  compare.py report  [ROOMS]                           metrics + pair sheets -> build/cmp/report/
  compare.py all     [ROOMS]                           port, dolphin, report
ROOMS: room codes (r100 r20a), --stage N or --from rNNN; default all 121 rooms of stages 1-4.
Dolphin takes keyboard focus (~1.5 min a room): leave the Mac alone while it runs.
Both sides start at the roominfo spawn point. Dolphin runs with ENEMY SET and SCENARIO off; the port tour jumps by door
with both on, so enemies and event props can differ.
Metrics (96x54 grey, Dolphin cropped to the same 16:9 picture): black = share of near-black pixels, luma = mean
brightness, edge = correlation of the edge maps (same view and geometry -> high). Flags: BLACK (port has >10 points more
black), DARK / BRIGHT (mean luma off by more than x1.6), STRUCT (edge correlation < 0.3)."""
import argparse, glob, os, shutil, struct, subprocess, sys, tempfile
sys.path.insert(0, os.path.dirname(__file__))
import suite, tour

ROOT = tour.ROOT
PORT = os.path.join(ROOT, "build/cmp/port")
REPORT = os.path.join(ROOT, "build/cmp/report")
W, H = 96, 54


def rooms_of(a):
    return tour.select(a.stage, a.start, a.rooms or None)


def do_port(sp, secs, link):
    for f in glob.glob(os.path.join(tour.GAME, "shot_*.tga")):
        os.remove(f)
    tour.run_all(sp, secs, link, shots=tour.SPAWN_SHOT)
    os.makedirs(PORT, exist_ok=True)
    got = 0
    for code, (fr,) in tour.jump_frames(sp, secs).items():
        src = os.path.join(tour.GAME, "shot_%05u.tga" % fr)
        if os.path.exists(src):
            shutil.move(src, os.path.join(PORT, "r%03x.tga" % code)); got += 1
        else:
            print("no shot for r%03x (frame %d)" % (code, fr))
    print("port: %d of %d shots in %s" % (got, len(sp), PORT))


def do_dolphin(sp, force):
    suite.refs(["r%03x" % s[0] for s in sp], force)


def grey(path, crop):
    """96x54 luma list of an image; crop = fractions l,t,r,b"""
    w, h = (int(x.split()[-1]) for x in subprocess.run(["sips", "-g", "pixelWidth", "-g", "pixelHeight", path],
                                                         capture_output=True, text=True).stdout.splitlines()[1:3])
    l, t, r, b = (float(x) for x in crop.split(","))
    with tempfile.TemporaryDirectory() as d:
        a, o = os.path.join(d, "a.bmp"), os.path.join(d, "b.bmp")
        subprocess.run(["sips", "-s", "format", "bmp", "-c", str(int((b - t) * h)), str(int((r - l) * w)),
                        "--cropOffset", str(int(t * h)), str(int(l * w)), path, "--out", a], capture_output=True, check=True)
        subprocess.run(["sips", "-z", str(H), str(W), a, "--out", o], capture_output=True, check=True)
        d = open(o, "rb").read()
    off, bw, bh, bpp = struct.unpack_from("<I", d, 10)[0], *struct.unpack_from("<iiH", d, 18)[:2], struct.unpack_from("<H", d, 28)[0]
    n, stride = bpp // 8, (abs(bw) * bpp // 8 + 3) & ~3
    rows = range(abs(bh)) if bh < 0 else range(abs(bh) - 1, -1, -1)
    out = []
    for y in rows:
        p = off + y * stride
        for x in range(abs(bw)):
            bb, g, rr = d[p + x * n], d[p + x * n + 1], d[p + x * n + 2]
            out.append(0.299 * rr + 0.587 * g + 0.114 * bb)
    return out


def edges(g):
    e = []
    for y in range(1, H - 1):
        for x in range(1, W - 1):
            i = y * W + x
            e.append(abs(g[i + 1] - g[i - 1]) + abs(g[i + W] - g[i - W]))
    return e


def corr(a, b):
    n = len(a); ma, mb = sum(a) / n, sum(b) / n
    sab = sum((x - ma) * (y - mb) for x, y in zip(a, b))
    saa = sum((x - ma) ** 2 for x in a); sbb = sum((y - mb) ** 2 for y in b)
    return sab / (saa * sbb) ** 0.5 if saa and sbb else 0.0


def metrics(port, dol):
    p, d = grey(port, "0,0,1,1"), grey(dol, suite.DOL_CROP)
    bp, bd = sum(v < 20 for v in p) / len(p), sum(v < 20 for v in d) / len(d)
    lp, ld = sum(p) / len(p), sum(d) / len(d)
    ec = corr(edges(p), edges(d))
    flags = []
    if bp - bd > 0.10: flags.append("BLACK")
    if ld and lp / ld < 1 / 1.6: flags.append("DARK")
    if ld and lp / ld > 1.6: flags.append("BRIGHT")
    if ec < 0.3: flags.append("STRUCT")
    return dict(black_port=bp, black_dol=bd, luma_port=lp, luma_dol=ld, edge=ec, flags=flags)


def do_report(sp):
    os.makedirs(REPORT, exist_ok=True)
    rows, missing = [], []
    for code, *_ in sp:
        n = "r%03x" % code
        pp, dp = os.path.join(PORT, n + ".tga"), suite.refpath(n)
        if not (os.path.exists(pp) and os.path.exists(dp)):
            missing.append(n + ("" if os.path.exists(pp) else " port") + ("" if os.path.exists(dp) else " dolphin"))
            continue
        rows.append((n, pp, dp, metrics(pp, dp)))
    rows.sort(key=lambda r: (-len(r[3]["flags"]), r[3]["edge"]))
    md = ["# Port vs Dolphin", "", "| room | flags | edge corr | black port / dolphin | luma port / dolphin |", "|---|---|---|---|---|"]
    for n, _, _, m in rows:
        md.append("| %s | %s | %.2f | %.0f%% / %.0f%% | %.0f / %.0f |" % (n, " ".join(m["flags"]) or "ok", m["edge"],
                  100 * m["black_port"], 100 * m["black_dol"], m["luma_port"], m["luma_dol"]))
    if missing:
        md += ["", "Missing: " + ", ".join(missing)]
    sheets = []
    for k in range(0, len(rows), 12):                     # 12 pairs a sheet, worst first
        out = os.path.join(REPORT, "pairs_%02d.jpg" % (k // 12))
        items = []
        for n, pp, dp, m in rows[k:k + 12]:
            items += ["%s|%s Dolphin|%s" % (dp, n, suite.DOL_CROP),
                      "%s|%s port %s edge %.2f|0,0,1,1" % (pp, n, " ".join(m["flags"]) or "ok", m["edge"])]
        subprocess.run([os.path.join(ROOT, "build/bin/tile"), out, "2", "480"] + items, check=True)
        sheets.append(os.path.basename(out))
    md += ["", "Sheets (worst first): " + ", ".join(sheets)]
    open(os.path.join(REPORT, "report.md"), "w").write("\n".join(md) + "\n")
    bad = sum(1 for r in rows if r[3]["flags"])
    print("report: %d rooms compared, %d flagged, %d missing -> %s" % (len(rows), bad, len(missing), os.path.join(REPORT, "report.md")))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("cmd", choices=["port", "dolphin", "report", "all"])
    ap.add_argument("rooms", nargs="*")
    ap.add_argument("--stage", type=int)
    ap.add_argument("--from", dest="start")
    ap.add_argument("--secs", type=int, default=14, help="port: seconds per room (load + shot + short walk)")
    ap.add_argument("--no-link", action="store_true")
    ap.add_argument("--force", action="store_true", help="dolphin: retake existing refs")
    a = ap.parse_args()
    sp = rooms_of(a)
    if a.cmd in ("port", "all"):
        do_port(sp, max(a.secs, 12), not a.no_link)
    if a.cmd in ("dolphin", "all"):
        do_dolphin(sp, a.force)
    if a.cmd in ("report", "all"):
        do_report(sp)


if __name__ == "__main__":
    main()

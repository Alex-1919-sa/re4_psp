#!/usr/bin/env python3
"""Room sweep: every room of stages 1-4, start at the roominfo spawn, walk forward 5 s, two shots while walking
(1 s and 4 s into the walk), the same timing on the port and on Dolphin.
  sweep.py port [--out gc_assets] [ROOMS] [--no-link]   one PPSSPP boot (tour.py)  -> build/screenshots/OUT/rNNN_a.png, _b.png
  sweep.py dolphin [ROOMS] [--force]                    one Dolphin boot a room   -> build/screenshots/reference/rNNN_a.png, _b.png
  sweep.py sheet                                        build/screenshots/contact_sheet.jpg (+ contact_sheet_stageN.jpg)
ROOMS: room codes (r100 r20a), --stage N or --from rNNN.
Port: door jump with enemies and scenario on; Dolphin: debug menu, ENEMY SET and SCENARIO off (enemies can differ).
Dolphin takes keyboard focus (~1.5 min a room, ~3 h for all): leave the Mac alone while it runs.
Sheet rows: one room; columns Dolphin a, b | gc_assets a, b | ps2_assets a, b (missing cells say so)."""
import argparse, glob, os, shutil, subprocess, sys
sys.path.insert(0, os.path.dirname(__file__))
import suite, tour

ROOT = tour.ROOT
SHOTS = os.path.join(ROOT, "build/screenshots")
SECS = 20
SETS = ("reference", "gc_assets", "ps2_assets")


def png(src, dst):
    subprocess.run(["sips", "-s", "format", "png", src, "--out", dst], capture_output=True, check=True)


def do_port(sp, out, link):
    for f in glob.glob(os.path.join(tour.GAME, "shot_*.tga")):
        os.remove(f)
    d = os.path.join(SHOTS, out)
    os.makedirs(d, exist_ok=True)
    got = [0]

    def collect(seg):                     # shot frames restart with each boot
        for code, frames in tour.jump_frames(seg, SECS, tour.WALK_SHOTS).items():
            for suf, fr in zip("ab", frames):
                src = os.path.join(tour.GAME, "shot_%05u.tga" % fr)
                if os.path.exists(src):
                    png(src, os.path.join(d, "r%03x_%s.png" % (code, suf))); os.remove(src); got[0] += 1
        for f in glob.glob(os.path.join(tour.GAME, "shot_*.tga")):
            os.remove(f)

    tour.run_all(sp, SECS, link, shots=tour.WALK_SHOTS, log="build/run/sweep_%s.log" % out, each=collect)
    print("port: %d of %d shots in %s" % (got[0], 2 * len(sp), d))


def do_dolphin(sp, force):
    d = os.path.join(SHOTS, "reference")
    os.makedirs(d, exist_ok=True)
    print("Dolphin takes keyboard focus for ~1.5 min per room; do not touch the keyboard.", flush=True)
    stages = suite.stage_table()
    for code, *_ in sp:
        n = "r%03x" % code
        if not force and os.path.exists(os.path.join(d, n + "_b.png")):
            continue
        suite.dol_scene(n, "sweep_" + n, stages, {"WALK_SHOTS": "1 4"})
        subprocess.run("pkill -f 'Dolphin.app/Contents/MacOS/Dolphin'", shell=True)
        for suf in "ab":
            s = os.path.join(ROOT, "build/cmp/sweep_%s_%s.png" % (n, suf))
            if os.path.exists(s):
                shutil.move(s, os.path.join(d, "%s_%s.png" % (n, suf)))
            else:
                print("no Dolphin shot %s_%s" % (n, suf))
        for s in glob.glob(os.path.join(ROOT, "build/cmp/sweep_%s*.png" % n)):
            os.remove(s)


def sheet(sp, out):
    items = []
    for code, *_ in sp:
        n = "r%03x" % code
        for st in SETS:
            for suf, when in (("a", "1 s"), ("b", "4 s")):
                crop = suite.DOL_CROP if st == "reference" else "0,0,1,1"
                items.append("%s|%s %s %s|%s" % (os.path.join(SHOTS, st, "%s_%s.png" % (n, suf)), n, st, when, crop))
    subprocess.run([os.path.join(ROOT, "build/bin/tile"), out, "6", "320"] + items, check=True)
    print(out)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("cmd", choices=["port", "dolphin", "sheet"])
    ap.add_argument("rooms", nargs="*")
    ap.add_argument("--out", default="gc_assets", choices=["gc_assets", "ps2_assets"])
    ap.add_argument("--stage", type=int)
    ap.add_argument("--from", dest="start")
    ap.add_argument("--no-link", action="store_true")
    ap.add_argument("--force", action="store_true", help="dolphin: retake rooms that have shots")
    a = ap.parse_args()
    sp = tour.select(a.stage, a.start, a.rooms or None)
    if a.cmd == "port":
        do_port(sp, a.out, not a.no_link)
    elif a.cmd == "dolphin":
        do_dolphin(sp, a.force)
    else:
        os.makedirs(SHOTS, exist_ok=True)
        sheet(sp, os.path.join(SHOTS, "contact_sheet.jpg"))
        for st in range(1, 5):
            sheet([s for s in sp if s[0] >> 8 == st], os.path.join(SHOTS, "contact_sheet_stage%d.jpg" % st))


if __name__ == "__main__":
    main()

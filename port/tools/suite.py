#!/usr/bin/env python3
"""PSP build test suite: build -> run scenes in PPSSPP -> screenshots + checks -> contact sheet + fps report.

  suite.py run  [--set smoke|rooms|full] [--no-build] [SCENE...]   build + PPSSPP pass, report in build/suite/latest/
  suite.py refs [--force] [SCENE...]                               Dolphin reference shots, once, to build/ref/dolphin/
  suite.py list

Scenes: "r1xx" = debug-menu room spawn (enemies + scenario off, no stick input), identical pad sequence for
PPSSPP and Dolphin, so the two can be compared. Any other name is an existing check (port/tools/checks/NAME.json,
PPSSPP only: it uses teleports Dolphin cannot do). PPSSPP fps is in PSP time, relative only (see CLAUDE.md)."""
import argparse, glob, json, os, re, shutil, subprocess, sys, time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import check, conv, rooms                       # check.py: run/evaluate; rooms.py: debug-menu key model

ROOT = check.ROOT
GAME = check.GAME
SUITE = os.path.join(ROOT, "build/suite")
REF = os.path.join(ROOT, "build/ref/dolphin")
GEN = os.path.join(HERE, "checks/suite")        # generated scene files (checks/suite/NAME.json / .input)
SETS = {
    "smoke": ["r100", "r101"],
    "rooms": ["r100", "r101", "r102", "r105", "r10a"],
    "levels": ["r101", "r10a", "r10d", "r208", "r218", "r225", "r30a", "r310"],   # stages 1-3, all with a non-zero Dolphin menu step (0 steps shows a stale room)     # stages 0-3, both discs
    "full": ["r100", "r101", "r102", "r105", "r10a", "G1.1-village-entry", "G1.1-village-spot2",
             "G2.1-village-fps", "G4.1-ui-screens"],
}
DOLPHIN_START = 0x100        # dol_scene.sh: the Dolphin debug menu starts on stage 1, room 0x00 (user, 2026-11-20)
PPSSPP_CROP = "0,0.061,1,0.967"   # PPSSPP window: title bar + letterbox removed, 16:9 game picture
DOL_CROP = os.environ.get("DOL_CROP", "0.018,0.181,0.9565,0.862")   # 16:9 inside the 4:3 Dolphin window (1678x1300): the lit 3D area, no title bar / debug bars
STALE = ["input.txt", "gxdbg.txt", "title.txt", "sound.txt", "nrvar.txt", "gebusy.txt", "cachedlist.txt", "holes.txt"]


def is_room(n):
    return re.fullmatch(r"r[0-9a-f]{3}", n) is not None


def stage_table():
    d = bytearray(conv.Disc(rooms.DISC1).file("debug/roominfo.dat"))
    return rooms.read_stages(d)


def room_index(stages, code):
    st = code >> 8
    f = rooms.firsts(stages[st])
    for idx in f:
        if stages[st][idx] == code:
            return st, idx, f
    sys.exit("room %03x is not a distinct room of stage %d" % (code, st))


def gen_room(name):
    """pad script + check json for a debug-menu room spawn; returns the check name"""
    code = int(name[1:], 16)
    stages = stage_table()
    st, idx, _ = room_index(stages, code)
    ev = rooms.build(stages, st, idx) + ["DOWN"] * 4 + ["RIGHT"] + ["DOWN"] * 3 + ["RIGHT"]   # ENEMY SET off, SCENARIO off
    lines = ["%d %s %d" % (rooms.FIRST + rooms.GAP * i, e, rooms.HOLD) for i, e in enumerate(ev)]
    lines.append("%d START %d" % (rooms.FIRST + rooms.GAP * len(ev) + 30, rooms.HOLD))
    os.makedirs(GEN, exist_ok=True)
    inp = "port/tools/checks/suite/S-%s.input" % name
    open(os.path.join(ROOT, inp), "w").write("\n".join(lines) + "\n")
    t = {"name": "S-" + name, "input": inp, "gxdbg": None, "seconds": 130, "shots": {"first": 70, "every": 10},
         "log_expect": [{"re": "gx: room r(%03x)" % code}], "fps_min": None, "pixel": []}
    json.dump(t, open(os.path.join(GEN, "S-%s.json" % name), "w"), indent=1)
    return "suite/S-" + name


def clean_game_dir():
    for n in STALE:
        p = os.path.join(GAME, n)
        if os.path.exists(p):
            os.remove(p)
    link = os.path.join(GAME, "disc")
    if os.path.realpath(link) != os.path.realpath(os.path.join(ROOT, "build/disc_snd")):   # the only converted disc (user, 2026-11-20)
        sys.exit("PPSSPP game folder: disc does not link to build/disc_snd (%s)" % os.path.realpath(link))


def build():
    for cmd, log in ((["python3", "port/tools/build.py", "-j", "10"], "build/run_build.txt"),
                     (["python3", "port/tools/link.py"], "build/run_link.txt")):
        with open(os.path.join(ROOT, log), "w") as f:
            if subprocess.run(cmd, cwd=ROOT, stdout=f, stderr=subprocess.STDOUT).returncode:
                print(subprocess.run(["tail", "-20", log], cwd=ROOT, capture_output=True, text=True).stdout)
                sys.exit("build step failed: " + " ".join(cmd))
    shutil.copyfile(os.path.join(ROOT, "build/link/EBOOT.PBP"), os.path.join(GAME, "EBOOT.PBP"))


def fps_samples(log):
    """fps from the 'gx: frame N: F fps' lines once the native renderer draws (first 'nr: per 120 frames' line with
    tris > 0), first sample dropped; scenes without one (menus) count from frame 600"""
    game = [l.split("stdout: ", 1)[1].rstrip("\r") for l in open(log, errors="replace") if "stdout: " in l]
    start = next((i for i, g in enumerate(game) if (m := re.search(r"([\d.]+) tris/frame", g)) and float(m.group(1)) > 0), None)
    fr = [(i, int(m.group(1)), float(m.group(2))) for i, g in enumerate(game)
          if (m := re.match(r"gx: frame (\d+): ([\d.]+) fps", g))]
    if start is None:
        return [f for _, n, f in fr if n > 600]
    return [f for i, _, f in fr if i > start][1:]


TRI_LIMIT = 50000          # user rule (2026-11-15): never more than 50k triangles on screen


def tri_samples(log):
    """triangles per frame from the 'nr: per 120 frames ... N tris/frame' lines"""
    return [int(m.group(1)) for l in open(log, errors="replace") if "stdout: nr: per" in l
            and (m := re.search(r"(\d+) tris/frame", l))]


def tile(out, cols, cell, items):
    subprocess.run([os.path.join(ROOT, "build/bin/tile"), out, str(cols), str(cell)] + items, check=True)


def refpath(n, suffix=""):
    return os.path.join(REF, n + suffix + ".png")


def run_suite(names, do_build):
    for t in ("tile", "winid"):
        if not os.path.exists(os.path.join(ROOT, "build/bin", t)):
            sys.exit("build/bin/%s missing: run port/tools/setup.sh" % t)
    stamp = time.strftime("%Y%m%d-%H%M%S")
    out = os.path.join(SUITE, stamp)
    os.makedirs(out)
    clean_game_dir()
    if do_build:
        print("build + link ...", flush=True)
        build()
    shutil.copyfile(os.path.join(ROOT, "build/link/EBOOT.PBP"), os.path.join(GAME, "EBOOT.PBP"))   # --no-build: still run the latest link
    res = []
    for n in names:
        cname = gen_room(n) if is_room(n) else n
        print("scene %s ..." % n, flush=True)
        t0 = time.time()
        fails = check.run(cname)
        clean_game_dir()
        src = os.path.join(ROOT, "build/run/check_%s" % cname.replace("/", "/"))
        dst = os.path.join(out, n)
        os.makedirs(dst, exist_ok=True)
        shots = sorted(glob.glob(os.path.join(src, "s*.png")))
        kept = []
        for s in shots:                 # jpg copies: the PNGs are ~4.5 MB each and the disk is tight
            j = os.path.join(dst, os.path.basename(s)[:-4] + ".jpg")
            subprocess.run(["sips", "-s", "format", "jpeg", "-s", "formatOptions", "85", s, "--out", j],
                           stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            kept.append(j)
        log = os.path.join(ROOT, "build/run/check_%s.log" % cname)
        if os.path.exists(log):
            shutil.copy(log, os.path.join(dst, "ppsspp.log"))
        fps = fps_samples(log) if os.path.exists(log) else []
        tris = max(tri_samples(log), default=0) if os.path.exists(log) else 0
        if tris > TRI_LIMIT:
            fails.append("%d triangles per frame > %d" % (tris, TRI_LIMIT))
        res.append({"name": n, "fails": fails, "fps": fps, "tris": tris, "shots": kept,
                    "ref": refpath(n) if os.path.exists(refpath(n)) else None, "secs": int(time.time() - t0)})
        if shots:
            tile(os.path.join(dst, "strip.jpg"), 4, 480,
                 ["%s|%s|%s" % (s, os.path.basename(s)[:-4], PPSSPP_CROP) for s in res[-1]["shots"]])
        check.report(cname, fails)
    subprocess.run("pkill -f 'PPSSPPSDL.*--log=build/run'", shell=True)
    clean_game_dir()
    report(out, stamp, res)


def report(out, stamp, res):
    items = []
    for r in res:
        avg = sum(r["fps"]) / len(r["fps"]) if r["fps"] else 0
        verdict = "PASS" if not r["fails"] and r["shots"] else "FAIL"
        lab = "%s %s  avg %.1f fps  min %.1f  %dk tris" % (r["name"], verdict, avg, min(r["fps"], default=0), r.get("tris", 0) // 1000)
        last = r["shots"][-1] if r["shots"] else "none"
        items.append("%s|%s|%s" % (r["ref"] or "none", "Dolphin ref " + r["name"] if r["ref"] else "no Dolphin ref (PPSSPP only)",
                                    DOL_CROP))
        items.append("%s|%s|%s" % (last, lab, PPSSPP_CROP))
    tile(os.path.join(out, "contact_sheet.jpg"), 2, 900, items)   # one scene per row, top to bottom: Dolphin ref | PSP
    allf = [f for r in res for f in r["fps"]]
    avg = sum(allf) / len(allf) if allf else 0
    git = subprocess.run("git rev-parse --short HEAD; git status --porcelain | wc -l", shell=True, cwd=ROOT,
                         capture_output=True, text=True).stdout.split()
    md5 = subprocess.run(["md5", "-q", os.path.join(ROOT, "build/link/EBOOT.PBP")], capture_output=True, text=True).stdout.strip()
    L = ["# PSP suite %s" % stamp, "",
         "build: git %s (%s files modified), EBOOT md5 %s" % (git[0], git[1], md5[:12]),
         "fps = PSP time as logged by the port, PPSSPP at its configured clock: relative only, not device performance.", "",
         "| scene | result | avg fps | min fps | max tris | samples | secs | Dolphin ref |", "|---|---|---|---|---|---|---|---|"]
    for r in res:
        f = r["fps"]
        L.append("| %s | %s | %.1f | %.1f | %d | %d | %d | %s |" % (
            r["name"], "PASS" if not r["fails"] and r["shots"] else "FAIL", sum(f) / len(f) if f else 0, min(f, default=0),
            r.get("tris", 0), len(f), r["secs"], "yes" if r["ref"] else "no"))
    L += ["", "**Average fps over all samples: %.1f** (%d samples, %d scenes, %d failed)" % (
        avg, len(allf), len(res), sum(1 for r in res if r["fails"] or not r["shots"])), ""]
    for r in res:
        for fl in r["fails"]:
            L.append("- FAIL %s: %s" % (r["name"], fl))
    L += ["", "Contact sheet: contact_sheet.jpg (Dolphin ref left, PPSSPP last shot right). Per scene: NAME/strip.jpg, NAME/s*.jpg, NAME/ppsspp.log."]
    open(os.path.join(out, "report.md"), "w").write("\n".join(L) + "\n")
    latest = os.path.join(SUITE, "latest")
    if os.path.lexists(latest):
        os.remove(latest)
    os.symlink(stamp, latest)
    with open(os.path.join(SUITE, "history.txt"), "a") as h:
        h.write("%s git %s+%s  avg %.1f fps  %d scenes  %d failed\n" % (
            stamp, git[0], git[1], avg, len(res), sum(1 for r in res if r["fails"] or not r["shots"])))
    print("\n".join(L))
    print("\nreport: %s/report.md" % out)


def resheet(d):
    """rebuild report + contact sheet of a finished run dir (shots, ppsspp.log, old report.md for PASS/FAIL)"""
    d = os.path.realpath(d)
    old = "".join(open(f).read() for f in [os.path.join(d, "report.md")] +
                  sorted(glob.glob(os.path.join(SUITE, "*/report.md")), reverse=True))   # rows of scenes copied in from other runs
    res = []
    for sc in sorted(x for x in os.listdir(d) if os.path.isdir(os.path.join(d, x))):
        fails = [] if re.search(r"\| %s \| PASS " % re.escape(sc), old) else ["see earlier report"]
        log = os.path.join(d, sc, "ppsspp.log")
        res.append({"name": sc, "fails": fails, "fps": fps_samples(log) if os.path.exists(log) else [],
                    "tris": max(tri_samples(log), default=0) if os.path.exists(log) else 0,
                    "shots": sorted(glob.glob(os.path.join(d, sc, "s[0-9][0-9].jpg"))),
                    "ref": refpath(sc) if os.path.exists(refpath(sc)) else None, "secs": 0})
    report(d, os.path.basename(d), res)


def dol_scene(n, name, stages=None, env=None):
    """Dolphin debug menu -> room n at its spawn (dol_scene.sh); shots build/cmp/NAME*.png; returns the room steps"""
    stages = stages or stage_table()
    code = int(n[1:], 16)
    st, idx, f = room_index(stages, code)
    skey, sk = rooms.moves(len(stages), 1, st)          # Dolphin menu starts on stage 1, room DOLPHIN_START
    ssteps = sk if skey == "RIGHT" else -sk
    _, _, df = room_index(stages, DOLPHIN_START)
    cur = df.index(stages[1].index(DOLPHIN_START)) if st == 1 else 0
    key, k = rooms.moves(len(f), cur, f.index(idx))
    steps = (k if key == "RIGHT" else -k)
    disc = 2 if st == 3 or code == 0x22C else 1
    subprocess.run([os.path.join(HERE, "mac/dol_scene.sh"), str(steps), name, "45", str(ssteps), str(disc)], cwd=ROOT,
                   env=dict(os.environ, **(env or {})))
    return steps


def refs(names, force):
    stages = stage_table()
    os.makedirs(REF, exist_ok=True)
    os.makedirs(os.path.join(ROOT, "build/cmp"), exist_ok=True)
    print("Dolphin takes keyboard focus for ~1.5 min per scene; do not touch the keyboard.", flush=True)
    for n in names:
        if not is_room(n):
            print("skip %s: not a room scene (no Dolphin recipe)" % n)
            continue
        if os.path.exists(refpath(n)) and not force:
            print("have %s" % refpath(n))
            continue
        steps = dol_scene(n, "suite_" + n, stages)
        subprocess.run("pkill -f 'Dolphin.app/Contents/MacOS/Dolphin'", shell=True)
        for suf in ("", "_menu"):
            s = os.path.join(ROOT, "build/cmp/suite_%s%s.png" % (n, suf))
            if os.path.exists(s):
                shutil.copy(s, refpath(n, suf))
        print("ref %s (room steps %+d): %s" % (n, steps, refpath(n)))


def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)
    r = sub.add_parser("run"); r.add_argument("scenes", nargs="*"); r.add_argument("--set", default="smoke")
    r.add_argument("--no-build", action="store_true")
    d = sub.add_parser("refs"); d.add_argument("scenes", nargs="*"); d.add_argument("--set", default="rooms")
    d.add_argument("--force", action="store_true")
    sub.add_parser("list")
    sub.add_parser("sheet").add_argument("dir", nargs="?", default=os.path.join(SUITE, "latest"))
    a = ap.parse_args()
    if a.cmd == "sheet":
        return resheet(a.dir)
    if a.cmd == "list":
        for k, v in SETS.items():
            print(k, " ".join(v))
        return
    names = a.scenes or SETS[a.set]
    if a.cmd == "run":
        run_suite(names, not a.no_build)
    else:
        refs(names, a.force)


if __name__ == "__main__":
    main()

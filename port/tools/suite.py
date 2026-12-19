#!/usr/bin/env python3
"""PSP build test suite: build -> run scenes in PPSSPP -> screenshots + checks -> contact sheet + fps report.

  suite.py run  [--set smoke|rooms|full] [--no-build] [SCENE...]   build + PPSSPP pass, report in build/suite/latest/
  suite.py list

Scenes: "r1xx" = debug-menu room spawn (enemies + scenario off, no stick input). Any other name is an existing check
(port/tools/checks/NAME.json). PPSSPP fps is in PSP time, relative only (docs/performance.md)."""
import argparse, glob, json, os, re, shutil, subprocess, sys, time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import check, conv, rooms                       # check.py: run/evaluate; rooms.py: debug-menu key model

ROOT = check.ROOT
GAME = check.GAME
SUITE = os.path.join(ROOT, "build/suite")
GEN = os.path.join(HERE, "checks/suite")        # generated scene files (checks/suite/NAME.json / .input)
SETS = {
    "smoke": ["r100", "r101"],
    "rooms": ["r100", "r101", "r102", "r105", "r10a"],
    "levels": ["r101", "r10a", "r10d", "r208", "r218", "r225", "r30a", "r310"],   # stages 1-3
    "full": ["r100", "r101", "r102", "r105", "r10a", "G1.1-village-entry", "G1.1-village-spot2",
             "G2.1-village-fps", "G4.1-ui-screens"],
}
PPSSPP_CROP = "0,0.061,1,0.967"   # PPSSPP window: title bar + letterbox removed, 16:9 game picture
STALE = ["input.txt", "gxdbg.txt", "title.txt", "sound.txt", "nrvar.txt", "gebusy.txt", "cachedlist.txt", "holes.txt"]


def is_room(n):
    return re.fullmatch(r"r[0-9a-f]{3}", n) is not None


def stage_table():
    d = bytearray(rooms.roominfo())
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
    if os.path.realpath(link) != os.path.realpath(os.path.join(ROOT, "build/disc_act")):   # the only converted disc: PS2 assets (user, 2026-12-11)
        sys.exit("PPSSPP game folder: disc does not link to build/disc_act (%s)" % os.path.realpath(link))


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
        res.append({"name": n, "fails": fails, "fps": fps, "tris": tris, "shots": kept, "secs": int(time.time() - t0)})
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
        items.append("%s|%s|%s" % (last, lab, PPSSPP_CROP))
    tile(os.path.join(out, "contact_sheet.jpg"), 2, 900, items)   # last PPSSPP shot of each scene
    allf = [f for r in res for f in r["fps"]]
    avg = sum(allf) / len(allf) if allf else 0
    git = subprocess.run("git rev-parse --short HEAD; git status --porcelain | wc -l", shell=True, cwd=ROOT,
                         capture_output=True, text=True).stdout.split()
    md5 = subprocess.run(["md5", "-q", os.path.join(ROOT, "build/link/EBOOT.PBP")], capture_output=True, text=True).stdout.strip()
    L = ["# PSP suite %s" % stamp, "",
         "build: git %s (%s files modified), EBOOT md5 %s" % (git[0], git[1], md5[:12]),
         "fps = PSP time as logged by the port, PPSSPP at its configured clock: relative only, not device performance.", "",
         "| scene | result | avg fps | min fps | max tris | samples | secs |", "|---|---|---|---|---|---|---|"]
    for r in res:
        f = r["fps"]
        L.append("| %s | %s | %.1f | %.1f | %d | %d | %d |" % (
            r["name"], "PASS" if not r["fails"] and r["shots"] else "FAIL", sum(f) / len(f) if f else 0, min(f, default=0),
            r.get("tris", 0), len(f), r["secs"]))
    L += ["", "**Average fps over all samples: %.1f** (%d samples, %d scenes, %d failed)" % (
        avg, len(allf), len(res), sum(1 for r in res if r["fails"] or not r["shots"])), ""]
    for r in res:
        for fl in r["fails"]:
            L.append("- FAIL %s: %s" % (r["name"], fl))
    L += ["", "Contact sheet: contact_sheet.jpg (last PPSSPP shot of each scene). Per scene: NAME/strip.jpg, NAME/s*.jpg, NAME/ppsspp.log."]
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
                    "shots": sorted(glob.glob(os.path.join(d, sc, "s[0-9][0-9].jpg"))), "secs": 0})
    report(d, os.path.basename(d), res)


def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)
    r = sub.add_parser("run"); r.add_argument("scenes", nargs="*"); r.add_argument("--set", default="smoke")
    r.add_argument("--no-build", action="store_true")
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
    run_suite(names, not a.no_build)


if __name__ == "__main__":
    main()

#!/usr/bin/env python3
"""Room sweep on the real PSP (psplink): New Game, a door jump into every room, three framebuffer shots per room, one JPEG
sheet per chapter part: a = standing at the spawn (as the PS2 references), b and c = walking forward, 1 s and 5 s into the walk
(user, 2026-12-19: things that break in motion or with the distance). The walk goes along the longest straight stretch of the
route from the spawn to the farthest floor (walkpaths.py: run it once), so Leon does not walk into a wall.
usage: sweep.py SNAPSHOT OUTDIR [--rooms r101 r20a] [--from r20a] [--secs 15]
SNAPSHOT: a folder made by snap.sh. After a crash or a hang the sweep goes on with the next room in a new boot, as long as
psplink still answers (else it waits: restart the PSP, open psplink). Finished rooms are skipped on a new start.
Results: OUTDIR/rNNN_{a,b,c}.png, OUTDIR/status.txt (room, fps, result), OUTDIR/sheet_*.jpg"""
import argparse, json, math, os, re, subprocess, sys, time
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import tour
ROOT = tour.ROOT
PSPSH = os.path.expanduser("~/pspdev/bin/pspsh")
NEW_GAME = ["240 START", "500 SHOT", "700 SHOT", "1020 START 4", "1080 RIGHT 4", "1092 RIGHT 4", "1104 RIGHT 4", "1140 A 4", "1170 B 4", "1200 A 4"]
FIRST, A, STALL = 1500, 300, 60
WALK, SHOTS = A + 40, (30, 150)    # frames: walk start after the jump, shots after the walk start


def psh(cmd, t=15):
    try:
        return subprocess.run([PSPSH, "-n", "-e", cmd], capture_output=True, text=True, timeout=t).stdout
    except subprocess.TimeoutExpired:
        return ""


def ready():
    return "Name: USBHostFS" in psh("modlist", 8)


def stretch(code):
    """(x, y, z, yaw): where walkpaths.py starts the walk (a floor the player can reach from the spawn), None: from the spawn"""
    try:
        return json.load(open(os.path.join(ROOT, "build/walkpaths.json"))).get("r%03x" % code)
    except OSError:
        return None


def script(sp, step):
    out, t, at = NEW_GAME + [l for l in os.environ.get("SWEEP_EXTRA", "").split(";") if l], FIRST, {}   # SWEEP_EXTRA: more script lines, e.g. "1950 START 4;2040 SHOT"
    prev = None
    for code, x, y, z, a in sp:
        if prev == 0x206:                        # "No" on its chapter-end "Save?" (tour.py); elsewhere A opens doors under the jump (r101)
            out += ["%d RIGHT 4" % (t - 60), "%d A 4" % (t - 40)]
        prev = code
        out += ["%d ROOM %x %.1f %.1f %.1f %.3f" % (t, code, x, y, z, a), "%d SHOT" % (t + A),
                "%d TP %.0f %.0f %.0f %.3f" % (t + A + 10, *(stretch(code) or (x, y, z, a))),
                "%d SU %d" % (t + WALK, SHOTS[-1] + 5)] + ["%d SHOT" % (t + WALK + s) for s in SHOTS]
        at[code] = (t + A, *(t + WALK + s for s in SHOTS))
        t += step
    return out, at


def boot(snap, sp, step, out):
    """one boot; returns (room that stopped it or None, {room: fps})"""
    d = os.path.join(ROOT, snap)
    log = os.path.join(d, "log.txt")
    lines, at = script(sp, step)
    open(os.path.join(d, "input.txt"), "w").write("\n".join(lines) + "\n")
    while not ready():
        print("waiting for psplink", flush=True); time.sleep(10)
    for f in os.listdir(d):
        if f in ("log.txt", "boot.txt") or f.startswith("shot_"):
            os.remove(os.path.join(d, f))
    psh("reset"); time.sleep(6)
    while not ready():
        time.sleep(3)
    psh("ldstart host0:/%s/re4stub.prx" % os.path.relpath(d, os.path.join(ROOT, "build")))
    room, fps, pos, last, why, done = None, {}, 0, time.time(), None, set()
    while True:
        time.sleep(2)
        new = b""
        if os.path.exists(log):
            with open(log, "rb") as f:
                f.seek(pos); new = f.read(); pos += len(new)
        if b"osd:" in new:
            last = time.time()
        for m in re.finditer(rb"pad: room jump r([0-9a-f]{3})|osd: +([\d.]+) fps", new):
            if m[1]:
                room = int(m[1], 16)
            elif room:
                fps.setdefault(room, []).append(float(m[2]))
        for code, fr in at.items():
            for k, n in zip("abc", fr):
                src = os.path.join(d, "shot_%05d.tga" % n)
                if (code, k) not in done and os.path.exists(src) and os.path.getsize(src) >= 480 * 272 * 3 and time.time() - os.path.getmtime(src) > 3:
                    subprocess.run(["sips", "-s", "format", "png", src, "--out", "%s/r%03x_%s.png" % (out, code, k)], stdout=subprocess.DEVNULL)
                    os.remove(src); done.add((code, k))
                    print("r%03x %s  (%d of %d rooms)" % (code, k, len({c for c, _ in done}), len(at)), flush=True)
        if b"HALT " in new or b"re4 FATAL" in new:
            why = "HALT"
        elif time.time() - last > STALL:
            why = "hang or crash"
        if why or (sp[-1][0], "c") in done:
            break
    exc = psh("exprint") if why else ""
    if why:
        text = open(log, "rb").read()[-60000:].decode("latin1") if os.path.exists(log) else ""
        open("%s/fail_r%03x.txt" % (out, room or 0), "w").write(why + "\n" + exc + "\n" + text)
    psh("reset"); time.sleep(5)
    return (room or sp[0][0], why) if why else (None, None), fps


def sheets(out, codes, status):
    for ch in sorted({c >> 8 for c in codes}):
        rs = [c for c in codes if c >> 8 == ch]
        for i in range(0, len(rs), 8):
            args = []
            for c in rs[i:i + 8]:
                for k in "abc":
                    args.append("%s/r%03x_%s.png|r%03x %s %s" % (out, c, k, c, k, status.get(c, "")))
            subprocess.run([os.path.join(ROOT, "build/bin/tile"), "%s/sheet_%x_%02d.jpg" % (out, ch, i // 8), "3", "480"] + args, stdout=subprocess.DEVNULL)


def main():
    ap = argparse.ArgumentParser(); ap.add_argument("snap"); ap.add_argument("out"); ap.add_argument("--rooms", nargs="*")
    ap.add_argument("--from", dest="start"); ap.add_argument("--secs", type=int, default=20)
    a = ap.parse_args()
    out = os.path.join(ROOT, a.out); os.makedirs(out, exist_ok=True)
    sf = out + "/status.txt"; status = {}
    if os.path.exists(sf):
        for l in open(sf):
            c, s = l.rstrip("\n").split(" ", 1); status[int(c, 16)] = s
    sp = tour.select(start=a.start, only=a.rooms); codes = [s[0] for s in sp]
    lock = os.path.join(ROOT, "build/.device-run.lock"); os.mkdir(lock)
    try:
        while (todo := [s for s in sp if s[0] not in status]):
            todo = todo[:45]                         # io.c reads 8 KB of input.txt: the script ends after ~60 rooms
            (bad, why), fps = boot(a.snap, todo, a.secs * 30, out)
            for s in todo:
                if os.path.exists("%s/r%03x_c.png" % (out, s[0])):
                    v = fps.get(s[0], [0]); status[s[0]] = "%.0f fps" % min(v[-2:])
            if bad is not None:
                status[bad] = why
            open(sf, "w").write("".join("%03x %s\n" % kv for kv in sorted(status.items())))
            if bad is None:
                for s in todo:                       # a boot that ended without these shots: not tried again
                    status.setdefault(s[0], "no picture")
        open(sf, "w").write("".join("%03x %s\n" % kv for kv in sorted(status.items())))
    finally:
        os.rmdir(lock)
    sheets(out, codes, status)
    print("done: %d rooms, %d problems" % (len(codes), sum("fps" not in status[c] for c in codes)))


main()

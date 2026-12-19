#!/usr/bin/env python3
"""Room tour for visual checks: one PPSSPP boot, New Game, then a door jump into every room (debug/roominfo.dat spawn
point), walk forward, next room. Watch the window; the log names each room ("pad: room jump rNNN", "gx: room rNNN").
usage: tour.py [--secs 20] [--from r100] [--stage 1] [--no-link]
A stall (no osd: line for 30 s) or crash: the room goes to build/run/tour_failures.txt and a new boot continues
from the next room. input.txt is removed 20 s after each boot."""
import argparse, os, re, shutil, struct, subprocess, sys, time
sys.path.insert(0, os.path.dirname(__file__))
import conv, rooms

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
GAME = os.path.expanduser("~/.config/ppsspp/PSP/GAME/RE4PSP")
PPSSPP = "/Applications/PPSSPPSDL.app/Contents/MacOS/PPSSPPSDL"
NEW_GAME = ["240 START", "2400 START 4", "2700 RIGHT 4", "2800 RIGHT 4", "2900 RIGHT 4", "3000 A 4", "3100 B 4", "3200 A 4"]
FIRST_JUMP, LOAD, WALK = 3600, 300, 150      # frames (30/s): first jump, load wait before walking, walk length
STALL = 30                                   # s without an osd: line (every ~4 s) = the game hangs


def room_spawns():
    """(room code, x, y, z, rot) of each distinct room, first roominfo record, stages 1-4"""
    d = bytes(rooms.roominfo())
    n = struct.unpack(">I", d[:4])[0]
    out, seen = [], set()
    for st, o in enumerate(struct.unpack(">%dI" % n, d[4:4 + 4 * n])):
        if not o or st == 0:                 # stage 0: debug rooms, draw nothing
            continue
        for i in range(struct.unpack(">I", d[o:o + 4])[0]):
            r = d[o + 4 + 32 * i:o + 36 + 32 * i]
            flag, code = struct.unpack(">HH", r[:4])
            if code in seen:
                continue
            seen.add(code)
            p = struct.unpack(">4f", r[4:20]) if flag & 1 else (0.0, 0.0, 0.0, 0.0)
            out.append((code,) + p)
    return out


def script(spawns, secs, shots=()):
    """pad script; shots: frame offsets from each jump of a framebuffer shot (shot_<frame>.tga in the game folder)"""
    lines, t = list(NEW_GAME), FIRST_JUMP
    for code, x, y, z, a in spawns:
        if t > FIRST_JUMP:   # RIGHT, A = "No" on a chapter-end "Save?" (r206): jumping under it corrupted the heap
            lines += ["%d RIGHT 4" % (t - 120), "%d A 4" % (t - 90)]
        lines += ["%d ROOM %x %.1f %.1f %.1f %.3f" % (t, code, x, y, z, a), "%d SU %d" % (t + LOAD, WALK)]
        lines += ["%d SHOT" % (t + o) for o in shots]
        t += secs * 30
    return lines, t


SPAWN_SHOT = (LOAD - 5,)                    # one shot at the spawn, before the walk
WALK_SHOTS = (LOAD + 30, LOAD + 120)        # two shots while walking: 1 s and 4 s into the walk (sweep.py)


def jump_frames(spawns, secs, shots=SPAWN_SHOT):
    """{room code: [frame of each shot]}, same timing as script()"""
    return {code: [FIRST_JUMP + i * secs * 30 + o for o in shots] for i, (code, *_) in enumerate(spawns)}


# room files without room code (no decomp/src/st3/r3xx.cpp) and without a door to them: leftovers, they hang (2026-12-19)
DEAD = (0x313, 0x314, 0x322, 0x323, 0x324, 0x328, 0x534)   # r328: empty init, r534: one triangle; no way into either

# room table position outside the level; the game's own way in (r331.cpp R331ExecEventS10)
ENTRY = {0x333: (0x333, -646166.0, -12718.0, -588290.0, -1.78)}


def select(stage=None, start=None, only=None):
    sp = [ENTRY.get(r[0], r) for r in room_spawns() if r[0] not in DEAD]
    if stage:
        sp = [s for s in sp if s[0] >> 8 == stage]
    if start:
        sp = sp[[s[0] for s in sp].index(int(start.lstrip("r"), 16)):]
    if only:
        want = {int(r.lstrip("r"), 16) for r in only}
        sp = [s for s in sp if s[0] in want]
    return sp


def watch(p, log, start, limit):
    """wait for PPSSPP; kill it when the game stalls (no osd: line for STALL s, e.g. a hang or a held lock).
    Returns (stalled, last room jumped to or None)."""
    last_osd, room, pos, t0 = time.time(), None, start, time.time()
    while p.poll() is None:
        time.sleep(2)
        try:
            with open(log, "rb") as f:
                f.seek(pos); new = f.read(); pos += len(new)
        except OSError:
            new = b""
        for m in re.finditer(rb"pad: room jump r([0-9a-f]{3})", new):
            room = int(m.group(1), 16)
        if b"stdout: osd:" in new:
            last_osd = time.time()
        halt = b"stdout: HALT " in new     # 2026-12-17: the game's HALT (r313 SmdSet) keeps the osd: lines coming
        if halt or time.time() - last_osd > STALL or (limit and time.time() - t0 > limit):
            stalled = halt or time.time() - last_osd > STALL
            p.terminate()
            try:
                p.wait(20)
            except subprocess.TimeoutExpired:
                p.kill(); p.wait()
            return stalled, room
    return False, room


def run(sp, secs, link=True, shots=(), log="build/run/tour.log"):
    """one boot over the rooms in sp. Returns (stalled_or_crashed, index in sp of the last room jumped to or None);
    unattended (shots) runs also count an early exit as a crash"""
    lines, end = script(sp, secs, shots)
    if link:
        for cmd in (["python3", "port/tools/build.py", "-j", "10"], ["python3", "port/tools/link.py"]):
            if subprocess.run(cmd, cwd=ROOT, stdout=subprocess.DEVNULL).returncode:
                sys.exit("failed: " + " ".join(cmd))
        subprocess.run(["cp", os.path.join(ROOT, "build/link/EBOOT.PBP"), GAME], check=True)
    for n in () if os.environ.get("TOUR_PROBE") else ("gxdbg.txt", "title.txt", "sound.txt", "gesig.txt"):   # TOUR_PROBE=1: probe files allowed
        if os.path.exists(os.path.join(GAME, n)):
            sys.exit("remove %s from %s first" % (n, GAME))
    inp = os.path.join(GAME, "input.txt")
    open(inp, "w").write("\n".join(lines) + "\n")
    log = os.path.join(ROOT, log)
    start = os.path.getsize(log) if os.path.exists(log) else 0
    print("%d rooms, r%03x .. r%03x, %d s per room, about %d min. Log: %s" % (len(sp), sp[0][0], sp[-1][0], secs, end // 1800 + 1, log), flush=True)
    try:
        p = subprocess.Popen([PPSSPP, "--windowed", "--loglevel=4", "--log=" + log, os.path.join(GAME, "EBOOT.PBP")],
                             stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        time.sleep(20)                   # the game reads input.txt at boot
    finally:
        os.remove(inp)
    stalled, room = watch(p, log, start, end / 30 + 120 if shots else 0)
    codes = [s[0] for s in sp]
    idx = codes.index(room) if room in codes else None
    crashed = stalled or (shots and p.returncode not in (0, -15) and idx != len(sp) - 1)
    return crashed, idx


def run_all(sp, secs, link=True, shots=(), log="build/run/tour.log", each=None):
    """run() and, after a stall or crash, a fresh boot from the next room; each(segment) after every boot (collect
    shots). Failures go to build/run/tour_failures.txt with a copy of the log."""
    while sp:
        crashed, idx = run(sp, secs, link, shots, log)
        link = False
        if each:
            each(sp)
        if not crashed:
            return
        bad = sp[idx] if idx is not None else sp[0]
        k = sp.index(bad)
        keep = os.path.join(ROOT, "build/run/tour_fail_r%03x.log" % bad[0])
        shutil.copy(os.path.join(ROOT, log), keep)
        with open(os.path.join(ROOT, "build/run/tour_failures.txt"), "a") as f:
            f.write("%s r%03x stalled or crashed (log %s)\n" % (time.strftime("%Y-%m-%d %H:%M"), bad[0], keep))
        print("r%03x stalled or crashed; log %s; continuing from the next room" % (bad[0], keep), flush=True)
        sp = sp[k + 1:]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--secs", type=int, default=20, help="seconds per room (>= 16: load + walk)")
    ap.add_argument("--from", dest="start", help="first room, e.g. r20a")
    ap.add_argument("--stage", type=int, help="only this stage (1-4)")
    ap.add_argument("--no-link", action="store_true", help="use the installed EBOOT")
    a = ap.parse_args()
    run_all(select(a.stage, a.start), max(a.secs, 16), not a.no_link)

if __name__ == "__main__":
    main()

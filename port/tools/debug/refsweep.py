#!/usr/bin/env python3
"""Reference sweep (maintainer 2026-12-17): the same room spawns shot on the port (PPSSPP tour) and on the PS2 original
(PCSX2 over PINE), then PS2 | port pairs on contact sheets.
usage: refsweep.py port [--from r20a] [--stage 2]   PPSSPP tour, spawn shot per room -> build/refsweep/port/rNNN.png
       refsweep.py ps2  [--from r20a] [--stage 2]   PCSX2 must run the PS2 disc with PINE on (pine.py) and savestate
                                                    slot 1 in game (r100); per room: load slot 1, door jump, shot
                                                    -> build/refsweep/ps2/rNNN.png
       refsweep.py sheet                            build/refsweep/sheet_N.jpg (PS2 left, port right, 8 rooms each)
PS2 door jump (sce_at.cpp sceAtFunc_door, PS2 GLOBAL_WK found 2026-12-17 with PINE on r100/r20b): pG = *(u32*)0x325308;
+0x18 u8 Rno0..3 (3 in game; 4 = room jump), +0x20 u16 RoomNo_next (stage << 8 | room), +0x22 Part_next,
+0x30 NextPos (3 f32 + pad), +0x40 NextY, +0x7EB8 u16 room_id. pPL = *(u32*)0x4203d0 (pos at +0x40).
Shots: macOS screencapture of the PCSX2 window (build/pcsx2/winid from from pcsx2_winid.swift, the picture cropped
(window 1050x694 pt, 16:9 picture at 198,214 1704x962 px of the 2x capture) and scaled to 480x272."""
import argparse
import glob
import math
import os
import re
import subprocess
import sys
import time

sys.path[:0] = [os.path.dirname(__file__), os.path.join(os.path.dirname(__file__), "..")]
import tour

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", ".."))
OUT = os.path.join(ROOT, "build", "refsweep")
PG_PTR, PL_PTR = 0x325308, 0x4203d0
CROP = (198, 214, 1704, 962)           # x, y, w, h in the window capture
SECS = 18                              # port: seconds per room (tour: >= 16)
PS2_SETTLE = 4.0                       # s after the load (Rno0 = 3); the port shot: ~8 s after the jump


def winid():
    exe = os.path.join(ROOT, "build", "pcsx2", "winid")
    if not os.path.exists(exe):
        subprocess.run(["swiftc", "-O", os.path.join(ROOT, "port/tools/debug/pcsx2_winid.swift"), "-o", exe], check=True)
    for line in subprocess.run([exe], capture_output=True, text=True).stdout.splitlines():
        f = line.split(None, 5)
        if len(f) >= 6 and int(f[3]) == 1050 and int(f[4]) == 694:
            return f[0]
    sys.exit("no PCSX2 game window of 1050x694 (resize it back or start the game)")


def ps2_shot(path):
    wid, tmp = winid(), path + ".full.png"
    subprocess.run(["screencapture", "-x", "-o", "-l", wid, tmp], check=True)
    x, y, w, h = CROP
    subprocess.run(["sips", "-c", str(h), str(w), "--cropOffset", str(y), str(x), tmp, "--out", path], check=True,
                   stdout=subprocess.DEVNULL)
    subprocess.run(["sips", "-z", "272", "480", path], check=True, stdout=subprocess.DEVNULL)
    os.remove(tmp)


def ps2(sp):
    from pine import Pine
    p = Pine()
    os.makedirs(os.path.join(OUT, "ps2"), exist_ok=True)
    for code, x, y, z, a in sp:
        name = "r%03x" % code
        p.load_state(1)
        time.sleep(3.0)
        g = p.read(PG_PTR)
        if p.read(g + 0x7EB8, 2) != 0x100:
            print("%s: slot 1 not in r100 (room %#x), skipped" % (name, p.read(g + 0x7EB8, 2)), flush=True)
            continue
        p.write(g + 0x20, code, 2)
        p.write(g + 0x22, 0, 1)
        for k, f in enumerate((x, y, z)):
            p.writef(g + 0x30 + 4 * k, f)
        p.writef(g + 0x40, a)              # NextY: PS2 Vecs are 16 bytes (+0x3C is padding; until 2026-12-18 every shot had yaw 0)
        p.write(g + 0x18, 4, 4)            # Rno0 = 4, Rno1..3 = 0: the room jump (sceAtFunc_door)
        t0 = time.time()
        while time.time() - t0 < 60 and p.read(g + 0x7EB8, 2) != code:
            time.sleep(0.5)
        if p.read(g + 0x7EB8, 2) != code:
            print("%s: no arrival in 60 s" % name, flush=True)
            continue
        while time.time() - t0 < 90 and p.read(g + 0x18, 1) != 3:   # Rno0 back to 3 (in game); room_id changes at load start
            time.sleep(0.5)
        time.sleep(PS2_SETTLE)
        ps2_shot(os.path.join(OUT, "ps2", name + ".png"))
        # the pose of the shot: Leon's position + yaw, camera position + target (the port shot must match)
        pl = p.read(PL_PTR)
        v = [p.readf(q + 4 * k) for q in (pl + 0xC0, g + 0x180, g + 0x190) for k in range(3)] + [p.readf(pl + 0xD4)] if pl else []
        with open(os.path.join(OUT, "ps2", "pose.txt"), "a") as f:
            f.write(name + " " + " ".join("%.3f" % q for q in v) + "\n")
        print("%s: shot (%.0f s)" % (name, time.time() - t0), flush=True)


def poses(side):
    """{room name: [Leon x y z, camera x y z, target x y z, yaw]} of a side's shots (last line of a room wins)"""
    out = {}
    path = os.path.join(OUT, side, "pose.txt")
    if os.path.exists(path):
        for line in open(path):
            f = line.split()
            if len(f) == 11:
                out[f[0]] = [float(v) for v in f[1:]]
    return out


def same_view(a, b):
    """both cameras within 300 units (0.3 m), targets too, and a real camera (an event keeps 0 0 2000)"""
    return all(math.dist(a[k:k + 3], b[k:k + 3]) < 300 for k in (3, 6)) and a[3:6] != [0.0, 0.0, 2000.0]


def port(sp):
    """tour from each spawn; a shot counts only when the log says the game was in that room (an opening event can swallow
    the next jump: r207 -> r214, 2026-12-18); rooms without one get a second pass"""
    d = os.path.join(OUT, "port")
    os.makedirs(d, exist_ok=True)
    log = os.path.join(ROOT, "build/run/tour.log")
    for left in range(2):
        pos = [os.path.getsize(log) if os.path.exists(log) else 0]
        done = set()

        def each(seg):
            with open(log, "rb") as f:
                f.seek(pos[0]); new = f.read().decode("latin1")
            pos[0] += len(new)
            want = {tour.jump_frames(seg, SECS)[c][0]: c for c, *_ in seg}
            for m in re.finditer(r"pad: shot (\d+) r([0-9a-f]{3}) pose ([-0-9. ]+)", new):
                fr, code = int(m.group(1)), int(m.group(2), 16)
                t = os.path.join(tour.GAME, "shot_%05u.tga" % fr)
                if want.get(fr) != code or not os.path.exists(t):
                    continue
                name = "r%03x" % code
                subprocess.run(["sips", "-s", "format", "png", t, "--out", os.path.join(d, name + ".png")], check=True,
                               stdout=subprocess.DEVNULL)
                with open(os.path.join(d, "pose.txt"), "a") as f:
                    f.write(name + " " + m.group(3).strip() + "\n")
                done.add(code)
            for t in glob.glob(os.path.join(tour.GAME, "shot_*.tga")):
                os.remove(t)

        tour.run_all(sp, SECS, link=False, shots=tour.SPAWN_SHOT, each=each)
        sp = [s for s in sp if s[0] not in done]
        print("pass %d: %d shot, missing: %s" % (left + 1, len(done), " ".join("r%03x" % s[0] for s in sp) or "none"), flush=True)
        if not sp:
            break


def sheet():
    """sheet_NN.jpg: only pairs with the same camera on both sides; the other rooms are listed, not shown as pairs"""
    a, b = poses("ps2"), poses("port")
    both = [n for n in sorted(a) if n in b and all(os.path.exists(os.path.join(OUT, s, n + ".png")) for s in ("ps2", "port"))]
    names = [n for n in both if same_view(a[n], b[n])]
    for f in glob.glob(os.path.join(OUT, "sheet_*.jpg")):
        os.remove(f)
    outs = []
    for k in range(0, len(names), 8):
        out = os.path.join(OUT, "sheet_%02d.jpg" % (k // 8))
        cells = []
        for n in names[k:k + 8]:
            cells += [os.path.join(OUT, "ps2", n + ".png") + "|" + n + " PS2", os.path.join(OUT, "port", n + ".png") + "|" + n + " port"]
        subprocess.run([os.path.join(ROOT, "build/bin/tile"), out, "4", "480"] + cells, check=True)
        outs.append(out)
    print("%d rooms, same camera on both sides -> %d sheets" % (len(names), len(outs)))
    print("other view (event, moving camera): " + " ".join(n for n in both if n not in names))
    print("no pair: " + " ".join(sorted("r%03x" % s[0] for s in tour.select() if "r%03x" % s[0] not in both)))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("mode", choices=("port", "ps2", "sheet"))
    ap.add_argument("--from", dest="start")
    ap.add_argument("--stage", type=int)
    a = ap.parse_args()
    if a.mode == "sheet":
        return sheet()
    sp = tour.select(a.stage, a.start)
    (port if a.mode == "port" else ps2)(sp)


if __name__ == "__main__":
    main()

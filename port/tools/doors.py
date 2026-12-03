#!/usr/bin/env python3
"""Generate the G3.2 door tests (port/tools/checks/G3.2-doors-*.{input,json}) from the converted rooms in build/disc_snd/st1.
A door is a type-1 AEV area (sce_at.h / sce_at.cpp sceAtFunc_door): a quad or cylinder, trigger bit 2 (walk in) or bit 3
(action button), a destination room + arrival position. Leon is teleported to the arrival point of the matching door
in the destination room (it sits next to this door), turned to face it, walks in and presses A (the door fires on the action key).
Tank controls: stick up walks along the facing, forward = (sin a, cos a).
usage: doors.py [--list]"""
import glob, json, math, os, struct, sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
OUT = os.path.join(ROOT, "port/tools/checks")
ST1 = os.path.join(ROOT, "build/disc_snd/st1")
GAP = 800          # frames per hop: load + fade (the 120-frame stop filter) + walk
PRE = 3400         # plain start: codec and manual closed, Leon in r101 (same prelude as G2.2)
# plain start with ENEMY SET off (menu: DOWN x8, RIGHT, START): villagers that notice Leon bar r101's doors to r100 and r103
# (r101_DoorDontOpen100 / 103), which would make every hop depend on the fight
PLAIN = ["%d DOWN 4" % (200 + 12 * i) for i in range(8)] + ["296 RIGHT 4", "328 START 4", "2400 START 4", "2700 RIGHT 4",
         "2800 RIGHT 4", "2900 RIGHT 4", "3000 A 4", "3100 B 4", "3200 A 4"]

# (name, start room, [(room, door no[, "stay"]), ...]); start r101 = plain start, other rooms through the developer room menu.
# "stay" = the door must refuse at this point of the story: r101_DoorDontOpen3 (r101 n1 until r105's gate is opened),
# r101_checkDoor102 (n25, iron door), r104_checkDoor107 (n0 until r107's door is opened), r105_checkDoor (n1), key doors (r108 n0)
ROUTES = [
    ("1", 0x101, [(0x101, 2), (0x103, 1), (0x106, 0), (0x103, 0), (0x101, 0), (0x100, 0), (0x101, 1, "stay"), (0x101, 25, "stay")]),
    ("2", 0x106, [(0x106, 3), (0x104, 0, "stay")]),
    ("3", 0x107, [(0x107, 1), (0x105, 1, "stay"), (0x105, 0), (0x107, 0), (0x104, 0, "stay")]),
    # the locked door goes last: its message (sceInLock) holds the input until an A press after it appeared
    ("4", 0x102, [(0x102, 1), (0x108, 3), (0x102, 1), (0x108, 1), (0x109, 1), (0x10a, 1), (0x10b, 0), (0x10a, 0), (0x109, 3),
                  (0x10e, 0), (0x109, 0), (0x108, 0, "stay")]),
    ("5", 0x102, [(0x102, 0)]),
]


def doors():
    """{room: {no: dict}} for every st1 room file"""
    out = {}
    for f in sorted(glob.glob(os.path.join(ST1, "r1??.das"))):
        d = open(f, "rb").read()
        room = int(os.path.basename(f)[1:4], 16)
        i = -1
        while True:
            i = d.find(b"AEV\0", i + 1)
            if i < 0:
                break
            ver, n = struct.unpack_from("<HH", d, i + 4)
            if ver != 0x104 or n > 128:
                continue
            for k in range(n):
                o = i + 0x10 + 0x9C * k
                if d[o + 0x35] != 1:
                    continue
                typ = d[o + 5]
                floor, height, rad = struct.unpack_from("<3f", d, o + 8)
                if typ == 1:
                    q = struct.unpack_from("<8f", d, o + 0x14)
                    cx, cz = sum(q[0::2]) / 4, sum(q[1::2]) / 4
                else:
                    cx, cz = struct.unpack_from("<2f", d, o + 0x14)
                px, py, pz, ang = struct.unpack_from("<4f", d, o + 0x5C)
                out.setdefault(room, {})[d[o + 0x36]] = dict(
                    no=d[o + 0x36], trg=d[o + 0x38], cx=cx, cz=cz, floor=floor, dst=d[o + 0x6C] << 8 | d[o + 0x6D], stage=d[o + 0x6C],
                    key=d[o + 0x6E], arr=(px, py, pz, ang))
    return out


def approach(D, room, dr):
    """TP point + facing for door dr of room: the arrival point of the door back to this room, else in the centre"""
    best = None
    for e in D.get(dr["dst"], {}).values():
        if e["dst"] == room:
            ax, ay, az, aa = e["arr"]
            dist = math.hypot(ax - dr["cx"], az - dr["cz"])
            if best is None or dist < best[0]:
                best = (dist, ax, ay, az, aa + math.pi)
    if best and best[0] < 3000:
        a = math.atan2(dr["cx"] - best[1], dr["cz"] - best[3])
        return best[1], best[2], best[3], a
    return dr["cx"], dr["floor"] + 100, dr["cz"], None     # one-way door: stand in the area (its front point stays inside)


def build(D, start, hops):
    """pad script lines, expected room sequence ((room, arrival) per hop), last frame"""
    if start == 0x101:
        ev, t = list(PLAIN), PRE
    else:
        import conv, rooms
        stages = rooms.read_stages(bytearray(conv.Disc(rooms.DISC1).file("debug/roominfo.dat")))
        keys = rooms.build(stages, start >> 8, stages[start >> 8].index(start)) + ["DOWN"] * 4 + ["RIGHT"]   # row 8: ENEMY SET off
        ev = ["%d %s 4" % (rooms.FIRST + rooms.GAP * i, k) for i, k in enumerate(keys)]
        t0 = rooms.FIRST + rooms.GAP * len(keys) + 30
        ev.append("%d START 4" % t0)
        t = t0 + 1500
    seq = []
    for hop in hops:
        room, no = hop[:2]
        dr = D[room][no]
        x, y, z, a = approach(D, room, dr)
        ev.append("%d TP %.0f %.0f %.0f %.3f" % (t, x, y, z, a or 0))
        if a is not None:                                            # walk to the door, then press the action key (the door area runs on A)
            ev.append("%d SU 100" % (t + 20))
        ev += ["%d A 4" % (t + (130 if a is not None else 30) + 40 * j) for j in range(3)]
        stay = len(hop) > 2
        seq.append((room, None) if stay else (dr["dst"], dr["arr"]))
        t += 500 if stay else GAP
    return ev, seq, t


def main():
    D = doors()
    if "--list" in sys.argv:
        for r in D:
            for dr in D[r].values():
                print("r%03x n%02d -> r%03x trg %02x key %d centre %.0f %.0f arrive %s" % (
                    r, dr["no"], dr["dst"], dr["trg"], dr["key"], dr["cx"], dr["cz"], ["%.0f" % v for v in dr["arr"]]))
        return
    sys.path.insert(0, os.path.dirname(__file__))
    for rn, start, hops in ROUTES:
        name = "G3.2-doors-" + rn
        ev, seq, t_end = build(D, start, hops)
        open(os.path.join(OUT, name + ".input"), "w").write("\n".join(ev) + "\n")
        arr = [a for _, a in seq if a]
        t = {"name": name, "input": "port/tools/checks/%s.input" % name, "gxdbg": None,
             "seconds": int(t_end / 20) + 80, "shots": {"first": 60, "every": 120},
             "log_seq": ["gx: room r%03x$" % r for r, a in seq if a], "min_frame": t_end,
             "log_count": [{"re": "--DOORDEMO END!!", "n": sum(1 for _, a in seq if a)}],
             "log_expect": [{"re": "gx: player at (-?\\d+) -?\\d+ (-?\\d+)", "near": [arr[-1][0], arr[-1][2]], "tol": 1500}] if arr and seq[-1][1] else [],
             "fps_min": None, "pixel": []}
        json.dump(t, open(os.path.join(OUT, name + ".json"), "w"), indent=1)
        print(name, len(ev), "events, last frame", t_end, "wall s", t["seconds"])


if __name__ == "__main__":
    main()

#!/usr/bin/env python3
"""Room archive index check (2026-12-04): the room code (decomp/src/stN/rNNN.cpp) reads room entries by fixed index,
ROOM_ARC_PTR(pG->pRoom, no) = entry no-4. Those indices are the GC archive's; a PS2 room archive can hold other
entries there (r101: the PS2 build has no obj00 model pair, every later model is 2 lower). This lists, per room, each
site whose PS2 entry does not fit: a (no, no+1) pair that is not BIN, TPL; an index past the end or on an empty slot.
PS2 data only. Fix a flagged room from its stN_M.rel (psp-objdump; pRoom = pG+0x48, index = lw offset / 4).
usage: arccheck.py [rNNN ...]"""
import glob, os, re, sys
sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))
import ps2swap

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", ".."))
SITE = re.compile(r"ROOM_ARC_PTR\(\s*pG->pRoom\s*,\s*(0x[0-9a-fA-F]+|\d+)\s*\)")


ALSO = {"SatMgr.create": ("SAT", "EAT"), "EatMgr.create": ("SAT", "EAT")}   # either collision table


def sites(path):
    """[(line, callee, arg slot, index)]: the call each ROOM_ARC_PTR sits in (innermost open paren before it)"""
    t = open(path, errors="replace").read()
    out = []
    for m in SITE.finditer(t):
        depth, i, commas = 0, m.start() - 1, 0
        while i >= 0:
            c = t[i]
            if c in ")]":
                depth += 1
            elif c in "([":
                if depth == 0:
                    break
                depth -= 1
            elif c == "," and depth == 0:
                commas += 1
            i -= 1
        name = re.search(r"([A-Za-z_][\w.]*)\s*$", t[max(0, i - 80):i])     # with the object: ModInfoMgr.create != SatMgr.create
        out.append((t.count("\n", 0, m.start()) + 1, name.group(1) if name else "?", commas, int(m.group(1), 0)))
    return out


def archive(room):
    try:
        p = bytes(ps2swap.afs().get(room + ".dat"))
    except Exception:
        return None
    n, rel, ents = ps2swap.parse_body(p, False)
    return lambda no: (ents[no - 4][0] if ents[no - 4][1] else "-") if 4 <= no < n + 4 else "past end"


def main():
    rooms = sys.argv[1:] or sorted(os.path.basename(f)[:-4] for f in glob.glob(os.path.join(ROOT, "decomp/src/st*/r[0-9a-f][0-9a-f][0-9a-f].cpp")))
    allr = sorted(os.path.basename(f)[:-4] for f in glob.glob(os.path.join(ROOT, "decomp/src/st*/r[0-9a-f][0-9a-f][0-9a-f].cpp")))
    data, votes = {}, {}
    for r in allr:
        src = glob.glob(os.path.join(ROOT, "decomp/src/st*/%s.cpp" % r))[0]
        tag = archive(r)
        rows = [(ln, fn, k, no, tag(no) if tag else "no PS2 room") for ln, fn, k, no in sites(src)]
        data[r] = (src, rows)
        for _, fn, k, _, tg in rows:
            votes.setdefault((fn, k), {}).setdefault(tg, 0)
            votes[(fn, k)][tg] += 1
    want = {key: max(v, key=v.get) for key, v in votes.items()}
    nbad = 0
    for r in rooms:
        src, rows = data[r]
        bad = [(ln, "%s arg %d: %#x is %s, want %s" % (fn, k, no, tg, want[(fn, k)])) for ln, fn, k, no, tg in rows
               if tg in ("-", "past end", "no PS2 room") or (fn != "?" and tg != want[(fn, k)] and tg not in ALSO.get(fn, ()))]
        if bad:
            nbad += 1
            print("%s (%s): %d" % (r, os.path.relpath(src, ROOT), len(bad)))
            for ln, msg in bad:
                print("   line %d  %s" % (ln, msg))
    print("%d of %d rooms flagged" % (nbad, len(rooms)))


if __name__ == "__main__":
    main()

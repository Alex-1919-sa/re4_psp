#!/usr/bin/env python3
"""fnprof_tree.py: inclusive call tree + flat table from fnprof.bin (port/glue/fnprof.c), ms per frame at the measured clock.

usage: fnprof_tree.py FNPROF.BIN --elf RE4.ELF [--mhz 398] [--root NAME ...] [--depth 6] [--min 0.15] [--flat 60]
Tree cost of a node reached through caller p = edge(p->c) inclusive x (cost of p on this path / total inclusive of p),
so a function called from several places is split in proportion to the edges (call-graph approximation).
Counters are not per thread: time other threads spend while the game thread waits is charged to glue_unlock / waits."""
import argparse, bisect, os, struct, subprocess, sys
sys.path.insert(0, os.path.dirname(__file__))
import fnprof as F


def load(path, elf):
    d = open(path, "rb").read()
    magic, nf, ne, nc, frames, hw, lost, hook = struct.unpack_from("<8I", d)
    anchor = struct.unpack_from("<I", d, 32)[0]
    new = magic == 0x33504E46
    o = 64
    fns = {}
    for i in range(nf):
        if new:
            v = struct.unpack_from("<%dI" % (4 + nc), d, o); o += 4 * (4 + nc)
            v = (v[0], v[1], v[2] + (v[3] << 32)) + v[4:]
        else:
            v = struct.unpack_from("<%dI" % (3 + nc), d, o); o += 4 * (3 + nc)
        if v[0]:
            fns[v[0]] = v
    edges = []
    for i in range(ne):
        if new:
            v = struct.unpack_from("<5I", d, o); o += 20
            v = (v[0], v[1], v[2], v[3] + (v[4] << 32))
        else:
            v = struct.unpack_from("<4I", d, o); o += 16
        if v[0]:
            edges.append(v)
    roots = {}
    if len(d) >= o + 4:
        (tn,) = struct.unpack_from("<I", d, o)
        for i in range(min(tn, 32)):
            rid, = struct.unpack_from("<I", d, o + 4 + 32 * i)
            roots[rid] = d[o + 8 + 32 * i:o + 36 + 32 * i].split(b"\0")[0].decode("latin1")
    addrs, names = F.symbols(elf)
    base = anchor - addrs[names.index("glue_fnprof_init")]

    def name(x):
        if x in roots:
            return "<thread %s>" % roots[x]
        if x == 1:
            return "<root>"
        x -= base
        i = bisect.bisect_right(addrs, x) - 1
        return names[i] if i >= 0 and addrs[i] == x else "%s+%x" % (names[i], x - addrs[i]) if i >= 0 else "?"
    return fns, edges, max(frames, 1), name, hook, nc


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("bin"); ap.add_argument("--elf", required=True)
    ap.add_argument("--mhz", type=float, default=398.0)
    ap.add_argument("--root", action="append", default=[])
    ap.add_argument("--depth", type=int, default=6)
    ap.add_argument("--min", type=float, default=0.15)
    ap.add_argument("--flat", type=int, default=0)
    a = ap.parse_args()
    fns, edges, frames, name, hook, nc = load(a.bin, a.elf)
    # hook leak per call (fnprof_calib_empty), as in fnprof.py
    leak = [0.0] * nc
    for f in fns.values():
        if name(f[0]) == "fnprof_calib_empty" and f[1]:
            leak = [f[3 + i] / f[1] for i in range(nc)]
    kidcalls = {}
    for fn, caller, calls, incl in edges:
        kidcalls[caller] = kidcalls.get(caller, 0) + calls
    ms = lambda c: c / frames / (a.mhz * 1000.0)
    by_name = {}
    for f in fns.values():
        by_name.setdefault(name(f[0]), []).append(f[0])
    kids = {}
    for fn, caller, calls, incl in edges:
        kids.setdefault(caller, []).append((incl, calls, fn))
    callers_incl = {}
    for fn, caller, calls, incl in edges:
        callers_incl[fn] = callers_incl.get(fn, 0) + incl
    # hook leak is inside inclusive too: one leak per call made inside; subtract per edge calls * leak * (1 + kids of callee)
    def eincl(fn, calls, incl):
        return max(0.0, incl - leak[0] * calls)
    def tot(fn):
        f = fns.get(fn)
        return max(1, callers_incl.get(fn, f[2] if f else 1))
    def walk(fn, cost, depth, calls, ind):
        f = fns.get(fn)
        ex = 0
        if f:
            n = f[1] + kidcalls.get(fn, 0)
            ex = max(0, f[3] - leak[0] * n)
        print("%s%7.3f ms %7.1f calls  %s" % ("  " * ind, ms(cost), calls / frames, name(fn)))
        if depth >= a.depth:
            return
        ks = sorted(kids.get(fn, []), reverse=True)
        for incl, c, k in ks:
            share = cost / tot(fn) if tot(fn) else 0
            kc = eincl(k, c, incl) * min(1.0, share)
            if ms(kc) >= a.min:
                walk(k, kc, depth + 1, c * min(1.0, share), ind + 1)
    for r in a.root:
        for fn in by_name.get(r, []):
            f = fns[fn]
            print("== %s" % r)
            walk(fn, max(0, f[2] - leak[0] * f[1]), 0, f[1], 0)
    if a.flat:
        print("\n%-8s %-8s %-8s %-8s %-6s %-7s %-7s %-7s %-7s %s" % ("calls/f", "excl ms", "incl ms", "us/call", "mem%", "Dmiss/f", "Imiss/f", "stallcy/f", "stall%", "function"))
        rows = []
        for f in fns.values():
            n = f[1] + kidcalls.get(f[0], 0)
            ex = [max(0, f[3 + i] - leak[i] * n) for i in range(nc)]
            rows.append((ex[0], f, ex))
        rows.sort(key=lambda r: r[0], reverse=True)
        for _, f, ex in rows[:a.flat]:
            st = ex[2] + ex[1]
            print("%8.1f %8.3f %8.3f %8.2f %5.0f%% %7.0f %7.0f %9.0f %6.0f%%  %s" % (f[1] / frames, ms(ex[0]), ms(max(0, f[2] - leak[0] * f[1])), ms(ex[0]) * 1000 * frames / max(f[1], 1), 100.0 * ex[2] / max(ex[0], 1), ex[10] / frames, ex[9] / frames, st / frames, 100.0 * st / max(ex[0], 1), name(f[0])))


if __name__ == "__main__":
    main()

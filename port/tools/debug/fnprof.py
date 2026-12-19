#!/usr/bin/env python3
"""Read fnprof.bin (port/glue/fnprof.c, RE4_FNPROF=1 build) and print every recorded function (2026-11-21).

Per function, per frame: calls, exclusive and inclusive ms (cpu cycles at 333 MHz), cycles per call, memory / internal /
VFPU stall share of its exclusive cycles, D-cache misses, I-cache misses, D-cache writebacks, uncached and cached loads;
then the callers of the top functions. fnprof_calib_* rows are the counter check (known counts). Cycles exclude the hooks' own time; inlined functions defined in headers are not instrumented (their
cost is in the caller), REL modules other than em10 are not instrumented.

usage: fnprof.py FNPROF.BIN [--elf build/link/re4.elf] [--top N] [--callers K] [--sort excl|incl|calls|dmiss|imiss|mstall|uncld]"""
import argparse
import bisect
import csv
import os
import struct
import subprocess
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", ".."))
NM = os.path.expanduser("~/pspdev/bin/psp-nm")
MHZ = 333.0
# counter order written by fnprof.c (profiler words 2,3,4,5,6,8,9,11,12,13,14,15; layout measured on a PSP-2000)
CN = ["cpu", "st_int", "st_mem", "st_copz", "st_vfpu", "bus", "uncld", "cld", "cst", "imiss", "dmiss", "dwb"]
C = {n: i for i, n in enumerate(CN)}


def symbols(elf):
    out = subprocess.run([NM, "-C", "-n", elf], capture_output=True, text=True).stdout
    addrs, names = [], []
    for l in out.splitlines():
        p = l.split(" ", 2)
        if len(p) == 3 and p[0] and p[1] in "tTwW":
            addrs.append(int(p[0], 16))
            names.append(p[2])
    return addrs, names


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("bin")
    ap.add_argument("--elf", default=os.path.join(ROOT, "build", "link", "re4.elf"))
    ap.add_argument("--top", type=int, default=100000)
    ap.add_argument("--callers", type=int, default=40)
    ap.add_argument("--sort", default="excl")
    ap.add_argument("--raw", action="store_true")
    ap.add_argument("--tsv", action="store_true", help="write sampled function times and counters as TSV")
    a = ap.parse_args()
    d = open(a.bin, "rb").read()
    magic, nf, ne, nc, frames, hw, lost, hook = struct.unpack_from("<8I", d)
    new = magic == 0x33504E46   # 2026-11-27: 64-bit inclusive cycles (inclhi next to incl) and a thread table at the end
    assert (magic == 0x32504E46 or new) and nc == len(CN), "not a fnprof.bin (12 counters)"
    frames = max(frames, 1)
    anchor = struct.unpack_from("<I", d, 32)[0]
    o = 64
    fns = []
    for i in range(nf):
        if new:
            v = struct.unpack_from("<%dI" % (4 + nc), d, o)
            o += 4 * (4 + nc)
            v = (v[0], v[1], v[2] + (v[3] << 32)) + v[4:]
        else:
            v = struct.unpack_from("<%dI" % (3 + nc), d, o)
            o += 4 * (3 + nc)
        if v[0]:
            fns.append(v)
    edges = []
    for i in range(ne):
        if new:
            v = struct.unpack_from("<5I", d, o)
            o += 20
            v = (v[0], v[1], v[2], v[3] + (v[4] << 32))
        else:
            v = struct.unpack_from("<4I", d, o)
            o += 16
        if v[0]:
            edges.append(v)
    roots = {}
    if len(d) >= o + 4:   # tail (2026-11-27): thread table {root id, name[28]}; root 1 = the thread that started the window
        (tn,) = struct.unpack_from("<I", d, o)
        for i in range(min(tn, 32)):
            rid, = struct.unpack_from("<I", d, o + 4 + 32 * i)
            roots[rid] = d[o + 8 + 32 * i:o + 36 + 32 * i].split(b"\0")[0].decode("latin1")
    addrs, names = symbols(a.elf)
    base = anchor - addrs[names.index("glue_fnprof_init")]

    def name(x):
        if x in roots:
            return "<thread %s>" % roots[x]
        if x == 1:
            return "<outside recorded functions>"
        x -= base
        i = bisect.bisect_right(addrs, x) - 1
        if i < 0:
            return "?%08x" % (x + base)
        return names[i] if addrs[i] == x else "%s+%x" % (names[i], x - addrs[i])

    # hook leak: what one empty instrumented call records (fnprof_calib_empty); each function's exclusive counts get
    # one leak per own call and one per call it makes, so subtract that
    leak = [0.0] * nc
    for f in fns:
        if name(f[0]) == "fnprof_calib_empty" and f[1]:
            leak = [f[3 + i] / f[1] for i in range(nc)]
    kids = {}
    for fn, caller, calls, incl in edges:
        kids[caller] = kids.get(caller, 0) + calls
    report = sys.stderr if a.tsv else sys.stdout
    if any(leak) and not a.raw:
        out = []
        for f in fns:
            n = f[1] + kids.get(f[0], 0)
            out.append(tuple(f[:3]) + tuple(max(0, int(f[3 + i] - leak[i] * n)) for i in range(nc)))
        fns = out
        print("hook leak per call subtracted (--raw to keep): %d cycles, %.0f uncached loads, %.1f D-miss, %.1f I-miss"
              % (leak[0], leak[C["uncld"]], leak[C["dmiss"]], leak[C["imiss"]]), file=report)
    ms = lambda c: c / frames / (MHZ * 1000.0)
    tot = sum(f[3] for f in fns)
    print("fnprof: %d frames, hw counters %s, %d functions, lost %d, hook cycles %.1f ms/frame (excluded)"
          % (frames, "on" if hw else "OFF (calls only)", len(fns), lost, ms(hook)), file=report)
    if hw:
        t = [sum(f[3 + i] for f in fns) for i in range(nc)]
        pf = lambda n: t[C[n]] // frames
        print("all recorded: %.2f ms/frame; stall: memory %.0f %%, internal %.0f %%, VFPU %.0f %%; per frame: D-miss %d, "
              "I-miss %d, D-writeback %d, cached loads %d, stores %d, uncached loads %d"
              % (ms(t[0]), 100.0 * t[C["st_mem"]] / max(t[0], 1), 100.0 * t[C["st_int"]] / max(t[0], 1),
                 100.0 * t[C["st_vfpu"]] / max(t[0], 1), pf("dmiss"), pf("imiss"), pf("dwb"), pf("cld"), pf("cst"), pf("uncld")), file=report)
    key = {"excl": lambda f: f[3], "incl": lambda f: f[2], "calls": lambda f: f[1],
           "dmiss": lambda f: f[3 + C["dmiss"]], "imiss": lambda f: f[3 + C["imiss"]], "mstall": lambda f: f[3 + C["st_mem"]],
           "uncld": lambda f: f[3 + C["uncld"]]}[a.sort]
    fns.sort(key=key, reverse=True)
    if a.tsv:
        writer = csv.writer(sys.stdout, delimiter="\t", lineterminator="\n")
        writer.writerow(("runtime_pc", "calls", "frames", "exclusive_ms_per_frame",
                         "inclusive_ms_per_frame", *[f"exclusive_{n}_per_frame" for n in CN], "function"))
        for fn, calls, incl, *ex in fns[:a.top]:
            timing = (f"{ms(ex[0]):.6f}", f"{ms(incl):.6f}", *(f"{value / frames:.3f}" for value in ex))
            writer.writerow((f"{fn:08x}", calls, frames, *(timing if hw else [""] * len(timing)), name(fn)))
        return
    print("%-6s %8s %8s %8s %7s %5s %5s %5s %7s %7s %7s %6s %6s %7s  %s" % ("excl%", "excl ms", "incl ms", "calls/f", "cyc/cal",
          "mem%", "int%", "vfp%", "Dmiss/f", "Dmis/cl", "Imiss/f", "Dwb/f", "unc/f", "ld/f", "function"))
    for f in fns[:a.top]:
        fn, calls, incl = f[:3]
        ex = f[3:]
        sh = lambda n: 100.0 * ex[C[n]] / max(ex[0], 1)
        print("%5.1f%% %8.3f %8.3f %8.1f %7.0f %4.0f%% %4.0f%% %4.0f%% %7.0f %7.1f %7.0f %6.0f %6.0f %7.0f  %s" % (
            100.0 * ex[0] / max(tot, 1), ms(ex[0]), ms(incl), calls / frames, ex[0] / max(calls, 1),
            sh("st_mem"), sh("st_int"), sh("st_vfpu"), ex[C["dmiss"]] / frames, ex[C["dmiss"]] / max(calls, 1),
            ex[C["imiss"]] / frames, ex[C["dwb"]] / frames, ex[C["uncld"]] / frames, ex[C["cld"]] / frames, name(fn)))
    if a.callers:
        print("\ncallers of the top %d (inclusive ms/frame, calls/frame):" % a.callers)
        by = {}
        for fn, caller, calls, incl in edges:
            by.setdefault(fn, []).append((incl, calls, caller))
        for f in fns[:a.callers]:
            rows = sorted(by.get(f[0], []), reverse=True)[:6]
            print("  %s" % name(f[0]))
            for incl, calls, caller in rows:
                print("      %8.3f ms %7.1f  <- %s" % (ms(incl), calls / frames, name(caller)))


if __name__ == "__main__":
    sys.exit(main())

#!/usr/bin/env python3
"""cpusamp.py: map build/cpusamp.bin (port/devtest/cpusamp, pairs of u32 pc / thread uid) to functions of re4.elf.

usage: cpusamp.py BASE_HEX [--bin build/cpusamp.bin] [--elf build/link/re4.elf] [--thread UID_HEX] [--top 50]
BASE = the re4 module's TextAddr from `pspsh -n -e "modinfo <uid>"`."""
import argparse, collections, os, struct, subprocess

A2L = os.path.expanduser("~/pspdev/bin/psp-addr2line")
R = os.path.join(os.path.dirname(__file__), "../../..")
ap = argparse.ArgumentParser()
ap.add_argument("base")
ap.add_argument("--bin", default=os.path.join(R, "build/cpusamp.bin"))
ap.add_argument("--elf", default=os.path.join(R, "build/link/re4.elf"))
ap.add_argument("--thread")
ap.add_argument("--top", type=int, default=50)
ap.add_argument("--tag", type=int, help="only samples whose phase tag is this (1 + prof mark index, 0 = frame start)")
ap.add_argument("--tags", action="store_true", help="print the sample count per phase tag")
ap.add_argument("--lines", help="per source line histogram of the samples in functions whose name contains this")
a = ap.parse_args()
base = int(a.base, 16)
d = open(a.bin, "rb").read()
pairs = [struct.unpack_from("<II", d, i) for i in range(0, len(d) - 7, 8)]
tags = collections.Counter(t >> 24 for _, t in pairs)
pairs = [(p, t & 0xFFFFFF, t >> 24) for p, t in pairs]
thr = collections.Counter(t for _, t, _ in pairs)
print("samples %d, by thread: %s" % (len(pairs), ", ".join("%08x %d" % kv for kv in thr.most_common(6))))
if a.tags:
    print("by tag: " + ", ".join("%d %d" % kv for kv in sorted(tags.items())))
if a.thread:
    pairs = [p for p in pairs if p[1] == int(a.thread, 16) & 0xFFFFFF]
if a.tag is not None:
    pairs = [p for p in pairs if p[2] == a.tag]
pcs = [p for p, _, _ in pairs]
inside = sorted(set(p for p in pcs if base <= p < base + 0x2000000))
out = subprocess.run([A2L, "-f", "-C", "-e", a.elf] + ["0x%x" % (p - base) for p in inside], capture_output=True, text=True).stdout.splitlines()
nm = {p: out[i * 2] for i, p in enumerate(inside)}
fn = collections.Counter(nm.get(p, "<kernel/lib %02x..>" % (p >> 24)) for p in pcs)
for f, c in fn.most_common(a.top):
    print("%5.1f%% %6d  %s" % (100.0 * c / max(1, len(pcs)), c, f[:110]))
if a.lines:
    sel = [p for p in pcs if a.lines in nm.get(p, "")]
    ln = subprocess.run([A2L, "-e", a.elf] + ["0x%x" % (p - base) for p in sorted(set(sel))], capture_output=True, text=True).stdout.splitlines()
    lm = {p: ln[i].rsplit("/", 1)[-1] for i, p in enumerate(sorted(set(sel)))}
    print("-- %s: %d samples by line" % (a.lines, len(sel)))
    for l, c in collections.Counter(lm[p] for p in sel).most_common(25):
        print("%6d  %s" % (c, l))

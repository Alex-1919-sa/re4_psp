#!/usr/bin/env python3
"""stick.py PACKAGE_DIR: copies a memory-stick package (.../PSP/GAME/RE4PSP) over psplink to ms0:/PSP/GAME/RE4PSP and checks it
(port/devtest/stickcopy). Files already right on the stick are kept; nothing is deleted. Run again = check."""
import os, re, subprocess, sys, time, zlib
ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "../../.."))
SH = os.path.expanduser("~/pspdev/bin/pspsh")


def crc(p):
    c = 0
    with open(p, "rb") as f:
        while b := f.read(1 << 22):
            c = zlib.crc32(b, c)
    return c


def main():
    src, w = os.path.abspath(sys.argv[1]), ROOT + "/build/stick"
    os.makedirs(w, exist_ok=True)
    files = sorted(os.path.relpath(os.path.join(d, f), src) for d, _, fs in os.walk(src, followlinks=True) for f in fs if f != ".DS_Store")
    assert "EBOOT.PBP" in files, "not a package: " + src
    files.sort(key=lambda f: f == "EBOOT.PBP")      # last: a half copy has no game entry in the menu
    total = sum(os.path.getsize(src + "/" + f) for f in files)
    with open(w + "/list.txt", "w") as o:
        for f in files:
            o.write("%08x %d %s\n" % (crc(src + "/" + f), os.path.getsize(src + "/" + f), f))
    if os.path.islink(w + "/RE4PSP"):
        os.unlink(w + "/RE4PSP")
    os.symlink(src, w + "/RE4PSP")
    open(w + "/log.txt", "w").close()
    lock = ROOT + "/build/.device-run.lock"
    os.mkdir(lock)
    try:
        print("%d files, %d MB" % (len(files), total >> 20), flush=True)
        subprocess.run([SH, "-n", "-e", "reset"]); time.sleep(5)
        subprocess.run([SH, "-n", "-e", "ldstart host0:/stickcopy.prx"])
        t0, seen = time.time(), 0
        while True:
            time.sleep(3)
            s = open(w + "/log.txt", errors="replace").read()
            if len(s) > seen:
                print("%4d s  %s" % (time.time() - t0, s[seen:].strip().split("\n")[-2 if "STICKEND" in s else -1]), flush=True); seen = len(s); last = time.time()
            elif time.time() - max(t0, locals().get("last", t0)) > 600:
                sys.exit("stick: nothing for 10 minutes")
            if "STICKEND" in s:
                break
        bad = re.findall(r"^FAIL.*", s, re.M)
        print("\n".join(bad) or "stick: all files on the stick are right"); sys.exit(bool(bad))
    finally:
        os.rmdir(lock)


main()

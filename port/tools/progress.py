#!/usr/bin/env python3
"""Live progress of the current long job: phase, files done / total, ETA, plan steps (user 2026-12-04: every long job).
usage: progress.py [--once]     (refreshes every 5 s; Ctrl-C to stop)
The job: build/run/job.txt, lines `log=PATH`, `out=DIR`, `phases=A|B|...|DONE`. The job's log marks phases with
`== $(date) PHASE` or `== $(date) PHASE: N files`; files done = .das / .drs / .dat / .vgs under out newer than the phase start."""
import glob
import os
import re
import sys
import time
from datetime import datetime

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
JOB, LOG, OUT, PHASES = {}, "", "", []


def load_job():
    """build/run/job.txt, read again every refresh (a new job shows up without restarting the tab)"""
    global LOG, OUT, PHASES
    JOB.clear()
    JOB.update({"log": "build/run/reconv_tail.log", "out": "build/disc_new", "phases": "DONE"})
    try:
        JOB.update(ln.strip().split("=", 1) for ln in open(os.path.join(ROOT, "build", "run", "job.txt")) if "=" in ln)
    except OSError:
        pass
    LOG, OUT, PHASES = os.path.join(ROOT, JOB["log"]), os.path.join(ROOT, JOB["out"]), JOB["phases"].split("|")
PLAN = ["1 PS2 disc pipeline: ISO/AFS reader, rooms whole (.dat: SMD, SAT, AEV, ESL, LIT, EFF)",
        "2 PS2 textures as CLUT4/8 + mips (native PS2 palettes)",
        "3 PS2 em/pl/ss/etc/font: every remaining file from PS2",
        "4 PS2 sound (.snd SPU2 banks -> SAS), bgm ADX -> AT3, movies BIO4MOV",
        "5 cutscenes: GC evd -> PS2 event FMV (game code)",
        "6 GC disc removed: build + setup without disc1/2.gcm",
        "7 per-model render (matrix, lights, CALL)",
        "8 VFPU + scratchpad EmMgr.move"]


def bar(frac, width=40):
    n = int(round(max(0.0, min(1.0, frac)) * width))
    return "[" + "#" * n + "-" * (width - n) + "] %3d%%" % round(100 * frac)


def phases():
    """[(name, start datetime, total files or None)] in log order"""
    out = []
    for ln in open(LOG, errors="replace"):
        m = re.match(r"== (\w{3} \w{3} +\d+ [\d:]+ \w+ \d{4}) (.*)", ln.strip())
        if m:
            t = datetime.strptime(re.sub(r" +", " ", m.group(1)), "%a %b %d %H:%M:%S %Z %Y")
            name, tot = m.group(2), None
            k = re.match(r"(.*): (\d+) files", name)
            if k:
                name, tot = k.group(1), int(k.group(2))
            out.append((name, t, tot))
    return out


def files_since(t):
    ts = t.timestamp()
    return sum(1 for pat in ("*.d[ar][st]", "*.vgs") for p in glob.glob(os.path.join(OUT, "**", pat), recursive=True)
               if os.path.getmtime(p) > ts)


def show():
    load_job()
    ph = phases() if os.path.exists(LOG) else []
    now = datetime.now()
    lines = ["RE4 PSP job %s  %s" % (os.path.basename(LOG), now.strftime("%H:%M:%S")), ""]
    cur = ph[-1] if ph else ("waiting", now, None)
    names = [p[0] for p in ph]
    k = max([i for i, p in enumerate(PHASES) if p in names] or [-1])
    if cur[0] == "DONE":
        k = len(PHASES) - 1
    lines.append("phase %d/%d  %-22s %s" % (min(k + 1, max(1, len(PHASES) - 1)), max(1, len(PHASES) - 1), cur[0], bar(k / max(1, len(PHASES) - 1))))
    if cur[2]:
        done = min(files_since(cur[1]), cur[2])
        el = (now - cur[1]).total_seconds()
        eta = el / done * (cur[2] - done) if done else 0
        lines.append("files %3d/%-3d               %s  %s" % (done, cur[2], bar(done / cur[2]),
                     ("ETA %d min" % (eta / 60 + 0.5)) if done else "ETA --"))
    lines.append("elapsed in phase %d min" % ((now - cur[1]).total_seconds() / 60))
    lines += ["", "plan (report section 6 + PS2-only):"]
    step = int(JOB.get("step", 0))
    for i, s in enumerate(PLAN):
        lines.append("  %s %s" % ("[x]" if i < step else "[>]" if i == step else "[ ]", s))
    return "\n".join(lines)


if __name__ == "__main__":
    if "--once" in sys.argv:
        print(show())
        sys.exit(0)
    try:
        while True:
            sys.stdout.write("\033[2J\033[H" + show() + "\n")
            sys.stdout.flush()
            time.sleep(5)
    except KeyboardInterrupt:
        pass

#!/usr/bin/env python3
"""One progress bar for the data build: ps2build.sh ... | buildbar.py   (build.sh; the full text is in build/data.log)
Reads the step lines ("== DATE NAME ...") and the steps' own progress ("conv: 41% ...", "ps2bgm: 12/185 ...").
Not on a terminal: the text passes through unchanged. A build that stops early: its last lines are shown."""
import collections
import os
import re
import select
import shutil
import sys
import time

STEPS = {"conv": "models and textures", "bgm": "music", "events": "movie events", "movies": "movies", "roominfo": "room list",
         "gedup": "sharing equal models", "cliptab": "clip cells", "index": "file list"}      # name in the step line -> text


class State:
    """the bar is the current step's own progress and speed: how long the steps take against each other depends on the computer"""
    def __init__(self):
        self.step, self.part, self.t0, self.t1, self.done = None, 0.0, time.time(), time.time(), False

    def line(self, s):
        m = re.match(r"== .* \d{4} (\w+)", s)
        if m and m[1] == "DONE":
            self.done, self.part = True, 1.0
        elif m and m[1] in STEPS:
            self.step, self.part, self.t1 = m[1], 0.0, time.time()
        elif self.step:
            m = re.match(r"\w+: (?:(\d+)%|(\d+)/(\d+)) ", s)
            if m:
                self.part = int(m[1]) / 100 if m[1] else int(m[2]) / int(m[3])

    def text(self, width):
        f, now = self.part, time.time()
        clock = "%d:%02d" % ((now - self.t0) // 60, (now - self.t0) % 60)
        if self.done:
            return "data finished in " + clock
        if not self.step:
            return clock
        el = now - self.t1
        left = "  about %d min left in this step" % (el / f * (1 - f) / 60 + 1) if el > 20 and f > 0.03 else ""   # too early to tell before
        head = "step %d/%d %s " % (list(STEPS).index(self.step) + 1, len(STEPS), STEPS[self.step])
        tail = " %3d%%  %s%s" % (100 * f, clock, left)
        n = max(10, min(30, width - len(head) - len(tail) - 3))
        return (head + "[" + "#" * int(f * n) + "-" * (n - int(f * n)) + "]" + tail)[:width - 1]


def main():
    tty, st, last, buf = sys.stdout.isatty(), State(), collections.deque(maxlen=30), b""
    while True:
        if select.select([0], [], [], 1)[0]:
            data = os.read(0, 65536)
            if not data:
                break
            if not tty:
                os.write(1, data)
                continue
            *lines, buf = (buf + data).split(b"\n")
            for ln in lines:
                last.append(ln.decode(errors="replace"))
                st.line(last[-1])
        if tty:
            sys.stdout.write("\r\033[K" + st.text(shutil.get_terminal_size().columns))
            sys.stdout.flush()
    if tty:
        print("\r\033[K" + st.text(shutil.get_terminal_size().columns))
        if not st.done:
            print("\n".join([*last, buf.decode(errors="replace"), "The build stopped. Full text: build/data.log"]))


def self_check():
    s = State()
    d = "== Tue Dec 22 03:03:18 CET 2026 "
    s.line(d + "conv ps2: 788 files")
    s.line("conv: 50% (300 of 788 files)")
    s.t1 -= 120                                  # half in two minutes: two more
    assert s.step == "conv" and s.part == 0.5 and "step 1/8" in s.text(120) and "about 3 min" in s.text(120), s.text(120)
    s.line(d + "pvs + occl r101")                # runs beside conv: not a step of the bar
    assert s.step == "conv"
    s.line(d + "bgm")
    s.line("ps2bgm: 37/185 bio4bgm_s000 8.6 s")
    assert s.part == 0.2 and "left" not in s.text(120) and len(s.text(60)) < 60
    s.line(d + "DONE")
    assert s.done


if __name__ == "__main__":
    try:
        self_check() if "--check" in sys.argv else main()
    except KeyboardInterrupt:
        print()
        sys.exit(130)

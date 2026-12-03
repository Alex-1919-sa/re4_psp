#!/usr/bin/env python3
"""Resolve and count partsWorldCalc caller sites in scoped PSP logs."""
import argparse
import os
import re
import subprocess
from collections import Counter
from pathlib import Path

CALLER = re.compile(r"^bone caller ([0-9a-f]+) (\d+)$")
FRAME = re.compile(r"^gx: frame (\d+):")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path)
    parser.add_argument("elf", type=Path)
    parser.add_argument("base", type=lambda text: int(text, 16))
    parser.add_argument("--start", type=int, default=1560)
    parser.add_argument("--end", type=int, default=1920)
    args = parser.parse_args()

    counts = Counter()
    pending = Counter()
    overflow = 0
    pending_overflow = 0
    for line in args.log.read_text(errors="replace").splitlines():
        if match := CALLER.fullmatch(line):
            pending[int(match[1], 16)] += int(match[2])
        elif line.startswith("bone caller overflow "):
            pending_overflow += int(line.split()[-1])
        elif match := FRAME.match(line):
            if args.start < int(match[1]) <= args.end:
                counts.update(pending)
                overflow += pending_overflow
            pending.clear()
            pending_overflow = 0

    if not counts:
        parser.error("no caller records in the selected frame window")
    pspdev = Path(os.environ.get("PSPDEV", str(Path.home() / "pspdev")))
    ordered = counts.most_common()
    # The MIPS link register points past both the call and its delay slot.
    addresses = [hex(pc - args.base - 8) for pc, _ in ordered]
    names = subprocess.check_output(
        [str(pspdev / "bin/psp-addr2line"), "-f", "-C", "-e", str(args.elf), *addresses],
        text=True,
    ).splitlines()
    for i, (pc, count) in enumerate(ordered):
        print(f"{count:6d}  {pc:08x}  {names[2 * i]}  {names[2 * i + 1]}")
    if overflow:
        print(f"Unattributed calls (caller table overflow): {overflow}")


if __name__ == "__main__":
    main()

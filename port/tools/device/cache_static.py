#!/usr/bin/env python3
"""Rank linked PSP functions and report static code footprint and memory operations."""

import argparse
from bisect import bisect_right
from collections import Counter, defaultdict
import csv
import os
from pathlib import Path
import re
import struct
import subprocess
import sys


# PSP-2000 Allegrex L1 I-cache geometry. Use the linked PRX load address
# because relocating by a non-line-aligned base changes line boundaries.
LINE_BYTES = 64
SET_COUNT = 128
WAYS = 2
INSTRUCTION = re.compile(r"^\s*([\da-f]+):\s+[\da-f]{8}\s+(\S+)(?:\s+(.*))?$")
TARGET = re.compile(r"(?:^|,)\s*([0-9a-f]+)\s+<")
STACK = re.compile(r"\(\$?sp\)")
LOAD = re.compile(r"^(?:lb[u]?|lh[u]?|lw[lru]?|lwc[012]|ll|lv[lr]?\.[sq])$")
STORE = re.compile(r"^(?:sb|sh|sw[lr]?|swc[012]|sc|sv[lr]?\.[sq])$")


def sample_count(row, phase):
    if phase is None:
        return int(row["samples"])
    counts = dict(entry.split(":") for entry in row["phase_samples"].split(",") if entry)
    return int(counts.get(str(phase), 0))


def code_lines(address, size, base):
    return range((address + base) // LINE_BYTES, (address + base + size - 1) // LINE_BYTES + 1)


def layout(rows, base):
    lines = {line for row in rows for line in
             code_lines(int(row["address"], 16), int(row["bytes"]), base)}
    sets = Counter(line % SET_COUNT for line in lines)
    return lines, sets


def sampled_lines(capture, rows, base):
    starts = sorted((int(row["address"], 16), int(row["bytes"])) for row in rows)
    addresses = [addr for addr, _ in starts]
    by_phase = defaultdict(set)
    for pc, context in struct.iter_unpack("<II", capture.read_bytes()):
        index = bisect_right(addresses, pc - base) - 1
        if index >= 0 and pc - base < starts[index][0] + starts[index][1]:
            by_phase[context >> 24].add(pc // LINE_BYTES)
    return by_phase


def phase_summary(rows, base, coverage, observed, writer):
    phases = sorted({int(entry.split(":")[0]) for row in rows
                     for entry in row["phase_samples"].split(",") if entry})
    writer.writerow(("tag", "attributed_samples", "covered_samples", "bodies", "code_lines",
                     "sampled_code_lines", "code_kib", "overfull_sets", "fits_2_way_icache",
                     "scratchpad_body_bytes_fit"))
    for phase in phases:
        ranked = sorted(rows, key=lambda row: sample_count(row, phase), reverse=True)
        total = sum(sample_count(row, phase) for row in ranked)
        covered = 0
        for end, row in enumerate(ranked, start=1):
            covered += sample_count(row, phase)
            if covered >= coverage * total:
                break
        hot = ranked[:end]
        lines, sets = layout(hot, base)
        overfull = sum(n > WAYS for n in sets.values())
        size = sum(int(row["bytes"]) for row in hot)
        sampled = len(lines & observed[phase]) if observed is not None else ""
        writer.writerow((phase, total, covered, end, len(lines), sampled, f"{size / 1024:.2f}", overfull,
                         int(not overfull), int(size <= 16 * 1024 - 8)))


def instructions(objdump, elf, address, size):
    output = subprocess.check_output([
        str(objdump), "-dz", f"--start-address={address}", f"--stop-address={address + size}",
        str(elf),
    ], text=True)
    counts = Counter()
    for line in output.splitlines():
        if not (match := INSTRUCTION.match(line)):
            continue
        pc, op, operands = match.groups()
        operands = operands or ""
        counts["instructions"] += 1
        if LOAD.fullmatch(op):
            counts["loads"] += 1
            counts["sp loads"] += bool(STACK.search(operands))
        elif STORE.fullmatch(op):
            counts["stores"] += 1
            counts["sp stores"] += bool(STACK.search(operands))
        if op in {"jal", "jalr", "bal", "bgezal", "bltzal", "bgezall", "bltzall"}:
            counts["calls"] += 1
        elif op.startswith("b") or op == "j":
            if target := TARGET.search(operands):
                destination = int(target[1], 16)
                if address <= destination < int(pc, 16):
                    counts["back edges"] += 1
    return counts


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("elf", type=Path)
    parser.add_argument("inventory", type=Path, help="function_inventory.py TSV for this ELF")
    parser.add_argument("text_base", type=lambda s: int(s, 16))
    view = parser.add_mutually_exclusive_group()
    view.add_argument("--phase", type=int, help="rank by this profiler phase tag")
    view.add_argument("--phase-summary", action="store_true", help="size the hot bodies of every sampled tag")
    parser.add_argument("--coverage", type=float, default=0.9,
                        help="fraction of attributed samples to cover per tag in the summary")
    parser.add_argument("--pcs", type=Path, help="matching raw PC capture for sampled-line coverage")
    parser.add_argument("--top", type=int, default=24, help="number of functions to disassemble")
    args = parser.parse_args()
    if args.top < 1:
        parser.error("--top must be positive")
    if not 0 < args.coverage <= 1:
        parser.error("--coverage must be in (0, 1]")

    with args.inventory.open(newline="") as f:
        rows = [row for row in csv.DictReader(f, delimiter="\t") if row["address"]]
    if not rows:
        parser.error("the inventory has no linked bodies")
    writer = csv.writer(sys.stdout, delimiter="\t", lineterminator="\n")
    observed = sampled_lines(args.pcs, rows, args.text_base) if args.pcs else None
    if args.phase_summary:
        phase_summary(rows, args.text_base, args.coverage, observed, writer)
        return

    rows.sort(key=lambda row: sample_count(row, args.phase), reverse=True)
    hot = [
        (row, int(row["address"], 16), int(row["bytes"]))
        for row in rows[:args.top] if sample_count(row, args.phase)
    ]
    if not hot:
        parser.error("no sampled functions for this selection")

    lines, occupancy = layout((row for row, _, _ in hot), args.text_base)
    conflicts = sum(count > WAYS for count in occupancy.values())
    print(f"{len(hot)} bodies: {len(lines)} unique cache lines, "
          f"{conflicts} of {SET_COUNT} sets over {WAYS} ways if all bodies are resident",
          file=sys.stderr)

    pspdev = Path(os.environ.get("PSPDEV", str(Path.home() / "pspdev")))
    objdump = pspdev / "bin/psp-objdump"
    counters = ("instructions", "loads", "sp loads", "stores", "sp stores", "calls", "back edges")
    touched = observed[args.phase] if args.phase is not None and observed is not None else None
    if args.phase is None and observed is not None:
        touched = set().union(*observed.values())
    writer.writerow(("address", "bytes", "samples", "code_lines", "sampled_code_lines", "lines_in_overfull_sets",
                     *(name.replace(" ", "_") for name in counters), "function"))
    for row, address, size in hot:
        own = code_lines(address, size, args.text_base)
        overfull = sum(occupancy[line % SET_COUNT] > WAYS for line in own)
        counts = instructions(objdump, args.elf, address, size)
        sampled = sum(line in touched for line in own) if touched is not None else ""
        writer.writerow((row["address"], size, sample_count(row, args.phase), len(own), sampled, overfull,
                         *(counts[name] for name in counters), row["function"]))


if __name__ == "__main__":
    main()

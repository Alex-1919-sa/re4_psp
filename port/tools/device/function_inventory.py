#!/usr/bin/env python3
"""Export a linked PSP function inventory and attribute normal-build PC samples."""
import argparse
import bisect
import csv
import os
import struct
import subprocess
import sys
from collections import Counter, defaultdict
from pathlib import Path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("elf", type=Path)
    parser.add_argument("capture", type=Path)
    parser.add_argument("text_base", type=lambda s: int(s, 16))
    args = parser.parse_args()
    pspdev = Path(os.environ.get("PSPDEV", str(Path.home() / "pspdev")))
    nm = subprocess.check_output(
        [str(pspdev / "bin/psp-nm"), "-S", "-n", "-C", "--defined-only", str(args.elf)], text=True
    )
    functions = defaultdict(set)
    sizes = {}
    for line in nm.splitlines():
        fields = line.split(maxsplit=3)
        if len(fields) != 4 or fields[2] not in {"T", "t", "W", "w"}:
            continue
        addr, size = (int(field, 16) for field in fields[:2])
        if size:
            functions[addr].add(fields[3])
            sizes[addr] = max(sizes.get(addr, 0), size)

    # Linker aliases share one body and must not double count its time.
    starts = sorted(functions)
    bodies = [(addr, sizes[addr]) for addr in starts]
    scratch_concat = next((addr for addr in starts if "re4_concat_ram" in functions[addr]), None)
    counts = Counter()
    phases = defaultdict(Counter)
    unknown = Counter()
    total = 0
    for pc, context in struct.iter_unpack("<II", args.capture.read_bytes()):
        offset = pc - args.text_base
        if scratch_concat is not None and 0x11000 <= pc < 0x11000 + sizes[scratch_concat]:
            offset = scratch_concat + pc - 0x11000
        index = bisect.bisect_right(starts, offset) - 1
        total += 1
        if index >= 0:
            addr, size = bodies[index]
            if offset < addr + size:
                counts[index] += 1
                phases[index][context >> 24] += 1
                continue
        unknown["kernel" if pc >= 0x88000000 else "outside sized symbols"] += 1

    writer = csv.writer(sys.stdout, delimiter="\t", lineterminator="\n")
    writer.writerow(("address", "bytes", "samples", "capture_percent", "nominal_sample_ms", "phase_samples", "function"))
    for index, (addr, size) in sorted(enumerate(bodies), key=lambda entry: (-counts[entry[0]], entry[1])):
        count = counts[index]
        writer.writerow((f"{addr:08x}", size, count, f"{100*count/max(total, 1):.4f}",
                         f"{count*0.3:.1f}" if count else "", ",".join(f"{tag}:{n}" for tag, n in
                         phases[index].most_common()), " | ".join(sorted(functions[addr]))))
    for label, count in unknown.items():
        writer.writerow(("", "", count, f"{100*count/max(total, 1):.4f}", f"{count*0.3:.1f}", "", f"<{label}>"))
    print(f"{len(bodies)} bodies, {len(counts)} sampled, {total} samples, {sum(unknown.values())} unattributed",
          file=sys.stderr)


if __name__ == "__main__":
    main()

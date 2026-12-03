"""Count static GC room placements that have a unique PS2 placement at the same transform.

Use the original GC disc and PS2 AFS. Placement matches are candidates for comparing
mesh bounds and materials, never a licence to replace a numbered GC work.
"""
import argparse
from collections import defaultdict
from dataclasses import dataclass
from pathlib import Path
import struct

import conv
import ps2swap
import yz2


@dataclass
class Placement:
    name: str
    model: memoryview
    native_ps2: bool


def placements(body, ps2, endian, filename):
    _, rel, entries = ps2swap.parse_body(body, endian == ">")
    transforms = []
    for index, (tag, offset) in enumerate(entries):
        if not offset or tag != "SMD":
            continue
        smd = ps2swap.entry_bytes(body, entries, rel, index)
        # The PS2 AFS includes embedded GC-format SMDs in little-endian containers.
        native_ps2 = ps2 and int.from_bytes(smd[4:8], "little") in range(16, len(smd))
        order = "<" if native_ps2 else ">"
        count = struct.unpack_from(order + "H", smd, 2)[0]
        start = 16
        if smd[1] & 1:
            groups = struct.unpack_from(order + "I", smd, start)[0]
            start += 4 * (1 + groups)
        stride, ids, vec_stride = (64, 48, 16) if native_ps2 else (72, 36, 12)
        if start + count * stride > len(smd):
            raise ValueError("SMD placement table exceeds entry")
        for i in range(count):
            work = start + i * stride
            model, texture, motion, number = smd[work + ids:work + ids + 4]
            if 255 in (model, texture, number) or motion != 255:
                continue
            transform = tuple(value for j in range(3) for value in
                              struct.unpack_from(order + "3f", smd, work + j * vec_stride))
            bin_table = struct.unpack_from(order + "I", smd, 4)[0]
            if not bin_table:
                continue
            relative = struct.unpack_from(order + "I", smd, bin_table + 4 * model)[0]
            if not relative:
                continue
            offset = bin_table + relative
            if offset >= len(smd):
                raise ValueError(f"{filename}: invalid BIN offset {offset:#x}")
            # The mesh parser checks section sizes, including the tail after the last part.
            table_size = struct.unpack_from(order + "I", smd, bin_table)[0]
            offsets = struct.unpack_from(order + f"{table_size // 4}I", smd, bin_table)
            texture_table = struct.unpack_from(order + "I", smd, 8)[0]
            end = min([bin_table + x for x in offsets if x > relative]
                      + [x for x in (texture_table, len(smd)) if x > offset])
            placement = Placement(f"{filename}:SMD{index}/work{i}/BIN{model}",
                                  memoryview(smd)[offset:end], native_ps2)
            transforms.append((transform, placement))
    return transforms


def triangle_count(placement):
    model = placement.model
    if placement.native_ps2:
        return sum(1 for _, _, batches in ps2swap.ps2_parts(model)
                   for _, vertices in batches for _, normal, _ in vertices[2:] if not normal[3])
    count = struct.unpack_from(">H", model, 0x1a)[0]
    part = struct.unpack_from(">I", model, 0x1c)[0]
    triangles = 0
    for _ in range(count):
        size, polygons = struct.unpack_from(">II", model, part + 0x18)
        triangles += polygons
        part += 32 + ((size + 31) & ~31)
        if part > len(model):
            raise ValueError("display list exceeds BIN")
    return triangles


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("image")
    parser.add_argument("rooms", nargs="+", help="room stems, e.g. r100 r103")
    parser.add_argument("--candidates", action="store_true", help="decode unique pairs and compare triangle counts")
    args = parser.parse_args()
    disc = conv.Disc(args.image)
    for room in args.rooms:
        gc, ps = [], []
        for path in sorted(disc.files):
            stem = Path(path).stem
            if not (stem == room or stem.startswith(room + "_")):
                continue
            if path.endswith(".das"):
                raw, _, _ = yz2.decode(bytes(disc.file(path)), 0x400)
            elif path.endswith(".dat"):
                raw = disc.file(path)
            else:
                continue
            gc.extend(placements(raw, False, ">", path))
        afs = ps2swap.afs()
        for name in sorted(afs.index):
            stem = Path(name).stem
            if not name.endswith(".dat") or not (stem == room or stem.startswith(room + "_")):
                continue
            raw = afs.get(name)
            # Block containers can be big endian even when the main room is little endian.
            endian = "<" if int.from_bytes(raw[:4], "little") <= (len(raw) - 16) // 8 else ">"
            ps.extend(placements(raw, True, endian, name))
        left, right = defaultdict(list), defaultdict(list)
        for key, placement in gc:
            left[key].append(placement)
        for key, placement in ps:
            right[key].append(placement)
        pairs = [(items[0], right[t][0]) for t, items in left.items() if len(items) == len(right[t]) == 1]
        unique = len(pairs)
        ambiguous = sum(len(items) for t, items in left.items() if right[t]) - unique
        print(f"{room}: GC {len(gc)}, PS2 {len(ps)}, unique {unique}, ambiguous {ambiguous}, unmatched {len(gc)-unique-ambiguous}")
        if args.candidates:
            for source, target in pairs:
                try:
                    print(f"  {source.name} -> {target.name}: {triangle_count(source)} -> {triangle_count(target)} triangles")
                except (IndexError, ValueError, struct.error) as error:
                    print(f"  {source.name} -> {target.name}: {error}")


if __name__ == "__main__":
    main()

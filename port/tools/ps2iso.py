#!/usr/bin/env python3
"""The PS2 disc image (SLUS-21134) read in place: ISO9660 DATA/*.AFS, no extraction (maintainer 2026-12-17: the game
builds from the PS2 disc alone).

BIO4MOV.AFS / BIO4MOV2.AFS hold the cutscenes: rNNNsNN.evd (event packets, same EvtHeader as decomp/include/event.h)
plus rNNNsNN.sfd of the same name, and the few named movies the game code opens (movie/r214_ev.sfd ...).
156 evd are little-endian movie events (cameras, subtitles, timing; the picture is the sfd): copied as they are.
3 are big-endian real-time events with models (r100s99, r117s90, r317s15): not converted yet, skipped with a note.

usage: ps2iso.py events [--out DIR]                 evd/*.evd (little-endian ones)
       ps2iso.py movies [--out DIR] [--only N ...]   movie/NAME.{pmf,vgs} via avconv.py (default: the names game code opens)
ISO: $RE4_PS2_ISO (default ../Resident Evil 4 (USA).iso next to the checkout)."""
import argparse
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
ISO = os.environ.get("RE4_PS2_ISO", os.path.join(os.path.dirname(ROOT), "Resident Evil 4 (USA).iso"))
# The movies the game code opens by name. GC-only names point at PS2 ones in game code: demo0 -> demo1, adaend_c ->
# adaend_m, ending -> r333s20 (the PS2 ending, 243 s), opening -> r120s99 (r120.cpp; an event movie, converted with those).
GAME_MOVIES = ["r214_ev", "r229_ev", "r333_ev", "adaend_m", "demo1", "r333s20", "r500_ev", "r51d_ev",
               "r317s03c"]     # a rest of a scene (event.cpp EvtMovieOpenRest) without an evd of its own
# Cutscenes on the disc that no game code starts: not converted, they would only take memory stick space. (r221s00, r332s30 and
# r332s41 are used since Separate Ways: its movie browser, r51f.cpp, and r51e.cpp.)
UNUSED_MOVIES = {"r332s40", "r517s00", "r517s02"}


def find(path, iso=None):
    """(byte offset, size) of a file in the ISO9660 image"""
    with open(iso or ISO, "rb") as f:
        f.seek(16 * 2048)
        pvd = f.read(2048)
        if pvd[1:6] != b"CD001":
            raise SystemExit("ps2iso: %s is not an ISO9660 image" % (iso or ISO))
        root = pvd[156:156 + 34]
        lba, size = struct.unpack_from("<I", root, 2)[0], struct.unpack_from("<I", root, 10)[0]
        for part in path.upper().split("/"):
            f.seek(lba * 2048)
            d, o, hit = f.read(size), 0, None
            while o < len(d):
                ln = d[o]
                if ln == 0:
                    o = (o // 2048 + 1) * 2048
                    continue
                nl = d[o + 32]
                if d[o + 33:o + 33 + nl].decode("latin-1").split(";")[0] == part:
                    hit = struct.unpack_from("<I", d, o + 2)[0], struct.unpack_from("<I", d, o + 10)[0]
                o += ln
            if hit is None:
                raise SystemExit("ps2iso: %s not in %s" % (path, iso or ISO))
            lba, size = hit
    return lba * 2048, size


class Afs:
    """An AFS archive inside the ISO: u32 'AFS\\0', count, {ofs, size}[count], {name table ofs, size}; names 0x30 each.
    .names in entry order (names repeat); .index: name -> first non-empty entry; .get(name) / .read(i) -> bytes."""
    def __init__(self, name, iso=None):
        self.base, _ = find("DATA/" + name, iso)
        self.f = open(iso or ISO, "rb")
        self.f.seek(self.base)
        if self.f.read(4) != b"AFS\0":
            raise SystemExit("ps2iso: DATA/%s is not an AFS archive" % name)
        n = struct.unpack("<I", self.f.read(4))[0]
        t = struct.unpack("<%dI" % (2 * n), self.f.read(8 * n))
        self.ents = [(t[2 * i], t[2 * i + 1]) for i in range(n)]
        no, ns = struct.unpack("<II", self.f.read(8))
        self.f.seek(self.base + no)
        nb = self.f.read(ns)
        self.names = [nb[0x30 * i:0x30 * i + 0x20].split(b"\0")[0].decode("latin-1").lower() for i in range(n)]
        self.index = {}
        for i, nm in enumerate(self.names):
            if self.ents[i][1] and nm not in self.index:
                self.index[nm] = i

    def read(self, i):
        o, s = self.ents[i]
        return os.pread(self.f.fileno(), s, self.base + o)   # not seek + read: forked workers (Linux) share the file position

    def get(self, name):
        i = self.index.get(name.lower())
        return None if i is None else self.read(i)


class MovDisc:
    """conv.Disc stand-in over BIO4MOV*.AFS: movie/NAME.sfd and evd/NAME.evd (for avconv.convert and events())"""
    id = "SLUS21134-MOV"

    def __init__(self):
        self.src = {}
        for an in ("BIO4MOV.AFS", "BIO4MOV2.AFS"):
            a = Afs(an)
            for nm, i in a.index.items():
                ext = os.path.splitext(nm)[1]
                if ext in (".sfd", ".evd"):
                    self.src.setdefault("%s/%s" % ("movie" if ext == ".sfd" else "evd", nm), (a, i))
        self.files = {p: (0, a.ents[i][1]) for p, (a, i) in self.src.items()}

    def file(self, path):
        a, i = self.src[path]
        return bytearray(a.read(i))


def events(out):
    """evd/*.evd: the little-endian movie events as they are; big-endian real-time events skipped (named)"""
    disc = MovDisc()
    os.makedirs(os.path.join(out, "evd"), exist_ok=True)
    done, skipped = 0, []
    for path in sorted(p for p in disc.files if p.startswith("evd/")):
        d = disc.file(path)
        if d[:5] != b"event":
            raise SystemExit("ps2iso: %s: no event tag" % path)
        if struct.unpack_from("<I", d, 0x40)[0] > len(d):     # pacOfs: a big-endian header reads past the file
            skipped.append(os.path.basename(path))
            continue
        with open(os.path.join(out, path), "wb") as f:
            f.write(d)
        done += 1
    print("ps2iso: %d events -> %s/evd; big-endian real-time events not converted: %s" % (done, out, " ".join(skipped)))


def event_movies(disc):
    """movies of the cutscenes (event.cpp EvtMovieOpen): one per evd, the ...c ones too (the rest of a scene after a
    skip, EvtMovieOpenRest). r5xx: Separate Ways."""
    names = [os.path.basename(p)[:-4] for p in disc.files if p.startswith("evd/")]
    return sorted(n for n in names if "movie/%s.sfd" % n in disc.files and n not in UNUSED_MOVIES)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("what", choices=["events", "movies"])
    ap.add_argument("--out", default=os.path.join(ROOT, "build", "disc_act"))
    ap.add_argument("--only", nargs="*", help="movies: names (default: %s and every cutscene)" % " ".join(GAME_MOVIES))
    a = ap.parse_args()
    if a.what == "events":
        events(a.out)
    else:
        sys.path.insert(0, HERE)
        import avconv
        disc = MovDisc()
        names = a.only or dict.fromkeys(GAME_MOVIES + event_movies(disc))
        avconv.convert(disc, list(names), a.out)


if __name__ == "__main__":
    sys.exit(main())

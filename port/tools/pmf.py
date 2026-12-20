#!/usr/bin/env python3
"""H.264 elementary stream -> PMF, the movie file the PSP firmware plays (sceMpeg; port/glue/mov.c). Video only.

A PMF is a 2 KB header and an MPEG-2 program stream in packs of 2048 bytes. Every group of pictures (one IDR picture and
what follows) starts in a pack of its own, behind a system header and a "private stream 2" record that lists the group's
picture sizes. The encoder must give what the PSP decodes: avconv.py X264.

usage: pmf.py IN.264 OUT.pmf"""
import struct
import sys

PACK = 2048
FRAME = 3003                    # 90 kHz ticks per picture at 30000/1001
FIRST = 90000                   # time of the first picture
DELAY = 36000                   # a pack arrives 0.4 s before its first picture is decoded
MUX_RATE = 25000                # in 50 bytes/s: 10 Mbit/s
PACK_TICKS = 44237              # 27 MHz ticks a pack takes at MUX_RATE (rounded up)
STD_BUFFER = 0x20EB             # the decoder's input buffer: 235 KB
SYSTEM_HEADER = b"\0\0\1\xbb" + struct.pack(">H", 12) + ((1 << 23 | MUX_RATE << 1 | 1) << 40 | 0x80F07FB9E0).to_bytes(8, "big") \
    + bytes.fromhex("ebbde308")
RECOVERY_POINT = bytes.fromhex("000001060601c480")       # SEI: "decoding can start here"; the firmware wants it before an IDR


def pictures(es):
    """[[bytes, is_idr]], one entry per picture; every picture starts with an access unit delimiter (x264 aud=1)"""
    starts, i = [], es.find(b"\0\0\1")
    while i >= 0:
        starts.append(i - 1 if i and es[i - 1] == 0 else i)
        i = es.find(b"\0\0\1", i + 3)
    out = []
    for a, b in zip(starts, starts[1:] + [len(es)]):
        nal = es[a:b]
        at = nal.index(1) + 1
        kind = nal[at] & 31
        if nal[at:at + 2] == b"\x06\x05":                # x264's version text
            continue
        if kind == 9:
            out.append([b"", False])
        elif not out:
            raise ValueError("pmf: the stream does not start with an access unit delimiter")
        if kind == 5 and not out[-1][1]:
            out[-1][1] = True
            nal = RECOVERY_POINT + nal
        out[-1][0] += nal
    if not out or not out[0][1]:
        raise ValueError("pmf: the stream does not start with an IDR picture")
    if max(len(p) for p, _ in out) > 0xFFFF:
        raise ValueError("pmf: a picture is larger than 64 KB")
    return out


def stamp(mark, t):
    return bytes([mark << 4 | t >> 29 & 14 | 1, t >> 22 & 255, t >> 14 & 254 | 1, t >> 7 & 255, t << 1 & 254 | 1])


def pack_header(clock):
    """clock: 27 MHz ticks"""
    clock, extra = divmod(clock, 300)
    v = 1 << 46 | (clock >> 30) << 43 | 1 << 42 | (clock >> 15 & 0x7FFF) << 27 | 1 << 26 | (clock & 0x7FFF) << 11 | 1 << 10 | extra << 1 | 1
    return b"\0\0\1\xba" + v.to_bytes(6, "big") + (MUX_RATE << 2 | 3).to_bytes(3, "big") + b"\xf8"


def pes_header(decode_time, first):
    """decode_time: of the first picture that starts in the pack, None without one"""
    if decode_time is None:
        return b"\x81\0\0"
    times = stamp(3, decode_time + FRAME) + stamp(1, decode_time)
    if first:
        return b"\x81\xc1\x0d" + times + b"\x1e" + struct.pack(">H", 0x4000 | STD_BUFFER)
    return b"\x81\xc0\x0a" + times


def group_packs(group, number):
    """[(arrival time, pack without its header)] of one group of pictures; number: its first picture's"""
    data, sizes = b"".join(group), [len(p) for p in group]
    begin = [0]
    for s in sizes:
        begin.append(begin[-1] + s)
    out, spans, at, pic = [], [], 0, 0                 # pic: the picture that holds byte `at`
    record = 6 + 18 + 4 * len(group)
    while at < len(data):
        while begin[pic + 1] <= at:
            pic += 1
        first = not at
        starts = pic if begin[pic] == at else pic + 1
        room = PACK - 14 - 6 - (18 + record if first else 0)
        for has_start in (True, False):                # the header is longer if a picture starts in this pack
            time = FIRST - FRAME + (number + starts) * FRAME if has_start else None
            head = pes_header(time, first)
            body = data[at:at + room - len(head)]
            if not has_start or (starts < len(group) and begin[starts] < at + len(body)):
                break
        left = room - len(head) - len(body)
        if 0 < left < 7:                               # too small for a padding packet: stuffing in the header
            head = head[:2] + bytes([head[2] + left]) + head[3:] + b"\xff" * left
            left = 0
        clock = FIRST - FRAME + (number + pic) * FRAME - DELAY
        tail = b"\0\0\1\xbe" + struct.pack(">H", left - 6) + b"\xff" * (left - 6) if left else b""
        out.append((clock, b"\0\0\1\xe0" + struct.pack(">H", len(head) + len(body)) + head + body + tail))
        at += len(body)
        spans.append(at)
    # the packs (counted from this one) in which the first pictures end
    ends = [next(i for i, e in enumerate(spans) if e >= begin[min(n, len(group))]) for n in (1, 2, 3, 4)]
    info = struct.pack(">BB4HIHH", 1, 0xE0, *ends, 0, 2 + 4 * len(group), len(group)) \
        + b"".join(struct.pack(">HH", 0x80, s) for s in sizes)
    info = SYSTEM_HEADER + b"\0\0\1\xbf" + struct.pack(">H", len(info)) + info
    out[0] = (out[0][0], info + out[0][1])
    return out


def mux(es, width=480, height=272):
    pics = pictures(es)
    idr = [i for i, p in enumerate(pics) if p[1]] + [len(pics)]
    body, clock = [], 0
    for a, b in zip(idr, idr[1:]):
        for time, pack in group_packs([p for p, _ in pics[a:b]], a):
            clock = max(clock + PACK_TICKS, time * 300)      # not two packs at once
            body.append(pack_header(clock) + pack)
    body = b"".join(body)
    last = FIRST + len(pics) * FRAME
    time = lambda t: t.to_bytes(6, "big")
    stream = struct.pack(">BBHIIBBH", 0xE0, 0, STD_BUFFER, 0, 0, width // 16, height // 16, 0)
    inner = time(FIRST) + time(last) + struct.pack(">HIH", 1, 2 + len(stream), 1) + stream
    table = time(FIRST) + time(last) + struct.pack(">IIBBI", MUX_RATE, FIRST, 1, 1, len(inner)) + inner
    head = b"PSMF0015" + struct.pack(">II", PACK, len(body))
    return head.ljust(0x50, b"\0") + (struct.pack(">I", len(table)) + table).ljust(PACK - 0x50, b"\0") + body


def stream(pmf):
    """the elementary stream of a PMF made by mux()"""
    out = []
    for p in range(PACK, len(pmf), PACK):
        q = p + 14
        while q < p + PACK:
            size = struct.unpack(">H", pmf[q + 4:q + 6])[0]
            if pmf[q + 3] == 0xE0:
                out.append(pmf[q + 9 + pmf[q + 8]:q + 6 + size])
            q += 6 + size
        assert q == p + PACK, "pack %d" % (p // PACK)
    return b"".join(out)


def main():
    es = open(sys.argv[1], "rb").read()
    pmf = mux(es)
    assert stream(pmf) == b"".join(p for p, _ in pictures(es))
    open(sys.argv[2], "wb").write(pmf)


if __name__ == "__main__":
    main()

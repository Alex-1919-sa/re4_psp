"""Append expanded 10-byte vertex streams to selected rigid GESC v3 entries.

The tool is deliberately key-selected because GESC can contain non-model records.
It writes a new sidecar and leaves every unselected record and key unchanged.
"""
import argparse
import os
import struct


ALIGN = lambda n: (n + 15) & ~15
UNINDEXED = 0x04


def _need(data, off, size, what):
    if off < 0 or size < 0 or off + size > len(data):
        raise ValueError("truncated %s" % what)


def _u16(data, off, count, what):
    _need(data, off, count * 2, what)
    return struct.unpack_from("<%dH" % count, data, off) if count else ()


def _base_layout(entry):
    """Validate standard gemodel v3 geometry and return section metadata."""
    if len(entry) < 32:
        raise ValueError("entry shorter than GeHead")
    nv, ni, ni_lod = struct.unpack_from("<III", entry)
    col, _frac, _small, flags = struct.unpack_from("<BBBB", entry, 12)
    nv0 = struct.unpack_from("<I", entry, 28)[0]
    if col not in (0, 1) or nv0 > nv or nv > 65535 or ni % 3 or ni_lod % 3:
        raise ValueError("invalid geometry header")
    if flags & 0x10:
        raise ValueError("skinned entry")
    if flags & 0x80:
        raise ValueError("baked texture entry")
    if flags & UNINDEXED:
        raise ValueError("entry already has unindexed section")

    nrm = bool(flags & 1)
    vs = 20 if col and nrm else 16 if col else 14 if nrm else 10
    off = 32
    vb_off = off
    off += ALIGN(nv * vs)
    off += ALIGN(nv * 2)  # position indices
    idx_off = off
    off += ALIGN(ni * 2)
    lod_off = off
    off += ALIGN(ni_lod * 2)
    if nv > nv0:
        off += ALIGN((nv - nv0) * 4)
    plain_off = None
    if col:
        plain_vs = 14 if nrm else 10
        plain_off = off
        off += ALIGN(nv * plain_vs)
        off += ALIGN(nv * 2)  # colour indices
    else:
        plain_vs = vs
    if nrm:
        off += ALIGN(nv * 2)  # normal indices
    strip_off = None
    ns = ns_lod = 0
    if flags & 0x40:
        strip_off = off
        _need(entry, off, 16, "strip header")
        ns, ns_lod, z0, z1 = struct.unpack_from("<IIII", entry, off)
        if z0 or z1:
            raise ValueError("invalid strip reserved words")
        off += 16
        strip_near = off
        off += ALIGN(ns * 2)
        strip_far = off
        off += ALIGN(ns_lod * 2)
    else:
        strip_near = strip_far = None
    if off != len(entry):
        raise ValueError("entry is not an exact unbaked rigid geometry record")
    for name, start, count in (("near indices", idx_off, ni), ("far indices", lod_off, ni_lod)):
        if any(i >= nv for i in _u16(entry, start, count, name)):
            raise ValueError("%s reference a missing vertex" % name)
    if strip_off is not None:
        for name, start, count in (("near strip", strip_near, ns), ("far strip", strip_far, ns_lod)):
            if any(i >= nv for i in _u16(entry, start, count, name)):
                raise ValueError("%s reference a missing vertex" % name)
    return dict(nv=nv, ni=ni, ni_lod=ni_lod, col=col, nrm=nrm, flags=flags,
                vs=vs, plain_vs=plain_vs, vb_off=vb_off, idx_off=idx_off, lod_off=lod_off,
                plain_off=plain_off, strip_off=strip_off, ns=ns, ns_lod=ns_lod,
                strip_near=strip_near, strip_far=strip_far)


def _sequence(entry, layout, far):
    ni = layout["ni_lod"] if far and layout["ni_lod"] else layout["ni"]
    idx_off = layout["lod_off"] if far and layout["ni_lod"] else layout["idx_off"]
    st_count = layout["ns_lod"] if far and layout["ni_lod"] else layout["ns"]
    st_off = layout["strip_far"] if far and layout["ni_lod"] else layout["strip_near"]
    if st_off is not None and st_count < ni:
        return _u16(entry, st_off, st_count, "strip sequence"), 4
    return _u16(entry, idx_off, ni, "triangle sequence"), 3


def _expand(entry, layout, indices):
    # Colored geometry is consumed in no-color mode by nr_plain; its live color
    # indices cannot be copied into a static expanded stream. Use vb_plain there.
    source = layout["plain_off"] if layout["col"] else layout["vb_off"]
    stride = layout["plain_vs"] if layout["col"] else layout["vs"]
    out = bytearray()
    for i in indices:
        # UV16 [+ s8 normal, pad] + XYZ16: the uncoloured vertex as is (10 or 14 bytes; 2026-11-19: the normals stay, lit
        # draws use the stream too: an indexed vertex from main RAM costs the GE ~190 ns, a sequential one ~40 ns)
        out += entry[source + i * stride:source + (i + 1) * stride]
    return bytes(out)


def unindex_entry(entry, far2=()):
    """Return an entry with flag 0x04 and aligned near/far streams (UV16 [normal] XYZ16; stride in the prim words, bits 8-15).
    far2 (2026-11-20, user: a super-low level past the far one): a third triangle-list stream after the far one; its vertex
    count sits in bits 16-31 of the near prim word, its prim in bits 16-23 of the far prim word (old readers ignore both)."""
    h = _base_layout(entry)
    near, np = _sequence(entry, h, False)
    far, fp = _sequence(entry, h, True) if h["ni_lod"] else ((), 0)
    if len(far2) > 65535 or any(i >= h["nv"] for i in far2):
        far2 = ()
    near_vb, far_vb, far2_vb = _expand(entry, h, near), _expand(entry, h, far), _expand(entry, h, far2)
    streams = [near_vb, far_vb, far2_vb]
    vs = h["plain_vs"]
    section = bytearray(struct.pack("<IIII", len(near), len(far), np | vs << 8 | len(far2) << 16,
                                    fp | (vs << 8 if fp else 0) | (3 << 16 if far2 else 0)))
    for stream in streams:
        section += stream
        section += bytes(ALIGN(len(stream)) - len(stream))
    out = bytearray(entry)
    out[15] |= UNINDEXED
    out += section
    return bytes(out)


def unindex_sidecar(data, selectors):
    if len(data) < 16 or data[:4] != b"GESC":
        raise ValueError("not a GESC sidecar")
    version, count, reserved = struct.unpack_from("<III", data, 4)
    if version != 3 or reserved != 0:
        raise ValueError("expected GESC version 3 with zero reserved word")
    table_end = 16 + count * 16
    _need(data, 16, count * 16, "GESC index")
    records = []
    found = set()
    for q in range(count):
        k1, k2, off, size = struct.unpack_from("<IIII", data, 16 + q * 16)
        _need(data, off, size, "GESC entry %d" % q)
        key = (k1, k2)
        if key in found:
            raise ValueError("duplicate GESC key %08x:%08x" % key)
        found.add(key)
        if key in selectors:
            records.append((key, unindex_entry(data[off:off + size])))
        else:
            records.append((key, data[off:off + size]))
    missing = selectors - found
    if missing:
        raise ValueError("selected key(s) not present: %s" % ", ".join("%08x:%08x" % k for k in sorted(missing)))
    off = table_end
    index, payload = bytearray(), bytearray()
    for (k1, k2), entry in records:
        index += struct.pack("<IIII", k1, k2, off + len(payload), len(entry))
        payload += entry
    return b"GESC" + struct.pack("<III", version, count, 0) + index + payload, len(selectors)


def _key(text):
    try:
        a, b = text.split(":", 1)
        return int(a, 16), int(b, 16)
    except Exception as ex:
        raise argparse.ArgumentTypeError("key must be K1:K2 in hexadecimal") from ex


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("input", help="existing GESC v3 sidecar")
    p.add_argument("output", help="distinct output sidecar path")
    p.add_argument("--select", action="append", required=True, type=_key, metavar="K1:K2",
                   help="entry key from the GESC table; repeat for each rigid mesh")
    a = p.parse_args()
    if os.path.abspath(a.input) == os.path.abspath(a.output) or (os.path.exists(a.output) and os.path.samefile(a.input, a.output)):
        p.error("input and output paths must differ")
    with open(a.input, "rb") as f:
        source = f.read()
    output, changed = unindex_sidecar(source, set(a.select))
    with open(a.output, "wb") as f:
        f.write(output)
    print("unindex_rigid: %s: %d entries expanded; %d -> %d bytes" %
          (a.output, changed, len(source), len(output)))


if __name__ == "__main__":
    main()

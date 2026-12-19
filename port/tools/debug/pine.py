#!/usr/bin/env python3
"""PCSX2 PINE client (2026-12-17, PS2 reference shots): read / write EE memory, save / load states, status.
PCSX2: EnablePINE = true (inis/PCSX2.ini); socket $TMPDIR/pcsx2.sock (slot 28011). Messages: u32 size (with
the header), u8 opcode, LE args; reply u32 size, u8 result (0 ok), data. Batches: several commands per message."""
import os
import socket
import struct

READ = {1: 0, 2: 1, 4: 2, 8: 3}
WRITE = {1: 4, 2: 5, 4: 6, 8: 7}
FMT = {1: "B", 2: "H", 4: "I", 8: "Q"}


class Pine:
    def __init__(self, path=None):
        path = path or os.path.join(os.environ.get("TMPDIR", "/tmp"), "pcsx2.sock")
        self.s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        self.s.connect(path)

    def _call(self, body):
        self.s.sendall(struct.pack("<I", len(body) + 4) + body)
        hdr = self._recv(4)
        n, = struct.unpack("<I", hdr)
        r = self._recv(n - 4)
        if r[0] != 0:
            raise IOError("PINE error %#x" % r[0])
        return r[1:]

    def _recv(self, n):
        out = b""
        while len(out) < n:
            c = self.s.recv(n - len(out))
            if not c:
                raise IOError("PINE closed")
            out += c
        return out

    def read(self, addr, size=4):
        return struct.unpack("<" + FMT[size], self._call(struct.pack("<BI", READ[size], addr)))[0]

    def read_block(self, addr, n):
        """n bytes from addr (u64 reads, batched 0x200 per message; addr and n multiples of 8)."""
        out = bytearray()
        for base in range(addr, addr + n, 0x1000):
            k = min(0x1000, addr + n - base) // 8
            r = self._call(b"".join(struct.pack("<BI", 3, base + 8 * i) for i in range(k)))
            out += r
        return bytes(out)

    def write(self, addr, value, size=4):
        self._call(struct.pack("<BI", WRITE[size], addr) + struct.pack("<" + FMT[size], value))

    def writef(self, addr, f):
        self.write(addr, struct.unpack("<I", struct.pack("<f", f))[0], 4)

    def readf(self, addr):
        return struct.unpack("<f", struct.pack("<I", self.read(addr)))[0]

    def status(self):
        return {0: "running", 1: "paused", 2: "shutdown"}.get(struct.unpack("<I", self._call(b"\x0f"))[0])

    def title(self):
        return self._call(b"\x0b")[4:].rstrip(b"\0").decode(errors="replace")

    def load_state(self, slot):
        self._call(struct.pack("<BB", 0x0A, slot))

    def save_state(self, slot):
        self._call(struct.pack("<BB", 0x09, slot))


if __name__ == "__main__":
    p = Pine()
    print(p.status(), p.title())

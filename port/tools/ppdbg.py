#!/usr/bin/env python3
"""Run the EBOOT in PPSSPP and, after N seconds, pause it through PPSSPP's WebSocket debugger and print every thread
with its PC and a symbolised backtrace (psp-addr2line on build/link/re4.elf). Python stdlib only (a minimal WebSocket
client). PPSSPP's ini gets the remote debugger switched on for the run and is restored afterwards.

usage: ppdbg.py [--seconds N] [--log FILE] [--keep] [--watch ADDR[:SIZE]] [--wait N]
  --keep: leave PPSSPP running; --watch: after --seconds, set a memory write breakpoint and wait (up to --wait
  seconds) for it to hit, then print the threads as above (the writer is the running thread)."""
import argparse
import base64
import json
import os
import shutil
import socket
import struct
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
PPSSPP = "/Applications/PPSSPPSDL.app/Contents/MacOS/PPSSPPSDL"
MS = os.path.expanduser("~/.config/ppsspp/PSP")
INI = os.path.join(MS, "SYSTEM", "ppsspp.ini")
EBOOT = os.environ.get("PPDBG_EBOOT") or os.path.join(MS, "GAME", "RE4PSP", "EBOOT.PBP")   # PPDBG_EBOOT: a temp game folder (discab-style)
PORT = 45679
ELF = os.path.join(ROOT, "build", "link", "re4.elf")
ADDR2LINE = os.path.expanduser("~/pspdev/bin/psp-addr2line")
OVERRIDES = {"General": {"RemoteDebuggerOnStartup": "True", "RemoteDebuggerLocal": "True", "PauseOnLostFocus": "False"}}


def patch_ini(text):
    lines, out, sec, seen = text.splitlines(), [], None, set()
    for ln in lines + ["[END]"]:
        st = ln.strip().lstrip("\ufeff")              # PPSSPP writes a byte order mark
        if st.startswith("[") and st.endswith("]"):
            for k, v in OVERRIDES.get(sec, {}).items():
                if (sec, k) not in seen:
                    out.append("%s = %s" % (k, v))
            sec = st[1:-1]
        elif "=" in ln and sec in OVERRIDES:
            k = ln.split("=", 1)[0].strip()
            if k in OVERRIDES[sec]:
                ln = "%s = %s" % (k, OVERRIDES[sec][k])
                seen.add((sec, k))
        if st != "[END]":
            out.append(ln)
    return "\n".join(out) + "\n"


class WS:
    def __init__(self, port):
        try:                                            # PPSSPP may listen on IPv6 only
            self.s = socket.create_connection(("::1", port), timeout=10)
        except OSError:
            self.s = socket.create_connection(("127.0.0.1", port), timeout=10)
        key = base64.b64encode(os.urandom(16)).decode()
        self.s.send(("GET /debugger HTTP/1.1\r\nHost: 127.0.0.1:%d\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                     "Sec-WebSocket-Key: %s\r\nSec-WebSocket-Version: 13\r\n\r\n" % (port, key)).encode())
        buf = b""
        while b"\r\n\r\n" not in buf:
            buf += self.s.recv(4096)
        if b" 101 " not in buf.split(b"\r\n")[0]:
            raise OSError("no websocket upgrade: %r" % buf[:80])
        self.rest = buf.split(b"\r\n\r\n", 1)[1]

    def send(self, obj):
        data = json.dumps(obj).encode()
        mask = os.urandom(4)
        hdr = bytes([0x81])
        n = len(data)
        hdr += bytes([0x80 | n]) if n < 126 else bytes([0x80 | 126]) + struct.pack(">H", n) if n < 65536 else bytes([0x80 | 127]) + struct.pack(">Q", n)
        self.s.send(hdr + mask + bytes(b ^ mask[i % 4] for i, b in enumerate(data)))

    def _read(self, n):
        while len(self.rest) < n:
            self.rest += self.s.recv(65536)
        d, self.rest = self.rest[:n], self.rest[n:]
        return d

    def recv(self):
        """one message (fragmented messages joined)"""
        op, data = self._frame()
        if op in (1, 2):
            while not self._fin:
                _, more = self._frame()
                data += more
        if op == 9:                                     # ping -> pong
            mask = os.urandom(4)
            self.s.send(bytes([0x8A, 0x80 | len(data)]) + mask + bytes(b ^ mask[i % 4] for i, b in enumerate(data)))
            return None
        if op == 8:
            raise ConnectionResetError("closed by PPSSPP")
        return json.loads(data) if op == 1 else None

    def _frame(self):
        b0, b1 = self._read(2)
        n = b1 & 0x7F
        if n == 126:
            n = struct.unpack(">H", self._read(2))[0]
        elif n == 127:
            n = struct.unpack(">Q", self._read(8))[0]
        data = self._read(n)
        self._fin = b0 & 0x80
        return b0 & 0x0F, data

    def pump(self, seconds):
        """keep reading (pings, log events) for a while"""
        end = time.time() + seconds
        while time.time() < end:
            self.s.settimeout(max(0.05, end - time.time()))
            try:
                self.recv()
            except socket.timeout:
                pass
        self.s.settimeout(None)

    def request(self, event, **kw):
        self.send(dict(event=event, ticket=event, **kw))
        end = time.time() + 10
        while time.time() < end:
            m = self.recv()
            if m and (m.get("event") == event or m.get("event") == "error"):
                return m
        return None


def sym(addrs):
    base = 0x08804000
    offs = ["0x%x" % (a - base) for a in addrs]
    r = subprocess.run([ADDR2LINE, "-f", "-C", "-e", ELF] + offs, capture_output=True, text=True).stdout.splitlines()
    return [r[i * 2] if i * 2 < len(r) else "?" for i in range(len(addrs))]


def profile(ws, n):
    """statistical profile: pause, record each running/ready game thread's PC (and the caller from RA), resume"""
    import collections
    hits, callers, total = collections.Counter(), collections.Counter(), 0
    for i in range(n):
        try:
            r = ws.request("cpu.stepping")
        except OSError as ex:
            print("ppdbg: sample %d: %s" % (i, ex))
            break
        th = ws.request("hle.thread.list") or {}
        for t in th.get("threads", []):
            if t.get("isCurrent") or t.get("status") == 1:
                regs = ws.request("cpu.getReg", thread=t.get("id"), name="ra") or {}
                hits[(t.get("name"), t.get("pc", 0))] += 1
                callers[regs.get("uintValue", 0)] += 1
                total += 1
        ws.request("cpu.resume")
        if i < 2:
            print("ppdbg: sample", i, r, len(th.get("threads", [])))
        time.sleep(0.03)
    pcs = sorted({pc for _, pc in hits})
    names = dict(zip(pcs, sym(pcs)))
    fn = collections.Counter()
    for (tn, pc), c in hits.items():
        fn[(tn, names[pc])] += c
    print("ppdbg: %d samples" % total)
    for (tn, f), c in fn.most_common(45):
        print("  %5.1f%%  %-12s %s" % (100.0 * c / total, tn, f))
    if os.environ.get("PPDBG_LINES"):                  # source lines of the hot PCs inside these functions
        want = os.environ["PPDBG_LINES"].split(",")
        lc = collections.Counter()
        sel = [pc for pc in pcs if any(w in names[pc] for w in want)]
        if sel:
            r = subprocess.run([ADDR2LINE, "-e", ELF] + ["0x%x" % (pc - 0x08804000) for pc in sel], capture_output=True, text=True).stdout.splitlines()
            for pc, ln in zip(sel, r):
                lc["%08x %s" % (pc, ln.rsplit("/", 1)[-1])] += sum(c for (tn, p2), c in hits.items() if p2 == pc)
        print("ppdbg: lines in %s" % ",".join(want))
        for ln, c in lc.most_common(40):
            print("  %5.1f%%  %s" % (100.0 * c / total, ln))
    cps = [pc for pc, _ in callers.most_common(25)]
    cn = dict(zip(cps, sym(cps)))
    agg = collections.Counter()
    for pc, c in callers.items():
        if pc in cn:
            agg[cn[pc]] += c
    print("ppdbg: callers (RA)")
    for f, c in agg.most_common(20):
        print("  %5.1f%%  %s" % (100.0 * c / total, f))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--seconds", type=float, default=25)
    ap.add_argument("--log")
    ap.add_argument("--keep", action="store_true")
    ap.add_argument("--watch")
    ap.add_argument("--skip", type=int, default=0, help="--watch: resume past the first N hits")
    ap.add_argument("--ignore", default="", help="--watch: LO-HI,... hex PC ranges whose writes are resumed (the legitimate writers)")
    ap.add_argument("--wait", type=float, default=120)
    ap.add_argument("--samples", type=int, default=1, help="repeat the running threads' backtrace N times, 1 s apart")
    ap.add_argument("--profile", type=int, default=0, help="N samples: pause / read every thread's PC / resume")
    ap.add_argument("--regs", action="store_true", help="also print the registers of running / ready game threads")
    ap.add_argument("--dump", action="append", default=[], help="ADDR:SIZE:FILE, memory saved after the pause")
    a = ap.parse_args()
    orig = open(INI).read()
    port = PORT
    for ln in orig.splitlines():                        # PPSSPP serves the debugger on its remote ISO port
        if ln.strip().startswith("RemoteISOPort") and "=" in ln:
            port = int(ln.split("=", 1)[1].strip() or PORT)
    if "RemoteDebuggerOnStartup = True" not in orig:   # only touch the ini when the debugger is off
        shutil.copy(INI, INI + ".re4bak")
        open(INI, "w").write(patch_ini(orig))
    args = [PPSSPP, "--windowed"] + (["-d", "--log=" + a.log] if a.log else []) + [EBOOT]
    p = subprocess.Popen(args, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        time.sleep(a.seconds)
        ws = None
        last_err = None
        for _ in range(150):                            # the server comes and goes around the game's boot: retry
            try:
                ws = WS(port)
                ws.s.settimeout(5)
                if ws.request("cpu.status") is None:
                    raise OSError("no answer")
                break
            except (OSError, ValueError) as ex:
                last_err = ex
                ws = None
                time.sleep(0.2)
        if not ws:
            print("ppdbg: no debugger connection (port %d: %r)" % (port, last_err))
            return
        if a.watch:
            addr, _, size = a.watch.partition(":")
            r = ws.request("memory.breakpoint.add", address=int(addr, 16), size=int(size or "4", 0), enabled=True,
                           log=True, read=False, write=True, change=False)
            print("ppdbg: watch %s: %s" % (a.watch, r))
            end = time.time() + a.wait
            hit = False
            ws.s.settimeout(1)
            while time.time() < end and not hit:
                try:
                    m = ws.recv()
                except socket.timeout:
                    continue
                ign = [tuple(int(x, 16) for x in r.split("-")) for r in a.ignore.split(",") if r]
                if m and m.get("event") == "cpu.stepping" and any(lo <= m.get("pc", 0) < hi for lo, hi in ign):
                    ws.request("cpu.resume")
                elif m and m.get("event") == "cpu.stepping" and a.skip > 0:
                    a.skip -= 1
                    ws.request("cpu.resume")
                elif m and m.get("event") == "cpu.stepping":
                    hit = True
                    print("ppdbg: stopped: %s" % m)
            ws.s.settimeout(None)
            if not hit:
                print("ppdbg: watch did not hit")
        elif not a.profile:                             # the profiler pauses / resumes on its own
            ws.request("cpu.stepping")
        if a.profile:
            profile(ws, a.profile)
            ws.request("cpu.stepping")
            a.keep = False
        for spec in a.dump:
            addr, size, out = spec.split(":", 2)
            r = ws.request("memory.read", address=int(addr, 16), size=int(size, 0)) or {}
            open(out, "wb").write(base64.b64decode(r.get("base64", "")))
            print("ppdbg: dumped %s (%s)" % (spec, "ok" if r.get("base64") else r))
        th = ws.request("hle.thread.list") or {}
        for t in th.get("threads", []):
            line = "%-14s id %-4s pc %08x prio %s st %s %s" % (t.get("name"), t.get("id"), t.get("pc", 0), t.get("priority"), t.get("status"),
                                                          ",".join(t.get("waitTypeName", "") and [t["waitTypeName"]] or []))
            print(line, "-", sym([t.get("pc", 0)])[0] if t.get("pc") else "")
            if t.get("name", "").startswith("re4") or a.watch:
                bt = ws.request("hle.backtrace", thread=t.get("id")) or {}
                frames = bt.get("frames", [])
                names = sym([f.get("pc", 0) for f in frames]) if frames else []
                for f, n in zip(frames[:12], names):
                    print("      %08x %s" % (f.get("pc", 0), n))
                if a.regs and (t.get("status") in (1, 2) or os.environ.get("PPDBG_ALLREGS")):   # running / ready (PPDBG_ALLREGS: all threads)
                    r = ws.request("cpu.getAllRegs", thread=t.get("id")) or {}
                    gpr = (r.get("categories") or [{}])[0]
                    print("      regs:", " ".join("%s=%08x" % (n, v) for n, v in zip(gpr.get("registerNames", []), gpr.get("uintValues", []))))
        for k in range(1, a.samples):                   # more samples of the running threads
            ws.request("cpu.resume")
            time.sleep(1)
            ws.request("cpu.stepping")
            for t in (ws.request("hle.thread.list") or {}).get("threads", []):
                if t.get("status") == 1:
                    bt = ws.request("hle.backtrace", thread=t.get("id")) or {}
                    frames = bt.get("frames", [])
                    names = sym([f.get("pc", 0) for f in frames[:4]]) if frames else []
                    print("sample %d: %s pc %08x: %s" % (k, t.get("name"), t.get("pc", 0), " < ".join(names)))
                    if k == 1:
                        r = ws.request("cpu.getAllRegs", thread=t.get("id")) or {}
                        gpr = (r.get("categories") or [{}])[0]
                        print("   regs:", " ".join("%s=%08x" % (n, v) for n, v in zip(gpr.get("registerNames", []), gpr.get("uintValues", []))))
        if not a.keep:
            ws.request("cpu.resume")
    finally:
        if not a.keep:
            p.terminate()
            time.sleep(1)
            p.kill()
        if os.path.exists(INI + ".re4bak"):
            shutil.move(INI + ".re4bak", INI)


if __name__ == "__main__":
    main()

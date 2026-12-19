#!/usr/bin/env python3
"""check.py run NAME... | eval NAME --log LOG --shots DIR   (tests: port/tools/checks/*.json; stdlib only)"""
import argparse, glob, json, os, re, shutil, struct, subprocess, sys, tempfile, time

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
CHECKS = os.path.join(ROOT, "port/tools/checks")
RES = os.path.join(ROOT, "build/check/results.txt")
GAME = os.path.expanduser("~/.config/ppsspp/PSP/GAME/RE4PSP")
GAME_MARKERS = ["fatal", "HALT ", "no GE sidecar entry", "texture over 512", "decoded at runtime",
                "no colour + mask pair", "NOT CONVERTED"]
RAW_MARKERS = ["Bad read", "Bad write", "Crash"]


def load(name):
    with open(os.path.join(CHECKS, name + ".json")) as f:
        return json.load(f)


def read_bmp(path):
    """Return (w, h, rows) where rows[y] is bytes of BGR(A) pixels, top-down; bpp."""
    d = open(path, "rb").read()
    off = struct.unpack_from("<I", d, 10)[0]
    hs, w, h, planes, bpp, comp = struct.unpack_from("<IiiHHI", d, 14)
    if bpp not in (24, 32) or comp not in (0, 3):
        raise ValueError("unsupported BMP bpp=%d comp=%d" % (bpp, comp))
    top_down = h < 0
    h = abs(h)
    bw = bpp // 8
    stride = (w * bw + 3) & ~3
    rows = []
    for y in range(h):
        sy = y if top_down else h - 1 - y
        rows.append(d[off + sy * stride: off + sy * stride + w * bw])
    return w, h, rows, bw


def png_to_bmp(png, tmp):
    out = os.path.join(tmp, os.path.basename(png) + ".bmp")
    subprocess.run(["sips", "-s", "format", "bmp", png, "--out", out], check=True,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    return out


def near_black_pct(png, region, tmp):
    w, h, rows, bw = read_bmp(png_to_bmp(png, tmp))
    x0, y0, x1, y1 = region
    x1, y1 = min(x1, w), min(y1, h)
    n = bad = 0
    for y in range(max(0, y0), y1, 8):
        r = rows[y]
        for x in range(max(0, x0), x1, 8):
            b, g, rr = r[x * bw], r[x * bw + 1], r[x * bw + 2]
            n += 1
            if rr + g + b < 40:
                bad += 1
    if n == 0:
        raise ValueError("region outside image %dx%d" % (w, h))
    return 100.0 * bad / n, (w, h)


def bright_pct(png, region, tmp, lum=140):
    """percent of sampled pixels with mean channel > lum (text, labels, HUD graphics)"""
    w, h, rows, bw = read_bmp(png_to_bmp(png, tmp))
    x0, y0, x1, y1 = region
    n = hit = 0
    for y in range(max(0, y0), min(y1, h), 6):
        r = rows[y]
        for x in range(max(0, x0), min(x1, w), 6):
            n += 1
            hit += (r[x * bw] + r[x * bw + 1] + r[x * bw + 2]) / 3 > lum
    return 100.0 * hit / max(n, 1)


def flat_pct(png, region, tmp, dark=40):
    """percent of sampled pixels in the most common colour bin (8 levels) of the region, 0 when that colour is dark
    (night scenery and the letterbox are legitimately black; flat fog grey is a missing ground piece)"""
    w, h, rows, bw = read_bmp(png_to_bmp(png, tmp))
    x0, y0, x1, y1 = region
    cnt, n = {}, 0
    for y in range(max(0, y0), min(y1, h), 6):
        r = rows[y]
        for x in range(max(0, x0), min(x1, w), 6):
            k = (r[x * bw] // 8, r[x * bw + 1] // 8, r[x * bw + 2] // 8)
            cnt[k] = cnt.get(k, 0) + 1
            n += 1
    if not n:
        return -1
    k, v = max(cnt.items(), key=lambda kv: kv[1])
    return 0.0 if sum(k) * 8 / 3 < dark else 100.0 * v / n


def last_tp_frame(path):
    last = None
    try:
        for ln in open(os.path.join(ROOT, path) if not os.path.isabs(path) else path):
            p = ln.split()
            if len(p) >= 2 and p[1] == "TP" and p[0].isdigit():
                last = int(p[0])
    except OSError:
        pass
    return last


def evaluate(t, log, shots):
    fails = []
    raw = open(log, errors="replace").read().splitlines()
    game = [l.split("stdout: ", 1)[1].rstrip("\r") for l in raw if "stdout: " in l]
    for m in GAME_MARKERS:
        hits = [g for g in game if m in g]
        if hits:
            fails.append("marker '%s' x%d (%s)" % (m, len(hits), hits[0][:60]))
    for m in RAW_MARKERS:
        n = sum(1 for l in raw if m in l)
        if n:
            fails.append("marker '%s' x%d" % (m, n))
    frames = []
    for g in game:
        m = re.match(r"gx: frame (\d+): ([\d.]+) fps", g)
        if m:
            frames.append((int(m.group(1)), float(m.group(2))))
    if sum(1 for n, _ in frames[1:] if n >= 600) < 3:
        fails.append("hang (fewer than 3 gx: frame lines after frame 600; %d frame lines total)" % len(frames))
    if t.get("fps_min") is not None:
        start = t.get("fps_from") or last_tp_frame(t["input"]) or 0
        low = [(n, f) for n, f in frames if n > start and f < t["fps_min"]]
        if low:
            fails.append("fps below %s: %d lines, worst %.1f at frame %d" %
                         (t["fps_min"], len(low), min(f for _, f in low), min(low, key=lambda x: x[1])[0]))
    for e in t.get("log_expect", []):
        rx = re.compile(e["re"])
        last = None
        for g in game:
            m = rx.search(g)
            if m:
                last = m
        if last is None:
            fails.append("log_expect no match: %s" % e["re"])
            continue
        if "near" in e:
            vals = [float(v) for v in last.groups()]
            tol = e.get("tol", 0)
            if len(vals) != len(e["near"]) or any(abs(v - c) > tol for v, c in zip(vals, e["near"])):
                fails.append("log_expect last match %s not within %s of %s" % (vals, tol, e["near"]))
    pos, miss = 0, None
    for rx in t.get("log_seq", []):        # ordered: each regex matches a game line after the previous match (G3.2 doors)
        j = next((k for k in range(pos, len(game)) if re.search(rx, game[k])), None)
        if j is None:
            miss = rx
            break
        pos = j + 1
    if miss:
        fails.append("log_seq: no match for %s after the previous step (%d steps ok)" % (miss, t["log_seq"].index(miss)))
    if t.get("min_frame") and not (frames and frames[-1][0] >= t["min_frame"]):
        fails.append("frames stop at %s, expected >= %s" % (frames[-1][0] if frames else None, t["min_frame"]))
    for e in t.get("log_count", []):        # exactly n game lines match (G3.2: one door demo per door that opened)
        n = sum(1 for g in game if re.search(e["re"], g))
        if n != e["n"]:
            fails.append("log_count: %d lines match %s, expected %d" % (n, e["re"], e["n"]))
    for e in t.get("log_absent", []):      # a game line matching this regex is a failure (pop detector holes)
        rx = re.compile(e["re"])
        hits = [g for g in game if rx.search(g)]
        if hits:
            fails.append("log_absent: %d lines match %s, first: %s" % (len(hits), e["re"], hits[0][:90]))
    with tempfile.TemporaryDirectory() as tmp:
        for p in t.get("pixel", []):
            if "max_flat_pct" in p:         # every listed shot: no big flat non-dark colour in the region
                for i in p["shots"]:
                    f = os.path.join(shots, "s%02d.png" % i)
                    pct = flat_pct(f, p["region"], tmp) if os.path.exists(f) else -1
                    if pct < 0 or pct > p["max_flat_pct"]:
                        fails.append("shot s%02d region %s flat colour %.0f%% > %s%%" % (i, p["region"], pct, p["max_flat_pct"]))
                continue
            if "min_bright_pct" in p:       # screen reached at an unknown shot: one of the shots must show the pixels
                best = max((bright_pct(os.path.join(shots, "s%02d.png" % i), p["region"], tmp) for i in p["shots"]
                            if os.path.exists(os.path.join(shots, "s%02d.png" % i))), default=-1)
                if best < p["min_bright_pct"]:
                    fails.append("region %s: best %.1f%% bright < %s%%" % (p["region"], best, p["min_bright_pct"]))
                continue
            if "max_bright_pct" in p:       # something drawn where the screen should be dark (codec bottom bar)
                for i in p["shots"]:
                    f = os.path.join(shots, "s%02d.png" % i)
                    pct = bright_pct(f, p["region"], tmp, p.get("lum", 140)) if os.path.exists(f) else -1
                    if pct < 0 or pct > p["max_bright_pct"]:
                        fails.append("shot s%02d region %s %.1f%% brighter than %s > %s%%" % (i, p["region"], pct, p.get("lum", 140), p["max_bright_pct"]))
                continue
            for i in p["shots"]:
                f = os.path.join(shots, "s%02d.png" % i)
                if not os.path.exists(f):
                    fails.append("shot s%02d missing" % i)
                    continue
                try:
                    pct, sz = near_black_pct(f, p["region"], tmp)
                except Exception as ex:
                    fails.append("shot s%02d unreadable: %s" % (i, ex))
                    continue
                if pct > p["max_near_black_pct"]:
                    fails.append("shot s%02d region %s %.0f%% near-black > %s%%" %
                                 (i, p["region"], pct, p["max_near_black_pct"]))
    return fails


def report(name, fails):
    line = ("FAIL %s: %s" % (name, "; ".join(fails))) if fails else "PASS " + name
    print(line)
    os.makedirs(os.path.dirname(RES), exist_ok=True)
    with open(RES, "a") as f:
        f.write("%s  %s\n" % (time.strftime("%Y-%m-%d %H:%M:%S"), line))
    return not fails


def wipe_save():
    """the virtual memory card is PSP save data (port/glue/card.c): PPSSPP's SAVEDATA/RE4PSP00*"""
    for d in glob.glob(os.path.expanduser("~/.config/ppsspp/PSP/SAVEDATA/RE4PSP00*")):
        shutil.rmtree(d, ignore_errors=True)


def run(name, keep_save=False):
    t = load(name)
    extra = t.get("files", {})              # more switch files for the run, name -> content (R2: gedump.txt)
    files = {n: os.path.join(GAME, n) for n in ("input.txt", "gxdbg.txt", "title.txt", "holes.txt", *extra)}
    bak = {}
    for n, p in files.items():
        bak[n] = open(p, "rb").read() if os.path.exists(p) else None
    pre = []
    try:
        if t.get("wipe_save"):
            wipe_save()
        if t.get("prelude"):                    # an earlier boot of the same chain (G3.5: save, then load)
            pre = ["prelude " + f for f in run(t["prelude"], keep_save=True)]   # its save stays for this run
        if t.get("title"):                      # boot through logos / title / New Game, not the developer room menu
            open(files["title.txt"], "w").write("1")
        elif os.path.exists(files["title.txt"]):
            os.remove(files["title.txt"])
        shutil.copyfile(os.path.join(ROOT, t["input"]), files["input.txt"])
        if t.get("gxdbg") is None:
            if os.path.exists(files["gxdbg.txt"]):
                os.remove(files["gxdbg.txt"])
        else:
            open(files["gxdbg.txt"], "w").write(t["gxdbg"])
        if t.get("holes"):                      # the magenta hole probe (gx.c holes_scan); "2" = self-test
            open(files["holes.txt"], "w").write(str(t["holes"]))
        elif os.path.exists(files["holes.txt"]):
            os.remove(files["holes.txt"])
        for n, c in extra.items():
            open(files[n], "w").write(c)
        s = t["shots"]
        slow = float(os.environ.get("CHECK_SLOW", "1"))     # wall-clock factor for a slower host run (seconds and first shot)
        subprocess.run([os.path.join(ROOT, "port/tools/debug/multishot.sh"), "check_" + name, str(int(t["seconds"] * slow)),
                        str(int(s["first"] * slow)), str(s["every"])], cwd=ROOT)
    finally:
        if t.get("wipe_save") and not keep_save:
            wipe_save()
        for n, p in files.items():
            if bak[n] is None:
                if os.path.exists(p):
                    os.remove(p)
            else:
                open(p, "wb").write(bak[n])
    return pre + evaluate(t, os.path.join(ROOT, "build/run/check_%s.log" % name),
                          os.path.join(ROOT, "build/run/check_%s" % name))


def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)
    r = sub.add_parser("run"); r.add_argument("names", nargs="+")
    e = sub.add_parser("eval"); e.add_argument("name"); e.add_argument("--log", required=True); e.add_argument("--shots", required=True)
    a = ap.parse_args()
    ok = True
    if a.cmd == "run":
        for n in a.names:
            ok &= report(n, run(n))
    else:
        ok = report(a.name, evaluate(load(a.name), a.log, a.shots))
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()

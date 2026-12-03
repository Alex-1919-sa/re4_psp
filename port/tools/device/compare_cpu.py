#!/usr/bin/env python3
"""Compare matched device windows. Frames refer to the start/end cadence boundaries."""
import argparse
import re
from pathlib import Path
from statistics import mean

CADENCE = re.compile(r"^cadence: frame (\d+) swap \d+ intervals mean (\d+) us")
FRAME = re.compile(r"^gx: frame (\d+): .*?, (\d+) draws,")
PHASE = re.compile(
    r"^pc (.+?)\s+cpu\s+(\d+).*?imiss\s+(\d+) dmiss\s+(\d+)(?: dwb\s+(\d+) ust\s+(\d+))?"
)
NATIVE_WORK = re.compile(r"^nr: per 120 frames: (\d+) instances .*?, (\d+) tris/frame;")
CLIP_WORK = re.compile(r"\| clip (\d+) parts (\d+) kept (\d+) new tris, (\d+) verts (\d+) idx tested")
SKIN_WORK = re.compile(r"^gx: triangles per frame: .*?skinned (\d+),")
PLAYER = re.compile(r"^gx: player at (.+)$")
TIME = re.compile(r"^prof \(0\.1 ms/frame\):.*?RENDER SETUP (\d+).*?EmMgr\.move (\d+)")
MUSIC = re.compile(
    r"^mus: 5s: playing 1 \| rms (\d+) .*? underruns (\d+) \| gap max (\d+) late (\d+)"
)
SFX = re.compile(r"^snd: 5s: .*? \| mix rms (\d+) .*? gap max (\d+) late (\d+)")


def read_windows(path):
    windows = {}
    pending = {}
    frame = None
    for line in path.read_text(errors="replace").splitlines():
        match = PHASE.match(line)
        if match:
            phase, cpu, *events = match.groups()
            pending.setdefault("counters", {})[phase] = (
                int(cpu) / 10, *(int(event) for event in events if event is not None)
            )
        match = TIME.match(line)
        if match:
            pending["wall"] = tuple(int(value) / 10 for value in match.groups())
        match = FRAME.match(line)
        if match:
            frame, draws = map(int, match.groups())
            pending["draws"] = draws
        if match := NATIVE_WORK.match(line):
            pending["native instances"] = int(match[1])
            pending["native triangles"] = int(match[2])
            if clip := CLIP_WORK.search(line):
                pending["clip work (parts, kept, new, verts, indices)"] = tuple(map(int, clip.groups()))
        if match := SKIN_WORK.match(line):
            pending["skin triangles"] = int(match[1])
        if match := PLAYER.match(line):
            pending["player checkpoint"] = match[1]
        if match := MUSIC.match(line):
            pending.setdefault("music", []).append(tuple(map(int, match.groups())))
        if match := SFX.match(line):
            pending.setdefault("sfx", []).append(tuple(map(int, match.groups())))
        match = CADENCE.match(line)
        if match and frame == int(match[1]) - 1:
            pending["frame_ms"] = int(match[2]) / 1000
            windows[frame] = pending
            pending = {}
    return windows


def audio_summary(windows, frames, require_music):
    music = [report for frame in frames for report in windows[frame].get("music", [])]
    sfx = [report for frame in frames for report in windows[frame].get("sfx", [])]
    if not any(rms for rms, *_ in sfx):
        raise ValueError("the selected windows need audible SFX reports")
    if require_music and not any(rms for rms, *_ in music):
        raise ValueError("the selected windows need audible music reports")
    music_summary = (
        f"music {len(music)} reports, underruns {sum(row[1] for row in music)}, "
        f"late {sum(row[3] for row in music)}, max gap {max(row[2] for row in music)} µs"
    ) if music else "music: no playback reports"
    return (
        f"{music_summary}; "
        f"SFX {len(sfx)} reports, late {sum(row[2] for row in sfx)}, "
        f"max gap {max(row[1] for row in sfx)} µs"
    )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("control", type=Path)
    parser.add_argument("candidate", type=Path)
    parser.add_argument("--start", type=int, default=1440, help="exclusive start")
    parser.add_argument("--end", type=int, default=1800, help="inclusive end")
    parser.add_argument("--require-matched", action="store_true",
                        help="fail if available geometry counts or player checkpoints differ")
    parser.add_argument("--require-player-match", action="store_true",
                        help="require matching player checkpoints while allowing geometry changes")
    parser.add_argument("--require-counters", action="store_true",
                        help="require both hardware phases in every full counter interval")
    audio = parser.add_mutually_exclusive_group()
    audio.add_argument("--require-audio", action="store_true",
                       help="summarize audio timing and require audible music and SFX")
    audio.add_argument("--require-sfx", action="store_true",
                       help="summarize audio timing and require audible SFX")
    args = parser.parse_args()
    control, candidate = (read_windows(path) for path in (args.control, args.candidate))
    frames = list(range(args.start + 120, args.end + 1, 120))
    if not frames or frames[-1] != args.end or any(f not in control or f not in candidate for f in frames):
        parser.error("incomplete frame windows")
    if args.require_player_match:
        for frame in frames:
            checkpoint = control[frame].get("player checkpoint")
            if checkpoint is None or checkpoint != candidate[frame].get("player checkpoint"):
                parser.error(f"frame {frame}: missing or different player checkpoint")
        print("Player checkpoints matched")
    if args.require_audio or args.require_sfx:
        for label, windows in (("Control", control), ("Candidate", candidate)):
            try:
                summary = audio_summary(windows, frames, require_music=args.require_audio)
            except ValueError as error:
                parser.error(f"{label}: {error}")
            print(f"{label} audio: {summary}")
    print("frame   swap ms C→B        draws C→B  render wall Δ  enemy wall Δ")
    for frame in frames:
        a, b = control[frame], candidate[frame]
        ra, ea = a["wall"]
        rb, eb = b["wall"]
        print(f"{frame:5}  {a['frame_ms']:7.2f} → {b['frame_ms']:7.2f}  "
              f"{a['draws']:4} → {b['draws']:4}    {rb - ra:+7.2f} ms   {eb - ea:+7.2f} ms")
    delta = mean(candidate[f]["frame_ms"] - control[f]["frame_ms"] for f in frames)
    print(f"Mean swap interval delta: {delta:+.2f} ms")
    mismatches = []
    for f in frames:
        for key in ("draws", "native instances", "native triangles", "skin triangles",
                    "clip work (parts, kept, new, verts, indices)", "player checkpoint"):
            a, b = control[f].get(key), candidate[f].get(key)
            if a != b and (a is not None or b is not None):
                mismatches.append(f"frame {f} {key}: {a} → {b}")
    if mismatches:
        print("Workload differs. Check these differences before attributing the delta.")
        for mismatch in mismatches:
            print(f"  {mismatch}")
    # The sampler is loaded after the start marker, so its first interval is partial.
    counters = [(control[f].get("counters", {}), candidate[f].get("counters", {}))
                for f in frames[1:]]
    for phase in ("RENDER SETUP", "EmMgr.move"):
        pairs = [(a[phase], b[phase]) for a, b in counters if phase in a and phase in b]
        if args.require_counters and (not pairs or len(pairs) != len(frames) - 1):
            parser.error(f"incomplete hardware counter windows for {phase}")
        if pairs:
            cpu, imiss, dmiss = (mean(b[i] - a[i] for a, b in pairs) for i in range(3))
            traffic = ""
            if all(len(a) == len(b) == 5 for a, b in pairs):
                writebacks, uncached = (mean(b[i] - a[i] for a, b in pairs) for i in (3, 4))
                traffic = f", D-writebacks {writebacks:+.0f}, uncached stores {uncached:+.0f}"
            print(f"{phase}: {cpu:+.2f} counter ms, I-miss {imiss:+.0f}, D-miss {dmiss:+.0f}{traffic} per frame")
    if counters and all(a and a.keys() == b.keys() for a, b in counters):
        total = mean(sum(b[name][0] - a[name][0] for name in a) for a, b in counters)
        print(f"Sum of logged CPU phases: {total:+.2f} ms/frame")
    if mismatches and args.require_matched:
        raise SystemExit(1)


if __name__ == "__main__":
    main()

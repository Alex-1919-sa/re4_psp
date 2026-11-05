---
name: re4-run-ppsspp
description: Build, install and run the RE4 PSP port in PPSSPP on this Mac, script the pad (input.txt, teleports), take timed screenshots and contact sheets, and read the game log (fps, memory, profiler). Use for any "run it", "check it works", "reproduce", "take screenshots", "measure fps" task in this repo.
---

# Run the port in PPSSPP

PPSSPP answers "does it work"; numbers (ms, MB) only count from a real PSP. PPSSPP here runs at 222 MHz, the device
build sets 333 MHz, and PPSSPP shows ~5 MB more free memory than a PSP.

## 0. Before every run

1. `port/tools/setup.sh` once per checkout (links PPSSPP's `GAME/RE4PSP/disc` to this repo's `build/disc`, builds
   `build/bin/{winid,hidkey,sbs,sheet}`).
2. Look at `~/.config/ppsspp/PSP/GAME/RE4PSP/`:
   - `input.txt`: the pad script. It is read at boot. A leftover script will drive your run, so write the one you
     need or delete it.
   - `gxdbg.txt`: debug toggles. Delete it unless you want them; it changes rendering.

## 1. Build + run

```bash
port/tools/run.sh 120 NAME        # build.py + link.py + install EBOOT + run 120 s; log build/run/NAME.log
port/tools/run.sh -l 120 NAME     # link only (after a change in port/glue or nothing compiled)
LINES_OUT=400 port/tools/run.sh -l 150 NAME   # print more of the game log
CORE=2 port/tools/run.sh -l 90 NAME           # PPSSPP IR interpreter: reports bad / unaligned accesses with a PC
```

- `run.sh` prints the last game lines and saves one screenshot at the end: `build/run/shot.png`. Copy it to a
  unique name before you look at it, because the Read tool caches images by path.
- The game's own output appears as `stdout:` lines in the PPSSPP log: `grep -a "stdout: " build/run/NAME.log | sed 's/.*stdout: //'`.
- `log.txt` in the PPSSPP game folder has the same lines (it is the file the device writes).
- Builds:
  - incremental: seconds to minutes;
  - a change to a widely included header or to prep.py recompiles much more (prep.py rewrites build/tree; only
    changed files recompile).
  - `python3 port/tools/build.py --clean` rebuilds everything.

## 2. Timed screenshots

```bash
port/tools/multishot.sh NAME TOTAL_S FIRST_S EVERY_S   # uses the EBOOT already installed (run.sh or run.sh -l first)
build/bin/sheet build/run/NAME build/run/NAME_sheet.jpg [COLS]
```

Look at the sheet first, then the single frames that matter (`build/run/NAME/sNN.png`). For many frames, or to
compare against Dolphin, hand the first pass to the `shot-reviewer` agent (`.claude/agents/shot-reviewer.md`, Sonnet):
it returns a written verdict per frame, and you only open the frames it flags.

## 3. Pad scripts (input.txt)

`FRAME BUTTONS [HOLD]`, frames counted from boot at 30 per second; buttons
`A B X Y Z L R START UP DOWN LEFT RIGHT SU SD SL SR` (S* = stick). `FRAME TP x y z [rot]` teleports the player. The
camera follows only once the player moves, so add `FRAME+20 SU 8` after each TP.

Start into r100 with the codec and the manual closed (~3300 frames, about 2 minutes PPSSPP time):

```
240 START
2400 START 4
2700 RIGHT 4
2800 RIGHT 4
2900 RIGHT 4
3000 A 4
3100 B 4
3200 A 4
```

Enemies off (ENEMY SET in the developer room menu), replacing the first line:

```
200 DOWN 4
212 DOWN 4
224 DOWN 4
236 DOWN 4
248 DOWN 4
260 DOWN 4
272 DOWN 4
284 DOWN 4
296 RIGHT 4
328 START 4
```

Useful places in r101 / r100 (x y z rot):

- house Ganado: `-83380 860 -34600 3.14`
- village entry: `-9623 0 6844 1.57`
- village: `111 0 4887 1.0`, `6402 0 1918 2.5`, `12721 0 -1003 0.8`
- r101 start: Leon spawns at `-51507 166 21837`

Aim and shoot: `R HOLD` with `A 4` presses 36 frames apart while R is held.

## 4. Reading the log (every 120 frames)

- `gx: frame N: F fps, D draws, V verts, … lists, …, heap used …, free mem K KB`: fps is in PSP time; free mem is
  the largest free block of the user partition.
- `gx: lists H hit / L loaded / M missing / G general, C culled, F far …, cache K KB`: display-list cache (5 MB budget).
- `prof (0.1 ms/frame): RENDER SETUP … TaskScheduler … | gx G, ge wait W | gx: dyn N (verts) …`: the game's phases plus
  the glue's own time; `dyn` = skinned parts.
- `mem: current heap H; heaps (top/peak/size KB) …; partition free …; files N opens, R retries`.
- `gx: player at x y z`, `gx: game Rno …`.

Compare runs by these lines (same script, same spot), not by feel.

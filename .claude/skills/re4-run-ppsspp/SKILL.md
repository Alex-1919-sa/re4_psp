---
name: re4-run-ppsspp
description: Build, install and run the RE4 PSP port in PPSSPP on this Mac, script the pad (input.txt, teleports), take timed screenshots and contact sheets, and read the game log (fps, memory, profiler). Use for any "run it", "check it works", "reproduce", "take screenshots", "measure fps" task in this repo.
---

# Run the port in PPSSPP

PPSSPP answers "does it work"; numbers (ms, MB) only count from a real PSP. PPSSPP here runs at 222 MHz, the device
build sets 333 MHz, and PPSSPP shows ~5 MB more free memory than a PSP.

## 0. Before every run

1. `port/tools/setup.sh` once per checkout (links PPSSPP's `GAME/RE4PSP/disc` to this repo's `build/disc_snd`, builds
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

Sheet options: skill `re4-contact-sheet`. Prefer numeric checks (pixel sampling, log greps). When a frame must be looked at: the sheet first, then only the single
frames that matter (`build/run/NAME/sNN.png`). No subagents in this repo.

## Room tour (visual check of every room, 2026-11-20)

`python3 port/tools/tour.py [--secs 20] [--from r20a] [--stage 2] [--no-link]`: builds, links, boots PPSSPP once,
New Game, then a door jump (`FRAME ROOM 101 x y z rot` in input.txt, spawn point from debug/roominfo.dat) into each of
the 121 rooms of stages 1-4, walks forward 5 s, next room. ~42 min at 20 s. The OSD ends with the room code (rNNN) for
Dolphin comparisons. Log: build/run/tour.log. Close the window to stop; input.txt is removed afterwards.

Automated port vs Dolphin: `python3 port/tools/compare.py all [ROOMS|--stage N]` = `port` (tour with a framebuffer
SHOT at each spawn -> build/cmp/port/rNNN.tga, PPSSPP quits by itself), `dolphin` (suite.py refs: debug-menu spawn,
keyboard focus ~1.5 min a room, existing refs kept) and `report` (build/cmp/report/report.md + pairs_NN.jpg, worst
first; flags BLACK / DARK / BRIGHT / STRUCT from 96x54 grey metrics, thresholds not yet calibrated on real pairs).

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

## 5. Native renderer runs and checks (2026-11-13)

- Quick compile of the renderer alone: `port/tools/cgx.sh` (gx.c + nr.h in build/link, seconds). Then the full
  `build.py` + `link.py` before running.
- **Default test route for all agents (user, 2026-11-26): the short rapid combat route.** PPSSPP:
  `cp port/tools/device/input_village_rapid.txt ~/.config/ppsspp/PSP/GAME/RE4PSP/input.txt; port/tools/run.sh -l 60 NAME;
  rm -f ~/.config/ppsspp/PSP/GAME/RE4PSP/input.txt` (combat from frame ~840). Device: `FAST=1
  FAST_INPUT=port/tools/device/input_village_rapid.txt SAMP0=840 SAMP1=1200` for snap.sh and devrun.sh (~74 s).
  Use the long routes below only for acceptance runs.
- Old standard village run with enemies off: `cp port/tools/device/input_ds4.txt ~/.config/ppsspp/PSP/GAME/RE4PSP/input.txt;
  port/tools/run.sh -l 100 NAME; rm -f ~/.config/ppsspp/PSP/GAME/RE4PSP/input.txt`.
- Log lines: `nr: per 120 frames: I instances (C culled, S skinned), T tris/frame; meshes built B, refused R;
  fallbacks why:count` (why 7 = CPU-skinned model, not drawn; 10 = no native mesh; 23 = mesh build failed) and
  `osd: fps, tris, CPU ms, GE wait ms`. `gx: frame N: ... 0 verts` must stay 0 (nothing draws through GX any more).
- Pictures are not opened in the main context. Structure check with the local model (needs the sandbox off):
  `python3 port/tools/lm.py "question" a.png b.png` (192.168.178.245:9931; never :8080 or vlm.py). Ask it to be
  critical, about structure (missing walls, posts, parts, black surfaces), against Dolphin or the previous build.
- `build/run/shot.png` is a full-screen capture (3024x1888 here): whole-image pixel means change with the PPSSPP
  window position, so numeric frame compares need the game area cropped. Copy it to a new name before use.
- End state of every task: no `input.txt`, `gxdbg.txt`, `nrvar.txt`, `gebusy.txt`, `title.txt`, `sound.txt` in the
  PPSSPP game folder (`ls ~/.config/ppsspp/PSP/GAME/RE4PSP` = EBOOT.PBP, disc, log files, re4*.gcm).
- PPSSPP numbers are relative only; the GE costs nothing there (GE wait ~0). Performance questions go to the device
  (skill `re4-psp-release`, section 0).


## Current session addendum (2026-11-14)

Read docs/performance.md for the latest source/test boundary. PPSSPP validates functionality only. After variant tests, restore the original build/disc_snd symlink and remove cachedlist.txt as well as input.txt, gxdbg.txt, title.txt and sound.txt from the PPSSPP game directory.

## Build test suite (2026-11-14)

`python3 port/tools/suite.py run [--set smoke|rooms|full] [--no-build] [SCENE...]`: build + link, run scenes in PPSSPP
(`rNNN` = debug-menu room spawn, enemies/scenario off; other names = `checks/*.json`), jpg shots, pass/fail via check.py,
fps per scene (after the native renderer draws), `build/suite/latest/{report.md,contact_sheet.jpg}`, one line per run in
`build/suite/history.txt`. `suite.py refs [SCENE...]`: Dolphin reference shots (once, `build/ref/dolphin/`; takes keyboard
focus ~1.5 min/scene; Dolphin's start room 0x120 is assumed, check `*_menu.png`). The sheet pairs Dolphin ref (left, 4:3)
with the last PPSSPP shot (right). Scenes with TP have no Dolphin ref.

## Video of a run (2026-11-21)

`port/tools/rec.sh OUT.mp4 [SECS=75]`: installs the EBOOT, plays `port/tools/device/input_village.txt`, waits for frame
2400 in the log, brings the PPSSPP window to the front, screen-records it (`screencapture -v -R`), quits PPSSPP, removes
input.txt / gxdbg.txt, encodes 960 px H.264. The window must stay in front while recording (another app on top gets
recorded instead). 

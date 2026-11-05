# RE4 PSP: handoff (2026-11-05)

This is the state of the Resident Evil 4 PSP port: what works, how it is built, what is broken, and what to do next. Read it once in full. `README.md` holds the technical reference: memory map, glue, GX on the GE, converters, and dated state notes. `.claude/skills/` holds the workflows you will repeat.

This repo replaces `~/workspace/private/ports/re4_psp` (not a git repo, 14 GB, mostly old PPSSPP logs), which was deleted on 2026-11-05 at the user's request. Everything still needed was moved here: code, docs, converted data, and the reference screenshots in `build/cmp` and `build/notes`.

## 1. The goal and the rules

- **Goal:** "RE4 Lite" on a real PSP (64 MB models; the user has a PSP-2000 with ARK custom firmware). The first village with Ganados and combat, at 20–30 fps. Cuts are allowed and expected: sound, cutscenes, effects, draw distance. Whole subsystems may be rewritten natively for the PSP.
- **Base:** the GameCube decompilation of the Nov 25 2004 review build G4BE08 (`decomp/`, a submodule of `github.com/adonis-singh/re4`), compiled for the PSP with psp-gcc 15. It is not an emulator and not a recompiler.

Standing rules from the user. Follow them without being reminded:

1. **No runtime conversion.** Data is converted offline (`port/tools/conv.py`, `gemodel.py`, `texconv.py`) into what the PSP uses as is. No decode-at-load, no runtime LOD building, no interpreters, not even for debug tools.
2. **Never commit game data:** disc images, converted files, `.ge` sidecars, screenshots of the game. `.gitignore` covers `build/` and the data extensions. The decomp is used for personal research only.
3. **Commit only when the user asks.** Branch first if you are on `main` and the user wants a PR.
4. **Downloads need the user's permission.** That includes `git submodule update` on a fresh clone, pip installs and tool downloads.
5. **PSP device runs are rare and expensive** (12+ minutes for the user). Verify in PPSSPP first, batch changes, then ask for one device run. Every request for a device run is a **numbered list**: what to copy, what to press, how long, what to bring back (`log.txt`), and what success looks like. The template is `build/psp/DEVICE_TEST.md`, or the `re4-psp-release` skill.
6. PPSSPP answers "does it work"; only the device gives numbers (ms, MB). PPSSPP reports about 5 MB more free memory than a PSP and runs here at 222 MHz (the device runs at 333).
7. Report plainly. If something failed or was skipped, say so.

The user's global skill `psp-developer` (in `~/.claude/skills`) has the PSP hardware lessons: memory, GE limits, file handles, the volatile partition, device-run protocol. Load it before PSP-specific work.

## 2. Getting started in this repo

```bash
cd ~/workspace/private/ports/re4
port/tools/setup.sh          # checks toolchain/apps/data, builds build/bin helpers, links PPSSPP's GAME/RE4PSP to this checkout
python3 port/tools/build.py -j 10 && python3 port/tools/link.py   # about 4 min clean; incremental is seconds to minutes
port/tools/run.sh -l 120 smoke   # install the EBOOT in PPSSPP, run 120 s, print the game log; screenshot in build/run/shot.png
```

- Disc image: `~/Downloads/re4_g4be08/disc1.gcm` (verified G4BE08; `port/tools/verify_disc.py` checks it). Override it with `RE4_GCM=...`.
- Converted data: `build/disc/` (1.0 GB) was copied over from the old folder. To regenerate it: `python3 port/tools/conv.py ~/Downloads/re4_g4be08/disc1.gcm` (whole disc, long), or `--only "font/*"` for a subset.
- PPSSPP memory stick: `~/.config/ppsspp/PSP/GAME/RE4PSP/` holds `EBOOT.PBP` (copied by run.sh), `disc -> <repo>/build/disc`, `re4.gcm -> disc1.gcm`, plus optional `input.txt` (pad script) and `gxdbg.txt` (debug toggles). **Check those two files before every run.** A leftover `input.txt` scripts the pad, and a leftover `gxdbg.txt` changes rendering.
- `decomp/` shows as modified in `git status`. That is expected and harmless: upstream has both `src/Tools/` and `src/tools/`, which collide on macOS's case-insensitive disk. Neither is built.

## 3. Where things are

| Path | What |
|---|---|
| `port/tools/prep.py` | Copies decomp to `build/tree` with rewrites; `PATCHES` = literal source patches per file (the main way to change game code) |
| `port/tools/func_patches.py` | Whole-function replacements (PowerPC asm functions redone in C) |
| `port/tools/build.py` / `manifest.py` | Compile, REL modules linked statically, `SHARED_UNITS` (em10.cpp linked once) |
| `port/tools/link.py` | PSP link, stubs for missing SDK names (`build/stubbed.txt`), EBOOT (64 MB mode) |
| `port/tools/conv.py`, `gemodel.py`, `texconv.py` | Offline data conversion: big- to little-endian, GE geometry sidecars (`<file>.ge`), native GE textures, font sheet split |
| `port/glue/*.c` | The SDK replacement: OS/threads/locks (`os.c`, `thread.c`), DVD and files (`dvd.c`), pad/VI/ARAM (`io.c`), GX on sceGu (`gx.c`) |
| `port/src/psp/` | Port-side C/C++: `gcram.c` (GameCube RAM buffers), `compat.cpp`, `rel.cpp`, `osalloc.c`, `lc.cpp` |
| `port/pspsys/psp_main.c` | Entry point, exit callback, build stamp, folder detection |
| `port/tools/run.sh`, `multishot.sh`, `ppdbg.py` | PPSSPP runs, timed screenshots, debugger thread dumps |
| `port/tools/mac/` | Dolphin automation (`dol_scene.sh`), Swift helpers (`winid`, `hidkey`, `sbs`, `sheet`) built into `build/bin` by setup.sh |
| `build/psp/` | (made by the release skill) memory-stick package + `files.sha1` + `DEVICE_TEST.md` |
| `build/cmp/` | Dolphin vs port comparison screenshots (copied from the old folder) |

## 4. What works (PPSSPP, 2026-11-02 build)

- Boot → the game's developer room menu → START → r100 (forest path). Hunnigan's codec call with subtitles; START closes it. The "Playing Manual" pages (text only). Then r101: the path to the village and the village itself. Leon walks, aims and shoots. The first Ganado fight in the house works (shared enemy code; hits register).
- About 30 fps in PPSSPP on the path and in the village **without enemies**. Load hangs fixed (stress-tested). Text rendering works for the English font.
- Hardware readiness:
  - memory fits: image 39.4 MB, ~8 MB free in PPSSPP, so ~3 MB expected on a PSP;
  - file handles go through a 6-slot cache (a PSP allows ~10);
  - `log.txt` on the memory stick (previous run kept as `log_prev.txt`);
  - on-screen fatal message; HOME → Exit; volatile 4 MB partition used for ARAM.
- **Never run on a real PSP yet.** The package and test steps existed (`build/psp`, `DEVICE_TEST.md` in the old folder; rebuild them with the release skill). The user had not done the device run at handoff.

## 5. Open problems, in priority order

### 5.1 Village slowdown with enemies (the user's main complaint)

- Measured in PPSSPP (222 MHz) in r101's village area (x ≈ −12000 … 18000):
  - with the ~10 villagers: 16–19 fps, 200–217k vertices, 450–550 display lists, 340–460 draws per frame;
  - with ENEMY SET off: 29.9 fps, ~120–130k vertices, 250–290 lists.
- So the enemies roughly double the load. In the `prof` lines, RENDER SETUP is ~20 ms and the glue (`gx`) ~15 ms per frame; `gx: dyn` counts the skinned parts.
- Log of the user's own run: `build/notes/user_village_run.log`.
- Next steps:
  1. Split the cost: run the village with enemies and compare `prof` / `gx: dyn` / per-draw counts. Is it skinning (CPU), list count / draw state (glue), or game logic (em10 AI, collision)?
  2. Likely levers:
     - far-view LOD lists for skinned enemy parts (offline, in `gemodel.py`);
     - skip skinning and drawing of enemies beyond a distance or off-screen (box test before skinning);
     - fewer simultaneous villagers (an RE4 Lite cut, behind a switch);
     - cheaper per-draw state in `gx.c` for repeated enemy materials.
  3. Check with `run.sh` logs. Remember PPSSPP's numbers are only relative; the device decides.

### 5.2 Graphical glitches in the village

Seen in `build/notes/village_shots.jpg` (frames in `build/notes/village_no_enemies/`, and `village_with_enemies/`) (enemy-free teleport views) and the user's report:

- **Near-black ground patches** around Leon in parts of the village (views s07 and s08 in the sheet: around (6402, 0, 1918) and (12721, 0, −1003)), plus a black wedge on the ground near the hanging policeman.
  - Suspect: terrain layers drawn opaque or with the wrong blend, like the r101 "darkening layer" bug that the DXT3 colour+mask pairs fixed. The village may use another layer pattern: mask first, different sizes, three layers, or an alpha-blended decal.
  - Use the 0x200 paint probe (it now takes a frame number) to find the draw, then read its TEV/blend state.
- **A bright white slab** at the water trough. Likely a water/translucent material drawn without its blend or texture.
- From the `shot-reviewer` agent's pass over the same sheet (to confirm by eye):
  - a flat white rectangle on a barn in s08;
  - a smeared or streaky wooden structure at the left of s06;
  - noisy wooden beams above the door in s07.
- **Heavy texture shimmer/noise** at distance. Check whether mipmaps are used (`texconv` converts levels; does `gx.c` set `sceGuTexLevelMode` and bind all levels?) and the texture filter.
- Expected, not bugs: the burning-stake fire and other effects are cut (RE4 Lite); no sound.
- Also open:
  - manual pages miss their pictures;
  - death → "continue" gives a grey screen;
  - the room menu is the developer menu (no title-screen flow);
  - the HUD had a dark square in r101 (older note);
  - distant props cut at 26000 (`dl_far_prop`).
- I could not get a Dolphin reference of the village: `dol_scene.sh` can only pick rooms, and walking there by key presses is unreliable. A Dolphin save state or Dolphin's memory tools could place Leon there. Ask the user before installing anything.

### 5.3 First device run

Once 5.1/5.2 are in a better state (or right away, if the user prefers), run the release skill: package, checksums, numbered steps. Bring back `log.txt`. The first lines show free memory and whether 64 MB mode was granted. The `mem:` line shows the game heap and file opens; `gx: frame` shows fps. Also measure load times, since memory-stick opens cost ~17–34 ms each on hardware. A PSPLink setup exists from the user's Animal Forest project (`~/workspace/private/ports/animal_forest_psp`, host0: = its `work/psplink`) and could shorten device iterations. Ask first.

### 5.4 Later

- Sound (cut).
- Cutscenes (cut).
- The title/new-game flow instead of the debug room menu.
- Japanese fonts (sheets taller than 256 are not split).
- The `r120`/`r11b` rooms (now fit, 5.8 MB room buffer).
- Turning each cut into a config switch (user wish).

## 6. How the important pieces work (short; details in README.md)

- **Build:**
  - prep.py rewrites the decomp mechanically and applies `PATCHES`;
  - REL modules are linked into the program (`rel_table.c`, `rel.cpp`);
  - em10.cpp is shared by 16 Ganado modules (`SHARED_UNITS`). Its per-module `Em10SetFunc` is kept per module slot and per enemy (`compat.cpp`, the read.cpp/em.cpp/em10.cpp patches).
- **Memory:**
  - GameCube RAM is `re4_gcram` (21.7 MB) with the game's own heaps inside; the game heap is nearly full in-game (~700 KB free);
  - port buffers: core 2.5 MB, room 5.8 MB, sound-sub 1 MB;
  - the C heap is 8 MB (5 MB display-list cache);
  - ARAM: 16 MB address space in 1 MB pages, first from the volatile partition.
- **Rendering:**
  - model display lists come from `.ge` sidecars (keys from the list bytes plus the model data);
  - static parts are GE vertex buffers; skinned parts gather positions per frame;
  - far-view LOD by nearest box corner; TEV reduced to texture × raster × constant;
  - lights partly modelled; 16-bit framebuffer.
- **Files:** `dvd.c` reads `disc/<path>` (converted) through a 6-handle LRU, else the `.gcm` through its FST.
- **Logging:** `glue_log`/`OSReport` go to stdout and `log.txt`. Every 120 frames: `gx: frame`, `gx: lists`, `prof`, `mem:`, `gx: player at`, `gx: game Rno`.

## 7. Debug toggles (`gxdbg.txt` next to the EBOOT)

One hex number, optionally followed by a decimal frame number for the paint log, for example `200 3900`.

| Value | Effect |
|---|---|
| 1 | alpha test off |
| 2 | blending off |
| 4 | depth test off |
| 8 | face culling off |
| 10 | no immediate draws |
| 40 | model parts untextured |
| 80 | log sidecar loads |
| 100 | the game's developer text, frame bars and pad monitor |
| 200 | paint each model part a flat colour by draw index, and log the keys at the given frame |
| 400 | no box culling |
| 1000 | stress: random delays at thread hand-offs |
| 2000 | slow disc reads |
| 4000 | slow opens |

Bits 16–23 are the stress seed.

## 8. Pad scripts (`input.txt` next to the EBOOT)

- **Format:** one event per line, `FRAME BUTTONS [HOLD_FRAMES]`. Buttons: `A B X Y Z L R START UP DOWN LEFT RIGHT SU SD SL SR` (SU etc. = stick).
- **Teleport:** `FRAME TP x y z [rot]`. The camera only follows once the player moves, so add `FRAME+20 SU 8` after each teleport.
- **Frames:** these are game frames (30 per second), counted from boot. Boot to the room menu takes ~240 frames.
- **Recipes** (complete files in the run-ppsspp skill):
  - **plain start:** `240 START`, `2400 START 4` (close the codec), `2700/2800/2900 RIGHT 4`, `3000 A 4`, `3100 B 4`, `3200 A 4` (leave the manual);
  - **enemies off:** in the room menu, DOWN ×8, RIGHT, then START (12 frames apart, starting at 200);
  - **house Ganado:** `TP -83380 860 -34600 3.14`;
  - **village spots:** `(-9623,0,6844)`, `(111,0,4887)`, `(6402,0,1918)`, `(12721,0,-1003)`.

## 9. Ideas that did not work / lessons

- Triangle splitting for the GE's guard band was not the cause of missing ground and overran the list cache. It exists but is off (`GEMODEL_SPLIT`).
- PPSSPP is near-deterministic per build, so races show up per build. Use the stress toggles and seeds to reproduce them.
- The Read tool caches images by path, so write every screenshot to a new file name.
- `run.sh` with PPSSPP's debug log level made a room load take 4 minutes. Keep `--loglevel=4`. Use `CORE=2` (IR interpreter in PPSSPP, not in the port) to get alignment / bad-access reports with a PC.
- The GameCube tolerates unaligned loads and the PSP doesn't; more of these will turn up as new code paths run.
- Old 12-minute device runs were for an earlier PS2-based approach (PS2RC). This GameCube port has never been on a device.

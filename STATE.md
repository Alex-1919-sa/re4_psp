# RE4 PSP: current state

Acceptance contract: [docs/target.md](docs/target.md).
Experiment log and device-run recipe: [docs/performance.md](docs/performance.md). Media Engine: [docs/me.md](docs/me.md).
Technical reference (memory map, glue, converters, audio tests): [README.md](README.md). Workflows: `.claude/skills/`.
Agent rules: [CLAUDE.md](CLAUDE.md).

There is no "RE4 Lite" any more. Every old cut, every missing system and every graphical defect is outstanding work.

## 0. Takeover brief (2026-11-28, read this first)

The dated log is README.md "Current target and state". Where it disagrees with this section, this section wins.

### Numbers (PSP-2000, ~390 MHz, psplink, profiler OFF unless noted)

| Room | Frame | CPU | GE time alone | Limit |
|---|---|---|---|---|
| r100 | 67 ms (old disc) | 40 ms | 62 ms (old disc), 37 ms (T4 room textures, A/B disc only) | GE (round 5: profiler-off runs dev_b5o100/b5o100r; the 47.4 ms dev_r4n100 did not reproduce) |
| r103 | 74-78 ms (profiler off, dev_b5o103) | 68 ms | 25.6 ms | CPU |

- Target: frame ≤33.3 ms, locked 30 fps (docs/target.md).
- Round 5: the "cpusamp adds ~20 ms to r100" claim did not reproduce (profiler off r100 = 67 ms, GE bound). Still run frame A/Bs with `PROFMOD=none`.
  - Every frame A/B must run with `PROFMOD=none`. Use cpusamp only for separate breakdown runs.
  - Older "GE bound" conclusions (round 3b, the 2026-11-27 GE split) were measured with the profiler on. Treat them as suspect.
- r103 CPU phases (profiler on, wall ms per frame): RENDER SETUP 32.6 (includes the 6.2 swap wait), EmMgr.move 14.4, objTrans 6.8, Player 6.6, ObjMgr.move 4.5, EspMove 3.4, EspTrans 2.5, CameraMove 1.4. About 10 ms is kernel/interrupt time, spread over all phases.

### In place (default build)
- ME worker: our own reset-vector loop with its own mixer. `mist.txt` switches back to the firmware ME.
- VAG music, converted offline. The .at3 files are not shipped.
- Movie player (mov.c, mvconv.c). New Game plays the opening movie (r120).
- Mip filter on (`nomipf.txt` = off).
- PS2 character assets (em/).
- PS2 off-screen pose skip.
- sqrt.s patch.
- Bounded GE/ME waits and a bounded sleep handler.
- Copy-target and copy-sprite fixes (title hang).
- r102 crash fix.

### Plan: big boss's orders of 2026-11-28 (decided, build them)
0. Reconvert build/disc_snd so `T4_GCMIP` is live: whole-disc conv.py, `--snd`, `--ps2`, gedup.py. Then build a new stick package.
1. **PS2 rooms.** Extend ps2swap.py / `conv.py --ps2` to room SMDs and models. GC collision and scripts stay. See docs/ps2_assets.md: PS2 r100 has one SMD with 283 works and no groups, while GC has 2 SMDs with groups, so the mapping is per model.
2. **4/8-bit palette textures everywhere.** Swizzled CLUT4/8 with mip levels. No DXT in the rooms. The DXT3 colour+mask pairs become an exact 8888 palette where they have 256 colours or fewer. Also check why PPSSPP still counts about 113k "no mip" vertices in r100.
3. **PS2 render architecture on the GE.**
   - GU_VIEW once per frame.
   - Per model: one GU_MODEL matrix, one light set, then CALL the prebuilt list(s).
   - No per-part CPU front end. Skinned models use GU_WEIGHTS on prebuilt packets.
   - This is the main CPU lever (RENDER SETUP is the biggest CPU phase). Background: docs/perf-steps.md "Render and lighting vs PS2" and "PS2 VU1 microcode".
4. **VFPU for the hot CPU code.** Hermite and the motion sampler, PSMTX*/C_MTX*, getPos/EmAtCheck/collision, lightHitCheck*, natLightCompute, the ESP transforms.
   - Use the scratchpad for hot working sets: 0x10000-0x13FFF, user mode works; 0x13FF8 and 0x13FFC belong to the profiler.
   - The ME has no VFPU.

Status: perf round 5 **paused 2026-11-28 ~20:05** (big boss). Details: docs/performance.md "Perf round 5, step 0-2".
- Kept: T8 colour+mask pairs (texconv.pair_t8, conv.py `PAIR_T8` default 1, gx_tex.h psm 5), -0.6 ms r100 with half the pairs.
- T4 mip levels in VRAM (gx_tex.h vram_tex_any; the +68 blob offset is never 16-aligned) were r100 neutral (+0.1 ms), and
  **dev_mip103 froze** at the r102 load (no exception). **Reverted 2026-11-28:** t4_find uses vram_tex again (no T4 mips,
  `!vt_imm` guard kept). To retry the mips: make the blob levels 16-aligned offline instead of copying unaligned sources.
- r102 full-screen ghost fixed 2026-11-28 (gx.c GXCopyTex, README). PPSSPP-verified; not yet run on the device.
- Step 0 not done: the reconvert was stopped at st1/r103; build/disc_snd is still the pre-round-5 disc.
  Rerun the whole pipeline (it now writes T8 pairs). Then the --snd pass, --ps2 em/, gedup.py.
- Order 1 (PS2 rooms): design only, docs/ps2_assets.md section 7 (SMD works are indexed by number in room code).
- Orders 3 and 4: not started. Much of the structure exists (per-model lights, nr_draw prebuilt fragments, VFPU MTX math).

### Tried and rejected (do not retry without a new reason; details in docs/performance.md)
- **Render path:**
  - record/replay of statics: +1.55 ms;
  - glue at -Os: +2.8;
  - hot_order by pass: +1.5;
  - an old-style static CALL path: about 6 models a frame eligible.
- **Lights:**
  - per-model light-selection cache: +0.75 to +1.0;
  - light pre-selection: +0.95;
  - natLightCompute hot copies: +0.38, D-misses up;
  - natLightCompute on the ME: about 0, because its cost is first-touch loads.
- **ESP hot array:** 0 slots skipped.
- **Own VAG mixer under MIST:** +0.3 to +1.7.
- **Motion keys:** unaligned-load byte reads, no change; the cost is D-misses.
- **GE:** model blending off: 0. GE lighting off: 0.
- **General lesson:** copying hot fields into side tables raised D-misses. The gains come from less work, fewer GE commands, and better formats.

### Open issues
- **Title GXCopyTex GE hang.** The fix (copy clear-sprite vertices 12 → 10 bytes, copy target below 2 MB eDRAM) passed 5/5 title runs, but that is not proof. A `GE wait timeout` line in any log means it is back.
- **Stick tests the user has not reported.** The current one is build/psp_1129; it covers sleep/resume (bounded handler, untested on device), HOME exit and music. Older packages were deleted 2026-12-03.
- **Effects without a PSP copy.** Depth/intensity GXCopyTex (filter03 fmt 0x27 and others) is not made, so its draws are skipped; the shimmer is an unwarped copy. Since 2026-11-28 a skipped copy also drops the shared colour copy (the r102 ghost, README). Not device-checked yet.
- **Audio stutter.** Not verified fixed. It does not reproduce over psplink.
- **ending / adaend movies.** Not run.
- **Gates** (section 5): 2, 3 and 4 not passed. Outstanding feature work: section 6.

### Device safety (the PSP hard-froze twice, 2026-11-27/28; power cycle needed)
- Both freezes had the ME worker, the gesig sampler and a gecycle probe on together.
- gecycle modes, gesig and the 1-pixel scissor are banned on the device.
- Rules for every device run:
  - PPSSPP first;
  - review the diff for unbounded loops, cached/uncached mixups, kernel addresses (0x8xxxxxxx from GC "physical | 0x80000000" math), vertex structs that do not match the GE vertex type, and ME reset-vector writes;
  - every wait bounded.
- docs/me.md "ME and GE safety rules" lists the sources.
- If psplink stops answering, stop and ask the user to power-cycle. Do not retry.

### How the work is run
- The main session coordinates. Since 2026-11-27 the user allows one Opus perf agent at a time (briefs in English). It reports per round and is replaced by a fresh agent when its context fills.
- Locks in build/locks (atomic mkdir; write `owner time` into `owner` inside; rmdir when done; a lock older than 2 h
  with no live process may be broken):
  - `ppsspp.lock`: PPSSPP runs and anything that touches `~/.config/ppsspp/PSP/GAME/RE4PSP/`;
  - `build.lock`: build.py, link.py, snap.sh (shared outputs build/obj, build/link);
  - `psp.lock`: the real PSP (psplink).
- Helpers moved out of the scratchpad on 2026-11-28:
  - `port/tools/t4merge.py`: A/B disc from a conversion delta;
  - `port/tools/t4q.py`: T4 vs DXT1 PSNR;
  - `port/tools/vudis.py`: PS2 VU1 microcode disassembler. Usage: `vudis.py ELF PACKET_VADDR [start end]`.
- PS2 references:
  - `build/ps2/iso` (extracted disc, ELF `SLUS_211.34` with a name table);
  - docs/perf-steps.md (PS2 vs GC hot functions);
  - docs/profile_2026-11-27.md (full fnprof profile).


## 1. History and standing decisions

The dated log of causes, fixes and measurements is README.md "Current target and state" (newest first). Experiment
results, device numbers and rejected ideas with evidence: [docs/performance.md](docs/performance.md). Profiles:
[docs/profile.md](docs/profile.md) (2026-11-21), [docs/profile_2026-11-27.md](docs/profile_2026-11-27.md).
CPU plan and benchmark workflow: [docs/cpu-plan.md](docs/cpu-plan.md). Step lists: [docs/perf-steps.md](docs/perf-steps.md).

Decided by the user (keep):
- Detail only to screen resolution: hmax = 2 px at each level's switch depth (px = size x 235 / depth). Near = 70 % of the
  original; the 100 % GameCube mesh is never drawn. Twigs thinner than 2 px at 8 m go to the crown billboard.
- Billboards: BB_PX 160, BB_MIN 3600 mm, 64-texel cells. Original cull distances only; no port culling near enough to pop.
- Every ms counts: take every speedup found. Results go to the user's phone (SendUserFile), not to the Desktop, unless asked.

What lives in build/ (cleaned 2026-12-03; old A/B discs, packages and run logs deleted):
- `disc_snd`: the live converted disc (PPSSPP's `disc` link points here). Rebuild = full conv.py run (hours).
- `ps2/iso`: the extracted PS2 disc (no image elsewhere). `conv.py --ps2` reads it.
- `ref`, `cmp`: Dolphin references and port-vs-Dolphin output.
- `billboards`, `viewpaths`: pipeline inputs, rebuildable but slow. `lod_disc2` (disc 2 meshes for bbbake.py / pvs.py)
  was deleted; rebuild it with `port/tools/lod_export.py ~/Downloads/re4_g4be08/disc2.gcm build/lod_disc2 GLOB...` (disc 2 room files) before baking disc 2 rooms.
- `tree`, `obj`, `gen`, `link`, `bin`: build output. `psp_1129`: the stick package under test. `run/`: scratch
  (only `snap_tpl` and `input_backup.txt` are kept).

## 2. Start

```bash
port/tools/setup.sh                                               # checks, build/bin helpers, PPSSPP GAME/RE4PSP links
python3 port/tools/build.py -j 10 && python3 port/tools/link.py   # ~4 min clean
port/tools/run.sh -l 120 smoke                                    # PPSSPP run, log, screenshot
```

- Disc: `~/Downloads/re4_g4be08/disc1.gcm` (`RE4_GCM=` overrides; `port/tools/verify_disc.py`). Converted data: `build/disc_snd/`.
- PPSSPP stick `~/.config/ppsspp/PSP/GAME/RE4PSP/`: check `input.txt` and `gxdbg.txt` before every run and leave neither behind.
- `decomp/` looks modified in `git status`: macOS case-collision (`src/Tools` vs `src/tools`) plus intentional edits.
- Device runs: `port/tools/device/` (`snap.sh`, `devrun.sh`), skill `re4-psp-release`.

## 3. Where things are

Repository map and tools index: README.md "Orientation".

## 4. Switch files next to the EBOOT

- `gxdbg.txt`: one hex number. Still acting: `0x1000` stress (random delays at thread hand-offs), `0x2000` slow disc reads,
  `0x4000` slow opens, bits 16-23 = stress seed. The render toggles (alpha/blend/depth/cull, `0x200` paint probe, etc.)
  belonged to the deleted GX renderer; check `gx.c`/`nr.h` before relying on one.
- `gebusy.txt` (GE kicks only at frame end: "GE wait" = GE busy time), `gecycle.txt` + digit (GE cost probes), `mipf.txt`, `mip.txt`, `novram.txt`.
- `input.txt` pad script: `FRAME BUTTONS [HOLD]`, `FRAME TP x y z [rot]` (add `FRAME+20 SU 8` after a TP). Frames are game frames (30/s).
  Details: skill `re4-run-ppsspp`.
- `title.txt` (title flow), `sound.txt` (sound on; ME-conflict, see docs/me.md), `cachedlist.txt`, `meskin.txt` (planned).

## 5. Acceptance gates (from the old DONE.md; the pass/fail rows still apply, the status lines are history)

Fail markers in any log: `fatal`, a hang (`gx: frame` lines stop), `no GE sidecar entry`, `texture over 512`,
`decoded at runtime`, `no colour + mask pair`, `NOT CONVERTED`, `lock: held by` after load, PPSSPP `Bad read` / `Bad write` / `Crash`.

| Gate | Test | Pass | Last known |
|---|---|---|---|
| 1 graphics | village ground at 4 spots, r100/r101 vs Dolphin, codec/manual/inventory/files, HUD, distant textures | matches Dolphin structure, no black wedges, no dark HUD square, no shimmer | Was passing before the native renderer; HUD, text, effects, shadows are not all back. Redo against the new renderer. |
| 2 speed | G2.1 village+combat, G2.2 r100/house/transitions, G2.3 ten-minute run, G2.4 reproducible release config | two-vblank cadence, per-frame times (median/p95/p99/worst), missed vblanks, >= 2 MB free at peak | **Not passed**, ~19-24 fps. PPSSPP does not count. |
| 3 progression | G3.1 all 222 rooms load, G3.2 doors, G3.3 events/scripts, G3.4 combat/death/continue, G3.5 title/new game/save/load, G3.6 chapter playthrough | no fail marker, game advances | G3.1/3.2/3.4/3.5 passed in PPSSPP in 2026-11 on the old renderer; re-run. G3.3 and G3.6 never done. |
| 4 release | device run of chapter 1, package with checksums on a clean stick | boots on PSP-2000, loads < 15 s per room | Not started. |

## 6. Outstanding work (was the cut list; none of it is an exemption)

Missing or reduced against the original game:

1. Sound: effects and VAG music are in (STATE section 0); check voice streams and door SE.
2. Cutscenes (`.evd` refused), movies (`.sfd`: player done 2026-11-27, in-game movies r214/r229/r333/ending/adaend not yet watched), r100 opening radio call trigger.
3. Effects (fire, sparks, blood, smoke; effect scripts not loaded).
4. Screen copies / filters (codec monitor look, distortion), indirect textures (heat haze, water).
5. HUD, text, menus on the native renderer: check each is back and correct.
6. Lighting: GE max 4 lights; skinned models 2 lights. Shadows: foot blobs only, no shape/self shadows.
7. Multi-texture TEV layers beyond colour+mask; 16-bit framebuffer banding.
8. Geometry reductions: draw distance, far-view LOD (8 m switch, not checked for popping), enemy meshes ~60 %, scenery ~50-60 %,
   near plane 400, textures > 512 resampled. Far enemies update every frame (100 m quarter-rate throttle removed 2026-11-20).
9. Memory card is one PSP save data; the boot card check is skipped.
10. Known defects: Japanese fonts (sheets taller than 256), enemy bite only shouts, `r317` slow (POS texgen), distant props cut at 26000 in some paths.

Each reduction should become either a restored feature or a recorded hardware limitation with evidence (docs/target.md).

## 7. Lessons

- PPSSPP: 222/423 MHz, ~5 MB more memory than a PSP, near-deterministic per build: use stress toggles/seeds for races.
- The PSP faults on unaligned loads; the GameCube did not. `CORE=2` (IR interpreter) reports "Alignment" with a PC.
- Keep PPSSPP `--loglevel=4`: debug level made one room load take 4 minutes.
- The Read tool caches images by path: write each screenshot to a new name.
- Triangle splitting for the GE guard band inflated polygon counts; it is off (`GEMODEL_SPLIT`).
- PSP device runs: first verify in PPSSPP, batch changes, then run (psplink). Memory-stick packages for the user get a numbered list.

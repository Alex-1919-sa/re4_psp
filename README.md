# RE4 PSP port (based on the GameCube decompilation)

This repository (https://github.com/bruder-grimm/re4_psp, branch `main`) holds everything. `decomp/` is the GameCube decompilation https://github.com/adonis-singh/re4 (G4BE08, the Nov 25 2004 review build), merged in as a git subtree with its history; PSP changes to the game code are committed in place. Upstream updates: `git fetch upstream && git merge -X subtree=decomp upstream/master`. Everything for the PSP lives in `port/`; `build/` is generated and never committed (it also holds
the converted game data). Start with `STATE.md` (state and next steps) and `CLAUDE.md`; workflows are in
`.claude/skills/`.

## Orientation

How it works in one paragraph: `prep.py` copies the decomp to `build/tree` with mechanical rewrites, `build.py` compiles
it with psp-gcc (REL modules linked statically), and `link.py` links it with the SDK replacement in `port/glue` into
`build/link/EBOOT.PBP`. The GameCube data is converted offline by `conv.py` into `build/disc_snd` (little-endian data, GE
geometry sidecars, GE textures, VAG sound, movies); the PSP reads it as is. Models draw through the native GE renderer
(`port/glue/nr.h`); 2D, HUD, text and effects through `port/glue/ge_imm.h`.

Quick start (details in "Build" below and the skill `re4-run-ppsspp`):

```sh
port/tools/setup.sh
python3 port/tools/build.py -j 10 && python3 port/tools/link.py
port/tools/run.sh -l 120 smoke
```

### Repository map

| Path | What |
|---|---|
| `CLAUDE.md` | rules for agents working here |
| `STATE.md` | takeover brief: numbers, plan, rejected ideas, device safety, gates, outstanding work |
| `TODO.md` | feature and defect items |
| `docs/target.md` | the acceptance contract |
| `docs/performance.md` | perf experiment log, device-run recipe, rejected ideas with evidence |
| `docs/profile.md`, `docs/profile_2026-11-27.md` | device CPU profiles (fnprof, cpusamp) |
| `docs/cpu-plan.md`, `docs/perf-steps.md` | CPU reduction plan and step lists (PS2 vs GC hot functions) |
| `docs/me.md` | Media Engine worker, ME/GE safety rules |
| `docs/ps2_assets.md` | PS2 disc formats as an asset source (PS2 rooms plan, section 7) |
| `decomp/` | the GameCube decompilation (git subtree of adonis-singh/re4, PSP edits committed in place) |
| `port/glue/` | SDK replacement: OS, threads, DVD, pad, audio (`snd.c`, `mus.c`), movies (`mov.c`), ME (`me*.c`), GX on the GE (`gx.c` + `gx_*.h`), native renderer (`nr.h`) |
| `port/src/psp/` | port-side game code: static REL loader, OSAlloc, compat |
| `port/pspsys/` | PSP entry point, boot stub, heap size |
| `port/include/` | headers forced into every game unit (`psp_prelude.h`) |
| `port/devtest/` | standalone device programs: `cpusamp` (PC sampler), `edram4` (4 MB eDRAM), `gebench`, `posebench`, `occlprobe` |
| `port/tools/` | build, conversion, test and device tools (index below) |
| `.claude/skills/` | step-by-step workflows (run, render debug, patch, convert, hang/crash, release, contact sheets) |
| `build/` | generated, never committed; what is kept there: STATE.md section 1 |

### Tools index (`port/tools/`)

- **Build:** `prep.py` (decomp to build/tree, `PATCHES`), `func_patches.py` (whole-function replacements), `manifest.py`,
  `build.py`, `link.py` (+ `hot_order.txt` from `hotorder.py`), `cgx.sh` (compile gx.c alone), `setup.sh`.
- **Run and test (PPSSPP):** `run.sh`, `multishot.sh`, `rec.sh`, `check.py` + `checks/` (pad-script gates), `suite.py`,
  `tour.py`, `sweep.py`, `compare.py` (port vs Dolphin), `rooms.py` / `doors.py` (generate room and door tests),
  `ppdbg.py` (PPSSPP debugger: threads, watchpoints), `lm.py` (local model for image checks), `mac/` (Dolphin automation,
  `tile` / `sheet` / `sbs` contact sheets, `winid`, `hidkey`).
- **Data conversion (offline):** `conv.py` (entry point), `gemodel.py` (GE sidecars), `texconv.py` + `quant.py` (GE
  textures, CLUT), `gedup.py` (sidecar dedup into ge.pak), `sndconv.py` + `sndconv.c` (VAG), `avconv.py` + `mvconv.c`
  (movies), `asset_index.py` (disc file index), `verify_disc.py` (disc image check).
- **LOD, billboards, culling:** `viewpaths.py`, `bbbake.py`, `hybrid.py`, `bake.py`, `meshview.py` + `meshview.html`,
  `lod_export.py`, `occl.py`, `pvs.py` + `pvsrast.c`, `tdmap.py`.
- **PS2 assets:** `ps2swap.py`, `r100_ps2_pilot.py`, `r100_ps2_import.py`, `room_work_matches.py`, `vudis.py`.
- **Texture quality / A/B discs:** `t4q.py`, `t8q.py`, `t4merge.py`.
- **Profiling and device:** `cpusamp.py`, `fnprof.py`, `fnprof_tree.py`, `device/` (`snap.sh`, `devrun.sh`, `devpair.sh`,
  `pppair.sh`, pad scripts `input_*.txt`, analysis scripts), `package.sh` (memory-stick package).
- **Tests:** `python3 -m unittest port.tools.test_pair_t8 port.tools.test_ps2_t4 port.tools.test_unindex_rigid`,
  `checks/check_*.py`.

## Current target and state (2026-11-14)

[docs/target.md](docs/target.md) is the acceptance contract: native PSP end to end, locked
30 fps on real hardware, playable start to finish, no graphical defects. Any code/data may be rewritten;
historical cuts are outstanding work, not completion exemptions. Older dated notes below are history.

Current numbers, plan, rejected ideas and safety rules: STATE.md section 0 (takeover brief, 2026-11-28).

- 2026-11-28 (r102 full-screen ghost, fixed): the whole frame showed a shifted double while walking (device and PPSSPP).
  Cause: all game effects share one temp buffer (TmpBuf.cpp GetDrawTmpBufAddr). IdShimmerTrans made a colour copy there
  (glue target cp_owner), then Filter03GetEFB copied depth (fmt 0x27, not made on the PSP) to the same address; imm_bind
  matched the address to the colour copy, so filter03's five offset blur passes drew the frame back over itself.
  Fix: gx.c GXCopyTex clears cp_owner when a copy to it is not made (filter03 draws are skipped again, as before the
  shimmer). Check: PPSSPP r102 frame 1760 equals the noefbcopy.txt frame bit for bit (mean diff 4.36 -> 0.00).
  Also reverted: t4_find takes vram_tex again (not vram_tex_any; the mip-in-VRAM change is the dev_mip103 freeze suspect).
- 2026-11-28 (perf round 5): T4 mip levels were never used: the sidecar blob puts them at +68 (never 16-byte aligned) and
  vram_tex refuses unaligned sources, so t4_find dropped every level (counter "T4 without levels: VRAM full"). Fix: gx_tex.h
  vram_tex_any(src, size, 1) copies them to VRAM anyway (PPSSPP r100: 29 -> 0 textures without levels, no-mip verts 116k -> 86k).
  Colour + mask pairs can convert to swizzled T8 + 8888 CLUT (texconv.pair_t8, conv.py PAIR_T8=1, glue psm 5): device r100
  -0.6 ms with half the pairs. r100 profiler-off is 67 ms and GE bound (the 47.4 ms round-4 run did not reproduce).
  Device: the mip fix froze dev_mip103 at the r102 load (cause unproven; suspect t4_find on the immediate path, now guarded
  with !vt_imm, untested). PAIR_T8 defaults to 1. Round paused; disc_snd is still the pre-round-5 disc.
- 2026-11-28 (perf round 4): GX-mipmapped 3D CMPR textures now also convert to swizzled T4 (conv.py `T4_GCMIP`, default on;
  cause of the r100 DXT1 load: only single-level CMPR took the T4 path). Device r100 GE time 62 -> 37 ms. build/disc_snd is
  not reconverted yet. Device frame A/Bs need `PROFMOD=none`: cpusamp adds ~20 ms to r100.

- 2026-11-28 perf round 3b (docs/performance.md "Perf round 3b"): gx.c `gewait:` log (wait per site, GE FINISH tail,
  list state at phase marks). r103 and r100 are GE bound: the r103 frame list is drawing at 92-100 % of the phase marks;
  the 5-9 ms swap wait is GE load, not serialization (kick_flush at the marks: neutral, kept). Next lever: static room
  geometry on the GE. The title GXCopyTex GE hang came back once (dev_b100, frame 159); after the copy clear-sprite vertex fix
  (12 -> 10 bytes) 5 of 5 device title runs passed (link to the hang not proven).
- 2026-11-28 perf round 3 (docs/performance.md "Perf round 3"): kept EspTrans reorder, setModel2 light-hit copies (device swap
  -0.32 ms, CPU 0.00), 64-byte getPos cache entries. Rejected and removed: light pre-selection (+0.95 ms), natLightCompute hot
  copies (+0.38 ms). Next: Hermite keys offline, EmMgr / objTrans trees, r100 GE fill.
- 2026-11-27 r100 CPU halved (device dev_sq2s_1127 vs dev_r100s_1127; docs/performance.md "Render step 3"): every game `sqrtf`
  (libc/math.h inline) ran double Newton steps, all soft-float (35 % of r100's samples, clothTrans the biggest caller); now
  `sqrt.s` for normal finite x (prep.py PATCHES); denormal / inf inputs keep the original double steps. Device GE hangs (game thread on the draw-sync event flag 00c8a17d): the ones with gesig.txt
  were gesig's own GE SIGNALs (two a few commands apart lost an interrupt; gesig now samples NOP markers, 2026-11-27 late).
  Title hangs right after a GXCopyTex (dev_sqrt1 runs): likely cause found 2026-11-28 (copy target in the upper 2 MB eDRAM, moved; see the 2026-11-28 entry); on a hang
  glue_ge_hang_dump logs both list buffers' states ("hang:" lines). frame_begin now also waits for a list buffer still
  on the GE before reusing it (a guard; 0 waits seen). setModel2's per-frame light
  table now covers rooms with more than 64 light works (r100-r103 have 100; setModel2_full was 7.3 % of r103), ltabv check 0
  mismatches. r100: CPU 78.8 -> 38.8 ms, 8.6 -> 10.2 fps, now GE bound (GE wait 58.6 ms).
- 2026-11-27 late: the in-game movies r214_ev (213 frames), r229_ev (141), r333_ev (217) play to the end in PPSSPP
  (decoder never late; mid-movie captures non-black). Test hook: movsub.txt in the game folder (a movie name) plays that
  movie in place of any other, e.g. the New Game opening route (port/glue/mov.c). ending / adaend not run (6476 / 2699 frames).
- 2026-11-28 Title GE hang fixed (gx.c gu_init, gx_tex.h VT_BASE): the GXCopyTex target (240x136 5650) sat at the texture
  arena's end, eDRAM 0x24E000 with the 4 MB enabled, so the GE rendered into the upper 2 MB. Device dev_mf100t_1128 hung in
  the GE at title frame 159 right after a copied GXCopyTex (fmt 6); the bounded waits logged it and the PSP stayed alive
  (list drawing, not at a stall). Same place as the dev_sqrt1 title hangs and the dev_g7103_1127 freeze. Now the target is
  right after the depth buffer (RE4_FB_END) and the arena starts CP_BYTES later (same size and end); every GE render
  target is in the low 2 MB. Device title passes with the fix: 4 of 4 (dev_cp100_1128, dev_cpt1..3_1128), 0 GE timeouts,
  the frame-159 copy made each time. Before the fix some runs passed too (dev_lq_1127), so good evidence, not proof.
- 2026-11-28 r100 with the mip filter (dev_cp100_1128, title route of dev_lq_1127, frames 6240-6600): swap 98.5 -> 67.4 ms
  (10.1 -> 15.0 fps), CPU 39.5, GE wait 26.9. r103 same build (dev_cp103_1128): 76.7 ms, CPU 67.3, GE wait 8.3.
- 2026-11-28 Mip filter on by default (gx.c mipf_on; nomipf.txt = off): textures that carry mip levels sample them
  (GU_LINEAR_MIPMAP_NEAREST), as on the GameCube. Device r103 (dev_mfd103_1128 vs dev_nmf103_1128): swap 96.5 -> 73.6 ms
  (10.5 -> 13.7 fps), GE wait 37.1 -> 6.1; picture mean |diff| 0.8 / 255. r103 is now CPU bound (66.6 ms).
- 2026-11-28 Hang safety (after two device hard freezes, dev_g7103_1127 and dev_g6103_1127: psplink dead, power cycle;
  both ran a gecycle probe + the gesig sampler on the ME worker; cause not proven). Every GE wait is bounded (gx.c ge_wait,
  1 s, polls the list state; on a timeout an error line + hang dump, then the frame goes on; no sceGeBreak: it spins in the
  kernel). me_lock waits 300 ms; me_dead stops the ME worker (quit, 50 ms for the ack) before it rewrites pending
  sublists; quit is written in ctl's cached copy too (a dirty-line eviction undid the uncached store); the ME skips and
  counts jobs whose output lies outside VRAM / user RAM ("ME bad jobs"). Tests: getimeout.txt / medead.txt (frame) force
  the fallbacks (PPSSPP: game runs on). Rules and sources: docs/me.md "ME and GE safety rules". Device dev_safe103_1128:
  clean, 0 timeouts. Device A/B dev_nl103_1128 (genolight.txt): GE lighting off changes nothing in r103 (96.6 vs 96.5 ms
  swap): the static GE cost is fill / texture or fetch, not lighting. gecycle and gesig stay off on the device.
  Sleep: the ME library's default suspend handler (unbounded spins) is replaced by bounded own handlers in
  me_worker.cpp (stop the loop, bounded ack wait, ME held in reset; wake = cold boot into the loop). Untested on the
  device: needs the stick test (sleep / resume).
- 2026-11-27 late GE split (device, sampled gesig; docs/performance.md "GE split"): r100 GE busy 95 ms a frame, r103 ~92;
  static room geometry 69 / 67 ms of it, particles 14 / 9, skinned < 0.1. Both rooms are GE bound on statics; the vertex vs
  fill split is not measured: both gecycle runs froze the PSP (2026-11-28 entry; gecycle 6 = 1-pixel scissor, 7 = untextured
  statics, labels were swapped before).
- 2026-11-27 Movies play (route b, no firmware codec; works with the ME worker and in PPSSPP): avconv.py converts every
  movie/NAME.sfd offline to NAME.mvd (port/tools/mvconv.c: GE DXT1 512x272 frames, conditional block replenishment, zlib of
  frame XOR previous) + NAME.vgs (VAG 44.1 kHz on mus.c's movie slot 4); port/glue/mov.c inflates and XORs on a thread into a
  ring of 4 textures, paces by the audio clock and draws one GE-native DXT1 quad from RAM (TexObj desc bit 30). sofdec.cpp
  calls it (prep.py). build/disc_snd/movie 355 MB (demo0 = demo1 on the disc). New Game now starts in r120 (the retail start:
  opening movie, then r100; was a jump to r100). PPSSPP: title demo and opening play to the last frame and return; device
  (dev_mov1_1127, title demo over host0): 1840/1840 frames, 60 fps, 0 audio underruns. Fixes on the way: mov.c's TexObj was
  0x1C but GXInitTexObj writes 0x20 (clobbered the file handle); the existence check used the FST name (.sfd), which the
  installed asset tree does not have (now re4_mov_exists checks the .mvd); audio can end one frame before the video (the
  opening waited for ever on frame 2278).
- 2026-11-27 ROOM 102 "hang" fixed: it was a crash. GXGetTexObjData returned the RAM pointer, Espgen42/45 add 0x80000000
  (GameCube physical -> cached), giving 0x8A..., a kernel address: address-load exception in Espgen45_Move00 on the PSP
  (PPSSPP does not enforce user/kernel). It now returns img - 0x80000000. psplink parks a faulting thread (sleep wait) and
  prints only to its own shell, so crashes looked like hangs: devrun.sh now saves `exprint` to build/run/NAME.exception.txt.
  Device rooms route now passes r101 -> r102 -> r103. Found: r103 runs ~10 fps on the device (RENDER SETUP 60 ms; 6.3 Mpx 3D
  fill, 52 particle quads over 1/4 screen; 26 % of samples in kernel = GE wait): GE fill-bound, next for the Render work.
- 2026-11-27 ME worker is the default, music without ATRAC (docs/me.md, docs/performance.md step 14): music converted offline to VAG at
  44.1 kHz (sndconv.py --vgs -> bgm/*.vgs, 450 MB, shipped by package.sh with disc/), mus.c only decodes it; no AV modules
  in worker mode. Device default-flip A/B with music: Render 19.70 -> 14.75 ms, swap -3.94 ms, 0 underruns. mist.txt = old path,
  atrac.txt = .at3 music under MIST. Fixed: sndconv.py bgm_streams had the loop flag inverted (shd_flag 0x4 = loop; index.tsv only).
  Untested on the device: sleep/resume, HOME exit (psplink runs end with a reset). Movies: see the movie entry above.
  Found: the rooms route (ROOM 102 teleport after the rapid route) parks re4_game in TaskSleep (status 8) after the r102 load
  under MIST too, device only (PPSSPP passes r101 -> r102 -> r103 + pause): a pre-existing progression bug, not the worker.
- 2026-11-27 ME worker (meworker.txt, opt-in; docs/me.md, docs/performance.md step 13): the ME runs our own loop from the reset
  vector (psp-media-engine-custom-core, port/glue/me_worker.cpp, me_task.c me_worker_loop) and polls the job ring and the mixer
  request; the CPU only publishes and polls (no MIST trigger, re4_me thread, sema wakes or me_lock). Device A/B vs MIST + own
  mixer (both nomusic.txt): Render 18.25 -> 14.40 ms, swap -3.14 ms; device framebuffer shots at reads 960 / 1150 identical
  except the stats text. Limits: no sceSasCore / sceAtrac in this mode (own mixer forced, music off), no movie player exists
  (H.264 / ATRAC3 hardware decode needs the firmware ME), sleep and HOME exit not tested on the device. Default stays MIST +
  sceSasCore until music streams as offline ADPCM through the own mixer. link.py now also compiles port/glue/*.cpp.
- 2026-11-27 ESP: two-pass sprite runs (espPrep for the run, then espEmit in order; -0.15 Render, r2off 0x100000 = old) and the
  effect-light sum once per run (-0.10, r2off 0x200000 = old). ESP is ~2.0 ms (cpusamp), was 2.9; the rest is D-misses on
  the scattered cEsp objects.
- 2026-11-27 Render() <= 10 ms programme (device, rapid route 840-1200; table in docs/performance.md): Render 24.65 -> 19.95 ms measured on the
  current binary (dev_lit_1127; dev_cl 19.35; the kept steps sum to -5.7, the rest is layout drift between binaries). Frame
  cadence on the rapid route windows 61.5 / 55.9 / 46.1 ms (dev_lit) vs 63.7 / 57.7 / 47.2 (dev_rcc, start of the session); target 33.3.
  Kept: foot shadows batched (nr_shadow_flush, -1.75), ge_cap one reciprocal per corner, skin packets evicted after 4 unused frames
  when the budget is full (skin_packets.h, -1.60: the budget had filled with dead packets, 24-32 slow fallbacks a frame), box_test
  in centre/half-extent form, sceGuEnable/Disable with a constant state written inline (gx.c GE_ONOFF; libgu's are 1 KB jump
  tables, -1.7 with the rec removal, I-miss -3950/frame), cached GE command writer on by default (-0.2), model lights of a batch in one loop before pass D (trans.cpp
  nb_lights_all, -0.2; r2off 0x8000 = old). Fix 2026-11-27: nr.h wrote TFUNC+2x to register 199 (TWRAP) instead of 201 (TFUNC); billboards lost their u CLAMP; now 201. 2026-11-27 later: billboard queue (-0.10 Render, r2off 0x20000 = old), nr_model_state skips unchanged depth/fog/blend (ge_ext_gen; -0.80, r2off 0x40000), projection once per pass-D run (-0.05, r2off 0x80000): Render 19.85 ms (dev_prj), cadence 59.9/55.9/45.8 ms. Static-placement CALL path not built: statics already get MODEL + CALL per part in split view, far ones are billboards, the rest cross a frustum plane (CPU clip) or an LOD band (rec/replay found ~6 eligible a frame); lights are world space when the view is split (glue_lights_native). Characters already CALL prebuilt skin packets per part. Rejected and removed:
  per-model light-selection cache (+0.75), record/replay of static models as one CALL (PPSSPP-exact but only ~6 models a frame
  eligible: +1.55), glue at -Os (RE4_GLUE_OPT knob in link.py; +2.8, I-miss +5880), hot_order.txt grouped by render pass (+1.5).
  Render is ~70 % memory stall (pc line: ~30k I-miss, ~17k D-miss a frame); code placement moves it by +-1 ms, so A/B new
  speedups by r2off marker in one binary and gate on the I-miss/D-miss deltas.
- 2026-11-27 own VAG mixer tried and rejected (device A/B, rapid route; docs/performance.md): snd.c can mix the voices
  itself (VAG decode, pitch, envelope, pan) on the Media Engine (`ownmix.txt`, me_task.c `me_mix_run`) or on the audio
  thread (`mixcpu.txt`); `nomix.txt` = silence floor. Floor vs SAS is only 0.2-0.4 ms a frame, own-ME +0.3-0.9 ms
  (dispatcher wakes), own-CPU +1.7 ms. SAS stays the default; the "~1.4 ms per call" note above is wrong. Also: io.c
  ARAM copies now write back the dcache (the ME reads ARAM samples). GC geometry strip probe (`stripprobe.txt`, gx_dl.h
  `glue_model_probe`): 153 of 156 route models never read their GC vertex/normal/uv arrays or list bodies after
  getBoundingBox at create time, ~2.5 MB; the offline strip (conv.py) and heap shrink are not done (docs/perf-steps.md).
- 2026-11-27 kernel bucket is mostly audio (device, rapid route; docs/performance.md): the hot PC 0x88025e78 is the
  sampler alarm firing at sceInterruptManager's interrupt re-enable, so it counts time with interrupts off. With
  nosound.txt the kernel share fell from 15.0 % to 7.4 % and cadence from 61.5 to 57.2 ms. `__sceSasCore` costs the CPU
  about 0.5 ms per call whatever the voice count. Fixes: SAS grain 256 -> 1024 (-2.3 ms cadence, -3.2 ms logged CPU;
  sas.txt "NV GRAIN" overrides), music mixed into the SAS buffer on one audio channel with a Q15 gain ramp
  (musthread.txt = old feeder thread), big-lock hold timing only with locktime.txt. Rapid route 62.5 -> 59.2 ms cadence.
  Our own syscalls are few (~25 timer, ~15 stall updates, ~10 range writebacks of 25 KB, 1 whole-cache writeback a
  frame). The audio stutter is not verified fixed: it does not reproduce on psplink, and grain 1024 adds latency
  (sounds start in 23 ms steps). Left: own VAG mixer to replace `__sceSasCore` (~1.4 ms per 1024-sample call).
- 2026-11-27 PS2 off-screen pose skip (`motion.cpp` MotionMove, PS2 0x230270): enemies with `Mot_flag` 0x02000000 (set in the
  R0_Init of em10..em20 (shared em10.cpp), em21, em23, em24, em26-em29, as on PS2) skip partsMatCalc/blend/IK/world/hokan/double
  joints when camera distance >= 3000 and the frustum misses the sphere pos+(0,1000,0) r 1000; keyframe time still advances.
  Port additions: 0x00800000 = posed once (no skip before the first pose); ModelTrans returns for a still-off-screen stale model
  and poses it late (`MotionPoseNow`) if the camera moved it on screen; shadowModelTrans poses a stale caster first. Toggle
  `noposeskip.txt`. Log line `pose skip: N skipped, N full poses, N posed late, N stale drawn` (stale drawn must stay 0).
  Rapid route: ~1300 of ~2040 poses per 120 frames skipped, 0-10 late. Device A/B (dev_p7_1127 vs dev_p7c_1127 with
  noposeskip.txt, disc_stamp, heap 12544): OSD CPU 64.2/64.0/72.8/55.8 vs 68.2/68.3/77.0/58.7 ms (-3.6 ms), EmMgr.move
  16.5/15.4 vs 19.1/17.8 ms. Free mem on the rapid route with heap 12544: 606 KB. Not done: the PS2 0x00200000/0x00400000
  depth flag (rooms 0x400-0x404) and the PS2 byte +0x2FF reset.
- 2026-11-27 items after the pose skip (device dev_p8_1127 vs dev_p8c_1127 with lightpart.txt, rapid route, disc_stamp):
  - VFPU list (PS2 VU0): partsWorldCalc (concatScaledPart / C_MTXConcat), MakeWeightPalette and PSMTXConcat were already
    VFPU. EspCommonTrans: the 4 x ge_xf + uv loop replaced by `ge_unit_quad` (ge_imm.h, corner adds; host check vs the
    scalar loop max rel error 4.8e-7; old loop under `RE4_ESP_QUAD_REF`): 642 -> 580 samples. At_poly_line_ck_dir: the
    hot PCs are the poly / vertex / normal loads (cache misses), not arithmetic; no VFPU version. InverseKinematics 0.2 %,
    matBlend 0.2 %, MotionHokan 0.1 % after the pose skip: not done.
  - Lights once per model (gx.c lights_select_at, toggle lightpart.txt): no device change (OSD CPU 63.7/63.7/72.6/55.3 both);
    the cache already held per model for <= 4 lights. lights_select_new itself is 1.6 % (once per model: 8 lights,
    sqrt, divides). Gate 1 r100/r101 metrics unchanged.
  - em10SomebodyDamageNowCk: Ganado slots listed once per frame (em10.cpp): 142 -> 63 samples.
  - box_test: 45 of ~560 parts culled per frame on the device; the same test gives the LOD depth, so it was not dropped.
  - Kernel bucket 14.8 %: 2390 of 4850 kernel samples at one PC, 0x88025e78 (sceInterruptManager), as before. The sampler
    reads EPC in an alarm handler, so this is most likely time in other interrupt handlers (GE, vblank, USB/psplink),
    not syscalls from game code. Not resolved.

2026-11-26, Phase 0 (clock + native audit) and the GE-native immediate path:
- Clock: the CFW runs the CPU at ~390 MHz (COP0 cycle counter 388-397 MHz; timed dependent-add loop ~387 MHz), while
  scePowerGetCpuClockFrequency reports 333. The old boot check (set 222, restore the getter value) could lower a CFW
  overclock; it is replaced by a read-only timed loop (psp_main.c). gx.c logs `clock: measured N MHz` every 120 frames.
- Immediate path GE-native (port/glue/ge_imm.h): game 2D / HUD / text / effects / filters emit GE vertices with a per-site
  GeMode; the GX vertex decoder, the runtime TEV reduction and the Re4WgPort byte reversal are deleted. GXBegin is a
  logging stub. trans.cpp ClearZbuf is a GE depth fill. EspCommonTrans sprites are drawn for the first time. GX calls per
  frame on the rapid route: 3592 -> ~700 (left: model-path state setters, translated by apply_state).
  2026-11-27: EFB colour copies (codec windows, shimmer, negative) drawn again (GE render to texture, gx.c copy_make).
  Lost vs GameCube: indirect warps, screen-copy passes (negative, shimmer, blur), esp08 destination alpha, cloth second
  texture stage, shadow light-texture alpha inversion.
- Fixes: C heap 11264 -> 12032 KB (heap_kb.h): 5 sidecar reads (61-134 KB) failed with out of memory on the rapid route
  (device too), so 4-5 village models were not drawn. Effect texture ring VI_SIZE 192 -> 448 KB (no RAM-textured draws),
  and its uploads are GE copies (sceGuCopyImage + TexSync) instead of a CPU memcpy to uncached VRAM (memcpy was 2 % of
  device samples).
- Device, rapid route frames 840-1200, OSD CPU ms per 120 frames: control dev_ctl1126 70.8 / 76.1 / 59.5 / 54.7;
  dev_p2_1126 69.4 / 76.8 / 58.6 (+ more triangles drawn: the missing models). GE wait 0.4 ms. CPU-bound at ~13-18 fps.

2026-11-21, short device CPU benchmark:
- Early polygon-attribute rejection brought the measured short-route
  gain to 4.20 ms of logged CPU and 4.00 ms of mean swap. Both audio
  paths stayed active with zero underruns or late reports. The
  profiler-free full route saved 3.81 ms in mean swap. The latest
  default build saved 3.90 ms of logged CPU on the 74-second route.
- The rapid combat script reaches the same measured workload in
  74 seconds per PSP run, down from 84 seconds on the quick script.
- The latest combined build saved 3.45 ms of logged CPU and 3.26 ms
  of mean swap time against the pinned short combat control. Render
  data misses fell by 2,144 per frame. Music and SFX stayed active
  with zero underruns or late reports. The profiler-free full route
  saved 3.17 ms of mean swap time with zero late SFX reports.
- The combined billboard lighting, camera upload and ME clip-input trial
  saved 1.20 ms of logged CPU time in matched short PSP combat. The
  profiler-free full route saved 0.53 ms of mean swap time. The short
  run covered music and SFX without underruns or late reports.
- Adding the fused pose transform and coalesced ME wakes brought the
  measured short-route gain to 2.05 ms of logged CPU per frame.
  The camera and combat workload matched. The profiler-free full route
  saved 1.87 ms in mean swap time with zero late SFX callbacks. The
  short candidate reported one late SFX interval and zero music underruns.
  The shorter paired route takes about 85 seconds per PSP run.
- The later transform combination saved 2.65 ms of logged CPU per
  frame in matched short combat and 1.19 ms of full-route mean swap.
  Both short audio paths ran without late reports or underruns.
- The default short run now stops at frame 1800 in about 100 seconds.
  Repeat runs can reuse a snapshot and archive their captures with `RUN_LABEL`.
- The guard-band support-point culler saved 0.20 ms in render CPU against a
  repeat control. Direct VFPU vector loads and stores saved 48 µs per 612
  operations in the isolated PSP test. See [CPU plan and scratchpad results](docs/cpu-plan.md).
- The ME queue now honors clip fences behind independent occlusion jobs.
  Publishing clip inputs at their producers saved 0.15 ms in render CPU
  in one matched PSP A/B. The switch and offload graph are documented in
  [Media Engine notes](docs/me.md).
- Fast village input reaches the same combat teleport sooner. Recorded device frame time to the
  closing benchmark boundary fell from 164.6 s (dev_178, frame 3240) to 100.6 s (cpu_control,
  frame 1920). Sample windows differ from the long route; use the short route for paired runs.
- With frozen assets and matched draw counts, removing the immediate/HUD timers changed mean swap
  time by -0.01 ms. A GE kick interval of 18 vs 6 gave -0.18 ms overall: render setup fell about 1 ms,
  while enemy update grew about 0.8 ms. Both defaults are unchanged.
- Skeleton identity/translation fast path improved swap time by 0.19 ms against both scoped
  controls. Scoped counters put native model draws at around 250–300 I-cache misses per sampled
  call. A SAT height bounds experiment gave no gain and was removed.
- Runner, counter capture, and comparison commands: [docs/performance.md](docs/performance.md#short-device-iteration-route-2026-11-21).

2026-11-21, two-pass render and far-list gate:
- Two-pass model render (trans.cpp ModelBatchAdd / ModelBatchDraw, ExecOt batches ModelRender runs; tp0.txt off, tpv.txt
  verifies records vs the one-pass walk: 0 mismatches in 147,456). Device dev_173 (on) vs dev_174 (tp0): heavy village
  frames, 10 matched positions, CPU 72.7 vs 73.3 ms mean, 8 of 10 better: ~0.6 ms. Kept on.
- Light filter byte order: `*(u32*)&GXColor & 0xFFFFFF00` tested g/b/a on little-endian; now r|g|b (light.cpp, db_light.cpp).
- build.py stamps each object with its compile command (.cmd): flag changes (RE4_MOD_O2 ...) rebuild.
- Billboards: BB_PX 192 -> 160, BB_MIN 3000 -> 3600 (user: swapped in too early); bbbake CELL 32 -> 64 (59 MB, 6771 models).
- Far-list quality gate (gemodel._far_gated, _surf_err): far / far2 must stay within 2 px (two-sided sampled surface
  distance, scipy cKDTree) of the near list at their switch depth (8 m / 20 m). On failure the share doubles; past the cap
  far keeps the near list, far2 uses the far list. r103: far 40 retried 0 failed, far2 227 retried 33 -> far. Cause: the
  far2 tree (r103 #59) lost branches and grew a detached chunk; it now keeps 2780 tris at every level. conv.py prints the
  gate counts. Near list = 70 % of the original (BASE_KEEP); the 100 % GameCube asset is never drawn.
- meshview LOD view: original | near | far | far2 | billboard, built as gemodel.build does; "game" mode switches the
  levels by camera view depth like nr.h (per-part nearest box corner, billboard rule incl. the 30 degree view check).
- Decimator fix (same day, user: "far and far2 identical??"): the gate sent the r103 tree's far and far2 back to near
  because the decimator itself broke it: near (70 %) was already 678 mm off the original, 5 % fewer triangles 214 mm.
  Cause: area-weighted plane quadrics make thin pointed twig tips almost free to collapse (tips slide down the twig;
  long thin faces end up spanning air). A point quadric (vertex-movement term) did not help at any weight (area weight:
  tips still free; uniform weight: favours short edges, i.e. twigs). Fix: `_decimate(hmax=)` refuses a collapse when an
  original surface point (vertices + samples every hmax over each face, carried by the position that absorbed them,
  checked for the whole one-ring) ends up farther than hmax from the new faces, or a moved face leaves the original
  surface (KD-tree of samples every hmax / 2: no bridges). hmax = 2 px at the level's switch depth: near 3 m (26 mm at
  frac 0), far 8 m, far2 20 m; the gate allows 1.4x for sampling. Tree #59: near 2782 (34 mm), far 1512 (79 mm), far2
  990 (206 mm); before: 2780 / 2780 / 2780 after the gate, and the near list itself 678 mm off.

2026-11-21, hybrid far level (prototype, meshview only; `port/tools/hybrid.py`): edge collapse cannot thin a twiggy
tree (it floors at ~550 tris even at 8 px). Split by local thickness instead (ray from each triangle's centroid along
the inward normal to the far wall): thinner than 2 px at 8 m -> baked into a "crown" billboard (LOD tool
billboards.build on those triangles only, 64-texel cells); the rest is mesh, decimated with hmax 2 px at 8 m. Tree #59:
2925 of 3976 triangles are twigs; hybrid far = 699 tris + 1 quad vs far 1739. meshview LOD mode shows it as column
"far hybrid". Also 2026-11-21: ME_ARENA 64 -> 128 KB (me.h) and gx.c logs `vpool peak` in the GE main-RAM line;
both built, not yet run on the device.
Wired in (2026-11-21): bbbake.py also writes `build/billboards/crown_K2.bin` for twiggy models (hybrid.thin_parts: >= 25 %
and >= 100 thin triangles at 8 m; r101: 19 models); gemodel.model() puts it under (CROWN_K1 0xB111B0A3, k2) and build()
makes far / far2 of the thick triangles only (decimated within 2 px at 8 m / 20 m; a part of only twigs gets one
degenerate triangle). nr.h: one level for the whole crown model (by its nearest corner), the crown quad drawn after
the parts; no baked view within 30 degrees -> the near lists (twigs as mesh). Log: `crowns N draws, M far as full
mesh`. `GEMODEL_HYBRID=0` converts without crowns (gxdbg 2000000 alone would leave the twigs missing).

2026-11-22, matched PSP village combat: the current build saves 4.35 ms of logged CPU
per frame against the pinned control, including 2.40 ms in render setup and 1.20 ms in
enemy update. The full route saved 4.15 ms per swap with profiling disabled. The short
hardware run now takes 72 seconds. See [the CPU plan](docs/cpu-plan.md) for phase
counters, audio checks and trial results.

2026-11-21, immediate path costs: memcmp -> eqw word compares in gx.c (newlib's is bytewise), decode_verts attribute
table and imm_material TEV result cached; `imm:` us no longer counts the frame's swap wait. Device dev_177 / dev_178: memcmp,
imm_material off the profile, CPU equal within noise (37.0-37.4 ms) (docs/profile.md section 8). Remaining CPU levers: TODO.md "CPU levers".

2026-11-21, renderer review and tests:
- Billboards were never visible: nr_bb_load multiplied the float corners by 2^frac only, but GU_MODEL is M x 32768 / 2^frac
  (dl_matrices, made for s16 positions read as s / 32768), so every quad came out 32768x too big. Now x 2^frac / 32768.
  Self-check: `nr: bbchk ratio` (quad size through the GE matrix / model size, once per 120 frames) = 0.84-1.00 in the village.
- dl_free_all (heap-budget flush without a room change) now also resets the eDRAM geometry arena (vg_head); before, the
  arena stayed full of copies of freed entries and later models streamed from RAM.
- Skinned geometry goes to eDRAM at its first draw (sk_promote), not at load (every em10 entry filled the arena);
  VT_EXTRA 1 MB -> 384 KB, geometry arena 1664 KB. dev_155: GE vertex reads from RAM 2545 -> 1346 KB per frame, eDRAM
  93 -> 207-494 KB, GE wait ~0.4 ms; fps unchanged vs dev_152 (12.2-15.2): the frame is CPU-bound.
- Tests: `check.py run R1-billboards` (bbchk ratio near 1, billboards drawn), `R2-gelint` (gedump.txt; new gedump lint line:
  GE vertex / index / texture addresses outside RAM and eDRAM, empty prims, CALL overflow: all 0), host
  `port/tools/checks/check_billboards.py` (6771 blobs vs what nr_bb_* reads; 1 bad: e7803edc quad 87 mm for a 2604 mm model).
  check.py JSON takes `"files": {name: content}` for extra switch files.
- Village rooms GC vs PS2: GC r101 130 models 75,322 tris (LOD tool export), PS2 r101.dat 173 models 45,495 tris (-40 %).
- r101 sidecar swapped for the lighter conversion (BASE_KEEP 0.5, LOD_KEEP 0.25; disc_lite): 41.7k -> 35.5k tris/frame at
  the village entry in PPSSPP, 29.9 fps, G1.1 and R1 pass. Backup of the old v4 index: build/run/r101.das.ge.v4_backup.
  Device dev_156 (this + billboard fix): 12.4-15.5 fps vs dev_155 12.1-15.2; OSD tris -12 %, CPU 65.4 -> 63.9 ms,
  RENDER SETUP 30.7 -> 29.6 ms, EmMgr.move 18.5 ms unchanged; bbchk 0.99, GE lint 0 on the device. Geometry is not the
  wall: enemy logic (EmMgr.move) and render setup CPU are.

2026-11-21, EmMgr.move split (dev_156 cpusamp, phase tag 14 = enemy move, 7612 samples; % of the phase, ~18.4 ms):
bone / matrix work 32 % (partsWorldCalc, C_MTXConcat, C_MTXMultVec, RotMatrix family, sin/cos), world collision vs SAT 16 %
(At_poly_line_ck, lineOverlap, blkPolyLineCk, hitCheck2/Sphere), animation sampling 11 % (Hermite, Fcc_get_data, IK),
enemy-vs-enemy / damage checks 9 % (EmAtCheck, em10SomebodyDamageNowCk, At_em_sphere_rect_ck, cDmgMgr::hitCheck), kernel/lib 8.5 %,
AI logic itself ~2 % (cEm10::move, emMove). Flat PC samples: no call tree.
Work counts (PPSSPP, same pad script, frames 2640-3240; TEMP glue_cnt counters, `prof cnt` line): 17 animated models,
partsWorldCalc 105 calls / 1790 parts a frame (~6 full skeleton passes per model: MotionMove does 2-3 (unscaled pass for IK,
then again; again after a blend), matUpdate, em10 callers), C_MTXConcat 7200, C_MTXMultVec 6200 a frame. ~5.9 ms / 1790 parts
= ~1100 cycles per part pass: memory (linked cParts, matrices loaded and stored per call) and call overhead, not FLOPs
(Concat / MultVec are already VFPU). Collision: hitCheck2 ~100 rays a frame, each walks all ~5.3 SAT pieces (3 MultVec + a
polyBit clear each), a block tree that ignores height, ~23 exact poly tests: ~29 us per ray.
2026-11-21, fixes (same results: PPSSPP player positions identical at every checkpoint, same leaf blocks / polys tested):
- model.cpp partsWorldCalc, non-uniform parent scale (85 % of parts): parent x diag(1/s) and x diag(s) done as column
  scales, 1 Concat instead of 2 Scale + 3 Concat. Concat 7200 -> 4060 a frame.
- motion.cpp MotionMove: the unscaled pass + InverseKinematics only when a part has IK flag 4 without 0x80; otherwise
  just clear addRot flag 0x40000000 (pass 1's only lasting effect). Saves 5 of 17 passes in the village.
- atari.cpp / atari.h: cSat gets a piece-space vertex box (bmin/bmax in the old pad at 0x34, set in operator=);
  hitCheck2 and the sphere check skip pieces whose box the segment (+10 mm, sphere +2r+10 mm) misses before the polyBit
  clear and the block walk. SAT pieces walked 540 -> 108 a frame. Exact poly tests unchanged (~2500): they are in the
  big room piece the ray really crosses.
Device dev_157 vs dev_156 (village 2640-3240): EmMgr.move 19.1 -> 18.8 ms, Player 4.3 -> 4.1, OSD CPU -0.3..0.5 ms.
Small: the removed Concats were ~50 cycles each; the bulk is per-part memory traffic and the 3rd/4th passes (em10 neck/waist,
matUpdate) that still run.
Fx (dev_157 cpusamp): phase EspTrans 2.3 ms also holds IDSystem (id_sys), AddOt*, collision_sphere_hexahedron / re4_cull and
the port's own OSD/prof snprintf (~0.16 ms/frame); phase EspMove 2.0 ms = EspMove loop 18 %, cEsp::CommonMove 16 %,
cEsp48::move 10 %, AnmMove, ColorUpdate, sinf.

2026-11-21, cache layout batch (docs/profile.md section 7): nr_draw and the light / state helpers split hot / cold
(`NR_COLD`; nr_draw 17 208 -> 6 400 B), link.py places `.text.unlikely.*` together and the functions of
`port/tools/hot_order.txt` (port/tools/hotorder.py, from a fnprof table) contiguous at the start of .text,
setModel2 scans a per-frame light table (`ltabv.txt` = check against the full scan; PPSSPP village run: no mismatch),
effect slot walk keeps its position, MTXConcat / MTXMultVec use lv.q when aligned. PPSSPP: same player positions as
before. Device result: dev_172 vs dev_171 (village, frames 2520-3240, same triangles per window): OSD CPU 63.6 vs 64.4 ms
(-0.8, ~1 %, within run-to-run noise); RENDER SETUP 33.7 vs 33.9 ms, I-miss 58.8 k vs 59.5 k, D-miss 22.3 k vs 22.8 k:
the cold split and link order did not move the render I-misses. EmMgr.move 23.0 vs 21.6, EspTrans 3.1 vs 2.6 (worse
or noise; needs the control again).

2026-11-21, per-function hardware profiler (fnprof): build with `RE4_FNPROF=1` (build.py + link.py, every unit gets
-finstrument-functions), put `fnprof.txt` ("F0 F1") and `nosound.txt` into build/link/dev_N, run
`FNPROF=1 port/tools/device/devrun.sh build/link/dev_N` (cpusamp.prx loads at boot, enables the Allegrex counters
with 0xBC000030 bits 8-9 = 3 and writes 'PRF1' into the game's flag word whose address the game keeps at scratchpad
0x13FF8; devrun stops once fnprof.bin exists and prints `port/tools/fnprof.py`). Calibration loops with exact counts
(fnprof_calib_* rows in every profile) showed the PSP-2000's counter layout is yapspd 8.4's list shifted by one row from
word 3: w2 cpu, w3 stall internal, w4 stall memory, w5 COPz, w6 VFPU, w8 bus, w9 uncached load, w11 cached load,
w12 cached store, w13 I-miss, w14 D-miss, w15 D-writeback (D-miss costs ~53 cycles of memory stall, an uncached load
~36). The hooks leak 287 cycles + 12 uncached loads per call; fnprof.py subtracts that (fnprof_calib_empty). Caveats:
the hooks force inlined helpers out of line and their tables evict cache lines, so misses and stall shares are
inflated; use ratios and miss-per-call patterns, confirm sizes with uninstrumented cpusamp runs. SAMP0/SAMP1 in normal
devrun runs must be multiples of 120.
2026-11-27, fnprof now records every thread (own call stack and counter snapshot per thread, thread table at the end of fnprof.bin, 64-bit inclusive
cycles; the game logic runs in task threads and was invisible before). `port/tools/fnprof_tree.py` prints inclusive trees. The instrumented frame takes ~900 ms
(2000 cycles per hook), so use shares and call counts, scale to the prof marks (docs/profile_2026-11-27.md). The fnprof image is 3 MB bigger than the boot stub's
memory check allows (need 56024 KB, free 55954): patch the REQUIRED_KB `ori` at stub offset 0x784 in the snapshot's re4stub.prx (see the doc).
Full results and plan: docs/profile.md. dev_170 (village, frames 2400-2520): memory stall 45 % of the game thread's cycles. Render path is memory/I-cache
bound: NatModelRender 90 % memory stall, nr_draw 81 % (8971 I-miss/frame), apply_state 82 %, ExecOt 82 %,
ge_lit_set_impl 7625 I-miss/frame. cLightMgr::setModel2 42 D-miss per call (light list walk, 152 calls/frame).
(Corrected the same day: the me_clip_run / cv_put / cv_copy / pd rows were the Media Engine running instrumented
code, not the CPU; me_task.c is now built without hooks. The normal build logs `ring full 0`.) glue_unlock 49 ms/frame = other threads' time after
OSWakeupThread (counters are not per-thread).

2026-11-21, memory congestion measured (dev_152 normal vs dev_153 gebusy.txt, village frames 2640-3240): the OSD CPU
is the same (avg 70.0 vs 68.9 ms), but the cost moves with the GE. Normal: the GE draws during render setup, RENDER SETUP
avg 28.6 ms, EmMgr.move 19.8. gebusy (GE starts at frame end, so it draws during the next frame's game logic): RENDER
SETUP 23.7 (-4.9), EmMgr.move 24.6 (+4.8). So whichever CPU phase overlaps the GE loses ~5 ms a frame (~7 %) to bus
contention on main RAM. Levers: less GE traffic from main RAM (more textures / geometry in VRAM, smaller vertices),
fewer CPU cache misses. (The "counters read zero" note that stood here is obsolete: the block needs 0xBC000030 bits 8-9
= 3 for user-mode access; see the fnprof entry above.)

2026-11-20, device CPU 60-89 ms in the village (dev_149/150, frames 2640-3240, 11-16 fps, GE wait 0.4 ms):
- cpusamp split: render (tags 1xx) ~50 % (model instances tag 111 ~15 ms: ~150 instances, ~100 us each, spread over
  nr_draw, ModelRender, the light chain ~3 ms, box_test; effects tag 117 ~7 ms), EmMgr.move ~24 % (~16-18 ms:
  partsWorldCalc, matrix calls (already VFPU), SAT line checks, Hermite motion, EmAtCheck), kernel 14 % in every phase.
- Frame time vs dev_145 (13.8 fps, CPU 48.6 + GE wait 23.7) is about the same: the GE wait went, the CPU number took it;
  the real CPU growth is EmMgr.move (far enemies every frame) and more instances.
- Tried, no gain, reverted: nr cull at the game's own far plane (VIEW::setFarPlane, village 70 m instead of fog end
  175 m): 1 instance a frame fewer, the village really has ~150 within 70 m. FPU flush-to-zero (FCSR FS) against the
  kernel share: dev_150 kernel 14.3 % vs 14.4 %, same fps. The kernel share is not a denormal trap.
- Light merge (2026-11-21): trans_lit.cpp natLightSetModel writes the 8 lights straight into the glue's nat_l
  (glue_nat_lights), no copy per model; selection stays lazy at the first nr_draw. PPSSPP: per-window hash of every
  ge_lit_set input identical to the old build. Device dev_151 vs dev_150: CPU -0.5..-0.7 ms in every window.
- ME for lighting not done: an ME task took ~2.3 ms trigger to done on the device (dev_149, max 3.9 ms; sceSas shares
  the ME); only ~1 ms of light math (ranking, directional / colour math) could move, and it needs a two-pass model draw.

2026-11-20, runtime character occlusion (PPSSPP dry runs; not on the device yet). **Off by default**: `occl.txt` in the
game folder switches it on, `occldry.txt` computes without skipping, `occldump.txt FRAME` writes the map as
`occl_FRAME.pgm` (eye, far, ty and view rotation in the header).
- Pipeline works: `port/tools/occl.py rNNN` writes disc/occl/rNNN.occ. Each frame the GE draws it from the
  extrapolated eye into 128x64 fog-depth (`port/glue/occl.c`). The ME builds a max pyramid (`ME_JOB_OCCL`). ModelTrans
  tests characters (bone bounds + 350 mm) against it the next frame.
- r101 export: 8911 tris = opaque parts' triangles >= 1 m2 + floor triangles of masked ground layers + the scenario
  collision floor (176 tris, 300 mm lower). The render terrain is fine meshes (all triangles < 1 m2). Cutout masks are
  decoded offline (`viewpaths.cut_fractions`): the ground layers cut 12-16 % (blend maps), so masked parts only
  give their floor triangles (shortcut, noted in pvs.py).
- Result at the village spot: 0 hidden. Steady state per frame: 25 characters behind the camera, 24 beside the view
  (`AddOtModelPosRadius` already culls both), 1 reaches the map.
- Ceiling test (ray cast of the 5 characters truly hidden in td3 against **all** render triangles): 2 of 5 would
  pass at level 0, 1 at level 1. The margins (box pad, 1 px ring, 25 cm depth codes at 64 m) are the limit, not
  the occluder set. Not worth the GE pass for characters.
- The bigger target is scenery: 132 of 166 draws (25.4k tris) are occluded in the ID frame (below). That needs a
  precomputed scenery PVS, not this pass.

2026-11-20, billboards, dedup, collision (PPSSPP-checked; device dev_147):
- Billboards: `viewpaths.py` (view directions per room model, all 127 rooms; r333 fix: floor triangles over 300 m skipped)
  -> `bbbake.py` (LOD tool `lod/billboards.py`, T4 32-texel cells) -> sidecar key (BB_K1, k2) -> nr.h `nr_bb_*`. Drawn
  when the model is under 192 px, past 3 m, and a baked view lies within 30 degrees (else the mesh: the village tower
  vanished, its 4 baked views did not cover the camera). Village window 54k -> 46k tris; the `nr:` line counts the
  replaced tris (far2 lower bound).
- Dedup: `gedup.py` puts every sidecar entry once into `disc/ge.pak` (version-4 index-only `.ge`): 1189 -> 895 MB.
- C heap 10240 -> 11264 KB (`heap_kb.h`): the village peak hit 10225 KB and 8 sidecar reads failed (out of memory).
- Far enemies: the 100 m quarter-rate logic throttle (prep.py em.cpp) removed.
- Enemies inside Leon: at_mod.cpp's collision cache (2026-11-13) added a `be_flag` filter the original lacks; removed,
  and the cache is rebuilt on any list link / head change. PPSSPP: the nearest villager stops at the r2 sum (450 mm) in
  the old walk and the cache alike. Keeping every active unit in the cache cost 6.5 ms on the device (dev_147): not kept.
- Device dev_147 (village, frames 2640-3240): 12 fps, CPU 81.6 ms, GE wait 0.4 ms (dev_145: 13.8 fps, CPU 48.6, GE
  23.7). EmMgr.move 9.8 -> 24.9 ms (far enemies every frame + the collision cache above), more instances (nr_draw,
  lights, ModelRender +6 ms).
- r101 ID frame (trisdump, `tvis`): 132 of 166 draws (25.4k of 53k tris) have no visible pixel: occluded.
- Probes: `trisdump.txt` (frame number) logs every draw (`tdump`: key, position, tris, skinned, billboard, LOD parts)
  and culled instance (`tcull`); `port/tools/tdmap.py LOG rNNN OUT.svg` draws them over the room. r101 after the codec
  (53k tris): skinned 25.6k (6 villagers 40-64 m away at full detail, Leon 8k), far2 13.5k, near 12.6k.
- OSD line 2: player x y z, camera yaw / pitch.
- Enemies never grabbed (they stopped in front of Leon, pointed and shouted): `EmRoutineSetW` (include/em.h) wrote the
  four routine bytes as one big-endian word, so on the PSP r_no_0 got r3. EmRoutineSetW(em, 1, 0x34, 0, 0) (em10
  br_Catch -> NeckHang) left r_no_0 0 and the Ganado restarted into Find (0x0D). Little-endian variant under __psp__;
  also fixes the other 42 uses (em2d, em32, em35, em36, em38, em39, r30c). Done: the user saw grabs in PPSSPP (2026-11-20).

2026-11-20, sweep + PS2 assets:
- `port/tools/sweep.py port|dolphin|sheet`: every room, spawn, walk 5 s, shots at 1 s and 4 s ->
  build/screenshots/{reference,gc_assets,ps2_assets}/rNNN_{a,b}.png; `sheet` = contact_sheet*.jpg. tour.py has a stall
  watchdog (no `osd:` line for 30 s -> kill, log to build/run/tour_failures.txt, new boot from the next room).
- Dolphin debug menu: 0 steps = no presses (r100); right+left lands on ROOM 01, not 00 (dol_scene.sh).
- r206 chapter-end "Save?": tour script answers RIGHT, A (No); jumping under the prompt corrupted the heap.
- r227 hang: evd spare-unit wait spun without yielding (glue_spin_yield; RE4_SPARE_NO_DATA). r214 stop unexplained.
- Darkness / wash-out: fog_fit shifted the fog start; then the e = far clamp steepened the single GE ramp (r101 s -7075
  e 175030 far 13629: 82 % fog at 10 m instead of 9 %). gx.c: fog ramp off by default (`fogramp.txt` turns it on).
- PS2 models/textures: `port/tools/ps2swap.py` + `conv.py --ps2 [--only GLOB]` -> build/disc_ps2 (staging; copy into
  build/disc_snd after backing up the GC files). Rebuilds each .das/.drs container from the PS2 BIO4DAT.AFS file of the
  same name: PS2 VIF batches -> meshbin Mesh (GC skeleton/heads kept; weight ids are bone numbers = Head.parts_no;
  weight-0 palette slots are junk), PS2 PSMT4/8 -> GE T4 in CMPR slots (palette via the T4 registry), TEX_CAP pre-scale.
  Sound nests kept (sndconv.load_map). Swap only when every GC BIN/TPL has the same tag at the same PS2 index and all
  weighted bones exist in the GC skeleton. em/: 112 files swapped, 7 kept (em39 pl01 pl05 pl0a pl11 pl14 pl15: layouts
  differ), 1725 models, 2300 T4 textures. Rooms (SMD works indexed by room scripts) not swapped yet.
- PS2 textures are GS-swizzled in the files (stripes on Leon's coat): from one GS page (8 KB) up they were uploaded as a
  PSMCT32 rect w/2 wide; ps2swap.gs_unswizzle maps them back offline (CT32 write, PSMT4/8 read, odd columns x^4).
  Under one page they are stored linear (gloves). The PSP gets plain GE T4/T8, swizzled the PSP way by texconv.
- PS2 skeletons differ from GC in places (pl00 bones 64+: 5 hair bones instead of 22, jacket bones under bone 2). The
  GC heads and cloth tables (pl_cloth.cpp) stay; ps2swap.rebind moves weights on mismatched PS2 bones to the nearest GC
  bone segment (6067 vertices over em/). PS2 hair lands on GC bones 64-66 only (less sway than GC).
- r214 stop: Esp1b_SpTrans read div from pad_EC (0xFC under gcc) instead of m_Free (0xF8): div^2 vertices past imm_cap
  overran .bss. Fixed in esp_sub.cpp; Re4WgPort drops stores past the capture, GXBegin logs oversize draws.
- ppdbg.py --ignore LO-HI: a write watch resumes on hits from those PCs (skip legitimate writers).

2026-11-20, room tour: `python3 port/tools/tour.py` walks all 121 rooms in one PPSSPP boot (pad command `ROOM`,
io.c + compat.cpp `re4_test_room` = SceAtExecRoomJump); the OSD shows the room code. Stage-0 rooms r002-r015 draw nothing.
`port/tools/compare.py all` = port spawn shots + Dolphin spawn refs + flagged pair sheets (build/cmp/report); untested end to end.

2026-11-20, device results and repository cleanup:
- dev_145 (point lights only where the light set needs them, directional otherwise; 2D path native): 13.8 fps, CPU 45-47 ms,
  GE wait 25-27 ms (dev_144: 13.1 fps, CPU 46-48, GE wait 28-30). Light slots point 77 -> 12. Census: list RAM 34375 /
  eDRAM 19918 vertices, indexed RAM 1554. prof RENDER SETUP 430 vs 361; EmMgr.move ~100 and Player ~50 appear (0 in
  dev_143/144), not yet explained.
- dev_146 (gesig, ms/frame under the probe): list 11 kind 0 (unlabelled) 40.7, 11/1 28.4, 19/4 10.0, 11/2 8.1, 13/3 6.1,
  11/3 5.1, 16/2 3.3, 18/4 2.3. List 11 kind 0 is the next lead.
- Cleanup: deleted the dormant PSPA pipeline (port/native, psp*.py, native checks, NATIVE_PLAN.md, model.h/model.cpp
  native fields), the standalone ME worker (port/me; MIST stays), port/third_party, old probes and tools (vlm.py,
  gxcalls.py and the GXC_TABLE caller table, cpuprof, sndtest, rebatch_skin, holes_sweep, hairstudy, ...), ad-hoc checks,
  dead glue functions (gc-sections list: sdkmath C_MTX44/QUAT/VEC, unused GX/VI/OS calls), the nr.h census probe.
  Docs moved to docs/ (target.md, performance.md, me.md). build/ pruned 7.5 -> 5.4 GB (disc_perf_* gone). Removed
  sources are in ~/.Trash/re4_cleanup_2026-11-20. Village PPSSPP run after it: 29.9 fps, no crash.

2026-11-20, 2D path native + causes in lists 11/13/19 (PPSSPP-checked; device: see above):
- Static world GE cost: PPSSPP census (nr.h, one frame in 120: `census static verts`) = 58k unindexed + 2.4k indexed
  vertices a frame, so dev_143's 14.2 ms static GE time was ~233 ns/vertex against 40 ns for an unlit unindexed vertex
  (gebench). dev_144 sent ~2 point lights per light set (77 point slots / 41 sets, ~60 ns each); the rest is fill and
  texels. Main suspect: point lights. Fix (same day): every non-spot light goes to the GE as directional (gx.c `lit_dir_thr`;
  `litdir.txt 0.25` = old). Strips: already used (nr_part draws the strip when shorter than the list); most static parts
  draw the unindexed streams (dl_trim). Geometry eDRAM (1 MB) is full on the device; the rest stays in main RAM.
- Immediate VRAM ring bug (gx.c `vram_imm`): after a miss the head stayed put, so one small in-use entry after it sent
  a 32 KB HUD texture to main RAM every frame (log: `imm ring ... in use 2-3`, dev_143 too). Fix: skip past in-use
  entries to the next free gap. Now 0 misses. Candidate cause of list 19's 9.3 ms GE time (device to confirm).
- ID units (HUD, menus, codec) native: IdGeneralTrans skips common units with material alpha <= 1 (alpha test GREATER 1:
  invisible; ~half the units); IdCommonTrans without a mask texture goes to `glue_id_quad` (CPU transform of 4
  vertices, GX blend / alpha / Z setters, texture map 0, one sceGuDrawArray): no TEV evaluation, vertex decode or 16
  GX vertex calls. PPSSPP: 26 units 659 -> 318 us. Same pixels as the GX path in the village and the manual; the codec
  frame now draws (the GX path's particle cap dropped it). gxdbg 800 = the old GX path (A/B).
- Guard-band planes cached per model matrix (nr_guard_planes ran per part; same clip output).
- gesig: immediate and ID draws now set kind 4 (they kept the last kind, so list 19 showed as "kind 6").
- Removed the TEMP effect / ID survey (esp.cpp EspTransProbe, id_sys.cpp, gx.c espsurvey) and gx.c dbgup.
- Not done: light setup on the ME (the frame is GE-bound, GE 44.7 vs CPU 30.4 ms; decide after dev_145/146).

2026-11-20, where the frame goes (village spot, 42697 tris). GE per label (dev_143, gesig + gebusy): GE busy ~44.7 ms
(the 22.8 ms "type 11 kind 0" label is the GE idle until the frame-end kick, = the CPU frame, not work). World list 11
21.1 (static 14.2, skinned 4.3, clipped 2.0), list 19 (IdSys HUD / 2D + what follows it) 9.3, characters 13 6.8,
Filter00 1.5, all effects ~1.0 (fire 0x48 0.5, overlay 04 0.4). CPU in RENDER SETUP by OT type (dev_144 cpusamp
`--tag 100+type`, 46.5 ms frame): GE wait 13.9, list 11 5.4, 13 3.6, 16 4.0, 17 2.3, 18 1.4, 19 4.5 (GX immediate
emulation: decode_verts / imm_draw / tev_eval). 25-31 % of list 11/13 samples are kernel calls. cpusamp failed since
edram4.prx (0x800200D9, kernel memory): buffer halved to 256 KB. Math (dev_143/144 builds): PS* wrappers are aliases,
small Vec ops inline (vec.h), C_MTXInverse on the VFPU (self-check 1e-6).

2026-11-20, effect fill cut (dev_141, same spots as dev_140):
- Colour buffers 5650 with ordered dither (`framebuffer.h` RE4_FB_PSM): half the bytes per blended pixel, 544 KB more
  VRAM (texture arena 2256 KB on 4 MB). No destination-alpha blend factor in the village or the manual (probe).
- The game's frame-start full-screen quads (additive sky fill, depth reset) fold into the frame clear (`clear_absorb`,
  gameplay frames only: codec/manual/menus draw full-screen quads in a scissor box). 2D fill 522k -> 261k px/frame.
- Particle cap: blended 3D quads (<= 4 verts, no z write) over 1/4 screen fade out, gone at 60 % (gameplay frames).
- Device: village spot (42697 tris) 19.0 -> 21.9 fps, CPU 29.2 -> 29.6 ms, GE wait 23.2 -> 15.8 ms; title 18.0 -> 24.0 fps,
  GE wait 36.2 -> 22.2 ms. Village A/Bs drift with fps (the script's camera is elsewhere at a lower fps): compare the
  steady 42697-triangle spot only. User reported codec/manual glitches before the gameplay-only limit; not seen after in
  PPSSPP, codec screen not re-checked.

2026-11-20, 4 MB eDRAM in the normal launch:
- The boot stub loads `edram4.prx` (port/devtest/edram4, kernel module) from the game folder before re4.prx; boot.txt logs
  `edram4.prx load .. start ..`. package.sh and snap.sh copy it. Missing or refused: 2 MB as before. Loading works from
  the stub on ARK (dev_140, no PREMOD).
- On 4 MB the texture arena grows by 1 MB (688 -> 1712 KB, `VT_EXTRA`); geometry gets the last 1 MB (was 2 MB; full).
- dev_140 vs dev_134 (village, frames 2640-3240): 17.6 -> 19.0 fps, CPU 37.9 -> 29.2 ms, GE wait 18.8 -> 23.2 ms;
  resident textures 1518 KB, full 0 (was 67 misses/frame). Title 16.8 -> 18.0 fps, GE wait 39.5 -> 36.2 ms. Main-RAM
  texel reads were slowing the CPU's cache misses. The GE is now the limit: effects fill 1.31 M px 3D + 0.52 M px 2D per
  frame (~14 screens).
- Effect textures: swizzled (PPSSPP village count per frame: ~10 swizzled, 2 DXT, ~1 linear where the height is not a
  multiple of 8). Not a cause.
- SM64-port ideas checked: GE stall updates are already batched (16 per frame, KICK_EVERY 6); vertices already come from a
  per-list pool and offline CALL fragments, and the GE transforms (no CPU triangle loop). No gain expected.

2026-11-20, effects back on (fire, smoke, screen filters):
- Converter: `conv.py` `eff_scripts` / `esp_seq` / `esp_path` / `ear` swap the EFF script tables (est/sst/path, cEspSeqHead
  0x30 + cEspSeqTbl 0x12C records, PATH_UNIT 0x28, EAR area tables). `esp.h` / `espgen.h` unions reordered to match.
  The eff_sys.cpp estRegist cut in prep.py is gone. Disc: `build/disc_snd` (device snapshots now link it, snap_tpl).
- Device hang at the title (dev_124..132, black screen, 0 tris): the effect code ran on the old unconverted
  `build/disc_snd` data. Fixed by the disc_snd link (dev_133 passes). `glue_memmap("heap switch")` (gx.c) removed too:
  it was where the hung thread sat (memmap.c stack scan); memmap now skips stacks outside user RAM.
- Device cost (dev_133, village frames 2640-3240): 14.7 fps, GE wait 26.9 ms. Cause: full-screen 2D passes, 7.5
  screens of fill per frame. Three sample GXCopyTex destinations (blur/glow from an EFB copy, never made: stale
  memory); now skipped in `imm_texture`. Also skipped: draws that write nothing, alpha-0 fades. The `imm:` line now
  logs fill (bounding box px, 2D/3D) and skipped draws. Left: the game's sky fill (fog colour, z ALWAYS) and a
  depth-only clear quad, both full screen.
- Device A/B (village script): no immediate draws (gxdbg 10, dev_135) title 29.9 fps / GE wait 0, village 24.5 / 8.8;
  effects on (dev_134) 16.8 / 39 and 17.5 / 18.8. gecycle 6 (no fill, dev_136): GE wait 0 everywhere, so the effect
  cost is pixel fill. texprobe (dev_137): title GE 39 -> 21 ms (texel reads from main RAM); the VRAM texture arena is
  full (688 KB). Added a 192 KB VRAM ring for immediate-path textures (`vram_imm`): no gain at the title (dev_138,
  38.7 ms). Per-draw GE timing with sceGeListSync(id, 1) polling does not work on the device (never reports the stall:
  100 ms per draw, dev_139 killed). Next: time draw groups with a GE signal/finish instead.

2026-11-19, ground holes and missing tower in the village: the triangle budget (`nr_budget_frame`, nr.h) scaled
`dl_far` and `dl_far_prop` down to 0.10, which culled ground parts, buildings and the tower. Fix: the budget now moves
only `dl_lod_dist` (floor 2000). Ground, buildings and villagers are back (PPSSPP vil3), but the village is still
52-57k triangles at the LOD floor, over the 48k budget. Audio: game-side `mus`/`snd` show 0 underruns and 0 late; the
underruns heard in PPSSPP come from host speed (63-79 %) under that load.

2026-11-19, GE immediate path restored (gx.c, "immediate path"): `GXBegin` batches are captured again
(psp_prelude.h `re4_wg` writes big-endian to `re4_gxw`), decoded on the CPU (per-batch attribute table), TEV reduced
to texture x one colour, drawn with VIEW/MODEL identity. GXEnd is inline, so the next GX call (GXC macro) draws the
pending batch. Textures only from offline data (`tex_bind_pair`, `tex_bind_native`, `tex_bind_side`); a miss skips the
batch and counts in the `imm:` line. Native entries call `imm_leave()` to restore their state once per run. Memory:
nr.h `dl_trim` frees the unused paths of plain meshes at their first draw (village 4.9 MB, heap in use 12.8 -> 8.6 MB,
`RE4_HEAP_KB` 10240).

2026-11-19, memory with sound on: the village crashed with `OSCreateThread: 80020190` (no memory for a 128 KB task
stack; 90 KB of the user partition was free). Cause: sound on holds 9 ARAM pages instead of 3 (pages 0-5 = ~5 MB of SFX
banks; 13-15 = the game's 3 MB heap swap), 5 of them in the user partition. `port/glue/memmap.c` now logs the user
partition map at every heap switch and on a fatal error (blocks, free holes, C heap use, stack peak per thread, ARAM
fill). Fixes (PPSSPP, village: partition free late 90 KB -> 5.8 MB, 30 fps, SFX + music playing):
- C heap 12 MB -> 9 MB (`port/pspsys/heap_kb.h`; peak malloc arena 7.4 MB in the village; other rooms not measured).
- Stacks (measured peaks: game 4 KB, tasks 3 KB, audio 1 KB): game 1 MB -> 256 KB, re4_task 128 -> 32 KB, re4_snd /
  re4_ax 64 -> 16 KB, re4_dvd 64 -> 32 KB, main 256 -> 64 KB. memmap warns past half use.
- Image 8104 -> 7515 KB: `-ffunction-sections -fdata-sections` + `--gc-sections` (build/link/linkfile_gc.prx = the
  SDK script with KEEP on the import/export tables), -240 KB; REL modules at `-Os` (build.py `mod_opt`, env
  `RE4_MOD_O2=prefix,...` keeps chosen modules at -O2), -336 KB. Device CPU effect of -Os not measured yet.
- mus.c frees a player's 64 KB of buffers when its stream closes.
The ME clipper (me.c) arena is now the tail 64 KB of each vertex pool (no extra memory); ME_RING 32.

2026-11-19, dark scenery fixed: r101 ground was lit at half brightness (17.4 vs ~40). Cause: `nr_plain` (nr.h)
switched lit coloured meshes to the offline unindexed streams (UV16/XYZ16, no normals) and cleared the normal bit
in VTYPE, so the GE lit them with no normals. Fix: meshes with normals (flags 1) keep `vb_plain`. Unindexed streams
stay in use only for unlit meshes. The device cost of the indexed path is not measured.

2026-11-19, device frame budget (village script, frames 2640-3240): dev_98 (lighting fix) 15.2 fps vs dev_97 18.9.
The profiler kept only 12 names and dropped the game-logic marks; `NPROF` in gx.c is now 24. dev_99 (same code + NPROF)
14.6 fps = 68 ms/frame: Render() OT execution 21.4 ms CPU + 12.8 ms GE wait, EmMgr.move 11.4, objTrans 6.9,
Player 6.5, CameraMove 2.7, IdSys + effects 2.4, scenario/objects/rest 3.3. dev_100 (`gebusy.txt`): GE busy 53 ms/frame.
CPU (~55 ms) and GE (~53 ms) are each over the 33 ms budget. New since dev_97: the guard-band clipper (`nr_clip_part`
+ `nr_pd`, ~11 % of CPU samples, ~1000 parts / 120 frames). Not split yet: how much of the GE rise comes from the
lighting fix's indexed path.

2026-11-19, enemy and draw-submit fixes (device, same script/frames). cpusamp now tags samples by phase (scratchpad word
0x00013FFC: 1 + last ProcessTickGet index, 100 + OT type inside ExecOt; `cpusamp.py --tags`, `--tag N`).
dev_102: effect deletes (`EspDelete`, called per enemy per frame) walk a sorted live-slot list (esp.cpp
`EspLiveEach`) instead of every 0x150-byte slot; `RotMatrix` uses one VFPU sin/cos (`glue_sincos3`). EmMgr.move
11.3 -> 10.3 ms, fps unchanged (14.6). dev_103: `nr_clip_part` computes one outcode per vertex instead of 5 plane
tests per triangle corner (identical clip counts in PPSSPP): draw submit 35.5 -> 31.3 ms, 14.6 -> 15.5 fps.
dev_103 draw submit (31.3 ms): GE wait 13.6, per-part GE commands 4.5, guard-band clipper 4.3, lighting 2.5,
model walk/cull 2.1, skinned characters 0.8, other 3.5. Enemy animation math (Hermite, bone matrices) is ~2.5 ms.

2026-11-19, GE time per draw kind (`gesig.txt` + `gebusy.txt`: a GE SIGNAL at each change of OT type / ExecOt
function / draw kind, stamped by the signal interrupt; gx.c `gsig_*`, kinds set in nr.h). dev_104: GE busy 54 ms/frame
(46k tris). dev_105 adds `gecycle.txt` = 6 (1-pixel scissor, no fill) -> 35.5 ms, so vertex/setup 35.5, fill 18.5.
All game draws go through `ModelRender`. Per kind (total / of it vertex): room static models (list 11) 23.5 / 10.2;
skinned characters (list 13) 12.5 / 12.3; room skinned (11) 7.3 / 5.9; list 16 static 3.8 / 1.0; list 13 static
2.3 / 2.2; near-plane clipped parts (11) 2.3 / 2.1; list 17 skinned 2.1 / 1.8; rest < 0.5. Skinned = 22k tris,
1.17 MB GE fetch/frame, drawn as indexed triangle lists (3 vertex transforms per triangle, the GE has no post-
transform cache). PPSSPP cannot time this (signals land out of order there); device only. The `frame start` label
(~34 ms) is GE idle before the frame's list is kicked, not work. ot_type 7 models are queued twice (lists 17 and 11)
but draw disjoint parts (be_flag 0x08000000 / info 0x40): no double draw.

2026-11-19, GE per-vertex costs measured on the PSP-2000 (`port/devtest/gebench`, `ldstart host0:/gebench.prx`, output
`build/run/gebench.txt`; copies `gebench_1/2.txt`). Port vertex format (u16 uv, s8 normal, s16 xyz, u8 weights), 333 MHz:
indexed list from main RAM 191 ns/vertex, indexed from VRAM 99, **unindexed 40** (strip or list); +~50 ns per bone weight
(unindexed 1/2/4/8 weights: 65/115/215/416); point lights ~60 ns each (unindexed 2/4 point: 165/275), directional
lights ~free (4 directional: 60); draw overhead ~0.3 us; 8 bone matrices ~1 us. Indexed fetch and point lighting are
each a ~190-280 ns floor and hide one another: the table predicts the frame's 35.5 ms vertex time (124.8k verts x ~277)
and dev_107/108 (-5 / -8 ms). GE point-light attenuation clamps at 1 on hardware (k0 < 1 does not brighten): the
overbright copies stay. Probes dev_106 (blend off): 0 ms; dev_107 (no light copies): -5 ms; dev_108 (GE lighting off):
-8 ms; dev_109 (gxdbg 40) void (no effect on the native path). `gedump.txt` logs a GE list walk every 120 frames
(gedump.h); `genolight.txt` / `nocopy.txt` are the lighting probes. Fixes: (1) point lights far from the draw's
bounding sphere (radius / distance < `lit_dir_thr` 0.25, `litdir.txt` overrides, 0 = off) go to the GE as directional
lights with the falloff at the centre (gx.c `lit_bound`): village point-light vertex work 323k -> ~170k, image unchanged
(PPSSPP diff 0.04/255). (2) Rigid unindexed streams keep the normals (14 bytes, stride in the header's prim words) so
lit meshes use them (`nr_plain`); before, 99.8 % of the verts were drawn indexed. (3) Skin batches unindexed (vertices
in draw order, SkHead word 2 = 1; `GEMODEL_SKIN_UNINDEXED=0` = old).
Device dev_110 (all three, village frames 2640-3240): **18.2-19.4 fps** (dev_104 11.3), GE busy 54 -> 3-6 ms/frame,
47k tris. Now CPU-bound: the osd CPU figure rose 33 -> 46-52 ms.
2026-11-19, the CPU rise explained (device, same script/frames; the game is deterministic per frame: same tris at the
same frame across runs). (1) ~5 ms: draw distance. dev_104 sat at far scale 0.35, dev_110 at 0.68 (14k vs 9k nr
instances per 120 frames): with the old geometry more frames went over 48k tris, each shrinking the scale; now one 60k
peak shrinks 1.0 -> 0.68 and the tris then stay under budget. dev_112 (`farscale.txt` 0.35 pins it): CPU 49 -> 44,
21.4 fps. (2) ~4 ms: no idle time in the frame. dev_113 (`fdelay.txt` 40000: a 40 ms idle sleep at the frame end,
counted as ge wait): CPU 44 -> 40 at the same frames (cause not isolated; cpusamp shows no other thread's code).
(3) ~1 ms: the new light code (`ge_lit_set_impl` + `lit_bound`). Not GE bus contention (dev_111 `gesync.txt`: no
change). Change kept: the far scale grows only while the frame makes 30 fps (`swap_dt_us`, nr_budget_frame); dev_114
shows it does not lower the village's 0.68 (that is the start value after the shrink).
2026-11-19, draw distance capped at 25000 units (user: no growth; re4dc's "Full" distance; nr.h `NR_FAR_CAP`, small
parts 18750; the triangle budget can still shrink below it). Village fog is -7075..175030, so the game's own fog barely
fades at 25 m, but the PPSSPP shots with the cap look like the uncapped ones (village enclosed, backdrop kept).
dev_115 (gebusy): **21.2 fps** (dev_110 18.5), CPU 49 -> 43.5 ms, 9.5k instances/120 frames (was 14k). A fog ramp that
reaches 100 % at the cull distance (re4dc's trick, gx.c `fog_fit`) exists as `fogramp.txt` but is off: the sky dome is
an ordinary depth-writing room object inside 25 m and turns solid fog colour. Not checked yet: the lake rooms (r10b,
r11a, r11b; re4dc exempts them) and other open rooms for pop-in at 25 m. No distance-based update-rate reduction is used
(user rule); the `Frame_cnt & 1` alternations in doors / racks / effect generators are the original game's.

2026-11-19, CPU shaves (device, same script/frames, gebusy). dev_117: `nr_clip_part` outcodes branch-free (sign bits of
the five plane distances, k-scaled planes in locals; same clip counts), CPU 43.5 -> 42.4 ms, 21.7 fps. dev_118:
`MakeWeightPalette` blends on the VFPU (trans.cpp `__psp__`; 2530 -> 1832 samples, the rest is the store stall into
the uncached-to-be palette), ~42.3 ms. dev_119: `ObjHitCheck` (camera rays, flag 1 = box bodies only) walked ~250
ObjMgr works 5 times a frame for ~3 box bodies (1.1 ms, cache misses); now the box bodies are collected once per frame
(key: `Frame_cnt`, list head, `re4_unit_link_gen` bumped by `cUnit::setNext`) and rechecked on use; a side-by-side
self-check gave 0 mismatches in 5400 calls. Leon's "elbow to the screen edge" after a hit: a palette probe (bad
bone words, out-of-range matrix indices) found nothing over the hit and death; not reproduced since (user: looks good).
More scans removed (each with a temporary side-by-side check in PPSSPP, 0 mismatches): dev_120 `EspMove` / `EspTrans`
walk the live-slot list (`esp_next_slot`) instead of all 1024 slots, and `eprintf_main` skips formatting with
`debug_mode` 0; dev_121 `IDSystem::unitTrans` (HUD, O(n^2) child search) uses per-pass child lists built in `trans()`;
dev_122 `EfmDelete` keeps the list of id 4/5/9 slots (rebuilt when `re4_unit_link_gen` changes; ~2 calls a frame over
309 slots) and `sqrtf` / `__ieee754_sqrtf` are `sqrt.s` (newlib's was a bit loop; bit-identical). Device osd CPU
dev_118 -> dev_122 per window: 43.9 -> 41.3, 42.3 -> 40.2, 44.3 -> 42.2, 43.2 -> 40.6 ms (~-2.3 ms), fps 21.3 -> 21.8.
dev_123: `SINF` / `COSF` (game) and libm `sinf` / `cosf` on the VFPU (`vsin.s`; within 3e-6 of double sin/cos to
+-32 rad, 7e-7 to 1000 rad with a two-part 2 pi reduction; the pad script follows the same path, same triangle counts),
`cRoomData::getRoomSavePtr` memoised per room (constant table). Device dev_123 vs dev_122: 41.3 -> 40.7, 40.2 -> 38.9, 42.2 -> 41.0,
40.6 -> 37.2 ms; fps 21.8 -> 21.9-22.2. dev_118 -> dev_123: about -3 to -6 ms CPU per window. Keep each run's samples: `cp build/cpusamp.bin
build/run/dev_N.samp` (the next run clears it).

Native offline batch coalescing preserves all628Leon/enemy parts while reducing draw records23–24%;
both resulting packages pass the real PSP reader. Game integration/performance remains pending.

**Not achieved.** The expanded native room/enemy branch measured **18.90 fps** on hardware (dev_97; native VRAM residency),
with no detected allocation/draw faults; the older partial-native dev_93 measured21.08fps. CPU/GE costs
increased with migration and remain optimization work;
the older dev_90 baseline was 23.12 fps with different assets/targets. Selective image prefetch removed
heap exhaustion and reduced peak heap to 9,542 KiB. [docs/performance.md](docs/performance.md)
records exact experiments. Runtime GX FIFO capture is removed, but legacy model/TPL metadata and hashed
sidecar lookup remain and must be replaced. Native model/material/texture packages and a bounded C reader exist. The standalone reader passed
on real PSP for 278 models, 191 texture sets and 661 images; 34 host tests pass. Archive-scoped model IDs are embedded in all three sample CPU files. Game model infos now acquire shared
native records and release them on destruction; package registration and Leon record acquisition passed
PPSSPP smoke checks. Native texture-set IDs are embedded in all three samples; model infos now acquire/release shared sets.
Pixel/CLUT prefetch now runs at model texture registration with shared record ownership and tested
failure cleanup. Supported native model/material records now draw through the game-integrated consumer (static room
mesh smoke has nonzero drawn parts). Advanced materials still use the old consumer during migration.
Full-room memory budgets, complete material parity, visual validation and hardware timing remain incomplete. Direct native mesh submission passed four real PSP rigid/skinned near/far pixel checks; this is still a standalone component. Native layered alpha/tiled mip handling
also remains work. This is not a new game FPS result. Audio is deferred to custom ME ownership.

## Build

```sh
port/tools/setup.sh                    # toolchain / data checks, build/bin helpers, PPSSPP GAME/RE4PSP links
python3 port/tools/build.py -j 10      # prep + manifest + compile + module links + build/obj/game_all.o
python3 port/tools/link.py             # PSP link -> build/link/re4.prx + EBOOT.PBP (64 MB mode)
port/tools/run.sh -l 120 NAME          # install in PPSSPP, run 120 s, log build/run/NAME.log, screenshot build/run/shot.png
port/tools/package.sh                  # asset-only memory-stick package: build/psp + files.sha1
```

The memory-stick package loads directly from its `disc/` folder. The
packager writes `disc/files.idx` and small headers for the game's
statically linked modules. The GameCube image path is available for
existing development setups.


Needs the pspdev toolchain in `~/pspdev` (GCC 15), PPSSPPSDL.app, Xcode command line tools (Swift helpers in
`port/tools/mac`), optionally Dolphin for reference screenshots, and your own G4BE08 disc 1 image
(`~/Downloads/re4_g4be08/disc1.gcm`, or `RE4_GCM=`). Converted data: `python3 port/tools/conv.py IMAGE.gcm`.

## How the decomp becomes PSP code

- `port/tools/prep.py` copies `decomp/src` + `decomp/include` to `build/tree` with mechanical rewrites:
  register pins (`asm("r31")`) dropped, `fabs`/`frsqrte` asm -> builtins, empty `asm("")` scheduling hints -> no-ops,
  `.section` asm removed, GQR setup removed, paired-single single-value loads/stores (`psq_l`/`psq_st`, qr2 u8, qr5 s16)
  -> casts, the locked-cache address 0xE0000000 -> `re4_lc`, GCC 2.95 asm-label names -> GCC 15 names, the decomp's
  libc headers wrapped in `extern "C"`; plus small literal patches (`PATCHES`) and whole-function replacements
  (`port/tools/func_patches.py`: SQRTF / SINF / COSF / LIMIT_ANGLE, the skinning loops CalcSk1_x / _x2 + GQR6,
  DLL_Link / DLL_Unlink). `port/src/` and `port/include/` override or add files (e.g. the yz2 decoder in C).
- `port/tools/manifest.py` takes the unit lists from the decomp's own config: 349 main units, 105 REL modules
  (338 units, each compiled with `-DREL_MODULE=<mod>`). Left out: `src/lib` (SDK, CRI, C runtime), the game's bundled
  C library (`game/*.c`, the PSP newlib replaces it), the debug editors (Tools, t_*).
- REL modules are linked into the program: each module is one relocatable with its own private copies of shared
  objects; symbols another module or the program uses stay global in the first module defining them; entry points are
  renamed `<mod>__prolog` etc. `port/src/psp/rel.cpp` + the generated `build/gen/rel_table.c` replace OSLink: the game
  still reads the REL image out of its archive, DLL_Link finds the linked module by the header's id.

## GameCube memory map on the PSP

- No GameCube RAM image (2026-11-13; before, `re4_gcram`, a 21.7 MB array for 0x80350000..0x81800000). Two blocks are
  taken from the user partition at start (`port/glue/os.c` `re4_bufs_init`):
  `re4_m_low` (640 KB) = DVD buffers 0x80350000 / 0x80360000 and sound data 0x80370000;
  `re4_m_main` (18.8 MB) = option 0x807AC000, player 0x807EC000, weapon 0x80904000 and the main heap 0x80974000..
  0x817F4000 + `RE4_HEAP_EXTRA` (2 MB more heap than the GameCube), with the IPL font addresses (0x816D3100 /
  0x817D3EE0) inside it. prep.py still turns the constants into `RE4_GC(addr)` (psp_prelude.h), which now picks the
  block. The GX FIFO (0x803F0000), the XFBs (0x80460000) and the GameCube core window (0x80578000) do not exist on
  the PSP: those addresses map to `re4_m_low` and are only passed around (GXInit, VISetNextFrameBuffer ignore them);
  the core archive has its own buffer (`re4_core_buf`). PRX image bss: 24.5 MB -> 2.8 MB. Device (dev_58): boots and
  plays the village, heap 15.5 MB (peak 12.7), 8.4 MB of user RAM free.
- `re4_gc_lowmem` stands for the OS low memory at 0x80000000 (bus clock 162 MHz at +0xF8).
- Pointer tests: `0x82FFFFFF` -> `RE4_PTR_HI`, comparisons against `0x80000000` -> `RE4_PTR_LO` (PSP user RAM
  0x08000000..0x0BFFFFFF), `VALID_PTR` likewise; `(s32) x < 0` style tests -> `re4_s32(x)`, an overload that keeps
  the meaning for numbers and answers "a real address?" for pointers (psp_prelude.h).
- Ordering tables (PS1-style AddPrim lists in libgpu.cpp, act_btn, block, sce_sys, sce_at): the GameCube marked an
  entry by its address' bit 31 and decoded with `| 0x80000000`; the port sets the mark explicitly in AddPrim and
  decodes with `& 0x7FFFFFFF`.
- For the glue: OSGetArenaLo/Hi return the bounds of `re4_m_main`; the game itself puts heap 0 at RE4_GC(0x80974000)..
  RE4_GC(0x817F4000) and expects OSInitFont to write the font at RE4_GC(0x816D3100) (or 0x817D3EE0).

## Minimal glue (port/glue, until the real glue layer replaces it)

`link.py` builds `port/glue/*.c` into the program unless `--glue DIR` is given. OS (lock = recursive LwMutex for
OSDisableInterrupts, reports, arena, time at the 40.5 MHz GameCube timebase, stopwatches, caches), threads (OSThread on
PSP threads, priority 0x18 + p, own suspend counts; the game's coroutine scheduler relies on strict priorities),
semaphores, DVD (reads the .gcm through its FST on a worker thread: `ms0:/PSP/GAME/RE4PSP/re4.gcm`, in PPSSPP a symlink
to the disc image), VI (vblank thread runs the retrace callbacks), PAD (PSP buttons -> GC pad 0), ARAM (16 MB address
space like the GameCube, backed by 1 MB pages allocated on first write; DMA = memcpy), memory card (`card.c`), audio (`snd.c` SAS effects, `mus.c` VAG music) and movies (`mov.c`), the SDK math (C versions extracted from decomp/src/lib),
OSAlloc = the SDK source itself (`port/src/psp/osalloc.c`, the game walks its heap cells), GX on sceGu (`gx.c`, below).
The glue also fills the SDK structures the game reads back: ARQRequest, OSThread.state / suspend, the 0xDEADBABE
stack guard. Thread handover: the GameCube runs a resumed / woken higher-priority thread until it sleeps, suspends,
waits or exits, even with interrupts off; the task scheduler (pCTask) depends on it. OSResumeThread / OSWakeupThread
therefore release the lock completely and wait for one of those states (glue_itask_wait); OSWaitSemaphore marks the
thread waiting; semaphores wake in priority order. `input.txt` next to the EBOOT scripts pad presses for unattended runs (`<read no> <buttons> [frames]`).

Disc: G4BE08, the Nov 25 2004 review build the decomp is made from (two discs; `port/tools/verify_disc.py IMAGE...`
checks the disc id and main.dol / RELs against config/G4BE08/build.sha1). Disc 1 is the base; disc 2 (the island stages st3/, evd, 4 RELs, movies) is read through
`re4_2.gcm` (optional, see "Disc 2" below). The enemy / weapon / player RELs sit inside em/*.drs; the port links all module code into the program.

Sound is cut by default (RE4 Lite; sound.txt turns the effects on, see "Sound on SAS"): prep.py `sound_off` guards the 58 sound entry points (port/tools/sound_api.txt) with the
"done / nothing" answers their callers wait for, and the archive reader skips sound blocks (re4_sound_off = 1).
Effects are cut too: EspDataLoad registers an effect pack's textures and effect models (breakable boxes and other
props take their textures from them) but not its effect scripts (est / sst / path stay big-endian). Radio calls and
cutscenes are cut: r100's opening call is skipped, cDataCtrl refuses .evd files.

Three decomp functions had no return statement (GCC 15 turns that into endless loops): dvd.cpp ReadCheck,
cItemMgr::available, cEmWindow::SetBreakEsp - patched. `port/tools/ppdbg.py` = PPSSPP debugger thread dump (the
debugger: run it outside a sandboxed shell, PPSSPP cannot open its port inside one; `--samples N` repeats the running
threads' backtraces with registers).

Endianness: `port/tools/conv.py IMAGE.gcm` writes little-endian copies of the files the game parses to `build/disc_snd/`
(PPSSPP memstick `GAME/RE4PSP/disc` symlink); `dvd.c` reads a converted file when one exists (and its own length).
Converted: TPL headers, fonts, the archive containers (1 KB part headers; sound parts set to skip), container bodies
and the REL module header after them, MDT messages, SMD, BIN models (header, parts, vertex / normal / texcoord arrays,
weights, shapes; the display lists stay big-endian), FCV / SEQ motions, SAT / EAT collision, SHD, CNS, ITM, UWF (2D
layouts), LIT, CAM, TEX, EFF (textures + effect models), BLK (scenery block streaming), SMX (scenery object
parameters), AEV / ITA (scene areas and items), ETM / ETS (room props), RTP (enemy routes), SAR, EMI, FSE (areas only),
sizetbl, roomInfo. Texture data: converted to the GE's own layout in place (`port/tools/texconv.py`: CMPR -> DXT1,
CI4/CI8 -> T4/T8 with converted CLUTs, I4/I8/IA4 -> T4/T8 with fixed CLUTs, IA8 / RGB5A3 -> 4444, RGB565 -> 5650,
RGBA8 -> 8888; untiled, swizzled where the size allows), so the GE samples the game's own copy. Still blanked: EAR,
ESE / DSE / STB (sound), EVS / DRA / MAP and a few small ones; OSD is kept as is (never read). Rooms ship decompressed ("RAW" body, the
patched Yz2Decode copies it). A container entry whose tag has no converter gets its tag blanked, so GetDataExt reports
it missing instead of the game parsing big-endian data (`conv.py --tags` lists the tags seen); an entry a converter
rejects is reported and blanked the same way. Rule for GX: data in the command stream (display lists, captured
immediate vertices) is big-endian, data reached through GXSetArray is native.

prep.py rewrites for the CPU differences: big-endian byte views (`union { u16 w; struct { u8 a, b; }; }`) reversed
(not in motion.cpp, whose byte readers read the converted little-endian keys); `(s32) p < 0` "is a pointer" tests ->
re4_s32 (re4_s32p for the u32 "offset or relocated pointer" in MotionSetCore); local copies of the GameCube RAM range
test (`p - 0x80000000 <= 0x02FFFFFF`) -> PSP RAM; `new (p) T()` -> `new (p) T` (C++98 did not zero-fill; GCC wipes
fields set before the constructor, e.g. cEm::subArc); unaligned data: re4_u16u (byte loads) for the motion kind words
and key frame lists, cCtrl::work 4-aligned. The PSP faults on unaligned halfword / word loads, the GameCube did not:
more of these will turn up (PPSSPP's IR core reports them as "Alignment").

## Sound on SAS (2026-11-08)

> Historical. Since 2026-11-27: VAG music (no .at3 shipped) and an own ME worker; current state in STATE.md section 0.

Switch: `sound.txt` next to the EBOOT (nothing else; no second build). `glue_snd_init` (snd.c, called from main) then clears
`re4_sound_off`; without the file the 58 sound entry points stay stubbed as before (STATE.md section 6).

- **Data (one version).** `conv.py IMAGE1 IMAGE2 --snd` is the only converter run now: `build/disc_snd` holds the `--snd`
  `.das`/`.drs` (kept nests, little-endian tables) and `snd/*.vag|idx|alias.tsv`. The PCM part (record type 2) of every
  kept pair holds the VAG bytes, appended to the file (sndconv.py `nest_in_place`); the game's unchanged archive reader
  loads them to ARAM at `pcm_adrs`. Cause of the old `HALT main.cpp(548)`: not the nests but the port's room-buffer check
  (read.cpp patch, `fi_.length > 0x5E0000`): room files grew by their appended nests, so `glue_fatal` fired while the
  main loop waited (thread dump: `re4_task` in `glue_fatal` from `ReadAreaData`). The check now measures the body
  (header record 0). Without sound.txt `re4_sound_off` skips every sound record (`*ph += 2`). Checks with the `--snd` data
  and no sound.txt: G1.1-village-entry, G3.4-death-continue, G3.5-new-game, rooms/G3.1-4-05 all PASS.
- **Runtime (port/glue/snd.c).** AX/MIX subset of the game's ISS driver on 32 SAS voices: AXAcquireVoice/FreeVoice/
  SetVoiceAddr/Src/SrcRatio/State, MIXInitChannel/SetInput/SetPan (constant-power pan); the rest (Adpcm, Lpf, Aux, SPan)
  are no-ops. VAG frame start = (AX current address - 2) / 2; pitch = ratio * 32000 / 44100 * 0x1000; a sample that
  crosses a 1 MB ARAM page is copied. The audio thread (prio 0x13) loops `__sceSasCore` + `sceAudioOutputBlocking`
  (256 samples), reads the SAS end flags into `pb.state` (the game polls it to free voices) and runs the game's AX frame
  callback 200 times a second under the big lock. prep.py: `SOUND_NOMUS` (music, streams, door-SE file, `SndStatDisp`)
  stay stubbed (`re4_snd_nomus = 1`); `SndInit` has an SE-only variant (no stream / BGM / door tables).
- **Audible, measured (PPSSPP, 423 MHz).** PPSSPP's own audio dump (`DumpAudio = True` in ppsspp.ini, written to
  `~/.config/ppsspp/PSP/AUDIO/*.wav`; 40 MB per 4 min, delete it) of the G3.4-kill-pickup script, 235 s: total rms 2598,
  peak 32768 (932 clipped samples of 20 M before the 3/4 volume scale), rms per 5 s window up to 7061 during the fight,
  0 in the silent stretches; the game log's own mix meter agrees (`mix rms 3766 peak 32424`). 541 key-ons, 529 voice ends,
  0 `nofree`, 0 `unmapped`. Menu sounds, handgun shots, footsteps and enemy hits all start voices. Not judged by ear.
  G2.1-village-fps (same frames, village with enemies): 27.7 / 27.5 / 27.1 / 27.0 fps without sound.txt, 26.6 / 26.5 /
  26.3 / 26.3 with it (about -1 fps). Audio thread: 190-750 us per 5.8 ms round (mix + AX callback + lock waits),
  max 10 ms at room loads. PPSSPP numbers are relative; the ME benefit of sceSasCore is unmeasured (device only).
- **Device risks (not run on a PSP).** sascore is loaded with `sceUtilityLoadAvModule` (PPSSPP does not need it); the game
  heap holds ~160 KB more in a room with sound; ARAM pages 0..5 (sound region) now take the volatile partition first, the
  sub-screen pages move to the C heap (+4 MB at most); the audio thread takes the big lock 200 times a second.
- **Rebuilding build/disc_snd.** Whole-disc `conv.py disc1.gcm` first (about 10 min; it cuts the nests), then
  `conv.py disc1.gcm disc2.gcm --snd` (about 13 min; rewrites the 236 sound-bearing `.das`/`.drs` and writes `snd/`). A
  default run after `--snd` undoes the sound (the game still works, silent). The random-SE table (block word 1,
  `seRandomCheck`) is swapped by `sndconv.le_random`: left big-endian it was a wild pointer, which killed PPSSPP's JIT
  (this build has no exception handler, so any bad emulated access is a host SIGSEGV; the IR core reports it).
- **Log.** Every 5 s: `snd: 5s: keyon N end N cb N active N nofree N unmapped N | mix rms R peak P | thread us avg A max M`,
  and `snd: on VOICE from ARAM frames ... ratio cB pan` for the first 200 voices.

## Real-PSP audio test: SAS + ATRAC3 (2026-11-11, PSP-2000, ARK 6.61, PSPLink, 333 MHz)

> Historical: ATRAC3 music was replaced by VAG on 2026-11-27.

History: the test program (`port/devtest/sndtest.c`) was deleted in the 2026-11-20 cleanup; SAS + ATRAC3 now run in the game
(`port/glue/snd.c`, `mus.c`). The user listened: "music and sound sounds perfect".

Measured on the device (all from the log, not by ear):
- Modules: `sceUtilityLoadAvModule` AVCODEC, ATRAC3PLUS, SASCORE all return 0; `__sceSasInit(grain 256, 32 voices, stereo, 44100)` 0;
  `sceAudioChReserve` twice (256-sample and 1024-sample stereo channels) fine.
- SAS: `__sceSasCore` per 256-sample grain (5.8 ms): 163-260 us typical (avg 185-255), max 310 (1.9 ms once with 8 voices + ATRAC
  running). That is 3-4.6 % of a grain on the calling thread, rest on the ME. `sceAudioOutputBlocking` period 5803 us (exact
  256/44100), range 4.35-5.9 ms. 8 simultaneous voices: avg 268 us, max 874 us.
- SAS pitch = rate * 0x1000 / 44100 is right: end flag came 4713 ms after key-on for a 4710 ms sample (rate 32000, pitch 0xB9C), 267 vs
  261 ms and 151 vs 145 ms for short samples, 16 kHz sample correct too. Loop voice (VAG flags, `SetVoice(...,loop=1)`) ran past its
  7.3 s length for 12 s. `SetSimpleADSR(0x80FF, 0x1FEE)` as in snd.c works. VAG samples loaded from host0 aligned 64 are accepted.
- ATRAC3 (the converter's LP2 132 kbit/s .at3): `sceAtracDecodeData` 1024 samples per call, 654-1008 us (avg 770-820 us) = 3.4 % of
  the 23.2 ms frame time on the calling thread; the whole process measured 1.7-2.9 % busy (idle-thread counter, 5 s windows), because
  the call mostly waits for the ME. `sceAudioOutputBlocking` of 1024 samples every 23.22 ms (22.4-23.3). 30 s of music + one SAS effect
  per second: 1293 frames, no error, no underrun, total CPU 2.9-6.6 %. Music alone: 1.7-1.8 %.
- ATRAC loop: `sceAtracGetBufferInfoForReseting(id, S)` + memcpy of `uiWritableByteFirstBuf` bytes from the file at
  `uiReadPositionFirstBuf` + `sceAtracResetPlayPosition(id, S, bytes, 0)` returns 0 and `sceAtracGetNextDecodePosition` is then exactly S
  (88200 tested), 3 wraps. Cut the last frame at the loop end (keep = loop_end - pos) and refill from the reset frame: no gap in the
  decoded sample count. (Clicks at the wraps not judged separately; the user heard no fault.) The whole-track wrap (0..end) was not
  reached in this run: the clamped end (379822) is below the index loop end (379981); clamp loop_end to the fact count.

Lessons (each cost a run):
1. **Fact count.** The PSP returns 0x80630008 (BAD_DATA) from `sceAtracSetDataAndGetID` when the RIFF `fact` sample count is above
   frames*1024 - 1105 (frames = data bytes / 384). The converter writes frames*1024 (e.g. 380928 for 372 frames: rejected; 379823: accepted;
   378880 accepted). Fix in the converter (write fact = frames*1024 - 1105; bytes 0x3c..0x3f of these files), or patch the in-memory copy as
   the deleted sndtest did (`run_at`). fmt coding-mode bytes must stay as written (0, 0, with [10-11] = 1): setting joint-stereo flags gives 0x80630006.
2. **Streaming refill.** Refill on every frame with whatever `sceAtracGetStreamDataInfo` offers (even less than 384 bytes at the ring end:
   308 was seen), `memcpy(writePtr, file + readOffset, n)`, `sceAtracAddStreamData(n)`. A threshold (8192, then 384) starves the ring at the
   wrap and `DecodeData` fails with 0x80630023 after about 2 buffers (338 frames). Buffer 65536 for a 384-byte block worked.
3. **Modules first.** Load AVCODEC, ATRAC3PLUS and SASCORE with `sceUtilityLoadAvModule` before the first call; the imports (libpspsascore,
   libpspatrac3) bind afterwards without trouble. Link `-lpspsascore -lpspatrac3 -lpspaudio`.
4. **Alignment.** 64-byte aligned buffers (`memalign(64,...)`) for VAG data, `SceSasCore`, the SAS output buffer and the ATRAC buffer.
5. **Threads.** The ATRAC decode thread at priority 0x18 and the mixer on the main thread (0x20) kept 5.8 ms / 23.2 ms periods with no jitter.
   Mix and key SAS voices on the same thread (no lock needed); sceSas calls are not meant to be made from two threads at once.
6. **Latency.** Output period = grain (5.8 ms); sceAudioOutputBlocking keeps about two blocks queued, so voice-to-ear delay is about
   2 grains (~12 ms) plus the SAS envelope attack. Not measured acoustically.
7. **Stale instance.** Starting a second `ld` while the first still runs fails with 0x80020190; PSPLink `ld` of a user PRX works with host0 paths.
   Returning from `main` leaves PSPLink alive; `sceKernelExitGame` is only used off host0.

Path B (own ME mixer, kernel call, native DSP-ADPCM): not needed. Path A met every number above with large margins (SAS < 5 %, ATRAC ~2 %).

Comparison for the record (B not built): latency same class as A (set by the output block); CPU: A already below 5 %; ME time A: not
visible (firmware); quality: A re-encodes DSP to VAG (lossy, median SNR 32 dB, user: sounds perfect) while B would keep the DSP data bit-exact;
effort: A done, B several runs plus kernel risk (kubridge, sleep, ME owner gone for ATRAC/SAS); AX features SAS lacks (ITD, aux reverb
sends, exact SrcRatio filtering) are cut already and not missed. Recommendation: keep A.

Suggested changes (only suggested; snd.c and the music player belong to others):
- snd.c: the SAS path is validated as is. `glue_snd_init` already loads SASCORE before `__sceSasInit` (good). Keep GRAIN 256. Move the AX frame
  callback or not as is; its 200 Hz cadence costs nothing measurable. Add AVCODEC + ATRAC3PLUS loads next to SASCORE for the music player.
- Music player: use `sceAtracSetDataAndGetID(buf, 65536)` with the file head, decode on its own thread at priority 0x18 into
  `sceAudioOutputBlocking` (1024-sample channel), refill each frame as in lesson 2. Read the file from the stick in the same thread in
  64 KB chunks only when `avail` allows (the old sndtest read from RAM: stick latency not tested). Loop with GetBufferInfoForReseting +
  ResetPlayPosition as above, scaled loop points (rate 32000 -> 44100). Fix the `fact` count (lesson 1) in the converter first.
- Converter (`sndconv.py` convert_bgm, `avconv.py`): write fact = frames*1024 - 1105 and clamp the index.tsv loop_end to it.


## For the SDK glue layer

- `build/stubbed.txt`: the names currently stubbed (SDK, CRI, debugger host calls `PC*`). `link.py --glue` links real
  ones instead.
- Locked cache: the game's 0xE0000000 scratch is `unsigned char re4_lc[16384]` (`port/src/psp/lc.cpp`); LC* calls
  must work on it.
- OSLink / OSUnlink are not called any more (static modules, see above). Module constructors run at program start.
- Data: the game parses little-endian copies made by `port/tools/conv.py` (see above); the glue's DVD layer must keep
  reading `disc/<path>` first (and report that file's length).

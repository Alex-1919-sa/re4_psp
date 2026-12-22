# Occlusion culling in r101: how it works, how it was checked (2026-12-22)

**State:** on by default (`nooccl.txt` = off). Only r101 has an occluder file; other rooms cull nothing and pay nothing. Next rooms: `lod_export.py` + `occl.py` for each, ask
big boss first (room data).

- **Bake** (`port/tools/occl.py`): every opaque part simplified (60 mm), flat patches of 2 m2 and more kept, edges <= 4 m near the walkable floor -> `occl/r101.occ` (OCC2).
- **Per frame** (`port/glue/occl.c`): the GE draws the patches, front sides only, into a 128 x 64 depth map; the ME closes one-pixel holes and builds the pyramid.
- **Tests:** scenery parts and cells and whole models line of sight by line of sight (`port/glue/occl_box.h`, VFPU; plain C twin compared at every start: `occl: box test`);
  characters also bone by bone (150 mm); objects by their own size; effect sprites as spheres. Visible scenery is tested again after 5-8 frames.
- **Results on the PSP** (all with `kick.txt` 120, one GE kick a frame, still a switch, not the default):
  r101 house, slow view 23.4 -> 28-29 fps; x -7646 z -12445 yaw 38: 28.0 -> 29.1-29.4. Village walk, 16 stops: off 28.15, on 27.70 fps (25.2k -> 18.7k triangles): no gain outdoors,
  the difference is within what the walks vary by. 30 is not reached everywhere.
- **Checks** (run all after a change): `occl_box_test.py` (Mac, random boxes); `device/walk.sh` with and without `nooccl.txt=`, then `debug/walk_diff.py` (pictures) and
  `debug/occl_verify.py` (people and objects in sight; blind for scenery). The walk found a missing house wall that nothing else had: the back of an outer wall counted
  as an occluder, though the game does not draw backs. Ganados stand elsewhere in every walk; look at the pictures.
- **ME start:** 20 of 20 test starts and every run since are good (docs/me.md rule 11a).
- Not checked: PSP-1000, other rooms with the ME start fix beyond r101, cutscenes with culling.

Everything below is the working log of the day, oldest findings last; some of it is superseded by the above.


## Update, later on 2026-12-22 (read this first; it corrects the sections below)

**User rules:** bake offline whatever can be baked, and **ask before changing anything about the room data** (that includes
`occl/rNNN.occ` and `pvs`). **`gecycle` is banned on the PSP** (STATE.md "Device safety"); the probe table below was made with it: do
not repeat it. One run hung at "Starting..." and needed a power cycle; cause unknown, the same build booted fine afterwards.

- Runner: `port/tools/device/spot.sh SNAPSHOT TAG [switch.txt=value ...]` (one boot to the spot, averages, timeouts).
- **Finding 3 answered:** kicks cost 0.16 ms a frame. The lost time follows the GE: RENDER SETUP 18.8 ms normally, 10.5 with the GE held
  back; with `kick.txt` = 120 it moves into EmMgr.move (7.7 -> 12.5) and the frame is ~2 ms shorter (one run, village not tested). Same as r208 in
  docs/performance.md (December 19): GE vertex fetch slows every CPU cache miss, so hidden geometry costs GE and CPU time.
- **Why occlusion hid little:** 113 of 201 boxes were "visible" because they crossed the map's edge; the floor under the camera was
  dropped by the GE; single-pixel cracks kept large boxes alive. All three fixed (`map_covers`, `draw_clipped` in occl.c, `occl_px` in me_task.c).
- `r101.occ` has a new format (OCC2: chunks, unindexed, edges <= 8 m, far 24 m), regenerated in build/disc_r2 and build/disc_act. An older
  EBOOT with `occl.txt` logs "bad file" and draws everything.
- Result with `occl.txt` (two runs each): 25.4k -> 18.2k triangles, CPU 38.5 / 38.5 against 39.9 / 38.6 off, GE wait 0.4 (was 2.9).
  Break-even: the pass costs 2.5 ms CPU, 2.4 of it clipping 455 near triangles (`occl: pass` log line).
- Run-to-run noise at the spot is ~1.5 ms (enemies push Leon): always repeat both sides.
- Not done: look for pop-in or holes with occlusion on, village route.
- **Boot hangs**: the ME's start, not the occlusion code. docs/me.md rule 11a. Chain device runs with `&&`; after a hang send nothing more.
- **Haze** in the house: the port's W1 fog ramp (5.4..18 m; `fogvar.txt=2` removes it: back wall 78 70 59 -> 63 56 47). No fps effect. Change proposed
  to the user (start at 11 m), not decided.
- **The slow view (yaw sweep, `port/tools/device/yawsweep.sh`)**: same triangles, different speed. Yaw 10: 24.5k tris, 33 skinned, 70 effect draws,
  24.5-27.7 fps. Yaw 100: 25.7k tris, 14 skinned, 30 effect draws, 29.6 fps. The slow view looks through the wall at the square: Ganados and the
  bonfire are drawn behind the wall.
- **Occlusion is on by default** (user, 2026-12-22; `nooccl.txt` = off) and also tests effect sprites (esp.cpp EspTrans). Slow view with it on: still
  23.4-24.9 fps, 20k tris. It culls too little:
  1. 19 tests a frame ran before the ME had the depth map (my hole filter was slow): the characters. Fixed (`tests without map` 0).
  2. **The wall around the window in the back room is missing from r101.occ**: occl.py drops triangles under 1 m2, and that wall is made of small ones
     (ray cast: 129 of 141 open pixels are opaque wall, works r101_78 / 33 / 67). The Ganados at 14-25 m and probably the bonfire pass through it.
  3. Margins: box + 350 mm + 50 mm, rectangle + 1 pixel (~0.5 m at 14 m).
  Offline prediction , 14 drawn non-Leon skinned models: 1 hidden now, 3 with the wall, 9 with the wall + margin 150 mm / 0 px +
  a cut at 18 m view depth (solid fog there). The other 5 overlap the real window. Effects and fps not predicted.
  Fix for 2: keep small triangles that belong to a flat surface of 1 m2 or more: 5.2k -> 12.2k triangles. **Room data: waiting for the user's OK.**
- **General fix for the occluders (proposed, offline test only, room data: ask first).** occl.py judges single triangles (>= 1 m2), but the PS2 walls are cut
  into small ones. Judge flat surfaces instead: 1. simplify each opaque part with gemodel._decimate (hmax 60 mm, comp 0), 2. join triangles over shared
  edges with nearly the same normal into patches, 3. keep patches >= 2 m2. r101, one camera in the house :
  | occluders | triangles | in this view | pixels wrongly open (of 8192) |
  |---|--:|--:|--:|
  | now, triangle >= 1 m2 | 5158 | 1044 | 1346 |
  | patches >= 2 m2 | 6683 | 1647 | 329 |
  | patches >= 1 m2 | 8991 | 2126 | 229 |
  Ceilings are needed (walls only: ~2000 open). Counts are before the 8 m edge split.
  **Only r101 has an .occ file**: ps2build.sh bakes r101 alone, so no other room culls anything. Rolling out needs lod_export + occl.py for every room.
- **DONE for r101 (user's OK, 2026-12-22): occluders judged by flat patches >= 2 m2** (occl.py: simplified / patches; triangles the camera never gets within
  24 m of are dropped; edges <= 4 m near the walkable floor so the GE can clip them, `draw_clipped` on the CPU removed; character box 350 -> 200 mm,
  rectangle without the extra pixel). r101.occ 16731 tris, 404 KB, in disc_r2 and disc_act; the old file: build/run/occ_backup/r101_1m2.occ.
  | slow view, one run each | fps | CPU ms | tris | hidden a frame: characters / effects / scenery |
  |---|--:|--:|--:|---|
  | fix2: old occluders | 23.4 | 42.9 | 20.0k | 11 of 32 / 19 of 106 / 36 of 245 |
  | fix3: patches | 26.9 (27.5-28.0 without the interval of the debug dump) | 36.5 (35.1-35.6) | 15.4k | 16 of 32 / 44 of 114 / 60 of 226 |
  RENDER SETUP 21.5 -> 17.0 ms, RENDER END 1.5 -> 0.3. Picture checked at this spot only. Not checked: pop-in at doors, open village cost.
  Still ~2 ms short of 30. Next candidate: one GE kick a frame (`kick.txt` 120: 2-3 ms at this spot in one run, other rooms unknown).
  Other rooms: no .occ yet, needs the user's OK.
- **What was still drawn after that** (fix3 dump): the police officer (in the window, right), his woodpile and a small object (fully hidden, but objects
  were never tested), one Ganado at 21 m (touches the window's edge, past the solid fog). Now trans.cpp tests every model but room scenery, and skips a model
  whose middle is past `glue_fog_solid()` (W1 ramp, 18 m; the sky is fogged too). fix4: woodpile and object gone, fps unchanged (27.8).
  fix5: + `kick.txt` 120: 28.3-28.8 fps, CPU 34.0-34.6 ms, GE wait 0.6; 12 skinned draws a frame, 9 of them Leon. kick 120 is only a switch, not the default.
- **Still ~1.6 ms over 33.3.** fix5 split: RENDER SETUP 10.4, EmMgr.move 11.0 (7.5-7.8 when the GE is idle: it now draws during the enemy logic), Player 3.6,
  objTrans 2.3, EspTrans 1.6, GE wait 0.6 (the occluder pass at the list's end). Enemy logic runs for all Ganados whether drawn or not.
- **Characters bone by bone (fix6):** the box around a whole character (arms out) touched the window's corner and drew a Ganado nobody can see (line of sight
  in the real room: 0 of 245 points on body and head). When the box is not hidden, each bone is tested as a 150 mm sphere on the full 128 x 64 map
  (`re4_occl_bone_hidden`; the ME now also writes the full map behind the pyramid). Things past 24 m counted as visible even behind a wall: fixed (code clamped).
  Dump: 0 Ganados drawn, only the officer in the window; 37 of 44 characters / objects hidden. 28.0-28.4 fps with kick 120 (Leon had been pushed 1.4 m,
  so the triangle count is not comparable). **Enemy drawing is no longer the cost here**: look at scenery (8.4k tris) and logic next.
- **Big boss confirmed on the PSP (2026-12-22, snapshot occ19): character culling is correct.** Bone spheres stay at 150 mm.
- **Scenery (spot_parts1, `tpart` lines, port/tools/debug/occl_parts.py):** 60 of the 94 drawn parts are up to 20 m wide and surround the camera, so only their
  cliptab cells can be hidden. Offline for this view: ~930 room triangles are needed, 6266 were drawn. Cells of 96 triangles (now) draw 8890 of the
  undecimated room, 48: 6365, 24: 4365. **Smaller cells = cliptab.py on ge.pak, room data: ask the user first.** Parts at the first far level have no cells.
- Built, never run: models of one part and blended ones are occlusion tested too (mesh_draw.inl nr_submit_rigid).
- **Scenery, the real fault (no room data needed): the box test used the depth of the box's nearest corner for all of it.** Cell dump (`tcell` lines,
  port/tools/debug/occl_cells.py): 10006 triangles in drawn cells / pieces, about 3400 of them wholly behind the wall. Ruled out by offline replay: the blurry pyramid
  levels, splitting boxes, the map's wider view (together ~500 tris). Now `port/glue/occl_box.h`: line of sight by line of sight, front planes against
  the map; checked by port/tools/debug/occl_box_test.py (3000 random boxes: 678 of 684 hidden ones found, 0 wrongly hidden).
  - rays1: hides 108 of 306 a frame instead of ~60, but cost ~8 ms (sampler: 19 % of the frame, 17 us a test): 24 fps.
  - rays2: visible results kept 5-8 frames (`again[]`, a stale entry only draws too much), effects as spheres, leaner arithmetic.
    **Slow view (yaw 27): 29.3 fps, CPU 33.4, GE wait 0.6, 13.1k tris, one 120-frame interval** (then the user moved Leon); yaw 52: 27.5.
  Start of the day: 23.4 fps. All with `kick.txt` 120, which is still only a switch. To check: effects hidden (looked low, 2-3 a frame, in other views), pop-in, village.
- Smaller cells (ge.pak) are not needed for this view so far.
- **Correction:** the 29.3 fps of rays2 are the last 30 frames of an interval right after the room jump, not a settled value. Measure again.
- **A crate outside the window flickered (user).** Objects were tested by a box of bones + 200 mm, and by 150 mm bone spheres: a crate has one bone. Now only
  characters (kindid 0, 10 bones or more) use bones; everything else its own Size box + 200 mm. occ25, waiting for the user's look.
- User: crate fixed (occ25). **Same spot (x -7646 z -12445 yaw 38): 26 fps in the user's game, 28 in a fresh start.** Difference: 17 skinned draws a frame instead of 9
  (+5k tris), probably Ganados that had come close to the house: a bone beside or behind the camera counted as visible. Now the map's side planes are tested first (occ26).
- **Where it stands (this spot, fresh start, kick 120): 27.4-28.0 fps, CPU 35, GE wait 0.6: ~2.3 ms too much.** The occlusion tests cost 8.9 % of the frame, ~3.3 ms (sampler, occ25:
  texels 3.6, setup 3.4, bones 1.0, lookup 0.9). Keeping hidden results while the camera is still: no gain (it sways), removed. Next: the test in VFPU
  (occl_box.h stays the reference for the Mac check). ME: no use, the scenery is drawn right after the map is ready.
- ME start fix: good in both logged runs (spot_fix1, spot_fix2). The 12-boot test was cut short and its output lost: run it again.
- Options: (A) bake scenery visibility per small camera cell, no per-frame pass; new room side file, needs the user's OK. (B) keep the depth
  pass and make the clipping cheaper.

The user reported 24–26 fps inside a small house in r101 that shows only one room. Their rule: nothing else until this
is understood and fixed. This file is the hand-over. All numbers are from the PSP (psplink), not PPSSPP.

## Reproduce (about 15 s to the spot)

- Snapshot: `port/tools/device/snap.sh N`. Then put `input.txt` in `build/link/dev_N/` with these two lines:
  - `240 START`
  - `450 ROOM 101 -6416 0 -12026 0.68`

  The dev menu opens r101 and the door jump puts Leon in the house. **Don't use the New Game script**: it wastes about
  2 minutes in the manual and codec (user complaint).
- Wait for `gx: frame 1560` in `dev_N/log.txt`, then average the last 3–4 `osd:` lines.
- Pin the spot by `x -64xx z -120xx` in the `osd:` line. One earlier A/B was invalid because Leon had moved.
- Never take a `scrshot` inside a measuring window: it stalls about 1 s.
- The snapshot left for this work is `build/link/dev_occ3` (current code, including the tbox dump).

## Numbers at the spot (x -6416 z -12026, camera about x -7553 z -12637, inside the house)

| what | value |
|---|---|
| frame | 38 ms (26 fps), CPU 37.8–38.3 ms, GE wait 0 |
| GE busy alone (`gebusy.txt`) | 16.4 ms |
| CPU when the GE is held to the frame end (`gebusy.txt`) | **29.3–30.4 ms** |
| triangles | 25.7k (Leon about 5k of them, Ganados about 3.5k, scenery about 13k) |
| prof | RENDER SETUP 18.6–21 ms, EmMgr.move 7.7 ms, Player 3.4, objTrans 2.6–3, ScenarioMove 1.3, EspTrans 1 |
| sampler tags | 111 (rigid submit) about 9 ms, 14 (EmMgr) about 7.4, 116+117 (effects) about 6.5, 113 (skinned) about 4.4, 6 (ModelTrans) about 2.6 |

## Finding 1: effect flipbooks were copied to VRAM every frame (fixed, uncommitted)

- A fire burns right behind the house wall. Its flipbook textures move their source pointer by one frame size every game
  frame, so `vram_imm`'s cache (keyed by pointer) never hits.
- The cost was about 7 uncached 16 KB copies a frame: about 11 MB per 120 frames, about 3 ms of `memcpy` in tags 116/117.
- Fix (`port/glue/gx/texture_binding.inl`): a miss whose source equals a cached entry's `src + size`, or the expected next
  frame of a known sheet (`flip_next[8]`), is drawn from RAM (`return src`), like any other miss.
  - `noflipram.txt` turns it off.
  - The log line `copies per 120 frames: flipbook from RAM N, imm …` shows it working.
- PSP A/B, two runs each: CPU 39.7/39.4 → 38.3/38.4 ms, fps 25.1/25.3 → 26.1/26.0. GE wait stayed at 0.
- Not checked: whether the fire looks right drawn from RAM. It was behind the wall in every shot.
  - Check: put Leon outside facing the fire and take a PSP shot, with and without `noflipram.txt`.
  - If it is garbled, write the range back from the data cache before `return src`.

## Finding 2: occlusion culling. Three systems were built, none runs by default

1. **PVS** (`port/glue/pvs.c`, bake `port/tools/pvs.py`, `disc/pvs/rNNN.pvs`): characters only. `re4_pvs_hidden` has had
   no caller since commit 6c10f2d.
   - Re-hooked as a test: it hid 0 here. Its camera cells are 4 m with 3×3 samples, and almost every cell inside a 6 m
     house has samples outside the walls, so it "sees" the village.
   - **Not usable for interiors.** The hook was reverted.
2. **Character depth-map occlusion** (`port/glue/occl.c`): the GE draws `disc/occl/r101.occ` (5338 triangles) into a
   128×64 depth map from the predicted eye; the ME builds a max pyramid; ModelTrans tests characters the next frame.
   - Opt-in with `occl.txt`; off by default since 12-21 (STATE.md: 3–4 ms for 1–3 hidden characters in the open village).
   - Here it hides about 16 of 27 characters.
3. **Scenery**: `re4_static_occl_test` / `probeStaticVisibility` in `decomp/src/game/trans.cpp` only counted
   (`occstaticdry.txt`). Nothing ever skipped scenery.

**Done this session (uncommitted; it only acts with `occl.txt`, so default behaviour is unchanged):**
- `occl.c` gains `re4_occl_scenery_hidden(v, pm, lo, hi)`: the model box goes to the world through `pm`, then the
  existing depth test runs. Logged as `occl: scenery per frame tested N hidden M`.
- `mesh_draw.inl`:
  - each rigid part is tested after `box_test_mask`;
  - big parts with cliptab cells (`e->nck`, ≤96 triangles a cell) are tested per cell in `nr_occl_cells`, and the visible
    cells are drawn as runs with `nr_cell_draw` and `m->sfrag[i]`.
- `guard_band_clipper.inl`: clipped parts skip hidden cells too.
- Only non-dyn, projection 0, non-blended meshes take part (`nr_occ_v` is set around `nr_submit_rigid`).
- Log line `occl: per 120 frames parts hidden …, cells tested … hidden …`.

**Result at the spot with `occl.txt`:**

| | value |
|---|---|
| parts hidden | 13 of 123 a frame |
| cells | about 20 tested, 15 hidden a frame |
| triangles | 25.7k → 20.2k |
| CPU | about 1 ms less |
| GE wait | +2.9 ms |

**Net slower: 25.0 vs 26.4 fps.**

The occlusion map dump (`occldump.txt` = a *game* frame number; `occl_1501.pgm` from this spot, PNG in
`build/run/occl_map_1501.png`) is correct: the house walls are solid, and only a door on the right shows the village. The
weak result has these causes:
- The village scenery is a few huge meshes (boxes 35–82 m, 106/119 parts). Their parts reach into the door area, and most
  are drawn whole without cells (cells are used only for parts the clipper handles).
- The occluder pass costs GE time: +2.9 ms wait. Its 5338 triangles include giant planes at y ≈ 53 m, about 28 m on a
  side, around the village; the GE clips them every frame.
- Effects (the fire) are not tested at all.

## Finding 3 (the bigger problem): about 8 ms of CPU disappears when the GE runs alongside the CPU

- Normal mode: CPU 37.9 ms, with the GE working in parallel (it is stalled at the stall address 1680 of 2040 marks).
- `gebusy.txt` (GE held to the frame end): CPU 29.3–30.4 ms. That pure CPU time fits 30 fps.
- **Not a mid-frame wait**: `gewait` shows swap_now 3 µs a frame, GE tail 63 µs, and no other wait sites.
- `gecycle.txt` probes at the spot (CPU ms):

  | mode | CPU ms |
  |---|---|
  | 0 normal | 37.9 |
  | 2 no static draws | 36.9 |
  | 1 no skinned draws | 37.4 |
  | 6 quarter fill | 37.4 |
  | 7 1-px scissor | 40.0 (probe overhead) |

  **Removing all static draws saves only 1 ms**, so it is not simply the GE fetching static vertices.
- Sampler, normal vs gebusy (`build/run/samp_norm.txt`, `samp_busy.txt`): the extra time is spread over the renderer
  (nr_draw_run, ModelBatchDraw, memcpy, nr_submit_rigid, nr_model_state, nr_clip_part, box_test_mask: +0.2–0.6 ms each).
  - That points to the renderer's own memory traffic being slower while the GE reads RAM, or to per-kick costs.
  - Weak data: the gebusy run had drifted to x -6841, and its samples include the 16 ms idle tail.
- What gebusy changes besides contention: `kick_flush` returns early. Normally every 6 draws (`kick_every`) it runs:
  - `me_stall_limit`
  - `vpool_writeback` + `list_writeback` (data-cache writebacks)
  - `sceGeListUpdateStallAddr`

  Measure kick cost before blaming the memory bus.

## How to continue (in this order)

1. **Split the 8 ms (Finding 3).**
   1. Count kicks a frame, and the time in `kick_flush` and its writebacks (glue timer around it, logged every 120 frames).
   2. Run the kick-interval switch (`debug_switches.inl:214`) at 6 / 24 / 96, same spot.
   3. If kicks are cheap, it is bus contention. Then find what the GE reads from main RAM while the CPU runs:
      - flipbooks are now read from RAM (Finding 1);
      - static vertex buffers, ME clip output, CLUTs.

      `docs/performance.md` "GE reads a frame: vertices 1506 KB main RAM" (r100) shows how that was measured.
   4. Moving hot GE inputs to VRAM / eDRAM is the lever. This affects every room, not just this house.
2. **Make occlusion pay before turning it on.**
   1. `port/tools/occl.py`: drop occluder triangles that are not real occluders (the y ≈ 53 m planes), or frustum-cull
      occluder chunks on the CPU, so the GE pass costs well under 1 ms.
   2. Test every big part per cell, not only clipped ones. `nr_occl_cells` already handles whole parts; check that
      `e->nck` exists for the village meshes. Otherwise raise cliptab's coverage (`--min-tris`).
   3. Test effects (EspBatchDraw) with their world box.
   4. Measure **both** the house spot and the village rapid route (`port/tools/device/input_village_rapid.txt`). Occlusion
      must not slow the open village (STATE.md 12-21: 27 fps with 12 Ganados).
   5. Check for pop-in at the door and windows (one-frame-late map; the eye-error padding is in `re4_occl_hidden`).
3. **Leon is about 5k triangles** (7 skinned parts). Compare with the PS2 model; the far/LOD rules for the player may be off.
4. Then commit, with a devlog entry and the numbers.

## Not done this session

- r106 looping sound effects: `selog.txt` logging is built (`decomp/src/game/snd.cpp`). Untested: the run was stopped when
  the user moved focus to this. Spawn: `tour.room_spawns()` entry 0x106.
- README screenshot: CLAUDE.md forbids committing game screenshots. Ask the user before adding one.
- Push of ac84aa7 (CI include fix) and later: check whether the user pushed and the CI run passed.

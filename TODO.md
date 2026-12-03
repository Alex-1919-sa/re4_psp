# TODO

Performance plan and current state: STATE.md section 0. This file holds feature/defect items; the CPU-lever list below
(2026-11-21) is history.

- [ ] Esp1b (spline sprite, effect type 0x1B) struct offset bug, r214 crash/hang (found 2026-11-20; fix in, verify):
  - Symptom: tour/sweep stops in r214 every time since effects came back on (2026-11-20). JIT: "Jump to invalid
    address" from 0x08fbba60 (just past the module end). IR core: `_free_r` reads 0x7f3efffc from `close_stream`
    (mus.c, re4_mus thread); another run: `glue_log_flush` memcpy with logn = 0x0dd21838. mus.c logged "closed str
    67273008 ... 4286529280 underruns": the player array P[] held byte-swapped floats (0000803f = 1.0f).
  - Cause: cEsp1b::SetFreeWork writes the work (div, Vec0..2) at m_Free = this+0xF8. esp_sub.cpp Esp1b_SpTrans read it
    as `&esp->pad_EC[0xC]`, which gcc places at 0xFC (pad_EC sits 4 bytes later than on the GameCube). So div =
    Vec0.x float bits (huge). GXBegin's u16 count (div*4*div) wraps below the capture check, the loop writes div^2
    quads through the inlined GX FIFO stores (psp_prelude.h Re4WgPort, no bound) past gx.c imm_cap (256 KB at
    .bss+0x506a10) for 2+ MB: P[] (mus.c), out/logn/logbuf (os.c), heap chunk headers.
  - Found with: ppdbg.py --watch on the last word of os.c `out` (never written legitimately) -> PC in Esp1b_SpTrans.
    New ppdbg option --ignore LO-HI (resume writes from known writers). The JIT core refused the debugger connection
    twice; the IR core (CPUCore = 2) worked.
  - Fix: Esp1b_SpTrans reads `(u8*)esp + sizeof(cEsp)` (lw at 0xF8 confirmed in the disassembly). Safety net: FIFO
    stores past imm_cap are dropped (re4_gxw_end) and an oversize GXBegin logs "gx: GXBegin N vertices over the
    capture"; that draw is then skipped, so the log line means a bug to fix, not a pass.
  - Open: check other pad_*-cast work structs in esp_sub.cpp / effect code for the same GC vs gcc layout shift
    (static_assert the offsets); confirm the Esp1b sprite renders in r214 vs Dolphin.
- [ ] Green cast / ~20 % too dark (2026-11-20, r101 vs Dolphin ref r102 = room 101): centre mean port 39/41/25 vs
  Dolphin 52/46/36 after the glow + contrast pass (gx.c glue_filter). Red is short most: base already R/G 1.02 vs GC
  1.14 before the filter. Ruled out: light values (litprobe 3 dump), fog colour, TEV scale (r101 tevscale 0 0 0 0),
  T4 vs DXT1 textures (same mean). Suspects: 5650 truncation (R/B 5-bit lose ~4 levels per write, dither mean -0.5),
  warm sun under-weighted (N.L, normal scale in split world space), PS2 textures greener. Probes: litprobe.txt 1 lit
  off, 2 force x2, 3 light dump, 4 filter off.
- [ ] PS2 assets (2026-11-20): rooms not swapped (PS2 r100 one SMD 283 works no groups vs GC 2 SMDs with groups; room
  scripts index works) -> per-model mapping. 7 em files keep GC data (index layouts differ): pl01 pl05 pl0a pl11 pl14
  pl15 em39 -> align by content. Sound/BGM/movies not looked at.
- [ ] Distance LOD plan (user, 2026-11-20; after the PS2 import + T4 mips):
  1. Far meshes at 25-50 % of their triangles: replace gemodel.py `_lod` grid clustering (LOD_GRID 24, uneven, crude
     on walls/ground) with an offline quadric edge-collapse that keeps UV/colour seams; same `idx_lod` slot, so the
     runtime switch (nr.h `dl_lod_dist`, default 8000, `lod.txt`) stays seamless. Then move the switch nearer.
  2. Cull small parts by projected screen size (box radius / view depth under N pixels). Static room parts only: never
     enemies, NPCs, items or interactable set pieces (em/om/item models; only room `.das` scenery qualifies).
  3. Far proxies: a whole complex static object (all its parts) replaced by one merged simplified mesh past a distance.
  Texture LOD = the T4 mip levels (texconv.t4_mips, gx.c t4_find), no separate texture copies.
  Status 2026-11-20: (1) in: gemodel.py `_far` (seam-safe `_decimate`, LOD_KEEP 0.2, LOD_MIN_TRIS 50, was 300: most room
  parts had no far list at all). r103 at 0.35: 66510 -> 30339 far triangles. Distance cull removed (user): nr.h
  nr_budget_frame draws to the fog end (no fog: everything); the budget only moves dl_lod_dist. Viewer: MESHVIEW_LOD=1
  meshview.py IMAGE "*r103.das" (original | grid | quadric side by side, PSP T4 textures, GX wrap); r103 house = #106.
  Open: T4 mip levels never reached the sidecar (t4_find saw 64-byte blobs; conv.py T4_MIPS path), device triangle/CPU check.
- [ ] Item ring effect pops (user, 2026-11-20): gone a few metres from the item, pops back in close. The game fades
  effects by distance (espgen01/esp0e/esp45 `GetDistAlpha`: alpha 1 - dist / del_dist), never a hard cut, so the pop is
  a port cut. Item effects: EtcModel.cpp setEff 0x55..0x59 (cEmItem Eff_id -> EstSet). Not the imm alpha test (gx.c uses
  the game's compare). Next: repro (teleport by a dropped item, shots at 1/3/6/10 m, port vs Dolphin), then check where
  the esp is dropped (EspSet slot budget / far test / nr small-part cull, which is gone since the no-cull change).
  User wants low-LOD effects instead of cuts.
- [ ] r214: tour stopped there once without a crash log (2026-11-20).
- [ ] Scenery occlusion (2026-11-20): 132 of 166 r101 draws are occluded (ID frame). The runtime character pass
  (port/glue/occl.c, off by default, README 2026-11-20) can hide at most ~2 of 50 characters, so it stays off. Next:
  precomputed scenery PVS per camera cell (old bake: pvs.py / pvsrast.c, runtime pvs.c unused) or delete those.
- [ ] List 11 kind 0 (unlabelled draws) costs 40.7 ms GE/frame under gesig (dev_146, 2026-11-20): label them, find what
  they are (fill? skinned?), cut the biggest.
- [ ] dev_145 vs dev_144 (2026-11-20): prof RENDER SETUP 430 vs 361, EmMgr.move ~100 and Player ~50 newly non-zero. Same
  script? Check before trusting the 13.8 fps gain.
- [ ] ME light setup: deferred until GE/CPU data says lights are the limit (2026-11-20).
- [ ] Lake rooms vs the 25 m draw-distance cap (2026-11-19, nr.h `NR_FAR_CAP` 25000): check r10b, r11a, r11b and other
  open rooms for pop-in at 25 m (PPSSPP shots, port vs Dolphin). re4dc exempts the lakes from its cut (per-room minimum
  far). If it pops: a per-room cap table in nr_budget_frame, or the fog ramp (`fogramp.txt`, gx.c `fog_fit`) with the sky
  dome excluded.
- [ ] Dying is broken (user, 2026-11-19; 2026-11-21 village recording ends on the continue Yes / No screen after Leon dies,
  so the death state did trigger there: recheck with G3.4): Leon falls to the ground at 0 HP but the death state (game over / continue screen) never triggers. Reproduce with `port/tools/checks/G3.4-death-continue`
  (gate G3.4 passed in PPSSPP on the old renderer, 2026-11), find the cause, check death screen and continue.

- [ ] Screen filters from EFB copies (2026-11-20): the blur/glow passes sample GXCopyTex destinations (0x9c41ea0 256x224,
  0x9c09e60 64x56); skipped now. Implement natively: copy the PSP framebuffer to a VRAM texture (sceGuCopyImage, half
  size) at the GXCopyTex point, bind it for those draws. Measure GE cost on the device first.
- [ ] GE time (2026-11-20, dev_141): village spot GE wait 15.8 ms over CPU 29.6 ms (21.9 fps). Effects left ~7 ms
  (no-imm A/B dev_135: 8.8 ms). Next: gecycle modes at a pinned camera (fill / texture / triangles) for the scenery share.
- [ ] Codec screen check with the 5650 + clear folding build (user saw glitches before the gameplay-only limit).
- [ ] 4 MB split: geometry VRAM full at 1024 KB (dev_140). Try 512 KB more for geometry vs textures (resident 1518 of 1712).
- [ ] Sky fill + depth clear quads (full screen each): replace with the frame-start clear when they come before any 3D draw.
- [ ] Fire visual check: effect id 0x48 instances at e.g. -41471 3049 31101 (r100/r101); teleports to them landed in a barn.

## CPU levers (device profile dev_176, 2026-11-21; ranked by gain per effort, docs/profile.md section 8)

Game thread ~65 ms on heavy village frames. Item 3 (immediate path) is in progress: memcmp -> eqw, vertex table and
TEV result caches (dev_177). The rest:

- [ ] 1. Kernel bucket, ~8 ms (12.5 %): find which syscalls. Count kernel entries per frame (`prof calls`: dcache
  writebacks, stall updates, time reads) and sample with caller return addresses; cut per-draw syscalls
  (sceKernelGetSystemTimeLow in imm/profiling paths, per-draw writebacks).
- [ ] 2. Quick wins:
  - getPartsPtr (model.cpp:280): linked-list walk, 1195 callers; the array path only runs with be_flag 0x2000. Use
    the array for every model.
  - SINF / COSF / vfpu_quarters: VFPU sin/cos inline.
  - C_MTXInverse where the matrix is orthonormal: transpose instead.
  - _svfprintf_r on the game thread: find the sprintf callers per frame and remove them.
- [ ] 3b. Immediate path, rest: the game still writes big-endian GX vertices (psp_prelude.h Re4WgPort) that
  decode_verts reorders per draw. ~11 effect call sites (gxdbg 40000000 lists them, 2026-11-21: ~40 draws of ~4
  vertices a frame) could write GeVtx straight into the vertex pool. < 1 ms; also removes the runtime reorder.
- [ ] 4. Bone passes, 3-5 ms: cModel::partsWorldCalc (3.5 %) + C_MTXConcat (2.2 %); fold passes, VFPU matrix
  multiply, skip unchanged bones.
- [ ] 5. Render setup, ~18 ms (27 %): nr_draw, natLightCompute, GXSet* setters, apply_state_slow. Bake per-material
  GE state into the fragments, cheaper light setup, keep the hot loop inside the 16 KB I-cache.

## Village render defects (user report + findings, 2026-11-19)

Evidence: suite run `build/suite/20261119-183918` (r100, r101, G1.1 spots), frame shots `build/run/vil0`, `vil2`, `vil4`
(pad `N SHOT` = framebuffer of read N to `shot_N.tga`, io.c + gx.c `shot_write`).

- [ ] **Memory blocker for full meshes.** gemodel.py now converts full source meshes by default (`GEMODEL_REDUCE=1` = old
  cut). The village then needs a 12.2 MB C heap (was 7.3 MB). `RE4_HEAP_KB` is 12800 now: heap 12697/12798 KB used,
  PPSSPP free mem 2178 KB, so about -3 MB on a real PSP. Not device-safe. Options: (a) drop the converter's edge split
  (`GEMODEL_SPLIT` 1800 adds 1,076,885 vertices; nr.h clips at run time, `nr_clip_part`), (b) moderate decimation
  (keep >= 50 % per room, not 15 %). Measure the heap peak after each one.
- [ ] **Broken ground after the manual, broken or missing trees, spikes in r101's sky, square cart wheels.** Cause:
  gemodel.py's zone budget (`GEMODEL_ZONE` 15000 triangles per room, `build/zone_tris.json`) kept 15 % of r100 and 17 %
  of r101 (floor 0.1). Enemies kept 60 % (`EM_KEEP`), NPCs got 2500 triangles each, hair 50 %. Fix done offline (full
  meshes, reconverted, `.ge` copied into build/disc_snd); waiting on the memory blocker. Not the far LOD: `lod.txt`
  (A/B far-list distance) 999999 leaves the spikes. Also seen: CMPR textures resampled to half size by the converter
  ("256x64 fmt 14 resampled to 128x64"), which may explain the blurry ground. Check it against Dolphin.
- [ ] **Church culled, not fogged.** Cause: nr.h `NR_FAR_CAP` 25000 cut big parts, but the game's fog ends at 175030.
  Fix done: big parts draw to the fog end, and the 48k triangle budget (`nr_budget_frame`) shrinks the distance when
  needed. Village frames run about 14k triangles. Verify the church in a shot; device CPU cost not measured.
- [x] **2026-11-19: GE immediate path back (gx.c "immediate path").** Codec, manual and HUD draw again (user
  checked codec + manual in PPSSPP). Textures offline only: tex_bind_pair / tex_bind_native / tex_bind_side (padded
  sidecar copies, e.g. the HUD's 504x8 CI4 life strip). Cost in PPSSPP: ~10 us per batch (HUD 30 batches 0.35 ms,
  codec 150 batches 1.6 ms); device not measured. Open: batch merging if the device shows it; fire still needs effects.
- [ ] **Fire missing.** (Old entry follows.) **Radio call = Leon/Hunnigan in a void; playing manual missing; HUD missing; fire missing.** Shared cause: GX
  immediate mode (`GXBegin` / FIFO vertices) has been a no-op since the GX renderer was deleted (2026-11-13, gx.c ~2370).
  The codec backdrop, manual, HUD, text and effects all draw through it. Needs a new GE immediate path (vertex
  descriptor decode, TEV reduction, offline textures via `tex_bind_native`). The old HEAD gx.c version decodes
  textures at run time, so it cannot be reused as is. The fire also needs the effect scripts (est/sst are refused in
  prep.py, "effects cut") plus their conversion.
- [ ] **Villagers missing a body.** Lead: models refused with `why 24` (no `.ge` entry for the list's keys; log
  `nrbad ... why 24` + `gx: no GE sidecar entry ... keys K1 K2`, about 10 meshes per village run, fallback 10 =
  instance not drawn). 3 misses also on build/disc_snd before the reconversion, more on disc_snd (its `.drs` differ from
  build/disc_snd: check whether its list bytes, and so k1, differ from what the copied `.ge` files were built against).
  Also `why 27` (alpha pair bind) and `why -1` (allocation, heap full) once each.
- [ ] **Shadows flicker.** Not explained. Foot shadow quads (nr.h `nr_shadow_quad`) never miss their texture
  (`no texture 0`), and they sit 50+ units above the floor (foot_shadow.cpp), so depth fighting is unlikely. Next:
  consecutive-frame `SHOT`s on a villager's feet; check draw order against the ground (no z write) and the
  `shadowRate` alpha.
- [ ] **Black slabs** at village spot2 (right side) and spot4 (horizon band). Not looked at yet.

## If memory gets tight (user, 2026-11-19): touch these, in this order

Measured on build/disc_snd, 2026-11-19. Village `.ge` 11.0 MB vs `r101.das` 9.2 MB.
- [ ] **Offline per-path `.ge` strip.** Each mesh carries every draw path: unindexed streams 37 %, vb indexed+colour
  22 %, vb_plain 16 %. Write only the path each mesh uses. This cuts file size and the load-time peak. nr.h `dl_trim`
  already frees the unused copies at the first draw (4.9 MB in the village). Blocker: the plain/colour choice is made at
  run time from `chan_matsrc`, so the converter must predict it per material. The edge split is only ~1 %: not worth it.
- [ ] **Strip GC vertex data from the `.das`.** About 4-5 MB in the village (estimate) sits resident in the fixed arenas
  (re4_main 18.7 MB, re4_room 6 MB). It gains memory only, no speed: render never reads it. Needs:
  - new sidecar keys (a part id instead of the DL bytes);
  - skin data moved into the `.ge`;
  - the in-place texture binding replaced;
  - smaller arena sizes.
  Several days of work, with risk to progression. Last resort.

## LOD state (2026-11-21, supersedes the handover notes below)
- [x] Far / far2 quality: gemodel `_decimate(hmax=)` keeps every original surface point within 2 px at the switch depth;
  `_far_gated` checks it (README 2026-11-21).
- [ ] Hybrid far level (trunk mesh + crown billboard): built and r101 converted; verify in PPSSPP + device, then all rooms.
- [ ] Full reconvert of disc_snd (STATE.md handover item 3).
- [ ] meshview: original / near columns hide behind the control panel; a PSP-resolution (480x272) preview mode.

## Billboard view study (2026-11-20)
- `port/tools/viewpaths.py ROOM...` -> build/viewpaths/rNNN.json + .svg: placements (SMD), walk grid from SAT floors
  (walls block), Dijkstra between all door pairs (doors.approach points), over-the-shoulder camera samples, per object
  view azimuths (object frame) / elevations past 10 m, minimal billboard set (22.5 deg tolerance) + switch angles.
- r101: 6 paths, 193 objects, mostly 3-4 billboards; r103: 1 path, 269 objects, mostly 2. Objects > 30 m skipped.
- Not modelled: occlusion, free roaming off the door routes, enemies/items (not SMD).

## Data dedup (user 2026-11-20; after the billboard sweep, both rewrite disc_snd)

Memory-stick reads need no seek-time layout. Measured 2026-11-20:
- models: 12376 in the disc 1 export, 7676 unique geometries (4700 copies, 28 % of mesh bytes); one prop in 92 rooms;
- textures: 7405, 3900 unique (34 % of bytes are copies);
- `.ge` entries: 1172 MB, 306 MB repeated across sidecars; whole files in disc_snd: 68 MB duplicate.
Plan: one content-addressed entry store shared by all sidecars (glue_ge_find already looks up by content key), then
the same for model / texture blobs inside `.das`. Stage 3 should come from the single PS2 disc (models from there),
not GameCube disc 2.

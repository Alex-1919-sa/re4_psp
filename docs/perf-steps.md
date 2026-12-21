# 30 fps steps (reviewed 2026-11-26)

> Historical (2026-11-26). Current numbers and plan: [bugs.md](bugs.md).
> File names before 2026-12-20 are the old ones (`nr.h`, `gx_dl.h`, `gx_tex.h` ...): the map is in devlog.md, "gx.c split, clear names".

Current target: 30.0 ms per presented frame on the physical PSP. Measure swap intervals with audio enabled, and log CPU and GE wait separately for attribution. Earlier 33.3 ms results below are historical.
Today: game thread ~65 ms on heavy village frames, GE wait ~5-9 ms. The frame is **CPU-bound** (STATE.md, docs/profile.md).
Order below = measured cost first. Each step: A/B on the device against a control (docs/performance.md protocol).

## Already done (no new work)

- CPU vs GE split: OSD CPU, GE wait, `gebusy.txt`, `compare_cpu.py`, cpusamp. Result known: CPU-bound. Results go in
  docs/performance.md, not a new PERF_LOG.md.
- `-O2 -G0` for the main build; swizzled textures (texconv.py); exact-bone-set skin batches; 10-byte rigid streams; VRAM residency.
- VFPU `C_MTXMultVec` and VFPU palette blend: no gain on device (dev_83, dev_94).

## Steps

### Experimental render-only scenery cap

On the PSP, create `sceneryfar.txt` beside `EBOOT.PBP` and put a maximum view depth
in game units on its first line (for example, `12000` for 12 m). The file is absent
by default. The cap is clamped to the existing `far.txt` draw distance and only
skips `ModelTrans` registration for kindid 2 map/scroll scenery. It does not change
object/enemy updates, collision, player/enemy rendering, or kindid 1 gameplay
objects. This is deliberately aggressive and may remove distant scenery detail;
remove the marker to restore normal drawing.

1. **Render setup / glue, ~18-30 ms** (user step 7). Bake per-material GE state into the fragments offline; cache last GE state
   and skip identical sets; sort draws by texture/material; write the ~11 effect call sites straight as GeVtx (TODO 3b);
   ranged dcache writebacks or uncached writes instead of per-draw syscalls. Keep the hot loop inside the 16 KB I-cache.
2. **Kernel bucket, ~8 ms / 12.4 %** (TODO lever 1). Count syscalls per frame by caller; remove per-draw
   writebacks, time reads and `_svfprintf_r` on the game thread.
3. **Enemy update, EmMgr.move ~19 ms** (user step 9). Skip pose evaluation for off-screen, non-relevant enemies (time still
   advances); bone positions used by hitboxes/attachments stay exact. Fold bone passes (`partsWorldCalc`, `concatScaledPart`
   2.1 %, `C_MTXConcat`); skip unchanged bones. VFPU only for these measured hot functions (user step 8), scalar version kept
   behind a define with a tolerance check.

#### Rejected: lower-rate visible enemy collision poses (2026-11-28)

The fresh r103 profile attributes 2.3% to `cAtariInfo::getPos`, 2.1% to `EmAtCheck`, and 1.2% to
`cModel::getPartsPtr`. Do not reduce visible enemies' pose cadence to target these costs: `EmAtCheck` refreshes
each collidable model's `m_Pos` before every mover's collision pass, applies same-frame pushes (`__em_at_core` /
`At_em_sphere_sphere_ck`), refreshes moved bodies again, then copies the resulting positions into `m_oldPos`.
`getPos` reads the current pose's part-world matrix for attached hit centers, so reusing a frame-level center would
change collision and swept-motion results after a push. `getPartsPtr` is already inline and uses direct `pList + idx`
for models with `be_flag & 0x2000`; only non-contiguous part lists traverse links. The existing offset-rotation cache
is in `cAtariInfo::getPos`. No further pose/collision cache was added without per-model pose-generation tracking and
evidence that linked-list lookups dominate the reported `getPartsPtr` samples.
4. **Compiler/clock** (user step 2). REL modules build at `-Os` by default: A/B `RE4_MOD_O2` for the modules in the profile top 30.
   Try `-ffast-math` per module, with a visual + gameplay check. Clock: PSP max is 333 MHz (not 400). Log
   `scePowerGetCpuClockFrequency` and a timed loop at boot to prove 333/166.
5. **CPU/GE overlap** (user step 4). Two list buffers + per-frame ring for bone matrices/dynamic vertices; sync only on the older
   list. Gain is bounded by GE wait (~5-9 ms) and needs proven data lifetimes (`swap_now`). Do after steps 1-3.
6. **Skinning without weights** (user step 5, option A). Offline: one sub-mesh per bone, `GU_MODEL`/bone matrix per draw, no
   weights in the vertex. Cuts palette upload and GE work. Bench against current bone-set batches; keep the faster.
7. **TEV to one pass** (user step 11). List materials drawn in > 1 GE pass; bake or approximate offline; document the ones kept.
   Fewer draws = less CPU submission too.
8. **Doubles** (user step 3). The ELF has ~1000 soft-double call sites (343 `__extendsfdf2`, 241 `__muldf3`, 27 `atan2`), but none
   is in the device top 300 samples (`dev_final_profile_top300`). One cheap A/B with `-fsingle-precision-constant` and `f` libm
   calls in hot files; low priority.
9. **Vertex formats / textures** (user steps 6, 10). GE is not the bottleneck; value is less bus contention (~5 ms) and memory.
   Pick 8/16-bit formats and texture formats offline when a GE-side cost shows up after steps 1-5.

## PS2 probe (2026-11-27): the PS2 version skips off-screen poses

Source: `build/ps2/iso/SLUS_211.34` (stripped ELF, but it carries a name table: 12-byte entries {name ptr, address, hash},
~6800 mangled names, e.g. `move__6cEmMgr` = 0x1BAF90). Enemy code is in SN Systems `SNR2` overlays inside
`DATA/BIO4DAT.AFS` (em10 = AFS entry 422), also with names.

- `cEmMgr::move` and `emMove` are the same as on GameCube: no distance or rate throttle in the loop.
- `MotionMove` (PS2 0x230270, 2880 B vs GC 2140 B) adds a visibility test when `Motion.Mot_flag & 0x02000000`:
  visible if camera distance < 3000, else a VU0 frustum test of a sphere at pos + (0, 1000, 0), r 1000
  (`CameraViewFrustumPtr` + `collision_sphere_hexahedron`; a camera-space z test in one special mode).
- Not visible: it still runs `MotionMoveCore` + `MotionSequenceCtrl` (keyframe time advances), sets
  `Mot_flag |= 0x00100000` (pose stale) and returns. Skipped: `partsMatCalc`, blend motion, IK, `partsWorldCalc`, hokan,
  double joints. Next visible frame: the stale bit is cleared and byte +0x2FF (PS2 offset) zeroed, then the full pose runs.
- `Mot_flag & 0x00200000`: camera-space depth below -10000 sets `0x00400000`; rooms 0x400-0x404 set it for non-player models.
- em10 (village Ganados) sets `Mot_flag |= 0x02200000` at two places (overlay offsets 0x6970, 0x17170). GC em10 does not.
- All SNR2 overlays in BIO4DAT.AFS scanned (`lui` with bit 0x200 + `sw ..,0x2E0`) on 2026-11-27. Modules that set it:
  em10 GANADO (every stage copy; 444 KB and 676 KB builds, 3 sites each), em21 DOG, em23 CROW, em24 SNAKE S, em26 COW,
  em27 BLACKBASS, em28 CHICKEN, em29 BAT (one `|= 0x02200000` each). Not set: em09, em18, em22, em25, em2a-em3f
  (bosses, El Gigante, insects, Saddler, Regenerator, Armor, Truck, Helicopter), em4e, the player/partner (main ELF).
  So PS2 culls the crowd and animal enemies, never bosses or the player.
- Port: add the same test and early return to `decomp/src/game/motion.cpp` MotionMove and the flag set in the modules above. The GC field is
  `Motion.Mot_flag` (cModel 0x1D8 + 0x44); bits 20-25 are unused on GC. Use the VFPU/existing frustum for the sphere test.

### Other hot functions vs PS2 (2026-11-27)

- Main ELF callers of the visibility tests (`CameraViewFrustumPtr`, `collision_sphere_hexahedron`, `InScreenCheck`): only
  `MotionMove` is new on PS2. No other hot function gained a cull or early out.
- Same logic as GC: `cEmMgr::move`, `emMove`, `getPartsPtr` (array with be_flag 0x2000, else list walk), `EmAtCheck`,
  `hitCheck2`, `lineOverlap`, `MotionMoveCore`, `partsMatCalc`, `updateOldPos`.
- Vectorised on PS2 (VU0 macro instructions / total): `partsWorldCalc` 143/492, `MakeWeightPalette` 129/1180 (other signature:
  writes 3x3 palettes for VU1), `At_poly_line_ck` 85/348, `InverseKinematics` 84/894, `MotionHokan` 63/460, `matBlend` 56/306,
  `PSMTXConcat` 28/30, `EspCommonTrans` 26/950. These are the VFPU targets (user step 8); our versions are scalar.
- Our `walkLineBlocks` / `At_poly_line_ck_dir` are port restructurings of the SAT line test: compare against PS2
  `At_poly_line_ck` + `hitCheck3`, not 1:1.

### Render and lighting vs PS2 (2026-11-27)

- PS2 render is its own file (`ps2trans.cpp`): `Trans` -> `AppendModelOt(cModel*)` (one model-level OT sort by sphere,
  7x `PSMTXMultVecSR`, no per-part culling) -> `InsertPacket(cModel*)`: one `PSMTXConcat`, `calc_src_col` (lighting),
  `TexBlend`, `specular_setup`, `BuildTex`, then DMA packets. Per-part matrices, skinning and clipping run on VU1
  (`PS2SET::clip_matrix` once per frame). No per-part CPU work at draw time.
- Port per-part CPU work with no PS2 counterpart: `box_test` (1.5 %), per-part `lights_select_new` (1.6 %) +
  `ge_lit_send` (1.1 %), `ModelBatchDraw`/`ModelBatchAdd`/`nr_draw` (4 %), `dl_matrices`/`GXLoadPosMtxImm` (1.4 %).
- Lighting: PS2 `LightSetModel` runs once per model (from `calc_src_col`), picks lights by `GetDistance3` to the model.
  The port selects up to 4 lights per part box. Do it once per model like PS2 (rigid room parts: once per placement).
- `EspMove`: same logic as GC (PS2 drops only the debug counters).
- `em10SomebodyDamageNowCk` (0.9 %): every Ganado scans the whole EmMgr array each call (n^2 over all works, cache misses
  on every cEm). Same in the GC source; cheap fix: build the list of damaged/dying Ganados once per frame, scan that.

### PS2 skinning (2026-11-27)

- `InsertPacketSS(cModel*)` (13 KB, the skinned-model packet builder) calls `MakeWeightPalette(const WEIGHT*, cModel*, n,
  out)` once per model. For each of the n palette entries (one per distinct weight combination in the mesh) it zeroes a
  4x4 and, for each bone in the entry (`WEIGHT` byte 3 = count, bytes 0.. = part index, bytes 4.. = weight in %, x 0.01):
  `M = View (pG+0xC0) x partWorld (part+0x10) x invBind (part+0x120)`, then `entry += w x M`. All 4x4 on VU0 macro
  (`vmulax/vmadday/vmaddaz/vmaddw`), 64-byte entries.
- So the CPU pre-blends one model-view matrix per weight combination (`MakeWeightPalette` has one caller,
  `InsertPacketSS`). VU1 still has a per-vertex blend loop (next section), so plain parts can send bone matrices unblended.
- GE analogue: one draw per palette entry with `GU_MODEL` = the pre-blended matrix and no weights in the vertex (option A,
  generalised to multi-bone vertices by pre-blending per combination offline-indexed). Trade: more draws/matrix uploads,
  GE does 1 matrix per vertex instead of up to 8 weighted. Compare against the current bone-set batches (step 5).

### PS2 VU1 microcode (2026-11-27)

Decoded with a small VU disassembler (scratchpad `vudis.py`; binutils has no VU micro mode). `VIF1Vu1SetMpg` picks one
of 15 programs from the table at 0x326DA8 (`ps2_draw_{normal,para1,para2,pnt3,pnt4,para1pnt1,para1s,para2s,
specular_para1s,specular_para2s,specular_pr1pn1,sscrn,r20eorg}_display_list`, ~1400-1700 VU instructions each). The
variant is chosen by `cLightMgr::setEnv`: they differ in the light setup (parallel/point counts, specular, screen effects),
not in the transform. `normal` (0x3385f0) per vertex:

1. Input: 3 qwords per vertex, all integers: position xyz (scaled by a per-batch float), normal xyz (x 1/127), UV (x 1/256).
   Position `.w` = offset of a weight record in the same VU buffer (records are shared by vertices).
2. Weight record: indices (up to 3, `.w` = count) + float weights. Loop: `M += w_i x Palette[vi5 + idx_i]` (4x4,
   `mr32` rotates to the next index/weight). Palette and constants are double-buffered at VU qword 667 / 742.
3. `pos = M x p`, `normal = M3x3 x n`, then view-proj (VU qwords 0-3) and a clip matrix (4-7) + `clipw` per vertex.
4. Lighting per vertex: 4 point lights (`erleng`/`rsqrt` = 1/distance, attenuation, N.L clamped by `max 0`) + ambient.
5. `ftoi4` to GS 12.4 fixed point, store to an output buffer, `xgkick` per batch (`xtop` double buffering).

All 8 checked variants have the same blend loop (r20eorg has none: unskinned effect program). So the PS2 per-vertex work is
exactly what the GE does in hardware: weighted bones (GE: up to 8 per vertex), 4 lights with attenuation, clip, project.

GE analogue (what the port should do):
- Send per-part bone matrices once per model and let the GE weight them (`GU_WEIGHTS`, `sceGuBoneMatrix`). No CPU
  pre-blend: the GE blend is free, the PS2 needed `MakeWeightPalette` only because VU1 memory is small.
- Bake the inverse bind matrix into the vertex data offline (vertices stored in bone space). Then bone matrix = part world
  matrix from `partsWorldCalc` as is: zero per-frame concat (PS2 does View x World x invBind per bone per frame).
- View goes in `GU_VIEW` once per frame, not into every bone matrix.
- Lights: up to 4 GE lights per model (PS2: one `LightSetModel` per model), set once per model, not per part.

### PS2 filters, memory, kernel bucket (2026-11-27)

- PS2 filters (`ps2_Bio4_Prog_filter.cpp`): `FILTER::copy_frame/copy_screen/paint_over/ga_convert/depth_map/trans_clut`,
  `FILTER00` contrast/spread/blur, `FILTER01` bokashi (blur, DOF by camera Z), `FILTER03` glare. All GS work: the
  frame and Z buffers sit in GS VRAM and are re-read as textures in another pixel format; a channel is pulled out with a
  CLUT (`ga_convert` = colour channel to alpha, `depth_map` = Z bytes through a CLUT). No CPU pixel work.
- GE analogue: the frame buffer is in VRAM and can be a texture directly. Read the 32-bit buffer as a T8 texture 4x as
  wide with a CLUT (byte offset picks the channel), depth through the VRAM depth mirror as a 16-bit texture. So the
  "A8 EFB copy" of filter03 = one GE sprite pass, no CPU.
- Memory: PS2 had 32 MB EE + 4 MB GS VRAM + 2 MB IOP + 2 MB SPU2, and loaded one native copy of each model (VIF packets).
  The port holds the GC model files in the GC heap (`re4_m_main` 18.8 MB) and the GE sidecars in a second heap
  (`RE4_HEAP_KB` 12544 KB): geometry is held twice. Fix like PS2: strip the GC vertex/display-list data offline from
  files whose draws come from the sidecar (keep headers, skeleton, collision), then shrink the GC heap.
- Kernel bucket (14.8 %, sampled PC 0x88025e78 in the interrupt manager): not psplink (user: memory-stick run, same fps).
  The PSP syscall exception is dispatched by the interrupt manager, so this is most likely our syscalls. Every
  `OSDisableInterrupts`/`OSRestoreInterrupts` (os.c `glue_lock`/`glue_unlock`) does 2x `sceKernelGetSystemTimeLow` for
  lock-hold stats; plus per-draw dcache writebacks, `sceKernelDelayThread(100)` yields, LwMutex contention. Count
  syscalls per frame per call site; take timing out of the lock path in release builds.

### GC geometry strip probe (2026-11-27)

- `glue_model_probe` (gx_dl.h, called from `cModInfoMgr::create` after `getBoundingBox`) counts the GC geometry of
  "strippable" models: every list stamped (gemodel.py STAMP), no shape table (0x2C), skinned only with flag bit 28 (GE skin).
  `stripprobe.txt` next to the EBOOT also points `vtxOrig`, `nrmOrig`, `pTex` at unmapped memory (0x0C000000 | low 26 bits;
  `glue_model_unpoison` restores them for the bounding box when a bin is created again).
- PPSSPP IR core (CORE=2), rapid route to frame 2160: 156 models created, 153 strippable; **0 invalid accesses** with the
  arrays unmapped (the game ran, 4560 instances / 120 frames, 2040 skinned). The only reader left is `getBoundingBox` at
  create time. Strippable bytes on this route: positions 538 KB, normals 339 KB, colours 5 KB, texcoords 367 KB, list
  bytes past the 12-byte stamp 1302 KB: ~2.5 MB of the GC heap.
- Strip (next): offline in conv.py after gemodel.model(): keep header, part headers + 12-byte stamps, weights, joint heads,
  blend/flip tables; replace the vertex array by two vertices (bbox min, max: getBoundingBox gives the same box) with
  nVtx = 2; drop normals, texcoords, colours, list bodies. The model bins sit inside packed containers, so the container
  tables (entry offsets) must be rewritten when a bin shrinks. Then lower the GC heap by the measured amount per room.

## Verification (user step 12)

Village fight + two other heavy scenes (r100 transitions, a many-enemy room). Report mean/max frame time, CPU ms, GE wait,
% frames > 33.3 ms, missed vblanks, top 10 hot functions; compare with dev_176-178.

## PS2 vs GC hot functions, round 2 (2026-11-27)

Method: for each hot function of the device profile (docs/profile_2026-11-27.md, real ms from cpusamp, 1 % = 0.6 ms/frame), the GC source in `decomp/src`
against the PS2 disassembly (`SLUS_211.34`, `psp-objdump -m mips:5900`, names from the name table; stripped statics found through their callers),
plus call counts per frame from fnprof. "PS2 logic" = early outs, culling, rate limits, LOD, tables; "VU0" = macro instructions of the function.
Gains are estimates: share of the cpusamp time that the change removes, not measured. Already compared in round 1 and not repeated: partsWorldCalc,
MakeWeightPalette, At_poly_line_ck, InverseKinematics, MotionHokan, matBlend, PSMTXConcat, cEmMgr::move, emMove, getPartsPtr, EmAtCheck, hitCheck2,
lineOverlap, MotionMoveCore, partsMatCalc, updateOldPos, MotionMove (pose skip, done).

### Differences found (PS2 does it differently; port change and expected gain)

1. **Lights per model capped at 4** (`cLightMgr::setModel2` 0.6 %, `natLightCompute` 1.1 %, `lights_select_new` 1.8 %, `ge_lit_send` 0.9 %, `LightModelSend` 0.4 %).
   PS2 `setModel2` (0x223BA0) clears 16 bytes (4 pointers; GC: 8), stops scanning at the 4th light (`slti s5,4`) and keeps the first four in index order
   (priority is read but unused). The VU1 programs have 4 point lights. GC / port: 8 slots, `natLightCompute` walks 8, `lightHitCheck` runs for every
   candidate (438 calls/frame, 4.5 per model). PS2's `lightHitCheck` is the same three volume tests, same order. Callers: same (once per model).
   Port: stop at 4 in `setModel2` (both the table scan and `setModel2_full`), `LightInfo.pLight` 4 deep in the readers (`natLightCompute` n = 4,
   `LightModelSave/Send` <= 4), `lights_select_new` then chooses among <= 4. Visual result = PS2 (not GC, which had 8). Expected 0.5-0.7 ms.
2. **`de_Boor_Cox` without the heap** (`mem_alloc` 46/frame, `Mem_free`, newlib lock 94/frame; HUD `idSysMove00` -> `FuncPathCalc`, 8 calls/frame).
   PS2 `de_Boor_Cox` (0x22B908, 246 instr, no calls inside) works on a 1360-byte stack frame: 4-column rows (`sll 4`) plus the knot vector at +1088.
   GC mallocs an (n+m) x m matrix row by row (`malloc_2dim_array_f32`, 4 `mem_alloc` per call) plus `q`, and frees them. Port: stack arrays
   `f32 B[72][4]`, `q[72]` (+ the same malloc path when n + m > 72 or order + 1 > 4). Expected 0.3 ms (fnprof: 0.6 ms instrumented in `IDSystem::move`).
3. **Sphere clip before the OT entry is taken** (`AddOtWorldPosRadius` / `AddOtModelPosRadius`, `MakeOtData` -> `GetPrimBuff` 637/frame).
   PS2 `OtSort` (0x254FA0) calls `sphere_clip` first (-> `collision_sphere_hexahedron`, VU0 version), then computes the depth key from the cached look vector
   (pG+0x150: negated, `lqc2` dot), and only then `OTW::Append`. GC allocates the entry first, then clips, and recomputes `CameraGetLookVecInverse` every call.
   Port: cull, then `MakeOtData`; read the look vector once per frame. Expected 0.15 ms.
4. **No per-sprite frustum test on PS2** (`AddOtWorldPosRadius` called 324x/frame by `EspTrans`: `re4_cull` 0.3 % + `collision_sphere_hexahedron` 0.4 % ~ 0.4 ms).
   PS2 `EspTrans` (0x1EA240) registers every live sprite through `EspOtSort` (0x1EAAE8: depth only, 6 VU0 instr; no `sphere_clip`); culling is the GS scissor.
   Port: keep the test (a drawn sprite costs ~5000 cycles, the test ~600) but make it cheap: view-space z first (reject behind the camera and past the
   fog/draw distance before the 6 planes), VFPU `vdot.t` for the planes. Expected 0.1-0.15 ms. Do not remove it.
5. **Effect colour: camera direction cached** (`cEsp::ChannelCol` 1.2 %). PS2 `ColorSet` (0x1EEF60) reads a ready-made direction vector from the effect system
   struct (`g_pEspSys` + 0x9BB0) for the distance fade; the port normalizes `Target - Campos` per sprite with `Del_far != 0` (44 of 252 sprites/frame). Port:
   `EspTrans` already computes the normalized `dir` once per frame: store it in `cEspSystem` and use it. Expected 0.1 ms. The rest of `ChannelCol`
   (2 D-misses/call on the 0x150-byte sprite, `EffIsSetFinalCol()` call per sprite) is not a PS2 difference.
6. **sin / cos** (`SINF` + `COSF` 1.0 %, `sinf`/`cosf` 0.6 %, `low_RotMatrix` 0.9 %; 1069 SINF + 1069 COSF per frame: 3 per `cEsp48` sprite (274 per frame),
   the rest from `low_RotMatrix` 1005/frame). PS2: `SINF`/`COSF` are thin wrappers of `Vu0Sinf`/`Vu0Cosf` (range reduction + polynomial on VU0, 92 instr); no tables,
   `low_RotMatrix` has the same zero-angle shortcuts and 3 sin + 3 cos. So PS2 does not call them less. Port (we are already VFPU): `SINF`/`COSF` run
   `LIMIT_ANGLE` (a subtract loop, 2286 cycles/call instrumented) before the VFPU sine; `sdkmath.c` `sinf` needs no wrap below |x| = 32. Drop `LIMIT_ANGLE`
   for |x| < 32, use one `vsin`/`vcos` pair (`vsincos` form) in `low_RotMatrix` (route it through `rotMatrixVfpu`, which `math_sub.cpp` already has).
   Expected 0.5-0.7 ms together.
7. **`EspCommonTrans` matrix chain** (2.4 %). PS2 builds the same chain (12 `PSMTXConcat`, 6 `PSMTXRotRad`, 3 `low_RotMatrix`, 7 `PSMTXMultVec` call sites); its
   26 VU0 instructions only write the identity rows (`qmfc2 vf0` + `prot3w`); the vertex math is `EspCalcVertex*` + `sceVu0FTOI4Vector` + VU1. No early out,
   no rate limit, no LOD. Port (not PS2): per sprite 163 `PSMTXRotRad` + 110 `low_RotMatrix` + 660 `PSMTXConcat` per frame. `m_Mat` starts as
   `diag(sx, sy, 1)` plus translation, so `R * m_Mat` is `[c*sx, -s*sy, 0, c*tx - s*ty; s*sx, c*sy, 0, s*tx + c*ty; 0 0 1 0]`: one `vsin`/`vcos`, 8 multiplies,
   no `PSMTXRotRad`, no first `PSMTXConcat`; skip rotation and concat when the angle is 0. Expected 0.4-0.7 ms.
8. **Vectorised on PS2, scalar here**: `penClothAtCkParallel` 0.4 % (132 calls/frame): PS2 cloth (`PenClothMove`, `Move2`, `Move3`) runs 228-249 VU0 macro instructions in
   ~1400-1900 (12-16 %), `PSVECNormalize` is 9 of 12 VU0. The GC function normalizes `d` (sqrt + divide) and then takes `SQRTF(lenSq)` again. Port: `len = sqrtf(lenSq)`,
   `nd = d / len` (one sqrt); VFPU dot for the sphere loop. `C_VECNormalize` 0.4 %: PS2 `PSVECNormalize` = vmul, vadd, vrsqrt, vmulq (no divide);
   port = `1/sqrtf` (sqrt.s + div.s ~ 60 cycles): `vrsq.s` through `mtv`/`mfv`. Together expected 0.2 ms.

### Same logic on PS2 (nothing to copy; port-side ideas are marked)

- `HermiteInterpolation` 1.6 % + `hermite` 0.3 % + `Fcc_get_data_011` 0.4 %: PS2 0x232338, 760 instr, 0 VU0, same history-index search, same 16-entry decoder table (0x325480),
  same call from `MotionMoveCore`. Nothing is skipped except through the pose skip (done). Port idea: inline the format-5 decode (571 calls/frame of
  `Fcc_get_data_011`, 6-byte keys) and `hermite` (1000 calls/frame) into `HermiteInterpolation` like `hermiteKeyValue` already does for exact keys: ~0.3 ms.
- `updatePartWorld` 1.1 %: the inline body of `partsWorldCalc` (round 1: PS2 143 VU0 of 492). Port-only part: the non-uniform parent scale branch. Remaining cost is
  D-misses (2.9 per call, 1135 calls/frame). No PS2 change.
- `ExecOt` 0.9 % (23 calls/frame, 63 D-misses per call) + `ClearOt`: PS2 `OTW::Exec` kicks DMA, no bucket walk. Port idea: ~1300 buckets x 12 B are rebuilt and
  walked every frame (world table 0x400, model table 0x80); keep a bitmap of used buckets and clear/walk only those: ~0.5 ms.
- `EspTrans` 0.9 %, `EspMove` 0.6 %: same loops as GC (PS2 drops the debug counters). Port bug found: `esp_next_slot` (esp.cpp) calls `esp_live_find` (binary search) for
  every slot because its "last position" test looks at slot `k` after the walk moved on (`i = live[k] + 1`): 455 searches/frame in each of EspMove and EspTrans.
  Store `s_k = k + 1`. ~0.3 ms. 457 sprites are alive; 274 are `cEsp48` (three `sinf` each), which is data, same on PS2.
- `cAtariInfo::getPos` 0.6 % (785 calls/frame instrumented; 389 from `EmAtCheck`): PS2 0x1A62C0: `RotVector` (scalar) + VU0 add, same call pattern from
  `EmAtCheck` and `At_em_sphere_*`. Port idea: per-frame cache of the body world position per (model, body) while the model has not moved: 0.2 ms.
- `cEsp::CommonMove` 0.5 %: same logic, VU0 vector adds (26 instr), radius by VU0 sqrt. Nothing to gain beyond what the `sinf` item gives for `cEsp48`.
- `cSatBlock::hitCheckSphere` 0.5 %: PS2 0x1A28D8, 408 scalar instr, the same box test then four `lineCross`; same callers (553 calls/frame). No change.
- `espDeleteOne` 0.4 %: PS2 `EspDelete` is the same scan over all slots; callers are the same ~20 `EffectEspDelete` sites in the enemy modules (3.3 calls/frame x 440 live
  sprites = 1464 `espDeleteOne`). Port idea: per-(Core_flg, Core_kind) live counters so an `EspDelete` with no match returns at once: 0.25 ms.
- `collision_sphere_hexahedron` 0.4 %: PS2 0x21BE50, the same 6-plane test with VU0 (16 of 46 instr); called from `sphere_clip` for models only (see item 4).
- `LightModelSend` 0.4 %, `ExecOt`, `ModelBatchDraw`, `nr_*`, `box_test`: port-only render code (PS2 builds a VU1 packet per model: see "Render and lighting vs PS2").
- `ModelTrans` 1.0 %: PS2 `AppendModelOt` = radius (VU0 sqrt) + `OtSort`; no occlusion test, no per-part work. Port-only addition: the occlusion box walks the
  bone list (up to 160 parts, 8-10 D-misses per call) **before** the frustum test, so it also runs for models that are culled right after. Run `re4_occl_hidden`
  after `AddOt*` succeeded (or use the model sphere): ~0.3-0.5 ms.
- `EspMove`, `EspCommonTrans` callers: not called less often on PS2 as far as the loops go (same live-slot walk; the pool size comes from the room table `CONS_R_NESP`, same data). Whether PS2 spawns fewer sprites (`EspSeqSet` 7 KB on PS2) was not compared.

### Order for the Opus agent (expected ms, real, estimates)

1 lights cap 4 (0.5-0.7), 6 sin/cos (0.5-0.7), 7 EspCommonTrans chain (0.4-0.7), ExecOt bucket bitmap (0.5), ModelTrans occlusion order (0.3-0.5), esp_next_slot fix (0.3),
2 de_Boor_Cox stack (0.3), Hermite inline (0.3), EspDelete counters (0.25), getPos cache (0.2), 8 (0.2), 3 + 4 + 5 (0.35). Sum ~4-5 ms of the 60.

## PSP assembly and packet work order (2026-11-28)

Release target is a presented frame every two vblanks with audio enabled. The new
profiler-free control measured r100 at 66.85–68.15 ms and r103 at 74.43–77.09 ms
(dev_perf30_100_control and dev_bbstate30_control). Work on both limits.

1. Pin the ELF, disc, clock, input and camera. Profile r103 once for attribution.
   Capture candidate and control with PROFMOD=none, enabling the candidate after the
   combat camera settles. Compare draw, clip, pose, audio and player checkpoints.
   Keep a scalar reference and a runtime switch for each kernel until it passes.
2. Pilot At_poly_line_ck_dir. Compare the PS2 At_poly_line_ck (85 VU0 instructions)
   with the PSP ELF's scalar plane distances, cross products and edge tests. Stage
   the segment direction once per block walk. Implement a single VFPU leaf holding
   the segment and normal through the plane and edge tests. Read three-component
   vectors without reading a fourth word past the allocation. Preserve early exits,
   visit order and the accepted polygon, normal and hit point. Replay edge contacts,
   parallel rays and degenerate triangles before a device timing. The older village
   profile put this leaf at 0.87 ms/frame, so it is a feasibility test.
3. Port the PS2 render submission pattern. Start with contiguous billboard runs:
   r103 submitted 21,600 quads in 1,680 runs per 120 frames. Test state reuse and
   interior MODEL-only submission, preserving order and camera changes. Both
   candidate screenshots matched at tick 2220. The first state-only PSP A/B showed
   -0.99 ms mean swap with different clip counts and player coordinates, so repeat
   in a fixed scene before enabling either path. Extend only to high-coverage
   model/material runs. The archived whole-rigid packet benchmark regressed.
   Matched r103 recipe: use `port/tools/device/input_r103_fixed_render.txt` on
   both snapshots. It enters the combat camera at tick 2000 and has no movement
   after tick 2300. Set each snapshot's root `bbrunstate.txt` to `1 2640` for
   control and `2 2640` for candidate (same binary, input and assets); mode 2
   becomes active only after the fixed-camera settling window. Capture frames
   2640-3000, with `PROFMOD=none` for cadence, then repeat with cpusamp for
   attribution. Require matched player checkpoints, audio/SFX, clip counts and
   rendered checkpoints before comparing time. The activation log must say
   `billboard run-state mode 2 active at frame ...` within the sample window.
   Optional aggressive visual-density probe: place `25` in
   `ms0:/PSP/GAME/RE4PSP/bbdensity.txt` to retain 25% of eligible far static
   billboards. The retained set hashes the model key and world transform, so it
   is stable across camera motion and draw order. Close models remain unchanged;
   dynamic and skinned models are excluded. Remove the file to restore the full
   set. This probe omits the other 75% entirely and is not a release default.
   Geometry merging is rejected for the current 12 m / 25% profile. The
   `dev_batch30_on` hardware log reports 120 billboard draws in 120 queue flushes
   per 120 frames: the retained set has no adjacent billboards to merge. The
   100% control has 21,600 draws in 1,680 flushes (12.9 per flush), but those are
   only draw-order runs; each quad still uses its placement's own model matrix
   and mesh fraction (`nr_bb_flush` / `nr_bb_draw2`). Combining across placements
   would require CPU pre-transforming vertices and changing float evaluation order.
   The logs do not record enough per-quad material/matrix identity to establish a
   larger compatible run, and there is no matched PSP image/timing result for that
   transform path. Keep the existing queue and state reuse; do not add geometry
   merging from these counts alone.
4. Compare partsWorldCalc, MakeWeightPalette, MotionHokan and matBlend with the
   current PSP pose kernels. Record parent loads, spills, bone uploads and consumers
   before changing assembly. Fuse a producer and its immediate consumer only where
   the intermediate matrix has no other use. Keep GE weights, animated attachments,
   nonuniform scale and aliasing behavior. Test poses in combat, aiming and reloads.
   Try scratchpad only for a contiguous working set reused enough to repay staging.
5. Profile Hermite key search and interpolation separately. The PS2 sampler at
   0x232338 is scalar. The format-5 arithmetic A/B measured -0.03 ms/frame (within
   noise), so do not expand it into a PSP kernel without a repeatable gain. Offline
   layout feasibility check (2026-11-28): em10.drs FCV entry 18, a 117-frame,
   27-joint animation, has 81 axis streams and 1,647 keys (1,229 format-5 keys,
   7,374 key bytes). Its format-5 stream footprint is 9,994 B (9.76 KiB),
   including the u16 key counts and frame arrays (7,374 key bytes + 2,458 frame
   bytes + 162 count bytes); the complete FCV entry is 15,744 B (15.4 KiB).
   At normal forward 30 fps cadence, history advances 1,566 times
   over 9,396 inter-frame axis updates; it stays put 7,830 times and never advances
   more than one key in a frame. Each interpolation reads a count, current/next
   frame, and the two selected value/tangent pairs; the history index already
   bounds the search to the current or adjacent key. Each query reads a count,
   current/next frame, and two selected value/tangent pairs (about 14 bytes from
   the stream before cache-line effects); paired key payloads are already
   contiguous within each axis. Interleaving frame numbers with payload could
   reduce separated frame/key line touches, but cannot reduce the 15.4 KiB entry's
   footprint. The sampler is profiled as D-miss-bound in dev_cp103_1128, and an
   unaligned-load experiment already failed to reduce those misses or time
   (dev_r4m103_1128). With interpolation arithmetic only -0.03 ms in A/B and key
   history advancing once per 6 frames on average, this sample does not establish
   that a layout conversion would lower first-touch misses across many active
   motions. Reject the layout pilot until a cache-line A/B demonstrates that gain;
   retain legacy FCV assets and their direct reader.
6. In r100, benchmark the staged T4/T8 room against the same-binary old-disc
   control. Attribute the residual GE time to actual scenery submissions. Compare
   GC r100 SMD4 work 2/BIN0 (340 source triangles) with PS2 work 2/BIN127 (164)
   for bounds, materials, coverage and post-LOD submitted vertices. Preserve GC work
   IDs and collision. The earlier raw pilot misread the SMD texture pointer table:
   its first word is an offset, and work texture ID zero references that first
   word. The r100 SMD4 bank at 0x26c9d0 + 0x10 contains 55 textures. Slot 52
   decodes to 128 × 128 pixels and 16 colors (RGBA SHA-256
   a934fa6286a15b26abf6fa33a6145bd0cb2b065d07a1a16526e009e0afc1d092).
   Pair the PS2 model with its own UVs and texture; preserve placement and collision.

7. Re-profile after each accepted change. Report p95, worst frame and missed vblanks
   in both rooms, then fights, camera swings and transitions. Function timings overlap
   and are ceilings on savings. Do not add them to predict the final frame rate.

### Delegated implementation and verification

The coordinator owns builds, emulator and device runs, and the decision to enable a candidate. Implementers use separate source files and leave experimental paths selectable. Existing uncommitted work is the baseline.

| Owner | Implementation | Verification |
|---|---|---|
| Collision | PSP VFPU triangle/segment kernel with scalar fallback | Compare hit classification, polygon, normal and point, including boundary cases |
| Rendering and assets | Review existing billboard prototypes, complete repeatable fixed-scene comparisons and a bounded r100 PS2 mesh pilot with material and bounds checks | Compare framebuffer, geometry, audio and PSP cadence with pinned disc and ELF |
| Pose and motion | Inspect matrix producer/consumer pairs and common Hermite keys, implement supported optimizations with reference paths | Compare poses, interpolated values, attachment transforms and real-device timings |

A source change, a successful link, and a device speedup are reported separately. Release defaults require a matched workload and repeatable improvement.

#### Independent verification, November 28

| Trial | Physical PSP result | Decision |
|---|---|---|
| Six regenerated r100 assets, same executable and title route | Four 120-frame windows improved from 66.85–68.15 ms to 47.99–48.88 ms. All 480 candidate intervals still exceeded 34 ms. | Largest measured gain. Compare the six changed assets individually and check coverage in motion before promoting the staged disc. |
| Delayed billboard state in r103 | Three windows improved by 1.26 ms on average. Draw counts agreed, but clip output and route coordinates differed slightly. | Keep selectable and repeat with an identical view. |
| Format-5 Hermite fast path | 400,000 bit-exact host cases. Device delta was −0.03 ms and clipping counters differed. | Keep opt-in. |
| Collision VFPU | After correcting hit-point rounding, emulator comparison matched 1,150,000 classifications and all 34,774 hit points. | Physical PSP matched all 1,120,000 classifications and 33,898 hit points in the last reported sample. Candidate averaged 0.36 ms slower across three windows with differing clip counts. Keep the scalar default. |

Device captures are in build/run under perf30control, perf30textures, dev_agents30render, dev_agents30motion and dev_agents30collision2. The staged r100 build still needs roughly 15 ms per frame to sustain 30 fps on the measured route.

### Playability-first quality budget

The PSP version can remove decoration, shorten sightlines, simplify materials and reduce resolution. The earlier visual-equivalence gates apply to arithmetic substitutions. For intentional detail cuts, compare identical input, room, camera, enemies, collisions, interactions, audio and frame pacing. Record the expected drop in submitted geometry. Inspect a moving camera for flicker and check that routes, doors, pickups and enemy attacks stay legible.

1. On the staged r100 assets, sweep a shorter scenery draw distance. In r103, thin decorative billboards using stable placement selection. Measure each independently and then combine the winners.
2. For geometry-heavy rooms, simplify opaque scenery offline and collapse decorative draws. Keep original collision and work IDs. A PS2 proxy may use a simple PSP material where the original texture mapping is unavailable. Check traversal and silhouette coverage.
3. If the graphics engine still limits a room, test a smaller world framebuffer with the HUD at display resolution. Compare GPU wait and presented frame intervals. For CPU-bound combat, prioritize removing submissions and animation work for distant decoration.
4. Accept a profile after physical PSP runs through traversal, combat and transitions with audio enabled. Record p95, worst interval and missed two-vblank deadlines against the 30.0 ms target, alongside missed display vblanks.

First combined r103 hardware trial, same executable and fixed input, audio enabled: 12,000-unit scenery cap and 25% billboard retention cut the four equal 120-frame means from 75.46 to 52.72 ms (13.3 to 19.0 fps). Final player position and camera angles agreed. Triangles at that checkpoint fell from 50,552 to 41,735. All 480 reduced-detail intervals exceeded 34 ms, p95 was at most 56 ms and worst was 55.85 ms. CPU time at the checkpoint was 49.6 ms and GE wait 2.5 ms. Prioritize fewer CPU-side scene submissions and cheaper visible models. The two settings were timed together. Captures are build/run/dev_play30_ctl.log and build/run/dev_play30_cut.log.

Physical PSP r103 follow-up against the 30 ms budget: the 6 m scenery/10% billboard/early LOD profile averaged 49.05 ms. At fixed 12 m/25% quality the fused pose traversal ran 2,280 times per 120 frames and averaged 52.79 ms versus 52.72 ms control. The submission light-origin reuse and enemy route reset build averaged 52.83 ms. These trials establish no native frame-time improvement.

The combined staging disc build/disc_ps2play30 includes the isolated PS2 r100 mesh/texture and rebuilt pl00/em10 characters. It booted on hardware and averaged 47.18 ms across 480 r100 frames (49 ms p95 upper bound, 51.60 ms worst). At the same final player/camera checkpoint, CPU was 46.4 ms and GE wait was 0.6 ms. Full progression and other room imports remain unverified. The simplified PSP scenery sidecar is a separate experiment in build/disc_30_simple_r100.

A static batching audit of rigid, opaque, non-guarded parts found 128 eligible adjacent part pairs in r100 and 165 in r103 before material comparison. Every pair used different texture IDs. Batching across these parts would require texture atlasing or another way to share texture state. The tested clipped-state reuse switch saved zero calls on the 12 m r103 route.

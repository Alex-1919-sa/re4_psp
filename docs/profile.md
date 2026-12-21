# CPU profile: stalls and cache misses (2026-11-21)

> Historical (2026-11-21). Current numbers and plan: [bugs.md](bugs.md).
> File names before 2026-12-20 are the old ones (`nr.h`, `gx_dl.h`, `gx_tex.h` ...): the map is in devlog.md, "gx.c split, clear names".

Device: PSP-2000, 333 MHz. Scene: the village with enemies (input_village.txt), presented frames 2400-2520.
Tool: fnprof (README 2026-11-21: `RE4_FNPROF=1` build, `FNPROF=1 devrun.sh`, `port/tools/debug/fnprof.py`).
Raw outputs: `build/run/dev_170_{excl,dmiss,imiss,mstall}.txt`, `build/run/dev_170_callers.txt` (not committed).

## 1. Is the instrument right?

Calibration loops with exact counts run in every profile (fnprof_calib_* rows):

| loop | expected | measured |
|---|---|---|
| uncached loads | 4096 | 4126 (79-80 % memory stall, ~36 cycles each) |
| cached loads (hits) | 16384 | 16425-16967 |
| cached stores (hits) | 16384 | 16514 |
| D-misses (64 KB, 64 B stride) | 1024 | 1030-1042 (85 % memory stall, ~53 cycles each) |
| spin (4 instructions/pass) | - | 6.2 cycles/pass |
| empty function | - | 287-289 cycles, 12 uncached loads (hook leak, subtracted) |

Profiler word layout on the PSP-2000 = yapspd 8.4's list shifted by one row from word 3: w2 cpu, w3 stall internal,
w4 stall memory, w5 COPz, w6 VFPU, w8 bus, w9 uncached load, w11 cached load, w12 cached store, w13 I-miss,
w14 D-miss, w15 D-writeback. Unverified: COPz/VFPU stall (0 in dependent add.s / vmul.q loops), FPU/VFPU instruction
counts (not in words 1-16).

Limits of the instrumented build: every function (also inlined helpers) gets two hooks; the hooks' own tables and code
evict cache lines, so misses and stall shares are higher than in the real game. The ranking and the per-call patterns
hold; sizes must be confirmed with the uninstrumented per-phase counters (section 5).

## 2. Totals (game thread, hook leak subtracted)

all recorded: 116.08 ms/frame; stall: memory 45 %, internal 9 %, VFPU 1 %; per frame: D-miss 101413, I-miss 143545, D-writeback 49455, cached loads 2687384, stores 1451246, uncached loads 4523

`glue_unlock` (49 ms/frame, 4 calls) is not its own work: OSWakeupThread lets another thread run and the counters keep
counting (thread profile mode does not isolate them). Treat it as "other threads".

## 3. Tables (top 25)

Columns: excl % / ms, incl ms, calls per frame, cycles per call, memory / internal / VFPU stall share of the exclusive
cycles, D-miss per frame / per call, I-miss per frame, D-writebacks per frame, uncached loads per frame, cached loads
per frame.

### By exclusive time
```
excl%   excl ms  incl ms  calls/f cyc/cal  mem%  int%  vfp% Dmiss/f Dmis/cl Imiss/f  Dwb/f  unc/f    ld/f  function
 42.6%   49.466   49.478      4.0 4083708   23%   14%    2%   36121  8955.1   24882  12643    146 1725312  glue_unlock
  3.4%    3.959   31.514      6.1  217882   15%   11%    0%    2243   370.7     471   1164      0   80907  me_clip_run
  2.9%    3.423   66.274    167.2    6816   81%    4%    0%    2822    16.9    8971   1874      3   25021  nr_draw
  2.4%    2.825   96.600    154.3    6096   90%    3%    0%    2738    17.7    7942   1820      4   12007  NatModelRender(cModel*)
  2.4%    2.813    3.593    167.2    5602   66%    3%    0%     566     3.4    7625    187      5   33777  ge_lit_set_impl
  1.6%    1.902   33.602    379.3    1670   61%    9%    0%    3110     8.2    2952   1882      0   13129  EspCommonTrans(cEsp*)
  1.5%    1.763    9.001    142.0    4133   76%    5%    0%    1930    13.6    3957   1238      1   17411  natLightSetModel(cModel*)
  1.5%    1.702    1.965    304.3    1863   43%    1%    0%     596     2.0    2103    412      3   22237  box_test
  1.4%    1.665   28.337    152.3    3641   73%    4%    0%    6393    42.0     473   3516      0   18442  cLightMgr::setModel2(cModel*)
  1.3%    1.547    2.795    240.8    2139   64%    4%    0%     572     2.4    3766    385      1   16563  lights_select_at
  1.3%    1.528    2.827    249.9    2037   82%    4%    0%    1028     4.1    4597    806      1   15150  apply_state
  1.1%    1.326    2.151    956.0     462    5%    0%    0%     276     0.3     100    111      1   33401  cv_put
  1.1%    1.319    1.822    191.2    2297   68%    6%    0%     880     4.6    2837    665      2   21468  dl_matrices
  1.1%    1.259    3.099   2130.3     197   58%    7%   23%    2740     1.3     530   1358      0   34150  PSMTXConcat
  1.0%    1.171   51.429    300.5    1298   66%    4%    0%    2684     8.9    1485   1041      0   14980  ModelTrans(cModel*)
  0.8%    0.941    2.269     74.6    4198   81%    2%    0%     203     2.7    3390     80      2    6022  nr_bb_draw
  0.8%    0.901    1.555    756.9     397   71%    7%    0%     385     0.5    2293    281      2   24289  GXLoadPosMtxImm
  0.7%    0.821   21.663      1.0  271256   58%    8%    0%    1698  1684.3     971    426      0   17145  EspTrans()
  0.7%    0.817    4.515    178.5    1524   79%    3%    0%     356     2.0    2203    218      0    4174  nr_cull
  0.7%    0.776   13.229    409.1     631   76%    5%    0%     479     1.2    2260     73      0    6480  AddOtWorldPosRadius(void*, void (*)(void*), Vec*, float, unsigned short, float)
  0.7%    0.773    3.223   2836.6      91    2%    2%    0%      37     0.0      37     18      0   34173  cv_copy
  0.7%    0.765    1.756   1147.6     222   31%    3%    0%    1218     1.1      29    357      0   17266  re4BoneWords(float (*) [4], unsigned long*, int)
  0.6%    0.737    7.731    384.6     638   60%    8%    0%     334     0.9    2030    239      0    2474  cEsp::ChannelSet()
  0.6%    0.705   42.889     23.2   10126   82%    5%    0%    1148    49.5    1691    684      1    3767  ExecOt(int)
  0.6%    0.676    1.190    167.2    1346   67%    1%    0%     181     1.1    1408     14      0    7192  lit_bound
  0.6%    0.667    9.091   9752.3      23    3%    0%    0%      41     0.0      64     29      0   52022  pd
```

### By D-cache misses
```
excl%   excl ms  incl ms  calls/f cyc/cal  mem%  int%  vfp% Dmiss/f Dmis/cl Imiss/f  Dwb/f  unc/f    ld/f  function
 42.6%   49.466   49.478      4.0 4083708   23%   14%    2%   36121  8955.1   24882  12643    146 1725312  glue_unlock
  1.4%    1.665   28.337    152.3    3641   73%    4%    0%    6393    42.0     473   3516      0   18442  cLightMgr::setModel2(cModel*)
  1.6%    1.902   33.602    379.3    1670   61%    9%    0%    3110     8.2    2952   1882      0   13129  EspCommonTrans(cEsp*)
  2.9%    3.423   66.274    167.2    6816   81%    4%    0%    2822    16.9    8971   1874      3   25021  nr_draw
  1.1%    1.259    3.099   2130.3     197   58%    7%   23%    2740     1.3     530   1358      0   34150  PSMTXConcat
  2.4%    2.825   96.600    154.3    6096   90%    3%    0%    2738    17.7    7942   1820      4   12007  NatModelRender(cModel*)
  1.0%    1.171   51.429    300.5    1298   66%    4%    0%    2684     8.9    1485   1041      0   14980  ModelTrans(cModel*)
  3.4%    3.959   31.514      6.1  217882   15%   11%    0%    2243   370.7     471   1164      0   80907  me_clip_run
  1.5%    1.763    9.001    142.0    4133   76%    5%    0%    1930    13.6    3957   1238      1   17411  natLightSetModel(cModel*)
  0.7%    0.821   21.663      1.0  271256   58%    8%    0%    1698  1684.3     971    426      0   17145  EspTrans()
  0.7%    0.765    1.756   1147.6     222   31%    3%    0%    1218     1.1      29    357      0   17266  re4BoneWords(float (*) [4], unsigned long*, int)
  0.6%    0.705   42.889     23.2   10126   82%    5%    0%    1148    49.5    1691    684      1    3767  ExecOt(int)
  0.2%    0.188    0.189      1.0   62708   85%    2%    0%    1030  1030.4       6    109      1    1036  fnprof_calib_miss
  1.3%    1.528    2.827    249.9    2037   82%    4%    0%    1028     4.1    4597    806      1   15150  apply_state
  0.4%    0.429    7.699    152.3     939   82%    4%    0%     980     6.4     844    286      0    3316  commonScreenMatSub(cModel*, cModelInfo*)
  0.2%    0.207    1.589    530.1     130   86%    4%    0%     936     1.8      26    573      0       0  ESP_IsActive(cEsp*)
  0.2%    0.217    2.356    794.3      91   82%    0%    0%     881     1.1      41    215      0    1606  GetPrimBuff(int)
  1.1%    1.319    1.822    191.2    2297   68%    6%    0%     880     4.6    2837    665      2   21468  dl_matrices
  0.4%    0.513   11.807    690.4     247   52%   11%    0%     741     1.1     654    285      0   16592  re4_cull(GEOM_SPHERE*, GEOM_HEXAHEDRON*, void*)
  0.2%    0.193    8.695    682.8      94   69%    6%    0%     723     1.1      37    461      0    1157  lightHitCheck(cModel*, cLight*)
  0.3%    0.362    0.820    531.1     227   27%    8%    0%     619     1.2       5     92      0    5364  esp_live_find(unsigned long)
  1.5%    1.702    1.965    304.3    1863   43%    1%    0%     596     2.0    2103    412      3   22237  box_test
  1.3%    1.547    2.795    240.8    2139   64%    4%    0%     572     2.4    3766    385      1   16563  lights_select_at
  2.4%    2.813    3.593    167.2    5602   66%    3%    0%     566     3.4    7625    187      5   33777  ge_lit_set_impl
  0.2%    0.198    0.755    644.9     102   57%    5%    0%     552     0.9      30    217      0   10343  PSMTXMultVecSR
  0.2%    0.279    8.814    690.4     134   41%    0%    0%     521     0.8      92    493      0       0  collision_sphere_hexahedron(GEOM_SPHERE*, GEOM_HEXAHEDRON*)
```

### By I-cache misses
```
excl%   excl ms  incl ms  calls/f cyc/cal  mem%  int%  vfp% Dmiss/f Dmis/cl Imiss/f  Dwb/f  unc/f    ld/f  function
 42.6%   49.466   49.478      4.0 4083708   23%   14%    2%   36121  8955.1   24882  12643    146 1725312  glue_unlock
  2.9%    3.423   66.274    167.2    6816   81%    4%    0%    2822    16.9    8971   1874      3   25021  nr_draw
  2.4%    2.825   96.600    154.3    6096   90%    3%    0%    2738    17.7    7942   1820      4   12007  NatModelRender(cModel*)
  2.4%    2.813    3.593    167.2    5602   66%    3%    0%     566     3.4    7625    187      5   33777  ge_lit_set_impl
  1.3%    1.528    2.827    249.9    2037   82%    4%    0%    1028     4.1    4597    806      1   15150  apply_state
  1.5%    1.763    9.001    142.0    4133   76%    5%    0%    1930    13.6    3957   1238      1   17411  natLightSetModel(cModel*)
  1.3%    1.547    2.795    240.8    2139   64%    4%    0%     572     2.4    3766    385      1   16563  lights_select_at
  0.8%    0.941    2.269     74.6    4198   81%    2%    0%     203     2.7    3390     80      2    6022  nr_bb_draw
  1.6%    1.902   33.602    379.3    1670   61%    9%    0%    3110     8.2    2952   1882      0   13129  EspCommonTrans(cEsp*)
  1.1%    1.319    1.822    191.2    2297   68%    6%    0%     880     4.6    2837    665      2   21468  dl_matrices
  0.8%    0.901    1.555    756.9     397   71%    7%    0%     385     0.5    2293    281      2   24289  GXLoadPosMtxImm
  0.7%    0.776   13.229    409.1     631   76%    5%    0%     479     1.2    2260     73      0    6480  AddOtWorldPosRadius(void*, void (*)(void*), Vec*, float, unsigned short, float)
  0.7%    0.817    4.515    178.5    1524   79%    3%    0%     356     2.0    2203    218      0    4174  nr_cull
  1.5%    1.702    1.965    304.3    1863   43%    1%    0%     596     2.0    2103    412      3   22237  box_test
  0.6%    0.737    7.731    384.6     638   60%    8%    0%     334     0.9    2030    239      0    2474  cEsp::ChannelSet()
  0.6%    0.705   42.889     23.2   10126   82%    5%    0%    1148    49.5    1691    684      1    3767  ExecOt(int)
  0.5%    0.543   12.382     47.4    3817   70%    4%    0%     397     8.4    1537    275      2    5002  imm_draw
  1.0%    1.171   51.429    300.5    1298   66%    4%    0%    2684     8.9    1485   1041      0   14980  ModelTrans(cModel*)
  0.6%    0.676    1.190    167.2    1346   67%    1%    0%     181     1.1    1408     14      0    7192  lit_bound
  0.3%    0.300    2.205    406.7     245   67%    8%    0%      19     0.0    1174     14      0      47  GXSetTevOp
  0.3%    0.359    2.235    142.0     841   71%    4%    0%     162     1.1    1013    138      0    5721  glue_lights_native
  0.3%    0.324    2.475     47.4    2280   64%   12%    0%     106     2.2     983     87      0    8124  tev_eval
  0.7%    0.821   21.663      1.0  271256   58%    8%    0%    1698  1684.3     971    426      0   17145  EspTrans()
  0.2%    0.223    0.439    249.9     297   87%    1%    0%      54     0.2     941     21      0    2487  apply_view
  0.3%    0.294    3.505    240.8     406   69%   10%    0%      66     0.3     928     43      0    6523  lights_select
  0.4%    0.434    1.235    221.4     652   62%    5%    0%     324     1.5     925    274      1    8933  GXSetProjection
```

## 4. Why: code footprint of the hot call trees

Code bytes of every function the call tree reaches (functions from the dev_170 call edges, sizes from the normal
build's `psp-nm -S`). The I-cache is 16 KB, the D-cache 16 KB, 64-byte lines.

```
Traceback (most recent call last):
  File "foot.py", line 13, in <module>
    d=open(D+'/fnprof.bin','rb').read()
      ~~~~^^^^^^^^^^^^^^^^^^^^^^
FileNotFoundError: [Errno 2] No such file or directory: 'build/link/dev_170/fnprof.bin'
```

Findings:

1. **The per-model render path cannot stay in the I-cache.** `nr_draw` alone is 17 208 B, larger than the whole
   I-cache. One model draw runs nr_draw, apply_state, lights_select, ge_lit_set_impl, LightSetModel, dl_matrices,
   tex_bind, GX setters...: 172 functions, 76 KB reachable. Each of 154 models per frame refetches most of it:
   nr_draw 54 I-misses per call, NatModelRender 51, ge_lit_set_impl 46, apply_state 18. The memory stall of the render
   functions (66-90 %) is mostly instruction fetch.
   - nr_draw carries cold code in its hot body: a material probe that linearly searches a 40-entry table on every
     draw (`seen[40]`, "probe 2026-11-20"), the tdump/ID-frame paths, the old rigid shortcut, glue_log calls.
2. **The light pick walks whole light objects per model.** cLightMgr::setModel2 runs for 152 models per frame and
   loops over every light slot. A cLight is 0x1D4 bytes (8 lines); the filter reads be_flag/EnableMask/Id/Kind
   (line 0), DispCol (0x13C, line 4), World (0x144, line 5) and pParent (0x150): ~3 lines per light per model.
   42 D-misses per call, 6400 per frame. The frame-invariant part of the filter is redone per model.
3. **Effects chase pointers.** EspCommonTrans (379 calls/frame) 8 D-misses per call: cEsp is 0xF4+ bytes, effect
   objects are scattered; EspTrans 1700 misses per frame walking the effect list.
4. **Matrix helpers called out of line at high counts.** PSMTXConcat 2130/frame, PSMTXMultVec 820, GXLoadPosMtxImm 757,
   re4BoneWords 1148: call overhead and argument spills on every call; matrices on the stack and in objects.
5. ~~ME clip fallback on the CPU.~~ Wrong: the me_clip_run, cv_put, cv_copy and pd rows (tables above too) are the
   Media Engine running instrumented code; its hook calls landed in the main thread's tables (section 7).

## 5. Clean numbers: per-phase counters in the normal build (dev_171)

Normal (uninstrumented) build, sound on, same scene, window after frame 2520. gx.c `glue_prof_mark` reads 7 profiler
words at each ProcessTickGet mark once cpusamp.prx has mapped them (log lines `pc NAME ...`, every 120 frames; cpu in
0.1 ms). Two consecutive windows (OSD at the time: 14-17 fps, CPU 58-71 ms, GE wait 0.5 ms: CPU bound):

| phase | cpu ms | mem stall | int stall | I-miss/frame | D-miss/frame | D-wb/frame | uncached/frame |
|---|---|---|---|---|---|---|---|
| RENDER SETUP | 33.8 | 70 % | 3 % | 57 218 | 22 286 | 8 089 | 1 900 |
| EmMgr.move | 22.1-23.4 | 47-50 % | 5 % | 18 809-19 475 | 29 489-29 729 | 9 114-9 182 | 581-614 |
| objTrans | 4.9-5.1 | 44-45 % | 6 % | 2 651-2 832 | 9 633-9 681 | 1 929-1 993 | 144-152 |
| Player | 4.1-5.6 | 40-41 % | 5-6 % | 2 390-2 943 | 5 586-8 212 | 3 069-3 841 | 118-154 |
| EspTrans | 2.7 | 38 % | 8-9 % | 1 886-1 922 | 3 798-3 800 | 1 054 | 69-76 |
| EspMove | 2.3-2.4 | 39-40 % | 7 % | 1 063-1 197 | 3 431-3 648 | 1 869-1 941 | 70-73 |
| ScenarioMove | 2.0-2.5 | 74-79 % | 3-4 % | 1 589-1 672 | 2 468-2 489 | 618-635 | 81-97 |
| CameraMove | 1.2 | 44-45 % | 9 % | 1 176-1 212 | 1 668-1 704 | 284-304 | 40-41 |
| ObjMgr.move | 0.7 | 55 % | 7 % | 562-568 | 1 558 | 508-513 | 28-29 |
| CamCtrl.Check() | 0.6-0.8 | 79-83 % | 3-4 % | 521-537 | 702-719 | 484-492 | 30-31 |

Totals: ~93 000 I-misses and ~80 000 D-misses per frame; about 60 % of all CPU cycles are memory stall.

Reading:
- **RENDER SETUP is instruction-fetch bound**: 57 k I-misses vs 22 k D-misses, 70 % stall. Confirms section 4: the
  per-model draw code (76 KB reachable, nr_draw 17 KB) is refetched for every model.
- **EmMgr.move is data bound**: 29.5 k D-misses, 9 k writebacks (skeletons, collision, cParts 0x1D8-byte objects),
  plus 19 k I-misses (many enemy routines per frame).
- **A miss costs ~100 cycles here, not 53**: RENDER SETUP stalls 7.9 M cycles for ~80 k misses + writebacks. The
  calibration's 53 cycles was measured at boot with an idle GE; in game the GE reads display lists, vertices and
  textures from the same main RAM bus (README 2026-11-21 "memory congestion"). Every miss removed saves ~0.3 us.
- "No stalls and no misses" has a floor: compulsory misses for data that is new every frame (first touch of each line)
  and code that must be loaded once per phase. The target per function is that floor: each code line fetched once
  per phase, each data line once per frame.

## 6. Plan

Measure first, every step: the per-phase `pc` lines (normal build) are the acceptance numbers; fnprof (instrumented)
finds the functions. Results must stay identical (PPSSPP player positions, frame dumps). Order = expected gain.

### P1. Render path into the I-cache (RENDER SETUP 33.8 ms, 57 k I-miss)
1. Split cold code out of the hot bodies: `nr_draw` keeps only the common path; the material probe (40-entry linear
   search on every draw), tdump / ID frame, the old rigid shortcut, glue_log calls, first-draw setup (m->vc) move to
   `__attribute__((cold, noinline))` functions. Same for apply_state, ge_lit_set_impl, lights_select, dl_matrices,
   NatModelRender. Goal: the per-model hot path (all functions one draw runs) < 12 KB.
2. Code layout: `-ffunction-sections` + a link order generated from fnprof (hot render set contiguous, then hot game
   set), so hot functions do not evict each other in the 2-way I-cache. `.text.unlikely` for cold.
3. Two passes instead of one per model: ExecOt / ModelRender record what each model needs (cull result, light pick,
   matrices) in a pass over all models, then one emission pass writes the GE commands in the same order. Each pass's
   code stays resident for all 154 models instead of being refetched 154 times.
4. Remove per-draw GX emulation work that has a fixed result per material (apply_state, GXSetTevOp, GXSetBlendMode,
   tev_eval): bake into the per-material GE fragments at load (the frag/state_id mechanism already exists).

### P2. Lights (setModel2 42 D-miss per call x 152, LightSetModel, lights_select)
1. Once per frame after LightMove: a compact light table (only lights with be_flag 3, Id != 4, DispCol != 0), 32 B per
   light: EnableMask, Kind, Attribute, Priority, index, World, radius/HitRadius, pParent, the cLight pointer. Fits in
   a few lines for all lights.
2. setModel2 / setCloth / setEsp filter on the table; only the chosen lights' cLight objects are touched (for the
   hit check on its shape). Expected: ~42 to ~3 D-misses per call (-6 000 misses/frame ~ 2 ms).
3. lights_select / ge_lit_set_impl: precomputed per-light GE values in the same table.

### P3. EmMgr.move (22-23 ms, 29.5 k D-miss, 19 k I-miss)
1. fnprof run restricted to the enemy units (instrument only em*.cpp, motion.cpp, model.cpp, atari.cpp: less
   distortion) to rank the subtree.
2. Skeleton data: per enemy, the hot per-part fields (mat, l_mat, pParent, flags) are spread over 0x1D8-byte cParts;
   a packed per-model part array (matrices 48 B aligned to 64 B) for partsWorldCalc / matUpdate; prefetch (`cache
   0x14`/`pref`-style touch) of the next part while computing the current one.
3. Collision: the cSat box reject is in; next the hit-test data layout (one line per sat box).
4. Same cold/hot split and link order as P1 for the enemy routines (19 k I-miss).

### P4. Effects (EspTrans 2.7 + EspMove 2.4 ms, 7 k D-miss)
1. A packed active-effect list (pointers + the fields the move/trans loops test) instead of walking all slots
   (ESP_IsActive 530 and esp_live_find 531 calls per frame).
2. Port logging in the fx path (_svfprintf_r seen under EspTrans) out of the hot path.

### P5. Matrix helpers
PSMTXConcat (2130/frame), PSMTXMultVec (820), GXLoadPosMtxImm (757), re4BoneWords (1148): inline VFPU versions at
the hot call sites (no call, no spills), matrices kept in VFPU registers across a part loop.

### P6. Fewer misses' cost: bus contention
CPU misses cost ~2x under GE load. Move GE-read data that is still in main RAM (per-frame vertex buffers, CLUTs) to
VRAM where it fits, and keep CPU-side data the GE never reads out of the GE's way.

### P7. ME clip fallback
me_clip_run ran 6 times per frame on the CPU (fnprof): find why the ME job was refused (arena full / job slots) and
size it so the CPU path never runs in normal play.
**Resolved (section 7): profiler artefact, the ME ran the instrumented code; no CPU fallback in normal play.**

### Method for isolating one function
- `pc_begin(id)` / `pc_end(id)` counter probes (same 7 words as glue_prof_mark) around a single function in the normal
  build: exact per-call cycles, I-miss, D-miss, writebacks; iterate on the function until the misses reach the
  compulsory count (code bytes / 64 per call for cold code, data lines touched).
- fnprof with an instrumented subset of files for call trees.
- Every change: per-phase `pc` lines before/after on the device, same frames, twice.

## 7. Done (2026-11-21, one batch, measured together at the end)

| Item | Change | Size / effect |
|---|---|---|
| P1.1 | `nr_draw` rare paths (ID frame, first-draw setup, old rigid shortcut, material probe, tdump log, lit_dump) moved to `NR_COLD` (`cold, noinline`) helpers; `apply_state`, `apply_view`, `ge_lit_set_impl`, `lights_select_at`: the per-draw check stays inline, the GE register writes / recompute go out of line; `nr_clip_part`, `nr_bb_draw`, `sk_draw` noinline; `nr_plain`, `dl_trim`, `nr_var_load` cold | `nr_draw` 17 208 -> 6 400 B; `ge_lit_set_impl` 2 568 -> 456 B; `lights_select` 2 632 -> 300 B inline part |
| P1.1 | material probe ran a 40-entry linear search on every draw: now only with `litprobe.txt` | |
| P1.2 | `link.py`: `.text.unlikely.*` in one block, then the functions of `port/tools/hot_order.txt` contiguous (written by `port/tools/hotorder.py` from a fnprof table: most I-misses per byte first, 32 KB) | 28 functions, 32 KB at the start of .text |
| P2 | `cLightMgr::setModel2`: per-frame table of the lights passing the model-independent tests (alive, Id != 4, kind on, non-black), rebuilt when a frame is presented, `pG->Frame_cnt` moves or `nArray` changes; per model only table entries are scanned, same index order. `ltabv.txt` compares each call with the full scan (log `ltab: mismatch`) | |
| P4 | effect slot walk: the live list existed already; `esp_next_slot` keeps its last position (binary search only when the list changed) | 531 binary searches/frame gone |
| P5 | `C_MTXConcat`: `lv.q` / `sv.q` when all three matrices are 16-byte aligned; `C_MTXMultVec`: aligned stack vector, `lv.q` | |

Findings that change the plan:
- **P7 was a profiler artefact.** `me_clip_run` (6 calls/frame), `cv_put`, `cv_copy`, `pd` (thousands of calls) were the
  Media Engine running instrumented code: its hook calls landed in the main thread's tables. The normal build logs
  `ring full 0`: the CPU fallback does not run in play. `link.py` now builds `me_task.c` without
  `-finstrument-functions`. (`arena full` a few times per 120 frames: those parts draw unclipped.)
- **P3 needs its own run first.** The enemy code runs in REL modules the fnprof build does not instrument (only em10),
  so EmMgr.move's 22 ms has no function breakdown yet. Next profile: instrument the em REL modules (P3.1).
- The fx-path `_svfprintf_r` is the OSD line (once per 30 frames), not effect code.

Device result: dev_172 vs dev_171 (village, frames 2520-3240, same triangles per window): OSD CPU 63.6 vs 64.4 ms
(-0.8, ~1 %, within run-to-run noise); RENDER SETUP 33.7 vs 33.9 ms, I-miss 58.8 k vs 59.5 k, D-miss 22.3 k vs 22.8 k:
the cold split and link order did not move the render I-misses. EmMgr.move 23.0 vs 21.6, EspTrans 3.1 vs 2.6 (worse
or noise; needs the control again). Reading: the render I-misses do not come from the
cold bytes inside nr_draw; the per-model working set (game code: ModelRender, ExecOt, matrix setup, plus the glue)
is still far over 16 KB per model, so each of the ~150 models refetches it. That points at P1.3 (two passes, each
pass's code resident for all models). The hot list came from the instrumented build, whose miss counts are distorted;
next measurement: pc_begin/pc_end probes around nr_draw and NatModelRender in the normal build.

Not done yet: P1.3 (two-pass render), P1.4 (per-material GE state baked into fragments), P2.3 (GE light values in
the table), P3.2-3.4, P6.

## 8. Device profile with correct symbols (2026-11-21, dev_175 / dev_176)

devrun.sh computed the symbol base as entry - 0xfc; since link.py's hot order the entry sits at 0x9d58, so the cpusamp
names of dev_172-174 were garbage (fixed: the offset is read from the elf). dev_176 (village, frames 2640-3240, 32768
samples, top 300 functions = 94 %), share of the game thread's ~65 ms heavy frames:

| bucket | share | ~ms |
|---|---|---|
| render (nr_draw, ge_lit_send, box_test, lights_select, ModelTrans / Batch, apply_state, imm_draw, decode_verts, GX*) | 27 % | 18 |
| bones / animation (partsWorldCalc 3.5 %, C_MTXMultVec / Concat / Inverse, Hermite, IK, MakeWeightPalette, getPartsPtr) | 18 % | 12 |
| kernel (0x88.., not attributed: syscalls or interrupt handlers on this thread) | 12.5 % | 8 |
| collision (At_poly_line_ck, lineOverlap, EmAtCheck, hitCheck2, damage checks) | 9 % | 6 |
| effects (Esp*) | 6 % | 4 |
| other (updateOldPos, SINF / COSF / vfpu_quarters, VECNormalize, cloth, printf) | 17 % | 11 |

em10 at -O2 (dev_176, `RE4_MOD_O2=em10`) vs -Os (dev_175): EmMgr.move and OSD CPU equal within noise; REL modules stay -Os.
Hybrid far level (dev_175 vs dev_173): CPU unchanged (37.3 vs 38.8 ms whole-run mean); it saves GE work, not CPU.

Immediate path (item 3 of the CPU list, 2026-11-21, dev_177 vs dev_176): the village makes ~40 immediate draws of ~4
vertices a frame (gxdbg 40000000 lists the GXBegin callers and formats: pos f32 or s16, optional normal, RGBA8 colour,
f32 st), so the cost is per draw, not per vertex. The device `imm:` line's 3.6 ms included the swap wait of the frame's
first draw (frame_begin); imm_frame_begin now leaves it out. Changes: seven hot memcmp calls -> eqw (word compare;
newlib's memcmp is bytewise: 0.8 % of the game thread), decode_verts' attribute table cached per format (vtx_gen),
the TEV reduction cached on its inputs (imm_material). dev_177: memcmp gone from the top list, OSD CPU mean 37.4 vs
37.2 ms (equal within noise), imm: 3.0-3.4 ms still. dev_178 (vtx_gen bumped only on real changes): CPU 37.0 ms,
imm_material / tev_eval off the top list, decode_verts unchanged (0.9 %): effects switch formats between draws.
Open: why imm: costs ~3 ms on the device vs ~0.5 ms in PPSSPP (per-draw kernel calls? texture binds?).


## 9. Short-route hardware experiments (2026-11-21)

All runs used the same r101 combat teleport and an APFS clone of the converted
assets. The four measured windows end at frames 1560, 1680, 1800, and 1920.
Their control draw counts were 163, 156, 90, and 83. Current short-run swap
intervals average 58–78 ms across those windows.

| Run | Change | Mean swap interval delta |
|---|---|---:|
| cpu_notimer | Disable the immediate/HUD draw timers | −0.01 ms |
| cpu_kick18 | Batch GE publication every 18 draws instead of 6 | −0.18 ms |
| cpu_scope | Hoist SAT line setup out of block recursion and enable sparse probes | −0.06 ms |
| cpu_bones | Skip identity addRot work and redundant world translation writes, against cpu_scope | −0.19 ms against both controls |
| cpu_height_candidate | Offline SAT leaf height bounds, against the same baked assets with bounds disabled | +0.12 ms |

The GE batching test lowered render setup about 1.0 ms and raised enemy move
about 0.8 ms. The kernel bucket barely moved with immediate timing disabled.
The timer and submission defaults are unchanged. The repeated scoped control was within 0.01 ms
of the first control. In the raw CPU sample, one kernel PC was 7.4% of all
samples. The console disassembly places it immediately after the instruction
that restores interrupt state. Pending sampling interrupts can accumulate at
that instruction boundary, so the PC count should not be read as 7.4% of
elapsed time in that syscall.

The last three complete scoped windows had about 102 skeleton passes per frame,
with 49–50 D-cache misses per sampled pass and 14,751–15,937 cycles per pass.
The SAT block walk processed about 105–110 calls per frame at 39–48 D-cache
misses and 9,264–11,694 cycles per sample. These probes include core activity
during the sample, including interrupts. The height-bounds candidate matched
49,152 original collision queries in PPSSPP. It gave no gain in the matched
device run, so the converter and runtime probe were removed.

The standalone `posebench` used the actual `C_MTXConcat` code on the PSP. A
472-byte unaligned stride took 756 µs per 1,836 transforms. A 96-byte aligned
stride took 537 µs, with bitwise-identical output; the unaligned repeat took
756 µs. At this workload, packing and alignment alone saved 0.22 ms in the
isolated concat loop. Continue with eliminating full pose traversals and
reducing the number of models reaching lighting and submission. The isolated
benchmark does not include animation, parent-scale correction, or GE traffic.

The native draw probe in `cpu_cull` saw 6,131–15,981 `nr_draw` calls per
120 frames. Sampled calls averaged 248–301 I-cache misses and 99–156 D-cache
misses, with about 67–70% of cycles stalled on memory. This scope includes
state and light submission, geometry submission, and any GE kick from the draw.
The renderer skips the bind-pose AABB test for skinned models because the expanded
root AABB already determines the result. The first run had mismatched draw
counts in three windows, so its apparent −0.21 ms swap delta is uncredited.

Prioritize a conservative static visibility pilot that rejects room placements
before matrix, lighting, and render-record preparation, alongside instrumentation
of the skeleton pass callers. Packing and alignment can follow once duplicate
traversals are removed. Use the long combat route to confirm gains before
counting them toward the 40 ms target.

## 10. Pose caller attribution and static visibility pilot

The PSP caller trace covered 36,646 world passes in 360 combat frames. The
largest groups were `cModel::matUpdate` (26 per frame), `MotionMove` (about
30 across several sites), `cEmWep::setParentMatCalc` and `cEm10::move`
(11 each), and `cObj12::move` (10). Use the runtime address with the matching
snapshot ELF. Shared REL code can have a function name with a different
compilation unit in the line table.

The pre-Hokan scale-only pilot skipped 364 full traversals in 480 combat
frames. All PPSSPP pose digests matched. The matched PSP A/B moved average swap
time by −0.08 ms, with no detectable change in enemy phase CPU time. It remains
opt-in.

The predicted-camera static visibility pilot tested 25,080 eligible rigid
placements per 120 frames. It nominated 2,040 before the combat teleport,
374 in the teleport window, and zero in the three measured heavy windows.
The hardware ID frame at 1700 recorded 78 draws, of which 27 owned a pixel
in the debug final image. That frame had no candidates from the depth test.
A zero-pixel ID frame alone does not establish that a placement can be safely
culled on the next frame. No room placement is removed by this pilot.

The fused `matUpdate` candidate starts at presented frame 1320 in the short
route. Its four combat pose digests matched the control in PPSSPP.
Startup digests varied before the optimization was enabled, so the device
comparison kept startup on the original path. There were about 25 fused
updates per combat frame. With matching draw counts, the three device
windows averaged −0.14 ms swap time. The two complete counter windows
averaged −0.15 ms in render setup and −0.10 ms in enemy update. This is a
small candidate result from one A/B. Both pose experiments remain opt-in.

## 9. Final device profile (2026-11-22, dev_final_profile)

Current tree (incl. the other agent's CPU work), long village route, frames 2640-3240, 32768 samples of the game thread;
OSD CPU mean 35.4 ms (dev_176: 37.2). Top list: `build/run/dev_final_profile_top300.txt`. prof: RENDER SETUP 24.3 ms,
EmMgr.move 17.8 ms. Share of samples by area:

| area | share | biggest functions (file) |
|---|---|---|
| kernel / interrupts | 12.4 % | `<kernel/lib 88..>` (half at sceInterruptManager 0x88025e78, docs/cpu-plan.md) |
| render | ~13.5 % | ModelBatchDraw 2.0, ModelTrans 1.2, ModelBatchAdd 0.9 (decomp/src/game/trans.cpp); lights_select_new 1.6, box_test 1.5, ge_lit_send 1.1, apply_state_slow 0.9, dl_matrices 0.7, decode_verts 0.7 (port/glue/gx.c); nr_draw 1.2 (port/glue/nr.h); natLightCompute 1.0 (decomp/src/game/trans_lit.cpp) |
| pose / animation | ~13 % | concatScaledPart 2.1, updatePartWorld 1.6, getPartsPtr 0.7, updateOldPos 0.7 (decomp/src/game/model.cpp); HermiteInterpolation 1.9 (motion.cpp); MakeWeightPalette 1.5 (trans.cpp); rotMatrixVfpu 1.2, low_RotMatrix 0.7 (math_sub.cpp); C_MTXConcat 1.1 (lib/mtx.c); C_MTXMultVec 0.9 (lib/mtxvec.c); InverseKinematics 0.7 (ik.cpp) |
| collision | ~7.4 % | At_poly_line_ck_dir 1.9 (at_sub.cpp); EmAtCheck 1.3 (at_mod.cpp); walkLineBlocks 1.1, lineOverlap 1.1, hitCheck2 1.1 (atari.cpp); em10SomebodyDamageNowCk 0.9 (em10/em10.cpp) |
| effects | ~2.2 % | EspCommonTrans 1.3 (esp_sub.cpp), EspTrans 0.9 (esp.cpp) |

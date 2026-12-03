# PSP CPU reduction plan

> Historical (2026-11-21). Current numbers and plan: [STATE.md](../STATE.md) section 0.

Remove 40 ms of CPU time per frame on the real PSP in matched
village combat, while preserving simulation, rendering, and audio. Confirm
cumulative gains on both the short comparison and the full route, with the
converted data and build settings pinned. Report CPU phase time alongside
swap cadence so moving work into another phase does not count as a gain.

## Measurement and coverage

Use the normal build for acceptance. Export one row per sized linked text
body, retaining aliases in the same row:

```sh
python3 port/tools/device/function_inventory.py SNAPSHOT/re4.elf CAPTURE.bin TEXT_BASE
```

The inventory contains exclusive PC sample counts and phase tags. Nominal
sample milliseconds estimate exclusive time over the capture using 0.3 ms
per sample. An empty time field marks unobserved code. Record
short or infrequent functions with targeted counters around the relevant
routine and caller. Use the existing function instrumentation for call
counts and call tree evidence where its overhead is acceptable. Compiler
inlining attributes work to the enclosing linked body. Keep raw captures
with matching ELFs. Load other rooms and gameplay paths to extend coverage
after the village baseline. The unobserved list is a coverage backlog.

## Work order

1. **Rendering.** Audit native model submission, light command emission,
   mesh/part culling, and skin packet processing line by line. First remove
   redundant preparations between cull and draw. Next measure how much
   same-state register emission and repeated lighting setup cost in paired
   probes. Keep draw ordering, masks, and depth effects intact.
2. **Pose and collision.** Use caller attribution to select full-pose passes
   and collision query families. Eliminate redundant work and improve data
   locality before changing arithmetic. Compare pose transforms, collision
   results, and deterministic gameplay inputs against control.
3. **Remaining CPU work.** Rank effects, object transforms, animation
   decoding, and other hot paths with phase-level evidence. Record the
   decision for each reviewed body, including functions with no useful
   change. Sample additional routes to attribute currently unobserved
   code. Prioritize the paths that move device frame time.
4. **Acceptance.** Use repeat controls and matching draw/work counts.
   Run the full combat route, representative rooms and transitions with
   profiling off, visual checks, and the peak memory gate. Record the
   remaining gap after each verified patch.

## Current checkpoint

The reference is `dev_pose_gate_control`. The first inventory is
`build/run/dev_pose_gate_control_functions.tsv`. The renderer currently
builds or looks up the same native mesh twice in the batch cull path. The
first candidate keeps the prepared mesh handle through that path. The
emulator checked 53,248 model records against the original walk with no
mismatches. The device run differed in geometry workload and averaged
+0.39 ms swap time. It earns no CPU credit. The comparator now checks
aggregate native and skinned geometry and player checkpoints in addition
to the draw count at the boundary.

### Initial renderer audit

- `nr_draw` accounted for 2.87% of the control capture directly. Its
  scoped cost was about 40,000–47,000 cycles per draw, roughly two thirds
  stalled on memory. This inclusive scope overlaps the functions below.
- `ge_lit_send` accounted for 1.79% of the PC samples. The native path
  invalidates lighting at every model because stale rigid light state
  broke skinned rendering in r218. An optimization must compare encoded
  slot state and cover the r218 regression before dropping writes.
- `nr_clip_part` accounted for 1.07%. Its broad phase projects up to eight
  box corners against five planes. A minimum support-point test uses one
  corner per plane and has the same outside predicate for finite planes.
  Verify both predicates in the same game run before taking the faster
  path. Measure GE clip jobs and clip arena usage alongside CPU time.
- `sk_draw` accounted for 1.32%. Split the timing into packet access,
  bone register emission, and geometry submission before further
  rearranging the packet format.

For a targeted function-counter capture, `port/tools/fnprof.py --tsv`
exports exclusive and inclusive milliseconds per frame, call counts,
cache misses, and stalls. The instrumented results guide choices; the
normal-build device comparison controls acceptance.

### Targeted capture commands

Use the same selector for both the game objects and the final link. Paths
under the generated game source tree are relative to `src/`. Glue source
selectors use the filename.

```sh
RE4_FNPROF=1 RE4_FNPROF_FILES='game/model.cpp,game/atari.cpp,gx.c' python3 port/tools/build.py -j 10
RE4_FNPROF=1 RE4_FNPROF_FILES='game/model.cpp,game/atari.cpp,gx.c' python3 port/tools/link.py
FAST=1 port/tools/device/snap.sh cpu_selected_functions
```

Set `fnprof.txt` in that snapshot to a narrow combat window such as
`1440 1464`. Run `FAST=1 FNPROF=1 port/tools/device/devrun.sh
build/link/dev_cpu_selected_functions`. Export the snapshot's `fnprof.bin`
using `fnprof.py --tsv --elf SNAPSHOT/re4.elf`. The measured time charged
to an instrumented function includes uninstrumented callees. Select
additional source files to separate those costs.

Use `1440 1464 calls` for a PPSSPP count-only smoke capture without the
hardware-counter wait. Timestamp fields remain empty in this mode.

### Guard-band checkpoint

The support-point predicate matched all 60,680 comparisons during the
PPSSPP route. Enable `clipbox.txt` with `1` for the candidate or `2` for
the in-game verifier. The first same-binary PSP comparison saved 0.26 ms
of mean swap time and 0.25 ms of render CPU time in the complete hardware
counter windows. Draw counts, native and skinned work counters, and
available player checkpoints matched. With the repeat control
`dev_cpu_clipbox_repeat`, the same candidate saved 0.09 ms of mean swap
time and 0.20 ms in the render CPU counters. Enemy update rose 0.05 ms in
those counters. The support-point path is the new default. Set
`clipbox.txt` to `0` for the original or `2` to verify both paths. The
combined build compared 66,846 bounds in PPSSPP with zero mismatches.

### First selective hardware capture

`build/run/dev_cpu_selected_functions_times.tsv` contains 190 recorded
entries from 23 combat frames, with the hardware counters active and no
lost records. Selected sources were `game/model.cpp`, `game/atari.cpp`, and
`gx.c`. In that instrumented run, `nr_draw` used 3.68 ms/frame exclusive,
`ge_lit_send` 2.12 ms/frame, and `nr_clip_part` 1.70 ms/frame. Instrumentation
added 113.1 ms/frame of hook time and perturbed cache behavior. Use these
numbers to rank the next code review and use normal-build A/B to attribute
a gain. A separate PPSSPP call-only smoke wrote its capture at the
requested frame with timing fields blank.

### Light slot and matrix-vector checks

The light-word pilot shadowed GE-encoded slot registers and verified its
encoding against libgu. It passed PPSSPP in the village and r218, including
a captured frame of lit Leon geometry. Its matched PSP A/B saved 0.15 ms
in render CPU and 0.03 ms in mean swap. The pilot build's control was
0.70 ms slower than the preceding control, and the compiler grew
`ge_lit_send` from 1,720 to 2,948 bytes. The pilot was removed. Keep
`dev_cpu_lightwords_{control,trial}` for regression analysis.

The VFPU matrix-vector path now loads and stores the three components
directly. The isolated PSP test repeated the original stack path at
344 µs per 612 operations and measured 296 µs for direct I/O, with zero
bit mismatches for separate and aliased output. The matched village A/B
against `dev_cpu_lightwords_control` saved 0.80 ms of mean swap and
0.60 ms in enemy phase CPU. That A/B relinked the binary. Attribute the
isolated time to the routine and consider the full-game delta a build result.

The first combined default build averaged 0.81 ms less swap time than
the earlier culling control, with fewer native instances. The comparator
flagged the workload difference, so this run receives no cumulative credit.
Reusing that exact combined binary and disabling only the culler produced
a matched workload. The default culler saved 0.27 ms in mean swap and
0.30 ms in render CPU. Enemy phase CPU rose 0.15 ms. Both short runs
finished at frame 1800 in 98–99 seconds.

### Static cache and scratchpad analysis

Run a report against the same ELF, address base, and capture:

```sh
python3 port/tools/device/cache_static.py SNAPSHOT/re4.elf INVENTORY.tsv BASE \
    --phase-summary --pcs CAPTURE.bin
python3 port/tools/device/cache_static.py SNAPSHOT/re4.elf INVENTORY.tsv BASE \
    --phase 111 --top 18 --pcs CAPTURE.bin
```

The summary selects the fewest full linked bodies covering 90% of
attributed PC samples for each tag. It maps their cache lines to the
two-way, 128-set I-cache and counts the distinct lines the sampler saw.
Body size includes cold code. The sampled-line count misses paths between
samples and measures coverage over the window. Both figures describe the
current build layout. The detail reports static loads, stores, direct
`sp`-relative accesses, call sites, and backward branches. Execution
counts, D-cache misses, and elapsed time require hardware measurements.

| Capture tag | Samples attributed | Hot body text | Sampled lines | Sampled line footprint |
|---|---:|---:|---:|---:|
| 14, enemy update dominated | 9,406 | 46.7 KiB | 530 | 33.1 KiB |
| 111, ordering table 11 | 5,855 | 48.7 KiB | 476 | 29.8 KiB |
| 113, ordering table 13 | 2,087 | 40.4 KiB | 316 | 19.8 KiB |
| 116, ordering table 16 | 1,290 | 68.8 KiB | 373 | 23.3 KiB |
| 117, ordering table 17 | 1,352 | 76.6 KiB | 409 | 25.6 KiB |

`nr_draw` spans 102 lines. Tag 111 sampled 63 of them. Its 18 most
sampled functions account for 466 code lines. Their full bodies would
overfill 97 of the 128 cache sets. Splitting repeated inner loops out of
the large renderer body and reducing state work are candidates for the
next measured cache experiment.

The compiled `updatePartWorld` also shows a data layout cost. A uniform-scale
update and its list step access the world and local matrices, parent link,
world position, scale pair, next part, and motion flags spread across a
472-byte `cParts`. With eight-byte-aligned objects, those fields span five
or six child cache lines and two or three parent lines, depending on base
alignment. Shared parent lines can already be warm. Use the actual misses
from the scoped pose pass when testing a packed representation.

A standalone user-mode PRX on the PSP-2000 executed code at
`0x00011000` and returned the same results as ordinary RAM. A
1,036-byte routine was about 0.68 µs per warm call in both locations.
With a 32 KiB instruction stream run between calls, the scratchpad
version saved about 1.03 µs per iteration compared with RAM across
two alternating pairs. These measurements include the displacement
stream. The standalone probe source and results are in
`build/scratchprobe/scratchprobe.c` and `build/run/scratchprobe.txt`.
The main CPU's scratchpad is 16 KiB, including the game's profiling
words at the top. The heavy stages exceed that budget even for the
cache lines seen in samples at their current layout. A selective
scratchpad experiment needs a compact position-independent kernel
plus paired in-game counters to measure the payoff.

### Renderer layout comparison

The out-of-line renderer split shrank `nr_draw` from 6,472 to 1,760
bytes. With equal work on PSP, its render phase took 0.90 ms more CPU
per frame and logged 3,020 more I-cache misses per frame. Mean swap
time rose 0.31 ms. For render tag 111, the top 18 bodies fell from
456 to 426 linked cache lines, while the number of sets over two ways
rose from 81 to 116. The dispatcher size alone did not predict the
result. The r218 reference screenshot compared pixel-identically.

The follow-up re-inlined the three submission helpers and computes
guard planes once per draw in a shared local buffer. Against the
repeated control, the matched PSP run recorded 829 fewer render
I-cache misses, 456 more render D-cache misses, 0.10 ms less render
CPU and 0.17 ms more mean swap time. Count no cumulative gain.

`link.py --hot-order FILE` allows separate snapshots of cache layouts
with the same source and assets. `build/link/dev_cpu_stage_hot_order`
contains a layout from uninstrumented PC samples. Its ELF confirms
that the nominated render and enemy routines moved. The matched PSP
trial added 1.05 ms/frame across logged CPU phases and 1.01 ms/frame
of swap time. Render CPU rose 1.55 ms and enemy CPU fell 0.35 ms.
Render I-cache misses rose 4,248/frame. The default layout was
restored and relinked to identical `.text` bytes.

The [ME dependency graph](me.md#frame-dependencies) identifies render
work that can run ahead of its consumer. The first queue changes
preserve the GE fence across an independent occlusion job, log GE
stall clamps, and expose a producer-writeback A/B.

### Collision endpoint reuse

`cSatMgr::hitCheck2` already transforms the segment endpoint into each
piece's coordinate space. Before the first accepted hit, that endpoint
is also the incumbent. Reuse its transform. For later pieces, keep the
transformed incumbent across the polygon walk so the acceptance check
can reuse it. The distance expression and strict comparison are
unchanged. PPSSPP matched draw counts, native and skinned geometry,
clip work and player checkpoints on the short combat route. The first
PSP comparison averaged 0.38 ms faster swaps but differed in native
draws and triangles, so it receives no savings credit.

The next build also reuses the exact segment direction across polygon
tests. The wrapper used by the map screen retains the on-demand
subtraction. Stage the same PRX twice and add `satreuse.txt` only to
the candidate to compare the endpoint and direction changes together.
The same-binary PSP comparison matched geometry and player checkpoints.
It measured 0.10 ms/frame less across logged CPU phases and 0.07 ms/frame
faster swaps. Both runs had zero reported music underruns and late SFX
intervals. Keep the switch opt-in until a repeat establishes a gain.

### Rigid mesh guard-plane mask

The whole static mesh bounds can rule out individual guard planes for
every part of that mesh. `clipbox.txt` mode `3` uses the remaining
planes for part admission and passes all five to the clip kernel.
Mode `4` compares each part decision against the corner test, including
parts whose mesh cleared every plane. PPSSPP completed 66,847 comparisons
with zero mismatches and matched combat work. The PSP A/B uses the
same executable with the default support-point test and mode `3`.
The matched PSP run added 0.15 ms/frame of render CPU time and
0.05 ms/frame to mean swap time. The support-point test remains the
default.

### Rigid mesh command packets

`rigidpacket.txt` enables a whole-mesh path for static rigid models.
Admission requires all parts to fit inside the frustum and guard band
and to select the same level of detail. The packet submits the existing
fragments in their original order with the same state-elision decisions.
This skips the per-part loop and preserves the work counters. Packet
storage is capped at 64 KiB. Mode `2` also checks each admission
against the original per-part tests before submitting the packet.
The PPSSPP A/B admitted 729 mesh draws covering 6,387 parts with zero
admission mismatches and 1 KiB of cached packets. Geometry and clip work
matched. The frame captured at input tick 1600 matched pixel for pixel
below the timing overlay. The same-binary PSP A/B uses mode `1` so
the extra checks stay outside the timed candidate.
On the PSP the matched trial added 0.20 ms/frame of render CPU and
0.05 ms/frame across logged CPU phases. The per-part path remains the
default.

### Billboard-only state setup

`bbfast.txt` skips the mesh light and material setup when the draw
uses a whole-model billboard. The billboard still sets its own shade
and GE state. The mesh-light shadow is invalidated for subsequent
geometry. Both variants cache the billboard triangle statistic at
mesh creation, so the timed switch isolates lighting setup.
PPSSPP matched the combat workload and the screenshot below the timing
overlay. The first PSP comparison averaged 0.93 ms/frame faster swaps
and 0.95 ms/frame less render CPU. It differed in native draw and mesh
admission counts, so it receives no savings credit. Both billboard
markers accept a presented-frame start. The repeat enables lighting
reuse at frame 1440 so both runs take the same warm-up path.
That repeat matched workload and saved 0.80 ms/frame across logged CPU
phases, including 0.90 ms/frame in render setup, and 1.17 ms/frame
in mean swap time. Both runs had zero reported music underruns and
late SFX intervals. The full audio-on comparison enables the switch
at frame 2640 and uses the same binary.
The full pair matched geometry, clip work and checkpoints. Swap time
improved 2.09 ms/frame across five windows, including a 7.35 ms
difference in the last window. The other four averaged 0.78 ms/frame
faster. Both runs had zero late SFX intervals. The full run used
cadence and render wall time, with CPU counters measured separately
in the short matched pair.

`bbtexlist.txt` separately tests recording the fixed CLUT, texture
image, filter, wrap and UV state once per billboard or crown. Draw-time
lighting, alpha state and colour doubling still use the current draw's
values. These lists are retired with the mesh. The first PPSSPP pair
differed in native draws and a 40-pixel row of the captured scene.
Device timing is deferred for this variant.

`viewepoch.txt` lets the matrix uploader reuse the sent camera
generation while preserving the existing GE invalidation checks.
The matched short PSP pair saved 0.30 ms/frame across logged CPU
phases and 0.33 ms/frame in swap time, with zero reported music
underruns and late SFX intervals. The PPSSPP comparison matched
the captured combat scene. The switch remains opt-in for the
cumulative comparison.
`port/tools/device/pppair.sh LABEL MARKER [VALUE]` checks a switch
against the same standalone EBOOT, with matched combat counters and
a pixel comparison below the timing overlay.

`lightrecip.txt` tests one reciprocal and three multiplies in place
of three divisions for directional light normalization. It retains the
same distance, attenuation and slot selection. The normalized vector
can round differently, so this path requires a visual check.
The short PPSSPP combat workload and captured scene matched.

`stategroups.txt` tests independent updates for depth, colour mask,
blend, cull, fog and alpha. Native billboard draws invalidate only cull,
and the native draw epilogue invalidates alpha when needed. Full shadow
invalidations still force every group to be restored.
The short PPSSPP comparison matched the workload and captured scene.
The first PSP comparison differed in mesh admission and receives
no credit. The marker now accepts a start frame for a repeat after
warm-up. Delaying it to frame 1440 produced a matched pair. Render
setup saved 0.35 ms and 1,052 instruction misses per frame, across
all logged CPU phases the gain was 0.15 ms, and mean swap time fell
0.20 ms. Both active audio paths reported zero underruns or late
callbacks.

`posefast.txt` stores the world translation directly from the VFPU
matrix result on uniform-scale parts without pending rotations.
Mode `2` compared 266,698 PPSSPP stores bit for bit with the matrix
translation and found zero mismatches. The workload and captured
scene matched. The new inventory based on the billboard trial still
ranks `updatePartWorld` first, with 1,287 of 32,768 PC samples.
The matched PSP pair measured +0.05 ms across logged CPU phases and
+0.12 ms swap. Both runs reported active music and effects with zero
underruns and late reports. The trial is archived in the snapshots and
the branch was removed from the live pose loop.

### Cumulative control

`perfcombo.txt` activates the verified billboard lighting, camera
matrix reuse and ME input publication paths at the presented frame
named in the file. Both variants take the same warm-up path. Compare
the combined trial against its own control before crediting the gain.
`devpair.sh` checks the snapshots' PRX, input and asset identity
before running the PSP pair and checking geometry, audio and counters.
The combined short PPSSPP pair matched workload and the captured
combat scene. The matched PSP pair saved 1.20 ms across logged CPU
phases and 1.28 ms in mean swap time. Render setup saved 1.35 ms,
3,068 instruction misses and 244 data misses per frame. Both runs
reported active music and effects, with zero underruns and late
reports. The matched same-binary full route with the profiler off saved
0.53 ms in mean swap time. The first four windows saved 1.08–1.75 ms;
the final window was 2.40 ms slower and included a 425 ms interval.
Both full-route runs logged eight audible SFX reports and zero late
callbacks. The short route covered active music.

The combined PPSSPP r218 regression also matched geometry and the
captured frame. Billboard lighting and view matrix reuse are now
enabled by default. `perfbaseline.txt` restores both original paths.
`perfcombo.txt` takes an optional second field of `0` for a delayed
renderer-only comparison. The matched renderer-only PSP pair saved
0.65 ms of logged CPU and 0.85 ms of mean swap, with 1,998 fewer
instruction misses and 276 fewer data misses in render setup.
Clip input publication stays opt-in.

### Motion and skinning trials

The archived `hermitekey.txt` trial reads a single value when a key is
hit exactly or an animation holds its final key. The PPSSPP pair matched
the workload and captured frame. The matched PSP pair saved 0.20 ms in
enemy CPU and 0.15 ms across logged phases. Mean swap fell 0.07 ms.
The direct read is now the normal path for supported key layouts.

`bonealign.txt` tested aligned VFPU palette loads when all source
matrices had 16-byte alignment. The short PPSSPP pair
matched the workload and captured combat frame. The matched PSP
pair had no change across logged CPU phases and gained no swap time.
The branch was removed from the live skinning loop.

`link.py --scratch-concat` builds the scratchpad experiment.
`scratchconcat.txt` moves a 168-byte position-independent matrix concat
kernel to `0x11000` at the chosen frame. RAM and scratchpad use the same
dispatch and arithmetic. The switch requires a bit check on aligned and
unaligned aliasing input and leaves the profiler's scratchpad words
untouched. Check the following short paired capture for cache and CPU
effects before adopting the dispatch. PPSSPP and PSP passed the
self-check and workload gate. The PPSSPP capture matched pixel for
pixel below the timing overlay. The PSP pair saved 0.25 ms across
logged CPU phases and 0.07 ms in mean swap time with the same
dispatch in both builds. Render setup saved 582 instruction misses
per frame while enemy update recorded 244 more. The release build
retains the direct RAM entry point.

`posevfpu.txt` fuses the non-uniform part transform's world translation,
inverse parent scale, concat and forward scale without spilling the
intermediate parent matrix. Use `2` to compare the twelve matrix words
and three world-position words against the original in-game. Use
`3 FRAME` to enable it after an eight-frame bit check on the device.
The PPSSPP checks compared 1,027,076 results in the village and
289,292 in r218, with zero differences.
The PSP check compared 11,736 results with zero differences. Its
matched pair saved 0.90 ms in enemy update and 1.15 ms across logged
phases. Enemy update recorded 148 fewer data-cache misses per frame.
Mean swap time fell 0.78 ms and both audio paths reported zero late
events. The verifier now keeps its temporary matrices on the cold
path.

The short cumulative pair with renderer, clip-input publication, ME
wake coalescing and fused pose saved 2.05 ms across logged CPU phases
and 2.28 ms in mean swap time against its own matched control. Render
setup recorded 2,486 fewer I-cache misses and 644 fewer D-cache misses
per frame. Enemy update recorded 120 fewer D-cache misses. The pose
guard passed. The candidate reported one late SFX interval. Both had
zero music underruns. In matched full-route combat with profiling off,
mean swap time fell 1.87 ms. Every window improved by 1.52–2.57 ms.
The pose guard checked 11,864 parts with zero mismatches. Both full
runs had audible SFX, with zero late callbacks. The short route covered
active music.
The short repeat saved 1.95 ms of logged CPU and 2.09 ms of mean swap
time. Both music and effects were active with zero late reports.

`satpair.txt` tested loading the piece matrix once for both SAT segment
endpoints. It kept the row-dot arithmetic and sweep bounds.
The shortened PPSSPP comparison matched work and the captured frame.
The matched PSP pair added 0.15 ms across logged phases and 0.09 ms
in mean swap time. The paired transform branch was removed.

The `satx.txt` follow-up loaded the X row first and skipped the
remaining loads and endpoint stores on an early rejection. PPSSPP
matched the scene. PSP enemy CPU fell 0.25 ms, while the total across
logged phases fell 0.10 ms and mean swap fell 0.08 ms. The branch
was removed after the trial.

About half of the kernel samples land at `0x88025e78` in
`sceInterruptManager`. The same game binary hit that address 2,429
times with 300 µs sampling and 2,366 times with 503 µs sampling, out
of 32,768 PCs each. Keep those samples separate from the linked
game-function inventory.

`cachedlist.txt` now accepts a start frame for the existing cached GE
command writer. Use the same binary on both sides. The phase log prints
uncached stores as `ust` and data writebacks as `dwb`. In the two
complete PSP counter windows the cached writer saved approximately
8,231 uncached stores per render frame and added 697 data writebacks
and 812 data misses. Render CPU was unchanged, and mean swap time
rose 0.11 ms. The default writer stays uncached.

The archived parts-pool layout trial padded the 472-byte stride to
480 bytes and aligned both part matrices without moving their fields.
The matched PSP pair saved 0.30 ms of logged CPU and 0.32 ms of swap
time, with 562 more enemy data misses per frame. The scoped skeleton
pass registered four to six more data misses and writebacks per sample.
The larger layout was removed. Both captured scenes and pose guards
matched.

The fused pose kernel now takes four argument registers and transfers
reciprocals directly from the FPU to the VFPU through integer registers.
The compiled kernel has no stack accesses. Its matched PSP pair repeated
the 1.15 ms CPU gain and saved 1.09 ms in swap time, with 275 fewer enemy
data misses per frame and zero audio underruns or late reports. The
device guard checked 11,736 poses with zero differences. The fused
path is enabled by default. Use `posevfpu.txt` containing `0` for the
original arithmetic.

`rotvfpu.txt` tests computing the Euler matrix without spilling the
sine and cosine vectors. Mode `2` compared 694,328 PPSSPP calls with
zero differences. Mode `1 FRAME` enables the register path after
warm-up. The live PPSSPP comparison matched the combat scene. The
rotation-only PSP pair saved 0.15 ms across logged phases and 0.19 ms
in mean swap time. The follow-up also applies translation and scale
before storing each local matrix. Its PPSSPP verifier compared
694,012 transforms with zero differences. The matched PSP pair saved
0.45 ms across logged phases and 0.27 ms of mean swap. Both runs
reported zero audio underruns or late events. The fused transform is
the default. Use `rotvfpu.txt` containing `0` for the original path.
The default and reference paths matched the captured r218 frame.

The archived motion-fusion trial combined local and world updates for
parent-first models without blend, Hokan or leg IK. PPSSPP matched pose
digests and the captured scene for 886 combined traversals over two
combat windows. On PSP, logged phases fell 0.10 ms and mean swap rose
0.05 ms. The additional motion branch was removed.

### Latest cumulative capture

The latest combined build saved 3.45 ms/frame of logged CPU and
3.26 ms of mean swap against the pinned short-route control. Render
setup saved 2.10 ms, 3,264 instruction misses and 2,144 data misses
per frame. Enemy update saved 1.00 ms and 538 data misses. Music and
SFX stayed active with zero late intervals or underruns.
This compares two linked builds and measures the whole change set.
With profiling off, the same candidate saved 3.17 ms of mean swap on
the full route. All five windows improved by 2.73–4.08 ms. The final
window's longest interval was 424 ms on the candidate and 425 ms
on the control. Both logged eight active SFX reports with zero late
intervals.
`build/run/dev_cpu_low_bus_combo_functions.tsv` lists 13,585 bodies,
with samples for 772. Its phase report gives 90% enemy and render
working sets of 53.9 and 47.5 KiB of linked bodies. The sampled cache
lines account for 36.0 and 28.7 KiB respectively.

Line collision now resolves the query's attribute mask once per
piece. Rejected polygons skip vertex, normal and edge loads. All
callers consume the intersection only on a hit. The short scene and
workload matched. The PSP link comparison measured 0.75 ms less
logged CPU, 0.75 ms faster swaps and 904 fewer enemy data misses per
frame. Against the pinned original control, this build saved 4.20 ms
of logged CPU and 4.00 ms of mean swap. Both audio paths reported
zero late intervals or underruns. The profiler-free full route saved
3.81 ms of mean swap, with all five windows improving and zero late
SFX intervals. Its last window peaked at 424 ms versus 425 ms on the
control. Compared with the pinned short control, render data
writebacks fell by 867 and uncached stores by 1,364 per frame.
`build/run/dev_cpu_sat_reject_trial_functions.tsv` records
13,586 linked bodies and samples for 780.
The same executable with its default settings saved 4.00 ms of
logged CPU and 3.47 ms of mean swap on the rapid route against the
pinned control. After aligning frames, the workloads matched and
both audio paths reported zero late intervals or underruns.
The latest default build saved 3.90 ms of logged CPU on the
74-second route. Render recorded 789 fewer data writebacks and
1,304 fewer uncached stores per frame. Its function and phase
inventories are under `build/run/dev_cpu_state_groups_clean_*`.
The same default build saved 3.41 ms of mean swap on the full
route with profiling disabled and zero late SFX reports.

#### Earlier transform control

The combined transform build saved 2.65 ms of logged CPU and 2.75 ms
of mean swap in matched short combat. Render setup saved 2,975
instruction misses and 510 data misses per frame. Enemy update saved
0.90 ms and 147 data misses. The pose guard passed and both audio
paths reported zero underruns or late events.
The matched full route with the profiler off saved 1.19 ms in mean
swap time. The first four windows improved by 2.44–3.31 ms. The final
window included a 912 ms interval on the candidate and a 425 ms
interval on the control. Both runs reported zero late SFX callbacks.

The updated inventory is
`build/run/dev_cpu_transform_combo_trial_functions.tsv`.
At 90% sample coverage, enemy update's linked bodies span 54.4 KiB
and render ordering table 11 spans 46.7 KiB. The sampled lines alone
span 35.8 and 27.6 KiB. The 16 KiB scratchpad can hold selected kernels
from either stage.

The static-occlusion dry run logged 1,394 depth rejects in the
120-frame window ending at frame 840. At frames 960 and 1080 it
logged zero, and at frame 1200 it logged three. The captured combat
scene matched.

Sharing the alignment-independent instructions reduced the fused
pose kernel from 536 to 464 bytes. PPSSPP checked 849,268 results
with zero differences. The two complete PSP windows measured 522
and 553 fewer cycles per scoped skeleton sample and one to two
fewer data misses. Total logged CPU was flat and mean swap rose
0.14 ms in the layout comparison.

Constant native light falloff skips the distance calculation, and
a single light needs no sort key. PPSSPP matched village and r218.
The PSP layout comparison saved 0.15 ms of logged CPU and 0.20 ms
of mean swap. Render setup recorded 946 fewer instruction misses and
240 fewer data misses, while its CPU time rose 0.20 ms.

Reusing the batch projection and constructing exact fixed-point
scales by exponent passed the village screenshot check. That PSP
comparison moved logged CPU by −0.10 ms and mean swap by +0.03 ms.

The index-based light sort matched the village and was reverted
before PSP timing. Repeated r218 captures of the same executable
produced both screenshot hashes seen across the trial and control.
Adjacent-frame captures matched after a one-frame shift.
The capture now reads the completed GU draw buffer directly and logs
its presented-frame number. Two r218 runs captured frame 1201 and
matched below the timing overlay.

For a link-order trial, replaying sampled PCs through a 128-set,
two-way model selected a permutation of the existing 31,684-byte
hot section. Sampled misses fell from 16,075 to 15,679 in enemy and
render phases in the replay. The replay ranks layouts for hardware
testing. It samples instruction locations rather than each execution.
On the PSP the permutation added 0.40 ms of logged CPU time, 0.12 ms
of swap time and 3,411 render instruction misses per frame. The
normal link order remains in use.

A delayed 150 µs ME completion poll averaged 0.10 ms less logged CPU
and 0.04 ms faster swaps against the 50 µs control. Both ran music
and SFX with zero late intervals or underruns. Poll counts fell
from 9,072 to 8,823 in the three measured windows. The small timing
change does not justify carrying the switch and extra counter.

Fusing the GE light preparation and colour loops removed 32 bytes of
code and kept the 192-byte stack frame. PPSSPP matched the combat
screenshot. The PSP recorded 0.50 ms more render CPU time, 677 more
render instruction misses per frame and 0.15 ms slower swaps. The
separate loops remain in use.

The ME clipper now carries the previous edge's plane distance forward
and wraps the last edge without integer division. The PSP build uses
eight fewer stack bytes. The village screenshot and work counts matched.
ME trigger-to-completion time fell by 0.20–0.26 ms/frame across the
three windows, with 68 fewer GE stall clamps in total. Mean swap improved
by 0.16 ms and the logged main CPU delta was −0.05 ms. Both audio paths
remained active with zero late intervals or underruns.

Clearing only clipped vertex padding matched 16,384 host output
records and the PPSSPP screenshot. ME completion improved by
0.18–0.20 ms/frame, while logged main CPU and mean swap each rose by
0.15 ms in the linked comparison. The original stores remain in use.

The two-pass renderer's matrix concat now keeps the parent transform
in VFPU registers between the model and view multiplies. The cull
pass stores only the view-space result. PPSSPP compared at least
159,744 pairs bit for bit, with zero mismatches and a matching
village screenshot. The first PSP layout comparison recorded
−0.60 ms of logged CPU and −0.37 ms of mean swap. Render instruction
misses fell by 870, while render and enemy data misses rose by 318
and 488 per frame respectively. Both audio paths ran without late
intervals or underruns. Repeat with the final layout before crediting
the cumulative total.

Deferring skinned geometry uploads until the chosen LOD's first draw
left estimated GE RAM traffic identical throughout the measured combat
windows. Both variants filled the 1,664 KiB geometry arena. The
deferred version added 0.75 ms of render CPU and 1,292 render data
misses per frame, so the original first-draw upload remains in use.

Single immediate quads now reuse one aligned six-index list and draw
the four decoded vertices in place. The triangle-fan trial changed the
captured frame. The indexed triangle list matched it exactly. CPU
vertex-pool high-water marks fell from 17/20/16 to 11/13/13 KiB in
the three matched PSP windows. Logged CPU fell by 0.20 ms, swap by
0.26 ms and render data misses by 314 per frame. GE read estimates
were about the same, and neither audio path reported late intervals
or underruns.

Writing selected lights directly into the two-pass records removed
the staging copy. The screenshot matched and the verifier checked
77,824 models with zero mismatches. Render CPU fell by 0.20 ms and
158 data misses per frame, but total logged CPU rose by 0.35 ms and
swaps slowed by 0.21 ms. The staging copy remains in use.

The archived r101 combat camera was inside a baked PVS cell. None of
the 63 drawn instance origins away from the world origin qualified
as hidden under the bake's cell and height checks. This frame offers
no reason to add a static PVS test to the render loop.

Checking box depth before building cached side planes matched the
combat image. Render CPU stayed flat, and the linked build added
0.45 ms of logged CPU and 0.41 ms of mean swap. The original order
remains in use.

Outlining rigid submission cut `nr_draw` from 7,656 to 6,288 bytes
and its stack frame from 272 to 112 bytes. The device nevertheless
recorded 1,410 more render instruction misses, 0.65 ms more render
CPU and 0.31 ms slower swaps. Rigid submission stays inline.

Borrowing the model matrix removed one 48-byte copy per native draw.
It matched the village image and cut 220 render data writebacks
per frame. Render CPU fell by 0.45 ms, while aggregate logged CPU
rose 0.10 ms and mean swap rose 0.03 ms. The original copy remains
in use.

Removing the GX call-count diagnostic eliminated about 5,500 counter
updates per frame. The resulting linked layout added 2,676 render
instruction misses, 327 render writebacks and 1.15 ms of logged CPU.
The original build layout remains in use.

Grouping GE state updates from startup saved 0.35 ms of logged CPU
and 0.32 ms of mean swap in the same-binary rapid-route comparison,
with 554 fewer render uncached stores per frame and clean audio.
The r218 captures matched across two adjacent frames after a
one-frame shift. Grouping is now enabled by default.

Passing one collision query through the recursive block walk reduced
the PSP stack frame from 112 to 72 bytes and static stack-relative
access instructions from 68 to 48. The first linked comparison
matched the scene and saved 1.40 ms of logged CPU, including 0.45 ms
in enemy update. This pair used the no-counter renderer layout.
With the original renderer layout restored and grouped state enabled,
enemy CPU stayed flat and total logged CPU rose 0.55 ms. The
original traversal remains in use.

Skipping matrix transforms for identity collision pieces passed the
village image check. The fast branch received 72 of the 311 samples
in `cSatMgr::hitCheck2`. It saved 1.10 ms of logged CPU in the
query-context layout. With the original traversal restored, enemy
CPU rose 0.15 ms, total logged CPU rose 0.30 ms and swaps were flat.
The standard transform path remains in use.

The three common effect draws skip the inverse-transpose calculation
whose result the PSP GX shim discards. They retain the shim call and
its pending-draw flush. The village image matched. Render CPU saved
0.75 ms, aggregate logged CPU saved 0.10 ms and mean swap saved
0.32 ms in the linked comparison. Audio stayed clean.

The fused effect position transform matched 98,304 PPSSPP results
bit for bit and removed the temporary matrix. Its linked PSP trial
added 0.20 ms of logged CPU and 0.37 ms of mean swap. The existing
two calls remain in use.

A temporary view-matrix counter recorded 0, 109 and 88 changes in
the three combat windows of 120 frames. Exact camera reuse is
concentrated in the first window.

Grouping the six parallel native draw arrays into one 48-byte record
per part matched the village image and three r218 frames. It saved
404 render data writebacks per frame in the first layout. With the
standard collision path restored, it added 3,000 instruction misses,
0.85 ms of render CPU and 0.46 ms of mean swap. The original arrays
remain in use.

Inlining the two SAT distance comparisons matched combat work and
the image. Logged CPU fell by 0.20 ms and swaps by 0.09 ms, while
the linked build added 1,082 render data misses and 661 render data
writebacks per frame. The shared distance routine remains in use.

The non-uniform pose kernel now inserts the world translation before
storing the matrix. The two combat pose digests and screenshot matched.
The PSP comparison saved 0.25 ms in enemy update and 0.15 ms in
aggregate logged CPU. Enemy data misses fell by 515 and writebacks
by 132 per frame. Mean swap moved by +0.03 ms.

Packing the GE bone shadow reduced its size from 128 to 96 bytes.
The capture matched and render data writebacks fell by 148 per
frame. Logged CPU rose 0.25 ms and mean swap rose 0.24 ms. The
original bone shadow remains in use.

### Hot stages on the rapid route, November 22

The last two complete windows of `dev_cpu_pose_translate_store_trial`
averaged 28.25 ms in render setup and 22.00 ms in enemy update.
Object transforms took 4.65 ms, player update 4.50 ms, and effects
registration and update together took 5.50 ms.

- Render setup averaged 43,220 instruction misses and 9,992 uncached
  stores per frame. `nr_draw`, `ModelBatchDraw`, `sk_draw` and lighting
  lead the sampled work. Count per-part dump statistics only on the
  selected frame and keep GE state writes grouped. For larger gains,
  test offline geometry and material batching against captured GE
  command counts and PSP timing.
- Enemy update averaged 29,527 data misses and 9,480 data writebacks
  per frame. Pose propagation, Hermite decoding and SAT traversal
  dominate the attributed work. Keep paired pose operations in VFPU
  registers and reject SAT queries before fetching polygon geometry.
  Measure the next broad-phase change before adding persistent data.

On the rapid route, a SAT polygon-visit rewrite preserved the combat
capture but added 0.10 ms to enemy update and 0.30 ms to logged CPU.
The prior loop was restored. Extending the effect normal-matrix elision
to three additional effects also regressed logged CPU (+0.15 ms) and
was reverted.

An offline em15 trial combined adjacent GE skin batches with the same
vertex stride. In the freshly converted asset, the near batches went
from 1,807 to 1,412 and far batches from 1,319 to 1,013. The decoded
ordered vertices, bone indices and position indices matched in all 109
skin records. The trial is opt-in. The benchmark uses an older packed
asset, so test both layouts against the same freshly converted em15
before attributing a PSP timing change to batching.

Gating the native renderer's per-part dump counters reduced isolated
render setup by 0.30 ms and 700 instruction misses per frame on the PSP.
Aggregate logged CPU and mean swap increased by 0.05 and 0.06 ms,
respectively. The prior counter path was restored.

The restored PSP executable's .text matches the archived control
byte for byte. PPSSPP matched the render trial's combat capture and
all 132 dump entries, and matched the combat capture for the two
em15 batch layouts.

Against the pinned original control, the current default executable
saved 4.15 ms of logged CPU in matched combat windows after aligning
the shortened route by 240 frames. Render setup saved 2.75 ms and
enemy update saved 1.00 ms. The render phase issued 1,382 fewer
uncached stores and 913 fewer data writebacks per frame. Enemy update
recorded 1,422 fewer data misses. Mean swap improved 3.93 ms on the
short route and 3.53 ms on the full route with profiling disabled.
Neither short run reported late audio or music underruns.

The em15-only PSP comparison saved 0.35 ms and 582 uncached stores
per frame in render setup. Mean swap saved 0.30 ms and aggregate
logged CPU saved 0.05 ms. Workload and audio checks passed. Keep the
converter option experimental pending a repeat and coverage of more
assets.

### Animation decoding and screen-space detail

The latest device sample attributes 496 enemy-phase samples to
`HermiteInterpolation` and 141 to its signed 16-bit paired decoder.
The candidate evaluates that key format directly with the same cubic
formula, avoiding the indirect decoder call and the two temporary
arrays on that path. The combat frame and all three sampled combat
pose digests matched in PPSSPP. Startup pose digests varied before
the measured route.

`scenerypx.txt` is an experimental 4–8 pixel threshold for tiny far
rigid meshes in the perspective view. It uses the existing depth and
bounding-box estimate. This changes render admission only. Compare
player checkpoints and pose digests independently of the intended
geometry differences.

The inlined signed 16-bit decoder removed the sampled call to
`Fcc_get_data_011` and saved 0.40 ms of enemy CPU and 397 enemy data
misses per frame. The linked render phase rose 0.55 ms, aggregate CPU
rose 0.10 ms and mean swap rose 0.15 ms. A separate helper keeps the
cubic code outside the key-search loop for a layout comparison.

At the 8-pixel scenery threshold, the two PPSSPP combat windows each
had six fewer model draws per frame. The 480×256 comparison area
changed in 63 pixels, with a mean absolute channel delta of 0.0104
on the 0–255 scale. Combat pose digests and player checkpoints
matched. The device harness now has a checkpoint-only gate for
comparisons that intentionally change render workload.

The smaller out-of-line decoder matched the combat image and poses.
It added 0.20 ms of total CPU and 0.14 ms of swap time on the PSP.
Both decoder trials were reverted.

The same-binary PSP comparison at 8 pixels saved 1.40 ms in render
setup and 588 render uncached stores per frame. Enemy CPU rose
0.95 ms, leaving a 0.35 ms aggregate CPU gain and a 0.40 ms swap
gain. Player checkpoints matched with music and SFX active. The
threshold stays opt-in pending broader visibility checks.

Capping GE lights at two changed about 46% of combat-capture pixels
and added 0.20 ms of logged CPU on the PSP. Player checkpoints,
geometry counters and pose digests matched. The four-light default
remains in use.

Skipping offset rotation for centred character colliders matched
the combat image, pose digests and player checkpoints. The linked
PSP comparison saved 0.50 ms and 550 data misses in enemy update,
but render setup rose 0.35 ms and aggregate CPU stayed flat. That
build also contained the disabled scenery option, so those deltas
combine collision and link layout. Keep the previous collision path
until an isolated comparison shows a frame-wide gain.

### Guard-band clipping ablation

`gxdbg.txt=40000` disables the guard-band clip path. The same-binary
PSP pair saved 8.45 ms in render setup and 6.25 ms across logged
CPU phases. Mean swap improved 5.86 ms. Gameplay checkpoints and
audio passed. The village PPSSPP capture changed in 9,519 pixels
of 122,880 below the overlay, with 1,148 pixels changing by more
than 32 in at least one colour channel. The ablation changes the
rendered geometry and is a diagnostic.

A separate clip-kernel candidate starts at the first plane with
an outside vertex, skipping passes that only copy the original
triangle. The host verifier matched the index and generated vertex
streams byte for byte over 120,000 triangles, covering all vertex
layouts and both outcode paths. The PPSSPP combat image, geometry
counters and pose digests matched.

`wideguard.txt` tests a factor of 7.5 instead of 5 for a full,
centred perspective viewport. It retains the near plane and the
original guard for other viewports. The PPSSPP combat capture had
four pixels with any colour-channel delta above 32, and gameplay
checks matched. PSP validation is pending.

Three direct PSP framebuffer captures compared clipping on and off
at inputs 840, 960 and 1080. Below the timing overlay, the counts of
pixels with any channel delta above 32 were 5, 3 and 218 of 122,880,
respectively. Mean absolute channel deltas on a 0–255 scale were
0.450, 0.187 and 0.602. The PSP deltas are smaller than PPSSPP's in
this view. The three captures cover the initial view and the close
ground combat view. Check scoped views, turns and rooms with large
near geometry before narrowing the default clipping policy.

The verified first-cut implementation saved 0.60 ms of logged CPU
and 0.33 ms of mean swap against the fresh matched control. Against
the earlier accepted default it saved 0.20 ms of logged CPU and
0.01 ms of mean swap. Geometry, player checkpoints and audio checks
matched. The candidate's sampled function inventory is
`build/run/dev_cpu_clip_first_cut_functions.tsv`.

The varied PSP route added camera turns and a close aiming view.
Disabling the clipper saved 6.65 ms of logged CPU and 5.95 ms of
mean swap with matched player checkpoints and clean audio. It
opened a visible ground hole while aiming at input 995. The
7.5-wide guard preserved the ground in that view but added 0.20 ms
of logged CPU and 0.16 ms of mean swap. The wider guard probe was
removed. The timing evidence and direct framebuffer comparisons
are under `build/run/cpu_clip_stress_*_compare.out` and
`build/run/psp_clip_stress_*.png`.

The input for reproducing the turns and aim is
`port/tools/device/input_village_clip_stress.txt`. Append capture
requests at inputs 840, 915, 995 and 1080 when collecting images.
Use the input without captures for timing.

The GE near-plane shortcut proved the full part box was safe only
when its side-plane bounds cleared after accounting for near-plane
clipping. It removed no clip jobs on the PPSSPP stress route, so
the probe was removed before running a PSP candidate.

An aiming-frame draw ID capture attributed 1,443 high-difference
pixels over the hardware ground hole to model key `6dcd7760`. Its
part `b0d8609a` submitted 6,111 clip indices. The three largest room
entries, `b0d8609a:6dcd7760`, `38cc4159:b61e1473`, and
`d9a8ea95:ab7a72db`, accounted for 13,581 of 23,238 indices across
12 jobs. All three are in `st1/r101.das.ge`. These are the first
entries to try partitioning offline, with collision data held fixed.

A host replay used the actual five aiming-view planes and the packed
r101 entries. Spatial groups of up to 32 original triangles classified
3,706 of the top three entries' 4,527 triangles as entirely inside
or outside. Mixed groups referenced 820 of 4,342 original vertices.
Groups following the existing index order classified 1,044 triangles
and still referenced 2,754 vertices. The host replay used conservative
one-unit bounds and checked every group classification against the
individual triangle bounds. A runtime version needs to keep the
original index order for overlapping geometry. These counts are an
opportunity estimate, with no device timing credit.

The per-triangle bit-mask rewrite matched 120,000 host output
triangles and the PPSSPP aiming capture. On the PSP it added
0.70 ms of logged CPU, 0.53 ms of swap time and 668 render data
writebacks per frame. It was reverted.

The runtime prototype loaded 6.7 KB of offline bounds and triangle
assignments for the three r101 entries and kept the original draw
order. The host replay matched 120,000 triangles byte for byte.
The PPSSPP aiming capture and pose digests matched. The same-binary
PSP comparison matched geometry and player checkpoints with clean
audio. Mean ME round-trip time decreased by about 0.30 ms per
frame, logged CPU decreased by 0.10 ms, and mean swap rose by
0.05 ms. The runtime prototype was removed from the default build.
The offline generator and frozen test sources remain under
`build/run/make_r101_clip_groups.py` and
`build/run/clip_groups_trial_source`.

The restored first-cut build saved 4.15 ms of mean swap time
against the pinned original control across the five full-route
windows with profiling disabled. Geometry and player checkpoints
matched, and no late SFX intervals were reported. The regular
converted asset tree is byte-identical to the benchmark tree.

### Memory-stick test build

The November 22 test package uses the verified first-cut executable
and the matching converted assets. It starts at the title screen
with release audio enabled. Profiling modules, input replays and
render probes are absent from the package. The file checksums are
in `build/psp/files.sha1`. Installed builds use `disc/files.idx` and
generated headers for the statically linked game modules. The
release loads the converted assets directly.

The cleanup removed 16 rejected generated snapshots while retaining
their timing logs, the accepted snapshots, and the framebuffer
captures used to diagnose the clipping defect.

The asset-only package was copied with per-file checksums to
`ms0:/PSP/GAME/RE4PSP/`. A PSPLink smoke boot from the stick loaded
the game module, opened the 1,127-entry installed index and reached
frame 120. PPSSPP also reached r100 through New Game and matched the
village combat pose digests and player checkpoints. The test used
the converted assets and generated module headers.

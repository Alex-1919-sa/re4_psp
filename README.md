# RE4 PSP port (based on the GameCube decompilation)

`decomp/` is a git submodule of https://github.com/adonis-singh/re4 (G4BE08, the Nov 25 2004 review build), pinned and
kept untouched. Everything for the PSP lives in `port/`; `build/` is generated and never committed (it also holds
the converted game data). Start with `HANDOFF.md` (state and next steps) and `CLAUDE.md`; workflows are in
`.claude/skills/`.

## Build

```sh
port/tools/setup.sh                    # toolchain / data checks, build/bin helpers, PPSSPP GAME/RE4PSP links
python3 port/tools/build.py -j 10      # prep + manifest + compile + module links + build/obj/game_all.o
python3 port/tools/link.py             # PSP link -> build/link/re4.prx + EBOOT.PBP (64 MB mode)
port/tools/run.sh -l 120 NAME          # install in PPSSPP, run 120 s, log build/run/NAME.log, screenshot build/run/shot.png
port/tools/package.sh                  # memory-stick package for a device run: build/psp + files.sha1
```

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

- `re4_gcram` (`port/src/psp/gcram.c`, 21.7 MB, uninitialised) stands for GameCube RAM 0x80350000..0x81800000:
  `main_mem.cpp`'s fixed areas (DVD buffers 0x80350000/0x80360000, sound 0x80370000, GX FIFO 0x803F0000, XFBs
  0x80460000, core 0x80578000, option 0x807AC000, player 0x807EC000, weapon 0x80904000), its main heap 0x80974000..
  0x817F4000 and the IPL font (0x816D3100 / 0x817D3EE0). prep.py turns those constants into `RE4_GC(addr)` =
  `re4_gcram + (addr - 0x80350000)`, so the game's layout arithmetic is unchanged.
- `re4_gc_lowmem` stands for the OS low memory at 0x80000000 (bus clock 162 MHz at +0xF8).
- Pointer tests: `0x82FFFFFF` -> `RE4_PTR_HI`, comparisons against `0x80000000` -> `RE4_PTR_LO` (PSP user RAM
  0x08000000..0x0BFFFFFF), `VALID_PTR` likewise; `(s32) x < 0` style tests -> `re4_s32(x)`, an overload that keeps
  the meaning for numbers and answers "a real address?" for pointers (psp_prelude.h).
- Ordering tables (PS1-style AddPrim lists in libgpu.cpp, act_btn, block, sce_sys, sce_at): the GameCube marked an
  entry by its address' bit 31 and decoded with `| 0x80000000`; the port sets the mark explicitly in AddPrim and
  decodes with `& 0x7FFFFFFF`.
- For the glue: OSGetArenaLo/Hi and the heaps can live anywhere; the game itself puts heap 0 at RE4_GC(0x80974000)..
  RE4_GC(0x817F4000) and expects OSInitFont to write the font at RE4_GC(0x816D3100) (or 0x817D3EE0).

## Minimal glue (port/glue, until the real glue layer replaces it)

`link.py` builds `port/glue/*.c` into the program unless `--glue DIR` is given. OS (lock = recursive LwMutex for
OSDisableInterrupts, reports, arena, time at the 40.5 MHz GameCube timebase, stopwatches, caches), threads (OSThread on
PSP threads, priority 0x18 + p, own suspend counts; the game's coroutine scheduler relies on strict priorities),
semaphores, DVD (reads the .gcm through its FST on a worker thread: `ms0:/PSP/GAME/RE4PSP/re4.gcm`, in PPSSPP a symlink
to the disc image), VI (vblank thread runs the retrace callbacks), PAD (PSP buttons -> GC pad 0), ARAM (16 MB address
space like the GameCube, backed by 1 MB pages allocated on first write; DMA = memcpy), memory card (none), audio / movies (silent), the SDK math (C versions extracted from decomp/src/lib),
OSAlloc = the SDK source itself (`port/src/psp/osalloc.c`, the game walks its heap cells), GX on sceGu (`gx.c`, below).
The glue also fills the SDK structures the game reads back: ARQRequest, OSThread.state / suspend, the 0xDEADBABE
stack guard. Thread handover: the GameCube runs a resumed / woken higher-priority thread until it sleeps, suspends,
waits or exits, even with interrupts off; the task scheduler (pCTask) depends on it. OSResumeThread / OSWakeupThread
therefore release the lock completely and wait for one of those states (glue_itask_wait); OSWaitSemaphore marks the
thread waiting; semaphores wake in priority order. `input.txt` next to the EBOOT scripts pad presses for unattended runs (`<read no> <buttons> [frames]`).

Disc: G4BE08, the Nov 25 2004 review build the decomp is made from (two discs; `port/tools/verify_disc.py IMAGE...`
checks the disc id and main.dol / RELs against config/G4BE08/build.sha1). Disc 1 is used (disc 2 only holds the island
stages). The enemy / weapon / player RELs sit inside em/*.drs; the port links all module code into the program.

Sound is cut (RE4 Lite): prep.py `sound_off` guards the 58 sound entry points (port/tools/sound_api.txt) with the
"done / nothing" answers their callers wait for, and the archive reader skips sound blocks (re4_sound_off = 1).
Effects are cut too: EspDataLoad registers an effect pack's textures and effect models (breakable boxes and other
props take their textures from them) but not its effect scripts (est / sst / path stay big-endian). Radio calls and
cutscenes are cut: r100's opening call is skipped, cDataCtrl refuses .evd files.

Three decomp functions had no return statement (GCC 15 turns that into endless loops): dvd.cpp ReadCheck,
cItemMgr::available, cEmWindow::SetBreakEsp - patched. `port/tools/ppdbg.py` = PPSSPP debugger thread dump (the
debugger: run it outside a sandboxed shell, PPSSPP cannot open its port inside one; `--samples N` repeats the running
threads' backtraces with registers).

Endianness: `port/tools/conv.py IMAGE.gcm` writes little-endian copies of the files the game parses to `build/disc/`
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

## GX on the GE (port/glue/gx.c)

Model parts (trans.cpp commonModelTrans, which tells the glue whether a part draws from its own arrays or from the
per-frame skinning buffers: `glue_gx_model_arrays`) take the fast path: each display list is parsed once into one
indexed triangle list over its distinct (position, colour, texcoord) index triples; static parts keep a GE vertex
buffer (s16 positions, the GX position matrix with the position scale as GU_MODEL, the GE transforms), skinned parts
keep the triples and gather the current positions per draw. Cache budget 5 MB (dropped at a frame start when over).
Static parts are tested against the view (their box through the position matrix and the GX projection) and skipped
when out of view or beyond the draw distance (60000; 26000 for parts under 12000 units: trees, rocks, props). GX
face culling and fog map to the GE (exponential fog as linear over 10-80 % of its range); 16-bit (5650) colour buffer
with dithering.
Everything else (2D, immediate GXBegin batches, lists of other kinds) goes through the general decoder: prep.py turns
the game's FIFO stores into `re4_wg.f32 = v` & co (psp_prelude.h), which append big-endian bytes to a capture buffer,
decoded per batch and transformed on the CPU. Textures are native (see texconv above); textures that are not (tiny
ones, C14X2, runtime-made) are decoded to RGBA8888 and cached. TEV: stages reduced to "texture x raster colour x
constant". Not done: lighting, indirect, EFB copies. Log lines every 120 frames: `gx: frame` (fps in PSP
time, draws, vertices, texture cache, heap), `gx: lists` (cache hits / builds), `prof` (the game's ProcessTickGet
phases and the glue's own time, 0.1 ms per frame).

## State (2026-10-31)

With the G4BE08 disc, in PPSSPP: boot, the debug menu (confirmed by input.txt), room r100: the village forest with its
scenery blocks, props and scene areas, Leon walking (scripted stick) and shooting (the game's SHOT counter and the ammo
go down), at 28-30 fps in PSP time (the game's own 30 fps cap; 333 MHz). Frame time: game logic ~5 ms, skinning ~4 ms,
render setup + glue ~10-15 ms. Up from 1.7 fps: native textures, the cached model lists, a fast skinning loop
(func_patches.py CalcSk1_x: s16 in and out, no per-component quantisation calls), skinned normals skipped.

Caveats: PPSSPP's timing is not the PSP's (no cache misses, GE time not counted: `ge wait` reads 0). Not measured on a
PSP yet. With view / distance culling a frame sends ~40k-85k triangles (was 50k-130k); hardware figures from other
ports are 0.14-0.46 us per triangle on the GE, so the start view may still be GE-bound on the device.
The IR core (CORE=2) runs the walk / aim / fire script clean (no alignment or bad-access reports).
Not seen yet: enemies (the first Ganado is scripted in the house), the inventory and map screens. Memory: ~0.5 MB
partition free; the C heap (8 MB) holds the list cache and the ARAM pages the partition cannot give.
prep.py: the decomp's empty asm statements with an output tied to an input (`asm("" : "=r"(x) : "0"(y))`) are
assignments (x = y) and are kept as such (MotionHokan wrote to NULL without it); untied outputs are listed in
build/untied_asm.txt (all codeless placeholders today). conv.py SLOT_CONV converts entries read by slot whose tag says
something else (core slot 0x0F: light paths tagged BIN); VIB (rumble tables) converted.
Test logging still in: IKInit, readEmData, IdTexDataLoad, task starts, TaskSleep.

`run.sh`: `CORE=2 port/tools/run.sh -l 60` runs with PPSSPP's IR interpreter, which reports bad accesses with a PC
instead of crashing the JIT on macOS. `ppdbg.py` dumps the threads (`--watch ADDR[:SIZE]` stops at the first write).

### State (2026-11-02)

No runtime conversion: model display lists become GE geometry offline (port/tools/gemodel.py, called from conv.py
model_bin) and are stored in sidecars next to the converted files (`<file>.ge`: vertex buffer with the static positions,
a colour-less copy for coloured models, position / colour index per vertex, triangle indices, bounds and a far-view
index list from vertex clustering). dvd.c keeps each sidecar's index from the file's first open; gx.c dl_draw reads an
entry the first time a part is drawn (key: FNV-1a of the list bytes + the model's first vertices / texcoord, passed by
trans.cpp `glue_gx_model_arrays(mode, d)`). Skinned parts gather positions, coloured parts copy the game's live colour
array (the game lights it at runtime). Textures the in-place rule cannot convert (rows not a multiple of 16 bytes) get a
padded GE copy in the sidecar (1050 on disc 1; 0 decoded at runtime). Whole disc: 36274 lists, 176 MB of sidecars.

Frame (PPSSPP, r100 start): 29.2 fps, glue ~11 ms (per-draw state / texture / matrix shadows, the libpspgu per-draw
`sceGeListUpdateStallAddr` replaced by one every 24 draws, a per-frame vertex pool), ~45k triangles with far-view lists.
run.sh logs at --loglevel=4 (the debug log made a room load take 4 minutes).

Fixed: room load hang (OSResumeThread held the big lock across the wake-up; a suspend landing in the resume gap is
re-applied), face morph crash (shape.cpp unaligned u16 flags, relocated-pointer sign test; cam_motion.cpp S32P),
etc/*.esl enemy lists converted (the ambush after the first Ganado), room_jmp.cpp little-endian room count (debug menu
room stepping divided by zero), TEV "textured + constant" kept textured, lit scenery takes the vertex colour as ambient.
Test input: `N TP x y z [rot]` in input.txt teleports the player (house event area 0xA: -83380 860 -34600).

r101 ground (2026-11-02): three causes, found with gxdbg.txt toggles and the per-part flat-colour probe (0x200):
the far-view list was chosen by the box centre (a 90 m terrain part's centre is far, its near ground is not) -> the
nearest corner now; the game's lights were ignored (GXInitLightColor / GXLoadLightObjImm kept, lit draws with a register
ambient take ambient + 0.7 x their lights); terrain darkening layers take colour from a CMPR texture and alpha from the
next TPL entry, an I4 / I8 mask -> the converter writes a DXT3 copy of each such pair into the sidecar (1842 on disc 1)
and the glue binds it when the TEV's alpha map differs from its colour map. Triangle splitting (gemodel SPLIT,
world-scaled by the SMD placement) exists but is off: it was not the cause, and it overruns the 5 MB list cache.
Load hang (2026-11-02, found with stress toggles and a lock-event ring, then fixed): glue_lock_release_all /
glue_lock_restore assumed the caller holds the big lock, but OSWakeupThread calls glue_itask_wait after its unlock.
With another thread holding the lock, the caller "released" that thread's depth and then took a level it never had:
the main thread left OSWakeupThread holding the lock, the vblank thread blocked on it, and the main loop waited
forever for the frame counter. release_all now checks the LwMutex owner. Also fixed on the way: OSSuspendThread no
longer kernel-suspends a thread that waits for the big lock (it would be handed the lock while suspended; it is marked
and stops itself once it has it, glue_suspend_point), a DVD queue step (cDvdQueue::Read) runs under the lock (a
blocking read on another thread could run a half-done step again), TaskKill cancels another thread instead of exiting
the caller. Test toggles in gxdbg.txt: 0x1000 random delays / yields at hand-offs, 0x2000 slow disc reads, 0x4000 slow
opens, bits 16-23 the seed; seed 1 hung before the fix. The vblank thread logs "lock: held by ..." after a second
without the lock. Verified: 16 stressed + 7 plain loads clean.
Dolphin comparison (port/tools/mac: dol_scene.sh drives Dolphin's debug menu with HID key events, hidkey / winid /
sbs helpers; build/cmp holds the screenshots): debug menu matches; r101 at the same position: Leon matches, the ground
is not drawn (a translucent layer over the clear colour), some distant banks black, props beyond 26000 cut, the ammo HUD
has a dark square. Open: those, the reload
after death / continue (grey screen), a radio call on one r100 start path.

### First playable build (2026-11-02)
- Memory: a real PSP has about 5 MB less than PPSSPP reports, and the build had 217 KB left in PPSSPP. Fixed by
  linking the Ganado code (em10.cpp, 16 copies of ~300 KB in em10..em20) once (build.py SHARED_UNITS; its one
  per-module variable Em10SetFunc is kept per module slot and per enemy: prep.py read.cpp / em.cpp / em10.cpp,
  port/src/psp/compat.cpp), ARAM pages from the 4 MB volatile partition first (io.c), core buffer 3 -> 2.5 MB.
  Image 44.5 -> 39.4 MB; in-game free memory in PPSSPP 8.2 MB (about 3 MB expected on the device). The game's own
  heap (heap 4 in game) has only ~700 KB free: the `mem:` log line.
- Files: converted files and GE sidecars are read through 6 cached handles (dvd.c fd_get, LRU, one semaphore): a
  PSP allows about 10 open files, the game had 35 open.
- Log: every line also goes to <EBOOT folder>log.txt (os.c, buffered, open/append/close every 8 s, on fatal, at
  exit). glue_fatal shows the message on screen. HOME -> exit works (exit callback, psp_main.c). Paths come from
  argv[0] (ms0: or ef0:).
- Codec calls: the sound-off SndStrReq returned 0 and the codec asked again every frame; it now returns a dummy id
  (prep.py sound_off) and calls play through on their timers (START closes them).
- The game's developer text, frame bars and pad monitor only with gxdbg.txt 0x100 (eprintf.cpp, debug.cpp).
- Package: build/psp/PSP/GAME/RE4PSP (EBOOT.PBP + disc/, 1.0 GB) and build/psp/files.sha1. The user adds re4.gcm.
- Room buffer 5.5 -> 5.8 MB (r120.das 6,087,744 and r11b.das 5,935,936 bytes overflowed it); a larger room file now
  stops with a message (read.cpp patch). log.txt keeps the previous run as log_prev.txt; the `mem:` line counts
  file opens (75 for boot + r100 + r101). The volatile partition takes scePowerLock (sleep waits) and is released
  at exit.
- Text: the font sheets are 1024 wide and the GE takes 512. conv.py fnt_split lays them out as 512 x 2h (right half
  under the left one, whole GX tiles; sheets with h <= 256 and whole tile rows, which covers common_p.fnt, the
  English font); mes.cpp patches keep the 1024 x h cell grid and sample the moved cell. Japanese sheets stay 1024.
- Known: no sound; the playing manual pages show their titles but not their pictures.

## For the SDK glue layer

- `build/stubbed.txt`: the names currently stubbed (SDK, CRI, debugger host calls `PC*`). `link.py --glue` links real
  ones instead.
- Locked cache: the game's 0xE0000000 scratch is `unsigned char re4_lc[16384]` (`port/src/psp/lc.cpp`); LC* calls
  must work on it.
- OSLink / OSUnlink are not called any more (static modules, see above). Module constructors run at program start.
- Data: the game parses little-endian copies made by `port/tools/conv.py` (see above); the glue's DVD layer must keep
  reading `disc/<path>` first (and report that file's length).

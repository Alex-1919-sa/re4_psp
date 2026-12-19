# port/glue: what stands between the game and the PSP

The game's code calls the GameCube SDK. This folder implements the part of that SDK the game needs, on PSP hardware, plus the
renderer the port uses instead of the game's own. `port/tools/link.py` compiles every `.c` and `.cpp` file here.

## Files

**Start and system**

| File | What |
|---|---|
| `os.c` | start-up, the "interrupts off" lock, arena, time, log (`glue_log`), fatal error screen, switch files |
| `thread.c` | GameCube threads, semaphores and their strict priorities on PSP threads |
| `io.c` | display sync, buttons and scripted input (`input.txt`), the GameCube's audio memory (ARAM) |
| `dvd.c` | disc access: opens the converted files, finds model and texture data in `ge.pak` |
| `card.c` | the memory card as one file, `save.bin` |
| `sdkmath.c` | the SDK's matrix and vector functions, many on the VFPU |
| `memmap.c` | writes a memory map to the log when an allocation fails |
| `glue.h` | declarations shared by these files |

**Graphics**

`gx.c` is one compilation unit. Its parts are in `gx/`, sorted by topic, and share static variables. They end in `.inl` because
they cannot be compiled alone. Separate `.c` files would cost speed: the compiler could no longer inline across them.

| Part in `gx/` | What |
|---|---|
| `renderer_state` | variables and macros the other parts share |
| `ge_init`, `ge_command_list`, `frame`, `present` | set-up; command lists and how they reach the GE; frame begin and end; swap and statistics |
| `gx_transform`, `gx_pixel_state`, `gx_tev`, `gx_lights`, `gx_texture_objects` | the GameCube's `GX…` functions. They only store state |
| `ge_state` | turns that state into GE state, skips what is already set |
| `texture_binding` | binds converted textures and palettes, keeps them in video memory |
| `immediate_draw` | draws the vertices the game sends one by one (2D, text, some effects) |
| `framebuffer_copy`, `screen_filter` | copies of the picture and full-screen filters |
| `model_geometry` | finds and checks the converted geometry of a model part |
| `model_culling`, `model_lights`, `model_skinning` | view tests, choice of lights, bone matrices |
| `model_renderer` | the renderer for all 3D models: its data and tables. The next six parts belong to it |
| `mesh_cache`, `mesh_build` | finds the mesh of a model; records its GE commands once |
| `mesh_culling`, `mesh_draw`, `guard_band_clipper` | the work per frame: view test, drawing, cutting very large parts |
| `foot_shadows`, `billboards` | foot shadows; flat stand-ins for far models (off by default) |
| `render_options`, `debug_switches` | triangle budget; switch files |
| `on_screen_display`, `screenshot`, `profiler`, `debug_probes`, `mesh_debug`, `ge_list_dump` | numbers on the screen, pictures, time measurement, debugging |

| File | What |
|---|---|
| `ge_imm.h` | a faster way to draw 2D and effects, called directly by changed game code |
| `framebuffer.h`, `skin_packets.h` | video memory layout; prepared command packets for characters |
| `occl.c`, `pvs.c` | skip what is hidden behind walls: at run time, and from precomputed tables |

**Media Engine** (the PSP's second CPU)

| File | What |
|---|---|
| `me.c`, `me.h` | the main CPU's side: queue jobs, wait for results |
| `me_task.c` | the jobs: clipping, sound mix, route and collision queries. No library calls allowed, see the top of the file |
| `me_worker.cpp` | the loop that runs on the Media Engine |

**Sound and movies**: `snd.c` (effects, mixer), `mus.c` (streamed music), `mov.c` (movies).

**Measuring**: `fnprof.c` (time per function), `sccount.c` (system calls), `frame_stats.h` (frame times), `gx/profiler.inl`.

## One frame

1. The game updates players, enemies, effects and the camera (`decomp/src/game/game.cpp`).
2. It walks its draw lists (`decomp/src/game/trans.cpp`). Models go to `nr_draw` in `gx/mesh_draw.inl`. 2D and
   effects go to `ge_imm.h` or `gx/immediate_draw.inl`. Both append commands to the current GE list.
3. `frame_end` in `gx/frame.inl` closes the list. The GE draws it while the CPU already works on the next frame.
4. `swap_now` in the same file waits for the GE, shows the picture and collects the statistics.

## Names

- Functions and variables are `lower_case`, types `CamelCase`, macros and constants `UPPER_CASE`. Say what it is: `depth_test_on`,
  not `z_en`.
- `GX…`, `OS…`, `DVD…`: functions of the GameCube SDK, named as the game calls them.
- `glue_…`, `re4_…`: called by the game code or by several files. `nr_…`: the native model renderer.
- `ge_…`: state or commands of the PSP's graphics chip. `imm_…`: immediate drawing. `dl_…`: display lists, the geometry of a model
  part. `stat_…`: counters for the log.
- Units go at the end of the name: `_us` microseconds, `_bytes`, `_count`.

## Things that bite

- The caches of the CPU, the GE and the Media Engine are not connected. Write data back before another unit reads it.
- A read of a 16 or 32-bit value at an unaligned address crashes on the PSP. The GameCube allowed it.
- `double` math is done in software and is very slow. Use `float` and the `f` functions.
- The GE keeps its state between frames. Set what you need; do not assume a default.

## Switch files

Empty or short text files next to `EBOOT.PBP` change the behaviour at start, without a new build. They are read with
`glue_switch_present`, `glue_switch_text` and `glue_switch_open`; search for these names to see all of them. Useful ones:

| File | Effect |
|---|---|
| `title.txt` | start at the title screen. Without it the game opens a menu to pick a room |
| `input.txt` | scripted button presses, jumps to rooms, screenshots (format: `io.c`) |
| `noosd.txt` | no numbers on the screen |
| `wire.txt` | wireframe |
| `lod.txt`, `far.txt` | distance of the simple models; draw distance |
| `nome.txt`, `nosound.txt`, `nomusic.txt` | Media Engine jobs, sound, music off |
| `logsync.txt` | write every log line at once, to find a freeze |
| `gxdbg.txt` | bit mask of renderer tests, see `gx/debug_switches.inl` |

Delete them when you are done. They stay active until then.

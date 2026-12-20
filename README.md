# Resident Evil 4 for the PSP (alpha)

A native PSP port of Resident Evil 4, built from the [GameCube decompilation](https://github.com/adonis-singh/re4) and
the data of your own PlayStation 2 disc. **No game data is included**, neither here nor in the releases: you need a disc
image of the USA version (SLUS-21134) that you made from your own disc.

The game runs as a PSP program. It does not emulate, and it converts nothing while it runs: a script on your computer
converts the disc once, and the result goes on the memory stick.

## State

Alpha. The rooms load and can be walked through on a real PSP-2000. **The game has not been played from start to end**, so
expect places where it stops. Most rooms run at 27 to 30 fps. Movies, music, sound, menus and saving work.

See [Known problems](#known-problems) before you start.

## What you need

**PSP**

- PSP-2000, PSP-3000 or PSP Go with custom firmware that gives programs the extra memory (tested: PSP-2000 with ARK-4).
  A PSP-1000 does not have enough memory.
- 2.5 GB free on the memory stick.

**Computer**

- macOS. Linux should work but is untested; on Windows use WSL, also untested.
- 12 GB of free disk space
- your PS2 disc image (`.iso`)
- Python 3.13 or newer with `numpy` and `scipy` (`python3 -m pip install numpy scipy`)
- `ffmpeg` with the `libx264` encoder (the usual packages have it) and a C compiler (macOS: `xcode-select --install`)
- only to compile the game yourself: `make` and the [pspdev toolchain](https://pspdev.github.io) in `~/pspdev`, or
  `PSPDEV` set to its folder

## Build

There are two ways. Both use the same command and end with the same folder.

- **Without a toolchain:** download the zip from [Releases](https://github.com/bruder-grimm/re4_psp/releases) and unpack
  it. The game program (`EBOOT.PBP`, `re4.prx`) is already built; the script only converts your disc.
- **From source:** clone this repository. The script compiles the game first.

Then, in that folder:

```sh
./build.sh "path/to/Resident Evil 4 (USA).iso"
```

The conversion takes one to two hours on a recent Mac. If it is interrupted, run the same command again: finished steps are
skipped. The result is the folder `build/psp/PSP`.

## Install on the PSP

1. Connect the PSP by USB (or put the memory stick into a card reader).
2. Copy `build/psp/PSP` to the top folder of the memory stick. The folders merge with what is there; afterwards the stick has
   `PSP/GAME/RE4PSP/EBOOT.PBP` and, next to it, `re4.prx`, `edram4.prx`, `mefw.prx` and the folder `disc`.
3. Eject the stick properly, or the last files may be cut short. To check the copy:
   `cd /Volumes/YOUR_STICK && shasum -c /path/to/build/psp/files.sha1 | grep -v OK$` prints nothing if every file is right.
4. On the PSP: Game, Memory Stick, "Resident Evil 4 (PSP port)". Start it from the custom firmware's normal menu.

To update, copy the new folder over the old one. Your saves are in `PSP/GAME/RE4PSP/save.bin`; copying does not touch them.

### Less space

Movies are 0.5 GB. The game skips a movie whose files are missing, so you can delete pairs `NAME.pmf` and `NAME.vgs` in
`disc/movie`. Names begin with the room (`r333s20` belongs to room r333).

### It does not start

The boot program writes every step to `boot.txt` in `PSP/GAME/RE4PSP` and shows the reason on the screen. The usual ones: a
file missing after the copy, or too little memory (a PSP-1000, or plugins that use memory: turn them off).

## Controls

| Button | Action |
|---|---|
| Stick | walk and turn, aim, menus |
| D-pad | look around |
| Cross | fire, action, confirm |
| Square | run, back |
| Circle | Ashley: wait / follow |
| Triangle | inventory |
| L / R | knife / aim |
| SELECT / START | map / options |
| hold SELECT, press Circle | screenshot |

Save at a typewriter.

## Known problems

The full list with causes is [docs/bugs.md](docs/bugs.md). The ones you will notice:

- **Progress:** not tested from start to end. Save often and in more than one slot. Separate Ways is not included (its rooms
  are there, its story code is not). The other extra modes are untested.
- **Freezes:** the cause of the freeze while the next room loads is fixed (40 of 40 room changes ran). One freeze in r11e, outside
  a load, is not explained. If the PSP freezes, hold the power switch up for ten seconds and start again from your last save.
- **Speed:** below 30 fps in the heaviest rooms. With enemies: the castle hall with the water (r208) about 20, the tower
  (r227) 19 to 25, r205 about 23, the island's r31c about 25.
- **Picture:** lower texture resolution than the PS2. Single rooms have wrong or missing pieces (r20b, r328, r333,
  r404), r100 has a white patch in the sky.
  Lights that flicker or move do not light the rooms, and the screen filters of the original are off.
- **Memory:** about 1 MB is left in the worst rooms. Plugins that take memory can make the game stop.
- **Sound:** an effect can keep playing after its cause is gone.
- The PSP runs at 333 MHz, so the battery does not last as long as in other games. Sleep mode while playing is untested,
  above all during a movie.

## Report a problem

The text at the top of the screen shows frame rate, triangles, CPU and GPU time, room number (`r101`) and position. A report
is only useful with the room number.

1. When you see the problem, hold SELECT and press Circle. The screenshot is saved as `shot_r101_00.png` in
   `PSP/GAME/RE4PSP`. If the game is frozen, take a photo of the screen instead.
2. Copy `log.txt` from that folder **before you start the game again**. If you already did, take `log_prev.txt`.
   After an error screen also take `boot.txt`.
3. Look in [docs/bugs.md](docs/bugs.md) and the [open issues](https://github.com/bruder-grimm/re4_psp/issues) whether it is known.
4. Open an [issue](https://github.com/bruder-grimm/re4_psp/issues/new) with:
   - the room number, and the version (release name or commit)
   - PSP model and custom firmware
   - what you did, what happened, what you expected, and whether it happens every time
   - the files from steps 1 and 2

**Do not attach game data**: no disc image, nothing from the `disc` folder.

An empty file named `noosd.txt` in the game's folder hides the text.

## About the project

The game code is the complete [decompilation](https://github.com/adonis-singh/re4) of a GameCube debug build: C and C++ that
compiles back to the original program. This project compiles that code for the PSP and replaces everything the GameCube
provided: graphics, sound, threads, disc and memory card. Models, textures, rooms, sound and movies come from the PS2
version, so one disc is all you need.

The PSP has a 333 MHz CPU and, in practice, about 50 MB for the program and its data. So three rules apply:

- **Convert early.** A script prepares all data on the computer in the exact form the PSP needs. The PSP only loads it.
- **Draw natively.** 3D models do not go through an emulation of the GameCube's graphics calls. They are prepared lists of
  commands for the PSP's graphics chip.
- **Measure on a PSP.** The target is 30 frames per second, which is 33.3 ms of CPU time per frame. An emulator cannot tell you that.

```
 decomp/  (game code)          your PS2 disc image
     |                              |
 prep.py: PSP changes           ps2build.sh: convert models, textures,
     |                          sound, movies, rooms
 build.py: compile                  |
     |                              |
 link.py: + port/glue               |
     |                              |
 EBOOT.PBP, re4.prx             disc/
     +--------------+---------------+
                package.sh
                    |
         build/psp/PSP  ->  memory stick
```

## Find your way around

| Folder | What | More |
|---|---|---|
| `decomp/` | the game: rules, enemies, rooms, menus. A git subtree with the PSP changes made in place | [README](decomp/README.md) |
| `port/glue/` | the PSP side: graphics, sound, threads, files | [README](port/glue/README.md) |
| `port/tools/` | build, data conversion, tests, analysis | [README](port/tools/README.md) |
| `port/src/`, `port/include/` | PSP versions of single game files; the header every game file gets first (`psp_prelude.h`) | |
| `port/pspsys/` | program entry and the small boot program | |
| `port/devtest/` | small PSP programs that measure the hardware | |
| `port/third_party/` | Media Engine libraries | |
| `docs/` | known bugs, measurements, file formats, development log | [below](#documents) |
| `build/` | everything generated. Never in git | |

Where to look for a change:

| You want to change | Start in |
|---|---|
| how the game plays | `decomp/src/game/`; enemies `decomp/src/em*`, weapons `decomp/src/wep*`, the player `pl*.cpp` |
| one room, for example r205 | `decomp/src/st2/r205.cpp`: the first digit is the stage |
| inventory, map, codec | `decomp/src/Sscrn/` |
| how a 3D model is drawn | `port/glue/gx/model_renderer.inl`, `port/glue/gx/mesh_draw.inl` |
| text, HUD, effects on the screen | `port/glue/ge_imm.h`, `port/glue/gx/immediate_draw.inl` |
| the shape or texture of a converted model | `port/tools/gemodel.py`, `port/tools/texconv.py` |
| buttons | `port/glue/io.c` |
| sound, music | `port/glue/snd.c`, `port/glue/mus.c` |

Names: `rSNN` is room NN of stage S (stage 1 village, 2 castle, 3 island). `GX` is the GameCube's graphics interface, `GE` the
PSP's graphics chip, `ME` its second CPU (Media Engine). `RE4_PSP` and "PSP port" mark changes in the game code.

## Contribute

1. Build the game once as described [above](#build). You need the pspdev toolchain.
2. Pick something from [docs/bugs.md](docs/bugs.md), or a room that looks wrong.
3. Change the code, then compile it. This takes about a minute:

   ```sh
   python3 port/tools/build.py -j 8 && python3 port/tools/link.py
   ```

4. Try it. On a Mac, PPSSPP: `port/tools/setup.sh` once, then `port/tools/run.sh -l 120 NAME`. On a PSP: copy
   `build/link/stub/EBOOT.PBP` and `build/link/stub/re4.prx` over the installed ones. PPSSPP shows whether the picture and the
   game work. It says nothing about speed.
5. Run `port/tools/format.sh` (needs `clang-format`) and open a pull request. Say what you changed, how you tested it, and on
   which device.

After a change to a converter, convert again into a new folder: `port/tools/ps2build.sh build/disc_new`.

**Never commit game data:** no disc images, converted files or screenshots of the game. `build/` is ignored by git for that reason.

### Documents

- [docs/bugs.md](docs/bugs.md): all open defects
- [docs/performance.md](docs/performance.md): measurements on the PSP, what helped and what did not. Read it before you optimise.
  [docs/profile.md](docs/profile.md) and [docs/perf-steps.md](docs/perf-steps.md) list where the CPU time goes
- [docs/me.md](docs/me.md): rules for code on the Media Engine
- [docs/ps2_assets.md](docs/ps2_assets.md): the file formats on the PS2 disc
- [docs/devlog.md](docs/devlog.md): technical reference and the dated history of causes and fixes. Long; search it for a file or room

## Credits

- The decompilation: https://github.com/adonis-singh/re4 and its contributors
- Media Engine libraries: mcidclan (MIT, `port/third_party`)
- The PSP toolchain: pspdev

Resident Evil 4 belongs to Capcom. This project is not connected with Capcom, Nintendo or Sony.

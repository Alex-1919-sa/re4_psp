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
- 5.5 GB free on the memory stick (3.5 GB of it is movies, see [Less space](#less-space)).

**Computer**

- macOS. Linux should work but is untested; on Windows use WSL, also untested.
- 12 GB of free disk space
- your PS2 disc image (`.iso`)
- Python 3.13 or newer with `numpy` and `scipy` (`python3 -m pip install numpy scipy`)
- `ffmpeg` and a C compiler (macOS: `xcode-select --install`)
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
   `PSP/GAME/RE4PSP/EBOOT.PBP` and, next to it, `re4.prx`, `edram4.prx` and the folder `disc`.
3. Eject the stick properly, or the last files may be cut short. To check the copy:
   `cd /Volumes/YOUR_STICK && shasum -c /path/to/build/psp/files.sha1 | grep -v OK$` prints nothing if every file is right.
4. On the PSP: Game, Memory Stick, "Resident Evil 4 (PSP port)". Start it from the custom firmware's normal menu.

To update, copy the new folder over the old one. Your saves are in `PSP/GAME/RE4PSP/save.bin`; copying does not touch them.

### Less space

Movies are 3.3 GB. The game skips a movie whose files are missing, so you can delete pairs `NAME.mvd` and `NAME.vgs` in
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
- **Freezes:** now and then the PSP freezes completely while it loads the next room (seen four times in about 300 room changes). Hold
  the power switch up for ten seconds, then start again from your last save.
- **Speed:** below 30 fps in the heaviest rooms. With enemies: the castle hall with the water (r208) about 20, the tower
  (r227) 19 to 25, r205 about 23, the island's r31c about 25.
- **Picture:** lower texture resolution than the PS2. Single rooms have wrong or missing pieces (r20b, r328, r333, r404).
  Lights that flicker or move do not light the rooms, and the screen filters of the original are off.
- **Memory:** about 1 MB is left in the worst rooms. Plugins that take memory can make the game stop.
- **Sound:** an effect can keep playing after its cause is gone.
- The PSP runs at 333 MHz, so the battery does not last as long as in other games. Sleep mode while playing is untested.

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

## For developers

```sh
python3 port/tools/build.py -j 8 && python3 port/tools/link.py   # code only, after the first ./build.sh
port/tools/setup.sh && port/tools/run.sh -l 120 smoke            # run it in PPSSPP (macOS)
port/tools/release.sh VERSION                                    # the zip for a release, code only
```

- [docs/devlog.md](docs/devlog.md): technical reference, map of the repository, index of the tools, dated log of causes and fixes
- [docs/bugs.md](docs/bugs.md): open defects; [docs/performance.md](docs/performance.md): measurements on the PSP
- `decomp/`: the decompilation (git subtree) with the PSP changes; `port/`: everything else

PPSSPP is good for checking function and picture. It says nothing about speed on a PSP. Never commit game data, converted
files or screenshots.

Run `port/tools/format.sh` before you commit C or C++ in `port/` (needs `clang-format`).

## Credits

- The decompilation: https://github.com/adonis-singh/re4 and its contributors
- Media Engine libraries: mcidclan (MIT, `port/third_party`)
- The PSP toolchain: pspdev

Resident Evil 4 belongs to Capcom. This project is not connected with Capcom, Nintendo or Sony.

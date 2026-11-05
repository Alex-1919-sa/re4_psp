# RE4 PSP: first device test

EBOOT build: SHA-1 `<from package.sh>`. <What this build changes, in one or two sentences.> No sound.

## Copy to the memory stick

1. Use a PSP-2000, PSP-3000 or PSP Go with custom firmware. Turn on the firmware's extra memory (64 MB) setting. A PSP-1000 cannot run this build.
2. Make sure the stick has at least 2.6 GB free.
3. Copy the folder `build/psp/PSP/GAME/RE4PSP` to the stick as `PSP/GAME/RE4PSP` (<size>, <N> files).
4. Copy `~/Downloads/re4_g4be08/disc1.gcm` to the stick as `PSP/GAME/RE4PSP/re4.gcm` (1.46 GB). Do not copy `input.txt` or `gxdbg.txt`.
5. Check the copy. In Terminal, go to the stick's root folder and run `shasum -c /Users/marvin/workspace/private/ports/re4/build/psp/files.sha1 | grep -v OK$`. It should print nothing.
6. Check the disc image: `shasum <stick>/PSP/GAME/RE4PSP/re4.gcm ~/Downloads/re4_g4be08/disc1.gcm`. Both lines must show the same hash.
7. Eject the stick safely before you pull the cable.

## Run (about 10 minutes)

1. Start "RE4 PSP" from the Game menu.
   - If the XMB shows an error code instead of starting, write the code down and stop here. This usually means the 64 MB mode is off.
2. A black room menu appears (this build starts through the game's developer menu). Press START once.
   - Time how long it takes until you see the first picture of the game.
3. A codec call with Hunnigan appears (subtitles, no sound). Press START to close it.
4. A "Playing Manual" screen with "1/4" appears. Press RIGHT three times, then Cross.
5. Play for about 5 minutes:
   - stick: walk;
   - R: aim; Cross while aiming: shoot;
   - walk down the path into the village.
   - Don't use sleep mode. It waits until the game exits.
6. Leave with HOME → Exit.
   - If the game froze, wait 30 seconds. Then hold the power switch up until the PSP turns off.

## Bring back

- `PSP/GAME/RE4PSP/log.txt`. Also bring `log_prev.txt` if you had to restart.
- A photo of any error screen ("RE4 PSP stopped: ...").
- How long step 2 took, and whether the game felt smooth or choppy.

## What success looks like

- Leon walks, aims and shoots in r100 and r101 for 5 minutes without freezing.
- HOME → Exit returns to the XMB.
- `log.txt` starts with `re4: PSP port starting ...` (it shows the free memory) and has `mem:` and `gx: frame` lines every few seconds.

## Known in this build

- No sound.
- Manual pages show their titles but not their pictures.
- After you die, "continue" shows a grey screen. Exit and start again.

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
   - The EBOOT is a small boot stub: it shows "RE4 PSP boot" and loads the game (`re4.prx`). If the screen shows a stop message
     (not enough memory, a load error with a code): photograph it, press a button to leave, and bring back `boot.txt`.
   - "Not enough memory": turn on the ARK extra memory (64 MB) setting, check the stick, try again. Cross = try anyway.
   - If the XMB itself shows an error code, write it down and stop here (the stub did not even start).
2. Logos, then the title screen (title.txt is in the folder). Time how long until the first picture.
3. Choose New Game (the menu starts on Load Game: press UP, then Cross). Codec call and manual: START / RIGHT x3 + Cross.
4. Play for about 5 minutes:
   - stick: walk; D-pad = C stick (look around in the scope / first-person look), the d-pad still works in menus;
   - R: aim; Cross while aiming: shoot;
   - walk down the path into the village.
   - Don't use sleep mode. It waits until the game exits.
5. Leave with HOME → Exit.
   - If the game froze, wait 30 seconds. Then hold the power switch up until the PSP turns off.

## Bring back

- `PSP/GAME/RE4PSP/boot.txt` (the boot stub's log: memory, firmware, what failed) and `log.txt`. Also bring `log_prev.txt` if you had to restart.
- A photo of any error screen ("RE4 PSP stopped: ...").
- How long step 2 took, and whether the game felt smooth or choppy.

## What success looks like

- Leon walks, aims and shoots in r100 and r101 for 5 minutes without freezing.
- HOME → Exit returns to the XMB.
- `boot.txt` ends with a `StartModule = ... status 00000000` line and `free now ...`; `log.txt` starts with `re4: PSP port starting ...` (it shows the free memory) and has `mem:` and `gx: frame` lines every few seconds.

## Known in this build

- No sound.
- Manual pages show their titles but not their pictures.
- After you die, "continue" shows a grey screen. Exit and start again.

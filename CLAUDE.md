# Target (user override 2026-11-14)

Read `docs/target.md` first. Any project/game code may be rewritten. Old cuts are not exemptions. Acceptance: native PSP
end to end, locked 30 fps on real hardware, complete progression, no graphical defects.

# RE4 PSP port: instructions for agents

Start here:
1. Read `STATE.md` section 0 (takeover brief: numbers, plan, rejected ideas, device safety), then the rest (gates, outstanding work). `docs/target.md` is the acceptance contract.
2. Use `README.md` as the technical reference (memory map, glue, converters, audio tests).
3. Load the skill that matches the task (`.claude/skills/`):
   - `re4-run-ppsspp`: build, run, pad scripts, screenshots, reading the log;
   - `re4-contact-sheet`: contact sheets (`tile`, `sheet`, suite report);
   - `re4-render-debug`: glitches, the native renderer (nr.h), Dolphin references, lm.py structure checks;
   - `re4-patch-game-code`: prep.py PATCHES, func_patches, sound stubs, shared module units;
   - `re4-convert-data`: offline conversion, sidecars, textures, fonts;
   - `re4-debug-hang-crash`: ppdbg.py, IR core, stress toggles, the lock model;
   - `re4-psp-release`: hardware checks, package, numbered device-test steps, reading device logs.
4. Load the global `psp-developer` skill for PSP hardware facts.
5. No subagents in this repo (user, 2026-11-19). Do the work yourself.
   Images: prefer numeric checks (pixel sampling, log greps). When a frame must be looked at, use small crops or one contact sheet.
   Do not use the local model server :8080 or `port/tools/vlm.py` (too slow). `port/tools/lm.py` (:9931) is allowed.
6. Conserve tokens. Address the user as "big boss"; keep updates and final replies short.
7. Goal: **locked 30 fps on real PSP hardware**, then progression (`STATE.md` section 5).
   Read `docs/performance.md` before any performance work. PPSSPP is for functional checks, not hardware performance conclusions.

Rules from the user (always):
- No runtime conversion and no interpreters. Data is converted offline; the PSP uses it as is.
- Never commit game data (disc images, `build/`, `.ge` sidecars, converted files, game screenshots).
- Commit only when asked.
- Downloads (including `git fetch upstream`, pip) need the user's OK.
- `decomp/` may be edited directly (user, 2026-11-12), e.g. for the PSP render-setup rewrite. prep.py PATCHES must still apply
  after such edits; small fixes can still go through PATCHES / `func_patches.py`.
  `decomp/` is a git subtree in this repo. macOS case collisions (`src/Tools` vs `src/tools`) show 3 files as modified: never commit those.
- Device runs over psplink are autonomous (`port/tools/device/`, skill `re4-psp-release` section 0): verify in PPSSPP
  first, then run. Memory-stick packages for the user still go with a numbered list (copy / press / bring back / success).
- PPSSPP numbers are relative only (222 MHz, ~5 MB more memory than a PSP).
- Check `~/.config/ppsspp/PSP/GAME/RE4PSP/input.txt` and `gxdbg.txt` before every run. They persist between runs.
  End state of every task: no `input.txt`, `gxdbg.txt`, `title.txt`, `sound.txt` in that folder (the user starts PPSSPP by hand and a leftover
  `input.txt` replays a script; user, 2026-11-11). The old script is kept in `build/run/input_backup.txt`, for reference only.
- Write screenshots to new file names; the Read tool caches images by path.
- Keep README.md's state section current. Record causes and fixes there with the date.

Fresh checkout: `port/tools/setup.sh`, then `python3 port/tools/build.py -j 10 && python3 port/tools/link.py`.

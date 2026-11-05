# RE4 PSP port: instructions for agents

Start here:
1. Read `HANDOFF.md` (state, rules, open problems in priority order).
2. Use `README.md` as the technical reference.
3. Load the skill that matches the task (`.claude/skills/`):
   - `re4-run-ppsspp`: build, run, pad scripts, screenshots, reading the log;
   - `re4-render-debug`: glitches, gxdbg toggles, the paint probe, Dolphin references;
   - `re4-patch-game-code`: prep.py PATCHES, func_patches, sound stubs, shared module units;
   - `re4-convert-data`: offline conversion, sidecars, textures, fonts;
   - `re4-debug-hang-crash`: ppdbg.py, IR core, stress toggles, the lock model;
   - `re4-psp-release`: hardware checks, package, numbered device-test steps, reading device logs.
4. Load the global `psp-developer` skill for PSP hardware facts.
5. Hand large screenshot batches to the `shot-reviewer` agent (`.claude/agents/`) first.

Rules from the user (always):
- No runtime conversion and no interpreters. Data is converted offline; the PSP uses it as is.
- Never commit game data (disc images, `build/`, `.ge` sidecars, converted files, game screenshots).
- Commit only when asked.
- Downloads (including `git submodule update`, pip) need the user's OK.
- `decomp/` stays pristine: change game code through `port/tools/prep.py` PATCHES / `func_patches.py`.
  `git status` showing `decomp` modified is the `src/Tools` vs `src/tools` case collision; ignore it.
- Device runs are rare (12+ minutes for the user). Verify in PPSSPP, batch, then ask with a numbered list (copy /
  press / bring back / success).
- PPSSPP numbers are relative only (222 MHz, ~5 MB more memory than a PSP).
- Check `~/.config/ppsspp/PSP/GAME/RE4PSP/input.txt` and `gxdbg.txt` before every run. They persist between runs.
- Write screenshots to new file names; the Read tool caches images by path.
- Keep README.md's state section current. Record causes and fixes there with the date.

Fresh checkout: `port/tools/setup.sh`, then `python3 port/tools/build.py -j 10 && python3 port/tools/link.py`.

---
name: re4-patch-game-code
description: Change RE4 game code for the PSP port without touching decomp/: literal patches in port/tools/prep.py PATCHES, whole-function replacements in func_patches.py, the sound-off stubs, shared module units in build.py, and port-side C in port/src/psp. Use whenever a fix needs the game's C++ (decomp/src) to behave differently.
---

# Patching game code

`decomp/` is a submodule on our fork (bruder-grimm/re4_psp, branch `psp-port`); direct edits are allowed (CLAUDE.md), commit + push them there. prep.py copies it to `build/tree/` and rewrites it there.

## 1. Literal patches: prep.py `PATCHES`

```python
PATCHES = {
    "src/game/read.cpp": [(OLD, NEW, COUNT), ...],   # key = path under decomp/, exact text, how many occurrences
}
```

1. Find the anchor in `decomp/src/...`. It must be exact text (indentation, `\n`) and occur exactly COUNT times in
   that file. prep.py fails when the count differs. Include the function's signature line in the anchor when the
   text is generic.
2. **Each file has one key.** If the file already has an entry, append your tuple to its list. A second key with the
   same name would silently win, and `_check_patch_keys()` exits with "duplicate keys". `grep -n '"src/game/FILE.cpp"' port/tools/prep.py` first.
3. Mark the new code `// PSP port: why` (and `// PSP port: test log` for temporary logging, so it is easy to find
   and remove later).
4. Declare port functions in the patch itself: `extern "C" void glue_fatal(const char*, ...);`. Glue functions are C.
5. After editing prep.py: `python3 -c "import ast; ast.parse(open('port/tools/prep.py').read())"`. Then build and
   check the result in `build/tree/src/...`.
6. Edit prep.py with small, exact Python replacements (read the file, `assert old in s`, replace once). Whole-region
   rewrites by index broke the PATCHES dict once (a missing comma, garbage text).

## 2. Whole functions: `port/tools/func_patches.py`

`FUNCS[path] = [(signature line, new body)]` replaces from the signature to the first line that is exactly `}`. Use it
for PowerPC asm functions or when a patch would rewrite most of a function.

## 3. Port-side code

- `port/src/psp/*.c(pp)` is compiled into the program, for example `compat.cpp` (helpers the patches call) and
  `gcram.c` (the GameCube RAM and the big buffers).
- `port/glue/*.c` is the SDK replacement (OS, threads, DVD, GX).
- To call game C++ from C, use `extern T name(args) __asm__("_Z…mangled")` (see gx.c, which calls
  `MemCheckHeapEnd`). Global C++ variables are not mangled.

## 4. Sound and other cuts

- `prep.py sound_off` guards every function in `port/tools/sound_api.txt` with `if (re4_sound_off) return …;`.
- The return values come from `SOUND_RET`, with special cases in `ins()`. For example, `SndStrReq(blk, …)` returns a
  dummy nonzero stream id so callers that wait for a stream see it ready and finished.
- If a game screen hangs waiting on sound, the answer it gets from the stub is the first suspect.

## 5. REL modules

- Each module is linked as one relocatable with its own copies of shared sources (build.py).
- `SHARED_UNITS` links a source only once, in the first module. Use it only when the copies are identical. Their
  module-specific globals then become one variable: em10.cpp's `Em10SetFunc` is kept per module slot and per enemy
  (`compat.cpp re4_em10_*`, the read.cpp / em.cpp / em10.cpp patches).
- When a module's object list changes, delete its `build/obj/mod/<mod>.r.o` so it relinks.

## 6. PSP vs GameCube differences

- Unaligned u16/u32 loads fault on the PSP (byte loads: `re4_u16u`).
- `(s32) ptr < 0` pointer tests (`re4_s32`).
- GameCube addresses become `RE4_GC(addr)`.
- `new (p) T()` zero-fills in GCC.
- A function missing its return value becomes an endless loop with GCC 15.
- Fixed GameCube buffer sizes may be too small for converted data: rooms ship decompressed, so the room buffer is
  5.8 MB, with a size check in read.cpp.

Run `CORE=2 port/tools/run.sh` to have PPSSPP's IR core report alignment faults with a PC.

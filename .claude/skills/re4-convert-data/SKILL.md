---
name: re4-convert-data
description: Convert RE4 GameCube disc data offline for the PSP port (port/tools/conv.py, gemodel.py, texconv.py) - endianness, GE geometry sidecars, GE-native textures, font sheets - reconvert a subset, add a converter for a new file or container tag. Use when the game reads data it does not understand, a file is "NOT CONVERTED", textures or models come out wrong, or a data layout must change for the PSP.
---

# Offline data conversion

Rule from the user: **everything is converted offline**, and the PSP reads it as is. No runtime decode, no runtime
LOD, no runtime texture conversion. Converted data and sidecars are game data. They live in `build/disc_snd/` and are
never committed.

## Commands

```bash
python3 port/tools/conv.py ~/Downloads/re4_g4be08/disc1.gcm                 # whole disc -> build/disc_snd (long)
python3 port/tools/conv.py ~/Downloads/re4_g4be08/disc1.gcm --only "font/*"  # a subset (glob on the lower-case disc path)
python3 port/tools/conv.py ~/Downloads/re4_g4be08/disc1.gcm --tags           # container entry tags seen + converter
python3 port/tools/verify_disc.py ~/Downloads/re4_g4be08/disc1.gcm           # disc id + main.dol / REL hashes
```

- After converting model files, the `.ge` sidecar header format must match gx.c. If you change the sidecar layout,
  reconvert **all** files, not only some.
- `dvd.c` prefers `build/disc_snd/<path>` and reports that file's length. Without a converted file, the game reads the
  original big-endian file from the .gcm. The log then says `dvd: NOT CONVERTED (big-endian) <file>` for `.das`,
  `.drs` and `.dat` files.

## What converts where

- **`conv.py`:**
  - `ENTRY[tag]` converters per container entry tag (TPL, BIN models, SMD, motions, collision, …), plus whole-file
    converters by glob at the end of the file (`("font/*.fnt", fnt)`, `("etc/*.esl", esl)`, …);
  - conversions are in place: same size, same offsets;
  - an entry with an unknown tag gets its tag blanked, so the game treats it as missing instead of parsing
    big-endian data.
- **`texconv.py`:** GX texels go to the GE layout in place; the table in its docstring lists the formats.
  - A level converts only when a row is a multiple of 16 bytes. Otherwise `gemodel.texture` writes a padded copy
    into the sidecar.
  - CMPR colour + I4/I8 mask pairs get a DXT3 copy (`texture_pair`).
- **`gemodel.py`:** each model display list becomes an indexed GE triangle list, a static vertex buffer, a far-view
  LOD list and bounds, keyed by FNV-1a of the list bytes plus the model's first vertices.
- **Fonts:** `fnt_split` lays 1024-wide sheets out as 512 × 2h, since the GE takes at most 512. Japanese sheets
  taller than 256 stay as they are.

## GE limits that data must respect

- Textures at most 512 × 512. Sizes are powers of two in sceGuTexImage; gx.c rounds up and scales UVs.
- Texture rows are multiples of 16 bytes; swizzle needs heights that are a multiple of 8.
- No X/Y clipping: a triangle with a vertex outside the 4096-pixel window is dropped.
- s16 positions are normalised; gx.c pairs them with a scale matrix.

## Adding a converter

1. Find where the game reads the data: `decomp/src`, and the struct in `decomp/include`.
2. Write the converter next to similar ones. Swap every field the C++ reads (`sw16` / `sw32` on ranges). Leave GPU
   payloads in the layout the glue expects: display lists stay big-endian (the glue reads them as a command stream),
   arrays reached through GXSetArray become native.
3. Reconvert that subset with `--only`, run the game to the place that reads it, check the log and the screen.
4. Add the format to README.md's converter list.

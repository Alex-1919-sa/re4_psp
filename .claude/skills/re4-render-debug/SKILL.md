---
name: re4-render-debug
description: Find and fix rendering glitches in the RE4 PSP port (black or missing ground, wrong blending, missing text or textures, shimmer, wrong colours) using the gxdbg.txt toggles, the paint-by-draw-index probe, Dolphin reference screenshots and the native renderer (port/glue/nr.h, gx.c helpers). Use when a screenshot looks wrong or the user reports graphical glitches.
---

# Render debugging

> **2026-11-13: the GX-on-GE renderer is deleted.** Models draw only through the native renderer
> (`port/glue/nr.h`: per-part GE CALL fragments built once per model data + texture set; `trans.cpp`
> `NatModelRender` -> `nr_cull` / `nr_draw`). GX setters are no-ops; TEV, immediate mode, display-list decode and
> mesh blocks are gone, so most gxdbg toggles and the paint probe below no longer act on anything. What still applies:
> Dolphin references, the converters (gemodel / texconv), the lighting rule (vertex colours only when the game's
> channel takes them: `chan_matsrc`, `chan_ambsrc`), and the structure check with `port/tools/lm.py`. Missing HUD,
> text, effects, shadows are expected (STATE.md section 6), not bugs. Native renderer: `port/glue/nr.h`.


The renderer is `port/glue/gx.c`: GX calls on sceGu, model parts drawn from offline `.ge` sidecars
(`port/tools/gemodel.py`), textures converted offline to GE formats (`port/tools/texconv.py`). Fix causes offline in
the converters whenever the fix is about data. The user does not want runtime conversion.

## 1. Get a reference

Dolphin runs the same G4BE08 disc:

```bash
port/tools/mac/dol_scene.sh ROOMSTEPS NAME [WAIT]
```

Starts Dolphin, opens the developer menu, steps the room, turns ENEMY SET and SCENARIO off, runs DEBUG GAME and saves
`build/cmp/NAME.png`. ROOMSTEPS counts from room 0x20 in the menu's 29-room list (negative = left). Keys go in as HID
events (`build/bin/hidkey`). The Dolphin window must be able to take focus, so don't touch the keyboard during the
run. Dolphin's keyboard mapping: arrows = stick, X = A, Return = Start.

It can only start rooms at their spawn point. Places deeper in a room (the village) need walking or a Dolphin save
state. Ask the user before setting up anything new in Dolphin.

Side by side: `build/bin/sbs OUT.png LEFT.png RIGHT.png "Dolphin" "Port"`.

Port side: the `re4-run-ppsspp` skill (`input.txt` teleports + `multishot.sh` + `build/bin/sheet`).

Reviewing many frames: build one contact sheet (skill `re4-contact-sheet`) and check per frame: ground near the player
black or missing? bright untextured slab? text visible? layout and brightness vs the Dolphin frame? Sample pixels where possible.

## 2. Narrow it down with gxdbg.txt

Write `~/.config/ppsspp/PSP/GAME/RE4PSP/gxdbg.txt` (hex, optional decimal frame for the paint log). Delete it afterwards.

| Toggle | Use it to see |
|---|---|
| `2` | blending off: is the glitch a blend layer? |
| `1` / `4` / `8` | alpha test / depth test / face culling off |
| `40` | model parts untextured: lighting and vertex colour only. Black here means lighting or colour, not texture |
| `10` | no immediate draws (2D, effects, general decoder) |
| `400` | no box culling (missing objects) |
| `80` | log each sidecar load |
| `200 FRAME` | each model part painted a flat colour by draw index, and at FRAME the log lists `paint RRGGBB idx I k1 KEY tris T dyn D` |
| `100` | the game's developer text overlay |

The paint probe is the most useful one. Take a screenshot at FRAME, pick the colour of the bad surface, find its line
in the log, and you have the part's key (k1) and its draw index. Then log that draw's TEV / blend / texture state in
gx.c (guarded by the key), or dump the sidecar entry.

## 3. Known causes so far (check these first)

- **Missing big ground triangles near the camera:** the GE drops a whole triangle with a vertex outside its
  4096-pixel window. That was not r101's cause in the end; splitting exists (`GEMODEL_SPLIT`) but is off.
- **Far-view LOD chosen wrongly:** decide by the nearest box corner, not the box centre (fixed).
- **Dark terrain:**
  - game lights ignored: `GXInitLightColor` / `GXLoadLightObjImm` are now tracked (fixed);
  - colour + mask texture pairs: CMPR colour, then an I4/I8 mask as the next TPL entry. The converter writes a DXT3
    pair into the sidecar and gx.c binds it when the TEV alpha map differs from the colour map (fixed for r101).
    Other layer patterns (order, sizes, three layers) would show the same symptom.
- **Text missing:** texture wider than 512 (the GE maximum). Font sheets are split offline (`conv.py fnt_split`) and
  mes.cpp is patched. Any other 1024-wide texture will also be invisible: grep the conversion stats for widths over 512.
- **Black scenery:** a TEV "add" stage, or ambient from the vertex colour (fixed).
- **Effects:** cut on purpose (RE4 Lite). A missing fire or particle is not a bug.

## 4. Open render issues at handoff

- Village ground: black or near-black patches, a black wedge, a white slab at the trough.
- Texture shimmer at distance: check mip levels (texconv converts them; does gx.c bind them, `sceGuTexLevelMode`?)
  and filtering.
- Manual page pictures missing; HUD dark square; grey screen after death.

## 5. Verify a fix

Same script, same spots, new screenshot names. Compare with the before sheet, and with Dolphin where there is a
reference. Check the fps line did not drop. Write the cause and the fix into README.md's state section.

## GE time probes (2026-11-13)

Where the GE time goes is measured on the device, one run per mode, never in PPSSPP: `gebusy.txt` plus `gecycle.txt`
with one digit in `build/link/dev_N/` (table: STATE.md section 4). Run the
baseline twice; the difference to a mode is that part's GE time. `mipf.txt` / `mip.txt` switch the mipmap filter and
the converter's mip levels.

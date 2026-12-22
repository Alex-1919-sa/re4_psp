# Known bugs

The single list of open defects. A line goes away only after a check on a real PSP. Causes and history: devlog.md.

## Picture

- r20b: part of a hedge / wall missing. r30c: the camera is inside a wall. r11c: camera. r212: edge of the jacket.
- r328 grey water; r333 white spike; r105 white streak; r100 sky: no clouds (TexRender copy not made; the white corner patch is fixed); r308 overlay; r214 water texture; r404.
- A hole in Leon's nape.
- r10b (lake): seams between the water's tiles.
- r11f: the cutscene with button prompts shows no characters.
- r117: rain that the PS2 does not have. r100: outlines around trees, the light pool in front of the house. r224: lava does not glow.
- r208: textures flicker. r102 well: the rock is blurry. Enemies' textures are half the PS2's size.
- Movies look coarse.
- Character shape shadows missing (GameCube: projected from Id 4 lights; the port draws foot blobs, as the PS2 data does).
  Scenery sun shadows: GE prototype in r100 behind sunshadow.txt (2026-12-21, PSP: visible, +5.5 ms CPU / +4.4 ms GE:
  too slow for default). Sun per room and the ME move still open. The PS2 disc has no shadow light for them.
- Lit scenery may be 2x too bright like the characters were (GE colour doubling; characters fixed 2026-12-21).
  Pop-in: trees appeared at the 18 m cut; r100 draws to 30 m now (2026-12-20, PSP checked).
- Rooms whose base light changes with the camera use one value (31 rooms, `ps2body.py` lit_amb).
- Lights that flicker, move or belong to effects do not light rooms and characters (a speed decision).
- Textures are 128 pixels at most in rooms and on enemies, 256 on Leon, Ashley and in menus.
- r106: tree leaves have white outlines (not the texture data: blend order or the screen filter).
- r101: the water at x -30964 z 10393 shows through the fog. Where the port's fog does not cover the sky, the sky draws black.
- Codec and inventory portraits: less zoomed than on the PS2; the refraction warp of the screen copy (heat shimmer) is not ported.
- Codec: Leon was reported unlit once (2026-12-22), not reproduced.
- 256-colour menu pictures other than the codec glow are still DXT1 (banding).
- Mercenaries characters: HUNK shows a model with sunglasses and slicked hair (wrong player model file for the bonus characters).

## Speed (target: 33.3 ms of CPU per frame, 30 fps)

Measured on a PSP-2000, 2026-12-19:

- r101 look view (binoculars) 25 fps, 39 ms; village fight 24 to 27 fps, 40 to 43 ms, with or without fire in the picture.
- r208 with enemies 17 to 21 fps; r205 23 to 26; r31c 24 to 28; r10d 24 to 30.
- r227, the tower with enemies: 19 to 25 fps, about 25 ms of it render setup.
- Short dips after a room has loaded.

## Game, sound, memory

- Not played from start to end: doors, events and bosses past the first chapters are untested in sequence.
- Separate Ways: the rooms load, the story code is missing.
- Freeze of the PSP while it changes rooms (about 1 in 50 room changes; r40c to r40d froze twice on 2026-12-20). Cause found: the
  loading task was paused at vblank while it wrote a log line and held the log's lock, the main thread then waited for that lock and
  never resumed the task. Fixed in the code (`glue_defer_suspend_begin`), 40 of 40 room changes
  ran on the PSP. The freeze in r11e
  happened outside a load and may be another one.
- About 1 MB of the PSP's memory is free in the worst rooms (r101, r201, r227, r31c).
- r206: one object is missing (obm5500, `Event::GetMod : mod failed`).
- Freeze after the r101 bell cutscene (once, 2026-12-21): the game thread stayed suspended. Not reproduced since; the freeze
  dump now names the stuck task.
- Ganados never grab Leon (the grab check is not reached within 1.1 m).
- r103: shooting a medallion showed no popup. Fixed in the code, not checked on a PSP yet.
- The PS2's ambient sound emitters, door sounds and reverb tables (ESE, DSE, STB entries) are dropped by the converter.
- r106: sound effects keep looping (one short effect about every 0.7 s; `selog.txt` logs the requests).
- r101 house at x -5878 z -13142: 24 fps, 42 ms CPU in a simple view.
- r10d: the boat's sound after getting off has a fix that nobody has listened to yet.
- Partner prompts, quick-time prompts and the merchant's buy list need a check.
- One undrawn display list of 2,048 bytes (key f77c3bc3), source file unknown.

## Fixed 2026-12-22

On the PSP: codec portraits have the video lines and soft faces; the look view shows the whole valley; pitchforks and other thin parts
keep their thickness.

PPSSPP only, watch for them on the PSP:

- Item pickup screen squashed; fade after the codec squashed.
- The boulder event failed at once. Flash grenades crashed the game.
- The look view's right-stick prompt cycled through the languages.
- Codec: banding of the backdrop, white rim at Hunnigan's headset.
- Options, Screen Adjust: SCREEN INFO switches the numbers on the screen.

## Fixed 2026-12-21, checked on the PSP

- Codec and menu Leon pale with dark eyes: the codec glow was added over the whole portrait (the PS2 limits it by a mask in the
  copy's alpha). Menu characters also needed the GE's 2x colour.
- Opening shot of r101: no fog and a black sky (the port's 18 m fog was off in stage-1 cutscenes).
- Options: Screen Adjust has a sharpness slider (0 soft, 10 filter off) instead of brightness; the widescreen row is now SCREEN INFO.
- Warmer light colours on characters and scenery (`lwarm.txt` sets them; `warm.txt` tints the whole screen, off by default).

## Fixed 2026-12-20, checked in PPSSPP only

- Ladders: Leon climbed down into the ground (every ladder; PS2 record layout). Opening movie skipped on New Game (GameCube file name).
- Lit scenery (r100's trunks and all kindid 2 lit models) got no lights: an undefined switch read as code (PSP checked).
- Fades to black did not show (colour words byte-swapped on the PSP). PPSSPP only.
- On the PSP: ladders (r101 tower), r100 white sky corner (TexRender corner not cleared), r101 tower walls streaked (texture
  transposed for baked models; r101 reconverted, 7 more rooms to do).

## Fixed 2026-12-19, watch for them

Checked on the PSP:

- Saving: the PSP refused the system's save utility (80110388) while the game said "Save Successful". Saves are now the file
  `save.bin` in the game's folder. Save and load screens no longer freeze; Yes / No prompts take up and down.
- White haze in r205, invisible barrel pieces in r227.
- Flat stand-ins for far models (halos, smears, visible edges in r109, r227, r50d, r200) are gone.

Checked in PPSSPP only:

- The shake-off prompt named the wrong direction. Holes in the fog of r103. Blurred typewriter in the save screen.

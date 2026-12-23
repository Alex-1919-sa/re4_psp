# Known bugs

The single list of open defects. A line goes away only after a check on a real PSP. Causes and history: devlog.md.

## Picture

- r20b: part of a hedge / wall missing. r30c: the camera is inside a wall. r11c: camera. r212: edge of the jacket.
- PSP only: artifacts for one frame at a time, and now and then a freeze with garbage on the screen at a room's first scene (user, 2026-12-22). Fixed: 7 of 7 PSP runs without a freeze. The artifacts: to be confirmed by eye.
- PSP only: the picture stands and the sound goes on after a scene change (r100, 2026-12-22). Fixed (`ge_clear`); room jumps on the PSP ran clean. Watch for it in normal play.
- PSP only: spikes at Leon's elbows (2026-12-22). Fixed, clean in 8 of 8 PSP pictures; to be confirmed by eye.
- Save screen: a failed write (memory card full) shows the disc's placeholder "dammy" instead of an error text.
- Save screen: the typewriter does not move (user, 2026-12-22). Fixed in PPSSPP: `CardID::save` read the key count of the carriage's curve from the big-endian low byte, always 0 on the PSP, so the entry was not typed and the typing sounds never played. Check on the PSP.
- r328 grey water; r333 white spike; r105 white streak; r100 sky: no clouds (TexRender copy not made; the white corner patch is fixed); r308 overlay; r214 water texture; r404.
- A hole in Leon's nape.
- r10b (lake): the water was missing on the PSP (its bed showed as seams). Fixed in the code, seen right on a PSP-2000 2026-12-22 at one
  place; r214 and other water not checked.
- r117: rain that the PS2 does not have. r100: outlines around trees, the light pool in front of the house. r224: lava does not glow.
- r208: textures flicker. r102 well: the rock is blurry. Enemies' textures are half the PS2's size.
- Movies look coarse. avconv.py encodes them better now (convert the movies again); the new files have not run on a PSP yet.
- Character shape shadows: on since 2026-12-22 (PSP: +0.7 ms village, +0.8 ms tower r227). Faint on dark ground.
  In r100's blinds scene the shadow needs a near-horizontal light that the PS2 disc does not have.
  Scenery sun shadows: GE prototype in r100 behind sunshadow.txt (2026-12-21, PSP: visible, +5.5 ms CPU / +4.4 ms GE:
  too slow for default). Sun per room and the ME move still open. The PS2 disc has no shadow light for them.
- Lit scenery may be 2x too bright like the characters were (GE colour doubling; characters fixed 2026-12-21).
  Pop-in: trees appeared at the 18 m cut; r100 draws to 30 m now (2026-12-20, PSP checked).
- r51e: a white steel tower.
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
- r514 at x 46018 z -49845: 11 fps, the GPU needs 67 ms (2026-12-23; the 12-22 release is the same). r51e: 19 ms GPU, 27 to 29 fps.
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
- "Not enough memory" when started from the PSP's menu: fixed in the code and tested on the PSP with that amount of memory held back;
  needs newly converted data and a check with a real start from the menu.
- About 1 MB of the PSP's memory is free in the worst rooms (r101, r201, r227, r31c) with the old data; to measure again with the new.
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
- "In the village the floor disappears at some points", "graphic issues on fog and windows" (user report 2026-12-22, version unknown):
  not seen in the current build in PPSSPP (63 points of r101, 29 of r100). Ask for the version, the room and a position.
- r100, officers in the ravine (movie r100s30): no sound, then a crash when the scene ends (user report 2026-12-23, version unknown). Not
  reproduced by a room jump on the PSP. The C heap is larger now (16 MB). Ask for `log.txt`.
- One undrawn display list of 2,048 bytes (key f77c3bc3), source file unknown.

## Fixed 2026-12-22

- The jet-ski ride at the end (r333): Leon fell out of the world because the converter left out the course. Checked on a PSP: he rides; the
  whole course to the end has not been ridden. An existing disc needs r333 converted again.
- "Discard all the items outside the case?" froze the inventory for good. Checked on a PSP: it answers and closes.
- Lamps and other lights on moving or placed objects hung on the wrong object (16 rooms). Checked by numbers in PPSSPP.
- Krauser's (em39) choice of the next position compared the wrong data. Not tested.
- Key items could not be used on doors and locks (user report, Hexagonal Emblem in r104): "Use" did nothing at any of the 49 places of
  the game that take an item. Checked on a PSP: the emblem opens the door to r107.
- Only the first window in a room could be smashed (user report): Ganados climbed through the others and Leon hopped over them. All
  breakable objects of a room shared one "broken" flag. Checked on a PSP: Leon smashes two windows of r101 one after the other.
- Items and treasures could not be examined (user report): the converter left out their models. Checked on a PSP with the pistol.
  Needs newly converted `ss/item` and `ss/cmn/itm*` files.
- Invisible ground in r100 (user report): no memory for a model's draw lists hid it until the next room. It is now built again.
- Save screen shows "dammy" and does not save (GitHub issue 1): no memory for the save file. It now has a second source of memory.
- Inventory, HUD, blood and dust drawn as coloured noise after a longer stay in one room (user reports after the release): a texture palette
  was read again every frame and the old copy kept, until the C heap was full. Checked on a PSP: the heap stays constant in r101.
- Garbled inventory and health dial, Ganados with only their hands, after a few minutes (GitHub issue 1): the C heap ran full and palette
  textures were drawn as DXT1. The draw caches are emptied now when that happens.
On the PSP: codec portraits have the video lines and soft faces; the look view shows the whole valley; pitchforks and other thin parts
keep their thickness.

PPSSPP only, watch for them on the PSP:

- The save / load screen had black bars above and below (the title and its options are checked on a PSP).
- Item pickup screen squashed; fade after the codec squashed.
- The boulder event failed at once. Flash grenades crashed the game.
- The look view's right-stick prompt cycled through the languages.
- Codec: banding of the backdrop, white rim at Hunnigan's headset.
- Options, Screen Adjust: SCREEN INFO switches the numbers on the screen.
- Warmer baked room colours (converter, `PS2_BAKE_WARM`). The warm tint on the model lights and on the whole screen is gone (2026-12-22).

## Fixed 2026-12-21, checked on the PSP

- Codec and menu Leon pale with dark eyes: the codec glow was added over the whole portrait (the PS2 limits it by a mask in the
  copy's alpha). Menu characters also needed the GE's 2x colour.
- Opening shot of r101: no fog and a black sky (the port's 18 m fog was off in stage-1 cutscenes).
- Options: Screen Adjust has a sharpness slider (0 soft, 10 filter off) instead of brightness; the widescreen row is now SCREEN INFO.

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

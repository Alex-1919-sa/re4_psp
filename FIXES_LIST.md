# RE4 PSP: list of fixes

- Compared with: `bruder-grimm/re4_psp`, commit `9e9ff66`
- Device: PSP-2000, 6.61 PRO firmware, 333 MHz
- Disc: PS2 USA
- Prepared with the help of Claude Code

**Status**

- **Confirmed**: seen working on the PSP-2000
- **To confirm**: compiled and running in the build on the PSP, but the result has not been confirmed in play yet

Causes marked *(probable)* fit the code and data but are not proven.

## 1. Graphics

| # | Problem | Cause | Fix | Files | Status |
|---|---|---|---|---|---|
| 1.1 | White outlines around leaves, twigs and fences (r100, r101, r106; in `docs/bugs.md`) | Half-transparent edge texels blend with the bright fog colour and also write depth | Higher alpha test limit for cut-out textures, detected from their texels. Soft black shadows and glows keep the old limit | `mesh_build.inl` | Confirmed |
| 1.2 | Walls, floors and objects flicker | Scenery layers lie almost at the same depth, too close for 16 bits | Depth level per model, from a table computed from the room data | `scroll.cpp`, `scr_depth.inc`, `trans.cpp`, `ge_state.inl` | Better, not fixed everywhere |
| 1.3 | Bright, bluish houses that flicker | `nr_draw_far` turned the colour material off after each model, so the next one lost its baked colours | State set again for each model | `mesh_draw.inl` | To confirm |
| 1.4 | Character shadows tremble or switch between shape and blob | The shadow map moved by parts of a texel; characters changed place between frames | Map snapped to whole texels, size in steps, characters keep their place | `shadow.cpp`, `character_shadows.inl` | Better, not fixed everywhere |
| 1.5 | r404: white lines flicker in the sky and sea | Two sky shells and two sea layers are too close at long distance | Back layers pushed further away | `scroll.cpp` | To confirm |
| 1.6 | Light glows visible through walls and characters | The depth buffer question (`GXPeekZ`) always answered "nothing there" | Real depth read back from the previous frame | `gx_transform.inl`, `frame.inl`, `renderer_state.inl` | To confirm |
| 1.7 | r403: the character turns blue near the sun | The sun's lens disc is as big as the screen and drawn over everything | The disc is not drawn; the warm sun sprites stay | `esp0e.cpp` | To confirm |
| 1.8 | Very close floors and walls: wrong vertical clipping | Guard band computed for a smaller scale than the letterbox view uses | Limit 14 changed to 11 | `guard_band_clipper.inl` | To confirm |
| 1.9 | Models that fail to load stay missing until the next room | One failure was remembered for the whole room | Tried again after 1, 2, 4 ... 64 s | `mesh_cache.inl`, `model_renderer.inl` | To confirm |
| 1.10 | A line between the panels of the main menu and examine backgrounds | Filtering at the texture edges | Half a texel inside, small overlap | `id_sys.cpp`, `examine.cpp` | To confirm |
| 1.11 | "A hole in Leon's nape" (in `docs/bugs.md`) | The hair strands are half transparent and also write depth. Grouping the triangles by bones and joining strips changed their order: 637 pairs that cover each other were drawn the wrong way round | New step at the end of the conversion: the hair is put back in the PS2 order, same triangles, same size | `port/tools/hairorder.py`, `ps2build.sh` | Confirmed |
| 1.12 | Menu and memory card pictures: pink and green stripes in the greys | DXT1 | The PS2's own 16 colours when the picture has them | `conv.py`, `ps2swap.py`, `ps2body.py` | To confirm |
| 1.13 | A thin line over the life meter | *(probable)* The HUD textures repeat, so the filter brings in the opposite edge of the plate | Pictures with uv inside 0..1 are clamped | `id_sys.cpp`, `gx_texture_objects.inl` | Confirmed |

## 2. Doors, stairs and loading

| # | Problem | Cause | Fix | Files | Status |
|---|---|---|---|---|---|
| 2.1 | The door blur is missing or runs upwards | The original feeds its own picture back every frame; on the GE each pass moved it a little | Each frame starts from one frozen copy, drawn in growing layers around the door | `filter09.cpp` | Confirmed |
| 2.2 | Some passages, mostly stairs, only go black | *(probable)* Another effect had taken the shared buffer | The blur has its own buffer | `filter09.cpp` | Confirmed |
| 2.3 | A black edge appears from the bottom during the blur | The copy included the game's black bars | Only the picture between the bars is copied | `filter09.cpp` | Confirmed |
| 2.4 | No door sounds | The PS2 keeps them in the room's sound bank, not in a door file | Read from the room's bank and its door table | `snd.cpp`, `game.cpp` | To confirm |
| 2.5 | No "Loading..." text, or only late | Not drawn; later only while the room itself was read | PS2-style text, bottom right, in every load: back to the menu, menu to game, doors, Continue, chapter end | `main.cpp`, `title.cpp`, `game.cpp`, `sce_com.cpp`, `main_sub.cpp` | Confirmed |

## 3. Assignment Ada

| # | Problem | Cause | Fix | Files | Status |
|---|---|---|---|---|---|
| 3.1 | The mode never starts ("BSS SIZE OVER") | The PS2 files `pl0b` / `pl0c` and `em46`..`em70` have no module (offset 0) | The code already in the program is found by its id | `read.cpp`, `rel.cpp` | Confirmed (starts and plays) |
| 3.2 | Flat grey sky, holes in the sky, light sea | The far limit cut the sky dome; its box was tested without the matrix scale (x100) | Large backdrops have no far limit; the box uses the scale; no haze on sky and sea | `model_culling.inl`, `ge_state.inl`, `mesh_draw.inl`, `gx_pixel_state.inl` | Confirmed in the first place we saw; other parts of the mode still open |
| 3.3 | Ada without weapon in the inventory screen | PS2 weapon files hold three right hands, so the poses have other indices | PS2 indices | `ss_model.cpp` | To confirm |

## 4. The Mercenaries

| # | Problem | Cause | Fix | Files | Status |
|---|---|---|---|---|---|
| 4.1 | r404: black screen, enemies without heads | `r404_initEmSet` read the player's angle from the GameCube compiler's stack layout; here it could be NaN | The angle is read from its own table | `r404.cpp` | Confirmed (room runs, no NaN in the log) |
| 4.2 | Krauser: "not a model" | Archive indices of `pl0a` differ on the PS2 | PS2 indices | `pl_klauser.cpp`, `ss_model.cpp` | Confirmed (mode starts) |
| 4.3 | Krauser's bow always shows zero arrows in the weapon menu | The bow is never "loaded" | Shows the loose arrows, like the HUD | `ss_pzzl.cpp` | To confirm |
| 4.4 | No music after a continue | A stream that had faded out kept its slot | Slot freed, music started again | `snd.cpp` | To confirm |
| 4.5 | r402: the Garradors do not come out | The limit was 6 enemies alive | Raised to 10 (the PS2 allows 8) | `r402.cpp` | To confirm |
| 4.6 | Time bonus message shows a currency sign; hourglass sounds are wrong | GameCube behaviour | As in the PS2 program | `sce_at.cpp` | To confirm |
| 4.7 | r403: hourglass icon and light column red or orange | The colour control reached the sprites only, not the effect models, and the column took the evening light of the room | Colour applied to both, room tint removed | `esp_sub.cpp`, `eff_sys.cpp`, `trans_lit.cpp` | Confirmed |
| 4.8 | Krauser is silent when he strikes with the mutated arm | The PS2 shout was missing | Added | `pl_klauser.cpp` | Confirmed |
| 4.9 | No music in the four levels | The stream table of the disc stops at 62; the PS2 themes are 63 to 66 | Table extended | `ps2bgm.py` | To confirm |

## 5. Enemies

| # | Problem | Cause | Fix | Files | Status |
|---|---|---|---|---|---|
| 5.1 | Over 12 m away, Ganados run on the spot at ledges and never jump down | They are updated every second frame, so they never counted as blocked | The two frames are judged together | `em10.cpp` | Confirmed |
| 5.2 | Always the same enemy voice | The converter leaves the random tables empty | Groups built from the sound bank itself, as the PS2 does | `snd.cpp` | To confirm |
| 5.3 | r404: silent chainsaw | PS2 sounds for walking and swinging were missing | Added | `em10.cpp` | To confirm |

## 6. Menus, files and movies

| # | Problem | Cause | Fix | Files | Status |
|---|---|---|---|---|---|
| 6.1 | Files and Playing Manual always show the first picture | New data was copied without telling the texture cache | The written range is reported | `dvd.cpp`, `ss_file.cpp` | Confirmed |
| 6.2 | Load, Options and START screens not full screen | Title drawn with the game's black bars | Full-screen title band | `title.cpp`, `main.cpp`, `card.cpp` | Confirmed |
| 6.3 | The "Resident Evil 4" voice in the title is cut | The game did not wait for its end | It waits | `title.cpp` | Confirmed |
| 6.4 | Unlocked extras not seen by the title | The skipped memory card check also skipped the system file | The file is read quietly at start | `card.cpp`, `card.c` | To confirm |
| 6.5 | Menu movie with black bars after play | Scissor and bars left by the game | Whole screen for full-screen movies | `gx_transform.inl`, `main.cpp`, `mov.c` | To confirm |
| 6.6 | r101 bell movie: no picture, no sound | No memory: the C heap was full of cached models | Cache dropped, then the movie starts | `mov.c` | To confirm |
| 6.7 | Merchant marker always in the middle of the map | The PS2 file has 8 markers, the code hid 7 | All 8 handled | `ss_map.cpp` | To confirm |
| 6.8 | Kill counter: the fourth digit never stops | Units `0x1B` / `0x1C` were never set | Set | `option.cpp` | To confirm |
| 6.9 | Short button presses lost; D-pad weak | The pad is read only 20 to 30 times a second | All samples since the last read are joined; D-pad works in menus | `io.c`, `pad.cpp`, `cam_ctrl.cpp` | To confirm |
| 6.10 | Options opened from the main menu: no explanation line | The message layout was only set by the boot card check, which this port skips | `cMes.setLayout(0, 0)` before `OptScrn.init(1)` | `title.cpp` | Confirmed |
| 6.11 | Main menu and EXTRAS: entries too close to the title | Layout | Moved lower | `title.cpp` | Confirmed |
| 6.12 | The main menu flashes for a moment when you leave an extra mode | Drawn once before the fade | Skipped | `title.cpp` | To confirm |
| 6.13 | Merchant: "Tune Up" is missing from the menu | A plate the PS2 shows only in Separate Ways covers it | Hidden outside Separate Ways; there the cursor stops before it, as on the PS2 | `ss_shop.cpp` | Confirmed |
| 6.14 | Grey screen between play and movies | `SYS_SCREEN_STOP` (keep the last picture) had no effect: frames without a scene were shown | The last picture stays, for 10 s at most | `main_sub.cpp`, `event.cpp`, `present.inl`, `frame.inl`, `screenshot.inl`, `io.c`, `mov.c` | Confirmed |
| 6.15 | Skipping the r317 scene: the rest of it has no movie | `r317s03c` was not in the list of movies to convert | Added | `ps2iso.py` | To confirm |
| 6.16 | Yes / No questions and Continue: the d-pad does nothing, a diagonal push of the stick can undo the choice | The d-pad was passed on only in menus; the two directions of a diagonal arrive one after the other | The d-pad works there too; the second direction is ignored | `mes.cpp`, `io.c`, `compat.cpp` | Confirmed |
| 6.17 | A movie with a button prompt (r104: dodge the axe): the buttons and their word ("Dodge") are not visible, but they work | The movie is drawn after the HUD units and covers them | HUD units and the message queue drawn again over the movie while a prompt is active | `main.cpp` | To confirm |

## 7. Stability and memory

| # | Problem | Cause | Fix | Files | Status |
|---|---|---|---|---|---|
| 7.1 | "Not enough memory" on 6.61 PRO (about 51.8 MB free) | Less user memory than with ARK-4 | Sound and core archives placed in the firmware's partition 11, tested before use, with a fallback. **May no longer be needed after your memory savings** | `os.c`, `stub_main.c`, `p11mem` | Confirmed |
| 7.2 | r104: grey or black screen after the merchant's movie | *(probable)* A GE interrupt lost while the ME changes hands | Detected and raised again | `me_worker.cpp`, `ge_command_list.inl` | To confirm |
| 7.3 | Main game: the game hangs when you play as Ashley | GameCube archive slots gave a texture as a model | PS2 slots | `pl_ashley.cpp`, `ss_model.cpp` | To confirm |
| 7.4 | A NaN position or camera leaves a black screen | Not caught | Last good value restored and written to the log | `player.cpp`, `camera.cpp` | To confirm |
| 7.5 | A good `save.bin` could be overwritten if it was not read at start | Heap full while reading | Read at start; never written over if unread | `card.c` | To confirm |
| 7.6 | The PSP sometimes stands still after HOME, Exit | *(probable)* The exit callback stopped the ME worker in the middle of a frame, while the firmware still believed that its own ME program was running | The game and the worker stop first; then a kernel helper holds the ME in reset, puts the firmware's `SceMeRpc` handler back and clears its "running" variable. The ME is not started again | `me.c`, `mefw.c`, `psp_main.c` | Confirmed |

## 8. Larger work: take it only if you want it

- **Separate Ways**: all five chapters (rooms r500 to r51f), written from the PS2 program with this project's own structures. Ada's purple dress and her weapons (Blacktail, shotgun, Chicago, crossbow), her knife, jumping kick and grappling hook, enemies, maps, movies, movie browser, chapter pages, rewards. It has its own save file, `save_sw.bin`. In EXTRAS, next to Assignment Ada and The Mercenaries. Confirmed: it starts and plays, the knife, the black screen between movie and chapter page. **Not every room was played through.** Files: `decomp/src/st5`, `em3f`, `em42` to `em44`, `em4e`, `wep48`, `wep49`, `wep50`, `wep54`, `obj41.cpp`, `eye_of_ada.cpp`.
- **Difficulty at New Game**: Professional, Normal or Easy right away. On Professional, Leon wears the police uniform. Confirmed.
- **Real-time clock** (optional, switch file `tempo.txt` containing `1`): below 30 fps the game keeps its real speed and skips drawn frames.
- **Endless enemies in The Mercenaries**: a gameplay change, not a bug fix.
- **Italian subtitles** for movies and radio calls: the USA disc has no English text for them, but it has the Italian one.
- **Draw distance 30 m** instead of 18 m in the village.

## 9. Still open

- Flickering and shadow problems in various places
- Assignment Ada: the sky in other parts of the mode
- The hair of Ada and Ashley also has triangles out of order after the conversion; not looked at on the PSP

## 10. Building it

- `./build.sh` as before. The program and the data belong together: Separate Ways needs `ada_*.dat`, more music, more movies and the st5 textures, all made by the converters in this copy.
- `p11mem.prx` must be next to `EBOOT.PBP`; `package.sh` copies it.
- `CHANGES` in `dataver.py` has lines for the new data, but `dataver.sum` is **not sealed** yet: `release.sh` will ask for it.
- Checked on 2026-12-23: a clean build of this copy gives the same `re4.prx` as the one on our PSP (only the build time differs). A complete conversion with these converters (movies not converted again) was compared with the data on the PSP: 2,269 files, none missing. The differences are explained: 88 small meshes of the Separate Ways rooms are right here and were wrong in our older data, and the archives `em3f`, `em42` to `em44`, `em4e`, `wep48`, `wep49`, `wep50`, `wep54` now get a module header like the others. **This new data itself has not been played on a PSP yet.**

## Notes

- No game data is included: only code, one table of small depth levels computed from the disc (`scr_depth.inc`, 1.2) and one glow texture made by a script (`kr_glow.h`).
- Each topic can also be sent as its own pull request.

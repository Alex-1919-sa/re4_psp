# Target and acceptance — 2026-11-14

The user's current instructions supersede historical architecture rules, cuts and plans.

Deliver a native PSP game, playable from start to finish without graphical defects, sustaining locked
30 fps on real PSP hardware. Any game code, renderer, data layout or project structure may be rewritten
when that advances this outcome. Historical implementation choices and intentional cuts are not exemptions.

The runtime graphics pipeline must consume PSP-native assets end to end, with conversion done offline.
No GX command streams, GX-shaped GPU data or GX emulation in the shipped graphics pipeline. Relocating
native asset addresses and submitting native GE commands are ordinary loading/rendering operations;
repacking, decoding or translating legacy GPU assets at runtime is not the intended architecture.

Use PSP hardware features where feasible: native lighting (up to four lights), shadows and native filter
passes are in scope. For a feature that cannot be implemented, record the specific hardware limitation,
the evidence and the visible consequence for the user. Existing omissions are outstanding work, not
accepted completion criteria.

Release builds must run with audio enabled. Validate new Media Engine work
alongside the sound and music paths using the existing ME ownership
mechanism. Use audio-off profiler builds only for hotspot attribution.

## Completion evidence

- Real-device frame intervals, vblank cadence and sustained frame-time distributions, including fights,
  camera movement, room transitions and stressful rooms. Emulator FPS does not establish performance.
- A complete progression checklist from a new game to the ending, including required menus, inventory,
  saves/load, deaths/retries, bosses, triggers and disc/stage transitions.
- Visual regression coverage against references across representative rooms/materials/characters,
  plus lighting, shadows, transparency, effects, HUD, menus and filters. No blanket exemption for old cuts (STATE.md section 6).
- Memory/resource ownership across loads, room changes, long play sessions, restart and exit.
- A reproducible normal PSP launch/package with native assets and required helper modules.

## Known starting gap

The matched PSP combat benchmark saved 4.20 ms/frame of logged CPU
against its pinned control. Mean swap intervals across its three
combat windows were 55.11–73.39 ms. The profiler-free full route
improved by 3.81 ms in mean swap time.

The existing build is an incomplete world-model renderer with many missing systems. Frozen village
measurements remain approximately 23–24 fps, not locked 30. The runtime still derives lookups from GX
model bytes and carries legacy texture metadata. Eliminating this dependency is an architectural task,
not a filename rename. docs/performance.md contains experiment provenance; its older ranked tasks
and cuts must be interpreted under this target.

---
name: re4-contact-sheet
description: Build contact sheets of RE4 PSP port screenshots with build/bin/tile (labelled, cropped grid, port vs Dolphin side by side) or build/bin/sheet (quick grid of a multishot dir), and the suite.py report sheet. Use when comparing many frames, port vs Dolphin pairs.
---

# Contact sheets

No subagents in this repo: view a sheet yourself only when numbers cannot answer, and keep it small (few columns, cropped).
Both helpers are Swift, built by `port/tools/setup.sh` into `build/bin/` (rebuilt when the .swift is newer).

## tile: labelled, cropped, free-form (`port/tools/mac/tile.swift`)

```bash
build/bin/tile OUT.jpg COLS CELLW "path|label|l,t,r,b" ...
```

- `COLS` cells per row; `CELLW` cell width in px; cell height = CELLW * 272/480 (16:9) + 40 px label bar.
- Item = `path|label|box`. `label` optional, `\n` = second line. `box` optional = crop as fractions of the image
  (left, top, right, bottom, 0..1, top-down); default `0,0,1,1`. Image is fitted into the cell, aspect kept.
- Missing file prints "missing" in the cell (does not fail).
- Crops used by suite.py: PPSSPP window `0,0.061,1,0.967` (title bar + letterbox off); Dolphin 1678x1300 window
  `0.018,0.181,0.9565,0.862` (override with env `DOL_CROP`).
- Pairs, one per row: `tile OUT.jpg 2 900 dolphin.png|ref|$DOL port.png|port|$PSP ...` (Dolphin left, PSP right).

## sheet: quick grid of a multishot run (`port/tools/mac/sheet.swift`)

```bash
port/tools/multishot.sh NAME TOTAL_S FIRST_S EVERY_S
build/bin/sheet build/run/NAME OUT.jpg [COLS=3]
```

Takes `DIR/s*.png`, crops PPSSPP chrome (fixed 14%..81% band), writes the file name on each tile. 480 px cells.

## suite.py: automatic sheets (`port/tools/suite.py`)

`python3 port/tools/suite.py run [--set smoke|rooms|full] [SCENE...]` writes per scene `strip.jpg` (4 cols, 480 px,
shot names) and `build/suite/latest/contact_sheet.jpg` (Dolphin ref left | last PPSSPP shot right, label = verdict,
avg/min fps, k tris). `suite.py sheet [DIR]` rebuilds report + sheet of a finished run without rerunning.
Dolphin refs: `suite.py refs` (see skill `re4-run-ppsspp`).

## Tips

- Write sheets to a new file name each time (Read caches by path). Sheets are jpg: PNG shots are ~4.5 MB each, disk is tight.
- Wide sheets lose detail: for a glitch use fewer columns / bigger `CELLW`, or crop the region with `box`.

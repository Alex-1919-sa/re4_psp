---
name: re4-psp-release
description: Run the RE4 port on the real PSP - autonomous psplink runs with port/tools/device (snapshot, log, cpusamp profile, A/B), and for memory-stick releases the hardware checks, package with checksums and numbered device-test instructions; hardware checks (memory, open files, log, exit), the memory-stick package with checksums, and the numbered device-test instructions the user requires; then read the returned log.txt. Use whenever a build should go to the user's PSP or the user brings back a device log.
---

# Device run

The user's console is a PSP-2000 with ARK custom firmware. A device run costs the user 12+ minutes, so batch changes
and verify everything possible in PPSSPP first. Load the global `psp-developer` skill for the hardware rules.

## 0. Autonomous device runs (psplink, since 2026-11-12; the normal way to get device numbers)

The PSP stays on USB running psplink; `usbhostfs_pc` serves `build/` as `host0:`. No user action needed.

1. Build and link (`build.py`, `link.py`); check it in PPSSPP first (no crash, `nr:` line sane).
2. `port/tools/device/snap.sh N` copies the link output to `build/link/dev_N` (prx, stub, elf for symbols, EBOOT) with
   the pad script and disc links from `build/run/snap_tpl` (input.txt = `port/tools/device/input_village.txt`: village
   with enemies; disc -> `build/disc_snd`). Pick the next free N (`ls -d build/link/dev_*`).
3. Optional switch files go into `build/link/dev_N/` (it is the game folder there, `glue_root`): e.g. `gebusy.txt`
   (GE busy timer: GE starts at the frame end, so the wait is its busy time).
4. Run in the background (~10-12 min): `SAMP0=2640 SAMP1=3240 port/tools/device/devrun.sh build/link/dev_N >
   build/run/dev_N.out 2>&1`. It resets psplink, starts the stub, waits for frame SAMP0, loads `build/cpusamp.prx`
   (PC sampler, source in `port/devtest/cpusamp`), waits for SAMP1, copies the log to `build/run/dev_N.log`, resets.
   `dev_N.out` ends with the cpusamp top list (symbols from `dev_N/re4.elf`; keep the elf with the prx).
5. Read: `grep -aE "^prof \(|gx: frame|osd:|^nr:" build/run/dev_N.log` around frames 2640-3240. `osd:` = fps, triangles,
   CPU ms, GE wait ms. `prof (0.1 ms/frame)`: RENDER SETUP, `ge wait`. Compare only same script, same frames.
7. A/B: two snapshots run one after another, plus the control again if the difference is small. In-run variant cycling
   (a switch file that changes behaviour every 120 frames) gave contradictory numbers on 2026-11-13: use 600-frame
   windows, a still camera, each variant twice.

Delete dev_N folders of probe builds afterwards (19 MB each); keep the logs.

**Screenshot from the PSP** (works while the game runs under psplink, 2026-11-19):
`~/pspdev/bin/pspsh -n -e "scrshot host0:/run/psp_NAME.bmp"` writes the displayed frame (480x272 BMP) to `build/run/`.
Convert and drop the BMP: `sips -s format jpeg build/run/psp_NAME.bmp --out build/run/psp_NAME.jpg && rm build/run/psp_NAME.bmp`.
Needs `usbhostfs_pc` running (`cd build && ~/pspdev/bin/usbhostfs_pc .`). The shot stalls the game for about a second: take it
outside the measured frame window (e.g. before SAMP0), or that window's fps is wrong. Wait for a frame with
`grep -aq "gx: frame 2400" build/link/dev_N/log.txt` first.

## 1. Hardware checks in PPSSPP before packaging

- **Memory:** the `mem:` line's partition free value minus ~5 MB is roughly the device figure. Keep ≥ 2 MB on the
  device: about 7 MB or more in PPSSPP in the busiest room. The EBOOT image must stay well under ~45 MB
  (`~/pspdev/bin/psp-size build/link/re4.elf`).
- **Files:** `files N opens, R retries` in the `mem:` line. Retries must be 0. Opens cost 17–34 ms each on a memory
  stick.
- **Stubs:** `build/stubbed.txt` must not contain anything the device path needs (`pspDebugScreen*`, power,
  volatile memory calls).
- **Error screen:** rename `re4.gcm` in the PPSSPP folder once. You should see the "RE4 PSP stopped" screen.
- **Debug files:** no `input.txt` / `gxdbg.txt` in the package.

## 2. Package

```bash
python3 port/tools/build.py -j 10 && python3 port/tools/link.py
port/tools/package.sh        # build/psp/PSP/GAME/RE4PSP (EBOOT + README + disc/ as APFS clones) + build/psp/files.sha1
```

The memory-stick package boots from the converted assets in `disc/`. The packager generates the asset index and native module headers. Disc images are used by existing development snapshots.

## 3. Instructions to the user: always a numbered list

Write `build/psp/DEVICE_TEST.md` from `DEVICE_TEST_TEMPLATE.md` (next to this file). Fill in the EBOOT SHA-1 and file
count printed by package.sh, what this build changes, the steps to take, the known issues, and what success looks
like. Put the same steps in your chat reply.

The required parts:

1. Copy: stick space (2.6 GB), the folder, the disc image as `re4.gcm`, `shasum -c` against `files.sha1` and a hash
   of the gcm, safe eject.
2. Run: exact buttons, how long, what not to do (sleep mode), how to leave (HOME → Exit; if frozen, wait 30 s, then
   power off).
3. Bring back: `log.txt` (+ `log_prev.txt` after a restart), photos of error screens, timings asked for.
4. Success by eye, and what the log must contain.

## 4. Reading the device log

- **Line 1:** `re4: PSP port starting, build …, folder …, N KB free (largest …), clock 333 MHz`. If free is under
  ~25 000 KB, the 64 MB mode was not granted.
- **`ARAM: volatile memory lock 0 …; power lock 0`:** both should be 0 on the device. PPSSPP returns 8002013a for the
  power lock.
- **`gx: frame … fps`:** real fps, by room.
- **`mem:` lines:** heap and partition headroom, file opens and retries.
- **`prof` lines:** this is where CPU time per phase is real; GE time shows as `ge wait`.
- **The last lines before a freeze:** the log flushes every 2 s while lines arrive, and every 8 s otherwise.

Write the numbers into README.md's state section with the build hash. "Fixed" is a statement about a device run with
a build number, not about a change.


## Current session addendum (2026-11-14)

Current target is locked 30 fps, not 60. Read docs/performance.md before running. Snapshots read build/disc_snd. The boot stub loads edram4.prx (4 MB eDRAM) from the game folder itself; snap.sh copies build/edram4.prx. Choose unused snapshot IDs: snap.sh removes existing destinations. Never edit devrun.sh while a run is active. Match profiler and snapshot controls for A/B; window averages alone do not establish a 30 fps lock.

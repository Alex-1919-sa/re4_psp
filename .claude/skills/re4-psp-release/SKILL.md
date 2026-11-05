---
name: re4-psp-release
description: Prepare and request a real-PSP test run of the RE4 port - hardware checks (memory, open files, log, exit), the memory-stick package with checksums, and the numbered device-test instructions the user requires; then read the returned log.txt. Use whenever a build should go to the user's PSP or the user brings back a device log.
---

# Device run

The user's console is a PSP-2000 with ARK custom firmware. A device run costs the user 12+ minutes, so batch changes
and verify everything possible in PPSSPP first. Load the global `psp-developer` skill for the hardware rules.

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

The disc image is never packaged. The user copies their own `disc1.gcm` as `re4.gcm`.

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

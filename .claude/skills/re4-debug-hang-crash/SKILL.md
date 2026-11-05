---
name: re4-debug-hang-crash
description: Debug hangs, deadlocks, crashes and stuck screens in the RE4 PSP port with PPSSPP's debugger (port/tools/ppdbg.py thread dumps, write watchpoints, PC sampling), the IR core, the lock stall log, and the gxdbg stress toggles for races. Use when the game freezes, loops on one screen, crashes, or a load never finishes.
---

# Hangs and crashes

## First look

1. Read the end of the game log (`grep -a "stdout: " build/run/NAME.log | sed 's/.*stdout: //' | tail -60`).
2. Read the patterns:
   - `HALT D:/Bio4/Prog/main.cpp(548)` = the game's own hang detector: no frame presented for 3600 vsyncs. Something
     blocks the main loop.
   - `lock: held by thread T depth D, taken at …` = the vblank thread waited more than a second for the big lock
     (`os.c glue_lock_vi`). The return addresses say who holds it.
   - `re4 FATAL: …` = `glue_fatal` (the message is also on screen).
   - Repeating lines with no progress (a stream request every frame, `codec op … seq 0/0`) = the game waits on
     something a stub never delivers.
3. Is the screen static while fps stays at 30? Then it is a game-state wait (a codec, a stream, an event), not a
   deadlock. Add a temporary `// PSP port: test log` in the state machine (prep.py) and log its state every 60 frames.

## Thread dump and sampling (ppdbg.py)

Run it outside the sandbox: PPSSPP must open its debugger port.

```bash
python3 port/tools/ppdbg.py --seconds 60                  # run, pause at 60 s, every thread with PC + symbolised backtrace
python3 port/tools/ppdbg.py --seconds 60 --regs           # plus registers of running / ready threads
python3 port/tools/ppdbg.py --seconds 60 --samples 5      # running threads' backtraces 5 times, 1 s apart
python3 port/tools/ppdbg.py --seconds 30 --profile 200    # PC sampling: where the time goes
python3 port/tools/ppdbg.py --seconds 30 --watch 0x0A123456:4 --wait 120   # stop at the first write to an address
python3 port/tools/ppdbg.py --seconds 30 --dump 0x0A000000:0x1000:build/run/mem.bin
```

Symbols come from `build/link/re4.elf`. ppdbg switches the remote debugger on in PPSSPP's ini for the run and
restores the ini afterwards (the ini has a BOM).

## Crashes

- `CORE=2 port/tools/run.sh -l 90 NAME` runs PPSSPP's IR interpreter. It reports `Alignment` / bad accesses with a PC
  instead of the macOS JIT dying. Map the PC with
  `~/pspdev/bin/psp-addr2line -f -C -e build/link/re4.elf 0xPC`.
- Typical causes:
  - unaligned u16/u32 loads (the GameCube allowed them);
  - a big-endian file read as little-endian ("NOT CONVERTED");
  - a pointer sign test;
  - a fixed buffer too small for converted data.

## Races (they show up per build in PPSSPP)

PPSSPP is near-deterministic, so a race may show up in one build and not the next. Reproduce with `gxdbg.txt`:

| Value | Effect |
|---|---|
| `1000` | random delays / yields at thread hand-offs |
| `2000` | slow disc reads (0–30 ms) |
| `4000` | slow file opens (0–50 ms) |

Bits 16–23 are the seed: `0x011000` = stress with seed 1. Loop over several seeds and plain runs, and count hangs
(load to `gx: player at`).

## The lock model (port/glue/os.c, thread.c)

- `OSDisableInterrupts` is a recursive LwMutex (the "big lock").
- The GameCube runs a resumed or woken higher-priority thread until it blocks. The glue imitates that:
  `glue_itask_wait` in OSResumeThread / OSWakeupThread, with the lock fully released.
- `glue_lock_release_all` and `glue_lock_restore` must only act for the owner; that check fixed the load hang.
- OSSuspendThread on a thread that waits for the lock marks it pending, and the thread stops itself in
  `glue_suspend_point`.
- Any change here: run 10+ stressed loads and a few plain ones before calling it fixed.

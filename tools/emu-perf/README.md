# Emulator benchmark tools

The tools behind docs/EMULATOR-PERF.md and its detailed write-ups
(PCSX4ALL-PERF.md, KERNEL-PERF.md, FBA-NEOGEO-ROM-CACHE.md). They build an
emulator, copy it to an X7 Game console over USB, time it there, and keep
the results on the PC. Nothing here is part of the X7 image.

What you need:

- An X7 Game console connected over USB, with the debug shell
  (PERF-HARNESS.md). The PC side uses `tools/perf/x7perf.py` for the
  shell and file copies, so it needs Python 3.8+ and pyserial.
- An X7 Game Buildroot build, for its cross toolchain (`BR_OUT`, the
  build's output folder).
- The emulator's source: X7-Game/PCSX4ALL (branch `x7` with X7's
  `br2-external/package/pcsx4all/` patches), X7-Game/PCSX-ReMIPSed or
  X7-Game/fbalpha2012_neogeo.
- `qemu-user-static` for the tests that run under qemu.

Your own games, save states and BIOS stay on the console's card. Nothing
here contains any.

## The pieces

| File | What it does |
|---|---|
| `build.sh` | builds PCSX4ALL with X7's flags (`Makefile.r36sx`, `-O3`) and keeps it in `$X7PCSX_OUT/builds/<hash>/` |
| `build-rearmed.sh` | builds PCSX-ReARMed or PCSX-ReMIPSed (`DYNAREC=mipsrec GPU_UNAI_MIPS74K=1 CD_READAHEAD_DEFAULT=0` for ReMIPSed as X7 builds it) |
| `build-fba.sh` | builds the FB Alpha 2012 Neo Geo core the way X7's package does, with the runner |
| `mk-lr-build.sh` | puts the runner and a libretro core into a build folder `x7pcsx.py` can use |
| `x7pcsx.py` | the PC side: `push`, `bench`, `suite` (the scenes in `scenes.json`), `compare`, `sweep` (every game from boot), `script`, `run` |
| `device/x7pcsx-bench` | the console side, copied over on every run: runs a benchmark with the frontend paused, a scratch copy of `pcsx4all.cfg` and empty memory cards, and a watchdog |
| `scenes.json` | the test scenes: the developer's own save states and ROM paths. Write your own |
| `inputs/_generic.txt` | the blind button script that plays most games from boot (PCSX4ALL-PERF.md, section 1.1) |
| `cmpsweep.py` | compares two sweeps game by game |
| `annotate.py` | per-instruction sample counts for one function of a profile |
| `lrbench/x7lr.c` | a headless runner for libretro cores with PCSX4ALL bench mode's settings and output, so the same scripts time both |
| `lrbench/fsmeter.c` | a pass-through libretro core and an ALSA wrapper that count frame skip and sound underruns in a real-time RetroArch run, and ALSA underruns of a program like PCSX4ALL (`FSM_ALSA_REPORT=1`) |
| `lrbench/cputest/`, `cpucheck.py` | a PS-X EXE that checks the CPU emulation (about 6000 results, including the cases fixed by patches 0028 and 0031) against a reference RAM dump |
| `lrbench/gputest/` | the same for the GPU: every rectangle kind with texture windows, mask bits and drawing into texture pages |
| `lrbench/gtetest/`, `cspacetest/`, `line15test/` | the GTE fast path, the frame conversion and PCSX4ALL's line output checked against plain C, under qemu |
| `lrbench/jrbench/`, `cspacetest/pfbench.c` | timing small code choices on the console (indirect jumps, prefetch distances) |
| `lrbench/x7-like.opts` | ReARMed core options that match X7's PCSX4ALL settings, for like-for-like comparisons |

## Settings

| Variable | For |
|---|---|
| `BR_OUT` | every build script: X7 Game's Buildroot output folder |
| `SRC` | `build.sh`, `build-rearmed.sh`, `build-fba.sh`: the emulator's checkout. `line15test`: PCSX4ALL's `src/port/r36sx` |
| `REARMED_SRC` | `gtetest`, `cspacetest`: a PCSX-ReMIPSed checkout |
| `LIBRETRO_INC` | `build-fba.sh`, `mk-lr-build.sh`, `fsmeter.c`: a `libretro-common/include` folder (PCSX-ReMIPSed has one in `deps/`) |
| `X7PCSX_OUT` | where builds and results go (default: `out/` here) |
| `X7PERF_PORT` | the console's serial port, when `--port` isn't given |

## A session

```sh
export BR_OUT=$HOME/x7game/output SRC=$HOME/PCSX4ALL
bash tools/emu-perf/build.sh                  # prints BUILD <hash>
python3 tools/emu-perf/x7pcsx.py --port /dev/ttyACM0 suite --label base
# ... change the emulator ...
bash tools/emu-perf/build.sh
python3 tools/emu-perf/x7pcsx.py --port /dev/ttyACM0 suite --label mychange
python3 tools/emu-perf/x7pcsx.py compare base mychange
```

Keep a change only when the RAM and VRAM hashes are the same in every
scene and every run is faster than every run of the build before. Each
run of a build varies by 0.1-0.5%. Use the same charger state for both
builds (HARDWARE.md, USB).

Settings for one run: `--env NAME=VALUE` passes a setting to the emulator
(the `X7_BENCH_*` variables in `src/port/r36sx/x7_bench.c`), and
`--env CFG:Key=Value` sets a line of the scratch `pcsx4all.cfg`.

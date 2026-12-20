# Emulator speed on the R36SX: what X7 Game changed, for other CFWs

For CFW developers, and their agents, who want to take X7 Game's emulator
speed-ups into their own firmware. Everything here was measured on an
R36SX: a MIPS 74Kc at 900 MHz (one core, DSP ASE rev 2, 32-entry TLB, no
3D GPU), 128 MB of RAM with about 116 MB for Linux. Each item says what it
does, what it gained, where the code is and what to watch out for. The
detailed write-ups have every measurement and how to check a port.

| Change | Gain | Code | Details |
|---|---|---|---|
| PCSX4ALL: renderer, dynarec and output (patches 0010-0035) | +14% to +26% in 3D scenes; +50% and +63% in Tekken 3 and Bloody Roar II from half-line mode and the later renderer changes; +9.8% in Street Fighter Alpha 3 | `br2-external/package/pcsx4all/0010-*.patch` to `0035-*.patch` | PCSX4ALL-PERF.md |
| Kernel: 16 KB pages | PCSX4ALL +2.4% to +6.3%; RetroArch cores +1.8% to +15% (Neo Geo +15%, picodrive +12-14%, gpsp +10%, Yoshi's Island +12%) | `linux-x7.fragment`, X7Game `ad37164` | KERNEL-PERF.md |
| FB Alpha 2012 Neo Geo: ROM cache | The 80 MB games (KOF '98 to 2003, Garou, Metal Slug 3-5, SNK vs. Capcom) run in 128 MB; without it they are killed for lack of memory | [X7-Game/fbalpha2012_neogeo](https://github.com/X7-Game/fbalpha2012_neogeo), branch `x7`, `e5a3800` | FBA-NEOGEO-ROM-CACHE.md |
| PCSX-ReMIPSed: PCSX4ALL's MIPS recompiler in PCSX-ReARMed | Within 2-4% of PCSX4ALL on screen, with RetroArch's save states, rewind and achievements | [X7-Game/PCSX-ReMIPSed](https://github.com/X7-Game/PCSX-ReMIPSed), `master`, `063378cd` | PCSX4ALL-PERF.md, section 9 |

Licences differ. PCSX4ALL is GPL-2.0. FB Alpha 2012 has its own
non-commercial licence (changes published, the licence shipped with the
core, no donations), so don't mix it into GPL code. PCSX-ReMIPSed's README
says how its files are licensed.

## How every change was judged

PCSX4ALL got a benchmark mode (patch 0011, `src/port/r36sx/x7_bench.c`,
off unless `X7_BENCH_FRAMES` is set). It loads a save state, times N
frames with no frame limit, reads the CPU's performance counters, and
prints hashes of the emulated RAM and VRAM. A change was kept only if:

- the RAM and VRAM hashes stayed identical in every test scene (the game
  saw no difference), and
- every run of it beat every run of the build before it.

The changes that alter the picture on purpose (half-line mode) were
judged by screenshots instead. To check a port on another device, run the
same save states in bench mode before and after and compare the hashes.
Bench mode can also play a game from boot with scripted buttons and save
screenshots (PCSX4ALL-PERF.md, section 1.1). The PC side, the libretro
runner, the CPU and GPU test programs and the sound counter are in
`tools/emu-perf/` (its README says what each needs).

## PCSX4ALL, in short

Most of the time goes to drawing (gpu_unai: 60-65% of a frame in the
heaviest games), then the dynarec, then showing the frame. The patches
that matter most:

- **Half-line mode for 480-line games (0022, 0023):** Bloody Roar II and
  Tekken 3 draw every other line and show each line twice: +31% and +34%
  in those games; the picture keeps every column but has half the vertical
  detail. On by default in X7, switchable in the GPU menu (Hi-res lines).
- **Renderer inner loops:** texel prefetch (0012, 0021), packed 4-bit
  texture pages (0025-0027), DSP lighting and indexed loads (0016, 0017,
  0026), 4-bit sprites two pixels per byte (0034), PREF 30 for fills
  (0015).
- **Screen output in one pass, without stack spills (0024, 0033):** about
  +6-7% on screen.
- **Dynarec:** `jalr` block entry (0013), GTE sums with `madd` (0014).
- **Two dynarec correctness fixes (0028, 0031)** that any PCSX4ALL MIPS
  build should take, faster or not: hardware register reads through a
  LUI'd base used a stale address, and 8- and 16-bit stores through a
  run-time address wrote the wrong value.
- **A frame-skip fix (0010):** "Frame skip: off" and the fixed settings
  still skipped frames whenever the game fell behind.

The DSP and PREF 30 parts need a MIPS32r2 CPU with the DSP ASE (check
`/proc/cpuinfo`); Ingenic JZ47xx consoles (RG350, GCW Zero) lack it and
fall back to the plain C paths. PCSX4ALL-PERF.md, section 3, lists what
each patch needs.

## Settings: X7's defaults are already the fast ones

Measured in real time with sound (PCSX4ALL-PERF.md, sections 9.1 and 10):

- **PCSX4ALL:** keep frame skip on auto. In Bloody Roar II it skips 11%
  of the pictures, which is the minimum that keeps full speed; fixed skip
  throws away half or more. A higher CPU cycle multiplier, one SPU update
  a frame or forced XA updates off gain nothing usable. With sound tempo
  on, a slow game stretches its music instead of crackling.
- **PCSX-ReMIPSed (and PCSX-ReARMed on slow CPUs):** turn frame skip on
  (`pcsx_rearmed_frameskip_type = "auto"`) with interval 1. Without it,
  RetroArch's sound runs dry in games below full speed (over 200 dropouts
  in 2400 frames of Bloody Roar II); interval 1 adds the least sound delay (128 ms
  against 192 ms at ReARMed's default of 3).
- **snes9x2005:** X7's frame skip on auto is fine. The heaviest spot
  measured, Yoshi's Island's level 1-1 cave, needed 16 KB pages to get
  near full speed: 52.6 fps on screen before, 58.9 with them.

## Hardware facts found on the way

- **The OTG port doesn't charge the console.** A charger in the DC port at
  the same time does, and the USB shell keeps working. Under hours of
  benchmarking the charger still lost, and the shown percentage hid it
  (HARDWARE.md, USB).
- **The CPU runs at 900 MHz on purpose:** at the stock 1188 MHz the FPU is
  unreliable. Don't raise it for speed.
- **Write-combined framebuffer mappings lose some stores** on this console.
  Emulators that redraw every frame hide it; a menu that draws once shows
  it.
- **This 74K (rev 2.3) has data cache aliases even with 16 KB pages** (a
  CPU erratum the kernel checks), so a cached framebuffer view can't work
  here (KERNEL-PERF.md, section 3).
- **TLB refills were about 8% of PCSX4ALL's cycles with 4 KB pages.**
  That's what 16 KB pages buy back; 1 MB of TLB reach still doesn't cover
  a frame's working set.

## Tried and not worth it

| Change | Result |
|---|---|
| `-flto` | -0.3% |
| Profile-guided build | +1.4% on average; the profile has to be gathered again for every source change, and the binary grows 22% |
| Block linking in PCSX4ALL's dynarec | -0.7% on average: each linked exit still loads the block-table entry the dispatcher misses on (`perf-drafts/pcsx4all-tried-blocklink.diff`) |
| GPU status reads without C | nothing measurable (`perf-drafts/pcsx4all-tried-gpustat.diff`) |
| A background thread reading the Neo Geo cache file at launch | +2-3%: the SD card is slower than the game's own reads |
| Changing the emulated PS1 CPU clock | PCSX4ALL's higher cycle multiplier gained nothing and made Bloody Roar II miss frames; ReMIPSed's lower `psxclock` saved 0.3 ms a frame |

## Also in this folder

- `perf-drafts/`: kernel drafts that haven't shipped (SD card polling, the
  cached framebuffer view and its test program), the two tried PCSX4ALL
  diffs, and a fix for `x7-bench`'s watchdog, which resumes the frontend
  during the next run when two runs follow each other within a second
  (KERNEL-PERF.md, section 1).

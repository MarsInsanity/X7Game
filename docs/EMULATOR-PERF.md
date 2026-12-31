# Emulator speed on the R36SX: what X7 Game changed, for other CFWs

For CFW developers, and their agents, who want to take X7 Game's emulator
speed-ups into their own firmware. Everything here was measured on an
R36SX: a MIPS 74Kc at 900 MHz (one core, DSP ASE rev 2, 32-entry TLB, no
3D GPU), 128 MB of RAM with about 116 MB for Linux. Each item says what it
does, what it gained, where the code is and what to watch out for. The
detailed write-ups have every measurement and how to check a port.

| Change | Gain | Code | Details |
|---|---|---|---|
| PCSX4ALL: renderer, GTE, dynarec and output (patches 0010-0035, 0042-0044, 0049, 0050) | +14% to +26% in 3D scenes; +50% and +63% in Tekken 3 and Bloody Roar II from half-line mode and the later renderer changes; +9.8% in Street Fighter Alpha 3 | [X7-Game/PCSX4ALL](https://github.com/X7-Game/PCSX4ALL), commits for patches 0010-0035, 0042-0044, 0049, 0050 | PCSX4ALL-PERF.md |
| Kernel: 16 KB pages | PCSX4ALL +2.4% to +6.3%; RetroArch cores +1.8% to +15% (Neo Geo +15%, picodrive +12-14%, gpsp +10%, Yoshi's Island +12%) | `linux-x7.fragment`, X7Game `ad37164` | KERNEL-PERF.md |
| System sound: the mono mix as a small ALSA plugin | 0.42 ms of CPU less in every 16.7 ms frame, for everything that plays sound in mono (X7's default): PCSX4ALL +2.2% in Bloody Roar II, RetroArch with snes9x2005 7% less CPU | `br2-external/package/x7-alsa-mono/`, `overlay/etc/asound.conf` | below, "Sound" |
| Snes9x 2005: nearly all of its inner loops, and a Super FX recompiler | 1.7 to 4.7 times as fast in 17 games, 2.6 times on average | [X7-Game/snes9x2005](https://github.com/X7-Game/snes9x2005), branch `master`, `fa75546` | SNES9X2005-PERF.md |
| PicoDrive: the 32X's SH2 code, drawing, FM sound and the places of functions in memory | 32X games 1.5 times as fast on average, in the slowest scene of each of 33 games (1.15 to 2.3 times); the reuse build adds 2.0% on average and 40% in Cosmic Carnage; a retuned function order adds 0.7% in simulation over that build and 2.6% in Star Wars Arcade and 6.0% in After Burner Complete, though real-play RetroArch and console timings of the retuned layout are not yet measured; Mega Drive about 1.4 times in a simulator of the CPU | [X7-Game/picodrive](https://github.com/X7-Game/picodrive), branch `master`, `95aeca8a` | PICODRIVE-32X-PERF.md |
| FB Alpha 2012 Neo Geo: ROM cache | The 80 MB games (KOF '98 to 2003, Garou, Metal Slug 3-5, SNK vs. Capcom) run in 128 MB; without it they are killed for lack of memory | [X7-Game/fbalpha2012_neogeo](https://github.com/X7-Game/fbalpha2012_neogeo), branch `x7`, `e5a3800` | FBA-NEOGEO-ROM-CACHE.md |
| RetroArch: the FPU rounds tiny numbers to zero | Celeste on PICO-8 from 10-35% of its speed to 92-98%. The 74K's FPU traps on denormal numbers, and the kernel then works out each one by itself; sound filters make thousands of them once a sound has faded out. Counts for every core | `br2-external/package/retroarch/0014-let-the-FPU-round-tiny-numbers-to-zero.patch`, X7Game `17332c3c` | the patch |
| Ardens (Arduboy): timers, sound and screen are looked after when something happens there, not between any two instructions | ArduGolf from 67% of its speed to all of it; of 16 games seven at 98-100%, seven at 87-96% | [X7-Game/Ardens](https://github.com/X7-Game/Ardens), branch `master`, `dc1bd74` | its commits |
| PCSX-ReMIPSed: PCSX4ALL's MIPS recompiler in PCSX-ReARMed | Within 2-4% of PCSX4ALL on screen, with RetroArch's save states, rewind and achievements | [X7-Game/PCSX-ReMIPSed](https://github.com/X7-Game/PCSX-ReMIPSed), `master`, `fafd0558` | PCSX4ALL-PERF.md, section 9 |

Licences differ. PCSX4ALL is GPL-2.0. FB Alpha 2012, Snes9x and PicoDrive have
their own non-commercial licences (FB Alpha's: changes published, the licence
shipped with the core, no donations), so don't mix them into GPL code.
PCSX-ReMIPSed's README says how its files are licensed.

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
- **Frame skip off: one output per flip (0042):** with frame skip off, a
  480-line game's pictures went to the screen twice each. +5.8% in Bloody
  Roar II and +3.5% in Tekken 3 on screen with that setting; nothing
  changes on auto.
- **Hi-res width half (0044), off by default:** in 512-wide games, shaded
  and textured polygons are worked out two columns at a time where the
  texture is stretched; every pixel is still written, and text and 2D art
  keep every column. +3.6% to +8.3% (Bloody Roar II, Crash 3, WipEout 3,
  CTR); Bloody Roar II drops half as many pictures in real play.
- **A fix (0043):** a GPU setting changed in the emulator's menu during a
  game now applies when the menu closes. "Hi-res lines" switched to full
  used to leave every other line undrawn until the game was restarted.
- **GTE in registers (0049, 0050):** RTPS, RTPT and MVMVA keep their sums
  in the DSP accumulators and store results and flags once: Bloody Roar II
  +3.5% (+4.3% with the real BIOS), Crash 3 +3.2%, CTR +1.9%. Checked
  against the original on 30 million random calls and on every call of 11
  game scenes (47 million).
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

## Snes9x 2005, in short

The original runs every instruction of every CPU through a table of
functions, and draws one tile and one line at a time. The fork's results
are the same, but:

- **Super FX games** (Star Fox, Doom, Yoshi's Island) get their GSU programs
  recompiled to MIPS code.
- **The three other CPUs** (65816, SA-1, SPC700) run in one large function
  each, only catch up with each other when it makes a difference, and count
  the rounds of wait loops instead of running them.
- **Drawing** works on up to 8 lines and four pixels at a time, also with
  effects that change on every line, in mode 7 and in hi-res.
- Everything was checked against the original with checksums of the pictures,
  the sound and the memory (25 scenes, and two minutes each of 44 games), and
  with random tests of every part.

SNES9X2005-PERF.md also lists what the 74K's instructions and cache misses
cost, which helps with any emulator.

## PicoDrive, in short

A 32X game keeps two SH2s, a 68000 and a Z80 busy, and its code is far bigger
than the instruction cache. What helped, about in this order:

- **Places in memory:** the functions lie in an order worked out from
  recordings of 90 scenes, and tables of 580 KB are gone. Less than half of the
  cache misses are left.
- **Memory access of the translated SH2 code** goes through short MIPS helpers
  instead of C functions.
- **Reuse:** a translated block whose input bytes and literals have not
  changed runs again without being built again, and writes of the value
  already in SDRAM or the data array leave the code in place.
- **Waiting:** turns of a loop that can only read the same again are counted
  and not run.
- **FM sound:** a loop for each of the chip's algorithms, and no cut in the sound
  at writes that change nothing.
- **Drawing:** the 32X's picture is joined with the Mega Drive's while that is
  drawn, four pixels at a time.
- Pictures, sound, memory and save states are the same bit for bit in 335
  games.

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
  near full speed: 52.6 fps on screen before, 58.9 with them. That was the
  original core; the fork is 3.2 times as fast there.

## Sound: the mono mix cost 0.44 ms of every frame

The console has one speaker, so X7 plays everything in mono by default.
`/etc/asound.conf` did that with alsa-lib's `route` plugin (a `ttable` of
four 0.5 entries) between `plug` and the card. That plugin is general: on
this console it sums in floating point, one sample at a time. Measured
with 60 s of 44.1 kHz 16-bit stereo played into a `null` device, so that
only the mix is timed:

| Mono mix | CPU time for 60 s of sound | Per 60 Hz frame |
|---|---|---|
| alsa-lib `route`, four 0.5 entries | 1.62-1.65 s | 0.44 ms |
| `x7mono` | 0.10 s | 0.02 ms |
| none (the `null` device alone) | 0.03 s | |

`x7mono` (`br2-external/package/x7-alsa-mono/`, 160 lines, LGPL-2.1+) is
an external alsa-lib plugin that takes 16-bit stereo and writes
`(left + right) >> 1` to both channels in one integer loop. `plug` stays
above it, so a program can still open any format, rate or channel count.
The samples are the same as route's: 100,049 frames of test data through
both under qemu, no sample differs, and a mono source comes out at the
same level too (checked on the console's card). `tests/boot` builds the
plugin for the host and checks every output frame of 20,000.

On the console:

- **PCSX4ALL, Bloody Roar II's fight with sound, every picture drawn, no
  frame limit:** 56.4 and 56.6 fps with route, 57.7 and 57.8 with x7mono
  (+2.2%).
- **The same fight as it is played (real time, frame skip auto):** auto
  dropped 74 and 81 of 600 pictures with route, 56 and 58 with x7mono.
- **RetroArch with snes9x2005** (ActRaiser, 1800 frames in real time,
  sound on, no picture): 9.06 and 9.12 s of CPU with route, 8.40 and
  8.44 s with x7mono, which is 0.37 ms a frame. (CPU time is counted in
  4 ms ticks here, so take it as about 0.4.)

To take it into another firmware:

- Build `pcm_x7mono.c` with `-fPIC -DPIC -shared` against alsa-lib and
  install it as `libasound_module_pcm_x7mono.so` in alsa-lib's plugin
  directory (`/usr/lib/alsa-lib`). Without `-DPIC`, alsa-lib's headers
  register the plugin for a static link and it won't load.
- alsa-lib needs its `extplug` plugin (Buildroot:
  `BR2_PACKAGE_ALSA_LIB_PCM_PLUGINS` with `extplug`, or `"all"`).
- In `asound.conf`: `pcm.NAME { type x7mono slave.pcm "hw:0,0" }`, with
  `plug` above it as the default device.
- A program with its own copy of alsa-lib (linked statically, or shipped
  beside it) can't be relied on to load the system's plugin; X7's own
  programs, SDL and RetroArch all use the shared library.
- It only pays where the mix was alsa-lib's route plugin. A firmware that
  plays stereo to the card has nothing to gain.

What is left of the sound path, for whoever goes on:

- **PCSX4ALL makes about 7 system calls per SPU update** (2 updates a
  frame): on MIPS the kernel doesn't map the PCM status page, so every
  `snd_pcm_avail()` is a system call. A profile puts about 0.13 ms a frame
  in the kernel and 0.10 ms in libasound. Cutting the calls from 4 to 2
  per update gained nothing measurable (57.6 and 58.0 fps before, 57.8
  and 57.8 after), so that was dropped.
- **RetroArch gives ALSA floating-point samples** whenever the device
  takes them, and `plug` takes everything. Into a `null` device,
  alsa-lib's conversion to 16 bits costs 0.13 ms a frame at 48 kHz
  (0.18 ms against 0.04 ms for 16-bit input). Pointing RetroArch at the
  mono device without `plug`, so that it converts itself, showed no clear
  gain in the snes9x2005 run above (8.31 and 8.30 s of CPU with `plug`,
  7.92 and 8.28 s without), so RetroArch stays on `default`.

## Hardware facts found on the way

- **The OTG port doesn't charge the console.** A charger in the DC port at
  the same time can, slowly and not every one (HARDWARE.md, USB), and the
  USB shell keeps working.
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
| Fewer ALSA calls per SPU update in PCSX4ALL (2 instead of 4) | nothing measurable |
| Showing something for a picture that frame skip drops: a rough draw, or a blend of its neighbours | Bloody Roar II drops 13% of its pictures on auto. Rough draw: 2% dropped, but 45% of the pictures are blocky. Blend: more dropped (17%), everything 33 ms late, fast motion doubled (PCSX4ALL-PERF.md, section 11) |
| Asking for the next line's first texel and screen pixels a line ahead (per-line prefetch in the polygon rasterizers) | 0.0% at full width, within noise; the loops wait on loads the prefetch cannot reach in time (PCSX4ALL-PERF.md, section 13) |
| Changing the emulated PS1 CPU clock | PCSX4ALL's higher cycle multiplier gained nothing and made Bloody Roar II miss frames; ReMIPSed's lower `psxclock` saved 0.3 ms a frame |

## Also in this folder

- `perf-drafts/`: kernel drafts that haven't shipped (SD card polling, the
  cached framebuffer view and its test program), the two tried PCSX4ALL
  diffs, and a fix for `x7-bench`'s watchdog, which resumes the frontend
  during the next run when two runs follow each other within a second
  (KERNEL-PERF.md, section 1).

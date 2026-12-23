# PCSX4ALL on the R36SX: what made it faster (measured)

Measured on the developer's R36SX with X7 Game 0.5.0-rc1 (kernel
7.2.0-rc5-x7game), 2026-12-17. CPU: HiChip E3100, one MIPS 74Kc core at
900 MHz (`nzclk=900`), 32 KB 4-way L1 caches with 32-byte lines, a 32-entry
TLB, DSP ASE rev 2. The emulator is X7 Game's PCSX4ALL (gameblabla's
pcsx4all_rs97_rg350 at 3fa93ee plus X7's patches 0001-0009) with the MIPS
dynarec, gpu_unai through gpulib and the HLE BIOS.

The changes are patches 0010-0035, 0042-0044, 0049 and 0050 in X7 Game's
`br2-external/package/pcsx4all/`, after X7's own 0001-0009 (0010-0035 in
X7Game `main` since `958ae13`; 0036-0041 and 0045-0048 are the frontend's
in-game commands, not speed work). They apply with `git am` to branch `x7` of the fork
[X7-Game/PCSX4ALL](https://github.com/X7-Game/PCSX4ALL), which is upstream
plus X7's nine patches. EMULATOR-PERF.md has the short version of this file
and of the other emulator work (kernel, Neo Geo, PCSX-ReMIPSed).

**Result:** +14.0% to +26.0% frames per second in the three test scenes,
with the emulated machine's RAM and VRAM bit-for-bit the same as before
after 1200 frames in every scene.

| Scene | Before | After | Change |
|---|---|---|---|
| Crash Bandicoot 3, save state | 70.19 fps | 80.05 fps | +14.0% |
| CTR, save state slot 0 | 73.14 fps | 91.24 fps | +24.7% |
| CTR, save state slot 1 | 61.71 fps | 77.74 fps | +26.0% |

(Headless, no frame limit, no audio output; see section 1. CTR slot 0 per
frame: 11.66 million cycles before, 9.31 million after; instructions per
cycle 0.497 before, 0.586 after.)

**The two heaviest games** (480-line modes, section 7) gained the most from
the later changes (2.7-2.12). Half-line mode (0022) changes the picture:
half the vertical detail in those games only. It can be switched off in
the GPU menu.

| Game | Before (0010-0020) | After (0010-0027) | Change | After, drawn to the screen |
|---|---|---|---|---|
| Bloody Roar II | 35.98 fps | 58.60 fps | +62.9% | 52.72 fps |
| Tekken 3 | 45.46 fps | 68.22 fps | +50.1% | 58.83 fps (the display's 60 Hz is the limit) |

(From boot with the generic input script; same RAM hashes before and after.
Drawn to the screen: no profiler, no sound.)

## 1. How everything was measured

Every change below was judged the same way, and only kept if it passed:

1. **Bench mode in the emulator** (patch 0011, `src/port/r36sx/x7_bench.c`),
   off unless `X7_BENCH_FRAMES` is set. It loads a save state at a given
   vsync, runs W warm-up frames, then times N frames with no frame limit,
   no input (all buttons up), frameskip fixed, the null audio driver, no
   vsync wait, and nothing written at the end. It prints the time, the 74K
   performance counters over exactly the timed frames (`perf_event_open`),
   and FNV-1a hashes of PS1 RAM (2 MB) and VRAM (1 MB):

   ```
   [X7 bench] frames=1200 seconds=13.99 cpu=13.16 drawn=474 ram=d2db70e6 vram=55611b87 cycles=... instructions=...
   ```

2. **Determinism.** Same build, same state: the same hashes every run. A
   change that keeps both hashes in all scenes changed nothing the game can
   see. Every kept change below kept them. (Getting there needed one fix,
   section 2.1.)
3. **The suite:** three scenes (Crash Bandicoot 3 and two CTR save states),
   1200 timed frames after 120 warm-up frames, 3 runs each. Runs of one
   build vary by 0.1-0.5%. A change counts as faster when every run of it
   beats every run of the build before ("separated").
4. **The console is otherwise quiet:** the frontend is stopped (SIGSTOP)
   for the run and continued after; nothing else runs.

`tools/emu-perf/x7pcsx.py` (it drives the console over the USB serial
shell, see PERF-HARNESS.md) built each version, copied it over, ran the
suite and compared two builds; `tools/emu-perf/README.md` shows a session.
Bench mode itself needs only a shell on the console: set the `X7_BENCH_*` variables and start `pcsx4all -iso GAME`
(the comment at the top of `src/port/r36sx/x7_bench.c` lists them all).

Profiles come from bench mode too: `X7_BENCH_PROFILE=file` samples the
program counter and `$ra` at 1 kHz (SIGPROF), and `x7pcsx.py` maps them to
functions (or "[dynarec code]") and to single instructions. Where a stall
sits shows up as samples on the first instruction that needs a load's
result.

### 1.1 Playing games without a person: scripted input and screenshots

Save states only cover the scenes someone saved. Bench mode can also play
a game from boot (patch 0019):

- `X7_BENCH_INPUT` (or `X7_BENCH_INPUT_FILE`) presses pad buttons by frame:
  `600:start` (START for 6 frames at frame 600), `900-1500:right` (held),
  `2000/60:cross:4` (CROSS for 4 frames every 60 frames). Frames are
  emulated vsyncs, so a script plays exactly the same way every run and the
  RAM/VRAM hashes still compare.
- `X7_BENCH_SHOTS=F,F,...` or `X7_BENCH_SHOT_EVERY=N` saves the picture the
  game shows at those frames (PS1 resolution; the PC side turns them into
  PNGs), to see where a run got to without drawing to the screen.
- `X7_BENCH_SEG=N` prints the time of every N frames, so a run reports its
  slowest stretch as well as its average.

A blind script that works for many games: CROSS and START through the
logos, title and first menus, then CROSS held most of the time with forward
and some steering. The sweep in section 7 ran it on every game on the card
(or a game's own script where one was written) and recorded the average and
the slowest 300 frames of each, with a picture every 1200 frames. One item
per line in `X7_BENCH_INPUT_FILE`; frames count from the emulator's start
(`tools/emu-perf/inputs/_generic.txt` has it with comments):

```
300-2700/90:start:4
345-3600/90:cross:4
3600/60:cross:45
3600/500:up:300
3600/400:left:90
3800/400:right:90
3600/131:square:4
```

**A run from boot must start with an empty memory card.** A game that
writes the card in one run boots differently in the next (here: different
RAM hashes from the same script). The bench script gives every run a fresh
save folder.

## 2. The changes, in the order they were made

Each has its own patch, a commit message saying the same, and the measured
change against the build before it (Crash 3 / CTR 0 / CTR 1, geometric
mean).

### 2.1 Fixed frameskip no longer skips on its own (0010)

`pl_frame_limit()` set gpulib's frameskip advice whenever the emulator fell
behind, whatever `Config.FrameSkip` said, and gpulib skips a frame whenever
the advice is set. So "Frame skip: off" and the fixed settings 1-3 still
skipped frames on their own. Now only "auto" (-1, the default) follows the
clock.

This is a bug fix for users who set frameskip off; it was found because it
made benchmark runs differ (how many frames were drawn depended on how fast
the console happened to be).

### 2.2 Prefetch the texel 4 pixels ahead (0012): +4.2% / +7.9% / +7.3%, +6.5%

**Where the time went:** 26% of CTR's time was in one function,
`gpuPolySpanFn<161>` (4-bit CLUT texture, Gouraud lit, the most common
polygon type), and half of that was samples on the `srav` right after the
texel load, the load's first use.

**Why it misses:** VRAM rows are 2048 bytes apart. The 74Kc's 32 KB 4-way
L1D has 8 KB ways, so the rows of one texture column fall into only 4 sets
(16 lines in all), and a span that walks across rows misses on almost
every texel.

**The change** (`gpu_inner.h`): with `GPU_UNAI_TEX_PREFETCH=N`, the textured
span loop also steps a second (u, v) N pixels ahead and issues
`__builtin_prefetch` (MIPS `pref`) for that texel. All three texture depths.
Off unless defined; `Makefile.r36sx` sets 4.

| Distance | Change (geomean) |
|---|---|
| 2 | +4.3% |
| 3 | +6.6% |
| 4 | +6.5% |
| 8 | +4.3% |

After it, the stall on the texel load was 23% of the function instead of
47%. Prefetching the first N texels of each span as well (a prologue) was
tried and did not help (+0.5%, within noise, 2-3% more instructions).

### 2.3 Enter dynarec blocks with `jalr` (0013): +1.5% / +3.1% / +1.3%, +2.0%

Under the HLE BIOS the dynarec uses its "indirect return" dispatch loops.
They entered a block with `jr $t0`; blocks end in `jr $ra`. Nothing ever
pushed the 74K's return prediction stack, so every block return (tens of
thousands a frame) was a mispredicted jump. Now the loops enter with
`jalr $ra, $t0` and keep that same return address at `16($sp)` for blocks
that call C code and reload `$ra`; `recExecuteBlock()` already did this.
The dispatch loop's share of the profile fell from about 6% to 3-4%.

### 2.4 GTE sums of products with `madd` (0014): +1.9% / +0.7% / +0.7%, +1.1%

The GTE's matrix and lighting sums add three 32-bit products to a 64-bit
total. GCC added each 32-bit product into the 64-bit total with carry checks
(`gteRTPS` was 592 instructions; now 558). Now each product is widened before multiplying (the
operands are 16-bit, so the values are identical), and `gte.c` is built
with `-mdspr2`: with the DSP ASE, GCC accumulates in HI/LO with `madd`.
Without the DSP flag GCC does not use `madd` here even after the rewrite.
`-mdspr2` for the whole program did no better (+1.2%) and was not kept.

### 2.5 Fill rectangles with `PREF 30` (0015): +1.8% / +1.3% / +2.3%, +1.8%

A store that misses the cache first reads the whole 32-byte line from
memory, though a fill (`gpuClearImage`, GP0 0x02) is about to overwrite all
of it. With `GPU_UNAI_FILL_PREPARE_FOR_STORE` (set in `Makefile.r36sx`),
each whole line of a fill gets `pref 30` (PrepareForStore: allocate without
reading) and is then written in full with 8 word stores. VRAM is private
`calloc` memory with one mapping, so the 74Kc's aliasing cache does not come
into it. The fill went from 3.1% to 1.1% of the profile. (Also fixes the
old loop writing 2^32 words for a one-pixel-wide fill at an even x.)

### 2.6 Texture lighting with `ext`/`ins` and `lbux` (0016, 0017): +3.2% / +3.5% / +3.1%, +3.3%

`gpuLightingTXTGouraud()` runs for every lit textured pixel: three lookups
in a 32x32 table, index = texel component << 5 | light component. GCC built
each index with shifts, masks and ORs (22 instructions). Under
`__mips_dsp` it is now MIPS32r2 bit-field instructions and the DSP ASE's
indexed byte load: 13 instructions. Table entries are at most 31, so `ins`
assembles the result exactly as the ORs did. `gpulib_if.o` is built with
`-mdspr2`, which also lets GCC use `lbux` for the texel fetch. The hot span
loop went from about 56 to 47 instructions per pixel.

0017 does the same for flat lighting (`gpuLightingTXT`, 16 -> 10
instructions): within noise on these scenes (+0.4%), which use flat
lighting little; kept because it is exact and cheaper.

### 2.7 Cheaper texel prefetch (0021): +2% to +6%, same picture

0012 computed the prefetch address for every texel from the u/v steps. The
distance ahead is the same for the whole span, so 0021 works out the byte
offset once per span (`pf_d`, per texture mode) and each texel only adds it
to its own address. RAM and VRAM hashes are identical in every scene.

| Scene (headless) | Before | After | Change |
|---|---|---|---|
| Bloody Roar II | 35.98 | 37.74 | +4.9% |
| Tekken 3 | 45.46 | 47.52 | +4.5% |
| Street Fighter EX Plus Alpha | 62.09 | 65.87 | +6.1% |
| Wipeout 3 | 68.85 | 70.89 | +3.0% |
| Bloody Roar | 55.73 | 56.91 | +2.1% |

(From boot with the generic script, section 7; the three save-state scenes
were not rerun.)

### 2.8 Half-line mode for 480-line games (0022): +31% / +34%, half the vertical detail

The two heaviest games (section 7) draw in a 480-line interlaced mode,
and gpu_unai draws all 480 lines every frame. With `half480` on, gpu_unai
draws only the even VRAM lines in the area that is shown, and the display
shows each of those lines twice. The picture loses half its vertical
detail in those games; 240-line games (almost all) are not affected.

- `update_ilace_mask()` (gpulib_if.cpp) sets bit 0 of `ilace_mask`, the
  rasterizers' existing line-skip test. It does so when the mode has 480
  lines and the drawing area starts inside the displayed area or is taller
  than 256 lines. Smaller drawing areas elsewhere in VRAM are textures
  being rendered and keep every line. It runs at the start of every
  command list and after GP0 E3h/E4h.
- vout_x7 (hardware and CPU scaling) and the bench screenshots read the
  even line in place of the odd one.
- Option `half480` in the config file, "Hi-res lines" (half/full) in the
  GPU menu, on by default in X7's build; `X7_HALF480=0/1` overrides it for
  benchmarks. With it off, RAM and VRAM hashes are identical to before.

| Scene | 0021 | 0021 + half480 | Change | Drawn to the screen |
|---|---|---|---|---|
| Bloody Roar II | 37.74 | 50.54 | +33.9% | 43.37 |
| Tekken 3 | 47.52 | 62.13 | +30.7% | 54.08 |

The RAM hashes don't change with half480 (the games play the same); only
VRAM does.

### 2.9 Half-line fills (0023): +3.1% in Bloody Roar II

With half480 on, a fill (GP0 02h) that lies wholly inside the frame of a
480-line mode (hres x vres from the display start) writes only the even
lines. Fills anywhere else in VRAM may be textures and keep every line.

| Scene (headless) | 0022 | 0023 | Change |
|---|---|---|---|
| Bloody Roar II | 50.54 | 52.09 | +3.1% (its full-screen clears were 3.5% of the frame) |
| Tekken 3 | 62.13 | 62.33 | its fills don't qualify (VRAM identical) |

RAM hashes unchanged in both.

### 2.10 One-pass screen output (0024): +7.0% / +6.2% drawn to the screen

A profile of a run drawn to the screen showed `vout_update` at 14.9% of
all cycles in Bloody Roar II: about 3 M cycles and 15 instructions per
output pixel. With hardware scaling it converted each line one pixel at a
time (16-bit loads and stores) into a line buffer, then copied the buffer
to the framebuffer a word at a time. `native_line15_fb()` reads two pixels
per 32-bit word, converts them with the existing `RGB565X2` macro and
stores them straight to the screen, unrolled 8 words, prefetching VRAM 128
bytes ahead. Lines that start at an odd x or wrap around VRAM's right edge,
and 24-bit (MDEC) lines, keep the old path.

A PC test of the old and new functions on random data gave identical
output for every even width and both colour orders (1.28 M lines). RAM and
VRAM hashes are unchanged.

| Drawn to the screen | 0023 | 0024 | Change |
|---|---|---|---|
| Bloody Roar II | 42.45 | 45.42 | +7.0% |
| Tekken 3 | 51.84 | 55.06 | +6.2% |

`vout_update` went from 14.9% to 8.4% of all cycles. What's left is mostly
memory: 245 KB of VRAM read and 245 KB written per frame.

(These on-screen runs, like the write-combining ones in section 5, were
taken with the profiler on, which costs a few percent; the on-screen
numbers in the summary at the top, 2.8 and 2.12 are without it. Without
it, this build drew Bloody Roar II at 47.26 fps and Tekken 3 at 57.11.)

### 2.11 Packed 4-bit texture pages (0025, 0027): up to +10.7% (Crash 3 +0.6%)

After 0024, 4-bit textured polygon spans were 23-35% of the frame in every
scene, and an instruction-level profile of the plainest one
(`gpuPolySpanFn<32>`) put 37% of its samples on the instruction right
after the texel load: the loop was waiting on memory. A 4-bit texture page
is 64 halfwords x 256 lines of VRAM, and VRAM rows are 2048 bytes apart, so
the page's 32 KB of texels are spread over 512 KB. On the 74Kc's L1 (8 KB
ways) a texture column's rows fall into a handful of cache sets, and the
page needs 128 TLB pages where the TLB holds 64.

`gpulib_if.cpp` now keeps a packed copy of each of the 32 possible 4-bit
pages, rows 128 bytes apart (1 MB in all), and points textured polygons at
it: `TBA4` and a row shift `tex4_rs` (7 for a packed copy, 11 for VRAM), so
the span loop's instruction count is unchanged. A copy is made the first
time a page is used. What keeps it right:

- Drawing only ever writes inside the drawing area. Pages the drawing area
  overlaps are invalidated when the area is set (GP0 E3h/E4h) and are never
  packed while it stays set, so render-to-texture keeps reading VRAM.
- Uploads (gpulib's `renderer_update_caches()`, which was empty), fills
  (GP0 02h) and VRAM copies (GP0 80h) copy what they wrote into the packed
  pages they touch, once the write is done (0027; 0025 dropped the page
  instead). Anything that reaches past VRAM's edge drops every page.
- A loaded state goes through the same two paths.

Sprites and 8- and 16-bit textures still read VRAM (8-bit polygons were at
most 4.7% of a frame in the test scenes). `X7_TEX4=0` turns it off;
`X7_TEX4_CHECK=1` compares every page with VRAM at most once a frame and
prints stale pages at the end of a bench run. All 12 bench scenes ran with
the check: 7,000-37,000 comparisons each, none stale, RAM and VRAM hashes
unchanged.

| Headless | 0024 | 0025 | Change |
|---|---|---|---|
| Bloody Roar II | 52.09 | 57.67 | +10.7% |
| Tekken 3 | 62.33 | 67.55 | +8.4% |
| CTR, slot 1 | 71.39 | 77.57 | +8.7% |
| CTR, slot 0 | 86.07 | 90.84 | +5.5% |
| Crash 3 | 79.77 | 80.24 | +0.6% |

Crash 3 and CTR copy pages again and again (about two a frame in Crash 3)
because they move the drawing area over texture pages; 0027 doesn't change
that, but it took Street Fighter EX from 276 page copies to 12 and Tekken 3
from 116 to 16 over a 1,320-frame run.

### 2.12 DSP indexed loads in the 4-bit span (0026): +1.2% in the two heaviest games

The DSP ASE's `lbux` and `lhx` take base + index without an add. The 4-bit
span loads its texel byte with `lbux` and the CLUT entry with `lhx`, and
the prefetch distance moves into the prefetch base outside the loop. `lhx`
sign-extends, so the transparency test is on the 32-bit value and the
pixel keeps the low half. The plain loop goes from 23 to 21 instructions a
pixel, lit ones lose one, blended ones none. Hashes unchanged.

| Headless | 0025 | 0026 | Change |
|---|---|---|---|
| Bloody Roar II | 57.90 | 58.60 | +1.2% |
| Tekken 3 | 67.47 | 68.26 | +1.2% |
| CTR, slot 0 / slot 1 | 90.84 / 77.00 | 90.68 / 77.52 | within noise |
| Crash 3 | 80.17 | 79.46 | -0.9% |

(Both builds also had the two-line step from 2.13, which made no
difference.) Kept for the two games that are still below 60 fps. All of 0025-0027, drawn
to the screen without the profiler: Bloody Roar II 47.26 -> 52.72 fps
(+11.6%); Tekken 3 57.11 -> 58.83, where the display's 60 Hz now limits it
(the work per frame fell 7.7%, 14.82 -> 13.68 M cycles).

### 2.13 Tried and not kept

| Change | Result |
|---|---|
| `-flto` | -0.3% (identical hashes) |
| `-mdspr2` for every file | +1.2%, no better than for `gte.c` alone |
| Texel prefetch distance 8 | worse than 4 (table above) |
| Prefetch prologue per span | +0.5%, within noise, more instructions |
| Screen output: prefetch 256 bytes ahead with the streamed hint (`pref 4`) | slightly slower than 128 bytes with a plain prefetch (18.81 vs 18.64 M cycles a frame) |
| Polygon line loops stepping two lines at a time when half480 skips every other line (same sums, half the loop trips) | Bloody Roar II 57.67 -> 57.90, Tekken 3 67.55 -> 67.47: within noise |
| Indexed loads with a `"memory"` clobber instead of memory operands | the same speed (Bloody Roar II 59.23 vs 58.60, within noise); operands kept as the cleaner form |
| Block linking: a block exit to a known address jumps straight into the target's code instead of returning to the dispatcher (ported from PCSX-ReMIPSed, where it gave +1% to +11%) | -0.7% on average over the 12 scenes (Crash 3 -4.4% to Bloody Roar +2.6%), identical hashes. Each linked exit still has to load the target's block-table entry to check that the code is still valid, and that load is the cache miss the dispatcher spends most of its time on; avoiding it would mean unlinking exits whenever compiled code clears a table entry. The diff is in `perf-drafts/pcsx4all-tried-blocklink.diff` |
| GPUSTAT read without C: inline for a constant address, a leaf function for a run-time one (the C path is about 150 instructions a read) | Nothing measurable: the 12 scenes -0.5% to +0.8%, the 2D sweep of 2.17 within +-1.3%, identical results in a CPU test of every GPUSTAT bit under qemu. The polling it targets was in Street Fighter EX's menus, at 214 fps. The diff is in `perf-drafts/pcsx4all-tried-gpustat.diff` |
| Profile-guided build (`-fprofile-use`, profiles from 10 games outside the suite, see below) | +1.4% on average over the 12 scenes (+0.2% to +2.7%), identical hashes once 0031 is in (before it, 3 scenes differed: that is how 0031's bug was found, 2.15). Not made the default: the profile has to be gathered again whenever the source changes, and the binary is 22% larger. Recipe: build with `-O3 -fprofile-generate=/tmp/pgo -fprofile-update=prefer-atomic -Wl,-u,__gcov_dump` (0032 writes the profile when bench mode ends), run bench mode on games that aren't in the test suite, copy `/tmp/pgo` back, and rebuild in the same build directory with `-O3 -fprofile-use=DIR -fprofile-partial-training -Wno-missing-profile` (the profile files are named after the object files' full paths) |

### 2.14 Dynarec fix: hardware register reads through a LUI'd base (0028)

Not a speed change. The dynarec compiles a load that sets its own base,
such as `lui v0,0x1f80; lw v0,0x1814(v0)`, as one load and skips the LUI.
The paths that call C for a hardware register (GPU status reads, LWL/LWR
and some stores) still built the address from the base register, which
then held whatever it held before the LUI. A GPU status read could return
another register: with an old value of 0x1f800010 it read MDEC status.

The address is a known constant on these paths, so 0028 loads it into
`$a0` directly. The same bug, in the same code, made Crash Bandicoot 3
run differently in the PCSX-ReMIPSed port, where timer reads also take
this path.

Checks:

- `tools/emu-perf/lrbench/cputest` section 15 reads GPU status through a fused LUI
  with four different old base values. The old dynarec gets all four
  wrong (0 instead of the display mode bits); with 0028 they match the
  interpreter. The other 5992 results are unchanged. The R36SX and qemu
  (74Kf) give the same results, result for result.
- The 12 suite scenes (Crash 3, CTR, Bloody Roar I and II, Street
  Fighter EX Plus Alpha, Wipeout 3 and Tekken 3, with the HLE and the
  real BIOS) give the same PS1 RAM and VRAM hashes with and without 0028.
  None of these games reads GPU status this way, so for them the fix
  changes nothing.

0029 adds what the test needs to bench mode: `-file EXE` without a game,
and `X7_BENCH_RAM_DUMP`.

### 2.15 Dynarec fix: 8- and 16-bit stores through a runtime address (0031)

Not a speed change, but it changes what some games compute, and the old
behaviour depended on how the SPU code happened to be compiled.

A store whose address isn't known when the block is compiled goes through
`psxMemWrite8/16` (or `psxHwWrite8/16`), which take a `uint8_t`/`uint16_t`
value. The MIPS o32 ABI has the caller zero-extend such arguments, and GCC
compiles the callee to rely on that, but the dynarec passed the whole
32-bit register (`move $a1, rt`). The upper bits then reached code that
assumes they are zero. `psxHwWrite16()` passes the value on to
`SPUwriteRegister()`, and Crash Bandicoot 3 keys on channel 16 with two
`sh` of a 24-bit mask: the low store, `0x00010000`, should key on nothing,
but the SPU's key-on loop as compiled keyed on channel 15 as well. 0031
masks the value in the delay slot (`andi`, as the constant-address paths
already do), at the same instruction count.

How it was found: a profile-guided build (2.13) gave different hashes in
Crash 3, Bloody Roar II and Wipeout 3 (real BIOS). Linking normal and
profile-guided object files together narrowed it to the SPU's
`registers.c`, and logging every SPU register access in both builds showed
the first difference: that key-on write arriving as `0x00010000`. The
profile-guided `registers.c` happened to ignore the upper bits; the normal
one didn't.

Checks:

- `cputest` section 16: `sh` of `0x00010000`, `0xffff0000`
  and `0x12340000` to the key-on register through a base register loaded
  at run time, then every channel's envelope. The old dynarec keys on
  channel 15 each time (3 wrong results); with 0031 all 48 match the
  interpreter, and the other results are unchanged (qemu, 74Kf).
- The 12 suite scenes: Crash 3, Bloody Roar II and Wipeout 3 (real BIOS)
  change, to exactly the hashes the profile-guided build gave before the
  fix; the other 9 are unchanged. Speed is unchanged (-0.6% to +0.8%).
- PCSX-ReMIPSed has the same `move`, but isn't affected: its write
  functions take a full `u32` value and truncate it in C.

0032 lets bench mode write the profile of a profile-gathering build (it
ends with `_exit()`, which skips the handler that normally does it).

### 2.16 Screen output without stack spills (0033)

Profiling Tekken 3 on screen (section 4) showed the hardware-scaled
output, `native_line15_fb`, at 8.6% of the frame and limited by its
instruction count: GCC compiled its 8-word unrolled loop by loading all 8
words first, ran out of registers and spilled to the stack, 15.6
instructions per 32-bit word (two pixels). `x7_line15.h` converts each
word right after loading it (an empty asm with a memory clobber keeps the
scheduler from hoisting the next loads above it), and RGB565 uses the DSP
r2 halfword shifts: `shll.ph` and `shrl.ph` drop what leaves each half,
so red and blue need no masks. 8.4 instructions a word, no stack use.
BGR565 screens get the same loop with the plain conversion (6 a word).

| On screen, hardware scaling | before | 0033 | |
|---|---|---|---|
| Bloody Roar II (saved scene, 1800 frames, 2 runs) | 51.60 | 53.46 | +3.6% |
| Wipeout 3 (saved scene) | 72.73 | 74.63 | +2.6% |
| Crash 3 (suite scene) | 75.59 | 77.53 | +2.6% |
| CTR, slot 0 (suite scene) | 86.38 | 88.58 | +2.5% |
| Tekken 3 (saved scene) | 59.00 | 58.99 | held at the display's refresh; 3.0% fewer cycles a frame |

Tekken 3 draws every frame, and X7's page flip waits for the previous
flip to reach the display (kernel patch 0020), so on screen it can't go
faster than the panel refreshes: about 59 a second. Wipeout 3 draws every
other frame, so its cap is twice that. The saving shows in Tekken 3's
cycles per frame (13.45 M -> 13.03 M) and as more idle time.

Checks: a test program (`tools/emu-perf/lrbench/line15test`) runs
`x7_line15_words()` on every 16-bit value in either half of a word and
every line length from 0 to 70 words, against the C conversion: the same
under qemu and on the R36SX, and nothing past the line is written. RAM
and VRAM hashes are unchanged (the output only reads VRAM).

### 2.17 Plain 4-bit sprites, two pixels per texel byte (0034): +9.8% in Street Fighter Alpha 3

Sprites with a 4-bit texture and no lighting, blending or mask test are
most of what a 2D game draws (`gpuSpriteSpanFn<32>`, 23% of Street
Fighter EX's menus). The old loop loaded the texel byte again for each of
its two pixels and picked the nibble with a variable shift: 14
instructions a pixel. The new path takes both texels from one byte load
and the CLUT entries from DSP indexed loads (`lhx`), 7.75 a pixel; GCC
turns the transparency test into a branch-likely with the store in its
delay slot. Texture window masks always keep bit 0 (`TextureMask` in
`gpu_command.h`), so a byte's two texels stay next to each other. Each
byte is read once for both pixels, as a texture cache does; only a
sprite drawn over its own texture could read differently.

| From boot, real BIOS, scripted input, 3600 frames headless | before | 0034 | |
|---|---|---|---|
| Street Fighter Alpha 3 | 126.5 | 138.9 | +9.8%; slowest 300 frames 66.2 -> 77.0 |
| Castlevania: Symphony of the Night | 138.3 | 142.6 | +3.1% |
| Street Fighter EX Plus Alpha (menus) | 245.3 | 255.3 | +4.1% |
| Castlevania Chronicles, Magical Drop, Mortal Kombat Trilogy, Rayman | | | -0.9% to -0.1% (not profiled; their frames are evidently not plain 4-bit sprites) |
| The 12 suite scenes (3D) | | | -0.5% to +0.8% |

Checks: RAM and VRAM hashes unchanged in Street Fighter Alpha 3, SotN
and the 12 suite scenes; the GPU test (`tools/emu-perf/lrbench/gputest`, every
rectangle kind with texture windows, mask bits and drawing into texture
pages) gives the same 517 and 259 results under qemu.

### 2.18 Frame skip off: a picture goes to the screen once per flip (0042): +5.8% in Bloody Roar II, +3.5% in Tekken 3

With frame skip off, gpulib's `GPU_updateLace()` sent the screen out in
every vblank in which anything at all had been drawn. Two kinds of game
paid for that:

- **A game that takes two vblanks for a picture and draws in both**
  (Bloody Roar II's 480-line fight): every picture was written to the
  screen twice, 1200 outputs for 600 pictures.
- **A 60 fps game that misses a vblank now and then** (Tekken 3): its
  unfinished picture was shown in between, 1200 outputs for about 1150
  pictures.

An output costs about 1.6 ms here (1.1 ms to write the picture, 0.5 ms
for the flip when it follows the last one that closely). Frame skip auto
and the fixed settings already wait for the game's flip (the display
start being set), or for 9 frames without one. 0042 does the same with
frame skip off, while the game draws outside the displayed area or is
interlaced (gpulib's `frameskip.allow`). A game that draws into the
displayed area is still shown in every vblank it draws in.

| On screen, frame skip off, no frame limit, 1200 frames, 2 runs each | before | 0042 | outputs |
|---|---|---|---|
| Bloody Roar II | 56.08, 56.13 | 59.28, 59.44 (+5.8%) | 1200 -> 600 |
| Bloody Roar II, real BIOS | 54.92, 54.89 | 57.22, 57.00 (+4.0%) | 1200 -> 600 |
| Tekken 3 | 59.56, 59.47 | 61.70, 61.48 (+3.5%) | 1200 -> 1152 |
| Tekken 3, real BIOS | 59.45, 59.50 | 62.00, 62.37 (+4.6%) | 1200 -> 1129 |
| The other 7 scenes | | -0.2% to +0.9% | unchanged (CTR 474 -> 470) |

In real time with sound, frame skip off, Bloody Roar II's fight ran at
54.2 and 53.8 fps before and 55.6 and 55.6 with 0042 (56.7 and 56.7 with
the mono plugin of section 12 as well).

Checks: RAM and VRAM hashes unchanged in the 11 scenes. Nothing changes
with frame skip on auto, X7's default. (Every on-screen number earlier in
this file was measured with frame skip off, so in the 480-line scenes it
includes the outputs that 0042 removes.)

### 2.19 GPU settings changed in the menu apply when the game goes on (0043): a fix

gpu_unai read its settings (`gpu_unai_config_ext`) once, in
`renderer_init()`. A GPU setting changed in the emulator's menu during a
game only took effect the next time the game was started. For "Hi-res
lines" (2.8) that was a bug, not a delay: the video output reads the
setting itself, so the two disagreed. Switched from half to full, the
renderer went on drawing only the even lines of a 480-line frame while
the output showed all 480, and the odd lines were whatever was in VRAM.

`pl_resume()`, which the port calls when the menu closes, now hands the
settings to the renderer again, and gpu_unai's `renderer_set_config()`
copies them and works the mode's settings out again. "Restore defaults"
set `pixel_skip` to 1, which nothing read; it now sets 0.

The benchmark can do what the menu does: `X7_BENCH_MENU_AT=F` with
`X7_BENCH_MENU_SET=half480=0` changes the setting at frame F and calls
`pl_resume()`. Bloody Roar II's fight, Hi-res lines switched to full at
frame 3000, the picture 100 frames later: before, the odd lines differ
from the even lines above them by 192 on average (the sum of the three
colour differences, 0-765: noise); with 0043 by 29, a picture.

### 2.20 "Hi-res width" half: polygons two columns at a time in 512-wide modes (0044): +3.6% to +8.3%, off by default

A setting for the games that are still short of full speed in the 512-
and 640-wide video modes: GPU settings > Hi-res width (full / half),
`halfwidth` in the settings file, `X7_HALFWIDTH=0/1` for benchmarks.

With it on, a shaded or textured polygon span is drawn as [one pixel, if
the span starts on an odd VRAM column] [pairs: the texel is looked up and
lit once, and stored in two columns] [one pixel, if one is left]:

- **Every pixel that was written before is still written**, edges
  included. VRAM stays whole, so the video output, sprites, text,
  screenshots and games that read the frame back need to know nothing.
  (gpu_unai's old pixel skip, which this replaces, did not draw the
  columns a 320-wide screen would drop.)
- **Blending and the mask bit are still worked out per column.**
- **Pairs only where the texture is stretched** (less than a texel a
  column, in u and in v). Text and 2D art drawn texel for pixel, and
  small or far polygons, keep every column; a pair there would drop
  texels. A first version without this rule garbled Bloody Roar II's HUD
  lettering, which is made of textured polygons. In that game's fight
  84% of the textured polygon pixels are still in pairs (56% of the
  spans are left whole, but they are short).
- Flat untextured polygons, sprites and fills are not touched.

| On screen, frame skip off, no frame limit, 1200 frames | full | half | |
|---|---|---|---|
| Bloody Roar II | 59.53 | 63.03 | +5.9% |
| Bloody Roar II, real BIOS | 57.02 | 61.72 | +8.3% |
| Crash Bandicoot 3 | 80.09 | 84.08 | +5.0% |
| WipEout 3 | 76.17 | 79.75 | +4.7% |
| WipEout 3, real BIOS | 78.01 | 81.04 | +3.9% |
| CTR | 90.25 | 93.50 | +3.6% |
| The 5 scenes in other video modes | | | -0.6% to +0.4% |

(Street Fighter EX Plus Alpha is one of the 5: it executes 17% fewer
instructions per frame with the setting, but on screen it is held at
60 fps by the display flip.)

In real time with sound and frame skip on auto, Bloody Roar II's fight
shows 572 and 571 of its 600 pictures, against 542 and 539 with the
setting off.

**Why not more, with half the pixels worked out:** instructions per
frame fall 11% in Bloody Roar II (9.44 M to 8.39 M) but cycles only 6%.
What a pair saves is arithmetic; the cache misses of the texel loads
stay, and they are most of a textured pixel's time on this CPU (no L2).
Prefetching twice as far ahead in the pair loop was worth 0.5%.

Checks: with the setting off, RAM and VRAM hashes of the 11 scenes are
the same as before the change. With it on, the RAM hashes are still the
same in all 11; the picture of a fight differs in about 10% of its
pixels, by the position of a texel's edge.

### 2.21 GTE: RTPS, RTPT and MVMVA in registers, with the DSP accumulators (0049, 0050): up to +4.3%

`gteRTPT` (three vertices: rotate, translate, divide, project) was 8% of
Bloody Roar II's frame, about 150 instructions a vertex. A profile by
instruction (`tools/emu-perf/annotate.py`) showed no single hot spot
except the divide (a tenth of it): the time was spread over the
bookkeeping. The C kept every intermediate in `psxRegs`: MAC, IR and FLAG
were stored as it went, most limits were tested on 64-bit values, and GCC
built `IR * quotient` as a 64x64 multiply.

0049 works a vertex out in registers and stores everything once at the
end, flags included:

- **32-bit arithmetic where it is exact.** `((TR << 12) + sum) >> 12` is
  `TR + (sum >> 12)`, and `sum >> 12` fits 32 bits; limit A is the signed
  overflow of that one addition. `(OFX + IR * q) >> 16` fits 32 bits, and
  the sum left 32 bits (limit F) exactly when that is outside
  -0x8000..0x7fff. The comment in `gte.c` gives the argument for each.
- **The sums stay in a DSP accumulator** (`mult`/`madd`, then `EXTR.W`
  takes the shifted word out), through GCC's `__builtin_mips_*`; plain C
  without the DSP ASE.
- The divide is unchanged, and the originals stay as `gteRTPS_ref` and
  `gteRTPT_ref`.

0050 does the same for MVMVA, the general matrix-times-vector command
(2% of Bloody Roar II's frame): with the 12-bit shift through the same
accumulator form, without it the plain 44-bit sum.

| On screen, frame skip off, no frame limit, 1 run | before | 0049 | 0049 + 0050 | |
|---|---|---|---|---|
| Bloody Roar II | 59.89 | 61.60 | 61.99 | +3.5% |
| Bloody Roar II, real BIOS | 56.85 | 58.84 | 59.30 | +4.3% |
| Crash Bandicoot 3 | 80.01 | 82.14 | 82.53 | +3.2% |
| CTR | 91.27 | 92.92 | 93.01 | +1.9% |
| WipEout 3 | 76.00 | 76.97 | 77.07 | +1.4% |
| WipEout 3, real BIOS | 77.24 | 78.35 | 79.14 | +2.5% |
| Bloody Roar, Street Fighter EX Plus Alpha, Tekken 3 | | | | held at 60 by the display flip |

Instructions per frame: Bloody Roar II 9.44 M to 8.88 M; the scenes held
at 60 on screen execute 3% to 9% fewer (Bloody Roar 8.71 M to 8.07 M).
In an earlier pair of runs Bloody Roar II went from 59.84 to 61.88 with
0049, and from 63.39 to 65.10 with Hi-res width half.

**How it was checked** (all on the console):

- Builds with `-DX7_GTE_SELFTEST` run the original and the new function
  on the same registers at every call and compare all of CP2 and the
  cycle count; a difference prints the inputs and aborts.
- `X7_GTE_FUZZ=N` (with `X7_GTE_FUZZ_ONLY=1` to stop after it) first does
  N random calls: typical values, the full range, values right at the
  limits, and vertices in view. 30 million calls, a third of them without
  any flag: no difference.
- The 11 test scenes in such a build: 13.7 million RTPS, 18.6 million
  RTPT and 14.3 million MVMVA calls from the games, no difference. RAM
  and VRAM hashes of the 11 scenes are the same with and without the
  patches.
- The random calls also run on a PC: the test is a constructor, so
  `qemu-mipsel -cpu 74Kf` with `X7_GTE_FUZZ=N X7_GTE_FUZZ_ONLY=1` does
  them before the emulator proper starts.

**What did not work first:** a fast path that only handled a call without
any limit, and otherwise left everything to the original. It was 5%
*slower*: in Bloody Roar II 98% of RTPT calls set a flag (off-screen and
far vertices), so nearly every call did the work twice. The limits have
to be handled in place.

## 3. Taking these into another PCSX4ALL (or gpu_unai) build

Apply X7's `br2-external/package/pcsx4all/0010-*.patch` to `0035-*.patch`,
`0042-*.patch` to `0044-*.patch`, `0049-*.patch` and `0050-*.patch`
with `git am` (or as Buildroot package patches) on top of X7's 0001-0009, or
port by hand:

| Patch | Needs | Applies to |
|---|---|---|
| 0010 frameskip | nothing | any PCSX4ALL with gpulib |
| 0011, 0018 bench mode | Linux, `perf_event_open` | the r36sx port (`src/port/r36sx/`); the idea ports anywhere |
| 0012 texel prefetch | any CPU with a prefetch instruction | gpu_unai everywhere; tune N per CPU |
| 0013 `jalr` dispatch | MIPS dynarec | PCSX4ALL's MIPS dynarec (RG350, GCW Zero, ...) |
| 0014 GTE `madd` | MIPS32 with DSP ASE for the `-mdspr2` part; the C rewrite is safe anywhere | any |
| 0015 PREF 30 fill | a MIPS core that implements PREF hint 30 | gpu_unai; off unless defined |
| 0016, 0017 DSP lighting | MIPS32r2 + DSP ASE (`lbux`) | gpu_unai; plain C without `__mips_dsp` |
| 0019 scripted input, screenshots | 0011 | the r36sx port's bench mode |
| 0020 crash report | nothing | the r36sx port |
| 0021 cheaper prefetch | 0012 | gpu_unai everywhere |
| 0022 half480 | gpulib (`USE_GPULIB`) | gpu_unai's gpulib interface; the display side (showing each line twice) is in `vout_x7.c`, so another port needs the same few lines in its own video output |
| 0023 half-line fills | 0022 | gpu_unai's gpulib interface |
| 0024 one-pass output | nothing | the r36sx port's `vout_x7.c`; the same idea fits any port that converts 15-bit lines into a buffer and then copies them |
| 0025 packed 4-bit pages | gpulib (`USE_GPULIB`) | gpu_unai's span loop and gpulib interface; needs gpulib's `renderer_update_caches()` calls (uploads, loaded states) |
| 0026 indexed loads | 0025; DSP ASE rev 2 (`-mdspr2` for `gpulib_if.o`) | MIPS only; without `__mips_dsp` the plain C path is used |
| 0027 in-place refresh | 0025 | gpu_unai's gpulib interface |
| 0028 HW register address fix | nothing | PCSX4ALL's MIPS dynarec everywhere (a correctness fix; take it even without the rest) |
| 0029 bench: EXE and RAM dump | 0011 | the r36sx port's bench mode |
| 0030 bench: save a state | 0011 | the r36sx port's bench mode |
| 0031 SB/SH value fix | nothing | PCSX4ALL's MIPS dynarec everywhere (a correctness fix; take it even without the rest) |
| 0032 bench: write the profile | 0011 | the r36sx port's bench mode; only matters for profile-gathering builds |
| 0033 output without spills | 0024 | `x7_line15.h` works in any MIPS32r2 output path; the DSP part needs `-mdspr2` and a DSP r2 CPU (else the plain C conversion is used) |
| 0034 4-bit sprites | nothing | the DSP part needs `-mdspr2` on the file that includes `gpu_inner.h` (`gpulib_if.o` here), else the plain C index loads are used |
| 0042 frame skip off: one output per flip | nothing | any PCSX4ALL with gpulib; it pays where an output is expensive (a picture that is converted or scaled in software) |
| 0043 GPU settings apply when the menu closes | 0022 (it names half480); the bench part needs 0011 | gpulib builds of gpu_unai: the settings were only read in `renderer_init()` |
| 0044 Hi-res width: polygons in pairs | 0043, and 0012/0021/0025-0027 for the loop it copies | any gpu_unai; it only pays in 512- and 640-wide modes |
| 0050 GTE: MVMVA in registers | 0049 | as 0049 |
| 0049 GTE: RTPS, RTPT in registers | 0014 for its context in gte.c; the bench part needs 0011 | any PCSX-derived gte.c (PCSX-ReARMed's is a relative); the DSP part needs `-mdsp`, the rest is plain C |
| 0035 bench: commands first | 0011 | the r36sx port's bench mode: X7's frontend commands are read before bench mode returns from `pad_update()` |

Before enabling the DSP or PREF 30 parts on another console, check the CPU:
`/proc/cpuinfo` must list `dsp` (ideally `dsp2`) under "ASEs implemented",
and the kernel must save DSP state (Linux does on such CPUs). Ingenic JZ47xx
chips (RG350, GCW Zero) are MIPS32r2 **without** the DSP ASE: they keep the
C paths, and 0012/0013 still apply.

How to check a port, the same way as here: build, run the same save states
with bench mode before and after, and compare the RAM/VRAM hashes (must be
identical) and the frame rates (several runs each).

## 4. Where the time goes now (CTR, slot 0)

| | Before | After |
|---|---|---|
| Recompiled game code | 29.5% | 32.0% |
| `gpuPolySpanFn<161>` (4-bit texture, Gouraud) | 26.0% | 24.0% |
| Polygon setup (`gpuDrawPolyGT`) | 4.3% | 5.2% |
| GTE (`gteRTPT`, `gteRTPS`) | 6.0% | 6.7% |
| Dynarec dispatch loop | 5.1% | 3.8% |
| Fill (`gpuClearImage`) | 2.5% | 1.1% |
| SPU (`do_samples`) | 2.6% | 2.5% |

(Shares of a smaller total afterwards: the frame takes 15% fewer cycles.)
Remaining ideas, not done: the GTE's flag handling and the display path: showing every frame
costs about 10% (CTR slot 0: 86.9 fps headless, 78.3 fps drawing to the
screen).

After 0027, Bloody Roar II drawn to the screen spends 19% in recompiled
code, 13% in the plain 4-bit span and 7% in the lit one, 9% in
`vout_update`, 7% in `gteRTPT` and 6% in polygon setup. Leads, each
measured only as far as stated:
- The dispatcher (`loop_from_block`, 2-3.5%) spends over half its samples
  waiting on its block-table load: the table is indexed by PS1 address,
  spread over megabytes. Block linking as tried (2.13) still does that
  load to check the target is valid, so it didn't help; only links that
  are undone when code is cleared would skip it.
- Drawing to the screen (Tekken 3 from the same saved scene, 91df711a,
  hardware scaling): 62.9 fps headless, 57.4 on screen. On screen,
  `vout_update` takes 8.6% of the samples and the flip (kernel time under
  `x7_present`) about 0.9%; the frame grows by 0.96 M instructions and
  1.06 M cycles, so the output loop runs near 0.9 instructions a cycle and
  is limited by its instruction count, not by the write-combined stores.
  That is 15.6 instructions per 32-bit word for 512 x 240 pixels: GCC
  spills the 8-word unrolled `native_line15_fb` loop to the stack. The
  conversion itself needs 8 (3 shifts, 3 ANDs, 2 ORs), or 6 with the DSP
  r2 halfword shifts (`shll.ph`/`shrl.ph` need no masks for red and blue).
  0033 does that (2.16).
- Why PCSX-ReMIPSed loses less on screen (section 9) isn't a cheaper
  conversion: ReARMed converts every frame even when nothing is shown, so
  its headless number already includes it, and with hi-res downscaling it
  sends a 512-wide picture out as 320 columns where PCSX4ALL sends 512.
- Stack spills in the other hot functions (samples on `sp` loads and
  stores, from the Tekken 3, Crash 3 and Street Fighter EX profiles): the
  span loops (27-30% of a 3D frame) have none. Polygon setup does:
  `gpuDrawPolyGT`'s per-line loop spends 29 of its 102 instructions on the
  stack, because the indirect call to the span function leaves too few
  callee-saved registers (17-23% of the samples of `gpuDrawPolyGT`, `FT`
  and `G`, about 1-1.5% of a 3D frame). The GTE's `RTPT`, `RTPS` and
  `NCCT` spend 5-19% of theirs (about 0.5%).
- Street Fighter EX polls the GPU status register in its menus (at 214
  fps): `psxHwRead32`, `GPU_readStatus` and `psxRcntRcount` take 5.6% of
  those frames. Reading GPUSTAT without C changed nothing measurable
  (2.13), and its fights don't poll. Profile the scene that matters before
  trusting a share: the 23% sprite figure behind 2.17 came from the same
  menus, and only helps games that draw 4-bit sprites while playing.
- Hardware divides: about 1% of the frame, in polygon setup (edge and
  texture slopes) and in the GTE's perspective divide (11% of `gteRTPT`).
  A reciprocal table would change results unless it reproduces the divide
  exactly.
- 4-bit pages stored one byte per texel would take 4 more instructions out
  of the span loop (no nibble shift and mask) at twice the cache footprint
  (64 KB a page); untested.
- 8-bit packed pages: at most 4.7% of a frame in the test scenes.
- Crash 3 and CTR re-copy about two pages a frame because the drawing area
  moves over texture pages; tracking the drawn rectangle instead of the
  whole drawing area would avoid most of it.

## 5. Outside the emulator (X7 system; not changed)

Measured during the same benchmarks; each is a system decision.

- **TLB refills, about 8% of the emulator's cycles.** Counting cycles in
  kernel mode only (bench event `cycles_k`) gives 7.96% (CTR) and 7.76%
  (Crash 3) of all cycles, while the process makes almost no system calls
  (2 of 989 ticks were system time), takes no alignment or emulation faults
  and one page fault in 600 frames. What is left is the software TLB refill
  handler: the 74Kc has 32 TLB entries of 2 x 4 KB, 256 KB in all, and one
  frame touches the framebuffer's 240 rows of 2 KB (60 entries), texture
  pages, PS1 RAM and the dynarec's code. X7's kernel has no huge pages, but
  `CONFIG_HAVE_PAGE_SIZE_16KB=y`: 16 KB pages would give the TLB 4x the
  reach for every program. **Tested on the console (2026-12-19):** X7's
  own kernel with only `CONFIG_PAGE_SIZE_16KB` changed gives PCSX4ALL
  +2.4% to +6.3% headless (+4.1% on average over the 12 suite scenes),
  +2.8% to +4.0% on screen and +0.3% to +5.1% in the 2D games, with
  identical RAM and VRAM hashes. It boots and runs X7's frontend and
  every RetroArch core tried, which gain more (+1.8% to +15%: the Neo Geo
  core +15.1%, picodrive +12-14%, snes9x2005 +4% to +14% (Yoshi's Island
  +12%; its 1-1 cave goes from 52.6 to 58.9 fps on screen), gpsp +10%); every
  ELF on the console is aligned for it. The cost is about 6 MB of free
  memory, enough that King of Fighters '98 no longer fits.
  **In X7Game `main` since `ad37164`**, together with the Neo Geo ROM
  cache that lets King of Fighters '98 fit again (FBA-NEOGEO-ROM-CACHE.md).
  Details in KERNEL-PERF.md. Siarhei Volkau's own SF3000 config moved to
  16 KB pages on the same CPU.
- **A kernel worker uses about 2.6% of the CPU, also while a game runs**
  (`kworker/0:*-events_freezable`). Two periodic jobs in X7 run on that
  workqueue: the SD card-detect poll (the boot card's node has
  `broken-cd`, so the MMC core rescans it every second) and the polled
  shift register for the 12 main buttons (every 16 ms, about 84 µs of
  busy-waiting each time with the driver's default timings). Neither adds
  up to 2.6% on paper. KERNEL-PERF.md has a test that tells them
  apart at runtime (the input poller's `poll` interval in sysfs) and a
  draft for the SD side (`non-removable`).
- **Showing each frame now costs about 13% in the heaviest games**
  (Bloody Roar II: 52.1 fps headless, 45.4 drawn to the screen, with 0024;
  it was 18.5% before 0024). X7 already maps the framebuffer
  write-combined: `S32x7display` sets `hc16xx_gma_fb.mmap_wc=1` by default
  (`fb_writecombine=1`, since X7 commit `b7545eb`). Measured with 0023:
  Bloody Roar II 42.45 fps with it, 40.11 without; Tekken 3 51.84 and 49.70.
  X7 also found that this mapping loses some stores on the R36SX (X7 commit
  `1be7e3d`), so its frontend opts out; emulators hide it by redrawing every
  frame. KERNEL-PERF.md has a cached view of the framebuffer that is
  written back at each page flip, but it needs a data cache without
  aliases, and the R36SX's 74K (rev 2.3) keeps them even with 16 KB pages
  (a CPU erratum the kernel checks), so it can't be used on this console.
- **CPU clock: not an option.** X7 caps the CPU at 900 MHz (`nzclk=900`;
  the stock clock is 1188 MHz, per dmesg) because the FPU is unreliable at
  1188 MHz (stores come out corrupted). X7's `mkx7boot.py` refuses boot
  arguments without `nzclk=900`.

## 6. Notes for whoever continues

- **Power during long runs: use both USB-C ports.** The OTG cable to the PC
  does not charge the R36SX (`charger=0`, battery status `Discharging`;
  this console went from 40 % to 34 % during the game sweep). A charger in
  the DC port at the same time charges it (`charging=1 charger=1` in
  `/run/x7-battery.state`, kernel status `Charging`) while the serial shell
  keeps working; no USB disconnect or reset was logged when the charger
  went in. Not tried: the USB network link while charging. Compare builds
  measured in the same charger state.
- **Charging is not enough for hours of benchmarking, and the shown
  percentage hides it.** With the charger in, this console still ran flat
  during back-to-back benchmarks (the rest of the 53-game sweep, the boot
  checks and part of a suite run), while
  `/run/x7-battery.state` kept showing `percent=36 charging=1`. x7-hwmon's
  `percent` only moves up while a charger is connected (so the cable's
  voltage step cannot jump it), so a charger that supplies less than the
  benchmark draws shows a steady number while the battery empties. Watch
  `percent_raw` instead (the kernel's single-sample level; it reads high on
  the charger). `x7pcsx.py sweep` and `suite` read `percent_raw` before
  every game or scene and stop below 20 %, or below 30 % on the charger
  (`--min-battery`; `suite --no-battery-check` turns it off). Not measured:
  the charger's current or how much a benchmark draws, so whether a
  stronger charger keeps up is open. Give the console breaks to recharge
  between long runs.
- HARDWARE.md (USB) and PERF-HARNESS.md have the same OTG/DC notes.
- Bench a candidate with the suite and keep it only with identical hashes
  in every scene and every run separated from the build before.
- Don't compare a real-BIOS run with an HLE run of a scene that plays from
  boot. The BIOS boot intro shifts everything the input script does, so the
  two runs play different parts of the game (different RAM hashes), and
  their frame rates don't compare. Use save states for that comparison.
- `Makefile.r36sx` has no header dependencies: after editing a header,
  rebuild from scratch.
- A save state must be loaded from inside the frame loop (bench mode loads
  it at vsync `X7_BENCH_LOAD_AT`); loaded before `psxCpu->Execute()` the game
  hangs. Some states only resume from certain vsyncs (Crash 3 slot 1 at 300).
- The counters: the kernel gives each event the highest free counter. Put
  odd-counter events (L1 misses, raw `r8x`) first, or cycles and
  instructions take the odd counters and the rest is multiplexed (the
  bench prints `<name>_running` when it was).

## 7. Which games are heavy: every game on the card, played by script

The blind input script (section 1.1) on all 53
PS1 games on the developer's card, build fd3725f7 (all of section 2),
7200 frames after 300, frame rate with no frame limit, and the slowest
300 frames of each. The last column says what the saved pictures show,
where checked. Below 60 means the game cannot hold full speed there.

| Game | Average fps | Slowest 300 frames | What the slowest part is |
|---|---|---|---|
| Bloody Roar II | 44.6 | 34.2 | a fight, 512x480 |
| Tekken 3 | 53.0 | 43.7 | a fight, 368x480 |
| Need for Speed III | 79.9 | 48.7 | the animated Game Setup menu (the script stayed in the menus) |
| Bloody Roar | 62.1 | 53.3 | a fight |
| Wipeout 3 | 79.0 | 56.9 | a race, 512 wide |
| Street Fighter EX Plus Alpha | 94.1 | 57.0 | a fight |
| Street Fighter EX2 Plus | 126.6 | 59.4 | |
| Crash Bandicoot: Warped | 125.2 | 59.7 | |
| Silent Hill | 97.9 | 61.2 | |
| Ape Escape | 99.3 | 61.6 | a level |
| Tekken 2 | 84.0 | 71.0 | a fight |
| CTR | 89.7 | 70.2 | |

Games drawn in a 480-line mode (Bloody Roar II, Tekken 3) are the heaviest:
gpu_unai draws all 480 lines. Role-playing games (Final Fantasy VII-IX,
Tactics), Grand Theft Auto 1-2 and the 2D games averaged 128-304 fps.

The suite then gained five of these, from boot with the generic script
(Bloody Roar II, Tekken 3, Bloody Roar, Street Fighter EX Plus Alpha,
Wipeout 3), next to the three save states.

## 8. Games that do not start without a BIOS (HLE)

The developer's card has no PS1 BIOS, so PCSX4ALL uses its HLE BIOS
("Expect incompatibilities"). Five of the 53 games failed the same way
with X7's stock binary and with every build here, so none of this comes
from the changes above:

| Game | What happens |
|---|---|
| Need for Speed: V-Rally | the emulator crashes at once: stack overflow, `biosInterrupt()` and `recExecuteBlock()` calling each other (an IRQ taken again inside its own handler). Acknowledging the root-counter IRQ before its handler is not enough; it then recurses through the vsync path |
| Need for Speed: High Stakes | never draws a frame |
| Street Fighter Alpha 3 | stops after 149 frames |
| Tony Hawk's Pro Skater | stops after 89 frames |
| Need for Speed II | stops after 533 frames |

Also seen: CTR from boot says the memory card in slot 1 is full, on a
freshly created card. All of these probably work with a real BIOS in
`/share/bios`. A BIOS went on the card later, but these five weren't
tried with it one by one. The proper fix is
a more faithful HLE BIOS interrupt path; newer PCSX-ReARMed HLE BIOS code
is a likely source.

## 9. PCSX-ReMIPSed: PCSX4ALL's recompiler in PCSX-ReARMed

[X7-Game/PCSX-ReMIPSed](https://github.com/X7-Game/PCSX-ReMIPSed) is a
fork of libretro's PCSX-ReARMed. It adds PCSX4ALL's MIPS recompiler as a
new dynarec (`DYNAREC=mipsrec`, core `pcsx_remipsed_libretro.so`) and
ports the renderer changes above to ReARMed's gpu_unai
(`GPU_UNAI_MIPS74K=1`). The point is RetroArch's features (save states,
rewind, achievements) and ReARMed's HLE BIOS and per-game fixes, at close
to PCSX4ALL's speed.

Same scene in both emulators, on the R36SX: bench mode saved a state of
each from boot with the same scripted input (0030, and the same option in
the libretro runner), then 1800 frames were timed from the state with no
input. Real BIOS. ReMIPSed ran in X7's own RetroArch through `x7-bench`,
with ReARMed's options set like X7's PCSX4ALL (dithering, reverb and
interpolation off, fast lighting on, hi-res downscaling on, PS1 clock 50,
CD read-ahead 0). X7's hardware scaling (`fb_hwscale`) was on for both.

| fps | PCSX4ALL headless | PCSX4ALL on screen | ReMIPSed headless | ReMIPSed on screen | on screen vs PCSX4ALL |
|---|---|---|---|---|---|
| Bloody Roar II * | 56.8 | 51.3 | 51.1 | 49.5 | -3.5% |
| Tekken 3 * | 69.4 | 58.9 | 60.5 | 57.1 | -3.1% |
| Wipeout 3 | 78.0 | 72.9 | 72.4 | 71.5 | -1.9% |

\* The fighting games pick a random stage and opponent, and the two
emulators' timing differs, so their scenes are similar, not the same.
Wipeout 3 is the same race in both.

These were measured before 0033 (2.16), which made PCSX4ALL's output
cheaper. PCSX4ALL's Tekken 3 on screen (58.9) is also the display's
refresh, not its speed: a game that draws every frame can't flip faster
than the panel refreshes (2.16), so ReMIPSed's gap there is at least the
3.1% shown.

- Headless, ReMIPSed is 7-13% behind. Much of that is frame conversion:
  ReARMed converts every frame to RGB565 even when nothing is shown,
  PCSX4ALL only when it draws (in one pass into the framebuffer, 2.10).
  On screen both pay for it, and drawing costs PCSX4ALL 6.5-15% against
  1-6% for RetroArch's x7fb driver.
- The pictures differ in the 480-line games: ReARMed's hi-res
  downscaling skips columns as well as lines (to 320x240), PCSX4ALL's
  half-line mode keeps all 512 columns.
- RetroArch itself costs 1-3% over the bare libretro runner.

### 9.1 In X7 Game, and its frame skip

Since the table above, ReMIPSed got the GTE sums of section 2.21 and the 4-bit
sprite loop of patch 0034 as well (`a7d86ba1`, `fafd0558`). Headless, with the
real BIOS: Bloody Roar II's fight +5.2%, Tekken 3 and Crash Bandicoot 3 +2.3%,
Street Fighter Alpha 3 +10.7%, Castlevania - Symphony of the Night +4.4%.

X7Game `main` ships ReMIPSed as a second PlayStation core next to
PCSX4ALL (package `libretro-pcsx-remipsed`), with the picture held at 4:3.

Without frame skip, Bloody Roar II's fights run at 53 fps in it, and the
sound crackles: RetroArch plays sound at the console's real rate, so a
core running at 53 of 60 frames a second leaves its sound buffer short.
Measured in X7's RetroArch in real time with sound, the same fight from a
saved state with scripted buttons, 2400 frames per run:

| Frame skip | Game speed | Sound dropouts per 2400 frames | Sound delay RetroArch adds | Longest freeze (frames) |
|---|---|---|---|---|
| off | 53.1 fps | 217–244 | none (X7's 64 ms) | – |
| auto, interval 3 (ReARMed's default) | 59.4 fps | 2 | 192 ms | 7 |
| auto, interval 2 | 59.5 fps | 1 | 160 ms | 5 |
| auto, interval 1 | 59.5 fps | 1 | 128 ms | 3 |
| auto with a threshold (33–50%), interval 1–2 | 59.4–59.6 fps | 1–2 | 128–160 ms | – |

- Every automatic setting fixes the sound and draws the same number of
  frames (about 25 a second against 52 with frame skip off). The interval
  only sets how many frames can be skipped in a row, and the core asks
  RetroArch for (4 + 2 x interval) frames of sound buffer. Interval 1 is
  the shortest delay and the shortest freezes, and still enough for full
  speed here.
- Skipping a frame saves ReMIPSed only about 3.5 ms: most of its 18.6 ms
  goes to the CPU and sound emulation, which can't be skipped. A lower
  emulated CPU clock (`psxclock` 45 or 40) saved only 0.3 ms.
- So ReMIPSed's builds default to frame skip `auto` with interval 1
  (`063378cd`, under `MIPSREC` only), and X7's starting core options
  (`retroarch-core-options.cfg`) say the same. RetroArch keeps a value a
  player already saved, so the new default only reaches fresh installs.

The sound dropouts were counted with `tools/emu-perf/lrbench/fsmeter.c`:
a pass-through core in front of ReMIPSed and an `LD_PRELOAD` library that
wraps ALSA's `snd_pcm_writei()` and `snd_pcm_recover()`: in RetroArch's
blocking ALSA output an underrun comes back as `-EPIPE` and is recovered
there.

## 10. PCSX4ALL's settings and frame skip (2026-12-20)

With 0010-0035 on the 16 KB kernel, on screen. The question was whether
any of PCSX4ALL's settings, or its frame skip, gives more than X7's
defaults: frame skip auto, SPU updates twice a frame and forced XA
updates (`Makefile.r36sx`), CPU cycle multiplier 2.0, reverb and
interpolation off, fast lighting, no dithering, half-line mode on.
**Nothing does.**

Speed with no frame limit and frame skip off, median of 2 runs:

| Change from X7's defaults | Bloody Roar II | Tekken 3 | |
|---|---|---|---|
| none | 56.54 fps | 59.72 fps | |
| CPU cycle multiplier 2.3 (`CycleMultiplier 250`) | 56.31 | 59.80 | 23 of 1200 frames not drawn in Bloody Roar II |
| CPU cycle multiplier 3.0 (`300`) | (draws every other frame) | 59.83 | the game no longer finishes a frame in time |
| SPU updates once a frame (`SpuUpdateFreq 0`) | 57.26 (+1.3%) | 59.69 | changes the game's timing (other RAM hashes) |
| Forced XA updates off (`ForcedXAUpdates 0`) | 56.50 | 59.71 | identical hashes |

Tekken 3 is held by the display's refresh in every case.

Frame skip, measured in real time with sound (pcsx4all.cfg's frame limit
and frame skip, the ALSA output), Bloody Roar II's fight, 1200 frames per
run, 2 runs each:

| Frame skip | Game speed | Game pictures shown | ALSA underruns per run |
|---|---|---|---|
| **auto (X7's default)** | 59.4–59.9 fps | 26.7 of 30 a second | 2–4, at the start |
| off | 54.7–54.8 fps | all 30 | 4 |
| fixed 1 | 59.9–60.0 fps | 15 a second | 2 |
| fixed 2 (no frame limit) | – | 10 a second | – |

The "off" row is from before 0042 (section 2.18): with it, and the mono
plugin of section 12, off runs at 56.7 fps.

- **Bloody Roar II makes 30 new pictures a second**: in 1200 frames it
  moves the display start 600 times, which is when gpulib decides whether
  to skip. Each picture is on screen for two refreshes, so 30 a second is
  the most any setting can show.
- **Auto skips the minimum.** Skipping one picture saves about 21.6 ms of
  work (no frame limit: 56.24 fps with every picture, 80.84 skipping every
  other one, 89.83 skipping two of three). At 56.24 fps a picture takes
  35.6 ms against the 33.3 ms full speed allows, so about 2.2 ms has to
  come back per picture: about 10% of the pictures skipped. Auto skipped
  66 of 600 (11%).
- **Fixed skip throws away pictures for nothing**: it skips every other
  picture (or two of three) even when the game would keep up without.
- **The sound holds up in every mode.** With `iTempo` on (X7's default),
  the SPU makes extra samples while the sound buffer is less than half
  full, so a slow game stretches its music instead of crackling. With
  frame skip off the music plays about 9% slower.
- **Drawing is about 60% of Bloody Roar II's frame time**, even with
  half-line mode. More speed for this game has to come from gpu_unai, not
  from settings.

How it was measured: bench mode with `X7_BENCH_REALTIME=1` (a ten-line
switch in the fork's local history, not in X7's patches: bench mode keeps
pcsx4all.cfg's frame limit and frame skip instead of turning them off)
and `X7_BENCH_AUDIO=1`. ALSA underruns were counted with fsmeter's
`LD_PRELOAD` library (`FSM_ALSA_REPORT=1`), which wraps `snd_pcm_prepare()`, which PCSX4ALL's ALSA output calls
to recover from one, and `_exit()`, which bench mode leaves through (so
the count can be printed). The skip decisions and drawn words were
counted with temporary counters in gpulib's `decide_frameskip()` and
`do_cmd_buffer()`.

## 11. Showing something for a skipped picture: rough draw and blend (tried, not kept)

When auto frame skip drops a picture, the one before it stays on screen
twice as long. Two ways to show something in its place were prototyped as
an opt-in setting and measured like section 10's frame skip table (real
time, sound on, Bloody Roar II's fight, 1200 frames, 600 pictures, 2 runs
each):

| Skipped pictures | Game speed | Pictures not shown | What it costs |
|---|---|---|---|
| hold the last one (plain skip) | 59.5–60.0 fps | 73 and 78 of 600 (13%) | |
| rough draw | 59.5 fps | 10 and 13 (2%) | about 270 of the 600 are drawn rough (45%) |
| blend of the neighbours | 59.1–59.9 fps | 98 and 106 (17%) | every picture 33 ms later; fast motion shows double |

- **Rough draw** draws the late picture on half as many lines again (every
  fourth line of a 480-line picture, every other line of a 240-line one)
  and doubles them, instead of not drawing it. That saves 5.5 ms of the
  21.6 ms a Bloody Roar II picture takes to draw, a quarter of what a skip
  saves, so it is needed about four times as often: nearly half the
  pictures come out blocky, and small text is hard to read on them. In a
  240-line game it saves less: 1.5 ms a frame in CTR (93.6 fps with every
  picture full, 108.5 with every picture rough).
- **Blend** shows the mean of the pictures before and after the dropped
  one. The picture after doesn't exist yet, so everything has to be shown
  one picture (33 ms) late, all the time. Keeping a copy of each picture
  and mixing costs more than it saves (0.86 ms a picture for the copy,
  3.2 ms for a mixed one), so more pictures are dropped, and a mean of two
  pictures is not motion: a fighter who moved shows up twice, half as
  strong.
- **Tekken 3** (60 pictures a second) skipped 14 of 1200 with plain skip:
  there is next to nothing to fill.

Neither is in X7's patches. What does help the same pictures is cheaper
work around the game (section 12).

## 12. What a frame costs around the game: sound and the screen (2026-12-21)

Looking for the time the fills of section 11 were meant to buy, the same
fight was run with every picture drawn and shown once and no frame limit:

| Bloody Roar II's fight, 1200 frames | fps | ms a frame |
|---|---|---|
| no sound | 59.73 | 16.74 |
| sound straight to the card (`ALSA_NAME=hw:0,0`) | 57.97 | 17.25 |
| sound through X7's default device, as it was | 56.4–56.6 | 17.70 |
| sound through X7's default device with the `x7mono` plugin | 57.7–57.8 | 17.32 |

So the game is within half a percent of full speed, and sound output took
1 ms of every frame. 0.44 ms of that was alsa-lib's `route` plugin doing
X7's mono mix; X7 now does the mix in a plugin of its own that takes
0.02 ms, for every program that plays sound (EMULATOR-PERF.md, "Sound").
At X7's settings (real time, frame skip auto) the fight then drops 56 and
58 of its 600 pictures instead of 74 and 81.

What is left of the 1 ms: about 7 ALSA system calls per SPU update (a
profile puts 0.13 ms a frame in the kernel and 0.10 ms in libasound), and
the SPU making extra samples because the game is under full speed in this
test (`iTempo`). Cutting PCSX4ALL's calls from 4 to 2 per update gained
nothing measurable.

The screen: one output is 1.1 ms for writing the picture into the
display's buffer, and 0.04 ms for the flip when each picture is new. To
take the write away, the display would have to show PS1 VRAM directly
(kernel and emulator work; not tried).

Looked at again on 2026-12-22, the sound side has nothing left worth
taking in the emulator: of the 0.5 ms above, about 0.26 ms is the SPU
making extra samples because this test runs under full speed, which goes
away at full speed; the rest is 0.13 ms in the kernel and 0.10 ms in
libasound for about 14 calls a frame. Halving PCSX4ALL's calls gained
nothing measurable, and neither did `SpuUpdateFreq` (section 10).

## 13. Where a textured polygon's time goes, by instruction (2026-12-22)

`x7pcsx.py bench --profile` keeps the samples per address, and
`tools/emu-perf/annotate.py PROFILE DISASM FUNCTION` prints them next to
the instructions (DISASM is `objdump -d --no-show-raw-insn` of the same
build). For the most used span function in Bloody Roar II's
fight (4-bit texture, no lighting, Hi-res width half):

| Part of `gpuPolySpanFn` | Share of its samples |
|---|---|
| the pair loop (22 instructions a pair) | 53% |
| the plain loop (first and last pixels, spans kept whole) | 28% |
| entry and set-up, before any pixel | 14% |

- **The loops wait for their two loads.** In the pair loop 29% of the
  samples sit on the colour-table load (`lhx`) and the branch on its
  result, and 5% on the shift after the texel load (`lbux`). In the plain
  loop the instruction after the texel load alone has 33%: that is the
  first texel of a span, which the span's own prefetch (4 pixels ahead)
  cannot cover.
- **Entry costs as much as several pixels.** The first instruction of the
  function has 4% of its samples: the call through a function pointer,
  and the function's code not being in the instruction cache (13 000
  instruction-cache misses a frame).

Tried from that, and not kept: asking for the next line's first texel and
for the next line's first screen pixels one line ahead, in the per-line
code of the textured rasterizers. Bloody Roar II on screen, 2 runs each:
texel -0.1%, screen line 0.0% and +0.5%, both together 0.0% at full width
and +1.3% at half width. Within the noise of a run at full width, so it
stays out.

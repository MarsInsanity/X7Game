# Kernel findings from the emulator work: 16 KB pages, a cached framebuffer view, SD polling

From the PCSX4ALL speed-up work on the R36SX (PCSX4ALL-PERF.md,
EMULATOR-PERF.md). **16 KB pages are in X7Game `main`** since `ad37164`
(section 1). The other two are drafts in `perf-drafts/`, written against
X7Game branch `kernel-22d03eeb` (commit `fb97611`, kernel linux-hichip
`22d03eeb`). Neither has run on a console, and 03 can't work on the
R36SX (section 3).

| File | What it changes | Expected gain | Risk |
|---|---|---|---|
| (in `main`, `ad37164`) | `linux-x7.fragment`: 16 KB pages. **In X7Game `main` as ad37164** (with the Neo Geo cache fork, 54fd55d) | **Measured: +2.4% to +6.3% headless (12 scenes, +4.1% on average), +2.8% to +4.0% on screen, +0.3% to +5.1% in 2D games, +1.8% to +15% in RetroArch cores**, identical results; costs ~6 MB of RAM (KOF '98 fits only with the Neo Geo ROM cache) | Medium: every program and driver runs with a new page size. Booted fine; RetroArch cores, the 37 ports (26 run, 11 lack game data) and all 118 ELF files checked; `main`'s exact kernel passes check-kernel-config.sh and boots (same emulation results); kexec is untested on 16 KB, since the console's 0.5.0-rc1 system has no kexec yet |
| `x7game-02-tf1-non-removable.diff` | `x7game-r36sx.dts`: TF1 `broken-cd` → `non-removable` | Small. The 2.6% kworker may be the button poll instead; section 2 has a test that tells them apart | Low |
| `x7game-03-gma-cached-view-patch.diff` | adds `patches/linux/0022-...patch` (the patch itself is next to it) | A few percent at most: showing frames now costs PCSX4ALL ~13% (Bloody Roar II: 52.1 fps headless, 45.4 on screen), and only part of that is the stores. Main benefit: it can't lose stores like write-combining | **Can't work on the R36SX**: its 74K (rev 2.3) keeps cache aliases with 16 KB pages too (section 1), so the view stays off |
| (no patch) `mmap_wc` | already on in X7 since `b7545eb`; see section 4 | Already counted in every on-screen figure | It loses some stores (`1be7e3d`) |

The drafts are in `perf-drafts/`. Apply one in the X7Game checkout with
`git apply docs/perf-drafts/x7game-0N-....diff`; they apply together, in
any order.

## Why these three

PCSX4ALL on the R36SX (900 MHz MIPS 74Kc, one core) spends its time like
this in the two heaviest games we found (Bloody Roar II, Tekken 3):

- Drawing (gpu_unai): 60–65% of the frame.
- Showing the frame: about 13% of the frame rate in Bloody Roar II (52.1
  fps headless, 45.4 drawn to the screen). That's after PCSX4ALL's own
  output loop was made one-pass (it was 18.5%), and with X7's
  write-combined mapping, which is on by default (section 4). What remains
  is mostly memory traffic: 245 KB of VRAM read and 245 KB of screen
  written per frame.
- TLB refills: about 8% of all cycles with 4 KB pages. The 74K's TLB has 32
  entries (each maps two pages): 256 KB of reach with 4 KB pages, 1 MB with
  16 KB pages. PS1 RAM (2 MB), VRAM (1 MB), the dynarec's code cache and the
  framebuffer don't fit in 256 KB.
- A kworker on `events_freezable` used about 2.6% of the CPU all the time,
  even in menus. It hasn't been identified yet (section 2).

The emulator-side work is in the PCSX4ALL fork (half-line mode, cheaper
texel prefetch, see `PCSX4ALL-PERF.md`). This file is the kernel's part.

## 1. 16 KB pages (in `main` since `ad37164`)

Two fragment lines, `CONFIG_PAGE_SIZE_16KB=y` and
`# CONFIG_PAGE_SIZE_4KB is not set`. `check-kernel-config.sh` then fails the
build if olddefconfig drops them.

Checked so far:

- The whole series (X7's 21 patches + 0022 on `22d03eeb`) builds with 16 KB
  pages: full `vmlinux`, X7's `linux.config` + fragment. The only warnings are
  three unused variables in `clk-hc16xx.c`, which these drafts don't touch.
- Every ELF file in `rootfs.squashfs` of `dev-a1ae63a` (71 files) has LOAD
  alignment 0x10000, so none needs 4 KB pages. Programs on `/share`
  (ports, extra emulators) were not checked; see the test.
- X7's kernel patches: the AVP RPC mailbox allocates its message buffer with
  `__get_free_page()` and clears `PAGE_SIZE`, which stays consistent.
  `nzeus-ram.c` frees the AVP area with `free_reserved_area()`, which rounds
  to pages itself; its start (0x030bf000) is not 16 KB aligned, so 4 KB less
  is freed. The framebuffer (1228800 bytes) is a multiple of 16 KB.
- PCSX4ALL's dynarec maps PS1 memory at fixed addresses
  (`src/recompiler/mips/mem_mapping.c`) in 64 KB steps and refuses to start
  only with pages over 64 KB, so 16 KB is fine. Its other buffers come from
  plain `mmap` and `malloc`.
- SiarheiVolkau's `sf3000_defconfig` uses 16 KB pages on the same CPU since
  `c9aec1f9c8` (for cacheable DRM framebuffers).

### Tested on an R36SX, 2026-12-19

X7 `main` at `6c6cf63` (the 0.5.0-rc1 system the console ran), its kernel
rebuilt with only these two lines added (the 4 KB and 16 KB `.config`s
differ only in `PAGE_SIZE` and `PAGE_SHIFT`), packaged by `mkx7boot.py`
with the console's own boot arguments, and copied over both kernel files
in `cubegm/` (the 4 KB ones kept in `x7game/kernel-4k/`).

- It boots: the frontend, `x7-padd`, the USB shell and `x7-remoted` start,
  dmesg has no new errors, "Total pages: 8116" (16 KB each), MemTotal
  119072 kB, MemAvailable 96 MB at the menu.
- Every ELF file on the console (72, root file system and `/share`) has
  LOAD alignment of at least 16 KB.
- **The data cache still has aliases.** dmesg prints "Primary data cache
  32kB, 4-way, VIPT, cache aliases" with 16 KB pages too: the console's
  74K is PRId `0001974c` (rev 2.3), and `alias_74k_erratum()` in
  `arch/mips/mm/c-r4k.c` marks every 74K up to rev 2.4 as aliasing (those
  don't update the cache tags on a virtual miss with a physical hit). So
  draft 03 can't turn on here, and 16 KB pages gain only the TLB reach.
- PCSX4ALL `perf` (build `65a11708`), the same build and scenes as with
  4 KB pages, RAM and VRAM hashes identical in every scene:

| Headless, 1200 frames | 4 KB | 16 KB | |
|---|---|---|---|
| Crash 3 | 79.64 | 82.37 | +3.4% |
| CTR, slot 0 | 90.96 | 93.15 | +2.4% |
| CTR, slot 1 | 76.76 | 79.98 | +4.2% |
| Bloody Roar II | 58.60 | 61.65 | +5.2% |
| Bloody Roar | 64.32 | 66.59 | +3.5% |
| Street Fighter EX Plus Alpha | 70.44 | 73.15 | +3.8% |
| Wipeout 3 | 76.91 | 79.85 | +3.8% |
| Tekken 3 | 67.87 | 71.90 | +5.9% |
| Bloody Roar II, real BIOS | 55.59 | 58.99 | +6.1% |
| Tekken 3, real BIOS | 68.42 | 72.71 | +6.3% |
| Bloody Roar, real BIOS | 71.23 | 73.39 | +3.0% |
| Wipeout 3, real BIOS | 78.55 | 80.66 | +2.7% |

| On screen, 1800 frames from a saved scene (build `1d9b6543`) | 4 KB | 16 KB | |
|---|---|---|---|
| Bloody Roar II | 53.46 | 55.60 | +4.0% |
| Wipeout 3 | 74.63 | 77.27 | +3.5% |
| Tekken 3 | 58.99 | 59.54 | held at the display's refresh |
| Crash 3 (suite scene) | 77.53 | 80.15 | +3.4% |
| CTR, slot 0 (suite scene) | 88.58 | 91.05 | +2.8% |

| 2D games from boot, autoplay, real BIOS (build `65a11708`), average fps | 4 KB | 16 KB | |
|---|---|---|---|
| Street Fighter Alpha 3 | 140.0 (slowest 77.0) | 147.1 (slowest 83.0) | +5.1% |
| Castlevania Chronicles | 379.9 | 395.0 | +4.0% |
| Mortal Kombat Trilogy | 185.9 | 192.3 | +3.4% |
| Castlevania: Symphony of the Night | 144.7 | 149.0 | +3.0% |
| Magical Drop | 164.3 | 168.1 | +2.3% |
| Street Fighter EX Plus Alpha | 255.3 | 259.1 | +1.5% |
| Rayman | 257.1 | 257.9 | +0.3% |

  All 12 suite scenes: +2.4% to +6.3%, +4.1% on average. Cycles per
  frame went down 3-6%; the rest of the 8% kernel time is refills that
  remain (1 MB of reach still doesn't cover a frame's working set).

RetroArch with 16 KB pages, through `x7-bench` (headless, 600 frames from
boot, the user's core options), one game per core: **runs** with fceumm
(Super Mario Bros.), snes9x2005 (Super Mario All-Stars + World), gambatte
(Tetris, Link's Awakening DX), gpsp (Metroid Fusion), picodrive (Sonic 2,
Master System Sonic, 32X Knuckles' Chaotix), mednafen_pce_fast (Bonk 3),
handy (California Games), race (NGP and NGPC), fbalpha2012_neogeo (Metal
Slug, Metal Slug X). **King of Fighters '98 is killed by the OOM killer**
(twice): RetroArch at 109 MB of address space and 60 MB anonymous RSS,
after filling RAM and all 32 MB of X7's zram swap at the time (historic:
the default is 128 MB now; free memory fell to 2 MB). **With 4 KB pages it
runs**, with free memory down to 7.7 MB and
swap barely used. Its ROMs are about 86 MB (64 MB sprites, 16 MB sound),
the Neo Geo core keeps every ROM in memory, and 16 KB pages leave about
6 MB less free at the menu (95.8 MB against 101.9 MB). So the 16 KB
kernel loses KOF '98 and, most likely, the other games of its size (KOF
'99 and 2000, Garou, Metal Slug 3: 88 MB of ROMs each, which may not fit
with 4 KB pages either). Metal Slug X (63 MB) runs on both.

RetroArch speed, headless through `x7-bench` (the user's core options;
ReMIPSed from a saved scene with X7-like options; median of 2 runs, both
kernels timed after a fresh boot in the same order):

| Core, game, frames | 4 KB | 16 KB | |
|---|---|---|---|
| snes9x2005, Super Mario All-Stars + World, 3000 \* | 351.9 | 428.1 | +21.6% |
| neogeo (FBA 2012), Metal Slug X, 1800 | 71.3 | 82.1 | +15.1% |
| picodrive, Sonic 2 (Mega Drive), 3000 | 136.7 | 155.4 | +13.7% |
| picodrive, Knuckles' Chaotix (32X), 3000 | 67.4 | 75.5 | +12.0% |
| gpsp, Metroid Fusion, 3000 | 337.1 | 371.5 | +10.2% |
| PCSX-ReMIPSed, Bloody Roar II, 1800 | 51.9 | 55.7 | +7.4% |
| PCSX-ReMIPSed, Wipeout 3, 1800 | 73.5 | 77.8 | +5.9% |
| mednafen_pce_fast, Bonk 3, 3000 | 191.8 | 195.2 | +1.8% |

The RetroArch cores gain more than PCSX4ALL (2-6%); not profiled why.

\* snes9x2005 doesn't draw when RetroArch reports video as off
(`RETRO_ENVIRONMENT_GET_AUDIO_VIDEO_ENABLE`), which RetroArch does with
its null video driver, so `x7-bench` headless numbers for it leave the
drawing out. (None of the other cores in the table asks.) Timed with the
libretro runner `tools/emu-perf/lrbench/x7lr.c`, which always draws, frameskip
off, from boot:

| snes9x2005, drawing every frame | 4 KB | 16 KB | |
|---|---|---|---|
| Super Mario All-Stars + World, 3000 frames | 150.4 | 156.4 | +4.0% |
| Yoshi's Island (Super FX 2), from boot through the opening into level 1-1, 9000 frames | 78.3 | 87.8 | +12.2% |
| Yoshi's Island, level 1-1 (frames 3600-9000) | 73.2 | 83.4 | +14% |
| Yoshi's Island, slowest 300 frames (the title screen's effect) | 60.0 | 61.6 | +2.8% |

Identical RAM and screen hashes on both kernels. On screen in X7's
RetroArch (x7fb, from a level 1-1 state) it holds the panel's 59.9 fps
with frameskip on auto (X7's setting) or off.

Yoshi's Island's heaviest spot is the underground cave in level 1-1
(waterfalls), from a player's state, Yoshi standing at the entrance:

| Yoshi's Island, 1-1 underground | 4 KB | 16 KB | |
|---|---|---|---|
| On screen, X7's RetroArch (x7fb), frameskip auto | 52.6 | 58.9 | +12.0% |
| On screen, frameskip off | 53.3 | 58.9 | +10.5% |
| Headless, every frame drawn (x7lr), 1800 frames | 55.6 | 62.2 | +11.9% |
| Same, slowest 150 frames | | 59.9 | |
| Headless in x7-bench (drawing skipped) | 106.4 | 119.2 | +12.1% |

Identical hashes on both kernels. Drawing is about half of each frame
here. With 4 KB pages the cave runs ~7 fps under the panel's refresh,
which players see as dips; with 16 KB pages it is ~1 fps under.

**Measuring RetroArch: `x7-bench` calls one after another are unreliable
on X7 0.5.0-rc1.** Its watchdog resumes the frontend up to a second
after its own run has ended, so an `x7-bench` started in that second runs
with the frontend going (about a third of the CPU): back-to-back calls
alternated 72 and 49 fps with the same CPU time per run. The numbers
above wait 2 s between calls; `perf-drafts/x7-bench-watch-race.patch`
fixes it (tested: four back-to-back calls 72.6-75.4 fps). Games started
from the menu aren't affected: the frontend sleeps while a game runs.
The CPS-1 and CPS-2 cores weren't tried: no CPS games on this card.

Merged into X7Game `main` as `ad37164`, together with the Neo Geo core's
ROM cache (`54fd55d`, FBA-NEOGEO-ROM-CACHE.md), which takes away the
memory cost for King of Fighters '98 and the games of its size. Checked on
the console since then: RetroArch on screen, the 37 ports on `/share` (26
run; the other 11 lack their game data, which isn't a fault), all 118 ELF
files, and `main`'s exact kernel (the same emulation results). Not checked
yet: kexec into another OS (the console's system had no kexec) and
sleep/wake. X7 has no music or video player.

To check it on another console:

1. Boot. `dmesg | grep -i 'cache'` reports the primary data cache (on this
   CPU still with aliases, see above). `/proc/zoneinfo` or dmesg's "Total
   pages" shows the page count (no `getconf` in X7's image).
2. `free` / `/proc/meminfo`: MemTotal about the same as with 4 KB pages; the
   AVP area is still released (`dmesg | grep -i nzeus`).
3. Start everything once: the frontend, each emulator, each port on `/share`,
   music, sleep/wake if X7 has it, Boot another OS (kexec). A program built
   for 4 KB pages fails at once with "ELF load command address/offset not
   page-aligned" or a segfault at start.
4. Speed: the same PCSX4ALL build and save states in bench mode on both
   kernels (PCSX4ALL-PERF.md, section 1). The RAM/VRAM hashes must match;
   fps should go up.
5. Memory under load: `MemAvailable` during the heaviest game. 16 KB pages use
   more memory for small files and page tables; with ~117 MiB that should
   be fine, but check it.

## 2. TF1 not polled (`x7game-02`)

TF1 has `broken-cd`, so the MMC core rescans it every second: it claims the
host and sends the card a status command (CMD13). TF1 holds the root file
system, so X7 cannot survive its removal anyway: `non-removable` stops the
polling.

**Identify the kworker before applying this.** The write-up measured a
`kworker/0:*-events_freezable` using about 2.6% of the CPU. Two periodic jobs
in X7 run on that workqueue, and on paper neither accounts for 2.6%:

- **The SD rescan** (this patch), once a second. One status command is
  cheap, and the generic `snps,dw-mshc` driver X7 uses has no runtime
  suspend, so there is no controller wake-up on top.
- **The button serializer** (`serializer-keys`, driver
  `gpio-serializer-keys`). The input poller reads the 12-bit shift register
  every 16 ms. With the driver's default timings (latch 12 µs, clock period
  6 µs, sampling 3 µs), each read busy-waits about 84 µs: roughly 0.5% of
  the CPU, a bit more if `udelay` was calibrated before `nzclk` lowered the
  clock.

The kworker's utime and stime come from 250 Hz tick sampling, which is
coarse for short work that starts right after a tick. So test each source
directly, with a game running, on the console:

```sh
# 1. which kworker, and how busy (run twice, 10 s apart; columns 14+15 grow)
for p in /proc/[0-9]*; do c=$(cat $p/comm 2>/dev/null); case "$c" in kworker*) echo "$p $c $(cut -d' ' -f14,15 $p/stat)";; esac; done
# 2. slow the button poll down for a moment (the input poller's sysfs knob)
for i in /sys/class/input/input*; do grep -q -i serializer $i/name && echo $i; done
echo 1000 > /sys/class/input/inputN/poll    # N from the line above; repeat step 1
echo 16 > /sys/class/input/inputN/poll      # put it back
```

- **The kworker goes quiet with the poll at 1000 ms:** the buttons are the
  cost, and this patch won't help. The fix is then faster serializer timings
  in the DTS (`latch-duration`, `clock-period`, `sampling-delay` on
  `serializer-keys`, e.g. 2/2/1 µs), tested on every button before they ship.
  Don't make the poll slower: 16 ms is already a frame of input latency.
- **It stays busy:** it's the SD rescan, or something else on that queue.
  Apply this patch and repeat step 1.

After the patch, check that boot, `/share`, and saving and loading still
work, and sleep/wake too if X7 has it.

## 3. Cached framebuffer view (`x7game-03` → patch 0022)

Today a program maps `/dev/fb0` at offset 0 and gets write-combined memory
(X7's default, `mmap_wc=1`) or uncached memory (`mmap_wc=0`, as X7's frontend
does, because write-combining loses stores). The patch adds a second, opt-in view of the
same pixels at mmap offset **1228800** (`PAGE_ALIGN` of the buffer, just past
it):

- Stores go into the data cache like any other memory, at cache speed.
- `FBIOPAN_DISPLAY` writes the page back before the flip
  (`dma_cache_wback()` on the kernel's own cached address of the same
  memory). A frame is bigger than the 32 KB cache, so this costs one walk of
  the cache, not a walk of the frame.
- That write-back only reaches the program's dirty lines if the data cache
  has no aliases. So the mmap fails with EINVAL while `cpu_has_dc_aliases`,
  i.e. with 4 KB pages, and the program falls back to offset 0.
- Programs that map offset 0 see no change, so the frontend and other
  emulators are unaffected.

What a program has to do to use it:

1. Try `mmap(..., fd, 1228800)`; on failure use offset 0 as before.
2. Show every frame with `FBIOPAN_DISPLAY`, also with a single buffer (same
   `yoffset`): that is when the write-back happens.
3. For full speed, issue MIPS `PREF 30` (PrepareForStore) once per 32-byte
   line before writing it. Otherwise each store that misses first reads the
   line from memory, which is pointless for a frame that is overwritten whole.

PCSX4ALL's side (`vout_x7.c`/`x7_hw.c`) is a small change, and it falls
back on its own on kernels without the patch. It hasn't been written,
since 03 can't turn on with this CPU's cache aliases (section 1).

Test on a console (`fbview-test.c`, built for the console as `fbview-test`):

1. Stop the frontend (it owns the screen), run `./fbview-test`, start the
   frontend again. It times 120 frames through each view and, for the cached
   view, reads every 10th shown page back through `read()` on `/dev/fb0`.
   `read()` uses the kernel's uncached mapping, so it sees exactly what the
   display reads. **Any "bad words" means the write-back is broken.**
2. Expected with 4 KB pages: "cached view: not available". With 01 + 03:
   compare the cached view (with and without PREF 30) against offset 0, once
   with `mmap_wc` at 1 (X7's default) and once at 0. Keep the cached view
   only if it is at least as fast as write-combining, or if
   write-combining's lost stores matter (the frontend).
3. Then the PCSX4ALL change, timed on screen, and a look at the screen for
   stripes of old frames.

Known edge: if the kernel console (fbcon) writes to the screen while a
program draws through the cached view, the two can briefly disagree. X7's
frontend and emulators own the screen while they run, so this shouldn't
happen in practice.

## 4. Write-combining (`mmap_wc`): already on, and it loses writes

The kernel's default for patch 0018's write-combined mapping ("uncached
accelerated", CCA 7) is off, but X7 switches it on at boot:
`S32x7display` writes 1 to `/sys/module/hc16xx_gma_fb/parameters/mmap_wc`
when `fb_writecombine=1`, the default since `b7545eb` (x7-fbspeed: 0.89 ms
instead of 4.19 ms per 640x480 16-bit frame). So every on-screen figure
here already includes it.

X7 also found that on the R36SX this mapping **loses some stores**
(`1be7e3d`). The frontend draws its text once, and strokes went missing,
so it turns `mmap_wc` off for its own `mmap()`. Emulators redraw every
frame, which hides the loss.

The cached view (section 3) doesn't have this problem: it is ordinary
cached memory plus a cache write-back, the same path every DMA buffer in
the kernel uses. That is one more reason to prefer it once 16 KB pages are
in, also for the frontend. `fbview-test` checks it with a full read-back.

## SiarheiVolkau's 36 new commits (`da5f1a22` → `22d03eeb`)

X7's branch already moves to them. What matters for this work:

- **`c9aec1f9c8` "DE make framebuffers cacheable"**: the same idea as 01 + 03,
  in his DRM driver: cached framebuffers, dirty-rect sync before scanout, and
  16 KB pages "due to cache aliasing". It confirms the approach on the same CPU.
  X7 uses its own fbdev driver (DRM is off), so the change itself doesn't
  carry over.
- **`fbdf31b4a9` GE rendering driver + `libhge`**: the 2D engine can blit with
  pixel-format conversion and scaling. It could take over PCSX4ALL's per-frame
  15-bit → screen conversion entirely. But it is a DRM driver, and X7 runs
  fbdev with DRM off. Worth a separate study, not a quick patch.
- **`280abc48cc` DE GMA scaling**: he found the hardware doesn't filter when
  upscaling. X7's fbdev driver has its own scaling (0019); nothing to take.
- **`5b7f3cb09e` dw-mmc reset control**: X7's TF1 node has no `resets`, so no
  change. His `sf3000.dts` keeps `broken-cd` too (his TF slot is removable
  in principle).
- **Clock driver rewrite** (`a70faa6bc1`, `e6ef511324`, `74f4bfc5a4`): already
  flagged in `fb97611`. Patch 0012's 900 MHz and `clk_ignore_unused` need the
  test on a console.
- **`sf3000_defconfig`** runs `HZ_24`; X7 runs `HZ_250`. The tick costs well
  under 1% at 250 Hz on this CPU, so it's not worth a draft.
- His README: MMC has no high-speed modes yet (X7's TF1 runs at 20 MHz).
  That affects loading times, not frame rate.

## Sources

Only X7 Game's own repository and patches, the Linux source, SiarheiVolkau's
public linux-hichip tree, and measurements on a console.

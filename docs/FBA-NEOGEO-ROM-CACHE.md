# FB Alpha 2012 Neo Geo: a ROM cache so the biggest games fit in 128 MB

For CFW developers (and their agents) shipping `fbalpha2012_neogeo` on
handhelds with little RAM. Tested on the R36SX (MIPS 74Kc, 128 MB, about
93 MB free at the menu) with X7 Game.

- Code: <https://github.com/X7-Game/fbalpha2012_neogeo>, branch `x7`, a
  fork of `libretro/fbalpha2012_neogeo` at `e092097`, upstream HEAD on
  2026-12-19. Commit `95d76aa` is the first version; `e5a3800` adds the
  faster first launch described here (the streamed build).
- Licence: the FB Alpha licence (`src/license.txt`), which is non-commercial.
  Changes must be published, the licence text has to ship with the core, and
  projects using the code may not ask for donations. This is not GPL code;
  don't mix it into GPL projects.

## The problem

The core loads every ROM of a game into ordinary memory, then decrypts and
decodes it there. The sprite (C) and sample (V) ROMs are most of a Neo Geo
game:

| Sprite + sample ROMs | Games |
|---|---|
| 80 MB | The King of Fighters '98, 2000, 2001, 2002, 2003; Garou; Metal Slug 3 and 5; Matrimelee; Rage of the Dragons; SNK vs. Capcom |
| 78 MB | The King of Fighters '99 |
| 62–64 MB | Metal Slug 4, Last Blade 2, Real Bout Fatal Fury 2 |
| 58 MB and less | Metal Slug X, Shock Troopers 2nd Squad, KOF '97, Sengoku 3, ... |

The 80 MB games add about 6 MB of other ROMs on top. On the R36SX with a 16 KB
page kernel, the out-of-memory killer stops all of them in RetroArch, once RAM
and the whole swap are full. With 4 KB pages, KOF '98 just loads, with 7.7 MB
to spare, and the rest are about 2 MB bigger still.

## The change

`src/burn/drv/neogeo/neo_romcache.cpp` keeps the decoded sprite and sample
ROMs in a file instead of in allocated memory:

- **Where:** `<save folder>/fbalpha2012_neogeo_cache/<game>.cache` (the save
  folder RetroArch gives the core ends in the core's name:
  `saves/neogeo/FB Alpha 2012 Neo Geo/`), one file per game, as large as its
  sprite and sample ROMs (about 85 MB for the biggest).
- **How it saves memory:** the file is mapped with `mmap(MAP_SHARED)`. The
  kernel can drop the mapped pages whenever memory runs short and read them
  back from the file the next time they're used. So the game no longer has
  to fit in RAM.
- **First launch (streamed build):** each pair of sprite ROMs is loaded,
  decoded and checked for empty tiles in ordinary memory, then written to
  the file once, in file order. The sample ROMs are loaded the same way,
  one ROM at a time. The tile table and the fix-layer data are kept in
  memory and written at the end. Once `BurnDrvInit()` succeeds, the file is
  written back and marked complete. Peak memory while building stays around
  30–40 MB.
- **First launch, other games:** bootlegs and hacks rework their sprite ROMs
  in their driver code after loading (`cthd2003`, `kof2002b`, `svcboot`,
  `lans2004`, `matrimbl` and more), and the SWAPC and SWAPV games rearrange
  theirs. For these the core still makes the file at full size, maps it
  writable and runs the normal loading code unchanged on the mapping. That
  is slower but needs no knowledge of what each driver does.
- **Later launches:** the complete file is mapped read-only, and everything
  that produced its contents is skipped. That covers sprite loading and
  decoding, sample loading, and the drivers' fix-ups. Two things the loader
  derives from the sprite ROMs are recorded during the build and played back
  later: the fix-layer data `NeoCMCExtractSData()` takes from them, and the
  tile transparency table from `NeoInitSprites()`.
- **Fault on unknown writes:** if some code writes to the cached data
  without this module knowing, the read-only mapping crashes the core
  instead of giving silently wrong graphics.
- **Rebuilding:** the file is keyed on the driver, every ROM's size and CRC,
  the region sizes, and the size and time of the ROM archives. Any change
  makes the core build it again.
- **Core option "Neo Geo ROM Cache"** (`fbalpha2012_neogeo_neogeo_rom_cache`):
  - `large` (default): games with at least 60 MB of sprite and sample ROMs.
    The sprite size counted is the one the core allocates, rounded up to a
    power of two, so 97 sets qualify at e5a3800. 18 of them have less than
    60 MB of actual ROM data: KOF '97 (52 MB, counted as 76), The Last
    Blade (56 as 80), Metal Slug X and Shock Troopers 2nd Squad (58 as 74),
    and some of their clones.
  - `disabled`: load everything into memory, as before.
  - `all`: every game.
- **Only the first cartridge slot is cached.** Multi-slot MVS setups keep the
  other slots in memory.

One trap is worth knowing about if you write something similar. Encrypted
games (the CMC42 and CMC50 chips: Sengoku 3, KOF '99 and later, Garou,
Metal Slug 3–5, SNK vs. Capcom, ...) are decrypted by `NeoCMCDecrypt()`. It writes 32-bit
words all over the sprite ROM. On a file mapping, the kernel then writes
pages back to the card while later words still land in them, and every such
write waits for the card again. A 22 MB build didn't finish in 200 seconds.

While a cache is built, those words are therefore sorted first, by the
256 KB of sprite ROM each one belongs to. As many 256 KB pieces as fit in
the memory that is free (minus a 32 MB margin) are filled directly in
memory. The rest go into buckets in a temporary file (6 bytes per word),
which is read back one bucket at a time. On the R36SX in RetroArch, 42 of
the 64 MB fit in memory.

A second trap is specific to exFAT, the usual filesystem of the games
partition. exFAT can't leave holes in a file: Linux keeps a "valid size"
per file and writes zeros up to any write past it. Mapping a file that is
open for writing with `MAP_SHARED` counts as such a write for the whole
mapping (`exfat_file_mmap_prepare()`), so the kernel first writes zeros
over the entire file. A streamed build therefore only reserves the address
range at first (an anonymous `PROT_NONE` mapping) and maps the file over it
with `MAP_FIXED` once the sprite and sample ROMs are written. Sizing the
file with `ftruncate()` costs nothing on exFAT; the zeros only come with a
write past the valid size.

## Checks

Every check ran 1800 frames from power-on with the same scripted input and a
pinned clock. The clock matters because the Neo Geo's real-time clock chip
reads `time()` at power-on, which makes the sound differ between runs. An
`LD_PRELOAD` shim that returns a fixed `time()` is enough. Picture and sound
were hashed every 300 frames.

| Game | Result |
|---|---|
| Metal Slug; Night of the Dead and Sengoku 3 (CMC42); Metal Slug 4 (CMC50, encrypted samples) | Stock core, first launch with the cache and later launch: same picture and sound at every checkpoint, on the console |
| KOF '98; KOF '99 (CMC42); KOF 2000, Metal Slug 5, SNK vs. Capcom (CMC50) | The stock core is killed for lack of memory on the console. On a PC build, stock, first launch and later launch give the same picture and sound. The console's cache runs give the same pictures as the PC's stock core. |
| Streamed build, PC: 22 games (KOF '98 to 2003, Garou, Metal Slug 1 and 3–5, SNK vs. Capcom, Matrimelee, Rage of the Dragons, Sengoku 3, Night of the Dead, Prehistoric Isle 2, Zupapa, Ganryu, Bang Bead, Art of Fighting, King of the Monsters 2) | Stock core, first launch, later launch, and cache off: same picture and sound at every checkpoint. The cache files are byte-identical to the first version's, also with the encrypted games' sorting all in memory, partly in memory, and all through the file. |

Sound can't be compared between the PC and the console, because the sound
chip emulation uses floating-point maths that differ slightly between CPUs.
Within one machine it is bit-exact.

`qemu-user` can't run these games at all: the core reads unaligned memory,
which the Linux kernel fixes up on real MIPS hardware but qemu turns into
`SIGBUS`.

## Results on the R36SX

Measured with X7's RetroArch, `fbalpha2012_neogeo` built with X7's flags, on
the 16 KB page kernel.

| | Stock core | With the cache |
|---|---|---|
| KOF '98 and the other 80 MB games | killed for lack of memory | run |
| First launch of KOF '98 (builds the file): RetroArch start, load, 600 frames, exit | – | 30.2 s (first version: 67.9 s) |
| First launch of KOF 2000, Garou, Metal Slug 5, SNK vs. Capcom (encrypted) | – | 48–52 s (first version: KOF 2000 106.3 s) |
| The same, later launch | – | 11.6–14.8 s |
| Later launch of KOF '98: RetroArch start, load, 60 frames, exit | – | about 4 s |
| Lowest free memory during KOF '98 | – | 78 MB |
| On screen, KOF '98, SNK vs. Capcom, Metal Slug 5, KOF 2000 | – | 59–60 fps (full speed) once their data has been read |
| Headless, KOF '98 | – | about 103 fps |
| Games under 60 MB (default `large`) | unchanged | unchanged |

Where a first launch goes now, from the core's own timing
(`FBA_CACHE_TIMES=1` prints each step with its card traffic):

| Step | KOF '98 | KOF 2000 |
|---|---|---|
| Sprite ROMs: unzip, decrypt (KOF 2000), sort | – | 16.5 s, 12.6 s of it CPU |
| Sprite ROMs: decode, tile table, write | 13.4 s, 6.8 s of it CPU | 14.6 s |
| Program, sound CPU and fix-layer ROMs | 1.6 s | 1.5 s |
| Sample ROMs | 3.0 s | 3.3 s |
| Tile table and written back | 1.9 s | 1.8 s |
| Total build | 19.9 s | 37.7 s |
| Card traffic | 62 MB read, 82 MB written | 134 MB read, 115 MB written |

KOF '98 now writes its 82 MB file exactly once. The card in this unit writes
7.1 MB/s and reads 9.0 MB/s (64 MB with `dd`), so writing the file and
reading the 41 MB zip take at least 16 s on it; the build takes 19.9 s. The
encrypted games read and write about 115–135 MB each, which puts their floor
on this card at about 31 s, against 37–41 s now. Their CPU time goes mostly
to sorting the decrypted words (22% of the load), unzipping (16%), the
decryption itself (14%) and the zip's CRC check (7%), and much of it already
overlaps with the card. A faster card shortens all of this directly.

The profile came from `x7lr` (`tools/emu-perf/lrbench/x7lr.c`) with `X7_BENCH_PROFILE_LOAD=1`. Its timer
signal can't count time spent blocked in the kernel, so time waiting on the
card shows up only as the `pwrite`/`pread` syscall wrapper, and too small.

**Right after power-on, or after other big games,** each new graphic is read
from the card the first time it appears. On a card that reads 9 MB/s, the
first 10–30 seconds of a game then run at about 55 fps on screen, mostly
during the Neo Geo boot screen. I tried having a background thread read the
whole file at launch. It gained only 2–3%, because the card is slower than
the game's own requests, so I didn't keep it.

## Adopting it

- **Buildroot-style package:** point the source at the fork's `x7` commit.
  X7 Game took it in as commit 54fd55d on its main branch (the
  `libretro-fbalpha2012-neogeo` package's version and hash).
  The core needs no new build flags.
- **Tell the player.** The first start of a big game builds the file before
  RetroArch shows anything, so the screen stays black for 20 seconds to
  over a minute. X7 Game's frontend writes "Getting the game ready. Its
  first start takes about N seconds." on its launch frame, in all its
  languages, for exactly the sets the core caches, and only while the
  game has no complete cache file yet. How it does that:
  - **Which sets:** its arcade table generator
    (`tools/arcade/mkarcade.py`, `neo_cache_sizes()`) works the sizes out
    from the core's driver source as `LoadRoms()` does. The numbers match
    what the core itself computes for all 314 sets it loads.
  - **The estimate:** seconds per MB of the cache file, measured on the
    R36SX with a card that writes 7 MB/s and reads 9 MB/s, rounded to 5 s.
    A faster card takes less.

    | Build | Measured, to the first frame | Rate |
    |---|---|---|
    | Streamed, plain | Metal Slug X (76 MB) 18 s, KOF '98 (82 MB) 22 s | 0.27 s/MB |
    | Streamed, CMC-encrypted | KOF 2000 (82 MB) 40 s | 0.49 s/MB |
    | Through the mapping (bootlegs, hacks, SWAPC/SWAPV, the PCB set), plain | KOF '98 forced this way, 61 s | 0.74 s/MB |
    | Through the mapping, CMC-encrypted | KOF 2000 forced this way, 92 s | 1.12 s/MB |

    That gives 20 s for KOF '98 and Metal Slug X, 40 s for KOF 2000, Garou
    and Metal Slug 5, 55–60 s for the plain bootlegs and hacks, 90 s for
    the encrypted ones, and 155 s for the 2003 PCB set.
  - **Whether the file is there:** the frontend works out the save folder
    as x7-launch sets it up (`saves/<system>/`, `saves/.folders/...` for a
    game in a sub-folder, `saves-<profile>/` for a save profile), with the
    folder RetroArch makes in it, `FB Alpha 2012 Neo Geo/`, and without (the
    user can turn that folder off). It reads the first 24 bytes of
    `<set>.cache`: the magic `FBA2012 NEOCACHE`, the version, and `complete`,
    which the core sets to 1 once the build is done. A build cut short by a
    power-off leaves 0, so the line shows again on the start that rebuilds it.
- **Save folder:** the cache files land in the save folder RetroArch gives
  the core, so it needs about 85 MB free per big game. Keep that in mind if
  users back up or sync their saves folder. X7's Developer options have
  "Delete Neo Geo cache" to remove them all (`0d60f4c`).
- **Without `mmap()`** (anything not `__unix__` or `__APPLE__`), the module
  compiles to stubs and the core behaves as before.

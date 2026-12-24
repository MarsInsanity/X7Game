# Snes9x 2005: two to four times as fast on the R36SX

For CFW developers (and their agents) who ship `snes9x2005` on a slow
handheld. Written for the R36SX: a MIPS 74Kc at 900 MHz, one core, DSP ASE
rev 2, 32 KB of data cache and 32 KB of instruction cache with 32-byte
lines, no second-level cache.

- **Code:** <https://github.com/X7-Game/snes9x2005>, branch `x7`: X7 Game's
  fork of `libretro/snes9x2005` at `a79dfe9`. Every change is one commit,
  and its message says what it does and why.
- **Licence:** the Snes9x licence (file `copyright`), which doesn't allow
  commercial use. The changes are under the same licence. This isn't GPL
  code: don't mix it into GPL projects.
- **To use it:** build the branch in place of the original core, with
  `-mdspr2` if the CPU has the DSP ASE. The core's name, its options and the
  format of save states are the same.

## 1. Results

Frames per second when nothing holds the core back: no frame limit, every
frame drawn, no sound or picture going to the system. Each game was timed in
a busy part.

| Game | Original, measured | Fork, measured | | Original, simulated | Fork now, simulated | |
|---|---|---|---|---|---|---|
| Doom | 49 | 169 | 3.4x | 50 | 210 | 4.2x |
| Star Fox | 53 | 139 | 2.6x | 50 | 185 | 3.7x |
| Star Fox 2 |  | 171 |  | 52 | 219 | 4.2x |
| Stunt Race FX | 46 | 106 | 2.3x | 47 | 159 | 3.4x |
| Vortex | 35 | 137 | 4.0x | 34 | 166 | 4.9x |
| Winter Gold |  | 114 |  | 42 | 134 | 3.2x |
| Yoshi's Island | 58 | 152 | 2.6x | 57 | 195 | 3.4x |
| Kirby Super Star | 70 | 94 | 1.3x | 72 | 126 | 1.8x |
| Kirby's Dream Land 3 | 72 | 100 | 1.4x | 70 | 135 | 1.9x |
| Super Mario RPG | 84 | 131 | 1.6x | 85 | 164 | 1.9x |
| Air Strike Patrol |  | 131 |  | 48 | 227 | 4.7x |
| Chrono Trigger | 115 | 258 | 2.2x | 108 | 353 | 3.3x |
| Final Fantasy VI | 76 | 177 | 2.3x | 70 | 247 | 3.5x |
| Rock n' Roll Racing | 73 | 185 | 2.5x | 73 | 274 | 3.7x |
| Super Mario Kart | 90 | 135 | 1.5x | 89 | 210 | 2.4x |
| Super Mario World | 162 | 307 | 1.9x | 181 | 434 | 2.4x |
| Trials of Mana | 94 | 160 | 1.7x | 95 | 230 | 2.4x |
| **Average** | | | **2.1x** | | | **3.1x** |

- **Measured** is the console itself, with the last version that has run on it
  (`cdaa0e9`, "Draw sprites up to 8 lines at a time").
- **Simulated** is a simulator of the console's CPU on a PC (section 3). The
  versions since then have only run there. For the original core it's within
  7% of the console, except for Super Mario World (11%).
- Sound, the picture's way to the screen and RetroArch come on top. By
  estimate a game needs 75 to 80 in this table for a steady 60 on the
  console. The original core only managed that in 6 of the 17 games.

## 2. What was changed

Sorted by how much it gave in the games it was made for. The file names are
those in `source/`.

| Part | What it does now | Files |
|---|---|---|
| Super FX (Star Fox, Doom, Yoshi's Island, Stunt Race FX, Vortex, Winter Gold) | The GSU's programs are compiled to MIPS code when they first run. The GSU took 31-50% of the time in these games, now 4-10%. The few programs that run from RAM, and other CPUs than MIPS, use an interpreter in one function | `fxrec.c`, `fxinst.c`, `fxemu.c` |
| Main CPU | One function for all instructions, with the registers in local variables. The clock is a count of what is left until the next event, so one test is enough between two instructions. The sound CPU and the SA-1 only catch up when the main CPU can notice | `cpuloop.c`, `cpuloop_ops.h`, `cpuloop_tab.h` |
| SA-1 (Kirby Super Star, Kirby's Dream Land 3, Super Mario RPG) | The same loop for the second CPU, and it only gets its turns when something needs them | `sa1loop.c` |
| Wait loops | When a round of a short loop leaves everything it reads as it was, the loop is only waiting. From then on its rounds are counted, not run, until one of the bytes it looks at changes. That works for any game, without a list | `cpuidle.h`, `cpuloop.c` |
| Sound CPU | One function, like the main CPU | `apuloop.c` |
| Sound mixing | A channel's state in local variables, blocks of 64 samples for the last step, and the DSP instructions for the echo's filter and the clipping | `soundux.c` |
| Backgrounds | Up to 8 lines at once: first a list of the tiles in a row, then all of their pixels, four at a time in one register. The next tile is fetched into the cache while this one is drawn | `tilerow.h`, `gfx.c` |
| Sprites | A sprite's lines together, straight from a list of sprites | `gfx.c` |
| Colour math | Two pixels at a time, and left out where it changes nothing: many games leave it on with nothing to add | `tilerow.h`, `gfx.c` |
| Effects that change from line to line | Scroll positions, windows, colours and brightness that change on every line no longer split the picture into single lines | `gfx.c`, `ppu.c` |
| Mode 7 (F-Zero, Super Mario Kart, Pilotwings) | A line is drawn from two copies: the map alone, and the tiles alone | `gfx.c`, `tilerow.h` |
| Hi-res and interlace (Air Strike Patrol) | Drawn 8 lines at a time as well | `gfx.c` |
| DMA and H-DMA | Copies in large pieces. What a channel does is looked up once, not for each byte | `dma.c` |

What else helped:

- **`PREF 30` (prepare for store)** for lines that are filled completely, like
  the picture. The cache doesn't read them from memory first: storing 32
  bytes takes 34 cycles instead of 115. It clears the whole line, so it must
  never touch a line that isn't overwritten completely (`NEW_LINE()` in
  `port.h`).
- **`-mdsp`** alone: 2% on average, 9% in Trials of Mana. GCC then uses the
  DSP ASE's indexed loads.
- **Big tables that begin on a cache line:** 1-5% fewer data cache misses.
- **The picture's own line size:** `retro_video_refresh` gets the pitch the
  picture was drawn with, so nothing is copied to close the gaps.

## 3. How every change was judged

Speed is easy to get by leaving something out. So a change was only kept if
the games couldn't tell the difference:

- **17 scenes** from save states, those of the table above, 1920 frames each: the SNES's memory, all of the sound and
  every picture have the same checksums as with the original core.
- **The first two minutes of 44 games**, with scripted buttons: the same
  checksums.
- **Both again with frames skipped at random**, as RetroArch's automatic
  frame skip does it, and **with the state saved and loaded** every 100
  frames. One picture differs: the first one after a state is loaded in
  Stunt Race FX while frames are skipped, which the original draws wrong
  too.
- **Saves from either core:** both cores made states and `.srm` files in the
  44 games (three states each) and the 17 scenes. Loaded in both cores and
  played on, they gave the same memory, sound and pictures whichever core had
  saved, also with the two cores taking turns. A state's layout is the same,
  member for member. Games with SA-1, Super FX, DSP-1, DSP-4, Cx4 and S-DD1
  chips were among them; none with S-RTC, SPC7110, OBC1 or SETA chips.
- **Random tests against the original core** (`tests/` in the fork): random
  65816, SA-1, SPC700 and Super FX programs, random pictures and random
  sounds run on both, and everything they can change is compared. They found
  bugs that no game had shown. Mistakes put in on purpose check the tests
  themselves.

Everything runs on a PC: `qemu-mipsel` runs the console's own binaries and
gives the same checksums as the console.

Much of the tuning was judged by a simulator of the 74Kc: caches, page
table, branch prediction, the two pipelines and the memory behind them. It
runs 10 frames from each of 176 points in 39 scenes. Checked against the
console, its cycles per frame are typically within 4%, and the change from
one build to the next within 2.5 points.

## 4. What is different from the original

On purpose, and too small to see or hear:

- **Colour math and the lowest bit of green:** RGB565 has one more bit for
  green than the SNES. When the original added or subtracted colours, it
  copied green's highest bit there, even with only black to add. The fork
  leaves it at 0. That's 1/63 of green.
- **Fixed:** a word pushed by the sound CPU with its stack pointer at 0 went
  to the wrong page; tile maps at the end of the video memory were read past
  its end; garbage in the lower half of an interlaced picture after a DMA
  that crossed a frame (Air Strike Patrol).

Found and left alone: Top Gear 3000's demo shows garbled tiles in both
versions (seen on the PC, not checked in RetroArch).

## 5. Taking it to another device

- **MIPS32r2 to r5, little-endian, Linux, o32:** all of it. Without the DSP
  ASE, leave out `-mdspr2`: every place that uses it has plain C too, and the
  Super FX compiler checks the CPU when it starts.
- **ARM, x86 and others with GCC or Clang:** all but the Super FX compiler and
  the DSP parts. The CPU loops need labels as values. The row drawing needs a
  little-endian CPU and RGB565.
- **`USE_BLARGG_APU=1`** (the `_plus` core) keeps the old CPU loops.
- **`NO_CPU_LOOP`, `NO_APU_LOOP`, `NO_TILE_ROWS` and `FX_NO_RECOMPILER`**
  switch single parts back, to find out which one a problem comes from.
- **Overclock options** other than the default use the old main CPU loop.
- The compiled Super FX code needs memory that is writable and executable.
  Where the system refuses that, the interpreter runs instead.
- **Memory:** 0.55 MB more in use than with the original on average (44 games,
  16 KB pages), and up to 3.1 MB more in Super FX games, for the compiled code
  and its tables.

## 6. What things cost on the 74Kc

Measured on the console with small test loops, in CPU cycles. Useful for any
emulator on this CPU:

| | Cycles |
|---|---|
| Data cache miss | 162-170 (four at a time) |
| Reading memory line after line | 40 per 32 bytes |
| Storing to lines that aren't in the cache | 115 per 32 bytes, 34 with `PREF 30` first |
| Jump through a register to a new place (`switch`, function pointer, threaded code) | 15, never predicted |
| Direct call and return | 8, through a pointer 19 |
| Mispredicted branch | about 20 |
| Storing a byte, then loading the word it is in | about 22 |
| `movn`, `movz` | 3.5, and both pipes wait: a well-predicted branch is better |
| Load | 4 until the value can be used |
| Address from an indexed load (`lbux`, `lwx`, `lhx`: DSP ASE) | no extra cycle; computed with `addu` first: 1 |

- One instruction a cycle is arithmetic, another is a load, store or branch.
  Pixel loops are held up by the arithmetic, so what counts is fewer
  arithmetic instructions, not fewer loads.
- Position-independent code pays for every call to another file, with three
  instructions for `$gp` and a load for each global. One large function with
  local variables avoids both.
- The core's hot code is several times larger than the instruction cache. Any
  change moves it around, and single games get up to 5% faster or slower from
  that alone. Look at many scenes before you believe a small change.

## 7. Tried and not worth it

| Change | Result |
|---|---|
| Letting the sound CPU run in larger batches | nothing: it already runs until the main CPU looks |
| Ordering the functions by hand | within noise |

## 8. Still open

- **The slowest games** are now the two Kirby games and Winter Gold, at 125 to
  135 frames per second in the simulator. They lose the most to code and data
  spread over many memory pages. Ordering both by use gave 3-4% on average in
  a first try, which isn't in the fork yet.
- **The CPU fetches one more line on an instruction cache miss, and could
  fetch two** (`Config7`, field `PREF`, public 74K manual): about 2% more for
  every emulator in the simulator. It would take a kernel change, and hasn't
  been tried on the console.

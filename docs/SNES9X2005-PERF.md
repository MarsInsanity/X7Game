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
  `-mdspr2` if the CPU has revision 2 of the DSP ASE (with revision 1 alone,
  a game would stop at an unknown instruction). The core's name, its options
  and the format of save states are the same.

## 1. Results

Frames per second when nothing holds the core back: no frame limit, every
frame drawn, no sound or picture going to the system. Each game was timed in
a busy part.

| Game | Original, measured | Fork, measured | | Original, simulated | Fork now, simulated | |
|---|---|---|---|---|---|---|
| Doom | 49 | 169 | 3.4x | 50 | 223 | 4.4x |
| Star Fox | 53 | 139 | 2.6x | 50 | 201 | 4.0x |
| Star Fox 2 |  | 171 |  | 52 | 238 | 4.6x |
| Stunt Race FX | 46 | 106 | 2.3x | 47 | 169 | 3.6x |
| Vortex | 35 | 137 | 4.0x | 34 | 179 | 5.2x |
| Winter Gold |  | 114 |  | 42 | 159 | 3.8x |
| Yoshi's Island | 58 | 152 | 2.6x | 57 | 215 | 3.8x |
| Kirby Super Star | 70 | 94 | 1.3x | 72 | 149 | 2.1x |
| Kirby's Dream Land 3 | 72 | 100 | 1.4x | 70 | 171 | 2.4x |
| Super Mario RPG | 84 | 131 | 1.6x | 85 | 183 | 2.2x |
| Air Strike Patrol |  | 131 |  | 48 | 233 | 4.8x |
| Chrono Trigger | 115 | 258 | 2.2x | 108 | 369 | 3.4x |
| Final Fantasy VI | 76 | 177 | 2.3x | 70 | 258 | 3.7x |
| Rock n' Roll Racing | 73 | 185 | 2.5x | 73 | 293 | 4.0x |
| Super Mario Kart | 90 | 135 | 1.5x | 89 | 229 | 2.6x |
| Super Mario World | 162 | 307 | 1.9x | 181 | 459 | 2.5x |
| Trials of Mana | 94 | 160 | 1.7x | 95 | 232 | 2.4x |
| **Average** | | | **2.1x** | | | **3.4x** |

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
- **Few pages of memory:** 3% on average, 9-16% in the Kirby games. See
  section 7.
- **An order for the functions:** 4% on average, 7-11% in the Kirby games. See
  section 7.

## 3. How every change was judged

Speed is easy to get by leaving something out. So a change was only kept if
the games couldn't tell the difference:

- **17 scenes** from save states, those of the table above, 1920 frames each: the SNES's memory, all of the sound and
  every picture have the same checksums as with the original core.
- **The first two minutes of 44 games**, with scripted buttons: the same
  checksums.
- **Both again with frames skipped at random**, as RetroArch's automatic
  frame skip does it, and **with the state saved and loaded** every 100
  frames. With skipped frames 11 of 99,648 pictures differ, because the
  original gets them wrong (section 4).
- **Saves from either core:** both cores made states and `.srm` files in the
  44 games (three states each) and the 17 scenes. Loaded in both cores and
  played on, they gave the same memory, sound and pictures whichever core had
  saved, also with the two cores taking turns. A state's layout is the same,
  member for member. Games with SA-1, Super FX, DSP-1, DSP-4, Cx4 and S-DD1
  chips were among them; none with S-RTC, SPC7110, OBC1 or SETA chips.
- **The address sanitizer** (a build for the PC) in the 44 games, two minutes
  each, with frames skipped and with states loaded: one read outside a table,
  in the DSP-1 code in Pilotwings, which the original has too.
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
- **Fixed:** a few wrong pixels at the top of the picture where a line has 32
  sprites, because the original looks at a 33rd (A Link to the Past, Contra
  III, Wolfenstein 3D); a word pushed by the sound CPU with its stack pointer
  at 0 went to the wrong page; tile maps at the end of the video memory were
  read past its end; garbage in the lower half of an interlaced picture after
  a DMA that crossed a frame (Air Strike Patrol); after skipped frames, one
  frame of an old picture where the game had just blanked the screen (Donkey
  Kong Country 2 and 3, Pilotwings, Wolfenstein 3D).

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
- **Memory:** 0.66 MB more in use than with the original on average (44 games,
  16 KB pages), and up to 3.2 MB more in Super FX games, for the compiled code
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

## 7. Where things lie in memory

Emulators have much more code and data in use than fits into the caches of a
small CPU, so it matters where it lies.

**Pages.** The 74K remembers where 32 pieces of memory are. With X7 Game's
16 KB pages a piece is 32 KB; with 4 KB pages it's only 8 KB. Each time it
needs another one, it loses 240 to 330 cycles. In the Kirby games the core used
about 40 pieces all the time, and many of them only for a few bytes. What
helped:

- The variables that are used all the time lie together in one section, and the
  small tables in another next to it (`HOT` and `HOT_TABLE` in `port.h`).
- What the main CPU's loop needs to know about the memory map is in one table
  instead of five (`S9xBlocks` in `cpuloop.h`).
- The console's memories and the ROM begin at a multiple of 32 KB.

The misses went from 980 per frame to 320. Functions with a buffer on the
stack also pay for the compiler's stack check. Where only a rare case needs
the buffer, that case is now a function of its own.

**The order of the functions.** The instruction cache has 256 lines in each of
its 4 ways. Functions that take turns should not need the same ones. A program
tried out orders on recordings of what 39 scenes fetch, and the linker gets the
best one as a file (`functions.ld`, `--section-ordering-file`, GNU ld 2.43 or
later). That leaves out 19% of the cache's misses. Three things to know:

- Count the misses of the pages too. Two orders with even fewer misses in the
  cache weren't faster, because their hot code lay in more pages.
- The linker makes a call direct if the function is within 128 KB. Farther
  calls cost 11 cycles more.
- Sorting the functions by how much they are used doesn't help. The CPU
  fetches the next line on its own, so code should stay in its natural order.

## 8. Tried and not worth it

| Change | Result |
|---|---|
| Letting the sound CPU run in larger batches | nothing: it already runs until the main CPU looks |
| Ordering the functions by hand, or by use | within noise |
| Taking every buffer off the stack, for fewer stack checks | nothing, or a little slower |

## 9. Still open

- **The slowest games** are now Kirby Super Star, Winter Gold and Kirby's
  Dream Land 3, at 150 to 170 frames per second in the simulator.
- **The CPU fetches one more line on an instruction cache miss, and could
  fetch two** (`Config7`, field `PREF`, public 74K manual): about 2% more for
  every emulator in the simulator. It would take a kernel change, and hasn't
  been tried on the console.

# PicoDrive: 32X games about 1.5 times as fast on the R36SX

For CFW developers (and their agents) who ship `picodrive` on a slow
handheld. Written for the R36SX: a MIPS 74Kc at 900 MHz, one core, DSP ASE
rev 2, 32 KB of data cache and 32 KB of instruction cache with 32-byte
lines, no second-level cache, and 32 TLB entries.

- **Code:** <https://github.com/X7-Game/picodrive>, branch `master`: X7
  Game's fork of `libretro/picodrive`, with the newest changes of the author's
  repository (`irixxxx/picodrive` at `ea492cc`). Every change is one commit,
  and its message says what it does and why.
- **Licence:** PicoDrive's own (file `COPYING`), and MAME's old one for the
  SH2 core. Both forbid commercial use. The changes are under the same
  licences. This isn't GPL code: don't mix it into GPL projects.
- **To use it:** build the branch in place of the old core. On a MIPS CPU
  with revision 2 of the DSP ASE and 32-byte cache lines add
  `-mdspr2 -DMIPS_PREF30`. The core's name and the format of save states are
  the same. The order of the functions (section 5) needs GNU ld 2.43 or
  later; the makefile leaves it out with an older one.

## 1. Results

Frames per second when nothing holds the core back: no frame limit, every
frame drawn, no sound or picture going to the system. A script played into
each of the 33 32X games and saved states on the way. The table has the place
in each game where the original was slowest, 600 frames with the buttons
moving, measured on the console:

| Game | Original | Fork | | With the option | |
|---|---|---|---|---|---|
| Star Wars Arcade | 43 | 59 | +37% | 66 | +52% |
| After Burner Complete | 44 | 60 | +37% | 58 | +33% |
| Kolibri | 52 | 84 | +62% | 100 | +93% |
| Darxide | 52 | 80 | +52% | 80 | +53% |
| Metal Head | 54 | 73 | +37% | 74 | +38% |
| Mortal Kombat II | 54 | 97 | +80% | 110 | +104% |
| Virtua Fighter | 56 | 77 | +39% | 78 | +40% |
| Primal Rage | 56 | 97 | +74% | 99 | +76% |
| Spider-Man - Web of Fire | 56 | 78 | +39% | 81 | +44% |
| Space Harrier | 62 | 96 | +56% | 96 | +56% |
| Motocross Championship | 62 | 111 | +79% | 108 | +75% |
| WWF WrestleMania | 64 | 108 | +67% | 107 | +67% |
| RBI Baseball '95 | 65 | 152 | +134% | 152 | +134% |
| Virtua Racing Deluxe | 66 | 93 | +41% | 94 | +42% |
| Knuckles' Chaotix | 68 | 102 | +50% | 105 | +55% |
| Cosmic Carnage | 68 | 103 | +51% | 102 | +50% |
| BC Racers | 69 | 101 | +47% | 101 | +47% |
| Brutal | 71 | 101 | +43% | 101 | +43% |
| T-MEK | 71 | 111 | +57% | 114 | +61% |
| Star Trek - Starfleet Academy | 71 | 106 | +49% | 104 | +46% |
| World Series Baseball | 71 | 101 | +41% | 106 | +48% |
| Tempo | 72 | 89 | +23% | 89 | +23% |
| WWF Raw | 75 | 104 | +40% | 104 | +40% |
| Pitfall | 76 | 125 | +64% | 124 | +63% |
| NBA Jam TE | 79 | 119 | +50% | 119 | +51% |
| NFL Quarterback Club | 79 | 124 | +57% | 125 | +57% |
| Zaxxon's Motherbase 2000 | 81 | 122 | +51% | 122 | +51% |
| FIFA Soccer 96 | 81 | 137 | +68% | 137 | +68% |
| Toughman Contest | 82 | 94 | +15% | 104 | +27% |
| Blackthorne | 90 | 149 | +65% | 153 | +69% |
| Stellar Assault | 91 | 154 | +68% | 154 | +68% |
| Doom | 92 | 156 | +70% | 155 | +69% |
| 36 Great Holes Starring Fred Couples | 126 | 220 | +74% | 211 | +67% |
| **Average of 33 games** | | | **+54%** | | **+56%** |

- **Original** is `libretro/picodrive` at `1890c29` (September 2026), the one
  X7 Game shipped. The author's version `ea492cc` was 2 to 4% faster than that
  on the console.
- **With the option** is `picodrive_pwm_irq_opt`, see section 4. It's off by
  default.
- The same scene can differ by up to 4% from one measurement to the next.
- Full speed is 60, and 50 for Darxide, a European game.

The nine slowest in RetroArch, with picture, sound, the frame limit and X7's
automatic frame skip, 900 frames each. "Drawn" is how many of the pictures
were drawn and not left out:

| Game | Original | drawn | Fork | drawn | With the option | drawn |
|---|---|---|---|---|---|---|
| Star Wars Arcade | 45.8 | 49% | 57.3 | 74% | 58.8 | 91% |
| After Burner Complete | 50.5 | 35% | 58.2 | 73% | 58.7 | 72% |
| Kolibri | 59.2 | 54% | 59.8 | 100% | 60.0 | 100% |
| Darxide (50 Hz) | 49.8 | 90% | 50.1 | 100% | 50.1 | 100% |
| Metal Head | 59.7 | 55% | 60.0 | 100% | 59.7 | 100% |
| Mortal Kombat II | 59.9 | 76% | 60.0 | 100% | 59.9 | 100% |
| Virtua Fighter | 58.6 | 65% | 59.7 | 100% | 60.0 | 100% |
| Primal Rage | 59.2 | 75% | 60.0 | 100% | 60.0 | 100% |
| Spider-Man - Web of Fire | 59.8 | 73% | 59.7 | 100% | 59.7 | 100% |

### Reusing translated blocks whose input has not changed

The newest change keeps the SH2 input bytes (code and literals) of every
translated block. The next time an inactive block is needed, it compares the
saved bytes with the current memory; if nothing changed, it runs the host code
already built instead of translating the block again. A changed block is
rebuilt as before.

On the same 33 console scenes (600 frames, buttons moving) the average went
from 108.5 to 110.9 frames per second, **+2.0%** (geometric mean of the 33
ratios). Cosmic Carnage gained most:

| Game | Before | After | |
|---|---|---|---|
| Cosmic Carnage | 102.5 | 143.9 | +40.4% |
| Virtua Racing Deluxe | 93.5 | 101.9 | +9.0% |
| Virtua Fighter | 77.4 | 80.7 | +4.2% |
| Mortal Kombat II | 97.0 | 100.0 | +3.0% |
| WWF Raw | 104.1 | 106.8 | +2.6% |
| 36 Great Holes Starring Fred Couples | 219.9 | 225.0 | +2.3% |
| **Average of all 33 games** | | | **+2.0%** |

24 of the 33 scenes were faster and 9 slower. The largest apparent slowdowns
were Kolibri (83.8 to 80.8 fps, -3.6%), T-MEK (111.2 to 108.4, -2.6%) and
After Burner Complete (60.0 to 59.0, -1.6%), all within the 4% variation of
repeated runs on the console. Apart from Cosmic Carnage, gains were between
0.3% and 9.0%.

In RetroArch, with the frame limit, automatic frame skipping, picture and
without sound, seven of the nine slowest games still drew all 900 pictures.
The two that needed frame skipping drew fewer. Over four paired runs of 900
frames each:

| Game | Fork drawn (median) | With reuse | Fork fps | With reuse |
|---|---|---|---|---|
| Star Wars Arcade | 667.5 | 640 | 57.05 | 56.43 |
| After Burner Complete | 640.5 | 558 | 58.78 | 58.37 |

Part of this is the 2 to 4% cost the original fork's function order paid for
the added code (section 5). The order has not yet been remade for this change.

The other systems gain too. In a simulator of the CPU, 50 scenes from save
states: Mega Drive +44%, Sega Pico +32%, SG-1000 +8%, Game Gear +8%, Master
System +5%. None of them got slower.

## 2. What was changed

| Part | What it does now | Files |
|---|---|---|
| Memory access of the translated SH2 code | Reads took 14 or 15 instructions through a map, writes a jump to a C function that the CPU can't predict, 20,000 to 30,000 times a frame. Helpers in MIPS code now do what games do most: all plain reads, writes to SDRAM, the data array and the frame buffer | `cpu/drc/emit_mips.c`, `pico/32x/memory.c` |
| Reusing translated blocks and unchanged writes | A translated block keeps its input bytes and runs again if they have not changed. SDRAM and data-array writes that store the value already there no longer throw its translation away | `cpu/sh2/compiler.c`, `pico/32x/memory.c` |
| Waiting loops | An SH2 that waits for the other one was only stopped after 7 or 9 reads, and the next sound interrupt, 22,000 times a second, started it all over again. Turns of the loop that can only read the same again are left out, and their cycles are counted. RBI Baseball '95 waits at the serial port, 60,000 turns a frame, which nothing had stopped before | `cpu/sh2/compiler.c`, `pico/32x/memory.c`, `pico/32x/sh2soc.c` |
| Joining the two pictures | The Mega Drive's picture was converted, written, read again and overwritten with the 32X's. Now each pixel is written once, picked from both 4 at a time | `pico/32x/draw.c` |
| FM sound | One loop for each of the chip's 8 algorithms. As many samples as possible at once, by working out when an envelope can change next. No branch for silence | `pico/sound/ym2612.c` |
| FM writes | Every write to the chip rendered the sound up to there: 150 times a frame in Mortal Kombat II. 99% of the writes change nothing. They are noted down, and the sound goes on in one piece | `pico/sound/sound.c`, `pico/memory.c` |
| Mega Drive tiles | 8 pixels in 27 clocks with the DSP instructions, whatever is transparent. It was 29 to 56, and about 25 more for the call | `pico/draw.c` |
| Fills of the frame buffer | Whole cache lines. Mortal Kombat II fills 41,000 words a frame | `pico/32x/memory.c` |
| Tables | Four tables of 128 to 256 KB made smaller, 580 KB less in all. The TLB only covers 1 MB, and a miss there costs as much as two cache misses | `cpu/fame`, `cpu/cz80`, `pico/sound/ym2612.c`, `pico/32x/memory.c` |
| Places in memory | Functions and variables lie in an order that suits the caches and the TLB: 54% fewer misses of the instruction cache, 69% fewer of the TLB | `platform/libretro/order-mips.ld` |

Most of it helps the other systems too, as they share the 68000, the Z80, the
sound and the drawing.

## 3. How every change was judged

A change was only kept if the games couldn't tell the difference:

- **68 scenes** from save states, 57 of them from all 33 32X games: every
  picture, all of the sound, the memory and the complete save state at the end
  are the same, bit for bit, as with the version before.
- **335 games of all systems** from power on with scripted buttons, 20 seconds
  or more each: the same. (Of the Sega CD only a test disc.)
- **The 33 32X games again with frames skipped at random**, as RetroArch's
  automatic frame skip does it, and with the two faster renderers: the same.
- **176 more scenes from real play** in 22 of the 32X games, 10 seconds each
  with the buttons moving: the same. Half of them again with frames skipped.
- **No game stops** in 222 scenes from real play of all 33 32X games, 25
  seconds each.
- **Random tests** for the parts that have all of their work in one place: the
  FM renderer and its writes against the old code, 8 million flag results of
  the Z80, tile rows, the LFO table, 20 million sums with a carry.
- **Saves from the original** load in the fork, and back: states and in-game
  saves of 167 games, all systems but the Sega CD. (The original can't load
  states of Sega Pico games, not even its own, see section 6.)
- **The same on a PC's CPU:** 212 games, for the parts that aren't for MIPS.

The same-value-write and block-reuse changes (commit `ce4649f5`) gave the same
result as the previous build in 13 of the 14 quick PC scenes. Cosmic Carnage is
the remaining one; its pictures differ because of the same-value-write change,
the known exception described above. That build was timed on the console in
the 33 game scenes above and nine real RetroArch scenes. Its real-play results
showed the cost in the two slowest games; the function order was not yet
retuned for it.

The newest change retunes the function order for those reuse checks. It gives
the same result as the build above in all 14 quick PC scenes. In the cycle
simulator over the eight slowest scenes, its average is 0.7% higher: Star Wars
Arcade rises from 68.7 to 70.5 frames per second (+2.6%) and After Burner
Complete from 63.8 to 67.7 (+6.0%), Virtua Racing Deluxe stays at 96.5, and
Virtua Fighter falls 0.9% to 1.3%. These are simulated cycles, not console or
real-play RetroArch timings. The retuned layout still needs measuring on the
console. The full PC comparison against the previous build matched in every
group, including 176 real-play scenes, 222 hang checks, and save states across
all systems.

Everything runs on a PC: `qemu-mipsel` runs the console's own binaries and
gives the same checksums as the console.

## 4. The option for sound interrupts

Many 32X games play their sound through the 32X's own channel (PWM), with an
interrupt for each sample, 22,000 times a second. PicoDrive has a switch that
lets a game prepare up to three samples per interrupt if it fills the whole
buffer anyway. If the buffer runs empty or over, it goes back to one. Only the
menu of the standalone version had it. In this fork it's a core option:

    picodrive_pwm_irq_opt = "enabled"

It makes a difference in 11 of the 33 games, 6% on average: 19% in Kolibri, 13%
in Mortal Kombat II, 11% in Star Wars Arcade and Toughman Contest. The others
don't use the sound that way and stay as they are.

The author's hint says that it may break sound. In 10 seconds of each of the
33 games it didn't: 22 sound exactly the same, sample by sample, and in the
other 11 the sound is a few milliseconds earlier or later, as loud as before
and without more clicks or noise. That was compared by a program, not by ear.

## 5. What we learned about the 74K

- **The order of the functions matters more than any single loop.** The
  32X's code doesn't fit into 32 KB: 68000, two SH2s, Z80, sound and drawing
  take turns all the time. Which functions share a place in the cache is luck,
  and a small change anywhere rolls the dice again: 18 changed lines brought
  back 3,000 of the 13,000 misses that the first order had saved. So the order
  is worked out from recordings of what 90 scenes run, by a program that tries
  out orders and counts the misses. It has to be the last step, as it only
  fits the code it was made for.
- **`-fvisibility=hidden`:** all 1,046 functions were visible from outside
  because libretro's build has no list. Then every call goes through a table.
  Without that the core is 200 KB smaller.
- **`-O2` for most files:** `-O3` is only worth it for the four files with
  the drawing loops and the FM chip. It's the size again.
- **A jump to an address from a table is never predicted** (about 15 cycles
  each), other than a return. So: no tables of functions for small jobs.
- **`PREF 30` (prepare for store)** for lines that are filled completely:
  storing 32 bytes that aren't in the cache takes 34 cycles instead of 115. It
  clears the whole line, so it must never touch a line that isn't overwritten
  completely.

## 6. What is different from the original

- **Core options:** `picodrive_pwm_irq_opt` is new. "Input Device 1" and
  "Input Device 2" are still there; the author's version dropped them.
- **Save states:** the format of `libretro/picodrive` from September 2026, so
  old states go on working. The author's newest version reads them wrongly in
  two places.
- **Fixed:** states of Sega Pico games crashed or went silent after a restart
  of the emulator, because they held an address in memory. On the console that
  was 11 of 12 restarts with the original, and none with the fork.
- **Fixed:** BC Racers froze during a race in 5 of 15 test runs with the
  original, and in none of 45 with the fork. The author's newest changes did
  that.
- **Fixed:** the 68000's `ADDX.L`, `SUBX.L` and `NEGX.L` could lose a carry, so
  sums of 64 bits were wrong now and then. None of the games in the tests
  noticed.
- **Start now:** QuackShot (World) (Rev A) on the Mega Drive, and on the Game
  Gear Micro Machines 2, The Majors Pro Baseball, World Series Baseball (Rev
  A) and World Series Baseball '95.

## 7. What is left

- **Star Wars Arcade and After Burner Complete** still need some frame skip:
  57 and 58 frames per second in RetroArch at their slowest, with 74% and 73%
  of the pictures drawn. With the option Star Wars Arcade comes to 59 and 91%.
  In both games the two SH2s signal each other all the time, so the emulator
  switches between them about 2,000 times a frame, and their code never stays
  in the instruction cache for long: 18,000 to 19,000 misses a frame, when
  Mortal Kombat II has 5,000.
- Not tested: real Sega CD games (only the BIOS and a test disc), and the
  sound by ear.
- In every version, Greatest Heavyweights (USA) stops with a division by zero
  if Start is hammered during the intro.

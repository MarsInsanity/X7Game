# X7 Game

X7 Game is a custom firmware for the **R36SX (V2.6 variant)**. It replaces the
stock hOS firmware with a **Linux 7.2** based OS, built to be lightweight but
modern and fully featured.

> **Pre-release:** this is a customer preview. Please report what you find
> (see [Reporting problems](#reporting-problems)).

## Features

### 9+ systems

X7 Game plays games from 9+ systems: NES, SNES, Game Boy, Game Boy Color,
Game Boy Advance, Master System, Mega Drive, PlayStation and FBA (arcade).

### Based on RetroArch

Games run in RetroArch, which offers a high degree of flexibility.

### In-game hotkeys

| Hotkey | Action |
|---|---|
| FN | Menu |
| FN + R1 | Save state |
| FN + L1 | Load state |
| FN + R2 | Fast-forward |
| FN + VOL+ / VOL- | Brightness |

### USB shell for debugging

Connect the console's **OTG** USB-C port to a PC and you can send Linux
commands straight to the console, for easy debugging. First switch on
**Settings › System › Developer options › USB debug shell** (Developer options
appears after pressing **A** seven times on *Build number* in About). In PuTTY:
**Connection type: Serial**, **Serial line:** the COM port Windows shows in Device Manager
(e.g. COM5), **Speed: 115200**, then **Open** and press Enter.

### Interactive interface

A functional, interactive interface for browsing your games.

## Install

1. Download the X7 Game `.img` from the [releases](../../releases) and flash
   it to a TF card with [Raspberry Pi Imager](https://www.raspberrypi.com/software/).
   This erases the card, so keep your stock card as it is.
2. Insert the TF card into the console's **TF1** slot and switch it on.
3. Once the installation is complete, switch the console off and copy your
   games into the `X7DATA/roms` folder on the card.

## Update

1. Copy the `.x7update` file into the top level of the **X7DATA** drive.
2. Insert the TF card into the console and switch it on.

## Reporting problems

Open an [issue](../../issues) with a photo of the screen.

## Building

The GitHub workflow (`.github/workflows/build.yml`) builds the image; it can
be started by hand (Actions > Build X7 Game > Run workflow). Locally, on Linux
or WSL:

```
sudo apt install build-essential bc bison flex cpio rsync unzip file wget python3 git libssl-dev
scripts/build.sh [OUTPUT_DIR]   # images in output/images/
```

The first build takes about an hour (it builds the toolchain).

## Credits and licences

X7 Game is free software under the **GNU General Public License v3.0 or
later** ([LICENSE](LICENSE)). The kernel patches and the board description
are under **GPL-2.0**, like the Linux kernel. X7 Game builds on:

- **[NZEUS Deck](https://github.com/nzeuslab/nzeus-deck)** by NZEUS LAB
  (Naser Ashknani), GPL-3.0-or-later (its Linux kernel code GPL-2.0): the
  R36S kernel drivers, boot files and USB serial shell, and the hardware
  findings behind them.
- **[linux-hichip](https://github.com/SiarheiVolkau/linux-hichip)** by
  Siarhei Volkau, GPL-2.0: the HiChip HC16xx Linux kernel (built from X7
  Game's [fork](https://github.com/MarsInsanity/linux-hichip), tag
  `x7game-base-da5f1a22`).
- **[Buildroot](https://buildroot.org/)**, GPL-2.0-or-later: the build
  system. Every package keeps its own licence; `make legal-info` writes them
  all to `output/legal-info`.
- **[RetroArch](https://github.com/libretro/RetroArch)** 1.22.2 by the
  libretro team, GPL-3.0-or-later.
- **[libudev-zero](https://github.com/illiliti/libudev-zero)** by illiliti,
  ISC.
- The libretro cores, each under its own licence. Several allow only
  non-commercial use (marked *n-c*); X7 Game is free and never sold, and
  anyone selling a product based on it must leave those cores out.

  | Core | Upstream | Licence |
  |---|---|---|
  | FCEUmm | [libretro/libretro-fceumm](https://github.com/libretro/libretro-fceumm) | GPL-2.0-or-later |
  | Snes9x 2005 | [libretro/snes9x2005](https://github.com/libretro/snes9x2005) | Snes9x licence (*n-c*) |
  | Gambatte | [libretro/gambatte-libretro](https://github.com/libretro/gambatte-libretro) | GPL-2.0 |
  | gpSP | [libretro/gpsp](https://github.com/libretro/gpsp) | GPL-2.0-or-later |
  | PicoDrive | [libretro/picodrive](https://github.com/libretro/picodrive) | PicoDrive licence (*n-c*); its SH2 code MAME licence (*n-c*); libchdr BSD-3-Clause; emu2413 MIT; zlib Zlib; Tremor BSD-3-Clause; dr_libs Unlicense or MIT-0; LZMA SDK public domain; zstd BSD-3-Clause or GPL-2.0 |
  | Beetle PCE Fast, Beetle WonderSwan, Beetle VB (Mednafen) | [libretro/beetle-pce-fast-libretro](https://github.com/libretro/beetle-pce-fast-libretro), [libretro/beetle-wswan-libretro](https://github.com/libretro/beetle-wswan-libretro), [libretro/beetle-vb-libretro](https://github.com/libretro/beetle-vb-libretro) | GPL-2.0-or-later |
  | RACE | [libretro/RACE](https://github.com/libretro/RACE) | GPL-2.0-or-later |
  | Stella 2014 | [libretro/stella2014-libretro](https://github.com/libretro/stella2014-libretro) | GPL-2.0 |
  | ProSystem | [libretro/prosystem-libretro](https://github.com/libretro/prosystem-libretro) | GPL-2.0-or-later; bupboop Zlib |
  | Handy | [libretro/libretro-handy](https://github.com/libretro/libretro-handy) | zlib licence (Blip_Buffer LGPL-2.1-or-later) |
  | FB Alpha 2012 CPS-1, CPS-2, Neo Geo | [libretro/fbalpha2012_cps1](https://github.com/libretro/fbalpha2012_cps1), [_cps2](https://github.com/libretro/fbalpha2012_cps2), [_neogeo](https://github.com/libretro/fbalpha2012_neogeo) | FB Alpha licence (*n-c*), MAME licence (*n-c*); zlib and minizip Zlib; Neo Geo also LZMA SDK public domain, un7z BSD-3-Clause |
  | PokeMini | [libretro/PokeMini](https://github.com/libretro/PokeMini) | GPL-3.0-or-later (its free Pokémon mini BIOS included) |
  | a5200 | [libretro/a5200](https://github.com/libretro/a5200) | GPL-2.0 |
  | Gearcoleco | [drhelius/Gearcoleco](https://github.com/drhelius/Gearcoleco) | GPL-3.0 |
  | FreeIntv | [libretro/FreeIntv](https://github.com/libretro/FreeIntv) | GPL-2.0-or-later |
  | vecx | [libretro/libretro-vecx](https://github.com/libretro/libretro-vecx) | GPL-3.0 |
  | O2EM | [libretro/libretro-o2em](https://github.com/libretro/libretro-o2em) | Artistic-2.0 |
  | blueMSX | [libretro/blueMSX-libretro](https://github.com/libretro/blueMSX-libretro) | blueMSX licence (zlib-style); its openMSX-derived parts GPL-2.0-or-later; the [C-BIOS](http://cbios.sourceforge.net/) MSX, MSX2 and MSX2+ BIOS ROMs installed with it BSD-2-Clause (only these; none of the repository's other machine ROMs) |
  | Fuse | [libretro/fuse-libretro](https://github.com/libretro/fuse-libretro) | GPL-3.0-or-later (the libretro port), Fuse and libspectrum GPL-2.0-or-later, zlib Zlib, bzip2 bzip2 licence; the ZX Spectrum ROMs it builds in are © Amstrad, which allows their distribution with emulators |
  | Caprice32 | [libretro/libretro-cap32](https://github.com/libretro/libretro-cap32) | GPL-2.0-or-later; the Amstrad CPC ROMs it builds in are © Amstrad, which allows their distribution with emulators |

- **[PCSX4All](https://github.com/gameblabla/pcsx4all_rs97_rg350)**,
  gameblabla's RG350 fork (from PCSX / PCSX-df / PCSX-R, with work by
  Franxis & Chui, Unai, Ulrich Hecht, notaz (PCSX ReARMed), Dmitry Smagin,
  senquack and gameblabla), GPL-2.0-or-later, its MIPS dynarec MIT, minizip
  Zlib.
- **[libchdr](https://github.com/rtissera/libchdr)** by Romain Tisserand,
  BSD-3-Clause.
- **[SDL](https://www.libsdl.org/)** 1.2, LGPL-2.1-or-later; SDL 2, SDL_image, SDL2_image and SDL_ttf, Zlib.
- **[FreeType](https://freetype.org/)**, FTL or GPL-2.0-or-later: portions of this software are copyright © 2026 The FreeType Project (www.freetype.org). All rights reserved.
- **[libpng](http://www.libpng.org/pub/png/libpng.html)**, libpng License 2.0.
- **[zlib](https://zlib.net/)** by Jean-loup Gailly and Mark Adler, Zlib.
- **[Roboto](https://github.com/google/fonts/tree/main/ofl/roboto)** and
  **Noto Sans** SC, JP and Arabic, The Roboto and Noto Project Authors, SIL
  Open Font License 1.1.
- **[stb_image](https://github.com/nothings/stb)** 2.34 by Sean Barrett and
  contributors, MIT or public domain (Unlicense); its licence text is in
  `LICENSE.stb_image`.

Hardware research used (no code copied):
[TreeFrogUI](https://github.com/tzubertowski/TreeFrogUI),
[LilSmokeOS](https://github.com/josepilas/LilSmokeOS) and
[ShallotsOS](https://github.com/MarsInsanity/ShallotsOS).

**Stock board files:** `br2-external/board/r36sx/stock/` holds the console
manufacturer's own board description files (`Bubbles.scr`, `dtb.bin`),
unmodified. The factory bootloader reads them at power-on, so the card image
must contain them. They remain the manufacturer's.

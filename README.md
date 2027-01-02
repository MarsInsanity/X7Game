<p align="center">
  <a href="https://github.com/MarsInsanity/X7Game/releases/latest"><img src="docs/images/x7game-banner.png" alt="X7 Game: intelligent game OS, extreme performance. PSX performance +14%, compared with X7 Game v0.5.0 RC1. Download"></a>
</p>
<h3 align="center">A beautiful, intelligent game OS that fully replaces the R36SX's stock OS.</h3>
<p align="center">
Based on <a href="https://github.com/nzeuslab/nzeus-deck">NZEUS Deck</a> and SiarheiVolkau's <a href="https://github.com/SiarheiVolkau/linux-hichip">port of the Linux 7.2 kernel</a>, X7 Game is a lightweight, modern custom firmware made for retro gaming, with an open-source kernel that makes it extremely tunable and friendly for developers.
</p>

<p align="center">
  <a href="https://github.com/MarsInsanity/X7Game/releases/latest"><img src="https://img.shields.io/github/v/release/MarsInsanity/X7Game?include_prereleases&style=flat-square&label=download&color=5b4fcf" alt="Download release"></a>
  <a href="docs/USER-GUIDE.md"><img src="https://img.shields.io/badge/user_guide-read-7d72e0?style=flat-square" alt="User guide"></a>
  <a href="https://youtube.com/shorts/pt9wuKSl7C8"><img src="https://img.shields.io/badge/demo-YouTube-7d72e0?style=flat-square&logo=youtube&logoColor=white" alt="Demo video on YouTube"></a>
  <a href="https://github.com/X7-Game/x7-scraper/releases"><img src="https://img.shields.io/badge/box_art-X7_Scraper-7d72e0?style=flat-square" alt="X7 Scraper: box art for your games"></a>
  <a href="https://github.com/MartStartIV/PortsForX7GameCFW_OS"><img src="https://img.shields.io/badge/ports-For_X7_Game-7d72e0?style=flat-square" alt="Ports for X7 Game CFW OS"></a>
  <a href="https://discord.gg/JYFsmBYFBd"><img src="https://img.shields.io/badge/chat-TreeFrogUI_Discord_(X7_Affiliated)-7d72e0?style=flat-square&logo=discord&logoColor=white" alt="TreeFrogUI Discord server (X7 Affiliated)"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/licence-GPL--3.0-9b93ea?style=flat-square" alt="GPL-3.0 licence"></a>
</p>

<p align="center"><sub>
  <b>For V2.6, V2.7 and V3.0 firmware.</b> V2.7 and V3.0 consoles have a protected bootloader and need the <code>v27protected</code> image (see <a href="#install">Install</a>).<br>
  <b>Release candidate:</b> please report what you find (see <a href="#support">Support</a>).<br>
  <b>AI generation disclosure:</b> a mix of frontier and local LLMs were used to develop this project, please be aware.
</sub></p>

## Why X7 Game

When you buy an R36S nowadays, you have a high likelihood of getting a dud that
can barely even run PS1. These are known as the SF3000/GB350 clones of the R36S,
and they've become a widespread problem amongst new R36S buyers. Usually you
should return these units, but if you can't, X7 Game OS is the solution.

- **On in 5 seconds.** X7 Game OS takes about 5 s from the power switch to your
  games. The console's chip has no real sleep mode, so a fast start makes up
  for it. There is also an optional standby (**Settings › Battery › Use
  standby**): POWER turns the screen off and pauses the game, and holding POWER
  switches the console off.
- **Back where you left off.** Press POWER in the middle of a game: the next
  start puts you back at the same spot, in about 7.5 s. Or hold FN: the Game
  Switcher shows a picture of every game you left, and **A** goes back in.
- **3D interactive effects.** X7 Game OS offers an interactive feast of
  animated 3D UI elements sprinkled throughout the OS: 3D cartridges and CDs
  going into their consoles, the storage, memory and battery bars expanding
  when their settings pages open, and a fun Easter egg tucked into the About
  page. It is supposed to remind you that this low-end device isn't entirely
  e-waste.
- **58 systems.** From NES, SNES, Game Boy and Mega Drive to PlayStation, Neo
  Geo and arcade, and computers such as the Commodore 64, the Amiga and DOS
  PCs. Games run in the full RetroArch instead of a light libretro frontend, so
  you get all its options. PlayStation runs in PCSX4All, or in PCSX-ReMIPSed
  under RetroArch. Many systems have more than one emulator: pick another for a
  whole system or for a single game. The
  [user guide](docs/USER-GUIDE.md#where-games-go) has the full list with the
  BIOS files each system needs.
- **Emulators made for this console.** Most emulators expect a faster chip, so
  X7 Game has its own versions of eight of them. Super Nintendo games run 2.6
  times as fast as in the original on average, PlayStation games up to 63%
  faster, and Neo Geo games that don't fit in memory run anyway. See
  [Modified emulators](#modified-emulators).
- **Parental controls.** For parents who decided to hand this hunk of junk
  down to their kids after realizing they've been scammed and figured "I'll
  just buy an Odin 3."
  - Block apps, games and even entire systems in child mode.
  - Pick your child's favorites. Child mode has its own Favorites page, and
    yours stay out of it.
  - Set a play time limit; only the time actually spent playing counts. When
    it is used up, only your PIN starts a new day.
  - Child mode and its settings are locked behind a PIN, so you are in
    control. Children's saves are kept apart from yours.
- **Storage manager.** If you run out of storage, X7 Game OS helps you free
  some up. See which categories of files take up the space on your card, and
  delete what takes up the most.

## Install

Download the latest version from the
[releases](https://github.com/MarsInsanity/X7Game/releases).

Each release has two images:

| Image | For |
|---|---|
| `x7game-r36sx-<version>.img` | consoles on V2.6 firmware |
| `x7game-r36sx-v27protected-<version>.img` | consoles on V2.7 or V3.0 firmware |

If you don't know which firmware your console has, start with the first one.

**With an app:** [R36S Installer](https://github.com/Jason3x/R36SInstaller) by
Jason3x downloads X7 Game and writes the card for you. It runs on Windows, on
macOS, and on Android phones with a USB card reader. Pick **X7 Game**, switch on
**beta versions** (all releases so far are release candidates), and choose the
image from the table. This erases the card, too. Then go on with step 2.

**By hand:**

1. Download the X7 Game image (`.img.zip`) from the
   [releases](https://github.com/MarsInsanity/X7Game/releases) and flash it to
   a TF card with [Raspberry Pi Imager](https://www.raspberrypi.com/software/),
   which takes the file as it is. This erases the card, so use a different
   card from the stock one and keep the stock card as it is.
2. Insert the TF card into the console's **TF1** slot and switch it on.
   If X7 Game doesn't start, your console has the protected bootloader
   (V2.7 or V3.0 firmware): flash the `v27protected` image to the card
   instead and try again. The wrong image doesn't harm the console.
3. Once the installation is complete, switch the console off and copy your
   games into the `X7DATA/roms` folder on the card (one folder per system;
   you can sort games into your own sub-folders, and a game of several
   files goes in a sub-folder of its own: see the user guide).

X7 Game never touches the console's internal memory: putting the stock card
back makes the console exactly what it was before. The
[user guide](docs/USER-GUIDE.md) explains everything else.

### Update

From version 0.3 on:

1. Copy the `.x7update` file into the top level of the **X7DATA** drive.
   Take the one that matches your image: on V2.7 and V3.0 consoles, the
   `v27protected` one. A console refuses an update made for the other kind.
2. Insert the TF card into the console and switch it on.

## Features

### Playing

- **Favorites.** Press **X** on a game and choose **Add to favorites**. It gets
  a star, goes to the top of its list, and joins the Favorites page on Home.
- **In-game menu.** Tap FN to save, load, reset, switch cheats on or look up the
  game's buttons. Each game has nine save slots and a quick save, except in a
  few emulators that can't save states.
- **Cheats.** The `.cht` files of
  [libretro's collection](https://github.com/libretro/libretro-database/tree/master/cht)
  work as they are, PlayStation included.
- **A sharp picture.** Each system is scaled to suit the screen: in whole
  pixels, or smoothed just enough to fill it.

### Modified emulators

The console has a single, slow processor core and 128 MB of memory. So X7 Game
builds eight emulators from its own versions. Their code is public, and other
firmware can use it, too.

| System | Emulator | What X7 Game changed |
|---|---|---|
| Super Nintendo | [Snes9x 2005](https://github.com/X7-Game/snes9x2005) | **2.6 times as fast** as the original on average, measured in 17 games. With no speed limit, Star Fox went from 53 to 190 frames per second, Yoshi's Island from 58 to 187 and Doom from 49 to 157. |
| PlayStation | [PCSX4All](https://github.com/X7-Game/PCSX4ALL) | **14 to 63% faster** than in X7 Game 0.5.0-rc1: Crash Bandicoot: Warped 14%, Crash Team Racing 25%, Tekken 3 50% and Bloody Roar II 63%. In the last two, more than half of the gain comes from drawing every second line. To draw them all, set **Hi-res lines** to **full** in the GPU settings. |
| PlayStation, in RetroArch | [PCSX-ReMIPSed](https://github.com/X7-Game/PCSX-ReMIPSed) | PCSX ReARMed with PCSX4All's recompiler and its faster drawing. Only 2 to 4% slower than PCSX4All, with all of RetroArch's options. |
| Neo Geo | [FB Alpha 2012](https://github.com/X7-Game/fbalpha2012_neogeo) | **Games too big for the console's memory run anyway:** Metal Slug 3, Garou, The King of Fighters '98 and more. The King of Fighters '98 runs at full speed. |
| Arduboy | [Ardens](https://github.com/X7-Game/Ardens) | ArduGolf went from 67% of its speed to full speed. |
| DOS | [DOSBox Pure](https://github.com/X7-Game/dosbox-pure) | Commander Keen and Wolfenstein 3D run at full speed. The built-in button layouts work with the D-pad instead of an analog stick. |
| Amiga | [UAE4ALL](https://github.com/X7-Game/sf2000-uae-amiga-emulator) | Reads `.ipf` files, which are exact copies of the original disks with their copy protection. About 2,000 of the 2,500 games tried run. |
| Atari ST | [CaSTaway](https://github.com/X7-Game/sf2000-atarist-emulator) | Reads `.ipf` files, too. 304 of the 307 games tried run. |

Changes in the system help many emulators at once:

- **Bigger memory pages in the kernel** (16 KB). Metal Slug X runs 15% faster,
  Sonic the Hedgehog 2 14%, Metroid Fusion 10% and Bloody Roar II 5%.
- **Tiny numbers no longer slow the processor down.** Celeste on PICO-8 ran at
  10 to 35% of its speed. Now it's over 90%.
- **Cheaper sound.** Mixing it for the single speaker takes 0.02 ms per frame
  instead of 0.44.

The speeds were measured on the console.
[EMULATOR-PERF.md](docs/EMULATOR-PERF.md) says how, and what other firmware can
take over.

### Your games

- **Box art, names and ratings.**
  [X7 Scraper](https://github.com/X7-Game/x7-scraper/releases), a free app for
  Windows, macOS and Linux, puts them on the card. The art goes on the 3D
  cartridges and discs.
- **Works with other frontends.** The game folders have RecalBox's names. Game
  names, ratings, descriptions and favorites are kept in `gamelist.xml`, as in
  EmulationStation.
- **Search and tidy up.** Search one system or all of them, sort games into
  folders of your own, rename or delete them, and read what a game is about.
- **Copy over USB.** Connect the console to a computer and choose **Transfer
  files**: your card shows up as a USB drive.
- **BIOS checklist.** Shows which BIOS files are missing, and which are the
  wrong ones.

### Look and language

- **Your colors.** Light or dark mode, eight accent colors, and cartridge colors
  taken from the box art.
- **Three views.** Systems and games as 3D models, as a list or on a shelf.
- **16 languages.** English, Arabic (right to left), Chinese (Simplified),
  French, German, Indonesian, Italian, Japanese, Montenegrin, Portuguese
  (Brazil), Russian, Spanish, Tagalog, Thai, Ukrainian and Vietnamese. All
  except English are machine translated and may not be accurate or native
  sounding.

### Battery and updates

- **Battery page.** The last 24 hours as a graph, what used the most, and about
  how long is left. The screen can dim and the console can switch off by
  themselves.
- **Your saves come first.** POWER writes the game's save before the console
  goes off. When the battery is almost empty, the console warns you and does the
  same.
- **Easy, safe updates.** Drag an `.x7update` file into the **X7DATA** drive and
  switch on. Games, saves and settings stay. The update goes onto a second
  system partition, so a power cut can't break the running system, and you can
  go back to the previous version.

### Apps and ports

- **Built-in apps.** A File Manager with two panels, and RetroArch and PCSX4All
  with their own menus.
- **Make your own.** Put a shell script or a compiled program into a folder in
  `X7DATA/apps`, and it shows up in the Apps tab. There's a UI library with the
  console's own dialogs and keyboard, and a ready-made prompt for vibe-coders in
  the [app guide](docs/MAKING-APPS.md#12-using-ai-to-make-an-x7-game-app). Apps
  run in a sandbox and see only their own files and what you allow. The SDK for
  compiled apps isn't a download yet; the guide says how to build it.
- **Ports for X7 Game.** More games and programs from
  [PortsForX7GameCFW_OS](https://github.com/MartStartIV/PortsForX7GameCFW_OS).
- **TreeFrogUI ports.** Play ports made for TreeFrogUI, a modified stock OS for
  this console: Bad Onion, ClassiCube, Minecraft PE, Gweled, SuperTux and more.
  They aren't included: get them from the
  [TreeFrogUI Ports Collection](https://github.com/tzubertowski/TreeFrogUI_PortsCollection).
- **For tinkerers.** A Linux shell and remote control over USB, and a way to
  start an OS of your own (see [For developers](#for-developers)).

### In-game hotkeys

| Hotkey | Action |
|---|---|
| FN | Menu |
| FN (hold) | Save your place and open the Game Switcher |
| FN + VOL+ / VOL- | Brightness |
| FN + R1 | Save state |
| FN + L1 | Load state |
| FN + R2 | Fast-forward |
| FN + Y | Screenshot |

The last four are for RetroArch games: every system, except PlayStation in
PCSX4All.

## Support

No official Discord server, but you can meet me in the
[TreeFrogUI Discord server](https://discord.gg/JYFsmBYFBd), where I am open to
talk and listen to feedback. Bugs can also go in an [issue](../../issues),
with a photo of the screen.

## For developers

### USB shell

Connect the console's **OTG** USB-C port to a PC and you can send Linux
commands straight to the console. The shell is off by default: first switch on
**Settings › System › Developer options › USB debug shell** (Developer options
appears after pressing **A** seven times on *Build number* in About). In
PuTTY: **Connection type: Serial**, **Serial line:** the COM port Windows shows
in Device Manager (e.g. COM5), **Speed: 115200**, then **Open** and press
Enter. The shell is closed while child mode is on.

### Run another OS

X7 Game's kernel is one the console's bootloader accepts, including on V2.7 and
V3.0 consoles, so it can hand over to a kernel of your own with `kexec`: put
the kernel (an ELF `vmlinux`) in `os/kernel` on the X7DATA drive and switch
on. Hold **B** at power-on to start X7 Game instead. This is for developers of
custom firmware, and has not been tried on a console yet. See
[docs/OTHER-OS.md](docs/OTHER-OS.md).

### Building

The GitHub workflow (`.github/workflows/build.yml`) builds the image; it can
be started by hand (Actions > Build X7 Game > Run workflow). Locally, on Linux
or WSL:

```
sudo apt install build-essential bc bison flex cpio rsync unzip file wget python3 git libssl-dev
scripts/build.sh [OUTPUT_DIR]   # images in output/images/
```

The first build takes about an hour (it builds the toolchain).

## Credits

Thanks to the people who helped bring X7 Game to V2.7 and V3.0 consoles:

- [SiarheiVolkau](https://github.com/SiarheiVolkau) and
  [NZEUS-LABS](https://github.com/nzeuslab) (Naser), for helping with the
  support.
- [Desoxyn](https://github.com/Trademarked69), for the technical expertise.
- TheCaver, for testing.

X7 Game builds on:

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
- **[kexec-tools](https://git.kernel.org/pub/scm/utils/kernel/kexec/kexec-tools.git)**
  by Eric Biederman and contributors, GPL-2.0: `kexec`, which starts another
  kernel from the running one.
- The libretro cores, each under its own licence. Several allow only
  non-commercial use (marked *n-c*); X7 Game is free and never sold, and
  anyone selling a product based on it must leave those cores out.

  | Core | Upstream | Licence |
  |---|---|---|
  | FCEUmm | [libretro/libretro-fceumm](https://github.com/libretro/libretro-fceumm) | GPL-2.0-or-later |
  | Snes9x 2005 | [X7-Game/snes9x2005](https://github.com/X7-Game/snes9x2005), X7 Game's fork of [libretro/snes9x2005](https://github.com/libretro/snes9x2005) | Snes9x licence (*n-c*) |
  | Gambatte | [libretro/gambatte-libretro](https://github.com/libretro/gambatte-libretro) | GPL-2.0 |
  | gpSP | [libretro/gpsp](https://github.com/libretro/gpsp) | GPL-2.0-or-later |
  | PicoDrive | [libretro/picodrive](https://github.com/libretro/picodrive) | PicoDrive licence (*n-c*); its SH2 code MAME licence (*n-c*); libchdr BSD-3-Clause; emu2413 MIT; zlib Zlib; Tremor BSD-3-Clause; dr_libs Unlicense or MIT-0; LZMA SDK public domain; zstd BSD-3-Clause or GPL-2.0 |
  | Beetle PCE Fast, Beetle WonderSwan, Beetle VB (Mednafen) | [libretro/beetle-pce-fast-libretro](https://github.com/libretro/beetle-pce-fast-libretro), [libretro/beetle-wswan-libretro](https://github.com/libretro/beetle-wswan-libretro), [libretro/beetle-vb-libretro](https://github.com/libretro/beetle-vb-libretro) | GPL-2.0-or-later |
  | RACE | [libretro/RACE](https://github.com/libretro/RACE) | GPL-2.0-or-later |
  | Stella 2014 | [libretro/stella2014-libretro](https://github.com/libretro/stella2014-libretro) | GPL-2.0 |
  | ProSystem | [libretro/prosystem-libretro](https://github.com/libretro/prosystem-libretro) | GPL-2.0-or-later; bupboop Zlib |
  | Handy | [libretro/libretro-handy](https://github.com/libretro/libretro-handy) | zlib licence (Blip_Buffer LGPL-2.1-or-later) |
  | FB Alpha 2012 CPS-1, CPS-2, Neo Geo | [libretro/fbalpha2012_cps1](https://github.com/libretro/fbalpha2012_cps1), [_cps2](https://github.com/libretro/fbalpha2012_cps2), [_neogeo](https://github.com/libretro/fbalpha2012_neogeo) (Neo Geo: X7 Game's fork [X7-Game/fbalpha2012_neogeo](https://github.com/X7-Game/fbalpha2012_neogeo), which fits the biggest games in memory) | FB Alpha licence (*n-c*), MAME licence (*n-c*); zlib and minizip Zlib; Neo Geo also LZMA SDK public domain, un7z BSD-3-Clause |
  | PokeMini | [libretro/PokeMini](https://github.com/libretro/PokeMini) | GPL-3.0-or-later (its free Pokémon mini BIOS included) |
  | a5200 | [libretro/a5200](https://github.com/libretro/a5200) | GPL-2.0 |
  | Gearcoleco | [drhelius/Gearcoleco](https://github.com/drhelius/Gearcoleco) | GPL-3.0 |
  | FreeIntv | [libretro/FreeIntv](https://github.com/libretro/FreeIntv) | GPL-2.0-or-later |
  | vecx | [libretro/libretro-vecx](https://github.com/libretro/libretro-vecx) | GPL-3.0 |
  | O2EM | [libretro/libretro-o2em](https://github.com/libretro/libretro-o2em) | Artistic-2.0 |
  | blueMSX | [libretro/blueMSX-libretro](https://github.com/libretro/blueMSX-libretro) | blueMSX licence (zlib-style); its openMSX-derived parts GPL-2.0-or-later; the [C-BIOS](http://cbios.sourceforge.net/) MSX, MSX2 and MSX2+ BIOS ROMs installed with it BSD-2-Clause (only these; none of the repository's other machine ROMs) |
  | Fuse | [libretro/fuse-libretro](https://github.com/libretro/fuse-libretro) | GPL-3.0-or-later (the libretro port), Fuse and libspectrum GPL-2.0-or-later, zlib Zlib, bzip2 bzip2 licence; the ZX Spectrum ROMs it builds in are © Amstrad, which allows their distribution with emulators |
  | Caprice32 | [libretro/libretro-cap32](https://github.com/libretro/libretro-cap32) | GPL-2.0-or-later; the Amstrad CPC ROMs it builds in are © Amstrad, which allows their distribution with emulators |
  | Picante8 | [MustardOS/picante8](https://github.com/MustardOS/picante8), a fork of [Retro8](https://github.com/libretro/retro8) by Jack (jakz) | GPL-3.0; Lua MIT; Eris (save states) MIT |
  | PCSX-ReMIPSed | [X7-Game/PCSX-ReMIPSed](https://github.com/X7-Game/PCSX-ReMIPSed), X7 Game's fork of [libretro/pcsx_rearmed](https://github.com/libretro/pcsx_rearmed) with PCSX4All's MIPS recompiler | GPL-2.0; the recompiler MIT and GPL-2.0-or-later; libchdr BSD-3-Clause; LZMA SDK public domain; zstd BSD-3-Clause or GPL-2.0; miniz MIT; libretro-common MIT |
  | UAE4ALL (Amiga) | [X7-Game/sf2000-uae-amiga-emulator](https://github.com/X7-Game/sf2000-uae-amiga-emulator), X7 Game's fork of [angree/sf2000-uae-amiga-emulator](https://github.com/angree/sf2000-uae-amiga-emulator) | GPL-2.0; the FAME 68000 core by Oscar Orallo Peláez |
  | CaSTaway (Atari ST) | [X7-Game/sf2000-atarist-emulator](https://github.com/X7-Game/sf2000-atarist-emulator), X7 Game's fork of [angree/sf2000-atarist-emulator](https://github.com/angree/sf2000-atarist-emulator) | GPL-2.0-or-later; the FAME 68000 core by Oscar Orallo Peláez; [EmuTOS](https://github.com/emutos/emutos) 1.4, the free Atari ST system that comes with it, GPL-2.0-or-later |
  | DOSBox Pure | [X7-Game/dosbox-pure](https://github.com/X7-Game/dosbox-pure), X7 Game's fork of [libretro/dosbox-pure](https://github.com/libretro/dosbox-pure) | GPL-2.0-or-later |
  | Ardens (Arduboy) | [X7-Game/Ardens](https://github.com/X7-Game/Ardens), X7 Game's fork of [tiberiusbrown/Ardens](https://github.com/tiberiusbrown/Ardens) | MIT; bitsery, miniz and yyjson MIT |

- **[PCSX4All](https://github.com/X7-Game/PCSX4ALL)**, X7 Game's fork of
  gameblabla's [pcsx4all_rs97_rg350](https://github.com/gameblabla/pcsx4all_rs97_rg350)
  (from PCSX / PCSX-df / PCSX-R, with work by Franxis & Chui, Unai, Ulrich
  Hecht, notaz (PCSX ReARMed), Dmitry Smagin, senquack and gameblabla),
  GPL-2.0-or-later, its MIPS dynarec MIT, minizip Zlib.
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

## Licence

X7 Game is free software under the **GNU General Public License v3.0 or
later** ([LICENSE](LICENSE)). The kernel patches and the board description
are under **GPL-2.0**, like the Linux kernel.

**Board files:** the factory bootloader reads two small files on the card at
power-on (`Bubbles.scr`, `dtb.bin`). They are X7 Game's own, built from
`br2-external/board/r36sx/board-files/` (GPL-2.0), and based on
`rescue-board.dts` from [NZEUS Deck](https://github.com/nzeuslab/nzeus-deck).

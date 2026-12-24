# New systems: handoff for the X7 Game developer

TreeFrogUI runs 26 systems that X7 Game doesn't. Their 3D models are made and
are in this repository. What is missing is the emulators: this page lists the
folder, core, files and BIOS of each system, and every place in X7 Game that
has to change.

**State on 21 December 2026**

| | |
|---|---|
| Models: console, medium, insertion, previews | done for all 26 |
| Tried in the real frontend on a PC (home screen, launch scene) | works for all 26 |
| Cores built with X7 Game's toolchain | **none yet** |
| Speed and memory on the console | **not measured** |

Core names, file types, licences and BIOS names come from TreeFrogUI's
documents and build script, from libretro's core info files and from the
cores' own repositories. Check them again when you pin a commit.

## 1. The short version

1. Add the eight easy cores first (group A). They need no BIOS and no keyboard.
2. Then the RetroArch cores that need a BIOS, a keyboard or a mouse (group B).
3. ScummVM, OpenBOR and DOS are bigger jobs (group C).
4. **Leave out `nds` and `psp`** (group D). TreeFrogUI has them only as
   experiments, and by its own notes PSP never got past a black screen.
5. Before all 26 are in, raise two limits in the frontend (section 5).
   With groups A to C you have 62 systems plus Ports: 63 of 64.

## 2. The systems

*Folder* is the name in `X7DATA/roms` and the model's name. *Core* is the
emulator name for `systems.txt` (`<core>_libretro.so`).

### Group A: start here

| Folder | System | Core | Source | Licence | Files |
|---|---|---|---|---|---|
| `supergrafx` | PC Engine SuperGrafx | `mednafen_supergrafx` | libretro/beetle-supergrafx-libretro | GPL-2.0+ | `.sgx .pce .cue .ccd .chd` |
| `supervision` | Watara Supervision | `potator` | libretro/potator | Unlicense | `.sv .bin` |
| `gw` | Game & Watch | `gw` | libretro/gw-libretro | Zlib | `.mgw` |
| `arduboy` | Arduboy | `ardens` | tiberiusbrown/Ardens | MIT | `.hex .arduboy` |
| `tic80` | TIC-80 | `tic80` | nesbox/TIC-80 | MIT | `.tic` |
| `lowresnx` | LowRes NX | `lowresnx` | timoinutilis/lowres-nx | Zlib | `.nx` |
| `chip8` | CHIP-8 | `jaxe` | kurtjd/jaxe | MIT | `.ch8 .sc8 .xo8` |
| `vaporspec` | VaporSpec | `vaporspec` | minkcv/vm | MIT | `.vaporbin` |

### Group B: a BIOS, a keyboard or a mouse

| Folder | System | Core | Source | Licence | Files | BIOS |
|---|---|---|---|---|---|---|
| `c64` | Commodore 64 | `frodo`, or `vice_x64` | tzubertowski/libretro-frodo; libretro/vice-libretro | GPL-2.0 | frodo: `.d64 .t64 .x64 .p00 .lnx .zip`; VICE adds `.crt .prg .tap .g64 .m3u` | none |
| `vic20` | Commodore VIC-20 | `vice_xvic` | libretro/vice-libretro | GPL-2.0 | `.prg .crt .d64 .t64 .tap .20 .40 .60 .a0 .b0` | none |
| `atari800` | Atari 800 | `atari800` | libretro/libretro-atari800 | GPL-2.0+ | `.atr .xex .car .cas .atx .rom .bin .m3u` | optional |
| `atarist` | Atari ST | `castaway` | angree/sf2000-atarist-emulator | GPL-2.0 | `.st .msa` | **`tos.rom`** (TOS 1.04 UK advised) |
| `amiga600` | Amiga | `uae` | angree/sf2000-uae-amiga-emulator | GPL-2.0 | `.adf .adz .zip` | **`kick13.rom`** (or `kick20.rom`) |
| `x1` | Sharp X1 | `x1` | libretro/xmil-libretro | BSD-3-Clause | `.2d .2hd .d88 .88d .dx1 .tfd .hdm .xdf .dup .cmd .zip` | optional |
| `pc88` | NEC PC-8800 | `quasi88` | libretro/quasi88-libretro | BSD-3-Clause, MAME (n-c) | `.d88 .u88 .m3u` | **`quasi88/n88.rom`, `quasi88/n88_0.rom`**; more optional |
| `pcfx` | PC-FX | `mednafen_pcfx` | libretro/beetle-pcfx-libretro | GPL-2.0+ | `.cue .ccd .toc .chd` | **`pcfx.rom`** |
| `zx81` | Sinclair ZX81 | `81` | libretro/81-libretro | GPL-3.0 | `.p .tzx .t81` | none |
| `thomson` | Thomson MO/TO | `theodore` | Zlika/theodore | GPL-3.0 | `.fd .sap .k7 .m7 .m5 .rom` | none |
| `channelf` | Fairchild Channel F | `freechaf` | libretro/FreeChaF | GPL-3.0 | `.chf .bin` | **`sl31253.bin`** and **`sl31254.bin`** |
| `pocketstation` | PocketStation | `pokket` | mentalfoundry/Pokket | GPL-3.0 | `.mcs .pss .bin .gme .mcd` | **`pocketstation.bin`** |
| `j2me` | Java ME | `j2me` | Synaps33/FroggyKVM | GPL-2.0 text in the repository; check | `.jar .jad` | `classes.zip`, which comes with the core |

### Group C: bigger jobs

| Folder | System | Emulator | Source | Licence | Files | Needs |
|---|---|---|---|---|---|---|
| `scummvm` | ScummVM | `scummvm` | tzubertowski/TreeFrogUI_FroggyScummvm | GPL-3.0 | `.scummvm` | the game's own data files |
| `openbor` | OpenBOR | `openbor` | tzubertowski/TreeFrogUI_openbor, branch `feature/libretro-sf3000-legacy` | BSD-3-Clause | `.pak` | nothing |
| `dos` | DOS / PC | `pico286`, a program of its own | xrip/pico-286 (renamed `xrip/pico-386`) | MIT | `.img` | `x86BOOT.img` (FreeDOS, GPL-2.0) |

### Group D: not for the next update

| Folder | System | What TreeFrogUI has | Why not yet |
|---|---|---|---|
| `nds` | Nintendo DS | beebono/DSperate (GPL-3.0), standalone | Its recompilers are for ARM only. On this MIPS CPU only its interpreter is left. TreeFrogUI calls it experimental. |
| `psp` | PSP | PPSSPP, from DevBobby-REP/PPSSPP-DATAFROGSF3000 | TreeFrogUI's `docs/dev/ppsspp-investigation.md`: both ways of starting it "reached a black screen and then exited/crashed". Parked there. |

The models of both are ready, so nothing else is needed if that changes.

## 3. What to know about each core

**Wrong or missing in TreeFrogUI's own lists**
- **`x1`, not X68000.** TreeFrogUI calls its `xmil` folder "Sharp X68000" and
  installs the core as `x68k_libretro.so`, but its script builds X Millennium,
  which is a **Sharp X1** emulator. X68000 games will not run on it. The
  model is an X1.
- **`chip8` and `vaporspec` were never built there.** Its lists link
  `libretro/jaxe` and `libretro/vaporspec`, which don't exist. The real
  sources are in the table. Both have a libretro makefile and need their
  `libretro-common` submodule: `Makefile.libretro` in jaxe,
  `machine/Makefile.libretro` in vm.

**Build notes** (TreeFrogUI's `build_all.sh` and `patches/`)
- **`ardens`:** built without cmake; a 3-line patch (`ardens-sf3000.patch`).
  Needs its submodules `bitsery`, `miniz` and `yyjson`. The older `arduous`
  core is much slower and only reads `.hex`.
- **`tic80`:** needs cmake and submodules. Turn off every language but the ones
  you want (it builds with Lua) and define `TIC80_FFT_UNSUPPORTED`.
- **`gw`:** `gw-sf3000-no-zoom.patch` keeps the whole picture on screen.
- **`frodo`:** `NOLIBCO=1`, `-Wl,--allow-multiple-definition`, the
  `libretro-common` submodule, and `frodo-sf3000-autoload-r36sx.patch`, which
  also loads the game by itself at the start.
- **`vice`:** large; TreeFrogUI has it commented out. `EMUTYPE=x64` or
  `EMUTYPE=xvic`. If you build it for the VIC-20 anyway, compare it with
  frodo for the C64.
- **`castaway`, `uae`:** small patches (`castaway-linux-build`,
  `uae-posix-fs`, `uae-sf3000-fixes`). L and R change the Amiga's disk.
- **`x1`:** build in `libretro/`. Install it as `x1`, its own name.
- **`j2me`:** `froggykvm-sf3000.patch` is 15,600 lines over 55 files. Read it
  before you take it.
- **`freechaf`, `theodore`, `81`, `potator`, `lowresnx`, `quasi88`,
  `atari800`, both `mednafen` cores:** no patches; plain libretro makefiles.
- **`-mdspr2`:** TreeFrogUI turns it on for every core except FB Alpha, which
  it crashed. X7 Game uses it for Snes9x 2005 (+2% on average, up to 9%),
  PCSX-ReMIPSed and a few files of PCSX4All. Keep the other cores without it
  until measured.

**The bigger ones**
- **`scummvm`:** each game sits in its own folder with a file
  `<name>.scummvm` that holds the game's ScummVM id. The source is 2.2 GB.
- **`openbor`:** version 3.0 build 7142. No save states. The source is 1.2 GB.
- **`dos`:** pico286 is not a RetroArch core, so `x7-launch` needs a branch for
  it, as it has for PCSX4All. It emulates an 8086 to 286. A game is a folder of
  floppy images; several disks belong to one game. The alternative to try is
  libretro/dosbox-svn (GPL-2.0): it has DOSBox's MIPS recompiler
  (`risc_mipsel32.h`), but its makefile sets nothing up for MIPS.

**Memory.** The console has about 109 MiB for everything. The ones to
measure first are `pcfx`, `scummvm`, `openbor` and `j2me`.

## 4. Adding one system: the checklist

1. **The core's package:** `br2-external/package/libretro-<name>/` with
   `Config.in` and `libretro-<name>.mk`. Copy `libretro-picante8` (makefile at
   the top) or `libretro-fuse`.
2. **Its line** in `br2-external/package/libretro-cores.in`, and
   `BR2_PACKAGE_LIBRETRO_<NAME>=y` in `br2-external/configs/x7game_r36sx_defconfig`.
3. **`systems.txt`** (section 7). A system only shows once its core is
   installed, so a line that comes early does no harm.
4. **`data-folders.txt`** (section 7).
5. **What counts as a game** in that folder, if section 6 names it.
6. **BIOS:** rows in `assets/bios/bios.tsv` (section 8).
7. **Licence:** the core in `x7-frontend/src/legal.c` and in the README's
   core table.
8. **The user guide:** the table of systems in `docs/USER-GUIDE.md`.
9. **The scraper** (X7-Game/x7-scraper) already has the system and its
   medium (section 9). When the system gets its line in `systems.txt`, move
   its row in `src-tauri/src/systems.rs` up among the listed ones, in
   `systems.txt`'s order, raise `LISTED` by one, and change the two lists in
   the test `the_consoles_systems` to match. Until then the scraper tells
   the user that the system is not on the console yet.
10. **On the console:** speed, memory, buttons, save states, and whether
    SELECT reaches a core's own on-screen keyboard past the FN menu. That
    question is still open for the MSX, Spectrum and CPC too.

The model needs nothing: the folder's name is the model's name, for all 26.

## 5. Two limits in the frontend

| Limit | Now | File |
|---|---|---|
| `G_MAX_SYSTEMS` | 64 | `x7-frontend/src/games.h` |
| `WL_MAX`, which must be at least one more | 72 | `x7-frontend/src/wlist.h` |

Today there are 38 systems plus Ports. With all 26 the list is exactly full,
and `ports_system()`, which comes last, returns without a word: **the Ports
system would disappear.** Groups A to C fit (63).

I set them to 96 and 100 in a scratch copy: it builds without warnings and
shows all 26. Both numbers size arrays, so look at the memory they take.

## 6. What the game list has to learn

`hidden()` in `x7-frontend/src/games.c` hides some file types everywhere, as
saves, texts and pictures. These systems need a rule of their own, like
`ROMS_MD` and `ROMS_P8`:

| Folder | Rule |
|---|---|
| `pocketstation` | `.mcd` is a game here. Everywhere else it is a memory card and stays hidden. `save_like()` also keeps such a file from being deleted. |
| `scummvm` | Only `.scummvm` files are games. All other files are game data. |
| `dos` | A folder of `.img` disks is one game, not one per disk. |
| `j2me` | A `.jar` with a `.jad` of the same name is one game. |
| `openbor` | Only `.pak`. |
| `amiga600`, `atarist`, `x1`, `pc88`, `c64` | Several disks of one game show as several games. An `.m3u` helps where the core reads one (`vice_x64`, `quasi88`). |

If you keep `x7-browser.c`, its copy of `hidden()` needs the same.

## 7. Lines to paste

`systems.txt`, groups A to C. The order is a suggestion:

```
supergrafx     mednafen_supergrafx                             PC Engine SuperGrafx
pcfx           mednafen_pcfx                                   PC-FX
channelf       freechaf                                        Fairchild Channel F
supervision    potator                                         Watara Supervision
gw             gw                                              Game & Watch
arduboy        ardens                                          Arduboy
pocketstation  pokket                                          PocketStation
c64            frodo                                           Commodore 64
vic20          vice_xvic                                       Commodore VIC-20
amiga600       uae                                             Amiga
atari800       atari800                                        Atari 800
atarist        castaway                                        Atari ST
zx81           81                                              ZX81
thomson        theodore                                        Thomson MO/TO
pc88           quasi88                                         NEC PC-8800
x1             x1                                              Sharp X1
dos            pico286                                         DOS / PC
j2me           j2me                                            Java ME
scummvm        scummvm                                         ScummVM
openbor        openbor                                         OpenBOR
tic80          tic80                                           TIC-80
lowresnx       lowresnx                                        LowRes NX
chip8          jaxe                                            CHIP-8
vaporspec      vaporspec                                       VaporSpec
```

`data-folders.txt` already has `roms/gw`, `roms/supergrafx`, `roms/c64`,
`roms/dos` and `roms/scummvm`. The rest:

```
roms/pcfx
roms/channelf
roms/supervision
roms/arduboy
roms/pocketstation
roms/vic20
roms/amiga600
roms/atari800
roms/atarist
roms/zx81
roms/thomson
roms/pc88
roms/x1
roms/j2me
roms/openbor
roms/tic80
roms/lowresnx
roms/chip8
roms/vaporspec
```

The names are RecalBox's. It has none for `pocketstation`, `j2me`, `chip8`
and `vaporspec`. `amiga600` is its folder for A500 and A600 games.

## 8. BIOS files

All go into `X7DATA/bios`. MD5 sums from libretro's core info:

| System | File | MD5 | |
|---|---|---|---|
| `pcfx` | `pcfx.rom` | `08e36edbea28a017f79f8d4f7ff9b6d7` | required |
| `channelf` | `sl31253.bin` | `ac9804d4c0e9d07e33472e3726ed15c3` | required |
| `channelf` | `sl31254.bin` | `da98f4bb3242ab80d76629021bb27585` | required |
| `channelf` | `sl90025.bin` | `95d339631d867c8f1d15a5f2ec26069d` | optional: the Channel F II's, used instead of `sl31253.bin` when it is there |
| `x1` | `xmil/IPLROM.X1` | `eeeea1cd29c6e0e8b094790ae969bfa7` | optional |
| `x1` | `xmil/IPLROM.X1T` | `851e4a5936f17d13f8c39a980cf00d77` | optional |
| `supergrafx` | `syscard3.pce` | `38179df8f4ac870017db21ebcbf53114` | only for CD games |

No sum in the sources I used, so look them up: `tos.rom`, `kick13.rom`,
`pocketstation.bin`, and the PC-88 set in `quasi88/` (`n88.rom` and
`n88_0.rom` are required). The core info lists the optional Atari 800 files
with their sums.

## 9. The scraper

X7 Scraper (X7-Game/x7-scraper) has the 24 systems of groups A to C since its
commit `e6a7fdf`: their folders, their media models, and a rule for which
picture suits each medium. It leaves `nds` and `psp` out, as this update does.
What is left to do there is step 9 of the checklist.

For reference, the medium's picture area, and ScreenScraper's system number
(from Skyscraper's table; `-` where it has none):

| Folder | Width : height | Id | Folder | Width : height | Id |
|---|---|---|---|---|---|
| `supergrafx` | 1.1011 | 105 | `supervision` | 1.6552 | 207 |
| `pcfx` | 1.0, a ring | 72 | `gw` | 1.5152 | 52 |
| `c64` | 1.4324 | 66 | `arduboy` | 1.3448 | 263 |
| `vic20` | 2.1296 | 73 | `pocketstation` | 1.0667 | - |
| `atari800` | 1.0702 | 43 | `j2me` | 0.7895 | 302 |
| `atarist` | 1.3654 | 42 | `nds` | 0.9315 | 15 |
| `amiga600` | 1.3654 | 64 | `psp` | 1.0, a ring | 61 |
| `x1` | 1.9512 | 220 | `chip8` | 2.1292 | - |
| `pc88` | 1.9512 | 221 | `scummvm` | 1.0, a ring | 123 |
| `dos` | 1.9512 | 135 | `openbor` | 1.3333 | 214 |
| `zx81` | 2.1292 | 77 | `tic80` | 1.7647 | 222 |
| `thomson` | 2.0541 | 141 | `lowresnx` | 1.25 | 244 |
| `channelf` | 1.0366 | 80 | `vaporspec` | 1.3333 | - |

What the scraper puts on each medium:

- **A label** (`supergrafx`, `pcfx`, `channelf`, `supervision`): a scan of the
  label, or the label cut from a photo of the real cartridge or disc, or the
  box front.
- **A computer's disk, cassette or cartridge** (`c64`, `vic20`, `amiga600`,
  `atari800`, `atarist`, `zx81`, `thomson`, `pc88`, `x1`, `dos`, `scummvm`):
  the same, and the title screen when none of those exists. Photos of these
  labels are rare.
- **A screen** (`gw`, `arduboy`, `pocketstation`, `j2me`, `tic80`, `lowresnx`,
  `chip8`, `vaporspec`): the title screen, a game screen or the box front,
  shown whole. No source has pictures for `chip8` and `vaporspec`: only a
  picture of the user's own shows there. For `pocketstation` only LaunchBox
  has some.
- **A board** (`openbor`): the title screen, as for the arcade systems.

TIC-80's picture area has the shape of its own cover (240 x 136), so the cover
inside the `.tic` file would fit exactly. The scraper does not read it yet.

## 10. The models

- **Where:** `assets/models/{consoles,media,systems}/<folder>.*`, their
  scripts in `src/`. `previews/sheet_console.png` and
  `previews/sheet_system_7.png` to `_10` show them.
- **What they are:** `assets/models/README.md` says which machine each one is.
- **Checked:** every insertion is clean at all 41 moments, all are within the
  triangle and colour limits, `mkmodels.py` packs them, and
  `tests/frontend/foldermodel.sh` passes with them.
- **Three choices worth knowing:**
  - `gw` has no cartridge, so its medium is the LCD panel, which goes into
    the screen.
  - `pocketstation` docks into a PS one, because that is how it got its
    programs. The PocketStation is the medium.
  - `x1` has a lid over its floppy drive, at the owner's wish. On the real
    X1F the lid covers the cassette deck. `LID = False` in
    `src/console_x1.py` removes it.

## 11. Also in TreeFrogUI

These need no new model:

- **More arcade:** `cps3` (`fbalpha2012_cps3`, non-commercial). Not
  shipped: it keeps a game's ROMs in memory, 80 MB for the smallest and
  108 MB for Street Fighter III 3rd Strike, and a game has 60 to 70 MB on
  this console. It would need the Neo Geo core's ROM cache first.
  `mame2000` (the MAME 0.37b5 sets) is shipped, in the `mame` folder.
- **Other cores for systems X7 Game has:** quicknes, nestopia, snes9x2002,
  snes9x2005_plus, mgba, vba_next, gearboy, tgbdual, gearsystem,
  genesis_plus_gx, pcsx_rearmed, geolith and fake08, all shipped as second
  emulators. `retro8` isn't: 5 of 7 free carts stay black in it.
- **Single games:** Quake, Quake II, Doom, Wolfenstein 3D, Out Run, Cave
  Story, Flashback, Rick Dangerous, Jump 'n Bump. They belong in Ports.
- **Players:** karaoke, game music, music, video, pictures, books.

## Sources

- TreeFrogUI: <https://github.com/tzubertowski/TreeFrogUI> (`README.md`,
  `cores.md`, `build_all.sh`, `clone_cores.sh`, `patches/`, `docs/`)
- libretro's core info: <https://github.com/libretro/libretro-core-info>
- RecalBox's systems: <https://gitlab.com/recalbox/recalbox>
- ScreenScraper numbers: <https://github.com/Gemba/skyscraper>

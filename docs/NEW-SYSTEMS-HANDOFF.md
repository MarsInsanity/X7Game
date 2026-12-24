# New systems: what was added, and what is left

TreeFrogUI runs 26 systems that X7 Game did not have. 3D models of all of them
are in this repository. In December 2026 the emulators of 20 were added; this
page says why the other six are out, how a system is added, and what the
models and the scraper need to know.

| | |
|---|---|
| Models: console, medium, insertion, previews | done for all 26 |
| Emulators built with X7 Game's compiler and run on a PC | 20 systems |
| Speed and memory on the console | **not measured yet** |

## 1. The 20 that are in

`supergrafx`, `supervision`, `channelf`, `gw`, `pocketstation`, `arduboy`,
`tic80`, `lowresnx`, `chip8`, `vaporspec`, `c64`, `vic20`, `zx81`, `amiga600`,
`atari800`, `atarist`, `pc88`, `x1`, `dos` and `scummvm`.

Their emulators, files and buttons are in the Owner's Guide, their BIOS files
in `assets/bios/bios.tsv`. What is special about building one is in the
comments of its package, `br2-external/package/libretro-<name>/`.

**Not tried with a real game**, because the computer's own ROMs are needed and
nobody may pass them on: `amiga600` (Kickstart 1.3), `pc88` (NEC's ROMs) and
`pocketstation` (Sony's BIOS). They build, and end cleanly without the files.

Two things differ from TreeFrogUI:

- **`x1` is a Sharp X1**, not an X68000: TreeFrogUI calls the same core "Sharp
  X68000" and installs it under that name.
- **`dos` runs in DOSBox Pure**, not in pico286: it takes a game as one `.zip`
  and is a RetroArch core like the others.

## 2. The six that are out

| Folder | System | Why |
|---|---|---|
| `pcfx` | PC-FX | Too slow: Beetle PC-FX takes more than twice the time it has before a game does anything. |
| `thomson` | Thomson MO/TO | Theodore has Thomson's ROMs built in, and no permission to pass them on could be found. It would have to read them from `bios/`. |
| `openbor` | OpenBOR | The libretro port that TreeFrogUI built from is no longer public: its branch `feature/libretro-sf3000-legacy` is gone. |
| `j2me` | Java ME | Its `classes.zip` is a finished file; 280 of its classes have no source beside it. It has to be built from phoneME's source first. |
| `nds` | Nintendo DS | DSperate's recompilers are for ARM only. On this CPU only its interpreter is left, and TreeFrogUI calls it experimental. |
| `psp` | PSP | By TreeFrogUI's own notes PPSSPP never got past a black screen. |

Their models are ready. The game list already knows what a game is in the
folders `openbor` and `j2me`.

## 3. Adding a system: the checklist

1. **The core's package:** `br2-external/package/libretro-<name>/` with
   `Config.in` and `libretro-<name>.mk`. Copy `libretro-potator` (makefile at
   the top) or `libretro-ardens` (cmake). `tools/cores/try-core.sh` builds it
   and runs a game on a PC; its first lines say how. Try a zipped game too: a
   core that keeps zips for itself but can't read them starts none.
2. **Its line** in `br2-external/package/libretro-cores.in`, and
   `BR2_PACKAGE_LIBRETRO_<NAME>=y` in `br2-external/configs/x7game_r36sx_defconfig`.
3. **`systems.txt`** and **`data-folders.txt`**
   (`br2-external/board/r36sx/overlay/usr/share/x7game/`).
4. **The emulator's name**, and the files it opens when it takes fewer than
   the system's first one, in `x7-frontend/src/emus.c`.
5. **`tests/seconds/first.txt`:** the emulator that has the system's save
   folder. A system's second emulator goes into `ra_second()`
   (`x7-launch-retroarch.sh`) and `seconds[]` (`launch_emu.c`) instead,
   **before** an image has it: see "The save folder is each emulator's own" in
   `GAME-SWITCHER.md`.
6. **What counts as a game** in that folder, if it is not every file:
   `md_roms()` in `x7-frontend/src/games.c`, the same in `x7-browser.c`, and
   `a_game_there()` in `storscan.c`.
7. **The picture:** `ra_sharp_system()` when whole-number steps leave it small.
8. **BIOS:** rows in `assets/bios/bios.tsv`, each with where its checksum is
   from.
9. **Licence:** `x7-frontend/src/legal.c`, and the README's table.
10. **The Owner's Guide:** the table of systems, and what a player has to know.
11. **The scraper** (X7-Game/x7-scraper): it already has the 24 systems up to
    `scummvm` and `openbor`. When one gets its line in `systems.txt`, move its
    row in `src-tauri/src/systems.rs` up among the listed ones, in
    `systems.txt`'s order, raise `LISTED` by one, and change the two lists in
    the test `the_consoles_systems` to match.
12. **On the console:** speed and memory (`coretest`), buttons, save states,
    and SELECT for a core's own on-screen keyboard.

`tests/seconds`, `tests/bios/data_check.py`, `tests/arch` and
`tests/frontend/emus.sh` say what was forgotten in 3 to 9. The model needs
nothing: the folder's name is the model's name.

**Room for more:** the frontend holds `G_MAX_SYSTEMS` systems
(`x7-frontend/src/games.h`), Ports included, and `WL_MAX`
(`x7-frontend/src/wlist.h`) must be at least one more.

## 4. The scraper

X7 Scraper (X7-Game/x7-scraper) has all 26 but `nds` and `psp` since its commit
`e6a7fdf`: their folders, their media models, and a rule for which picture suits
each medium.
What is left to do there is step 11 of the checklist.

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

## 5. The models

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

## 6. Also in TreeFrogUI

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

# X7 Game — Owner's Guide

Welcome to X7 Game on your R36S / R36SX handheld. This guide explains
everything you can do with the console: setting up the SD card, finding and
playing your games, the in-game menu, the Apps and Settings tabs, keeping
the console updated, and what to do when something goes wrong.

You don't need any technical knowledge. If a step is not finished yet, this
guide says **coming soon** — the console tells you the same thing on screen.

---

## 1. First start

1. Put the microSD card in the **TF1** slot (the first one) and switch the
   console on with **POWER**.
2. The first start takes a few seconds longer than the ones after it: X7
   Game is preparing the rest of the card for your files.
3. You should see the X7 Game screen with a carousel of 3D consoles. If the
   card has no games yet, it says **No games yet** — that is normal, keep
   reading.

> The second card slot (TF2) is not used. Always use the TF1 slot.

Keep the stock card that came with the console: putting it back makes the
handheld exactly what it was before. X7 Game never touches the console's
internal memory.

## 2. The SD card: where your files go

When the card is in a PC (card reader), it shows two drives:

| Drive | What it is |
|---|---|
| **X7GAME** (small, ~48 MB) | The console's system files. You normally never need it. It holds the settings file `x7game/x7game.cfg` (all settings are commented out, so the defaults apply) and the logs in `x7game/logs/` (`boot.log` from the last start, `last-session.log` from the last session). |
| **X7DATA** (the rest of the card) | **Your files**: games, saves, BIOS files, music, videos, photos. |

You can also leave the card in and connect the console's **OTG** USB-C
port to a computer instead of taking the card out. Then the computer sees
only X7DATA — see [Connecting to a computer](#connecting-to-a-computer-use-usb-to)
below.

### Connecting to a computer (Use USB to)

Connect the console's **OTG** USB-C port to a computer. By default a dialog
"Use USB to" appears with these choices:

| Choice | What it does |
|---|---|
| **Transfer files** | X7DATA appears on the computer as a USB drive (below) |
| **USB debugging** | The USB debug shell (see section 10); only shown when Settings > System > Developer options > USB debug shell is on |
| **Charge only** | Charge the console; the debug shell stays off for this cable (below) |

The dialog starts on **USB debugging** if that choice is shown, otherwise
on **Charge only**. **A** picks the highlighted choice; **B** leaves things
as they are. The USB debug shell (and its network) follow the **USB debug
shell** developer option, as when the setting below is **Ask**; only
**Charge only** turns them off. It appears on any page the console is
resting on (Games, Apps or Settings). During a game, a transition, or while
a panel or another dialog is open, the connection waits and the question
comes as soon as the screen is free, while the cable stays connected. In
child mode the dialog does not appear and Transfer files cannot start.

**Settings > System > When connected to a computer** chooses what a new
connection does instead of asking: **Ask** (the default, the dialog above),
**Transfer files** (starts straight away), **USB debugging** (only offered
while the USB debug shell developer option is on, with the same PIN rules
as the dialog's choice) or **Charge only** (no question, no transfer). It
is saved with the other system settings and mirrored on the boot partition,
so **Charge only** keeps the debug shell and its network off from boot;
the other choices (and a missing mirrored line) leave the shell following
the **USB debug shell** developer option, with a per-cable **Charge only**
still able to turn it off. **Reset all settings** puts it back to Ask.

**Settings > System > Transfer files** starts the transfer by hand, with
the same checks as the dialog's Transfer files. If no computer is attached
yet, the transfer screen waits and says to connect the USB cable; **B** and
**Stop** work as usual.

**Transfer files.** X7DATA appears on the computer as a USB drive. This
works on Windows, macOS and Linux without drivers. Only X7DATA is given:
X7GAME, the boot partition with the security file, is never offered. While
the computer has X7DATA the console cannot use it, so it shows a
"Transfer files" screen and nothing else. Copy your files to the drive and
eject it on the computer when you are done: on Windows or macOS eject the
drive there first, as with any USB drive. iPhone and iPad have no eject,
so press **B** on the console and choose **Stop** - the console withdraws
the disk and waits 2 seconds before disconnecting, so the computer has
time to notice it is gone. The console then takes X7DATA back by itself
and re-reads the game lists. Pulling the cable ends it too.
A structurally clean X7DATA whose exFAT `dirty` flag is still set passes
the read-only check and is handed over still flagged: iPhone and Mac may
then refuse to mount it until a repair is run (the
[X7DATA check and repair](#x7data-was-not-closed-cleanly) at the next
start, or `x7-datarepair` over the USB shell).
**B** on the console offers to stop. It warns you to eject the drive on the
computer first, or files being copied may be damaged. If the drive was not
closed cleanly (the cable was pulled without ejecting), the console checks
X7DATA read-only first and, if problems are found, offers the usual
[X7DATA check and repair](#x7data-was-not-closed-cleanly) before showing
the games. If something on the console still uses X7DATA, Transfer files
cannot start and the console says so. Opening a game or an app while it is
on — for example with the Game Switcher's **FN** hold — asks first: "Transfer files
will be turned off if you open a game or an app." Auto-sleep and auto-dim
wait while the computer has X7DATA, so a long copy is never cut off.

**Charge only.** For this cable connection the USB debug shell stays off,
with its network and the remote control, even when the developer option is
on. It lasts until the cable has been unplugged for 3 seconds or more (a
brief re-plug glitch does not end it), or until **USB debugging** is chosen
again for it; the setting itself is not changed. **When connected to a
computer** set to **Charge only** does the same for every connection, from
boot on; a value other than the four offered ones keeps the shell off too.

### Where games go

Copy each game into the folder of its system inside `X7DATA/roms/`. The
folder names are the same as RecalBox's:

| Folder | Systems | Emulator | BIOS file (goes in `X7DATA/bios/`) |
|---|---|---|---|
| `nes` | Nintendo NES / Famicom | FCEUmm; QuickNES, Nestopia | — |
| `fds` | Famicom Disk System | FCEUmm; Nestopia | `disksys.rom`; optional `gamegenie.nes`, `nes.pal` |
| `snes` | Super Nintendo / Super Famicom | Snes9x 2005; Snes9x 2002, Snes9x 2005 Plus, Snes9x 2010 | — |
| `gb` | Game Boy | Gambatte; Gearboy, TGB Dual, mGBA | `gb_bios.bin` (optional; built in otherwise) |
| `gbc` | Game Boy Color | Gambatte; Gearboy, TGB Dual, mGBA | `gbc_bios.bin` (optional; built in otherwise) |
| `gba` | Game Boy Advance | gpSP; VBA-Next, mGBA | `gba_bios.bin` (optional; a built-in one is used otherwise) |
| `pokemini` | Pokémon mini | PokeMini | `bios.min` (optional; a free one is built in) |
| `virtualboy` | Virtual Boy | Beetle VB | — |
| `gw` | Game & Watch | GW | — (games are `.mgw` files) |
| `mastersystem` | Sega Master System | PicoDrive; Gearsystem, Genesis Plus GX | — |
| `megadrive` | Sega Mega Drive / Genesis | PicoDrive; Genesis Plus GX | — |
| `gamegear` | Sega Game Gear | PicoDrive; Gearsystem, Genesis Plus GX | — |
| `sg1000` | Sega SG-1000 | PicoDrive; Gearsystem, Genesis Plus GX | — |
| `segacd` | Sega CD / Mega CD | PicoDrive; Genesis Plus GX | `bios_CD_U.bin` (USA), `bios_CD_E.bin` (Europe), `bios_CD_J.bin` (Japan), or PicoDrive's longer names; one region is enough |
| `sega32x` | Sega 32X | PicoDrive | — |
| `pico` | Sega Pico | PicoDrive | — |
| `pcengine` | PC Engine / TurboGrafx-16 | Beetle PCE Fast; Beetle SuperGrafx | — |
| `pcenginecd` | PC Engine CD / TurboGrafx-CD | Beetle PCE Fast; Beetle SuperGrafx | `bios/syscard3.pce` required; the other system cards only if the BIOS option is changed |
| `supergrafx` | PC Engine SuperGrafx | Beetle SuperGrafx | `syscard3.pce` (optional, only for CD games) |
| `ngp` | Neo Geo Pocket | RACE | — |
| `ngpc` | Neo Geo Pocket Color | RACE | — |
| `wswan` | WonderSwan | Beetle WonderSwan | — |
| `wswanc` | WonderSwan Color | Beetle WonderSwan | — |
| `supervision` | Watara Supervision | Potator | — |
| `atari2600` | Atari 2600 | Stella 2014 | — |
| `atari5200` | Atari 5200 | a5200 | `5200.rom` (optional; a built-in one is used otherwise) |
| `atari7800` | Atari 7800 | ProSystem | `7800 BIOS (U).rom` (optional; `7800 BIOS (E).rom` is listed for reference) |
| `lynx` | Atari Lynx | Handy; Beetle Lynx | `lynxboot.img` (optional for Handy; Beetle Lynx needs it) |
| `colecovision` | ColecoVision | Gearcoleco | `colecovision.rom`, `coleco.rom` or `os7.u2` (also in `bios/gearcoleco/`); ADAM: `eos.rom`, `writer.rom`/`wp.rom`/`wp_r80.rom` |
| `intellivision` | Intellivision | FreeIntv | `exec.bin` and `grom.bin` |
| `vectrex` | Vectrex | vecx | — |
| `o2em` | Odyssey² / Videopac | O2EM | `o2rom.bin` required; `c52.bin`, `g7400.bin`, `jopac.bin` only when the BIOS option is changed |
| `channelf` | Fairchild Channel F | FreeChaF | `sl31253.bin` or `sl90025.bin`, and `sl31254.bin` (most games need them; a few start without) |
| `msx1` | MSX | blueMSX | C-BIOS in `bios/Machines/`, plus `bios/Databases/msxromdb.xml` (both copied in by X7 Game) |
| `msx2` | MSX2 | blueMSX | the same C-BIOS and database |
| `zxspectrum` | ZX Spectrum | Fuse | optional `bios/128p-0.rom`, `bios/256s-0.rom` etc for Pentagon/Scorpion; the default ROMs are built in |
| `zx81` | Sinclair ZX81 | EightyOne | — (the ZX81's ROM is built in) |
| `amstradcpc` | Amstrad CPC | Caprice32; CrocoDS | — (the CPC ROMs are built in) |
| `c64` | Commodore 64 | VICE; Frodo | `vice/C64/basic-901226-01.bin`, `vice/C64/kernal-901227-03.bin` and `vice/C64/chargen-901225-01.bin`; `vice/DRIVES/dos1541-325302-01+901229-05.bin` and `vice/DRIVES/dos1541ii-251968-03.bin` only when True Drive Emulation is turned on |
| `vic20` | Commodore VIC-20 | VICE | `vice/VIC20/basic-901486-01.bin`, `vice/VIC20/kernal.901486-07.bin` and `vice/VIC20/chargen-901460-03.bin`; the two `vice/DRIVES/` files as for the C64 (`dos1541-325302-01+901229-05.bin`, `dos1541ii-251968-03.bin`) |
| `amiga600` | Amiga | UAE | `kick13.rom` (Kickstart 1.3) |
| `atari800` | Atari 800 | Atari800 | `ATARIXL.ROM`, `ATARIBAS.ROM`, `ATARIOSB.ROM`, `ATARIOSA.ROM` (optional; a free replacement is built in) |
| `atarist` | Atari ST | CaSTaway | `tos.rom` or `tos.img` (optional; the free EmuTOS is built in) |
| `pc88` | NEC PC-8800 | QUASI88 | `quasi88/n88.rom`, `quasi88/n88_0.rom` (or `quasi88/n88ext0.rom`) and `quasi88/disk.rom` (or `quasi88/n88sub.rom`); optional `quasi88/n88_1.rom`, `quasi88/n88_2.rom`, `quasi88/n88_3.rom` (or `quasi88/n88ext1.rom`, `quasi88/n88ext2.rom`, `quasi88/n88ext3.rom`), `quasi88/n88n.rom`, `quasi88/n88knj1.rom`, `quasi88/n88knj2.rom` |
| `x1` | Sharp X1 | X Millennium | `xmil/IPLROM.X1` (optional) |
| `dos` | DOS | DOSBox Pure | — |
| `scummvm` | ScummVM | ScummVM | — |
| `pico8` | PICO-8 | Picante8; FAKE-08 | — (carts are `.p8` or `.p8.png`) |
| `tic80` | TIC-80 | TIC-80 | — |
| `lowresnx` | LowRes NX | LowRes NX | — |
| `arduboy` | Arduboy | Ardens | — |
| `chip8` | CHIP-8 | JAXE | — |
| `vaporspec` | VaporSpec | VaporSpec | — |
| `psx` | PlayStation | PCSX4All; in RetroArch PCSX-ReMIPSed, PCSX ReARMed | one of the 24 names PCSX4All tries automatically (`scph1001.bin`, `scph5501.bin`, `scph7001.bin`, …), which PCSX-ReMIPSed finds too; without one a built-in BIOS is used |
| `pocketstation` | PocketStation | Pokket | `pocketstation.bin` |
| `neogeo` | Neo Geo | FB Alpha 2012 Neo Geo | `neogeo.zip` next to the games, in `roms/neogeo/` |
| `mame` | Arcade | FB Alpha 2012 CPS-1, FB Alpha 2012 CPS-2 or FB Alpha 2012 Neo Geo: the one that runs the game is picked by its zip's name; MAME 2000 for the games those don't know | FB Alpha 2012 romsets; `roms/mame/neogeo.zip` next to the Neo Geo games |
| `fbneo` | FB Alpha (CPS-1, CPS-2, Neo Geo) | the same four as `mame`, picked the same way: FB Alpha 2012 CPS-1, FB Alpha 2012 CPS-2, FB Alpha 2012 Neo Geo; MAME 2000 | the same as `mame` (`roms/fbneo/neogeo.zip`) |

**PICO-8** (`pico8`): carts are `.p8` files or `.p8.png` pictures, as
the PICO-8 website gives them; the picture is the cart, so keep its name
ending in `.p8.png`. They run on Picante8, a free re-creation of PICO-8, not
on PICO-8 itself: most carts work, a few may not. A cart's own saves go in
`X7DATA/saves/`. FAKE-08, the other emulator, runs some carts better.

**Arcade games** (`mame`, `fbneo`): the emulator is found by the zip's name
(`sf2.zip`, `mslug.zip`), so don't rename the files. FB Alpha 2012 runs the
CPS-1, CPS-2 and Neo Geo games of its time. The romsets of **FB Alpha
0.2.97.29** fit best: 834 of the 845 games it knows start with them, 814 with
those of 0.2.97.35 and 795 with 0.2.97.44. MAME 2000 runs games of many
other makers; it needs the romsets of **MAME 0.37b5**, which are often named
"MAME 2000". Many sets for FB Neo or a newer MAME run in it as well, because it
also finds a file by its checksum: of 365 we tried, 149 did. A CPS-1, CPS-2 or
Neo Geo game with MAME's files starts in MAME 2000 by itself, and stays with it
(**X** in the game list changes that). The console says so when a game's files
are of another version, or when no emulator knows it.

**Neo Geo** (`neogeo`): the usual `.zip` sets, with `neogeo.zip` beside them.
`.neo` files don't run.

**The biggest Neo Geo games** (The King of Fighters '98 and later, Metal
Slug 3 to 5, Garou, SNK vs. Capcom) don't fit in the console's memory as
they are. The first time you start one, the emulator unpacks its graphics
and sound into a file in the game's save folder (for a game in
`roms/neogeo/`:
`X7DATA/saves/neogeo/FB Alpha 2012 Neo Geo/fbalpha2012_neogeo_cache/`), about
85 MB, so keep room on the card. That takes from 20 seconds to over a
minute, depending on the game and the card, and the screen says about how
long ("Getting the game ready"); later starts take a few seconds. For the
first half minute after switching on, such a game can run a little slow
while the file is read from the card. Deleting the file is safe: the next
start makes it again.

**MSX** (`msx1`, `msx2`): the first MSX game you start copies blueMSX's
`Machines` and `Databases` folders into `X7DATA/bios/`. They hold C-BIOS, a
free MSX BIOS that runs most cartridge games.

**Typing on a computer**: **SELECT** opens a keyboard on the screen on the
Commodore 64 and VIC-20 (VICE), ZX81, Amiga, Atari 800, Atari ST and DOS. In
Frodo it is **Y**. The D-pad moves over the keys, **A** presses one, and the
button that opened the keyboard closes it. The Amstrad CPC, PC-8800 and Sharp X1
have no such keyboard: a few keys are on buttons (see below).

**Commodore 64 and VIC-20** (`c64`, `vic20`): these need the computer's own
ROM files (see the table); VICE for the PC has them in its `C64`, `VIC20` and
`DRIVES` folders. Copy these folders to `X7DATA/bios/vice/`. A disk, tape or
program starts by itself.
- Disks are read without the drive's own computer, which is much faster. If a
  game stops while it loads, turn **True Drive Emulation** on: **FN + X**,
  **Quick Menu** > **Core Options**.
- A joystick game that doesn't react wants the other joystick port: SELECT,
  then the **JOYP** key.
- A game on several disks needs an `.m3u` file, as for CD games.

**Amiga** (`amiga600`): games for the Amiga 500, as `.adf` or `.ipf`
files. The Kickstart 1.3 ROM goes in `X7DATA/bios/kick13.rom`. **START** opens
the emulator's menu (disks, joystick or mouse, speed), **Y** puts in the next
disk, **L + R** switches between joystick and mouse. Number the disks of one
game (`Game1.adf`, `Game2.adf`), and they are all found. A `.zip` may hold
all the disks of a game (up to 20): don't unzip it. The disk that starts the
game goes in first, whatever its name is.
- The emulator is an Amiga 500 with 1 MB of memory, which suits most games.
  Some games get another size by themselves. If a game doesn't start, try more
  or less **Slow RAM** and **Chip RAM** in **START** > **Settings**, then choose
  **Reset Machine**. **Save Config** keeps the choice for this game.
- If you see a blue desktop with the picture of a disk instead of the game, as
  with some American games, press **L + R** for the mouse. Move the arrow onto
  the picture with the D-pad and press **A** twice, then do the same with the
  game's picture in the window that opens.
- The American versions of ten games, such as Lemmings, Leander and Battle
  Squadron, need an Amiga with 60 Hz. They get it when `(USA)` is in the file's
  name.
- Games for newer Amigas (A1200, CD32, often marked AGA) don't run.
- When a game is too much for the console, it leaves out pictures, so the sound
  stays whole.

**Atari 800** (`atari800`): the 400, 800, XL and XE computers, as `.atr`,
`.xex`, `.car` or `.cas` files. No ROM file is needed. **START** and **L** are
the Atari's own START and OPTION keys, **L2** is its SELECT, which many games
use to choose a level.

**Atari ST** (`atarist`): `.st`, `.msa` and `.ipf` disks. They run on EmuTOS, a
free Atari system that is built in. A few more games run with your Atari's own
TOS: copy it to `X7DATA/bios/tos.rom` (or `tos.img`). Version 1.02 suits most
games. **START** opens the emulator's menu, **X** is the space bar, **Y** is
Return, and holding **L + R** for 3 seconds switches between joystick and mouse.
- A `.zip` may hold all the disks of a game. To change the disk, press
  **START**, then **A** on **DISK**. A game that stays black may be waiting for
  its second disk (Gemini Wing does): put it in and press **X**.
- If you see the Atari's desktop instead of the game, switch to the mouse and
  start the game there: open disk A, then the file that ends in `.PRG`.
- On the screen keyboard **B** is Shift.
- A few copy-protected disks don't work.

**NEC PC-8800** (`pc88`): `.d88` disks. The computer's own ROM files are
needed (see the table). **Y** is the space bar, **START** is Return, and the
D-pad is the number keys 2, 4, 6 and 8; **L** and **R** change the disk in
drive 1 and 2.

**Sharp X1** (`x1`): disks as `.d88`, `.2d`, `.88d` and others. They start by
themselves, without a ROM file. **Y** is the space bar and **START** is
Return: many games ask for one of them on their title screen.

**DOS** (`dos`): a game is one `.zip` (or `.dosz`) file with all its files
inside. At the first start a list shows the programs in it: pick the game's
`.exe`, `.com` or `.bat` and press **A**. Press Right on it first, and it starts
by itself from then on. To get the list back, press **SELECT** in the game, go
to **START MENU** with **L**, and press Left on that program. What the game
saves goes to `X7DATA/saves/`; the zip stays as it is. Games up to about 1993
suit this console; later ones are too slow.
- **START** is Enter, **SELECT** opens the keyboard and the menu, and **R2** is
  Esc in most games. Buttons are set up for many games: hold **L** and press a
  direction for what is left over, such as weapons or the map.
- For a game that needs a mouse, press **SELECT**, go to **CONTROLS** and choose
  the preset **Mouse on the D-Pad**. **A** and **B** are the mouse buttons then.
- If a game runs too fast, put its year at the end of the file's name, such as
  `Game (1990).zip`: it then runs no faster than a PC of that year.
- If a game has no sound or won't start, run its `SETUP` or `INSTALL` program
  from the list first.
- Save states and the Game Switcher work once a game runs, not in the list.

**ScummVM** (`scummvm`): adventure games of LucasArts, Sierra, Revolution and
others. Each game is a folder of its own with the game's files, plus a text
file whose name you choose, ending in `.scummvm`, with the game's short name
on its only line:

```
scummvm/
  Beneath a Steel Sky/
    Beneath a Steel Sky.scummvm      (holds the word sky)
    sky.dnr
    sky.dsk
```

The short names are in ScummVM's list at
[scummvm.org/compatibility](https://www.scummvm.org/compatibility). The D-pad
moves the pointer (slower with **R2**), **A** is the left mouse button, **B**
the right one, **L** the space bar and **R** Return. **START** opens ScummVM's
menu. **Save there**: ScummVM has no save states. That menu also leads to
ScummVM's list of the games started before, in child mode too: if one of them
isn't for your child, switch off the whole system there.

**Game & Watch** (`gw`): **SELECT** shows the buttons of the unit (Game A, Game
B, Time), **START** shows what each button does.

**PocketStation** (`pocketstation`): the programs of Sony's memory card with a
screen, as `.mcs`, `.pss`, `.gme`, `.bin` or `.mcd` files. Its BIOS file is
needed, and its own menu comes first.

**TIC-80, Arduboy, LowRes NX, CHIP-8 and VaporSpec** are small game systems
made for home-made games: `.tic`; `.hex` and `.arduboy`; `.nx`; `.ch8`, `.sc8`
and `.xo8`; `.vaporbin`. An Arduboy FX game that comes as a `.hex` with an
`fxdata.bin` needs both in one `.zip`. VaporSpec has no sound. For a TIC-80
game that is played with a mouse, set **Pointer Device** to **D-Pad** (**FN +
X**, **Quick Menu** > **Core Options**).

### More than one emulator

Where the table names several emulators, the first one starts by itself: it
is the one that suits this console best. To try another, press **X** on the
system (for all its games) or on a game (for that one only) and choose with
Left/Right on **Emulator**. It is worth a try when a game looks or sounds
wrong, runs slowly or doesn't start:

| System | The others |
|---|---|
| NES, Famicom Disk System | Nestopia is the most exact. QuickNES is the lightest; it runs `.nes` files only |
| Super Nintendo | Snes9x 2010 is the most exact. Snes9x 2005 Plus has more exact sound. Snes9x 2002 is another light one |
| Game Boy, Game Boy Color | TGB Dual is light, Gearboy and mGBA are heavier; all run at full speed |
| Game Boy Advance | mGBA and VBA-Next are more exact, but need nearly twice the power: heavy games may slow down |
| Master System, Game Gear, SG-1000 | Gearsystem and Genesis Plus GX: more exact, heavier |
| Mega Drive, Sega CD | Genesis Plus GX: more exact, heavier |
| PC Engine | Beetle SuperGrafx: also runs SuperGrafx games from this folder |
| Atari Lynx | Beetle Lynx needs `lynxboot.img`, and what a game saves is only in its save states |
| Commodore 64 | Frodo needs far less power, but has no save states and takes one disk |
| Amstrad CPC | CrocoDS needs less power, but takes no tapes (`.cdt`), cartridges (`.cpr`) or disk lists (`.m3u`) |
| PICO-8 | FAKE-08 is faster and draws some carts better, but has no save states |
| Arcade | Chosen by the game's file; see above |
| PlayStation | PCSX-ReMIPSed runs some games that PCSX4All doesn't, and has RetroArch's menus. PCSX ReARMed is the original it was made from, and slower |

**Each emulator keeps its own saves and save states**, because one can't read
the other's states. Changing the emulator never overwrites anything: change
back, and the old saves are there again. For most systems the game's own save
is copied to the new emulator the first time you start the game there, unless
you've already saved in it. A game you left with the Game Switcher or
**POWER** goes on in the emulator you left it in.

**No save states** in these: MAME 2000, ScummVM, Frodo, GW, LowRes NX, TIC-80
and FAKE-08. The FN menu then has no Save and Load, and the Game Switcher and
Resume after power off can't keep your place. What the game saves by itself is
kept as always. Leave such a game with **Exit Game**.

### The BIOS checklist

**Settings → System → BIOS Checklist** tells you which BIOS files are on
the card.
The systems you have games for come first. **All good** means nothing you
can add is missing; uncovered regions show in the row's "Not covered: ..."
note. **Okay • 1 optional BIOS missing** counts the files or "one of"
groups you can add (one per group, however many names it has) and means the
system works without them; **Something missing** means a required one is not;
**A wrong file** means a file of the right name is there but its contents
are not a known-good dump. Press **A** on a system to see its files: each
row gives the file's path under `X7DATA`, whether it is Required or
Optional, and its state — OK with the matched model or region, Wrong file
or bad copy, Missing, Found (not checked), or Checking... while the card
is read. Files in an "one of" group are alternatives: any one is enough.
For Sega CD, the files are split by region: only discs of that region need
that group, one region is enough for the system to work, and missing region
files appear only in the row's "Not covered: ..." note, not in the count.
Files marked Optional with an "Used if the emulator's BIOS option..." note
are loaded only when you change that core option; they count as missing
optional BIOSes, but never make a working setup say **Something missing**.
Files X7 Game copies itself, such as the blueMSX C-BIOS machines, are
marked provided and are never counted as missing.

X7 Game checks files by MD5 against a list of known-good dumps that ships
with the console. It hashes the file when the page opens, a little at a
time, and remembers the result for the rest of the session. The image
contains **checksums only**, never any BIOS data: you still supply your own
dumps from a console you own. A file with no published checksum shows as
Found (not checked) rather than being called wrong.

A system only appears on the Games page when its emulator is installed and
its folder holds at least one game.

### How to copy games

- **Zipped games work** (`.zip`). You don't need to unzip them.
- A game made of several files (for example a CD game's `.cue` and `.bin`
  tracks) goes in **its own sub-folder**. A sub-folder with a single game
  in it counts as that one game.
- You can sort games into sub-folders of your own (by genre, year, ...):
  a sub-folder with **several games** in it shows on the Games page as a
  folder you open with **A** and leave with **B** (see
  [Sorting games into folders](#sorting-games-into-folders) below).
- A CD game of several discs needs an **`.m3u`** file listing its discs, one
  file name per line, next to them:

  ```
  Final Fantasy VII/
    Final Fantasy VII.m3u
    Final Fantasy VII (Disc 1).chd
    Final Fantasy VII (Disc 2).chd
    Final Fantasy VII (Disc 3).chd
  ```

  where `Final Fantasy VII.m3u` holds the three disc names:

  ```
  Final Fantasy VII (Disc 1).chd
  Final Fantasy VII (Disc 2).chd
  Final Fantasy VII (Disc 3).chd
  ```

  Without the `.m3u`, each disc shows as a game of its own.
- Names are shown without their tags: `Tetris (USA) [!].gb` shows as
  "Tetris". **X** on a game shows its file name and size.
- PlayStation games can be `.cue`/`.bin`, `.chd`, `.pbp` or `.iso`.

### Sorting games into folders

Any folder inside a system's folder is judged by what it holds:

- **One game**: a folder with a single game. Its `.cue` (with the `.bin`
  tracks it names), or its `.m3u` (with the discs it names), or its one
  game file; plus anything the game's sheet or `.m3u` points at in a
  sub-folder, and files that are not games (artwork, notes). The folder
  shows as that one game, as it always did.
- **A category**: a folder with **several games**, or a game and a
  sub-folder that has games in it. It shows on the Games page as a folder
  (a folder in the colours of your accent, with the first three games
  standing in it, their box art on their cartridges or discs, and "N Games").
  **A**
  opens it, **B** goes up one folder with the cursor on the folder you just
  left; at the top **B** goes Home as before. The page's top left says
  where you are (`Platformers / 2D`). Folders can nest, up to **four deep**;
  empty folders, and folders with only files that are not games, are
  hidden. Favorite games are listed first (with a star by their name),
  then the folders, then the other games, each by name.
- In a category, a game made of several files is **one entry**: its `.cue`,
  `.m3u` or `.gdi`, and the files it names (`.bin` tracks, `.chd` discs)
  are hidden. A file the sheet does not name is a game of its own.

Example:

```
X7DATA/roms/psx/
  Crash Bandicoot.chd                 a game on its own
  Spyro/                              ONE GAME: a .cue and its .bin tracks
    Spyro.cue  Spyro.bin
  Platformers/                        A CATEGORY: three games
    Rayman.chd
    Tomb Raider/                      one game (cue + bins), shown in the category
      Tomb Raider.cue  Track 01.bin  Track 02.bin
    Classics/                         a category in the category
      Pitfall.chd   Montezuma.chd
```

On the Games page: `Platformers/`, then `Crash Bandicoot` and `Spyro`.
Opening `Platformers` lists `Classics/`, then `Rayman` and `Tomb Raider`.

Everything works for a game in a category as for any other: its saves,
Resume, the Game Switcher, search, per-game settings, artwork, Child mode,
rename and delete. Two things to know:

- **Several games in one folder with CD sheets and no `.m3u`**: a folder
  with two `.cue` files and no `.m3u` was one game (it started the first
  sheet, and Delete took that one). It is now a category with two
  entries. Multi-disc games should have an `.m3u` (above). What you had
  set for that folder (its name in `gamelist.xml`, its settings, its
  artwork, its Game Switcher position, Child mode's block) still applies
  to the sheet the old version started, and to that one only; the files
  are not rewritten. Choosing "System default" for that sheet's emulator, or
  deleting that sheet, removes what was kept under the old name, so no other
  disc of the folder inherits it.
- **Saves of games in a folder**: a game in a sub-folder keeps its saves
  and save states in `saves/.folders/<system>/<folders>/` (child mode:
  `saves-<profile>/.folders/...`), so two games of the same name in
  different folders or systems never share them. A game at the top of its
  system's folder keeps `saves/<system>/` as before. In both, RetroArch makes
  a folder with the emulator's name, such as `gpSP`, and the files are in
  there. The first time a game that used to sit in a folder of its own
  starts, its old saves are **copied** (never moved) from
  `saves/<folder>/<emulator>/` into the new place, once (a hidden marker file
  there says so, so saves you delete in Storage do not come back) and only
  for a folder that sat at the top of its system's folder. A save already in
  the new place stays, unless it is empty. If the folder for the saves cannot
  be made (a card that is read-only or full), the game starts as before, with
  the saves of the folder's name, and `system/logs/last-game.log` says why.
- **Coming from v0.5.0-rc2**: that version didn't find the old saves of games
  in a folder, so such a game started without them. They were never deleted,
  and this version copies them the next time you start the game. If you've
  saved in the game since, that newer save stays (some games save by
  themselves as soon as they start). To go back to the old one, copy it by
  hand from `saves/<folder>/<emulator>/` to
  `saves/.folders/<system>/<folder>/<emulator>/`.
- **Soft patches** (`.ips`, `.bps`, `.ups`, `.xdelta` next to a game of the
  same name) are not games and do not turn a folder into a category.
- **Folders that are links** (symbolic links) are never entered when they
  hold several games; a linked folder with one game is that one game.
- **Very large sheets**: a `.cue`/`.m3u` over 64 KiB, or one that names
  more than 512 files, is not read. Its folder shows as a category with the
  sheet as one entry and its track files hidden. A category can hold 8,192
  games below the top level; the rest are skipped and counted at boot.
- **Delete** takes the files an index (`.cue`, `.m3u`, `.gdi`) names, and
  nothing else: a track another sheet of the folder also names stays, and
  so does everything else in a sub-folder the index points into. Folders
  left empty are removed. A category itself has no delete.
- **Storage**: the Storage page counts a category as one entry (the total
  of its games, saves in `.folders` included) and offers no panel for it (X
  on its row does nothing: a delete there would take the saves of every game
  in it); open it from the Games page to delete a game or its saves.

Artwork for a game in a category goes in `media/x7/` under the same path:
`roms/psx/media/x7/Platformers/Rayman.chd.x7l`.

### The other X7DATA folders

| Folder | What's in it |
|---|---|
| `bios/` | BIOS files some systems need (table above) |
| `saves/` | Game saves and save states (PlayStation: `saves/psx/memcards/` and `saves/psx/states/`; the others: `saves/<system>/<emulator>/`; games in sub-folders: `saves/.folders/<system>/<folders>/<emulator>/`; the emulators that are not the system's first: the same below `saves/.cores/`, but PCSX-ReMIPSed: `saves/psx/`) |
| `screenshots/` | Screenshots you take in a game |
| `cheats/` | Cheat files (RetroArch: `cheats/<system>/<game>.cht`, or `cheats/<core name>/<game>.cht`; PlayStation: `system/pcsx4all/cheats/`) |
| `music/`, `videos/`, `photos/` | Media |
| `system/` | The frontend's and the emulators' own settings and logs |

Missing folders are created again at every start, and nothing in X7DATA is
ever deleted by the console.

ScummVM and MAME 2000 name their save files themselves. **Storage** counts
these files but can't tell which game they are of, so deleting a game with its
saves leaves them on the card.

Re-flashing a newer X7 Game image keeps your games and saves: only the
system part of the card is rewritten. Back up anyway before re-flashing.

### Game names, box art and ratings: X7 Scraper

[X7 Scraper](https://github.com/X7-Game/x7-scraper/releases) is a free app for
Windows, macOS and Linux. It fills in nice names, label pictures, stars, year,
genre and descriptions for your games. Put the card in the PC, or connect the
console and choose **Transfer files**; then open the app and press START.

It writes a `gamelist.xml` and a `media/x7/` folder inside `roms/<system>/`.
The console then shows those names and label pictures instead of the file names
and the default pictures.

## 3. Getting around: the three tabs

The console has three tabs, shown at the top of the screen:

**Games → Apps → Settings**

- **L1 / R1** move between the tabs (from Games: R1 goes to Apps, L1 goes
  to Settings; the tabs wrap around). They are ignored while the
  on-screen keyboard is up.
- **B** on the top of the Settings tab, or on the Apps tab, goes back to
  Games.

The top bar shows the **time** (only once the clock is set — see
[Time & date](#8-time--date)) and the **battery percentage** with a little
battery icon: green while charging, amber at 20% or less, red at 10% or
less when you're on battery.

## 4. The Games tab

### Home: the console carousel

Home shows one 3D console per system that has games; the console in the
middle is the one you picked. When you have at least one favorite game,
**Favorites** is the first entry on Home (a golden star), holding the
favorites of every system together, sorted by name; under each name it
says which console it is from.

| Button | What it does |
|---|---|
| D-pad left / right | Previous / next system (the list wraps around) |
| L2 / R2 | 5 systems back / forward |
| **A** | Open the system: its games come in as cartridges (or discs, cards, boards) |
| **X** | Options for the selected system (see below) |
| **FN** (hold) | Game Switcher: back to a game you left (see [Game Switcher](#game-switcher)) |
| **START** | Search all games |

Under the console you see the system's name and how many games it holds;
the system's place in the list (like "3/12") is at the bottom left.

**X on a system** opens its options panel:

- **Emulator** (only when the system has more than one, like Arcade):
  Left/Right picks which emulator the system starts with; the choice is
  saved.
- **Search this system**: opens Search with this system's games.
- **Automatic colors for ⟨system⟩**: Left/Right turns the automatic
  cartridge colors on or off for this system (see
  [Customization](#6-customization)).

### The game page

Inside a system, games stand as cartridges. Under the selected game you
see its name, a line with **stars, year and genre** (when the scraper app
has filled them in), and the position in the list (like "3/27") at the
bottom left.

| Button | What it does |
|---|---|
| D-pad left / right | Previous / next game |
| D-pad up / down | 10 games back / forward |
| L2 / R2 | Jump to the previous / next letter (a badge shows the letter you land on; the favorites are their own group at the top, with a star in the badge) |
| **A** | Start the game |
| **B** | Back to the systems |
| **START** | Search this system's games |
| **X** | Options for the selected game (see below) |

The last game you started is remembered and selected again the next time
you open the system.

### Other views: List and Shelf

**Settings › Customization › Games View** changes how Home (**Systems
view**) and a system's games (**Games view**) look: **Carousel** /
**Cartridges** (above), **List**, or **Shelf**. A, B, X and START do the
same in every view. A favorite's star stands beside its name in every
view (and in Favorites each row or the shelf's text column says which
console the game is from).

**Shelf** puts the systems or games side by side on a shelf, each name
written down its spine; the one you picked is pulled up and outlined. The
shelf hangs on the front of a ledge that runs across the screen, and the
pick stands on top of that ledge: on Home its console, its name and how
many games it holds; on a game page its cartridge (or disc, card…) with the
box art on its label, and its stars, year and genre beside it (a
folder shows its first games in its pocket and how many games it holds). A
spine has the cartridge color you picked for the game, or a color of its
own.

| Button | What it does in the Shelf view |
|---|---|
| D-pad left / right | Previous / next spine (the row stops at its ends) |
| D-pad up / down | A shelf's width back / forward |
| L2 / R2 | Home: 5 systems back / forward; games: the previous / next letter |

### X options on a game

The panel shows the game's system, file name and size, then these rows
(not all appear — the emulator row only when the system has more than one
emulator installed, the colour row only for systems that have one):

| Row | What it does |
|---|---|
| **Emulator** | Left/Right picks the emulator this one game starts with: "System default (…)" or one of the installed emulators. Saved per game. |
| **Game info** | The game's description and details (see below) |
| **Add to favorites** / **Remove from favorites** | Puts the game in Favorites, or takes it out (see [Favorites](#favorites) below). Not in Child mode |
| **Rename** | Give the game a display name (see below) |
| **Search this system** | Opens Search within this system |
| **Change cartridge color** | Pick the cartridge's color for this game |
| **Delete** | Removes the game from the card — asks first (see below) |

Up/Down moves, **A** chooses, **B** (or **X**) closes the panel.

### Game info

The game's page with its description (or "No description"), and rows for
**Rating** (with stars), **Released**, **Genre**, **Players**, **Developer**
and **Publisher** — whatever the scraper app found. Up/Down scrolls a line,
L2/R2 a page, **B** or **X** goes back.

### Rename

Opens the on-screen keyboard with the game's current name. Type the new
name and press **START** (Done). An empty name removes the game's own name
and the file name is shown again. **SELECT** (or **B** on an empty field)
cancels. Names come out in Title Case automatically: Shift turns itself on
for a letter when the name is empty or ends with a space; press Shift to
type that letter in lowercase.

### Delete

Asks "Delete this game?" and tells you plainly: the game file and its
picture are removed from X7DATA, **saves and save states are kept**.
Cancel is selected first.

### Favorites

Press **X** on a game and choose **Add to favorites**. The game gets a
small star by its name and stands at the top of its system's list; the
panel then says **Remove from favorites** to take it out again. The list
stays on the same game, and a short message says "Added to favorites" or
"Removed from favorites". Folders and ports cannot be favorites.

All favorites of all systems are also in one place: **Favorites**, the
first entry on Home (when there is at least one). Starting a game there
does exactly what starting it from its own system does: the same
emulator, saves, saved position and Game Switcher entry; afterwards you
are back in Favorites on the same game. **Rename** and **Delete** work
there too. A game you take out of the favorites there leaves the list, and
the next one is selected (the one before it when it was the last of the
list). When no favorite is left you are back on Home. **X** on Home on
Favorites itself opens nothing.

The favorites are kept in each system's `gamelist.xml`, the way
EmulationStation keeps them:

```xml
<game>
  <path>./Zelda.smc</path>
  <name>Zelda</name>
  <favorite>true</favorite>
</game>
```

So EmulationStation and the scraper app on a PC show the same favorites,
and yours work there too. Hidden games and games a hidden system holds
never appear in Favorites.

**Child mode has its own favorites**, and yours do not appear there. Choose
them in **Settings > Security > Games**: open a system and press **Y** on a
game. It gets a star, and Child mode always shows it, even when its system
is blocked. Press **Y** again to take the star away; the game is then blocked
or allowed as it was before. Switching the game off takes the star away too.
The child cannot change the favorites.

### Starting a game

**A** on a game puts the cartridge into the console, and the screen
switches off like an old TV before the game starts. After the game, the
cartridge comes back out.

A game that starts right after the console was switched on may show "Preparing
memory…" for a moment. This is normal.

### Search

**START** opens Search with the QWERTY on-screen keyboard:

| Button | What it does |
|---|---|
| D-pad | Move over the keys (left/right wrap around the row) |
| A | Press the key |
| B | Delete the last character (on an empty query: close Search) |
| Y | Space |
| X | Shift — the next letter in capitals, or the symbol of a number key; twice for Caps Lock (letters only), a third time to turn it off |
| START | Done: shows the matching games |
| SELECT | Rename only: cancel |

From Home, Search looks through **every** system; from a game page,
through **that system** only. Search ignores case. With results on screen,
Up/Down moves (L2/R2 jumps), **A** opens the game (its system's page comes
up with the game selected), **B** or **START** goes back to the keyboard.

## 5. In a game

### The FN menu

While a game runs, **tap FN** (press and release it on its own) and the X7
Game menu appears over the paused game:

| Row | What it does |
|---|---|
| **Continue** | Back to the game (tapping FN does the same) |
| **Save** | Save state into a slot |
| **Load** | Load a saved state |
| **Reset Game** | Start this game over from the beginning |
| **Cheats** | Turn the game's cheats on and off |
| **Controls** | Shows the button list for this game |
| **Native Menu** | The emulator's own menu |
| **Exit Game** | Leave the game cleanly |

The D-pad moves, **A** chooses, **B** goes back.

**Reset Game** asks first (No is selected); Yes starts the same game again
with the same saves — it does not leave the game or clear your place. The
row is only shown for **RetroArch (every core, including PCSX-ReMIPSed) and
PCSX4All**; ports, apps and any other emulator have no Reset row. A RetroArch
core that has no reset of its own ignores the command. In a RetroArch game
it does the same as **FN + SELECT**.

**Holding FN** (3 seconds by default; Settings > System > Hold FN for sets
it from 0.5 to 5 s) in a game is different from a tap: your place is saved
and the Game Switcher opens (see [Game Switcher](#game-switcher)). A tap is
always shorter than the hold, so the two never get mixed up.

Inside an app from the Apps tab (there is no game to save), the FN menu
shows only **Continue** and **Exit App**.

### Save and load

- **Save** lists slots 1 to 9. Each row shows whether it is empty or holds
  a state, with its date. Saving over a used slot asks first (No is
  selected first).
- **Load** lists the same slots, plus a **Quick save** row when one exists.
  Empty slots are skipped.
- The **quick save** is slot 0, the emulator's own: RetroArch saves there
  with **FN + R1** (or the slot FN + left/right chose), and it can only be
  loaded, not overwritten from this menu.
- Saves and save states go to `X7DATA/saves/<system>/`, into a folder with
  the emulator's name (`saves/gba/gpSP/`); those of a system's other emulators
  to `X7DATA/saves/.cores/` (PCSX-ReMIPSed is the exception: its saves are in
  `X7DATA/saves/psx/`, too). RetroArch also writes in-game saves every 30
  seconds when they change.
- A few emulators have no save states; the menu then has no Save and Load
  (see [More than one emulator](#more-than-one-emulator)).

### Cheats

The cheats of the running game, each with On/Off. A cheat you switch on
takes effect at once. Some only work from the beginning of a game, such as a
start level: switch them on, then choose **Reset Game**. If the game has no
cheats, the page says so and tells you where the file goes; if the emulator
cannot do cheats at all, it says that instead.

**RetroArch games** (every system except PlayStation). Put a cheat file in
the folder of your game's system, named after the game file without its
extension:

    X7DATA/cheats/<system folder>/<game>.cht

`<system folder>` is the folder under `X7DATA/roms/` that your games are
in (`nes`, `snes`, `gb`, `gbc`, `gba`, `megadrive`, `mastersystem`,
`gamegear`, `pcengine`, ...). For example:

    X7DATA/roms/snes/Super Metroid (USA).sfc
    X7DATA/cheats/snes/Super Metroid (USA).cht

Copy a file from the `libretro-database` collection **as it is**: its name
may end in ` (GameShark)`, ` (Action Replay)`, ` (Game Genie)`,
` (Game Buster)`, ` (Code Breaker)`, ` (CodeBreaker)`, ` (Xploder)` or
` (Pro Action Replay)`, in that fixed order. First `<game>.cht` is looked
for, then `<game> (<ending>).cht` for those endings only; nothing else is
searched and `(Rumbles)` files are not cheats. For example, next to
`X7DATA/roms/gba/Advance Wars 2 - Black Hole Rising (USA, Europe).gba`,
`Advance Wars 2 - Black Hole Rising (USA, Europe) (Code Breaker).cht`
works without renaming.

The older place, `X7DATA/cheats/<core name>/<game>.cht` (the core's own
name, as libretro calls it, e.g. `FCEUmm` or `Snes9x 2005`), still works
with the same names. If both folders have a file for the game, the one in
the core's folder is used.

The rest of the name must match the game file exactly, capitals and all.
Up to version 0.5.0 a dot in the game's name cut the cheat file's name
short: `Super Mario Bros. (World).nes` and `Super Mario Bros. 3 (USA).nes`
both used `Super Mario Bros.cht`. Give such a file the full name now.
The Cheats page names the file that is really used, and a switch is written
back to that file.

A cheat file is plain text in RetroArch's format, the same as the `.cht`
files of `libretro-database`:

    cheats = 2

    cheat0_desc = "Enable Code (Must Be On)"
    cheat0_code = "00009E1F+000A+1006FD98+0007"
    cheat0_enable = true

    cheat1_desc = "No Fog Of War"
    cheat1_code = "33003FCD+0000"
    cheat1_enable = false

`cheat0_enable = true` switches a cheat on at the start. RetroArch gives
each `cheatN_code` to the core whole: on Game Boy Advance and PlayStation
`+` stands between address and value (`33003FCD+0000` writes `0000` at
`33003FCD`), while on SNES the Snes9x cores split a `+` string into
separate codes (`7E1F0077+7E1F0188`). The code format is the one the core
supports (the same formats libretro-database uses for that system):

- NES: raw `XXXX:YY` (or `XXXX?YY:ZZ`), Game Genie and Pro Action Replay —
  FCEUmm and Nestopia (QuickNES cannot do cheats).
- SNES: Game Genie (`C2B1-3765`) and Pro Action Replay (`7E000077`),
  several codes joined with `+` — Snes9x 2005, 2005 Plus, 2010 and 2002.
- Game Boy / Game Boy Color: Game Genie and GameShark (`017700C0`) —
  Gambatte and Gearboy (TGB Dual cannot do cheats).
- Game Boy Advance: CodeBreaker (`33003FCD+0000`, address `+` value) and
  GameShark — gpSP, VBA Next and mGBA.
- Mega Drive, Mega CD, 32X: Game Genie, Action Replay and RAM codes —
  PicoDrive and Genesis Plus GX. If the collection has an
  ` (Action Replay)` file for your game as well as `<game>.cht`, copy only
  the first: its addresses are more exact. A RAM code of four digits that
  begin with `00` (`FFFE12:0009`) sets the byte after that address, as most
  lists mean it. If such a cheat does nothing, write two digits
  (`FFFE12:09`): that sets the byte at the address itself.
- Master System, Game Gear, SG-1000: Game Genie, Action Replay and RAM
  codes — PicoDrive, Genesis Plus GX and Gearsystem.
- PC Engine: raw `1Fxxxx:xx` codes — Beetle PCE Fast and SuperGrafx.
- PlayStation in RetroArch (PCSX-ReMIPSed, PCSX-ReARMed) and many other
  cores also have cheat support; emulators whose core cannot do cheats at
  all (QuickNES, TGB Dual, FB Alpha 2012, MAME 2000, most computers and
  handhelds without cheat support) say so on the Cheats page.

Codes with a `?` or an `X` in them (`00D1-2BX?`) are templates: write the
value you want in its place first, else nothing happens.

In RetroArch the on/off choice is written into the game's cheat file when
you switch a cheat in this menu, so a cheat left on is on at the next
start. A file you never switch is never changed by the console.

**PlayStation (PCSX4All).** PCSX4All reads its own file first:

    X7DATA/system/pcsx4all/cheats/<disc ID>.txt

A disc ID is the game's code without dashes or dots: `SLUS-00594` is
`SLUS00594.txt`. The file is plain text: a line starting with `#` names a
cheat, the lines below it are codes (`8 hex digits`, a space, `4 hex
digits`):

    #Infinite health
    80012345 0064

    #Have 99 lives
    30012345 0063

When there is no such `.txt`, PCSX4All reads a collection `.cht` in
`X7DATA/cheats/psx/<game>.cht` (or `<game> (<ending>).cht` with the endings
above). `<game>` is the name of the disc file you started, without its
extension — also for `.m3u`, `.pbp`, `.chd` and games in a folder.
`cheats`, `cheatN_desc`, `cheatN_code` (`XXXXXXXX+YYYY+...`, blanks
allowed) and `cheatN_enable` are read, and PCSX4All makes its own cheat
entries from them. The `.txt` wins when both exist; when neither exists
the page names `X7DATA/cheats/psx/<game>.cht`. The `.cht` file is never
written.

PCSX4All applies only the cheats switched on in the Cheats page (and the
`M` master codes, which are always on); the switch is not kept in the file
for the next start. Several codes may follow a `#` name; a code with a
`D` or `E` first digit may skip the next line as in Action Replay codes.

### Controls

The button list for the game you're playing — the FN shortcuts below, or
the PlayStation mapping.

### Leaving a game

**Exit Game** in the FN menu, or **POWER** — both write the game's save
first and return you to the Games tab. A game you opened from the Game
Switcher returns to the switcher instead.

### Game Switcher

X7 Game can remember exactly where you were in a game. Hold **FN** on the
Home screen and the Game Switcher comes up over it: the games that have a
saved position float as framed 3D pictures of where you left them, the
newest first. It shows the 20 newest; Settings > System > Games in the
switcher sets another number, from 5 to 100. A game that has no place there
keeps its position: raise the number to see it again.

| Button | What it does |
|---|---|
| D-pad left / right | Previous / next game |
| **A** | Go back into the selected game: its cartridge slides out of the picture and into the console, and the game goes on from that position |
| **B** | Close the switcher (Home as before) |

In a game, hold **FN** (press FN and keep it; 3 seconds unless you chose
another time in Settings > System > Hold FN for, 0.5 to 5 s): the position
is saved (the game as it is, plus a picture), the game ends cleanly (its
in-game save is written, as when you leave it from the FN menu), the screen
goes back to the console the way it does after any game, and the Game
Switcher opens with that game first.

Any start of a game that has a saved position goes back to that place - from
the Game Switcher, from the Games tab or from a search - and a short note
says "Continuing where you left off". A saved place is used
once: after a plain start loads it, it is gone from the Game Switcher - the
next FN hold or POWER saves a new one (so a game that crashed, or one you
quit from RetroArch's own menu after a plain start, never goes back over
your newer saves). Press the in-game menu's **Load** as usual to go to
another save.

A game opened from the Game Switcher is different: its entry stays, and
leaving it with **Exit Game** (FN menu) or with the emulator's own Exit
keeps the position it was opened with - the newer place is **not** saved.
You return to the switcher on that game, where its saved picture stays
available for another pick, but a later plain start begins fresh so it
cannot load that old state over your in-game saves.

**Exit Game** in the FN menu never saves a position. For a game started
elsewhere it removes the old position, so a plain start begins fresh and
the switcher never offers a stale one.

In child mode the switcher shows only the games child mode allows. A
blocked game's position is skipped, not deleted, and the play-time limit
applies as for any launch (a game over its limit is not resumed).

Apps are not covered: an app from the Apps tab has no game state to save,
so no position is kept for it.

### Resume after power off

With **Resume after power off** on (the default), one press of **POWER**
while a game runs also saves your position and marks it for the next
start. While it saves, the game stays on the screen with a bar "SAVING YOUR
PLACE..." and then "TURNING OFF...", so the console clearly turns off and
does not look as if it went to sleep. Switch the console on again: once the
start-up lock is passed (the PIN, if one is set - the only thing shown
first), it goes straight into that game, at that position: no Home screen,
no carousel, no cartridge. When you leave the game you land on Home. If the
game cannot be started (it left the card, child mode hides it, the play
time is over) you stay on Home and a note says why. It tries once only: the mark is used up before the game starts,
so a game that fails to start leaves you on the Home screen instead of
trying again and again.

Both features have their own switch in Settings > System, so you can turn
either off.

### Volume, brightness and the pill

- **VOL+ / VOL-** change the volume.
- **FN + VOL+ / FN + VOL-** change the screen brightness (the same 0–100%
  range as the Display settings).
- A little **pill** slides in showing the level; it stays about a second
  and a half after your last press, then fades. It appears over the
  frontend, over games and over the FN menu.

### POWER

One press of **POWER** switches the console off cleanly — the running
game's save is written first. (Holding it is not needed.) With **Resume
after power off** on (the default), POWER in a game also saves your place
for the next start (see [Resume after power off](#resume-after-power-off)).

### FN shortcuts in a RetroArch game

Hold **FN** and press:

| | |
|---|---|
| X | RetroArch's menu |
| START | Quit to the Games page |
| R1 | Save state |
| L1 | Load state |
| D-pad left / right | State slot − / + |
| R2 | Fast forward on / off |
| Y | Screenshot |
| B | Pause |
| SELECT | Reset |

In RetroArch's menu, as everywhere on the console, A chooses and B goes
back.

### Picture scaling (RetroArch games)

Each system is drawn the way that suits its screen:

- **Screens that would stay small** — Game Boy Advance, Game Boy / Game Boy
  Color, Game Gear, Neo Geo Pocket, WonderSwan, Atari Lynx, PICO-8 and
  LowRes NX, and the ones a little too wide to fit twice: Virtual Boy,
  Intellivision, Videopac, Amstrad CPC, VIC-20, and arcade games in the CPS-1,
  CPS-2 and MAME 2000 emulators — fill the screen sharp-bilinear: the game's
  pixels are first enlarged by the largest whole number that fits (sharp,
  even pixels), then smoothed just enough to reach the full height or width
  in the right shape (3:2 on GBA, for example). Not blurred, not stretched.
- **Other systems** — NES, SNES, Mega Drive, Master System, Neo Geo,
  PC Engine and the rest — are drawn in whole-number steps
  (usually 2x) with black borders, pixel-exact.

To change it for a game: **FN + X** opens RetroArch's menu; under
**Video** > **Scaling** turn **Integer Scale** on (with **Bilinear
Filtering** off) for whole-number steps, or **Integer Scale** off with
**Bilinear Filtering** on for a scaled picture. Then **Filter Type**
picks how that picture is smoothed: **Sharp-bilinear** (the default)
first enlarges the game's pixels by a whole number, then smooths just
the last bit, so edges stay crisp; **Bilinear** leaves the pixels at
their own size and lets the scaler smooth the whole enlargement, so the
picture looks softer. Both give the same shape and size on screen.
**Filter Type** does nothing while **Integer Scale** is on or **Bilinear
Filtering** is off, as its note in the menu says. To keep that choice,
**Quick Menu** > **Overrides** > **Save Game Override** (that game) or
**Save Core Override** (every game from the same emulator core); **Remove
Game Override** / **Remove Core Override** there goes back to the
console's default. An override always wins over the console's per-system
default. **Integer Scale** and **Bilinear Filtering** without an override
apply to the running game only: x7-launch puts the console's default back
at the next start. **Filter Type** is saved in RetroArch's own config when
the game quits (Save configuration on exit is on), and nothing x7-launch
writes sets it, so a choice made in the menu stays for every later game
until you change it or remove the config. Three cases differ. A game that
runs with an override (one you saved, or the one X7 Game ships for
PCSX-ReMIPSed, so its PlayStation games too), a libretro port, and child
mode: there a choice made in the menu ends with the game. With an override
or in a port, save an override to keep it. An override that sets **Filter
Type** wins over the saved value.

### PlayStation (PCSX4All) buttons

| Console button | PlayStation |
|---|---|
| B | Cross |
| A | Circle |
| X | Triangle |
| Y | Square |
| L1 / R1, L2 / R2, SELECT, START, D-pad | the same |

The emulator's own menu is under **Native Menu** in the FN menu; "Quit to
game list" is at the bottom of it.

Games that switch to a 480-line picture (Tekken 3's fights, Bloody Roar
II) are drawn at half the lines, each shown twice: about 30% faster, a
little less sharp. To draw every line instead, set **Hi-res lines** to
**full** in the emulator's GPU settings.

A game in a 512-wide picture that still falls short of full speed
(Bloody Roar II) can also draw its 3D two columns at a time: set
**Hi-res width** to **half** in the same menu. It is 4 to 8% faster;
text and 2D art stay as sharp, 3D surfaces get a little softer. It is
off unless you turn it on.

In PCSX-ReMIPSed (**X** on a PlayStation game picks it), a game that cannot
keep full speed skips pictures so that it keeps its speed and its sound:
Bloody Roar II's fights draw about 25 pictures a second this way, against
53 at reduced speed with crackling sound without it. To turn it off: FN +
X, **Quick Menu** > **Core Options** > **Video** > **Frameskip**.

## 6. The Apps tab

The Apps tab is a small grid of apps that take over the whole console.
Today it holds three:

- **RetroArch** — opens RetroArch's own menu without a game loaded. The
  settings you change here are the settings your games use (same config
  file), so this is the place to set up controllers, hotkeys and menu
  options. A wrong setting here can make games unplayable — that is what
  **Reset RetroArch settings** below is for.
- **PCSX4All** — opens the PlayStation emulator's main menu (Load game,
  core/GPU/SPU settings, Credits, Quit). "Load game" browses from the
  folder you last picked (it starts at `X7DATA/roms/psx`); picking a game
  there starts it just like from the Games tab. "Quit" is the way out —
  in the FN menu it is **Exit App**.

- **File Manager** - two panels side by side, to look at and change the
  files on the card and, with your PIN, in the console's own system. It
  starts in your game card (X7DATA). Going out of it (**B** at the top, or
  a link to somewhere else) asks the console's PIN once; with no PIN set it
  never goes out, and says "Set a PIN in Settings to open X7 Game's own
  files." Take care: with the PIN it can delete what the console runs on
  (the boot partition asks once more first; the live system - `/proc`,
  `/sys`, `/dev`, `/run` - cannot be changed from here at all, and a
  folder that is read-only, like the system's own `/usr`, says "This folder
  is read-only" once and nothing is tried).
  It is not in child mode. **D-pad** up/down move, left/right change the
  panel, **L1/R1** a page, **A** opens a folder or a file's menu (View,
  Details), **B** goes up, **X** acts on the marked files (Copy, Move,
  Rename, Delete, Size), **Y** is the menu (Mark all, Mark none, New
  folder, Disk info, Quit), **SELECT** marks a file, **START** opens the
  folder in the other panel. Copy and Move go to the *other* panel's
  folder; a name that is there asks Overwrite or Skip. Delete asks first
  (No is focused), then shows progress; **B** cancels it. If a computer
  has the card (USB transfer), it waits for you to eject it.
More apps (music, video, photos, e-book) are **coming soon**; they appear
on the tab when they are ready.

| Button | What it does |
|---|---|
| D-pad | Move over the apps |
| **A** | Open the selected app |
| **X** | Options for the selected app: **Open**, **App Info** (the app's page in Settings > Apps); card apps also **Uninstall**, and RetroArch also **Reset RetroArch settings**. In child mode App Info and Uninstall are absent |
| **Y** | Sort the grid alphabetically or in the built-in order (saved) |
| L1 / R1 | Change tabs |

### Reset RetroArch settings

On the RetroArch app's options panel, **Reset RetroArch settings** asks
first: RetroArch's settings go back to the ones the console came with
(controls, hotkeys, the menu's options). The old file is kept as
`retroarch.cfg.old`. Games, saves and core options are not touched. The
reset can't run while an emulator is running.

## 7. Settings

Open the Settings tab (L1 from Games). The list:

| Row | Sub-text | What's inside |
|---|---|---|
| **Battery** | View power management | The level, the last 24 hours, estimated use, and options |
| **Storage** | ⟨n⟩% used – ⟨x⟩ free | How the card is used, by category |
| **Memory** | ⟨x⟩ RAM - ⟨y⟩ free | RAM by category, and the processes |
| **Display** | Dark mode, sleep, brightness | See below |
| **Sound** | Button sounds, volume, mono/stereo | The sounds the buttons make, how loud, and the output mode |
| **Customization** | Cartridge colors | See below |
| **Apps** | Built-in and card apps | Every app: permissions; card apps also storage and uninstall (see [APPS.md](APPS.md)) |
| **Security** | Device lock, child mode | PIN, child mode, the allowed apps and games, the child's [favorites](#favorites), play time |
| **System** | Languages, buttons, time | See below |
| **About handheld** | ⟨device name⟩, X7 Game ⟨version⟩ | See below |

Up/Down moves, **A** opens a row, **B** goes back one level.

### Display

| Row | What it does |
|---|---|
| **Dark mode** | Two preview cards: pick the light or the dark look. Applied at once. |
| **Screen brightness** | A 0–100% slider (steps of 5%). FN + VOL± works too, and the slider follows it. |
| **Auto-dim** | After no button press for a while, the screen dims: Never, 30 s, 1 min (the default), 2 min or 5 min. |
| **Auto-sleep** | After idle time, the console **turns itself off**: Never (the default), 1, 3, 5, 10 or 30 min. |
| **Reduce motion** | Off ("Everything moves as designed"), Mild ("Pages open and models switch instantly": pages and systems open and close at once, with no console turning into its cartridges; in the List and Shelf views the model on the shelf changes to the next pick at once instead of spinning; the models still float gently, the tabs still slide) or Max ("No animation"). |

### Sound

| Row | What it does |
|---|---|
| **UI sounds** | A 0–100% slider for the frontend's own clicks and tones (steps of 10%). They are silent while the console's volume is 0. |
| **Sound output** | **Mono** (the default) or **Stereo**. |

The console has **one speaker**, so **Mono** is the default: the left and
right channels are added together and played out of that speaker. Some games
pan sounds hard to one side (Mega Man X on SNES, for example); in stereo you
would lose the other side on the speaker. Mono keeps both.

Mono is done in the system's sound configuration, not in any one emulator,
so it covers RetroArch, PCSX4All, apps and everything else. Change **Sound
output** to **Stereo** for headphones: the same setting applies to the
headphone jack too, and headphone users will usually want Stereo. The change
is saved and applies to every sound opened from then on — start a game after
changing it and the game has the new mode; a game already running keeps the
mode it started with. The frontend's own button sounds are already mono
(the same clip in both channels), so they sound the same either way.

The `x7-soundtest` command plays left, right, then both channels. In Mono it
first says that left and right are mixed into both channels, so the three
tones cannot be told apart by ear; switch to Stereo to check the channels
separately with headphones.

### Customization

| Row | What it does |
|---|---|
| **Cartridge colors** | Automatic colors from the pictures: **All systems**, **Per system** or **Off**. |
| **Systems** | Only shown when the mode is Per system: which systems have automatic colors (a row per system, on/off). |
| **Reset cartridge colors** | Forgets only the colors picked for single games. Asks first; your settings, emulators and games are not touched. |

You can also change one game's cartridge color from its X options panel
(**Change cartridge color**).

### System

| Row | What it does |
|---|---|
| **Languages** | The console's language, applied at once: English, Portuguese (Brazil), Chinese (Simplified), Russian, German, Italian, French, Spanish, Japanese, Arabic (العربية), Indonesian, Tagalog, Vietnamese, Thai, Montenegrin, Ukrainian. In Arabic the screens are laid out right to left, as on a phone: lists and tabs start at the right, and the D-pad's Left and Right move the way the arrows on the screen point, so Right on a slider makes it smaller. The L and R buttons keep their sides. |
| **Time & date** | Sets the clock (see below). |
| **Game Switcher** | On or off (on by default): hold FN on Home to go back to a saved game, and hold FN in a game to save your place (see [Game Switcher](#game-switcher)). |
| **Hold FN for** | Under Game Switcher, while it is on: how long FN is held in a game to save your place, 0.5 s to 5 s in half seconds (3 s by default). |
| **Games in the switcher** | Under Hold FN for, while the Game Switcher is on: how many games it shows at most, the newest ones, 5 to 100 (20 by default). |
| **Resume after power off** | On or off (on by default): POWER in a game saves your place, and the next start goes back into it (see [Resume after power off](#resume-after-power-off)). |
| **When connected to a computer** | Ask (the default), Transfer files, USB debugging or Charge only: what a new cable connection does (see [Connecting to a computer](#connecting-to-a-computer-use-usb-to)). |
| **Transfer files** | Starts the transfer by hand, even before the cable is noticed; the same checks as the dialog's choice. |
| **Developer options** | Only appears once you unlocked it (see [About handheld](#about-handheld) below). Inside: **Show frame time** (a readout in the corner, in ms), **USB debug shell** (off by default, see section 10), **Boot and shutdown text**, **Create bug report**, **Delete Neo Geo cache** (the big Neo Geo games' graphics and sound files in their save folders; each game makes its file again at its next start) and **Turn off developer options**. While they are on, **Security > Play time** also offers **1 min**, to try the limit out. |
| **Reset all settings** | Asks first, then puts the console's settings back to what they were when it was new — see below. |
| **BIOS Checklist** | BIOS files, checked by MD5 — see [The BIOS checklist](#the-bios-checklist). |

### Time & date

The console has **no clock battery**: the time is saved to the SD card when
you switch off with POWER, and put back at the next start. If the battery
ran out completely while the console was off, the time is gone and the
status bar shows no time until you set it again.

**Time & date** opens with the **Date** and **Time** rows (they say "Not
set" while the clock is unset) and a **24-hour clock** toggle. Tapping Date
or Time opens a picker — when the clock was never set, it asks for the
date first, then the time ("Step 1 of 2", "Step 2 of 2"). Left and Right
pick a field, Up and Down change it, **A** sets it. If the card can't be
written, it says "Set, but not saved for the next start".

### Reset all settings

Asks first, and lists exactly what happens:

- the system settings go back: theme, reduce motion, clock format, device
  name and the rest;
- the per-game choices go back: emulators and cartridge colors;
- the display settings go back: brightness, auto-dim and auto-sleep.

**Games, saves, save states, screenshots and the emulators' own settings
(RetroArch, PCSX4All) are not touched.** The console comes back in English.

### About handheld

| Row | What it shows |
|---|---|
| **Device name** | The console's name (used in the Settings list). A opens the keyboard to rename it. |
| **Model** | The console model |
| **X7 Game version** | The firmware version |
| **Kernel version** | The Linux kernel version |
| **Up time** | How long the console has been on (updates live) |
| **Build number** | Press **A** seven times to unlock the **Developer options** in System (a message counts the steps left; when it's already on: "No need, you are already a developer") |
| **Battery** | The charge percentage |
| **Charger** | Plugged in / Not plugged in |
| **X7DATA used / free / total** | The data card's space |
| **SD card size / name / maker** | The card's details |
| **Free memory** | Memory free of total |
| **Third party licenses**, **Attribution** | The legal pages |

## 8. Battery and power

- The **battery percentage** is in the top bar all the time; the icon is
  green while the battery charges.
- The percentage is an estimate: the console reads the battery's own scale
  and draws a straight line between empty and full. It can jump a point or
  two; that is normal.
- **Low battery:** when the charge gets critically low, the console warns
  and switches itself off after about 30 seconds so your saves are not
  lost. Plug in a charger and it keeps running, unless the battery goes on
  falling (see below).
- **POWER** switches the console off cleanly at any time (the running
  game's save is written first).
- **Charging while you play** is slow, and not every charger can do it: a
  weak one gives a running console nothing at all. Then the icon isn't
  green, the battery page says **Plugged in** and **Discharging**, and the
  percentage falls. The console knows it some 20 seconds after you plug the
  charger in; when the charger was in before you switched on, it takes 15
  minutes to an hour. Switched off, the console charges much faster.
- Updates wait for a charger when the battery is low (see below).

## 9. Updating X7 Game

Updates don't need a PC:

1. Download the `x7game-r36sx-<version>.x7update` file.
2. Copy it into the **X7DATA** drive (or into `X7DATA/update/`).
3. Put the card back and switch the console on.

The console checks the file, installs it (this takes a few minutes — not
seconds — and the screen shows it working), and restarts straight into the
new version. Please don't switch the console off while it is doing this.
Your games, saves and settings are not touched.

- The update is checked against its checksums before anything is written,
  and it **waits for a charger if the battery is low**.
- A file for another console or card layout is rejected, and the log
  (`x7game/logs/update.log`) says why.
- An update file for the version that is already running is only renamed,
  not installed again. Other waiting update files are renamed to "skipped"
  so an older one can't be installed over the new system later.
- The card has two system slots. If the power fails while an update is
  being written, the old system is untouched and the update simply runs
  again at the next start.

**Going back** to the previous version: over the USB shell, `x7-update
--rollback` then `reboot` (see below), or on a PC copy the files from
`x7game/previous/` into `cubegm/`.

A new version that hangs or doesn't come up is **not** rolled back by
itself: go back from a PC (see
[Troubleshooting](#the-console-doesnt-start-after-an-update)).

After going back, copying the same update file again doesn't install it.
To try it again, first delete the file `x7game/update-installed` on a PC,
then copy the update file into X7DATA.

Update files are **not signed**: the console can tell that a file is
damaged, but not who made it. Only use update files from the project's
release page.

From version 0.2 or older, flash the 0.3 image once first (X7DATA is
kept); the update slots came with 0.3.

## 10. The USB shell (for when you need more)

The console has a serial shell over its **OTG** USB-C port: connect it to
a PC, open the new COM port in PuTTY at 115200 baud and press Enter. It
gives a root prompt (`x7game:~#`) with commands like `x7-status` (hardware
state), `x7-console` (live hardware events), `x7-datarepair` (check and
repair X7DATA), `x7-update --status` and `poweroff`.

This section is deliberately short — the full instructions and the whole
command list are in the project **README.md** ("USB serial shell").

**The shell is off until you switch it on:** Settings > System > Developer
options > **USB debug shell** (Developer options appears after you press **A**
seven times on *Build number* in About handheld). Until then the COM port still
appears on the PC but nothing answers, and there is no USB network either.
**The same switch allows remote view and control**: a PC on the cable can then
see the screen, press the buttons and start games ([Remote](REMOTE.md)).
New and reset consoles (**Reset all settings**) start with it off, and an
update never turns it on: it stays on only if the settings file
`x7game/devopts` says so. A console updated from 0.3.1 or older, where the
shell was on by default, may now have it off; switch it on again if you use it.
The test versions 0.4.0-rc1 to 0.5.0-rc2 switched it on by themselves when
updating such a console. This update switches that off again, once, where it
can tell that nobody has changed it since; it cannot always tell, so check
here, and switch it off if you do not use it. Switching it on or off works without a restart. It is
switched off automatically when a Security PIN is set, and turning it on then
asks for the PIN. If you cannot reach the menu, put `usb_shell=on` in
`x7game/devopts` on the console's SD card from a PC (the file is plain text;
create it if it is missing), and if the file also has `usb_connect=charge` (or
an unknown value), change that line to `usb_connect=debug` or remove it. The same pages hold **Boot/shutdown console
text** (hidden by default) and **Create bug report**, which writes one file
to `X7GAME/x7game/logs/` for a bug report. It includes the names of your games,
your settings and the system's logs. It never includes your PIN (or its hash
and salt) or which game or menu buttons you pressed; passwords, user names and
keys in the settings, and the device name, are replaced with `<redacted>`.
Read the file before you post it publicly. A report made by an older version
can give your PIN away: delete those.

**Running another operating system (for developers).** If X7DATA holds a
folder `os/` with a file `kernel` in it, the console starts that kernel
instead of X7 Game. Most people never have this folder, and nothing happens.
If you see the console start something else, or a message that "the other OS
could not be started", look for the `os` folder on the X7DATA drive and
rename or delete it, or hold **B** while switching on to start X7 Game this
once. The details, for people who write their own firmware, are in
`docs/OTHER-OS.md`.

## 11. Troubleshooting

### The screen keeps going dark: safe start

If the menu stops working time after time, each time within a minute of the
last, the console helps itself:

1. At first it just starts again: once, or twice if the menu had been running
   for more than a minute before.
2. The next time it does a **safe start**: the menu as it was when the console
   was new. A message says so. Your settings are not read and changes to them
   are not saved. Games start without their saved position, holding FN saves no
   position, and a game is not resumed after power off. The Game Switcher still
   has the positions from before, except on a completely full card: if the
   console cannot note there that a game's position is now the older one, it
   removes that position as the game starts, rather than load an old one over
   newer saves later. A game you delete during a safe start keeps its own
   per-game settings, so a file you add later under the same name gets them. Your PIN and child mode work as usual, and so
   does **Charge only** if you chose it for USB. Your settings and saves stay
   as they were.
3. If the menu stops once more, it shows a small **safe menu** in plain English: **Try
   again**, **Save bug report**, **Restart** and **Power off**. Move with the
   D-pad, choose with A.

**Save bug report** writes a file to `X7GAME/x7game/logs/`, which you can read
on a PC. Send it with your report of the problem.

### "X7DATA was not closed cleanly"

If the battery ran out or the console hung, the next start asks — before
the games — whether to **check and repair** the data card. It takes about
a minute on a big card. **A** repairs, **B** means "not now" (you're asked
again next time). The repair keeps everything it can read, but a file the
damage made unreadable may be lost — so if the card has been acting up,
copy the important saves to a PC first. Over the USB shell, the same check
is `x7-datarepair`. A very large X7DATA is more than the console's memory
can check: on a card of about 128 GB or larger, the repair tells you to
check the card on a PC instead (a FAT32 card that size needs about 50 MB
of RAM for its file allocation tables alone).

### "No games yet"

The Games page has nothing to show when no `roms/<system>/` folder holds a
game, or when X7DATA is not ready (the page then says so, and why). Copy games
into the folders from [section 2](#where-games-go) and restart the console.

### X7DATA is missing, or the PC calls it RAW

**Were your games and saves on it? Then don't format it**, even when Windows
asks. Its file system is damaged, but a recovery program such as
[TestDisk](https://www.cgsecurity.org/wiki/TestDisk) may still be able to copy
the files off. After that, format the drive as exFAT, put the card back and
start the console: it makes the folders again.

If X7DATA never worked, the card most likely did not keep what the first start
wrote to it. Fake cards do that: they claim to be large, hold much less, and
lose the rest without an error. So do cards that are worn out.

- **Try another card.** Take one of a known brand from a shop you trust, and
  flash X7 Game onto it. This is also the quickest test.
- **Look at the size.** **Settings > About handheld > SD card size** should
  show what is printed on the card, or a little less: 62 to 64 GB for a 64 GB
  card. One that shows clearly more, such as 67 GB, is most likely fake.
- **Test the card.** This erases everything on it. Format the whole card with
  the [SD Memory Card Formatter](https://www.sdcard.org/downloads/formatter/),
  then let [H2testw](https://www.heise.de/download/product/h2testw-50539)
  (Windows) or [F3](https://fight-flash-fraud.readthedocs.io/) (macOS, Linux)
  fill it and read it back. If the format fails or the test finds errors, the
  card is bad. If it is fine, flash X7 Game onto it again.

### A game won't start

- The frontend shows the error when a game fails. The emulator's full
  output is in `X7DATA/system/logs/last-game.log` (on a PC, in the X7DATA
  drive).
- Check the game is in the right folder (table in section 2), that the
  file format is supported, and — for the systems that need one — that the
  BIOS file is in `X7DATA/bios/`. When a required one is missing, the console
  usually says "This system needs a BIOS file". The
  [BIOS checklist](#the-bios-checklist) names each file; look there without
  that message, too.
- Try the system's other emulator, if it has one: **X** on the game.
- Zipped games work; a multi-file game goes in its own sub-folder (a
  multi-disc one with an `.m3u`, see "How to copy games"). Several games in
  one sub-folder show as a folder on the Games page, not as one game.
- Emulation is new on this console: if a game misbehaves, please report it
  (with a photo of the screen and, if the console got that far,
  `x7game/logs/boot.log` from the card).

### The console doesn't start after an update

An update switches the console to its other system slot and keeps the
previous version on the card. If the new version hangs or doesn't come up
(black screen, or it keeps restarting), the console doesn't go back by
itself, but you can put the old one back from a PC:

1. Open the **X7GAME** drive on the PC.
2. In `x7game/previous/` are the old version's boot files. Copy all of
   them into `cubegm/`, replacing the files already there:
   `ApplicationFrame.dll`, `avp.uImage`, `vmlinux.uImage`,
   `advapi32.dll`, `Bubbles.scr`, `dtb.bin` and `xgame-logo.bmp`.
3. Put the card back into the console and switch it on.

The files in `previous/` are the version that ran before the update.
Your games, saves and settings are not affected.

### The clock is wrong after the console was off

The console has no clock battery. The time is saved when you switch off
with **POWER** and restored at the next start. If the battery ran out
completely while the console was off, the time was not saved — set it
again under Settings → System → Time & date. Until the clock is set, the
status bar shows no time (that is normal, not a bug).

### Warnings about the card being full or read-only

The frontend warns at the start and after each game when X7DATA is
read-only or almost full, because saves would fail. Free space on the
card, or re-seat it, and run the repair check if it keeps happening.

### The console switched itself off

- **Auto-sleep** (Settings → Display) turns the console off after idle
  time if you set it to something other than Never.
- **Low battery** switches it off before the battery is fully drained
  (section 8). Plug in the charger.

### Something else

Open an issue on the project's page with a photo of the screen and, if the
console got that far, `x7game/logs/boot.log` from the card.

## 12. FAQ

**Where do my saves go?**
`X7DATA/saves/<system>/`, in a folder with the emulator's name — PlayStation
memory cards in `saves/psx/memcards/`, save states in `saves/psx/states/`.
They survive deleting a game and survive updates.

**Do zipped games work?**
Yes. Copy the `.zip` into the system's folder; no unzipping needed.

**How do I delete a game?**
X on the game → Delete. The game file and its picture are removed; saves
and save states are kept.

**Can one system use two emulators?**
Yes; see [More than one emulator](#more-than-one-emulator). X on the system
picks the default; X on a single game picks it just for that game.

**I changed the emulator and my save is gone.**
It isn't: each emulator has its own saves. Change back and it is there.

**How do I get nicer names and box art?**
With [X7 Scraper](https://github.com/X7-Game/x7-scraper/releases), a free app
for your PC: see [Game names, box art and ratings](#game-names-box-art-and-ratings-x7-scraper).

**Can I use the second card slot?**
No. The R36SX's TF2 slot can't be used by this firmware; use TF1.

**How do I go back to the previous X7 Game version?**
Over the USB shell: `x7-update --rollback`, then `reboot`. Or, if the
console doesn't start at all, from a PC: copy the files in
`x7game/previous/` into `cubegm/` (see [Troubleshooting](#the-console-doesnt-start-after-an-update)).
The previous version stays available until the next update.

**Will an update delete my games or saves?**
No. Updates only touch the system part of the card; X7DATA and
`x7game.cfg` are not touched.

**How do I change the language?**
Settings → System → Languages. It applies at once.

**Why is there no time in the top bar?**
The clock hasn't been set (or was lost with a dead battery). Set it under
Settings → System → Time & date; it is then kept across switch-offs.

**How do I see why a game failed?**
`X7DATA/system/logs/last-game.log` holds the emulator's output.

## 13. Buttons, screen by screen

### Games tab — Home (console carousel)

| Button | Action |
|---|---|
| Left / Right | Previous / next system |
| L2 / R2 | 5 systems back / forward |
| A | Open the system |
| X | System options |
| FN (hold) | Game Switcher |
| START | Search all games |

### Games tab — game page

| Button | Action |
|---|---|
| Left / Right | Previous / next game |
| Up / Down | 10 games back / forward |
| L2 / R2 | Previous / next letter |
| A | Start the game |
| B | Back to the systems |
| START | Search this system |
| X | Game options |

### Options panel (game or system)

| Button | Action |
|---|---|
| Up / Down | Move between rows |
| Left / Right | Change the Emulator / Automatic colors choice |
| A | Choose the row |
| B / X | Close the panel |

### Delete confirmation

| Button | Action |
|---|---|
| Up / Down | Cancel / Delete |
| A | Choose |

### Search / Rename keyboard

| Button | Action |
|---|---|
| D-pad | Move over the keys |
| A | Press the key |
| B | Delete last character (Search: close when the query is empty) |
| Y | Space |
| X | Shift |
| START | Done (Search: results; Rename: save) |
| SELECT | Rename only: cancel |

### Search results

| Button | Action |
|---|---|
| Up / Down | Move |
| L2 / R2 | Jump |
| A | Open the game |
| B / START | Back to the keyboard |

### Game info page

| Button | Action |
|---|---|
| Up / Down | Scroll a line |
| L2 / R2 | Scroll a page |
| B / X | Back |

### Apps tab

| Button | Action |
|---|---|
| D-pad | Move over the apps |
| A | Open the app |
| X | App options (Open, App Info; card apps also Uninstall; RetroArch also Reset RetroArch settings. App Info and Uninstall are absent in child mode) |
| Y | Sort alphabetically / by order |
| L1 / R1 | Change tabs |

### Settings lists and pages

| Button | Action |
|---|---|
| Up / Down | Move between rows |
| A | Open the row / change the choice |
| Left / Right | Change a choice row's value (radio, toggle, slider) |
| B | Back one level (from the top of Settings or from Apps: to Games) |
| L1 / R1 | Change tabs (ignored on keyboard pages) |

### Time & date picker

| Button | Action |
|---|---|
| Left / Right | Pick a field |
| Up / Down | Change the field's value |
| A | Set and continue (date first, then time) |
| B | Back |

### In a game — the FN menu

| Button | Action |
|---|---|
| FN (tap) | Open the menu / continue |
| FN (hold, 3 s by default) | Save your place and open the Game Switcher |
| Up / Down | Move between rows |
| A | Choose |
| B | Back / continue |

### In a RetroArch game

| Button | Action |
|---|---|
| FN (tap) | X7 Game menu |
| FN + X | RetroArch menu |
| FN + START | Quit the game |
| FN + R1 / FN + L1 | Save state / load state |
| FN + Left / Right | State slot − / + |
| FN + R2 | Fast forward |
| FN + Y | Screenshot |
| FN + B | Pause |
| FN + SELECT | Reset |

### Anywhere

| Button | Action |
|---|---|
| VOL+ / VOL− | Volume |
| FN + VOL+ / FN + VOL− | Screen brightness |
| POWER | Switch the console off cleanly |

---

*X7 Game is free software. The project's README.md covers installing the
firmware, the card layout in detail, the USB shell and the known limits.*
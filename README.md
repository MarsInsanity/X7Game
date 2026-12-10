# X7 Game

A small, fast Linux for the **R36SX / R36S V2.6 / R36S V2.7** handhelds, the
R36S look-alikes built on the **HiChip E3100** (MIPS 74Kc, one core, 256 MB
RAM). X7 Game replaces the locked-down stock "hOS" (Linux 4.4) with a modern
**Linux 7.2** kernel and a **Buildroot** system, started straight from the SD
card. The console's flash chip is never touched: put the stock card back and
the console is exactly as it was.

The base OS is done; **emulation is being added now**. The screen shows the
first version of the X7 Game **frontend**: the Games page, a carousel of 3D
consoles and their cartridges drawn on the CPU, which starts each game in
its emulator (see [Playing games](#playing-games)), an Apps tab (RetroArch
and PCSX4All at their own menus) and Settings. The user guide is
[docs/USER-GUIDE.md](docs/USER-GUIDE.md).

> **Status:** the base OS (boot, screen, buttons, sound, data partition, USB
> shell, updates) works on a real R36SX. Emulation is new and still being
> tested. Please report what you see (see
> [Reporting problems](#reporting-problems)).

## What it does

| | |
|---|---|
| Boot | Linux 7.2 + BusyBox from the SD card (TF1), read-only squashfs root, no initramfs. Target: under 10 s to the console |
| Image | one `.img` of about 54 MiB (FAT32 boot partition + root file system) |
| Data partition | made at the first start on the rest of the card: **X7DATA** (exFAT), a second drive on a PC, for ROMs, BIOS files, saves, music, videos and photos (RecalBox folder names). Flashing a newer image keeps it |
| Updates | copy a `.x7update` file into X7DATA and switch on: installed into the second system slot, verified, then the console restarts into it; data and settings stay, the previous version stays available |
| Screen | the boot log, then the frontend (`x7-frontend`): 640x480, 16-bit, page-flipped; the 3D is drawn at 320x240 and doubled, the text at full resolution. If the screen can't be used it falls back to the text-mode test game list (`x7-browser`), whose **System information** page shows the hardware state and the latest hardware events |
| Games | RetroArch (a slim build made for this console) with libretro cores for the 8/16-bit and handheld systems, Game Boy Advance and arcade; PCSX4All (with an X7 Game port) for the PlayStation |
| Buttons | D-pad, A, B, X, Y, L1, L2, R1, R2, SELECT, START, FN, VOL+, VOL-, POWER; every press and release is logged (`/run/x7-events.log`, kept to its newest 64-256 KiB). L2, R2, VOL+, VOL-, FN, POWER and the headphone jack are interrupt-driven; the main pad is sampled every 16 ms (8 ms during games). The emulators see them as one gamepad, "X7 Game Gamepad". The analog sticks are wired to the D-pad and face buttons |
| Display | 640x480, 32-bit colour (16.7 million colours) framebuffer console, 16-bit in the frontend and in games; the panel timing is the one the bootloader sets up |
| Sound | ALSA sound card (speaker and headphone jack). `x7-soundtest` plays test tones |
| Brightness | FN + VOL+ / VOL- (remembered across restarts) and the Display settings. Auto-dim after 60 s without a button press is on by default (release note: long cutscenes now dim; any button brings the screen back, and that press also reaches the game). Auto-sleep switches the console off cleanly (or goes to standby, see Power) after a set idle time (`off_after_s`, at least 60 s, default never); when set, the screen dims at least 30 s before it. Neither happens while the charger is plugged in |
| Headphones | automatic switching: headphones in = speaker off, headphones out = speaker on, printed on every change. The speaker amplifier is also off while the volume is 0 |
| DC port | charger plugged / unplugged printed; battery % printed whenever it goes up or down |
| OTG port | connected / disconnected printed; a **root shell over USB serial** (PuTTY) |
| Power | POWER pressed = clean power-off; Auto-sleep does the same after the idle time set in the Display settings (default never). With "Use standby" on (Settings > Battery, off by default; `use_standby=1` in x7game.cfg), a short press of POWER and Auto-sleep go to standby instead (screen off, game paused and muted, the clock keeps running; any button wakes it, and that press does nothing else), POWER held 1.5 s = clean power-off, and 2 h in standby (`off_after_standby_s`, not counted while charging) or a low battery end in a clean power-off. No standby while an update is installed or X7DATA is repaired; at power-on the console switches straight off again if the battery is at or below the cutoff and no charger is plugged in |
| Crashes | a kernel driver bug (an "oops") stops only the program that hit it: the frontend comes back and the details reach the logs |
| TF2 | not supported: the R36SX's second card slot can't be used (see [Known limits](#known-limits)) |
| Memory | about 114 MiB for programs, plus compressed memory (zram, 32 MiB by default, `zram_mb` in `x7game.cfg`, 32-128 or 0 = off) so big games aren't stopped when memory runs short |

## Supported consoles

| Console | Image |
|---|---|
| R36SX / R36S running the **V2.6 firmware** (unencrypted boot files), including V2.7 hardware running it | `x7game-r36sx-<version>.img` |
| **"Bootloader protected" V2.7** consoles | `x7game-r36sx-v27protected-<version>.img`, only built when the V2.7 boot key is available (see [Known limits](#known-limits)) |

## Install

1. Download `x7game-r36sx-<version>.img.zip` (or `.img.xz`) from the
   [releases](../../releases) and unzip it.
2. Write the `.img` to a microSD card (2 GB or bigger) with
   [balenaEtcher](https://etcher.balena.io/) or [Rufus](https://rufus.ie/).
   This erases the card, so don't use your stock card. Keep the stock card as
   your way back.
3. Put the card in the **TF1** slot and switch the console on.

The first start takes a few seconds longer: X7 Game turns the rest of the card
into the data partition (see below).

On a PC the card then shows two drives:

- **X7GAME** (48 MB): the boot files. `x7game/x7game.cfg` holds the settings
  (battery cutoffs, headphone polarity, start volume, update battery level,
  zram size, screen idle timers). They are all commented out, so X7 Game's
  defaults apply and follow updates; remove the `#` in front of one to change
  it. One `KEY=VALUE` per line, text after `#` is ignored, and a line with an
  empty value keeps the default. Lines the console can't use are
  listed in `boot.log`. `x7game/logs/` holds the logs of the last start
  (`boot.log`) and of the last session (`last-session.log`, written when you
  switch off with POWER).
- **X7DATA** (the rest of the card): your files.

## Data partition (X7DATA)

| Folder | What |
|---|---|
| `roms/<system>/` | games, one folder per system, named like RecalBox: `nes`, `snes`, `gb`, `gbc`, `gba`, `megadrive`, `mastersystem`, `gamegear`, `pcengine`, `psx`, `neogeo`, `fbneo`, ... (list: [data-folders.txt](br2-external/board/r36sx/overlay/usr/share/x7game/data-folders.txt); the systems that run today are under [Playing games](#playing-games), the other folders wait for their emulators) |
| `bios/` | BIOS files some systems need |
| `saves/` | game saves and save states |
| `screenshots/` | screenshots |
| `music/`, `videos/`, `photos/` | media |
| `overlays/`, `shaders/`, `system/`, `userscripts/` | for the frontend and emulators (later) |

- It is exFAT (no 4 GB file limit; Windows, macOS and Linux read it). A
  FAT32 X7DATA made on a PC (or by older versions) works too.
- If X7DATA wasn't closed cleanly (the battery ran out, the console hung),
  the console asks at the next start, before the games, whether to check
  and repair it (A = repair, B = not now; you're asked again next time).
  Over the USB shell: `x7-datarepair`.
- On the console it is mounted at `/share`.
- Missing folders are created again at every start; nothing in it is ever
  deleted.
- **Re-flashing keeps your data:** flashing a newer X7 Game image
  (balenaEtcher, or Rufus in image mode) rewrites only the first part of the
  card. The next start finds X7DATA where it was and only restores its
  partition table entry; it never formats a partition that holds a file
  system. Back up anyway before re-flashing.
- The partition table entry now covers X7DATA exactly to the end of the card.
  Cards made by earlier versions are corrected at the first start (the entry
  was rounded down, and Windows could then offer to format the drive: don't,
  start the console once instead).
- A data partition X7 Game doesn't recognise or finds damaged is left alone
  (never formatted, never mounted); check it on a PC.

## Playing games

1. On a PC, copy your games into **X7DATA** `roms/<system>/` (folder names
   below) and any BIOS files into `bios/`. Zipped cartridge games work. A
   game made of several files (a CD game's `.cue` and `.bin` tracks) can
   go in its own sub-folder: each sub-folder is one game, which starts its
   `.m3u`, `.cue`, `.chd`, `.pbp` or `.iso` (or its first file), so don't
   sort several games into one sub-folder. Names are shown without their
   tags, e.g. `Tetris (USA) [!].gb` as "Tetris" (**X** on the game shows
   its file and size, and offers to rename or delete it).
2. On the console pick a system, then a game, and press **A**.

Names and cartridge pictures can come from the X7 Game scraper app
(coming): when `roms/<system>/gamelist.xml` and `roms/<system>/media/x7/`
are present, the games show the scraped names and their label pictures;
otherwise a game keeps the name from its file and the default picture.

The Games page shows the systems that have games as 3D consoles; the one in
the middle floats. **A** opens it: the console slides away and its games
come in as cartridges (or discs, cards, boards). **A** on a game puts the
cartridge into the console, and the screen switches off like an old TV
before the game starts. After the game the cartridge comes back out.

**START** opens Search: type a name with the on-screen keyboard and the
matching games come up — from every system on the Home page, from the one
open system on its page; **A** on a result opens that game. **X** opens
the options: which emulator a system or a single game starts with (saved
on X7DATA, `system/frontend-games.cfg`), and on a game **Rename** and
**Delete** — deleting removes the game's file and its picture from X7DATA;
its saves and save states are kept.

Search and Rename share a QWERTY on-screen keyboard (digits, letters,
`' - . , & ! ? : ( ) " _`, Space, Delete, Done). **Shift** types the next
letter in capitals, or the symbol of a number key (`!` `@` `#` ...); press
it twice for Caps Lock (letters only), a third time to turn it off. The
key caps show what the next key types. On Rename, Shift turns itself on
for a letter when the name is empty or ends with a space, so names come out
as "Title Case"; press Shift to type that letter in lowercase. Search ignores
case and never capitalises.

| Search / Rename keyboard | |
|---|---|
| D-pad | move over the keys (left / right wrap around the row) |
| A | press the key |
| B | delete the last character (Search: close when the query is empty) |
| Y | space |
| X | Shift |
| START | Done: Search shows the results, Rename saves |
| SELECT | Rename only: cancel |

| Home | |
|---|---|
| D-pad left / right | previous / next system |
| L2 / R2 | 5 systems back / forward |
| A | open the system |
| START | search all games |
| X | options for the selected system |

| Games page | |
|---|---|
| D-pad left / right | previous / next system or game |
| D-pad up / down | 10 games back / forward |
| L2 / R2 | previous / next letter (games), 5 systems back / forward (systems) |
| A | open the system / start the game |
| B | back to the systems |
| START | search this system's games |
| X | options: emulator, rename, search, delete |

The last game started is remembered (`X7DATA/system/frontend.state`) and
selected again next time. The time in the top bar only shows once the clock
is set (the console has no clock battery); it is set under Settings > System
> Time & date, saved on the card's small X7GAME partition
(`x7game/clock`) when the console is switched off and restored at the next
start.

| Folder | System | Emulator | BIOS (in `bios/`) |
|---|---|---|---|
| `nes`, `fds` | NES / Famicom, Famicom Disk System | FCEUmm | `disksys.rom` (FDS only) |
| `snes` | Super Nintendo | Snes9x 2005 | |
| `gb`, `gbc` | Game Boy, Game Boy Color | Gambatte | |
| `gba` | Game Boy Advance | gpSP | `gba_bios.bin` (optional, a built-in one is used otherwise) |
| `mastersystem`, `megadrive`, `gamegear`, `sg1000`, `segacd`, `sega32x` | Sega 8/16-bit, Sega CD, 32X | PicoDrive | `bios_CD_U.bin`, `bios_CD_E.bin`, `bios_CD_J.bin` (Sega CD only) |
| `pcengine`, `pcenginecd` | PC Engine / TurboGrafx-16 (+ CD) | Beetle PCE Fast | `syscard3.pce` (CD only) |
| `ngp`, `ngpc` | Neo Geo Pocket (Color) | RACE | |
| `wswan`, `wswanc` | WonderSwan (Color) | Beetle WonderSwan | |
| `atari2600` | Atari 2600 | Stella 2014 | |
| `atari7800` | Atari 7800 | ProSystem | `7800 BIOS (U).rom` (optional) |
| `lynx` | Atari Lynx | Handy | `lynxboot.img` |
| `neogeo` | Neo Geo | FB Alpha 2012 Neo Geo | `neogeo.zip` (next to the games) |
| `mame` | Arcade (there is no MAME core: the sets FB Alpha 2012 runs, CPS-1, CPS-2, Neo Geo) | FB Alpha 2012 CPS-1 / CPS-2 / Neo Geo: the one that runs the set, by the zip's name (X picks another) | FB Alpha 2012 romsets; `neogeo.zip` next to the Neo Geo games |
| `fbneo` | FB Alpha (CPS-1, CPS-2, Neo Geo) | the same as `mame` | the same as `mame` |
| `psx` | PlayStation (`.cue`/`.bin`, `.chd`, `.pbp`, `.iso`, `.img`) | PCSX4All | `scph1001.bin` (or `scph5501.bin`, `scph7001.bin`, ...; without one a built-in BIOS is used, which most games accept) |

**In a game:** tap **FN** (press and release it on its own) for the X7 Game
menu, drawn over the paused game: **Continue**, **Save** and **Load** (slots
1 to 9, with the date of each; Load also offers the quick save in slot 0,
where RetroArch's FN+R1 saves unless FN+left / right chose another slot),
**Cheats** (switch them on and off),
**Controls**, **Native Menu** (the emulator's own) and **Exit Game**. The
D-pad moves, A chooses, B goes back; FN again continues. Cheat files go to
`cheats/<core name>/<game>.cht` (PlayStation:
`system/pcsx4all/cheats/<disc ID>.txt`).

**In a game (RetroArch):** hold **FN** and press

| | | | |
|---|---|---|---|
| X | menu | START | quit to the Games page |
| R1 | save state | L1 | load state |
| D-pad left / right | state slot - / + | R2 | fast forward on / off |
| Y | screenshot | B | pause |
| SELECT | reset | | |

In RetroArch's menu, as everywhere on the console, A chooses and B goes back.

**In a PlayStation game (PCSX4All):** B = Cross, A = Circle, X = Triangle,
Y = Square, plus L1/R1/L2/R2, SELECT, START and the D-pad. The emulator's own
menu is under **Native Menu** in the FN menu (D-pad to move, A to choose, B
back); **Quit to game list** is at the bottom.

VOL+ / VOL- change the volume and POWER switches off (the game's save is
written first), as everywhere. In the first 15-20 s after switching on, a
game may wait a few seconds ("Preparing memory") until all of the RAM is
available.

Saves and save states go to `saves/<system>/` (PlayStation:
`saves/psx/memcards/` and `saves/psx/states/`), screenshots to
`screenshots/`. RetroArch writes in-game saves every 30 s when they change.
RetroArch's settings live in `system/retroarch/retroarch.cfg` (changes made in
its menu are saved there; it is checked before every game and replaced with
X7 Game's defaults if it is missing or damaged, so deleting it gets the
defaults back). If a game doesn't start, the frontend shows the error and
`system/logs/last-game.log` holds the emulator's output. The frontend also
warns, at the start and after each game, when X7DATA is read-only or almost
full, because saves would fail.

## Updating

From X7 Game 0.3 on, updates don't need a PC flashing tool:

1. Download `x7game-r36sx-<version>.x7update` from the
   [releases](../../releases).
2. Copy it into the **X7DATA** drive (or `X7DATA/update/`).
3. Put the card back and switch the console on. It checks the file, installs
   it (a few seconds, shown on the screen), renames it to
   `.x7update.installed` and restarts straight into the new version. Any
   other waiting `.x7update` files are renamed to `.x7update.skipped`, so an
   older one can't be installed over the new system later (rename one back
   to install it). A file with the version that is already running is only
   renamed, not installed again.

Your files (X7DATA) and settings (`x7game/x7game.cfg`) are not touched. The
update is checked against its checksums before anything is written, and it
waits for a charger if the battery is low (below about 25 %,
`battery_update_level` in `x7game.cfg`). A file for another console or card
layout is renamed to `.x7update.rejected`; `x7game/logs/update.log` says why.

How it works: the card has two system slots (A and B). An update writes the
new system into the slot that is not running and reads it back; only then
it switches the kernel files on X7GAME to the kernel for that slot. If the
power fails while the slot is written, the old system is untouched and the
update simply runs again at the next start.

**Going back:** the previous kernel files are kept in `x7game/previous/`
and the previous system stays in the other slot until the next update.
Over the USB shell type `x7-update --rollback` then `reboot`, or on a PC copy
the files from `x7game/previous/` into `cubegm/`.

Over the USB shell: `x7-update --status` (running slot and versions),
`x7-update --check FILE`, `x7-update FILE` (install, then `reboot`; until
that reboot a second install or a rollback is refused).

From 0.2 or older, flash the 0.3 image once (X7DATA is kept): the system
slots came with 0.3.

## USB serial shell

Connect the console's **OTG** USB-C port to a PC. Windows 10/11 shows a new
**USB Serial Device (COMx)** in Device Manager > Ports (no driver needed;
note the number, it can change between X7 Game versions). In PuTTY:

1. On the **Session** page (the top of the tree on the left) set
   **Connection type: Serial**, **Serial line: COMx** (the number from
   Device Manager) and **Speed: 115200** (any speed works). The Connection >
   Serial page alone is not enough: with "SSH" still selected on the Session
   page and no host name, Open does nothing.
2. Optional: Connection > Serial > Flow control: None.
3. Click **Open**, then **press Enter**: you get a root shell
   (`x7game:~#`).

Only one program can have the COM port open at a time.

If it doesn't work, switch the console off with POWER and look at
`x7game/logs/last-session.log` on the card (its "USB serial shell" section).

```
x7-status                    the hardware state
x7-console                   the hardware state, then every hardware event, live
x7-launch fceumm FILE        start a game (emulator name from systems.txt;
                             refused while another game runs)
x7-launch --app retroarch|pcsx4all
                             open an app at its own menu, no game loaded
x7-launch --reset-config retroarch
                             put RetroArch's settings back to the defaults
x7-bugreport                 write one bug report file to x7game/logs
x7-soundtest                 test tones (speaker or headphones)
x7-datarepair                check and repair X7DATA
x7-fbspeed                   screen write speed, uncached and write-combined
x7-update --status           running system slot and versions
poweroff                     switch the console off
```

Display speed-ups (both on by default; `0` in `x7game.cfg` turns one off):
write-combined screen memory (`fb_writecombine`, about 4.7x faster screen
writes; `x7-fbspeed` measures it) and hardware scaling of RetroArch's
pictures (`fb_hwscale`). Programs must write write-combined screen memory
with plain 32-bit stores, not `memcpy`, which garbles it (see
[HARDWARE.md](docs/HARDWARE.md), "Display"). To see the scaler by hand over
the USB shell (it
enlarges the top-left quarter of the screen; `off` puts it back):

```
echo "320 240" > /sys/bus/platform/devices/1883a000.framebuffer/scale
echo off > /sys/bus/platform/devices/1883a000.framebuffer/scale
```

### Developer options

The three switches live in Settings > System > Developer options and are
kept in `x7game/devopts` on the **X7GAME** drive (plain lines
`usb_shell=on|off` and `boot_console=on|off`; a missing file or any other
value means the defaults). The console only reads it.

- **USB debug shell** (default on). The serial gadget is always made, so
  the PC's COM port stays the same; when the option is off, `x7-usb-shell`
  stays idle and checks again every 2 seconds, and no shell answers. Turning
  it back on works without a reboot. A shell that is open when it is turned
  off is hung up within about 2 seconds. Setting a **Security PIN** writes
  `usb_shell=off` automatically; the switch can turn it back on. If the
  switch cannot be reached, switch the console off, put the card in a PC and
  delete `x7game/devopts` (or set `usb_shell=on` in it); the next start has
  the shell again.
- **Boot/shutdown console text** (default hidden). When on, the start and
  stop scripts' output is shown on the console as well as kept in
  `x7game/logs/boot.log` and `last-session.log`. The kernel's own early
  boot messages cannot be turned back on from the card: the image's command
  line uses `loglevel=3` (critical and worse only), and messages before
  userspace have already been decided. While hidden the screen shows the
  bootloader's picture until the framebuffer driver takes the panel over
  (then black) and stays black until the frontend draws.
- **Create bug report** writes one file,
  `x7game/logs/bugreport-YYYYMMDD-HHMMSS.txt` (or `bugreport-up-<seconds>s.txt`
  when the clock was never set): `x7-report`'s system report, dmesg, boot
  and last-session reports, the boot console output, last-game.log, the
  hardware and gamepad event logs, `/run/x7-*` state files, memory/disk,
  and the settings files. `x7game/security` is never read (its PIN hash and
  salt are not in the report) and `device_name` is replaced with
  `<redacted>`; everything else in the settings is kept (the boot settings
  `devopts`, `playtime`, `theme`, `language`, `clock`, `brightness`,
  `x7game.cfg`, plus `x7-settings.cfg`, `frontend-games.cfg` and the
  RetroArch/PCSX4All configs). The file is capped
  at 512 KiB (long logs keep their tail) and written atomically; the frontend
  shows its path. `x7-bugreport` does the same over the USB shell.

## Known limits

- **Emulation is new:** RetroArch, the cores and PCSX4All have not been
  through much testing on the console yet.
- **TF2:** the second card slot can't be used. The SoC has one SD
  controller, the stock system never saw a second card, and it is not a USB
  card reader ([TreeFrogUI's investigation](https://github.com/tzubertowski/TreeFrogUI/blob/main/docs/dev/sd2-investigation.md)).
  X7 Game uses TF1 only.
- **Headphone detection polarity** is not confirmed. If plugging and
  unplugging are reported the wrong way round, set
  `headphone_plugged_level=1` in `x7game/x7game.cfg`.
- **Battery** readings come from the SoC's ADC on the console's own scale
  (about 128 = empty, 175 = full), not calibrated in volts. The percentage
  is a straight line between those points.
- **Refresh rate:** the panel runs at the timing the bootloader programs (the
  stock firmware's mode); X7 Game does not change it yet.
- **Protected V2.7 consoles** need the bootloader's ChaCha20 key to wrap the
  kernel. It is not in this repository. With a dump of a V2.7 console's NOR
  bootloader, the key can be given to the build as the `X7_V27_KEY` secret.
- Only the lower 128 MiB of RAM are usable (the upper half mirrors it).

## Reporting problems

Open an [issue](../../issues) with a photo of the screen and, if the console
got that far, `x7game/logs/boot.log` from the card.

## Building

The GitHub workflow (`.github/workflows/build.yml`) builds the image on every
pushed `v*` tag and publishes it as a release; it can also be started by hand
(Actions > Build X7 Game > Run workflow). Locally, on Linux or WSL:

```
sudo apt install build-essential bc bison flex cpio rsync unzip file wget python3 git libssl-dev
scripts/build.sh [OUTPUT_DIR]   # images in output/images/
```

The first build takes about an hour (it builds the toolchain). On WSL, clone
X7 Game into the Linux home directory (not `/mnt/c`: the kernel has file
names that differ only in case) and build with a `PATH` without the Windows
entries (Buildroot refuses spaces in `PATH`). `X7_VERSION` and `X7_COMMIT`
may only contain `A-Z a-z 0-9 . _ -`. A release can only be published from
the commit its version tag points at: for a new build, use a new version.

| Path | What |
|---|---|
| `br2-external/` | the Buildroot external tree (`BR2_EXTERNAL`) |
| `br2-external/configs/x7game_r36sx_defconfig` | the Buildroot configuration |
| `br2-external/board/r36sx/patches/linux/` | kernel patches: NZEUS Deck's R36S drivers + X7 Game's changes |
| `br2-external/board/r36sx/linux.config`, `linux-x7.fragment` | kernel configuration |
| `br2-external/board/r36sx/x7game-r36sx.dts` | the board description appended to the kernel |
| `br2-external/board/r36sx/mkx7boot.py` | builds the boot files the factory bootloader loads |
| `br2-external/board/r36sx/mkdisk.py`, `mkupdate.py`, `post-image.sh` | build the SD card image and the update file (card layout in `post-image.sh`) |
| `br2-external/board/r36sx/overlay/` | the system's own files (init scripts, USB shell) |
| `br2-external/board/r36sx/stock/` | the console's stock board files (see below) |
| `br2-external/package/x7-hwmon/` | the console's hardware monitor, the virtual gamepad (`x7-padd`), the test game list (`x7-browser`, the frontend's fallback) and `x7-datapart` (data partition table entry and clean-close check) |
| `br2-external/package/x7-frontend/` | the frontend (`x7-frontend`): software 3D, the Games page, starting the games. `make -C br2-external/package/x7-frontend/src host` builds a PC test version that runs without a screen and writes snapshots (see `main.c`, `X7FE_SCRIPT`) |
| `tools/frontend/` | `mkmodels.py` (packs `assets/models` into the frontend's `.x7s` files at build time) and `mkfont.py` (makes the font header from Roboto) |
| `br2-external/package/retroarch/` | RetroArch: `Makefile.r36sx` (the slim build) and the `x7fb` video driver, as a patch |
| `br2-external/package/libretro-*/` | the libretro cores |
| `br2-external/package/libudev-zero/` | libudev without a udev daemon (RetroArch finds the gamepad with it) |
| `br2-external/package/pcsx4all/` | PCSX4All, the PlayStation emulator, with the X7 Game port (screen, buttons, sound; no SDL), as patches |
| `br2-external/board/r36sx/overlay/usr/share/x7game/` | `systems.txt` (system folders and their emulators), RetroArch's defaults (`retroarch.cfg`, `retroarch-fixed.cfg`) |
| `docs/HARDWARE.md` | what is known about the hardware and where it comes from |
| `docs/BENCHMARKS.md` | measured graphics performance: screen fill, software 3D, sprites |

## Credits and licences

X7 Game is free software under the **GNU General Public License v3.0 or
later** ([LICENSE](LICENSE)). The kernel patches and the board description
are under **GPL-2.0**, like the Linux kernel. X7 Game builds directly on:

- **[NZEUS Deck](https://github.com/nzeuslab/nzeus-deck)** by NZEUS LAB
  (Naser Ashknani), GPL-3.0-or-later; its Linux kernel code is GPL-2.0. X7
  Game takes from it the R36S kernel drivers (framebuffer, sound, battery,
  charger and power button, AVP memory release, USB, AVP mailbox), the CPU
  timer and clock patches, the kernel configuration, the board description,
  the boot container and entry shim, the AVP stand-in, the V2.7 boot-file
  wrapper, the power-on picture format and the USB serial shell (gadget
  descriptor and shell launcher), plus the hardware findings behind all of
  them.
- **[linux-hichip](https://github.com/SiarheiVolkau/linux-hichip)** by
  Siarhei Volkau, GPL-2.0: the HiChip HC16xx Linux kernel (branch
  `hc16xx-7.2`, commit `da5f1a22`). Builds download it from X7 Game's
  [fork](https://github.com/MarsInsanity/linux-hichip), where that commit is
  tagged `x7game-base-da5f1a22`.
- **[Buildroot](https://buildroot.org/)**, GPL-2.0-or-later: the build
  system. Every package keeps its own licence (BusyBox GPL-2.0, glibc
  LGPL-2.1, alsa-lib LGPL-2.1, alsa-utils GPL-2.0, ...); a build writes them
  all to `output/legal-info` with `make legal-info`.

Emulation:

- **[RetroArch](https://github.com/libretro/RetroArch)** 1.22.2 by the
  libretro team, GPL-3.0-or-later: the frontend for the libretro cores. X7
  Game builds it with its own `Makefile.r36sx` and adds a framebuffer video
  driver, `x7fb` (`br2-external/package/retroarch/`).
- **[libudev-zero](https://github.com/illiliti/libudev-zero)** by illiliti,
  ISC: libudev without a udev daemon, for RetroArch's input drivers.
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
  | Beetle PCE Fast, Beetle WonderSwan (Mednafen) | [libretro/beetle-pce-fast-libretro](https://github.com/libretro/beetle-pce-fast-libretro), [libretro/beetle-wswan-libretro](https://github.com/libretro/beetle-wswan-libretro) | GPL-2.0-or-later |
  | RACE | [libretro/RACE](https://github.com/libretro/RACE) | GPL-2.0-or-later |
  | Stella 2014 | [libretro/stella2014-libretro](https://github.com/libretro/stella2014-libretro) | GPL-2.0 |
  | ProSystem | [libretro/prosystem-libretro](https://github.com/libretro/prosystem-libretro) | GPL-2.0-or-later; bupboop Zlib |
  | Handy | [libretro/libretro-handy](https://github.com/libretro/libretro-handy) | zlib licence (Blip_Buffer LGPL-2.1-or-later) |
  | FB Alpha 2012 CPS-1, CPS-2, Neo Geo | [libretro/fbalpha2012_cps1](https://github.com/libretro/fbalpha2012_cps1), [_cps2](https://github.com/libretro/fbalpha2012_cps2), [_neogeo](https://github.com/libretro/fbalpha2012_neogeo) | FB Alpha licence (*n-c*), MAME licence (*n-c*); zlib and minizip Zlib; Neo Geo also LZMA SDK public domain, un7z BSD-3-Clause |

- **[PCSX4All](https://github.com/gameblabla/pcsx4all_rs97_rg350)**,
  gameblabla's RG350 fork (from PCSX / PCSX-df / PCSX-R, with work by
  Franxis & Chui, Unai, Ulrich Hecht, notaz (PCSX ReARMed), Dmitry Smagin,
  senquack and gameblabla), GPL-2.0-or-later, its MIPS dynarec MIT, minizip
  Zlib: the PlayStation emulator. X7 Game adds its own port for the console
  (`br2-external/package/pcsx4all/`).
- **[libchdr](https://github.com/rtissera/libchdr)** by Romain Tisserand,
  BSD-3-Clause: CHD disc images for PCSX4All.

Frontend:

- **[Roboto](https://github.com/google/fonts/tree/main/ofl/roboto)**,
  Copyright 2011 The Roboto Project Authors, SIL Open Font License 1.1: the
  frontend's font, built into it as pre-rendered glyphs
  (`br2-external/package/x7-frontend/src/font_roboto.h`, made by
  `tools/frontend/mkfont.py`).
- **[stb_image](https://github.com/nothings/stb)** 2.34 by Sean Barrett and
  contributors (commit `6b5799bae8a1fe3792691ef4b72ae26434c3e799`,
  `stb_image.h` unmodified, sha256 `dfc2aadd…e020`), MIT or public domain
  (Unlicense): reads the pictures of the Storage page's photo previews,
  PNG and JPEG only, in a separate process locked down before it reads a
  byte (`thumb.c`; the licence text in `LICENSE.stb_image`).

Hardware research used (no code copied):

- **[TreeFrogUI](https://github.com/tzubertowski/TreeFrogUI)** (frontend
  CC BY-NC-SA 4.0, other parts under their own licences): the R36SX card
  format, the second-SD-slot investigation, battery/charger ADC values, the
  OTG controller, and which libretro cores and build switches suit this
  CPU.
- **[LilSmokeOS](https://github.com/josepilas/LilSmokeOS)** (MPL-2.0): stock
  board-file analysis and evidence that stock cards may carry a second
  partition.
- **[ShallotsOS](https://github.com/MarsInsanity/ShallotsOS)** (CC BY-NC-SA
  4.0): the idea and PC-side workflow of the USB serial shell (configfs ACM
  gadget, PuTTY on Windows' built-in driver).

**Stock board files:** `br2-external/board/r36sx/stock/` holds the console
manufacturer's own board description files (`Bubbles.scr`, `dtb.bin`) from
the stock V2.6 and V2.7 firmware, unmodified. The factory bootloader reads
them at power-on (they set up the screen), so the card image must contain
them. They remain the manufacturer's.

# Who owns which file

X7 Game's programs talk to each other through small files. This page says, for
each of them, who writes it, who reads it, what is in it, and what a reader
does when it is missing or broken. It describes the code as it is.

`tests/arch/check-paths.py` reads the tables with a `begin` and an `end` mark
and compares them with the code, so they cannot fall behind. It fails when

- a program names a path under `/run`, `/boot/x7game`, `/share/system` or
  `/tmp/x7*` that has no row,
- a program names a path and is not in its row, or writes one it is only a
  reader of,
- a row lists a program that does not name the path any more,
- a path gets a second writer, or one of the exceptions another one,
- a library that writes one of the paths gets another user,
- a program writes a file in a folder the test cannot tell, and no row can be
  that file,
- an exception, an `unclear:` or a `soon:` is not needed any more,
- a function it does not know is given one of the paths, puts one into its
  caller's buffer, or returns one.

## The rules

1. **One owner, one writer.** Another program that wants a change asks the
   owner: a command, an exit code, a request file.
2. **A file others read is replaced whole:** written under a temporary name in
   the same folder, then renamed. (Marks that are only there or not there, and
   logs, are not.)
3. **A reader decides what a missing or broken file means,** and it is in the
   last column. For the PIN, child mode and the USB shell that is always the
   locked side.
4. **Files in `/run` need no version:** every start makes them again, and all
   programs come in one image.
5. **Files on the card (`/share`) and the boot partition (`/boot`) must stay
   readable by the system before this one:** `x7-update --rollback` starts it.
   Add only what the old reader ignores. A `.pos` record takes no new line at
   all.
6. **`/run/x7-*` goes into a bug report** (4000 bytes of each). Nothing secret
   goes there.

## When a branch changes something

Run `tests/arch/check-paths.py` (10 seconds, it builds nothing). It names the
file, the line and the cell. What to do:

| The branch | Edit |
|---|---|
| splits a program into more files | One line in "Programs with more than one file". No row changes |
| moves a writer to another file of the same program | Nothing |
| moves code to a library (`br2-external/common`, a sourced `/usr/libexec/*.sh`) | The library takes the place of the programs in the cells it now does the work for. Its users: one line in "Libraries", and in `LIBRARIES` in `check-paths.py` when it writes |
| uses a library that writes, from one more program | Not taken, as a second writer is not. When it only reads with it: its name in the line and in `LIBRARIES`, and a word in the review |
| moves a writer to another program | The new name in the *Writers* cell in place of the old one, and as *Owner*. For an exception also in `FROZEN` |
| adds a path | A row, with one writer and every reader |
| adds a reader | Its name in the *Readers* cell |
| adds a second writer | Not taken: the owner does it, asked by a command or a request file |
| takes a writer away | The *Writers* cell. For an exception `FROZEN` too; with one writer left the exception goes out of both |
| removes a file from the console | The row goes |
| adds a function that gets a path | Its name in `WRITES` or `READS` (scripts: `script:function` in `SH_WRITES` or `SH_READS`) in `check-paths.py`. The test compares that with what the function does |
| removes such a function, or moves it to another program | Its name goes from the list: the test says so |
| adds a function that puts a path into a buffer, or returns it | Its name in `FILLS` (always the same path), `INTO` (made of its arguments) or `RETURNS` |
| writes a file that is not under `/run`, `/boot/x7game` or `/share/system`, in a folder the test cannot tell | Its name in `ELSEWHERE`, after a look at where it is |

1. Merge, run the test, and go through its lines from the top: one missing line
   in "Programs" or "Libraries" can be the reason for many of them.
2. "does not name it (any more)": first find out where the work went. A row or
   a name goes only when the console does not do it any more.
3. `FROZEN`, `LIBRARIES`, `UNCLEAR`, `OUTSIDE` and `SOON` in `check-paths.py`
   only lose lines and names (a new library brings its line, with the programs
   that wrote before). `check-paths.py --frozen` prints them as the tables are
   now. `check-lists.py` compares them with the base branch's: a new line fails,
   and one in `OUTSIDE` or `ELSEWHERE`, or another user of a library, is a
   warning that a review looks at.
4. Run it again until it says `ok`.

## How the tables are read

- *Writers* make, change, rename or remove the file. *Readers* only look. A
  program that does both is a writer. Who only changes the mode or the time is
  no writer.
- Files are named by their last part (`launch.c`), so two scanned files may not
  have the same name. All patches of a package are one program (`retroarch
  patches`); so is PCSX4All, read from X7 Game's fork.
- `post-image.sh` makes the image on the PC. The first copy of a file that it
  puts there does not count as a second writer.
- Text in `( )` after a name is for people: the test skips it. Only
  `x7-sandbox.c (box copy)` means something: it writes that file in an app's
  box, where `/run` is a folder of its own, and never the real one.
- A path that ends in `/` stands for all that is in the folder. `<id>` stands
  for any text.
- The temporary names (`.tmp`, `.x7new`, `.new`, `.taken`, `.relay`) belong to
  the file's row.
- The *owner* is one of the writers. `unclear: ...` names the candidates;
  `outside: ...` is for files that no program here makes.
- `soon:` in front of a format: agreed, but not in the code yet.
- `check-paths.py --list` prints what the test sees in the code.

What the test cannot see: a file reached through a descriptor, standard input
or a program's argument; a path in a variable that two C files share, or that
a script's function prints; a file whose whole name comes from somewhere else;
in a script's path of two variables that each have two values (`$DATA` with and
without a card, say), two of the four mixes. Those writers and readers are in
the table by hand. Programs that get a path that way and do not name it are in
the *Format* text.

### Programs with more than one file

The tables have only the first name: what a part does, the program does. The
names of the files begin like the program's (without `x7-`). A script's parts
are sourced by it, and by nothing else. A C program's files are in one folder,
and only one has a `main()`. The Makefile makes the same programs of each, and
none has a header of its own (`appspage.c` has: it is a file others ask; what
only the parts share is in one header of theirs). A file that `FROZEN` or
`LIBRARIES` names is no part of another. The layer check
(`tests/arch/check-layers.py`) reads this table too: a frontend program's
parts are in one layer and share their lines of `layers.allow`.

<!-- parts:begin -->

| Program | Its files |
|---|---|
| `x7-hwmon.c` | `x7-hwmon.c`, `hwmon-*.c`, `hwmon.h` |
| `launch.c` | `launch.c`, `launch_int.h`, `launch_emu.c`, `launch_play.c`, `launch_fnhold.c`, `launch_apps.c` |
| `x7-launch` | `x7-launch`, `x7-launch-userapp.sh`, `x7-launch-port.sh`, `x7-launch-retroarch.sh` |

<!-- parts:end -->

### Libraries

Code that more than one program runs. In the tables the library is the writer
or the reader, and that means each program here. (x7emu.c is given its paths:
for those its callers are in the tables.) A library that names none of the
paths is not here: `x7-lock.sh`, `x7-apppid.sh` and `x7-uptime.sh` are under
"Other names used on both sides".

<!-- libraries:begin -->

| Library | Used by |
|---|---|
| `x7-bootpage` | S07x7kexec, rcS |
| `x7-data.sh` | S05x7data, S10x7folders, x7-datarepair, x7-usb-transfer |
| `x7-initrun` | rcK, rcL, rcS |
| `x7emu.c` | ingame.c, launch.c, x7-hwmon.c, x7-position.c |
| `x7pos.c` | positions.c, x7-position.c |

<!-- libraries:end -->

## The files

<!-- paths:begin -->

### The data card (X7DATA)

| Path | Owner | Writers | Readers | Format | If missing or broken |
|---|---|---|---|---|---|
| `/run/x7-usb-transfer` | x7-data.sh | x7-data.sh | x7-usb-transfer, x7-datarepair, x7-hwmon.c, x7files.c, usbxfer.c | The guard: the PC has X7DATA, or a start or stop is not finished. `<pid>` or `<pid> <exfat or fat32>`. x7-data.sh's mount refuses while it is there, except for a transfer that mounts back under its own guard (`mine`, and its pid is in it) | Missing: the card is ours. x7-data.sh's mount also asks the gadget's `lun.0/file`. Every reader but the owner only asks whether it is there |
| `/run/x7-usb-transfer.check` | x7-usb-transfer | x7-usb-transfer, usbxfer.c (removes an old one) | - | A mark, empty: a read-only check of X7DATA runs | Missing: the wait screen does not say that a check runs |
| `/run/x7-usb-transfer.lock/` | x7-usb-transfer | x7-usb-transfer | usbxfer.c | Lock folder (x7-lock.sh): `pid` | Missing: free. Owner dead or another program: taken over |
| `/run/x7-data.dirty` | x7-data.sh | x7-data.sh | x7-datarepair, S07x7kexec, main.c, storage.c, x7-browser.c | X7DATA needs a check: `exfat` or `fat32`, or empty when the type is not known. S05x7data also writes the type its probe printed for a card it cannot mount | Missing: nothing to repair. Empty: x7-datarepair goes by its own probe. Another type than the probe's: x7-datarepair leaves the card alone (exit 3) |
| `/run/x7-datarepair.lock/` | x7-data.sh | x7-data.sh | S90x7games | Lock folder (x7-lock.sh): `pid`. Held while a check runs, and while the card changes hands | Missing: free. The owner counts only when it lives and is one of the two programs. S90x7games waits 3 minutes at most, for x7-datarepair only |
| `/run/x7-data.state` | x7-data.sh | x7-data.sh, S05x7data (at power-on, and when x7-data.sh is missing) | x7-hwmon.c, x7-report, emptyhome.c, x7-usb-transfer | One sentence for people | Missing: the line is left out or says so |
| `/run/x7-usb-storage` | x7-usb-gadget | x7-usb-gadget | S20x7usb, usbxfer.c | The gadget is (or was becoming) a USB drive: the partition's device | Missing: the gadget says `off`, unless the drive is still set up in configfs |
| `/run/x7-usb-started` | usbxfer.c | usbxfer.c | - | A mark, `1`: the frontend has started once since power-on | Missing: this is the first start |

### The emulator session

| Path | Owner | Writers | Readers | Format | If missing or broken |
|---|---|---|---|---|---|
| `/run/x7-emu.cmd` | x7-launch | x7-launch (makes and removes it), ingame.c, launch.c, x7-hwmon.c, x7-position.c | - | FIFO, the emulator's standard input: it reads the lines without naming the file (RetroArch, PCSX4All, and x7-sandbox for a port). The four senders all open and write it with common/x7emu.c. See "The emulator's commands" | Missing, no FIFO, nobody reads it: nothing is sent. No sender makes it. A link or a plain file in its place: the same, `x7emu_open()` refuses it for all four |
| `/run/x7-emu.info` | unclear: retroarch patches, PCSX4All or x7-sandbox.c | retroarch patches, PCSX4All, x7-sandbox.c (for a libretro port: checked lines from the box), x7-launch (removes) | ingame.c, launch.c, x7-hwmon.c, x7-position.c, x7-remoted.c, rcL (that it is there) | Lines `emu=retroarch` or `emu=pcsx4all`, `state=<path with one %d>`, `cheats=<path>`, `last=<save or load> <slot> <ok or fail>`. x7-sandbox.c passes the first three only, never `last=`. `cheats=` is the game's cheat file: in RetroArch the core's folder comes first, then the game's system folder (the system is the first folder under `/share/roms/`, a plain name as x7-launch takes it); in each, `<game>.cht` is tried first, then `<game> (<ending>).cht` for the eight endings `GameShark`, `Action Replay`, `Game Genie`, `Game Buster`, `Code Breaker`, `CodeBreaker`, `Xploder`, `Pro Action Replay` in that order, exact names only; when there is no file it names the system folder's `<game>.cht` (the core's if the content has no system folder). PCSX4All names `cheats/<disc ID>.txt` when it exists, else the `.cht` file under `/share/cheats/psx/` with the same name rules, else `/share/cheats/psx/<game>.cht` | Missing: the game takes no state command yet (launch.c waits), and for x7-hwmon.c no game runs. No `state=`: no save states (the FN menu then has no Save and no Load). Who reads what is in it does so with x7emu.c: the first line of a key counts, one over 1022 bytes (without its line end) is skipped, and so is one with no value. ingame.c reads the file itself (launch.c asks ingame.c). x7-position.c reads one copy of it, but takes the last `last=` line, and saves nothing when the file is over 4095 bytes or has a NUL byte or a line over 1022 bytes. The frontend checks the `state=` and `cheats=` paths before use, x7-position.c does not |
| `/run/x7-emu.cheats` | unclear: retroarch patches, PCSX4All or x7-sandbox.c | retroarch patches, PCSX4All, x7-sandbox.c (for a libretro port), x7-launch (removes) | ingame.c | Lines `<index> TAB <0 or 1> TAB <text>` | Missing: no cheats. A bad line is skipped |
| `/run/x7-emu.core` | x7-launch | x7-launch | x7-position.c | The name of the emulator the game was started in, one line (`emu=` in x7-emu.info is only `retroarch` or `pcsx4all`). x7-position writes it beside the place it saves (`<key>.emu`). For a system's second emulator it takes the name from the `state=` path instead | Missing, or no name: a place saved in a system's first emulator gets no `.emu` file |
| `/run/x7-emu.app` | x7-launch | x7-launch, launch.c (removes it when the app has ended) | ingame.c, x7-hwmon.c | The app's id, one line | Missing: no app (a game or a port). x7-hwmon.c: a name it cannot use is not counted |
| `/run/x7-emu.port` | x7-launch | x7-launch, launch.c (removes it when the port has ended) | - | `id=<id>`, `type=native` or `type=libretro` (a script is `native`). launch.c asks only whether it is there | Missing after a port's launch: x7-launch refused it, and its exit code is the reason |
| `/run/x7-emu.log` | outside: nothing writes it | x7-launch (removes, with all `/run/x7-emu.*`) | x7-remoted.c, x7remote.py | The emulator's messages, by docs/REMOTE-PLAN.md. x7-launch sends them to last-game.log instead | Missing (always, today): x7-remoted answers `nolog` |
| `/run/x7-app.pid` | x7-launch | x7-launch, x7-sandbox.c (its child's pid, when the child leads the session), launch.c (removes it after a forced stop) | S90x7games, x7-bench, x7-hwmon.c | One pid | Not a number over 1: no app. The process must also be `x7-sandbox` or run from `/share/apps/`: x7-apppid.sh's rule for x7-launch and S90x7games, written out again in launch.c, x7-hwmon.c and x7-bench. Without x7-apppid.sh those two take any live process with that number for the app (S90x7games never itself, rcK or a repair) |
| `/run/x7-port.cfg` | x7-launch | x7-launch | x7-sandbox.c (box copy) | RetroArch config lines for a libretro port | Missing or over 64 KiB: x7-sandbox does not start the port |
| `/run/x7-profile.cfg` | x7-launch | x7-launch | - | RetroArch config lines (`--appendconfig`): the child's save folders, no menu | Cannot be written: the game does not start |
| `/run/x7-nested.cfg` | x7-launch | x7-launch | - | RetroArch config lines: the save folders of a game in a sub-folder | Cannot be written: the game does not start |
| `/run/x7-cores.cfg` | x7-launch | x7-launch | - | RetroArch config lines: the save folders of a system's second emulator (`saves/.cores/<emulator>/...`) | Cannot be written: the game does not start |
| `/run/x7-scale.cfg` | x7-launch | x7-launch | - | RetroArch config lines: how a small screen is scaled | Missing: whole-number scaling |
| `/run/x7-retroarch/` | x7-launch | x7-launch | - | `retroarch/retroarch.cfg`: the config when RetroArch starts itself again (XDG_CONFIG_HOME) | Not whole: XDG_CONFIG_HOME is not set |
| `/run/x7-accent.state` | theme.c | theme.c | x7-launch | `accent=<id>`, then `fill=`, `track=`, `text=` with six hex digits each | Missing, or one of the three is no colour: the emulators keep their own colours |
| `/run/x7-power-resume` | launch.c | launch.c | x7-hwmon.c | Three lines: folder, entry, `main` or `child`. There while a game may be saved by POWER | Missing or damaged: POWER saves no place |
| `/run/x7-power-off` | x7-hwmon.c | x7-hwmon.c | launch.c | A mark, empty: the console is switching off | Missing: a game that ends has ended by itself |

### In an app's box

`/run` in the box is a folder of its own. These two names never exist in the
real one.

| Path | Owner | Writers | Readers | Format | If missing or broken |
|---|---|---|---|---|---|
| `/run/x7-ra.cfg` | x7-sandbox.c | x7-sandbox.c | - | RetroArch's config for a libretro port, without its secrets | Cannot be made: the port does not start |
| `/run/x7-xdg/` | x7-sandbox.c | x7-sandbox.c | - | `retroarch/retroarch.cfg` for RetroArch's own restart | Cannot be made: the port does not start |
| `/tmp/x7-app.log` | x7-sandbox.c | x7-sandbox.c | - | What the app prints. x7-sandbox copies it into last-game.log | Cannot be made: the app does not start |

### Places to go back to

| Path | Owner | Writers | Readers | Format | If missing or broken |
|---|---|---|---|---|---|
| `/share/system/positions` | x7-position.c | x7-position.c | positions.c | The folder. `<key>`: 16 hex digits, FNV-1a 64 of profile, folder and entry with newlines between (`x7pos_key()`). The record, the mark and `boot-resume` are written and read by common/x7pos.c alone | Missing: no places |
| `/share/system/positions/<key>.pos` | x7pos.c | x7pos.c (x7-position saves it, both programs remove it) | positions.c | Four lines and no other: `profile=`, `folder=`, `entry=`, `saved=<seconds>`. Written after the state and the picture | Missing, or any line wrong or added: no place for that game. Removed before the mark and the picture: when it cannot be removed, those two stay as well, whichever program asked |
| `/share/system/positions/<key>.x7th` | x7-position.c | x7-position.c, x7pos.c (removes it with the place) | positions.c, switcher.c | `X7TH`, width and height (16 bit), RGB565 pixels, all little-endian | Missing: a place without a picture |
| `/share/system/positions/<key>.stale` | x7pos.c | x7pos.c (the frontend makes it; a save by x7-position and both programs' removals take it away) | - | `1`, or `second`. `1`: the place may be older than the game's own saves (it was loaded, or a start did not load it): it stays in the switcher and is not loaded by itself. `second`: no mark. A save in a system's second emulator leaves it, because the system before there were second emulators (v0.5.0-rc2) takes any file here for the mark, and must not load the first emulator's slot 99 for that place by itself | Missing: the place is fresh. Anything else with that name counts, a link too. The card cannot say: a load takes it for marked, a removal for not marked, so an old state is never loaded. Without a record it means nothing |
| `/share/system/positions/<key>.emu` | x7pos.c | x7pos.c (x7-position saves it, both programs remove it with the place) | - | `emu=<the emulator>`, `saved=<seconds>` and, when it replaces a record, `before=<seconds>`. It belongs to the record whose `saved=` is one of the two. Written before the record and through to the card | Missing, or of another record: the place is of the system's first emulator. Damaged: the place is loaded only when the system has one emulator, else the game starts without it and the place is kept |
| `/share/system/positions/boot-resume` | x7pos.c | x7pos.c (x7-position `save --boot` and the frontend make it, the frontend takes it, both remove it when it names the game) | - | `<key>` and a newline: the game the next start goes back to | Missing or no key: no game is started. Removed before it is used, so it is tried once |
| `/share/system/logs/switcher.log` | unclear: launch.c or x7-position.c | launch.c, x7-position.c | x7-bugreport | Log lines. Over 48 KiB either writer cuts it to 32 KiB | Every error is ignored |

### PIN, child mode and what the frontend keeps on the boot partition

| Path | Owner | Writers | Readers | Format | If missing or broken |
|---|---|---|---|---|---|
| `/boot/x7game/security` | security.c | security.c (in two programs: x7-frontend and x7-files) | x7-childmode, x7-remoted.c, x7-launch, x7-usb-shell, x7-usb-gadget, x7-usb-transfer (the last four by x7-childmode), x7-bugreport (only whether it is there) | `key=value` lines, under 1 MiB, no NUL, `has_end=` and `end=1` when whole: docs/SECURITY.md. The parser is written three times: security.c, x7-childmode, x7-remoted.c; tests/security/agree.sh compares them | Missing with no `security.tmp`: no PIN, no child mode. Broken: locked. x7-childmode and x7-remoted.c are stricter than security.c. /boot not mounted: security.c locks |
| `/boot/x7game/playtime` | security.c | security.c | x7-bugreport | `played_s=`, and `resume_folder=`, `resume_entry=`, `resume_state=` after a time's-up save | Missing: nothing played today |
| `/run/x7-boot.state` | S00x7boot | S00x7boot, S07x7kexec (when it cannot mount /boot again) | security.c | `ok` or `mount-failed` | Missing or anything but `ok`: /boot counts as not mounted, so the console is locked |
| `/boot/x7game/apps` | appperm.c | appperm.c | apps.c, appspage.c | The folder of the grants | Missing: no app has a grant |
| `/boot/x7game/apps/<id>.perms` | appperm.c | appperm.c, apps.c (removes), appspage.c (removes) | x7-launch | `key=value` lines: `app=` (whose grants), `root=`, `storage.<area>=` and more: docs/APP-PLATFORM.md | Missing: no grants. A link, or unreadable: x7-launch refuses the app, and appperm.c changes nothing. `app=` of another app: no grants, and appperm.c removes the file |
| `/boot/x7game/theme` | theme.c | theme.c | x7-launch, x7-bugreport | `dark` or `light`: a copy of the setting for before X7DATA is mounted | Anything but `dark`: light |
| `/boot/x7game/accent` | theme.c | theme.c | - | The accent's id, a copy of the setting | Unknown: the purple |
| `/boot/x7game/language` | i18n.c | i18n.c | x7-launch, x7-bugreport | The language's id, a copy of the setting | Unknown: English |
| `/boot/x7game/devopts` | devopts.c | devopts.c, S00x7boot (once, to switch the USB shell off) | x7-devopts, x7-remoted.c, x7-report (its heading), x7-bugreport | `usb_shell=on or off`, `boot_console=on or off`, `usb_connect=ask, files, debug or charge` (a copy of the setting) | Missing: both off. An unknown `usb_connect` counts as `charge`, so the shell stays off |
| `/boot/x7game/usb-shell-off` | main.c | main.c | - | `off`: the shell was closed once for a card that had a PIN | Missing: done at the next start with a PIN |
| `/boot/x7game/usb-shell-checked` | S00x7boot | S00x7boot, post-image.sh | - | `checked`. The image has it too | Missing: S00x7boot looks once whether an old update switched the shell on |
| `/boot/x7game/usb-shell-default` | S00x7boot | S00x7boot, post-image.sh | - | `off`. Read by 0.4.0-rc1 to 0.5.0-rc2, after going back to one. The image has it too | Missing: written again |

### Settings on X7DATA

| Path | Owner | Writers | Readers | Format | If missing or broken |
|---|---|---|---|---|---|
| `/share/system` | outside: x7-data.sh makes it from data-folders.txt | - | S05x7data, storscan.c | The folder | Missing: X7DATA is away, and no settings are written |
| `/share/system/x7-settings.cfg` | sysconf.c | sysconf.c | x7ui_core.c (through sysconf.c), x7-launch, x7-bugreport | `key=value` lines, 1 MiB at most. x7-launch has a parser of its own for `theme` and `language` | Missing: the defaults (theme and language: the copies on /boot). Not read whole: the defaults, and nothing is written over it |
| `/share/system/frontend-games.cfg` | settings.c | settings.c | x7-bugreport | The games' settings, a line for each | Missing: the defaults. Not read whole: nothing is written over it |
| `/share/system/frontend.state` | launch.c | launch.c | x7-bugreport | `system=`, `game=`, and `key=` for a game in a folder: the last game started | Missing: Home starts at its first system |
| `/share/system/x7-games.cache` | gamecount.c | gamecount.c | - | The game counts Home shows at a start before the card is looked at: `x7-games 2 <hide non-games> <hide unscraped>`, a line for each system (its folder, the games it shows, its files, a sum of their names, its gamelist's size and date, how many favorites it has; Ports last), then that many `fav <entry key><TAB><shown name>` lines after it, then `end`. A date of `-1` means the favorites of that folder were not known where that count was made, so the next look reads it again. At most 2048 favorites. Not read or written in child mode and in a safe start | Missing, cut short, another version, other Hide switches or other systems, a favorite line missing or malformed: the games are counted before Home shows, and the file is written again |
| `/run/x7-games.new` | gamecount.c | gamecount.c | - | The same text, for the running menu: the background process writes it when it found something new on the card, and the menu takes all counts and favorites from it on Home, then removes it. A full card does not matter | Missing or not whole: the menu shows the new counts, and the favorites it had |
| `/share/roms/<system>/gamelist.xml` | gamelist.c | gamelist.c (rename, delete, Add/Remove from favorites; every other byte kept; through a temp file and rename) | games.c (its size and date, for the cache) | EmulationStation's gamelist, the file EmulationStation and the scraper app on a PC also read and write: `<game>` elements with `<path>` and `<name>` (one without a name is no entry, only its favorite mark counts), and optionally `<desc>`, `<rating>`, `<releasedate>`, `<genre>`, `<players>`, `<developer>`, `<publisher>`, `<hidden>` and `<favorite>` (`true` in any case, `yes` or `1` is on). Favorites are `<favorite>true</favorite>` inside a `<game>`, as EmulationStation writes them: a game with more than one entry (its file, its folder) is a favorite when one of them is marked, and taking it out clears them all, in one write; `</game >` and `</game` + line end + `>` are valid closing tags. A 0-byte or whitespace-only file is no list yet; `<gameList/>` is a good empty list. A NUL byte, other text without `<gameList>`, or an unclosed comment ending before it is damaged and left alone; more than 65536 elements in a write, or a file that would grow past 16 MB: too big to edit | Missing or no list yet: the file names show and there are no favorites; a new one is written on the first rename or favorite switch. A damaged file is never touched and the panel says so |
| `/share/system/x7-storage.cache` | storscan.c | storscan.c | - | The Storage page's numbers, with a version | Missing or another version: counted again |
| `/share/system/logs` | x7-launch | x7-launch, launch.c (makes it for switcher.log), x7-position.c (the same) | x7-bugreport | The folder | Missing: the writers make it |
| `/share/system/logs/last-game.log` | x7-launch | x7-launch (and what it starts, as standard error) | x7-bugreport, launch.c (names it in messages), x7-browser.c (names it in messages) | Text: how the last game or app went | Missing: the bug report says so |
| `/share/system/retroarch/` | x7-launch | x7-launch | retroarch-fixed.cfg (tells RetroArch the folders), x7-bench, x7-bugreport, x7-sandbox.c | RetroArch's settings, logs and remaps. RetroArch writes them too: it gets the paths from x7-launch. `defaults.version` says which defaults were merged | Missing or cut short: x7-launch puts the image's defaults in. For a port with the user's settings: it does not start |
| `/share/system/retroarch/cache` | x7-launch | x7-launch (makes it), storscan.c (empties it) | retroarch-fixed.cfg | RetroArch's unpacked files | Missing: made again |
| `/share/system/retroarch/logs` | x7-launch | x7-launch (makes it), storscan.c (empties it) | retroarch-fixed.cfg, x7-bugreport | RetroArch's logs | Missing: made again |
| `/share/system/pcsx4all/` | PCSX4All | PCSX4All | x7-bugreport, x7pcsx-bench | `pcsx4all.cfg`, `cheats/` (`<disc ID>.txt`: a `#` line names a cheat, code lines are 8 hex digits, a space, 4 hex digits; a UTF-8 byte order mark is skipped; when missing, `/share/cheats/psx/<game>.cht` is read, with `cheats`, `cheatN_desc`, `cheatN_code`, `cheatN_enable` and never written), `patches/`: PCSX4All's own formats | Missing: its defaults. A cheat file that cannot be read or does not fit in memory: no cheats, the game starts |

### Screen, battery and standby (x7-hwmon)

| Path | Owner | Writers | Readers | Format | If missing or broken |
|---|---|---|---|---|---|
| `/run/x7-display.req` | display.c | display.c, x7-hwmon.c (takes it: renamed, then removed) | x7-sandbox.c (box copy, the app's own request) | `key=value` lines: `active=1`, `brightness=`, `volume=`, `standby=` and the timers | Missing: nothing is asked. A bad line is skipped |
| `/run/x7-display.req.app` | x7-sandbox.c | x7-sandbox.c, x7-hwmon.c (takes it), x7-launch (removes only a `.tmp` left behind) | - | `brightness=<10 to 255>`, `active=1`: what an app in its box may ask | Missing: nothing is asked. Any other key is skipped |
| `/run/x7-display.state` | x7-hwmon.c | x7-hwmon.c | display.c, sfx.c | `key=value` lines: `brightness=`, the timers, `dimmed=`, `standby=`, `volume=`, `dim_visible=` | Missing: the value is not known, the sliders wait |
| `/run/x7-overlay.state` | x7-hwmon.c | x7-hwmon.c | overlay.c, x7-sandbox.c (box copy) | `seq=<counter>`, `kind=volume or brightness`, `percent=` | Missing: no pill |
| `/run/x7-battery.state` | x7-hwmon.c | x7-hwmon.c | battery.c, batlog.c, x7-browser.c, x7-remoted.c, x7-bench, x7pcsx.py | `key=value` lines: `percent=`, `charging=` (power arrives and `percent` is under 100), `charger=` (a cable is in), `minutes_left=`, `cycles=`, `warn_seq=` and more | Missing: battery.c asks the driver. x7-browser.c: not too low |
| `/run/x7-battery.log` | x7-hwmon.c | x7-hwmon.c | batlog.c | `interval=`, `span=`, `end=`, then `seg=` lines of samples | Missing: an empty graph |
| `/run/x7-battery.apps` | x7-hwmon.c | x7-hwmon.c | batlog.c | One line for each app and its share | Missing: no list |
| `/run/x7-battlog` | x7-hwmon.c | x7-hwmon.c | - | The battery log, for x7-hwmon's own restart | Missing or damaged: `/boot/x7game/battlog` |
| `/run/x7-standby.paused` | x7-hwmon.c | x7-hwmon.c | - | `volume=`, `pid=<pid> <group> <name>`: what standby stopped, for x7-hwmon's own restart | Missing: no standby to end. A bad line costs only itself |
| `/run/x7-events.log` | x7-hwmon.c | x7-hwmon.c | x7-console, x7-browser.c, x7-report, x7-bugreport | Text, cut in place when it is full | Missing: no events shown |
| `/boot/x7game/battery` | x7-hwmon.c | x7-hwmon.c | - | `cycles_pct10=`, `full_at=`, `on_since_full_s=` | A bad line leaves its value as it was |
| `/boot/x7game/battlog` | x7-hwmon.c | x7-hwmon.c | - | As `/run/x7-battlog`, for the next power-on | Missing: the log starts empty |
| `/boot/x7game/brightness` | x7-hwmon.c | x7-hwmon.c | x7-bugreport | A number, 10 to 255 | Missing: the bootloader's level |
| `/boot/x7game/display` | x7-hwmon.c | x7-hwmon.c | - | `dim_after_s=`, `off_after_s=`, `off_after_standby_s=`, `use_standby=`, `low_warn_pct=` | Missing: the defaults |

### Start-up, sound and memory

| Path | Owner | Writers | Readers | Format | If missing or broken |
|---|---|---|---|---|---|
| `/run/x7game.conf` | S00x7boot | S00x7boot | S01x7power, S05x7data, S30x7audio, S32x7display, S41x7zram, x7-update, fb.c, x7-hwmon.c | `key=value` lines: `/etc/x7game.conf`, then the card's x7game.cfg. The last line of a key wins. The five start scripts run it as shell, the others parse it | Missing: each reader's defaults |
| `/boot/x7game/x7game.cfg` | audiomono.c | audiomono.c (one key; the user edits it on a PC), post-image.sh | S00x7boot, x7-bugreport | `key=value` lines with `#` comments. The image brings it | Missing: the defaults. S00x7boot skips a bad line and logs it |
| `/boot/x7game/clock` | unclear: x7-clock or sysclock.c | x7-clock, sysclock.c | S00x7boot, x7-bugreport | One line, `YYYY-MM-DD HH:MM:SS` | Missing or another form: the clock stays in 1970 |
| `/run/x7-boot-fat.state` | S00x7boot | S00x7boot | x7-update | `clean`, `checked` or `unchecked` | Missing: counts as good. `unchecked`: x7-update writes no kernel |
| `/run/x7-boot-battery` | S01x7power | S01x7power | x7-bootpage | The battery's level at power-on, a number | Missing: the start page asks the driver, or leaves the line out |
| `/run/x7-bootpage` | x7-bootpage | x7-bootpage, x7-say (empties it) | - | `1` while the start page is on the screen, else empty | Missing or empty: nothing is drawn or cleared |
| `/run/x7-boot-console.log` | x7-initrun | x7-initrun, x7-say (adds lines) | x7-report, x7-bugreport | Text: what the start and stop scripts printed | Cannot be written: the scripts run without a log |
| `/run/x7-boot-console.on` | S00x7boot | S00x7boot | rcS | A mark: `boot_console` was on when the console started | Missing: the start page, and no script text on the screen |
| `/run/x7-menu-up` | main.c | main.c | rcL, x7-hwmon.c, x7-report | The uptime in seconds (`3.21`) of the menu's first picture, or, with a word behind it (`3.21 game`), of the game that goes on without it. Written once a start; the word goes with the menu's first picture after that game. With `game`, rcL leaves the CPU to the game until `/run/x7-emu.info` is there | Missing: rcL waits 15 s at most, x7-hwmon says after a minute that there was no menu |
| `/run/x7-late.pid` | rcL | rcL | rcK | rcL's pid, which leads a group of its own: rcK ends it. Gone when rcL is through | Missing or no pid: there is nothing to end |
| `/run/x7-late.done` | rcL | rcL | x7-after | A mark: the second half of the start is through, but for the report | Missing: x7-after waits, 40 s at most |
| `/run/x7-stopping` | rcK | rcK | rcL | A mark: the console is being switched off. rcK makes it before it looks for rcL's pid, rcL looks for it after it wrote the pid and before each script | Missing: the start goes on |
| `/run/x7-kexec.state` | S07x7kexec | S07x7kexec | - | One word, why the other OS was not started: docs/OTHER-OS.md | Missing: there is no other OS. No program reads it |
| `/run/x7-ram.state` | S40x7ram | S40x7ram | S41x7zram, x7-launch, launch.c | `none`, `pending`, `released` or `refused` | Missing: as `pending` while the driver is there (`/sys/bus/platform/devices/*avp-free-ram`: S40x7ram has not come to it yet), else nobody waits. S41x7zram, which runs after S40x7ram, then takes the small swap |
| `/run/x7-hwscale` | S32x7display | S32x7display | retroarch patches, PCSX4All, x7-bench | A mark, empty: the display hardware may scale | Missing: the emulators scale by themselves |
| `/run/x7-asound.conf` | S30x7audio | S30x7audio, audiomono.c | asound.conf (loads it), x7-sandbox.c (box copy) | ALSA config, one of two texts, mono or stereo. The texts are in both writers | Missing: mono |
| `/run/x7-audio.mode` | S30x7audio | S30x7audio, audiomono.c | x7-soundtest | `mono` or `stereo` | Missing: mono |
| `/run/x7-padd.log` | x7-padd-log | x7-padd-log (and x7-padd, as standard error) | x7-report, x7-bugreport | Text, cut at each start of x7-padd | Missing: left out |
| `/run/x7-fe-start.count` | x7-fe-start | x7-fe-start, safestart.c (removes it, or starts its time again) | - | `<starts> <uptime in s>`: starts close together that did not end on purpose | Missing or no such numbers: this is start 1 |
| `/run/x7-frontend.log` | x7-fe-start | x7-fe-start, safestart.c (cuts it, by the name in X7FE_LOG) | x7-bugreport | The frontend's standard error | Missing: the frontend runs without a log |
| `/run/x7-frontend-crash.log` | x7-fe-start | x7-fe-start | x7-bugreport | Text: the end of the log of each start that died | Missing: nothing crashed |
| `/run/x7-frontend.pid` | main.c | main.c | x7-bench, x7pcsx-bench | The frontend's pid | Missing, or not `/usr/bin/x7-frontend`: the benchmark does not pause it |
| `/run` | outside: fstab mounts it | - | fstab, fileops.c, standby.c, x7-bugreport, x7-sandbox.c (box copy) | The folder: 4 MiB of RAM | standby.c without a watch on it: a plain wait |

### The USB cable and the PC

| Path | Owner | Writers | Readers | Format | If missing or broken |
|---|---|---|---|---|---|
| `/run/x7-usb-charge` | x7-usb-transfer | x7-usb-transfer, x7-devopts (removes), x7-remoted.c (removes) | usbxfer.c | A mark, empty: this cable only charges | Missing: the shell follows `usb_shell` |
| `/run/x7-usb-charge.away` | unclear: x7-devopts or x7-remoted.c | x7-devopts, x7-remoted.c, x7-usb-transfer (removes) | - | Uptime in 1/100 s of the first look that found the cable out | Missing or no number: this look is the first |
| `/run/x7-usb-bound` | x7-usb-gadget | x7-usb-gadget | x7-devopts, x7-usb-transfer, x7-remoted.c | Uptime in 1/100 s when the gadget was bound | Missing or no number: not bound for 3 s, so the cable is not called out |
| `/run/x7-usb-net.state` | x7-usb-gadget | x7-usb-gadget | - | The network function: `ncm`, `rndis`, `ecm`, `none`, or `none (<which> refused)` | No program reads it |
| `/run/x7-usb-net.failed` | x7-usb-gadget | x7-usb-gadget | - | The function that was refused, so that it is not tried again | Missing: tried |
| `/run/x7-usb-net.lock/` | x7-usb-gadget | x7-usb-gadget | - | Lock folder: `pid`. A protocol of its own, not x7-lock.sh's | Missing: free |
| `/run/x7-usb-net.lock.old.<pid>` | x7-usb-gadget | x7-usb-gadget | - | A dead owner's lock, moved away | - |
| `/boot/x7game/usb-net` | outside: the user, on a PC | - | x7-usb-gadget | One word: `ncm`, `rndis`, `ecm` or `off` | Missing or unknown: `ncm` |
| `/run/x7-usb-shell.state` | x7-usb-shell | x7-usb-shell | x7-hwmon.c, x7-report | One sentence for people | Missing: left out |
| `/run/x7-usb-shell.pid` | x7-usb-shell | x7-usb-shell | - | The shell's pid | Not a number, or not the shell: nothing is signalled |
| `/run/x7-remote.state` | x7-remoted.c | x7-remoted.c | frame.c | `off`, `listening` or `connected` | Anything but `connected`: no dot on the screen |
| `/run/x7-bench.lock/` | x7-bench | x7-bench, x7pcsx-bench | x7-remoted.c | Lock folder: `pid`. Both have their own copy of the protocol | Missing: free. x7-remoted.c: no pid to read counts as held, a dead one as free |
| `/run/x7-bench.lock.old.<pid>` | x7-bench | x7-bench | - | A dead owner's lock, moved away | - |

### Updates, logs and reports

| Path | Owner | Writers | Readers | Format | If missing or broken |
|---|---|---|---|---|---|
| `/run/x7-update.lock/` | x7-update | x7-update | - | Lock folder (x7-lock.sh): `pid` | Missing: free |
| `/run/x7-update.pending` | x7-update | x7-update | - | There: the boot files changed, a restart is due. `rollback` while one runs | Missing: an install may run |
| `/boot/x7game/previous/` | x7-update | x7-update | - | The system before: its boot files, `VERSION.txt`, and `slot` (`slot=A or B`, `version=`), written last | No `slot`: no going back |
| `/boot/x7game/update-installed` | x7-update | x7-update | - | SHA-256 of the installed file's checksum list | Missing: the version is compared |
| `/boot/x7game/update-tries` | x7-update | x7-update | - | `sum=`, `tries=` | Missing: no tries |
| `/boot/x7game/*.x7new` | x7-update | x7-update | - | Temporary files left behind: an install removes them all | - |
| `/boot/x7game/README.txt` | x7-update | x7-update, post-image.sh | - | Text for the user. The image brings it | - |
| `/boot/x7game/VERSION.txt` | x7-update | x7-update, post-image.sh | - | Text for the user. The image brings it | - |
| `/boot/x7game` | post-image.sh | post-image.sh | S07x7kexec, x7-bugreport | The folder | Missing: x7-bugreport stops |
| `/boot/x7game/kexec-skip-once` | S07x7kexec | S07x7kexec | - | A mark: the last hand-over to the other OS came back | Missing: the other OS may start |
| `/boot/x7game/reports-scrubbed` | S99x7done | S99x7done | - | `scrubbed`: no old bug report holds button presses. Written only when every one is clean | Missing: S99x7done goes through them again, at every start |
| `/boot/x7game/logs` | S00x7boot | S00x7boot, x7-bugreport (makes it), post-image.sh | S07x7kexec, S99x7done | The folder. The image brings it | Missing: no logs |
| `/boot/x7game/logs/.keep` | post-image.sh | post-image.sh | - | Empty: the copy into the image needs a file in the folder | - |
| `/boot/x7game/logs/boot.log` | S99x7done | S99x7done | x7-bugreport | x7-report's text | Missing: the report says so |
| `/boot/x7game/logs/boot-previous.log` | S99x7done | S99x7done | x7-bugreport | The boot.log before | Missing: the report says so |
| `/boot/x7game/logs/last-session.log` | S00x7boot | S00x7boot | x7-bugreport | x7-report's text, written at power-off. At the next start S20x7usb lets S00x7boot take the button presses an older system logged out of it (`scrub`), before the USB port opens | Missing: the report says so |
| `/boot/x7game/logs/power.log` | S01x7power | S01x7power | - | Text, never cut: starts that were refused for the battery | - |
| `/boot/x7game/logs/kexec.log` | S07x7kexec | S07x7kexec | - | Text | - |
| `/boot/x7game/logs/kexec-previous.log` | S07x7kexec | S07x7kexec | - | The kexec.log before | - |
| `/boot/x7game/logs/update.log` | x7-update | x7-update | - | Text | - |
| `/boot/x7game/logs/update.log.old` | x7-update | x7-update | - | The update.log before, moved at 64 KiB | - |
| `/boot/x7game/logs/bugreport-<date>` | x7-bugreport | x7-bugreport, S99x7done (puts a clean copy in the place of an old one) | - | A bug report, `.txt`. The newest ten are kept | - |
| `/boot/x7game/logs/.bugreport<pid>` | x7-bugreport | x7-bugreport | - | A report being written | - |
| `/boot/x7game/logs/.scrub` | S99x7done | S99x7done | - | The clean copy of an old report, before it takes the report's place | - |
| `/run/x7-old-reports` | S99x7done | S99x7done | x7-bugreport | Text, a line for each old bug report that could not be cleaned: it still holds button presses. x7-bugreport prints it with all of `/run/x7-*`; boot.log ends with the same lines | Missing: none does, or S99x7done is not that far yet |
| `/run/x7-*` | outside: each file has its owner | - | x7-bugreport | Every plain file is printed, 4000 bytes of it; `.cmd` is left out | - |

### Scratch files in `/tmp`

| Path | Owner | Writers | Readers | Format | If missing or broken |
|---|---|---|---|---|---|
| `/tmp/x7-system/` | x7-launch | x7-launch | x7-bugreport, ingame.c, launch.c, x7emu.c (the last three: a state may be there) | Stands in for `/share/system` and the saves when X7DATA is not mounted | Missing: X7DATA was mounted |
| `/tmp/x7-disks/` | x7-launch | x7-launch (removes what a killed game left) | - | The disks of the `.zip` that is played, up to 20. The Amiga and the Atari ST emulator unpack them there and remove them when the game ends | No room for all: the last disks are left out. No disk can be unpacked: the game does not start |
| `/tmp/x7-old-report` | S99x7done | S99x7done | - | The clean copy of an old bug report, to compare it with; removed after each | Cannot be made: the report stays as it is and is named in `/run/x7-old-reports` |
| `/tmp/x7-last-session` | S00x7boot | S00x7boot | - | The clean copy of last-session.log | - |
| `/tmp/x7-boot-fsck.log` | S00x7boot | S00x7boot | - | What fsck.fat printed | - |
| `/tmp/x7-kexec.out` | S07x7kexec | S07x7kexec | - | What kexec printed | - |
| `/tmp/x7-dtb-magic` | S07x7kexec | S07x7kexec | - | The first bytes of the other OS's device tree | - |
| `/tmp/x7update.<any>/` | x7-update | x7-update | - | An update file's lists, unpacked | - |
| `/tmp/x7-bench/` | x7-bench | x7-bench | - | Files sent from the PC, when there is no `/share/bench` | - |
| `/tmp/x7-bench.<any>` | x7-bench | x7-bench | - | A benchmark's scratch folder | - |
| `/tmp/x7pb.<any>` | x7pcsx-bench | x7pcsx-bench | - | A benchmark's scratch folder | - |
| `/tmp/x7-gte-stats.txt` | PCSX4All | PCSX4All | - | The counts of the GTE's self-test, a line for each run. Only a build with `X7_GTE_SELFTEST` writes it, which the image's is not | Cannot be made: the counts are only in what the emulator prints |
| `/tmp/x7shot.raw` | x7shot.py | x7shot.py (its commands on the console) | - | A screen shot on its way to the PC | - |

<!-- paths:end -->

## Exceptions: more than one writer

This list may only get shorter, and no line of it may get another writer:
`FROZEN` in `tests/arch/check-paths.py` has the same paths with their writers.
When a row has one writer again, take its line out of both. "stays" means that
more than one writer is the design; "open", that one would do, and that nothing
is planned for it (the refactor that brought this page is over).

<!-- exceptions:begin -->

| Path | Why there is more than one | Stays or open |
|---|---|---|
| `/run/x7-usb-transfer.check` | The frontend removes a mark that a killed run may have left, before it starts a new one | open: the card's one owner did not take it. x7-usb-transfer removes an old mark too, once it has its lock |
| `/run/x7-data.state` | x7-data.sh writes it with its mount and its `say`. S05x7data writes it itself too: during the first format and after its own mount at power-on, and when x7-data.sh is missing | stays: without x7-data.sh nobody else is there to tell the user why there is no card. (The lines at power-on could go through x7-data.sh) |
| `/run/x7-emu.cmd` | x7-launch makes the FIFO; four programs send lines, all with x7emu.c's sender | stays: how a line is sent is in one place now (x7emu.c, and never through a link), but each of the four has commands of its own |
| `/run/x7-emu.info` | Each emulator describes itself, x7-sandbox passes on what a boxed one says, x7-launch clears it before a start | stays: how it is read is in one place now (x7emu.c), but only the emulator that runs can say what it runs |
| `/run/x7-emu.cheats` | Each emulator lists its own cheats, x7-sandbox passes on a boxed one's list, x7-launch clears it before a start | stays: as x7-emu.info |
| `/run/x7-emu.app` | x7-launch becomes the app, so only the frontend is there to remove it at the end | open: the emulator's one client (x7emu.c) did not take it |
| `/run/x7-emu.port` | x7-launch becomes the port, so only the frontend is there to remove it at the end | open: as x7-emu.app |
| `/run/x7-app.pid` | x7-sandbox corrects the pid when its child leads the session; the frontend removes the file after a forced stop | open: x7-apppid.sh is the rule for reading it, not for who writes it |
| `/share/system/positions/<key>.x7th` | x7-position makes the picture (and removes it when the record cannot be written and there is no older one), the library removes it with the place | open: the picture is x7-position's alone, its name and its removal are the library's |
| `/share/system/logs/switcher.log` | Both sides of the switcher log into one file, so that the lines are in order | open: the positions library did not take the log |
| `/share/system/logs` | Each program that logs there makes the folder when it is missing | stays |
| `/run/x7-boot.state` | S07x7kexec unmounts /boot, and must say so when it cannot mount it again | stays |
| `/boot/x7game/apps/<id>.perms` | Two pages uninstall an app, and each removes its grants itself | open: the file is appperm.c's, which offers them no function to remove it |
| `/boot/x7game/devopts` | S00x7boot switches the USB shell off once on cards where an old update had switched it on | stays while those updates are in use |
| `/share/system/retroarch/cache` | Storage > Clear cache empties the folder x7-launch makes | stays |
| `/share/system/retroarch/logs` | Storage > Clear cache empties the folder x7-launch makes | stays |
| `/run/x7-display.req` | A request: the reader takes it away, which is the answer that it was read | stays |
| `/run/x7-display.req.app` | A request, as x7-display.req; x7-launch clears a temporary file of a box that died | stays |
| `/boot/x7game/clock` | x7-clock saves the time at power-off, the frontend when the user sets it | open |
| `/run/x7-bootpage` | x7-say takes the screen from the start page by emptying its mark | stays |
| `/run/x7-boot-console.log` | x7-say adds its messages to the log that x7-initrun starts | stays |
| `/run/x7-asound.conf` | S30x7audio writes it at the start, the frontend when the setting changes | open |
| `/run/x7-audio.mode` | As x7-asound.conf | open |
| `/run/x7-frontend.log` | x7-fe-start starts the log, and only the frontend runs long enough to cut it | stays |
| `/run/x7-fe-start.count` | x7-fe-start counts, and the frontend says that it left on purpose by removing the count | stays |
| `/run/x7-usb-charge` | x7-devopts and x7-remoted end "Charge only" themselves when they find the cable out | open: they share the uptime (x7-uptime.sh), not the rule |
| `/run/x7-usb-charge.away` | The rule for "the cable is out" is written in both of them | open: as x7-usb-charge |
| `/run/x7-bench.lock` | Two benchmark scripts take one lock; x7pcsx-bench is not in the image | stays |
| `/boot/x7game/logs` | x7-bugreport makes the folder when it is missing | stays |
| `/boot/x7game/logs/bugreport-<date>` | S99x7done takes the button presses out of reports an older system wrote | stays while those reports are about |

<!-- exceptions:end -->

## What is agreed without a file

No test reads this part of the page.

### The emulator's commands

Lines in `/run/x7-emu.cmd`, each ended by a newline and written in one piece
(`x7emu_write()`: all of them or none).

| Line | Sent by | Meaning |
|---|---|---|
| `SAVE_STATE_SLOT <n>`, `LOAD_STATE_SLOT <n>` | launch.c, ingame.c; x7-position.c saves only | Only after `/run/x7-emu.info` is there: a load before that hangs PCSX4All in its BIOS |
| `CHEAT_SET <index> <0 or 1>` | ingame.c | The index is the one in x7-emu.cheats |
| `MENU_TOGGLE`, `RESET` | ingame.c | The emulator's own menu; the game's reset |
| `X7_OSD <kind> <n>` | x7-hwmon.c (`volume`, `brightness`, `battery`), launch.c (the play time) | Drawn over the game |

State slots: 0 to 9 are the menu's, 10 the time's-up save
(`X7EMU_LIMIT_SLOT`), 99 the switcher's (`X7EMU_POS_SLOT`), both in
common/x7emu.h.

### Exit codes

| Program | Codes |
|---|---|
| x7-launch | 2 usage, 3 cannot start (also when one of its own files is missing or cut short: last-game.log names it), 4 a game or app runs, 5 no core for the arcade set, 6 child mode, 7 invalid port, 8 a port's files are missing, 125 the box could not be made, 126 the program could not be run; else the game's own. Read in launch.c |
| x7-usb-transfer | See the top of the script. Read in usbxfer.c |
| x7-datarepair | 0 no problems, 1 repaired, 2 problems left, 3 could not run |
| x7-position | 0 saved, 1 no game or not saved, 2 usage |
| x7-childmode | 0 child mode, 1 not; anything else counts as child mode. `--port <id>`: 0 the port may start, and only 0 |
| x7-update | 1 this file cannot be installed, 3 try again later |

### Other names used on both sides

| What | Set by | Used by |
|---|---|---|
| `X7_SAVE_PROFILE`, `X7_EXTERNAL_MENU` | launch.c | x7-launch; PCSX4All |
| `X7_OSD_FILL`, `X7_OSD_TRACK`, `X7_OSD_TEXT`, `PCSX4ALL_SAVE_DIR`, `XDG_CONFIG_HOME` | x7-launch | RetroArch, PCSX4All |
| `X7FE_SAFE`, `X7FE_LOG` | x7-fe-start | The frontend |
| The lock folder's protocol | x7-lock.sh | x7-update, x7-datarepair, x7-usb-transfer, S90x7games. Copies of their own: x7-bench, x7pcsx-bench, x7-usb-gadget |
| Which process is the running app (`/run/x7-app.pid`) | x7-apppid.sh | x7-launch, S90x7games. Copies of their own: launch.c, x7-hwmon.c, x7-bench |
| The uptime in 1/100 s | x7-uptime.sh | x7-usb-gadget, x7-devopts, x7-usb-transfer. A copy of its own: x7-remoted.c |
| The language ids | tools/i18n/gen.py | x7-launch and x7-sandbox.c have a copy |
| The drive's `lun.0/file` in configfs | x7-usb-gadget | x7-data.sh |

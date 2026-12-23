# Ports: the TreeFrogUI ports collection on X7 Game (plan)

The owner's decision (2026-12-11): X7 Game runs the ports of
[TreeFrogUI_PortsCollection](https://github.com/tzubertowski/TreeFrogUI_PortsCollection),
both its libretro ports and its native (SDL) ports, shown as a **Ports**
system on the Games page. Nothing of the collection is bundled: users
download its release archives and extract them to X7DATA.

## What the collection is (checked on release `ports-43`)

- 37 ports. Every binary is a little-endian MIPS32r2 o32 ELF, hard float
  (FP32 or FPXX), linked against glibc 2.17 or older: compatible with X7
  Game's glibc and FP mode (FPXX).
- **17 libretro ports** (`*_libretro.so`): need only libc, libm, libdl,
  libpthread, librt, libstdc++ and libgcc_s, which X7 Game ships. TreeFrogUI
  starts them with its `picoarch`; X7 Game starts them with its RetroArch.
- **20 native ports** (`*.mipsel`, `devilutionx`, ...): most need SDL 1.2
  (+ SDL_ttf, SDL_image) or SDL2 (+ SDL2_image), some libpng16, zlib,
  FreeType; a few need no extra library (how they draw is unknown: test).
- Layout after extracting an archive to the X7DATA root:
  `roms/ports/<id>/` with `config.json`, `boxart.png`, the binary or core,
  its assets, `run.sh`, and (game-data ports) `.requires_game_data`;
  `roms/ports/<Name>.sh` launchers; `frogui/port-help/<id>.png`.

## `config.json` (schema_version 1)

`id`, `name`, `launcher`, `launch.type` (`native` | `libretro`),
`launch.binary`, `launch.content` (optional), `launch.args` (optional,
native), `required_file_sets` (list of alternative lists of relative
paths), `setup_guide`, `setup_guide_url`.

## Rules for X7 Game

1. **A port with a `config.json` never runs its `run.sh` or `<Name>.sh`.**
   They call TreeFrogUI's own paths (`/mnt/sdcard/cubegm/...`). X7 Game reads
   `config.json` and starts the binary itself; those `.sh` files and
   `frogui/` are ignored. **A launcher script without a `config.json`** (a
   `roms/ports/<Name>.sh` that no `config.json` names as its `launcher`: the
   PICO-8 port is one) is a port of its own, of type `script`, and runs in
   the box with a TreeFrogUI-like environment: "Launcher scripts" below.
2. **Downloaded code never runs as root.** A port's core or binary comes
   from the card: it runs inside `x7-sandbox` (uid 1000, as user apps do),
   for libretro ports RetroArch included (it loads the core). Its write
   access is its own port folder and a per-port save folder; nothing else on
   X7DATA, and nothing of the system. Child mode's rules apply (the Ports
   system can be blocked like any system, and per port like games).
3. **Strict parsing.** `config.json` is untrusted: bounded size, `id` must
   match its folder and `[a-z0-9._-]{1,32}`, paths must stay inside the port
   folder (no `..`, no absolute paths, no links out), the binary must be a
   MIPS32 LE ELF. A port that fails is listed greyed with the reason.
4. **Missing game files:** a port whose `required_file_sets` has no
   complete set on the card shows "Needs game files" with the files and the
   setup guide's URL (and the QR from `frogui/port-help/<id>.png` if present,
   only as a picture) instead of starting.
5. **Launch:** `x7-launch --port <id>`: libretro: RetroArch `-L
   <core> [<content>]` with the usual X7 config, the in-game menu, save
   states into `saves/ports/<id>/`; native: the binary with its working
   directory set to its folder, `HOME` and save paths inside the port
   folder, `x7-tfdriver.so` as its driver, no library path into its folder,
   the in-game menu's FN kept by the frontend. As built: "The launcher and
   the box" below.
6. **SDL for native ports:** X7 Game ships SDL 1.2, SDL2, SDL_ttf,
   SDL_image, SDL2_image, libpng, zlib and FreeType, built by Buildroot, at
   the sonames the ports need (`libSDL-1.2.so.0`, `libSDL2-2.0.so.0`, ...),
   and `x7-tfdriver.so`, TreeFrogUI's driver interface, through which the
   ports actually draw, play and read the buttons (SDL runs with its dummy
   drivers). Ports that bundle their own copy (`libSDL_ttf-2.0.so.0` in the
   port folder) use X7 Game's. See "SDL for ports" below.
7. **Memory:** about 117 MB. Ports that need more say so when they fail;
   zram stays on.

## Work split

- **Frontend (G3):** the Ports system on Home and in the list views, the
  scan of `roms/ports/*/config.json` (strict, cached like the games), box
  art, greyed/invalid ports, the "Needs game files" page, search, child-mode
  filtering, launch through `x7-launch --port`, strings.
- **Launcher and sandbox (emulator agent):** `x7-launch --port`, the
  sandbox profile for ports (RetroArch for libretro ports under the sandbox),
  save paths, the library path, the in-game menu, exit codes, tests.
- **SDL stack (new agent):** the Buildroot packages and `x7-tfdriver.so`
  (screen, sound, buttons), host and on-target tests, sizes.
- **Review (claude-reviewer):** running third-party code: the sandbox, the
  parser, the paths.

Device checks: one libretro port and one SDL 1.2 and one SDL2 port by hand
over the USB shell before the frontend work ships.

## The frontend and the launcher

One validator: the frontend never parses a `config.json`. Its scan
(`ports.c`) runs **`x7-portcfg --root /share --list`** once (one `port=` ...
`end=` block a port; `truncated=1` past 256 is logged), with `posix_spawn`
(no shell, an empty environment, stdin and stderr `/dev/null`) and a 20 s
limit for the whole list (then SIGKILL: the ports read so far are the
list). The "Needs game files" page and a refusal's toast ask again for one
port (`x7-portcfg --root /share <id>`, 3 s). Lines are read up to 1 KiB
(a longer one is skipped whole); it reads `result`, `reason`, `name`,
`type`, `missing` and `setup_guide_url`. Without `/usr/bin/x7-portcfg`
there is no Ports system. The list is read at start-up and again with the
games (Scan again, Customization, child mode off), and kept as a game list
is.

| `x7-portcfg` | The port on the Games page |
| --- | --- |
| 0 `result=ok` | starts (A: `x7-launch --port <id>`) |
| 2 `result=missing` | "Needs game files"; A opens the page: the `missing=` files, `roms/ports/<id>/`, the guide's address, the QR `frogui/port-help/<id>.png` (decoded by x7-thumb) |
| 3 `result=arch` | greyed, "Not a port for this console" |
| 1, any other status or a status and `result=` that disagree, a signal, the limit | greyed, "Damaged port" |

`x7-launch --port <id>`: 6, 7 and 8 are refusals only while
`/run/x7-emu.port` is absent ("Not available in child mode"; 7: "Not a port
for this console" when x7-portcfg asked again says `arch`, else "Damaged
port"; "Needs game files"); with it there they are the port's own exit
status ("The port stopped with error N"). The frontend removes the file
after the port. A native port gets the app's in-game menu (Continue, Exit
Game), a libretro port the game's (states, cheats); the frontend knows which
from its list (`type=`), the same as `/run/x7-emu.port` says.

Exit statuses the frontend maps, refusals while `/run/x7-emu.port` is
absent: 6 child mode, 7 damaged / not for this console, 8 game files, **4
"A game is already running (started from the USB shell?)"** (the same toast
as the frontend's own check before the start), 3 and 2 "Could not start the
port." With the file present (the port's own status, or x7-sandbox's 125
and 126 once it started): "The port stopped with error N". Emulator agent:
please say here if another status needs its own words.

**Leaving a box.** A port or an app that ignores the SIGTERM of Exit Game
or of the time's-up save is ended by `kill(-pid, SIGKILL)` on its group 5 s
after the SIGTERM (`game_reap()`, x7-sandbox leads the group; its death
ends the box through the box's `PR_SET_PDEATHSIG`, x7-sandbox.c). An
emulator is left alone: its one SIGTERM is its save. The in-game menu
reads the raw buttons when a port holds the virtual pad (EVIOCGRAB
refused). "FN held ends the port" (x7-sandbox.c's header) is nowhere in
the frontend; x7-hwmon would have to do it.

Port names and the file names on "Needs game files" show C0/C1 controls and
the bidi and invisible marks (U+061C, U+200B-200F, U+202A-202E,
U+2060-2064, U+2066-206F, U+FEFF) as "?"; the frontend passes an id to
x7-portcfg only if it is 1-32 of `a-z 0-9 . _ -`, not starting with `.` or
`-`.

**`/run/x7-emu.info` and `x7-emu.cheats` are untrusted** (for a libretro
port they come from code on the card; the frontend checks them for every
game, whatever x7-launch did): read with a budget (16 KiB, 256 KiB), lines
up to 1 KiB (a longer one skipped whole, never in parts). `state=` is taken
only as an absolute path under `/share/` (or `/tmp/x7-system/`) of at most
480 bytes, plain names, no control character, `%` only as `%%` or the one
`%d`, in the file's name (`x7emu_state_pattern_ok()`); it is never given to
printf(). `cheats=` the same, without `%`. A cheat's text has its control
characters made spaces. The time's-up save's old file is removed below
`/share` without following a link (`unlink_state()`), and only a plain file
or a link itself; the playtime file takes no path with a control character.

Asked of `x7-portcfg` (emulator agent), all three done (see "The launcher
and the box"):

1. **A status of its own for "not for this console"**: 3 with
   `result=arch`. The frontend uses it (no reason-text matching).
2. **`O_NONBLOCK` on the last `open_beneath()` step** of `config.json` and
   the binary, then `fstat`: a FIFO (anything not a plain file) is refused
   at once (status 1).
3. **Several ids in one run**: `x7-portcfg --root /share --list` (or
   `ID ID...`), each port in a `port=` ... `end=` block. The frontend's
   scan uses `--list`.

## The launcher and the box (as built)

Code: `br2-external/package/x7-sandbox/src/x7-portcfg.c` and `x7-sandbox.c`
(package `x7-sandbox`, installed as `/usr/bin/x7-portcfg` and
`/usr/bin/x7-sandbox`), `overlay/usr/bin/x7-launch`,
`overlay/usr/share/x7game/ports.txt`. Tests: `tests/sandbox` (x7-portcfg,
x7-launch dry runs under dash, mawk and BusyBox, and the real box as root)
and `tests/boot` (`t_ports`, under sh, dash and BusyBox).

### `x7-portcfg`: one validator, a C program

`config.json` is JSON, and a strict reader in shell would be a parser in
`awk`: the helper is C instead, so x7-launch and the frontend read a port
the same way. It prints `key=value` lines whose values never hold a control
character (each line is one field); x7-launch reads them with `read -r` and
a `case`, never with `eval`.

```
x7-portcfg [--root DIR] ID          one port (DIR: /share)
x7-portcfg [--root DIR] ID ID...    several, at most 256 (an id ending in .sh is a
                                    launcher script: "Launcher scripts")
x7-portcfg [--root DIR] --list      every folder of roms/ports, but hidden
                                    ones and media, and every launcher script,
                                    sorted, at most 256
```

| Status | `result=` | Meaning |
| --- | --- | --- |
| 0 | `ok` | the port can start |
| 1 | `invalid` | damaged: `reason=` says why (the JSON, a path, a link, the folder, not a plain file, a core that is not a shared object, no `launch.type`) |
| 2 | `missing` | its game files are missing: one `missing=` line per file of the most complete set (or the `content` file) |
| 3 | `arch` | not for this console: the binary's ELF class, byte order, machine, ABI or ISA, or a `schema_version` or `launch.type` this build does not know |
| 64 | - | bad usage (nothing on stdout) |

Fields, in this order where present: `id`, `name`, `type`, `binary`,
`content`, `argc` and `arg` lines, `setup_guide` (control characters made
spaces, at most 1024 bytes), `setup_guide_url` (only `http(s)://`, at most
512), `result`, `reason`, `missing`. Several ports: each answered by a
child process of its own (its lines and status exactly a single run's) in a
block `port=<folder>` ... `end=<status>`, a check longer than 3 s ended
(`end=1`, "the check did not finish"), and `truncated=1` after the last
block when `--list` found more than 256. 40 ports: 14 ms with `--list`
against 33 ms for 40 runs (host); 276 ms under qemu-mipsel.

x7-portcfg runs as root (x7-launch, the frontend) and **gives root up** (uid
and gid 1000, no supplementary groups, `no_new_privs`) after the card's
folder is opened and before a byte of the card's text is parsed; the card
is mounted for that group. Memory per string is the string's own length.
The rules: the file at most 64 KiB, valid UTF-8 (a byte order mark is
allowed), plain JSON (no comments, trailing commas, duplicate keys or more
than 16 levels; `\u0000` and half surrogate pairs refused); `id` the folder's
name and 1-32 of `a-z 0-9 . _ -`, not starting with `.` or `-`, no `..`, not
ending with `.`; `name` 1-128 bytes without control characters; every path
relative, of plain names (no `.`, `..`, empty name, backslash or control
character), at most 255 bytes, opened one name at a time without following
a link (a link anywhere on the way is refused); the binary a plain file and
a 32-bit little-endian MIPS ELF, o32, MIPS I/II/32/32r2 (not n32, 64-bit or
r6), a shared object for a core; at most 8 `launch.args` of 256 bytes, 16
file sets of 64 paths. The last open of `config.json` and the binary is
`O_NONBLOCK`, then `fstat`: a FIFO there is refused at once. Not checked:
the float ABI (`.MIPS.abiflags`), the ELF's dynamic needs.

### `x7-launch --port <id>`

1. The id checked (the rule above), `/share` mounted, `x7-portcfg` run:
   status 0 goes on; 1 and 3 are **exit 7**, 2 is **exit 8**, anything else
   (no x7-portcfg, a crash) exit 7. The reason goes to stderr and
   `last-game.log` ("X7 Game: port <id>: not started: ...").
2. Child mode (a save profile, or `child=` other than 0 in
   `/boot/x7game/security`): the security file's lists, read as
   `security.c` reads them, with the system **`ports`** and the game
   **`ports/<id>`** (the frontend's game key for a port: folder `ports`,
   entry the id). Block mode: `block_sys=ports` or `block_game=ports/<id>`
   keep it out; allow mode: `allow_sys=ports` or `allow_game=ports/<id>`,
   and not `allow_hide_game=ports/<id>`. A security file that cannot be read
   lets no port through. Refused: **exit 6**.
3. Written just before the box starts: `/run/x7-app.pid` (x7-sandbox's pid,
   as for a user app: one game at a time, standby stops its group, the
   frontend stops `-pid`) and **`/run/x7-emu.port`** (`id=<id>`,
   `type=libretro|native`); x7-launch removes it first thing, so 6, 7 and 8
   are refusals only while it is absent. Not `/run/x7-emu.app` (the menu
   would leave a libretro port's states out). The log's first line: "X7
   Game: port <id> (<type>): <name>".
4. **Exit 4**: a game or an app is already running (any kind, a port too).
   Nothing is touched: the running one's `/run/x7-emu.port`, pid file and
   FIFO stay, so after a 4 `/run/x7-emu.port` is the *running* port's, not
   this launch's. The frontend should say "A game is already running" (and
   not treat the port as stopped or the file as its own).
   3 (no data partition, no `/run/x7-port.cfg`), 125 and 126 (x7-sandbox),
   otherwise the port's own status.

### The box: `x7-sandbox --port`

Both kinds run as `apps` (uid/gid 1000), in a mount, PID and network
namespace of their own (and System V IPC, see below), with the same covers
as an app (`/share`, `/boot`, `/run`, `/tmp`, `/dev`, a read-only `/sys`), and
see of the card only, both writable and at their real paths:

* the port's folder `/share/roms/ports/<id>`;
* its save folder `/share/saves/ports/<id>` (child mode:
  `/share/saves-<profile>/ports/<id>`), made at the first start, no-exec.

The port's stdout/stderr are the box's own `/tmp/x7-app.log`, and process 1
relays the last 256 KiB of it to the real `last-game.log` when the port ends —
RetroArch's `--verbose` and a core's prints included — with a line naming how
much was cut. A port can flood only the box's 4 MiB `/tmp`, never the card's
log, and the tail (the crash trace) is what survives. The refusal reasons
x7-launch itself prints (exit 6, 7, 8) are its own stderr and go straight to
`last-game.log`, before the box exists. (The mechanism is the app's: see
docs/APP-PLATFORM.md 2.7, "the log is the app's, boxed and capped".)

Devices: `/dev/fb0`, the sound card's PCM, timer and control nodes (`controlC`
too: alsa-lib's hw PCM open asks it for the subdevice before it opens the PCM,
so without it nothing can play; for a box that holds it only because its sound
needs it, a seccomp filter makes it read-only, so a mixer setting a port
changed would not stay after it; only the `settings` permission of an app
gets a writable control node, as the permission table says), and **the
virtual pad only** (`X7 Game
Gamepad`: RetroArch reads it for every game, x7-tfdriver.so reads it for a
native port, L2 and R2 included; no raw device, so volume, power and the FN
device stay x7-hwmon's). No `/dev/tty0`: the frontend leaves the console in
`KD_GRAPHICS`.

**Ways out of a port, and who owns each** (a port is code from the card):

* FN's tap opens the frontend's in-game menu (Exit ends the port). FN is on
  the virtual pad too, which a port may grab (`EVIOCGRAB`): the frontend
  notices (`input.c`, `watch_grab()`) and reads, and grabs for the menu, the
  raw button devices, which are not in the box. "FN held down" ends nothing
  by itself: there is no such rule.
* POWER held 7 s switches off (x7-hwmon, raw devices).
* The frontend ends a port with SIGTERM to the `x7-sandbox` process, which
  passes it to every process of the box (process 1 `kill(-1)`s inside the
  PID namespace); a native port gets `SDL_NO_SIGNAL_HANDLERS=1` so that
  SDL2 does not turn SIGTERM into an `SDL_QUIT` event it may ignore. After
  about 5 s the frontend sends SIGKILL to `-pid`. **SIGKILL to
  `x7-sandbox`, the pid alone or its group, takes the whole box down**:
  process 1 has `PR_SET_PDEATHSIG` SIGKILL, and when the PID namespace's
  process 1 dies the kernel kills every process in it; tested with a
  program that escapes, for ports and apps.
* **Stopping** (the in-game menu, standby: `kill(-pid, SIGSTOP)`, SIGCONT
  back): SIGSTOP cannot be caught, so process 1 cannot forward it, and
  there is no cgroup freezer (no `CONFIG_CGROUPS`). A process that left the
  process group (`setsid`, `setpgid`) would escape it, so the box closes
  that: everything in it runs under a seccomp filter (inherited by its
  children, `no_new_privs` on) that makes `setsid()` and `setpgid()`
  (`setpgrp()`) fail with `EPERM`; a call from another ABI is refused whole.
  The frontend and x7-hwmon keep signalling the same pid. Ports, boxed user
  apps; a `--root` app is outside the box.

**TreeFrogUI's card layout** (both kinds of port). The collection's cores and
programs hard-code `/mnt/sdcard/...`: ClassiCube opens
`/mnt/sdcard/roms/ports/classicube/{audio,texpacks}/default.zip` (without them
its blocks are white and `mkdir texpacks` fails), `world.srm` and `maps/`
there; Minecraft PE keeps its data under the folder of the content file. The
box therefore has a tmpfs over `/mnt` (read-only, root's) holding only:

* `/mnt/sdcard/roms/ports/<id>`: **the port's own folder again**, the same
  files and rights (rw) as at `/share/roms/ports/<id>`, with a child's
  private folders in it. No other port, no `/share/saves`, `bios`, `system`.
* `/mnt/sdcard/cubegm/driver_sf3500.so`: x7-tfdriver.so, read-only (native).
* `/mnt/sdcard/frogui/keymap.txt` (native): TreeFrogUI v2.0.0's shipped
  card file byte for byte, read-only: `UP=4`, `DOWN=6`, `LEFT=7`, `RIGHT=5`,
  `A=13` .. `R1=11`, `L2=-1`, `R2=-1`, `START=3`, `SELECT=0` (no comments,
  LF, that order; the file in TreeFrogUI_v2.0.0_g.zip's `release/frogui/`).
  The ports' programs read it with `sscanf("%31[^=]=%d")`, taking bits 0..31
  and skipping -1, before their own compiled-in defaults (an older layout:
  START 1, UP 2, DOWN 3, as image_viewer.c had); programs that do not read
  it (PICO-8's `pico8_emu`) use the cubevol bits directly. Libretro ports get
  no map: their cores get buttons through RetroArch, never `joy_key`.
* `/mnt/sdcard` itself: a **1 MiB scratch tmpfs of the box's own** (no exec,
  at most 64 files) for what a core writes at the card's top (Quake's
  `q2.log`, `tyrquake_debug.txt`), so a failed `fopen` does not crash it. It
  goes with the box and is never the card. The folders on the way are root's:
  the port cannot add a sibling of `roms` or `ports/<id>`.

Found by `strings` on the ports-43 cores and programs (read only, in a temp
folder): every native program names `/mnt/sdcard/cubegm/driver_sf3500.so`
(covered) and `/mnt/sdcard/frogui/keymap.txt` (covered now: TreeFrogUI's
button map, since the programs' own defaults are an older bit layout than
cubevol's); `watercloset` `/mnt/sdcard/frogui/fonts/TreeFrogUnicode.ttf`
(absent: its own `fonts/EnterCommand.ttf`, `WC_FALLBACK_FONT`); `devilutionx`
`/mnt/sdcard/cubegm/driver.so` (only when `TF_DRIVER` is unset); `quake`,
`quake2` log files at the top (scratch); `classicube` and `mcpe`
`/mnt/sdcard/roms/ports/<id>` (covered). Not mapped, tried only as
alternatives that fall through when absent: `/mnt/sda1/...`, `/mnt/sd/...`,
`/mnt/mmc/...`, `/sd/roms/...` (froggymania, spacecadet, openclaw, froggytux,
froggytuxracer, ddlc, openlara, mcpe, duke3d). **One may matter:**
`duke3d_libretro.so` writes `/mnt/sda1/eduke32_trace.txt`; if it does not
check the `fopen`, Duke Nukem 3D would crash at start. Not provided (a
`/mnt/sda1` would also make the cores that test it for existence pick it):
check it on the device.

Checked by running the shipped cores under `qemu-mipsel -strace` with a small
libretro host: **ClassiCube** without the layout: every open under
`/mnt/sdcard/roms/ports/classicube` fails ENOENT; with the folder bound
there, `audio/default.zip` and `texpacks/default.zip` open, `world.srm` is
read and written, `texpacks/` exists. (The "Height of terrain.png is less
than its width" message came from the empty texture pack; with `default.zip`
loading it should go. Not seen without the real card, so confirm on the
device.) **But with the texture pack found, ClassiCube crashed in
`retro_load_game` inside RetroArch (SIGBUS/SIGSEGV; the small host did not
show it).** Cause, reproduced with the real patched RetroArch cross-built and
run under qemu-mipsel in the box's layout: RetroArch exported all 1493 of its
own symbols, and a core is `dlopen`ed into the global scope RetroArch heads,
so the core's own `File_Close/Read/Seek/Write` (ClassiCube's) were called as
RetroArch's 7-zip ones. Fixed by patch 0006 (RetroArch exports nothing: a
version script); none of the 15 cores of the collection needs a symbol of
RetroArch's, and the frontend says "The port crashed (signal N)" for such a
death (x7-sandbox ends with the app's signal). **Minecraft PE** derives its storage from **the directory of the
content file** it is given and also opens `options.txt` in its working
folder, and looks for its assets relative to the cwd first, then in
`/mnt/sdcard/roms/mcpe`, `/mnt/sda1/mcpe`, ..., relative `mcpe/`.

**Where MCPE's world went before this change:** the libretro box's working
directory was already the port's folder (`chdir(port_cwd)`, the same as the
content's folder), bound read-write from the card. So the world the owner
made was written to **`X7DATA/roms/ports/mcpe/games/com.mojang/...`** (the
core's `%s/games/com.mojang/` with the content's folder as `%s`), plus
`options.txt` there: on the card, **it survives** the port exiting and a
restart. Nothing of it was in `/tmp`, `/run` or the box's private root. (The
slow world generation is the console's CPU, not a failed write.)

**Child mode and ports that write in their own folder:** a port's folder is
the parent's, and some cores write there (MCPE's `games/`, ClassiCube's
`maps/`, `screenshots/`, and the files `world.srm`, `options.txt`). Without
overlayfs (`CONFIG_OVERLAY_FS` is off, and its upper layer could not be on
the card's exFAT/vfat anyway) the box keeps a child's apart with a **table
entry `private=DIR`** (any kind of port): in child mode, `DIR` of the port's
folder is bound over, at both paths the port can reach its folder, from the
child's own `saves-<profile>/ports/<id>/data/DIR` (made empty at the first
start; the port's folder gets an empty `DIR` if it had none). The table has
`mcpe: games`, `classicube: maps, screenshots`. **Not private** (the files
`world.srm`, `options.txt` of ClassiCube, `options.txt` of MCPE: a file
cannot be told from "absent" for a core that reads it first): a child shares
the parent's settings and ClassiCube's single `world.srm`; say so in the
child-mode help if it matters. A port not in the table that writes in its
folder shares its data with the parent's, as native ports did.

**Libretro:** `/usr/bin/retroarch --verbose --config /run/x7-ra.cfg
--appendconfig "/usr/share/x7game/retroarch-fixed.cfg|/run/x7-port.cfg" -L
<folder>/<core> [<folder>/<content>]`, as `apps`, working in the port's
folder, `HOME` its save folder.

* `/run/x7-ra.cfg` is a read-only copy of the user's
  `system/retroarch/retroarch.cfg` (checked and repaired by x7-launch as
  for games) or the image's defaults (`--ra-config user|default`): the
  user's buttons and hotkeys apply, and nothing in the box can change the
  config a root RetroArch later reads (a `video_filter` or
  `audio_dsp_plugin` there would be a `.so` loaded as root).
  `/share/system` is not in the box. **Without the lines that can hold a
  secret** (RetroArch 1.22.2): `cheevos_username`, `cheevos_password`,
  `cheevos_token`, `netplay_password`, `netplay_spectate_password`,
  `webdav_username`, `webdav_password`, `kiosk_mode_password`, the three
  `*_stream_key`, `ai_service_url` (an API key can be in it) - matched by
  the key containing `password`, `token`, `secret`, `username`,
  `stream_key`, `api_key` or `service_url`, in any case, so a later
  RetroArch's new credential goes too.
* `/run/x7-port.cfg`, written by x7-launch and copied in: no config saved
  on quit; saves, states, screenshots, core options, remaps, playlists,
  logs and cheats in the save folder; `system_directory` the port's folder;
  history off; cache in the box's `/tmp`; and child mode's menu lock lines
  (the same as for games).
* The box's `/run` is `root:apps 1775` there: RetroArch writes
  `x7-emu.info` and `x7-emu.cheats`, and process 1 copies them to the real
  `/run` for the in-game menu, checked, because the frontend (root) uses
  `state=` as a printf pattern: `emu=retroarch`, `state=` in the save
  folder with exactly one `%d` (any other `%` doubled), `cheats=` in the
  save folder, no `.` or `..`; cheat lines `<index> TAB <0|1> TAB <text>`
  with control characters made spaces; at most 16 KiB and 256 KiB; gone in
  the box, gone outside. **G3:** these files now come from code from the
  card: parse them as untrusted.
* Commands and the OSD reach it on stdin (the FIFO) as for games; the
  accent's `X7_OSD_*` pass, each checked as six hex digits.
* Not in the box: GMA hardware upscaling (`/run/x7-hwscale` and the sysfs
  attribute; RetroArch scales in software, its default), the network.

**Native:** `<folder>/<binary> [args]`, working in its folder.

* Environment, nothing else: `PATH`, `HOME`, `TMPDIR`, `LANG` (a plain
  locale name), `X7_PORT_ID`, `X7_PORT_DIR`, `X7_SAVE_DIR`,
  `TF_DRIVER=/usr/lib/x7-tfdriver.so`, `LD_PRELOAD=/usr/lib/x7-tfdriver.so`,
  `SDL_VIDEODRIVER=dummy`, `SDL_AUDIODRIVER=dummy`, `SDL_NOMOUSE=1`,
  `SDL_NO_SIGNAL_HANDLERS=1`, `X7_OSD_*`, and the table's settings. **No `LD_LIBRARY_PATH`**: the
  system's SDL_ttf wins over a copy in the port's folder.
* `/usr/lib/x7-tfdriver.so` bound read-only at
  `/mnt/sdcard/cubegm/driver_sf3500.so` (see "TreeFrogUI's card layout"),
  the same file, for the three ports that ignore `TF_DRIVER`. Without the
  driver installed the box refuses (125).
* `HOME`: the port's folder (TreeFrogUI's habit), or the table's `home=`
  folder in it; a child's (a save profile) is in its save folder instead,
  so the parent's saves stay the parent's (a port that writes beside its
  binary still shares those).
* **X7 Game's table** (`/usr/share/x7game/ports.txt`, in the image, root's):
  what each `run.sh` sets that `config.json` does not, as data: `cwd=`,
  `home=`, `mkdir=`, `env=NAME=VALUE` (`{port}` is the folder), `private=`
  (either kind of port: see above) and `args=`
  (when `config.json` has none). x7-launch passes it as `--cwd`, `--home`,
  `--mkdir` and `--env`; x7-sandbox checks each again (paths inside the
  folder, nothing made through a link; at most 24 variables, never `PATH`,
  `HOME`, `TMPDIR`, `LD_*`, `X7_*`, `GCONV*`, `TF_DRIVER` or SDL's drivers).
  A table rather than reading `run.sh`: the lines that matter are a handful
  per port and stable, a shell-subset reader would be a second parser of
  untrusted text with nothing to gain, and the table is reviewed with the
  image. Filled from `ports-43`: bad-onion, blockdude, castleofdemon,
  chocolatedoom, dead-mobsters, defensemania, diablo, formido, hcl, hexahop,
  neotron-altitude, psychosomnium, sdlzombies, skifree, sorr, watercloset,
  zombieattack. Not carried (control flow, not data): chocolatedoom's
  `wadloader` (Chocolate Doom finds the IWAD in `DOOMWADDIR` itself), the
  Dead Mobsters and Altitude launcher menus (the game starts directly:
  `-b mobsters.dcb`, `altitude.dcb`), skifree's restart on status 10,
  `port_check.sh` (x7-portcfg's `required_file_sets` does that),
  `SF3500_ASPECT` (the screen is 4:3), watercloset's per-user settings file
  (its defaults are in the table).

**IPC:** x7-sandbox asks for a System V IPC namespace (`CLONE_NEWIPC`) for
every box, so a port killed by SIGTERM leaves no button segment behind and
no segment of the system's is in reach. The console's kernel has
`CONFIG_IPC_NS=y` (`board/r36sx/linux.config`, turned on by the owner on
2026-12-11). **A port fails closed**: on a kernel without it (an old
kernel in `/boot` under a new image) the box does not start (exit 125, the
log says "the kernel has no IPC namespace (CONFIG_IPC_NS), which ports
need"), because the port's button segment and the isolation rely on it. A
**user app** keeps the old behaviour: it never relied on it, and refusing
every app over an extra namespace would be worse than running it as it
always has; it starts without and the log says "no IPC namespace" once.

Device checks (with G3's frontend and the SDL agent's `tftest --device`):
a libretro port (2048 or prboom) and nikwi, gweled and hexahop as native
ports: the picture, sound, buttons (L2/R2), FN's menu (states for libretro,
Continue/Exit for native), standby (stop and continue of the whole box),
SIGTERM and the SIGKILL escalation, save files in `saves/ports/<id>`, a
failed core load ending RetroArch, the volume untouched after a port, and
no "no IPC namespace" line in the log (the kernel has one now).

## Launcher scripts: a TreeFrogUI-like environment

Some ports are not a folder with a `config.json` but a TreeFrogUI launcher
script, `roms/ports/<Name>.sh`, that starts a program in a folder beside it
(`roms/ports/<Name>/...`). The script is written for TreeFrogUI's card, so
the box gives it that card, and the two daemons the script expects:
`cubevol` (the buttons) and `cubegm/video_player` (the sound). Nothing is
special to one port: the PICO-8 port (`Pico8.sh` and `Pico8/pico8_emu`, a
static musl binary the driver cannot be preloaded into, which opens
`/dev/fb0` itself, reads its buttons from the joy_key segment with size 8 and
plays sound by running `cubegm/video_player`) is the test that the
environment is TreeFrogUI's, not a rule for it. A port with a `config.json`
is as it was.

**1. `x7-portcfg`.** Besides the folders of `roms/ports`, `--list` lists
every plain file directly in it whose name ends in `.sh` (case-sensitive),
not hidden, opened without following a link, at most 64 KiB, as a port of
type `script`, unless a folder's `config.json` names it as its `launcher`
(that port starts from its `config.json`; the names are compared without
regard to ASCII case, as the card's file systems do; a `config.json` that
does not parse hides nothing). The launchers are read from the folders
listed (the first 256), by one child under the 3 s limit of a port's
check and only when a script is listed at all: when a read stalls or fails,
nothing is hidden. The same read hides a folder that has no `config.json` at
all, when a script is listed as a port (the collection's launchers, hidden by
their `config.json`, do not count): on TreeFrogUI that is a script's own files
(`Pico8.sh` runs what is in `Pico8/`), not a port. A folder whose name is a
script's id stays listed (it is that id's port, and the clash must be seen);
a folder whose `config.json` is wrong stays listed, damaged; and with no
script at all a folder without `config.json` is listed, damaged, as before,
which says what is wrong with a port copied one folder too deep. In a run of several ids the reads of an id are inside that
id's own 3 s and get half of it (a slow card is no "the check did not finish").
A script is also damaged when the card has a folder of its id that the list
did not carry (past the 256). The list is the folders first, as it always was (the
first 256 the directory gives, sorted), then the scripts, sorted, in the room
left of the 256 (of the files ending in `.sh` the first 1024 the directory
gives are looked at): a script never takes a folder's place, and `truncated=1`
says when anything was left out. Each 3 s check is a script's too. Its **id** is the file name without `.sh`, in lower case, every byte
outside `a-z 0-9 . _ -` made `-`, runs of `-` made one, leading `.` and `-`
and trailing `.` taken off, cut to 29 bytes (trailing `.` and `-` off again),
and `.sh` added: `Pico8.sh` is `pico8.sh`, `Bad Onion.sh` is `bad-onion.sh`.
It must pass the id rule of a folder; the rule is one header,
`x7-script.h`, which `x7-portcfg` and `x7-sandbox` both include. Its block:
`id=`, `result=ok`, `name=` (the file name without `.sh`, control characters
made spaces), `type=script`, `binary=<file name>`. Invalid, with a reason: two
scripts with one id (both), a folder named like the id (the script), too
large, not a plain file (a link, a FIFO), a name with a control character or
that is not UTF-8 (the name goes on to the box). `x7-portcfg <id>.sh` answers
the same block for one. **A folder always wins**: a folder named `x.sh` is a
folder port, listed and started by that id (`x7-portcfg x.sh` checks the
folder); a script whose id is a folder's name, or another script's id, is
damaged (`reason=` says so) and is listed by its **file name** with no `id=`
line, so that `--list` never has two blocks for one id.

**2. The frontend** treats `type=script` as native (the in-game menu of an
app: Continue, Exit Game). The entry's key is `roms/ports/<id>/config.json`
as for any port; the box art and options pages only use the id.

**3. `x7-launch --port <id>.sh`** passes `--port script [--saves-profile P]
-- <id> <file name>` to `x7-sandbox`. The table (`ports.txt`) does not apply:
the script sets what it needs. `/run/x7-emu.port` says `type=native`. Child
mode (the system `ports`, the game `ports/<id>.sh`), the one-at-a-time check,
the save folder `saves[-P]/ports/<id>.sh`, the exit statuses and the log are
a native port's.

**4. `x7-sandbox --port script`.** The native port's box (uid/gid 1000, the
namespaces, the seccomp filter, the devices, a read-only `/sys`, the box's
4 MiB `/tmp`) with TreeFrogUI's card at `/mnt/sdcard` and no folder of the
port's own:

* The script: opened beneath `/share` at `roms/ports/<file>`, without
  following a link, a plain file of at most 64 KiB; the id given must be the
  one the file name yields (recomputed, a mismatch refused). No `--cwd`,
  `--env`, `--home`, `--mkdir`, `--private`, `--ra-config` or arguments.
* `/mnt/sdcard`: the port's save folder's own `sdcard`
  (`/share/saves[-P]/ports/<id>/sdcard`), read-write, `nosuid,nodev,noexec`
  as TreeFrogUI's card is (which is why a script copies a program to `/tmp`
  before it runs it). The writes a port makes to the top of the card
  (`picoarch/...`) stay there, per port and per profile.
* `/mnt/sdcard/roms`: **all** of `/share/roms`, read-only (`nosuid,nodev`,
  execution allowed: the ports' programs are there), not recursive. A script
  port can read every game and every port's files, and write none; it does
  not see `saves`, `bios`, `system` or `/boot`.
* `/mnt/sdcard/cubegm/driver_sf3500.so`: `x7-tfdriver.so`, and
  `/mnt/sdcard/cubegm/video_player`: X7 Game's stand-in (5), both read-only.
* `/mnt/sdcard/frogui/keymap.txt`: TreeFrogUI's button map, read-only (the
  same file native ports get; launcher-script programs read it too).
* **The screen mapped uncached**, as TreeFrogUI's framebuffer is: while the
  script's box runs, `x7-sandbox` turns the kernel's `mmap_wc` switch
  (`/sys/module/hc16xx_gma_fb/parameters/mmap_wc`) off and puts its previous
  value back when the box ends; the frontend also puts the configured value
  back at start-up and after every game, port or app (a box killed outright
  cannot). A TreeFrogUI launcher program may map
  `/dev/fb0` itself and copy rows into it with `memcpy` (PICO-8's
  `pico8_emu` does); on this console `memcpy` into the write-combined
  mapping corrupts words (docs/HARDWARE.md "Display"), and leaving the
  mapping uncached is what the programs were written for.
* The mount points are made by root in that folder, which the port could
  have filled: each opened one name at a time with `O_NOFOLLOW` (nothing is
  made where a link points), a wrong kind removed when it is an empty file
  or folder and otherwise **moved aside** as `<name>.x7-old`, or the first
  of `.x7-old2` ... `.x7-old9` that does not exist (nothing is deleted or
  replaced: `RENAME_NOREPLACE`, or a check just before the plain rename
  where the file system refuses it, safe as no code of the port runs while
  the box is set up; a link is moved as a link; the log says it), so that
  nothing the port leaves by accident can keep it from starting again; the
  same for a file or a link where the card folder `sdcard` itself goes.
  The file is mounted through `/proc/self/fd/N` of what was opened, and the
  mount's flags are set through the same descriptor, whose device and inode
  are checked, so that a name the port changed cannot be mounted. Only when
  all nine names are taken (a port that fills them on purpose) does the
  start of that port fail, with the reason in the log.
* The save folder is also bound at its real path (read-write, no-exec):
  `X7_SAVE_DIR` is there, as for every port.
* The environment is the native port's (`HOME` is `/mnt/sdcard`, `PATH`,
  `TMPDIR`, `LANG`, `X7_PORT_ID`, `X7_SAVE_DIR`, `TF_DRIVER`, SDL's dummy
  drivers, `X7_OSD_*`) with **no `LD_PRELOAD` and no `X7_PORT_DIR`**: the
  buttons come from `cubevol`. The working directory is
  `/mnt/sdcard/roms/ports`.
* The program: `/usr/bin/cubevol -- /bin/sh /mnt/sdcard/roms/ports/<file>`.

**5. `cubevol` and `video_player`** (package `x7-ports`).

`/usr/bin/cubevol` is what the stock firmware's daemon of that name is for
the scripts: it keeps the word of the joy_key segment, `ftok("/tmp/joy_key",
'a')`, 64 bytes, made exclusively with mode 0600 (a port attaches it with
size 4 or 8: a smaller segment would make its `shmget` fail), from the pad's
event devices, **with the code `x7-tfdriver.so` uses** (`x7-joykey.h`: the
bit table, FN, volume and power kept out, devices rescanned while none). A
live process attached to the segment is a server already (another cubevol
or `x7-tfdriver.so`): `cubevol` alone exits 0, `cubevol -- PROGRAM` runs
the program. A dead one of the same user is taken over, or made again if it
is smaller than 64 bytes. `cubevol` alone serves until SIGTERM or SIGINT.
`cubevol -- PROGRAM [ARG...]` does not exec: it serves, runs the program in a
child (signals at their default, no attachment of the segment), waits,
removes the segment and ends as the program did: with its exit status, and
**when the program died of a signal by dying of that signal** (no core file;
128 plus the signal only where raising it does not end the process), so that
`x7-sandbox` mirrors it to the frontend, which takes a SIGTERM death after
Exit Game for a clean exit (an exit status of 143 was "The port stopped with
error 143"). It is the process that keeps the name `cubevol`, so the script's
`pidof cubevol` finds it and does not start a second.

When the console ends a game, `x7-sandbox`'s process 1 sends the signal to
every process of the box at once and the box ends when `cubevol` does. The
script's shell dies at once, and the port it started (which saves at
SIGTERM) would be killed in the middle of it. So while a program runs,
`cubevol` is a **subreaper** (`PR_SET_CHILD_SUBREAPER`: what the script
leaves behind when its shell ends becomes its child) and takes SIGTERM,
SIGINT, SIGHUP, SIGQUIT, SIGUSR1 and SIGUSR2, the signals `x7-sandbox`
passes on, only as a note (the program has them at their default), and only
one the console sent: from outside the box, from process 1, or from what
started `cubevol`; one a script sends it (a `kill $PPID`, a `killall cubevol`)
counts for nothing. A signal held from before the program was started is
passed to the program then. What the script leaves behind is reaped as it
ends (as process 1 would: a zombie counts against the box's process limit).
When the program has ended and a stop request came, `cubevol` waits for every
other process to end (the frontend's SIGKILL 5 s after the SIGTERM bounds it)
before it ends as above; when none came it ends at once, so a job the script
left running in the background cannot hold the box up. `x7-tfdriver.so`'s constructor
keeps backing off from a live server and accepts a segment of 64 bytes.

`/usr/share/x7game/tf/video_player` (0755, a `/bin/sh` script of a few lines,
the file the box shows at `/mnt/sdcard/cubegm/video_player`) is `exec
/usr/bin/aplay -q -- "$1"`: ports play a sound by running it with the file as
its argument. `aplay` uses the box's ALSA configuration (`etc/asound.conf`,
the mono plugin) like `x7-tfdriver.so`, and is in the image
(`BR2_PACKAGE_ALSA_UTILS_APLAY`). A second player while the first plays (an
effect over music) may fail to open the card if it does not mix: the port
takes that for silence.

**Checked on the PICO-8 port's files (not run):** `Pico8.sh` finds `cubevol`
running (`pidof` sees the wrapper in the box's own PID namespace), copies
`pico8_emu` (612 KB) to the box's 4 MiB `/tmp` and runs it from there; its
`shmget(.., 8, 0666|IPC_CREAT)` attaches the 64-byte segment; it writes
`/dev/fb0` itself (in the box); `cubegm/video_player` is a regular file of
a few hundred bytes (between 1 and 1048576), copied to `/tmp/p8_snd` with its
strings replaced, which still starts `/bin/sh` and runs `aplay` with the
`.wav`; carts are `/mnt/sdcard/roms/pico8/*.p8` (X7 Game's PICO-8 folder;
the port's scan reads only top-level `.p8` files, not sub-folders or
`.p8.png` pictures, which are Picante8's), saves are
`/mnt/sdcard/picoarch/Pico_emu`. It writes each frame with `memcpy` into
the mapped screen, hence the uncached mapping above. **To check on the
console:** the picture, buttons, SELECT/START menu, sound through aplay
(two at once),
write of the framebuffer by the port from inside the box, the 4 MiB of `/tmp`
with a bigger program and its sounds, and FN's Exit Game ending `cubevol`
and the port.

Tests: `tests/sandbox` (the listing, the ids, the box's card view, the mount
points and the refusals), `tests/frontend/ports.sh`, `tests/boot` `t_ports`,
and `tests/ports` (`cubevol` against the readers' sizes, the wrapper's
status and signals, one server at a time, the MIPS build and the install).
## SDL for ports

Read from the ELF headers and strings of the `ports-43` binaries and the
ports' sources (`gweled-port/plat/`): **the native ports do not draw, play
or read buttons through SDL.** All 26 native executables (SDL 1.2, SDL2 and
the ones without SDL alike) use TreeFrogUI's device driver interface:

- **Screen and sound:** `dlopen($TF_DRIVER)`, default
  `/mnt/sdcard/cubegm/driver_sf3500.so`, then `video_drivers_init()` (> 0:
  ready), `video_driver_disp_frame(rgb565, w, h, pitch_bytes)` (a frame of at
  most 640x480, scaled by the driver), `video_driver_deinit()`,
  `sound_driver_init(NULL, 48000, 2)` (>= 0: ready; init, deinit, init at
  start), `sound_driver_playframe(s16, 480)` (10 ms, from the port's own
  audio thread), `sound_driver_deinit()`. 23 executables honour `TF_DRIVER`;
  `blockdude`, `defensemania` and `formido` only open the default path.
- **Buttons:** SysV shared memory, `ftok("/tmp/joy_key", 'a')`, 4 bytes,
  attached by the port (`shmget(key, 4, 0666)`, no `IPC_CREAT`), one bit a
  button: SELECT 0, START 3, UP 4, DOWN 6, RIGHT 5, LEFT 7, L2 8, R2 9,
  L1 10, R1 11, X 12, A 13, B 14, Y 15 (TreeFrogUI's cubevol layout, bits 1
  and 2 unused; `/mnt/sdcard/frogui/keymap.txt` is the card's button map,
  provided for native and launcher-script ports, not libretro ones). SDL key
  codes are not used. The libretro cores
  (ClassiCube, Minecraft PE, ...) get their buttons through libretro's
  input callbacks from RetroArch, not from `joy_key`.
- **SDL** only gives timers, software surfaces, SDL_ttf and SDL_image: the
  ports run it with `SDL_VIDEODRIVER=dummy` (some `fbcon`, only so that
  `SDL_SetVideoMode` succeeds), `SDL_AUDIODRIVER=dummy`, `SDL_NOMOUSE=1`.
- Optional: `/tmp/tfdevice.env` (`TF_DEVICE`, `TF_PRESENT`, `TF_PANEL_W/H`,
  `TF_DRIVER`); unset is fine (`TF_PRESENT=dispframe` or unset; anything
  else only makes the ports log a warning).
- DevilutionX (`diablo`) is the exception that also knows `/dev/fb1` and a
  `driver.so`; it uses the same interface when `TF_DRIVER` is set.

What X7 Game ships for them (`BR2_PACKAGE_X7_PORTS`, package `x7-ports`):

- **`/usr/lib/x7-tfdriver.so`**: the driver interface on X7 Game
  (`br2-external/package/x7-ports/src/x7-tfdriver.c`, Zlib licence since it
  is loaded into the ports' processes). Screen: `/dev/fb0` RGB565, the frame
  scaled to fit with its shape kept (nearest; 2x and 1:1 without lookups;
  320x240 fills the screen, 640x360 is letterboxed), written with sequential
  32-bit stores (the write-combined rule), two pages with `FBIOPAN_DISPLAY`
  where the kernel offers them; frames larger than 640x480 are refused as on
  the SF3500. The framebuffer's mode is put back at `video_driver_deinit`.
  Sound: ALSA `default`, S16 interleaved, 60 ms in the card, `libasound.so.2`
  loaded only when sound starts. Buttons: its constructor creates the
  joy_key segment (or takes over one whose process died) and a thread fills
  it from the pad's event devices (`X7 Game Gamepad` or the raw button
  devices, `ABS_HAT0X/Y` and `BTN_DPAD_*`); FN, volume and power are not
  passed on. The segment is removed when the library is unloaded.
- **`/usr/bin/cubevol`** and **`/usr/share/x7game/tf/video_player`**: the
  button daemon and the sound player of the launcher scripts, which run
  programs a preload cannot reach (`cubevol.c`, `x7-joykey.h`, the pump it
  shares with the library; `video_player`, a `/bin/sh` script around
  `aplay`): "Launcher scripts" above.
- **The libraries, at the ports' sonames, in `/usr/lib`** (nothing else on
  the system has these sonames: no conflict): SDL 1.2.15
  (`libSDL-1.2.so.0`; fbcon off: dummy video, ALSA/OSS audio), SDL_image
  (`libSDL_image-1.2.so.0`, PNG and BMP), SDL_ttf (`libSDL_ttf-2.0.so.0`),
  SDL 2.32.10 (`libSDL2-2.0.so.0`; Buildroot's package with the dummy video
  driver put back, `x7-ports.mk`; no X11, Wayland, KMS/DRM or OpenGL; ALSA;
  its Linux joystick), SDL2_image 2.8 (`libSDL2_image-2.0.so.0`; Buildroot's
  built-in formats and PNG, no JPEG/TIFF/WebP), libpng 1.6 (`libpng16.so.16`,
  `PNG16_0`), zlib (`libz.so.1`), FreeType 2.14 (`libfreetype.so.6`, no
  HarfBuzz, Brotli or bzip2). No SDL2 framebuffer video driver: no port
  would use it. Installed, stripped: SDL 1.2 275 KiB, SDL_image 67 KiB,
  SDL_ttf 67 KiB, SDL2 1347 KiB, SDL2_image 200 KiB, libpng 273 KiB, zlib
  134 KiB, FreeType 747 KiB, `x7-tfdriver.so` 70 KiB: 3179 KiB in all
  (alsa-lib was there already).
- **Bundled copies:** `blockdude`, `defensemania` and `hexahop` ship
  `libSDL_ttf-2.0.so.0` next to the binary (TreeFrogUI has no system copy)
  and their `run.sh` puts the port folder first in `LD_LIBRARY_PATH`. The
  binaries have no RUNPATH: X7 Game's launcher leaves the port folder out of
  the library path, so X7 Game's copy (same soname and API) is used.

What `x7-launch --port` must give a native port (emulator agent):

- `TF_DRIVER=/usr/lib/x7-tfdriver.so` and
  `LD_PRELOAD=/usr/lib/x7-tfdriver.so` (the joy_key segment then exists
  before the port's `main()`, whatever order it initialises in), and
  `/usr/lib/x7-tfdriver.so` bound read-only at
  `/mnt/sdcard/cubegm/driver_sf3500.so` in the box for the three binaries
  that ignore `TF_DRIVER` (a bind keeps the inode: the same loaded copy).
- `SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy SDL_NOMOUSE=1` for every
  native port (the SDL 1.2 ports that say `fbcon` work with dummy: they only
  need `SDL_SetVideoMode` to succeed; dummy audio keeps SDL off the card,
  which `x7-tfdriver.so` holds).
- The screen, the sound card and the pad's event devices in the box,
  including L2 and R2 (ports use them), a writable `/tmp`; best a private
  IPC namespace (`CLONE_NEWIPC`) so that a port killed by SIGTERM leaves no
  4-byte segment behind (the library removes it on a normal exit only).
- Settings from `run.sh` that the ports need and `config.json` does not
  carry (X7 Game never runs `run.sh`): the working directory (`gamedata/`
  for `hcl`, `castleofdemon`, `skifree`, `sorr`), `HOME` (several),
  `VIDEO_DEPTH=16` (`sorr`, `neotron-altitude`), `SF3500_MIX_RATE=44100`
  (`sorr`, `neotron-altitude`), `DOOMWADDIR`, `SKI_ASSETS`, `ZOMBIE_DATA`,
  `PSY_GAMEDATA`, and the loaders some `run.sh` run first (`wadloader`,
  `quakeloader`, the Dead Mobsters and Altitude launchers with their exit
  codes). Not `SF3500_ASPECT` (the X7 screen is 4:3). A per-port table in
  X7 Game, or reading those few lines of `run.sh` as data, is the
  launcher's decision.

Tests (`tests/ports/run-tests.sh`): `x7-tfdriver.so`'s test build driven
the way the ports drive it (a file as the framebuffer, a FIFO as the event
device, the joy_key word read through `ftok`/`shmat`); the MIPS build and
its exports; with `X7_BR_OUT`, `check-needs.sh` checks a built
`output/target` against `port-needs.txt` (every soname, symbol version and
unversioned symbol of the 46 ELF files of `ports-43`, from their headers;
`gen-needs.sh` regenerates it from a new release). On the console:
`tftest --device` (cross-built by the suite) shows colour bars and a square
moved by the D-pad, beeps while A is held, prints the joy_key bits.

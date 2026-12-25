# Apps

The Apps tab is a launcher, not a second desktop. Each entry is a program
that takes the screen through `x7-launch`, exactly the way a game does: the
frontend frees its memory, the program runs, and when it quits the frontend
comes back to this tab. Nothing on the tab runs while another tab is up.

The first entries are RetroArch and PCSX4All, which are already in the
image. They start at their own menu instead of loading content, so the tab
opens the emulator itself, not a game. The File Manager is the third. Apps the user puts on the card sit
alongside them (see "User apps" below).

## Entries

| Entry | Runs | What comes up |
|---|---|---|
| RetroArch | `x7-launch --app retroarch` | RetroArch's RGUI menu, no core and no content |
| PCSX4All | `x7-launch --app pcsx4all` | PCSX4All's main menu (Load game, Core/GPU/SPU settings, Credits, Quit) |
| File Manager | `x7-launch --app files` | a two-pane file manager (below), drawn with libx7ui; never in child mode |

Both calls wait for the AVP memory and write `/share/system/logs/last-game.log`
(`/tmp/x7-system/...` without X7DATA) the same way a game does; the log's
first line says `X7 Game: app <name>`. One emulator at a time still holds:
`x7-launch` refuses to start an app while RetroArch or PCSX4All is running.

### RetroArch

`x7-launch --app retroarch` execs:

    /usr/bin/retroarch --verbose \
        --config /share/system/retroarch/retroarch.cfg \
        --appendconfig /usr/share/x7game/retroarch-fixed.cfg \
        --menu

`--menu` is RetroArch's own "start in the menu without content" option (it is
in v1.22.2's help and argument parser). The core check is skipped in this
mode; the config directories, core options and the defaults check are the
same as for a game.

**The same config file games use.** The menu edits
`/share/system/retroarch/retroarch.cfg`, which is the user's copy the next
game starts with, so a change made here is meant to apply to games. This is
the useful part: the controller, hotkeys, RGUI options and core options can
be set in one place, and a new mapping can be tried in the menu before a
game depends on it. A separate app config would leave two files to maintain
and would hide the settings the user just changed from the games.

The risk is the same file is also the one that can make games unplayable:

- input bindings can be set to `nul` or to the wrong button; the menu still
  opens, but a game may have no working buttons;
- the hotkey (`input_enable_hotkey_btn`) or the exit button can be unbound,
  which leaves the FN menu and FN + START unable to reach RetroArch;
- `audio_device`, `audio_enable` or the video refresh rate can be changed to
  values the console does not have;
- `config_save_on_exit` can be turned off, after which later menu changes
  are silently lost.

`retroarch-fixed.cfg` still wins for the parts that must be right (drivers,
directories, RGUI's A/B order, no updater), and `x7-launch` still replaces a
config whose `input_player1_a_btn` or `input_exit_emulator_btn` line is
missing or empty. That check catches a truncated file, not a wrong value:
`input_player1_a_btn = "nul"` passes it.

**Reset: `x7-launch --reset-config retroarch`.** This is what the tab's
"Reset RetroArch settings" action will call; nothing else is needed. It
moves `/share/system/retroarch/retroarch.cfg` to `retroarch.cfg.old`,
replacing an older backup, and the next game or app copies
`/usr/share/x7game/retroarch.cfg` again through the repair path above. It
exits 0 when the file was moved (or when there was none, so the defaults
were already in use), 1 when the move failed, 2 on bad usage and 4 when an
emulator is running (it touches nothing then). The outcome goes to stdout
and to the same `last-game.log`. The reset is not done while RetroArch runs
because RetroArch would write its in-memory settings back over the file when
it quits.

Only `retroarch.cfg` is reset. Core options are per-core performance and
compatibility choices made while playing, and remaps are per-game or
per-core button layouts; neither is where a broken controller, hotkey or
audio setting from this menu lives, and wiping them would throw away work
the reset was not asked to touch. If a bad remap ever turns out to be the
cause, it needs its own "Reset remaps" action, not a wider reset here.

The image-update path is separate and already exists: a new
`retroarch-defaults.version` replaces the user's copy once, keeping the old
one as `.old`. The 1 -> 2 step is an exception: it only sets
`video_scale_integer = "true"` (and adds `video_smooth = "false"` if the key
is missing) in the existing file, so a menu setting is not lost to turn on
integer scaling. Every other version jump still does the full reset.

**Picture scaling per system.** `retroarch-fixed.cfg` pins the console's
integer default (`video_scale_integer = "true"`, `video_smooth = "false"`):
as the first appended file it keeps RetroArch's save-on-exit from carrying
one game's scaling into the next. For a game in a small, non-4:3 system
folder (`gba`, `gb`, `gbc`, `gamegear`, `ngp`, `ngpc`, `wswan`, `wswanc`,
`lynx`, `pico8`, also when the game is in a sub-folder of it) `x7-launch`
writes `/run/x7-scale.cfg` (`video_scale_integer = "false"`,
`video_smooth = "true"`: x7fb's sharp-bilinear scaling) and appends it
right after `retroarch-fixed.cfg`; for any other game started in
RetroArch, and for the RetroArch app, it removes that file. A game's or
core's override saved in RetroArch's menu (Quick Menu > Overrides) is
loaded after the appended files and wins, so whole-number scaling can be kept for one game or one
core that way; the scaling entries in RetroArch's Video menu without an
override last for the running session only (the pinned default and
`/run/x7-scale.cfg` win at the next start). The **Filter Type** row in
that menu (Sharp-bilinear, the default, or Bilinear) changes how the GMA
does that scaling: Bilinear drops the prescale and filters the whole
enlargement. Neither the pinned config nor `/run/x7-scale.cfg` sets the
key, so a menu choice is saved in RetroArch's own config on exit and
stays for later games; an override that sets it wins. It is not saved while
an override is active, in a libretro port or in child mode. See
docs/HARDWARE.md for the driver side and docs/USER-GUIDE.md for the menu
steps.

### PCSX4All

`x7-launch --app pcsx4all` execs `/usr/bin/pcsx4all` with no arguments.
Its `main()` takes `argc < 2` as "no disc" and calls `SelectGame()`, the
main menu. "Load game" opens the file browser in `Config.LastDir`, which is
`/share/roms/psx` on a normal card (then `/share/roms`, `/share`, `$HOME`,
`/` if that folder is missing). The browser updates `LastDir` to the folder
the user picked, and it is saved in `/share/system/pcsx4all/pcsx4all.cfg`,
so the next visit starts where the last one ended. Picking a game there
starts it normally; the PS1 game menu and the frontend's FN menu then
behave as after a game started from the Games tab.

The same config holds the core, GPU and SPU settings the games use, so an
app visit can change them for every game. Each settings page has "Restore
defaults", and deleting `pcsx4all.cfg` is harmless, so a separate reset
action is not needed now.

**Leaving:** "Quit" is the way out; it exits the process, and the frontend
returns to the Apps tab. **B is not a second Quit**: in the main menu it
returns from the menu into the emulator loop, which either exits (HLE BIOS
on) or boots the PlayStation BIOS screen when HLE is off. From there FN
still belongs to the frontend when `X7_EXTERNAL_MENU=1`, so "Exit App" in
the FN menu is the way out. The hint should say "Quit", not "B back", on
this screen.

### File Manager

`x7-launch --app files` execs `/usr/bin/x7-files` (`files.app`, `Order=30`).
It is a program of our own (`x7files.c`, GPL-3.0-or-later; nothing of
DinguxCommander's code), drawn entirely with libx7ui: it follows the theme,
the accent and the language, and mirrors for right to left. It runs as root,
so it sees the whole system, and it is guarded in three ways:

- **Where it may go.** It starts at `/share` (X7DATA). Going anywhere that
  *resolves* (realpath: `..` and links count) outside `/share` asks the
  console's PIN, once per run, through `security.c` (the same PBKDF2 file,
  the same cool-down after wrong tries) with the same digit wheel the
  frontend's PIN pages use. With no PIN set it never leaves
  `/share`: "System files / Set a PIN in Settings to open X7 Game's own
  files." A security file that cannot be read counts as a PIN that cannot be
  verified: refused.
- **No shell.** Every operation is a system call (`fileops.c`: fd-relative,
  `O_NOFOLLOW`, device and inode checked again after each step). Never
  `system()`, `popen()` or a command line, so a file name is only ever a
  name. A link is copied or deleted as a link and never followed. A folder
  cannot be copied into itself, a folder is never replaced by a file (or the
  reverse), a half-written copy is removed after an error or a cancel.
- **The running system is read-only.** The PIN opens every folder, but
  `/proc`, `/sys`, `/dev`, `/run` and the like (by the mount's file system
  type, not the name) take no change and give nothing to copy or
  measure; and a change on the boot partition (`/boot`) asks a second time
  that the console might not start afterwards (docs/SECURITY.md 4.1a).
  A folder on a file system mounted read-only (the root, for one) takes no
  write either: it says "This folder is read-only" once, up front, instead
  of failing on every file.
- **Never in child mode.** `x7-launch --app files` refuses it (exit 6, as
  for the emulators), the Apps tab does not show it, and the program checks
  once more itself (`sec_child_on()`).

If `/share` is not mounted, or a PC has the card (`/run/x7-usb-transfer`),
it says so; with a PIN it offers to start at `/`, without one it quits.

Buttons: D-pad up/down move, left/right change the active panel, L1/R1 a
page, **A** opens a folder (`..` goes up; on a file it asks View or
Details), **B** goes up, **X** acts on the marked items (or the one
highlighted): Copy, Move, Rename, Delete (asks, No focused) and Size;
**Y** is the menu (Mark all, Mark none, New folder, Disk info, Quit),
**SELECT** marks and moves down, **START** opens the highlighted folder in
the other panel. There is no Execute. Delete asks first (No focused; a
folder is said to go with everything in it), without counting the tree,
then shows progress and B cancels it. The copy shows progress, B cancels
it, and a name that is there asks Overwrite / Skip / Cancel (also
"Overwrite all" and "Skip all" for a batch; a folder is merged into).

The program is also in the lists of what counts as a running game: `x7-launch`'s
"one at a time" rule, S90x7games' power-off kill, and x7-hwmon's FN menu,
overlay pill and sleep rule (the program name `x7-files`).

### User apps

A user app is a folder the user copies onto the card:
`/share/apps/<id>/app.conf` (that is `X7DATA/apps/<id>/` on a PC), with its
data in `/share/appdata/<id>/`. [MAKING-APPS.md](MAKING-APPS.md) is the
maker's guide to the manifest and the box; this is the tab's side of it.

**How they appear.** `apps_init()` reads the built-in `.app` files first,
then walks `/share/apps/*/app.conf`. It runs at start-up and again every
time the Apps tab is entered, so copying a folder onto the card is the
install: the app appears the next time the tab is opened, with no restart
and no frontend rebuild. A folder that fails the scan is skipped with one
line on stderr, never a broken tab: the id is not a plain
`[a-z][a-z0-9._-]` name, `Id` is not the folder name, `app.conf` is a link,
not a regular file or over 8 KiB, a key is over 32 bytes, `Name` is missing
or over 64 bytes, `Entry` is not a plain relative path, or `Args` is over
4 words of 256 bytes. `x7-launch` checks the same caps again at launch.
`Name.<lang>` is the tile's label when it matches the UI language;
`Icon=<stem>` loads `<stem>.x7i` (the themed mask) and `IconColor=<stem>`
loads `<stem>.x7c` instead; a missing, unreadable or damaged icon falls
back to a tile with the app's first letter. An app with `Root=ask`
carries the `ROOT` chip on its tile. Card apps carry order 1000 in the
scan, so in the default order they follow the built-ins (by name, then
`<id>/app.conf`); the Y name sort interleaves everything.

**Launching.** A on the tile, X > Open, or Settings > Apps > Open all end
at `x7-launch --userapp <id>`, through the same `start_app()` path as a
built-in: memory freed, black frame, the launcher waits for the AVP
memory and writes `last-game.log` (`X7 Game: user app <id>`), and quitting
returns to this tab. `x7-launch` writes the id to `/run/x7-emu.app` (so
the FN menu is the short Continue / Exit App one) and the box's pid to
`/run/x7-app.pid`; it refuses to start while a game, emulator or another
card app is already running. In child mode a card app follows the same
Block / Allow lists as a built-in (RetroArch and PCSX4All are never
available there), the tab goes when nothing is visible, the first-start
prompt never shows, and a root grant never takes effect.

**Permissions and the first start.** The manifest's `Permissions=` is what
the app asks for; what it gets is that list cut down to the grants in
`/boot/x7game/apps/<id>.perms`, which the frontend writes (temp + rename,
a link there is refused) and `x7-launch` reads as the authority. On the
first start outside child mode - the manifest asks for something and no
`.perms` file exists yet - a prompt hosted on this tab asks "Choose what
this app may do.": one switch per asked permission, storage switches
reveal an Access choice of Read only / Read and write (read-only is the
default), and `network` / `background` are notes, not switches (there is
no network, and an app runs only while it is on the screen). **Allow**
writes the rows as grants and launches the app. **Cancel** (the row, or B)
writes only `asked=1`, grants nothing and launches nothing; the next
start goes straight through. If that cannot be written, the file is removed
and the next start asks again; if it cannot be removed either, "Could not
save the setting" shows, the file stays, and with it what a switch had turned
on, and the prompt may not come back. An app that asks for nothing is never
prompted. Turning child mode on while the prompt is still waiting
cancels it, as Cancel does: the app is not asked again, and its
permissions can be given later in Settings > Apps > the app >
Permissions. Open on the app's Settings > Apps page is the same gate:
with the prompt unanswered it switches to the Apps tab, where the
prompt shows.

Root goes through two more steps. Turning on Full control (the root row,
present only when the manifest has `Root=ask`) opens a confirmation -
"<Name> wants full control of this console", the three warning lines,
Cancel focused first. Granting there brings the PIN wheel up when a PIN
is set, or a second "Grant full control..." confirmation when there is
none; B or Cancel at either step writes `root=refused`. A grant writes
`root=1`, `root_author=` (the SHA-256 fingerprint of the app's Id,
Author, Entry, Version, Args and folder contents - see
[APP-PLATFORM.md](APP-PLATFORM.md) 2.6/2.7) and `root_at=`. Any change to
the app, or child mode, makes `x7-launch` run it boxed again.

**Managing them** is Settings > Apps (in the Settings list after
Customization, before Security). The list shows every app in tab order -
32 px icon, name, `Version · Author`, and the total size at the right,
filled in a slice at a time behind a "Calculating..." placeholder. A
opens the app's page: the header (icon, name, `Version · Author` and the
card app's `Description`), then the action band (Open, Force stop,
Uninstall; a built-in has two cells, Open and Force stop), Permissions,
Storage & cache (card apps only), Show in child mode, and Uninstall as
the last row (built-ins show "Part of X7 Game" instead). Show in child
mode is a switch: changing it saves the rule at once. The two built-in
emulators show it disabled, "Not available in child mode".

- **Force stop** is enabled only while an app is running (a live box in
  `/run/x7-app.pid`, started from the USB shell - Settings cannot be
  reached while the frontend itself is waiting on an app it launched).
  It sends SIGTERM to the app's process group, SIGKILL after 3 s if the
  group ignored it, and removes the pid file.
- **Permissions** is the same switch list as the first-start prompt,
  live (read-only rows in child mode). Turning Full control off revokes
  it at once; turning it on goes through the same confirm-and-PIN gate.
- **Storage & cache** is a card app's row only (a built-in has no app or
  data folder, so no row): it shows both folder sizes - the app's in
  `/share/apps/<id>`, its data in `/share/appdata/<id>`, allocated blocks
  counted without following links or leaving the folder's device. A opens
  the Clear data confirmation (Cancel first): it deletes only the data
  folder, makes it again, and toasts what was freed. There is no Clear
  cache row; there is no cache convention to clear.
- **Uninstall** asks first ("Uninstall <Name>?"), with one checkbox,
  "Keep <size> of app data." It is unchecked by default, and unchecked
  deletes the data too: the app folder, its `.perms` file and
  `/share/appdata/<id>` all go. Tick it (A) to keep the data. The Apps tab
  is rescanned, so the tile goes at once.

### Getting back

Quitting returns to the frontend exactly like a game: the frontend is
waiting on the child that `x7-launch` exec'd, then reopens the display,
polls the pad at the normal rate, syncs the card and runs the return
animation. The Apps tab is where the user left it.

The FN in-game menu works inside an app, because it is the same stopped
emulator and the same command FIFO. **In an app it will show only Continue
and Exit App** (decided): there is no content to save, load or cheat on, and
a native menu during the native menu has nothing to do. "Exit App" sends
SIGTERM, the same clean exit a game gets; RetroArch saves its config and
PCSX4All saves its settings.

`x7-launch` writes the app's id to `/run/x7-emu.app` at app start (a game
launch leaves it absent; the next launch removes it). The id is the name in
the `.app` file (for example `retroarch`), not the displayed `Name`; the
frontend maps it through the entry files to get the label. The frontend
reads this file to pick the short menu and the label, and removes it
after the child exits; the next launch's clean-up is the fallback
if it does not (for example after a crash). The hidden pages would otherwise
degrade as follows: Save / Load find no `/run/x7-emu.info` ("Not available
yet"), Cheats find an empty `/run/x7-emu.cheats`, and Native Menu's
`MENU_TOGGLE` closes RetroArch's already open menu into the dummy core's
blank frame. The command channels stay harmless: RetroArch receives nothing
when the info files are missing, and PCSX4All only reads commands while its
game menu is open or a game is running.

### Save profiles (child mode)

The frontend sets `X7_SAVE_PROFILE=child` in `x7-launch`'s environment
for a child-mode launch (games and apps). `x7-launch`
reads it once and then removes it from the environment:

- a plain word of 1-16 characters from `[a-z0-9]` is a profile;
- anything else is ignored: the variable is removed from the emulator's
  environment and the normal folders are used, exactly as without it.

With a profile, the parent's saves are never read or written. The folders
mirror the normal tree one level down (shown for `child`; another word uses
`saves-<word>` the same way):

| What | Normal | Child mode |
|---|---|---|
| RetroArch battery saves | `/share/saves` | `/share/saves-child` |
| RetroArch save states | `/share/saves` | `/share/saves-child` |
| RetroArch screenshots | `/share/screenshots` | `/share/saves-child/screenshots` |
| PCSX4All memory cards | `/share/saves/psx/memcards` | `/share/saves-child/psx/memcards` |
| PCSX4All save states | `/share/saves/psx/states` | `/share/saves-child/psx/states` |

When X7DATA is not mounted, the same tree is under
`/tmp/x7-system/saves-child`. BIOS, cheats, the emulator config, core
options and the game lists stay shared.

How it is applied:

- **RetroArch:** `x7-launch` creates the folders and writes
  `/run/x7-profile.cfg` with `savefile_directory`, `savestate_directory` and
  `screenshot_directory`. It is passed as a second append config after the
  fixed one, `--appendconfig "/usr/share/x7game/retroarch-fixed.cfg|/run/x7-profile.cfg"`
  (RetroArch accepts several paths separated by `|`, and the later file
  wins), so it also overrides an edited `savefile_directory` in the user's
  config for this launch.
- **PCSX4All:** the same tree is exported as
  `PCSX4ALL_SAVE_DIR=/share/saves-child/psx` (its default is
  `/share/saves/psx`), with `memcards/` and `states/` under it.

The first line of `last-game.log` names the profile, for example
`X7 Game: fceumm: /share/roms/nes/game.nes (save profile child)`. If the
folders or `/run/x7-profile.cfg` cannot be made, the launch stops with exit
3 instead of falling back to the parent's folders.

## The tab

A grid, like a small app drawer, because the icons were drawn for one and
up to six entries fit without a scroll:

- 3 columns x 2 rows under the header, above the hint bar; tiles about
  180 x 150 px, about 20 px apart, starting around y = 70;
- a 64 px icon at the top of each tile, the name below it in the normal
  list text size, and the focused tile highlighted the way list rows are;
- D-pad moves the focus, A starts the focused app, L1/R1 still change tabs;
- X opens the focused app's options: **Open**, **App Info**, **Uninstall**
  (card apps only), and **Reset RetroArch settings** (RetroArch only).
  **App Info** closes the panel and opens the app's page in
  Settings > Apps, with the Apps list below it (B goes back there). In
  child mode **App Info** and **Uninstall** are absent: Settings is
  hidden, and that page is the parent's;
- the launch animation, black frame and memory wait are the game path's;
  no state file is written and the Games tab's remembered selection is left
  alone;
- an app that fails to start (missing binary, another emulator running)
  comes back to the tab with the usual toast, from `launch_msg`'s path.

With only working entries listed there is no empty tile. A missing icon
falls back to a plain tile with the app's first letter, so adding an entry
cannot leave a hole.

### Icons

The six app icons are in `assets/icons/`: `retroarch.svg`, `pcsx4all.svg`,
`music.svg`, `video.svg`, `ebook.svg`, `photos.svg`, plus `mkicons.py`
(which writes them) and `README.md`. Each is one `<path>` on a 48 x 48
`viewBox`, single colour `#A596E7` (the frontend accent, exact in RGB565),
with cut-outs as holes (`fill-rule="evenodd"`), no strokes, gradients,
masks or transforms, so the frontend's mask rasteriser can draw them. They
are original drawings, not existing logos.

The RetroArch and PCSX4All masks are baked into `icons_data.h`
(`ICON_APP_RETROARCH` / `ICON_APP_PCSX4ALL`) and drawn by the tab; the
other four wait for their built-in apps. Card apps do not use baked
icons: their `.x7i` / `.x7c` files are read from the app's own folder at
run time (see "User apps" above).

### Entry data

One file per app under `/usr/share/x7game/apps/` in the board overlay, read
at start-up, with **no C table of apps**. Adding an app means adding a file
(and its icon), not rebuilding the frontend. The two current files are
`br2-external/board/r36sx/overlay/usr/share/x7game/apps/retroarch.app` and
`.../pcsx4all.app`:

    # /usr/share/x7game/apps/retroarch.app
    Name=RetroArch
    Icon=retroarch
    Order=10
    Exec=--app retroarch

    # /usr/share/x7game/apps/pcsx4all.app
    Name=PCSX4All
    Icon=pcsx4all
    Order=20
    Exec=--app pcsx4all

The format, final:

- **Required:** `Name`, the label; and `Exec`, the arguments for the
  launcher. A file missing either is skipped (not shown, no error).
- **Optional:** `Icon`, the file stem of an icon (`retroarch` for
  `assets/icons/retroarch.svg`, no path and no extension); a missing or
  unknown name falls back to a plain tile with the app's first letter.
  `Order`, a positive decimal integer, lower first; missing or unparseable
  means 1000.
- **Sorting:** `Order` ascending, ties by `Name` case-insensitively, then by
  file name, so the result does not depend on directory order.
- **Exec:** split on whitespace into arguments and appended to
  `/usr/bin/x7-launch`. The frontend always adds the launcher itself, so a
  file cannot start an arbitrary program or skip the memory handling, and
  there is no shell, globbing or quoting. Today every entry is `--app <name>`;
  if an argument ever needs a space, define quoting then.
- **Lines:** UTF-8 `Key=Value`. Leading and trailing whitespace around the
  key and value is trimmed, values are used as-is (no quotes). A line whose
  first non-blank character is `#` is a comment; blank lines are ignored.
  Unknown keys are ignored. A line with no `=` is ignored. If a key repeats,
  the last one wins. There are no continuations or sections; a value is one
  line.
- The frontend tolerates the directory being absent (then the tab is empty)
  and a malformed file (skip its bad lines, keep the rest of the file and
  the other files).
- The read-only squashfs means these files change only with an image
  update. A user-added app is not a `.app` file at all: it is a folder in
  `/share/apps/<id>/` with an `app.conf` (see "User apps" above).

The table in C is the alternative and is rejected: every new app would need
a frontend rebuild and a second place to keep the icon name, and the tab's
data would live away from the image that installs the app.

### Future apps

Music, Video, Photos and E-Book are not in the image yet. **Decided: they
stay hidden until they run.** There is no "Coming soon" tile: a launcher
that shows tiles which do nothing teaches the user that the tab is broken,
and a second tile state would need extra drawing and input handling for no
benefit. The icon files are ready, so adding a built-in app later is one
`.app` file (plus, for now, an app name in `x7-launch`), with no change to
the tab's C code; a built-in app appears only when its `.app` file ships
in the image. (Card apps are the other way in - see "User apps" above.)

## Not decided here

- The exact tile metrics and focus look, which belong with the rest of the
  frontend's visual work.

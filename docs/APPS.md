# Apps

The Apps tab is a launcher, not a second desktop. Each entry is a program
that takes the screen through `x7-launch`, exactly the way a game does: the
frontend frees its memory, the program runs, and when it quits the frontend
comes back to this tab. Nothing on the tab runs while another tab is up.

The first entries are RetroArch and PCSX4All, which are already in the
image. They start at their own menu instead of loading content, so the tab
opens the emulator itself, not a game.

## Entries

| Entry | Runs | What comes up |
|---|---|---|
| RetroArch | `x7-launch --app retroarch` | RetroArch's RGUI menu, no core and no content |
| PCSX4All | `x7-launch --app pcsx4all` | PCSX4All's main menu (Load game, Core/GPU/SPU settings, Credits, Quit) |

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
one as `.old`.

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
**will** read this file to pick the short menu and the label, and will
remove it after the child exits; the next launch's clean-up is the fallback
if it does not (for example after a crash). The hidden pages would otherwise
degrade as follows: Save / Load find no `/run/x7-emu.info` ("Not available
yet"), Cheats find an empty `/run/x7-emu.cheats`, and Native Menu's
`MENU_TOGGLE` closes RetroArch's already open menu into the dummy core's
blank frame. The command channels stay harmless: RetroArch receives nothing
when the info files are missing, and PCSX4All only reads commands while its
game menu is open or a game is running.

### Save profiles (child mode)

The frontend will set `X7_SAVE_PROFILE=child` in `x7-launch`'s environment
for a child-mode launch (games and apps; it doesn't send it yet). `x7-launch`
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

They are source art only today: `icons_data.h` has the Settings icons
(battery, storage, display, ...), not these. The Apps tab work needs the two
needed icons (RetroArch, PCSX4All) rasterised to alpha masks and added to
`icon_id` / `icons_data.h`; the other four wait for their apps.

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
  update; a user-added app is a later question.

The table in C is the alternative and is rejected: every new app would need
a frontend rebuild and a second place to keep the icon name, and the tab's
data would live away from the image that installs the app.

### Future apps

Music, Video, Photos and E-Book are not in the image yet. **Decided: they
stay hidden until they run.** There is no "Coming soon" tile: a launcher
that shows tiles which do nothing teaches the user that the tab is broken,
and a second tile state would need extra drawing and input handling for no
benefit. The icon files are ready, so adding an app later is one `.app` file
(plus, for now, an app name in `x7-launch`), with no change to the tab's C
code. An app appears only when its `.app` file ships in the image.

## Not decided here

- Whether the frontend adds a separate child function for apps or extends
  `exec_game()` to take `--app <name>`; either keeps `X7_EXTERNAL_MENU=1`.
- The exact tile metrics and focus look, which belong with the rest of the
  frontend's visual work.

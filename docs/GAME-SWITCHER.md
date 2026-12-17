# Game Switcher and power resume

Status: **being built** (design by the lead; the owners fill in the parts
marked for them and keep this file true).

Two features, each with its own switch in Settings > System:

- **Game Switcher** (`game_switcher`, default on). Hold **FN** on the Home
  screen: the Game Switcher comes up over Home, with the games that have a
  saved position floating as framed 3D pictures of where you left them
  (the newest first). Left/Right move, **A** picks one: its cartridge slides
  out of the picture and into the console (the usual launch animation), and
  the game goes on from that position. **B** closes it (Home as before).
  In a game, **hold FN for 3 seconds**: the
  position is saved (state + picture), the game ends cleanly (its in-game
  save written as Exit Game does) and the Game Switcher opens with that
  game first. **Exit Game** in the FN menu leaves the game as before and
  does **not** save a position; it removes the game's old position, so the
  switcher never offers a stale one.
- **Resume after power off** (`power_resume`, default on). **POWER** while a
  game runs saves the position (as the FN hold does) and marks it for the
  next start, then switches off as before. The next start, once the
  start-up lock (PIN) is passed, goes straight back into that game at that
  position. One try only: the marker is removed before the game starts.

Neither works for user apps (Apps tab; no state to save) or in the text
list's repair mode. Child mode: the switcher shows only games child mode
allows; a blocked game's position is skipped, not deleted; the play-time
limit applies as for any launch (an over-limit game is not resumed).

## Files

All under X7DATA (`/share` on the console; the frontend through
`path_of()`), folder `system/positions/`:

- `<key>.pos` - the record, text, one `key=value` per line:
  `profile=main|child`, `folder=<the game's folder, as launch.c names it>`,
  `entry=<the game's entry>`, `saved=<epoch seconds>`. Written to a temp
  name, fsynced, renamed.
- **Profiles.** In child mode the emulators keep their saves and states in
  the child profile (`saves-child/`, x7-launch), so slot 99 there is not
  the normal profile's slot 99. A position therefore belongs to one
  profile: `main` (child mode off) or `child` (child mode on), part of its
  key and its record. The switcher lists only the current profile's
  positions; Exit Game clears only the current profile's; a boot marker of
  the other profile is not resumed (it is removed, unused).
- `<key>.x7th` - the picture: 4 bytes `X7TH`, u16 width, u16 height (little
  endian), then width*height RGB565 pixels (little endian), row by row.
  **It keeps the game's aspect ratio**, fitted inside 320x240 (the larger
  side reaches the bound): with kernel patch 0019's hardware scaler on
  (`scale` = "W H ..."), the frame is the top-left W x H of the page and
  the picture has W:H (a GBA's 240x160 becomes 320x213, a Game Boy's
  160x144 becomes 266x240); with the scaler off the whole 640x480 page is
  the frame, 4:3, so 320x240. Width and height are each at least 16. Same
  temp/rename rule. The switcher sizes each picture frame to the picture's
  width:height (the frame model stretches, docs below).
- `boot-resume` - the boot marker: one line, the key. Written only by
  `x7-position save --boot`.
- `<key>` = 16 lower-case hex digits: FNV-1a 64 of
  `profile "\n" folder "\n" entry` (profile `main` or `child`).

The state itself is the emulator's own slot **99** (`SAVE_STATE_SLOT 99` /
`LOAD_STATE_SLOT 99` on the command channel, both RetroArch and PCSX4All),
in the game's usual save folder. Slot 99 is never listed by the FN menu's
Save/Load pages.

## Who does what

- `x7-position` (C, package x7-hwmon, installed to /usr/libexec): the only
  writer of a position.
  - The profile is an option on both commands: `--profile main|child`
    (default `main`), before the folder.
  - `x7-position save [--profile P] [--wait-ms N] <folder> <entry> [--boot]`: captures the visible
    frame (/dev/fb0, the page shown; patch 0020 flips pages), asks the
    running emulator to save slot 99 through `/run/x7-emu.cmd`, waits for
    the save's result (RetroArch's `last=save 99 ok|fail` in `x7-emu.info`,
    or - PCSX4All reports none - its state file's change; at most 10 s),
    then writes the picture and the record (record last: a record is never
    without its state). `--boot` also writes `boot-resume`. Exit 0 saved;
    1 no game running / the save failed (nothing written); 2 usage.
    `--wait-ms N` (100..10000) shortens the wait for the state (x7-hwmon
    gives it 3000). A game whose emulator cannot save states - no `state=`
    line in `x7-emu.info`, whichever emulator - fails at once (exit 1),
    without a command sent. A state file that disappears while waiting is
    a failure, not a change. The temporary files are made new (removed,
    then `O_EXCL|O_NOFOLLOW`): a planted link is not followed.
  - `x7-position clear [--profile P] <folder> <entry>`: removes the record, the picture
    and a boot marker naming it (another game's marker stays). Exit 0
    (also when there was nothing to remove), 1 if a file could not be
    removed, 2 usage.
  - The picture is read before the save is asked for (the screen is the
    moment of the call), the state is waited for second, and the picture
    and then the record are written only after the state is there; a save
    that fails or does not answer in 10 s writes nothing. Slot 99 is
    accepted by RetroArch's channel (0..999) and PCSX4All's (0..99, patch
    0008). A folder or entry that is empty, longer than 255 bytes or holds
    a control character is a usage error (2).
  - For tests only (compiled in only with `-DX7P_TEST`, never in the
    release binary, which ignores them): `X7P_DATA`, `X7P_FB` (a plain file
    for /dev/fb0, with `X7P_YOFFSET` the page's first row), `X7P_SCALE`,
    `X7P_EMU_CMD`, `X7P_EMU_INFO`, `X7P_WAIT_MS`.
- x7-hwmon (POWER): when `/run/x7-power-resume` exists while a game runs,
  runs `x7-position save --profile "$profile" --wait-ms 3000 "$folder"
  "$entry" --boot`
  (folder line 1, entry line 2, profile line 3 of that file; a missing or
  unknown profile line means no save) before the usual game flush and
  power-off. **POWER must never cost the game's own save:** the position
  is skipped (not waited for) when the emulator cannot save states (no
  state= line in x7-emu.info), when the game is stopped by something other
  than hwmon (the FN menu is up: the frontend also removes the run file
  while its menu is open), and on the critical-battery power-off; the
  screen goes dark (backlight off, before the save: the picture is read
  from the frame buffer's memory, which the backlight does not touch) as
  soon as the press is taken, so nobody holds POWER on into the hardware
  cut-off at 7 s. The whole position step is bounded at 4 s (under 5):
  `x7-position` is told to give up after 3 s and is killed at 4 s; a save
  that hangs costs only the position, and the console switches off
  anyway. A game paused in standby is continued (SIGCONT) first, so it
  can read the command. The Auto-sleep power-off saves a position as POWER
  does; the critical-battery one never does. A missing or damaged file (empty line, control
  character, over 255 bytes) means no save. Without the file, POWER is
  exactly as before.
- Frontend `launch.c`: writes `/run/x7-power-resume` (folder, entry,
  profile) when a game starts and `power_resume` is on, removes it when the
  game ends, while the FN menu is open, at start-up and before an app;
  passes `--profile` to `x7-position save`;
  watches FN in the game's wait loop: FN held alone for 3 s (no other
  button) and `game_switcher` on -> runs `x7-position save`, ends the game
  as Exit Game does, and on the way back opens the switcher
  (`switcher_open()`); `launch_position()` starts a game and loads slot 99
  once the emulator is up (as the play-time resume loads its state);
  `launch_boot_resume()` at start-up. `ingame.c`: Exit Game calls
  `positions_clear()`.
- Frontend `positions.c` (read side), `switcher.c` (the UI, Home's FN
  hold), `input.c` (FN on Home), Settings > System rows for both switches.
- The picture frame: a code-built model like the consoles
  (`assets/models/src/frame_switcher.py` writes `assets/models/switcher/
  frame.obj` + `.mtl` + `.json`, the conventions of assets/models/README.md).
  It is made to stretch: its `.json` names the vertices that move with the
  opening's width and height (corners keep their shape, the four rails
  lengthen) and gives the opening's corners, where the switcher draws the
  picture. Built for a 4:3 opening; any width:height from 1:2 to 2:1 must
  look right.

## The log

The frontend's stderr is on tty1, under the picture, so nothing it says
about the FN hold is ever seen. `/share/system/logs/switcher.log` (X7DATA;
`system/logs/switcher.log` on the card) gets one line per event, appended by
the frontend, `x7-position` (also when x7-hwmon starts it) and, for the
power-off, the events log (`/run/x7-events.log`). Line format:
`YYYY-MM-DD HH:MM:SS up=<s>.<d> <frontend|x7-position>: <text>`. The file is
cut to its last 32 KiB when it passes 48 KiB, and every failure of the log
itself (read-only or full card) is ignored. `x7-bugreport` includes its tail
("game switcher log").

What a hold in a game writes, in order: `game started: ... (watching the
devices)`, `FN down. events: ...; key state: ...` (which device reports FN,
and which other key on which device if any), `FN with another key` (no hold),
`FN held but not acted on: <why>`, `FN held alone for 3000 ms: the hold is
complete`, `skipped: <why>`, `x7-position save ...: exit N after T ms`,
`saved: picture ...` or `FAILED: <why>` (from x7-position), `the game is
asked to quit`, `back from the game ...`, `switcher is open` or `did NOT open`.
The FN hold is decided by the events (input.c's watch, which the tap of FN
uses too); the key bitmap (EVIOCGKEY) is only a second opinion that FN is
down, and its readings are logged.
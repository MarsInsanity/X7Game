# Game Switcher and power resume

Status: **being built** (design by the lead; the owners fill in the parts
marked for them and keep this file true).

Two features, each with its own switch in Settings > System:

- **Game Switcher** (`game_switcher`, default on). Hold **FN** on the Home
  screen: the Game Switcher comes up over Home, with the games that have a
  saved position floating as framed 3D pictures of where you left them
  (the newest first; `gs_games`, Settings > System > "Games in the switcher",
  says how many at most: 5 to 100, 20 by default). Left/Right move, **A**
  picks one: the frames drop off
  the screen while its cartridge pops up out of the frame, then goes
  into the console (the usual launch animation), and the game goes on from
  that position. **Y** removes the focused one after asking (not in child
  mode). **B** closes it (Home as before). See "The switcher's UI" below.
  In a game, **hold FN** (`gs_hold_ms`, Settings > System > "Hold FN for",
  0.5 s to 5 s in half seconds, 3 s by default; a tap of FN, which opens the
  FN menu, is always shorter than the hold - input.c's tap window is 700 ms,
  or just under the hold time when that is shorter): the position is saved
  (state + picture), the game ends cleanly (its in-game save written as
  Exit Game does), the console plays the return every game ends with (the
  stage, the CRT, their sounds) and, where the Game page would come back,
  the Game Switcher arrives instead, with that game first: its cartridge
  drops back behind its picture as the frames rise into place (one
  transition, see "The switcher's UI"). **Exit Game** in the FN menu leaves the game as
  before and does **not** save a position; it removes the game's old
  position, so the switcher never offers a stale one. For a game opened from
  the switcher, Exit Game (and an Exit from the emulator's own menu) keeps
  the position it was opened with instead of clearing or replacing it, and
  the way back ends in the switcher on that game.
- **Any start resumes a position** (as SpruceOS's auto save does). A game
  that has a position of the current profile and is started from the Games
  tab, a search or the text list (not only from the switcher) loads slot 99
  once the emulator is up, with the toast "Continuing where you left off"
  (not when the play-time limit's own state is waiting - that one wins - nor
  with the Game Switcher off). Exit Game removes the position, so the next
  start is fresh. The in-game Load pages work as ever after the resume.
  A start that does not load the position (a safe start, the Game Switcher
  off, the time's-up state, a record or mark the card does not give) marks
  it `.stale` too: what is saved from then on is newer.
  **A position is used once:** as soon as the frontend has sent
  `LOAD_STATE_SLOT 99` it marks the record `.stale`, on the card (a crash or
  a flat battery never reaches the game's end). From then on a plain start
  and the boot resume leave its state 99 alone, so it cannot go over the
  player's later in-game saves (a core's state can carry SRAM). The record,
  picture and state stay: the switcher still offers the game and an explicit
  pick still loads it - also after the emulator's own menu (RetroArch's Quit,
  PCSX4All's Exit), a crash or a kill, none of which writes a fresh one. The
  next FN hold's save (or POWER) replaces the state and picture and clears
  the mark; Exit Game on a game not opened from the switcher, or Y there,
  removes the entry. Only when the mark cannot be written is the position
  dropped instead, with any old boot marker that names it (the mark made
  again at the game's end never drops a fresh save or a boot-resume-named
  record). When
  the play-time state is loaded instead, that one is newer and wins: the
  position is removed (`positions_clear()`; the state file stays). Nothing is
  cleared when a game merely ends (at a power-off the game ends before the
  frontend's SIGTERM, and what POWER wrote must stay).
- **Until the place is loaded nothing writes over it.** The frontend waits
  for `x7-emu.info` however long the emulator takes (a Neo Geo game's first
  start is over a minute); after 30 s it says so once on stderr. While a
  position (or the time's-up state) is still to be loaded:
  - `/run/x7-power-resume` is not there: **POWER** switches off without
    saving, and the place stays as it was;
  - a full **FN hold** saves nothing; it opens the FN menu with "The game
    can't take commands yet.";
  - **Exit Game** keeps the position, so an emulator that never describes
    itself can still be left;
  - the play time running out ends the game without a time's-up save;
  - a game that ends by itself (a crash) leaves the position as it was, a
    switcher pick's too: unmarked, except on a start that waits for the
    time's-up state alone, which has marked it.
  No load is sent to a game on its way out: one that was asked to quit, or
  any once the console is switching off. x7-hwmon says that with
  `/run/x7-power-off` (every power-off, the critical battery's too), which it
  removes if the power-off does not happen, and when it starts. A game ended
  by a power-off with its position still to load is pointed back at by the
  boot marker, which the frontend writes (with `power_resume` on; not after
  Exit Game).
  An emulator that has described itself and still takes no command for 30 s
  is given up on: the game runs from its start and the position is marked
  `.stale`. **Exit Game** keeps it (nothing was played from it), unless POWER
  has saved a new one since. The 30 s count from the first sight of
  `x7-emu.info`, so a slow start does not reach them.
- **Resume after power off** (`power_resume`, default on). **POWER** while a
  game runs saves the position (as the FN hold does) and marks it for the
  next start, then switches off as before (not while a saved place is still
  being loaded, see above). The next start goes **straight
  into the game**: the frontend reads the marker, runs its checks (the
  start-up PIN first - the one screen that may show -, child mode, the
  play-time limit, the game still on the card) and starts the emulator
  before any Home frame, carousel or cartridge animation is drawn
  (`launch_boot_resume()`, main.c's loop runs the launch before it draws);
  after the game the usual return animation ends on Home. A refused check
  leaves Home with a toast saying why. One try only: the marker is removed
  before the game starts.

Neither works for user apps (Apps tab; no state to save) or in the text
list's repair mode. Child mode: the switcher shows only games child mode
allows; a blocked game's position is skipped, not deleted; the play-time
limit applies as for any launch (an over-limit game is not resumed).

- **A position goes on in the emulator it was saved in**, whatever is chosen
  for the game now: a state is one emulator's own. `start_game_at()` asks
  `launch_emu_place()` (`launch_emu.c`) for it before the launch, from
  `<key>.emu` (below), and the emulator of a waiting time's-up state from the
  folder that state is in (`launch_emu_limit()`; that one wins, as ever). The
  choice for the game stays as it was set, so the start after Exit Game is in
  the chosen one again.
  When that emulator is not in the system any more, or it cannot be told
  which it was, nothing is loaded and nothing is removed: a pick in the
  switcher and the boot resume say "Could not go back into the game", and a
  plain start begins the game fresh in the chosen emulator (the position is
  marked `.stale`, as for every start that does not load it). A time's-up
  state of an emulator that is gone stays where it is too.
- **An emulator without save states** (no `state=` in `x7-emu.info`) has no
  positions: the FN menu has no Save and no Load, an FN hold says "Could not
  save the position: the game goes on", and POWER ends the game as it does
  with the switch off - `x7-position` gives up at once.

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
  width:height (the frame model stretches, docs below) - except for the
  systems whose pixels are not square (PSX with either core, SNES, Mega
  Drive / Genesis, PC Engine and Neo Geo, including Neo Geo sets in the
  Arcade and FB Alpha folders): their frame is 4:3, the shape the game was
  shown at, and the whole raw picture is stretched into it (other pictures
  are centre-cropped to their frame, as before).
- `<key>.emu` - the emulator the position was saved in, text:
  `emu=<its name in systems.txt>`, `saved=<epoch seconds>` and, when the save
  replaces a record, `before=<that record's saved>`. It belongs to the record
  whose `saved=` is one of the two. It is written after the state and
  **before** the record, and forced to the card with its folder: a power cut
  between the two leaves the old record with the new state, and `before=`
  keeps them in the right emulator. When it cannot be written the save
  fails. The name comes from the state's folder (`saves/.cores/<emulator>/`,
  below) or from `/run/x7-emu.core`.
  No such file, or one of another record: the record is from a system without
  it (v0.5.0-rc2 and before), which knows a system's first emulator only, so
  it is that one's. PlayStation had two first ones: with a second one chosen
  now, nothing is loaded for such a record. A file that is damaged, too big or
  has a path for a name says nothing: only a system with one emulator loads
  the position then.
- `<key>.stale` - one line, `1`. The position was loaded once, or a start
  went on without loading it: it stays in the switcher with its picture and
  state, but until a fresh position replaces it a plain start and the boot
  resume do not load it. Only an
  explicit switcher pick does; a fresh `x7-position save` removes the mark.
  Written to a temp name, fsynced, renamed.
  With `second` in it, it is no mark here: a save in a second emulator writes
  it before the record (an older mark stays until the record is there, and is
  then replaced by it), for v0.5.0-rc2, should the system go back to that. rc2 takes any file of
  this name for the mark; it knows nothing of `.emu`, and would load the first
  emulator's own slot 99 at a plain start.
- `boot-resume` - the boot marker: one line, the key. Written only by
  `x7-position save --boot`.
- `<key>` = 16 lower-case hex digits: FNV-1a 64 of
  `profile "\n" folder "\n" entry` (profile `main` or `child`).

`br2-external/common/x7pos.c` holds these files' format and every change made
to them (save a record, mark it older, drop, clear, the boot marker); the
frontend and `x7-position` both compile it. The files stay on the card through
an update and a rollback, so their format does not change. `tests/positions/`
has them byte for byte, and what each step of a player does to them.

The state itself is the emulator's own slot **99** (`SAVE_STATE_SLOT 99` /
`LOAD_STATE_SLOT 99` on the command channel, both RetroArch and PCSX4All),
in the game's usual save folder. Slot 99 is never listed by the FN menu's
Save/Load pages.

**The save folder is each emulator's own.** The emulator a system had before
there was a choice keeps `saves/<system>/`. Every other one (a "second"
emulator) has `saves/.cores/<emulator>/`, laid out as `saves/` is
(`<system>/`, `.folders/<system>/<folder>/`), and in child mode
`saves-child/.cores/<emulator>/`. Below each of these RetroArch makes one more
folder, with the core's own name (`saves/gba/gpSP/`), unless the user turned
"Sort Saves into Folders by Core Name" off; `tests/seconds/folders.txt` has
the names, and an image is only built with cores that have them.

Which the second emulators are is a list, `ra_second()` in
`x7-launch-retroarch.sh` and `seconds[]` in `launch_emu.c`: an emulator is put
there before an image has it and never leaves. `tests/seconds/` holds the two
together and against `systems.txt`. When a second emulator's folder cannot be
made (a card that is read-only) the game does not start: RetroArch would use
the first one's.

For the pairs in `ra_srm_alike()` the game's battery save (`.srm`) is copied
over once, at the first start there; `.x7-copied.<game>` beside it says that
this is done. An empty save counts as none, and gives way at a later start,
too: RetroArch writes one each time a game is left, and a position can hold an
empty one that goes over the copy when it is loaded. States are never copied.
Storage counts and deletes a game's files in all of these folders.

## Who does what

- `x7-position` (C, package x7-hwmon, installed to /usr/libexec): the only
  writer of a position.
  - The profile is an option on both commands: `--profile main|child`
    (default `main`), before the folder.
  - `x7-position save [--profile P] [--wait-ms N] [--banner] <folder> <entry> [--boot]`: captures the visible
    frame (/dev/fb0, the page shown; patch 0020 flips pages), asks the
    running emulator to save slot 99 through `/run/x7-emu.cmd`, waits for
    the save's result (`last=save 99 ok|fail` in `x7-emu.info`, from both
    RetroArch and PCSX4All, with the state file's change as a fallback; at
    most 10 s),
    then writes the picture and the record (record last: a record is never
    without its state). `--boot` also writes `boot-resume`. Exit 0 saved;
    1 no game running / the save failed (nothing written; when the card
    fails after the state, an older record stays, with a picture, and no
    picture stays without one); 2 usage.
    `--wait-ms N` (100..10000) shortens the wait for the state (x7-hwmon
    gives it 3000). A game whose emulator cannot save states - no `state=`
    line in `x7-emu.info`, whichever emulator - fails at once (exit 1),
    without a command sent. A state file that disappears while waiting is
    a failure, not a change. The temporary files are made new (removed,
    then `O_EXCL|O_NOFOLLOW`): a planted link is not followed.
  - `x7-position clear [--profile P] <folder> <entry>`: removes the record,
    then its older mark and its picture (a record that cannot be removed
    keeps both), and a boot marker naming it (another game's marker stays).
    Nothing on the console calls it: Exit Game and a deleted game use
    `positions_clear()` and `positions_forget()`. Exit 0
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
  runs `x7-position save --profile "$profile" --wait-ms 3000 --banner
  "$folder" "$entry" --boot`
  (folder line 1, entry line 2, profile line 3 of that file; a missing or
  unknown profile line means no save) before the usual game flush and
  power-off. **POWER must never cost the game's own save:** the position
  is skipped (not waited for) when the emulator cannot save states (no
  state= line in x7-emu.info), when the game is stopped by something other
  than hwmon (the FN menu is up: the frontend also removes the run file
  while its menu is open), and on the critical-battery power-off. The
  screen is **not** darkened (a black screen reads as standby): the game
  goes on showing while `x7-position` takes its picture (first) and the
  emulator saves; then `x7-position --banner` stops the emulator (SIGSTOP:
  nothing draws over the screen any more; the power-off's S90x7games
  continues and ends it for its own save) and draws "SAVING YOUR PLACE..."
  and, when the files are written (or the save failed), "TURNING OFF..." in
  a bar across the game's frame. The whole position step is bounded at 4 s (under 5):
  `x7-position` is told to give up after 3 s and is killed at 4 s; a save
  that hangs costs only the position, and the console switches off
  anyway. A game paused in standby is continued (SIGCONT) first, so it
  can read the command. The Auto-sleep power-off saves a position as POWER
  does; the critical-battery one never does. A missing or damaged file (empty line, control
  character, over 255 bytes) means no save. Without the file, POWER is
  exactly as before.
- Frontend `launch.c` (`launch_fnhold.c`, `launch_emu.c`): writes `/run/x7-power-resume` (folder, entry,
  profile) when a game starts and `power_resume` is on - only once there is
  nothing left to load into it - removes it when the game ends, while the FN menu is open, at start-up and before an app;
  passes `--profile` to `x7-position save`;
  watches FN in the game's wait loop: FN held alone for the set time (no
  other button; decided by the events, see "The log") and `game_switcher`
  on -> runs `x7-position save`, ends the game as Exit Game does; the
  return stage then plays as for any game up to where the Game page would
  come back (`return_end()` is `return_car_at()` unless
  `launch_to_page()`), and `launch_after_return()` (called where
  main.c's return stage ends) opens the switcher with
  `switcher_open_game()`, which arrives; `launch_position()` starts a game from the
  switcher (the stage lifts only the picked cartridge, also on a list
  view) and loads slot 99 once the emulator is up (as the play-time resume
  loads its state); `start_game_at()` does the same for any start of a
  game with a position; `launch_boot_resume()` is the direct start at
  boot. It lists that one game alone (`games_only()`): to read a system of
  thousands of games and its gamelist.xml first took seconds. What comes after
  the game (Home, the switcher) reads the system whole. `ingame.c`: Exit Game calls `positions_clear()` unless a load is still
   pending or the game came from the switcher. A game from the switcher keeps
   the entry and the state it was opened with (marked `.stale` once the load
   was sent), nothing newer is saved, and the way back ends in the switcher
   on that game. Any other game with its load still pending keeps the entry
   as it is, unmarked (nothing was played from it), and goes back the usual
   way.
- Frontend `positions.c` (the profile, the list, a folder's old key; the files
  through `common/x7pos.c`), `switcher.c` (the UI, Home's FN
  hold), `input.c` (FN on Home), Settings > System rows for both switches, the
  hold time and the number of games.
- The picture frame: a code-built model like the consoles
  (`assets/models/src/frame_switcher.py` writes `assets/models/switcher/
  frame.obj` + `.mtl` + `.json`, the conventions of assets/models/README.md).
  It is made to stretch: its `.json` names the vertices that move with the
  opening's width and height (corners keep their shape, the four rails
  lengthen) and gives the opening's corners, where the switcher draws the
  picture. Built for a 4:3 opening; any width:height from 1:2 to 2:1 must
  look right.

## The switcher's UI (`switcher.c`)

- **The look.** The positions are framed 3D pictures (`frame3d.c`) on an
  arc, the focused one in front (about 300 px wide), its neighbours turned
  towards it, each frame stretched to its picture's width:height; they bob
  gently. Under the focused one: the game's name (as the Games tab calls
  it) and how long ago it was saved. Hints: D-pad MOVE, Y REMOVE, B BACK,
  A RESUME (no Y in child mode). Home is not drawn under it. Without the
  frame model (a damaged file) a flat frame stands in.
- **How many, and what is read when.** The newest `gs_games` positions (one
  without a picture, and one child mode does not allow, takes no place). The
  game just left is always among them: past the last place it takes that one,
  for a clock set back can make it the oldest. A position that has no place
  stays on the card and comes back when there is room.
  A hundred pictures are 15 MB and a system's list can take a second to read,
  so neither is read for all of them:
  - *Pictures.* The opening reads the head of each (its size, which gives the
    frame its shape) and the pixels of those in view alone. After that one is
    read a frame, the nearest first: at rest within 3.5 places of the focus,
    in a move only what comes into view (2). Those more than 5.5 places away
    are given back, so 11 are the most in memory. One that cannot be read
    leaves its frame empty and is not tried again.
  - *Games.* The one in front is looked up in its system's list at the
    opening (its name as the Games tab has it, its cartridge). For the others
    a move only takes a list that is in memory already; else the file's name
    stands there until the focus has rested for 0.3 s: then the focused one
    is looked up, then the one on its right and on its left, one a frame. **A**
    looks it up at once.
- **Open and close** are the dialogs' (`dialog.c`): 150 ms, the open
  decelerating (the pictures rise 2.5 cm and grow by a tenth into place),
  the close its mirror, the title and the hints fading with the frames;
  Reduce motion Mild halves them, Max has none.
- **Back from a game (the FN hold)** it arrives instead of opening, in one
  transition with the return stage: the stage ends where the Game page
  would start coming back, and over the Game page's time (0.40 s,
  decelerating; Mild 0.20 s) the frames rise from below the screen (the
  drop below, mirrored: the sides first, the focused one 0.05 s later)
  while the game's cartridge drops from above the screen - where the
  stage's cartridge rose to, the Game page's centred one off the top - to
  where the focused opening comes to rest, shrinking to 80 % of its height
  (LinearOutSlowIn). It is drawn behind the frames, so the focused frame
  rises up over it and it ends put away in the picture. The title and the
  hints come when the frames are in place; keys pressed before then do
  nothing. If the game left is not among the pictures (its picture would
  not load), the arrival brings no cartridge. Max: the switcher is there
  at once.
- **A (resume).** For 0.45 s (Mild 0.23 s) the game's own cartridge (its
  system's media, colour, label and floating) pops up out of the focused
  frame: it starts hidden behind the picture (its middle, 80 % of the
  opening's height) and hops - fast up at first, 48 lo px above its path at
  the highest, a third of the way, then easing down to a stop - while it
  moves and grows to its place (LinearOutSlowIn). It is drawn first, the
  frames over it, while the focused frame covers it, and in front once it
  is clear. Meanwhile every frame drops off the bottom of the screen as
  Home's consoles do on A (ease-in over 0.35 s, the focused one first, the
  sides 0.05 s later). The cartridge ends
  exactly on the Game page's centred cartridge (`scenes_cart_item()`), the
  pose the launch stage starts from, so with Reduce motion Off
  `launch_position()` takes over without a jump: the launch lifts it off
  and drops it into the console as from the Games tab. Mild: the slide
  takes half the time, and the launch then starts later in its timeline,
  as a normal Mild launch does (at the steps: the console already on the
  stage, the cartridge going in), so the cartridge is not followed from
  its pose. Max: no slide, the launch
  at once. A pick the launch would refuse at its first checks (a game no
  longer on the card, one no core here runs, the play time over) is
  refused at once - End of a list and the reason - without the slide.
- **Y (remove).** The house confirmation, destructive (it opens on Cancel):
  "Remove <game> from the Game Switcher?" - "Its saved position goes. The
  game, its saves and its save states stay." CANCEL / REMOVE. Remove takes
  the record and the picture, and a boot marker naming it
  (`positions_clear()`, the current profile's). The emulator's slot-99
  state stays: `x7-position` owns it, no Load page lists it, the game's
  next position overwrites it, and a normal start never loads it (the next
  launch starts fresh). The frames after the gap slide over (the house
  scroll, 0.25 s); the last one removed closes the switcher. If the card
  refuses (X7DATA read-only) the entry stays, with End of a list and
  "Could not delete <game>". Child mode: no Y, as every other removal
  there.
- **Sounds** (`sfx.c`, Settings > Sound's choices and volume): the opening
  plays Open, a focus move Move, Left/Right at an end of the row End of a
  list, A Open (then the launch's own Slide in and Click), B Back, Y Open;
  the dialog's keys sound as every dialog's. A pick the launch refuses
  (an unsupported game, the play time over, a game already running) plays
  End of a list and the launch's own reason shows; a game no longer on the
  card says "This game is no longer on the card".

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

## The POWER timeline (a game with power resume on)

Estimated from the code; the console's card decides the milliseconds.

| Step | Before | Now |
|---|---|---|
| POWER held until x7-hwmon acts | 1.5 s | 1.5 s (the hold that tells a power-off from standby) |
| the screen | dark at once | the game keeps showing |
| x7-position starts, reads the frame | ~20 ms | ~20 ms |
| the emulator's save | asked, then looked at every 100 ms (+0..100 ms) | looked at every 20 ms (+0..20 ms); the save itself is the emulator's (the state file is written and fsynced: the card's latency) |
| the picture, the record, the marker | 6 forced writes (3 files, the file and its folder each) | picture not forced, record one fsync, the marker file + folder: 3 forced writes |
| x7-hwmon notices x7-position ended | every 50 ms | every 20 ms |
| the screen says "SAVING YOUR PLACE..." / "TURNING OFF..." | black | from the moment the state is saved |
| /sbin/poweroff, the games' SIGTERM and SRAM flush, sync, unmount | unchanged | unchanged (S90x7games looks every 100 ms) |

The position step stays bounded at 4 s whatever the card does.

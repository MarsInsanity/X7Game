# The test suites

Everything here runs from the repository, on Linux (WSL or CI). Nothing
writes inside the repository: each run makes one work directory
(`mktemp` under `$TMPDIR` or `/tmp`), puts its trees, builds, logs and
snapshots there, and removes it at the end — unless `X7TEST_KEEP=1`.

```
tests/run.sh                 everything, with a summary and the skips
X7TEST_KEEP=1 tests/run.sh   keep the work directory (its path is printed)
tests/frontend/pages.sh      the frontend page scenarios alone
tests/frontend/smoke.sh      a quick build + a few snapshots
tests/frontend/builds.sh     the strict-flags compile checks alone
tests/frontend/chk.sh        the per-file compile check, one object at a time
tests/x7ui/run-tests.sh      x7ui and libx7ui.a alone
tests/arabic/run-tests.sh    Arabic text, layout helpers, the ar build
tests/thai/run-tests.sh      Thai two-mark syllables: the raised tone
tests/hints/run-tests.sh     the hint line's D-pad pills (◄► and ▲▼)
tests/hwmon/run-tests.sh     the x7-hwmon tests alone
tests/boot/run-tests.sh      the boot, update and storage scripts
tests/bootlogo/run-tests.sh  the power-on picture (mklogo.py)
tests/osd/run-tests.sh       the emulators' X7_OSD patches (needs the archives)
tests/session/run-tests.sh   the emulator session: x7-emu.info and its command FIFO
tests/seconds/run-tests.sh   a system's second emulators: the two lists and systems.txt
tests/arcade/run-tests.sh    the built-in arcade names
tests/security/run-tests.sh  the security.c tests alone
tests/files/run-tests.sh     the File Manager: fileops.c (host tests, 843 checks) and
                             ui-tests.sh, x7files.c driven by buttons, both themes, RTL
tests/input/run-tests.sh     the in-game menu's way to the buttons (input.c)
tests/ports/run-tests.sh     the ports' driver interface (x7-tfdriver.so) and cubevol
tests/perf/run-tests.sh      the performance harness' PC side (tools/perf/), fake console
tests/bench/run-tests.sh     the performance harness' console side (x7-perfstat, x7-bench), stub RetroArch
tests/storscan               the storscan tests alone (make run)
tests/arch/run-tests.sh      the structure checks: docs/CONTRACTS.md, copied constants, layers
```

`tests/run.sh` first runs the suites that measure real time (hwmon,
sandbox, boot, storscan: waits, timeouts, a step budget) one after another
with nothing else going on; then the others, which only compile or count
the frontend's virtual time, side by side; last the structure checks
(arch), two of which read what the builds left. Each compiles in parallel
itself. A suite's log is shown whole when it ends. The exit status is
non-zero when a suite failed; the summary at the end lists each suite's
verdict and time, then every `SKIP` line any suite printed.

Shared by the suites: `tests/lib/common.sh` (the work directory, the MIPS
compiler check, BusyBox, `x7_skip`, parallel compiles). The frontend test
build is made once per set of flags in a run and reused by every suite
that asks for it.

Environment (all optional):

```
X7_SRC           the frontend sources (default: the repository's own)
X7TEST_WORK      reuse this work directory
X7TEST_KEEP=1    keep the work directory
X7TEST_JOBS      parallel compiles in each suite (default: the CPUs)
X7TEST_PARALLEL=0  run.sh: the suites one after another
X7TEST_STRICT=1  run.sh: a SKIP the allow list does not name fails the
                 run (CI). Allowed: the PNG copies (Pillow), the phase 1
                 baseline, the MIPS passes when there is no cross compiler
X7TEST_SKIP_OK   more skips to allow (an extended regex on the line)
X7_BUSYBOX       the BusyBox binary (default: busybox on the PATH, then
                 /tmp/bbx/usr/bin/busybox)
X7_FONT_DIR      the pinned fonts (tools/i18n/fetch-fonts.sh DIR): the
                 glyph tables are baked again and compared
X7_DL_DIR        the emulators' and arcade cores' source archives
```

## The suites

### i18n (in `tests/run.sh`, no separate script)

- `tools/i18n/test_gen.py` — the generator's own tests (bad translations
  are left out, good ones kept).
- `tools/i18n/check.py` — every `assets/i18n/<lang>.tsv` against
  `strings.tsv`: unknown/duplicate/missing keys, printf placeholders,
  control characters, line width against the real font advances, plurals,
  glyphs. Errors fail; width problems and untranslated values are
  warnings only.
- `tools/i18n/gen.py assets/i18n <out> --check` — the tables the frontend
  build uses must be complete (nothing dropped).
- `tools/i18n/extract.py --check-keys` — `strings.tsv` has exactly the
  keys the sources mark (`T()`, `N_()`, `i18n_ntr()`): a new string nobody
  extracted would have no translation anywhere. Run `extract.py` after
  adding strings. `extract.py --check` — no user-visible literal is left
  unmarked.
- `tools/i18n/rebake-check.sh` (with `X7_FONT_DIR`) — the glyph tables
  (`NotoSansSC/JP/Arabic/Thai.x7f`, `font_roboto.h`) baked again from the
  pinned fonts (`tools/i18n/fonts.txt`): every glyph the fonts and the
  translations give must be in the committed table, the same
  (`tools/i18n/x7fcmp.py`; a glyph no translation uses any more is only a
  note), `font_roboto.h` byte for byte. Needs Pillow 10.2.0 with FreeType
  2.13.2 (Ubuntu 24.04's `python3-pil`), else it says SKIP. A translation
  that gains a zh-CN, ja, ar or th character needs its table baked again
  (docs/I18N.md).

### saved positions, both programs (`tests/positions/`)

The files of `system/positions` as they are on people's cards, for
`tests/hwmon/position_test.c` (the real x7-position, with the frontend's
`positions.c` linked into the test) and `positionstest.c`:

- `names.tsv`, `written/`: records x7-position writes, byte for byte, with
  names as FAT gives them; both programs' notes and marks for each.
- `odd.tsv`, `odd/`: files that are no record (and the few odd ones that
  are): skipped, never changed.
- `notes.tsv`, `notes/`: odd boot notes, and what each program takes them for.
- `sequence.txt`: a player's steps (save, pick, quit, POWER, boot, a save
  over another, writes and removals that fail), each with what it returned,
  what it changed in order - a power cut can come between any two - and the
  files after it. `X7_GOLDEN_UPDATE=1 tests/hwmon/run-tests.sh` writes it
  anew; read its diff as a change to people's saves.

### frontend (`tests/frontend/`)

The frontend is built from the Makefile's own `SOURCES` list (via
`mk_sources`, so a file in `src/` that is not wired in stays out, as the
Buildroot build leaves it out) and `br2-external/common/`'s `x7pos.c` and
`x7emu.c` (`X7_COMMON_DIR`), with `-DX7_HEADLESS`, ASan + UBSan and
strict warning flags at zero warnings (`build_fe` in `common.sh`, objects
compiled in parallel), outside the tree. The translation header is
generated with `tools/i18n/gen.py` against absolute `I18N_DIR` /
`I18N_GEN` paths.

- `builds.sh` — the Makefile's own targets (`make host`, native `make`)
  and the MIPS cross build, all `-Werror` with `-Wmissing-prototypes` /
  `-Wmissing-declarations`; then every source file once more with extra
  warnings (`-Wshadow`, `-Wstrict-prototypes`, `-Wformat=2`), `-Werror`:
  host headless, host device code path, and MIPS.
- `chk.sh` — the same per-file checks one object at a time, for a machine
  short of memory (`-Werror`; `tests/run.sh` does not run it).
- `pages.sh` — the whole frontend run: the ASan build, the sysconf unit
  test (`sysconftest.c`), the hinge unit test (`hingetest.c` +
  `hingecheck.py`: r3d.c's `hinge_xf()` against `tools/models/scene.py`
  about the x, y, z and a skewed axis, points on the axis staying put, a
  hinge packed by `mkmodels.py` read back by `scene.c` as its JSON gave
  it, and a copy of `hinge_xf()` with the axis's x and y swapped failing
  it), the Game Switcher's picture frame (`frame3d.sh`, also alone:
  `framecheck.py` holds `assets/models/switcher/frame.*` to the models'
  conventions at 4:3, 1:2, 2:1 and 16:9, closed and wound outwards, and to
  its generator; `frame3dtest.c` loads the packed `.x7p` through
  `frame3d.c`, refuses damaged copies, checks the stretch, the projection
  and the picture drawn in its opening, and a stretch that moves every
  corner right must fail it), the folder model (`foldermodel.sh`, also
  alone: `mkmodels.py` packs `assets/models/folder/` into `folder.x7f` and
  refuses what cannot be drawn (an accent material the model lacks, too few
  slots, no box, a colour that is not RGB565, too many triangles);
  `foldertest.c` loads it with `foldermodel.c` and draws it with `r3d.c`
  under ASan/UBSan (the games' pictures in their places and each game's
  medium inside the item's bbox, the papers only for a folder with no games,
  a tilt, a damaged file refused); `foldercheck.py` compares the json as read
  back and every triangle of every system's medium, for one, two and three
  games, with `tools/models/folder.py`; and a screen of folders against a
  screen of games in an optimised build), the Game page's
  folders (`subfolders.sh`, also alone: one game or a category, moving in
  and out with the cursor kept, a game in a folder through launch, Resume,
  Switcher, delete, Child mode and its settings; the box art of a folder of
  2, 3 and 5 games, the three media standing in the folder in the carousel
  and the list view, and the folder's colours for each of the eight
  accents against `folder.py`), `regress.sh` (the five scripted
  scenario runs plus the filesystem and pixel checks, with the delete runs
  `J..Q` for single games, categories and the Storage page), then the page
  scenarios
  (`scenarios.sh`, `scenarios2.sh`): navigation, search, the apps tab,
  settings pages, the display contract, the clock, the reset, the
  in-game menu over a fake framebuffer (`igaux/`), the battery and
  overlay states, themes, languages; then the card-app sections of
  `scenarios2.sh` — **AP/AP2** (the Apps tab scan: card apps after the
  built-ins in Order-then-name order, five refused folders each with its
  own stderr line, `Name.<lang>`, a good `.x7i` / damaged icon / `.x7c`
  colour icon, the `ROOT` chip, A launching exactly
  `x7-launch --userapp <id>`, Y keeping the focus on a card app, a folder
  copied in appearing on the next tab entry, a shell-started box
  blocking a second start, exit 125 reported); **AP3/B9-B17** (grants
  and the first-start prompt: Allow writes the asked grants atomically
  with no `.tmp` left, Cancel writes only `asked=1` and does not launch,
  storage is RO by default and the Access choice is what reaches the
  file, only asked permissions get switches and `network` is a note,
  the written `root_author` is `x7-launch`'s fingerprint and stops
  matching once the folder changes, root asks twice then the PIN wheel
  (B there remembers `root=refused`), a revoked storage grant reaches
  the launcher, a link at `<id>.perms` and a forged id refuse to write,
  child mode never prompts and never grants root); **SE/C18-C24**
  (Settings > Apps: the entry after Customization, before Security,
  with its subtitle, the list's rows and sizes, the app page's rows in
  order, Force stop greyed until a box runs then stopping its group and
  removing the pid file, a built-in's "Part of X7 Game" with no
  Uninstall, Show in child mode landing in Security > Apps, and the
  Permissions page agreeing with the prompt's rows); and **ST/D25-D29**
  (the size walk's allocated bytes for both `apps/<id>` and
  `appdata/<id>`, Clear data removing only the data folder, remaking
  it and leaving a link into `/boot` untouched, Uninstall with "Also
  delete its data" ticked removing the app, its `.perms` and its data
  then rescanning — Cancel leaving everything, the safe walker refusing
  a link at the folder and a folder on another device, and a
  shell-started app's Force stop reaching its group with SIGTERM and
  removing the pid file; the SIGKILL-after-3 s half needs a real clock
  and is noted as phase E in the scenario); then `views.sh`,
  `battery.sh`, `hide.sh`, `counts.sh` and `g4pages.sh`. Every part runs
  unconditionally: a checker fails when a run it expects is missing.
  `pgcheck2.py` checks the AP2/AP3/SE/ST snapshots and run logs (the
  `.perms` files, the launched-x7-launch arguments, the
  `appsize`/`clear`/`uninstall` lines) alongside the rest.
- `views.sh` — the Games tab's views (Customization: Systems view, Games
  view), sourced by `pages.sh` or run alone: both lists in both themes and
  in German and Japanese, the buttons in list mode (moves, L2/R2 jumps, the
  letter badge, X, START, B, the launch and the return), the cartridge
  colours on the shelf, the Customization preview card (its slide, Reduce
  motion Max), the setting saved and used at once, a reset, and the shelf's
  work (one shelf per system, one drawing per pick, nothing slow while a
  button is held). `views_check.py` checks the snapshots `VW-*` and the
  logs.
- `counts.sh` — the game counts of the last start (`x7-games.cache`),
  sourced by `pages.sh` or run alone: the first start counts and writes
  them down, the next one has them on Home before a game folder is read,
  and a process of its own then looks at the card (a changed number, a
  system that comes or goes, a changed gamelist); files that are cut
  short, damaged or of other switches, child mode, a safe start, a delete
  and the end of that process.
- `favorites.sh` — favourite games (issue #12), sourced by `pages.sh` or
  run alone: `<favorite>` read and written in gamelist.xml (every other
  byte kept; CRLF, CDATA, `&amp;`, duplicates, folders, a new file; empty,
  damaged and too-big files left alone), the order and the letter jump,
  the Favorites entry on Home, launching and returning, Rename and Delete
  from it, child mode and hidden games, and the favourites in
  `x7-games.cache` (a good cache starts without reading a gamelist,
  damaged caches are counted again, a switch writes it anew).
- `shelf.sh` — the Shelf views (`shelfview.c`), sourced by `pages.sh` or
  run alone: Home's systems and a Game page's games as spines, the pick on
  the shelf above (the console; the box art, a folder's first pictures) in
  both themes, in Japanese and right to left; the row's moves, its ends and
  the L2/R2 jumps, a folder opened and left, the moves between the pages,
  the launch and the return (nothing over the header), Reduce motion Max,
  the Customization cards and the choice saved and used at once.
  `shelf_check.py` checks the snapshots `SH-*` and the logs.
- `glassshell.sh` — a console whose shell is glass (the Ports R36S),
  sourced by `pages.sh` or run alone: `shelltest.c` (scene.c keeps a
  `.x7s`'s glass and glow bits, the triangle counts as the OBJ has them;
  `x7s_shell()` recolours exactly the shell, see-through or solid, back
  and forth), then the R36S standing in for the SNES's console: the
  carousel draws its glass (frame.c flushes it), the shell in Transparent
  purple and in Yellow at start, and Yellow picked in Settings >
  Customization > Colors while it runs, on Home and in the list view.
  Snapshots `GS-*`.
- `labelfit.sh` — a port's box art on its microSD label, fitted, not
  cropped, sourced by `pages.sh` or run alone: `labelfitest.c` (the
  texture has the label's shape and holds the whole picture, square, wide
  and tall, centred, the card's colour round it; a picture of the label's
  own shape is left to the crop; no texture larger than the decoder's;
  x7-thumb's `--bg` lays a transparent picture over a colour; a `labelfit()`
  that never fits fails it), `croptest.c` (r3d.c's label crop,
  `r3d_crop_rect()`: a wider picture loses its sides, a taller one its top
  and bottom, never stretched, the same cut as `tools/frontend/mklabel.py`;
  the old swapped-axes rule fails it), then the Ports system with four box arts:
  fitted or not as the log says, and on the Game page a square art has
  bars above it. Snapshots `LF-*`.
- `fix5_system.sh` — the Game Switcher and Resume after power off switches
  of Settings > System (docs/GAME-SWITCHER.md), sourced by `pages.sh` or run
  alone: both rows there, A writing `game_switcher` / `power_resume` at
  once, a saved 0 shown as off (A writes 1 back), and Reset all settings
  taking both away so they come back on; Hold FN for and Games in the
  switcher (`gs_hold_ms`, `gs_games`), there while the switcher is on.
- `switcher.sh` — the Game Switcher's UI (docs/GAME-SWITCHER.md), sourced
  by `pages.sh` or run alone: `positionstest.c` (positions.c: the FNV-1a 64
  key of profile, folder and entry, the strict record - control
  characters, a signed saved= -, the current profile only, newest first,
  the newest of more than asked for, the boot marker taken once - with a NUL
  inside, of
  the other profile -, the clear, no link or FIFO followed; the golden records
  and notes of `tests/positions/`, below); FN held on
  Home (`+FN` .. `-FN`) opens it, a tap, FN with another button (also in
  the same frame), FN + VOL (the brightness pill) or the hold under the
  X7DATA repair question do not; the newest focused, Left/Right (mirrored
  in Arabic), B, L1/R1/X/START going nowhere; the sounds (open, move, the
  end of the row, back; none with the UI volume at 0); A: the cartridge
  drawn behind the focused frame, then in front, while the frames drop off
  the screen, ending on the launch stage's first pose, then the pick line
  and the game started at slot 99 (Mild shorter, Max no slide); Y: the
  house confirmation (Cancel first), the record and picture removed, the
  gap closing, the last one closing the switcher, no Y in child mode; a game
  gone from the card says so, a refused one its own reason; the setting
  off; child mode skipping a blocked game, which takes no place; as many open
  as `gs_games` says (20 without it), only the frames on the screen drawn,
  never more than 11 of 100 pictures in memory, one that cannot be read an
  empty frame, a game's list read once the focus is near it; three picture
  aspects, each frame drawn at
  its picture's aspect; the flat frame without the model; Reduce motion
  Max drawing nothing again while still; a corrupt record or picture (also
  one short or long for its size) skipped. Snapshots `SW-*`.
- `switcher_accept.sh` — the same features checked from the spec alone
  (A0-A7; not run by `pages.sh`).
- `smoke.sh`, `p2.sh` — quick subsets (a few snapshots; phase 2 alone).

The checkers (`pgcheck.py`, `pgcheck2.py`, `pxcheck.py`) are stdlib-only
PPM readers; the fake framebuffer generator (`igaux/mkpics.py`) is pure
stdlib too. The PNG conversions of the snapshots are a convenience for a
human look — they skip themselves (with a message) when Pillow is absent,
and never fail a run.

`/share` is a partition of its own on the console; the scenarios stand it
up as a folder on `/dev/shm` (a different device than the work directory)
behind a link, with a per-run name so two runs never clash. The scenarios
need `/dev/shm`; `PG_SEPARATE=0` leaves it a plain folder instead.

The phase 1 pixel baseline (`cmpbase.py`) is optional: it runs only when
a `base-phase1/` directory sits next to the scripts — the snapshots are
3.7 MB and are not committed.

### x7ui (`tests/x7ui/`)

`run-tests.sh` covers the dialogs for apps (`x7ui`, `libx7ui.a`, `x7ui.h`,
`x7ui.sh`), built from the frontend's own drawing files:

- the test build (`-DX7_HEADLESS`, ASan + UBSan, extra warnings at zero),
  `x7ui_core.c`/`x7ui_main.c`/`hints.c` once more per file (host, device
  code path, MIPS);
- the Makefile's targets in a copy: `libx7ui.a` defines only `x7ui_*`
  names and its API is exactly `x7ui.h`'s; a C app (`capp.c`) links
  against it with the header alone, even with names of its own that the
  frontend uses too; the MIPS build and its sizes (printed, with a note
  when `x7ui` is over the 450 KiB target);
- every command over a fake screen (`$X7FE_ROOT/dev/fb0`), driven by
  `X7FE_SCRIPT` as the frontend is: exit codes, the answer on stdout, the
  screen put back byte for byte, snapshots `XU-*` in the light and the
  dark theme with pixel checks (`xucheck.py`), the languages, the
  permission rules of `picker` (`X7_APP_AREAS`, `--dir` and links that
  leave the area), signals (130) and usage errors (3);
- `text --file` with a 1 MB one-paragraph file (Latin words, Latin with
  no space, Arabic words) laid out within a time bound;
- `capp.c` run through the C API, and `sample-app/run.sh`, a shell app
  on `x7ui.sh` whose every call gets its own buttons, under dash and again
  under BusyBox sh (`X7_BUSYBOX`) with the same answers;
- the start-up time of `x7ui msgbox` on the PC (printed);
- `guide-check.sh`: `docs/MAKING-APPS.md` against what is built: its files
  equal `apps-samples/`, the manifests pass `x7-launch`'s own checker, the
  AI prompt names every command, function, permission and folder, the
  five-minute app runs through its dialogs under dash (and BusyBox sh) with
  the guide's buttons, the C example builds against `libx7ui.a` alone and
  runs, `tools/apps/test_mkicon.py` passes.

### arabic (`tests/arabic/`)

`run-tests.sh` covers right-to-left text (docs/I18N.md, "Right-to-left
text"), with the frontend's own `common.sh` (in a frontend directory of
its own, `arabic-fe/`):

- `check.py` and `gen.py --check` with `ar.tsv`, Arabic in every build:
  no `#if` in the tables, the tenth language (`NotoSansArabic.x7f`
  re-baked: the i18n suite);
- `test_arabic.py`: known answers of `tools/i18n/arabic.py` ("لا", the
  lam-alefs, joining, ZWJ/ZWNJ, marks, "X7 Game 2.0" inside Arabic,
  brackets and bracket pairs, digits, RLM), then `tsdump` (`textshape.c`,
  ASan) against the reference on every translation and hard cases, in both
  UI directions;
- `gfxtest.c` (ASan): Arabic drawn where it is measured at every size,
  the measured width equal to the drawn one to the pixel (brackets alone
  and unbalanced, `‹ › < >`, both UI directions), Latin text
  pixel-identical in either UI direction, `gfx_text_fit`,
  `gfx_text_line`, `gfx_text_para` and `mirror.h`; hostile text (broken
  and cut UTF-8, joiners alone, texts over 640 characters) through all of
  them; the sample sheet `AR-sheet-light`/`-dark`;
- `pltest.c`: `i18n.c` picks Arabic's six plural forms (its plural
  table) by CLDR for 0 .. 1011 (100, 102, 110 included), German keeps its
  two;
- the touched files at zero warnings with strict flags, host and MIPS
  (MIPS object sizes printed, `i18n.o` among them);
- the frontend (ASan): `language=ar` in both themes, snapshots `AR-*` of
  the Settings list, System, Languages and Home, the six plural forms;
  the Arabic tour of the right-to-left walks (`artour.py`); the boot
  screen from the boot copy alone; and Arabic picked on the Languages page
  of an English UI (a first start is English, the tenth row says
  العربية, the setting and the boot copy say `ar`, the pages after are
  Arabic).

### thai (`tests/thai/`)

`run-tests.sh` covers the two marks of a Thai syllable (docs/I18N.md,
"Noto Sans SC, JP, Arabic and Thai"): `check.py` and `gen.py --check`
with `th.tsv`; `thaitest.c` (ASan) over the frontend's own `gfx.c` and
`cjkfont.c`: every tone mark has a raised copy at 12, 15, 16, 20 and
24 px (the same bitmap, advance 0, yoff lifted; the nearest size for one
not baked), a tone after an upper vowel (ที่, นี่, ขึ้น, ตั้งค่า, ซื้อ) is
drawn strictly above the vowel and above the band the same mark has over
a consonant, a mark after a below vowel (ปุ่ม) and a mark straight over a
consonant (ก่) keep their band, the tone's zero advance leaves the width
and the drawn width as they were, and Thai text draws the same pixels in
a right-to-left UI; a sample sheet `TH-sheet-light`/`-dark`. Then
`cjkfont.c` and `gfx.c` at zero warnings with the strict flags.
(NotoSansThai.x7f re-baked, raised copies included: the i18n suite's
`tools/i18n/rebake-check.sh`.)

### hints (`tests/hints/`)

`run-tests.sh` draws hint lines with `HINT_DPAD_H` (◄► VIEW) and
`HINT_DPAD_V` (▲▼ MOVE) through `hints.c` in both themes, left to right and
right to left, and checks the pixels: the 34 x 20 pill in the hint-button
grey at the place the layout gives (x 497 for ◄► VIEW, as in the Battery
mock-up), rounded corners, each triangle's ink, ◄► its own mirror image,
▲ left of ▼ either way; the test build's log names them `DPAD-H` and
`DPAD-V`; `hints.c` at zero warnings, host and MIPS. Snapshots `HT-*`.

### hwmon (`tests/hwmon/`)

Builds the real `x7-hwmon.c` and `hwmon-*.c`, joined into one file, with
their runtime paths rewritten into the work directory (plus a test-only
delay at the request-claim site, which the script grep-verifies in the
source) and runs `harness.c` against it: the display channel contract, the battery states, the overlay states, the
poweroff path, and standby (real stand-in processes found through a fake
proc directory are really stopped and continued; a fake `amixer` logs the
stopped state and the backlight at each mixer change, which checks the
order: dark, recovery file, muted, paused, and back in reverse; the input
grab goes to a harness stub that can answer EBUSY, also grep-verified).
`x7-padd` and `x7-keyheld` (the "is B held" tool of `S07x7kexec`) are built
from their real sources, `/dev/input` a scratch folder of fake button
devices and the device ioctls the test's: held, not held, no device, a device
that appears while it waits, bad use (`keyheld_test.c`).
Then `x7-hwmon`'s files are compiled one by one and linked as on the
console, where no file-scope `static` name may be in two of them (joined for
the harness they would be one variable). Then the MIPS cross compile, the
init-script syntax check
(`sh -n`, `dash -n`, and BusyBox `sh -n` when a BusyBox is around), and
the `S00x7boot` clock save/restore and stop-wait tests with fake
`mount`/`umount`/`date` and a fake monitor process.

### osd (`tests/osd/`) — needs the pinned source archives

Extracts the RetroArch and PCSX4All archives the `.mk` files pin (with
libchdr), looked for in `$X7_DL_DIR`, `$BR2_DL_DIR` or `~/.buildroot-dl`
(Buildroot's `<dir>/<package>/<file>` layout, or flat), and applies each
package's whole patch series with `--fuzz=0`. Then the `X7_OSD` parser and
the pill's helpers (fill rows, colours, hold and fade, the battery icon,
where the pill goes with and without hardware scaling) are taken out of
the patched files and checked by `test_osd.c`: the same answers from both
emulators, `battery` as kind 2, `timer` as 3, and on a letterboxed or
integer-scaled picture the whole pill inside the display's window. The
command channel's status files, its one save-state slot range and
`x7_atomic.c`'s atomic write run for real (`test_x7cmd.c`, linked with the
patched `x7_cmd.c` and `x7_atomic.c`), as does the emergency memory-card
flush skipping a card whose sector copy a signal interrupted
(`test_mcd.c`).
The sharp-bilinear path is taken out of the patched x7fb driver too
(`test_sharp.c`): for each small system's frame size and aspect (GBA,
GB/GBC/Game Gear, NGP, WonderSwan, Lynx, PICO-8) the plan and the scale
line written to sysfs (`480 320 640 426 smooth` and so on), the integer and
nearest modes left as they were, the one-axis 1:1 rule and the window
centring, that the RGUI menu stays sharp, and full-screen pixel checks that
the 1x/2x/3x nearest prescale maps every source pixel to an exact s x s
block (RGB565 and XRGB8888, an odd source size with a padded pitch, and a
mid-game resolution change) with every row and column outside the source
rectangle untouched. `X7_SHARP_BENCH=1 tests/osd/run-tests.sh` also prints the
driver's own `x7fb_blit` host time per frame for 240x160 and 160x144.
`tests/run.sh` skips the suite when the archives are not there.

`tests/osd/fetch-archives.sh <dir>` puts them there: versions and sites from
the `.mk` files, each archive checked against the package's `.hash` file
or, as the packages have none, `tests/osd/archives.sha256` (a version
change in a `.mk` file needs its line there). CI runs it into a cached
directory and sets `X7_DL_DIR`.

### arcade (`tests/arcade/`)

`test_arcade.c` against the frontend's `arcadedb.c`, the committed
`arcade_db.h` and the real `gmeta.c` (its other calls stubbed): known
answers (`sf2`, `sf2ua` with its region, `mslug`, the Neo Geo BIOS),
misses, every row found by its own lookup, no two names alike in a core,
and the fallback over a scanned list (a gamelist entry wins, the BIOS
becomes a non-game); the real `systems.txt` read the way `games.c` reads
it, and the `mame` system (Arcade) named from the table with each set on
the core that runs it, and the "not supported" mark (`GMETA_UNSUPPORTED`;
the suite checks that these checks ran). `x7-arcadeset`, built by the
frontend Makefile's own rule: the core of each set and its refusals
(exit 1, 2, 3). `x7-launch` with its paths moved into the work directory,
under `sh`, `dash` and BusyBox when there: a core list becomes the core that
runs the set, a set no core runs (or not the core given) is refused with
exit 5 before anything is touched, other cores go on as before. Then
`arcadedb.c` with the frontend's flags and `-Werror`, host and MIPS. Last, `tools/arcade/mkarcade.py --check`: the
generator on the arcade cores' pinned archives must give exactly the
committed `arcade_db.h`; skipped when the archives are not there
(`mkarcade.py --fetch-only --dl DIR` gets them, checked against
`tools/arcade/sources.sha256`; CI does).

### security (`tests/security/`)

`test_security.c` (ASan + UBSan, leaks checked) plus the KDF bench, built
against the frontend's `security.c` with
`SEC_FILE`/`SEC_USAGE_FILE`/`WORKDIR` pointed at the work directory; then
MIPS at `-O2`/`-Os` and host at `-O0`, all zero-warning.

`agree.sh`: some 300 security files (line ends, blanks, duplicate keys, NULs,
the 1 MiB bound, cut files, links and folders in its place, only a
`security.tmp`, the port lists) through the four readers of
`/boot/x7game/security`: `security.c`, `x7-childmode`, `x7-remoted` and
`x7-launch`'s `pt_child_allows`, the shell ones under sh, dash and BusyBox.
The answers must be the ones in `readers.expected`; where the readers differ
its last column names the reason (`agree.sh` explains each; a `finding-` one
is a known difference still to be fixed). `X7AGREE_RECORD=<file>` writes a
run's answers.

### parsers (`tests/parsers/`)

Differential tests for the formats and rules more than one program reads:
the settings file and the boot copies of theme, language and accent, the
developer options, a card app's manifest, grants and folder fingerprint,
`up_cs()` and the running-app pid rule. One corpus per family goes to every
reader (the C sources built for the PC; the shell functions taken out of
their scripts, under sh, dash and BusyBox ash). Each difference is written
beside its case with a reason tag: `I-...` intended, `F...` a difference the
code gives no reason for, pinned as it is today. A change that makes readers
agree again fails there too: take the entry out. The charge-unplug rule is in
`tests/remote/test_gate.sh`. `f_helpers.sh`
takes each sourced helper of these scripts away, or cuts it at every byte,
and checks what each script does then.

### input (`tests/input/`)

`test_watch.c` (ASan + UBSan): input.c's `watch_*` (the console's build, not
the script's) over fake evdev devices (pipes behind `--wrap`ped `open`,
`ioctl` and `opendir`), with the kernel's grab rules: a device grabbed by
another process refuses a second `EVIOCGRAB` with EBUSY and gives the
others none of its events. A port in its box may grab the virtual pad it
reads: the in-game menu then reads and grabs the raw buttons. Also the free
pad, no pad, a held pad with no raw buttons, and FN's tap; then MIPS at
`-O2`, zero-warning.

### ports (`tests/ports/`)

`x7-tfdriver.so` (TreeFrogUI's driver interface for the native ports,
docs/PORTS-PLAN.md "SDL for ports"), its test build driven by `tftest
--host` as the ports drive it: a 640x960x2 file as the framebuffer (2x,
1:1, letterbox, pillarbox, page flips, refused frames, cleared at deinit),
a file for the sound, a FIFO as the pad's event device with the joy_key
word read through `ftok`/`shmat` (every button, FN/volume/power kept out, a
stale segment taken over, the segment gone after `dlclose`); ASan, strict.
Then `cubevol` (the button daemon the launcher scripts run under,
docs/PORTS-PLAN.md "Launcher scripts"), its test build driven by `tftest
--cubevol`: the 64-byte segment (a dead 4-byte one made again, a dead 64-byte
one taken over), readers attaching with size 4 and 8 getting the bits,
FN/volume/power kept out, SIGTERM and SIGINT, a second one backing off,
`cubevol -- PROGRAM` (its status, death by the signal its program died of,
the six signals the box passes on only noted while it runs, a port the script
left behind finishing its save before it ends, a job left behind not holding
it up when none came, no mapping of the segment in the program, a missing
program, usage errors, the process named `cubevol`), and `x7-tfdriver.so`
taking over a 64-byte segment and backing off from cubevol's; ASan, strict.
Then the MIPS build (zero warnings, exactly the six functions exported, no
libasound link, `make install` putting `x7-tfdriver.so`, `cubevol` and the
`video_player` script where the image has them) and `tftest --device` for the
console. With `X7_BR_OUT`
(a Buildroot output the firmware was built in), `check-needs.sh` checks its
`target/` against `port-needs.txt`: every soname, symbol version and
unversioned symbol the `ports-43` binaries need, and prints the size;
skipped without it. `gen-needs.sh` regenerates `port-needs.txt` from the
ELF headers of a newer release (nothing in it is run).

### perf (`tests/perf/`)

The PC side of the performance harness (`tools/perf/`, docs/PERF-HARNESS.md),
with no hardware. The console is a REAL interactive shell (bash, dash and,
when `X7_BUSYBOX`/`busybox` names one, BusyBox ash) behind a pty with the
cooked tty, echo, line editing and Ctrl-C of the console, a fake `x7-bench`
that speaks the documented interface, and x7perf opens the other pty with
pyserial: the framing (exact output and status, markers in the output,
echo, timeouts with Ctrl-C and resync, a late answer of an interrupted
command, a dead console that comes back), the file push (over the loopback
with `x7-bench --receive`, base64 over serial when the network is down or
unreachable, sha256 mismatches caught, bad names), x7-bench's output
parsing, bench.py end to end (candidate pushed once under its hash, results,
failing scenes), the statistics (the exact Mann-Whitney U), compare.py's
verdicts and exit codes, and qemu_count.py with a fake qemu. The bridge
(`x7perf.py bridge`, a root shell on a TCP port) is attacked: a browser-style
POST, other web requests and a TLS hello, wrong or missing tokens, a silent
client are all dropped with not one byte reaching the (pty) serial side; the
right token works, a second client is refused, a non-loopback `--listen`
needs `--unsafe-listen`, the token file is 0600. The push is bound to
`10.77.0.1` (checked with another 127.x source address) and goes to serial,
with the console never asked to listen, when the PC has no such interface. `test_contract`
runs the overlay's real `x7-bench` script (stub RetroArch and perfstat) and
reads its output with x7perf. `test_x7shot` runs x7shot.py's capture line in
the same shells on fake sysfs files and a fake `/dev/fb0` and checks every
pixel: the page `pan` points at, the 32-bit text console, a hardware-scaled
frame (raw, doubled, and in a centred window), the errors, and the command
line's PNGs. About a minute; skipped without pyserial.

### boot (`tests/boot/`)

The boot, update and storage scripts and `x7-datapart` in dry runs on a
fake card, under sh, dash and BusyBox; see the script's header. The
`KX` checks run `S07x7kexec` (the hand-over to the kernel in `X7DATA/os/`,
docs/OTHER-OS.md) with a stub `kexec` that logs every argument and a stub
`x7-keyheld`: no folder or no kernel or no X7DATA means nothing happens;
the arguments of `kexec -l` for kernel, dtb and `cmdline.txt`; the unmounts
in order before `kexec -e`; refused files (symlink, pipe, folder, empty,
too big, a bad command line); B held; `kexec -l` failing; the boot page's
last line.

The launch matrix (`launch-matrix.sh`): some three hundred starts of
`x7-launch` in about a hundred cases (games, disc and arcade systems, apps,
user apps, ports, child mode, save profiles, refusals), each recorded whole:
the program it becomes with its arguments and environment, the files it
makes, changes or removes, messages, exit status, the order of `sync` and
`mv`. The golden files are in `launch-golden/`; a difference fails with a
diff, and so does a missing file. After a change that is meant, write them
again and read the git diff:

    X7_LAUNCH_GOLDEN=write X7BOOT_ONLY=t_launchmatrix tests/boot/run-tests.sh

`launch-parts.sh` cuts each part of `x7-launch` (`/usr/libexec/x7-launch-*.sh`)
short at many places, and removes it: the starts that need the part are refused
(exit 3, the log names it), and all others start as before, with only the parts
they need there. `X7_LAUNCH_CUTS=all` cuts at every line.

The start in two halves (`late.sh`): which script runs before the menu (`rcS`)
and which beside it (`rcL`), the wait for the menu's first picture, a start
without a menu, without a log and without `x7-initrun`, a power-off while the
second half still runs, and `x7-after`, which holds the USB services back. A new
start script has to be put into one of the two rows there. Also the settings
of `x7game.cfg`, X7DATA's folders and the look for an update file.

The recovery test (`recovery.sh`): the real `rcS`, `rcL`, `rcK`, start scripts and
`x7-update` with an `x7-frontend` that fails, crashes, hangs, is missing or
left nonsense on the card. The console still starts and switches off, and an
update file is installed. `standins.sh` ends what a test starts on purpose
to hang; use it for any new one.

### bootlogo (`tests/bootlogo/`)

The power-on picture: `mklogo.py` run with Pillow and numpy made
unimportable; the BMP's size (1,228,856 bytes), its stock 54-byte header and
alpha 255; its pixels against `docs/mockups/boot/boot_picture.png` (every
channel within 2 on all but 0.1% of the pixels, none off by more than 24:
room for another C library rounding a float the other way, none for a moved
band or a missing face); the four colourways' shell colour and opacity
against `handheld.c`. About 10 s.

### image (`tests/image/`)

The built-image audit (`tools/ci/image-audit.py`), the step the build
workflow runs before it packages anything (see its header for the six
checks: the ELFs' NEEDED/interpreter/symbol closure, `_IO_stdin_used`,
the core/system tables, the scripts and the `.x7update` package). On a
tiny fake rootfs of real ELF files (`mkfixtures.py`, host compiler —
readelf parses any architecture) the audit passes, and each check fails
on a rootfs doctored for exactly that one (`bad/`, one file per defect);
the `.x7update` fixtures (`mkupdate_fixtures.py`, built the way
mkupdate.py builds them) cover its manifest, SHA256SUMS, kernels and
`--squashfs`. Seconds.

`build-folder.sh` runs `scripts/build.sh` itself with a stand-in for
Buildroot, which reads the real package `.mk` files and keeps Buildroot's
rule that a step with a stamp is not done again: an output folder used
before gets every package of ours (`SITE_METHOD = local`) built again and
nothing else, a new one gets the same calls as ever.

### arch (`tests/arch/`)

The structure checks: they read the source (two of them a build the other
suites made) and build nothing. `run-tests.sh` runs every `check-*.sh` and
`check-*.py` in the folder, in the order of their names.

- `check-paths.py`: every `/run`, `/boot/x7game` and `/share/system` path
  the code names is a row of `docs/CONTRACTS.md`, with each file that names
  it as its reader or writer. A new path or a new writer fails, and says
  which row to add. A path with more than one writer has to be a named
  exception, and that list can only get shorter. `self-paths.py` is its own
  test: a small tree, and one mistake for each rule.
- `check-lists.py`: the exception lists of `check-paths.py` have not grown
  since the base branch (`X7_ARCH_BASE`, else `origin/main`; a SKIP where
  there is none, or it has no lists). `self-lists.py` is its own test.
- `check-constants.sh`: the constants copied between programs agree (the
  save-state slots, `x7-launch`'s exit codes, the language ids and their
  order, the file names and command words that C, shell and the emulators'
  patches each spell out, and the lists of language ids written out in
  documents and tests). A family with no copy found fails.
- `check-sdk.sh`: `x7ui.h`'s prototypes, function-pointer typedefs,
  structs, enum values and `#define` values match `sdk-api.txt`, and every
  function the header names is declared, not only named in a comment.
- `check-layers.py`: every file of the frontend has a layer in
  `layers.map` (store, draw, widgets, services, pages, shell, with
  `br2-external/common` below them), and a lower layer includes no higher
  one, except the lines of `layers.allow`: today's list, which can only get
  shorter. A `.c` file declares none of another's names by hand, a
  program's parts (`docs/CONTRACTS.md`) count as one file, and draw and
  widgets write the stored settings only where `STORE_WRITERS` says.
  `self-layers.sh` is its own test.
- `check-weak.sh`: on the built frontends (the work directory of
  `builds.sh` or `pages.sh`, or `X7_ARCH_FE`): no weak reference left
  unresolved, and the strong hooks win over the weak ones.
- `check-size.sh`: the stripped MIPS programs against
  `size-baseline.txt`; a `WARN` line above 3 %, which `tests/run.sh`
  repeats under "warnings" and which fails nothing. A program missing
  from the MIPS build fails. After `builds.sh`, `check-size.sh --update`
  writes a new baseline.

Seconds, apart from about 10 s each for the paths and the constants.

### storscan (`tests/storscan/`)

`test_storscan.c` builds `storscan.c` with ASan + UBSan and runs it
against a fake X7DATA tree under `$X7TEST_TMP/x7storscan-<pid>/share`
(`tests/run.sh` sets `X7TEST_TMP` to its work directory; `/tmp` when run
alone). `tests/run.sh` copies the suite into the work directory and runs
`make` there, so no artifacts land in the repository. See
`storscan/README.md`.

## Dependencies

Required: `bash`, `gcc` (with ASan/UBSan, i.e. libasan/libubsan), `make`,
`python3` (stdlib only). Optional, each skipped with a message when
absent:

- `gcc-mipsel-linux-gnu` — the MIPS cross-compile passes
  (`apt install gcc-mipsel-linux-gnu`).
- BusyBox — the console's shell: the scripts, x7-launch and x7ui.sh run
  under it too (`X7_BUSYBOX`, else `busybox` on the PATH, else
  `/tmp/bbx/usr/bin/busybox`; `apt install busybox`). Not
  `busybox-static`: it runs its own applets (mount, date, pidof, ...)
  before the PATH, so the tests' stubs would be bypassed;
  `tests/lib/common.sh` finds that out and skips the BusyBox passes.
- Pillow — the PNG conversions of the snapshots and `cmpbase.py`, and the
  glyph tables re-baked (`apt install python3-pil`; 10.2.0 with FreeType
  2.13.2 for the re-bake).
- The pinned fonts (`tools/i18n/fetch-fonts.sh DIR`, then
  `X7_FONT_DIR=DIR`) and the source archives (`tests/osd/fetch-archives.sh
  DIR` and `tools/arcade/mkarcade.py --fetch-only --dl DIR`, then
  `X7_DL_DIR=DIR`).

## Local use (WSL)

From the repository root, in WSL:

```
./tests/run.sh
```

Or a single suite, e.g. the frontend pages alone:

```
tests/frontend/pages.sh
```

When a suite fails, rerun it with `X7TEST_KEEP=1` and look at the work
directory it prints (logs under `frontend/logs/`, snapshots under
`frontend/shots/` and `frontend/png/`).

The scenarios need `/dev/shm` on a different device than `$TMPDIR` — both
WSL and the CI runners satisfy this by default.

## CI

The full suites run on the developer's machine (WSL, `tests/run.sh`) before
a push: CI minutes are limited, so nothing runs them on a push or a pull
request. `.github/workflows/tests.yml` runs `tests/run.sh` when started by
hand (Actions > tests > Run workflow) or before a release, twice side by
side: on `ubuntu-24.04` with the MIPS
cross compiler (the MIPS passes) and on `ubuntu-latest` for the newest GCC
(no MIPS there: those passes are skipped). Each installs gcc, make,
python3, patch, curl, busybox (checked to run what is first on the PATH)
and python3-pil, and fetches the
emulators' and arcade cores' source archives (one cache for both) and the
pinned fonts (a cache of their own); it never touches the Buildroot
build. It runs with `X7TEST_STRICT=1`: a skip off the allow list fails it
(ubuntu-latest also allows the re-bake's "another Pillow/FreeType"). A
failed run keeps the suites' logs as an artifact for 7 days.

`.github/workflows/build.yml` (the SD card image) calls `tests.yml` for a
release (a pushed tag, or "release" ticked), beside the build: a release is
only published from a commit whose tests pass in CI. When one test job fails
by chance, "Re-run failed jobs" repeats that job alone and then publishes the
images already built. A dev build skips the tests.
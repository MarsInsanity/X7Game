# The test suites

Everything here runs from the repository, on Linux (WSL or CI). Nothing
writes inside the repository: each run makes one work directory
(`mktemp` under `$TMPDIR` or `/tmp`), puts its trees, builds, logs and
snapshots there, and removes it at the end — unless `X7TEST_KEEP=1`.

```
tests/run.sh                 everything, in order, with a summary
X7TEST_KEEP=1 tests/run.sh   keep the work directory (its path is printed)
tests/frontend/pages.sh      the frontend page scenarios alone
tests/frontend/smoke.sh      a quick build + a few snapshots
tests/frontend/builds.sh     the strict-flags compile checks alone
tests/frontend/chk.sh        the per-file compile check alone
tests/x7ui/run-tests.sh      x7ui and libx7ui.a alone
tests/arabic/run-tests.sh    Arabic text, layout helpers, the ar build
tests/hints/run-tests.sh     the hint line's D-pad pills (◄► and ▲▼)
tests/hwmon/run-tests.sh     the x7-hwmon tests alone
tests/osd/run-tests.sh       the emulators' X7_OSD patches (needs the archives)
tests/arcade/run-tests.sh    the built-in arcade names
tests/security/run-tests.sh  the security.c tests alone (optional module)
tests/storscan               the storscan tests alone (make run)
```

`tests/run.sh` runs the suites one after another — the builds are single
threaded and several use sanitizers, so nothing runs in parallel. The exit
status is non-zero when a suite failed; the summary at the end lists each
suite's verdict, time and skips.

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

### frontend (`tests/frontend/`)

The frontend is built from the Makefile's own `SOURCES` list (via
`mk_sources`, so modules not wired into the build — like `security.c`
today — stay out), with `-DX7_HEADLESS`, ASan + UBSan and strict warning
flags at zero warnings, in a copy outside the tree. The translation header
is generated with `tools/i18n/gen.py` against absolute `I18N_DIR` /
`I18N_GEN` paths.

- `builds.sh` — the Makefile's own targets (`make host`, native `make`)
  and the MIPS cross build, all `-Werror` with `-Wmissing-prototypes` /
  `-Wmissing-declarations`; then every source file once more with extra
  warnings (`-Wshadow`, `-Wstrict-prototypes`, `-Wformat=2`), headless and
  device code paths.
- `chk.sh` — the same per-file check object by object (memory is tight);
  host and MIPS.
- `pages.sh` — the whole frontend run: the ASan build, the sysconf unit
  test (`sysconftest.c`), `regress.sh` (the five scripted scenario runs
  plus the filesystem and pixel checks), then the page scenarios
  (`scenarios.sh`, `scenarios2.sh`): navigation, search, the apps tab,
  settings pages, the display contract, the clock, the reset, the
  in-game menu over a fake framebuffer (`igaux/`), the battery and
  overlay states, themes, languages.
- `views.sh` — the Games tab's views (Customization: Systems view, Games
  view), sourced by `pages.sh` or run alone: both lists in both themes and
  in German and Japanese, the buttons in list mode (moves, L2/R2 jumps, the
  letter badge, X, START, B, the launch and the return), the cartridge
  colours on the shelf, the Customization preview card (its slide, Reduce
  motion Max), the setting saved and used at once, a reset, and the shelf's
  work (one shelf per system, one drawing per pick, nothing slow while a
  button is held). `views_check.py` checks the snapshots `VW-*` and the
  logs.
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
  on `x7ui.sh` whose every call gets its own buttons;
- the start-up time of `x7ui msgbox` on the PC (printed);
- `guide-check.sh`: `docs/MAKING-APPS.md` against what is built: its files
  equal `apps-samples/`, the manifests pass `x7-launch`'s own checker, the
  AI prompt names every command, function, permission and folder, the
  five-minute app runs through its dialogs under dash (and BusyBox sh) with
  the guide's buttons, the C example builds against `libx7ui.a` alone and
  runs, `tools/apps/test_mkicon.py` passes.

### arabic (`tests/arabic/`)

`run-tests.sh` covers right-to-left text (docs/I18N.md, "Right-to-left
text"), with the frontend's own `common.sh`:

- `check.py` and `gen.py --check` with `ar.tsv`, Arabic behind
  `#ifdef X7_ARABIC`, and `NotoSansArabic.x7f` re-baked byte for byte when
  the pinned TTF is at `/tmp/arfont/dl/NotoSansArabic.ttf`;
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
- `pltest.c`: `i18n.c` built with `X7_ARABIC` picks Arabic's six plural
  forms by CLDR for 0 .. 1011 (100, 102, 110 included), German keeps its
  two;
- the touched files at zero warnings with strict flags, host and MIPS,
  with and without `X7_ARABIC` (MIPS object sizes printed);
- the frontend built with `X7_ARABIC` (ASan): `language=ar` in both
  themes, snapshots `AR-*` of the Settings list, System, Languages and
  home (not mirrored yet), the six plural forms; without the flag
  `language=ar` is English.

### hints (`tests/hints/`)

`run-tests.sh` draws hint lines with `HINT_DPAD_H` (◄► VIEW) and
`HINT_DPAD_V` (▲▼ MOVE) through `hints.c` in both themes, left to right and
right to left, and checks the pixels: the 34 x 20 pill in the hint-button
grey at the place the layout gives (x 497 for ◄► VIEW, as in the Battery
mock-up), rounded corners, each triangle's ink, ◄► its own mirror image,
▲ left of ▼ either way; the test build's log names them `DPAD-H` and
`DPAD-V`; `hints.c` at zero warnings, host and MIPS. Snapshots `HT-*`.

### hwmon (`tests/hwmon/`)

Builds the real `x7-hwmon.c` with its runtime paths rewritten into the
work directory (plus a test-only delay at the request-claim site, which
the script grep-verifies in the source) and runs `harness.c` against it:
the display channel contract, the battery states, the overlay states, the
poweroff path, and standby (real stand-in processes found through a fake
proc directory are really stopped and continued; a fake `amixer` logs the
stopped state and the backlight at each mixer change, which checks the
order: dark, recovery file, muted, paused, and back in reverse; the input
grab goes to a harness stub that can answer EBUSY, also grep-verified).
Then the MIPS cross compile, the init-script syntax check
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
integer-scaled picture the whole pill inside the display's window.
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
the core that runs it (built a second time with `GMETA_UNSUPPORTED`
defined, for the "not supported" mark). `x7-arcadeset`, built by the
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

### security (`tests/security/`) — optional

`test_security.c` plus the KDF bench, built against the frontend's
`security.c` with `SEC_FILE`/`SEC_USAGE_FILE`/`WORKDIR` pointed at the
work directory; then MIPS at `-O2`/`-Os` and host at `-O0`, all
zero-warning. `tests/run.sh` skips the suite when `security.c` is not
there (the module is not wired into the build yet).

### storscan (`tests/storscan/`) — optional

`test_storscan.c` builds `storscan.c` with ASan + UBSan and runs it
against a fake X7DATA tree under `$X7TEST_TMP/x7storscan-<pid>/share`
(`/tmp` when run alone). `tests/run.sh` copies the suite into the work
directory and runs `make` there, so no artifacts land in the repository.
Skipped when `storscan.c` is not there. See `storscan/README.md`.

## Dependencies

Required: `bash`, `gcc` (with ASan/UBSan, i.e. libasan/libubsan), `make`,
`python3` (stdlib only). Optional, each skipped with a message when
absent:

- `gcc-mipsel-linux-gnu` — the MIPS cross-compile passes
  (`apt install gcc-mipsel-linux-gnu`).
- BusyBox — the extra `sh -n` syntax check (looked for at
  `/tmp/bbx/usr/bin/busybox`).
- Pillow — the PNG conversions of the snapshots and `cmpbase.py`
  (`apt install python3-pil`).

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

`.github/workflows/tests.yml` runs `tests/run.sh` on every push and pull
request to `main`, twice side by side: on `ubuntu-24.04` with the MIPS
cross compiler (the MIPS passes) and on `ubuntu-latest` for the newest GCC
(no MIPS there: those passes are skipped). Each installs gcc, make,
python3, patch and curl, and fetches the emulators' and arcade cores'
source archives (one cache for both) for the osd and arcade suites; it
never touches the Buildroot build.
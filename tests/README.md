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
tests/hwmon/run-tests.sh     the x7-hwmon tests alone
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
request to `main` (`ubuntu-latest`), installing gcc, make, python3 and the
MIPS cross compiler; it never touches the Buildroot build.
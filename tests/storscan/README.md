# storscan host tests

Builds `storscan.c` from the frontend with AddressSanitizer and
UndefinedBehaviorSanitizer and runs it against a fake X7DATA tree under
`$X7TEST_TMP/x7storscan-<pid>/share` (`/tmp` when `X7TEST_TMP` is unset —
`tests/run.sh` points it at the run's work directory).

```
make run
```

The tree has every category, a multi-disc game folder with a `.m3u`, a
`.cue` + `.bin` game, RetroArch saves and state slots, PCSX4All states and
memory cards, symlinks and a FIFO (which must be skipped), a deep folder,
and `media/`, `gamelist.xml` and a stray save in a rom folder (which must
count in Games but not become game rows).

The tests check the category sums, the per-game totals, that a stepped
scan equals a one-shot scan, that each step stays short, the cache round
trip and rejection of a damaged cache, the cheap changed check, and both
clean-ups (dry run and action) including that configs, saves, the
support log and the thumbnails survive (the thumbnails are never
cleared: they cannot be fetched again without a network).

Every byte is counted (more trees under the same directory):

- `big`: 3000 PS1 discs as `.cue` + `.bin` (multi-track sheets, sheets
  naming a missing track, tracks no sheet names; about half the tracks
  come before their sheet in readdir order, whatever the file system's
  order is), 300 game folders, 60 system folders, a system of 2500
  games, a 244-byte name, a path over 600 bytes, a file 40 folders deep.
  Games must equal the sum of every file under `roms/` exactly, System
  only `system/`'s files, the rows plus the unmatched bytes must equal
  Games, nothing may be skipped; stepped scan, cache round trip, and a
  rescan after the cache write finding no change.
- `cap`: more games than `STORS_MAX_GAMES`: every byte still in Games,
  the rest as unmatched.
- `unread`: a path longer than `PATH_MAX` and a folder that cannot be
  opened (not checked as root): only their bytes are missing, and the
  scan says it skipped something.
- `split`: `storscan_split()`, how statvfs's used beyond the sums is
  shared between the file system's overhead (System) and the bytes the
  scan did not see (shown apart past 2 % of the card, 1 GB at most).

- `deep`, `deepsys`: the cheap changed check after a cached scan: a 24 MB
  file four folders deep (no watched stamp moves) is noticed by the
  card's used bytes; what RetroArch writes under `system/` after a game is
  no change.
- `long`: save keys are whole or nothing: a 70-character game name keeps
  its save and state (the key was once cut at 63 bytes), a 150-character
  one gets no key and no saves, and its delete is refused.
- `sdeep`: a state whose folder is past 160 bytes: "delete old" must not
  write past its buffers (ASan).
- `scap`: more states than one "delete old" takes: it says partly (-1).

The trees are removed at the end.

`make run` then runs `reopen.sh` (alone: `make scenario`, or
`bash tests/storscan/reopen.sh`): the frontend's ASan test build
(`tests/frontend/common.sh`, in a work directory and a `/share` of its
own) drives Settings > Storage > Games: opened, left and opened again
with no cache while the first scan runs, with the cache, with the cache
and a scan running (the card changed), after leaving the Settings tab,
after leaving Storage in the middle of a first scan, and on a card with
no games. From the test build's `storage list` log lines and the
snapshots: every visit shows the rows or "Checking the card... N%",
never an empty list where there are games and never a blank list area;
the empty message only once the card is read; the progress never goes
back.

Then `gone.sh` (alone: `bash tests/storscan/gone.sh`): on Storage >
Games, a game's save states deleted, then the game with its saves and
states, while the rescan the first delete started still runs (one entry a
frame): the list has one row fewer at once, before the rescan ends.

MIPS cross-compile, no warnings:

```
mipsel-linux-gnu-gcc -std=gnu11 -O2 -mips32r2 \
  -D_FILE_OFFSET_BITS=64 -D_LARGEFILE_SOURCE -D_LARGEFILE64_SOURCE \
  -Wall -Wextra -Werror -c $SRC/storscan.c -o /tmp/storscan-mips.o
```

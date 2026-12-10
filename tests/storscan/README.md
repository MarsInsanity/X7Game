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

Deleting one file of a file category (`storscan_delete_item()`, in
`test_storscan`): every refusal (a path that climbs out, an absolute one,
an empty, "." or backslash part, a folder, a missing file, another
category's folder, a link to a BIOS file, a path through a linked folder,
a FIFO, Games, Saves, BIOS and System, an app's folders, a path past
`PATH_MAX`), nothing touched by any of them; a dry run; each category's
delete; the Photos total after a rescan; a path longer than a list item
holds is listed, marked cut (and the mark survives the cache).

`test_thumb` (thumb.c, the photo thumbnails; `fixtures/make.py` made the
kept pictures): the PNGs and JPEGs (baseline and progressive, RGB, RGBA,
grey) come out the right size and the right way round, in this process
and through the child, the same; a PNG cut in half, a JPEG cut short, a
header and noise, a GIF, a BMP, text, a 20000 x 20000 header, a picture
past the pixel bound and one needing more than the decoder's heap all
come out as "no picture" through the child, never a crash or a hang; a
folder, a FIFO, a link, an empty file and a relative path are not even
started; a cancel ends and reaps the child. The valid pictures are
decoded in the test's own process with UBSan stopping on any report.

`make run` then runs `reopen.sh` and `photos.sh` (alone: `make scenario`, or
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

`photos.sh`, on a card two thirds free with a screenshot, a photo, a
picture too big to open, one with a name too long for the list and one
that is no picture: in both themes, the print on the ledge shows the
thumbnail (its red and blue halves found on the screen), the big one and
the one that is no picture show none, the long name gets none; X, Delete
and the confirmation (a dry run of the picked file) for a photo and for
a song: the file gone, the others kept, exactly its bytes freed, a toast,
a rescan; the long name's Delete is off and the file stays; the BIOS file
is untouched. And the storage block: the light page's Free part light
and apart from System's grey, the dark page's still dark.
(`X7FE_THUMB_WAIT=1` makes the test build wait for each picture, so the
result does not depend on how fast the PC decodes.)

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

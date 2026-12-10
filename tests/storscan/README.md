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

MIPS cross-compile, no warnings:

```
mipsel-linux-gnu-gcc -std=gnu11 -O2 -mips32r2 \
  -D_FILE_OFFSET_BITS=64 -D_LARGEFILE_SOURCE -D_LARGEFILE64_SOURCE \
  -Wall -Wextra -Werror -c $SRC/storscan.c -o /tmp/storscan-mips.o
```

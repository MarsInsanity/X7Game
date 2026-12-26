#!/bin/bash
# x7disks (from X7 Game's sf2000-uae-amiga-emulator fork): a tiny .ipf
# written by the test and read as the Atari ST's disk controller does, zips
# with up to 25 disks (their names, order, the disk that boots, leftovers of
# a killed game) and broken IPFs and zips. No game files, no network.
set -u
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
. "$REPO/tests/lib/common.sh"
x7_work_init
WORK=$X7TEST_WORK/disks
rm -rf "$WORK"
mkdir -p "$WORK"
rc=0

# fork-src.sh <package> <what>: 0 prints the unpacked source, 1 skips, 2 fails.
# It unpacks into $WORK, which goes with the rest of X7TEST_WORK
fork_src() {	# fork_src <package> <what> <var>
	local out
	out=$(TMPDIR=$WORK bash "$REPO/tests/lib/fork-src.sh" "$1" "$2")
	case $? in
	0) printf -v "$3" '%s' "$out" ;;
	1) echo "$out"; exit "$rc" ;;	# what ran before it may have failed
	*) echo "$out"; exit 1 ;;
	esac
}
fork_src libretro-uae "tests/disks" SRC

echo "== build and run test_disks =="
if gcc -std=gnu11 -O2 -Wall -Wextra -I"$SRC" \
	-o "$WORK/test_disks" "$HERE/test_disks.c" "$SRC/x7disks.c" -lz; then
	"$WORK/test_disks" "$WORK" || rc=1
else
	echo "FAIL: test_disks does not build"
	rc=1
fi

# the same with the address and undefined behaviour checks
echo "== ASan and UBSan =="
if gcc -std=gnu11 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all \
	-I"$SRC" -o "$WORK/test_disks_san" "$HERE/test_disks.c" "$SRC/x7disks.c" -lz; then
	ASAN_OPTIONS=detect_leaks=1 "$WORK/test_disks_san" "$WORK" > "$WORK/san.out" 2>&1 \
		|| rc=1
	tail -n 3 "$WORK/san.out"
else
	echo "FAIL: test_disks does not build with sanitizers"
	rc=1
fi

# castaway must use the very same x7disks as uae: a fix in one may not be lost
fork_src libretro-castaway "tests/disks' castaway comparison" CAS_SRC
echo "== castaway's x7disks matches uae's =="
if cmp -s "$SRC/x7disks.c" "$CAS_SRC/x7disks.c" &&
   cmp -s "$SRC/x7disks.h" "$CAS_SRC/x7disks.h"; then
	echo "ok: castaway's x7disks matches uae's"
else
	echo "FAIL: castaway's x7disks differs from uae's"
	rc=1
fi

[ "$rc" = 0 ] && echo "ok: x7disks"
exit "$rc"

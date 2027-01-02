#!/bin/bash
# The in-game menu's way to the buttons (input.c's watch_*, the console's
# build) over fake evdev devices, under ASan + UBSan; then input.c cross-
# compiled for the console with -Wall -Wextra and no warnings.
set -u
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
SRC=${X7_SRC:-$REPO/br2-external/package/x7-frontend/src}
. "$REPO/tests/lib/common.sh"
x7_work_init
WORK=$X7TEST_WORK/input
rc=0
rm -rf "$WORK"
mkdir -p "$WORK"

echo "== watch_* over fake devices (ASan + UBSan) =="
if gcc -std=gnu11 -Wall -Wextra -Wno-unused-parameter -O1 -g \
	-fsanitize=address,undefined -fno-sanitize-recover=all \
	-I"$SRC" -o "$WORK/test" "$HERE/test_watch.c" "$SRC/input.c" \
	"$SRC/hooktab.c" \
	-Wl,--wrap=open,--wrap=read,--wrap=__read_chk,--wrap=close,--wrap=ioctl,--wrap=opendir,--wrap=readdir,--wrap=closedir,--wrap=realloc \
	2>"$WORK/build.log"; then
	"$WORK/test" || rc=1
else
	echo "build FAILED"; cat "$WORK/build.log"; rc=1
fi

echo "== gamepad integration over fake devices (ASan + UBSan) =="
if gcc -std=gnu11 -Wall -Wextra -Wno-unused-parameter -Wno-unused-function \
	-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all \
	--param asan-globals=0 -ffunction-sections -fdata-sections \
	-I"$SRC" -o "$WORK/test-gamepad" "$HERE/test_gamepad_integration.c" \
	"$SRC/input.c" "$SRC/hooktab.c" -Wl,--gc-sections \
	-Wl,--wrap=open,--wrap=read,--wrap=__read_chk,--wrap=close,--wrap=ioctl,--wrap=opendir,--wrap=readdir,--wrap=closedir,--wrap=realloc \
	2>"$WORK/build-gamepad.log"; then
	ASAN_OPTIONS=detect_leaks=1 "$WORK/test-gamepad" || rc=1
else
	echo "gamepad integration build FAILED"; cat "$WORK/build-gamepad.log"; rc=1
fi

echo "== MIPS cross-compile with -Wall -Wextra =="
if have_mips; then
	if mipsel-linux-gnu-gcc -std=gnu11 -Wall -Wextra -Wno-unused-parameter \
		-O2 -I"$SRC" -c "$SRC/input.c" -o "$WORK/input-mips.o" \
		2>"$WORK/warn.txt" && [ ! -s "$WORK/warn.txt" ]; then
		echo "-O2: clean"
	else
		echo "MIPS build: warnings or failure"; cat "$WORK/warn.txt"; rc=1
	fi
else
	x7_skip "the MIPS cross-compile - no mipsel-linux-gnu-gcc"
fi
echo "== input: $([ "$rc" -eq 0 ] && echo PASS || echo FAIL) =="
exit "$rc"

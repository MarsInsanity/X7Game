#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# run-tests - the hint line's D-pad pills (hints.c): HINT_DPAD_H and
# HINT_DPAD_V drawn in both themes, left to right and right to left, with
# pixel checks; the test build's log names them; zero warnings (ASan,
# strict, MIPS). X7TEST_KEEP=1 keeps the snapshots (PNG too with Pillow).
set -u
HT=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
REPO=$(cd "$HT/../.." && pwd)
SRC=${X7_SRC:-$REPO/br2-external/package/x7-frontend/src}
. "$REPO/tests/lib/common.sh"
x7_work_init
W=$X7TEST_WORK/hints
mkdir -p "$W/shots"
fail=0
STRICT="-Wall -Wextra -Wno-unused-parameter -Wmissing-prototypes \
-Wmissing-declarations -Wshadow -Wstrict-prototypes -Wformat=2 -Werror"

echo "== the D-pad pills =="
# (hooktab.c: the table of hooks theme.c calls through, left empty)
if gcc -std=gnu11 -O1 -g -fsanitize=address,undefined -DX7_HEADLESS \
    $STRICT -I"$SRC" -o "$W/hinttest" "$HT/hinttest.c" "$SRC/hints.c" \
    "$SRC/gfx.c" "$SRC/theme.c" "$SRC/bootfile.c" "$SRC/sysconf.c" \
    "$SRC/cfgwrite.c" "$SRC/cjkfont.c" "$SRC/textshape.c" \
    "$SRC/mirror.c" "$SRC/icons.c" "$SRC/hooktab.c" \
    -lm 2>"$W/build.log"; then
	echo "ok: hinttest builds (ASan, strict, zero warnings)"
	ASAN_OPTIONS=detect_leaks=0 "$W/hinttest" "$W/shots" \
		2>"$W/run.err" || fail=1
	if grep -q 'hints \[DPAD-H VIEW\] \[B BACK\]' "$W/run.err" &&
	    grep -q 'hints \[DPAD-V MOVE\] \[B BACK\]' "$W/run.err"; then
		echo "ok: the test build's log names them DPAD-H and DPAD-V"
	else
		echo "FAIL: the hint log"; cat "$W/run.err"; fail=1
	fi
else
	echo "FAIL: hinttest"; cat "$W/build.log"; fail=1
fi
for d in "-DX7_HEADLESS" ""; do
	gcc -std=gnu11 -O2 $d $STRICT -I"$SRC" -c -o "$W/h.o" "$SRC/hints.c" ||
		fail=1
	if have_mips; then
		mipsel-linux-gnu-gcc -march=mips32r2 -O2 -std=gnu11 -ffast-math \
		    $d $STRICT -I"$SRC" -c -o "$W/m.o" "$SRC/hints.c" || fail=1
	fi
done
have_mips || x7_skip "hints.c for MIPS - no mipsel-linux-gnu-gcc"
[ $fail = 0 ] && echo "ok: hints.c, strict -Werror, host and MIPS"
if python3 -c 'import PIL' 2>/dev/null; then
	python3 - "$W/shots" <<'EOF'
import os, sys
from PIL import Image
d = sys.argv[1]
for f in os.listdir(d):
    if f.endswith('.ppm'):
        Image.open(os.path.join(d, f)).save(os.path.join(d, f[:-4] + '.png'))
EOF
fi
echo
[ $fail = 0 ] && echo "ALL HINT TESTS PASSED" || echo "SOME HINT TESTS FAILED"
exit $fail

#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# run-tests - Thai: the two marks of a syllable. The table (check.py, the
# raised copies' bake), the drawing (thaitest.c, with gfx.c and
# cjkfont.c): a tone after an upper vowel is drawn strictly above the
# vowel, a mark straight over a consonant or after a below vowel keeps its
# band, the tone's zero advance keeps every width, and a sample sheet of
# the words; then the touched files at zero warnings.
#
#   tests/thai/run-tests.sh          (X7TEST_KEEP=1 keeps the snapshots)
#
# Needs gcc and python3; Pillow only to turn the snapshots into PNGs.
set -u
TH=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
X7FE_SUBDIR=thai-fe
. "$TH/../frontend/common.sh"
HERE=$TH
TS=$X7TEST_WORK/thai
mkdir -p "$TS/gen" "$TS/shots" "$LOG" "$OUT"
STRICT="-Wall -Wextra -Wno-unused-parameter -Wmissing-prototypes \
-Wmissing-declarations -Wshadow -Wstrict-prototypes -Wformat=2 -Werror"
ASAN="-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all"
fail=${fail:-0}

echo "== the translations and the glyph table =="
ck "check.py: 0 errors in every language, th included" \
	python3 -B "$REPO/tools/i18n/check.py"
ck "gen.py --check: nothing left out" \
	python3 -B "$REPO/tools/i18n/gen.py" "$REPO/assets/i18n" \
	"$TS/gen/i18n_data.h" --check
# (NotoSansThai.x7f re-baked byte for byte, raised copies included:
# tests/run.sh's i18n suite, tools/i18n/rebake-check.sh, with the other
# tables)

echo "== drawing: the stack, the widths, the sheet =="
# (hooktab.c: the table of hooks theme.c calls through, left empty)
TT="$HERE/thaitest.c $SRC/gfx.c $SRC/cjkfont.c $SRC/textshape.c \
$SRC/mirror.c $SRC/icons.c $SRC/theme.c $SRC/bootfile.c $SRC/sysconf.c \
$SRC/cfgwrite.c $SRC/hooktab.c"
TROOT=$TS/root
mkdir -p "$TROOT/usr/share/x7game/frontend/fonts"
cp "$REPO"/assets/i18n/fonts/*.x7f "$TROOT/usr/share/x7game/frontend/fonts/"
if gcc -std=gnu11 -DX7_HEADLESS $ASAN $STRICT -I"$SRC" -I"$TS/gen" \
    -o "$TS/thaitest" $TT -lm 2>"$TS/thaitest.log"; then
	echo "ok: thaitest builds (ASan, strict, zero warnings)"
	X7FE_ROOT=$TROOT ASAN_OPTIONS=detect_leaks=0 "$TS/thaitest" \
		"$TS/shots" || fail=1
else
	echo "FAIL: thaitest"; cat "$TS/thaitest.log"; fail=1
fi

echo "== builds: zero warnings, host =="
bad=0
for f in cjkfont gfx; do
	gcc -O2 -std=gnu11 -DX7_HEADLESS $STRICT -I"$SRC" -I"$TS/gen" \
	    -c -o "$TS/$f.o" "$SRC/$f.c" 2>>"$TS/host.log" || bad=1
done
ck "host, strict -Werror: cjkfont gfx" test $bad = 0
[ -s "$TS/host.log" ] && cat "$TS/host.log"

if png_available; then
	cp "$TS"/shots/*.ppm "$OUT"/ 2>/dev/null
	python3 - "$OUT" <<'EOF'
import os, sys
from PIL import Image
d = sys.argv[1]
for f in os.listdir(d):
    if f.startswith('TH-') and f.endswith('.ppm'):
        Image.open(os.path.join(d, f)).save(os.path.join(d, f[:-4] + '.png'))
EOF
	echo "snapshots: $OUT/TH-*.png"
fi
echo
[ "$fail" = 0 ] && echo "ALL THAI TESTS PASSED" || echo "SOME THAI TESTS FAILED"
exit $fail

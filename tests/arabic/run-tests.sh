#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# run-tests - Arabic: the translations and font table (check.py, gen.py),
# the shaping and bidi order (C against the Python reference), the text
# drawing and layout helpers (gfxtest, with a sample sheet in both
# themes), zero-warning builds (strict, ASan, MIPS, with and without
# X7_ARABIC), and the frontend itself in Arabic with X7_ARABIC: the
# Settings list, System and Languages, both themes (not mirrored yet).
#
#   tests/arabic/run-tests.sh        (X7TEST_KEEP=1 keeps the snapshots)
#
# Needs gcc, python3; mipsel-linux-gnu-gcc for the MIPS builds (skipped
# without it); Pillow only to turn the snapshots into PNGs.
set -u
AR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
. "$AR/../frontend/common.sh"
HERE=$AR
TS=$X7TEST_WORK/arabic
mkdir -p "$TS/gen" "$TS/shots" "$LOG" "$OUT"
STRICT="-Wall -Wextra -Wno-unused-parameter -Wmissing-prototypes \
-Wmissing-declarations -Wshadow -Wstrict-prototypes -Wformat=2 -Werror"
ASAN="-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all"

echo "== the translations and the glyph table =="
ck "check.py: 0 errors in every language, ar included" \
	python3 -B "$REPO/tools/i18n/check.py"
ck "gen.py --check: nothing left out" \
	python3 -B "$REPO/tools/i18n/gen.py" "$REPO/assets/i18n" \
	"$TS/gen/i18n_data.h" --check
ck "gen.py: Arabic is behind X7_ARABIC, in the strings and the list" \
	test "$(grep -c '^#ifdef X7_ARABIC' "$TS/gen/i18n_data.h")" = 2
ck "mkfont_cjk.py --arabic re-bakes NotoSansArabic.x7f byte for byte" \
	bash -c "[ ! -f /tmp/arfont/dl/NotoSansArabic.ttf ] && exit 0;
		python3 -B '$REPO/tools/i18n/mkfont_cjk.py' \
		--font /tmp/arfont/dl/NotoSansArabic.ttf \
		--translations '$REPO/assets/i18n' --langs ar --arabic \
		--out '$TS/ar.x7f' && cmp '$TS/ar.x7f' \
		'$REPO/assets/i18n/fonts/NotoSansArabic.x7f'"

echo "== shaping and bidi: C against the Python reference =="
if gcc -std=gnu11 $ASAN $STRICT -I"$SRC" -o "$TS/tsdump" \
    "$HERE/tsdump.c" "$SRC/textshape.c" 2>"$TS/tsdump.log"; then
	echo "ok: tsdump builds (ASan, strict, zero warnings)"
	ASAN_OPTIONS=detect_leaks=0 python3 -B "$HERE/test_arabic.py" \
		"$TS/tsdump" || fail=1
else
	echo "FAIL: tsdump"; cat "$TS/tsdump.log"; fail=1
fi

echo "== drawing: measure = draw, cuts, lines, mirror.h, the sheet =="
GT="$HERE/gfxtest.c $SRC/gfx.c $SRC/cjkfont.c $SRC/textshape.c \
$SRC/mirror.c $SRC/icons.c $SRC/theme.c $SRC/bootfile.c $SRC/sysconf.c"
GTROOT=$TS/root
mkdir -p "$GTROOT/usr/share/x7game/frontend/fonts"
cp "$REPO"/assets/i18n/fonts/*.x7f "$GTROOT/usr/share/x7game/frontend/fonts/"
if gcc -std=gnu11 -DX7_HEADLESS $ASAN $STRICT -I"$SRC" -I"$TS/gen" \
    -o "$TS/gfxtest" $GT -lm 2>"$TS/gfxtest.log"; then
	echo "ok: gfxtest builds (ASan, strict, zero warnings)"
	X7FE_ROOT=$GTROOT ASAN_OPTIONS=detect_leaks=0 "$TS/gfxtest" \
		"$TS/shots" || fail=1
else
	echo "FAIL: gfxtest"; cat "$TS/gfxtest.log"; fail=1
fi

echo "== plurals: i18n.c's six forms (X7_ARABIC) =="
PL="$HERE/pltest.c $SRC/i18n.c $SRC/bootfile.c $SRC/sysconf.c \
$SRC/cjkfont.c $SRC/gfx.c $SRC/textshape.c"
mkdir -p "$TS/plroot"
if gcc -std=gnu11 -DX7_HEADLESS -DX7_ARABIC $ASAN $STRICT -I"$SRC" \
    -I"$TS/gen" -o "$TS/pltest" $PL -lm 2>"$TS/pltest.log"; then
	X7FE_ROOT=$TS/plroot ASAN_OPTIONS=detect_leaks=0 "$TS/pltest" || fail=1
else
	echo "FAIL: pltest"; cat "$TS/pltest.log"; fail=1
fi

echo "== builds: zero warnings, host and MIPS, with and without X7_ARABIC =="
FILES="textshape gfx cjkfont i18n mirror icons hints x7ui_core legal"
for d in "" "-DX7_ARABIC"; do
	bad=0
	for f in $FILES; do
		gcc -O2 -std=gnu11 -DX7_HEADLESS $d $STRICT -I"$SRC" \
		    -I"$TS/gen" -c -o "$TS/o.o" "$SRC/$f.c" \
		    2>>"$TS/host.log" || bad=1
	done
	ck "host, strict -Werror ${d:-(no flag)}: $FILES" test $bad = 0
	if command -v mipsel-linux-gnu-gcc >/dev/null; then
		bad=0
		for f in $FILES; do
			mipsel-linux-gnu-gcc -march=mips32r2 -O2 -std=gnu11 \
			    -ffast-math $d $STRICT -I"$SRC" -I"$TS/gen" -c \
			    -o "$TS/m-$f.o" "$SRC/$f.c" \
			    2>>"$TS/mips.log" || bad=1
		done
		ck "MIPS, strict -Werror ${d:-(no flag)}: $FILES" test $bad = 0
	else
		echo "skip: no mipsel-linux-gnu-gcc"
	fi
done
[ -s "$TS/host.log" ] && cat "$TS/host.log"
[ -s "$TS/mips.log" ] && cat "$TS/mips.log"
if command -v mipsel-linux-gnu-size >/dev/null; then
	echo "-- MIPS object sizes (text data bss):"
	mipsel-linux-gnu-size "$TS/m-textshape.o" "$TS/m-mirror.o" | tail -n +2
fi

echo "== the frontend in Arabic (X7_ARABIC, ASan), not mirrored yet =="
mkdir -p "$LOG/gen"
cp "$TS/gen/i18n_data.h" "$LOG/gen/"
build_ar() {	# build_ar <out> <flags>
	gcc -O1 -g -fsanitize=address,undefined -std=gnu11 -DX7_HEADLESS $2 \
	    -Wall -Wextra -Wno-unused-parameter -Wmissing-prototypes \
	    -Wmissing-declarations -I"$SRC" -I"$LOG/gen" -o "$1" \
	    $(mk_sources "$SRC" | tr ' ' '\n' | sed "s|^|$SRC/|") \
	    -lm 2>"$1.log" && [ ! -s "$1.log" ]
}
if build_ar "$BIN" -DX7_ARABIC; then
	echo "ok: x7-frontend with X7_ARABIC, ASan, zero warnings"
	mktree "$PGROOT"
	SET='w300,R1,w500,R1,w600'
	for th in light dark; do
		mktree "$PGROOT"
		printf 'language=ar\ntheme=%s\n' $th \
			>>"$PGROOT/share/system/x7-settings.cfg"
		run ar-$th "$PGROOT" "$SET,sAR-$th-settings,D,D,D,D,D,A,w500,sAR-$th-system,A,w600,sAR-$th-languages,B,w500,B,w500,L1,w600,sAR-$th-home,q" X7FE_I18N_DUMP=1
	done
	E=$LOG/ar-light.err
	ck "the plural rule: 0 1 2 3 11 101 games in Arabic" \
		bash -c "grep -q 'i18n ar 0 لا ألعاب' $E &&
			grep -q 'i18n ar 1 لعبة واحدة' $E &&
			grep -q 'i18n ar 2 لعبتان' $E &&
			grep -q 'i18n ar 3 3 ألعاب' $E &&
			grep -q 'i18n ar 11 11 لعبة' $E &&
			grep -q 'i18n ar 101 101 لعبة' $E"
	ck "Arabic is the UI language: T(Settings) = الإعدادات" \
		grep -q 'i18n ar T Settings=الإعدادات' "$E"
	for th in light dark; do
		for p in settings system languages home; do
			ck "snapshot AR-$th-$p" test -s "$OUT/AR-$th-$p.ppm"
		done
	done
	mktree "$PGROOT"
	run en-light "$PGROOT" "$SET,sEN-light-settings,q"
	ck "the Settings list in Arabic is not the English one (text drawn)" \
		bash -c "! cmp -s '$OUT/AR-light-settings.ppm' '$OUT/EN-light-settings.ppm'"
else
	echo "FAIL: x7-frontend with X7_ARABIC"; cat "$BIN.log"; fail=1
fi
# without the flag Arabic is not offered and language=ar means English
if build_ar "$BIN.plain" ""; then
	mktree "$PGROOT"
	printf 'language=ar\n' >>"$PGROOT/share/system/x7-settings.cfg"
	mv "$BIN.plain" "$BIN"
	run ar-plain "$PGROOT" "w300,q" X7FE_I18N_DUMP=1
	ck "without X7_ARABIC: no Arabic table, language=ar is English" \
		bash -c "! grep -q 'i18n ar ' '$LOG/ar-plain.err' &&
			grep -q 'i18n en T Settings=Settings' '$LOG/ar-plain.err'"
else
	echo "FAIL: x7-frontend without X7_ARABIC"; fail=1
fi

if png_available; then
	cp "$TS"/shots/*.ppm "$OUT"/ 2>/dev/null
	python3 - "$OUT" <<'EOF'
import os, sys
from PIL import Image
d = sys.argv[1]
for f in os.listdir(d):
    if f.startswith('AR-') and f.endswith('.ppm'):
        Image.open(os.path.join(d, f)).save(os.path.join(d, f[:-4] + '.png'))
EOF
	echo "snapshots: $OUT/AR-*.png"
fi
echo
[ "$fail" = 0 ] && echo "ALL ARABIC TESTS PASSED" || echo "SOME ARABIC TESTS FAILED"
exit $fail

#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# run-tests - Arabic: the translations and font table (check.py, gen.py),
# the shaping and bidi order (C against the Python reference), the text
# drawing and layout helpers (gfxtest, with a sample sheet in both
# themes), zero-warning builds (strict, ASan, MIPS), the right-to-left lint
# (tools/i18n/rtl-lint.py), and the frontend itself in Arabic (in every
# build since docs/RTL-PLAN.md 5): the Settings list, System and
# Languages, both themes, then the tour of the right-to-left harness's
# walks (no '?' glyph, nothing off either edge, no overlap on the hint
# row: artour.py), the boot screen from the boot copy alone, and Arabic
# picked on the Languages page of an English UI. tests/frontend/rtl.sh
# holds the mirrored pages to the left-to-right ones.
#
#   tests/arabic/run-tests.sh        (X7TEST_KEEP=1 keeps the snapshots)
#
# Needs gcc, python3; mipsel-linux-gnu-gcc for the MIPS builds (skipped
# without it); Pillow only to turn the snapshots into PNGs.
set -u
AR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
# a frontend directory of its own: frontend/pages' binary, tree and
# snapshots stay as they were
X7FE_SUBDIR=arabic-fe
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
# the tenth entry of the language list is Arabic's
lang10_ar() {
	awk '/i18n_langs\[\] = \{/ { on = 1; next } on && /^\};/ { exit }
	     on && ++n == 10' "$1" | grep -q '{ "ar", '
}
ck "gen.py: Arabic in every build: no #if in the tables" \
	bash -c "! grep -q '^#if' '$TS/gen/i18n_data.h'"
ck "gen.py: Arabic is the tenth language" lang10_ar "$TS/gen/i18n_data.h"
ck "rtl-lint.py: its self-test" \
	python3 -B "$REPO/tools/i18n/rtl-lint.py" --selftest
ck "rtl-lint.py: the files marked mirrored, no double mirroring" \
	python3 -B "$REPO/tools/i18n/rtl-lint.py" --src "$SRC"
# (NotoSansArabic.x7f re-baked byte for byte: tests/run.sh's i18n suite,
# tools/i18n/rebake-check.sh, with the other tables)

echo "== shaping and bidi: C against the Python reference =="
if gcc -std=gnu11 $ASAN $STRICT -I"$SRC" -o "$TS/tsdump" \
    "$HERE/tsdump.c" "$SRC/textshape.c" 2>"$TS/tsdump.log"; then
	echo "ok: tsdump builds (ASan, strict, zero warnings)"
	ASAN_OPTIONS=detect_leaks=0 python3 -B "$HERE/test_arabic.py" \
		"$TS/tsdump" || fail=1
else
	echo "FAIL: tsdump"; cat "$TS/tsdump.log"; fail=1
fi

# (hooktab.c: the table of hooks theme.c and i18n.c call through, left empty)
echo "== drawing: measure = draw, cuts, lines, mirror.h, the sheet =="
GT="$HERE/gfxtest.c $SRC/gfx.c $SRC/cjkfont.c $SRC/textshape.c \
$SRC/mirror.c $SRC/icons.c $SRC/theme.c $SRC/bootfile.c $SRC/sysconf.c \
$SRC/cfgwrite.c $SRC/hooktab.c"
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

echo "== plurals: i18n.c's six forms =="
PL="$HERE/pltest.c $SRC/i18n.c $SRC/bootfile.c $SRC/sysconf.c \
$SRC/cjkfont.c $SRC/gfx.c $SRC/textshape.c $SRC/cfgwrite.c $SRC/hooktab.c"
mkdir -p "$TS/plroot"
if gcc -std=gnu11 -DX7_HEADLESS $ASAN $STRICT -I"$SRC" \
    -I"$TS/gen" -o "$TS/pltest" $PL -lm 2>"$TS/pltest.log"; then
	X7FE_ROOT=$TS/plroot ASAN_OPTIONS=detect_leaks=0 "$TS/pltest" || fail=1
else
	echo "FAIL: pltest"; cat "$TS/pltest.log"; fail=1
fi

echo "== builds: zero warnings, host and MIPS =="
FILES="textshape gfx cjkfont i18n mirror icons hints x7ui_core legal"
bad=0
for f in $FILES; do
	gcc -O2 -std=gnu11 -DX7_HEADLESS $STRICT -I"$SRC" \
	    -I"$TS/gen" -c -o "$TS/o.o" "$SRC/$f.c" \
	    2>>"$TS/host.log" || bad=1
done
ck "host, strict -Werror: $FILES" test $bad = 0
if command -v mipsel-linux-gnu-gcc >/dev/null; then
	bad=0
	for f in $FILES; do
		mipsel-linux-gnu-gcc -march=mips32r2 -O2 -std=gnu11 \
		    -ffast-math $STRICT -I"$SRC" -I"$TS/gen" -c \
		    -o "$TS/m-$f.o" "$SRC/$f.c" \
		    2>>"$TS/mips.log" || bad=1
	done
	ck "MIPS, strict -Werror: $FILES" test $bad = 0
else
	echo "skip: no mipsel-linux-gnu-gcc"
fi
[ -s "$TS/host.log" ] && cat "$TS/host.log"
[ -s "$TS/mips.log" ] && cat "$TS/mips.log"
if command -v mipsel-linux-gnu-size >/dev/null; then
	# i18n.o: every language's strings (docs/RTL-PLAN.md 5: the plural
	# forms out of line keep Arabic's six slots off the plain strings)
	echo "-- MIPS object sizes (text data bss):"
	mipsel-linux-gnu-size "$TS/m-textshape.o" "$TS/m-mirror.o" \
		"$TS/m-i18n.o" | tail -n +2
fi

echo "== the frontend in Arabic (ASan) =="
# (build_fe: frontend/common.sh's test build, ASan, zero warnings; made
# once per run)
if build_fe "$BIN"; then
	echo "ok: x7-frontend, ASan, zero warnings"
	mktree "$PGROOT"
	. "$REPO/tests/frontend/rtlwalks.sh"
	# the keys as an Arabic UI takes them (L1/R1 swapped, ...)
	armap=rtl_mirror_toks
	SET='w300,R1,w500,R1,w600'
	for th in light dark; do
		mktree "$PGROOT"
		printf 'language=ar\ntheme=%s\n' $th \
			>>"$PGROOT/share/system/x7-settings.cfg"
		run ar-$th "$PGROOT" "$($armap "$SET,sAR-$th-settings,D,D,D,D,D,D,D,A,w500,sAR-$th-system,A,w600,sAR-$th-languages,B,w500,B,w500,L1,w600,sAR-$th-home,q")" X7FE_I18N_DUMP=1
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

	# The tour in Arabic (docs/RTL-PLAN.md 4.4): the right-to-left
	# harness's walks (tests/frontend/rtlwalks.sh, keys as an Arabic UI
	# presses them), each snapshot with its draw log: no '?' glyph,
	# nothing off either edge, no overlap on the hint row (artour.py)
	echo "== the Arabic tour: the walks, no '?', nothing off an edge =="
	# (the keys: $armap, above)
	rtl_walks_init
	ART=
	for w in $RTL_WALKS; do
		mktree "$PGROOT"
		cfg=RTL_CFG_$w
		toks=RTL_TOKS_$w
		envv=RTL_ENV_$w
		extra=()
		[ -n "${!envv:-}" ] && extra=("${!envv}")
		printf 'language=ar\n' >>"$PGROOT/share/system/x7-settings.cfg"
		[ -n "${!cfg}" ] && printf '%s\n' ${!cfg} \
			>>"$PGROOT/share/system/x7-settings.cfg"
		if type "rtl_prep_$w" >/dev/null 2>&1; then
			"rtl_prep_$w" "$PGROOT"
		fi
		t=$($armap "${!toks}")
		run artour-$w "$PGROOT" "${t//@/AR-$w-}" X7FE_DRAWLOG=1 \
		    X7FE_FULLDIRTY=1 "$RTLCARD" "${extra[@]}"
		ART="$ART artour-$w"
		# the same walk in English laid out right to left (forced):
		# the box order the Arabic snapshots must have (artour.py)
		mktree "$PGROOT"
		[ -n "${!cfg}" ] && printf '%s\n' ${!cfg} \
			>>"$PGROOT/share/system/x7-settings.cfg"
		if type "rtl_prep_$w" >/dev/null 2>&1; then
			"rtl_prep_$w" "$PGROOT"
		fi
		run frtour-$w "$PGROOT" "${t//@/FR-$w-}" X7FE_DRAWLOG=1 \
		    X7FE_FULLDIRTY=1 X7FE_FORCE_RTL=1 "$RTLCARD" "${extra[@]}"
	done
	python3 -B "$HERE/artour.py" "$LOG" "$OUT" $ART || fail=1
	# the boot screens in Arabic: only the boot partition's copy says
	# ar (X7DATA not read yet), and the first frame is Arabic
	mktree "$PGROOT"
	mkdir -p "$PGROOT/boot/x7game"
	printf 'ar\n' >"$PGROOT/boot/x7game/language"
	run ar-boot "$PGROOT" "w100,q" X7FE_I18N_DUMP=1
	cp "$OUT/boot.ppm" "$OUT/AR-boot.ppm" 2>/dev/null
	ck "the boot copy says ar: the first frame is Arabic, every glyph there" \
		bash -c "grep -q 'i18n ar T Settings=الإعدادات' '$LOG/ar-boot.err' &&
			grep -q 'snapshot boot missing=0' '$LOG/ar-boot.err'"

	# Arabic is offered: a first start is English (no language set),
	# and the Languages page has Arabic as its tenth row, in its own
	# name; picking it saves it, and the pages after are Arabic
	echo "== Arabic picked on the Languages page of an English UI =="
	mktree "$PGROOT"
	# (the boot partition's folder, where the copy goes, as on the
	# console)
	mkdir -p "$PGROOT/boot/x7game"
	# one extra D: Settings > Apps was added after Customization
	run ar-pick "$PGROOT" "$SET,D,D,D,D,D,D,D,D,A,w500,A,w600,D,D,D,D,D,D,D,D,D,w400,sAR-pick-row,A,w600,sAR-pick-system,B,w500,sAR-pick-settings,q" X7FE_I18N_DUMP=1 X7FE_DRAWLOG=1
	ck "a first start: English, Arabic among the languages" \
		bash -c "grep -q 'i18n en T Settings=Settings' '$LOG/ar-pick.err' &&
			grep -q 'i18n ar T Settings=الإعدادات' '$LOG/ar-pick.err'"
	ck "the Languages page: its tenth row says العربية" \
		grep -q 'العربية' "$LOG/ar-pick.err"
	ck "Arabic picked: saved (language=ar)" \
		grep -qx 'language=ar' "$PGROOT/share/system/x7-settings.cfg" ||
		cat "$PGROOT/share/system/x7-settings.cfg"
	ck "Arabic picked: the boot copy says ar" \
		grep -qx 'ar' "$PGROOT/boot/x7game/language" ||
		ls -la "$PGROOT/boot/x7game"
	ck "Arabic picked: the Settings list after it is Arabic" \
		bash -c "! cmp -s '$OUT/AR-pick-settings.ppm' '$OUT/EN-light-settings.ppm'"
else
	echo "FAIL: x7-frontend"; fail=1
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

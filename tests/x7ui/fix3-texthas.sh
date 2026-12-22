#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# fix3-texthas - gfx_text_has() at the exact size (fix3 V8): the 48 px
# question clockpick.c asks for the clock's big AM/PM must be answered
# from the size's own glyphs, never the nearest-size fallback (the
# Arabic, Japanese, Chinese and Thai tables have no 48 px size; the
# fallback made gfx_text_has(48) say yes with the 24 px glyph, and the
# translated AM/PM drew about 10 px low).
#
#   tests/x7ui/fix3-texthas.sh
#
# (new file for fix round 3; the lead wires it into the x7ui suite)
set -u
TH=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
X7FE_SUBDIR=texthas-fe
. "$TH/../frontend/common.sh"
TS=$X7TEST_WORK/texthas
mkdir -p "$TS/gen" "$LOG" "$TS/root/usr/share/x7game/frontend/fonts"
STRICT="-Wall -Wextra -Wno-unused-parameter -Wmissing-prototypes \
-Wmissing-declarations -Wshadow -Wstrict-prototypes -Wformat=2 -Werror"

if ! python3 -B "$REPO/tools/i18n/gen.py" "$REPO/assets/i18n" \
	"$TS/gen/i18n_data.h" --check >"$LOG/gen.log" 2>&1; then
	echo "FAIL: gen.py"; cat "$LOG/gen.log"; exit 1
fi
cp "$REPO"/assets/i18n/fonts/*.x7f "$TS/root/usr/share/x7game/frontend/fonts/"
# (hooktab.c: the table of hooks theme.c calls through, left empty)
if gcc -std=gnu11 -DX7_HEADLESS -O1 -g -fsanitize=address,undefined \
	-fno-sanitize-recover=all $STRICT -I"$SRC" -I"$TS/gen" \
	-o "$TS/texthas" "$TH/texthas.c" \
	"$SRC/gfx.c" "$SRC/cjkfont.c" "$SRC/textshape.c" "$SRC/mirror.c" \
	"$SRC/icons.c" "$SRC/theme.c" "$SRC/bootfile.c" "$SRC/sysconf.c" \
	"$SRC/cfgwrite.c" "$SRC/hooktab.c" -lm 2>"$LOG/build.log" &&
	[ ! -s "$LOG/build.log" ]; then
	echo "ok: texthas builds (ASan, strict, zero warnings)"
	X7FE_ROOT="$TS/root" ASAN_OPTIONS=detect_leaks=0 "$TS/texthas" ||
		fail=1
else
	echo "FAIL: texthas build"; cat "$LOG/build.log"; fail=1
fi
echo
[ "$fail" = 0 ] && echo "ALL TEXTHAS TESTS PASSED" ||
	echo "SOME TEXTHAS TESTS FAILED"
exit $fail

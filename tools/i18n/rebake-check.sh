#!/bin/bash
# rebake-check.sh <font dir> <work dir>: bake the committed glyph tables
# again from the pinned fonts (tools/i18n/fonts.txt, fetched with
# fetch-fonts.sh) and compare them byte for byte: NotoSansSC.x7f,
# NotoSansJP.x7f, NotoSansArabic.x7f, NotoSansThai.x7f (assets/i18n/fonts)
# and font_roboto.h (the frontend). A translation that adds a character to
# zh-CN, ja, ar or th needs its table baked again (docs/I18N.md): this
# says which.
#
# The pixels depend on FreeType: the tables were baked with Pillow 10.2.0
# and FreeType 2.13.2 (Ubuntu 24.04's python3-pil). With another FreeType
# the comparison means nothing; exit 2 (and say so) then. Exit 1 when a
# table differs or a font is missing, 0 when all five match.
set -u
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
FONTS=${1:?usage: rebake-check.sh <font dir> <work dir>}
W=${2:?usage: rebake-check.sh <font dir> <work dir>}
SRC=${X7_SRC:-$REPO/br2-external/package/x7-frontend/src}
I18N=$REPO/assets/i18n
mkdir -p "$W"

ver=$(python3 -c 'from PIL import Image, features; import PIL
print(PIL.__version__, features.version("freetype2"))' 2>/dev/null)
if [ "$ver" != "10.2.0 2.13.2" ]; then
	echo "rebake-check: Pillow/FreeType ${ver:-missing}, not 10.2.0 2.13.2: not comparable"
	exit 2
fi

rc=0
# bake <name> <committed file> <command...>: an .x7f table glyph by glyph
# (x7fcmp.py: a glyph the translations no longer use may stay), anything
# else byte for byte
bake() {
	local name=$1 want=$2
	shift 2
	if ! "$@" >"$W/$name.log" 2>&1; then
		echo "FAIL: $name: the bake failed"; tail -3 "$W/$name.log"
		rc=1
	elif [ "${name##*.}" = x7f ]; then
		if python3 -B "$HERE/x7fcmp.py" "$want" "$W/$name.out" >"$W/$name.cmp"; then
			echo "ok: $name has every glyph its font and the translations give"
			sed 's/^/    /' "$W/$name.cmp"
		else
			echo "FAIL: $name is not what its font and the translations give (bake it again, docs/I18N.md):"
			sed 's/^/    /' "$W/$name.cmp"
			rc=1
		fi
	elif cmp -s "$W/$name.out" "$want"; then
		echo "ok: $name re-bakes byte for byte"
	else
		echo "FAIL: $name: the committed file is not what its font gives (bake it again, docs/I18N.md)"
		rc=1
	fi
}
for f in NotoSansSC.ttf NotoSansJP.ttf NotoSansArabic.ttf NotoSansThai.ttf \
	 Roboto.ttf; do
	[ -f "$FONTS/$f" ] || { echo "FAIL: no $FONTS/$f (tools/i18n/fetch-fonts.sh)"; exit 1; }
done
bake NotoSansSC.x7f "$I18N/fonts/NotoSansSC.x7f" \
	python3 -B "$HERE/mkfont_cjk.py" --font "$FONTS/NotoSansSC.ttf" \
	--translations "$I18N" --langs zh-CN --gb2312-1 \
	--out "$W/NotoSansSC.x7f.out"
bake NotoSansJP.x7f "$I18N/fonts/NotoSansJP.x7f" \
	python3 -B "$HERE/mkfont_cjk.py" --font "$FONTS/NotoSansJP.ttf" \
	--translations "$I18N" --langs ja --jis1 \
	--out "$W/NotoSansJP.x7f.out"
bake NotoSansArabic.x7f "$I18N/fonts/NotoSansArabic.x7f" \
	python3 -B "$HERE/mkfont_cjk.py" --font "$FONTS/NotoSansArabic.ttf" \
	--translations "$I18N" --langs ar --arabic \
	--out "$W/NotoSansArabic.x7f.out"
bake NotoSansThai.x7f "$I18N/fonts/NotoSansThai.x7f" \
	python3 -B "$HERE/mkfont_cjk.py" --font "$FONTS/NotoSansThai.ttf" \
	--basic --raised --cps 0x0E01-0x0E5B \
	--out "$W/NotoSansThai.x7f.out"
bake font_roboto.h "$SRC/font_roboto.h" \
	python3 -B "$REPO/tools/frontend/mkfont.py" "$FONTS/Roboto.ttf" \
	"$W/font_roboto.h.out"
exit $rc

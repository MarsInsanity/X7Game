#!/bin/bash
# romcache - the launch frame's line for a Neo Geo game with a ROM cache
# (launch.c rom_cache_game(), frame.c): the Neo Geo core keeps the
# graphics and sound of the big sets (arcade_db.h ARCADE_ROM_CACHE) in a
# cache file its first start builds on the black frame; the line says
# about how long that takes (the table's estimate for the set).
#   - kof98.zip (fbneo, the Neo Geo core by the arcade table): the line,
#     with KOF '98's estimate
#   - once its complete cache file is in
#     saves/fbneo/<the core's name>/fbalpha2012_neogeo_cache/: no line; a file whose header
#     says it is not complete (a build cut short) counts as none
#   - mslug.zip (a small set): the frame stays all black
#   - kof98 with the game's own emulator set to CPS-2: no line
#   - kof98 while /run/x7-ram.state says pending: both lines, one above
#     the other
#   - in zh-CN and ja: every character has its glyph
# Sourced by pages.sh, or run alone.
if [ -z "${PGDIR:-}" ] || ! type run >/dev/null 2>&1; then
	PGDIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
	. "$PGDIR/common.sh"
	mkdir -p "$OUT" "$LOG"
	build_asan
fi
echo "== ROMCACHE: the launch frame's line for a game with a ROM cache =="
RCROOT=$FE/romcache-root
RCOUT=$FE/romcache-shots
rc_fresh() {
	mktree "$RCROOT"
	chmod -R u+w "$RCROOT"
	# fbneo alone: Home's only system; its list by name, Metal Slug
	# first, then The King of Fighters '98
	rm -rf "$RCROOT/share/roms/snes" "$RCROOT/share/roms/psx"
	rm -f "$RCROOT/share/roms/fbneo/sf2ce.zip"
	printf 'zip3' >"$RCROOT/share/roms/fbneo/kof98.zip"
	mkdir -p "$RCROOT/dev"
	truncate -s $((640 * 960 * 2)) "$RCROOT/dev/fb0"
}
rc_cfg() { printf '%s\n' "$@" >>"$RCROOT/share/system/x7-settings.cfg"; }
# rc_run <tag> <tokens> [ENV=VALUE...]: the black frame in $RCOUT/<tag>/
rc_run() {
	local tag=$1 toks=$2

	shift 2
	# from boot on the list's first game: not the one launched last
	rm -f "$RCROOT/share/system/frontend.state"
	rm -rf "$RCOUT/$tag"
	mkdir -p "$RCOUT/$tag"
	OUT=$RCOUT/$tag run "rc-$tag" "$RCROOT" "$toks" \
	    X7FE_FAKE_GAME="exit 0" "$@"
}
# the first game (Metal Slug) or the second (KOF '98), started from boot
RC_MSLUG='w300,A,w800,A,w3500,w1500,q'
RC_KOF='w300,A,w800,D,w200,A,w3500,w1500,q'
# rc_bands <tag>: the bands of rows with lit pixels in the black frame,
# "y0-y1 y0-y1 ..." (empty: all black); "none" without the frame
rc_bands() {
	python3 -I - "$RCOUT/$1/black.ppm" <<'PY'
import os, sys
p = sys.argv[1]
if not os.path.exists(p):
    print("none"); sys.exit()
d = open(p, "rb").read().split(b"\n", 3)
w, h = map(int, d[1].split())
px = d[3]
lit = [any(px[(y * w + x) * 3:(y * w + x) * 3 + 3] != b"\0\0\0"
           for x in range(w)) for y in range(h)]
out, y = [], 0
while y < h:
    if lit[y]:
        y0 = y
        while y < h and lit[y]:
            y += 1
        out.append("%d-%d" % (y0, y - 1))
    y += 1
print(" ".join(out))
PY
}
rc_ck() { # <msg> <command...>
	local m=$1

	shift
	if "$@"; then echo "ok: $m"; else echo "FAIL: $m"; fail=1; fi
}
rc_launched() { grep -qF "launching $RCROOT/share/roms/fbneo/$2 on $3" "$LOG/rc-$1.err"; }
rc_bands_are() { [ "$(rc_bands "$1")" = "$2" ]; }
rc_nbands() { local b; b=$(rc_bands "$1"); [ "$b" != none ] && [ "$(wc -w <<<"$b")" -eq "$2" ]; }
# rc_inside <tag>: no lit pixel in the 16 columns at either edge
rc_inside() {
	python3 -I - "$RCOUT/$1/black.ppm" <<'PY'
import sys
d = open(sys.argv[1], "rb").read().split(b"\n", 3)
w, h = map(int, d[1].split())
px = d[3]
sys.exit(any(px[(y * w + x) * 3:(y * w + x) * 3 + 3] != b"\0\0\0"
             for y in range(h) for x in list(range(16)) + list(range(w - 16, w))))
PY
}
rc_missing0() { grep -q '^x7fe: snapshot black missing=0$' "$LOG/rc-$1.err"; }
rc_said() { grep -qE "^x7fe: rom cache of $2: $3\$" "$LOG/rc-$1.err"; }
RC_CACHE=fbalpha2012_neogeo_cache/kof98.cache
# rc_cachefile <complete> [folder]: the cache file's header (NeoCacheHeader:
# the magic, version 1, complete), then some data; in the folder with the
# core's name that RetroArch makes, or right in the system's ("." )
rc_cachefile() {
	local d="$RCROOT/share/saves/fbneo/${2:-FB Alpha 2012 Neo Geo}"
	mkdir -p "$d/${RC_CACHE%/*}"
	{ printf 'FBA2012 NEOCACHE\001\000\000\000'
	  printf "\\00$1\\000\\000\\000"; head -c 4096 /dev/zero; } >"$d/$RC_CACHE"
}

rc_fresh
rc_run kof "$RC_KOF"
rc_ck "KOF '98 starts on the Neo Geo core" rc_launched kof kof98.zip fbalpha2012_neogeo
rc_ck "KOF '98's black frame has one line" rc_nbands kof 1
rc_ck "every character of it has a glyph" rc_missing0 kof
rc_ck "with KOF '98's estimate" rc_said kof kof98 "about 20 s"
KOFBAND=$(rc_bands kof)

# the cache file is there: the start reads it in a few seconds, no line
rc_cachefile 1
rc_run kofbuilt "$RC_KOF"
rc_ck "KOF '98 with its cache file: started" rc_launched kofbuilt kof98.zip fbalpha2012_neogeo
rc_ck "the frontend found the file" rc_said kofbuilt kof98 built
rc_ck "and its black frame is all black" rc_bands_are kofbuilt ""
# a build cut short (power off): the header says not complete
rc_cachefile 0
rc_run kofpart "$RC_KOF"
rc_ck "a cache file not complete: the line again" rc_nbands kofpart 1
rc_ck "with the estimate" rc_said kofpart kof98 "about 20 s"
# RetroArch without the folders with the cores' names
rm -rf "$RCROOT/share/saves/fbneo"
rc_cachefile 1 .
rc_run kofflat "$RC_KOF"
rc_ck "the file right in the system's save folder is found too" rc_said kofflat kof98 built
rm -rf "$RCROOT/share/saves/fbneo"

rc_run mslug "$RC_MSLUG"
rc_ck "Metal Slug starts on the Neo Geo core" rc_launched mslug mslug.zip fbalpha2012_neogeo
rc_ck "Metal Slug's black frame is all black" rc_bands_are mslug ""

# the game's own choice wins over the arcade table: CPS-2 builds no cache
printf '# frontend choices\nfbneo\tkof98.zip\temulator\tfbalpha2012_cps2\n' \
	>"$RCROOT/share/system/frontend-games.cfg"
rc_run kofcps2 "$RC_KOF"
rc_ck "KOF '98 with its own emulator starts on CPS-2" rc_launched kofcps2 kof98.zip fbalpha2012_cps2
rc_ck "then its black frame is all black" rc_bands_are kofcps2 ""
rm -f "$RCROOT/share/system/frontend-games.cfg"

# memory on its way as well: both lines, the memory one on top
printf 'pending\n' >"$RCROOT/run/x7-ram.state"
rc_run kofram "$RC_KOF"
rc_ck "KOF '98 while memory is prepared: two lines" rc_nbands kofram 2
rc_run mslugram "$RC_MSLUG"
rc_ck "Metal Slug while memory is prepared: one line" rc_nbands mslugram 1
rc_ck "the memory line alone sits where the cache line does" \
	rc_bands_are mslugram "$KOFBAND"
rc_ck "the two lines are not that one place" \
	bash -c '! grep -qw -- "$1" <<<"$2"' _ "$KOFBAND" "$(rc_bands kofram)"
rm -f "$RCROOT/run/x7-ram.state"
# (nothing said about it yet, but its driver is there: the menu came first)
mkdir -p "$RCROOT/sys/bus/platform/devices/avp-free-ram"
rc_run mslugearly "$RC_MSLUG"
rc_ck "Metal Slug before the memory's script has run: the same line" \
	rc_bands_are mslugearly "$KOFBAND"
# (its file is there, but nothing is in it yet: the script has just begun)
: >"$RCROOT/run/x7-ram.state"
rc_run mslugempty "$RC_MSLUG"
rc_ck "...the same line while its file is still empty" \
	rc_bands_are mslugempty "$KOFBAND"
printf 'released\n' >"$RCROOT/run/x7-ram.state"
rc_run mslugrel "$RC_MSLUG"
rc_ck "...and none once it is released" rc_bands_are mslugrel ""
rm -rf "$RCROOT/run/x7-ram.state" "$RCROOT/sys/bus/platform/devices/avp-free-ram"

# the CJK, Arabic and Thai glyph tables have the line's characters, and
# the longest translation (German) fits the screen
for lang in zh-CN ja ar th de; do
	rc_fresh
	rc_cfg language=$lang
	rc_run "kof-$lang" "$RC_KOF"
	rc_ck "$lang: one line" rc_nbands "kof-$lang" 1
	rc_ck "$lang: every character has a glyph" rc_missing0 "kof-$lang"
	rc_ck "$lang: the line keeps clear of the screen's edges" rc_inside "kof-$lang"
done

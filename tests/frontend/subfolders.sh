#!/bin/bash
# subfolders - game folders that sort games (docs/USER-GUIDE.md, "Folders
# inside a system's folder"):
#   SF1  what a folder is: ONE GAME (a CD folder, an .m3u set) or a CATEGORY
#        that lists its games (several games, even several CD games; a game
#        and a loose .sfc; an index and a game it does not name), nested
#        categories, folders with no game hidden, the depth limit, sub-
#        folders the index names;
#   SF2  moving in the list: A opens a folder, B goes up with the cursor on
#        the folder just left, B at the top is Home, the carousel and the
#        list view, search, the folder's hint;
#   SF3  a game in a category through everything a game goes through:
#        launch (the path), the state file, Resume at the start, per-game
#        settings, rename, delete (its own files only), its label picture;
#   SF4  keys: the top-level games keep their keys; no two games share one;
#   SF5  which games a folder shows: the box art of its first three games
#        (0, 1, 2, 3 and 5 games; the games directly in it first);
#   SF7  the folder model drawn: those games' media with their pictures
#        standing in its pocket (carousel and list view), in the accent's
#        colours for each of the eight accents (foldermodel.sh: the model,
#        its packing and its placement).
# Sourced by pages.sh, or run alone (it then builds the frontend and makes
# its own work directory).
SFDIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
if [ -z "${PGDIR:-}" ] || ! type x7_work_init >/dev/null 2>&1; then
	PGDIR=$SFDIR
	. "$PGDIR/common.sh"
	mkdir -p "$OUT" "$LOG" "$SHOTS_WIN"
	SF_ALONE=1
	[ -x "$BIN" ] || build_asan
fi

SFR=$FE/sf-root
SFLOG=$LOG/sf
mkdir -p "$SFLOG"

# sf_tree <root> <dir...>: a psx-only tree (every run opens it with A)
SFMODELS=$FE/sf-models
if [ ! -d "$SFMODELS" ]; then
	mkdir -p "$SFMODELS"
	python3 -B "$REPO/tools/frontend/mkmodels.py" "$REPO/assets/models" \
		"$SFMODELS" >"$SFLOG/mkmodels.log" 2>&1 ||
		{ echo "FAIL: mkmodels"; cat "$SFLOG/mkmodels.log"; fail=1; }
fi
sf_tree() {
	local R=$1
	rm -rf "$R"
	mkdir -p "$R/share/roms/psx/media/x7" "$R/share/system" "$R/run" \
		 "$R/usr/share/x7game/frontend"
	short_systems "$R/usr/share/x7game/systems.txt"
	cp -r "$SFMODELS" "$R/usr/share/x7game/frontend/models"
}
sf_put() {	# sf_put <root> <path below psx> [text]
	mkdir -p "$(dirname "$1/share/roms/psx/$2")"
	printf '%s' "${3:-x}" >"$1/share/roms/psx/$2"
}
# sf_view <log> <n>: the n-th "x7fe: view" line, without its prefix
sf_view() {
	grep '^x7fe: view ' "$1" | sed -n "${2}p" | sed 's/^x7fe: view //'
}
sf_run() {	# sf_run <tag> <root> <tokens> [ENV=VALUE...]
	run "$@"
}

# --------------------------------------------------------------- SF1
echo "== SF1: what a folder is (one game or a category) =="
S=$SFR/classify
sf_tree "$S"
# ONE GAME: a CD folder (cue + bin), an .m3u set, a single file in a folder
sf_put "$S" 'Solo/game.cue' 'FILE "game.bin" BINARY
  TRACK 01 MODE2/2352
'
sf_put "$S" 'Solo/game.bin'
sf_put "$S" 'M3u/Game.m3u' 'Game (Disc 1).chd
Game (Disc 2).chd
'
sf_put "$S" 'M3u/Game (Disc 1).chd'
sf_put "$S" 'M3u/Game (Disc 2).chd'
sf_put "$S" 'One/only.chd'
# a CD game at the top level, its track hidden
sf_put "$S" 'Root.cue' 'FILE "Root.bin" BINARY
'
sf_put "$S" 'Root.bin'
# CATEGORY: a cue game next to a loose .sfc (a game of another kind)
sf_put "$S" 'Mix/Alpha.cue' 'FILE "Alpha.bin" BINARY
'
sf_put "$S" 'Mix/Alpha.bin'
sf_put "$S" 'Mix/Beta.sfc'
# CATEGORY: an index and a game it does not name
sf_put "$S" 'Extra/Disc.cue' 'FILE "Disc.bin" BINARY
'
sf_put "$S" 'Extra/Disc.bin'
sf_put "$S" 'Extra/Other.bin'
# CATEGORY: three CD games, each with its own data file
for g in One Two Three; do
	sf_put "$S" "Three/$g.cue" "FILE \"$g.bin\" BINARY
"
	sf_put "$S" "Three/$g.bin"
done
# CATEGORY of categories; a folder with no game is hidden
sf_put "$S" 'Nest/z.gba'
sf_put "$S" 'Nest/Inner/x.gba'
sf_put "$S" 'Nest/Inner/y.gba'
sf_put "$S" 'Hidden/readme.txt'
mkdir -p "$S/share/roms/psx/Void/Void2"
# a sub-folder the index names is part of its game (ONE GAME)
sf_put "$S" 'Ref/Ref.m3u' 'discs/d1.chd
'
sf_put "$S" 'Ref/discs/d1.chd'
# two CD games and no .m3u: a folder of two entries (it was one game that
# started the first sheet)
for g in a b; do
	sf_put "$S" "Twocue/$g.cue" "FILE \"$g.bin\" BINARY
"
	sf_put "$S" "Twocue/$g.bin"
done
# the depth limit: a folder four down still sorts its games, one five down
# is not entered
sf_put "$S" 'D1/D2/D3/D4/ok4a.gba'
sf_put "$S" 'D1/D2/D3/D4/ok4b.gba'
sf_put "$S" 'D1/D2/D3/D4/D5/deep.gba'
# a link to a folder is never entered
mkdir -p "$S/outside"
printf 'x' >"$S/outside/linked.gba"
ln -s "$S/outside" "$S/share/roms/psx/Linked"

# A on Home opens psx; then each folder is opened and left again (A, B):
# Extra, Mix, Nest > Inner, Three. The "x7fe: view" lines (main.c, the test
# build) say what the page lists each time
sf_run sf1 "$S" 'w200,A,w1024,sf1-top,R,A,w1024,B,w1024,R,A,w1024,B,w1024,R,A,w1024,A,w1024,B,w1024,B,w1024,R,A,w1024,B,w1024,q'
SFL=$LOG/sf1.err
SF1_TOP=$(sf_view "$SFL" 1 | sed 's/ n=[0-9]*:/:/')
sfv() { sf_view "$SFL" "$1" | sed 's/ n=[0-9]*:/:/'; }
ck_view() {	# ck_view <msg> <n> <expected>
	local got
	got=$(sfv "$2")
	if [ "$got" = "$3" ]; then
		echo "ok: $1"
	else
		echo "FAIL: $1"
		echo "   want: $3"
		echo "   got:  $got"
		fail=1
	fi
}
TOP='[D1/] [Extra/] [Mix/] [Nest/] [Three/] [Twocue/] [Linked] [M3u] [One] [Ref] [Root] [Solo]'
ck_view "SF1 the top list: folders first, then the games; Hidden and Void are not there; a one-game folder, an .m3u set and a CD pair are one entry each" \
	1 "open psx \"\" sel=0: $TOP"
ck_view "SF1 a cue game and a stray .bin: two entries (the index and the unreferenced file)" \
	2 'folder psx "Extra" sel=0: [Disc] [Other]'
ck_view "SF1 B leaves the folder with the cursor on it" \
	3 "folder psx \"\" sel=1: $TOP"
ck_view "SF1 a cue game and a loose .sfc: two entries, the .bin hidden" \
	4 'folder psx "Mix" sel=0: [Alpha] [Beta]'
ck_view "SF1 B again: the cursor on Mix" 5 "folder psx \"\" sel=2: $TOP"
ck_view "SF1 a category in a category: the folder first" \
	6 'folder psx "Nest" sel=0: [Inner/] [z]'
ck_view "SF1 the inner folder's games" \
	7 'folder psx "Nest/Inner" sel=0: [x] [y]'
ck_view "SF1 B goes up one folder, onto the one just left" \
	8 'folder psx "Nest" sel=0: [Inner/] [z]'
ck_view "SF1 B again: the cursor on Nest" 9 "folder psx \"\" sel=3: $TOP"
ck_view "SF1 three CD games make three entries, their .bin files hidden" \
	10 'folder psx "Three" sel=0: [One] [Three] [Two]'
ck "SF1 the walk logged eleven views" \
   test "$(grep -c '^x7fe: view' "$SFL")" -eq 11

# two CD games and no .m3u: a folder of two entries
sf_run sf1b "$S" 'w200,A,w1024,R,R,R,R,R,A,w1024,q'
ck_view_in() {	# ck_view_in <log> <msg> <n> <expected>
	local SFL=$1
	ck_view "$2" "$3" "$4"
}
ck_view_in "$LOG/sf1b.err" "SF1 two .cue games and no .m3u: a category with two entries" \
	2 'folder psx "Twocue" sel=0: [a] [b]'

# the depth limit
sf_run sf1c "$S" 'w200,A,w1024,A,w1024,A,w1024,A,w1024,A,w1024,B,w1024,B,w1024,B,w1024,B,w1024,q'
ck_view_in "$LOG/sf1c.err" "SF1 four folders down: a folder that sorts its games" \
	5 'folder psx "D1/D2/D3/D4" sel=0: [ok4a] [ok4b]'
ck "SF1 the folder five down is not entered or listed" \
   bash -c '! grep -q deep "$0"' "$LOG/sf1c.err"
ck_view_in "$LOG/sf1c.err" "SF1 up four times: back on D1" \
	9 "folder psx \"\" sel=0: $TOP"

# --------------------------------------------------------------- SF2
echo "== SF2: moving in the list =="
# the carousel: A opens Mix, B goes up (the cursor on Mix), B at the top is
# Home. The snapshots show the breadcrumb: the top of the system has none
sf_run sf2 "$S" 'w200,A,w1024,ssf2-top,R,R,A,w1024,ssf2-mix,B,w1024,B,w1200,ssf2-home,q'
SFL=$LOG/sf2.err
ck_view "SF2 the carousel opens a folder" 2 'folder psx "Mix" sel=0: [Alpha] [Beta]'
ck_view "SF2 and goes up onto it" 3 "folder psx \"\" sel=2: $TOP"
ck "SF2 B at the top of the system leaves for Home (no view after it)" \
   test "$(grep -c '^x7fe: view' "$SFL")" -eq 3 -a -s "$OUT/sf2-home.ppm"
# the breadcrumb: a line of the folder's name under the tabs, drawn only in
# a folder; its pixels (x 8..200, y 52..72) differ from the top's
sf_region_diff() {	# sf_region_diff <a> <b> <min>: pixels that differ
	python3 -B - "$1" "$2" "$3" <<'PY'
import sys
def ppm(p):
    d = open(p, "rb").read()
    parts = d.split(None, 4)
    assert parts[0] == b"P6"
    w, h = int(parts[1]), int(parts[2])
    return w, h, d[len(d) - w * h * 3:]
w, h, a = ppm(sys.argv[1])
_, _, b = ppm(sys.argv[2])
n = 0
for y in range(52, 72):
    for x in range(8, 200):
        o = (y * w + x) * 3
        if a[o:o + 3] != b[o:o + 3]:
            n += 1
print(n)
sys.exit(0 if n >= int(sys.argv[3]) else 1)
PY
}
ck "SF2 the carousel shows the folder's name under the tabs" \
   sf_region_diff "$OUT/sf2-top.ppm" "$OUT/sf2-mix.ppm" 40

# the list view: D moves down, A opens, B comes back on the folder
printf 'games_view=list\n' >"$S/share/system/x7-settings.cfg"
sf_run sf2l "$S" 'w200,A,w1024,D,D,A,w1024,ssf2l-mix,D,B,w1024,ssf2l-up,q'
SFL=$LOG/sf2l.err
ck_view "SF2 the list view opens Mix" 2 'folder psx "Mix" sel=0: [Alpha] [Beta]'
ck_view "SF2 the list view goes up onto it" 3 "folder psx \"\" sel=2: $TOP"
ck "SF2 the list view shows the folder's name too" \
   sf_region_diff "$OUT/sf2-top.ppm" "$OUT/sf2l-mix.ppm" 40
rm -f "$S/share/system/x7-settings.cfg"

# the search finds a game in a folder and opens that folder on it
sf_run sf2s "$S" 'w200,A,w1024,ST,w200,D,D,D,R,A,w200,ST,w300,A,w500,q'
SFL=$LOG/sf2s.err
ck_view "SF2 a search result in a folder opens the folder with the cursor on the game" \
	3 'result psx "Nest" sel=1: [Inner/] [z]'

# --------------------------------------------------------------- SF3
echo "== SF3: a game in a folder, through what a game goes through =="
G=$SFR/games
G_TAB=$(printf '\t')
sf_g_tree() {
	sf_tree "$G"
	sf_put "$G" 'Cat/Beta.sfc' 'beta in Cat'
	sf_put "$G" 'Cat/Mario.sfc' 'mario'
	sf_put "$G" 'Cat/Zelda.sfc' 'zelda'
	sf_put "$G" 'Cat/Sub/Deep.sfc' 'deep'
	sf_put "$G" 'Cat/Sub/Deeper.sfc' 'deeper'
	sf_put "$G" 'Beta.sfc' 'beta at the top'
	sf_put "$G" 'Top.sfc' 'top'
	cat >"$G/share/roms/psx/gamelist.xml" <<'XML'
<?xml version="1.0"?>
<gameList>
  <game><path>./Cat/Beta.sfc</path><name>Ghost</name></game>
  <game><path>./Cat/Mario.sfc</path><name>Super M</name></game>
  <game><path>./Beta.sfc</path><name>Keep</name></game>
</gameList>
XML
	printf '%s\n' "psx${G_TAB}Cat/Beta.sfc${G_TAB}color${G_TAB}red" \
		"psx${G_TAB}Beta.sfc${G_TAB}color${G_TAB}blue" \
		>"$G/share/system/frontend-games.cfg"
	for k in 'Cat/Beta.sfc' 'Beta.sfc'; do
		mkdir -p "$(dirname "$G/share/roms/psx/media/x7/$k")"
		python3 -B - "$G/share/roms/psx/media/x7/$k.x7l" <<'PY'
import struct, sys
open(sys.argv[1], "wb").write(
    b"X7L1" + struct.pack("<HH", 8, 8) + struct.pack("<H", 0xF800) * 64)
PY
	done
}
sf_g_tree
CAT='[Sub/] [Ghost] [Super M] [Zelda]'
FAKE='cat "$X7FE_ROOT/run/x7-power-resume" >"$X7FE_ROOT/pr.copy"; exit 0'
# launch the game in Cat: the path, the state file, the Resume file
sf_run sf3a "$G" 'w200,A,w1024,A,w1024,R,w400,A,w3000,w3000,q' X7FE_FAKE_GAME="$FAKE"
ck "SF3 launch: the whole path is handed to the emulator" \
   grep -q "x7fe: t=[0-9]* ms: launching .*/share/roms/psx/Cat/Beta.sfc on " \
	"$LOG/sf3a.err"
ck "SF3 the state file names the game and its path" \
   grep -qx 'key=Cat/Beta.sfc' "$G/share/system/frontend.state"
ck "SF3 the state file keeps the old lines" \
   grep -qx 'game=Beta.sfc' "$G/share/system/frontend.state"
ck "SF3 Resume: the entry the power button saves is the path" \
   test "$(sed -n 2p "$G/pr.copy")" = 'Cat/Beta.sfc'
# the next start: Home on psx, A, and the game is on its folder, selected
sf_run sf3b "$G" 'w200,A,w1024,q'
SFL=$LOG/sf3b.err
ck_view "SF3 the next start opens the folder the last game was in, on it" \
	1 "open psx \"Cat\" sel=1: $CAT"
# the game of the same name at the top level is another game
sf_g_tree
sf_run sf3c "$G" 'w200,A,w1024,R,A,w3000,w3000,q' X7FE_FAKE_GAME="$FAKE"
ck "SF3 the top-level game of the same name starts its own file" \
   grep -q "launching .*/share/roms/psx/Beta.sfc on " "$LOG/sf3c.err"
ck "SF3 and the state file has no key for it" \
   bash -c '! grep -q "^key=" "$0"' "$G/share/system/frontend.state"
ck "SF3 and Resume names it by its file name" \
   test "$(sed -n 2p "$G/pr.copy")" = 'Beta.sfc'
sf_run sf3d "$G" 'w200,A,w1024,q'
SFL=$LOG/sf3d.err
ck_view "SF3 the next start on the top-level game: the top list, on it" \
	1 'open psx "" sel=1: [Cat/] [Keep] [Top]'

# the gamelist names, the settings and the pictures follow the path, not
# the file name: delete the game in Cat (X, Delete, yes)
sf_g_tree
sf_run sf3e "$G" "w200,A,w1024,A,w1024,R,X,w100,${PSXD}D,D,D,A,w50,R,A,w800,q"
ck "SF3 delete: the game in Cat went" test ! -e "$G/share/roms/psx/Cat/Beta.sfc"
ck "SF3 delete: the other games of the folder stayed" \
   test -s "$G/share/roms/psx/Cat/Mario.sfc" -a -s "$G/share/roms/psx/Cat/Zelda.sfc"
ck "SF3 delete: the game of the same name at the top level stayed" \
   test -s "$G/share/roms/psx/Beta.sfc"
ck "SF3 delete: the folder stayed" test -d "$G/share/roms/psx/Cat"
ck "SF3 delete: its settings went" \
   bash -c '! grep -q "Cat/Beta.sfc" "$0"' "$G/share/system/frontend-games.cfg"
ck "SF3 delete: the other game's settings stayed" \
   grep -q "^psx${G_TAB}Beta.sfc${G_TAB}color${G_TAB}blue" \
	"$G/share/system/frontend-games.cfg"
ck "SF3 delete: its name left the gamelist, the others stayed" \
   bash -c '! grep -q Ghost "$0" && grep -q "Super M" "$0" && grep -q Keep "$0"' \
	"$G/share/roms/psx/gamelist.xml"
ck "SF3 delete: its picture went, the other game's stayed" \
   test ! -e "$G/share/roms/psx/media/x7/Cat/Beta.sfc.x7l" -a \
	-s "$G/share/roms/psx/media/x7/Beta.sfc.x7l"

# Child mode: a blocked game is gone from its folder, and a folder whose
# games are all blocked is not listed
sf_g_tree
mkdir -p "$G/sec"
sf_sec() {	# sf_sec <dir> [line...]
	local dir=$1 salt=00112233445566778899aabbccddeeff hash
	shift
	mkdir -p "$dir"
	hash=$(python3 -I -c 'import hashlib,sys
print(hashlib.pbkdf2_hmac("sha256", b"0000", bytes.fromhex(sys.argv[1]), 1).hex())' "$salt")
	printf 'version=1\npin_len=4\npin_iters=1\npin_salt=%s\npin_hash=%s\nboot_lock=0\nchild=1\n' \
		"$salt" "$hash" >"$dir/security"
	[ $# -gt 0 ] && printf '%s\n' "$@" >>"$dir/security"
	chmod 600 "$dir/security"
}
sf_sec "$G/sec" block_game=psx/Cat/Beta.sfc
sf_run sf3f "$G" 'w200,A,w1024,A,w1024,q' X7FE_SEC_DIR="$G/sec"
SFL=$LOG/sf3f.err
ck_view "SF3 Child mode: the blocked game is not in its folder" \
	2 'folder psx "Cat" sel=0: [Sub/] [Super M] [Zelda]'
sf_sec "$G/sec" block_game=psx/Cat/Beta.sfc block_game=psx/Cat/Mario.sfc \
	block_game=psx/Cat/Zelda.sfc block_game=psx/Cat/Sub/Deep.sfc \
	block_game=psx/Cat/Sub/Deeper.sfc
sf_run sf3g "$G" 'w200,A,w1024,q' X7FE_SEC_DIR="$G/sec"
SFL=$LOG/sf3g.err
ck_view "SF3 Child mode: a folder with every game blocked is not listed" \
	1 'open psx "" sel=0: [Keep] [Top]'

# the Game Switcher: a position saved for a game in Cat is found by its
# path, and A starts that game (not the one of the same name at the top)
sf_pos() {	# sf_pos <root> <folder> <entry> <saved>
	python3 -I - "$1/share/system/positions" "$2" "$3" "$4" "${5:-main}" <<'PY'
import struct, sys
d, folder, entry, saved, profile = sys.argv[1:6]
w, h = 320, 240
hsh = 0xcbf29ce484222325
for b in (profile + "\n" + folder + "\n" + entry).encode():
    hsh = ((hsh ^ b) * 0x100000001b3) & 0xffffffffffffffff
key = "%016x" % hsh
open(d + "/" + key + ".pos", "w").write(
    "profile=%s\nfolder=%s\nentry=%s\nsaved=%s\n" % (profile, folder, entry, saved))
px = b"".join(struct.pack("<H", ((x * 31 // (w - 1)) << 11) |
                          ((y * 63 // (h - 1)) << 5) | 0x1F)
               for y in range(h) for x in range(w))
open(d + "/" + key + ".x7th", "wb").write(
    b"X7TH" + struct.pack("<HH", w, h) + px)
print(key)
PY
}
sf_g_tree
mkdir -p "$G/share/system/positions"
SF_KEY=$(sf_pos "$G" psx 'Cat/Beta.sfc' 1700000000)
sf_run sf3h "$G" 'w300,+FN,w900,-FN,w300,A,w3000,w3000,q' \
	X7FE_NOW='2026-03-04 10:11:12' X7FE_FAKE_GAME='exit 0' \
	X7FE_SWITCHER_TRACE=1
ck "SF3 Switcher: the position of a game in a folder is listed" \
   grep -qF 'x7fe: switcher open n=1' "$LOG/sf3h.err"
ck "SF3 Switcher: A starts that game, by its path" \
   grep -q "launching .*/share/roms/psx/Cat/Beta.sfc on " "$LOG/sf3h.err"
# a deleted game keeps no place, in either profile: a file added later under
# its name starts afresh
sf_g_tree
SF_P=$G/share/system/positions
mkdir -p "$SF_P"
SF_KEY=$(sf_pos "$G" psx 'Cat/Beta.sfc' 1700000000)
SF_KEYC=$(sf_pos "$G" psx 'Cat/Beta.sfc' 1700000000 child)
SF_KEYT=$(sf_pos "$G" psx 'Beta.sfc' 1700000001)
: >"$SF_P/$SF_KEY.stale"
sf_run sf3p "$G" "w200,A,w1024,A,w1024,R,X,w100,${PSXD}D,D,D,A,w50,R,A,w800,q"
ck "SF3 delete: the game went" test ! -e "$G/share/roms/psx/Cat/Beta.sfc"
ck "SF3 delete: its place, picture and mark went" \
   test ! -e "$SF_P/$SF_KEY.pos" -a ! -e "$SF_P/$SF_KEY.x7th" -a \
	! -e "$SF_P/$SF_KEY.stale"
ck "SF3 delete: child mode's place of it too" \
   test ! -e "$SF_P/$SF_KEYC.pos" -a ! -e "$SF_P/$SF_KEYC.x7th"
ck "SF3 delete: the other game's place stayed" \
   test -e "$SF_P/$SF_KEYT.pos" -a -e "$SF_P/$SF_KEYT.x7th"
ck "SF3 Switcher: the game of the same name at the top level did not start" \
   bash -c '! grep -q "psx/Beta.sfc on " "$0"' "$LOG/sf3h.err"

# --------------------------------------------------------------- SF5
echo "== SF5: which games the folder shows =="
# the box art of a folder's first three games: those directly in it first,
# then the games of the folders below (listed order). Each game's picture is
# one solid colour here, so the game it is of is told by its pixel
P5=$SFR/preview
sf_tree "$P5"
sf_art() {	# sf_art <root> <key> <rgb565 hex>: the picture of a game
	mkdir -p "$(dirname "$1/share/roms/psx/media/x7/$2")"
	python3 -B - "$1/share/roms/psx/media/x7/$2.x7l" "$3" <<'PY'
import struct, sys
open(sys.argv[1], "wb").write(
    b"X7L1" + struct.pack("<HH", 8, 8) + struct.pack("<H", int(sys.argv[2], 16)) * 64)
PY
}
RED=F800; GRN=07E0; BLU=001F; YEL=FFE0; CYN=07FF
# two games, only the first has a picture
sf_put "$P5" 'F2/a.sfc'; sf_put "$P5" 'F2/b.sfc'; sf_art "$P5" 'F2/a.sfc' $RED
# three games, three pictures
for g in a b c; do sf_put "$P5" "F3/$g.sfc"; done
sf_art "$P5" 'F3/a.sfc' $RED; sf_art "$P5" 'F3/b.sfc' $GRN
sf_art "$P5" 'F3/c.sfc' $BLU
# five games: the first three count, the others are never read
for g in a b c d e; do sf_put "$P5" "F5/$g.sfc"; done
sf_art "$P5" 'F5/a.sfc' $RED; sf_art "$P5" 'F5/b.sfc' $GRN
sf_art "$P5" 'F5/c.sfc' $BLU; sf_art "$P5" 'F5/d.sfc' $YEL
sf_art "$P5" 'F5/e.sfc' $CYN
# a game of its own and a folder below it: its game first, then the folder's
sf_put "$P5" 'Mixed/d.sfc'; sf_put "$P5" 'Mixed/Sub/s1.sfc'
sf_put "$P5" 'Mixed/Sub/s2.sfc'
sf_art "$P5" 'Mixed/d.sfc' $BLU; sf_art "$P5" 'Mixed/Sub/s1.sfc' $RED
sf_art "$P5" 'Mixed/Sub/s2.sfc' $GRN
# F2 F3 F5 Mixed: the carousel loads the pictures of the ones near the cursor
sf_run sf5 "$P5" 'w200,A,w1024,w600,R,w600,R,w600,R,w900,q'
SFP=$LOG/sf5.err
sheet() {	# sheet <folder> <n> <expect>: the picture on that sheet
	grep -q "^x7fe: folder preview \"$1\" sheet $2: $3\$" "$SFP"
}
ck "SF5 the list shows F2 F3 F5 Mixed" \
   grep -q '^x7fe: view open psx "" sel=0 n=4: \[F2/\] \[F3/\] \[F5/\] \[Mixed/\]' "$SFP"
ck "SF5 two games: the first one's picture is on sheet 1" \
   sheet F2 1 '8x8 0xF800'
ck "SF5 two games, the second has none: sheet 2 keeps its colour" \
   sheet F2 2 none
ck "SF5 two games: there is no third sheet's picture" \
   bash -c '! grep -q "\"F2\" sheet 3" "$0"' "$SFP"
ck "SF5 three games: their pictures on sheets 1, 2 and 3" \
   sheet F3 1 '8x8 0xF800'
ck "SF5 three games: sheet 2" sheet F3 2 '8x8 0x07E0'
ck "SF5 three games: sheet 3" sheet F3 3 '8x8 0x001F'
ck "SF5 five games: sheets 1, 2 and 3 are the first three games'" \
   sheet F5 1 '8x8 0xF800'
ck "SF5 five games: sheet 2" sheet F5 2 '8x8 0x07E0'
ck "SF5 five games: sheet 3" sheet F5 3 '8x8 0x001F'
ck "SF5 five games: the 4th and 5th game's pictures are never read" \
   bash -c '! grep -qE "0x(FFE0|07FF)" "$0"' "$SFP"
ck "SF5 a game and a folder below: the game's picture first" \
   sheet Mixed 1 '8x8 0x001F'
ck "SF5 then the folder's games, in order" \
   sheet Mixed 2 '8x8 0xF800'
ck "SF5 and the third" sheet Mixed 3 '8x8 0x07E0'
ck "SF5 five games: the preview is of the first three" \
   grep -q '^x7fe: folder preview "F5": 3 games: \[a\] \[b\] \[c\]$' "$SFP"
ck "SF5 a game and a folder below: the preview is d, then the folder's two" \
   grep -q '^x7fe: folder preview "Mixed": 3 games: \[d\] \[s1\] \[s2\]$' "$SFP"

# --------------------------------------------------------------- SF7
echo "== SF7: the folder's games stand in its pocket, in the accent's colours =="
# F3 is the page's second entry: its three games' pictures are one pure
# colour each (game 0 red, 1 green, 2 blue), so the pixels say where each
# game's medium stands: game 1 left of game 0, game 0 left of game 2
# (folder.json's slots for three games), in the carousel and the list view
sf_run sf7 "$P5" 'w200,A,w1024,R,w1500,ssf7-car,q'
printf 'games_view=list\n' >"$P5/share/system/x7-settings.cfg"
sf_run sf7l "$P5" 'w200,A,w1024,D,w1500,ssf7-list,q'
rm -f "$P5/share/system/x7-settings.cfg"
cat >"$SFLOG/sf7-pix.py" <<'PY'
import sys

def load(p):
    with open(p, "rb") as f:
        assert f.readline().strip() == b"P6"
        w, h = map(int, f.readline().split())
        f.readline()
        return w, h, f.read()

def classes(p):
    w, h, d = load(p)
    n = {"R": [0, 0], "G": [0, 0], "B": [0, 0]}
    for i in range(0, len(d), 3):
        # the carousel's neighbours (F2, F5) have pictures too: only the
        # centre of the page, where the pick stands
        if p.endswith("car.ppm") and not 190 <= (i // 3) % w < 450:
            continue
        r, g, b = d[i], d[i + 1], d[i + 2]
        c = ("R" if r >= 56 and g < 24 and b < 24 else
             "G" if g >= 56 and r < 24 and b < 24 else
             "B" if b >= 56 and r < 24 and g < 24 else None)
        if c:
            n[c][0] += 1
            n[c][1] += (i // 3) % w
    return {k: (v[0], v[1] / v[0] if v[0] else -1) for k, v in n.items()}

ok = True
for p in sys.argv[1:]:
    c = classes(p)
    print(p.split("/")[-1], {k: (v[0], round(v[1], 1)) for k, v in c.items()})
    ok = ok and all(v[0] >= 25 for v in c.values())
    ok = ok and c["G"][1] < c["R"][1] < c["B"][1]
sys.exit(0 if ok else 1)
PY
ck "SF7 the carousel: three games' pictures on three media, game 1 left of 0 left of 2" \
   python3 -B "$SFLOG/sf7-pix.py" "$OUT/sf7-car.ppm"
ck "SF7 the list view: the same three media in the folder on the shelf" \
   python3 -B "$SFLOG/sf7-pix.py" "$OUT/sf7-list.ppm"
# no folder model (a bad file, or no memory for it): the folder is a cartridge
# with a drawn picture, a yellow folder on a pale card (17,700 yellow pixels;
# the picture of a game without one has a yellow sun of 1,700)
mv "$P5/usr/share/x7game/frontend/models/folder" "$P5/folder-model"
sf_run sf7n "$P5" 'w200,A,w1024,R,w1500,ssf7-none,q'
mv "$P5/folder-model" "$P5/usr/share/x7game/frontend/models/folder"
ck "SF7 no folder model: the folder's drawn picture is on its cartridge" \
   python3 -B -c '
import sys
f = open(sys.argv[1], "rb")
f.readline()
w, h = map(int, f.readline().split())
f.readline()
d = f.read()
n = 0
for i in range(0, len(d), 3):
    r, g, b = d[i:i + 3]
    if 190 <= i // 3 % w < 450 and r > 90 and 0.7 * r < g < 0.95 * r and b < 0.55 * r:
        n += 1
print("yellow pixels in the middle:", n)
sys.exit(n < 8000)' "$OUT/sf7-none.ppm"
# the eight accents: what the frontend draws the folder's accent materials
# in, against tools/models/folder.py
: >"$SFLOG/sf7-accents.txt"
for acc in purple blue teal green orange red pink graphite; do
	printf 'accent=%s\n' "$acc" >"$P5/share/system/x7-settings.cfg"
	sf_run "sf7a-$acc" "$P5" 'w200,A,w1024,q'
	sed -n "s/^x7fe: ACC \(.*\)$/ACC \1/p" "$LOG/sf7a-$acc.err" |
		head -1 >>"$SFLOG/sf7-accents.txt"
done
rm -f "$P5/share/system/x7-settings.cfg"
python3 -B "$PGDIR/foldercheck.py" "$REPO" - "$SFLOG/sf7-accents.txt" \
	>"$SFLOG/sf7-accents.out" 2>&1
sed -n 's/^\(ok\|FAIL\): \(accent.*\|all eight.*\)$/\1: SF7 \2/p' "$SFLOG/sf7-accents.out"
grep -q '^FAIL' "$SFLOG/sf7-accents.out" && fail=1

# rename: a game in Cat gets its new name in the gamelist under its path
# (X, Rename, the keyboard: A types "1", START saves); the game of the same
# name at the top level keeps its own
sf_g_tree
sf_run sf3r "$G" "w200,A,w1024,A,w1024,R,X,w100,${PSXD}D,A,w300,A,w100,ST,w500,q"
ck "SF3 rename: the gamelist names the game in Cat (under its path)" \
   grep -q '<path>./Cat/Beta.sfc</path><name>Ghost1</name>' \
	"$G/share/roms/psx/gamelist.xml"
ck "SF3 rename: the game of the same name at the top level kept its name" \
   grep -q '<path>./Beta.sfc</path><name>Keep</name>' \
	"$G/share/roms/psx/gamelist.xml"

# --------------------------------------------------------------- SF6
echo "== SF6: the limits =="
L6=$SFR/limits
sf_tree "$L6"
# 8200 games two folders down: the cap on games in folders (8192) leaves 8
sf_put "$L6" 'Cat/top.sfc'
mkdir -p "$L6/share/roms/psx/Cat/Sub"
for i in $(seq 1 8200); do : >"$L6/share/roms/psx/Cat/Sub/g$i.sfc"; done
# a key that does not fit 255 bytes: skipped and counted, its neighbours stay
LN=$(printf 'n%.0s' $(seq 1 110))
sf_put "$L6" "Cat/$LN/$LN/long.sfc"
sf_put "$L6" "Cat/$LN/$LN/other.sfc"
sf_put "$L6" 'Cat/short.sfc'
sf_run sf6 "$L6" 'w200,A,w800,q'
ck "SF6 the 8 games over the cap and the 2 whose key is over 255 bytes are counted at boot" \
   grep -qx 'x7fe: games: 10 entries skipped: names too long, or too many in folders' \
	"$LOG/sf6.err"
ck "SF6 the system lists 8192 games in folders and the 2 short ones beside them" \
   grep -q ' psx=8194' "$LOG/sf6.err"
# --------------------------------------------------------------- SF8
echo "== SF8: a tree from before the sub-folders (the old folder keys) =="
# "Old" was ONE game (several .cue files, no .m3u: the first .cue started it)
# and is a category now. What the owner kept under its old key (settings,
# the gamelist's name, the label picture, a position, the parent's block)
# goes on working for the file the old scan started, and for that file only
sf_old_tree() {	# sf_old_tree <root>: the upgraded tree (a second emulator for psx)
	local U=$1 d
	sf_tree "$U"
	sed -i -E 's/^psx[[:space:]].*$/psx  pcsx4all,gpsp  PlayStation/' \
		"$U/usr/share/x7game/systems.txt"
	for d in 1 2; do
		sf_put "$U" "Old/Disc $d.cue" "FILE \"Disc $d.bin\" BINARY
"
		sf_put "$U" "Old/Disc $d.bin"
	done
	sf_put "$U" 'Other.sfc'
	sf_put "$U" 'Cat/y.sfc'
	sf_put "$U" 'Cat/Sub/x.sfc'
	cat >"$U/share/roms/psx/gamelist.xml" <<'XML'
<?xml version="1.0"?>
<gameList>
  <game><path>./Old</path><name>Alpha Old</name></game>
</gameList>
XML
	printf '%s\n' "psx${G_TAB}Old${G_TAB}emulator${G_TAB}gpsp" \
		"psx${G_TAB}Old${G_TAB}color${G_TAB}red" \
		>"$U/share/system/frontend-games.cfg"
	sf_art "$U" 'Old' $RED	# the label picture of the folder-game
	mkdir -p "$U/share/system/positions"
	SF_OLDPOS=$(sf_pos "$U" psx 'Old' 1700000000)
}
U=$SFR/upgrade
sf_old_tree "$U"
sf_run sf8a "$U" 'w200,A,w1024,R,A,w1024,q' \
	X7FE_FAKE_GAME='exit 0'
SFL=$LOG/sf8a.err
ck_view "SF8 the old folder is a category: the file the old scan started has the gamelist's name" \
	2 'folder psx "Old" sel=0: [Alpha Old] [Disc 2]'
ck "SF8 the folder's preview has the old label on that disc (and none on the other)" \
   grep -q '^x7fe: folder preview "Old" sheet 1: 8x8 0xF800$' "$SFL"
# launch the first entry: the old per-game emulator, then the second entry
sf_run sf8b "$U" 'w200,A,w1024,R,A,w1024,A,w3000,w3000,q' \
	X7FE_FAKE_GAME='exit 0'
ck "SF8 the old setting is that disc's: it starts in gpsp" \
   grep -q 'launching .*/share/roms/psx/Old/Disc 1.cue on gpsp' "$LOG/sf8b.err"
sf_run sf8c "$U" 'w200,A,w1024,R,A,w1024,R,w400,A,w3000,w3000,q' \
	X7FE_FAKE_GAME='exit 0'
ck "SF8 the other disc has no setting: the system's emulator" \
   grep -q 'launching .*/share/roms/psx/Old/Disc 2.cue on pcsx4all' "$LOG/sf8c.err"
# the Switcher: the position saved under the old key starts that disc
sf_run sf8d "$U" 'w300,+FN,w900,-FN,w300,A,w3000,w3000,q' \
	X7FE_NOW='2026-03-04 10:11:12' X7FE_FAKE_GAME='exit 0' \
	X7FE_SWITCHER_TRACE=1
ck "SF8 Switcher: the old position is listed and A starts the disc the old scan started" \
   grep -q 'launching .*/share/roms/psx/Old/Disc 1.cue on ' "$LOG/sf8d.err"
# B1: the parent's block of the old key covers every disc below it
mkdir -p "$U/sec"
sf_sec "$U/sec" block_game=psx/Old
rm -f "$U/share/system/frontend.state"
sf_run sf8e "$U" 'w200,A,w1024,q' X7FE_SEC_DIR="$U/sec"
SFL=$LOG/sf8e.err
ck_view "SF8 a block on the folder's old key hides what is in it now (the folder is not listed)" \
	1 'open psx "" sel=0: [Cat/] [Other]'
sf_run sf8f "$U" 'w300,+FN,w900,-FN,w300,A,w3000,w3000,q' \
	X7FE_SEC_DIR="$U/sec" X7FE_NOW='2026-03-04 10:11:12' \
	X7FE_FAKE_GAME='exit 0' X7FE_SWITCHER_TRACE=1
ck "SF8 and the Switcher does not start a disc of it (child mode)" \
   bash -c '! grep -q "launching .*psx/Old/" "$0"' "$LOG/sf8f.err"
sf_sec "$U/sec" block_game=psx/Cat
rm -f "$U/share/system/frontend.state"
sf_run sf8g "$U" 'w200,A,w1024,q' X7FE_SEC_DIR="$U/sec"
SFL=$LOG/sf8g.err
ck_view "SF8 a block on a category hides every game below it, at any depth" \
	1 'open psx "" sel=0: [Old/] [Other]'

# the minors: soft patches, a one-game folder with a name near the limit, a
# link to a category, an .m3u that names a file in a sub-folder
X8=$SFR/misc
sf_tree "$X8"
sf_put "$X8" 'Pt/Game.sfc'; sf_put "$X8" 'Pt/Game.ips'; sf_put "$X8" 'Pt/Game.bps'
sf_put "$X8" 'Pack/Pack.m3u' 'discs/d1.chd
'
sf_put "$X8" 'Pack/discs/d1.chd'
sf_put "$X8" 'Pack/discs/extra.sfc'
mkdir -p "$X8/outside2"
printf 'x' >"$X8/outside2/a.sfc"; printf 'x' >"$X8/outside2/b.sfc"
ln -s "$X8/outside2" "$X8/share/roms/psx/Lcat"
LF=$(printf 'n%.0s' $(seq 1 250))
sf_put "$X8" "$LF/game.cue" 'FILE "game.bin" BINARY
'
sf_put "$X8" "$LF/game.bin"
sf_run sf8h "$X8" 'w200,A,w1024,A,w1024,q'
SFL=$LOG/sf8h.err
ck "SF8 soft patches (.ips, .bps) are the game's, not games: [Pt] is one entry" \
   bash -c 'grep "^x7fe: view open psx" "$0" | head -1 | grep -q "\[Pt\]"' "$SFL"
ck "SF8 an index that names a file in a sub-folder: the folder stays a category" \
   bash -c 'grep "^x7fe: view open psx" "$0" | head -1 | grep -q "\[Pack/\]"' "$SFL"
ck "SF8 a linked category is not entered or listed" \
   bash -c '! grep -q "Lcat\|outside2" "$0"' "$SFL"
ck "SF8 a game folder whose folder + file name is over 255 bytes is not hidden" \
   bash -c 'grep "^x7fe: view open psx" "$0" | head -1 | grep -q "\[n\{100,\}\]"' "$SFL"
ck "SF8 and nothing was skipped for its length" \
   bash -c '! grep -q "entries skipped" "$0"' "$SFL"
sf_run sf8i "$X8" 'w200,A,w1024,A,w1024,q'
SFL=$LOG/sf8i.err
ck_view "SF8 the .m3u hides the file it names, not the folder: the other game of its sub-folder is listed" \
	2 'folder psx "Pack" sel=0: [discs] [Pack]'

# delete: a one-game folder inside a category, and the sheets' shared files
D8=$SFR/del
sf_tree "$D8"
sf_put "$D8" 'Cat/Game/Game.cue' 'FILE "Game.bin" BINARY
'
sf_put "$D8" 'Cat/Game/Game.bin'
sf_put "$D8" 'Cat/other.sfc'
sf_run sf8j "$D8" "w200,A,w1024,A,w1024,X,w100,${PSXD}D,D,D,A,w50,R,A,w800,q"
ck "SF8 delete: the one-game folder in a category: its files went" \
   test ! -e "$D8/share/roms/psx/Cat/Game/Game.cue" -a \
	! -e "$D8/share/roms/psx/Cat/Game/Game.bin"
ck "SF8 delete: the other game of the category stayed" \
   test -s "$D8/share/roms/psx/Cat/other.sfc"
# two sheets that share a track: deleting the first keeps the shared file
S8=$SFR/share
sf_tree "$S8"
sf_put "$S8" 'Cat/a.cue' 'FILE "shared.bin" BINARY
'
sf_put "$S8" 'Cat/b.cue' 'FILE "shared.bin" BINARY
FILE "b.bin" BINARY
'
sf_put "$S8" 'Cat/shared.bin'; sf_put "$S8" 'Cat/b.bin'
sf_run sf8k "$S8" "w200,A,w1024,A,w1024,X,w100,${PSXD}D,D,D,A,w50,R,A,w800,q"
ck "SF8 delete: the sheet went" test ! -e "$S8/share/roms/psx/Cat/a.cue"
ck "SF8 delete: a track another sheet names stayed, and that sheet" \
   test -e "$S8/share/roms/psx/Cat/shared.bin" -a -e "$S8/share/roms/psx/Cat/b.cue" \
	-a -e "$S8/share/roms/psx/Cat/b.bin"
# a sheet with a BOM and CRLF line ends: its track is found
B8=$SFR/bom
sf_tree "$B8"
printf '\xef\xbb\xbfFILE "c.bin" BINARY\r\n  TRACK 01 MODE2/2352\r\n' |
	{ mkdir -p "$B8/share/roms/psx/Cat"; cat >"$B8/share/roms/psx/Cat/c.cue"; }
sf_put "$B8" 'Cat/c.bin'
sf_put "$B8" 'Cat/z.sfc'
sf_run sf8l "$B8" "w200,A,w1024,A,w1024,X,w100,${PSXD}D,D,D,A,w50,R,A,w800,q"
ck "SF8 delete: a sheet with a BOM and CRLF: the sheet and its track went" \
   test ! -e "$B8/share/roms/psx/Cat/c.cue" -a ! -e "$B8/share/roms/psx/Cat/c.bin"
ck "SF8 delete: the other game of the category stayed" \
   test -s "$B8/share/roms/psx/Cat/z.sfc"
# an index that names a file in a sub-folder: delete takes that file, and
# no other file of the sub-folder
sf_run sf8m "$X8" "w200,A,w1024,A,w1024,R,X,w100,${PSXD}D,D,D,A,w50,R,A,w800,q"
ck "SF8 delete: the .m3u and the file it names went" \
   test ! -e "$X8/share/roms/psx/Pack/Pack.m3u" -a \
	! -e "$X8/share/roms/psx/Pack/discs/d1.chd"
ck "SF8 delete: the other game in that sub-folder stayed" \
   test -s "$X8/share/roms/psx/Pack/discs/extra.sfc"

# two playlists of one disc: deleting one keeps the disc whole (a kept
# sheet's tracks are kept too)
M8=$SFR/twom3u
sf_tree "$M8"
sf_put "$M8" 'Cat/a.m3u' 'd1.cue
'
sf_put "$M8" 'Cat/b.m3u' 'd1.cue
'
sf_put "$M8" 'Cat/d1.cue' 'FILE "d1.bin" BINARY
'
sf_put "$M8" 'Cat/d1.bin'
sf_put "$M8" 'Cat/z.sfc'
sf_run sf8o "$M8" "w200,A,w1024,A,w1024,X,w100,${PSXD}D,D,D,A,w50,R,A,w800,q"
ck "SF8 delete: two playlists of one disc: the chosen one went" \
   test ! -e "$M8/share/roms/psx/Cat/a.m3u"
ck "SF8 delete: and the disc the other lists is whole" \
   test -e "$M8/share/roms/psx/Cat/b.m3u" -a \
	-e "$M8/share/roms/psx/Cat/d1.cue" -a -e "$M8/share/roms/psx/Cat/d1.bin"

# a sheet that cannot be read (here a link onto itself) might name any
# track: nothing is deleted, in a folder or at the top. A folder with a
# sheet's name, or a sheet that is gone, names nothing
for where in Cat/ ''; do
	U8=$SFR/unread
	sf_tree "$U8"
	sf_put "$U8" "${where}a.cue" 'FILE "shared.bin" BINARY
'
	sf_put "$U8" "${where}shared.bin"
	sf_put "$U8" "${where}z.sfc"
	ln -s b.cue "$U8/share/roms/psx/${where}b.cue"
	sf_run sf8p "$U8" "w200,A,w1024,${where:+A,w1024,}X,w100,${PSXD}D,D,D,A,w50,R,A,w800,q"
	ck "SF8 delete: an unreadable sheet beside it (${where:-top}): nothing goes" \
	   test -e "$U8/share/roms/psx/${where}a.cue" -a \
		-e "$U8/share/roms/psx/${where}shared.bin"
	ck "SF8 delete: and it is said (${where:-top})" \
	   grep -q 'x7fe: toast Could not delete' "$LOG/sf8p.err"
	rm "$U8/share/roms/psx/${where}b.cue"
	mkdir "$U8/share/roms/psx/${where}dir.cue"
	ln -s nowhere "$U8/share/roms/psx/${where}gone.cue"
	sf_run sf8q "$U8" "w200,A,w1024,${where:+A,w1024,}X,w100,${PSXD}D,D,D,A,w50,R,A,w800,q"
	ck "SF8 delete: a folder named like a sheet, a dangling one (${where:-top}): the game goes" \
	   test ! -e "$U8/share/roms/psx/${where}a.cue" -a \
		! -e "$U8/share/roms/psx/${where}shared.bin"
done

# a folder that looks like one game only because a folder below the depth
# limit was not looked into is not deleted whole
P8=$SFR/deep
sf_tree "$P8"
sf_put "$P8" 'L1/a.sfc'
sf_put "$P8" 'L1/L2/b.sfc'
sf_put "$P8" 'L1/L2/L3/c.sfc'
sf_put "$P8" 'L1/L2/L3/game/game.sfc'
sf_put "$P8" 'L1/L2/L3/game/more/other.sfc'
sf_run sf8r "$P8" "w200,A,w1024,A,w1024,A,w1024,A,w1024,R,X,w100,${PSXD}D,D,D,A,w800,R,A,w800,q"
ck "SF8 delete: the folder at the depth limit shows as its one game, as before" \
   grep -qF 'view folder psx "L1/L2/L3" sel=0 n=2: [c] [game]' "$LOG/sf8r.err"
ck "SF8 delete: but a delete leaves the folder below the limit" \
   test -e "$P8/share/roms/psx/L1/L2/L3/game/more/other.sfc" -a \
	-e "$P8/share/roms/psx/L1/L2/L3/game/game.sfc"
ck "SF8 delete: a folder that cannot go is not offered Delete, and it is said" \
   grep -q 'x7fe: dialog title=\[game\] rows=0 buttons=\[OK\]' "$LOG/sf8r.err"
ck "SF8 delete: and no delete is tried" \
   bash -c '! grep -q "Could not delete" "$0"' "$LOG/sf8r.err"
rm -r "$P8/share/roms/psx/L1/L2/L3/game/more"
sf_run sf8s "$P8" "w200,A,w1024,A,w1024,A,w1024,A,w1024,R,X,w100,${PSXD}D,D,D,A,w50,R,A,w800,q"
ck "SF8 delete: with nothing left out, the one-game folder goes" \
   test ! -e "$P8/share/roms/psx/L1/L2/L3/game" -a \
	-e "$P8/share/roms/psx/L1/L2/L3/c.sfc"

# the caps: a 64 KiB sheet and a sheet that names 512+ files are not read
# (the folder is a category and the index one entry); a category of 1000
# .cue games has them all and the scan reads no sheet
C8=$SFR/caps
sf_tree "$C8"
{ printf 'FILE "Big.bin" BINARY\n'; head -c 70000 /dev/zero | tr '\0' '#'; printf '\n'; } |
	{ mkdir -p "$C8/share/roms/psx/Big"; cat >"$C8/share/roms/psx/Big/Big.cue"; }
sf_put "$C8" 'Big/Big.bin'; sf_put "$C8" 'Big/z.sfc'
mkdir -p "$C8/share/roms/psx/Many"
for i in $(seq 1 600); do : >"$C8/share/roms/psx/Many/t$i.bin"; done
seq 1 600 | sed 's/^/t/; s/$/.bin/' >"$C8/share/roms/psx/Many/Many.m3u"
sf_put "$C8" 'Many/z.sfc'
mkdir -p "$C8/share/roms/psx/Thou"
for i in $(seq 1 1000); do
	printf 'FILE "g%s.bin" BINARY\n' "$i" >"$C8/share/roms/psx/Thou/g$i.cue"
	: >"$C8/share/roms/psx/Thou/g$i.bin"
done
sf_run sf8n "$C8" 'w200,A,w1024,A,w1024,B,w1024,R,A,w1024,B,w1024,R,A,w1024,q'
SFL=$LOG/sf8n.err
ck_view "SF8 a sheet over 64 KiB is not read: the index is an entry, its track hidden, the neighbour stays" \
	2 'folder psx "Big" sel=0: [Big] [z]'
ck_view "SF8 an index naming over 512 files: the same, never an error for the system" \
	4 'folder psx "Many" sel=0: [Many] [z]'
ck "SF8 a category of 1000 CD games lists all of them, one entry each" \
   bash -c 'grep "^x7fe: view folder psx \"Thou\"" "$0" | head -1 | grep -q " n=1000:"' "$SFL"
ck "SF8 and nothing is skipped (the caps are on files named, not on entries)" \
   bash -c '! grep -q "entries skipped" "$0"' "$SFL"

# five folders walked right and back left: every one's preview loaded once (the\n# label slots keep all five: none is evicted by another one in view)
F8=$SFR/five
sf_tree "$F8"
for f in 1 2 3 4 5; do
	for g in a b c; do
		sf_put "$F8" "F$f/$g.sfc"
		sf_art "$F8" "F$f/$g.sfc" $RED
	done
done
sf_run sf8o "$F8" 'w200,A,w1024,R,w500,R,w500,R,w500,R,w500,L,w500,L,w500,L,w500,L,w800,q'
for f in 1 2 3 4 5; do
	ck "SF8 five folders in view: F$f's preview loaded once, no thrash" \
	   test "$(grep -c "^x7fe: folder preview \"F$f\": 3 games" "$LOG/sf8o.err")" -eq 1
done

# --------------------------------------------------------------- SF9
echo "== SF9: the old key, to the end =="
# "System default" on the disc the old key belongs to takes the old line
# with it (or the old choice would come back as the disc's own)
D9=$SFR/upgrade-default
sf_old_tree "$D9"
sf_run sf9a "$D9" 'w200,A,w1024,R,A,w1024,X,w300,R,w400,q'
ck "SF9 the options panel of that disc has an Emulator row" \
   grep -q '^x7fe: options: \[Emulator' "$LOG/sf9a.err"
ck "SF9 System default removes the old key's emulator line" \
   bash -c '! grep -q "^psx	Old	emulator" "$0"' "$D9/share/system/frontend-games.cfg"
ck "SF9 and the old key's other settings stay (the colour)" \
   grep -q "^psx${G_TAB}Old${G_TAB}color${G_TAB}red" "$D9/share/system/frontend-games.cfg"
sf_run sf9b "$D9" 'w200,A,w1024,R,A,w1024,A,w3000,w3000,q' X7FE_FAKE_GAME='exit 0'
ck "SF9 the disc now starts in the system's emulator" \
   grep -q 'launching .*/share/roms/psx/Old/Disc 1.cue on pcsx4all' "$LOG/sf9b.err"

# the heir deleted: disc 2 is the folder's one game then, under that very
# key, and must inherit nothing that was kept for the folder
E9=$SFR/upgrade-heir
sf_old_tree "$E9"
sf_run sf9c "$E9" 'w200,A,w1024,R,A,w1024,X,w300,q'
sed -n 's/^x7fe: options: //p' "$LOG/sf9c.err" | head -1 >"$SFLOG/sf9-rows.txt"
ck "SF9 the options panel lists a Delete row" grep -q 'Delete' "$SFLOG/sf9-rows.txt"
SF9_DOWNS=$(python3 -B - "$SFLOG/sf9-rows.txt" <<'PY'
import re, sys
rows = re.findall(r"\[([^\]]*)\]", open(sys.argv[1]).read())
i = next((k for k, r in enumerate(rows) if r.startswith("Delete")), 0)
print("D," * i, end="")
PY
)
sf_run sf9d "$E9" "w200,A,w1024,R,A,w1024,X,w300,${SF9_DOWNS}A,w300,R,A,w1200,q"
ck "SF9 the heir's files are gone" \
   test ! -e "$E9/share/roms/psx/Old/Disc 1.cue" -a \
	! -e "$E9/share/roms/psx/Old/Disc 1.bin"
ck "SF9 disc 2 stayed" test -s "$E9/share/roms/psx/Old/Disc 2.cue"
ck "SF9 the old key's settings went with the heir" \
   bash -c '! grep -q "^psx	Old	" "$0"' "$E9/share/system/frontend-games.cfg"
ck "SF9 the old key's position went" \
   test ! -e "$E9/share/system/positions/$SF_OLDPOS.pos"
ck "SF9 the old key's gamelist name went" \
   bash -c '! grep -q "Alpha Old" "$0"' "$E9/share/roms/psx/gamelist.xml"
ck "SF9 the old key's label picture went" \
   test ! -e "$E9/share/roms/psx/media/x7/Old.x7l"
sf_run sf9e "$E9" 'w200,A,w1024,R,A,w3000,w3000,q' X7FE_FAKE_GAME='exit 0'
ck "SF9 disc 2 starts in the system's emulator, not the old gpsp" \
   grep -q 'launching .*/share/roms/psx/Old/Disc 2.cue on pcsx4all' "$LOG/sf9e.err"
sf_run sf9f "$E9" 'w200,A,w1024,q'
SFL=$LOG/sf9f.err
ck_view "SF9 the folder is one game again, with its own name (not the old gamelist's)" \
	1 'open psx "" sel=1: [Cat/] [Old] [Other]'

# A folder entry the parent made (the old key of a folder that was one game)
# covers the discs of the category it is now: the Security page of the system
# lists it as a row of its own ("Old (all games)"), X removes it, and a disc
# switched on takes it apart (each other disc keeps an entry of its own) -
# in block mode, and in allow mode with a hidden folder
echo "-- the Security page's games of a system: a folder entry that covers games"
SF9_DN="D,w150,D,w150,D,w150,D,w150,D,w150,D,w150,D,w150,"
SF9_SYS="w300,R1,w600,R1,w800,${SF9_DN}A,w800,${SF9_DN}A,w800,A,w800"
sf_sec_tree() {	# sf_sec_tree <root> <security lines...>: the upgraded tree, child mode off
	local root=$1
	shift
	sf_old_tree "$root"
	mkdir -p "$root/sec"
	sf_sec "$root/sec" "$@"
	sed -i 's/^child=1/child=0/' "$root/sec/security"
}
sf_lastrows() { grep '^x7fe: secgames ' "$1" | tail -1; }
S9=$SFR/secb
sf_sec_tree "$S9" mode=block block_game=psx/Old
sf_run sf9g "$S9" "$SF9_SYS,q" X7FE_SEC_DIR="$S9/sec"
ck "SF9 block: the folder's entry is a row of its own, the discs show as off" \
   bash -c 'grep "^x7fe: secgames psx " "$0" | head -1 | grep -qF "[Old/Disc 1.cue off] [Old/Disc 2.cue off] [Other.sfc on] [Cat/Sub on] [Cat/y.sfc on] [*Old]"' "$LOG/sf9g.err"
# A on the first disc: the folder's entry is replaced by one for the other disc
sf_run sf9h "$S9" "$SF9_SYS,A,w600,q" X7FE_SEC_DIR="$S9/sec"
ck "SF9 block: a disc switched on: it shows, the other disc is still blocked, no folder row" \
   bash -c 'sf=$(grep "^x7fe: secgames psx " "$0" | tail -1); echo "$sf" | grep -qF "[Old/Disc 1.cue on] [Old/Disc 2.cue off]" && ! echo "$sf" | grep -qF "[*Old]"' "$LOG/sf9h.err"
ck "SF9 block: the file holds the other disc's entry, not the folder's, not this disc's" \
   bash -c 'grep -qx "block_game=psx/Old/Disc 2.cue" "$0" && ! grep -qx "block_game=psx/Old" "$0" && ! grep -qx "block_game=psx/Old/Disc 1.cue" "$0"' "$S9/sec/security"
# X on the folder's row: removed, the discs show again
sf_sec_tree "$S9" mode=block block_game=psx/Old
sf_run sf9i "$S9" "$SF9_SYS,${SF9_DN%D,w150,D,w150,},X,w500,R,w150,A,w600,q" X7FE_SEC_DIR="$S9/sec"
ck "SF9 block: X on the folder's row and Remove: its entry is gone from the file" \
   bash -c '! grep -q "^block_game=" "$0"' "$S9/sec/security"
ck "SF9 block: and both discs show" \
   bash -c 'sf=$(grep "^x7fe: secgames psx " "$0" | tail -1); echo "$sf" | grep -qF "[Old/Disc 1.cue on] [Old/Disc 2.cue on]" && ! echo "$sf" | grep -qF "[*Old]"' "$LOG/sf9i.err"
# allow mode: the system is allowed, the folder hidden by an entry
S9A=$SFR/seca
sf_sec_tree "$S9A" mode=allow allow_sys=psx allow_hide_game=psx/Old
sf_run sf9j "$S9A" "$SF9_SYS,q" X7FE_SEC_DIR="$S9A/sec"
ck "SF9 allow: a hidden folder's entry is a row of its own too" \
   bash -c 'grep "^x7fe: secgames psx " "$0" | head -1 | grep -qF "[Old/Disc 1.cue off] [Old/Disc 2.cue off]" && grep "^x7fe: secgames psx " "$0" | head -1 | grep -qF "[*Old]"' "$LOG/sf9j.err"
sf_run sf9k "$S9A" "$SF9_SYS,A,w600,q" X7FE_SEC_DIR="$S9A/sec"
ck "SF9 allow: a disc switched on shows, the other stays hidden, the folder row is gone" \
   bash -c 'sf=$(grep "^x7fe: secgames psx " "$0" | tail -1); echo "$sf" | grep -qF "[Old/Disc 1.cue on] [Old/Disc 2.cue off]" && ! echo "$sf" | grep -qF "[*Old]"' "$LOG/sf9k.err"
ck "SF9 allow: the file hides the other disc, not the folder" \
   bash -c 'grep -qx "allow_hide_game=psx/Old/Disc 2.cue" "$0" && ! grep -qx "allow_hide_game=psx/Old" "$0"' "$S9A/sec/security"
# a covered game that Customization hides at that moment (the gamelist says
# <hidden>true</hidden>) is not on the page, but the folder's entry covers it
# all the same: switching the other disc on must give it an entry of its own,
# or it is free the day it is shown again
S9H=$SFR/sech
sf_sec_tree "$S9H" mode=block block_game=psx/Old
cat >"$S9H/share/roms/psx/gamelist.xml" <<'XML'
<?xml version="1.0"?>
<gameList>
  <game><path>./Old/Disc 2.cue</path><name>Disc Two</name><hidden>true</hidden></game>
</gameList>
XML
sf_run sf9l "$S9H" "$SF9_SYS,A,w600,q" X7FE_SEC_DIR="$S9H/sec"
ck "SF9 hidden: the page lists only the disc Customization shows, switched on" \
   bash -c 'sf=$(grep "^x7fe: secgames psx " "$0" | tail -1); echo "$sf" | grep -qF "[Old/Disc 1.cue on]" && ! echo "$sf" | grep -qF "Disc 2"' "$LOG/sf9l.err"
ck "SF9 hidden: the hidden disc got its own block, the folder's entry is gone" \
   bash -c 'grep -qx "block_game=psx/Old/Disc 2.cue" "$0" && ! grep -qx "block_game=psx/Old" "$0"' "$S9H/sec/security"
# shown again: it is still blocked
cat >"$S9H/share/roms/psx/gamelist.xml" <<'XML'
<?xml version="1.0"?>
<gameList>
  <game><path>./Old/Disc 2.cue</path><name>Disc Two</name></game>
</gameList>
XML
sf_run sf9m "$S9H" "$SF9_SYS,q" X7FE_SEC_DIR="$S9H/sec"
ck "SF9 hidden: shown again, the disc is still blocked and the other is on" \
   bash -c 'grep "^x7fe: secgames psx " "$0" | head -1 | grep -qF "[Old/Disc 1.cue on] [Old/Disc 2.cue off]"' "$LOG/sf9m.err"
# allow mode, the folder allowed by its entry and one disc of it hidden: that
# disc switched on leaves the folder's entry and the other disc as they were
S9B=$SFR/secab
sf_sec_tree "$S9B" mode=allow allow_game=psx/Old 'allow_hide_game=psx/Old/Disc 2.cue'
sf_run sf9n "$S9B" "$SF9_SYS,D,w150,A,w600,q" X7FE_SEC_DIR="$S9B/sec"
ck "SF9 allow: a hidden disc of an allowed folder is off, the other on" \
   bash -c 'grep "^x7fe: secgames psx " "$0" | head -1 | grep -qF "[Old/Disc 1.cue on] [Old/Disc 2.cue off]"' "$LOG/sf9n.err"
ck "SF9 allow: switched on, both are on, the folder's entry is still there" \
   bash -c 'sf=$(grep "^x7fe: secgames psx " "$0" | tail -1); echo "$sf" | grep -qF "[Old/Disc 1.cue on] [Old/Disc 2.cue on]" && echo "$sf" | grep -qF "[*Old]"' "$LOG/sf9n.err"

# The child's favorites on the same page (docs/SECURITY.md 4.3): Y marks the
# game, which is on then whatever the lists say; without the mark it is what
# they say again; switched off, it has no mark
echo "-- the Security page's games of a system: the child's favorites"
S9F=$SFR/secf
sf_sec_is() {	# sf_sec_is <root> <line...>: the lists the file has, sorted
	local root=$1
	shift
	[ "$(grep -E '^(block|allow|fav)_' "$root/sec/security" | LC_ALL=C sort)" = \
	  "$(printf '%s\n' "$@" | sed '/^$/d' | LC_ALL=C sort)" ]
}
sf_row() { sf_lastrows "$LOG/$1.err" | grep -qF -- "$2"; }	# sf_row <tag> <rows>
sf_frun() { sf_run "$1" "$S9F" "$2" X7FE_SEC_DIR="$S9F/sec" X7FE_DRAWLOG=1 X7FE_FULLDIRTY=1; }
sf_drew() { grep -qF -- "$2" "$OUT/$1.draw"; }	# sf_drew <snapshot> <text>
sf_sec_tree "$S9F" mode=block 'block_game=psx/Old/Disc 1.cue'
sf_frun sf9p "$SF9_SYS,Y,w600,sSF9-fav,q"
ck "SF9 fav: Y on a blocked disc: it is a favorite and on" \
   sf_row sf9p '[Old/Disc 1.cue on fav] [Old/Disc 2.cue on]'
ck "SF9 fav: the file has the mark, and the block still" \
   sf_sec_is "$S9F" 'block_game=psx/Old/Disc 1.cue' 'fav_game=psx/Old/Disc 1.cue'
ck "SF9 fav: the page says what Y does" \
   grep -qF 'x7fe: hints [Y FAVORITE] [X REMOVE] [B BACK] [A TOGGLE]' "$LOG/sf9p.err"
sf_frun sf9q "$SF9_SYS,Y,w600,q"
ck "SF9 fav: Y again: no favorite, and blocked again" \
   sf_row sf9q '[Old/Disc 1.cue off] [Old/Disc 2.cue on]'
ck "SF9 fav: the file has the block alone" \
   sf_sec_is "$S9F" 'block_game=psx/Old/Disc 1.cue'
sf_frun sf9r "$SF9_SYS,D,w150,Y,w600,A,w600,q"
ck "SF9 fav: A on a favorite: off, and no favorite" \
   sf_row sf9r '[Old/Disc 1.cue off] [Old/Disc 2.cue off]'
ck "SF9 fav: and none in the file" \
   sf_sec_is "$S9F" 'block_game=psx/Old/Disc 1.cue' 'block_game=psx/Old/Disc 2.cue'
sf_sec_tree "$S9F" mode=block 'fav_game=psx/Old/Disc 1.cue'
sf_frun sf9s "$SF9_SYS,X,w500,R,w150,A,w600,q"
ck "SF9 fav: X on a favorite and Remove: off, and no favorite" \
   sf_row sf9s '[Old/Disc 1.cue off] [Old/Disc 2.cue on]'
ck "SF9 fav: and none in the file (X)" \
   sf_sec_is "$S9F" 'block_game=psx/Old/Disc 1.cue'
# a blocked system: the favorite brings it back, and the line under the rows
# says that the other games' switches do not count
sf_sec_tree "$S9F" mode=block block_sys=psx
sf_frun sf9t "$SF9_SYS,sSF9-sysoff,Y,w600,sSF9-sysfav,q"
ck "SF9 fav: a blocked system says Hidden" sf_drew SF9-sysoff 'Hidden'
ck "SF9 fav: with a favorite in it Only favorites" sf_drew SF9-sysfav 'Only favorites'
ck "SF9 fav: the system stays blocked" \
   sf_sec_is "$S9F" block_sys=psx 'fav_game=psx/Old/Disc 1.cue'
sed -i 's/^child=0/child=1/' "$S9F/sec/security"
sf_frun sf9u 'w200,A,w1024,q'
SFL=$LOG/sf9u.err
ck_view "SF9 fav: in child mode that one game is there, in Favorites" \
	1 'open favorites "" sel=0: [Alpha Old]'
# (child mode off again) its row on the page before: X removes the system,
# and the favorites in it go too
sed -i 's/^child=1/child=0/' "$S9F/sec/security"
sf_frun sf9v "${SF9_SYS%,A,w800},sSF9-review,X,w500,R,w150,A,w600,sSF9-review2,q"
ck "SF9 fav: the system is in the list of what shows" sf_drew SF9-review 'Visible'
ck "SF9 fav: X on it and Remove: hidden, its favorites gone" \
   bash -c 'grep -qF Hidden "$0" && ! grep -qF Visible "$0"' "$OUT/SF9-review2.draw"
ck "SF9 fav: and none in the file (the system)" sf_sec_is "$S9F" block_sys=psx
# a folder's entry taken apart (above): the other disc keeps its mark
sf_sec_tree "$S9F" mode=block block_game=psx/Old 'fav_game=psx/Old/Disc 2.cue'
sf_frun sf9w "$SF9_SYS,A,w600,q"
ck "SF9 fav: a disc switched on in a blocked folder: the other is still a favorite" \
   sf_row sf9w '[Old/Disc 1.cue on] [Old/Disc 2.cue on fav]'
ck "SF9 fav: with a block of its own under the mark" \
   sf_sec_is "$S9F" 'block_game=psx/Old/Disc 2.cue' 'fav_game=psx/Old/Disc 2.cue'
# allow mode: nothing is allowed but the favorite
sf_sec_tree "$S9F" mode=allow
sf_frun sf9x "w300,R1,w600,R1,w800,${SF9_DN}A,w800,sSF9-none,q"
ck "SF9 fav: allow mode, nothing at all: the page says so" sf_drew SF9-none 'Nothing is allowed yet'
sf_sec_tree "$S9F" mode=allow 'fav_game=psx/Old/Disc 2.cue'
sf_frun sf9y "w300,R1,w600,R1,w800,${SF9_DN}A,w800,sSF9-one,${SF9_DN}A,w800,A,w800,q"
ck "SF9 fav: with a favorite it does not" \
   bash -c '! grep -qF "Nothing is allowed yet" "$0"' "$OUT/SF9-one.draw"
ck "SF9 fav: allow mode: the favorite is on, the rest off" \
   sf_row sf9y '[Old/Disc 1.cue off] [Old/Disc 2.cue on fav] [Other.sfc off]'
# marks of what is no game now: a file that is gone (one row, also when a
# block names it too), a folder that sorts games now, one with nothing in it
# any more, one with nothing but a save (a delete leaves that); X deletes each.
# (Cat/Sub is a game: its block has no row but the game's own)
sf_sec_tree "$S9F" mode=block block_game=psx/Gone.cue block_game=psx/Cat/Sub \
	fav_game=psx/Gone.cue fav_game=psx/Old fav_game=psx/Empty fav_game=psx/Saves
mkdir "$S9F/share/roms/psx/Empty" "$S9F/share/roms/psx/Saves"
echo save >"$S9F/share/roms/psx/Saves/game.srm"
sf_frun sf9z "$SF9_SYS,q"
ck "SF9 fav: marks of no game: a row each, one for a game with a block too" \
   bash -c 'sf=$(grep "^x7fe: secgames psx " "$0" | tail -1); test "$(echo "$sf" | grep -o "\[?[^]]*\]" | tr -d "\n")" = "[?Gone.cue][?Old][?Empty][?Saves]"' "$LOG/sf9z.err"
ck "SF9 fav: and the games in that folder have no mark" \
   sf_row sf9z '[Old/Disc 1.cue on] [Old/Disc 2.cue on]'
sf_frun sf9za "$SF9_SYS,D,w150,D,w150,D,w150,D,w150,D,w150,Y,w300,X,w500,R,w150,A,w600,q"
ck "SF9 fav: Y on such a row does nothing; X and Delete: the mark and the block go" \
   sf_sec_is "$S9F" block_game=psx/Cat/Sub fav_game=psx/Old fav_game=psx/Empty fav_game=psx/Saves
sf_frun sf9zb "$SF9_SYS,D,w150,D,w150,D,w150,D,w150,D,w150,X,w500,R,w150,A,w600,X,w500,R,w150,A,w600,X,w500,R,w150,A,w600,q"
ck "SF9 fav: the others go the same way" sf_sec_is "$S9F" block_game=psx/Cat/Sub
# what Customization hides now is on the card all the same: no row for a
# marked or a blocked game, nor for a folder's entry that covers only such ones
sf_sec_tree "$S9H" mode=block 'fav_game=psx/Old/Disc 2.cue' \
	'block_game=psx/Old/Disc 1.cue' block_game=psx/Old
cat >"$S9H/share/roms/psx/gamelist.xml" <<'XML'
<?xml version="1.0"?>
<gameList>
  <game><path>./Old/Disc 1.cue</path><name>Disc One</name><hidden>true</hidden></game>
  <game><path>./Old/Disc 2.cue</path><name>Disc Two</name><hidden>true</hidden></game>
</gameList>
XML
sf_run sf9zc "$S9H" "$SF9_SYS,q" X7FE_SEC_DIR="$S9H/sec"
ck "SF9 fav: games Customization hides are no entries to delete, nor is their folder" \
   bash -c 'sf=$(grep "^x7fe: secgames psx " "$0" | tail -1); echo "$sf" | grep -qF "[Other.sfc on]" && ! echo "$sf" | grep -qF "Old" && ! echo "$sf" | grep -qF "[?"' "$LOG/sf9zc.err"
# ...but a mark of that folder itself is no game's: a row, though the block of
# the same key has none, and X takes the mark alone
sf_sec "$S9H/sec" mode=block block_game=psx/Old fav_game=psx/Old
sed -i 's/^child=1/child=0/' "$S9H/sec/security"
sf_run sf9zd "$S9H" "$SF9_SYS,${SF9_DN}X,w500,R,w150,A,w600,q" X7FE_SEC_DIR="$S9H/sec"
ck "SF9 fav: the mark of a folder whose games are all hidden has a row" \
   bash -c 'grep "^x7fe: secgames psx " "$0" | head -1 | grep -qF "[?Old]"' "$LOG/sf9zd.err"
ck "SF9 fav: X on it and Delete: the mark goes, the folder's block stays" \
   sf_sec_is "$S9H" block_game=psx/Old
# every game of the system hidden: the system has no row, and what the lists
# say about it is not "Not on the card" (gba has no folder: that one is)
sf_sec "$S9H/sec" mode=allow allow_sys=psx fav_game=psx/Other.sfc \
	allow_game=psx/Cat/Sub allow_hide_game=psx/Cat/y.sfc fav_game=gba/Lost.gba
sed -i 's/^child=1/child=0/' "$S9H/sec/security"
{
	printf '<?xml version="1.0"?>\n<gameList>\n'
	for g in 'Old/Disc 1.cue' 'Old/Disc 2.cue' Other.sfc Cat/Sub Cat/y.sfc; do
		printf '  <game><path>./%s</path><name>N</name><hidden>true</hidden></game>\n' "$g"
	done
	echo '</gameList>'
} >"$S9H/share/roms/psx/gamelist.xml"
sf_run sf9ze "$S9H" \
	"${SF9_SYS%,A,w800},sSF9-allhid,X,w500,R,w150,A,w600,sSF9-allhid2,q" \
	X7FE_SEC_DIR="$S9H/sec" \
	X7FE_DRAWLOG=1 X7FE_FULLDIRTY=1
ck "SF9 fav: a system whose games Customization hides has no row here" \
   sf_drew SF9-allhid 'No systems with games'
ck "SF9 fav: and its entries are not offered to delete, one of a system that is gone is" \
   bash -c 'grep -qF "Not on the card" "$0" && grep -qF Lost.gba "$0" && ! grep -qE "psx|Other|Sub|y\.sfc" "$0"' "$OUT/SF9-allhid.draw"
ck "SF9 fav: that one deleted: the page, made anew, still has no row for the system" \
   sf_drew SF9-allhid2 'No systems with games'
ck "SF9 fav: ...and what the lists say about it stays" \
   sf_sec_is "$S9H" allow_sys=psx allow_game=psx/Cat/Sub \
	allow_hide_game=psx/Cat/y.sfc fav_game=psx/Other.sfc
# the line under the page is the one place that says what Y does, and a line
# too long for the screen drops its first hint: it fits in every language
sf_sec_tree "$S9F" mode=block 'fav_game=psx/Old/Disc 1.cue'
for l in $(cd "$REPO/assets/i18n" && ls ./*.tsv | sed 's|^\./||; s/\.tsv$//; /^strings$/d'); do
	t=L1
	[ "$l" = ar ] && t=R1
	printf 'language=%s\n' "$l" >"$S9F/share/system/x7-settings.cfg"
	sf_frun "sf9-$l" "w300,$t,w800,${SF9_DN}A,w800,${SF9_DN}A,w800,A,w800,sSF9-lang-$l,q"
	ck "SF9 fav: $l: the hint for Y is there" \
	   grep -qF 'x7fe: hints [Y FAVORITE] [X REMOVE] [B BACK] [A TOGGLE]' "$LOG/sf9-$l.err"
done
# the star itself, 13 pixels where the name began, the name after it; right
# to left on the other side
python3 -B - "$OUT" <<'PY' || fail=1
import re, sys
bad = 0
for name, at, tx, tw, what in (('fav', 26, 44, None, 'the star is before the name'),
                               ('lang-ar', 601, None, 596, 'right to left, the star is on the right')):
    d = open('%s/SF9-%s.ppm' % (sys.argv[1], name), 'rb').read()
    m = re.match(rb'P6\s+(\d+)\s+(\d+)\s+(\d+)\s', d)
    w, o = int(m.group(1)), m.end()
    px = lambda x, y: tuple(d[o + 3 * (w * y + x):o + 3 * (w * y + x) + 3])
    accent = px(565 if name == 'fav' else 75, 101)     # the switch that is on
    star = sum(px(x, y) == accent for y in range(93, 106) for x in range(at, at + 13))
    t = [l.split('\t') for l in open('%s/SF9-%s.draw' % (sys.argv[1], name), encoding='utf-8')]
    t = [(int(l[1]), int(l[3])) for l in t if l[0] == 'T' and l[-1].strip() == 'Old / Alpha Old']
    ok = (star > 30 and px(at + 6, 99) == accent and len(t) == 1 and
          (t[0][0] == tx if tx else t[0][0] + t[0][1] == tw))
    print('%s: SF9 fav: %s (%d px, the name %s)' % ('ok' if ok else 'FAIL', what, star, t))
    bad |= not ok
sys.exit(bad)
PY

# --------------------------------------------------------------- SF10
echo "== SF10: a delete cut short, and tracks two sheets name =="
SF_DEL="X,w100,${PSXD}D,D,D,A,w50,R,A,w800,q"
# another sheet's track, however that sheet writes its name, stays; and so
# does one the deleted game's own sheet writes with "./" or ".\"
T10=$SFR/dot
for v in 'B ./' 'B .\' 'A ./' 'A .\'; do
	who=${v%% *} pre=${v#* }
	a= b=
	[ "$who" = A ] && a=$pre || b=$pre
	sf_tree "$T10"
	sf_put "$T10" 'a.cue' "FILE \"${a}Shr.bin\" BINARY
"
	sf_put "$T10" 'b.cue' "FILE \"${b}Shr.bin\" BINARY
"
	sf_put "$T10" 'Shr.bin'
	sf_run sf10a "$T10" "w200,A,w1024,$SF_DEL"
	ck "SF10 $who names the track with '$pre': deleting A leaves B's track" \
	   test ! -e "$T10/share/roms/psx/a.cue" -a -e "$T10/share/roms/psx/Shr.bin"
done
# a game in a category whose track will not go: its sheet stays, so that
# it is still listed and can be deleted again
C10=$SFR/stuck
sf_tree "$C10"
sf_put "$C10" 'Cat/a.cue' 'FILE "sub/a.bin" BINARY
'
sf_put "$C10" 'Cat/sub/a.bin'
sf_put "$C10" 'Cat/z.sfc'
chmod a-w "$C10/share/roms/psx/Cat/sub"
sf_run sf10c "$C10" "w200,A,w1024,A,w1024,$SF_DEL"
ck "SF10 a category game whose track will not go: its sheet stays" \
   test -e "$C10/share/roms/psx/Cat/a.cue" -a -e "$C10/share/roms/psx/Cat/sub/a.bin"
chmod u+w "$C10/share/roms/psx/Cat/sub"
sf_run sf10d "$C10" "w200,A,w1024,A,w1024,$SF_DEL"
ck "SF10 and a second delete finishes" \
   test ! -e "$C10/share/roms/psx/Cat/a.cue" -a ! -e "$C10/share/roms/psx/Cat/sub/a.bin"
# a playlist in a category, its discs a folder each: the folder a disc left
# stays while another disc will not go, or no later delete could look in it
M10=$SFR/discs
sf_tree "$M10"
sf_put "$M10" 'Cat/pl.m3u' 'CD1/d1.chd
CD2/d2.chd
'
sf_put "$M10" 'Cat/CD1/d1.chd'
sf_put "$M10" 'Cat/CD2/d2.chd'
sf_put "$M10" 'Cat/z.sfc'
chmod a-w "$M10/share/roms/psx/Cat/CD2"
sf_run sf10g "$M10" "w200,A,w1024,A,w1024,$SF_DEL"
ck "SF10 a disc will not go: the playlist and the emptied disc folder stay" \
   test -e "$M10/share/roms/psx/Cat/pl.m3u" -a \
	-d "$M10/share/roms/psx/Cat/CD1"
chmod u+w "$M10/share/roms/psx/Cat/CD2"
sf_run sf10h "$M10" "w200,A,w1024,A,w1024,$SF_DEL"
ck "SF10 and a second delete takes the playlist and both discs" \
   test ! -e "$M10/share/roms/psx/Cat/pl.m3u" -a \
	! -e "$M10/share/roms/psx/Cat/CD1" -a ! -e "$M10/share/roms/psx/Cat/CD2"
# a playlist's folder: the sheets go after every other file, below it too,
# or a track left without its sheet makes a second game of the folder
P10=$SFR/pl
sf_tree "$P10"
sf_put "$P10" 'Game/Game.m3u' 'discs/d1.cue
d2.cue
'
sf_put "$P10" 'Game/discs/d1.cue' 'FILE "d1.bin" BINARY
'
sf_put "$P10" 'Game/discs/d1.bin'
sf_put "$P10" 'Game/d2.cue' 'FILE "lock/d2.bin" BINARY
'
sf_put "$P10" 'Game/lock/d2.bin'
sf_put "$P10" 'z.sfc'
G10=$P10/share/roms/psx/Game
chmod a-w "$G10/lock"
sf_run sf10e "$P10" "w200,A,w1024,$SF_DEL"
ck "SF10 a playlist folder cut short: every sheet is still there" \
   test -e "$G10/Game.m3u" -a -e "$G10/d2.cue" -a -e "$G10/discs/d1.cue"
chmod u+w "$G10/lock"
sf_run sf10f "$P10" "w200,A,w1024,$SF_DEL"
ck "SF10 and a second delete takes the folder" test ! -e "$G10"

# --------------------------------------------------------------- SF4
echo "== SF4: keys =="
# the game at the top level keeps the key it had (its file name), a game in
# Cat has its path: the same file name at two depths gives two keys
ck "SF4 a top-level game's setting line is its file name" \
   grep -q "^psx${G_TAB}Beta.sfc${G_TAB}" "$G/share/system/frontend-games.cfg"
ck "SF4 the same file name in Cat is another game (its own line)" \
   grep -q "^psx${G_TAB}Cat/Beta.sfc${G_TAB}" "$G/share/system/frontend-games.cfg"

if [ -n "${SF_ALONE:-}" ]; then
	[ "$fail" = 0 ] && echo "== result: PASS ==" || echo "== result: FAIL =="
	exit "$fail"
fi

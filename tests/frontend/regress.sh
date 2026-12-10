#!/bin/bash
# build3 - the scenario harness: an ASan/UBSan build, a fake X7DATA
# tree, the five scripted runs (A..E) over it, then the filesystem and
# pixel checks. Everything it makes lives under the work directory
# (common.sh / tests/run.sh clean it).
set -u
PGDIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
. "$PGDIR/common.sh"
SOT=$PG
SHOTS_WIN=$SHOTS_WIN/regress
KBDSHOTS_WIN=$FE/png/regress-kbd
R=$FE/soroot
OUT=$FE/soshots
LOG=$FE/b3logs
fail=0
mkdir -p "$LOG"

# the binary: pages.sh builds it and runs this script with it; run alone
# (bash regress.sh), the script builds it itself (the work directory, and
# with it the binary, is cleaned by common.sh's trap or by tests/run.sh)
own_bin=0
if [ ! -x "$BIN" ]; then
	build_asan
	own_bin=1
	[ -x "$BIN" ] || { echo "== result: FAIL =="; exit 1; }
fi

ck() {	# ck <msg> <command...>: run it, report ok/FAIL
	local m=$1
	shift
	if "$@" >/dev/null 2>&1; then
		echo "ok: $m"
	else
		echo "FAIL: $m"
		fail=1
	fi
}

echo "== fake tree =="
rm -rf "$R" "$OUT"
mkdir -p "$R/share/roms/snes/media/x7" "$R/share/roms/psx/Chrono Cross" \
	 "$R/share/roms/psx/media/x7" "$R/share/roms/fbneo" \
	 "$R/share/saves" "$R/share/system" "$R/run" \
	 "$R/usr/share/x7game/frontend/models" "$OUT"
cp "$REPO/br2-external/board/r36sx/overlay/usr/share/x7game/systems.txt" \
   "$R/usr/share/x7game/systems.txt"
python3 -B "$REPO/tools/frontend/mkmodels.py" "$REPO/assets/models" \
	"$R/usr/share/x7game/frontend/models" >"$LOG/mkmodels.log" 2>&1 \
	&& echo "ok: models packed" \
	|| { echo "FAIL: mkmodels"; cat "$LOG/mkmodels.log"; fail=1; }

# the games, placed before the first run (the tree is only rebuilt here)
printf 'mario' >"$R/share/roms/snes/mario.smc"
printf 'sonic' >"$R/share/roms/snes/sonic.smc"
printf 'zelda' >"$R/share/roms/snes/zelda.smc"
printf 'cue'   >"$R/share/roms/psx/Chrono Cross/game.cue"
# arcade sets the cores run: a name no core knows is "not supported"
# and never starts
printf 'zip1'  >"$R/share/roms/fbneo/mslug.zip"
printf 'zip2'  >"$R/share/roms/fbneo/sf2ce.zip"
printf 'save'  >"$R/share/saves/keepme.srm"

# the snes gamelist: a comment that must survive every write, Mario and
# Sonic; zelda is not in it (its name stays the file name)
cat >"$R/share/roms/snes/gamelist.xml" <<'EOF'
<?xml version="1.0"?>
<gameList>
  <!-- keep me -->
  <game>
    <path>./mario.smc</path>
    <name>Mario</name>
  </game>
  <game>
    <path>./sonic.smc</path>
    <name>Sonic</name>
  </game>
</gameList>
EOF

# the choices file: a comment line that must survive every write
printf '# frontend choices\n' >"$R/share/system/frontend-games.cfg"

# 8x8 labels: "X7L1" + u16 LE width/height + the pixels (red)
python3 - "$R" <<'EOF'
import struct, sys
root = sys.argv[1]
px = struct.pack("<H", 0xF800) * 64
def label(p):
    open(p, "wb").write(b"X7L1" + struct.pack("<HH", 8, 8) + px)
label(root + "/share/roms/snes/media/x7/mario.smc.x7l")
label(root + "/share/roms/snes/media/x7/sonic.smc.x7l")
label(root + "/share/roms/psx/media/x7/Chrono Cross.x7l")
EOF
ck "label files written" test -s "$R/share/roms/snes/media/x7/mario.smc.x7l"
ck "no X7DATA dirty flag" test ! -e "$R/run/x7-data.dirty"

# one scripted process over the tree; its stdout/stderr land in the log
run() {	# run <log> <tokens>
	local log=$1 rc
	X7FE_ROOT="$R" X7FE_OUT="$OUT" ASAN_OPTIONS=detect_leaks=0 \
	    X7FE_SCRIPT="$2" $BIN \
	    >"$LOG/$log.out" 2>"$LOG/$log.err"
	rc=$?
	echo "-- run $log: exit $rc"
	if [ "$rc" -ne 0 ]; then
		echo "FAIL: run $log exited $rc"
		fail=1
	fi
	if grep -qE 'AddressSanitizer|UndefinedBehaviorSanitizer|runtime error' \
	    "$LOG/$log.err"; then
		echo "FAIL: sanitizer report in run $log:"
		grep -nE 'AddressSanitizer|UndefinedBehaviorSanitizer|runtime error' \
		     "$LOG/$log.err" | head -5
		fail=1
	fi
}

echo "== run A: search, the keyboard, the results, open the psx page =="
# the w50 before an s<name> token: a static page draws a frame about
# every 48 ms of virtual time (33 ms pacing, 16 ms per iteration) while
# the tokens run every iteration, so a snapshot right after a key would
# catch the frame drawn BEFORE the key acted; w50 lets one frame up
# the keyboard is QWERTY now: "chrono" is typed with D-pad moves from the
# first key (1): c = Down x3 (Shift), Right x3; h = Up (f), Right x2;
# r = Up (y), Left x2; o = Right x5; n = Down x2 (-), Left x2; o = Up x2
# (u), Right x2. The padding wait keeps the time to the next snapshot
# what it was with the old layout's shorter sequence
run a 'w200,sa01-home,ST,D,D,D,R,R,R,A,U,R,R,A,U,L,L,A,R,R,R,R,R,A,D,D,L,L,A,U,U,R,R,A,w50,sa02-search-kbd,ST,w50,sa03-results,A,w1024,sb02-psx-page'

echo "== run B: the empty search, the home panel, the rename =="
# the rename: Y types a space after "Chrono Cross" (Shift lights by
# itself), then "Deluxe": d = Down x2 (a), Right x2 (Shift gives the
# capital); e = Up; l = Down (d), Right x6; u = Up (o), Left x2;
# x = Down x2 (n), Left x4; e = Up x2
run b 'ST,w50,sb03-search-empty,B,X,w50,sb04-panel,B,R,A,w900,X,D,A,Y,D,D,R,R,A,U,A,D,R,R,R,R,R,R,A,U,L,L,A,D,D,L,L,L,L,A,U,U,A,ST,w600'

# run A opened the all-games search with no list read yet: the loading
# frame went up first, the same picture as the boot frame
ck "the loading frame was shown before the lists were read" \
   cmp "$OUT/loading.ppm" "$OUT/boot.ppm"

# run B: the rename wrote a new psx gamelist with the new name (the
# checks run before run C, whose delete takes the entry again)
echo "== filesystem checks after run B =="
ck "psx gamelist created by the rename" \
   test -s "$R/share/roms/psx/gamelist.xml"
ck "the new psx entry points at the folder" \
   grep -q '<path>./Chrono Cross</path>' "$R/share/roms/psx/gamelist.xml"
ck "the new psx entry carries the new name" \
   grep -q '<name>Chrono Cross Deluxe</name>' "$R/share/roms/psx/gamelist.xml"

echo "== run H: the keyboard on the Search page (shots for the report) =="
# Search from Home, type "e" (D = q, R R = e), then Shift one key (X),
# Caps Lock (X), off + one key again (X X) and Up to the digit row
# (shifted symbols), off again (X X), down to the bottom row (Down x4 is
# "!") and Right x4 to Done, then START to the results
run h 'w200,ST,w50,sh01-search-empty,D,R,R,A,w50,sh02-search-results,X,w50,sh03-shift-one,X,w50,sh04-caps-lock,X,X,U,w50,sh05-shifted-numbers,X,X,D,D,D,D,R,R,R,R,w50,sh06-done-focus,ST,w50,sh07-results-focus,q'

echo "== run I: the keyboard on the Rename page (shots for the report) =="
# the psx page, X, A = Rename; the name ends in a letter, Shift is off;
# Y types a space and Shift lights by itself; SE cancels
run i 'w200,R,A,w1200,X,w50,D,A,w50,si01-rename-open,Y,w50,si02-rename-auto,SE,w300,q'
ck "run I: the Rename page did not change the name" \
   grep -q '<name>Chrono Cross Deluxe</name>' "$R/share/roms/psx/gamelist.xml"

echo "== run C: delete the psx game (its folder goes with it) =="
run c 'R,A,w800,X,D,D,D,A,w50,sc01-panel2,D,A,w400,sc03-home'

# run C: the delete took the game's folder, its label and its gamelist
# entry; the psx folder itself stays (the gamelist is rewritten without
# the entry), and the save is not the game's, it stays
echo "== filesystem checks after run C =="
ck "the Chrono Cross folder is gone" \
   test ! -e "$R/share/roms/psx/Chrono Cross"
ck "the psx label is gone" \
   test ! -e "$R/share/roms/psx/media/x7/Chrono Cross.x7l"
ck "the psx gamelist lost its entry" \
   bash -c 'test -s "$0" && ! grep -q "Chrono Cross" "$0"' \
   "$R/share/roms/psx/gamelist.xml"
ck "the save survived the delete" test -s "$R/share/saves/keepme.srm"
ck "the snes games are untouched" \
   test -s "$R/share/roms/snes/mario.smc" -a -s "$R/share/roms/snes/sonic.smc"

echo "== run D: delete Sonic from the snes list =="
run d 'A,w800,R,X,D,D,D,D,A,w50,sd06-deleted,D,A,w400,sd07-game,B,w1000,sd08-home,X,B'

echo "== run E: the emulator choices on fbneo, then the launch =="
# Home wraps now: with two systems left (snes, fbneo) one R reaches fbneo;
# the old second R stopped at the last system, now it would go round to snes
run e 'R,X,w50,se01-panel-home,R,R,w50,se02-emu-cycled,B,A,w1200,X,w50,se03-panel-game,R,R,w50,se04-emu-own,B,A,w3500,w2700'

echo "== run F: B on a whitespace-only query deletes, then closes (N7) =="
# the tree by now: snes (mario, zelda) and fbneo (two zips); the search
# opens from Home, Y types a space, the first B must delete the space
# and keep the page, the second B closes it back to Home
run f 'ST,w50,sf01-open,Y,w50,sf02-space,B,w50,sf03-after-b,B,w50,sf04-after-bb'

echo "== run G: a rename on a gamelist too big to edit =="
R2=$FE/soroot-big
mkdir -p "$R2/share/roms/psx" "$R2/share/system" "$R2/run" \
	 "$R2/usr/share/x7game/frontend"
cp "$R/usr/share/x7game/systems.txt" "$R2/usr/share/x7game/"
cp -r "$R/usr/share/x7game/frontend/models" "$R2/usr/share/x7game/frontend/"
printf 'x' >"$R2/share/roms/psx/a.chd"
python3 - "$R2/share/roms/psx/gamelist.xml" <<'EOF'
import sys
open(sys.argv[1], "w").write(
    "<gameList>\n" + "<game></game>\n" * 65537 + "</gameList>\n")
EOF
cp "$R2/share/roms/psx/gamelist.xml" "$LOG/big.xml"
RMAIN=$R
R=$R2
run g 'w200,A,w1200,X,w50,D,A,Y,ST,w100,sg01-too-big,A,w100,sg02-still-there'
R=$RMAIN
ck "the too-big gamelist was not touched" \
   cmp "$R2/share/roms/psx/gamelist.xml" "$LOG/big.xml"
ck "the Rename page stayed up" test -s "$OUT/g02-still-there.ppm"
rm -rf "$R2"

# run D: only Sonic went; Mario and his label stay, the gamelist keeps
# the comment and the Mario entry, the Sonic entry is gone
echo "== filesystem checks after run D =="
ck "sonic.smc is gone" test ! -e "$R/share/roms/snes/sonic.smc"
ck "the sonic label is gone" \
   test ! -e "$R/share/roms/snes/media/x7/sonic.smc.x7l"
ck "the mario label remains" \
   test -s "$R/share/roms/snes/media/x7/mario.smc.x7l"
ck "the gamelist keeps the comment" \
   grep -q '<!-- keep me -->' "$R/share/roms/snes/gamelist.xml"
ck "the gamelist keeps the Mario entry" \
   grep -q '<name>Mario</name>' "$R/share/roms/snes/gamelist.xml"
ck "the gamelist has no Sonic entry" \
   bash -c '! grep -q Sonic "$0"' "$R/share/roms/snes/gamelist.xml"
ck "the mario entry remains" \
   grep -q '<path>./mario.smc</path>' "$R/share/roms/snes/gamelist.xml"

# run E: the launch line and the two choices the cycles saved
echo "== filesystem checks after run E =="
ck "the launch used the game's own emulator" \
   grep -qF "launching $R/share/roms/fbneo/mslug.zip on fbalpha2012_cps2" \
   "$LOG/e.err"
ck "the choices file kept its comment" \
   grep -q '^# frontend choices$' "$R/share/system/frontend-games.cfg"
ck "the system default line is the last cycled emulator" \
   grep -qP '^fbneo\t\*\temulator\tfbalpha2012_neogeo$' \
   "$R/share/system/frontend-games.cfg"
ck "the game's own line is cps2" \
   grep -qP '^fbneo\tmslug\.zip\temulator\tfbalpha2012_cps2$' \
   "$R/share/system/frontend-games.cfg"
ck "the state file remembers the launch" \
   grep -q '^system=fbneo$' "$R/share/system/frontend.state"

# run A typed a query over the tree: every search line it printed must
# keep no more rows than there are matches, and never more than the
# result rows hold (S4/N8: the ranked insert mirrors the old count)
echo "== search ranking checks (S4/N8) =="
ns=0
while IFS= read -r line; do
	ns=$((ns + 1))
	m=$(printf '%s' "$line" | grep -oP '^\d+')
	k=$(printf '%s' "$line" | grep -oP '\d+(?= rows kept)')
	echo "-- search line $ns: $line"
	ck "search $ns: the rows kept ($k) never exceed the matches ($m)" \
	   test "$k" -le "$m"
	ck "search $ns: the rows kept ($k) stay within the result rows" \
	   test "$k" -le 500
done < <(grep -oP '\d+ matches, \d+ rows kept' "$LOG/a.err" || true)
if [ "$ns" -eq 0 ]; then
	echo "FAIL: run A printed no search line"
	fail=1
fi

echo "== pixel checks =="
python3 "$SOT/pxcheck.py" "$OUT" \
	a01-home a02-search-kbd a03-results b02-psx-page b03-search-empty \
	b04-panel c01-panel2 c03-home d06-deleted d07-game d08-home \
	e01-panel-home e02-emu-cycled e03-panel-game e04-emu-own \
	f01-open f02-space f03-after-b f04-after-bb boot \
	h01-search-empty h02-search-results h03-shift-one h04-caps-lock \
	h05-shifted-numbers h06-done-focus h07-results-focus \
	i01-rename-open i02-rename-auto \
	|| fail=1

# the snapshots as PNGs for the report; a convenience, it skips itself
# without Pillow (and a failure here does not fail the run)
if png_available; then
	mkdir -p "$SHOTS_WIN"
	python3 - "$OUT" "$SHOTS_WIN" "$KBDSHOTS_WIN" <<'EOF'
import os, sys
from PIL import Image
src, dst, kdst = sys.argv[1], sys.argv[2], sys.argv[3]
os.makedirs(kdst, exist_ok=True)
for n in ("h01-search-empty", "h02-search-results", "h03-shift-one",
          "h04-caps-lock", "h05-shifted-numbers", "h06-done-focus",
          "h07-results-focus", "i01-rename-open", "i02-rename-auto",
          "a02-search-kbd", "a03-results", "f01-open", "g01-too-big"):
    Image.open(src + "/" + n + ".ppm").save(kdst + "/" + n + ".png")
for n in ("a01-home", "a02-search-kbd", "a03-results", "b02-psx-page",
          "b03-search-empty", "b04-panel", "c01-panel2", "c03-home",
          "d06-deleted", "d07-game", "d08-home", "e01-panel-home",
          "e02-emu-cycled", "e03-panel-game", "e04-emu-own",
          "f01-open", "f02-space", "f03-after-b", "f04-after-bb",
          "boot", "loading", "g01-too-big", "g02-still-there"):
    Image.open(src + "/" + n + ".ppm").save(dst + "/" + n + ".png")
# the launch build captures the black frame itself (main.c script_snapshot)
if os.path.exists(src + "/black.ppm"):
    Image.open(src + "/black.ppm").save(dst + "/black.png")
    print("png: black frame included")
print("png: written")
EOF
else
	echo "SKIP: PNG conversion (no Pillow)"
fi

echo "== diagnostics =="
echo "-- cfg (cat -A):"
cat -A "$R/share/system/frontend-games.cfg"
python3 - "$OUT" <<'EOF'
import sys
from collections import Counter

def load(name):
    with open(sys.argv[1] + "/" + name + ".ppm", "rb") as f:
        data = f.read()
    return data.split(b"\n", 3)[3]

def dark(px, t=100):
    return sum(1 for i in range(0, len(px), 3)
               if px[i] < t and px[i + 1] < t and px[i + 2] < t)

def diff(a, b):
    return sum(1 for i in range(0, len(a), 3) if a[i:i + 3] != b[i:i + 3])

a01 = load("a01-home")
e03 = load("e03-panel-game")
e04 = load("e04-emu-own")
print("dark(a01) =", dark(a01))
print("diff(e03,e04) =", diff(e03, e04))

def region(px, x0, y0, x1, y1):
    w = 640
    return b"".join(px[(y * w + x0) * 3:(y * w + x1) * 3]
                    for y in range(y0, y1))

r3 = region(e03, 100, 244, 540, 274)
r4 = region(e04, 100, 244, 540, 274)
print("emu-row region diff(e03,e04) =", diff(r3, r4))
print("emu-row region dark: e03 =", dark(r3), "e04 =", dark(r4))
c = Counter(a01[i:i + 3] for i in range(0, len(a01), 3))
print("a01 top colors:", c.most_common(8))
EOF

echo "== per-run stderr (the launch line and the frame reports) =="
for l in a b c d e f g; do
	echo "-- $l.err:"
	cat "$LOG/$l.err"
done

echo "== result: $([ "$fail" -eq 0 ] && echo PASS || echo FAIL) =="
exit "$fail"


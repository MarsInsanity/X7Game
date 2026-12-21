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

# one scripted process over the tree $R (common.sh's run); its
# stdout/stderr land in the log
rrun() {	# rrun <log> <tokens>
	run "$1" "$R" "$2"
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
rrun a 'w200,sa01-home,ST,D,D,D,R,R,R,A,U,R,R,A,U,L,L,A,R,R,R,R,R,A,D,D,L,L,A,U,U,R,R,A,w50,sa02-search-kbd,ST,w50,sa03-results,A,w1024,sb02-psx-page'

echo "== run B: the empty search, the home panel, the rename =="
# the rename: Y types a space after "Chrono Cross" (Shift lights by
# itself), then "Deluxe": d = Down x2 (a), Right x2 (Shift gives the
# capital); e = Up; l = Down (d), Right x6; u = Up (o), Left x2;
# x = Down x2 (n), Left x4; e = Up x2
rrun b "ST,w50,sb03-search-empty,B,X,w50,sb04-panel,B,R,A,w900,X,${PSXD}D,A,Y,D,D,R,R,A,U,A,D,R,R,R,R,R,R,A,U,L,L,A,D,D,L,L,L,L,A,U,U,A,ST,w600"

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

echo "== run O: a scan that runs out of memory is said, not silent =="
# the scan of psx fails (the test build's hook): the system would vanish
# from Home without a word - the log line and the toast say why
run o "$R" 'w500,q' X7FE_SCAN_OOM=psx
ck "the scan failure is logged" \
   grep -q 'x7fe: games: psx: out of memory' "$LOG/o.err"
ck "a toast says the system is too big to list" \
   grep -q 'x7fe: toast Too many games to list in PlayStation' "$LOG/o.err"
ck "the system counted as empty, as the failure leaves it" \
   grep -q ' psx=0' "$LOG/o.err"

echo "== run H: the keyboard on the Search page (shots for the report) =="
# Search from Home, type "e" (D = q, R R = e), then Shift one key (X),
# Caps Lock (X), off + one key again (X X) and Up to the digit row
# (shifted symbols), off again (X X), down to the bottom row (Down x4 is
# "!") and Right x4 to Done, then START to the results
rrun h 'w200,ST,w50,sh01-search-empty,D,R,R,A,w50,sh02-search-results,X,w50,sh03-shift-one,X,w50,sh04-caps-lock,X,X,U,w50,sh05-shifted-numbers,X,X,D,D,D,D,R,R,R,R,w50,sh06-done-focus,ST,w50,sh07-results-focus,q'

echo "== run I: the keyboard on the Rename page (shots for the report) =="
# the psx page, X, D = Rename (after the Emulator row, $PSXD); the name
# ends in a letter, Shift is off;
# Y types a space and Shift lights by itself; SE cancels
rrun i "w200,R,A,w1200,X,w50,${PSXD}D,A,w50,si01-rename-open,Y,w50,si02-rename-auto,SE,w300,q"
ck "run I: the Rename page did not change the name" \
   grep -q '<name>Chrono Cross Deluxe</name>' "$R/share/roms/psx/gamelist.xml"

echo "== run C: delete the psx game (its folder goes with it) =="
rrun c "R,A,w800,X,${PSXD}D,D,D,A,w50,sc01-panel2,R,A,w400,sc03-home"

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
rrun d 'A,w800,R,X,D,D,D,D,A,w50,sd06-deleted,R,A,w400,sd07-game,B,w1000,sd08-home,X,B'

echo "== run E: the emulator choices on fbneo, then the launch =="
# Home wraps now: with two systems left (snes, fbneo) one R reaches fbneo;
# the old second R stopped at the last system, now it would go round to snes
rrun e 'R,X,w50,se01-panel-home,R,R,w50,se02-emu-cycled,B,A,w1200,X,w50,se03-panel-game,R,R,w50,se04-emu-own,B,A,w3500,w2700'

echo "== run F: B on a whitespace-only query deletes, then closes (N7) =="
# the tree by now: snes (mario, zelda) and fbneo (two zips); the search
# opens from Home, Y types a space, the first B must delete the space
# and keep the page, the second B closes it back to Home
rrun f 'ST,w50,sf01-open,Y,w50,sf02-space,B,w50,sf03-after-b,B,w50,sf04-after-bb'

echo "== run U: X on the RetroArch-reset confirmation closes it, as B =="
# the Apps tab, X opens the options, D, D (past App Info) to "Reset
# RetroArch settings", A opens the confirmation: X on it goes back to
# the options (the way
# options.c's delete confirm answers X), A opens it again, Left to the
# Reset button, A resets (headless logs the command and the toast), and
# the panel closes with it
mkdir -p "$R/usr/share/x7game/apps"
cp "$REPO/br2-external/board/r36sx/overlay/usr/share/x7game/apps/retroarch.app" \
   "$R/usr/share/x7game/apps/"
rrun u 'R1,w400,X,w300,D,D,w200,A,w400,su01-confirm,X,w300,su02-options,A,w400,R,w200,A,w600,su03-grid,q'
ck "the reset command was run" \
   grep -qF 'x7fe: reset command: ' "$LOG/u.err"
ck "the reset said it worked (a toast)" \
   grep -qF 'x7fe: toast RetroArch settings reset' "$LOG/u.err"

# run U: the confirm went back to the options with X and the panel
# went with the reset (the diffs pin both transitions to the shots)
python3 - "$OUT" <<'EOF' || fail=1
import sys

def load(name):
    with open(sys.argv[1] + "/" + name + ".ppm", "rb") as f:
        return f.read().split(b"\n", 3)[3]

def diff(a, b):
    return sum(1 for i in range(0, len(a), 3) if a[i:i + 3] != b[i:i + 3])

u01 = load("u01-confirm")
u02 = load("u02-options")
u03 = load("u03-grid")
d12 = diff(u01, u02)
d23 = diff(u02, u03)
print("run U: diff(confirm,options) =", d12, " diff(options,grid) =", d23)
if d12 < 20000:
    print("FAIL: X on the confirm did not close it back to the options")
    sys.exit(1)
if d23 < 20000:
    print("FAIL: the options panel did not close with the reset")
    sys.exit(1)
print("ok: run U: the confirm closed as B, the panel closed with the reset")
EOF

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
rrun g "w200,A,w1200,X,w50,${PSXD}D,A,Y,ST,w100,sg01-too-big,A,w100,sg02-still-there"
R=$RMAIN
ck "the too-big gamelist was not touched" \
   cmp "$R2/share/roms/psx/gamelist.xml" "$LOG/big.xml"
ck "the Rename page stayed up" test -s "$OUT/g02-still-there.ppm"
rm -rf "$R2"

echo "== runs J..Q: a delete goes as far as the game's own files (H1) =="
# a tree with only psx, so the one game is at the top of its page; the
# Game page's Delete is row 3 after the Emulator row ($PSXD: psx has two
# emulators)
mini_tree() {	# mini_tree <root>: systems, models, the folders a run needs
	rm -rf "$1"
	mkdir -p "$1/share/roms/psx" "$1/share/system" "$1/run" \
		 "$1/usr/share/x7game/frontend"
	cp "$R/usr/share/x7game/systems.txt" "$1/usr/share/x7game/"
	cp -r "$R/usr/share/x7game/frontend/models" \
	      "$1/usr/share/x7game/frontend/"
}
del_run() {	# del_run <tag> <root>: Home > psx > the game > Delete > yes
	run "$1" "$2" "A,w800,X,w100,${PSXD}D,D,D,A,w50,R,A,w500"
}
# the same for a game in a folder that only sorts games (the page's one entry
# is that folder: A opens it, <moves> goes to the game)
del_in_run() {	# del_in_run <tag> <root> <moves>
	run "$1" "$2" "A,w800,A,w1024,$3X,w100,${PSXD}D,D,D,A,w50,R,A,w500"
}

J=$FE/soroot-multi
mini_tree "$J"
mkdir -p "$J/share/roms/psx/Multi" "$J/share/roms/psx/media/x7"
printf 'rom a' >"$J/share/roms/psx/Multi/a.chd"
printf 'rom b' >"$J/share/roms/psx/Multi/b.chd"
# the deleted game's name and picture: both must go with it (M4)
cat >"$J/share/roms/psx/gamelist.xml" <<'EOF'
<?xml version="1.0"?>
<gameList>
  <game><path>./Multi/a.chd</path><name>Ghost</name></game>
  <game><path>./Multi/b.chd</path><name>Other</name></game>
</gameList>
EOF
mkdir -p "$J/share/roms/psx/media/x7/Multi"
python3 - "$J" <<'PY'
import struct, sys
px = struct.pack("<H", 0xF800) * 64
for n in ("a.chd", "b.chd"):
    open(sys.argv[1] + "/share/roms/psx/media/x7/Multi/" + n + ".x7l",
         "wb").write(b"X7L1" + struct.pack("<HH", 8, 8) + px)
PY
# a folder of two games is a category now: it lists both (the game list
# page shows the folder, A opens it); before, it was one game that started
# the first file, and the delete took only that file
del_in_run j "$J" ''
ck "a folder with two games: the game that was selected went" \
   test ! -e "$J/share/roms/psx/Multi/a.chd"
ck "a folder with two games: the other game stayed" \
   test -s "$J/share/roms/psx/Multi/b.chd"
ck "a folder with two games: the folder stayed" \
   test -d "$J/share/roms/psx/Multi"
ck "a delete removed the deleted game's name" \
   bash -c '! grep -q "Ghost" "$0"' \
   "$J/share/roms/psx/gamelist.xml"
ck "a delete kept the other game's name" \
   grep -q '<name>Other</name>' "$J/share/roms/psx/gamelist.xml"
ck "a delete dropped the deleted game's picture, not the other's" \
   test ! -e "$J/share/roms/psx/media/x7/Multi/a.chd.x7l" -a \
	-s "$J/share/roms/psx/media/x7/Multi/b.chd.x7l"

K=$FE/soroot-solo
mini_tree "$K"
mkdir -p "$K/share/roms/psx/Solo"
printf 'rom' >"$K/share/roms/psx/Solo/game.iso"
del_run k "$K"
ck "a folder with one game went whole" \
   test ! -e "$K/share/roms/psx/Solo"

L=$FE/soroot-cd
mini_tree "$L"
mkdir -p "$L/share/roms/psx/Cd"
printf 'FILE "track1.bin" BINARY\n  TRACK 01 MODE2/2352\nFILE "track2.bin" BINARY\n  TRACK 02 AUDIO\n' \
	>"$L/share/roms/psx/Cd/game.cue"
printf 'bin1' >"$L/share/roms/psx/Cd/track1.bin"
printf 'bin2' >"$L/share/roms/psx/Cd/track2.bin"
del_run l "$L"
ck "a one-game CD folder went whole, its sheet with it" \
   test ! -e "$L/share/roms/psx/Cd/game.cue"
ck "the CD folder's tracks went with it" \
   test ! -e "$L/share/roms/psx/Cd/track1.bin" -a \
	   ! -e "$L/share/roms/psx/Cd/track2.bin"
ck "the CD folder itself went" test ! -e "$L/share/roms/psx/Cd"

# M3(a): every file the .m3u names is that game's, whatever its extension
M=$FE/soroot-m3u
mini_tree "$M"
mkdir -p "$M/share/roms/psx/M3u"
printf 'Game (Disc 1).chd\nGame (Disc 2).chd\n' \
	>"$M/share/roms/psx/M3u/Game.m3u"
printf 'disc 1' >"$M/share/roms/psx/M3u/Game (Disc 1).chd"
printf 'disc 2' >"$M/share/roms/psx/M3u/Game (Disc 2).chd"
del_run m "$M"
ck "an .m3u game took the .chd discs it names whole" \
   test ! -e "$M/share/roms/psx/M3u"

# M3(b): a sub-folder is another game unless the .m3u names a file in it:
# the folder lists a and More (More holds one game, so it is a game: the
# games sort by name); the cursor starts on a
N=$FE/soroot-sub
mini_tree "$N"
mkdir -p "$N/share/roms/psx/Sub/More"
printf 'rom a' >"$N/share/roms/psx/Sub/a.gba"
printf 'rom b' >"$N/share/roms/psx/Sub/More/b.gba"
del_in_run n "$N" ''
ck "a folder with a game in a sub-folder: the game it started went" \
   test ! -e "$N/share/roms/psx/Sub/a.gba"
ck "a folder with a game in a sub-folder: the sub-folder stayed" \
   test -s "$N/share/roms/psx/Sub/More/b.gba"

# M3(c): a loose .bin is a game of its own unless a sheet names it: the
# folder lists cart and game (by name); the cursor goes to game (R)
P=$FE/soroot-bin
mini_tree "$P"
mkdir -p "$P/share/roms/psx/Bin"
printf 'FILE "track.bin" BINARY\n  TRACK 01 MODE2/2352\n' \
	>"$P/share/roms/psx/Bin/game.cue"
printf 'bin' >"$P/share/roms/psx/Bin/track.bin"
printf 'cart' >"$P/share/roms/psx/Bin/cart.bin"
del_in_run p "$P" 'R,'
ck "a sheet and its track went, the loose .bin stayed a game" \
   test ! -e "$P/share/roms/psx/Bin/game.cue" -a \
	  ! -e "$P/share/roms/psx/Bin/track.bin" -a \
	  -s "$P/share/roms/psx/Bin/cart.bin"

# L2: a sub-folder no file starts from is not a game: the one game's
# folder goes whole, its art with it
Q=$FE/soroot-art
mini_tree "$Q"
mkdir -p "$Q/share/roms/psx/Zelda/art"
printf 'rom' >"$Q/share/roms/psx/Zelda/game.smc"
printf 'pic' >"$Q/share/roms/psx/Zelda/art/box.png"
del_run q "$Q"
ck "a folder with a game and an art sub-folder went whole" \
   test ! -e "$Q/share/roms/psx/Zelda"
rm -rf "$J" "$K" "$L" "$M" "$N" "$P" "$Q"

echo "== run T: a game list out of memory is said once (L5) =="
# the count at start is fine; the list the system opens with is not: the
# system shows empty, and the toast says why once, not on every frame
T=$FE/soroot-listoom
mini_tree "$T"
printf 'rom' >"$T/share/roms/psx/a.chd"
run t "$T" 'w600,A,w300,q' X7FE_LIST_OOM=psx
ck "the empty list is logged" \
   grep -q 'x7fe: games: psx: out of memory, its list is empty' "$LOG/t.err"
ck "the empty list is said once, not every frame" \
   test "$(grep -c 'x7fe: toast Too many games to list in PlayStation' \
	  "$LOG/t.err")" -eq 1

echo "== run V: a first-time scan draws a loading frame (M3) =="
rm -f "$OUT/loading-game.ppm"
run v "$T" 'w600,A,w300,q'
ck "the loading frame went up before the list was read" \
   cmp "$OUT/loading-game.ppm" "$OUT/boot.ppm"
rm -rf "$T"

echo "== run W: a box left by a crashed frontend is ended at start-up (R2 M3) =="
# The frontend died while an app or a port ran: x7-sandbox (the box) is
# still there, holds the screen, and x7-launch refuses every start. The
# fake /proc says which processes are what (X7FE_PROC); a real process
# stands in for the box, in a session of its own with the app under it -
# what x7-sandbox makes of itself. A zombie is not running (bash reaps its
# own children, a process the frontend killed is nobody's yet).
box_running() {	# box_running <pid>: that process still runs (a zombie is not)
	local st
	kill -0 "$1" 2>/dev/null || return 1
	st=$(ps -o stat= -p "$1" 2>/dev/null | cut -c1)
	[ -n "$st" ] && [ "$st" != Z ]
}
box_gone() { ! box_running "$1"; }
box_group_running() {	# box_group_running <pgid>: something of it still runs
	local p
	kill -0 -- "-$1" 2>/dev/null || return 1
	for p in $(ps -o pid= -g "$1" 2>/dev/null); do
		box_running "$p" && return 0
	done
	return 1
}
box_group_gone() { ! box_group_running "$1"; }
W=$FE/soroot-box
mini_tree "$W"
mkdir -p "$W/run"
fakebox() {	# fakebox <pid> <ppid>: /proc/<pid> as an x7-sandbox has it
	rm -rf "$W/proc"
	mkdir -p "$W/proc/$1"
	printf 'x7-sandbox\n' >"$W/proc/$1/comm"
	printf 'Name:\tx7-sandbox\nState:\tS (sleeping)\nPPid:\t%s\n' "$2" \
		>"$W/proc/$1/status"
}
setsid sh -c 'sleep 300 & wait' &
wp=$!
[ "$(ps -o sid= -p "$wp" 2>/dev/null | tr -d ' ')" = "$wp" ] ||
	echo "note: the box's stand-in is not a session leader ($wp)"
fakebox "$wp" 1
echo "$wp" >"$W/run/x7-app.pid"
run w "$W" 'w600,q' X7FE_PROC="$W/proc"
ck "the box left by a crash was ended" \
   grep -q "x7-frontend: a box left by a crashed frontend was ended (pid $wp)" \
   "$LOG/w.err"
ck "the box itself is gone" box_gone "$wp"
ck "and the app under it, its group, is gone too" box_group_gone "$wp"
ck "the frontend went on to its frame loop" grep -q '^x7fe: snapshot boot' "$LOG/w.err"

# The pid file is gone and the box was adopted by init: ended just the same
setsid sh -c 'sleep 300 & wait' &
wp=$!
fakebox "$wp" 1
rm -f "$W/run/x7-app.pid"
run w2 "$W" 'w600,q' X7FE_PROC="$W/proc"
ck "a box only init has adopted is ended too ($wp)" \
   sh -c "grep -q 'was ended (pid $wp)' '$LOG/w2.err'"
ck "and it is gone" box_group_gone "$wp"

# Not a box's: a pid file whose number belongs to another process by now,
# and an x7-sandbox whose parent still runs (an app the USB shell started)
setsid sh -c 'sleep 300 & wait' &
wp=$!
setsid sh -c 'sleep 300 & wait' &
wx=$!
fakebox "$wx" 5555			# its parent, the shell, still runs
echo "$wp" >"$W/run/x7-app.pid"		# stale: this pid is no x7-sandbox
run w3 "$W" 'w600,q' X7FE_PROC="$W/proc"
ck "a stale pid file signals nothing" \
   sh -c "! grep -q 'was ended' '$LOG/w3.err'"
ck "the process it names is still running" box_running "$wp"
ck "a box with a live parent is left as it is" box_group_running "$wx"
kill -TERM -- -"$wp" -"$wx" 2>/dev/null
rm -rf "$W"

# M5: Storage > Games: a folder of several games is a category (it is one
# row of the page, its games' total size) and is never deleted from here;
# a game that is a folder of its own is, whole
S=$FE/soroot-stor
mini_tree "$S"
mkdir -p "$S/share/roms/psx/Multi" "$S/share/roms/psx/Solo"
truncate -s 100 "$S/share/roms/psx/Multi/a.chd"
truncate -s 5000 "$S/share/roms/psx/Multi/b.chd"
truncate -s 9000 "$S/share/roms/psx/Solo/only.chd"
printf 'psx\tMulti\temulator\tpcsx4all\n' \
	>"$S/share/system/frontend-games.cfg"
run st "$S" 'R1,w500,R1,w600,D,A,w2000,A,w600,X,w300,A,w300,R,A,w900,q' \
    X7FE_STOR_CARD=64000000000,26200000000
ck "Storage deleted the game that is a folder of its own, whole" \
   test ! -e "$S/share/roms/psx/Solo"
ck "Storage kept both games of the category" \
   test -s "$S/share/roms/psx/Multi/a.chd" -a -s "$S/share/roms/psx/Multi/b.chd"
ck "Storage kept the category's settings" \
   grep -qP '^psx\tMulti\temulator\tpcsx4all$' \
   "$S/share/system/frontend-games.cfg"
ck "Storage counted the game's files that went" \
   grep -q 'x7fe: storage freed action=2 bytes=9000 files=1' \
   "$LOG/st.err"
rm -rf "$S"

# a category's row has no delete panel in Storage: its save states are the
# sum of every game's, and one X would take all of them (the games are the
# Games page's). A game's own row still has its panel (M5 above)
S=$FE/soroot-stor2
mini_tree "$S"
mkdir -p "$S/share/roms/psx/Multi" "$S/share/saves/.folders/psx/Multi"
truncate -s 100 "$S/share/roms/psx/Multi/a.chd"
truncate -s 5000 "$S/share/roms/psx/Multi/b.chd"
truncate -s 70 "$S/share/saves/.folders/psx/Multi/a.state"
truncate -s 30 "$S/share/saves/.folders/psx/Multi/b.state"
run st2 "$S" 'R1,w500,R1,w600,D,A,w2000,A,w600,X,w300,A,w300,R,A,w900,q' \
    X7FE_STOR_CARD=64000000000,26200000000
ck "Storage: X on a category's row opens no panel and deletes nothing" \
   test -s "$S/share/saves/.folders/psx/Multi/a.state" -a \
	-s "$S/share/saves/.folders/psx/Multi/b.state" -a \
	-s "$S/share/roms/psx/Multi/a.chd"
ck "Storage: no confirmation, no delete ran for it" \
   bash -c '! grep -qE "x7fe: storage (confirm|freed|dry)" "$0"' "$LOG/st2.err"
rm -rf "$S"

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


#!/bin/bash
# g3core - the fixes of the frontend core (review group G3), each with a
# check that fails without its fix:
#   HW-2  the in-game menu stops a user app's whole process group, not
#         only the waiting x7-sandbox
#   FC-1  a carousel that does not move (Reduce motion, a dimmed screen)
#         is not drawn again, and looks as if every frame were drawn whole
#   FC-3  a page at rest flips no page
#   LATE  a dialog opens to its end however late the next frame comes (it
#         stayed as its first frame had it, unseen, and owned the buttons);
#         one that goes before its end leaves no whole frames behind
#   FC-2  the list view's shelf follows a delete (the system and the label)
#   FC-5  SCAN AGAIN and L1 at once: the move to Settings ends on Settings
#   FC-6  asked to stop (SIGTERM) after a game or in the repair's wait, the
#         frontend leaves at once
#   FC-7  the build's float flags keep isnan()/isfinite() working
#   FC-8  make follows the headers (-MMD -MP), not a hand-written list
#   LEG   the legibility pass: hints, breadcrumbs, list rows at 15 px
#   HW-13 (G1's frontend lines) a dim too small to see says what comes
#   SEC   Security's hooks in the core (docs/SECURITY.md 9.1): child mode's
#         lists and its SELECT panel, the play time's count, limit,
#         Time's-up save, the lock that stays until the "New day", the
#         idle pause, the resume, the Native Menu gate, the USB debug
#         shell's close (a first PIN, child mode on, the switch's PIN
#         guard); and none of it with no PIN or child mode off; the
#         review's B1 (child mode on closes Settings), SF1 (no text game
#         list while locked), SF8 (no Rename/Delete in child mode)
#   APP   an app's one id: the .app's own, for the rules and the launch,
#         never its display Name
#   CLK   the time in the status bar: off by default, a switch on Time &
#         date, 12/24-hour, kept over a restart, gone with Reset
# Sourced by pages.sh after the other scenarios, or run alone (it then
# builds and makes its own tree).
if [ -z "${PGDIR:-}" ] || ! type run >/dev/null 2>&1; then
	PGDIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
	. "$PGDIR/common.sh"
	mkdir -p "$OUT" "$LOG"
	build_asan
	G3_ALONE=1
fi
G3BASE=$FE/g3base

g3_fresh() {
	rm -rf "$PGROOT" "$PGSHARE"
	cp -a "$G3BASE" "$PGROOT"
	mv "$PGROOT/share" "$PGSHARE" && ln -s "$PGSHARE" "$PGROOT/share"
}
g3_ck() {	# g3_ck <msg> <condition command...>
	local m=$1
	shift
	if "$@"; then echo "ok: $m"; else echo "FAIL: $m"; fail=1; fi
}

mktree "$G3BASE"
chmod -R u+w "$G3BASE"
g3_cfg() { printf '%s\n' "$@" >>"$PGROOT/share/system/x7-settings.cfg"; }
# g3_rep <tag> <second> redrawn|frames|full|flips|presents: that second's
# figure of the run's 1 s report (empty when there is none)
g3_rep() {
	case $3 in
	frames) sed -nE "s/^x7fe: t=$2 s: ([0-9]+) frames, .*/\\1/p" "$LOG/$1.err" ;;
	redrawn) sed -nE "s/^x7fe: t=$2 s: [0-9]+ frames, ([0-9]+) redrawn.*/\\1/p" "$LOG/$1.err" ;;
	full) sed -nE "s/^x7fe: t=$2 s: [0-9]+ frames, .* ([0-9]+) full$/\\1/p" "$LOG/$1.err" ;;
	presents) sed -nE "s/^x7fe: t=$2 s: fb ([0-9]+) presents.*/\\1/p" "$LOG/$1.err" ;;
	flips) sed -nE "s/^x7fe: t=$2 s: fb [0-9]+ presents, ([0-9]+) flips/\\1/p" "$LOG/$1.err" ;;
	esac
}
# g3_sum <tag> <field> <first second> <last second>
g3_sum() {
	local s n=0 v
	for s in $(seq "$3" "$4"); do
		v=$(g3_rep "$1" "$s" "$2")
		[ -n "$v" ] || { echo -1; return; }
		n=$((n + v))
	done
	echo "$n"
}
g3_same() { cmp -s "$OUT/$1.ppm" "$OUT/$2.ppm"; }

# ------------------------------------------------------------------ FC-1
echo "== G3/FC-1: a carousel that does not move is not drawn again =="
# Reduce motion Max: no floating, Home stands still
g3_fresh
g3_cfg reduce_motion=2
g3_run_pair() {	# g3_run_pair <tag> <tokens>: the run, and one with every frame whole
	run "$1" "$PGROOT" "$2"
	run "$1-fd" "$PGROOT" "$(printf '%s' "$2" | sed 's/,s\([A-Za-z0-9-]*\)/,s\1-fd/g')" \
	    X7FE_FULLDIRTY=1
}
g3_run_pair g3still "w4000,sg3still-a,R,w1500,w1500,sg3still-b,q"
n=$(g3_sum g3still redrawn 2 3)
g3_ck "Home with Reduce motion Max at rest: no frame redrawn in 2 s ($n)" test "$n" -eq 0
n=$(g3_sum g3still redrawn 5 5)
g3_ck "a move still redraws ($n frames in the second of R)" test "$n" -gt 0
g3_ck "at rest, the picture is the one every frame drawn whole gives" \
	g3_same g3still-a g3still-a-fd
g3_ck "and after a move, too" g3_same g3still-b g3still-b-fd
# floating on, the screen dimmed by x7-hwmon: the floating settles, then
# nothing is drawn until the screen is lit again
g3_fresh
g3_run_pair g3dim "w1000,Wstate=brightness=153;dimmed=1,w3000,sg3dim-a,Wstate=brightness=153;dimmed=0,w3000,q"
n=$(g3_sum g3dim redrawn 1 1)
g3_ck "Home floating before the dim: redrawn every frame ($n)" test "$n" -gt 10
n=$(g3_sum g3dim redrawn 3 4)
g3_ck "dimmed: the floating stops and nothing is redrawn in 2 s ($n)" test "$n" -eq 0
n=$(g3_sum g3dim redrawn 6 6)
g3_ck "lit again: it floats again ($n frames redrawn)" test "$n" -gt 10
g3_ck "dimmed and still: the picture every frame drawn whole gives" \
	g3_same g3dim-a g3dim-a-fd

# ------------------------------------------------------------------ LATE
echo "== G3/LATE: a dialog opens to its end, late frames or not =="
# on a page where nothing else is drawn (dimmed, as in FC-1): a carousel that
# floats would draw the dialog's part of its rows
g3rest="w1000,Wstate=brightness=153;dimmed=1,w3000"
g3_fresh
run g3ontime "$PGROOT" "$g3rest,X,w700,sg3ontime,q"
g3_fresh
run g3late "$PGROOT" "$g3rest,X,w16,z400,w300,sg3late,q"
g3_ck "a dialog opens over a page at rest" \
	grep -q 'x7fe: dialog title=\[[^]]' "$LOG/g3ontime.err"
g3_ck "...and is all there when the frame after its first comes 0.4 s late" \
	g3_same g3late g3ontime
g3_fresh
run g3short "$PGROOT" "w500,X,w16,B,w2500,q"
g3_ck "closed while it opens: it never stood" \
	sh -c "grep -q 'x7fe: options: ' '$LOG/g3short.err' && ! grep -q 'x7fe: dialog ' '$LOG/g3short.err'"
n=$(g3_sum g3short full 2 2)
g3_ck "...and no frame is drawn whole for it any more ($n)" test "$n" -eq 0
unset g3rest

# ------------------------------------------------------------------ FC-2
echo "== G3/FC-2: the list view's shelf follows a delete =="
# after "toast Deleted", does a line matching <re> come?
g3_after_delete() { awk -v re="$2" '/toast Deleted/ { d = 1 } d && $0 ~ re { f = 1 } END { exit !f }' "$LOG/$1.err"; }
# the last game of psx (the second system) deleted from its Game page: Home
# comes back on the system now in that place, fbneo, and its console must
# stand on the shelf, not psx's. X, then Down to Delete: past the Emulator
# row ($PSXD, common.sh) and Game info, Rename, Search this system
g3_fresh
g3_cfg systems_view=list games_view=list
run g3delsys "$PGROOT" "D,w500,A,w800,X,${PSXD}D,D,D,A,w50,R,A,w1500,q"
g3_ck "the psx game was deleted" test ! -e "$PGROOT/share/roms/psx/Chrono Cross"
g3_ck "Home's shelf built again for the system now second (fbneo)" \
	g3_after_delete g3delsys 'listview shelf console sys=1 '
# a game deleted from the middle of a list: the next one takes its place
# (the same index) and its label is read into the cache, likely at the
# address the deleted one's had (no ASan quarantine, as malloc does on the
# console): the shelf must draw the new picture, not keep the old one
g3_fresh
g3_cfg games_view=list
python3 -I - "$PGROOT/share/roms/snes/media/x7" <<'EOF'
import struct, sys
d = sys.argv[1]
for name, mark in (("sonic.smc", 0x001F), ("zelda.smc", 0x07E0)):
    w, h = 64, 48
    px = [mark if y < 4 else 0xF800 for y in range(h) for x in range(w)]
    with open("%s/%s.x7l" % (d, name), "wb") as f:
        f.write(b"X7L1" + struct.pack("<HH", w, h))
        f.write(struct.pack("<%dH" % len(px), *px))
EOF
run g3dellab "$PGROOT" "A,w800,D,w1500,X,D,D,D,D,D,A,w50,R,A,w1500,q" \
    ASAN_OPTIONS=detect_leaks=0:quarantine_size_mb=0
g3_ck "Sonic was deleted" test ! -e "$PGROOT/share/roms/snes/sonic.smc"
g3_ck "the shelf drew Zelda's label, in Sonic's place" \
	g3_after_delete g3dellab 'listview label media sys=0 game=1 label=1'

# ------------------------------------------------------------------ FC-6
echo "== G3/FC-6: asked to stop, the frontend leaves at once =="
# SIGTERM while a game runs: passed on to it, and then no screen or pad is
# taken back - the frontend leaves
g3_fresh
t0=$(date +%s)
run g3quitgame "$PGROOT" "w500,A,w1500,A,w5000,!quit,w3000,q" \
    X7FE_FAKE_GAME='exec sleep 30'
t1=$(date +%s)
g3_ck "the game got the SIGTERM and ended ($((t1 - t0)) s)" \
	grep -q 'game over, status 0' "$LOG/g3quitgame.err"
g3_ck "the screen and the buttons were not taken back" \
	sh -c "! grep -q 'back to the menu' '$LOG/g3quitgame.err'"
# SIGTERM while the repair waits for A ("Press A to continue"): it must
# not hold the power-off up (the script keeps it waiting 8 s)
g3_fresh
: >"$PGROOT/run/x7-data.dirty"
env X7FE_ROOT="$PGROOT" X7FE_OUT="$OUT" ASAN_OPTIONS=detect_leaks=0 \
    X7FE_SCRIPT="w300,A,w8000,q" "$BIN" >"$LOG/g3quitrep.out" \
    2>"$LOG/g3quitrep.err" &
g3pid=$!
sleep 2
kill -TERM "$g3pid" 2>/dev/null
t0=$(date +%s%N)
for _ in $(seq 1 30); do
	kill -0 "$g3pid" 2>/dev/null || break
	sleep 0.1
done
t1=$(date +%s%N)
if kill -0 "$g3pid" 2>/dev/null; then
	g3_ck "SIGTERM during the repair's wait: gone within 3 s (still there)" false
	kill -KILL "$g3pid" 2>/dev/null
	wait "$g3pid" 2>/dev/null
else
	wait "$g3pid"
	g3rc=$?
	g3_ck "SIGTERM during the repair's wait: gone within 3 s ($(( (t1 - t0) / 1000000 )) ms), exit $g3rc" \
		test "$g3rc" -eq 0
fi
g3_ck "and no sanitizer report" \
	sh -c "! grep -qE 'AddressSanitizer|runtime error' '$LOG/g3quitrep.err'"
unset g3pid g3rc t0 t1

# ------------------------------------------------------------------ FC-5
echo "== G3/FC-5: SCAN AGAIN, then L1 at once: the move to Settings ends well =="
g3_fresh
rm -rf "$PGROOT/share/roms/"*
# the scan finds a game the card did not have
g3scan="mkdir -p '$PGROOT/share/roms/snes' && printf x >'$PGROOT/share/roms/snes/new.smc'"
for g3off in 0 16 32; do
	run g3scan$g3off "$PGROOT" "w$((500 + g3off)),A,L1,w1500,sg3scan$g3off-a,B,w1500,sg3scan$g3off-b,q" \
	    X7FE_SCAN_AGAIN_SH="$g3scan"
	g3last=$(grep -oE 'state [0-9-]+ -> [0-9]+' "$LOG/g3scan$g3off.err" | tail -1)
	g3_ck "A then L1 (start shifted ${g3off} ms against the frames): Settings opened" \
		grep -q 'x7fe: page Settings:' "$LOG/g3scan$g3off.err"
	g3_ck "and B came back to Home, with the game the scan found ($g3last)" \
		sh -c "[ '${g3last##* }' = 0 ] && grep -q 'emptyhome rescan found=1' '$LOG/g3scan$g3off.err'"
	rm -f "$PGROOT/share/roms/snes/new.smc"
done
unset g3scan g3off g3last

# ------------------------------------------------------------------ FC-7
echo "== G3/FC-7: the build's float flags keep NaN tests working =="
# setmodel.c guards with isnan()/isfinite(); -ffast-math alone folds them
# away. A probe compiled with the Makefile's own CFLAGS and HOSTFLAGS
cat >"$FE/g3nan.c" <<'EOF'
#include <math.h>
volatile float zero;
int main(void)
{
	float n = zero / zero;

	return !(isnan(n) && !isfinite(n) && !(n <= 1.0f));
}
EOF
for g3v in CFLAGS HOSTFLAGS; do
	g3fl=$(make -s --no-print-directory -C "$SRC" -f Makefile \
	    -f <(printf 'g3p:\n\t@echo $(%s)\n' "$g3v") g3p)
	if gcc $g3fl -o "$FE/g3nan" "$FE/g3nan.c" -lm 2>"$LOG/g3nan.log"; then
		g3_ck "the Makefile's $g3v: a NaN is seen as one ($g3fl)" "$FE/g3nan"
	else
		g3_ck "the probe builds with the Makefile's $g3v" false
		cat "$LOG/g3nan.log"
	fi
done
unset g3v g3fl

# ------------------------------------------------------------------ FC-8
echo "== G3/FC-8: make rebuilds an object when a header it includes changes =="
# in a copy: build, then touch headers and ask make what it would do
G3MK=$FE/g3mk
rm -rf "$G3MK" && mkdir -p "$G3MK" && cp -a "$SRC/." "$G3MK/"
make -s -C "$G3MK" clean >/dev/null 2>&1
g3mk=(-C "$G3MK" I18N_DIR="$REPO/assets/i18n" I18N_GEN="$REPO/tools/i18n/gen.py"
	X7_COMMON_DIR="$X7_COMMON_DIR")
if make -s -j"${X7TEST_JOBS:-$(nproc)}" "${g3mk[@]}" >"$LOG/g3mk.log" 2>&1; then
	g3_ck "nothing to do right after the build" \
		make -q "${g3mk[@]}" x7-frontend
	# security.h: apps.c, nav.c and syspage.c include it (the old hand
	# list missed all three); display.h reaches frame.c; a header seen
	# only through another one: scene.h (through games.h)
	for g3h in security.h:apps.o display.h:frame.o scene.h:labels.o; do
		sleep 1
		touch "$G3MK/${g3h%%:*}"
		g3_ck "${g3h%%:*} touched: ${g3h##*:} is rebuilt" \
			sh -c "make -n ${g3mk[*]} x7-frontend | grep -q -- '-o ${g3h##*:} '"
		make -s "${g3mk[@]}" >/dev/null 2>&1
	done
	g3_ck "a header no object includes: nothing rebuilt" \
		sh -c "touch '$G3MK/x7ui.h' && make -q ${g3mk[*]} x7-frontend"
	make -s "${g3mk[@]}" clean >/dev/null 2>&1
	g3_ck "make clean leaves no .d or .o" \
		sh -c "! ls '$G3MK'/*.d '$G3MK'/*.o 2>/dev/null | grep -q ."
else
	g3_ck "the native build in a copy" false
	tail -20 "$LOG/g3mk.log"
fi
rm -rf "$G3MK"
unset g3mk g3h

# ----------------------------------------------- FC-10 (a refactor)
echo "== G3/FC-10: the Game page's letter jump (one copy, views.c) =="
# Mario, Sonic, Zelda: R2 R2 L2 lands on Sonic, as R R L does; Reduce
# motion Max keeps the page still for the pictures
g3_fresh
g3_cfg reduce_motion=2
run g3jump "$PGROOT" "A,w800,R2,w100,R2,w100,L2,w1500,sg3jump-l,q"
run g3step "$PGROOT" "A,w800,R,w100,R,w100,L,w1500,sg3jump-s,q"
g3_ck "R2 R2 L2 and R R L show the same game" g3_same g3jump-l g3jump-s
run g3jump2 "$PGROOT" "A,w800,R2,w100,R2,w100,R2,w1500,sg3jump-end,q"
run g3step2 "$PGROOT" "A,w800,R,w100,R,w1500,sg3jump-end2,q"
g3_ck "R2 past the last group stays on the last game" g3_same g3jump-end g3jump-end2

# ---------------------------------- the legibility pass (owner change #5)
echo "== legibility: the small text is 15 px (it was 12) =="
# The height of the ink in a box of a snapshot: the hint label "PLAY"
# (capitals: the cap height, 9 rows at 12 px, 11 at 15), the breadcrumb's
# "Settings" (with its g: 11 rows at 12 px, 14 at 15) and a list row's
# second line ("1990 · Platform": 9 or 10 at 12, 12 at 15)
g3_ink() {	# g3_ink <ppm> x0 y0 x1 y1 <max luma>: the rows with ink, top to bottom
	python3 -I - "$@" <<'EOF'
import sys
p, x0, y0, x1, y1, lim = sys.argv[1], *map(int, sys.argv[2:7])
d = open(p, 'rb').read().split(b'\n', 3)[3]
rows = [y for y in range(y0, y1) if any(
    (lambda i: (d[i] * 299 + d[i + 1] * 587 + d[i + 2] * 114) // 1000 < lim)
    ((y * 640 + x) * 3) for x in range(x0, x1))]
print(rows[-1] - rows[0] + 1 if rows else 0)
EOF
}
g3_fresh
cat >"$PGROOT/share/roms/snes/gamelist.xml" <<'EOF'
<?xml version="1.0"?>
<gameList>
<game><path>./mario.smc</path><name>Super Mario World</name><rating>0.9</rating><releasedate>19901121T000000</releasedate><genre>Platform</genre></game>
</gameList>
EOF
run g3leg "$PGROOT" "w1500,A,w1500,sg3leg-game,q"
n=$(g3_ink "$OUT/g3leg-game.ppm" 600 440 640 480 90)
g3_ck "the hints' labels: 'PLAY' is $n rows tall (15 px capitals: 11)" test "$n" -ge 10
g3_fresh
run g3leg2 "$PGROOT" "R1,w500,R1,w900,D,D,D,A,w900,sg3leg-crumb,q"
n=$(g3_ink "$OUT/g3leg-crumb.ppm" 10 42 70 70 160)
g3_ck "the breadcrumb: 'Settings' is $n rows tall (15 px: 14)" test "$n" -ge 14
g3_fresh
g3_cfg games_view=list
cat >"$PGROOT/share/roms/snes/gamelist.xml" <<'EOF'
<?xml version="1.0"?>
<gameList>
<game><path>./mario.smc</path><name>Super Mario World</name><releasedate>19901121T000000</releasedate><genre>Platform</genre></game>
</gameList>
EOF
run g3leg3 "$PGROOT" "w1500,A,w1500,sg3leg-list,q"
# the second row's line (Super Mario World: sonic, unscraped, sorts first;
# rows from 78: sonic's is 40 px, a name alone; Mario's 56 from 118, its
# second line's box at 148, the ink 150..161: 12 rows with Platform's l and
# f, about 9 or 10 at the old 12 px - so 11 at least)
n=$(g3_ink "$OUT/g3leg-list.ppm" 30 146 200 172 160)
g3_ck "a list row's second line: '1990 · Platform' is $n rows tall (15 px: 12)" \
	test "$n" -ge 11

# ------------------------------------------------ HW-13: the unseen dim
echo "== G3/HW-13: a dim too small to see is said, once a dim =="
G3UNSEEN='brightness=10;dimmed=1;dim_visible=0'
g3_fresh
run g3unseen "$PGROOT" "w500,Wstate=$G3UNSEEN;off_after_s=600;use_standby=0,w1500,Wstate=brightness=10;dimmed=0;off_after_s=600,w500,Wstate=$G3UNSEEN;off_after_s=600;use_standby=1,w1500,q"
n=$(grep -c 'toast No button pressed: the console switches off soon.' "$LOG/g3unseen.err")
g3_ck "Auto-sleep switches off: said once while the dim lasts ($n)" test "$n" -eq 1
n=$(grep -c 'toast No button pressed: standby comes soon.' "$LOG/g3unseen.err")
g3_ck "a new dim, Auto-sleep to standby: said again, its own words ($n)" test "$n" -eq 1
g3_fresh
run g3unseen0 "$PGROOT" "w500,Wstate=brightness=10;dimmed=1;dim_visible=1;off_after_s=600,w1000,Wstate=$G3UNSEEN;off_after_s=0,w1000,Wstate=brightness=10;dimmed=1;off_after_s=600,w1000,q"
n=$(grep -c 'toast No button pressed' "$LOG/g3unseen0.err")
g3_ck "a dim that is seen, Auto-sleep off, an older x7-hwmon (no key): nothing said ($n)" \
	test "$n" -eq 0

# ------------------------------------------------------------------ FC-3
echo "== G3/FC-3: a page at rest flips no page =="
g3_fresh
run g3flip "$PGROOT" "L1,w4000,D,w2000,q"
n=$(g3_sum g3flip flips 2 3)
g3_ck "Settings at rest: no page flip in 2 s ($n)" test "$n" -eq 0
n=$(g3_sum g3flip presents 2 3)
g3_ck "(the frames still run: $n presents)" test "$n" -gt 30
n=$(g3_sum g3flip flips 5 5)
g3_ck "a change flips again ($n)" test "$n" -gt 0

# ------------------------------------------------------------------ HW-2
echo "== G3/HW-2: the in-game menu stops a user app's whole process group =="
g3_fresh
mkdir -p "$PGROOT/usr/share/x7game/apps" "$PGROOT/dev"
printf 'Name=Demo\nExec=--app demo\n' >"$PGROOT/usr/share/x7game/apps/demo.app"
# the screen the menu draws over: two pages of 640x480 RGB565
truncate -s $((640 * 960 * 2)) "$PGROOT/dev/fb0"
# The stand-in app is built as x7-sandbox runs one: the process the frontend
# waits on leads a session of its own (setsid, without a fork: it is no
# group leader), and the app is a child of it that keeps drawing - here a
# tick every 50 ms into a file, 80 of them, then everything ends
G3TICK=$PGROOT/run/g3ticks
cat >"$PGROOT/run/g3app.sh" <<'EOF'
exec setsid sh -c 'i=0; while [ $i -lt 80 ]; do date +%s%N >>"$1"; sleep 0.05; i=$((i + 1)); done & wait' sh "$1"
EOF
# FN 1.5 s after the start, the menu up for about 2.5 s, B (Continue)
run g3hw2 "$PGROOT" "R1,w600,A,w1500,FN,w2500,B,w5000,q" \
    X7FE_FAKE_GAME="exec sh '$PGROOT/run/g3app.sh' '$G3TICK'"
g3gaps=$(python3 -I - "$G3TICK" <<'EOF'
import sys
try:
    t = [int(l) for l in open(sys.argv[1]) if l.strip()]
except OSError:
    t = []
gaps = [(b - a) // 1000000 for a, b in zip(t, t[1:])]
big = max(gaps) if gaps else 0
after = len(t) - 1 - gaps.index(big) if gaps else 0
print(len(t), big, after)
EOF
)
read -r g3n g3big g3after <<<"$g3gaps"
g3_ck "the app ran and ticked ($g3n ticks)" test "${g3n:-0}" -ge 40
g3_ck "while the menu was up, the app's own process stood still too (longest pause $g3big ms)" \
	test "${g3big:-0}" -ge 1500
g3_ck "and it went on after Continue ($g3after ticks after the pause)" \
	test "${g3after:-0}" -ge 10
g3_ck "the app ended by itself, not by the script's kill" \
	grep -q 'app over, status 0' "$LOG/g3hw2.err"

unset g3gaps g3n g3big g3after

# ------------------------------------- CLK: the status bar's clock (owner)
echo "== G3/CLK: the time in the status bar is off by default (no clock battery) =="
G3NOW='2026-03-04 10:11:12'
# the left edge of the status text (the ink between the tabs and the
# battery icon, x 380..597): further left the longer the text
g3_left() {
	python3 -I - "$1" <<'EOF'
import sys
d = open(sys.argv[1], 'rb').read().split(b'\n', 3)[3]
xs = [x for x in range(380, 598) for y in range(10, 40)
      if (lambda i: (d[i] * 299 + d[i + 1] * 587 + d[i + 2] * 114) // 1000)
      ((y * 640 + x) * 3) < 160]
print(min(xs) if xs else 999)
EOF
}
# the status text's box (x 380..597, the header's rows), as a checksum
g3_hdr() { python3 -I -c 'import hashlib, sys
d = open(sys.argv[1], "rb").read().split(b"\n", 3)[3]
print(hashlib.md5(b"".join(d[(y * 640 + 380) * 3:(y * 640 + 598) * 3] for y in range(0, 50))).hexdigest())' "$1"; }
# a row's place (1 first) in the nth page log line: g3c_row <tag> <n> <title>
g3c_row() {
	grep '^x7fe: page ' "$LOG/$1.err" | sed -n "$2p" | grep -o '\[[^]]*\]' |
		grep -n -x -F "[$3]" | cut -d: -f1 | head -1
}
g3c_downs() { local i s=; for ((i = 1; i < ${1:-1}; i++)); do s+="D,w150,"; done; printf %s "$s"; }
g3_fresh
run g3clk0 "$PGROOT" "w1500,sg3clk-home-off,q" X7FE_NOW="$G3NOW"
run g3clk0u "$PGROOT" "w1500,sg3clk-home-unset,q" X7FE_NOW='1970-01-01 00:00:05'
g3_fresh
g3_cfg clock_show=1
run g3clk1 "$PGROOT" "w1500,sg3clk-home-on,q" X7FE_NOW="$G3NOW"
g3_fresh
g3_cfg clock_show=1 clock_24h=1
run g3clk2 "$PGROOT" "w1500,sg3clk-home-on24,q" X7FE_NOW="$G3NOW"
x0=$(g3_left "$OUT/g3clk-home-off.ppm"); x1=$(g3_left "$OUT/g3clk-home-on.ppm")
x2=$(g3_left "$OUT/g3clk-home-on24.ppm")
g3_ck "default, the clock set: no time - the bar as with a clock never set" \
	test "$(g3_hdr "$OUT/g3clk-home-off.ppm")" = "$(g3_hdr "$OUT/g3clk-home-unset.ppm")"
g3_ck "default: only the battery's 86% (the text from x $x0)" test "$x0" -ge 540
g3_ck "switched on: the time is there, 12-hour '10:11AM' (from x $x1)" \
	test "$x1" -lt $((x0 - 60))
g3_ck "and 24-hour '10:11' when that is on (from x $x2, between)" \
	test "$x2" -gt "$x1" -a "$x2" -lt $((x0 - 30))
# the switch on its page, then a restart, then Reset all settings
g3_fresh
run g3clk3a "$PGROOT" "w300,R1,w600,R1,w800,q" X7FE_NOW="$G3NOW"
ks=$(g3c_row g3clk3a 1 System)
run g3clk3b "$PGROOT" "w300,R1,w600,R1,w800,$(g3c_downs "$ks")A,w800,q" X7FE_NOW="$G3NOW"
kt=$(g3c_row g3clk3b 2 'Time & date'); kr=$(g3c_row g3clk3b 2 'Reset all settings')
G3TIME="w300,R1,w600,R1,w800,$(g3c_downs "$ks")A,w800,$(g3c_downs "$kt")A,w800"
run g3clk3c "$PGROOT" "$G3TIME,q" X7FE_NOW="$G3NOW"
kc=$(g3c_row g3clk3c 3 'Show time in status bar')
run g3clk3 "$PGROOT" "$G3TIME,sg3clk-page-off,$(g3c_downs "$kc")A,w600,sg3clk-page-on,q" \
    X7FE_NOW="$G3NOW"
g3_ck "Time & date: 'Show time in status bar' is row $kc (after 24-hour clock)" \
	test -n "$kc" -a "$kc" = "$(( $(g3c_row g3clk3c 3 '24-hour clock') + 1 ))"
g3_ck "the toggle saves clock_show=1" \
	grep -qx 'clock_show=1' "$PGROOT/share/system/x7-settings.cfg"
g3_ck "and the header shows the time at once (from x $(g3_left "$OUT/g3clk-page-on.ppm"))" \
	test "$(g3_left "$OUT/g3clk-page-on.ppm")" -lt $((x0 - 60)) -a \
	     "$(g3_left "$OUT/g3clk-page-off.ppm")" -ge 540
run g3clk4 "$PGROOT" "w1500,sg3clk-home-restart,q" X7FE_NOW="$G3NOW"
g3_ck "a restart keeps it: Home's bar as with clock_show=1" \
	test "$(g3_hdr "$OUT/g3clk-home-restart.ppm")" = "$(g3_hdr "$OUT/g3clk-home-on.ppm")"
run g3clk5 "$PGROOT" "w300,R1,w600,R1,w800,$(g3c_downs "$ks")A,w800,$(g3c_downs "$kr")A,w500,R,A,w900,q" \
    X7FE_NOW="$G3NOW"
run g3clk6 "$PGROOT" "w1500,sg3clk-home-reset,q" X7FE_NOW="$G3NOW"
g3_ck "Reset all settings: clock_show gone, no time in the bar again" \
	sh -c "! grep -q '^clock_show=' '$PGROOT/share/system/x7-settings.cfg' &&
	       test '$(g3_hdr "$OUT/g3clk-home-reset.ppm")' = '$(g3_hdr "$OUT/g3clk-home-off.ppm")'"
unset G3NOW G3TIME x0 x1 x2 ks kt kr kc

# --------------------------------------------------- SEC: Security's hooks
echo "== G3/SEC: child mode, the play time and the PIN in the frontend core =="
# A build whose two security files are in the test's own folder (the console
# reads /boot/x7game/security and .../playtime); the rest as the others
G3SEC=$FE/g3sec
G3SECBIN=$FE/x7-frontend-sec
mkdir -p "$G3SEC"
build_fe "$G3SECBIN" "-DSEC_FILE=\"$G3SEC/security\"" \
	"-DSEC_USAGE_FILE=\"$G3SEC/playtime\"" \
	"-DSEC_BOOT_STATE=\"$G3SEC/boot.state\"" || fail=1
g3_srun() { local BIN=$G3SECBIN; run "$@"; }
# the PIN 0000 with one PBKDF2 round (the file says how many); on the wheel:
# Up puts 0 in a slot, A goes to the next, A on the last enters
G3SALT=00112233445566778899aabbccddeeff
G3HASH=$(python3 -I -c 'import hashlib, sys
print(hashlib.pbkdf2_hmac("sha256", b"0000", bytes.fromhex(sys.argv[1]), 1).hex())' "$G3SALT")
G3PIN="U,A,U,A,U,A,U,A,w300"
g3_nosec() { rm -f "$G3SEC/security" "$G3SEC/playtime"; }
g3_sec() {	# g3_sec <lines...>: a PIN set, then these lines
	g3_nosec
	printf 'version=1\npin_len=4\npin_iters=1\npin_salt=%s\npin_hash=%s\n' \
		"$G3SALT" "$G3HASH" >"$G3SEC/security"
	printf '%s\n' "$@" >>"$G3SEC/security"
}
g3_play() { printf '%s\n' "$@" >"$G3SEC/playtime"; }
# the systems Home has (its log line for a move: "system i of n")
g3_nsys() {
	sed -nE 's/^x7fe: home [+-][0-9]+: target -?[0-9]+, system [0-9]+ of ([0-9]+)$/\1/p' \
		"$LOG/$1.err" | sed -n "${2:-1}p"
}
# the line number of the first line of a file matching a pattern (0: none)
g3_at() { grep -n -m1 -E "$2" "$1" 2>/dev/null | cut -d: -f1 | grep . || echo 0; }
# the same after line n: g3_after <file> <n> <pattern>
g3_after() { awk -v n="$2" -v re="$3" 'NR > n && $0 ~ re { print NR; f = 1; exit } END { if (!f) print 0 }' "$1"; }
G3EMU="exec python3 -I $PG/igaux/secemu.py $PGROOT /share/saves-child/snes/mario.state%d"
G3GAMES="A,w800,A,w1500,w1500,R,w300,A,w1500,w1500,R,w300,A,w1500,w1500"
G3SEQ="w300,R,w300,L,w300,$G3GAMES"

echo "-- child mode hides what the parent chose, and SELECT + PIN leaves it"
g3_fresh
g3_cfg reduce_motion=2
g3_sec child=1 mode=block block_sys=psx block_game=snes/sonic.smc
# L1 first: no Settings tab, Home stays (R1 there would come back); then
# R1: no app visible, no Apps tab - L after it moves Home (a move says how
# many systems Home has). Then the first system (snes) opened, its games
# started one after the other (R past the last stays on it); back to Home,
# SELECT and the PIN, a move again
g3_srun g3secA "$PGROOT" "w300,w500,L1,w600,R1,w600,R,w300,R1,w600,L,w300,L1,w600,$G3GAMES,B,w800,SE,w300,$G3PIN,w800,R,w300,q" \
    X7FE_FAKE_GAME='exit 0'
na=$(g3_nsys g3secA 1); nb=$(g3_nsys g3secA 3)
cp "$G3SEC/security" "$LOG/g3secA.security"
g3_nosec
g3_fresh
g3_cfg reduce_motion=2
g3_srun g3secA0 "$PGROOT" "$G3SEQ,SE,w300,R,w300,R1,w600,sg3secA0-apps,R1,w600,q" \
    X7FE_FAKE_GAME='exit 0'
n0=$(g3_nsys g3secA0 1)
g3_ck "child mode: Home has one system fewer (psx blocked: $na, without: $n0)" \
	test "${na:-0}" -gt 0 -a "$((na + 1))" = "${n0:-x}"
g3_ck "child mode: the blocked game was never started, the others were" \
	sh -c "! grep -q 'launching .*sonic.smc' '$LOG/g3secA.err' &&
	       grep -q 'launching .*mario.smc' '$LOG/g3secA.err' &&
	       grep -q 'launching .*zelda.smc' '$LOG/g3secA.err'"
g3_ck "SELECT on Home asked for the PIN (the child-mode panel)" \
	grep -q 'pinpick lock child' "$LOG/g3secA.err"
g3_ck "the PIN turned child mode off: psx is back ($nb systems)" \
	test "${nb:-0}" = "$n0"
g3_ck "and the security file says so (child=0)" grep -qx 'child=0' "$LOG/g3secA.security"
g3_ck "child mode: L1 stays on Home (no Settings tab)" \
	sh -c "! grep -q '^x7fe: page ' '$LOG/g3secA.err'"
hm=$(awk '/launching/ { exit } /^x7fe: home [+-]/ { n++ } END { print n + 0 }' "$LOG/g3secA.err")
g3_ck "child mode: R1 stays on Home too (no app visible: no Apps tab; $hm Home moves of 2)" \
	test "$hm" -eq 2
g3_ck "no PIN, no child mode: every game starts (sonic too) and SELECT does nothing" \
	sh -c "grep -q 'launching .*sonic.smc' '$LOG/g3secA0.err' &&
	       ! grep -q 'pinpick' '$LOG/g3secA0.err'"
a=$(g3_at "$LOG/g3secA0.err" 'snapshot g3secA0-apps'); p=$(g3_at "$LOG/g3secA0.err" '^x7fe: page ')
g3_ck "no child mode: R1 goes to the Apps tab, empty as it is; R1 again to Settings ($a < $p)" \
	test "$a" -gt 0 -a "$p" -gt "$a"
g3_ck "and no security or playtime file is written" \
	test ! -e "$G3SEC/security" -a ! -e "$G3SEC/playtime"

echo "-- an app's id: the .app's, one string for the rules and the launch (M2)"
# A .app with no "--app <id>" token is known by its file's name, never by
# its display Name: the child-mode rule for "NotesApp" (the Name) must leave
# the app alone - it is not the app's id - so the tab shows it and A starts
# it. A launch that authorized the Name would refuse it here without a word
g3_fresh
g3_cfg reduce_motion=2
mkdir -p "$PGROOT/usr/share/x7game/apps"
printf 'Name=NotesApp\nOrder=10\nExec=--userapp demo\n' \
	>"$PGROOT/usr/share/x7game/apps/notesid.app"
g3_sec child=1 mode=block block_app=NotesApp
g3_srun g3secAppid "$PGROOT" "w300,R1,w600,A,w1500,q" X7FE_FAKE_GAME='exit 0'
g3_ck "an app blocked by its display Name is still started (its id is the file's name)" \
	grep -q 'launching app: ' "$LOG/g3secAppid.err"
# the same rule the other way: the file's name blocked, the app is not on
# the tab, so R1 has no app to go to and nothing starts
g3_fresh
g3_cfg reduce_motion=2
mkdir -p "$PGROOT/usr/share/x7game/apps"
printf 'Name=NotesApp\nOrder=10\nExec=--userapp demo\n' \
	>"$PGROOT/usr/share/x7game/apps/notesid.app"
g3_sec child=1 mode=block block_app=notesid
g3_srun g3secAppid2 "$PGROOT" "w300,R1,w600,A,w1500,q" X7FE_FAKE_GAME='exit 0'
g3_ck "an app blocked by its id is not started" \
	sh -c "! grep -q 'launching app: ' '$LOG/g3secAppid2.err'"

echo "-- the play time: counted, the limit's banner, the Time's-up save, the lock stays"
g3_fresh
g3_cfg reduce_motion=2
g3_sec child=1 limit_min=1
g3_play played_s=50	# 10 s of the minute left
G3ST=$PGROOT/share/saves-child/snes/mario.state10
# the game runs into the limit (10 s, the banner's 2 s, the save) and the
# lock is up; it stays - no waiting lifts it any more
g3_srun g3secB "$PGROOT" "w300,w500,A,w800,A,w16000,sg3sec-lock,w30000,sg3sec-mid,w32000,sg3sec-stayed,q" \
    X7FE_FAKE_GAME="$G3EMU"
GL=$PGROOT/run/game.log
cp "$GL" "$LOG/g3secB.game.log" 2>/dev/null
E=$LOG/g3secB.err
g3_ck "the game got X7_SAVE_PROFILE=child" grep -q 'start X7_SAVE_PROFILE=child' "$GL"
# (the first is due before the emulator listens: it is sent again until the
# emulator takes it)
g3_ck "the emulator's banner: 1 minute left at the start (10 s), then 0 at the limit" \
	sh -c "grep -q 'command: X7_OSD timer 1$' '$GL' &&
	       grep -q 'command: X7_OSD timer 0' '$GL'"
g3_ck "the Time's-up save went to slot 10, and its file is there" \
	sh -c "grep -q 'command: SAVE_STATE_SLOT 10' '$GL' && test -f '$G3ST'"
s=$(g3_at "$GL" 'SAVE_STATE_SLOT 10'); t=$(g3_at "$GL" 'SIGTERM #1')
g3_ck "then one SIGTERM, after the save (lines $s, $t of the game's log)" \
	sh -c "test $s -gt 0 -a $t -gt $s && ! grep -q 'SIGTERM #2' '$GL'"
g3_ck "the game ended well (status 0)" grep -q 'game over, status 0' "$E"
l=$(g3_at "$E" 'pinpick lock play'); m=$(g3_at "$E" 'snapshot g3sec-mid')
r=$(g3_at "$E" 'snapshot g3sec-stayed')
g3_ck "the lock screen came after the game (line $l)" test "$l" -gt 0
g3_ck "it stays: still up 30 s and 62 s on (lines $l < $m < $r), no rest lifts it" \
	sh -c "test $m -gt $l -a $r -gt $m && ! grep -q 'pinpick lock over' '$E'"
g3_ck "its line asks a parent to unlock, not a wait" \
	grep -q 'pinpick lock play: Ask a parent to unlock' "$E"
cp "$G3SEC/playtime" "$LOG/g3secB.playtime"

echo "-- the lock after the limit: the PIN starts a new day"
g3_fresh
g3_cfg reduce_motion=2
g3_sec child=1 limit_min=1
g3_play played_s=55
g3_srun g3secC "$PGROOT" "w300,w500,A,w800,A,w12000,sg3sec-lock2,$G3PIN,w800,A,w1500,w3000,q" \
    X7FE_FAKE_GAME="$G3EMU"
E=$LOG/g3secC.err
l=$(g3_at "$E" 'pinpick lock play'); d=$(g3_at "$E" 'toast New day')
g3_ck "the PIN on the lock: 'New day' (lines $l, $d)" test "$l" -gt 0 -a "$d" -gt "$l"
g3_ck "and the game starts again at once" \
	test "$(grep -c 'launching .*mario.smc' "$E")" -eq 2
c=$(g3_at "$E" 'toast Continuing where you left off')
g3_ck "the Time's-up resume comes with it (line $c)" test "$c" -gt "$d"
g3_ck "and the emulator was told to load slot 10" \
	grep -q 'command: LOAD_STATE_SLOT 10' "$PGROOT/run/game.log"
g3_ck "the resume is used up: the playtime file no longer holds it" \
	sh -c "test -f '$G3SEC/playtime' && ! grep -q '^resume_' '$G3SEC/playtime'"
g3_ck "the round starts from nothing (played_s $(sed -n 's/^played_s=//p' "$G3SEC/playtime"))" \
	test "$(sed -n 's/^played_s=//p' "$G3SEC/playtime")" -lt 10

# a "New day" the card does not take: the toast says so (the lock lifts for
# this run; the next start finds the old count)
g3_fresh
g3_sec child=1 limit_min=1
g3_play played_s=60
mkdir "$G3SEC/playtime.tmp"
g3_srun g3secC2 "$PGROOT" "w800,$G3PIN,w800,q"
rmdir "$G3SEC/playtime.tmp"
g3_ck "a 'New day' that could not be saved says so" \
	sh -c "grep -q 'toast Could not save the setting' '$LOG/g3secC2.err' &&
	       ! grep -q 'toast New day' '$LOG/g3secC2.err' &&
	       grep -qx 'played_s=60' '$G3SEC/playtime'"

echo "-- a PIN without child mode, and no PIN at all: no count, no banner, no profile"
for v in pin none; do
	g3_fresh
	g3_cfg reduce_motion=2
	if [ $v = pin ]; then
		g3_sec child=0 limit_min=1
		g3_play played_s=55
		cp "$G3SEC/playtime" "$G3SEC/playtime.was"
		toks="w300,$G3PIN,w500,A,w800,A,w9000,q"
	else
		g3_nosec
		toks="w300,A,w800,A,w9000,q"
	fi
	rm -f "$PGROOT/run/game.log"
	g3_srun g3secN$v "$PGROOT" "$toks" X7FE_FAKE_GAME="$G3EMU"
	g3_ck "$v: the game ran without X7_SAVE_PROFILE" \
		grep -q 'start X7_SAVE_PROFILE=(unset)' "$PGROOT/run/game.log"
	g3_ck "$v: nothing was said to the emulator, no lock came" \
		sh -c "! grep -qE 'to the emulator|pinpick lock play' '$LOG/g3secN$v.err'"
	if [ $v = pin ]; then
		g3_ck "$v: the playtime file is as it was" \
			cmp -s "$G3SEC/playtime" "$G3SEC/playtime.was"
	else
		g3_ck "$v: no playtime file" test ! -e "$G3SEC/playtime"
	fi
done

echo "-- the in-game menu: Native Menu only outside child mode"
for v in child none; do
	g3_fresh
	g3_cfg reduce_motion=2
	mkdir -p "$PGROOT/dev"
	truncate -s $((640 * 960 * 2)) "$PGROOT/dev/fb0"
	if [ $v = child ]; then
		g3_sec child=1
		toks="w300,w500"
	else
		g3_nosec
		toks="w300"
	fi
	rm -f "$PGROOT/run/game.log"
	# the seventh row: Native Menu with it, Exit Game without it (Reset is row 4)
	g3_srun g3secM$v "$PGROOT" "$toks,A,w800,A,w2500,FN,w500,D,D,D,D,D,D,A,w1500,q" \
	    X7FE_FAKE_GAME="$G3EMU"
	cp "$PGROOT/run/game.log" "$LOG/g3secM$v.game.log" 2>/dev/null
done
g3_ck "no child mode: the seventh row is Native Menu (MENU_TOGGLE sent)" \
	sh -c "grep -q 'command: MENU_TOGGLE' '$LOG/g3secMnone.game.log' &&
	       ! grep -q 'SIGTERM' '$LOG/g3secMnone.game.log'"
g3_ck "child mode: no Native Menu - the seventh row is Exit Game (one SIGTERM)" \
	sh -c "! grep -q 'MENU_TOGGLE' '$LOG/g3secMchild.game.log' &&
	       grep -q 'SIGTERM #1' '$LOG/g3secMchild.game.log'"

echo "-- the in-game menu: Reset asks first, then restarts the game in place"
# row 4 (three Downs from Continue) is Reset; No is selected on the question
for v in no yes; do
	g3_fresh
	g3_cfg reduce_motion=2
	mkdir -p "$PGROOT/dev"
	truncate -s $((640 * 960 * 2)) "$PGROOT/dev/fb0"
	g3_nosec
	rm -f "$PGROOT/run/game.log"
	keys="w300,A,w800,A,w2500,FN,w500,D,D,D,A,w300"
	# No is selected first: press A on it too, so the cancellation is real
	[ "$v" = no ] && keys="$keys,A"
	[ "$v" = yes ] && keys="$keys,D,A"
	g3_srun g3secReset$v "$PGROOT" "$keys,w1500,q" X7FE_FAKE_GAME="$G3EMU"
	cp "$PGROOT/run/game.log" "$LOG/g3secReset$v.game.log" 2>/dev/null
done
g3_ck "the menu has eight rows (Reset between Load and Cheats)" \
	grep -q 'x7fe: ingame menu rows=8' "$LOG/g3secResetyes.err"
g3_ck "No on Reset: back to the top menu, no command, no SIGTERM" \
	sh -c "grep -q 'x7fe: ingame page 0' '$LOG/g3secResetno.err' &&
	       ! grep -q 'RESET' '$LOG/g3secResetno.game.log' &&
	       ! grep -q 'SIGTERM' '$LOG/g3secResetno.game.log'"
g3_ck "Yes on Reset: RESET sent, no SIGTERM (the game keeps running)" \
	sh -c "grep -q 'command: RESET' '$LOG/g3secResetyes.game.log' &&
	       ! grep -q 'SIGTERM' '$LOG/g3secResetyes.game.log'"

echo "-- the in-game menu: Reset only for emulators that say they take it"
for v in psx4all other; do
	g3_fresh
	g3_cfg reduce_motion=2
	mkdir -p "$PGROOT/dev"
	truncate -s $((640 * 960 * 2)) "$PGROOT/dev/fb0"
	g3_nosec
	name=retroarch
	[ "$v" = psx4all ] && name=pcsx4all
	[ "$v" = other ] && name=some_other_core
	g3_srun g3secResetEmu$v "$PGROOT" "w300,A,w800,A,w2500,FN,w800,q" \
		X7FE_FAKE_GAME="$G3EMU" X7FE_EMU_NAME="$name"
done
g3_ck "pcsx4all reports Reset: eight rows, reset=1" \
	grep -q 'x7fe: ingame menu rows=8 app=0 port=0 reset=1' \
		"$LOG/g3secResetEmupsx4all.err"
g3_ck "an unknown emulator reports no Reset: seven rows, reset=0" \
	grep -q 'x7fe: ingame menu rows=7 app=0 port=0 reset=0' \
		"$LOG/g3secResetEmuother.err"

echo "-- the in-game menu: no Save and no Load for an emulator without states"
for v in states none; do
	g3_fresh
	g3_cfg reduce_motion=2
	mkdir -p "$PGROOT/dev"
	truncate -s $((640 * 960 * 2)) "$PGROOT/dev/fb0"
	g3_nosec
	rm -f "$PGROOT/run/game.log"
	no=
	[ "$v" = none ] && no=1
	# the second row, then its first: Save and slot 1 (the quick save), or
	# Reset and No
	g3_srun g3secStates$v "$PGROOT" \
		"w300,A,w800,A,w2500,FN,w800,D,A,w400,A,w800,q" \
		X7FE_FAKE_GAME="$G3EMU" X7FE_NO_STATES=$no
	cp "$PGROOT/run/game.log" "$LOG/g3secStates$v.game.log" 2>/dev/null
done
g3_ck "with states: eight rows, the second one saves (the control)" \
	sh -c "grep -q 'ingame menu rows=8 ' '$LOG/g3secStatesstates.err' &&
	       grep -q 'command: SAVE_STATE' '$LOG/g3secStatesstates.game.log'"
g3_ck "without: six rows, and nothing asks it for a state" \
	sh -c "grep -q 'ingame menu rows=6 ' '$LOG/g3secStatesnone.err' &&
	       grep -q '^start' '$LOG/g3secStatesnone.game.log' &&
	       ! grep -q '_STATE' '$LOG/g3secStatesnone.game.log'"

# A FN tap just after launch can beat the emulator's first write of
# /run/x7-emu.info. The player's own emulator name is then the only clue:
# pcsx4all is unambiguous (it takes RESET) and must still show the row,
# while a core name is not (RetroArch takes it too, but a different core
# may not) - that case waits for the file instead of guessing.
echo "-- the in-game menu: no info file yet, Reset only from pcsx4all's own name"
# psx's system emu is pcsx4all: without the file, its own name still earns
# the Reset row. snes is retroarch: the name is not enough, wait for the file.
for v in psx4all other; do
	g3_fresh
	g3_cfg reduce_motion=2
	mkdir -p "$PGROOT/dev"
	truncate -s $((640 * 960 * 2)) "$PGROOT/dev/fb0"
	g3_nosec
	keys="w300,A,w800,A,w2500,FN,w800,q"
	[ "$v" = psx4all ] && keys="w300,R,w500,A,w800,A,w2500,FN,w800,q"
	g3_srun g3secResetNoInfo$v "$PGROOT" "$keys" \
		X7FE_FAKE_GAME="$G3EMU" X7FE_NO_INFO=1
done
g3_ck "pcsx4all with no info file yet: eight rows, reset=1" \
	grep -q 'x7fe: ingame menu rows=8 app=0 port=0 reset=1' \
		"$LOG/g3secResetNoInfopsx4all.err"
g3_ck "retroarch with no info file yet: seven rows, reset=0" \
	grep -q 'x7fe: ingame menu rows=7 app=0 port=0 reset=0' \
		"$LOG/g3secResetNoInfoother.err"

echo "-- the in-game Controls page: FN + X (RetroArch's menu) only outside child mode"
for v in child none; do
	g3_fresh
	g3_cfg reduce_motion=2
	mkdir -p "$PGROOT/dev"
	truncate -s $((640 * 960 * 2)) "$PGROOT/dev/fb0"
	if [ $v = child ]; then
		g3_sec child=1
		toks="w300,w500"
	else
		g3_nosec
		toks="w300"
	fi
	# the sixth row is Controls either way (Native Menu comes after it)
	g3_srun g3secK$v "$PGROOT" "$toks,A,w800,A,w2500,FN,w500,D,D,D,D,D,A,w500,B,B,w800,q" \
	    X7FE_FAKE_GAME="$G3EMU"
done
g3_ck "no child mode: Controls lists FN + X and the other hotkeys" \
	sh -c "grep '^x7fe: controls:' '$LOG/g3secKnone.err' | grep -q '\[FN + X\].*\[FN + START\]'"
g3_ck "child mode: no FN + X; the other hotkeys stay" \
	sh -c "grep '^x7fe: controls:' '$LOG/g3secKchild.err' | grep -q '\[FN (tap)\] \[FN + START\]' &&
	       ! grep '^x7fe: controls:' '$LOG/g3secKchild.err' | grep -qF '[FN + X]'"

echo "-- the in-game menu's Load page: the Time's-up state has a row of its own"
g3_fresh
g3_cfg reduce_motion=2
mkdir -p "$PGROOT/dev" "$PGROOT/share/saves-child/snes"
truncate -s $((640 * 960 * 2)) "$PGROOT/dev/fb0"
g3_sec child=1
echo state >"$PGROOT/share/saves-child/snes/mario.state10"
rm -f "$PGROOT/run/game.log"
# no other state: Load opens on that row; A loads it
g3_srun g3secL "$PGROOT" "w300,w500,A,w800,A,w2500,FN,w500,D,D,A,w300,sg3sec-load,A,w1500,q" \
    X7FE_FAKE_GAME="$G3EMU"
cp "$PGROOT/run/game.log" "$LOG/g3secL.game.log" 2>/dev/null
g3_ck "Load: the 'Time's up' row is there and loads slot 10" \
	grep -q 'command: LOAD_STATE_SLOT 10' "$LOG/g3secL.game.log"

echo "-- B1: child mode turned on in Settings: Settings closes, Home is up"
g3_fresh
g3_cfg reduce_motion=2
g3_sec child=0
# a row's place (1 first) in a page's log line: g3_row <tag> <nth page> <title>
g3_row() {
	grep '^x7fe: page ' "$LOG/$1.err" | sed -n "$2p" | grep -o '\[[^]]*\]' |
		grep -n -x -F "[$3]" | cut -d: -f1 | head -1
}
g3_downs() { local i s=; for ((i = 1; i < ${1:-1}; i++)); do s+="D,w150,"; done; printf %s "$s"; }
# where Security is in Settings, and Child mode on the Security page
g3_srun g3secB1a "$PGROOT" "w300,$G3PIN,w500,R1,w600,R1,w800,q"
k=$(g3_row g3secB1a 1 Security)
g3_srun g3secB1b "$PGROOT" "w300,$G3PIN,w500,R1,w600,R1,w800,$(g3_downs "$k")A,w800,q"
j=$(g3_row g3secB1b 2 'Child mode')
# Child mode on (A, then "Turn on" on the question before it), then L1,
# R1 and a move of Home
g3_srun g3secB1 "$PGROOT" "w300,$G3PIN,w500,R1,w600,R1,w800,$(g3_downs "$k")A,w800,$(g3_downs "$j")A,w800,A,w800,L1,w600,R1,w600,R,w300,q"
E=$LOG/g3secB1.err
c=$(g3_at "$E" 'child mode on: Settings closed')
g3_ck "Security is row $k of Settings, Child mode row $j of it" test -n "$k" -a -n "$j"
g3_ck "the toggle turned child mode on (child=1)" grep -qx 'child=1' "$G3SEC/security"
g3_ck "Settings closed at once, Home is up (line $c)" test "$c" -gt 0
g3_ck "and stays: no Settings page after it, L1/R1 stay on Home, R moves Home" \
	test "$(g3_after "$E" "$c" '^x7fe: page ')" -eq 0 -a \
	     "$(g3_after "$E" "$c" '^x7fe: home [+]1')" -gt 0

echo "-- the USB debug shell closes with a first PIN and with child mode on"
# security.c's commit points call devopts_set(DEVOPT_USB_SHELL, 0): the
# devopts file (/boot/x7game/devopts under the test root) says
# usb_shell=off after both, though the card had it on (as 0.4.0-rc1 to
# 0.5.0-rc2 left some updated cards). The scripts' own refusal while child mode is on
# is tests/boot's t_childguard. The fake tree has boot/cubegm but no
# boot/x7game, and the write needs its folder.
g3_devopt() { printf 'usb_shell=%s\nboot_console=off\n' "$1" \
	>"$PGROOT/boot/x7game/devopts"; }

# a first PIN, set in Settings: the shell closes with it. Set PIN is the
# Security page's first row without a PIN (g3secU0's check); the wheel then
# goes as g3secU4's: 4 digits, 0000 entered twice
g3_fresh
mkdir -p "$PGROOT/boot/x7game"
g3_devopt on
g3_nosec
g3_srun g3secsh-set "$PGROOT" "w300,R1,w600,R1,w800,$(g3_downs "$k")A,w800,A,w800,A,w300,$G3PIN,$G3PIN,w900,q"
g3_ck "the wheel set the PIN (length 4, stored)" \
	sh -c "grep -q 'pinpick length 4' '$LOG/g3secsh-set.err' &&
	       grep -q 'pinpick PIN stored' '$LOG/g3secsh-set.err'"
g3_ck "the devopts file says usb_shell=off after the first PIN" \
	grep -qx 'usb_shell=off' "$PGROOT/boot/x7game/devopts"
g3_ck "and the run said so (x7fe: devopts usb_shell=off)" \
	grep -q 'x7fe: devopts usb_shell=off' "$LOG/g3secsh-set.err"

# child mode turned on with the PIN already there: sec_child_set's own call
# closes the shell (the B1 flow, to child=1). The start-up close is kept away
# (its one-time marker is there, as after any earlier close), so what turns
# the shell off can only be the toggle
g3_fresh
mkdir -p "$PGROOT/boot/x7game"
g3_devopt on
g3_sec child=0
printf 'off\n' > "$PGROOT/boot/x7game/usb-shell-off"
g3_srun g3secsh-child "$PGROOT" "w300,$G3PIN,w500,R1,w600,R1,w800,$(g3_downs "$k")A,w800,$(g3_downs "$j")A,w800,A,w1000,q"
g3_ck "child mode on (child=1) and the devopts file says usb_shell=off" \
	sh -c "grep -qx 'child=1' '$G3SEC/security' &&
	       grep -qx 'usb_shell=off' '$PGROOT/boot/x7game/devopts'"
g3_ck "...and the toggle closed it, not the start-up close (one devopts line in all)" \
	test "$(grep -c 'x7fe: devopts usb_shell=off' "$LOG/g3secsh-child.err")" = 1

# a card that already had a PIN at start-up and no marker (one made by an
# update, or the marker lost): the start-up closes the shell once and writes
# the marker beside the devopts file; a later start finds the marker and
# leaves the shell as it is (the toggle, which asks for the PIN, may open it)
g3_fresh
mkdir -p "$PGROOT/boot/x7game"
g3_devopt on
g3_sec child=0
g3_srun g3secsh-once "$PGROOT" "w300,q"
g3_ck "a PIN at start-up closes the shell once: devopts says off, the marker is there, the run said so" \
	sh -c "grep -qx 'usb_shell=off' '$PGROOT/boot/x7game/devopts' &&
	       test -e '$PGROOT/boot/x7game/usb-shell-off' &&
	       grep -q 'x7fe: devopts usb_shell=off' '$LOG/g3secsh-once.err'"
g3_devopt on	# the parent opened it again since (the toggle asks for the PIN)
g3_srun g3secsh-once2 "$PGROOT" "w300,q"
g3_ck "...and only once: with the marker there, the next start leaves the shell on (no devopts line)" \
	sh -c "grep -qx 'usb_shell=on' '$PGROOT/boot/x7game/devopts' &&
	       ! grep -q 'x7fe: devopts' '$LOG/g3secsh-once2.err'"

# the Developer options' USB shell switch: with a PIN it asks for it (the
# wheel over the page, syspage.c's dev_act), with none it turns straight away
g3_fresh
mkdir -p "$PGROOT/boot/x7game"
g3_devopt off
g3_cfg dev_options=1
g3_sec child=0
# the probe walks Settings > System > Developer options and notes the rows'
# places (as B1 notes Security's and Child mode's)
g3_srun g3secsh-pr "$PGROOT" "w300,$G3PIN,w500,R1,w600,R1,w800,$(g3_downs 9)A,w800,$(g3_downs 9)A,w800,q"
srow=$(g3_row g3secsh-pr 1 System)
drow=$(g3_row g3secsh-pr 2 'Developer options')
urow=$(g3_row g3secsh-pr 3 'USB debug shell')
g3_ck "Settings' System is row $srow, System's Developer options row $drow, the page's USB debug shell row $urow" \
	test "$srow" = 9 -a "$drow" = 9 -a "$urow" = 2
# with the PIN: the switch asks for it; backing out leaves the shell off
g3_srun g3secsh-off "$PGROOT" "w300,$G3PIN,w500,R1,w600,R1,w800,$(g3_downs "$srow")A,w800,$(g3_downs "$drow")A,w800,$(g3_downs "$urow")A,w800,B,w800,q"
g3_ck "the switch asked for the PIN (the wheel's page, its open said)" \
	sh -c "grep -q 'pinpick open verify' '$LOG/g3secsh-off.err' &&
	       grep -q '^x7fe: page USB debug shell:' '$LOG/g3secsh-off.err'"
g3_ck "and backing out leaves the devopts file's usb_shell=off" \
	grep -qx 'usb_shell=off' "$PGROOT/boot/x7game/devopts"
# with the PIN, entered right: the shell opens
g3_srun g3secsh-on "$PGROOT" "w300,$G3PIN,w500,R1,w600,R1,w800,$(g3_downs "$srow")A,w800,$(g3_downs "$drow")A,w800,$(g3_downs "$urow")A,w800,$G3PIN,w900,q"
g3_ck "the PIN matched (done ok=1) and the devopts file says usb_shell=on" \
	sh -c "grep -q 'pinpick done ok=1' '$LOG/g3secsh-on.err' &&
	       grep -qx 'usb_shell=on' '$PGROOT/boot/x7game/devopts'"
# with no PIN: no asking, the switch turns it straight away
g3_fresh
mkdir -p "$PGROOT/boot/x7game"
g3_devopt off
g3_cfg dev_options=1
g3_nosec
g3_srun g3secsh-nopin "$PGROOT" "w300,R1,w600,R1,w800,$(g3_downs "$srow")A,w800,$(g3_downs "$drow")A,w800,$(g3_downs "$urow")A,w800,q"
g3_ck "no PIN: the switch turns the shell on without asking (no pinpick at all)" \
	sh -c "grep -qx 'usb_shell=on' '$PGROOT/boot/x7game/devopts' &&
	       ! grep -q 'pinpick' '$LOG/g3secsh-nopin.err'"
# Delete Neo Geo cache: every fbalpha2012_neogeo_cache folder in saves/ and
# saves-<profile>/, at a system's top and under .folders/, goes; a link
# named so is not followed, and the saves beside stay
g3_fresh
g3_cfg dev_options=1
g3_nosec
for d in saves/neogeo saves/.folders/mame/kof saves-child/fbneo; do
	mkdir -p "$PGSHARE/$d/fbalpha2012_neogeo_cache"
	head -c 300000 /dev/zero >"$PGSHARE/$d/fbalpha2012_neogeo_cache/kof98.cache"
done
echo keep >"$PGSHARE/saves/neogeo/kof98.srm"
mkdir -p "$PGSHARE/saves/arcade" "$FE/g3neokeep"
echo keep >"$FE/g3neokeep/kof98.cache"
ln -s "$FE/g3neokeep" "$PGSHARE/saves/arcade/fbalpha2012_neogeo_cache"
g3_srun g3neo-pr "$PGROOT" "w300,R1,w600,R1,w800,$(g3_downs "$srow")A,w800,$(g3_downs "$drow")A,w800,q"
nrow=$(g3_row g3neo-pr 3 'Delete Neo Geo cache')
g3_srun g3neo "$PGROOT" "w300,R1,w600,R1,w800,$(g3_downs "$srow")A,w800,$(g3_downs "$drow")A,w800,$(g3_downs "$nrow")A,w1200,q"
g3_ck "Delete Neo Geo cache (row $nrow): the three cache folders went, the save and the link's target stayed" \
	sh -c "test -n '$nrow' &&
	       grep -q 'x7fe: neo geo cache: 3 folders' '$LOG/g3neo.err' &&
	       grep -q 'x7fe: toast Neo Geo cache deleted: 1 MB' '$LOG/g3neo.err' &&
	       ! test -e '$PGSHARE/saves/neogeo/fbalpha2012_neogeo_cache' &&
	       ! test -e '$PGSHARE/saves/.folders/mame/kof/fbalpha2012_neogeo_cache' &&
	       ! test -e '$PGSHARE/saves-child/fbneo/fbalpha2012_neogeo_cache' &&
	       test -f '$PGSHARE/saves/neogeo/kof98.srm' &&
	       test -f '$FE/g3neokeep/kof98.cache'"
g3_srun g3neo2 "$PGROOT" "w300,R1,w600,R1,w800,$(g3_downs "$srow")A,w800,$(g3_downs "$drow")A,w800,$(g3_downs "$nrow")A,w1200,q"
g3_ck "and again: there is none to delete" \
	grep -q 'x7fe: toast There is no Neo Geo cache to delete' "$LOG/g3neo2.err"
rm -rf "$FE/g3neokeep"
unset srow drow urow nrow

echo "-- re-review: the recovery, the temp file, the emulators' rows, the unreadable file"
# the Security page's rows, its Apps page and its review list, with three
# apps on the card (the two built-in emulators and one other)
g3_apps() {
	mkdir -p "$PGROOT/usr/share/x7game/apps"
	printf 'Name=RetroArch\nExec=--app retroarch\n' >"$PGROOT/usr/share/x7game/apps/retroarch.app"
	printf 'Name=PCSX4All\nExec=--app pcsx4all\n' >"$PGROOT/usr/share/x7game/apps/pcsx4all.app"
	printf 'Name=Demo\nExec=--app demo\n' >"$PGROOT/usr/share/x7game/apps/demo.app"
}
G3SECP="w300,$G3PIN,w500,R1,w600,R1,w800,$(g3_downs "$k")A,w800"
g3_fresh
g3_apps
g3_sec child=0 mode=block
# a stale temp file beside a file that reads fine (a crash's leftover)
cp "$G3SEC/security" "$G3SEC/security.tmp"
g3_srun g3secR1 "$PGROOT" "$G3SECP,q"
ga=$(g3_row g3secR1 2 Apps); gg=$(g3_row g3secR1 2 Games)
g3_ck "the boot deleted the stale security.tmp beside a good file" \
	test ! -e "$G3SEC/security.tmp"
g3_ck "the Security page ends with 'Forgot the PIN?' and the files to delete" \
	sh -c "grep '^x7fe: page Security:' '$LOG/g3secR1.err' |
	       grep -qF '[Forgot the PIN?] [Delete the security files in X7GAME/x7game on a PC.]'"
# A on every row of the Apps page: the emulators' switches are inert
g3_srun g3secR2 "$PGROOT" "$G3SECP,$(g3_downs "$ga")A,w800,A,w300,D,w150,A,w300,D,w150,A,w300,q"
g3_ck "Apps: RetroArch and PCSX4All cannot be switched (greyed), Demo can" \
	sh -c "! grep -qE '^block_app=(retroarch|pcsx4all)$' '$G3SEC/security' &&
	       grep -qx 'block_app=demo' '$G3SEC/security'"
g3_sec child=0 mode=block
g3_srun g3secR3 "$PGROOT" "$G3SECP,$(g3_downs "$gg")A,w800,q"
g3_ck "the review list (child mode off) lists Demo, not the two emulators" \
	sh -c "grep '^x7fe: page ' '$LOG/g3secR3.err' | sed -n 3p | grep -qF '[Demo]' &&
	       ! grep '^x7fe: page ' '$LOG/g3secR3.err' | sed -n 3p | grep -qE '\[(RetroArch|PCSX4All)\]'"
# child mode on, its save refused: it stays off, the page stays, a toast
g3_sec child=0
mkdir "$G3SEC/security.tmp"
g3_srun g3secR4 "$PGROOT" "$G3SECP,$(g3_downs "$j")A,w800,A,w800,q"
rmdir "$G3SEC/security.tmp"
g3_ck "child mode on, not saved: off again, Settings stays, the toast says it" \
	sh -c "grep -q 'toast Could not save the setting' '$LOG/g3secR4.err' &&
	       ! grep -q 'child mode on: Settings closed' '$LOG/g3secR4.err' &&
	       grep -qx 'child=0' '$G3SEC/security'"
# x7-launch's exit 6: the app is one child mode never offers
g3_fresh
g3_apps
g3_nosec
g3_srun g3secR5 "$PGROOT" "w300,R1,w600,A,w2000,q" X7FE_FAKE_GAME='exit 6'
g3_ck "an app x7-launch refuses (exit 6): 'Not available in child mode'" \
	grep -q 'toast Not available in child mode' "$LOG/g3secR5.err"
# a security file that cannot be read at all: the boot lock says so, no
# wheel, no "wrong PIN"
if [ "$(id -u)" != 0 ]; then
	g3_fresh
	g3_sec child=0
	chmod 000 "$G3SEC/security"
	g3_srun g3secR6 "$PGROOT" "w300,$G3PIN,w500,sg3sec-unreadable,q"
	chmod 600 "$G3SEC/security"
	g3_ck "unreadable file: the boot lock says it could not be read, takes no PIN" \
		sh -c "grep -q 'pinpick lock: the security file could not be read' '$LOG/g3secR6.err' &&
		       ! grep -q 'pinpick wrong PIN' '$LOG/g3secR6.err' &&
		       ! grep -q 'pinpick lock over' '$LOG/g3secR6.err'"
else
	echo "note: the unreadable-file check skipped (root reads any file)"
fi

echo "-- Play time: 1 min, to try the limit out, only with the Developer options"
pl=$(g3_row g3secR1 2 'Play time')
# g3_lim <tag> <n>: the nth Play time list the run opened, then the limit set
g3_lim() {
	grep '^x7fe: page Play time:' "$LOG/$1.err" | sed -n "$2s/^[^[]*//p"
	sed -n 's/^limit_min=//p' "$G3SEC/security"
}
lim6='[Off] [30 min] [1 h] [1 h 30] [2 h] [3 h]'
# the last entry of the list picked, from Off
toks="$G3SECP,$(g3_downs "$pl")A,w800,$(g3_downs 7)A,w800"
g3_fresh
g3_sec child=0 limit_min=0
g3_srun g3secT1 "$PGROOT" "$toks,q"
g3_ck "Developer options off: the list ends with 3 h" \
	test "$(g3_lim g3secT1 1)" = "$lim6"$'\n180'
g3_cfg dev_options=1
g3_sec child=0 limit_min=0
g3_srun g3secT2 "$PGROOT" "$toks,q"
g3_ck "on: 1 min is the last one, and it is set (limit_min=1)" \
	test "$(g3_lim g3secT2 1)" = "$lim6 [1 min]"$'\n1'
# the options off again: 1 min is still the one that shows (Up from it is
# 3 h), and gone from the list once another is picked
g3_fresh
g3_sec child=0 limit_min=1
g3_srun g3secT3 "$PGROOT" "$G3SECP,$(g3_downs "$pl")A,w800,U,w150,A,w800,A,w800,q"
g3_ck "off again with 1 min set: listed and chosen, until another is picked" \
	test "$(g3_lim g3secT3 1)/$(g3_lim g3secT3 2)" = "$lim6 [1 min]"$'\n180/'"$lim6"$'\n180'
unset pl lim6 toks

echo "-- the start-up lock is a switch of its own; a PIN made for child mode leaves it off"
# the Security page's rows with a PIN (g3secR1) and without one
lr=$(g3_row g3secR1 2 'Lock at start-up'); rp=$(g3_row g3secR1 2 'Remove PIN')
# a PIN removal whose save is refused: the toast says so, the card is not
# written, and the session keeps the PIN - the page is built again from
# what survived (it still offers Change PIN, not Set PIN)
g3_sec child=0
g3_fresh
mkdir "$G3SEC/security.tmp"
g3_srun g3secR7 "$PGROOT" "$G3SECP,$(g3_downs "$rp")A,w800,R,w150,A,w800,$G3PIN,w1200,U,w150,U,w150,U,w150,U,w150,U,w150,U,w150,A,w800,q"
rmdir "$G3SEC/security.tmp"
g3_ck "a PIN removal that could not be saved says so and leaves the card as it was" \
	sh -c "grep -q 'toast Could not save the setting' '$LOG/g3secR7.err' &&
	       grep -q '^pin_hash=' '$G3SEC/security' &&
	       grep -qx 'child=0' '$G3SEC/security'"
g3_ck "the session kept the PIN ('Change PIN' opens, not 'Set PIN')" \
	sh -c "grep -q 'pinpick open change' '$LOG/g3secR7.err' &&
	       ! grep -q 'pinpick open set' '$LOG/g3secR7.err'"
g3_fresh
g3_nosec
g3_srun g3secU0 "$PGROOT" "w300,R1,w600,R1,w800,$(g3_downs "$k")A,w800,q"
sp=$(g3_row g3secU0 2 'Set PIN'); jn=$(g3_row g3secU0 2 'Child mode')
g3_ck "the rows: no PIN 'Set PIN' $sp, Child mode $jn; a PIN: Remove PIN $rp, Lock at start-up $lr" \
	sh -c "test -n '$sp' -a -n '$jn' -a -n '$rp' -a -n '$lr' &&
	       grep '^x7fe: page Security:' '$LOG/g3secU0.err' | head -1 |
	       grep -qF '[Set PIN] [Lock at start-up] [Child mode]' &&
	       ! grep -h '^x7fe: page ' '$LOG/g3secU0.err' '$LOG/g3secR1.err' |
	        grep -qF '[Device lock]'"
# an older file (a PIN, no boot_lock line): the start-up lock, as before
g3_fresh
g3_sec child=0
g3_srun g3secUo "$PGROOT" "w800,R,w300,q"
g3_ck "a file from before the switch (a PIN, no boot_lock line): the start-up lock" \
	sh -c "! grep -q '^boot_lock' '$G3SEC/security' &&
	       grep -q 'pinpick lock boot' '$LOG/g3secUo.err' &&
	       test \$(grep -c '^x7fe: home [+-]' '$LOG/g3secUo.err') -eq 0"
# boot_lock=0, child mode off: the console starts open, Home is up
g3_fresh
g3_sec child=0 boot_lock=0
g3_srun g3secU1 "$PGROOT" "w800,R,w300,q"
g3_ck "Lock at start-up off: no PIN at the start, Home is up" \
	sh -c "! grep -q 'pinpick lock' '$LOG/g3secU1.err' &&
	       test \$(grep -c '^x7fe: home [+-]' '$LOG/g3secU1.err') -ge 1"
# boot_lock=0 in child mode: SELECT + the PIN still leaves it; the next
# start is still open
g3_sec child=1 boot_lock=0
g3_srun g3secU2 "$PGROOT" "w800,SE,w300,$G3PIN,w800,R,w300,q"
g3_srun g3secU2b "$PGROOT" "w800,R,w300,q"
g3_ck "Lock at start-up off: child mode is left with the PIN (child=0, boot_lock=0 kept)" \
	sh -c "grep -q 'pinpick lock child' '$LOG/g3secU2.err' &&
	       grep -qx 'child=0' '$G3SEC/security' &&
	       grep -qx 'boot_lock=0' '$G3SEC/security' &&
	       grep -q '^pin_hash=' '$G3SEC/security'"
g3_ck "and the next start is open again (no PIN)" \
	sh -c "! grep -q 'pinpick lock' '$LOG/g3secU2b.err' &&
	       test \$(grep -c '^x7fe: home [+-]' '$LOG/g3secU2b.err') -ge 1"
# child mode turned on without a PIN (the slides on): the wheel makes one
# (4 digits, twice), then the question, Turn on
g3_fresh
g3_nosec
g3_srun g3secU3 "$PGROOT" "w300,R1,w600,R1,w800,$(g3_downs "$k")A,w800,$(g3_downs "$jn")A,w800,A,w300,$G3PIN,$G3PIN,w900,A,w900,q"
E=$LOG/g3secU3.err
s=$(g3_at "$E" 'pinpick PIN stored'); a=$(g3_at "$E" '^x7fe: page Child mode:')
c=$(g3_at "$E" 'child mode on: Settings closed')
g3_ck "child mode without a PIN: the PIN first, then the question ($s < $a < $c)" \
	test "$s" -gt 0 -a "$a" -gt "$s" -a "$c" -gt "$a"
g3_ck "the PIN made for child mode leaves Lock at start-up off (boot_lock=0, child=1)" \
	sh -c "grep -q '^pin_hash=' '$G3SEC/security' &&
	       grep -qx 'boot_lock=0' '$G3SEC/security' &&
	       grep -qx 'child=1' '$G3SEC/security'"
# Set PIN: the start-up lock on, and the next start asks
g3_fresh
g3_nosec
g3_srun g3secU4 "$PGROOT" "w300,R1,w600,R1,w800,$(g3_downs "$k")A,w800,$(g3_downs "$sp")A,w800,A,w300,$G3PIN,$G3PIN,w900,q"
g3_srun g3secU4b "$PGROOT" "w800,R,w300,q"
g3_ck "Set PIN: Lock at start-up on (boot_lock=1), child mode off" \
	sh -c "grep -q '^pin_hash=' '$G3SEC/security' &&
	       grep -qx 'boot_lock=1' '$G3SEC/security' &&
	       grep -qx 'child=0' '$G3SEC/security'"
g3_ck "and the next start asks for the PIN" grep -q 'pinpick lock boot' "$LOG/g3secU4b.err"
# Lock at start-up on with no PIN (the switch is active): Set PIN's steps,
# the lock on once the PIN is confirmed; backing out leaves no PIN
lr0=$(g3_row g3secU0 2 'Lock at start-up')
g3_fresh
g3_nosec
g3_srun g3secUa "$PGROOT" "w300,R1,w600,R1,w800,$(g3_downs "$k")A,w800,$(g3_downs "$lr0")A,w800,A,w300,$G3PIN,$G3PIN,w900,q"
g3_ck "Lock at start-up on without a PIN: Set PIN's wheel, then the PIN and the lock (boot_lock=1)" \
	sh -c "grep -q 'pinpick open set' '$LOG/g3secUa.err' &&
	       grep -q '^pin_hash=' '$G3SEC/security' &&
	       grep -qx 'boot_lock=1' '$G3SEC/security' &&
	       grep -qx 'child=0' '$G3SEC/security'"
g3_fresh
g3_nosec
g3_srun g3secUb "$PGROOT" "w300,R1,w600,R1,w800,$(g3_downs "$k")A,w800,$(g3_downs "$lr0")A,w800,B,w800,q"
g3_ck "and backed out: no PIN, the lock off (no PIN in the file)" \
	sh -c "grep -q 'pinpick open set' '$LOG/g3secUb.err' &&
	       { test ! -e '$G3SEC/security' || ! grep -q '^pin_hash=' '$G3SEC/security'; }"
unset lr0
# Lock at start-up off asks for the PIN; on does not
g3_sec child=0
g3_srun g3secU5 "$PGROOT" "$G3SECP,$(g3_downs "$lr")A,w800,$G3PIN,w900,q"
g3_ck "Lock at start-up off: the PIN wheel first, then boot_lock=0 (the PIN kept)" \
	sh -c "grep -q 'pinpick open verify' '$LOG/g3secU5.err' &&
	       grep -qx 'boot_lock=0' '$G3SEC/security' &&
	       grep -q '^pin_hash=' '$G3SEC/security'"
g3_srun g3secU6 "$PGROOT" "w300,R1,w600,R1,w800,$(g3_downs "$k")A,w800,$(g3_downs "$lr")A,w800,q"
g3_ck "Lock at start-up on: no PIN asked (it only adds the lock), boot_lock=1" \
	sh -c "! grep -q 'pinpick open' '$LOG/g3secU6.err' &&
	       grep -qx 'boot_lock=1' '$G3SEC/security'"
# Remove PIN: the question says child mode goes too, then the PIN
g3_sec child=0 boot_lock=1
g3_srun g3secU7 "$PGROOT" "$G3SECP,$(g3_downs "$rp")A,w800,R,w150,A,w800,$G3PIN,w900,q"
g3_ck "Remove PIN: its question, then the PIN; the PIN, child mode and the lock go" \
	sh -c "grep -q 'security ask Remove the PIN?: yes' '$LOG/g3secU7.err' &&
	       grep -q 'pinpick open verify' '$LOG/g3secU7.err' &&
	       ! grep -q '^pin_hash=' '$G3SEC/security' &&
	       grep -qx 'child=0' '$G3SEC/security' &&
	       grep -qx 'boot_lock=0' '$G3SEC/security'"
# the question before child mode: Cancel (and B) leave it off
for v in cancel back; do
	g3_sec child=0
	case $v in
	cancel) toks="L,w150,A,w800" ;;
	back) toks="B,w800" ;;
	esac
	g3_srun g3secU8$v "$PGROOT" "$G3SECP,$(g3_downs "$j")A,w800,${toks},q"
	g3_ck "the question before child mode ($v): it was up, child mode stays off" \
		sh -c "grep -q '^x7fe: page Child mode:' '$LOG/g3secU8$v.err' &&
		       ! grep -q 'child mode on: Settings closed' '$LOG/g3secU8$v.err' &&
		       grep -qx 'child=0' '$G3SEC/security'"
done
# an unreadable file: its lock, whatever boot_lock it held
if [ "$(id -u)" != 0 ]; then
	g3_sec child=0 boot_lock=0
	chmod 000 "$G3SEC/security"
	g3_srun g3secU9 "$PGROOT" "w800,R,w300,q"
	chmod 600 "$G3SEC/security"
	g3_ck "unreadable (boot_lock=0 inside): the 'could not be read' lock as before" \
		sh -c "grep -q 'pinpick lock: the security file could not be read' '$LOG/g3secU9.err' &&
		       test \$(grep -c '^x7fe: home [+-]' '$LOG/g3secU9.err') -eq 0"
fi
unset lr rp sp jn
unset ga gg G3SECP

echo "-- the start-up: no PIN in child mode (owner's decision), the lock otherwise"
g3_home_moves() { grep -c '^x7fe: home [+-]' "$LOG/$1.err"; }
# child mode on: two starts in a row, straight to Home both times
g3_fresh
g3_sec child=1
g3_srun g3secS1 "$PGROOT" "w800,R,w300,q"
g3_srun g3secS1b "$PGROOT" "w800,R,w300,q"
g3_ck "child mode on: the start asks no PIN, Home is up (and again after a restart)" \
	sh -c "! grep -q 'pinpick lock' '$LOG/g3secS1.err' &&
	       ! grep -q 'pinpick lock' '$LOG/g3secS1b.err' &&
	       test \$(grep -c '^x7fe: home [+-]' '$LOG/g3secS1.err') -ge 1 &&
	       test \$(grep -c '^x7fe: home [+-]' '$LOG/g3secS1b.err') -ge 1"
# child mode off with a PIN: the start-up lock, as before
g3_sec child=0
g3_srun g3secS2 "$PGROOT" "w800,R,w300,q"
g3_ck "child mode off + PIN: the start-up PIN lock as before (R moves the wheel, not Home)" \
	sh -c "grep -q 'pinpick lock boot' '$LOG/g3secS2.err' &&
	       test $(g3_home_moves g3secS2) -eq 0"
# child mode on, the allowance used up: the play-time lock at once
g3_sec child=1 limit_min=1
g3_play played_s=60
g3_srun g3secS3 "$PGROOT" "w800,R,w300,sg3sec-boot-used-up,q"
g3_ck "child mode on, allowance used up: the start shows the play-time lock, no PIN" \
	sh -c "grep -q 'pinpick lock play' '$LOG/g3secS3.err' &&
	       ! grep -q 'pinpick lock boot' '$LOG/g3secS3.err' &&
	       test $(g3_home_moves g3secS3) -eq 0"
# the lock stays across the wait however long the screen is up; the old
# rest keys on the card (a file from before the lock stopped lifting
# itself) are parsed and ignored - the used-up allowance is what answers.
# The quit flush writes the card (an allowance in force writes even when
# nothing was counted): played_s as it was, and the rewrite drops the dead
# rest keys - so the check asks for played_s, not for the file's bytes
g3_sec child=1 limit_min=1
g3_play played_s=60 rest_s=50 rest_need_s=60
g3_srun g3secS4 "$PGROOT" "w800,sg3sec-stay-a,w6000,sg3sec-stay-b,w6000,sg3sec-stay-c,q"
E=$LOG/g3secS4.err
l=$(g3_at "$E" 'pinpick lock play'); m=$(g3_at "$E" 'snapshot g3sec-stay-b')
r=$(g3_at "$E" 'snapshot g3sec-stay-c')
g3_ck "a used-up allowance at the restart: the lock (line $l), still up 7 s and 13 s on (lines $l < $m < $r), no rest lifts it" \
	sh -c "test $l -gt 0 -a $m -gt $l -a $r -gt $m &&
	       ! grep -q 'pinpick lock over' '$E'"
g3_ck "and the old rest keys change nothing: no Home, the lock stays, played_s unchanged" \
	sh -c "test $(g3_home_moves g3secS4) -eq 0 &&
	       ! grep -q 'pinpick lock over' '$E' &&
	       grep -qx 'played_s=60' '$G3SEC/playtime'"
# an unreadable file in child mode: the "could not be read" lock still
# (child mode cannot be known)
if [ "$(id -u)" != 0 ]; then
	g3_sec child=1
	chmod 000 "$G3SEC/security"
	g3_srun g3secS5 "$PGROOT" "w800,R,w300,q"
	chmod 600 "$G3SEC/security"
	g3_ck "child mode on but the file unreadable: the 'could not be read' lock" \
		sh -c "grep -q 'pinpick lock: the security file could not be read' '$LOG/g3secS5.err' &&
		       test $(g3_home_moves g3secS5) -eq 0"
fi
# a damaged file in child mode: no lock to wait for, the toast at once
g3_sec child=1
printf 'pin_iters=999999999\n' >>"$G3SEC/security"
g3_srun g3secS6 "$PGROOT" "w1500,q"
g3_ck "child mode on, a damaged file: no lock, the 'could not be read' toast shows" \
	sh -c "grep -q 'toast Security settings could not be read' '$LOG/g3secS6.err' &&
	       ! grep -q 'pinpick lock' '$LOG/g3secS6.err'"
# the 30 s cadence: the frontend dies 33 s into a game (a power cut, as
# far as the card knows: no stop, no shutdown): the card has 30 s
g3_fresh
g3_sec child=1 limit_min=10
rm -f "$G3SEC/playtime"
env X7FE_ROOT="$PGROOT" X7FE_OUT="$OUT" ASAN_OPTIONS=detect_leaks=0:handle_abort=0 \
    X7FE_SCRIPT="w300,w500,A,w800,A,w33000,!abort" \
    X7FE_FAKE_GAME="echo \$\$ >'$PGROOT/run/g3flush.pid'; exec sleep 90" \
    "$G3SECBIN" >"$LOG/g3secS7.out" 2>"$LOG/g3secS7.err"
[ -s "$PGROOT/run/g3flush.pid" ] && kill "$(cat "$PGROOT/run/g3flush.pid")" 2>/dev/null
ps7=$(sed -n 's/^played_s=//p' "$G3SEC/playtime" 2>/dev/null)
g3_ck "the play count is on the card every 30 s: cut 33 s into a game, $ps7 s kept (30)" \
	test "${ps7:-0}" -ge 30 -a "${ps7:-0}" -le 33
unset l m o r ps7

echo "-- play-time fairness: the FN menu and standby are no play; idle stops the count"
# the virtual time (ms) of the first line matching: g3_tof <tag> <pattern>
g3_tof() {
	sed -nE "s/^x7fe: t=([0-9]+) ms: .*$2.*/\\1/p" "$LOG/$1.err" | head -1
}
g3_fnt() {	# a tree for the in-game menu, child mode on, 20 s left
	g3_fresh
	g3_cfg reduce_motion=2
	mkdir -p "$PGROOT/dev"
	truncate -s $((640 * 960 * 2)) "$PGROOT/dev/fb0"
	g3_sec child=1 limit_min=1
	g3_play "played_s=$1"
	rm -f "$PGROOT/run/game.log"
}
# the reference: 20 s of play left, played straight through
g3_fnt 40
g3_srun g3secP0 "$PGROOT" "w300,w500,A,w800,A,w26000,q" X7FE_FAKE_GAME="$G3EMU"
# the same with 3 s of play, the FN menu up 8 s, then Continue
g3_fnt 40
g3_srun g3secP1 "$PGROOT" "w300,w500,A,w800,A,w3000,FN,w8000,B,w26000,q" X7FE_FAKE_GAME="$G3EMU"
# the same with standby (x7-hwmon's state file) for 8 s instead
g3_fnt 40
g3_srun g3secP2 "$PGROOT" "w300,w500,A,w800,A,w3000,Wstate=standby=1,w8000,Wstate=standby=0,w26000,q" \
    X7FE_FAKE_GAME="$G3EMU"
for v in 0 1 2; do
	a=$(g3_tof g3secP$v 'launching'); b=$(g3_tof g3secP$v 'to the emulator: X7_OSD timer 0')
	eval "g3lim$v=\$(( ${b:-0} - ${a:-0} ))"
done
g3_ck "straight play: the limit 20 s of play after the launch ($g3lim0 ms)" \
	test "$g3lim0" -ge 19000 -a "$g3lim0" -le 23000
g3_ck "an 8 s FN menu stay adds no play: the limit 8 s later ($g3lim1 ms)" \
	test "$g3lim1" -ge $((g3lim0 + 7000)) -a "$g3lim1" -le $((g3lim0 + 10000))
g3_ck "8 s of standby in a game adds no play: the limit 8 s later ($g3lim2 ms)" \
	test "$g3lim2" -ge $((g3lim0 + 7000)) -a "$g3lim2" -le $((g3lim0 + 10000))
g3_ck "after the menu and after standby the limit still comes: the Time's-up save, the lock" \
	sh -c "grep -q 'pinpick lock play' '$LOG/g3secP1.err' &&
	       grep -q 'pinpick lock play' '$LOG/g3secP2.err' &&
	       grep -q 'to the emulator: SAVE_STATE_SLOT 10' '$LOG/g3secP1.err' &&
	       grep -q 'to the emulator: SAVE_STATE_SLOT 10' '$LOG/g3secP2.err'"
# the 2-minute banner after a menu stay: 125 s left of a 3 min allowance,
# 1 s of play, the menu 10 s: the banner at about 5 s of play, 15 s in
g3_fnt 55
g3_sec child=1 limit_min=3
g3_play played_s=55
g3_srun g3secP3 "$PGROOT" "w300,w500,A,w800,A,w1000,FN,w10000,B,w8000,q" X7FE_FAKE_GAME="$G3EMU"
a=$(g3_tof g3secP3 'launching'); b=$(g3_tof g3secP3 'to the emulator: X7_OSD timer 2')
g3w=$(( ${b:-0} - ${a:-0} ))
g3_ck "the 2-minute banner after a 10 s menu stay: at 5 s of play, $g3w ms after the launch (about 15000)" \
	test "$g3w" -ge 14000 -a "$g3w" -le 17500
# standby while the lock is up is no rest any more: the console may sleep
# as long as it likes, the lock stays until the parent's "New day"
g3_fresh
g3_sec child=1 limit_min=2
g3_play played_s=120
g3_srun g3secP4 "$PGROOT" "w800,Wstate=standby=1,w125000,Wstate=standby=0,w800,sg3sec-woke,q"
E=$LOG/g3secP4.err
w=$(g3_at "$E" 'standby woke'); sp4=$(g3_at "$E" 'snapshot g3sec-woke')
g3_ck "standby is no rest: 125 s of it with the lock up, the lock is still up after the wake (lines $w < $sp4)" \
	sh -c "test $w -gt 0 -a $sp4 -gt $w && ! grep -q 'pinpick lock over' '$E' &&
	       test $(g3_home_moves g3secP4) -eq 0"
g3_ck "the lock screen's line is about the parent, not a rest" \
	grep -q 'pinpick lock play: Ask a parent to unlock' "$E"
# idle in a game: with no press for 180 s the count stops until the next
# press. The last press before the long wait is the A at w800 (a plain
# game key is a press, as the device counts every EV_KEY value 1), so the
# count runs on to about 181 s of the 190 s wait and stops there; FN opens
# the menu (a press, the count held while it is up), B closes it (a press
# too) and the window starts anew, 15 s more count: 195 s in all. The same
# run without the pause keeps 205 s; a count that never resumed after the
# menu would keep 180
g3_fresh
g3_cfg reduce_motion=2
mkdir -p "$PGROOT/dev"
truncate -s $((640 * 960 * 2)) "$PGROOT/dev/fb0"
g3_sec child=1 limit_min=10
g3_play played_s=0
rm -f "$PGROOT/run/game.log"
g3_srun g3secP5 "$PGROOT" "w300,w500,A,w800,A,w190000,FN,B,w15000,q" \
    X7FE_FAKE_GAME="$G3EMU"
ps5=$(sed -n 's/^played_s=//p' "$G3SEC/playtime" 2>/dev/null)
g3_ck "idle in a game pauses the count: 180 s to the stop, +15 s after the press - $ps5 s kept (about 195)" \
	test "${ps5:-0}" -ge 192 -a "${ps5:-0}" -le 198
g3_ck "and the pause did not reach the limit: no lock came" \
	sh -c "! grep -q 'pinpick lock play' '$LOG/g3secP5.err'"
# a plain game key is a press too - the device path counts every EV_KEY
# value 1 (and the sticks and triggers past their deadzone) - so after the
# idle stop the next A, with no menu and no FN, opens a new window from its
# own moment: g3secP5's shape without the FN/B. About 181 s to the stop
# (from the A at w800), 10 s of it idle, 15 s more after the A: 195 s in
# all. Without the plain keys counted, the stop is never lifted and the run
# keeps 180
g3_fresh
g3_cfg reduce_motion=2
mkdir -p "$PGROOT/dev"
truncate -s $((640 * 960 * 2)) "$PGROOT/dev/fb0"
g3_sec child=1 limit_min=10
g3_play played_s=0
rm -f "$PGROOT/run/game.log"
g3_srun g3secP6 "$PGROOT" "w300,w500,A,w800,A,w190000,A,w15000,q" \
    X7FE_FAKE_GAME="$G3EMU"
ps6=$(sed -n 's/^played_s=//p' "$G3SEC/playtime" 2>/dev/null)
g3_ck "a plain game key resumes the count after the idle stop: $ps6 s kept (about 195)" \
	test "${ps6:-0}" -ge 192 -a "${ps6:-0}" -le 198
g3_ck "and the resumed count stayed under the limit: no lock came" \
	sh -c "! grep -q 'pinpick lock play' '$LOG/g3secP6.err'"
g3_ck "the Security page's line under Play time is about what counts" \
	grep -qF '[Play time] [Only time in games and apps counts]' "$LOG/g3secR1.err"
unset a b v w sp4 ps5 ps6 g3lim0 g3lim1 g3lim2 g3w

echo "-- SF1: the text game list follows the start-up lock (and child mode)"
# opened like a normal start: no PIN, or a PIN with Lock at start-up off;
# refused: the lock on (an older file's PIN, or boot_lock=1), child mode
# on (with the lock off too), a file that cannot be read
g3sf1="none pinoff pin pinon child"
[ "$(id -u)" != 0 ] && g3sf1="$g3sf1 unreadable"
for v in $g3sf1; do
	g3_fresh
	rm -rf "$PGROOT/usr/share/x7game/frontend/models"	# to_browser()
	case $v in
	none) g3_nosec ;;
	pinoff) g3_sec child=0 boot_lock=0 ;;
	pin) g3_sec child=0 ;;
	pinon) g3_sec child=0 boot_lock=1 ;;
	child) g3_sec child=1 boot_lock=0 ;;
	unreadable) g3_sec child=0 boot_lock=0
		chmod 000 "$G3SEC/security" ;;
	esac
	env X7FE_ROOT="$PGROOT" X7FE_OUT="$OUT" ASAN_OPTIONS=detect_leaks=0 \
	    X7FE_SCRIPT="w300,q" "$G3SECBIN" >"$LOG/g3secT$v.out" \
	    2>"$LOG/g3secT$v.err"
	echo $? >"$LOG/g3secT$v.rc"
	chmod 600 "$G3SEC/security" 2>/dev/null
done
for v in none pinoff; do
	g3_ck "$v: no screen, the text game list as a normal start" \
		grep -q 'the text game list (x7-browser)' "$LOG/g3secT$v.err"
done
for v in ${g3sf1#none pinoff }; do
	g3_ck "$v: the text list is refused, 'X7 Game is locked' on the console, exit 0" \
		sh -c "! grep -q 'text game list (x7-browser)' '$LOG/g3secT$v.err' &&
		       grep -q 'locked: no text game list' '$LOG/g3secT$v.err' &&
		       grep -q 'X7 Game is locked' '$LOG/g3secT$v.out' &&
		       test \"\$(cat '$LOG/g3secT$v.rc')\" = 0 &&
		       ! grep -qE 'AddressSanitizer|runtime error' '$LOG/g3secT$v.err'"
done
unset g3sf1

echo "-- SF8: child mode's game options have no Rename and no Delete"
for v in child none; do
	g3_fresh
	g3_cfg reduce_motion=2
	if [ $v = child ]; then
		g3_sec child=1
		toks="w300,w500,A,w800,X,w500,q"
	else
		g3_nosec
		toks="w300,A,w800,X,w500,q"
	fi
	g3_srun g3secO$v "$PGROOT" "$toks"
done
g3_ck "child mode: the panel has Game info, no Rename, no Delete" \
	sh -c "grep '^x7fe: options:' '$LOG/g3secOchild.err' | grep -q '\[Game info\]' &&
	       ! grep '^x7fe: options:' '$LOG/g3secOchild.err' | grep -qE '\[(Rename|Delete)\]'"
g3_ck "no child mode: Rename and Delete are there" \
	sh -c "grep '^x7fe: options:' '$LOG/g3secOnone.err' | grep -q '\[Rename\].*\[Delete\]'"

echo "-- a security file that cannot be read whole is said once"
g3_fresh
g3_nosec
g3_play junk	# no count in it: damaged, and no PIN to lock behind
g3_srun g3secW "$PGROOT" "w1500,q"
g3_ck "the toast: 'Security settings could not be read'" \
	test "$(grep -c 'toast Security settings could not be read' "$LOG/g3secW.err")" -eq 1
g3_nosec
unset G3SEC G3SECBIN G3SALT G3HASH G3PIN G3EMU G3SEQ G3GAMES hm k j G3ST GL E na nb n0 s t l m o r c d v a p toks

echo "== g3core: $([ "$fail" -eq 0 ] && echo PASS || echo FAIL) =="
if [ "${G3_ALONE:-0}" = 1 ]; then
	exit "$fail"
fi

#!/bin/bash
# g3core - the fixes of the frontend core (review group G3), each with a
# check that fails without its fix:
#   HW-2  the in-game menu stops a user app's whole process group, not
#         only the waiting x7-sandbox
#   FC-1  a carousel that does not move (Reduce motion, a dimmed screen)
#         is not drawn again, and looks as if every frame were drawn whole
#   FC-3  a page at rest flips no page
#   FC-2  the list view's shelf follows a delete (the system and the label)
#   FC-5  SCAN AGAIN and L1 at once: the move to Settings ends on Settings
#   FC-6  asked to stop (SIGTERM) after a game or in the repair's wait, the
#         frontend leaves at once
#   FC-7  the build's float flags keep isnan()/isfinite() working
#   FC-8  make follows the headers (-MMD -MP), not a hand-written list
#   LEG   the legibility pass: hints, breadcrumbs, list rows at 15 px
#   HW-13 (G1's frontend lines) a dim too small to see says what comes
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

# ------------------------------------------------------------------ FC-2
echo "== G3/FC-2: the list view's shelf follows a delete =="
# after "toast Deleted", does a line matching <re> come?
g3_after_delete() { awk -v re="$2" '/toast Deleted/ { d = 1 } d && $0 ~ re { f = 1 } END { exit !f }' "$LOG/$1.err"; }
# the last game of psx (the second system) deleted from its Game page: Home
# comes back on the system now in that place, fbneo, and its console must
# stand on the shelf, not psx's
g3_fresh
g3_cfg systems_view=list games_view=list
run g3delsys "$PGROOT" "D,w500,A,w800,X,D,D,D,A,w50,D,A,w1500,q"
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
run g3dellab "$PGROOT" "A,w800,D,w1500,X,D,D,D,D,A,w50,D,A,w1500,q" \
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
g3mk=(-C "$G3MK" I18N_DIR="$REPO/assets/i18n" I18N_GEN="$REPO/tools/i18n/gen.py")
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
# second line ("1990 · Platform": 9 at 12, 11 at 15)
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
run g3leg2 "$PGROOT" "R1,w500,R1,w900,D,D,A,w900,sg3leg-crumb,q"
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
# the second row's line (Super Mario World: sonic, unscraped, sorts first;`n# the rows are 48 px from 78)
n=$(g3_ink "$OUT/g3leg-list.ppm" 30 155 200 175 160)
g3_ck "a list row's second line: '1990 · Platform' is $n rows tall (15 px: 11)" \
	test "$n" -ge 10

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
echo "== g3core: $([ "$fail" -eq 0 ] && echo PASS || echo FAIL) =="
if [ "${G3_ALONE:-0}" = 1 ]; then
	exit "$fail"
fi

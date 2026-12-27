#!/bin/bash
# fix3_ui - the frontend pages' fixes of review round 3 (lane 6), each with
# a check that fails without its fix:
#   V1  Processes samples again after a Settings tab round-trip (mempage.c)
#   V3  the Apps entry's 2x2 mark is mirrored once: 22/46 LTR, 576/600 RTL
#       (setpages.c)
#   V4  a successful PIN for the USB debug shell shows it on (syspage.c)
#   V5  a view-cards slide cut short does not survive into the next page
#       (viewcards.c, custpage.c)
#   V6  the 200 ms size tick between Left/Right and A keeps the action cell
#       (appspage.c)
# Sourced by pages.sh after the other scenarios, or run alone (it then
# builds and makes its own tree).
if [ -z "${PGDIR:-}" ] || ! type run >/dev/null 2>&1; then
	PGDIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
	. "$PGDIR/common.sh"
	mkdir -p "$OUT" "$LOG"
	build_asan
	F3_ALONE=1
fi
F3NOW='2026-03-04 10:11:12'
F3BASE=$FE/fixbase
F3CFG=share/system/x7-settings.cfg

f3_fresh() {
	rm -rf "$PGROOT" "$PGSHARE"
	cp -a "$F3BASE" "$PGROOT"
	if [ "${PG_SEPARATE:-1}" = 1 ]; then
		mv "$PGROOT/share" "$PGSHARE" &&
			ln -s "$PGSHARE" "$PGROOT/share"
	fi
}
f3_cfg() { printf '%s\n' "$@" >>"$PGROOT/$F3CFG"; }
f3_run() {
	local tag=$1 toks=$2
	shift 2
	run "$tag" "$PGROOT" "$toks" X7FE_NOW="$F3NOW" "$@"
}
f3_ck() {	# f3_ck <msg> <condition command...>
	local m=$1
	shift
	if "$@"; then echo "ok: $m"; else echo "FAIL: $m"; fail=1; fi
}

[ -d "$F3BASE" ] || { mktree "$F3BASE"; chmod -R u+w "$F3BASE"; }

echo "== F3/V1: Processes samples again after a tab round-trip =="
f3_fresh
rm -rf "$PGROOT/proc"
mkdir -p "$PGROOT/proc"
printf '5025.37 1000.00\n' >"$PGROOT/proc/uptime"
python3 -B "$PGDIR/memfix.py" "$PGROOT"
# one process whose status is a link to a /run file the script can rewrite
# mid-run (the W token): its name and size change after the round-trip
mkdir -p "$PGROOT/proc/999"
ln -s ../../run/x7-display.state "$PGROOT/proc/999/status"
mkdir -p "$PGROOT/run"
printf 'Name:\tkeptproc\nState:\tS (sleeping)\nPid:\t999\nPPid:\t1\nVmSize:\t 90000 kB\nVmRSS:\t 20000 kB\nThreads:\t1\n' \
	>"$PGROOT/run/x7-display.state"
# Settings > Memory > Processes (A), leave the tab (L1), come back (R1),
# rename the process, then 2.5 s on the page: its 2 s tick is due
f3_run fix_v1 \
	'w300,R1,w500,R1,w700,D,D,A,w1200,A,w1200,L1,w600,R1,w700,Wstate=Name: renamedproc;State: S (sleeping);Pid: 999;PPid: 1;VmSize: 90000 kB;VmRSS: 40000 kB;Threads: 1,w2500,q'
f3_ck "the Processes page read /proc again after the round-trip (the renamed process is listed)" \
	grep -q 'renamedproc' "$LOG/fix_v1.err"

echo "== F3/V3: the Apps entry's 2x2 mark, mirrored once =="
# Settings list, six rows down to Apps, in both directions; the mark's four
# 18 px squares are the only 18x18 rounded rectangles near its title.
f3_fresh
f3_run fix_v3_ltr 'w300,R1,w500,R1,w700,D,D,D,D,D,D,w300,sF3-v3-ltr,q' \
	X7FE_DRAWLOG=1
f3_fresh
f3_run fix_v3_rtl 'w300,L1,w500,L1,w700,D,D,D,D,D,D,w300,sF3-v3-rtl,q' \
	X7FE_DRAWLOG=1 X7FE_FORCE_RTL=1
f3_squares() {	# f3_squares <draw> <title>: the mark squares' x, sorted
	python3 - "$1" "$2" <<'EOF'
import sys
lines = [l.rstrip('\n').split('\t') for l in open(sys.argv[1])]
# the row's title, not the tab bar's word of the same name (y 14)
title = [r for r in lines if r[0] == 'T' and len(r) > 11 and
         r[11] == sys.argv[2] and int(r[2]) > 50]
if not title:
    print('no-title')
    raise SystemExit
y = int(title[0][2])
xs = sorted({int(r[1]) for r in lines
             if r[0] == 'R' and int(r[3]) == 18 and int(r[4]) == 18
             and abs(int(r[2]) - y) < 80})
print(' '.join(str(x) for x in xs))
EOF
}
f3_ck "left to right the mark is at 22 and 46 (got $(f3_squares "$OUT/F3-v3-ltr.draw" Apps))" \
	test "$(f3_squares "$OUT/F3-v3-ltr.draw" Apps)" = "22 46"
f3_ck "right to left it is at 576 and 600, not mirrored back (got $(f3_squares "$OUT/F3-v3-rtl.draw" Apps))" \
	test "$(f3_squares "$OUT/F3-v3-rtl.draw" Apps)" = "576 600"

echo "== F3/V4: a successful PIN shows the USB shell on =="
# the security file: PIN 0000 at one PBKDF2 round (as ports.sh's)
F3SALT=00112233445566778899aabbccddeeff
F3HASH=$(python3 -I -c 'import hashlib, sys
print(hashlib.pbkdf2_hmac("sha256", b"0000", bytes.fromhex(sys.argv[1]), 1).hex())' "$F3SALT")
f3_fresh
f3_cfg dev_options=1
mkdir -p "$PGROOT/boot/x7game" "$PGROOT/f3sec"
printf 'version=1\npin_len=4\npin_iters=1\npin_salt=%s\npin_hash=%s\nboot_lock=0\n' \
	"$F3SALT" "$F3HASH" >"$PGROOT/f3sec/security"
chmod 600 "$PGROOT/f3sec/security"
# Settings > System > Developer options > USB debug shell, A (the PIN
# wheel), 0000, A on the last slot; the page below is filled after the
# wheel's close
f3_run fix_v4 \
	'w300,R1,w500,R1,w700,D,D,D,D,D,D,D,D,A,w500,D,D,D,D,D,D,D,D,A,w500,D,A,w500,U,A,U,A,U,A,U,A,w1000,sF3-v4-pin,q' \
	X7FE_DRAWLOG=1 X7FE_SEC_DIR="$PGROOT/f3sec"
f3_track() {	# f3_track <draw> <n>: the nth switch track's colour tag
	python3 - "$1" "$2" <<'EOF'
import sys
lines = [l.rstrip('\n').split('\t') for l in open(sys.argv[1])]
tracks = sorted((r for r in lines
                 if r[0] == 'R' and int(r[3]) == 44 and int(r[4]) == 24),
                key=lambda r: int(r[2]))
n = int(sys.argv[2])
print(tracks[n][11] if len(tracks) > n else 'no-track')
EOF
}
f3_ck "the PIN was accepted (the shell's file says on)" \
	grep -qx 'usb_shell=on' "$PGROOT/boot/x7game/devopts"
f3_ck "the USB switch is drawn on (the second track, $(f3_track "$OUT/F3-v4-pin.draw" 1))" \
	test "$(f3_track "$OUT/F3-v4-pin.draw" 1)" = '#4a15'

echo "== F3/V5: a view-cards slide does not survive into the next page =="
# Customization > Games View, Down (the preview starts sliding), B at once,
# then Colors: the old preview must not slide out over the new page
f3_fresh
f3_run fix_v5 \
	'w300,R1,w500,R1,w700,D,D,D,D,D,A,w600,A,w600,D,B,w500,D,D,D,A,w100,sF3-v5,q' \
	X7FE_DRAWLOG=1
f3_view_text() {	# f3_view_text <draw>: the view names the preview drew
	python3 - "$1" <<'EOF'
import sys
names = {'Carousel', 'List', 'Cartridges'}
lines = [l.rstrip('\n').split('\t') for l in open(sys.argv[1])]
print(' '.join(sorted({r[11] for r in lines
                       if r[0] == 'T' and len(r) > 11 and r[11] in names})))
EOF
}
f3_ck "the Colors page drew no view preview left over (the slide was cut short; got '$(f3_view_text "$OUT/F3-v5.draw")')" \
	test -z "$(f3_view_text "$OUT/F3-v5.draw")"

echo "== F3/V6: a size tick between Left/Right and A keeps the action cell =="
# Settings > Apps > the app, Right on the action band, then the 200 ms size
# tick: the strip is rebuilt before it is drawn again, so the cell must not
# go back. The waits are the window between the opening slide's end and the
# tick's frame (calibrated on the test build's 16 ms clock; each is after
# the slide, so Right is taken, and before the tick's rebuild).
f3_fresh
mkdir -p "$PGROOT/usr/share/x7game/apps"
cp "$REPO/br2-external/board/r36sx/overlay/usr/share/x7game/apps/retroarch.app" \
	"$PGROOT/usr/share/x7game/apps/"
f3_pill() {	# f3_pill <draw>: the action band's focus pill x
	python3 - "$1" <<'EOF'
import sys
lines = [l.rstrip('\n').split('\t') for l in open(sys.argv[1])]
xs = sorted({int(r[1]) for r in lines
             if r[0] == 'R' and int(r[3]) == 300 and int(r[4]) == 84})
print(' '.join(str(x) for x in xs) if xs else 'no-pill')
EOF
}
for wait in 224 240 256; do
	f3_run "fix_v6_$wait" \
		"w300,R1,w500,R1,w700,D,D,D,D,D,D,A,w600,A,w$wait,R,w400,sF3-v6-$wait,q" \
		X7FE_DRAWLOG=1
	f3_ck "a size tick after Right keeps the second action cell (w$wait: pill at $(f3_pill "$OUT/F3-v6-$wait.draw"))" \
		test "$(f3_pill "$OUT/F3-v6-$wait.draw")" = 320
done

if [ -n "${F3_ALONE:-}" ]; then
	echo "== fix3_ui: $([ "$fail" -eq 0 ] && echo PASS || echo FAIL) =="
	exit "$fail"
fi

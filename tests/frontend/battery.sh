#!/bin/bash
# battery - Settings > Battery (batpage.c, batlog.c, standby.c): the page
# in both themes and in German and Japanese, its three views (Graph, Apps,
# Options) with the tab bar as a focus stop, the details panel, the four
# options (the request file, the setting, the header's percent), the page
# with no files yet, charging, the low-battery toast (warn_seq) and the
# standby (no frames while x7-hwmon has it). The fixtures are x7-hwmon's
# formats (batlog.h). Snapshots BAT-*. Sourced by pages.sh after the other
# scenarios, or run alone (it then builds and makes its own tree).
if [ -z "${PGDIR:-}" ] || ! type run >/dev/null 2>&1; then
	PGDIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
	. "$PGDIR/common.sh"
	mkdir -p "$OUT" "$LOG" "$SHOTS_WIN"
	build_asan
	BAT_ALONE=1
fi
# (the page, the standby and the release before a game are all wired in:
# every part below runs, and batcheck.py fails when one did not)
BATNOW='2026-12-09 14:30:00'
BATBASE=$FE/batbase
BATCFG=share/system/x7-settings.cfg

bat_fresh() {
	rm -rf "$PGROOT" "$PGSHARE"
	cp -a "$BATBASE" "$PGROOT"
	if [ "${PG_SEPARATE:-1}" = 1 ]; then
		mv "$PGROOT/share" "$PGSHARE" && ln -s "$PGSHARE" "$PGROOT/share"
	fi
}
bat_cfg() { printf '%s\n' "$@" >>"$PGROOT/$BATCFG"; }
bat_run() {
	local tag=$1 toks=$2
	shift 2
	run "$tag" "$PGROOT" "$toks" X7FE_NOW="$BATNOW" "$@"
}
bat_state() { printf '%s\n' "$@" >"$PGROOT/run/x7-battery.state"; }
bat_disp() { printf '%s\n' "$@" >"$PGROOT/run/x7-display.state"; }
bat_nofiles() {
	rm -f "$PGROOT/run/x7-battery.state" "$PGROOT/run/x7-battery.log" \
	      "$PGROOT/run/x7-battery.apps"
}

# the tree: the fake system, x7-hwmon's three files as it writes them, a
# user app on the card (its manifest's Name is shown)
if [ ! -d "$BATBASE" ]; then
	mktree "$BATBASE"
	chmod -R u+w "$BATBASE"
	R=$BATBASE
	mkdir -p "$R/share/apps/hello" "$R/usr/share/x7game/apps"
	printf 'Name=Hello World\nExec=hello.sh\n' >"$R/share/apps/hello/app.conf"
	cp "$REPO/br2-external/board/r36sx/overlay/usr/share/x7game/apps/retroarch.app" \
	   "$R/usr/share/x7game/apps/"
	printf '%s\n' percent=63 charging=0 charger=0 minutes_left=260 \
		minutes_to_full=-1 cycles=12.3 full_at=1796741400 warn_seq=0 \
		>"$R/run/x7-battery.state"
	printf '%s\n' brightness=153 dim_after_s=60 off_after_s=0 dimmed=0 \
		standby=0 off_after_standby_s=7200 use_standby=0 low_warn_pct=15 \
		>"$R/run/x7-display.state"
	# 24 h of ON time ending at 200000: a boot from before the span (cut
	# at its start) running down, then a second boot charging, full on
	# the charger, then on battery down to 63 %, a stretch in standby
	python3 - "$R/run/x7-battery.log" <<'EOF'
import sys
end = 200000
segs = []
s0 = [(int(round(97 - i * 0.42)), 'b', 'd' if i % 9 == 8 else 'o') for i in range(110)]
segs.append((110600, 0, s0))
s1 = []
pct = 41.0
for i in range(30):
    pct = min(100, pct + 2.0)
    s1.append((int(pct), 'c', 'o'))
for i in range(12):
    s1.append((100, 'f', 'o'))
n1 = 178
while len(s1) < n1:
    i = len(s1)
    pct = max(63, pct - (0.08 if 90 <= i < 120 else 0.33))
    s1.append((int(round(pct)), 'b', 's' if 90 <= i < 120 else 'o'))
s1[-1] = (63, 'b', 'o')
segs.append((end - (n1 - 1) * 300, 1796700000, s1))
with open(sys.argv[1], 'w') as f:
    f.write('v=1\ninterval=300\nspan=86400\nend=%d\nfuture=1\n' % end)
    for on, wall, ss in segs:
        f.write('seg=%d %d %s\n' % (on, wall, ' '.join('%d%s%s' % s for s in ss)))
EOF
	cat >"$R/run/x7-battery.apps" <<'EOF'
v=1
span=86400
total_m=54000
emu retroarch 7200 18000 333 3600
menu menu 5400 21000 389 0
app hello 1800 6000 111 7300
standby standby 14400 4000 74 900
app app 600 3000 56 20000
emu pcsx4all 900 2000 37 54000
future line that is not an app
EOF
fi

# the page opened and at rest: the slide (250 ms), then the fill growing
# (600 ms)
BAT='R1,w500,R1,w600,A,w1000'

echo "== BAT: the Battery page, the views, light and dark =="
for th in L D; do
	bat_fresh
	[ $th = D ] && bat_cfg theme=dark
	bat_run bat$th "$BAT,sBAT-$th-graph,R,w300,sBAT-$th-apps,D,w200,sBAT-$th-apps-row,A,w200,sBAT-$th-details,B,w200,D,D,w300,sBAT-$th-apps-row3,U,U,U,w300,sBAT-$th-apps-bar,R,w300,sBAT-$th-options,D,w200,sBAT-$th-options-row,D,D,D,w300,sBAT-$th-options-end,B,w700,sBAT-$th-back,q"
done

echo "== BAT: the options: the setting, the request file, the header =="
bat_fresh
bat_run batopt "$BAT,R,R,w300,D,A,w300,sBAT-opt-pct-off,D,A,w300,sBAT-opt-standby-on,D,R,w100,D,R,w300,sBAT-opt-changed,B,w700,sBAT-opt-list-nopct,q"
cp "$PGROOT/$BATCFG" "$LOG/batopt.cfg"
cp "$PGROOT/run/x7-display.req" "$LOG/batopt.req" 2>/dev/null || echo none >"$LOG/batopt.req"
# the state file says standby is on: its row is there from the start; A on a
# choice steps it round (Never after 8 h)
bat_fresh
bat_disp brightness=153 dim_after_s=60 off_after_s=0 dimmed=0 standby=0 \
	off_after_standby_s=28800 use_standby=1 low_warn_pct=0
bat_run batopt2 "$BAT,R,R,w300,sBAT-opt2-standby,D,D,D,A,w200,sBAT-opt2-never,q"
cp "$PGROOT/run/x7-display.req" "$LOG/batopt2.req" 2>/dev/null || echo none >"$LOG/batopt2.req"

echo "== BAT: charging, full, no files yet, the page opening again =="
bat_fresh
bat_state percent=82 charging=1 charger=1 minutes_left=-1 minutes_to_full=45 \
	cycles=12.4 full_at=0 warn_seq=0
bat_run batchg "$BAT,sBAT-charging,R,R,w300,D,D,D,w300,sBAT-charging-options,q"
bat_fresh
bat_state percent=100 charging=0 charger=1 minutes_left=-1 minutes_to_full=-1 \
	cycles=12.4 full_at=1796741400 warn_seq=0
bat_run batfull "$BAT,sBAT-full,q" X7FE_DRAWLOG=1
# a cable in that carries nothing: Discharging, however full it still is
bat_fresh
bat_state percent=97 charging=0 charger=1 minutes_left=-1 minutes_to_full=-1 \
	cycles=12.4 full_at=1796741400 warn_seq=0
bat_run batnc "$BAT,sBAT-plugged-discharging,q" X7FE_DRAWLOG=1
bat_fresh; bat_nofiles
bat_run batnone "$BAT,sBAT-none-graph,R,w300,sBAT-none-apps,D,w200,R,w300,sBAT-none-options,q"
# the state changes while the page is up: the battery drawn again
bat_fresh
bat_run batlive "$BAT,Wbattery=percent=62;charging=1;charger=1;minutes_to_full=50;warn_seq=0,w1200,sBAT-live,q"
# the glow at the mock-up's charge, amber and red; held still (Max)
for th in L D; do
	for p in 87 15 5; do
		bat_fresh
		bat_cfg reduce_motion=2
		[ $th = D ] && bat_cfg theme=dark
		bat_state percent=$p charging=0 charger=0 minutes_left=200 \
			cycles=12.3 full_at=0 warn_seq=0
		bat_run batglow$th$p "$BAT,sBAT-glow-$th-$p,q"
	done
done
# opened again: Graph, the bar focused (not where it was left)
bat_fresh
bat_run batagain "$BAT,R,R,D,w300,B,w700,A,w1000,sBAT-again,q"

echo "== BAT: the low-battery toast =="
# the counter rises in the menus: a toast; already up at the start: none
bat_fresh
bat_state percent=14 charging=0 charger=0 minutes_left=40 minutes_to_full=-1 \
	cycles=12.3 full_at=0 warn_seq=3
bat_run batwarn "w1500,R1,w500,R1,w1500,Wbattery=percent=14;charging=0;charger=0;minutes_left=40;warn_seq=4,w1300,sBAT-warn-toast,w4000,Wbattery=percent=13;charging=0;charger=0;minutes_left=38;warn_seq=4,w1500,q"
# switched off in the header: no number there (the page's own stays)
bat_fresh
bat_cfg battery_pct=0
bat_run batnopct "w800,sBAT-header-nopct,q"

# a warning while a game runs is the game's to show: none after it
bat_fresh
bat_state percent=14 charging=0 charger=0 minutes_left=40 minutes_to_full=-1 \
	cycles=12.3 full_at=0 warn_seq=3
bat_run batgame "w1500,A,w1500,A,w7000,q" \
	X7FE_FAKE_GAME="printf 'percent=13\ncharging=0\ncharger=0\nwarn_seq=4\n' >'$PGROOT/run/x7-battery.state'; sleep 1"
cp "$PGROOT/run/x7-battery.state" "$LOG/batgame.state"

echo "== BAT: the battery floats (Off, Mild); still with Max =="
for rm in 0 1 2; do
	bat_fresh
	bat_cfg reduce_motion=$rm
	bat_run batfloat$rm "$BAT,w1700,sBAT-float$rm-a,w700,sBAT-float$rm-b,w3000,q"
done
# the details panel covers a corner of the box: the battery holds still
bat_fresh
bat_run batfloatpanel "$BAT,R,w300,D,A,w300,sBAT-floatpanel-a,w700,sBAT-floatpanel-b,q"

echo "== BAT: the fill grows as the page opens; Mild and Max open full =="
# six frames from the end of the slide (A + 200 ms, the battery still
# empty) to the rest: the strip, and the checks of a fill that grows
bat_fresh
bat_run batfill "R1,w500,R1,w600,A,w200,sBAT-fill-1,w90,sBAT-fill-2,w70,sBAT-fill-3,w90,sBAT-fill-4,w110,sBAT-fill-5,w440,sBAT-fill-6,w500,q"
# low (amber/red): the fill on its way has the charge's own colour
bat_fresh
bat_state percent=15 charging=0 charger=0 minutes_left=40 cycles=12.3 \
	full_at=0 warn_seq=0
bat_run batfilllow "R1,w500,R1,w600,A,w320,sBAT-filllow-mid,w700,sBAT-filllow-end,q"
# Mild and Max: the first frame of the page is the end state
for rm in 1 2; do
	bat_fresh
	bat_cfg reduce_motion=$rm
	bat_run batfillrm$rm "R1,w500,R1,w600,A,w40,sBAT-fill-rm$rm-first,w1000,sBAT-fill-rm$rm-end,q"
done
# back from another tab: no fill again
bat_fresh
bat_run batfillback "$BAT,L1,w600,R1,w400,sBAT-fill-back,w300,q"

echo "== BAT: standby: no frames while x7-hwmon has the screen =="
bat_fresh
# Down held into the standby and let go there (x7-hwmon's grab has
# it: no -D reaches the frontend): no repeats after it wakes. The
# control holds it the same way without a standby, then lets go
bat_fresh
bat_run batheld "R1,w500,R1,w800,+D,w800,Wstate=brightness=0;dim_after_s=60;off_after_s=0;dimmed=0;standby=1,w1000,Wstate=brightness=153;dim_after_s=60;off_after_s=0;dimmed=0;standby=0,w1500,q"
bat_fresh
bat_run batheld0 "R1,w500,R1,w800,+D,w2600,-D,w1500,q"
bat_fresh
bat_run batstby "R1,w500,R1,w800,Wstate=brightness=0;dim_after_s=60;off_after_s=0;dimmed=0;standby=1,w2000,R1,w500,Wstate=brightness=153;dim_after_s=60;off_after_s=0;dimmed=0;standby=0,w800,sBAT-after-standby,q"

echo "== BAT: German and Japanese =="
for lang in de ja; do
	bat_fresh
	bat_cfg language=$lang
	bat_run bat_$lang "$BAT,sBAT-$lang-graph,R,w300,D,w200,sBAT-$lang-apps,A,w200,sBAT-$lang-details,B,U,R,w300,D,w200,sBAT-$lang-options,q"
done
# Arabic: the bar row mirrored (the bar ends at 630, the subtitle
# starts at 10); held still (Max) so the battery does not move
bat_fresh
bat_cfg language=ar reduce_motion=2
# the shoulders as an Arabic UI takes them (docs/RTL-PLAN.md 1.4, nav.c:
# L1 is the next tab right to left)
bat_run bat_ar "${BAT//R1/L1},sBAT-ar-graph,R,w300,sBAT-ar-apps,q"

echo "== BAT: the checks =="
python3 -B "$PGDIR/batcheck.py" "$LOG" "$OUT" || fail=1
if [ -n "${BAT_ALONE:-}" ]; then
	echo "== battery: $([ "$fail" -eq 0 ] && echo PASS || echo FAIL) =="
	exit "$fail"
fi

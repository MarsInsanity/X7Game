#!/bin/bash
# scenarios2 - the phase 2 scenarios (Display, System, dark mode, Reduce
# motion, the clock, the reset, the display contract); sourced by pages.sh
# after scenarios.sh, or by p2.sh alone. A token "s<name>" writes <name>.ppm.
# PGROOT/PGBASE/PGFN/PGSHARE come from common.sh.
NOW='2026-03-04 10:11:12'	# the clock of the test build at its start

if [ ! -d "$PGBASE" ]; then
	mktree "$PGBASE"
	chmod -R u+w "$PGBASE"
fi
mkdir -p "$PGBASE/boot/x7game"
if ! type fresh >/dev/null 2>&1; then
	fresh() {
		rm -rf "$PGROOT" "$PGSHARE"
		cp -a "$PGBASE" "$PGROOT"
		if [ "${PG_SEPARATE:-1}" = 1 ]; then
			mv "$PGROOT/share" "$PGSHARE" &&
				ln -s "$PGSHARE" "$PGROOT/share"
		fi
	}
fi
# n copies of a token for a token list: reps U 3 -> U,U,U,
reps() { local i s=''; for ((i = 0; i < $2; i++)); do s="$s$1,"; done; printf '%s' "$s"; }
CFG=share/system/x7-settings.cfg
cfg_add() { printf '%s\n' "$@" >>"$PGROOT/$CFG"; }
GAMESCFG=share/system/frontend-games.cfg

# run2 <tag> <tokens> [ENV=VALUE...]: a fresh tree must be made before
run2() {
	local tag=$1 toks=$2
	shift 2
	run "$tag" "$PGROOT" "$toks" X7FE_NOW="$NOW" "$@"
}

# ------------------------------------------------- the tours, both themes
# every main page and panel, in both themes: the same keys, the names
# differ (@ is L- or D-)
TOUR_GAMES='w300,s@home,X,w300,s@opt-home,B,w100,ST,w100,s@search,B,w300,A,w1300,s@game,R2,w100,s@badge,w900,X,w300,s@opt-game,D,D,D,D,A,w200,s@colour,B,w200,X,w300,D,D,D,D,D,A,w300,s@delete,B,w300,B,w300,B,w1500,s@home2,'
TOUR_SET='R1,w500,s@apps,R1,w500,s@list,D,D,D,A,w500,s@display,D,D,D,D,w500,s@display-end,B,w500,D,D,D,D,D,A,w500,s@system,D,A,w500,s@time,A,w500,s@pick-date,U,R,U,w100,s@pick-date2,B,w500,D,A,w500,s@pick-time,A,w300,s@toast,w300,B,w500,D,D,D,D,D,D,D,A,w500,s@dev,B,w500,D,A,w500,s@reset,R,w100,s@reset-sel,B,w500,B,w500,D,A,w500,s@about,D,A,w500,s@rename,SE,w500,D,D,D,D,D,D,D,D,D,D,D,D,D,D,D,A,w600,s@licenses,B,w500,L1,w500,s@games-back,q'
echo "== T: the tours, light and dark =="
fresh
cfg_add dev_options=1
run2 tourL "${TOUR_GAMES//@/L-}${TOUR_SET//@/L-}"
fresh
cfg_add dev_options=1 theme=dark
run2 tourD "${TOUR_GAMES//@/D-}${TOUR_SET//@/D-}"

echo "== K: the Dark mode cards: A, Left, Right, saved and used at once =="
fresh
run2 k1 'R1,w500,R1,w600,D,D,D,A,w500,sK-0-light,A,w100,sK-1-dark-now,w300,sK-1b-dark,A,w300,sK-2-light,R,w300,sK-3-dark,R,w200,sK-4-still-dark,L,w300,sK-5-light,R,w100,sK-6-slide-mid,B,w50,sK-7-close-mid,w500,q'
cp "$PGROOT/$CFG" "$LOG/k1.cfg"
cp "$PGROOT/boot/x7game/theme" "$LOG/k1.theme" 2>/dev/null || echo none >"$LOG/k1.theme"
echo "== K2: the theme the settings name is used from the start =="
fresh
cfg_add theme=dark
run2 k2 'w300,sK-start-dark,R1,w40,sK-slide-mid-dark,w500,q'
cp "$PGROOT/boot/x7game/theme" "$LOG/k2.theme" 2>/dev/null || echo none >"$LOG/k2.theme"

echo "== H: the theme's copy in /boot/x7game/theme =="
# a dark copy: the loading screen and the X7DATA question are dark; X7DATA
# (no theme line: light) then wins and the copy says light again
fresh
printf 'dark\n' >"$PGROOT/boot/x7game/theme"
: >"$PGROOT/run/x7-data.dirty"
run2 h1 'w300,sH-1-repair-dark,B,w500,sH-2-x7data-light,q'
mv "$OUT/boot.ppm" "$OUT/H-0-loading-dark.ppm"
cp "$PGROOT/boot/x7game/theme" "$LOG/h1.theme"
ls -A "$PGROOT/boot/x7game" >"$LOG/h1.ls"
# the copy and X7DATA both dark: dark throughout, the copy not rewritten
fresh
printf 'dark\n' >"$PGROOT/boot/x7game/theme"
touch -d '2001-01-01 00:00:00' "$PGROOT/boot/x7game/theme"
cfg_add theme=dark
: >"$PGROOT/run/x7-data.dirty"
run2 h2 'w300,sH-4-repair-dark2,B,w500,sH-5-x7data-dark,q'
mv "$OUT/boot.ppm" "$OUT/H-3-loading-dark2.ppm"
stat -c %Y "$PGROOT/boot/x7game/theme" >"$LOG/h2.mtime"
# garbage in the copy: light (X7DATA light too: nothing to write)
fresh
printf 'Dark mode\n' >"$PGROOT/boot/x7game/theme"
run2 h3 'w300,q'
mv "$OUT/boot.ppm" "$OUT/H-6-loading-garbage-light.ppm"
cp "$PGROOT/boot/x7game/theme" "$LOG/h3.theme"
# no copy, X7DATA dark: the loading screen is light, then the copy is made
fresh
cfg_add theme=dark
run2 h4 'w300,sH-8-x7data-dark,q'
mv "$OUT/boot.ppm" "$OUT/H-7-loading-nocopy-light.ppm"
cp "$PGROOT/boot/x7game/theme" "$LOG/h4.theme" 2>/dev/null || echo none >"$LOG/h4.theme"

# ---------------------------------------------------- B: the brightness
echo "== B: brightness, auto-dim, auto-sleep and the request file =="
state() { printf '%s\n' "$@" >"$PGROOT/run/x7-display.state"; }
DISP='R1,w500,R1,w600,D,D,D,A,w500'
fresh; state brightness=100 dim_after_s=60 off_after_s=0 dimmed=0
run2 b1 "$DISP,D,w100,sB-0-start,R,R,R,w100,sB-1-up,q"
cp "$PGROOT/run/x7-display.req" "$LOG/b1.req"
fresh; state brightness=100 dim_after_s=60 off_after_s=0 dimmed=0
run2 b2 "$DISP,D,R,R,R,D,R,w100,sB-2-merged,q"
cp "$PGROOT/run/x7-display.req" "$LOG/b2.req"
fresh; state brightness=100 dim_after_s=60 off_after_s=0 dimmed=0
run2 b3 "$DISP,D,R,Wconsume,D,R,q"
cp "$PGROOT/run/x7-display.req" "$LOG/b3.req"
fresh; state brightness=100 dim_after_s=60 off_after_s=0 dimmed=0
run2 b4 "$DISP,D,w100,sB-3-before,Wstate=brightness=255;dim_after_s=300;off_after_s=600;dimmed=0,w600,sB-4-after-fn-vol,D,w100,sB-5-dim-from-state,D,w100,sB-6-sleep-from-state,q"
test -e "$PGROOT/run/x7-display.req" && echo "FAIL: b4 wrote a request it was not asked for" && fail=1
fresh; state brightness=100 dim_after_s=60 off_after_s=0 dimmed=0
# the ends: Left at 0 % and Right at 100 % stay; auto-dim Left: 30 s, Never, round to 5 min
run2 b5 "$DISP,D,L,L,L,L,L,L,L,L,L,L,L,L,L,L,L,L,L,L,L,L,w100,sB-7-zero,R,R,R,R,R,R,R,R,R,R,R,R,R,R,R,R,R,R,R,R,R,R,R,R,R,R,R,R,R,R,R,R,R,R,R,R,R,R,R,R,R,R,R,R,w100,sB-8-full,D,L,L,w100,sB-9-never,L,w100,sB-10-wrap,q"
cp "$PGROOT/run/x7-display.req" "$LOG/b5.req"
fresh; state brightness=100 dim_after_s=60 off_after_s=0 dimmed=0
run2 b6 "$DISP,D,D,D,R,w100,sB-11-sleep-1min,Wconsume,A,w500,sB-12-sleep-list,D,D,D,D,A,w500,sB-13-sleep-30,q"
cp "$PGROOT/run/x7-display.req" "$LOG/b6.req"
test ! -e "$PGROOT/boot/x7game/brightness" || { echo "FAIL: the frontend wrote the saved brightness"; fail=1; }
fresh
run2 b7 "$DISP,D,w100,sB-14-no-state,D,R,q"
cp "$PGROOT/run/x7-display.req" "$LOG/b7.req"
# asked from the page (50 % -> 80 %), taken by x7-hwmon, then FN+VOL to
# 40 %: the slider follows the state again, and Right asks 45 %
fresh; state brightness=132 dim_after_s=60 off_after_s=0 dimmed=0
run2 b8 "$DISP,D,R,R,R,R,R,R,w100,sB-15-asked-80,Wconsume,w300,Wstate=brightness=108;dim_after_s=60;off_after_s=0;dimmed=0,w600,sB-16-fn-vol-40-after-own-ask,R,w100,sB-17-right-45,q"
cp "$PGROOT/run/x7-display.req" "$LOG/b8.req"
# the same after Reset all settings (it asks 153 by request)
fresh; state brightness=132 dim_after_s=60 off_after_s=0 dimmed=0
run2 b9 "R1,w500,R1,w600,D,D,D,D,D,D,D,D,A,w500,D,D,D,D,D,D,A,w500,R,A,w500,Wconsume,B,w500,U,U,U,U,U,A,w500,Wstate=brightness=108;dim_after_s=60;off_after_s=0;dimmed=0,w600,D,w100,sB-18-fn-vol-40-after-reset,q"

# ------------------------------------------------------- M: Reduce motion
echo "== M: Reduce motion Off, Mild, Max =="
MOTION='w300,R1,w40,sM-mid,w500,sM-end,L1,w900,R,w32,sM-car-1,w900,sM-car-2,w1500,sM-f1,w700,sM-f2,A,w1500,sM-game,B,w1500,sM-home,q'
for lv in 0 1 2; do
	fresh
	[ $lv != 0 ] && cfg_add reduce_motion=$lv
	run2 m$lv "$MOTION"
	mv "$OUT/M-mid.ppm" "$OUT/M$lv-mid.ppm"
	mv "$OUT/M-end.ppm" "$OUT/M$lv-end.ppm"
	for n in car-1 car-2 f1 f2 game home; do
		mv "$OUT/M-$n.ppm" "$OUT/M$lv-$n.ppm"
	done
done
echo "== M: the launch and the return (a fake game) =="
for lv in 0 1 2; do
	fresh
	[ $lv != 0 ] && cfg_add reduce_motion=$lv
	run2 ml$lv 'w300,A,w1300,A,w6000,q'
done
echo "== M: the Display page's Reduce motion row saves it, lists it =="
fresh
run2 m9 "$DISP,D,D,D,D,R,w100,sM-row-mild,R,w100,sM-row-max,A,w500,sM-row-list,U,A,w500,q"
cp "$PGROOT/$CFG" "$LOG/m9.cfg"

# --------------------------------------------------------- C: the clock
echo "== C: Time & date, the pickers, the clock file =="
SYSTEM='R1,w500,R1,w600,D,D,D,D,D,D,D,D,A,w500'
TIME="$SYSTEM,D,A,w500"
fresh
# the header clock is off by default (no clock battery): on here, to see
# it follow the 24-hour toggle
cfg_add clock_show=1
run2 c1 "$TIME,w100,sC-0-time,D,D,A,w100,sC-1-24h,w1200,sC-2-24h-later,A,w100,sC-3-12h,A,A,q"
cp "$PGROOT/$CFG" "$LOG/c1.cfg"
# the clock's default follows the language until the user chooses
fresh
run2 ck_en "$TIME,w100,q"
fresh
cfg_add language=de
run2 ck_de "$TIME,w100,sC-de-24h-default,q"
fresh
cfg_add language=ja
run2 ck_ja "$TIME,w100,q"
fresh
cfg_add language=de clock_24h=0
run2 ck_de12 "$TIME,w100,q"
fresh
cfg_add language=de
run2 ck_detog "$TIME,D,D,A,w300,q"
cp "$PGROOT/$CFG" "$LOG/ck_detog.cfg"
fresh
run2 ck_switch "$SYSTEM,A,w600,D,D,D,D,A,w900,D,A,w500,q"
fresh
cfg_add language=ru clock_24h=0
run2 ck_reset "$SYSTEM,D,D,D,D,D,D,D,D,A,w500,R,A,w900,q"
cp "$PGROOT/$CFG" "$LOG/ck_reset.cfg"
fresh
# the 12-hour clock (the default): hour 10 + 5 = 3, minute 11 - 11 = 0, PM
run2 c2 "$TIME,A,w500,sC-4-date-picker,U,R,U,U,R,$(reps U 27)w100,sC-5-date-set-up,A,w300,sC-6-date-set,D,A,w500,sC-7-time-picker-12h,$(reps U 5)R,$(reps D 11)R,U,w100,sC-8-time-set-up-12h,A,w300,sC-9-time-set,q"
cp "$PGROOT/boot/x7game/clock" "$LOG/c2.clock"
ls -A "$PGROOT/boot/x7game" >"$LOG/c2.ls"
fresh
run2 c3 "$TIME,A,w300,R,D,D,D,w100,sC-10-month-wrap,R,D,D,D,D,w100,sC-11-day-wrap,L,D,w100,sC-12-day-clamp,B,w300,sC-13-cancelled,q"
test ! -e "$PGROOT/boot/x7game/clock" || { echo "FAIL: a cancelled picker wrote the clock file"; fail=1; }
fresh
run2 c4 "$TIME,w100,sC-14-not-set,A,w300,sC-15-first-date,q" X7FE_NOW='1970-01-01 00:00:05'
fresh
rm -rf "$PGROOT/boot/x7game"
run2 c5 "$TIME,A,w300,A,w100,sC-16-not-saved,q"
# the 24-hour clock: hour and minute only, 10 + 5 = 15
fresh
cfg_add clock_24h=1
run2 c6 "$TIME,D,A,w500,sC-17-time-picker-24h,$(reps U 5)R,$(reps D 11)w100,sC-17b-time-set-up-24h,A,w300,q"
# 12-hour: 12 AM is 00, 12 PM is 12
fresh
run2 c7 "$TIME,D,A,w500,U,U,w100,sC-18-12am,A,w300,A,w500,R,R,U,w100,sC-19-12pm,A,w300,q"
# a clock never set: A on Time opens the date first, then the time
fresh
run2 c8 "$TIME,D,A,w500,sC-20-unset-time-opens-date,A,w300,sC-21-then-the-time,U,A,w300,sC-22-after-both,q" X7FE_NOW='1970-01-01 00:00:05'
# the years: 2025 to 2037 (32-bit time), wrapping
fresh
run2 c9 "$TIME,A,w300,D,w100,D,w100,sC-23-year-2037,U,w100,q"
echo "== C: the Developer options page =="
fresh
cfg_add dev_options=1
run2 d1 "$SYSTEM,D,D,D,D,D,D,D,D,A,w500,sV-0-dev,A,w1300,sV-1-frametime,B,w500,D,w100,sV-2-back,q"
cp "$PGROOT/$CFG" "$LOG/d1.cfg"
fresh
cfg_add dev_options=1 dev_frametime=1
run2 d2 "$SYSTEM,D,D,D,D,D,D,D,D,A,w500,D,D,D,D,D,D,D,A,w600,sV-3-off,q"
cp "$PGROOT/$CFG" "$LOG/d2.cfg"
# the readout's update once a second redraws its own rows, not the frame:
# Home (floating) and the Settings list; the same with every frame full
# must give the same pictures outside the readout's digits
FTRUN='w4000,sV-4-home-readout,R1,w500,R1,w3600,sV-5-page-readout,q'
fresh
cfg_add dev_options=1 dev_frametime=1
run2 d3 "$FTRUN"
fresh
cfg_add dev_options=1 dev_frametime=1
run2 d4 "${FTRUN//readout/readout-full}" X7FE_FULLDIRTY=1

# ------------------------------------- DV: the system's developer options
echo "== DV: USB debug shell, boot text, bug report =="
DEV="$SYSTEM,D,D,D,D,D,D,D,D,A,w500"
DVFILE=boot/x7game/devopts
# a file as a PC editor may leave it (blanks, CR, a line of another kind):
# read as the system reads it; the switches rewrite it whole
for th in light dark; do
	fresh
	[ $th = dark ] && cfg_add theme=dark
	cfg_add dev_options=1
	T=$(echo ${th:0:1} | tr a-z A-Z)
	printf 'usb_shell = on\r\nboot_console=off\r\nother=1\n' >"$PGROOT/$DVFILE"
	run2 dv$T "$DEV,sDV-$T-page,D,A,w300,D,A,w300,sDV-$T-toggled,q"
	cp "$PGROOT/$DVFILE" "$LOG/dv$T.devopts"
done
# no file: the defaults (shell OFF, text off); one switch writes both
fresh
cfg_add dev_options=1
rm -f "$PGROOT/$DVFILE"
run2 dvnone "$DEV,sDV-defaults,D,D,A,w300,q"
cp "$PGROOT/$DVFILE" "$LOG/dvnone.devopts" 2>/dev/null
# no file: the USB debug shell switched on from the default
fresh
cfg_add dev_options=1
rm -f "$PGROOT/$DVFILE"
run2 dvon "$DEV,D,A,w300,sDV-on,q"
cp "$PGROOT/$DVFILE" "$LOG/dvon.devopts" 2>/dev/null
# Create bug report: a stand-in printing the path, what it was given kept
fresh
cfg_add dev_options=1
mkdir -p "$PGROOT/run"
cat >"$PGROOT/run/fake-bugreport" <<EOF
#!/bin/sh
echo "\$#" >"$PGROOT/run/bugreport-args"
echo /boot/x7game/logs/bugreport-20261209-120000.txt
exit 0
EOF
chmod +x "$PGROOT/run/fake-bugreport"
run2 dvrep "$DEV,D,D,D,w300,A,w200,sDV-creating,w800,sDV-saved,q" \
    X7FE_FAKE_BUGREPORT="$PGROOT/run/fake-bugreport" X7FE_BUGREPORT_HOLD_MS=500
cp "$PGROOT/run/bugreport-args" "$LOG/dvrep.args" 2>/dev/null
# it fails (no boot partition: 1), or cannot be run at all
fresh
cfg_add dev_options=1
printf '#!/bin/sh\necho "no /boot" >&2\nexit 1\n' >"$PGROOT/run/fake-bugreport1"
chmod +x "$PGROOT/run/fake-bugreport1"
run2 dvfail "$DEV,D,D,D,A,w400,sDV-failed,q" \
    X7FE_FAKE_BUGREPORT="$PGROOT/run/fake-bugreport1"
fresh
cfg_add dev_options=1
run2 dvnorun "$DEV,D,D,D,A,w400,q" X7FE_FAKE_BUGREPORT="$PGROOT/run/missing"
# Reset all settings: the developer options back to their defaults (the USB
# shell off, whatever it was)
fresh
cfg_add dev_options=1
printf 'usb_shell=off\nboot_console=on\n' >"$PGROOT/$DVFILE"
run2 dvreset "$SYSTEM,D,D,D,D,D,D,D,D,D,A,w500,R,w100,A,w500,q"
test -e "$PGROOT/$DVFILE" && cp "$PGROOT/$DVFILE" "$LOG/dvreset.devopts"
fresh
cfg_add dev_options=1
printf 'usb_shell=on\nboot_console=on\n' >"$PGROOT/$DVFILE"
run2 dvreset2 "$SYSTEM,D,D,D,D,D,D,D,D,D,A,w500,R,w100,A,w500,q"
test -e "$PGROOT/$DVFILE" && cp "$PGROOT/$DVFILE" "$LOG/dvreset2.devopts"

# --------------------------------------------------------- R: the reset
echo "== R: Reset all settings =="
reset_seed() {
	fresh
	cfg_add dev_options=1 theme=dark reduce_motion=1 clock_24h=1 device_name=Zed
	printf '# frontend choices\nfbneo\t*\temulator\tfbalpha2012_neogeo\nsnes\tmario.smc\tcolor\tred\n*\t*\tauto_colors\ton\nsnes\t*\tauto_colors\ton\nfuture\t*\tfuturekey\t1\n' >"$PGROOT/$GAMESCFG"
	cp "$PGROOT/$CFG" "$LOG/r.cfg.before"
	cp "$PGROOT/$GAMESCFG" "$LOG/r.games.before"
}
reset_seed
# Cancel is picked first: A on it changes nothing; B too
run2 r1 "$SYSTEM,D,D,D,D,D,D,D,D,D,A,w500,sR-0-confirm,A,w500,sR-1-cancelled,A,w500,B,w500,q"
cp "$PGROOT/$CFG" "$LOG/r1.cfg"
cp "$PGROOT/$GAMESCFG" "$LOG/r1.games"
test ! -e "$PGROOT/run/x7-display.req" || { echo "FAIL: a cancelled reset sent a request"; fail=1; }
reset_seed
run2 r2 "$SYSTEM,D,D,D,D,D,D,D,D,D,A,w500,R,w100,sR-2-reset-picked,A,w500,sR-3-after,B,w500,sR-4-list,q"
cp "$PGROOT/$CFG" "$LOG/r2.cfg"
cp "$PGROOT/$GAMESCFG" "$LOG/r2.games"
cp "$PGROOT/run/x7-display.req" "$LOG/r2.req"
cp "$PGROOT/boot/x7game/theme" "$LOG/r2.theme" 2>/dev/null || echo none >"$LOG/r2.theme"
ls "$PGROOT/share/roms/snes" >"$LOG/r2.roms"
ls "$PGROOT/share/saves" >"$LOG/r2.saves"

# ------------------------------------------------ F: the in-game menu
echo "== F: the in-game menu in both themes; active=1 with the raw pad =="
fn_tree() {
	fresh
	mkdir -p "$PGROOT/dev" "$PGROOT/share/saves/snes" \
		 "$PGROOT/sys/bus/platform/devices/1883a000.framebuffer"
	python3 -I "$PG/igaux/mkpics.py" "$PGFN" >/dev/null 2>&1 || {
		mkdir -p "$PGFN"; python3 -I "$PG/igaux/mkpics.py" "$PGFN"; }
	cp "$PGFN/fb-plain" "$PGROOT/dev/fb0"
	echo off >"$PGROOT/sys/bus/platform/devices/1883a000.framebuffer/scale"
	printf 'emu=retroarch\nstate=/share/saves/snes/Mario %%d.state\ncheats=/share/cheats/x.cht\n' >"$PGROOT/run/x7-emu.info"
	: >"$PGROOT/run/x7-emu.cheats"
	rm -f "$PGROOT/run/x7-emu.cmd"
	mkfifo -m 600 "$PGROOT/run/x7-emu.cmd"
}
mkdir -p "$PGFN"
FNGAME="exec python3 -I $PG/igaux/fakeemu.py $PGROOT"
for th in light dark; do
	fn_tree
	[ $th = dark ] && cfg_add theme=dark
	t=${th:0:1}; T=$(echo $t | tr a-z A-Z)
	run2 fn_$th "w500,A,w1500,A,w4500,FN,!state,sF-$T-top,D,D,A,sF-$T-slots,B,D,D,D,A,sF-$T-cheats,B,B,w100" \
	    X7FE_FAKE_GAME="$FNGAME"
done
fn_tree
run2 fn_raw "w300,R1,w500,R1,w600,D,D,D,A,w500,D,R,w100,B,w500,L1,w500,L1,w500,A,w1500,A,w4500,FN,!state,D,w1200,D,B,B,w100" X7FE_FAKE_GAME="$FNGAME" X7FE_RAWPAD=1
cp "$PGROOT/run/x7-display.req" "$LOG/fn_raw.req"
fn_tree
run2 fn_pad "w300,R1,w500,R1,w600,D,D,D,A,w500,D,R,w100,B,w500,L1,w500,L1,w500,A,w1500,A,w4500,FN,!state,D,w1200,D,B,B,w100" X7FE_FAKE_GAME="$FNGAME"
cp "$PGROOT/run/x7-display.req" "$LOG/fn_pad.req"
fn_tree
# a press, the request taken, a second press within the second: none; then a
# press after the second: one again
run2 fn_raw2 "w500,A,w1500,A,w4500,FN,!state,D,Wconsume,D,w1200,D,B,B,w100" X7FE_FAKE_GAME="$FNGAME" X7FE_RAWPAD=1
cp "$PGROOT/run/x7-display.req" "$LOG/fn_raw2.req" 2>/dev/null || echo none >"$LOG/fn_raw2.req"
fn_tree
run2 fn_raw3 "w500,A,w1500,A,w4500,FN,!state,D,Wconsume,D,U,B,B,w100" X7FE_FAKE_GAME="$FNGAME" X7FE_RAWPAD=1
cp "$PGROOT/run/x7-display.req" "$LOG/fn_raw3.req" 2>/dev/null || echo none >"$LOG/fn_raw3.req"
rm -rf "$PGFN"

# ---------------------------------------------------- CU: Customization
echo "== CU: Customization: cartridge colors =="
# red labels for Mario and Sonic (their automatic colour is red); Mario has
# a colour of his own (blue), Sonic has none, Zelda has no label
labels() {
	python3 - "$PGROOT" <<'EOF'
import struct, sys
px = struct.pack("<H", 0xF800) * 64
for g in ("mario.smc", "sonic.smc"):
    open(sys.argv[1] + "/share/roms/snes/media/x7/" + g + ".x7l", "wb").write(
        b"X7L1" + struct.pack("<HH", 8, 8) + px)
EOF
}
games_cfg() { printf '%b' "$1" >"$PGROOT/$GAMESCFG"; }
OWN='# frontend choices\nsnes\tmario.smc\tcolor\tblue\n'
# the mode as the file has it: all (the old one-switch file), off, per
# system with SNES on, per system with only another system on
for m in all off peron peroff; do
	fresh; labels
	case $m in
	all) games_cfg "$OWN"'*\t*\tauto_colors\ton\n' ;;
	off) games_cfg "$OWN"'*\t*\tauto_colors\toff\n' ;;
	peron) games_cfg "$OWN"'*\t*\tauto_colors\tsystem\nsnes\t*\tauto_colors\ton\n' ;;
	peroff) games_cfg "$OWN"'*\t*\tauto_colors\tsystem\npsx\t*\tauto_colors\ton\n' ;;
	esac
	run2 cum_$m "w300,A,w1300,sCU-mode-$m-mario,R,w800,sCU-mode-$m-sonic,q"
done
# the mode changed on the page: the carousel follows at once
fresh; labels; games_cfg "$OWN"
run2 cu_live "w300,A,w1300,R,w800,sCU-live-sonic-before,R1,w500,R1,w600,D,D,D,D,D,A,w500,D,A,w500,sCU-L-page-off,A,w500,sCU-L-mode-list,U,U,A,w500,sCU-L-page-all,B,w500,L1,w500,L1,w800,sCU-live-sonic-after,L,w800,sCU-live-mario-after,q"
cp "$PGROOT/$GAMESCFG" "$LOG/cu_live.games"
# the page, the systems and the reset's confirmation, both themes
for th in L D; do
	fresh; labels; games_cfg "$OWN"'*\t*\tauto_colors\tsystem\n'
	[ $th = D ] && cfg_add theme=dark
	run2 cu_sys$th "R1,w500,R1,w600,sCU-$th-settings-list,D,D,D,D,D,A,w500,D,A,w500,sCU-$th-page,D,A,w500,sCU-$th-systems,A,w300,sCU-$th-systems-first-on,B,w500,D,A,w500,sCU-$th-reset-confirm,B,w500,q"
	cp "$PGROOT/$GAMESCFG" "$LOG/cu_sys$th.games"
done
# Customization's categories, each opening its page (Settings >
# Customization > <category>), light, dark and German; back on the page
# its focus stays where it was
for v in L D de; do
	fresh; labels; games_cfg "$OWN"'*\t*\tauto_colors\tsystem\n'
	case $v in D) cfg_add theme=dark ;; de) cfg_add language=de ;; esac
	run2 cux_$v "R1,w500,R1,w600,D,D,D,D,D,A,w600,sCU-$v-cats,A,w600,sCU-$v-cat-view,B,w600,D,A,w600,sCU-$v-cat-colors,B,w600,D,A,w600,sCU-$v-cat-hide,B,w600,sCU-$v-cats-back,q"
done
# Reset cartridge colors: Cancel changes nothing; Reset removes the games'
# own colours and nothing else
RSEED='# frontend choices\nsnes\tmario.smc\tcolor\tblue\nsnes\tsonic.smc\tcolor\tgreen\nfbneo\t*\temulator\tfbalpha2012_neogeo\n*\t*\tauto_colors\ton\nsnes\t*\tauto_colors\ton\nfuture\t*\tfuturekey\t1\n'
fresh; labels; games_cfg "$RSEED"
cp "$PGROOT/$GAMESCFG" "$LOG/cu.games.before"
run2 cu_cancel "R1,w500,R1,w600,D,D,D,D,D,A,w500,D,A,w500,D,A,w500,sCU-L-reset-cancel-picked,A,w500,q"
cp "$PGROOT/$GAMESCFG" "$LOG/cu_cancel.games"
fresh; labels; games_cfg "$RSEED"
run2 cu_reset "w300,A,w1300,sCU-reset-mario-before,R1,w500,R1,w600,D,D,D,D,D,A,w500,D,A,w500,D,A,w500,R,w100,sCU-L-reset-picked,A,w400,sCU-L-reset-toast,B,w500,L1,w500,L1,w800,sCU-reset-mario-after,q"
cp "$PGROOT/$GAMESCFG" "$LOG/cu_reset.games"
# the switch in Home's options (for the selected system, SNES)
for m in all off peron; do
	fresh; labels
	case $m in
	all) games_cfg '*\t*\tauto_colors\ton\n' ;;
	off) games_cfg '*\t*\tauto_colors\toff\n' ;;
	peron) games_cfg '*\t*\tauto_colors\tsystem\nsnes\t*\tauto_colors\ton\npsx\t*\tauto_colors\ton\n' ;;
	esac
	run2 cut_$m "w300,X,w100,D,w100,sCU-auto-row-$m,A,w100,sCU-auto-row-$m-after,B,w300,q"
	cp "$PGROOT/$GAMESCFG" "$LOG/cut_$m.games"
done
# the same from the default (nothing stored): the default is written out
# first, then SNES joins the Game Boys
fresh; labels; games_cfg ''
run2 cut_def "w300,X,w100,D,w100,A,w100,B,w300,q"
cp "$PGROOT/$GAMESCFG" "$LOG/cut_def.games"

# ------------------------------------- CO: the cartridge colours' default
echo "== CO: the default: Per system, the Game Boys on =="
gameboys() {
	mkdir -p "$PGROOT/share/roms/gb" "$PGROOT/share/roms/gbc" "$PGROOT/share/roms/gba"
	printf 'gb' >"$PGROOT/share/roms/gb/tetris.gb"
	printf 'gbc' >"$PGROOT/share/roms/gbc/pocket.gbc"
	printf 'gba' >"$PGROOT/share/roms/gba/minish.gba"
}
SYSLIST="R1,w500,R1,w600,D,D,D,D,D,A,w500,D,A,w500,sCO-page,D,A,w500,sCO-systems,q"
# nothing stored: Per system on the page, the three on, SNES not
fresh; gameboys; games_cfg ''
run2 co_def "$SYSLIST"
# a stored choice wins: the old one-switch file (All), an explicit Off
fresh; gameboys; games_cfg '*\t*\tauto_colors\ton\n'
run2 co_all "w300,A,w1300,q"
fresh; gameboys; games_cfg '*\t*\tauto_colors\toff\n'
run2 co_off "w300,A,w1300,q"
# explicit Per system with only SNES: the Game Boys stay off
fresh; gameboys; games_cfg '*\t*\tauto_colors\tsystem\nsnes\t*\tauto_colors\ton\n'
run2 co_per "$SYSLIST"
# Reset all settings: the default again
fresh; gameboys; games_cfg '*\t*\tauto_colors\toff\n'
run2 co_reset "$SYSTEM,D,D,D,D,D,D,D,D,A,w500,R,w100,A,w500,q"
cp "$PGROOT/$GAMESCFG" "$LOG/co_reset.games"
# ... and what the next start finds
run2 co_reset2 "$SYSLIST"

# ------------------------------------------- MM: Reduce motion Mild
echo "== MM: Reduce motion Mild =="
fresh
cfg_add reduce_motion=1
run2 mm_float "w1500,sMM-float-1,w700,sMM-float-2,q"
for lv in 0 1; do
	fresh
	[ $lv = 1 ] && cfg_add reduce_motion=1
	run2 mm_moves$lv "w300,R1,w40,sMM-$lv-tab-mid,w500,R1,w600,D,D,D,A,w32,sMM-$lv-push-first,w600,sMM-$lv-push-rest,B,w32,sMM-$lv-pop-first,w600,sMM-$lv-pop-rest,L1,w500,L1,w600,A,w32,sMM-$lv-open-first,w1200,B,w1000,q"
done
fresh
run2 mm_row "$DISP,D,D,D,D,D,D,D,w300,sMM-row-off,R,w300,sMM-row-mild,R,w300,sMM-row-max,L,L,q"

# ------------------------------------------------------ GI: game info
echo "== GI: the game's metadata: the line under the name, Game info =="
gi_list() {
	cat >"$PGROOT/share/roms/snes/gamelist.xml" <<'EOF'
<?xml version="1.0"?>
<gameList>
  <game>
    <path>./mario.smc</path>
    <name>Super Mario World</name>
    <desc>Mario and Luigi set out for Dinosaur Land, a world of green hills, ghost houses and fortresses, to rescue Princess Toadstool from Bowser and his seven Koopalings.

On the way they meet Yoshi, a friendly dinosaur who eats enemies, spits shells and flies with a blue shell in his mouth. Every land has secret exits that open new paths on the map, and the Star Road links them all.

The game has 96 exits in all. Finding every one opens the Special Zone, eight hard levels named after surfing slang, and changes the colours of the whole map.

Two players take turns: one plays Mario, the other Luigi, and lives can be passed from one to the other on the map.</desc>
    <rating>0.55</rating>
    <releasedate>19901121T000000</releasedate>
    <developer>Nintendo EAD</developer>
    <publisher>Nintendo</publisher>
    <genre>Platform, Action</genre>
    <players>1-2</players>
  </game>
  <game>
    <path>./sonic.smc</path>
    <name>Sonic</name>
    <rating>0.65</rating>
    <releasedate>19910623T000000</releasedate>
  </game>
</gameList>
EOF
}
for th in L D; do
	fresh; gi_list
	[ $th = D ] && cfg_add theme=dark
	run2 gi$th "w300,A,w1300,sGI-$th-sonic-line,R,w800,sGI-$th-mario-line,R,w800,sGI-$th-zelda-noline,L,w800,X,w200,sGI-$th-options,A,w400,sGI-$th-info-top,D,D,w600,sGI-$th-info-scrolled,R2,R2,R2,w600,sGI-$th-info-end,B,w300,sGI-$th-back-options,B,w300,L,w800,X,w200,A,w400,sGI-$th-info-sonic,B,B,w300,R,R,w800,X,w200,A,w400,sGI-$th-info-zelda,B,B,w300,q"
done

# ------------------------------------------------- OV: the volume pill
echo "== OV: the volume / brightness pill =="
ovseed() { printf 'seq=5\nkind=volume\npercent=30\n' >"$PGROOT/run/x7-overlay.state"; }
OVRUN='w600,sOV-@-none,Woverlay=seq=6;kind=volume;percent=40,w48,sOV-@-fadein-mid,w300,sOV-@-vol-40,Woverlay=seq=7;kind=volume;percent=80,w48,sOV-@-vol-80-update,w1520,sOV-@-fadeout-mid,w300,sOV-@-gone,Woverlay=seq=8;kind=brightness;percent=60,w300,sOV-@-bright-60,Woverlay=seq=9;kind=volume;percent=0,w100,sOV-@-mute,Woverlay=seq=10;kind=volume;percent=100,w100,sOV-@-vol-100,w2200,sOV-@-after,Woverlay=seq=10;kind=volume;percent=50,w300,sOV-@-same-seq,q'
for th in L D; do
	for fd in 0 1; do
		sfx=; env=
		[ $fd = 1 ] && { sfx=-fd; env=X7FE_FULLDIRTY=1; }
		fresh; ovseed
		[ $th = D ] && cfg_add theme=dark
		run2 ovh$th$fd "${OVRUN//@/$th-home$sfx}" $env
		fresh; ovseed
		[ $th = D ] && cfg_add theme=dark
		run2 ovp$th$fd "R1,w500,R1,w600,${OVRUN//@/$th-page$sfx}" $env
	done
done
# no file at the start: the first one is a step to show
fresh
run2 ovfirst "w600,Woverlay=seq=1;kind=volume;percent=40,w300,sOV-first-file,q"
# the file there and still, nothing shown: no frame drawn for it
fresh; ovseed
run2 ovidle "R1,w500,R1,w600,w4000,q"

# ------------------------------------------- BT: the battery's percent
echo "== BT: the header's battery from x7-hwmon's smoothed percent =="
btseed() { printf '%b' "$1" >"$PGROOT/run/x7-battery.state"; }
fresh
run2 bt_sysfs "w1500,sBT-sysfs-86-charging,R1,w500,R1,w600,D,D,D,D,D,D,D,D,D,A,w800,D,D,D,D,D,D,D,D,w600,sBT-about-sysfs,q"
fresh; btseed 'percent=63\ncharging=0\ncharger=0\npercent_raw=78\n'
run2 bt_63 "w1500,sBT-state-63,R1,w500,R1,w600,D,D,D,D,D,D,D,D,D,A,w800,D,D,D,D,D,D,D,D,w600,sBT-about-state-63,q"
fresh; btseed 'percent=86\ncharging=1\n'
run2 bt_86 "w1500,sBT-state-86-charging,q"
fresh; btseed 'percent=-1\ncharging=0\n'
run2 bt_none "w1500,sBT-state-none-yet,q"
fresh
run2 bt_late "w1500,Wbattery=percent=55;charging=0,w1500,sBT-state-55-later,q"

# ---------------------------------------------------------- AP: the apps
echo "== AP: the Apps tab =="
APPSRC=$REPO/br2-external/board/r36sx/overlay/usr/share/x7game/apps
ap_tree() {
	local d="$PGROOT/usr/share/x7game/apps" i n
	mkdir -p "$d"
	cp "$APPSRC/retroarch.app" "$APPSRC/pcsx4all.app" "$d/"
	printf 'Name=Music\nIcon=music\nOrder=30\nExec=--app music\n' >"$d/zz-music.app"
	printf 'Name=Alpha Notes\nExec=--app notes\n' >"$d/a-notes.app"
	printf 'Name=Broken\nOrder=5\n' >"$d/broken.app"
	printf '# a comment\n  Name = Into The Breach Extended Edition Deluxe  \nExec=--app itb\nOrder=abc\nFoo=bar\nno equals here\n' >"$d/itb.app"
	i=40
	for n in Calculator Clock Files Weather; do
		printf 'Name=%s\nOrder=%d\nExec=--app %s\n' "$n" $i "$n" >"$d/$n.app"
		i=$((i + 10))
	done
}

# three good card apps (one with a localised name, one with a bad icon,
# one with a colour icon) and five malicious folders, plus a valid app
# whose icon file is not an icon: exactly §5's AP fixture
ap_icon_bytes() {	# ap_icon_bytes <folder>: hello's mask, color's RGB565
	python3 -B -c '
import sys
sys.path.insert(0, "tools/apps")
import x7icon
d = sys.argv[1]
open(d + "/hello/icon.x7i", "wb").write(
    x7icon.encode_mask(32, 32, [255] * 1024))
open(d + "/color-app/colour.x7c", "wb").write(
    x7icon.encode_colour(32, 32, [0xf800] * 1024))
open(d + "/badicon/icon.x7i", "wb").write(b"not an icon")
' "$1"
}
ap_hello_tree() {
	local d="$PGROOT/share/apps/hello"
	mkdir -p "$d"
	printf 'Id=hello\nName=Hello\nName.pt-BR=Olá\nVersion=1.0\nAuthor=Ann\nEntry=run.sh\nPermissions=display,input\nIcon=icon\n' >"$d/app.conf"
	printf '#!/bin/sh\nexit 0\n' >"$d/run.sh"
	mkdir -p "$PGROOT/share/apps/color-app" "$PGROOT/share/apps/badicon"
	python3 -B -c '
import sys
sys.path.insert(0, "tools/apps")
import x7icon
open(sys.argv[1] + "/hello/icon.x7i", "wb").write(
    x7icon.encode_mask(32, 32, [255] * 1024))
' "$PGROOT/share/apps"
}
ap_user_tree() {
	local d="$PGROOT/share/apps"
	ap_hello_tree
	mkdir -p "$d"/{game-night,color-app,badicon,badid,bighuge,linkconf,trav,ctlkey}
	printf 'Id=game-night\nName=Game Night\nEntry=run.sh\nRoot=ask\nPermissions=display,input,storage.games\n' >"$d/game-night/app.conf"
	printf '#!/bin/sh\nexit 0\n' >"$d/game-night/run.sh"
	printf 'Id=color-app\nName=Color App\nEntry=run.sh\nIconColor=colour\n' >"$d/color-app/app.conf"
	printf '#!/bin/sh\nexit 0\n' >"$d/color-app/run.sh"
	printf 'Id=badicon\nName=Bad Icon\nEntry=run.sh\nIcon=icon\n' >"$d/badicon/app.conf"
	# the five folders the scan must refuse, each for its own reason
	printf 'Id=other\nName=X\nEntry=run.sh\n'        >"$d/badid/app.conf"
	{ printf 'Id=bighuge\nName=X\nEntry=run.sh\n'; head -c 9000 /dev/zero; } >"$d/bighuge/app.conf"
	printf 'Id=trav\nName=X\nEntry=../../etc/passwd\n' >"$d/trav/app.conf"
	ln -s hello/app.conf "$d/linkconf/app.conf"
	printf 'Id=ctlkey\nName=X\nEntry=run.sh\nK\001ey=1\n' >"$d/ctlkey/app.conf"
	ap_icon_bytes "$d"
	# the phase A launch tests predate the first-start gate: hello has
	# already been answered, so A still starts it straight away
	mkdir -p "$PGROOT/boot/x7game/apps"
	printf 'asked=1\n' >"$PGROOT/boot/x7game/apps/hello.perms"
}
for th in L D; do
	fresh; ap_tree
	[ $th = D ] && cfg_add theme=dark
	run2 ap$th "R1,w600,sAP-$th-grid,R,w200,sAP-$th-focus-2,D,D,w600,sAP-$th-scrolled,U,U,w600,sAP-$th-top-again,L,X,w300,sAP-$th-options,D,D,A,w300,sAP-$th-confirm,B,B,R,X,w300,sAP-$th-options-pcsx4all,B,Y,w300,sAP-$th-sorted-alpha,q"
	cp "$PGROOT/$CFG" "$LOG/ap$th.cfg"
done
# A starts the app through x7-launch; back on the tab, the focus kept
FAKEAPP='printf "%s %s\n" "$0" "$*" >"'$PGROOT'/run/app-args"; printf "%s\n" "$X7_EXTERNAL_MENU" >"'$PGROOT'/run/app-env"; printf "pcsx4all\n" >"'$PGROOT'/run/x7-emu.app"; exit 0'
fresh; ap_tree
run2 aplaunch "R1,w600,R,w300,sAP-before-launch,A,w2000,sAP-after-launch,q" X7FE_FAKE_GAME="$FAKEAPP"
cp "$PGROOT/run/app-args" "$LOG/aplaunch.args" 2>/dev/null || echo none >"$LOG/aplaunch.args"
cp "$PGROOT/run/app-env" "$LOG/aplaunch.env" 2>/dev/null || echo none >"$LOG/aplaunch.env"
test -e "$PGROOT/run/x7-emu.app" && echo present >"$LOG/aplaunch.appfile" || echo gone >"$LOG/aplaunch.appfile"
# Reset RetroArch settings: the command, the toast; refused while an
# emulator runs (exit 4)
fresh; ap_tree
run2 apreset "R1,w600,X,w200,D,D,A,w200,R,w100,sAP-L-confirm-reset-picked,A,w400,sAP-L-reset-toast,q" X7FE_FAKE_RESET='printf "%s %s\n" "$0" "$*" >"'$PGROOT'/run/reset-args"; exit 0'
cp "$PGROOT/run/reset-args" "$LOG/apreset.args" 2>/dev/null || echo none >"$LOG/apreset.args"
fresh; ap_tree
run2 apreset4 "R1,w600,X,w200,D,D,A,w200,R,A,w400,sAP-L-reset-refused,q" X7FE_FAKE_RESET='exit 4'
fresh; ap_tree
run2 apcancel "R1,w600,X,w200,D,D,A,w200,A,w400,sAP-L-reset-cancelled,q" X7FE_FAKE_RESET='printf x >"'$PGROOT'/run/reset-args"; exit 0'
test -e "$PGROOT/run/reset-args" && echo ran >"$LOG/apcancel.ran" || echo not >"$LOG/apcancel.ran"
# AP-U: the Apps tab's options uninstalls a card app: tile and files go in
# the same run. A built-in's options have no Uninstall row.
fresh; ap_tree; ap_user_tree
mkdir -p "$PGROOT/share/appdata/hello"
printf 'data\n' >"$PGROOT/share/appdata/hello/save"
run2 apuninst "R1,w600,D,w200,D,w200,R,w200,R,w200,R,w200,sAP-U-grid,X,w300,sAP-U-options,D,D,A,w300,sAP-U-confirm,D,R,A,w1500,sAP-U-done,q"
for n in app perms data; do
	case $n in
	app) p="$PGROOT/share/apps/hello" ;;
	perms) p="$PGROOT/boot/x7game/apps/hello.perms" ;;
	data) p="$PGROOT/share/appdata/hello" ;;
	esac
	test -e "$p" && echo present >"$LOG/apuninst.$n" || echo gone >"$LOG/apuninst.$n"
done
fresh; ap_tree
run2 apbuiltin "R1,w600,X,w300,sAP-U-builtin-options,q"
# the in-game menu while an app runs: Continue and Exit App only
fn_tree
printf 'retroarch\n' >"$PGROOT/run/x7-emu.app"
run2 apfn "w500,A,w1500,A,w4500,FN,!state,sAP-fn-app-menu,D,sAP-fn-app-exit,B,w100" X7FE_FAKE_GAME="$FNGAME"
rm -rf "$PGFN"

# --------------------------------------- AP2: the card apps (phase A)
echo "== AP2: card apps in the Apps tab =="
# A1: the order line and the five refusals; A3: Name.<lang>;
# A4: a good/damaged/colour icon on a tile
fresh; ap_tree; ap_user_tree
run2 ap2order 'R1,w600,sAP2-order-grid,Y,w300,sAP2-sorted,q'
fresh; ap_tree; ap_user_tree; cfg_add language=pt-BR
run2 ap2lang 'R1,w600,sAP2-lang,q'
# A2: A on a card app starts exactly "x7-launch --userapp <id>"
fresh; ap_tree; ap_user_tree
AP2_FAKE='printf "%s %s\n" "$0" "$*" >"'$PGROOT'/run/app2-args"; printf "%s\n" "$X7_EXTERNAL_MENU" >"'$PGROOT'/run/app2-env"; exit 0'
run2 ap2launch 'R1,w600,Y,w400,U,w300,A,w1800,sAP2-after-launch,q' X7FE_FAKE_GAME="$AP2_FAKE"
cp "$PGROOT/run/app2-args" "$LOG/ap2launch.args" 2>/dev/null || echo none >"$LOG/ap2launch.args"
cp "$PGROOT/run/app2-env" "$LOG/ap2launch.env" 2>/dev/null || echo none >"$LOG/ap2launch.env"
# A5: Y keeps the focus on a card app, not the first app sharing app.conf
fresh; ap_tree; ap_user_tree
run2 ap2focus 'R1,w600,Y,w400,U,L,w300,sAP2-focus-before,Y,w300,sAP2-focus-after,q'
# A6: a folder copied in after the first scan appears on a tab entry
fresh; ap_tree
run2 ap2rescanref 'R1,w600,sAP2-rescan-ref,q'
fresh; ap_tree
( sleep 0.25; ap_hello_tree ) &
ap2_writer=$!
run2 ap2rescan 'w200,R1,w600,sAP2-rescan-apps,q'
wait "$ap2_writer"
# A7: a box started from the USB shell blocks a second start
fresh; ap_tree; ap_user_tree
setsid sh -c 'sleep 300 & wait' &
ap2_box=$!
mkdir -p "$PGROOT/proc/$ap2_box"
printf 'x7-sandbox\n' >"$PGROOT/proc/$ap2_box/comm"
printf 'Name:\tx7-sandbox\nState:\tS (sleeping)\nPPid:\t5555\n' >"$PGROOT/proc/$ap2_box/status"
printf '%s\n' "$ap2_box" >"$PGROOT/run/x7-app.pid"
AP2_BOX_FAKE='printf ran >"'$PGROOT'/run/app2-box-args"; exit 0'
run2 ap2box 'R1,w600,Y,w400,U,w300,A,w800,sAP2-box-blocked,q' X7FE_FAKE_GAME="$AP2_BOX_FAKE" X7FE_PROC="$PGROOT/proc"
kill -TERM -- -"$ap2_box" 2>/dev/null
test -e "$PGROOT/run/app2-box-args" && echo ran >"$LOG/ap2box.ran" || echo not >"$LOG/ap2box.ran"
# A8: the status reaches the toast (the exact string is phase E)
fresh; ap_tree; ap_user_tree
run2 ap2e125 'R1,w600,Y,w400,U,w300,A,w1800,sAP2-exit125,q' X7FE_FAKE_GAME='exit 125'

# ------------------------------------- AP3: grants and the prompt (phase B)
echo "== AP3: app permissions =="
# four card apps: display+input, a note-only network, a storage area and a
# Root=ask app. A headless hook (X7FE_PERM_FORCE_ID) picks which one the
# prompt is for, so the tests do not depend on where the focus lands.
ap_perm_tree() {
	local d="$PGROOT/share/apps"
	mkdir -p "$d"/hello "$d"/netapp "$d"/stor "$d"/rooter
	printf 'Id=hello\nName=Hello\nVersion=1.0\nAuthor=Ann\nEntry=run.sh\nPermissions=display,input\n' >"$d/hello/app.conf"
	printf '#!/bin/sh\nexit 0\n' >"$d/hello/run.sh"
	printf 'Id=netapp\nName=Net App\nEntry=run.sh\nPermissions=display,network\n' >"$d/netapp/app.conf"
	printf '#!/bin/sh\nexit 0\n' >"$d/netapp/run.sh"
	printf 'Id=stor\nName=Storage App\nEntry=run.sh\nPermissions=storage.games\n' >"$d/stor/app.conf"
	printf '#!/bin/sh\nexit 0\n' >"$d/stor/run.sh"
	printf 'Id=rooter\nName=Rooter\nAuthor=Ann\nVersion=1\nEntry=run.sh\nRoot=ask\nPermissions=display\n' >"$d/rooter/app.conf"
	printf '#!/bin/sh\nexit 0\n' >"$d/rooter/run.sh"
}
BP_FAKE='printf "%s %s\n" "$0" "$*" >>"'$PGROOT'/run/app-args"; exit 0'
perm_perms() { cp "$PGROOT/boot/x7game/apps/$1.perms" "$LOG/$2" 2>/dev/null || echo none >"$LOG/$2"; }
perm_args() { cp "$PGROOT/run/app-args" "$LOG/$1" 2>/dev/null || echo none >"$LOG/$1"; }
# PIN 0000 (boot_lock=0 so the start-up lock does not get in the way)
ap_sec_pin() {
	local dir=$1 salt=00112233445566778899aabbccddeeff
	mkdir -p "$dir"
	local hash
	hash=$(python3 -I -c 'import hashlib,sys
print(hashlib.pbkdf2_hmac("sha256", b"0000", bytes.fromhex(sys.argv[1]), 1).hex())' "$salt")
	printf 'version=1\npin_len=4\npin_iters=1\npin_salt=%s\npin_hash=%s\nboot_lock=0\nchild=%s\n' \
		"$salt" "$hash" "${2:-0}" >"$dir/security"
	chmod 600 "$dir/security"
}
# a local x7-launch for the frontend <-> launcher fingerprint contract
ap_x7launch() {
	local apxT=$PGROOT apxL=$PGROOT/x7-launch
	local apxOVL=$REPO/br2-external/board/r36sx/overlay
	mkdir -p "$apxT/bin" "$apxT/libexec" "$apxT/usrshare" \
		 "$apxT/share/system/logs" "$apxT/share/appdata" \
		 "$apxT/boot/x7game/apps"
	cp -a "$apxT/usr/share/x7game" "$apxT/usrshare/" 2>/dev/null
	cp "$apxOVL/usr/bin/x7-launch" "$apxL"
	cp "$apxOVL"/usr/libexec/x7-launch-*.sh "$apxT/libexec/"
	T="$apxT" perl -pi -e '
		BEGIN { $T = $ENV{T} }
		s{/usr/libexec/x7-launch-}{$T/libexec/x7-launch-}g;
		s{/usr/share/}{\@USRSHARE\@}g;
		s{(?<![\w./-])/share}{$T/share}g;
		s{\@USRSHARE\@}{$T/usrshare/}g;
		s{(?<![\w./-])/run/}{$T/run/}g;
		s{^UA_BOOT=.*}{UA_BOOT=$T/boot/x7game};
		s{^SANDBOX=.*}{SANDBOX=$T/bin/sandbox};
		s{^CHILDMODE=.*}{CHILDMODE=$T/libexec/x7-childmode};
		s{/usr/libexec/x7-apppid\.sh}{$T/libexec/x7-apppid.sh}g;
		s{^RELEASE=.*}{RELEASE=$T/etc/x7game-release};
	' "$apxL" "$apxT"/libexec/x7-launch-*.sh
	sed "s|/share|$apxT/share|g" "$apxOVL/usr/libexec/x7-apppid.sh" \
		>"$apxT/libexec/x7-apppid.sh"
	printf '#!/bin/sh\nfor a in "$@"; do printf "%%s\\n" "$a"; done > %s/launch-args\n' "$apxT" >"$apxT/bin/sandbox"
	printf '#!/bin/sh\nexit 0\n' >"$apxT/bin/mountpoint"
	printf '#!/bin/sh\nexit 1\n' >"$apxT/bin/pidof"
	printf '#!/bin/sh\nexit 1\n' >"$apxT/libexec/x7-childmode"
	chmod +x "$apxT/bin/"* "$apxT/libexec/"* "$apxL"
}
ap_launch() { # <out file>: run the local x7-launch over rooter
	rm -f "$PGROOT/launch-args"
	env -i PATH="$PGROOT/bin:/usr/bin:/bin" sh "$PGROOT/x7-launch" \
	    --userapp rooter >"$LOG/$1.out" 2>&1
	cp "$PGROOT/launch-args" "$LOG/$1" 2>/dev/null || echo none >"$LOG/$1"
}
# the independent Python reference of tests/boot/run-tests.sh:1490
ap_fingerprint() { # <folder> -> stdout
	python3 -I - "$1" <<'EOF'
import hashlib, os, sys
top = sys.argv[1]
rows = []
for d, _, files in os.walk(top):
    for f in files:
        p = os.path.join(d, f)
        b = open(p, 'rb').read()
        rows.append((os.path.relpath(p, top), b))
lst = ''.join('%s  %d  %s\n' % (hashlib.sha256(b).hexdigest(), len(b), r)
              for r, b in sorted(rows, key=lambda x: x[0].encode()))
folder = hashlib.sha256(lst.encode()).hexdigest()
fp = 'rooter\nAnn\nrun.sh\n1\n\n%s\n' % folder
print(hashlib.sha256(fp.encode()).hexdigest())
EOF
}

# B9: first start writes the grants atomically, no *.tmp, no asked
fresh; ap_perm_tree
run2 b9 'R1,w600,Y,w400,U,w300,A,w300,sPB9-prompt,A,w300,sPB9-display,D,w200,D,D,A,w2000,sPB9-launched,q' \
	X7FE_PERM_FORCE_ID=hello X7FE_FAKE_GAME="$BP_FAKE"
perm_perms hello b9.perms
perm_args b9.args
ls -a "$PGROOT/boot/x7game/apps/" 2>/dev/null >"$LOG/b9.files"

# B10: Cancel writes asked=1, grants nothing, does not launch; second A does
fresh; ap_perm_tree
run2 b10 'R1,w600,Y,w400,U,w300,A,w300,sPB10-prompt,B,w300,sPB10-cancelled,A,w2000,sPB10-second,q' \
	X7FE_PERM_FORCE_ID=hello X7FE_FAKE_GAME="$BP_FAKE"
perm_perms hello b10.perms
perm_args b10.args

# B11: storage is RO on first grant; the choice writes RO / RW
fresh; ap_perm_tree
run2 b11 'R1,w600,Y,w400,U,w300,A,w300,sPB11-prompt,A,w300,sPB11-ro,D,w200,R,w300,sPB11-rw,D,D,A,w2000,q' \
	X7FE_PERM_FORCE_ID=stor X7FE_FAKE_GAME="$BP_FAKE"
perm_perms stor b11.perms

# B12: only requested keys are listed; network is a note, not a switch
fresh; ap_perm_tree
run2 b12 'R1,w600,Y,w400,U,w300,A,w300,sPB12-prompt,q' X7FE_PERM_FORCE_ID=netapp

# B13: the written root_author is x7-launch's fingerprint
fresh; ap_perm_tree; ap_x7launch
run2 b13 'R1,w600,Y,w400,U,w300,A,w300,D,w200,A,w300,sPB13-confirm,R,w200,A,w300,sPB13-confirm2,R,w200,A,w600,sPB13-root,q' \
	X7FE_PERM_FORCE_ID=rooter
perm_perms rooter b13.perms
ap_fingerprint "$PGROOT/share/apps/rooter" >"$LOG/b13.expected"
ap_launch b13.launchargs
echo 'helper v2' >"$PGROOT/share/apps/rooter/run.sh"
ap_launch b13.changedargs
ap_fingerprint "$PGROOT/share/apps/rooter" >"$LOG/b13.changed"

# B14: root asks twice and the PIN wheel comes up (B on it = refused)
fresh; ap_perm_tree; ap_sec_pin "$PGROOT/s14sec" 0
run2 b14 'R1,w600,Y,w400,U,w300,A,w300,D,w200,A,w300,sPB14-confirm,R,w200,A,w300,sPB14-wheel,U,A,U,A,U,A,U,A,w600,sPB14-root,q' \
	X7FE_PERM_FORCE_ID=rooter X7FE_SEC_DIR="$PGROOT/s14sec"
perm_perms rooter b14.perms
fresh; ap_perm_tree; ap_sec_pin "$PGROOT/s14bsec" 0
run2 b14b 'R1,w600,Y,w400,U,w300,A,w300,D,w200,A,w300,R,w200,A,w300,B,w300,sPB14b-refused,q' \
	X7FE_PERM_FORCE_ID=rooter X7FE_SEC_DIR="$PGROOT/s14bsec"
perm_perms rooter b14b.perms

# B15: a revoked storage grant reaches the launcher
fresh; ap_perm_tree; ap_x7launch
run2 b15grant 'R1,w600,Y,w400,U,w300,A,w300,A,w300,D,w200,R,w300,D,D,A,w2000,q' \
	X7FE_PERM_FORCE_ID=stor X7FE_FAKE_GAME="$BP_FAKE" X7FE_PERM_FORCE_PROMPT=1
# the second prompt: turn storage back off
run2 b15 'R1,w600,Y,w400,U,w300,A,w300,A,w300,D,D,A,w2000,q' \
	X7FE_PERM_FORCE_ID=stor X7FE_FAKE_GAME="$BP_FAKE" X7FE_PERM_FORCE_PROMPT=1
perm_perms stor b15.perms
ap_launch b15.launchargs

# B16: a link at <id>.perms and a forged id both refuse to write
fresh; ap_perm_tree
mkdir -p "$PGROOT/boot/x7game/apps"
printf 'keep\n' >"$PGROOT/boot/x7game/outside"
ln -s "$PGROOT/boot/x7game/outside" "$PGROOT/boot/x7game/apps/hello.perms"
run2 b16 'R1,w600,Y,w400,U,w300,A,w300,A,w300,q' \
	X7FE_PERM_FORCE_ID=hello X7FE_FAKE_GAME="$BP_FAKE"
cp "$PGROOT/boot/x7game/outside" "$LOG/b16.outside" 2>/dev/null
readlink "$PGROOT/boot/x7game/apps/hello.perms" >"$LOG/b16.link" 2>/dev/null
fresh; ap_perm_tree
run2 b16forged 'R1,w600,Y,w400,U,w300,A,w600,q' X7FE_PERM_FORCE_ID=../evil
find "$PGROOT/boot/x7game" -maxdepth 3 -type f 2>/dev/null | sed "s|$PGROOT||" | sort >"$LOG/b16.tree"

# B17: child mode never prompts and never grants root
fresh; ap_perm_tree; ap_sec_pin "$PGROOT/s17sec" 1
run2 b17 'R1,w600,Y,w400,U,w300,A,w2000,sPB17-launched,q' \
	X7FE_PERM_FORCE_ID=rooter X7FE_SEC_DIR="$PGROOT/s17sec" X7FE_FAKE_GAME="$BP_FAKE"
perm_perms rooter b17.perms
perm_args b17.args

# ------------------------------------- SE: Settings > Apps (phase C)
echo "== SE: Settings > Apps =="
# two built-ins (Order 10/20) and two card apps (ORDER_NONE, sorted by name:
# Game Night then Hello). The perms files say the first-start prompt was
# answered, so Open starts straight through the gate.
ap_apps_page_tree() {
	local d="$PGROOT/usr/share/x7game/apps" u="$PGROOT/share/apps"

	mkdir -p "$d"
	cp "$APPSRC/retroarch.app" "$APPSRC/pcsx4all.app" "$d/"
	mkdir -p "$u/hello" "$u/game-night"
	printf 'Id=hello\nName=Hello\nVersion=1.0\nAuthor=Ann\nDescription=A tiny app.\nEntry=run.sh\nPermissions=display,input\n' >"$u/hello/app.conf"
	printf '#!/bin/sh\nexit 0\n' >"$u/hello/run.sh"
	printf 'Id=game-night\nName=Game Night\nEntry=run.sh\nRoot=ask\nPermissions=display,input,storage.games\n' >"$u/game-night/app.conf"
	printf '#!/bin/sh\nexit 0\n' >"$u/game-night/run.sh"
	mkdir -p "$PGROOT/boot/x7game/apps"
	printf 'asked=1\n' >"$PGROOT/boot/x7game/apps/hello.perms"
	printf 'asked=1\n' >"$PGROOT/boot/x7game/apps/game-night.perms"
}
SE_NAV='R1,w600,R1,w600,D,D,D,D,D,D,w300'

# C18: the entry's place (after Customization, before Security) and subtitle
fresh; ap_tree
run2 se18 "$SE_NAV,sSE18-settings,q"

# C19: the list: built-ins first, each name, "Version · Author", size
fresh; ap_apps_page_tree
run2 se19 "$SE_NAV,A,w500,sSE19-list,q"

# C20: A opens the app page: icon, Version, Author, Description
fresh; ap_apps_page_tree
run2 se20 "$SE_NAV,A,w300,D,D,D,A,w600,sSE20-app,q"

# C21: Force stop greyed until a box runs, then A stops the group
fresh; ap_apps_page_tree
run2 se21off "$SE_NAV,A,w300,D,D,D,A,w300,sSE21-off,q"
fresh; ap_apps_page_tree
sleep 300 &			# comm is not a box name: end_orphans leaves it
se21box=$!
mkdir -p "$PGROOT/proc/$se21box"
printf 'sleeper\n' >"$PGROOT/proc/$se21box/comm"
printf '/share/apps/hello/run.sh\n' >"$PGROOT/proc/$se21box/cmdline"
printf '%s\n' "$se21box" >"$PGROOT/run/x7-app.pid"
run2 se21on "$SE_NAV,A,w300,D,D,D,A,w300,R,A,w300,sSE21-stopped,q" \
	X7FE_PROC="$PGROOT/proc"
test -e "$PGROOT/run/x7-app.pid" && echo present >"$LOG/se21.pidfile" || \
	echo gone >"$LOG/se21.pidfile"
kill -TERM -- -"$se21box" 2>/dev/null

# C22: a built-in shows "Part of X7 Game" and no Uninstall row
fresh; ap_apps_page_tree
run2 se22 "$SE_NAV,A,w300,A,w600,sSE22-builtin,q"

# C23: Show in child mode is a settings toggle now; A flips the rule
fresh; ap_apps_page_tree
run2 se23 "$SE_NAV,A,w300,D,D,D,A,w300,D,w200,D,w200,D,w200,A,w600,sSE23-child,q" \
	X7FE_SEC_DIR="$PGROOT/boot/x7game"

# C24: Permissions opens B's page; the Apps-tab prompt agrees on the rows
fresh; ap_apps_page_tree
run2 se24 "$SE_NAV,A,w300,D,D,D,A,w300,D,A,w600,sSE24-perms,q"
fresh; ap_perm_tree
run2 se24prompt 'R1,w600,Y,w400,U,w300,A,w300,sSE24-prompt,q' \
	X7FE_PERM_FORCE_ID=hello X7FE_FAKE_GAME="$BP_FAKE"

# ----------------------- API: the Apps tab's X > App Info (Android's App info)
# A card app's options list Open, App Info, Uninstall; App Info closes the
# panel and slides the Settings tab in on Settings > Apps > the app, with
# the Apps list below it: the page's own actions still work, and B goes
# back to the list. A built-in (RetroArch) opens its own page; in child
# mode Settings is hidden, so the row is not there.
fresh; ap_apps_page_tree
run2 apinfo "R1,w600,R,w200,R,w200,R,w300,sAPI-grid,X,w300,sAPI-options,D,A,w500,sAPI-app,D,A,w500,sAPI-perms,B,w500,B,w600,sAPI-list,q"
fresh; ap_apps_page_tree
run2 apinfora "R1,w600,sAPI-ra-grid,X,w300,sAPI-ra-options,D,A,w500,sAPI-ra-app,B,w600,sAPI-ra-list,q"
fresh; ap_apps_page_tree
ap_sec_pin "$PGROOT/apisec" 1
run2 apinfoch "R1,w600,R,w300,sAPI-ch-grid,X,w300,sAPI-ch-options,B,q" \
	X7FE_SEC_DIR="$PGROOT/apisec"

# ----------------------- ST: storage, Clear data, Uninstall (phase D)
echo "== ST: storage, Clear data and Uninstall =="

# allocated bytes of the plain files under a folder, as the C walker counts
# them (st_blocks * 512, never below st_size)
ap_alloc() { find "$1" -type f -printf '%b\n' |
	awk '{ s += $1 * 512 } END { printf "%d", s + 0 }'; }
st_mark() { printf '%s\n' "$2" >"$LOG/$1"; }

# D25: the app page shows both apps/<id> and appdata/<id>, with real sizes
ap_size_tree() {
	ap_apps_page_tree
	local f
	mkdir -p "$PGROOT/share/appdata/hello"
	for f in x y z; do head -c 4096 /dev/zero >"$PGROOT/share/apps/hello/$f"; done
	for f in a b c; do head -c 4096 /dev/zero >"$PGROOT/share/appdata/hello/$f"; done
}
fresh; ap_size_tree
run2 st25 "$SE_NAV,A,w300,D,D,D,A,w1000,sST25-sizes,q"
{
	ap_alloc "$PGROOT/share/apps/hello"
	printf '\n'
	ap_alloc "$PGROOT/share/appdata/hello"
	printf '\n'
} >"$LOG/st25.expected"

# D26: Clear data removes appdata/<id> only, makes the folder again and
# leaves a symlink into /boot (and /boot itself) untouched
fresh; ap_apps_page_tree
mkdir -p "$PGROOT/share/appdata/hello/sub"
printf 'save' >"$PGROOT/share/appdata/hello/save.dat"
printf 'save' >"$PGROOT/share/appdata/hello/sub/nested"
printf 'marker' >"$PGROOT/boot/st26-marker"
ln -s "$PGROOT/boot" "$PGROOT/share/appdata/hello/link"
run2 st26 "$SE_NAV,A,w300,D,D,D,A,w300,D,D,A,w100,R,w100,sST26-confirm,A,w1000,sST26-cleared,q"
for what in 'dir:-d' 'link:-L' 'save:-e' 'nested:-e' 'boot:-e' 'app:-e'; do
	n=${what%%:*}; t=${what#*:}
	case $n in
	dir)   p="$PGROOT/share/appdata/hello" ;;
	link)  p="$PGROOT/share/appdata/hello/link" ;;
	save)  p="$PGROOT/share/appdata/hello/save.dat" ;;
	nested) p="$PGROOT/share/appdata/hello/sub/nested" ;;
	boot)  p="$PGROOT/boot/st26-marker" ;;
	app)   p="$PGROOT/share/apps/hello/app.conf" ;;
	esac
	if [ "$t" = -L ]; then
		[ -L "$p" ] && echo kept || echo gone
	elif [ "$t" = -d ]; then
		[ -d "$p" ] && echo kept || echo gone
	else
		[ -e "$p" ] && echo kept || echo gone
	fi >"$LOG/st26.$n"
done

# D27: Uninstall's "Keep <size> of app data." checkbox is unchecked: the
# app folder, its .perms and the data folder all go; the Apps tab rescans
fresh; ap_apps_page_tree
mkdir -p "$PGROOT/share/appdata/hello"
printf 'save' >"$PGROOT/share/appdata/hello/save.dat"
run2 st27 "$SE_NAV,A,w300,D,D,D,A,w300,D,D,D,D,A,w300,sST27-confirm,D,R,A,w1000,sST27-done,L1,w500,sST27-tab,q"
for what in "app:$PGROOT/share/apps/hello" \
	    "perms:$PGROOT/boot/x7game/apps/hello.perms" \
	    "data:$PGROOT/share/appdata/hello/save.dat"; do
	n=${what%%:*}; p=${what#*:}
	if [ -e "$p" ]; then st_mark "st27.$n" kept; else st_mark "st27.$n" gone; fi
done
# D27b: A on the checkbox ticks it: the app and its .perms go, the data
# folder stays. The tick is a real checkbox, not an On/Off text row.
fresh; ap_apps_page_tree
mkdir -p "$PGROOT/share/appdata/hello"
printf 'save' >"$PGROOT/share/appdata/hello/save.dat"
run2 st27keep "$SE_NAV,A,w300,D,D,D,A,w300,D,D,D,D,A,w300,sST27keep-confirm,A,w300,sST27keep-checked,D,R,A,w1000,sST27keep-done,q"
for what in "app:$PGROOT/share/apps/hello" \
	    "perms:$PGROOT/boot/x7game/apps/hello.perms" \
	    "data:$PGROOT/share/appdata/hello/save.dat"; do
	n=${what%%:*}; p=${what#*:}
	if [ -e "$p" ]; then st_mark "st27keep.$n" kept; else st_mark "st27keep.$n" gone; fi
done
# Cancel leaves everything alone
fresh; ap_apps_page_tree
run2 st27cancel "$SE_NAV,A,w300,D,D,D,A,w300,D,D,D,D,A,w300,B,w500,sST27-cancel,q"
if [ -e "$PGROOT/share/apps/hello/app.conf" ]; then
	st_mark st27cancel.app kept
else
	st_mark st27cancel.app gone
fi

# D28: the safe walker refuses a link at the folder and a folder on another
# device; in both cases the target stays exactly as it was
fresh; ap_apps_page_tree
mkdir -p "$PGROOT/keepdata"
printf 'save' >"$PGROOT/keepdata/save.dat"
mkdir -p "$PGROOT/share/appdata"
ln -s "$PGROOT/keepdata" "$PGROOT/share/appdata/hello"
run2 st28link "$SE_NAV,A,w300,D,D,D,A,w300,D,D,A,R,A,w1000,sST28link-refused,q"
if [ -L "$PGROOT/share/appdata/hello" ]; then
	st_mark st28link.link kept
else
	st_mark st28link.link gone
fi
if [ -e "$PGROOT/keepdata/save.dat" ]; then
	st_mark st28link.target kept
else
	st_mark st28link.target gone
fi
# the parent is a link to a folder on another device: lstat's st_dev differs
fresh; ap_apps_page_tree
mkdir -p "$PGROOT/other-appdata/hello"
printf 'save' >"$PGROOT/other-appdata/hello/save.dat"
rm -rf "$PGROOT/share/appdata"
ln -s "$PGROOT/other-appdata" "$PGROOT/share/appdata"
run2 st28dev "$SE_NAV,A,w300,D,D,D,A,w300,D,D,A,R,A,w1000,sST28dev-refused,q"
if [ -e "$PGROOT/other-appdata/hello/save.dat" ]; then
	st_mark st28dev.target kept
else
	st_mark st28dev.target gone
fi

# D29: a fake app started from the shell ignores SIGTERM; Force stop sends
# SIGTERM to its group, then SIGKILL after the grace, and removes the pid
# file. The headless clock now advances in app_force_stop's wait, so both
# signals can be proved here.
fresh; ap_apps_page_tree
cat >"$PGROOT/run/st29app.sh" <<EOF
trap 'printf term >"$PGROOT/run/st29.sigterm"' TERM
while :; do sleep 300; done
EOF
setsid sh "$PGROOT/run/st29app.sh" &
st29box=$!
mkdir -p "$PGROOT/proc/$st29box"
printf 'sleeper\n' >"$PGROOT/proc/$st29box/comm"
printf '/share/apps/hello/run.sh\n' >"$PGROOT/proc/$st29box/cmdline"
printf '%s\n' "$st29box" >"$PGROOT/run/x7-app.pid"
run2 st29 "$SE_NAV,A,w300,D,D,D,A,w300,R,A,w1000,sST29-stopped,q" \
	X7FE_PROC="$PGROOT/proc"
# the box ignored TERM and loops for ever: only the frontend's SIGKILL
# can have ended it. A zombie still answers kill -0, so count it gone.
if kill -0 "$st29box" 2>/dev/null &&
   ! grep -q '^State:.*Z' /proc/"$st29box"/status 2>/dev/null; then
	st_mark st29.killing alive
else
	st_mark st29.killing killed
fi
kill -KILL -- -"$st29box" 2>/dev/null
kill -KILL "$st29box" 2>/dev/null
if [ -e "$PGROOT/run/x7-app.pid" ]; then
	st_mark st29.pidfile present
else
	st_mark st29.pidfile gone
fi
if [ -e "$PGROOT/run/st29.sigterm" ]; then
	st_mark st29.sigterm sent
else
	st_mark st29.sigterm none
fi

# ------------------------------------- MD: Material (Android 5 to 11)
echo "== MD: Material motion: curves, ripple, lift, toast corners =="
fresh
run2 mdease "q" X7FE_EASE_DUMP=1
for th in L D; do
	for fd in 0 1; do
		sfx=; env=
		[ $fd = 1 ] && { sfx=-fd; env=X7FE_FULLDIRTY=1; }
		# a Settings row: the 24-hour switch (A leaves the page up)
		fresh
		[ $th = D ] && cfg_add theme=dark
		run2 mdrow$th$fd "$TIME,D,D,w300,sMD-$th-row-before$sfx,A,w96,sMD-$th-row-mid$sfx,w600,sMD-$th-row-after$sfx,q" $env
		# a key of the keyboard (Search: a letter typed)
		fresh
		[ $th = D ] && cfg_add theme=dark
		run2 mdkey$th$fd "w300,ST,w400,sMD-$th-key-before$sfx,A,w96,sMD-$th-key-mid$sfx,w600,sMD-$th-key-after$sfx,q" $env
	done
	# the lift of an Apps tile: rising, risen
	fresh; ap_tree
	[ $th = D ] && cfg_add theme=dark
	run2 mdlift$th "R1,w600,sMD-$th-lift-0,R,w48,sMD-$th-lift-mid,w300,sMD-$th-lift-up,q"
	# the toast's corners
	fresh
	[ $th = D ] && cfg_add theme=dark
	run2 mdtoast$th "w300,T=Time_set,w600,sMD-$th-toast,q"
done
# Reduce motion: Mild has a shorter ripple, Max none (and the lift at once)
for lv in 0 1 2; do
	fresh
	[ $lv != 0 ] && cfg_add reduce_motion=$lv
	run2 mdlv$lv "$TIME,D,D,w300,A,w96,sMD-lv$lv-mid,w130,sMD-lv$lv-late,w600,sMD-lv$lv-after,q"
done
fresh
cfg_add reduce_motion=2
ap_tree
run2 mdliftmax "R1,w600,R,w16,sMD-max-lift-now,w300,sMD-max-lift-up,q"
# the theme cards: the chosen one lifted while their row has the focus
fresh
run2 mdcards "$DISP,w300,sMD-L-cards-focused,D,w400,sMD-L-cards-unfocused,q"
# a lift cut short by going to Home: no frames for it there
fresh; ap_tree
run2 mdhome "R1,w600,R,L1,w4000,q"
# a page opening and closing on the new curves (the frames in between)
fresh
run2 mdpage "$SYSTEM,w300,sMD-page-under,D,A,w64,sMD-page-open-mid,w500,sMD-page-over,B,w64,sMD-page-close-mid,w500,q"

# ------------------------------------------------- LG: the languages
echo "== LG: languages: every page in de, ru, ja, zh-CN, ar; switching; mirror =="
# (rtl_mirror_toks: the keys as a right-to-left UI takes them)
. "$PGDIR/rtlwalks.sh"
# the plural rules and a lookup, in every language
fresh
run2 lgdump "q" X7FE_I18N_DUMP=1
for lang in de ru ja zh-CN ar; do
	tour=${TOUR_GAMES//@/LG-$lang-}${TOUR_SET//@/LG-$lang-}
	more="w300,A,w1300,X,w200,A,w600,sLG-$lang-ginfo,B,w300,B,w300,B,w1500,R1,w600,sLG-$lang-apps-grid,X,w300,D,D,A,w300,sLG-$lang-apps-confirm,B,B,R1,w600,D,D,D,D,D,A,w600,sLG-$lang-custom,D,D,A,w600,sLG-$lang-custom-reset,B,w600,B,w600,D,D,A,w600,A,w600,sLG-$lang-languages,q"
	if [ $lang = ar ]; then
		# Arabic reads right to left: the side keys swap
		# (docs/RTL-PLAN.md 1.4), the Game page's R2 too (a jump
		# sideways), so the tour lands on the same pages (mirrored
		# whole: TOUR_GAMES ends in a comma, which a script mirrored
		# alone would lose)
		tour=$(rtl_mirror_toks "${tour//,R2,/,~R2,}")
		more=$(rtl_mirror_toks "$more")
	fi
	# the tour of the main pages and panels, then the Apps grid (with
	# apps), Customization and Game info
	fresh; ap_tree
	# the header clock on (off by default): the long tab names must
	# keep clear of it
	cfg_add dev_options=1 language=$lang clock_show=1
	run2 lgtour-$lang "$tour"
	fresh; ap_tree
	cfg_add language=$lang
	run2 lgmore-$lang "$more"
done
# the switch: System > Languages > Deutsch; everything German at once, the
# setting and the boot partition's copy written
fresh
run2 lgswitch "$SYSTEM,A,w600,sLG-switch-list,D,D,D,D,A,w900,sLG-switch-system,B,w600,sLG-switch-settings,q"
cp "$PGROOT/$CFG" "$LOG/lgswitch.cfg"
cat "$PGROOT/boot/x7game/language" >"$LOG/lgswitch.mirror" 2>/dev/null
fresh
cfg_add language=de
run2 lgde "$SYSTEM,w300,sLG-de-start-system,B,w600,sLG-de-start-settings,q"
# the copy on the boot partition says Japanese, X7DATA was not closed
# cleanly: the loading line and the repair question are Japanese; then
# X7DATA (no language= line) says English and the copy follows
fresh
mkdir -p "$PGROOT/boot/x7game"
printf 'ja\n' >"$PGROOT/boot/x7game/language"
: >"$PGROOT/run/x7-data.dirty"
run2 lgboot "w300,sLG-boot-repair,B,w600,sLG-boot-after,q"
cp "$OUT/boot.ppm" "$OUT/LG-boot-ja.ppm"
cat "$PGROOT/boot/x7game/language" >"$LOG/lgboot.mirror" 2>/dev/null
fresh
: >"$PGROOT/run/x7-data.dirty"
run2 lgboot-en "w300,sLG-boot-repair-en,q"
cp "$OUT/boot.ppm" "$OUT/LG-boot-en.ppm"
fresh
mkdir -p "$PGROOT/boot/x7game"
printf 'xx-garbage\n' >"$PGROOT/boot/x7game/language"
run2 lgboot-bad "w300,q"
cp "$OUT/boot.ppm" "$OUT/LG-boot-garbage.ppm"
# Reset all settings: back to English
fresh
cfg_add language=ru
run2 lgreset "$SYSTEM,D,D,D,D,D,D,D,D,A,w500,R,A,w900,sLG-reset-after,q"
cp "$PGROOT/$CFG" "$LOG/lgreset.cfg"
cat "$PGROOT/boot/x7game/language" >"$LOG/lgreset.mirror" 2>/dev/null
# game names in Japanese, Chinese and Russian from a gamelist, in an
# English and a Japanese UI
for lang in en ja; do
	fresh
	[ $lang = ja ] && cfg_add language=ja
	cat >"$PGROOT/share/roms/snes/gamelist.xml" <<'EOF'
<?xml version="1.0"?>
<gameList>
  <game><path>./mario.smc</path><name>スーパーマリオワールド</name></game>
  <game><path>./sonic.smc</path><name>超级马里奥：银河</name></game>
  <game><path>./zelda.smc</path><name>Легенда о Зельде</name></game>
</gameList>
EOF
	run2 lgnames-$lang "w300,A,w1300,sLG-names-$lang-1,R,w700,sLG-names-$lang-2,R,w700,sLG-names-$lang-3,q"
done
# a Chinese and a Japanese description: the 15 px text (the description,
# the rows, the line under the name, the options panel) has the common
# characters from the nearest baked size
for run in zh-CN:zh zh-CN:ja ja:ja en:ja; do
	ui=${run%%:*}; list=${run##*:}
	fresh
	[ $ui != en ] && cfg_add language=$ui
	if [ $list = zh ]; then
		cat >"$PGROOT/share/roms/snes/gamelist.xml" <<'EOF'
<?xml version="1.0"?>
<gameList>
  <game>
    <path>./mario.smc</path>
    <name>超级马力欧世界</name>
    <desc>马力欧和路易吉来到恐龙岛，穿过绿色的山丘、鬼屋和城堡，去救出被库巴抓走的公主。路上他们遇到了耀西，一只会吃掉敌人的友好恐龙。</desc>
    <developer>任天堂情报开发部</developer>
    <publisher>任天堂</publisher>
    <genre>平台，动作</genre>
  </game>
</gameList>
EOF
	else
		cat >"$PGROOT/share/roms/snes/gamelist.xml" <<'EOF'
<?xml version="1.0"?>
<gameList>
  <game>
    <path>./mario.smc</path>
    <name>スーパーマリオワールド</name>
    <desc>マリオとルイージは恐竜ランドへ向かい、緑の丘やおばけ屋敷、城をこえてピーチ姫を助け出す。途中で出会うヨッシーは敵を食べる仲間だ。</desc>
    <developer>任天堂情報開発本部</developer>
    <publisher>任天堂</publisher>
    <genre>アクション</genre>
  </game>
</gameList>
EOF
	fi
	tag=$ui-$list
	run2 lgdesc-$tag "w300,A,w1300,sLG-desc-$tag-games,X,w200,sLG-desc-$tag-options,A,w600,sLG-desc-$tag-info,q"
done

# ------------------------------------------- RV: the review's fixes
echo "== RV: the round 3 review's fixes =="
# the clock moves on inside each frame (Max: no fade): the toast and the
# pill must not stay up after they ended
for lv in 2 0; do
	for fd in 0 1; do
		sfx=; env=
		[ $fd = 1 ] && { sfx=-fd; env=X7FE_FULLDIRTY=1; }
		fresh
		[ $lv = 2 ] && cfg_add reduce_motion=2
		run2 rvskew$lv$fd "w300,sRV-skew$lv-before$sfx,T=Time_set,Woverlay=seq=1;kind=volume;percent=50,w300,sRV-skew$lv-up$sfx,w4500,sRV-skew$lv-after$sfx,q" X7FE_MIDFRAME_SKEW=8 $env
	done
done
# a step made in the game is not shown again when the frontend is back
fresh
printf 'seq=5\nkind=volume\npercent=30\n' >"$PGROOT/run/x7-overlay.state"
run2 rvgame "w300,A,w1300,A,w6000,sRV-after-game,q" X7FE_FAKE_GAME='printf "seq=6\nkind=volume\npercent=70\n" >"'$PGROOT'/run/x7-overlay.state"; exit 0'
# the toast over the colour page, and its fade there
for fd in 0 1; do
	sfx=; env=
	[ $fd = 1 ] && { sfx=-fd; env=X7FE_FULLDIRTY=1; }
	fresh
	run2 rvcol$fd "w300,A,w1300,X,w200,D,D,D,D,A,w400,T=Time_set,w48,sRV-colour-fadein$sfx,w300,sRV-colour-toast$sfx,q" $env
done
# the Search page under a fading toast: the query is not drawn over itself
for fd in 0 1; do
	sfx=; env=
	[ $fd = 1 ] && { sfx=-fd; env=X7FE_FULLDIRTY=1; }
	fresh
	run2 rvsearch$fd "w300,ST,w300,A,A,A,w300,T=Time_set,w48,sRV-search-fadein$sfx,w300,sRV-search-toast$sfx,w4000,sRV-search-after$sfx,q" $env
done
# gamelist descriptions: a name that decodes to markup makes no element,
# an exact path without a name is not the one taken, the marks the font
# lacks are made plain; ratings that are not plain decimals are none
fresh
cat >"$PGROOT/share/roms/snes/gamelist.xml" <<'EOF'
<?xml version="1.0"?>
<gameList>
  <game>
    <path>./mario.smc</path>
    <desc>FIRST, NO NAME</desc>
  </game>
  <game>
    <path>./mario.smc</path>
    <name>Mario &lt;/name&gt;&lt;/game&gt;&lt;game&gt;&lt;path&gt;./sonic.smc&lt;/path&gt;&lt;name&gt;Fake&lt;/name&gt;&lt;desc&gt;PHANTOM&lt;/desc&gt;&lt;/game&gt;</name>
    <desc>Mario &#8220;quoted&#8221; &#8216;single&#8217; &#8230; end &#8212; dash &lt;![CDATA[ kept</desc>
  </game>
  <game>
    <path>./sonic.smc</path>
    <name>Sonic</name>
    <desc><![CDATA[The real Sonic <b>description</b>]]></desc>
  </game>
</gameList>
EOF
printf '<gameList><game><path>./Chrono Cross</path><name>Chrono Cross</name><rating>inf</rating><releasedate>19991118</releasedate></game></gameList>\n' >"$PGROOT/share/roms/psx/gamelist.xml"
printf '<gameList><game><path>./mslug.zip</path><name>Game One</name><rating>nan</rating></game><game><path>./sf2ce.zip</path><name>Game Two</name><rating>0x1p-1</rating></game></gameList>\n' >"$PGROOT/share/roms/fbneo/gamelist.xml"
run2 rvgl "w300,A,w1300,X,w200,A,w400,B,B,w300,R,w800,X,w200,A,w400,B,B,w300,B,w1200,R,A,w1300,B,w1200,R,A,w1300,R,w600,q"

# ------------------------------------------------------------ T: toasts
echo "== T: the toast: look, fade, replace, Reduce motion =="
SHORT='T=Time_set'
LONG='T=You_are_now_4_steps_away_from_being_a_developer'
WRAP='T=X7DATA_still_has_problems:_check_the_card_on_a_PC_and_then_put_it_back_and_start_the_console_again'
ELLI='T=This_message_is_far_too_long_for_two_lines_of_a_toast_so_the_second_line_must_end_with_three_dots_where_the_text_is_cut_and_nothing_may_spill_out_of_the_box_at_all'
SETPG='R1,w500,R1,w600,'
# the look, both themes, on the Settings list and on Home
for th in L D; do
	fresh
	[ $th = D ] && cfg_add theme=dark
	run2 tlook$th "${SETPG}sT-$th-none,${SHORT},w400,sT-$th-short,${LONG},w100,sT-$th-long,${WRAP},w100,sT-$th-wrap,${ELLI},w100,sT-$th-ellipsis,L1,w500,L1,w4600,sT-$th-home-none,${SHORT},w400,sT-$th-home,q"
done
fresh
run2 tclassic "${SETPG}${SHORT},w400,sT-alt-classic-settings,L1,w500,L1,w600,${LONG},w400,sT-alt-classic-home,q" X7FE_TOAST_CLASSIC=1
# the fade, on a page drawn whole or not at all (the Settings list) and on
# Home (3D, floating); the same with every frame drawn whole must give the
# same pictures, the fades included
FADE='w600,sT-@-before,'"$SHORT"',w48,sT-@-fadein-mid,w400,sT-@-full,w3376,sT-@-fadeout-mid,w300,sT-@-after,q'
for fd in 0 1; do
	sfx=; env=
	[ $fd = 1 ] && { sfx=-fd; env=X7FE_FULLDIRTY=1; }
	fresh
	run2 tfs$fd "${SETPG}${FADE//@/settings$sfx}" $env
	fresh
	run2 tfh$fd "${FADE//@/home$sfx}" $env
done
# a new message while one is up: in place at once, no fade
fresh
run2 trepl "${SETPG}${SHORT},w400,sT-repl-before,${LONG},w48,sT-repl-after,q"
# Reduce motion: Mild fades in half the time, Max not at all
fresh
cfg_add reduce_motion=1
run2 tmild "${SETPG}${FADE//@/mild}"
fresh
cfg_add reduce_motion=2
run2 tmax "${SETPG}sT-max-before,${SHORT},w16,sT-max-1,w16,sT-max-2,w32,sT-max-3,w3700,sT-max-4,w48,sT-max-5,w48,sT-max-6,w300,sT-max-after,q"
# the in-game menu's toast: the game takes no commands (no command pipe)
for th in light dark; do
	fn_tree
	[ $th = dark ] && cfg_add theme=dark
	rm -f "$PGROOT/run/x7-emu.cmd"
	t=${th:0:1}; T=$(echo $t | tr a-z A-Z)
	run2 tig$t "w500,A,w1500,A,w4500,FN,!state,D,A,w100,A,w48,sT-ingame-$T-fadein-mid,w400,sT-ingame-$T,B,B,B,B,w100" \
	    X7FE_FAKE_GAME="$FNGAME" X7FE_NO_INFO=1
done
# the volume/brightness pill over the in-game menu: a step made in the game
# (seq 20) is not shown again, the menu's own steps are, in the dark look
for th in light dark; do
	fn_tree
	[ $th = dark ] && cfg_add theme=dark
	t=${th:0:1}; T=$(echo $t | tr a-z A-Z)
	run2 ovg$t "w500,A,w1500,A,w4500,Woverlay=seq=20;kind=volume;percent=90,w100,FN,!state,w300,sOVG-$T-none,Woverlay=seq=21;kind=volume;percent=40,w48,sOVG-$T-fadein-mid,w300,sOVG-$T-vol-40,Woverlay=seq=22;kind=brightness;percent=60,w100,sOVG-$T-bright-60,w1520,sOVG-$T-fadeout-mid,w300,sOVG-$T-gone,D,w100,sOVG-$T-down,B,w100" \
	    X7FE_FAKE_GAME="$FNGAME"
done
rm -rf "$PGFN"

# ---------------------------------------------- SH: the rows' hints
echo "== SH: the D-pad CHANGE hint, A's labels, the choice rows =="
STATE5='Wstate=brightness=255;dim_after_s=300;off_after_s=600;dimmed=0,w600'
# every kind of row on the Display page, focused in turn, both themes
for th in light dark; do
	fresh
	[ $th = dark ] && cfg_add theme=dark
	t=${th:0:1}; T=$(echo $t | tr a-z A-Z)
	run2 sh$t "$DISP,$STATE5,sSH-$T-cards,D,w300,sSH-$T-bar,D,w300,sSH-$T-dim,D,w300,sSH-$T-sleep,D,w300,sSH-$T-motion,A,w600,sSH-$T-radio,B,w600,q"
done
# Right on the last choice (5 min) goes round to the first (Never)
fresh
run2 sh_wrap_r "$DISP,$STATE5,D,D,w300,sSH-dim-last,R,w300,sSH-dim-wrapped,q"
cp "$PGROOT/run/x7-display.req" "$LOG/sh_wrap_r.req" 2>/dev/null || echo none >"$LOG/sh_wrap_r.req"
# Left on 5 min: 2 min, asked of x7-hwmon as the list would
fresh
run2 sh_left "$DISP,$STATE5,D,D,w300,L,w300,sSH-dim-left,q"
cp "$PGROOT/run/x7-display.req" "$LOG/sh_left.req" 2>/dev/null || echo none >"$LOG/sh_left.req"
# Left on the first choice (Reduce motion Off) goes round to the last (Max),
# saved and used at once
fresh
run2 sh_motion "$DISP,$STATE5,D,D,D,D,w300,L,w600,sSH-motion-max,q"
cp "$PGROOT/$CFG" "$LOG/sh_motion.cfg"
# a toggle and a chevron row (the System page), the Customization choice
fresh
run2 sh_other "R1,w500,R1,w600,D,D,D,D,D,D,D,D,A,w500,w300,D,A,w500,D,D,w300,sSH-toggle,B,w600,B,w600,U,U,U,A,w500,A,w500,w300,sSH-custom,R,w300,sSH-custom-r,q"
cp "$PGROOT/$CFG" "$LOG/sh_other.cfg"

# ---------------------------------------------- EG: About's Easter egg
echo "== EG: the R36S on About =="
# About > X7 Game version, five times
EGG='R1,w500,R1,w600,D,D,D,D,D,D,D,D,D,A,w600,D,D,D,w300,A,A,A,A,A,w700'
for th in light dark; do
	fresh
	[ $th = dark ] && cfg_add theme=dark
	t=${th:0:1}; T=$(echo $t | tr a-z A-Z)
	run2 eg$t "$EGG,sEG-$T-open,A,w48,sEG-$T-rock,w52,sEG-$T-ow,w2300,sEG-$T-player,w2300,sEG-$T-notnow,A,A,A,A,w100,sEG-$T-cry,w3000,w4000,sEG-$T-calm,A,A,A,A,A,w100,sEG-$T-okfine,A,A,w1800,sEG-$T-title,A,w300,sEG-$T-ready,A,w200,sEG-$T-play,w3000,sEG-$T-play2,w40000,sEG-$T-over,q" \
	    X7FE_EGG_AUTO=1
	cp "$PGROOT/$CFG" "$LOG/eg$t.cfg"
done
# every face, in both themes: the five on the model (a punch each), the
# tears' drip; the game's three on its sprite (the autopilot lets go at
# 2 points: flying, a stack close, the crash held 4 s before the panel)
for th in light dark; do
	fresh
	[ $th = dark ] && cfg_add theme=dark
	T=$(echo ${th:0:1} | tr a-z A-Z)
	run2 egf${th:0:1} "$EGG,sEG-$T-f0,A,w400,sEG-$T-f1,A,w400,sEG-$T-f2,A,w400,sEG-$T-f3,A,w1200,sEG-$T-f4,w300,sEG-$T-f4b,A,A,A,A,A,A,w1800,A,w300,A,w200,sEG-$T-gsmile,w5600,sEG-$T-gworried,w1600,sEG-$T-gcry,w3500,sEG-$T-gover,q" \
	    X7FE_EGG_AUTO=1 X7FE_EGG_STOP=2 X7FE_EGG_OVER_MS=4000
done
# no games at all: the random game says so
fresh
rm -rf "$PGROOT/share/roms/"*
run2 eg_empty "$EGG,A,A,A,A,A,A,A,A,A,A,w1800,A,w300,A,w9000,D,w100,A,w300,sEG-empty,q" \
    X7FE_EGG_AUTO=1 X7FE_EGG_STOP=1 X7FE_EGG_OVER_MS=300
# Reduce motion Max: a punch still rocks it (the answer to the press),
# for as long as without Reduce motion (about 1.5 s); at rest nothing
# moves (the two rest pictures fall between the rock's end and the next
# bubble, at 2.2 s); the game after it moves as always
fresh
cfg_add reduce_motion=2
run2 eg_rm "$EGG,sEG-rm-0,A,w48,sEG-rm-1,w100,sEG-rm-2,w1500,sEG-rm-rest,w450,sEG-rm-rest2,A,A,A,A,A,A,A,A,A,w1800,A,w300,A,w200,sEG-rm-g1,w300,sEG-rm-g2,q" \
    X7FE_EGG_AUTO=1
# the game-over panel's random game: the launch the Game page makes
fresh
run2 eg_rand "$EGG,A,A,A,A,A,A,A,A,A,A,w1800,A,w300,A,w40000,D,w100,sEG-over-random,A,w9000,q" \
    X7FE_EGG_AUTO=1
# the pages in German and Japanese: every glyph found
for lang in de ja; do
	fresh
	cfg_add language=$lang
	run2 eg_$lang "$EGG,A,w100,sEG-$lang-ow,w2300,sEG-$lang-player,w2300,sEG-$lang-notnow,A,A,A,A,A,A,A,A,A,w100,sEG-$lang-okfine,w1800,sEG-$lang-title,A,w300,sEG-$lang-ready,A,w40000,sEG-$lang-over,q" \
	    X7FE_EGG_AUTO=1
done

# ---------------------------------------------------------- ST: Storage
echo "== ST: Settings > Storage =="
# (the page slides in, 250 ms, then its bar grows, 760 ms at most)
STOR='R1,w500,R1,w600,D,A,w1200'
# the test build's card: 64 GB, 26.2 GB free (the PC's disk is neither)
STCARD=X7FE_STOR_CARD=64000000000,26200000000
# something in every category; sparse files, the sizes of a real card
st_fill() {
	local S=$PGROOT/share
	mkdir -p "$S/music/Album" "$S/videos" "$S/books" "$S/screenshots" \
		 "$S/photos" "$S/bios" "$S/system/retroarch/cache" \
		 "$S/system/retroarch/thumbnails/snes" "$S/system/retroarch/logs" \
		 "$S/saves/snes" "$S/saves/psx/states" "$S/roms/psx/big"
	truncate -s 3M "$S/roms/snes/mario.smc"
	truncate -s 2M "$S/roms/snes/zelda.smc"
	truncate -s 684M "$S/roms/psx/Chrono Cross/game.bin"
	for i in 1 2 3 4 5 6; do truncate -s 3G "$S/roms/psx/big/disc$i.iso"; done
	# one game of six discs: its .m3u makes the folder one game (without
	# it the six would be six games in a folder that sorts them)
	printf 'disc1.iso\ndisc2.iso\ndisc3.iso\ndisc4.iso\ndisc5.iso\ndisc6.iso\n' \
		>"$S/roms/psx/big/big.m3u"
	truncate -s 1200M "$S/saves/psx/states/SLUS01234.1.sav"
	truncate -s 8K "$S/saves/snes/mario.srm" "$S/saves/snes/zelda.srm"
	for s in state state1 state2 state3 state4; do
		truncate -s 2M "$S/saves/snes/mario.$s"
	done
	truncate -s 40K "$S/saves/snes/mario.state1.png"
	truncate -s 5M "$S/music/Album/01 Song.mp3"
	truncate -s 3200M "$S/music/Album/02 Long song.flac"
	truncate -s 5100M "$S/videos/clip.mp4"
	truncate -s 655M "$S/books/novel.epub"
	truncate -s 300K "$S/screenshots/shot1.png"
	truncate -s 1300M "$S/photos/beach.jpg"
	truncate -s 1900M "$S/bios/scph1001.bin"
	truncate -s 3M "$S/system/retroarch/cache/core.tmp"
	truncate -s 1M "$S/system/retroarch/thumbnails/snes/a.png"
	truncate -s 200K "$S/system/retroarch/logs/retroarch.log"
	truncate -s 2600M "$S/stuff.zip"
	# a save whose name has ".state" in it, not a state; a state with
	# .auto; child mode's own saves, never touched here
	truncate -s 8K "$S/saves/snes/mario.statement.srm"
	truncate -s 2M "$S/saves/snes/mario.state.auto"
	mkdir -p "$S/saves-child/snes"
	truncate -s 8K "$S/saves-child/snes/mario.srm"
	truncate -s 2M "$S/saves-child/snes/mario.state1"
	touch -d '2025-12-31' "$S/saves/snes/mario.state.auto"
	# the states one after the other, oldest first; the photos too
	touch -d '2026-01-01' "$S/saves/snes/mario.state"
	touch -d '2026-01-02' "$S/saves/snes/mario.state1" \
	      "$S/saves/snes/mario.state1.png"
	touch -d '2026-01-03' "$S/saves/snes/mario.state2"
	touch -d '2026-01-04' "$S/saves/snes/mario.state3"
	touch -d '2026-01-05' "$S/saves/snes/mario.state4"
	touch -d '2026-02-01' "$S/photos/beach.jpg"
	touch -d '2026-02-02' "$S/screenshots/shot1.png"
}
st_files() { (cd "$PGROOT/share" && find . -type f | sort) >"$LOG/$1.files"; }
# every page and panel in both themes: the drawer, the lists, the panels
# and their confirmations (nothing is deleted here: every one cancelled)
for th in light dark; do
	fresh
	st_fill
	[ $th = dark ] && cfg_add theme=dark
	t=${th:0:1}; T=$(echo $t | tr a-z A-Z)
	run2 st$t "$STOR,sST-$T-main,R,w48,sST-$T-slide-mid,w300,sST-$T-saves,L,w300,sST-$T-games-back,A,w600,sST-$T-games,D,D,w300,sST-$T-games-mario,X,w300,sST-$T-gopts,A,w300,sST-$T-gconfirm,B,D,A,w300,sST-$T-sconfirm,B,D,A,w300,sST-$T-aconfirm,B,B,w300,B,w600,X,w300,sST-$T-clean,A,w300,sST-$T-cconfirm,B,D,A,w300,sST-$T-oconfirm,B,B,w300,R,A,w600,sST-$T-saves-list,B,w600,R,A,w600,sST-$T-music,B,w600,R,R,A,w600,sST-$T-photos,B,w600,R,R,A,w600,sST-$T-bios,B,w600,R,R,A,w600,sST-$T-system,B,w600,R,w300,sST-$T-free,A,w300,sST-$T-free-a,q" \
	    $STCARD
	st_files st$t
done
# the owner's frame in French: the units and the decimal comma
fresh; st_fill
cfg_add language=fr
run2 st_fr "$STOR,sST-fr-main,q" $STCARD
# a game kept in a folder with its discs: the confirmations say so
fresh; st_fill
run2 st_folder "$STOR,A,w600,X,w300,A,w300,sST-folder-confirm,B,D,D,A,w300,sST-folder-all,q" $STCARD
# a delete confirmed and the tab left at once: it is done, not dropped
fresh; st_fill
run2 st_leave "$STOR,A,w600,D,D,X,w300,D,A,w300,R,A,R1,w900,q" $STCARD
st_files st_leave
# the deletes and the clean-ups, each on a fresh card
fresh; st_fill
run2 st_del1 "$STOR,A,w600,D,D,D,X,w300,A,w300,R,A,w900,sST-del-game,q" $STCARD
st_files st_del1
fresh; st_fill
run2 st_del2 "$STOR,A,w600,D,D,X,w300,D,A,w300,R,A,w900,sST-del-states,q" $STCARD
st_files st_del2
fresh; st_fill
run2 st_del3 "$STOR,A,w600,D,D,X,w300,D,D,A,w300,R,A,w900,sST-del-all,q" $STCARD
st_files st_del3
fresh; st_fill
run2 st_clean "$STOR,X,w300,A,w300,R,A,w900,sST-cleaned,X,w300,D,A,w300,R,A,w900,sST-old-deleted,q" $STCARD
st_files st_clean
# Saves > Child mode (its rows: mario, zelda, those of no game, Child
# mode): mario's child files, its child state deleted
fresh; st_fill
run2 st_child "$STOR,R,A,w600,D,D,D,w300,A,w900,sST-child,A,w900,sST-child-files,D,w300,X,w300,A,w300,R,A,w900,q" $STCARD
st_files st_child
# a scan that takes many frames (one entry a frame): the pages while it
# runs, out and in again, then it ends
fresh; st_fill
run2 st_slow "R1,w500,R1,w600,D,A,w100,sST-scan-main,R,w100,A,w300,sST-scan-saves,B,w300,B,w600,D,U,A,w300,R1,w600,L1,w600,w30000,sST-scan-done,q" \
    $STCARD X7FE_STOR_BUDGET=0
# the cache: the second start shows the first one's result at once, while
# its own scan (slow here) still runs behind it
fresh; st_fill
cfg_add reduce_motion=2
run2 st_cache1 "$STOR,w600,sST-cache1,q" $STCARD
ls -l "$PGROOT/share/system/x7-storage.cache" >"$LOG/st_cache1.cache" 2>&1
run2 st_cache2 "R1,w500,R1,w600,D,A,w100,sST-cache2,q" $STCARD X7FE_STOR_BUDGET=0
# memory: out of the Settings tab from Storage > Games, back, then closed;
# A on a game opens it on the Games page
fresh; st_fill
run2 st_mem "$STOR,A,w600,R1,w600,L1,w600,w300,B,w600,B,w600,A,w900,A,w600,D,A,w900,sST-goto,q" $STCARD
# Reduce motion Max: the drawer is out at once
fresh; st_fill
cfg_add reduce_motion=2
run2 st_rm "$STOR,R,w16,sST-rm-1,w400,sST-rm-2,q" $STCARD
# the pages in the longest and the CJK languages: every glyph found
for lang in de ja; do
	fresh; st_fill
	cfg_add language=$lang
	run2 st_$lang "$STOR,sST-$lang-main,A,w600,D,D,w300,sST-$lang-games,X,w300,sST-$lang-gopts,D,A,w300,sST-$lang-confirm,B,B,B,w600,X,w300,sST-$lang-clean,B,R,R,R,R,R,R,A,w600,sST-$lang-bios,q" \
	    $STCARD
done

# ------------------------------------------ EMPTY: the Games tab, no games
echo "== EMPTY: no games yet =="
no_roms() { rm -rf "$PGROOT/share/roms/"*; }
for th in light dark; do
	fresh; no_roms
	[ $th = dark ] && cfg_add theme=dark
	T=$(echo ${th:0:1} | tr a-z A-Z)
	run2 empty$T "w800,sEMPTY-$T-0,w300,sEMPTY-$T-1,w500,sEMPTY-$T-2,w2400,q"
done
# the same with every frame drawn whole: the rows-only frames must agree
fresh; no_roms
run2 emptyF "w800,sEMPTYF-L-0,w300,sEMPTYF-L-1,w500,sEMPTYF-L-2,q" X7FE_FULLDIRTY=1
# Reduce motion: Max still, Mild slower and shorter
fresh; no_roms
cfg_add reduce_motion=2
run2 empty_max "w800,sEMPTY-max-0,w700,sEMPTY-max-1,q"
fresh; no_roms
cfg_add reduce_motion=1
run2 empty_mild "w800,sEMPTY-mild-0,w600,sEMPTY-mild-1,q"
# every language: the glyphs, and the subtitle's lines of even width
for lang in de ja zh-CN ru fr es it pt-BR ar id tl vi th cnr uk; do
	fresh; no_roms
	# the still moment (Max): the layout, the file resting on its row
	cfg_add language=$lang reduce_motion=2
	run2 empty_$lang "w800,sEMPTY-$lang,q"
	[ $lang = de ] || [ $lang = ja ] &&
		run2 empty_${lang}_still "w800,A,w600,sEMPTY-$lang-still,q"
done
# SCAN AGAIN (A): main.c's two hook lines (handle_key, tick_state) call
# emptyhome
fresh; no_roms
run2 empty_still "w800,A,w600,sEMPTY-still,q" \
    X7FE_SCAN_AGAIN_SH="sleep 0"
# games copied to the card while the page was up: Home shows them
fresh; no_roms
run2 empty_found "w800,A,w900,sEMPTY-found,q" \
    X7FE_SCAN_AGAIN_SH="cp -a '$PGBASE/share/roms/snes' '$PGROOT/share/roms/'"
# X7DATA not there: the page gives the reason the start script left (its own
# words: a card that keeps nothing, and its longest sentence)
s05=$PGDIR/../../br2-external/board/r36sx/overlay/etc/init.d/S05x7data
for n in none mounted lost long; do
	fresh; rm -rf "$PGROOT/share/roms"
	case $n in
	mounted) echo "X7DATA (exfat) mounted at /share" ;;
	lost) sed -n 's/.*msg="\(this SD card[^"]*\)".*/\1/p' "$s05" ;;
	long) sed -n 's/.*say "\(partition 2 exists[^"]*\)".*/\1/p' "$s05" ;;
	esac >"$PGROOT/run/x7-data.state"
	[ $n = none ] && rm -f "$PGROOT/run/x7-data.state"
	run2 nodata_$n "w800,sNODATA-$n,q"
done

echo "== page checks 2 (files) =="
python3 "$PGDIR/pgcheck2.py" "$OUT" "$LOG" "$PGROOT" || fail=1

# the phase 2 snapshots as PNGs (their names start with a capital); a
# convenience, it skips itself without Pillow
if png_available; then
	python3 - "$OUT" "$SHOTS_WIN/phase2" <<'EOF'
import glob, os, sys
from PIL import Image
src, dst = sys.argv[1], sys.argv[2]
os.makedirs(dst, exist_ok=True)
for f in glob.glob(os.path.join(dst, "*.png")):
    os.remove(f)
n = 0
for p in sorted(glob.glob(os.path.join(src, "*.ppm"))):
    name = os.path.basename(p)[:-4]
    if name[0].isupper():
        Image.open(p).save(os.path.join(dst, name + ".png"))
        n += 1
print("png: %d phase 2 snapshots written" % n)
EOF
else
	echo "SKIP: PNG conversion (no Pillow)"
fi
rm -rf "$PGSHARE"

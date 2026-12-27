#!/bin/bash
# colors - Settings > Customization > Colors (theme.c's accents,
# handheld.c's shells, viewcards.c's cards): every accent in both themes on
# Home, a Games list view, the Settings list and the Colors page; the
# accents' contrast (from the palettes the test build traces); the choices
# used at once and saved (the accent's copy on the boot partition too);
# Reset all settings; the R36S in every shell, on the card and in the
# Easter egg. Snapshots CL-*. Sourced by pages.sh, or run alone (it then
# builds and makes its own tree).
if [ -z "${PGDIR:-}" ] || ! type run >/dev/null 2>&1; then
	PGDIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
	. "$PGDIR/common.sh"
	mkdir -p "$OUT" "$LOG" "$SHOTS_WIN"
	build_asan
	CL_ALONE=1
fi
CLNOW='2026-12-10 10:11:12'
CLBASE=$FE/clbase
CLCFG=share/system/x7-settings.cfg

cl_fresh() {
	rm -rf "$PGROOT" "$PGSHARE"
	cp -a "$CLBASE" "$PGROOT"
	# the boot partition's folder, there on the console from the image
	mkdir -p "$PGROOT/boot/x7game"
	if [ "${PG_SEPARATE:-1}" = 1 ]; then
		mv "$PGROOT/share" "$PGSHARE" && ln -s "$PGSHARE" "$PGROOT/share"
	fi
}
cl_cfg() { printf '%s\n' "$@" >>"$PGROOT/$CLCFG"; }
cl_run() {
	local tag=$1 toks=$2
	shift 2
	run "$tag" "$PGROOT" "$toks" X7FE_NOW="$CLNOW" "$@"
}
if [ ! -d "$CLBASE" ]; then
	mktree "$CLBASE"
	chmod -R u+w "$CLBASE"
fi

# Settings > Customization (Settings' 5th row, after Sound; Apps,
# Security and System follow it, About is last) > Colors
# (Customization's 4th row) from Home; Settings is L1 from Home, left of
# Games whether there is an Apps tab or not, and R1 from Settings goes
# round to Games
COLORS='L1,w600,D,D,D,D,D,A,w600,D,D,D,A,w700'
ACCENTS='purple blue teal green orange red pink graphite'
SHELLS='transparent_purple transparent_black white transparent_orange transparent_red transparent_green transparent_blue red yellow'

echo "== CL: every accent, light and dark: Home, a list, Settings, Colors =="
for a in $ACCENTS; do
	for th in L D; do
		cl_fresh
		cl_cfg accent=$a games_view=list
		[ $th = D ] && cl_cfg theme=dark
		cl_run cl_$a$th "w300,sCL-$a-$th-home,A,w1300,sCL-$a-$th-list,B,w900,L1,w600,sCL-$a-$th-settings,D,D,D,D,D,A,w600,D,D,D,A,w700,sCL-$a-$th-colors,q"
		# the in-game pills' colours (the emulators read them)
		cp "$PGROOT/run/x7-accent.state" "$LOG/cl_$a$th.state" 2>/dev/null ||
			echo none >"$LOG/cl_$a$th.state"
		stat -c %a "$PGROOT/run/x7-accent.state" >"$LOG/cl_$a$th.mode" 2>/dev/null
	done
done

echo "== CL: the accent changed on the page: used at once, saved =="
cl_fresh
cl_run cl_live "${COLORS},sCL-live-before,R,w700,sCL-live-after,R,w700,B,w600,B,w600,R1,w800,sCL-live-home,q"
cp "$PGROOT/$CLCFG" "$LOG/cl_live.cfg"
cp "$PGROOT/boot/x7game/accent" "$LOG/cl_live.mirror" 2>/dev/null || echo none >"$LOG/cl_live.mirror"
cp "$PGROOT/run/x7-accent.state" "$LOG/cl_live.state" 2>/dev/null || echo none >"$LOG/cl_live.state"
# the list of the presets (A): the one picked used
cl_fresh
cl_run cl_radio "${COLORS},A,w600,sCL-radio,D,D,D,D,D,D,D,A,w700,sCL-radio-picked,q"
cp "$PGROOT/$CLCFG" "$LOG/cl_radio.cfg"

# Storage's legend (a cached picture) follows a change of accent: Storage,
# a category picked; Colors, Right (blue); Storage again, a category picked
cl_fresh
cl_run cl_store "L1,w600,D,A,w1200,R,w700,sCL-store-purple,B,w600,D,D,D,D,A,w600,D,D,D,A,w700,R,w700,B,w600,B,w600,U,U,U,U,A,w1200,R,w700,sCL-store-blue,q" \
	X7FE_STOR_CARD=64000000000,26200000000
# the Dark mode cards (Display) in the accent
cl_fresh
cl_cfg accent=red
cl_run cl_cards "L1,w600,D,D,D,A,w700,sCL-cards-red,q"

echo "== CL: the R36S in every shell =="
for th in L D; do
	cl_fresh
	[ $th = D ] && cl_cfg theme=dark
	toks="${COLORS},D,w700"
	i=0
	for s in $SHELLS; do
		toks="$toks,sCL-hand-$th-$i-$s,R,w700"
		i=$((i + 1))
	done
	cl_run cl_hand$th "$toks,q"
	cp "$PGROOT/$CLCFG" "$LOG/cl_hand$th.cfg"
done
# the Easter egg's R36S in the shell set (solid red: easy to tell)
EGG='L1,w600,D,D,D,D,D,D,D,D,D,A,w600,D,D,D,w300,A,A,A,A,A,w1200'
cl_fresh
cl_cfg handheld_color=red
cl_run cl_egg "${EGG},sCL-egg-red,q"
cl_fresh
cl_run cl_egg0 "${EGG},sCL-egg-default,q"

echo "== CL: Reset all settings: the purple and the first shell again =="
cl_fresh
cl_cfg accent=red handheld_color=yellow theme=dark
mkdir -p "$PGROOT/boot/x7game"
printf 'red\n' >"$PGROOT/boot/x7game/accent"
cl_run cl_reset "w300,L1,w600,D,D,D,D,D,D,D,D,A,w500,D,D,D,D,D,D,D,D,A,w500,R,A,w900,sCL-reset,q"
cp "$PGROOT/$CLCFG" "$LOG/cl_reset.cfg"
cp "$PGROOT/boot/x7game/accent" "$LOG/cl_reset.mirror" 2>/dev/null || echo none >"$LOG/cl_reset.mirror"

echo "== CL: the boot copy: it says green, the settings say nothing =="
cl_fresh
mkdir -p "$PGROOT/boot/x7game"
printf 'green\n' >"$PGROOT/boot/x7game/accent"
cl_run cl_mirror "w600,q"
cp "$PGROOT/boot/x7game/accent" "$LOG/cl_mirror.mirror" 2>/dev/null || echo none >"$LOG/cl_mirror.mirror"
cp "$PGROOT/run/x7-accent.state" "$LOG/cl_mirror.state" 2>/dev/null || echo none >"$LOG/cl_mirror.state"

echo "== CL: the checks =="
python3 -B "$PGDIR/colors_check.py" "$LOG" "$OUT" || fail=1
if [ -n "${CL_ALONE:-}" ]; then
	echo "== colors: $([ "$fail" -eq 0 ] && echo PASS || echo FAIL) =="
	exit "$fail"
fi

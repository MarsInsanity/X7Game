#!/bin/bash
# about - Settings > About handheld's top (aboutcards.c): the banner with the
# R36S in the user's handheld colour, and Device facts, a row of five cards
# (CPU, Memory, Storage, Display, Battery) that scrolls sideways and opens
# a page with A. Snapshots AB-*; the draw log of each (legibility: nothing
# under 15 px). Sourced by pages.sh, or run alone (it then builds and makes
# its own tree).
if [ -z "${PGDIR:-}" ] || ! type run >/dev/null 2>&1; then
	PGDIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
	. "$PGDIR/common.sh"
	mkdir -p "$OUT" "$LOG" "$SHOTS_WIN"
	build_asan
	AB_ALONE=1
fi
. "$PGDIR/rtlwalks.sh"	# rtl_mirror_toks
ABNOW='2026-12-10 10:11:12'
ABBASE=$FE/abbase
ABCFG=share/system/x7-settings.cfg

# the tree: a kernel command line with the clock limit (nzclk=, as the
# image's boot has it)
if [ ! -d "$ABBASE" ]; then
	mktree "$ABBASE"
	chmod -R u+w "$ABBASE"
	printf 'root=/dev/mmcblk0p2 rootwait nzclk=900 loglevel=3\n' \
		>"$ABBASE/proc/cmdline"
fi
ab_fresh() {
	rm -rf "$PGROOT" "$PGSHARE"
	cp -a "$ABBASE" "$PGROOT"
	if [ "${PG_SEPARATE:-1}" = 1 ]; then
		mv "$PGROOT/share" "$PGSHARE" && ln -s "$PGSHARE" "$PGROOT/share"
	fi
}
ab_cfg() { printf '%s\n' "$@" >>"$PGROOT/$ABCFG"; }
# the card frozen (64 GB, 26.2 GB free), every frame whole and logged
ab_run() {
	local tag=$1 toks=$2
	shift 2
	run "$tag" "$PGROOT" "$toks" X7FE_NOW="$ABNOW" \
	    X7FE_STOR_CARD=64000000000,26200000000 X7FE_DRAWLOG=1 \
	    X7FE_FULLDIRTY=1 "$@"
}

# Settings' About entry: the tenth (Battery, Storage, Memory, Display,
# Sound, Customization, Apps, Security, System, About)
OPEN='w300,L1,w700,D,D,D,D,D,D,D,D,D,A,w900'

echo "== AB: About handheld: the banner and the Device facts cards =="
# every card's A target in turn, the row scrolled to Battery and kept
# over the way back, Right at the last card, then down the list and up
WALK="$OPEN,sAB-top,w1100,sAB-top2,A,w800,sAB-cpu,B,w800,R,A,w900,sAB-memory,B,w800"
WALK="$WALK,R,A,w900,sAB-storage,B,w800,R,A,w800,sAB-display,B,w800"
WALK="$WALK,R,w60,sAB-slide,A,w900,sAB-battery-page,B,w900,sAB-battery,R,w300,sAB-battery2"
WALK="$WALK,L,L,L,L,w900,sAB-cpu-again,D,w700,sAB-down,D,D,D,D,D,D,w900,sAB-low,U,U,U,U,U,U,U,w900,sAB-up,q"
for th in L D; do
	ab_fresh
	[ $th = D ] && ab_cfg theme=dark
	ab_run ab_$th "${WALK//sAB-/sAB-$th-}"
done
# Reduce motion Max: the row is where it is going at once
ab_fresh
ab_cfg reduce_motion=2
ab_run ab_max "$OPEN,R,R,R,w40,sAB-M-r3,w900,sAB-M-r3-rest,q"
ab_fresh
ab_run ab_off "$OPEN,R,R,R,w40,sAB-O-r3,w900,sAB-O-r3-rest,q"
# a colourway of its own: the shell and the band in the banner
for c in red transparent_green white; do
	ab_fresh
	ab_cfg handheld_color=$c
	ab_run ab_c_$c "$OPEN,sAB-c-$c,q"
done
# the colour changed in Customization > Colors while About waits, then
# About again: the banner is made again in it (and only then)
ab_fresh
ab_run ab_live "$OPEN,sAB-live-before,B,w600,U,U,U,U,A,w800,D,D,D,A,w900,D,R,w600,B,w600,B,w600,D,D,D,D,A,w900,sAB-live-after,q"
cp "$PGROOT/$ABCFG" "$LOG/ab_live.cfg"
# idle on the page for a few seconds (it reads again every second): the
# banner is made once
ab_fresh
ab_run ab_idle "$OPEN,sAB-idle,w3500,R,R,R,R,w900,sAB-idle2,q"
# Arabic: the keys mirrored (docs/RTL-PLAN.md 1.4), the banner's art side at
# the left, the row starting at the right
ab_fresh
ab_cfg language=ar
ab_run ab_ar "$(rtl_mirror_toks "w300,L1,w700,D,D,D,D,D,D,D,D,D,A,w900,sAB-ar-top,R,R,R,R,w900,sAB-ar-battery,A,w900,sAB-ar-battery-page,B,w700,q")"
# the mirrored run is also in rtl.sh; the Device facts panels in Arabic
ab_fresh
ab_cfg language=ar
ab_run ab_ar2 "$(rtl_mirror_toks "w300,L1,w700,D,D,D,D,D,D,D,D,D,A,w900,A,w800,sAB-ar-cpu,B,w700,R,R,R,A,w800,sAB-ar-display,q")"
# the other languages: the cards fit (every text drawn, none cut)
for lang in de es fr it ja pt-BR ru zh-CN; do
	ab_fresh
	ab_cfg language=$lang
	ab_run ab_$lang "$OPEN,sAB-$lang-top,R,R,R,R,w900,sAB-$lang-battery,q"
done

echo "== AB: the checks =="
python3 -B "$PGDIR/about_check.py" "$LOG" "$OUT" || fail=1
if [ -n "${AB_ALONE:-}" ]; then
	echo "== about: $([ "$fail" -eq 0 ] && echo PASS || echo FAIL) =="
	exit "$fail"
fi

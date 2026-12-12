#!/bin/bash
# rtl - the right-to-left harness (docs/RTL-PLAN.md 4.1-4.3). Each walk
# (rtlwalks.sh) runs twice in the test build: as it is, and laid out right
# to left in the same language (X7FE_FORCE_RTL=1, Android's "Force RTL
# layout direction") with the side keys swapped (rtl_mirror_toks). Both
# runs log what each frame draws (X7FE_DRAWLOG=1, every frame whole with
# X7FE_FULLDIRTY=1); rtlcheck.py then holds each right-to-left snapshot to
# the left-to-right one flipped: the trace lines, every text, icon and box
# at x' = 640 - x - w, and the pixels outside the text and the page's
# stay-left-to-right regions.
#
# A page is "expected mirrored" or "not yet" (rtlcheck.py's EXPECT): a
# not-yet page only reports, so the batches B1-B7 flip theirs as they land.
# Sourced by pages.sh after the other scenarios, or run alone (it then
# builds and makes its own tree).
if [ -z "${PGDIR:-}" ] || ! type run >/dev/null 2>&1; then
	PGDIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
	. "$PGDIR/common.sh"
	mkdir -p "$OUT" "$LOG"
	build_asan
	RTL_ALONE=1
fi
. "$PGDIR/rtlwalks.sh"
RTLNOW='2026-03-04 10:11:12'
RTLBASE=$FE/rtlbase
RTLCFG=share/system/x7-settings.cfg
# (RTLCARD, rtlwalks.sh's: the frozen card every run reads)

rtl_fresh() {
	rm -rf "$PGROOT" "$PGSHARE"
	cp -a "$RTLBASE" "$PGROOT"
	if [ "${PG_SEPARATE:-1}" = 1 ]; then
		mv "$PGROOT/share" "$PGSHARE" && ln -s "$PGSHARE" "$PGROOT/share"
	fi
}

# the tree: mktree's, a scraped game so the Game page has its second line
if [ ! -d "$RTLBASE" ]; then
	mktree "$RTLBASE"
	chmod -R u+w "$RTLBASE"
	cat >"$RTLBASE/share/roms/snes/gamelist.xml" <<'EOF'
<?xml version="1.0"?>
<gameList>
  <game><path>./mario.smc</path><name>Super Mario World</name><rating>0.9</rating><releasedate>19901121T000000</releasedate><genre>Platform</genre></game>
</gameList>
EOF
fi

echo "== RTL: the walks, left to right and mirrored =="
rtl_walks_init
for w in $RTL_WALKS; do
	cfg=RTL_CFG_$w
	toks=RTL_TOKS_$w
	envv=RTL_ENV_$w
	# a walk's own world (rtl_prep_<walk>) and environment (RTL_ENV_<walk>)
	extra=()
	[ -n "${!envv:-}" ] && extra=("${!envv}")
	for d in L R; do
		rtl_fresh
		[ -n "${!cfg}" ] && printf '%s\n' ${!cfg} >>"$PGROOT/$RTLCFG"
		if type "rtl_prep_$w" >/dev/null 2>&1; then
			"rtl_prep_$w" "$PGROOT"
		fi
		if [ $d = L ]; then
			t=$(rtl_plain_toks "${!toks}")
			run rtl_${w}_L "$PGROOT" "${t//@/RTLL-$w-}" \
			    X7FE_NOW="$RTLNOW" X7FE_DRAWLOG=1 X7FE_FULLDIRTY=1 \
			    "$RTLCARD" "${extra[@]}"
		else
			t=$(rtl_mirror_toks "${!toks}")
			run rtl_${w}_R "$PGROOT" "${t//@/RTLR-$w-}" \
			    X7FE_NOW="$RTLNOW" X7FE_DRAWLOG=1 X7FE_FULLDIRTY=1 \
			    X7FE_FORCE_RTL=1 "$RTLCARD" "${extra[@]}"
		fi
	done
done

echo "== RTL: the checks =="
python3 -B "$PGDIR/rtlcheck.py" "$LOG" "$OUT" $RTL_WALKS || fail=1
if [ -n "${RTL_ALONE:-}" ]; then
	echo "== rtl: $([ "$fail" -eq 0 ] && echo PASS || echo FAIL) =="
	exit "$fail"
fi

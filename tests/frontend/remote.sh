#!/bin/bash
# remote - the remote control's corner dot (frame.c, ui.c): while
# /run/x7-remote.state says connected - a PC is driving the console over
# the USB cable (docs/REMOTE-PLAN.md 4) - the header's corner dot is up,
# in the accent colour, in the box under the L/R badge which nothing else
# draws in; while it says anything else (listening, off) or there is no
# file, the box is the page colour. Both themes. Snapshots RDOT-*.
# Sourced by pages.sh after the other scenarios, or run alone (it then
# builds and makes its own tree).
if [ -z "${PGDIR:-}" ] || ! type run >/dev/null 2>&1; then
	PGDIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
	. "$PGDIR/common.sh"
	mkdir -p "$OUT" "$LOG"
	build_asan
	RD_ALONE=1
fi
RDNOW='2026-03-04 10:11:12'
RDBASE=$FE/rdbase

rd_fresh() {
	rm -rf "$PGROOT" "$PGSHARE"
	cp -a "$RDBASE" "$PGROOT"
	if [ "${PG_SEPARATE:-1}" = 1 ]; then
		mv "$PGROOT/share" "$PGSHARE" && ln -s "$PGSHARE" "$PGROOT/share"
	fi
}
rd_state() { printf '%s\n' "$@" >"$PGROOT/run/x7-remote.state"; }
rd_run() {
	local tag=$1 toks=$2
	shift 2
	run "$tag" "$PGROOT" "$toks" X7FE_NOW="$RDNOW" "$@"
}

# the tree: the fake system with no x7-remote.state in /run at all
if [ ! -d "$RDBASE" ]; then
	mktree "$RDBASE"
	chmod -R u+w "$RDBASE"
fi

echo "== RDOT: the corner dot follows /run/x7-remote.state =="
# no file: no dot
rd_fresh
rd_run rdot_none "w2500,sRDOT-none,q"
# connected: the dot, and nothing else on the screen moves
rd_fresh
rd_state "connected 10.77.0.1"
rd_run rdot_on "w2500,sRDOT-on,q"
# listening (the daemon waits, no PC yet): no dot
rd_fresh
rd_state "listening"
rd_run rdot_listening "w2500,sRDOT-listening,q"
# the same, dark theme (its accent preset is not the light one's colour,
# so the dark pair is checked by difference)
rd_fresh
printf '%s\n' theme=dark >>"$PGROOT/share/system/x7-settings.cfg"
rd_run rdot_dark_none "w2500,sRDOT-dark-none,q"
rd_fresh
printf '%s\n' theme=dark >>"$PGROOT/share/system/x7-settings.cfg"
rd_state "connected 10.77.0.1"
rd_run rdot_dark "w2500,sRDOT-dark,q"

echo "== RDOT: the checks =="
if png_available; then
	python3 -B "$PGDIR/remote_check.py" "$OUT" || fail=1
else
	echo "SKIP: RDOT pixel checks (no Pillow)"
fi
if [ -n "${RD_ALONE:-}" ]; then
	echo "== remote: $([ "$fail" -eq 0 ] && echo PASS || echo FAIL) =="
	exit "$fail"
fi

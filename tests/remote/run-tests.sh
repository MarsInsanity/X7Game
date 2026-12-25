#!/bin/bash
# Build and run the host tests for the remote daemon and the parts beside
# it (tests/remote/, docs/REMOTE-PLAN.md): the fb reader, the tiles and
# RLE, the gate's table, the bench pause, and the protocol against a real
# spawned daemon (test_daemon.c); the gate's truth table (test_gate.sh);
# the injection and the Remote Pad merge under ASan (test_inject.sh); the
# PC library against a fake daemon (test_pc.py); the viewer (test_view.py);
# and the PC library with the real daemon, end to end
# (run_pc_integration.py).
#
# This file is the suite's single dispatcher: every part runs here, each in
# its own scratch directory under the work directory (common to
# tests/run.sh, or made and cleaned here), and any part that fails fails the
# suite. tests/run.sh registers the suite.
set -u
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
# x7_work_init, x7_skip, have_mips
. "$REPO/tests/lib/common.sh"
SRC=$REPO/br2-external/package/x7-remote/src
x7_work_init
export X7TEST_WORK
# the host builds: no warning, and every memory or undefined-behaviour
# error ends the run (the children _exit, so no leak report)
HOSTCC=(gcc -std=gnu11 -Wall -Wextra -Werror -Wno-unused-function -O0 -g
	-fsanitize=address,undefined -fno-sanitize-recover=all)
export ASAN_OPTIONS=detect_leaks=0
# run a sanitized test program; its output is checked for sanitizer
# reports (the spawned daemon's stderr lands in the same log, with the
# leaks off; its UB would still be caught)
run_checked() {	# run_checked <log> <program> [args...]
	local log=$1 base=${1##*/} st
	shift
	"$@" > "$log" 2>&1
	st=$?
	cat "$log"
	if grep -qE 'Sanitizer|runtime error' "$log"; then
		echo "FAIL: a sanitizer report in $base"
		st=1
	fi
	return $st
}
fail() {	# fail <what>
	echo "FAIL: $1"
	rc=1
}
rc=0

# --- the daemon's own tests: the host build, test_daemon, the MIPS pass ---
WORK=$X7TEST_WORK/remote-daemon
T=$WORK/root

rm -rf "$WORK"
mkdir -p "$T"

echo "== host build (the daemon, ASan, UBSan) =="
# at normal priority: at its own nice 19, beside the other suites on a busy
# machine, it needs over 20 s for some answers and the tests give up on it
sed 's/setpriority(PRIO_PROCESS, 0, 19)/setpriority(PRIO_PROCESS, 0, 0)/' \
	"$SRC/x7-remoted.c" > "$WORK/x7-remoted-host.c"
cmp -s "$SRC/x7-remoted.c" "$WORK/x7-remoted-host.c" && \
	fail "the daemon's priority for the tests could not be set"
if "${HOSTCC[@]}" -I"$SRC" -o "$WORK/x7-remoted" \
	"$WORK/x7-remoted-host.c" "$SRC/inject.c"; then
	:
else
	fail "the host build"
fi

# --- the real source with the page-read hook called ----------------------
sed \
	-e 's|#include "x7-remote.h"|#include "x7-remote.h"\nvoid x7r_test_page_read(void); /* the test build flips the pan mid-read */|' \
	-e 's|/\* X7RTEST-PAGE-READ \*/|x7r_test_page_read();|' \
	"$SRC/x7-remoted.c" > "$WORK/x7-remoted-test.c"
grep -q 'x7r_test_page_read();' "$WORK/x7-remoted-test.c" || \
	fail "the page-read hook test could not be prepared"

echo "== the daemon's tests =="
if "${HOSTCC[@]}" -I"$WORK" -I"$SRC" -o "$WORK/test_daemon" \
	"$HERE/test_daemon.c" "$SRC/inject.c"; then
	run_checked "$WORK/test_daemon.log" "$WORK/test_daemon" "$T" \
		"$WORK/x7-remoted" || rc=1
else
	fail "the test_daemon build"
fi

# --- fix round 3's daemon tests, on the same sed'd copy: the one-sided
# --- realloc failure (test_fix3_fb.c, ASan catches the old double
# --- free) and the LAUNCH loop's gate wake (test_fix3_launch.c) ------
echo "== test_fix3_fb.c (a one-sided realloc failure on a resize) =="
if "${HOSTCC[@]}" -I"$WORK" -I"$SRC" -o "$WORK/test_fix3_fb" \
	"$HERE/test_fix3_fb.c" "$SRC/inject.c"; then
	run_checked "$WORK/test_fix3_fb.log" "$WORK/test_fix3_fb" "$T" || rc=1
else
	fail "the test_fix3_fb build"
fi
echo "== test_fix3_launch.c (the LAUNCH loop's gate wake) =="
if "${HOSTCC[@]}" -I"$WORK" -I"$SRC" -o "$WORK/test_fix3_launch" \
	"$HERE/test_fix3_launch.c" "$SRC/inject.c"; then
	run_checked "$WORK/test_fix3_launch.log" "$WORK/test_fix3_launch" \
		"$T" || rc=1
else
	fail "the test_fix3_launch build"
fi

echo "== MIPS cross-compile with -Wall -Wextra -Werror =="
if have_mips; then
	for f in "$SRC/x7-remoted.c" "$SRC/inject.c"; do
		if mipsel-linux-gnu-gcc -std=gnu11 -Wall -Wextra -Werror \
			-Wno-unused-parameter -O2 -c "$f" -o "$WORK/mips.o"; then
			echo "clean: ${f##*/}"
		else
			fail "the MIPS build of ${f##*/}"
		fi
	done
else
	x7_skip "the MIPS cross-compile - no mipsel-linux-gnu-gcc (install gcc-mipsel-linux-gnu)"
fi

# --- the real x7-launch's argument shape -------------------------------
# Two arguments, the core then the game file (launch.c's execl shape).  One
# argument is the usage exit the daemon's old call always hit; two are past
# it.
echo "== the real x7-launch's argument shape =="
LAUNCH_SH=$REPO/br2-external/board/r36sx/overlay/usr/bin/x7-launch
if [ -f "$LAUNCH_SH" ]; then
	sh "$LAUNCH_SH" >/dev/null 2>&1
	st=$?
	[ "$st" -eq 2 ] || fail "x7-launch with no argument: status $st, not the usage exit 2"
	sh "$LAUNCH_SH" gpsp >/dev/null 2>&1
	st=$?
	[ "$st" -eq 2 ] || fail "x7-launch with one argument: status $st, not the usage exit 2 (the old LAUNCH shape)"
	# Two arguments pass the usage check and stop at the missing core
	# (exit 3, as for a missing part of x7-launch: the log tells them
	# apart).  A copy with its paths moved: the script writes under /run
	# and /tmp/x7-system, which a test must not touch.
	S=$WORK/launch-stubs
	rm -rf "$S"
	mkdir -p "$S/run" "$S/sys/logs"
	cp "$LAUNCH_SH" "${LAUNCH_SH%/bin/*}"/libexec/x7-launch-*.sh "$S/"
	sed -i -e "s|/usr/libexec/x7-launch-|$S/x7-launch-|g" \
		-e "s|/tmp/x7-system|$S/sys|g" -e "s|/run/|$S/run/|g" "$S"/x7-launch*
	for c in pidof mountpoint rm mkdir mkfifo; do
		printf '#!/bin/sh\nexit 1\n' > "$S/$c"
		chmod +x "$S/$c"
	done
	PATH=$S:$PATH sh "$S/x7-launch" gpsp /nonexistent/game.gba >/dev/null 2>&1
	st=$?
	[ "$st" -eq 3 ] && grep -q "no emulator .*/gpsp_libretro.so" "$S/sys/logs/last-game.log" ||
		fail "x7-launch <core> <file>: status $st, not 3 for the missing core"
else
	x7_skip "the real x7-launch check (no $LAUNCH_SH)"
fi

# --- the gate's truth table (test_gate.sh; its own scratch: gate/) --------
echo "== test_gate.sh =="
bash "$HERE/test_gate.sh" || fail "test_gate.sh"

# --- the injection and the Remote Pad merge (test_inject.sh; its own
# --- scratch: remote-inject) ---------------------------------------------
echo "== test_inject.sh =="
bash "$HERE/test_inject.sh" || fail "test_inject.sh"

# --- the PC library, against a fake daemon (test_pc.py): its own cwd and
# --- TMPDIR, so the files it makes stay in the work directory ------------
echo "== test_pc.py =="
P=$X7TEST_WORK/remote-pc
rm -rf "$P"
mkdir -p "$P"
if ! ( cd "$P" && PYTHONPATH=$HERE TMPDIR=$P python3 -B -m unittest test_pc ); then
	fail "test_pc.py"
fi

# --- the viewer (test_view.py), the same way -----------------------------
echo "== test_view.py =="
# its two optional backends: missing, the module skips those tests itself
# (silently), so say it here in tests/run.sh's words, which list every skip
python3 -c 'import pygame' 2>/dev/null || \
	x7_skip "the viewer's pygame helpers (no pygame module)"
python3 -c 'import tkinter; tkinter.Tk().destroy()' 2>/dev/null || \
	x7_skip "the viewer's window test (no tkinter or no display)"
V=$X7TEST_WORK/remote-view
rm -rf "$V"
mkdir -p "$V"
if ! ( cd "$V" && PYTHONPATH=$HERE TMPDIR=$V python3 -B -m unittest test_view ); then
	fail "test_view.py"
fi

# --- fix round 3's PC-side tests (test_fix3.py): the joy map and the
# --- shot()'s scale latch, the same way as the other suites -----------
echo "== test_fix3.py =="
F=$X7TEST_WORK/remote-fix3
rm -rf "$F"
mkdir -p "$F"
if ! ( cd "$F" && PYTHONPATH=$HERE TMPDIR=$F python3 -B -m unittest test_fix3 ); then
	fail "test_fix3.py"
fi

# --- the PC library and the real daemon, end to end (the daemon build
# --- above), its own scratch: remote-integration -------------------------
echo "== run_pc_integration.py =="
I=$X7TEST_WORK/remote-integration
rm -rf "$I"
mkdir -p "$I"
if [ ! -x "$WORK/x7-remoted" ]; then
	fail "run_pc_integration.py: no daemon binary"
elif ! ( cd "$I" && TMPDIR=$I python3 -B \
	"$HERE/run_pc_integration.py" "$I" "$WORK/x7-remoted" ); then
	fail "run_pc_integration.py"
fi

exit $rc

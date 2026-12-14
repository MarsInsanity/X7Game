#!/bin/bash
# Build and run the host tests for the remote daemon (tests/remote/
# test_daemon.c, REMOTE-PLAN.md 7): the fb reader, the tiles and RLE,
# the gate's table, the bench pause, and the protocol against a real
# spawned daemon.  Everything is rebuilt under the work directory
# (common to tests/run.sh, or made and cleaned here).  test_pc.py,
# test_inject.sh and test_gate.sh are the other phases' files in this
# suite; tests/run.sh registers the suite.
set -u
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
# x7_work_init, X7_BUSYBOX, have_mips, x7_skip
. "$REPO/tests/lib/common.sh"
SRC=$REPO/br2-external/package/x7-remote/src
x7_work_init
# the host builds: no warning, and every memory or undefined-behaviour
# error ends the run (the children _exit, so no leak report)
HOSTCC=(gcc -std=gnu11 -Wall -Wextra -Werror -Wno-unused-function -O0 -g
	-fsanitize=address,undefined -fno-sanitize-recover=all)
export ASAN_OPTIONS=detect_leaks=0
# run a sanitized test program; its output is checked for sanitizer
# reports (the spawned daemon's stderr lands in the same log, with the
# leaks off; its UB would still be caught)
run_checked() {	# run_checked <log> <program> [args...]
	local log=$1 st
	shift
	"$@" > "$log" 2>&1
	st=$?
	cat "$log"
	if grep -qE 'Sanitizer|runtime error' "$log"; then
		echo "FAIL: a sanitizer report in ${1##*/}"
		st=1
	fi
	return $st
}
WORK=$X7TEST_WORK/remote
T=$WORK/root
rc=0

rm -rf "$WORK"
mkdir -p "$T"

# --- the daemon binary, as the tests spawn it ----------------------------
echo "== host build (the daemon, ASan, UBSan) =="
if "${HOSTCC[@]}" -I"$SRC" -o "$WORK/x7-remoted" \
	"$SRC/x7-remoted.c" "$SRC/inject.c"; then
	:
else
	echo "host build FAILED"
	rc=1
fi

# --- the real source with the page-read hook called ----------------------
sed \
	-e 's|#include "x7-remote.h"|#include "x7-remote.h"\nvoid x7r_test_page_read(void); /* the test build flips the pan mid-read */|' \
	-e 's|/\* X7RTEST-PAGE-READ \*/|x7r_test_page_read();|' \
	"$SRC/x7-remoted.c" > "$WORK/x7-remoted-test.c"
grep -q 'x7r_test_page_read();' "$WORK/x7-remoted-test.c" || {
	echo "could not prepare the page-read hook test"
	rc=1
}

echo "== the daemon's tests =="
if "${HOSTCC[@]}" -I"$WORK" -I"$SRC" -o "$WORK/test_daemon" \
	"$HERE/test_daemon.c" "$SRC/inject.c"; then
	run_checked "$WORK/test_daemon.log" "$WORK/test_daemon" "$T" \
		"$WORK/x7-remoted" || rc=1
else
	echo "test build FAILED"
	rc=1
fi

echo "== MIPS cross-compile with -Wall -Wextra -Werror =="
if have_mips; then
	for f in "$SRC/x7-remoted.c" "$SRC/inject.c"; do
		if mipsel-linux-gnu-gcc -std=gnu11 -Wall -Wextra -Werror \
			-Wno-unused-parameter -O2 -c "$f" -o "$WORK/mips.o"; then
			echo "clean: ${f##*/}"
		else
			echo "MIPS build FAILED: ${f##*/}"
			rc=1
		fi
	done
else
	x7_skip "the MIPS cross-compile - no mipsel-linux-gnu-gcc (install gcc-mipsel-linux-gnu)"
fi

exit $rc

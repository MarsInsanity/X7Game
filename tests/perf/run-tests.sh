#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# run-tests - the PC side of the performance harness (tools/perf/): x7perf
# (framing, timeouts, resync, file push over the network and over serial,
# x7-bench parsing), bench.py end to end, the statistics and compare.py's
# verdicts and exit status. No hardware: the console is a real shell (bash,
# dash and BusyBox where there) behind a pty with fake x7-bench and nc.
# Needs pyserial (python3 -m pip install pyserial); skipped without it.
set -u
HT=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
REPO=$(cd "$HT/../.." && pwd)
. "$REPO/tests/lib/common.sh"
x7_work_init
fail=0

if ! python3 -c 'import serial' 2>/dev/null; then
	x7_skip "the performance harness tests - no pyserial (python3 -m pip install pyserial)"
	exit 0
fi

echo "== tools/perf: the PC side of the performance harness =="
if [ -n "${X7_BUSYBOX:-}" ]; then
	export X7PERF_TEST_BUSYBOX=$X7_BUSYBOX
fi
# no .pyc files in the source tree; a work directory of our own for the temp files
export PYTHONDONTWRITEBYTECODE=1 TMPDIR=$X7TEST_WORK
mkdir -p "$X7TEST_WORK"
# (Python 3.12 can list the slowest tests: where a slow runner's time goes)
DUR=
python3 -c 'import sys; sys.exit(sys.version_info < (3, 12))' && DUR="--durations 8"
if timeout 900 python3 -B -m unittest discover -v $DUR -s "$HT" -p 'test_*.py' 2>&1 |
	tee "$X7TEST_WORK/perf.log" | grep -E '^(Ran |OK|FAILED|ERROR|FAIL)' ; then
	:
fi
if grep -qE '^(FAILED|ERROR:|FAIL:)' "$X7TEST_WORK/perf.log" ||
	! grep -qE '^OK' "$X7TEST_WORK/perf.log" ||
	! grep -qE '^Ran [1-9]' "$X7TEST_WORK/perf.log"; then
	grep -vE ' \.\.\. ok$' "$X7TEST_WORK/perf.log" | tail -60
	echo "FAIL: the tools/perf tests"
	fail=1
else
	echo "ok: the tools/perf tests"
fi
grep -A9 'Slowest test durations' "$X7TEST_WORK/perf.log" | grep -vE '^(-+|)$'
# an unclosed file or socket in a test is a leak the next one will hit
if grep -q 'ResourceWarning' "$X7TEST_WORK/perf.log"; then
	grep -B1 -A1 'ResourceWarning' "$X7TEST_WORK/perf.log" | head -20
	echo "FAIL: ResourceWarning in the tools/perf tests (a file or socket left open)"
	fail=1
fi
shells=$(python3 -B -c 'import sys; sys.path.insert(0, sys.argv[1]); import fakeconsole; print(" ".join(n for n, _ in fakeconsole.available_shells()))' "$HT")
echo "   (console shells tried: ${shells:-none: no bash, dash or busybox})"
[ -n "$shells" ] || x7_skip "the console shells - none found, the framing was not exercised"

echo "== the command line tools run =="
for t in x7perf x7shot bench compare; do
	if python3 -B "$REPO/tools/perf/$t.py" -h >/dev/null 2>&1; then
		echo "ok: $t.py -h"
	else
		echo "FAIL: $t.py -h"
		fail=1
	fi
done
if python3 -B "$REPO/tools/perf/bench.py" --dry-run \
	--scenes "$REPO/tools/perf/scenes.example.toml" >/dev/null; then
	echo "ok: bench.py --dry-run on scenes.example.toml"
else
	echo "FAIL: scenes.example.toml"
	fail=1
fi
if [ -n "$(find "$REPO/tools/perf" "$HT" -name '__pycache__' 2>/dev/null)" ]; then
	echo "FAIL: __pycache__ left in the source tree"
	fail=1
fi

echo
[ $fail = 0 ] && echo "ALL PERF TESTS PASSED" || echo "SOME PERF TESTS FAILED"
exit $fail

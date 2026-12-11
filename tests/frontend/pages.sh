#!/bin/bash
# pages - the whole run: build (ASan/UBSan, strict warnings), the sysconf
# unit test, the existing regressions (regress.sh, the old scenario runs),
# then the page scenarios (scenarios.sh, scenarios2.sh). The work directory
# (and everything under it) is cleaned by common.sh or by tests/run.sh.
PGDIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
. "$PGDIR/common.sh"
mkdir -p "$OUT" "$LOG" "$SHOTS_WIN"
build_asan

echo "== sysconf unit test =="
SCT=$X7TEST_WORK/sctest
if gcc -O1 -g -fsanitize=address,undefined -std=gnu11 -Wall -Wextra \
    -Wno-unused-parameter -I"$SRC" -o "$X7TEST_WORK/sctest-bin" \
    "$PGDIR/sysconftest.c" 2>"$LOG/sct.log"; then
	mkdir -p "$SCT/share/system"
	X7FE_ROOT="$SCT" ASAN_OPTIONS=detect_leaks=1 "$X7TEST_WORK/sctest-bin" \
	    >"$LOG/sct.out" 2>&1 || { echo "FAIL: sysconftest exit"; fail=1; }
	grep -c '^ok:' "$LOG/sct.out" | sed 's/^/sysconf checks ok: /'
	grep '^FAIL' "$LOG/sct.out" && fail=1
	grep -qE 'AddressSanitizer|runtime error' "$LOG/sct.out" && { echo "FAIL: sanitizer in sysconftest"; fail=1; }
	tail -1 "$LOG/sct.out"
else
	echo "FAIL: sysconftest build"; cat "$LOG/sct.log"; fail=1
fi

echo "== the existing regressions (regress.sh) =="
bash "$PGDIR/regress.sh" 2>&1 | tee "$LOG/regress.out" | grep -E '^(FAIL|== result|== run|-- run)'
grep -q '== result: PASS ==' "$LOG/regress.out" || fail=1

if [ -f "$PGDIR/scenarios.sh" ]; then
	. "$PGDIR/scenarios.sh"
fi
if [ -f "$PGDIR/scenarios2.sh" ]; then
	. "$PGDIR/scenarios2.sh"
fi
if [ -f "$PGDIR/views.sh" ]; then
	. "$PGDIR/views.sh"
fi
if [ -f "$PGDIR/battery.sh" ]; then
	. "$PGDIR/battery.sh"
fi
if [ -f "$PGDIR/colors.sh" ]; then
	. "$PGDIR/colors.sh"
fi
if [ -f "$PGDIR/hide.sh" ]; then
	. "$PGDIR/hide.sh"
fi
# G4's page fixes (reset and the USB shell, settings bursts, ...)
if [ -f "$PGDIR/g4pages.sh" ]; then
	. "$PGDIR/g4pages.sh"
fi
# G3's core fixes (also runs alone)
if [ -f "$PGDIR/g3core.sh" ]; then
	. "$PGDIR/g3core.sh"
fi
# Arabic: the pages mirrored right to left (docs/RTL-PLAN.md 4.6; also runs alone)
if [ -f "$PGDIR/rtl.sh" ]; then
	. "$PGDIR/rtl.sh"
fi
# the UI sounds and Settings > Sound (also runs alone)
if [ -f "$PGDIR/sound.sh" ]; then
	. "$PGDIR/sound.sh"
fi
# Settings > Memory (also runs alone)
if [ -f "$PGDIR/memory.sh" ]; then
	. "$PGDIR/memory.sh"
fi
# the phase 1 baseline comparison is optional: the snapshots it compares
# against are not committed (3.7 MB); run it when the baseline is there
if [ -d "$PGDIR/base-phase1" ] && png_available; then
	echo "== light mode against the phase 1 snapshots =="
	python3 "$PGDIR/cmpbase.py" "$PGDIR/base-phase1" "$SHOTS_WIN" || fail=1
else
	echo "SKIP: the phase 1 baseline comparison (no base-phase1/ or no Pillow)"
fi
echo "== overall: $([ "$fail" -eq 0 ] && echo PASS || echo FAIL) =="
exit "$fail"

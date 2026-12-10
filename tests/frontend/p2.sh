#!/bin/bash
# p2 - only the phase 2 scenarios: build, tree, scenarios2
PGDIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
. "$PGDIR/common.sh"
mkdir -p "$OUT" "$LOG"
build_asan
. "$PGDIR/scenarios2.sh"
echo "logs and snapshots: $LOG, $OUT"
echo "== phase 2: $([ "$fail" -eq 0 ] && echo PASS || echo FAIL) =="
exit "$fail"

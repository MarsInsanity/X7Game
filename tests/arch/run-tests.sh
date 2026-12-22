#!/bin/bash
# The structure checks: every check-*.sh and check-*.py in this folder, in the
# order of their names. A new check only has to be put here; it prints what is
# wrong and ends with a code other than 0. They read the source and build
# nothing.
# Usage: tests/arch/run-tests.sh
HERE=$(cd "$(dirname "$0")" && pwd)
LC_ALL=C
export LC_ALL

ran=0
failed=
for t in "$HERE"/check-*; do
	case $t in
	*.sh) run=(bash "$t") ;;
	*.py) run=(python3 -B "$t") ;;
	*) continue ;;
	esac
	name=${t##*/}
	echo "== $name"
	ran=$((ran + 1))
	"${run[@]}" || failed="$failed $name"
done

if [ "$ran" = 0 ]; then
	echo "arch: no checks in $HERE"
	exit 1
fi
if [ -n "$failed" ]; then
	echo "arch: FAILED:$failed"
	exit 1
fi
echo "arch: all $ran checks passed"

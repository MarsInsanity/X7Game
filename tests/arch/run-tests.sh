#!/bin/bash
# The structure checks: every check-*.sh and check-*.py in this folder, in the
# order of their names. A new check only has to be put here; it prints what is
# wrong and ends with a code other than 0. They read the source and build
# nothing.
#
# After them, the checks' own tests: every self-*.sh and self-*.py here. Each
# doctors a small copy of what its check reads, one mistake per rule, and
# fails when the check does not say so. A check nobody has seen fail proves
# nothing.
# Usage: tests/arch/run-tests.sh
HERE=$(cd "$(dirname "$0")" && pwd)
LC_ALL=C
export LC_ALL

out=$(mktemp) || exit 1
trap 'rm -f "$out"' EXIT

ran=0
self=0
failed=
for t in "$HERE"/check-* "$HERE"/self-*; do
	case $t in
	*.sh) run=(bash "$t") ;;
	*.py) run=(python3 -B "$t") ;;
	*) continue ;;
	esac
	name=${t##*/}
	echo "== $name"
	case $name in
	self-*) self=$((self + 1)) ;;
	*) ran=$((ran + 1)) ;;
	esac
	"${run[@]}" | tee -a "$out"
	[ "${PIPESTATUS[0]}" = 0 ] || failed="$failed $name"
done

if [ "$ran" = 0 ]; then
	echo "arch: no checks in $HERE"
	exit 1
fi
if [ -n "$failed" ]; then
	echo "arch: FAILED:$failed"
	exit 1
fi
# a WARN fails nothing: at least the last line says that there was one
warns=$(grep -c '^WARN:' "$out")
tail=
[ "$self" = 0 ] || tail="$tail, $self of their own tests"
[ "$warns" = 0 ] || tail="$tail, $warns WARN line(s) above"
echo "arch: all $ran checks passed$tail"

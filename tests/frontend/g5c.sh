#!/bin/bash
# g5c - the frontend's shared binary reader and shared config writer
# (review group G5c), each with a unit test of its own:
#   BR  binreader.c: the bounds-checked little-endian reads, the errors
#       they leave, the whole-file read and its ceiling, and both model
#       loaders (scene.c's .x7s, setmodel.c's .x7m) refusing a truncated
#       or damaged file while every model mkmodels.py packs still loads
#       (binreadtest.c);
#   CFG the atomic writer behind settings.c and sysconf.c: the settings
#       file written byte for byte around the lines it does not change
#       (CRLF, comments, unknown lines, duplicate keys, a last line with
#       no ending), the hold/release batch, and every write failure (a
#       temp file that cannot be made, a rename that cannot replace the
#       file) with its rollback (settingstest.c). sysconf.c's side of the
#       same writer is checked by pages.sh's sysconf unit test.
# Sourced by pages.sh after the other scenarios, or run alone (it then
# makes its own work directory).
if [ -z "${PGDIR:-}" ] || ! type x7_work_init >/dev/null 2>&1; then
	PGDIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
	. "$PGDIR/common.sh"
	mkdir -p "$OUT" "$LOG"
	G5C_ALONE=1
fi

G5T=$X7TEST_WORK/g5c
G5FL="-O1 -g -fsanitize=address,undefined -std=gnu11 -DX7_HEADLESS -Wall \
-Wextra -Wno-unused-parameter"
rm -rf "$G5T" && mkdir -p "$G5T/models" "$G5T/scratch"
python3 -B "$REPO/tools/frontend/mkmodels.py" "$REPO/assets/models" \
	"$G5T/models" >"$LOG/g5c-mkmodels.log" 2>&1 ||
	{ echo "FAIL: mkmodels for g5c"; cat "$LOG/g5c-mkmodels.log"; fail=1; }

# g5c_unit <name> <build: gcc args after -o> <binary> <its args...>;
# runs one unit test: FAIL lines, the sanitizer, and its own summary
g5c_unit() {
	local name=$1 build=$2 bin=$3 log=$LOG/g5c-$1

	shift 3
	# shellcheck disable=SC2086 # the flags and the sources
	if ! gcc $G5FL -I"$SRC" -o "$bin" $build 2>"$log.build"; then
		echo "FAIL: $name build"; cat "$log.build"; fail=1; return
	fi
	"$bin" "$@" >"$log.out" 2>&1 || fail=1
	grep -E '^FAIL' "$log.out" && fail=1
	grep -qE 'AddressSanitizer|UndefinedBehaviorSanitizer|runtime error' \
		"$log.out" && { echo "FAIL: sanitizer in $name"; fail=1; }
	tail -1 "$log.out"
}

echo "== G5C/BR: binreader.c and the .x7s/.x7m loaders =="
export ASAN_OPTIONS=detect_leaks=1
g5c_unit br \
	"$PGDIR/binreadtest.c $SRC/binreader.c $SRC/scene.c $SRC/setmodel.c -lm" \
	"$G5T/br" "$G5T/models" "$G5T/scratch"
unset ASAN_OPTIONS

echo "== G5C/CFG: the shared writer, settings.c byte for byte and refused =="
rm -rf "$G5T/stroot" && mkdir -p "$G5T/stroot/share/system"
# X7FE_ROOT for path_of(); ASan sees the lines the store holds
export X7FE_ROOT="$G5T/stroot" ASAN_OPTIONS=detect_leaks=1
g5c_unit st "$PGDIR/settingstest.c" "$G5T/st"
unset X7FE_ROOT ASAN_OPTIONS

unset G5T G5FL
if [ -n "${G5C_ALONE:-}" ]; then
	echo "== g5c: $([ "$fail" -eq 0 ] && echo PASS || echo FAIL) =="
	exit "$fail"
fi

#!/bin/bash
# Build and run the host tests for security.c, then cross-compile it for the
# console with -Wall -Wextra and no warnings. Everything lives under the
# work directory (common to tests/run.sh, or made and cleaned here). The
# suite is optional: tests/run.sh skips it when security.c is not there.
set -u
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
SRC=$REPO/br2-external/package/x7-frontend/src
if [ -z "${X7TEST_WORK:-}" ]; then
	X7TEST_WORK=$(mktemp -d "${TMPDIR:-/tmp}/x7tests.XXXXXX")
	export X7TEST_WORK
	[ "${X7TEST_KEEP:-0}" = 1 ] || trap "rm -rf '$X7TEST_WORK'" EXIT
fi
WORK=$X7TEST_WORK/security
ROOT=$WORK/root
rc=0

rm -rf "$WORK"
mkdir -p "$ROOT"

FILE_DEF="\"$ROOT/security\""
USAGE_DEF="\"$ROOT/playtime\""

echo "== host build =="
if gcc -std=gnu11 -Wall -Wextra -Wno-unused-parameter -O2 \
	-I"$SRC" -DSEC_FILE="$FILE_DEF" -DSEC_USAGE_FILE="$USAGE_DEF" \
	-DWORKDIR="\"$ROOT\"" \
	-o "$WORK/test" "$HERE/test_security.c" "$SRC/security.c"; then
	:
else
	echo "host build FAILED"
	exit 1
fi

echo "== tests =="
"$WORK/test" || rc=1

echo "== the KDF's cost on this PC (the console is slower; see docs) =="
gcc -std=gnu11 -O2 -I"$SRC" -o "$WORK/bench" "$HERE/bench.c" \
	"$SRC/security.c" && "$WORK/bench" || rc=1

echo "== MIPS cross-compile with -Wall -Wextra =="
if command -v mipsel-linux-gnu-gcc >/dev/null; then
	for opt in -O2 -Os; do
		out=$WORK/security-mips$opt.o
		if mipsel-linux-gnu-gcc -std=gnu11 -Wall -Wextra \
			-Wno-unused-parameter $opt -c "$SRC/security.c" -o "$out" \
			2> "$WORK/warn$opt.txt"; then
			if [ -s "$WORK/warn$opt.txt" ]; then
				echo "warnings at $opt:"
				cat "$WORK/warn$opt.txt"
				rc=1
			else
				echo "$opt: clean"
			fi
		else
			echo "MIPS build FAILED at $opt"
			cat "$WORK/warn$opt.txt"
			rc=1
		fi
	done
else
	echo "SKIP: the MIPS cross-compile - no mipsel-linux-gnu-gcc (install gcc-mipsel-linux-gnu)"
fi
# the same for a host -O0 build: the tests compile at -O2, where some
# warnings do not appear
if gcc -std=gnu11 -Wall -Wextra -Wno-unused-parameter -O0 -I"$SRC" \
	-c "$SRC/security.c" -o "$WORK/host-o0.o" 2> "$WORK/warn-o0.txt"; then
	if [ -s "$WORK/warn-o0.txt" ]; then
		echo "host -O0 warnings:"; cat "$WORK/warn-o0.txt"; rc=1
	else
		echo "host -O0: clean"
	fi
else
	echo "host -O0 build FAILED"; rc=1
fi

exit $rc

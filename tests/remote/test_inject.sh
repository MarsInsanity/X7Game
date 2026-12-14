#!/bin/bash
# The remote pad's injection (REMOTE-PLAN 3, the x7-remote package): inject.c
# over the X7R_FAKE_UINPUT stand-in, and x7-padd's merge of the Remote Pad
# over fake devices - both under ASan + UBSan; then the two sources cross-
# compiled for the console with -Wall -Wextra and no warnings. Everything
# lives under the work directory (common to tests/run.sh, or made and
# cleaned here), in remote-inject/ of its own so it shares nothing with the
# suite's other parts. Run by the suite's run-tests.sh, the single
# dispatcher; alone, it makes and cleans its own work directory.
set -u
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
RMT=$REPO/br2-external/package/x7-remote/src
HW=$REPO/br2-external/package/x7-hwmon/src
. "$REPO/tests/lib/common.sh"
x7_work_init
WORK=$X7TEST_WORK/remote-inject
rc=0
rm -rf "$WORK"
mkdir -p "$WORK"
export X7R_TEST_DIR=$WORK

SAN="-std=gnu11 -Wall -Wextra -Wno-unused-parameter -O1 -g
	-fsanitize=address,undefined -fno-sanitize-recover=all"

echo "== inject.c over the fake uinput (ASan + UBSan) =="
# shellcheck disable=SC2086
if gcc $SAN -I"$RMT" -o "$WORK/test_inject" \
	"$HERE/test_inject.c" "$RMT/inject.c" 2>"$WORK/build1.log"; then
	"$WORK/test_inject" || rc=1
else
	echo "host build FAILED"; cat "$WORK/build1.log"; rc=1
fi

echo "== x7-padd merges the Remote Pad (ASan + UBSan) =="
# shellcheck disable=SC2086
if gcc $SAN -Dmain=x7_padd_main -c -o "$WORK/padd.o" "$HW/x7-padd.c" \
	2>"$WORK/build2.log" &&
   gcc $SAN -I"$RMT" -o "$WORK/test_padd" "$HERE/test_padd.c" \
	"$WORK/padd.o" \
	-Wl,--wrap=open,--wrap=ioctl,--wrap=opendir,--wrap=readdir,--wrap=closedir \
	2>>"$WORK/build2.log"; then
	"$WORK/test_padd" || rc=1
else
	echo "host build FAILED"; cat "$WORK/build2.log"; rc=1
fi

echo "== MIPS cross-compile with -Wall -Wextra =="
if have_mips; then
	for f in "$RMT/inject.c" "$HW/x7-padd.c"; do
		out=$WORK/$(basename "$f").mips.o
		if mipsel-linux-gnu-gcc -std=gnu11 -Wall -Wextra \
			-Wno-unused-parameter -O2 -c "$f" -o "$out" \
			2>"$WORK/warn.txt"; then
			if [ -s "$WORK/warn.txt" ]; then
				echo "warnings for $(basename "$f"):"
				cat "$WORK/warn.txt"
				rc=1
			else
				echo "$(basename "$f"): clean"
			fi
		else
			echo "MIPS build FAILED: $(basename "$f")"
			cat "$WORK/warn.txt"
			rc=1
		fi
	done
else
	x7_skip "the MIPS cross-compile - no mipsel-linux-gnu-gcc (install gcc-mipsel-linux-gnu)"
fi

echo "== remote/inject: $([ "$rc" -eq 0 ] && echo PASS || echo FAIL) =="
exit "$rc"

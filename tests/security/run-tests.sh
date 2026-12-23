#!/bin/bash
# Build and run the host tests for security.c (ASan + UBSan: the PIN and
# security files are parsed here), then cross-compile it for the console
# with -Wall -Wextra and no warnings. Everything lives under the work
# directory (common to tests/run.sh, or made and cleaned here).
set -u
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
SRC=${X7_SRC:-$REPO/br2-external/package/x7-frontend/src}
. "$REPO/tests/lib/common.sh"
x7_work_init
WORK=$X7TEST_WORK/security
ROOT=$WORK/root
rc=0

rm -rf "$WORK"
mkdir -p "$ROOT"
# S00x7boot's /boot marker: the console build fails closed without it, so
# the tests start from a mounted boot partition (test_boot_unmounted()
# overwrites it and puts "ok" back)
echo ok >"$ROOT/boot.state"

FILE_DEF="\"$ROOT/security\""
USAGE_DEF="\"$ROOT/playtime\""
BOOT_DEF="\"$ROOT/boot.state\""
SAN="-g -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer"

# hooktab.c: the table of hooks security.c closes the USB shell through. It
# stays empty in all the builds here, on purpose: there is no devopts.c (the
# shell closing with a PIN and with child mode is tests/frontend/g3core.sh's)
echo "== host build (ASan + UBSan) =="
if gcc -std=gnu11 -Wall -Wextra -Wno-unused-parameter -O2 $SAN \
	-I"$SRC" -I"$X7_COMMON_DIR" -DSEC_FILE="$FILE_DEF" -DSEC_USAGE_FILE="$USAGE_DEF" \
	-DSEC_BOOT_STATE="$BOOT_DEF" \
	-DWORKDIR="\"$ROOT\"" \
	-Wl,--wrap=open \
	-o "$WORK/test" "$HERE/test_security.c" "$HERE/faultio.c" \
	"$SRC/security.c" "$SRC/hooktab.c" "$X7_COMMON_DIR/x7emu.c"; then
	:
else
	echo "host build FAILED"
	exit 1
fi

echo "== tests =="
ASAN_OPTIONS=detect_leaks=1 "$WORK/test" 2>"$WORK/test.err" || rc=1
cat "$WORK/test.err"
if grep -qE 'AddressSanitizer|UndefinedBehaviorSanitizer|LeakSanitizer|runtime error' \
	"$WORK/test.err"; then
	echo "FAIL: a sanitizer report"
	rc=1
fi

echo "== the four readers of the security file (agree.sh) =="
X7TEST_WORK=$X7TEST_WORK bash "$HERE/agree.sh" || rc=1

echo "== the KDF's cost on this PC (the console is slower; see docs) =="
gcc -std=gnu11 -O2 -I"$SRC" -o "$WORK/bench" "$HERE/bench.c" \
	"$SRC/security.c" "$SRC/hooktab.c" && "$WORK/bench" || rc=1

echo "== MIPS cross-compile with -Wall -Wextra =="
if have_mips; then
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
	x7_skip "the MIPS cross-compile - no mipsel-linux-gnu-gcc (install gcc-mipsel-linux-gnu)"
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

#!/bin/bash
# compile check: host and MIPS strict flags, one object at a time (memory is
# tight), -Werror: a warning fails it. Nothing is written inside the
# repository: the objects and the generated header go to the work
# directory. The MIPS pass is skipped with a message when the cross
# compiler is absent. (tests/run.sh does not run it: builds.sh makes the
# same passes, in parallel; this one is for a machine short of memory.)
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
SRC=${X7_SRC:-$REPO/br2-external/package/x7-frontend/src}
if [ -z "${X7TEST_WORK:-}" ]; then
	X7TEST_WORK=$(mktemp -d "${TMPDIR:-/tmp}/x7tests.XXXXXX")
	export X7TEST_WORK
	[ "${X7TEST_KEEP:-0}" = 1 ] || trap "rm -rf '$X7TEST_WORK'" EXIT
fi
G=$X7TEST_WORK/chk_gen
mkdir -p "$G"
cd "$SRC" || exit 1
# the files are compiled where they are: a header generated into the tree
# (make run there by hand) would be found before -I"$G" and hide a stale
# table; it is not this check's to delete
if [ -e i18n_data.h ]; then
	echo "FAIL: $SRC/i18n_data.h exists (a generated file; remove it): it would shadow the fresh header"
	exit 1
fi
python3 -B "$REPO/tools/i18n/gen.py" "$REPO/assets/i18n" "$G/i18n_data.h" || exit 1
W="-Wall -Wextra -Wno-unused-parameter -Wmissing-prototypes -Wmissing-declarations -Wshadow -Wstrict-prototypes -Wformat=2 -Werror"
rc=0
SRCS=$(make -s --no-print-directory -f Makefile -f <(printf 'print-sources:\n\t@echo $(SOURCES)\n') print-sources)
C=$REPO/br2-external/common
W="$W -I$C"
for f in $SRCS "$C/x7pos.c" "$C/x7emu.c"; do
	gcc -O2 -std=gnu11 -DX7_HEADLESS $W -I"$G" -c -o "$X7TEST_WORK/chk.o" "$f" 2>&1 || rc=1
done
echo "-- host done"
if which mipsel-linux-gnu-gcc >/dev/null; then
	for f in $SRCS "$C/x7pos.c" "$C/x7emu.c"; do
		mipsel-linux-gnu-gcc -march=mips32r2 -O2 -std=gnu11 -ffast-math -fno-finite-math-only $W -I"$G" -c -o "$X7TEST_WORK/chk.o" "$f" 2>&1 || rc=1
	done
	echo "-- mips done"
else
	echo "SKIP: the MIPS pass - no mipsel-linux-gnu-gcc (install gcc-mipsel-linux-gnu)"
fi
echo "-- chk done rc=$rc"
exit $rc

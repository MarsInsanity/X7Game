#!/bin/bash
# builds - the Makefile's own targets and the strict flags, in a copy of the
# sources (nothing is built inside the repository): make, make host, and
# the MIPS cross build, all -Werror, with -Wmissing-prototypes and
# -Wmissing-declarations; then every file once more with extra warnings
# (-Wshadow, -Wstrict-prototypes, -Wformat=2), -Werror: the host with the
# headless and the device code paths, and MIPS (the console's compiler,
# the Makefile's float flags). Compiles run in parallel
# (X7TEST_JOBS, default: the CPUs). The MIPS passes are skipped with a
# message when the cross compiler is absent.
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
SRC=${X7_SRC:-$REPO/br2-external/package/x7-frontend/src}
. "$REPO/tests/lib/common.sh"
x7_work_init
W=$X7TEST_WORK/buildsrc
rc=0
rm -rf "$W"
mkdir -p "$W"
cp "$SRC"/* "$W"/
cd "$W" || exit 1
STRICT="-Wmissing-prototypes -Wmissing-declarations -Werror"
# the copy is outside the tree: the translations' and br2-external/common's
# paths, as Buildroot passes them
I18N="I18N_DIR=$REPO/assets/i18n I18N_GEN=$REPO/tools/i18n/gen.py X7_COMMON_DIR=$X7_COMMON_DIR"
J=-j$X7_JOBS

echo "== make host =="
make $J $I18N host HOSTFLAGS="-O2 -g -DX7_HEADLESS -std=gnu11 -Wall -Wextra -Wno-unused-parameter $STRICT" 2>&1 | grep -E '(warning|error):' ; [ "${PIPESTATUS[0]}" -eq 0 ] && echo "ok: make host" || { echo "FAIL: make host"; rc=1; }
# x7-frontend sets every hook of the table (hooktab.h, hooks.c), each to its
# own function: a NULL is a call that silently never happens (the USB shell
# left open in child mode, a play time that never pauses)
bash "$REPO/tests/arch/check-weak.sh" --table ./x7-frontend-host || rc=1
echo "== make (native) =="
make $J $I18N CFLAGS="$STRICT" 2>&1 | grep -E '(warning|error):'; [ "${PIPESTATUS[0]}" -eq 0 ] && echo "ok: make" || { echo "FAIL: make"; rc=1; }
make clean >/dev/null
echo "== make (MIPS, the console's compiler and flags) =="
if have_mips; then
	make $J $I18N CC=mipsel-linux-gnu-gcc CFLAGS="-march=mips32r2 -mtune=74kf2_1 $STRICT" 2>&1 | grep -E '(warning|error):'; [ "${PIPESTATUS[0]}" -eq 0 ] && echo "ok: make (MIPS)" || { echo "FAIL: make (MIPS)"; rc=1; }
else
	x7_skip "make (MIPS) - no mipsel-linux-gnu-gcc (install gcc-mipsel-linux-gnu)"
fi
echo "== extra warnings, one file at a time =="
# the translation header of its own, in the work directory: what make left
# in the copy is gone after make clean (or never there when the MIPS pass
# is skipped), and nothing is ever written into the source tree
G=$X7TEST_WORK/builds-gen
mkdir -p "$G"
rm -f "$W"/i18n_data.h
python3 -B "$REPO/tools/i18n/gen.py" "$REPO/assets/i18n" "$G/i18n_data.h" >/dev/null || { echo "FAIL: gen.py"; rc=1; }
X="-Wall -Wextra -Wno-unused-parameter -Wmissing-prototypes -Wmissing-declarations -Wshadow -Wstrict-prototypes -Wformat=2 -Werror -I$G -I$X7_COMMON_DIR"
SRCS=$(make -s --no-print-directory -f Makefile -f <(printf 'print-sources:\n\t@echo $(SOURCES)\n') print-sources)
SRCS="$SRCS $X7_COMMON_DIR/x7pos.c $X7_COMMON_DIR/x7emu.c"
# pass <name> <compiler and flags...>: every source file, -c, in parallel
pass() {
	local name=$1
	shift
	# shellcheck disable=SC2086 # the file list
	if X7_OBJDIR=$X7TEST_WORK/builds-obj/$name x7_pcompile \
	    "$X7TEST_WORK/builds-$name.log" "$@" -- $SRCS; then
		echo "ok: every file, extra warnings ($name)"
	else
		echo "FAIL: extra warnings ($name):"
		cat "$X7TEST_WORK/builds-$name.log"
		rc=1
	fi
}
# shellcheck disable=SC2086 # the flags
pass host-headless gcc -O2 -std=gnu11 -DX7_HEADLESS $X
# shellcheck disable=SC2086
pass host-device gcc -O2 -std=gnu11 $X
if have_mips; then
	# shellcheck disable=SC2086
	pass mips mipsel-linux-gnu-gcc -march=mips32r2 -O2 -std=gnu11 -ffast-math -fno-finite-math-only $X
else
	x7_skip "the MIPS pass - no mipsel-linux-gnu-gcc (install gcc-mipsel-linux-gnu)"
fi
rm -rf "$X7TEST_WORK/builds-obj"
echo "== builds: $([ $rc -eq 0 ] && echo PASS || echo FAIL) =="
exit $rc

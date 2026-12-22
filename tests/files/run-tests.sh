#!/bin/bash
# Build and run the host tests for fileops.c (the File Manager's file
# operations: ASan + UBSan, a temporary tree, names that are shell syntax,
# links, folders into themselves, failed and cancelled copies, the
# resolved-path rule for what is outside /share), then compile it for the
# host and, when there is a cross compiler, for the console with the
# repository's strict warning flags and no warnings.
set -u
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
SRC=${X7_SRC:-$REPO/br2-external/package/x7-frontend/src}
. "$REPO/tests/lib/common.sh"
x7_work_init
WORK=$X7TEST_WORK/files
rc=0

rm -rf "$WORK"
mkdir -p "$WORK"
SAN="-g -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer"
STRICT="-Wall -Wextra -Wshadow -Wstrict-prototypes -Wmissing-prototypes -Wformat=2 -Werror"

echo "== fileops host build (ASan + UBSan) =="
# (-Wl,--wrap=fsync: the test counts the write-outs; statwrap.c and the
# wraps count every statfs/statvfs call of the program)
if ! gcc -std=gnu11 $STRICT -Wno-unused-parameter -O1 $SAN -I"$SRC" \
	-Wl,--wrap=fsync "$HERE/statwrap.c" \
	-Wl,--wrap=statfs,--wrap=statfs64,--wrap=fstatfs,--wrap=fstatfs64 \
	-Wl,--wrap=statvfs,--wrap=statvfs64,--wrap=fstatvfs,--wrap=fstatvfs64 \
	-o "$WORK/test" "$HERE/test_fileops.c" "$SRC/fileops.c"; then
	echo "host build FAILED"
	exit 1
fi

echo "== fileops tests =="
ASAN_OPTIONS=detect_leaks=1 "$WORK/test" "$WORK/tree" \
	>"$WORK/test.out" 2>"$WORK/test.err" || rc=1
cat "$WORK/test.out" "$WORK/test.err"
if grep -qE 'AddressSanitizer|UndefinedBehaviorSanitizer|LeakSanitizer|runtime error' \
	"$WORK/test.err"; then
	echo "FAIL: a sanitizer report"
	rc=1
fi
# nothing may be left behind by the tests (a temporary copy name, a file
# a shell would have made from a name)
if [ -n "$(find "$WORK/tree" -mindepth 1 -print -quit 2>/dev/null)" ]; then
	echo "FAIL: the work folder is not empty after the tests:"
	find "$WORK/tree" -mindepth 1 | head
	rc=1
fi
if [ -e PWNED ] || [ -e /tmp/PWNED ]; then
	echo "FAIL: a name was run as a command"
	rc=1
fi

echo "== fileops.c at -O0 and -Os, no warnings =="
for opt in -O0 -Os; do
	if gcc -std=gnu11 $STRICT $opt -I"$SRC" -c "$SRC/fileops.c" \
		-o "$WORK/f$opt.o" 2>"$WORK/warn$opt.txt" &&
		[ ! -s "$WORK/warn$opt.txt" ]; then
		echo "host $opt: clean"
	else
		echo "host $opt: FAILED"
		cat "$WORK/warn$opt.txt"
		rc=1
	fi
done

echo "== MIPS cross-compile =="
if have_mips; then
	for opt in -O2 -Os; do
		if mipsel-linux-gnu-gcc -std=gnu11 $STRICT $opt -I"$SRC" \
			-c "$SRC/fileops.c" -o "$WORK/mips$opt.o" \
			2>"$WORK/mwarn$opt.txt" &&
			[ ! -s "$WORK/mwarn$opt.txt" ]; then
			echo "mips $opt: clean"
		else
			echo "mips $opt: FAILED"
			cat "$WORK/mwarn$opt.txt"
			rc=1
		fi
	done
else
	x7_skip "the MIPS cross-compile - no mipsel-linux-gnu-gcc (install gcc-mipsel-linux-gnu)"
fi

echo "== make install puts x7-files in /usr/bin (x7-launch execs it there) =="
MK=$WORK/mk
rm -rf "$MK" "$WORK/inst"
mkdir -p "$MK"
cp "$SRC"/* "$MK"/
rm -f "$MK/i18n_data.h"
if make -s -j"${X7_JOBS:-2}" -C "$MK" I18N_DIR="$REPO/assets/i18n" \
	I18N_GEN="$REPO/tools/i18n/gen.py" DESTDIR="$WORK/inst" PREFIX=/usr \
	install-files >"$WORK/install.log" 2>&1; then
	if [ -x "$WORK/inst/usr/bin/x7-files" ] &&
	   [ "$(stat -c %a "$WORK/inst/usr/bin/x7-files")" = 755 ]; then
		echo "ok: install-files: /usr/bin/x7-files, 0755"
	else
		echo "FAIL: install-files did not leave an executable 0755 /usr/bin/x7-files"
		rc=1
	fi
else
	echo "FAIL: make install-files"; tail -20 "$WORK/install.log"; rc=1
fi
# the whole install target and the Buildroot package both go through it
if make -n -C "$MK" I18N_DIR="$REPO/assets/i18n" \
	I18N_GEN="$REPO/tools/i18n/gen.py" X7_COMMON_DIR="$X7_COMMON_DIR" \
	DESTDIR="$WORK/inst2" PREFIX=/usr \
	install 2>/dev/null | grep -q "inst2/usr/bin/x7-files"; then
	echo "ok: make install installs x7-files"
else
	echo "FAIL: make install does not install x7-files"; rc=1
fi
if grep -q 'PREFIX=/usr install' "$SRC/../x7-frontend.mk"; then
	echo "ok: x7-frontend.mk installs with the Makefile's install target"
else
	echo "FAIL: x7-frontend.mk no longer runs the Makefile's install"; rc=1
fi

echo "== the File Manager's screens (ui-tests.sh) =="
bash "$HERE/ui-tests.sh" || rc=1

exit $rc

#!/bin/bash
# builds - the Makefile's own targets and the strict flags, in a copy of the
# sources (nothing is built inside the repository): make, make host, and
# the MIPS cross build, all -Werror, with -Wmissing-prototypes and
# -Wmissing-declarations; then every file once more with extra warnings.
# The MIPS pass is skipped with a message when the cross compiler is absent.
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
SRC=${X7_SRC:-$REPO/br2-external/package/x7-frontend/src}
if [ -z "${X7TEST_WORK:-}" ]; then
	X7TEST_WORK=$(mktemp -d "${TMPDIR:-/tmp}/x7tests.XXXXXX")
	export X7TEST_WORK
	[ "${X7TEST_KEEP:-0}" = 1 ] || trap "rm -rf '$X7TEST_WORK'" EXIT
fi
W=$X7TEST_WORK/buildsrc
rc=0
rm -rf "$W"
mkdir -p "$W"
cp "$SRC"/* "$W"/
cd "$W" || exit 1
STRICT="-Wmissing-prototypes -Wmissing-declarations -Werror"
# the copy is outside the tree: the translations' paths, as Buildroot
# passes them
I18N="I18N_DIR=$REPO/assets/i18n I18N_GEN=$REPO/tools/i18n/gen.py"

echo "== make host =="
make -j1 $I18N host HOSTFLAGS="-O2 -g -DX7_HEADLESS -std=gnu11 -Wall -Wextra -Wno-unused-parameter $STRICT" 2>&1 | grep -E '(warning|error):' ; [ "${PIPESTATUS[0]}" -eq 0 ] && echo "ok: make host" || { echo "FAIL: make host"; rc=1; }
echo "== make (native) =="
make -j1 $I18N CFLAGS="$STRICT" 2>&1 | grep -E '(warning|error):'; [ "${PIPESTATUS[0]}" -eq 0 ] && echo "ok: make" || { echo "FAIL: make"; rc=1; }
make clean >/dev/null
echo "== make (MIPS, the console's compiler and flags) =="
if which mipsel-linux-gnu-gcc >/dev/null; then
	make -j1 $I18N CC=mipsel-linux-gnu-gcc CFLAGS="-march=mips32r2 -mtune=74kf2_1 $STRICT" 2>&1 | grep -E '(warning|error):'; [ "${PIPESTATUS[0]}" -eq 0 ] && echo "ok: make (MIPS)" || { echo "FAIL: make (MIPS)"; rc=1; }
else
	echo "SKIP: make (MIPS) - no mipsel-linux-gnu-gcc (install gcc-mipsel-linux-gnu)"
fi
echo "== extra warnings, one file at a time =="
# the translation header of its own, in the work directory: what make left
# in the copy is gone after make clean (or never there when the MIPS pass
# is skipped), and nothing is ever written into the source tree
G=$X7TEST_WORK/builds-gen
mkdir -p "$G"
rm -f "$W"/i18n_data.h
python3 -B "$REPO/tools/i18n/gen.py" "$REPO/assets/i18n" "$G/i18n_data.h" >/dev/null || { echo "FAIL: gen.py"; rc=1; }
X="-Wall -Wextra -Wno-unused-parameter -Wmissing-prototypes -Wmissing-declarations -Wshadow -Wstrict-prototypes -Wformat=2 -Werror -I$G"
for f in $(make -s --no-print-directory -f Makefile -f <(printf 'print-sources:\n\t@echo $(SOURCES)\n') print-sources); do
	gcc -O2 -std=gnu11 -DX7_HEADLESS $X -c -o "$X7TEST_WORK/pgx.o" "$f" || { echo "FAIL: $f (host headless)"; rc=1; }
	gcc -O2 -std=gnu11 $X -c -o "$X7TEST_WORK/pgx.o" "$f" || { echo "FAIL: $f (host, device code path)"; rc=1; }
done
rm -f "$X7TEST_WORK/pgx.o"
echo "== builds: $([ $rc -eq 0 ] && echo PASS || echo FAIL) =="
exit $rc

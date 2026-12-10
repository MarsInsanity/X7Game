#!/bin/bash
# The built-in arcade names: the lookup and the fallback (test_arcade.c on
# the committed arcade_db.h), the strict and MIPS compiles of arcadedb.c,
# and, when the arcade cores' pinned source archives are here, the
# generator: tools/arcade/mkarcade.py on them must give exactly the
# committed arcade_db.h. The archives are looked for like tests/osd's
# ($X7_DL_DIR, $BR2_DL_DIR, ~/.buildroot-dl); without them that part is
# skipped with a message.
set -u
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
SRC=$REPO/br2-external/package/x7-frontend/src
GEN=$REPO/tools/arcade/mkarcade.py
if [ -z "${X7TEST_WORK:-}" ]; then
	X7TEST_WORK=$(mktemp -d "${TMPDIR:-/tmp}/x7tests.XXXXXX")
	export X7TEST_WORK
	[ "${X7TEST_KEEP:-0}" = 1 ] || trap "rm -rf '$X7TEST_WORK'" EXIT
fi
WORK=$X7TEST_WORK/arcade
rm -rf "$WORK"
mkdir -p "$WORK"
rc=0

SYSTEMS=$REPO/br2-external/board/r36sx/overlay/usr/share/x7game/systems.txt
LAUNCH=$REPO/br2-external/board/r36sx/overlay/usr/bin/x7-launch

echo "== the lookup, the fallback, systems.txt and the mame system =="
if gcc -std=gnu11 -Wall -Wextra -Wno-unused-parameter -O2 -I"$SRC" \
	-o "$WORK/test_arcade" "$HERE/test_arcade.c" "$SRC/arcadedb.c" \
	"$SRC/gmeta.c"; then
	"$WORK/test_arcade" "$SYSTEMS" || rc=1
else
	echo "FAIL: test_arcade does not build"
	rc=1
fi
# the "not supported" mark, as it works once gmeta.h defines the flag (a
# bit gmeta.h does not use yet)
if ! grep -q 'GMETA_UNSUPPORTED' "$SRC/gmeta.h"; then
	echo "== the same with GMETA_UNSUPPORTED defined (16) =="
	if gcc -std=gnu11 -Wall -Wextra -Wno-unused-parameter -O2 -I"$SRC" \
		-DGMETA_UNSUPPORTED=16 -o "$WORK/test_arcade_u" \
		"$HERE/test_arcade.c" "$SRC/arcadedb.c" "$SRC/gmeta.c"; then
		"$WORK/test_arcade_u" "$SYSTEMS" || rc=1
	else
		echo "FAIL: test_arcade with GMETA_UNSUPPORTED does not build"
		rc=1
	fi
fi

# x7-arcadeset, built by the frontend Makefile's own rule in a copy of the
# files it needs (host; MIPS only compiled)
echo "== x7-arcadeset =="
mkdir -p "$WORK/build" "$WORK/build-mips" "$WORK/bin"
for d in build build-mips; do
	cp "$SRC/Makefile" "$SRC/arcadedb.c" "$SRC/arcadedb.h" "$SRC/arcade_db.h" \
		"$SRC/x7-arcadeset.c" "$WORK/$d/"
done
if make -s -C "$WORK/build" CC=gcc CFLAGS="-O2 -Werror" x7-arcadeset; then
	cp "$WORK/build/x7-arcadeset" "$WORK/bin/"
else
	echo "FAIL: x7-arcadeset does not build"
	rc=1
fi
if command -v mipsel-linux-gnu-gcc >/dev/null; then
	if make -s -C "$WORK/build-mips" CC=mipsel-linux-gnu-gcc \
		CFLAGS="-O2 -Werror" x7-arcadeset; then
		echo "MIPS: clean"
	else
		echo "FAIL: x7-arcadeset for MIPS"
		rc=1
	fi
fi
ALL=fbalpha2012_cps1,fbalpha2012_cps2,fbalpha2012_neogeo
expect() {	# expect <exit> <output pattern> <args...>
	local want=$1 pat=$2 out got
	shift 2
	out=$("$WORK/bin/x7-arcadeset" "$@" 2>/dev/null)
	got=$?
	if [ "$got" != "$want" ] || ! printf '%s\n' "$out" | grep -qE -- "$pat"; then
		echo "FAIL: x7-arcadeset $*: exit $got, \"$out\" (want $want, /$pat/)"
		rc=1
	fi
}
if [ -x "$WORK/bin/x7-arcadeset" ]; then
	expect 0 '^fbalpha2012_cps1$' sf2 "$ALL"
	expect 0 '^fbalpha2012_cps2$' ssf2t "$ALL"
	expect 0 '^fbalpha2012_neogeo$' mslug "$ALL"
	expect 0 '^fbalpha2012_cps1$' SF2 "$ALL"
	expect 0 '^fbalpha2012_neogeo$' mslug fbalpha2012_neogeo
	expect 1 'runs on fbalpha2012_cps1, not on fbalpha2012_neogeo' sf2 fbalpha2012_neogeo
	expect 1 'not one this console.s arcade cores run' pacman "$ALL"
	expect 2 '^$' sf2 snes9x2005
	expect 3 '^$' sf2
	expect 3 '^$' "" "$ALL"
	[ "$rc" = 0 ] && echo "ok: the core of each set, the refusals"
fi

# x7-launch with its paths moved into the work directory: the set picks the
# core, an unknown set is refused with exit 5 before anything starts. The
# cores are not there, so a picked one ends in "no emulator <core>" (3).
launch_test() {	# launch_test <shell>
	local sh=$1 L=$WORK/launch-$1 out code ok=1

	rm -rf "$L"
	mkdir -p "$L/share/roms/mame" "$L/run" "$L/libretro" "$L/tmpsys"
	sed -e "s|/usr/share/|@USRSHARE@|g" \
	    -e "s|/usr/bin/x7-arcadeset|$WORK/bin/x7-arcadeset|g" \
	    -e "s|/usr/lib/libretro|$L/libretro|g" \
	    -e "s|/tmp/x7-system|$L/tmpsys|g" \
	    -e "s|/run/|$L/run/|g" \
	    -e "s|/share|$L/share|g" \
	    -e "s|@USRSHARE@|/usr/share/|g" "$LAUNCH" > "$L/x7-launch"
	run() {
		if [ "$sh" = busybox ]; then
			/tmp/bbx/usr/bin/busybox sh "$L/x7-launch" "$@" 2>"$L/err"
		else
			"$sh" "$L/x7-launch" "$@" 2>"$L/err"
		fi
	}
	gamelog() { cat "$L/tmpsys/logs/last-game.log" 2>/dev/null; }

	run "$ALL" "$L/share/roms/mame/pacman.zip"
	code=$?
	[ "$code" = 5 ] && gamelog | grep -q 'pacman.zip: not started: the arcade set "pacman" is not one' &&
		grep -q 'pacman' "$L/err" || { echo "$sh: unknown set: exit $code FAILED"; ok=0; }
	[ ! -e "$L/run/x7-emu.cmd" ] || { echo "$sh: unknown set touched /run FAILED"; ok=0; }

	run fbalpha2012_neogeo "$L/share/roms/mame/sf2.zip"
	code=$?
	[ "$code" = 5 ] && gamelog | grep -q 'runs on fbalpha2012_cps1, not on fbalpha2012_neogeo' ||
		{ echo "$sh: wrong core: exit $code FAILED"; ok=0; }

	run "$ALL" "$L/share/roms/mame/mslug.zip"
	code=$?
	[ "$code" = 3 ] && gamelog | grep -q "no emulator $L/libretro/fbalpha2012_neogeo_libretro.so" ||
		{ echo "$sh: list -> neogeo: exit $code FAILED"; gamelog | tail -2; ok=0; }

	run "$ALL" "$L/share/roms/mame/ssf2t.zip"
	code=$?
	[ "$code" = 3 ] && gamelog | grep -q "fbalpha2012_cps2_libretro.so" ||
		{ echo "$sh: list -> cps2: exit $code FAILED"; ok=0; }

	# not arcade cores: as before (the first of a list)
	run snes9x2005 "$L/share/roms/mame/game.sfc"
	code=$?
	[ "$code" = 3 ] && gamelog | grep -q "snes9x2005_libretro.so" ||
		{ echo "$sh: a non-arcade core: exit $code FAILED"; ok=0; }

	# no x7-arcadeset (an older image): the first core of the list
	sed -i "s|$WORK/bin/x7-arcadeset|$L/none|" "$L/x7-launch"
	run "$ALL" "$L/share/roms/mame/mslug.zip"
	code=$?
	[ "$code" = 3 ] && gamelog | grep -q "fbalpha2012_cps1_libretro.so" ||
		{ echo "$sh: without the tool: exit $code FAILED"; ok=0; }

	[ "$ok" = 1 ] && echo "$sh: x7-launch picks the core, refuses an unknown set" || rc=1
}
echo "== x7-launch =="
if [ -x "$WORK/bin/x7-arcadeset" ]; then
	for sh in sh dash; do
		if command -v "$sh" >/dev/null; then
			launch_test "$sh"
		else
			echo "SKIP: $sh not installed"
		fi
	done
	[ -x /tmp/bbx/usr/bin/busybox ] && launch_test busybox
fi

echo "== arcadedb.c: the frontend's flags, and MIPS =="
FLAGS="-std=gnu11 -Wall -Wextra -Wno-unused-parameter -O2 -ffast-math -Werror"
if gcc $FLAGS -c -o "$WORK/a.o" "$SRC/arcadedb.c"; then
	echo "host: clean"
else
	echo "FAIL: host"
	rc=1
fi
if command -v mipsel-linux-gnu-gcc >/dev/null; then
	if mipsel-linux-gnu-gcc $FLAGS -c -o "$WORK/a-mips.o" "$SRC/arcadedb.c"; then
		echo "MIPS: clean"
	else
		echo "FAIL: MIPS"
		rc=1
	fi
else
	echo "SKIP: the MIPS compile - no mipsel-linux-gnu-gcc"
fi

echo "== the generator on the pinned cores =="
if python3 -B "$GEN" --check "$SRC/arcade_db.h" 2> "$WORK/gen.log"; then
	cat "$WORK/gen.log"
elif grep -q "no .*tar.gz in" "$WORK/gen.log"; then
	echo "SKIP: the arcade cores' archives are not here (set X7_DL_DIR," \
		"or: tools/arcade/mkarcade.py --fetch-only --dl DIR)"
else
	cat "$WORK/gen.log"
	echo "FAIL: the generator"
	rc=1
fi
exit $rc

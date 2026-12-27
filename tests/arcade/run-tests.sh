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
SRC=${X7_SRC:-$REPO/br2-external/package/x7-frontend/src}
GEN=$REPO/tools/arcade/mkarcade.py
. "$REPO/tests/lib/common.sh"
x7_work_init
WORK=$X7TEST_WORK/arcade
rm -rf "$WORK"
mkdir -p "$WORK"
rc=0

SYSTEMS=$REPO/br2-external/board/r36sx/overlay/usr/share/x7game/systems.txt
LAUNCH=$REPO/br2-external/board/r36sx/overlay/usr/bin/x7-launch
LAUNCH_PARTS=$REPO/br2-external/board/r36sx/overlay/usr/libexec

echo "== the lookup, the fallback, systems.txt and the mame system =="
if gcc -std=gnu11 -Wall -Wextra -Wno-unused-parameter -O2 -I"$SRC" \
	-o "$WORK/test_arcade" "$HERE/test_arcade.c" "$SRC/arcadedb.c" \
	"$SRC/gmeta.c"; then
	"$WORK/test_arcade" "$SYSTEMS" | tee "$WORK/test_arcade.out"
	[ "${PIPESTATUS[0]}" = 0 ] || rc=1
	# gmeta.h defines the "not supported" flag: its checks must have run
	grep -q 'checked with GMETA_UNSUPPORTED' "$WORK/test_arcade.out" ||
		{ echo "FAIL: the GMETA_UNSUPPORTED checks did not run"; rc=1; }
else
	echo "FAIL: test_arcade does not build"
	rc=1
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
if have_mips; then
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
	expect 1 'not one this console.s arcade cores run' tekken3 "$ALL,mame2000"
	expect 1 'Pac.* runs on mame2000, not on fbalpha2012_cps1,' pacmanm "$ALL"
	expect 0 '^mame2000$' pacman "$ALL,mame2000"
	expect 0 '^fbalpha2012_cps1$' sf2 "$ALL,mame2000"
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
	cp "$LAUNCH" "$L/x7-launch"
	cp "$LAUNCH_PARTS"/x7-launch-*.sh "$L/"
	sed -i -e "s|/usr/share/|@USRSHARE@|g" \
	    -e "s|/usr/libexec/x7-launch-|$L/x7-launch-|g" \
	    -e "s|/usr/bin/x7-arcadeset|$WORK/bin/x7-arcadeset|g" \
	    -e "s|/usr/lib/libretro|$L/libretro|g" \
	    -e "s|/tmp/x7-system|$L/tmpsys|g" \
	    -e "s|/run/|$L/run/|g" \
	    -e "s|/share|$L/share|g" \
	    -e "s|@USRSHARE@|/usr/share/|g" "$L"/x7-launch*
	run() {
		if [ "$sh" = busybox ]; then
			"$X7_BUSYBOX" sh "$L/x7-launch" "$@" 2>"$L/err"
		else
			"$sh" "$L/x7-launch" "$@" 2>"$L/err"
		fi
	}
	gamelog() { cat "$L/tmpsys/logs/last-game.log" 2>/dev/null; }

	run "$ALL" "$L/share/roms/mame/tekken3.zip"
	code=$?
	[ "$code" = 5 ] && gamelog | grep -q 'tekken3.zip: not started: the arcade set "tekken3" is not one' &&
		grep -q 'tekken3' "$L/err" || { echo "$sh: unknown set: exit $code FAILED"; ok=0; }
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

	# x7-launch knows the table's cores by their names, and asks the table
	# for these alone: every one of them, also behind another in a list
	set --
	for c in $(sed -n '/ arcade_db_cores\[\]/,/};/s/^[^"]*"\([^"]*\)".*/\1/p' "$SRC/arcade_db.h"); do
		set -- "$@" "$c" "snes9x2005,$c"
	done
	[ $# -ge 8 ] || { echo "$sh: the table's cores: $# FAILED"; ok=0; }
	for c; do
		run "$c" "$L/share/roms/mame/tekken3.zip"
		code=$?
		[ "$code" = 5 ] || { echo "$sh: $c: exit $code, the table was not asked FAILED"; ok=0; }
	done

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
			x7_skip "$sh not installed"
		fi
	done
	# the console's own shell
	if [ -n "$X7_BUSYBOX" ]; then
		launch_test busybox
	else
		x7_no_busybox "x7-launch under BusyBox"
	fi
fi

echo "== arcadedb.c: the frontend's flags, and MIPS =="
FLAGS="-std=gnu11 -Wall -Wextra -Wno-unused-parameter -O2 -ffast-math -Werror"
if gcc $FLAGS -c -o "$WORK/a.o" "$SRC/arcadedb.c"; then
	echo "host: clean"
else
	echo "FAIL: host"
	rc=1
fi
if have_mips; then
	if mipsel-linux-gnu-gcc $FLAGS -c -o "$WORK/a-mips.o" "$SRC/arcadedb.c"; then
		echo "MIPS: clean"
	else
		echo "FAIL: MIPS"
		rc=1
	fi
else
	x7_skip "the MIPS compile - no mipsel-linux-gnu-gcc"
fi

# The Neo Geo core's package patches, on its pinned source: applied strictly,
# then a ROM cache is built with the core's own loaders and a ROM that fails
# (test_neocache.cpp), and ZipLoadFile() is given a read that fails.
echo "== the Neo Geo ROM cache after a ROM that did not load =="
NG_PKG=$REPO/br2-external/package/libretro-fbalpha2012-neogeo
NG_VER=$(sed -n 's/^LIBRETRO_FBALPHA2012_NEOGEO_VERSION = //p' "$NG_PKG"/*.mk)
NG_TGZ=
for d in ${X7_DL_DIR:-} ${BR2_DL_DIR:-} "$HOME/.buildroot-dl"; do
	for f in "$d/libretro-fbalpha2012-neogeo/libretro-fbalpha2012-neogeo-$NG_VER.tar.gz" \
		"$d/libretro-fbalpha2012-neogeo-$NG_VER.tar.gz"; do
		[ -n "$NG_TGZ" ] || [ ! -f "$f" ] || NG_TGZ=$f
	done
done
neo_test() {
	local ng=$WORK/ng p o

	mkdir -p "$ng" "$WORK/neocache"
	tar xzf "$NG_TGZ" -C "$ng" --strip-components=1 || return 1
	# as the .mk's pre-patch hook
	sed -i 's/\r$//' "$ng/src/burner/state.cpp"
	for p in "$NG_PKG"/0*.patch; do
		patch -d "$ng" -g0 -p1 -E --no-backup-if-mismatch -t -N --fuzz=0 -s < "$p" ||
			{ echo "FAIL: $(basename "$p") does not apply cleanly"; return 1; }
	done
	echo "ok: the Neo Geo core's patches apply cleanly"
	# the core's own objects; what of FB Alpha they call that the test does
	# not stub is in functions it never calls, dropped at the link
	for o in neogeo neo_romcache; do
		make -s -C "$ng" -f makefile.libretro platform=unix \
			CXX="g++ -ffunction-sections -fdata-sections -w" GIT_VERSION= \
			"src/burn/drv/neogeo/$o.o" > "$WORK/ng.log" 2>&1 ||
			{ tail -n 20 "$WORK/ng.log"; echo "FAIL: $o.cpp does not build"; return 1; }
	done
	(cd "$ng" && g++ -w -ffunction-sections -D__LIBRETRO__ \
		$(make -s -f makefile.libretro platform=unix GIT_VERSION= --eval \
			'x7-inc: ; @echo $(INCFLAGS)' x7-inc 2>/dev/null) \
		-Wl,--gc-sections -o "$WORK/test_neocache" "$HERE/test_neocache.cpp" \
		src/burn/drv/neogeo/neogeo.o src/burn/drv/neogeo/neo_romcache.o) ||
		{ echo "FAIL: test_neocache does not build"; return 1; }
	"$WORK/test_neocache" "$WORK/neocache" 2> "$WORK/neocache.log" || return 1

	# ZipLoadFile(): unzReadCurrentFile() fails, unzCloseCurrentFile() does
	# not (it checks the CRC only of an entry read to its end)
	{
		cat <<-'EOF'
			#include <stddef.h>
			typedef int INT32; typedef unsigned char UINT8; typedef unsigned int UINT32;
			#define ZIPFN_FILETYPE_ZIP 1
			#define UNZ_OK 0
			#define UNZ_CRCERROR (-105)
			static INT32 nFileType = 1, nCurrFile, nRead;
			static void *Zip = &nFileType;
			static int unzGoToFirstFile(void *) { return 0; }
			static int unzGoToNextFile(void *) { return 0; }
			static int unzOpenCurrentFile(void *) { return 0; }
			static int unzReadCurrentFile(void *, UINT8 *, INT32) { return nRead; }
			static int unzCloseCurrentFile(void *) { return 0; }
			static int nEof;
			static int unzeof(void *) { return nEof; }
		EOF
		awk '/^INT32 ZipLoadFile\(/ { on = 1 } on { sub(/\r$/, ""); print } on && /^}/ { exit }' \
			"$ng/src/burner/zipfn.cpp"
		cat <<-'EOF'
			int main()
			{
				UINT8 buf[8];
				INT32 n = 0;
				nRead = -3;	// Z_DATA_ERROR
				if (ZipLoadFile(buf, 8, &n, 0) == 0) return 1;
				nRead = 4;	// the stream ends, the entry has more
				if (ZipLoadFile(buf, 8, &n, 0) == 0) return 2;
				nEof = 1;	// a file shorter than the driver's ROM, read whole
				if (ZipLoadFile(buf, 8, &n, 0) != 0) return 3;
				nEof = 0;
				nRead = 8;
				return ZipLoadFile(buf, 8, &n, 0) != 0 || n != 8;
			}
		EOF
	} > "$WORK/zipread.cpp"
	g++ -w -o "$WORK/zipread" "$WORK/zipread.cpp" && "$WORK/zipread" ||
		{ echo "FAIL: ZipLoadFile() reports a failed read as loaded"; return 1; }
	echo "ok: ZipLoadFile() reports a failed read"

	# BurnStateSave(), the <game>.fs written as the game is closed: an old
	# file survives a failure, a full card and a kill in the middle
	{
		cat <<-'EOF'
			#include <fcntl.h>
			#include <signal.h>
			#include <stdio.h>
			#include <stdlib.h>
			#include <string.h>
			#include <sys/resource.h>
			#include <sys/wait.h>
			#include <unistd.h>
			typedef int INT32; typedef char TCHAR;
			#define _T(x) x
			#define _tfopen fopen
			static INT32 nEmbed;
			static void StateInfo(int *len, int *, int) { *len = 1; }
			static INT32 BurnStateSaveEmbed(FILE *f, INT32, INT32)
			{
				for (int i = 0; i < 1000; i++)
					fputs("new-nvram\n", f);
				return nEmbed;
			}
		EOF
		awk '/^INT32 BurnStateSave\(/ { on = 1 } on { print } on && /^}/ { exit }' \
			"$ng/src/burner/state.cpp"
		cat <<-'EOF'
			static const char *fs;
			static void old(void)
			{
				FILE *f = fopen(fs, "w");
				fputs("old", f);
				fclose(f);
			}
			static bool starts(const char *want)
			{
				char b[32] = "", tmp[1100];
				FILE *f = fopen(fs, "r");
				if (f) { if (!fgets(b, sizeof(b), f)) b[0] = 0; fclose(f); }
				snprintf(tmp, sizeof(tmp), "%s.tmp", fs);
				return !strncmp(b, want, strlen(want)) && access(tmp, F_OK);
			}
			int main(int, char **argv)
			{
				struct rlimit lim = { 100, 100 };
				int st = 0;
				fs = argv[1];
				old();
				if (BurnStateSave((char *)fs, 0) || !starts("FB1 new-nvram")) return 1;
				old(); nEmbed = -1;
				if (!BurnStateSave((char *)fs, 0) || !starts("old")) return 2;
				nEmbed = 0;
				if (fork() == 0) {	// killed by SIGXFSZ mid-write
					setrlimit(RLIMIT_FSIZE, &lim);
					BurnStateSave((char *)fs, 0);
					_exit(0);
				}
				wait(&st);
				FILE *f = fopen(fs, "r");
				char b[8] = "";
				if (!WIFSIGNALED(st) || !f || !fgets(b, 8, f) || strcmp(b, "old")) return 3;
				fclose(f);
				signal(SIGXFSZ, SIG_IGN);	// a full card: the write fails
				setrlimit(RLIMIT_FSIZE, &lim);
				if (!BurnStateSave((char *)fs, 0) || !starts("old")) return 4;
				return 0;
			}
		EOF
	} > "$WORK/fs.cpp"
	g++ -w -o "$WORK/fs" "$WORK/fs.cpp" && "$WORK/fs" "$WORK/game.fs" ||
		{ echo "FAIL: BurnStateSave() loses the old .fs (case $?)"; return 1; }
	echo "ok: the old .fs survives a failed, a full-card and a cut-off write"
}
if [ -n "$NG_TGZ" ]; then
	neo_test || rc=1
else
	x7_skip "the arcade cores' archives are not here (the Neo Geo core's)"
fi

echo "== the generator on the pinned cores =="
if python3 -B "$GEN" --check "$SRC/arcade_db.h" 2> "$WORK/gen.log"; then
	cat "$WORK/gen.log"
elif grep -q "no .*tar.gz in" "$WORK/gen.log"; then
	x7_skip "the arcade cores' archives are not here (set X7_DL_DIR," \
		"or: tools/arcade/mkarcade.py --fetch-only --dl DIR)"
else
	cat "$WORK/gen.log"
	echo "FAIL: the generator"
	rc=1
fi
exit $rc

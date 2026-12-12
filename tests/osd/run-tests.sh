#!/bin/bash
# The emulators' X7_OSD command and pill (RetroArch 0003/0004, PCSX4All
# 0006/0007): the full patch series of both packages is applied, strictly
# (no fuzz, as a release build must apply them), to fresh extracts of the
# pinned source archives; then the parser and the pill's helpers are taken
# out of the patched files and checked on the PC (test_osd.c).
#
# The archives are the ones Buildroot downloads (versions from the .mk
# files). They are looked for in $X7_DL_DIR, $BR2_DL_DIR and ~/.buildroot-dl,
# in Buildroot's <dir>/<package>/<file> layout or flat.
#   run-tests.sh           run (exit 1 when anything fails)
#   run-tests.sh --check   exit 0 when the archives are there (tests/run.sh
#                          skips the suite otherwise)
set -u
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
PKG=$REPO/br2-external/package

mkvar() {	# mkvar <file.mk> <VARIABLE>
	sed -n "s/^$2[[:space:]]*=[[:space:]]*//p" "$1" | head -n 1
}
RA_VER=$(mkvar "$PKG/retroarch/retroarch.mk" RETROARCH_VERSION)
PC_VER=$(mkvar "$PKG/pcsx4all/pcsx4all.mk" PCSX4ALL_VERSION)
CH_VER=$(mkvar "$PKG/pcsx4all/pcsx4all.mk" PCSX4ALL_LIBCHDR_VERSION)

find_dl() {	# find_dl <package> <file>
	local d

	for d in ${X7_DL_DIR:-} ${BR2_DL_DIR:-} "$HOME/.buildroot-dl"; do
		[ -n "$d" ] || continue
		[ -f "$d/$1/$2" ] && { echo "$d/$1/$2"; return 0; }
		[ -f "$d/$2" ] && { echo "$d/$2"; return 0; }
	done
	return 1
}
RA_TGZ=$(find_dl retroarch "retroarch-$RA_VER.tar.gz")
PC_TGZ=$(find_dl pcsx4all "pcsx4all-$PC_VER.tar.gz")
CH_TGZ=$(find_dl pcsx4all "libchdr-$CH_VER.tar.gz")
if [ "${1:-}" = --check ]; then
	[ -n "$RA_TGZ" ] && [ -n "$PC_TGZ" ] && [ -n "$CH_TGZ" ]
	exit
fi
if [ -z "$RA_TGZ" ] || [ -z "$PC_TGZ" ] || [ -z "$CH_TGZ" ]; then
	echo "SKIP: the pinned source archives are not here (set X7_DL_DIR," \
		"or: tests/osd/fetch-archives.sh DIR)"
	exit 0
fi

. "$REPO/tests/lib/common.sh"
x7_work_init
WORK=$X7TEST_WORK/osd
rm -rf "$WORK"
mkdir -p "$WORK"
rc=0

# fresh extract + the whole series, in order, strictly
series() {	# series <package> <dest>
	local p

	for p in "$PKG/$1"/0*.patch; do
		if ! patch -d "$2" -g0 -p1 -E --no-backup-if-mismatch -t -N --fuzz=0 \
			-s < "$p"; then
			echo "FAIL: $(basename "$p") does not apply cleanly to $1"
			return 1
		fi
	done
	echo "ok: $1's patches apply cleanly ($(ls "$PKG/$1"/0*.patch | wc -l))"
}
echo "== the patch series on the pinned sources =="
mkdir -p "$WORK/ra" "$WORK/pc/src/libchdr"
tar xzf "$RA_TGZ" -C "$WORK/ra" --strip-components=1 || rc=1
tar xzf "$PC_TGZ" -C "$WORK/pc" --strip-components=1 || rc=1
tar xzf "$CH_TGZ" -C "$WORK/pc/src/libchdr" --strip-components=1 || rc=1
series retroarch "$WORK/ra" || rc=1
series pcsx4all "$WORK/pc" || rc=1
[ "$rc" = 0 ] || exit 1

# a whole function, from its definition line to the first "}" alone on a
# line after it
fn() {	# fn <file> <name>
	awk -v n="$2" '
		!on && $0 ~ "^(static )?[a-z0-9_ ]+[ *]" n "\\(" { on = 1 }
		on { print }
		on && /^}/ { exit }' "$1"
}

# The commands (X7_OSD among them) are read on every input poll, whatever
# the buttons held: the read comes before any return of the function.
# RetroArch's input_driver_poll() returns early while its hotkey enable
# button (FN) is held; a read after that return made the FN+VOL brightness
# pill wait for FN to be let go.
read_first() {	# read_first <file> <function> <the read, literally>
	fn "$1" "$2" | awk -v s="$3" '
		{ sub(/\/\/.*/, ""); sub(/\/\*.*/, "") }
		/^[ \t]*\*/ { next }
		!seen && index($0, s) { seen = NR }
		!ret && /(^|[^A-Za-z0-9_])return([^A-Za-z0-9_]|$)/ { ret = NR }
		END { exit !(seen && (!ret || seen < ret)) }'
}
echo "== the commands are read whatever the buttons held =="
if read_first "$WORK/ra/input/input_driver.c" input_driver_poll \
	'input_st->command[i]->poll('; then
	echo "ok: RetroArch reads its commands before input_driver_poll() can return (FN held)"
else
	echo "FAIL: RetroArch's input_driver_poll() can return before it reads the commands (FN held: no pill until FN is let go)"
	rc=1
fi
if read_first "$WORK/pc/src/port/r36sx/port.c" pad_update \
	'x7_cmd_poll(&cmd_ops)'; then
	echo "ok: PCSX4All reads its commands before pad_update() can return"
else
	echo "FAIL: PCSX4All's pad_update() can return before it reads the commands"
	rc=1
fi

# A core is dlopen()ed into the global symbol scope RetroArch heads, so a core
# calling one of its OWN functions that RetroArch also defines (and, on the
# console's linker, exports) would run RetroArch's instead: ClassiCube's
# File_Close(cc_file) became 7-zip's File_Close(CSzFile *) and the port
# crashed in retro_load_game. Patch 0006 links RetroArch with a version
# script that makes everything local. Same mechanism, on this machine:
# a core and an executable that define the same name; with -rdynamic the
# executable's wins (the bug), with the patched tree's map it does not.
echo "== RetroArch exports no symbols (a core's own functions stay its own) =="
if grep -q -- '--version-script=x7-noexport.map' "$WORK/ra/Makefile.r36sx" &&
   [ -f "$WORK/ra/x7-noexport.map" ] && grep -q 'local:' "$WORK/ra/x7-noexport.map"; then
	echo "ok: Makefile.r36sx links with x7-noexport.map"
else
	echo "FAIL: Makefile.r36sx does not link RetroArch with its version script"
	rc=1
fi
mkdir -p "$WORK/exp"
cat > "$WORK/exp/core.c" <<'EOF'
int File_Close(void) { return 1; }		/* the core's own */
int core_close(void) { return File_Close(); }	/* what retro_load_game would call */
EOF
cat > "$WORK/exp/exe.c" <<'EOF'
#include <dlfcn.h>
#include <stdio.h>
int File_Close(void) { return 2; }		/* RetroArch's 7-zip one */
int main(int argc, char **argv)
{
	void *h = dlopen(argv[1], RTLD_NOW);
	int (*f)(void) = h ? (int (*)(void))dlsym(h, "core_close") : 0;

	(void)argc;
	if (!f)
		return 3;
	printf("%d\n", f());
	return File_Close() == 2 ? 0 : 4;
}
EOF
if gcc -shared -fPIC -o "$WORK/exp/core.so" "$WORK/exp/core.c" &&
   gcc -rdynamic -o "$WORK/exp/exe-open" "$WORK/exp/exe.c" -ldl &&
   gcc -rdynamic -Wl,--version-script="$WORK/ra/x7-noexport.map" -o "$WORK/exp/exe-hidden" "$WORK/exp/exe.c" -ldl; then
	open=$("$WORK/exp/exe-open" "$WORK/exp/core.so")
	hidden=$("$WORK/exp/exe-hidden" "$WORK/exp/core.so")
	if [ "$open" = 2 ]; then
		echo "ok: (the bug, shown) an exporting executable's File_Close wins over the core's own"
	else
		echo "FAIL: the test cannot show the interposition without the map ($open)"
		rc=1
	fi
	if [ "$hidden" = 1 ]; then
		echo "ok: with x7-noexport.map the core calls its own File_Close"
	else
		echo "FAIL: with x7-noexport.map the core still calls the executable's File_Close ($hidden)"
		rc=1
	fi
else
	echo "FAIL: the interposition test programs do not build"
	rc=1
fi

RA_CMD=$WORK/ra/command.c
RA_FB=$WORK/ra/gfx/drivers/x7fb_gfx.c
PC_CMD=$WORK/pc/src/port/r36sx/x7_cmd.c
PC_HW=$WORK/pc/src/port/r36sx/x7_hw.c
{
	echo "/* taken from the patched RetroArch */"
	grep -E '^#define X7FB_(PILL|BATT|MAX)_' "$RA_FB"
	# the colours drawn (the accent, else the constants)
	grep -E '^static uint16_t x7fb_osd_(fill|track|text) ' "$RA_FB"
	for f in x7fb_pill_px x7fb_pill_battery x7fb_pill_hold_us \
		 x7fb_pill_fade_us x7fb_pill_fill_top x7fb_pill_fill_colour \
		 x7fb_pill_rect x7fb_osd_hex x7fb_osd_rgb565 x7fb_osd_env \
		 x7fb_osd_accent; do
		fn "$RA_FB" "$f"
	done
	fn "$RA_CMD" command_x7_osd_parse
	# SAVE_STATE_SLOT / LOAD_STATE_SLOT (the Time's-up state is slot 10)
	grep -E '^static (int|bool) +x7_state_(slot|save) ' "$RA_CMD"
	fn "$RA_CMD" command_parse_uint
	fn "$RA_CMD" command_state_slot
} > "$WORK/ra_osd.h"
{
	echo "/* taken from the patched PCSX4All */"
	grep -E '^#define X7_FB_[WH] ' "$WORK/pc/src/port/r36sx/x7_hw.h"
	grep -E '^#define OSD_' "$PC_HW"
	sed -n '/^struct x7_cmd_ops {/,/^};/p' "$WORK/pc/src/port/r36sx/x7_cmd.h"
	fn "$PC_CMD" skip_blank
	fn "$PC_CMD" x7_osd_parse
	# the command lines themselves (slots 0..99 since 0008)
	for f in parse_one parse_two match_cmd run_line; do
		fn "$PC_CMD" "$f"
	done
	for f in x7_osd_px x7_osd_battery x7_osd_hold_ms x7_osd_fade_ms \
		 x7_osd_fill_top x7_osd_fill_colour x7_osd_colour x7_osd_rect \
		 x7_osd_hex x7_osd_env; do
		fn "$PC_HW" "$f"
	done
} > "$WORK/pc_osd.h"
for f in command_x7_osd_parse x7fb_pill_fill_colour x7fb_pill_rect \
	 'static uint16_t x7fb_osd_fill ' x7fb_osd_hex x7fb_osd_accent \
	 'static int x7_state_slot' command_state_slot; do
	grep -q "$f" "$WORK/ra_osd.h" || { echo "FAIL: $f not found in RetroArch"; rc=1; }
done
for f in x7_osd_parse x7_osd_fill_colour skip_blank x7_osd_rect \
	 x7_osd_hex x7_osd_env 'struct x7_cmd_ops {' run_line; do
	grep -q "$f" "$WORK/pc_osd.h" || { echo "FAIL: $f not found in PCSX4All"; rc=1; }
done

echo "== the parser and the pill =="
if gcc -std=gnu11 -Wall -Wextra -Wno-unused-function -O1 -I"$WORK" \
	-o "$WORK/test_osd" "$HERE/test_osd.c"; then
	"$WORK/test_osd" || rc=1
else
	echo "FAIL: test_osd does not build"
	rc=1
fi
exit $rc

#!/bin/bash
# The emulators' X7_OSD command and pill (RetroArch 0003/0004, PCSX4All
# 0006/0007), the atomic SRAM writer (RetroArch 0008) and the state= gate
# (RetroArch 0002): the full patch series of both packages is applied, strictly
# (no fuzz, as a release build must apply them), to fresh extracts of the
# pinned source archives; then the parser and the pill's helpers are taken
# out of the patched files and checked on the PC (test_osd.c), and the SRAM
# writer is run against a stubbed file layer (test_sram.c).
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

RA_SAVE=$WORK/ra/save.c

# a whole function, from its definition line to the first "}" alone on a
# line after it
fn() {	# fn <file> <name>
	awk -v n="$2" '
		!on && $0 ~ "^(static )?[a-z0-9_ ]+[ *]" n "\\(" { on = 1 }
		on { print }
		on && /^}/ { exit }' "$1"
}

# every pattern, in the order given, found in the function with the comments
# stripped: an order the compiler cannot check and a diff can lose
order_ok() {	# order_ok <file> <function> <pattern>...
	local file=$1 func=$2 pats
	shift 2
	pats=$(printf '%s|' "$@")
	fn "$file" "$func" | awk -v pats="${pats%|}" '
		BEGIN { n = split(pats, P, "|"); c = 0 }
		{ sub(/\/\/.*/, ""); sub(/\/\*.*/, "") }
		/^[ \t]*\*/ { next }
		{
			for (i = c + 1; i <= n; i++)
				if (index($0, P[i]) > 0) { c = i; break }
		}
		END { exit !(c == n) }'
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

# 0008: both SRAM write paths (the 30 s autosave thread and the content
# close) go through one atomic writer: the data beside the file, checked
# close, fsync, rename over it, the folder synced, the temporary file
# removed when anything failed - and nothing at all without SRAM to write.
echo "== the in-game saves (SRAM) are written atomically =="
if fn "$RA_SAVE" content_write_ram_file | grep -q 'content_write_ram_file'; then
	if order_ok "$RA_SAVE" content_write_ram_file \
		'"%s.tmp"' \
		'filestream_close(file) != 0' \
		'fsync(fd)' \
		'filestream_rename(tmp_path, path)' \
		'O_DIRECTORY' \
		'filestream_delete(tmp_path)'; then
		echo "ok: content_write_ram_file: tmp write, checked close, fsync, rename, folder sync, temp removed on failure"
	else
		echo "FAIL: content_write_ram_file does not do the steps in order (tmp, close check, fsync, rename, folder sync, temp removed)"
		rc=1
	fi
	if grep -q 'content_write_ram_file' "$RA_SAVE" &&
	   fn "$RA_SAVE" content_save_ram_file | grep -q 'content_write_ram_file' &&
	   fn "$RA_SAVE" autosave_thread | grep -q 'content_write_ram_file'; then
		echo "ok: the autosave thread and content_save_ram_file both write SRAM through it"
	else
		echo "FAIL: a SRAM write path still writes its file in place"
		rc=1
	fi
else
	echo "FAIL: save.c has no content_write_ram_file (is 0008 applied?)"
	rc=1
fi

echo "== the atomic SRAM writer runs (old save survives every failure) =="
# the writer, taken from the patched save.c, driven against a stubbed
# libretro-common file layer (open/fsync/close/fstat are the libc's own)
mkdir -p "$WORK/sram"
fn "$RA_SAVE" content_write_ram_file > "$WORK/sram/sram_writer.h"
if grep -q '^static bool content_write_ram_file' "$WORK/sram/sram_writer.h"; then
	if gcc -std=gnu11 -Wall -Wextra -O1 -DHAVE_ZLIB -I"$WORK/sram" \
		-o "$WORK/sram/test_sram" "$HERE/test_sram.c"; then
		"$WORK/sram/test_sram" "$WORK/sram" || rc=1
	else
		echo "FAIL: test_sram does not build"
		rc=1
	fi
else
	echo "FAIL: content_write_ram_file not extracted"
	rc=1
fi

RA_CMD=$WORK/ra/command.c

# 0002: the info file's state= line is written only when the core can
# serialize (the same test command_x7_run_state applies before it saves or
# loads); without the line the menu shows its state page as "Not available
# yet" instead of offering saves that could not work.
echo "== the state= line is only for cores that can serialize =="
if order_ok "$RA_CMD" command_x7_write_info \
	'core_info_current_supports_savestate()' \
	'core_serialize_size() > 0' \
	'runloop_get_savestate_path(state' \
	'fputs("state="'; then
	echo "ok: command_x7_write_info gates the state= line on the savestate support and the serialize size"
else
	echo "FAIL: command_x7_write_info writes state= without checking that the core can serialize"
	rc=1
fi
if order_ok "$RA_CMD" command_x7_run_state \
	'core_info_current_supports_savestate()' \
	'core_serialize_size() > 0'; then
	echo "ok: command_x7_run_state applies the same test before it saves or loads"
else
	echo "FAIL: command_x7_run_state lost its savestate checks"
	rc=1
fi

# 0005's deferred save/load queue must not be lost on quit: quit_now()
# drains it before exit, and the flush's write loop stops on a zero write
# instead of spinning forever in a signal handler. The two off_t printf
# formats (0009) print the right word on a 32-bit MIPS, and libchdr's
# zlib_codec_init() no longer frees an interior pointer.
echo "== the quit path drains the deferred queue =="
if order_ok "$WORK/pc/src/port/r36sx/port.c" quit_now \
	'x7_cmd_drain_states()' \
	'exit(0)'; then
	echo "ok: quit_now() drains the deferred save/load queue before exit"
else
	echo "FAIL: quit_now() leaves a state request held back for a memory card write behind"
	rc=1
fi
if fn "$WORK/pc/src/sio.c" sioEmergencyFlushMcds | grep -q 'n == 0'; then
	echo "ok: sioEmergencyFlushMcds() stops on a zero write"
else
	echo "FAIL: sioEmergencyFlushMcds() spins forever if write() returns 0"
	rc=1
fi
if grep -q 'read error for block %d at %llx' "$WORK/pc/src/cdriso.c" &&
   grep -q '(long long)start_byte' "$WORK/pc/src/cdriso.c" &&
   grep -q 'File size: %llu' "$WORK/pc/src/sio.c" &&
   grep -q '(unsigned long long)stat_buf.st_size' "$WORK/pc/src/sio.c"; then
	echo "ok: the off_t error prints use %llx/%llu with a long long cast"
else
	echo "FAIL: an off_t is still printed with %lx/%lu (wrong value on 32-bit MIPS)"
	rc=1
fi
if awk -v n="zlib_codec_init" '
	# the definition, not the prototype at the top of the file
	!on && $0 ~ "^(static )?[A-Za-z0-9_ ]+[ *]" n "\\(" && $0 !~ /;[ \t]*$/ { on = 1 }
	on { sub(/\/\/.*/, ""); sub(/\/\*.*/, "") }
	/^[ \t]*\*/ { next }
	on && /free\(/ { found = 1 }
	on && /^}/ { exit }
	END { exit !found }' \
	"$WORK/pc/src/libchdr/src/libchdr_chd.c"; then
	echo "FAIL: zlib_codec_init() still calls free() on its embedded codec"
	rc=1
else
	echo "ok: zlib_codec_init() leaves the freeing to the owner of the struct"
fi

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
# the deferred save/load queue (0005): drained on quit
{
	echo "/* taken from the patched PCSX4All: the deferred save/load queue */"
	sed -n '/^struct x7_cmd_state_ops {/,/^};/p' "$WORK/pc/src/port/r36sx/x7_cmd.h"
	sed -n '/^#define STATE_BUSY_GRACE_FRAMES/,/^#define STATE_QUEUE_MAX/p' "$PC_CMD"
	sed -n '/^struct state_req {/,/^static int state_qn;/p' "$PC_CMD"
	sed -n '/^static const struct x7_cmd_state_ops \*drain_ops;/p' "$PC_CMD"
	for f in state_drop_first x7_cmd_queue_state x7_cmd_poll_states \
		 x7_cmd_drain_states x7_cmd_reset_states; do
		fn "$PC_CMD" "$f"
	done
} > "$WORK/pc_state.h"
for f in command_x7_osd_parse x7fb_pill_fill_colour x7fb_pill_rect \
	 'static uint16_t x7fb_osd_fill ' x7fb_osd_hex x7fb_osd_accent \
	 'static int x7_state_slot' command_state_slot; do
	grep -q "$f" "$WORK/ra_osd.h" || { echo "FAIL: $f not found in RetroArch"; rc=1; }
done
for f in x7_osd_parse x7_osd_fill_colour skip_blank x7_osd_rect \
	 x7_osd_hex x7_osd_env 'struct x7_cmd_ops {' run_line; do
	grep -q "$f" "$WORK/pc_osd.h" || { echo "FAIL: $f not found in PCSX4All"; rc=1; }
done
for f in x7_cmd_state_ops x7_cmd_queue_state x7_cmd_poll_states \
	 x7_cmd_drain_states state_qn; do
	grep -q "$f" "$WORK/pc_state.h" || { echo "FAIL: $f not found in PCSX4All"; rc=1; }
done

echo "== the parser and the pill =="
if gcc -std=gnu11 -Wall -Wextra -Wno-unused-function -O1 -I"$WORK" \
	-o "$WORK/test_osd" "$HERE/test_osd.c"; then
	"$WORK/test_osd" || rc=1
else
	echo "FAIL: test_osd does not build"
	rc=1
fi

# the whole command channel file, on its own: it is the only place the
# queue, the line assembler and the status-file writers live together
echo "== x7_cmd.c compiles alone =="
if gcc -fsyntax-only -I"$WORK/pc/src/port/r36sx" "$PC_CMD"; then
	echo "ok: x7_cmd.c compiles"
else
	echo "FAIL: x7_cmd.c does not compile"
	rc=1
fi
exit $rc

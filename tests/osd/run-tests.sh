#!/bin/bash
# The emulators' X7_OSD command and pill (RetroArch 0003/0004, PCSX4All's
# fork), the atomic SRAM writer (RetroArch 0008) and the state= gate
# (RetroArch 0002): RetroArch's full patch series is applied, strictly
# (no fuzz, as a release build must apply it), to a fresh extract of its
# pinned source, and PCSX4All's fork is taken as it is; then the parser and
# the pill's helpers are taken out of the sources and checked on the PC
# (test_osd.c), the SRAM writer is run against a stubbed file layer
# (test_sram.c), and the command channel (x7_cmd.c, x7_atomic.c) plus the
# emergency card flush are run for real (test_x7cmd.c, test_mcd.c).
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
if [ "${1:-}" = --check ]; then
	[ -n "$RA_TGZ" ] && [ -n "$PC_TGZ" ]
	exit
fi
if [ -z "$RA_TGZ" ] || [ -z "$PC_TGZ" ]; then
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
# GNU patch repairs a wrong hunk count when applying, so an apply alone (or a
# grep of the extracted functions) cannot catch one. Check the headers here.
echo "== patch hunk counts =="
if bad=$(awk '
function chk() {
	if (have && (ctx + del != obody || ctx + add != nbody))
		printf "%s: hunk says old=%d new=%d, body has old=%d new=%d\n", \
			FILENAME, obody, nbody, ctx + del, ctx + add
	have = 0
}
FNR == 1 { chk(); next }
/^@@ -/ {
	chk()
	s = $0
	sub(/^@@ -/, "", s)
	split(s, b, " ")
	split(b[1], o, ","); obody = (2 in o) ? o[2] : 1
	split(b[2], nw, ","); nbody = (2 in nw) ? nw[2] : 1
	add = 0; del = 0; ctx = 0; have = 1
	next
}
!have { next }
/^\\/ { next }
/^(diff --git|Index:|--- |\+\+\+ |-- )/ { chk(); next }
/^\+/ { add++; next }
/^-/ { del++; next }
/^ / { ctx++; next }
END { chk() }
' "$PKG"/retroarch/0*.patch 2>&1); then
	[ -z "$bad" ] || { echo "FAIL: bad hunk headers:"; echo "$bad"; rc=1; }
else
	echo "FAIL: hunk-count check"; echo "$bad"; rc=1
fi
[ -z "$bad" ] && echo "ok: every patch hunk header matches its body"

echo "== the patch series on the pinned sources =="
mkdir -p "$WORK/ra" "$WORK/pc"
tar xzf "$RA_TGZ" -C "$WORK/ra" --strip-components=1 || rc=1
tar xzf "$PC_TGZ" -C "$WORK/pc" --strip-components=1 || rc=1
series retroarch "$WORK/ra" || rc=1
[ "$rc" = 0 ] || exit 1

RA_SAVE=$WORK/ra/save.c

# a whole function, from its definition line to the first "}" alone on a
# line after it
fn() {	# fn <file> <name>
	awk -v n="$2" '
		!on && $0 ~ "^(static )?[A-Za-z0-9_ ]+[ *]" n "\\(" { on = 1 }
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
		{ while (c < n && index($0, P[c + 1]) > 0) c++ }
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
# Exit Game: the in-game menu writes the switched cheats into the channel of
# a stopped RetroArch and ends it with the same press
if order_ok "$WORK/ra/runloop.c" runloop_iterate 'case RUNLOOP_STATE_QUIT:' \
	'input_driver_poll();' 'command_event(CMD_EVENT_QUIT, NULL);'; then
	echo "ok: RetroArch reads its commands once more before it quits"
else
	echo "FAIL: RetroArch quits without reading its last commands (a cheat switched before Exit Game is lost)"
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
# The steps themselves are x7_atomic.h's, which the save states (0007) and
# the menu's two files (0002) share; they are in one place, and test_sram
# and test_state run them.
echo "== the in-game saves (SRAM) are written atomically =="
RA_ATOMIC=$WORK/ra/x7_atomic.h
if fn "$RA_ATOMIC" x7_atomic_commit | grep -q 'x7_atomic_commit'; then
	if order_ok "$RA_ATOMIC" x7_atomic_commit \
		'open(tmp, O_RDONLY)' \
		'st.st_size < min_size' \
		'fsync(fd)' \
		'rename(' \
		'O_DIRECTORY' \
		'remove(tmp)'; then
		echo "ok: x7_atomic_commit: size checked, fsync, rename, folder sync, temp removed on failure"
	else
		echo "FAIL: x7_atomic_commit does not do the steps in order (size, fsync, rename, folder sync, temp removed)"
		rc=1
	fi
else
	echo "FAIL: no x7_atomic_commit in x7_atomic.h (0002's one atomic replace)"
	rc=1
fi
if order_ok "$RA_SAVE" content_write_ram_file \
	'x7_atomic_tmp_path(tmp_path' \
	'filestream_close(file) != 0' \
	'x7_atomic_commit(tmp_path, path'; then
	echo "ok: content_write_ram_file: its temp file, the checked close, then x7_atomic_commit"
else
	echo "FAIL: content_write_ram_file does not check the close before it commits the file"
	rc=1
fi
if fn "$RA_SAVE" content_save_ram_file | grep -q 'content_write_ram_file' &&
   fn "$RA_SAVE" autosave_thread | grep -q 'content_write_ram_file' &&
   fn "$RA_SAVE" content_save_ram_file | grep -q 'SRAM_TMP)' &&
   fn "$RA_SAVE" autosave_thread | grep -q 'SRAM_TMP_AUTOSAVE'; then
	echo "ok: the autosave thread and content_save_ram_file both write SRAM through it, each with its own temporary file"
else
	echo "FAIL: a SRAM write path still writes its file in place, or the two writers share one temporary file"
	rc=1
fi

echo "== the atomic SRAM writer runs (old save survives every failure) =="
# the writer, taken from the patched save.c, driven against a stubbed
# libretro-common file layer (x7_atomic.h's open/fsync/rename are the
# libc's own, and test_sram takes rename over to make it fail)
mkdir -p "$WORK/sram"
fn "$RA_SAVE" content_write_ram_file > "$WORK/sram/sram_writer.h"
grep -E '^#define SRAM_TMP' "$RA_SAVE" > "$WORK/sram/sram_tmp.h"
cp "$RA_ATOMIC" "$WORK/sram/x7_atomic.h"
if grep -q '^static bool content_write_ram_file' "$WORK/sram/sram_writer.h" &&
   [ -s "$WORK/sram/sram_tmp.h" ]; then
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

# 0011: a failed autosave is tried again and shown; 0010: SIGTERM and
# SIGINT quit through the normal path, however often they come
echo "== a failed SRAM autosave is tried again and shown =="
{
	sed -n '/^struct autosave$/,/^};/p' "$RA_SAVE"
	grep -E '^#define SRAM_WARN_USEC' "$RA_SAVE"
	fn "$RA_SAVE" autosave_warn
	fn "$RA_SAVE" autosave_thread
} > "$WORK/sram/autosave.h"
if gcc -std=gnu11 -Wall -Wextra -Wno-unused-function -O1 -I"$WORK/sram" \
	-o "$WORK/sram/test_autosave" "$HERE/test_autosave.c"; then
	"$WORK/sram/test_autosave" || rc=1
else
	echo "FAIL: test_autosave does not build"
	rc=1
fi

echo "== SIGTERM and SIGINT quit cleanly, however often =="
mkdir -p "$WORK/quit"
{
	fn "$WORK/ra/frontend/drivers/platform_unix.c" frontend_unix_sighandler
	fn "$WORK/ra/frontend/drivers/platform_unix.c" frontend_unix_quit_alarm
	fn "$WORK/ra/gfx/drivers/x7fb_gfx.c" x7fb_gfx_alive
} > "$WORK/quit/quit.h"
if gcc -std=gnu11 -Wall -Wextra -O1 -I"$WORK/quit" \
	-o "$WORK/quit/test_quit" "$HERE/test_quit.c"; then
	"$WORK/quit/test_quit" || { echo "FAIL: test_quit (exit $?)"; rc=1; }
else
	echo "FAIL: test_quit does not build"
	rc=1
fi
# without this call none of it runs: x7fb had none, and SIGTERM killed
if order_ok "$WORK/ra/gfx/drivers/x7fb_gfx.c" x7fb_gfx_init \
	'frontend_driver_install_signal_handler();' \
	'return vid;'; then
	echo "ok: x7fb_gfx_init installs the signal handlers"
else
	echo "FAIL: x7fb_gfx_init does not install the signal handlers: SIGTERM kills without saving"
	rc=1
fi
if order_ok "$WORK/ra/frontend/drivers/platform_unix.c" \
	frontend_unix_install_signal_handlers \
	'sa.sa_handler   = frontend_unix_quit_alarm;' 'sigaction(SIGALRM'; then
	echo "ok: the backstop's handler is installed with the others"
else
	echo "FAIL: SIGALRM has no handler: a standby during the shutdown kills it on wake"
	rc=1
fi

# 0012: retroarch.cfg, the core options and the overrides are all written by
# config_file_write(): beside the file, checked, renamed over it
echo "== the config files are written atomically =="
mkdir -p "$WORK/config"
cp "$WORK/ra/x7_atomic.h" "$WORK/config/"
fn "$WORK/ra/libretro-common/file/config_file.c" config_file_write \
	> "$WORK/config/config_write.h"
if gcc -std=gnu11 -Wall -Wextra -Wno-unused-parameter -O1 -I"$WORK/config" \
	-o "$WORK/config/test_config" "$HERE/test_config.c"; then
	"$WORK/config/test_config" "$WORK/config" || rc=1
else
	echo "FAIL: test_config does not build"
	rc=1
fi
if order_ok "$WORK/ra/retroarch.c" retroarch_main_quit \
	'command_event(CMD_EVENT_SAVE_FILES, NULL);' \
	'CMD_EVENT_MENU_SAVE_CURRENT_CONFIG'; then
	echo "ok: at exit the SRAM is written before the settings"
else
	echo "FAIL: at exit the settings are written before the SRAM"
	rc=1
fi
if [ -n "${X7_TEST_RETROARCH:-}" ]; then
	bash "$HERE/ra-host.sh" "$X7_TEST_RETROARCH" \
		"$WORK/ra/libretro-common/include" "$WORK/ra-host" || rc=1
else
	echo "SKIP: SIGTERM and autosave on a real RetroArch (no X7_TEST_RETROARCH:" \
		"a host build of the patched tree)"
fi

echo "== the state save's commit runs (old state survives every failure) =="
# 0007's commit, run against the same real file system: a short or empty
# temporary state, a failing rename, and a close that failed (the RZIP
# footer is written only there) all leave the old state as it was
mkdir -p "$WORK/state"
cp "$RA_ATOMIC" "$WORK/state/x7_atomic.h"
{
	fn "$WORK/ra/tasks/task_save.c" task_save_state_commit
	fn "$WORK/ra/tasks/task_save.c" task_save_state_finish
} > "$WORK/state/state_commit.h"
if grep -q '^static bool task_save_state_commit' "$WORK/state/state_commit.h" &&
   grep -q '^static bool task_save_state_finish' "$WORK/state/state_commit.h"; then
	if gcc -std=gnu11 -Wall -Wextra -O1 -I"$WORK/state" \
		-o "$WORK/state/test_state" "$HERE/test_state.c"; then
		"$WORK/state/test_state" "$WORK/state" || rc=1
	else
		echo "FAIL: test_state does not build"
		rc=1
	fi
else
	echo "FAIL: task_save_state_commit/finish not extracted (0007)"
	rc=1
fi

# 0007: a temporary state file an earlier save (a power cut, a card pulled
# out) left behind is removed before this save opens its own
if order_ok "$WORK/ra/tasks/task_save.c" task_save_handler \
	'x7_atomic_tmp_path(state->tmp_path' \
	'filestream_delete(state->tmp_path)' \
	'intfstream_open_rzip_file('; then
	echo "ok: task_save_handler removes a leftover <state>.tmp before it opens one"
else
	echo "FAIL: a <state>.tmp left by a power cut is opened again as if it were this save's"
	rc=1
fi

RA_CMD=$WORK/ra/command.c

# 0015: the cheat file is found in the game's system folder too (the core's
# first, with the collection's endings in a fixed order), a name with dots
# keeps them, cheat codes go to the core whole, a BOM is skipped, and the
# file is saved back only when a cheat changed
echo "== cheats: two places with endings, whole codes, names with dots, BOM, save on change =="
mkdir -p "$WORK/cheats"
{
	echo "/* taken from the patched RetroArch */"
	awk '/^static const char \*const x7_cheat_endings\[\]/ { p = 1 }
		p { print }
		p && /^};/ { exit }' "$WORK/ra/cheat_manager.c"
	fn "$WORK/ra/cheat_manager.c" x7_cheat_system_folder
	fn "$WORK/ra/cheat_manager.c" x7_cheat_file_exists
	fn "$WORK/ra/cheat_manager.c" x7_cheat_candidate
	fn "$WORK/ra/cheat_manager.c" x7_cheat_find
	fn "$WORK/ra/cheat_manager.c" x7_cheat_used
	fn "$WORK/ra/cheat_manager.c" cheat_manager_get_game_specific_path
	fn "$WORK/ra/cheat_manager.c" cheat_manager_mark_modified
	fn "$WORK/ra/cheat_manager.c" cheat_manager_load_game_specific_cheats
	fn "$WORK/ra/cheat_manager.c" cheat_manager_save_game_specific_cheats
	fn "$WORK/ra/cheat_manager.c" cheat_manager_apply_cheats
	fn "$WORK/ra/runloop.c" runloop_path_set_names
	fn "$WORK/ra/libretro-common/file/config_file.c" x7_config_strip_bom
} > "$WORK/cheats/cheats_test.h"
for f in x7_cheat_endings x7_cheat_system_folder x7_cheat_file_exists \
	 x7_cheat_candidate x7_cheat_find x7_cheat_used \
	 cheat_manager_get_game_specific_path cheat_manager_mark_modified \
	 cheat_manager_load_game_specific_cheats \
	 cheat_manager_save_game_specific_cheats cheat_manager_apply_cheats \
	 runloop_path_set_names x7_config_strip_bom; do
	grep -q "$f" "$WORK/cheats/cheats_test.h" ||
		{ echo "FAIL: $f not found in RetroArch"; rc=1; }
done
if gcc -std=gnu11 -Wall -Wextra -Wno-unused-function -Wno-unused-variable \
	-Wno-unused-parameter -O1 -I"$WORK/cheats" \
	-o "$WORK/cheats/test_cheats" "$HERE/test_cheats.c"; then
	"$WORK/cheats/test_cheats" || rc=1
else
	echo "FAIL: test_cheats does not build"
	rc=1
fi
for f in cheat_manager_toggle cheat_manager_toggle_index \
	 cheat_manager_set_code cheat_manager_add_new_code; do
	fn "$WORK/ra/cheat_manager.c" "$f" | grep -q 'cheat_manager_modified' ||
		{ echo "FAIL: $f does not mark the cheat list changed (the file would not be written back)"; rc=1; }
done
fn "$RA_CMD" command_cheat_set | grep -q 'cheat_manager_mark_modified' ||
	{ echo "FAIL: CHEAT_SET does not mark the cheat list changed"; rc=1; }
for f in config_file_load_internal config_file_from_string_internal; do
	fn "$WORK/ra/libretro-common/file/config_file.c" "$f" |
		grep -q 'x7_config_strip_bom' ||
		{ echo "FAIL: $f does not skip a UTF-8 BOM"; rc=1; }
done

# PCSX4All's cheat file loader (X7 Game's fork): a BOM from
# Windows Notepad keeps its first cheat, CRLF and blanks are read, bad
# lines are skipped, an unreadable file leaves no cheats
mkdir -p "$WORK/pccheat"
cp "$WORK/pc/src/cheat.c" "$WORK/pc/src/cheat.h" "$WORK/pccheat/"
if gcc -std=gnu11 -Wall -Wextra -Wno-unused-function -Wno-unused-parameter \
	-O1 -I"$WORK/pccheat" -I"$HERE/pcstub" \
	-o "$WORK/pccheat/test_pccheat" "$HERE/test_pccheat.c" \
	"$WORK/pccheat/cheat.c"; then
	"$WORK/pccheat/test_pccheat" || rc=1
else
	echo "FAIL: test_pccheat does not build"
	rc=1
fi

# 0002: the info file's state= line is written only when the core can
# serialize (the same test command_x7_run_state applies before it saves or
# loads); without the line the menu shows its state page as "Not available
# yet" instead of offering saves that could not work.
echo "== the state= line is only for cores that can serialize =="
if order_ok "$RA_CMD" command_x7_info_text \
	'core_info_current_supports_savestate()' \
	'core_serialize_size() > 0' \
	'"state="' \
	'command_x7_state_pattern(' &&
   fn "$RA_CMD" command_x7_write_info | grep -q 'command_x7_info_text('; then
	echo "ok: the state= line is gated on the savestate support and the serialize size"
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

# 0002: the menu's two files are written again as RetroArch's own menu
# closes: Load Content there leaves them naming the game before it, and the
# menu's Save page would call a slot empty and overwrite the new game's
# state without asking. Close Content removes them (command_x7_reset).
echo "== the menu's files follow the content =="
if order_ok "$RA_CMD" command_x7_frame_files \
	'menu_was_alive && !menu_alive' \
	'command_x7_write_info()'; then
	echo "ok: command_x7_frame writes x7-emu.info again when RetroArch's menu closes"
else
	echo "FAIL: nothing rewrites x7-emu.info after Load Content in RetroArch's menu"
	rc=1
fi
if awk '
	/^      case CMD_EVENT_UNLOAD_CORE:/ { on = 1 }
	on && /command_x7_reset\(\)/ { found = 1 }
	on && /^         break;/ { exit }
	END { exit !found }' "$WORK/ra/retroarch.c"; then
	echo "ok: Close Content resets the menu's files (command_x7_reset)"
else
	echo "FAIL: Close Content leaves x7-emu.info naming the content that is gone"
	rc=1
fi
# and the menu can stay up while the content changes (Load Content, then
# FN): the names it writes are compared every frame
if fn "$RA_CMD" command_x7_frame_files | grep -q 'command_x7_info_stale()'; then
	echo "ok: a content loaded while the menu stays up is noticed (command_x7_info_stale)"
else
	echo "FAIL: Load Content with the menu still up leaves x7-emu.info naming the old game"
	rc=1
fi
# a save's result reaches the menu as one last= line, kept for its next open.
# The verdict is not content_save_state()'s queue check: command_x7_run_state
# only records the slot (and fails at once when the request is refused
# before the queue), and task_save_handler_finished reports the task's
# verdict after its atomic commit or the commit's failure. That is on the
# task's thread, where the core can be in the middle of a frame: the verdict
# is only noted there, and written between two frames.
if fn "$RA_CMD" command_x7_info_text | grep -q '"last=save %d %s' &&
   order_ok "$RA_CMD" command_x7_run_state \
	'x7_last_save_slot = slot' \
	'x7_save_pending   = true' \
	'if (!ret)' \
	'command_x7_save_result(false)' &&
   ! fn "$RA_CMD" command_x7_run_state | grep -q 'x7_last_save_ok\|command_x7_write_last' &&
   sed -n '/^void command_x7_save_result(bool ok)$/,/^}/p' "$RA_CMD" |
	grep -q 'x7_save_verdict = ok ? 1 : 2;' &&
   ! sed -n '/^void command_x7_save_result(bool ok)$/,/^}/p' "$RA_CMD" |
	grep -q 'write_last\|serialize\|info_text' &&
   order_ok "$RA_CMD" command_x7_frame_save \
	'x7_last_save_ok = verdict == 1' \
	'command_x7_write_last()' &&
   order_ok "$RA_CMD" command_x7_frame \
	'command_x7_frame_save()' \
	'command_x7_frame_state()' &&
   grep -q '^void command_x7_save_result(bool ok);$' "$WORK/ra/command.h" &&
   grep -q '^#include "../command.h"$' "$WORK/ra/tasks/task_save.c" &&
   order_ok "$WORK/ra/tasks/task_save.c" task_save_handler_finished \
	'task_save_state_finish(state, failed)' \
	'task_save_state_set_error(task, state->path)' \
	'command_x7_save_result(task_get_error(task) == NULL)'; then
	echo "ok: a save's result is written to x7-emu.info (last=save N ok|fail) after the save task commits or fails"
else
	echo "FAIL: a save's verdict is written before the save task finishes (last=save N ok|fail), or a failed commit is never reported"
	rc=1
fi
# both files go through the one atomic replace, fsync and all: rename()
# alone left an empty file behind when the card gave up after the close
if order_ok "$RA_CMD" command_x7_close \
	'fclose(file) != 0' \
	'x7_atomic_commit(tmp, path'; then
	echo "ok: command_x7_close commits through x7_atomic_commit (fsynced, then renamed)"
else
	echo "FAIL: command_x7_close renames its file without the fsync x7_atomic_commit does"
	rc=1
fi

# PCSX4All's deferred save/load queue must not be lost on quit: quit_now()
# drains it before exit, and the flush's write loop stops on a zero write
# instead of spinning forever in a signal handler. The two off_t printf
# formats print the right word on a 32-bit MIPS, and libchdr's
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
# a save/load queued behind a busy memory card before the menu opens
# is not thrown away by enter_menu(): state polls only run in pad_update(),
# not while the menu is paused, so it waits for the card and runs after the
# menu closes (and still has the busy grace and drop-with-log path).
if fn "$WORK/pc/src/port/r36sx/port.c" enter_menu | grep -q 'x7_cmd_reset_states'; then
	echo "FAIL: enter_menu() drops a save/load queued before the menu opened (x7_cmd_reset_states)"
	rc=1
else
	echo "ok: enter_menu() leaves a save/load queued before it in the deferred queue"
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
	# the state= pattern, from the name the state files are made from
	fn "$RA_CMD" command_x7_state_pattern
} > "$WORK/ra_osd.h"
# the driver's sysfs scale writer: the configured mode has to reach the GMA
# on every write, including when the line is unchanged (the FN menu restores
# a line it read, and the hardware powers up in its filter mode)
{
	fn "$RA_FB" x7fb_scale_write
} > "$WORK/ra_scale.h"
# the sharp-bilinear scaling: the GMA plan, the scale line it writes and
# the nearest prescale x7fb_blit puts into the framebuffer
{
	echo "/* taken from the patched RetroArch */"
	grep -E '^#define X7FB_(MAX_W|MAX_H) ' "$RA_FB"
	for f in x7fb_xrgb8888_to_rgb565 x7fb_read_ahead x7fb_two_to_rgb565 \
		 x7fb_put_row x7fb_put_row32 x7fb_clear_screen \
		 x7fb_hw_plan x7fb_scale_write x7fb_set_output x7fb_blit; do
		fn "$RA_FB" "$f"
	done
} > "$WORK/ra_sharp.h"
{
	echo "/* taken from PCSX4All's fork */"
	grep -E '^#define X7_FB_[WH] ' "$WORK/pc/src/port/r36sx/x7_hw.h"
	grep -E '^#define OSD_' "$PC_HW"
	sed -n '/^struct x7_cmd_ops {/,/^};/p' "$WORK/pc/src/port/r36sx/x7_cmd.h"
	# the channel's slot range (one constant)
	grep -E '^#define X7_STATE_SLOT_MAX ' "$WORK/pc/src/port/r36sx/x7_cmd.h"
	fn "$PC_CMD" skip_blank
	fn "$PC_CMD" x7_osd_parse
	# the command lines themselves (slots 0..99)
	for f in parse_one parse_two match_cmd run_line; do
		fn "$PC_CMD" "$f"
	done
	for f in x7_osd_px x7_osd_battery x7_osd_hold_ms x7_osd_fade_ms \
		 x7_osd_fill_top x7_osd_fill_colour x7_osd_colour x7_osd_rect \
		 x7_osd_hex x7_osd_env; do
		fn "$PC_HW" "$f"
	done
} > "$WORK/pc_osd.h"
# the deferred save/load queue: drained on quit
{
	echo "/* taken from PCSX4All's fork: the deferred save/load queue */"
	sed -n '/^struct x7_cmd_state_ops {/,/^};/p' "$WORK/pc/src/port/r36sx/x7_cmd.h"
	sed -n '/^#define STATE_BUSY_GRACE_FRAMES/,/^#define STATE_QUEUE_MAX/p' "$PC_CMD"
	sed -n '/^struct state_req {/,/^static int state_qn;/p' "$PC_CMD"
	sed -n '/^static const struct x7_cmd_state_ops \*drain_ops;/p' "$PC_CMD"
	sed -n '/^static int game_started;/p' "$PC_CMD"
	for f in state_drop_first x7_cmd_queue_state x7_cmd_poll_states \
		 x7_cmd_drain_states x7_cmd_game_started x7_cmd_drain_saves \
		 x7_cmd_reset_states; do
		fn "$PC_CMD" "$f"
	done
} > "$WORK/pc_state.h"
for f in command_x7_osd_parse x7fb_pill_fill_colour x7fb_pill_rect \
	 'static uint16_t x7fb_osd_fill ' x7fb_osd_hex x7fb_osd_accent \
	 'static int x7_state_slot' command_state_slot \
	 command_x7_state_pattern; do
	grep -q "$f" "$WORK/ra_osd.h" || { echo "FAIL: $f not found in RetroArch"; rc=1; }
done
for f in x7_osd_parse x7_osd_fill_colour skip_blank x7_osd_rect \
	 x7_osd_hex x7_osd_env 'struct x7_cmd_ops {' run_line \
	 'void (\*reset)(void)' 'match_cmd(line, "RESET")'; do
	grep -q "$f" "$WORK/pc_osd.h" || { echo "FAIL: $f not found in PCSX4All"; rc=1; }
done
# RESET is deferred: the command runs inside the recompiler and must only
# set a flag; psxReset() would clear recRAM under the executing block.
PCPORT=$WORK/pc/src/port/r36sx/port.c
PCSPU=$WORK/pc/src/spu/spu_pcsxrearmed/spu.c
RESET_FN=$(awk '/^static void cmd_reset\(/,/^}/' "$PCPORT")
for f in 'x7_reset_pending = 1' 'io_cycle_counter = 0'; do
	echo "$RESET_FN" | grep -qF "$f" ||
		{ echo "FAIL: cmd_reset does not $f"; rc=1; }
done
for f in sioSyncMcds x7_cmd_drain_saves psxReset; do
	echo "$RESET_FN" | grep -qF "$f();" &&
		{ echo "FAIL: cmd_reset still calls $f() inside Execute()"; rc=1; }
done
# the safe point is after Execute() has unwound, in that order
PERFORM=$(awk '/^static void x7_reset_perform\(/,/^}/' "$PCPORT")
prev=0
for f in sioSyncMcds x7_cmd_drain_saves psxReset; do
	line=$(echo "$PERFORM" | grep -nF "$f(" | head -1 | cut -d: -f1)
	if [ -n "$line" ] && [ "$line" -gt "$prev" ]; then
		prev=$line
	else
		echo "FAIL: x7_reset_perform missing or out of order at $f"; rc=1
	fi
done
grep -A5 'psxCpu->Execute();' "$PCPORT" | grep -q 'x7_reset_perform()' ||
	{ echo "FAIL: main() does not perform the deferred reset"; rc=1; }
# stop the old game's audio with the SPU's real clear, and restart the disc
# the way startup does (check the BIOS before psxReset)
for f in pl_pause CDR_stop SPU_clear_running pl_resume check_spec_bios \
	 LoadCdrom cheat_load CheckforCDROMid_applyhacks; do
	echo "$PERFORM" | grep -qF "$f(" ||
		{ echo "FAIL: x7_reset_perform does not call $f()"; rc=1; }
done
! echo "$PERFORM" | grep -qF 'SPU_async(' ||
	{ echo "FAIL: SPU_async() is not a voice clear"; rc=1; }
[ "$(echo "$PERFORM" | grep -nF 'check_spec_bios();' | head -1 | cut -d: -f1)" -lt \
  "$(echo "$PERFORM" | grep -nF 'psxReset();' | head -1 | cut -d: -f1)" ] ||
	{ echo "FAIL: check_spec_bios must run before psxReset"; rc=1; }
grep -qF 'void CALLBACK SPUclear_running' \
	"$WORK/pc/src/spu/spu_pcsxrearmed/spu.c" ||
	{ echo "FAIL: the SPU has no public clear"; rc=1; }
# the player's toggles and a session analog-mode change survive the reset
for f in cheats_remember cheats_restore write_status_files analog_at_start; do
	grep -qF "$f" "$PCPORT" ||
		{ echo "FAIL: $f is not kept across Reset"; rc=1; }
done
echo "$RESET_FN" | grep -qF 'x7_reset_busy' ||
	{ echo "FAIL: a RESET during a reset is not ignored"; rc=1; }
# a failed queued save cancels the reset before psxReset() and says why
echo "$PERFORM" | grep -qF 'x7_cmd_drain_saves() != 0' ||
	{ echo "FAIL: a failed queued save does not cancel the reset"; rc=1; }
echo "$PERFORM" | grep -qF 'reset cancelled: a queued save failed' ||
	{ echo "FAIL: a cancelled reset is not logged"; rc=1; }
[ "$(echo "$PERFORM" | grep -nF 'x7_cmd_drain_saves() != 0' | cut -d: -f1)" -lt \
  "$(echo "$PERFORM" | grep -nF 'psxReset();' | head -1 | cut -d: -f1)" ] ||
	{ echo "FAIL: psxReset runs even when a queued save failed"; rc=1; }
# an aborted reset touches no audio: CDR_stop/SPU clear follow the drain
for f in CDR_stop SPU_clear_running; do
	[ "$(echo "$PERFORM" | grep -nF "$f();" | cut -d: -f1)" -gt \
	  "$(echo "$PERFORM" | grep -nF 'x7_cmd_drain_saves() != 0' | cut -d: -f1)" ] ||
		{ echo "FAIL: $f() runs before the save drain"; rc=1; }
done
! echo "$PERFORM" | grep -qF 'x7_cmd_write_last("save 99 fail")' ||
	{ echo "FAIL: a fabricated last= line is written on abort"; rc=1; }
# the flag is cleared by the safe point, not before it in main()
echo "$PERFORM" | grep -qF 'x7_reset_pending = 0' ||
	{ echo "FAIL: the deferred reset flag is not cleared"; rc=1; }
! grep -A3 'psxCpu->Execute();' "$PCPORT" | grep -qF 'x7_reset_pending = 0' ||
	{ echo "FAIL: main clears the flag before the reset is done"; rc=1; }
PCREC=$WORK/pc/src/recompiler/mips/recompiler.c
# 2 dispatch loops x 2 direct-return forms (indirect/direct, LUT/mmap) hold
# the branch-test exit on a deferred Reset. The 7th was in recExecuteBlock():
# a real BIOS's psxExecuteBios() spins in softCall() on ExecuteBlock() until
# the PC reaches its target, and a check there returned without progress
# forever - Reset froze right after psxReset(). Count them BY FUNCTION, so
# moving the check into a block loop while keeping the total at 6 fails.
rec_checks() {	# rec_checks <function>: the flag exits inside that function
	awk -v f="$2" '
		/^__attribute__\(\(noinline\)\) (static )?void rec/ {
			fn=$0
			gsub(/^.*\(\(noinline\)\) (static )?void /, "", fn)
			sub(/\(.*/, "", fn)
		}
		fn == f && /bnez  \$t9, exit%=/ { n++ }
		END { print n+0 }' "$1"
}
# the indirect forms have one fastpath exit, the direct ones two
for f in recExecute_indirect_return_lut:1 recExecute_indirect_return_mmap:1 \
	 recExecute_direct_return_lut:2 recExecute_direct_return_mmap:2; do
	fun=${f%:*}; want=${f##*:}
	[ "$(rec_checks "$PCREC" "$fun")" -eq "$want" ] ||
		{ echo "FAIL: $fun has $(rec_checks "$PCREC" "$fun") deferred-Reset exits, expected $want"; rc=1; }
done
[ "$(rec_checks "$PCREC" recExecuteBlock)" -eq 0 ] ||
	{ echo "FAIL: recExecuteBlock checks the deferred Reset (softCall hangs)"; rc=1; }
[ "$(grep -Fc 'bnez  $t9, exit%=' "$PCREC")" -eq 6 ] ||
	{ echo "FAIL: expected 6 top-level dispatch-loop checks; got $(grep -Fc 'bnez  $t9, exit%=' "$PCREC")"; rc=1; }
grep -q 'extern unsigned int x7_reset_pending;' "$WORK/pc/src/r3000a.h" ||
	{ echo "FAIL: the deferred reset flag is not shared with port.c"; rc=1; }
# only the top-level interpreter loop checks the flag: intExecuteBlock must
# always run a block, or a nested caller looping on pc (softCall) can hang
PCINT=$WORK/pc/src/psxinterpreter.c
awk '/^static void intExecute\(/,/^}/' "$PCINT" | grep -qF 'x7_reset_pending' ||
	{ echo "FAIL: intExecute does not check the deferred reset"; rc=1; }
! awk '/^static void intExecuteBlock\(/,/^}/' "$PCINT" |
	grep -qF 'x7_reset_pending' ||
	{ echo "FAIL: intExecuteBlock can return without progress"; rc=1; }

# A boot resume's LOAD_STATE_SLOT reaches the command FIFO while the real
# BIOS is still booting. The pad poll inside psxExecuteBios() would run
# LoadState() there and hang waiting for the shell PC; main() would never
# write /run/x7-emu.info. State commands must be held until main says the
# game is up, and released just after the status files go out.
PCCMD=$WORK/pc/src/port/r36sx/x7_cmd.c
awk '/^void x7_cmd_queue_state\(/,/^}/' "$PCCMD" | grep -qF 'game_started' ||
	{ echo "FAIL: state requests can run before the game starts"; rc=1; }
grep -qF 'void x7_cmd_game_started(void)' "$PCCMD" ||
	{ echo "FAIL: no way to release state requests held at boot"; rc=1; }
grep -qF 'void x7_cmd_game_started(void);' "$WORK/pc/src/port/r36sx/x7_cmd.h" ||
	{ echo "FAIL: the game-started call is not declared"; rc=1; }
awk '/^int main \(/,/^}/' "$PCPORT" | grep -qF 'x7_cmd_game_started()' ||
	{ echo "FAIL: main never releases boot-held state requests"; rc=1; }

# PCSX4All must answer SAVE_STATE_SLOT 99 in last= so x7-position at POWER
# can confirm the save (it has no other result line for this emulator)
RUN_STATE=$(awk '/^static int run_state\(/,/^}/' "$PCPORT")
echo "$RUN_STATE" | grep -qF 'x7_cmd_write_last(result)' ||
	{ echo "FAIL: run_state does not report its result in last="; rc=1; }
echo "$RUN_STATE" | grep -qF '"save"' &&
	echo "$RUN_STATE" | grep -qF 'ok" : "fail"' ||
	{ echo "FAIL: the last= result is not save 99 ok/fail"; rc=1; }
grep -q 'void x7_cmd_write_last' "$WORK/pc/src/port/r36sx/x7_cmd.h" ||
	{ echo "FAIL: the last= writer is not declared"; rc=1; }
grep -qF 'could not write last=' "$PC_CMD" ||
	{ echo "FAIL: a failed last= write is not logged to last-game.log"; rc=1; }
for ops in cmd_ops menu_cmd_ops; do
	awk "/^static const struct x7_cmd_ops $ops = \{/,/^};/" "$PCPORT" |
		grep -q '\.reset = ' ||
		{ echo "FAIL: $ops has no RESET callback"; rc=1; }
done
for f in x7_cmd_state_ops x7_cmd_queue_state x7_cmd_poll_states \
	 x7_cmd_drain_states state_qn; do
	grep -q "$f" "$WORK/pc_state.h" || { echo "FAIL: $f not found in PCSX4All"; rc=1; }
done

# the reset follow-ups: cheat toggles survive by name, are freed on every
# path, the drained save's last= survives the status rewrite, and the SPU
# clear drops the XA/CDDA rings with the worker off
CHEATS_RESTORE=$(awk '/^static void cheats_restore\(/,/^}/' "$PCPORT")
echo "$CHEATS_RESTORE" | grep -qF 'cheat_was_name' &&
echo "$CHEATS_RESTORE" | grep -qF 'strcmp' &&
echo "$CHEATS_RESTORE" | grep -qF 'cheat_toggle(j)' ||
	{ echo "FAIL: cheat toggles are not restored by name"; rc=1; }
RESET=$(awk '/^static void x7_reset_perform\(/,/^}/' "$PCPORT")
[ "$(printf '%s\n' "$RESET" | grep -c 'cheats_forget')" -ge 2 ] ||
	{ echo "FAIL: remembered cheats not freed on the no-disc/LoadCdrom-failure paths"; rc=1; }
grep -qF 'const char *x7_cmd_last(void)' "$PC_CMD" &&
echo "$CHEATS_RESTORE" | grep -qF 'x7_cmd_write_last(last)' ||
	{ echo "FAIL: the drained save's last= line is lost on the status rewrite"; rc=1; }
SPU_CLEAR=$(awk '/^void CALLBACK SPUclear_running\(/,/^}/' "$PCSPU")
echo "$SPU_CLEAR" | grep -qF 'spu.XAPlay = spu.XAFeed = spu.XAStart' &&
echo "$SPU_CLEAR" | grep -qF 'spu.CDDAPlay = spu.CDDAFeed = spu.CDDAStart' ||
	{ echo "FAIL: SPUclear_running leaves XA/CDDA samples queued"; rc=1; }
echo "$SPU_CLEAR" | grep -qF 'assert(!spu_config.iUseThread)' ||
	{ echo "FAIL: SPUclear_running has no guard against the SPU worker"; rc=1; }

# the shipped defaults: integer steps and the GMA's duplicate mode, both
# free, with a defaults version bump so consoles with an old copy get them
echo "== pixel-exact RetroArch defaults =="
RA_CFG=$REPO/br2-external/board/r36sx/overlay/usr/share/x7game/retroarch.cfg
RA_DEFVER=$REPO/br2-external/board/r36sx/overlay/usr/share/x7game/retroarch-defaults.version
if grep -q '^video_smooth = "false"' "$RA_CFG" &&
   grep -q '^video_scale_integer = "true"' "$RA_CFG" &&
   [ "$(cat "$RA_DEFVER" 2>/dev/null)" != "1" ]; then
	echo "ok: nearest duplicate mode + integer scale, and the defaults version was bumped"
else
	echo "FAIL: the console defaults do not give pixel-exact integer scaling, or old configs will not be replaced"
	rc=1
fi

echo "== the parser and the pill =="
if gcc -std=gnu11 -Wall -Wextra -Wno-unused-function -O1 -I"$WORK" \
	-o "$WORK/test_osd" "$HERE/test_osd.c"; then
	"$WORK/test_osd" || rc=1
else
	echo "FAIL: test_osd does not build"
	rc=1
fi

# x7fb's mode write, on its own: a duplicate/smooth line reaches sysfs every
# time, so the mode set at init cannot be lost to a same-size reconfiguration
echo "== the configured scale mode is asserted at init and on state changes =="
if grep -q 'x7fb_set_output(vid, vid->screen_w / 2, vid->screen_h / 2' "$RA_FB" &&
   grep -q 'x7fb_set_output(vid, vid->menu_active ? vid->menu_w' "$RA_FB" &&
   grep -q 'filter ? "smooth" : "sharp"' "$RA_FB" &&
   grep -q 'x7fb_hw_plan(src_w, src_h, out_w, out_h' "$RA_FB" &&
   ! grep -q 'vid->smooth != settings->bools.video_smooth' "$RA_FB"; then
	echo "ok: init writes the mode before the first frame and apply_state_changes always re-asserts it"
else
	echo "FAIL: the scale mode is not applied at init, or apply_state_changes still waits for a cached setting to change"
	rc=1
fi

echo "== sharp-bilinear scaling: plan, scale line and prescaled pixels =="
RA_FIXED=$REPO/br2-external/board/r36sx/overlay/usr/share/x7game/retroarch-fixed.cfg
if grep -qx 'video_scale_integer = "true"' "$RA_FIXED" &&
   grep -qx 'video_smooth = "false"' "$RA_FIXED"; then
	echo "ok: retroarch-fixed.cfg pins the integer baseline for every game and the app"
else
	echo "FAIL: retroarch-fixed.cfg does not pin the integer baseline (a small system's values would carry over)"
	rc=1
fi
for f in x7fb_hw_plan x7fb_set_output x7fb_blit x7fb_put_row x7fb_put_row32; do
	grep -q "$f" "$WORK/ra_sharp.h" || { echo "FAIL: $f not found in RetroArch"; rc=1; }
done

# the filter type is a normal config key (saved by the config and overrides),
# x7fb-only, missing = sharp-bilinear, and applies live from the menu
echo "== x7fb filter type setting =="
grep -qF 'SETTING_UINT("x7fb_filter_type"' "$WORK/ra/configuration.c" &&
grep -qF 'DEFAULT_X7FB_FILTER_TYPE X7FB_FILTER_SHARP_BILINEAR' "$WORK/ra/config.def.h" &&
grep -q 'X7FB_FILTER_SHARP_BILINEAR = 0' "$WORK/ra/menu/menu_defines.h" ||
	{ echo "FAIL: x7fb_filter_type is not a normal setting defaulting to sharp-bilinear"; rc=1; }
# no forced config writes the key: a user's saved choice survives the fixed
# config, the per-system file and the defaults step
RA_LAUNCH=$REPO/br2-external/board/r36sx/overlay/usr/libexec/x7-launch-retroarch.sh
{ test -f "$RA_CFG" && test -f "$RA_FIXED" && test -f "$RA_LAUNCH" &&
  ! grep -Eq '^[[:space:]]*x7fb_filter_type[[:space:]]*=' \
	"$RA_CFG" "$RA_FIXED" "$RA_LAUNCH"; } ||
	{ echo "FAIL: a forced config is missing, or sets x7fb_filter_type over the user's saved choice"; rc=1; }
awk '/^static size_t setting_get_string_representation_uint_x7fb_filter_type\(/,/^}/' \
	"$WORK/ra/menu/menu_setting.c" |
	grep -qF 'MENU_ENUM_LABEL_VALUE_X7FB_FILTER_BILINEAR' &&
awk '/^static void x7fb_apply_state_changes\(/,/^}/' "$WORK/ra/gfx/drivers/x7fb_gfx.c" |
	grep -qF 'settings->uints.x7fb_filter_type' ||
	{ echo "FAIL: the filter type does not reach the driver live from the menu"; rc=1; }
# every per-setting place of the menu row. The Video > Scaling page lists its
# rows by hand (a registered setting nobody lists is never seen), under
# Bilinear Filtering; choosing, left/right, the shown value and the title are
# RetroArch's generic uint code, driven by the registration's fields
awk '/case DISPLAYLIST_VIDEO_SCALING_SETTINGS_LIST:/,/case DISPLAYLIST_CRT_SWITCHRES_SETTINGS_LIST:/' \
	"$WORK/ra/menu/menu_displaylist.c" | tr -d ' \n' |
	grep -qF 'MENU_ENUM_LABEL_VIDEO_SMOOTH,PARSE_ONLY_BOOL,false)==0)count++;#ifdefHAVE_X7FBif(MENU_DISPLAYLIST_PARSE_SETTINGS_ENUM(list,MENU_ENUM_LABEL_X7FB_FILTER_TYPE,PARSE_ONLY_UINT,false)==0)count++;#endif' ||
	{ echo "FAIL: Video > Scaling does not list the Filter Type row"; rc=1; }
reg=$(sed -n '/&settings->uints.x7fb_filter_type,/,/CMD_EVENT_VIDEO_APPLY_STATE_CHANGES/p' \
	"$WORK/ra/menu/menu_setting.c" | tr -d ' \n')
for want in MENU_ENUM_LABEL_X7FB_FILTER_TYPE, MENU_ENUM_LABEL_VALUE_X7FB_FILTER_TYPE, \
	'action_ok=&setting_action_ok_uint;' \
	'&setting_get_string_representation_uint_x7fb_filter_type;' \
	'0,X7FB_FILTER_LAST-1,1,true,true);' CMD_EVENT_VIDEO_APPLY_STATE_CHANGES; do
	case $reg in
	*"$want"*) ;;
	*) echo "FAIL: the Filter Type registration lacks $want"; rc=1 ;;
	esac
done
grep -A2 'case MENU_ENUM_LABEL_X7FB_FILTER_TYPE:' "$WORK/ra/menu/cbs/menu_cbs_sublabel.c" |
	grep -qF 'BIND_ACTION_SUBLABEL(cbs, action_bind_sublabel_x7fb_filter_type);' ||
	{ echo "FAIL: the Filter Type sublabel is not bound"; rc=1; }
for s in X7FB_FILTER_TYPE X7FB_FILTER_SHARP_BILINEAR X7FB_FILTER_BILINEAR; do
	grep -qF "MENU_LABEL($s)," "$WORK/ra/msg_hash.h" &&
	grep -A1 "MENU_ENUM_LABEL_VALUE_$s," "$WORK/ra/intl/msg_hash_us.h" | grep -q '"' ||
		{ echo "FAIL: no menu string for $s"; rc=1; }
done
grep -A1 'MENU_ENUM_LABEL_X7FB_FILTER_TYPE,' "$WORK/ra/intl/msg_hash_lbl.h" |
	grep -qF '"x7fb_filter_type"' ||
	{ echo "FAIL: the Filter Type setting has no label name"; rc=1; }
grep -q 'MENU_ENUM_SUBLABEL_X7FB_FILTER_TYPE' "$WORK/ra/intl/msg_hash_us.h" &&
grep -q 'No effect with Integer Scale on or Bilinear Filtering off' \
	"$WORK/ra/intl/msg_hash_us.h" ||
	{ echo "FAIL: the sublabel does not say when the setting has no effect"; rc=1; }
if gcc -std=gnu11 -Wall -Wextra -Wno-unused-function -O1 -I"$WORK" \
	-o "$WORK/test_sharp" "$HERE/test_sharp.c"; then
	"$WORK/test_sharp" || rc=1
else
	echo "FAIL: test_sharp does not build"
	rc=1
fi
if gcc -std=gnu11 -Wall -Wextra -Wno-unused-function -O1 -DNO_LIBC_STRLCPY \
	-I"$WORK" -o "$WORK/test_sharp_stub" "$HERE/test_sharp.c"; then
	"$WORK/test_sharp_stub" || rc=1
else
	echo "FAIL: test_sharp does not build with the local strlcpy stub"
	rc=1
fi
# host timing of the prescale (not a pass/fail): X7_SHARP_BENCH=1 tests/osd/run-tests.sh
if [ "${X7_SHARP_BENCH:-0}" = 1 ]; then
	echo "== sharp-bilinear blit: host timing per frame (-O2) =="
	if gcc -std=gnu11 -Wall -Wextra -Wno-unused-function -O2 -DBENCH_SHARP \
		-I"$WORK" -o "$WORK/bench_sharp" "$HERE/test_sharp.c"; then
		"$WORK/bench_sharp"
	else
		echo "FAIL: bench_sharp does not build"
		rc=1
	fi
fi

echo "== the GMA scale mode is written every time =="
if gcc -std=gnu11 -Wall -Wextra -Wno-unused-function -O1 -I"$WORK" \
	-o "$WORK/test_scale" "$HERE/test_scale.c"; then
	"$WORK/test_scale" || rc=1
else
	echo "FAIL: test_scale does not build"
	rc=1
fi
# the same test with the local strlcpy stub forced, as on glibc < 2.38
# and musl (the ships' C libraries here have it)
if gcc -std=gnu11 -Wall -Wextra -Wno-unused-function -O1 -DNO_LIBC_STRLCPY \
	-I"$WORK" -o "$WORK/test_scale_stub" "$HERE/test_scale.c"; then
	"$WORK/test_scale_stub" || rc=1
else
	echo "FAIL: test_scale does not build with the local strlcpy stub"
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

# the info file keeps its state= line when only the cheat path
# cannot be a line, the slot range is one constant, a cut state name fails
# instead of naming another game's file, and x7_atomic.c's write runs. The
# channel itself is linked in (x7_cmd.c, x7_atomic.c), with
# write_status_files() and state_name() taken out of port.c and the paths
# pointed at a temporary folder.
echo "== the command channel: status files, slots, atomic write =="
mkdir -p "$WORK/x7cmd/tmp"
{
	echo "/* taken from PCSX4All's fork */"
	fn "$WORK/pc/src/port/r36sx/port.c" write_status_files
	fn "$WORK/pc/src/port/r36sx/port.c" state_name
} > "$WORK/pc_x7cmd.h"
if grep -q '^static void write_status_files' "$WORK/pc_x7cmd.h" &&
   grep -q '^static int state_name' "$WORK/pc_x7cmd.h" &&
   [ -f "$WORK/pc/src/port/r36sx/x7_atomic.c" ]; then
	if gcc -std=gnu11 -Wall -Wextra -Wno-unused-function -O1 \
		-I"$WORK" -I"$WORK/pc/src/port/r36sx" \
		-o "$WORK/x7cmd/test_x7cmd" "$HERE/test_x7cmd.c" \
		"$WORK/pc/src/port/r36sx/x7_cmd.c" \
		"$WORK/pc/src/port/r36sx/x7_atomic.c"; then
		"$WORK/x7cmd/test_x7cmd" "$WORK/x7cmd/tmp" || rc=1
	else
		echo "FAIL: test_x7cmd does not build"
		rc=1
	fi
else
	echo "FAIL: write_status_files/state_name/x7_atomic.c not there"
	rc=1
fi

# state requests around the game's start and the deferred Reset,
# run as they are against a stubbed console
echo "== state commands at the start and around a Reset =="
{
	echo "/* taken from PCSX4All's fork */"
	sed -n '/^static const struct x7_cmd_state_ops state_ops = {/,/^};/p' \
		"$PCPORT" > "$WORK/state_ops.h"
	grep -E '^static (int|uint_fast8_t) (hle_own|wait_[a-z]+)[ ;]' "$PCPORT"
	fn "$PCPORT" state_load
	fn "$PCPORT" run_state
	fn "$PCPORT" state_busy
	cat "$WORK/state_ops.h"
	fn "$PCPORT" cmd_state_save
	fn "$PCPORT" cmd_state_load
	grep -E '^static uint_fast8_t x7_reset_busy;' "$PCPORT"
	fn "$PCPORT" cmd_reset
	fn "$PCPORT" load_waiting
	fn "$PCPORT" load_outside
	fn "$PCPORT" poll_waiting_load
	fn "$PCPORT" x7_reset_perform
	fn "$PCPORT" enter_menu
	fn "$PCPORT" cmd_menu_toggle
} > "$WORK/pc_reset.h"
if gcc -std=gnu11 -Wall -Wextra -Wno-unused-function -O1 \
	-I"$WORK" -I"$WORK/pc/src/port/r36sx" \
	-o "$WORK/x7cmd/test_reset" "$HERE/test_reset.c" \
	"$WORK/pc/src/port/r36sx/x7_cmd.c" \
	"$WORK/pc/src/port/r36sx/x7_atomic.c"; then
	"$WORK/x7cmd/test_reset" || rc=1
else
	echo "FAIL: test_reset does not build"
	rc=1
fi

# the dispatch loops' own asm, under qemu-mipsel user mode
echo "== the recompiler's Reset exit keeps the PC (MIPS, qemu) =="
if ! have_mips || ! command -v qemu-mipsel-static >/dev/null 2>&1; then
	echo "SKIP: the dispatch loops: no mipsel compiler and qemu-mipsel"
else
	{
		echo "/* taken from PCSX4All's fork */"
		for f in recExecute_indirect_return_lut \
			 recExecute_indirect_return_mmap \
			 recExecute_direct_return_lut \
			 recExecute_direct_return_mmap; do
			awk -v n="$f" '
				$0 ~ "^__attribute__.*void " n "\\(" { on = 1 }
				on { print }
				on && /^}/ { exit }' "$PCREC"
		done
	} > "$WORK/rec_loops.h"
	# Makefile.r36sx's code model: no PIC, as the asm's jal and %hi need
	if mipsel-linux-gnu-gcc -static -no-pie -fno-pie -mips32r2 -mplt \
		-mno-shared -O2 -Wall -Wno-unused-function -I"$WORK" \
		-o "$WORK/x7cmd/test_dispatch" "$HERE/test_dispatch.c"; then
		timeout 30 qemu-mipsel-static "$WORK/x7cmd/test_dispatch" ||
			{ echo "FAIL: test_dispatch"; rc=1; }
	else
		echo "FAIL: test_dispatch does not build"
		rc=1
	fi
fi

# the emergency memory-card flush (a signal handler, so it can land
# mid-memcpy) must skip a card whose sector is being copied
echo "== the emergency memory-card flush skips a card mid-copy =="
{
	echo "/* taken from PCSX4All's fork */"
	cat <<'EOF'
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#define MCD_SIZE (128 * 1024)
struct Memcard {
	char *filename;
	FILE *file;
	long cur_offset;
	char data[MCD_SIZE];
};
static struct Memcard memcards[2];
static volatile sig_atomic_t mcd_syncing[2];
EOF
	fn "$WORK/pc/src/sio.c" sioEmergencyFlushMcds
} > "$WORK/mcd_flush.h"
if fn "$WORK/pc/src/sio.c" sioEmergencyFlushMcds | grep -q 'mcd_syncing'; then
	if gcc -std=gnu11 -Wall -Wextra -Wno-unused-function -O1 -I"$WORK" \
		-o "$WORK/x7cmd/test_mcd" "$HERE/test_mcd.c"; then
		"$WORK/x7cmd/test_mcd" "$WORK/x7cmd/tmp" || rc=1
	else
		echo "FAIL: test_mcd does not build"
		rc=1
	fi
else
	echo "FAIL: sioEmergencyFlushMcds() does not skip a card being copied"
	rc=1
fi
exit $rc

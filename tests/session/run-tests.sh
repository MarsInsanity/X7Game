#!/bin/bash
# The emulator session (/run/x7-emu.info and the /run/x7-emu.cmd FIFO), as
# it behaves before the clients of it are made one (REFACTOR-PLAN PR 4):
#   writers  the info files of the patched RetroArch and PCSX4All and of
#            the sandbox's relay, made now and compared with fixtures/
#   readers  every reader's answers for those and for damaged files
#   saves    what x7-position does with each damaged file, whatever the
#            emulator does: asks, checks which state file, says "saved" or not
#   fillers  every state= pattern filler's answer for a corpus of patterns
#   senders  the bytes each C sender writes, and what it does when the FIFO
#            is missing, unread, full, a plain file or a link
#   rule     "once the info file exists, state commands are accepted; every
#            save and load ends with a last= line", against the writers
# golden/ holds today's answers: they say what the programs do, also where
# that is not what they should do (golden/rule.txt's BROKEN lines).
# golden/intended.tsv names every place the two parsers differ, and why.
# golden/reader-changed.tsv and saves-changed.tsv: what changed when
# x7-position got the frontend's reader, and what it does with it.
#
# The functions under test are taken out of the sources by name. When one
# moves or is renamed, change how it is taken out here; golden/ and
# fixtures/ are what must not change.
#
#   run-tests.sh                        run (exit 1 when anything fails)
#   X7_SESSION_UPDATE=1 run-tests.sh    write golden/ and fixtures/ anew
#                                       (nothing more after a failure)
# The writers need the pinned source archives (tests/osd/run-tests.sh
# --check); without them that part is skipped and the recorded fixtures are
# read.
set -u
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
PKG=$REPO/br2-external/package
FE=$PKG/x7-frontend/src
HW=$PKG/x7-hwmon/src
SB=$PKG/x7-sandbox/src/x7-sandbox.c
REM=$PKG/x7-remote/src
. "$REPO/tests/lib/common.sh"
x7_work_init
WORK=$X7TEST_WORK/session
rm -rf "$WORK"
mkdir -p "$WORK/out" "$WORK/got" "$WORK/in" "$WORK/inc" "$WORK/run" \
	"$WORK/box" "$WORK/real"
INC=$WORK/inc
OUT=$WORK/out
GOT=$WORK/got
UPDATE=${X7_SESSION_UPDATE:-0}
[ "$UPDATE" != 1 ] || mkdir -p "$HERE/golden" "$HERE/fixtures"
checks=0
failed=0

ok() { checks=$((checks + 1)); echo "ok: $*"; }
fail() { checks=$((checks + 1)); failed=$((failed + 1)); echo "FAIL: $*"; }
die() { echo "FAIL: $*"; exit 1; }

# may something be recorded? Not after a failure: what a crashed program left
# is no answer
record() {
	[ "$UPDATE" = 1 ] && [ "$failed" = 0 ]
}

# golden <name>: $GOT/<name> against golden/<name>, one check for each line
golden() {
	local n
	n=$(wc -l < "$GOT/$1")
	if record && [ "$n" -gt 0 ]; then
		cp "$GOT/$1" "$HERE/golden/$1"
	fi
	if [ "$n" -gt 0 ] && cmp -s "$HERE/golden/$1" "$GOT/$1"; then
		checks=$((checks + n))
		echo "ok: $1: $n answers as recorded"
	else
		fail "$1 differs from tests/session/golden/$1 (recorded < > now):"
		diff "$HERE/golden/$1" "$GOT/$1" | head -n 40
	fi
}

# a whole function, from its definition line to the first "}" alone on a
# line after it
fn() {	# fn <file> <name>
	awk -v n="$2" '
		!on && $0 ~ "^(static )?[A-Za-z0-9_ ]+[ *]" n "\\(" &&
			$0 !~ /;[ \t]*$/ { on = 1 }
		on { print }
		on && /^}/ { exit }' "$1"
}
take() {	# take <out> <file> <function>...: each must be there
	local out=$1 src=$2 f text
	shift 2
	for f in "$@"; do
		text=$(fn "$src" "$f")
		[ -n "$text" ] || die "$f() not found in ${src##*/}"
		printf '%s\n\n' "$text" >> "$out"
	done
}
lines() {	# lines <out> <file> <sed address range or regex>...
	local out=$1 src=$2 a text
	shift 2
	for a in "$@"; do
		text=$(sed -n "${a}p" "$src")
		[ -n "$text" ] || die "$a not found in ${src##*/}"
		printf '%s\n' "$text" >> "$out"
	done
}

cc() {	# cc <program> <gcc arguments>...
	local p=$1
	shift
	gcc -std=gnu11 -Wall -Wextra -Wno-unused-function -Wno-unused-variable \
		-Wno-unused-parameter -O1 -g -I"$HERE" -I"$INC" \
		-o "$WORK/$p" "$@" 2> "$WORK/$p.cc" ||
		{ cat "$WORK/$p.cc"; die "$p does not build"; }
}

echo "== the programs, from the sources =="
# what common/x7emu.c has now is linked in; fe.c and pos.c still call it by
# the names it had in the programs
cat > "$INC/fe_defs.h" <<'EOF'
#include "x7emu.h"
#define INFO_LINE_MAX		X7EMU_LINE_MAX
#define SEC_LIMIT_SLOT		X7EMU_LIMIT_SLOT
#define parse_last		x7emu_last_save
#define sec_state_path		x7emu_state_path
#define slot_path(pattern, number, dst, n) x7emu_state_path(dst, n, pattern, \
	*(number) ? atoi(number) : X7EMU_NO_NUMBER)
EOF
X7EMU=(-I"$X7_COMMON_DIR" "$X7_COMMON_DIR/x7emu.c")
take "$INC/fe_security.h" "$FE/security.c" sec_play_banner
take "$INC/fe_ingame.h" "$FE/ingame.c" info_path_ok \
	x7_info_get read_info send_commands \
	emu_has_reset resume_with slot_command
# the frontend's side of a launch is in several files: looked for in any
cat "$FE"/launch*.h "$FE"/launch*.c > "$WORK/launch-all.c"
lines "$INC/fe_launch_types.h" "$WORK/launch-all.c" '/^struct play {/,/^};/' \
	'/^#define RESUME_WAIT_MS/,/\*\//'
take "$INC/fe_launch.h" "$WORK/launch-all.c" emu_send limit_state_path \
	limit_reached emu_info_ready resume_tick

echo '#include "x7emu.h"' > "$INC/hw_send.h"
lines "$INC/hw_send.h" "$HW/hwmon.h" '/^#define OVERLAY_LINE_MAX/' \
	'/^enum overlay_kind/'
lines "$INC/hw_send.h" "$HW/hwmon-osd.c" \
	'/^static const char \*const overlay_name\[\]/' \
	'/^static int overlay_pending;/' '/^static enum overlay_kind overlay_kind;/' \
	'/^static int overlay_percent;/' '/^static int warn_pending;/' \
	'/^static int warn_percent;/'
take "$INC/hw_send.h" "$HW/hwmon-osd.c" emu_running emu_cmd_send \
	overlay_flush warn_flush

lines "$INC/relay_defs.h" "$SB" '/^#define INFO_MAX/' \
	'/^#define CHEATS_MAX/' '/^#define INFO_NAME/'
take "$INC/relay.h" "$SB" write_at slurp under_saves one_slot_pattern \
	put_real_run relay_emu_file

# x7-remoted's replies go to the test
sed 's/^\treply(body);$/\tx7s_reply(body);/' "$REM/x7-remoted.c" \
	> "$INC/x7-remoted-test.c"
sed -i '0,/^static void reply(const char \*body)$/s//static void x7s_reply(const char *body);\n&/' \
	"$INC/x7-remoted-test.c"
grep -q $'^\tx7s_reply(body);$' "$INC/x7-remoted-test.c" ||
	die "x7-remoted's reply(body) not found"

cc fe -I"$FE" "$HERE/fe.c" "${X7EMU[@]}"
cc pos -DX7P_TEST -Dmain=x7p_main -Dstate_path=x7emu_state_path_lenient \
	-I"$HW" "$HERE/pos.c" "$X7_COMMON_DIR/x7pos.c" "${X7EMU[@]}"
cc hw "$HERE/hw.c" "${X7EMU[@]}"
cc rem -Dmain=remoted_main -I"$REM" "$HERE/rem.c" "$REM/inject.c"
cc relay -DSB_RUN="\"$WORK/box\"" "$HERE/relay.c"
ok "the readers, fillers, senders and the relay build"

# ---------------------------------------------------------------- writers
have_writers=0
rm -f "$OUT"/*
if bash "$REPO/tests/osd/run-tests.sh" --check; then
	have_writers=1
	echo "== the writers: the patched emulators, built for this machine =="
	mkvar() { sed -n "s/^$2[[:space:]]*=[[:space:]]*//p" "$1" | head -n 1; }
	find_dl() {	# find_dl <package> <file>, as tests/osd does
		local d
		for d in ${X7_DL_DIR:-} ${BR2_DL_DIR:-} "$HOME/.buildroot-dl"; do
			[ -f "$d/$1/$2" ] && { echo "$d/$1/$2"; return 0; }
			[ -f "$d/$2" ] && { echo "$d/$2"; return 0; }
		done
		return 1
	}
	RA_VER=$(mkvar "$PKG/retroarch/retroarch.mk" RETROARCH_VERSION)
	PC_VER=$(mkvar "$PKG/pcsx4all/pcsx4all.mk" PCSX4ALL_VERSION)
	CH_VER=$(mkvar "$PKG/pcsx4all/pcsx4all.mk" PCSX4ALL_LIBCHDR_VERSION)
	mkdir -p "$WORK/ra" "$WORK/pc/src/libchdr"
	tar xzf "$(find_dl retroarch "retroarch-$RA_VER.tar.gz")" \
		-C "$WORK/ra" --strip-components=1 || die "unpack RetroArch"
	tar xzf "$(find_dl pcsx4all "pcsx4all-$PC_VER.tar.gz")" \
		-C "$WORK/pc" --strip-components=1 || die "unpack PCSX4All"
	tar xzf "$(find_dl pcsx4all "libchdr-$CH_VER.tar.gz")" \
		-C "$WORK/pc/src/libchdr" --strip-components=1 ||
		die "unpack libchdr"
	for p in "$PKG"/retroarch/0*.patch; do
		patch -d "$WORK/ra" -g0 -p1 -E -t -N --fuzz=0 -s \
			--no-backup-if-mismatch < "$p" || die "${p##*/}"
	done
	for p in "$PKG"/pcsx4all/0*.patch; do
		patch -d "$WORK/pc" -g0 -p1 -E -t -N --fuzz=0 -s \
			--no-backup-if-mismatch < "$p" || die "${p##*/}"
	done

	RC=$WORK/ra/command.c
	mkdir -p "$INC/ra"
	cp "$WORK/ra/x7_atomic.h" "$INC/ra/x7_atomic.h"
	awk '/^\/\* Reads the number at \*arg/ { on = 1 }
		/^bool command_play_replay_slot\(/ { exit }
		on' "$RC" > "$INC/ra/ra_channel.h"
	grep -q '^void command_x7_frame(' "$INC/ra/ra_channel.h" ||
		die "RetroArch's channel not found in command.c"
	take "$INC/ra/ra_savestate_path.h" "$WORK/ra/runloop.c" \
		runloop_get_savestate_path
	gcc -std=gnu11 -Wall -Wextra -Wno-unused-function \
		-Wno-unused-variable -Wno-unused-parameter -O1 -g \
		-DX7_RUN_DIR="\"$WORK/run\"" -I"$HERE" -I"$INC/ra" \
		-o "$WORK/ra_writer" "$HERE/ra_writer.c" 2> "$WORK/ra.cc" ||
		{ cat "$WORK/ra.cc"; die "ra_writer does not build"; }

	PP=$WORK/pc/src/port/r36sx/port.c
	PC=$WORK/pc/src/port/r36sx
	PH=$INC/pc_port.h
	take "$PH" "$PP" state_name cheat_list_get write_status_files \
		run_state state_busy
	lines "$PH" "$PP" '/^static const struct x7_cmd_state_ops state_ops = {/,/^};/'
	take "$PH" "$PP" cmd_state_save cmd_state_load
	lines "$PH" "$PP" '/^static uint_fast8_t cheats_changed/'
	take "$PH" "$PP" cmd_cheat_set cmd_batch_end enter_menu
	lines "$PH" "$PP" '/^static uint_fast8_t x7_reset_busy;/'
	take "$PH" "$PP" cmd_reset
	lines "$PH" "$PP" '/^static int \*cheat_was;/,/^static int cheat_was_n;/'
	take "$PH" "$PP" cheats_forget cheats_remember cheats_restore \
		x7_reset_perform cmd_menu_toggle
	lines "$PH" "$PP" '/^static const struct x7_cmd_ops cmd_ops = {/,/^};/'
	take "$PH" "$PP" menu_state
	lines "$PH" "$PP" '/^static void menu_state_save(/' \
		'/^static void menu_state_load(/'
	take "$PH" "$PP" menu_cmd_toggle menu_reset
	lines "$PH" "$PP" '/^static const struct x7_cmd_ops menu_cmd_ops = {/,/^};/'
	lines "$PH" "$PC/x7_cmd.c" '/^#define STATE_QUEUE_MAX/'
	gcc -std=gnu11 -Wall -Wextra -Wno-unused-function \
		-Wno-unused-variable -Wno-unused-parameter -O1 -g \
		-I"$HERE" -I"$INC" -I"$PC" -o "$WORK/pc_writer" \
		"$HERE/pc_writer.c" "$PC/x7_cmd.c" "$PC/x7_atomic.c" \
		2> "$WORK/pc.cc" ||
		{ cat "$WORK/pc.cc"; die "pc_writer does not build"; }
	ok "both patched writers build"
else
	echo "SKIP: the writers (no pinned source archives: set X7_DL_DIR); the recorded fixtures are read"
fi

# ---------------------------------------------------------------- senders
echo "== the lines each sender writes =="
mkdir -p "$WORK/send"
: > "$GOT/senders.txt"
: > "$WORK/send.err"
for p in fe pos hw; do
	"$WORK/$p" send "$WORK/send" >> "$GOT/senders.txt" 2>> "$WORK/send.err" ||
		fail "$p send: ended with $?"
done
golden senders.txt
# every line that reached a reader, once: the writers are asked about them
sed -n 's/.* \[reader\]:.* bytes="\(.*\)\\n".*/\1/p; s/^menu [^[]*: .* bytes="\(.*\)\\n"$/\1/p' \
	"$GOT/senders.txt" |
	awk '{ n = split($0, l, /\\n/); for (i = 1; i <= n; i++) print l[i] }' |
	sed 's/{[0-9]*}//g' | sort -u > "$WORK/sent.lines"

# ---------------------------------------------------------------- writers, run
if [ "$have_writers" = 1 ]; then
	echo "== the info files the writers make =="
	"$WORK/ra_writer" "$OUT" || die "ra_writer"
	"$WORK/pc_writer" "$OUT" "$WORK/sent.lines" > "$GOT/accepted.txt" ||
		die "pc_writer"
	golden accepted.txt
	# the ports' RetroArch runs in the box: its files, relayed
	for f in "$OUT"/ra-port-*.info "$OUT"/ra-portchild-*.info; do
		n=${f##*/}
		case $n in
		ra-portchild-*) s=/share/saves-child/ports/demo ;;
		*) s=/share/saves/ports/demo ;;
		esac
		"$WORK/relay" file "$s" "$WORK/real" "$f" "$OUT/relay-${n#ra-}" ||
			die "relay $n"
	done
	# the one path of this machine's in a file
	sed -i "s|$OUT|@T@|g" "$OUT"/*.info
	if record; then
		rm -f "$HERE"/fixtures/*.info
		cp "$OUT"/*.info "$HERE/fixtures/"
	fi
	n=0
	bad=0
	for f in "$OUT"/*.info; do
		n=$((n + 1))
		cmp -s "$f" "$HERE/fixtures/${f##*/}" || {
			bad=$((bad + 1))
			fail "${f##*/}: a writer's output changed (recorded < > now)"
			diff "$HERE/fixtures/${f##*/}" "$f"
		}
	done
	for f in "$HERE"/fixtures/*.info; do
		[ -f "$OUT/${f##*/}" ] || {
			bad=$((bad + 1))
			fail "${f##*/}: recorded, but no writer makes it now"
		}
	done
	if [ "$bad" = 0 ]; then
		checks=$((checks + n))
		echo "ok: $n info files from the writers, each as recorded"
	fi
fi

# ---------------------------------------------------------------- readers
echo "== the readers' answers =="
B='emu=retroarch\nstate=/share/saves/snes/Game.state%%d\ncheats=/share/cheats/Game.cht\n'
L='last=save 99 ok\n'
S='state=/share/saves/snes/Game.state%%d\n'
S2='state=/share/saves/snes/Other.state%%d\n'
d() {	# d <name> <printf format>...: one damaged file
	local f=$WORK/in/bad-$1.info
	shift
	# shellcheck disable=SC2059
	printf "$@" > "$f"
}
rep() { head -c "$1" /dev/zero | tr '\0' "$2"; }
d empty ''
d only-newlines '\n\n\n'
d cut-in-emu 'emu=retro'
d cut-in-state 'emu=retroarch\nstate=/share/saves/sn'
d cut-before-d 'emu=retroarch\nstate=/share/saves/snes/Game.state%%'
d cut-in-last "$B"'last=save 9'
d no-final-newline "$B"'last=save 99 ok'
d crlf 'emu=retroarch\r\nstate=/share/saves/snes/Game.state%%d\r\nlast=save 99 ok\r\n'
d cr-only 'emu=retroarch\rstate=/share/saves/snes/Game.state%%d\rlast=save 99 ok\r'
d no-state 'emu=retroarch\ncheats=/share/cheats/Game.cht\n'"$L"
d two-state 'emu=retroarch\n'"$S$S2"
d state-empty 'emu=retroarch\nstate=\n'
d state-empty-first 'emu=retroarch\nstate=\n'"$S"
d state-empty-last 'emu=retroarch\n'"$S"'state=\n'
d two-emu 'emu=retroarch\nemu=pcsx4all\n'
d two-last "$B$L"'last=save 1 fail\n'
d last-unknown-word "$B"'last=save 99 maybe\n'
d last-load "$B"'last=load 99 ok\n'
d last-fail "$B"'last=save 99 fail\n'
d last-fail-extra-text "$B"'last=save 99 fail extra\n'
d last-fail-two-spaces "$B"'last=save  99 fail\n'
d last-ok-then-fail "$B$L"'last=save 99 fail\n'
d last-ok-then-fail-nul "$B$L"'last=save 99 fail\000\n'
d last-ok-then-fail-long "$B$L"'last=save 99 fail%s\n' "$(rep 1100 ' ')"
d last-fail-then-ok "$B"'last=save 99 fail\n'"$L"
d last-extra-text "$B"'last=save 99 ok extra\n'
d last-glued "$B"'last=save 99ok\n'
d last-two-spaces "$B"'last=save  99 ok\n'
d last-plus-sign "$B"'last=save +99 ok\n'
d last-slot-1000 "$B"'last=save 1000 ok\n'
d last-long "$B"'last=save 99 ok%s\n' "$(rep 80 ' ')"
d emu-long 'emu=retroarch-and-much-more\n'"$S"
d leading-space ' emu=retroarch\n '"$S"
d upper-case 'EMU=retroarch\nSTATE=/share/a.%%d\n'
d bom '\357\273\277emu=retroarch\n'"$S"
d binary '\001\002\377\376=\000\n%%n%%s\n'
d line-1023 'state=/share/%s.%%d\n'"$S2" "$(rep 1006 a)"
d line-1024 'state=/share/%s.%%d\n'"$S2" "$(rep 1007 a)"
d line-too-long-first '%s\nemu=retroarch\n'"$S$L" "$(rep 3000 x)"
d state-too-long 'state=/share/%s.%%d\n'"$S2" "$(rep 2000 a)"
d past-4k '%s\nemu=retroarch\n'"$S$L" \
	"$(for i in $(seq 100); do printf 'junk-%03d=%s\\n' "$i" "$(rep 40 j)"; done)"
d past-16k '%s\nemu=retroarch\n'"$S$L" \
	"$(for i in $(seq 400); do printf 'junk-%03d=%s\\n' "$i" "$(rep 40 j)"; done)"
d nul-in-state 'emu=retroarch\nstate=/share/a\000b.%%d\n'"$L"
d nul-first 'emu=retroarch\000\n'"$S$L"
d nul-own-line 'x\000y\n''emu=retroarch\n'"$S$L"
# (more of them than the readers read of the file: what follows is not seen)
{ head -c 100000 /dev/zero; printf "\n$B$L"; } > "$WORK/in/bad-nuls.info"
d pattern-bad 'emu=retroarch\nstate=/etc/passwd\ncheats=/etc/passwd\n'

inputs=()
for f in "$HERE"/fixtures/*.info "$WORK"/in/*.info; do
	inputs+=("$f")
done
sed_t() { sed "s|$WORK|@W@|g"; }
"$WORK/fe" read "${inputs[@]}" > "$WORK/r.fe" 2> "$WORK/read.err" || die "fe read"
"$WORK/pos" read "${inputs[@]}" > "$WORK/r.pos" 2>> "$WORK/read.err" || die "pos read"
"$WORK/hw" read "${inputs[@]}" > "$WORK/r.hw" || die "hw read"
"$WORK/rem" "${inputs[@]}" > "$WORK/r.rem" 2>> "$WORK/read.err" || die "rem"
"$WORK/relay" show /share/saves/snes "$WORK/real" "${inputs[@]}" > "$WORK/r.relay" ||
	die "relay show"
cat "$WORK/r.fe" "$WORK/r.pos" "$WORK/r.hw" "$WORK/r.rem" "$WORK/r.relay" |
	sed_t | LC_ALL=C sort -s -k1,1 > "$GOT/readers.txt"
golden readers.txt
checks=$((checks + 1))
# the two parsers, field by field
awk '
	{ id = $1; key = $2; v = substr($0, length(id) + length(key) + 3) }
	key ~ /^fe\./ { sub(/^fe\./, "", key); fe[id " " key] = v; next }
	key ~ /^pos\./ { sub(/^pos\./, "", key); pos[id " " key] = v }
	END {
		for (k in fe) {
			if (!(k in pos))	# x7-position reads no cheats=
				continue
			a = fe[k]; b = pos[k]
			# "no such line" and an empty field say the same
			if (a == "-") a = "\"\""
			if (b != a)
				print k " | frontend " fe[k] " | x7-position " b
		}
	}' "$GOT/readers.txt" | LC_ALL=C sort > "$GOT/differences.txt"
golden differences.txt
# every difference has its reason, and every reason is still needed
awk '{ print $1 "\t" $2 }' "$GOT/differences.txt" | LC_ALL=C sort > "$WORK/diff.keys"
grep -v '^#' "$HERE/golden/intended.tsv" | cut -f1,2 | LC_ALL=C sort > "$WORK/why.keys"
if cmp -s "$WORK/diff.keys" "$WORK/why.keys" &&
   ! grep -v '^#' "$HERE/golden/intended.tsv" | awk -F'\t' 'NF < 3 || $3 == ""' | grep -q .; then
	ok "golden/intended.tsv gives a reason for each of the $(wc -l < "$WORK/diff.keys") differences, and no other"
else
	fail "golden/intended.tsv does not match the differences (< differs, > has a reason):"
	diff "$WORK/diff.keys" "$WORK/why.keys"
fi

# ---------------------------------------------------------------- saves
echo "== what x7-position does with a damaged file =="
"$WORK/pos" save "$WORK/send" "$WORK"/in/*.info > "$GOT/saves.txt" 2>> "$WORK/read.err" ||
	die "pos save"
golden saves.txt
# every answer that is not the one x7-position gave with a parser of its own
changed() {	# changed <table> <answers> <what is between key and answer>
	sed -n "s/^\\([^#\t][^\t]*\\)\t[^\t]*\t\\([^\t]*\\)\t..*/\\1$3\\2/p" \
		"$HERE/golden/$1" > "$WORK/changed"
	if [ -s "$WORK/changed" ] && [ "$(wc -l < "$WORK/changed")" = \
		"$(grep -vc '^#' "$HERE/golden/$1")" ] &&
	   ! grep -vxFf "$GOT/$2" "$WORK/changed"; then
		ok "golden/$1: its $(wc -l < "$WORK/changed") answers are x7-position's"
	else
		fail "golden/$1 names answers x7-position does not give"
	fi
}
changed reader-changed.tsv readers.txt ' '
changed saves-changed.tsv saves.txt ': '

# ---------------------------------------------------------------- fillers
echo "== the pattern fillers =="
P=$WORK/patterns
: > "$P"
pat() {	# pat <id> <printf format>...
	local id=$1
	shift
	# shellcheck disable=SC2059
	{ printf '%s\t' "$id"; printf "$@"; printf '\n'; } >> "$P"
}
# the real ones: every state= of every writer's fixture
for f in "$HERE"/fixtures/*.info; do
	v=$(sed -n 's/^state=//p' "$f")
	[ -z "$v" ] || { n=${f##*/}; printf 'real-%s\t%s\n' "${n%.info}" "$v" >> "$P"; }
done
pat no-d '/share/saves/Game.state'
pat two-d '/share/saves/Game%%d.state%%d'
pat d-in-folder '/share/saves/%%d/Game.state'
pat s-conversion '/share/saves/%%s.state%%d'
pat n-conversion '/share/saves/%%n.state%%d'
pat other-conversion '/share/saves/%%5d.state%%d'
pat only-s '/share/saves/Game.state%%s'
pat percents '/share/saves/100%%%%/Game.state%%d'
pat percent-only '/share/saves/Game%%%%.state'
pat lone-percent-end '/share/saves/Game.state%%d%%'
pat three-percents '/share/saves/G%%%%%%d.state'
pat outside-share '/etc/shadow.%%d'
pat share-prefix '/shared/Game.state%%d'
pat share-alone '/share/%%d'
pat relative 'saves/Game.state%%d'
pat tmp-system '/tmp/x7-system/saves/Game.state%%d'
pat tmp-other '/tmp/Game.state%%d'
pat dotdot '/share/saves/../../etc/passwd%%d'
pat dot-part '/share/./saves/Game.state%%d'
pat dot-dot-name '/share/saves/Game..state%%d'
pat double-slash '/share//saves/Game.state%%d'
pat trailing-slash '/share/saves/Game.state%%d/'
pat tab '/share/saves/Ga\tme.state%%d'
pat ctrl '/share/saves/Ga\001me.state%%d'
pat del '/share/saves/Ga\177me.state%%d'
pat utf8 '/share/saves/\320\230\320\263\321\200\320\260.state%%d'
pat cr '/share/saves/Game.state%%d\r'
pat len-480 '/share/%s.%%d' "$(rep 470 a)"
pat len-481 '/share/%s.%%d' "$(rep 471 a)"
pat len-1023 '/share/%s.%%d' "$(rep 1013 a)"
pat len-2000 '/share/%s.%%d' "$(rep 1990 a)"
pat port-saves '/share/saves/ports/demo/Game.state%%d'
pat empty ''
# (into a file, then sorted: in a pipe, a die would end that side of it only)
"$WORK/fe" fill "$P" > "$WORK/fill" 2>/dev/null || die "fe fill: ended with $?"
"$WORK/pos" fill "$P" >> "$WORK/fill" 2>/dev/null || die "pos fill: ended with $?"
"$WORK/relay" fill /share/saves/ports/demo "$P" >> "$WORK/fill" 2>/dev/null ||
	die "relay fill: ended with $?"
LC_ALL=C sort -s -k1,1 "$WORK/fill" > "$GOT/fillers.txt"
golden fillers.txt
# the answer PR 4 needs: does every real writer's pattern pass the strict one?
grep '^real-' "$GOT/fillers.txt" | grep ' strict refused$' | awk '{ print $1 }' \
	> "$GOT/strict-refuses.txt"
echo "real patterns: $(grep -c '^real-' "$P"), refused by the strict filler: $(wc -l < "$GOT/strict-refuses.txt")"
sed 's/^/  refused: /' "$GOT/strict-refuses.txt"
golden strict-refuses.txt

# each writer's own name for a slot against what the fillers make of its
# pattern
if [ "$have_writers" = 1 ]; then
	cat "$OUT/names-ra" "$OUT/names-pc" > "$WORK/names"
	"$WORK/fe" names "$WORK/names" > "$WORK/named" || die "fe names: ended with $?"
	"$WORK/pos" names "$WORK/names" >> "$WORK/named" || die "pos names: ended with $?"
	LC_ALL=C sort -s -k1,1 "$WORK/named" > "$GOT/names.txt"
	golden names.txt
fi

# ---------------------------------------------------------------- the rule
if [ "$have_writers" = 1 ]; then
	echo "== the written rule, against the writers =="
	{
		cat "$OUT/rule-ra" "$OUT/rule-pc"
		# a port: what the relay lets through of a save's result (the
		# box's file is made here: RetroArch writes no line, above)
		for r in ok fail; do
			{ cat "$OUT/ra-port-start.info"; echo "last=save 99 $r"; } \
				> "$WORK/box.info"
			rm -f "$WORK/outside.info"
			"$WORK/relay" file /share/saves/ports/demo "$WORK/real" \
				"$WORK/box.info" "$WORK/outside.info"
			st=$?
			case $st in
			0) ;;
			1) echo "relay | nothing came out" ;;	# its own answer
			*) fail "relay file: ended with $st" >&2 ;;
			esac
			after=$(grep -c '^last=' "$WORK/outside.info")
			v=KEPT
			[ "$after" = 1 ] || v=BROKEN
			echo "relay | port, last=save 99 $r in the box | last= lines outside: $after | $v"
		done
	} > "$GOT/rule.txt"
	golden rule.txt
	echo "the rule is broken today in:"
	grep '| BROKEN$' "$GOT/rule.txt" | sed 's/^/  /'
fi

echo
echo "session: $checks checks, $failed failed"
[ "$failed" = 0 ]

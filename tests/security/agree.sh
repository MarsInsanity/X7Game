#!/bin/bash
# agree.sh - one table of bad security files through all four readers of
# /boot/x7game/security:
#   security.c   the frontend: closed (unreadable, the start-up locks), child
#                (child mode) or open
#   x7-childmode the shell's: 1 child mode, 0 not
#   x7-remoted   child_mode(), through --gate
#   x7-launch    pt_child_allows (x7-childmode --port): may the port
#                ports/demo start in child mode
# They agree, or the one that differs is the closed one:
#   - x7-childmode and x7-remoted say the same;
#   - where the frontend is closed or in child mode, they say child mode;
#   - in child mode, pt_child_allows lets through nothing the frontend hides.
#   - where the frontend calls the file unreadable, pt_child_allows lets
#     nothing through.
# Every answer is also held to the recorded one, readers.expected (a line per
# file, its columns named at the top): a change to any reader shows up there.
# A file the readers differ on names the reason (WHY, the list below), and
# one they agree on names none. The "finding" reasons are differences nobody
# meant: known and recorded as they are, not approved.
# X7AGREE_RECORD=<file> writes the answers of this run there.
#
# The shell readers run under sh, dash and, with X7_BUSYBOX, BusyBox ash with
# BusyBox's own awk, wc and tr (the console's). run-tests.sh runs this.
#
# WHY, where the readers differ on purpose:
#   nopin    child= with no PIN: security.c reads it as off (child mode could
#            never be left), the others as on (x7-launch, ua_child_mode)
#   strict   not a plain file, a NUL, 1 MiB or more: nothing in it is trusted
#            by the others (x7-childmode's header); security.c still takes
#            the lines that parse, or follows the link
#   tmp      only a security.tmp that is not whole: security.c drops an
#            unfinished first save, the others read its child= line
#            (x7-childmode's header)
#   copy     an unreadable security beside a whole security.tmp: sec_init puts
#            the copy in its place, the others only read and see the old file
#            until it has (docs/SECURITY.md 2)
#   mount    /boot did not mount: only the frontend reads the marker
#            (docs/SECURITY.md 2, "The marker is the frontend's")
#   badid    an id that is not 1-32 of a-z 0-9 . _ -: x7-childmode --port
#            gives no answer (exit 2), which starts nothing; x7-launch has
#            refused it before (exit 7)
# and the known differences, left for after the release (readers.expected's
# header has the same lines):
#   finding-list    past 4096 entries a list security.c drops the rest
#                   (LIST_MAX), the others read them all: x7-launch can start
#                   a port the frontend hides
#   finding-lookup  the folder cannot be searched: security.c is closed, for
#                   the others there is no file
#   finding-space   \v or \f before the number: security.c's strtol skips it,
#                   for the others the value is no number: child mode
set -u
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
SRC=${X7_SRC:-$REPO/br2-external/package/x7-frontend/src}
. "$REPO/tests/lib/common.sh"
x7_work_init
W=$X7TEST_WORK/agree
rm -rf "$W"
mkdir -p "$W/fe"
OVL=$REPO/br2-external/board/r36sx/overlay
CM=$OVL/usr/libexec/x7-childmode
REMOTE=$REPO/br2-external/package/x7-remote/src
rc=0

# the state, then for each id whether the frontend shows ports/<id>
cat >"$W/reader.c" <<'EOF'
#include <stdio.h>
#include "security.h"
int main(int argc, char **argv)
{
	int i;

	sec_init();
	printf("%s", sec_unreadable() ? "closed" :
	       sec_child_on() ? "child" : "open");
	for (i = 1; i < argc; i++)
		printf(" %d", !sec_unreadable() &&
		       sec_game_visible("ports", argv[i]));
	printf("\n");
	return 0;
}
EOF
# (hooktab.c: the table of hooks, left empty: no devopts.c here)
gcc -std=gnu11 -O1 -Wall -Wextra -Wno-unused-parameter -DX7_HEADLESS \
	-I"$SRC" -o "$W/reader" "$W/reader.c" "$SRC/security.c" \
	"$SRC/hooktab.c" || exit 1
gcc -std=gnu11 -O1 -Wno-unused-function -o "$W/remoted" \
	"$REMOTE/x7-remoted.c" "$REMOTE/inject.c" || exit 1
awk '/^pt_child_allows\(\)/,/^}$/' "$OVL/usr/libexec/x7-launch-port.sh" >"$W/pt.sh"
[ "$(wc -l <"$W/pt.sh")" -ge 3 ] || { echo "FAIL: pt_child_allows not found"; exit 1; }
printf 'usb_shell=on\n' >"$W/devopts"

# the shells, and for each a x7-childmode that runs under it (x7-launch
# starts the helper by its path)
SHELLS=() PATHS=()
add_shell() {	# add_shell <command> <PATH>
	local n=${#SHELLS[@]}

	SHELLS+=("$1")
	PATHS+=("$2")
	printf '#!/bin/sh\nexec %s "%s" "$@"\n' "$1" "$CM" >"$W/cm.$n"
	chmod +x "$W/cm.$n"
}
add_shell "$(command -v sh)" "$PATH"
if command -v dash >/dev/null; then
	add_shell "$(command -v dash)" "$PATH"
fi
if [ -n "$X7_BUSYBOX" ]; then
	mkdir -p "$W/bb"
	for t in awk wc tr; do
		ln -s "$X7_BUSYBOX" "$W/bb/$t"
	done
	add_shell "$X7_BUSYBOX sh" "$W/bb"
else
	x7_no_busybox "the four readers under BusyBox"
fi

SALT=00112233445566778899aabbccddeeff
HASH=$(printf '%064d' 7)
PIN="pin_len=4\npin_iters=1\npin_salt=$SALT\npin_hash=$HASH\n"
HEAD="version=1\n$PIN"
TAIL="boot_lock=1\nlimit_min=0\n"
N=0
GOT=$W/readers.txt
WHY=
IDS=demo	# the port ids asked about
{
	echo "# agree.sh's recorded answers: the file, then a tab before each of"
	echo "#   security.c: closed, child or open"
	echo "#   x7-childmode and x7-remoted: 1 child mode, 0 not"
	echo "#   each port id asked about: shown by security.c / let through by"
	echo "#     x7-launch (which asks only in child mode; E: no answer, not a yes)"
	echo "#   why they differ (agree.sh's WHY), or -"
	echo "# Known differences, to be fixed after the release:"
	echo "#   finding-list: security.c drops a list's entries past 4096, x7-launch reads them all"
	echo "#   finding-lookup: a folder that cannot be searched is closed for security.c, no file for the others"
	echo "#   finding-space: security.c skips a \\v or \\f before the number, for the others it is no number"
} >"$GOT"

# run_one <name> <want security.c|-> <want child mode 0|1|->: the files are in
# $W/case, and once more in $W/fe for the frontend (sec_init renames and
# unlinks)
run_one() {
	local name=$1 wsec=$2 wcm=$3 sec vis cm rd pt n id i ref bad= diff= risk=
	local first= ans ports ids

	N=$((N + 1))
	read -ra ids <<<"$IDS"
	read -r sec vis < <(X7FE_SEC_DIR=$W/fe "$W/reader" "${ids[@]}" 2>/dev/null) ||
		bad="reader died"
	read -ra vis <<<"$vis"
	rd=$("$W/remoted" --gate "$W/devopts" "$W/case/security" 2>/dev/null)
	rd=${rd##*child=}
	for n in "${!SHELLS[@]}"; do
		PATH=${PATHS[$n]} "$W/cm.$n" "$W/case/security" >/dev/null 2>&1
		case $? in 0) cm=1 ;; 1) cm=0 ;; *) cm=E ;; esac
		ports=
		for i in "${!ids[@]}"; do
			id=${ids[$i]}
			# (not split: a shell with its applet is two words)
			# shellcheck disable=SC2086
			PATH=${PATHS[$n]} UA_BOOT=$W/case port=$id CHILDMODE=$W/cm.$n \
				${SHELLS[$n]} -c '. "$1"; pt_child_allows' x "$W/pt.sh" 2>/dev/null
			case $? in 0) pt=1 ;; 1) pt=0 ;; *) pt=E ;; esac
			ports="$ports $id:${vis[$i]}/$pt"
			ref=${vis[$i]}
			if [ "$cm" = 1 ] || [ "$sec" != open ]; then
				[ "$pt" = "$ref" ] || diff=1
			fi
			if [ "$sec" != open ] && [ "$ref" = 0 ] && [ "$pt" = 1 ]; then
				risk="$risk pt_child_allows starts $id (frontend $sec)"
			fi
		done
		[ "$cm" = "$rd" ] || {
			diff=1
			risk="$risk x7-childmode=$cm x7-remoted=$rd"
		}
		[ "$sec" = open ] || [ "$cm" = 1 ] ||
			risk="$risk frontend $sec, x7-childmode=$cm"
		{ [ "$sec" = open ] && [ "$cm" = 0 ]; } ||
			{ [ "$sec" != open ] && [ "$cm" = 1 ]; } || diff=1
		[ "$wsec" = - ] || [ "$sec" = "$wsec" ] ||
			bad="$bad security.c=$sec want $wsec"
		[ "$wcm" = - ] || [ "$cm" = "$wcm" ] ||
			bad="$bad child=$cm want $wcm"
		ans=$(printf '%s\t%s\t%s\t%s' "$sec" "$cm" "$rd" "${ports# }")
		[ "$n" = 0 ] && first=$ans
		[ "$ans" = "$first" ] ||
			bad="$bad ${SHELLS[$n]} says ($ans), ${SHELLS[0]} ($first)"
	done
	# the open way: only what is recorded as such, never by surprise
	case $WHY in
	finding-*|mount) ;;
	*) bad="$bad$risk" ;;
	esac
	if [ -n "$diff" ] && [ -z "$WHY" ]; then
		bad="$bad they differ ($first) and no reason is named"
	elif [ -z "$diff" ] && [ -n "$WHY" ]; then
		bad="$bad they agree ($first), but the reason $WHY is named"
	fi
	printf '%s\t%s\t%s\n' "$name" "$first" "${WHY:--}" >>"$GOT"
	if [ -n "$bad" ]; then
		echo "FAIL: $name:$bad"
		rc=1
	fi
}
fresh() {	# empty $W/case and $W/fe
	chmod -R u+rwx "$W/case" "$W/fe" 2>/dev/null
	rm -rf "$W/case" "$W/fe"
	mkdir -p "$W/case" "$W/fe"
}
row() {	# row <name> <security.c> <child mode> <file, printf %b>
	fresh
	printf '%b' "$4" >"$W/case/security"
	cp "$W/case/security" "$W/fe/security"
	run_one "$1" "$2" "$3"
}
made() {	# made <name> <security.c> <child mode> <commands, run in the folder>
	fresh
	(cd "$W/case" && eval "$4")
	(cd "$W/fe" && eval "$4")
	run_one "$1" "$2" "$3"
}
GOOD="${HEAD}fail=0\nfail_until=0\nchild=1\nmode=block\n${TAIL}block_game=ports/demo\n"
ALLOW="${HEAD}child=1\nmode=allow\n${TAIL}allow_sys=nes\nallow_sys=ports\n"

# what the console writes now: version 2, ending in end=1
GOOD2="version=2\nhas_end=1\n${GOOD#version=1\\n}end=1\n"
ALLOW2="version=2\nhas_end=1\n${ALLOW#version=1\\n}end=1\n"

row "version 2, blocked" child 1 "$GOOD2"
row "version 2, allowed" child 1 "$ALLOW2"
row "version 2, CRLF" child 1 "${GOOD2//\\n/\\r\\n}"
row "version 2 without its end" closed 1 "version=2\nhas_end=1\n${PIN}child=0\nblock_sys=ports\n"
row "version 2 without its end, no PIN" closed 1 "version=2\nhas_end=1\nchild=0\n"
row "version 2 as rc2 saves it again" child 1 "version=2\n${GOOD#version=1\\n}"
row "no PIN and no child= line" closed 1 "version=1\nmode=allow\nallow_sys=ports\n"
row "lines after a NUL" child 1 "${HEAD}child=1\n\0block_sys=ports\n"
row "too big, no PIN" closed 1 "child=1\n$(head -c 1048576 /dev/zero | tr '\0' x)\n"

row "a whole file, blocked" child 1 "$GOOD"
row "a whole file, allowed" child 1 "$ALLOW"
row "CRLF" child 1 "${GOOD//\\n/\\r\\n}"
row "CRLF, child off" open 0 "${HEAD//\\n/\\r\\n}child=0\r\n"
row "mixed: a CRLF line before an LF child=1" child 1 "${HEAD}boot_lock=1\r\nchild=1\n"
row "mixed: CRLF lines before LF ones" child 1 "version=1\n${PIN}child=0\nmode=block\r\nchild=1\nblock_sys=ports\r\n"
row "empty" closed 1 ""
row "one NUL" closed 1 "\0"
row "all NUL" closed 1 "\0\0\0\0\0\0\0\0"
row "a NUL tail" child 1 "${GOOD}\0"
row "a NUL, no PIN" closed 1 "version=1\nchild=0\n\0"
row "no PIN, lists and a limit" open 0 "version=1\nfail=0\nfail_until=0\nchild=0\nmode=allow\n${TAIL}allow_sys=nes\n"
WHY=nopin row "child=1 with no PIN" open 1 "version=1\nchild=1\n"
row "pin_len alone" closed 1 "version=1\npin_len=4\nchild=0\n"
row "a salt, no hash" closed 1 "pin_salt=$SALT\nchild=0\n"
row "a hash, no salt" closed 1 "pin_hash=$HASH\nchild=0\n"
row "a short hash" closed 1 "pin_salt=$SALT\npin_hash=0123abcd\n"
row "a salt that is no hex" closed 1 "pin_salt=${SALT%f}g\npin_hash=$HASH\n"
row "a bad hash before a good one" closed 1 "pin_hash=zz\n${PIN}"
row "child=abc" child 1 "${HEAD}child=abc\n"
row "child overflows" child 1 "${HEAD}child=99999999999999999999\n"
row "pin_iters overflows" child 1 "${HEAD}pin_iters=99999999999999999999\nchild=1\n"
row "other numbers overflow" child 1 "${HEAD}child=1\nfail=99999999999999999999\nfail_until=99999999999999999999\nlimit_min=99999999999999999999\n"
row "a line longer than a name" child 1 "${HEAD}child=1\nblock_game=$(printf '%02000d' 1)\nblock_sys=ports\n"
row "unknown mode, block list" child 1 "${HEAD}child=1\nmode=banana\nblock_sys=ports\n"
row "unknown mode, allow list" child 1 "${HEAD}child=1\nmode=banana\nallow_sys=nes\n"
row "a future version" child 1 "version=999\n${PIN}pin_kdf=new\nshiny=1\nchild=1\nmode=block\n"

# --- the child= line's own grammar, with a PIN so that every reader counts it
row "child=0" open 0 "${HEAD}child=0\n"
row "child=7" child 1 "${HEAD}child=7\n"
row "child=-1" child 1 "${HEAD}child=-1\n"
row "child=+0" open 0 "${HEAD}child=+0\n"
row "child=-0" open 0 "${HEAD}child=-0\n"
row "child=00" open 0 "${HEAD}child=00\n"
row "child=01" child 1 "${HEAD}child=01\n"
row "child=0x1" child 1 "${HEAD}child=0x1\n"
row "child=0.0" child 1 "${HEAD}child=0.0\n"
row "child=0e0" child 1 "${HEAD}child=0e0\n"
row "child=+" child 1 "${HEAD}child=+\n"
row "child=- and a blank" child 1 "${HEAD}child=- \n"
row "child=0 then child=-" child 1 "${HEAD}child=0\nchild=-\n"
row "child=1 then child=+" child 1 "${HEAD}child=1\nchild=+\n"
row "child=+-0" child 1 "${HEAD}child=+-0\n"
row "child=0 # off" child 1 "${HEAD}child=0 # off\n"
row "child==0" child 1 "${HEAD}child==0\n"
row "child=\"0\"" child 1 "${HEAD}child=\"0\"\n"
row "child=off" child 1 "${HEAD}child=off\n"
row "child= (no value)" open 0 "${HEAD}child=\n"
row "child= (blanks)" open 0 "${HEAD}child= \t \n"
row "child (no =)" open 0 "${HEAD}child\n"
row "no child= line" open 0 "${HEAD}mode=block\n"
row "blanks round the 0" open 0 "${HEAD}child= \t0\t \n"
row "blanks round the 1" child 1 "${HEAD}child= \t1\t \n"
row "blanks before the key" child 1 "${HEAD} \tchild=1\n"
row "a blank before the =: child =1" open 0 "${HEAD}child =1\n"
row "child=1, then child =0" child 1 "${HEAD}child=1\nchild =0\n"
row "a tab before the =" open 0 "${HEAD}child\t=1\n"
row "Child=1" open 0 "${HEAD}Child=1\n"
row "xchild=1" open 0 "${HEAD}xchild=1\n"
row "children=1" open 0 "${HEAD}children=1\n"
row "# child=1" open 0 "${HEAD}# child=1\n"
row " # child=1, indented" open 0 "${HEAD} \t# child=1\n"
row "a UTF-8 mark before child=1" open 0 "\0357\0273\0277child=1\n${PIN}"
row "bytes that are no text" child 1 "${HEAD}\0377\0376=\0200\nchild=1\n"
row "a byte over 127 as the value" child 1 "${HEAD}child=\0260\n"
row "no line break at the end" child 1 "${HEAD}child=1"
WHY=finding-space row "child=\\v0" open 1 "${HEAD}child=\00130\n"
WHY=finding-space row "child=\\f0" open 1 "${HEAD}child=\00140\n"

# --- duplicate keys: the last one that parses
row "child=0 then 1" child 1 "${HEAD}child=0\nchild=1\n"
row "child=1 then 0" open 0 "${HEAD}child=1\nchild=0\n"
row "child=1 then no value" child 1 "${HEAD}child=1\nchild=\n"
row "child=1 then abc then 0" open 0 "${HEAD}child=1\nchild=abc\nchild=0\n"
row "child=0 then abc" child 1 "${HEAD}child=0\nchild=abc\n"
row "end=1 then end=0" closed 1 "version=2\nhas_end=1\n${PIN}child=0\nend=1\nend=0\n"
row "end=0 then end=1" open 0 "version=2\nhas_end=1\n${PIN}child=0\nend=0\nend=1\n"
row "end=01" closed 1 "version=2\nhas_end=1\n${PIN}child=0\nend=01\n"
row "end=1 with a blank" closed 1 "version=2\nhas_end=1\n${PIN}child=0\nend=1 \n"
row "has_end=0 still asks for the end" closed 1 "has_end=0\n${PIN}child=0\n"
row "lines after end=1 count" child 1 "version=2\nhas_end=1\n${PIN}child=0\nend=1\nchild=1\n"
row "a good hash before a bad one" closed 1 "${PIN}pin_hash=zz\nchild=0\n"
row "a hash with a blank after it" closed 1 "pin_salt=$SALT\npin_hash=$HASH \nchild=0\n"
row "a hash in capitals" open 0 "pin_salt=${SALT^^}\npin_hash=${HASH%7}F\nchild=0\n"
row "a pin_ key of no kind" closed 1 "pin_=1\nchild=0\n"
row "pin_salt with a blank before the =" closed 1 "pin_salt =$SALT\npin_hash=$HASH\nchild=0\n"

# --- CR
row "child=0, a CR, junk" open 0 "${HEAD}child=0\rjunk\n"
row "child=1, a CR, junk" child 1 "${HEAD}child=1\rjunk\n"
row "a CR before child=1" open 0 "${HEAD}\rchild=1\n"
row "a blank and a CR before child=1" open 0 "${HEAD} \rchild=1\n"
row "a CR inside the key" open 0 "${HEAD}chi\rld=1\n"
row "child=, a CR, 1" open 0 "${HEAD}child=\r1\n"
row "only CR line ends" closed 1 "version=1\rchild=0\r"
row "only CR line ends, child=0 first" open 0 "child=0\rchild=1\r"
row "a CRLF hash" open 0 "pin_salt=$SALT\r\npin_hash=$HASH\r\nchild=0\r\n"

# --- no PIN: security.c has no child mode without one
row "no PIN, child=0" open 0 "version=1\nchild=0\n"
row "no PIN, child= (no value)" open 0 "version=1\nchild=\n"
WHY=nopin row "no PIN, child=1, the port blocked" open 1 "child=1\nblock_game=ports/demo\n"
WHY=nopin row "no PIN, child=abc" open 1 "child=abc\n"

# --- NUL, size
WHY=strict row "a NUL, a PIN and child=0" open 1 "${HEAD}child=0\n\0"
WHY=strict row "a NUL, a PIN, child=1, nothing listed" child 1 "${HEAD}child=1\n\0"
WHY=strict row "a NUL inside child=1" open 1 "${HEAD}ch\0ild=1\n"
big() {	# big <size> <head, printf %b>: the head, then x up to the size
	printf '%b' "$2" >security
	head -c $(($1 - $(wc -c <security))) /dev/zero | tr '\0' x >>security
}
made "1 MiB less a byte, child=0" open 0 'big 1048575 "${HEAD}child=0\n"'
made "1 MiB less a byte, child=1" child 1 'big 1048575 "${HEAD}child=1\n"'
made "1 MiB less a byte, child=1 last" child 1 \
	'big 1048566 "$HEAD"; printf "\nchild=1\n" >>security'
WHY=strict made "1 MiB, child=0" open 1 'big 1048576 "${HEAD}child=0\n"'
WHY=strict made "1 MiB, child=1, nothing listed" child 1 'big 1048576 "${HEAD}child=1\n"'
WHY=strict made "over 1 MiB, child=1 past the bound" open 1 \
	'big 1048580 "$HEAD"; printf "\nchild=1\n" >>security'
made "1 MiB of NULs" closed 1 'head -c 1048576 /dev/zero >security'

# --- not a plain file, not readable, not there
WHOLE="${HEAD}child=0\n${TAIL}"
WHOLE1="${HEAD}child=1\n${TAIL}block_game=ports/demo\n"
put() { printf '%b' "$2" >"$1"; }
made "no file at all" open 0 ':'
made "a folder in its place" closed 1 'mkdir security'
made "a folder in its place, a security.tmp" closed 1 'mkdir security; put security.tmp "child=0\n"'
WHY=strict made "a link to a good file, child=0" open 1 'put real "$WHOLE"; ln -s real security'
WHY=strict made "a link to a good file, child=1, nothing listed" child 1 \
	'put real "${HEAD}child=1\n"; ln -s real security'
WHY=strict made "a link to nothing" open 1 'ln -s gone security'
made "a link to itself" closed 1 'ln -s security security'
if [ "$(id -u)" != 0 ]; then
	made "an unreadable file" closed 1 'put security "$WHOLE"; chmod 000 security'
	made "an unreadable security.tmp alone" closed 1 'put security.tmp "$WHOLE"; chmod 000 security.tmp'
	WHY=finding-lookup made "a folder that cannot be searched, child=1 in it" closed 0 \
		'put security "$WHOLE1"; chmod 000 .'
else
	x7_skip "the unreadable files of agree.sh (root reads everything)"
fi
WHY=mount made "no file, /boot did not mount" closed 0 'echo mount-failed >boot.state'
made "a whole file, child=1, /boot did not mount" child 1 \
	'put security "$WHOLE1"; echo mount-failed >boot.state'

# --- the security.tmp a write left
made "only .tmp, whole, child=0" open 0 'put security.tmp "$WHOLE"'
made "only .tmp, whole, child=1, blocked" child 1 'put security.tmp "$WHOLE1"'
made "only .tmp, version 2, allowed" child 1 'put security.tmp "$ALLOW2"'
made "only .tmp, no PIN, child=0" open 0 'put security.tmp "child=0\n"'
WHY=nopin made "only .tmp, no PIN, child=1" open 1 'put security.tmp "child=1\n"'
made "only .tmp, empty" open 0 ': >security.tmp'
made "only .tmp, cut, child=0" open 0 'put security.tmp "version=2\nhas_end=1\n${PIN}child=0\n"'
WHY=tmp made "only .tmp, cut, child=1" open 1 'put security.tmp "version=2\nhas_end=1\n${PIN}child=1\n"'
WHY=tmp made "only .tmp, a PIN of no hash, child=1" open 1 'put security.tmp "pin_len=4\nchild=1\n"'
WHY=strict made "only .tmp, a NUL, no PIN" open 1 'put security.tmp "child=0\n\0"'
made "only .tmp, a NUL, child=1, blocked" child 1 'put security.tmp "$WHOLE1\0"'
made "only .tmp, a folder" closed 1 'mkdir security.tmp'
WHY=strict made "only .tmp, a link to a good file" open 1 'put real "$WHOLE"; ln -s real security.tmp'
made "both, the file child=0, .tmp child=1" open 0 'put security "$WHOLE"; put security.tmp "$WHOLE1"'
made "both, the file child=1, .tmp child=0" child 1 'put security "$WHOLE1"; put security.tmp "$WHOLE"'
WHY=copy made "an empty file, .tmp whole, child=0" open 1 ': >security; put security.tmp "$WHOLE"'
WHY=copy made "an empty file, .tmp whole, child=1, nothing listed" child 1 \
	': >security; put security.tmp "${HEAD}child=1\n${TAIL}"'
made "an empty file, .tmp cut" closed 1 ': >security; put security.tmp "${HEAD}child=0\n"'

# --- the port lists: child mode on, a PIN, then the lists
BLOCK="${HEAD}child=1\nmode=block\n"
ALLOWS="${HEAD}child=1\nmode=allow\n"
LONG=abcdefghijklmnopqrstuvwxyz012345	# 32, the longest id
IDS="demo demo2 dem d.mo demo.sh 0 1e3 a_b-c.d ports $LONG"
row "block: nothing listed" child 1 "$BLOCK"
row "block: the system" child 1 "${BLOCK}block_sys=ports\n"
row "block: one port" child 1 "${BLOCK}block_game=ports/demo\n"
row "block: an id with a dot is no pattern" child 1 "${BLOCK}block_game=ports/d.mo\n"
row "block: a script's id" child 1 "${BLOCK}block_game=ports/demo.sh\n"
row "block: ids that look like numbers" child 1 "${BLOCK}block_game=ports/1000\nblock_game=ports/00\n"
row "block: number ids" child 1 "${BLOCK}block_game=ports/1e3\nblock_game=ports/0\n"
row "block: the longest id" child 1 "${BLOCK}block_game=ports/$LONG\n"
row "block: a port named ports" child 1 "${BLOCK}block_game=ports/ports\n"
row "block: the allow lists are not read" child 1 "${BLOCK}allow_hide_game=ports/demo\nallow_game=ports/dem\n"
row "allow: nothing listed" child 1 "$ALLOWS"
row "allow: the system" child 1 "${ALLOWS}allow_sys=ports\n"
row "allow: one port" child 1 "${ALLOWS}allow_game=ports/demo\n"
row "allow: ids of all kinds" child 1 "${ALLOWS}allow_game=ports/d.mo\nallow_game=ports/1e3\nallow_game=ports/a_b-c.d\nallow_game=ports/$LONG\n"
row "allow: the system, one hidden" child 1 "${ALLOWS}allow_sys=ports\nallow_hide_game=ports/demo\n"
row "allow: one port, and hidden" child 1 "${ALLOWS}allow_game=ports/demo\nallow_hide_game=ports/demo\n"
row "allow: the block lists are not read" child 1 "${ALLOWS}allow_sys=ports\nblock_sys=ports\nblock_game=ports/demo\n"
row "allow: another system's game" child 1 "${ALLOWS}allow_game=nes/demo\nallow_sys=nes\n"
row "block: a favorite of the child's lets no port through" child 1 "${BLOCK}block_sys=ports\nfav_game=nes/demo\n"
row "allow: a favorite of the child's lets no port through" child 1 "${ALLOWS}fav_game=nes/demo\n"
row "no mode= line" child 1 "${HEAD}child=1\nblock_game=ports/demo\nallow_game=ports/dem\n"
IDS="demo demo2"
row "values with a blank are other values" child 1 "${BLOCK}block_game=ports/demo \nblock_game= ports/demo\nblock_sys=ports \nblock_sys=\tports\n"
row "a blank before the = of a list" child 1 "${BLOCK}block_game =ports/demo\nblock_sys\t=ports\n"
row "blanks before a list's key" child 1 "${BLOCK} \tblock_game=ports/demo\n"
row "a CR ends a list's value" child 1 "${BLOCK}block_game=ports/demo\rjunk\n"
row "values near a match" child 1 "${BLOCK}block_game=ports\nblock_game=ports/\nblock_game=ports/demo/\nblock_game=ports//demo\nblock_game=/ports/demo\nblock_game=ports/demo/x\nblock_game=ports/demo=\nblock_game=demo\nblock_sys=ports/\nblock_sys=ports/demo\nblock_sys=\nblock_game=\n"
row "capitals are other values" child 1 "${BLOCK}block_game=ports/Demo\nblock_game=Ports/demo\nblock_sys=Ports\nBlock_sys=ports\n"
row "a comma does not join values" child 1 "${BLOCK}block_game=ports/demo,ports/demo2\nblock_sys=nes,ports\n"
row "an escape is no escape" child 1 "${BLOCK}block_game=ports/de\\\\155o\n"
row "the same line twice" child 1 "${BLOCK}block_game=ports/demo\nblock_game=ports/demo\n"
row "mode=block then allow" child 1 "${BLOCK}mode=allow\nallow_game=ports/demo\nblock_game=ports/demo\n"
row "mode=allow then banana" child 1 "${ALLOWS}mode=banana\nallow_game=ports/demo\n"
row "mode=allow then no value" child 1 "${ALLOWS}mode=\nallow_game=ports/demo\n"
row "mode=allow with a blank" child 1 "${HEAD}child=1\nmode=allow \nallow_game=ports/demo\n"
row "mode=Allow" child 1 "${HEAD}child=1\nmode=Allow\nallow_game=ports/demo\n"
row "a commented list" child 1 "${BLOCK}#block_sys=ports\n # block_game=ports/demo\n"
row "child=0 with lists" open 0 "${HEAD}child=0\nblock_sys=ports\n"
many() { seq 4096 | sed "s|^|$1=nes/g|"; }	# security.c's LIST_MAX entries
made "4095 others, then the port allowed" child 1 \
	'put security "$ALLOWS"; many allow_game | tail -n +2 >>security; echo allow_game=ports/demo >>security'
WHY=finding-list made "4096 others, then the port allowed" child 1 \
	'put security "$ALLOWS"; many allow_game >>security; echo allow_game=ports/demo >>security'
WHY=finding-list made "4096 others, then the port blocked" child 1 \
	'put security "$BLOCK"; many block_game >>security; echo block_game=ports/demo >>security'
WHY=finding-list made "4096 others, then the port hidden" child 1 \
	'put security "${ALLOWS}allow_sys=ports\n"; many allow_hide_game >>security; echo allow_hide_game=ports/demo >>security'
IDS='demo/x de\155o'
WHY=badid row "ids that are no id" child 1 "${BLOCK}block_game=ports/demo\n"
IDS=demo

# each whole file cut after every line, and in the middle of every line
for name in GOOD ALLOW GOOD_CRLF GOOD2 ALLOW2; do
	text=${name%_CRLF}
	text=${!text}
	[ "$name" = GOOD_CRLF ] && text=${text//\\n/\\r\\n}
	printf '%b' "$text" >"$W/whole"
	size=$(wc -c <"$W/whole")
	off=0
	while IFS= read -r line || [ -n "$line" ]; do
		len=$((${#line} + 1))
		for cut in $((off + len / 2)) $((off + len)); do
			[ "$cut" -le "$size" ] || continue
			fresh
			head -c "$cut" "$W/whole" >"$W/case/security"
			cp "$W/case/security" "$W/fe/security"
			run_one "$name cut at byte $cut" - -
		done
		off=$((off + len))
	done <"$W/whole"
done

# --- x7-childmode --port called wrong, and x7-launch with no helper to ask:
# never a yes (the file here would let the port start)
fresh
printf '%b' "$BLOCK" >"$W/case/security"
status() {	# status <want> <name> <command...>
	local want=$1 name=$2 got

	shift 2
	"$@" >/dev/null 2>&1
	got=$?
	[ "$got" = "$want" ] || {
		echo "FAIL: $name: exit $got, want $want"
		rc=1
	}
}
printf '#!/bin/sh\nexit 2\n' >"$W/cm.broken"
printf '#!/no/such/shell\n' >"$W/cm.noshell"
chmod +x "$W/cm.broken" "$W/cm.noshell"
for n in "${!SHELLS[@]}"; do
	PATH=${PATHS[$n]} status 0 "--port demo" "$W/cm.$n" --port demo "$W/case/security"
	PATH=${PATHS[$n]} status 2 "--port with no id" "$W/cm.$n" --port
	PATH=${PATHS[$n]} status 2 "--port with an empty id" "$W/cm.$n" --port "" "$W/case/security"
	for id in 'de\155o' demo/x ../demo Demo 'de mo' 'demo*' $'demo\n' "${LONG}6"; do
		PATH=${PATHS[$n]} status 2 "--port with the id '$id'" \
			"$W/cm.$n" --port "$id" "$W/case/security"
	done
	PATH=$W/none status 1 "--port with no awk, wc or tr" \
		"$W/cm.$n" --port demo "$W/case/security"
	for cm in cm.none cm.broken cm.noshell; do
		# shellcheck disable=SC2086
		if PATH=${PATHS[$n]} UA_BOOT=$W/case port=demo CHILDMODE=$W/$cm \
			${SHELLS[$n]} -c '. "$1"; pt_child_allows' x "$W/pt.sh" 2>/dev/null; then
			echo "FAIL: ${SHELLS[$n]}: pt_child_allows with $cm lets a port start"
			rc=1
		fi
	done
done

fresh
[ -z "${X7AGREE_RECORD:-}" ] || cp "$GOT" "$X7AGREE_RECORD"
WANT=$HERE/readers.expected
if [ "$(id -u)" = 0 ]; then	# (the rows skipped above)
	grep -vE '^(an unreadable |a folder that cannot be searched)' "$WANT" >"$W/want"
	WANT=$W/want
fi
if ! diff -u "$WANT" "$GOT"; then
	echo "FAIL: not the recorded answers (readers.expected)"
	rc=1
fi

[ $rc = 0 ] && echo "ok: the four readers agree, or differ as recorded ($N files, ${#SHELLS[@]} shells)"
exit $rc

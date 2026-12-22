#!/bin/bash
# agree.sh - one table of bad security files through all four readers of
# /boot/x7game/security:
#   security.c   the frontend: closed (unreadable, the start-up locks), child
#                (child mode) or open
#   x7-childmode the shell's: 1 child mode, 0 not
#   x7-remoted   child_mode(), through --gate
#   x7-launch    pt_child_allows: may the port ports/demo start in child mode
# They agree, or the one that differs is the closed one:
#   - x7-childmode and x7-remoted say the same;
#   - where the frontend is closed or in child mode, they say child mode;
#   - in child mode, pt_child_allows lets through nothing the frontend hides.
#   - where the frontend calls the file unreadable, pt_child_allows lets
#     nothing through.
# run-tests.sh runs this; X7_BUSYBOX adds the shell readers under BusyBox.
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

cat >"$W/reader.c" <<'EOF'
#include <stdio.h>
#include "security.h"
int main(void)
{
	sec_init();
	printf("%s %d\n", sec_unreadable() ? "closed" :
	       sec_child_on() ? "child" : "open",
	       sec_game_visible("ports", "demo"));
	return 0;
}
EOF
# (hooktab.c: the table of hooks, left empty: no devopts.c here)
gcc -std=gnu11 -O1 -Wall -Wextra -Wno-unused-parameter -DX7_HEADLESS \
	-I"$SRC" -o "$W/reader" "$W/reader.c" "$SRC/security.c" \
	"$SRC/hooktab.c" || exit 1
gcc -std=gnu11 -O1 -Wno-unused-function -o "$W/remoted" \
	"$REMOTE/x7-remoted.c" "$REMOTE/inject.c" || exit 1
awk '/^pt_child_allows\(\)/,/^}$/' "$OVL/usr/bin/x7-launch" >"$W/pt.sh"
grep -q awk "$W/pt.sh" || { echo "FAIL: pt_child_allows not found"; exit 1; }
printf 'usb_shell=on\n' >"$W/devopts"

SALT=00112233445566778899aabbccddeeff
HASH=$(printf '%064d' 7)
PIN="pin_len=4\npin_iters=1\npin_salt=$SALT\npin_hash=$HASH\n"
HEAD="version=1\n$PIN"
TAIL="boot_lock=1\nlimit_min=0\n"
F=$W/security
N=0

# run_one <name> <want security.c|-> <want child mode 0|1|->
run_one() {
	local name=$1 wsec=$2 wcm=$3 sec vis cm rd pt sh bad=

	N=$((N + 1))
	rm -rf "$W/fe"
	mkdir -p "$W/fe"
	cp "$F" "$W/fe/security"	# sec_init renames and unlinks
	read -r sec vis < <(X7FE_SEC_DIR=$W/fe "$W/reader" 2>/dev/null) ||
		bad="reader died"
	rd=$("$W/remoted" --gate "$W/devopts" "$F" 2>/dev/null)
	rd=${rd##*child=}
	for sh in sh ${X7_BUSYBOX:+"$X7_BUSYBOX sh"}; do
		$sh "$CM" "$F" >/dev/null 2>&1
		case $? in 0) cm=1 ;; 1) cm=0 ;; *) cm=E ;; esac
		UA_BOOT=$W port=demo $sh -c '. "$1"; pt_child_allows' x "$W/pt.sh"
		case $? in 0) pt=1 ;; *) pt=0 ;; esac
		[ "$cm" = "$rd" ] || bad="$bad x7-childmode=$cm x7-remoted=$rd"
		[ "$sec" = open ] || [ "$cm" = 1 ] ||
			bad="$bad frontend $sec, x7-childmode=$cm"
		[ "$sec" != child ] || [ "$pt" = 0 ] || [ "$vis" = 1 ] ||
			bad="$bad pt_child_allows lets a hidden port start"
		[ "$sec" != closed ] || [ "$pt" = 0 ] ||
			bad="$bad frontend closed, pt_child_allows starts it"
		[ "$wsec" = - ] || [ "$sec" = "$wsec" ] ||
			bad="$bad security.c=$sec want $wsec"
		[ "$wcm" = - ] || [ "$cm" = "$wcm" ] ||
			bad="$bad child=$cm want $wcm"
	done
	if [ -n "$bad" ]; then
		echo "FAIL: $name:$bad"
		rc=1
	fi
}
row() {	# row <name> <security.c> <child mode> <file, printf %b>
	printf '%b' "$4" >"$F"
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
row "child=1 with no PIN" open 1 "version=1\nchild=1\n"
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

# each whole file cut after every line, and in the middle of every line
for text in "$GOOD" "$ALLOW" "${GOOD//\\n/\\r\\n}" "$GOOD2" "$ALLOW2"; do
	printf '%b' "$text" >"$W/whole"
	size=$(wc -c <"$W/whole")
	off=0
	while IFS= read -r line || [ -n "$line" ]; do
		len=$((${#line} + 1))
		for cut in $((off + len / 2)) $((off + len)); do
			[ "$cut" -le "$size" ] || continue
			head -c "$cut" "$W/whole" >"$F"
			run_one "cut at byte $cut of: $text" - -
		done
		off=$((off + len))
	done <"$W/whole"
done

[ $rc = 0 ] && echo "ok: the four readers agree or fail closed ($N files)"
exit $rc

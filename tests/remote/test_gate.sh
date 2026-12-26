#!/bin/bash
# test_gate.sh - the gate's truth table (docs/REMOTE-PLAN.md 4): the
# remote daemon is refused exactly where the USB shell is refused, so the
# table is one list of security-file shapes with three answers for each -
# x7-childmode's, x7-usb-shell's shell_on() and x7-remoted's --gate.
#
# x7-childmode is the one reading of the security file for the shell
# (x7-launch, x7-usb-shell and x7-usb-gadget call it); the table pins its
# value grammar to the frontend's (security.c's take_line/parse_int),
# including child=0 with blanks round it, an empty value, a CR in the
# middle of a line, the 1 MiB bound, a NUL and every fail-closed shape.
# It runs under sh and, when X7_BUSYBOX is set, under BusyBox sh too.
#
# "x7-remoted --gate <devopts> <security>" (the daemon's own readers, in
# C) prints usb_shell=<0|1> child=<0|1>: the same table, with usb_shell the
# devopts switch and child the same answer as x7-childmode's. The daemon is
# compiled from its source here; a build that fails, or a broken --gate,
# fails the suite.
#
# "x7-usb-shell apply" runs from a copy with its paths under the work
# directory (a plain "$SHELL_SCR" apply would read this host's /boot, /run
# and x7-devopts and wake a real x7-remoted): the gate off ends the open
# session and then moves the network, the gate on moves the network and
# leaves the session alone, and both wake x7-remoted (SIGUSR1) - a fake
# daemon compiled for it. No root, no console.
set -u
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
. "$REPO/tests/lib/common.sh"
x7_work_init
W=$X7TEST_WORK/gate
rm -rf "$W"
mkdir -p "$W/run" "$W/bin"
SHELL_SCR=$REPO/br2-external/board/r36sx/overlay/usr/libexec/x7-usb-shell
HELPER=$REPO/br2-external/board/r36sx/overlay/usr/libexec/x7-childmode
INITTAB=$REPO/br2-external/board/r36sx/overlay/etc/inittab
fail=0

ok() { echo "ok: $1"; }
bad() {
	echo "FAIL: $1"
	fail=1
}
# wait_ready <who>: a fake makes $W/ready once its signal handlers are set;
# wait for it, 5 s at most
wait_ready() {
	local i=0

	while [ ! -f "$W/ready" ] && [ $i -lt 100 ]; do
		sleep 0.05
		i=$((i + 1))
	done
	test -f "$W/ready" || bad "$1 did not get ready"
}

# ------------------------------------------------------------- the library

# The gate functions, as the shell runs them: the prologue (SEC, OPTS and
# friends, CHILDMODE) and child_mode/shell_on, by their stable first lines.
# Nothing here runs the shell's main flow.
LIB=$W/lib.sh
{
	awk '/^TTY=/,/^POLL=/' "$SHELL_SCR"
	awk '/^child_mode\(\)/,/^}$/' "$SHELL_SCR"
	awk '/^shell_on\(\)/,/^}$/' "$SHELL_SCR"
} >"$LIB"
# shellcheck source=/dev/null
. "$LIB"
SEC=$W/sec
OPTS=$W/devopts
# the prologue's /usr/libexec/x7-childmode is the console's path
CHILDMODE=$HELPER
test -f "$HELPER" && test -x "$HELPER" || bad "x7-childmode is not where the shell looks for it"

# the helper as this table runs it: the script itself (its #! line), and
# under BusyBox's ash when one is set; FULL also checks shell_on and the
# daemon, which use the script directly
CHILD_RUN=("$CHILDMODE")
FULL=1
WHO="x7-childmode"
cm() {	# the helper's answer as the flag the table speaks: 1 child mode,
	# 0 not, E no answer at all (a shell that could not run it)
	"${CHILD_RUN[@]}" "$SEC" >/dev/null 2>&1
	case $? in
	0) echo 1 ;;
	1) echo 0 ;;
	*) echo E ;;
	esac
}

# the devopts fake: the value file's one line, or a failing check when
# there is no value (a missing file, line or value means off)
mk_devopts() {
	if [ -n "${1:-}" ]; then
		printf '#!/bin/sh\ncat "%s"\n' "$1" >"$OPTS"
	else
		printf '#!/bin/sh\nexit 1\n' >"$OPTS"
	fi
	chmod +x "$OPTS"
}
VAL=$W/devopts-val
# the same switch as a file for the daemon's --gate (it reads devopts
# itself: key=value, usb_shell=on|off)
DVAL=$W/devopts-file
usb_on() {
	printf 'on\n' >"$VAL"
	printf 'usb_shell=on\n' >"$DVAL"
}
usb_off() {
	printf 'off\n' >"$VAL"
	printf 'usb_shell=off\n' >"$DVAL"
}

mksec() { printf '%s\n' "$@" >"$SEC"; }
nosec() { rm -rf "$SEC" "$SEC.tmp"; }

on() { # on <name>: shell_on must allow
	if shell_on; then
		ok "on: $1"
	else
		bad "on: $1"
	fi
}
off() { # off <name>: shell_on must refuse
	if shell_on; then
		bad "off: $1"
	else
		ok "off: $1"
	fi
}

# ------------------------------------------------------- the daemon's --gate
# The daemon's own readers (the daemon), compiled as tests/remote/
# run-tests.sh compiles it.
BIN=$W/x7-remoted
DAEMON_SRC=$REPO/br2-external/package/x7-remote/src
HAVE_DAEMON=0
if gcc -std=gnu11 -Wall -Wextra -Werror -Wno-unused-function -O0 -g \
	-o "$BIN" "$DAEMON_SRC/x7-remoted.c" "$DAEMON_SRC/inject.c" \
	2>"$W/cc.log"; then
	usb_on
	nosec
	if [ "$("$BIN" --gate "$DVAL" "$SEC" 2>/dev/null)" = "usb_shell=1 child=0" ]; then
		HAVE_DAEMON=1
	else
		bad "x7-remoted --gate: '$("$BIN" --gate "$DVAL" "$SEC" 2>&1 | head -n 1)', want 'usb_shell=1 child=0'"
	fi
else
	cat "$W/cc.log"
	bad "x7-remoted does not build, so its --gate table cannot run"
fi

# one security shape: the helper's answer, then shell_on's and the
# daemon's, all against <want> (0 not child mode, 1 child mode). The
# devopts switch is on, so the shell is allowed exactly when child mode is
# off and the daemon prints usb_shell=1.
shape() {	# shape <0|1> <name>
	want=$1
	name=$2
	usb_on
	got=$(cm)
	if [ "$got" = "$want" ]; then
		ok "$WHO: $name (child=$want)"
	else
		bad "$WHO: $name: child=$got, want $want"
	fi
	[ "$FULL" = 1 ] || return 0
	sh_ok=off
	shell_on && sh_ok=on
	if { [ "$want" = 0 ] && [ "$sh_ok" = on ]; } ||
	   { [ "$want" = 1 ] && [ "$sh_ok" = off ]; }; then
		ok "shell_on: $name"
	else
		bad "shell_on: $name: $sh_ok"
	fi
	if [ "$HAVE_DAEMON" = 1 ]; then
		out=$("$BIN" --gate "$DVAL" "$SEC" 2>/dev/null)
		if [ "$out" = "usb_shell=1 child=$want" ]; then
			ok "x7-remoted --gate: $name (child=$want)"
		else
			bad "x7-remoted --gate: $name: '$out', want 'usb_shell=1 child=$want'"
		fi
	fi
}

# ------------------------------------------------- the table's file shapes
table() {
	nosec
	shape 0 "no security file, no security.tmp"
	mksec "child="
	shape 0 "child= (empty: security.c ignores the line, off by default)"
	mksec "child=0"
	shape 0 "child=0"
	printf 'child=0\r\n' >"$SEC"
	shape 0 "child=0, CRLF line ends"
	mksec "version=1"
	shape 1 "no child= line and no PIN (not a written file)"
	: >"$SEC"
	shape 1 "an empty security file (unreadable for the frontend)"
	mksec "pin_len=4" "child=0"
	shape 1 "pin_ lines with no salt and hash"
	mksec "version=2" "has_end=1" "child=0"
	shape 1 "cut short: has_end and no end=1"
	mksec "version=2" "has_end=1" "child=0" "end=1"
	shape 0 "a whole version 2 file"
	mksec "child=1"
	shape 1 "child=1"
	mksec "child=7"
	shape 1 "child=7"
	mksec "child=01"
	shape 1 "child=01"
	mksec "child=-1"
	shape 1 "child=-1"
	mksec "child=abc"
	shape 1 "child=abc (not an integer: fail closed)"
	mksec "child=+"
	shape 1 "child=+ (a sign alone is not an integer: fail closed)"
	mksec "child=-"
	shape 1 "child=- (a sign alone)"
	mksec "child=0" "child=1"
	shape 1 "child=1 after child=0 (the last one wins)"
	mksec "child=1" "child=0"
	shape 0 "child=0 after child=1"
	# the drift the helper removed: the old shell readers took the whole
	# value, so "0 " was child mode here and off in the frontend
	printf 'child=0 \n' >"$SEC"
	shape 0 "child=0 with a trailing blank"
	printf 'child=\t0\t\n' >"$SEC"
	shape 0 "child=, blanks and tabs round the 0"
	mksec "child= 0"
	shape 0 "child= blank then 0"
	mksec "child=+0"
	shape 0 "child=+0"
	mksec "child=00"
	shape 0 "child=00"
	mksec "child=1" "child="
	shape 1 "child= after child=1 (the empty line is ignored, the 1 stands)"
	printf 'child=0\rjunk\n' >"$SEC"
	shape 0 "a CR in the middle of the line (take_line cuts there)"
	printf 'child=1\n  child=0\n' >"$SEC"
	shape 0 "an indented child= counts, and wins"
	mksec "child=0 # off"
	shape 1 "child=0 with a comment (not an integer: fail closed)"
	mksec "child=0" "Child=1"
	shape 0 "Child=1 (the key is child exactly)"
	mksec "child=0" "child =1"
	shape 0 "child =1 (a blank before the = is another key)"
	mksec "child=0" "xchild=1"
	shape 0 "xchild=1"
	mksec "child=0" "# child=1"
	shape 0 "# child=1 (a comment)"
	nosec
	mkdir "$SEC"
	shape 1 "security is a directory (not a plain file)"
	nosec
	printf 'child=0\n' >"$W/real"
	ln -s "$W/real" "$SEC"
	shape 1 "security is a symlink (never trusted, even to a good file)"
	nosec
	ln -s "$W/gone" "$SEC"
	shape 1 "security is a dangling symlink"
	nosec
	printf 'child=0\000junk\n' >"$SEC"
	shape 1 "a NUL in the file (damaged for the frontend)"
	nosec
	{ printf 'child=0\n'; head -c $((1048576 - 9)) /dev/zero | tr '\0' 'x'; } >"$SEC"
	shape 0 "a file just under the frontend's 1 MiB read bound"
	{ printf 'child=1\n'; head -c $((1048576 - 8)) /dev/zero | tr '\0' 'x'; } >"$SEC"
	shape 1 "a file at the 1 MiB bound (child=1 past it is one the frontend never reads)"
	if [ "$(id -u)" != 0 ]; then
		mksec "child=0"
		chmod 000 "$SEC"
		shape 1 "an unreadable security file"
		chmod 644 "$SEC"
	fi
	nosec
	printf 'child=0\n' >"$SEC.tmp"
	shape 0 "no security file, security.tmp says child=0"
	printf 'child=1\n' >"$SEC.tmp"
	shape 1 "security.tmp says child=1"
	printf 'child=xyz\n' >"$SEC.tmp"
	shape 1 "security.tmp unparsable (fail closed)"
	printf 'child=0\n' >"$SEC"
	printf 'child=1\n' >"$SEC.tmp"
	shape 0 "both files: the security file wins, as sec_init reads it"
	rm -f "$SEC"
	rm -rf "$SEC.tmp"
	mkdir "$SEC.tmp"
	shape 1 "security.tmp is a directory (fail closed)"
	rm -rf "$SEC.tmp"
	nosec
}

echo "== the devopts shapes (no security file) =="
mk_devopts "$VAL"
usb_on
nosec
on "usb_shell=on, nothing in child mode's place"
if [ "$HAVE_DAEMON" = 1 ]; then
	out=$("$BIN" --gate "$DVAL" "$SEC" 2>/dev/null)
	[ "$out" = "usb_shell=1 child=0" ] && ok "x7-remoted --gate: usb_shell=on, no security file" ||
		bad "x7-remoted --gate, usb_shell=on: '$out'"
	# "Charge only" for the cable in now (x7-usb-transfer charge): off,
	# whatever the switch says, as x7-devopts has it
	: >"$W/usb-charge"
	out=$(X7R_CHARGE=$W/usb-charge "$BIN" --gate "$DVAL" "$SEC" 2>/dev/null)
	[ "$out" = "usb_shell=0 child=0" ] && ok "x7-remoted --gate: usb_shell=on, but Charge only for this cable" ||
		bad "x7-remoted --gate, Charge only: '$out'"
	rm -f "$W/usb-charge"
fi
usb_off
off "usb_shell=off"
if [ "$HAVE_DAEMON" = 1 ]; then
	out=$("$BIN" --gate "$DVAL" "$SEC" 2>/dev/null)
	[ "$out" = "usb_shell=0 child=0" ] && ok "x7-remoted --gate: usb_shell=off" ||
		bad "x7-remoted --gate, usb_shell=off: '$out'"
fi
rm -f "$VAL" "$DVAL"
off "no devopts value (the check fails)"
if [ "$HAVE_DAEMON" = 1 ]; then
	out=$("$BIN" --gate "$DVAL" "$SEC" 2>/dev/null)
	[ "$out" = "usb_shell=0 child=0" ] && ok "x7-remoted --gate: no devopts file" ||
		bad "x7-remoted --gate, no devopts file: '$out'"
fi
printf 'On\n' >"$VAL"
printf 'usb_shell=On\n' >"$DVAL"
off "On (not the exact word)"
if [ "$HAVE_DAEMON" = 1 ]; then
	out=$("$BIN" --gate "$DVAL" "$SEC" 2>/dev/null)
	[ "$out" = "usb_shell=0 child=0" ] && ok "x7-remoted --gate: usb_shell=On" ||
		bad "x7-remoted --gate, usb_shell=On: '$out'"
fi
mk_devopts ""
off "no devopts executable"
rm -f "$DVAL"
mk_devopts "$VAL"
usb_on

# ------------------------------------ the readers' truth table (devopts/away)
echo "== the gate readers: x7-devopts and x7-remoted agree =="
# The real x7-devopts script with its paths under $W, so its reading of
# usb_shell, usb_connect (unknown fails closed), Charge only and the away
# rule can be held to x7-remoted's C reading on the same states.
RD=$W/rd
RR=$W/rr
XDEV=$W/x7-devopts
# x7-uptime.sh reading a fake /proc/uptime, one copy for each reader's state
uptime_lib() {	# uptime_lib <dir>: the copy's path
	sed "s|/proc/uptime|$1/uptime|g" \
		"$REPO/br2-external/board/r36sx/overlay/usr/libexec/x7-uptime.sh" \
		>"$1.uptime.sh"
	grep -qF -- "$1/uptime" "$1.uptime.sh" ||
		bad "the x7-uptime.sh copy did not take $1/uptime"
	echo "$1.uptime.sh"
}
RD_UP=$(uptime_lib "$RD")
sed -e "s|^FILE=.*|FILE=$RD/devopts|" \
	-e "s|^CHARGE=.*|CHARGE=$RD/usb-charge|" \
	-e "s|^AWAY=.*|AWAY=$RD/usb-charge.away|" \
	-e "s|^BOUND=.*|BOUND=$RD/usb-bound|" \
	-e "s|/usr/libexec/x7-uptime.sh|$RD_UP|g" \
	-e "s|/sys/class/udc|$RD/udc|g" \
	-e "s|/sys/kernel/config|$RD/cfg|g" \
	"$REPO/br2-external/board/r36sx/overlay/usr/libexec/x7-devopts" >"$XDEV"
chmod +x "$XDEV"
grep -q "FILE=$RD/devopts" "$XDEV" && grep -q "CHARGE=$RD/usb-charge" "$XDEV" &&
	grep -qF -- "$RD_UP" "$XDEV" ||
	bad "the x7-devopts reader copy did not take its paths"
NOW=1000000
NOWTXT=10000.00
CASE_NOW=$NOWTXT
CASE_DEVOPS=
CASE_CHARGE=0
CASE_CABLE=configured
CASE_UDC=ci_hdrc.0
CASE_BOUND=
CASE_AWAY=
rd_setup() {	# rd_setup <dir>: the same state for one reader
	local d=$1
	rm -rf "$d"
	mkdir -p "$d/udc/ci_hdrc.0" "$d/cfg/usb_gadget/x7game2"
	if [ -n "$CASE_DEVOPS" ]; then
		printf '%b' "$CASE_DEVOPS" >"$d/devopts"
	fi
	[ "$CASE_CHARGE" = 1 ] && : >"$d/usb-charge"
	if [ -n "$CASE_CABLE" ]; then
		printf '%s\n' "$CASE_CABLE" >"$d/udc/ci_hdrc.0/state"
	fi
	if [ -n "$CASE_UDC" ]; then
		printf '%s\n' "$CASE_UDC" >"$d/cfg/usb_gadget/x7game2/UDC"
	else
		: >"$d/cfg/usb_gadget/x7game2/UDC"
	fi
	if [ -n "$CASE_NOW" ]; then
		printf '%s 0.00\n' "$CASE_NOW" >"$d/uptime"
	fi
	[ -n "$CASE_BOUND" ] && printf '%s\n' "$CASE_BOUND" >"$d/usb-bound"
	[ -n "$CASE_AWAY" ] && printf '%s\n' "$CASE_AWAY" >"$d/usb-charge.away"
	return 0
}

# The third reader of the rule: "x7-usb-transfer unplugged", which the
# frontend runs once the port has read "not attached" for 3 s without a
# break (usbxfer.c unplug_tick). So it asks for one look, not two: a bound
# gadget and "not attached" end Charge only at once, whatever the away stamp
# says, and it leaves that stamp alone otherwise ("charge" removes it before
# it makes a new marker). Run from a copy with its paths under $RT; the USB
# shell it tells is a fake that logs.
RT=$W/rt
XFER=$W/x7-usb-transfer
XTOLD=$W/xfer-told
printf '#!/bin/sh\necho "$*" >>"%s"\n' "$XTOLD" >"$W/bin/fake-usb-shell"
chmod +x "$W/bin/fake-usb-shell"
RT_UP=$(uptime_lib "$RT")
sed -e "s|^CHARGE=.*|CHARGE=$RT/usb-charge|" \
	-e "s|^AWAY=.*|AWAY=$RT/usb-charge.away|" \
	-e "s|^BOUND=.*|BOUND=$RT/usb-bound|" \
	-e "s|^USBSHELL=.*|USBSHELL=$W/bin/fake-usb-shell|" \
	-e "s|/usr/libexec/x7-uptime.sh|$RT_UP|g" \
	-e "s|/sys/class/udc|$RT/udc|g" \
	-e "s|/sys/kernel/config|$RT/cfg|g" \
	"$REPO/br2-external/board/r36sx/overlay/usr/sbin/x7-usb-transfer" >"$XFER"
for w in "CHARGE=$RT/usb-charge" "AWAY=$RT/usb-charge.away" \
	"BOUND=$RT/usb-bound" "USBSHELL=$W/bin/fake-usb-shell" "$RT_UP" \
	"$RT/udc/*/state" "$RT/cfg/usb_gadget/x7game2/UDC"; do
	grep -qF -- "$w" "$XFER" || bad "the x7-usb-transfer reader copy did not take $w"
done
XFER_SHELLS=(sh)
[ -n "$X7_BUSYBOX" ] && XFER_SHELLS+=("$X7_BUSYBOX sh")

# unplugged_case <name> <ends|holds|none>: on the case's state; ends: the
# marker and the stamp go and the shell is told; holds / none (there was no
# marker): nothing changes and nobody is told
unplugged_case() {
	local name=$1 want=$2 sh wch waway got
	local -a run

	case $want in
	ends) wch=0 waway=absent ;;
	holds) wch=1 waway=${CASE_AWAY:-absent} ;;
	none) wch=0 waway=${CASE_AWAY:-absent} ;;
	*)
		bad "unplugged: $name: no expectation '$want'"
		return
		;;
	esac
	if { [ "$want" = none ] && [ "$CASE_CHARGE" = 1 ]; } ||
	   { [ "$want" != none ] && [ "$CASE_CHARGE" != 1 ]; }; then
		bad "unplugged: $name: '$want' does not fit the case's marker"
	fi
	for sh in "${XFER_SHELLS[@]}"; do
		read -ra run <<<"$sh"
		rd_setup "$RT"
		rm -f "$XTOLD"
		"${run[@]}" "$XFER" unplugged >"$W/xfer.out" 2>&1 ||
			bad "unplugged (${run[0]##*/}): $name: exit $?"
		got="charge=$([ -e "$RT/usb-charge" ] && echo 1 || echo 0)"
		got="$got away=$(cat "$RT/usb-charge.away" 2>/dev/null || echo absent)"
		got="$got told=$(cat "$XTOLD" 2>/dev/null || echo nobody)"
		if [ "$got" = "charge=$wch away=$waway told=$([ "$want" = ends ] && echo apply || echo nobody)" ]; then
			ok "unplugged (${run[0]##*/}): $name ($want)"
		else
			bad "unplugged (${run[0]##*/}): $name: $got, want it to be '$want'"
			cat "$W/xfer.out"
		fi
	done
}

readers_case() {	# readers_case <name> <on|off> <charge 0|1> <away: absent|now|keep> <unplugged>
	local name=$1 want=$2 wch=$3 waway=$4 wnum=0 dev rem out
	local c1=0 c2=0 a1=absent a2=absent good=1

	unplugged_case "$name" "${5:-missing}"
	[ "$want" = on ] && wnum=1
	rd_setup "$RD"
	rd_setup "$RR"
	dev=$("$XDEV" usb_shell 2>/dev/null)
	if [ "$HAVE_DAEMON" = 1 ]; then
		out=$(X7R_DEVOPS="$RR/devopts" X7R_CHARGE="$RR/usb-charge" \
			X7R_CHARGE_AWAY="$RR/usb-charge.away" \
			X7R_BOUND="$RR/usb-bound" \
			X7R_UDC="$RR/cfg/usb_gadget/x7game2/UDC" \
			X7R_UDC_STATE="$RR/udc/*/state" \
			X7R_UPTIME="$RR/uptime" \
			X7R_SECURITY="$W/no-such-security" \
			"$BIN" --gate "$RR/devopts" "$W/no-such-security" 2>/dev/null)
		rem=${out%% *}
		rem=${rem#usb_shell=}
	else
		rem=$wnum
	fi
	[ -e "$RD/usb-charge" ] && c1=1
	[ -e "$RR/usb-charge" ] && c2=1
	[ -e "$RD/usb-charge.away" ] && a1=$(cat "$RD/usb-charge.away")
	[ -e "$RR/usb-charge.away" ] && a2=$(cat "$RR/usb-charge.away")
	[ "$dev" = "$want" ] || good=0
	[ "$rem" = "$wnum" ] || good=0
	[ "$dev" = "$( [ "$rem" = 1 ] && echo on || echo off )" ] || good=0
	[ "$c1" = "$wch" ] && [ "$c2" = "$wch" ] || good=0
	case $waway in
	absent) [ "$a1" = absent ] && [ "$a2" = absent ] || good=0 ;;
	now) [ "$a1" = "$NOW" ] && [ "$a2" = "$NOW" ] || good=0 ;;
	keep) [ "$a1" = "$CASE_AWAY" ] && [ "$a2" = "$CASE_AWAY" ] || good=0 ;;
	esac
	if [ $good = 1 ]; then
		ok "readers: $name (usb_shell=$want, charge=$wch, away=$waway)"
	else
		bad "readers: $name: x7-devopts='$dev', x7-remoted='$rem' (want '$want'/'$wnum'); charge $c1/$c2 want $wch; away '$a1'/'$a2' want $waway"
	fi
}
reset_case() {
	CASE_NOW=$NOWTXT
	CASE_DEVOPS=$usb_shell_on
	CASE_CHARGE=0
	CASE_CABLE=configured
	CASE_UDC=ci_hdrc.0
	CASE_BOUND=
	CASE_AWAY=
}
usb_shell_on='usb_shell=on\n'
reset_case
CASE_DEVOPS="usb_shell=on\\nusb_connect=ask\\n"
readers_case "usb_connect=ask follows the switch" on 0 absent none
reset_case
CASE_DEVOPS="usb_shell=on\\nusb_connect=files\\n"
readers_case "usb_connect=files follows the switch" on 0 absent none
reset_case
CASE_DEVOPS="usb_shell=on\\nusb_connect=debug\\n"
readers_case "usb_connect=debug follows the switch" on 0 absent none
reset_case
CASE_DEVOPS="usb_shell=on\\nusb_connect=charge\\n"
readers_case "usb_connect=charge keeps it off" off 0 absent none
reset_case
CASE_DEVOPS="usb_shell=on\\nusb_connect=banana\\n"
readers_case "unknown usb_connect fails closed" off 0 absent none
reset_case
CASE_DEVOPS="usb_shell=on\\nusb_connect=\\n"
readers_case "empty usb_connect fails closed" off 0 absent none
reset_case
CASE_DEVOPS="usb_shell=on\\nusb_connect=ask\\nusb_connect=banana\\n"
readers_case "the last usb_connect line wins (unknown: off)" off 0 absent none
reset_case
CASE_DEVOPS="usb_shell=off\\n"
readers_case "usb_shell=off" off 0 absent none
reset_case
CASE_DEVOPS=
readers_case "no devopts file" off 0 absent none
reset_case
CASE_CHARGE=1
readers_case "Charge only with the cable in" off 1 absent holds
reset_case
CASE_CHARGE=1
CASE_AWAY=$((NOW - 1000))
readers_case "Charge only attached clears an old away stamp" off 1 absent holds
reset_case
CASE_CHARGE=1
CASE_CABLE="not attached"
CASE_UDC=
CASE_BOUND=$((NOW - 400))
readers_case "Charge only, not attached, gadget unbound" off 1 absent holds
reset_case
CASE_CHARGE=1
CASE_CABLE="not attached"
CASE_BOUND=$((NOW - 100))
readers_case "Charge only, gadget bound under 3 s" off 1 absent holds
reset_case
CASE_CHARGE=1
CASE_CABLE="not attached"
CASE_BOUND=$((NOW - 400))
readers_case "Charge only, bound and not attached: first look stamps" off 1 now ends
reset_case
CASE_CHARGE=1
CASE_CABLE="not attached"
CASE_BOUND=$((NOW - 400))
CASE_AWAY=$((NOW - 100))
readers_case "...still inside 3 s" off 1 keep ends
reset_case
CASE_CHARGE=1
CASE_CABLE="not attached"
CASE_BOUND=$((NOW - 400))
CASE_AWAY=$((NOW - 500))
readers_case "an away stamp from before the bind is ignored" off 1 now ends
reset_case
CASE_CHARGE=1
CASE_CABLE="not attached"
CASE_BOUND=$((NOW - 400))
CASE_AWAY=$((NOW + 100))
readers_case "an away stamp ahead of the clock is ignored" off 1 now ends
reset_case
CASE_CHARGE=1
CASE_CABLE="not attached"
CASE_BOUND=$((NOW - 400))
CASE_AWAY=$((NOW - 400))
readers_case "two looks 3 s apart end Charge only" on 0 absent ends
reset_case
CASE_CHARGE=1
CASE_CABLE="not attached"
CASE_BOUND=$((NOW - 400))
CASE_AWAY=$((NOW - 400))
CASE_DEVOPS="usb_shell=on\\nusb_connect=charge\\n"
readers_case "standing charge stays off after the per-cable marker ends" off 0 absent ends
reset_case
CASE_CHARGE=1
CASE_CABLE="not attached"
CASE_BOUND=$((NOW - 400))
CASE_AWAY=$((NOW - 400))
CASE_DEVOPS="usb_shell=off\\n"
readers_case "switch off: no shell" off 0 absent ends
reset_case
CASE_CHARGE=1
CASE_DEVOPS="usb_shell=on\\nusb_connect=ask\\n"
readers_case "per-cable Charge only wins under Ask" off 1 absent holds
reset_case
CASE_CHARGE=1
CASE_DEVOPS="usb_shell=off\\nusb_connect=banana\\n"
readers_case "unknown with the switch off" off 1 absent holds
reset_case
CASE_AWAY=$((NOW - 1000))
readers_case "a stale away stamp without Charge only is cleared" on 0 absent none
# the evidence itself, for all three: what counts as "bound for 3 s" and as
# "not attached"
out_case() {	# Charge only, "not attached", bound long enough; then the change
	reset_case
	CASE_CHARGE=1
	CASE_CABLE="not attached"
	CASE_BOUND=$((NOW - 400))
}
out_case; CASE_BOUND=$((NOW - 300))
readers_case "bound exactly 3 s" off 1 now ends
out_case; CASE_BOUND=$((NOW - 299))
readers_case "bound a hundredth under 3 s" off 1 absent holds
out_case; CASE_BOUND=" $((NOW - 400)) "
readers_case "blanks round the bind's time" off 1 now ends
out_case; CASE_BOUND=$((NOW - 400))$'\r'
readers_case "a CR after the bind's time" off 1 absent holds
out_case; CASE_BOUND=999600x
readers_case "a bind time that is no number" off 1 absent holds
out_case; CASE_BOUND=99999999999999999999
readers_case "a bind time past any clock" off 1 absent holds
out_case; CASE_BOUND=$((NOW + 100))
readers_case "a bind time ahead of the clock" off 1 absent holds
out_case; CASE_BOUND=
readers_case "no bind time at all" off 1 absent holds
out_case; CASE_NOW=
readers_case "no uptime to read" off 1 absent holds
out_case; CASE_CABLE=
readers_case "no port state to read" off 1 absent holds
out_case; CASE_CABLE=suspended
readers_case "the port suspended: no unplug" off 1 absent holds
out_case; CASE_CABLE="not attached"$'\r'
readers_case "a CR after the port's words" off 1 absent holds

echo "== the security shapes (usb_shell=on) =="
table
if [ -n "$X7_BUSYBOX" ]; then
	echo "== the same shapes under $X7_BUSYBOX sh =="
	CHILD_RUN=("$X7_BUSYBOX" sh "$HELPER")
	FULL=0
	WHO="x7-childmode under busybox sh"
	table
	CHILD_RUN=("$CHILDMODE")
	FULL=1
	WHO="x7-childmode"
else
	x7_skip "the table under BusyBox sh: none here (set X7_BUSYBOX)"
fi
nosec

# the helper missing or not runnable (a broken image): no answer is not
# "off", so the shell's child_mode reads it as child mode
CHILDMODE=$W/no-such-x7-childmode
if child_mode; then
	ok "x7-usb-shell: a helper that cannot be run is child mode (fail closed)"
else
	bad "x7-usb-shell: a missing x7-childmode was read as not child mode"
fi
CHILDMODE=$HELPER

# ------------------------------------------------------- apply, for real
echo "== apply: the switch, the session and the network =="
# The script from a copy with its paths under $W, so the fakes above are
# what it reads and the session and network it moves are the test's.
APPLY=$W/x7-usb-shell
sed -e "s|^STATE=.*|STATE=$W/run/x7-usb-shell.state|" \
	-e "s|^PIDFILE=.*|PIDFILE=$W/run/x7-usb-shell.pid|" \
	-e "s|^OPTS=.*|OPTS=$OPTS|" \
	-e "s|^SEC=.*|SEC=$SEC|" \
	-e "s|^CHILDMODE=.*|CHILDMODE=$HELPER|" \
	-e "s|/usr/sbin/x7-usb-gadget|$W/bin/x7-usb-gadget|" \
	"$SHELL_SCR" >"$APPLY"
for w in "STATE=$W/run/x7-usb-shell.state" "PIDFILE=$W/run/x7-usb-shell.pid" \
	"OPTS=$OPTS" "SEC=$SEC" "CHILDMODE=$HELPER" "$W/bin/x7-usb-gadget"; do
	grep -qF -- "$w" "$APPLY" || bad "the apply copy did not take $w"
done
# the gadget's net-sync, logged where the test can see the order
NETLOG=$W/net.log
cat >"$W/bin/x7-usb-gadget" <<EOF
#!/bin/sh
echo "\$*" >> "$NETLOG"
EOF
chmod +x "$W/bin/x7-usb-gadget"

# A process that looks like the shell apply_shell ends: a session leader
# whose cmdline is "/bin/sh -l" and that records the SIGHUP, so the test can
# see the gate's off branch end it before the network function goes.
cat >"$W/fake-shell.c" <<'EOF'
#include <fcntl.h>
#include <signal.h>
#include <stdlib.h>
#include <unistd.h>

static const char *log;

static void on_hup(int s)
{
	int fd;

	(void)s;
	fd = open(log, O_WRONLY | O_APPEND | O_CREAT, 0644);
	if (fd >= 0) {
		if (write(fd, "hup\n", 4) != 4) {
			/* the file is the test's: nothing to do about it */
		}
		close(fd);
	}
	_exit(0);
}

/* the test's own end: no SIGHUP, so nothing is written to its log */
static void on_end(int s)
{
	(void)s;
	_exit(0);
}

int main(int argc, char **argv)
{
	(void)argc;
	(void)argv;
	/* first run: a session of its own, then argv[0] as the shell's */
	if (getpgrp() != getpid()) {
		char *av[] = { "/bin/sh", "-l", NULL };

		if (setsid() < 0 || execv("/proc/self/exe", av) < 0)
			return 1;
		return 1;
	}
	log = getenv("GATE_LOG");
	if (!log || !getenv("GATE_READY"))
		return 1;
	signal(SIGHUP, on_hup);
	signal(SIGTERM, on_end);	/* the test ends it after the check */
	/* both handlers are in place: a signal from now on is caught */
	close(open(getenv("GATE_READY"), O_WRONLY | O_CREAT, 0644));
	for (;;)
		pause();
	return 0;
}
EOF
SHELLFAKE=$W/fake-shell
if gcc -std=gnu11 -Wall -Wextra -Werror -o "$SHELLFAKE" "$W/fake-shell.c"; then
	# a live process, not a zombie (kill -0 says yes to both)
	alive() {
		case "$(sed -n 's/^State:[[:space:]]*//p' "/proc/$1/status" 2>/dev/null)" in
		Z*|'') return 1 ;;
		esac
		return 0
	}
	# reap <pid>: wait up to 2 s, then take it down and wait for that
	reap() {
		local i=0
		while alive "$1" && [ $i -lt 40 ]; do
			sleep 0.05
			i=$((i + 1))
		done
		if alive "$1"; then
			kill -9 "$1" 2>/dev/null
		fi
		wait "$1" 2>/dev/null
	}
	# start_fake: a fake shell in the pid file; sets sl
	start_fake() {
		: >"$NETLOG"
		rm -f "$W/ready"
		GATE_LOG=$NETLOG GATE_READY=$W/ready "$SHELLFAKE" &
		sl=$!
		wait_ready "the fake shell"
		echo "$sl" >"$W/run/x7-usb-shell.pid"
	}
	# gate on: the network goes first, the open session stays
	usb_on
	nosec
	start_fake
	sh "$APPLY" apply >"$W/apply.out" 2>&1
	gate_rc=$?
	if [ $gate_rc = 0 ] && alive "$sl" &&
	   [ "$(cat "$NETLOG")" = "net-sync" ]; then
		ok "apply, gate on: the network function comes back, the session is left alone"
	else
		{ echo "rc $gate_rc, shell alive: $(alive "$sl" && echo yes || echo no)"; cat "$NETLOG"; cat "$W/apply.out"; }
		bad "apply, gate on"
	fi
	kill -TERM "$sl" 2>/dev/null
	reap "$sl"
	# gate off: the session ends (its SIGHUP first), then the network goes
	usb_off
	nosec
	start_fake
	sh "$APPLY" apply >"$W/apply.out" 2>&1
	gate_rc=$?
	reap "$sl"
	if [ $gate_rc = 0 ] && [ "$(cat "$NETLOG")" = "$(printf 'hup\nnet-sync')" ]; then
		ok "apply, gate off: the session is ended, then the network function goes"
	else
		{ echo "rc $gate_rc"; cat "$NETLOG"; cat "$W/apply.out"; }
		bad "apply, gate off"
	fi
	rm -f "$W/run/x7-usb-shell.pid"
else
	bad "the fake session leader build"
fi

echo "== apply: the wake (a fake x7-remoted for it to wake) =="
DAEMON=$W/fake-remoted.c
cat >"$DAEMON" <<'EOF'
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
static void h(int s)
{
	(void)s;
	FILE *f = fopen(getenv("GATE_MARK"), "w");

	if (f) {
		fputs("usr1\n", f);
		fclose(f);
	}
	_exit(0);
}
int main(void)
{
	FILE *f;

	signal(SIGUSR1, h);
	/* the handler is in place: a wake from now on is caught */
	f = fopen(getenv("GATE_READY"), "w");
	if (f)
		fclose(f);
	for (;;)
		pause();
	return 0;
}
EOF
FBIN=$W/x7-remoted-fake
if gcc -std=gnu11 -Wall -Wextra -Werror -o "$FBIN" "$DAEMON"; then
	MARK=$W/mark
	woken() { # woken <name>: apply ran, the mark is there in a moment
		local i=0
		while [ $i -lt 40 ]; do
			[ -f "$MARK" ] && break
			i=$((i + 1))
			sleep 0.05
		done
		if [ -f "$MARK" ]; then
			ok "$1"
		else
			bad "$1"
		fi
	}
	# start_daemon: the fake daemon, waiting for its wake; sets daemon_pid
	start_daemon() {
		rm -f "$MARK" "$W/ready"
		GATE_MARK=$MARK GATE_READY=$W/ready "$FBIN" &
		daemon_pid=$!
		wait_ready "the fake x7-remoted"
	}
	# gate on: the daemon listens, and the wake keeps it so
	usb_on
	nosec
	start_daemon
	sh "$APPLY" apply
	woken "apply, gate on: x7-remoted re-reads the gate"
	kill "$daemon_pid" 2>/dev/null
	wait "$daemon_pid" 2>/dev/null
	# gate off: ending the session ends the remote client with it - the
	# same wake
	usb_off
	nosec
	start_daemon
	sh "$APPLY" apply
	woken "apply, gate off: x7-remoted drops its client"
	kill "$daemon_pid" 2>/dev/null
	wait "$daemon_pid" 2>/dev/null
	# no daemon: the wake says nothing and apply still works
	usb_on
	rm -f "$MARK"
	if out=$(sh "$APPLY" apply 2>&1) && [ -z "$out" ]; then
		ok "apply with no daemon: quiet, exit 0"
	else
		bad "apply with no daemon: exit $? / $out"
	fi
else
	bad "the fake daemon build"
fi
rm -f "$W/run/x7-usb-shell.pid"

echo "== the wiring =="
if grep -qx '::respawn:/usr/libexec/x7-after -q /usr/sbin/x7-remoted' "$INITTAB"; then
	ok "inittab respawns x7-remoted"
else
	bad "inittab has no x7-remoted respawn line"
fi
# the watcher backstop ends the client too (the apply cases cover apply)
if grep -A4 'end_session "\$2"' "$SHELL_SCR" | grep -q remote_wake; then
	ok "the watcher wakes x7-remoted when the session ends"
else
	bad "the watcher does not wake x7-remoted"
fi

echo "== test_gate: $([ "$fail" -eq 0 ] && echo PASS || echo FAIL) =="
exit "$fail"

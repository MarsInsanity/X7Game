#!/bin/bash
# test_gate.sh - the gate's truth table (docs/REMOTE-PLAN.md 4): the
# remote daemon is refused exactly where the root shell is refused, so the
# table is x7-usb-shell's. The shell's own child_mode() and shell_on() run
# here (extracted from the script, the text it is), against fake devopts
# and security files in every fail shape; and "x7-usb-shell apply" wakes
# x7-remoted (SIGUSR1) in both of its branches - a fake daemon compiled
# for it to wake. No root, no console.
set -u
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
. "$REPO/tests/lib/common.sh"
x7_work_init
W=$X7TEST_WORK/gate
rm -rf "$W"
mkdir -p "$W"
SHELL_SCR=$REPO/br2-external/board/r36sx/overlay/usr/libexec/x7-usb-shell
INITTAB=$REPO/br2-external/board/r36sx/overlay/etc/inittab
fail=0

ok() { echo "ok: $1"; }
bad() {
	echo "FAIL: $1"
	fail=1
}

# ------------------------------------------------------------- the library

# The gate functions, as the shell runs them: the prologue (SEC, OPTS and
# friends) and child_mode/shell_on, by their stable first lines. Nothing
# here runs the shell's main flow.
LIB=$W/lib.sh
{
	awk '/^TTY=/,/^POLL=/' "$SHELL_SCR"
	awk '/^# Child mode on/,/^}$/' "$SHELL_SCR"
	awk '/^shell_on\(\)/,/^}$/' "$SHELL_SCR"
} >"$LIB"
# shellcheck source=/dev/null
. "$LIB"
SEC=$W/sec
OPTS=$W/devopts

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

mk_devopts "$VAL"
printf 'on\n' >"$VAL"

echo "== the devopts shapes (no security file) =="
nosec
on "usb_shell=on, nothing in child mode's place"
printf 'off\n' >"$VAL"
off "usb_shell=off"
rm -f "$VAL"
off "no devopts value (the check fails)"
printf 'On\n' >"$VAL"
off "On (not the exact word)"
mk_devopts ""
off "no devopts executable"
mk_devopts "$VAL"
printf 'on\n' >"$VAL"

echo "== the security shapes (usb_shell=on) =="
nosec
on "no security file, no security.tmp"
mksec "child="
on "child= (empty)"
mksec "child=0"
on "child=0"
printf 'child=0\r\n' >"$SEC"
on "child=0, CRLF line ends"
mksec "pin_len=4"
on "no child= line at all"
mksec "child=1"
off "child=1"
mksec "child=7"
off "child=7"
mksec "child=01"
off "child=01"
mksec "child=abc"
off "child=abc (unparsable, fail closed)"
mksec "child=0" "child=1"
off "child=1 after child=0 (the last one wins)"
mksec "child=1" "child=0"
on "child=0 after child=1"
nosec
mkdir "$SEC"
off "security is a directory (not a plain file)"
nosec
printf 'child=0\n' >"$W/real"
ln -s "$W/real" "$SEC"
off "security is a symlink (never trusted, even to a good file)"
nosec
ln -s "$W/gone" "$SEC"
off "security is a dangling symlink"
nosec
mksec_tmp() { printf '%s\n' "$@" >"$SEC.tmp"; }
mksec_tmp "child=0"
on "no security file, security.tmp says child=0"
mksec_tmp "child=1"
off "security.tmp says child=1"
mksec_tmp "child=xyz"
off "security.tmp unparsable (fail closed)"
rm -f "$SEC.tmp"
mkdir "$SEC.tmp"
off "security.tmp is a directory (fail closed)"
rm -rf "$SEC.tmp"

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
	signal(SIGUSR1, h);
	for (;;)
		pause();
	return 0;
}
EOF
BIN=$W/x7-remoted
if gcc -std=gnu11 -Wall -Wextra -Werror -o "$BIN" "$DAEMON"; then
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
	# /run/x7-usb-shell.pid is apply_shell's and not ours to fake: on a
	# host that has one, the apply cases below are skipped whole
	if [ -e /run/x7-usb-shell.pid ]; then
		x7_skip "the apply wake (a /run/x7-usb-shell.pid is here)"
	else
		printf 'on\n' >"$VAL"
		nosec
		# gate on: the daemon listens, and the wake keeps it so
		rm -f "$MARK"
		GATE_MARK=$MARK "$BIN" &
		daemon_pid=$!
		sh "$SHELL_SCR" apply
		woken "apply, gate on: x7-remoted re-reads the gate"
		kill "$daemon_pid" 2>/dev/null
		wait "$daemon_pid" 2>/dev/null
		# gate off: ending the session ends the remote client with
		# it - the same wake
		rm -f "$VAL"
		rm -f "$MARK"
		GATE_MARK=$MARK "$BIN" &
		daemon_pid=$!
		sh "$SHELL_SCR" apply
		woken "apply, gate off: x7-remoted drops its client"
		kill "$daemon_pid" 2>/dev/null
		wait "$daemon_pid" 2>/dev/null
		# no daemon: the wake says nothing and apply still works
		rm -f "$MARK"
		printf 'on\n' >"$VAL"
		if out=$(sh "$SHELL_SCR" apply 2>&1) && [ -z "$out" ]; then
			ok "apply with no daemon: quiet, exit 0"
		else
			bad "apply with no daemon: exit $? / $out"
		fi
	fi
else
	bad "the fake daemon build"
fi

echo "== the wiring =="
if grep -q '^::respawn:/usr/sbin/x7-remoted' "$INITTAB"; then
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

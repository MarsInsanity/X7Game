# shellcheck shell=bash
# Processes a test starts that may not end by themselves (a program that
# hangs on purpose, a start script a bug makes wait for one): each runs in a
# session of its own, and si_end ends all of it with SIGKILL. It is called
# after each case and on every way out of run-tests.sh, so nothing outlives
# the tests, whatever the scripts under test do. Sourced by launch-matrix.sh
# and recovery.sh.
SI_PIDS=

si_start() {	# si_start <command...>: in the background; its pid in SI_PID
	# (a background job leads no process group: setsid does not fork)
	setsid "$@" &
	SI_PID=$!
	SI_PIDS="$SI_PIDS $SI_PID"
	disown "$SI_PID"	# (bash reports no kill of it)
}

si_run() {	# si_run <seconds> <command...>: its status; 124: still running then
	local s=$1 p st
	shift
	# (only the command gets timeout's signals; the rest is si_end's)
	setsid timeout --foreground -k 2 "$s" "$@" &
	p=$!
	SI_PID=$p
	SI_PIDS="$SI_PIDS $p"
	wait "$p" 2>/dev/null
	st=$?
	[ "$st" != 137 ] || st=124
	return "$st"
}

si_settle() {	# waits (5 s at most) for what si_run's command left at work
	local i=0
	while kill -0 -- "-$SI_PID" 2>/dev/null && [ $i -lt 100 ]; do sleep 0.05; i=$((i + 1)); done
}

# si_left <text>: "pid command line" of the processes with <text> in it
si_left() {
	local f
	printf '%s' "$1" > "$WORK/si.text"
	for f in $(grep -laFf "$WORK/si.text" /proc/[0-9]*/cmdline 2>/dev/null); do
		printf '%s %s\n' "$(cut -d/ -f3 <<< "$f")" "$({ tr '\0' ' ' < "$f"; } 2>/dev/null)"
	done
}

# si_end <folder>: ends them all; then nothing with <folder> in its command
# line may be left: what is, is named, ended as well, and 1 returned
si_end() {
	local p i=0 left
	for p in $SI_PIDS; do kill -KILL -- "-$p" 2>/dev/null; done
	SI_PIDS=
	while left=$(si_left "$1"); [ -n "$left" ] && [ $i -lt 40 ]; do
		sleep 0.05
		i=$((i + 1))
	done
	[ -n "$left" ] || return 0
	echo "left running: $left"
	while read -r p _; do kill -KILL "$p" 2>/dev/null; done <<< "$left"
	return 1
}

# on the way out: before the trap run-tests.sh has (it removes the folder)
si_trap() {
	eval "set -- $(trap -p EXIT)"
	trap "si_end \"\$WORK/\"; ${3:-:}" EXIT
}
[ -n "${SI_TRAP:-}" ] || si_trap
SI_TRAP=1

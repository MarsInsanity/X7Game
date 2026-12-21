#!/bin/sh
# X7 Game: the "one run at a time" folder lock, shared by x7-update,
# x7-datarepair and x7-usb-transfer's transfer check (x7-bench carries its
# own copy of the same protocol: it has to work when this folder is missing,
# and its watchdog needs the lock's name only).
#
# The lock is a folder in /run (RAM, so a restart clears it) holding the
# owner's pid. A folder left behind by a run that was killed is taken over.
# Renaming a folder is one atomic step, so of two runs that both find the
# same stale lock only one takes it over, and a run that moved a folder that
# turns out to be a live owner's fresh lock puts it back.
#
#   x7_lock_take DIR NAMES  0 taken, 1 another run matching NAMES is running
#                           (NAMES is an extended regex of program names, e.g.
#                           x7-update or x7-datarepair|x7-usb-transfer; matched
#                           exactly against the argv0 base name or, under a
#                           shell interpreter, the script's base name)
#   x7_lock_drop DIR        give the lock back, only if this shell owns it
#
# (`$$` in a subshell is the parent's pid, as the pid file wants; a folder
# owned by another process, or whose owner already gave it back, is never
# removed by x7_lock_drop.)
LOCK_TRIES=3

# _x7l_owner PID NAMES: true when PID is alive and it is one of NAMES (the
# process's own argv0 base name, or the script's base name when a shell runs
# it, including BusyBox's "sh SCRIPT"). Arguments that merely contain a name
# (vi /usr/sbin/x7-usb-transfer, sh -c '...; :' x7-update) do not count.
_x7l_owner() {
	kill -0 "$1" 2>/dev/null || return 1
	tr '\0' '\n' < "/proc/$1/cmdline" 2>/dev/null |
	{
		IFS= read -r _x7l_a0 || exit 1
		IFS= read -r _x7l_a1 || _x7l_a1=
		IFS= read -r _x7l_a2 || _x7l_a2=
		_x7l_a0=${_x7l_a0##*/}
		printf '%s\n' "$_x7l_a0" | grep -Eqx "$2" && exit 0
		case "$_x7l_a0" in
		sh|dash|ash|bash|busybox)
			case "$_x7l_a1" in
			sh|dash|ash|bash) _x7l_script=$_x7l_a2 ;;
			-c|'')	exit 1 ;;
			*)	_x7l_script=$_x7l_a1 ;;
			esac
			_x7l_script=${_x7l_script##*/}
			printf '%s\n' "$_x7l_script" | grep -Eqx "$2"
			exit $?
			;;
		esac
		exit 1
	}
}

x7_lock_take() {
	_x7l=0
	while test $_x7l -lt $LOCK_TRIES; do
		_x7l=$((_x7l + 1))
		if mkdir "$1" 2>/dev/null; then
			echo $$ > "$1/pid"
			return 0
		fi
		_x7l_own=$(cat "$1/pid" 2>/dev/null)
		if test -z "$_x7l_own"; then
			# just made, its pid not written yet: look once more
			sleep 1
			_x7l_own=$(cat "$1/pid" 2>/dev/null)
		fi
		case "$_x7l_own" in
		''|*[!0-9]*) ;;
		*)
			# alive and one of the programs that may own this lock: a pid
			# another program has used since (after a kill) does not hold it
			if _x7l_owner "$_x7l_own" "$2"; then
				return 1
			fi
			;;
		esac
		# stale (or not yet anyone's): claim it by moving it away, and
		# look again. A folder whose pid is not the one seen above is
		# someone's fresh lock, given back.
		if mv "$1" "$1.old.$$" 2>/dev/null; then
			if test "$(cat "$1.old.$$/pid" 2>/dev/null)" = "$_x7l_own"; then
				rm -rf "$1.old.$$"
			else
				if test -e "$1"; then
					rm -rf "$1.old.$$"
				else
					mv "$1.old.$$" "$1" 2>/dev/null
				fi
				return 1
			fi
		fi
	done
	return 1
}

# Only this process's own lock is removed. Callers may drop a lock they
# tried to take beside another owner (x7-usb-transfer's two locks, an
# x7-update exit trap after a refused take): the pid in the folder decides.
x7_lock_drop() {
	test -d "$1" || return 0
	test "$(cat "$1/pid" 2>/dev/null)" = "$$" || return 0
	rm -rf "$1"
	return 0
}

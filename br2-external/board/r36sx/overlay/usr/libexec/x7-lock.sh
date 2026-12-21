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
#                           x7-update or x7-datarepair|x7-usb-transfer)
#   x7_lock_drop DIR        give the lock back, only if this shell owns it
#
# (`$$` in a subshell is the parent's pid, as the pid file wants; a folder
# owned by another process, or whose owner already gave it back, is never
# removed by x7_lock_drop.)
LOCK_TRIES=3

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
			if kill -0 "$_x7l_own" 2>/dev/null &&
			   tr '\0' ' ' < "/proc/$_x7l_own/cmdline" 2>/dev/null |
			   grep -Eq "$2"; then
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

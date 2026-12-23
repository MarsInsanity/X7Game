#!/bin/sh
# X7 Game: THE rule for the running app's pid file, for x7-launch and
# S90x7games. x7-hwmon's app_pid_live() and launch.c's app_running() are
# the same rule in C, x7-bench keeps a copy of its own, and tests/parsers
# holds all five to one table: change them together.
#
# The file holds x7-launch's pid, which becomes x7-sandbox's (it stays as
# the waiting parent, also for a root app). It can outlive a crash, and the
# number can belong to another process by now: only a live x7-sandbox
# counts - or a process of the app's own, under /share/apps, which is what
# x7-sandbox puts there when x7-launch was a process group leader and its
# child had to start the session (own_session()).
#
# Source it in a subshell, $(. x7-apppid.sh && x7_app_pid "$p"): a file cut
# short can end the shell that reads it. No "yes" and no "no" is no answer,
# and the caller decides what is safe then.

# x7_app_pid <what the caller read from the file>: says yes or no
x7_app_pid() {
	case "$1" in
	''|*[!0-9]*) echo no; return ;;
	esac
	test "$1" -gt 1 || { echo no; return; }
	case $(tr '\0' '\n' < "/proc/$1/cmdline" 2>/dev/null | head -n 1) in
	*/x7-sandbox|/share/apps/*) echo yes ;;
	*) echo no ;;
	esac
}

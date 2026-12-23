# tests/lib/common.sh - what every suite needs, in one place. Sourced (bash),
# never run alone:
#
#   . "$(dirname "${BASH_SOURCE[0]}")/../lib/common.sh"
#
#   x7_work_init      X7TEST_WORK: tests/run.sh's, or a mktemp of its own
#                     (removed at exit unless X7TEST_KEEP=1); sets
#                     X7_MADE_WORK=1 when it made it. A script with a trap
#                     of its own sets X7_WORK_NO_TRAP=1 first and removes it
#                     itself (frontend/common.sh does)
#   X7_JOBS           parallel compiles (X7TEST_JOBS, default: the CPUs)
#   have_mips         the MIPS cross compiler is here
#   X7_BUSYBOX        a BusyBox binary to run the console's shell with, or
#                     empty: $X7_BUSYBOX, else busybox on the PATH, else
#                     /tmp/bbx/usr/bin/busybox; never one that runs its
#                     own applets before the PATH (X7_BUSYBOX_IGNORED, and
#                     a SKIP line, then)
#   x7_no_busybox <what>  the SKIP line of a BusyBox pass with none to use
#   x7_skip <why>     says "SKIP: <why>" (tests/run.sh lists every skip, and
#                     fails on one it does not allow with X7TEST_STRICT=1)
#   x7_pcompile <log> <cmd prefix...> -- <files...>
#                     compiles each file with "<cmd prefix> -c -o <obj> <file>"
#                     in parallel (X7_JOBS); objects under X7_OBJDIR (set by
#                     the caller); the compiler output of all of them in
#                     <log>; status 1 when any failed

X7_LIB=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
X7_REPO=$(cd "$X7_LIB/../.." && pwd)
# the C files more than one package compiles (br2-external/common), which a
# copy of a package's src does not have beside it
X7_COMMON_DIR=${X7_COMMON_DIR:-$X7_REPO/br2-external/common}

X7_JOBS=${X7TEST_JOBS:-$(nproc 2>/dev/null || echo 1)}

x7_work_init() {
	X7_MADE_WORK=0
	[ -n "${X7TEST_WORK:-}" ] && return 0
	X7TEST_WORK=$(mktemp -d "${TMPDIR:-/tmp}/x7tests.XXXXXX")
	export X7TEST_WORK
	X7_MADE_WORK=1
	if [ "${X7TEST_KEEP:-0}" = 1 ]; then
		echo "work dir kept: $X7TEST_WORK"
	elif [ "${X7_WORK_NO_TRAP:-0}" != 1 ]; then
		# shellcheck disable=SC2064 # the path, now
		trap "rm -rf '$X7TEST_WORK'" EXIT
	fi
}

have_mips() {
	command -v mipsel-linux-gnu-gcc >/dev/null 2>&1
}

# x7_busybox_follows_path <busybox>: 0 when its sh runs a command found
# first on the PATH. The console's BusyBox (and Ubuntu's plain "busybox")
# does; one built with FEATURE_SH_STANDALONE (Ubuntu's busybox-static)
# runs its own applets first - mount, umount, date, usleep, pidof, uname,
# dd, df, sync, reboot, poweroff, dmesg ... - so the tests' stubs of those
# would never be called and a test could pass on the real command
x7_busybox_follows_path() {
	local d r
	d=$(mktemp -d) || return 1
	printf '#!/bin/sh\necho stub\n' >"$d/uname"
	chmod +x "$d/uname"
	r=$(cd / && env -i PATH="$d:/usr/bin:/bin" "$1" sh -c uname 2>&1)
	rm -rf "$d"
	[ "$r" = stub ]
}

# X7_BUSYBOX_IGNORED: a BusyBox found but not used (it ignores the PATH);
# set once, the suites a run starts do not look again
if [ -z "${X7_BUSYBOX:-}" ] && [ -z "${X7_BUSYBOX_IGNORED:-}" ]; then
	X7_BUSYBOX=$(command -v busybox 2>/dev/null)
	if [ -z "$X7_BUSYBOX" ] && [ -x /tmp/bbx/usr/bin/busybox ]; then
		X7_BUSYBOX=/tmp/bbx/usr/bin/busybox
	fi
fi
if [ -n "${X7_BUSYBOX:-}" ] && ! x7_busybox_follows_path "$X7_BUSYBOX"; then
	echo "SKIP: the BusyBox passes: $X7_BUSYBOX runs its own applets before the PATH (FEATURE_SH_STANDALONE, e.g. Ubuntu's busybox-static), so the tests' stubs would be bypassed; use the plain busybox package (apt install busybox), or X7_BUSYBOX"
	X7_BUSYBOX_IGNORED=$X7_BUSYBOX
	X7_BUSYBOX=
fi
X7_BUSYBOX=${X7_BUSYBOX:-}
X7_BUSYBOX_IGNORED=${X7_BUSYBOX_IGNORED:-}
export X7_BUSYBOX X7_BUSYBOX_IGNORED

# x7_no_busybox <what>: the skip line of a BusyBox pass that cannot run
x7_no_busybox() {
	if [ -n "$X7_BUSYBOX_IGNORED" ]; then
		x7_skip "$* ($X7_BUSYBOX_IGNORED ignores the PATH: use the plain busybox package)"
	else
		x7_skip "$* (no busybox: set X7_BUSYBOX)"
	fi
}

x7_skip() {
	echo "SKIP: $*"
}

x7_pcompile() {
	local log=$1 n=0 f
	shift
	local pre=()
	while [ $# -gt 0 ] && [ "$1" != -- ]; do
		pre+=("$1")
		shift
	done
	shift
	: >"$log"
	mkdir -p "$X7_OBJDIR"
	rm -f "$X7_OBJDIR"/.*.msg "$X7_OBJDIR/.failed"
	# one job per file, at most X7_JOBS at a time; each writes its own
	# messages, joined in the order of the files
	for f in "$@"; do
		n=$((n + 1))
		while [ "$(jobs -rp | wc -l)" -ge "$X7_JOBS" ]; do
			wait -n
		done
		(
			"${pre[@]}" -c -o "$X7_OBJDIR/$(basename "$f" .c).o" "$f" \
				>"$X7_OBJDIR/.$(printf %04d $n).msg" 2>&1 ||
				echo "$f" >>"$X7_OBJDIR/.failed"
		) &
	done
	wait
	cat "$X7_OBJDIR"/.*.msg >>"$log" 2>/dev/null
	rm -f "$X7_OBJDIR"/.*.msg
	if [ -e "$X7_OBJDIR/.failed" ]; then
		rm -f "$X7_OBJDIR/.failed"
		return 1
	fi
	return 0
}

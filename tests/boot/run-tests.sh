#!/bin/bash
# The boot, update and storage scripts (S00x7boot, S01x7power, S05x7data,
# S07x7kexec, x7-update, x7-datarepair, x7-bugreport, x7-usb-shell, x7-launch's root
# fingerprint) and x7-datapart, in dry runs on a fake card: each script is
# copied with its absolute paths moved under a work directory, and the
# commands that would touch a real card or the machine (dd, mount, umount,
# fsck.fat, mkfs.exfat, reboot, poweroff, df...) are stubs that log what
# they were asked to do. Every test runs under sh, dash and BusyBox ash
# (with BusyBox's own applets, as on the console) when they are at hand.
#
#   tests/boot/run-tests.sh
#   X7BOOT_ROOT=<tree>  test another checkout's scripts (a tree holding
#                       br2-external/...; to see that a test fails without
#                       its fix, point it at the previous commit's files)
#   X7_BUSYBOX=<path>   the busybox binary (default: /tmp/bbx/busybox, then
#                       busybox on PATH)
set -u
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
ROOT=${X7BOOT_ROOT:-$REPO}
OVL=$ROOT/br2-external/board/r36sx/overlay
DATAPART_SRC=$ROOT/br2-external/package/x7-hwmon/src/x7-datapart.c
MKUPDATE=$REPO/br2-external/board/r36sx/mkupdate.py
BOARD_FILES=$ROOT/br2-external/board/r36sx/board-files
if [ -z "${X7TEST_WORK:-}" ]; then
	X7TEST_WORK=$(mktemp -d "${TMPDIR:-/tmp}/x7tests.XXXXXX")
	export X7TEST_WORK
	[ "${X7TEST_KEEP:-0}" = 1 ] || trap 'rm -rf "$X7TEST_WORK"' EXIT
fi
# (not ".../boot": the checks look for /boot in logged paths)
WORK=$X7TEST_WORK/initscripts
rm -rf "$WORK"
mkdir -p "$WORK"
rc=0
pass=0
failn=0
ok() { pass=$((pass + 1)); echo "ok   [$SHN] $*"; }
bad() { failn=$((failn + 1)); rc=1; echo "FAIL [$SHN] $*"; }
check() {	# check <name> <command...>
	local name=$1
	shift
	if "$@"; then ok "$name"; else bad "$name"; fi
}

# --- the host build of x7-datapart --------------------------------------------
SHN=build
if gcc -std=gnu11 -Wall -Wextra -O2 -o "$WORK/x7-datapart" "$DATAPART_SRC" 2> "$WORK/dp.err" &&
   ! [ -s "$WORK/dp.err" ]; then
	ok "x7-datapart builds without warnings"
else
	cat "$WORK/dp.err"
	bad "x7-datapart build"
fi
if command -v mipsel-linux-gnu-gcc > /dev/null; then
	if mipsel-linux-gnu-gcc -std=gnu11 -Wall -Wextra -O2 -c -o "$WORK/dp-mips.o" \
		"$DATAPART_SRC" 2> "$WORK/dpm.err" && ! [ -s "$WORK/dpm.err" ]; then
		ok "x7-datapart cross-compiles for MIPS without warnings"
	else
		cat "$WORK/dpm.err"
		bad "x7-datapart MIPS build"
	fi
fi
# x7-hwmon for the boot page's battery line (--battery-percent)
HWMON_SRC=$ROOT/br2-external/package/x7-hwmon/src
if gcc -std=gnu11 -O2 -I"$ROOT/br2-external/common" -o "$WORK/x7-hwmon" \
	"$HWMON_SRC"/*hwmon*.c "$ROOT/br2-external/common/x7emu.c" 2> "$WORK/hw.err"; then
	ok "x7-hwmon builds (for the boot page)"
else
	cat "$WORK/hw.err"
	bad "x7-hwmon build"
fi
# x7-portcfg for x7-launch --port (the ports' dry runs)
PORTCFG_SRC=$ROOT/br2-external/package/x7-sandbox/src/x7-portcfg.c
if gcc -std=gnu11 -O2 -DX7P_NO_DROP -o "$WORK/x7-portcfg" "$PORTCFG_SRC" 2> "$WORK/pc.err"; then
	ok "x7-portcfg builds (for x7-launch --port)"
else
	cat "$WORK/pc.err"
	bad "x7-portcfg build"
fi

# a pread() that fails from a byte offset on: the probe must not mistake an
# unreadable card for an empty one (the tests below use it through LD_PRELOAD)
if gcc -shared -fPIC -x c -o "$WORK/failread.so" - 2> "$WORK/failread.err" <<'EOF'
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <stdlib.h>
#include <sys/types.h>
#include <unistd.h>

static int fails(off_t off)
{
	const char *s = getenv("X7_TEST_PREAD_FAIL_FROM");

	if (!s || !*s)
		return 0;
	return (long long)off >= strtoll(s, NULL, 0);
}

ssize_t pread(int fd, void *buf, size_t n, off_t off)
{
	static ssize_t (*real)(int, void *, size_t, off_t);

	if (!real)
		real = (ssize_t (*)(int, void *, size_t, off_t))dlsym(RTLD_NEXT, "pread");
	if (fails(off)) {
		errno = EIO;
		return -1;
	}
	return real(fd, buf, n, off);
}

ssize_t pread64(int fd, void *buf, size_t n, off_t off)
{
	static ssize_t (*real)(int, void *, size_t, off_t);

	if (!real)
		real = (ssize_t (*)(int, void *, size_t, off_t))dlsym(RTLD_NEXT, "pread64");
	if (fails(off)) {
		errno = EIO;
		return -1;
	}
	return real(fd, buf, n, off);
}
EOF
then
	ok "the read-error test hook builds"
	FAILREAD=$WORK/failread.so
else
	cat "$WORK/failread.err"
	bad "the read-error test hook build"
	FAILREAD=
fi

# a game or an app as the power-off path sees it, named after the binary it
# is copied to (pidof matches the process name): "term" dies on SIGTERM (a
# game whose save went through), "ignore" stays alive (a hung one),
# "ignorechild" keeps a fork of itself in its process group, so a group
# kill can be seen reaching past the one pid S90 knows, "late" ignores
# SIGTERM and leaves by itself after a few seconds (a save that takes a
# while), and "frontend" is the screen: on SIGTERM it writes its two files
# (the marker, and a line in the event log) and exits, as the real one's
# exit flush does
if gcc -std=gnu11 -Wall -Wextra -O2 -x c -o "$WORK/x7-fakegame" - 2> "$WORK/fakegame.err" <<'EOF'
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static volatile sig_atomic_t stop;

static void on_stop(int sig)
{
	(void)sig;
	stop = 1;
}

int main(int argc, char **argv)
{
	const char *m = argc > 1 ? argv[1] : "term";

	if (strcmp(m, "frontend") == 0) {
		const char *mark = getenv("X7TEST_FRONT_MARK");
		const char *ev = getenv("X7TEST_FRONT_EV");
		FILE *f;

		signal(SIGTERM, on_stop);
		while (!stop)
			pause();
		if (mark && (f = fopen(mark, "w")) != NULL) {
			fputs("flushed\n", f);
			fclose(f);
		}
		if (ev && (f = fopen(ev, "a")) != NULL) {
			fputs("frontend-flushed\n", f);
			fclose(f);
		}
		return 0;
	}
	if (strcmp(m, "remote") == 0) {
		/* x7-remoted: on SIGUSR1 (the USB shell's remote_wake) leave a
		 * marker, so the /proc fallback can be seen without pkill. */
		const char *mark = getenv("X7TEST_REMOTE_MARK");
		FILE *f;

		signal(SIGUSR1, on_stop);
		while (!stop)
			pause();
		if (mark && (f = fopen(mark, "w")) != NULL) {
			fputs("woke\n", f);
			fclose(f);
		}
		return 0;
	}
	if (strcmp(m, "stopself") == 0) {
		/* a frontend SIGSTOPped by x7-bench: SIGTERM alone stays pending;
		 * only after SIGCONT does it run its exit flush. */
		const char *mark = getenv("X7TEST_FRONT_MARK");
		FILE *f;

		signal(SIGTERM, on_stop);
		puts("stopping");
		fflush(stdout);
		raise(SIGSTOP);
		while (!stop)
			pause();
		if (mark && (f = fopen(mark, "w")) != NULL) {
			fputs("flushed\n", f);
			fclose(f);
		}
		return 0;
	}
	if (strcmp(m, "app") == 0) {
		/* a user app started from the USB shell: x7-launch's
		 * own_session() wrote this process's pid to x7-app.pid before
		 * exec'ing the entry. It leaves a marker only on SIGTERM, so a
		 * test can tell that signal from a later SIGKILL. */
		const char *mark = getenv("X7TEST_APP_MARK");
		FILE *f;

		signal(SIGTERM, on_stop);
		while (!stop)
			pause();
		if (mark && (f = fopen(mark, "w")) != NULL) {
			fputs("sigterm\n", f);
			fclose(f);
		}
		return 0;
	}
	if (strcmp(m, "late") == 0) {
		/* a slow save: the SIGTERM is taken, the work goes on. Long
		 * enough for a loop without its sleep to finish (it would
		 * still see the game and kill it), short enough for the one
		 * with a sleep to see it gone before the 5 s are up. */
		signal(SIGTERM, SIG_IGN);
		usleep(4500000);
		return 0;
	}
	if (m[0] == 'i') {
		signal(SIGTERM, SIG_IGN);
		if (strstr(m, "child")) {
			pid_t p;
			do
				p = fork();
			while (p == -1);
			if (p > 0)
				signal(SIGCHLD, SIG_IGN);	/* the child waits for the kill too */
		}
	} else {
		/* a double fork leaves the reaping to init: the pid is gone
		 * from /proc at once, as a reaped game is on the console */
		pid_t p = fork();
		if (p == -1)
			return 1;
		if (p)
			return 0;
	}
	for (;;)
		pause();
}
EOF
then
	ok "the power-off fake game builds"
	FAKEGAME=$WORK/x7-fakegame
else
	cat "$WORK/fakegame.err"
	bad "the power-off fake game build"
	FAKEGAME=
fi

# --- the shells ---------------------------------------------------------------
BB=${X7_BUSYBOX:-/tmp/bbx/busybox}
[ -x "$BB" ] || BB=$(command -v busybox || true)
# A BusyBox built with FEATURE_SH_STANDALONE (Ubuntu's busybox-static) runs
# its own applets before anything on PATH, so the stubs would never be
# called; the console's (Buildroot's default) and Ubuntu's plain "busybox"
# package look on PATH first.
if [ -n "$BB" ]; then
	mkdir -p "$WORK/bbprobe"
	printf '#!/bin/sh\necho stub\n' > "$WORK/bbprobe/uname"
	chmod +x "$WORK/bbprobe/uname"
	if [ "$(cd / && env -i PATH="$WORK/bbprobe:/usr/bin:/bin" "$BB" sh -c uname 2>&1)" != stub ]; then
		echo "note: $BB runs its applets before PATH (FEATURE_SH_STANDALONE, e.g. busybox-static):"
		echo "      skipped; use the plain busybox package (apt download busybox) for X7_BUSYBOX"
		BB=
	fi
fi
SHELLS="sh dash"
[ -n "$BB" ] && SHELLS="$SHELLS busybox"

# the commands the scripts use, as the real thing (system or BusyBox)
TOOLS="awk basename cat chmod cmp cp cut date dd df dirname du echo env expr false find grep
head id kill ln ls mkdir mkfifo mktemp mv od pkill printf readlink rm rmdir sed setsid
sha256sum sleep sort stat stty sync tail tar timeout touch tr true uname wc xargs"

# --- one fake console ---------------------------------------------------------
# new_env: a fresh $T with the card, the stubs and the scripts under test
new_env() {
	T=$WORK/$SHN.$1
	rm -rf "$T"
	mkdir -p "$T"/real "$T"/stub "$T"/boot/cubegm "$T"/boot/x7game/logs "$T"/share \
		"$T"/run "$T"/dev "$T"/proc "$T"/sbin "$T"/libexec "$T"/initd "$T"/etc \
		"$T"/usrshare/x7game "$T"/tmp "$T"/sys/class/block/mmcblk0p2 \
		"$T"/sys/class/block/mmcblk0p3 "$T"/sys/class/power_supply/charger \
		"$T"/sys/bus/platform/devices/x.power
	EV=$T/events
	: > "$EV"
	for t in $TOOLS; do
		if [ "$SHN" = busybox ]; then
			ln -s "$BB" "$T/real/$t"
		elif p=$(command -v "$t"); then
			ln -s "$p" "$T/real/$t"
		fi
	done
	make_stubs
	echo "root=$T/dev/mmcblk0p2 rootwait" > "$T/proc/cmdline"
	printf 'X7_VERSION=1.0\nX7_COMMIT=aaaaaaa\n' > "$T/etc/x7game-release"
	: > "$T/etc/x7game.conf"
	printf '\047\005\031\126' > "$T/usrshare/x7game/uimage-magic"
	echo 1 > "$T/sys/class/power_supply/charger/online"
	echo "battery=150 charger=0" > "$T/sys/bus/platform/devices/x.power/stock_levels"
	for s in 2 3; do
		head -c $((4 * 1024 * 1024)) /dev/zero > "$T/dev/mmcblk0p$s"
		echo 8192 > "$T/sys/class/block/mmcblk0p$s/size"
	done
	# the running system's boot files (a "plain" console: uImage magic)
	for f in advapi32.dll vmlinux.uImage; do
		{ printf '\047\005\031\126'; echo "old kernel"; } > "$T/boot/cubegm/$f"
	done
	for f in ApplicationFrame.dll avp.uImage Bubbles.scr dtb.bin xgame-logo.bmp; do
		echo "old $f" > "$T/boot/cubegm/$f"
	done
	echo "X7 Game 1.0" > "$T/boot/x7game/VERSION.txt"
	echo "$T/boot" > "$T/mounted"
	install_scripts
}

stub() {	# stub <name> <body>: a logging stand-in, first on PATH
	printf '#!/bin/sh\nEV=%s\nT=%s\nREAL=%s\n%s\n' "$EV" "$T" "$T/real" "$2" > "$T/stub/$1"
	chmod +x "$T/stub/$1"
}

make_stubs() {
	stub sync 'echo sync >> "$EV"; exec "$REAL/sync"'
	# which file a hash reads (stdin is a file or a pipe)
	stub sha256sum 'echo "sha256 $(readlink /proc/$$/fd/0)" >> "$EV"; exec "$REAL/sha256sum" "$@"'
	stub cmp 'echo "cmp $*" >> "$EV"; exec "$REAL/cmp" "$@"'
	stub tar 'echo "tar $*" >> "$EV"; exec "$REAL/tar" "$@"'
	stub mv 'for a; do last=$a; done
# the lock must still be held while an install marks its file .installed
case "$last" in "$T"/share/*.installed) test -d "$T/run/x7-update.lock" && echo locked >> "$T/lock.at.mark" ;; esac
case "$last" in "$T"/share/*) test -e "$T/ro.share" && { echo "mv-refused $last" >> "$EV"; exit 1; } ;; esac
echo "mv $last" >> "$EV"; exec "$REAL/mv" "$@"'
	stub cp 'for a; do last=$a; done
case "$last" in */previous/*)
	test -e "$T/fail.prevcp" && exit 1
	# a copy that lands wrong on the card
	if test -e "$T/corrupt.prevcp"; then "$REAL/cp" "$@" && echo X >> "$last"; exit; fi
	;;
esac
exec "$REAL/cp" "$@"'
	stub dd 'echo "dd $*" >> "$EV"; test -e "$T/fail.dd" && exit 1
"$REAL/dd" "$@" || exit
# a card that does not keep what was written: one byte differs on read-back
if test -e "$T/corrupt.dd"; then
	for a; do case "$a" in of=*) of=${a#of=} ;; esac; done
	printf X | "$REAL/dd" of="$of" bs=1 seek=100 conv=notrunc 2>/dev/null
fi
exit 0'
	stub df 'echo "Filesystem 1024-blocks Used Available Capacity Mounted on"
echo "/dev/x 49152 0 $(cat "$T/df.free" 2>/dev/null || echo 40000) 0% ${2:-/}"'
	stub mountpoint 'for a; do d=$a; done; grep -qx "$d" "$T/mounted"'
	stub mount 'echo "mount $*" >> "$EV"
for a; do d=$a; done
case "$*" in
*remount,ro*) test -e "$T/fail.remount" && exit 1; exit 0 ;;
esac
test -e "$T/fail.mount" && exit 1
echo "$d" >> "$T/mounted"'
	stub umount 'echo "umount $*" >> "$EV"
# a card something still holds open (busy.boot, busy.share)
case "$1" in
"$T/boot") test -e "$T/busy.boot" && exit 1 ;;
"$T/share") test -e "$T/busy.share" && exit 1 ;;
esac
n=$(cat "$T/umount.fails" 2>/dev/null || echo 0)
if test "$n" -gt 0; then echo $((n - 1)) > "$T/umount.fails"; exit 1; fi
grep -vx "$1" "$T/mounted" > "$T/mounted.new"; mv "$T/mounted.new" "$T/mounted"'
	# (reboot.dies: a restart ends the script that asked for it, as it ends everything)
	stub reboot 'echo "reboot $*" >> "$EV"; test -e "$T/reboot.dies" && kill -9 $PPID; true'
	stub poweroff 'echo "poweroff $*" >> "$EV"'
	stub usleep 'echo "usleep $*" >> "$EV"'
	# (never the clock of the machine the tests run on)
	stub date 'case "$1" in
-s) echo "date $*" >> "$EV" ;;
*) exec "$REAL/date" "$@" ;;
esac'
	# (block.sleep: S07x7kexec's last loop must really wait; 3 s, then the test ends it)
	stub sleep 'test -e "$T/block.sleep" && exec "$REAL/sleep" 3
echo "sleep $*" >> "$EV"'
	stub amixer 'echo "amixer $*" >> "$EV"'
	stub speaker-test 'echo "speaker-test $*" >> "$EV"'
	stub fsck.fat 'echo "fsck.fat $*" >> "$EV"
for a; do d=$a; done
rc=$(cat "$T/fsck.rc" 2>/dev/null || echo 0)
# a working check takes the dirty mark off (byte 0x41, bit 0)
test "$rc" -le 1 && printf "\000" | "$REAL/dd" of="$d" bs=1 seek=65 conv=notrunc 2>/dev/null
exit "$rc"'
	stub mkfs.exfat 'echo "mkfs.exfat $*" >> "$EV"'
	stub x7-say-stub 'echo "say $*" >> "$EV"'
	# S07x7kexec: the buttons (keyheld.rc: the exit status; none = 1, not
	# held) and kexec (every argument in [], fail.kexec makes -l fail)
	stub x7-keyheld 'echo "keyheld $*" >> "$EV"; exit "$(cat "$T/keyheld.rc" 2>/dev/null || echo 1)"'
	cat > "$T/sbin/kexec" <<EOF
#!/bin/sh
{ printf kexec; for a; do printf ' [%s]' "\$a"; done; echo; } >> "$EV"
if [ "\$1" = -l ] && [ -e "$T/hang.kexec" ]; then
	exec "$T/real/sleep" 30
fi
if [ "\$1" = -l ] && [ -e "$T/fail.kexec" ]; then
	echo "kexec: the file is not for this kernel" >&2
	exit 1
fi
echo "kexec says: \$*"
exit 0
EOF
	chmod +x "$T/sbin/kexec"
	ln -s "$WORK/x7-datapart" "$T/sbin/x7-datapart" 2> /dev/null
}

# A script copied with its paths under $T and the calls of other scripts
# made with the shell under test. Each rule applies wherever the script has
# that path. A rule that finds nothing says nothing: prep does not tell when
# a script no longer has a path, only the checks that run it can.
# No rule may read a path that another rule wrote, whatever the work folder,
# the checkout and the shell are called (t_prepnames checks it): the rules
# write a marker for each name (a \x01 byte and a letter), and the last rule
# puts the names in. The look-arounds decide as they would beside the names:
# a marker ends in a word character, as every name does, and the two
# lookaheads take its \x01 as they take the "/" every name starts with.
prep() {	# prep <source> <dest>
	perl -pe '
		BEGIN {
			%R = (T => $ENV{T}, E => $ENV{EV}, S => $ENV{SH}, B => $ENV{BOOTPAGE});
			($T, $EV, $SH, $BP) = map "\x01$_", qw(T E S B);
		}
		die "prep: $ARGV line $. holds the marker byte \\x01\n" if /\x01/;
		s{echo 3 (?:2>/dev/null )?> /proc/sys/vm/drop_caches}{echo drop >> "$EV"}g;
		s{\$\{dev#/dev/\}}{\$\{dev##*/\}}g;
		s{test -b }{test -f }g;
		s{/usr/libexec/x7-say}{$T/stub/x7-say-stub}g;
		s{/usr/libexec/x7-keyheld}{$T/stub/x7-keyheld}g;
		s{/usr/libexec/x7-bootpage}{$BP}g;
		s{(?<![\w./-])/usr/libexec/(x7-clock|x7-battery|x7-devopts|x7-keyscrub)}{$SH $T/libexec/$1}g;
		s{(?<![\w./-])/usr/libexec/(x7-lock\.sh|x7-data\.sh|x7-apppid\.sh|x7-uptime\.sh)}{$T/libexec/$1}g;
		s{(?<![\w./-])/etc/init.d/(S\w+)}{$SH $T/initd/$1}g;
		s{(?<![\w./-])/usr/sbin/}{$T/sbin/}g;
		s{(?<![\w./-])/usr/share/x7game/}{$T/usrshare/x7game/}g;
		s{(?<![\w./-])/etc/x7game}{$T/etc/x7game}g;
		s{(?<![\w./-])/proc/(cmdline|meminfo)}{$T/proc/$1}g;
		s{(?<![\w./-])/proc/sys/kernel/printk}{$T/printk}g;
		s{(?<![\w./-])/sys/}{$T/sys/}g;
		s{(?<![\w./-])/dev/(mmcblk0|kmsg)}{$T/dev/$1}g;
		s{(?<![\w./-])/tmp/x7}{$T/tmp/x7}g;
		s{(?<![\w./-])/run/}{$T/run/}g;
		s{(?<![\w./-])/boot(?=[/\s"\x27;)\x01]|$)}{$T/boot}g;
		s{(?<![\w./-])/share(?=[/\s"\x27;)*\x01]|$)}{$T/share}g;
		s{\x01([TESB])}{$R{$1}}g;	# the last rule: the names
	' "$1" > "$2"
}

# PREP: no rule of prep() reads a path that another one wrote. Every script of
# the overlay is prep'd with plain names and then with each awkward one, and
# with the names taken out again the texts must be the same. (Texts only: none
# of these folders and shells exists.)
t_prepnames() {
	local SHN=host W=$WORK/prepnames
	mkdir -p "$W/src"
	# (with no scripts the comparisons below would find empty equal to empty)
	if ! cp "$OVL"/etc/init.d/* "$OVL"/usr/sbin/* "$OVL"/usr/libexec/* "$OVL"/usr/bin/* "$W/src/" ||
		! [ -f "$W/src/S41x7zram" ]; then
		bad "PREP: the overlay's scripts are not all there to check ($OVL)"
		return
	fi
	# prep_as <dir> <work folder> <checkout> <shell>: every script into $W/<dir>
	prep_as() {
		local -x T=$2/initscripts/sh.prep EV=$2/initscripts/sh.prep/events SH=$4 \
			BOOTPAGE=$3/br2-external/board/r36sx/overlay/usr/libexec/x7-bootpage
		local s
		rm -rf "${W:?}/$1"
		mkdir -p "$W/$1"
		for s in "$W"/src/*; do
			prep "$s" "$W/$1/${s##*/}" || return 1
			if [ -s "$s" ] && ! [ -s "$W/$1/${s##*/}" ]; then
				echo "  ${s##*/}: prep() wrote nothing"
				return 1
			fi
		done
		# the names out again, in one pass, so that none is read twice
		perl -pi -e 'BEGIN {
				%n = ($ENV{T} => "<T>", $ENV{SH} => "<SH>", $ENV{BOOTPAGE} => "<BOOTPAGE>");
				$re = join "|", map quotemeta, sort { length $b <=> length $a } keys %n;
			}
			s/($re)/$n{$1}/g' "$W/$1"/*
	}
	prep_name() {	# prep_name <what> <work folder> <checkout> <shell>
		local s n differs=0
		if ! prep_as awkward "$2" "$3" "$4"; then
			bad "PREP $1: prep() failed"
			return
		fi
		for s in "$W"/plain/*; do
			cmp -s "$s" "$W/awkward/${s##*/}" && continue
			differs=1
			n=$(cmp "$s" "$W/awkward/${s##*/}" | awk '{print $NF}')
			echo "  ${s##*/} line $n: $(sed -n "${n}p" "$W/awkward/${s##*/}")"
		done
		check "PREP $1: every script comes out as with plain names" [ "$differs" = 0 ]
	}
	if ! prep_as plain /nn/work /nn/checkout /nn/bin/sh; then
		bad "PREP plain names: prep() failed"
		return
	fi
	prep_name "a work folder under /tmp/x7*" /tmp/x7tests.AbC123 /nn/checkout /nn/bin/sh
	prep_name "a work folder under /run/" /run/user/1000/x7tests.AbC123 /nn/checkout /nn/bin/sh
	prep_name "a work folder under /boot" /boot/x7tests.AbC123 /nn/checkout /nn/bin/sh
	prep_name "a work folder under /share" /share/x7tests.AbC123 /nn/checkout /nn/bin/sh
	prep_name "a checkout under /tmp/x7*" /nn/work /tmp/x7clean /nn/bin/sh
	prep_name "a shell under /tmp/x7*" /nn/work /nn/checkout "/tmp/x7bb/busybox sh"
}

install_scripts() {
	export T EV SH="$SHC" BOOTPAGE=$OVL/usr/libexec/x7-bootpage
	for s in x7-update x7-datarepair x7-bugreport; do
		[ -f "$OVL/usr/sbin/$s" ] && prep "$OVL/usr/sbin/$s" "$T/sbin/$s"
	done
	for s in S00x7boot S01x7power S05x7data S07x7kexec S30x7audio S90x7games; do
		[ -f "$OVL/etc/init.d/$s" ] && prep "$OVL/etc/init.d/$s" "$T/initd/$s"
	done
	for s in x7-clock x7-battery x7-devopts x7-childmode x7-lock.sh x7-data.sh x7-initrun x7-keyscrub \
		x7-apppid.sh x7-uptime.sh; do
		[ -f "$OVL/usr/libexec/$s" ] && prep "$OVL/usr/libexec/$s" "$T/libexec/$s"
	done
	# x7-childmode is run as a program (the scripts call it by path)
	[ -f "$T/libexec/x7-childmode" ] && chmod +x "$T/libexec/x7-childmode"
	cp "$OVL/usr/share/x7game/data-folders.txt" "$T/usrshare/x7game/" 2> /dev/null
	echo readme > "$T/usrshare/x7game/data-README.txt"
}

# run <script> [args]: under the shell being tested, PATH = stubs + tools
run() {
	local s=$1
	shift
	env -i PATH="$T/stub:$T/real" HOME="$T" $SHC "$s" "$@" > "$T/out" 2>&1
	lrc=$?
}
# lock_holder <name>: a live process named <name>, as the real owners run:
# a shell script, so the shell's script argument's base name is exactly
# <name>. (Not a symlink to sleep: a multi-call coreutils, uutils on
# Ubuntu 26.04 or BusyBox, picks its applet by argv[0] and exits at once
# for an unknown name.) The pid is the shell's, left in holder_pid.
lock_holder() {
	mkdir -p "$T/lockholder"
	printf 'sleep 30\n' > "$T/lockholder/$1"
	/bin/sh "$T/lockholder/$1" &
	holder_pid=$!
}
has() { grep -q -- "$1" "$EV"; }	# has <text>: the event log holds it

# --- update files -------------------------------------------------------------
# mkpkg <out> <version> <commit> [tag]: a real update file (mkupdate.py);
# tag makes its content different from another with the same version
mkpkg() {
	local d=$WORK/pkgsrc.$$
	rm -rf "$d"
	mkdir -p "$d/board"
	{ printf '\047\005\031\126'; echo "kernel a $2 ${4:-}"; } > "$d/ka"
	{ printf '\047\005\031\126'; echo "kernel b $2 ${4:-}"; } > "$d/kb"
	echo "avp $2" > "$d/avp"
	echo "bubbles $2" > "$d/board/Bubbles.scr"
	echo "dtb $2" > "$d/board/dtb.bin"
	echo "logo $2" > "$d/logo"
	echo "readme $2" > "$d/readme"
	echo "X7 Game $2" > "$d/ver"
	{ printf 'hsqs'; head -c 100000 /dev/urandom; } > "$d/root"
	python3 "$MKUPDATE" --out "$1" --kernel-a "$d/ka" --kernel-b "$d/kb" --avp "$d/avp" \
		--board-files "$d/board" --logo "$d/logo" --readme "$d/readme" --version-txt "$d/ver" \
		--root "$d/root" --version "$2" --commit "$3" --variant plain --layout 2 > /dev/null
	rm -rf "$d"
}
PKG=$WORK/u-2.0.x7update
mkpkg "$PKG" 2.0 bbbbbbb

# restart_into <A|B>: what a restart leaves: that slot runs, /run is empty
# again, both partitions mounted
restart_into() {
	local dev=2
	[ "$1" = B ] && dev=3
	rm -rf "$T/run"
	mkdir -p "$T/run"
	echo "root=$T/dev/mmcblk0p$dev rootwait" > "$T/proc/cmdline"
	printf '%s\n' "$T/boot" "$T/share" > "$T/mounted"
}

# the earlier update's previous/ (slot B ran before: what --rollback goes to)
old_previous() {
	mkdir -p "$T/boot/x7game/previous"
	for f in advapi32.dll vmlinux.uImage ApplicationFrame.dll avp.uImage xgame-logo.bmp; do
		echo "B $f" > "$T/boot/x7game/previous/$f"
	done
	printf 'slot=B\nversion=0.9\n' > "$T/boot/x7game/previous/slot"
}

# --- the tests ----------------------------------------------------------------

t_sys1() {	# SYS-1: rollback never goes to the slot an update was writing
	new_env sys1
	old_previous
	cp "$PKG" "$T/share/u.x7update"
	touch "$T/fail.dd"
	run "$T/sbin/x7-update" "$T/share/u.x7update"
	check "SYS-1 a failed slot write stops with exit 3" [ "$lrc" = 3 ]
	cp -r "$T/boot/cubegm" "$T/cube.before"
	run "$T/sbin/x7-update" --rollback
	check "SYS-1 --rollback refuses after an interrupted update" [ "$lrc" != 0 ]
	check "SYS-1 ...and the boot files are untouched" diff -r "$T/cube.before" "$T/boot/cubegm"
	check "SYS-1 previous/ is emptied before the slot is written" \
		[ ! -e "$T/boot/x7game/previous/advapi32.dll" ]
	# the slot written but reading back wrong
	new_env sys1b
	old_previous
	cp "$PKG" "$T/share/u.x7update"
	touch "$T/corrupt.dd"
	run "$T/sbin/x7-update" "$T/share/u.x7update"
	check "SYS-1 a slot that reads back wrong stops with exit 3" \
		eval '[ "$lrc" = 3 ] && has "reads back wrong"'
	cp -r "$T/boot/cubegm" "$T/cube.before"
	run "$T/sbin/x7-update" --rollback
	check "SYS-1 ...and --rollback refuses then too" \
		eval '[ "$lrc" != 0 ] && diff -r "$T/cube.before" "$T/boot/cubegm"'
}

t_sys4() {	# SYS-4: boot files checked on the card, renames made to stick
	new_env sys4
	cp "$PKG" "$T/share/u.x7update"
	run "$T/sbin/x7-update" "$T/share/u.x7update"
	check "SYS-4 an install works (exit 0)" [ "$lrc" = 0 ]
	# every hash of a file just written in cubegm/ comes after a cache drop
	# (syncs aside), and every rename there is followed by a sync before
	# anything else is extracted or renamed
	check "SYS-4 each boot file is hashed after a cache drop" awk -v cube="$T/boot/cubegm/" '
		$1 == "drop" { d = 1; next }
		$1 == "sync" { next }
		$1 == "sha256" && index($2, cube) == 1 { n++; if (!d) bad = 1 }
		{ d = 0 }
		END { exit !(n >= 7 && !bad) }' "$EV"
	check "SYS-4 each rename in cubegm/ is synced before the next write" awk -v cube="$T/boot/cubegm/" '
		w && $1 == "sync" { w = 0; next }
		w && ($1 == "tar" || $1 == "mv") { bad = 1 }
		$1 == "mv" && index($2, cube) == 1 { w = 1; n++ }
		END { exit !(n >= 7 && !bad && !w) }' "$EV"
	# rollback: each copy compared on the card (after a drop) before its rename
	rm -f "$T/run/x7-update.pending"
	echo "root=$T/dev/mmcblk0p3 rootwait" > "$T/proc/cmdline"
	: > "$EV"
	run "$T/sbin/x7-update" --rollback
	check "SYS-4 rollback works (exit 0)" [ "$lrc" = 0 ]
	check "SYS-4 rollback compares each copy after a cache drop" awk '
		$1 == "drop" { d = 1; next }
		$1 == "sync" { next }
		$1 == "cmp" { n++; if (!d) bad = 1 }
		{ d = 0 }
		END { exit !(n >= 7 && !bad) }' "$EV"
}

t_sys3() {	# SYS-3: X7GAME checked before the mount when it is dirty
	local img
	new_env sys3
	img=$T/dev/mmcblk0p1
	if ! command -v mkfs.vfat > /dev/null; then
		echo "note: no mkfs.vfat: SYS-3 skipped"
		return
	fi
	mkfs.vfat -F 32 -s 1 -C "$img" 40960 > /dev/null 2>&1 || { bad "SYS-3 mkfs.vfat"; return; }
	: > "$T/mounted"
	run "$T/initd/S00x7boot" start
	check "SYS-3 a clean X7GAME is not checked" eval '! has fsck.fat'
	check "SYS-3 ...and says clean" [ "$(cat "$T/run/x7-boot-fat.state" 2> /dev/null)" = clean ]
	printf '\001' | dd of="$img" bs=1 seek=65 conv=notrunc 2> /dev/null
	: > "$EV"
	: > "$T/mounted"
	run "$T/initd/S00x7boot" start
	check "SYS-3 a dirty X7GAME is checked (fsck.fat -a -w)" has "fsck.fat -a -w $img"
	check "SYS-3 ...before it is mounted" awk '/^fsck.fat/ { f = NR } /^mount / && !m { m = NR }
		END { exit !(f && m && f < m) }' "$EV"
	check "V5 fsck output goes to /tmp, not the 4 MiB /run" \
		eval '[ -e "$T/tmp/x7-boot-fsck.log" ] && [ ! -e "$T/run/x7-boot-fsck.log" ]'
	check "SYS-3 ...and says checked" [ "$(cat "$T/run/x7-boot-fat.state" 2> /dev/null)" = checked ]
	# a check that fails: mounted all the same, and no update writes kernels
	printf '\001' | dd of="$img" bs=1 seek=65 conv=notrunc 2> /dev/null
	echo 4 > "$T/fsck.rc"
	: > "$EV"
	: > "$T/mounted"
	run "$T/initd/S00x7boot" start
	check "SYS-3 a failed check still mounts X7GAME" has "mount -t vfat"
	check "SYS-3 ...and says unchecked" [ "$(cat "$T/run/x7-boot-fat.state" 2> /dev/null)" = unchecked ]
	echo "$T/boot" > "$T/mounted"
	cp "$PKG" "$T/share/u.x7update"
	run "$T/sbin/x7-update" "$T/share/u.x7update"
	check "SYS-3 x7-update refuses (exit 3) on an unchecked X7GAME" [ "$lrc" = 3 ]
	check "SYS-3 ...before writing anything" eval '! has "^dd "'
	check "SYS-3 ...said on the screen before the check ran" \
		awk '/^say .*checking/ { s = NR } /^fsck.fat/ { f = NR } END { exit !(s && f && s < f) }' "$EV"
	# fsck.fat missing (127) or cut off by the time limit (124, 143):
	# unchecked, never "checked"
	local r
	for r in 127 124 143; do
		printf '\001' | dd of="$img" bs=1 seek=65 conv=notrunc 2> /dev/null
		echo "$r" > "$T/fsck.rc"
		printf '%s\n' "$T/share" > "$T/mounted"
		run "$T/initd/S00x7boot" start
		check "SYS-3 fsck.fat ending with $r: unchecked" \
			[ "$(cat "$T/run/x7-boot-fat.state" 2> /dev/null)" = unchecked ]
		run "$T/sbin/x7-update" "$T/share/u.x7update"
		check "SYS-3 ...and the update refuses (exit 3)" [ "$lrc" = 3 ]
	done
	rm -f "$T/fsck.rc"
	# x7-datapart fat-state only reads
	local before
	before=$(sha256sum < "$img")
	"$WORK/x7-datapart" fat-state "$img" > /dev/null
	check "SYS-3 fat-state leaves X7GAME byte for byte as it was" [ "$(sha256sum < "$img")" = "$before" ]
	# the real fsck.fat on a real dirty FAT32: the byte S00x7boot reads is
	# the one it clears
	if command -v fsck.fat > /dev/null; then
		printf '\001' | dd of="$img" bs=1 seek=65 conv=notrunc 2> /dev/null
		rm -f "$T/stub/fsck.fat" "$T/fsck.rc"
		ln -s "$(command -v fsck.fat)" "$T/stub/fsck.fat"
		: > "$T/mounted"
		run "$T/initd/S00x7boot" start
		check "SYS-3 with the real fsck.fat: checked, dirty mark gone" \
			[ "$(cat "$T/run/x7-boot-fat.state" 2> /dev/null)" = checked ]
	fi
	# a boot partition that is not FAT32: nothing checked, nothing recorded
	head -c 1048576 /dev/zero > "$img"
	rm -f "$T/run/x7-boot-fat.state"
	: > "$EV"
	run "$T/initd/S00x7boot" start
	check "SYS-3 a non-FAT32 X7GAME: no check, no state" \
		eval '! has fsck.fat && [ ! -e "$T/run/x7-boot-fat.state" ]'
}

t_bootstate() {	# the /boot mount marker S00x7boot writes for the frontend
	# (security.c fails closed on it: a mount that did not happen must
	# not read as "no PIN")
	new_env bootstate
	run "$T/initd/S00x7boot" start
	check "BOOT the marker says ok once /boot is mounted" \
		[ "$(cat "$T/run/x7-boot.state" 2>/dev/null)" = ok ]
	rm -f "$T/run/x7-boot.state"
	touch "$T/fail.mount"
	run "$T/initd/S00x7boot" start
	check "BOOT ...and mount-failed when the mount failed" \
		[ "$(cat "$T/run/x7-boot.state" 2>/dev/null)" = mount-failed ]
	check "BOOT ...said on the screen" has 'could not mount'
}

t_sys5() {	# SYS-5: room, previous/ copies, local errors, report housekeeping
	new_env sys5a
	old_previous
	cp "$PKG" "$T/share/u.x7update"
	echo 100 > "$T/df.free"		# 100 KiB free
	run "$T/sbin/x7-update" "$T/share/u.x7update"
	check "SYS-5 too little room on X7GAME: exit 3" [ "$lrc" = 3 ]
	check "SYS-5 ...before the slot is written" eval '! has "^dd "'
	check "SYS-5 ...and previous/ is kept" [ -f "$T/boot/x7game/previous/slot" ]

	new_env sys5b
	cp "$PKG" "$T/share/u.x7update"
	cp -r "$T/boot/cubegm" "$T/cube.before"
	touch "$T/fail.prevcp"
	run "$T/sbin/x7-update" "$T/share/u.x7update"
	check "SYS-5 a failed copy into previous/: exit 3" [ "$lrc" = 3 ]
	check "SYS-5 ...cubegm/ untouched" diff -r "$T/cube.before" "$T/boot/cubegm"
	check "SYS-5 ...and no half previous/ to roll back to" [ ! -f "$T/boot/x7game/previous/slot" ]

	# a copy into previous/ that lands wrong on the card (review S4)
	new_env sys5f
	cp "$PKG" "$T/share/u.x7update"
	cp -r "$T/boot/cubegm" "$T/cube.before"
	touch "$T/corrupt.prevcp"
	run "$T/sbin/x7-update" "$T/share/u.x7update"
	check "SYS-5 a previous/ copy that differs from cubegm/: exit 3, nothing switched" \
		eval '[ "$lrc" = 3 ] && diff -r "$T/cube.before" "$T/boot/cubegm" > /dev/null'
	check "SYS-5 ...and no previous/ that looks usable" [ ! -f "$T/boot/x7game/previous/slot" ]

	# the version file on X7GAME is cosmetic: an install that cannot write it
	# is still an install, and says so (review L4)
	new_env sys5g
	cp "$PKG" "$T/share/u.x7update"
	mkdir "$T/boot/x7game/VERSION.txt.x7new"
	run "$T/sbin/x7-update" "$T/share/u.x7update"
	check "SYS-5 VERSION.txt that cannot be written: installed anyway, and said" \
		eval '[ "$lrc" = 0 ] && has "^dd " &&
		grep -q "could not write VERSION.txt" "$T/boot/x7game/logs/update.log"'

	# a checksum list long enough but with one file twice and another missing
	# (review L4): every listed hash is right, so the count alone passed it,
	# and the install failed late, after the slot was written
	new_env sys5h
	mkdir -p "$T/bad"
	tar -xf "$PKG" -C "$T/bad"
	sed -i '/  boot\/README.txt$/d' "$T/bad/x7update/SHA256SUMS"
	dtb=$(grep '  boot/dtb.bin$' "$T/bad/x7update/SHA256SUMS")
	printf '%s\n' "$dtb" >> "$T/bad/x7update/SHA256SUMS"
	tar -C "$T/bad" -cf "$T/bad.x7update" x7update
	check "SYS-5 (the broken list still has 9 lines)" \
		[ "$(wc -l < "$T/bad/x7update/SHA256SUMS")" = 9 ]
	: > "$EV"
	run "$T/sbin/x7-update" "$T/bad.x7update"
	check "SYS-5 a list with a file twice and another missing: refused, nothing written" \
		eval '[ "$lrc" = 1 ] && ! has "^dd " &&
		grep -q "missing or listed twice" "$T/boot/x7game/logs/update.log"'

	new_env sys5c
	cp "$PKG" "$T/share/u.x7update"
	mkdir "$T/boot/cubegm/avp.uImage.x7new"	# the write of a boot file fails
	run "$T/sbin/x7-update" --boot
	check "SYS-5 a boot file that can't be written: the file is not rejected" \
		eval '[ -f "$T/share/u.x7update" ] && [ ! -e "$T/share/u.x7update.rejected" ]'
	# The next try (review S3): previous/ was refilled with the running
	# system and names its slot; cubegm/ already has a new
	# ApplicationFrame.dll. previous/ must stay as it is, not be refilled.
	check "SYS-5 ...previous/ then holds the running system, complete" \
		eval 'grep -qx slot=A "$T/boot/x7game/previous/slot" &&
		[ "$(cat "$T/boot/x7game/previous/ApplicationFrame.dll")" = "old ApplicationFrame.dll" ] &&
		[ "$(cat "$T/boot/cubegm/ApplicationFrame.dll")" != "old ApplicationFrame.dll" ]'
	rmdir "$T/boot/cubegm/avp.uImage.x7new"
	restart_into A
	run "$T/sbin/x7-update" --boot
	check "SYS-5 the next try installs and keeps that previous/" \
		eval 'has "^reboot" && [ "$(cat "$T/boot/x7game/previous/ApplicationFrame.dll")" = "old ApplicationFrame.dll" ]'

	new_env sys5d
	head -c 70000 /dev/zero > "$T/boot/x7game/logs/update.log"
	run "$T/sbin/x7-update" --status
	check "SYS-5 update.log over 64 KiB is set aside" [ -f "$T/boot/x7game/logs/update.log.old" ]
	rm -f "$T/boot/x7game/logs/update.log"*
	run "$T/sbin/x7-update" --status
	check "SYS-5 ...and no complaint when there is none yet" eval '! grep -q update.log "$T/out"'

	new_env sys5e
	local L=$T/boot/x7game/logs i
	for i in $(seq 10 21); do
		echo old > "$L/bugreport-202601${i}-000000.txt"
		touch -d "2026-01-$i" "$L/bugreport-202601${i}-000000.txt"
	done
	echo stale > "$L/.bugreport.tmp.999999"
	echo stale > "$L/.bugreport.tmp.999999.cut"
	sleep 30 &
	local live=$!
	echo live > "$L/.bugreport.tmp.$live"
	stub x7-report 'echo report'
	stub dmesg 'echo kernel'
	perl -pi -e 's{\Q'"$T"'\E/sbin/x7-report}{x7-report}g' "$T/sbin/x7-bugreport"
	# the secrets x7-sandbox.c's secret_key() hides, and one plain setting
	mkdir -p "$T/share/system/retroarch" "$T/share/system/logs"
	echo "frontend: switcher-log-marker FN down" > "$T/share/system/logs/switcher.log"
	cat > "$T/share/system/retroarch/retroarch.cfg" <<'EOF'
video_vsync = "true"
user_password = "hunter2"
twitch_stream_key = "twitch-secret"
youtube_stream_key = "youtube-secret"
ai_service_url = "https://api.example/?key=AIzaSecret"
cheevos_username = "cheevos-me"
webdav_username = "webdav-me"
webdav_password = "webdav-pass"
EOF
	run "$T/sbin/x7-bugreport"
	kill "$live" 2> /dev/null
	wait "$live" 2> /dev/null
	check "SYS-5 bug report written" [ "$lrc" = 0 ]
	check "SYS-5 ...the newest 10 reports are kept" \
		eval '[ "$(ls "$L"/bugreport-*.txt | wc -l)" = 10 ] && [ ! -e "$L/bugreport-20260110-000000.txt" ]'
	check "SYS-5 ...stale temporary files removed, a live one kept" \
		eval '[ ! -e "$L/.bugreport.tmp.999999" ] && [ ! -e "$L/.bugreport.tmp.999999.cut" ] &&
		[ -e "$L/.bugreport.tmp.$live" ]'
	rep=$(cat "$T/out")
	check "SYS-5 the report hides every secret x7-sandbox.c strips" \
		eval '[ -f "$rep" ] && grep -qx "video_vsync = \"true\"" "$rep" &&
		! grep -qE "hunter2|twitch-secret|youtube-secret|AIzaSecret|cheevos-me|webdav-me|webdav-pass" "$rep"'
	check "SYS-5 the report carries the Game Switcher log (/share/system/logs/switcher.log)" \
		eval 'grep -q "game switcher log" "$rep" && grep -q "switcher-log-marker FN down" "$rep"'
	check "SYS-5 ...each replaced with <redacted>" \
		eval '[ "$(grep -c "<redacted>" "$rep")" -ge 7 ]'
	# /run/x7-events.log is cut in place when it fills: nothing ever writes
	# the .1 the report and x7-report used to read
	check "SYS-5 the report has no section for a log file nothing writes" \
		eval '! grep -q "x7-events.log.1" "$rep"'
	prep "$OVL/usr/sbin/x7-report" "$T/sbin/x7-report"
	echo "old-line-marker" > "$T/run/x7-events.log.1"
	echo "current-line-marker" > "$T/run/x7-events.log"
	run "$T/sbin/x7-report" session
	check "SYS-5 x7-report reads the event log, but no older one" \
		eval 'grep -q "current-line-marker" "$T/out" && ! grep -q "old-line-marker" "$T/out"'
}

# what an older system's logs hold: a PIN entry, button by button
old_pin_log() {
	cat <<'EOF'
[  10.00] BUTTON D-PAD UP pressed
[  10.10] BUTTON D-PAD UP released
[  10.40] BUTTON D-PAD DOWN pressed
[  10.90] BUTTON A pressed
[  11.00] BUTTON START released
[  11.20] BUTTON B pressed: waking up
[  11.40] BUTTON key 2 pressed (usb keyboard)
[  12.00] BUTTON POWER pressed
[  12.10] BUTTON VOL+ pressed  (volume 50%)
[  12.20] BUTTON FN+VOL-  (brightness 40%)
[  12.30] BUTTON FN pressed
[  12.35] BUTTON a button pressed: waking up
[  12.40] AUDIO  Headphone jack: empty -> sound on the SPEAKER
2026-12-01 10:00:00 up=13.0 frontend: FN down. events: fn_down=1 other=1(key 544 on 'r36s-keys'); key state: fn on '-', other 1(key 544 on 'r36s-keys')
EOF
}
# no line or key code of it left, the diagnosis lines all there
no_presses() {	# no_presses <file>
	! grep -qE 'D-PAD|BUTTON (A|B|X|Y|L1|R1|L2|R2|SELECT|START) |BUTTON key|key 544' "$1"
}
diag_kept() {	# diag_kept <file>
	local w
	for w in 'BUTTON POWER pressed' 'BUTTON VOL+ pressed' 'BUTTON FN+VOL-' 'BUTTON FN pressed' \
		'a button pressed: waking up' 'Headphone jack' "other=1(on 'r36s-keys')"; do
		grep -qF "$w" "$1" || return 1
	done
}
t_keyscrub() {	# a bug report never gives the PIN away
	new_env keyscrub
	local L=$T/boot/x7game/logs f rep
	for f in "$L/last-session.log" "$L/boot.log" "$L/boot-previous.log" \
		"$T/run/x7-events.log" "$T/run/x7-boot-console.log" \
		"$T/run/x7-frontend.log" "$T/run/x7-frontend-crash.log"; do
		old_pin_log > "$f"
	done
	mkdir -p "$T/share/system/logs"
	old_pin_log > "$T/share/system/logs/switcher.log"
	old_pin_log > "$T/share/system/logs/last-game.log"
	printf 'user_password = "run-secret"\ndevice_name = run-name\nvideo_vsync = "true"\n' > "$T/run/x7-port.cfg"
	stub x7-report 'echo report'
	stub dmesg 'echo kernel'
	prep "$OVL/usr/sbin/x7-bugreport" "$T/sbin/x7-bugreport"
	perl -pi -e 's{\Q'"$T"'\E/sbin/x7-report}{x7-report}g' "$T/sbin/x7-bugreport"
	run "$T/sbin/x7-bugreport"
	rep=$(cat "$T/out")
	check "PIN the report is written" eval '[ "$lrc" = 0 ] && [ -f "$rep" ]'
	check "PIN no button press from old logs is in the report" no_presses "$rep"
	check "PIN ...the frontend's two error logs are in it, through the same filter" eval \
		'grep -q "^== frontend errors (" "$rep" && grep -q "^== frontend errors before a crash (" "$rep"'
	check "PIN ...POWER, volume, FN, the jack and the FN log stay" diag_kept "$rep"
	check "PIN ...the /run files are redacted" eval \
		'! grep -qE "run-secret|run-name" "$rep" && grep -qx "video_vsync = \"true\"" "$rep"'
	check "PIN ...and its header says what it holds" grep -q "never the PIN. Read it before posting" "$rep"
	rm -rf "$T/share"	# X7DATA not mounted: the safe menu's report
	run "$T/sbin/x7-bugreport"
	check "PIN without X7DATA the report is still written" \
		eval '[ "$lrc" = 0 ] && [ -f "$(cat "$T/out")" ]'
	prep "$OVL/usr/sbin/x7-report" "$T/sbin/x7-report"
	run "$T/sbin/x7-report" session
	check "PIN the session report drops old button lines from the event log" \
		eval 'sed -n "/== console events/,/== system log/p" "$T/out" > "$T/ev" &&
		no_presses "$T/ev" && grep -qF "BUTTON POWER pressed" "$T/ev"'

	# the report an older system left on the boot partition
	old_pin_log > "$L/last-session.log"
	prep "$OVL/etc/init.d/S20x7usb" "$T/initd/S20x7usb"
	# (the port opens in x7-usb-gadget: the report must be clean by then)
	printf '#!/bin/sh\ncp "%s" "%s"\n' "$L/last-session.log" "$T/at.open" > "$T/sbin/x7-usb-gadget"
	chmod +x "$T/sbin/x7-usb-gadget"
	run "$T/initd/S20x7usb" start
	check "PIN S20x7usb: before the port opens, the presses are out of an old last-session.log" \
		eval 'no_presses "$T/at.open" && diag_kept "$T/at.open"'
	check "PIN ...and it stays that way" eval \
		'no_presses "$L/last-session.log" && diag_kept "$L/last-session.log" &&
		[ ! -e "$L/last-session.log.x7new" ]'
	cp "$L/last-session.log" "$T/scrubbed"
	: > "$EV"
	run "$T/initd/S20x7usb" start
	check "PIN ...and leaves a clean one unwritten" eval \
		'cmp -s "$T/scrubbed" "$L/last-session.log" && ! grep -q "mv .*last-session" "$EV" &&
		[ ! -e "$L/last-session.log.x7new" ] && [ ! -e "$T/tmp/x7-last-session" ]'

	# it cannot be cleaned (the copy back, then the filter): deleted
	old_pin_log > "$L/last-session.log"
	stub cp 'exit 1'
	run "$T/initd/S20x7usb" start
	check "PIN a report that cannot be written clean is deleted, the start goes on" eval \
		'[ "$lrc" = 0 ] && [ ! -e "$L/last-session.log" ] && [ ! -e "$L/last-session.log.x7new" ]'
	make_stubs
	old_pin_log > "$L/last-session.log"
	echo 'exit 1' > "$T/libexec/x7-keyscrub"
	run "$T/initd/S20x7usb" start
	check "PIN ...and so is one the filter fails on" eval \
		'[ "$lrc" = 0 ] && [ ! -e "$L/last-session.log" ]'
}

t_oldreports() {	# reports an older system left on the card are cleaned once
	new_env oldrep
	local L=$T/boot/x7game/logs M=$T/boot/x7game/reports-scrubbed i a b c
	prep "$OVL/etc/init.d/S99x7done" "$T/initd/S99x7done"
	printf '#!/bin/sh\necho report\n' > "$T/sbin/x7-report"
	chmod +x "$T/sbin/x7-report"
	stub dmesg ':'
	# (the job is in the background: wait for its mark)
	start_done() {
		run "$T/initd/S99x7done" start
		for i in $(seq 100); do
			[ -e "$M" ] && break
			sleep 0.1
		done
		sleep 0.2
	}
	# (for a start that leaves no mark: the job holds fd 9 until it ends)
	start_ran() {
		run "$T/initd/S99x7done" start 9>&1 | cat
	}
	# the report is the filter's whole output for what it was, byte for byte
	scrubbed() {	# scrubbed <report> <what it was>
		/bin/sh "$OVL/usr/libexec/x7-keyscrub" < "$2" | cmp -s - "$1"
	}
	a=$L/bugreport-20260101-000000.txt
	b=$L/bugreport-up-55s.txt
	c=$L/bugreport-20260103-000000.txt
	{ old_pin_log; echo "== end of report =="; } > "$a"
	{ echo "nothing to hide"; echo "== end of report =="; } > "$b"
	mkdir "$c"	# cannot be cleaned: stays
	touch -d '2026-01-01 10:00:00' "$a" "$b"
	cp "$a" "$T/a.was"
	: > "$EV"
	start_done
	check "OLD the start marks the reports cleaned" test -e "$M"
	check "OLD ...the presses are gone from the old report, the rest stays" eval \
		'no_presses "$a" && diag_kept "$a" && [ "$(tail -n 1 "$a")" = "== end of report ==" ]'
	check "OLD ...and nothing else is: the whole report, byte for byte" scrubbed "$a" "$T/a.was"
	check "OLD ...its date is kept (the newest reports are kept by date)" \
		[ "$(date -r "$a" '+%F %T')" = "2026-01-01 10:00:00" ]
	check "OLD ...no report deleted, no temporary left" \
		eval '[ -f "$a" ] && [ -f "$b" ] && [ -d "$c" ] && [ ! -e "$L/.scrub.tmp" ]'
	check "OLD ...a clean report is not rewritten" eval '! grep -q "mv $b" "$EV"'
	{ old_pin_log; echo "== end of report =="; } > "$a"
	start_done
	check "OLD ...and it is done once: a later start reads no report" eval '! no_presses "$a"'

	# the clean copy cannot be written: the report stays whole
	rm -f "$M"
	cp "$a" "$T/before"
	mkdir "$L/.scrub.tmp"
	start_ran
	check "OLD a report whose clean copy cannot be written stays as it was" cmp -s "$a" "$T/before"
	check "OLD ...and the reports are not marked cleaned" [ ! -e "$M" ]
	check "OLD ...nothing is put in a folder of that name" rmdir "$L/.scrub.tmp"

	# one of two reports cannot be cleaned: no mark, the other one is done,
	# and a later start with room does the rest
	local d=$L/bugreport-20260104-000000.txt B=$L/boot.log R=$T/run/x7-old-reports rep
	two_reports() {
		rm -rf "$M" "$c" "$R"
		make_stubs
		install_scripts
		{ old_pin_log; echo "== end of report =="; } > "$a"
		{ echo "REPORT-TWO"; old_pin_log; echo "== end of report =="; } > "$d"
		cp "$d" "$T/before"
		touch -d '2026-01-04 10:00:00' "$d"
	}
	left_for_later() {	# left_for_later <what failed>
		check "OLD $1: no mark" [ ! -e "$M" ]
		check "OLD $1: the report is whole, the other one cleaned, no temporary left" eval \
			'cmp -s "$d" "$T/before" && no_presses "$a" && diag_kept "$a" &&
			[ ! -e "$L/.scrub.tmp" ] && [ ! -e "$T/tmp/x7-old-report" ]'
		check "OLD $1: boot.log names the report, and only it" eval \
			'grep -q "button presses.*bugreport-20260104-000000.txt" "$B" &&
			! grep -q "bugreport-20260101" "$B"'
		check "OLD $1: ...and so does the file in /run, for the next report" eval \
			'grep -q "button presses.*bugreport-20260104-000000.txt" "$R" &&
			! grep -q "bugreport-20260101" "$R"'
	}
	# the filter ends short with an error (sed on a full card)
	two_reports
	cat > "$T/libexec/x7-keyscrub" <<EOF
t=$T/tmp/ks; cat > "\$t"
if grep -q REPORT-TWO "\$t"; then head -n 3 "\$t"; rm -f "\$t"; exit 4; fi
/bin/sh "$OVL/usr/libexec/x7-keyscrub" < "\$t"; rm -f "\$t"
EOF
	start_ran
	left_for_later "the filter fails"
	# ...ends short and says nothing
	two_reports
	cat > "$T/libexec/x7-keyscrub" <<EOF
t=$T/tmp/ks; cat > "\$t"
if grep -q REPORT-TWO "\$t"; then head -n 3 "\$t"; rm -f "\$t"; exit 0; fi
/bin/sh "$OVL/usr/libexec/x7-keyscrub" < "\$t"; rm -f "\$t"
EOF
	start_ran
	left_for_later "a short copy"
	# no room for the copy on the card
	two_reports
	stub cat 'case "$1" in */x7-old-report)
	if "$REAL/grep" -q REPORT-TWO "$1"; then "$REAL/head" -n 3 "$1"; exit 1; fi ;;
esac
exec "$REAL/cat" "$@"'
	start_ran
	left_for_later "no room for the copy"
	rm -f "$T/stub/cat"
	# the filter gives nothing and says nothing, and the report ends in an
	# empty line (so the last lines agree): never an empty file in its place
	two_reports
	{ echo "REPORT-TWO"; old_pin_log; echo; } > "$d"
	cp "$d" "$T/before"
	cat > "$T/libexec/x7-keyscrub" <<EOF
t=$T/tmp/ks; cat > "\$t"
if grep -q REPORT-TWO "\$t"; then rm -f "\$t"; exit 0; fi
/bin/sh "$OVL/usr/libexec/x7-keyscrub" < "\$t"; rm -f "\$t"
EOF
	start_ran
	left_for_later "an empty copy"
	# a read error part way: BusyBox sed takes it for the end and exits 0,
	# and tail, stopped at the same place, gives the same last line - but
	# says so in its status
	two_reports
	cat > "$T/libexec/x7-keyscrub" <<EOF
t=$T/tmp/ks; cat > "\$t"
if grep -q REPORT-TWO "\$t"; then head -n 3 "\$t"; rm -f "\$t"; exit 0; fi
/bin/sh "$OVL/usr/libexec/x7-keyscrub" < "\$t"; rm -f "\$t"
EOF
	stub tail 'case "$3" in */bugreport-20260104-000000.txt)
	"$REAL/head" -n 3 "$3" | "$REAL/tail" -n 1; exit 1 ;;
esac
exec "$REAL/tail" "$@"'
	start_ran
	left_for_later "a read error"
	rm -f "$T/stub/tail"
	# the copy cannot take the report's place
	two_reports
	stub mv 'for a; do last=$a; done
case "$last" in */bugreport-20260104-000000.txt) exit 1 ;; esac
exec "$REAL/mv" "$@"'
	start_ran
	left_for_later "the rename fails"
	# the next start has room; a.txt is clean by now and counts as done
	make_stubs
	install_scripts
	# (each sync says whether the mark was there yet)
	stub sync 'if test -e "$T/boot/x7game/reports-scrubbed"; then echo "sync marked"
else echo sync; fi >> "$EV"
exec "$REAL/sync"'
	: > "$EV"
	start_ran
	check "OLD the next start with room cleans it and writes the mark" eval \
		'[ -e "$M" ] && no_presses "$d" && diag_kept "$d" && grep -qx REPORT-TWO "$d" &&
		[ "$(tail -n 1 "$d")" = "== end of report ==" ] &&
		[ "$(date -r "$d" "+%F %T")" = "2026-01-04 10:00:00" ]'
	check "OLD ...the whole report, byte for byte" scrubbed "$d" "$T/before"
	check "OLD ...a sync puts the replaced report on the card before the mark" awk '
		/^mv .*\/bugreport-[^\/]*\.txt$/ { replaced = 1; synced = 0 }
		/^sync$/ { synced = 1 }
		/^sync marked$/ { ok = replaced && synced; exit }
		END { exit !ok }' "$EV"
	check "OLD ...the already clean one is not rewritten" eval '! grep -q "mv $a" "$EV"'
	check "OLD ...and boot.log says nothing of it" eval '! grep -q "button presses" "$B"'
	check "OLD ...a later start reads no report" eval \
		': > "$EV"; start_done; ! grep -q "^cmp " "$EV"'

	# not ending like a report of ours once the presses are out: kept as it
	# is, tried at every start, nothing written for it
	rm -f "$M" "$d" "$R"
	printf 'notes\n[  1.00] BUTTON A pressed\n' > "$d"
	cp "$d" "$T/before"
	: > "$EV"
	start_ran
	check "OLD a file that does not end like a report is kept, not marked, no copy made" eval \
		'[ ! -e "$M" ] && cmp -s "$d" "$T/before" && ! grep -q "mv $L/bugreport" "$EV" &&
		[ ! -e "$L/.scrub.tmp" ]'
	check "OLD ...and it is tried again at the next start, the same" eval \
		'start_ran; [ ! -e "$M" ] && cmp -s "$d" "$T/before" && grep -q "button presses" "$B"'
	# the next report says which older one still holds presses
	run "$T/sbin/x7-bugreport"
	rep=$(cat "$T/out")
	check "OLD ...the next bug report names the report that still holds presses" eval \
		'[ "$lrc" = 0 ] && [ -f "$rep" ] &&
		grep -q "button presses are still in x7game/logs/bugreport-20260104-000000.txt" "$rep"'
}

t_sys6() {	# SYS-6: a torn FAT32 boot sector is never formatted
	new_env sys6
	# the frontend and x7-browser execl() x7-datarepair (a checkout that
	# loses the mode, as on a Windows drive, builds an image where the
	# repair fails with EACCES)
	check "SYS-6 x7-datarepair is executable in the source tree" \
		[ -x "$OVL/usr/sbin/x7-datarepair" ]
	check "SYS-6 ...and so is the lock fragment it sources" \
		[ -x "$OVL/usr/libexec/x7-lock.sh" ]
	local card=$T/card.img fs=$T/fs.img
	if ! command -v mkfs.vfat > /dev/null; then
		echo "note: no mkfs.vfat: SYS-6 probe test skipped"
	else
		mkfs.vfat -F 32 -s 1 -C "$fs" 70000 > /dev/null 2>&1
		head -c $((2048 * 512)) /dev/zero > "$card"
		cat "$fs" >> "$card"
		"$WORK/x7-datapart" probe "$card" 2048 > "$T/probe1"
		check "SYS-6 a FAT32 data partition probes as fat32" grep -qx fs=fat32 "$T/probe1"
		dd if=/dev/zero of="$card" bs=512 seek=2048 count=1 conv=notrunc 2> /dev/null
		"$WORK/x7-datapart" probe "$card" 2048 > "$T/probe2"
		check "SYS-6 ...with its boot sector torn: unknown (its backup is good), not none" \
			grep -qx fs=unknown "$T/probe2"
		# a good main boot sector never needs its backups (review follow-up):
		# an unreadable backup must not keep a healthy X7DATA from mounting
		if [ -n "${FAILREAD:-}" ]; then
			head -c $((2048 * 512)) /dev/zero > "$card"
			cat "$fs" >> "$card"
			X7_TEST_PREAD_FAIL_FROM=$(((2048 + 6) * 512)) LD_PRELOAD=$FAILREAD \
				"$WORK/x7-datapart" probe "$card" 2048 > "$T/probe2b" 2> "$T/probe2b.err"
			check "SYS-6 a good main boot sector with an unreadable backup: still fat32" \
				grep -qx fs=fat32 "$T/probe2b"
		fi
		"$WORK/x7-datapart" fat-state "$fs" > "$T/fs1"
		check "SYS-6 fat-state reads a clean FAT32" grep -qx dirty=0 "$T/fs1"
		# nothing at all where the data partition starts (zeros, backups
		# too): a card that gets X7DATA made at its first start
		head -c $((2048 * 512 + 70000 * 1024)) /dev/zero > "$card"
		"$WORK/x7-datapart" probe "$card" 2048 > "$T/probe3"
		check "SYS-6 a zeroed data area probes as none" grep -qx fs=none "$T/probe3"

		# A boot sector that cannot be read is not an empty one (review
		# M2): the probe fails instead, so S05x7data below never formats.
		if [ -n "${FAILREAD:-}" ]; then
			truncate -s $((2048 * 512 + 70000 * 1024)) "$card"
			local rc
			X7_TEST_PREAD_FAIL_FROM=$((2048 * 512)) LD_PRELOAD=$FAILREAD \
				"$WORK/x7-datapart" probe "$card" 2048 > "$T/probe4" 2> "$T/probe4.err"
			rc=$?
			check "SYS-6 an unreadable data boot sector: the probe fails" [ "$rc" != 0 ]
			check "SYS-6 ...and says why" \
				grep -q "cannot read the data partition's boot sector" "$T/probe4.err"
			check "SYS-6 ...printing nothing a caller could take for fs=none" \
				test ! -s "$T/probe4"
			X7_TEST_PREAD_FAIL_FROM=$(((2048 + 6) * 512)) LD_PRELOAD=$FAILREAD \
				"$WORK/x7-datapart" probe "$card" 2048 > /dev/null 2> "$T/probe5.err"
			rc=$?
			check "SYS-6 an unreadable backup boot sector: the probe fails too" [ "$rc" != 0 ]
			check "SYS-6 ...naming the backup" \
				grep -q "backup boot sector" "$T/probe5.err"
		else
			echo "note: no read-error hook: the unreadable-card cases are skipped"
		fi
	fi
	# x7-datarepair's remount: a partition that now probes as nothing (and
	# no partition 2: a re-flashed card) is left alone, not formatted
	rm -f "$T/sbin/x7-datapart" "$T/probed"
	stub x7-datapart-stub 'case "$1" in
probe) fs=none; test -e "$T/probed" || fs=fat32; : > "$T/probed"
grep -q "^mkfs.exfat" "$EV" && fs=exfat	# (the card keeps what mkfs wrote)
echo "card_sectors=4000000 start=2097152 data_sectors=1902848 too_small=0
entry1=ok entry2=absent entry2_sectors=0 fs=$fs fs_sectors=0 dirty=0" | tr " " "\n" ;;
*) exit 1 ;;
esac'
	ln -s "$T/stub/x7-datapart-stub" "$T/sbin/x7-datapart"
	: > "$T/dev/mmcblk0p4"
	echo fat32 > "$T/run/x7-data.dirty"
	echo "$T/share" >> "$T/mounted"
	run "$T/sbin/x7-datarepair"
	check "SYS-6 x7-datarepair checks the card" has "fsck.fat"
	check "SYS-6 ...and its remount never formats" eval '! has mkfs.exfat'
	check "SYS-6 ...and gives its lock back" [ ! -d "$T/run/x7-datarepair.lock" ]
	check "SYS-6 S05x7data start still formats an empty card (first start)" sh -c '
		: > "$0/events"; env -i PATH="$0/stub:$0/real" $1 "$0/initd/S05x7data" start > /dev/null 2>&1
		grep -q mkfs.exfat "$0/events"' "$T" "$SHC"
	# ...but never a card whose boot sector cannot be read (review M2)
	if [ -n "${FAILREAD:-}" ]; then
		# 1 GiB (S05's START) plus a data area big enough to be formatted
		truncate -s $((2097152 * 512 + 100 * 1024 * 1024)) "$T/dev/mmcblk0"
		: > "$T/dev/mmcblk0p4"
		rm -f "$T/sbin/x7-datapart"
		cat > "$T/sbin/x7-datapart" <<EOF
#!/bin/sh
X7_TEST_PREAD_FAIL_FROM=$((2097152 * 512)) LD_PRELOAD=$FAILREAD exec "$WORK/x7-datapart" "\$@"
EOF
		chmod +x "$T/sbin/x7-datapart"
		: > "$EV"
		run "$T/initd/S05x7data" start
		check "SYS-6 S05x7data does not format a card it cannot read" eval '! has mkfs.exfat'
		check "SYS-6 ...and tells the user it was left alone" \
			grep -q "could not read the card" "$T/run/x7-data.state"
		rm -f "$T/run/x7-data.dirty"
		run "$T/sbin/x7-datarepair"
		check "SYS-6 a hand-run repair on an unreadable card says so (not 'no file system')" \
			eval '[ "$lrc" = 3 ] && grep -q "could not be read" "$T/out" &&
			! grep -q "no exFAT" "$T/out"'
	fi
	# fsck.fat's memory: a FAT32 X7DATA with too many clusters is refused
	# (a 128 GB card's two FAT copies alone need ~50 MB, more than the
	# console can spare with the frontend resident), with a boot sector
	# a few bytes short of the limit still checked
	rm -f "$T/run/x7-data.dirty"
	stub x7-datapart-stub 'case "$1" in
probe) echo "card_sectors=4000000 start=2097152 data_sectors=1902848 too_small=0
entry1=ok entry2=absent entry2_sectors=0 fs=fat32 fs_sectors=1902848 dirty=0" | tr " " "\n" ;;
*) exit 1 ;;
esac'
	rm -f "$T/sbin/x7-datapart"
	ln -s "$T/stub/x7-datapart-stub" "$T/sbin/x7-datapart"
	mkfat_bpb() {	# a plausible FAT32 boot sector: bps, sectors/cluster, total
		: > "$T/dev/mmcblk0p4"
		printf '\000\002' | dd of="$T/dev/mmcblk0p4" bs=1 seek=11 conv=notrunc 2> /dev/null
		printf "\\$2" | dd of="$T/dev/mmcblk0p4" bs=1 seek=13 conv=notrunc 2> /dev/null
		printf "$3" | dd of="$T/dev/mmcblk0p4" bs=1 seek=32 conv=notrunc 2> /dev/null
	}
	mkfat_bpb 512 010 '\100\170\375\001'	# 25,000,000 sectors / 8 = 3,125,000 clusters
	run "$T/sbin/x7-datarepair"
	check "SYS-6 a FAT32 card too big to check is refused, not checked" \
		eval '[ "$lrc" = 3 ] && ! has fsck.fat'
	check "SYS-6 ...saying to check the card on a PC" \
		grep -q "too many clusters to check here" "$T/out"
	check "SYS-6 ...without unmounting X7DATA" grep -qx "$T/share" "$T/mounted"
	mkfat_bpb 512 010 '\000\066\156\001'	# 24,000,000 sectors / 8 = 3,000,000: allowed
	run "$T/sbin/x7-datarepair"
	check "SYS-6 a card just under the cluster limit is still checked" \
		eval '[ "$lrc" = 0 ] && has fsck.fat'
	# and a card whose boot sector cannot be read: fsck's business, not refused
	: > "$T/dev/mmcblk0p4"
	run "$T/sbin/x7-datarepair"
	check "SYS-6 an unreadable FAT32 boot sector is left to fsck" has fsck.fat
	# a marker from before a PC reformatted the card: nothing is written
	echo exfat > "$T/run/x7-data.dirty"
	: > "$EV"
	run "$T/sbin/x7-datarepair"
	check "SYS-6 marker exfat, card FAT32: exit 3, no fsck of either kind" \
		eval '[ "$lrc" = 3 ] && ! has fsck && grep -qx "$T/share" "$T/mounted"'
	check "SYS-6 ...saying what differs" \
		grep -q "now reads as fat32, not exfat" "$T/out"
	stub x7-datapart-stub 'exit 1'
	: > "$EV"
	run "$T/sbin/x7-datarepair"
	check "SYS-6 a marker but a card that cannot be probed: exit 3, no fsck" \
		eval '[ "$lrc" = 3 ] && ! has fsck && grep -q "could not be read" "$T/out"'
}

t_lostformat() {	# LOST: a card that takes every write and keeps none of it
	# (a fake or worn-out card: mkfs and the kernel see no error. It used to
	# get its partition 2 all the same, which a PC then showed as RAW, and
	# every later start left it alone)
	new_env lostformat
	local card=$T/dev/mmcblk0
	# the flashed image's partition table: partition 1 and no partition 2,
	# and 100 MiB of zeros where X7DATA goes
	rm -f "$card"
	truncate -s $((2097152 * 512 + 100 * 1024 * 1024)) "$card"
	printf '\014\000\000\000\000\010' | dd of="$card" bs=1 seek=450 conv=notrunc 2> /dev/null
	printf '\125\252' | dd of="$card" bs=1 seek=510 conv=notrunc 2> /dev/null
	: > "$T/dev/mmcblk0p4"
	cp "$card" "$T/before.img"
	run "$T/initd/S05x7data" start
	check "LOST the first start formats the card" has "^mkfs.exfat"
	check "LOST ...finds nothing there afterwards and says so on the screen" \
		has "^say X7 Game: .*does not keep what is written to it"
	check "LOST ...and in X7DATA's state, for the menu and the report" \
		grep -q "does not keep what is written to it" "$T/run/x7-data.state"
	check "LOST ...writes no partition 2 (a PC would show it as RAW)" \
		cmp -s "$card" "$T/before.img"
	check "LOST ...mounts nothing and offers no repair" \
		eval '! has "^mount " && [ ! -e "$T/run/x7-data.dirty" ]'
	: > "$EV"
	run "$T/initd/S05x7data" start
	check "LOST the next start tries again" has "^mkfs.exfat"
	# the same card, keeping what mkfs writes: the boot sector of an exFAT
	# of 204800 sectors, as x7-datapart reads it
	stub mkfs.exfat 'echo "mkfs.exfat $*" >> "$EV"
put() { printf "$2" | "$REAL/dd" of="$T/dev/mmcblk0" bs=1 seek=$((2097152 * 512 + $1)) conv=notrunc 2>/dev/null; }
put 3 "EXFAT   "; put 72 "\000\040\003"; put 108 "\011"; put 510 "\125\252"'
	: > "$EV"
	run "$T/initd/S05x7data" start
	check "LOST a card that keeps it: formatted, mounted, X7DATA created" \
		eval 'has "^mkfs.exfat" && has "^mount -t exfat" && grep -q "X7DATA created" "$T/run/x7-data.state"'
	check "LOST ...with partition 2 in the table" \
		eval '"$WORK/x7-datapart" probe "$card" 2097152 | grep -qx entry2=ours'
	rm -f "$card" "$T/before.img"
}

t_sys15() {	# SYS-15: X7DATA that will not mount: the repair is offered
	new_env sys15
	rm -f "$T/sbin/x7-datapart"
	stub x7-datapart-stub 'case "$1" in
probe) echo "card_sectors=4000000 start=2097152 data_sectors=1902848 too_small=0
entry1=ok entry2=$(cat "$T/entry2") entry2_sectors=0 fs=exfat fs_sectors=0 dirty=0" | tr " " "\n" ;;
esac'
	ln -s "$T/stub/x7-datapart-stub" "$T/sbin/x7-datapart"
	stub fsck.exfat 'echo "fsck.exfat $*" >> "$EV"'
	: > "$T/dev/mmcblk0p4"
	touch "$T/fail.mount"
	# a first format cut short: exFAT by its boot sector, no partition 2
	local e
	for e in absent ours; do
		echo "$e" > "$T/entry2"
		rm -f "$T/run/x7-data.dirty"
		: > "$EV"
		run "$T/initd/S05x7data" start
		check "SYS-15 no mount (partition 2 $e): the repair is offered, nothing formatted or checked" \
			eval '[ "$(cat "$T/run/x7-data.dirty")" = exfat ] && ! has mkfs && ! has fsck'
	done
	run "$T/sbin/x7-datarepair"
	check "SYS-15 a check that cannot make it mount: exit 2, copy the files off before any format" \
		eval '[ "$lrc" = 2 ] && has fsck.exfat && ! has mkfs &&
		grep -q "copy your files off first. Format it only if that fails" "$T/out"'
	echo exfat > "$T/run/x7-data.dirty"
	rm -f "$T/fail.mount"
	run "$T/sbin/x7-datarepair"
	check "SYS-15 one that can: exit 0, nothing about formatting" \
		eval '[ "$lrc" = 0 ] && ! grep -qi "format" "$T/out"'
	# a computer formatted it: "mount" makes the folders again (the
	# settings changed meanwhile are written into one of them)
	rm -rf "$T/share"
	mkdir "$T/share"
	grep -vx "$T/share" "$T/mounted" > "$T/mounted.new"
	mv "$T/mounted.new" "$T/mounted"
	run "$T/initd/S05x7data" mount
	check "SYS-15 mount makes the folders a formatted card is without" \
		eval '[ -d "$T/share/system" ] && [ -f "$T/share/README.txt" ]'
}

t_sys9() {	# SYS-9: X7DATA closed at power-off even when busy for a moment
	new_env sys9
	echo "$T/share" >> "$T/mounted"
	echo 3 > "$T/umount.fails"
	run "$T/initd/S05x7data" stop
	check "SYS-9 a busy X7DATA is unmounted on a later try" eval '! grep -qx "$T/share" "$T/mounted"'
	check "SYS-9 ...after 4 tries" [ "$(grep -c '^umount' "$EV")" = 4 ]
	: > "$EV"
	echo "$T/share" >> "$T/mounted"
	echo 99 > "$T/umount.fails"
	local t0
	t0=$(date +%s)
	run "$T/initd/S05x7data" stop
	check "SYS-9 one that stays busy: 10 tries, then read-only" \
		eval '[ "$(grep -c "^umount" "$EV")" = 10 ] && has "remount,ro"'
	check "SYS-9 ...and power-off does not wait long" [ $(($(date +%s) - t0)) -le 3 ]
	check "SYS-9 ...said in the kernel log" grep -q "made read-only" "$T/dev/kmsg"
}

t_sys16() {	# SYS-16: power-off never cuts a repair of X7DATA short
	new_env sys16
	rm -f "$T/sbin/x7-datapart"
	stub x7-datapart-stub 'echo "card_sectors=4000000 start=2097152 data_sectors=1902848 too_small=0
entry1=ok entry2=ours entry2_sectors=1902848 fs=exfat fs_sectors=1902848 dirty=1" | tr " " "\n"'
	ln -s "$T/stub/x7-datapart-stub" "$T/sbin/x7-datapart"
	: > "$T/dev/mmcblk0p4"
	stub fsck.exfat ': > "$T/fsck.started"; "$REAL/sleep" 2; echo "fsck.exfat done" >> "$EV"'
	echo exfat > "$T/run/x7-data.dirty"
	echo "$T/share" >> "$T/mounted"
	# as from the frontend: the signals reach its whole process group
	env -i PATH="$T/stub:$T/real" HOME="$T" setsid $SHC "$T/sbin/x7-datarepair" > "$T/out" 2>&1 &
	local bg=$! i=0 pg
	while [ ! -e "$T/fsck.started" ] && [ $i -lt 100 ]; do sleep 0.1; i=$((i + 1)); done
	pg=$(cat "$T/run/x7-datarepair.lock/pid" 2>/dev/null)
	kill -HUP -- "-${pg:-x}" 2>/dev/null
	kill -TERM -- "-${pg:-x}" 2>/dev/null
	wait "$bg" 2>/dev/null
	i=0
	while [ -e "$T/run/x7-datarepair.lock" ] && [ $i -lt 100 ]; do sleep 0.1; i=$((i + 1)); done
	check "SYS-16 SIGHUP and SIGTERM during a repair: the checker finishes" has "fsck.exfat done"
	check "SYS-16 ...then X7DATA is mounted again and the lock given back" \
		eval 'grep -qx "$T/share" "$T/mounted" && [ ! -e "$T/run/x7-datarepair.lock" ]'

	# rcK waits, saying so
	new_env sys16b
	lock_holder x7-datarepair
	local live=$holder_pid
	mkdir "$T/run/x7-datarepair.lock"
	echo "$live" > "$T/run/x7-datarepair.lock/pid"
	# the repair ends while power-off waits (a real wait: BusyBox ash runs
	# its own sleep, not a stub)
	rm -f "$T/stub/sleep"
	( "$T/real/sleep" 2; rm -rf "$T/run/x7-datarepair.lock" ) &
	local ender=$! t0
	t0=$(date +%s)
	: > "$EV"
	run "$T/initd/S90x7games" stop
	check "SYS-16 power-off during a repair: says it waits" has "say .*being repaired"
	check "SYS-16 ...goes on once it has ended" \
		eval '[ $(($(date +%s) - t0)) -ge 1 ] && [ $(($(date +%s) - t0)) -le 30 ] &&
		[ ! -e "$T/run/x7-datarepair.lock" ] && ! grep -q "still runs" "$T/dev/kmsg" 2>/dev/null'
	wait "$ender" 2> /dev/null
	# the bound, counted with a stub where the shell uses it
	if [ "$SHN" != busybox ]; then
		mkdir "$T/run/x7-datarepair.lock"
		echo "$live" > "$T/run/x7-datarepair.lock/pid"
		stub sleep 'echo "sleep $*" >> "$EV"'
		: > "$EV"
		run "$T/initd/S90x7games" stop
		check "SYS-16 one that never ends: 180 seconds, then on, noted" \
			eval '[ "$(grep -c "^sleep 1" "$EV")" = 180 ] && grep -q "still runs" "$T/dev/kmsg"'
	fi
	# one that starts after the first look (as the frontend is stopped)
	rm -rf "$T/run/x7-datarepair.lock"
	rm -f "$T/stub/sleep"
	echo "$live" > "$T/live.pid"
	stub pidof 'case "$*" in
x7-frontend) mkdir "$T/run/x7-datarepair.lock" && cp "$T/live.pid" "$T/run/x7-datarepair.lock/pid"
	( "$REAL/sleep" 2; rm -rf "$T/run/x7-datarepair.lock" ) > /dev/null 2>&1 & ;;
esac
exit 1'
	: > "$EV"
	run "$T/initd/S90x7games" stop
	check "SYS-16 a repair begun as power-off did: waited for too" \
		eval 'has "say .*being repaired" && [ ! -e "$T/run/x7-datarepair.lock" ]'
	rm -f "$T/stub/pidof"
	mkdir -p "$T/run/x7-datarepair.lock"
	cp "$T/live.pid" "$T/run/x7-datarepair.lock/pid"
	kill "$live" 2> /dev/null
	wait "$live" 2> /dev/null
	: > "$EV"
	run "$T/initd/S90x7games" stop
	check "SYS-16 a dead repair's lock: no wait, nothing said" eval '! has "^say"'
}

t_poff() {	# S90x7games at power-off: SIGTERM, a bounded wait, then SIGKILL
	local fake=$WORK/x7-fakegame
	if [ -z "${FAKEGAME:-}" ]; then
		echo "note: no fake game build: the power-off game tests are skipped"
		return
	fi
	if ! command -v pgrep > /dev/null; then
		echo "note: no pgrep: the power-off game tests are skipped"
		return
	fi
	# An env that waits for real (the 5 s the frontend gives a game before
	# its own SIGKILL, GAME_KILL_MS, is what is tested), a pidof that sees
	# only this run's fakes - games, apps, the frontend (the marker in
	# their environment: another suite may run beside this one) - and skips
	# zombies, and dmesg kept off the host's kernel log. The prep'd scripts
	# are made executable: rcK runs them itself, not through a shell.
	poff_env() {
		new_env "$1"
		mkdir -p "$T/bin"
		chmod +x "$T"/initd/*
		rm -f "$T/stub/usleep"
		# each wait is written down, in microseconds (see waited); a script
		# that asks for more than 200 is waiting with no end: killed
		printf '#!/bin/sh\necho "$1" >> %s/waits\ntest $(wc -l < %s/waits) -le 200 || kill -9 $PPID\nexec %s/sleep "0.$1"\n' \
			"$T" "$T" "$T/real" > "$T/real/usleep"
		chmod +x "$T/real/usleep"
		stub sleep 'echo "sleep $*" >> "$EV"; echo "${1}000000" >> "$T/waits"
test $(wc -l < "$T/waits") -le 200 || kill -9 $PPID'
		p=$(command -v pgrep) && ln -s "$p" "$T/real/pgrep"
		cat > "$T/stub/pidof" <<EOF
#!/bin/sh
T=$T
# like pidof for the fakes (pgrep on the process name), but only the ones
# of this run (the marker in their environment), a zombie is not listed
# (only init reaps them here), and nothing found exits 1
out=
for n in "\$@"; do
	case "\$n" in
	retroarch|pcsx4all|x7-files|x7-frontend) for p in \$(pgrep -x "\$n"); do
		test "\$(awk '{print \$3}' "/proc/\$p/stat" 2>/dev/null)" = Z && continue
		tr '\000' '\n' < "/proc/\$p/environ" 2>/dev/null |
			grep -qxF "X7TEST_POFF=\$T" || continue
		out="\$out \$p"
	done ;;
	esac
done
test -n "\$out" && printf '%s\n' \$out
[ -n "\$out" ]
EOF
		chmod +x "$T/stub/pidof"
		stub dmesg 'echo "dmesg $*" >> "$EV"'
	}
	# What a run waited, in ms, by the stubs' own account: the clock also
	# counts what a busy PC adds to each pass. S90x7games waits 50 passes of
	# 0.1 s for the games, and 10 more at most after its SIGKILL: 6 s.
	waited() { awk '{ s += $1 } END { printf "%d\n", s / 1000 }' "$T/waits"; }

	# A game that quits on SIGTERM (the copy dies with the signal, as an
	# emulator does once its save went through): gone at once, nothing
	# killed harder.
	poff_env poff1
	cp "$fake" "$T/bin/retroarch"
	X7TEST_POFF="$T" "$T/bin/retroarch" term &
	local t0 t1
	t0=$(date +%s)
	run "$T/initd/S90x7games" stop
	t1=$(date +%s)
	check "POFF a game that exits on SIGTERM: gone" \
		eval '[ -z "$(pgrep -f "$T/bin/retroarch")" ] && [ "$lrc" = 0 ]'
	check "POFF ...no SIGKILL, nothing in the kernel log" \
		eval '[ ! -s "$T/dev/kmsg" ]'
	check "POFF ...without waiting out the 5 s" [ $((t1 - t0)) -lt 5 ]
	pkill -9 -f "$T/bin/retroarch" 2> /dev/null

	# An app that ignores SIGTERM: its whole group (sandbox and the child
	# it keeps) is SIGKILLed after the wait, and X7DATA - unmounted next,
	# as rcK does - is closed only after that.
	poff_env poff2
	cp "$fake" "$T/bin/x7-sandbox"
	X7TEST_POFF="$T" setsid "$T/bin/x7-sandbox" ignorechild &
	local a=$!
	echo "$a" > "$T/run/x7-app.pid"
	check "POFF the fake app is running (test setup)" \
		eval 'kill -0 "$a" 2>/dev/null'
	echo "$T/share" >> "$T/mounted"
	t0=$(date +%s)
	run "$T/initd/S90x7games" stop
	t1=$(date +%s)
	local w
	w=$(waited)
	check "POFF an app that ignores SIGTERM: the group is gone after the wait" \
		eval '[ "$(pgrep -fc "$T/bin/x7-sandbox")" = 0 ]'
	check "POFF ...said in the kernel log, naming the group" \
		grep -q "SIGKILL: app group $a" "$T/dev/kmsg"
	check "POFF ...after about the frontend's 5 s, at most 6 s of waits (waited $w ms, $((t1 - t0)) s on the clock)" \
		eval '[ $((t1 - t0)) -ge 5 ] && [ "$w" -le 6000 ]'
	echo "s90-done" >> "$EV"
	run "$T/initd/S05x7data" stop
	check "POFF ...X7DATA unmounted only after the kill" \
		awk -v t="$T" '$1 == "s90-done" { s = NR }
			/^umount/ && $2 == t"/share" { u = NR } END { exit !(s && u && s < u) }' "$EV"
	check "POFF ...and the unmount succeeded (a clean close)" \
		eval '! grep -qx "$T/share" "$T/mounted"'
	pkill -9 -f "$T/bin/x7-sandbox" 2> /dev/null

	# The app's own process, when x7-launch was a process group leader
	# (the USB shell): x7-sandbox wrote the child's pid there, so the
	# pid file names a /share/apps entry. It must still be ended.
	poff_env poff3
	mkdir -p "$T/share/apps/demo"
	cp "$fake" "$T/share/apps/demo/run.sh"
	X7TEST_POFF="$T" setsid "$T/share/apps/demo/run.sh" ignorechild &
	local b=$!
	echo "$b" > "$T/run/x7-app.pid"
	check "POFF a /share/apps app is running (test setup)" \
		eval 'kill -0 "$b" 2>/dev/null'
	run "$T/initd/S90x7games" stop
	check "POFF an app the pid file names under /share/apps: gone after the wait" \
		eval '[ "$(pgrep -fc "$T/share/apps/demo/run.sh")" = 0 ]'
	pkill -9 -f "$T/share/apps/demo/run.sh" 2> /dev/null

	# The same /share/apps entry, but one that listens for SIGTERM: the
	# marker proves the signal itself reached the app (the ignorechild
	# case above only shows that a SIGKILL got it in the end). S90 must
	# accept that cmdline or it sends nothing at all and no mark appears.
	poff_env poffappterm
	mkdir -p "$T/share/apps/demo"
	cp "$fake" "$T/share/apps/demo/run.sh"
	X7TEST_POFF="$T" X7TEST_APP_MARK="$T/appterm.mark" \
		setsid "$T/share/apps/demo/run.sh" app &
	local c=$!
	echo "$c" > "$T/run/x7-app.pid"
	check "POFF the SIGTERM app is running (test setup)" \
		eval 'kill -0 "$c" 2>/dev/null'
	local t0 t1
	t0=$(date +%s)
	run "$T/initd/S90x7games" stop
	t1=$(date +%s)
	check "POFF an app named under /share/apps gets SIGTERM, not just SIGKILL" \
		test -s "$T/appterm.mark"
	check "POFF ...and it is gone without a SIGKILL" \
		eval '[ -z "$(pgrep -f "$T/share/apps/demo/run.sh")" ] && [ ! -s "$T/dev/kmsg" ]'
	check "POFF ...without waiting out the 5 s" [ $((t1 - t0)) -lt 5 ]
	kill -9 "$c" 2> /dev/null
	wait "$c" 2> /dev/null

	# The frontend flushes on its way out - the settings on /share and the
	# play time on /boot - so it must go while both cards are still there.
	# rcK cannot do it: init signals the respawned services only after its
	# shutdown actions, so S05x7data and S00x7boot would have unmounted
	# the cards first. S90 stops it itself, before S05x7data in rcK's
	# reverse order.
	poff_env poff4
	cp "$fake" "$T/bin/x7-frontend"
	X7TEST_POFF="$T" X7TEST_FRONT_MARK="$T/frontmark" X7TEST_FRONT_EV="$EV" \
		"$T/bin/x7-frontend" frontend &
	local f=$!
	check "POFF the frontend is running (test setup)" \
		eval 'kill -0 "$f" 2>/dev/null'
	echo "$T/share" >> "$T/mounted"
	echo "$T/boot" >> "$T/mounted"
	run "$T/initd/S90x7games" stop
	check "POFF S90 stops the frontend and its flush got through" \
		test -s "$T/frontmark"
	check "POFF ...without killing it harder" eval '[ ! -s "$T/dev/kmsg" ]'
	run "$T/initd/S05x7data" stop
	check "POFF ...the flush came before X7DATA was unmounted" \
		awk -v s="$T/share" '$1 == "frontend-flushed" { fl = NR }
			$1 == "umount" && $2 == s { u = NR }
			END { exit !(fl && u && fl < u) }' "$EV"
	kill -9 "$f" 2> /dev/null
	wait "$f" 2> /dev/null

	# The whole shutdown as rcK runs it: a hung emulator and a hung app
	# both SIGKILLed, then X7DATA and the card unmounted.
	poff_env poff3
	cp "$fake" "$T/bin/pcsx4all"
	cp "$fake" "$T/bin/x7-files"
	cp "$fake" "$T/bin/x7-sandbox"
	X7TEST_POFF="$T" "$T/bin/pcsx4all" ignore &
	local e=$!
	X7TEST_POFF="$T" "$T/bin/x7-files" ignore &
	local xf=$!
	X7TEST_POFF="$T" setsid "$T/bin/x7-sandbox" ignorechild &
	a=$!
	echo "$a" > "$T/run/x7-app.pid"
	check "POFF rcK: the fakes are running (test setup)" \
		eval 'kill -0 "$e" 2>/dev/null && kill -0 "$a" 2>/dev/null && kill -0 "$xf" 2>/dev/null'
	echo "$T/share" >> "$T/mounted"
	: > "$T/dev/kmsg"
	T="$T" SHC="$SHC" perl -pe '
		BEGIN { $T = "\x01T"; $SH = "\x01S" }	# (markers, as in prep)
		s{/etc/init.d/S\?\?\*}{$T/initd/S??*}g;
		s{(?<![\w./-])/usr/libexec/x7-initrun}{$T/libexec/x7-initrun}g;
		s{(?<![\w./-])/usr/libexec/x7-devopts}{$SH $T/libexec/x7-devopts}g;
		s{(?<![\w./-])/run/}{$T/run/}g;
		s{\x01T}{$ENV{T}}g; s{\x01S}{$ENV{SHC}}g;
	' "$OVL/etc/init.d/rcK" > "$T/rcK"
	if ! grep -q "$T/initd/S" "$T/rcK"; then
		bad "POFF rcK: could not move its paths for the test"
		return
	fi
	t0=$(date +%s)
	run "$T/rcK"
	t1=$(date +%s)
	check "POFF rcK: the hung emulator is gone" \
		eval '[ -z "$(pgrep -f "$T/bin/pcsx4all")" ]'
	check "POFF rcK: the hung File Manager is gone too" \
		eval '[ -z "$(pgrep -f "$T/bin/x7-files")" ]'
	check "POFF rcK: the hung app's group is gone" \
		eval '[ "$(pgrep -fc "$T/bin/x7-sandbox")" = 0 ]'
	check "POFF rcK: the kernel log names both" \
		eval 'grep -q "SIGKILL: game" "$T/dev/kmsg" && grep -q "app group $a" "$T/dev/kmsg"'
	check "POFF rcK: X7DATA unmounted after the games" \
		eval '! grep -qx "$T/share" "$T/mounted"'
	check "POFF rcK: the card unmounted after X7DATA" \
		eval '! grep -qx "$T/boot" "$T/mounted"'
	w=$(waited)
	check "POFF rcK: bounded (at most 6 s of waits: waited $w ms, $((t1 - t0)) s on the clock)" \
		[ "$w" -le 6000 ]
	# the runner names each script in the boot log as rcK takes it: the
	# last start script stopped first, S00x7boot (which unmounts the
	# card) last
	local order
	order=$(sed -n 's/^== \(S[0-9][0-9][^ ]*\) == [0-9.]* s$/\1/p' \
		"$T/run/x7-boot-console.log" | tr '\n' ' ')
	# (S07x7kexec only acts on start: its stop is a no-op, but rcK runs it)
	check "POFF rcK runs the stop scripts backwards (S90 before S05x7data)" \
		[ "$order" = "S90x7games S30x7audio S07x7kexec S05x7data S01x7power S00x7boot " ]
	pkill -9 -f "$T/bin/x7-sandbox" 2> /dev/null
	pkill -9 -f "$T/bin/pcsx4all" 2> /dev/null
	pkill -9 -f "$T/bin/x7-files" 2> /dev/null

	# Without the usleep applet (a BusyBox built without it) the 5 s grace
	# must be a sleep, not a spin: a failing usleep stands in for the
	# missing one. A game that ignores SIGTERM and leaves by itself after a
	# few seconds must go without a SIGKILL; without the fallback the loop
	# comes round 50 times at once and kills it straight after the SIGTERM.
	# (sleep is a builtin of the console's shell, so it cannot be counted
	# with a stub here: the SIGKILL is what says the grace was skipped.)
	poff_env poff5
	stub usleep 'exit 127'
	# (the sleep stub of the other tests only logs; this one must wait)
	printf '#!/bin/sh\nexec %s/sleep "$@"\n' "$T/real" > "$T/stub/sleep"
	chmod +x "$T/stub/sleep"
	cp "$fake" "$T/bin/retroarch"
	X7TEST_POFF="$T" "$T/bin/retroarch" late &
	e=$!
	run "$T/initd/S90x7games" stop
	check "POFF no usleep applet: the grace is slept, not skipped" \
		eval '[ ! -s "$T/dev/kmsg" ]'
	check "POFF ...and the game left by itself, as it was going to" \
		eval '[ -z "$(pgrep -f "$T/bin/retroarch")" ]'
	pkill -9 -f "$T/bin/retroarch" 2> /dev/null
}

t_sys8() {	# SYS-8: an installed update is not installed again
	new_env sys8a
	local P=$WORK/u-unknown.x7update
	mkpkg "$P" 2.0 unknown
	cp "$P" "$T/share/u.x7update"
	touch "$T/ro.share"		# X7DATA read-only: the rename fails
	run "$T/sbin/x7-update" --boot
	check "SYS-8 first start: installed and restarted" has "^reboot"
	# the restart: slot B runs, nothing pending, the cards mounted again
	restart_into B
	rm -f "$T/run/x7-update.pending"
	echo "root=$T/dev/mmcblk0p3 rootwait" > "$T/proc/cmdline"
	printf 'X7_VERSION=2.0\nX7_COMMIT=unknown\n' > "$T/etc/x7game-release"
	: > "$EV"
	run "$T/sbin/x7-update" --boot
	check "SYS-8 second start: commit unknown, X7DATA read-only - not installed again" \
		eval '! has "^dd " && ! has "^reboot"'

	new_env sys8b
	local P1=$WORK/u-dev1.x7update P2=$WORK/u-dev2.x7update
	mkpkg "$P1" dev ccccccc one
	mkpkg "$P2" dev ccccccc two
	cp "$P1" "$T/share/u.x7update"
	run "$T/sbin/x7-update" --boot
	restart_into B
	rm -f "$T/run/x7-update.pending"
	echo "root=$T/dev/mmcblk0p3 rootwait" > "$T/proc/cmdline"
	printf 'X7_VERSION=dev\nX7_COMMIT=ccccccc\n' > "$T/etc/x7game-release"
	cp "$P2" "$T/share/u2.x7update"
	: > "$EV"
	# at start-up the running version and commit count as installed (so a
	# power cut before the record never reinstalls over the previous
	# system); a rebuild with the same ones is installed by hand
	run "$T/sbin/x7-update" --boot
	check "SYS-8 at start-up, the same version and commit count as installed" \
		eval '! has "^dd "'
	: > "$EV"
	run "$T/sbin/x7-update" "$T/share/u2.x7update.installed"
	check "SYS-8 a rebuild with the same commit and version installs by hand" \
		eval '[ "$lrc" = 0 ] && has "^dd "'

	# a power cut between the kernel switch and the record: the new
	# system starts without update-installed; its file must not install
	# again over the previous system
	new_env sys8c
	cp "$PKG" "$T/share/u.x7update"
	touch "$T/ro.share"
	run "$T/sbin/x7-update" --boot
	# the record still names an older update: this one's never got written
	echo 0000000000000000000000000000000000000000000000000000000000000000 \
		> "$T/boot/x7game/update-installed"
	restart_into B
	printf 'X7_VERSION=2.0\nX7_COMMIT=bbbbbbb\n' > "$T/etc/x7game-release"
	: > "$EV"
	run "$T/sbin/x7-update" --boot
	check "SYS-8 no record (power cut), the running version: not installed again" \
		eval '! has "^dd " && ! has "^reboot"'
}

t_tries() {	# review S2: cheap checks first; a file that keeps failing stops
	new_env tries
	cp "$PKG" "$T/share/u.x7update"
	echo 0 > "$T/sys/class/power_supply/charger/online"
	echo "battery=100 charger=0" > "$T/sys/bus/platform/devices/x.power/stock_levels"
	run "$T/sbin/x7-update" --boot
	check "S2 battery too low: exit 3 before the file is read through" \
		eval '! has "x7update/root/rootfs.squashfs"'
	echo 1 > "$T/sys/class/power_supply/charger/online"
	touch "$T/fail.dd"
	local i
	for i in 1 2 3; do
		: > "$EV"
		run "$T/sbin/x7-update" --boot
	done
	check "S2 three tries that start writing and fail" eval 'has "^dd " && [ -f "$T/share/u.x7update" ]'
	: > "$EV"
	run "$T/sbin/x7-update" --boot
	check "S2 the fourth start renames the file .failed, writing nothing" \
		eval '! has "^dd " && [ -f "$T/share/u.x7update.failed" ] && [ ! -e "$T/share/u.x7update" ]'
	check "S2 ...and says so in update.log" grep -q "tried 3 times" "$T/boot/x7game/logs/update.log"
	# a fresh copy gets fresh tries
	rm -f "$T/fail.dd"
	cp "$PKG" "$T/share/u.x7update"
	: > "$EV"
	run "$T/sbin/x7-update" --boot
	check "S2 a fresh copy is tried again (and installs)" has "^reboot"
}

t_low1() {	# review A Low 1: the "already installed" branch skips the other
	# waiting files, as a real install does
	new_env low1
	local OLD=$WORK/u-old-1.5.x7update
	mkpkg "$OLD" 1.5 ccccccc
	# an older update file, still waiting on X7DATA next to the new one.
	# Its time is set well back on purpose: find_update picks the newest file
	# by its time, and this one must not be picked.
	cp "$OLD" "$T/share/u-old.x7update"
	touch -d '2020-01-01 00:00:00' "$T/share/u-old.x7update"
	# the state after an install whose power was cut between the kernel
	# switch and the marks: the new system runs (its version and commit in
	# /etc/x7game-release), its own update file is still on X7DATA (the
	# rename did not happen) and update-installed was never written
	printf 'X7_VERSION=2.0\nX7_COMMIT=bbbbbbb\n' > "$T/etc/x7game-release"
	cp "$PKG" "$T/share/u.x7update"
	run "$T/sbin/x7-update" --boot
	check "LOW1 the running file is renamed .installed, nothing written" \
		eval '[ -f "$T/share/u.x7update.installed" ] && ! has "^dd "'
	check "LOW1 ...the older waiting file is skipped as well" \
		[ -f "$T/share/u-old.x7update.skipped" ]
	check "LOW1 ...and nothing is left waiting for the next start" \
		[ ! -f "$T/share/u-old.x7update" ]

	# Two files copied together from a PC have the same time (the console's
	# file times have one second): the name order of the tie must not pick
	# the older one - the version in the manifest decides.
	new_env low1b
	local OLDV=$WORK/u-1.5b.x7update
	mkpkg "$OLDV" 1.5 ccccccc
	cp "$OLDV" "$T/share/a-old.x7update"		# first by name, lower version
	cp "$PKG" "$T/share/z-new.x7update"		# last by name, higher version
	touch -d '2026-01-02 03:04:05' "$T/share/a-old.x7update" "$T/share/z-new.x7update"
	: > "$EV"
	run "$T/sbin/x7-update" --boot
	check "LOW1 two files in the same second: the higher version is installed" \
		eval 'has "^dd " && [ -f "$T/share/z-new.x7update.installed" ]'
	check "LOW1 ...and the other one is only skipped" \
		[ -f "$T/share/a-old.x7update.skipped" ]
	# a later time still beats a higher version: the file put there last is
	# the one meant
	new_env low1c
	cp "$OLDV" "$T/share/b-new.x7update"
	cp "$PKG" "$T/share/a-2.0.x7update"
	touch -d '2026-01-02 03:04:05' "$T/share/a-2.0.x7update"
	touch -d '2026-01-02 03:04:09' "$T/share/b-new.x7update"
	: > "$EV"
	run "$T/sbin/x7-update" --boot
	check "LOW1 a file copied later wins, also over a higher version" \
		eval 'has "^dd " && [ -f "$T/share/b-new.x7update.installed" ]'
}

t_low2() {	# review A Low 2: the user's x7game.cfg lines reach the scripts'
	# variables no more (x7game.conf is read per key / the script's own
	# variables are initialised before it is sourced)
	# a hostile config line (S00x7boot copies such KEY=VALUE lines into
	# /run/x7game.conf): the file given on the command line is installed
	new_env low2a
	printf 'battery_update_level=150\npkg=nowhere\n' > "$T/run/x7game.conf"
	cp "$PKG" "$T/share/u.x7update"
	run "$T/sbin/x7-update" "$T/share/u.x7update"
	check "LOW2 a pkg= line in the settings does not repoint the install" \
		eval '[ "$lrc" = 0 ] && has "^dd " && has "done - type reboot"'
	# the settings are still honoured: the update battery level
	new_env low2b
	echo 0 > "$T/sys/class/power_supply/charger/online"
	echo "battery=150 charger=0" > "$T/sys/bus/platform/devices/x.power/stock_levels"
	printf 'battery_update_level=160\n' > "$T/run/x7game.conf"
	cp "$PKG" "$T/share/u.x7update"
	# (--boot catches install_update's exit and leaves 0: the log says "not now")
	run "$T/sbin/x7-update" --boot
	check "LOW2 the settings still give the battery level (160 over 150: not now)" \
		eval 'grep -q "battery is too low" "$T/boot/x7game/logs/update.log" && ! has "^dd "'
	printf 'battery_update_level=140\n' > "$T/run/x7game.conf"
	: > "$EV" "$T/boot/x7game/logs/update.log"
	run "$T/sbin/x7-update" --boot
	check "LOW2 ...and 140 lets the install go on" has "^reboot"

	# S05x7data: a "created=1" line in the settings must not hide the
	# "not closed cleanly" prompt
	new_env low2c
	printf 'zram_mb=128\n' > "$T/run/x7game.conf"
	stub x7-datapart-stub 'case "$1" in
probe) echo "card_sectors=4000000 start=2097152 data_sectors=1902848 too_small=0
entry1=ok entry2=ours entry2_sectors=1902848 fs=fat32 fs_sectors=1902846 dirty=1" | tr " " "\n" ;;
*) exit 1 ;;
esac'
	ln -sf "$T/stub/x7-datapart-stub" "$T/sbin/x7-datapart"
	: > "$T/dev/mmcblk0p4"
	echo "$T/share" >> "$T/mounted"
	run "$T/initd/S05x7data" start
	check "LOW2 a dirty X7DATA asks for the repair (no created= in the settings)" \
		[ -s "$T/run/x7-data.dirty" ]
	printf 'created=1\n' >> "$T/run/x7game.conf"
	run "$T/initd/S05x7data" start
	check "LOW2 ...and a created=1 line in the settings does not hide it" \
		[ -s "$T/run/x7-data.dirty" ]

	# A dirty X7DATA whose mount fails must still be offered for repair:
	# the marker only says the probe found it dirty, and x7-datarepair
	# works on the unmounted device. It used to be written after a
	# successful mount only, so this case ended with "could not mount" and
	# nothing to press (the prompt is the only way to the repair).
	new_env low2d
	stub x7-datapart-stub 'case "$1" in
probe) echo "card_sectors=4000000 start=2097152 data_sectors=1902848 too_small=0
entry1=ok entry2=ours entry2_sectors=1902848 fs=exfat fs_sectors=1902848 dirty=1" | tr " " "\n" ;;
*) exit 1 ;;
esac'
	ln -sf "$T/stub/x7-datapart-stub" "$T/sbin/x7-datapart"
	: > "$T/dev/mmcblk0p4"
	touch "$T/fail.mount"
	run "$T/initd/S05x7data" start
	check "LOW2 a dirty X7DATA that cannot be mounted still asks for the repair" \
		[ "$(cat "$T/run/x7-data.dirty" 2>/dev/null)" = exfat ]
	check "LOW2 ...and says the mount failed" grep -q "could not mount" "$T/out"
}

t_sys13() {	# SYS-13: one x7-update at a time
	new_env sys13
	cp "$PKG" "$T/share/u.x7update"
	# a running x7-update (its command line says so)
	lock_holder x7-update
	local live=$holder_pid
	mkdir "$T/run/x7-update.lock"
	echo "$live" > "$T/run/x7-update.lock/pid"
	run "$T/sbin/x7-update" "$T/share/u.x7update"
	check "SYS-13 a second run waits (exit 3) while one runs" [ "$lrc" = 3 ]
	check "SYS-13 ...without removing the owner's lock" [ -e "$T/run/x7-update.lock/pid" ]
	check "SYS-13 ...writing nothing" eval '! has "^dd "'
	kill "$live" 2> /dev/null
	wait "$live" 2> /dev/null
	# the pid now belongs to some other program (reused after a kill)
	sleep 30 &
	local other=$!
	echo "$other" > "$T/run/x7-update.lock/pid"
	run "$T/sbin/x7-update" "$T/share/u.x7update"
	check "SYS-13 a lock whose pid is no x7-update any more is taken over" [ "$lrc" = 0 ]
	check "SYS-13 ...and removed at the end" [ ! -e "$T/run/x7-update.lock" ]
	kill "$other" 2> /dev/null
	wait "$other" 2> /dev/null
	# a live pid whose arguments only contain the name (not argv0 or the
	# script) is not its owner: stale, taken over
	sh -c 'sleep 30; :' x7-update &
	local merely=$!
	mkdir "$T/run/x7-update.lock"
	echo "$merely" > "$T/run/x7-update.lock/pid"
	check "SYS-13 the merely-containing lock is in place" \
		[ -e "$T/run/x7-update.lock/pid" ]
	run "$T/sbin/x7-update" --check "$PKG"
	check "SYS-13 a lock whose args merely contain x7-update is taken over" [ "$lrc" = 0 ]
	check "SYS-13 ...and removed at the end too" [ ! -e "$T/run/x7-update.lock" ]
	kill "$merely" 2> /dev/null
	wait "$merely" 2> /dev/null
	# --check reads the whole file off the card: it waits for the lock too
	lock_holder x7-update
	local clive=$holder_pid
	mkdir "$T/run/x7-update.lock"
	echo "$clive" > "$T/run/x7-update.lock/pid"
	: > "$EV"
	run "$T/sbin/x7-update" --check "$PKG"
	check "SYS-13 --check waits (exit 3) while an x7-update runs" \
		eval '[ "$lrc" = 3 ] && ! has "x7update/SHA256SUMS"'
	kill "$clive" 2> /dev/null
	wait "$clive" 2> /dev/null
	rm -rf "$T/run/x7-update.lock"

	# x7-datarepair: two fscks on one FAT would interleave their writes
	new_env sys13b
	stub x7-datapart-stub 'case "$1" in
probe) echo "card_sectors=4000000 start=2097152 data_sectors=1902848 too_small=0
entry1=ok entry2=absent entry2_sectors=0 fs=exfat fs_sectors=1902848 dirty=1" | tr " " "\n" ;;
*) exit 1 ;;
esac'
	rm -f "$T/sbin/x7-datapart"
	ln -s "$T/stub/x7-datapart-stub" "$T/sbin/x7-datapart"
	stub fsck.exfat 'echo "fsck.exfat $*" >> "$EV"'
	: > "$T/dev/mmcblk0p4"
	echo exfat > "$T/run/x7-data.dirty"
	echo "$T/share" >> "$T/mounted"
	lock_holder x7-datarepair
	local flive=$holder_pid
	mkdir "$T/run/x7-datarepair.lock"
	echo "$flive" > "$T/run/x7-datarepair.lock/pid"
	run "$T/sbin/x7-datarepair"
	check "SYS-13 x7-datarepair refuses a second check (exit 3), touching nothing" \
		eval '[ "$lrc" = 3 ] && ! has "^fsck.exfat" && grep -qx "$T/share" "$T/mounted" &&
		[ -e "$T/run/x7-datarepair.lock/pid" ]'
	check "SYS-13 ...saying another check is running" \
		grep -q "another check is running" "$T/out"
	kill "$flive" 2> /dev/null
	wait "$flive" 2> /dev/null

	# the lock is held for the whole run, not only for the install
	# subshell: the mark after it runs locked too (the EXIT trap runs when
	# this run ends, not when a subshell does)
	new_env sys13c
	cp "$PKG" "$T/share/u.x7update"
	run "$T/sbin/x7-update" --boot
	check "SYS-13 renaming the file .installed after the install runs with the lock held" \
		[ "$(cat "$T/lock.at.mark" 2>/dev/null)" = locked ]
}

t_sys11() {	# SYS-11: the time is kept across an update's restart
	new_env sys11
	cp "$PKG" "$T/share/u.x7update"
	run "$T/sbin/x7-update" --boot
	check "SYS-11 the clock is saved before the update's restart" \
		awk -v c="$T/boot/x7game/clock" '$1 == "mv" && $2 == c { s = NR }
		/^umount/ && index($0, "/boot") { u = NR } END { exit !(s && u && s < u) }' "$EV"
	check "SYS-11 ...as one line" grep -Eqx '[0-9]{4}-[0-9]{2}-[0-9]{2} [0-9]{2}:[0-9]{2}:[0-9]{2}' "$T/boot/x7game/clock"
	: > "$EV"
	rm -f "$T/boot/x7game/clock"
	run "$T/initd/S00x7boot" stop
	check "SYS-11 power-off writes the clock next to the old one and renames it" \
		has "mv $T/boot/x7game/clock"
}

t_sys12() {	# SYS-12: a battery near the limit is read 8 times, 50 ms apart
	new_env sys12
	local l P=$T/sys/bus/platform/devices/x.power/stock_levels
	echo 0 > "$T/sys/class/power_supply/charger/online"
	# 12 steps and more above the limit (132): one reading, no wait
	for l in 145 160 255; do
		: > "$EV"
		echo "battery=$l charger=0" > "$P"
		run "$T/initd/S01x7power" start
		check "SYS-12 level $l at power-on: one reading, the start goes on" \
			eval '! has "^usleep" && ! has "^poweroff" && [ "$(cat "$T/run/x7-boot-battery")" = "$l" ]'
	done
	for l in 144 133; do
		: > "$EV"
		echo "battery=$l charger=0" > "$P"
		run "$T/initd/S01x7power" start
		check "SYS-12 level $l, near the limit: the average decides, the start goes on" \
			eval '[ "$(grep -c "^usleep 50000" "$EV")" = 7 ] && ! has "^poweroff"'
	done
	: > "$EV"
	rm -f "$T/run/x7-boot-battery"
	echo "garbage" > "$P"
	run "$T/initd/S01x7power" start
	check "SYS-12 no reading at all: the start goes on, no level is noted" \
		eval '[ "$lrc" = 0 ] && ! has "^poweroff" && [ ! -e "$T/run/x7-boot-battery" ]'
	: > "$EV"
	echo "battery=120 charger=0" > "$P"
	run "$T/initd/S01x7power" start
	check "SYS-12 a low battery at power-on switches off" has "^poweroff"
	check "SYS-12 ...after reads 50 ms apart" [ "$(grep -c '^usleep 50000' "$EV")" = 7 ]
	: > "$EV"
	echo "$T/boot" > "$T/mounted"	# (the power-off path unmounted it)
	cp "$PKG" "$T/share/u.x7update"
	run "$T/sbin/x7-update" "$T/share/u.x7update"
	check "SYS-12 x7-update: battery too low, exit 3" [ "$lrc" = 3 ]
	check "SYS-12 ...from the same averaged reading" [ "$(grep -c '^usleep 50000' "$EV")" = 7 ]
}

t_sys14() {	# SYS-14: Bubbles.scr and dtb.bin go back with a rollback
	new_env sys14
	cp "$PKG" "$T/share/u.x7update"
	run "$T/sbin/x7-update" "$T/share/u.x7update"
	check "SYS-14 previous/ keeps Bubbles.scr and dtb.bin" \
		eval '[ "$(cat "$T/boot/x7game/previous/Bubbles.scr" 2> /dev/null)" = "old Bubbles.scr" ] &&
		[ "$(cat "$T/boot/x7game/previous/dtb.bin" 2> /dev/null)" = "old dtb.bin" ]'
	rm -f "$T/run/x7-update.pending"
	echo "root=$T/dev/mmcblk0p3 rootwait" > "$T/proc/cmdline"
	run "$T/sbin/x7-update" --rollback
	check "SYS-14 ...and a rollback puts them back" \
		eval '[ "$(cat "$T/boot/cubegm/Bubbles.scr")" = "old Bubbles.scr" ] &&
		[ "$(cat "$T/boot/cubegm/dtb.bin")" = "old dtb.bin" ]'
	check "SYS-14 ...keeping the record of the update gone back from (N7)" \
		[ -s "$T/boot/x7game/update-installed" ]
}

t_switchfail() {	# a kernel switch that fails half-way blocks installs until a restart
	new_env switch1
	cp "$PKG" "$T/share/u.x7update"
	mkdir "$T/boot/cubegm/vmlinux.uImage.x7new"	# the second kernel copy fails
	run "$T/sbin/x7-update" "$T/share/u.x7update"
	check "SWITCH the second kernel copy fails: exit 3, only advapi32.dll switched" \
		eval '[ "$lrc" = 3 ] && grep -q "kernel b" "$T/boot/cubegm/advapi32.dll" &&
		grep -q "old kernel" "$T/boot/cubegm/vmlinux.uImage"'
	rmdir "$T/boot/cubegm/vmlinux.uImage.x7new"
	: > "$EV"
	run "$T/sbin/x7-update" "$T/share/u.x7update"
	check "SWITCH ...another install before a restart is refused, the slot not written" \
		eval '[ "$lrc" = 3 ] && has "waiting for a restart" && ! has "^dd "'
	restart_into A
	run "$T/sbin/x7-update" --boot
	check "SWITCH ...and the next start installs it" \
		eval 'has "^reboot" && grep -q "kernel b" "$T/boot/cubegm/vmlinux.uImage"'

	# the likeliest restart after it: advapi32.dll already starts slot B
	new_env switch3
	cp "$PKG" "$T/share/u.x7update"
	mkdir "$T/boot/cubegm/vmlinux.uImage.x7new"
	run "$T/sbin/x7-update" "$T/share/u.x7update"
	restart_into B
	printf 'X7_VERSION=2.0\nX7_COMMIT=bbbbbbb\n' > "$T/etc/x7game-release"
	: > "$EV"
	run "$T/sbin/x7-update" --boot
	check "SWITCH ...started into the new system: renamed .installed, nothing written, no restart" \
		eval '! has "^dd " && ! has "^reboot" && [ -f "$T/share/u.x7update.installed" ] &&
		[ ! -e "$T/share/u.x7update" ]'

	# the same in a rollback: an install would empty previous/ and write the
	# slot advapi32.dll already starts; --rollback itself can be tried again
	new_env switch2
	cp "$PKG" "$T/share/u.x7update"
	run "$T/sbin/x7-update" "$T/share/u.x7update"
	restart_into B
	mkdir "$T/boot/cubegm/vmlinux.uImage.x7new"
	run "$T/sbin/x7-update" --rollback
	check "SWITCH a rollback that fails on the second kernel says so" \
		eval '[ "$lrc" = 1 ] && grep -q "old kernel" "$T/boot/cubegm/advapi32.dll" &&
		grep -q "kernel b" "$T/boot/cubegm/vmlinux.uImage"'
	rm -rf "$T/boot/cubegm/vmlinux.uImage.x7new"
	: > "$EV"
	run "$T/sbin/x7-update" "$T/share/u.x7update.installed"
	check "SWITCH ...an install before a restart is refused, previous/ kept" \
		eval '[ "$lrc" = 3 ] && ! has "^dd " && [ -f "$T/boot/x7game/previous/slot" ]'
	run "$T/sbin/x7-update" --rollback
	check "SWITCH ...and --rollback can be run again" \
		eval '[ "$lrc" = 0 ] && grep -q "old kernel" "$T/boot/cubegm/vmlinux.uImage"'
	: > "$EV"
	run "$T/sbin/x7-update" --rollback
	check "SWITCH ...once done, it waits for the restart" \
		eval '[ "$lrc" = 1 ] && has "waiting for a restart"'
}

t_prevstuck() {	# nothing is written into the slot while X7GAME refuses changes
	local what
	for what in slot folder; do
		new_env stuck.$what
		old_previous
		cp "$PKG" "$T/share/u.x7update"
		cp -r "$T/boot/cubegm" "$T/cube.before"
		# (as a file system gone read-only would)
		stub rm 'for a; do
	case "$a" in
	*/previous/slot) test -e "$T/fail.rm.slot" && exit 1 ;;
	*/previous) test -e "$T/fail.rm.folder" && exit 1 ;;
	esac
done
exec "$REAL/rm" "$@"'
		touch "$T/fail.rm.folder"
		[ "$what" = slot ] && touch "$T/fail.rm.slot"
		run "$T/sbin/x7-update" "$T/share/u.x7update"
		check "STUCK previous/ $what can't be removed: exit 3, the slot not written" \
			eval '[ "$lrc" = 3 ] && ! has "^dd " && diff -r "$T/cube.before" "$T/boot/cubegm"'
	done
	new_env stuck.tries
	cp "$PKG" "$T/share/u.x7update"
	mkdir "$T/boot/x7game/update-tries.x7new"	# the try can't be counted
	run "$T/sbin/x7-update" "$T/share/u.x7update"
	check "STUCK a try that can't be counted: exit 3, the slot not written" \
		eval '[ "$lrc" = 3 ] && ! has "^dd "'
}

t_goneback() {	# the update gone back from, copied again
	new_env goneback
	cp "$PKG" "$T/share/u.x7update"
	run "$T/sbin/x7-update" --boot
	restart_into B
	run "$T/sbin/x7-update" --rollback
	restart_into A
	cp "$PKG" "$T/share/u.x7update"
	: > "$EV"
	run "$T/sbin/x7-update" --boot
	check "BACK it is not installed again, and the message says what to delete" \
		eval '! has "^dd " && grep -q "delete x7game/update-installed" "$T/boot/x7game/logs/update.log"'
	check "BACK ...without calling the old system the installed one" \
		eval '! grep -q "already installed (X7 Game 1.0" "$T/boot/x7game/logs/update.log"'
	rm -f "$T/boot/x7game/update-installed"
	cp "$PKG" "$T/share/u.x7update"
	: > "$EV"
	run "$T/sbin/x7-update" --boot
	check "BACK ...and with it deleted, a fresh copy installs" has "^reboot"
}

t_hw7() {	# HW-7: the root grant covers every file of the app's folder
	new_env hw7
	local L=$T/x7-launch A=$T/share/apps/rooty
	mkdir -p "$T/bin" "$T/share/system/logs" "$T/share/appdata" "$T/boot/x7game/apps" "$A/lib"
	cp "$OVL/usr/bin/x7-launch" "$L"
	cp "$OVL"/usr/libexec/x7-launch-*.sh "$T/libexec/"
	perl -pi -e '
		BEGIN { $T = "\x01T" }	# (a marker, as in prep)
		s{/usr/share/}{\@USRSHARE\@}g;
		s{(?<![\w./-])/share}{$T/share}g;
		s{\@USRSHARE\@}{$T/usrshare/}g;
		s{(?<![\w./-])/run/}{$T/run/}g;
		s{/usr/libexec/x7-launch-}{$T/libexec/x7-launch-}g;
		s{^UA_BOOT=.*}{UA_BOOT=$T/boot/x7game};
		s{^SANDBOX=.*}{SANDBOX=$T/bin/sandbox};
		s{^CHILDMODE=.*}{CHILDMODE=$T/libexec/x7-childmode};
		s{/usr/libexec/x7-apppid\.sh}{$T/libexec/x7-apppid.sh}g;
		s{^RELEASE=.*}{RELEASE=$T/etc/x7game-release};
		s{\x01T}{$ENV{T}}g;
	' "$L" "$T"/libexec/x7-launch-*.sh
	printf '#!/bin/sh\nfor a in "$@"; do printf "%%s\\n" "$a"; done > %s/args\n' "$T" > "$T/bin/sandbox"
	printf '#!/bin/sh\nexit 0\n' > "$T/bin/mountpoint"
	printf '#!/bin/sh\nexit 1\n' > "$T/bin/pidof"
	chmod +x "$T/bin/sandbox" "$T/bin/mountpoint" "$T/bin/pidof"
	printf 'Id=rooty\nName=R\nEntry=run.sh\nRoot=ask\nAuthor=Ann\nVersion=1\n' > "$A/app.conf"
	echo 'echo hi' > "$A/run.sh"
	echo 'helper v1' > "$A/lib/helper.sh"
	# the grant, as docs/APP-PLATFORM.md 2.7 defines the fingerprint
	fingerprint() {
		python3 - "$A" "${FPA:-Ann}" <<'EOF'
import hashlib, os, sys
top = sys.argv[1]
rows = []
for d, _, files in os.walk(top):
    for f in files:
        p = os.path.join(d, f)
        b = open(p, 'rb').read()
        rows.append((os.path.relpath(p, top), b))
lst = ''.join('%s  %d  %s\n' % (hashlib.sha256(b).hexdigest(), len(b), r)
              for r, b in sorted(rows, key=lambda x: x[0].encode()))
folder = hashlib.sha256(lst.encode()).hexdigest()
fp = 'rooty\n%s\nrun.sh\n1\n\n%s\n' % (sys.argv[2], folder)
print(hashlib.sha256(fp.encode()).hexdigest())
EOF
	}
	printf 'root=1\nroot_author=%s\n' "$(fingerprint)" > "$T/boot/x7game/apps/rooty.perms"
	launch() {
		rm -f "$T/args"
		env -i PATH="$T/bin:$T/stub:$T/real" $SHC "$L" --userapp rooty > "$T/out" 2>&1
	}
	launch
	check "HW-7 a root grant for the app as it is: --root" grep -qx -- --root "$T/args"
	echo 'helper v2' > "$A/lib/helper.sh"
	launch
	check "HW-7 another file of the folder changed (not the entry): no root" \
		eval '[ -f "$T/args" ] && ! grep -qx -- --root "$T/args"'
	echo 'helper v1' > "$A/lib/helper.sh"
	launch
	check "HW-7 ...back as granted: root again" grep -qx -- --root "$T/args"
	ln -s /etc/passwd "$A/lib/link"
	launch
	check "HW-7 a link in the folder: no root" eval '[ -f "$T/args" ] && ! grep -qx -- --root "$T/args"'
	rm "$A/lib/link"
	touch "$A/$(printf 'a\nb')"
	launch
	check "HW-7 a line break in a name: no root" eval '[ -f "$T/args" ] && ! grep -qx -- --root "$T/args"'
	rm -f "$A/$(printf 'a\nb')"
	touch "$A/back\\slash"
	launch
	check "HW-7 a backslash in a name: no root" eval '[ -f "$T/args" ] && ! grep -qx -- --root "$T/args"'
	rm -f "$A/back\\slash"
	# The caps, each with a grant made for the folder as it then is, so
	# that only the cap can refuse: 1000 files still get root, 1001 not;
	# a folder over 32 MiB not.
	regrant() { printf 'root=1\nroot_author=%s\n' "$(fingerprint)" > "$T/boot/x7game/apps/rooty.perms"; }
	mkdir -p "$A/many"
	local i
	for i in $(seq 997); do echo "$i" > "$A/many/f$i"; done
	regrant
	launch
	check "HW-7 1000 files: root" grep -qx -- --root "$T/args"
	echo 998 > "$A/many/f998"
	regrant
	launch
	check "HW-7 1001 files: no root" eval '[ -f "$T/args" ] && ! grep -qx -- --root "$T/args"'
	rm -rf "$A/many"
	head -c $((33 * 1024 * 1024)) /dev/zero > "$A/big.dat"
	regrant
	launch
	check "HW-7 more than 32 MiB: no root" eval '[ -f "$T/args" ] && ! grep -qx -- --root "$T/args"'
	rm -f "$A/big.dat"
	regrant
	launch
	check "HW-7 ...and the small folder again: root" grep -qx -- --root "$T/args"
	# The frontend (appperm.c) keeps an Author in 63 bytes and a Version in
	# 31, so it cannot make the fingerprint of a longer one: x7-launch
	# gives such an app no root either, even with a grant that matches
	# its own fingerprint (63 bytes still get it)
	local la
	la=$(printf 'x%.0s' $(seq 63))
	sed -i "s/^Author=Ann/Author=$la/" "$A/app.conf"
	FPA=$la regrant
	launch
	check "HW-7 an Author of 63 bytes: root" grep -qx -- --root "$T/args"
	la=$(printf 'x%.0s' $(seq 64))
	sed -i "s/^Author=x*/Author=$la/" "$A/app.conf"
	FPA=$la regrant
	launch
	check "HW-7 an Author of 64 bytes: no root (the frontend cannot hold it)" \
		eval '[ -f "$T/args" ] && ! grep -qx -- --root "$T/args"'
	check "HW-7 ...and the log says why" grep -q 'Author or Version too long' "$T/share/system/logs/last-game.log"
	sed -i "s/^Author=x*/Author=Ann/" "$A/app.conf"
	regrant
	launch
	check "HW-7 ...the short Author again: root" grep -qx -- --root "$T/args"
}

t_sys10() {	# SYS-10: the USB shell follows the switch without polling every 2 s
	new_env sys10
	local S=$T/x7-usb-shell OPT=$T/devopts.value
	# here: real sleep (the waits are what is tested), /dev/null as the port
	rm -f "$T/stub/sleep"
	echo off > "$OPT"
	printf '#!/bin/sh\necho call >> %s/devopts.calls\ncat %s\n' "$T" "$OPT" > "$T/stub/devopts"
	chmod +x "$T/stub/devopts"
	perl -pe '
		BEGIN { $T = "\x01T" }	# (a marker, as in prep)
		s{^TTY=.*}{TTY=/dev/null};
		s{^OPTS=.*}{OPTS=$T/stub/devopts};
		s{^SEC=.*}{SEC=$T/security};
		s{^CHILDMODE=.*}{CHILDMODE=$T/libexec/x7-childmode};
		s{(?<![\w./-])/run/}{$T/run/}g;
		s{\x01T}{$ENV{T}}g;
	' "$OVL/usr/libexec/x7-usb-shell" > "$S"
	env -i PATH="$T/stub:$T/real" HOME="$T" setsid $SHC "$S" > /dev/null 2>&1 &
	local pid=$! i
	sleep 4.5
	check "SYS-10 off: the option is read once in 4.5 s, not every 2 s" \
		[ "$(wc -l < "$T/devopts.calls")" -le 1 ]
	echo on > "$OPT"
	env -i PATH="$T/stub:$T/real" $SHC "$S" apply > /dev/null 2>&1
	for i in 1 2 3 4 5 6 7 8 9 10; do
		grep -q "shell started" "$T/run/x7-usb-shell.state" 2> /dev/null && break
		sleep 0.1
	done
	check "SYS-10 apply with on: the waiting instance starts the shell at once" \
		grep -q "shell started" "$T/run/x7-usb-shell.state"
	# that shell, and the watcher it started: each leads a session, and a
	# sleep in it would stay behind if only the leader were killed
	pkill -9 -s "$pid" 2> /dev/null
	wait "$pid" 2> /dev/null
	local p
	for p in $(pgrep -f "$S"); do
		pkill -9 -s "$p" 2> /dev/null
		kill -9 "$p" 2> /dev/null
	done
	# a running session ends when the switch goes off
	echo on > "$OPT"
	# (the pid file of the shell above must go: the wait below would take its
	# pid for the new session's, and a dead pid has "ended" without a kill)
	rm -f "$T/run/x7-usb-shell.pid"
	# The leader of a real session is "/bin/sh -l" and no more: apply takes a
	# command line that names x7-usb-shell for the waiting instance, so the
	# commands go in on stdin. (": " after the sleep, so the shell stays the
	# leader instead of becoming the sleep.)
	printf 'echo $$ > %s\nsleep 100\n:\n' "$T/run/x7-usb-shell.pid" > "$T/session.in"
	setsid /bin/sh -l < "$T/session.in" > /dev/null 2>&1 &
	local session=$! leader
	for i in $(seq 50); do
		[ -s "$T/run/x7-usb-shell.pid" ] && pgrep -s "$session" -x sleep > /dev/null && break
		sleep 0.1
	done
	leader=$(cat "$T/run/x7-usb-shell.pid" 2> /dev/null)
	check "SYS-10 the session to end is the new one, and it runs, with its job" \
		eval '[ "$leader" = "$session" ] && kill -0 "$session" && pgrep -s "$session" -x sleep > /dev/null &&
		[ "$(tr "\0" " " < "/proc/$session/cmdline")" = "/bin/sh -l " ]'
	echo off > "$OPT"
	env -i PATH="$T/stub:$T/real" $SHC "$S" apply > /dev/null 2>&1
	sleep 0.3
	check "SYS-10 apply with off ends the running session" \
		eval '[ "$leader" = "$session" ] && ! kill -0 "$session" 2> /dev/null && [ -z "$(pgrep -s "$session")" ]'
	pkill -9 -s "$session" 2> /dev/null
	wait "$session" 2> /dev/null
	# a stale pid file naming some other session leader is left alone
	setsid sleep 100 < /dev/null > /dev/null 2>&1 &
	local other=$!
	sleep 0.2
	echo "$other" > "$T/run/x7-usb-shell.pid"
	env -i PATH="$T/stub:$T/real" $SHC "$S" apply > /dev/null 2>&1
	sleep 0.3
	check "SYS-10 ...but never another program's session" kill -0 "$other"
	kill "$other" 2> /dev/null
	pkill -f "$S" 2> /dev/null
}

# NET: the USB network function (docs/PERF-HARNESS.md section 3) exists only
# while the USB debug shell is on. x7-usb-gadget runs against a fake configfs
# (a plain folder: writing a file is "setting an attribute").
usbnet_gadget() {	# the gadget script with its paths moved under $T
	perl -pe '
		BEGIN { $T = $ENV{T} }
		s{/sys/kernel/config}{$T/cfg}g;
		s{/sys/class/udc}{$T/udc}g;
		s{> /dev/kmsg}{>> $T/kmsg}g;	# (the real one appends)
		s{^NETFILE=.*}{NETFILE=$T/usbnet};
		s{^SEC=.*}{SEC=$T/security};
		s{^CHILDMODE=.*}{CHILDMODE=$T/libexec/x7-childmode};
		s{^STATE=.*}{STATE=$T/run/x7-usb-net.state};
		s{^FAILED=.*}{FAILED=$T/run/x7-usb-net.failed};
		s{^LOCKD=.*}{LOCKD=$T/run/x7-usb-net.lock};
		s{^BOUND=.*}{BOUND=$T/run/x7-usb-bound};
		s{^DEVOPTS=.*}{DEVOPTS=$T/stub/devopts};
		s{/usr/libexec/x7-uptime\.sh}{$T/libexec/x7-uptime.sh}g;
		s{^HOLD=.*}{HOLD=0};	# (the PC is held without the device: XFER-17)
		s{^DIAG=.*}{DIAG=0};
	' "$OVL/usr/sbin/x7-usb-gadget" > "$T/x7-usb-gadget"
	# The fake configfs is plain files: a write to UDC leaves no trace to
	# read. Log the power attributes right before every write to UDC (all
	# writes are in udc_write(), after power_config), so the tests can
	# check them on every bind, unbind, restore and net-sync.
	perl -0pi -e 'BEGIN { $T = $ENV{T} }
		s{^([ \t]*)echo "\$1" > "\$G/UDC" 2>/dev/null$}{
			$1 . "printf \"UDC=[%s] bmAttributes=%s MaxPower=%s\\n\" \"\$1\" \"\$(cat \"\$G/configs/c.1/bmAttributes\" 2>/dev/null)\" \"\$(cat \"\$G/configs/c.1/MaxPower\" 2>/dev/null)\" >> \"$T/udc.writes\"\n" . $&
		}me or die "UDC write not found in x7-usb-gadget\n";
	' "$T/x7-usb-gadget"
}

usbnet_run() {	# usbnet_run [args]: the gadget script, as init runs it
	env -i PATH="$T/stub:$T/real" T="$T" $SHC "$T/x7-usb-gadget" "$@" > "$T/gadget.out" 2>&1
}

# XFER: "Transfer files" (x7-usb-transfer and x7-usb-gadget's USB drive).
# The one rule: X7DATA is never mounted here while the PC has it, and the
# PC gets it only once it is unmounted here.
xfer() {	# xfer <args>: x7-usb-transfer as the frontend runs it; $? its exit
	env -i PATH="$T/stub:$T/real" $SHC "$T/sbin/x7-usb-transfer" "$@" > "$T/xfer.out" 2>&1
}

t_usbxfer() {
	new_env usbxfer
	local G=$T/cfg/usb_gadget/x7game2 MS rc
	MS=$G/functions/mass_storage.usb0
	mkdir -p "$T/cfg/usb_gadget" "$T/udc/ci_hdrc.0"
	echo "$T/cfg" >> "$T/mounted"
	: > "$T/kmsg"
	: > "$T/dev/kmsg"
	: > "$T/dev/mmcblk0p4"
	echo "$T/share" >> "$T/mounted"
	echo on > "$T/devopts.value"
	printf '#!/bin/sh\ncat %s/devopts.value\n' "$T" > "$T/stub/devopts"
	chmod +x "$T/stub/devopts"
	stub ifconfig 'echo "ifconfig $*" >> "$EV"'
	stub childmode 'test -e "$T/child"'
	stub usbshell 'echo "usb-shell $*" >> "$EV"'
	rm -f "$T/stub/sleep"
	# X7DATA as the probe sees it (fs, dirty: files the test sets)
	rm -f "$T/sbin/x7-datapart"
	cat > "$T/sbin/x7-datapart" <<EOF
#!/bin/sh
echo "datapart \$*" >> "$EV"
n=\$(cat "$T/probe.calls" 2>/dev/null || echo 0)
n=\$((n + 1))
echo "\$n" > "$T/probe.calls"
if test -e "$T/fail.probe" && test "\$n" -ge "\$(cat "$T/fail.probe" 2>/dev/null || echo 0)"; then
	exit 1
fi
if test -e "$T/fail.probe.once" && test "\$n" = "\$(cat "$T/fail.probe.once" 2>/dev/null)"; then
	exit 1
fi
echo fs=\$(cat "$T/fs" 2>/dev/null || echo exfat)
echo dirty=\$(cat "$T/dirty" 2>/dev/null || echo 0)
EOF
	chmod +x "$T/sbin/x7-datapart"
	usbnet_gadget
	perl -pi -e 'BEGIN { $T = $ENV{T} }
		s{^STORAGE=.*}{STORAGE=$T/run/x7-usb-storage};
		s{test -b }{test -f };' "$T/x7-usb-gadget"
	usbnet_run
	# the gadget where x7-usb-transfer calls it, under the shell being tested
	printf '#!/bin/sh\nexec %s %s "$@"\n' "$SHC" "$T/x7-usb-gadget" > "$T/sbin/x7-usb-gadget"
	chmod +x "$T/sbin/x7-usb-gadget"
	export T EV SH="$SHC"
	prep "$OVL/usr/sbin/x7-usb-transfer" "$T/xfer.tmp"
	perl -pe 'BEGIN { $T = $ENV{T} }
		s{^CHILDMODE=.*}{CHILDMODE=$T/stub/childmode};
		s{^USBSHELL=.*}{USBSHELL=$T/stub/usbshell};
		s{^PROCS=.*}{PROCS=$T/proc};
		s{> \Q$T\E/dev/kmsg}{>> $T/dev/kmsg}g;	# (the real one journals)
	' "$T/xfer.tmp" > "$T/sbin/x7-usb-transfer"
	# the partition's device number, and a process whose mounts lack it
	mkdir -p "$T/sys/class/block/mmcblk0p4" "$T/proc/1"
	echo 179:4 > "$T/sys/class/block/mmcblk0p4/dev"
	echo "20 1 179:2 / / ro - squashfs /dev/root ro" > "$T/proc/1/mountinfo"
	check "XFER-0 at boot: the serial gadget (and the network: the shell is on)" \
		eval '[ -e "$G/configs/c.1/acm.usb0" ] && [ -e "$G/configs/c.1/ncm.usb0" ] && grep -qx ci_hdrc.0 "$G/UDC"'
	check "XFER-0 the configuration is self-powered and asks 2 mA (iOS refuses 250 mA)" \
		eval '[ "$(cat "$G/configs/c.1/bmAttributes")" = 0xc0 ] && [ "$(cat "$G/configs/c.1/MaxPower")" = 2 ]'
	check "XFER-0 the gadget records when it was bound (Charge only waits 3 s from it)" \
		eval 'case "$(cat "$T/run/x7-usb-bound" 2>/dev/null)" in ""|*[!0-9]*) false ;; *) true ;; esac'
	# x7-usb-gadget has one place that writes the UDC (udc_write), and it
	# writes the power attributes first: every bind, unbind, restore_serial
	# and net-sync goes through it. No UDC write can leave the configfs
	# defaults (bmAttributes 0x80, MaxPower 500 -> bMaxPower 250) behind.
	check "XFER-0 x7-usb-gadget writes the UDC in one place only" \
		[ "$(grep -c '> "$G/UDC"' "$OVL/usr/sbin/x7-usb-gadget")" = 1 ]
	check "XFER-0 ...inside udc_write, after power_config" \
		awk '/^udc_write\(\)/ { f = 1 }
			f && /^}/ { f = 0 }
			f && /power_config/ { p = NR }
			f && /> "\$G\/UDC"/ { u = NR }
			END { exit !(p && u && p < u) }' "$OVL/usr/sbin/x7-usb-gadget"
	check "XFER-0 the boot bind wrote the power attributes to the UDC write" \
		eval '[ "$(cat "$T/udc.writes" 2>/dev/null)" = "UDC=[ci_hdrc.0] bmAttributes=0xc0 MaxPower=2" ]'

	# Transfer files: unmounted first, then the drive, alone
	: > "$EV"
	: > "$T/kmsg"
	: > "$T/dev/kmsg"
	xfer start
	rc=$?
	check "XFER-1 start: exit 0" [ "$rc" = 0 ]
	check "XFER-1 X7DATA unmounted here before the PC gets it" \
		eval '! grep -qx "$T/share" "$T/mounted" && grep -q "umount $T/share" "$EV"'
	check "XFER-1 a clean unmount is logged clean when handed to the PC, no fsck" \
		eval 'grep -q "USB drive: X7DATA clean when handed to the PC" "$T/dev/kmsg" &&
		! grep -q "X7DATA check" "$T/dev/kmsg" && ! grep -q "X7DATA marked dirty" "$T/dev/kmsg"'
	check "XFER-1 ...and the repair lock is given back" test ! -e "$T/run/x7-datarepair.lock"
	check "XFER-1 the drive is X7DATA's partition, removable, read-write" \
		eval '[ "$(cat "$MS/lun.0/file")" = "$T/dev/mmcblk0p4" ] && [ "$(cat "$MS/lun.0/removable")" = 1 ] &&
		[ "$(cat "$MS/lun.0/ro")" = 0 ]'
	check "XFER-1 the drive alone: no serial, no network linked" \
		eval '[ -e "$G/configs/c.1/mass_storage.usb0" ] && [ ! -e "$G/configs/c.1/acm.usb0" ] &&
		[ ! -e "$G/configs/c.1/ncm.usb0" ]'
	check "XFER-1 a USB drive's ids (0525:a4a5, class 00), plugged in" \
		eval '[ "$(cat "$G/idVendor")" = 0x0525 ] && [ "$(cat "$G/idProduct")" = 0xa4a5 ] &&
		[ "$(cat "$G/bDeviceClass")" = 0x00 ] && grep -qx ci_hdrc.0 "$G/UDC"'
	check "XFER-1 the log says the LUN is the partition alone (superfloppy, no partition table)" \
		grep -q "USB drive: $T/dev/mmcblk0p4 on the PC (the partition alone, a superfloppy: no partition table)" "$T/kmsg"
	check "XFER-1 the mass storage configuration is self-powered, asks 2 mA" \
		eval '[ "$(cat "$G/configs/c.1/bmAttributes")" = 0xc0 ] && [ "$(cat "$G/configs/c.1/MaxPower")" = 2 ]'
	xfer status
	check "XFER-1 status: on" grep -qx on "$T/xfer.out"
	xfer gadget-state
	check "XFER-1 gadget-state: on" grep -qx on "$T/xfer.out"

	# nothing else may take it back meanwhile
	usbnet_run net-sync
	check "XFER-2 the shell's net-sync changes nothing while the PC has it" \
		eval '[ -e "$G/configs/c.1/mass_storage.usb0" ] && [ ! -e "$G/configs/c.1/acm.usb0" ]'
	run "$T/initd/S05x7data" mount
	check "XFER-3 S05x7data mount refuses while the PC has it" \
		eval '! grep -qx "$T/share" "$T/mounted"'
	: > "$EV"
	run "$T/sbin/x7-datarepair"
	check "XFER-4 x7-datarepair refuses (exit 3), no check run" \
		eval '[ "$lrc" = 3 ] && ! grep -q fsck "$EV"'

	# the PC ejects it: status says so, stop gives it back
	echo "" > "$MS/lun.0/file"
	xfer status
	check "XFER-5 the PC's Eject: status ejected" grep -qx ejected "$T/xfer.out"
	xfer gadget-state
	check "XFER-5 ...gadget-state ejected (the storage function is still bound)" \
		grep -qx ejected "$T/xfer.out"
	xfer stop
	rc=$?
	check "XFER-6 stop: exit 0, X7DATA mounted here again" \
		eval '[ "$rc" = 0 ] && grep -qx "$T/share" "$T/mounted"'
	check "XFER-6 the drive gone, the serial gadget (and the network) back, plugged in" \
		eval '[ ! -e "$G/configs/c.1/mass_storage.usb0" ] && [ ! -d "$MS" ] && [ -e "$G/configs/c.1/acm.usb0" ] &&
		[ -e "$G/configs/c.1/ncm.usb0" ] && [ "$(cat "$G/idVendor")" = 0x1d6b ] && grep -qx ci_hdrc.0 "$G/UDC"'
	check "XFER-6 the serial and network configuration is self-powered, asks 2 mA" \
		eval '[ "$(cat "$G/configs/c.1/bmAttributes")" = 0xc0 ] && [ "$(cat "$G/configs/c.1/MaxPower")" = 2 ]'
	xfer status
	check "XFER-6 status off, no guard, no repair asked" \
		eval 'grep -qx off "$T/xfer.out" && [ ! -e "$T/run/x7-usb-transfer" ] && [ ! -e "$T/run/x7-data.dirty" ]'

	# pulled out without Eject: the PC left it dirty; without fsck.exfat
	# the check is skipped, the dirty mark and the repair prompt stay, and
	# the boot-like mount still runs
	xfer start
	echo 1 > "$T/dirty"
	: > "$EV"
	: > "$T/kmsg"
	: > "$T/dev/kmsg"
	xfer stop
	rc=$?
	check "XFER-7 not closed cleanly, no fsck.exfat: exit 1, mounted, the repair offered" \
		eval '[ "$rc" = 1 ] && grep -qx "$T/share" "$T/mounted" && grep -qx exfat "$T/run/x7-data.dirty"'
	check "XFER-7 no fsck.exfat: check skipped and said so, medium withdrawn first" \
		eval 'grep -q "X7DATA check skipped: no fsck.exfat" "$T/dev/kmsg" &&
		! grep -q "fsck.exfat" "$EV" &&
		grep -q "medium withdrawn (file)" "$T/kmsg" &&
		awk "/medium withdrawn \(file\)/ { w = NR } /gadget unplugged/ { u = NR } END { exit !(w && u && w < u) }" "$T/kmsg"'
	rm -f "$T/dirty" "$T/run/x7-data.dirty"

	# fsck.exfat -n (read-only, never -p): the check holds x7-datarepair's
	# lock and writes nothing. Clean continues; problems or timeout leave
	# /run/x7-data.dirty and the repair offered.
	stub fsck.exfat 'echo "fsck.exfat $*" >> "$EV"
test -s "$T/run/x7-datarepair.lock/pid" && echo "fsck lock held" >> "$EV"
exit "$(cat "$T/fsck.rc" 2>/dev/null || echo 0)"'
	xfer start
	echo 1 > "$T/dirty"
	echo 0 > "$T/fsck.rc"
	: > "$EV"
	: > "$T/kmsg"
	: > "$T/dev/kmsg"
	xfer stop
	rc=$?
	check "XFER-7 fsck.exfat -n clean: exit 0, mounted, no repair prompt, nothing written" \
		eval '[ "$rc" = 0 ] && grep -qx "$T/share" "$T/mounted" && [ ! -e "$T/run/x7-data.dirty" ] &&
		grep -qx "fsck.exfat -n $T/dev/mmcblk0p4" "$EV" &&
		grep -qx "fsck lock held" "$EV" && [ ! -e "$T/run/x7-datarepair.lock" ] &&
		! grep -q "fsck.exfat -p" "$EV" && [ "$(cat "$T/dirty")" = 1 ] &&
		grep -q "X7DATA check: no problems found" "$T/dev/kmsg" &&
		awk "/^fsck.exfat / { f = NR } /^mount / { m = NR } END { exit !(f && m && f < m) }" "$EV"'
	# problems found: still marked dirty, mounted, repair offered (exit 1)
	xfer start
	echo 1 > "$T/dirty"
	echo 4 > "$T/fsck.rc"
	: > "$EV"
	: > "$T/kmsg"
	: > "$T/dev/kmsg"
	xfer stop
	rc=$?
	check "XFER-7 fsck.exfat -n problems: not repaired automatically, repair offered, mounted" \
		eval '[ "$rc" = 1 ] && grep -qx "$T/share" "$T/mounted" && grep -qx exfat "$T/run/x7-data.dirty" &&
		grep -qx "fsck.exfat -n $T/dev/mmcblk0p4" "$EV" && ! grep -q "fsck.exfat -p" "$EV" &&
		[ "$(cat "$T/dirty")" = 1 ] &&
		grep -q "X7DATA check found problems or failed (fsck.exfat exit 4): not repaired" "$T/dev/kmsg"'
	rm -f "$T/dirty" "$T/run/x7-data.dirty"
	# timeout (timeout exits 124): also no repair, repair offered
	xfer start
	echo 1 > "$T/dirty"
	stub timeout 'echo "timeout $*" >> "$EV"; exit 124'
	: > "$EV"
	: > "$T/kmsg"
	: > "$T/dev/kmsg"
	xfer stop
	rc=$?
	check "XFER-7 fsck.exfat timeout: no repair, repair offered, mounted" \
		eval '[ "$rc" = 1 ] && grep -qx "$T/share" "$T/mounted" && grep -qx exfat "$T/run/x7-data.dirty" &&
		grep -qx "timeout 20 fsck.exfat -n $T/dev/mmcblk0p4" "$EV" &&
		! grep -q "^fsck.exfat " "$EV" &&
		grep -q "X7DATA check timed out (fsck.exfat exit 124): not repaired" "$T/dev/kmsg"'
	rm -f "$T/stub/timeout" "$T/dirty" "$T/run/x7-data.dirty"

	# starting from a dirty exFAT after a clean unmount: read-only check
	# before the export. Clean continues; problems, timeout or no tool do
	# not export: X7DATA is mounted back and the repair offered (exit 1).
	echo 1 > "$T/dirty"
	echo 0 > "$T/fsck.rc"
	: > "$EV"
	: > "$T/kmsg"
	: > "$T/dev/kmsg"
	xfer start
	rc=$?
	check "XFER-19 start: dirty exFAT checked with -n before the export, clean continues" \
		eval '[ "$rc" = 0 ] && [ "$(cat "$MS/lun.0/file")" = "$T/dev/mmcblk0p4" ] &&
		grep -qx "fsck.exfat -n $T/dev/mmcblk0p4" "$EV" &&
		grep -qx "fsck lock held" "$EV" && [ ! -e "$T/run/x7-datarepair.lock" ] &&
		! grep -q "fsck.exfat -p" "$EV" &&
		grep -q "USB drive: X7DATA dirty when handed to the PC" "$T/dev/kmsg" &&
		grep -q "X7DATA check: no problems found" "$T/dev/kmsg" &&
		grep -q "USB drive: X7DATA dirty after the check" "$T/dev/kmsg" &&
		[ ! -e "$T/run/x7-data.dirty" ] &&
		grep -q "USB drive: $T/dev/mmcblk0p4 on the PC" "$T/kmsg"'
	xfer stop
	rm -f "$T/run/x7-data.dirty"
	# problems found: not exported, mounted back, /run/x7-data.dirty
	echo 4 > "$T/fsck.rc"
	: > "$EV"
	: > "$T/kmsg"
	: > "$T/dev/kmsg"
	xfer start
	rc=$?
	check "XFER-19 start, problems: not exported, mounted back, repair offered (exit 1)" \
		eval '[ "$rc" = 1 ] && [ ! -e "$G/configs/c.1/mass_storage.usb0" ] &&
		grep -qx "$T/share" "$T/mounted" && grep -qx exfat "$T/run/x7-data.dirty" &&
		[ ! -e "$T/run/x7-usb-transfer" ] && [ ! -e "$T/run/x7-datarepair.lock" ] &&
		[ -e "$G/configs/c.1/acm.usb0" ] &&
		grep -qx "fsck.exfat -n $T/dev/mmcblk0p4" "$EV" &&
		grep -q "X7DATA check found problems or failed (fsck.exfat exit 4): not repaired" "$T/dev/kmsg"'
	rm -f "$T/run/x7-data.dirty"
	# timeout
	stub timeout 'echo "timeout $*" >> "$EV"; exit 124'
	: > "$EV"
	: > "$T/kmsg"
	: > "$T/dev/kmsg"
	xfer start
	rc=$?
	check "XFER-19 start, timeout: not exported, mounted back, repair offered (exit 1)" \
		eval '[ "$rc" = 1 ] && [ ! -e "$G/configs/c.1/mass_storage.usb0" ] &&
		grep -qx "$T/share" "$T/mounted" && grep -qx exfat "$T/run/x7-data.dirty" &&
		[ ! -e "$T/run/x7-datarepair.lock" ] &&
		grep -qx "timeout 20 fsck.exfat -n $T/dev/mmcblk0p4" "$EV" &&
		grep -q "X7DATA check timed out" "$T/dev/kmsg"'
	rm -f "$T/stub/timeout" "$T/run/x7-data.dirty"
	# no fsck.exfat: not exported either
	rm -f "$T/stub/fsck.exfat"
	: > "$EV"
	: > "$T/kmsg"
	: > "$T/dev/kmsg"
	xfer start
	rc=$?
	check "XFER-19 start, no fsck.exfat: not exported, mounted back, repair offered (exit 1)" \
		eval '[ "$rc" = 1 ] && [ ! -e "$G/configs/c.1/mass_storage.usb0" ] &&
		grep -qx "$T/share" "$T/mounted" && grep -qx exfat "$T/run/x7-data.dirty" &&
		! grep -q "fsck.exfat" "$EV" &&
		grep -q "X7DATA check skipped: no fsck.exfat" "$T/dev/kmsg"'
	# if mounting X7DATA back after a failed check fails, exit 2 (not 1)
	touch "$T/fail.mount"
	: > "$EV"
	: > "$T/kmsg"
	: > "$T/dev/kmsg"
	xfer start
	rc=$?
	check "XFER-19 start, failed check and mount back fails: exit 9" \
		eval '[ "$rc" = 9 ] && ! grep -qx "$T/share" "$T/mounted" &&
		[ ! -e "$G/configs/c.1/mass_storage.usb0" ] &&
		[ ! -e "$T/run/x7-usb-transfer" ] && grep -qx exfat "$T/run/x7-data.dirty"'
	rm -f "$T/fail.mount" "$T/dirty" "$T/run/x7-data.dirty"
	xfer stop
	rc=$?
	check "XFER-19 ...and stop mounts it again" \
		eval '[ "$rc" = 0 ] && grep -qx "$T/share" "$T/mounted"'

	# post-unmount probe fails and the mount back fails: the first probe's
	# fs is saved in /run/x7-data.dirty, guard and repair lock are freed,
	# exit 9 (repair offered)
	echo fat32 > "$T/fs"
	echo 0 > "$T/probe.calls"
	echo 2 > "$T/fail.probe"
	touch "$T/fail.mount"
	: > "$EV"
	xfer start
	rc=$?
	check "XFER-19 start, probe fails after the unmount and mount back fails: exit 9" \
		eval '[ "$rc" = 9 ] && [ "$(cat "$T/probe.calls")" -ge 2 ] &&
		! grep -qx "$T/share" "$T/mounted" &&
		[ ! -e "$G/configs/c.1/mass_storage.usb0" ] &&
		[ ! -e "$T/run/x7-usb-transfer" ] && [ ! -e "$T/run/x7-datarepair.lock" ] &&
		grep -qx fat32 "$T/run/x7-data.dirty"'
	rm -f "$T/fail.mount" "$T/fail.probe" "$T/fs" "$T/dirty" "$T/run/x7-data.dirty"
	xfer stop
	rc=$?
	check "XFER-19 ...and stop mounts X7DATA again after the failed probe" \
		eval '[ "$rc" = 0 ] && grep -qx "$T/share" "$T/mounted"'

	# post-unmount probe fails but mounting back succeeds: unverified is
	# "no check", not silent success: mounted back, repair offered (exit
	# 1), the first probe's fs saved in the marker
	echo fat32 > "$T/fs"
	echo 0 > "$T/probe.calls"
	echo 2 > "$T/fail.probe.once"
	rm -f "$T/dirty" "$T/run/x7-data.dirty"
	: > "$EV"
	: > "$T/kmsg"
	: > "$T/dev/kmsg"
	xfer start
	rc=$?
	check "XFER-19 start, probe fails after the unmount, mounted back: exit 1, repair offered" \
		eval '[ "$rc" = 1 ] && [ "$(cat "$T/probe.calls")" -ge 2 ] &&
		grep -qx "$T/share" "$T/mounted" &&
		[ ! -e "$G/configs/c.1/mass_storage.usb0" ] &&
		[ ! -e "$T/run/x7-usb-transfer" ] && [ ! -e "$T/run/x7-datarepair.lock" ] &&
		grep -qx fat32 "$T/run/x7-data.dirty" &&
		grep -q "X7DATA could not be read after the unmount: mounted back, repair offered" "$T/dev/kmsg"'
	rm -f "$T/fail.probe.once" "$T/fs" "$T/run/x7-data.dirty"
	xfer stop

	# storage-on refused and mounting X7DATA back fails: the card was
	# verified, so no dirty marker; the guard stays and status says
	# ejected, which leads the frontend's auto-stop to retry the stop
	: > "$MS"
	touch "$T/fail.mount"
	rm -f "$T/dirty" "$T/run/x7-data.dirty"
	: > "$EV"
	xfer start
	rc=$?
	check "XFER-19 start refused, mount back fails: exit 5, no dirty, guard stays" \
		eval '[ "$rc" = 5 ] && ! grep -qx "$T/share" "$T/mounted" &&
		[ ! -e "$T/run/x7-data.dirty" ] && [ -e "$T/run/x7-usb-transfer" ] &&
		[ ! -e "$T/run/x7-datarepair.lock" ]'
	xfer status
	check "XFER-19 ...status ejected while the guard stays" \
		grep -qx ejected "$T/xfer.out"
	rm -f "$T/fail.mount" "$MS"
	xfer stop
	rc=$?
	check "XFER-19 ...stop retries and mounts X7DATA, clearing the guard" \
		eval '[ "$rc" = 0 ] && grep -qx "$T/share" "$T/mounted" &&
		[ ! -e "$T/run/x7-usb-transfer" ] && [ ! -e "$T/run/x7-data.dirty" ]'

	# x7-datarepair cannot take the repair lock from a running transfer
	# check (the owner is x7-usb-transfer); x7_lock_drop leaves another
	# owner's lock alone
	xfer start
	echo 1 > "$T/dirty"
	stub fsck.exfat 'if test -e "$T/fsck.started"; then
echo second >> "$T/fsck.log"
exit 4
fi
echo "fsck.exfat $*" >> "$T/fsck.log"
touch "$T/fsck.started"
i=0
while test ! -e "$T/fsck.release" && test $i -lt 400; do
	"$T/real/sleep" 0.05
	i=$((i + 1))
done
exit 0'
	rm -f "$T/fsck.started" "$T/fsck.release" "$T/fsck.log"
	: > "$EV"
	xfer stop &
	local xstop=$!
	i=0
	while test $i -lt 100; do
		test -e "$T/fsck.started" && break
		sleep 0.05
		i=$((i + 1))
	done
	check "XFER-19 the transfer stop holds the repair lock while checking" \
		test -e "$T/fsck.started"
	run "$T/sbin/x7-datarepair"
	check "XFER-19 x7-datarepair refuses (exit 3) while x7-usb-transfer holds the repair lock" \
		eval '[ "$lrc" = 3 ] && grep -q "another check is running" "$T/out" &&
		! grep -q "^second" "$T/fsck.log" && [ -e "$T/run/x7-datarepair.lock/pid" ]'
	: > "$T/fsck.release"
	wait "$xstop"
	rc=$?
	check "XFER-19 ...and the transfer stop finishes, mounted, lock given back" \
		eval '[ "$rc" = 0 ] && [ "$(grep -c "^fsck.exfat " "$T/fsck.log")" = 1 ] &&
		grep -qx "$T/share" "$T/mounted" && [ ! -e "$T/run/x7-datarepair.lock" ]'
	rm -f "$T/stub/fsck.exfat" "$T/dirty" "$T/run/x7-data.dirty" \
		"$T/fsck.started" "$T/fsck.release" "$T/fsck.log"

	# refusals change nothing
	touch "$T/busy.share"
	xfer start
	rc=$?
	check "XFER-8 X7DATA in use here: exit 2, still mounted, the serial gadget, no guard" \
		eval '[ "$rc" = 2 ] && grep -qx "$T/share" "$T/mounted" && [ -e "$G/configs/c.1/acm.usb0" ] &&
		[ ! -e "$G/configs/c.1/mass_storage.usb0" ] && [ ! -e "$T/run/x7-usb-transfer" ]'
	rm -f "$T/busy.share"
	touch "$T/child"
	: > "$EV"
	xfer start
	rc=$?
	check "XFER-9 child mode: exit 3, nothing unmounted" \
		eval '[ "$rc" = 3 ] && grep -qx "$T/share" "$T/mounted" && ! grep -q umount "$EV"'
	rm -f "$T/child"
	echo none > "$T/fs"
	xfer start
	rc=$?
	check "XFER-9 no exFAT/FAT32 X7DATA: exit 4, nothing unmounted" \
		eval '[ "$rc" = 4 ] && grep -qx "$T/share" "$T/mounted"'
	rm -f "$T/fs"
	# a controller that will not take the drive: X7DATA mounted again
	: > "$MS"
	: > "$T/kmsg"
	xfer start
	rc=$?
	check "XFER-10 the drive refused: exit 5, X7DATA mounted again, the serial gadget back" \
		eval '[ "$rc" = 5 ] && grep -qx "$T/share" "$T/mounted" && [ -e "$G/configs/c.1/acm.usb0" ] &&
		grep -qx ci_hdrc.0 "$G/UDC" && [ ! -e "$T/run/x7-usb-transfer" ] && [ ! -e "$T/run/x7-usb-storage" ]'
	check "XFER-10 a failed start is logged as such, not as the PC giving the drive back" \
		eval 'grep -q "USB drive could not start" "$T/kmsg" &&
		! grep -q "USB drive back from the PC" "$T/kmsg"'
	rm -f "$MS"
	# a stop cut short (the frontend died between): still ours to finish
	touch "$T/run/x7-usb-transfer"
	xfer status
	check "XFER-11 a guard with the drive back: status ejected (stop finishes it)" \
		grep -qx ejected "$T/xfer.out"
	xfer gadget-state
	check "XFER-11 ...gadget-state off (a guard does not make the gadget ejected)" \
		grep -qx off "$T/xfer.out"
	grep -vx "$T/share" "$T/mounted" > "$T/mounted.new"
	mv "$T/mounted.new" "$T/mounted"
	xfer stop
	check "XFER-11 ...and stop mounts it" eval 'grep -qx "$T/share" "$T/mounted" && [ ! -e "$T/run/x7-usb-transfer" ]'

	# A check running when stop takes the drive back: stop retries the
	# repair lock briefly, then keeps the guard (status ejected) with
	# X7DATA unmounted, no fsck, no mount, exit 2. Once the holder is
	# gone a later stop takes the lock and mounts.
	xfer start
	lock_holder x7-datarepair
	local repair=$holder_pid
	mkdir "$T/run/x7-datarepair.lock"
	echo "$repair" > "$T/run/x7-datarepair.lock/pid"
	: > "$EV"
	: > "$T/kmsg"
	: > "$T/dev/kmsg"
	echo fat32 > "$T/fs"
	xfer stop
	rc=$?
	check "XFER-11 a repair running during stop: exit 2, no fsck, no mount, guard kept" \
		eval '[ "$rc" = 2 ] && ! grep -q fsck "$EV" &&
		! grep -q "^mount .*$T/share" "$EV" &&
		! grep -qx "$T/share" "$T/mounted" && [ -e "$T/run/x7-usb-transfer" ] &&
		[ -e "$T/run/x7-datarepair.lock/pid" ]'
	xfer status
	check "XFER-11 ...status ejected while the guard stays" \
		grep -qx ejected "$T/xfer.out"
	kill "$repair" 2> /dev/null
	wait "$repair" 2> /dev/null
	rm -rf "$T/run/x7-datarepair.lock"
	xfer stop
	rc=$?
	check "XFER-11 ...once it is gone stop mounts X7DATA and clears the guard" \
		eval '[ "$rc" = 0 ] && grep -qx "$T/share" "$T/mounted" &&
		[ ! -e "$T/run/x7-usb-transfer" ]'

	# The same contention, but the holder lets go inside stop's retry
	# window: that one stop call takes the lock and mounts X7DATA.
	xfer start
	lock_holder x7-datarepair
	repair=$holder_pid
	mkdir "$T/run/x7-datarepair.lock"
	echo "$repair" > "$T/run/x7-datarepair.lock/pid"
	( "$T/real/sleep" 1.5; kill "$repair" 2> /dev/null ) &
	local killer=$!
	: > "$EV"
	xfer stop
	rc=$?
	wait "$killer" 2> /dev/null
	wait "$repair" 2> /dev/null
	check "XFER-11 a repair lock freed inside stop's retry window: that stop mounts, guard gone" \
		eval '[ "$rc" = 0 ] && grep -qx "$T/share" "$T/mounted" &&
		[ ! -e "$T/run/x7-usb-transfer" ] && [ ! -e "$T/run/x7-datarepair.lock" ]'
	rm -f "$T/fs"

	# The same guardless stop with the card not mounted and a repair lock
	# held by x7-datarepair (past its guard checks, mid-check): stop does
	# not restore the guard, since x7-datarepair mounts X7DATA itself
	# when its check ends (a guard would make S05x7data refuse that
	# mount). Exit 2, status off; once free stop mounts it.
	echo fat32 > "$T/fs"
	rm -f "$T/run/x7-usb-transfer" "$T/run/x7-data.dirty" "$T/dirty"
	grep -vx "$T/share" "$T/mounted" > "$T/mounted.new"
	mv "$T/mounted.new" "$T/mounted"
	lock_holder x7-datarepair
	repair=$holder_pid
	mkdir "$T/run/x7-datarepair.lock"
	echo "$repair" > "$T/run/x7-datarepair.lock/pid"
	xfer status
	check "XFER-11 no guard, card unmounted: status off before" \
		grep -qx off "$T/xfer.out"
	xfer stop
	rc=$?
	check "XFER-11 guardless stop, x7-datarepair lock held: exit 2, no guard restored" \
		eval '[ "$rc" = 2 ] && [ ! -e "$T/run/x7-usb-transfer" ] &&
		! grep -qx "$T/share" "$T/mounted" &&
		[ -e "$T/run/x7-datarepair.lock/pid" ]'
	xfer status
	check "XFER-11 ...status off after" grep -qx off "$T/xfer.out"
	kill "$repair" 2> /dev/null
	wait "$repair" 2> /dev/null
	rm -rf "$T/run/x7-datarepair.lock"
	xfer stop
	rc=$?
	check "XFER-11 ...then stop mounts X7DATA, no guard to clear" \
		eval '[ "$rc" = 0 ] && grep -qx "$T/share" "$T/mounted" &&
		[ ! -e "$T/run/x7-usb-transfer" ]'
	rm -f "$T/fs"

	# A live x7-usb-transfer holding the repair lock (not the repair):
	# the guardless stop restores the guard with the fs it read before
	# the loop (status ejected), exit 2; once free stop clears it.
	echo fat32 > "$T/fs"
	rm -f "$T/run/x7-usb-transfer" "$T/run/x7-data.dirty" "$T/dirty"
	grep -vx "$T/share" "$T/mounted" > "$T/mounted.new"
	mv "$T/mounted.new" "$T/mounted"
	lock_holder x7-usb-transfer
	repair=$holder_pid
	mkdir "$T/run/x7-datarepair.lock"
	echo "$repair" > "$T/run/x7-datarepair.lock/pid"
	xfer stop
	rc=$?
	check "XFER-11 guardless stop, x7-usb-transfer lock held: exit 2, fat32 guard restored" \
		eval '[ "$rc" = 2 ] && [ -e "$T/run/x7-usb-transfer" ] &&
		grep -qE "^[0-9]+ fat32$" "$T/run/x7-usb-transfer" &&
		! grep -qx "$T/share" "$T/mounted" &&
		[ -e "$T/run/x7-datarepair.lock/pid" ]'
	xfer status
	check "XFER-11 ...status ejected after" grep -qx ejected "$T/xfer.out"
	kill "$repair" 2> /dev/null
	wait "$repair" 2> /dev/null
	rm -rf "$T/run/x7-datarepair.lock"
	xfer stop
	rc=$?
	check "XFER-11 ...then stop mounts and clears the restored guard" \
		eval '[ "$rc" = 0 ] && grep -qx "$T/share" "$T/mounted" &&
		[ ! -e "$T/run/x7-usb-transfer" ]'
	rm -f "$T/fs"

	# stop with a clean, successfully probed X7DATA whose mount back
	# fails: the card is verified, so no dirty marker; the guard stays
	# (status ejected) and the lock is freed, exit 2. The last capped try
	# ("stop final") marks it dirty, drops the guard and returns 9.
	echo fat32 > "$T/fs"
	rm -f "$T/dirty" "$T/run/x7-data.dirty"
	xfer start
	touch "$T/fail.mount"
	: > "$EV"
	: > "$T/kmsg"
	: > "$T/dev/kmsg"
	xfer stop
	rc=$?
	check "XFER-11 stop, mount back fails (clean): exit 2, no dirty, guard kept, lock gone" \
		eval '[ "$rc" = 2 ] && ! grep -qx "$T/share" "$T/mounted" &&
		[ ! -e "$T/run/x7-data.dirty" ] && [ -e "$T/run/x7-usb-transfer" ] &&
		[ ! -e "$T/run/x7-datarepair.lock" ]'
	xfer status
	check "XFER-11 ...status ejected while the guard stays" \
		grep -qx ejected "$T/xfer.out"
	xfer stop final
	rc=$?
	check "XFER-11 ...stop final with the mount still failing: exit 9, fat32 marker, no guard" \
		eval '[ "$rc" = 9 ] && ! grep -qx "$T/share" "$T/mounted" &&
		grep -qx fat32 "$T/run/x7-data.dirty" &&
		[ ! -e "$T/run/x7-usb-transfer" ] && [ ! -e "$T/run/x7-datarepair.lock" ]'
	rm -f "$T/fail.mount" "$T/fs" "$T/run/x7-data.dirty"
	xfer stop
	rc=$?
	check "XFER-11 ...then stop mounts X7DATA again and clears the guard" \
		eval '[ "$rc" = 0 ] && grep -qx "$T/share" "$T/mounted" &&
		[ ! -e "$T/run/x7-usb-transfer" ]'

	# stop whose probe fails: unverified is "no check", so the marker is
	# written with the fs known from the guard and the repair is offered;
	# mounted back, exit 1, no fsck run
	echo fat32 > "$T/fs"
	rm -f "$T/dirty" "$T/run/x7-data.dirty"
	xfer start
	echo 0 > "$T/probe.calls"
	echo 1 > "$T/fail.probe.once"
	: > "$EV"
	: > "$T/kmsg"
	: > "$T/dev/kmsg"
	xfer stop
	rc=$?
	check "XFER-11 stop, probe fails, mounted back: exit 1, fat32 marker, no fsck" \
		eval '[ "$rc" = 1 ] && grep -qx "$T/share" "$T/mounted" &&
		grep -qx fat32 "$T/run/x7-data.dirty" &&
		! grep -q fsck "$EV" &&
		[ ! -e "$T/run/x7-usb-transfer" ] && [ ! -e "$T/run/x7-datarepair.lock" ] &&
		grep -q "X7DATA could not be read after the PC: repair offered" "$T/dev/kmsg"'
	# probe fails and the mount back fails too: repair offered, unmounted
	rm -f "$T/fail.probe.once" "$T/run/x7-data.dirty"
	xfer start
	echo 0 > "$T/probe.calls"
	echo 1 > "$T/fail.probe.once"
	touch "$T/fail.mount"
	: > "$EV"
	xfer stop
	rc=$?
	check "XFER-11 stop, probe fails and mount back fails: exit 9, fat32 marker, guard and lock gone" \
		eval '[ "$rc" = 9 ] && ! grep -qx "$T/share" "$T/mounted" &&
		grep -qx fat32 "$T/run/x7-data.dirty" &&
		[ ! -e "$T/run/x7-usb-transfer" ] && [ ! -e "$T/run/x7-datarepair.lock" ]'
	rm -f "$T/fail.mount" "$T/fail.probe.once" "$T/fs" "$T/run/x7-data.dirty"
	xfer stop
	rc=$?
	check "XFER-11 ...and stop mounts X7DATA again after the failed probe" \
		eval '[ "$rc" = 0 ] && grep -qx "$T/share" "$T/mounted"'

	# Charge only: the shell off for this cable, the switch kept
	echo "usb_shell=on" > "$T/boot/x7game/devopts"
	mkdir -p "$T/sys/class/udc/ci_hdrc.0" "$T/sys/kernel/config/usb_gadget/x7game2"
	echo "not attached" > "$T/sys/class/udc/ci_hdrc.0/state"
	echo ci_hdrc.0 > "$T/sys/kernel/config/usb_gadget/x7game2/UDC"
	read -r up _ < /proc/uptime
	cs=$((10#${up/./}))
	echo $((cs - 400)) > "$T/run/x7-usb-bound"
	: > "$EV"
	xfer charge
	run "$T/libexec/x7-devopts" usb_shell
	check "XFER-12 charge: x7-devopts says off, the shell is told at once" \
		eval 'grep -qx off "$T/out" && grep -q "usb-shell apply" "$EV" && grep -qx usb_shell=on "$T/boot/x7game/devopts"'
	# "unplugged" on a transient (the gadget unbound for its 1.5 s hold, or
	# the cable still in) does not end Charge only: the same evidence as
	# x7-devopts, the gadget bound for 3 s and the port reading "not attached"
	: > "$T/sys/kernel/config/usb_gadget/x7game2/UDC"
	: > "$EV"
	xfer unplugged
	run "$T/libexec/x7-devopts" usb_shell
	check "XFER-12 unplugged with the gadget unbound (its own re-plug): Charge only holds" \
		eval 'grep -qx off "$T/out" && [ -e "$T/run/x7-usb-charge" ] && ! grep -q "usb-shell" "$EV"'
	echo ci_hdrc.0 > "$T/sys/kernel/config/usb_gadget/x7game2/UDC"
	echo configured > "$T/sys/class/udc/ci_hdrc.0/state"
	: > "$EV"
	xfer unplugged
	run "$T/libexec/x7-devopts" usb_shell
	check "XFER-12 unplugged with the cable in: Charge only holds" \
		eval 'grep -qx off "$T/out" && [ -e "$T/run/x7-usb-charge" ] && ! grep -q "usb-shell" "$EV"'
	echo "not attached" > "$T/sys/class/udc/ci_hdrc.0/state"
	# a gadget bound only 1 s ago (just rebound): not evidence of an unplug
	read -r up _ < /proc/uptime
	cs=$((10#${up/./}))
	echo $((cs - 100)) > "$T/run/x7-usb-bound"
	: > "$EV"
	xfer unplugged
	run "$T/libexec/x7-devopts" usb_shell
	check "XFER-12 unplugged with the gadget bound only 1 s: Charge only holds" \
		eval 'grep -qx off "$T/out" && [ -e "$T/run/x7-usb-charge" ] &&
		! grep -q "usb-shell" "$EV" && [ ! -e "$T/run/x7-usb-charge.away" ]'
	echo $((cs - 400)) > "$T/run/x7-usb-bound"
	: > "$EV"
	xfer unplugged
	run "$T/libexec/x7-devopts" usb_shell
	check "XFER-12 the cable out: on again, the shell told" \
		eval 'grep -qx on "$T/out" && grep -q "usb-shell apply" "$EV" && [ ! -e "$T/run/x7-usb-charge" ]'
	: > "$EV"
	xfer debug
	check "XFER-12 debug with no Charge only: nothing to change, the shell not told" \
		eval '! grep -q "usb-shell" "$EV" && [ ! -e "$T/run/x7-usb-charge" ]'
	xfer charge
	: > "$EV"
	xfer debug
	check "XFER-12 debug ends Charge only for this cable, the shell told" \
		eval 'grep -q "usb-shell apply" "$EV" && [ ! -e "$T/run/x7-usb-charge" ]'
	# a cable pulled where the frontend did not see it (in a game): the
	# shell's next look at x7-devopts ends Charge only, when two looks see
	# the bound gadget say "not attached" at least 3 s apart
	echo 1 > "$T/run/x7-usb-charge.away"
	xfer charge
	check "XFER-12 a new Charge only drops an old away stamp" \
		test ! -e "$T/run/x7-usb-charge.away"
	read -r up _ < /proc/uptime
	cs=$((10#${up/./}))
	echo $((cs - 400)) > "$T/run/x7-usb-bound"
	echo $((cs - 1000)) > "$T/run/x7-usb-charge.away"
	echo configured > "$T/sys/class/udc/ci_hdrc.0/state"
	run "$T/libexec/x7-devopts" usb_shell
	check "XFER-12 an attached look clears an existing away stamp and holds" \
		eval 'grep -qx off "$T/out" && [ -e "$T/run/x7-usb-charge" ] &&
		[ ! -e "$T/run/x7-usb-charge.away" ]'
	echo "not attached" > "$T/sys/class/udc/ci_hdrc.0/state"
	: > "$T/sys/kernel/config/usb_gadget/x7game2/UDC"
	run "$T/libexec/x7-devopts" usb_shell
	check "XFER-12 \"not attached\" while the gadget is unplugged (its own re-plug): Charge only holds" \
		eval 'grep -qx off "$T/out" && [ -e "$T/run/x7-usb-charge" ] && [ ! -e "$T/run/x7-usb-charge.away" ]'
	echo ci_hdrc.0 > "$T/sys/kernel/config/usb_gadget/x7game2/UDC"
	run "$T/libexec/x7-devopts" usb_shell
	check "XFER-12 bound and \"not attached\": one look is not enough (writes the stamp)" \
		eval 'grep -qx off "$T/out" && [ -e "$T/run/x7-usb-charge" ] && [ -s "$T/run/x7-usb-charge.away" ]'
	read -r up _ < /proc/uptime
	cs=$((10#${up/./}))
	echo $((cs - 400)) > "$T/run/x7-usb-bound"
	echo $((cs - 100)) > "$T/run/x7-usb-charge.away"
	run "$T/libexec/x7-devopts" usb_shell
	check "XFER-12 ...still inside the 3 s: Charge only holds" \
		eval 'grep -qx off "$T/out" && [ -e "$T/run/x7-usb-charge" ]'
	echo $((cs - 400)) > "$T/run/x7-usb-charge.away"
	echo $((cs - 100)) > "$T/run/x7-usb-bound"
	run "$T/libexec/x7-devopts" usb_shell
	check "XFER-12 ...a gadget bound under 3 s holds even with an old away stamp" \
		eval 'grep -qx off "$T/out" && [ -e "$T/run/x7-usb-charge" ] && [ ! -e "$T/run/x7-usb-charge.away" ]'
	echo $((cs - 400)) > "$T/run/x7-usb-bound"
	echo $((cs - 400)) > "$T/run/x7-usb-charge.away"
	run "$T/libexec/x7-devopts" usb_shell
	check "XFER-12 ...and ends when x7-devopts finds the cable out for 3 s" \
		eval 'grep -qx on "$T/out" && [ ! -e "$T/run/x7-usb-charge" ] && [ ! -e "$T/run/x7-usb-charge.away" ]'
	: > "$EV"
	xfer stop
	rc=$?
	check "XFER-12 stop with nothing to take back: exit 0, nothing probed or mounted" \
		eval '[ "$rc" = 0 ] && ! grep -qE "datapart|mount " "$EV"'

	# one start or stop at a time: another one at work says busy
	lock_holder x7-usb-transfer
	local holder=$holder_pid
	mkdir "$T/run/x7-usb-transfer.lock"
	echo "$holder" > "$T/run/x7-usb-transfer.lock/pid"
	xfer status
	check "XFER-13 a start or stop at work: status busy" grep -qx busy "$T/xfer.out"
	: > "$EV"
	xfer stop
	rc=$?
	check "XFER-13 ...a second stop waits its turn and gives up (exit 7), nothing touched" \
		eval '[ "$rc" = 7 ] && ! grep -qE "umount|mount " "$EV"'
	xfer start
	rc=$?
	check "XFER-13 ...so does a start (exit 7), X7DATA still mounted" \
		eval '[ "$rc" = 7 ] && grep -qx "$T/share" "$T/mounted"'
	kill "$holder" 2> /dev/null
	wait "$holder" 2> /dev/null
	xfer status
	check "XFER-13 its owner gone: not busy (the lock is taken over)" grep -qx off "$T/xfer.out"
	rm -rf "$T/run/x7-usb-transfer.lock"

	# still mounted in another mount namespace (an app's sandbox): refused
	mkdir -p "$T/proc/42"
	echo "36 35 179:4 / /share rw,noatime - exfat /dev/mmcblk0p4 rw" > "$T/proc/42/mountinfo"
	xfer start
	rc=$?
	check "XFER-14 X7DATA mounted in another namespace: exit 2, mounted here again, no drive" \
		eval '[ "$rc" = 2 ] && grep -qx "$T/share" "$T/mounted" && [ ! -e "$G/configs/c.1/mass_storage.usb0" ] &&
		[ ! -e "$T/run/x7-usb-transfer" ]'
	rm -rf "$T/proc/42"
	rm -f "$T/sys/class/block/mmcblk0p4/dev"
	xfer start
	rc=$?
	check "XFER-14 no device number to look for: refused (fail closed)" \
		eval '[ "$rc" = 2 ] && grep -qx "$T/share" "$T/mounted"'
	echo 179:4 > "$T/sys/class/block/mmcblk0p4/dev"
	mv "$T/proc/1/mountinfo" "$T/proc/1/mountinfo.off"
	xfer start
	rc=$?
	check "XFER-14 no readable mountinfo (empty glob): refused (fail closed)" \
		eval '[ "$rc" = 2 ] && grep -qx "$T/share" "$T/mounted" && [ ! -e "$G/configs/c.1/mass_storage.usb0" ]'
	mv "$T/proc/1/mountinfo.off" "$T/proc/1/mountinfo"

	# in use in another namespace and the mount back also fails: the
	# guard stays (status ejected) so a later stop can mount it, exit 2
	mkdir -p "$T/proc/42"
	echo "36 35 179:4 / /share rw,noatime - exfat /dev/mmcblk0p4 rw" > "$T/proc/42/mountinfo"
	touch "$T/fail.mount"
	: > "$EV"
	xfer start
	rc=$?
	check "XFER-14 ...and mount back fails: exit 2, guard kept, not mounted" \
		eval '[ "$rc" = 2 ] && [ -e "$T/run/x7-usb-transfer" ] &&
		! grep -qx "$T/share" "$T/mounted" &&
		[ ! -e "$G/configs/c.1/mass_storage.usb0" ] &&
		[ ! -e "$T/run/x7-datarepair.lock" ]'
	xfer status
	check "XFER-14 ...status ejected while the guard stays" \
		grep -qx ejected "$T/xfer.out"
	rm -f "$T/fail.mount"
	rm -rf "$T/proc/42"
	xfer stop
	rc=$?
	check "XFER-14 ...then stop mounts X7DATA and clears the guard" \
		eval '[ "$rc" = 0 ] && grep -qx "$T/share" "$T/mounted" &&
		[ ! -e "$T/run/x7-usb-transfer" ]'

	# "mount": the card left unmounted, mounted again and nothing else
	echo 0 > "$T/probe.calls"
	echo fat32 > "$T/fs"
	echo 1 > "$T/dirty"
	echo fat32 > "$T/run/x7-data.dirty"
	grep -vx "$T/share" "$T/mounted" > "$T/mounted.new"
	mv "$T/mounted.new" "$T/mounted"
	: > "$EV"
	xfer mount
	rc=$?
	check "XFER-21 mount: exit 0, mounted, no fsck, the marker kept, no guard" \
		eval '[ "$rc" = 0 ] && grep -qx "$T/share" "$T/mounted" && ! grep -q fsck "$EV" &&
		grep -qx fat32 "$T/run/x7-data.dirty" && [ ! -e "$T/run/x7-usb-transfer" ] &&
		[ ! -e "$T/run/x7-datarepair.lock" ] && [ ! -e "$T/run/x7-usb-transfer.lock" ]'
	: > "$EV"
	xfer mount
	rc=$?
	check "XFER-21 ...with it mounted already: exit 0, no second mount" \
		eval '[ "$rc" = 0 ] && ! grep -qE "^mount " "$EV"'
	grep -vx "$T/share" "$T/mounted" > "$T/mounted.new"
	mv "$T/mounted.new" "$T/mounted"
	echo "1 fat32" > "$T/run/x7-usb-transfer"
	xfer mount
	rc=$?
	check "XFER-21 ...with a guard (a stop to finish): exit 6, not mounted" \
		eval '[ "$rc" = 6 ] && ! grep -qx "$T/share" "$T/mounted" && [ -e "$T/run/x7-usb-transfer" ]'
	rm -f "$T/run/x7-usb-transfer"
	lock_holder x7-datarepair
	local mrep=$holder_pid
	mkdir "$T/run/x7-datarepair.lock"
	echo "$mrep" > "$T/run/x7-datarepair.lock/pid"
	xfer mount
	rc=$?
	check "XFER-21 ...under a running repair: exit 2, not mounted, its lock left" \
		eval '[ "$rc" = 2 ] && ! grep -qx "$T/share" "$T/mounted" && [ -e "$T/run/x7-datarepair.lock/pid" ]'
	kill "$mrep" 2> /dev/null
	wait "$mrep" 2> /dev/null
	rm -rf "$T/run/x7-datarepair.lock"
	touch "$T/fail.mount"
	rm -f "$T/run/x7-data.dirty"
	xfer mount
	rc=$?
	check "XFER-21 ...a mount that fails: exit 2, no marker, no guard" \
		eval '[ "$rc" = 2 ] && [ ! -e "$T/run/x7-data.dirty" ] && [ ! -e "$T/run/x7-usb-transfer" ]'
	rm -f "$T/fail.mount" "$T/dirty"
	xfer mount
	# the PC has it
	xfer start
	xfer mount
	rc=$?
	check "XFER-21 ...while the PC has the drive: exit 3, not mounted" \
		eval '[ "$rc" = 3 ] && ! grep -qx "$T/share" "$T/mounted"'
	# a stop that verified it clean leaves no old marker behind
	echo exfat > "$T/run/x7-data.dirty"
	xfer stop
	rc=$?
	check "XFER-22 a clean stop removes a stale repair marker" \
		eval '[ "$rc" = 0 ] && [ ! -e "$T/run/x7-data.dirty" ]'
	# a start killed between its guard and its unmount
	echo "1 fat32" > "$T/run/x7-usb-transfer"
	echo 1 > "$T/dirty"
	: > "$EV"
	xfer stop
	rc=$?
	check "XFER-23 a guard over a mounted card, the drive off: exit 0, guard gone, nothing probed or marked" \
		eval '[ "$rc" = 0 ] && [ ! -e "$T/run/x7-usb-transfer" ] && ! grep -q datapart "$EV" &&
		[ ! -e "$T/run/x7-data.dirty" ] && grep -qx "$T/share" "$T/mounted"'
	rm -f "$T/dirty" "$T/fs"

	# a drive the gadget can neither plug in nor take back: X7DATA stays
	# the PC's (never mounted here), and status sends the frontend to stop
	mkdir -p "$MS/lun.0"
	chmod a-w "$G/functions"
	rm -rf "$T/udc/ci_hdrc.0"
	xfer start
	rc=$?
	xfer status
	check "XFER-15 refused and not taken back: exit 5, the guard kept, not mounted, status ejected" \
		eval '[ "$rc" = 5 ] && [ -e "$T/run/x7-usb-transfer" ] && ! grep -qx "$T/share" "$T/mounted" &&
		grep -qx ejected "$T/xfer.out"'
	xfer start
	rc=$?
	check "XFER-15 ...a start then finishes nothing of its own (exit 6)" [ "$rc" = 6 ]
	chmod u+w "$G/functions"
	mkdir -p "$T/udc/ci_hdrc.0"
	xfer stop
	rc=$?
	check "XFER-15 ...and stop takes it back and mounts it" \
		eval '[ "$rc" = 0 ] && grep -qx "$T/share" "$T/mounted" && [ ! -d "$MS" ] && [ -e "$G/configs/c.1/acm.usb0" ]'

	# power-off with the drive on the PC: S20x7usb gives it back first
	xfer start
	prep "$OVL/etc/init.d/S20x7usb" "$T/initd/S20x7usb"
	run "$T/initd/S20x7usb" stop
	check "XFER-16 power-off: the drive taken back, the serial gadget, X7DATA left unmounted" \
		eval '[ ! -e "$G/configs/c.1/mass_storage.usb0" ] && [ -e "$G/configs/c.1/acm.usb0" ] &&
		! grep -qx "$T/share" "$T/mounted"'
	xfer stop

	# The PC is left without the device for a while around every change of
	# the function set (a PC that sees it go and come back within
	# milliseconds resets the port and keeps its COM port, no drive), and
	# the controller's state is logged some seconds after the plug-in.
	# (the two waits call the stub by its path: BusyBox's shell runs its own
	# sleep applet without looking at PATH)
	perl -pi -e 'BEGIN { $T = $ENV{T} }
		s{^HOLD=.*}{HOLD=1.5}; s{^DIAG=.*}{DIAG=3};
		s{^(\s+)sleep "\$(HOLD|DIAG|EJECT_STEP)"}{$1$T/stub/sleep "\$$2"}' "$T/x7-usb-gadget"
	echo configured > "$T/udc/ci_hdrc.0/state"
	stub sleep 'echo "sleep $1 UDC=[$(cat "$T/cfg/usb_gadget/x7game2/UDC" 2>/dev/null)]" >> "$EV"'
	: > "$EV"
	: > "$T/kmsg"
	xfer start
	rc=$?
	sleep 1
	check "XFER-17 start: held unplugged 1.5 s (the gadget unbound then), then plugged in" \
		eval '[ "$rc" = 0 ] && grep -qx "sleep 1.5 UDC=\[\]" "$EV" && grep -qx ci_hdrc.0 "$G/UDC" &&
		[ "$(grep -c "^sleep 1.5 " "$EV")" = 1 ]'
	check "XFER-17 the controller state is logged some seconds after the plug-in" \
		eval 'grep -q "x7-usb-gadget: USB drive: the PC.s side after 3 s: udc configured" "$T/kmsg"'
	# Poison the configfs defaults (0x80, 500 mA) while the drive is bound:
	# every UDC write of the stop (the unbind, then the bind) must put
	# 0xc0/2 back first. Without power_config in the unbind, its write
	# would log the defaults here.
	echo 0x80 > "$G/configs/c.1/bmAttributes"
	echo 500 > "$G/configs/c.1/MaxPower"
	: > "$T/udc.writes"
	: > "$T/forced_eject.out"
	ln -s "$T/forced_eject.out" "$MS/lun.0/forced_eject"
	: > "$EV"
	: > "$T/kmsg"
	xfer stop
	rc=$?
	check "XFER-17 stop: held unplugged 1.5 s too, once, and the serial gadget plugged in" \
		eval '[ "$rc" = 0 ] && [ "$(grep -c "^sleep 1.5 UDC=\[\]" "$EV")" = 1 ] && grep -qx ci_hdrc.0 "$G/UDC" &&
		[ -e "$G/configs/c.1/acm.usb0" ]'
	check "XFER-17 stop: forced_eject, fixed 2 s wait while still bound, then unbind and drop" \
		eval '[ "$(cat "$T/forced_eject.out")" = 1 ] &&
		grep -q "medium withdrawn (forced_eject); waiting 2 s before the unplug" "$T/kmsg" &&
		awk "/medium withdrawn \(forced_eject\)/ { w = NR } /gadget unplugged/ { u = NR } END { exit !(w && u && w < u) }" "$T/kmsg" &&
		awk "/^sleep 0\.2 UDC=\[ci_hdrc\.0\]$/ { w = NR } /^sleep 1\.5 UDC=\[\]$/ { u = NR } END { exit !(w && u && w < u) }" "$EV"'
	check "XFER-17 every UDC write of stop (unbind, bind) restored the power attributes first" \
		eval '[ "$(wc -l < "$T/udc.writes")" = 2 ] &&
		! grep -q -v "bmAttributes=0xc0 MaxPower=2$" "$T/udc.writes" &&
		grep -q "^UDC=\[\] " "$T/udc.writes" &&
		grep -q "^UDC=\[ci_hdrc.0\] " "$T/udc.writes" &&
		[ "$(cat "$G/configs/c.1/bmAttributes")" = 0xc0 ] &&
		[ "$(cat "$G/configs/c.1/MaxPower")" = 2 ]'
	: > "$EV"
	usbnet_run net-sync
	check "XFER-17 a net-sync that changes nothing does not unplug the PC (no hold)" \
		eval '! grep -q "^sleep 1.5" "$EV"'
	echo off > "$T/devopts.value"
	: > "$EV"
	usbnet_run net-sync
	check "XFER-17 net-sync dropping the network function holds too, before the serial gadget is back" \
		eval 'grep -qx "sleep 1.5 UDC=\[\]" "$EV" && [ ! -e "$G/configs/c.1/ncm.usb0" ] && grep -qx ci_hdrc.0 "$G/UDC"'
	check "XFER-17 the serial-only configuration is self-powered, asks 2 mA" \
		eval '[ "$(cat "$G/configs/c.1/bmAttributes")" = 0xc0 ] && [ "$(cat "$G/configs/c.1/MaxPower")" = 2 ]'

	# A TERM at power-off (or a timeout kill) during the hold: the trap
	# must put the serial shell back instead of leaving the UDC unbound
	# until a reboot. Stub sleep to block inside the hold, then signal it.
	cat > "$T/stub/sleep" <<EOF
#!/bin/sh
echo "sleep \$1 UDC=[\$(cat "$T/cfg/usb_gadget/x7game2/UDC" 2>/dev/null)]" >> "$T/events"
# only the unplug hold (1.5 s) blocks here and raises the marker: a
# diagnostic's sleep 3 (DIAG, still pending from net-sync) is not the hold
test "\$1" = 1.5 || exit 0
echo ready > "$T/sleep.ready"
while test ! -e "$T/sleep.release"; do
	"$T/real/sleep" 0.05
done
EOF
	chmod +x "$T/stub/sleep"
	rm -f "$T/sleep.ready" "$T/sleep.release"
	# a diagnostic child of net-sync finishing sleep 3 now must not look
	# like the unplug hold
	: > "$EV"
	"$T/stub/sleep" 3 &
	diag=$!
	for i in 1 2 3 4 5 6 7 8 9 10; do
		grep -q "^sleep 3 " "$EV" && break
		sleep 0.05
	done
	check "XFER-18 a diagnostic sleep (3 s) is not the unplug hold" \
		eval '[ ! -e "$T/sleep.ready" ] && grep -q "^sleep 3 " "$EV"'
	: > "$T/sleep.release"
	wait "$diag" 2>/dev/null
	rm -f "$T/sleep.ready" "$T/sleep.release"
	: > "$EV"
	( exec env -i PATH="$T/stub:$T/real" T="$T" $SHC "$T/x7-usb-gadget" \
		storage-on "$T/dev/mmcblk0p4" > "$T/gadget.out" 2>&1 ) &
	local victim=$!
	for i in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20; do
		test -e "$T/sleep.ready" && break
		sleep 0.1
	done
	check "XFER-18 a start is stopped in the unplug hold" \
		eval '[ -e "$T/sleep.ready" ] && grep -qx "sleep 1.5 UDC=\[\]" "$EV"'
	kill -TERM "$victim"
	# free the stub before waiting: a trapped shell runs its trap only
	# once the child it waits for has gone
	: > "$T/sleep.release"
	wait "$victim" 2>/dev/null
	check "XFER-18 TERM in the hold: the serial gadget is back and plugged in" \
		eval 'grep -qx ci_hdrc.0 "$G/UDC" && [ -e "$G/configs/c.1/acm.usb0" ] &&
		[ ! -e "$G/configs/c.1/mass_storage.usb0" ]'
	check "XFER-18 ...and the lock folder is gone" \
		eval '[ ! -e "$T/run/x7-usb-net.lock" ]'
	usbnet_run storage-state
	check "XFER-18 ...the transfer is still ejected, so stop can mount X7DATA back" \
		grep -qx ejected "$T/gadget.out"
	rm -f "$T/stub/sleep" "$T/sleep.ready" "$T/sleep.release"
	echo on > "$T/devopts.value"
	check "XFER-18 every UDC write in this test had bmAttributes 0xc0, MaxPower 2 first" \
		eval '[ -s "$T/udc.writes" ] && ! grep -q -v "bmAttributes=0xc0 MaxPower=2$" "$T/udc.writes"'
}

# CARD: every state of X7DATA against every script that changes it
. "$HERE/card-states.sh"

# DEF: the USB debug shell is OFF by default. A missing devopts file, line
# or value means off everywhere it is read (x7-devopts, x7-usb-shell,
# x7-usb-gadget). An update writes nothing: a console that never chose has
# the shell off, and a chosen line stays.
t_usbdefault() {
	local f D v S
	new_env usbdef
	D=$T/boot/x7game/devopts
	f=$T/boot/x7game/usb-shell-default
	dv() { run "$T/libexec/x7-devopts" "$@"; cat "$T/out"; }

	# x7-devopts itself
	rm -f "$D"
	check "DEF-1 x7-devopts: no file: usb_shell off" [ "$(dv usb_shell)" = off ]
	check "DEF-1 ...both lines: usb_shell=off, boot_console=off" \
		[ "$(dv | tr '\n' ' ')" = "usb_shell=off boot_console=off " ]
	printf 'boot_console=on\n' > "$D"
	check "DEF-1 a file without the line: off" [ "$(dv usb_shell)" = off ]
	printf 'usb_shell=maybe\n' > "$D"
	check "DEF-1 an invalid value: off" [ "$(dv usb_shell)" = off ]
	printf 'usb_shell = on\r\nboot_console=on\r\n' > "$D"
	check "DEF-1 on (blanks and CR as a PC editor leaves them): on" [ "$(dv usb_shell)" = on ]
	printf 'usb_shell=off\n' > "$D"
	check "DEF-1 off: off" [ "$(dv usb_shell)" = off ]
	# the standing "When connected to a computer" mirrored from sysconf:
	# only Charge only keeps the shell off; Ask, files and debug follow the
	# switch as a missing line does; an unknown or empty value fails closed
	printf 'usb_shell=on\nusb_connect=charge\n' > "$D"
	check "DEF-1 usb_connect=charge: usb_shell off" [ "$(dv usb_shell)" = off ]
	printf 'usb_shell=on\nusb_connect=ask\n' > "$D"
	check "DEF-1 usb_connect=ask: follows the switch (on)" \
		[ "$(dv usb_shell)" = on ]
	printf 'usb_shell=on\nusb_connect=files\n' > "$D"
	check "DEF-1 usb_connect=files: follows the switch (on)" \
		[ "$(dv usb_shell)" = on ]
	printf 'usb_shell=on\nusb_connect=debug\n' > "$D"
	check "DEF-1 usb_connect=debug: usb_shell on" [ "$(dv usb_shell)" = on ]
	printf 'usb_shell=on\nusb_connect=banana\n' > "$D"
	check "DEF-1 usb_connect unknown fails closed (off)" \
		[ "$(dv usb_shell)" = off ]
	printf 'usb_shell=on\nusb_connect=\n' > "$D"
	check "DEF-1 usb_connect empty fails closed (off)" \
		[ "$(dv usb_shell)" = off ]
	printf 'usb_shell=on\nusb_connect=ask\nusb_connect=banana\n' > "$D"
	check "DEF-1 the last usb_connect line wins (unknown: off)" \
		[ "$(dv usb_shell)" = off ]
	printf 'usb_shell=on\nusb_connect=ask\n' > "$D"
	: > "$T/run/x7-usb-charge"
	check "DEF-1 Charge only for the cable wins under Ask" \
		[ "$(dv usb_shell)" = off ]
	rm -f "$T/run/x7-usb-charge"
	printf 'usb_shell=on\nusb_connect=debug\n' > "$D"
	check "DEF-1 usb_connect=debug with the switch on: on" \
		[ "$(dv usb_shell)" = on ]
	printf 'usb_shell=off\nusb_connect=debug\n' > "$D"
	check "DEF-1 usb_connect=debug with usb_shell off: off" \
		[ "$(dv usb_shell)" = off ]
	printf 'usb_shell=on\n' > "$D"
	check "DEF-1 no usb_connect line: the switch alone still opens it" \
		[ "$(dv usb_shell)" = on ]

	# a fresh image: the marker is there, no devopts: nothing is written, the shell is off
	rm -f "$D"
	echo off > "$f"
	: > "$T/mounted"
	run "$T/initd/S00x7boot" start
	check "DEF-2 a fresh image: devopts is not created" test ! -e "$D"
	check "DEF-2 ...the shell is off" [ "$(dv usb_shell)" = off ]

	# an update: no marker (an older system's card)
	rm -f "$f" "$D"
	: > "$T/mounted"
	run "$T/initd/S00x7boot" start
	check "DEF-3 an update, no devopts file: none is written, the shell is off" \
		eval '[ "$lrc" = 0 ] && [ ! -e "$D" ] && [ "$(dv usb_shell)" = off ]'
	check "DEF-8 ...the marker the 0.4.0 and 0.5.0 test builds look for is written" \
		eval '[ "$(cat "$f")" = off ] && [ ! -e "$f.x7new" ]'
	rm -f "$f"
	mkdir "$f.x7new"
	: > "$T/mounted"
	run "$T/initd/S00x7boot" start
	check "DEF-8 a marker that cannot be written does not stop the start" \
		eval '[ "$lrc" = 0 ] && [ ! -e "$f" ]'
	rmdir "$f.x7new"
	for v in 'boot_console=on' 'usb_shell=maybe' 'usb_shell=off'; do
		printf '%s\n' "$v" > "$D"
		: > "$T/mounted"
		run "$T/initd/S00x7boot" start
		check "DEF-3 an update with '$v': left as it was, the shell off" \
			eval '[ "$(cat "$D")" = "$v" ] && [ "$(dv usb_shell)" = off ]'
	done
	printf 'usb_shell = on\r\nboot_console=on\r\n' > "$D"
	cp "$D" "$T/devopts.before"
	: > "$T/mounted"
	run "$T/initd/S00x7boot" start
	check "DEF-4 an update with usb_shell=on: byte for byte as it was, still on" \
		eval 'cmp -s "$D" "$T/devopts.before" && [ "$(dv usb_shell)" = on ]'

	# a PIN, or child mode: the start writes nothing either
	S=$T/boot/x7game/security
	for v in 'pin_hash=0123abcd' 'child=1'; do
		printf 'version=1\n%s\n' "$v" > "$S"
		rm -f "$D"
		: > "$T/mounted"
		run "$T/initd/S00x7boot" start
		check "DEF-6 an update with $v: no devopts written, the shell off" \
			eval '[ ! -e "$D" ] && [ "$(dv usb_shell)" = off ] &&
			[ "$(cat "$S")" = "$(printf "version=1\n%s" "$v")" ]'
	done
	rm -f "$S" "$D"

	# DEF-7: what 0.4.0-rc1 to 0.5.0-rc2 switched on by themselves is switched
	# off once. Their step wrote the one line and the marker before the clock
	# was set, so both read 1980-01-01 00:00:00 UTC from FAT
	local C=$T/boot/x7game/usb-shell-checked
	old_card() {	# old_card <devopts text> [devopts date] [marker date]
		rm -f "$C" "$D" "$f"
		printf "$1" > "$D"
		echo off > "$f"
		touch -d "${2:-@315532800}" "$D"
		touch -d "${3:-@315532800}" "$f"
		cp -p "$D" "$T/devopts.before"
		: > "$T/mounted"
		run "$T/initd/S00x7boot" start
	}
	old_card 'usb_shell=on\n'
	check "DEF-7 the file the old step wrote: the shell is switched off" eval \
		'[ "$lrc" = 0 ] && [ "$(cat "$D")" = usb_shell=off ] && [ "$(dv usb_shell)" = off ] && [ -e "$C" ]'
	printf 'usb_shell=on\n' > "$D"
	touch -d @315532800 "$D"
	: > "$T/mounted"
	run "$T/initd/S00x7boot" start
	check "DEF-7 ...once: switched on again, it stays, whatever it looks like" \
		[ "$(dv usb_shell)" = on ]
	kept() {	# kept <what>
		check "DEF-7 $1: left as it was, still on" eval \
			'cmp -s "$D" "$T/devopts.before" && [ "$(dv usb_shell)" = on ] && [ -e "$C" ]'
	}
	old_card 'usb_shell=on\n' '2026-12-20 10:00:00'
	kept "the one line made on a computer (a real date)"
	old_card 'usb_shell=on\n' @315532802
	kept "a date two seconds after FAT's first"
	old_card 'usb_shell=on\nboot_console=off\n'
	kept "a file the menu wrote"
	old_card 'usb_shell=on\r\n'
	kept "the one line with a CR"
	old_card 'usb_shell=on'
	kept "the one line without its end"
	old_card 'usb_shell=on\n' @315532800 '2026-11-01 10:00:00'
	kept "a card whose marker came with its image"
	rm -f "$C" "$f"
	printf 'usb_shell=on\n' > "$D"
	touch -d @315532800 "$D"
	cp -p "$D" "$T/devopts.before"
	: > "$T/mounted"
	run "$T/initd/S00x7boot" start
	kept "a card without the marker"
	check "DEF-8 ...which is written after that check, not before it" test -e "$f"
	# a write that fails is tried again at the next start
	mkdir "$D.x7new"
	old_card 'usb_shell=on\n'
	check "DEF-7 a failed write: not marked done, the start goes on" eval \
		'[ "$lrc" = 0 ] && [ ! -e "$C" ] && cmp -s "$D" "$T/devopts.before"'
	rmdir "$D.x7new"
	: > "$T/mounted"
	run "$T/initd/S00x7boot" start
	check "DEF-7 ...and the next start does it" eval '[ "$(cat "$D")" = usb_shell=off ] && [ -e "$C" ]'
	check "DEF-7 a new card's image ships the done marker" \
		grep -q 'echo checked > "$fs/x7game/usb-shell-checked"' \
		"$ROOT/br2-external/board/r36sx/post-image.sh"
	rm -f "$D" "$f" "$C"

	# the shell and the network follow: x7-usb-shell idles, x7-usb-gadget adds no network
	printf '#!/bin/sh\nexec %s %s "$@"\n' "$SHC" "$T/libexec/x7-devopts" > "$T/stub/devopts"
	chmod +x "$T/stub/devopts"
	rm -f "$T/stub/sleep" "$D"
	perl -pe '
		BEGIN { $T = $ENV{T} }
		s{^TTY=.*}{TTY=/dev/null};
		s{^OPTS=.*}{OPTS=$T/stub/devopts};
		s{^PIDFILE=.*}{PIDFILE=$T/run/x7-usb-shell.pid};
		s{^SEC=.*}{SEC=$T/security};
		s{^CHILDMODE=.*}{CHILDMODE=$T/libexec/x7-childmode};
		s{^STATE=.*}{STATE=$T/run/x7-usb-shell.state};
		s{/usr/sbin/x7-usb-gadget}{/bin/true}g;
	' "$OVL/usr/libexec/x7-usb-shell" > "$T/x7-usb-shell"
	env -i PATH="$T/stub:$T/real" HOME="$T" T="$T" setsid $SHC "$T/x7-usb-shell" > /dev/null 2>&1 &
	local sp=$!
	local i
	for i in 1 2 3 4 5 6 7 8 9 10; do
		grep -q "shell off" "$T/run/x7-usb-shell.state" 2> /dev/null && break
		sleep 0.2
	done
	check "DEF-5 no devopts file: x7-usb-shell offers no shell (state: shell off)" \
		grep -q "shell off" "$T/run/x7-usb-shell.state"
	check "DEF-5 ...and it did not start one" eval '! grep -q "shell started" "$T/run/x7-usb-shell.state"'
	kill "$sp" 2> /dev/null
	pkill -f "$T/x7-usb-shell" 2> /dev/null

	# standing Charge only keeps the shell closed; Ask follows the switch
	# (it starts the shell); an unknown usb_connect fails closed
	printf 'usb_shell=on\nusb_connect=charge\n' > "$D"
	rm -f "$T/run/x7-usb-shell.state"
	env -i PATH="$T/stub:$T/real" HOME="$T" T="$T" setsid $SHC "$T/x7-usb-shell" > /dev/null 2>&1 &
	sp=$!
	for i in 1 2 3 4 5 6 7 8 9 10; do
		grep -q "shell off" "$T/run/x7-usb-shell.state" 2> /dev/null && break
		sleep 0.2
	done
	check "DEF-5 usb_connect=charge: x7-usb-shell offers no shell" \
		grep -q "shell off" "$T/run/x7-usb-shell.state"
	kill "$sp" 2> /dev/null
	pkill -f "$T/x7-usb-shell" 2> /dev/null
	printf 'usb_shell=on\nusb_connect=ask\n' > "$D"
	rm -f "$T/run/x7-usb-shell.state"
	env -i PATH="$T/stub:$T/real" HOME="$T" T="$T" setsid $SHC "$T/x7-usb-shell" > /dev/null 2>&1 &
	sp=$!
	for i in 1 2 3 4 5 6 7 8 9 10; do
		grep -q "shell started" "$T/run/x7-usb-shell.state" 2> /dev/null && break
		sleep 0.2
	done
	check "DEF-5 usb_connect=ask: x7-usb-shell follows the switch (starts)" \
		grep -q "shell started" "$T/run/x7-usb-shell.state"
	kill "$sp" 2> /dev/null
	pkill -f "$T/x7-usb-shell" 2> /dev/null
	printf 'usb_shell=on\nusb_connect=banana\n' > "$D"
	rm -f "$T/run/x7-usb-shell.state"
	env -i PATH="$T/stub:$T/real" HOME="$T" T="$T" setsid $SHC "$T/x7-usb-shell" > /dev/null 2>&1 &
	sp=$!
	for i in 1 2 3 4 5 6 7 8 9 10; do
		grep -q "shell off" "$T/run/x7-usb-shell.state" 2> /dev/null && break
		sleep 0.2
	done
	check "DEF-5 usb_connect unknown: x7-usb-shell fails closed (shell off)" \
		grep -q "shell off" "$T/run/x7-usb-shell.state"
	kill "$sp" 2> /dev/null
	pkill -f "$T/x7-usb-shell" 2> /dev/null
	rm -f "$D"

	local G=$T/cfg/usb_gadget/x7game2
	mkdir -p "$T/cfg/usb_gadget" "$T/udc/ci_hdrc.0"
	echo "$T/cfg" >> "$T/mounted"
	: > "$T/kmsg"
	stub ifconfig 'echo "ifconfig $*" >> "$EV"'
	usbnet_gadget
	usbnet_run
	check "DEF-5 no devopts file: the gadget has the serial function and no network function, PID 0104" \
		eval '[ -e "$G/configs/c.1/acm.usb0" ] && [ ! -e "$G/configs/c.1/ncm.usb0" ] && [ "$(cat "$G/idProduct")" = 0x0104 ] && grep -qx ci_hdrc.0 "$G/UDC"'
	check "DEF-5 ...no address on usb0" eval '! grep -q "^ifconfig usb0" "$EV"'
	usbnet_run net-sync
	check "DEF-5 a net-sync with the file missing changes nothing" eval '[ ! -e "$G/configs/c.1/ncm.usb0" ]'
	printf 'usb_shell=on\n' > "$D"
	usbnet_run net-sync
	check "DEF-5 usb_shell=on: the network function comes" test -e "$G/configs/c.1/ncm.usb0"
	# standing Charge only keeps the network off; Ask follows the switch
	printf 'usb_shell=on\nusb_connect=charge\n' > "$D"
	usbnet_run net-sync
	check "DEF-5 usb_connect=charge: the network function goes away" \
		eval '[ ! -e "$G/configs/c.1/ncm.usb0" ] && grep -qx ci_hdrc.0 "$G/UDC"'
	run "$T/libexec/x7-devopts" usb_shell
	check "DEF-5 ...and x7-devopts says usb_shell off" grep -qx off "$T/out"
	printf 'usb_shell=on\nusb_connect=ask\n' > "$D"
	usbnet_run net-sync
	check "DEF-5 usb_connect=ask: the network function comes as the switch says" \
		eval '[ -e "$G/configs/c.1/ncm.usb0" ] && grep -qx ci_hdrc.0 "$G/UDC"'
	printf 'usb_shell=on\nusb_connect=banana\n' > "$D"
	usbnet_run net-sync
	check "DEF-5 usb_connect unknown fails closed: the network function goes away" \
		eval '[ ! -e "$G/configs/c.1/ncm.usb0" ] && grep -qx ci_hdrc.0 "$G/UDC"'
	run "$T/libexec/x7-devopts" usb_shell
	check "DEF-5 ...and x7-devopts says usb_shell off" grep -qx off "$T/out"
	: > "$G/UDC"
	rm -rf "$G"
	printf 'usb_shell=on\nusb_connect=charge\n' > "$D"
	usbnet_run
	check "DEF-5 boot with usb_connect=charge: serial only, no network function" \
		eval '[ -e "$G/configs/c.1/acm.usb0" ] && [ ! -e "$G/configs/c.1/ncm.usb0" ] &&
		[ "$(cat "$G/idProduct")" = 0x0104 ] && grep -qx ci_hdrc.0 "$G/UDC"'
	: > "$G/UDC"
	rm -rf "$G"
	printf 'usb_shell=on\nusb_connect=ask\n' > "$D"
	usbnet_run
	check "DEF-5 boot with usb_connect=ask: serial and network as the switch says" \
		eval '[ -e "$G/configs/c.1/acm.usb0" ] && [ -e "$G/configs/c.1/ncm.usb0" ] &&
		[ "$(cat "$G/idProduct")" = 0x0105 ] && grep -qx ci_hdrc.0 "$G/UDC"'
	: > "$G/UDC"
	rm -rf "$G"
	printf 'usb_shell=on\nusb_connect=banana\n' > "$D"
	usbnet_run
	check "DEF-5 boot with usb_connect unknown: serial only (fail closed)" \
		eval '[ -e "$G/configs/c.1/acm.usb0" ] && [ ! -e "$G/configs/c.1/ncm.usb0" ] &&
		[ "$(cat "$G/idProduct")" = 0x0104 ] && grep -qx ci_hdrc.0 "$G/UDC"'
	printf 'usb_shell=banana\n' > "$D"
	usbnet_run net-sync
	check "DEF-5 an invalid value takes it away again" eval '[ ! -e "$G/configs/c.1/ncm.usb0" ]'
}

# CHILD: child mode closes the USB debug shell and the network function no
# matter what usb_shell says. The frontend turns usb_shell off when a first
# PIN is set or child mode turns on (security.c); these two scripts are the
# second lock, through /usr/libexec/x7-childmode (the same reader x7-launch
# uses): security.c's grammar for child=, and a security file that is not a
# plain readable file counts as child mode (fail-closed).
t_childguard() {
	new_env childguard
	local S=$T/x7-usb-shell SEC=$T/security G=$T/cfg/usb_gadget/x7game2 i pid
	# here: real sleep (the waits are what is tested), /dev/null as the port
	rm -f "$T/stub/sleep"
	echo on > "$T/devopts.value"
	printf '#!/bin/sh\ncat %s/devopts.value\n' "$T" > "$T/stub/devopts"
	chmod +x "$T/stub/devopts"
	perl -pe '
		BEGIN { $T = $ENV{T} }
		s{^TTY=.*}{TTY=/dev/null};
		s{^OPTS=.*}{OPTS=$T/stub/devopts};
		s{^SEC=.*}{SEC=$T/security};
		s{^CHILDMODE=.*}{CHILDMODE=$T/libexec/x7-childmode};
		s{^PIDFILE=.*}{PIDFILE=$T/run/x7-usb-shell.pid};
		s{^STATE=.*}{STATE=$T/run/x7-usb-shell.state};
		s{/usr/sbin/x7-usb-gadget}{/bin/true}g;
	' "$OVL/usr/libexec/x7-usb-shell" > "$S"

	# child=1 with usb_shell=on: the shell stays closed
	printf 'child=1\n' > "$SEC"
	rm -f "$T/run/x7-usb-shell.state"
	env -i PATH="$T/stub:$T/real" HOME="$T" setsid $SHC "$S" > /dev/null 2>&1 &
	pid=$!
	for i in 1 2 3 4 5 6 7 8 9 10; do
		grep -q "shell off" "$T/run/x7-usb-shell.state" 2> /dev/null && break
		sleep 0.2
	done
	check "CHILD child mode on, usb_shell=on: the shell stays closed (state: shell off)" \
		grep -q "shell off" "$T/run/x7-usb-shell.state"
	check "CHILD ...and no shell started" \
		eval '! grep -q "shell started" "$T/run/x7-usb-shell.state"'
	kill "$pid" 2> /dev/null
	pkill -f "$S" 2> /dev/null

	# a security file that is not a plain readable file: child mode anyway
	# (fail-closed - root is the one thing that must not slip through)
	rm -f "$SEC"
	mkdir "$SEC"
	rm -f "$T/run/x7-usb-shell.state"
	env -i PATH="$T/stub:$T/real" HOME="$T" setsid $SHC "$S" > /dev/null 2>&1 &
	pid=$!
	for i in 1 2 3 4 5 6 7 8 9 10; do
		grep -q "shell off" "$T/run/x7-usb-shell.state" 2> /dev/null && break
		sleep 0.2
	done
	check "CHILD a security file that is not a plain file: child mode anyway" \
		grep -q "shell off" "$T/run/x7-usb-shell.state"
	check "CHILD ...and no shell started" \
		eval '! grep -q "shell started" "$T/run/x7-usb-shell.state"'
	kill "$pid" 2> /dev/null
	pkill -f "$S" 2> /dev/null
	rmdir "$SEC"

	# the control: child=0 with usb_shell=on starts the shell
	printf 'child=0\n' > "$SEC"
	rm -f "$T/run/x7-usb-shell.state"
	env -i PATH="$T/stub:$T/real" HOME="$T" setsid $SHC "$S" > /dev/null 2>&1 &
	pid=$!
	for i in 1 2 3 4 5 6 7 8 9 10; do
		grep -q "shell started" "$T/run/x7-usb-shell.state" 2> /dev/null && break
		sleep 0.2
	done
	check "CHILD child mode off (child=0), usb_shell=on: the shell starts" \
		grep -q "shell started" "$T/run/x7-usb-shell.state"
	kill "$pid" 2> /dev/null
	pkill -f "$S" 2> /dev/null

	# the network function follows the same refusal (x7-usb-gadget)
	mkdir -p "$T/cfg/usb_gadget" "$T/udc/ci_hdrc.0"
	echo "$T/cfg" >> "$T/mounted"
	: > "$T/kmsg"
	stub ifconfig 'echo "ifconfig $*" >> "$EV"'
	usbnet_gadget
	printf 'child=1\n' > "$SEC"
	usbnet_run
	check "CHILD child mode on at boot: the serial function, no network function" \
		eval '[ -e "$G/configs/c.1/acm.usb0" ] && [ ! -e "$G/configs/c.1/ncm.usb0" ]'
	printf 'child=0\n' > "$SEC"
	usbnet_run net-sync
	check "CHILD ...and child mode off brings the network (usb_shell=on all along)" \
		test -e "$G/configs/c.1/ncm.usb0"
}

t_usbnet() {
	new_env usbnet
	local G=$T/cfg/usb_gadget/x7game2 n
	mkdir -p "$T/cfg/usb_gadget" "$T/udc/ci_hdrc.0"
	echo "$T/cfg" >> "$T/mounted"
	: > "$T/kmsg"
	echo on > "$T/devopts.value"
	printf '#!/bin/sh\ncat %s/devopts.value\n' "$T" > "$T/stub/devopts"
	chmod +x "$T/stub/devopts"
	stub ifconfig 'echo "ifconfig $*" >> "$EV"'
	rm -f "$T/stub/sleep"
	usbnet_gadget

	# boot with the shell on: serial + NCM, the composite descriptor
	usbnet_run
	check "NET-1 shell on at boot: NCM next to ACM, both linked" \
		test -d "$G/functions/ncm.usb0" -a -e "$G/configs/c.1/ncm.usb0" -a -e "$G/configs/c.1/acm.usb0"
	check "NET-1 the composite descriptor: PID 0105, EF/02/01" \
		eval '[ "$(cat "$G/idProduct")" = 0x0105 ] && [ "$(cat "$G/bDeviceClass")" = 0xEF ] &&
		[ "$(cat "$G/bDeviceSubClass")" = 0x02 ] && [ "$(cat "$G/bDeviceProtocol")" = 0x01 ]'
	check "NET-1 fixed MAC addresses (Windows keeps its adapter settings)" \
		eval '[ "$(cat "$G/functions/ncm.usb0/host_addr")" = 02:58:37:00:00:01 ] &&
		[ "$(cat "$G/functions/ncm.usb0/dev_addr")" = 02:58:37:00:00:02 ]'
	check "NET-1 plugged in to the controller" grep -qx ci_hdrc.0 "$G/UDC"
	check "NET-1 usb0 is 10.77.0.2/24" grep -qx 'ifconfig usb0 10.77.0.2 netmask 255.255.255.0 up' "$EV"
	check "NET-1 the state file and the kernel log say so" \
		eval 'grep -qx ncm "$T/run/x7-usb-net.state" && grep -q "network function ncm" "$T/kmsg"'

	# the switch goes off: back to the plain serial gadget, re-plugged
	echo off > "$T/devopts.value"
	usbnet_run net-sync
	check "NET-2 shell off: no network function, none linked" \
		eval '[ ! -e "$G/configs/c.1/ncm.usb0" ] && [ ! -d "$G/functions/ncm.usb0" ]'
	check "NET-2 the plain serial descriptor again: PID 0104, class 02" \
		eval '[ "$(cat "$G/idProduct")" = 0x0104 ] && [ "$(cat "$G/bDeviceClass")" = 0x02 ] &&
		[ "$(cat "$G/bDeviceSubClass")" = 0x00 ]'
	check "NET-2 the serial function stays and the gadget is plugged in" \
		eval '[ -e "$G/configs/c.1/acm.usb0" ] && grep -qx ci_hdrc.0 "$G/UDC"'
	check "NET-2 state: none" grep -qx none "$T/run/x7-usb-net.state"

	# nothing to do: no unplugging for nothing
	n=$(wc -l < "$T/kmsg")
	: > "$T/events"
	usbnet_run net-sync
	check "NET-3 nothing changed: nothing done" eval '[ "$(wc -l < "$T/kmsg")" = "$n" ] && [ ! -s "$T/events" ]'

	# and on again: the network comes back without a reboot
	echo on > "$T/devopts.value"
	usbnet_run net-sync
	check "NET-4 switched on again: NCM is back" \
		test -e "$G/configs/c.1/ncm.usb0" -a -e "$G/configs/c.1/acm.usb0"
	check "NET-4 ...at 10.77.0.2" grep -qx 'ifconfig usb0 10.77.0.2 netmask 255.255.255.0 up' "$EV"
	n=$(wc -l < "$T/kmsg")
	usbnet_run net-sync
	check "NET-4 and a second call changes nothing" eval '[ "$(wc -l < "$T/kmsg")" = "$n" ]'

	# the function is chosen from /boot/x7game/usb-net
	mkdir -p "$G/os_desc" "$G/functions/rndis.usb0/os_desc/interface.rndis"
	echo rndis > "$T/usbnet"
	usbnet_run net-sync
	check "NET-5 usb-net=rndis: RNDIS instead of NCM" \
		eval '[ -e "$G/configs/c.1/rndis.usb0" ] && [ ! -e "$G/configs/c.1/ncm.usb0" ] && [ ! -d "$G/functions/ncm.usb0" ]'
	check "NET-5 ...with the Microsoft OS descriptors for Windows 10" \
		eval '[ "$(cat "$G/os_desc/use")" = 1 ] && [ "$(cat "$G/os_desc/qw_sign")" = MSFT100 ] &&
		[ "$(cat "$G/functions/rndis.usb0/os_desc/interface.rndis/compatible_id")" = RNDIS ]'
	echo ECM > "$T/usbnet"
	usbnet_run net-sync
	check "NET-5 usb-net=ECM (any case): ECM, and the OS descriptors are off again" \
		eval '[ -e "$G/configs/c.1/ecm.usb0" ] && [ ! -e "$G/configs/c.1/rndis.usb0" ] && [ "$(cat "$G/os_desc/use")" = 0 ]'
	echo off > "$T/usbnet"
	usbnet_run net-sync
	check "NET-5 usb-net=off: serial only even with the shell on" \
		eval '[ ! -e "$G/configs/c.1/ecm.usb0" ] && [ "$(cat "$G/idProduct")" = 0x0104 ]'
	echo "garbage" > "$T/usbnet"
	usbnet_run net-sync
	check "NET-5 anything else: NCM" test -e "$G/configs/c.1/ncm.usb0"
	rm -f "$T/usbnet"

	# a controller that cannot carry the function: serial only, no retry loop
	echo off > "$T/devopts.value"
	usbnet_run net-sync
	rm -rf "$G/functions/ncm.usb0"
	: > "$G/functions/ncm.usb0"
	echo on > "$T/devopts.value"
	usbnet_run net-sync
	check "NET-6 a refused function: serial only, still plugged in" \
		eval '[ ! -e "$G/configs/c.1/ncm.usb0" ] && [ "$(cat "$G/idProduct")" = 0x0104 ] && grep -qx ci_hdrc.0 "$G/UDC"'
	check "NET-6 ...and the log says why" grep -q 'network function ncm refused' "$T/kmsg"
	n=$(grep -c refused "$T/kmsg")
	usbnet_run net-sync
	check "NET-6 not tried again until the wish changes" eval '[ "$(grep -c refused "$T/kmsg")" = "$n" ]'
	echo ecm > "$T/usbnet"
	usbnet_run net-sync
	check "NET-6 a different wish is tried" test -e "$G/configs/c.1/ecm.usb0"
	rm -f "$T/usbnet" "$G/functions/ncm.usb0"

	# a sync killed between unbind and bind (the frontend kills "apply" after
	# 5 s) must not leave the serial shell without its port
	rm -f "$T/run/x7-usb-net.failed" "$T/usbnet"
	echo on > "$T/devopts.value"
	usbnet_run net-sync
	echo "" > "$G/UDC"
	usbnet_run net-sync
	check "NET-8 unplugged by a killed sync: the next sync (nothing else to change) plugs it in" \
		eval 'grep -qx ci_hdrc.0 "$G/UDC" && [ -e "$G/configs/c.1/acm.usb0" ]'
	echo off > "$T/devopts.value"
	usbnet_run net-sync
	echo "" > "$G/UDC"
	usbnet_run net-sync
	check "NET-8 ...and with the switch off too" grep -qx ci_hdrc.0 "$G/UDC"
	echo on > "$T/devopts.value"
	usbnet_run net-sync

	# RNDIS is linked first, ACM is unlinked for a moment: a failing ln must not lose ACM
	mkdir -p "$G/os_desc"
	stub ln 'case "$*" in *rndis.usb0*) exit 1 ;; esac
exec "$REAL/ln" "$@"'
	echo rndis > "$T/usbnet"
	usbnet_run net-sync
	check "NET-9 an RNDIS link that fails: the ACM link is still there, and the gadget is plugged in" \
		eval '[ -e "$G/configs/c.1/acm.usb0" ] && [ ! -e "$G/configs/c.1/rndis.usb0" ] && grep -qx ci_hdrc.0 "$G/UDC" &&
		[ "$(cat "$G/idProduct")" = 0x0104 ]'
	rm -f "$T/stub/ln" "$T/usbnet" "$T/run/x7-usb-net.failed"
	usbnet_run net-sync
	check "NET-9 and a later sync gives NCM again" test -e "$G/configs/c.1/ncm.usb0" -a -e "$G/configs/c.1/acm.usb0"

	# several callers at once (the frontend's apply, the waiting shell, the watcher)
	echo off > "$T/devopts.value"
	usbnet_run net-sync
	stub ifconfig '"$REAL/sleep" 1
echo "ifconfig $*" >> "$EV"'
	echo on > "$T/devopts.value"
	n=$(grep -c 'network function ncm on usb0' "$T/kmsg")
	usbnet_run net-sync &
	local c1=$!
	usbnet_run net-sync &
	local c2=$!
	local s1 s2
	wait "$c1"
	s1=$?
	wait "$c2"
	s2=$?
	[ "${X7BOOT_DEBUG:-}" = 1 ] && { echo "s1=$s1 s2=$s2 n=$n"; cat "$T/kmsg" "$T/gadget.out"; }
	check "NET-10 two syncs at once: both succeed, the function was added once" \
		eval '[ $s1 = 0 ] && [ $s2 = 0 ] && [ "$(grep -c "network function ncm on usb0" "$T/kmsg")" = "$((n + 1))" ] &&
		[ -e "$G/configs/c.1/ncm.usb0" ] && grep -qx ci_hdrc.0 "$G/UDC"'
	check "NET-10 the lock is released" test ! -e "$T/run/x7-usb-net.lock"
	# a lock whose owner died (killed mid-sync) is taken over
	local dead
	dead=$(sh -c 'echo $$')
	mkdir "$T/run/x7-usb-net.lock"
	echo "$dead" > "$T/run/x7-usb-net.lock/pid"
	echo off > "$T/devopts.value"
	usbnet_run net-sync
	check "NET-10 a dead owner's lock does not block a sync" \
		eval '[ ! -e "$G/configs/c.1/ncm.usb0" ] && [ ! -e "$T/run/x7-usb-net.lock" ]'
	stub ifconfig 'echo "ifconfig $*" >> "$EV"'
	echo on > "$T/devopts.value"
	usbnet_run net-sync

	# the backstop watcher ends the session and only then follows with the network
	# (it runs in a session of its own: ending the shell's session does not end it)
	check "NET-11 the watcher is started in a session of its own" \
		grep -q 'setsid /bin/sh "\$0" watch \$\$' "$OVL/usr/libexec/x7-usb-shell"
	cat > "$T/stub/x7-usb-gadget" <<EOF
#!/bin/sh
echo "gadget \$* shell_on=\$(cat $T/devopts.value)" >> $T/events
EOF
	chmod +x "$T/stub/x7-usb-gadget"
	perl -pe '
		BEGIN { $T = $ENV{T} }
		s{^OPTS=.*}{OPTS=$T/stub/devopts};
		s{^SEC=.*}{SEC=$T/security};
		s{^CHILDMODE=.*}{CHILDMODE=$T/libexec/x7-childmode};
		s{^POLL=.*}{POLL=1};
		s{/usr/sbin/x7-usb-gadget}{$T/stub/x7-usb-gadget}g;
	' "$OVL/usr/libexec/x7-usb-shell" > "$T/x7-usb-shell-w"
	echo on > "$T/devopts.value"
	setsid /bin/sh -l -c "echo \$\$ > $T/leader.pid; sleep 100; :" < /dev/null > /dev/null 2>&1 &
	for i in 1 2 3 4 5 6 7 8 9 10; do [ -s "$T/leader.pid" ] && break; sleep 0.1; done
	: > "$T/events"
	env -i PATH="$T/stub:$T/real" T="$T" $SHC "$T/x7-usb-shell-w" watch "$(cat "$T/leader.pid")" > /dev/null 2>&1 &
	local w=$!
	sleep 1.5
	check "NET-11 the shell stays on: the watcher leaves it alone" kill -0 "$(cat "$T/leader.pid")"
	echo off > "$T/devopts.value"
	for i in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15; do
		grep -q 'net-sync' "$T/events" && break
		sleep 0.4
	done
	check "NET-11 switched off: the session is ended, then the network is told to follow" \
		eval '! kill -0 "$(cat "$T/leader.pid")" 2> /dev/null && grep -qx "gadget net-sync shell_on=off" "$T/events"'
	kill -9 "$(cat "$T/leader.pid")" "$w" 2> /dev/null
	wait "$w" 2> /dev/null

	# x7-usb-shell apply: the network follows the switch
	cat > "$T/stub/x7-usb-gadget" <<EOF
#!/bin/sh
echo "gadget \$* shell_on=\$(cat $T/devopts.value)" >> $T/events
EOF
	chmod +x "$T/stub/x7-usb-gadget"
	perl -pe '
		BEGIN { $T = $ENV{T} }
		s{^TTY=.*}{TTY=/dev/null};
		s{^OPTS=.*}{OPTS=$T/stub/devopts};
		s{^PIDFILE=.*}{PIDFILE=$T/run/x7-usb-shell.pid};
		s{^SEC=.*}{SEC=$T/security};
		s{^CHILDMODE=.*}{CHILDMODE=$T/libexec/x7-childmode};
		s{^STATE=.*}{STATE=$T/run/x7-usb-shell.state};
		s{/usr/sbin/x7-usb-gadget}{$T/stub/x7-usb-gadget}g;
	' "$OVL/usr/libexec/x7-usb-shell" > "$T/x7-usb-shell"
	: > "$T/events"
	echo off > "$T/devopts.value"
	env -i PATH="$T/stub:$T/real" T="$T" $SHC "$T/x7-usb-shell" apply > /dev/null 2>&1
	check "NET-7 apply with the shell off asks for the network to follow" \
		grep -qx 'gadget net-sync shell_on=off' "$T/events"
	: > "$T/events"
	echo on > "$T/devopts.value"
	env -i PATH="$T/stub:$T/real" T="$T" $SHC "$T/x7-usb-shell" apply > /dev/null 2>&1
	check "NET-7 apply with the shell on does too" grep -qx 'gadget net-sync shell_on=on' "$T/events"
	check "NET-12 every UDC write of net-sync had bmAttributes 0xc0, MaxPower 2 first" \
		eval '[ -s "$T/udc.writes" ] && ! grep -q -v "bmAttributes=0xc0 MaxPower=2$" "$T/udc.writes"'
}

# --- the boot page (x7-bootpage, rcS, x7-say) ---------------------------------
BOOTPAGE=$OVL/usr/libexec/x7-bootpage
TERM_PY=$HERE/bootpage_term.py

# the fake system the expected page (bootpage.expected) was drawn from
bp_env() {
	new_env bootpage
	mkdir -p "$T/sys/block/mmcblk0/device" "$T/sys/class/block/mmcblk0" \
		"$T/sys/class/block/mmcblk0p1" "$T/sys/class/block/mmcblk0p4"
	echo 'panic=0 clk_ignore_unused nzclk=900 consoleblank=0 loglevel=3 vt.global_cursor_default=0' \
		> "$T/proc/cmdline"
	printf 'MemTotal:         120320 kB\nMemFree:          80000 kB\n' > "$T/proc/meminfo"
	printf 'X7_VERSION=1.0\nX7_BOARD=r36sx\n' > "$T/etc/x7game-release"
	echo SD64G > "$T/sys/block/mmcblk0/device/name"
	echo 116277248 > "$T/sys/class/block/mmcblk0/size"	# 59.5 GB
	echo 98304 > "$T/sys/class/block/mmcblk0p1/size"	# 50 MB
	echo 114257813 > "$T/sys/class/block/mmcblk0p4/size"	# 58.5 GB
	printf '/dev/root / squashfs ro 0 0\n/dev/mmcblk0p1 /boot vfat rw 0 0\n/dev/mmcblk0p4 /share exfat rw 0 0\n' \
		> "$T/proc/mounts"
	echo 0 > "$T/sys/class/power_supply/charger/online"
	echo 150 > "$T/run/x7-boot-battery"
	TTY=$T/tty1
	rm -f "$TTY"
}

# the page's three steps, as rcS calls them, with this shell
bp_drive() {	# bp_drive [tty]
	cat > "$T/drive.sh" <<EOF
. "$BOOTPAGE"
bp_start
bp_after S01x7power
bp_after S05x7data
bp_end
EOF
	env -i PATH="$T/stub:$T/real" BP_ROOT="$T" BP_TTY="${1:-$TTY}" \
		$SHC "$T/drive.sh" > "$T/out" 2>&1
	lrc=$?
}
bp_text() { python3 "$TERM_PY" "$TTY" --text; }
bp_row() { bp_text | sed -n "$(($1 + 1))p"; }	# bp_row ROW: that row's text

# rcS with its paths under $T: start scripts that only say they ran, the
# page with this shell, tty1 a file. (late.sh has the order and the second
# half, rcL.)
bp_rcs() {
	local s
	mkdir -p "$T/rcsinit"
	for s in S00x7boot S01x7power S05x7data S99x7done; do
		printf '#!/bin/sh\necho "%s ran"; echo %s >> %s/ran\n' "${s%%x7*}" "${s%%x7*}" "$T" > "$T/rcsinit/$s"
	done
	# (the real one looks at the option; this one leaves its mark)
	printf 'test ! -e %s/console || echo on > %s/run/x7-boot-console.on\n' "$T" "$T" >> "$T/rcsinit/S00x7boot"
	chmod +x "$T"/rcsinit/S*
	export T EV SH="$SHC"
	for s in "$OVL/etc/init.d/rcS" "$OVL/usr/libexec/x7-initrun"; do
		prep "$s" "$T/${s##*/}"
		perl -pi -e '
			s{(?<![\w./-])/etc/init\.d(?![\w.-])}{$ENV{T}/rcsinit}g;
			s{(?<![\w./-])/usr/libexec/x7-initrun}{$ENV{T}/x7-initrun}g;
			s{(?<![\w./-])/dev/tty1}{$ENV{TTY}}g;
		' "$T/${s##*/}"
	done
	grep -q "$T/rcsinit" "$T/rcS" && grep -q "$BOOTPAGE" "$T/rcS" &&
		grep -q "$T/x7-initrun" "$T/rcS" && grep -q "$T/rcsinit" "$T/x7-initrun"
}
bp_run_rcs() {
	rm -f "$T/ran" "$T/run/x7-boot-console.on"
	env -i PATH="$T/stub:$T/real" BP_ROOT="$T" BP_TTY="$TTY" \
		INITRUN_TTY="$TTY" $SHC "$T/rcS" > "$T/out" 2>&1
	lrc=$?
}

t_bootpage() {
	export BOOTPAGE TTY
	# the exact bytes for the fake system: palette, clear, logo, lines,
	# "Starting X7 Game..." and the cursor
	bp_env
	bp_drive
	check "boot page: the exact byte stream" cmp -s "$TTY" "$HERE/bootpage.expected"
	[ "$lrc" = 0 ] && ! [ -s "$T/out" ] || { cat "$T/out"; bad "boot page: quiet, exit 0"; }
	if command -v python3 > /dev/null; then
		check "boot page: within 80x30, no scroll, palette 0 and 7 untouched" \
			python3 "$TERM_PY" "$TTY" --check
		check "boot page: the lines where the handoff puts them" \
			test "$(bp_row 16)" = " X7 Game 1.0  (C) 2026, GPL-3.0" -a \
			"$(bp_row 26)" = "  X7DATA: exFAT  58.5GB" -a \
			"$(bp_row 27)" = " Battery: 47% (on battery)" -a \
			"$(bp_row 29)" = " Starting X7 Game..."
		# row 8: the handheld's fourth step (4) with Y (a) and A (9), the
		# "X7" white (f); row 27: the label grey (8), the value white
		check "boot page: the colours" test \
			"$(python3 "$TERM_PY" "$TTY" --colours | sed -n '9p;28p')" = \
			"$(printf '.4..44.44.4.4.4.a...9..4......f...ff...f...........f...f\n.88888888.fff.fff.ffffffff')"
	fi

	# the percentage is worked out in the page (a program would cost 20 ms):
	# at every level it is what x7-hwmon says. (The page's line for a few.)
	cat > "$T/drive.sh" <<EOF
. "$BOOTPAGE"
bp_kv() { echo "\$n \$3"; }
n=1
while test \$n -le 300; do
	echo \$n > "$T/run/x7-boot-battery"
	bp_battery
	n=\$((n + 1))
done
EOF
	env -i PATH="$T/stub:$T/real" BP_ROOT="$T" $SHC "$T/drive.sh" > "$T/pct.page" 2>&1
	for l in $(seq 300); do echo "$l $("$WORK/x7-hwmon" --battery-percent "$l")% (on battery)"; done > "$T/pct.hwmon"
	check "boot page: the battery percentage is x7-hwmon's at every level" \
		eval '[ "$(wc -l < "$T/pct.page")" = 300 ] && cmp -s "$T/pct.page" "$T/pct.hwmon"'
	fails=
	for l in 1 128 129 150 175 255; do
		echo "$l" > "$T/run/x7-boot-battery"
		bp_drive
		[ "$(bp_row 27)" = " Battery: $("$WORK/x7-hwmon" --battery-percent "$l")% (on battery)" ] || fails="$fails $l"
	done
	check "boot page: ...in its line${fails:+ (not at$fails)}" test -z "$fails"

	# no level: no battery line; on the charger: one reading, "(charging)"
	rm -f "$T/run/x7-boot-battery"
	bp_drive
	check "boot page: no battery level, no battery line" test -z "$(bp_row 27)"
	echo 1 > "$T/sys/class/power_supply/charger/online"
	echo 'battery=160 charger=1' > "$T/sys/bus/platform/devices/x.power/stock_levels"
	bp_drive
	check "boot page: on the charger, one reading: (charging)" \
		test "$(bp_row 27)" = " Battery: 68% (charging)"
	echo 'garbage' > "$T/sys/bus/platform/devices/x.power/stock_levels"
	bp_drive
	check "boot page: on the charger, no reading: no line" test -z "$(bp_row 27)"
	echo 0 > "$T/sys/class/power_supply/charger/online"

	# a long or strange card name: cut to 24, or "?"; no clock: no speed
	echo 'An Extremely Long Card Name From Somewhere' > "$T/sys/block/mmcblk0/device/name"
	printf 'quiet\n' > "$T/proc/cmdline"
	bp_drive
	check "boot page: a long card name cut, still within 80 columns" \
		test "$(bp_row 24)" = " Card TF1: An Extremely Long Card N  59.5GB"
	check "boot page: no nzclk=: no clock, no speed line" \
		test "$(bp_row 19)" = " CPU: MIPS 74Kc" -a -z "$(bp_row 20)"
	printf 'SD\001x\n' > "$T/sys/block/mmcblk0/device/name"
	bp_drive
	check "boot page: a control character in the card name: ?" \
		test "$(bp_row 24)" = " Card TF1: ?  59.5GB"
	if command -v python3 > /dev/null; then
		check "boot page: those still within 80x30" python3 "$TERM_PY" "$TTY" --check
	fi

	# tty1 can't be written (none, a folder): no page, nothing on stderr
	bp_env
	bp_drive "$T/no/such/tty"
	check "boot page: no tty1: exit 0, quiet" test "$lrc" = 0 -a ! -s "$T/out"
	mkdir -p "$T/ttydir"
	bp_drive "$T/ttydir"
	check "boot page: tty1 a folder: exit 0, quiet" test "$lrc" = 0 -a ! -s "$T/out"

	# rcS: with boot_console off the page and none of the scripts' text;
	# with it on, the text as before and no page; an unwritable tty1 stops
	# nothing
	bp_env
	if bp_rcs; then
		bp_run_rcs
		check "rcS: boot_console off: the page, every script of the first half ran" \
			test "$lrc" = 0 -a "$(tr '\n' ' ' < "$T/ran")" = "S00 S01 S05 "
		check "rcS: boot_console off: the page is the screen (no script text)" \
			cmp -s "$TTY" "$HERE/bootpage.expected"
		grep -q "S05 ran" "$T/run/x7-boot-console.log" &&
			ok "rcS: the scripts' text still in the boot log" || bad "rcS: boot log"
		: > "$T/console"
		rm -f "$TTY"
		bp_run_rcs
		check "rcS: boot_console on: no page, the scripts' text as before" \
			test "$lrc" = 0 -a "$(cat "$TTY")" = "$(printf 'S01 ran\nS05 ran')"
		rm -f "$T/console" "$TTY"
		mkdir -p "$TTY"
		bp_run_rcs
		check "rcS: tty1 unwritable: every script still ran, exit 0" \
			test "$lrc" = 0 -a "$(tr '\n' ' ' < "$T/ran")" = "S00 S01 S05 "
		rmdir "$TTY"
		# no page library at all (an old image): the start goes on
		sed -i "s|$BOOTPAGE|$T/none|" "$T/rcS"
		bp_run_rcs
		check "rcS: without x7-bootpage: every script ran" \
			test "$lrc" = 0 -a "$(tr '\n' ' ' < "$T/ran")" = "S00 S01 S05 "
	else
		bad "rcS: could not move its paths for the test"
	fi

	# x7-say: the page gives way (clear screen, plain colours, the message
	# from the top), and draws nothing more
	bp_env
	perl -pe 's{/dev/tty1}{\x01Y}g; s{(?<![\w./-])/run/}{$ENV{T}/run/}g; s{\x01Y}{$ENV{TTY}}g' \
		"$OVL/usr/libexec/x7-say" > "$T/x7-say"
	cat > "$T/drive.sh" <<EOF
. "$BOOTPAGE"
bp_start
$SHC "$T/x7-say" "X7 Game: first start: creating the data partition X7DATA..."
bp_after S01x7power
bp_after S05x7data
bp_end
EOF
	env -i PATH="$T/stub:$T/real" BP_ROOT="$T" BP_TTY="$TTY" \
		$SHC "$T/drive.sh" > "$T/out" 2>&1
	if command -v python3 > /dev/null; then
		check "x7-say: the page gives way, the message alone on a clear screen" \
			test "$(bp_text | grep -c .)" = 1 -a \
			"$(bp_row 0)" = "X7 Game: first start: creating the data partition X7DATA..."
	fi
	check "x7-say: the console's palette back, the page's flag empty" \
		test ! -s "$T/run/x7-bootpage" -a "$(grep -c "$(printf '\033]R')" "$TTY")" = 1
}

t_mountopts() {	# MNT-1: /boot mounts so only root reads it (the PIN hash)
	new_env mnt
	: > "$T/mounted"
	run "$T/initd/S00x7boot" start
	check "MNT-1 /boot is mounted fmask=0177,dmask=0077: only root reads the security file" \
		has "mount -t vfat -o rw,noatime,flush,utf8,fmask=0177,dmask=0077 $T/dev/mmcblk0p1 $T/boot"
	check "MNT-1 ...and no world-readable mount is left" eval '! has umask=022'
	# the start goes on as before (the settings are read, the card works)
	check "MNT-1 ...the start still succeeds" [ "$lrc" = 0 ]
}

t_ra_app() {	# RA: a RetroArch restart comes back to the same console
	new_env raapp
	local L=$T/x7-launch
	mkdir -p "$T/bin" "$T/share/system/logs" "$T/usrshare/x7game" \
		"$T/usrlib/libretro" "$T/share/roms/snes"
	cp "$OVL/usr/share/x7game/retroarch.cfg" \
		"$OVL/usr/share/x7game/retroarch-fixed.cfg" \
		"$OVL/usr/share/x7game/retroarch-core-options.cfg" \
		"$OVL/usr/share/x7game/retroarch-defaults.version" \
		"$T/usrshare/x7game/"
	cp "$OVL/usr/bin/x7-launch" "$L"
	cp "$OVL"/usr/libexec/x7-launch-*.sh "$T/libexec/"
	T=$T perl -pi -e '
		BEGIN { $T = "\x01T" }	# (a marker, as in prep)
		s{/usr/share/}{\@USRSHARE\@}g;
		s{(?<![\w./-])/share}{$T/share}g;
		s{\@USRSHARE\@}{$T/usrshare/}g;
		s{(?<![\w./-])/run/}{$T/run/}g;
		s{(?<![\w./-])/usr/lib/libretro/}{$T/usrlib/libretro/}g;
		s{(?<![\w./-])/usr/bin/retroarch}{$T/bin/retroarch}g;
		s{/usr/libexec/x7-launch-}{$T/libexec/x7-launch-}g;
		s{^UA_BOOT=.*}{UA_BOOT=$T/boot/x7game};
		s{^SANDBOX=.*}{SANDBOX=$T/bin/sandbox};
		s{^CHILDMODE=.*}{CHILDMODE=$T/libexec/x7-childmode};
		s{/usr/libexec/x7-apppid\.sh}{$T/libexec/x7-apppid.sh}g;
		s{\x01T}{$ENV{T}}g;
	' "$L" "$T"/libexec/x7-launch-*.sh
	printf '#!/bin/sh\nexit 0\n' > "$T/bin/mountpoint"
	printf '#!/bin/sh\nexit 1\n' > "$T/bin/pidof"
	chmod +x "$T/bin/mountpoint" "$T/bin/pidof"
	: > "$T/usrlib/libretro/snes9x2005_libretro.so"
	: > "$T/share/roms/snes/mario.smc"
	# the user's config as RetroArch itself saved it: the shipped defaults
	# (which carry the input lines cfg_ok needs) with keys at odds with the
	# fixed and profile configs in front. defaults.version matches the
	# shipped one, so ra_user_config keeps this copy. Inside one file
	# RetroArch keeps a key's FIRST line, while an appended file wins over
	# the main config: the mirror must still read with the appended values
	# (see ra_restart_config in x7-launch-retroarch.sh)
	mkdir -p "$T/share/system/retroarch"
	cp "$T/usrshare/x7game/retroarch-defaults.version" \
		"$T/share/system/retroarch/defaults.version"
	{
		echo 'stdin_cmd_enable = "false"'
		echo 'menu_show_restart_retroarch = "true"'
		echo 'savefile_directory = "/elsewhere"'
		cat "$OVL/usr/share/x7game/retroarch.cfg"
	} > "$T/share/system/retroarch/retroarch.cfg"
	ra_first() {	# ra_first <key> <file>: a key's first line in the file
		grep -m1 "^$1 = " "$2" 2>/dev/null
	}
	# RetroArch as this console runs it: the first start has the launcher's
	# arguments; "Restart RetroArch" execs it again with none (RetroArch
	# does exactly that, keeping its pid), and what that instance finds is
	# written down
	cat > "$T/bin/retroarch" <<EOF
#!/bin/sh
if [ \$# -gt 0 ]; then
	printf '%s\n' "\$@" > "$T/ra.args"
	echo \$\$ > "$T/ra.pid1"
	exec "\$0"
fi
echo \$\$ > "$T/ra.pid2"
{
	printf 'xdg=%s\n' "\${XDG_CONFIG_HOME:-none}"
	ra_cfg="\${XDG_CONFIG_HOME:-/none}/retroarch/retroarch.cfg"
	if [ -f "\$ra_cfg" ]; then
		echo cfg=yes
		grep -E '^(stdin_cmd_enable|menu_show_restart_retroarch|input_menu_toggle_btn|savefile_directory) ' "\$ra_cfg"
		cat "\$ra_cfg" > "$T/ra.mirror"
	fi
} > "$T/ra.after"
exit 0
EOF
	chmod +x "$T/bin/retroarch"
	ra_app() {	# ra_app [ENV=...]: the Apps tab's RetroArch
		rm -f "$T/ra.args" "$T/ra.after" "$T/ra.mirror" \
			"$T/ra.pid1" "$T/ra.pid2"
		env -i PATH="$T/bin:$T/stub:$T/real" HOME="$T" "$@" \
			$SHC "$L" --app retroarch > "$T/out" 2>&1
	}
	ra_game() {	# ra_game [ENV=...]: a game, through the same config
		rm -f "$T/ra.args" "$T/ra.after" "$T/ra.mirror" \
			"$T/ra.pid1" "$T/ra.pid2"
		env -i PATH="$T/bin:$T/stub:$T/real" HOME="$T" "$@" \
			$SHC "$L" snes9x2005 "$T/share/roms/snes/mario.smc" \
			> "$T/out" 2>&1
	}
	ra_app
	check "RA the app starts RetroArch with --menu and X7's config" \
		eval 'grep -qx -- --menu "$T/ra.args" &&
		      grep -qx -- --config "$T/ra.args" &&
		      grep -qx -- --appendconfig "$T/ra.args"'
	check "RA a restart finds the default config file (under /run)" \
		eval 'grep -qx xdg=$T/run/x7-retroarch "$T/ra.after" &&
		      grep -qx cfg=yes "$T/ra.after"'
	check "RA a restart is the same process (exec, no new pid)" \
		eval '[ -n "$(cat "$T/ra.pid1" 2>/dev/null)" ] &&
		      cmp -s "$T/ra.pid1" "$T/ra.pid2"'
	# the mirror read as RetroArch reads one file (first line of a key
	# wins): the appended configs' values, over the seeded main config's
	check "RA ...with the command channel on and no Restart RetroArch entry" \
		eval '[ "$(ra_first stdin_cmd_enable "$T/ra.mirror")" = "stdin_cmd_enable = \"true\"" ] &&
		      [ "$(ra_first menu_show_restart_retroarch "$T/ra.mirror")" = "menu_show_restart_retroarch = \"false\"" ] &&
		      [ "$(ra_first savefile_directory "$T/ra.mirror")" = "savefile_directory = \"/share/saves\"" ]'
	# the mirror holds the user's whole config, secrets included: root's
	# alone (umask 0000 as the worst case a start can have)
	(umask 000; ra_app)
	check "RA the restart mirror is readable by its owner only (0600)" \
		eval '[ "$(stat -c %a "$T/run/x7-retroarch/retroarch/retroarch.cfg")" = 600 ]'
	ra_app
	check "RA the Restart RetroArch entry is hidden in the fixed config" \
		grep -qx 'menu_show_restart_retroarch = "false"' \
		"$OVL/usr/share/x7game/retroarch-fixed.cfg"
	ra_game X7_SAVE_PROFILE=child
	check "RA a child game's restart comes back locked, with the child's saves" \
		eval '[ "$(ra_first input_menu_toggle_btn "$T/ra.mirror")" = "input_menu_toggle_btn = \"nul\"" ] &&
		      [ "$(ra_first config_save_on_exit "$T/ra.mirror")" = "config_save_on_exit = \"false\"" ] &&
		      [ "$(ra_first menu_show_restart_retroarch "$T/ra.mirror")" = "menu_show_restart_retroarch = \"false\"" ] &&
		      [ "$(ra_first savefile_directory "$T/ra.mirror")" = "savefile_directory = \"$T/share/saves-child\"" ]'
	check "RA a child's restart has kiosk mode on (Settings cannot bring Load Content back)" \
		eval '[ "$(ra_first kiosk_mode_enable "$T/ra.mirror")" = "kiosk_mode_enable = \"true\"" ]'
	ra_game
	check "RA an adult's game: no kiosk mode, the restart as before" \
		eval '! grep -q "kiosk_mode_enable" "$T/ra.mirror" &&
		      [ "$(ra_first menu_show_restart_retroarch "$T/ra.mirror")" = "menu_show_restart_retroarch = \"false\"" ]'
	ra_app
	check "RA the adult's RetroArch app: no kiosk mode either" \
		eval '! grep -q "kiosk_mode_enable" "$T/ra.mirror"'
}

t_ports() {	# x7-launch --port: what reaches x7-sandbox, and the refusals
	new_env ports
	local L=$T/x7-launch PT=$T/share/roms/ports MKELF=$ROOT/tests/sandbox/mkelf.py
	mkdir -p "$T/bin" "$T/share/system/logs" "$T/boot/x7game" "$PT/lr/data" "$PT/nat/bin" \
		"$PT/miss"
	cp "$OVL/usr/share/x7game/retroarch.cfg" "$OVL/usr/share/x7game/retroarch-fixed.cfg" \
		"$OVL/usr/share/x7game/retroarch-defaults.version" \
		"$T/usrshare/x7game/"
	# the user's RetroArch config with the secrets it can hold, kept as it
	# is (the defaults' version matches), and an older start's mirror in
	# the port's save folder, which must go
	mkdir -p "$T/share/system/retroarch" "$T/share/saves/ports/lr/.config/retroarch"
	cp "$T/usrshare/x7game/retroarch-defaults.version" \
		"$T/share/system/retroarch/defaults.version"
	{
		echo 'cheevos_password = "hunter2"'
		echo 'netplay_password = "np-secret"'
		cat "$OVL/usr/share/x7game/retroarch.cfg"
	} > "$T/share/system/retroarch/retroarch.cfg"
	echo 'cheevos_password = "hunter2"' \
		> "$T/share/saves/ports/lr/.config/retroarch/retroarch.cfg"
	cp "$OVL/usr/bin/x7-launch" "$L"
	cp "$OVL"/usr/libexec/x7-launch-*.sh "$T/libexec/"
	T=$T WORK=$WORK perl -pi -e '
		BEGIN { $T = "\x01T"; $W = $ENV{WORK} }	# (a marker, as in prep)
		s{/usr/share/}{\@USRSHARE\@}g;
		s{(?<![\w./-])/share}{$T/share}g;
		s{\@USRSHARE\@}{$T/usrshare/}g;
		s{(?<![\w./-])/run/}{$T/run/}g;
		s{/usr/libexec/x7-launch-}{$T/libexec/x7-launch-}g;
		s{^UA_BOOT=.*}{UA_BOOT=$T/boot/x7game};
		s{^SANDBOX=.*}{SANDBOX=$T/bin/sandbox};
		s{^CHILDMODE=.*}{CHILDMODE=$T/libexec/x7-childmode};
		s{/usr/libexec/x7-apppid\.sh}{$T/libexec/x7-apppid.sh}g;
		s{^PORTCFG=.*}{PORTCFG=$W/x7-portcfg};
		s{\x01T}{$ENV{T}}g;
	' "$L" "$T"/libexec/x7-launch-*.sh
	printf '#!/bin/sh\nfor a in "$@"; do printf "%%s\\n" "$a"; done > %s/args\n' "$T" > "$T/bin/sandbox"
	printf '#!/bin/sh\nexit 0\n' > "$T/bin/mountpoint"
	printf '#!/bin/sh\nexit 1\n' > "$T/bin/pidof"
	chmod +x "$T/bin/sandbox" "$T/bin/mountpoint" "$T/bin/pidof"
	python3 "$MKELF" "$PT/lr/core.so" lib
	: > "$PT/lr/data/game.dat"
	echo '{"id": "lr", "name": "L", "launch": {"type": "libretro", "binary": "core.so", "content": "data/game.dat"}}' \
		> "$PT/lr/config.json"
	python3 "$MKELF" "$PT/nat/bin/nat" exec
	echo '{"id": "nat", "name": "N", "launch": {"type": "native", "binary": "bin/nat", "args": ["-x", "a b"]}}' \
		> "$PT/nat/config.json"
	python3 "$MKELF" "$PT/miss/prog" exec
	echo '{"id": "miss", "name": "M", "launch": {"type": "native", "binary": "prog"}, "required_file_sets": [["game.pak"]]}' \
		> "$PT/miss/config.json"
	plaunch() {	# plaunch <id> [env]: sets prc
		local id=$1
		shift
		rm -f "$T/args"
		timeout 20 env -i PATH="$T/bin:$T/stub:$T/real" "$@" $SHC "$L" --port "$id" > "$T/out" 2>&1
		prc=$?
	}
	plaunch lr
	check "PORTS a libretro port goes to the box with RetroArch's config" \
		eval '[ "$prc" = 0 ] && [ "$(tr "\n" " " < "$T/args")" = "--port libretro --ra-config user -- lr core.so data/game.dat " ] &&
		grep -qx "savestate_directory = \"$T/share/saves/ports/lr\"" "$T/run/x7-port.cfg"'
	check "PORTS ...and /run/x7-emu.port names it" \
		eval '[ "$(cat "$T/run/x7-emu.port")" = "$(printf "id=lr\ntype=libretro")" ]'
	# a restart in the port's RetroArch execs it with no arguments: x7-sandbox
	# builds its default config in the box's own /run from the filtered
	# user config. x7-launch writes NO copy of the user's config into the
	# port's save folder (the port's code reads that, it stays on the card,
	# and the whole file holds the RetroAchievements/netplay secrets), and
	# an older start's copy there is removed
	check "PORTS ...no restart mirror in its save folder (an old one is removed)" \
		eval '! [ -e "$T/share/saves/ports/lr/.config/retroarch/retroarch.cfg" ]'
	check "PORTS ...and no secret of the user's config in the port's files or its save folder" \
		eval '! grep -rqE "hunter2|np-secret" "$T/share/saves/ports" "$T/run/x7-port.cfg"'
	check "PORTS ...the port config x7-launch hands over is only its own lines" \
		eval 'grep -qx "menu_show_restart_retroarch = \"false\"" "$T/run/x7-port.cfg" &&
		      grep -qx "savefile_directory = \"$T/share/saves/ports/lr\"" "$T/run/x7-port.cfg"'
	check "PORTS ...the child mode lock lines are not in an adult's port config" \
		eval '! grep -q "kiosk_mode_enable" "$T/run/x7-port.cfg"'
	plaunch nat
	check "PORTS a native port: its program and arguments" \
		eval '[ "$prc" = 0 ] && [ "$(tr "\n" "|" < "$T/args")" = "--port|native|--|nat|bin/nat|-x|a b|" ]'
	plaunch ../lr
	check "PORTS a bad id: exit 7, nothing started" eval '[ "$prc" = 7 ] && ! [ -f "$T/args" ]'
	# a TreeFrogUI launcher script no config.json names: a port of type script
	printf '#!/bin/sh\nexit 0\n' > "$PT/Pico 8.sh"
	printf 'pico-8.sh env=FOO=bar\npico-8.sh args=-x\npico-8.sh private=data\npico-8.sh cwd=bin\n' \
		> "$T/usrshare/x7game/ports.txt"
	plaunch pico-8.sh
	check "PORTS a launcher script: --port script -- <id> <file name>, the table ignored" \
		eval '[ "$prc" = 0 ] && [ "$(tr "\n" "|" < "$T/args")" = "--port|script|--|pico-8.sh|Pico 8.sh|" ]'
	check "PORTS ...the menu's file says type=native (an app's menu)" \
		eval '[ "$(cat "$T/run/x7-emu.port")" = "$(printf "id=pico-8.sh\ntype=native")" ]'
	check "PORTS ...the log names it a script, and no table line for it" \
		eval 'grep -q "port pico-8.sh: script, Pico 8.sh" "$T/share/system/logs/last-game.log" &&
		      ! grep -q "X7 Game.s settings" "$T/share/system/logs/last-game.log"'
	rm -f "$T/usrshare/x7game/ports.txt"
	plaunch Pico-8.sh
	check "PORTS a script id in upper case: exit 7, nothing started" eval '[ "$prc" = 7 ] && ! [ -f "$T/args" ]'
	plaunch nothere.sh
	check "PORTS a script that is not there: exit 7, nothing started" eval '[ "$prc" = 7 ] && ! [ -f "$T/args" ]'
	printf 'a\n' > "$PT/Other.sh"
	printf '{"id": "own", "name": "O", "launcher": "Other.sh", "launch": {"type": "native", "binary": "prog"}}' \
		> "$PT/miss/config.json"
	plaunch other.sh
	check "PORTS a script a config.json launches is no port: exit 7" eval '[ "$prc" = 7 ] && ! [ -f "$T/args" ]'
	echo '{"id": "miss", "name": "M", "launch": {"type": "native", "binary": "prog"}, "required_file_sets": [["game.pak"]]}' \
		> "$PT/miss/config.json"
	rm -f "$PT/Other.sh"
	printf 'child=1\nblock_game=ports/pico-8.sh\n' > "$T/boot/x7game/security"
	plaunch pico-8.sh
	check "PORTS child mode, the script blocked: exit 6" eval '[ "$prc" = 6 ] && ! [ -f "$T/args" ]'
	printf 'child=1\n' > "$T/boot/x7game/security"
	plaunch pico-8.sh
	check "PORTS child mode, the script not blocked: it starts" \
		eval '[ "$prc" = 0 ] && [ "$(tr "\n" "|" < "$T/args")" = "--port|script|--|pico-8.sh|Pico 8.sh|" ]'
	check "PORTS ...with a save profile: it is passed to the box" \
		eval 'rm -f "$T/args"; timeout 20 env -i PATH="$T/bin:$T/stub:$T/real" X7_SAVE_PROFILE=kid $SHC "$L" --port pico-8.sh > "$T/out" 2>&1;
		      [ "$(tr "\n" "|" < "$T/args")" = "--port|script|--saves-profile|kid|--|pico-8.sh|Pico 8.sh|" ]'
	rm -f "$T/boot/x7game/security"
	mkdir -p "$PT/x86"
	python3 "$MKELF" "$PT/x86/prog" x86
	echo '{"id": "x86", "name": "X", "launch": {"type": "native", "binary": "prog"}}' \
		> "$PT/x86/config.json"
	plaunch x86
	check "PORTS a program for another machine (x7-portcfg 3): exit 7, said so" \
		eval '[ "$prc" = 7 ] && ! [ -f "$T/args" ] && grep -q "not a port for this console" "$T/share/system/logs/last-game.log"'
	plaunch miss
	check "PORTS missing game files: exit 8, the file named in the log" \
		eval '[ "$prc" = 8 ] && ! [ -f "$T/args" ] && grep -q "game files missing: game.pak" "$T/share/system/logs/last-game.log"'
	printf 'child=1\nblock_game=ports/nat\n' > "$T/boot/x7game/security"
	plaunch nat
	check "PORTS child mode, the port blocked: exit 6" eval '[ "$prc" = 6 ] && ! [ -f "$T/args" ]'
	plaunch lr
	check "PORTS child mode, another port: starts with the menu shut" \
		eval '[ "$prc" = 0 ] && grep -qx "input_menu_toggle_btn = \"nul\"" "$T/run/x7-port.cfg"'
	check "PORTS child mode: kiosk mode too (a restarted instance's Settings cannot undo the lock)" \
		grep -qx 'kiosk_mode_enable = "true"' "$T/run/x7-port.cfg"
	check "PORTS the data folders include roms/ports" \
		grep -qx 'roms/ports' "$OVL/usr/share/x7game/data-folders.txt"
}

# --- the board files (review A Low 4) -------------------------------------------
# x7-update writes the support files (dtb.bin, Bubbles.scr, avp.uImage) before
# it switches the kernel, so power lost in between runs the OLD kernel with the
# NEW board files. That is safe: no kernel of X7 Game reads them (each has its
# own description appended), and the numbers in them never change without a
# test on consoles, which is why SHA256SUMS pins them. These checks fail when
# the sources or the sums change without that test, or when a package carries
# anything other than the two board files given to it. The AVP stand-in has no
# committed file to compare with: mkx7boot.py assembles it from a fixed source
# and asserts the exact five instructions (and its uImage header has time 0),
# so every build makes the same bytes.
t_boardfiles() {
	local PI=$ROOT/br2-external/board/r36sx/post-image.sh
	local d=$WORK/boardfiles-dtc P f variant src s e snippet
	sums_names() {	# sums_names <SHA256SUMS>: exactly the two names, sha256sum's format
		[ "$(wc -l < "$1")" = 2 ] || return 1
		[ "$(awk '{print $2}' "$1" | sort | tr '\n' ' ')" = "Bubbles.scr dtb.bin " ] || return 1
		! grep -qvE '^[0-9a-f]{64}  (Bubbles\.scr|dtb\.bin)$' "$1"
	}
	check "LOW4 SHA256SUMS names exactly Bubbles.scr and dtb.bin" \
		sums_names "$BOARD_FILES/SHA256SUMS"
	check "LOW4 post-image.sh checks SHA256SUMS in board-files" \
		grep -qF 'sha256sum -c "$BOARD/board-files/SHA256SUMS"' "$PI"
	if ! command -v dtc > /dev/null; then
		echo "note: no dtc: the board-file build checks are skipped"
	else
		rm -rf "$d"
		mkdir -p "$d"
		for f in Bubbles.scr dtb.bin; do
			dtc -q -I dts -O dtb -o "$d/$f" "$BOARD_FILES/${f%.*}.dts"
		done
		check "LOW4 both files built from the dts sources match SHA256SUMS" \
			sh -c 'cd "$1" && sha256sum -c "$2" > /dev/null' sh "$d" "$BOARD_FILES/SHA256SUMS"
		# The lines right after VERSION.txt build the two files and verify
		# them; run just that piece with a fake HOST_DIR and OUT.
		local p=$WORK/boardfiles-post
		rm -rf "$p"
		mkdir -p "$p/host/bin" "$p/out/boot-files"
		ln -s "$(command -v dtc)" "$p/host/bin/dtc"
		s=$(grep -n 'OUT/boot-files/VERSION.txt' "$PI" | head -n 1 | cut -d: -f1)
		e=$(grep -n '^# make_card ' "$PI" | head -n 1 | cut -d: -f1)
		if [ -n "$s" ] && [ -n "$e" ] && [ "$e" -gt "$s" ]; then
			sed -n "$((s + 1)),$((e - 1))p" "$PI" > "$p/snippet"
			snippet=$(cat "$p/snippet")
			check "LOW4 post-image.sh builds both files from board-files and checks SHA256SUMS" \
				env HOST_DIR="$p/host" BOARD="$ROOT/br2-external/board/r36sx" OUT="$p/out" \
				bash -euo pipefail -c "$snippet > /dev/null"
		else
			bad "LOW4 post-image.sh board-file build lines are found"
		fi
	fi
	# A package built the way post-image.sh builds one: each variant gets two
	# distinct board files and must carry exactly those.
	rm -rf "$d"
	mkdir -p "$d/first" "$d/second"
	{ printf '\047\005\031\126'; echo kernel; } > "$d/ka"
	{ printf '\047\005\031\126'; echo other; } > "$d/kb"
	echo avp > "$d/avp"
	echo logo > "$d/logo"
	echo readme > "$d/readme"
	echo ver > "$d/ver"
	{ printf 'hsqs'; head -c 1000 /dev/zero; } > "$d/root"
	echo 'bubbles first' > "$d/first/Bubbles.scr"
	echo 'dtb first' > "$d/first/dtb.bin"
	echo 'bubbles second' > "$d/second/Bubbles.scr"
	echo 'dtb second' > "$d/second/dtb.bin"
	for variant in plain v27protected; do
		case $variant in
		plain) src=$d/first ;;
		v27protected) src=$d/second ;;
		esac
		P=$WORK/board-$variant.x7update
		python3 "$MKUPDATE" --out "$P" --kernel-a "$d/ka" --kernel-b "$d/kb" --avp "$d/avp" \
			--board-files "$src" --logo "$d/logo" --readme "$d/readme" --version-txt "$d/ver" \
			--root "$d/root" --version 0 --commit test --variant "$variant" --layout 2 > /dev/null
		for f in Bubbles.scr dtb.bin; do
			tar -xOf "$P" "x7update/boot/$f" > "$d/got.$f"
			check "LOW4 the $variant package's boot/$f is the given board file" \
				cmp -s "$d/got.$f" "$src/$f"
		done
		check "LOW4 the $variant package holds just those two board files" \
			[ "$(tar -tf "$P" | grep -cE 'Bubbles\.scr|dtb\.bin')" = 2 ]
	done
	rm -rf "$d"
}

t_skip_higher() {	# G2 F1: a higher-version file with an older time is not skipped
	new_env skiphigher
	local H=$WORK/u-g2-3.0.x7update
	mkpkg "$H" 3.0 ccccccc
	# A (v2.0, the running version) copied last: newest time. B (v3.0) built
	# earlier and copied earlier, so its file time is older.
	printf 'X7_VERSION=2.0\nX7_COMMIT=bbbbbbb\n' > "$T/etc/x7game-release"
	cp "$PKG" "$T/share/a.x7update"
	cp "$H" "$T/share/b.x7update"
	touch -d '2026-01-02 03:04:09' "$T/share/a.x7update"
	touch -d '2026-01-02 03:04:05' "$T/share/b.x7update"
	: > "$EV"
	run "$T/sbin/x7-update" --boot
	check "G2F1 the already-installed file is renamed .installed" \
		[ -f "$T/share/a.x7update.installed" ]
	check "G2F1 the higher-version file with an older time is kept, not skipped" \
		eval '[ -f "$T/share/b.x7update" ] && [ ! -e "$T/share/b.x7update.skipped" ]'
	# next start: with only b waiting, it is installed
	restart_into B
	rm -f "$T/run/x7-update.pending"
	: > "$EV"
	run "$T/sbin/x7-update" --boot
	check "G2F1 ...and the next start installs the higher version" \
		eval 'has "^dd " && [ -f "$T/share/b.x7update.installed" ]'
}

t_bootlevel() {	# V8: battery_boot_level must be a valid number in range
	new_env bootlevel
	echo 0 > "$T/sys/class/power_supply/charger/online"
	printf '#!/bin/sh\ncat %s/batt.level\n' "$T" > "$T/libexec/x7-battery"
	chmod +x "$T/libexec/x7-battery"
	batt() {	# batt <level>: the one reading and the average
		echo "$1" > "$T/batt.level"
		echo "battery=$1 charger=0" > "$T/sys/bus/platform/devices/x.power/stock_levels"
	}
	# a non-number falls back to 132, so a low battery is still refused
	echo battery_boot_level=abc > "$T/run/x7game.conf"
	batt 120
	: > "$EV"
	run "$T/initd/S01x7power" start
	check "V8 a non-numeric battery_boot_level: the default still stops a low battery" \
		has "poweroff"
	# a huge number falls back too, so a normal charge is not refused
	echo battery_boot_level=999 > "$T/run/x7game.conf"
	batt 150
	: > "$EV"
	run "$T/initd/S01x7power" start
	check "V8 a huge battery_boot_level: a normal charge is not refused" \
		eval '! has "poweroff"'
	# the full reading itself as the cutoff would refuse a full battery
	echo battery_boot_level=175 > "$T/run/x7game.conf"
	batt 175
	: > "$EV"
	run "$T/initd/S01x7power" start
	check "V8 battery_boot_level at the full reading: a full battery is not refused" \
		eval '! has "poweroff"'
}

t_paddlog() {	# V5: x7-padd-log caps the respawned daemon's stderr log
	local W=$WORK/paddlog
	export W
	rm -rf "$W"
	mkdir -p "$W/run" "$W/sbin" "$W/real"
	perl -pe '
		BEGIN { $W = $ENV{W} }
		s{(?<![\w./-])/run/}{$W/run/}g;
		s{/usr/sbin/x7-padd}{$W/sbin/x7-padd}g;
	' "$OVL/usr/libexec/x7-padd-log" > "$W/x7-padd-log"
	cat > "$W/sbin/x7-padd" <<EOF
#!/bin/sh
echo padd-line >&2
EOF
	chmod +x "$W/sbin/x7-padd"
	head -c 100000 /dev/zero | tr '\000' x > "$W/run/x7-padd.log"
	env -i PATH="$W/real:/usr/bin:/bin" $SHC "$W/x7-padd-log" > /dev/null 2>&1
	check "V5 x7-padd-log trims an oversized /run/x7-padd.log" \
		[ "$(wc -c < "$W/run/x7-padd.log")" -le 16400 ]
	check "V5 ...and still appends the daemon's stderr" \
		grep -q padd-line "$W/run/x7-padd.log"
	check "V5 inittab respawns x7-padd through the capped log wrapper" \
		grep -q 'respawn:/usr/libexec/x7-padd-log' "$OVL/etc/inittab"
}

# x7-fe-start (inittab's line for the screen): the crash-loop fallback, run
# on a fake /run and /proc/uptime with a frontend and a browser that only say
# how they were started
fe_env() {
	W=$WORK/festart
	export W
	rm -rf "$W"
	mkdir -p "$W/run" "$W/bin"
	perl -pe '
		BEGIN { $W = $ENV{W} }
		s{^RUN=/run$}{RUN=$W/run};
		s{/proc/uptime}{$W/uptime}g;
		s{/usr/bin/x7-}{$W/bin/x7-}g;
	' "$OVL/usr/libexec/x7-fe-start" > "$W/x7-fe-start"
	cat > "$W/bin/x7-frontend" <<EOF
#!/bin/sh
echo "fe safe=\${X7FE_SAFE:-0} pid=\$\$" >> "$W/calls"
echo "fe-says \$(cat "$W/uptime")" >&2
test -e "$W/clean" && rm -f "$W/run/x7-fe-start.count"
exit 0
EOF
	printf '#!/bin/sh\necho "browser $*" >> "%s/calls"\n' "$W" > "$W/bin/x7-browser"
	chmod +x "$W/bin/x7-frontend" "$W/bin/x7-browser"
}
fe_start() {	# fe_start <uptime>: one start by init
	echo "$1.42 3.00" > "$W/uptime"
	env -i PATH="/usr/bin:/bin" $SHC "$W/x7-fe-start" > "$W/out" 2>&1
}
fe_calls() {	# what ran, in order: N normal, S safe, B the safe menu
	sed -e 's/^fe safe=0.*/N/' -e 's/^fe safe=1.*/S/' \
		-e 's/^browser --safe$/B/' "$W/calls" | tr -d '\n'
}

t_festart() {
	local t

	fe_env
	for t in 100 103 106; do fe_start $t; done
	check "FE three fast exits: normal, normal, safe" [ "$(fe_calls)" = NNS ]
	fe_start 109
	check "FE the fourth fast exit reaches the safe menu" [ "$(fe_calls)" = NNSB ]
	check "FE ...which leaves no count behind" [ ! -e "$W/run/x7-fe-start.count" ]
	fe_start 112
	check "FE ...so Try again is a normal start" [ "$(fe_calls)" = NNSBN ]
	check "FE the crashed starts' errors are kept" \
		grep -q '^fe-says 109\|^fe-says 106' "$W/run/x7-frontend-crash.log"
	check "FE ...and the log starts again" \
		[ "$(cat "$W/run/x7-frontend.log")" = "fe-says 112.42 3.00" ]

	fe_env
	for t in 100 110 200 259; do fe_start $t; done
	check "FE a start 60 s after the last resets the count" [ "$(fe_calls)" = NNNN ]
	fe_start 318
	check "FE ...and the count goes on from there" [ "$(fe_calls)" = NNNNS ]
	fe_start 378
	check "FE a safe start that ran a minute is followed by a normal one" \
		[ "$(fe_calls)" = NNNNSN ]

	fe_env
	: > "$W/clean"
	for t in 100 101 102 103 104 105; do fe_start $t; done
	check "FE exits on purpose never count" [ "$(fe_calls)" = NNNNNN ]
	check "FE ...and no crash log is made of them" [ ! -e "$W/run/x7-frontend-crash.log" ]

	for t in '' 'x y' '3' '3 ' '9 100' '3 0100' '3 99999999999999999999' \
		'08 09' '-1 -1' '3 100 5' '3 500'; do
		fe_env
		printf '%s\n' "$t" > "$W/run/x7-fe-start.count"
		fe_start 101
		check "FE a count file holding '$t' starts the frontend" [ "$(fe_calls)" = N ]
	done
	fe_env
	mkdir "$W/run/x7-fe-start.count"
	fe_start 100
	check "FE a count that cannot be read or written starts the frontend" \
		[ "$(fe_calls)" = N ]
	fe_env
	mkdir "$W/run/x7-frontend.log"
	fe_start 100
	check "FE a log that cannot be opened starts the frontend" [ "$(fe_calls)" = N ]
	fe_env
	rm -rf "$W/run"
	for t in 100 101 102 103; do fe_start $t; done
	check "FE no /run: the frontend starts all the same" [ "$(fe_calls)" = NNNN ]
	fe_env
	env -i PATH="/usr/bin:/bin" $SHC "$W/x7-fe-start" > "$W/out" 2>&1
	check "FE no uptime: the frontend starts" [ "$(fe_calls)" = N ]
	fe_env
	rm -f "$W/bin/x7-browser"
	for t in 100 101 102 103; do fe_start $t; done
	check "FE no x7-browser: the frontend, not a dead screen" [ "$(fe_calls)" = NNSN ]

	fe_env
	head -c 70000 /dev/zero | tr '\000' x > "$W/run/x7-frontend.log"
	echo "1 100" > "$W/run/x7-fe-start.count"
	fe_start 101
	check "FE a crash keeps only the log's tail" \
		[ "$(wc -c < "$W/run/x7-frontend-crash.log")" -le 16500 ]

	# a segfault says nothing: the header alone, with the count and the
	# uptime, after what an earlier crash left
	fe_env
	echo "an earlier crash's words" > "$W/run/x7-frontend-crash.log"
	echo "2 100" > "$W/run/x7-fe-start.count"
	fe_start 101
	check "FE a crash that said nothing still leaves its count and uptime" \
		grep -qx '== the start counted 2, at uptime 100 s, did not end on purpose ==' \
		"$W/run/x7-frontend-crash.log"
	check "FE ...and an earlier crash's words stay" \
		grep -q "an earlier crash's words" "$W/run/x7-frontend-crash.log"

	fe_env
	mkdir "$W/run/x7-frontend-crash.log"
	echo old > "$W/run/x7-frontend.log"
	echo "1 100" > "$W/run/x7-fe-start.count"
	fe_start 101
	check "FE a crash log that cannot be written still empties the log" \
		[ "$(cat "$W/run/x7-frontend.log")" = "fe-says 101.42 3.00" ]

	fe_env
	echo "100.0 1" > "$W/uptime"
	env -i PATH="/usr/bin:/bin" $SHC -c 'echo $$ > "$1/wpid"; exec '"$SHC"' "$1/x7-fe-start"' x "$W" 2>/dev/null
	check "FE the frontend takes the wrapper's process (exec, no fork)" \
		grep -qx "fe safe=0 pid=$(cat "$W/wpid")" "$W/calls"
	check "FE inittab respawns the frontend through the wrapper" \
		grep -qx 'tty1::respawn:/bin/sh /usr/libexec/x7-fe-start' "$OVL/etc/inittab"
}

# x7-browser --safe, the real program with its devices faked (safemenu.c)
t_safemenu() {
	local W=$WORK/safemenu rc_

	rm -rf "$W"
	mkdir -p "$W/input"
	: > "$W/input/event0"
	if ! gcc -std=gnu11 -Wall -Wextra -Wno-unused-parameter -O1 -U_FORTIFY_SOURCE \
		-o "$W/safemenu" "$HERE/safemenu.c" \
		-Wl,--wrap=opendir,--wrap=fopen,--wrap=open,--wrap=ioctl,--wrap=read \
		-Wl,--wrap=popen,--wrap=execl,--wrap=sleep 2> "$W/cc.err"; then
		cat "$W/cc.err"
		bad "SAFE x7-browser builds for the safe menu test"
		return
	fi
	# (no stdin: run by hand, the program would leave the terminal without echo)
	sm() {	# sm <keys> [args]: stdout in out, what it did in did
		SAFEMENU_INPUT=$W/input "$W/safemenu" "$@" < /dev/null > "$W/out" 2> "$W/did"
		rc_=$?
	}
	sm A --safe
	check "SAFE Try again leaves the menu (init starts the wrapper again)" [ "$rc_" = 0 ]
	for t in 'Try again' 'Save bug report' 'Restart' 'Power off'; do
		check "SAFE the menu offers $t" grep -q "$t" "$W/out"
	done
	check "SAFE no game list, no system list, no file opened for one" \
		eval '! grep -q "Systems\|System information\|X7DATA/roms" "$W/out" &&
		      ! grep -q "/share\|systems.txt" "$W/did"'
	check "SAFE the screen is put back to 32 bits and page 1 first" \
		grep -qx 'FBPUT bpp=32 yres_virtual=480 yoffset=0' "$W/did"
	sm '' --safe
	check "SAFE with no button pressed the menu stays" [ "$rc_" = 3 ]
	SAFEMENU_REPORT='echo /boot/x7game/logs/bugreport-1.txt' sm DADDDA --safe
	check "SAFE Save bug report runs x7-bugreport and says where it is" \
		eval 'grep -q "^POPEN /usr/sbin/x7-bugreport" "$W/did" &&
		      grep -q "Saved on the X7GAME partition: x7game/logs/bugreport-1.txt" "$W/out"'
	sm DA --safe
	check "SAFE a bug report that fails says so" \
		grep -q 'The bug report could not be saved' "$W/out"
	sm DDA --safe
	check "SAFE Restart asks init to reboot" grep -qx 'EXEC /sbin/reboot' "$W/did"
	sm DDDA --safe
	check "SAFE Power off asks init to power off" grep -qx 'EXEC /sbin/poweroff' "$W/did"
	sm ''
	check "SAFE without --safe it is the game list as before" grep -q 'Systems' "$W/out"
}

t_remote_wake() {	# V1: remote_wake wakes x7-remoted with no pkill applet
	new_env remotewake
	: > "$T/kmsg"
	echo on > "$T/devopts.value"
	printf '#!/bin/sh\ncat %s/devopts.value\n' "$T" > "$T/stub/devopts"
	chmod +x "$T/stub/devopts"
	cat > "$T/stub/x7-usb-gadget" <<EOF
#!/bin/sh
echo "gadget \$*" >> "$T/events"
EOF
	chmod +x "$T/stub/x7-usb-gadget"
	# a real process whose comm is x7-remoted, marking SIGUSR1
	cp "$WORK/x7-fakegame" "$T/bin/x7-remoted" 2>/dev/null || {
		mkdir -p "$T/bin"; cp "$WORK/x7-fakegame" "$T/bin/x7-remoted"; }
	X7TEST_REMOTE_MARK="$T/remote.mark" "$T/bin/x7-remoted" remote &
	local r=$!
	for i in 1 2 3 4 5 6 7 8 9 10; do kill -0 "$r" 2>/dev/null && break; sleep 0.1; done
	perl -pe '
		BEGIN { $T = $ENV{T} }
		s{^TTY=.*}{TTY=/dev/null};
		s{^OPTS=.*}{OPTS=$T/stub/devopts};
		s{^PIDFILE=.*}{PIDFILE=$T/run/x7-usb-shell.pid};
		s{^SEC=.*}{SEC=$T/security};
		s{^CHILDMODE=.*}{CHILDMODE=$T/libexec/x7-childmode};
		s{^STATE=.*}{STATE=$T/run/x7-usb-shell.state};
		s{/usr/sbin/x7-usb-gadget}{$T/stub/x7-usb-gadget}g;
	' "$OVL/usr/libexec/x7-usb-shell" > "$T/x7-usb-shell"
	# no pkill on the shell's PATH, as on the console's BusyBox
	rm -f "$T/real/pkill" "$T/stub/pkill"
	env -i PATH="$T/stub:$T/real" T="$T" $SHC "$T/x7-usb-shell" apply > /dev/null 2>&1
	check "V1 remote_wake signals x7-remoted through /proc without pkill" \
		grep -q woke "$T/remote.mark"
	kill -9 "$r" 2>/dev/null
	wait "$r" 2>/dev/null
}

t_frontend_cont() {	# V3: a SIGSTOPped frontend must be continued to flush
	local fake=$WORK/x7-fakegame
	if [ -z "${FAKEGAME:-}" ] || ! command -v pgrep > /dev/null; then
		echo "note: no fake game or pgrep: the frontend-cont test is skipped"
		return
	fi
	poff_env poffcont
	cp "$fake" "$T/bin/x7-frontend"
	X7TEST_POFF="$T" X7TEST_FRONT_MARK="$T/frontcont.mark" \
		"$T/bin/x7-frontend" stopself > "$T/stopself.out" 2>&1 &
	local fc=$!
	for i in 1 2 3 4 5 6 7 8 9 10; do
		grep -q stopping "$T/stopself.out" 2>/dev/null && break
		sleep 0.1
	done
	run "$T/initd/S90x7games" stop
	check "V3 a SIGSTOPped frontend is continued, so its exit flush runs" \
		test -s "$T/frontcont.mark"
	kill -9 "$fc" 2>/dev/null
	wait "$fc" 2>/dev/null
}

t_status_pair() {	# V9: --status warns when the two kernel files disagree
	new_env statpair
	echo different > "$T/boot/cubegm/vmlinux.uImage"
	run "$T/sbin/x7-update" --status
	check "V9 --status warns about a mismatched kernel pair" \
		grep -q "advapi32.dll and cubegm/vmlinux.uImage differ" "$T/out"
	# no way back is advised: after a half-done switch --rollback would undo
	# a good install, or be refused (the previous system is the one running),
	# and a waiting file that already runs is renamed, not installed
	check "V9 ...and says the next completed update writes both" \
		grep -q "differ.*the next completed update writes both" "$T/out"
	check "V9 ...without advising a rollback" eval '! grep -q "differ.*--rollback" "$T/out"'
	cp "$PKG" "$T/share/u.x7update"
	run "$T/sbin/x7-update" --status
	check "V9 ...the same with a file waiting, with no promise that a reboot installs it" \
		eval 'grep -q "differ.*the next completed update writes both" "$T/out" &&
		! grep -q "reboot installs" "$T/out"'
	# the report at every start only looks at the start of the two, where a
	# kernel file has its checksum
	run "$T/sbin/x7-update" --status quick
	check "V9 --status quick: two kernels that differ from the start: the same warning" \
		grep -q "advapi32.dll and cubegm/vmlinux.uImage differ" "$T/out"
	head -c 9000 /dev/zero > "$T/boot/cubegm/vmlinux.uImage"
	cp "$T/boot/cubegm/vmlinux.uImage" "$T/boot/cubegm/advapi32.dll"
	run "$T/sbin/x7-update" --status quick
	check "V9 ...none for two that are the same" eval '[ "$lrc" = 0 ] && ! grep -q WARNING "$T/out"'
	printf x >> "$T/boot/cubegm/advapi32.dll"
	run "$T/sbin/x7-update" --status quick
	check "V9 ...it reads 4 KiB of each: the end of a file is the full look's" \
		eval '! grep -q WARNING "$T/out" && run "$T/sbin/x7-update" --status && grep -q WARNING "$T/out"'
	check "V9 the start's report asks for the quick look, every other one for the full one" \
		eval 'grep -qx "test \"\$kind\" = boot && quick=quick" "$OVL/usr/sbin/x7-report"'
}

t_postbuild_remote() {	# G8 F2: post-build drops the respawn with no daemon
	local W=$WORK/pbremote f
	rm -rf "$W"
	mkdir -p "$W/etc/init.d" "$W/usr/bin" "$W/usr/sbin" "$W/usr/libexec" "$W/usr/share/x7game"
	: > "$W/etc/init.d/rcS"; : > "$W/etc/init.d/rcL"; : > "$W/etc/init.d/rcK"; : > "$W/etc/init.d/S01x7test"
	: > "$W/usr/bin/x7-test"
	for f in x7-usb-gadget x7-report x7-update x7-datarepair x7-bugreport; do
		: > "$W/usr/sbin/$f"
	done
	for f in x7-usb-shell x7-devopts x7-say x7-clock x7-battery x7-padd-log x7-fe-start x7-after x7-keyscrub x7-childmode \
		x7-apppid.sh x7-uptime.sh x7-launch-userapp.sh x7-launch-port.sh x7-launch-retroarch.sh; do
		: > "$W/usr/libexec/$f"
	done
	# no x7-remoted binary: post-build may fail later at the retroarch
	# check, but the inittab edit happens before it
	cp "$OVL/etc/inittab" "$W/etc/inittab"
	env -i PATH="/usr/bin:/bin" sh "$ROOT/br2-external/board/r36sx/post-build.sh" "$W" > "$W/out" 2>&1
	check "G8F2 post-build removes the x7-remoted respawn when the binary is absent" \
		eval '! grep -q "respawn:.*/usr/sbin/x7-remoted" "$W/etc/inittab"'
	check "post-build makes x7-childmode executable (else: child mode, and no port starts)" \
		[ -x "$W/usr/libexec/x7-childmode" ]
	: > "$W/usr/sbin/x7-remoted"
	cp "$OVL/etc/inittab" "$W/etc/inittab"
	env -i PATH="/usr/bin:/bin" sh "$ROOT/br2-external/board/r36sx/post-build.sh" "$W" > "$W/out" 2>&1
	check "G8F2 ...and keeps it when the binary is present" \
		grep -qx "::respawn:/usr/libexec/x7-after -q /usr/sbin/x7-remoted" "$W/etc/inittab"
	check "post-build makes rcL and x7-after executable (else: no second half of the start)" \
		eval '[ -x "$W/etc/init.d/rcL" ] && [ -x "$W/usr/libexec/x7-after" ]'
}

t_dp_entry34() {	# V4: write-entry refuses a PC-made partition 3 or 4
	local card=$WORK/dp34.img rc
	mkcard() {
		rm -f "$card"
		truncate -s 200M "$card"
		printf '\125\252' | dd of="$card" bs=1 seek=510 conv=notrunc 2>/dev/null
		printf '\014' | dd of="$card" bs=1 seek=450 conv=notrunc 2>/dev/null
		printf '\000\010\000\000' | dd of="$card" bs=1 seek=454 conv=notrunc 2>/dev/null
	}
	mkcard
	"$WORK/x7-datapart" write-entry "$card" 2048 0c > "$WORK/dp34.out" 2> "$WORK/dp34.err"
	rc=$?
	check "V4 write-entry works on a card with only partitions 1/2" [ "$rc" = 0 ]
	printf '\203' | dd of="$card" bs=1 seek=482 conv=notrunc 2>/dev/null
	"$WORK/x7-datapart" write-entry "$card" 2048 0c > "$WORK/dp34b.out" 2> "$WORK/dp34b.err"
	rc=$?
	check "V4 write-entry refuses a card with a partition 3" \
		eval '[ "$rc" != 0 ] && grep -q "partition 3 or 4 exists" "$WORK/dp34b.err"'
	mkcard
	printf '\203' | dd of="$card" bs=1 seek=498 conv=notrunc 2>/dev/null
	"$WORK/x7-datapart" write-entry "$card" 2048 0c > "$WORK/dp34c.out" 2> "$WORK/dp34c.err"
	rc=$?
	check "V4 write-entry refuses a card with a partition 4" \
		eval '[ "$rc" != 0 ] && grep -q "partition 3 or 4 exists" "$WORK/dp34c.err"'
}

# --- S07x7kexec: the hand-over to another kernel (docs/OTHER-OS.md) -----------
# kx_env <name>: a console whose mounted X7DATA holds os/kernel
kx_env() {
	new_env "kexec$1"
	echo "$T/share" >> "$T/mounted"
	OS=$T/share/os
	KL=$T/boot/x7game/logs/kexec.log
	mkdir -p "$OS"
	printf '\177ELFfake kernel' > "$OS/kernel"
	printf 'MemTotal:          40960 kB\nMemFree:           20000 kB\n' > "$T/proc/meminfo"
	: > "$T/reboot.dies"
}
# a device tree: the magic d00dfeed and some bytes
kx_dtb() {
	printf '\320\015\376\355dtbdata' > "$OS/board.dtb"
}
# kx_run: the script as init runs it, both cards mounted again (a hand-over
# unmounts them) unless kx_noshare is set; $kx = the calls that matter, in
# order
kx_noshare=
kx_noboot=
kx_keepskip=
kx_extra=
kx_run() {
	: > "$EV"
	if [ -z "$kx_noshare" ]; then
		printf '%s\n' "$T/boot" "$T/share" > "$T/mounted"
		if [ -n "$kx_noboot" ]; then
			printf '%s\n' "$T/share" > "$T/mounted"
		fi
	fi
	# the marker a failed hand-over leaves is the test's to keep or not
	if [ -z "$kx_keepskip" ]; then
		rm -f "$T/boot/x7game/kexec-skip-once"
	fi
	env -i PATH="$T/stub:$T/real" HOME="$T" $kx_extra $SHC "$T/initd/S07x7kexec" "${1:-start}" > "$T/out" 2>&1
	lrc=$?
	# (reboot.dies: the stub restarted the "console" by ending the script)
	if [ "$lrc" = 137 ] && [ -e "$T/reboot.dies" ]; then
		lrc=0
	fi
	kx=$(grep -E '^(keyheld|kexec|sync|umount|reboot|say|mount )' "$EV" | tr '\n' '|')
}
# kx_untouched: nothing unmounted, kexec -e not run, no reboot: X7 Game goes on
kx_untouched() {
	[ "$lrc" = 0 ] && ! grep -qE '^(kexec \[-e\]|umount|reboot)' "$EV"
}
# kx_notried: and kexec was not even run to load the kernel
kx_notried() {
	kx_untouched && ! grep -q '^kexec' "$EV"
}

t_kexec() {
	local want big tail1

	# nothing there: nothing happens (no log, no state, no button read)
	kx_env a
	rm -rf "$OS"
	kx_run
	check "KX no os folder: nothing at all" \
		eval '[ "$lrc" = 0 ] && [ -z "$kx" ] && [ ! -e "$KL" ] && [ ! -e "$T/run/x7-kexec.state" ]'
	mkdir -p "$OS"
	kx_dtb
	echo "console=tty0" > "$OS/cmdline.txt"
	kx_run
	check "KX os folder without a kernel: nothing at all" \
		eval '[ "$lrc" = 0 ] && [ -z "$kx" ] && [ ! -e "$KL" ]'
	kx_env b
	kx_noshare=1
	grep -vx "$T/share" "$T/mounted" > "$T/m.new"; mv "$T/m.new" "$T/mounted"
	kx_run
	kx_noshare=
	check "KX X7DATA not mounted: nothing at all" \
		eval '[ "$lrc" = 0 ] && [ -z "$kx" ] && [ ! -e "$KL" ]'
	kx_env c
	kx_run stop
	check "KX only start does anything" eval '[ "$lrc" = 0 ] && [ -z "$kx" ] && [ ! -e "$KL" ]'

	# the kernel alone: load with the running command line, close X7DATA and
	# then X7GAME, run it; kexec -e returning means reboot
	kx_env d
	kx_run
	want="keyheld B|kexec [-l] [$OS/kernel] [--reuse-cmdline]|sync|umount $T/share|sync|umount $T/boot|kexec [-e]|mount -t vfat -o rw,noatime,flush,utf8,fmask=0177,dmask=0077 $T/dev/mmcblk0p1 $T/boot|sync|umount $T/boot|reboot -f|"
	[ "$kx" = "$want" ] || echo "   got: $kx"
	check "KX kernel only: -l with --reuse-cmdline, X7DATA then X7GAME closed, -e, reboot if it returns" \
		eval '[ "$kx" = "$want" ] && [ "$lrc" = 0 ]'
	check "KX ...the log: command, kexec's own words, the hand-over, in that order" \
		eval 'grep -n "" "$KL" | sed -n "s/^[0-9]*://p" | grep -E "^(command:|kexec output:|kexec says:|handing over)" | tr "\n" "|" | grep -q "^command: kexec .-l. .$OS/kernel. .--reuse-cmdline.|kexec output:|kexec says: -l $OS/kernel --reuse-cmdline|handing over"'
	check "KX ...MemTotal and the half the kernel allows are logged before kexec -l" \
		eval '[ "$(grep -n "" "$KL" | sed -n "s/^\([0-9]*\):MemTotal: 40960 kB: the kernel refuses an image of more than half of it (20480 kB).*/\1/p")" -lt "$(grep -n "^kexec output:" "$KL" | cut -d: -f1)" ]'
	check "KX ...the log says what was found and that B was not held" \
		eval 'grep -q "^found: $OS/kernel" "$KL" && grep -q "^B is not held" "$KL" && grep -q "^command line: none in os/" "$KL"'
	check "KX ...no state file, no message: X7 Game is not started at all" \
		eval '[ ! -e "$T/run/x7-kexec.state" ] && ! has "^say "'
	check "KX ...the clock is saved for the next start" \
		eval 'grep -q "^20[0-9][0-9]-" "$T/boot/x7game/clock"'
	# a second run keeps the first log as kexec-previous.log
	echo "marker of the first run" >> "$KL"
	kx_run
	check "KX the last log is kept as kexec-previous.log" \
		eval 'grep -q "marker of the first run" "$T/boot/x7game/logs/kexec-previous.log" && ! grep -q "marker of the first run" "$KL"'

	# the device tree and the command line
	kx_env e
	kx_dtb
	printf 'console=tty0 root=/dev/mmcblk0p9 rootwait\r\nthis second line is not read\r\n' > "$OS/cmdline.txt"
	kx_run
	want="keyheld B|kexec [-l] [$OS/kernel] [--dtb=$OS/board.dtb] [--command-line=console=tty0 root=/dev/mmcblk0p9 rootwait]|sync|umount $T/share|sync|umount $T/boot|kexec [-e]|mount -t vfat -o rw,noatime,flush,utf8,fmask=0177,dmask=0077 $T/dev/mmcblk0p1 $T/boot|sync|umount $T/boot|reboot -f|"
	[ "$kx" = "$want" ] || echo "   got: $kx"
	check "KX dtb and cmdline.txt: --dtb=, --command-line= (first line, no CR), no --reuse-cmdline" \
		eval '[ "$kx" = "$want" ]'
	# exactly 500 bytes is the longest accepted
	kx_env e2
	kx_dtb
	l500=$(printf 'k=%0498d' 0)
	printf '%s\n' "$l500" > "$OS/cmdline.txt"
	kx_run
	check "KX with board.dtb a 500-byte command line is accepted" has "^kexec \[-l\] .*\[--command-line=$l500\]"
	check "KX ...the log says the tree is board.dtb, and that it does not get the command line" \
		eval 'grep -q "^device tree: board.dtb" "$KL" && grep -q "^note: kexec-tools does not put cmdline.txt into board.dtb" "$KL"'
	# without board.dtb kexec-tools builds the tree and may add root=: 470 at most
	rm -f "$OS/board.dtb"
	l470=$(printf 'k=%0468d' 0)
	printf '%s\n' "$l470" > "$OS/cmdline.txt"
	kx_run
	check "KX with no board.dtb a 470-byte command line is accepted" has "^kexec \[-l\] .*\[--command-line=$l470\]"
	check "KX ...the log says kexec-tools builds the tree (and no note about board.dtb)" \
		eval 'grep -q "^device tree: none in os/" "$KL" && ! grep -q "^note: " "$KL"'
	printf '%s\n' "${l470}x" > "$OS/cmdline.txt"
	kx_run
	check "KX with no board.dtb a 471-byte command line is refused" \
		eval 'kx_notried && grep -q "longer than 470 bytes" "$KL"'
	kx_dtb
	# no final newline is fine too
	printf 'noeol=1' > "$OS/cmdline.txt"
	kx_run
	check "KX a command line with no newline at the end is accepted" has '\[--command-line=noeol=1\]'

	# a bad command line: refused, said, remembered, X7 Game goes on
	kx_env f
	kx_dtb
	printf '%s\n' "${l500}x" > "$OS/cmdline.txt"
	kx_run
	check "KX a 501-byte command line is refused: no kexec, nothing unmounted" \
		eval 'kx_notried && grep -q "longer than 500 bytes" "$KL" && [ "$(cat "$T/run/x7-kexec.state")" = bad-files ]'
	check "KX ...said on the screen once" eval '[ "$(grep -c "^say .*could not be started" "$EV")" = 1 ]'
	check "KX ...the log ends with X7 Game starting as usual" \
		eval '[ "$(tail -n 1 "$KL")" = "X7 Game starts as usual." ]'
	for bad in "$(printf 'a\tb')" "$(printf 'a\001b')" "$(printf 'a\033[2Jb')" "$(printf 'caf\303\251')"; do
		printf '%s\n' "$bad" > "$OS/cmdline.txt"
		rm -f "$T/run/x7-kexec.state"
		kx_run
		check "KX a command line with a control or non-ASCII character is refused ($(printf '%s' "$bad" | od -An -c | tr -s ' ' | cut -c1-24))" \
			eval 'kx_notried && grep -q "not printable ASCII" "$KL" && [ -e "$T/run/x7-kexec.state" ]'
	done
	printf '\n' > "$OS/cmdline.txt"
	kx_run
	check "KX an empty first line is refused" \
		eval 'kx_notried && grep -q "first line is empty" "$KL"'
	: > "$OS/cmdline.txt"
	kx_run
	check "KX an empty cmdline.txt is refused" eval 'kx_notried && grep -q "cmdline.txt is empty" "$KL"'
	# a first line that is far longer than the limit is not read whole
	head -c 3000000 /dev/zero | tr '\0' x > "$OS/cmdline.txt"
	kx_run
	check "KX a huge cmdline.txt is refused, the size said in KiB" \
		eval 'kx_notried && grep -qx "cmdline.txt is larger than 16 KiB: refused" "$KL"'

	# not plain files: a link, a pipe, a folder - kernel and dtb
	kx_env g
	rm -f "$OS/kernel"
	printf '\177ELFreal' > "$T/elsewhere"
	ln -s "$T/elsewhere" "$OS/kernel"
	kx_run
	check "KX a symlink as kernel is refused (the link is not followed)" \
		eval 'kx_notried && grep -q "kernel is a symbolic link" "$KL" && [ "$(cat "$T/run/x7-kexec.state")" = bad-files ]'
	rm -f "$OS/kernel"
	ln -s "$T/no-such-file" "$OS/kernel"
	kx_run
	check "KX a dangling symlink as kernel is refused too" \
		eval 'kx_notried && grep -q "kernel is a symbolic link" "$KL"'
	rm -f "$OS/kernel"
	mkfifo "$OS/kernel"
	kx_run
	check "KX a pipe as kernel is refused (and the script does not wait on it)" \
		eval 'kx_notried && grep -q "kernel is not a regular file" "$KL"'
	rm -f "$OS/kernel"
	mkdir "$OS/kernel"
	kx_run
	check "KX a folder as kernel is refused" eval 'kx_notried && grep -q "kernel is not a regular file" "$KL"'
	rmdir "$OS/kernel"
	: > "$OS/kernel"
	kx_run
	check "KX an empty kernel is refused" eval 'kx_notried && grep -q "kernel is empty" "$KL"'
	printf '\177ELFfake kernel' > "$OS/kernel"
	ln -s "$T/elsewhere" "$OS/board.dtb"
	kx_run
	check "KX a symlink as board.dtb is refused" eval 'kx_notried && grep -q "board.dtb is a symbolic link" "$KL"'
	rm -f "$OS/board.dtb"
	mkfifo "$OS/board.dtb"
	kx_run
	check "KX a pipe as board.dtb is refused" eval 'kx_notried && grep -q "board.dtb is not a regular file" "$KL"'
	rm -f "$OS/board.dtb"
	ln -s "$T/elsewhere" "$OS/cmdline.txt"
	kx_run
	check "KX a symlink as cmdline.txt is refused" eval 'kx_notried && grep -q "cmdline.txt is a symbolic link" "$KL"'
	rm -f "$OS/cmdline.txt"

	# sizes: the kernel up to 24 MiB, the dtb up to 1 MiB (sparse files)
	kx_env h
	dd if=/dev/null of="$OS/kernel" bs=1 seek=25165824 2> /dev/null
	kx_run
	check "KX a 24 MiB kernel is accepted" has '^kexec \[-l\]'
	dd if=/dev/null of="$OS/kernel" bs=1 seek=25165825 2> /dev/null
	kx_run
	check "KX a kernel of 24 MiB + 1 byte is refused" \
		eval 'kx_notried && grep -q "kernel is larger than 24 MiB: refused" "$KL"'
	printf '\177ELFfake kernel' > "$OS/kernel"
	dd if=/dev/null of="$OS/board.dtb" bs=1 seek=1048576 2> /dev/null
	printf '\320\015\376\355' | dd of="$OS/board.dtb" conv=notrunc 2> /dev/null
	kx_run
	check "KX a 1 MiB board.dtb is accepted" has '^kexec \[-l\].*--dtb='
	dd if=/dev/null of="$OS/board.dtb" bs=1 seek=1048577 2> /dev/null
	printf '\320\015\376\355' | dd of="$OS/board.dtb" conv=notrunc 2> /dev/null
	kx_run
	check "KX a board.dtb of 1 MiB + 1 byte is refused" \
		eval 'kx_notried && grep -q "board.dtb is larger than 1 MiB: refused" "$KL"'

	# B held: skipped, said, remembered; no answer from the buttons: goes on
	kx_env i
	echo 0 > "$T/keyheld.rc"
	kx_run
	check "KX B held: nothing is loaded or unmounted, X7 Game starts" \
		eval 'kx_notried && [ "$kx" = "keyheld B|" ] && [ "$(cat "$T/run/x7-kexec.state")" = skipped-b ] && grep -q "^B is held" "$KL"'
	rm -f "$T/run/x7-kexec.state"
	echo 2 > "$T/keyheld.rc"
	kx_run
	check "KX no button device (x7-keyheld 2): the hand-over goes on, and the log says B was not checked" \
		eval 'has "^kexec \[-e\]" && grep -q "gave 2" "$KL"'
	rm -f "$T/keyheld.rc" "$T/stub/x7-keyheld"
	kx_run
	check "KX no x7-keyheld at all: the hand-over goes on" \
		eval 'has "^kexec \[-e\]" && grep -q "gave 127" "$KL"'

	# kexec -l fails: its words in the log, X7 Game starts, state load-failed
	kx_env j
	touch "$T/fail.kexec"
	kx_run
	check "KX kexec -l fails: no -e, nothing unmounted, normal boot, state load-failed" \
		eval 'kx_untouched && [ "$(cat "$T/run/x7-kexec.state")" = load-failed ] && ! has "^kexec \[-e\]"'
	check "KX ...kexec's message and the exit status are in the log" \
		eval 'grep -q "not for this kernel" "$KL" && grep -q "kexec -l failed (exit 1)" "$KL"'
	check "KX ...said on the screen, and the half-loaded kernel dropped (kexec -u)" \
		eval 'has "^say .*logs/kexec.log on X7GAME" && has "^kexec \[-u\]"'
	# the kernel says nothing is loaded
	kx_env k
	mkdir -p "$T/sys/kernel"
	echo 0 > "$T/sys/kernel/kexec_loaded"
	kx_run
	check "KX kexec -l ok but /sys/kernel/kexec_loaded is 0: load-failed, normal boot" \
		eval 'kx_untouched && [ "$(cat "$T/run/x7-kexec.state")" = load-failed ]'
	echo 1 > "$T/sys/kernel/kexec_loaded"
	kx_run
	check "KX ...and with kexec_loaded 1 it goes on" has '^kexec \[-e\]'
	# no kexec in the image
	kx_env l
	rm -f "$T/sbin/kexec"
	kx_run
	check "KX no kexec binary: load-failed, normal boot" \
		eval 'kx_untouched && [ "$(cat "$T/run/x7-kexec.state")" = load-failed ] && grep -q "is not in this image" "$KL"'
	# a running command line too long to reuse (kexec-tools' buffer)
	kx_env m
	printf 'x=%0600d\n' 0 > "$T/proc/cmdline"
	kx_run
	check "KX no cmdline.txt, no board.dtb and a running command line over 470 bytes: refused" \
		eval 'kx_notried && grep -q "cannot be reused" "$KL"'

	# the boot page: its last line only when the page is up
	kx_env n
	env -i PATH="$T/stub:$T/real" BP_ROOT="$T" BP_TTY="$T/tty1" $SHC "$T/initd/S07x7kexec" start > "$T/out" 2>&1
	check "KX without the page up (flag empty): nothing drawn" eval '[ ! -e "$T/tty1" ]'
	kx_env o
	echo 1 > "$T/run/x7-bootpage"
	env -i PATH="$T/stub:$T/real" BP_ROOT="$T" BP_TTY="$T/tty1" $SHC "$T/initd/S07x7kexec" start > "$T/out" 2>&1
	printf '\033[30;2H\033[0;1;37mStarting the other OS...\033[0m\033[?25h' > "$T/want.tty"
	check "KX with the page up: its last line, \"Starting the other OS...\", and the page is over" \
		eval 'cmp -s "$T/tty1" "$T/want.tty" && [ ! -s "$T/run/x7-bootpage" ]'


	# kexec -e comes back: X7GAME mounted again, the log says so, a marker, a
	# restart - and the next start is X7 Game's, once
	kx_env p
	kx_run
	check "KX kexec -e comes back: X7GAME mounted again, the log says so, a marker is left, then reboot -f" \
		eval '[ -e "$T/boot/x7game/kexec-skip-once" ] && grep -q "^kexec -e returned (0)" "$KL" && has "^reboot -f"'
	kx_keepskip=1
	kx_run
	kx_keepskip=
	check "KX ...the next start skips the other OS once: marker gone, state exec-failed, nothing run, said" \
		eval 'kx_notried && [ ! -e "$T/boot/x7game/kexec-skip-once" ] && [ "$(cat "$T/run/x7-kexec.state")" = exec-failed ] && grep -q "came back from kexec -e" "$KL" && [ -z "$(grep "^keyheld" "$EV")" ] && has "^say "'
	kx_run
	check "KX ...and the start after that hands over again" has '^kexec \[-e\]'

	# a restart that does not happen: fail closed, and stay here
	kx_env q
	rm -f "$T/reboot.dies"
	: > "$T/block.sleep"
	: > "$EV"
	env -i PATH="$T/stub:$T/real" HOME="$T" timeout 2 $SHC "$T/initd/S07x7kexec" start > "$T/out" 2>&1
	lrc=$?
	rm -f "$T/block.sleep"
	check "KX reboot -f that returns: boot state mount-failed (PIN fails closed), and the script waits for ever" \
		eval '[ "$(cat "$T/run/x7-boot.state")" = mount-failed ] && has "^reboot -f" && [ "$lrc" != 0 ] && has "^say .*could not restart"'

	# X7GAME held open: ten tries, read-only, and kexec -e still runs
	kx_env r
	: > "$T/busy.boot"
	kx_run
	check "KX X7GAME busy: 10 unmount tries, then read-only, and kexec -e still runs" \
		eval '[ "$(grep -c "^umount $T/boot" "$EV")" -ge 10 ] && has "^mount -o remount,ro $T/boot" && has "^kexec \[-e\]"'
	# X7DATA held open: S05x7data's own retries, read-only, X7GAME closed, kexec -e runs
	kx_env s
	: > "$T/busy.share"
	kx_run
	check "KX X7DATA busy: read-only, X7GAME still closed, kexec -e still runs" \
		eval 'has "^mount -o remount,ro $T/share" && has "^umount $T/boot" && has "^kexec \[-e\]"'

	# kexec -l that never ends: stopped by the time limit, dropped, X7 Game starts
	kx_env t
	: > "$T/hang.kexec"
	kx_extra=X7_KEXEC_TIMEOUT=1
	t0=$(date +%s)
	kx_run
	kx_extra=
	check "KX kexec -l that hangs: stopped after the time limit, kexec -u, state load-failed, normal boot" \
		eval 'kx_untouched && [ $(($(date +%s) - t0)) -le 8 ] && has "^kexec \[-u\]" && [ "$(cat "$T/run/x7-kexec.state")" = load-failed ] && grep -q "ran out of time after 1 s" "$KL"'

	# X7GAME not mounted: no log, the hand-over goes on
	kx_env u
	kx_noboot=1
	kx_run
	kx_noboot=
	want="keyheld B|kexec [-l] [$OS/kernel] [--reuse-cmdline]|sync|umount $T/share|sync|kexec [-e]|"
	check "KX X7GAME not mounted: no log, X7DATA closed, nothing to unmount, kexec -e runs" \
		eval '[ ! -e "$KL" ] && [ "${kx#"$want"}" != "$kx" ]'

	# board.dtb and no cmdline.txt: no command-line option at all
	kx_env v
	kx_dtb
	printf 'x=%0600d\n' 0 > "$T/proc/cmdline"
	kx_run
	want="keyheld B|kexec [-l] [$OS/kernel] [--dtb=$OS/board.dtb]|sync|umount $T/share|sync|umount $T/boot|kexec [-e]|mount -t vfat -o rw,noatime,flush,utf8,fmask=0177,dmask=0077 $T/dev/mmcblk0p1 $T/boot|sync|umount $T/boot|reboot -f|"
	[ "$kx" = "$want" ] || echo "   got: $kx"
	check "KX board.dtb and no cmdline.txt: no --command-line, no --reuse-cmdline, no length check on the running one" \
		eval '[ "$kx" = "$want" ]'
	check "KX ...the log says the tree's own /chosen/bootargs is used" \
		eval 'grep -q "^command line: no cmdline.txt, and a board.dtb: the tree.s own /chosen/bootargs" "$KL"'

	# X7DATA not closed cleanly: X7 Game's repair prompt first
	kx_env w
	: > "$T/run/x7-data.dirty"
	kx_run
	check "KX X7DATA not closed cleanly: skipped, state data-dirty, logged, nothing run (not even the buttons)" \
		eval 'kx_notried && [ -z "$kx" ] && [ "$(cat "$T/run/x7-kexec.state")" = data-dirty ] && grep -q "not closed cleanly" "$KL"'

	# a UTF-8 byte order mark (and CR LF) at the start of cmdline.txt
	kx_env x
	printf '\357\273\277console=tty0 x=1\r\nsecond\r\n' > "$OS/cmdline.txt"
	kx_run
	check "KX a BOM at the start of cmdline.txt is dropped" has '\[--command-line=console=tty0 x=1\]'

	# board.dtb must be a device tree
	kx_env y
	printf '/dts-v1/; / { };\n' > "$OS/board.dtb"
	kx_run
	check "KX a board.dtb that does not start with d00dfeed (a .dts) is refused" \
		eval 'kx_notried && grep -q "board.dtb does not start with the device tree magic" "$KL" && [ "$(cat "$T/run/x7-kexec.state")" = bad-files ]'
	kx_dtb
	kx_run
	check "KX ...and one that does is accepted" has '^kexec \[-l\].*--dtb='

	# x7-keyheld is given 3 s: a hang does not stop the boot
	check "KX x7-keyheld runs under timeout 3" \
		eval 'grep -q "^timeout 3 /usr/libexec/x7-keyheld B" "$OVL/etc/init.d/S07x7kexec"'

	# where it runs in the start: after the update, before the screen's
	# settings, and before all of the second half (USB, sound, RAM)
	order=$(sed -n 's/^INITRUN_FIRST="\(.*\)"$/\1/p' "$OVL/usr/libexec/x7-initrun")
	check "KX S07x7kexec starts after S06x7update and before S32, in the first half of the start" \
		eval 'case "$order" in *S06x7update\ S07x7kexec\ S32x7display) true ;; *) false ;; esac'
	check "KX S07x7kexec is an init script with a shebang" eval 'head -n 1 "$OVL/etc/init.d/S07x7kexec" | grep -qx "#!/bin/sh"'
}

t_audio_mono() {	# S30x7audio: the /run ALSA override from audio_mono
	# the shipped config is MONO and loads the runtime file at the end
	check "AUD asound.conf defaults to the mono route" \
		grep -qF 'slave.pcm "x7-route-mono"' "$OVL/etc/asound.conf"
	check "AUD ...loads the runtime file" \
		grep -qF '/run/x7-asound.conf' "$OVL/etc/asound.conf"
	check "AUD ...and the mono device is the x7mono plugin on the card (no route table left)" \
		eval 'grep -qx "	type x7mono" "$OVL/etc/asound.conf" &&
		      ! grep -v "^#" "$OVL/etc/asound.conf" | grep -q "ttable\|type route"'
	check "AUD ...whose package is in the image, with all of alsa-lib (extplug)" \
		eval 'grep -qx "BR2_PACKAGE_X7_ALSA_MONO=y" "$ROOT/br2-external/configs/x7game_r36sx_defconfig" &&
		      grep -qx "BR2_PACKAGE_ALSA_LIB_PCM_PLUGINS=\"all\"" "$ROOT/br2-external/configs/x7game_r36sx_defconfig"'

	new_env audiomono0
	printf 'audio_mono=0\nvolume_percent=40\n' > "$T/run/x7game.conf"
	run "$T/initd/S30x7audio" start
	check "AUD audio_mono=0 writes the stereo override" \
		eval 'grep -qF "slave.pcm \"hw:0,0\"" "$T/run/x7-asound.conf" &&
		      ! grep -q route "$T/run/x7-asound.conf" &&
		      [ "$(cat "$T/run/x7-audio.mode")" = stereo ]'
	check "AUD ...with no temp file left behind" \
		eval '[ ! -e "$T/run/x7-asound.conf.x7new" ] && [ ! -e "$T/run/x7-audio.mode.x7new" ]'
	check "AUD ...and the start volume is left to x7-hwmon, without a program started here" \
		eval '! has amixer && grep -q "volume_start();" "$ROOT/br2-external/package/x7-hwmon/src/x7-hwmon.c"'

	new_env audiomono1
	printf 'audio_mono=1\n' > "$T/run/x7game.conf"
	run "$T/initd/S30x7audio" start
	check "AUD audio_mono=1 writes the mono override" \
		eval 'grep -qF "slave.pcm \"x7-route-mono\"" "$T/run/x7-asound.conf" &&
		      [ "$(cat "$T/run/x7-audio.mode")" = mono ]'

	new_env audiomono2
	: > "$T/run/x7game.conf"
	run "$T/initd/S30x7audio" start
	check "AUD an absent setting is mono" \
		eval 'grep -qF "slave.pcm \"x7-route-mono\"" "$T/run/x7-asound.conf" &&
		      [ "$(cat "$T/run/x7-audio.mode")" = mono ]'

	new_env audiomono3
	printf 'audio_mono=banana\n' > "$T/run/x7game.conf"
	run "$T/initd/S30x7audio" start
	check "AUD a garbage setting is mono" \
		eval 'grep -qF "slave.pcm \"x7-route-mono\"" "$T/run/x7-asound.conf" &&
		      [ "$(cat "$T/run/x7-audio.mode")" = mono ]'

	new_env audiomono4
	printf 'audio_mono=2\n' > "$T/run/x7game.conf"
	echo 'not alsa config at all !!!' > "$T/run/x7-asound.conf"
	run "$T/initd/S30x7audio" start
	check "AUD a damaged runtime file is replaced at boot (with mono)" \
		eval 'grep -qF "slave.pcm \"x7-route-mono\"" "$T/run/x7-asound.conf" &&
		      [ "$(cat "$T/run/x7-audio.mode")" = mono ] && [ ! -e "$T/run/x7-asound.conf.x7new" ]'

	# a /run that cannot take the write must not leave a truncated file
	new_env audiomono5
	printf 'audio_mono=0\n' > "$T/run/x7game.conf"
	cp "$OVL/etc/asound.conf" "$T/run/x7-asound.conf"
	sha256sum < "$T/run/x7-asound.conf" > "$T/asound.before"
	chmod 555 "$T/run"
	run "$T/initd/S30x7audio" start
	chmod 755 "$T/run"
	check "AUD a /run that refuses the write leaves no partial file" \
		eval '[ ! -e "$T/run/x7-asound.conf.x7new" ] &&
		      [ ! -e "$T/run/x7-audio.mode.x7new" ] &&
		      [ "$(sha256sum < "$T/run/x7-asound.conf")" = "$(cat "$T/asound.before")" ]'

	check "AUD the mono default is in x7game.conf" \
		grep -q '^audio_mono=1$' "$OVL/etc/x7game.conf"
	new_env audiomono6
	mkdir -p "$T/bin"
	prep "$OVL/usr/bin/x7-soundtest" "$T/bin/x7-soundtest"
	echo mono > "$T/run/x7-audio.mode"
	run "$T/bin/x7-soundtest"
	check "AUD soundtest in mono says MONO, not three channels" \
		eval 'grep -q MONO "$T/out" && ! grep -q "left, right, then both" "$T/out"'
	echo stereo > "$T/run/x7-audio.mode"
	run "$T/bin/x7-soundtest"
	check "AUD soundtest in stereo says left, right, then both" \
		grep -q "left, right, then both" "$T/out"
}

t_alsa_conf() {	# parse the shipped config with the host's alsa-lib
	# X7's mono plugin (package x7-alsa-mono, built here for the host) and
	# the config parser are checked here; none of this needs a sound card
	# (the card slave is a null PCM, or a file for the mix). Skipped where
	# there is no libasound development package.
	local al=$WORK/alsacfgtest A=$WORK/alsa conf
	local plug=$WORK/libasound_module_pcm_x7mono.so
	command -v gcc > /dev/null || { echo "note: no gcc: ALSA config parse check skipped"; return; }
	if ! gcc -std=gnu11 -Wall -Wextra -O2 -o "$al" "$HERE/alsacfgtest.c" \
		-lasound 2> "$WORK/alsa.err"; then
		echo "note: no libasound (alsa-lib development files): ALSA config parse check skipped"
		return
	fi
	ok "ALSA config test builds against alsa-lib"
	# the console's alsa-lib finds the plugin in /usr/lib/alsa-lib; the
	# host's is told where this build of it is
	check "AUD/ALSA the mono plugin builds for the host, without a warning" \
		gcc -std=gnu11 -Wall -Wextra -Werror -O2 -fPIC -DPIC -shared -Wl,-z,defs \
			-o "$plug" "$ROOT/br2-external/package/x7-alsa-mono/src/pcm_x7mono.c" -lasound
	mkdir -p "$A"
	for conf in base basebad basestereo basebroken; do
		{
			echo "pcm_type.x7mono { lib \"$plug\" }"
			echo 'pcm.nullhw { type null }'
			perl -pe 's{hw:0,0}{nullhw}g' "$OVL/etc/asound.conf"
		} > "$A/$conf.conf"
	done
	# the mix: the card is a file that keeps what the plugin gave it
	{
		echo "pcm_type.x7mono { lib \"$plug\" }"
		echo "pcm.nullhw { type file slave.pcm { type null } file \"$A/mix.raw\" format \"raw\" }"
		perl -pe 's{hw:0,0}{nullhw}g' "$OVL/etc/asound.conf"
	} > "$A/mix.conf"
	# the override files: a missing one, one that names no PCM (so a
	# successful load says so by failing), and a valid stereo one
	printf 'pcm.!default {\n\ttype plug\n\tslave.pcm "x7-no-such-pcm"\n}\n' \
		> "$A/bad.conf"
	printf 'pcm.!default {\n\ttype plug\n\tslave.pcm "nullhw"\n}\n' \
		> "$A/stereo.conf"
	# a truncated one: what a failed redirect would have left behind
	printf 'pcm.!default {\n\ttype plug\n\tslave.pcm "nullhw"\n' \
		> "$A/broken.conf"
	perl -pi -e "s{/run/x7-asound\.conf}{$A/bad.conf}g" "$A/basebad.conf"
	perl -pi -e "s{/run/x7-asound\.conf}{$A/stereo.conf}g" "$A/basestereo.conf"
	perl -pi -e "s{/run/x7-asound\.conf}{$A/broken.conf}g" "$A/basebroken.conf"
	perl -pi -e "s{/run/x7-asound\.conf}{$A/missing.conf}g" "$A/base.conf" "$A/mix.conf"
	check "AUD/ALSA the shipped mono config parses: x7mono on the card, under default" \
		"$al" table "$OVL/etc/asound.conf"
	check "AUD/ALSA the mono device plays (L+R)/2 on both channels, sample for sample" \
		"$al" mix "$A/mix.conf" "$A/mix.raw"
	check "AUD/ALSA a missing runtime file leaves mono working" \
		"$al" open "$A/base.conf" ok
	check "AUD/ALSA 16-bit stereo at 48 kHz needs no conversion path" \
		"$al" pcm "$A/base.conf"
	check "AUD/ALSA a runtime override is actually loaded (bad slave fails)" \
		"$al" open "$A/basebad.conf" bad
	check "AUD/ALSA a stereo runtime override parses and opens" \
		"$al" open "$A/basestereo.conf" ok
	# not a regression: errors false only skips a missing file, so a
	# malformed one would cost all sound. The writers avoid that.
	check "AUD/ALSA a malformed runtime file drops the config (no fallback)" \
		"$al" broken "$A/basebroken.conf"
}

t_zram() {	# S41x7zram: 128 MiB default, config override and the clamps
	# (disksize is uncompressed capacity: RAM is used only as swap fills)
	new_env zram
	mkdir -p "$T/sys/block/zram0"
	: > "$T/sys/block/zram0/disksize"
	stub mkswap 'echo "mkswap $*" >> "$EV"'
	stub swapon 'echo "swapon $*" >> "$EV"'
	prep "$OVL/etc/init.d/S41x7zram" "$T/initd/S41x7zram"
	# the script sets up swap in the background: wait for its kmsg line
	zram_wait() {
		local i
		for i in 1 2 3 4 5 6 7 8 9 10; do
			[ -s "$T/dev/kmsg" ] && return 0
			sleep 0.1
		done
		return 1
	}
	zram_run() {	# zram_run <config-line> [ram-state]: reset, run, wait
		: > "$T/sys/block/zram0/disksize"
		: > "$T/dev/kmsg"
		printf '%s\n' "$1" > "$T/run/x7game.conf"
		printf '%s\n' "${2:-released}" > "$T/run/x7-ram.state"
		run "$T/initd/S41x7zram" start
		zram_wait
	}

	zram_run ''
	check "ZRAM no setting gives a 128 MiB disksize (134217728 bytes)" \
		[ "$(cat "$T/sys/block/zram0/disksize")" = 134217728 ]
	check "ZRAM the boot log says 128 MiB" \
		grep -q "zram swap on (128 MiB)" "$T/dev/kmsg"

	zram_run 'zram_mb=64'
	check "ZRAM a config value of 64 MiB is honoured" \
		[ "$(cat "$T/sys/block/zram0/disksize")" = 67108864 ]

	zram_run 'zram_mb=200'
	check "ZRAM a value over 128 is clamped to 128 MiB" \
		[ "$(cat "$T/sys/block/zram0/disksize")" = 134217728 ]

	zram_run 'zram_mb=16'
	check "ZRAM a value under 32 is clamped to 32 MiB" \
		[ "$(cat "$T/sys/block/zram0/disksize")" = 33554432 ]

	zram_run 'zram_mb=abc'
	check "ZRAM a bad value falls back to 128 MiB" \
		[ "$(cat "$T/sys/block/zram0/disksize")" = 134217728 ]

	# the AVP memory did not arrive: Linux only has the ~38 MiB it booted
	# with, so a 128 MiB swap would be larger than all RAM
	zram_run 'zram_mb=128' refused
	check "ZRAM refused AVP memory caps 128 MiB to 32 MiB" \
		[ "$(cat "$T/sys/block/zram0/disksize")" = 33554432 ]
	check "ZRAM the boot log says 32 MiB after a refusal" \
		grep -q "zram swap on (32 MiB)" "$T/dev/kmsg"

	zram_run 'zram_mb=64' none
	check "ZRAM no AVP driver caps 64 MiB to 32 MiB" \
		[ "$(cat "$T/sys/block/zram0/disksize")" = 33554432 ]

	zram_run 'zram_mb=128' released
	check "ZRAM released AVP memory allows the full 128 MiB" \
		[ "$(cat "$T/sys/block/zram0/disksize")" = 134217728 ]

	# no state file at all: no confirmed release, so keep the small size
	: > "$T/sys/block/zram0/disksize"
	: > "$T/dev/kmsg"
	printf 'zram_mb=128\n' > "$T/run/x7game.conf"
	rm -f "$T/run/x7-ram.state"
	run "$T/initd/S41x7zram" start
	zram_wait
	check "ZRAM a missing RAM state keeps 32 MiB" \
		[ "$(cat "$T/sys/block/zram0/disksize")" = 33554432 ]

	: > "$T/sys/block/zram0/disksize"
	: > "$T/dev/kmsg"
	printf 'zram_mb=0\n' > "$T/run/x7game.conf"
	run "$T/initd/S41x7zram" start
	check "ZRAM 0 leaves swap off (no disksize, no log)" \
		eval '[ ! -s "$T/sys/block/zram0/disksize" ] && [ ! -s "$T/dev/kmsg" ]'
}

# --- in files of their own ----------------------------------------------------
. "$HERE/launch-matrix.sh"	# t_launchmatrix
. "$HERE/launch-parts.sh"	# t_launchparts
. "$HERE/recovery.sh"	# t_recovery
. "$HERE/late.sh"	# t_late, t_settings, t_folders, t_updatelook

# --- run everything under each shell ------------------------------------------
# (the board files are pinned once: nothing here depends on the shell)
t_prepnames
t_boardfiles
t_dp_entry34
SHN=host
t_safemenu
for SHN in $SHELLS; do
	case $SHN in
	busybox) SHC="$BB sh" ;;
	# (a full path: the scripts run with only the stubs and tools on PATH)
	*) SHC=$(command -v "$SHN") || continue ;;
	esac
	echo "== $SHN =="
	# (X7BOOT_ONLY=t_usbnet: just that test, to work on it)
	if [ -n "${X7BOOT_ONLY:-}" ]; then
		"$X7BOOT_ONLY"
		continue
	fi
	for f in "$OVL"/etc/init.d/* "$OVL"/usr/sbin/* "$OVL"/usr/libexec/* "$OVL/usr/bin/x7-launch" "$OVL/usr/bin/x7-bench" \
		"$ROOT"/br2-external/board/r36sx/post-build.sh "$ROOT"/br2-external/board/r36sx/post-image.sh; do
		[ -f "$f" ] || continue
		head -n 1 "$f" | grep -q '^#!/bin/sh' || continue
		check "syntax ($SHN -n) ${f#"$ROOT"/}" $SHC -n "$f"
	done
	t_audio_mono
	t_zram
	t_alsa_conf
	t_sys1
	t_sys4
	t_sys3
	t_bootstate
	t_sys5
	t_keyscrub
	t_oldreports
	t_sys6
	t_sys9
	t_lostformat
	t_sys15
	t_sys16
	t_poff
	t_sys8
	t_sys13
	t_tries
	t_low1
	t_skip_higher
	t_bootlevel
	t_frontend_cont
	t_status_pair
	t_postbuild_remote
	t_low2
	t_sys11
	t_sys12
	t_sys14
	t_switchfail
	t_prevstuck
	t_goneback
	t_hw7
	t_sys10
	t_usbdefault
	t_childguard
	t_mountopts
	t_usbnet
	t_usbxfer
	t_cardstates
	t_cardlib
	t_remote_wake
	t_paddlog
	t_festart
	t_bootpage
	t_kexec
	t_ports
	t_ra_app
	t_launchmatrix
	t_launchparts
	t_late
	t_settings
	t_folders
	t_updatelook
	t_recovery
done
[ -n "$BB" ] || echo "note: no busybox here (set X7_BUSYBOX): dash stood in for BusyBox ash"

echo "== boot: $pass passed, $failn failed =="
exit $rc

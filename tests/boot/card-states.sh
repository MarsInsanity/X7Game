# The data card's state table (sourced by run-tests.sh, run by t_cardstates).
#
# X7DATA's state is spread over a mount, three files in /run (the guard
# x7-usb-transfer, the marker x7-data.dirty, the lock folder
# x7-datarepair.lock) and the gadget's drive. This runs every start state of
# those against every action of the scripts that change them, and compares
# what came out with card-states.expected, one line per run:
#
#   m1 g- d- l- xoff ok start => rc=0 m0 xon run{...} ev{...} log{...} out{...}
#
#   m   X7DATA mounted here (1) or not (0)
#   g   the guard: - none, old ("OLD exfat", left by a process that is gone),
#       pid (a pid alone), empty
#   d   the marker: - none, exfat, fat32, empty
#   l   the repair lock: - none, stale (its owner is gone), repair (a live
#       x7-datarepair), xfer (a live x7-usb-transfer)
#   x   the drive: off, on (the PC has it), ejected (the PC let it go)
#   then the card's condition (cs_cond) and the action
#   =>  the exit code, the mount and the drive afterwards, every file left in
#       /run with its contents, the commands run in their order, each with
#       <the guard|the repair lock's owner> as another program would have
#       seen them at that moment, the kernel log, and what was printed
#
# In contents and events: OLD the dead owner's pid, REPAIR and XFER the live
# holders', SELF the script's own, OTHER any other (none should be there).
# "then" goes on from what the run before it left, a start killed on the way:
# KILLED is its pid. "mounted?" is a look at the mount. A state that can't happen is run all the
# same; the list at the top of card-states.expected says of each state what
# it is, or "never" and why.
#
# The gadget is a stand-in here (its own steps are XFER-0 to XFER-18's).
# X7BOOT_CARD_OUT=<dir> also writes each shell's table there: a change meant
# to alter a row takes the new card-states.expected from it.
CS_EXPECT=$HERE/card-states.expected
CS_OLD=99999999		# above any pid the kernel gives out

# what a start state is on the console
cs_name() {	# cs_name <m> <g> <l> <x>
	local n
	if [ "$1" = 1 ] && [ "$4" != off ]; then
		n="never: mounted here with the drive out (start unmounts first, stop mounts last)"
	elif [ "$2" = - ] && [ "$4" != off ]; then
		n="never: the drive out with no guard (written before the drive, removed after it)"
	elif [ "$3" = xfer ]; then
		n="never: that owner holds the transfer lock too, so a second start or stop ends at 7 before this"
	elif [ "$2$4" = oldoff ] && [ "$1" = 1 ]; then
		n="a start killed between its guard and its unmount"
	elif [ "$2$4" = oldoff ]; then
		n="a stop or a start cut short, or a card that would not mount again"
	elif [ "$2$4" = oldon ]; then
		n="the PC has X7DATA"
	elif [ "$2$4" = oldejected ]; then
		n="the PC let X7DATA go"
	elif [ "$1" = 1 ]; then
		n="X7DATA is ours"
	else
		n="not mounted, nobody has it (a mount that failed)"
	fi
	case "$n:$3" in
	never*) ;;
	*:stale) n="$n; a killed repair's lock" ;;
	*:repair)
		if [ "$2" = - ]; then n="$n; a repair at work"
		else n="$n; for a moment: a repair that sees the guard and gives up"
		fi ;;
	esac
	echo "$n"
}

cs_env() {
	local f n
	new_env cardstates
	CS_LUN=$T/sys/kernel/config/usb_gadget/x7game2/functions/mass_storage.usb0/lun.0
	mkdir -p "$CS_LUN" "$T/sys/class/block/mmcblk0p4" "$T/proc/1" "$T/sys/class/udc/ci_hdrc.0"
	echo ci_hdrc.0 > "$T/sys/kernel/config/usb_gadget/x7game2/UDC"
	echo "not attached" > "$T/sys/class/udc/ci_hdrc.0/state"
	echo 179:4 > "$T/sys/class/block/mmcblk0p4/dev"
	echo "20 1 179:2 / / ro - squashfs /dev/root ro" > "$T/proc/1/mountinfo"
	export T EV SH="$SHC"
	prep "$OVL/usr/sbin/x7-usb-transfer" "$T/sbin/x7-usb-transfer"
	for f in "$T/sbin/x7-usb-transfer" "$T/sbin/x7-datarepair" "$T/initd/S05x7data" \
		"$T/libexec/x7-lock.sh" "$T/libexec/x7-data.sh"; do
		[ -f "$f" ] || continue
		# every kernel line kept, as the real one does; and the waits on
		# the stub by its path (BusyBox's shell has its own sleep)
		perl -pi -e 'BEGIN { $T = $ENV{T} }
			s{(?<!>)> \Q$T\E/dev/kmsg}{>> $T/dev/kmsg}g;
			s{^(\s*)sleep (?=\d)}{$1$T/stub/sleep };
			s{^CHILDMODE=.*}{CHILDMODE=$T/stub/childmode};
			s{^USBSHELL=.*}{USBSHELL=$T/stub/usbshell};
			s{^PROCS=.*}{PROCS=$T/proc};' "$f"
	done
	# every logging stand-in says who another program would think has the
	# card at that moment
	cat > "$T/look" <<EOF
g=-; l=-
if test -e "$T/run/x7-usb-transfer"; then g=; read -r g < "$T/run/x7-usb-transfer"; fi
if test -e "$T/run/x7-datarepair.lock"; then l=; { read -r l < "$T/run/x7-datarepair.lock/pid"; } 2>/dev/null; fi
ev() { echo "\$1 <\$g|\$l>" >> "$EV"; }
EOF
	n='. "$T/look"; '
	stub mountpoint "$n"'ev "mountpoint $*"
for a; do d=$a; done
while read -r l; do test "$l" = "$d" && exit 0; done < "$T/mounted"
exit 1'
	# (the words are BusyBox's, the console's mount and umount)
	stub mount "$n"'ev "mount $*"
if test -e "$T/c/mount"; then
	echo "mount: mounting /dev/mmcblk0p4 on /share failed: Invalid argument" >&2
	exit 1
fi
for a; do d=$a; done
test -e "$T/c/killed" || echo "$d" >> "$T/mounted"
if test -e "$T/c/killed" || test -e "$T/c/killedlate"; then
	# the transfer that asked for it, and the part of it that waits here
	read -r p < "$T/run/x7-usb-transfer.lock/pid"
	kill -9 "$p" $PPID
fi
exit 0'
	stub umount "$n"'ev "umount $*"
if test -e "$T/c/busy"; then
	echo "umount: can\047t unmount /share: Device or resource busy" >&2
	exit 1
fi
echo "$T/boot" > "$T/mounted"'
	stub sync "$n"'ev sync'
	stub sleep "$n"'ev "sleep $*"'
	stub fsck.exfat "$n"'ev "fsck.exfat $*"
read -r r < "$T/c/fsck" && exit "$r"
exit 0'
	stub fsck.fat "$n"'ev "fsck.fat $*"
read -r r < "$T/c/fsck" && exit "$r"
exit 0'
	stub mkfs.exfat "$n"'ev "mkfs.exfat $*"
test -e "$T/c/mkfs" && exit 1
test -e "$T/c/lost" || : > "$T/made"
exit 0'
	stub childmode 'test -e "$T/c/child"'
	stub usbshell "$n"'ev "usb-shell $*"'
	stub x7-say-stub 'echo "say $*" >> "$EV"'
	rm -f "$T/sbin/x7-datapart"
	{
		printf '#!/bin/sh\nT=%s\nEV=%s\n%s\n' "$T" "$EV" "$n"
		cat <<'EOF'
ev "datapart $1"
case "$1" in
probe)
	c=0
	test -e "$T/probe.calls" && read -r c < "$T/probe.calls"
	c=$((c + 1))
	echo $c > "$T/probe.calls"
	if test -e "$T/c/probe"; then
		read -r at < "$T/c/probe"
		case "$at" in "$c"|all) exit 1 ;; esac
	fi
	card_sectors=4000000 data_sectors=1902848 too_small=0 entry1=ok entry2=ours
	entry2_sectors=1902848 fs=exfat fs_sectors=1902848 dirty=0
	test -e "$T/c/card" && . "$T/c/card"
	test -e "$T/made" && fs=exfat dirty=0
	for k in card_sectors data_sectors too_small entry1 entry2 entry2_sectors fs fs_sectors dirty; do
		eval "echo $k=\$$k"
	done ;;
*)	test ! -e "$T/c/entry" ;;
esac
EOF
	} > "$T/sbin/x7-datapart"
	{
		printf '#!/bin/sh\nT=%s\nEV=%s\nLUN=%s\n%s\n' "$T" "$EV" "$CS_LUN" "$n"
		cat <<'EOF'
read -r s < "$T/gadget"
case "$1" in
storage-state) echo "$s" ;;
storage-on)
	ev "drive on $2"
	if test -e "$T/c/refuse"; then
		# (refused, and the gadget's own way back: off, or stuck)
		read -r s < "$T/c/refuse"
		echo "$s" > "$T/gadget"
		exit 1
	fi
	echo on > "$T/gadget"
	echo "$2" > "$LUN/file" ;;
storage-off)
	ev "drive off"
	test -e "$T/c/stuck" && exit 1
	echo off > "$T/gadget"
	echo > "$LUN/file" ;;
esac
EOF
	} > "$T/sbin/x7-usb-gadget"
	chmod +x "$T/sbin/x7-datapart" "$T/sbin/x7-usb-gadget"
	# the live owners: a shell script by that name each, waiting on a pipe
	mkfifo "$T/hold"
	mkdir -p "$T/lockholder"
	for f in x7-datarepair x7-usb-transfer; do
		printf 'read -r x < "%s"\n' "$T/hold" > "$T/lockholder/$f"
	done
	/bin/sh "$T/lockholder/x7-datarepair" &
	CS_REPAIR=$!
	/bin/sh "$T/lockholder/x7-usb-transfer" &
	CS_XFER=$!
	# the folders of X7DATA, there from the first mount on
	while read -r f; do
		case $f in ''|\#*) ;; *) mkdir -p "$T/share/$f" ;; esac
	done < "$T/usrshare/x7game/data-folders.txt"
	: > "$T/share/README.txt"
	head -c 512 /dev/zero > "$T/dev/mmcblk0p4"
	cs_full_build
}

# a /run that takes a file's name but not its content, as a full one does:
# every write to a file in it fails (preloaded into the script)
cs_full_build() {
	CS_FULL=$WORK/fullrun.so
	[ -e "$CS_FULL" ] || gcc -shared -fPIC -O2 -x c -o "$CS_FULL" - <<'EOF'
#define _GNU_SOURCE
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/syscall.h>
#include <sys/uio.h>
#include <unistd.h>

static int full(int fd)
{
	const char *dir = getenv("X7_TEST_FULL");
	char link[64], to[4096];
	ssize_t n;

	if (!dir)
		return 0;
	snprintf(link, sizeof(link), "/proc/self/fd/%d", fd);
	n = readlink(link, to, sizeof(to) - 1);
	if (n <= 0)
		return 0;
	to[n] = 0;
	return !strncmp(to, dir, strlen(dir));
}

ssize_t write(int fd, const void *buf, size_t n)
{
	if (n && full(fd)) {
		errno = ENOSPC;
		return -1;
	}
	return syscall(SYS_write, fd, buf, n);
}

ssize_t writev(int fd, const struct iovec *v, int n)
{
	if (full(fd)) {
		errno = ENOSPC;
		return -1;
	}
	return syscall(SYS_writev, fd, v, n);
}
EOF
}

# the card's condition: files the stand-ins look at (joined with +)
cs_cond() {
	local c
	rm -rf "$T/c" "$T/proc/42"
	mkdir "$T/c"
	echo 0 > "$T/c/fsck"
	for c in ${1//+/ }; do
		case $c in
		ok) ;;
		dirty)		echo dirty=1 >> "$T/c/card" ;;	# not closed cleanly
		problems)	echo 4 > "$T/c/fsck" ;;	# what the check finds
		repaired)	echo 1 > "$T/c/fsck" ;;
		slow)		echo 124 > "$T/c/fsck" ;;	# (timeout's own exit)
		notool)		: > "$T/c/notool" ;;	# no fsck.exfat
		fat32|none|ntfs|unknown) echo "fs=$c" >> "$T/c/card" ;;
		absent|other)	echo "entry2=$c" >> "$T/c/card" ;;
		short)		echo entry2_sectors=1900000 >> "$T/c/card" ;;
		small)		echo too_small=1 >> "$T/c/card" ;;
		table)		echo entry1=bad >> "$T/c/card" ;;
		probe1)		echo 1 > "$T/c/probe" ;;	# the first look at the card fails
		probe2)		echo 2 > "$T/c/probe" ;;
		unreadable)	echo all > "$T/c/probe" ;;
		nomount)	: > "$T/c/mount" ;;	# it does not mount
		nomkfs)		: > "$T/c/mkfs" ;;
		lost)		: > "$T/c/lost" ;;	# it takes what is written and keeps none of it
		noentry)	: > "$T/c/entry" ;;
		nopart)		: > "$T/c/nopart" ;;	# no /dev/mmcblk0p4
		busy)		: > "$T/c/busy" ;;	# a file open on it
		elsewhere)	# mounted in an app's sandbox too
			mkdir -p "$T/proc/42"
			echo "36 35 179:4 / /share rw,noatime - exfat /dev/mmcblk0p4 rw" > "$T/proc/42/mountinfo" ;;
		refused)	echo off > "$T/c/refuse" ;;	# the controller won't have the drive
		halfway)	echo ejected > "$T/c/refuse" ;;	# ...and it can't be taken back
		stuck)		: > "$T/c/stuck" ;;	# the drive can't be taken back
		child)		: > "$T/c/child" ;;
		full)		: > "$T/c/full" ;;	# no room left in /run
		killed|killedlate) : > "$T/c/$c" ;;	# before, or just after, it is mounted back
		*)		bad "CARD no such condition: $c" ;;
		esac
	done
}

cs_files() {	# every file in /run and what it holds
	local f v s= LC_ALL=C
	for f in "$T"/run/* "$T"/run/*/*; do
		[ -f "$f" ] || { [ -d "$f" ] && [ ! -e "$f/pid" ] && s="$s ${f#"$T/run/"}/"; continue; }
		v=
		[ -s "$f" ] && v=$(<"$f")
		s="$s ${f#"$T/run/"}=\"${v//$'\n'/; }\""
	done
	printf '%s' "${s# }"
}

cs_lines() {	# cs_lines <file>: its lines on one
	local v=
	[ -s "$1" ] && v=$(<"$1")
	printf '%s' "${v//$'\n'/; }"
}

cs_pid() {	# cs_pid <pid> <name>: that pid by its name in $line
	line=${line//"<$1 "/"<$2 "}
	line=${line//"<$1|"/"<$2|"}
	line=${line//"|$1>"/"|$2>"}
	line=${line//"=\"$1 "/"=\"$2 "}
	line=${line//"=\"$1\""/"=\"$2\""}
	line=${line//".old.$1;"/".old.$2;"}
	line=${line//".old.$1}"/".old.$2}"}
}

cs_set() {	# cs_set <m> <g> <d> <l> <x>: that start state
	local m=$1 g=$2 d=$3 l=$4 x=$5
	rm -rf "$T/run"
	mkdir "$T/run"
	echo "$T/boot" > "$T/mounted"
	[ "$m" = 1 ] && echo "$T/share" >> "$T/mounted"
	case $g in
	old) echo "$CS_OLD exfat" > "$T/run/x7-usb-transfer" ;;
	pid) echo "$CS_OLD" > "$T/run/x7-usb-transfer" ;;
	empty) : > "$T/run/x7-usb-transfer" ;;
	esac
	case $d in
	-) ;;
	empty) : > "$T/run/x7-data.dirty" ;;
	*) echo "$d" > "$T/run/x7-data.dirty" ;;
	esac
	[ "$l" = - ] || mkdir "$T/run/x7-datarepair.lock"
	case $l in
	stale) echo "$CS_OLD" > "$T/run/x7-datarepair.lock/pid" ;;
	repair) echo "$CS_REPAIR" > "$T/run/x7-datarepair.lock/pid" ;;
	xfer) echo "$CS_XFER" > "$T/run/x7-datarepair.lock/pid" ;;
	esac
	echo "$x" > "$T/gadget"
	if [ "$x" = on ]; then echo "$T/dev/mmcblk0p4" > "$CS_LUN/file"
	else echo > "$CS_LUN/file"
	fi
}

# cs_row <m> <g> <d> <l> <x> <condition> <action>, or
# cs_row then <condition> <action>: on what the last one left
cs_row() {
	local c r after=0 name line p killed= pre=()
	if [ "$1" = then ]; then
		name="  then"
		killed=$CS_KILLED
		shift
	else
		name="m$1 g$2 d$3 l$4 x$5"
		cs_set "$1" "$2" "$3" "$4" "$5"
		shift 5
	fi
	c=$1
	shift
	rm -f "$T/probe.calls" "$T/made"
	[ "$c" = "$CS_COND" ] || cs_cond "$c"
	CS_COND=$c
	[ -e "$T/c/nopart" ] && mv "$T/dev/mmcblk0p4" "$T/dev/mmcblk0p4.off"
	[ -e "$T/c/notool" ] && mv "$T/stub/fsck.exfat" "$T/stub/fsck.exfat.off"
	: > "$EV"
	: > "$T/dev/kmsg"
	case $1 in
	S05-*) set -- "$T/initd/S05x7data" "${1#S05-}" "$1" ;;
	x7-datarepair) set -- "$T/sbin/x7-datarepair" "" "$1" ;;
	unplugged)
		# Charge only on, the cable out for long
		: > "$T/run/x7-usb-charge"
		echo 1 > "$T/run/x7-usb-bound"
		set -- "$T/sbin/x7-usb-transfer" unplugged unplugged ;;
	stop-final) set -- "$T/sbin/x7-usb-transfer" "stop final" "$1" ;;
	*) set -- "$T/sbin/x7-usb-transfer" "$1" "$1" ;;
	esac
	[ -e "$T/c/full" ] && pre=(LD_PRELOAD="$CS_FULL" X7_TEST_FULL="$T/run/")
	# shellcheck disable=SC2086
	env -i PATH="$T/stub:$T/real" HOME="$T" "${pre[@]}" $SHC "$1" $2 > "$T/out" 2> "$T/err" &
	p=$!	# (env and the shell are one process: the script's own $$)
	wait "$p" 2> /dev/null
	r=$?
	[ -n "$killed" ] || CS_KILLED=$p
	[ -e "$T/c/nopart" ] && mv "$T/dev/mmcblk0p4.off" "$T/dev/mmcblk0p4"
	[ -e "$T/c/notool" ] && mv "$T/stub/fsck.exfat.off" "$T/stub/fsck.exfat"
	[[ $(<"$T/mounted") == *"$T/share"* ]] && after=1
	line="$name $c $3 => rc=$r m$after x$(<"$T/gadget") run{$(cs_files)} ev{$(cs_lines "$EV")}"
	line="$line log{$(cs_lines "$T/dev/kmsg")} out{$(cs_lines "$T/out")}"
	# (each shell has its own words for a write that failed)
	[ -e "$T/c/full" ] && : > "$T/err"
	[ -s "$T/err" ] && line="$line stderr{$(cs_lines "$T/err")}"
	cs_pid "$p" SELF
	[ -n "$killed" ] && cs_pid "$killed" KILLED
	printf '%s\n' "$line"
}

# the other pids by name, the work folder away, the long commands short (the mount
# options in full once: any other set shows as it is)
cs_clean() {	# cs_clean <table>
	sed -E -e "s#$T##g" \
		-e "s/([<|\"])$CS_OLD\\b/\\1OLD/g; s/([<|\"])$CS_REPAIR\\b/\\1REPAIR/g; s/([<|\"])$CS_XFER\\b/\\1XFER/g" \
		-e 's/\.old\.[0-9]+/.old.OTHER/g' \
		-e 's/<[0-9]+([ |])/<OTHER\1/g; s/\|[0-9]+>/|OTHER>/g' \
		-e 's/(x7-usb-transfer|lock\/pid)="[0-9]+/\1="OTHER/g' \
		-e 's#mountpoint -q /share <#mounted? <#g' \
		-e 's#mount -t exfat -o rw,noatime,iocharset=utf8,gid=1000,dmask=0007,fmask=0007 /dev/mmcblk0p4 /share#mount:exfat#g' \
		-e 's#mount -t vfat -o rw,noatime,utf8,gid=1000,umask=0007,flush /dev/mmcblk0p4 /share#mount:vfat#g' \
		"$1"
}

CS_ACTIONS="start stop stop-final mount unplugged x7-datarepair S05-mount"

cs_table() {
	local m g d l x a c
	CS_COND=
	echo "# what each start state is (d, the marker, goes with any of them)"
	for m in 1 0; do for g in - old; do for l in - stale repair xfer; do for x in off on ejected; do
		echo "state m$m g$g l$l x$x: $(cs_name $m $g $l $x)"
	done; done; done; done
	echo "# every start state, a card in order"
	for m in 1 0; do for g in - old; do for d in - exfat; do for l in - stale repair xfer; do
		for x in off on ejected; do for a in $CS_ACTIONS; do
			cs_row $m $g $d $l $x ok "$a"
		done; done
	done; done; done; done
	echo "# contents that name less, or something else"
	for g in pid empty; do for c in ok unreadable nomount unreadable+nomount; do
		for a in stop stop-final; do cs_row 0 $g - - off $c "$a"; done
	done; done
	for d in empty fat32; do for c in ok fat32; do
		for a in x7-datarepair stop S05-mount; do cs_row 0 - $d - off $c "$a"; done
	done; done
	echo "# X7DATA ours: a start, or a repair, on a card that is not in order"
	for d in - exfat; do
		for c in dirty dirty+problems dirty+slow dirty+notool dirty+fat32 fat32 none \
			dirty+problems+nomount probe1 probe2 probe2+nomount nomount busy \
			elsewhere elsewhere+nomount refused refused+nomount halfway stuck child nopart; do
			cs_row 1 - $d - off $c start
		done
		for c in dirty+repaired dirty+problems fat32 fat32+repaired fat32+problems none unreadable \
			nomount repaired+nomount busy; do
			cs_row 1 - $d - off $c x7-datarepair
		done
	done
	echo "# a start killed while X7DATA is mounted back, and what finds it"
	for c in elsewhere probe2 refused dirty+problems; do for a in killed killedlate; do
		cs_row 1 - - - off $c+$a start
		x=ok
		[ $c = dirty+problems ] && x=$c
		cs_row then $x status
		cs_row then $x stop
	done; done
	echo "# no room left in /run"
	for c in full full+probe2 full+refused full+elsewhere; do
		cs_row 1 - - - off $c start
		cs_row then ok status
		cs_row then ok stop
	done
	for c in full full+nomount; do cs_row 0 old - - on $c stop; done
	cs_row 1 - - - off full x7-datarepair
	cs_row 0 - - - off full S05-mount
	echo "# the PC has or had it, or a stop was cut short: a stop on such a card"
	for x in on ejected off; do
		for c in dirty dirty+problems dirty+slow dirty+notool dirty+fat32 fat32 none unreadable probe1 \
			nomount dirty+nomount dirty+problems+nomount probe1+nomount fat32+nomount \
			dirty+fat32+nomount stuck nopart; do
			for a in stop stop-final; do cs_row 0 old - - $x $c $a; done
		done
	done
	echo "# not mounted, nobody has it: every way back on such a card"
	for c in dirty dirty+problems fat32 none unknown unreadable probe1 probe2 nomount \
		dirty+problems+nomount repaired+nomount nopart; do
		for a in stop stop-final mount x7-datarepair S05-mount; do
			cs_row 0 - exfat - off $c $a
		done
	done
	echo "# power-on"
	for d in - fat32; do
		for c in ok dirty dirty+fat32 nomount dirty+nomount unreadable small table other none ntfs unknown \
			none+absent none+absent+nomkfs none+absent+lost none+absent+noentry none+absent+nomount \
			dirty+none+absent absent absent+noentry fat32+absent short short+noentry \
			dirty+short nopart; do
			cs_row 0 - $d - off $c S05-start
		done
	done
	echo "# the frontend's tries to mount what the power-on could not: its reason stays"
	for c in none+absent+lost ntfs; do
		cs_row 0 - - - off $c S05-start
		cs_row then $c mount
	done
	cs_row then ok mount
}

t_cardstates() {
	local n
	cs_env
	cs_table > "$T/table.raw"
	kill "$CS_REPAIR" "$CS_XFER" 2> /dev/null
	wait "$CS_REPAIR" "$CS_XFER" 2> /dev/null
	cs_clean "$T/table.raw" > "$T/table"
	if [ -n "${X7BOOT_CARD_OUT:-}" ]; then
		mkdir -p "$X7BOOT_CARD_OUT"
		cp "$T/table" "$X7BOOT_CARD_OUT/card-states.$SHN"
	fi
	n=$(grep -c ' => ' "$T/table")
	if cmp -s "$CS_EXPECT" "$T/table"; then
		ok "CARD $n runs over the start states come out as card-states.expected says"
	else
		bad "CARD the state table differs from card-states.expected ($n runs):"
		diff "$CS_EXPECT" "$T/table" | cut -c 1-700 | head -n 40
	fi
	# whatever the table says, these hold in every row of it
	check "CARD the guard and the lock never name a process that is none of ours" \
		eval '! grep -q OTHER "$T/table"'
	check "CARD never mounted here while the PC has the drive" \
		eval '! grep " => " "$T/table" | grep -vE "^m1 g[^ ]* d[^ ]* l[^ ]* x(on|ejected) " | grep -qE " => rc=[0-9]+ m1 xon "'
	check "CARD the drive is only given out with the guard there and the lock held, after an unmount" \
		eval '! grep "drive on" "$T/table" | grep -qvE "umount .*drive on /dev/mmcblk0p4 <SELF exfat\|SELF>|umount .*drive on /dev/mmcblk0p4 <SELF fat32\|SELF>"'
	check "CARD nothing but a first start on an empty card formats" \
		eval '! grep "ev{[^}]*mkfs" "$T/table" | grep -qvE "^m0 g- d[^ ]* l- xoff [a-z0-9+]*none\+absent[a-z0-9+]* S05-start "'
	check "CARD only x7-datarepair runs a check that writes" \
		eval '! grep -E "fsck.exfat -y|fsck.fat " "$T/table" | grep -qv " x7-datarepair => "'
}

# x7-data.sh missing, or only a part of it there: X7DATA is not mounted, not
# checked, not formatted and not given to the PC; the start goes on; and
# power-off still closes a card that is mounted.
t_cardlib() {
	local lib how n
	cs_env
	kill "$CS_REPAIR" "$CS_XFER" 2> /dev/null
	wait "$CS_REPAIR" "$CS_XFER" 2> /dev/null
	lib=$T/libexec/x7-data.sh
	check "CARDLIB x7-data.sh is executable in the source tree (as x7-lock.sh: the image check wants it)" \
		[ -x "$OVL/usr/libexec/x7-data.sh" ]
	# its mount is a subshell: what it sets and its exit stay in it, and
	# the caller's own EXIT trap (which gives the locks back) runs once,
	# at the caller's end
	rm -rf "$T/run"
	mkdir "$T/run"
	echo "$T/boot" > "$T/mounted"
	cs_cond ok
	env -i PATH="$T/stub:$T/real" $SHC -c '
		. "$1"
		trap "echo trap" EXIT
		fs=mine probe=mine d=mine
		x7_data_mount
		echo "after $fs $probe $d"' x "$lib" > "$T/out" 2>&1
	check "CARDLIB x7_data_mount leaves the caller's variables and EXIT trap alone" \
		eval '[ "$(cs_lines "$T/out")" = "after mine mine mine; trap" ] && grep -qx "$T/share" "$T/mounted"'
	# "mine" is for the guard this process wrote, and no reason to mount
	# what the gadget shows the PC
	cs_mine() {	# cs_mine <the guard's pid, or self> <the drive's partition>
		rm -rf "$T/run"
		mkdir "$T/run"
		echo "$T/boot" > "$T/mounted"
		echo "$2" > "$CS_LUN/file"
		env -i PATH="$T/stub:$T/real" $SHC -c '
			. "$1"
			test "$2" = self && set -- "$1" $$
			echo "$2 exfat" > "$GUARD"
			x7_data_mount	# (without the word: never)
			x7_data_mount mine
			read -r p f < "$GUARD"
			test "$p $f" = "$2 exfat" && echo kept' x "$lib" "$1" > "$T/out" 2>&1
		echo "$(grep -cx "$T/share" "$T/mounted") $(cs_lines "$T/out")"
	}
	check "CARDLIB a mount under one's own guard works, and leaves the guard" [ "$(cs_mine self "")" = "1 kept" ]
	check "CARDLIB ...under another's it does not" [ "$(cs_mine $CS_OLD "")" = "0 kept" ]
	check "CARDLIB ...nor under one's own with the drive on the PC" \
		[ "$(cs_mine self "$T/dev/mmcblk0p4")" = "0 kept" ]
	echo > "$CS_LUN/file"
	cp "$lib" "$T/lib.whole"
	n=$(grep -n '^x7_data_mount()' "$T/lib.whole" | cut -d: -f1)
	for how in missing half "without its end"; do
		case $how in
		missing) rm -f "$lib" ;;
		half) head -n $((n + 4)) "$T/lib.whole" > "$lib" ;;
		*) grep -v '^X7DATA_LIB=' "$T/lib.whole" > "$lib" ;;
		esac
		CS_COND=
		{
			cs_row 0 - - - off ok S05-start
			cs_row 0 - - - off none+absent S05-start
			cs_row 0 - exfat - off ok S05-mount
			cs_row 0 - exfat - off ok x7-datarepair
			cs_row 1 - exfat - off ok x7-datarepair
			cs_row 1 - - - off ok start
			cs_row 0 - - - off ok mount
			cs_row 0 old - - off ok stop
			cs_row 0 old - - on ok stop
			cs_row 0 old - - on ok stop-final
		} > "$T/table.raw"
		cs_clean "$T/table.raw" > "$T/table"
		check "CARDLIB $how: no mount, unmount, check, format or export by anything" \
			eval '[ "$(grep -c " ev{} " "$T/table")" = 10 ]'
		check "CARDLIB $how: the guard and the marker stay as they were, no lock is left" \
			eval '[ "$(grep -c "run{[^}]*x7-usb-transfer=\"OLD exfat\"" "$T/table")" = 3 ] &&
			[ "$(grep -c "run{x7-data.dirty=\"exfat\"" "$T/table")" = 3 ] && ! grep -q "\.lock" "$T/table"'
		if [ "$how" != half ]; then
			# (half a file ends the script where it is read)
			check "CARDLIB $how: the start goes on (exit 0) and says why there is no X7DATA" \
				eval '[ "$(grep -c " S05-[a-z]* => rc=0 m0 .*x7-data.state=\"the system is incomplete .*log{<3>x7game: the system is incomplete" "$T/table")" = 3 ]'
			check "CARDLIB $how: the repair could not run (3), Transfer files did nothing (7)" \
				eval '[ "$(grep -c " x7-datarepair => rc=3 .*out{The system is incomplete (/libexec/x7-data.sh is missing)" "$T/table")" = 2 ] &&
				[ "$(grep -cE " (start|mount|stop|stop-final) => rc=7 .*x7-data.sh is missing: X7DATA left alone" "$T/table")" = 5 ]'
		else
			# whatever it is asked, status and charge too, and with
			# no line of X7DATA's state
			{
				cs_row 0 old - - on ok status
				cs_row 1 - - - off ok charge
			} > "$T/table.raw"
			cs_clean "$T/table.raw" >> "$T/table"
			check "CARDLIB $how: every script ends there with exit 2, nothing done, nothing said" \
				eval '[ "$(grep -c " => rc=2 .* ev{} log{} out{} stderr{" "$T/table")" = 12 ] &&
				! grep -q "x7-data.state\|x7-usb-charge" "$T/table"'
		fi
		cs_row 1 - - - off ok S05-stop > "$T/table.raw"
		check "CARDLIB $how: power-off still closes X7DATA" \
			eval 'cs_clean "$T/table.raw" | grep -qE "=> rc=0 m0 .*umount /share"'
	done
}

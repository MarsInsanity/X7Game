#!/bin/sh
# The test app root-tests.sh runs inside x7-sandbox. It is copied onto the
# test card as apps/probe/run.sh (the card's mount options make it
# executable; this file needs no execute bit). One result per line:
# "R ok <name>" or "R FAIL <name>".
#   run.sh <mode> <test dir> <a pid outside the box> <the app's uid>
mode=$1
T=$2
outpid=$3
uid=$4
share=${X7_APP_DIR%/apps/*}
boot=$T/boot
run=$T/run

t() {	# t <name> <command...>: must succeed
	name=$1
	shift
	if "$@" > /dev/null 2>&1; then echo "R ok $name"; else echo "R FAIL $name"; fi
}
n() {	# n <name> <command...>: must fail
	name=$1
	shift
	if "$@" > /dev/null 2>&1; then echo "R FAIL $name"; else echo "R ok $name"; fi
}
is() {	# is <name> <got> <want>
	if [ "$2" = "$3" ]; then
		echo "R ok $1"
	else
		echo "R FAIL $1 (got '$2', want '$3')"
	fi
}
words() { ls -A "$1" 2> /dev/null | sort | tr '\n' ' '; }

case $mode in
all)
	# who the app is
	is "uid" "$(id -u)" "$uid"
	is "gid" "$(id -g)" "$uid"
	is "groups" "$(id -G)" "$uid"
	is "oom_score_adj" "$(cat /proc/self/oom_score_adj)" 1000
	st=$(cat /proc/self/status)
	for l in "Uid:	$uid	$uid	$uid	$uid" "Gid:	$uid	$uid	$uid	$uid" \
		"CapInh:	0000000000000000" "CapPrm:	0000000000000000" \
		"CapEff:	0000000000000000" "CapAmb:	0000000000000000" \
		"NoNewPrivs:	1"; do
		t "status: ${l%%:*}" sh -c "printf '%s\n' \"\$1\" | grep -qxF \"\$2\"" - "$st" "$l"
	done
	# what it was given: exactly this environment
	is "environment" "$(tr '\0' '\n' < /proc/$$/environ | sort | tr '\n' ' ')" \
		"HOME=$share/appdata/probe LANG=pt_BR.UTF-8 PATH=/usr/bin:/bin TMPDIR=/tmp X7_APP_AREAS=games:ro,saves:rw X7_APP_DIR=$share/apps/probe X7_APP_ID=probe X7_UI=/usr/bin/x7ui "
	is "cwd is the data folder" "$(pwd)" "$share/appdata/probe"
	# the covers
	n "see /boot's files" test -e "$boot/x7game/security"
	is "/boot is empty" "$(words "$boot")" ""
	n "write /boot" touch "$boot/x"
	is "/run is empty" "$(words "$run")" ""
	n "write /run" touch "$run/x"
	n "see the console's /tmp" test -e /tmp/x7sb-host-marker
	t "write /tmp" touch /tmp/mine
	# the card
	is "the card shows only what was granted" "$(words "$share")" "appdata apps roms saves "
	is "one app folder" "$(words "$share/apps")" "probe "
	is "one data folder" "$(words "$share/appdata")" "probe "
	n "see /share/system" test -e "$share/system/secret"
	n "write the card's top" touch "$share/x"
	t "write home" sh -c 'echo x > "$HOME/f" && mkdir -p "$HOME/d/e" && echo y > "$HOME/d/e/g"'
	n "write its own folder" touch "$X7_APP_DIR/x"
	n "change its own entry" sh -c 'echo >> "$X7_APP_DIR/run.sh"'
	t "read games (ro)" cat "$share/roms/nes/game.nes"
	n "write games (ro)" touch "$share/roms/new"
	n "change a game (ro)" sh -c "echo >> '$share/roms/nes/game.nes'"
	n "delete a game (ro)" rm -f "$share/roms/nes/game.nes"
	t "write saves (rw)" sh -c "echo s > '$share/saves/s.srm'"
	n "see music (not granted)" test -e "$share/music"
	# devices
	is "/dev holds only the basics" "$(words /dev)" \
		"fd full null random shm stderr stdin stdout tty urandom zero "
	n "open /dev/tty (no terminal)" sh -c ': > /dev/tty'
	t "write /dev/null" sh -c 'echo > /dev/null'
	t "read /dev/urandom" head -c 4 /dev/urandom
	n "mknod" mknod /tmp/node c 1 3
	n "write /dev" touch /dev/x
	t "write /dev/shm" touch /dev/shm/x
	# processes, signals, privileges
	t "process 1 is x7-sandbox" sh -c 'tr "\0" "\n" < /proc/1/cmdline | head -n 1 | grep -q "x7-sandbox\$"'
	is "its own pid (process 2 of the box)" "$$" 2
	n "read process 1's environment" cat /proc/1/environ
	n "see the outside pid" test -d "/proc/$outpid"
	n "signal the outside pid" kill -0 "$outpid"
	kill -9 -1 2> /dev/null	# every process it can reach (builtin: not itself)
	n "mount" mount -t tmpfs none /tmp
	n "unmount a cover" umount "$boot"
	n "sudo (setuid)" sudo -n true
	is "network: only lo" "$(awk 'NR > 2 { sub(":", "", $1); print $1 }' /proc/net/dev | tr '\n' ' ')" "lo "
	# the last /sys mount is the one on top
	is "/sys is read-only" "$(awk '$2 == "/sys" { split($4, o, ","); m = o[1] } END { print m }' /proc/self/mounts)" ro
	n "write /sys" sh -c 'echo 1 > /sys/kernel/uevent_helper'
	is "the console's mounts below /sys are out of reach" \
		"$(words /sys/fs/cgroup)$(words /sys/kernel/config)$(words /sys/kernel/debug)" ""
	echo "R done"
	;;
devices)
	echo "R input $(words /dev/input)"
	t "fb0 is a char device" test -c /dev/fb0
	is "fb0 owner and mode" "$(stat -c %u:%g:%a /dev/fb0)" "$uid:$uid:600"
	t "write fb0" sh -c 'echo > /dev/fb0'
	t "pcm node" test -c /dev/snd/pcmC0D0p
	# The control node comes with audio now (alsa-lib's hw open needs it
	# before it opens the pcm), but audio alone is not the settings
	# permission: the box's filter refuses the control's writes and state
	# changes (EPERM, rc=1) and lets the reads and asks through (the
	# stand-in node says ENOTTY, rc=2)
	t "the control node (the sound needs it to open)" test -c /dev/snd/controlC0
	is "the control: a write is refused by the box" \
		"$("$share/apps/probe/ctlprobe" write 2>/dev/null; echo rc=$?)" "rc=1"
	is "the control: a lock is refused" \
		"$("$share/apps/probe/ctlprobe" lock 2>/dev/null; echo rc=$?)" "rc=1"
	is "the control: a read reaches the driver" \
		"$("$share/apps/probe/ctlprobe" read 2>/dev/null; echo rc=$?)" "rc=2"
	is "the control: the subdevice ask reaches the driver" \
		"$("$share/apps/probe/ctlprobe" prefer 2>/dev/null; echo rc=$?)" "rc=2"
	is "the control: a pcm ioctl is not the filter's" \
		"$("$share/apps/probe/ctlprobe" pcm 2>/dev/null; echo rc=$?)" "rc=2"
	n "a non-pad input node" test -e /dev/input/event99
	echo "R done"
	;;
settings)
	is "/run has only the request file" "$(words "$run")" "x7-display.req "
	is "X7_DISPLAY_REQ" "$X7_DISPLAY_REQ" "$run/x7-display.req"
	n "make a file in /run" touch "$run/other"
	t "mixer node (settings)" test -c /dev/snd/controlC0
	# settings grants the volume: the box is not under the sound's
	# read-only filter, so the write goes to the driver (the stand-in
	# node says ENOTTY, rc=2, not the filter's rc=1)
	is "the control: settings may write" \
		"$("$share/apps/probe/ctlprobe" write 2>/dev/null; echo rc=$?)" "rc=2"
	is "the control: a lock is not the filter's either" \
		"$("$share/apps/probe/ctlprobe" lock 2>/dev/null; echo rc=$?)" "rc=2"
	n "pcm node (no audio)" test -e /dev/snd/pcmC0D0p
	printf 'dim_after_s=0\nbrightness=77\noff_after_s=5\n' > "$X7_DISPLAY_REQ"
	sleep 0.5
	printf 'brightness=5\n' > "$X7_DISPLAY_REQ"
	sleep 0.5
	# read, never emptied (an empty-by-truncate could be held up by a
	# lease the app takes on its own file)
	is "the request file is left as written" "$(cat "$X7_DISPLAY_REQ")" "brightness=5"
	echo "R done"
	;;
mixer)
	# --audio --settings: the control node must be there once (a second
	# mknod of it would fail with EEXIST and stop the start) and writable:
	# the settings permission owns the volume, so the box is not under
	# the sound's read-only filter
	t "the sound card" test -c /dev/snd/pcmC0D0p
	t "the control node (once)" test -c /dev/snd/controlC0
	is "the control: settings may write" \
		"$("$share/apps/probe/ctlprobe" write 2>/dev/null; echo rc=$?)" "rc=2"
	is "the control: a read reaches the driver" \
		"$("$share/apps/probe/ctlprobe" read 2>/dev/null; echo rc=$?)" "rc=2"
	is "the control: a lock is not the filter's either" \
		"$("$share/apps/probe/ctlprobe" lock 2>/dev/null; echo rc=$?)" "rc=2"
	printf 'brightness=77\n' > "$X7_DISPLAY_REQ"
	sleep 0.5
	echo "R done"
	;;
spin)
	# one request, then quiet: process 1 must go back to sleep
	printf 'brightness=60\n' > "$X7_DISPLAY_REQ"
	echo ready > "$HOME/ready"
	sleep 3
	echo "R done"
	;;
active)
	# active=1 at most once a second; brightness needs "settings"
	waitfor() {
		i=0
		while [ ! -e "$HOME/$1" ] && [ $i -lt 100 ]; do
			sleep 0.05
			i=$((i + 1))
		done
	}
	printf 'active=1\nbrightness=99\n' > "$X7_DISPLAY_REQ"
	sleep 0.3
	: > "$HOME/w1"
	waitfor ack1
	printf 'active=1\n' > "$X7_DISPLAY_REQ"
	sleep 0.3
	: > "$HOME/w2"
	waitfor ack2
	sleep 1
	printf 'active=1\n' > "$X7_DISPLAY_REQ"
	sleep 0.3
	echo "R done"
	;;
look)
	is "X7_THEME" "$X7_THEME" dark
	is "X7_LANG" "$X7_LANG" pt-BR
	# the pill's state: a copy, root's, kept up to date
	is "the pill's state is there" "$(cat "$run/x7-overlay.state")" "seq=1"
	is "and it is root's, read-only for the app" "$(stat -c %u:%a "$run/x7-overlay.state")" "0:644"
	n "write the pill's state" sh -c "echo seq=9 > '$run/x7-overlay.state'"
	is "/run holds the copy alone" "$(words "$run")" "x7-overlay.state "
	echo ready > "$HOME/ready"
	i=0
	while [ "$(cat "$run/x7-overlay.state")" != "seq=2" ] && [ $i -lt 40 ]; do
		sleep 0.05
		i=$((i + 1))
	done
	is "x7-hwmon's next version reaches the copy" "$(cat "$run/x7-overlay.state")" "seq=2"
	echo "R done"
	;;
profile)
	t "write screenshots" sh -c "echo s > '$share/screenshots/shot.png'"
	t "write saves" sh -c "echo s > '$share/saves/game.srm'"
	t "read photos" test -f "$share/photos/photo.jpg"
	echo "R done"
	;;
term)
	trap 'echo TERM > "$HOME/term"; exit 3' TERM
	echo ready > "$HOME/ready"
	while :; do sleep 0.1; done
	;;
kids)
	# a helper process of its own, then wait: SIGTERM must reach both
	sleep 4343 &
	echo ready > "$HOME/ready"
	while :; do sleep 0.1; done
	;;
segv)
	# the app (a core inside RetroArch, say) dies of a signal
	kill -SEGV $$
	sleep 1
	;;
noterm)
	echo ready > "$HOME/ready"
	while :; do sleep 0.1; done
	;;
orphan)
	sleep 4242 &
	echo "R done"
	exit 0
	;;
count)
	i=0
	echo ready > "$HOME/ready"
	while :; do
		i=$((i + 1))
		echo $i > "$HOME/count"
		sleep 0.05
	done
	;;
root)
	is "root: uid" "$(id -u)" 0
	is "root: environment" "$(tr '\0' '\n' < /proc/$$/environ | sort | tr '\n' ' ')" \
		"HOME=$share/appdata/probe LANG=pt_BR.UTF-8 PATH=/usr/sbin:/usr/bin:/sbin:/bin TMPDIR=/tmp X7_APP_AREAS=games:rw,saves:rw,photos:rw,music:rw,video:rw,books:rw,other:rw X7_APP_DIR=$share/apps/probe X7_APP_ID=probe X7_APP_ROOT=1 X7_LANG=ja X7_THEME=dark X7_UI=/usr/bin/x7ui "
	is "root: cwd" "$(pwd)" "$share/appdata/probe"
	echo "R done"
	;;
args)
	# run.sh args <test dir> <pid> <the argument under test>
	shift 3
	printf 'R arg %s\n' "$@"
	echo "R done"
	;;
log)
	# L1: the app's stdout and stderr are a file of its own in the
	# box's /tmp, not x7-launch's last-game.log, and what it writes
	# reaches the launcher's log through the box's relay only.
	# A flood first: the relay keeps the END of this file, where a
	# crash trace is, and cuts the front off it (the R lines below
	# have to come after the flood to survive that cut).
	echo "FIRST line of the app's log, to be cut"
	dd if=/dev/zero bs=1000 count=400 2> /dev/null | tr '\000' A
	echo
	echo "LAST line of the app's log, to be kept"
	is "the app's stdout is its own file" "$(readlink /proc/$$/fd/1)" /tmp/x7-app.log
	is "the app's stderr is the same file" "$(readlink /proc/$$/fd/2)" /tmp/x7-app.log
	is "...and it is the app's own" "$(stat -c %u:%a /tmp/x7-app.log)" "$uid:600"
	echo "R done"
	;;
trunc)
	# emptying the log it may reach is emptying its own: never the
	# launcher's (last-game.log on the card)
	: > /proc/self/fd/1
	printf 'R ok after emptying /proc/self/fd/1\n'
	echo "R done"
	;;
logswap)
	# L1, the hostile swap: the app replaces /tmp/x7-app.log at its
	# path ($4 is the swap: symlink, fifo or unlink; the uid argument
	# is not used here). Process 1 relays from the descriptor it
	# opened before the app started, so a symlink is not followed
	# (its target never reaches the launcher's log), a FIFO is not
	# opened (no hang), and an unlink loses nothing of what the app
	# already wrote. Each case prints one R line after the swap, so
	# the line reaching the launcher's log is itself the proof the
	# relay still ran.
	case $4 in
	symlink)
		echo "SWAP-SYMLINK-BEFORE"
		echo "the target's secret content" > /tmp/x7-app.target
		rm -f /tmp/x7-app.log
		ln -s /tmp/x7-app.target /tmp/x7-app.log
		echo "SWAP-SYMLINK-AFTER"
		echo "R ok the symlink swap did not hang nor follow the target"
		;;
	fifo)
		echo "SWAP-FIFO-BEFORE"
		rm -f /tmp/x7-app.log
		mkfifo /tmp/x7-app.log
		echo "SWAP-FIFO-AFTER"
		echo "R ok the fifo swap did not hang"
		;;
	unlink)
		echo "SWAP-UNLINK-BEFORE"
		rm -f /tmp/x7-app.log
		echo "SWAP-UNLINK-AFTER"
		echo "R ok the unlink swap kept the log"
		;;
	*)
		echo "R FAIL unknown swap '$4'"
		;;
	esac
	echo "R done"
	;;
mountflags)
	# the covers are mounted nosuid,nodev,noexec: a file on a bound
	# card area is never setuid, never a device, never executable
	# through the cover. /tmp keeps noexec off on purpose (a shell
	# app may exec from its own tmp), and /dev keeps nodev off (its
	# nodes are devices). /proc/self/mounts lists the mounts oldest
	# first, so the top one (the cover) is the last line for a point.
	flagset() { awk -v p="$1" '$2 == p { f = $4 } END { print f }' /proc/self/mounts; }
	has() { case ",$1," in *,$2,*) return 0 ;; *) return 1 ;; esac; }
	check() {	# check <mountpoint> <flags...>
		m=$1
		shift
		f=$(flagset "$m")
		for fl in "$@"; do
			if ! has "$f" "$fl"; then
				echo "R FAIL $m: '$f' has no $fl"
				return
			fi
		done
		echo "R ok $m: $*"
	}
	check "$share" nosuid nodev noexec
	check "$boot" nosuid nodev noexec
	check "$run" nosuid nodev noexec
	check /proc nosuid nodev noexec
	check /sys nosuid nodev noexec
	check /tmp nosuid nodev
	check /dev nosuid noexec
	echo "R done"
	;;
asound)
	# S30x7audio's ALSA override is copied in when the console has one;
	# the app can read it but not change it. No file means MONO.
	exp=$(cat "$X7_APP_DIR/expect-asound" 2>/dev/null)
	if [ -n "$exp" ]; then
		is "the ALSA override is copied in" "$(cat "$run/x7-asound.conf" 2>/dev/null)" "$exp"
		is "root's 0644" "$(stat -c %u:%a "$run/x7-asound.conf" 2>/dev/null)" "0:644"
		n "write the ALSA override" sh -c "echo x > '$run/x7-asound.conf'"
		is "/run holds only the override" "$(words "$run")" "x7-asound.conf "
	else
		n "no ALSA override when the console has none" test -e "$run/x7-asound.conf"
		is "/run is empty" "$(words "$run")" ""
	fi
	echo "R done"
	;;
esac

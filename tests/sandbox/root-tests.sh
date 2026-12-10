#!/bin/bash
# root-tests.sh <x7-sandbox.c> - start the real box and prove each refusal.
# Needs root (it builds namespaces and mounts a test card); run.sh starts
# it. The card is a FAT32 image mounted with S05x7data's own options, so
# the app's rights on it are the console's. Everything lives under a
# directory in /var/tmp: the box covers /tmp, /run and /dev, so a test
# tree there would vanish inside it.
#
# The app runs as a test uid/gid of its own (TUID), not 1000: on a PC 1000
# is usually the developer, whose own processes would count against the
# app's process limit (and whose processes the tests would then signal).
set -u
SRC=${1:?usage: root-tests.sh <x7-sandbox.c>}
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
DATA=$REPO/br2-external/board/r36sx/overlay/etc/init.d/S05x7data
TUID=${X7TEST_SANDBOX_UID:-4242}
[ "$(id -u)" = 0 ] || { echo "FAIL root-tests.sh needs root"; exit 1; }
if getent passwd "$TUID" > /dev/null; then
	echo "FAIL uid $TUID belongs to a user here: set X7TEST_SANDBOX_UID to a free one"
	exit 1
fi
AS_APP="setpriv --reuid $TUID --regid $TUID --clear-groups"

# One run at a time on this machine: two would share the test uid (each
# one's clean-up kills that uid's processes) and the marker in /tmp. The
# lock lives in a folder only root may write (in a world-writable one,
# another user could leave a link under its name for root to open), and
# is opened without truncating. No such folder: run without it, say so.
LOCK=/run/x7-sandbox-root-tests.lock
if [ -d /run ] && [ "$(stat -c %u /run)" = 0 ] &&
   [ "$(( $(stat -c '%#a' /run) & 0022 ))" = 0 ] && [ ! -L "$LOCK" ] &&
   { [ ! -e "$LOCK" ] || [ -f "$LOCK" ]; } && exec 9>> "$LOCK"; then
	if ! flock -w 900 9; then
		echo "FAIL another root-tests.sh run held $LOCK for 15 minutes"
		exit 1
	fi
else
	echo "note: no root-only folder for $LOCK: runs at the same time may disturb each other"
fi

T=$(mktemp -d /var/tmp/x7sb.XXXXXX)
# the app walks through it to the card, as through / on the console
chmod 755 "$T"
rc=0
pass=0
failn=0
pids=
cleanup() {
	for p in $pids; do kill -9 "$p" 2> /dev/null; done
	pkill -9 -u "$TUID" 2> /dev/null
	pkill -9 -f 'sleep 4343' 2> /dev/null
	pkill -9 -f "$T/share/apps/probe/run.sh" 2> /dev/null
	umount -l "$T/share" "$T/fat27" 2> /dev/null
	rm -rf "$T" /tmp/x7sb-host-marker
	# (a process that kept descriptor 9 must not hold the next run up)
	flock -u 9 2> /dev/null
}
trap cleanup EXIT

ok() { pass=$((pass + 1)); echo "ok   $*"; }
bad() { failn=$((failn + 1)); rc=1; echo "FAIL $*"; }

# --- the test card: FAT32, mounted exactly as S05x7data mounts one, only
# --- with the test gid
opts=$(sed -n 's/.*mount -t vfat -o \([^ ]*\) .*/\1/p' "$DATA")
[ -n "$opts" ] || { echo "FAIL no vfat mount line in S05x7data"; exit 1; }
case ",$opts," in
*,gid=1000,*) ;;
*) echo "FAIL S05x7data's vfat options have no gid=1000: '$opts'"; exit 1 ;;
esac
opts=$(echo "$opts" | sed "s/gid=1000/gid=$TUID/")
dd if=/dev/zero of="$T/x7data.img" bs=1M count=40 status=none
mkfs.vfat -F 32 -s 1 -n X7DATA "$T/x7data.img" > /dev/null
mkdir -p "$T/share"
if ! mount -o "loop,$opts" "$T/x7data.img" "$T/share"; then
	echo "FAIL cannot mount the test card with '$opts'"
	exit 1
fi
echo "test card mounted with: $opts"
S=$T/share
mkdir -p "$S/apps/probe" "$S/apps/other" "$S/appdata/other" "$S/roms/nes" \
	"$S/saves" "$S/system" "$S/music" "$S/photos" "$S/screenshots"
cp "$HERE/probe.sh" "$S/apps/probe/run.sh"
printf 'Id=probe\nName=Probe\nEntry=run.sh\n' > "$S/apps/probe/app.conf"
printf 'Id=other\n' > "$S/apps/other/app.conf"
echo private > "$S/appdata/other/private"
echo rom > "$S/roms/nes/game.nes"
echo secret > "$S/system/secret"
echo photo > "$S/photos/photo.jpg"
head -c 64 /dev/urandom > "$S/apps/probe/data.bin"

# /boot and /run with something to hide; the real nodes to copy
mkdir -p "$T/boot/x7game" "$T/run" "$T/realdev/snd" "$T/realdev/input"
echo pin_hash=0 > "$T/boot/x7game/security"
mkfifo "$T/run/x7-emu.cmd"
for d in null zero full random urandom tty; do
	maj=$((16#$(stat -c %t "/dev/$d"))) min=$((16#$(stat -c %T "/dev/$d")))
	mknod "$T/realdev/$d" c "$maj" "$min"
done
# stand-ins with /dev/null's numbers (writable, and no evdev: event99 is
# a device that must not be taken for the pad; a high number, so the
# uinput devices below never want its name)
for d in fb0 snd/controlC0 snd/pcmC0D0p input/event99; do
	mknod "$T/realdev/$d" c 1 3
done
touch /tmp/x7sb-host-marker

# real evdev devices through uinput, when there is one: the virtual pad
# (must stay out), a plain pad (in), a pad with FN (out)
PAD_IN=
why="no /dev/uinput"
if [ -c /dev/uinput ]; then
	why="mkpad did not build"
	if gcc -std=gnu11 -Wall -Wextra -O2 -o "$T/mkpad" "$HERE/mkpad.c" 2> "$T/pads.err"; then
		"$T/mkpad" "X7 Game Gamepad:304,305,316" "test pad:304,544" \
			"test pad with fn:304,316" > "$T/pads" 2>> "$T/pads.err" &
		pids="$pids $!"
		for i in $(seq 50); do
			[ "$(wc -l < "$T/pads")" = 3 ] && break
			sleep 0.1
		done
		why="mkpad made $(wc -l < "$T/pads") of 3 devices"
		while IFS="$(printf '\t')" read -r name dev ev; do
			mknod "$T/realdev/input/$ev" c "${dev%%:*}" "${dev##*:}" 2>> "$T/pads.err"
			[ "$name" = "test pad" ] && PAD_IN=$ev
		done < "$T/pads"
	fi
fi
if [ -z "$PAD_IN" ]; then
	echo "note: $why: the pad choice is only tested with a non-evdev node"
	cat "$T/pads.err" 2> /dev/null
fi

# --- builds: the card's paths moved under $T, the test uid -----------------
build() {	# build <out> <share>
	gcc -std=gnu11 -Wall -Wextra -O2 \
		-DSB_SHARE="\"$2\"" -DSB_BOOT="\"$T/boot\"" -DSB_RUN="\"$T/run\"" \
		-DSB_DEVSRC="\"$T/realdev\"" -DAPP_UID="$TUID" -DAPP_GID="$TUID" \
		-o "$1" "$SRC"
}
build "$T/x7-sandbox" "$S" || { echo "FAIL test build"; exit 1; }
SB=$T/x7-sandbox

# a process of the app's uid outside the box: the app must not reach it
$AS_APP sleep 600 &
outpid=$!
disown "$outpid"
pids="$pids $outpid"

# box <flags...> -- <id> <entry> [args]: hostile environment on purpose
box() {
	env -i PATH=/usr/bin:/bin LD_PRELOAD=/nonexistent.so \
		LD_LIBRARY_PATH=/evil X7_SECRET=1 X7_APP_AREAS=all:rw FOO=bar \
		LANG=pt_BR.UTF-8 HOME=/root "$SB" "$@" > "$T/out" 2>&1 < /dev/null
	brc=$?
}
# the same, in the background: bp is x7-sandbox's pid
box_bg() {
	"$SB" "$@" > "$T/out" 2>&1 < /dev/null &
	bp=$!
}
results() {	# results <name>: every R line ok, and "R done" reached
	local n f
	n=$(grep -c '^R ok' "$T/out")
	f=$(grep '^R FAIL' "$T/out")
	if [ -n "$f" ] || ! grep -q '^R done' "$T/out"; then
		cat "$T/out"
		bad "$1 (rc $brc)"
		return
	fi
	pass=$((pass + n))
	grep '^R ok' "$T/out" | sed 's/^R ok /ok   /'
	ok "$1: $n checks (rc $brc)"
}
refused() {	# refused <name> <text of the line> [rc]: one line, exit 125
	local want=${3:-125} lines
	lines=$(grep -c '^x7-sandbox:' "$T/out")
	if [ "$brc" = "$want" ] && [ "$lines" = 1 ] && grep -q -- "$2" "$T/out" &&
	   ! grep -q '^R ' "$T/out"; then
		ok "$1: $(grep '^x7-sandbox:' "$T/out")"
	else
		echo "rc=$brc"; cat "$T/out"
		bad "$1"
	fi
}
wait_file() {	# wait_file <path>: up to 5 s
	local i
	for i in $(seq 50); do
		[ -e "$1" ] && return 0
		sleep 0.1
	done
	return 1
}
H=$S/appdata/probe

echo "== the box: what the app is, sees and can do =="
box --area games:ro --area saves:rw -- probe run.sh all "$T" "$outpid" "$TUID"
results "boxed app"
kill -0 "$outpid" 2> /dev/null && ok "kill -9 -1 inside did not reach the outside process" ||
	bad "the outside process was killed"
grep -q '^private$' "$S/appdata/other/private" && [ -f "$S/saves/s.srm" ] &&
	[ -f "$H/d/e/g" ] && [ "$(cat "$S/roms/nes/game.nes")" = rom ] &&
	ok "on the card: home and saves written, games and other apps untouched" ||
	bad "the card after the run"
! grep -q " $T/boot " /proc/mounts && ok "no mount leaked to the console" ||
	bad "a mount leaked out of the box"

box --display --audio --input -- probe run.sh devices "$T" "$outpid" "$TUID"
results "display, audio, input"
if [ -n "$PAD_IN" ]; then
	grep -qx "R input $PAD_IN " "$T/out" &&
		ok "input: only the plain pad (not the virtual pad, not one with FN)" ||
		{ grep '^R input' "$T/out"; bad "input nodes"; }
else
	grep -qx "R input " "$T/out" && ok "input: a non-evdev node is not a pad" ||
		bad "input nodes"
fi

# the app's requests go to a file of their own: a request of the
# frontend's waiting in x7-display.req is not replaced (HW-5)
REL=$T/run/x7-display.req.app
rm -f "$REL"
echo "dim_after_s=30" > "$T/run/x7-display.req"
box --settings -- probe run.sh settings "$T" "$outpid" "$TUID"
results "settings"
if [ "$(cat "$REL" 2> /dev/null)" = "brightness=77" ]; then
	ok "settings: only brightness=77 reached the relay file"
else
	echo "got: $(cat "$REL" 2>&1)"
	bad "settings relay"
fi
[ "$(cat "$T/run/x7-display.req" 2> /dev/null)" = "dim_after_s=30" ] &&
	ok "settings: the frontend's waiting request is untouched" ||
	bad "settings: the frontend's request was replaced ($(cat "$T/run/x7-display.req" 2>&1))"
rm -f "$T/run/x7-display.req"
ls "$T/run" | grep -qv -e '^x7-display.req.app$' -e '^x7-emu.cmd$' &&
	bad "settings: other files left in /run" || ok "settings: nothing else in the real /run"

# after one request, process 1 must sleep (it once woke itself for good)
rm -f "$REL" "$H/ready"
box_bg --settings --input -- probe run.sh spin "$T" "$outpid" "$TUID"
wait_file "$H/ready"
sleep 0.3
init=$(pgrep -P "$bp" | head -n 1)
t0=$(awk '{ print $14 + $15 }' "/proc/$init/stat" 2> /dev/null)
sleep 2
t1=$(awk '{ print $14 + $15 }' "/proc/$init/stat" 2> /dev/null)
wait "$bp"
brc=$?
if [ -n "$init" ] && [ -n "$t0" ] && [ -n "$t1" ] && [ $((t1 - t0)) -le 5 ] && [ "$brc" = 0 ]; then
	ok "process 1 idles after a request ($((t1 - t0)) ticks in 2 s)"
else
	bad "process 1 busy after a request (pid '$init', ticks '$t0' -> '$t1', rc $brc)"
fi
[ "$(cat "$REL" 2> /dev/null)" = "brightness=60" ] &&
	ok "the request reached x7-hwmon's file" || bad "spin: request not relayed"

# active=1: input only, at most once a second, brightness needs settings
rm -f "$REL" "$H"/w1 "$H"/w2 "$H"/ack1 "$H"/ack2
box_bg --input -- probe run.sh active "$T" "$outpid" "$TUID"
wait_file "$H/w1"
a1=$(cat "$REL" 2> /dev/null)
rm -f "$REL"	# as x7-hwmon does once it has read it
touch "$H/ack1"
wait_file "$H/w2"
[ -e "$REL" ] && a2=present || a2=absent
touch "$H/ack2"
wait "$bp"
brc=$?
a3=$(cat "$REL" 2> /dev/null)
if [ "$a1" = "active=1" ] && [ "$a2" = absent ] && [ "$a3" = "active=1" ] && [ "$brc" = 0 ]; then
	ok "active=1 is passed on, at most once a second, brightness without settings is not"
else
	cat "$T/out"
	bad "active relay ('$a1', $a2, '$a3', rc $brc)"
fi

# child mode: saves and screenshots are the profile's
box --saves-profile kid --area photos:rw --area saves:rw -- probe run.sh profile "$T" "$outpid" "$TUID"
results "save profile"
[ -f "$S/saves-kid/screenshots/shot.png" ] && [ -f "$S/saves-kid/game.srm" ] &&
	[ ! -e "$S/screenshots/shot.png" ] && [ ! -e "$S/saves/game.srm" ] &&
	ok "save profile: saves and screenshots went to saves-kid" ||
	bad "save profile folders"

box --root --theme dark --lang ja -- probe run.sh root "$T" "$outpid" "$TUID"
results "root grant: no box, clean environment (every area, the look)"

# the look, and the pill's state copied in from the real /run
printf 'seq=1\n' > "$T/run/x7-overlay.state.tmp"
mv "$T/run/x7-overlay.state.tmp" "$T/run/x7-overlay.state"
rm -f "$H/ready"
box_bg --theme dark --lang pt-BR -- probe run.sh look "$T" "$outpid" "$TUID"
wait_file "$H/ready"
printf 'seq=2\n' > "$T/run/x7-overlay.state.tmp"	# as x7-hwmon: temp + rename
mv "$T/run/x7-overlay.state.tmp" "$T/run/x7-overlay.state"
wait "$bp"
brc=$?
results "look and pill state"
[ "$(cat "$T/run/x7-overlay.state")" = "seq=2" ] &&
	ok "the real pill state is untouched by the box" || bad "the real pill state changed"
rm -f "$T/run/x7-overlay.state"

box -- probe run.sh args "$T" "$outpid" '$(id) `id` ;x'
grep -qxF 'R arg $(id) `id` ;x' "$T/out" && ok "arguments reach the app as they are" ||
	{ cat "$T/out"; bad "arguments"; }

# started as a process group leader (a job of the USB shell): no setsid
# for it, so it forks once and waits
setsid "$SB" -- probe run.sh args "$T" "$outpid" fine > "$T/out" 2>&1 < /dev/null
brc=$?
[ "$brc" = 0 ] && grep -qx 'R arg fine' "$T/out" &&
	ok "started as a process group leader: still boxed and run" ||
	{ cat "$T/out"; bad "group leader start (rc $brc)"; }

echo "== signals and processes =="
rm -f "$H/ready" "$H/term"
box_bg -- probe run.sh term "$T" "$outpid" "$TUID"
wait_file "$H/ready"
kill -TERM "$bp"
wait "$bp"
brc=$?
[ "$brc" = 3 ] && [ -f "$H/term" ] &&
	ok "SIGTERM reaches the app, its exit status comes back (3)" ||
	{ cat "$T/out"; bad "SIGTERM forwarding (rc $brc)"; }

rm -f "$H/ready" "$H/term"
setsid "$SB" -- probe run.sh term "$T" "$outpid" "$TUID" > "$T/out" 2>&1 < /dev/null &
bp=$!
wait_file "$H/ready"
kill -TERM "$bp"
wait "$bp"
brc=$?
[ "$brc" = 3 ] && [ -f "$H/term" ] &&
	ok "SIGTERM through the extra waiting process too (3)" ||
	{ cat "$T/out"; bad "SIGTERM as a group leader (rc $brc)"; }

rm -f "$H/ready"
box_bg -- probe run.sh noterm "$T" "$outpid" "$TUID"
wait_file "$H/ready"
kill -TERM "$bp"
wait "$bp"
brc=$?
[ "$brc" = 143 ] && ok "an app without a TERM handler ends by SIGTERM (143)" ||
	{ cat "$T/out"; bad "SIGTERM default (rc $brc)"; }

box -- probe run.sh orphan "$T" "$outpid" "$TUID"
sleep 0.3
if [ "$brc" = 0 ] && ! pgrep -u "$TUID" -f 'sleep 4242' > /dev/null; then
	ok "what the app leaves running ends with it"
else
	bad "an orphan of the app survived (rc $brc)"
fi

# the app counts on (continued): the first count above $1, polled for up
# to 5 s (one sample after a fixed wait was too short under load), or the
# last one seen
count_after() {
	local i=0 c=

	while [ $i -lt 50 ]; do
		c=$(cat "$H/count" 2> /dev/null)
		[ -n "$c" ] && [ "$c" -gt "$1" ] && break
		sleep 0.1
		i=$((i + 1))
	done
	echo "$c"
}

rm -f "$H/ready" "$H/count"
box_bg -- probe run.sh count "$T" "$outpid" "$TUID"
wait_file "$H/ready"
sleep 0.3
kill -STOP -- "-$bp"
sleep 0.2
c1=$(cat "$H/count")
sleep 0.5
c2=$(cat "$H/count")
kill -CONT -- "-$bp"
c3=$(count_after "$c2")
[ "$c1" = "$c2" ] && [ "$c3" -gt "$c2" ] &&
	ok "kill(-pid, SIGSTOP/SIGCONT) stops and continues the whole app ($c1 $c2 $c3)" ||
	bad "group stop ($c1 $c2 $c3)"
kill -KILL "$bp"
wait "$bp" 2> /dev/null
sleep 0.3
if pgrep -u "$TUID" -f "run.sh count" > /dev/null; then
	pkill -9 -u "$TUID" -f "run.sh count"
	bad "SIGKILL to x7-sandbox left the app running"
else
	ok "SIGKILL to x7-sandbox ends the app too"
fi

# a root app with a script entry: x7-sandbox stays its parent, so the pid
# x7-launch writes names an x7-sandbox, and signals behave as in the box
cmd1() { tr '\0' '\n' < "/proc/$1/cmdline" 2> /dev/null | head -n 1; }
rm -f "$H/ready"
box_bg --root -- probe run.sh kids "$T" "$outpid" "$TUID"
wait_file "$H/ready"
sleep 0.2
first=$(cmd1 "$bp")
kill -TERM "$bp"
wait "$bp"
brc=$?
sleep 0.3
case "$first" in
*/x7-sandbox) ok "root app: the waited-for pid is x7-sandbox ($first)" ;;
*) bad "root app: the waited-for pid is '$first'" ;;
esac
if [ "$brc" = 143 ] && ! pgrep -f 'sleep 4343' > /dev/null; then
	ok "root app: SIGTERM reaches every process of the app (143)"
else
	pkill -9 -f 'sleep 4343'
	bad "root app: SIGTERM (rc $brc, helper left: $(pgrep -f 'sleep 4343'))"
fi
rm -f "$H/ready"
box_bg --root -- probe run.sh count "$T" "$outpid" "$TUID"
wait_file "$H/ready"
kill -KILL "$bp"
wait "$bp" 2> /dev/null
sleep 0.3
if pgrep -f "$S/apps/probe/run.sh count" > /dev/null; then
	pkill -9 -f "$S/apps/probe/run.sh count"
	bad "root app: SIGKILL to x7-sandbox left the app running"
else
	ok "root app: SIGKILL to x7-sandbox ends the app too"
fi

# started as a process group leader (the USB shell): the waiting parent
# killed ends the box; SIGCONT to its group reaches the app's session
rm -f "$H/ready" "$H/count"
setsid "$SB" -- probe run.sh count "$T" "$outpid" "$TUID" > "$T/out" 2>&1 < /dev/null &
bp=$!
wait_file "$H/ready"
sleep 0.3
sess=$(pgrep -P "$bp" | head -n 1)
kill -STOP -- "-$sess"
sleep 0.2
c1=$(cat "$H/count")
sleep 0.4
c2=$(cat "$H/count")
kill -CONT -- "-$bp"	# what S90x7games sends: the pid file holds $bp
c3=$(count_after "$c2")
[ -n "$sess" ] && [ "$c1" = "$c2" ] && [ "$c3" -gt "$c2" ] &&
	ok "group leader start: SIGCONT to the waiting parent's group continues the app ($c1 $c2 $c3)" ||
	bad "group leader start: SIGCONT ($sess: $c1 $c2 $c3)"
kill -KILL "$bp"
wait "$bp" 2> /dev/null
sleep 0.3
if pgrep -u "$TUID" -f "run.sh count" > /dev/null; then
	pkill -9 -u "$TUID" -f "run.sh count"
	bad "group leader start: killing the waiting parent left the app running"
else
	ok "group leader start: killing the waiting parent ends the box"
fi

# HW-12: x7-launch wrote the waiting parent's pid; the app runs in the
# child's session, so the pid file moves to the child, and what standby
# does with it (kill -STOP -pid) stops the app. A file naming another
# process is left alone.
rm -f "$H/ready" "$H/count"
sh -c 'echo $$ > "$1/run/x7-app.pid"; exec setsid "$2" -- probe run.sh count "$1" "$3" "$4"' \
	sh "$T" "$SB" "$outpid" "$TUID" > "$T/out" 2>&1 < /dev/null &
bp=$!
wait_file "$H/ready"
sleep 0.3
sess=$(pgrep -P "$bp" | head -n 1)
apid=$(cat "$T/run/x7-app.pid" 2> /dev/null)
[ -n "$sess" ] && [ "$apid" = "$sess" ] &&
	ok "group leader start: /run/x7-app.pid names the app's session ($bp -> $apid)" ||
	bad "group leader start: /run/x7-app.pid is '$apid' (parent $bp, session '$sess')"
kill -STOP -- "-$apid" 2> /dev/null
sleep 0.2
c1=$(cat "$H/count")
sleep 0.4
c2=$(cat "$H/count")
kill -CONT -- "-$apid" 2> /dev/null
[ -n "$apid" ] && [ "$c1" = "$c2" ] &&
	ok "group leader start: standby's stop through the pid file pauses the app" ||
	bad "group leader start: the app ran on under kill -STOP -<pid file> ($c1 $c2)"
kill -KILL "$bp"
wait "$bp" 2> /dev/null
echo 1 > "$T/run/x7-app.pid"
rm -f "$H/ready"
setsid "$SB" -- probe run.sh count "$T" "$outpid" "$TUID" > "$T/out" 2>&1 < /dev/null &
bp=$!
wait_file "$H/ready"
[ "$(cat "$T/run/x7-app.pid")" = 1 ] &&
	ok "group leader start: a pid file naming another process is left alone" ||
	bad "group leader start: a foreign pid file was changed"
kill -KILL "$bp"
wait "$bp" 2> /dev/null
rm -f "$T/run/x7-app.pid"
sleep 0.3
pkill -9 -u "$TUID" -f "run.sh count" 2> /dev/null

echo "== fail closed: exit 125 and one line naming the step =="
box -- probe nothere.sh
refused "a missing entry" "find the entry"
box -- probe ../other/app.conf
refused "an entry with .." "as the entry"
box -- probe /bin/sh
refused "an absolute entry" "as the entry"
box -- Probe run.sh
refused "an id with capitals" "as an app id"
box -- ../probe run.sh
refused "an id with .." "as an app id"
box -- probe. run.sh
refused "an id ending in a dot" "as an app id"
box -- nosuchapp run.sh
refused "a missing app folder" "open the app folder"
box --area system:rw -- probe run.sh
refused "an unknown storage area" "unknown storage area"
box --area games:rx -- probe run.sh
refused "a bad area mode" "read the request"
box --bogus -- probe run.sh
refused "an unknown option" "read the request"
box -- probe run.sh 1 2 3 4 5
refused "five arguments" "at most 4"
box -- probe run.sh "$(printf 'a\033b')"
refused "a control character in an argument" "pass argument 1"
box --saves-profile 'Kid!' -- probe run.sh
refused "a bad save profile" "save profile"
box --theme blue -- probe run.sh
refused "a theme not in the list" "read the request"
box --lang 'en;x' -- probe run.sh
refused "a language not in the list" "read the request"
box -- probe data.bin
refused "an entry that is not a program" "cannot start data.bin" 126
mv "$T/realdev/fb0" "$T/fb0.away"
box --display -- probe run.sh all "$T" "$outpid" "$TUID"
refused "display granted, no framebuffer" "find .*fb0"
mv "$T/fb0.away" "$T/realdev/fb0"
mv "$T/realdev/snd" "$T/snd.away"
box --audio -- probe run.sh
refused "audio granted, no sound card" "snd"
mv "$T/snd.away" "$T/realdev/snd"
env -i $AS_APP "$SB" -- probe run.sh > "$T/out" 2>&1
brc=$?
refused "not root" "without root"

# links: FAT32 has none, so these use a tree on the test directory's disk
S2=$T/share2
mkdir -p "$S2/apps/probe/sub" "$S2/apps/elsewhere" "$S2/appdata" "$S2/roms"
cp "$HERE/probe.sh" "$S2/apps/probe/run.sh"
chmod 755 "$S2/apps/probe/run.sh"
ln -s /bin/sh "$S2/apps/probe/sh-link"
ln -s /usr/bin "$S2/apps/probe/binlink"
ln -s probe "$S2/apps/linked"
build "$T/x7-sandbox2" "$S2" || bad "second test build"
SB=$T/x7-sandbox2
box -- probe sh-link
refused "an entry that is a link" "not a plain file"
box -- probe binlink/id
refused "an entry through a linked folder" "find the entry"
box -- linked run.sh
refused "an app folder that is a link" "open the app folder"
mkdir -p "$T/elsewhere"
ln -s "$T/elsewhere" "$S2/appdata/probe"
box -- probe run.sh
refused "a data folder that is a link" "open the data folder"
rm "$S2/appdata/probe"
rmdir "$S2/roms"
ln -s /etc "$S2/roms"
box --area games:ro -- probe run.sh
refused "a storage area that is a link" "open .*roms"
SB=$T/x7-sandbox

echo "== the mount options: why directories are group-writable too =="
dd if=/dev/zero of="$T/fat27.img" bs=1M count=40 status=none
mkfs.vfat -F 32 -s 1 "$T/fat27.img" > /dev/null
mkdir -p "$T/fat27"
mount -o "loop,rw,gid=$TUID,dmask=0027,fmask=0007" "$T/fat27.img" "$T/fat27"
mkdir "$T/fat27/appdata"
if $AS_APP touch "$T/fat27/appdata/f" 2> /dev/null; then
	echo "note: dmask=0027 let the apps group create a file"
else
	ok "dmask=0027 would leave the app unable to create a file in its data folder (so 0007)"
fi
umount "$T/fat27"
$AS_APP touch "$H/created" &&
	ok "with S05x7data's options the apps group creates files" ||
	bad "the apps group cannot create files on the test card"

echo "== sandbox (root part): $pass passed, $failn failed =="
exit $rc

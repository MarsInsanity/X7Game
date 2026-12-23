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
DATA=$REPO/br2-external/board/r36sx/overlay/usr/libexec/x7-data.sh	# S05x7data's mount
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
	# Only this run's own processes: kill by pid, never a pattern that
	# could reach another agent's test processes on the same machine.
	for p in $pids; do kill -9 "$p" 2> /dev/null; done
	for p in $(pgrep -u "$TUID" 2> /dev/null); do kill -9 "$p" 2> /dev/null; done
	[ -n "${SHM_OUT:-}" ] && ipcrm -m "$SHM_OUT" 2> /dev/null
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
[ -n "$opts" ] || { echo "FAIL no vfat mount line in x7-data.sh"; exit 1; }
case ",$opts," in
*,gid=1000,*) ;;
*) echo "FAIL x7-data.sh's vfat options have no gid=1000: '$opts'"; exit 1 ;;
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
# the sound's control probe, run inside the boxes (the app and the ports'
# folders are executable)
gcc -std=gnu11 -Wall -Wextra -O2 -o "$S/apps/probe/ctlprobe" "$HERE/ctlprobe.c" \
	2> "$T/build.err" || { cat "$T/build.err"; echo "FAIL ctlprobe build"; exit 1; }
touch /tmp/x7sb-host-marker

# real evdev devices through uinput, when there is one: the virtual pad
# (must stay out), a plain pad (in), a pad with FN (out)
PAD_IN=
PAD_VIRT=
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
			[ "$name" = "X7 Game Gamepad" ] && PAD_VIRT=$ev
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
results() {	# results <name> [rc]: every R line ok, "R done" reached, rc as wanted
	local n f want=${2:-0}
	n=$(grep -c '^R ok' "$T/out")
	f=$(grep '^R FAIL' "$T/out")
	if [ "$n" = 0 ] || [ "$brc" != "$want" ] || [ -n "$f" ] ||
	   ! grep -q '^R done' "$T/out"; then
		cat "$T/out"
		bad "$1 (rc $brc, $n checks)"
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

# the covers' flags: nosuid,nodev,noexec (a file on a bound card area is
# never setuid, a device or executable through the cover; /tmp keeps
# noexec off, /dev keeps nodev off, both on purpose)
box -- probe run.sh mountflags "$T" "$outpid" "$TUID"
results "the covers' mount flags"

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

# both at once: the control node is collected once (a second mknod would
# stop the start with EEXIST) and stays the settings permission's, not the
# sound's read-only filter's
box --audio --settings -- probe run.sh mixer "$T" "$outpid" "$TUID"
results "audio and settings"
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

# The console's ALSA override reaches the box, but nothing else of /run
# does. It is root's 0644 and read-only to the app; without it the app is
# MONO, and a symlink planted in the real /run is not followed.
ASOUND=$T/run/x7-asound.conf
ASOUND_TEXT='pcm.!default {
	type plug
	slave.pcm "x7-route-mono"
}'
rm -f "$ASOUND" "$S/apps/probe/expect-asound"
box -- probe run.sh asound "$T" "$outpid" "$TUID"
results "a boxed app with no ALSA override (MONO)"
printf '%s\n' "$ASOUND_TEXT" > "$ASOUND"
printf '%s\n' "$ASOUND_TEXT" > "$S/apps/probe/expect-asound"
box -- probe run.sh asound "$T" "$outpid" "$TUID"
results "a boxed app gets the console's ALSA override"
rm -f "$ASOUND"
ln -s "$T/boot/x7game/security" "$ASOUND"
: > "$S/apps/probe/expect-asound"
box -- probe run.sh asound "$T" "$outpid" "$TUID"
results "a symlink ALSA override is refused"
rm -f "$ASOUND" "$S/apps/probe/expect-asound"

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

# An app that dies of a signal (a core that crashes inside RetroArch): the
# box ends the same way, so the frontend can say "The port crashed (signal
# N)" and not "stopped with error 139". Seen from outside as a real signal
# death (python's returncode is -N), not an exit status of 128 + N.
sigrc=$(python3 -I -c 'import subprocess, sys
r = subprocess.run(sys.argv[1:], stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                   stderr=subprocess.DEVNULL, env={"PATH": "/usr/bin:/bin", "HOME": "/root"})
print(r.returncode)' "$SB" -- probe run.sh segv "$T" "$outpid")
[ "$sigrc" = -11 ] &&
	ok "an app killed by SIGSEGV: the box dies of SIGSEGV too (returncode $sigrc), not an exit status" ||
	bad "a signal death is not mirrored (returncode $sigrc)"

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
	for p in $(pgrep -u "$TUID" -f "run.sh count" 2> /dev/null); do
		kill -9 "$p" 2> /dev/null
	done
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
if [ "$brc" = 143 ] && ! pgrep -u "$TUID" -f 'sleep 4343' > /dev/null; then
	ok "root app: SIGTERM reaches every process of the app (143)"
else
	for p in $(pgrep -u "$TUID" -f 'sleep 4343' 2> /dev/null); do
		kill -9 "$p" 2> /dev/null
	done
	bad "root app: SIGTERM (rc $brc, helper left: $(pgrep -u "$TUID" -f 'sleep 4343'))"
fi
rm -f "$H/ready"
box_bg --root -- probe run.sh count "$T" "$outpid" "$TUID"
wait_file "$H/ready"
kill -KILL "$bp"
wait "$bp" 2> /dev/null
sleep 0.3
if pgrep -f "$S/apps/probe/run.sh count" > /dev/null; then
	# the root app's own pid was waited for; kill only what it left behind
	for p in $(pgrep -f "$S/apps/probe/run.sh count" 2> /dev/null); do
		kill -9 "$p" 2> /dev/null
	done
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
	for p in $(pgrep -u "$TUID" -f "run.sh count" 2> /dev/null); do
		kill -9 "$p" 2> /dev/null
	done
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
for p in $(pgrep -u "$TUID" -f "run.sh count" 2> /dev/null); do
	kill -9 "$p" 2> /dev/null
done

echo "== the app's log: x7-launch's last-game.log is out of reach =="
# x7-launch starts the box with stdout and stderr on the card's
# last-game.log, and the app is code from the card. With no storage grant
# it must still be unable to fill that log through those descriptors, nor
# to empty it through /proc/self/fd/1 (L1): its stdout and stderr are a file
# in the box's own /tmp, and process 1 copies the last 256 KiB of it into
# the launcher's log when the app ends.
LOG=$T/applog
printf 'SENTINEL\n' > "$LOG"
chmod 666 "$LOG"	# as on the card: the app may write the log file
"$SB" -- probe run.sh log "$T" "$outpid" "$TUID" >> "$LOG" 2>&1 < /dev/null
brc=$?
logn=$(stat -c %s "$LOG")
grep -qxF "R ok the app's stdout is its own file" "$LOG" &&
	ok "the app's stdout is the box's own log, and it reaches the real one" ||
	{ tail -c 400 "$LOG"; bad "the app's log did not reach the real log (rc $brc)"; }
grep -qxF "R ok ...and it is the app's own" "$LOG" &&
	ok "the box's log is the app's file in the box's /tmp" ||
	{ tail -c 400 "$LOG"; bad "the box's log (rc $brc)"; }
[ "$logn" -gt 200000 ] && [ "$logn" -lt 280000 ] &&
	ok "a flood of the app's own log reaches the real one capped ($logn bytes)" ||
	bad "the flood reached the real log as it was written ($logn bytes, rc $brc)"
cutn=$(sed -n 's/.*the first \([0-9][0-9]*\) bytes of the app.*not here.*/\1/p' "$LOG")
[ -n "$cutn" ] && [ "$cutn" -gt 100000 ] &&
	ok "...and the log says the front of it ($cutn bytes) was cut" ||
	bad "the log does not say it was cut"
grep -qxF "LAST line of the app's log, to be kept" "$LOG" &&
	ok "...and what it kept ends with the end of the flood" ||
	{ tail -c 400 "$LOG"; bad "the end of the app's log did not reach the real one"; }
if grep -q "FIRST line of the app's log, to be cut" "$LOG"; then
	tail -c 400 "$LOG"
	bad "the front of the app's log was relayed as well"
else
	ok "...and the front of it is not there"
fi
printf 'SENTINEL\n' >> "$LOG"
"$SB" -- probe run.sh trunc "$T" "$outpid" "$TUID" >> "$LOG" 2>&1 < /dev/null
brc=$?
if [ "$(grep -cx SENTINEL "$LOG")" = 2 ] &&
   grep -qxF 'R ok after emptying /proc/self/fd/1' "$LOG"; then
	ok "the app cannot empty the real log through /proc/self/fd/1 (it emptied its own)"
else
	tail -c 400 "$LOG"
	bad "the app emptied the real log through /proc/self/fd/1"
fi
grep -q '^SENTINEL$' "$LOG" && [ "$brc" = 0 ] &&
	ok "the boxed app still ends cleanly with a log of its own (rc 0)" ||
	bad "the app's log run (rc $brc)"

# L1, the hostile swap: the app replaces /tmp/x7-app.log at its path.
# Process 1 relays from the fd it opened before the app started, so a
# symlink is not followed, a FIFO is not opened (no hang), an unlink
# loses nothing. Each run prints one R line after the swap; that line
# reaching the launcher's log is the proof the relay still ran.
for how in symlink fifo unlink; do
	printf 'SENTINEL\n' >> "$LOG"
	"$SB" -- probe run.sh logswap "$T" "$outpid" "$how" >> "$LOG" 2>&1 < /dev/null
	brc=$?
	case $how in
	symlink) want='R ok the symlink swap did not hang nor follow the target' ;;
	fifo)    want='R ok the fifo swap did not hang' ;;
	unlink)  want='R ok the unlink swap kept the log' ;;
	esac
	[ "$brc" = 0 ] && grep -qxF "$want" "$LOG" &&
		ok "a $how swapped for the log's path: the relay still ran (rc 0)" ||
		{ tail -c 400 "$LOG"; bad "a $how swap hung or lost the log (rc $brc)"; }
done
if grep -q "the target's secret content" "$LOG"; then
	tail -c 400 "$LOG"
	bad "the symlink's target reached the launcher's log"
else
	ok "the symlink's target never reached the launcher's log"
fi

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

echo "== ports: x7-sandbox --port =="
# The test build takes this machine's programs for the console's (the
# box checks a port's ELF), and a stand-in for RetroArch. The ports are
# on the FAT32 test card; the links test uses the second tree.
HM=$(od -An -tu2 -j18 -N2 /bin/sh | tr -d ' ')
HC=$(od -An -tu1 -j4 -N1 /bin/sh | tr -d ' ')
build_port() {	# build_port <out> <share> [extra gcc flags]
	gcc -std=gnu11 -Wall -Wextra -O2 ${3:-} \
		-DSB_SHARE="\"$2\"" -DSB_BOOT="\"$T/boot\"" -DSB_RUN="\"$T/run\"" \
		-DSB_DEVSRC="\"$T/realdev\"" -DAPP_UID="$TUID" -DAPP_GID="$TUID" \
		-DSB_ELF_MACHINE="$HM" -DSB_ELF_CLASS="$HC" \
		-DSB_RETROARCH="\"$T/fake-retroarch\"" -DSB_USRSHARE="\"$T/usrshare\"" \
		-DSB_TFDRIVER="\"$T/x7-tfdriver.so\"" -DSB_MNT="\"$T/mnt\"" \
		-DSB_CUBEVOL="\"$T/cubevol-stub\"" -DSB_VIDEOPLAYER="\"$T/video_player\"" \
		-DSB_KEYMAP="\"$T/keymap.txt\"" -DSB_WC_PARAM="\"$T/mmap_wc\"" \
		-o "$1" "$SRC"
}
# the ports' driver: a shared object of this machine (it is preloaded)
mkdir -p "$T/mnt"
echo 'int x7_tfdriver_test;' > "$T/tf.c"
gcc -shared -fPIC -o "$T/x7-tfdriver.so" "$T/tf.c" || bad "the test driver"
# TreeFrogUI's card button map (the real one the image installs)
cp "$REPO/br2-external/package/x7-ports/src/keymap.txt" "$T/keymap.txt" ||
	bad "the keymap.txt fixture"
# a shared memory segment of the system's, which no box may see
SHM_OUT=$(ipcmk -M 4 2> /dev/null | awk '{ print $NF }')
build_port "$T/x7-sandbox-port" "$S" || bad "the port test build"
PSB=$T/x7-sandbox-port
PNAT=$S/roms/ports/nat
PLR=$S/roms/ports/lr
mkdir -p "$PNAT/bin" "$PLR/data" "$S/system/retroarch" "$T/usrshare/x7game"
# the native port's program: execs the probe in its folder with its
# arguments; the libretro port's core: a shared object of this machine
cat > "$T/portbin.c" <<'EOF'
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

int main(int argc, char **argv)
{
	char p[4200], *av[16];
	int i, n = 0;

	snprintf(p, sizeof(p), "%s/portprobe.sh", getenv("X7_PORT_DIR"));
	av[n++] = "sh";
	av[n++] = p;
	for (i = 1; i < argc && n < 15; i++)
		av[n++] = argv[i];
	av[n] = NULL;
	execv("/bin/sh", av);
	return 126;
}
EOF
gcc -std=gnu11 -O2 -o "$PNAT/bin/nat" "$T/portbin.c" 2>> "$T/build.err" ||
	bad "the native port's test program"
# the sound control probe in each port's folder (the box runs it)
gcc -std=gnu11 -Wall -Wextra -O2 -o "$PNAT/ctlprobe" "$HERE/ctlprobe.c" 2>> "$T/build.err" &&
	cp "$PNAT/ctlprobe" "$PLR/ctlprobe" || bad "the ports' ctlprobe"
# a port's folder has its config (the layout test looks for it), and another
# port, which no box may show
echo '{}' > "$PNAT/config.json"
echo '{}' > "$PLR/config.json"
mkdir -p "$S/roms/ports/other"
echo secret > "$S/roms/ports/other/secret"
cp "$HERE/portprobe.sh" "$PNAT/portprobe.sh"
cp "$HERE/portprobe.sh" "$T/portprobe.sh"
echo 'int x7_test;' > "$T/core.c"
gcc -shared -fPIC -o "$PLR/core.so" "$T/core.c" || bad "the test core"
echo game > "$PLR/data/game.dat"
printf '#!/bin/sh\nexec /bin/sh %s/portprobe.sh retroarch %s %s "$@"\n' "$T" "$T" "$TUID" \
	> "$T/fake-retroarch"
chmod 755 "$T/fake-retroarch"
# the user's RetroArch config, with the secrets it can hold (and the
# spellings a later RetroArch or a hand edit may use), and what must stay
cat > "$S/system/retroarch/retroarch.cfg" <<'EOF'
x7test = "user"
audio_latency = "64"
cheevos_username = "bob"
cheevos_password = "hunter2"
cheevos_token = "tok"
netplay_password = "np"
  Netplay_Spectate_Password	=	"sp"
webdav_username = "w"
webdav_password = "w"
kiosk_mode_password = "k"
youtube_stream_key = "yk"
twitch_stream_key = "tk"
facebook_stream_key = "fk"
ai_service_url = "http://x/?key=abc"
some_future_api_token = "t"
input_player1_a_btn = "1"
EOF
printf 'x7test = "default"\naudio_latency = "64"\ninput_player1_a_btn = "1"\n' \
	> "$T/usrshare/x7game/retroarch.cfg"
echo '# fixed' > "$T/usrshare/x7game/retroarch-fixed.cfg"
printf '# X7 Game: port lr, made by x7-launch\nconfig_save_on_exit = "false"\n' > "$T/run-port-cfg"
SDN=$S/saves/ports/nat
SDL=$S/saves/ports/lr

# a hostile environment, the accent's colours (one good, two not)
pbox() {	# (a hang fails, never waits: 124)
	timeout 20 env -i PATH=/usr/bin:/bin LD_PRELOAD=/nonexistent.so LD_LIBRARY_PATH=/evil \
		X7_SECRET=1 LANG=pt_BR.UTF-8 HOME=/root X7_OSD_FILL=0A84FF \
		X7_OSD_TRACK=12345 X7_OSD_TEXT='zz;rm' "$PSB" "$@" > "$T/out" 2>&1 < /dev/null
	brc=$?
}

# the ports get the same override; no file means MONO, a link is refused
ASOUND=$T/run/x7-asound.conf
rm -f "$ASOUND" "$PNAT/expect-asound" "$PLR/expect-asound"
pbox --port native -- nat bin/nat asound "$T" "$TUID"
results "a native port with no ALSA override (MONO)"
printf '%s\n' "$ASOUND_TEXT" > "$ASOUND"
printf '%s\n' "$ASOUND_TEXT" > "$PNAT/expect-asound"
printf '%s\n' "$ASOUND_TEXT" > "$PLR/expect-asound"
pbox --port native -- nat bin/nat asound "$T" "$TUID"
results "a native port gets the console's ALSA override"
rm -f "$ASOUND"
ln -s "$T/boot/x7game/security" "$ASOUND"
: > "$PNAT/expect-asound"
pbox --port native -- nat bin/nat asound "$T" "$TUID"
results "a native port refuses a symlink ALSA override"
rm -f "$ASOUND" "$PNAT/expect-asound"

pbox --port native -- nat bin/nat native "$T" "$TUID" 'two words' '$(id) ;x'
results "a native port in the box"
grep -qx 'R arg two words' "$T/out" && grep -qxF 'R arg $(id) ;x' "$T/out" &&
	ok "native port: its arguments as they are" || bad "native port arguments"
if [ -n "$PAD_VIRT" ]; then
	grep -qx "R input $PAD_VIRT " "$T/out" &&
		ok "native port: the virtual pad only (L2/R2 there; no raw device, no volume or power)" ||
		{ grep '^R input' "$T/out"; bad "native port: input nodes"; }
fi
if [ -z "$SHM_OUT" ]; then
	echo "note: no ipcmk here: the IPC namespace is checked by the empty list inside only"
elif ipcs -m | grep -qw "$SHM_OUT"; then
	ok "the system's shared memory segment is still there outside"
else
	bad "the system's shared memory segment is gone: an IPC namespace escape"
fi
mkdir -p "$PNAT/gamedata"
pbox --port native --cwd gamedata --home home --mkdir home/.cfg --env 'FOO=a b' \
	--env LANG=C -- nat bin/nat table "$T" "$TUID"
results "a native port with the table's settings"
pbox --port native --saves-profile kid --home home --mkdir home/.cfg -- nat bin/nat \
	tableprofile "$T" "$TUID"
results "the table's settings in child mode"
[ -f "$PNAT/written" ] && [ -f "$SDN/written" ] && [ "$(cat "$S/roms/nes/game.nes")" = rom ] &&
	ok "native port: wrote its folder and its save folder, nothing else" ||
	bad "native port: the card after the run"

pbox --port native --saves-profile kid -- nat bin/nat profile "$T" "$TUID"
results "a native port with a save profile"
[ -f "$S/saves-kid/ports/nat/written" ] &&
	ok "native port, save profile: saves-kid/ports/nat" || bad "native port, save profile folder"

rm -f "$T/run/x7-emu.info" "$T/run/x7-emu.cheats"
cp "$T/run-port-cfg" "$T/run/x7-port.cfg"
echo 'x7test = "user"' > "$T/expect-cfg"
printf '%s\n' "$ASOUND_TEXT" > "$ASOUND"
pbox --port libretro --ra-config user -- lr core.so data/game.dat
results "a libretro port: RetroArch in the box"
rm -f "$ASOUND" "$PLR/expect-asound"
grep -qxF "R ra-args --verbose --config $T/run/x7-ra.cfg --appendconfig $T/usrshare/x7game/retroarch-fixed.cfg|$T/run/x7-port.cfg -L $PLR/core.so $PLR/data/game.dat" "$T/out" &&
	ok "libretro port: RetroArch's command line" ||
	{ grep '^R ra-args' "$T/out"; bad "libretro port: RetroArch's command line"; }
if [ -n "$PAD_VIRT" ]; then
	grep -qx "R input $PAD_VIRT " "$T/out" &&
		ok "libretro port: the virtual pad only, as RetroArch reads it for games" ||
		{ grep '^R input' "$T/out"; bad "libretro port: input nodes"; }
fi
want_info=$(printf 'emu=retroarch\nstate=%s/game.state%%d\ncheats=%s/cheats/core/game.cht' "$SDL" "$SDL")
[ "$(cat "$T/run/x7-emu.info" 2> /dev/null)" = "$want_info" ] &&
	ok "x7-emu.info reaches the real /run with only the lines that may pass" ||
	{ echo "got:"; cat "$T/run/x7-emu.info" 2>&1; bad "the info relay"; }
[ "$(cat "$T/run/x7-emu.cheats" 2> /dev/null)" = "$(printf '1\t1\tInfinite lives\n2\t0\tRed [31m text')" ] &&
	ok "x7-emu.cheats: cheat lines only, control characters made spaces" ||
	{ echo "got:"; od -c "$T/run/x7-emu.cheats" 2>&1 | head; bad "the cheats relay"; }
[ "$(cat "$T/run/x7-port.cfg")" = "$(cat "$T/run-port-cfg")" ] &&
	ok "the real port config untouched" || bad "the real port config changed"
ls "$T/run" | grep -qv -e '^x7-emu' -e '^x7-port.cfg$' -e '^x7-display' -e '^x7-sandbox' &&
	bad "libretro port: other files in the real /run ($(ls "$T/run" | tr '\n' ' '))" ||
	ok "libretro port: nothing else in the real /run"
echo 'x7test = "default"' > "$T/expect-cfg"
pbox --port libretro --ra-config default -- lr core.so
results "a libretro port on the image's RetroArch defaults, no content"

echo "== ports: TreeFrogUI's card layout, and a child's own folders =="
# What the ports of the collection hard-code: /mnt/sdcard/roms/ports/<id>
# (ClassiCube's texpacks, Minecraft PE's storage). The layout checks ran in
# every box above (portprobe.sh layout); here the writes: where they land
# on the card, as a port and as a child.
[ -f "$PNAT/mnt-marker" ] && [ -f "$PLR/mnt-marker" ] && [ -f "$PNAT/mcpe/x" ] && [ -f "$PLR/mcpe/x" ] &&
	ok "a core's writes, through /mnt or relative to its folder, land in the port's folder on the card" ||
	bad "writes through the layout (marker or ./mcpe/x missing on the card)"
[ ! -e "$S/roms/ports/other/mnt-marker" ] && [ "$(cat "$S/roms/ports/other/secret")" = secret ] &&
	ok "the other port's folder is untouched" || bad "the other port's folder"
rm -rf "$PNAT/games" "$PLR/games"
pbox --port native --private games -- nat bin/nat private "$T" "$TUID"
results "a native port with a private folder, not a child: its own folder"
[ -f "$PNAT/games/w" ] && [ -f "$PNAT/games/w2" ] && [ ! -e "$S/saves/ports/nat/data" ] &&
	ok "not a child: games/ is the port's own folder on the card" || bad "private folder, parent"
rm -rf "$PNAT/games" "$PNAT/mcpe"
pbox --port native --saves-profile kid --private games -- nat bin/nat private "$T" "$TUID"
results "a native port as a child, games/ private"
CH=$S/saves-kid/ports/nat/data/games
[ -f "$CH/w" ] && [ -f "$CH/w2" ] && [ ! -e "$PNAT/games/w" ] && [ ! -e "$PNAT/games/w2" ] &&
	[ -f "$PNAT/mcpe/x" ] &&
	ok "a child's games/ is in saves-kid/ports/nat/data, the parent's folder has none of it (an empty games/); what is not private stays in the port's folder" ||
	{ find "$S/saves-kid" "$PNAT" -name 'w*' -o -name x | head; bad "a child's private folder"; }
rm -rf "$PLR/games" "$PLR/mcpe"
touch "$T/probe-private"
cp "$T/run-port-cfg" "$T/run/x7-port.cfg"
echo 'x7test = "user"' > "$T/expect-cfg"
pbox --port libretro --ra-config user --saves-profile kid --private games -- lr core.so data/game.dat
rm -f "$T/probe-private"
results "a libretro port as a child, games/ private"
CH=$S/saves-kid/ports/lr/data/games
[ -f "$CH/w" ] && [ -f "$CH/w2" ] && [ ! -e "$PLR/games/w" ] && [ -f "$PLR/mcpe/x" ] &&
	ok "a child's libretro port: games/ in saves-kid/ports/lr/data, not the parent's" ||
	{ find "$S/saves-kid" "$PLR" -name 'w*' -o -name x | head; bad "a libretro child's private folder"; }
rm -f "$T/run/x7-port.cfg"
pbox --port native --private ../x -- nat bin/nat
refused "a private folder out of the port's" "private folder"
pbox --port native --private a --private b --private c --private d --private e -- nat bin/nat
refused "five private folders" "private folders"
pbox --private games -- probe run.sh
refused "a private folder for an app" "to an app"

echo "== ports: fail closed =="
pbox --port native --area games:ro -- nat bin/nat
refused "a port with an app's grant" "combine --port"
pbox --port native --display -- nat bin/nat
refused "a port with --display" "combine --port"
pbox --port native -- Nat bin/nat
refused "a port id with capitals" "as a port id"
pbox --port native -- .. bin/nat
refused "the port id .." "as a port id"
pbox --port native -- nat ../lr/core.so
refused "a program path with .." "as the port's program"
pbox --port native -- nat /bin/sh
refused "an absolute program path" "as the port's program"
pbox --port native -- nat portprobe.sh
refused "a script as a native port's program" "ELF"
pbox --port native -- nat bin
refused "a folder as the program" "not a plain file"
pbox --port native -- nat nothere
refused "a program that is not there" "find the port's program"
pbox --port libretro --ra-config user -- lr data/game.dat
refused "a core that is not an ELF" "ELF"
pbox --port libretro --ra-config user -- lr bin/../core.so
refused "a core path with .." "as the port's core"
pbox --port libretro -- lr core.so
refused "RetroArch without --ra-config" "without --ra-config"
pbox --port native --ra-config user -- nat bin/nat
refused "--ra-config for a native port" "native port"
pbox --ra-config user -- probe run.sh
refused "--ra-config for an app" "to an app"
pbox --port libretro --ra-config user -- lr core.so data/game.dat more
refused "two content paths" "more than one content"
pbox --port libretro --ra-config user -- lr core.so nothere.dat
refused "content that is not there" "find the content"
pbox --port native -- nat bin/nat 1 2 3 4 5 6 7 8 9
refused "nine arguments" "at most 8"
pbox --port retro -- nat bin/nat
refused "a port type that is neither" "read the request"
for e in PATH=/x LD_PRELOAD=/x LD_LIBRARY_PATH=/x HOME=/x TF_DRIVER=/x \
	SDL_VIDEODRIVER=fbcon X7_SAVE_DIR=/x 'lower=x' '1X=x' 'A B=x' NOVALUE \
	"X=$(printf 'a\nb')"; do
	pbox --port native --env "$e" -- nat bin/nat
	refused "the table may not set '${e%%=*}'" "for the port"
done
pbox --port native --cwd ../lr -- nat bin/nat
refused "a working folder out of the port's" "working folder"
pbox --port native --cwd nothere -- nat bin/nat
refused "a working folder that is not there" "find the working folder"
pbox --port native --home /root -- nat bin/nat
refused "an absolute home" "home folder"
pbox --port native --mkdir ../../x -- nat bin/nat
refused "a folder to make out of the port's" "make the folder"
pbox --port native --cwd a --cwd b -- nat bin/nat
refused "two working folders" "read the request"
pbox --port libretro --ra-config user --env A=b -- lr core.so
refused "a native setting for a libretro port" "native port's settings"
pbox --cwd x -- probe run.sh
refused "a port's setting for an app" "to an app"
mv "$T/x7-tfdriver.so" "$T/tf.away"
pbox --port native -- nat bin/nat
refused "no x7-tfdriver.so" "x7-tfdriver.so"
mv "$T/tf.away" "$T/x7-tfdriver.so"
pbox --port native -- nosuch bin/nat
refused "no such port" "open the port folder"
rm -f "$T/run/x7-port.cfg"
pbox --port libretro --ra-config user -- lr core.so
refused "no /run/x7-port.cfg from x7-launch" "x7-port.cfg"
cp "$T/run-port-cfg" "$T/run/x7-port.cfg"
mv "$S/system/retroarch/retroarch.cfg" "$T/racfg.away"
pbox --port libretro --ra-config user -- lr core.so
refused "no user RetroArch config" "RetroArch config"
mv "$T/racfg.away" "$S/system/retroarch/retroarch.cfg"
rm -f "$T/run/x7-port.cfg"
# links: a tree of their own on the test directory's disk (FAT32 has
# none; the app tests above left share2/roms a link to /etc, so nothing
# here may be made through that tree)
S3=$T/share3
mkdir "$S3" "$S3/roms" "$S3/roms/ports" "$S3/roms/ports/pl" "$S3/roms/ports/pl/bin" \
	"$S3/roms/ports/real" "$S3/roms/ports/real/bin" "$S3/saves" "$T/elsewhere3" ||
	bad "the link test tree"
build_port "$T/x7-sandbox-port3" "$S3" || bad "the third port test build"
PSB=$T/x7-sandbox-port3
cp "$PNAT/bin/nat" "$S3/roms/ports/real/bin/nat"
ln -s /bin/sh "$S3/roms/ports/pl/bin/sh"
ln -s /usr/bin "$S3/roms/ports/pl/usrbin"
ln -s real "$S3/roms/ports/linked"
pbox --port native -- pl bin/sh
refused "a program that is a link" "find the port's program"
pbox --port native -- pl usrbin/id
refused "a program through a linked folder" "find the port's program"
pbox --port native -- linked bin/nat
refused "a port folder that is a link" "open the port folder"
ln -s "$T/elsewhere3" "$S3/saves/ports"
pbox --port native -- real bin/nat
refused "a save folder through a link" "open the save folder"
[ -z "$(ls -A "$T/elsewhere3")" ] && ok "...and nothing was made where the link points" ||
	bad "a folder was made through the save folder's link"
rm "$S3/saves/ports"
PSB=$T/x7-sandbox-port

echo "== ports: a launcher script (TreeFrogUI's card, cubevol) =="
# x7-sandbox --port script -- <id> <file>: roms/ports/<file>, a TreeFrogUI
# launcher, run as "cubevol -- /bin/sh <script>" with the card at /mnt/sdcard:
# the port's own writable "sdcard", the games read-only. The test build's
# cubevol is a stand-in that writes what it is told to the card and execs the
# rest; the script is scriptprobe.sh, which reads its numbers from Probe.conf.
SID=probe.sh
SSD=$S/saves/ports/$SID
printf '#!/bin/sh\nprintf "%%s\\n" "$0" "$@" > "$HOME/cubevol-args"\nshift\nexec "$@"\n' \
	> "$T/cubevol-stub"
printf '#!/bin/sh\nexit 0\n' > "$T/video_player"
chmod 755 "$T/cubevol-stub" "$T/video_player"
cp "$HERE/scriptprobe.sh" "$S/roms/ports/Probe.sh"
# the kernel's screen write-combining switch, as the console's sysfs
# shows it when it is on (x7-sandbox --port script turns it off while the
# script's box runs and puts this back afterwards)
printf 'Y\n' > "$T/mmap_wc"
sconf() {	# sconf <run> <words at the card's top> <the card's top in the box> <save folder>
	local roms
	roms=$(ls -A "$S/roms" | LC_ALL=C sort | tr '\n' ' ')
	cat > "$S/roms/ports/Probe.conf" <<EOF
T='$T'
TUID='$TUID'
S='$S'
ID='$SID'
SD='$4'
RUN='$1'
WORDS='$2'
ROMS='$roms'
SAVESTOP='$3'
EOF
}
sconf 1 'cubegm cubevol-args frogui roms ' 'saves ' "$SSD"
# a mount on the card under roms (a USB stick, a tmpfs): the bind is not
# recursive, so the box shows the folder as it is under the mount
mkdir -p "$S/roms/ports/other/tmpm"
mount -t tmpfs tmpfs "$S/roms/ports/other/tmpm" && echo inside > "$S/roms/ports/other/tmpm/inside" &&
	[ -f "$S/roms/ports/other/tmpm/inside" ] || bad "the tmpfs on the card (the test below would prove nothing)"
pbox --port script -- "$SID" Probe.sh
umount "$S/roms/ports/other/tmpm"
rmdir "$S/roms/ports/other/tmpm"
results "a launcher script in the box"
[ "$(cat "$T/mmap_wc" 2>/dev/null)" = Y ] &&
	ok "launcher script: the screen's write-combining was put back after the box" ||
	{ cat "$T/mmap_wc" 2>/dev/null; bad "launcher script: mmap_wc not put back"; }
if [ -n "$PAD_VIRT" ]; then
	grep -qx "R input $PAD_VIRT " "$T/out" &&
		ok "launcher script: the virtual pad only, as for a native port" ||
		{ grep '^R input' "$T/out"; bad "launcher script: input nodes"; }
fi
[ "$(cat "$SSD/sdcard/picoarch/Pico_emu/emu_cfg.txt" 2> /dev/null)" = v ] &&
	[ -d "$SSD/sdcard/roms" ] && [ -d "$SSD/sdcard/cubegm" ] &&
	[ -f "$SSD/sdcard/cubegm/driver_sf3500.so" ] && [ ! -s "$SSD/sdcard/cubegm/driver_sf3500.so" ] &&
	[ -f "$SSD/sdcard/cubegm/video_player" ] && [ ! -s "$SSD/sdcard/cubegm/video_player" ] &&
	[ -f "$SSD/written" ] &&
	ok "launcher script: its writes to the card's top are in saves/ports/<id>/sdcard, with the empty mount points" ||
	{ find "$SSD" | head -20; bad "launcher script: the save folder after the run"; }
[ "$(cat "$SSD/sdcard/cubevol-args" 2> /dev/null)" = "$(printf '%s\n--\n/bin/sh\n%s' "$T/cubevol-stub" "$T/mnt/sdcard/roms/ports/Probe.sh")" ] &&
	ok "launcher script: cubevol -- /bin/sh /mnt/sdcard/roms/ports/<file>" ||
	{ cat "$SSD/sdcard/cubevol-args" 2> /dev/null; bad "launcher script: cubevol's command line"; }
[ "$(cat "$S/roms/nes/game.nes")" = rom ] && [ ! -e "$S/roms/x" ] && [ ! -e "$S/x" ] &&
	[ ! -e "$S/roms/ports/other/mnt-marker" ] &&
	ok "launcher script: the games and the rest of the card untouched" ||
	bad "launcher script: the card after the run"
ls "$S/saves/ports" | grep -qx "$SID" && [ -z "$(ls -A "$S/saves/ports/other" 2> /dev/null)" ] &&
	ok "launcher script: only its own save folder was made" || bad "launcher script: save folders"
sconf 2 'cubegm cubevol-args frogui own.txt picoarch roms ' 'saves ' "$SSD"
pbox --port script -- "$SID" Probe.sh
results "the same script again: the card's top is as it was left"
# a child: saves-kid's own sdcard
sconf 1 'cubegm cubevol-args frogui roms ' 'saves-kid ' "$S/saves-kid/ports/$SID"
pbox --port script --saves-profile kid -- "$SID" Probe.sh
results "a launcher script as a child"
[ "$(cat "$S/saves-kid/ports/$SID/sdcard/picoarch/Pico_emu/emu_cfg.txt" 2> /dev/null)" = v ] &&
	ok "a child's card is in saves-kid, its own" || bad "a child's sdcard"
rm -f "$S/roms/ports/Probe.conf"

# the mount points are in the port's own writable folder: made without
# following a link, a wrong kind of entry removed when it is empty and moved
# aside (as <name>.x7-old) when it is not, so that nothing the port leaves
# there keeps it from starting again
printf '#!/bin/sh\nexit 0\n' > "$S/roms/ports/Triv.sh"
TS=$S/saves/ports/triv.sh/sdcard
pbox --port script -- triv.sh Triv.sh
[ "$brc" = 0 ] && ok "a trivial script starts (rc 0)" || { cat "$T/out"; bad "a trivial script (rc $brc)"; }
[ "$(cat "$T/mmap_wc" 2>/dev/null)" = Y ] &&
	ok "launcher script: the screen's write-combining is put back after a trivial script too" ||
	bad "launcher script: mmap_wc after a trivial script"
# a kernel without the mmap_wc switch (no file): the script still starts
rm -f "$T/mmap_wc"
pbox --port script -- triv.sh Triv.sh
[ "$brc" = 0 ] && [ ! -e "$T/mmap_wc" ] &&
	ok "launcher script: no mmap_wc switch (an older kernel): it still starts" ||
	{ cat "$T/out"; bad "launcher script without mmap_wc (rc $brc)"; }
printf 'Y\n' > "$T/mmap_wc"
rmdir "$TS/roms"
: > "$TS/roms"
pbox --port script -- triv.sh Triv.sh
[ "$brc" = 0 ] && [ -d "$TS/roms" ] && ok "an empty file where roms goes: replaced by the folder" ||
	{ cat "$T/out"; bad "an empty file at roms (rc $brc)"; }
rmdir "$TS/roms"
echo not empty > "$TS/roms"
pbox --port script -- triv.sh Triv.sh
[ "$brc" = 0 ] && [ -d "$TS/roms" ] && [ "$(cat "$TS/roms.x7-old" 2> /dev/null)" = "not empty" ] &&
	grep -q 'roms was in the way of a mount point of the card: moved aside as roms.x7-old' "$T/out" &&
	ok "a file that is not empty where roms goes: moved aside as roms.x7-old, said, the start goes on" ||
	{ cat "$T/out"; bad "a file that is not empty at roms (rc $brc)"; }
# again: nothing is replaced, whatever is already there (a file, an empty
# folder): the next name that is free is taken
rmdir "$TS/roms"
echo newer > "$TS/roms"
pbox --port script -- triv.sh Triv.sh
[ "$brc" = 0 ] && [ "$(cat "$TS/roms.x7-old" 2> /dev/null)" = "not empty" ] &&
	[ "$(cat "$TS/roms.x7-old2" 2> /dev/null)" = newer ] &&
	ok "...an older roms.x7-old that is a file is never replaced: roms.x7-old2 is next" ||
	{ cat "$T/out"; find "$TS" | head; bad "a second file at roms (rc $brc)"; }
mkdir "$TS/roms.x7-old3"
rmdir "$TS/roms"
echo third > "$TS/roms"
pbox --port script -- triv.sh Triv.sh
[ "$brc" = 0 ] && [ -d "$TS/roms.x7-old3" ] && [ "$(cat "$TS/roms.x7-old4" 2> /dev/null)" = third ] &&
	ok "...nor an empty roms.x7-old3 folder: roms.x7-old4 is next" ||
	{ cat "$T/out"; find "$TS" | head; bad "roms.x7-old4 (rc $brc)"; }
# all nine taken: the start fails, says why, and nothing is lost
for n in "" 2 3 4 5 6 7 8 9; do
	[ -e "$TS/roms.x7-old$n" ] || echo "old$n" > "$TS/roms.x7-old$n"
done
rmdir "$TS/roms" 2> /dev/null || rm -f "$TS/roms"
echo last > "$TS/roms"
pbox --port script -- triv.sh Triv.sh
refused "every name roms.x7-old ... roms.x7-old9 taken: the start fails, with the reason" "every name roms.x7-old ... roms.x7-old9 is taken"
[ "$(cat "$TS/roms")" = last ] && [ "$(cat "$TS/roms.x7-old")" = "not empty" ] &&
	ok "...and the port's files are as they were" || bad "files lost when every aside name was taken"
rm -rf "$TS"/roms.x7-old*rm -f "$TS/roms"
mkdir -p "$TS/roms"
rm "$TS/cubegm/video_player"
mkdir "$TS/cubegm/video_player"
pbox --port script -- triv.sh Triv.sh
[ "$brc" = 0 ] && [ -f "$TS/cubegm/video_player" ] &&
	ok "an empty folder where the player goes: replaced by the file" ||
	{ cat "$T/out"; bad "an empty folder at video_player (rc $brc)"; }
rm "$TS/cubegm/video_player"
mkdir "$TS/cubegm/video_player"
: > "$TS/cubegm/video_player/x"
pbox --port script -- triv.sh Triv.sh
[ "$brc" = 0 ] && [ -f "$TS/cubegm/video_player" ] && [ -f "$TS/cubegm/video_player.x7-old/x" ] &&
	ok "a folder that is not empty where the player goes: moved aside as video_player.x7-old" ||
	{ cat "$T/out"; bad "a folder that is not empty at video_player (rc $brc)"; }
rm -r "$TS/cubegm/video_player.x7-old"
# the port moves cubegm away, or makes it a file: the next start makes it again
mv "$TS/cubegm" "$TS/cubegm-mine"
pbox --port script -- triv.sh Triv.sh
[ "$brc" = 0 ] && [ -f "$TS/cubegm/video_player" ] && [ -d "$TS/cubegm-mine" ] &&
	ok "the port renamed cubegm: it is made again, the port's folder is left alone" ||
	{ cat "$T/out"; bad "a renamed cubegm (rc $brc)"; }
rm -r "$TS/cubegm" "$TS/cubegm-mine"
echo "a file" > "$TS/cubegm"
pbox --port script -- triv.sh Triv.sh
[ "$brc" = 0 ] && [ -f "$TS/cubegm/video_player" ] && [ "$(cat "$TS/cubegm.x7-old")" = "a file" ] &&
	ok "a file where cubegm goes: moved aside as cubegm.x7-old" ||
	{ cat "$T/out"; bad "a file at cubegm (rc $brc)"; }
rm -r "$TS/cubegm.x7-old"
rm -rf "$S3/saves/ports" "$T/elsewhere4"
mkdir -p "$T/elsewhere4" "$S3/saves/ports/triv.sh/sdcard" "$S3/roms/ports"
PSB=$T/x7-sandbox-port3
printf '#!/bin/sh\nexit 0\n' > "$S3/roms/ports/Triv.sh"
ln -s "$T/elsewhere4" "$S3/saves/ports/triv.sh/sdcard/cubegm"
pbox --port script -- triv.sh Triv.sh
[ "$brc" = 0 ] && [ -L "$S3/saves/ports/triv.sh/sdcard/cubegm.x7-old" ] && [ -d "$S3/saves/ports/triv.sh/sdcard/cubegm" ] &&
	ok "a link where cubegm goes: moved aside (the link itself), a folder made, the start goes on" ||
	{ cat "$T/out"; bad "a link at cubegm (rc $brc)"; }
rm -rf "$S3/saves/ports/triv.sh/sdcard/cubegm" "$S3/saves/ports/triv.sh/sdcard/roms" \
	"$S3/saves/ports/triv.sh/sdcard/cubegm.x7-old"
ln -s /etc "$S3/saves/ports/triv.sh/sdcard/roms"
pbox --port script -- triv.sh Triv.sh
[ "$brc" = 0 ] && [ -L "$S3/saves/ports/triv.sh/sdcard/roms.x7-old" ] && [ -d "$S3/saves/ports/triv.sh/sdcard/roms" ] &&
	ok "a link where roms goes: moved aside, a folder made, the start goes on" ||
	{ cat "$T/out"; bad "a link at roms (rc $brc)"; }
rm -rf "$S3/saves/ports/triv.sh/sdcard/roms" "$S3/saves/ports/triv.sh/sdcard/roms.x7-old"
[ -z "$(ls -A "$T/elsewhere4")" ] && ok "...and nothing was made where the links point" ||
	bad "something was made through a mount point's link"
rm -rf "$S3/saves/ports/triv.sh/sdcard"
ln -s "$T/elsewhere4" "$S3/saves/ports/triv.sh/sdcard"
pbox --port script -- triv.sh Triv.sh
[ "$brc" = 0 ] && [ -L "$S3/saves/ports/triv.sh/sdcard.x7-old" ] && [ -d "$S3/saves/ports/triv.sh/sdcard" ] &&
	ok "a link as the port's card folder: moved aside, a folder made, the start goes on" ||
	{ cat "$T/out"; bad "a link as the card folder (rc $brc)"; }
[ -z "$(ls -A "$T/elsewhere4")" ] && ok "...and nothing was made where it points" ||
	bad "something was made through the card folder's link"
rm -rf "$S3/saves/ports/triv.sh/sdcard" "$S3/saves/ports/triv.sh/sdcard.x7-old"
ln -s /bin/sh "$S3/roms/ports/Lnk.sh"
pbox --port script -- lnk.sh Lnk.sh
refused "a script that is a link" "find the script Lnk.sh"
mkfifo "$S3/roms/ports/Fifo.sh"
pbox --port script -- fifo.sh Fifo.sh
refused "a FIFO as the script (not waited on)" "not a plain file"
rm -rf "$S3/roms/ports"
ln -s /etc "$S3/roms/ports"
pbox --port script -- triv.sh Triv.sh
refused "roms/ports that is a link" "open the ports folder"
rm "$S3/roms/ports"
mkdir "$S3/roms/ports"
rm -rf "$S3/saves/ports" "$T/elsewhere4"
PSB=$T/x7-sandbox-port

# the real cubevol under the box, stopped as the console stops a game: SIGTERM
# to x7-sandbox, which has process 1 signal every process of the box at once.
# The shell of the script dies at once; the port it started (a subshell that
# traps SIGTERM and saves half a second later) must be left to finish, and the
# box must end of SIGTERM (a signal death, python's returncode -15), not by an
# exit status of 143 (the frontend: "The port stopped with error 143").
gcc -std=gnu11 -O2 -Wall -Wextra -o "$T/cubevol-real" \
	"$REPO/br2-external/package/x7-ports/src/cubevol.c" -lpthread 2>> "$T/build.err" ||
	bad "the real cubevol's test build"
cp "$T/cubevol-stub" "$T/cubevol-stub.keep"
cp "$T/cubevol-real" "$T/cubevol-stub"
cat > "$S/roms/ports/Save.sh" <<'EOF'
#!/bin/sh
# (HOME is /mnt/sdcard; the test build's card is elsewhere)
(trap 'sleep 0.5; echo saved > $HOME/saved.txt; exit 0' TERM
 echo ready > $HOME/ready
 while :; do sleep 0.1; done) &
wait
EOF
printf '#!/bin/sh\nexit 3\n' > "$S/roms/ports/Exit3.sh"
printf '#!/bin/sh\necho ready > $HOME/ready\nsleep 30 &\nexit 4\n' > "$S/roms/ports/Left.sh"
printf '#!/bin/sh\necho ready > $HOME/ready\nsleep 30\n' > "$S/roms/ports/Plain.sh"
portstop() {	# portstop <id> <file> <signal>: sigrc = how the box ended
	rm -f "$S/saves/ports/$1/sdcard/ready" "$S/saves/ports/$1/sdcard/saved.txt"
	sigrc=$(python3 -I -c 'import subprocess, sys, os, time, signal
p = subprocess.Popen([sys.argv[1], "--port", "script", "--", sys.argv[2], sys.argv[3]],
                     stdin=subprocess.DEVNULL, stdout=open(sys.argv[6], "w"), stderr=subprocess.STDOUT,
                     env={"PATH": "/usr/bin:/bin", "HOME": "/root"})
for i in range(100):
    if os.path.exists(sys.argv[4]) or p.poll() is not None:
        break
    time.sleep(0.1)
time.sleep(0.3)
if sys.argv[5] != "none":
    p.send_signal(getattr(signal, sys.argv[5]))
try:
    print(p.wait(15))
except subprocess.TimeoutExpired:
    p.kill()
    print("hang")' "$PSB" "$1" "$2" "$S/saves/ports/$1/sdcard/ready" "$3" "$T/portstop.out")
}
portstop save.sh Save.sh SIGTERM
[ "$sigrc" = -15 ] && [ "$(cat "$S/saves/ports/save.sh/sdcard/saved.txt" 2> /dev/null)" = saved ] &&
	ok "Exit Game on a script port: the port that saves at SIGTERM finished saving, and the box ended of SIGTERM (returncode $sigrc)" ||
	{ cat "$T/portstop.out"; bad "stopping a script port (returncode $sigrc, saved: $(cat "$S/saves/ports/save.sh/sdcard/saved.txt" 2> /dev/null))"; }
portstop plain.sh Plain.sh SIGTERM
[ "$sigrc" = -15 ] && ok "a script that waits for its program: asked to leave, the box ends of SIGTERM (returncode $sigrc)" ||
	bad "stopping a script that waits (returncode $sigrc)"
portstop save.sh Save.sh SIGUSR1
[ "$sigrc" = -10 ] &&
	ok "SIGUSR1 to the box is passed on like SIGTERM: the box ends of SIGUSR1 (returncode $sigrc)" ||
	bad "SIGUSR1 to a script box (returncode $sigrc)"
portstop exit3.sh Exit3.sh none
[ "$sigrc" = 3 ] && ok "a script that exits 3: the box exits 3" || bad "a script's exit status (returncode $sigrc)"
portstop left.sh Left.sh none
[ "$sigrc" = 4 ] && ok "a script that leaves a job in the background: the box ends with its status at once (returncode $sigrc)" ||
	bad "a job left behind held the box up (returncode $sigrc)"
cp "$T/cubevol-stub.keep" "$T/cubevol-stub"
rm -rf "$S/roms/ports/Save.sh" "$S/roms/ports/Exit3.sh" "$S/roms/ports/Left.sh" "$S/roms/ports/Plain.sh" \
	"$S/saves/ports/save.sh" "$S/saves/ports/plain.sh" "$S/saves/ports/exit3.sh" "$S/saves/ports/left.sh"

# fail closed
pbox --port script -- other.sh Triv.sh
refused "an id that is not the script's" "as the id of the script"
pbox --port script -- Triv.sh Triv.sh
refused "an id with a capital" "as a port id"
pbox --port script -- triv.sh ../Triv.sh
refused "a script name with .." "as the launcher script"
pbox --port script -- triv.sh nes/../Triv.sh
refused "a script name with a folder" "as the launcher script"
pbox --port script -- triv.sh Triv.txt
refused "a name that is no .sh" "as the launcher script"
pbox --port script -- triv.sh .sh
refused "just .sh" "as the launcher script"
pbox --port script -- nothere.sh Nothere.sh
refused "a script that is not there" "find the script"
pbox --port script -- triv.sh Triv.sh extra
refused "an argument for a script" "pass arguments"
pbox --port script --cwd x -- triv.sh Triv.sh
refused "a working folder for a script" "launcher script a port's settings"
pbox --port script --env A=b -- triv.sh Triv.sh
refused "a setting for a script" "launcher script a port's settings"
pbox --port script --private games -- triv.sh Triv.sh
refused "a private folder for a script" "launcher script a port's settings"
pbox --port script --ra-config user -- triv.sh Triv.sh
refused "--ra-config for a script" "--ra-config to a launcher script"
pbox --port script --area games:ro -- triv.sh Triv.sh
refused "an app's grant for a script" "combine --port"
head -c 65537 /dev/zero | tr '\0' '#' > "$S/roms/ports/Big.sh"
pbox --port script -- big.sh Big.sh
refused "a script of 64 KiB and a byte" "larger than 64 KiB"
head -c 65536 /dev/zero | tr '\0' '#' > "$S/roms/ports/Big.sh"
pbox --port script -- big.sh Big.sh
[ "$brc" = 0 ] && ok "a script of exactly 64 KiB starts" || { cat "$T/out"; bad "a 64 KiB script (rc $brc)"; }
rm -f "$S/roms/ports/Big.sh"
mkdir "$S/roms/ports/Dir.sh"
pbox --port script -- dir.sh Dir.sh
refused "a folder as the script" "not a plain file"
rmdir "$S/roms/ports/Dir.sh"
mv "$T/video_player" "$T/video_player.away"
pbox --port script -- triv.sh Triv.sh
refused "no stand-in sound player" "video_player"
mv "$T/video_player.away" "$T/video_player"
mv "$T/x7-tfdriver.so" "$T/tf.away"
pbox --port script -- triv.sh Triv.sh
refused "no x7-tfdriver.so" "x7-tfdriver.so"
mv "$T/tf.away" "$T/x7-tfdriver.so"
mv "$T/keymap.txt" "$T/keymap.away"
pbox --port script -- triv.sh Triv.sh
refused "no TreeFrogUI button map" "keymap"
pbox --port native -- nat bin/nat
refused "a native port without TreeFrogUI's button map" "keymap"
cp "$T/run-port-cfg" "$T/run/x7-port.cfg"
echo 'x7test = "user"' > "$T/expect-cfg"
pbox --port libretro --ra-config user -- lr core.so data/game.dat
results "a libretro port does not read joy_key: it starts without the button map"
mv "$T/keymap.away" "$T/keymap.txt"
rm -rf "$S/roms/ports/Probe.sh" "$S/roms/ports/Triv.sh" \
	"$S/saves/ports/triv.sh" "$SSD" "$S/saves-kid/ports/$SID"
! grep -q " $T/mnt" /proc/mounts && ok "no mount of the script boxes leaked to the console" ||
	bad "a script box's mount leaked out"

echo "== ports and apps: staying in the process group =="
# The in-game menu and standby stop a box with kill(-pid, SIGSTOP). A
# process that left the group (setsid, setpgid) would not stop: the box
# makes both fail with EPERM. esc.c tries, and its child counts in a file.
gcc -std=gnu11 -Wall -Wextra -O2 -o "$PNAT/bin/esc" "$HERE/esc.c" || bad "the escape test program"
mkdir -p "$S/apps/esc" "$S/appdata/esc"
cp "$PNAT/bin/esc" "$S/apps/esc/esc"
rm -rf "$S/appdata/esc/"* 2> /dev/null
pbox_bg() {
	env -i PATH=/usr/bin:/bin "$@" > "$T/out" 2>&1 < /dev/null &
	bp=$!
}
# esc_run <what> <dir of its files> <command...>: starts it, stops and
# continues its whole group, then ends it (how: "group" kill -KILL -pid,
# "pid" kill -KILL pid, which must take the box down too); "leaks" for the
# build without the filter: the test must see the escape
esc_run() {
	local what=$1 dir=$2 how=$3 expect=$4 c1 c2 c3 i
	shift 4
	rm -f "$dir/count" "$dir/ready" "$dir/child-done" "$dir/report"
	pbox_bg "$@"
	wait_file "$dir/ready"
	wait_file "$dir/child-done"
	sleep 0.4
	kill -STOP -- "-$bp"
	sleep 0.3
	c1=$(cat "$dir/count" 2> /dev/null)
	sleep 0.6
	c2=$(cat "$dir/count" 2> /dev/null)
	kill -CONT -- "-$bp"
	c3=$c2
	for i in $(seq 50); do
		c3=$(cat "$dir/count" 2> /dev/null)
		[ -n "$c3" ] && [ -n "$c2" ] && [ "$c3" -gt "$c2" ] && break
		sleep 0.1
	done
	case $expect in
	stops)
		[ -n "$c1" ] && [ "$c1" = "$c2" ] && [ "$c3" -gt "$c2" ] &&
			ok "$what: kill(-pid, SIGSTOP) stopped every process, SIGCONT went on ($c1 $c2 $c3)" ||
			bad "$what: the group stop ($c1 $c2 $c3)" ;;
	leaks)
		[ -n "$c1" ] && [ "$c1" != "$c2" ] &&
			ok "$what: without the filter the child ran on under SIGSTOP ($c1 $c2): the test sees an escape" ||
			bad "$what: no escape seen without the filter ($c1 $c2)" ;;
	esac
	if [ "$expect" = stops ]; then
		# the report is a file: the box is SIGKILLed below, and a
		# killed box relays no stdout
		n=$(grep -c '^R ok' "$dir/report" 2> /dev/null)
		! grep -q '^R FAIL' "$dir/report" 2> /dev/null && [ "$n" = 2 ] &&
			ok "$what: setsid(), setpgid(), perf_event_open(), io_uring and the keyring refused with EPERM, ordinary calls work, in the program and in its child" ||
			{ cat "$dir/report" 2> /dev/null; bad "$what: the escape attempts"; }
	fi
	if [ "$how" = group ]; then
		kill -KILL -- "-$bp"
	else
		kill -KILL "$bp"
	fi
	wait "$bp" 2> /dev/null
	sleep 0.4
	if pgrep -u "$TUID" -f 'esc$' > /dev/null; then
		for p in $(pgrep -u "$TUID" -f 'esc$' 2> /dev/null); do
			kill -9 "$p" 2> /dev/null
		done
		bad "$what: SIGKILL ($how) left the program or its child running"
	else
		ok "$what: SIGKILL ($how) took the whole box down"
	fi
}
PSB=$T/x7-sandbox-port
esc_run "a native port" "$SDN" group stops "$PSB" --port native -- nat bin/esc
esc_run "a native port" "$SDN" pid stops "$PSB" --port native -- nat bin/esc
esc_run "a user app" "$S/appdata/esc" group stops "$SB" -- esc esc
esc_run "a user app" "$S/appdata/esc" pid stops "$SB" -- esc esc
build_port "$T/x7-sandbox-leaky" "$S" -DSB_TEST_NO_SECCOMP || bad "the build without the filter"
esc_run "a native port" "$SDN" group leaks "$T/x7-sandbox-leaky" --port native -- nat bin/esc

echo "== ports: no IPC namespace in the kernel =="
build_port "$T/x7-sandbox-noipc" "$S" -DSB_TEST_NO_IPCNS || bad "the build without IPC namespaces"
pbox_noipc() { env -i PATH=/usr/bin:/bin "$T/x7-sandbox-noipc" "$@" > "$T/out" 2>&1 < /dev/null; brc=$?; }
pbox_noipc --port native -- nat bin/nat
[ "$brc" = 125 ] && grep -q 'ports need' "$T/out" &&
	! grep -q '^R ' "$T/out" &&
	ok "a port does not start without an IPC namespace (125): $(grep -c . "$T/out") lines" ||
	{ cat "$T/out"; bad "a port without an IPC namespace (rc $brc)"; }
pbox_noipc -- probe run.sh args "$T" "$outpid" fine
[ "$brc" = 0 ] && grep -qx 'R arg fine' "$T/out" &&
	grep -q 'no IPC namespace' "$T/out" &&
	ok "a user app still starts without one, and the log says so" ||
	{ cat "$T/out"; bad "an app without an IPC namespace (rc $brc)"; }

echo "== x7-portcfg as root: it gives up root to read the card =="
PCD=$T/pcdrop
mkdir -p "$PCD/roms/ports"
for id in open grp secret; do
	mkdir -p "$PCD/roms/ports/$id"
	python3 "$HERE/mkelf.py" "$PCD/roms/ports/$id/prog" exec
	printf '{"id": "%s", "name": "N", "launch": {"type": "native", "binary": "prog"}}' "$id" \
		> "$PCD/roms/ports/$id/config.json"
done
chmod 755 "$PCD" "$PCD/roms" "$PCD/roms/ports"
chmod 755 "$PCD/roms/ports/open"
chmod 644 "$PCD/roms/ports/open"/*
chown -R root:"$TUID" "$PCD/roms/ports/grp"
chmod 750 "$PCD/roms/ports/grp"
chmod 640 "$PCD/roms/ports/grp"/*
chmod 700 "$PCD/roms/ports/secret"
chmod 600 "$PCD/roms/ports/secret"/*
gcc -std=gnu11 -Wall -Wextra -O2 -DX7P_DROP_UID="$TUID" -DX7P_DROP_GID="$TUID" \
	-o "$T/x7-portcfg-drop" "$REPO/br2-external/package/x7-sandbox/src/x7-portcfg.c" ||
	bad "the x7-portcfg build that drops root"
dropped() {	# dropped <id> <rc wanted> <name>
	timeout 20 "$T/x7-portcfg-drop" --root "$PCD" "$1" > "$T/out" 2>&1
	[ $? = "$2" ] && ok "$3" || { cat "$T/out"; bad "$3"; }
}
dropped open 0 "root reads a world-readable port"
dropped grp 0 "...a port readable by the card's group only (it runs as that group)"
dropped secret 1 "...not a root-only folder: root is gone before the card is read"
timeout 20 "$T/x7-portcfg-drop" --root "$PCD" --list > "$T/out" 2>&1
[ "$(grep -c '^port=' "$T/out")" = 3 ] && [ "$(grep -c '^end=0$' "$T/out")" = 2 ] &&
	ok "--list drops it too: two ports read, the root-only one damaged" ||
	{ cat "$T/out"; bad "--list as root"; }

echo "== the mount options: why directories are group-writable too =="
dd if=/dev/zero of="$T/fat27.img" bs=1M count=40 status=none
mkfs.vfat -F 32 -s 1 "$T/fat27.img" > /dev/null
mkdir -p "$T/fat27"
mount -o "loop,rw,gid=$TUID,dmask=0027,fmask=0007" "$T/fat27.img" "$T/fat27"
mkdir "$T/fat27/appdata"
if $AS_APP touch "$T/fat27/appdata/f" 2> /dev/null; then
	bad "dmask=0027 let the apps group create a file: the mount ignores it"
else
	ok "dmask=0027 would leave the app unable to create a file in its data folder (so 0007)"
fi
umount "$T/fat27"
$AS_APP touch "$H/created" &&
	ok "with S05x7data's options the apps group creates files" ||
	bad "the apps group cannot create files on the test card"

echo "== sandbox (root part): $pass passed, $failn failed =="
exit $rc

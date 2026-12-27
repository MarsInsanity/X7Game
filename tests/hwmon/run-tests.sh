#!/bin/bash
# Build and run the tests for the x7-hwmon display channel and the clock
# save/restore, then the cross-compile and init-script checks. Everything is
# rebuilt from scratch under the work directory (common to tests/run.sh,
# or made and cleaned here).
set -u
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
# x7_work_init, X7_BUSYBOX, have_mips, x7_skip
. "$REPO/tests/lib/common.sh"
# X7_HWMON_SRC: another copy of x7-hwmon's folder (to see a test fail without
# its fix)
SRC=${X7_HWMON_SRC:-$REPO/br2-external/package/x7-hwmon/src}
# x7-hwmon's files: the header first, the test build joins them into one
HWMON=("$SRC"/hwmon.h "$SRC"/hwmon-*.c "$SRC"/x7-hwmon.c)
x7_work_init
# the host builds: no warning, and every memory or undefined-behaviour
# error ends the run (the children _exit, so no leak report)
HOSTCC=(gcc -std=gnu11 -Wall -Wextra -Werror -Wno-unused-function -O0 -g
	-fsanitize=address,undefined -fno-sanitize-recover=all)
export ASAN_OPTIONS=detect_leaks=0
# run a sanitized test program; its output is checked for sanitizer reports
run_checked() {	# run_checked <log> <program> [args...]
	local log=$1 st
	shift
	"$@" > "$log" 2>&1
	st=$?
	cat "$log"
	if grep -qE 'Sanitizer|runtime error' "$log"; then
		echo "FAIL: a sanitizer report in ${1##*/}"
		st=1
	fi
	return $st
}
WORK=$X7TEST_WORK/hwmon
T=$WORK/root
rc=0

rm -rf "$WORK"
mkdir -p "$T"

# --- the real source with the runtime paths pointed at $T -------------------
sed \
	-e "s|^#define BACKLIGHT[[:space:]].*|#define BACKLIGHT \"$T/backlight\"|" \
	-e "s|^#define BL_SAVED[[:space:]].*|#define BL_SAVED \"$T/brightness\"|" \
	-e "s|^#define BL_SAVED_TMP[[:space:]].*|#define BL_SAVED_TMP \"$T/brightness.tmp\"|" \
	-e "s|^#define DISPLAY_SAVED[[:space:]].*|#define DISPLAY_SAVED \"$T/display\"|" \
	-e "s|^#define DISPLAY_SAVED_TMP[[:space:]].*|#define DISPLAY_SAVED_TMP \"$T/display.tmp\"|" \
	-e "s|^#define DISPLAY_REQ[[:space:]].*|#define DISPLAY_REQ \"$T/x7-display.req\"|" \
	-e "s|^#define DISPLAY_STATE[[:space:]].*|#define DISPLAY_STATE \"$T/x7-display.state\"|" \
	-e "s|^#define DISPLAY_STATE_TMP[[:space:]].*|#define DISPLAY_STATE_TMP \"$T/x7-display.state.tmp\"|" \
	-e "s|^#define CONF[[:space:]].*|#define CONF \"$T/x7game.conf\"\n#define TROOT \"$T\"\n#define POWERED_OFF \"$T/poweroff.sh\"\n#define MARKER \"$T/powered_off\"|" \
	-e "s|^#define EVENT_LOG[[:space:]].*|#define EVENT_LOG \"$T/x7-events.log\"|" \
	-e "s|^#define MENU_UP[[:space:]].*|#define MENU_UP \"$T/x7-menu-up\"|" \
	-e "s|^#define BATTERY_STATE_TMP[[:space:]].*|#define BATTERY_STATE_TMP \"$T/x7-battery.state.tmp\"|" \
	-e "s|^#define BATTERY_STATE[[:space:]].*|#define BATTERY_STATE \"$T/x7-battery.state\"|" \
	-e "s|^#define BATTERY_SAVED_TMP[[:space:]].*|#define BATTERY_SAVED_TMP \"$T/battery.tmp\"|" \
	-e "s|^#define BATTERY_SAVED[[:space:]].*|#define BATTERY_SAVED \"$T/battery\"|" \
	-e "s|^#define BATTERY_CAPACITY[[:space:]].*|#define BATTERY_CAPACITY \"$T/capacity\"|" \
	-e "s|^#define BATTERY_STATUS[[:space:]].*|#define BATTERY_STATUS \"$T/status\"|" \
	-e "s|\"/sys/class/power_supply/charger/online\"|\"$T/charger_online\"|" \
	-e "s|^#define OVERLAY_STATE_TMP[[:space:]].*|#define OVERLAY_STATE_TMP \"$T/x7-overlay.state.tmp\"|" \
	-e "s|^#define OVERLAY_STATE[[:space:]].*|#define OVERLAY_STATE \"$T/x7-overlay.state\"|" \
	-e "s|^#define EMU_INFO[[:space:]].*|#define EMU_INFO \"$T/x7-emu.info\"|" \
	-e "s|^#define EMU_CMD[[:space:]].*|#define EMU_CMD \"$T/x7-emu.cmd\"|" \
	-e "s|^#define PROC_DIR[[:space:]].*|#define PROC_DIR \"$T/proc\"|" \
	-e "s|^#define APP_PID[[:space:]].*|#define APP_PID \"$T/x7-app.pid\"|" \
	-e "s|^#define USB_TRANSFER[[:space:]].*|#define USB_TRANSFER \"$T/x7-usb-transfer\"|" \
	-e "s|^#define STANDBY_SAVED_TMP[[:space:]].*|#define STANDBY_SAVED_TMP \"$T/x7-standby.paused.tmp\"|" \
	-e "s|^#define STANDBY_SAVED[[:space:]].*|#define STANDBY_SAVED \"$T/x7-standby.paused\"|" \
	-e "s|^#define MIXER_DEV[[:space:]].*|#define MIXER_DEV \"$T/controlC0\"|" \
	-e "s|ioctl(fd, set ? SNDRV_CTL_IOCTL_|test_ctl(fd, set ? SNDRV_CTL_IOCTL_|" \
	-e "s|^#define BATTLOG_PUB_TMP[[:space:]].*|#define BATTLOG_PUB_TMP \"$T/x7-battery.log.tmp\"|" \
	-e "s|^#define BATTLOG_PUB[[:space:]].*|#define BATTLOG_PUB \"$T/x7-battery.log\"|" \
	-e "s|^#define BATTAPPS_PUB_TMP[[:space:]].*|#define BATTAPPS_PUB_TMP \"$T/x7-battery.apps.tmp\"|" \
	-e "s|^#define BATTAPPS_PUB[[:space:]].*|#define BATTAPPS_PUB \"$T/x7-battery.apps\"|" \
	-e "s|^#define BATTLOG_RUN_TMP[[:space:]].*|#define BATTLOG_RUN_TMP \"$T/x7-battlog.tmp\"|" \
	-e "s|^#define BATTLOG_RUN[[:space:]].*|#define BATTLOG_RUN \"$T/x7-battlog\"|" \
	-e "s|^#define BATTLOG_SAVED_TMP[[:space:]].*|#define BATTLOG_SAVED_TMP \"$T/battlog.tmp\"|" \
	-e "s|^#define BATTLOG_SAVED[[:space:]].*|#define BATTLOG_SAVED \"$T/battlog\"|" \
	-e "s|^#define EMU_APP[[:space:]].*|#define EMU_APP \"$T/x7-emu.app\"|" \
	-e "s|^#define POWER_RESUME[[:space:]].*|#define POWER_RESUME \"$T/x7-power-resume\"|" \
	-e "s|^#define POSITION_BIN[[:space:]].*|#define POSITION_BIN \"$T/x7-position\"|" \
	-e "s|^#define POWER_OFF_MARK[[:space:]].*|#define POWER_OFF_MARK \"$T/x7-power-off\"|" \
	-e "s|^#define POSITION_WAIT[[:space:]].*|#define POSITION_WAIT 1|" \
	-e "s|^#define POWER_OFF_WATCH[[:space:]].*|#define POWER_OFF_WATCH 2|" \
	-e "s|\"/sbin/poweroff\"|POWERED_OFF|" \
	-e "s|ioctl(in->fd, EVIOCGRAB, |test_grab(in->fd, |g" \
	-e "s|ioctl(in->fd, EVIOCGKEY(|test_getkey(in->fd, EVIOCGKEY(|g" \
	-e "s|^#define CONF[[:space:]].*|&\nint test_grab(int fd, int on);\nint test_getkey(int fd, unsigned long req, void *bits);\nint test_ctl(int fd, unsigned long req, void *arg);\nvoid test_claimed(void);|" \
	-e '/^#include "hwmon.h"$/d' \
	"${HWMON[@]}" > "$WORK/x7-hwmon-test.c"
# no real system path may be left in the test build (a test must never
# write the PC's /run or /boot); these few are read-only or only names
left=$(grep -nE '"/(run|boot|share|etc)/' "$WORK/x7-hwmon-test.c" |
	grep -vE 'x7-usb-shell.state|x7-data.state|x7game-release|"/share"|"/share/apps/"')
[ -z "$left" ] || { echo "FAIL: real paths left in the test build:"; echo "$left"; rc=1; }
# the input grab goes to the harness, which can say EBUSY (test build only)
[ "$(grep -c 'test_grab(in->fd' "$WORK/x7-hwmon-test.c")" = 2 ] || {
	echo "could not prepare the input-grab test"; rc=1; }
# so does the key state (EVIOCGKEY), which the harness makes up
grep -q 'test_getkey(in->fd' "$WORK/x7-hwmon-test.c" || {
	echo "could not prepare the key-state test"; rc=1; }
# and the sound card's volume control (the ALSA control ioctls): the
# harness keeps the level and logs every write (test build only)
grep -q 'test_ctl(fd, set' "$WORK/x7-hwmon-test.c" &&
	grep -q "MIXER_DEV \"$T/controlC0\"" "$WORK/x7-hwmon-test.c" || {
	echo "could not prepare the mixer test"; rc=1; }
: > "$T/controlC0"

# the claim test: a hook between claiming a request and reading it, where
# the harness lets another process put a new request in place (test only)
sed -i 's|/\* read what we claimed \*/|test_claimed(); /* test-only */|' \
	"$WORK/x7-hwmon-test.c"
grep -q "test-only" "$WORK/x7-hwmon-test.c" || {
	echo "could not prepare the request-claim test"; rc=1; }

cat > "$T/poweroff.sh" <<EOF
#!/bin/sh
echo off >> "$T/order.log"
echo off > "$T/powered_off"
EOF
chmod +x "$T/poweroff.sh"

# the stand-in x7-position: says what it was run with, in order with the
# power-off above; with position-hang it never finishes (the bounded wait
# must kill it), and with position-game-pid it says whether that game runs
# again (a game paused in standby must be continued before it can save)
cat > "$T/x7-position" <<EOF
#!/bin/sh
echo "pos \$*" >> "$T/order.log"
if [ -e "$T/position-bl" ]; then
	echo "bl \$(cat "$T/backlight")" >> "$T/order.log"
fi
if [ -e "$T/position-stop-pid" ]; then
	# x7-position --banner stopped the game (and the fake proc says so)
	pid=\$(cat "$T/position-stop-pid")
	kill -STOP \$pid
	sed -i 's/^State:.*/State:\tT (stopped)/' "$T/proc/\$pid/status"
fi
if [ -e "$T/position-hang" ]; then
	echo \$\$ > "$T/position.pid"
	exec sleep 60
fi
if [ -e "$T/position-game-pid" ]; then
	pid=\$(cat "$T/position-game-pid")
	i=0
	while [ \$i -lt 100 ] && grep -q '^State:.*T' /proc/\$pid/status 2>/dev/null; do
		sleep 0.02
		i=\$((i + 1))
	done
	if grep -q '^State:.*T' /proc/\$pid/status 2>/dev/null; then
		echo stopped >> "$T/order.log"
	else
		echo running >> "$T/order.log"
	fi
fi
exit 0
EOF
chmod +x "$T/x7-position"


cp "$HERE/harness.c" "$WORK/harness.c"
echo "== host build (real code, scratch paths, fake poweroff; ASan, UBSan) =="
if "${HOSTCC[@]}" -I"$WORK" -I"$HERE" -I"$X7_COMMON_DIR" -o "$WORK/harness" \
	"$WORK/harness.c" "$X7_COMMON_DIR/x7emu.c"; then
	:
else
	echo "host build FAILED"
	rc=1
fi

echo "== tests =="
if [ -x "$WORK/harness" ]; then
	run_checked "$WORK/harness.log" "$WORK/harness" || rc=1
else
	rc=1
fi

# --- x7-padd: the real source, /dev/input a scratch folder, the device
# ioctls the test's (X7_PADD_SRC: another copy, as X7_HWMON_SRC) ----------
PADD=${X7_PADD_SRC:-$REPO/br2-external/package/x7-hwmon/src/x7-padd.c}
echo "== x7-padd =="
mkdir -p "$WORK/input"
sed \
	-e "s|\"/dev/input|\"$WORK/input|g" \
	-e "s|ioctl(fd, EVIOCG|test_evioc(fd, EVIOCG|g" \
	-e "s|^#define MAX_SRC[[:space:]].*|&\nint test_evioc(int fd, unsigned long req, void *arg);|" \
	"$PADD" > "$WORK/x7-padd-test.c"
if [ "$(grep -c 'test_evioc(fd, EVIOCG' "$WORK/x7-padd-test.c")" != 2 ]; then
	echo "could not prepare the x7-padd test"
	rc=1
elif "${HOSTCC[@]}" -I"$WORK" -o "$WORK/padd_test" "$HERE/padd_test.c"; then
	run_checked "$WORK/padd_test.log" "$WORK/padd_test" "$WORK/input" || rc=1
else
	echo "x7-padd test build FAILED"
	rc=1
fi

# --- x7-keyheld: the real source, /dev/input a scratch folder, the two device
# ioctls the test's: fake button devices that say what they have and hold
# (X7_KEYHELD_SRC: another copy, as X7_HWMON_SRC) ---------------------------
KEYHELD=${X7_KEYHELD_SRC:-$REPO/br2-external/package/x7-hwmon/src/x7-keyheld.c}
echo "== x7-keyheld =="
mkdir -p "$WORK/kinput"
sed \
	-e "s|^#define INPUT_DIR[[:space:]].*|#define INPUT_DIR \"$WORK/kinput\"|" \
	-e "s|ioctl(fd, EVIOCG|test_evioc(fd, EVIOCG|g" \
	-e "s|^#define POLL_MS[[:space:]].*|&\nint test_evioc(int fd, unsigned long req, void *arg);|" \
	"$KEYHELD" > "$WORK/x7-keyheld-test.c"
if [ "$(grep -c 'test_evioc(fd, EVIOCG' "$WORK/x7-keyheld-test.c")" != 2 ] ||
   ! grep -q "INPUT_DIR \"$WORK/kinput\"" "$WORK/x7-keyheld-test.c"; then
	echo "could not prepare the x7-keyheld test"
	rc=1
elif "${HOSTCC[@]}" -I"$WORK" -o "$WORK/keyheld_test" "$HERE/keyheld_test.c"; then
	run_checked "$WORK/keyheld_test.log" "$WORK/keyheld_test" "$WORK/kinput" || rc=1
else
	echo "x7-keyheld test build FAILED"
	rc=1
fi
# the release build keeps the real input folder (the test's is only the sed's)
if "${HOSTCC[@]}" -o "$WORK/x7-keyheld" "$KEYHELD"; then
	"$WORK/x7-keyheld" > /dev/null 2>&1
	[ $? -eq 2 ] || { echo "FAIL: x7-keyheld with no button name must exit 2"; rc=1; }
	"$WORK/x7-keyheld" NOSUCH > /dev/null 2>&1
	[ $? -eq 2 ] || { echo "FAIL: x7-keyheld with an unknown button must exit 2"; rc=1; }
	echo "x7-keyheld release build: bad use exits 2: ok"
else
	echo "x7-keyheld release build FAILED"
	rc=1
fi

# --- x7-position: the real source, its paths and its screen from the
# X7P_* test overrides; the test runs it against a fake frame buffer, a
# fake scale attribute and a fake emulator command FIFO (X7_POSITION_SRC:
# another copy, as X7_HWMON_SRC) -------------------------------------------
# The test has the frontend's positions.c in it, which reads, marks and
# removes the same files; what the two do to them step by step is the golden
# tests/positions/sequence.txt (X7_GOLDEN_UPDATE=1 writes it anew: look at
# the difference, these files are on people's cards).
POSITION=${X7_POSITION_SRC:-$REPO/br2-external/package/x7-hwmon/src/x7-position.c}
FE_SRC=${X7_SRC:-$REPO/br2-external/package/x7-frontend/src}
# the files' format and what is done to them, which both programs compile in
X7POS=("-I$X7_COMMON_DIR" "$X7_COMMON_DIR/x7pos.c" "$X7_COMMON_DIR/x7emu.c")
GOLDEN=$REPO/tests/positions
POS_WRAP=-Wl
for f in rename time open write fsync unlink mkdir; do
	POS_WRAP=$POS_WRAP,--wrap=$f
done
echo "== x7-position =="
mkdir -p "$WORK/position"
# the tests build it with -DX7P_TEST (the X7P_* overrides); the release
# binary has none, and ignores them (checked below)
if "${HOSTCC[@]}" -DX7P_TEST "$POS_WRAP" -o "$WORK/x7-position" \
	"$POSITION" "${X7POS[@]}" "$HERE/position_wrap.c"; then
	if "${HOSTCC[@]}" -iquote "$FE_SRC" "$POS_WRAP" -o "$WORK/position_test" \
		"$HERE/position_test.c" "$HERE/position_wrap.c" \
		"$FE_SRC/positions.c" "${X7POS[@]}"; then
		run_checked "$WORK/position_test.log" "$WORK/position_test" \
			"$WORK/x7-position" "$WORK/position" "$GOLDEN" \
			"$WORK/sequence.txt" || rc=1
		if [ "${X7_GOLDEN_UPDATE:-0}" = 1 ]; then
			cp "$WORK/sequence.txt" "$GOLDEN/sequence.txt"
			echo "tests/positions/sequence.txt written anew"
		fi
		if diff -u "$GOLDEN/sequence.txt" "$WORK/sequence.txt"; then
			echo "the sequence table is the golden one, $(grep -c '^  -> ' \
				"$WORK/sequence.txt") steps: ok"
		else
			echo "FAIL: the sequence table differs from tests/positions/sequence.txt"
			rc=1
		fi
	else
		echo "x7-position test build FAILED"
		rc=1
	fi
else
	echo "x7-position build FAILED"
	rc=1
fi

# --- the release x7-position (no -DX7P_TEST) must not honour the X7P_*
# overrides: pointed at a fake game and a fake data folder by the
# environment, it finds no game (the real /run is not there) and clear
# leaves the planted record alone (it works on /share, not on X7P_DATA)
echo "== x7-position: the release build ignores the test overrides =="
REL=$WORK/position-release
mkdir -p "$REL/data/system/positions" "$REL/saves"
if "${HOSTCC[@]}" -o "$WORK/x7-position-rel" "$POSITION" "${X7POS[@]}"; then
	printf 'emu=retroarch\nstate=%s/Game.state%%d\n' "$REL/saves" > "$REL/emu.info"
	: > "$REL/data/system/positions/planted.pos"
	key=$(printf 'main\nroms\nGame' | python3 -c '
import sys
h = 0xcbf29ce484222325
for b in sys.stdin.buffer.read():
    h = ((h ^ b) * 0x100000001b3) & 0xffffffffffffffff
print("%016x" % h)')
	: > "$REL/data/system/positions/$key.pos"
	mkfifo "$REL/emu.cmd"
	export X7P_DATA=$REL/data X7P_FB=$REL/fb X7P_EMU_INFO=$REL/emu.info \
		X7P_EMU_CMD=$REL/emu.cmd X7P_SCALE=$REL/scale
	if [ -e /run/x7-emu.info ]; then
		echo "skipped (a real /run/x7-emu.info exists on this machine)"
	else
		"$WORK/x7-position-rel" save roms Game > "$REL/out" 2>&1
		st=$?
		if [ $st -eq 1 ] && ! grep -q 'saved' "$REL/out" &&
		   [ -z "$(ls "$REL/data/system/positions" | grep -v -e planted.pos -e "$key.pos")" ]; then
			echo "release save ignores X7P_*: ok"
		else
			echo "FAIL: the release x7-position honoured the test overrides (exit $st)"
			rc=1
		fi
		"$WORK/x7-position-rel" clear roms Game
		if [ -e "$REL/data/system/positions/$key.pos" ]; then
			echo "release clear ignores X7P_DATA: ok"
		else
			echo "FAIL: the release x7-position clear worked on X7P_DATA"
			rc=1
		fi
	fi
	unset X7P_DATA X7P_FB X7P_EMU_INFO X7P_EMU_CMD X7P_SCALE
else
	echo "x7-position release build FAILED"
	rc=1
fi

# the position step of the power-off is bounded under 5 s in the real
# source (the tests above shorten POSITION_WAIT to 1)
echo "== x7-hwmon: the position step's bound =="
wait_s=$(sed -n 's/^#define POSITION_WAIT[[:space:]]*\([0-9][0-9]*\).*/\1/p' "${HWMON[@]}")
wait_ms=$(sed -n 's/^#define POSITION_WAIT_MS[[:space:]]*"\([0-9][0-9]*\)".*/\1/p' "${HWMON[@]}")
if [ -n "$wait_s" ] && [ -n "$wait_ms" ] && [ "$wait_s" -lt 5 ] &&
   [ "$wait_ms" -lt $((wait_s * 1000)) ]; then
	echo "POSITION_WAIT ${wait_s} s, x7-position told ${wait_ms} ms: ok"
else
	echo "FAIL: POSITION_WAIT='$wait_s' POSITION_WAIT_MS='$wait_ms' (want < 5 s, and the ms below it)"
	rc=1
fi

# the real program, in its own files. The harness runs them joined into one,
# where "static int x;" in two files is ONE variable; on the console it is
# two. So no file-scope static may have a name another file's has. (-O0:
# optimized, a small one leaves no name; one inside a function is "name.N")
echo "== x7-hwmon: its files compiled one by one and linked =="
mkdir -p "$WORK/real"
objs=()
for f in "${HWMON[@]:1}" "$X7_COMMON_DIR/x7emu.c"; do
	o=$WORK/real/$(basename "$f" .c).o
	objs+=("$o")
	gcc -std=gnu11 -Wall -Wextra -Wno-unused-parameter -Werror -O0 \
		-I"$X7_COMMON_DIR" -c -o "$o" "$f" || { echo "FAIL: ${f##*/} does not compile"; rc=1; }
done
if gcc -o "$WORK/real/x7-hwmon" "${objs[@]}"; then
	echo "x7-hwmon links from its ${#objs[@]} files: ok"
else
	echo "FAIL: x7-hwmon does not link from its files"
	rc=1
fi
nm -A "${objs[@]}" | sed 's|.*/||; s|:| |' |
	awk 'NF == 4 && $3 ~ /^[a-z]$/ && $4 !~ /\./ { print $4, $1 }' |
	sort > "$WORK/real/statics"
twice=$(cut -d' ' -f1 "$WORK/real/statics" | uniq -d)
if [ ! -s "$WORK/real/statics" ]; then
	echo "FAIL: nm shows no static name in x7-hwmon's objects"
	rc=1
elif [ -n "$twice" ]; then
	echo "FAIL: a static name in two of x7-hwmon's files (one variable in the harness, two on the console):"
	grep -wF "$twice" "$WORK/real/statics"
	rc=1
else
	echo "$(wc -l < "$WORK/real/statics") static names, none in two files: ok"
fi

echo "== MIPS cross-compile with -Wall -Wextra -Werror =="
if have_mips; then
	for f in "${HWMON[@]:1}" "$PADD" "$POSITION" "$X7_COMMON_DIR/x7pos.c" \
		"$X7_COMMON_DIR/x7emu.c" "$KEYHELD"; do
		if mipsel-linux-gnu-gcc -std=gnu11 -Wall -Wextra -Werror -O2 \
			-I"$X7_COMMON_DIR" -c "$f" -o "$WORK/mips.o"; then
			echo "clean: ${f##*/}"
		else
			echo "MIPS build FAILED: ${f##*/}"
			rc=1
		fi
	done
else
	x7_skip "the MIPS cross-compile - no mipsel-linux-gnu-gcc (install gcc-mipsel-linux-gnu)"
fi

echo "== init script syntax =="
for shell in sh dash; do
	if command -v "$shell" >/dev/null; then
		if "$shell" -n "$REPO/br2-external/board/r36sx/overlay/etc/init.d/S00x7boot"; then
			echo "$shell -n: ok"
		else
			echo "$shell -n: FAILED"
			rc=1
		fi
	else
		echo "$shell: not installed"
		rc=1
	fi
done
if [ -n "$X7_BUSYBOX" ]; then
	if "$X7_BUSYBOX" sh -n "$REPO/br2-external/board/r36sx/overlay/etc/init.d/S00x7boot"; then
		echo "busybox sh -n: ok"
	else
		echo "busybox sh -n: FAILED"
		rc=1
	fi
else
	x7_skip "BusyBox sh: none here (set X7_BUSYBOX, or put busybox on the PATH)"
fi

# --- the clock save/restore in S00x7boot, with fake mount/date -------------
clock_test() {
	local shell=$1 W=$WORK/clock-$1 ok=1 SHC=$1
	[ "$1" = busybox ] && SHC="$X7_BUSYBOX sh"

	rm -rf "$W"
	mkdir -p "$W/root/x7game" "$W/bin" "$W/etc"
	echo "volume_percent=25" > "$W/etc/x7game.conf"
	# the clock itself is saved by x7-clock (S00x7boot's stop runs it):
	# the same paths, under the same shell
	sed \
		-e "s|/boot|$W/root|g" \
		-e "s|/etc/x7game.conf|$W/etc/x7game.conf|g" \
		-e "s|/run/x7game.conf|$W/run.conf|g" \
		-e "s|/run/x7game.cfg|$W/run.cfg|g" \
		-e "s|/dev/kmsg|$W/kmsg|g" \
		-e "s|/usr/libexec/x7-clock|$SHC $W/x7-clock|g" \
		"$REPO/br2-external/board/r36sx/overlay/etc/init.d/S00x7boot" > "$W/S00x7boot"
	sed -e "s|/boot|$W/root|g" \
		"$REPO/br2-external/board/r36sx/overlay/usr/libexec/x7-clock" > "$W/x7-clock"
	# (BusyBox runs the same script: the plain busybox package takes the
	# stubs on PATH over its own applets; busybox-static would not)
	printf '#!/bin/sh\nexit 0\n' > "$W/bin/mount"
	printf '#!/bin/sh\nexit 0\n' > "$W/bin/umount"
	cat > "$W/bin/date" <<EOF
#!/bin/sh
case "\$1" in
-s) echo "\$2" > "$W/set" ;;
+%Y) cat "$W/year" ;;
*) echo "2026-12-09 12:34:56" ;;
esac
exit 0
EOF
	chmod +x "$W/bin/mount" "$W/bin/umount" "$W/bin/date"

	run_script() {
		if [ "$shell" = busybox ]; then
			PATH="$W/bin:$PATH" "$X7_BUSYBOX" sh "$W/S00x7boot" "$1"
		else
			PATH="$W/bin:$PATH" "$shell" "$W/S00x7boot" "$1"
		fi
	}

	# The clock is behind the saved time when what the start writes is older
	# than the file. (On the console it starts in 1970; here the file gets a
	# date to come.)
	saved() { cat > "$W/root/x7game/clock"; touch -d "${1:-2037-01-01}" "$W/root/x7game/clock"; }
	echo "2026-12-09 12:34:56" | saved
	run_script start
	[ "$(cat "$W/set" 2>/dev/null)" = "2026-12-09 12:34:56" ] ||
		{ echo "$shell: clock restore FAILED"; ok=0; }

	rm -f "$W/set"
	echo "2026-12-09 12:34:56" | saved 2020-01-01
	run_script start
	[ ! -e "$W/set" ] ||
		{ echo "$shell: a clock past the saved time was set back FAILED"; ok=0; }

	rm -f "$W/set"
	echo "not a clock" | saved
	run_script start
	[ ! -e "$W/set" ] ||
		{ echo "$shell: malformed clock was applied FAILED"; ok=0; }

	# a file written on a PC may have a Windows line end
	rm -f "$W/set"
	printf '2026-12-09 12:34:56\r\n' | saved
	run_script start
	[ "$(cat "$W/set" 2>/dev/null)" = "2026-12-09 12:34:56" ] ||
		{ echo "$shell: CRLF clock was not restored FAILED"; ok=0; }

	echo 2026 > "$W/year"
	rm -f "$W/root/x7game/clock"
	run_script stop
	grep -qx "2026-12-09 12:34:56" "$W/root/x7game/clock" ||
		{ echo "$shell: clock save FAILED"; ok=0; }

	echo 1970 > "$W/year"
	echo "keep me" > "$W/root/x7game/clock"
	run_script stop
	grep -qx "keep me" "$W/root/x7game/clock" ||
		{ echo "$shell: unset clock overwrote the file FAILED"; ok=0; }

	[ "$ok" = 1 ] && echo "$shell: clock save/restore ok" || rc=1
}
echo "== clock save/restore (fake mount and date) =="
clock_test sh
clock_test dash
if [ -n "$X7_BUSYBOX" ]; then
	clock_test busybox
else
	x7_skip "the clock test under BusyBox sh: none here (set X7_BUSYBOX)"
fi

# --- S00x7boot stop waits for x7-hwmon, but not forever --------------------
stop_wait_test() {
	# The fake monitor gets a name of its own for this run: with the real
	# name, the script's pidof would also find (and stop early) the fake
	# monitor of another test run going on at the same time, and that
	# monitor's wait would then look too short.
	local shell=$1 W=$WORK/stop-$1 ok=1 m0 m1 ms hw=x7hw-$$ n

	rm -rf "$W"
	mkdir -p "$W/root/x7game" "$W/bin" "$W/etc"
	echo "volume_percent=25" > "$W/etc/x7game.conf"
	sed \
		-e "s|/boot|$W/root|g" \
		-e "s|/etc/x7game.conf|$W/etc/x7game.conf|g" \
		-e "s|/run/x7game.conf|$W/run.conf|g" \
		-e "s|/run/x7game.cfg|$W/run.cfg|g" \
		-e "s|/dev/kmsg|$W/kmsg|g" \
		-e "s|pidof x7-hwmon|pidof $hw|g" \
		-e "s|/usr/libexec/x7-clock save|:|g" \
		"$REPO/br2-external/board/r36sx/overlay/etc/init.d/S00x7boot" > "$W/S00x7boot"
	[ "$(grep -c "pidof $hw" "$W/S00x7boot")" = 2 ] ||
		{ echo "$shell: could not rename the monitor for the stop-wait test FAILED"; rc=1; return; }
	printf '#!/bin/sh\nexit 0\n' > "$W/bin/mount"
	printf '#!/bin/sh\nexit 0\n' > "$W/bin/umount"
	printf '#!/bin/sh\nsleep 0.1\n' > "$W/bin/usleep"
	chmod +x "$W/bin/mount" "$W/bin/umount" "$W/bin/usleep"

	cat > "$W/helper.c" <<'EOF'
#include <fcntl.h>
#include <signal.h>
#include <stdlib.h>
#include <unistd.h>
static void on_term(int s)
{
	(void)s;
	usleep(1000000);
	_exit(0);
}
int main(int argc, char **argv)
{
	if (argc > 1 && argv[1][0] == 'n')
		signal(SIGTERM, SIG_IGN);
	else
		signal(SIGTERM, on_term);
	/* only now does SIGTERM do what the test expects: tell it so */
	if (argc > 2)
		close(open(argv[2], O_WRONLY | O_CREAT, 0644));
	for (;;)
		pause();
}
EOF
	gcc -D_DEFAULT_SOURCE -O2 -o "$W/bin/$hw" "$W/helper.c" ||
		{ echo "$shell: stop-wait helper build FAILED"; rc=1; return; }

	run_stop() {
		if [ "$shell" = busybox ]; then
			PATH="$W/bin:$PATH" "$X7_BUSYBOX" sh "$W/S00x7boot" stop
		else
			PATH="$W/bin:$PATH" "$shell" "$W/S00x7boot" stop
		fi
	}

	# Wait until the fake monitor has its SIGTERM handling set up instead
	# of a fixed pause: under load a SIGTERM sent before that ends it at
	# once, and the stop's wait would look too short. Time only the stop.
	ready() {
		n=0
		while [ ! -e "$W/ready" ] && [ $n -lt 100 ]; do
			sleep 0.1
			n=$((n + 1))
		done
		[ -e "$W/ready" ] || { echo "$shell: fake monitor never started FAILED"; ok=0; }
	}

	rm -f "$W/ready"
	"$W/bin/$hw" slow "$W/ready" &
	ready
	m0=$(date +%s%N)
	run_stop
	m1=$(date +%s%N)
	ms=$(( (m1 - m0) / 1000000 ))
	kill -0 $! 2>/dev/null && { echo "$shell: slow monitor still alive FAILED"; ok=0; kill -9 $!; }
	wait $! 2>/dev/null
	[ "$ms" -ge 900 ] || { echo "$shell: slow monitor wait too short (${ms} ms) FAILED"; ok=0; }

	rm -f "$W/ready"
	"$W/bin/$hw" never "$W/ready" &
	ready
	m0=$(date +%s%N)
	run_stop
	m1=$(date +%s%N)
	ms=$(( (m1 - m0) / 1000000 ))
	kill -0 $! 2>/dev/null || { echo "$shell: never-exiting monitor vanished FAILED"; ok=0; }
	kill -9 $! 2>/dev/null
	wait $! 2>/dev/null
	[ "$ms" -ge 1800 ] && [ "$ms" -le 8000 ] ||
		{ echo "$shell: stop wait bounds wrong (${ms} ms) FAILED"; ok=0; }

	[ "$ok" = 1 ] && echo "$shell: stop waits once, then gives up" || rc=1
}
echo "== S00x7boot stop wait for x7-hwmon =="
stop_wait_test sh
stop_wait_test dash
if [ -n "$X7_BUSYBOX" ]; then
	stop_wait_test busybox
else
	x7_skip "the stop wait under BusyBox sh: none here (set X7_BUSYBOX)"
fi

exit $rc

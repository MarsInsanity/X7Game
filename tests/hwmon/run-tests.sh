#!/bin/bash
# Build and run the tests for the x7-hwmon display channel and the clock
# save/restore, then the cross-compile and init-script checks. Everything is
# rebuilt from scratch under the work directory (common to tests/run.sh,
# or made and cleaned here).
set -u
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
SRC="$REPO/br2-external/package/x7-hwmon/src/x7-hwmon.c"
if [ -z "${X7TEST_WORK:-}" ]; then
	X7TEST_WORK=$(mktemp -d "${TMPDIR:-/tmp}/x7tests.XXXXXX")
	export X7TEST_WORK
	[ "${X7TEST_KEEP:-0}" = 1 ] || trap "rm -rf '$X7TEST_WORK'" EXIT
fi
WORK=$X7TEST_WORK/hwmon
T=$WORK/root
rc=0

rm -rf "$WORK"
mkdir -p "$T"

# --- the real source with the runtime paths pointed at $T -------------------
sed \
	-e "s|^#define BACKLIGHT[[:space:]].*|#define BACKLIGHT \"$T/backlight\"|" \
	-e "s|^#define BL_SAVED[[:space:]].*|#define BL_SAVED \"$T/brightness\"|" \
	-e "s|^#define DISPLAY_SAVED[[:space:]].*|#define DISPLAY_SAVED \"$T/display\"|" \
	-e "s|^#define DISPLAY_REQ[[:space:]].*|#define DISPLAY_REQ \"$T/x7-display.req\"|" \
	-e "s|^#define DISPLAY_STATE[[:space:]].*|#define DISPLAY_STATE \"$T/x7-display.state\"|" \
	-e "s|^#define DISPLAY_STATE_TMP[[:space:]].*|#define DISPLAY_STATE_TMP \"$T/x7-display.state.tmp\"|" \
	-e "s|^#define CONF[[:space:]].*|#define CONF \"$T/x7game.conf\"\n#define TROOT \"$T\"\n#define POWERED_OFF \"$T/poweroff.sh\"\n#define MARKER \"$T/powered_off\"|" \
	-e "s|^#define EVENT_LOG[[:space:]].*|#define EVENT_LOG \"$T/x7-events.log\"|" \
	-e "s|^#define BATTERY_STATE_TMP[[:space:]].*|#define BATTERY_STATE_TMP \"$T/x7-battery.state.tmp\"|" \
	-e "s|^#define BATTERY_STATE[[:space:]].*|#define BATTERY_STATE \"$T/x7-battery.state\"|" \
	-e "s|^#define BATTERY_SAVED_TMP[[:space:]].*|#define BATTERY_SAVED_TMP \"$T/battery.tmp\"|" \
	-e "s|^#define BATTERY_SAVED[[:space:]].*|#define BATTERY_SAVED \"$T/battery\"|" \
	-e "s|^#define BATTERY_CAPACITY[[:space:]].*|#define BATTERY_CAPACITY \"$T/capacity\"|" \
	-e "s|^#define BATTERY_STATUS[[:space:]].*|#define BATTERY_STATUS \"$T/status\"|" \
	-e "s|^#define OVERLAY_STATE_TMP[[:space:]].*|#define OVERLAY_STATE_TMP \"$T/x7-overlay.state.tmp\"|" \
	-e "s|^#define OVERLAY_STATE[[:space:]].*|#define OVERLAY_STATE \"$T/x7-overlay.state\"|" \
	-e "s|^#define EMU_INFO[[:space:]].*|#define EMU_INFO \"$T/x7-emu.info\"|" \
	-e "s|^#define EMU_CMD[[:space:]].*|#define EMU_CMD \"$T/x7-emu.cmd\"|" \
	-e "s|^#define PROC_DIR[[:space:]].*|#define PROC_DIR \"$T/proc\"|" \
	-e "s|^#define APP_PID[[:space:]].*|#define APP_PID \"$T/x7-app.pid\"|" \
	-e "s|^#define STANDBY_SAVED_TMP[[:space:]].*|#define STANDBY_SAVED_TMP \"$T/x7-standby.paused.tmp\"|" \
	-e "s|^#define STANDBY_SAVED[[:space:]].*|#define STANDBY_SAVED \"$T/x7-standby.paused\"|" \
	-e "s|^#define AMIXER[[:space:]].*|#define AMIXER \"$T/amixer.sh\"|" \
	-e "s|^#define BATTLOG_PUB_TMP[[:space:]].*|#define BATTLOG_PUB_TMP \"$T/x7-battery.log.tmp\"|" \
	-e "s|^#define BATTLOG_PUB[[:space:]].*|#define BATTLOG_PUB \"$T/x7-battery.log\"|" \
	-e "s|^#define BATTAPPS_PUB_TMP[[:space:]].*|#define BATTAPPS_PUB_TMP \"$T/x7-battery.apps.tmp\"|" \
	-e "s|^#define BATTAPPS_PUB[[:space:]].*|#define BATTAPPS_PUB \"$T/x7-battery.apps\"|" \
	-e "s|^#define BATTLOG_RUN_TMP[[:space:]].*|#define BATTLOG_RUN_TMP \"$T/x7-battlog.tmp\"|" \
	-e "s|^#define BATTLOG_RUN[[:space:]].*|#define BATTLOG_RUN \"$T/x7-battlog\"|" \
	-e "s|^#define BATTLOG_SAVED_TMP[[:space:]].*|#define BATTLOG_SAVED_TMP \"$T/battlog.tmp\"|" \
	-e "s|^#define BATTLOG_SAVED[[:space:]].*|#define BATTLOG_SAVED \"$T/battlog\"|" \
	-e "s|^#define EMU_APP[[:space:]].*|#define EMU_APP \"$T/x7-emu.app\"|" \
	-e "s|\"/sbin/poweroff\"|POWERED_OFF|" \
	-e "s|ioctl(in->fd, EVIOCGRAB, |test_grab(in->fd, |g" \
	-e "s|^#define CONF[[:space:]].*|&\nint test_grab(int fd, int on);|" \
	"$SRC" > "$WORK/x7-hwmon-test.c"
# the input grab goes to the harness, which can say EBUSY (test build only)
[ "$(grep -c 'test_grab(in->fd' "$WORK/x7-hwmon-test.c")" = 2 ] || {
	echo "could not prepare the input-grab test"; rc=1; }

# make the claim test deterministic: slow the read after the request has been
# claimed (test build only)
sed -i 's|/\* read what we claimed \*/|usleep(300000); /* test-only */|' \
	"$WORK/x7-hwmon-test.c"
grep -q "test-only" "$WORK/x7-hwmon-test.c" || {
	echo "could not prepare the request-claim test"; rc=1; }

cat > "$T/poweroff.sh" <<EOF
#!/bin/sh
echo off > "$T/powered_off"
EOF
chmod +x "$T/poweroff.sh"

# the mixer: logs the level set, the state of the paused test process at that
# moment (T = stopped) and the backlight, so the order can be checked
cat > "$T/amixer.sh" <<EOF
#!/bin/sh
for a; do v=\$a; done
st=-
if [ -f "$T/childpid" ]; then
	st=\$(sed -n 's/^State:[[:space:]]*\\(.\\).*/\\1/p' "/proc/\$(cat "$T/childpid")/status" 2>/dev/null)
fi
# was the paused process already in the recovery file?
saved=none
if [ -f "$T/childpid" ] && grep -q "^pid=\$(cat "$T/childpid") " "$T/x7-standby.paused" 2>/dev/null; then
	saved=saved
fi
echo "\$v \${st:--} \$(cat "$T/backlight" 2>/dev/null) \$saved" >> "$T/amixer.log"
EOF
chmod +x "$T/amixer.sh"

cp "$HERE/harness.c" "$WORK/harness.c"
echo "== host build (real code, scratch paths, fake poweroff) =="
if gcc -std=gnu11 -Wall -Wextra -Wno-unused-function -O0 \
	-I"$WORK" -o "$WORK/harness" "$WORK/harness.c"; then
	:
else
	echo "host build FAILED"
	rc=1
fi

echo "== tests =="
if [ -x "$WORK/harness" ]; then
	"$WORK/harness" || rc=1
else
	rc=1
fi

echo "== MIPS cross-compile with -Wall -Wextra =="
if command -v mipsel-linux-gnu-gcc >/dev/null; then
	if mipsel-linux-gnu-gcc -std=gnu11 -Wall -Wextra -O2 -c "$SRC" \
		-o "$WORK/x7-hwmon-mips.o"; then
		echo "clean"
	else
		echo "MIPS build FAILED"
		rc=1
	fi
else
	echo "SKIP: the MIPS cross-compile - no mipsel-linux-gnu-gcc (install gcc-mipsel-linux-gnu)"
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
if [ -x /tmp/bbx/usr/bin/busybox ]; then
	if /tmp/bbx/usr/bin/busybox sh -n "$REPO/br2-external/board/r36sx/overlay/etc/init.d/S00x7boot"; then
		echo "busybox sh -n: ok"
	else
		echo "busybox sh -n: FAILED"
		rc=1
	fi
fi

# --- the clock save/restore in S00x7boot, with fake mount/date -------------
clock_test() {
	local shell=$1 W=$WORK/clock-$1 ok=1

	rm -rf "$W"
	mkdir -p "$W/root/x7game" "$W/bin" "$W/etc"
	echo "volume_percent=25" > "$W/etc/x7game.conf"
	sed \
		-e "s|/boot|$W/root|g" \
		-e "s|/etc/x7game.conf|$W/etc/x7game.conf|g" \
		-e "s|/run/x7game.conf|$W/run.conf|g" \
		-e "s|/run/x7game.cfg|$W/run.cfg|g" \
		-e "s|/dev/kmsg|$W/kmsg|g" \
		"$REPO/br2-external/board/r36sx/overlay/etc/init.d/S00x7boot" > "$W/S00x7boot"
	if [ "$shell" = busybox ]; then
		# BusyBox sh prefers its own mount/umount/date applets over PATH; the
		# clock logic is what this test is about, so use the fake date
		sed -i 's|^[[:space:]]*if mount -t vfat.*then$|if true; then|; s|^[[:space:]]*umount .*|:|' "$W/S00x7boot"
		sed -i "s|\\([^A-Za-z_]\\)date |\\1$W/bin/date |g" "$W/S00x7boot"
	fi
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
			PATH="$W/bin:$PATH" busybox sh "$W/S00x7boot" "$1"
		else
			PATH="$W/bin:$PATH" "$shell" "$W/S00x7boot" "$1"
		fi
	}

	echo 1970 > "$W/year"
	echo "2026-12-09 12:34:56" > "$W/root/x7game/clock"
	run_script start
	[ "$(cat "$W/set" 2>/dev/null)" = "2026-12-09 12:34:56" ] ||
		{ echo "$shell: clock restore FAILED"; ok=0; }

	rm -f "$W/set"
	echo "not a clock" > "$W/root/x7game/clock"
	run_script start
	[ ! -e "$W/set" ] ||
		{ echo "$shell: malformed clock was applied FAILED"; ok=0; }

	# a file written on a PC may have a Windows line end
	rm -f "$W/set"
	printf '2026-12-09 12:34:56\r\n' > "$W/root/x7game/clock"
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
if [ -x /tmp/bbx/usr/bin/busybox ]; then
	PATH="/tmp/bbx/usr/bin:$PATH" clock_test busybox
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
		"$REPO/br2-external/board/r36sx/overlay/etc/init.d/S00x7boot" > "$W/S00x7boot"
	[ "$(grep -c "pidof $hw" "$W/S00x7boot")" = 2 ] ||
		{ echo "$shell: could not rename the monitor for the stop-wait test FAILED"; rc=1; return; }
	if [ "$shell" = busybox ]; then
		sed -i 's|^[[:space:]]*if mount -t vfat.*then$|if true; then|; s|^[[:space:]]*umount .*|:|' "$W/S00x7boot"
	fi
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
			PATH="$W/bin:$PATH" busybox sh "$W/S00x7boot" stop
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
if [ -x /tmp/bbx/usr/bin/busybox ]; then
	PATH="/tmp/bbx/usr/bin:$PATH" stop_wait_test busybox
fi

exit $rc

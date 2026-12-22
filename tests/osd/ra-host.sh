#!/bin/bash
# SIGTERM and a failing autosave on a real RetroArch: a host build of the
# patched tree (make -f Makefile.r36sx, without -mtune), with /dev/fb0 faked
# (fakefb.c) and a small core (testcore.c).
#   ra-host.sh <retroarch> <libretro-common/include> <work dir>
# run-tests.sh runs it when X7_TEST_RETROARCH names that binary.
set -u
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
RA=$1
INC=$2
D=$3
rc=0

mkdir -p "$D"
gcc -shared -fPIC -O1 -o "$D/fakefb.so" "$HERE/fakefb.c" -ldl &&
	gcc -shared -fPIC -O1 -I"$INC" -o "$D/x7test_libretro.so" "$HERE/testcore.c" ||
	{ echo "FAIL: the fake framebuffer or the test core does not build"; exit 1; }
echo x > "$D/game.bin"

start() {	# start <autosave interval> [VAR=value...]
	local every=$1 i=0
	shift
	rm -rf "$D/saves" "$D/ready" "$D/nv"
	mkdir "$D/saves"
	[ -z "${BLOCK:-}" ] || mkdir -p "$D/saves/game.srm.tmp-auto/full"
	cat > "$D/ra.cfg" <<-EOF
		video_driver = "x7fb"
		audio_driver = "null"
		input_driver = "null"
		input_joypad_driver = "null"
		menu_driver = "rgui"
		savefile_directory = "$D/saves"
		savestate_directory = "$D/saves"
		system_directory = "$D"
		sort_savefiles_by_content_enable = "false"
		sort_savefiles_enable = "false"
		config_save_on_exit = "false"
		autosave_interval = "$every"
		video_vsync = "false"
	EOF
	env "$@" HOME="$D" XDG_CONFIG_HOME="$D" LD_PRELOAD="$D/fakefb.so" \
		X7T_READY="$D/ready" X7T_NVFILE="$D/nv" \
		"$RA" --verbose -c "$D/ra.cfg" -L "$D/x7test_libretro.so" \
		"$D/game.bin" > "$D/log" 2>&1 < /dev/null &
	PID=$!
	while [ ! -e "$D/ready" ] && [ $i -lt 400 ]; do sleep 0.05; i=$((i + 1)); done
	[ -e "$D/ready" ] || { echo "FAIL: RetroArch did not start"; tail -n 30 "$D/log"; rc=1; }
}
finish() {	# finish <seconds to wait>: status in ST
	local i=0

	while kill -0 $PID 2>/dev/null && [ $i -lt $(($1 * 20)) ]; do
		sleep 0.05
		i=$((i + 1))
	done
	kill -KILL $PID 2>/dev/null
	wait $PID
	ST=$?
} 2>/dev/null	# bash's "Killed" for a job ended by a signal
saved() {
	[ "$ST" = 0 ] && [ "$(head -c 8 "$D/saves/game.srm" 2>/dev/null)" = PROGRESS ] &&
		[ -f "$D/nv" ]
}
check() {	# check <what> <command...>
	local what=$1
	shift
	if "$@"; then
		echo "ok: $what"
	else
		echo "FAIL: $what (exit $ST)"
		rc=1
	fi
}

start 0
kill -TERM $PID
finish 8
check "one SIGTERM: the SRAM and the core's own file are written" saved

# the core takes 1 s to unload: the further signals arrive during it
start 0 X7T_SLOW_MS=1000
kill -TERM $PID
sleep 0.3
kill -TERM $PID 2>/dev/null
sleep 0.2
kill -INT $PID 2>/dev/null
kill -TERM $PID 2>/dev/null
finish 8
check "SIGTERM, SIGTERM, SIGINT during the shutdown: both still written" saved

start 0 X7T_SLOW_MS=60000
t0=$(date +%s)
kill -TERM $PID
finish 20
t=$(($(date +%s) - t0))
check "a shutdown that hangs is ended by SIGALRM after about 10 s ($t s)" \
	eval '[ $ST = 142 ] && [ $t -ge 8 ] && [ $t -le 14 ]'

# the autosave's temporary file cannot be made (a directory in its place,
# not empty: the writer removes its leftovers):
# the SRAM does not change again, yet it is written once it can be
BLOCK=1 start 1
sleep 2.5
check "a failing autosave writes nothing" eval '[ ! -e "$D/saves/game.srm" ]'
rm -r "$D/saves/game.srm.tmp-auto"
sleep 2.5
kill -KILL $PID
finish 2
check "and is tried again until it succeeds" \
	eval '[ "$(head -c 8 "$D/saves/game.srm" 2>/dev/null)" = PROGRESS ]'
exit $rc

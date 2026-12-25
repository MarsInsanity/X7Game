# f_apppid.sh - "is the pid in /run/x7-app.pid really the running app?":
# x7-launch app_running() and S90x7games (both through x7-apppid.sh), x7-bench
# game_running(), launch.c app_running() and x7-hwmon app_pid_live()
# (hwmon-standby.c). The processes are real ones,
# looked up in the real /proc.

reason I-comment "x7-hwmon's comment accepts the bare name x7-sandbox too"
reason F9 "a CR after the number (no writer makes one): the shells refuse it, launch.c's atoi() stops at it; x7-hwmon refuses too"
reason F10 "text after the number: launch.c takes the number (atoi), the shells and x7-hwmon refuse the file"
reason F11 "blanks round the number: the shells' read trims them, launch.c refuses a leading one, x7-hwmon trims only spaces and newlines at the end and strtol's blanks at the start"
reason F12 "a second line: the shells read the first only, launch.c's atoi stops there, x7-hwmon refuses the file"
reason F13 "a leading zero: the shells look up /proc/0<pid> which is not there; launch.c and x7-hwmon parse the number"
reason F14 "a '+' before the number: x7-hwmon's strtol takes it, the others refuse"
reason F15 "a NUL after the number: the C readers stop there, the shells' read drops it and reads on"

# shellcheck disable=SC2046
family "app-pid" $(shell_readers launch s90 bench) fe hwmon

AP=$W/ap
PIDF=$AP/run/x7-app.pid
mkdir -p "$AP/run"

f=$W/pid-launch.sh
: >"$f"
extract_fn "$OVL/usr/bin/x7-launch" app_running "$f"
rewrite "$f" /usr/libexec/x7-apppid.sh "$OVL/usr/libexec/x7-apppid.sh"
printf 'APP_PID=%s\nif app_running; then echo running; else echo no; fi\n' "$PIDF" >>"$f"

# S90x7games: from reading the file to where it starts to use the pid
f=$W/pid-s90.sh
: >"$f"
extract "$OVL/etc/init.d/S90x7games" '^app=$' '^running\(\) \{$' "$f"
rewrite "$f" "running() {" ""
rewrite "$f" "/run/x7-app.pid" "$PIDF"
rewrite "$f" /usr/libexec/x7-apppid.sh "$OVL/usr/libexec/x7-apppid.sh"
printf 'if test -n "$app"; then echo running; else echo no; fi\n' >>"$f"

f=$W/pid-bench.sh
printf 'pidof() { return 1; }\nGAME_NAMES=none\nRUN=%s\n' "$AP/run" >"$f"
extract_fn "$OVL/usr/bin/x7-bench" game_running "$f"
printf 'if game_running >/dev/null; then echo running; else echo no; fi\n' >>"$f"

pid_answers() {
	local n s

	for s in "${SHELLS[@]}"; do
		for n in launch s90 bench; do
			ANS[$n.$s]=$(sh_run "$s" "$W/pid-$n.sh" 2>"$W/err")
		done
	done
	ANS[fe]=$(X7FE_ROOT=$AP X7FE_PROC=/proc "$BIN/pid_fe" 2>"$W/err")
	ANS[hwmon]=$(X7T_APP_PID=$PIDF "$BIN/pid_hw" 2>"$W/err")
}

# the processes
PIDS=()
start() {	# start <argv0>: sets P
	(exec -a "$1" "$BIN/pauser") &
	P=$!
	disown "$P"	# no job message when it is killed
	PIDS+=("$P")
	HELD+=("$P")
	# until the exec has happened, the cmdline is this shell's
	local i=0
	while [ "$(tr '\0' '\n' <"/proc/$P/cmdline" 2>/dev/null | head -n 1)" != "$1" ]; do
		i=$((i + 1))
		[ $i -lt 200 ] || { fail "no process as $1"; break; }
		sleep 0.02
	done
}
start /usr/bin/x7-sandbox; BOX=$P
start /share/apps/demo/run; APP=$P
start x7-sandbox; BARE=$P
start ./x7-sandbox; REL=$P
start /usr/bin/sleep; OTHER=$P
start /usr/bin/x7-sandbox-old; LOOK1=$P
start /usr/share/apps/demo/run; LOOK2=$P
start /share/appsX/run; LOOK3=$P
start /bin/sh; SHPROC=$P
"$BIN/pauser" zombie "$W/zombie.pid" &
PIDS+=("$!")
HELD+=("$!")
disown "$!"
i=0
while [ ! -s "$W/zombie.pid" ] && [ $i -lt 200 ]; do
	sleep 0.02
	i=$((i + 1))
done
ZOMBIE=$(cat "$W/zombie.pid" 2>/dev/null)
grep -q '^State:.*Z' "/proc/$ZOMBIE/status" 2>/dev/null || fail "no zombie to test with"
# a pid that was a process and is none now
"$BIN/pauser" &
DEAD=$!
kill -9 "$DEAD"
wait "$DEAD" 2>/dev/null
[ ! -e "/proc/$DEAD" ] || fail "the dead pid is still there"

pidf() {	# pidf <case> <file, printf %b> <want> [overrides]
	local name=$1 text=$2

	shift 2
	rm -rf "$PIDF"
	printf '%b' "$text" >"$PIDF"
	pid_answers
	judge "$name" "$@"
}

# the file as its writers make it, against every kind of process
pidf "the box" "$BOX\n" running
pidf "the app's own process" "$APP\n" running
pidf "a relative ./x7-sandbox" "$REL\n" running
pidf "a bare x7-sandbox" "$BARE\n" no hwmon@I-comment=running
pidf "a reused pid: something else" "$OTHER\n" no
pidf "a reused pid: a shell" "$SHPROC\n" no
pidf "x7-sandbox-old" "$LOOK1\n" no
pidf "/usr/share/apps/" "$LOOK2\n" no
pidf "/share/appsX/" "$LOOK3\n" no
pidf "a dead pid" "$DEAD\n" no
pidf "a zombie" "$ZOMBIE\n" no
pidf "pid 1" "1\n" no
pidf "pid 0" "0\n" no
pidf "-1" "-1\n" no
pidf "a kernel thread (no cmdline)" "2\n" no
pidf "a number past any pid" "99999999999999999999\n" no
# the file in odd shapes, naming the box
pidf "no final newline" "$BOX" running
pidf "CRLF" "$BOX\r\n" no fe@F9=running
pidf "a blank before" " $BOX\n" running fe@F11=no
pidf "a tab before" "\t$BOX\n" running fe@F11=no
pidf "a blank after" "$BOX \n" running
pidf "a tab after" "$BOX\t\n" running
pidf "a word after" "$BOX junk\n" no fe@F10=running
pidf "letters stuck to it" "${BOX}junk\n" no fe@F10=running
pidf "a second line" "$BOX\n$OTHER\n" running hwmon@F12=no
pidf "a leading zero" "0$BOX\n" no fe@F13=running hwmon@F13=running
pidf "a plus sign" "+$BOX\n" no hwmon@F14=running
pidf "a NUL, then junk" "$BOX\0junk\n" no fe@F15=running hwmon@F15=running
pidf "junk" 'junk\n' no
pidf "empty file" '' no
pidf "only a newline" '\n' no
pidf "a value longer than the readers' buffers" "$BOX$(head -c 60 /dev/zero | tr '\0' 9)\n" no
pidf "a very large file of digits" "$(head -c 1000000 /dev/zero | tr '\0' 7)" no
rm -rf "$PIDF"
pid_answers
judge "no file at all" no
mkdir "$PIDF"
pid_answers
judge "a folder in the file's place" no
rm -rf "$PIDF"
if [ "$(id -u)" != 0 ]; then
	printf '%s\n' "$BOX" >"$PIDF"
	chmod 000 "$PIDF"
	pid_answers
	judge "an unreadable file" no
	chmod 644 "$PIDF"
fi

kill -9 "${PIDS[@]}" 2>/dev/null
family_end

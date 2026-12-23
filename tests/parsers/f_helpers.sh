# f_helpers.sh - the sourced helpers missing or cut short (a damaged image, a
# half-applied change): what each script that uses one does then. A file cut
# inside a function ends the shell that reads it, so each reads its helper in
# a subshell; every byte of the helper is tried as the last one.
#
# x7-apppid.sh: x7-launch starts nothing beside a live process of the pid
# file's number, S90x7games ends it (never itself, its parent or the repair
# lock's owner); with no such process both go on.
# x7-uptime.sh: no time, so "Charge only" is not ended and the USB shell
# stays closed.
#
# The script runs are the product's scripts with their paths moved under $W.

H=$W/helpers
mkdir -p "$H/run"
APPPID_LIB=$OVL/usr/libexec/x7-apppid.sh

# <helper> <folder>: its every prefix, from none of it to all of it
cuts() {
	local n size

	mkdir -p "$2"
	size=$(wc -c <"$1")
	for ((n = 0; n <= size; n++)); do
		printf -v name '%05d' "$n"
		head -c "$n" "$1" >"$2/$name"
	done
}
# a string of one letter per cut, as "<count>x<letter> ..."
runs() {
	fold -w1 | uniq -c | awk '{ printf "%s%dx%s", (NR > 1 ? " " : ""), $1, $2 }'
}

# processes with a chosen argv0; run-tests.sh kills what is left
hp_start() {	# hp_start <argv0>: sets P
	local i=0

	(exec -a "$1" "$BIN/pauser") &
	P=$!
	disown "$P"
	HELD+=("$P")
	while [ "$(tr '\0' '\n' <"/proc/$P/cmdline" 2>/dev/null | head -n 1)" != "$1" ]; do
		i=$((i + 1))
		[ $i -lt 200 ] || { fail "no process as $1"; break; }
		sleep 0.02
	done
}
alive() {	# a process, and not a zombie
	grep -q '^State:[[:space:]]*[^Z[:space:]]' "/proc/$1/status" 2>/dev/null
}
"$BIN/pauser" &
HP_DEAD=$!
kill -9 "$HP_DEAD"
wait "$HP_DEAD" 2>/dev/null

# ------------------------------------------------------------- every cut
cuts "$APPPID_LIB" "$H/apppid"
N=$(wc -c <"$APPPID_LIB")

f=$H/cut-launch.sh
: >"$f"
extract_fn "$OVL/usr/bin/x7-launch" app_running "$f"
rewrite "$f" "/usr/libexec/x7-apppid.sh" '"$LIB"'
cat >>"$f" <<EOF
APP_PID=$H/cut.pid
for LIB in "\$@"; do if app_running; then printf r; else printf n; fi; done 2>/dev/null
echo
EOF
f=$H/cut-s90.sh
echo 's90() {' >"$f"
extract "$OVL/etc/init.d/S90x7games" '^app=$' '^running\(\) \{$' "$f"
rewrite "$f" "running() {" "}"
rewrite "$f" "/usr/libexec/x7-apppid.sh" '"$LIB"'
rewrite "$f" "/run/x7-app.pid" "$H/cut.pid"
cat >>"$f" <<'EOF'
for LIB in "$@"; do s90; if test -n "$app"; then printf r; else printf n; fi; done 2>/dev/null
echo
EOF

# shellcheck disable=SC2046
family "helpers/apppid-cuts" $(shell_readers launch s90)
cut_answers() {
	local n s

	for s in "${SHELLS[@]}"; do
		for n in launch s90; do
			ANS[$n.$s]=$(sh_run "$s" "$H/cut-$n.sh" "$H/apppid"/* 2>"$W/err" |
				tr -d '\n' | runs)
		done
	done
}
hp_start /usr/bin/sleep
echo "$P" >"$H/cut.pid"
cut_answers
# cut short (by more than the last newline): any live process counts (r);
# whole: the rule says this one is no app (n)
judge "a live process that is no app, every cut" "$((N - 1))xr 2xn"
echo "$HP_DEAD" >"$H/cut.pid"
cut_answers
judge "a dead pid, every cut" "$((N + 1))xn"
kill -9 "$P"
family_end

# ------------------------------------------------------- the whole scripts
head -c "$(($(grep -bo 'echo yes' "$APPPID_LIB" | cut -d: -f1) + 4))" \
	"$APPPID_LIB" >"$H/lib.cut"
head -c 100 "$APPPID_LIB" >"$H/lib.head"
: >"$H/lib.empty"
declare -A HLIB=([whole]=$APPPID_LIB [missing]=$H/none [cut]=$H/lib.cut
	[comments]=$H/lib.head [empty]=$H/lib.empty)

# the script, with no emulator running and no real /run, /tmp or log
hcopy() {	# hcopy <script> <out>
	local text

	text=$(cat "$1")
	rewrite_in() { text=${text//"$1"/"$2"}; }
	case $text in
	*/usr/libexec/x7-apppid.sh*) ;;
	*) fail "${1##*/} no longer reads x7-apppid.sh (the test's rewrite)" ;;
	esac
	rewrite_in /run/ "$H/run/"
	rewrite_in /usr/libexec/x7-apppid.sh '"$LIB"'
	rewrite_in /tmp/x7-system "$H/sys"
	rewrite_in /dev/kmsg "$H/kmsg"
	{
		echo 'pidof() { return 1; }'
		echo 'mountpoint() { return 1; }'
		echo 'sync() { :; }'
		echo 'usleep() { sleep 0.05; }'
		printf '%s\n' "$text"
	} >"$2"
}
hcopy "$OVL/usr/bin/x7-launch" "$H/x7-launch"
hcopy "$OVL/etc/init.d/S90x7games" "$H/S90x7games"

# shellcheck disable=SC2046
family "helpers/apppid-launch" $(shell_readers launch)
# x7-launch's exit: 4 a game or app runs, 3 it went on (and found no core)
start_game() {	# start_game <case> <helper state> <pid or ""> <want> [shut]
	local s

	rm -f "$H/run/x7-app.pid"
	[ -z "$3" ] || echo "$3" >"$H/run/x7-app.pid"
	for s in "${SHELLS[@]}"; do
		if [ "${5:-}" = shut ]; then	# started with no stderr at all
			XENV="LIB=${HLIB[$2]}" sh_run "$s" "$H/x7-launch" gpsp \
				/nonexistent/game.gba >/dev/null 2>&-
		else
			XENV="LIB=${HLIB[$2]}" sh_run "$s" "$H/x7-launch" gpsp \
				/nonexistent/game.gba >/dev/null 2>"$H/err.$s"
		fi
		ANS[launch.$s]=$?
	done
	judge "helper $2, $1" "$4"
}
hp_start /usr/bin/x7-sandbox
BOX=$P
hp_start /usr/bin/sleep
OTHER=$P
for st in whole missing cut comments empty; do
	start_game "the running app's pid" "$st" "$BOX" 4
	if [ "$st" = whole ]; then
		start_game "another live process" "$st" "$OTHER" 3
	else
		start_game "another live process" "$st" "$OTHER" 4
		# (the copy's path for the helper is $LIB, in the message too)
		grep -q "is missing or broken: process $OTHER is taken" "$H/err.sh" ||
			fail "helper $st: the refusal does not name the helper"
		start_game "another live process, stderr closed" "$st" \
			"$OTHER" 4 shut
	fi
	start_game "a dead pid" "$st" "$HP_DEAD" 3
	start_game "a file that is no number" "$st" junk 3
	start_game "no pid file" "$st" "" 3
done
kill -9 "$BOX" "$OTHER"
family_end

# shellcheck disable=SC2046
family "helpers/apppid-s90" $(shell_readers s90)
power_off() {	# power_off <case> <helper state> <argv0> <killed|left>
	local s

	for s in "${SHELLS[@]}"; do
		hp_start "$3"
		echo "$P" >"$H/run/x7-app.pid"
		XENV="LIB=${HLIB[$2]}" sh_run "$s" "$H/S90x7games" stop \
			>/dev/null 2>"$H/err.$s"
		[ $? = 0 ] && ANS[s90.$s]=left || ANS[s90.$s]="failed"
		if [ "${ANS[s90.$s]}" = left ] && ! alive "$P"; then
			ANS[s90.$s]=killed
		fi
		kill -9 "$P" 2>/dev/null
	done
	judge "helper $2, $1" "$4"
}
for st in whole missing cut comments empty; do
	power_off "the app is ended" "$st" /usr/bin/x7-sandbox killed
	power_off "the app's own process is ended" "$st" /share/apps/demo/run killed
	if [ "$st" = whole ]; then
		power_off "another process is left" "$st" /usr/bin/sleep left
	else
		power_off "another process of that number is ended too" "$st" \
			/usr/bin/sleep killed
	fi
done
# never ended, with the rule or without: the script itself, what runs it
# (rcK), and the owner of the repair lock (a repair past the 3 minute wait)
cat >"$H/self.sh" <<EOF
echo \$\$ >$H/run/x7-app.pid
. $H/S90x7games
EOF
cat >"$H/parent.sh" <<EOF
echo \$\$ >$H/run/x7-app.pid
"\$SH_BIN" \${SH_ARG:+"\$SH_ARG"} $H/S90x7games stop
echo "after \$?"
EOF
for st in whole missing cut comments empty; do
	for s in "${SHELLS[@]}"; do
		XENV="LIB=${HLIB[$st]}" sh_run "$s" "$H/self.sh" stop \
			>/dev/null 2>"$H/err.$s"
		ANS[s90.$s]="exit $?"
	done
	judge "helper $st, its own pid: it goes on to the end" "exit 0"
	for s in "${SHELLS[@]}"; do
		bin=$s arg=
		[ "$s" != busybox ] || { bin=$X7_BUSYBOX arg=sh; }
		v=$(XENV="LIB=${HLIB[$st]} SH_BIN=$bin SH_ARG=$arg" \
			sh_run "$s" "$H/parent.sh" 2>"$H/err.$s")
		ANS[s90.$s]="exit $?, $v"
	done
	judge "helper $st, its parent's pid: the parent is left" "exit 0, after 0"
	mkdir -p "$H/run/x7-datarepair.lock"
	for s in "${SHELLS[@]}"; do
		hp_start /usr/bin/sleep
		echo "$P" >"$H/run/x7-app.pid"
		echo "$P" >"$H/run/x7-datarepair.lock/pid"
		XENV="LIB=${HLIB[$st]}" sh_run "$s" "$H/S90x7games" stop \
			>/dev/null 2>"$H/err.$s"
		v=$?
		if alive "$P"; then v="$v left"; else v="$v killed"; fi
		ANS[s90.$s]=$v
		kill -9 "$P" 2>/dev/null
	done
	rm -rf "$H/run/x7-datarepair.lock"
	judge "helper $st, the repair lock's pid: left" "0 left"
done
family_end

# -------------------------------------------------------------- x7-uptime.sh
# x7-usb-gadget, x7-devopts and x7-usb-transfer: without it there is no time,
# so no bind is recorded, nobody calls the gadget bound for 3 s, and "Charge
# only" stays: the USB shell stays closed.
UPTIME_LIB=$OVL/usr/libexec/x7-uptime.sh
UD=$H/usb
echo '10000.00 0.00' >"$H/uptime"
cp "$UPTIME_LIB" "$H/uptime.sh"
rewrite "$H/uptime.sh" /proc/uptime "$H/uptime"
cuts "$H/uptime.sh" "$H/uptime-cuts"
N=$(wc -c <"$H/uptime.sh")

for p in gadget:usr/sbin/x7-usb-gadget devopts:usr/libexec/x7-devopts \
	transfer:usr/sbin/x7-usb-transfer; do
	f=$H/cut-${p%%:*}.sh
	: >"$f"
	extract_fn "$OVL/${p#*:}" up_cs "$f"
	rewrite "$f" /usr/libexec/x7-uptime.sh '"$LIB"'
	# t: the time; f: a status other than 0 and nothing printed
	cat >>"$f" <<'EOF'
for LIB in "$@"; do
	if v=$(up_cs); then test "$v" = 1000000 && printf t || printf X
	else test -z "$v" && printf f || printf X; fi
done 2>/dev/null
echo
EOF
done

# shellcheck disable=SC2046
family "helpers/uptime-cuts" $(shell_readers gadget devopts transfer)
for s in "${SHELLS[@]}"; do
	for n in gadget devopts transfer; do
		ANS[$n.$s]=$(sh_run "$s" "$H/cut-$n.sh" "$H/uptime-cuts"/* \
			2>"$W/err" | tr -d '\n' | runs)
	done
done
judge "every cut of the helper" "$((N - 1))xf 2xt"
family_end

# the three scripts: the helper whole, missing and cut, on "Charge only"
# with the port "not attached" for long enough to end it
head -c "$(($(grep -bo 'lo=${lo#0}' "$H/uptime.sh" | cut -d: -f1) + 3))" \
	"$H/uptime.sh" >"$H/up.cut"
declare -A ULIB=([whole]=$H/uptime.sh [missing]=$H/none [cut]=$H/up.cut)

ucopy() {	# ucopy <script> <out>: its paths under $UD, the helper $LIB
	local text

	text=$(cat "$1")
	case $text in
	*/usr/libexec/x7-uptime.sh*) ;;
	*) fail "${1##*/} no longer reads x7-uptime.sh (the test's rewrite)" ;;
	esac
	text=${text//\/usr\/libexec\/x7-uptime.sh/'"$LIB"'}
	text=${text//\/usr\/libexec\/x7-usb-shell/$UD/usb-shell}
	text=${text//\/run\//$UD/}
	text=${text//\/boot\/x7game\//$UD/}
	text=${text//\/sys\//$UD/sys/}
	text=${text//\/dev\/kmsg/$UD/kmsg}
	printf '%s\n' "$text" >"$2"
}
ucopy "$OVL/usr/libexec/x7-devopts" "$H/x7-devopts"
ucopy "$OVL/usr/sbin/x7-usb-transfer" "$H/x7-usb-transfer"
f=$H/x7-bind.sh
: >"$f"
extract_fn "$OVL/usr/sbin/x7-usb-gadget" up_cs "$f"
extract_fn "$OVL/usr/sbin/x7-usb-gadget" bind "$f"
rewrite "$f" /usr/libexec/x7-uptime.sh '"$LIB"'
rewrite "$f" /sys/class/udc "$UD/sys/class/udc"
cat >>"$f" <<EOF
BOUND=$UD/x7-usb-bound
udc_write() { return 0; }
bind && echo "bound, stamp \$(cat "\$BOUND" 2>/dev/null || echo none)"
EOF

uset() {	# Charge only chosen, the cable out, bound 4 s ago
	rm -rf "$UD"
	mkdir -p "$UD/sys/class/udc/ci_hdrc.0" \
		"$UD/sys/kernel/config/usb_gadget/x7game2"
	echo 'not attached' >"$UD/sys/class/udc/ci_hdrc.0/state"
	echo ci_hdrc.0 >"$UD/sys/kernel/config/usb_gadget/x7game2/UDC"
	echo 'usb_shell=on' >"$UD/devopts"
	: >"$UD/x7-usb-charge"
	echo 999600 >"$UD/x7-usb-bound"
	printf '#!/bin/sh\nexit 0\n' >"$UD/usb-shell"
	chmod +x "$UD/usb-shell"
}
charge() { [ -e "$UD/x7-usb-charge" ] && echo kept || echo ended; }

# shellcheck disable=SC2046
family "helpers/uptime-devopts" $(shell_readers devopts)
for st in whole missing cut; do
	for s in "${SHELLS[@]}"; do
		uset
		# a first look 3 s ago: with a time, this one ends Charge only
		echo 999650 >"$UD/x7-usb-charge.away"
		v=$(XENV="LIB=${ULIB[$st]}" sh_run "$s" "$H/x7-devopts" usb_shell \
			2>"$W/err")
		ANS[devopts.$s]="shell $v, charge $(charge)"
	done
	if [ "$st" = whole ]; then
		judge "helper $st: the cable is out" "shell on, charge ended"
	else
		judge "helper $st: the USB shell stays closed" "shell off, charge kept"
	fi
done
family_end

# shellcheck disable=SC2046
family "helpers/uptime-transfer" $(shell_readers transfer)
for st in whole missing cut; do
	for s in "${SHELLS[@]}"; do
		uset
		XENV="LIB=${ULIB[$st]}" sh_run "$s" "$H/x7-usb-transfer" unplugged \
			>/dev/null 2>"$W/err"
		ANS[transfer.$s]="exit $?, charge $(charge)"
	done
	if [ "$st" = whole ]; then
		judge "helper $st: unplugged" "exit 0, charge ended"
	else
		judge "helper $st: unplugged" "exit 0, charge kept"
	fi
done
family_end

# shellcheck disable=SC2046
family "helpers/uptime-gadget" $(shell_readers gadget)
for st in whole missing cut; do
	for s in "${SHELLS[@]}"; do
		uset	# (an old stamp must not stay for the new bind)
		ANS[gadget.$s]=$(XENV="LIB=${ULIB[$st]}" sh_run "$s" \
			"$H/x7-bind.sh" 2>"$W/err")
	done
	if [ "$st" = whole ]; then
		judge "helper $st: bind()" "bound, stamp 1000000"
	else
		judge "helper $st: bind()" "bound, stamp none"
	fi
done
family_end

# shellcheck shell=bash
# The start in two halves: rcS runs what the game list waits for, rcL the
# rest beside the list, and rcK ends an rcL that is still at it.
#   t_late         which script runs in which half and when, a start without
#                  a menu, a broken image, a power-off in the first seconds,
#                  and x7-after, which holds the USB services back
#   t_settings     x7game.cfg's lines, which S00x7boot reads without a program
#   t_folders      X7DATA's folders: S05x7data only on a card without them,
#                  S10x7folders the ones that are missing
#   t_updatelook   S06x7update starts x7-update only when there is a file
# Sourced by run-tests.sh (new_env, stub, prep, run), which runs them under
# each shell; alone: X7BOOT_ONLY=t_late.
. "$HERE/standins.sh"

# late_env <name>: rcS, rcL, rcK, x7-initrun and x7-after under $T, and for
# each start script (and three a package might bring) one that only says that
# it ran
late_env() {
	local s
	new_env "$1"
	mkdir -p "$T/late"
	for s in etc/init.d/rcS etc/init.d/rcL etc/init.d/rcK usr/libexec/x7-initrun usr/libexec/x7-after; do
		prep "$OVL/$s" "$T/libexec/${s##*/}"
		perl -pi -e '
			s{(?<![\w./-])/etc/init\.d(?![\w.-])}{$ENV{T}/late}g;
			s{(?<![\w./-])/usr/libexec/x7-initrun}{$ENV{T}/libexec/x7-initrun}g;
			s{(?<![\w./-])/dev/tty1}{$ENV{T}/tty1}g;
		' "$T/libexec/${s##*/}"
	done
	for s in $(cd "$OVL/etc/init.d" && echo S??*) S02pkg S60pkg; do
		cat > "$T/late/$s" <<EOF
#!/bin/sh
echo "$s \$1\$(test ! -e "$T/run/x7-late.done" || echo " after-done")" >> "$T/ran"
echo "text of $s"
EOF
		chmod +x "$T/late/$s"
	done
	# (a .sh script is sourced, as Buildroot does)
	echo "echo \"S70pkg.sh \$1\" >> '$T/ran'" > "$T/late/S70pkg.sh"
	# its waits are real ones
	rm -f "$T/stub/sleep" "$T/stub/usleep"
	: > "$T/ran"
}
LATE_ENV() {	# LATE_ENV <script> [args]: the command line init would run
	env -i PATH="$T/stub:$T/real" HOME="$T" BP_ROOT="$T" BP_TTY="$T/tty1" INITRUN_TTY="$T/tty1" \
		$SHC "$T/libexec/$1" "${@:2}"
}
late_rc() {	# late_rc rcS|rcL|rcK: to its end; $lrc 124: it had none
	si_run 25 env -i PATH="$T/stub:$T/real" HOME="$T" BP_ROOT="$T" BP_TTY="$T/tty1" \
		INITRUN_TTY="$T/tty1" $SHC "$T/libexec/$1" > "$T/out" 2>&1
	lrc=$?
}
late_bg() {	# late_bg <file for its output> <script> [args]: beside the test; its pid in $SI_PID
	local out=$1
	shift
	si_start env -i PATH="$T/stub:$T/real" HOME="$T" BP_ROOT="$T" BP_TTY="$T/tty1" \
		INITRUN_TTY="$T/tty1" $SHC "$T/libexec/$1" "${@:2}" > "$out" 2>&1
}
late_gone() {	# late_gone <pid> <tenths>: 0 once it is gone
	local i=0
	while kill -0 "$1" 2> /dev/null && [ $i -lt "$2" ]; do sleep 0.1; i=$((i + 1)); done
	! kill -0 "$1" 2> /dev/null
}
late_until() {	# late_until <command>: 0 as soon as it says yes, 10 s at most
	local i=0
	until "$@"; do
		[ $i -lt 100 ] || return 1
		sleep 0.1
		i=$((i + 1))
	done
}
late_ran() { cut -d' ' -f1 "$T/ran" | tr '\n' ' '; }

t_late() {
	local first second ahead p i t0
	# (a new start script has to be put into one of the two rows here: does
	# the game list need it?)
	first="S00x7boot S01x7power S05x7data S06x7update S07x7kexec S32x7display "
	second="S40x7ram S30x7audio S41x7zram S02pkg S10x7folders S20x7usb S60pkg S70pkg.sh S90x7games S99x7done "

	late_env late1
	late_rc rcS
	check "LATE rcS: the first half, in its order, and nothing else" \
		eval '[ "$lrc" = 0 ] && [ "$(late_ran)" = "$first" ]'
	check "LATE ...and keeps the kernel's messages off the game list" [ "$(cat "$T/printk")" = 1 ]
	check "LATE ...the log names each script with the time it began" \
		[ "$(grep -cE '^== S[0-9]{2}x7[a-z]+ == [0-9]+\.[0-9]+ s$' "$T/run/x7-boot-console.log")" = 6 ]
	# boot_console on: the game list has the screen by now, rcL leaves it alone
	echo on > "$T/run/x7-boot-console.on"
	cp "$T/tty1" "$T/tty1.was"
	late_bg "$T/out" rcL
	p=$SI_PID
	check "LATE rcL writes its pid down" \
		late_until eval '[ "$(cat "$T/run/x7-late.pid" 2> /dev/null)" = "$p" ]'
	sleep 1
	check "LATE ...and waits for the menu's first picture" \
		eval '[ "$(late_ran)" = "$first" ] && kill -0 "$p"'
	echo 3.21 > "$T/run/x7-menu-up"
	check "LATE ...then runs the memory, the sound, the swap, the others by name, the report last" \
		eval 'late_gone "$p" 60 && [ "$(late_ran)" = "$first$second" ]'
	check "LATE ...every script once, each with \"start\"" \
		eval '[ -z "$(sort "$T/ran" | uniq -d)" ] && ! cut -d" " -f2 "$T/ran" | grep -qvx start &&
		[ "$(wc -l < "$T/ran")" = "$(ls "$T/late" | wc -l)" ]'
	check "LATE ...says that all of them ran before the report starts" \
		eval '[ "$(grep after-done "$T/ran")" = "S99x7done start after-done" ]'
	check "LATE ...their text is in the log behind the first half's, none on the screen" \
		eval 'grep -qx "text of S01x7power" "$T/run/x7-boot-console.log" &&
		grep -qx "text of S40x7ram" "$T/run/x7-boot-console.log" && cmp -s "$T/tty1" "$T/tty1.was"'
	check "LATE ...and leaves no pid for rcK" [ ! -e "$T/run/x7-late.pid" ]

	late_env late2
	# no menu at all (75 looks of 0.2 s; 5 here)
	check "LATE rcL waits 15 s at most" grep -q 'test $n -lt 75; do' "$T/libexec/rcL"
	sed -i 's/-lt 75; do/-lt 5; do/' "$T/libexec/rcL"
	: > "$T/ran"
	late_rc rcL
	check "LATE a start without a menu gets its second half all the same" \
		eval '[ "$lrc" = 0 ] && [ "$(late_ran)" = "$second" ]'

	# straight into the game that POWER left: the CPU is its emulator's
	ahead="S40x7ram S30x7audio S41x7zram "
	late_env late9
	echo "3.21 game" > "$T/run/x7-menu-up"
	late_bg "$T/out" rcL
	p=$SI_PID
	late_until eval '[ "$(late_ran)" = "$ahead" ]'
	sleep 1
	check "LATE straight into a game: the memory, the sound and the swap, the rest waits" \
		eval '[ "$(late_ran)" = "$ahead" ] && kill -0 "$p"'
	echo emu=retroarch > "$T/run/x7-emu.info"
	check "LATE ...for its emulator, then all of it runs" \
		eval 'late_gone "$p" 60 && [ "$(late_ran)" = "$second" ]'
	late_env late10
	echo "3.21 game" > "$T/run/x7-menu-up"
	sed -i 's/-lt 75; do/-lt 5; do/' "$T/libexec/rcL"
	late_rc rcL
	check "LATE ...also when it never comes up" eval '[ "$lrc" = 0 ] && [ "$(late_ran)" = "$second" ]'
	late_env late12
	echo "3.21 game" > "$T/run/x7-menu-up"
	late_bg "$T/out" rcL
	p=$SI_PID
	check "LATE ...the same (test setup)" late_until eval '[ "$(late_ran)" = "$ahead" ]'
	echo 3.21 > "$T/run/x7-menu-up"
	check "LATE ...and no longer than the menu is away: the game did not start, or has ended" \
		eval 'late_gone "$p" 60 && [ "$(late_ran)" = "$second" ]'
	late_env late11
	echo "3.21 game" > "$T/run/x7-menu-up"
	late_bg "$T/out" rcL
	p=$SI_PID
	late_until eval '[ "$(late_ran)" = "$ahead" ]'
	echo stopping > "$T/run/x7-stopping"
	check "LATE ...and switched off in between, nothing more starts" \
		eval 'late_gone "$p" 30 && [ "$(late_ran)" = "$ahead" ]'

	# /run cannot keep the log: the scripts run without it
	late_env late3
	mkdir "$T/run/x7-boot-console.log"
	echo 3.21 > "$T/run/x7-menu-up"
	late_rc rcS
	check "LATE no log: the first half runs" eval '[ "$lrc" = 0 ] && [ "$(late_ran)" = "$first" ]'
	late_rc rcL
	check "LATE ...and the second" eval '[ "$lrc" = 0 ] && [ "$(late_ran)" = "$first$second" ]'

	# an image without x7-initrun: rcS runs them all, rcL none
	late_env late4
	rm -f "$T/libexec/x7-initrun"
	echo 3.21 > "$T/run/x7-menu-up"
	late_rc rcS
	check "LATE no x7-initrun: rcS runs every script" \
		eval '[ "$lrc" = 0 ] && [ "$(late_ran)" = "$(cd "$T/late" && printf "%s " S??*)" ]'
	cp "$T/ran" "$T/ran.was"
	late_rc rcL
	check "LATE ...rcL runs none again, and holds nothing back" \
		eval '[ "$lrc" = 0 ] && cmp -s "$T/ran" "$T/ran.was" && [ -e "$T/run/x7-late.done" ]'

	# switched off in the first seconds: rcL is at a script that takes long
	# and has left something waiting, as S40x7ram does
	late_env late5
	echo 3.21 > "$T/run/x7-menu-up"
	cat >> "$T/late/S20x7usb" <<EOF
test "\$1" = start || exit 0
"$T/real/sleep" 41 > /dev/null 2>&1 &
"$T/real/sleep" 42
EOF
	late_bg "$T/late.out" rcL
	p=$SI_PID
	i=0
	while ! grep -q '^S20x7usb start' "$T/ran" && [ $i -lt 50 ]; do sleep 0.1; i=$((i + 1)); done
	check "LATE rcL is at the USB port (test setup)" eval 'grep -q "^S20x7usb start" "$T/ran" && kill -0 "$p"'
	cp "$T/ran" "$T/ran.hangs"
	t0=$(date +%s)
	late_rc rcK
	check "LATE rcK ends rcL and everything it started, at once" \
		eval '[ "$lrc" = 0 ] && ! kill -0 -- "-$p" 2> /dev/null && [ $(($(date +%s) - t0)) -le 4 ]'
	check "LATE ...before the first stop script, and no start script runs any more" \
		eval '! grep -qE "^S(60|90|99)[^ ]* start" "$T/ran" && [ ! -e "$T/run/x7-late.done" ] &&
		! awk "\$2 == \"stop\" { s = 1 } s && \$2 == \"start\" { bad = 1 } END { exit !bad }" "$T/ran"'
	check "LATE ...every script is stopped, S00x7boot last" \
		eval '[ "$(grep -c " stop" "$T/ran")" = "$(ls "$T/late" | wc -l)" ] && [ "$(tail -n 1 "$T/ran")" = "S00x7boot stop" ]'
	# a script that never ends costs no game its memory: that one ran before
	check "LATE a script that hangs: the memory was asked for before it" \
		eval 'grep -qx "S40x7ram start" "$T/ran.hangs"'
	# (1 and 0 would name every process there is: looked at, never tried)
	check "LATE rcK takes no 0, 1 or text for a pid" \
		grep -qF "''|*[!0-9]*|0*|1) ;;" "$OVL/etc/init.d/rcK"
	for i in '' abc '12 34' 012; do
		echo "$i" > "$T/run/x7-late.pid"
		: > "$T/ran"
		late_rc rcK
		check "LATE rcK with '$i' in the pid file: the scripts are stopped" \
			eval '[ "$lrc" = 0 ] && [ "$(tail -n 1 "$T/ran")" = "S00x7boot stop" ]'
	done

	# rcK came before rcL had written its pid: its mark is there
	late_env late6
	echo 3.21 > "$T/run/x7-menu-up"
	late_rc rcK
	cp "$T/ran" "$T/ran.was"
	late_rc rcL
	check "LATE rcL that begins after rcK starts nothing, and leaves no pid" \
		eval '[ "$lrc" = 0 ] && cmp -s "$T/ran" "$T/ran.was" && [ ! -e "$T/run/x7-late.pid" ] &&
		[ ! -e "$T/run/x7-late.done" ]'
	# ...or came in the middle, and could not end it (a pid it does not take)
	late_env late7
	echo 3.21 > "$T/run/x7-menu-up"
	echo "echo 1 > '$T/run/x7-stopping'" >> "$T/late/S02pkg"
	late_rc rcL
	check "LATE ...one that is at it stops before its next script" \
		eval '[ "$lrc" = 0 ] && [ "$(late_ran)" = "S40x7ram S30x7audio S41x7zram S02pkg " ] && [ ! -e "$T/run/x7-late.pid" ]'
	# ...or while it waits for the menu (its copy here says when it does)
	late_env late8
	sed -i "s|^	*sleep 0.2 |	echo w >> $T/waits; &|" "$T/libexec/rcL"
	late_bg "$T/out" rcL
	p=$SI_PID
	check "LATE rcL is at its wait for the menu (test setup)" late_until test -s "$T/waits"
	echo stopping > "$T/run/x7-stopping"
	check "LATE ...and one that waits for the menu ends at once" \
		eval 'late_gone "$p" 20 && [ ! -s "$T/ran" ]'

	# x7-after: the USB services come after the second half
	late_env after
	printf '#!/bin/sh\necho "$# $*" >> %s/prog.ran\necho "run $*"\necho err >&2\n' "$T" > "$T/prog"
	chmod +x "$T/prog"
	late_bg "$T/after.out" x7-after "$T/prog" a 'b c'
	p=$SI_PID
	sleep 1.3
	check "LATE x7-after holds a program back" eval '[ ! -e "$T/prog.ran" ] && kill -0 "$p"'
	echo done > "$T/run/x7-late.done"
	check "LATE ...until the second half is through, then it runs with its arguments" \
		eval 'late_gone "$p" 40 && [ "$(cat "$T/after.out")" = "$(printf "run a b c\nerr")" ] && [ "$(cat "$T/prog.ran")" = "2 a b c" ]'
	rm -f "$T/prog.ran"
	late_bg "$T/after.out" x7-after -q "$T/prog" x
	check "LATE ...at once when it is; -q: what it prints is thrown away" \
		eval 'late_gone "$SI_PID" 40 && [ ! -s "$T/after.out" ] && [ "$(cat "$T/prog.ran")" = "1 x" ]'
	check "LATE ...40 s at most" grep -q 'test $n -lt 40; do' "$T/libexec/x7-after"
	sed -i 's/-lt 40; do/-lt 1; do/' "$T/libexec/x7-after"
	rm -f "$T/run/x7-late.done" "$T/prog.ran"
	late_bg "$T/after.out" x7-after "$T/prog"
	check "LATE ...so a second half that got stuck costs nobody the USB shell" \
		eval 'late_gone "$SI_PID" 40 && [ -e "$T/prog.ran" ]'
	check "LATE nothing is left running" si_end "$T/"
}

t_settings() {	# CFG: the card's x7game.cfg, read by the shell alone
	new_env settings
	local C=$T/boot/x7game/x7game.cfg
	echo volume_percent=25 > "$T/etc/x7game.conf"
	printf '%b' 'volume_percent=40\r\n# a comment\nzram_mb=64   # half of it\nbattery_off_level=\n' \
		'Bad=1\n key=1\naudio_mono=0\t \r\nx=1=2\nnzclk=900;reboot\na b\nq=$(reboot)\n\n   \n' \
		'cr\rin=the.mid-dle_\n=5\nlast=no_newline' > "$C"
	run "$T/initd/S00x7boot" start
	check "CFG the good lines, behind the defaults, without comments, blanks and Windows line ends" \
		eval '[ "$lrc" = 0 ] && [ "$(cat "$T/run/x7game.conf")" = "volume_percent=25
volume_percent=40
zram_mb=64
audio_mono=0
crin=the.mid-dle_
last=no_newline" ]'
	check "CFG every other line is named in the kernel log (the last one here)" \
		grep -qx '<5>x7game: ignored x7game.cfg line: =5' "$T/dev/kmsg"
	head -c 6000 /dev/urandom > "$C"
	run "$T/initd/S00x7boot" start
	check "CFG a file of nonsense: the start goes on, only KEY=VALUE lines get through" \
		eval '[ "$lrc" = 0 ] && ! grep -qavE "^[a-z_]+=[A-Za-z0-9_.-]+$" "$T/run/x7game.conf"'
	rm -f "$C"
	run "$T/initd/S00x7boot" start
	check "CFG no file: the defaults" [ "$(cat "$T/run/x7game.conf")" = volume_percent=25 ]
}

t_folders() {	# FOLD: X7DATA's folders do not hold the menu up
	new_env folders
	local d all S=$T/share
	rm -f "$T/sbin/x7-datapart"
	stub x7-datapart-stub 'printf "%s\n" card_sectors=4000000 start=2097152 data_sectors=1902848 too_small=0 \
	entry1=ok entry2=ours entry2_sectors=1902848 fs=exfat fs_sectors=1902848 dirty=0'
	ln -s "$T/stub/x7-datapart-stub" "$T/sbin/x7-datapart"
	: > "$T/dev/mmcblk0p4"
	prep "$OVL/etc/init.d/S10x7folders" "$T/initd/S10x7folders"
	all=$(grep -vE '^(#|$)' "$OVL/usr/share/x7game/data-folders.txt")
	fold_all() {	# every folder of the list is there, and the README
		for d in $all; do [ -d "$S/$d" ] || return 1; done
		[ -f "$S/README.txt" ]
	}
	check "FOLD the list has the two folders S05x7data asks for (test setup)" \
		eval 'printf "%s\n" "$all" | grep -qx system && printf "%s\n" "$all" | grep -q "^roms/"'
	# a card that has been used
	mkdir -p "$S/system" "$S/roms/nes"
	run "$T/initd/S05x7data" start
	check "FOLD S05x7data on a card with system and roms: mounted, no folder made" \
		eval '[ "$lrc" = 0 ] && grep -qx "$S" "$T/mounted" && [ "$(ls "$S" | tr "\n" " ")" = "roms system " ]'
	run "$T/initd/S10x7folders" start
	check "FOLD S10x7folders makes the ones that are missing" eval '[ "$lrc" = 0 ] && fold_all'
	# one of the two is missing: before the menu, as it needs them
	for d in system roms; do
		rm -rf "$S"
		mkdir -p "$S/system" "$S/roms"
		rmdir "$S/$d"
		grep -vx "$S" "$T/mounted" > "$T/mounted.new"
		mv "$T/mounted.new" "$T/mounted"
		run "$T/initd/S05x7data" start
		check "FOLD S05x7data on a card without $d makes them all" fold_all
	done
	# switched off, or the card is full, while the README is written
	rm -f "$S/README.txt"
	mv "$T/stub/cp" "$T/cp.stub"
	stub cp 'head -c 3 "$1" > "$2"; exit 1'
	run "$T/initd/S10x7folders" start
	check "FOLD a README that did not get whole is not there, and leaves nothing" \
		eval '[ "$lrc" = 0 ] && [ ! -e "$S/README.txt" ] && [ ! -e "$S/README.x7new" ]'
	mv "$T/cp.stub" "$T/stub/cp"
	echo "half a READ" > "$S/README.x7new"
	run "$T/initd/S10x7folders" start
	check "FOLD ...and comes with the next start" \
		eval 'cmp -s "$S/README.txt" "$T/usrshare/x7game/data-README.txt" && [ ! -e "$S/README.x7new" ]'
	# nothing under a /share that is not X7DATA, nothing by a system without
	# x7-data.sh, nothing at power-off
	rm -rf "$S"
	mkdir "$S"
	run "$T/initd/S10x7folders" stop
	check "FOLD S10x7folders at power-off: nothing" [ -z "$(ls -A "$S")" ]
	grep -vx "$S" "$T/mounted" > "$T/mounted.new"
	mv "$T/mounted.new" "$T/mounted"
	run "$T/initd/S10x7folders" start
	check "FOLD S10x7folders without X7DATA: nothing" eval '[ "$lrc" = 0 ] && [ -z "$(ls -A "$S")" ]'
	echo "$S" >> "$T/mounted"
	rm "$T/libexec/x7-data.sh"
	run "$T/initd/S10x7folders" start
	check "FOLD S10x7folders without x7-data.sh: nothing, exit 0" eval '[ "$lrc" = 0 ] && [ -z "$(ls -A "$S")" ]'
}

t_updatelook() {	# LOOK: x7-update is only started for an update file
	new_env updatelook
	prep "$OVL/etc/init.d/S06x7update" "$T/initd/S06x7update"
	printf '#!/bin/sh\necho "x7-update $*" >> "%s"\n' "$EV" > "$T/sbin/x7-update"
	chmod +x "$T/sbin/x7-update"
	look() {	# look <what> <times x7-update has to run>
		local times=$2
		: > "$EV"
		run "$T/initd/S06x7update" start
		check "LOOK $1" eval '[ "$lrc" = 0 ] && [ "$(grep -cx "x7-update --boot" "$EV")" = "$times" ]'
	}
	look "no file: x7-update is not started" 0
	mkdir -p "$T/share/update" "$T/share/folder.x7update"
	: > "$T/share/u.x7update.installed"
	look "a folder of that name and an installed one: not started" 0
	: > "$T/share/an update.x7update"
	look "a file in X7DATA: started once" 1
	: > "$T/share/update/b.x7update"
	look "...and once for two" 1
	rm "$T/share/an update.x7update"
	look "one in X7DATA/update: started" 1
	: > "$EV"
	run "$T/initd/S06x7update" stop
	check "LOOK nothing at power-off" eval '! has x7-update'
	# the same places as x7-update's own look
	check "LOOK it looks where x7-update does" \
		[ "$(sed -n 's/^for f in \(.*\); do$/\1/p' "$OVL/etc/init.d/S06x7update")" = \
		"$(sed -n '/^find_update()/,/^}/s/^\tfor f in \(.*\); do$/\1/p' "$OVL/usr/sbin/x7-update")" ]
}

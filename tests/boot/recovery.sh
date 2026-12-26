# shellcheck shell=bash
# The recovery test: whatever happens to the main screen program, the console
# still starts, still switches off, and an update file on the card is still
# installed. The real rcS, rcL, rcK, all the start scripts and x7-update run
# in order on the fake card, with an x7-frontend that
#   works     only says that it ran (what the others are compared with)
#   fails     exits with an error at once
#   crashes   dies of a signal at once
#   hangs     never ends and ignores SIGTERM
#   missing   is not in the image
#   garbage   fails at once, and its files on the card are nonsense
# Sourced by run-tests.sh (new_env, stub, prep, restart_into), which runs
# t_recovery under each shell; alone: X7BOOT_ONLY=t_recovery.
. "$HERE/standins.sh"


# rec_script <source> <dest>: prep(), what it leaves alone, run as a program
rec_script() {
	prep "$1" "$2"
	perl -pi -e '
		BEGIN { $T = $ENV{T} }
		s{^RUN=/run$}{RUN=$T/run};
		s{(?<![\w./-])/etc/init\.d(?![\w.-])}{$T/initd}g;
		s{(?<![\w./-])/usr/libexec/}{$T/libexec/}g;
		s{(?<![\w./-])/usr/bin/}{$T/bin/}g;
		s{/proc/uptime}{$T/uptime}g;
		# (BusyBox ash has a sleep of its own, before the stub on PATH)
		s{^(\s*)sleep (?=\d)}{$1$T/stub/sleep };
	' "$2"
	sed -i "1s|^#!/bin/sh|#!$SHC|" "$2"
	chmod +x "$2"
}

rec_env() {	# rec_env <kind of frontend>
	local f
	new_env "recovery-$1"
	mkdir -p "$T/bin"
	for f in "$OVL"/etc/init.d/S??* "$OVL"/etc/init.d/rc[SLK]; do rec_script "$f" "$T/initd/${f##*/}"; done
	for f in "$OVL"/usr/libexec/*; do rec_script "$f" "$T/libexec/${f##*/}"; done
	rec_script "$OVL/usr/sbin/x7-update" "$T/sbin/x7-update"
	echo "100.00 50.00" > "$T/uptime"
	printf 'MemTotal: 120320 kB\n' > "$T/proc/meminfo"
	# a card with X7DATA on it, closed cleanly
	rm -f "$T/sbin/x7-datapart"
	stub x7-datapart-stub 'printf "%s\n" card_sectors=4000000 start=2097152 data_sectors=1902848 too_small=0 \
	entry1=ok entry2=ours entry2_sectors=1902848 fs=exfat fs_sectors=1902848 dirty=0'
	ln -s "$T/stub/x7-datapart-stub" "$T/sbin/x7-datapart"
	: > "$T/dev/mmcblk0p1"
	: > "$T/dev/mmcblk0p4"
	stub dmesg 'echo "dmesg $*" >> "$EV"'
	printf '#!/bin/sh\necho "x7-usb-gadget $*" >> "%s"\n' "$EV" > "$T/sbin/x7-usb-gadget"
	printf '#!/bin/sh\necho "report $*"\n' > "$T/sbin/x7-report"
	printf '#!/bin/sh\necho "browser $*" >> "%s"\n' "$EV" > "$T/bin/x7-browser"
	chmod +x "$T/sbin/x7-usb-gadget" "$T/sbin/x7-report" "$T/bin/x7-browser"
	# a restart ends x7-update there and then
	touch "$T/reboot.dies"
	# the frontend this run started, unless it is gone (a zombie is)
	stub pidof 'case " $* " in *" x7-frontend "*) ;; *) exit 1 ;; esac
p=$("$REAL/cat" "$T/fe.pid" 2>/dev/null) && test -d "/proc/$p" || exit 1
case "$("$REAL/cat" "/proc/$p/stat" 2>/dev/null)" in ""|*") Z "*) exit 1 ;; esac
echo "$p"'
	{
		printf '#!/bin/sh\necho "frontend" >> "%s"\n' "$EV"
		case $1 in
		works) echo "rm -f '$T/run/x7-fe-start.count'" ;;
		fails|garbage) echo 'echo "cannot start" >&2; exit 1' ;;
		crashes) echo 'kill -SEGV $$' ;;
		# (asleep, and not for ever: even one that got away would end)
		hangs) printf 'trap "" TERM\nexec "%s/sleep" 300\n' "$T/real" ;;
		esac
	} > "$T/bin/x7-frontend"
	chmod +x "$T/bin/x7-frontend"
	[ "$1" = missing ] && rm "$T/bin/x7-frontend"
	if [ "$1" = garbage ]; then
		mkdir -p "$T/share/system/x7-settings.cfg" "$T/share/system/positions"
		for f in theme language accent security playtime devopts x7game.cfg clock; do
			head -c 3000 /dev/urandom > "$T/boot/x7game/$f"
		done
		head -c 3000 /dev/urandom > "$T/share/system/positions/boot-resume"
		head -c 3000 /dev/urandom > "$T/share/system/frontend.state"
	fi
}

rec_rc() {	# rec_rc rcS|rcL|rcK: as init runs it; $lrc 124: it did not finish
	si_run 20 env -i PATH="$T/stub:$T/real" HOME="$T" BP_ROOT="$T" BP_TTY="$T/tty1" \
		INITRUN_TTY="$T/tty1" "$T/initd/$1" > "$T/out" 2>&1
	lrc=$?
}
rec_start() {	# the console is switched on: /run empty, nothing mounted
	restart_into A
	: > "$T/mounted"
	: > "$EV"
	rec_rc rcS
	# (the update that is installed at a start restarts it from there)
	! has '^reboot' || return
	# the second half: beside the menu, and without one all the same (its
	# waits are the stub's, so they take no time here)
	[ "$1" != works ] || echo 3.21 > "$T/run/x7-menu-up"
	[ "$lrc" != 0 ] || rec_rc rcL
	# (S40x7ram and S41x7zram go on in the background)
	si_settle
}
rec_ran() { sed -n 's/^== \(.*\) == [0-9.]* s$/\1/p' "$T/run/x7-boot-console.log" | tr '\n' ' '; }
# what the start scripts did, without what differs from run to run
rec_did() { grep -vE '^(sha256|usleep|sleep|cmp) ' "$EV" | sed "s|$T||g"; }

rec_init() {	# init's line for the screen: respawned four times, or left hanging
	local i
	if [ "$1" = hangs ]; then
		si_start env -i PATH="$T/stub:$T/real" "$T/libexec/x7-fe-start" > /dev/null 2>&1
		REC_PID=$SI_PID
		echo "$REC_PID" > "$T/fe.pid"
		i=0
		while ! has '^frontend$' && [ $i -lt 100 ]; do sleep 0.05; i=$((i + 1)); done
		return
	fi
	for i in 1 2 3 4; do
		( ulimit -c 0; (env -i PATH="$T/stub:$T/real" "$T/libexec/x7-fe-start"); : ) > /dev/null 2>&1
	done
}

t_recovery() {
	local kind all left did s first
	# the first half by its list, then the memory, the sound, the others and the report
	first=$(sed -n 's/^INITRUN_FIRST="\(.*\)"$/\1/p' "$OVL/usr/libexec/x7-initrun")
	all="$first S40x7ram S30x7audio S41x7zram "
	for s in $(cd "$OVL/etc/init.d" && echo S??*); do
		case " $first S40x7ram S30x7audio S41x7zram S99x7done " in *" $s "*) ;; *) all="$all$s " ;; esac
	done
	all="${all}S99x7done "
	did=$WORK/recovery.did
	for kind in works fails crashes hangs missing garbage; do
		rec_env $kind
		left=$(sed "s|$T/|T./|g" "$T"/initd/* "$T/sbin/x7-update" | grep -vE '^[[:space:]]*#' |
			grep -nE '(^|[^][:alnum:]_./-])/(usr|run|share|boot|etc|sys)/')
		[ $kind != works ] ||
			check "RECOVERY every path of the start scripts is moved${left:+ ($(echo "$left" | head -n 3))}" [ -z "$left" ]

		rec_start $kind
		check "RECOVERY $kind: every start script ran, in order, and the start ended" \
			eval '[ "$lrc" = 0 ] && [ "$(rec_ran)" = "$all" ]'
		check "RECOVERY $kind: ...with both cards mounted, without the frontend" \
			eval 'grep -qx "$T/boot" "$T/mounted" && grep -qx "$T/share" "$T/mounted" && ! has "^frontend"'
		rec_did > "$did.$kind"
		check "RECOVERY $kind: ...and did what it does with a working one" \
			diff "$did.works" "$did.$kind"

		: > "$EV"
		rec_init $kind
		case $kind in
		fails|crashes|garbage)
			check "RECOVERY $kind: the fourth start is the safe menu" \
				[ "$(grep -xE 'frontend|browser --safe' "$EV" | tr '\n' ' ')" = "frontend frontend frontend browser --safe " ] ;;
		missing)
			check "RECOVERY $kind: the fourth start is the safe menu" \
				[ "$(grep -c '^browser --safe$' "$EV")" = 1 ] ;;
		works)
			check "RECOVERY $kind: every start is the frontend" [ "$(grep -c '^frontend$' "$EV")" = 4 ] ;;
		hangs)
			check "RECOVERY $kind: it runs (test setup)" eval 'has "^frontend$" && kill -0 "$REC_PID"' ;;
		esac

		: > "$EV"
		rec_rc rcK
		check "RECOVERY $kind: power-off ends, both cards closed" \
			eval '[ "$lrc" = 0 ] && ! grep -q . "$T/mounted"'
		if [ $kind = hangs ]; then
			check "RECOVERY $kind: ...the frontend killed, said in the kernel log" \
				eval '! "$T/stub/pidof" x7-frontend && grep -q "frontend still ran" "$T/dev/kmsg"'

		fi
		si_end "$T/" > /dev/null	# (one that got through is ended here)

		# the way back: an update file put on the card with a PC
		cp "$PKG" "$T/share/u.x7update"
		rec_start $kind
		check "RECOVERY $kind: the next start installs the update file" \
			eval '[ -f "$T/share/u.x7update.installed" ] && [ ! -e "$T/share/u.x7update" ] &&
			has "^dd .*of=$T/dev/mmcblk0p3" && [ -s "$T/boot/x7game/update-installed" ]'
		check "RECOVERY $kind: ...the new system's kernel is the one that starts" \
			eval 'grep -q "kernel b 2.0" "$T/boot/cubegm/advapi32.dll" &&
			grep -q "kernel b 2.0" "$T/boot/cubegm/vmlinux.uImage"'
		check "RECOVERY $kind: ...and the console restarts into it, both cards closed, no frontend asked" \
			eval 'has "^reboot -f" && ! has "^frontend" && awk -v t="$T" "
				\$1 == \"umount\" && \$2 == t \"/share\" { s = 1 }
				\$1 == \"umount\" && \$2 == t \"/boot\" { b = 1 }
				\$1 == \"reboot\" { ok = s && b; exit }
				END { exit !ok }" "$EV"'
		check "RECOVERY $kind: nothing of it is left running" si_end "$T/"
	done
}

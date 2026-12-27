#!/bin/bash
# usbxfer - "Use USB to" (usbxfer.c): the dialog a computer on the OTG cable
# brings up, Transfer files (X7DATA given to the computer as a USB
# drive), with a stand-in for /usr/sbin/x7-usb-transfer that logs its
# calls and answers from files this test sets (X7FE_FAKE_USBXFER), and a
# fake udc state file the script changes with its Wudc= token:
#   - the dialog on Home or any resting page when the cable is
#     "configured"; pending while a panel is up and asked once it closes;
#     not during a game (asked after it), child mode, or a quiet time;
#     closed when the cable goes out; the cable seen again opens it again;
#   - cable detection: suspended -> default/addressed (setting up) is a bus
#     reset and a new connection; suspended -> configured is a resume; a
#     connection made during a long frame gap (a game ran) and still
#     configured is asked on the way back;
#   - Settings > System's "When connected to a computer": Ask, Transfer
#     files, USB debugging (only with the USB shell switch on), Charge
#     only; USB debugging hidden without the switch;
#   - Settings > System's Transfer files row: starts by hand, waits for
#     a computer, Stop works, same checks (child mode refused);
#   - each choice runs its command, B none; Transfer files that cannot
#     start says why (in use, no X7DATA, refused);
#   - the transfer screen: still (no redraws), nothing of /share read; the
#     computer's Eject or the cable pulled out ends it, B asks first; the
#     lists are read again (a file the computer copied is there); not closed
#     cleanly: the repair question; not mounted again: Home's "not ready";
#   - exit restores the Games page (sub-folder, deleted/renamed selection,
#     system gone, child mode) and Home; stop 2 ejected retries are bounded
#     and still leave the screen; start 2's recovery stop 1/9 opens repair;
#     start-up stop 2 retries and stop 9 opens repair;
#   - the FN hold (a game asked for) during a transfer: the question;
#   - at start-up: a transfer a dead frontend left is shown again, or ended;
#     with no sign of one the status program is not started at all.
# Snapshots UX-*. Sourced by pages.sh after the other scenarios, or run alone.
if [ -z "${PGDIR:-}" ] || ! type run >/dev/null 2>&1; then
	PGDIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
	. "$PGDIR/common.sh"
	mkdir -p "$OUT" "$LOG"
	build_asan
	UX_ALONE=1
fi
UXBASE=$FE/uxbase
UXFAKE=$FE/ux-fake-xfer.sh
UXCFG=share/system/x7-settings.cfg

ux_fresh() {
	rm -rf "$PGROOT" "$PGSHARE"
	cp -a "$UXBASE" "$PGROOT"
	if [ "${PG_SEPARATE:-1}" = 1 ]; then
		mv "$PGROOT/share" "$PGSHARE" && ln -s "$PGSHARE" "$PGROOT/share"
	fi
	mkdir -p "$PGROOT/run" "$PGROOT/boot/x7game"
}
ux_cfg() { printf '%s\n' "$@" >>"$PGROOT/$UXCFG"; }
ux_dbg() {	# the Developer options' USB shell switch on
	mkdir -p "$PGROOT/boot/x7game"
	printf 'usb_shell=on\nboot_console=off\n' >"$PGROOT/boot/x7game/devopts"
}
ux_rc() { printf '%s\n' "$2" >"$PGROOT/run/fake-xfer.$1.rc"; }	# a command's exit status
ux_status() { printf '%s\n' "$1" >"$PGROOT/run/x7-fake-usbxfer.status"; }
ux_unmount() {	# X7DATA unmounted: the bare mount point, on the root's device
	mv "$PGROOT/share" "$PGROOT/share.mounted" && mkdir "$PGROOT/share"
}
ux_pc_has() { ux_unmount; }	# as after a start
ux_run() {
	local tag=$1 toks=$2
	shift 2
	run "$tag" "$PGROOT" "$toks" X7FE_FAKE_USBXFER="$UXFAKE" "$@"
}
UXSALT=00112233445566778899aabbccddeeff
UXHASH=$(python3 -I -c 'import hashlib, sys
print(hashlib.pbkdf2_hmac("sha256", b"0000", bytes.fromhex(sys.argv[1]), 1).hex())' "$UXSALT")
ux_sec_at() {	# ux_sec_at <dir> <lines...>: a security file under the run root
	local dir=$1
	shift
	mkdir -p "$PGROOT/$dir"
	printf 'version=1\npin_len=4\npin_iters=1\npin_salt=%s\npin_hash=%s\n' \
		"$UXSALT" "$UXHASH" >"$PGROOT/$dir/security"
	printf '%s\n' "$@" >>"$PGROOT/$dir/security"
	chmod 600 "$PGROOT/$dir/security"
}
ux_sec() {	# the security file: child mode on (no PIN lock at start-up)
	ux_sec_at uxsec "$@"
}
# the cable comes in (the poll is once a second), then n ms for the dialog
UXPLUG="w300,Wudc=configured,w1800"
# a transfer started from the dialog (Charge only is where it opens when the
# switch is off: one up is Transfer files)
UXSTART="$UXPLUG,U,A,w1500"
# Settings list to System: R1 (Apps), R1 (Settings), 8 Downs to System, A
UXSYS='w300,R1,w500,R1,w600,D,D,D,D,D,D,D,D,A,w700'
ux_save() { cp "$PGROOT/$UXCFG" "$LOG/$1.cfg" 2>/dev/null || :; }
ux_save_devopts() { cp "$PGROOT/boot/x7game/devopts" "$LOG/$1.devopts" 2>/dev/null || :; }
ux_save_marks() {	# the per-cable Charge only marker after a run
	local tag=$1
	if [ -e "$PGROOT/run/x7-usb-charge" ]; then
		: >"$LOG/$tag.x7-usb-charge"
	else
		rm -f "$LOG/$tag.x7-usb-charge"
	fi
}

echo "== UX: Use USB to / Transfer files =="
rm -rf "$UXBASE"
mktree "$UXBASE"
chmod -R u+w "$UXBASE"
mkdir -p "$UXBASE/sys/class/udc/fake.usb"
printf 'not attached\n' >"$UXBASE/sys/class/udc/fake.usb/state"
# the stand-in x7-usb-transfer: one line per call in run/usbxfer.log; its
# exit status from run/fake-xfer.<command>.rc (0 when there is none); start
# and stop unmount and mount /share (the bare mount point on the root's
# device meanwhile), and stop brings back a file the computer copied
cat >"$UXFAKE" <<'EOF'
#!/bin/sh
R=$X7FE_ROOT/run
S=$X7FE_ROOT/share
unmount() { test -e "$S.mounted" || { mv "$S" "$S.mounted" && mkdir "$S"; }; }
remount() { test ! -e "$S.mounted" || { rmdir "$S" && mv "$S.mounted" "$S"; }; }
echo "$1${2:+ $2}" >>"$R/usbxfer.log"
rc=0
test -f "$R/fake-xfer.$1.rc" && rc=$(cat "$R/fake-xfer.$1.rc")
final=0
test "${2:-}" = final && final=1
if test "$1" = start && test -f "$R/fake-xfer.guard"; then
	# a guard kept by a stopped cut short: start finishes nothing (exit 6)
	rc=6
fi
if test "$1" = start && test -f "$R/fake-xfer.childfile" &&
   test -n "${X7FE_SEC_DIR:-}"; then
	mkdir -p "$X7FE_SEC_DIR"
	cp "$X7FE_ROOT/uxsec.child/security" "$X7FE_SEC_DIR/security"
	chmod 600 "$X7FE_SEC_DIR/security"
fi
if test "$1" = stop; then
	if test -d "$R/x7-datarepair.lock"; then
		if test -f "$R/fake-xfer.repairmount"; then
			# x7-datarepair mid-check owns the lock: guardless
			# stop returns 2 off, no guard (it mounts itself)
			rc=2
			echo off >"$R/x7-fake-usbxfer.status"
			rm -f "$R/fake-xfer.guard"
		else
			# repair check holds the lock: stop returns 2 guard kept
			rc=2
			echo ejected >"$R/x7-fake-usbxfer.status"
			: >"$R/fake-xfer.guard"
		fi
	elif test -f "$R/fake-xfer.mountfail"; then
		if test "$final" = 1; then
			# final stop once the lock is taken: marker, no guard, 9
			rc=9
			echo off >"$R/x7-fake-usbxfer.status"
			rm -f "$R/fake-xfer.guard"
			echo exfat >"$R/x7-data.dirty"
		else
			rc=2
			echo ejected >"$R/x7-fake-usbxfer.status"
			: >"$R/fake-xfer.guard"
		fi
	elif test -f "$R/fake-xfer.stop.failn"; then
		n=$(cat "$R/fake-xfer.stop.calls" 2>/dev/null || echo 0)
		n=$((n + 1))
		echo "$n" >"$R/fake-xfer.stop.calls"
		if test "$n" -le "$(cat "$R/fake-xfer.stop.failn")"; then
			rc=2
			echo ejected >"$R/x7-fake-usbxfer.status"
			: >"$R/fake-xfer.guard"
		else
			rc=0
			rm -f "$R/fake-xfer.guard"
		fi
	elif test -f "$R/fake-xfer.stop.off"; then
		# guardless stop 2: status off, no guard, card not mounted
		rc=2
		echo off >"$R/x7-fake-usbxfer.status"
		rm -f "$R/fake-xfer.guard"
	elif test -e "$R/fake-xfer.guard"; then
		# the lock went away: a guarded stop mounts it again
		rc=0
		rm -f "$R/fake-xfer.guard"
	fi
	if test "$rc" != 3 && test "$rc" != 7; then
		# the stop took the gadget down (storage-off); a PC Eject
		# still had it bound until this ran
		echo off >"$R/fake-xfer.gadget"
	fi
	if test -f "$R/fake-xfer.stop.unknownat" &&
	   test -f "$R/fake-xfer.stop.calls" &&
	   test "$(cat "$R/fake-xfer.stop.calls")" = \
		"$(cat "$R/fake-xfer.stop.unknownat")"; then
		# this stop leaves a status "x7-usb-transfer status" cannot read
		echo garbage >"$R/x7-fake-usbxfer.status"
	fi
fi
case $1 in
mount)
	# as the real one: nothing but the mount (Wshare=0 left it aside);
	# fake-xfer.mount.failn: the first that many calls fail
	if test -f "$R/fake-xfer.mount.failn"; then
		n=$(cat "$R/fake-xfer.mount.calls" 2>/dev/null || echo 0)
		n=$((n + 1))
		echo "$n" >"$R/fake-xfer.mount.calls"
		test "$n" -gt "$(cat "$R/fake-xfer.mount.failn")" || rc=2
	fi
	if test -d "$R/x7-datarepair.lock" || test -f "$R/fake-xfer.mountfail"
	then
		rc=2
	elif test "$rc" = 0; then
		remount
	fi ;;
start)
	if test -e "$R/fake-xfer.checking"; then
		: > "$R/x7-usb-transfer.check"
		sleep 0.1
		rm -f "$R/x7-usb-transfer.check"
	fi
	if test "$rc" = 0; then
		if test -e "$R/fake-xfer.logdir"; then
			rm -f "$S/system/logs/switcher.log"
			mkdir -p "$S/system/logs/switcher.log"
		fi
		echo on >"$R/x7-fake-usbxfer.status"
		echo on >"$R/fake-xfer.gadget"
		unmount
	elif test -f "$R/fake-xfer.start.status"; then
		# a failed start that left X7DATA with the computer
		cp "$R/fake-xfer.start.status" "$R/x7-fake-usbxfer.status"
		unmount
	fi ;;
stop)
	case $rc in
	0|1)
		echo off >"$R/x7-fake-usbxfer.status"
		remount
		printf 'x' >"$S/roms/snes/fromPC.smc"
		if test -f "$R/fake-xfer.stop.hook"; then
			sh "$R/fake-xfer.stop.hook" "$R" "$S"
		fi
		test "$rc" = 1 && echo exfat >"$R/x7-data.dirty" ;;
	9)
		echo off >"$R/x7-fake-usbxfer.status"
		echo exfat >"$R/x7-data.dirty" ;;
	esac ;;
unplugged|charge|debug)
	# the markers x7-usb-transfer owns for this cable (the same files the
	# real script writes and removes)
	case $1 in
	charge)
		rm -f "$R/x7-usb-charge.away"
		: > "$R/x7-usb-charge" ;;
	debug)
		rm -f "$R/x7-usb-charge.away" "$R/x7-usb-charge" ;;
	unplugged)
		rm -f "$R/x7-usb-charge" "$R/x7-usb-charge.away" ;;
	esac
	# the card can be written again once the command has cleared its fault
	test -d "$S/system/logs/switcher.log" &&
		rmdir "$S/system/logs/switcher.log" ;;
gadget-state)
	cat "$R/fake-xfer.gadget" 2>/dev/null || echo off
	exit 0 ;;
status)
	cat "$R/x7-fake-usbxfer.status" 2>/dev/null || echo off
	exit 0 ;;
esac
exit $rc
EOF
chmod +x "$UXFAKE"

# --- the dialog -------------------------------------------------------------
ux_fresh
ux_run ux_ask "$UXPLUG,sUX-ask,B,w400,q"
ux_fresh
ux_dbg
ux_run ux_askdbg "$UXPLUG,sUX-ask-debug,B,w400,q"
ux_fresh
ux_dbg
ux_run ux_debug "$UXPLUG,A,w600,q"
ux_fresh
ux_dbg
ux_run ux_charge "$UXPLUG,D,A,w600,q"
ux_fresh
ux_run ux_charge2 "$UXPLUG,A,w600,q"
# the cable out closes it (A on Home then opens the system, not a choice) and
# runs "unplugged" once; in again opens it again
ux_fresh
ux_run ux_unplugask "$UXPLUG,Wudc=not attached,w3600,A,w1800,q"
ux_fresh
ux_run ux_replug "$UXPLUG,B,w300,Wudc=not attached,w3600,Wudc=configured,w1800,U,w300,B,w300,q"
# on Settings or the Game page (any resting page): the dialog stands over it
ux_fresh
ux_run ux_settings "R1,w1000,R1,w1000,Wudc=configured,w1800,sUX-settings,q"
ux_fresh
ux_run ux_gamepage "w300,A,w1500,Wudc=configured,w1800,B,w1500,q"
# a cable connected during a game: nothing while it runs (no frames), then
# the question once the return has ended
ux_fresh
ux_run ux_ingame "w300,A,w1500,A,w2500,Wudc=configured,w5000,B,w2500,q" \
	X7FE_FAKE_GAME='sleep 3; exit 0'
# the frame loop away for more than GAP_MS with the cable configured during
# it (a long game) and still configured: asked on the way back (fresh=1)
ux_fresh
ux_run ux_freshgap "w300,A,w1500,A,w2500,Wudc=configured,w8000,B,w1500,q" \
	X7FE_FAKE_GAME='sleep 5; exit 0'
ux_fresh
ux_sec child=1 mode=block
ux_run ux_child "$UXPLUG,q" X7FE_SEC_DIR="$PGROOT/uxsec"
# the cable already in when the frontend starts: only the first frontend
# start since boot with Ask asks once; every other case is treated as
# already handled (no automatic Transfer files, debug or charge run, and no
# re-ask after a per-cable Charge only)
ux_fresh
printf 'configured\n' >"$PGROOT/sys/class/udc/fake.usb/state"
ux_run ux_already "w2500,q"
ux_fresh
ux_cfg usb_connect=files
printf 'configured\n' >"$PGROOT/sys/class/udc/fake.usb/state"
ux_run ux_boot_files "w2500,q"
ux_fresh
ux_cfg usb_connect=charge
printf 'configured\n' >"$PGROOT/sys/class/udc/fake.usb/state"
ux_run ux_boot_charge "w2500,q"
ux_fresh
ux_dbg
ux_cfg usb_connect=debug
printf 'configured\n' >"$PGROOT/sys/class/udc/fake.usb/state"
ux_run ux_boot_debug "w2500,q"
# a second frontend start in the same boot: the cable already configured is
# handled, the Ask dialog is not opened again
ux_fresh
printf 'configured\n' >"$PGROOT/sys/class/udc/fake.usb/state"
ux_run ux_restart1 "w2500,q"
ux_run ux_restart2 "w2500,q"
# first start with Ask but Charge only already holds for this cable: no ask
ux_fresh
printf 'configured\n' >"$PGROOT/sys/class/udc/fake.usb/state"
: >"$PGROOT/run/x7-usb-charge"
ux_run ux_boot_charge_marker "w2500,q"
# a setting saved in sysconf before the boot mirror existed is mirrored when
# the settings are read; with no key in sysconf the mirror line is removed
ux_fresh
ux_cfg usb_connect=charge
ux_run ux_mirror "w800,q"
ux_save_devopts ux_mirror
ux_fresh
printf 'usb_shell=on\nboot_console=off\nusb_connect=charge\n' >"$PGROOT/boot/x7game/devopts"
ux_run ux_mirrorless "w800,q"
ux_save_devopts ux_mirrorless
ux_fresh
ux_run ux_mirror_none "w800,q"
ux_save_devopts ux_mirror_none
# only a settings store really read from a mounted X7DATA may change the
# mirror: X7DATA unmounted, or a settings file that cannot be read, keeps a
# standing usb_connect=charge line (never fail open)
ux_fresh
printf 'usb_shell=on\nboot_console=off\nusb_connect=charge\n' >"$PGROOT/boot/x7game/devopts"
ux_unmount
: >"$PGROOT/run/fake-xfer.mountfail"
ux_run ux_mirror_unmounted "w1000,q"
ux_save_devopts ux_mirror_unmounted
ux_fresh
printf 'usb_shell=on\nboot_console=off\nusb_connect=charge\n' >"$PGROOT/boot/x7game/devopts"
rm -f "$PGROOT/$UXCFG"
mkdir "$PGROOT/$UXCFG"
ux_run ux_mirror_unreadable "w1000,q"
ux_save_devopts ux_mirror_unreadable
ux_fresh
printf 'usb_shell=on\nboot_console=off\nusb_connect=charge\n' >"$PGROOT/boot/x7game/devopts"
printf 'usb_connect=files\0junk\n' >"$PGROOT/$UXCFG"
ux_run ux_mirror_damaged "w1000,q"
ux_save_devopts ux_mirror_damaged
# A safe start (X7FE_SAFE: x7-fe-start after crashes) reads no settings:
# Charge only still comes from the /boot copy, a copied "files" starts nothing
# by itself, and neither copy is changed
for _w in charge files; do
	ux_fresh
	printf 'usb_shell=on\nboot_console=off\nusb_connect=%s\n' "$_w" \
		>"$PGROOT/boot/x7game/devopts"
	ux_cfg usb_connect=files
	ux_run "ux_safe_$_w" "$UXPLUG,B,w600,q" X7FE_SAFE=1
	ux_save_devopts "ux_safe_$_w"
done
# X7DATA not mounted and not closed cleanly: the question once, then the
# retry 15 s later, which fails and asks nothing more
ux_fresh
ux_unmount
: >"$PGROOT/run/fake-xfer.mountfail"
echo exfat >"$PGROOT/run/x7-data.dirty"
ux_run ux_safe_nodata "w800,B,w17000,q" X7FE_SAFE=1
# ... and a retry that works reads the card again, writing nothing
ux_fresh
ux_cfg device_name=Kept
ux_unmount
ux_run ux_safe_mount "w1500,q" X7FE_SAFE=1
ux_save ux_safe_mount
# The repair question after a transfer is no start: the count x7-fe-start
# left stays, so one crash soon after the answer is followed by a normal start
ux_fresh
ux_rc stop 1
echo "500.25 900.00" >"$PGROOT/proc/uptime"
echo "2 100" >"$PGROOT/run/x7-fe-start.count"
env X7FE_ROOT="$PGROOT" X7FE_OUT="$OUT" ASAN_OPTIONS=detect_leaks=0 \
	X7FE_FAKE_USBXFER="$UXFAKE" \
	X7FE_SCRIPT="$UXSTART,Wxfer=ejected,w1500,B,w2000000000" "$BIN" \
	>"$LOG/ux_latecount.out" 2>"$LOG/ux_latecount.err" &
_pid=$!
for _i in $(seq 300); do
	grep -q '^x7fe: share back ' "$LOG/ux_latecount.err" && break
	sleep 0.1
done
kill -9 "$_pid"	# the crash
wait "$_pid" 2>/dev/null
# the next start, 20 s after the answer: the wrapper itself, its paths the
# test tree's and a stand-in for the frontend
printf '#!/bin/sh\necho "safe=${X7FE_SAFE:-0}"\n' >"$FE/ux-fe-stub"
chmod +x "$FE/ux-fe-stub"
sed -e "s|^RUN=/run\$|RUN=$PGROOT/run|" -e "s|^FE=.*|FE=$FE/ux-fe-stub|" \
	-e "s|^BROWSER=.*|BROWSER=$FE/ux-fe-stub|" \
	-e "s|/proc/uptime|$PGROOT/proc/uptime|" \
	"$REPO/br2-external/board/r36sx/overlay/usr/libexec/x7-fe-start" \
	>"$FE/ux-fe-start"
echo "520.00 930.00" >"$PGROOT/proc/uptime"
{ sh "$FE/ux-fe-start"; cat "$PGROOT/run/x7-fe-start.count"; } \
	>"$LOG/ux_latecount.next" 2>&1
# The computer's side of a plug-in is quick: the udc says "default", then
# "addressed", then "configured". A port that was suspended (a cable pulled
# where there is nothing to sense it, or a computer asleep) and is set up again
# is a plug-in when the setting up was seen (cable_tick looks four times a
# second), not when it only wakes (resume: configured at once).
ux_fresh
ux_run ux_susp_replug "$UXPLUG,B,w300,Wudc=suspended,w1500,Wudc=default,w200,Wudc=addressed,w100,Wudc=configured,w1800,B,w300,q"
ux_fresh
ux_run ux_susp_resume "$UXPLUG,B,w300,Wudc=suspended,w1500,Wudc=configured,w1800,q"
# suspended then configured is a resume of the same connection, however long
# it lasted (there is no USB VBUS signal to tell an unplug from a suspend)
ux_fresh
ux_run ux_susp_long "$UXPLUG,B,w300,Wudc=suspended,w3600,Wudc=configured,w1800,q"
# Charge only, Stop and a game played while the cable was suspended: the
# long suspend -> configured is never a new connection
ux_fresh
ux_run ux_charge_susp_long "$UXPLUG,A,w600,Wudc=suspended,w3600,w16000,Wudc=configured,w1800,q"
ux_fresh
ux_cfg usb_connect=files
ux_run ux_stop_susp_long "$UXPLUG,w1500,B,w500,R,w300,A,w1800,w16000,Wudc=suspended,w3600,Wudc=configured,w1800,q"
ux_fresh
ux_run ux_game_suspended "$UXPLUG,B,w300,Wudc=suspended,w1000,A,w1500,A,w2500,Wudc=configured,w5000,B,w1500,q" \
	X7FE_FAKE_GAME='sleep 3; exit 0'
# the console's own sleep/wake with the cable in is not a new connection
ux_fresh
ux_cfg usb_connect=files
ux_run ux_sleep_susp "$UXPLUG,w1500,B,w500,R,w300,A,w1800,Wudc=suspended,w800,Wstate=standby=1,Wudc=configured,w20000,Wstate=standby=0,w2000,q"
# A pick marks the connection handled; a later suspended -> default/addressed
# (setting up) is a bus reset, a new connection: clear conn_acted, keep
# Charge only, ask or apply again
ux_fresh
ux_dbg
ux_rc start 4
ux_run ux_reset_files "$UXPLUG,U,A,w800,Wudc=suspended,w1000,Wudc=default,w300,Wudc=addressed,w200,Wudc=configured,w1800,B,w300,q"
ux_fresh
ux_dbg
ux_run ux_reset_debug "$UXPLUG,A,w600,Wudc=suspended,w1000,Wudc=default,w300,Wudc=addressed,w200,Wudc=configured,w1800,B,w300,q"
ux_fresh
ux_dbg
ux_run ux_reset_charge "$UXPLUG,D,A,w600,Wudc=suspended,w1000,Wudc=default,w300,Wudc=addressed,w200,Wudc=configured,w1800,B,w300,q"
ux_save_marks ux_reset_charge
# a direct suspended -> configured resume after a pick is the same connection
ux_fresh
ux_dbg
ux_run ux_reset_resume "$UXPLUG,A,w600,Wudc=suspended,w1500,Wudc=configured,w1800,q"
# under a standing setting the new connection applies the setting again
ux_fresh
ux_cfg usb_connect=charge
ux_run ux_reset_setting "$UXPLUG,w800,Wudc=suspended,w1000,Wudc=default,w300,Wudc=addressed,w200,Wudc=configured,w1800,q"
ux_save_marks ux_reset_setting
# while Home's options panel is up the connection waits; closing the panel
# asks (the pending line then asked later)
ux_fresh
ux_run ux_pending "w300,X,w400,Wudc=configured,w1200,sUX-pending,B,w1200,sUX-pending-cleared,q"
# pending cancelled when the cable goes out, or child mode turns on, before
# the blocker clears
ux_fresh
ux_run ux_pending_unplug "w300,X,w400,Wudc=configured,w1200,Wudc=not attached,w3600,B,w1200,sUX-pending-unplugged,q"
ux_fresh
ux_sec child=0 boot_lock=0
ux_run ux_pending_child "w300,R1,w500,R1,w600,D,D,D,D,D,D,D,A,w800,D,D,D,A,w800,Wudc=configured,w1200,A,w1500,sUX-pending-child,q" \
	X7FE_SEC_DIR="$PGROOT/uxsec"
# the keyboard and the PIN wheel keep a connection pending until they close
ux_fresh
ux_run ux_kbd_pending "w300,ST,w500,Wudc=configured,w1200,sUX-kbd-pending,B,w1500,sUX-kbd-cleared,q"
ux_fresh
ux_cfg dev_options=1
ux_sec child=0 boot_lock=0
ux_run ux_pin_pending "w300,R1,w500,R1,w600,D,D,D,D,D,D,D,D,A,w700,D,D,D,D,D,D,D,D,A,w800,D,A,w800,Wudc=configured,w1200,sUX-pin-pending,B,w1500,sUX-pin-cleared,q" \
	X7FE_SEC_DIR="$PGROOT/uxsec"
# radio list and picker also keep it pending
ux_fresh
ux_run ux_radio_pending "$UXSYS,D,D,D,D,D,D,A,w700,Wudc=configured,w1200,sUX-radio-pending,B,w1500,sUX-radio-cleared,q"
ux_fresh
ux_run ux_picker_pending "$UXSYS,D,A,w700,A,w700,Wudc=configured,w1200,sUX-picker-pending,B,w1500,sUX-picker-cleared,q"
# a multi-step Developer options run (Create bug report) keeps it pending
ux_fresh
ux_cfg dev_options=1
cat >"$PGROOT/run/fake-bugreport" <<'EOF'
#!/bin/sh
echo /boot/x7game/logs/bugreport-test.txt
exit 0
EOF
chmod +x "$PGROOT/run/fake-bugreport"
ux_run ux_report_pending "$UXSYS,D,D,D,D,D,D,D,D,A,w700,D,D,D,A,w300,Wudc=configured,w1200,sUX-report-pending,w2500,sUX-report-cleared,q" \
	X7FE_FAKE_BUGREPORT="$PGROOT/run/fake-bugreport" X7FE_BUGREPORT_HOLD_MS=3000
# --- Settings > System: "When connected to a computer" and manual start --

# default (Ask) opens the dialog; each stored value runs its own action
ux_fresh
ux_cfg usb_connect=ask
ux_run ux_set_ask "$UXPLUG,B,w600,q"
ux_fresh
ux_cfg usb_connect=files
ux_run ux_set_files "$UXPLUG,w1500,q"
ux_fresh
ux_dbg
ux_cfg usb_connect=debug
ux_run ux_set_debug "$UXPLUG,q"
ux_fresh
ux_cfg usb_connect=charge
ux_run ux_set_charge "$UXPLUG,q"
# child mode never runs the setting (nor asks)
ux_fresh
ux_sec child=1 mode=block
ux_cfg usb_connect=files
ux_run ux_set_child "$UXPLUG,q" X7FE_SEC_DIR="$PGROOT/uxsec"
# System page: the choice row, with the USB shell switch off (3 options,
# USB debugging hidden) and on (4 options); choosing saves the key
ux_fresh
ux_run ux_sys_off "$UXSYS,D,D,D,D,D,D,w300,A,w800,sUX-sys-off,B,w500,R,w800,R,w800,q"
ux_save ux_sys_off
ux_save_devopts ux_sys_off
ux_fresh
ux_dbg
ux_run ux_sys_on "$UXSYS,D,D,D,D,D,D,w300,A,w800,sUX-sys-on,D,D,A,w800,q"
ux_save ux_sys_on
ux_save_devopts ux_sys_on
# a row filled with the plain options keeps mapping Left/Right with them
# even if the debug-shell switch changes behind the page's back
ux_fresh
ux_cfg usb_connect=files
ux_run ux_sys_stale "$UXSYS,D,D,D,D,D,D,w300,Wdevopts=usb_shell=on;boot_console=off,R,w600,q"
ux_save ux_sys_stale
# manual Transfer files (Settings > System): starts with the cable not
# attached, waits and says so, Stop works as usual
ux_fresh
ux_cfg systems_view=list games_view=list
ux_run ux_manual "$UXSYS,D,D,D,D,D,D,D,A,w1800,sUX-manual-wait,B,w500,R,w300,A,w1800,sUX-manual-back,A,w1500,sUX-manual-games,q" \
	X7FE_DRAWLOG=1
# a manual start with no computer attached is not stopped by the "not
# attached" timeout until the cable has been configured at least once
ux_fresh
ux_cfg systems_view=list games_view=list
ux_run ux_manual_wait "$UXSYS,D,D,D,D,D,D,D,A,w4500,sUX-manual-wait2,Wudc=configured,w1800,sUX-manual-up,Wudc=not attached,w3600,sUX-manual-out,w500,A,w1500,sUX-manual-wait-games,q" \
	X7FE_DRAWLOG=1
# the manual row refuses in child mode and while the start-up lock is up
ux_fresh
ux_sec child=1 mode=block
ux_run ux_manual_child "w300,Wmanual,w600,q" X7FE_SEC_DIR="$PGROOT/uxsec"
ux_fresh
ux_sec child=0 boot_lock=1
ux_run ux_manual_lock "Wmanual,w600,q" X7FE_SEC_DIR="$PGROOT/uxsec"

# --- Transfer files ---------------------------------------------------------
ux_fresh
ux_run ux_files "$UXSTART,sUX-xfer,w4000,q"
# while x7-usb-transfer checks X7DATA, the wait screen says what is going on
ux_fresh
touch "$PGROOT/run/fake-xfer.checking"
ux_run ux_checkwait "$UXSTART,q"
# the transfer ends (B, Stop): the gadget's own flap right after it (the
# computer sets the console up again, a second or two) asks nothing; a cable
# pulled for 3 s and more and put in again, 15 s of quiet or not, asks
ux_fresh
ux_run ux_stop_flap "$UXSTART,B,w500,R,w300,A,w1800,Wudc=not attached,w800,Wudc=default,w400,Wudc=configured,w2500,q"
ux_fresh
ux_run ux_stop_replug "$UXSTART,B,w500,R,w300,A,w1800,Wudc=not attached,w800,Wudc=default,w400,Wudc=configured,w1500,Wudc=not attached,w3600,Wudc=default,w300,Wudc=configured,w1800,B,w300,q"
# the cable pulled under the transfer (it ends by itself, after UNPLUG_MS) and
# put in again at once: the same, though the stop's 15 s of quiet have not
# passed
ux_fresh
ux_run ux_unplug_replug "$UXSTART,Wudc=not attached,w4500,Wudc=default,w300,Wudc=configured,w1800,B,w300,q"
# Charge only, the cable pulled for long and put in again: asks again
ux_fresh
ux_run ux_charge_replug "$UXPLUG,A,w600,Wudc=not attached,w4000,Wudc=default,w300,Wudc=configured,w1800,B,w300,q"
# Charge only, then the gadget's own re-plug (unbound for 1.5 s: the port
# reads "not attached"): no "unplugged", the choice holds and nothing asks
ux_fresh
ux_run ux_charge_flap "$UXPLUG,A,w600,Wudc=not attached,w1500,Wudc=default,w300,Wudc=configured,w2000,q"
# "not attached" for 2 s, broken by 0.25 s "default", then 2 s again: no
# continuous 3 s, so no "unplugged"
ux_fresh
ux_run ux_charge_break "$UXPLUG,A,w600,Wudc=not attached,w2000,Wudc=default,w250,Wudc=not attached,w2000,Wudc=configured,w500,q"
ux_fresh
ux_rc start 2
ux_run ux_fail2 "$UXSTART,sUX-fail-use,q"
ux_fresh
ux_rc start 4
ux_run ux_fail4 "$UXSTART,q"
ux_fresh
ux_rc start 5
ux_run ux_fail5 "$UXSTART,q"
# a start that failed with the drive not taken back (5, status ejected): the
# screen comes up and finishes it with stop, the lists read only after
ux_fresh
ux_rc start 5
printf 'ejected\n' >"$PGROOT/run/fake-xfer.start.status"
ux_run ux_strand "$UXSTART,w1500,q"
# start-up while a start or stop of the frontend before is still at work
# (busy): the screen, nothing done until it says; then ejected: stop
ux_fresh
ux_pc_has
ux_status busy
ux_run ux_boot_busy "w1500,Wxfer=on,w1500,Wxfer=ejected,w1500,q"
# the computer ejects it: stop, the lists are read again (a file it copied
# is in them), Home is back
ux_fresh
ux_run ux_eject "$UXSTART,Wxfer=ejected,w1500,sUX-back,q"
# the cable pulled out: the same, once it has stayed out (the gadget's own
# change is shorter)
ux_fresh
ux_run ux_unplug "$UXSTART,Wudc=not attached,w1800,sUX-still,w4000,sUX-unplugged,q"
# B asks first: Cancel stays, Stop stops
ux_fresh
ux_run ux_bstop "$UXSTART,B,w500,sUX-stop-q,A,w600,B,w500,R,w300,A,w1800,sUX-stopped,q"
# not closed cleanly: the repair question
ux_fresh
ux_rc stop 1
ux_run ux_dirty "$UXSTART,Wxfer=ejected,w1500,sUX-repair,A,w400,A,w1500,q"
# start whose check found problems: not exported, the same repair question
ux_fresh
ux_rc start 1
ux_run ux_startdirty "$UXSTART,w400,sUX-startdirty,w400,q"
# start whose check flagged problems and mount back failed (exit 9): no
# second stop check, no "in use" toast, the repair question comes
ux_fresh
ux_rc start 9
ux_run ux_startnomount "$UXSTART,w400,sUX-startnomount,w400,q"
# stop 2, status off, no guard and X7DATA not mounted: the retry waits;
# once it is mounted the screen ends and reads the lists again (no toast)
ux_fresh
ux_rc stop 2
ux_run ux_nomount "$UXSTART,Wshare=0,Wxfer=off,w1500,sUX-nomount,Wshare=1,w6000,sUX-nomount-back,q"
# stop 9 (the stop succeeded but X7DATA could not be mounted again): the
# dirty marker is set and the repair question comes, no list read
ux_fresh
ux_rc stop 9
ux_run ux_stopnomount "$UXSTART,Wxfer=ejected,w1500,sUX-stopnomount,w600,q"
# stop 2 while a repair holds its lock: the guard stays and status says
# ejected, so the screen stays up and hold_tick retries the stop
ux_fresh
mkdir "$PGROOT/run/x7-datarepair.lock"
ux_rc stop 2
ux_run ux_repairstop "$UXSTART,Wxfer=ejected,w7000,q"
# a log that cannot be written keeps the lines queued until it can be
ux_fresh
touch "$PGROOT/run/fake-xfer.logdir"
ux_run ux_logfail "$UXSTART,Wxfer=ejected,w1500,sUX-logfail,Wudc=not attached,w3600,w1500,q"
# a queue that overflows while held records how many lines were dropped
ux_fresh
UXDROP=
for _i in 1 2 3 4 5 6 7 8; do
	UXDROP="${UXDROP}Wudc=default,w300,Wudc=addressed,w300,"
done
ux_run ux_logdrop "$UXSTART,${UXDROP}Wxfer=ejected,w1500,w1500,q"
# the computer still has it: it stays, and the stop is not tried again at once
ux_fresh
ux_rc stop 3
ux_run ux_stop3 "$UXSTART,Wxfer=ejected,w2500,sUX-stop3,q"
# a game asked for (the FN hold): the question; Cancel stays, Continue stops
# and goes on
ux_fresh
ux_run ux_launch "$UXSTART,+FN,w4000,-FN,w600,sUX-launch-q,A,w600,sUX-launch-cancel,+FN,w4000,-FN,w600,R,A,w2000,q"
# start-up: a transfer a frontend that died left is shown again (X7DATA is
# read when it ends); ejected, or child mode: ended before anything is read
ux_fresh
ux_pc_has
ux_status on
ux_run ux_boot_on "w1500,sUX-boot-on,Wxfer=ejected,w1500,sUX-boot-back,q"
ux_fresh
ux_pc_has
ux_status ejected
ux_run ux_boot_ejected "w1500,q"
ux_fresh
ux_pc_has
ux_status on
ux_sec child=1 mode=block
ux_run ux_boot_child "w1500,q" X7FE_SEC_DIR="$PGROOT/uxsec"
# Every start of the console asks for the status before its first picture.
# X7FE_USBX_SIGNS: as on the console, the frontend looks for the signs of a
# transfer itself first and says "off" when there is none; with any one of
# them, also one that leads nowhere, the program is asked
ux_fresh
ux_run ux_nosign "w800,q" X7FE_USBX_SIGNS=1
_g=sys/kernel/config/usb_gadget/x7game2
_i=0
for _s in run/x7-usb-transfer.lock/ run/x7-usb-transfer run/x7-usb-storage \
	$_g/functions/mass_storage.usb0/ $_g/configs/c.1/mass_storage.usb0; do
	_i=$((_i + 1))
	ux_fresh
	ux_pc_has
	ux_status on
	mkdir -p "$PGROOT/$_g/functions" "$PGROOT/$_g/configs/c.1"
	case $_s in
	*/) mkdir "$PGROOT/$_s" ;;
	*) ln -s nowhere "$PGROOT/$_s" ;;
	esac
	ux_run "ux_sign$_i" "w800,q" X7FE_USBX_SIGNS=1
done
# ... and one that cannot be looked at (a file in the place of a folder is
# "not there", a loop of links is not)
ux_fresh
ux_pc_has
ux_status on
rm -rf "$PGROOT/sys/kernel/config"
mkdir -p "$PGROOT/sys/kernel"
ln -s config "$PGROOT/sys/kernel/config"
ux_run ux_sign6 "w800,q" X7FE_USBX_SIGNS=1
# --- leaving the transfer screen on the Games page ---
# the page returns with its system and games list (list view so the draw
# log names them): Stop/eject, B then Stop (Cancel first), the cable out
# (auto-stop), a refused start (the page stays), a check that fails (start
# 9 / stop 1: the repair question, then the page and its games return)
ux_fresh
ux_cfg systems_view=list games_view=list
ux_run ux_game_eject "w300,A,w1500,Wudc=configured,w1800,U,A,w1500,sUX-game-xfer,Wxfer=ejected,w1500,sUX-game-back,q" \
	X7FE_DRAWLOG=1
ux_fresh
ux_cfg systems_view=list games_view=list
ux_run ux_game_bstop "w300,A,w1500,Wudc=configured,w1800,U,A,w1500,sUX-game-on,B,w500,A,w700,sUX-game-cancel,B,w500,R,w300,A,w1500,sUX-game-stopped,q" \
	X7FE_DRAWLOG=1
ux_fresh
ux_cfg systems_view=list games_view=list
ux_run ux_game_unplug "w300,A,w1500,Wudc=configured,w1800,U,A,w1500,Wudc=not attached,w1800,sUX-game-still,w4000,sUX-game-unplug,q" \
	X7FE_DRAWLOG=1
ux_fresh
ux_cfg systems_view=list games_view=list
ux_rc start 5
ux_run ux_game_fail5 "w300,A,w1500,Wudc=configured,w1800,U,A,w1500,sUX-game-fail,q" \
	X7FE_DRAWLOG=1
ux_fresh
ux_cfg systems_view=list games_view=list
ux_rc start 9
ux_run ux_game_start9 "w300,A,w1500,Wudc=configured,w1800,U,A,w800,sUX-game-start9repair,A,w400,A,w1500,sUX-game-start9back,q" \
	X7FE_DRAWLOG=1
ux_fresh
ux_cfg systems_view=list games_view=list
ux_rc stop 1
ux_run ux_game_dirty "w300,A,w1500,Wudc=configured,w1800,U,A,w1500,Wxfer=ejected,w1500,sUX-game-repair,A,w400,A,w1500,sUX-game-dirtyback,q" \
	X7FE_DRAWLOG=1
# --- share_restore edge cases ---
# a sub-folder open on the Games page stays open after the transfer
ux_fresh
ux_cfg systems_view=list games_view=list
mkdir -p "$PGROOT/share/roms/snes/Mix"
printf a >"$PGROOT/share/roms/snes/Mix/alpha.smc"
printf b >"$PGROOT/share/roms/snes/Mix/beta.smc"
ux_run ux_sub_back "w300,A,w1500,A,w1500,Wudc=configured,w1800,U,A,w1500,Wxfer=ejected,w1500,sUX-sub-back,q" \
	X7FE_DRAWLOG=1
# the sub-folder went away on the PC: the top list comes back
ux_fresh
ux_cfg systems_view=list games_view=list
mkdir -p "$PGROOT/share/roms/snes/Mix"
printf a >"$PGROOT/share/roms/snes/Mix/alpha.smc"
printf b >"$PGROOT/share/roms/snes/Mix/beta.smc"
printf 'rm -rf "$2/roms/snes/Mix"\n' >"$PGROOT/run/fake-xfer.stop.hook"
ux_run ux_sub_gone "w300,A,w1500,A,w1500,Wudc=configured,w1800,U,A,w1500,Wxfer=ejected,w1500,sUX-sub-gone,q" \
	X7FE_DRAWLOG=1
# the selected game was deleted on the PC: the list returns, selection valid
ux_fresh
ux_cfg systems_view=list games_view=list
printf 'rm -f "$2/roms/snes/mario.smc"\n' >"$PGROOT/run/fake-xfer.stop.hook"
ux_run ux_game_deleted "w300,A,w1500,Wudc=configured,w1800,U,A,w1500,Wxfer=ejected,w1500,sUX-game-deleted,q" \
	X7FE_DRAWLOG=1
# the selected game was renamed on the PC: the list returns, selection valid
ux_fresh
ux_cfg systems_view=list games_view=list
printf 'mv "$2/roms/snes/mario.smc" "$2/roms/snes/zulu.smc"\n' >"$PGROOT/run/fake-xfer.stop.hook"
ux_run ux_game_renamed "w300,A,w1500,Wudc=configured,w1800,U,A,w1500,Wxfer=ejected,w1500,sUX-game-renamed,q" \
	X7FE_DRAWLOG=1
# the whole system went away on the PC: Home comes back, no blank page
ux_fresh
ux_cfg systems_view=list games_view=list
printf 'rm -rf "$2/roms/snes"\n' >"$PGROOT/run/fake-xfer.stop.hook"
ux_run ux_game_sysgone "w300,A,w1500,Wudc=configured,w1800,U,A,w1500,Wxfer=ejected,w1500,sUX-game-sysgone,q" \
	X7FE_DRAWLOG=1
# child mode turned on under the transfer: the hidden game is not restored
ux_fresh
ux_cfg systems_view=list games_view=list
ux_sec child=0 boot_lock=0
ux_sec_at uxsec.child child=1 mode=block block_game=snes/mario.smc
touch "$PGROOT/run/fake-xfer.childfile"
ux_run ux_child_restore "w300,A,w1500,Wudc=configured,w1800,U,A,w1500,Wsecreload,w1500,sUX-child-restore,q" \
	X7FE_DRAWLOG=1 X7FE_SEC_DIR="$PGROOT/uxsec"
# leaving from Search: the connection waits for Search to close, then the
# transfer starts and its exit restores Home and the Games list
ux_fresh
ux_cfg systems_view=list games_view=list
ux_run ux_search_pending "w300,ST,w500,Wudc=configured,w1200,sUX-search-pending,B,w1500,U,A,w1500,Wxfer=ejected,w1500,sUX-search-back,A,w1500,sUX-search-games,q" \
	X7FE_DRAWLOG=1
# stop 2 ejected with the card never mounting: the last capped try is
# "stop final", which marks it dirty and offers the repair (not idle)
ux_fresh
ux_cfg systems_view=list games_view=list
touch "$PGROOT/run/fake-xfer.mountfail"
ux_run ux_finalstop "$UXSTART,Wxfer=ejected,w16500,sUX-final-repair,q" \
	X7FE_DRAWLOG=1
# a repair lock held past the cap, then released: the idle retry mounts by
# itself every 15 s, in Ask, Files, Charge and Debug modes and in child mode
ux_fresh
ux_cfg systems_view=list games_view=list
ux_run ux_lock_ask "$UXSTART,Wrepairlock=1,Wxfer=ejected,w16500,sUX-lock-ask-cap,Wrepairlock=0,w15000,sUX-lock-ask-back,A,w1500,sUX-lock-ask-games,q" \
	X7FE_DRAWLOG=1
ux_fresh
ux_cfg systems_view=list games_view=list
ux_cfg usb_connect=files
ux_run ux_lock_files "w300,Wudc=configured,w3000,Wrepairlock=1,Wxfer=ejected,w16500,sUX-lock-files-cap,Wrepairlock=0,w15000,sUX-lock-files-back,A,w1500,sUX-lock-files-games,q" \
	X7FE_DRAWLOG=1
ux_fresh
ux_cfg systems_view=list games_view=list
ux_cfg usb_connect=charge
ux_run ux_lock_charge "$UXSYS,D,D,D,D,D,D,D,A,w1800,Wrepairlock=1,Wxfer=ejected,w16500,sUX-lock-charge-cap,Wrepairlock=0,w15000,sUX-lock-charge-back,A,w1500,sUX-lock-charge-games,q" \
	X7FE_DRAWLOG=1
ux_fresh
ux_cfg systems_view=list games_view=list
ux_cfg usb_connect=debug
ux_dbg
ux_run ux_lock_debug "$UXSYS,D,D,D,D,D,D,D,A,w1800,Wrepairlock=1,Wxfer=ejected,w16500,sUX-lock-debug-cap,Wrepairlock=0,w15000,sUX-lock-debug-back,A,w1500,sUX-lock-debug-games,q" \
	X7FE_DRAWLOG=1
ux_fresh
ux_cfg systems_view=list games_view=list
ux_sec child=0 boot_lock=0
ux_sec_at uxsec.child child=1 mode=block
touch "$PGROOT/run/fake-xfer.childfile"
ux_run ux_lock_child "$UXSTART,Wrepairlock=1,Wsecreload,w16500,sUX-lock-child-cap,Wrepairlock=0,w15000,sUX-lock-child-back,A,w1500,sUX-lock-child-games,q" \
	X7FE_DRAWLOG=1 X7FE_SEC_DIR="$PGROOT/uxsec"
# the idle retry does not arm the cable quiet time: a real unplug and replug
# while the guarded retry is still going opens the Use USB to dialog
ux_fresh
ux_run ux_idleplug "$UXSTART,Wrepairlock=1,Wxfer=ejected,w16500,Wudc=not attached,w14000,Wudc=configured,w2000,q"
# one unknown status after an idle stop 2 keeps the retry pending: the next
# idle retry mounts the card and reloads the lists
ux_fresh
ux_cfg systems_view=list games_view=list
echo 5 >"$PGROOT/run/fake-xfer.stop.failn"
echo 5 >"$PGROOT/run/fake-xfer.stop.unknownat"
ux_run ux_unknownrc2 "$UXSTART,Wxfer=ejected,w16500,Wxfer=ejected,w15500,Wxfer=ejected,w45000,sUX-unknown-back,A,w1500,sUX-unknown-games,q" \
	X7FE_DRAWLOG=1
# the idle retry mounts while the user is on Settings > System: the page
# stays up, and the Games tab has the new lists when it is opened
ux_fresh
ux_cfg systems_view=list games_view=list
ux_run ux_keep_settings "$UXSTART,Wrepairlock=1,Wxfer=ejected,w16500,sUX-keep-cap,$UXSYS,sUX-keep-page,Wrepairlock=0,w15000,sUX-keep-back,R1,w1500,sUX-keep-home,A,w1500,sUX-keep-games,q" \
	X7FE_DRAWLOG=1
# the same on the Apps tab
ux_fresh
ux_cfg systems_view=list games_view=list
ux_run ux_keep_apps "$UXSTART,Wrepairlock=1,Wxfer=ejected,w16500,sUX-keep-apps-cap,R1,w1000,sUX-keep-apps-page,Wrepairlock=0,w15000,sUX-keep-apps-back,B,w1500,sUX-keep-apps-home,A,w1500,sUX-keep-apps-games,q" \
	X7FE_DRAWLOG=1
# Eject on the PC while the storage gadget is still bound: stop runs
# storage-off and re-enumerates; its own flap right after must not open
# Use USB to again (the start's quiet time has already run out)
ux_fresh
ux_run ux_pc_eject "$UXSTART,w14500,Wxfer=ejected,w1000,Wudc=not attached,w800,Wudc=default,w400,Wudc=configured,w2500,q"
# start-up stop 2 with status off, no guard and X7DATA not mounted: the
# retry stays pending; when the card is mounted by itself the lists reload
ux_fresh
ux_cfg systems_view=list games_view=list
ux_status ejected
ux_rc stop 2
: >"$PGROOT/run/fake-xfer.stop.off"
ux_rc mount 2
ux_unmount
ux_run ux_init_off "w16000,Wshare=1,w15000,sUX-init-off-back,A,w1500,sUX-init-off-games,q" \
	X7FE_DRAWLOG=1
# the idle retry keeps Settings pages, but a Security or Storage page (or
# a Storage category) built from the old card goes back to Settings root
ux_fresh
ux_cfg systems_view=list games_view=list
ux_run ux_page_security "$UXSTART,Wrepairlock=1,Wxfer=ejected,w16500,w300,R1,w500,R1,w600,D,D,D,D,D,D,D,A,w700,sUX-page-sec-open,Wrepairlock=0,w15000,sUX-page-sec-back,R1,w1500,sUX-page-sec-home,A,w1500,sUX-page-sec-games,q" \
	X7FE_DRAWLOG=1
ux_fresh
ux_cfg systems_view=list games_view=list
ux_run ux_page_storage "$UXSTART,Wrepairlock=1,Wxfer=ejected,w16500,w300,R1,w500,R1,w600,D,A,w900,A,w900,sUX-page-stor-open,Wrepairlock=0,w15000,sUX-page-stor-back,R1,w1500,sUX-page-stor-home,A,w1500,sUX-page-stor-games,q" \
	X7FE_DRAWLOG=1
# B then Stop under a mount that keeps failing: the fourth (final) stop
# leaves the screen for the repair prompt
ux_fresh
ux_cfg systems_view=list games_view=list
touch "$PGROOT/run/fake-xfer.mountfail"
ux_run ux_bleave "$UXSTART,B,w100,R,w100,A,w200,B,w100,R,w100,A,w200,B,w100,R,w100,A,w200,B,w100,R,w100,A,w500,sUX-bleave,q" \
	X7FE_DRAWLOG=1
# start-up stop 2 (ejected): the bounded retry runs, then reads the lists
ux_fresh
ux_cfg systems_view=list games_view=list
ux_status ejected
echo 1 >"$PGROOT/run/fake-xfer.stop.failn"
ux_run ux_boot_rc2 "w2000,sUX-boot2-wait,w6000,sUX-boot2-back,q" \
	X7FE_DRAWLOG=1
# start-up stop 2 in child mode: the remount retry runs too
ux_fresh
ux_cfg systems_view=list games_view=list
ux_sec child=1 mode=block
ux_status ejected
echo 1 >"$PGROOT/run/fake-xfer.stop.failn"
ux_run ux_boot_rc2_child "w2000,sUX-boot2c-wait,w6000,sUX-boot2c-back,q" \
	X7FE_DRAWLOG=1 X7FE_SEC_DIR="$PGROOT/uxsec"
# start-up stop 9: the repair question opens, then the lists are read
ux_fresh
ux_cfg systems_view=list games_view=list
ux_status ejected
ux_rc stop 9
ux_run ux_boot_rc9 "w500,sUX-boot9-repair,A,w400,A,w1500,sUX-boot9-back,A,w1500,sUX-boot9-games,q" \
	X7FE_DRAWLOG=1
# child mode turned on under a transfer (Wsecreload simulates the security
# file changing) ends it and reloads with child mode's filtering

# --- the state machine's ways out (usbxfer.c's table) -------------------------
# X7DATA away: a setting changed twice in a burst is kept, and put over the
# real file once the card is back; its other keys stay
ux_fresh
ux_cfg device_name=Kept future_key=1
ux_unmount
ux_rc mount 2
ux_run ux_away_set "$UXSYS,D,D,D,D,D,D,w300,R,w100,R,w900,Wshare=1,w16000,q"
ux_save ux_away_set
ux_save_devopts ux_away_set
# stop 9, NOT NOW: mounted by itself, no second question; Storage's START
# asks again
ux_fresh
ux_cfg systems_view=list games_view=list
ux_rc stop 9
ux_run ux_notnow "$UXSTART,Wxfer=ejected,w1500,B,w16000,sUX-notnow-back,R1,w500,R1,w600,D,A,w900,sUX-notnow-storage,ST,w800,sUX-notnow-repair,A,w400,A,w1500,q" \
	X7FE_DRAWLOG=1
# B, Stop while the computer keeps it: the fourth leaves; it is left to the
# computer until the cable is out, then taken back
ux_fresh
ux_rc stop 3
UXB='B,w300,R,w300,A,w600'
ux_run ux_stop3out "$UXSTART,$UXB,$UXB,$UXB,$UXB,sUX-stop3-left,w32000,sUX-stop3-idle,Wudc=not attached,w32000,q" \
	X7FE_DRAWLOG=1
# start-up: a stop that fails is tried on the screen, then left and tried
# while idle (3, 7, 8; child mode too)
for _rc in 3 7 8; do
	ux_fresh
	ux_status ejected
	ux_pc_has
	ux_rc stop "$_rc"
	ux_run "ux_boot_fail$_rc" "w20000,sUX-bootfail$_rc,w16000,q" X7FE_DRAWLOG=1
done
ux_fresh
ux_sec child=1 mode=block
ux_status ejected
ux_pc_has
ux_rc stop 7
ux_run ux_boot_failchild "w20000,sUX-bootfailchild,w16000,q" \
	X7FE_DRAWLOG=1 X7FE_SEC_DIR="$PGROOT/uxsec"
# a failed start that left X7DATA unmounted (status off) is mounted by itself
ux_fresh
ux_rc start 2
printf 'off\n' >"$PGROOT/run/fake-xfer.start.status"
ux_run ux_start2away "$UXSTART,w16000,q"
# real plugs: one right after a start-up stop with the cable out; one made
# while the automatic stop runs; one blinking while it waits for a panel
ux_fresh
ux_status ejected
echo ejected >"$PGROOT/run/fake-xfer.gadget"	# (still bound: it re-plugs)
ux_pc_has
ux_run ux_boot_plug "w4000,Wudc=configured,w2000,q"
ux_fresh
printf 'printf "configured\\n" >"$1/../sys/class/udc/fake.usb/state"\n' \
	>"$PGROOT/run/fake-xfer.stop.hook"
ux_run ux_stop_plug "$UXSTART,Wudc=not attached,w7000,q"
ux_fresh
ux_cfg usb_connect=files
ux_run ux_blip "w300,X,w400,Wudc=configured,w1200,Wudc=not attached,w800,Wudc=configured,w800,B,w1500,q"
# our own re-plugs: the stop after an Eject that suspended the port; a
# gadget change (the USB debugging switch) after B on the dialog
ux_fresh
# (the stop's own re-plug: the port is set up again)
printf 'echo default >"$1/../sys/class/udc/fake.usb/state"\n' \
	>"$PGROOT/run/fake-xfer.stop.hook"
ux_run ux_susp_eject "$UXSTART,Wudc=suspended,w800,Wxfer=ejected,w1500,Wudc=configured,w2500,q"
ux_fresh
ux_run ux_b_replug "$UXPLUG,B,w300,Wudc=not attached,w1500,Wudc=default,w300,Wudc=configured,w2500,q"

# --- review: our own re-plug, the back-off, a crash, a flat battery ------------
# the USB debugging switch re-plugs the gadget while the port is suspended:
# ours, not a bus reset of the computer's (Files: nothing is exported unasked)
ux_fresh
ux_cfg usb_connect=files dev_options=1
printf 'configured\n' >"$PGROOT/sys/class/udc/fake.usb/state"
printf '#!/bin/sh\nprintf "default\\n" >"$X7FE_ROOT/sys/class/udc/fake.usb/state"\n' \
	>"$PGROOT/run/fake-usb-shell"
chmod +x "$PGROOT/run/fake-usb-shell"
ux_run ux_dbg_replug "w1500,Wudc=suspended,w1500,$UXSYS,D,D,D,D,D,D,D,D,A,w500,D,A,w1500,Wudc=configured,w2500,q" \
	X7FE_FAKE_USBSHELL="$PGROOT/run/fake-usb-shell"
# a card that will not mount: tried less and less often; a plug starts over
ux_fresh
ux_unmount
ux_rc mount 2
ux_run ux_backoff "w300000,Wudc=configured,w1800,B,w30000,q"
# a frontend restarted mid-transfer, the cable already out: stopped, not
# left waiting for B
ux_fresh
ux_status on
ux_pc_has
ux_run ux_crash_out "w8000,q"
# no repair on a nearly empty battery off the charger
for _chr in 0 1; do
	ux_fresh
	echo exfat >"$PGROOT/run/x7-data.dirty"
	printf 'percent=4\ncharging=0\ncharger=%s\n' "$_chr" \
		>"$PGROOT/run/x7-battery.state"
	ux_run "ux_lowbat$_chr" "w1000,A,w1000,sUX-lowbat$_chr,A,w500,q" \
		X7FE_DRAWLOG=1
done
# a card app's grants when the card comes back: kept with the card away, and
# gone if the computer put another app under the same name meanwhile
ux_app() {	# ux_app <share dir> <Name>
	mkdir -p "$1/apps/demo"
	printf 'Id=demo\nName=%s\nAuthor=A\nEntry=run.sh\n' "$2" >"$1/apps/demo/app.conf"
	printf '#!/bin/sh\n' >"$1/apps/demo/run.sh"
}
for _swap in Demo Other; do
	ux_fresh
	ux_app "$PGROOT/share" Demo
	mkdir -p "$PGROOT/boot/x7game/apps"
	printf 'asked=1\n' >"$PGROOT/boot/x7game/apps/demo.perms"
	# (the computer's change, there when the card is back)
	printf 'printf "Id=demo\\nName=%s\\nAuthor=A\\nEntry=run.sh\\n" >"$2/apps/demo/app.conf"\n' \
		"$_swap" >"$PGROOT/run/fake-xfer.stop.hook"
	ux_run "ux_grants$_swap" "$UXSTART,Wxfer=ejected,w2000,q"
	cp "$PGROOT/boot/x7game/apps/demo.perms" "$LOG/ux_grants$_swap.perms" \
		2>/dev/null || rm -f "$LOG/ux_grants$_swap.perms"
done

# SCAN AGAIN on a card that mounts again: at once, not after the back-off
# (the tries at 0, 15 and 45 s fail; the next would be at 105 s)
ux_fresh
ux_unmount
echo 3 >"$PGROOT/run/fake-xfer.mount.failn"
ux_run ux_scan_again "w60000,A,w4000,q"

python3 -B - "$LOG" "$OUT" "$FE/uxpng" "${UX_PNG:-1}" <<'EOF' || fail=1
import os, re, struct, sys, zlib
log, out, pngdir, want_png = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4]
bad = 0

def ck(msg, ok):
    global bad
    print(("ok: " if ok else "FAIL: ") + msg)
    if not ok:
        bad = 1

def err(tag):
    try:
        return open(os.path.join(log, tag + ".err"), errors="replace").read()
    except OSError:
        return ""

def runs(tag):
    # the frontend's own line for each call: "x7fe: usbx run <cmd>[ arg]"
    return re.findall(r"x7fe: usbx run ([^\r\n]+)", err(tag))

def cmds(tag):
    # what the frontend asked for besides the status and gadget-state looks
    return [c for c in runs(tag) if c not in ("status", "gadget-state")]

def capped(stops):
    # the transfer screen's four tries, then the idle ones
    return (stops[:4] == ["stop", "stop", "stop", "stop final"] and
            len(stops) >= 5 and set(stops[4:]) == {"stop final"})

def acted(tag):
    # (a cable out when the frontend starts is "unplugged" after 3 s)
    return [c for c in cmds(tag) if c != "unplugged"]

def dialogs(tag):
    return re.findall(r"x7fe: dialog (title=.*)", err(tag))

def ask(tag):
    return [d for d in dialogs(tag) if d.startswith("title=[Use USB to]")]

def toasts(tag):
    return re.findall(r"x7fe: toast (.*)", err(tag))

def systems(tag):
    return re.findall(r"x7fe: systems: .*? snes=(\d+)", err(tag))

def ulog(tag):
    # the frontend's own lines of the cable and the transfer (fe_log: in the
    # switcher log on the console, here on stderr too)
    return re.findall(r"x7fe: log (usb .*)", err(tag))

def opens(tag):
    return [l for l in ulog(tag) if "the Use USB to dialog opens" in l]

def refused(tag):
    return [l for l in ulog(tag) if "configured, no dialog:" in l]

def devopts(tag):
    try:
        return open(os.path.join(log, tag + ".devopts"), encoding="utf-8").read()
    except OSError:
        return None

def mark(tag, name):
    return os.path.exists(os.path.join(log, tag + "." + name))

def draw_tags(name):
    # what a snapshot's frame drew as text (gfx.c's X7FE_DRAWLOG)
    try:
        f = open(os.path.join(out, name + ".draw"), encoding="utf-8",
                 errors="replace")
    except OSError:
        return []
    with f:
        return [l.split("\t", 11)[-1] for l in f.read().splitlines()
                if l[:1] in ("T", "P") and "\t" in l]

def draw_has(name, names):
    tags = draw_tags(name)
    return all(any(g in t for t in tags) for g in names)

def draw_hasnt(name, names):
    tags = draw_tags(name)
    return not any(any(g in t for t in tags) for g in names)

def share_views(tag):
    return re.findall(r"x7fe: view share (.*)", err(tag))

def share_backs(tag):
    return re.findall(r"x7fe: share back (.*)", err(tag))

def share_game(tag):
    m = re.findall(r"x7fe: share back .* game=(\S+) ", err(tag))
    return m[-1] if m else ""

# --- the dialog ---
a = ask("ux_ask")
ck("on Home, a cable that is configured asks: Use USB to, Transfer files and "
   "Charge only, Charge only picked and lit (%s)" % a[:1],
   len(a) == 1 and " rows=2 buttons= focus=1 " in a[0] and a[0].endswith(" radio=1"))
ck("B runs nothing (%s)" % cmds("ux_ask"), cmds("ux_ask") == [])
a = ask("ux_askdbg")
ck("with the USB shell switch on: USB debugging is a row, picked and lit (%s)"
   % a[:1], len(a) == 1 and " rows=3 buttons= focus=1 " in a[0] and
   a[0].endswith(" radio=1"))
ck("USB debugging runs debug, only it (%s)" % cmds("ux_debug"),
   cmds("ux_debug") == ["debug"])
ck("Charge only (below it) runs charge (%s)" % cmds("ux_charge"),
   cmds("ux_charge") == ["charge"])
ck("Charge only, the pick of the switch off, runs charge (%s)"
   % cmds("ux_charge2"), cmds("ux_charge2") == ["charge"])
ck("the cable out closes it: a run of unplugged, then A is Home's (a system "
   "opens), no choice made (%s)" % cmds("ux_unplugask"),
   cmds("ux_unplugask") == ["unplugged"] and
   "x7fe: view open" in err("ux_unplugask"))
# (the dialog says itself only when its line changes: the second one is seen
# by the focus the script moves in it)
ck("the cable out and in again asks again; unplugged ran once (%s, %d asks)"
   % (cmds("ux_replug"), len(ask("ux_replug"))),
   cmds("ux_replug") == ["unplugged"] and len(ask("ux_replug")) == 2 and
   " focus=0 " in ask("ux_replug")[1])
ck("on the Settings tab the dialog asks over the page (%s)" %
   ask("ux_settings")[:1], len(ask("ux_settings")) == 1 and
   cmds("ux_settings") == [] and "x7fe: page Settings:" in err("ux_settings"))
ck("on the Game page the dialog asks too (%s)" % ask("ux_gamepage")[:1],
   len(ask("ux_gamepage")) == 1 and cmds("ux_gamepage") == [] and
   "x7fe: page Settings" not in err("ux_gamepage"))
ck("in a game nothing is asked while it runs; back on the Game page it asks "
   "(%s)" % ask("ux_ingame")[:1],
   len(ask("ux_ingame")) == 1 and acted("ux_ingame") == [] and
   "game over" in err("ux_ingame") and
   err("ux_ingame").find("x7fe: dialog title=[Use USB to]") >
   err("ux_ingame").find("game over"))
ck("a cable configured during a long gap (a game ran) and still configured "
   "is asked on the way back, fresh=1 (%s)" % ulog("ux_freshgap"),
   len(ask("ux_freshgap")) == 1 and acted("ux_freshgap") == [] and
   any("fresh=1" in l for l in ulog("ux_freshgap")) and
   "game over" in err("ux_freshgap") and
   err("ux_freshgap").find("x7fe: dialog title=[Use USB to]") >
   err("ux_freshgap").find("game over"))
ck("child mode: nothing is asked", len(ask("ux_child")) == 0 and
   cmds("ux_child") == [])

ck("the log has the cable: its start-up word, then each change once, with "
   "the uptime and the gates (%s)" % ulog("ux_ask")[:3],
   any(l.startswith("usb cable: at start-up 'not attached'") for l in ulog("ux_ask")) and
   any(re.match(r"usb cable: 'not attached' -> 'configured' \(up=\d+\.\d, "
                r"fresh=0, quiet 0 ms left, ux=0, state=\d+\)", l)
       for l in ulog("ux_ask")) and len(opens("ux_ask")) == 1)
_u = ulog("ux_ask")
_i = [(i, l) for i, l in enumerate(_u) if l.startswith("usb transfer: status is now off")]
_j = [(i, l) for i, l in enumerate(_u) if l.startswith("usb cable: at start-up")]
ck("the log keeps its queue's order: the held-back start-up status is "
   "written before the newer start-up cable line (%s)" % _u[:3],
   bool(_i and _j and _i[0][0] < _j[0][0]))
ck("... and it is bounded: no line while the word stays (%d lines)" %
   len(ulog("ux_ask")), len(ulog("ux_ask")) <= 6)
ck("a cable in when the frontend starts: the Ask setting opens the question "
   "once (%s)" % ask("ux_already"),
   len(ask("ux_already")) == 1 and cmds("ux_already") == [] and
   len(opens("ux_already")) == 1)
ck("start-up with usb_connect=files: already handled, no automatic start "
   "(%s; %s)" % (cmds("ux_boot_files"), ulog("ux_boot_files")),
   cmds("ux_boot_files") == [] and len(ask("ux_boot_files")) == 0 and
   any("already handled" in l and "setting Transfer files" in l
       for l in ulog("ux_boot_files")) and
   "dialog title=[Transfer files]" not in err("ux_boot_files"))
ck("start-up with usb_connect=charge: already handled, no charge run (%s)" %
   cmds("ux_boot_charge"),
   cmds("ux_boot_charge") == [] and len(ask("ux_boot_charge")) == 0 and
   any("already handled" in l and "setting Charge only" in l
       for l in ulog("ux_boot_charge")))
ck("start-up with usb_connect=debug: already handled, no debug run (%s)" %
   cmds("ux_boot_debug"),
   cmds("ux_boot_debug") == [] and len(ask("ux_boot_debug")) == 0 and
   any("already handled" in l and "setting USB debugging" in l
       for l in ulog("ux_boot_debug")))
ck("a second frontend start in the same boot does not ask again (%d, %d; %s)" %
   (len(ask("ux_restart1")), len(ask("ux_restart2")),
    ulog("ux_restart2")),
   len(ask("ux_restart1")) == 1 and len(ask("ux_restart2")) == 0 and
   cmds("ux_restart2") == [] and
   any("already handled" in l and
       "not the first frontend start since boot" in l
       for l in ulog("ux_restart2")))
ck("first start with Ask and Charge only already in force: no question (%d "
   "opens; %s)" % (len(ask("ux_boot_charge_marker")),
                   ulog("ux_boot_charge_marker")),
   len(ask("ux_boot_charge_marker")) == 0 and
   cmds("ux_boot_charge_marker") == [] and
   any("already handled" in l and "Charge only for this cable" in l
       for l in ulog("ux_boot_charge_marker")))
ck("a usb_connect saved before the mirror existed is mirrored when the "
   "settings are read (%r)" % devopts("ux_mirror"),
   devopts("ux_mirror") is not None and
   "usb_connect=charge\n" in devopts("ux_mirror"))
ck("no usb_connect key in sysconf: the mirror line is removed and the other "
   "lines kept (%r)" % devopts("ux_mirrorless"),
   devopts("ux_mirrorless") is not None and
   "usb_connect=" not in devopts("ux_mirrorless") and
   "usb_shell=on\n" in devopts("ux_mirrorless") and
   "boot_console=off\n" in devopts("ux_mirrorless"))
ck("no usb_connect key and no devopts file: none is created (%r)" %
   devopts("ux_mirror_none"), devopts("ux_mirror_none") is None)
ck("X7DATA unmounted: the boot usb_connect=charge mirror survives (%r)" %
   devopts("ux_mirror_unmounted"),
   devopts("ux_mirror_unmounted") is not None and
   "usb_connect=charge\n" in devopts("ux_mirror_unmounted") and
   "usb_shell=on\n" in devopts("ux_mirror_unmounted"))
ck("unreadable settings file: the boot usb_connect=charge mirror survives "
   "(%r)" % devopts("ux_mirror_unreadable"),
   devopts("ux_mirror_unreadable") is not None and
   "usb_connect=charge\n" in devopts("ux_mirror_unreadable"))
ck("damaged settings file (NUL): the boot usb_connect=charge mirror "
   "survives (%r)" % devopts("ux_mirror_damaged"),
   devopts("ux_mirror_damaged") is not None and
   "usb_connect=charge\n" in devopts("ux_mirror_damaged"))
ck("child mode says so (%s)" % refused("ux_child")[:1],
   len(refused("ux_child")) == 1 and "child mode" in refused("ux_child")[0])
ck("a suspended port set up again (default, addressed, configured) is a "
   "plug-in: asks again (%d opens)" % len(opens("ux_susp_replug")),
   len(opens("ux_susp_replug")) == 2)
ck("a suspended port that only wakes is not (%d opens)" %
   len(opens("ux_susp_resume")), len(opens("ux_susp_resume")) == 1 and
   cmds("ux_susp_resume") == [])
ck("a long suspended port then configured is the same connection: no "
   "question (%d opens, %s)" % (len(opens("ux_susp_long")),
                                [l for l in ulog("ux_susp_long")
                                 if "suspended" in l]),
   len(opens("ux_susp_long")) == 1 and cmds("ux_susp_long") == [] and
   any("suspended" in l and "no new connection" in l
       for l in ulog("ux_susp_long")))
ck("Charge only + long suspend/resume: no question (%d opens, %s)" %
   (len(ask("ux_charge_susp_long")), cmds("ux_charge_susp_long")),
   len(ask("ux_charge_susp_long")) == 1 and
   cmds("ux_charge_susp_long") == ["charge"])
ck("Stop + long suspend/resume: no restart (%s)" % cmds("ux_stop_susp_long"),
   cmds("ux_stop_susp_long") == ["start", "stop"] and
   len(ask("ux_stop_susp_long")) == 0 and
   any("suspended" in l and "no new connection" in l
       for l in ulog("ux_stop_susp_long")))
ck("a game played while suspended: no question on return (%d opens, %s)" %
   (len(ask("ux_game_suspended")), cmds("ux_game_suspended")),
   len(ask("ux_game_suspended")) == 1 and cmds("ux_game_suspended") == [] and
   "game over" in err("ux_game_suspended") and
   any("suspended" in l and "no new connection" in l
       for l in ulog("ux_game_suspended")))
ck("the console's own sleep/wake with the cable in: no restart (%s)" %
   cmds("ux_sleep_susp"), cmds("ux_sleep_susp") == ["start", "stop"] and
   len(ask("ux_sleep_susp")) == 0 and
   any("suspended" in l and "no new connection" in l
       for l in ulog("ux_sleep_susp")))
_b = [l for l in ulog("ux_reset_files") if "bus reset" in l]
ck("pick Transfer files, then suspended -> setting up: asks again (%d opens, "
   "%s; %s)" % (len(opens("ux_reset_files")), cmds("ux_reset_files"), _b),
   len(opens("ux_reset_files")) == 2 and
   cmds("ux_reset_files") == ["start"] and _b and
   any("new connection" in l and "Charge only kept" in l
       for l in ulog("ux_reset_files")))
_b = [l for l in ulog("ux_reset_debug") if "bus reset" in l]
ck("pick USB debugging, then suspended -> setting up: asks again (%d opens, "
   "%s, %s)" % (len(opens("ux_reset_debug")), cmds("ux_reset_debug"), _b),
   len(opens("ux_reset_debug")) == 2 and
   cmds("ux_reset_debug") == ["debug"] and _b)
_b = [l for l in ulog("ux_reset_charge") if "bus reset" in l]
ck("pick Charge only, then suspended -> setting up: asks again and the "
   "charge marker is kept (%d opens, %s; %s)" %
   (len(opens("ux_reset_charge")), cmds("ux_reset_charge"), _b),
   len(opens("ux_reset_charge")) == 2 and
   cmds("ux_reset_charge") == ["charge"] and _b and
   mark("ux_reset_charge", "x7-usb-charge"))
ck("pick then direct suspended -> configured resume: no new question (%d "
   "opens, %s)" % (len(ask("ux_reset_resume")), cmds("ux_reset_resume")),
   len(ask("ux_reset_resume")) == 1 and
   cmds("ux_reset_resume") == ["debug"])
ck("setting Charge only across suspended -> setting up: applied again (%s)" %
   cmds("ux_reset_setting"),
   cmds("ux_reset_setting") == ["charge", "charge"] and
   len(ask("ux_reset_setting")) == 0 and
   mark("ux_reset_setting", "x7-usb-charge"))
_p = err("ux_pending")
ck("while a panel is up the connection is pending, then asked when it "
   "closes (%s; %s)" % (ask("ux_pending")[:1],
                        [l for l in ulog("ux_pending") if "pending" in l or
                         "asked later" in l]),
   len(ask("ux_pending")) == 1 and
   any("pending: the question waits" in l and "panel=1" in l
       for l in ulog("ux_pending")) and
   any("asked later" in l and "the Use USB to dialog opens" in l
       for l in ulog("ux_pending")) and
   _p.find("x7fe: snapshot UX-pending ") >= 0 and
   _p.find("x7fe: dialog title=[Use USB to]") >
   _p.find("x7fe: snapshot UX-pending "))
ck("pending cancelled on unplug: no question after the panel closes (%s)" %
   ulog("ux_pending_unplug"),
   len(ask("ux_pending_unplug")) == 0 and
    cmds("ux_pending_unplug") == ["unplugged"] and
   any("pending cancelled (cable is now 'out')" in l
       for l in ulog("ux_pending_unplug")))
ck("pending cancelled on child mode: no question (%s)" %
   ulog("ux_pending_child"),
   len(ask("ux_pending_child")) == 0 and acted("ux_pending_child") == [] and
   any("pending cancelled: child mode" in l
       for l in ulog("ux_pending_child")))
ck("on-screen keyboard: connection pending until it closes (%s; %s)" %
   (ask("ux_kbd_pending")[:1], ulog("ux_kbd_pending")),
   len(ask("ux_kbd_pending")) == 1 and
   any("pending: the question waits" in l and
       "on-screen keyboard open" in l for l in ulog("ux_kbd_pending")) and
   err("ux_kbd_pending").find("x7fe: dialog title=[Use USB to]") >
   err("ux_kbd_pending").find("x7fe: snapshot UX-kbd-pending "))
ck("PIN wheel: connection pending until it closes (%s; %s)" %
   (ask("ux_pin_pending")[:1], ulog("ux_pin_pending")),
   len(ask("ux_pin_pending")) == 1 and
   any("pending: the question waits" in l and "a dialog is open" in l
       for l in ulog("ux_pin_pending")) and
   err("ux_pin_pending").find("x7fe: dialog title=[Use USB to]") >
   err("ux_pin_pending").find("x7fe: snapshot UX-pin-pending "))
ck("radio list: connection pending until it closes (%s; %s)" %
   (ask("ux_radio_pending")[:1], ulog("ux_radio_pending")),
   len(ask("ux_radio_pending")) == 1 and
   any("pending: the question waits" in l and "a dialog is open" in l
       for l in ulog("ux_radio_pending")) and
   err("ux_radio_pending").find("x7fe: dialog title=[Use USB to]") >
   err("ux_radio_pending").find("x7fe: snapshot UX-radio-pending "))
ck("date picker: connection pending until it closes (%s; %s)" %
   (ask("ux_picker_pending")[:1], ulog("ux_picker_pending")),
   len(ask("ux_picker_pending")) == 1 and
   any("pending: the question waits" in l and "a dialog is open" in l
       for l in ulog("ux_picker_pending")) and
   err("ux_picker_pending").find("x7fe: dialog title=[Use USB to]") >
   err("ux_picker_pending").find("x7fe: snapshot UX-picker-pending "))
ck("Developer options multi-step run: connection pending until it ends "
   "(%s; %s)" % (ask("ux_report_pending")[:1], ulog("ux_report_pending")),
   len(ask("ux_report_pending")) == 1 and
   any("pending: the question waits" in l and
       "Developer options busy" in l for l in ulog("ux_report_pending")) and
   err("ux_report_pending").find("x7fe: dialog title=[Use USB to]") >
   err("ux_report_pending").find("x7fe: snapshot UX-report-pending "))

# --- Settings > System: "When connected to a computer" and manual start ---
ck("setting Ask: the dialog opens, nothing run (%s)" % ask("ux_set_ask"),
   len(ask("ux_set_ask")) == 1 and cmds("ux_set_ask") == [] and
   len(opens("ux_set_ask")) == 1)
ck("setting Transfer files: starts straight away, no dialog (%s, %s)" %
   (cmds("ux_set_files"),
    [l for l in ulog("ux_set_files") if "setting" in l]),
   cmds("ux_set_files") == ["start"] and
   len(ask("ux_set_files")) == 0 and
   any("setting Transfer files applied" in l
       for l in ulog("ux_set_files")) and
   "dialog title=[Transfer files] rows=0" in err("ux_set_files"))
ck("setting USB debugging (switch on): runs debug, no dialog (%s, %s)" %
   (cmds("ux_set_debug"),
    [l for l in ulog("ux_set_debug") if "setting" in l]),
   cmds("ux_set_debug") == ["debug"] and
   len(ask("ux_set_debug")) == 0 and
   any("setting USB debugging applied" in l
       for l in ulog("ux_set_debug")))
ck("setting Charge only: runs charge, no dialog (%s, %s)" %
   (cmds("ux_set_charge"),
    [l for l in ulog("ux_set_charge") if "setting" in l]),
   cmds("ux_set_charge") == ["charge"] and
   len(ask("ux_set_charge")) == 0 and
   any("setting Charge only applied" in l
       for l in ulog("ux_set_charge")))
ck("setting Transfer files in child mode: refused, nothing started (%s, %s)" %
   (cmds("ux_set_child"), refused("ux_set_child")),
   cmds("ux_set_child") == [] and len(ask("ux_set_child")) == 0 and
   any("child mode" in l for l in refused("ux_set_child")))

def cfg(tag):
    try:
        return open(os.path.join(log, tag + ".cfg"), encoding="utf-8").read()
    except OSError:
        return None

def page_named(tag, name):
    return [l for l in err(tag).splitlines()
            if l.startswith("x7fe: page %s:" % name)]

_s = page_named("ux_sys_off", "System")
ck("System lists When connected to a computer and the manual Transfer files "
   "row (%s)" % _s[:1],
   _s and "[Languages] [Time & date] [Game Switcher] [Hold FN for] "
          "[Games in the switcher] [Resume after power off] "
          "[When connected to a computer] "
          "[Transfer files] [Reset all settings] [BIOS Checklist]" in _s[0])
_r = page_named("ux_sys_off", "When connected to a computer")
ck("with the USB shell switch off the choices have no USB debugging (%s)" %
   _r, len(_r) >= 1 and _r[0].endswith(
       ": [Ask] [Transfer files] [Charge only]") and
   "USB debugging" not in _r[0])
_c = cfg("ux_sys_off")
ck("changing the choice in place saves each value, the last Charge only "
   "(%r)" % _c, _c is not None and _c.count("usb_connect=") == 1 and
   _c.endswith("usb_connect=charge\n"))
ck("the Charge only choice is mirrored to the boot partition devopts (%r)" %
   devopts("ux_sys_off"),
   devopts("ux_sys_off") is not None and
   "usb_connect=charge\n" in devopts("ux_sys_off"))
_r = page_named("ux_sys_on", "When connected to a computer")
ck("with the USB shell switch on USB debugging is offered too (%s)" % _r,
   len(_r) >= 1 and _r[0].endswith(
       ": [Ask] [Transfer files] [USB debugging] [Charge only]"))
_c = cfg("ux_sys_on")
ck("choosing USB debugging in the list saves usb_connect=debug (%r)" % _c,
   _c is not None and _c.count("usb_connect=") == 1 and
   _c.endswith("usb_connect=debug\n"))
ck("... and mirrors it to devopts, keeping usb_shell=on (%r)" %
   devopts("ux_sys_on"),
   devopts("ux_sys_on") is not None and
   "usb_connect=debug\n" in devopts("ux_sys_on") and
   "usb_shell=on\n" in devopts("ux_sys_on"))
_c = cfg("ux_sys_stale")
ck("Left/Right maps with the row's build-time (plain) options, not the "
   "changed switch: Charge only, not USB debugging (%r)" % _c,
   _c is not None and _c.endswith("usb_connect=charge\n"))
ck("manual Transfer files: starts and stops by hand, same commands (%s)" %
   acted("ux_manual"), acted("ux_manual") == ["start", "stop"] and
   len(ask("ux_manual")) == 0 and
   "dialog title=[Transfer files] rows=0" in err("ux_manual") and
   "dialog title=[Stop Transfer files?]" in err("ux_manual") and
   any("Transfer files row: starting by hand" in l
       for l in ulog("ux_manual")))
ck("... after it Home is up and the Games page lists the card's games "
   "(%s; %s)" % (draw_tags("UX-manual-back"),
                 draw_tags("UX-manual-games")),
   draw_has("UX-manual-back", ("Super Nintendo",)) and
   draw_has("UX-manual-games", ("mario", "sonic", "zelda", "fromPC")))
_man = os.path.join(out, "UX-manual-wait.draw")
_man_txt = open(_man, encoding="utf-8").read() if os.path.exists(_man) else ""
ck("with no computer attached the transfer screen says to connect the USB "
   "cable (%s)" % ("found" if "Connect the USB cable to a computer." in
                   _man_txt else "missing"), "Connect the USB cable to a "
   "computer." in _man_txt and "X7DATA is on the computer as a USB drive."
   not in _man_txt)
e = err("ux_manual_wait")
ck("manual start, no computer for 5+ s: still waiting, no stop yet (%s)" %
   acted("ux_manual_wait"),
   acted("ux_manual_wait") == ["start", "stop"] and
   len(ask("ux_manual_wait")) == 0 and
   e.find("x7fe: snapshot UX-manual-wait2 ") >= 0 and
   e.find("x7fe: snapshot UX-manual-wait2 ") <
   e.find("x7fe: usbx run stop"))
_up = os.path.join(out, "UX-manual-up.draw")
_up_txt = open(_up, encoding="utf-8").read() if os.path.exists(_up) else ""
ck("... then configured: the drive message shows, and out for 3 s stops it "
   "(%s)" % ("found" if "X7DATA is on the computer as a USB drive." in
             _up_txt else "missing"),
   "X7DATA is on the computer as a USB drive." in _up_txt and
   os.path.exists(os.path.join(out, "UX-manual-out.ppm")))
ck("... after that auto-stop Home is up and the Games page lists the "
   "card's games (%s; %s)" % (draw_tags("UX-manual-out"),
                              draw_tags("UX-manual-wait-games")),
   draw_has("UX-manual-out", ("Super Nintendo",)) and
   draw_has("UX-manual-wait-games", ("mario", "sonic", "zelda", "fromPC")))
ck("manual Transfer files in child mode: refused, nothing started (%s, %s)" %
   (cmds("ux_manual_child"), toasts("ux_manual_child")[-1:]),
   cmds("ux_manual_child") == [] and len(ask("ux_manual_child")) == 0 and
   any("Transfer files could not start" in t
       for t in toasts("ux_manual_child")) and
   any("row refused: child mode" in l for l in ulog("ux_manual_child")))
ck("manual Transfer files while locked: refused, nothing started (%s, %s)" %
   (cmds("ux_manual_lock"), toasts("ux_manual_lock")[-1:]),
   cmds("ux_manual_lock") == [] and len(ask("ux_manual_lock")) == 0 and
   any("Transfer files could not start" in t
       for t in toasts("ux_manual_lock")) and
   any("row refused:" in l and "lock" in l for l in ulog("ux_manual_lock")))

# --- Transfer files ---
e = err("ux_files")
ck("Transfer files: start, once (%s)" % cmds("ux_files"),
   cmds("ux_files") == ["start"])
ck("the transfer screen is up: no rows, no buttons",
   "dialog title=[Transfer files] rows=0 buttons= " in e)
ck("while it is up the status is looked at (%d times)" %
   runs("ux_files").count("status"), runs("ux_files").count("status") >= 6)
sec = re.findall(r"x7fe: t=(\d+) s: (\d+) frames, (\d+) redrawn", e)
st = [s for s in sec if int(s[0]) >= 6]
ck("the transfer screen is still: no frame redraws in %d seconds of it" %
   len(st), len(st) >= 2 and all(s[2] == "0" for s in st))
_ws = re.findall(r"x7fe: wait (.*)", err("ux_checkwait"))
ck("while x7-usb-transfer checks X7DATA the wait screen says "
   "Checking X7DATA… (%s)" % _ws,
   "Checking X7DATA\u2026" in _ws and "Please wait..." in _ws)
ck("no list is read while the computer has it: the lists are read once, at "
   "the start (%s)" % systems("ux_files"), len(systems("ux_files")) == 1)
ck("nothing is written to the log while the computer has X7DATA: its start "
   "answer is held back (%s)" % ulog("ux_files")[-2:],
   not any("x7-usb-transfer start" in l for l in ulog("ux_files")))
ck("... and is in it, with the status and the stop's answer, once X7DATA is "
   "back (%s)" % ulog("ux_eject")[-5:],
   any(l.startswith("usb transfer: x7-usb-transfer start -> exit 0") and
       "held back until X7DATA was ours" in l for l in ulog("ux_eject")) and
   any(l.startswith("usb transfer: status is now ejected") for l in ulog("ux_eject")) and
   any(l.startswith("usb transfer: x7-usb-transfer stop -> exit 0") for l in ulog("ux_eject")))
ck("after Stop with the gadget's own flap (not attached, default, configured) "
   "right after it: no second dialog, 'quiet' says why (%s)" %
   refused("ux_stop_flap"),
   len(opens("ux_stop_flap")) == 1 and
   any("quiet" in l for l in refused("ux_stop_flap")))
ck("... a cable pulled for 3.6 s and put in again 4 s after the Stop (inside "
   "the quiet 15 s) asks again (%d opens)" % len(opens("ux_stop_replug")),
   len(opens("ux_stop_replug")) == 2 and
   any("the quiet time after our own gadget change ends" in l
       for l in ulog("ux_stop_replug")))
ck("the cable pulled under the transfer (it ends by itself) and put in again "
   "inside the stop's quiet time asks again (%d opens, %s)" %
   (len(opens("ux_unplug_replug")), cmds("ux_unplug_replug")),
   len(opens("ux_unplug_replug")) == 2 and
   cmds("ux_unplug_replug") == ["start", "unplugged", "stop"])
ck("Charge only, the cable out for 4 s and in again: asks again, unplugged "
   "ran once (%s)" % cmds("ux_charge_replug"),
   len(opens("ux_charge_replug")) == 2 and
   cmds("ux_charge_replug") == ["charge", "unplugged"])
ck("Charge only, a 1.5 s \"not attached\" flap of the gadget's own re-plug: "
   "unplugged does not run, no second dialog (%s, %d asks)" %
   (cmds("ux_charge_flap"), len(ask("ux_charge_flap"))),
   cmds("ux_charge_flap") == ["charge"] and len(ask("ux_charge_flap")) == 1)
ck("Charge only, 2 s \"not attached\", 0.25 s \"default\", 2 s \"not attached\" "
   "again: unplugged does not run (%s)" % cmds("ux_charge_break"),
   cmds("ux_charge_break") == ["charge"] and
   len(ask("ux_charge_break")) == 1)
ck("start 1 (dirty check found problems): the repair question comes, no "
   "transfer screen (%s)" % dialogs("ux_startdirty")[-2:],
   any("buttons=[NOT NOW][REPAIR]" in d for d in dialogs("ux_startdirty")) and
   "title=[Transfer files]" not in " ".join(dialogs("ux_startdirty")))
ck("start 9 (check failed and mount back failed): no stop, no in-use toast, "
   "the repair question comes (%s %s)" %
   (cmds("ux_startnomount"), toasts("ux_startnomount")),
   cmds("ux_startnomount") == ["start"] and
   not any("X7DATA is in use" in t for t in toasts("ux_startnomount")) and
   any("buttons=[NOT NOW][REPAIR]" in d
       for d in dialogs("ux_startnomount")))
ck("start 2: X7DATA is in use, it says so (%s)" % toasts("ux_fail2")[-1:],
   any("X7DATA is in use: Transfer files could not start" in t
       for t in toasts("ux_fail2")) and "title=[Transfer files]" not in
   " ".join(dialogs("ux_fail2")))
for tag, why in (("ux_fail4", "no X7DATA"), ("ux_fail5", "refused")):
    ck("start %s: it says it could not start (%s)" % (why, toasts(tag)[-1:]),
       any(t == "Transfer files could not start" for t in toasts(tag)) and
       "title=[Transfer files]" not in " ".join(dialogs(tag)))
ck("start 5 with the drive still the computer's: the screen, then stop "
   "finishes it, the lists read after (%s %s)" % (cmds("ux_strand"),
                                                 systems("ux_strand")),
   cmds("ux_strand") == ["start", "stop"] and
   "dialog title=[Transfer files] rows=0" in err("ux_strand") and
   systems("ux_strand")[-2:] == ["3", "4"])
ck("start-up while busy: the screen, no stop while busy or on, stop once "
   "ejected (%s)" % acted("ux_boot_busy"),
   acted("ux_boot_busy") == ["stop"] and
   "dialog title=[Transfer files] rows=0" in err("ux_boot_busy") and
   systems("ux_boot_busy") == ["4"])
e = err("ux_eject")
ck("the computer's Eject: stop, once (%s)" % cmds("ux_eject"),
   cmds("ux_eject") == ["start", "stop"])
ck("... the lists are read again: the file the computer copied is in snes "
   "(%s)" % systems("ux_eject"), systems("ux_eject")[-2:] == ["3", "4"])
ck("... the screen is gone (one transfer dialog only)",
   len([d for d in dialogs("ux_eject") if d.startswith("title=[Transfer")]) == 1)
ck("the cable out for good ends it: stop, unplugged (%s)" % cmds("ux_unplug"),
   cmds("ux_unplug") == ["start", "unplugged", "stop"] and
   systems("ux_unplug")[-2:] == ["3", "4"])
ck("a flap of the cable is not an end: the first look after it still has "
   "the screen (snapshot UX-still)", os.path.exists(os.path.join(out, "UX-still.ppm")))
e = err("ux_bstop")
ck("B asks: Cancel (first), Stop; Cancel stays, Stop stops, once (%s)"
   % cmds("ux_bstop"), cmds("ux_bstop") == ["start", "stop"] and
   len([d for d in dialogs("ux_bstop")
        if d.startswith("title=[Stop Transfer files?] rows=0 "
                        "buttons=[CANCEL][STOP] focus=0 ")]) >= 1)
e = err("ux_dirty")
ck("not closed cleanly: the repair question comes, X7DATA is not read "
   "before it is answered (%s)" % dialogs("ux_dirty")[-2:],
   any("buttons=[NOT NOW][REPAIR]" in d for d in dialogs("ux_dirty")) and
   systems("ux_dirty") == ["3", "4"])
ck("... the lists are read after it, with the computer's file",
   len(systems("ux_dirty")) == 2)
e = err("ux_nomount")
ck("stop 2 status off while X7DATA is not mounted: the retry waits, then "
   "ends when it is mounted, no failure toast (%s; %s)" %
   (cmds("ux_nomount"), toasts("ux_nomount")),
   cmds("ux_nomount") == ["start", "stop", "stop"] and
   not any("could not be mounted again" in t
           for t in toasts("ux_nomount")))
e = err("ux_stopnomount")
ck("stop 9 (not mounted back, dirty): the repair question comes, no toast "
   "(%s; %s)" % (cmds("ux_stopnomount"), toasts("ux_stopnomount")),
   cmds("ux_stopnomount") == ["start", "stop"] and
   any("buttons=[NOT NOW][REPAIR]" in d for d in dialogs("ux_stopnomount")) and
   not any("could not be mounted again" in t or "could not be stopped" in t
           for t in toasts("ux_stopnomount")))
ck("stop 2 while a repair holds its lock: the screen stays and retries, no "
   "toast (%s; %s)" % (cmds("ux_repairstop"), toasts("ux_repairstop")),
   cmds("ux_repairstop").count("stop") >= 2 and
   not any("X7DATA could not be mounted again" in t or
           "could not be stopped" in t for t in toasts("ux_repairstop")))
e = err("ux_nomount")
_sn = e.find("x7fe: snapshot UX-nomount")
_ln = [e.find("x7fe: log usb transfer: x7-usb-transfer start -> exit 0"),
       e.find("x7fe: log usb transfer: x7-usb-transfer stop -> exit 2")]
ck("not mounted again: the log lines wait for the remount, then are "
   "written in order (snapshot %d, start %d, stop %d)" % (_sn, _ln[0], _ln[1]),
   _sn >= 0 and _ln[0] > _sn and _ln[1] > _ln[0])
e = err("ux_logfail")
_sn = e.find("x7fe: snapshot UX-logfail")
_ln = [e.find("x7fe: log usb transfer: status is now on"),
       e.find("x7fe: log usb transfer: status is now ejected"),
       e.find("x7fe: log usb transfer: x7-usb-transfer stop -> exit 0"),
       e.find("x7fe: log usb cable: out")]
ck("a failed write keeps the lines queued: written once the log is back, "
   "in order (snapshot %d, %s)" % (_sn, _ln),
   _sn >= 0 and all(p > _sn for p in _ln) and
   _ln[0] < _ln[1] < _ln[2] < _ln[3] and
   "held back until X7DATA was ours" in e)
_dr = [l for l in ulog("ux_logdrop")
       if re.match(r"usb transfer: (\d+) log lines dropped$", l)]
_held = [l for l in ulog("ux_logdrop")
         if "held back until X7DATA was ours" in l and "was up=0.0" not in l]
ck("a full queue keeps 12 held lines, drops the rest and records the count "
   "(%s, %d held)" % (_dr, len(_held)),
   len(_held) == 12 and len(_dr) == 1 and
   int(_dr[0].split()[2]) > 0)
ck("the computer still has it: it says so and stays, no second try at once "
   "(%s)" % cmds("ux_stop3"),
   any("The computer still has X7DATA" in t for t in toasts("ux_stop3")) and
   cmds("ux_stop3") == ["start", "stop"])
e = err("ux_launch")
ck("the FN hold during a transfer asks (title, text, Cancel focused)",
   any(d.startswith("title=[Transfer files] rows=0 buttons=[CANCEL][CONTINUE] "
                    "focus=0 ") for d in dialogs("ux_launch")))
ck("Cancel stays; Continue stops, once, and goes on (%s)" % cmds("ux_launch"),
   cmds("ux_launch") == ["start", "stop"] and
   any("No saved positions yet" in t for t in toasts("ux_launch")) and
   systems("ux_launch")[-2:] == ["3", "4"])
ck("the launch question has the words the owner asked for",
   os.path.exists(os.path.join(out, "UX-launch-q.ppm")))
ck("start-up with the computer having X7DATA: its screen, nothing read "
   "(%s), then Eject reads it" % systems("ux_boot_on"),
   "dialog title=[Transfer files] rows=0" in err("ux_boot_on") and
   systems("ux_boot_on") == ["4"] and acted("ux_boot_on") == ["stop"])
ck("start-up with it ejected: stopped at once, then read (%s %s)" %
   (cmds("ux_boot_ejected"), systems("ux_boot_ejected")),
   cmds("ux_boot_ejected") == ["stop"] and
   systems("ux_boot_ejected") == ["4"] and
   "dialog title=[Transfer files]" not in err("ux_boot_ejected"))
ck("start-up in child mode with the computer having it: stopped at once, no "
   "screen (%s)" % cmds("ux_boot_child"),
   cmds("ux_boot_child") == ["stop"] and
   "dialog title=[Transfer files]" not in err("ux_boot_child"))
ck("start-up with no sign of a transfer: no program is started, the games are "
   "read (%s; %s)" % (runs("ux_nosign"), systems("ux_nosign")),
   runs("ux_nosign") == [] and systems("ux_nosign") == ["3"])
for _i, _s in enumerate(("its lock", "the guard", "the gadget's mark",
                         "the drive made", "the drive in the configuration",
                         "a folder that cannot be looked at"), 1):
    _t = "ux_sign%d" % _i
    ck("start-up with one sign of a transfer (%s): the program is asked, the "
       "transfer screen is up, nothing read (%s; %s)" %
       (_s, runs(_t), systems(_t)),
       runs(_t)[:1] == ["status"] and systems(_t) == [] and
       "dialog title=[Transfer files] rows=0" in err(_t))
# --- leaving the transfer screen on the Games page ---
ck("Game page, computer's Eject: Stop, the system kept and its Games list "
   "read again with the file from the PC (%s; %s; %s)" %
   (cmds("ux_game_eject"), systems("ux_game_eject"),
    draw_tags("UX-game-back")),
   cmds("ux_game_eject") == ["start", "stop"] and
   systems("ux_game_eject") == ["3", "4"] and
   draw_has("UX-game-back", ("mario", "sonic", "zelda", "fromPC")))
ck("Game page, B then Cancel stays on the transfer screen; B then Stop "
   "returns with the Games list (%s; %s)" %
   (cmds("ux_game_bstop"), draw_tags("UX-game-stopped")),
   cmds("ux_game_bstop") == ["start", "stop"] and
   "title=[Stop Transfer files?]" in err("ux_game_bstop") and
   "title=[Transfer files] rows=0" in err("ux_game_bstop") and
   draw_has("UX-game-stopped", ("mario", "sonic", "zelda", "fromPC")))
ck("Game page, cable pulled: auto-stop returns with the Games list (%s; %s)" %
   (cmds("ux_game_unplug"), draw_tags("UX-game-unplug")),
   cmds("ux_game_unplug") == ["start", "unplugged", "stop"] and
   draw_has("UX-game-unplug", ("mario", "sonic", "zelda", "fromPC")))
ck("Game page, refused start: the Games list stays (%s; %s)" %
   (cmds("ux_game_fail5"), draw_tags("UX-game-fail")),
   cmds("ux_game_fail5") == ["start"] and
   any("Transfer files could not start" in t
       for t in toasts("ux_game_fail5")) and
   draw_has("UX-game-fail", ("mario", "sonic", "zelda")))
ck("Game page, start 9: the repair question comes, then the Games list "
   "returns (%s; %s)" %
   (cmds("ux_game_start9"), draw_tags("UX-game-start9back")),
   cmds("ux_game_start9") == ["start"] and
   any("buttons=[NOT NOW][REPAIR]" in d for d in dialogs("ux_game_start9")) and
   draw_has("UX-game-start9back", ("mario", "sonic", "zelda")))
ck("Game page, stop 1 (not closed cleanly): the repair question comes, then "
   "the Games list returns with the file from the PC (%s; %s)" %
   (cmds("ux_game_dirty"), draw_tags("UX-game-dirtyback")),
   cmds("ux_game_dirty") == ["start", "stop"] and
   any("buttons=[NOT NOW][REPAIR]" in d for d in dialogs("ux_game_dirty")) and
   draw_has("UX-game-dirtyback", ("mario", "sonic", "zelda", "fromPC")))
# --- share_restore edge cases ---
ck("share_restore: the open sub-folder stays open with its games (%s; %s)" %
   (share_views("ux_sub_back"), draw_tags("UX-sub-back")),
   any(re.search(r'^snes "Mix" .*: \[alpha\] \[beta\]$', v)
       for v in share_views("ux_sub_back")) and
   draw_has("UX-sub-back", ("alpha", "beta")) and
   draw_hasnt("UX-sub-back", ("mario", "sonic")))
ck("share_restore: the sub-folder removed on the PC falls back to the top "
   "list (%s; %s)" % (share_views("ux_sub_gone"),
                      draw_tags("UX-sub-gone")),
   share_views("ux_sub_gone") and
   any(v.startswith('snes "" ') and "[fromPC]" in v and "[mario]" in v
       and "alpha" not in v for v in share_views("ux_sub_gone")) and
   draw_has("UX-sub-gone", ("mario", "sonic", "zelda", "fromPC")) and
   draw_hasnt("UX-sub-gone", ("alpha", "beta")))
ck("share_restore: the selected game deleted on the PC: list returns, a "
   "valid game selected (%s; %s; %s)" %
   (share_views("ux_game_deleted"), share_game("ux_game_deleted"),
    draw_tags("UX-game-deleted")),
   share_views("ux_game_deleted") and
   any(v.startswith('snes "" ') and "[fromPC]" in v and "[sonic]" in v
       and "[zelda]" in v and "mario" not in v
       for v in share_views("ux_game_deleted")) and
   share_game("ux_game_deleted") in ("fromPC", "sonic", "zelda") and
   draw_has("UX-game-deleted", ("sonic", "zelda", "fromPC")) and
   draw_hasnt("UX-game-deleted", ("mario",)))
ck("share_restore: the selected game renamed on the PC: list returns, a "
   "valid game selected (%s; %s; %s)" %
   (share_views("ux_game_renamed"), share_game("ux_game_renamed"),
    draw_tags("UX-game-renamed")),
   share_views("ux_game_renamed") and
   any(v.startswith('snes "" ') and "[zulu]" in v and "[sonic]" in v
       and "mario" not in v for v in share_views("ux_game_renamed")) and
   share_game("ux_game_renamed") in ("fromPC", "sonic", "zulu", "zelda") and
   draw_has("UX-game-renamed", ("sonic", "zelda", "fromPC", "zulu")) and
   draw_hasnt("UX-game-renamed", ("mario",)))
ck("share_restore: the system gone on the PC goes to Home, not a blank Game "
   "page (%s; %s; %s)" %
   (share_backs("ux_game_sysgone"), systems("ux_game_sysgone"),
    draw_tags("UX-game-sysgone")),
   any("state=0 " in b for b in share_backs("ux_game_sysgone")) and
   systems("ux_game_sysgone")[-1] == "0" and
   draw_has("UX-game-sysgone", ("PlayStation",)) and
   draw_hasnt("UX-game-sysgone", ("mario", "sonic")))
ck("share_restore: child mode on hides the game and restores a visible "
   "selection (%s; %s; %s)" %
   (share_backs("ux_child_restore"), share_views("ux_child_restore"),
    draw_tags("UX-child-restore")),
   cmds("ux_child_restore") == ["start", "stop"] and
   any("state=2 " in b for b in share_backs("ux_child_restore")) and
   share_views("ux_child_restore") and
   any(v.startswith('snes "" ') and "mario" not in v and "[sonic]" in v
       and "[zelda]" in v for v in share_views("ux_child_restore")) and
   share_game("ux_child_restore") in ("fromPC", "sonic", "zelda") and
   draw_has("UX-child-restore", ("sonic", "zelda", "fromPC")) and
   draw_hasnt("UX-child-restore", ("mario",)))
ck("Search page pending: the connection waits for Search to close, then "
   "the transfer exit restores Home and the Games list (%s; %s, %d opens; "
   "%s)" % (cmds("ux_search_pending"), systems("ux_search_pending"),
            len(opens("ux_search_pending")),
            draw_tags("UX-search-games")),
   cmds("ux_search_pending") == ["start", "stop"] and
   len(opens("ux_search_pending")) == 1 and
   any("pending: the question waits" in l and
       "on-screen keyboard open" in l
       for l in ulog("ux_search_pending")) and
   systems("ux_search_pending") == ["3", "4"] and
   draw_has("UX-search-back", ("Super Nintendo",)) and
   draw_has("UX-search-games", ("mario", "sonic", "zelda", "fromPC")))
# --- stop retries and start-up stop results ---
_final = cmds("ux_finalstop")
ck("stop final (the card never mounts): the capped try writes the marker, "
   "drops the guard and opens the repair prompt (%s; %s; %s)" %
   (_final, dialogs("ux_finalstop")[-2:], toasts("ux_finalstop")),
   _final == ["start", "stop", "stop", "stop", "stop final"] and
   any("buttons=[NOT NOW][REPAIR]" in d
       for d in dialogs("ux_finalstop")) and
   not any("could not be mounted again" in x
           for x in toasts("ux_finalstop")) and
   draw_hasnt("UX-final-repair", ("Transfer files",)))
_lock_modes = (("ux_lock_ask", "ask"), ("ux_lock_files", "files"),
               ("ux_lock_charge", "charge"), ("ux_lock_debug", "debug"),
               ("ux_lock_child", "child"))
for _tag, _mode in _lock_modes:
    _c = cmds(_tag)
    _st = [x for x in _c if x.startswith("stop")]
    _cap = "UX-lock-%s-cap" % _mode
    _back = "UX-lock-%s-back" % _mode
    _games = "UX-lock-%s-games" % _mode
    ck("lock held past the cap (%s mode): the cap goes idle, then the quiet "
       "idle retry mounts by itself and reloads the lists (%s; %s; %s)" %
       (_mode, _c, toasts(_tag), systems(_tag)),
       _c.count("start") == 1 and
       capped(_st) and
       any("X7DATA could not be mounted again" in x
           for x in toasts(_tag)) and
       draw_hasnt(_cap, ("Transfer files",)) and
       draw_has(_back, ("Super Nintendo",)) and
       draw_has(_games, ("mario", "sonic", "zelda", "fromPC")) and
       systems(_tag)[-1] == "4")
_idle = [x for x in cmds("ux_idleplug") if x.startswith("stop")]
ck("idle retry does not arm the cable quiet time: a genuine replug while "
   "it is waiting opens Use USB to again (%s; %d opens; %d asks)" %
   (_idle, len(opens("ux_idleplug")), len(ask("ux_idleplug"))),
   capped(_idle) and
   len(ask("ux_idleplug")) == 2)
_unk = cmds("ux_unknownrc2")
ck("idle retry: one unknown status after stop 2 keeps the retry pending; "
   "the next retry mounts and reloads the lists (%s; %s; %s)" %
   (_unk, toasts("ux_unknownrc2"), systems("ux_unknownrc2")),
   _unk[0] == "start" and capped(_unk[1:]) and len(_unk) >= 7 and
   draw_has("UX-unknown-back", ("Super Nintendo",)) and
   draw_has("UX-unknown-games", ("mario", "sonic", "zelda", "fromPC")))
_ks = cmds("ux_keep_settings")
_ksb = share_backs("ux_keep_settings")
ck("idle retry remounts on Settings > System and stays on the page; the "
   "Games tab then has the lists (%s; %s; %s; %s)" %
   ([x for x in _ks if x.startswith("stop")], _ksb[-1:],
    draw_tags("UX-keep-back"), draw_tags("UX-keep-games")),
   capped([x for x in _ks if x.startswith("stop")]) and
   _ksb and _ksb[-1].startswith("state=7 ") and
   draw_has("UX-keep-back", ("Languages",)) and
   draw_has("UX-keep-home", ("Super Nintendo",)) and
   draw_has("UX-keep-games", ("mario", "sonic", "zelda", "fromPC")))
_ka = cmds("ux_keep_apps")
_kab = share_backs("ux_keep_apps")
ck("idle retry remounts on the Apps tab and stays there; the Games tab "
   "then has the lists (%s; %s; %s; %s)" %
   ([x for x in _ka if x.startswith("stop")], _kab[-1:],
    draw_tags("UX-keep-apps-back"), draw_tags("UX-keep-apps-games")),
   capped([x for x in _ka if x.startswith("stop")]) and
   _kab and _kab[-1].startswith("state=7 ") and
   draw_has("UX-keep-apps-back", ("No apps yet",)) and
   draw_has("UX-keep-apps-home", ("Super Nintendo",)) and
   draw_has("UX-keep-apps-games", ("mario", "sonic", "zelda", "fromPC")))
_pe = cmds("ux_pc_eject")
ck("Eject on the PC while the storage gadget is bound: stop's own "
   "re-enumeration asks nothing again and stays quiet (%s; %d opens; %s)" %
   (_pe, len(opens("ux_pc_eject")), refused("ux_pc_eject")),
   _pe == ["start", "stop"] and
   len(opens("ux_pc_eject")) == 1 and len(ask("ux_pc_eject")) == 1 and
   any("configured, no dialog: quiet" in l
       for l in refused("ux_pc_eject")))
_io = acted("ux_init_off")
ck("start-up stop 2 with status off and unmounted: the retry stays "
   "pending; the mount reloads the lists (%s; %s; %s)" %
   (_io, toasts("ux_init_off"), systems("ux_init_off")),
   _io == ["stop", "stop", "stop", "stop final"] and
   not any("X7DATA is in use" in x for x in toasts("ux_init_off")) and
   systems("ux_init_off") and
   int(systems("ux_init_off")[-1]) >= 3 and
   draw_has("UX-init-off-back", ("Super Nintendo",)) and
   draw_has("UX-init-off-games", ("mario", "sonic", "zelda")))
_ps = cmds("ux_page_security")
_psb = share_backs("ux_page_security")
ck("idle retry with Security open goes back to the Settings root, then "
   "the Games tab has the lists (%s; %s; %s; %s)" %
   ([x for x in _ps if x.startswith("stop")], _psb[-1:],
    draw_tags("UX-page-sec-back"), draw_tags("UX-page-sec-games")),
   capped([x for x in _ps if x.startswith("stop")]) and
   _psb and _psb[-1].startswith("state=7 ") and
   draw_has("UX-page-sec-open", ("Set PIN",)) and
   draw_has("UX-page-sec-back", ("Device lock, child mode",)) and
   draw_hasnt("UX-page-sec-back", ("Set PIN",)) and
   draw_has("UX-page-sec-home", ("Super Nintendo",)) and
   draw_has("UX-page-sec-games", ("mario", "sonic", "zelda", "fromPC")))
_pg = cmds("ux_page_storage")
_pgb = share_backs("ux_page_storage")
ck("idle retry with a Storage category open goes back to the Settings "
   "root, then the Games tab has the lists (%s; %s; %s; %s)" %
   ([x for x in _pg if x.startswith("stop")], _pgb[-1:],
    draw_tags("UX-page-stor-back"), draw_tags("UX-page-stor-games")),
   capped([x for x in _pg if x.startswith("stop")]) and
   _pgb and _pgb[-1].startswith("state=7 ") and
   draw_hasnt("UX-page-stor-open", ("Battery",)) and
   draw_has("UX-page-stor-back", ("Battery", "Storage")) and
   draw_has("UX-page-stor-home", ("Super Nintendo",)) and
   draw_has("UX-page-stor-games", ("mario", "sonic", "zelda", "fromPC")))
_b = cmds("ux_bleave")
ck("B then Stop under a card that never mounts: the final stop leaves the "
   "screen for the repair prompt (%s; %s; %s)" %
   (_b, dialogs("ux_bleave")[-2:], draw_tags("UX-bleave")),
   _b == ["start", "stop", "stop", "stop", "stop final"] and
   any("buttons=[NOT NOW][REPAIR]" in d for d in dialogs("ux_bleave")) and
   draw_hasnt("UX-bleave", ("Transfer files",)))
_r2 = acted("ux_boot_rc2")
ck("start-up stop 2 ejected: the screen retries in the bounded loop, then "
   "reads the card (%s; %s; %s; %s)" %
   (_r2, systems("ux_boot_rc2"), draw_tags("UX-boot2-wait"),
    draw_tags("UX-boot2-back")),
   _r2 == ["stop", "stop"] and
   "dialog title=[Transfer files] rows=0" in err("ux_boot_rc2") and
   systems("ux_boot_rc2")[-1] == "4" and
   draw_has("UX-boot2-wait", ("Transfer files",)) and
   not any("Transfer files" in t for t in draw_tags("UX-boot2-back")) and
   draw_has("UX-boot2-back", ("Super Nintendo",)))
_r2c = acted("ux_boot_rc2_child")
ck("start-up stop 2 ejected in child mode: the remount retry runs, not a "
   "start (%s; %s; %s; %s)" %
   (_r2c, systems("ux_boot_rc2_child"), draw_tags("UX-boot2c-wait"),
    draw_tags("UX-boot2c-back")),
   _r2c == ["stop", "stop"] and
   "dialog title=[Transfer files] rows=0" in err("ux_boot_rc2_child") and
   systems("ux_boot_rc2_child")[-1] == "4" and
   draw_has("UX-boot2c-wait", ("Transfer files",)) and
   not any("Transfer files" in t
           for t in draw_tags("UX-boot2c-back")) and
   draw_has("UX-boot2c-back", ("Super Nintendo",)))
ck("start-up stop 9: the repair question opens, then Home and its Games "
   "list come back (%s; %s; %s)" %
   (acted("ux_boot_rc9"), dialogs("ux_boot_rc9"),
    draw_tags("UX-boot9-games")),
   acted("ux_boot_rc9") == ["stop"] and
   any("buttons=[NOT NOW][REPAIR]" in d for d in dialogs("ux_boot_rc9")) and
   not any("could not be mounted" in x for x in toasts("ux_boot_rc9")) and
   draw_has("UX-boot9-back", ("Super Nintendo",)) and
   draw_has("UX-boot9-games", ("mario", "sonic", "zelda")))
# --- the state machine's ways out ---
def repairs(tag):
    return [d for d in dialogs(tag) if "buttons=[NOT NOW][REPAIR]" in d]

_c = cfg("ux_away_set")
ck("changed with X7DATA away, then mounted: every old key is there, with the "
   "new value (%r)" % _c, _c is not None and "device_name=Kept\n" in _c and
   "future_key=1\n" in _c and _c.count("usb_connect=") == 1 and
   "usb_connect=charge\n" in _c)
ck("... and the boot partition's copy follows it (%r)" %
   devopts("ux_away_set"),
   "usb_connect=charge\n" in (devopts("ux_away_set") or ""))
_c = cmds("ux_notnow")
ck("stop 9, NOT NOW: mounted by the idle look, no check, no new question "
   "(%s; %s)" % (_c, systems("ux_notnow")),
   _c == ["start", "stop", "mount"] and
   draw_has("UX-notnow-back", ("Super Nintendo",)))
ck("... and Storage's START asks again, then the page is Settings' again",
   len(repairs("ux_notnow")) == 1 and "[START REPAIR]" in err("ux_notnow") and
   draw_has("UX-notnow-repair", ("NOT NOW", "REPAIR")) and
   share_backs("ux_notnow")[-1].startswith("state=7 "))
_c = cmds("ux_stop3out")
_s = [x for x in _c if x.startswith("stop")]
ck("stop 3 repeated: the fourth leaves the screen (%s)" % _c,
   _s[:4] == ["stop", "stop", "stop", "stop final"] and
   draw_hasnt("UX-stop3-left", ("Transfer files",)) and
   any("The computer still has X7DATA" in t for t in toasts("ux_stop3out")))
ck("... then it is the computer's while the cable is in, and taken back once "
   "it is out (%s)" % _c,
   draw_hasnt("UX-stop3-idle", ("Transfer files",)) and
   err("ux_stop3out").find("x7fe: snapshot UX-stop3-idle ") <
   err("ux_stop3out").rfind("x7fe: usbx run stop final") and
   len(_s) >= 5 and _c.index("unplugged") <
   len(_c) - 1 - _c[::-1].index("stop final"))
for _t, _m in (("ux_boot_fail3", "3"), ("ux_boot_fail7", "7"),
               ("ux_boot_fail8", "8"), ("ux_boot_failchild", "7, child")):
    _s = [x for x in cmds(_t) if x.startswith("stop")]
    ck("start-up stop %s: retried on the screen, left, then tried while idle "
       "(%s)" % (_m, _s), capped(_s) and "start" not in cmds(_t) and
       draw_hasnt("UX-bootfail" + _t[len("ux_boot_fail"):],
                  ("Transfer files",)))
_c = cmds("ux_start2away")
ck("a start 2 that left X7DATA unmounted: mounted by the idle look (%s; %s)" %
   (_c, systems("ux_start2away")),
   _c == ["start", "mount"] and systems("ux_start2away")[-1] == "3")
ck("a plug 4 s after a start-up stop with the cable out asks (%s)" %
   refused("ux_boot_plug"), len(ask("ux_boot_plug")) == 1)
ck("a plug made while the automatic stop runs asks (%d; %s)" %
   (len(ask("ux_stop_plug")), refused("ux_stop_plug")),
   len(ask("ux_stop_plug")) == 2)
ck("a pending connection outlasts a blip: the setting runs when the panel "
   "closes (%s)" % cmds("ux_blip"), cmds("ux_blip") == ["start"])
ck("Eject that suspended the port: the stop's own re-plug asks nothing "
   "(%s)" % ulog("ux_susp_eject")[-4:],
   len(ask("ux_susp_eject")) == 1 and cmds("ux_susp_eject") == ["start", "stop"])
ck("B on the dialog, then the gadget changes: the same connection (%d)" %
   len(opens("ux_b_replug")), len(opens("ux_b_replug")) == 1)

# --- review ---
ck("the debugging switch's own re-plug of a suspended port: nothing starts "
   "(%s)" % cmds("ux_dbg_replug"), "start" not in cmds("ux_dbg_replug") and
   "x7fe: devopts usb_shell=on" in err("ux_dbg_replug"))
_n = cmds("ux_backoff").count("mount")
# (at start, at 15 s when the cable reads out, then 30, 60, 120 s apart, and
# one right after the plug at 300 s)
ck("a card that will not mount: 6 tries in 330 s, the last after the plug "
   "(%d)" % _n, _n == 6)
ck("restarted mid-transfer with the cable out: stopped (%s)" %
   cmds("ux_crash_out"),
   [c for c in cmds("ux_crash_out") if c.startswith("stop")] == ["stop"])
ck("a flat battery off the charger: no repair, said, the question stays (%s)"
   % toasts("ux_lowbat0"),
   any("Battery low: 4%" in t for t in toasts("ux_lowbat0")) and
   draw_has("UX-lowbat0", ("REPAIR",)))
ck("... on the charger the repair runs",
   not any("Battery low" in t for t in toasts("ux_lowbat1")))
def perms(tag):
    try:
        return open(os.path.join(log, tag + ".perms")).read()
    except OSError:
        return None
ck("a card app's grants: kept when the same app comes back (%r)" %
   perms("ux_grantsDemo"), "asked=1" in (perms("ux_grantsDemo") or "") and
   "app=" in (perms("ux_grantsDemo") or ""))
ck("... removed when another app is under its name (%r)" %
   perms("ux_grantsOther"), not perms("ux_grantsOther"))

_c = cmds("ux_scan_again")
ck("SCAN AGAIN tries the mount at once: the card is back (%s; %s)" %
   (_c, systems("ux_scan_again")),
   _c.count("mount") == 4 and systems("ux_scan_again")[-1] == "3")

for p in ("ux_ask", "ux_askdbg", "ux_files", "ux_eject", "ux_bstop",
          "ux_nomount", "ux_stopnomount", "ux_launch", "ux_boot_on", "ux_dirty",
          "ux_startdirty", "ux_startnomount", "ux_pending", "ux_sys_off",
          "ux_sys_on", "ux_manual", "ux_manual_wait",
          "ux_pending_unplug", "ux_pending_child", "ux_kbd_pending",
          "ux_pin_pending", "ux_radio_pending", "ux_picker_pending",
          "ux_report_pending"):
    ee = err(p)
    sn = re.findall(r"x7fe: snapshot (\S+) missing=(\d+)", ee)
    ck("%s: every character has a glyph in its %d snapshots" % (p, len(sn)),
       sn and all(s[1] == "0" for s in sn))

ck("safe start, the /boot copy says charge: Charge only, no question (%s)" %
   cmds("ux_safe_charge"),
   cmds("ux_safe_charge") == ["charge"] and not ask("ux_safe_charge"))
ck("safe start, the /boot copy says files: the question, no transfer without "
   "a press (%s)" % cmds("ux_safe_files"),
   cmds("ux_safe_files") == [] and len(ask("ux_safe_files")) == 1)
for _w in ("charge", "files"):
    ck("safe start: the /boot copy still says %s" % _w,
       "usb_connect=%s\n" % _w in (devopts("ux_safe_%s" % _w) or ""))
ck("safe start, X7DATA not mounted: one repair question, one mount try after "
   "it (%d, %s)" % (len(repairs("ux_safe_nodata")), cmds("ux_safe_nodata")),
   len(repairs("ux_safe_nodata")) == 1 and
   cmds("ux_safe_nodata") == ["unplugged", "mount"])	# (no cable)
ck("safe start, the retry mounts X7DATA: the settings file is as it was, "
   "nothing written (%s)" % cmds("ux_safe_mount"),
   cmds("ux_safe_mount") == ["mount"] and
   "device_name=Kept\n" in (cfg("ux_safe_mount") or "") and
   "x7fe: sysconf written" not in err("ux_safe_mount"))
try:
    _n = open(os.path.join(log, "ux_latecount.next")).read().split("\n")
except OSError:
    _n = []
ck("repair question after a transfer, a crash within 60 s of the answer: the "
   "next start is a normal one (%r)" % _n,
   "x7fe: share back " in err("ux_latecount") and
   len(repairs("ux_latecount")) == 1 and _n[:2] == ["safe=0", "1 520"])
# the snapshots as PNGs, for a look (never a check)
def ppm(name):
    d = open(os.path.join(out, name), "rb").read()
    m = re.match(rb"P6\s+(\d+)\s+(\d+)\s+(\d+)\s", d)
    return int(m.group(1)), int(m.group(2)), d[m.end():]

def ch(t, d):
    return (struct.pack(">I", len(d)) + t + d +
            struct.pack(">I", zlib.crc32(t + d) & 0xffffffff))

if want_png == "1":
    os.makedirs(pngdir, exist_ok=True)
    for f in sorted(os.listdir(out)):
        if not (f.startswith("UX-") and f.endswith(".ppm")):
            continue
        w, h, d = ppm(f)
        raw = b"".join(b"\0" + d[3 * y * w:3 * (y + 1) * w] for y in range(h))
        open(os.path.join(pngdir, f[:-4] + ".png"), "wb").write(
            b"\x89PNG\r\n\x1a\n" + ch(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) +
            ch(b"IDAT", zlib.compress(raw, 6)) + ch(b"IEND", b""))
sys.exit(bad)
EOF
if [ "${UX_ALONE:-0}" = 1 ]; then
	echo "== usbxfer: $([ "$fail" -eq 0 ] && echo PASS || echo FAIL) =="
	exit "$fail"
fi
true

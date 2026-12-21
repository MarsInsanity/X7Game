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
#   - cable detection: suspended >= 3 s -> configured is a plug-in, a
#     short suspend is a wake-up; a connection made during a long frame
#     gap (a game ran) and still configured is asked on the way back;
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
#   - the FN hold (a game asked for) during a transfer: the question;
#   - at start-up: a transfer a dead frontend left is shown again, or ended.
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
	mkdir -p "$PGROOT/run"
}
ux_cfg() { printf '%s\n' "$@" >>"$PGROOT/$UXCFG"; }
ux_dbg() {	# the Developer options' USB shell switch on
	mkdir -p "$PGROOT/boot/x7game"
	printf 'usb_shell=on\nboot_console=off\n' >"$PGROOT/boot/x7game/devopts"
}
ux_rc() { printf '%s\n' "$2" >"$PGROOT/run/fake-xfer.$1.rc"; }	# a command's exit status
ux_status() { printf '%s\n' "$1" >"$PGROOT/run/x7-fake-usbxfer.status"; }
ux_pc_has() { mv "$PGROOT/share/roms" "$PGROOT/share/roms.pc"; }	# as after a start
ux_run() {
	local tag=$1 toks=$2
	shift 2
	run "$tag" "$PGROOT" "$toks" X7FE_FAKE_USBXFER="$UXFAKE" "$@"
}
UXSALT=00112233445566778899aabbccddeeff
UXHASH=$(python3 -I -c 'import hashlib, sys
print(hashlib.pbkdf2_hmac("sha256", b"0000", bytes.fromhex(sys.argv[1]), 1).hex())' "$UXSALT")
ux_sec() {	# the security file: child mode on (no PIN lock at start-up)
	mkdir -p "$PGROOT/uxsec"
	printf 'version=1\npin_len=4\npin_iters=1\npin_salt=%s\npin_hash=%s\n' \
		"$UXSALT" "$UXHASH" >"$PGROOT/uxsec/security"
	printf '%s\n' "$@" >>"$PGROOT/uxsec/security"
	chmod 600 "$PGROOT/uxsec/security"
}
# the cable comes in (the poll is once a second), then n ms for the dialog
UXPLUG="w300,Wudc=configured,w1800"
# a transfer started from the dialog (Charge only is where it opens when the
# switch is off: one up is Transfer files)
UXSTART="$UXPLUG,U,A,w1500"
# Settings list to System: R1 (Apps), R1 (Settings), 8 Downs to System, A
UXSYS='w300,R1,w500,R1,w600,D,D,D,D,D,D,D,D,A,w700'
ux_save() { cp "$PGROOT/$UXCFG" "$LOG/$1.cfg" 2>/dev/null || :; }

echo "== UX: Use USB to / Transfer files =="
rm -rf "$UXBASE"
mktree "$UXBASE"
chmod -R u+w "$UXBASE"
mkdir -p "$UXBASE/sys/class/udc/fake.usb"
printf 'not attached\n' >"$UXBASE/sys/class/udc/fake.usb/state"
# the stand-in x7-usb-transfer: one line per call in run/usbxfer.log; its
# exit status from run/fake-xfer.<command>.rc (0 when there is none); start
# and stop move the games away and back as the unmount and the mount do, and
# stop brings back a file the computer copied
cat >"$UXFAKE" <<'EOF'
#!/bin/sh
R=$X7FE_ROOT/run
S=$X7FE_ROOT/share
echo "$1" >>"$R/usbxfer.log"
rc=0
test -f "$R/fake-xfer.$1.rc" && rc=$(cat "$R/fake-xfer.$1.rc")
case $1 in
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
		test -d "$S/roms" && mv "$S/roms" "$S/roms.pc"
	elif test -f "$R/fake-xfer.start.status"; then
		# a failed start that left X7DATA with the computer
		cp "$R/fake-xfer.start.status" "$R/x7-fake-usbxfer.status"
		test -d "$S/roms" && mv "$S/roms" "$S/roms.pc"
	fi ;;
stop)
	case $rc in
	0|1)
		echo off >"$R/x7-fake-usbxfer.status"
		test -d "$S/roms.pc" && mv "$S/roms.pc" "$S/roms"
		printf 'x' >"$S/roms/snes/fromPC.smc"
		test "$rc" = 1 && echo exfat >"$R/x7-data.dirty" ;;
	esac ;;
unplugged|charge)
	# the card can be written again once the command has cleared its fault
	test -d "$S/system/logs/switcher.log" &&
		rmdir "$S/system/logs/switcher.log" ;;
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
# the cable already in when the frontend starts (or comes up on Home from
# a game): no dialog for a connection that was not seen
ux_fresh
printf 'configured\n' >"$PGROOT/sys/class/udc/fake.usb/state"
ux_run ux_already "w2500,q"
# The computer's side of a plug-in is quick: the udc says "default", then
# "addressed", then "configured". A port that was suspended (a cable pulled
# where there is nothing to sense it, or a computer asleep) and is set up again
# is a plug-in when the setting up was seen (cable_tick looks four times a
# second), not when it only wakes (resume: configured at once).
ux_fresh
ux_run ux_susp_replug "$UXPLUG,B,w300,Wudc=suspended,w1500,Wudc=default,w200,Wudc=addressed,w100,Wudc=configured,w1800,B,w300,q"
ux_fresh
ux_run ux_susp_resume "$UXPLUG,B,w300,Wudc=suspended,w1500,Wudc=configured,w1800,q"
# suspended >= UNPLUG_MS then configured (a cable pulled on this musb may
# read suspended): a new connection, asks again
ux_fresh
ux_run ux_susp_long "$UXPLUG,B,w300,Wudc=suspended,w3600,Wudc=configured,w1800,q"
# while Home's options panel is up the connection waits; closing the panel
# asks (the pending line then asked later)
ux_fresh
ux_run ux_pending "w300,X,w400,Wudc=configured,w1200,sUX-pending,B,w1200,sUX-pending-cleared,q"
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
ux_run ux_sys_off "$UXSYS,D,D,D,D,D,w300,A,w800,sUX-sys-off,B,w500,R,w800,R,w800,q"
ux_save ux_sys_off
ux_fresh
ux_dbg
ux_run ux_sys_on "$UXSYS,D,D,D,D,D,w300,A,w800,sUX-sys-on,D,D,A,w800,q"
ux_save ux_sys_on
# manual Transfer files (Settings > System): starts with the cable not
# attached, waits and says so, Stop works as usual
ux_fresh
ux_run ux_manual "$UXSYS,D,D,D,D,D,D,A,w1800,sUX-manual-wait,B,w500,R,w300,A,w1800,sUX-manual-back,q" \
	X7FE_DRAWLOG=1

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
# not mounted again: Home as with no X7DATA; the transfer's log lines stay
# queued while it is unmounted and go out on the later remount
ux_fresh
ux_rc stop 2
ux_run ux_nomount "$UXSTART,Wshare=0,Wxfer=ejected,w1500,sUX-nomount,Wshare=1,w1500,q"
# stop 2 while a repair holds its lock: nothing says it could not be mounted
ux_fresh
mkdir "$PGROOT/run/x7-datarepair.lock"
ux_rc stop 2
ux_run ux_repairstop "$UXSTART,Wxfer=ejected,w1500,q"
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
# child mode turned on under a transfer cannot happen from the screen; the
# tick still checks it (no run of it here)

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
    # the frontend's own line for each call: "x7fe: usbx run <cmd>"
    return re.findall(r"x7fe: usbx run (\w+)", err(tag))

def cmds(tag):
    # what the frontend asked for besides the status look
    return [c for c in runs(tag) if c != "status"]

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
   len(ask("ux_ingame")) == 1 and cmds("ux_ingame") == [] and
   "game over" in err("ux_ingame") and
   err("ux_ingame").find("x7fe: dialog title=[Use USB to]") >
   err("ux_ingame").find("game over"))
ck("a cable configured during a long gap (a game ran) and still configured "
   "is asked on the way back, fresh=1 (%s)" % ulog("ux_freshgap"),
   len(ask("ux_freshgap")) == 1 and cmds("ux_freshgap") == [] and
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
ck("a connection already there at start-up is not a plug-in: no 'configured' "
   "line of a refusal either (%s)" % ulog("ux_already"),
   len(opens("ux_already")) == 0)
ck("child mode says so (%s)" % refused("ux_child")[:1],
   len(refused("ux_child")) == 1 and "child mode" in refused("ux_child")[0])
ck("a suspended port set up again (default, addressed, configured) is a "
   "plug-in: asks again (%d opens)" % len(opens("ux_susp_replug")),
   len(opens("ux_susp_replug")) == 2)
ck("a suspended port that only wakes is not (%d opens)" %
   len(opens("ux_susp_resume")), len(opens("ux_susp_resume")) == 1 and
   cmds("ux_susp_resume") == [])
ck("a suspended port for 3.6 s then configured is a plug-in: asks again "
   "(%d opens, %s)" % (len(opens("ux_susp_long")),
                       [l for l in ulog("ux_susp_long")
                        if "suspended" in l and "new connection" in l]),
   len(opens("ux_susp_long")) == 2 and cmds("ux_susp_long") == [] and
   any("suspended" in l and "a new connection" in l
       for l in ulog("ux_susp_long")))
ck("a cable in when the frontend starts: nothing is asked",
   len(ask("ux_already")) == 0 and cmds("ux_already") == [])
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
          "[Resume after power off] [When connected to a computer] "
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
_r = page_named("ux_sys_on", "When connected to a computer")
ck("with the USB shell switch on USB debugging is offered too (%s)" % _r,
   len(_r) >= 1 and _r[0].endswith(
       ": [Ask] [Transfer files] [USB debugging] [Charge only]"))
_c = cfg("ux_sys_on")
ck("choosing USB debugging in the list saves usb_connect=debug (%r)" % _c,
   _c is not None and _c.count("usb_connect=") == 1 and
   _c.endswith("usb_connect=debug\n"))
ck("manual Transfer files: starts and stops by hand, same commands (%s)" %
   cmds("ux_manual"), cmds("ux_manual") == ["start", "stop"] and
   len(ask("ux_manual")) == 0 and
   "dialog title=[Transfer files] rows=0" in err("ux_manual") and
   "dialog title=[Stop Transfer files?]" in err("ux_manual") and
   any("Transfer files row: starting by hand" in l
       for l in ulog("ux_manual")))
_man = os.path.join(out, "UX-manual-wait.draw")
_man_txt = open(_man, encoding="utf-8").read() if os.path.exists(_man) else ""
ck("with no computer attached the transfer screen says to connect the USB "
   "cable (%s)" % ("found" if "Connect the USB cable to a computer." in
                   _man_txt else "missing"), "Connect the USB cable to a "
   "computer." in _man_txt and "X7DATA is on the computer as a USB drive."
   not in _man_txt)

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
   "ejected (%s)" % cmds("ux_boot_busy"),
   cmds("ux_boot_busy") == ["stop"] and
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
ck("not mounted again: it says so, Home has no X7DATA (%s)" %
   toasts("ux_nomount")[-1:],
   any("X7DATA could not be mounted again" in t for t in toasts("ux_nomount")))
ck("stop 2 while a repair holds its lock does not say it could not be mounted "
   "(%s)" % toasts("ux_repairstop"),
   not any("X7DATA could not be mounted again" in t
           for t in toasts("ux_repairstop")))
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
   systems("ux_boot_on") == ["4"] and cmds("ux_boot_on") == ["stop"])
ck("start-up with it ejected: stopped at once, then read (%s %s)" %
   (cmds("ux_boot_ejected"), systems("ux_boot_ejected")),
   cmds("ux_boot_ejected") == ["stop"] and
   systems("ux_boot_ejected") == ["4"] and
   "dialog title=[Transfer files]" not in err("ux_boot_ejected"))
ck("start-up in child mode with the computer having it: stopped at once, no "
   "screen (%s)" % cmds("ux_boot_child"),
   cmds("ux_boot_child") == ["stop"] and
   "dialog title=[Transfer files]" not in err("ux_boot_child"))
for p in ("ux_ask", "ux_askdbg", "ux_files", "ux_eject", "ux_bstop",
          "ux_nomount", "ux_launch", "ux_boot_on", "ux_dirty",
          "ux_startdirty", "ux_startnomount", "ux_pending", "ux_sys_off",
          "ux_sys_on", "ux_manual"):
    ee = err(p)
    sn = re.findall(r"x7fe: snapshot (\S+) missing=(\d+)", ee)
    ck("%s: every character has a glyph in its %d snapshots" % (p, len(sn)),
       sn and all(s[1] == "0" for s in sn))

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

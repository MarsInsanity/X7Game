#!/bin/bash
# g4pages - the fixes of the settings pages (review group G4), each with a
# check that fails without its fix:
#   FP-6  Reset all settings keeps a USB shell that is off, off
#   SYS-10 a usb_shell change (the switch, a reset) is applied at once
#         ("x7-usb-shell apply", after the file is written)
#   FP-4  a held D-pad going round a choice writes the settings file twice,
#         not once a step, and the last value lands
#   FP-9  the Systems page reaches a 45th system (it stopped at 40 rows)
#   FP-10 a bug report or a RetroArch reset that hangs is stopped
#   FC-11 Storage's game column greys a game no core runs (views_game_look)
# Sourced by pages.sh after the other scenarios, or run alone (it then
# builds and makes its own tree).
if [ -z "${PGDIR:-}" ] || ! type run >/dev/null 2>&1; then
	PGDIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
	. "$PGDIR/common.sh"
	mkdir -p "$OUT" "$LOG"
	build_asan
	G4_ALONE=1
fi
G4NOW='2026-03-04 10:11:12'
G4BASE=$FE/g4base
G4CFG=share/system/x7-settings.cfg
G4GAMES=share/system/frontend-games.cfg
G4DV=boot/x7game/devopts
G4SYSTEM='R1,w500,R1,w600,D,D,D,D,D,D,D,A,w500'

g4_fresh() {
	rm -rf "$PGROOT" "$PGSHARE"
	cp -a "$G4BASE" "$PGROOT"
	mv "$PGROOT/share" "$PGSHARE" && ln -s "$PGSHARE" "$PGROOT/share"
}
g4_cfg() { printf '%s\n' "$@" >>"$PGROOT/$G4CFG"; }
g4_run() {
	local tag=$1 toks=$2
	shift 2
	run "$tag" "$PGROOT" "$toks" X7FE_NOW="$G4NOW" "$@"
}
g4_ck() {	# g4_ck <msg> <condition command...>
	local m=$1
	shift
	if "$@"; then echo "ok: $m"; else echo "FAIL: $m"; fail=1; fi
}

mktree "$G4BASE"
chmod -R u+w "$G4BASE"
mkdir -p "$G4BASE/boot/x7game"

# a stand-in for /usr/libexec/x7-usb-shell: each call, with the devopts
# file as it is then (the call comes after the write)
g4_usbshell() {
	cat >"$PGROOT/run/fake-usb-shell" <<EOF
#!/bin/sh
printf '%s %s\n' "\$*" "\$(tr '\n' ' ' <"$PGROOT/$G4DV" 2>/dev/null || echo none)" \
	>>"$PGROOT/run/usb-shell.log"
EOF
	chmod +x "$PGROOT/run/fake-usb-shell"
}
G4USB="X7FE_FAKE_USBSHELL=$PGROOT/run/fake-usb-shell"

echo "== G4/FP-6: Reset all settings keeps the USB shell off =="
g4_fresh
g4_cfg dev_options=1
g4_usbshell
printf 'usb_shell=off\nboot_console=on\n' >"$PGROOT/$G4DV"
g4_run g4reset "$G4SYSTEM,D,D,D,D,D,A,w500,D,w100,A,w500,q" "$G4USB"
g4_ck "the reset applied the shell's state once, after writing it ($(cat "$PGROOT/run/usb-shell.log" 2>/dev/null))" \
	test "$(cat "$PGROOT/run/usb-shell.log" 2>/dev/null)" = \
	     "apply usb_shell=off boot_console=off "
g4_ck "the reset ran" \
	grep -q 'devopts reset' "$LOG/g4reset.err"
g4_ck "usb_shell is still off after the reset ($(tr '\n' ' ' <"$PGROOT/$G4DV" 2>/dev/null))" \
	grep -qx 'usb_shell=off' "$PGROOT/$G4DV"
g4_ck "the boot text is back to its default (off)" \
	grep -qx 'boot_console=off' "$PGROOT/$G4DV"
# a shell that is on: the file goes (both defaults), as before
g4_fresh
g4_cfg dev_options=1
g4_usbshell
printf 'usb_shell=on\nboot_console=on\n' >"$PGROOT/$G4DV"
g4_run g4reset2 "$G4SYSTEM,D,D,D,D,D,A,w500,D,w100,A,w500,q" "$G4USB"
g4_ck "a shell that was on: the file is gone (the defaults)" \
	test ! -e "$PGROOT/$G4DV"
g4_ck "and applied once, after the file went ($(cat "$PGROOT/run/usb-shell.log" 2>/dev/null))" \
	test "$(cat "$PGROOT/run/usb-shell.log" 2>/dev/null)" = "apply none"

echo "== G4/SYS-10: the USB debug shell switch applies at once =="
g4_fresh
g4_cfg dev_options=1
g4_usbshell
# no file (the shell on): USB debug shell switched off, then the boot text
# switched (that one is no business of the shell's)
g4_run g4usb "$G4SYSTEM,D,D,D,D,A,w500,D,A,w300,D,A,w300,q" "$G4USB"
g4_ck "switching the shell off applied it once, after writing ($(cat "$PGROOT/run/usb-shell.log" 2>/dev/null))" \
	test "$(cat "$PGROOT/run/usb-shell.log" 2>/dev/null)" = \
	     "apply usb_shell=off boot_console=off "
g4_ck "the boot text switch was written (and applied nothing)" \
	grep -qx 'boot_console=on' "$PGROOT/$G4DV"

echo "== G4/FP-4: Reduce motion held round: two writes, the last value =="
g4_fresh
# Display, down to Reduce motion, Right five times in a row (one a frame:
# a held key repeats every 90 ms, faster than that), then still
g4_run g4burst 'R1,w500,R1,w600,D,D,D,A,w500,D,D,D,D,D,D,D,w300,R,R,R,R,R,w1500,q'
n=$(grep -c 'sysconf written' "$LOG/g4burst.err")
g4_ck "five changes in a burst: the file written twice ($n)" test "$n" -eq 2
g4_ck "the last value is in the file ($(grep reduce_motion "$PGROOT/$G4CFG"))" \
	grep -qx 'reduce_motion=2' "$PGROOT/$G4CFG"

echo "== G4/FP-9: the Systems page reaches every system =="
g4_fresh
{
	echo '# 45 systems, a game each'
	for i in $(seq -w 1 45); do
		printf 'tsys%s snes9x2005 Test System %s\n' "$i" "$i"
		mkdir -p "$PGROOT/share/roms/tsys$i"
		printf 'g%s' "$i" >"$PGROOT/share/roms/tsys$i/game$i.smc"
	done
} >"$PGROOT/usr/share/x7game/systems.txt"
# Customization > Systems, down 44 rows to the 45th, A
g4_run g4sys "R1,w500,R1,w600,D,D,D,D,D,A,w500,D,A,w500,D,A,w500,$(printf 'D,%.0s' $(seq 1 44))w300,A,w500,q"
g4_ck "the 45th system switched ($(grep -c auto_colors "$PGROOT/$G4GAMES" 2>/dev/null) lines)" \
	grep -qP '^tsys45\t\*\tauto_colors\ton$' "$PGROOT/$G4GAMES"
g4_ck "and not the 40th" \
	sh -c "! grep -qP '^tsys40\t' '$PGROOT/$G4GAMES'"

echo "== G4/FC-11: Storage greys a game no core runs, as the Games tab =="
g4_fresh
# an arcade set no core of the console knows: the biggest game, the first
# row of Storage > Games; mslug (a set the Neo Geo core runs) further down
head -c 30000 /dev/zero >"$PGROOT/share/roms/fbneo/zzznotaset.zip"
head -c 20000 /dev/zero >"$PGROOT/share/roms/fbneo/mslug.zip"
g4_run g4grey 'R1,w500,R1,w600,D,A,w900,A,w900,D,w600,q'
g4_ck "the set no core runs is drawn greyed" \
	grep -q 'storage game look roms/fbneo/zzznotaset.zip grey=1' \
	"$LOG/g4grey.err"
g4_ck "a set a core runs is not" \
	grep -q 'storage game look roms/fbneo/mslug.zip grey=0' "$LOG/g4grey.err"

echo "== G4/FP-10: a helper that hangs is stopped =="
g4_fresh
g4_cfg dev_options=1
printf '#!/bin/sh\nexec sleep 60\n' >"$PGROOT/run/fake-bugreport-hang"
chmod +x "$PGROOT/run/fake-bugreport-hang"
t0=$(date +%s)
g4_run g4bughang "$G4SYSTEM,D,D,D,D,A,w500,D,D,D,A,w800,q" \
    X7FE_FAKE_BUGREPORT="$PGROOT/run/fake-bugreport-hang" \
    X7FE_CHILD_TIMEOUT_MS=700
t1=$(date +%s)
g4_ck "the bug report that hangs is stopped ($((t1 - t0)) s)" \
	test $((t1 - t0)) -lt 40
g4_ck "and reported as not made (rc -1)" \
	grep -q 'bugreport rc=-1' "$LOG/g4bughang.err"
g4_fresh
d="$PGROOT/usr/share/x7game/apps"
mkdir -p "$d"
cp "$REPO/br2-external/board/r36sx/overlay/usr/share/x7game/apps/retroarch.app" "$d/"
t0=$(date +%s)
g4_run g4resethang "R1,w600,X,w200,D,A,w200,D,A,w800,q" \
    X7FE_FAKE_RESET='exec sleep 60' X7FE_CHILD_TIMEOUT_MS=700
t1=$(date +%s)
g4_ck "the RetroArch reset that hangs is stopped ($((t1 - t0)) s)" \
	test $((t1 - t0)) -lt 40
g4_ck "and said so" grep -q 'took too long: stopped' "$LOG/g4resethang.err"
unset d n t0 t1
echo "== g4pages: $([ "$fail" -eq 0 ] && echo PASS || echo FAIL) =="
if [ "${G4_ALONE:-0}" = 1 ]; then
	exit "$fail"
fi

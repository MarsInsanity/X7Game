#!/bin/bash
# fix5_system - Settings > System's two switches (docs/GAME-SWITCHER.md):
# the Game Switcher and Resume after power off rows are there, a toggle
# writes its key (a refused write toasts, as other rows do), a saved 0
# shows as off (A writes 1 back), and Reset all settings puts both back
# on. Sourced by pages.sh after the other
# scenarios, or run alone:
#   bash tests/frontend/fix5_system.sh
if [ -z "${PGDIR:-}" ] || ! type x7_work_init >/dev/null 2>&1; then
	PGDIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
	. "$PGDIR/common.sh"
	mkdir -p "$OUT" "$LOG"
	F5_ALONE=1
fi

F5=$X7TEST_WORK/fix5
rm -rf "$F5"
mktree "$F5/tree"
F5T=$F5/tree
F5CFG=$F5T/share/system/x7-settings.cfg
if [ -n "${F5_ALONE:-}" ]; then
	build_asan
fi

# Home -> R1 (Apps) -> R1 (Settings); 8 rows down the Settings list is
# System (Battery, Storage, Memory, Display, Sound, Customization, Apps,
# Security, System); A opens it
F5SYS='R1,w500,R1,w600,D,D,D,D,D,D,D,D,A,w500'
# on the System page: Languages, Time & date, Game Switcher, Hold FN for,
# Games in the switcher, Resume after power off, When connected to a computer,
# Transfer files, Reset all settings, BIOS Checklist (developer options are
# locked here)

f5run() {	# f5run <tag> <tokens>
	run "$1" "$F5T" "$2" X7FE_NOW='2026-03-04 10:11:12'
}

f5has() {	# f5has <file> <text>
	grep -qF -- "$2" "$1"
}

f5key() {	# f5key <key> <value>: the settings file's one line for the key
	local n
	n=$(grep -c "^$1=" "$F5CFG" 2>/dev/null)
	[ "$n" = 1 ] && grep -qx "$1=$2" "$F5CFG"
}

echo "== F5: the Game Switcher and Resume after power off switches =="
f5run f5a "$F5SYS,D,D,A,w700,D,A,w700,q"
ck "System has the Game Switcher and Resume after power off rows" eval \
	'f5has "$LOG/f5a.err" "[Game Switcher]" &&
	 f5has "$LOG/f5a.err" "[Resume after power off]"'
ck "A on each writes its key at once: game_switcher=0, power_resume=0" eval \
	'f5key game_switcher 0 && f5key power_resume 0'

# the same tree again: the rows come up off, so A turns them back on
# (switching the Game Switcher on brings its two rows back between it and
# Resume after power off: three rows down)
f5run f5b "$F5SYS,D,D,A,w700,D,D,D,A,w700,q"
ck "...both read back as off and A writes 1: game_switcher=1, power_resume=1" \
	eval 'f5key game_switcher 1 && f5key power_resume 1'

# Reset all settings: both keys off first, then rows down to Reset, A, R
# (off Cancel), A
printf 'game_switcher=0\npower_resume=0\ngs_hold_ms=1500\ngs_games=50\n' >>"$F5CFG"
f5run f5c "$F5SYS,D,D,D,D,D,D,A,w500,R,w200,A,w700,q"
ck "Reset all settings takes the keys away (the hold time and the number of games too)" eval \
	'! grep -q "^game_switcher=" "$F5CFG" &&
	 ! grep -q "^power_resume=" "$F5CFG" &&
	 ! grep -q "^gs_hold_ms=" "$F5CFG" &&
	 ! grep -q "^gs_games=" "$F5CFG"'

# and they come back on (the default): A on each writes 0 again
f5run f5d "$F5SYS,D,D,A,w700,D,A,w700,q"
ck "...so both are on again: A writes 0, as it did the first time" eval \
	'f5key game_switcher 0 && f5key power_resume 0'

# a write the card refuses: cfgwrite's temp file (a hidden .tmp beside
# the settings file) made a directory, so each toggle fails at once -
# the toast says so and the file keeps its values. Two toggles, well
# apart: whichever the burst-settle delays, the second writes at once
mkdir "$F5T/share/system/.x7-settings.cfg.tmp"
f5run f5e "$F5SYS,D,D,A,w900,D,A,w900,q"
rmdir "$F5T/share/system/.x7-settings.cfg.tmp"
ck "a refused write toasts Could not save the setting, keys unchanged" eval \
	'f5has "$LOG/f5e.err" "toast Could not save the setting" &&
	 f5key game_switcher 0 && f5key power_resume 0'

# Hold FN for: a row under Game Switcher while it is on (0.5 s to 5 s, 3 s
# by default: the radio list opens on it), A opens the list, two up is 2 s;
# off, the row is gone
sed -i '/^game_switcher=/d;/^power_resume=/d;/^gs_hold_ms=/d' "$F5CFG"
f5run f5f "$F5SYS,D,D,D,A,w600,U,U,A,w700,q"
ck "Hold FN for is there under Game Switcher, and 2 s is saved as gs_hold_ms=2000" eval \
	'f5has "$LOG/f5f.err" "[Hold FN for]" && f5key gs_hold_ms 2000'
printf 'game_switcher=0\n' >>"$F5CFG"
f5run f5g "$F5SYS,w300,q"
ck "with the Game Switcher off its two rows are gone" eval \
	'! f5has "$LOG/f5g.err" "[Hold FN for]" &&
	 ! f5has "$LOG/f5g.err" "[Games in the switcher]"'
sed -i '/^game_switcher=/d;/^gs_hold_ms=/d' "$F5CFG"
printf 'gs_hold_ms=9000\n' >>"$F5CFG"
f5run f5h "$F5SYS,D,D,D,A,w600,U,U,A,w700,q"
ck "a value out of range reads as 5 s: two up from it is 4 s" eval \
	'f5key gs_hold_ms 4000'

# Games in the switcher: the row under that one (5 to 100, 20 by default):
# Right is the next number, A opens the list on the one in force
sed -i '/^gs_hold_ms=/d' "$F5CFG"
f5run f5i "$F5SYS,D,D,D,D,R,w900,q"
ck "Games in the switcher is there, and Right from 20 is 25 (gs_games=25)" eval \
	'f5has "$LOG/f5i.err" "[Games in the switcher]" && f5key gs_games 25'
f5run f5j "$F5SYS,D,D,D,D,A,w600,D,D,D,D,D,A,w700,q"
ck "its list opens on 25: five down is 100" eval 'f5key gs_games 100'
for v in 33:40 9999:5 1:10 lots:25; do
	sed -i '/^gs_games=/d' "$F5CFG"
	printf 'gs_games=%s\n' "${v%:*}" >>"$F5CFG"
	f5run "f5k${v%:*}" "$F5SYS,D,D,D,D,R,w900,q"
	ck "gs_games=${v%:*} in the file: one to the right is ${v#*:}" f5key gs_games "${v#*:}"
done
sed -i '/^gs_games=/d' "$F5CFG"
mkdir "$F5T/share/system/.x7-settings.cfg.tmp"
f5run f5l "$F5SYS,D,D,D,D,R,w900,q"
rmdir "$F5T/share/system/.x7-settings.cfg.tmp"
ck "a refused write toasts, and the file has no such key" eval \
	'f5has "$LOG/f5l.err" "toast Could not save the setting" &&
	 ! grep -q "^gs_games=" "$F5CFG"'

if [ -n "${F5_ALONE:-}" ]; then
	echo "== fix5_system: $([ "$fail" -eq 0 ] && echo PASS || echo FAIL) =="
	exit "$fail"
fi

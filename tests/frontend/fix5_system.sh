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
# on the System page: Languages, Time & date, Game Switcher, Resume after
# power off, Reset all settings (developer options are locked here)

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
f5run f5b "$F5SYS,D,D,A,w700,D,A,w700,q"
ck "...both read back as off and A writes 1: game_switcher=1, power_resume=1" \
	eval 'f5key game_switcher 1 && f5key power_resume 1'

# Reset all settings: both keys off first, then rows down to Reset, A, R
# (off Cancel), A
printf 'game_switcher=0\npower_resume=0\n' >>"$F5CFG"
f5run f5c "$F5SYS,D,D,D,D,A,w500,R,w200,A,w700,q"
ck "Reset all settings takes both keys away" eval \
	'! grep -q "^game_switcher=" "$F5CFG" &&
	 ! grep -q "^power_resume=" "$F5CFG"'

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

if [ -n "${F5_ALONE:-}" ]; then
	echo "== fix5_system: $([ "$fail" -eq 0 ] && echo PASS || echo FAIL) =="
	exit "$fail"
fi

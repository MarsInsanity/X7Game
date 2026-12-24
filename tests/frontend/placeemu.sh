#!/bin/bash
# placeemu - a saved place is loaded in the emulator that saved it
# (launch_emu.c, x7pos.c's <key>.emu), whichever way it is started: the Game
# page's A, the Game Switcher, the start after POWER; and the state the play
# time ended on as well. Each start is checked by the emulator it is given
# and by what that one is told to load:
#   - another emulator chosen since, for the game or the system
#   - that emulator gone with an update: nothing is loaded, the place stays
#   - no .emu file, or one of another record (a place v0.5.0-rc2 saved after
#     a rollback): the system's first emulator, of two the one of the set
#   - a damaged one, one of 1 MiB, one with a path in it: nothing is loaded
# Sourced by pages.sh after feat_launch.sh, whose helpers it uses, or run
# alone.
if [ -z "${PGDIR:-}" ] || ! type fl_pos >/dev/null 2>&1; then
	PGDIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
	. "$PGDIR/common.sh"
	mkdir -p "$OUT" "$LOG"
	build_asan
	# feat_launch.sh's helpers without its tests
	eval "$(sed '/^echo "== FEAT-LAUNCH/,$d; /^if \[ -z "\${PGDIR/,/^fi$/d' \
		"$PGDIR/feat_launch.sh")"
	PE_ALONE=1
fi
echo "== PLACE-EMU: a saved place and its emulator =="

# pe_fresh <snes emulators>: a card with these for snes, a running emulator's
# FIFO, no settings
pe_fresh() {
	fl_fresh
	sed -i "s/^snes[[:space:]].*/snes $1 Super Nintendo/" \
		"$PGROOT/usr/share/x7game/systems.txt"
	mkfifo "$PGROOT/run/x7-emu.cmd"
	rm -f "$PGROOT/run/game.log"
	PEPOS=$PGSHARE/system/positions
}
# pe_choose <game or *> <emulator>
pe_choose() {
	printf 'snes\t%s\temulator\t%s\n' "$1" "$2" \
		>>"$PGSHARE/system/frontend-games.cfg"
}
# pe_place <profile> [boot]: mario's place, saved at 1772600000; its key in PEK
pe_place() { PEK=$(fl_pos "$1" snes mario.smc 1772600000 ${2:+boot}); }
pe_emu() { printf "$1" >"$PEPOS/$PEK.emu"; }	# its .emu file
# pe_run <tag> <how> [ENV=VALUE...]: start (A on the Game page), pick (the
# switcher), boot (the start after POWER), exit (start, then Exit Game)
pe_run() {
	local tag=$1 toks

	case $2 in
	start) toks="w300,A,w800,A,w2500,w2000,q" ;;
	exit) toks="w300,A,w800,A,w2500,w2000,FN,w500,D,D,D,D,D,D,D,A,w800,q" ;;
	pick) toks="$PE_HOLD,w200,A,w6000,q" ;;
	boot) toks="w300,w3000,q" ;;
	esac
	shift 2
	run "$tag" "$PGROOT" "$toks" X7FE_NOW="$FLNOW" \
	    X7FE_FAKE_GAME="exec python3 -I $PGDIR/igaux/fakeemu.py $PGROOT" "$@"
}
PE_HOLD=$(sed -n "s/^SW_HOLD=['\"]*\([^'\"]*\)['\"]*.*/\1/p" "$PGDIR/switcher.sh")
# pe_is <tag> <emulator> <slot or ->: started in it, and told to load that
pe_is() {
	local got

	grep -qF "launching $PGROOT/share/roms/snes/mario.smc on $2 (headless)" \
		"$LOG/$1.err" || { grep launching "$LOG/$1.err"; return 1; }
	got=$(sed -n 's/^command: LOAD_STATE_SLOT //p' "$PGROOT/run/game.log" |
		tr '\n' ' ')
	[ "$got" = "${3#-}${3:+ }" ] || [ "$3" = - -a -z "$got" ] ||
		{ echo "loaded: $got"; return 1; }
}
pe_none() { ! grep -q launching "$LOG/$1.err"; }
PEALL=snes9x2005,snes9x2002,snes9x2010
PERIGHT='emu=snes9x2010\nsaved=1772600000\nbefore=5\n'

# --- another emulator is chosen now
for _h in start pick boot; do
	pe_fresh $PEALL
	pe_place main boot
	[ $_h = boot ] || rm "$PEPOS/boot-resume"
	pe_emu "$PERIGHT"
	printf 'second\n' >"$PEPOS/$PEK.stale"	# (x7-position's, for rc2)
	pe_choose mario.smc snes9x2002
	pe_run "pe-other-$_h" $_h
	fl_ck "$_h: the place is loaded in its own emulator, not the chosen one" \
		pe_is "pe-other-$_h" snes9x2010 99
	fl_ck "$_h: ... and is marked older then" \
		test "$(cat "$PEPOS/$PEK.stale")" = 1
done
rm -f "$PGROOT/run/game.log"
pe_run pe-next start
fl_ck "the next plain start: the chosen emulator again, nothing loaded" \
	pe_is pe-next snes9x2002 -

pe_fresh $PEALL
pe_place main
pe_emu 'emu=snes9x2005\nsaved=1772600000\n'
pe_choose '*' snes9x2010
pe_run pe-first start
fl_ck "a place of the first emulator, a second one chosen for the system" \
	pe_is pe-first snes9x2005 99

# --- that emulator is not in the image any more
for _h in start pick boot; do
	pe_fresh snes9x2005,snes9x2002
	pe_place main boot
	[ $_h = boot ] || rm "$PEPOS/boot-resume"
	pe_emu "$PERIGHT"
	pe_run "pe-gone-$_h" $_h
	if [ $_h = start ]; then
		fl_ck "start, its emulator gone: from the game's start, no state loaded" \
			pe_is pe-gone-start snes9x2005 -
		fl_ck "start, ... and it does not say that it goes on" \
			sh -c "! grep -q 'toast Continuing' '$LOG/pe-gone-start.err'"
	else
		fl_ck "$_h, its emulator gone: nothing starts" pe_none "pe-gone-$_h"
		fl_ck "$_h, ... it says so" \
			grep -q 'toast Could not go back into the game' \
				"$LOG/pe-gone-$_h.err"
		fl_ck "$_h, ... and the place is not marked" \
			test ! -e "$PEPOS/$PEK.stale"
	fi
	fl_ck "$_h, ... the place, its picture and its emulator stay" \
		sh -c "cd '$PEPOS' && test -s $PEK.pos -a -s $PEK.x7th -a -s $PEK.emu"
done

# Exit Game: nothing was played from the place, so it stays (and one that was
# loaded goes)
pe_fresh snes9x2005,snes9x2002
pe_place main
pe_emu "$PERIGHT"
pe_run pe-gone-exit exit
fl_ck "exit, its emulator gone: Exit Game ended the game and kept the place" \
	sh -c "grep -q 'SIGTERM #1' '$PGROOT/run/game.log' &&
	       ! grep -q 'position cleared' '$LOG/pe-gone-exit.err' &&
	       cd '$PEPOS' && test -s $PEK.pos -a -s $PEK.x7th -a -s $PEK.emu"
pe_fresh $PEALL
pe_place main
pe_emu "$PERIGHT"
pe_run pe-here-exit exit
fl_ck "exit, its emulator there: loaded, so Exit Game clears it" \
	sh -c "grep -q 'position cleared snes mario.smc' '$LOG/pe-here-exit.err' &&
	       test ! -e '$PEPOS/$PEK.pos'"

# --- nothing says which: a place from before, and one that v0.5.0-rc2 saved
# over a newer system's (it leaves the .emu file of the old record there)
for _f in "" 'emu=snes9x2010\nsaved=1772500000\nbefore=1772400000\n'; do
	_n=${_f:+rc2}
	pe_fresh $PEALL
	pe_place main
	[ -z "$_f" ] || pe_emu "$_f"
	pe_run "pe-old$_n" start
	fl_ck "${_n:-no file}: loaded in the first emulator" \
		pe_is "pe-old$_n" snes9x2005 99
	pe_fresh $PEALL
	pe_place main
	[ -z "$_f" ] || pe_emu "$_f"
	pe_choose '*' snes9x2010
	pe_run "pe-old2$_n" start
	fl_ck "${_n:-no file}: ... also with a second one chosen" \
		pe_is "pe-old2$_n" snes9x2005 99
done

# --- a .emu file that says nothing
_i=0
for _f in '' 'emu=../../bin/sh\nsaved=1772600000\n' 'emu=snes9x2010\nsav' BIG LINK; do
	_i=$((_i + 1))
	for _s in $PEALL snes9x2005; do
		pe_fresh $_s
		pe_place main
		case $_f in
		BIG) { printf 'emu=snes9x2010\nsaved=1772600000\n'
			head -c 1048576 /dev/zero; } >"$PEPOS/$PEK.emu" ;;
		LINK) pe_emu "$PERIGHT"
			mv "$PEPOS/$PEK.emu" "$PEPOS/other"
			ln -s other "$PEPOS/$PEK.emu" ;;
		*) pe_emu "$_f" ;;
		esac
		pe_run "pe-bad$_i" start
		if [ $_s = snes9x2005 ]; then
			fl_ck "damaged .emu $_i, one emulator: it can only be that one" \
				pe_is pe-bad$_i snes9x2005 99
		else
			fl_ck "damaged .emu $_i: nothing loaded, the place kept" \
				sh -c "test -s '$PEPOS/$PEK.pos'"
			fl_ck "damaged .emu $_i: ... the game starts" \
				pe_is pe-bad$_i snes9x2005 -
		fi
	done
done

# --- child mode: the child's place in the child's emulator; switched on in
# between, the parent's place is not the child's
pe_fresh $PEALL
fl_sec child=1 boot_lock=0
pe_place main
pe_emu 'emu=snes9x2002\nsaved=1772600000\n'
PEM=$PEK
pe_place child boot
pe_emu "$PERIGHT"
BIN=$FLSECBIN pe_run pe-child boot
fl_ck "child mode: the child's place in its own emulator" \
	pe_is pe-child snes9x2010 99
fl_ck "child mode: ... the parent's is as it was" \
	sh -c "cd '$PEPOS' && test -s $PEM.pos -a -s $PEM.emu -a ! -e $PEM.stale"

# --- the state the play time ended on: slot 10, in the emulator it is of,
# also with a place of another one
# pe_time <state's folder under saves-child/>
pe_time() {
	mkdir -p "$PGSHARE/saves-child/$1"
	printf state >"$PGSHARE/saves-child/$1/mario.state10"
	fl_sec child=1 boot_lock=0 limit_min=60
	printf 'played_s=0\nresume_folder=snes\nresume_entry=mario.smc\nresume_state=%s\n' \
		"$PGROOT/share/saves-child/$1/mario.state10" >"$FLSEC/playtime"
	PEPAT=/share/saves-child/$1/mario.state%d
}
pe_fresh $PEALL
pe_time .cores/snes9x2010/snes
pe_choose '*' snes9x2002
pe_place child
pe_emu 'emu=snes9x2005\nsaved=1772600000\n'
BIN=$FLSECBIN pe_run pe-time start X7FE_STATE_PATTERN="$PEPAT"
fl_ck "time's up in a second emulator, another chosen since: loaded in its own" \
	pe_is pe-time snes9x2010 10
pe_fresh $PEALL
pe_time snes
pe_choose '*' snes9x2002
BIN=$FLSECBIN pe_run pe-time1 start X7FE_STATE_PATTERN="$PEPAT"
fl_ck "time's up in the first emulator, a second one chosen since" \
	pe_is pe-time1 snes9x2005 10
# its emulator is gone: the running one is not told to load it (nor the place
# of a third one), and the state stays
pe_fresh snes9x2005,snes9x2002
pe_time .cores/snes9x2010/snes
pe_place child
pe_emu 'emu=snes9x2002\nsaved=1772600000\n'
BIN=$FLSECBIN run pe-time2 "$PGROOT" "w300,A,w800,A,w2500,w36000,q" \
	X7FE_NOW="$FLNOW" X7FE_STATE_PATTERN=/share/saves-child/snes/mario.state%d \
	X7FE_FAKE_GAME="exec python3 -I $PGDIR/igaux/fakeemu.py $PGROOT"
fl_ck "time's up, its emulator gone: nothing is loaded in the other" \
	pe_is pe-time2 snes9x2005 -
fl_ck "time's up, ... its state and the place stay" \
	test -s "$PGSHARE/saves-child/.cores/snes9x2010/snes/mario.state10" \
		-a -s "$PEPOS/$PEK.pos"

if [ -n "${PE_ALONE:-}" ]; then
	echo "== placeemu: $([ "$fail" -eq 0 ] && echo PASS || echo FAIL) =="
	exit "$fail"
fi

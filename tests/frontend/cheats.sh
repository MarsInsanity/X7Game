#!/bin/bash
# cheats - the in-game Cheats page: an emulator whose core cannot do
# cheats (stella2014) says "This emulator cannot use cheats" instead of
# naming a cheat file that could never work; FCEUmm, which can, keeps the
# "No cheats for this game" page with the file's place (the cheats= line
# of x7-emu.info, shown as X7DATA/...). Sourced by pages.sh after the
# other scenarios, or run alone (it then builds and makes its own tree).
if [ -z "${PGDIR:-}" ] || ! type run >/dev/null 2>&1; then
	PGDIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
	. "$PGDIR/common.sh"
	mkdir -p "$OUT" "$LOG"
	build_asan
	CH_ALONE=1
fi
CHNOW='2026-03-04 10:11:12'
CHBASE=$FE/chbase

if [ ! -d "$CHBASE" ]; then
	mktree "$CHBASE"
	chmod -R u+w "$CHBASE"
	# one game of an emulator that can do cheats (FCEUmm) and one whose
	# core cannot (stella2014)
	rm -rf "$CHBASE/share/roms/psx" "$CHBASE/share/roms/fbneo" \
	       "$CHBASE/share/roms/snes"
	mkdir -p "$CHBASE/share/roms/nes" "$CHBASE/share/roms/atari2600"
	printf 'nes' >"$CHBASE/share/roms/nes/nova.nes"
	printf 'a26' >"$CHBASE/share/roms/atari2600/combat.a26"
	chmod -R u+w "$CHBASE"
fi
ch_fresh() {	# ch_fresh <nes|atari2600>: only that system's folder is there
	rm -rf "$PGROOT" "$PGSHARE"
	cp -a "$CHBASE" "$PGROOT"
	if [ "$1" = nes ]; then
		rm -rf "$PGROOT/share/roms/atari2600"
	else
		rm -rf "$PGROOT/share/roms/nes"
	fi
	mv "$PGROOT/share" "$PGSHARE" && ln -s "$PGSHARE" "$PGROOT/share"
	mkdir -p "$PGROOT/run" "$PGROOT/dev"
	truncate -s $((640 * 960 * 2)) "$PGROOT/dev/fb0"
}

# the fake emulator of igaux/secemu.py: x7-emu.info, the command FIFO
CH_NES="exec python3 -I $PG/igaux/secemu.py $PGROOT /share/saves/nes/nova.state%d"
CH_A26="exec python3 -I $PG/igaux/secemu.py $PGROOT /share/saves/atari2600/combat.state%d"
# A, A starts the game (the cartridge animation takes about 3 s); FN, four
# Downs, A opens Cheats (Continue, Save, Load, Reset, Cheats)
CH_TOKS="w300,A,w800,A,w4000,FN,w700,D,D,D,D,A,w1000,q"

ch_fresh nes
run ch_nes "$PGROOT" "$CH_TOKS" X7FE_NOW="$CHNOW" \
    X7FE_FAKE_GAME="$CH_NES" X7FE_CHEATS=/share/cheats/nes/nova.cht
ck "FCEUmm (can use cheats): the Cheats page says where the file goes" \
	sh -c "grep -q 'x7fe: ingame cheats support=yes' '$LOG/ch_nes.err' &&
	       grep -q 'x7fe: ingame no-cheats: file goes at X7DATA/cheats/nes/nova.cht' '$LOG/ch_nes.err'"

ch_fresh atari2600
run ch_a26 "$PGROOT" "$CH_TOKS" X7FE_NOW="$CHNOW" X7FE_FAKE_GAME="$CH_A26"
ck "stella2014 (cannot use cheats): the Cheats page says so" \
	sh -c "grep -q 'x7fe: ingame cheats support=no' '$LOG/ch_a26.err' &&
	       grep -q 'x7fe: ingame no-cheats: emulator cannot use cheats' '$LOG/ch_a26.err'"

# a cheat that only works from the start: switched on, then Exit Game at once.
# The second one is switched on and off again: nothing to send
ch_fresh nes
run ch_exit "$PGROOT" "w300,A,w800,A,w4000,FN,w700,D,D,D,D,A,w400,A,D,A,A,w200,B,w400,D,D,D,A,w4000,q" \
    X7FE_NOW="$CHNOW" X7FE_FAKE_GAME="$CH_NES" X7FE_CHEATS=/share/cheats/nes/nova.cht \
    X7FE_CHEAT_LIST='0:Start in world 8;0:Infinite lives'
cat "$PGROOT/run/game.log" 2>/dev/null
ck "a cheat switched right before Exit Game reaches the emulator" \
	sh -c "[ \"\$(grep '^command: CHEAT_SET' '$PGROOT/run/game.log')\" = 'command: CHEAT_SET 0 1' ] &&
	       grep -q '^exit after 1 SIGTERM' '$PGROOT/run/game.log'"

if [ -n "${CH_ALONE:-}" ]; then
	echo "== cheats: $([ "$fail" -eq 0 ] && echo PASS || echo FAIL) =="
	exit "$fail"
fi

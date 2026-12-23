#!/bin/bash
# switcher_accept - the Game Switcher and power resume, checked from
# docs/GAME-SWITCHER.md alone: the spec, not the builders' code.
#   A0  no positions: holding FN on Home opens nothing
#   A1  FN held on Home opens the switcher on the saved positions; A goes
#       back into the newest one and the game gets LOAD_STATE_SLOT 99
#   A1b Right moves the focus; B closes it: no game starts
#   A2  FN held 3 s in a game: x7-position saves (no --boot), the game ends
#       as Exit Game does and the switcher opens on it
#   A3  Exit Game saves no position and clears the game's old one
#   A4  /run/x7-power-resume while a game runs, only with the setting on,
#       and gone when it ends
#   A5  a boot marker resumes at start-up, once, and is used up
#   A6  with power_resume off the boot marker is not used
#   A7  both settings off: none of it
#
# The in-game FN hold is scripted as !fnhold ... !fnrelease (launch.c's
# stand-in for FN held alone); the Home hold as the test build's
# +<key> ... -<key> hold (input.c). SA_FN_HOLD and SA_FN_HOLD_HOME
# override either in the environment while the conventions settle.
# Also runs alone: bash tests/frontend/switcher_accept.sh
if [ -z "${PGDIR:-}" ] || ! type run >/dev/null 2>&1; then
	PGDIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
	. "$PGDIR/common.sh"
	mkdir -p "$OUT" "$LOG"
	build_asan
	SA_ALONE=1
fi
SANOW='2026-03-04 10:11:12'
SACFG=share/system/x7-settings.cfg
SAPOS=share/system/positions
# a hold: press and keep the key, wait past the hold time, let it go
SA_FN_HOLD=${SA_FN_HOLD:-!fnhold,w3400,!fnrelease}	# in a game: 3 s
SA_FN_HOLD_HOME=${SA_FN_HOLD_HOME:-+FN,w2000,-FN}	# on Home: opens it
SA_START='w300,A,w1600,A,w4500'	# Home: open snes, start its first game

SABASE=$FE/switcher-base
if [ ! -d "$SABASE" ]; then
	mktree "$SABASE"
	chmod -R u+w "$SABASE"
fi

sa_fresh() {
	rm -rf "$PGROOT" "$PGSHARE"
	cp -a "$SABASE" "$PGROOT"
	mv "$PGROOT/share" "$PGSHARE" && ln -s "$PGSHARE" "$PGROOT/share"
	mkdir -p "$PGROOT/$SAPOS" "$PGROOT/run/fakebin" \
		 "$PGROOT/usr/libexec" "$PGROOT/dev"
	# the in-game menu needs a screen to draw on (two pages of the panel):
	# without this file it does not open at all, as on a console with no
	# frame buffer
	truncate -s $((640 * 960 * 2)) "$PGROOT/dev/fb0"
	sa_fake_position
}
sa_cfg() { printf '%s\n' "$@" >>"$PGROOT/$SACFG"; }

# The record and picture of one position, as x7-position writes them (<key> =
# FNV-1a 64 of profile "\n" folder "\n" entry): used by sa_pos and by the
# stand-in x7-position below
sa_mkpos_py() {
	cat >"$PGROOT/run/mkpos.py" <<'EOF'
import struct, sys
d, folder, entry, saved, profile = sys.argv[1:6]
h = 0xcbf29ce484222325
for b in (profile + "\n" + folder + "\n" + entry).encode():
    h = ((h ^ b) * 0x100000001b3) & 0xffffffffffffffff
key = "%016x" % h
with open(d + "/" + key + ".pos", "w") as f:
    f.write("profile=%s\nfolder=%s\nentry=%s\nsaved=%s\n" %
            (profile, folder, entry, saved))
w, hgt = 320, 240
px = struct.pack("<H", 0x7BEF) * (w * hgt)
with open(d + "/" + key + ".x7th", "wb") as f:
    f.write(b"X7TH" + struct.pack("<HH", w, hgt) + px)
print(key)
EOF
}

# The frontend runs x7-position (docs/GAME-SWITCHER.md). Wherever a
# headless build may look for it - PATH, the fake root's /usr/libexec
# (path_of), or X7FE_FAKE_POSITION - a stand-in: it records what it was
# asked, and a save writes the record and the picture as the real one does
# (a game that resumed used its old position up, so the hold's save is what
# the switcher then shows).
sa_fake_position() {
	local f

	sa_mkpos_py
	for f in "$PGROOT/run/fakebin/x7-position" \
		 "$PGROOT/usr/libexec/x7-position"; do
		cat >"$f" <<-EOF
		#!/bin/sh
		printf '%s\n' "\$*" >>'$PGROOT/run/position.log'
		test "\$1" = save || exit 0
		shift
		profile=main
		while [ \$# -gt 2 ]; do
			case "\$1" in
			--profile) profile=\$2; shift 2 ;;
			--wait-ms) shift 2 ;;
			--banner) shift ;;
			*) break ;;
			esac
		done
		mkdir -p '$PGROOT/$SAPOS'
		key=\$(python3 -I '$PGROOT/run/mkpos.py' '$PGROOT/$SAPOS' "\$1" "\$2" \
			1772600000 "\$profile")
		rm -f '$PGROOT/$SAPOS'/"\$key.stale"   # a fresh save clears the mark
		if [ "\${3:-}" = --boot ]; then
			printf '%s\n' "\$key" >'$PGROOT/$SAPOS'/boot-resume
		fi
		exit 0
		EOF
		chmod +x "$f"
	done
}

# sa_pos <folder> <entry> <saved> [profile]: the record and its picture as
# x7-position writes them (<key> = FNV-1a 64 of profile "\n" folder "\n"
# entry; the profile is main unless given), and the key on stdout
sa_pos() {
	python3 -I "$PGROOT/run/mkpos.py" "$PGROOT/$SAPOS" "$1" "$2" "$3" "${4:-main}"
}

# sa_boot <key>: the boot marker x7-position save --boot leaves
sa_boot() { printf '%s\n' "$1" >"$PGROOT/$SAPOS/boot-resume"; }

sa_run() {	# sa_run <tag> <tokens> [ENV=VALUE...]
	local tag=$1 toks=$2

	shift 2
	run "$tag" "$PGROOT" "$toks" X7FE_NOW="$SANOW" \
	    PATH="$PGROOT/run/fakebin:$PATH" \
	    X7FE_FAKE_POSITION="$PGROOT/run/fakebin/x7-position" "$@"
}

# the stand-in emulator: secemu.py writes /run/x7-emu.info and holds the
# command FIFO, logging what the frontend sends it (SAVE/LOAD_STATE_SLOT)
SA_GAME="exec python3 -I $PGDIR/igaux/secemu.py $PGROOT /share/saves/snes/mario.state%d"
# the same, saying whether the power-resume mark was there as the game ran
SA_GAME_PR="sleep 0.5; cp '$PGROOT/run/x7-power-resume' '$PGROOT/run/power-resume.seen' 2>/dev/null; $SA_GAME"

echo "== A0: no positions, no switcher =="
sa_fresh
sa_run sa0 "$SA_FN_HOLD_HOME,w300,q"
ck "A0: FN held on Home opens nothing without a position" \
	sh -c "! grep -q 'x7fe: switcher' '$LOG/sa0.err'"
ck "A0: ...but says so (a hold that does nothing looks broken)" \
	grep -qF 'x7fe: toast No saved positions yet. Hold FN in a game to save one.' "$LOG/sa0.err"
sa_fresh
sa_cfg game_switcher=0
sa_run sa0off "$SA_FN_HOLD_HOME,w300,q"
ck "A0: with the Game Switcher off the hold says nothing" \
	sh -c "! grep -q 'x7fe: toast No saved positions' '$LOG/sa0off.err'"

echo "== A1: FN held on Home: the switcher, A goes back in =="
sa_fresh
SA_M=$(sa_pos snes mario.smc 1700000000)
SA_Z=$(sa_pos snes zelda.smc 1700000100)
# 4.5 s after A: the slide, the launch and the load command take ~2.4 s,
# and the stand-in game must still be alive to log the command (with 3 s
# the script's end killed it 16 ms after the command under load)
sa_run sa1 "$SA_FN_HOLD_HOME,w300,A,w4500,q" X7FE_FAKE_GAME="$SA_GAME"
ck "A1: the switcher opens on both positions" \
	grep -qF 'x7fe: switcher open n=2' "$LOG/sa1.err"
# newest first: zelda (saved 1700000100) is newer than mario (1700000000)
ck "A1: A picks the newest first" \
	grep -qF 'x7fe: switcher pick snes|zelda.smc' "$LOG/sa1.err"
ck "A1: the picked cartridge lifts from where it slid in (stage start logged)" \
	grep -q 'x7fe: stage cart start' "$LOG/sa1.err"
ck "A1: the game started and got its position (slot 99)" \
	sh -c "grep -q '^start' '$PGROOT/run/game.log' &&
	       grep -qF 'command: LOAD_STATE_SLOT 99' '$PGROOT/run/game.log'"

echo "== A1b: Right moves the focus, B closes =="
sa_fresh
SA_M=$(sa_pos snes mario.smc 1700000000)
SA_Z=$(sa_pos snes zelda.smc 1700000100)
sa_run sa1b "$SA_FN_HOLD_HOME,w300,R,w200,B,w300,q"
# zelda (the newest) is focused at the open; Right moves it to mario
ck "A1b: Right moves the focus to the next position" \
	sh -c "grep -qF 'x7fe: switcher focus $SA_Z' '$LOG/sa1b.err' &&
	       grep -qF 'x7fe: switcher focus $SA_M' '$LOG/sa1b.err'"
ck "A1b: B closes it: nothing picked, no game started" \
	sh -c "! grep -q 'x7fe: switcher pick' '$LOG/sa1b.err' &&
	       test ! -e '$PGROOT/run/game.log'"

echo "== A2: FN held 3 s in a game: saved, ended, the switcher =="
sa_fresh
SA_M=$(sa_pos snes mario.smc 1700000000)
# (the way back is the game's own return animation, then the switcher: wait
# for it)
sa_run sa2 "$SA_START,$SA_FN_HOLD,w6000,q" X7FE_FAKE_GAME="$SA_GAME"
ck "A2: x7-position saved the position" \
	grep -q '^save --profile main snes mario\.smc' "$PGROOT/run/position.log"
ck "A2: ... without marking it for the next start (no --boot)" \
	sh -c "! grep -q -- --boot '$PGROOT/run/position.log'"
ck "A2: the game was ended as Exit Game does (SIGTERM)" \
	grep -q 'SIGTERM #1' "$PGROOT/run/game.log"
ck "A2: the switcher opened on it" \
	grep -qF 'x7fe: switcher open n=1' "$LOG/sa2.err"
ck "A2: ...after the return animation (the CRT), not instead of it" \
	sh -c "n=\$(grep -n -m1 \": crt\$\" '$LOG/sa2.err' | cut -d: -f1);
	       s=\$(grep -n -m1 'switcher open' '$LOG/sa2.err' | cut -d: -f1);
	       g=\$(grep -n -m1 'game over' '$LOG/sa2.err' | cut -d: -f1);
	       test -n \"\$g\" && test -n \"\$s\" && test \"\$s\" -gt \"\$g\" &&
	       awk -v g=\$g -v s=\$s 'NR>g && NR<s && /: crt\$/ {f=1} END {exit !f}' '$LOG/sa2.err'"

echo "== A3: Exit Game saves no position and clears the old one =="
sa_fresh
SA_M=$(sa_pos snes mario.smc 1700000000)
sa_run sa3 "$SA_START,FN,w300,D,D,D,D,D,D,D,A,w1500,q" \
	X7FE_FAKE_GAME="$SA_GAME"
ck "A3: the record is gone" test ! -e "$PGROOT/$SAPOS/$SA_M.pos"
ck "A3: the picture is gone" test ! -e "$PGROOT/$SAPOS/$SA_M.x7th"
ck "A3: Exit Game cleared it (the frontend says so)" \
	grep -qx 'x7fe: position cleared snes mario.smc' "$LOG/sa3.err"
ck "A3: no position was saved" \
	sh -c "! grep -q '^save' '$PGROOT/run/position.log' 2>/dev/null"

echo "== A4: the power-resume mark while a game runs =="
sa_fresh	# (no position to load first: A11, A12 are that case)
sa_run sa4a "$SA_START,w300,!term,w1200,q" X7FE_FAKE_GAME="$SA_GAME_PR"
ck "A4: the mark names the game while it runs" \
	test "$(cat "$PGROOT/run/power-resume.seen" 2>/dev/null)" = \
	     "$(printf 'snes\nmario.smc\nmain')"
ck "A4: ... and is gone when the game ends" \
	test ! -e "$PGROOT/run/x7-power-resume"
sa_fresh
sa_cfg power_resume=0
sa_run sa4b "$SA_START,w300,!term,w1200,q" X7FE_FAKE_GAME="$SA_GAME_PR"
ck "A4: no mark with the setting off" \
	test ! -e "$PGROOT/run/power-resume.seen"

echo "== A5: a boot marker resumes at start-up, once =="
sa_fresh
SA_M=$(sa_pos snes mario.smc 1700000000)
sa_boot "$SA_M"
sa_run sa5 "w1500,!term,w1200,q" X7FE_FAKE_GAME="$SA_GAME"
ck "A5: the game was started at start-up" \
	grep -q '^start' "$PGROOT/run/game.log"
ck "A5: it went on from the position (slot 99)" \
	grep -qF 'command: LOAD_STATE_SLOT 99' "$PGROOT/run/game.log"
ck "A5: the marker is used up, the game started once" \
	sh -c "test ! -e '$PGROOT/$SAPOS/boot-resume' &&
	       test \$(grep -c '^start' '$PGROOT/run/game.log') -eq 1"

echo "== A6: with power_resume off the boot marker is not used =="
sa_fresh
SA_M=$(sa_pos snes mario.smc 1700000000)
sa_boot "$SA_M"
sa_cfg power_resume=0
sa_run sa6 "w800,q"
ck "A6: no game started" test ! -e "$PGROOT/run/game.log"
ck "A6: the marker is left alone" test -e "$PGROOT/$SAPOS/boot-resume"

echo "== A7: both settings off: none of it =="
sa_fresh
SA_M=$(sa_pos snes mario.smc 1700000000)
SA_Z=$(sa_pos snes zelda.smc 1700000100)
sa_boot "$SA_Z"		# the marker names another game than the one started
sa_cfg game_switcher=0 power_resume=0
sa_run sa7 "$SA_FN_HOLD_HOME,w300,$SA_START,$SA_FN_HOLD,w1500,q" \
	X7FE_FAKE_GAME="$SA_GAME_PR"
ck "A7: no switcher" \
	sh -c "! grep -q 'x7fe: switcher' '$LOG/sa7.err'"
ck "A7: no position saved" test ! -e "$PGROOT/run/position.log"
ck "A7: no power-resume mark" test ! -e "$PGROOT/run/power-resume.seen"
ck "A7: the boot marker stays" \
	sh -c "test \"\$(cat '$PGROOT/$SAPOS/boot-resume')\" = '$SA_Z' &&
	       test ! -e '$PGROOT/$SAPOS/$SA_Z.stale'"
ck "A7: the positions stay" \
	sh -c "test -e '$PGROOT/$SAPOS/$SA_M.pos' &&
	       test -e '$PGROOT/$SAPOS/$SA_Z.pos'"
ck "A7: the game started the normal way, with no slot loaded" \
	sh -c "grep -q '^start' '$PGROOT/run/game.log' &&
	       ! grep -q LOAD_STATE_SLOT '$PGROOT/run/game.log'"

# the started game's own place is not loaded, so it is older from then on:
# marked, and a marker naming it goes
sa_fresh
SA_M=$(sa_pos snes mario.smc 1700000000)
sa_boot "$SA_M"
sa_cfg game_switcher=0 power_resume=0
sa_run sa7b "$SA_START,q" X7FE_FAKE_GAME="$SA_GAME"
ck "A7: a marker naming the started game goes, and its record is marked older" \
	sh -c "grep -q '^start' '$PGROOT/run/game.log' &&
	       ! grep -q LOAD_STATE_SLOT '$PGROOT/run/game.log' &&
	       test ! -e '$PGROOT/$SAPOS/boot-resume' &&
	       test -s '$PGROOT/$SAPOS/$SA_M.pos' &&
	       test -e '$PGROOT/$SAPOS/$SA_M.stale'"

echo "== A8: a switcher pick kept its position; the FN hold still saves fresh =="
sa_fresh
SA_M=$(sa_pos snes mario.smc 1700000000)
: >"$PGROOT/$SAPOS/$SA_M.stale"		# as if the game had quit itself
# pick it in the switcher (slot 99 loads, the entry is kept), then hold FN
# for 3 s in the game: the normal X7 way out writes a fresh position
sa_run sa8 "$SA_FN_HOLD_HOME,w300,A,w4500,$SA_FN_HOLD,w6000,q" \
	X7FE_FAKE_GAME="$SA_GAME"
ck "A8: the switcher pick loaded slot 99" \
	grep -qF 'command: LOAD_STATE_SLOT 99' "$PGROOT/run/game.log"
ck "A8: the FN hold saved a fresh position" \
	grep -q '^save --profile main snes mario\.smc' "$PGROOT/run/position.log"
ck "A8: the game ended as Exit Game does (SIGTERM)" \
	grep -q 'SIGTERM #1' "$PGROOT/run/game.log"
ck "A8: the record and the picture are still there" \
	sh -c "test -s '$PGROOT/$SAPOS/$SA_M.pos' && test -s '$PGROOT/$SAPOS/$SA_M.x7th'"
ck "A8: the fresh save cleared the older mark" \
	test ! -e "$PGROOT/$SAPOS/$SA_M.stale"
ck "A8: the switcher opened on it again" \
	grep -qF 'x7fe: switcher open n=1' "$LOG/sa8.err"
sa_run sa8plain "$SA_START,w2000,q" X7FE_FAKE_GAME="$SA_GAME"
ck "A8: a plain start after the fresh save resumes it again" \
	grep -qF 'command: LOAD_STATE_SLOT 99' "$PGROOT/run/game.log"

echo "== A9: a boot resume ignores a stale position =="
sa_fresh
SA_M=$(sa_pos snes mario.smc 1700000000)
sa_boot "$SA_M"
: >"$PGROOT/$SAPOS/$SA_M.stale"
sa_run sa9 "w800,q"
ck "A9: a marked position is not started at boot" test ! -e "$PGROOT/run/game.log"
ck "A9: the boot marker was used up all the same" \
	test ! -e "$PGROOT/$SAPOS/boot-resume"
ck "A9: the entry is still on the card for the switcher" \
	test -s "$PGROOT/$SAPOS/$SA_M.pos"

echo "== A10: POWER during a switcher pick: the new --boot position resumes at boot =="
sa_fresh
SA_M=$(sa_pos snes mario.smc 1700000000)
# the fake emulator saves a fresh position with --boot as x7-hwmon does on
# POWER, then S90's SIGTERM ends the game. The frontend must not mark that
# fresh position older, or the next boot would skip its resume.
sa_run sa10 "$SA_FN_HOLD_HOME,w300,A,w4500,w1500,!term,w1500,q" \
	X7FE_FAKE_GAME="exec python3 -I $PGDIR/igaux/powersave.py $PGROOT /share/saves/snes/mario.state%d snes mario.smc"
ck "A10: the pick loaded slot 99 and POWER saved with --boot, then ended the game" \
	sh -c "grep -qF 'x7fe: switcher pick snes|mario.smc' '$LOG/sa10.err' &&
	       grep -qF 'command: LOAD_STATE_SLOT 99' '$PGROOT/run/game.log' &&
	       grep -qF 'power save (--boot) exit 0' '$PGROOT/run/game.log' &&
	       grep -q 'SIGTERM #1' '$PGROOT/run/game.log'"
ck "A10: the fresh position has no older mark" \
	test ! -e "$PGROOT/$SAPOS/$SA_M.stale"
ck "A10: the boot marker names it" \
	sh -c "test \"\$(cat '$PGROOT/$SAPOS/boot-resume')\" = '$SA_M'"
rm -f "$PGROOT/run/game.log"
sa_run sa10boot "w1500,w3000,q" X7FE_FAKE_GAME="$SA_GAME"
ck "A10: the next boot resumes the game from slot 99" \
	sh -c "grep -q '^start' '$PGROOT/run/game.log' &&
	       grep -qF 'command: LOAD_STATE_SLOT 99' '$PGROOT/run/game.log' &&
	       test ! -e '$PGROOT/$SAPOS/boot-resume'"

# the emulator that is not ready yet (igaux/lateemu.py)
SA_LATE="exec python3 -I $PGDIR/igaux/lateemu.py $PGROOT /share/saves/snes/mario.state%d"
SA_EXIT='D,D,D,D,D,D,D,A'	# in the FN menu: down to Exit Game
sa_late_fresh() {
	sa_fresh
	SA_M=$(sa_pos snes mario.smc 1700000000)
	cp "$PGROOT/$SAPOS/$SA_M.pos" "$PGROOT/run/pos.before"
}
# the place is as it was: the same record, not marked older
sa_kept() {
	cmp -s "$PGROOT/run/pos.before" "$PGROOT/$SAPOS/$SA_M.pos" &&
		test ! -e "$PGROOT/$SAPOS/$SA_M.stale"
}

echo "== A11: POWER before the place is loaded =="
sa_late_fresh
sa_boot "$SA_M"
sa_run sa11 "w3000,!term,w1500,q" \
	X7FE_FAKE_GAME="LE_POWER=1 LE_FIFO=never $SA_LATE"
ck "A11: no power-resume mark, so POWER saves nothing over the place" \
	sh -c "grep -qx 'power: no run file' '$PGROOT/run/game.log' &&
	       ! grep -q '^save' '$PGROOT/run/position.log' 2>/dev/null"
ck "A11: the place is as it was" sa_kept
ck "A11: the next start is pointed back at it" \
	sh -c "test \"\$(cat '$PGROOT/$SAPOS/boot-resume')\" = '$SA_M'"
rm -f "$PGROOT/run/game.log" "$PGROOT/run/x7-power-off"	# /run is new at boot
sa_run sa11boot "w1500,!term,w1500,q" X7FE_FAKE_GAME="$SA_GAME"
ck "A11: the next boot goes back into it (slot 99)" \
	grep -qF 'command: LOAD_STATE_SLOT 99' "$PGROOT/run/game.log"

echo "== A12: once the place is loaded, POWER saves as ever =="
sa_late_fresh
sa_run sa12 "$SA_START,w3500,!term,w1500,q" \
	X7FE_FAKE_GAME="LE_FIFO=1 LE_POWER=3 $SA_LATE"
ck "A12: the mark is published after the load, and POWER saves" \
	sh -c "grep -qx 'run file after the load: yes' '$PGROOT/run/game.log' &&
	       grep -qx 'power: saved, exit 0' '$PGROOT/run/game.log'"

echo "== A13: an FN hold before the load is refused; Exit Game keeps it =="
sa_late_fresh
sa_run sa13 "$SA_START,$SA_FN_HOLD,w500,$SA_EXIT,w1500,q" \
	X7FE_FAKE_GAME="LE_FIFO=never $SA_LATE"
ck "A13: nothing is saved" \
	sh -c "! grep -q '^save' '$PGROOT/run/position.log' 2>/dev/null"
ck "A13: the menu says why" \
	grep -qF "x7fe: ingame toast The game can't take commands yet." \
	"$LOG/sa13.err"
ck "A13: Exit Game ended the game" grep -q 'SIGTERM #1' "$PGROOT/run/game.log"
ck "A13: ... and kept the place that was never loaded" sa_kept

echo "== A14: an emulator that never describes itself can be left =="
sa_late_fresh
sa_run sa14 "$SA_START,FN,w300,$SA_EXIT,w1500,q" \
	X7FE_FAKE_GAME="LE_INFO=never $SA_LATE"
ck "A14: Exit Game ended it" grep -q 'SIGTERM #1' "$PGROOT/run/game.log"
ck "A14: the place is kept" sa_kept
rm -f "$PGROOT/run/game.log"
sa_run sa14next "$SA_START,w1000,q" X7FE_FAKE_GAME="$SA_GAME"
ck "A14: the next start goes on from it" \
	grep -qF 'command: LOAD_STATE_SLOT 99' "$PGROOT/run/game.log"

echo "== A15: the frontend is killed during a switcher pick =="
sa_late_fresh
# (run would count the kill as a failure: its own lines go to a log)
( sa_run sa15 "$SA_FN_HOLD_HOME,w300,A,w9000,q" \
	X7FE_FAKE_GAME="LE_KILL=1 $SA_LATE" ) >"$LOG/sa15.run" 2>&1
ck "A15: the pick was loaded, then the frontend was killed" \
	sh -c "grep -qx 'the frontend is killed' '$PGROOT/run/game.log' &&
	       grep -q 'exit 137' '$LOG/sa15.run'"
ck "A15: the pick is marked older on the card already" \
	test -e "$PGROOT/$SAPOS/$SA_M.stale"
rm -f "$PGROOT/run/game.log"
sa_run sa15next "$SA_START,w2000,q" X7FE_FAKE_GAME="$SA_GAME"
ck "A15: a plain start does not load it over newer saves" \
	sh -c "grep -q '^start' '$PGROOT/run/game.log' &&
	       ! grep -q LOAD_STATE_SLOT '$PGROOT/run/game.log'"

echo "== A16: an emulator that needs more than 30 s still gets its place =="
sa_late_fresh
sa_run sa16 "$SA_START,w31000,q" \
	X7FE_FAKE_GAME="LE_INFO=$LOG/sa16.err $SA_LATE"
ck "A16: the wait was said once, and the place loaded after it" \
	sh -c "test \$(grep -c 'no emulator info after' '$LOG/sa16.err') -eq 1 &&
	       grep -qF 'command: LOAD_STATE_SLOT 99' '$PGROOT/run/game.log'"

echo "== A17: described, but 30 s without taking the load =="
sa_late_fresh
sa_run sa17 "$SA_START,w31000,q" X7FE_FAKE_GAME="LE_FIFO=never $SA_LATE"
ck "A17: the game runs from its start, so the place is marked older" \
	sh -c "grep -q 'the position was not loaded' '$LOG/sa17.err' &&
	       test -e '$PGROOT/$SAPOS/$SA_M.stale' &&
	       test -s '$PGROOT/$SAPOS/$SA_M.pos'"

sa_marked() {	# the record is there, marked older
	test -s "$PGROOT/$SAPOS/$SA_M.pos" &&
		test -e "$PGROOT/$SAPOS/$SA_M.stale"
}

echo "== A18: ready only after POWER, before the game is ended =="
sa_late_fresh
sa_run sa18 "$SA_START,w4000,q" \
	X7FE_FAKE_GAME="LE_POWER=1 LE_INFO=power LE_DIE=2 $SA_LATE"
ck "A18: no load goes to a console that is switching off" \
	sh -c "grep -qx 'power: no run file' '$PGROOT/run/game.log' &&
	       ! grep -q LOAD_STATE_SLOT '$PGROOT/run/game.log'"
ck "A18: the place is as it was" sa_kept
ck "A18: the next start is pointed back at it" \
	sh -c "test \"\$(cat '$PGROOT/$SAPOS/boot-resume')\" = '$SA_M'"

echo "== A19: ready only after Exit Game, while it is still quitting =="
sa_late_fresh
sa_run sa19 "$SA_START,FN,w300,$SA_EXIT,w3000,q" \
	X7FE_FAKE_GAME="LE_INFO=term LE_LINGER=1 $SA_LATE"
ck "A19: no load goes to a game that was asked to quit" \
	sh -c "grep -q 'SIGTERM #1' '$PGROOT/run/game.log' &&
	       ! grep -q LOAD_STATE_SLOT '$PGROOT/run/game.log'"
ck "A19: the place is as it was" sa_kept

echo "== A20: a plain start's place is used once, and stays for the switcher =="
sa_late_fresh
sa_run sa20 "$SA_START,w2000,q" X7FE_FAKE_GAME="$SA_LATE"
ck "A20: loaded: the record is kept (POWER at any moment loses nothing)" \
	sa_marked
rm -f "$PGROOT/run/game.log"
sa_run sa20next "$SA_START,w2000,q" X7FE_FAKE_GAME="$SA_GAME"
ck "A20: the next plain start does not load it again" \
	sh -c "grep -q '^start' '$PGROOT/run/game.log' &&
	       ! grep -q LOAD_STATE_SLOT '$PGROOT/run/game.log'"
sa_boot "$SA_M"
rm -f "$PGROOT/run/game.log"
sa_run sa20boot "w1500,q" X7FE_FAKE_GAME="$SA_GAME"
ck "A20: nor does a boot resume" test ! -e "$PGROOT/run/game.log"
sa_run sa20sw "$SA_FN_HOLD_HOME,w300,A,w4500,q" X7FE_FAKE_GAME="$SA_GAME"
ck "A20: the switcher still offers it, and a pick loads it" \
	grep -qF 'command: LOAD_STATE_SLOT 99' "$PGROOT/run/game.log"

echo "== A21: the record's inode number changes before the load =="
sa_late_fresh
sa_run sa21 "$SA_FN_HOLD_HOME,w300,A,w5000,q" \
	X7FE_FAKE_GAME="LE_RENUMBER=1 $SA_LATE"
ck "A21: the pick is marked older all the same" \
	sh -c "grep -qx 'renumbered' '$PGROOT/run/game.log' &&
	       test -e '$PGROOT/$SAPOS/$SA_M.stale'"

echo "== A22: a pick that ends before its load, no POWER mark =="
sa_late_fresh
sa_run sa22 "$SA_FN_HOLD_HOME,w300,A,w6000,q" \
	X7FE_FAKE_GAME="LE_FIFO=never LE_DIE=1 $SA_LATE"
ck "A22: it ended unasked, before any load" \
	sh -c "grep -qx 'out, unasked' '$PGROOT/run/game.log' &&
	       ! grep -q LOAD_STATE_SLOT '$PGROOT/run/game.log'"
ck "A22: the place is as it was, not marked older" sa_kept

echo "== A23: Exit Game, then POWER while it is still quitting =="
sa_late_fresh
sa_run sa23 "$SA_START,FN,w300,$SA_EXIT,w3000,q" \
	X7FE_FAKE_GAME="LE_FIFO=never LE_POWER=term LE_LINGER=1 $SA_LATE"
ck "A23: POWER came after Exit Game" \
	sh -c "grep -q 'SIGTERM #1' '$PGROOT/run/game.log' &&
	       grep -qx 'power: no run file' '$PGROOT/run/game.log'"
ck "A23: the game that was left is not resumed at the next start" \
	test ! -e "$PGROOT/$SAPOS/boot-resume"
ck "A23: the place is kept" sa_kept

echo "== A24: Exit Game after the load was given up: the place is not lost =="
SA_UP="w31000,FN,w300,$SA_EXIT,w1500,q"	# past the 30 s, then Exit Game
sa_given_up() {	# <tag>: given up, never loaded, and left with Exit Game
	grep -q 'the position was not loaded' "$LOG/$1.err" &&
		! grep -q LOAD_STATE_SLOT "$PGROOT/run/game.log" &&
		grep -q 'SIGTERM #1' "$PGROOT/run/game.log"
}
sa_late_fresh
sa_run sa24 "$SA_START,$SA_UP" X7FE_FAKE_GAME="LE_FIFO=never $SA_LATE"
ck "A24: started with A: given up, then Exit Game" sa_given_up sa24
ck "A24: the place is still there, marked older" sa_marked
rm -f "$PGROOT/run/game.log"
sa_run sa24sw "$SA_FN_HOLD_HOME,w300,A,w4500,q" X7FE_FAKE_GAME="$SA_GAME"
ck "A24: the switcher offers it, and a pick loads it" \
	grep -qF 'command: LOAD_STATE_SLOT 99' "$PGROOT/run/game.log"
sa_late_fresh
sa_boot "$SA_M"
sa_run sa24boot "w3000,$SA_UP" X7FE_FAKE_GAME="LE_FIFO=never $SA_LATE"
ck "A24: started by the boot resume: given up, then Exit Game" \
	sa_given_up sa24boot
ck "A24: the place is still there, marked older" sa_marked

echo "== A25: ... but one that POWER replaced since goes, as ever =="
sa_late_fresh
sa_run sa25 "$SA_START,w3000,$SA_UP" \
	X7FE_FAKE_GAME="LE_FIFO=never LE_POWER=$LOG/sa25.err $SA_LATE"
ck "A25: given up, POWER saved a new place, then Exit Game" \
	sh -c "grep -qx 'power: saved, exit 0' '$PGROOT/run/game.log' &&
	       grep -q 'SIGTERM #1' '$PGROOT/run/game.log'"
ck "A25: Exit Game removes it" \
	sh -c "grep -qx 'x7fe: position cleared snes mario.smc' '$LOG/sa25.err' &&
	       test ! -e '$PGROOT/$SAPOS/$SA_M.pos'"

if [ -n "${SA_ALONE:-}" ]; then
	echo "== switcher_accept: $([ "$fail" -eq 0 ] && echo PASS || echo FAIL) =="
	exit "$fail"
fi

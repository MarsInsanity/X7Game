#!/bin/bash
# feat_launch - the Game Switcher and power resume parts of launch.c and
# ingame.c (docs/GAME-SWITCHER.md), by trace and by file, no pixels:
#   - FN held alone 3 s in a game: x7-position saves the position (with the
#     profile: main, or child in child mode), the game ends, the Game
#     Switcher is asked for on the way back - and not when the time ran out
#   - a tap of FN still opens the menu; FN + a button is no hold
#   - game_switcher off: nothing;  a failed save: the game goes on
#   - /run/x7-power-resume (folder, entry, profile) written at the start,
#     gone while the FN menu is up, back after it, removed at the end and at
#     the next start (power_resume off: never written)
#   - a position launch sends LOAD_STATE_SLOT 99 once the emulator is up
#   - the boot resume goes through the real positions.c and a real
#     boot-resume file: it waits behind the start-up PIN, refuses a game
#     child mode hides, refuses when the play-time limit is used up, and
#     resumes only when power_resume is on
#   - Exit Game clears the game's position
# The FN hold is played by launch.c's own script tokens (!fnhold, !fnother,
# !fnrelease: the in-game watch loop has no held-FN token); x7-position is a
# fake script that records its arguments (X7FE_FAKE_POSITION).
# Sourced by pages.sh after fix4_appspage.sh, or run alone.
if [ -z "${PGDIR:-}" ] || ! type run >/dev/null 2>&1; then
	PGDIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
	. "$PGDIR/common.sh"
	mkdir -p "$OUT" "$LOG"
	build_asan
fi
FLNOW='2026-03-04 10:11:12'
# the build whose two security files are in the test's own folder, as g3core's
FLSEC=$FE/flsec
FLSECBIN=$FE/x7-frontend-flsec
mkdir -p "$FLSEC"
build_fe "$FLSECBIN" "-DSEC_FILE=\"$FLSEC/security\"" \
	"-DSEC_USAGE_FILE=\"$FLSEC/playtime\"" \
	"-DSEC_BOOT_STATE=\"$FLSEC/boot.state\"" || fail=1
FLPINSALT=00112233445566778899aabbccddeeff
FLPINHASH=$(python3 -I -c 'import hashlib, sys
print(hashlib.pbkdf2_hmac("sha256", b"0000", bytes.fromhex(sys.argv[1]), 1).hex())' "$FLPINSALT")
FLPIN="U,A,U,A,U,A,U,A,w300"
# fl_sec <lines...>: a PIN set, then these lines; no lines, no PIN: nothing
fl_sec() {
	rm -f "$FLSEC/security" "$FLSEC/playtime" "$FLSEC/boot.state"
	printf 'version=1\npin_len=4\npin_iters=1\npin_salt=%s\npin_hash=%s\n' \
		"$FLPINSALT" "$FLPINHASH" >"$FLSEC/security"
	printf '%s\n' "$@" >>"$FLSEC/security"
}
fl_nosec() { rm -f "$FLSEC/security" "$FLSEC/playtime" "$FLSEC/boot.state"; }
FLBASE=$FE/featlaunch-base
if [ ! -d "$FLBASE" ]; then
	mktree "$FLBASE"
	chmod -R u+w "$FLBASE"
fi
# snes alone (mario.smc is its first game), a screen for the in-game menu,
# and the fake x7-position: its arguments into run/position.args
fl_fresh() {
	rm -rf "$PGROOT" "$PGSHARE"
	cp -a "$FLBASE" "$PGROOT"
	mv "$PGROOT/share" "$PGSHARE" && ln -s "$PGSHARE" "$PGROOT/share"
	rm -rf "$PGROOT/share/roms/psx" "$PGROOT/share/roms/fbneo"
	mkdir -p "$PGROOT/dev"
	truncate -s $((640 * 960 * 2)) "$PGROOT/dev/fb0"
	cat >"$PGROOT/run/fake-position.sh" <<EOF
#!/bin/sh
exec python3 -I "$PGDIR/igaux/fakeposition.py" "$PGSHARE" "\$@"
EOF
	chmod +x "$PGROOT/run/fake-position.sh"
	rm -f "$PGROOT/run/position.args" "$PGROOT/run/x7-power-resume"
	fl_nosec
}
# fl_pos <profile> <folder> <entry> <saved> [boot]: a position as
# x7-position writes it (key = FNV-1a 64 of profile, folder, entry, each
# with a newline between), and with "boot" the boot-resume marker; the key
# on stdout
fl_pos() {
	local d=$PGSHARE/system/positions

	mkdir -p "$d"
	python3 -I - "$d" "$@" <<'EOF'
import struct, sys
d, profile, folder, entry, saved = sys.argv[1:6]
boot = len(sys.argv) > 6
h = 0xcbf29ce484222325
for b in (profile + "\n" + folder + "\n" + entry).encode():
    h = ((h ^ b) * 0x100000001b3) & 0xffffffffffffffff
key = "%016x" % h
with open(d + "/" + key + ".pos", "w") as f:
    f.write("profile=%s\nfolder=%s\nentry=%s\nsaved=%s\n" %
            (profile, folder, entry, saved))
with open(d + "/" + key + ".x7th", "wb") as f:
    f.write(b"X7TH" + struct.pack("<HH", 16, 16) + struct.pack("<H", 0x7BEF) * 256)
if boot:
    with open(d + "/boot-resume", "w") as f:
        f.write(key + "\n")
print(key)
EOF
}
fl_cfg() { printf '%s\n' "$@" >>"$PGROOT/share/system/x7-settings.cfg"; }
# an emulator that is ready: it takes commands (the FIFO, held open) and has
# described itself - until then a saved place cannot be saved over
FLREADY="rm -f '$PGROOT/run/x7-emu.cmd'; mkfifo '$PGROOT/run/x7-emu.cmd'; exec 3<>'$PGROOT/run/x7-emu.cmd'; echo emu=retroarch >'$PGROOT/run/x7-emu.info'"
# the stand-in game: records /run/x7-power-resume as the launch left it,
# then runs until it is asked to leave (or the test ends)
fl_game() {
	FLGAME="cat '$PGROOT/run/x7-power-resume' >'$LOG/$1-pr' 2>/dev/null || echo none >'$LOG/$1-pr'; $FLREADY; exec sleep 60"
}
# where a game starts with a position, the plain start loads it and uses it
# up: the hold's save then writes the record again (at its old time)
FLREC='X7FE_POSITION_RECORD=1 X7FE_POSITION_SAVED=1000'
# from boot: the first system, its first game, the launch
FLLAUNCH='w300,A,w800,A,w2500'
fl_run() { # <tag> <tokens> [ENV=VALUE...]
	local tag=$1 toks=$2 BIN=${FLBIN:-$BIN}

	shift 2
	run "$tag" "$PGROOT" "$toks" X7FE_NOW="$FLNOW" \
	    X7FE_FAKE_GAME="$FLGAME" \
	    X7FE_FAKE_POSITION="$PGROOT/run/fake-position.sh" "$@"
}
fl_ck() { # <msg> <command...>
	local m=$1

	shift
	if "$@"; then echo "ok: $m"; else echo "FAIL: $m"; fail=1; fi
}

echo "== FEAT-LAUNCH: the FN hold, power resume and the position launch =="

# fl_order <file> <pattern>...: the patterns' first lines, in this order
fl_order() {
	local f=$1 prev=0 n p

	shift
	for p in "$@"; do
		n=$(awk -v re="$p" -v after="$prev" 'NR > after && $0 ~ re { print NR; exit }' "$f")
		[ -n "$n" ] || return 1
		prev=$n
	done
}

# ---- FN held alone 3 s: the position saved, the game ended, the switcher
fl_fresh; fl_game hold1
fl_run flHold "$FLLAUNCH,!fnhold,w3200,!fnrelease,w6000,q"
fl_ck "the FN hold saves the position (save --profile main snes mario.smc)" \
	grep -qx 'save --profile main snes mario.smc' "$PGROOT/run/position.args"
fl_ck "the FN hold ends the game (status 0: Exit Game's way, not a crash)" \
	grep -q 'game over, status 0' "$LOG/flHold.err"
fl_ck "and the Game Switcher is asked for on the way back" \
	grep -q 'x7fe: switcher requested' "$LOG/flHold.err"
fl_ck "the launch wrote /run/x7-power-resume (folder, entry, profile main)" \
	sh -c "printf 'snes\nmario.smc\nmain\n' | cmp -s - '$LOG/hold1-pr'"
fl_ck "the game's end removed /run/x7-power-resume" \
	test ! -e "$PGROOT/run/x7-power-resume"
# the switcher log (/share/system/logs/switcher.log): the frontend's stderr is
# on tty1, under the picture, so every step of the hold is written there
# the way back is a game's own: the return stage, the CRT and its sounds
# play first, and only then the Game Switcher is asked for
fl_ck "the hold's return: game over, the CRT, the return sounds, THEN the switcher" \
	fl_order "$LOG/flHold.err" 'game over' 'state 4 -> 5' ': crt$' \
	    'sfx click-latch' 'switcher requested'
fl_ck "...and the switcher was not opened before the return stage began" \
	sh -c "! sed -n '1,/state 4 -> 5/p' '$LOG/flHold.err' | grep -q 'switcher requested'"
SWL=$PGSHARE/system/logs/switcher.log
fl_ck "the log says the game started and what was watched" \
	grep -q 'frontend: game started: snes / mario.smc (.*profile main' "$SWL"
fl_ck "the log: FN went down" grep -q 'frontend: FN down\.' "$SWL"
fl_ck "the log: the hold was complete, for which game and setting" \
	grep -q 'frontend: FN held alone for 3000 ms: the hold is complete (game snes / mario.smc, app=0, Game Switcher setting on)' "$SWL"
fl_ck "the log: x7-position, its profile, exit status and time" \
	grep -Eq 'frontend: x7-position save snes mario.smc \(profile main\): exit 0 after [0-9]+ ms' "$SWL"
fl_ck "the log: the game was asked to quit, then the switcher (no positions here: it did not open)" \
	sh -c "grep -q 'the game is asked to quit' '$SWL' && grep -q 'frontend: switcher did NOT open' '$SWL'"

# ---- the switcher opens on the game the hold left, though it is not the
# newest (a clock set back, or another game saved later): mario's record is
# the older one, zelda's the newer
fl_fresh; fl_game holdf
FL_MARIO=$(fl_pos main snes mario.smc 1000)
FL_ZELDA=$(fl_pos main snes zelda.smc 2000)
fl_run flHoldFocus "$FLLAUNCH,!fnhold,w3200,!fnrelease,w6000,q" $FLREC
fl_ck "the switcher opens with both positions" \
	grep -q 'x7fe: switcher open n=2' "$LOG/flHoldFocus.err"
fl_ck "the log: the switcher opened (the game it was asked to focus)" \
	grep -q 'frontend: switcher is open' "$PGSHARE/system/logs/switcher.log"
fl_ck "and its focus is the game the hold left (mario, not the newer zelda)" \
	grep -qx "x7fe: switcher focus $FL_MARIO" "$LOG/flHoldFocus.err"
fl_ck "...and not zelda, the newest" \
	sh -c "! grep -qx 'x7fe: switcher focus $FL_ZELDA' '$LOG/flHoldFocus.err'"

# ...and when so many newer ones are there that it is past the last place the
# setting gives: it has that place
fl_fresh; fl_game holdl
FL_MARIO=$(fl_pos main snes mario.smc 1000)
for i in 1 2 3 4 5 6; do
	fl_pos main snes "later$i.smc" "200$i" >/dev/null
done
fl_cfg gs_games=5
fl_run flHoldLast "$FLLAUNCH,!fnhold,w3200,!fnrelease,w6000,q" $FLREC
fl_ck "5 at most and 6 newer ones: the game just left is the fifth, has the focus and its cartridge" \
	sh -c "grep -qx 'x7fe: switcher open n=5' '$LOG/flHoldLast.err' &&
	       grep 'x7fe: switcher pic ' '$LOG/flHoldLast.err' | tail -1 | grep -qF '$FL_MARIO' &&
	       grep 'x7fe: switcher focus ' '$LOG/flHoldLast.err' | tail -1 | grep -qF '$FL_MARIO' &&
	       grep -qx 'x7fe: switcher cart $FL_MARIO in' '$LOG/flHoldLast.err'"
# ...nor do 100 newer ones, more than the list ever holds, take it away
fl_game holdl
for i in $(seq 100 199); do
	fl_pos main snes "later$i.smc" "3$i" >/dev/null
done
fl_run flHoldLast2 "$FLLAUNCH,!fnhold,w3200,!fnrelease,w6000,q" $FLREC
fl_ck "...and with 106 newer ones it is, too" \
	sh -c "grep -qx 'x7fe: switcher open n=5' '$LOG/flHoldLast2.err' &&
	       grep 'x7fe: switcher pic ' '$LOG/flHoldLast2.err' | tail -1 | grep -qF '$FL_MARIO' &&
	       grep 'x7fe: switcher focus ' '$LOG/flHoldLast2.err' | tail -1 | grep -qF '$FL_MARIO' &&
	       grep -qx 'x7fe: switcher cart $FL_MARIO in' '$LOG/flHoldLast2.err'"

# ---- the way back arrives in one transition with the return stage: the
# stage ends where the Game page would start coming back, and the switcher
# takes over there - its frames rise from below while the cartridge drops
# from above the screen behind the focused picture, put away in it - with no
# Game page between
fl_fresh; fl_game arrive
FL_MARIO=$(fl_pos main snes mario.smc 1000)
fl_pos main snes zelda.smc 2000 >/dev/null
fl_run flArrive "$FLLAUNCH,!fnhold,w3200,!fnrelease,w6000,q" $FLREC X7FE_SWITCHER_TRACE=1
fl_ck "arrival: the return stage ends where the Game page would come back (not R_CAR later)" \
	python3 -I - "$LOG/flArrive.err" <<'EOF'
import re, sys
m = re.search(r'x7fe: return ends t=([\d.]+) car=([\d.]+)', open(sys.argv[1]).read())
assert m, 'no return end'
t, car = float(m.group(1)), float(m.group(2))
assert car <= t < car + 0.2, (t, car)
EOF
fl_ck "arrival: the stage ends, then the switcher opens and arrives, its cartridge going in" \
	fl_order "$LOG/flArrive.err" 'return ends' 'switcher requested' \
	    'switcher open n=2' 'switcher arrive$' "switcher cart $FL_MARIO in" \
	    'switcher arrive done'
fl_ck "...straight from the stage (Return -> Home: no Game page between)" \
	sh -c "grep -q 'state 5 -> 0' '$LOG/flArrive.err' &&
	       ! grep -q 'state 5 -> 2' '$LOG/flArrive.err'"
fl_ck "arrival: the frames rise from below into place, the cartridge drops from above behind its picture" \
	python3 -I - "$LOG/flArrive.err" <<'EOF'
import re, sys
lines = open(sys.argv[1]).read().splitlines()
a = next(i for i, l in enumerate(lines) if l.endswith('switcher arrive'))
d = next(i for i, l in enumerate(lines) if 'switcher arrive done' in l)
seg = lines[a:d + 1]
tops = [int(m.group(1)) for l in seg
        for m in [re.search(r'switcher lo rows .* focustop=(-?\d+)', l)] if m]
assert len(tops) >= 5, tops
assert tops[0] >= 200 and tops[-1] <= 120, tops                  # from below
assert all(b <= a + 8 for a, b in zip(tops, tops[1:])), tops      # the bob: a few px
c = [tuple(float(v) for v in m.groups()) for l in seg for m in [re.search(
    r'switcher cart at x=([\d.-]+) y=([\d.-]+) s=([\d.]+) h=(-?\d+) '
    r'opening x=([\d.-]+) y=([\d.-]+) h=([\d.]+)', l)] if m]
assert len(c) >= 4, c
assert c[0][1] < 0, ('it does not start above the screen', c[0])
assert all(b[1] >= a[1] - 1e-3 for a, b in zip(c, c[1:])), 'it does not keep falling'
assert all(b[2] <= a[2] + 1e-4 for a, b in zip(c, c[1:])), 'it does not keep shrinking'
x, y, s, h, ox, oy, oh = c[-1]
# where the opening comes to rest, no taller than it: hidden behind it
assert h <= 0.9 * oh and abs(x - ox) <= 12 and abs(y - oy) <= 12, ('not in its picture', c[-1])
# and it is gone at the end: no cartridge after the arrival
assert not any('switcher cart at' in l for l in lines[d + 1:]), 'drawn after it arrived'
EOF
fl_ck "arrival: the switcher's own open sound, and the focus on the game left" \
	sh -c "sed -n '/switcher requested/,\$p' '$LOG/flArrive.err' | grep -q 'sfx open-' &&
	       grep -qx 'x7fe: switcher focus $FL_MARIO' '$LOG/flArrive.err'"
# Reduce motion: Mild in about half the frames, Max none (the switcher at once)
fl_fresh; fl_game arrivem
fl_pos main snes mario.smc 1000 >/dev/null
fl_cfg reduce_motion=1
fl_run flArriveMild "$FLLAUNCH,!fnhold,w3200,!fnrelease,w6000,q" $FLREC X7FE_SWITCHER_TRACE=1
fl_fresh; fl_game arrivex
fl_pos main snes mario.smc 1000 >/dev/null
fl_cfg reduce_motion=2
fl_run flArriveMax "$FLLAUNCH,!fnhold,w3200,!fnrelease,w6000,q" $FLREC X7FE_SWITCHER_TRACE=1
fl_ck "arrival with Reduce motion: Mild shorter, Max none (the switcher is open, still)" \
	sh -c "m=\$(sed -n '/switcher arrive\$/,/switcher arrive done/p' '$LOG/flArriveMild.err' | grep -c 'switcher lo rows')
	       o=\$(sed -n '/switcher arrive\$/,/switcher arrive done/p' '$LOG/flArrive.err' | grep -c 'switcher lo rows')
	       [ \"\$m\" -ge 2 ] && [ \$((m * 10)) -le \$((o * 7)) ] &&
	       grep -q 'x7fe: switcher open n=1' '$LOG/flArriveMax.err' &&
	       ! grep -q 'switcher arrive' '$LOG/flArriveMax.err' &&
	       ! grep -q 'switcher cart' '$LOG/flArriveMax.err'"
# the game left has no picture that loads (mario's is cut short): the
# switcher opens on the others, and the arrival brings no cartridge (the
# stage's was mario's, the picture in front is not)
fl_fresh; fl_game arrivenp
FL_MARIO=$(fl_pos main snes mario.smc 2000)
fl_pos main snes zelda.smc 1000 >/dev/null
truncate -s 20 "$PGSHARE/system/positions/$FL_MARIO.x7th"
fl_run flArriveNoPic "$FLLAUNCH,!fnhold,w3200,!fnrelease,w6000,q" X7FE_POSITION_RECORD=cut X7FE_SWITCHER_TRACE=1
fl_ck "arrival without the game's picture: the others, no cartridge, the arrival still ends" \
	sh -c "grep -q 'x7fe: switcher open n=1' '$LOG/flArriveNoPic.err' &&
	       grep -q 'x7fe: switcher arrive done' '$LOG/flArriveNoPic.err' &&
	       ! grep -q 'x7fe: switcher cart' '$LOG/flArriveNoPic.err'"
# a plain return (Exit Game) still brings the Game page back, R_CAR long
fl_fresh; fl_game plain
fl_run flPlainBack "$FLLAUNCH,FN,w500,D,D,D,D,D,D,D,A,w5000,q"
fl_ck "a plain return still ends with the Game page back (R_CAR after car=)" \
	python3 -I - "$LOG/flPlainBack.err" <<'EOF'
import re, sys
t = open(sys.argv[1]).read()
m = re.search(r'x7fe: return ends t=([\d.]+) car=([\d.]+)', t)
assert m, 'no return end'
assert float(m.group(1)) >= float(m.group(2)) + 0.38, m.groups()
assert 'switcher requested' not in t and 'state 5 -> 2' in t
EOF

# ---- an error the game ended with is said on the way back to the switcher
# (the Game page that shows it after a normal return is not up)
fl_fresh
FLGAME="$FLREADY; trap 'exit 3' TERM; sleep 100 & wait"
fl_pos main snes mario.smc 1000 >/dev/null
fl_run flHoldMsg "$FLLAUNCH,!fnhold,w3200,!fnrelease,w6000,q" $FLREC
fl_ck "the switcher opened" grep -q 'x7fe: switcher open n=1' "$LOG/flHoldMsg.err"
fl_ck "the game's error is a toast on the way back" \
	grep -qx 'x7fe: toast The emulator stopped with error 3. Log: /share/system/logs/last-game.log' "$LOG/flHoldMsg.err"
fl_game dflt2

# ---- the log is bounded, and a card that cannot take it costs nothing
fl_fresh; fl_game logb
mkdir -p "$PGSHARE/system/logs"
python3 -I -c '
for i in range(60):
    print("old line %d " % i + "x" * 2000)' >"$PGSHARE/system/logs/switcher.log"
fl_run flLogBig "$FLLAUNCH,!fnhold,w3200,!fnrelease,w6000,q"
fl_ck "a log of 120 KiB is cut to at most 48 KiB, the new lines last" \
	sh -c "test \$(wc -c <'$PGSHARE/system/logs/switcher.log') -le 49152 &&
	       tail -n1 '$PGSHARE/system/logs/switcher.log' | grep -q 'frontend:' &&
	       head -n1 '$PGSHARE/system/logs/switcher.log' | grep -q '^old line'"
fl_ck "...and the hold itself worked" grep -q 'x7fe: switcher requested' "$LOG/flLogBig.err"
fl_fresh; fl_game logro
rm -rf "$PGSHARE/system/logs"
echo "a file where the folder should be" >"$PGSHARE/system/logs"
fl_run flLogRo "$FLLAUNCH,!fnhold,w3200,!fnrelease,w6000,q"
fl_ck "a card that cannot take the log: the hold works all the same" \
	sh -c "grep -q 'x7fe: switcher requested' '$LOG/flLogRo.err' &&
	       grep -qx 'save --profile main snes mario.smc' '$PGROOT/run/position.args'"

# ---- a tap of FN is still the menu, and saves nothing
fl_fresh; fl_game tap
fl_run flTap "$FLLAUNCH,FN,w500,B,w500,q"
fl_ck "a tap of FN opens the in-game menu" \
	grep -q 'x7fe: ingame menu rows=' "$LOG/flTap.err"
fl_ck "a tap of FN saves no position" \
	test ! -e "$PGROOT/run/position.args"

# ---- a tap whose let-go is read 5 s late (a game that takes all the time)
fl_fresh; fl_game late
fl_run flLate "$FLLAUNCH,!fnhold,w100,!fnlate,w500,q"
fl_ck "a let-go read late is no hold: no save, no switcher" \
	sh -c "test ! -e '$PGROOT/run/position.args' &&
	       ! grep -q 'switcher requested' '$LOG/flLate.err'"
fl_ck "the log: FN was up again, no hold" \
	grep -q 'FN up after 5[0-9]* ms (no hold)' "$PGSHARE/system/logs/switcher.log"

# ---- FN + another button: no hold
fl_fresh; fl_game fnx
fl_run flFnX "$FLLAUNCH,!fnhold,w500,!fnother,w3200,!fnrelease,w300,q"
fl_ck "FN + a button is no hold: no save" \
	test ! -e "$PGROOT/run/position.args"
fl_ck "the log says why: FN with another key" \
	grep -q 'frontend: FN with another key: this is no hold' "$PGSHARE/system/logs/switcher.log"
fl_ck "FN + a button opens no switcher" \
	sh -c "! grep -q 'switcher requested' '$LOG/flFnX.err'"

# ---- game_switcher off: nothing
fl_fresh; fl_game off
fl_cfg game_switcher=0
fl_run flOff "$FLLAUNCH,!fnhold,w3200,!fnrelease,w300,q"
fl_ck "game_switcher off: no save" \
	test ! -e "$PGROOT/run/position.args"
fl_ck "game_switcher off: no switcher" \
	sh -c "! grep -q 'switcher requested' '$LOG/flOff.err'"

# ---- a save that fails: the game goes on
fl_fresh
# the game notes, as long as it runs, whether the run file is there
fl_bad_game() { # <tag>
	rm -f "$LOG/$1-pr"
	FLGAME="while :; do if [ -e '$PGROOT/run/x7-power-resume' ]; then echo 1; else echo 0; fi >>'$LOG/$1-pr'; sleep 0.1; done"
}
# our own toast is not drawn over a running game: the FN menu says it
fl_bad_said() { # <tag>
	fl_order "$LOG/$1.err" 'x7fe: ingame menu rows=' \
		'x7fe: ingame toast Could not save the position: the game goes on'
}
# the run file: there, gone while the menu is up, there after Continue
fl_bad_back() { # <tag>
	test "$(uniq "$LOG/$1-pr" | tr -d '\n' | sed 's/^0*//')" = 101
}
fl_bad_game killed
# x7-position killed (run_tool's -1)
fl_run flKilled "$FLLAUNCH,!fnhold,w3200,!fnrelease,w1200,B,w1200,q" X7FE_POSITION_RC=-9
fl_ck "a killed x7-position: exit -1 in the log" \
	grep -Eq 'x7-position save snes mario.smc \(profile main\): exit -1' "$PGSHARE/system/logs/switcher.log"
fl_ck "...the FN menu opens and says why" fl_bad_said flKilled
fl_ck "...and Continue there goes back to the game, its run file back" \
	fl_bad_back killed
# the message fades in over 150 ms: a frame that is slow just then (100 ms, or
# longer than all of it) leaves it neither pale nor out
for t in 0 100 200; do
	fl_fresh
	fl_bad_game late$t
	fl_run flLate$t "$FLLAUNCH,!fnhold,w3200,!fnrelease,w1200,sFL-say$t,w4000,sFL-said$t,B,w1200,q" \
		X7FE_POSITION_RC=-9 X7FE_INGAME_LATE=$t
done
fl_ck "...and is there whole, for its 4 seconds" \
	sh -c "cmp -s '$OUT/FL-said0.ppm' '$OUT/FL-said200.ppm' &&
	       test -s '$OUT/FL-say0.ppm' && ! cmp -s '$OUT/FL-say0.ppm' '$OUT/FL-said0.ppm'"
fl_ck "...also when its first frame is a slow one" \
	sh -c "cmp '$OUT/FL-say0.ppm' '$OUT/FL-say100.ppm' && cmp '$OUT/FL-say0.ppm' '$OUT/FL-say200.ppm'"
fl_fresh; fl_bad_game bad
fl_run flBad "$FLLAUNCH,!fnhold,w3200,!fnrelease,w1200,B,w1200,q" X7FE_POSITION_RC=1
fl_ck "a failed save opens the FN menu, which says why" fl_bad_said flBad
fl_ck "...and Continue there goes back to the game, its run file back" \
	fl_bad_back bad
fl_ck "a failed save is logged" \
	grep -q 'the position was not saved: the game goes on' "$LOG/flBad.err"
fl_ck "a failed save ends nothing (no switcher)" \
	sh -c "! grep -q 'switcher requested' '$LOG/flBad.err'"
fl_ck "the log says the save failed (exit 1) and the game went on" \
	sh -c "grep -Eq 'x7-position save snes mario.smc \(profile main\): exit 1' '$PGSHARE/system/logs/switcher.log' &&
	       ! grep -q 'the game is asked to quit' '$PGSHARE/system/logs/switcher.log'"
fl_ck "a failed save leaves the game running to the script's end" \
	sh -c "! grep -q 'game over, status 0' '$LOG/flBad.err'"

# ---- power_resume off: the file is never written
fl_fresh; fl_game prOff
fl_cfg power_resume=0
fl_run flPrOff "$FLLAUNCH,w600,q"
fl_ck "power_resume off: no /run/x7-power-resume" \
	grep -qx none "$LOG/prOff-pr"

# ---- child mode: the profile is child, in the save and in the run file
fl_fresh; fl_game child1
fl_sec child=1 boot_lock=0
FLBIN=$FLSECBIN fl_run flChild "$FLLAUNCH,!fnhold,w3200,!fnrelease,w6000,q"
fl_ck "child mode: the hold saves with --profile child" \
	grep -qx 'save --profile child snes mario.smc' "$PGROOT/run/position.args"
fl_ck "child mode: the run file's third line is child" \
	sh -c "printf 'snes\nmario.smc\nchild\n' | cmp -s - '$LOG/child1-pr'"

# ---- the FN menu: the run file is gone while it is up, back after it
fl_fresh
FLGAME="while :; do if [ -e '$PGROOT/run/x7-power-resume' ]; then echo 1; else echo 0; fi >>'$LOG/menu-pr'; sleep 0.1; done"
rm -f "$LOG/menu-pr"
fl_run flMenu "$FLLAUNCH,w600,FN,w1200,B,w1200,q"
fl_ck "the FN menu was up" grep -q 'x7fe: ingame menu rows=' "$LOG/flMenu.err"
fl_ck "the run file: there, gone while the menu is up, there again after" \
	sh -c "test \"\$(uniq '$LOG/menu-pr' | tr -d '\n')\" = 101"
fl_ck "and removed when the game ended" \
	test ! -e "$PGROOT/run/x7-power-resume"

# ---- a file a frontend that died left: gone at the next start
fl_fresh
printf 'snes\nmario.smc\nmain\n' >"$PGROOT/run/x7-power-resume"
fl_run flStale "w300,w600,q"
fl_ck "a stale /run/x7-power-resume is removed at start-up" \
	test ! -e "$PGROOT/run/x7-power-resume"

# ---- the time ran out in the game that the hold ended: the lock, no switcher
fl_fresh
fl_sec child=1 boot_lock=0 limit_min=1
printf 'played_s=52\n' >"$FLSEC/playtime"
FLGAME="trap 'sleep 6; exit 0' TERM; sleep 100 & wait"
FLBIN=$FLSECBIN fl_run flTimeUp "$FLLAUNCH,!fnhold,w3200,!fnrelease,w14000,q"
fl_ck "the hold saved (child profile)" \
	grep -qx 'save --profile child snes mario.smc' "$PGROOT/run/position.args"
fl_ck "the time ran out: the lock screen came" \
	grep -q 'pinpick lock play' "$LOG/flTimeUp.err"
fl_ck "and the switcher was not opened over it" \
	sh -c "! grep -q 'x7fe: switcher requested' '$LOG/flTimeUp.err'"
# the stale flag showed only at the NEXT game's end: a second game after the
# lock (the PIN starts a new day, the game starts again at once), ended
# normally, must not open the switcher either
fl_fresh
fl_sec child=1 boot_lock=0 limit_min=1
printf 'played_s=52\n' >"$FLSEC/playtime"
# (the first game ignores the hold's SIGTERM for 6 s, past the limit; the
# second one ends by itself after 2 s)
FLGAME="if [ -e '$PGROOT/run/second' ]; then sleep 2; exit 0; fi; touch '$PGROOT/run/second'; trap 'sleep 6; exit 0' TERM; sleep 100 & wait"
BIN=$FLSECBIN fl_run flTimeUp2 "$FLLAUNCH,!fnhold,w3200,!fnrelease,w14000,$FLPIN,w800,A,w1500,w6000,q"
fl_ck "a second game started after the lock" \
	test "$(grep -c 'launching .*mario.smc' "$LOG/flTimeUp2.err")" -ge 2
fl_ck "both games ended" \
	test "$(grep -c 'game over' "$LOG/flTimeUp2.err")" -ge 2
fl_ck "and neither game's end opened the switcher (no stale request)" \
	sh -c "! grep -q 'x7fe: switcher requested' '$LOG/flTimeUp2.err'"
fl_game dflt

# ---- the boot resume, through the real positions.c and a real marker
# main profile (no PIN, no child mode): the marker's game starts, slot 99
# is loaded once the emulator is up, the marker is used up
fl_fresh
mkfifo "$PGROOT/run/x7-emu.cmd"
fl_pos main snes mario.smc 1772600000 boot >/dev/null
run flBoot "$PGROOT" "w300,w3000,q" X7FE_NOW="$FLNOW" \
    X7FE_FAKE_GAME="exec python3 -I $PGDIR/igaux/fakeemu.py $PGROOT"
fl_ck "a boot marker starts its game" \
	grep -q 'launching .*mario.smc' "$LOG/flBoot.err"
fl_ck "and loads slot 99 once the emulator is up" \
	grep -q 'command: LOAD_STATE_SLOT 99' "$PGROOT/run/game.log"
fl_ck "one try only: the marker is gone" \
	test ! -e "$PGSHARE/system/positions/boot-resume"
# the marker names a game that is gone from the card: nothing starts
fl_fresh
fl_pos main snes nope.smc 1772600000 boot >/dev/null
run flBootNo "$PGROOT" "w300,w1500,q" X7FE_NOW="$FLNOW"
fl_ck "a position whose game is gone starts nothing" \
	sh -c "! grep -q 'launching' '$LOG/flBootNo.err'"
# power_resume off: the marker is not resumed
fl_fresh
fl_cfg power_resume=0
fl_pos main snes mario.smc 1772600000 boot >/dev/null
run flBootOff "$PGROOT" "w300,w1500,q" X7FE_NOW="$FLNOW"
fl_ck "power_resume off: the boot position is not resumed" \
	sh -c "! grep -q 'launching' '$LOG/flBootOff.err'"

# the start-up PIN: nothing starts behind the lock, and the marker waits
fl_fresh
fl_sec child=0
fl_pos main snes mario.smc 1772600000 boot >/dev/null
BIN=$FLSECBIN run flBootLock "$PGROOT" "w300,w2500,q" X7FE_NOW="$FLNOW" \
    X7FE_FAKE_GAME="exec python3 -I $PGDIR/igaux/fakeemu.py $PGROOT"
fl_ck "behind the start-up PIN nothing starts" \
	sh -c "! grep -q 'launching' '$LOG/flBootLock.err'"
fl_ck "and the marker is still there for after the PIN" \
	test -e "$PGSHARE/system/positions/boot-resume"
mkfifo "$PGROOT/run/x7-emu.cmd" 2>/dev/null
BIN=$FLSECBIN run flBootPin "$PGROOT" "w300,$FLPIN,w800,w3000,q" X7FE_NOW="$FLNOW" \
    X7FE_FAKE_GAME="exec python3 -I $PGDIR/igaux/fakeemu.py $PGROOT"
fl_ck "after the PIN the game is resumed" \
	grep -q 'launching .*mario.smc' "$LOG/flBootPin.err"
fl_ck "and its state loaded (slot 99)" \
	grep -q 'command: LOAD_STATE_SLOT 99' "$PGROOT/run/game.log"

# child mode hides the game: not resumed (the marker is used up all the same)
fl_fresh
fl_sec child=1 boot_lock=0 mode=block block_game=snes/mario.smc
fl_pos child snes mario.smc 1772600000 boot >/dev/null
BIN=$FLSECBIN run flBootHid "$PGROOT" "w300,w2000,q" X7FE_NOW="$FLNOW" \
    X7FE_FAKE_GAME="exec python3 -I $PGDIR/igaux/fakeemu.py $PGROOT"
fl_ck "a game child mode hides is not resumed" \
	sh -c "! grep -q 'launching' '$LOG/flBootHid.err'"
fl_ck "and its position is not deleted (skipped, not removed)" \
	sh -c "ls '$PGSHARE'/system/positions/*.pos >/dev/null 2>&1"

# the control of the two refusals around: the same marker in child mode with
# the game allowed and time left starts it (so a refusal is the rule's, not
# a record that cannot be read)
fl_fresh
mkfifo "$PGROOT/run/x7-emu.cmd"
fl_sec child=1 boot_lock=0 limit_min=10
printf 'played_s=60\n' >"$FLSEC/playtime"
fl_pos child snes mario.smc 1772600000 boot >/dev/null
BIN=$FLSECBIN run flBootOk "$PGROOT" "w300,w3000,q" X7FE_NOW="$FLNOW" \
    X7FE_FAKE_GAME="exec python3 -I $PGDIR/igaux/fakeemu.py $PGROOT"
fl_ck "child mode, game allowed, time left: the child's position is resumed" \
	grep -q 'launching .*mario.smc' "$LOG/flBootOk.err"

# the play-time limit is used up: the start-up shows the play-time lock
# (ST_LOCK), and nothing starts behind a lock. This is the lock's property,
# not start_game_at()'s own refusal (sec_limit_locked): that one cannot be
# reached from a boot resume - the lock is up whenever the limit is used up,
# and the PIN that lifts it starts a new day, so the limit is never used up
# with the lock down. It stays as defence in depth (launch_position is also
# the switcher's).
fl_fresh
fl_sec child=1 boot_lock=0 limit_min=1
printf 'played_s=60\n' >"$FLSEC/playtime"
fl_pos child snes mario.smc 1772600000 boot >/dev/null
BIN=$FLSECBIN run flBootLim "$PGROOT" "w300,w2000,q" X7FE_NOW="$FLNOW" \
    X7FE_FAKE_GAME="exec python3 -I $PGDIR/igaux/fakeemu.py $PGROOT"
fl_ck "the play time is used up: the play-time lock is up and nothing resumes behind it" \
	sh -c "! grep -q 'launching' '$LOG/flBootLim.err'"

# the time runs out while the place is still to be loaded: no time's-up save
# (it would be of the game's start, or take the state that waits)
fl_fresh
fl_sec child=1 boot_lock=0 limit_min=1
printf 'played_s=57\n' >"$FLSEC/playtime"
FLK=$(fl_pos child snes mario.smc 1772600000 boot)
mkdir -p "$PGSHARE/saves/snes"
printf 'an older state' >"$PGSHARE/saves/snes/mario.state10"
FLGAME="LE_FIFO=never exec python3 -I $PGDIR/igaux/lateemu.py $PGROOT /share/saves/snes/mario.state%d"
BIN=$FLSECBIN fl_run flLimPend "w300,w9000,q"
fl_ck "the time ran out before the load" \
	grep -q 'the play time is used up' "$LOG/flLimPend.err"
fl_ck "...the time's-up slot's file is untouched" \
	test "$(cat "$PGSHARE/saves/snes/mario.state10" 2>/dev/null)" = 'an older state'
fl_ck "...no time's-up save was asked for" \
	sh -c "! grep -q \"time's-up state did not appear\" '$LOG/flLimPend.err'"
fl_ck "...and the place is as it was" \
	sh -c "test -s '$PGSHARE/system/positions/$FLK.pos' &&
	       test ! -e '$PGSHARE/system/positions/$FLK.stale'"

# a marker of the other profile (made in child mode, found in main): not
# resumed
fl_fresh
fl_pos child snes mario.smc 1772600000 boot >/dev/null
run flBootProf "$PGROOT" "w300,w1500,q" X7FE_NOW="$FLNOW"
fl_ck "a marker of the other profile is not resumed" \
	sh -c "! grep -q 'launching' '$LOG/flBootProf.err'"
# ---- the hold time is a setting (Settings > System > Hold FN for)
fl_fresh; fl_game hs1
fl_cfg gs_hold_ms=1000
fl_run flHold1s "$FLLAUNCH,!fnhold,w1300,!fnrelease,w6000,q"
fl_ck "gs_hold_ms=1000: a 1 s hold saves the position and opens the switcher" \
	sh -c "grep -qx 'save --profile main snes mario.smc' '$PGROOT/run/position.args' &&
	       grep -q 'FN held alone for 1000 ms' '$PGSHARE/system/logs/switcher.log' &&
	       grep -q 'x7fe: switcher requested' '$LOG/flHold1s.err'"
fl_fresh; fl_game hs2
fl_run flHoldShort "$FLLAUNCH,!fnhold,w1300,!fnrelease,w1500,q"
fl_ck "the default 3 s: a hold of 1.3 s is no hold (no save, FN up says so)" \
	sh -c "test ! -e '$PGROOT/run/position.args' &&
	       grep -q 'FN up after .* (no hold)' '$PGSHARE/system/logs/switcher.log'"
fl_fresh; fl_game hs3
fl_cfg gs_hold_ms=100
fl_run flHoldMin "$FLLAUNCH,!fnhold,w700,!fnrelease,w6000,q"
fl_ck "a value under the lowest is the lowest (0.5 s)" \
	grep -q 'FN held alone for 500 ms' "$PGSHARE/system/logs/switcher.log"
fl_fresh; fl_game hs4
fl_cfg gs_hold_ms=9999 game_switcher=1
fl_run flHoldMax "$FLLAUNCH,!fnhold,w3800,!fnrelease,w1000,q"
fl_ck "a value over the highest is the highest (5 s): 3.8 s is no hold" \
	test ! -e "$PGROOT/run/position.args"

# ---- FN, then another key (VOL for the brightness), then that key let go:
# no hold for the rest of the press, whatever the time set (0.5 s here)
fl_fresh; fl_game latch
fl_cfg gs_hold_ms=500
fl_run flLatch "$FLLAUNCH,!fnhold,w200,!fnother,w200,!fnclear,w1500,!fnrelease,w800,q"
fl_ck "FN, another key pressed and let go: the press stays void, no save at 0.5 s" \
	sh -c "test ! -e '$PGROOT/run/position.args' &&
	       ! grep -q 'FN held alone' '$PGSHARE/system/logs/switcher.log'"
# the same press without the other key does hold
fl_fresh; fl_game latch2
fl_cfg gs_hold_ms=500
fl_run flLatch2 "$FLLAUNCH,!fnhold,w1500,!fnrelease,w6000,q"
fl_ck "...and FN alone at 0.5 s does save (the control)" \
	test -e "$PGROOT/run/position.args"

# ---- the tap window against the hold time: a release before the hold is a
# tap (the FN menu), a longer press is not (700 ms, or under the hold when
# that is shorter: 450 ms at 0.5 s)
fl_fresh; fl_game tapw1
fl_cfg gs_hold_ms=500
fl_run flTapA "$FLLAUNCH,FN300,w500,B,w500,q"
fl_ck "hold 0.5 s: a 300 ms tap opens the FN menu" grep -q 'x7fe: ingame menu rows=' "$LOG/flTapA.err"
fl_fresh; fl_game tapw2
fl_cfg gs_hold_ms=500
fl_run flTapB "$FLLAUNCH,FN600,w500,q"
fl_ck "hold 0.5 s: a 600 ms press is no tap (the hold's)" sh -c "! grep -q 'x7fe: ingame menu rows=' '$LOG/flTapB.err'"
fl_fresh; fl_game tapw3
fl_run flTapC "$FLLAUNCH,FN650,w500,B,w500,q"
fl_ck "hold 3 s: a 650 ms tap opens the menu" grep -q 'x7fe: ingame menu rows=' "$LOG/flTapC.err"
fl_fresh; fl_game tapw4
fl_run flTapD "$FLLAUNCH,FN800,w500,q"
fl_ck "hold 3 s: 800 ms is no tap" sh -c "! grep -q 'x7fe: ingame menu rows=' '$LOG/flTapD.err'"

# ---- any start of a game with a position goes back to it (not only the
# switcher's): the Game page's A, as SpruceOS's auto save does
FLMARK='A,w800,A,w2500'
fl_fresh
mkfifo "$PGROOT/run/x7-emu.cmd"
fl_pos main snes mario.smc 1772600000 >/dev/null
run flResume "$PGROOT" "w300,$FLMARK,w2000,q" X7FE_NOW="$FLNOW" \
    X7FE_FAKE_GAME="exec python3 -I $PGDIR/igaux/fakeemu.py $PGROOT"
fl_ck "a normal start of a game with a position loads slot 99" \
	test "$(grep -c 'command: LOAD_STATE_SLOT 99' "$PGROOT/run/game.log")" -eq 1
fl_ck "...and says so (Continuing where you left off)" \
	grep -q 'toast Continuing where you left off' "$LOG/flResume.err"
# a saved place is used once: loaded, its record and picture are gone (the
# state file stays; the next FN hold or POWER writes a fresh one), so a later
# plain start - after RetroArch's own quit, a crash, the play-time limit -
# cannot load the old state over newer saves
fl_ck "...the place is used up once loaded: kept for the switcher, marked older" \
	sh -c "ls '$PGSHARE'/system/positions/*.pos '$PGSHARE'/system/positions/*.x7th \
	       '$PGSHARE'/system/positions/*.stale >/dev/null 2>&1"
rm -f "$PGROOT/run/game.log"
run flResume2 "$PGROOT" "w300,$FLMARK,w2000,q" X7FE_NOW="$FLNOW" \
    X7FE_FAKE_GAME="exec python3 -I $PGDIR/igaux/fakeemu.py $PGROOT"
fl_ck "the next plain start of that game (the first one ended without the hold or Exit Game) is fresh" \
	sh -c "grep -q '^start' '$PGROOT/run/game.log' &&
	       ! grep -q LOAD_STATE_SLOT '$PGROOT/run/game.log'"
fl_fresh
mkfifo "$PGROOT/run/x7-emu.cmd"
run flNoResume "$PGROOT" "w300,$FLMARK,w2000,q" X7FE_NOW="$FLNOW" \
    X7FE_FAKE_GAME="exec python3 -I $PGDIR/igaux/fakeemu.py $PGROOT"
fl_ck "a game without a position starts fresh (no state loaded)" \
	sh -c "grep -q '^start' '$PGROOT/run/game.log' &&
	       ! grep -q LOAD_STATE_SLOT '$PGROOT/run/game.log'"
fl_fresh
mkfifo "$PGROOT/run/x7-emu.cmd"
fl_pos child snes mario.smc 1772600000 >/dev/null
run flResumeProf "$PGROOT" "w300,$FLMARK,w2000,q" X7FE_NOW="$FLNOW" \
    X7FE_FAKE_GAME="exec python3 -I $PGDIR/igaux/fakeemu.py $PGROOT"
fl_ck "a child's position is not the main profile's: a fresh start" \
	sh -c "test -f '$PGROOT/run/game.log' && ! grep -q LOAD_STATE_SLOT '$PGROOT/run/game.log'"
fl_fresh
mkfifo "$PGROOT/run/x7-emu.cmd"
fl_cfg game_switcher=0
fl_pos main snes mario.smc 1772600000 >/dev/null
run flResumeOff "$PGROOT" "w300,$FLMARK,w2000,q" X7FE_NOW="$FLNOW" \
    X7FE_FAKE_GAME="exec python3 -I $PGDIR/igaux/fakeemu.py $PGROOT"
fl_ck "with the Game Switcher off a start is a fresh one" \
	sh -c "test -f '$PGROOT/run/game.log' && ! grep -q LOAD_STATE_SLOT '$PGROOT/run/game.log'"
# child mode and its own position: resumed, and the profile is the child's
fl_fresh
mkfifo "$PGROOT/run/x7-emu.cmd"
fl_sec child=1 boot_lock=0
fl_pos child snes mario.smc 1772600000 >/dev/null
BIN=$FLSECBIN run flResumeChild "$PGROOT" "w300,$FLMARK,w2000,q" X7FE_NOW="$FLNOW" \
    X7FE_FAKE_GAME="exec python3 -I $PGDIR/igaux/fakeemu.py $PGROOT"
fl_ck "child mode with its own position: resumed from it" \
	grep -q 'command: LOAD_STATE_SLOT 99' "$PGROOT/run/game.log"

# ---- the boot resume goes straight into the game: no Home frame, no
# carousel, no cartridge; Home after the game
fl_fresh
mkfifo "$PGROOT/run/x7-emu.cmd"
fl_pos main snes mario.smc 1772600000 boot >/dev/null
run flDirect "$PGROOT" "w300,w6000,q" X7FE_NOW="$FLNOW" \
    X7FE_FAKE_GAME="exec python3 -I $PGDIR/igaux/fakeemu.py $PGROOT; sleep 1"
fl_ck "boot resume: the direct launch, with only the loading page presented" \
	grep -q 'x7fe: direct launch: no Home drawn (screen presents so far: 1)' "$LOG/flDirect.err"
fl_ck "boot resume: no cartridge stage, no CRT before the game starts" \
	sh -c "! sed -n '1,/launching/p' '$LOG/flDirect.err' | grep -qE ': crt$|stage cart|state [0-9]+ -> 4'"
fl_ck "boot resume: the game starts at once and its state is loaded" \
	sh -c "grep -q 'launching .*mario.smc' '$LOG/flDirect.err' &&
	       grep -q 'command: LOAD_STATE_SLOT 99' '$PGROOT/run/game.log'"
# the system's other games are not looked at before (a folder of thousands of
# games and its gamelist take seconds), and are all there afterwards
FLONLY='x7fe: games: snes: only .* is listed'
FLALL='x7fe: games: snes: [0-9]+ games'
fl_ck "boot resume: the one game is looked up, its system is not read" \
	sh -c "grep -q 'games: snes: only \"mario.smc\" is listed' '$LOG/flDirect.err' &&
	       ! grep -Eq '$FLALL' '$LOG/flDirect.err'"
fl_ck "...the second half of the start hears that it is a game (menu-up)" \
	grep -Eqx '[0-9]+\.[0-9][0-9] game' "$PGROOT/run/x7-menu-up"
fl_after() {	# fl_after <tag> <entry>: resumed, the game ends, its system is opened
	fl_pos main snes "$2" 1772600000 boot >/dev/null
	run "$1" "$PGROOT" "w300,w6000,A,w1500,q" X7FE_NOW="$FLNOW" \
	    X7FE_FAKE_GAME="cp $PGROOT/run/x7-menu-up $PGROOT/run/menu-up.game; sleep 1"
}
fl_fresh; fl_after flDirAfter mario.smc
fl_ck "...and that the menu is back, with the time of the start as it was" \
	sh -c "[ \"\$(cat '$PGROOT/run/x7-menu-up') game\" = \"\$(cat '$PGROOT/run/menu-up.game')\" ]"
fl_ck "boot resume: after the game comes Home, not the Game page of one game for a moment" \
	sh -c "awk '/return ends t=/ { sub(/.*t=/, \"\"); split(\$0, a, / car=/); ok = a[1] - a[2] < 0.05 }
		END { exit !ok }' '$LOG/flDirAfter.err' && ! grep -q 'view .* n=1:' '$LOG/flDirAfter.err'"
fl_ck "boot resume: its system opens whole afterwards, on the game just left" \
	sh -c "sed -n '/launching/,\$p' '$LOG/flDirAfter.err' | grep -Eq '$FLALL' &&
	       grep -Eq 'view open snes \"\" sel=[0-9]+ n=([2-9]|[1-9][0-9]+):.*\[[^]]*[Mm]ario' '$LOG/flDirAfter.err'"
# left by the FN hold instead: the menu draws for the first time after such a
# start, and the first thing it draws is the Game Switcher
fl_fresh; fl_game dirhold
fl_pos main snes zelda.smc 2000 >/dev/null
FL_MARIO=$(fl_pos main snes mario.smc 1000 boot)
fl_run flDirHold "w300,w1500,!fnhold,w3200,!fnrelease,w6000,B,w1200,A,w1500,q" $FLREC
fl_ck "boot resume, left by the FN hold: the Game Switcher, on the game just left" \
	sh -c "grep -q 'x7fe: direct launch' '$LOG/flDirHold.err' &&
	       grep -q 'x7fe: switcher open n=2' '$LOG/flDirHold.err' &&
	       grep -qx 'x7fe: switcher focus $FL_MARIO' '$LOG/flDirHold.err'"
fl_ck "...B closes it, and its system opens whole from Home" \
	sh -c "sed -n '/switcher close/,\$p' '$LOG/flDirHold.err' |
	       grep -Eq 'view open snes \"\" sel=[0-9]+ n=([2-9]|[1-9][0-9]+):'"
# games in folders: one that only sorts games, a folder that is the game, and
# the key such a folder had before a second game came into it
fl_fresh
mkdir -p "$PGSHARE/roms/snes/Mine/Deep" "$PGSHARE/roms/snes/Solo"
for f in Mine/one.smc Mine/two.smc Mine/Deep/x.smc Mine/Deep/y.smc Solo/solo.smc; do
	echo rom >"$PGSHARE/roms/snes/$f"
done
cp -a "$PGSHARE" "$FE/fl-folders"
fl_after flDirSub Mine/Deep/y.smc
fl_ck "boot resume of a game in folders: alone too, by its path" \
	sh -c "grep -q 'only \"Mine/Deep/y.smc\" is listed' '$LOG/flDirSub.err' &&
	       grep -q 'launching .*/Mine/Deep/y.smc' '$LOG/flDirSub.err' &&
	       grep -q 'game started: snes / Mine/Deep/y.smc' '$LOG/flDirSub.err'"
fl_refolder() {
	rm -rf "$PGSHARE" "$PGROOT/run/x7-menu-up"
	cp -a "$FE/fl-folders" "$PGSHARE"
}
fl_refolder; fl_after flDirSolo Solo
fl_ck "boot resume of a folder that is one game: its file starts" \
	sh -c "grep -q 'only \"Solo\" is listed' '$LOG/flDirSolo.err' &&
	       grep -q 'launching .*/Solo/solo.smc' '$LOG/flDirSolo.err' &&
	       grep -q 'game started: snes / Solo ' '$LOG/flDirSolo.err'"
fl_refolder; fl_after flDirCat Mine
fl_ck "boot resume of a folder that holds several games: the system is read" \
	sh -c "! grep -Eq '$FLONLY' '$LOG/flDirCat.err' && grep -Eq '$FLALL' '$LOG/flDirCat.err'"
# a place's entry is a file on the card, which anyone can write: nothing
# outside the system's folder, nothing the lists hide
fl_refolder
echo rom >"$PGSHARE/roms/nes-out.smc"
echo rom >"$PGSHARE/roms/snes/.dot.smc"
mkdir -p "$PGSHARE/roms/snes/media/x7"
echo rom >"$PGSHARE/roms/snes/media/x7/pic.smc"
cp -a "$PGSHARE" "$FE/fl-odd"
for f in ../nes-out.smc ./mario.smc .dot.smc Mine/../mario.smc /mario.smc Mine//one.smc media/x7/pic.smc; do
	fl_refolder
	rm -rf "$PGSHARE"; cp -a "$FE/fl-odd" "$PGSHARE"
	fl_after flDirOdd "$f"
	fl_ck "boot resume of \"$f\": no such game, nothing starts" \
		sh -c "! grep -Eq '$FLONLY' '$LOG/flDirOdd.err' && ! grep -q 'launching' '$LOG/flDirOdd.err' &&
		       grep -q 'toast This game is no longer on the card' '$LOG/flDirOdd.err'"
done
fl_ck "...and the second half of the start waits for no game then (menu-up)" \
	grep -Eqx '[0-9]+\.[0-9][0-9]' "$PGROOT/run/x7-menu-up"
# a menu that crashed on the way into the game, and init started it again
fl_fresh
echo "3.21 game" >"$PGROOT/run/x7-menu-up"
run flUpMenu "$PGROOT" "w300,q" X7FE_NOW="$FLNOW"
fl_ck "a menu started again after such a start: its picture ends the wait, the time stays (menu-up)" \
	grep -qx '3\.21' "$PGROOT/run/x7-menu-up"
fl_fresh; echo "3.21 game" >"$PGROOT/run/x7-menu-up"; fl_after flUpGame mario.smc
fl_ck "...one that starts the game after all leaves the CPU to it, until the menu is back" \
	sh -c "grep -qx '3\.21 game' '$PGROOT/run/menu-up.game' && grep -qx '3\.21' '$PGROOT/run/x7-menu-up'"
fl_fresh; echo "3.21" >"$PGROOT/run/x7-menu-up"; fl_after flUpLate mario.smc
fl_ck "...and one after the menu's own picture changes nothing" \
	sh -c "grep -qx '3\.21' '$PGROOT/run/menu-up.game' && grep -qx '3\.21' '$PGROOT/run/x7-menu-up'"
fl_ck "...no half-written file is left over" test ! -e "$PGROOT/run/x7-menu-up.tmp"
rm -rf "$FE/fl-folders" "$FE/fl-odd"

# a PCSX4All PBP game: the entry's spaces, dashes and parens are one name,
# in the marker, the record and the relaunch (no shell quoting involved)
fl_fresh
mkfifo "$PGROOT/run/x7-emu.cmd"
mkdir -p "$PGSHARE/roms/psx"
printf 'pbp' >"$PGSHARE/roms/psx/CTR - Crash Team Racing (USA).PBP"
fl_pos main psx 'CTR - Crash Team Racing (USA).PBP' 1772600000 boot >/dev/null
run flDirectPbp "$PGROOT" "w300,w6000,q" X7FE_NOW="$FLNOW" \
    X7FE_FAKE_GAME="exec python3 -I $PGDIR/igaux/fakeemu.py $PGROOT; sleep 1"
fl_ck "boot resume of a PCSX4All PBP game: launched by its full name" \
	sh -c "grep -qF 'game started: psx / CTR - Crash Team Racing (USA).PBP (pcsx4all' '$LOG/flDirectPbp.err' &&
	       grep -qF 'CTR - Crash Team Racing (USA).PBP on pcsx4all' '$LOG/flDirectPbp.err'"
fl_ck "boot resume of the PBP game: its slot 99 state is loaded" \
	grep -qF 'command: LOAD_STATE_SLOT 99' "$PGROOT/run/game.log"

# The console bug: after a power-off resume PCSX4All has not written
# /run/x7-emu.info yet, x7-position exits 1 ("no game is running"), and the
# FN hold used to return silently with no switcher. A resumed game has
# nothing new to lose: say why and open the switcher on that game anyway.
fl_fresh
mkfifo "$PGROOT/run/x7-emu.cmd"
mkdir -p "$PGSHARE/roms/psx"
printf 'pbp' >"$PGSHARE/roms/psx/CTR - Crash Team Racing (USA).PBP"
fl_pos main psx 'CTR - Crash Team Racing (USA).PBP' 1772600000 boot >/dev/null
SENTINEL=$(fl_pos main snes mario.smc 1772600000)	# a record the hold must not remove
fl_run flPbpHold "w300,!fnhold,w3200,!fnrelease,w300,q" X7FE_POSITION_RC=1 \
    X7FE_FAKE_GAME="exec python3 -I $PGDIR/igaux/fakeemu.py $PGROOT"
fl_ck "boot resume + failed save: the game keeps running" \
	sh -c "! grep -q 'game over, status 0' '$LOG/flPbpHold.err'"
fl_ck "boot resume + failed save: the FN menu says why" \
	grep -q 'x7fe: ingame toast Could not save the position' "$LOG/flPbpHold.err"
fl_ck "boot resume + failed save: no switcher is opened" \
	sh -c "! grep -q 'switcher requested' '$LOG/flPbpHold.err'"
fl_ck "boot resume + failed save: no position record was removed by the hold" \
	test -e "$PGSHARE/system/positions/$SENTINEL.pos"

# With the real fix the emulator describes itself before the state load,
# so the FN hold saves a fresh position and the switcher opens on that game.
fl_fresh
mkfifo "$PGROOT/run/x7-emu.cmd"
mkdir -p "$PGSHARE/roms/psx"
printf 'pbp' >"$PGSHARE/roms/psx/CTR - Crash Team Racing (USA).PBP"
fl_pos main psx 'CTR - Crash Team Racing (USA).PBP' 1772600000 boot >/dev/null
fl_run flBootHoldOk "w300,!fnhold,w3200,!fnrelease,w6000,q" X7FE_POSITION_RECORD=1 \
    X7FE_FAKE_GAME="exec python3 -I $PGDIR/igaux/fakeemu.py $PGROOT"
fl_ck "boot resume: FN hold opens the switcher on the resumed PBP game" \
	sh -c "grep -q 'switcher is open' '$PGSHARE/system/logs/switcher.log' &&
	       grep -qF 'CTR - Crash Team Racing (USA).PBP' '$PGSHARE/system/logs/switcher.log'"
fl_ck "boot resume: the hold saved a fresh position" \
	grep -qx 'save --profile main psx CTR - Crash Team Racing (USA).PBP' \
		"$PGROOT/run/position.args"

# a refusal falls back to Home with the reason in a toast
fl_fresh
fl_pos main snes gone.smc 1772600000 boot >/dev/null
run flDirectGone "$PGROOT" "w300,w800,q" X7FE_NOW="$FLNOW"
fl_ck "boot resume of a game that left the card: Home, and the toast says why" \
	sh -c "grep -q 'toast This game is no longer on the card' '$LOG/flDirectGone.err' &&
	       ! grep -q 'launching' '$LOG/flDirectGone.err'"
fl_fresh
fl_sec child=1 boot_lock=0 mode=block block_game=snes/mario.smc
fl_pos child snes mario.smc 1772600000 boot >/dev/null
BIN=$FLSECBIN run flDirectHid "$PGROOT" "w300,w800,q" X7FE_NOW="$FLNOW"
fl_ck "boot resume of a game child mode hides: Home and a toast" \
	sh -c "grep -q 'toast Could not go back into the game' '$LOG/flDirectHid.err' &&
	       ! grep -q 'launching' '$LOG/flDirectHid.err'"
# behind the start-up PIN: the PIN screen is the only thing drawn, then the game
fl_fresh
mkfifo "$PGROOT/run/x7-emu.cmd"
fl_sec child=0
fl_pos main snes mario.smc 1772600000 boot >/dev/null
BIN=$FLSECBIN run flDirectPin "$PGROOT" "w300,$FLPIN,w800,w4000,q" X7FE_NOW="$FLNOW" \
    X7FE_FAKE_GAME="exec python3 -I $PGDIR/igaux/fakeemu.py $PGROOT"
fl_ck "boot resume behind the PIN: direct too, and no stage before the game" \
	sh -c "grep -q 'x7fe: direct launch' '$LOG/flDirectPin.err' &&
	       ! sed -n '1,/launching/p' '$LOG/flDirectPin.err' | grep -qE ': crt$|stage cart'"

# ---- Exit Game clears the running game's position
fl_fresh; fl_game exitm
fl_run flExit "$FLLAUNCH,FN,w500,D,D,D,D,D,D,D,A,w800,q"
fl_ck "Exit Game clears the game's position" \
	grep -qx 'x7fe: position cleared snes mario.smc' "$LOG/flExit.err"

# ---- a safe start (X7FE_SAFE: x7-fe-start after crashes): no settings and no
# state file are read or written, POWER's resume waits, the PIN still locks
echo "== FEAT-LAUNCH: the safe start =="
FLSAFE='Safe start: settings and game positions are not saved'
# the files the user would lose: a settings file, the per-game choices and
# the state file, and a boot-resume marker
fl_safe_files() {
	fl_cfg theme=dark power_resume=1
	printf 'snes\t*\tcolor\tred\n' >"$PGSHARE/system/frontend-games.cfg"
	printf 'system=snes\ngame=zelda.smc\n' >"$PGSHARE/system/frontend.state"
	fl_pos main snes mario.smc 1772600000 boot >/dev/null
	rm -rf "$FE/safe-was" && cp -a "$PGSHARE/system" "$FE/safe-was"
}
fl_same() {
	local f

	for f in x7-settings.cfg frontend-games.cfg frontend.state "$@"; do
		cmp -s "$FE/safe-was/$f" "$PGSHARE/system/$f" || return 1
	done
}
fl_fresh; fl_game safe1
fl_safe_files
fl_run flSafe "$FLLAUNCH,w600,q" X7FE_SAFE=1
fl_ck "safe start: said in a toast" grep -qx "x7fe: toast $FLSAFE" "$LOG/flSafe.err"
fl_ck "safe start: a game still starts, by hand" \
	grep -q 'launching .*mario.smc' "$LOG/flSafe.err"
fl_ck "safe start: POWER has nothing to save in it (no run file)" \
	grep -qx none "$LOG/safe1-pr"
fl_ck "safe start: settings, choices and state file byte-identical" fl_same
# the marker named the game just started by hand: its place is the older one
fl_ck "safe start: the started game's place is marked older, its marker gone" \
	sh -c "ls '$PGSHARE'/system/positions/*.stale >/dev/null 2>&1 &&
	       test ! -e '$PGSHARE/system/positions/boot-resume'"
# (the Game Switcher is on by default: a plain start of a game with a saved
# position must not load it and use it up)
fl_ck "safe start: the game's saved position is not loaded, and is kept" \
	sh -c "! grep -q 'toast Continuing where you left off' '$LOG/flSafe.err' &&
	       ls '$PGSHARE'/system/positions/*.pos >/dev/null 2>&1"
fl_fresh; fl_game safe2
fl_safe_files
fl_run flSafeNot "w300,w1500,q"
fl_ck "...and the normal start after it resumes the game (the control)" \
	sh -c "grep -q 'launching .*mario.smc' '$LOG/flSafeNot.err' &&
	       ! grep -q '$FLSAFE' '$LOG/flSafeNot.err'"
# a setting changed in a safe start is refused, not written over the file
fl_fresh
fl_cfg theme=dark
printf 'system=snes\ngame=zelda.smc\n' >"$PGSHARE/system/frontend.state"
rm -rf "$FE/safe-was" && cp -a "$PGSHARE/system" "$FE/safe-was"
# Settings > System, the Game Switcher and power resume toggles
fl_run flSafeSet "R1,w500,R1,w600,D,D,D,D,D,D,D,D,A,w500,D,D,A,w900,D,A,w900,q" X7FE_SAFE=1
fl_ck "safe start: a setting changed says it was not saved and touches no file" \
	sh -c "grep -q 'toast Could not save the setting' '$LOG/flSafeSet.err' &&
	       cmp -s '$FE/safe-was/x7-settings.cfg' '$PGSHARE/system/x7-settings.cfg' &&
	       cmp -s '$FE/safe-was/frontend.state' '$PGSHARE/system/frontend.state' &&
	       test ! -e '$PGSHARE/system/frontend-games.cfg'"
# Reset all settings (the ninth row) touches nothing: not the settings, not
# the developer options on the boot partition
fl_fresh
fl_cfg theme=dark
mkdir -p "$PGROOT/boot/x7game"
printf 'usb_connect=charge\nboot_console=1\n' >"$PGROOT/boot/x7game/devopts"
rm -rf "$FE/safe-was" && cp -a "$PGSHARE/system" "$FE/safe-was"
cp "$PGROOT/boot/x7game/devopts" "$FE/safe-devopts"
fl_run flSafeReset "R1,w500,R1,w600,D,D,D,D,D,D,D,D,A,w500,D,D,D,D,D,D,D,D,A,w500,R,w200,A,w700,q" X7FE_SAFE=1
# the start's own toast says that line once: the reset says it again
fl_ck "safe start: Reset all settings says it is a safe start, and changes nothing" \
	sh -c "test \$(grep -cx 'x7fe: toast $FLSAFE' '$LOG/flSafeReset.err') = 2 &&
	       ! grep -q 'toast Reset, but' '$LOG/flSafeReset.err' &&
	       cmp -s '$FE/safe-devopts' '$PGROOT/boot/x7game/devopts' &&
	       cmp -s '$FE/safe-was/x7-settings.cfg' '$PGSHARE/system/x7-settings.cfg'"
# the PIN lock shows as at any start; the toast waits for it
fl_fresh
fl_sec child=0
fl_safe_files
BIN=$FLSECBIN fl_run flSafeLock "w300,w1500,q" X7FE_SAFE=1
fl_ck "safe start: the start-up PIN still locks, nothing starts, no toast over it" \
	sh -c "grep -q 'x7fe: pinpick' '$LOG/flSafeLock.err' &&
	       ! grep -q 'launching' '$LOG/flSafeLock.err' &&
	       ! grep -q '$FLSAFE' '$LOG/flSafeLock.err'"
BIN=$FLSECBIN fl_run flSafePin "w300,$FLPIN,w800,w1500,q" X7FE_SAFE=1
fl_ck "safe start: after the PIN the toast, and still no resume" \
	sh -c "grep -q '$FLSAFE' '$LOG/flSafePin.err' &&
	       ! grep -q 'launching' '$LOG/flSafePin.err'"
fl_ck "safe start behind the PIN: the files and the resume marker byte-identical" \
	fl_same positions/boot-resume
# leaving on purpose removes x7-fe-start's count; a crash leaves it
fl_fresh
echo "2 100" >"$PGROOT/run/x7-fe-start.count"
fl_run flCount "w300,q"
fl_ck "a clean exit removes the start count" test ! -e "$PGROOT/run/x7-fe-start.count"
# the error log in RAM: past 64 KB it is cut to its tail (stderr appends)
cat >"$FE/logcap.c" <<'EOF'
#include <stdio.h>
#include <string.h>
#include "i18n.h"
#include "games.h"
#include "safestart.h"
#include "toast.h"
void set_toast(const char *m) { (void)m; }
const char *i18n_tr(const char *s) { return s; }
void path_of(char *d, size_t n, const char *p) { snprintf(d, n, "%s", p); }
int main(void)
{
	int i;

	for (i = 0; i < 5000; i++) {
		fprintf(stderr, "line %d ..........................\n", i);
		safestart_tick(1);
	}
	return 0;
}
EOF
fl_logcap() {
	gcc -std=gnu11 -O1 -I"$SRC" -I"$LOG/gen" -o "$FE/logcap" "$FE/logcap.c" \
		"$SRC/safestart.c" || return 1
	rm -f "$FE/logcap.log"
	X7FE_LOG=$FE/logcap.log "$FE/logcap" 2>>"$FE/logcap.log" || return 1
	test "$(wc -c <"$FE/logcap.log")" -le 65600 &&
		test "$(wc -c <"$FE/logcap.log")" -ge 16000 &&
		tail -n 1 "$FE/logcap.log" | grep -q '^line 4999 ' &&
		! grep -qa "$(printf '\001')" "$FE/logcap.log"
}
fl_ck "the error log is capped at 64 KB and keeps the newest lines" fl_logcap

# ---- a safe start loads no saved place, so nothing may treat it as used:
# however the game is left, the switcher still has the place, and the normal
# start after it loads nothing over what was saved since
fl_safe_end() { # <tag> <safe tokens> <the safe game>
	fl_fresh
	FLK=$(fl_pos main snes mario.smc 1772600000 boot)
	FLGAME=$3
	fl_run "flS$1" "$FLLAUNCH,$2" X7FE_SAFE=1
	fl_ck "safe start, $1: the place and its picture are kept, marked older" \
		sh -c "test -s '$PGSHARE/system/positions/$FLK.pos' &&
		       test -s '$PGSHARE/system/positions/$FLK.x7th' &&
		       test -e '$PGSHARE/system/positions/$FLK.stale'"
	fl_ck "safe start, $1: no boot marker names it any more, nothing saved" \
		sh -c "test ! -e '$PGSHARE/system/positions/boot-resume' &&
		       test ! -e '$PGROOT/run/position.args'"
	rm -f "$PGROOT/run/game.log" "$PGROOT/run/x7-power-off" \
		"$PGROOT/run/x7-emu.cmd" "$PGROOT/run/x7-emu.info"
	mkfifo "$PGROOT/run/x7-emu.cmd"
	run "flS$1N" "$PGROOT" "w300,w1500,$FLMARK,w2000,q" X7FE_NOW="$FLNOW" \
	    X7FE_FAKE_GAME="exec python3 -I $PGDIR/igaux/fakeemu.py $PGROOT"
	fl_ck "safe start, $1: the normal start after resumes and loads nothing" \
		sh -c "test \$(grep -c 'launching ' '$LOG/flS$1N.err') -eq 1 &&
		       grep -q '^start' '$PGROOT/run/game.log' &&
		       ! grep -q LOAD_STATE_SLOT '$PGROOT/run/game.log'"
}
FLRUNS="$FLREADY; exec sleep 60"
fl_safe_end exit "FN,w500,D,D,D,D,D,D,D,A,w800,q" "$FLRUNS"
fl_ck "safe start, exit: Exit Game cleared nothing" \
	sh -c "! grep -q 'x7fe: position cleared' '$LOG/flSexit.err'"
fl_safe_end hold "!fnhold,w3200,!fnrelease,w800,q" "$FLRUNS"
fl_ck "safe start, hold: the FN menu says why, the game goes on" \
	sh -c "grep -qx 'x7fe: ingame toast $FLSAFE' '$LOG/flShold.err' &&
	       ! grep -q 'game over, status 0' '$LOG/flShold.err'"
# POWER as x7-hwmon and S90x7games do it: the mark, then SIGTERM to the game
fl_safe_end power "w600,!poweroff,w1500,q" \
	"$FLREADY; : >'$PGROOT/run/x7-power-off'; exec sleep 60"
fl_safe_end quit "w2000,q" "$FLREADY; sleep 1; exit 0"
fl_safe_end crash "w2000,q" "$FLREADY; sleep 1; kill -KILL \$\$"
fl_ck "safe start, crash: the game did die" \
	sh -c "grep -q 'game over, status' '$LOG/flScrash.err' &&
	       ! grep -q 'game over, status 0' '$LOG/flScrash.err'"
# the switcher still offers the place after all that
fl_ck "safe start: the switcher still lists the place" \
	sh -c "test -s '$PGSHARE/system/positions/$FLK.pos'"

# ---- a theme or an accent changed in a safe start: the boot partition's
# copies stay (the next start might not be able to read X7DATA)
for _w in "theme:R1,w500,R1,w600,D,D,D,A,w500,A,w600" \
	"accent:L1,w600,D,D,D,D,D,A,w600,D,D,D,A,w700,R,w700"; do
	fl_fresh
	mkdir -p "$PGROOT/boot/x7game"
	printf 'dark\n' >"$PGROOT/boot/x7game/theme"
	printf 'green\n' >"$PGROOT/boot/x7game/accent"
	fl_run "flSafe-${_w%%:*}" "w300,${_w#*:},q" X7FE_SAFE=1
	fl_ck "safe start, ${_w%%:*} changed: tried, and the /boot copies stay" \
		sh -c "grep -q 'toast Could not save the setting' \
			       '$LOG/flSafe-${_w%%:*}.err' &&
		       test \"\$(cat '$PGROOT/boot/x7game/theme')\" = dark &&
		       test \"\$(cat '$PGROOT/boot/x7game/accent')\" = green"
done
# ---- the repair question can wait longer than x7-fe-start's 60 s: the start
# is counted from the answer (killed, not quit: a clean exit drops the count)
fl_fresh
echo exfat >"$PGROOT/run/x7-data.dirty"
echo "500.25 900.00" >"$PGROOT/proc/uptime"
echo "2 100" >"$PGROOT/run/x7-fe-start.count"
env X7FE_ROOT="$PGROOT" X7FE_OUT="$OUT" ASAN_OPTIONS=detect_leaks=0 \
	X7FE_SCRIPT=w800,B,w2000000000 "$BIN" \
	>"$LOG/flAgain.out" 2>"$LOG/flAgain.err" &
FLPID=$!
for _i in $(seq 200); do
	grep -qx '2 500' "$PGROOT/run/x7-fe-start.count" && break
	sleep 0.1
done
kill -9 "$FLPID"
wait "$FLPID" 2>/dev/null
fl_ck "the repair question answered late: the start counts from the answer" \
	grep -qx '2 500' "$PGROOT/run/x7-fe-start.count"

# ---- a delete confirmed in a safe start is a real delete: the game's places
# go with it (both profiles, the boot marker), another game's place stays
fl_fresh
FLK=$(fl_pos main snes mario.smc 1772600000 boot)
FLC=$(fl_pos child snes mario.smc 1772600000)
FLO=$(fl_pos main snes sonic.smc 1772600000)
: >"$PGSHARE/system/positions/$FLK.stale"
fl_run flSafeDel "A,w800,X,w300,D,D,D,D,D,A,w300,R,A,w1500,q" X7FE_SAFE=1
fl_ck "safe start, delete: the game is gone" \
	test ! -e "$PGROOT/share/roms/snes/mario.smc"
fl_ck "safe start, delete: its places in both profiles and its marker too" \
	sh -c "cd '$PGSHARE/system/positions' &&
	       test -z \"\$(ls $FLK.* $FLC.* boot-resume 2>/dev/null)\""
fl_ck "safe start, delete: another game's place stays" \
	sh -c "test -s '$PGSHARE/system/positions/$FLO.pos' &&
	       test -s '$PGSHARE/system/positions/$FLO.x7th'"

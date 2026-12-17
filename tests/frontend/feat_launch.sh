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
printf '%s\n' "\$*" >>"$PGROOT/run/position.args"
exit \${X7FE_POSITION_RC:-0}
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
# the stand-in game: records /run/x7-power-resume as the launch left it,
# then runs until it is asked to leave (or the test ends)
fl_game() {
	FLGAME="cat '$PGROOT/run/x7-power-resume' >'$LOG/$1-pr' 2>/dev/null || echo none >'$LOG/$1-pr'; exec sleep 60"
}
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

# ---- FN held alone 3 s: the position saved, the game ended, the switcher
fl_fresh; fl_game hold1
fl_run flHold "$FLLAUNCH,!fnhold,w3200,!fnrelease,w600,q"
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
fl_run flHoldFocus "$FLLAUNCH,!fnhold,w3200,!fnrelease,w600,q"
fl_ck "the switcher opens with both positions" \
	grep -q 'x7fe: switcher open n=2' "$LOG/flHoldFocus.err"
fl_ck "the log: the switcher opened (the game it was asked to focus)" \
	grep -q 'frontend: switcher is open' "$PGSHARE/system/logs/switcher.log"
fl_ck "and its focus is the game the hold left (mario, not the newer zelda)" \
	grep -qx "x7fe: switcher focus $FL_MARIO" "$LOG/flHoldFocus.err"
fl_ck "...and not zelda, the newest" \
	sh -c "! grep -qx 'x7fe: switcher focus $FL_ZELDA' '$LOG/flHoldFocus.err'"

# ---- an error the game ended with is said on the way back to the switcher
# (the Game page that shows it after a normal return is not up)
fl_fresh
FLGAME="trap 'exit 3' TERM; sleep 100 & wait"
fl_pos main snes mario.smc 1000 >/dev/null
fl_run flHoldMsg "$FLLAUNCH,!fnhold,w3200,!fnrelease,w1200,q"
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
fl_run flLogBig "$FLLAUNCH,!fnhold,w3200,!fnrelease,w600,q"
fl_ck "a log of 120 KiB is cut to at most 48 KiB, the new lines last" \
	sh -c "test \$(wc -c <'$PGSHARE/system/logs/switcher.log') -le 49152 &&
	       tail -n1 '$PGSHARE/system/logs/switcher.log' | grep -q 'frontend:' &&
	       head -n1 '$PGSHARE/system/logs/switcher.log' | grep -q '^old line'"
fl_ck "...and the hold itself worked" grep -q 'x7fe: switcher requested' "$LOG/flLogBig.err"
fl_fresh; fl_game logro
rm -rf "$PGSHARE/system/logs"
echo "a file where the folder should be" >"$PGSHARE/system/logs"
fl_run flLogRo "$FLLAUNCH,!fnhold,w3200,!fnrelease,w600,q"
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
fl_fresh; fl_game bad
fl_run flBad "$FLLAUNCH,!fnhold,w3200,!fnrelease,w300,q" X7FE_POSITION_RC=1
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
FLBIN=$FLSECBIN fl_run flChild "$FLLAUNCH,!fnhold,w3200,!fnrelease,w600,q"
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

# a marker of the other profile (made in child mode, found in main): not
# resumed
fl_fresh
fl_pos child snes mario.smc 1772600000 boot >/dev/null
run flBootProf "$PGROOT" "w300,w1500,q" X7FE_NOW="$FLNOW"
fl_ck "a marker of the other profile is not resumed" \
	sh -c "! grep -q 'launching' '$LOG/flBootProf.err'"
# ---- Exit Game clears the running game's position
fl_fresh; fl_game exitm
fl_run flExit "$FLLAUNCH,FN,w500,D,D,D,D,D,D,A,w800,q"
fl_ck "Exit Game clears the game's position" \
	grep -qx 'x7fe: position cleared snes mario.smc' "$LOG/flExit.err"

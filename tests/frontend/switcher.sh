#!/bin/bash
# switcher - the Game Switcher's UI (switcher.c, positions.c, FN on Home):
# FN held on Home opens it over the saved positions; a tap, FN with another
# button (also in the same frame) or FN + VOL do not, nor does the hold
# under the X7DATA repair question; the newest comes first; Left/Right
# move the focus (mirrored in Arabic), B closes it, L1/R1/X/START go
# nowhere, A slides the cartridge out and picks the focused one
# (launch_position is launch.c's), a game gone from the card says so and a
# refused one its own reason; the setting off opens nothing; child mode
# skips a blocked game; at most 12, only the frames on the screen drawn;
# Reduce motion Max still; pictures of different aspects; a corrupt record
# or picture is skipped; and the unit test of positions.c (the key hash,
# the profiles, the strict parsing, the boot marker taken once, the clear,
# no FIFO or link followed). Snapshots SW-*. Sourced by pages.sh
# after the fix4 scripts, or run alone (it then builds and makes its own
# tree).
if [ -z "${PGDIR:-}" ] || ! type run >/dev/null 2>&1; then
	PGDIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
	. "$PGDIR/common.sh"
	mkdir -p "$OUT" "$LOG"
	build_asan
	SW_ALONE=1
fi
SWNOW='2026-03-04 10:11:12'
SWCFG=share/system/x7-settings.cfg
SWPOS=share/system/positions
# FN held on Home: press, wait past the hold time, let go
SW_HOLD='w300,+FN,w900,-FN,w300'

SWBASE=$FE/switcher-base
if [ ! -d "$SWBASE" ]; then
	mktree "$SWBASE"
	chmod -R u+w "$SWBASE"
fi

sw_fresh() {
	rm -rf "$PGROOT" "$PGSHARE"
	cp -a "$SWBASE" "$PGROOT"
	mv "$PGROOT/share" "$PGSHARE" && ln -s "$PGSHARE" "$PGROOT/share"
	mkdir -p "$PGROOT/$SWPOS"
}
sw_cfg() { printf '%s\n' "$@" >>"$PGROOT/$SWCFG"; }

# The profile of the positions sw_key and sw_pos make: main (child mode
# off) unless SW_PROFILE says child (docs/GAME-SWITCHER.md, "Profiles")
SW_PROFILE=main

# sw_key <folder> <entry>: the position's key (FNV-1a 64 of profile "\n"
# folder "\n" entry)
sw_key() {
	python3 -I - "$SW_PROFILE" "$1" "$2" <<'EOF'
import sys
h = 0xcbf29ce484222325
for b in "\n".join(sys.argv[1:4]).encode():
    h = ((h ^ b) * 0x100000001b3) & 0xffffffffffffffff
print("%016x" % h)
EOF
}

# sw_pos <folder> <entry> <saved> [w h]: the record and its picture as
# x7-position writes them, in SW_PROFILE; the key on stdout
sw_pos() {
	python3 -I - "$PGROOT/$SWPOS" "$SW_PROFILE" "$@" <<'EOF'
import struct, sys
d, profile, folder, entry, saved = sys.argv[1:6]
w, h = (int(sys.argv[6]), int(sys.argv[7])) if len(sys.argv) > 7 else (320, 240)
hsh = 0xcbf29ce484222325
for b in (profile + "\n" + folder + "\n" + entry).encode():
    hsh = ((hsh ^ b) * 0x100000001b3) & 0xffffffffffffffff
key = "%016x" % hsh
open(d + "/" + key + ".pos", "w").write(
    "profile=%s\nfolder=%s\nentry=%s\nsaved=%s\n" % (profile, folder, entry, saved))
# a picture with a gradient, so the frame's picture area is not one flat colour
px = b"".join(struct.pack("<H", ((x * 31 // max(w - 1, 1)) << 11) |
                             ((y * 63 // max(h - 1, 1)) << 5) | 0x1F)
             for y in range(h) for x in range(w))
open(d + "/" + key + ".x7th", "wb").write(
    b"X7TH" + struct.pack("<HH", w, h) + px)
print(key)
EOF
}

# sw_sec <dir> [extra lines...]: PIN 0000, child mode on (the shape the
# other tests use)
sw_sec() {
	local dir=$1 salt=00112233445566778899aabbccddeeff hash

	shift
	mkdir -p "$dir"
	hash=$(python3 -I -c 'import hashlib,sys
print(hashlib.pbkdf2_hmac("sha256", b"0000", bytes.fromhex(sys.argv[1]), 1).hex())' "$salt")
	printf 'version=1\npin_len=4\npin_iters=1\npin_salt=%s\npin_hash=%s\nboot_lock=0\nchild=1\n' \
		"$salt" "$hash" >"$dir/security"
	[ $# -gt 0 ] && printf '%s\n' "$@" >>"$dir/security"
	chmod 600 "$dir/security"
}

sw_run() {	# <tag> <tokens> [ENV=VALUE...]
	local tag=$1 toks=$2

	shift 2
	run "$tag" "$PGROOT" "$toks" X7FE_NOW="$SWNOW" "$@"
}
sw_ck() {	# <msg> <command...>
	local m=$1

	shift
	if "$@" >/dev/null 2>&1; then
		echo "ok: $m"
	else
		echo "FAIL: $m"
		fail=1
	fi
}

echo "== SW: positions.c on its own =="
SWU=$X7TEST_WORK/switcher-unit
mkdir -p "$SWU/share/system/positions"
if gcc -O1 -g -fsanitize=address,undefined -std=gnu11 -Wall -Wextra \
	-Wno-unused-parameter -I"$SRC" -o "$SWU/positionstest" \
	"$PGDIR/positionstest.c" 2>"$LOG/sw-unit.log"; then
	X7FE_ROOT="$SWU" ASAN_OPTIONS=detect_leaks=1 "$SWU/positionstest" \
		>"$LOG/sw-unit.out" 2>&1 || { echo "FAIL: positionstest exit"; fail=1; }
	grep -c '^ok:' "$LOG/sw-unit.out" | sed 's/^/position checks ok: /'
	grep '^FAIL' "$LOG/sw-unit.out" && fail=1
	grep -qE 'AddressSanitizer|runtime error' "$LOG/sw-unit.out" &&
		{ echo "FAIL: sanitizer in positionstest"; fail=1; }
	tail -1 "$LOG/sw-unit.out"
else
	echo "FAIL: positionstest build"; cat "$LOG/sw-unit.log"; fail=1
fi

echo "== SW: FN held on Home opens it, newest first, focus, B ==="
sw_fresh
SW_M=$(sw_pos snes mario.smc 1700000000)
SW_Z=$(sw_pos snes zelda.smc 1700000100)
sw_run swOpen "$SW_HOLD,R,w300,L,w300,B,w300,q"
sw_ck "FN held on Home opens the switcher on both positions" \
	grep -qF 'x7fe: switcher open n=2' "$LOG/swOpen.err"
sw_ck "the newest is focused first" \
	grep -qF "x7fe: switcher focus $SW_Z" "$LOG/swOpen.err"
sw_ck "Right moves the focus, Left moves it back" \
	sh -c "test \$(grep -c 'x7fe: switcher focus' '$LOG/swOpen.err') -eq 3 &&
	       grep -qF 'x7fe: switcher focus $SW_M' '$LOG/swOpen.err'"
sw_ck "B closes it" grep -qF 'x7fe: switcher close' "$LOG/swOpen.err"

echo "== SW: a tap of FN, or FN with another button, opens nothing =="
sw_fresh
sw_pos snes mario.smc 1700000000 >/dev/null
sw_run swTap "w300,+FN,w100,-FN,w300,q"
sw_ck "a tap of FN opens nothing" \
	sh -c "! grep -q 'x7fe: switcher' '$LOG/swTap.err'"
sw_run swFnX "w300,+FN,w100,R,w600,-FN,w300,q"
sw_ck "FN with another button opens nothing" \
	sh -c "! grep -q 'x7fe: switcher open' '$LOG/swFnX.err'"
# the other button in the very frame FN goes down (before any tick saw FN)
sw_run swFnRace "w300,+FN,R,w1200,-FN,w300,q"
sw_ck "FN and another button together open nothing" \
	sh -c "! grep -q 'x7fe: switcher open' '$LOG/swFnRace.err'"
# FN + VOL is the brightness: x7-hwmon's pill comes up (the frontend never
# sees VOL itself)
printf 'seq=5\nkind=brightness\npercent=30\n' >"$PGROOT/run/x7-overlay.state"
sw_run swFnVol "w300,+FN,w150,Woverlay=seq=6;kind=brightness;percent=40,w900,-FN,w300,q"
sw_ck "FN held for the brightness (FN + VOL) opens nothing" \
	sh -c "! grep -q 'x7fe: switcher open' '$LOG/swFnVol.err'"

echo "== SW: A picks the focused one =="
sw_fresh
sw_pos snes mario.smc 1700000000 >/dev/null
# the stand-in emulator logs what the frontend sends it (LOAD_STATE_SLOT)
sw_run swPick "$SW_HOLD,A,w250,sSW-pick,w3000,!term,w1200,q" \
	X7FE_FAKE_GAME="exec python3 -I $PGDIR/igaux/secemu.py $PGROOT /share/saves/snes/mario.state%d"
sw_ck "A picks the focused game" \
	grep -qF 'x7fe: switcher pick snes|mario.smc' "$LOG/swPick.err"
sw_ck "the cartridge slides out of the picture first (drawn, then a snapshot mid-pick)" \
	sh -c "c=\$(grep -n 'x7fe: switcher cart ' '$LOG/swPick.err' | cut -d: -f1)
	       s=\$(grep -n 'x7fe: snapshot SW-pick missing=0' '$LOG/swPick.err' | cut -d: -f1)
	       p=\$(grep -n 'x7fe: switcher pick' '$LOG/swPick.err' | cut -d: -f1)
	       [ -n \"\$c\" ] && [ -n \"\$s\" ] && [ -n \"\$p\" ] &&
	       [ \"\$c\" -lt \"\$s\" ] && [ \"\$s\" -lt \"\$p\" ]"
sw_ck "then launch_position starts the game at its position (slot 99)" \
	sh -c "grep -q '^start' '$PGROOT/run/game.log' &&
	       grep -qF 'command: LOAD_STATE_SLOT 99' '$PGROOT/run/game.log'"

echo "== SW: a position whose game left the card =="
sw_fresh
sw_pos snes gone.smc 1700000000 >/dev/null
sw_run swGone "$SW_HOLD,A,w900,sSW-gone,q"
sw_ck "it is listed, picked, and Home says the game is gone" \
	sh -c "grep -qF 'x7fe: switcher pick snes|gone.smc' '$LOG/swGone.err' &&
	       grep -qF 'x7fe: toast This game is no longer on the card' '$LOG/swGone.err' &&
	       test ! -e '$PGROOT/run/game.log'"

echo "== SW: a listed game the launch refuses says its own reason =="
sw_fresh
# an arcade set no core knows: listed, never started (views_game_why)
printf 'zip3' >"$PGROOT/share/roms/fbneo/nosuchset.zip"
sw_pos fbneo nosuchset.zip 1700000000 >/dev/null
sw_run swRefused "$SW_HOLD,A,w900,q"
sw_ck "the launch's own reason shows, not \"no longer on the card\"" \
	sh -c "grep -qF 'x7fe: switcher pick fbneo|nosuchset.zip' '$LOG/swRefused.err' &&
	       grep -q 'x7fe: toast ' '$LOG/swRefused.err' &&
	       ! grep -qF 'no longer on the card' '$LOG/swRefused.err' &&
	       test ! -e '$PGROOT/run/game.log'"

echo "== SW: not over the X7DATA repair question =="
sw_fresh
sw_pos snes mario.smc 1700000000 >/dev/null
: >"$PGROOT/run/x7-data.dirty"
# the hold under the question, then B ("not now") and the hold again
sw_run swRepair "$SW_HOLD,w300,sSW-repair,B,w600,$SW_HOLD,w300,q"
sw_ck "FN held under the repair question opens nothing; once it is answered it does" \
	sh -c "s=\$(grep -n 'x7fe: snapshot SW-repair' '$LOG/swRepair.err' | cut -d: -f1)
	       o=\$(grep -n 'x7fe: switcher open' '$LOG/swRepair.err' | head -1 | cut -d: -f1)
	       [ -n \"\$s\" ] && [ -n \"\$o\" ] && [ \"\$s\" -lt \"\$o\" ]"

echo "== SW: while open it owns every button =="
sw_fresh
sw_pos snes mario.smc 1700000000 >/dev/null
sw_pos snes zelda.smc 1700000100 >/dev/null
sw_run swTabs "$SW_HOLD,R1,w600,L1,w600,X,w300,ST,w300,B,w300,q"
sw_ck "L1, R1, X and START go nowhere: no tab, page or panel under it, B closes" \
	sh -c "o=\$(grep -n 'x7fe: switcher open' '$LOG/swTabs.err' | cut -d: -f1)
	       c=\$(grep -n 'x7fe: switcher close' '$LOG/swTabs.err' | cut -d: -f1)
	       [ -n \"\$o\" ] && [ -n \"\$c\" ] &&
	       ! sed -n \"\${o},\${c}p\" '$LOG/swTabs.err' | grep -q 'x7fe: t=.* state '"

echo "== SW: right to left (Arabic) =="
sw_fresh
SW_M=$(sw_pos snes mario.smc 1700000000)
SW_Z=$(sw_pos snes zelda.smc 1700000100)
sw_cfg language=ar
sw_run swRtl "$SW_HOLD,R,w300,L,w300,sSW-rtl,B,w300,q"
sw_ck "Arabic: the next one is to the left (Right does nothing at the first)" \
	sh -c "test \$(grep -c 'x7fe: switcher focus' '$LOG/swRtl.err') -eq 2 &&
	       grep -qF 'x7fe: switcher focus $SW_M' '$LOG/swRtl.err' &&
	       grep -q 'x7fe: snapshot SW-rtl missing=0' '$LOG/swRtl.err'"

echo "== SW: at most POS_MAX (12) positions, only the visible frames drawn =="
sw_fresh
for i in $(seq 10 23); do
	sw_pos snes "game$i.smc" "17000000$i" 16 16 >/dev/null
done
sw_run swMany "$SW_HOLD,w300,R,R,R,w600,q" X7FE_SWITCHER_TRACE=1
sw_ck "14 positions: the 12 newest open" \
	grep -qF 'x7fe: switcher open n=12' "$LOG/swMany.err"
sw_ck "only the frames on the screen are drawn: 3 at rest, 4 at most in a move" \
	sh -c "grep -q 'x7fe: switcher lo rows .* frames=' '$LOG/swMany.err' &&
	       ! grep -qE 'x7fe: switcher lo rows .* frames=([5-9]|[1-9][0-9])' '$LOG/swMany.err' &&
	       grep 'x7fe: switcher lo rows' '$LOG/swMany.err' | tail -1 |
	       grep -qE 'frames=[1-3]\$'"

echo "== SW: the setting off =="
sw_fresh
sw_pos snes mario.smc 1700000000 >/dev/null
sw_cfg game_switcher=0
sw_run swOff "$SW_HOLD,q"
sw_ck "game_switcher off: nothing opens" \
	sh -c "! grep -q 'x7fe: switcher' '$LOG/swOff.err'"

echo "== SW: child mode skips a blocked game =="
sw_fresh
# child mode's positions are the child profile's; main's (sonic, the
# newest) is not this profile's state and is not offered
sw_pos snes sonic.smc 1700000500 >/dev/null
SW_PROFILE=child
SW_M=$(sw_pos snes mario.smc 1700000000)
SW_Z=$(sw_pos snes zelda.smc 1700000100)
SW_PROFILE=main
sw_sec "$PGROOT/swsec" block_game=snes/mario.smc
sw_run swChild "$SW_HOLD,q" X7FE_SEC_DIR="$PGROOT/swsec"
sw_ck "a blocked game's position is skipped, main's is not listed" \
	grep -qF 'x7fe: switcher open n=1' "$LOG/swChild.err"
sw_ck "the allowed one is focused" \
	grep -qF "x7fe: switcher focus $SW_Z" "$LOG/swChild.err"
sw_ck "the blocked one is never focused" \
	sh -c "! grep -qF 'x7fe: switcher focus $SW_M' '$LOG/swChild.err'"

echo "== SW: pictures of different aspects =="
sw_fresh
sw_pos snes mario.smc 1700000000 320 213 >/dev/null
sw_pos snes zelda.smc 1700000100 266 240 >/dev/null
sw_pos psx "Chrono Cross" 1700000200 16 16 >/dev/null
sw_run swAspects "$SW_HOLD,w200,sSW-aspects,R,w300,sSW-aspects2,q"
sw_ck "three pictures of different aspects open" \
	grep -qF 'x7fe: switcher open n=3' "$LOG/swAspects.err"
sw_ck "each keeps its own size" \
	sh -c "grep -q 'x7fe: switcher pic .* 320x213' '$LOG/swAspects.err' &&
	       grep -q 'x7fe: switcher pic .* 266x240' '$LOG/swAspects.err' &&
	       grep -q 'x7fe: switcher pic .* 16x16' '$LOG/swAspects.err'"
sw_ck "the frames were drawn (a snapshot, no glyph missing)" \
	sh -c "grep -q 'x7fe: snapshot SW-aspects missing=0' '$LOG/swAspects.err' &&
	       test -s '$OUT/SW-aspects.ppm'"
sw_ck "frame3d's frame takes each picture's aspect (3:2, 10:9, 1:1)" \
	sh -c "grep -q 'x7fe: switcher frame .* 3d aspect=1.502' '$LOG/swAspects.err' &&
	       grep -q 'x7fe: switcher frame .* 3d aspect=1.108' '$LOG/swAspects.err' &&
	       grep -q 'x7fe: switcher frame .* 3d aspect=1.000' '$LOG/swAspects.err'"

echo "== SW: the flat frame when the model is missing =="
sw_fresh
sw_pos snes mario.smc 1700000000 >/dev/null
rm -f "$PGROOT/usr/share/x7game/frontend/models/switcher/frame.x7p"
sw_run swFlat "$SW_HOLD,w200,sSW-flat,q"
sw_ck "without the frame model the switcher still opens" \
	grep -qF 'x7fe: switcher open n=1' "$LOG/swFlat.err"
sw_ck "and draws its flat frames (a snapshot, no glyph missing)" \
	sh -c "grep -q 'x7fe: snapshot SW-flat missing=0' '$LOG/swFlat.err' &&
	       test -s '$OUT/SW-flat.ppm' &&
	       grep -q 'x7fe: switcher frame .* flat aspect=1.333' '$LOG/swFlat.err'"

echo "== SW: Reduce motion Max =="
sw_fresh
SW_M=$(sw_pos snes mario.smc 1700000000)
SW_Z=$(sw_pos snes zelda.smc 1700000100)
sw_cfg reduce_motion=2
sw_run swMax "$SW_HOLD,R,w200,sSW-max,w1500,sSW-max-end,q" X7FE_SWITCHER_TRACE=1
sw_ck "Max: it opens and the focus still moves" \
	sh -c "grep -qF 'x7fe: switcher open n=2' '$LOG/swMax.err' &&
	       grep -qF 'x7fe: switcher focus $SW_M' '$LOG/swMax.err'"
sw_ck "Max: a snapshot is drawn" test -s "$OUT/SW-max.ppm"
sw_ck "Max: nothing floats or slides - still for 1.5 s, the frames are not drawn again" \
	sh -c "sed -n '/snapshot SW-max /,/snapshot SW-max-end/p' '$LOG/swMax.err' |
	       grep -c 'x7fe: switcher lo rows' | { read n; [ \"\$n\" -le 1 ]; }"
# a toast over the still switcher: frames that redraw only the toast's rows
# (the title's, not the frame's) must draw the name and "... ago" where
# they were, not a few pixels off (the title rows the same before and after)
sw_run swToast "$SW_HOLD,w600,sSW-toast-before,T=Saved,w300,sSW-toast-up,w4000,sSW-toast-after,q"
sw_ck "a toast over the title leaves the title where it was" \
	python3 -I - "$OUT/SW-toast-before.ppm" "$OUT/SW-toast-up.ppm" "$OUT/SW-toast-after.ppm" <<'EOF'
import sys
def rows(p):
    d = open(p, 'rb').read()
    parts = d.split(b'\n', 3)
    w, h = map(int, parts[1].split())
    return [parts[3][y * w * 3:(y + 1) * w * 3] for y in range(h)]
a, up, b = rows(sys.argv[1]), rows(sys.argv[2]), rows(sys.argv[3])
# the title's rows (under the focused frame, above the hints): the toast
# was up over some of them, and they are back as they were
title = range(300, 440)
assert any(a[y] != up[y] for y in title), 'the toast never covered the title rows'
assert all(a[y] == b[y] for y in title), 'the title moved'
EOF
# the same still second without Reduce motion: the floating redraws them
sw_fresh
sw_pos snes mario.smc 1700000000 >/dev/null
sw_pos snes zelda.smc 1700000100 >/dev/null
sw_run swFloat "$SW_HOLD,w500,sSW-float,w1500,sSW-float-end,q" X7FE_SWITCHER_TRACE=1
sw_ck "(and without it they float: drawn again and again)" \
	sh -c "sed -n '/snapshot SW-float /,/snapshot SW-float-end/p' '$LOG/swFloat.err' |
	       grep -c 'x7fe: switcher lo rows' | { read n; [ \"\$n\" -ge 20 ]; }"

echo "== SW: a corrupt record or picture is skipped =="
sw_fresh
SW_M=$(sw_pos snes mario.smc 1700000000)
SW_S=$(sw_pos snes sonic.smc 1700000100)
SW_Z=$(sw_pos snes zelda.smc 1700000200)
printf 'folder=snes\nentry=bogus.smc\nnope\n' \
	>"$PGROOT/$SWPOS/$(sw_key snes bogus.smc).pos"
printf 'NOPE' >"$PGROOT/$SWPOS/$SW_S.x7th"
python3 -I - "$PGROOT/$SWPOS/$SW_Z.x7th" <<'EOF'
import struct, sys
# over the bound: 321 wide
w, h = 321, 240
px = struct.pack("<H", 0x1234) * (w * h)
open(sys.argv[1], "wb").write(b"X7TH" + struct.pack("<HH", w, h) + px)
EOF
# a picture whose size is right for its header but short by one pixel,
# and one a pixel too long (frame3d trusts pw * ph pixels)
SW_T=$(sw_pos snes game1.smc 1700000300)
SW_L=$(sw_pos snes game2.smc 1700000400)
python3 -I - "$PGROOT/$SWPOS/$SW_T.x7th" "$PGROOT/$SWPOS/$SW_L.x7th" <<'EOF'
import struct, sys
w, h = 64, 48
hdr = b"X7TH" + struct.pack("<HH", w, h)
open(sys.argv[1], "wb").write(hdr + b"\x11\x22" * (w * h - 1))
open(sys.argv[2], "wb").write(hdr + b"\x11\x22" * (w * h + 1))
EOF
sw_run swBad "$SW_HOLD,q"
sw_ck "only the good position opens (a bad record, a bad picture, one over 320 wide, one short and one long for its size)" \
	grep -qF 'x7fe: switcher open n=1' "$LOG/swBad.err"

if [ -n "${SW_ALONE:-}" ]; then
	echo "== switcher: $([ "$fail" -eq 0 ] && echo PASS || echo FAIL) =="
	exit "$fail"
fi

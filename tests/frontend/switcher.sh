#!/bin/bash
# switcher - the Game Switcher's UI (switcher.c, positions.c, FN on Home):
# FN held on Home opens it over the saved positions; a tap, FN with another
# button (also in the same frame) or FN + VOL do not, nor does the hold
# under the X7DATA repair question; the newest comes first; Left/Right
# move the focus (mirrored in Arabic), B closes it, L1/R1/X/START go
# nowhere, A pops the cartridge out of its picture and picks the focused one
# (launch_position is launch.c's), a game gone from the card says so and a
# refused one its own reason; the setting off opens nothing; child mode
# skips a blocked game; at most as many as the setting says, only the frames
# on the screen drawn, only the pictures near the focus in memory and a game
# looked up when the focus is near it; Reduce motion Max still; pictures of
# different aspects; a corrupt record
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

# one line for the position's record, picture, state and in-game save
sw_files_sum() {	# <key> <saves-relative-state> <saves-relative-save>
	sha256sum "$PGROOT/$SWPOS/$1.pos" "$PGROOT/$SWPOS/$1.x7th" \
		"$PGROOT/share/saves/$2" "$PGROOT/share/saves/$3" |
		sed "s|$PGROOT/||"
}

echo "== SW: positions.c on its own =="
SWU=$X7TEST_WORK/switcher-unit
mkdir -p "$SWU/share/system/positions"
if gcc -O1 -g -fsanitize=address,undefined -std=gnu11 -Wall -Wextra \
	-Wno-unused-parameter -I"$SRC" -I"$X7_COMMON_DIR" -o "$SWU/positionstest" \
	"$PGDIR/positionstest.c" 2>"$LOG/sw-unit.log"; then
	X7FE_ROOT="$SWU" X7_POS_GOLDEN="$REPO/tests/positions" \
	ASAN_OPTIONS=detect_leaks=1 "$SWU/positionstest" \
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
sw_run swPick "$SW_HOLD,w200,sSW-pick0,A,w60,sSW-pick,w250,sSW-pick2,w3000,!term,w1200,q" \
	X7FE_SWITCHER_TRACE=1 \
	X7FE_FAKE_GAME="exec python3 -I $PGDIR/igaux/secemu.py $PGROOT /share/saves/snes/mario.state%d"
sw_ck "A picks the focused game" \
	grep -qF 'x7fe: switcher pick snes|mario.smc' "$LOG/swPick.err"
sw_ck "the cartridge pops out from behind the picture: behind it from the pick's first frame, then in front, then the pick" \
	python3 -I - "$LOG/swPick.err" <<'EOF'
import sys
lines = open(sys.argv[1]).read().splitlines()
# A's sound is the second opening (the first: the switcher's own)
a = [i for i, l in enumerate(lines) if 'sfx open-' in l][1]
b = next(i for i, l in enumerate(lines) if 'switcher cart' in l and l.endswith(' behind'))
f = next(i for i, l in enumerate(lines) if 'switcher cart' in l and l.endswith(' front'))
p = next(i for i, l in enumerate(lines) if 'switcher pick' in l)
assert a < b < f < p, (a, b, f, p)
# no frame of the pick was drawn without it
assert not any('switcher lo rows' in l for l in lines[a:b]), lines[a:b]
EOF
# where and how big, frame by frame (the trace): it starts on the middle of
# the opening, smaller than it, hops up (well over its end place) and comes
# down to stop exactly on its end, growing all the way
sw_ck "the hop: from behind the opening's middle, up over the frame, down to the end pose" \
	python3 -I - "$LOG/swPick.err" <<'EOF'
import re, sys
t = open(sys.argv[1]).read()
f = [tuple(float(v) for v in m.groups()) for m in re.finditer(
    r'switcher cart at x=([\d.-]+) y=([\d.-]+) s=([\d.]+) h=(-?\d+) '
    r'opening x=([\d.-]+) y=([\d.-]+) h=([\d.]+)', t)]
e = re.search(r'switcher cart end x=([\d.-]+) y=([\d.-]+) s=([\d.]+)', t)
assert len(f) >= 5 and e, (len(f), e)
ex, ey, es = (float(v) for v in e.groups())
x, y, s, h, ox, oy, oh = f[0]
# in the frame at first: no taller than the opening, on its middle
assert h <= oh and abs(x - ox) <= 10, f[0]
ys = [v[1] for v in f]
assert min(ys) <= ey - 25, ('no hop up', min(ys), ey)
k = ys.index(min(ys))
assert 0 < k < len(ys) - 1, ('the hop is not on the way', k, len(ys))
assert all(b >= a - 0.5 for a, b in zip(ys[k:], ys[k + 1:])), ('it does not come down', ys[k:])
sc = [v[2] for v in f]
assert all(b >= a - 1e-3 for a, b in zip(sc, sc[1:])), ('it shrank on the way', sc)
assert abs(f[-1][0] - ex) <= 0.5 and abs(f[-1][1] - ey) <= 0.5 and abs(sc[-1] - es) <= 0.005, (f[-1], e.groups())
EOF
# the pixels say the same: just after A the opening's middle is still the
# picture (its gradient: far from grey), the cartridge behind it; later the
# cartridge (grey plastic) stands in the middle of the screen, the frames
# gone from there
sw_ck "the pixels: the picture covers the cartridge first, the cartridge stands in front later" \
	python3 -I - "$OUT/SW-pick0.ppm" "$OUT/SW-pick.ppm" "$OUT/SW-pick2.ppm" <<'EOF'
import sys
def img(p):
    d = open(p, 'rb').read()
    parts = d.split(b'\n', 3)
    w, h = map(int, parts[1].split())
    return w, parts[3]
def spread(p, cx, cy):
    w, px = img(p)
    s = 0
    for y in range(cy - 2, cy + 3):
        for x in range(cx - 2, cx + 3):
            r, g, b = px[(y * w + x) * 3:(y * w + x) * 3 + 3]
            s += max(r, g, b) - min(r, g, b)
    return s / 25
def grey(p, x0, y0, x1, y1):
    w, px = img(p)
    n = 0
    for y in range(y0, y1):
        for x in range(x0, x1):
            r, g, b = px[(y * w + x) * 3:(y * w + x) * 3 + 3]
            n += max(r, g, b) - min(r, g, b) < 30 and 60 < (r + g + b) // 3 < 220
    return n / ((x1 - x0) * (y1 - y0))
before, early, late = sys.argv[1:4]
assert spread(before, 320, 236) > 60, ('the picture is not in the opening before A',)
assert spread(early, 320, 236) > 60, ('the middle of the opening is not the picture early on',
                                      spread(early, 320, 236))
g = grey(late, 300, 160, 340, 340)
assert g > 0.3, ('the cartridge is not in front later on', g)
EOF
sw_ck "the launch lifts that one cartridge alone (step 1: no neighbours appear)" \
	grep -qF 'x7fe: stage step1 items=1 switcher=1' "$LOG/swPick.err"
sw_ck "the frames drop off the bottom meanwhile (the focused frame's top goes down, off the screen)" \
	python3 -I - "$LOG/swPick.err" <<'EOF'
import re, sys
lines = open(sys.argv[1]).read().splitlines()
a = next(i for i, l in enumerate(lines) if 'switcher cart' in l and l.endswith(' behind'))
p = next(i for i, l in enumerate(lines) if 'switcher pick' in l)
tops = [int(m.group(1)) for l in lines[a:p]
        for m in [re.search(r'switcher lo rows .* focustop=(-?\d+)', l)] if m]
assert len(tops) >= 5, tops
assert all(y1 >= y0 - 8 for y0, y1 in zip(tops, tops[1:])), tops   # the bob: a few px
assert tops[-1] >= 240 and tops[-1] - tops[0] > 150, tops
EOF
sw_ck "the slide ends exactly where the launch starts (the Game page's centred cartridge)" \
	python3 -I - "$LOG/swPick.err" <<'EOF'
import re, sys
t = open(sys.argv[1]).read()
e = re.search(r'switcher cart end x=([\d.-]+) y=([\d.-]+) s=([\d.]+)', t)
s = re.search(r'stage cart start x=([\d.-]+) y=([\d.-]+) s=([\d.]+) t=([\d.]+)', t)
assert e and s, (e, s)
e = [float(v) for v in e.groups()]
s = [float(v) for v in s.groups()]
# the launch's first frame is a frame or so into its lift-off (scenes.h:
# the cartridge rises by OUT_Y = -200 lo px * ease_in(t / L_TXT 0.35)):
# where it is then is where the slide ended, moved by that much only
assert s[3] <= 0.08, s
lift = -200.0 * min(1.0, s[3] / 0.35) ** 2
assert abs(e[0] - s[0]) <= 0.5 and abs(e[1] + lift - s[1]) <= 1.0 and abs(e[2] - s[2]) <= 0.005, (e, s, lift)
EOF
sw_ck "its sounds: the opening (A), then the launch's own slide and click" \
	sh -c "sed -n '/switcher cart .* behind/,\$p' '$LOG/swPick.err' | grep -q 'sfx slide-' &&
	       sed -n '/switcher cart .* behind/,\$p' '$LOG/swPick.err' | grep -q 'sfx click-' &&
	       sed -n '1,/switcher cart .* behind/p' '$LOG/swPick.err' |
	       grep -c 'sfx open-' | { read n; [ \"\$n\" -eq 2 ]; }"
sw_ck "then launch_position starts the game at its position (slot 99)" \
	sh -c "grep -q '^start' '$PGROOT/run/game.log' &&
	       grep -qF 'command: LOAD_STATE_SLOT 99' '$PGROOT/run/game.log'"

echo "== SW: a tall picture: the cartridge stays within its opening =="
sw_fresh
# a square-pixel game (a CPS2 set, not the Neo Geo core): SNES is framed 4:3
sw_pos fbneo sf2ce.zip 1700000000 120 240 >/dev/null
sw_run swPickTall "$SW_HOLD,A,w2000,q" X7FE_SWITCHER_TRACE=1
sw_ck "a 1:2 picture: the cartridge starts no wider and no taller than the opening (hidden behind it)" \
	python3 -I - "$LOG/swPickTall.err" <<'EOF'
import re, sys
m = re.search(r'switcher cart at x=[\d.-]+ y=[\d.-]+ s=[\d.]+ h=(-?\d+) '
              r'opening x=[\d.-]+ y=[\d.-]+ h=([\d.]+) cw=(-?\d+) ow=([\d.]+)',
              open(sys.argv[1]).read())
assert m, 'no trace'
h, oh, cw, ow = (float(v) for v in m.groups())
assert ow < oh and cw <= ow + 1 and h <= oh + 1, (h, oh, cw, ow)
EOF

echo "== SW: the sounds: the UI's own, in its way =="
sw_fresh
sw_pos snes mario.smc 1700000000 >/dev/null
sw_pos snes zelda.smc 1700000100 >/dev/null
sw_run swSfx "$SW_HOLD,R,w200,R,w200,L,w200,B,w400,q"
sw_ck "open, move, the end of the row, move, back - one sound each" \
	sh -c "grep -o 'sfx [a-z]*-[a-z]* vol=' '$LOG/swSfx.err' |
	       sed 's/sfx \([a-z]*\)-.*/\1/' | tr '\n' ' ' |
	       grep -qx 'open move bump move back '"
sw_ck "B closes it as the dialogs open: 150 ms, then Home" \
	sh -c "grep -qF 'x7fe: switcher close' '$LOG/swSfx.err'"
# part-way through the close the title and the hints are fainter: their
# darkest ink is lighter than before B
sw_run swClose "$SW_HOLD,w400,sSW-close-before,B,w96,sSW-close-mid,w400,q" \
	X7FE_SWITCHER_TRACE=1
sw_ck "the title and the hints fade with the frames as it closes (rising to 32/32, then Home)" \
	python3 -I - "$LOG/swClose.err" <<'EOF'
import re, sys
t = open(sys.argv[1]).read()
c = t.index('x7fe: switcher close')
a = [int(v) for v in re.findall(r'switcher fade a=(\d+)/32', t[:c])]
assert len(a) >= 3 and a == sorted(a) and a[-1] >= 16, a
EOF
sw_ck "(and the pixels: the hints are fainter part-way through)" \
	python3 -I - "$OUT/SW-close-before.ppm" "$OUT/SW-close-mid.ppm" <<'EOF'
import sys
def darkest(p, y0, y1, x0, x1):
    d = open(p, 'rb').read()
    parts = d.split(b'\n', 3)
    w = int(parts[1].split()[0])
    px = parts[3]
    m = 255
    for y in range(y0, y1):
        for x in range(x0, x1):
            r, g, b = px[(y * w + x) * 3:(y * w + x) * 3 + 3]
            m = min(m, (r * 30 + g * 59 + b * 11) // 100)
    return m
# the hints' band holds only them on the page colour (the title's band is
# faded by the same code, but the frames sink through it as they close)
before = darkest(sys.argv[1], 446, 474, 280, 640)
mid = darkest(sys.argv[2], 446, 474, 280, 640)
assert mid >= before + 10, (before, mid)
EOF
sw_fresh
sw_pos snes mario.smc 1700000000 >/dev/null
sw_pos snes zelda.smc 1700000100 >/dev/null
sw_cfg sfx_volume=0
sw_run swSfxOff "$SW_HOLD,R,w200,R,w200,B,w400,q"
sw_ck "with the UI sounds off (Settings > Sound) it plays none" \
	sh -c "grep -qF 'x7fe: switcher open n=2' '$LOG/swSfxOff.err' &&
	       ! grep -q 'sfx [a-z]*-[a-z]* vol=' '$LOG/swSfxOff.err'"

echo "== SW: Y removes the focused one, after asking =="
sw_fresh
SW_M=$(sw_pos snes mario.smc 1700000000)
SW_S=$(sw_pos snes sonic.smc 1700000100)
SW_Z=$(sw_pos snes zelda.smc 1700000200)
# zelda, sonic, mario: Right to sonic; Y, Cancel (the focus starts on it);
# Y again, Right to REMOVE, A
sw_run swRemove "$SW_HOLD,R,w200,Y,w400,sSW-remove-ask,A,w300,Y,w300,R,w200,A,w200,sSW-remove-gap,w500,sSW-remove-after,B,w400,q" \
	X7FE_SWITCHER_TRACE=1
sw_ck "Y asks first, in the house dialog, Cancel focused (nothing removed by Cancel)" \
	sh -c "grep -qF 'x7fe: switcher ask remove $SW_S' '$LOG/swRemove.err' &&
	       grep -q 'x7fe: dialog title=\[Remove sonic from the Game Switcher?\].*buttons=\[CANCEL\]\[REMOVE\] focus=0' '$LOG/swRemove.err' &&
	       test \$(grep -c 'x7fe: switcher ask remove' '$LOG/swRemove.err') -eq 2 &&
	       test \$(grep -c 'x7fe: switcher remove ' '$LOG/swRemove.err') -eq 1"
sw_ck "REMOVE takes the record and the picture; the others stay" \
	sh -c "grep -qF 'x7fe: switcher remove $SW_S snes|sonic.smc' '$LOG/swRemove.err' &&
	       test ! -e '$PGROOT/$SWPOS/$SW_S.pos' && test ! -e '$PGROOT/$SWPOS/$SW_S.x7th' &&
	       test -e '$PGROOT/$SWPOS/$SW_M.pos' && test -e '$PGROOT/$SWPOS/$SW_Z.pos'"
sw_ck "the next one takes the focus and slides into the gap (drawn moving, then still)" \
	sh -c "sed -n '/switcher remove /,\$p' '$LOG/swRemove.err' | grep -qF 'x7fe: switcher focus $SW_M' &&
	       test -s '$OUT/SW-remove-gap.ppm' && test -s '$OUT/SW-remove-after.ppm' &&
	       ! cmp -s '$OUT/SW-remove-gap.ppm' '$OUT/SW-remove-after.ppm'"
sw_ck "the Y hint is there (REMOVE), the dialog's sounds are a dialog's" \
	sh -c "grep -q 'x7fe: snapshot SW-remove-ask missing=0' '$LOG/swRemove.err' &&
	       sed -n '/ask remove/,/switcher remove /p' '$LOG/swRemove.err' | grep -q 'sfx open-' &&
	       sed -n '/ask remove/,/switcher remove /p' '$LOG/swRemove.err' | grep -q 'sfx move-'"
sw_fresh
SW_M=$(sw_pos snes mario.smc 1700000000)
sw_run swRemoveLast "$SW_HOLD,Y,w300,R,w200,A,w400,q"
sw_ck "removing the last one closes the switcher (Home)" \
	sh -c "grep -qF 'x7fe: switcher remove $SW_M' '$LOG/swRemoveLast.err' &&
	       grep -qF 'x7fe: switcher close' '$LOG/swRemoveLast.err' &&
	       test ! -e '$PGROOT/$SWPOS/$SW_M.pos'"
sw_fresh
SW_PROFILE=child
SW_Z=$(sw_pos snes zelda.smc 1700000100)
SW_PROFILE=main
sw_sec "$PGROOT/swsec"
# Y alone (and the dialog's own keys, were one up): nothing else pressed
sw_run swRemoveChild "$SW_HOLD,Y,w400,sSW-remove-child,q" X7FE_SEC_DIR="$PGROOT/swsec"
sw_ck "child mode: Y does nothing (no dialog, no removal), the position stays" \
	sh -c "grep -qF 'x7fe: switcher open n=1' '$LOG/swRemoveChild.err' &&
	       ! grep -q 'x7fe: switcher ask remove' '$LOG/swRemoveChild.err' &&
	       ! grep -q 'x7fe: dialog title=' '$LOG/swRemoveChild.err' &&
	       ! grep -q 'x7fe: switcher remove' '$LOG/swRemoveChild.err' &&
	       ! grep -q 'x7fe: switcher pick' '$LOG/swRemoveChild.err' &&
	       test -e '$PGROOT/$SWPOS/$SW_Z.pos'"
# the card refuses the removal (the positions folder read-only): the entry
# stays, on the screen and on the card, and the UI says no
sw_fresh
SW_M=$(sw_pos snes mario.smc 1700000000)
SW_Z=$(sw_pos snes zelda.smc 1700000100)
chmod a-w "$PGROOT/$SWPOS"
sw_run swRemoveRo "$SW_HOLD,Y,w300,R,w200,A,w400,R,w200,q"
chmod u+w "$PGROOT/$SWPOS"
sw_ck "a refused removal keeps the entry: no gap, the end-of-the-line sound, \"Could not delete zelda\"" \
	sh -c "grep -qF 'x7fe: switcher remove failed $SW_Z' '$LOG/swRemoveRo.err' &&
	       ! grep -qF 'x7fe: switcher remove $SW_Z' '$LOG/swRemoveRo.err' &&
	       grep -qF 'x7fe: toast Could not delete zelda' '$LOG/swRemoveRo.err' &&
	       sed -n '/ask remove/,/remove failed/p' '$LOG/swRemoveRo.err' | grep -q 'sfx bump-' &&
	       sed -n '/remove failed/,\$p' '$LOG/swRemoveRo.err' | grep -qF 'x7fe: switcher focus $SW_M' &&
	       test -e '$PGROOT/$SWPOS/$SW_Z.pos' && test -e '$PGROOT/$SWPOS/$SW_Z.x7th'"

echo "== SW: the pick with Reduce motion: Mild shorter, Max none =="
sw_fresh
sw_pos snes mario.smc 1700000000 >/dev/null
sw_cfg reduce_motion=1
sw_run swPickMild "$SW_HOLD,A,w2000,q" X7FE_SWITCHER_TRACE=1
sw_fresh
sw_pos snes mario.smc 1700000000 >/dev/null
sw_cfg reduce_motion=2
sw_run swPickMax "$SW_HOLD,A,w2000,q" X7FE_SWITCHER_TRACE=1
sw_ck "Mild: the cartridge still comes out, in about half the frames" \
	sh -c "m=\$(sed -n '/switcher cart .* behind/,/switcher pick/p' '$LOG/swPickMild.err' | grep -c 'switcher lo rows')
	       o=\$(sed -n '/switcher cart .* behind/,/switcher pick/p' '$LOG/swPick.err' | grep -c 'switcher lo rows')
	       [ \"\$m\" -ge 3 ] && [ \$((m * 10)) -le \$((o * 7)) ]"
sw_ck "Max: no slide, straight to the launch" \
	sh -c "grep -qF 'x7fe: switcher pick snes|mario.smc' '$LOG/swPickMax.err' &&
	       ! grep -q 'x7fe: switcher cart' '$LOG/swPickMax.err'"

echo "== SW: a position whose game left the card =="
sw_fresh
sw_pos snes gone.smc 1700000000 >/dev/null
sw_run swGone "$SW_HOLD,A,w900,sSW-gone,q"
sw_ck "it is listed; A says at once the game is gone (no slide), the switcher stays" \
	sh -c "grep -qF 'x7fe: switcher pick refused snes|gone.smc' '$LOG/swGone.err' &&
	       grep -qF 'x7fe: toast This game is no longer on the card' '$LOG/swGone.err' &&
	       sed -n '/switcher open/,/pick refused/p' '$LOG/swGone.err' | grep -q 'sfx bump-' &&
	       ! grep -q 'x7fe: switcher cart' '$LOG/swGone.err' &&
	       ! grep -q 'x7fe: switcher close' '$LOG/swGone.err' &&
	       test ! -e '$PGROOT/run/game.log'"

echo "== SW: a listed game the launch refuses says its own reason =="
sw_fresh
# an arcade set no core knows: listed, never started (views_game_why)
printf 'zip3' >"$PGROOT/share/roms/fbneo/nosuchset.zip"
sw_pos fbneo nosuchset.zip 1700000000 >/dev/null
sw_run swRefused "$SW_HOLD,A,w900,q"
sw_ck "its own reason at once, not \"no longer on the card\", and no slide first" \
	sh -c "grep -qF 'x7fe: switcher pick refused fbneo|nosuchset.zip' '$LOG/swRefused.err' &&
	       grep -qF 'x7fe: toast Not supported on this console' '$LOG/swRefused.err' &&
	       ! grep -qF 'no longer on the card' '$LOG/swRefused.err' &&
	       sed -n '/switcher open/,/pick refused/p' '$LOG/swRefused.err' | grep -q 'sfx bump-' &&
	       ! grep -q 'x7fe: switcher cart' '$LOG/swRefused.err' &&
	       test ! -e '$PGROOT/run/game.log'"

# a set in a folder, after its system was open at the top: the reason (and the
# grey) of the top list's game in the same place is not this one's
printf 'zip3' >"$PGROOT/share/roms/fbneo/nosuchset.zip"
mkdir -p "$PGROOT/share/roms/fbneo/Cat"
mv "$PGROOT/share/roms/fbneo/mslug.zip" "$PGROOT/share/roms/fbneo/sf2ce.zip" \
	"$PGROOT/share/roms/fbneo/Cat/"
rm -rf "$PGROOT/$SWPOS"; mkdir -p "$PGROOT/$SWPOS"
sw_pos fbneo Cat/sf2ce.zip 1700000000 >/dev/null
printf 'system=fbneo\n' >"$PGROOT/share/system/frontend.state"
sw_run swFolder "w300,A,w900,B,w900,${SW_HOLD#w300,},A,w900,q"
sw_ck "a set in a folder is not refused for the one in its place at the top" \
	sh -c "grep -qF 'open fbneo \"\" sel=0 n=2: [Cat/] [nosuchset]' '$LOG/swFolder.err' &&
	       grep -qF 'x7fe: switcher pick fbneo|Cat/sf2ce.zip' '$LOG/swFolder.err' &&
	       ! grep -q 'pick refused' '$LOG/swFolder.err'"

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

echo "== SW: at most as many as the setting says, only the visible frames drawn =="
sw_fresh
SW_KEYS=
for i in $(seq 10 35); do
	SW_KEYS="$(sw_pos snes "game$i.smc" "17000000$i" 16 16) $SW_KEYS"
done
sw_run swMany "$SW_HOLD,w300,R,R,R,w600,q" X7FE_SWITCHER_TRACE=1
sw_ck "26 positions: the 20 newest open, in their order" \
	sh -c "grep -qx 'x7fe: switcher open n=20' '$LOG/swMany.err' &&
	       k=\$(sed -n 's/^x7fe: switcher pic \([0-9a-f]*\) .*/\1/p' '$LOG/swMany.err' | tr '\n' ' ') &&
	       [ \"\$k\" = \"\$(echo '$SW_KEYS' | cut -d' ' -f1-20) \" ]"
for v in 5:5 3:5 25:25 100:26 5000:26 many:20; do
	sed -i '/^gs_games=/d' "$PGROOT/$SWCFG"
	sw_cfg "gs_games=${v%:*}"
	sw_run "swMax${v%:*}" "$SW_HOLD,q"
	sw_ck "gs_games=${v%:*}: ${v#*:} of the 26" \
		grep -qx "x7fe: switcher open n=${v#*:}" "$LOG/swMax${v%:*}.err"
done
echo "== SW: a place without a picture takes no place, also past the newest hundred =="
sw_fresh
sw_cfg gs_games=100
for i in $(seq 1 101); do
	sw_pos snes "game$i.smc" "17000000$i" 16 16 >/dev/null
done
# the newest one's picture is gone: the hundred below it show, down to the oldest
SW_NOPIC=$(sw_key snes game101.smc)
rm -f "$PGROOT/$SWPOS/$SW_NOPIC.x7th"
sw_run swNoPic100 "$SW_HOLD,q"
sw_ck "101 places, the newest without its picture: the other 100 show" \
	sh -c "grep -qx 'x7fe: switcher open n=100' '$LOG/swNoPic100.err' &&
	       ! sed -n 's/^x7fe: switcher pic \([0-9a-f]*\) .*/\1/p' '$LOG/swNoPic100.err' | grep -qxF '$SW_NOPIC' &&
	       grep -qF 'x7fe: switcher pic $(sw_key snes game1.smc) ' '$LOG/swNoPic100.err'"
sw_ck "only the frames on the screen are drawn: 3 at rest, 4 at most in a move" \
	sh -c "grep -q 'x7fe: switcher lo rows .* frames=' '$LOG/swMany.err' &&
	       ! grep -qE 'x7fe: switcher lo rows .* frames=([5-9]|[1-9][0-9])' '$LOG/swMany.err' &&
	       grep 'x7fe: switcher lo rows' '$LOG/swMany.err' | tail -1 |
	       grep -qE 'frames=[1-3] '"

echo "== SW: only the pictures near the focus are in memory =="
sw_fresh
sw_cfg gs_games=100
for i in $(seq 100 199); do
	sw_pos snes "game$i.smc" "1700000$i" 32 24 >/dev/null
done
# Right held to the last one, Left held back to the first; and a step in every
# frame, with frames as late as the repeat (90 ms)
sw_run swNear "$SW_HOLD,w300,+R,w9600,-R,w900,+L,w9600,-L,w900,q"
sw_run swNearSlow "$SW_HOLD,w300,$(printf 'z74,R,%.0s' $(seq 1 60))w900,q"
sw_ck "100 positions, there and back: the two in front read before it opens, never more than 11 of them there, none shown empty" \
	python3 -I - "$LOG/swNear.err" <<'EOF'
import re, sys
l = open(sys.argv[1]).read().splitlines()
o = l.index('x7fe: switcher open n=100')
have = [(i, int(m.group(1))) for i, s in enumerate(l)
        for m in [re.match(r'x7fe: switcher read [0-9a-f]+ have=(\d+)$', s)] if m]
assert sum(i < o for i, _ in have) == 2, have[:4]
assert max(n for _, n in have) <= 11, max(n for _, n in have)
assert len(have) > 180, len(have)       # those far off were given back
foc = [s.split()[-1] for s in l if s.startswith('x7fe: switcher focus ')]
key = [s.split()[3] for s in l if s.startswith('x7fe: switcher pic ')]
assert foc == key + key[-2::-1], len(foc)
assert sum(s.startswith('x7fe: switcher frame ') for s in l) == 100
assert not any(s.endswith(' empty') for s in l)
EOF
sw_ck "...nor with a step in every frame" \
	sh -c "test \$(grep -c 'x7fe: switcher focus' '$LOG/swNearSlow.err') -eq 61 &&
	       ! grep -q ' empty\$' '$LOG/swNearSlow.err'"

echo "== SW: a picture that cannot be read is an empty frame =="
sw_fresh
for i in 1 2 3 4 5 6; do
	sw_pos snes "game$i.smc" "170000010$i" 32 24 >/dev/null
done
sw_run swGonePic "$SW_HOLD,Wshare=0,R,w600,R,w600,R,w900,sSW-gonepic,B,w300,Wshare=1,q"
sw_ck "the card is gone: each is tried once, its frame is there and empty, and B closes" \
	sh -c "f=\$(grep -c 'x7fe: switcher read .* failed' '$LOG/swGonePic.err') &&
	       [ \"\$f\" -ge 2 ] && [ \"\$f\" -le 4 ] &&
	       [ \"\$f\" -eq \"\$(grep 'x7fe: switcher read .* failed' '$LOG/swGonePic.err' | sort -u | wc -l)\" ] &&
	       grep -q 'x7fe: switcher frame .* 3d aspect=1.333 empty' '$LOG/swGonePic.err' &&
	       grep -q 'x7fe: snapshot SW-gonepic missing=0' '$LOG/swGonePic.err' &&
	       grep -qF 'x7fe: switcher close' '$LOG/swGonePic.err'"

echo "== SW: a game is looked up when the focus is near it =="
# four systems: a list read each, with a name of its own in the gamelist
sw_look() {
	sw_fresh
	n=0
	for s in gba:gba nes:nes gbc:gbc gb:gb; do
		f=${s%:*}
		mkdir -p "$PGROOT/share/roms/$f"
		printf game >"$PGROOT/share/roms/$f/file-$f.${s#*:}"
		printf '<gameList><game><path>./file-%s.%s</path><name>Name %s</name></game></gameList>\n' \
			"$f" "${s#*:}" "$f" >"$PGROOT/share/roms/$f/gamelist.xml"
		n=$((n + 1))
		sw_pos "$f" "file-$f.${s#*:}" "170000020$((9 - n))" 32 24 >/dev/null
	done
}
sw_names() {	# <shot> <text that is drawn> <text that is not>
	grep -qF "$2" "$OUT/$1.draw" && ! grep -qF "$3" "$OUT/$1.draw"
}
sw_look
sw_run swLook "$SW_HOLD,w900,sSW-look0,R,w32,sSW-look1,w1200,R,w32,sSW-look2,q" X7FE_DRAWLOG=1
sw_ck "the opening reads the list of the first one's system alone" \
	sh -c "sed '/x7fe: switcher open/q' '$LOG/swLook.err' >'$LOG/swLook.before' &&
	       grep -q 'x7fe: games: gba: 1 games' '$LOG/swLook.before' &&
	       [ \$(grep -c 'x7fe: games: [a-z]*: 1 games' '$LOG/swLook.before') -eq 1 ]"
sw_ck "at rest the one beside it is looked up: its name is there at once" \
	eval 'sw_names SW-look0 "Name gba" file-gba && sw_names SW-look1 "Name nes" file-nes &&
	      sw_names SW-look2 "Name gbc" file-gbc'
sw_ck "...and not the one after: three lists read, the fourth not" \
	sh -c "grep -q 'x7fe: games: gbc: 1 games' '$LOG/swLook.err' &&
	       ! grep -q 'x7fe: games: gb: 1 games' '$LOG/swLook.err'"
sw_look
sw_run swLookFast "$SW_HOLD,R,R,w32,sSW-raw,w900,sSW-named,q" X7FE_DRAWLOG=1
sw_ck "moved at once: the file's name while it moves, the list's once it rests; the one passed by is not read first" \
	eval 'sw_names SW-raw file-gbc "Name gbc" && sw_names SW-named "Name gbc" file-gbc &&
	      [ "$(grep -o "x7fe: games: [a-z]*: 1 games" "$LOG/swLookFast.err" | sed -n 2p)" = "x7fe: games: gbc: 1 games" ]'
sw_look
rm -f "$PGROOT/run/game.log"
sw_run swLookPick "$SW_HOLD,R,A,w3500,!term,w1200,q" \
	X7FE_FAKE_GAME="exec python3 -I $PGDIR/igaux/secemu.py $PGROOT /share/saves/nes/file-nes.state%d"
sw_ck "A before it was looked up starts it all the same" \
	sh -c "grep -qF 'x7fe: switcher pick nes|file-nes.nes' '$LOG/swLookPick.err' &&
	       ! grep -q 'pick refused' '$LOG/swLookPick.err' &&
	       grep -q '^start' '$PGROOT/run/game.log' &&
	       grep -qF 'command: LOAD_STATE_SLOT 99' '$PGROOT/run/game.log'"
sw_look
rm "$PGROOT/share/roms/nes/file-nes.nes"
sw_run swLookGone "$SW_HOLD,R,A,w900,q"
sw_ck "...and says so when it is gone from the card" \
	sh -c "grep -qF 'x7fe: switcher pick refused nes|file-nes.nes' '$LOG/swLookGone.err' &&
	       grep -qF 'x7fe: toast This game is no longer on the card' '$LOG/swLookGone.err'"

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
# what it skips takes no place: 5 allowed ones behind 3 newer blocked ones
SW_PROFILE=child
for i in 1 2 3 4 5; do
	sw_pos snes "ok$i.smc" "170000000$i" 16 16 >/dev/null
done
for i in 1 2 3; do
	sw_pos snes "no$i.smc" "170000090$i" 16 16 >/dev/null
done
SW_PROFILE=main
sw_cfg gs_games=5
sw_sec "$PGROOT/swsec" block_game=snes/no1.smc block_game=snes/no2.smc \
	block_game=snes/no3.smc
sw_run swChildMax "$SW_HOLD,q" X7FE_SEC_DIR="$PGROOT/swsec"
sw_ck "with 5 at most, 5 allowed ones show: a blocked one takes no place" \
	grep -qx 'x7fe: switcher open n=5' "$LOG/swChildMax.err"

echo "== SW: pictures of different aspects (square-pixel systems) =="
sw_fresh
sw_pos gba metroid.gba 1700000000 320 213 >/dev/null
sw_pos gbc tetris.gbc 1700000100 266 240 >/dev/null
sw_pos nes mario.nes 1700000200 16 16 >/dev/null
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

echo "== SW: non-square-pixel systems frame their picture as 4:3 =="
sw_fresh
# the .x7th keeps the raw framebuffer's shape (fit in 320x240): PSX
# 640x240 -> 320x120, 512x240 -> 320x150, 368x240 -> 320x208; SNES and
# Neo Geo 256x224 / 320x224. None of those is 4:3, but all display as such.
sw_pos psx "Chrono Cross" 1700000000 320 120 >/dev/null
sw_pos psx "Final Fantasy" 1700000100 320 150 >/dev/null
sw_pos snes mario.smc 1700000200 256 224 >/dev/null
sw_pos megadrive sonic.md 1700000300 320 224 >/dev/null
sw_pos pcengine bonk.pce 1700000400 256 224 >/dev/null
sw_pos neogeo kof98.zip 1700000500 320 224 >/dev/null
sw_run swDar "$SW_HOLD,w200,sSW-dar,R,w200,R,w200,R,w200,R,w200,R,w200,sSW-dar2,q"
sw_ck "six non-square systems open" \
	grep -qF 'x7fe: switcher open n=6' "$LOG/swDar.err"
sw_ck "their pictures stay as captured (no resampling)" \
	sh -c "grep -q 'x7fe: switcher pic .* 320x120' '$LOG/swDar.err' &&
	       grep -q 'x7fe: switcher pic .* 320x150' '$LOG/swDar.err'"
sw_ck "every frame is 4:3, not the raw framebuffer's shape" \
	sh -c "test \"\$(grep -c 'x7fe: switcher frame .* 3d aspect=1.333' '$LOG/swDar.err')\" = 6 &&
	       ! grep -q 'x7fe: switcher frame .* aspect=2.667' '$LOG/swDar.err'"
sw_ck "a snapshot is drawn with no missing glyphs" \
	sh -c "grep -q 'x7fe: snapshot SW-dar missing=0' '$LOG/swDar.err' &&
	       test -s '$OUT/SW-dar.ppm'"
# the other PSX core: the choice is per game, and must not change the shape
sw_cfg "$(printf 'psx\t*\temulator\tpcsx_remipsed')"
sw_run swDar2 "$SW_HOLD,w200,sSW-dar-remipsed,R,w200,R,w200,R,w200,R,w200,R,w200,q"
sw_ck "pcsx_remipsed frames its pictures 4:3 too" \
	sh -c "test \"\$(grep -c 'x7fe: switcher frame .* 3d aspect=1.333' '$LOG/swDar2.err')\" = 6"

echo "== SW: the whole picture is drawn in the 4:3 opening (no centre crop) =="
# Centre-cropping a raw framebuffer loses its left/right bands on PSX and
# its top/bottom bands on 256x224. Put a bright band on all four edges of a
# .x7th and check all four land on the screen, for frame3d and the stand-in.
sw_bands() {	# sw_bands <tag> <folder> <entry> <w> <h> [flat]
	local tag=$1 folder=$2 entry=$3 w=$4 h=$5 key

	sw_fresh
	key=$(sw_pos "$folder" "$entry" 1700000000 "$w" "$h")
	python3 -I - "$PGROOT/$SWPOS/$key.x7th" "$w" "$h" <<'EOF'
import struct, sys
p, w, h = sys.argv[1], int(sys.argv[2]), int(sys.argv[3])
bw, bh = max(6, w // 40), max(4, h // 40)
px = []
for y in range(h):
    for x in range(w):
        if x < bw: c = 0xF800		# red, left
        elif x >= w - bw: c = 0x07E0	# green, right
        elif y < bh: c = 0x001F		# blue, top
        elif y >= h - bh: c = 0xFFE0	# yellow, bottom
        else: c = 0x0801
        px.append(struct.pack('<H', c))
open(p, 'wb').write(b'X7TH' + struct.pack('<HH', w, h) + b''.join(px))
EOF
	[ "${6:-}" = flat ] &&
		rm -f "$PGROOT/usr/share/x7game/frontend/models/switcher/frame.x7p"
	sw_run "swBand$tag" "$SW_HOLD,w300,sSW-band-$tag,q"
	sw_ck "SW $tag ($w x $h): all four edge bands are drawn" \
		python3 -I - "$OUT/SW-band-$tag.ppm" <<'EOF'
import sys
d = open(sys.argv[1], 'rb').read().split(b'\n', 3)[3]
for name, rgb in (('red', (255, 0, 0)), ('green', (0, 255, 0)),
                  ('blue', (0, 0, 255)), ('yellow', (255, 255, 0))):
    n = sum(1 for i in range(0, len(d), 3)
            if all(abs(d[i + k] - rgb[k]) <= 12 for k in range(3)))
    assert n >= 20, '%s: only %d pixels' % (name, n)
EOF
}
sw_bands psx640 psx "Wipeout" 320 120
sw_bands psx512 psx "FF7" 320 150
sw_bands psx368 psx "Resident Evil" 320 208
sw_bands snes snes "Mario" 256 224
sw_bands md megadrive "Sonic" 320 224
sw_bands flat psx "Ridge Racer" 320 120 flat

echo "== SW: Neo Geo sets in the Arcade folders are matched by core =="
sw_fresh
SW_NG=$(sw_pos fbneo mslug.zip 1700000000 320 224)
SW_CPS=$(sw_pos fbneo sf2ce.zip 1700000100 320 224)
sw_run swNeoArcade "$SW_HOLD,w200,sSW-neoarcade,R,w200,sSW-neoarcade2,q"
sw_ck "a Neo Geo set in fbneo is 4:3 by core; a CPS2 set keeps its shape" \
	sh -c "grep -qF 'x7fe: switcher frame $SW_NG 3d aspect=1.333' '$LOG/swNeoArcade.err' &&
	       grep -qF 'x7fe: switcher frame $SW_CPS 3d aspect=1.429' '$LOG/swNeoArcade.err'"

echo "== SW: a retained Neo Geo set no longer in the Arcade list =="
# The set has left the card, so find_game() finds no Games-tab index for the
# position (sys/game stay -1). The 4:3 match must still come from the
# position's folder and entry, not from a list lookup that misses it.
sw_fresh
rm -f "$PGROOT/share/roms/fbneo/mslug.zip" "$PGROOT/share/roms/fbneo/sf2ce.zip"
sw_pos fbneo mslug.zip 1700000000 320 224 >/dev/null
sw_run swNeoRetained "$SW_HOLD,w200,sSW-neo-retained,q"
sw_ck "a retained fbneo Neo Geo set with no list entry is still framed 4:3 by core" \
	grep -q 'x7fe: switcher frame .* 3d aspect=1.333' "$LOG/swNeoRetained.err"
sw_ck "its snapshot is drawn with no missing glyphs" \
	sh -c "grep -q 'x7fe: snapshot SW-neo-retained missing=0' '$LOG/swNeoRetained.err' &&
	       test -s '$OUT/SW-neo-retained.ppm'"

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

echo "== SW: from the switcher the launch stage lifts one cartridge alone =="
# Open the switcher on Home, press A to pick the saved game, and snapshot
# every 16 ms step through the pick and the launch stage: the list and
# shelf Game pages must not be drawn under it (the carousel is the stage
# alone), every frame equals the FULLDIRTY reference, and nothing moves
# as a list page in state 4. The prologue opens and leaves the system's
# Game page so the log shows the configured (list or shelf) games view
# really moving; the carousel reference is what catches a leaked page,
# the FULLDIRTY pair alone cannot (both draw it the same way).
sw_launch_toks() {	# sw_launch_toks <snapshot suffix>
	local t="w300,A,w1000,B,w1000,+FN,w900,-FN,w300,sSW-launch-$1-open,A" i
	for i in $(seq -w 0 27); do
		t="$t,w16,sSW-launch-$1-$i"
	done
	printf '%s,w80,sSW-launch-%s-end,q' "$t" "$1"
}
for v in carousel list shelf; do
	sw_fresh
	sw_pos snes mario.smc 1700000000 >/dev/null
	sw_cfg "games_view=$v"
	sw_run "swLaunch-$v" "$(sw_launch_toks "$v")"
done
for v in list shelf; do
	sw_fresh
	sw_pos snes mario.smc 1700000000 >/dev/null
	sw_cfg "games_view=$v"
	sw_run "swLaunch-$v-fd" "$(sw_launch_toks "$v-fd")" X7FE_FULLDIRTY=1
done
sw_ck "from the switcher the list/shelf launch frames are the carousel's and the full-dirty reference's (no Game page, no leftover frames)" \
	python3 -I - "$OUT" "$LOG" <<'EOF'
import os, re, sys
out, log = sys.argv[1], sys.argv[2]
names = ["open"] + ["%02d" % i for i in range(28)] + ["end"]


def snap(name):
    d = open(os.path.join(out, "SW-launch-" + name + ".ppm"), "rb").read()
    return d.split(b"\n", 3)[3]


for v in ("list", "shelf"):
    for n in names:
        assert snap(v + "-" + n) == snap("carousel-" + n), (v, n, "differs")
        assert snap(v + "-" + n) == snap(v + "-fd-" + n), (v, n, "fd")
for v in ("carousel", "list", "shelf"):
    e = open(os.path.join(log, "swLaunch-%s.err" % v),
             errors="replace").read()
    assert "switcher close" in e and "state 0 -> 4" in e, v
    assert "stage step1 items=1 switcher=1" in e, v
    assert "list page 1 moves in state 4" not in e, v
    moved = "list page 1 moves in state 1" in e
    assert moved == (v != "carousel"), (v, "games view active", moved)
    after, closed = [], False
    for l in e.splitlines():
        if "switcher close" in l:
            closed = True
        m = re.search(r"snapshot SW-launch-%s-(\S+) missing=0" % v, l)
        if m and closed:
            after.append(m.group(1))
    assert len(after) >= 12, (v, len(after))
for v in ("list", "shelf"):
    e = open(os.path.join(log, "swLaunch-%s-fd.err" % v),
             errors="replace").read()
    assert "list page 1 moves in state 1" in e, (v, "fd view active")
EOF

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

echo "== SW: a pick that leaves through the emulator's own menu keeps its position =="
# RetroArch's Quick Menu > Quit (snes, whose core here is snes9x2005): the
# game loads slot 99, then leaves by itself - no FN hold to save a fresh
# position. The entry and its state must stay, or the game is lost from the
# switcher with its save.
sw_fresh
SW_M=$(sw_pos snes mario.smc 1700000000)
mkdir -p "$PGROOT/share/saves/snes"
printf 'the state\n' >"$PGROOT/share/saves/snes/mario.state99"
printf 'in-game progress' >"$PGROOT/share/saves/snes/mario.srm"
sw_run swNativeExitRA "$SW_HOLD,w200,A,w9000,q" X7FE_EMU_NAME=retroarch \
	X7FE_FAKE_GAME="exec python3 -I $PGDIR/igaux/nativeexit.py $PGROOT /share/saves/snes/mario.state%d"
sw_ck "the game loaded its position and left through its own menu (no SIGTERM from us)" \
	sh -c "grep -qF 'switcher pick snes|mario.smc' '$LOG/swNativeExitRA.err' &&
	       grep -qF 'on snes9x2005 (headless)' '$LOG/swNativeExitRA.err' &&
	       grep -qF 'command: LOAD_STATE_SLOT 99' '$PGROOT/run/game.log' &&
	       grep -qF 'native exit (no SIGTERM)' '$PGROOT/run/game.log' &&
	       ! grep -q '^SIGTERM #' '$PGROOT/run/game.log'"
sw_ck "the switcher entry stays: its record and its picture" \
	sh -c "test -s '$PGROOT/$SWPOS/$SW_M.pos' && test -s '$PGROOT/$SWPOS/$SW_M.x7th'"
sw_ck "return landed in the switcher on that game" \
	sh -c "grep -qF 'x7fe: switcher open n=1' '$LOG/swNativeExitRA.err' &&
	       grep -qF 'x7fe: switcher focus $SW_M' '$LOG/swNativeExitRA.err' &&
	       grep -qF 'x7fe: switcher arrive' '$LOG/swNativeExitRA.err'"
sw_ck "the position's state and the in-game save are untouched" \
	sh -c "test \"\$(cat '$PGROOT/share/saves/snes/mario.state99')\" = 'the state' &&
	       test \"\$(cat '$PGROOT/share/saves/snes/mario.srm')\" = 'in-game progress'"
# a plain start of that game must not load the older state 99 over the
# in-game save: the entry is for the switcher alone
rm -f "$PGROOT/run/game.log"
sw_run swPlainAfterRA "w300,A,w1600,A,w4500,q" \
	X7FE_FAKE_GAME="exec python3 -I $PGDIR/igaux/secemu.py $PGROOT /share/saves/snes/mario.state%d"
sw_ck "a plain start is fresh: no slot 99, the in-game save untouched" \
	sh -c "grep -q '^start' '$PGROOT/run/game.log' &&
	       ! grep -q 'LOAD_STATE_SLOT' '$PGROOT/run/game.log' &&
	       test \"\$(cat '$PGROOT/share/saves/snes/mario.srm')\" = 'in-game progress'"
# an explicit switcher pick still loads it
rm -f "$PGROOT/run/game.log"
sw_run swPickAgain "$SW_HOLD,w200,A,w4000,q" \
	X7FE_FAKE_GAME="exec python3 -I $PGDIR/igaux/nativeexit.py $PGROOT /share/saves/snes/mario.state%d"
sw_ck "the switcher still offers the game and an explicit pick loads slot 99" \
	sh -c "grep -qF 'x7fe: switcher open n=1' '$LOG/swPickAgain.err' &&
	       grep -qF 'x7fe: switcher pick snes|mario.smc' '$LOG/swPickAgain.err' &&
	       grep -qF 'command: LOAD_STATE_SLOT 99' '$PGROOT/run/game.log'"
# a crash is the same: the entry and its state stay, but a plain start is
# fresh (no stale state written over a core's newer SRAM)
sw_fresh
SW_M=$(sw_pos snes mario.smc 1700000000)
mkdir -p "$PGROOT/share/saves/snes"
printf 'the state\n' >"$PGROOT/share/saves/snes/mario.state99"
printf 'in-game progress' >"$PGROOT/share/saves/snes/mario.srm"
rm -f "$PGROOT/run/game.log"
sw_run swCrash "$SW_HOLD,w200,A,w9000,q" X7_NATIVE_CRASH=1 \
	X7FE_FAKE_GAME="exec python3 -I $PGDIR/igaux/nativeexit.py $PGROOT /share/saves/snes/mario.state%d"
sw_ck "a crash keeps the entry: no SIGTERM from us, record and picture stay" \
	sh -c "grep -qF 'native crash (no SIGTERM)' '$PGROOT/run/game.log' &&
	       ! grep -q '^SIGTERM #' '$PGROOT/run/game.log' &&
	       test -s '$PGROOT/$SWPOS/$SW_M.pos' && test -s '$PGROOT/$SWPOS/$SW_M.x7th'"
# the crash reason must show over the switcher, not be lost with the return
sw_ck "the crash reason is shown over the switcher" \
	sh -c "grep -qF 'x7fe: toast The emulator crashed (signal 9)' '$LOG/swCrash.err' &&
	       grep -qF 'x7fe: switcher open n=1' '$LOG/swCrash.err' &&
	       grep -qF 'x7fe: switcher focus $SW_M' '$LOG/swCrash.err' &&
	       grep -qF 'x7fe: switcher arrive' '$LOG/swCrash.err'"
rm -f "$PGROOT/run/game.log"
sw_run swPlainAfterCrash "w300,A,w1600,A,w4500,q" \
	X7FE_FAKE_GAME="exec python3 -I $PGDIR/igaux/secemu.py $PGROOT /share/saves/snes/mario.state%d"
sw_ck "a plain start after the crash does not load slot 99" \
	sh -c "grep -q '^start' '$PGROOT/run/game.log' &&
	       ! grep -q 'LOAD_STATE_SLOT' '$PGROOT/run/game.log' &&
	       test \"\$(cat '$PGROOT/share/saves/snes/mario.srm')\" = 'in-game progress'"

# PCSX4All's own menu Exit (psx): the same way out through the frontend's
# wait_game, with the same result. The default emulator of psx is pcsx4all.
sw_fresh
printf 'cue' >"$PGROOT/share/roms/psx/test.cue"
SW_P=$(sw_pos psx test.cue 1700000000)
mkdir -p "$PGROOT/share/saves/psx"
printf 'the psx state\n' >"$PGROOT/share/saves/psx/test.state99"
printf 'memory card' >"$PGROOT/share/saves/psx/test.mcr"
sw_run swNativeExitPS "$SW_HOLD,w200,A,w9000,q" X7FE_EMU_NAME=pcsx4all \
	X7FE_FAKE_GAME="exec python3 -I $PGDIR/igaux/nativeexit.py $PGROOT /share/saves/psx/test.state%d"
sw_ck "PCSX4All loaded its position and left through its own menu" \
	sh -c "grep -qF 'switcher pick psx|test.cue' '$LOG/swNativeExitPS.err' &&
	       grep -qF 'on pcsx4all (headless)' '$LOG/swNativeExitPS.err' &&
	       grep -qF 'command: LOAD_STATE_SLOT 99' '$PGROOT/run/game.log' &&
	       grep -qF 'native exit (no SIGTERM)' '$PGROOT/run/game.log' &&
	       ! grep -q '^SIGTERM #' '$PGROOT/run/game.log'"
sw_ck "its switcher entry, state and memory card stay" \
	sh -c "test -s '$PGROOT/$SWPOS/$SW_P.pos' && test -s '$PGROOT/$SWPOS/$SW_P.x7th' &&
	       test \"\$(cat '$PGROOT/share/saves/psx/test.state99')\" = 'the psx state' &&
	       test \"\$(cat '$PGROOT/share/saves/psx/test.mcr')\" = 'memory card'"
sw_ck "return landed in the switcher on that game" \
	sh -c "grep -qF 'x7fe: switcher open n=1' '$LOG/swNativeExitPS.err' &&
	       grep -qF 'x7fe: switcher focus $SW_P' '$LOG/swNativeExitPS.err' &&
	       grep -qF 'x7fe: switcher arrive' '$LOG/swNativeExitPS.err'"
rm -f "$PGROOT/run/game.log"
sw_run swPlainAfterPS "w300,A,w1600,A,w4500,q" \
	X7FE_FAKE_GAME="exec python3 -I $PGDIR/igaux/secemu.py $PGROOT /share/saves/psx/test.state%d"
sw_ck "a plain PSX start is fresh too: no slot 99, the memory card untouched" \
	sh -c "grep -q '^start' '$PGROOT/run/game.log' &&
	       ! grep -q 'LOAD_STATE_SLOT' '$PGROOT/run/game.log' &&
	       test \"\$(cat '$PGROOT/share/saves/psx/test.mcr')\" = 'memory card'"

echo "== SW: FN menu Exit Game after a switcher pick keeps the position and returns =="
# RetroArch: the X7 menu's Exit Game used to clear the position. Exit must
# keep the entry and the state the game was opened with, save nothing new,
# and come back to the switcher on that game.
sw_fresh
SW_M=$(sw_pos snes mario.smc 1700000000)
mkdir -p "$PGROOT/share/saves/snes"
printf 'the state\n' >"$PGROOT/share/saves/snes/mario.state99"
printf 'in-game progress' >"$PGROOT/share/saves/snes/mario.srm"
mkdir -p "$PGROOT/dev"
truncate -s $((640 * 960 * 2)) "$PGROOT/dev/fb0"	# the in-game menu needs a screen
sw_files_sum "$SW_M" snes/mario.state99 snes/mario.srm >"$LOG/swExitFnRA.before"
rm -f "$PGROOT/run/game.log"
sw_run swExitFnRA "$SW_HOLD,w200,A,w4500,FN,w500,D,w120,D,w120,D,w120,D,w120,D,w120,D,w120,D,w250,A,w9000,q" \
	X7FE_EMU_NAME=retroarch \
	X7FE_FAKE_GAME="exec python3 -I $PGDIR/igaux/secemu.py $PGROOT /share/saves/snes/mario.state%d"
sw_files_sum "$SW_M" snes/mario.state99 snes/mario.srm >"$LOG/swExitFnRA.after"
sw_ck "the FN menu loaded the pick and Exit Game ended it (SIGTERM, no clear)" \
	sh -c "grep -qF 'x7fe: switcher pick snes|mario.smc' '$LOG/swExitFnRA.err' &&
	       grep -qF 'command: LOAD_STATE_SLOT 99' '$PGROOT/run/game.log' &&
	       grep -q 'SIGTERM #1' '$PGROOT/run/game.log' &&
	       ! grep -q 'x7fe: position cleared' '$LOG/swExitFnRA.err'"
sw_ck "record, picture, state and in-game save are byte for byte unchanged" \
	cmp -s "$LOG/swExitFnRA.before" "$LOG/swExitFnRA.after"
sw_ck "return landed in the switcher, focused on that game" \
	sh -c "grep -qF 'x7fe: switcher open n=1' '$LOG/swExitFnRA.err' &&
	       grep -qF 'x7fe: switcher focus $SW_M' '$LOG/swExitFnRA.err' &&
	       grep -qF 'x7fe: switcher arrive' '$LOG/swExitFnRA.err'"
sw_ck "the entry is marked older" test -e "$PGROOT/$SWPOS/$SW_M.stale"
rm -f "$PGROOT/run/game.log"
sw_run swExitFnRAplain "w300,A,w1600,A,w4500,q" \
	X7FE_FAKE_GAME="exec python3 -I $PGDIR/igaux/secemu.py $PGROOT /share/saves/snes/mario.state%d"
sw_ck "a plain start is fresh: no slot 99, the in-game save untouched" \
	sh -c "grep -q '^start' '$PGROOT/run/game.log' &&
	       ! grep -q 'LOAD_STATE_SLOT' '$PGROOT/run/game.log' &&
	       test \"\$(cat '$PGROOT/share/saves/snes/mario.srm')\" = 'in-game progress'"
rm -f "$PGROOT/run/game.log"
sw_run swExitFnRApick "$SW_HOLD,w200,A,w4000,q" \
	X7FE_FAKE_GAME="exec python3 -I $PGDIR/igaux/nativeexit.py $PGROOT /share/saves/snes/mario.state%d"
sw_ck "a switcher pick loads the original slot 99" \
	sh -c "grep -qF 'x7fe: switcher pick snes|mario.smc' '$LOG/swExitFnRApick.err' &&
	       grep -qF 'command: LOAD_STATE_SLOT 99' '$PGROOT/run/game.log'"

# PCSX4All: the same Exit Game, with a memory card instead of SRAM.
sw_fresh
printf 'cue' >"$PGROOT/share/roms/psx/test.cue"
SW_P=$(sw_pos psx test.cue 1700000000)
mkdir -p "$PGROOT/share/saves/psx"
printf 'the psx state\n' >"$PGROOT/share/saves/psx/test.state99"
printf 'memory card' >"$PGROOT/share/saves/psx/test.mcr"
mkdir -p "$PGROOT/dev"
truncate -s $((640 * 960 * 2)) "$PGROOT/dev/fb0"
sw_files_sum "$SW_P" psx/test.state99 psx/test.mcr >"$LOG/swExitFnPS.before"
rm -f "$PGROOT/run/game.log"
sw_run swExitFnPS "$SW_HOLD,w200,A,w4500,FN,w500,D,w120,D,w120,D,w120,D,w120,D,w120,D,w120,D,w250,A,w9000,q" \
	X7FE_EMU_NAME=pcsx4all \
	X7FE_FAKE_GAME="exec python3 -I $PGDIR/igaux/secemu.py $PGROOT /share/saves/psx/test.state%d"
sw_files_sum "$SW_P" psx/test.state99 psx/test.mcr >"$LOG/swExitFnPS.after"
sw_ck "PCSX4All's Exit Game kept the position, saved nothing and cleared nothing" \
	sh -c "grep -qF 'x7fe: switcher pick psx|test.cue' '$LOG/swExitFnPS.err' &&
	       grep -qF 'command: LOAD_STATE_SLOT 99' '$PGROOT/run/game.log' &&
	       grep -q 'SIGTERM #1' '$PGROOT/run/game.log' &&
	       ! grep -q 'x7fe: position cleared' '$LOG/swExitFnPS.err'"
sw_ck "record, picture, state and memory card are byte for byte unchanged" \
	cmp -s "$LOG/swExitFnPS.before" "$LOG/swExitFnPS.after"
sw_ck "return landed in the switcher, focused on that game" \
	sh -c "grep -qF 'x7fe: switcher open n=1' '$LOG/swExitFnPS.err' &&
	       grep -qF 'x7fe: switcher focus $SW_P' '$LOG/swExitFnPS.err' &&
	       grep -qF 'x7fe: switcher arrive' '$LOG/swExitFnPS.err'"
sw_ck "the entry is marked older" test -e "$PGROOT/$SWPOS/$SW_P.stale"
rm -f "$PGROOT/run/game.log"
sw_run swExitFnPSplain "w300,A,w1600,A,w4500,q" \
	X7FE_FAKE_GAME="exec python3 -I $PGDIR/igaux/secemu.py $PGROOT /share/saves/psx/test.state%d"
sw_ck "a plain PSX start is fresh: no slot 99, the memory card untouched" \
	sh -c "grep -q '^start' '$PGROOT/run/game.log' &&
	       ! grep -q 'LOAD_STATE_SLOT' '$PGROOT/run/game.log' &&
	       test \"\$(cat '$PGROOT/share/saves/psx/test.mcr')\" = 'memory card'"
rm -f "$PGROOT/run/game.log"
sw_run swExitFnPSpick "$SW_HOLD,w200,A,w4000,q" \
	X7FE_FAKE_GAME="exec python3 -I $PGDIR/igaux/nativeexit.py $PGROOT /share/saves/psx/test.state%d"
sw_ck "a switcher pick loads the original slot 99" \
	sh -c "grep -qF 'x7fe: switcher pick psx|test.cue' '$LOG/swExitFnPSpick.err' &&
	       grep -qF 'command: LOAD_STATE_SLOT 99' '$PGROOT/run/game.log'"

echo "== SW: a mark that cannot be written never leaves the position resumable =="
sw_fresh
SW_M=$(sw_pos snes mario.smc 1700000000)
mkdir -p "$PGROOT/share/saves/snes"
printf 'the state\n' >"$PGROOT/share/saves/snes/mario.state99"
mkdir -p "$PGROOT/$SWPOS/$SW_M.stale.tmp"	# the mark cannot be written
rm -f "$PGROOT/run/game.log"
sw_run swMarkFail "$SW_HOLD,w200,A,w9000,q" \
	X7FE_FAKE_GAME="exec python3 -I $PGDIR/igaux/nativeexit.py $PGROOT /share/saves/snes/mario.state%d"
sw_ck "a failed mark is logged and the position is dropped, not returned to" \
	sh -c "grep -q 'could not mark' '$LOG/swMarkFail.err' &&
	       test ! -e '$PGROOT/$SWPOS/$SW_M.pos' &&
	       test ! -e '$PGROOT/$SWPOS/$SW_M.x7th' &&
	       ! grep -qF 'x7fe: switcher requested' '$LOG/swMarkFail.err'"
rm -f "$PGROOT/run/game.log"
sw_run swMarkFailPlain "w300,A,w1600,A,w4500,q" \
	X7FE_FAKE_GAME="exec python3 -I $PGDIR/igaux/secemu.py $PGROOT /share/saves/snes/mario.state%d"
sw_ck "a plain start cannot load the unmarked position" \
	sh -c "grep -q '^start' '$PGROOT/run/game.log' &&
	       ! grep -q 'LOAD_STATE_SLOT' '$PGROOT/run/game.log'"
# something already at the mark's own name counts as the mark: the position
# cannot be resumed, so it stays
sw_fresh
SW_M=$(sw_pos snes mario.smc 1700000000)
mkdir -p "$PGROOT/share/saves/snes" "$PGROOT/$SWPOS/$SW_M.stale"
printf 'the state\n' >"$PGROOT/share/saves/snes/mario.state99"
rm -f "$PGROOT/run/game.log"
sw_run swMarkThere "$SW_HOLD,w200,A,w9000,q" \
	X7FE_FAKE_GAME="exec python3 -I $PGDIR/igaux/nativeexit.py $PGROOT /share/saves/snes/mario.state%d"
rm -f "$PGROOT/run/game.log"
sw_run swMarkTherePlain "w300,A,w1600,A,w4500,q" \
	X7FE_FAKE_GAME="exec python3 -I $PGDIR/igaux/secemu.py $PGROOT /share/saves/snes/mario.state%d"
sw_ck "...and the switcher comes back to it" \
	grep -qF 'x7fe: switcher requested' "$LOG/swMarkThere.err"
sw_ck "a position that already has a mark stays, and a plain start leaves it" \
	sh -c "test -f '$PGROOT/$SWPOS/$SW_M.pos' &&
	       grep -q '^start' '$PGROOT/run/game.log' &&
	       ! grep -q 'LOAD_STATE_SLOT' '$PGROOT/run/game.log'"

echo "== SW: a pick whose record could not be read at the launch: POWER's save stays =="
SWBAD=$FE/sw-cardfail.so
gcc -shared -fPIC -O1 -Wall -Wextra -o "$SWBAD" "$PGDIR/igaux/freadfail.c" -ldl ||
	{ echo "FAIL: sw-cardfail.so"; fail=1; }
sw_fresh
SW_M=$(sw_pos snes mario.smc 1700000000)
mkdir -p "$PGROOT/share/saves/snes"
printf 'the state\n' >"$PGROOT/share/saves/snes/mario.state99"
rm -f "$PGROOT/run/game.log" "$OUT/swNoId-arm.ppm"
# the one open of the record after the pick is the launch's, for its identity
sw_run swNoId "$SW_HOLD,w200,sswNoId-arm,w200,A,w9000,q" \
	LD_PRELOAD="$SWBAD" X7T_OPEN_FAIL="/$SW_M.pos" X7T_FAIL_TIMES=1 \
	X7T_FAIL_AFTER="$OUT/swNoId-arm.ppm" \
	ASAN_OPTIONS=detect_leaks=0:verify_asan_link_order=0 \
	X7FE_FAKE_GAME="exec env -u LD_PRELOAD python3 -I $PGDIR/igaux/latepower.py $PGROOT /share/saves/snes/mario.state%d $SW_M"
sw_ck "the record could not be read at the launch, and the load was sent" \
	sh -c "grep -q 'x7t: open fails' '$LOG/swNoId.err' &&
	       grep -qF 'command: LOAD_STATE_SLOT 99' '$PGROOT/run/game.log'"
sw_ck "POWER's save during that game keeps no older mark, and its marker" \
	sh -c "grep -q 'POWER saved' '$PGROOT/run/game.log' &&
	       grep -qx saved=1700000100 '$PGROOT/$SWPOS/$SW_M.pos' &&
	       test ! -e '$PGROOT/$SWPOS/$SW_M.stale' &&
	       grep -qx $SW_M '$PGROOT/$SWPOS/boot-resume'"

echo "== SW: a start that does not load the place marks it =="
sw_plain() {	# <tag> [ENV=VALUE...]: a start from the Game page
	local tag=$1

	shift
	rm -f "$PGROOT/run/game.log"
	sw_run "$tag" "w300,A,w1600,A,w4500,q" \
		X7FE_FAKE_GAME="exec env -u LD_PRELOAD python3 -I $PGDIR/igaux/secemu.py $PGROOT /share/saves/snes/mario.state%d" \
		"$@"
}
sw_place() {	# a fresh tree with one position of mario.smc
	sw_fresh
	SW_M=$(sw_pos snes mario.smc 1700000000)
	mkdir -p "$PGROOT/share/saves/snes"
	printf 'the state\n' >"$PGROOT/share/saves/snes/mario.state99"
}
# the record cannot be read: positions_has() says there is no place, but one
# is there to mark (positions_unmarked())
sw_place
sw_plain swUnread LD_PRELOAD="$SWBAD" X7T_OPEN_FAIL="/$SW_M.pos" \
	ASAN_OPTIONS=detect_leaks=0:verify_asan_link_order=0
sw_ck "an unreadable record: nothing is loaded, and it is marked" \
	sh -c "grep -q 'x7t: open fails' '$LOG/swUnread.err' &&
	       grep -q '^start' '$PGROOT/run/game.log' &&
	       ! grep -q 'LOAD_STATE_SLOT' '$PGROOT/run/game.log' &&
	       test -f '$PGROOT/$SWPOS/$SW_M.stale' && test -f '$PGROOT/$SWPOS/$SW_M.pos'"
# the Game Switcher off, then on again
sw_place
sw_cfg game_switcher=0
sw_plain swOffStart
sw_ck "Game Switcher off: a start loads nothing and marks the place" \
	sh -c "grep -q '^start' '$PGROOT/run/game.log' &&
	       ! grep -q 'LOAD_STATE_SLOT' '$PGROOT/run/game.log' &&
	       test -f '$PGROOT/$SWPOS/$SW_M.stale' && test -f '$PGROOT/$SWPOS/$SW_M.pos'"
sed -i '/^game_switcher=0$/d' "$PGROOT/$SWCFG"
sw_plain swOnAgain
sw_ck "...switched on again, the old place stays unloaded" \
	sh -c "grep -q '^start' '$PGROOT/run/game.log' &&
	       ! grep -q 'LOAD_STATE_SLOT' '$PGROOT/run/game.log'"
# an ordinary start that resumes is not marked by the launch: this game ends
# before it takes the load, and the place is still to be resumed
sw_place
rm -f "$PGROOT/run/x7-emu.info"
sw_run swQuitEarly "w300,A,w1600,A,w4500,q" X7FE_FAKE_GAME="exit 0"
sw_ck "a resuming start that quits before the load leaves the place unmarked" \
	sh -c "grep -qF 'x7fe: toast Continuing where you left off' '$LOG/swQuitEarly.err' &&
	       test -f '$PGROOT/$SWPOS/$SW_M.pos' && test ! -e '$PGROOT/$SWPOS/$SW_M.stale'"

# the time's-up state waits: that start is for it and not for the place, and
# marks the place. This game ends before it takes any load
sw_fresh
SW_PROFILE=child
SW_M=$(sw_pos snes mario.smc 1700000000)
SW_PROFILE=main
sw_sec "$PGROOT/swtusec"
mkdir -p "$PGROOT/share/saves/snes"
printf 'time up\n' >"$PGROOT/share/saves/snes/mario.state8"
printf 'played_s=0\nresume_folder=snes\nresume_entry=mario.smc\nresume_state=%s\n' \
	"$PGROOT/share/saves/snes/mario.state8" >"$PGROOT/swtusec/playtime"
rm -f "$PGROOT/run/x7-emu.info"
sw_run swTimeUp "w300,A,w1600,A,w4500,q" X7FE_SEC_DIR="$PGROOT/swtusec" \
	X7FE_FAKE_GAME="exit 0"
sw_ck "a start that waits for the time's-up state marks the place" \
	sh -c "grep -qF 'x7fe: toast Continuing where you left off' '$LOG/swTimeUp.err' &&
	       test -f '$PGROOT/$SWPOS/$SW_M.pos' && test -f '$PGROOT/$SWPOS/$SW_M.stale'"

if [ -n "${SW_ALONE:-}" ]; then
	echo "== switcher: $([ "$fail" -eq 0 ] && echo PASS || echo FAIL) =="
	exit "$fail"
fi

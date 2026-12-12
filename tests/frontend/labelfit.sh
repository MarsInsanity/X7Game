#!/bin/bash
# labelfit - a port's box art on its microSD label, fitted, not cropped
# (labelfit.c, labels.c; the decoder's --bg for a picture with
# transparency, x7thumb.c):
#   - labelfitest.c: the texture has the label's shape, holds the whole
#     picture (square, wide, tall), centred, in the card's colour round it;
#     a picture of the label's own shape is left to the crop; odd sizes; no
#     texture larger than the decoder's picture; the decoder lays a
#     transparent picture over the colour it is given, and drops the alpha
#     as before without one;
#   - the frontend, the Ports system (portsfix.sh's fake ports): a square, a
#     wide and a tall box art are fitted (the log says so), one of the
#     label's own shape is not; on the Game page a square art has bars
#     above and below it in the card's colour.
# Snapshots LF-*. Sourced by pages.sh after the other scenarios, or run
# alone (it then builds and makes its own tree).
if [ -z "${PGDIR:-}" ] || ! type run >/dev/null 2>&1; then
	PGDIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
	. "$PGDIR/common.sh"
	mkdir -p "$OUT" "$LOG"
	build_asan
	LF_ALONE=1
fi

echo "== LF: labelfit and the decoder's transparency (labelfitest) =="
LFT=$X7TEST_WORK/labelfit
rm -rf "$LFT" && mkdir -p "$LFT"
python3 -B - "$LFT/alpha.png" <<'EOF'
import struct, sys, zlib
w = h = 40
rows = []
for y in range(h):
    row = b''
    for x in range(w):
        if 10 <= x < 30 and 10 <= y < 30:
            px = (255, 0, 0, 255)
        elif x == 0 and y >= 4:
            px = (255, 255, 255, 128)
        else:
            px = (0, 0, 0, 0)
        row += bytes(px)
    rows.append(b'\0' + row)
def chunk(t, d):
    return (struct.pack('>I', len(d)) + t + d +
            struct.pack('>I', zlib.crc32(t + d) & 0xffffffff))
open(sys.argv[1], 'wb').write(
    b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 6, 0, 0, 0)) +
    chunk(b'IDAT', zlib.compress(b''.join(rows))) + chunk(b'IEND', b''))
EOF
if gcc -O1 -g -fsanitize=address,undefined -std=gnu11 -DX7_THUMB_LIB \
    -Wall -Wextra -Wno-unused-parameter -I"$SRC" -o "$LFT/bin" \
    "$PGDIR/labelfitest.c" "$SRC/labelfit.c" "$SRC/x7thumb.c" -lm \
    2>"$LOG/labelfitest.log"; then
	ASAN_OPTIONS=detect_leaks=1 "$LFT/bin" "$LFT/alpha.png" 336699 \
		>"$LOG/labelfitest.out" 2>&1 || fail=1
	grep -E '^(ok|FAIL)' "$LOG/labelfitest.out"
	grep -qE 'AddressSanitizer|runtime error' "$LOG/labelfitest.out" &&
		{ echo "FAIL: sanitizer in labelfitest"; fail=1; }
	tail -1 "$LOG/labelfitest.out"
	# the check itself: a labelfit() that never fits must fail it
	mkdir -p "$LFT/mut"
	sed 's/^\tsa = (float)sw \/ (float)sh;/\treturn NULL;\n\tsa = (float)sw \/ (float)sh;/' \
		"$SRC/labelfit.c" >"$LFT/mut/labelfit.c"
	cp "$SRC"/labelfit.h "$SRC"/thumb.h "$LFT/mut/"
	if gcc -O1 -std=gnu11 -DX7_THUMB_LIB -w -I"$LFT/mut" -I"$SRC" \
	    -o "$LFT/bin-mut" "$PGDIR/labelfitest.c" "$LFT/mut/labelfit.c" \
	    "$SRC/x7thumb.c" -lm 2>>"$LOG/labelfitest.log" &&
	    ! "$LFT/bin-mut" "$LFT/alpha.png" 336699 >"$LOG/labelfitest-mut.out" 2>&1; then
		echo "ok: a labelfit() that never fits fails the test ($(grep -c '^FAIL' "$LOG/labelfitest-mut.out") failures)"
	else
		echo "FAIL: a labelfit() that never fits passes the test"
		fail=1
	fi
else
	echo "FAIL: labelfitest build"; cat "$LOG/labelfitest.log"; fail=1
fi

echo "== LF: the label crop, r3d_crop_rect() (croptest) =="
# which part of a label picture a label area shows: a wider picture loses
# its sides, a taller one its top and bottom (as tools/frontend/mklabel.py
# cuts), centred, never stretched
CRT=$X7TEST_WORK/croptest
rm -rf "$CRT" && mkdir -p "$CRT/mut"
LFCC="gcc -O1 -g -fsanitize=address,undefined -std=gnu11 -DX7_HEADLESS -Wall -Wextra -Wno-unused-parameter"
crop_check() {	# crop_check <croptest binary> <log>
	python3 -B - "$1" <<'EOF' >"$2" 2>&1
import subprocess, sys
out = subprocess.run([sys.argv[1]], capture_output=True, text=True).stdout
rows = [l.split() for l in out.splitlines() if l.startswith('crop ')]
fails = 0

def ck(ok, msg):
    global fails
    print(('ok: ' if ok else 'FAIL: ') + msg)
    fails += not ok

def mk(area, w, h):
    """tools/frontend/mklabel.py's centre crop, as fractions of the picture"""
    if w / h > area:                # too wide: crop the sides
        k = h * area / w
        return ((1 - k) / 2, (1 + k) / 2, 0.0, 1.0)
    k = w / area / h                # too tall: crop the top and bottom
    return (0.0, 1.0, (1 - k) / 2, (1 + k) / 2)

bad = []
stretch = []
n = 0
for r in rows:
    area, w, h = float(r[1]), int(r[2]), int(r[3])
    uv = [float(v) for v in r[4:8]]
    if area <= 0 or w <= 0 or h <= 0:
        continue
    n += 1
    want = mk(area, w, h)
    if max(abs(a - b) for a, b in zip(uv, want)) > 2e-5:
        bad.append((area, w, h, uv, want))
    # what is shown has the area's shape: no stretching
    shown = (uv[1] - uv[0]) * w / ((uv[3] - uv[2]) * h)
    if abs(shown / area - 1) > 1e-3:
        stretch.append((area, w, h, shown))
    if not (0 <= uv[0] <= uv[1] <= 1 and 0 <= uv[2] <= uv[3] <= 1):
        bad.append((area, w, h, uv, 'outside the picture'))
ck(n >= 100 and not bad, '%d picture/area pairs cut as mklabel.py does '
   '(%s)' % (n, bad[:2]))
ck(not stretch, 'what is shown has the area\'s own shape in every case '
   '(%s)' % (stretch[:2],))
def row(area, w, h):
    for r in rows:
        if float(r[1]) == area and int(r[2]) == w and int(r[3]) == h:
            return [float(v) for v in r[4:8]]
u = row(2.0, 128, 96)       # a tall-ish picture on a wide area
ck(u and u[0] == 0 and u[1] == 1 and abs(u[3] - u[2] - 2 / 3) < 1e-5 and
   abs(u[2] + u[3] - 1) < 1e-6,
   'a tall picture on a wide area (128x96 on 2.0): all of its width, '
   '2/3 of its height, centred: %s' % (u,))
u = row(0.5, 128, 96)       # a wide picture on a tall area
ck(u and u[2] == 0 and u[3] == 1 and abs(u[1] - u[0] - 0.375) < 1e-5 and
   abs(u[0] + u[1] - 1) < 1e-6,
   'a wide picture on a tall area (128x96 on 0.5): all of its height, '
   '3/8 of its width, centred: %s' % (u,))
u = row(1.0, 100, 100)
ck(u == [0.0, 1.0, 0.0, 1.0], 'an exact match (100x100 on 1.0): all of it')
u = row(2.0, 128, 64)
ck(u == [0.0, 1.0, 0.0, 1.0], 'the default label on a 2.0 area: all of it')
for a, w, h in ((0, 128, 64), (1.5, 0, 64), (-1, 64, 64)):
    r = [x for x in rows if float(x[1]) == a and int(x[2]) == w][0]
    ck([float(v) for v in r[4:8]] == [0.0, 1.0, 0.0, 1.0],
       'area %g, picture %dx%d: no shape to match, all of it' % (a, w, h))
# the placeholder's title bar: kept only where the crop shows all of it
# (u 15/128 .. 113/128, v 6/64 .. 14/64 of the 128 x 64 picture)
def bar_kept(area):
    uv = mk(area, 128, 64)
    return (uv[0] <= 15 / 128 and uv[1] >= 113 / 128 and
            uv[2] <= 6 / 64 and uv[3] >= 14 / 64)
bars = []
for l in out.splitlines():
    f = l.split()
    if f and f[0] == 'bar':
        bars.append((float(f[1]), int(f[2])))
wrong = [(a, k) for a, k in bars if k != bar_kept(a)]
ck(len(bars) >= 25 and not wrong, '%d label shapes: the title bar kept '
   'exactly where the crop shows all of it (wrong: %s)' % (len(bars), wrong))
ck(dict(bars).get(2.2857) == 1 and dict(bars).get(1.8943) == 1 and
   dict(bars).get(2.0) == 1, 'wide labels keep it (SNES 2.29, GBA 1.89, '
   'the 2.0 of the picture itself)')
ck(all(dict(bars).get(a) == 0 for a in (1.0, 1.1088, 0.8241, 0.685, 1.3333,
                                        3.274, 2.6154)),
   'a disc, a Game Boy, a Mega Drive, a card, a 4:3 and the very wide '
   '(Master System, FDS) lose it')
kv = {}
for l in out.splitlines():
    f = l.split()
    if f and f[0] in ('label', 'same_wide', 'plain_other', 'same_pic', 'null',
                      'barpx'):
        kv[f[0]] = [int(v) for v in f[1:]]
ck(kv.get('label') == [1, 128, 64] and kv.get('same_wide') == [1],
   'a wide label samples the placeholder as built (the same picture)')
ck(kv.get('plain_other') == [1], 'a label that is not wide samples another '
   'copy of it')
ck(kv.get('same_pic') == [1] and kv.get('null') == [1],
   'any other picture, and no picture, are left as they are')
b = kv.get('barpx')
ck(b and b[0] == b[1] == b[2], 'the copy differs from the placeholder in '
   'the bar\'s pixels and nowhere else (%s)' % (b,))
print('croptest: %s' % ('PASS' if not fails else 'FAIL'))
sys.exit(1 if fails else 0)
EOF
}
# shellcheck disable=SC2086 # the flags
if $LFCC -I"$SRC" -o "$CRT/bin" "$PGDIR/croptest.c" -lm 2>"$LOG/croptest.log"; then
	crop_check "$CRT/bin" "$LOG/croptest.out" || fail=1
	grep -E '^(ok|FAIL)' "$LOG/croptest.out"
	# the check itself: the old rule, the axes swapped, must fail it
	sed 's/^\tif (area > ta) {/\tif (area <= ta) {/' "$SRC/r3d.c" >"$CRT/mut/r3d.c"
	if cmp -s "$SRC/r3d.c" "$CRT/mut/r3d.c"; then
		echo "FAIL: crop test: the swapped copy of r3d_crop_rect() no longer applies (update labelfit.sh)"
		fail=1
	# shellcheck disable=SC2086
	elif $LFCC -I"$CRT/mut" -I"$SRC" -o "$CRT/bin-mut" "$PGDIR/croptest.c" \
	    -lm 2>>"$LOG/croptest.log" &&
	    ! crop_check "$CRT/bin-mut" "$LOG/croptest-mut.out"; then
		echo "ok: r3d_crop_rect() with the axes swapped (the old bug) fails the check ($(grep -c '^FAIL' "$LOG/croptest-mut.out") failures)"
	else
		echo "FAIL: r3d_crop_rect() with the axes swapped passes the check"
		fail=1
	fi
else
	echo "FAIL: croptest build"; cat "$LOG/croptest.log"; fail=1
fi

echo "== LF: the Ports box art on the microSD label, in the frontend =="
# the arts: a square floppy-like one with a yellow body (transparent
# corners), a wide, a tall one, and one of the label's own shape
python3 -B - "$LFT/art" <<'EOF'
import os, struct, sys, zlib
d = sys.argv[1]
os.makedirs(d, exist_ok=True)
def png(name, w, h, px, alpha=False):
    raw = b''.join(b'\0' + b''.join(bytes(px(x, y)) for x in range(w))
                   for y in range(h))
    def chunk(t, c):
        return (struct.pack('>I', len(c)) + t + c +
                struct.pack('>I', zlib.crc32(t + c) & 0xffffffff))
    open(os.path.join(d, name), 'wb').write(
        b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack(
            '>IIBBBBB', w, h, 8, 6 if alpha else 2, 0, 0, 0)) +
        chunk(b'IDAT', zlib.compress(raw)) + chunk(b'IEND', b''))
Y = (240, 200, 60)
png('square.png', 200, 200, lambda x, y: Y + (0 if x < 12 and y < 12 else 255,),
    alpha=True)
png('wide.png', 300, 100, lambda x, y: Y)
png('tall.png', 100, 300, lambda x, y: Y)
png('near.png', 137, 200, lambda x, y: Y)
EOF
lf_tree() {	# lf_tree <art> <settings...>
	local a=$1
	shift
	mktree "$PGROOT"
	ports_fixture "$PGROOT" small || { echo "FAIL: no ports fixture"; fail=1; return 1; }
	cp "$LFT/art/$a.png" "$PGROOT/share/roms/ports/2048/boxart.png"
	[ $# -gt 0 ] && printf '%s\n' "$@" >>"$PGROOT/share/system/x7-settings.cfg"
}
. "$PGDIR/portsfix.sh"
for a in square wide tall near; do
	lf_tree $a theme=light || continue
	# Ports: Left from Home's first system; A opens it
	run lf-$a "$PGROOT" "w300,L,w900,A,w1300,sLF-$a,q" X7FE_THUMB_WAIT=1
done
python3 -B - "$OUT" "$LOG" <<'EOF' || fail=1
import os, re, sys
out, log = sys.argv[1:]
fails = 0

def ck(ok, msg):
    global fails
    print(('ok: ' if ok else 'FAIL: ') + msg)
    fails += not ok

def shot(n):
    with open(os.path.join(out, n + '.ppm'), 'rb') as f:
        d = f.read().split(b'\n', 3)[3]
    return lambda x, y: tuple(d[(y * 640 + x) * 3:(y * 640 + x) * 3 + 3])

def err(a):
    return open(os.path.join(log, 'lf-%s.err' % a), errors='replace').read()

for a, want in (('square', '200x200'), ('wide', None), ('tall', None),
                ('near', None)):
    e = err(a)
    m = re.findall(r'x7fe: port art fitted (\d+x\d+) -> label (\d+x\d+) '
                   r'\(aspect ([\d.]+)\)', e)
    if a == 'near':
        ck(not m, 'a box art of the label\'s own shape is not fitted (left '
           'to the crop)')
    else:
        ck(m and m[0][1] == '99x144' and m[0][2] == '0.685',
           '%s box art: fitted to a 99 x 144 texture of the card\'s label '
           '(aspect 0.685): %s' % (a, m[:1]))

def band(a):
    """the card's rows of the Game page (the middle of the screen): the
    first row with the card's plastic or art against the page, and the
    first with the art's yellow"""
    p = shot('LF-' + a)
    top = ytop = None
    for y in range(80, 340):
        row = [p(x, y) for x in range(180, 460)]
        if top is None and any(c != (255, 255, 255) for c in row):
            top = y
        if ytop is None and any(c[0] > 150 and c[1] > 110 and c[2] < 90
                                for c in row):
            ytop = y
    return top, ytop

# the card has a rim round its label: an art of the label's own shape
# (cropped, filling it) shows how far the picture starts under the card's
# top; the square one, fitted, starts a bar lower
top, ytop = band('near')
ck(top is not None and ytop is not None and ytop - top <= 16,
   'an art of the label\'s own shape fills the label to its top (card from '
   'row %s, the picture from row %s)' % (top, ytop))
rim = ytop - top
top, ytop = band('square')
ck(top is not None and ytop is not None and ytop - top >= rim + 12,
   'square art: bars of the card\'s colour above the picture (card from '
   'row %s, the picture from row %s, the rim alone %d)' % (top, ytop, rim))
sys.exit(1 if fails else 0)
EOF
if [ -n "${LF_ALONE:-}" ]; then
	echo "== labelfit: $([ "$fail" -eq 0 ] && echo PASS || echo FAIL) =="
	exit "$fail"
fi

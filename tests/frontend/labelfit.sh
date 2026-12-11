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

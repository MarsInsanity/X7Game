# SPDX-License-Identifier: GPL-3.0-or-later
"""Amstrad CPC 464 (1984), the keyboard unit (no monitor), low-poly, with
its built-in cassette deck (the "Datacorder") at the right end.

Real size 55.7 x 16.2 x 6.6 cm (W x D x H): the V&A's record of its CPC 464
(museum no. B.4-2016: "Keyboard height: 66mm, width: 557mm, depth: 162mm");
other listings round it to 565 x 170 x 70 mm. Laid out from the Commons
photos "Amstrad CPC464.jpg" (from the front, with the monitor), "Amstrad
CPC 464.jpg" (from above the front), "Amstrad CPC 464 (1984) 1.jpg" and
"(1984) 2.jpg" (the wedge seen from the left end) and "Amstrad CPC
cassette deck.jpg" (the deck with its lid up and a tape in it). What makes
it read as the 464:
  * a long, black wedge: 6.0 cm at the back (6.6 over the cursor keys
    there), falling to 3.4 cm at the front (the front and the slope are
    estimated from the photos), the back edge ribbed (vents)
  * on the left the full-travel keyboard, black keys with the coloured
    ones of the real machine: red ESC; green TAB, CAPS LOCK, both SHIFTs,
    DEL, CTRL and COPY; the big blue ENTER (and the keypad's small one);
    the long space bar; behind it a black name plate (its lettering and
    the logo left out) with the red power light at its right end
  * in the middle the cursor keys in a cross round COPY, the 12-key
    numeric keypad under them
  * on the right the Datacorder: the smoked lid over the cassette, the
    tape counter behind it, a panel in front of it with its red and green
    bars, and the six piano keys along the front, the first one red (REC)

The deck (CPC 464 manual, chapter 2: "At the right hand end of the
keyboard unit you will find the cassette datacorder"; [STOP/EJECT] "the
cassette lid will open"; the [PLAY] key "in the row at the front of the
Datacorder"; insert the cassette "with the SIDE 1 printing uppermost",
"the record protection tabs in the rear of the cassette", "the aperture on
the front of the cassette"; "Close the lid until it latches shut"; and the
Commons photo of the deck with its lid up): the lid is hinged along its
back edge and its front edge springs up; the cassette rides in the lid,
pushed in from the front along it, label side up, the open edge with the
tape first towards the front of the computer, where the heads are;
closing the lid lays it on the hub spindles. The lid, its window and
holder are the moving part "lid"; its top lies in the wedge's slope.

The system file systems/amstradcpc.json is written by this script too, so
the path follows the lid's hinge exactly.
"""
import json
import math
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model, glass, ROOT  # noqa: E402

CASE = (66, 65, 66)           # the black case (charcoal in photos)
KEY = (33, 32, 33)            # black keys
GAP = (16, 16, 16)            # between the keys
PLATE = (25, 24, 25)          # the name plate, the counter
GREEN = (84, 170, 92)         # green keys, panel bar
RED = (204, 36, 36)           # ESC, REC, power light, panel bars
BLUE = (44, 92, 186)          # ENTER
DARK = (12, 12, 14)           # well under the panel, sockets, vents
FLOOR = (49, 48, 49)          # the deck's chassis, the lid's holder
METAL = (176, 178, 184)       # head, counter button
SPINDLE = (40, 40, 44)        # the black hub spindles (Commons deck photo)
SMOKE = glass((44, 44, 52), 0.5)     # the lid's window

W2 = 27.85                    # half width
D = 16.2                      # depth; z = zb - D/2 (zb from the back)
HB = 5.95                     # height of the case at the back (6.6 over the keys)
HF = 3.4                      # ... at the front
ZB_BAND = 1.0                 # the flat ribbed band along the back
SLOPE = (HB - HF) / (D - ZB_BAND)


def Z(zb):
    return zb - D / 2


def top(zb):
    """Height of the wedge's top at zb."""
    return HB if zb <= ZB_BAND else HB - (zb - ZB_BAND) * SLOPE


# the Datacorder: the lid's opening, the well under it
DX0, DX1 = 13.0, 25.6         # the opening (x): 40.85 .. 53.45 cm from the left end
DZB0, DZB1 = 2.3, 9.4         # ... (zb): the lid, 7.1 deep
LIP_UNDER = 3.9               # the panel in front of the lid: its underside
WELL_ZB1 = 10.6               # the well runs on under the panel to here (the heads)
FLOOR_Y = 2.5
GAPW = 0.05

HINGE_Z, HINGE_Y = Z(DZB0 + GAPW), top(DZB0 + GAPW)
LID_Z1 = Z(DZB1)
PLATE_T = 0.25
TILT = math.degrees(math.atan(SLOPE))        # the lid lies in the slope
OPEN = -38.0                                 # how far it opens (front up)

CX = (DX0 + DX1) / 2                         # the cassette in the middle of the lid
C_HEAD = LID_Z1 - 0.1
C_Y = HINGE_Y - PLATE_T - 0.64
RAIL_IN, RAIL_T = 5.14, 0.12
RAIL_Y0 = HINGE_Y - 1.5
LEDGE_Y = C_Y - 0.43 - 0.03

m = Model('amstradcpc', 'console')


def strip(prof, x0, x1, col=CASE):
    """Extrude the edges of a side profile (zb, y), back to front over the
    top, across x0..x1."""
    for i in range(len(prof) - 1):
        (za, ya), (zb, yb) = prof[i], prof[i + 1]
        za, zb = Z(za), Z(zb)
        m.polygon([(x0, ya, za), (x1, ya, za), (x1, yb, zb), (x0, yb, zb)], col,
                  normal=(0, zb - za, -(yb - ya)))


def on_top(x0, x1, zb0, zb1, col, lift=0.02):
    """A flat patch on the top (zb0 at the back)."""
    k = math.sqrt(1 + SLOPE * SLOPE)
    pts = [(x0, zb1), (x1, zb1), (x1, zb0), (x0, zb0)]
    m.polygon([(x, top(z) + lift * k, Z(z)) for x, z in pts], col)


# ---------------------------------------------------------------- the body
prof = [(0.0, 0.0), (0.0, HB), (ZB_BAND, HB), (D, HF), (D, 0.0)]
strip(prof, -W2, DX0)
strip(prof, DX1, W2)
strip([(0.0, 0.0), (0.0, HB), (ZB_BAND, HB), (DZB0, top(DZB0))], DX0, DX1)
strip([(DZB1, top(DZB1)), (D, HF), (D, 0.0)], DX0, DX1)
for x, nx in ((-W2, -1), (W2, 1)):
    m.polygon([(x, y, Z(z)) for z, y in prof], CASE, normal=(nx, 0, 0))

# ---------------------------------------------------------------- the well
m.polygon([(DX0, FLOOR_Y, Z(DZB0)), (DX1, FLOOR_Y, Z(DZB0)), (DX1, top(DZB0), Z(DZB0)),
           (DX0, top(DZB0), Z(DZB0))], CASE, normal=(0, 0, 1))
m.polygon([(DX0, LIP_UNDER, Z(DZB1)), (DX1, LIP_UNDER, Z(DZB1)), (DX1, top(DZB1), Z(DZB1)),
           (DX0, top(DZB1), Z(DZB1))], CASE, normal=(0, 0, -1))
m.polygon([(DX0, FLOOR_Y, Z(WELL_ZB1)), (DX1, FLOOR_Y, Z(WELL_ZB1)), (DX1, LIP_UNDER, Z(WELL_ZB1)),
           (DX0, LIP_UNDER, Z(WELL_ZB1))], DARK, normal=(0, 0, -1))
side = [(DZB0, FLOOR_Y), (DZB0, top(DZB0)), (DZB1, top(DZB1)), (DZB1, LIP_UNDER), (WELL_ZB1, LIP_UNDER),
        (WELL_ZB1, FLOOR_Y)]
for x, nx in ((DX0, 1), (DX1, -1)):
    m.polygon([(x, y, Z(z)) for z, y in side], CASE, normal=(nx, 0, 0))
m.polygon([(DX0, FLOOR_Y, Z(DZB0)), (DX0, FLOOR_Y, Z(WELL_ZB1)), (DX1, FLOOR_Y, Z(WELL_ZB1)),
           (DX1, FLOOR_Y, Z(DZB0))], FLOOR, normal=(0, 1, 0))


def lid_frame(p, deg=TILT):
    """A point of the lid's level frame, turned deg about the hinge."""
    a = math.radians(deg)
    dy, dz = p[1] - HINGE_Y, p[2] - HINGE_Z
    return (p[0], HINGE_Y + dy * math.cos(a) - dz * math.sin(a), HINGE_Z + dy * math.sin(a) + dz * math.cos(a))


# the mechanism: hub spindles under the hubs, the head under the panel
for sx in (-1, 1):
    hx = CX + sx * 2.125
    hub = lid_frame((hx, LEDGE_Y, C_HEAD - 3.48 - 0.02))
    m.cylinder(hx, hub[2], 0.36, FLOOR_Y, hub[1] - 0.15, SPINDLE, segments=5, bottom=False)
m.box(CX - 0.6, FLOOR_Y, Z(DZB1) + 0.1, CX + 0.6, 3.6, Z(DZB1) + 0.7, METAL,
      faces={'bottom': None, 'front': None, 'left': None, 'right': None})

# ---------------------------------------------------------------- the lid (moving part)
with m.part('lid'):
    first = len(m.tris)
    x0, x1 = DX0 + GAPW, DX1 - GAPW
    zt0, zt1 = HINGE_Z, LID_Z1
    yt, yu = HINGE_Y, HINGE_Y - PLATE_T
    wx0, wx1, wz0, wz1 = x0 + 0.5, x1 - 0.5, zt0 + 0.35, zt1 - 0.45      # the window
    for a, b, c, d in ((x0, zt0, x1, wz0), (x0, wz0, wx0, wz1), (wx1, wz0, x1, wz1), (x0, wz1, x1, zt1)):
        m.polygon([(a, yt, b), (a, yt, d), (c, yt, d), (c, yt, b)], CASE, normal=(0, 1, 0))
        m.polygon([(a, yu, b), (c, yu, b), (c, yu, d), (a, yu, d)], CASE, normal=(0, -1, 0))
    m.polygon([(wx0, yt - 0.05, wz0), (wx0, yt - 0.05, wz1), (wx1, yt - 0.05, wz1), (wx1, yt - 0.05, wz0)],
              SMOKE, normal=(0, 1, 0))
    m.polygon([(wx0, yu, wz0), (wx1, yu, wz0), (wx1, yt, wz0), (wx0, yt, wz0)], CASE, normal=(0, 0, 1))
    m.polygon([(wx0, yu, wz1), (wx0, yt, wz1), (wx1, yt, wz1), (wx1, yu, wz1)], CASE, normal=(0, 0, -1))
    m.polygon([(wx0, yu, wz0), (wx0, yt, wz0), (wx0, yt, wz1), (wx0, yu, wz1)], CASE, normal=(1, 0, 0))
    m.polygon([(wx1, yu, wz0), (wx1, yu, wz1), (wx1, yt, wz1), (wx1, yt, wz0)], CASE, normal=(-1, 0, 0))
    m.polygon([(x0, yu, zt1), (x1, yu, zt1), (x1, yt, zt1), (x0, yt, zt1)], CASE, normal=(0, 0, 1))
    m.polygon([(x0, yu, zt0), (x0, yt, zt0), (x1, yt, zt0), (x1, yu, zt0)], CASE, normal=(0, 0, -1))
    m.polygon([(x0, yu, zt0), (x0, yu, zt1), (x0, yt, zt1), (x0, yt, zt0)], CASE, normal=(-1, 0, 0))
    m.polygon([(x1, yu, zt1), (x1, yu, zt0), (x1, yt, zt0), (x1, yt, zt1)], CASE, normal=(1, 0, 0))
    # the holder: a rail each side with a ledge under the cassette, a back stop
    rz0, rz1 = zt0 + 0.4, C_HEAD - 0.2
    for sx in (-1, 1):
        xi = CX + sx * RAIL_IN
        xo = xi + sx * RAIL_T
        xl = xi - sx * 0.3
        lo, hi = sorted((xi, xo))
        m.box(lo, RAIL_Y0, rz0, hi, yu, rz1, FLOOR, faces={'bottom': None})
        lo, hi = sorted((xl, xi))
        m.box(lo, RAIL_Y0, rz0, hi, LEDGE_Y, rz1, FLOOR,
              faces={'bottom': None, 'back': None, ('left' if sx < 0 else 'right'): None})
    m.polygon([(CX - RAIL_IN, RAIL_Y0, rz0), (CX + RAIL_IN, RAIL_Y0, rz0), (CX + RAIL_IN, yu, rz0),
               (CX - RAIL_IN, yu, rz0)], FLOOR, normal=(0, 0, 1))
    lid_tris = list(range(first, len(m.tris)))
m.transform(lid_tris, lid_frame)

# ---------------------------------------------------------------- the keys
U = 1.86                      # key pitch
KX0 = -W2 + 2.6               # the main block's left edge
KEY_H = 0.95                  # key tops this far over the slope (at the row's back)
ROW0, ROWP, ROWD = 4.5, 1.81, 1.55   # first row (zb), row pitch, key depth


def key(xa, xb, r0, r1, col, gaps=(), back=False):
    """A key (or a run of keys, split by `gaps`) from xa to xb (model x),
    over rows r0..r1 (row 0 is the number row; negative rows lie behind).
    The gaps are drawn on the top only: their fronts hide behind the next
    row down the slope. A key's back is left out where the row behind
    hides it."""
    zb0 = ROW0 + r0 * ROWP
    zb1 = ROW0 + r1 * ROWP + ROWD
    yb = top(zb1) - 0.05
    yt = top(max(zb0, 0.0)) + KEY_H - 0.3
    m.box(xa, yb, Z(zb0), xb, yt, Z(zb1), col, faces={'bottom': None} if back else {'bottom': None, 'back': None})
    for x in gaps:
        m.decal_xz([(x - 0.13, Z(zb1)), (x + 0.13, Z(zb1)), (x + 0.13, Z(zb0)), (x - 0.13, Z(zb0))], yt, GAP)


def row(r, layout):
    """layout: (width in pitches, colour) for each key; runs of black keys
    become one block with gaps."""
    x = KX0
    run = []
    for w, col in layout + [(0, None)]:
        if col == KEY and w:
            run.append((x, x + w * U))
        else:
            if run:
                key(run[0][0] + 0.12, run[-1][1] - 0.12, r, r, KEY, [a for a, b in run[1:]], r in (0, 4))
                run = []
            if col is not None and w:
                key(x + 0.12, x + w * U - 0.12, r, r, col, back=r in (0, 4))
        x += w * U


row(0, [(1, RED)] + [(1, KEY)] * 13 + [(1.5, GREEN)])
row(1, [(1.5, GREEN)] + [(1, KEY)] * 12 + [(0.25, None)])
row(2, [(1.75, GREEN)] + [(1, KEY)] * 12)
key(KX0 + 13.75 * U + 0.12, KX0 + 15.5 * U - 0.12, 1, 2, BLUE)            # ENTER, over two rows
row(3, [(2.25, GREEN)] + [(1, KEY)] * 11 + [(2.25, GREEN)])
row(4, [(2.75, None)] + [(10, KEY)] + [(0.1, None), (1.4, GREEN)])

# the numeric keypad (rows 1-4) and the cursor keys round COPY
PX0 = KX0 + 15.5 * U + 1.6
for r in (1, 2, 3):
    key(PX0 + 0.12, PX0 + 3 * U - 0.12, r, r, KEY, [PX0 + U, PX0 + 2 * U], r == 1)
key(PX0 + 0.12, PX0 + 2 * U - 0.12, 4, 4, KEY, [PX0 + U])
key(PX0 + 2 * U + 0.12, PX0 + 3 * U - 0.12, 4, 4, BLUE)
cx = PX0 + 1.5 * U
for dx, r, col in ((0, 0, KEY), (-U, -1, KEY), (0, -1, GREEN), (U, -1, KEY), (0, -2, KEY)):
    key(cx + dx - U / 2 + 0.12, cx + dx + U / 2 - 0.12, r, r, col, back=dx != 0 or r == -2)

# ---------------------------------------------------------------- the deck's panel and keys
on_top(DX0 + 0.5, DX1 - 0.5, DZB1 + 0.5, DZB1 + 0.9, RED)                 # the red bar along the lid
on_top(DX0 + 0.6, DX0 + 4.2, DZB1 + 1.5, DZB1 + 2.0, GREEN)               # MONITOR
on_top(DX0 + 0.6, DX0 + 4.2, DZB1 + 2.4, DZB1 + 2.9, RED)
on_top(DX1 - 3.4, DX1 - 2.5, DZB1 + 1.3, DZB1 + 2.1, GREEN)
on_top(DX1 - 2.1, DX1 - 0.7, DZB1 + 1.5, DZB1 + 2.0, RED)
pz0, pz1 = 13.5, 15.5
pw = (DX1 - DX0 - 1.0) / 6
px = DX0 + 0.5
for i, col in ((0, RED), (1, KEY)):
    a = px + (0.06 if i == 0 else pw + 0.06)
    b = px + (pw - 0.06 if i == 0 else 6 * pw - 0.06)
    yb, yt = top(pz1) - 0.05, top(pz0) + 0.55
    m.box(a, yb, Z(pz0), b, yt, Z(pz1), col if i == 0 else PLATE, faces={'bottom': None})
    if i == 1:
        for k in range(2, 6):
            x = px + k * pw
            m.decal_xz([(x - 0.08, Z(pz1)), (x + 0.08, Z(pz1)), (x + 0.08, Z(pz0)), (x - 0.08, Z(pz0))], yt, DARK)

# ---------------------------------------------------------------- details
# the name plate behind the keys, the power light at its right end
on_top(KX0, KX0 + 15.5 * U, 1.6, 3.9, PLATE)
on_top(KX0 + 15.5 * U - 1.2, KX0 + 15.5 * U - 0.8, 2.3, 2.7, RED, lift=0.04)
# the tape counter and its reset button, behind the lid
on_top(DX0 + 0.6, DX0 + 2.8, 1.25, 2.15, PLATE)
on_top(DX0 + 3.2, DX0 + 3.8, 1.4, 2.0, METAL)
# the ribbed back edge
m.decal_xz([(-W2 + 0.3, Z(0.85)), (W2 - 0.3, Z(0.85)), (W2 - 0.3, Z(0.1)), (-W2 + 0.3, Z(0.1))], HB, DARK)
n = 14
for i in range(n):
    x = -W2 + 0.3 + (2 * W2 - 0.6) * (i + 0.5) / n
    m.decal_xz([(x - 0.5, Z(0.85)), (x + 0.5, Z(0.85)), (x + 0.5, Z(0.1)), (x - 0.5, Z(0.1))], HB, CASE, lift=0.04)
# the back: expansion, printer, joystick, monitor, power sockets
zb = Z(0) - 0.02
for x0, x1, y0, y1 in ((-24.0, -17.0, 1.2, 2.0), (-14.0, -8.0, 1.2, 2.0), (-4.0, -2.0, 1.2, 2.4),
                       (6.0, 8.0, 1.2, 2.8), (12.0, 13.0, 1.6, 2.4)):
    m.polygon([(x1, y0, zb), (x0, y0, zb), (x0, y1, zb), (x1, y1, zb)], DARK, normal=(0, 0, -1))
# the power slide switch on the right end
m.polygon([(W2 + 0.02, 1.5, Z(6.0)), (W2 + 0.02, 1.5, Z(8.0)), (W2 + 0.02, 2.2, Z(8.0)),
           (W2 + 0.02, 2.2, Z(6.0))], DARK, normal=(1, 0, 0))


# ---------------------------------------------------------------- the system file
def seated(deg):
    _, y, z = lid_frame((CX, C_Y, C_HEAD), deg)
    return {'pos': [round(CX, 3), round(y, 3), round(z, 3)], 'rot': [round(-90 + deg, 2), 0, 0]}


def system():
    open_deg = TILT + OPEN
    ready = seated(open_deg)
    a = math.radians(open_deg)
    out = 10.0                                # slid out along the open lid
    ready['pos'][1] = round(ready['pos'][1] - out * math.sin(a), 3)
    ready['pos'][2] = round(ready['pos'][2] + out * math.cos(a), 3)
    path = [ready, seated(open_deg)]
    n = 6
    for k in range(1, n + 1):
        path.append(seated(open_deg + (TILT - open_deg) * k / n))
    parts = {'lid': {'hinge': {'pivot': [0, round(HINGE_Y, 3), round(HINGE_Z, 3)], 'axis': [1, 0, 0],
                               'angle': OPEN}}}
    steps = [
        {'time': 0.35, 'open': ['lid']},
        {'time': 0.7, 'media': [0, 1]},
        {'time': 0.4, 'close': ['lid'], 'media': [1, len(path) - 1]},
    ]
    return '\n'.join([
        '{',
        '  "console": "../consoles/amstradcpc.obj",',
        '  "media": "../media/amstradcpc.obj",',
        '  "view": [45, 45],',
        '  "parts": {',
        ',\n'.join('    %s: %s' % (json.dumps(k), json.dumps(v)) for k, v in parts.items()),
        '  },',
        '  "path": [',
        ',\n'.join('    ' + json.dumps(p) for p in path),
        '  ],',
        '  "steps": [',
        ',\n'.join('    ' + json.dumps(st) for st in steps),
        '  ]',
        '}',
    ]) + '\n'


if __name__ == '__main__':
    print(m.stats())
    print(m.save())
    out = os.path.join(ROOT, 'assets', 'models', 'systems', 'amstradcpc.json')
    with open(out, 'w', newline='\n') as f:
        f.write(system())
    print(out)

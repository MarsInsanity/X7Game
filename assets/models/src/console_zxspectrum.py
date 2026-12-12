# SPDX-License-Identifier: GPL-3.0-or-later
"""ZX Spectrum +2 (the grey 128K +2, 1986), low-poly, with its built-in
cassette deck (the "Datacorder") at the right.

Real size 44.0 x 17.5 x 5.5 cm (W x D x H), from the period spec sheet
quoted by k1.spdns.de ("ZX Spectrum+2": 44 x 17.5 x 5.5 cm, 1.525 kg);
computersmuseum.com gives 440 x 175 x 50 mm. Laid out from the Commons
photos "SPECTRUM zx2.jpg" (straight from above), "ZX Spectrum Plus2
(retouched).jpg", "Sinclair ZX Spectrum +2 (54854019308).jpg" (a tape in
the deck) and a restorer's photos of both ends and the back. What makes it
read as the +2:
  * a wide, low, charcoal-grey slab; the top falls to the front in
    terraces, one per key row (the end faces show the staircase), from a
    raised band along the back
  * the back band: plain (the logos are left out), a groove along it, the
    red power light on its right half; its back edge is ribbed (vents)
  * the full-travel keyboard on the left (58 grey keys): five rows of
    keys, 13 keys wide (25.1 cm), wide CAPS SHIFT / EXTEND MODE keys and a
    four-key space bar; each row is one block split by gaps on top
  * the Datacorder on the right: a door 12.7 x 6.8 cm, its back two thirds
    a smoked window over the cassette, its front third a black plate (the
    rainbow "DATACORDER" lettering is left out); in front of it, on the
    case, the small azimuth hole above the tape head; and the six black
    piano keys in the front row, the first with a red dot (record)
  * the joystick ports and reset button on the left end, the sockets and
    a vent grille on the back

The deck (the +2 manual's chapters 3, 4 and part 20; the CPC 464 manual,
whose deck the +2 shares, 2.1-2.3; the photo of a +2 with the door open
on spectrumforeveryone.com, "Servicing your +2's Datacorder"): STOP/EJECT
pops the door open. It is hinged along its back edge, under the back band,
and its front edge (the plate) rises, uncovering the head, the capstan and
the pinch roller in front of the well, under the case's lip (only the head
is modelled). The cassette
rides in the door: it slides in from the front along the open door,
label side up, the open (tape) edge first towards the front, where the
head is; closing the door lays it on the two hub spindles. Seen through
the window the label reads upright, the hubs in its lower half (the
photo with a tape in). The door, its window and its holder rails are the
moving part "door"; the door's top follows the terraces, falling 4.2
degrees to the front.

The system file systems/zxspectrum.json is written by this script too, so
the path follows the door's hinge exactly.
"""
import json
import math
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model, glass, ROOT  # noqa: E402

CASE = (90, 92, 98)           # charcoal-grey case
KEY = (106, 108, 114)         # the keys, a little lighter
GAP = (36, 37, 40)            # between the keys
PIANO = (33, 32, 33)          # the deck's piano keys, the plate
RED = (214, 40, 40)           # power light, record dot
DARK = (25, 24, 25)           # the well, sockets, vents, the azimuth hole
FLOOR = (49, 48, 49)          # the deck's chassis
METAL = (176, 178, 184)       # head, capstan
SPINDLE = (224, 224, 222)     # the white hub spindles
SMOKE = glass((58, 58, 66), 0.375)   # the door's window

W2 = 22.0                     # half width
D = 17.5                      # depth; z = zb - D/2 (zb measured from the back)
HB = 5.5                      # height at the back band


def Z(zb):
    return zb - D / 2


# the terraces: (zb from, zb to, height); the back band first
TERR = [(0.0, 3.5, 5.5), (3.5, 5.5, 4.85), (5.5, 7.8, 4.6), (7.8, 9.85, 4.35),
        (9.85, 12.1, 4.1), (12.1, 14.1, 3.85), (14.1, D, 3.6)]

# the Datacorder: the door's opening in the top, the well under it
DX0, DX1 = 7.4, 20.1          # the opening (x)
DZB0, DZB1 = 3.5, 10.4        # ... (zb): from the back band to the front lip
LIP_UNDER = 3.6               # the lip in front of the door: its underside
WELL_ZB1 = 11.6               # the well runs on under the lip, to here (the head)
FLOOR_Y = 2.4                 # the well's floor
GAPW = 0.05                   # the door's gap all round

# the door, modelled level and then tilted 4.2 degrees about its hinge
HINGE_Z, HINGE_Y = Z(DZB0 + GAPW), 4.85     # hinge: the door's back top edge
DOOR_Z1 = Z(DZB1)                            # the door's front edge (level)
PLATE_T = 0.25                               # thickness of its top
TILT = math.degrees(math.atan2(0.5, DOOR_Z1 - HINGE_Z))   # its top falls 0.5 to the front
OPEN = -32.0                                 # how far it opens (front up)

# the cassette in the door (level frame): centre, head edge, centre plane.
# It sits left of the door's middle: over the head, under the azimuth hole
# (the photo from above puts the hole and the hubs' middle 34.6-34.8 cm
# from the left end, the window's middle at 35.7)
CX = 12.85
C_HEAD = DOOR_Z1 - 0.1
C_Y = HINGE_Y - PLATE_T - 0.64               # its highest point (0.62) just under the top
RAIL_IN = 5.14                               # holder rails: inner faces at CX +- this
RAIL_T = 0.12
RAIL_Y0 = 3.35                               # rails' bottom, ledges' top below
LEDGE_Y = C_Y - 0.43 - 0.03                  # ... under the shell (0.43 below its centre)

m = Model('zxspectrum', 'console')


def strip(prof, x0, x1, col=CASE, skip=()):
    """Extrude the edges of a side profile (zb, y), running back to front
    over the top, across x0..x1."""
    for i in range(len(prof) - 1):
        if i in skip:
            continue
        (za, ya), (zb, yb) = prof[i], prof[i + 1]
        za, zb = Z(za), Z(zb)
        m.polygon([(x0, ya, za), (x1, ya, za), (x1, yb, zb), (x0, yb, zb)], col,
                  normal=(0, zb - za, -(yb - ya)))


def full_profile():
    p = [(0.0, 0.0)]
    for z0, z1, y in TERR:
        p += [(z0, y), (z1, y)]
    p.append((D, 0.0))
    return p


def height_at(zb):
    for z0, z1, y in TERR:
        if z0 <= zb < z1:
            return y
    return TERR[-1][2]


# ---------------------------------------------------------------- the body
prof = full_profile()
strip(prof, -W2, DX0)                       # the keyboard part
strip(prof, DX1, W2)                        # right of the deck
# the deck's column: the back band, then the lip and the terraces in front
col_back = [(0.0, 0.0), (0.0, HB), (DZB0, HB), (DZB0, height_at(DZB0))]
strip(col_back[:3], DX0, DX1)
col_front = [(DZB1, height_at(DZB1))] + [p for p in prof if p[0] > DZB1]
strip(col_front, DX0, DX1)
# the end faces
for x, nx in ((-W2, -1), (W2, 1)):
    m.polygon([(x, y, Z(z)) for z, y in prof], CASE, normal=(nx, 0, 0))

# ---------------------------------------------------------------- the well
# its back wall carries the back band's front face down to the floor
m.polygon([(DX0, FLOOR_Y, Z(DZB0)), (DX1, FLOOR_Y, Z(DZB0)), (DX1, HB, Z(DZB0)), (DX0, HB, Z(DZB0))],
          CASE, normal=(0, 0, 1))
# the lip in front of the door: its back face, then the well under it
m.polygon([(DX0, LIP_UNDER, Z(DZB1)), (DX1, LIP_UNDER, Z(DZB1)), (DX1, height_at(DZB1), Z(DZB1)),
           (DX0, height_at(DZB1), Z(DZB1))], CASE, normal=(0, 0, -1))
m.polygon([(DX0, FLOOR_Y, Z(WELL_ZB1)), (DX1, FLOOR_Y, Z(WELL_ZB1)), (DX1, LIP_UNDER, Z(WELL_ZB1)),
           (DX0, LIP_UNDER, Z(WELL_ZB1))], DARK, normal=(0, 0, -1))
# the side walls: up to the terraces beside the door, the lip in front
side = [(DZB0, FLOOR_Y)]
for z0, z1, y in TERR[1:]:
    a, b = max(z0, DZB0), min(z1, DZB1)
    if a < b:
        side += [(a, y), (b, y)]
side += [(DZB1, LIP_UNDER), (WELL_ZB1, LIP_UNDER), (WELL_ZB1, FLOOR_Y)]
for x, nx in ((DX0, 1), (DX1, -1)):
    m.polygon([(x, y, Z(z)) for z, y in side], CASE, normal=(nx, 0, 0))
m.polygon([(DX0, FLOOR_Y, Z(DZB0)), (DX0, FLOOR_Y, Z(WELL_ZB1)), (DX1, FLOOR_Y, Z(WELL_ZB1)),
           (DX1, FLOOR_Y, Z(DZB0))], FLOOR, normal=(0, 1, 0))


def door_frame(p):
    """A point of the door's level frame, tilted to the closed door."""
    a = math.radians(TILT)
    dy, dz = p[1] - HINGE_Y, p[2] - HINGE_Z
    return (p[0], HINGE_Y + dy * math.cos(a) - dz * math.sin(a), HINGE_Z + dy * math.sin(a) + dz * math.cos(a))


# the mechanism: hub spindles under the cassette's hubs, the head under
# the lip, in front of the cassette's open edge
for sx in (-1, 1):
    hx = CX + sx * 2.125
    hub = door_frame((hx, LEDGE_Y, C_HEAD - 3.48 - 0.02))
    m.cylinder(hx, hub[2], 0.36, FLOOR_Y, hub[1] - 0.15, SPINDLE, segments=5, bottom=False)
head_x = CX
m.box(head_x - 0.6, FLOOR_Y, Z(DZB1) + 0.1, head_x + 0.6, 3.3, Z(DZB1) + 0.7, METAL, faces={'bottom': None})

# ---------------------------------------------------------------- the door (moving part)
with m.part('door'):
    first = len(m.tris)
    x0, x1 = DX0 + GAPW, DX1 - GAPW
    zt0, zt1 = HINGE_Z, DOOR_Z1               # back, front
    yt, yu = HINGE_Y, HINGE_Y - PLATE_T       # top, underside
    wx0, wx1, wz0, wz1 = x0 + 0.45, x1 - 0.45, zt0 + 0.25, Z(8.0)   # the window
    # the top: a frame round the window, the plate in front
    for a, b, c, d in ((x0, zt0, x1, wz0), (x0, wz0, wx0, wz1), (wx1, wz0, x1, wz1), (x0, wz1, x1, zt1)):
        m.polygon([(a, yt, b), (a, yt, d), (c, yt, d), (c, yt, b)], CASE, normal=(0, 1, 0))
        m.polygon([(a, yu, b), (c, yu, b), (c, yu, d), (a, yu, d)], CASE, normal=(0, -1, 0))
    m.polygon([(wx0, yt - 0.05, wz0), (wx0, yt - 0.05, wz1), (wx1, yt - 0.05, wz1), (wx1, yt - 0.05, wz0)],
              SMOKE, normal=(0, 1, 0))
    # the window's edges, inwards
    m.polygon([(wx0, yu, wz0), (wx1, yu, wz0), (wx1, yt, wz0), (wx0, yt, wz0)], CASE, normal=(0, 0, 1))
    m.polygon([(wx0, yu, wz1), (wx0, yt, wz1), (wx1, yt, wz1), (wx1, yu, wz1)], CASE, normal=(0, 0, -1))
    m.polygon([(wx0, yu, wz0), (wx0, yt, wz0), (wx0, yt, wz1), (wx0, yu, wz1)], CASE, normal=(1, 0, 0))
    m.polygon([(wx1, yu, wz0), (wx1, yu, wz1), (wx1, yt, wz1), (wx1, yt, wz0)], CASE, normal=(-1, 0, 0))
    m.decal_xz([(x0 + 0.2, wz1 + 0.12), (x1 - 0.2, wz1 + 0.12), (x1 - 0.2, zt1 - 0.15), (x0 + 0.2, zt1 - 0.15)],
               yt, PIANO)
    # the top's edges
    m.polygon([(x0, yu, zt1), (x1, yu, zt1), (x1, yt, zt1), (x0, yt, zt1)], CASE, normal=(0, 0, 1))
    m.polygon([(x0, yu, zt0), (x0, yt, zt0), (x1, yt, zt0), (x1, yu, zt0)], CASE, normal=(0, 0, -1))
    m.polygon([(x0, yu, zt0), (x0, yu, zt1), (x0, yt, zt1), (x0, yt, zt0)], CASE, normal=(-1, 0, 0))
    m.polygon([(x1, yu, zt1), (x1, yu, zt0), (x1, yt, zt0), (x1, yt, zt1)], CASE, normal=(1, 0, 0))
    # the holder: a rail each side with a ledge under the cassette, a back stop
    rz0, rz1 = zt0 + 0.15, C_HEAD - 0.2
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
    door_tris = list(range(first, len(m.tris)))
m.transform(door_tris, door_frame)

# ---------------------------------------------------------------- the keyboard
U = 1.93                      # key pitch
KX0 = -W2 + 2.1               # left edge of the rows
KEY_H = 0.75                  # keys stand this far above their terrace
ROWS = [  # (terrace index, key widths in pitches)
    (2, [1] * 13),
    (3, [1] * 13),
    (4, [1.5, 1] + [1] * 9 + [1.5]),
    (5, [2, 1] + [1] * 7 + [1, 2]),
    (6, [1] * 5 + [4] + [1] * 4),
]
for ti, widths in ROWS:
    z0, z1, y = TERR[ti]
    kz0, kz1 = z0 + 0.25, min(z1, z0 + 2.1) - 0.25
    xr = KX0 + U * sum(widths)
    m.box(KX0, y, Z(kz0), xr, y + KEY_H, Z(kz1), KEY, faces={'bottom': None})
    x = KX0
    for w in widths[:-1]:
        x += U * w
        m.decal_xz([(x - 0.14, Z(kz1)), (x + 0.14, Z(kz1)), (x + 0.14, Z(kz0)), (x - 0.14, Z(kz0))],
                   y + KEY_H, GAP)
        if ti == 6:   # the other rows' fronts hide behind the row in front
            m.decal_xy([(x - 0.12, y + 0.05), (x + 0.12, y + 0.05), (x + 0.12, y + KEY_H), (x - 0.12, y + KEY_H)],
                       Z(kz1), GAP)

# the deck's six piano keys, in the front row
z0, z1, y = TERR[6]
pz0, pz1 = Z(z0 + 0.25), Z(z0 + 1.95)
px0, pw = 8.8, 10.2 / 6
m.box(px0, y, pz0, px0 + 6 * pw, y + 0.8, pz1, PIANO, faces={'bottom': None})
for i in range(1, 6):
    x = px0 + i * pw
    m.decal_xz([(x - 0.08, pz1), (x + 0.08, pz1), (x + 0.08, pz0), (x - 0.08, pz0)], y + 0.8, DARK)
    m.decal_xy([(x - 0.08, y + 0.05), (x + 0.08, y + 0.05), (x + 0.08, y + 0.8), (x - 0.08, y + 0.8)], pz1, DARK)
m.decal_xz([(px0 + pw / 2 - 0.2, pz1 - 0.6), (px0 + pw / 2 + 0.2, pz1 - 0.6), (px0 + pw / 2 + 0.2, pz1 - 1.0),
            (px0 + pw / 2 - 0.2, pz1 - 1.0)], y + 0.8, RED)

# ---------------------------------------------------------------- details
# the back band: the groove under the (left out) logos, the power light,
# the ribbed back edge
m.decal_xz([(-W2 + 0.6, Z(2.5)), (W2 - 0.6, Z(2.5)), (W2 - 0.6, Z(2.38)), (-W2 + 0.6, Z(2.38))], HB, GAP)
m.decal_xz([(6.1, Z(2.0)), (6.5, Z(2.0)), (6.5, Z(1.75)), (6.1, Z(1.75))], HB, RED)
m.decal_xz([(-W2 + 0.3, Z(0.45)), (W2 - 0.3, Z(0.45)), (W2 - 0.3, Z(0.05)), (-W2 + 0.3, Z(0.05))], HB, DARK)
n = 22
for i in range(n):
    x = -W2 + 0.3 + (2 * W2 - 0.6) * (i + 0.5) / n
    m.decal_xz([(x - 0.35, Z(0.45)), (x + 0.35, Z(0.45)), (x + 0.35, Z(0.05)), (x - 0.35, Z(0.05))],
               HB, CASE, lift=0.04)
# the azimuth hole in the lip, over the head
m.decal_xz([(head_x - 0.15, Z(11.25)), (head_x + 0.15, Z(11.25)), (head_x + 0.15, Z(10.95)),
            (head_x - 0.15, Z(10.95))], height_at(11.0), DARK)
# the left end: the two joystick ports and the reset button
for zb0, zb1 in ((8.0, 10.0), (11.0, 13.0)):
    m.polygon([(-W2 - 0.02, 1.0, Z(zb0)), (-W2 - 0.02, 1.0, Z(zb1)), (-W2 - 0.02, 1.9, Z(zb1)),
               (-W2 - 0.02, 1.9, Z(zb0))], DARK, normal=(-1, 0, 0))
m.polygon([(-W2 - 0.02, 1.1, Z(14.6)), (-W2 - 0.02, 1.1, Z(15.6)), (-W2 - 0.02, 1.8, Z(15.6)),
           (-W2 - 0.02, 1.8, Z(14.6))], PIANO, normal=(-1, 0, 0))
# the back: the vent grille behind the deck, the sockets
zb = Z(0) - 0.02


def back_decal(x0, y0, x1, y1, col):
    m.polygon([(x1, y0, zb), (x0, y0, zb), (x0, y1, zb), (x1, y1, zb)], col, normal=(0, 0, -1))


back_decal(4.9, 0.6, 13.5, 2.4, DARK)
for i in range(4):
    x = 5.9 + i * 1.9
    back_decal(x, 0.6, x + 0.7, 2.4, CASE)
# 9V DC, the expansion edge, RS232/MIDI, keypad, RGB, TV, sound
for x0, x1, y0, y1 in ((2.8, 3.5, 1.2, 1.9), (-3.6, 1.4, 1.0, 1.5), (-7.5, -6.3, 1.1, 1.8), (-10.0, -9.0, 1.1, 1.8),
                       (-12.9, -11.3, 1.0, 2.0), (-16.8, -16.0, 1.1, 1.9), (-18.8, -18.0, 1.1, 1.9)):
    back_decal(x0, y0, x1, y1, DARK)


# ---------------------------------------------------------------- the system file
def tilted(p, deg):
    """p (y, z) of the level door frame turned deg about the hinge."""
    a = math.radians(deg)
    dy, dz = p[0] - HINGE_Y, p[1] - HINGE_Z
    return (HINGE_Y + dy * math.cos(a) - dz * math.sin(a), HINGE_Z + dy * math.sin(a) + dz * math.cos(a))


def seated(deg):
    y, z = tilted((C_Y, C_HEAD), deg)
    return {'pos': [round(CX, 3), round(y, 3), round(z, 3)], 'rot': [round(-90 + deg, 2), 0, 0]}


def system():
    open_deg = TILT + OPEN
    ready = seated(open_deg)
    a = math.radians(open_deg)
    out = 10.0                                # slid out along the open door
    ready['pos'][1] = round(ready['pos'][1] - out * math.sin(a), 3)
    ready['pos'][2] = round(ready['pos'][2] + out * math.cos(a), 3)
    path = [ready, seated(open_deg)]
    steps = 6
    for k in range(1, steps + 1):
        path.append(seated(open_deg + (TILT - open_deg) * k / steps))
    parts = {'door': {'hinge': {'pivot': [0, HINGE_Y, round(HINGE_Z, 3)], 'axis': [1, 0, 0], 'angle': OPEN}}}
    steps = [
        {'time': 0.35, 'open': ['door']},
        {'time': 0.7, 'media': [0, 1]},
        {'time': 0.4, 'close': ['door'], 'media': [1, len(path) - 1]},
    ]
    return '\n'.join([
        '{',
        '  "console": "../consoles/zxspectrum.obj",',
        '  "media": "../media/zxspectrum.obj",',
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
    out = os.path.join(ROOT, 'assets', 'models', 'systems', 'zxspectrum.json')
    with open(out, 'w', newline='\n') as f:
        f.write(system())
    print(out)

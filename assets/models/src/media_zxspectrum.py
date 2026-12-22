# SPDX-License-Identifier: GPL-3.0-or-later
"""Compact audio cassette, the game tape of the ZX Spectrum +2 and the
Amstrad CPC 464, standing upright with side A's label to +Z and the open
(head) edge, where the tape shows, at the bottom (y = 0).

Real size from ECMA-34 (1976, "Data interchange on 3,81 mm magnetic tape
cassette"), Fig. 4 "Cassette dimensions", the same shell as the audio
Compact Cassette (IEC 60094-7):
  * 100.4 mm wide, 63.8 mm tall (6.9 + 56.9 from the prime reference line)
  * the shell is 8.6 mm thick; only the raised trapezoid along the head
    edge is 12 mm: 68 mm wide at the edge, 15 mm high, sides at 12 degrees,
    raised 1.7 mm on both faces
  * the two hubs 42.5 mm apart, their centres 34.8 mm (6.9 + 27.9) from
    the head edge
  * along the head edge, the openings for the tape: a 14 mm one in the
    middle (the head), 4 mm ones either side (capstans) and 13.5 mm ones
    at the outsides (erase head, guides), 67 mm overall
  * R3 corners at the top
Signature features: a black shell, the paper label (89 x 42 mm, the usual
cassette label) with the window cut out of it, the window across both
hubs showing the tape: the tape is rewound before loading (CPC 464 manual,
2.3), so the left pack is big and the right one is just the hub; the white
hubs; five screws; the write-protect tabs broken out at the top corners, as
on bought game tapes; brown tape across the openings in the head edge.

The label is the game's picture (side A). Side B has a plain paper label.

Insertion (see systems/zxspectrum.json and amstradcpc.json): label side up,
the open edge first towards the front of the computer, where the heads
are; the cassette rides in the deck's door. Laid flat (rot [-90, 0, 0])
the head edge is at the front and the label faces up.

The same cassette goes into both computers, and into the recorder beside
the ZX81 and the COSMAC VIP: this writes media/zxspectrum,
media/amstradcpc, media/zx81 and media/chip8.
"""
import math
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model  # noqa: E402

SHELL = (40, 40, 44)          # black shell
PAPER = (232, 228, 214)       # label paper (picture fallback, side B label)
WINDOW = (70, 66, 64)         # the window, smoked clear plastic
TAPE = (92, 58, 36)           # brown tape (packs, openings)
HUB = (226, 226, 220)         # white hubs
HOLE = (16, 16, 18)           # hub centres, broken-out tabs, small openings
SCREW = (150, 150, 156)       # screw heads

W2 = 5.02                     # half width (100.4 mm)
H = 6.38                      # height (63.8 mm)
ZF, ZB = 0.43, -0.43          # faces of the shell (8.6 mm)
ZFT, ZBT = 0.60, -0.60        # faces of the raised trapezoid (12 mm)
TH = 1.5                      # trapezoid height (15 mm)
TB = 3.4                      # its half width at the head edge (68 mm)
TT = TB - TH * math.tan(math.radians(12))   # ... and at its top
CH = 0.3                      # top corners (R3), as a chamfer

HUB_X, HUB_Y = 2.125, 3.48    # hub centres (42.5 mm apart, 34.8 mm up)

# label 89 x 42 mm, its window across the hubs
LX0, LX1, LY0, LY1 = -4.45, 4.45, 1.9, 6.08
WX0, WX1, WY0, WY1 = -3.1, 3.1, 2.68, 4.28
WC = 0.25                     # the window's corners
SLIT = 0.002                  # the label's outline runs in to the window here (x = 0)
LIFT = 0.03

m = Model('zxspectrum', 'media', shell=[SHELL])

# ---- the shell: an 8.6 mm slab, the top corners cut
outline = [(-W2, 0.0), (W2, 0.0), (W2, H - CH), (W2 - CH, H), (-W2 + CH, H), (-W2, H - CH)]
m.extrude_xy(outline, ZB, ZF, SHELL)

# ---- the raised trapezoid along the head edge, on both faces
trap = [(-TB, 0.0), (TB, 0.0), (TT, TH), (-TT, TH)]
m.extrude_xy(trap, ZF, ZFT, SHELL, back=False)
m.extrude_xy(trap, ZBT, ZB, SHELL, front=False)


def window_outline():
    """The window, counter-clockwise from its bottom middle."""
    return [(0.0, WY0), (WX1 - WC, WY0), (WX1, WY0 + WC), (WX1, WY1 - WC), (WX1 - WC, WY1),
            (WX0 + WC, WY1), (WX0, WY1 - WC), (WX0, WY0 + WC), (WX0 + WC, WY0)]


def label_outline():
    """The label with its window cut out: the outline runs from the bottom
    edge up a hairline slit at x = 0 and round the window the other way."""
    w = window_outline()
    hole = [(-SLIT, WY0)] + list(reversed(w[1:])) + [(SLIT, WY0)]   # clockwise round the window
    return [(SLIT, LY0), (LX1, LY0), (LX1, LY1), (LX0, LY1), (LX0, LY0), (-SLIT, LY0)] + hole


# ---- side A: the label (the game's picture) and the window
zl = ZF + LIFT
m.image_polygon([(x, y, zl) for x, y in label_outline()],
                ((LX0, LY0, zl), (LX1, LY0, zl), (LX0, LY1, zl)), fallback=PAPER, normal=(0, 0, 1))
m.decal_xy(window_outline(), ZF, WINDOW, lift=0.02)


def disc(cx, cy, r, n, lift, col, clip=True):
    """A flat round patch in the window (cut to the window's rectangle)."""
    pts = []
    for i in range(n):
        a = 2 * math.pi * (i + 0.5) / n
        x, y = cx + r * math.cos(a), cy + r * math.sin(a)
        if clip:
            x = min(max(x, WX0 + 0.06), WX1 - 0.06)
            y = min(max(y, WY0 + 0.06), WY1 - 0.06)
        if not pts or abs(pts[-1][0] - x) > 1e-4 or abs(pts[-1][1] - y) > 1e-4:
            pts.append((x, y))
    m.decal_xy(pts, ZF, col, lift=lift)


# the tape packs: rewound, so all of it on the left hub
disc(-HUB_X, HUB_Y, 1.95, 12, 0.03, TAPE)
disc(HUB_X, HUB_Y, 0.78, 8, 0.03, TAPE)
for sx in (-1, 1):
    disc(sx * HUB_X, HUB_Y, 0.56, 6, 0.04, HUB, clip=False)
    disc(sx * HUB_X, HUB_Y, 0.26, 6, 0.05, HOLE, clip=False)

# five screws: the corners and the middle of the trapezoid
for x, y, z in ((-4.72, 0.42, ZF), (4.72, 0.42, ZF), (-4.72, 5.98, ZF), (4.72, 5.98, ZF), (0.0, 0.62, ZFT)):
    r = 0.13
    m.decal_xy([(x, y - r), (x + r, y), (x, y + r), (x - r, y)], z, SCREW)

# ---- side B: a plain paper label round its window
zb = ZB - LIFT
lb = [(-x, y) for x, y in label_outline()]
m.polygon([(x, y, zb) for x, y in lb], PAPER, normal=(0, 0, -1))
m.polygon([(-x, y, ZB - 0.02) for x, y in window_outline()], WINDOW, normal=(0, 0, -1))

# ---- the head edge (y = 0): the openings, the tape across them

def edge(x0, x1, z0, z1, col):
    m.polygon([(x0, -0.02, z0), (x1, -0.02, z0), (x1, -0.02, z1), (x0, -0.02, z1)], col, normal=(0, -1, 0))


edge(-0.7, 0.7, -0.45, 0.45, TAPE)                  # the head opening
for sx in (-1, 1):
    a, b = sorted((sx * 1.2, sx * 1.6))
    edge(a, b, -0.45, 0.45, HOLE)                   # capstans
    a, b = sorted((sx * 2.0, sx * 3.35))
    edge(a, b, -0.45, 0.45, TAPE)                   # erase head / guides

# ---- the top edge: the write-protect tabs, broken out
for x0, x1 in ((-4.3, -3.7), (3.7, 4.3)):
    m.polygon([(x0, H + 0.02, 0.3), (x1, H + 0.02, 0.3), (x1, H + 0.02, -0.3), (x0, H + 0.02, -0.3)],
              HOLE, normal=(0, 1, 0))

# the decals on the head edge hang 0.02 below the shell: lift it all so they
# stand on y = 0
m.transform(range(len(m.tris)), m.move(0, 0.02, 0))

if __name__ == '__main__':
    print(m.stats())
    print(m.save())
    m.name = 'amstradcpc'          # the same tape for the CPC 464
    print(m.save())
    for m.name in ('zx81', 'chip8'):   # and for the recorders beside the ZX81 and the COSMAC VIP
        print(m.save())

# SPDX-License-Identifier: GPL-3.0-or-later
"""MSX ROM cartridge, the common "Konami size" shell (about the size of an
audio cassette): a black slab standing upright, connector end at y = 0,
label side to +Z.

Size, W x H x D = 9.2 x 6.6 x 1.7 cm:
- the label is 88 mm wide and wraps over the top edge, 62 mm on the front
  and 16 mm on the top (a label measured on the msx.org forum, "size of
  konami cartridge label");
- the shell is 17 mm thick (artemisa issue #113, real cartridges measured);
- the MSX standard allows a case up to 109 mm wide, of which at most 44 mm
  goes into the slot (msx.org wiki, MSX Cartridge slot, Dimensions).

Signature features, from photos of Konami cartridges (Commons: "Toshiba
HX-10 & Konami's Tennis at Japan Impact 20190216a", "Festival du jeu video
20080926 040"): the label covers almost all of the front, with a thin
black rim at the sides and a black band at the connector end; the end of
the label wraps over the top as a white spine with the red title; ribbed
grips on both ends; softly rounded corners and bevelled edges.

The front label is the picture area. The cartridge goes into the top slot
of an MSX computer upright, connector down, label facing the user (the
Philips VG-8020 manual: "Insert the cartridge ... with the label facing
you").

One shell fits every MSX: this script writes media/msx1.obj (MSX1) and
media/msx2.obj (MSX2), the same cartridge.
"""
import math
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model

SHELL = (30, 30, 34)        # black plastic, front / back
EDGE = (66, 66, 74)         # ends, top, bevels: so the outline reads
RIB = (12, 12, 14)          # grip grooves on the ends
LABEL = (232, 228, 216)     # plain label (picture fallback)
SPINE = (238, 236, 230)     # the label's end on the top edge
TITLE = (206, 34, 40)       # the red title on the spine

m = Model('msx1', 'media', shell=[SHELL, EDGE, RIB])

W, H, D = 9.2, 6.6, 1.7
hw = W / 2
ZF, ZB = D / 2, -D / 2
C = 0.12                    # edge bevel, front and back
R = 0.35                    # corner radius (front view)
SEG = 2                     # segments per corner


def outline(inset):
    """the front-view outline, counter-clockwise seen from +Z, starting
    at the top-right corner; `inset` shrinks it evenly"""
    pts = []
    for cx, cy, a0 in [(hw - R, H - R, 0), (-hw + R, H - R, 90), (-hw + R, R, 180), (hw - R, R, 270)]:
        r = R - inset
        for s in range(SEG + 1):
            a = math.radians(a0 + 90 * s / SEG)
            pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    return pts


full = outline(0.0)
ins = outline(C)
N = len(full)
ZF1, ZB1 = ZF - C, ZB + C


# ---- sides all round (ends, top, connector end), then the bevels
for i in range(N):
    a, b = full[i], full[(i + 1) % N]
    m.quad((a[0], a[1], ZF1), (a[0], a[1], ZB1), (b[0], b[1], ZB1), (b[0], b[1], ZF1), EDGE)
    ia, ib = ins[i], ins[(i + 1) % N]
    m.quad((ia[0], ia[1], ZF), (a[0], a[1], ZF1), (b[0], b[1], ZF1), (ib[0], ib[1], ZF), EDGE)
    m.quad((a[0], a[1], ZB1), (ia[0], ia[1], ZB), (ib[0], ib[1], ZB), (b[0], b[1], ZB1), EDGE)

# ---- front and back faces
m.polygon([(x, y, ZF) for x, y in ins], SHELL, normal=(0, 0, 1))
m.polygon([(x, y, ZB) for x, y in ins], SHELL, normal=(0, 0, -1))

# ---- the front label: the picture, from the black band at the connector
# end up to the top edge, where it wraps over
LX, LY0, LY1 = 4.35, 0.5, 6.38
m.image_xy(-LX, LY0, LX, LY1, ZF, fallback=LABEL, lift=0.02)

# ---- the spine: the label's end on the top edge, white with the red title
TX = hw - R - 0.05
m.decal_xz([(-TX, -0.70), (TX, -0.70), (TX, 0.72), (-TX, 0.72)], H, SPINE, lift=0.015)
m.decal_xz([(-2.6, -0.28), (2.6, -0.28), (2.6, 0.22), (-2.6, 0.22)], H, TITLE, lift=0.03)

# ---- ribbed grips on both ends: three grooves each
for k in range(3):
    y0 = 2.35 + k * 0.85
    y1 = y0 + 0.32
    for side in (1, -1):
        x = side * hw
        pts = [(x, y0, ZF1 - 0.12), (x, y0, ZB1 + 0.12), (x, y1, ZB1 + 0.12), (x, y1, ZF1 - 0.12)]
        lifted = [(p[0] + side * 0.02, p[1], p[2]) for p in pts]
        m.polygon(lifted, RIB, normal=(side, 0, 0))

print(m.stats())
print(m.save())
m.name = 'msx2'
print(m.save())

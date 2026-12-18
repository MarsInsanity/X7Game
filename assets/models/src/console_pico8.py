# SPDX-License-Identifier: GPL-3.0-or-later
"""PICO-8 console: a home console for the fantasy console's cartridges.

PICO-8 has no hardware, so this one is made up, from PICO-8's own look:
- its colours are PICO-8 palette colours: a light grey body (colour 6), a
  dark grey slot collar and plinth (colour 5), and six "pixels" of the
  bright colours on the front (8 red, 9 orange, 10 yellow, 11 green,
  12 blue, 14 pink), with a red power slider and an off-white reset button
  (colour 7);
- its corners are cut like the cartridge's (see media_pico8.py), and its
  top edge is stepped, a pixel staircase;
- the cartridge stands up in a slot on top with its face (the game's
  picture) to the front, so the label stays in view while it plays.

Size: 14 x 9.5 cm, 3.5 cm tall, 4.2 cm at the slot collar: small next to
its cartridge, so the game's picture fills the view.

Insertion: the cartridge (6.4 x 0.8 cm across) goes DOWN into the slot,
centred on x = 0, z = SLOT_Z, face to +Z; its lower SEAT cm go in, which
hides the title panel and leaves the whole label above the collar. Then
the power slider moves to on (moving part 'switch', slid +X).
"""
import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model

BODY = (194, 195, 199)       # PICO-8 6, light grey
DARK = (95, 87, 79)          # PICO-8 5, dark grey: plinth, collar, grille
HOLE = (0, 0, 0)             # PICO-8 0: slot cavity, ports, slider track
WHITE = (255, 241, 232)      # PICO-8 7: reset button
PIXELS = [(255, 0, 77), (255, 163, 0), (255, 236, 39), (0, 228, 54), (41, 173, 255), (255, 119, 168)]
RED = PIXELS[0]              # power slider knob and LED

W2 = 7.0                     # half width
ZB, ZF = -5.0, 4.5           # back, front
C = 1.0                      # corner cut (plan view)
HF = 0.3                     # plinth height
HS = 3.0                     # the step: the lower block's top
HB = 3.5                     # the body's top
ST = 0.45                    # step inset
HP = 4.2                     # the slot collar's top

# slot: fits the cartridge (x -3.2..3.2, z -0.4..0.4 around its centre)
SLOT_Z = -1.4
SX, SZ = 3.35, 0.55          # half size of the opening (0.15 clearance)
SEAT = 2.0                   # how far the cartridge goes in
FLOOR = HP - SEAT - 0.05     # cavity floor
KX, KZ = 4.1, 1.15           # the collar's half size

m = Model('pico8', 'console')


def cut_rect(x0, z0, x1, z1, c):
    """A rectangle with cut corners in the XZ plane, counter-clockwise from above."""
    return [(x0 + c, z1), (x1 - c, z1), (x1, z1 - c), (x1, z0 + c), (x1 - c, z0), (x0 + c, z0), (x0, z0 + c), (x0, z1 - c)]


OUT = cut_rect(-W2, ZB, W2, ZF, C)
INN = cut_rect(-W2 + ST, ZB + ST, W2 - ST, ZF - ST, C - 0.2)

# ------------------------------------------------------------ plinth and the lower block
m.prism(cut_rect(-W2 + 0.35, ZB + 0.35, W2 - 0.35, ZF - 0.35, C - 0.15), 0.0, HF, DARK, top=False, bottom=False)
m.prism(OUT, HF, HS, BODY, top=False)
# the step: a ledge between the outer and inner outlines
for i in range(len(OUT)):
    (xa, za), (xb, zb) = OUT[i], OUT[(i + 1) % len(OUT)]
    (xc, zc), (xd, zd) = INN[(i + 1) % len(INN)], INN[i]
    m.polygon([(xa, HS, za), (xb, HS, zb), (xc, HS, zc), (xd, HS, zd)], BODY, normal=(0, 1, 0))

# ------------------------------------------------------------ the upper block, its top cut round the collar
m.prism(INN, HS, HB, BODY, top=False, bottom=False)
k0, k1 = SLOT_Z - KZ, SLOT_Z + KZ
xi, zi0, zi1 = W2 - ST, ZB + ST, ZF - ST
ci = C - 0.2
# in front of the collar, behind it, and either side of it
m.polygon([(-xi, HB, k1), (xi, HB, k1), (xi, HB, zi1 - ci), (xi - ci, HB, zi1), (-xi + ci, HB, zi1), (-xi, HB, zi1 - ci)], BODY, normal=(0, 1, 0))
m.polygon([(-xi, HB, zi0 + ci), (-xi + ci, HB, zi0), (xi - ci, HB, zi0), (xi, HB, zi0 + ci), (xi, HB, k0), (-xi, HB, k0)], BODY, normal=(0, 1, 0))
m.polygon([(-xi, HB, k0), (-KX, HB, k0), (-KX, HB, k1), (-xi, HB, k1)], BODY, normal=(0, 1, 0))
m.polygon([(KX, HB, k0), (xi, HB, k0), (xi, HB, k1), (KX, HB, k1)], BODY, normal=(0, 1, 0))

# ------------------------------------------------------------ the slot collar, open in the middle
z0, z1 = SLOT_Z - SZ, SLOT_Z + SZ
m.polygon([(-KX, HP, k0), (KX, HP, k0), (KX, HP, z0), (-KX, HP, z0)], DARK, normal=(0, 1, 0))
m.polygon([(-KX, HP, z1), (KX, HP, z1), (KX, HP, k1), (-KX, HP, k1)], DARK, normal=(0, 1, 0))
m.polygon([(-KX, HP, z0), (-SX, HP, z0), (-SX, HP, z1), (-KX, HP, z1)], DARK, normal=(0, 1, 0))
m.polygon([(SX, HP, z0), (KX, HP, z0), (KX, HP, z1), (SX, HP, z1)], DARK, normal=(0, 1, 0))
m.polygon([(-KX, HB, k1), (KX, HB, k1), (KX, HP, k1), (-KX, HP, k1)], DARK, normal=(0, 0, 1))
m.polygon([(KX, HB, k0), (-KX, HB, k0), (-KX, HP, k0), (KX, HP, k0)], DARK, normal=(0, 0, -1))
m.polygon([(-KX, HB, k0), (-KX, HB, k1), (-KX, HP, k1), (-KX, HP, k0)], DARK, normal=(-1, 0, 0))
m.polygon([(KX, HB, k1), (KX, HB, k0), (KX, HP, k0), (KX, HP, k1)], DARK, normal=(1, 0, 0))
# the cavity: black walls and floor
m.polygon([(SX, FLOOR, z1), (-SX, FLOOR, z1), (-SX, HP, z1), (SX, HP, z1)], HOLE, normal=(0, 0, -1))
m.polygon([(-SX, FLOOR, z0), (SX, FLOOR, z0), (SX, HP, z0), (-SX, HP, z0)], HOLE, normal=(0, 0, 1))
m.polygon([(-SX, FLOOR, z0), (-SX, FLOOR, z1), (-SX, HP, z1), (-SX, HP, z0)], HOLE, normal=(1, 0, 0))
m.polygon([(SX, FLOOR, z1), (SX, FLOOR, z0), (SX, HP, z0), (SX, HP, z1)], HOLE, normal=(-1, 0, 0))
m.polygon([(-SX, FLOOR, z0), (SX, FLOOR, z0), (SX, FLOOR, z1), (-SX, FLOOR, z1)], HOLE, normal=(0, 1, 0))

# ------------------------------------------------------------ the front
# a dark panel across the front, carrying the pixels, the LED and the ports
m.decal_xy([(-5.6, 0.75), (5.6, 0.75), (5.6, 2.15), (-5.6, 2.15)], ZF, DARK, lift=0.02)
# six palette "pixels", left
PS, PG = 0.5, 0.1
for i, col in enumerate(PIXELS):
    x = -5.2 + i * (PS + PG)
    m.decal_xy([(x, 1.2), (x + PS, 1.2), (x + PS, 1.2 + PS), (x, 1.2 + PS)], ZF, col, lift=0.04)
# power LED
m.decal_xy([(-0.8, 1.3), (-0.4, 1.3), (-0.4, 1.6), (-0.8, 1.6)], ZF, RED, lift=0.04)
# two controller ports, right: a black opening with a dark socket in it
for x in (2.3, 4.5):
    m.decal_xy([(x - 0.85, 0.95), (x + 0.85, 0.95), (x + 0.85, 1.95), (x - 0.85, 1.95)], ZF, HOLE, lift=0.04)
    m.decal_xy([(x - 0.5, 1.2), (x + 0.5, 1.2), (x + 0.5, 1.7), (x - 0.5, 1.7)], ZF, DARK, lift=0.06)

# ------------------------------------------------------------ the top deck
# power slider (left): a black track and the red knob, off at the left end
m.decal_xz([(-6.0, 2.55), (-4.2, 2.55), (-4.2, 3.2), (-6.0, 3.2)], HB, HOLE, lift=0.02)
with m.part('switch'):
    m.box(-5.85, HB + 0.02, 2.65, -5.15, HB + 0.38, 3.1, RED, faces={'bottom': None})
# reset button (right)
m.box(4.0, HB, 2.5, 5.6, HB + 0.22, 3.2, WHITE, faces={'bottom': None})
# grille (back right): four dark slots
for k in range(4):
    z = -4.2 + k * 0.45
    m.decal_xz([(4.55, z), (6.2, z), (6.2, z + 0.2), (4.55, z + 0.2)], HB, DARK, lift=0.02)

if __name__ == '__main__':
    print(m.stats())
    print(m.save())

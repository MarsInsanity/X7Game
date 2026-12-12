# SPDX-License-Identifier: GPL-3.0-or-later
"""Odyssey² / Videopac cartridge, standing as it goes in: upright, the
connector edge down (y = 0), the label facing +Z, the carrying handle on top.

Size 8.0 x 12.7 x 2.1 cm (W x H x T; ConsoleMods gives 127 x 80 x 21 mm,
a cartridge protector's inside 79 x 125 x 24 mm). Shape from the Commons
photos Philips_Videopac_race_cartridge_N.1 and
Philips_videdopac_computer_cartrige_num_26:

  * a flat black body 9.7 cm tall; the label, 7 x 7 cm (odyssey2.info),
    fills its upper part (the game's picture goes there)
  * on top the handle: a loop 3 cm tall, a little narrower and thinner
    than the body, round a 5.5 x 2 cm opening
  * at the bottom of the front, left of centre, the key notch (it lets the
    cartridge go in one way only)
"""
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model  # noqa: E402

SHELL = (36, 36, 38)         # black plastic
EDGE = (58, 58, 62)          # the sides and top (lighter, so the outline reads)
LABEL = (88, 68, 58)         # the label's dark brown (picture fallback)
NOTCH = (16, 16, 18)

m = Model('o2em', 'media', shell=[SHELL, EDGE, NOTCH])

XW, YB, ZT = 4.0, 9.7, 1.05          # body: half width, height, half thickness
LX, LY0, LY1 = 3.5, 2.3, 9.3          # label
NX0, NX1, NY, NZ = -2.2, -1.2, 1.5, 0.45   # key notch: x range, height, its back wall's z

# ---------------------------------------------------------------- body
m.image_xy(-LX, LY0, LX, LY1, ZT, fallback=LABEL, lift=0.0)
front = [[(-XW, LY1), (XW, LY1), (XW, YB), (-XW, YB)],                # above the label
         [(-XW, LY0), (-LX, LY0), (-LX, LY1), (-XW, LY1)],            # beside it
         [(LX, LY0), (XW, LY0), (XW, LY1), (LX, LY1)],
         [(-XW, 0), (NX0, 0), (NX0, LY0), (-XW, LY0)],                # below it, round the notch
         [(NX1, 0), (XW, 0), (XW, LY0), (NX1, LY0)],
         [(NX0, NY), (NX1, NY), (NX1, LY0), (NX0, LY0)]]
for piece in front:
    m.polygon([(x, y, ZT) for x, y in piece], SHELL, normal=(0, 0, 1))
# the notch: its back wall, sides and top
m.polygon([(NX0, 0, NZ), (NX1, 0, NZ), (NX1, NY, NZ), (NX0, NY, NZ)], NOTCH, normal=(0, 0, 1))
m.polygon([(NX0, 0, NZ), (NX0, NY, NZ), (NX0, NY, ZT), (NX0, 0, ZT)], NOTCH, normal=(1, 0, 0))
m.polygon([(NX1, 0, ZT), (NX1, NY, ZT), (NX1, NY, NZ), (NX1, 0, NZ)], NOTCH, normal=(-1, 0, 0))
m.polygon([(NX0, NY, NZ), (NX1, NY, NZ), (NX1, NY, ZT), (NX0, NY, ZT)], NOTCH, normal=(0, -1, 0))
# back, sides, top
m.polygon([(XW, 0, -ZT), (-XW, 0, -ZT), (-XW, YB, -ZT), (XW, YB, -ZT)], SHELL, normal=(0, 0, -1))
for s in (1, -1):
    m.polygon([(s * XW, 0, ZT), (s * XW, 0, -ZT), (s * XW, YB, -ZT), (s * XW, YB, ZT)], EDGE, normal=(s, 0, 0))
m.polygon([(-XW, YB, ZT), (XW, YB, ZT), (XW, YB, -ZT), (-XW, YB, -ZT)], EDGE, normal=(0, 1, 0))
# the bottom edge (the connector end), round the notch
m.polygon([(-XW, 0, -ZT), (XW, 0, -ZT), (XW, 0, ZT), (NX1, 0, ZT), (NX1, 0, NZ), (NX0, 0, NZ), (NX0, 0, ZT),
           (-XW, 0, ZT)], NOTCH, normal=(0, -1, 0))

# ---------------------------------------------------------------- handle
HX, HI, HY, HT, HZ, HC = 3.75, 2.75, 11.7, 12.7, 0.75, 0.45   # outer/inner half width, opening top, top, half thickness, corner
for s in (1, -1):
    xa, xb = sorted((s * HI, s * HX))
    m.box(xa, YB, -HZ, xb, HY, HZ, SHELL, faces={'top': None, 'bottom': None,
                                                 'right' if s > 0 else 'left': EDGE})
m.extrude_xy([(-HX, HY), (HX, HY), (HX, HT - HC), (HX - HC, HT), (-HX + HC, HT), (-HX, HT - HC)],
             -HZ, HZ, SHELL, side=EDGE)

print(m.stats())
print(m.save())

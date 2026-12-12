# SPDX-License-Identifier: GPL-3.0-or-later
"""A Pokemon mini Game Pak (MIN-002), for console_pokemini.py.

About 3.4 x 3.2 x 0.56 cm (no official size is published: the width is
taken from the slot drawn in the instruction booklet's back view and from
photos of Game Paks next to the console; the console itself is 5.8 wide).
Standing on its contact end with the label to +Z, the way it goes in:
- Clear, colourless plastic; the lower part has rounded corners.
- The top band (the top 1.05 cm) is a little wider (3.4 against 3.24) and
  stands 0.2 proud on the label side; through it the dark chip carrier
  shows as an arch. When the Game Pak is in, this band fills the cut at
  the top of the console's back, flush with it.
- The label fills most of the face below the band (rounded lower corners),
  the moulded arrow under it points down, the way the Game Pak goes in.
- Through the clear back the pale green circuit board shows, with its two
  screws at the contact end.

The label is the picture area (material "image"): the frontend draws the
game's picture there. The clear plastic is the shell material, so the
frontend can recolour the Game Pak.
"""
import math
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model  # noqa: E402

CLEAR = (204, 212, 218)      # the clear plastic
EDGE = (164, 174, 184)       # the moulded arrow
CHIP = (96, 102, 110)        # the chip carrier seen through the band
BOARD = (168, 212, 192)      # the circuit board seen through the back
SCREW = (196, 168, 80)       # brass screws
LABEL = (236, 226, 150)      # plain label (picture fallback)

W0, W1 = 1.62, 1.7           # half width of the body / of the top band
H, HB = 3.2, 2.15            # height; the band starts here
ZB, ZF, ZT = -0.28, 0.28, 0.48   # back, label face, the band's front

m = Model('pokemini', 'media', shell=[CLEAR])


def bottom_rounded(x0, y0, x1, y1, r, seg):
    """A rectangle outline with its two lower corners rounded (CCW)."""
    pts = []
    for cx, a0 in ((x0 + r, 180), (x1 - r, 270)):
        for i in range(seg + 1):
            a = math.radians(a0 + 90 * i / seg)
            pts.append((cx + r * math.cos(a), y0 + r + r * math.sin(a)))
    return pts + [(x1, y1), (x0, y1)]


# the body, its lower corners rounded
m.extrude_xy(bottom_rounded(-W0, 0, W0, HB, 0.45, 3), ZB, ZF, CLEAR)

# the top band, wider and thicker toward the label
band = [(-W1, HB), (W1, HB), (W1, H - 0.1), (W1 - 0.1, H), (-W1 + 0.1, H), (-W1, H - 0.1)]
m.extrude_xy(band, ZB, ZT, CLEAR)
# the chip carrier seen through it
m.decal_xy([(-1.25, 2.32), (1.25, 2.32), (1.0, 2.68), (0.45, 2.88), (-0.45, 2.88), (-1.0, 2.68)], ZT, CHIP)

# the label (the picture), and the arrow under it
m.image_xy(-1.41, 0.58, 1.41, 2.08, ZF, fallback=LABEL, lift=0.03,
           outline=bottom_rounded(-1.41, 0.58, 1.41, 2.08, 0.3, 2))
m.decal_xy([(-0.16, 0.44), (0.16, 0.44), (0, 0.22)], ZF, EDGE)


def back_decal(pts, color, lift=0.02):
    m.polygon([(x, y, ZB - lift) for x, y in pts], color, normal=(0, 0, -1))


# the back: the circuit board through the clear plastic, its two screws
back_decal([(-1.4, 0.2), (1.4, 0.2), (1.4, 2.5), (-1.4, 2.5)], BOARD)
for sx in (-1.15, 1.15):
    back_decal([(sx + 0.14 * c, 0.48 + 0.14 * s) for c, s in
                ((1, 0), (0.5, 0.87), (-0.5, 0.87), (-1, 0), (-0.5, -0.87), (0.5, -0.87))], SCREW, lift=0.04)

if __name__ == '__main__':
    print(m.stats())
    print(m.save())

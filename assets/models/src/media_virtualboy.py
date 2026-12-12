# SPDX-License-Identifier: GPL-3.0-or-later
"""A Virtual Boy Game Pak (VUE-006), for console_virtualboy.py.

Real size 7.58 x 6.84 x 0.66 cm without its dust cap (75.8 x 68.4 x
6.6 mm). Standing on its contact end with the label to +Z, the way the
label reads:
- Light grey plastic, the far (grip) end's corners well rounded, the
  contact end's corners only slightly.
- The label fills most of the upper face: 5.4 x 4.4 cm, 0.65 below the
  grip end, in a shallow recess (drawn as a darker edge round it).
- A moulded rail runs the full length of the face 0.5 cm in from each
  long edge (drawn as a darker line).
- The contact end (open on the real Game Pak, the board's contacts just
  inside) faces down here and into the slot in the system file, so it is
  never seen and is left plain.
Proportions from the Commons photo "Virtual Boy Game Paks.jpg" and
iFixit's photo of a Game Pak going in.

The label is the picture area (material "image"): the frontend draws the
game's picture there. The grey plastic is the shell material, so the
frontend can recolour the Game Pak.
"""
import math
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model  # noqa: E402

GREY = (150, 150, 156)       # the Game Pak's plastic
FRAME = (126, 126, 132)      # the edge of the label's recess, the rails
LABEL = (196, 60, 52)        # plain label (picture fallback)

W, L = 3.79, 6.84            # half width, length (contact end at y = 0)
ZB, ZF = -0.33, 0.33         # back, label face

m = Model('virtualboy', 'media', shell=[GREY])


def corner(cx, cy, r, a0, seg):
    return [(cx + r * math.cos(math.radians(a0 + 90 * i / seg)),
             cy + r * math.sin(math.radians(a0 + 90 * i / seg))) for i in range(seg + 1)]


# the outline seen from the label side, counter-clockwise from the contact end's left corner
outline = (corner(-W + 0.15, 0.15, 0.15, 180, 1) + corner(W - 0.15, 0.15, 0.15, 270, 1)
           + corner(W - 0.6, L - 0.6, 0.6, 0, 3) + corner(-W + 0.6, L - 0.6, 0.6, 90, 3))
m.extrude_xy(outline, ZB, ZF, GREY)

# the label in its recess (the picture)
LX, LY0, LY1 = 2.7, L - 0.65 - 4.4, L - 0.65
m.decal_xy([(-LX - 0.18, LY0 - 0.18), (LX + 0.18, LY0 - 0.18), (LX + 0.18, LY1 + 0.18), (-LX - 0.18, LY1 + 0.18)],
           ZF, FRAME)
m.image_xy(-LX, LY0, LX, LY1, ZF, fallback=LABEL, lift=0.04)

# the rails down both long edges of the face
for s in (-1, 1):
    x0, x1 = sorted((s * (W - 0.47), s * (W - 0.55)))
    m.decal_xy([(x0, 0.05), (x1, 0.05), (x1, L - 0.15), (x0, L - 0.15)], ZF, FRAME)

if __name__ == '__main__':
    print(m.stats())
    print(m.save())

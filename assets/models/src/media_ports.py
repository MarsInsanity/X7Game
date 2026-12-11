# SPDX-License-Identifier: GPL-3.0-or-later
"""A microSD card, for the ports folder (games ported to the handheld
itself): it goes into the R36S's TF1 slot (console_ports.py).

Real size 1.1 x 1.5 x 0.1 cm (the SD Association's microSD outline), standing
on its grip end with the label to +Z and the contacts end up, the way the
printing on a card reads:
- The grip end (bottom) is the full 1.1 cm wide; the contacts end (top) is
  0.97 cm, the step between them on the right side with its small notch.
- The body is 0.07 cm thick; a ridge across the grip end on the label side
  makes it 0.1 cm there, the part fingers push on.
- The back carries the eight gold contacts in a row at the contacts end.

The label is the picture area (material "image"): the frontend draws the
game's picture there. The black body is the shell material, so the
frontend can recolour the card.
"""
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model  # noqa: E402

BODY = (30, 30, 36)          # the card's black plastic
GOLD = (214, 172, 64)        # contacts
LABEL = (200, 200, 210)      # plain label (picture fallback)

ZF, ZB = 0.035, -0.035       # label side, back
ZR = 0.065                   # top of the grip ridge
YR = 0.1                     # the ridge runs from the grip end to here

m = Model('ports', 'media', shell=[BODY])

# the outline seen from the label side, counter-clockwise from the grip
# end's left corner (small chamfers on the corners)
outline = [(-0.51, 0), (0.51, 0), (0.55, 0.04), (0.55, 0.62), (0.46, 0.7), (0.46, 0.78),
           (0.42, 0.84), (0.42, 1.47), (0.39, 1.5), (-0.52, 1.5), (-0.55, 1.47), (-0.55, 0.04)]
m.extrude_xy(outline, ZB, ZF, BODY)

# the grip ridge across the bottom of the label side
m.box(-0.51, 0, ZF, 0.51, YR, ZR, BODY, faces={'back': None, 'bottom': None})

# the label: the picture fills the face above the ridge
m.image_xy(-0.5, 0.15, 0.37, 1.42, ZF, fallback=LABEL, lift=0.005)

# the eight contacts on the back, in a row at the contacts end
for i in range(8):
    x = -0.475 + 0.11 * i
    m.polygon([(x - 0.04, 1.12, ZB - 0.005), (x + 0.04, 1.12, ZB - 0.005),
               (x + 0.04, 1.44, ZB - 0.005), (x - 0.04, 1.44, ZB - 0.005)], GOLD, normal=(0, 0, -1))

path = m.save()
print(path, m.stats())

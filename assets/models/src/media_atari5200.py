# SPDX-License-Identifier: GPL-3.0-or-later
"""Atari 5200 cartridge: the big, almost square black shell (11.6 x 11.4 x
2.2 cm) standing upright, label to +Z, connector end at y = 0.

From Evan-Amos's photos on Wikimedia Commons (Atari-5200-Cartridge.jpg,
front and back; Atari-5200-4-Port-Console-wCartridge.jpg, one in the slot).
No published measurement was found: the width comes from the photo of the
cartridge in the console (the slot's size is known from the console's
design patent, US D271,311), the height and thickness from the cartridge
photo's proportions. Signature features: the serrated grip ridges down
both sides, the large label in a shallow framed pocket on the upper front
(wider than tall, 9.0 x 8.4 cm), the plain strip below it, chamfered top
edges. The connector end (with the cartridge's own sprung dust door) faces
down into the console and is never seen from above, so it is left open.

The label is the picture area. Insertion: straight down into the 5200's
top slot, label to the front, about 5 cm deep.
"""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model

SHELL = (33, 32, 33)        # black plastic, front / back
EDGE = (66, 65, 66)         # sides, top, chamfers: so the outline reads
NOTCH = (8, 8, 8)           # between the grip ridges
POCKET = (16, 16, 16)       # the label's frame
LABEL = (206, 206, 210)     # plain silver-white label (picture fallback)

W, H, D = 11.6, 11.4, 2.2
hw, hd = W / 2, D / 2
CH = 0.3                    # top chamfers
LX, LY0, LY1 = 4.5, 2.3, 10.7   # label

m = Model('atari5200', 'media', shell=[SHELL, EDGE, NOTCH, POCKET])

# ---- the shell: side profile (z, y) extruded across the width; no bottom
prof = [(-hd, 0.0), (hd, 0.0), (hd, H - CH), (hd - CH, H), (-hd + CH, H), (-hd, H - CH)]
m.extrude_yz(prof, -hw, hw, EDGE, side=False)
for (za, ya), (zb, yb), col, nrm in (
        ((hd, 0.0), (hd, H - CH), SHELL, (0, 0, 1)),
        ((hd, H - CH), (hd - CH, H), EDGE, (0, 1, 1)),
        ((hd - CH, H), (-hd + CH, H), EDGE, (0, 1, 0)),
        ((-hd + CH, H), (-hd, H - CH), EDGE, (0, 1, -1)),
        ((-hd, H - CH), (-hd, 0.0), SHELL, (0, 0, -1))):
    m.polygon([(-hw, ya, za), (hw, ya, za), (hw, yb, zb), (-hw, yb, zb)], col, normal=nrm)

# ---- the label: a dark frame around the picture
F = 0.22
for x0, y0, x1, y1 in ((-LX - F, LY0 - F, LX + F, LY0), (-LX - F, LY1, LX + F, LY1 + F),
                       (-LX - F, LY0, -LX, LY1), (LX, LY0, LX + F, LY1)):
    m.decal_xy([(x0, y0), (x1, y0), (x1, y1), (x0, y1)], hd, POCKET, lift=0.02)
m.image_xy(-LX, LY0, LX, LY1, hd, fallback=LABEL, lift=0.02)

# ---- the back: the recessed finger grip along the top
zb = -hd - 0.02
m.polygon([(-hw + 0.6, H - CH - 2.0, zb), (hw - 0.6, H - CH - 2.0, zb), (hw - 0.6, H - CH - 0.3, zb),
           (-hw + 0.6, H - CH - 0.3, zb)], POCKET, normal=(0, 0, -1))

# ---- the serrated grip ridges down both sides (on the side faces and on
# the edge of the front)
NR = 13
for k in range(NR):
    y0 = 0.55 + k * (H - CH - 1.0) / (NR - 1) - 0.18
    y1 = y0 + 0.36
    for sx in (1, -1):
        xx = sx * (hw + 0.02)
        m.polygon([(xx, y0, -hd + 0.08), (xx, y0, hd - 0.08), (xx, y1, hd - 0.08), (xx, y1, -hd + 0.08)],
                  NOTCH, normal=(sx, 0, 0))
        xa, xb = sorted((sx * (hw - 0.45), sx * hw))
        m.decal_xy([(xa, y0), (xb, y0), (xb, y1), (xa, y1)], hd, NOTCH, lift=0.02)

if __name__ == '__main__':
    print(m.stats())
    print(m.save())

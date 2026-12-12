# SPDX-License-Identifier: GPL-3.0-or-later
"""ColecoVision cartridge (the standard Coleco shell): a black slab
standing upright, connector end at y = 0, label side to +Z.

Size 8.2 x 10.3 x 2.0 cm (W x H x D): the width from the photos of
cartridges in the console (the slot frame and the label plate of the
ColecoVision-Console photos, the cartridge in Colecovision.jpg), the height
from the straight-on Commons photo MrDo!.jpg (1.26 times the width), which
the Donkey Kong ColecoVision Cartridge photo agrees with.

Signature features (MrDo!.jpg, Donkey Kong ColecoVision Cartridge.jpg):
the label fills most of the front's upper part (9/10 of the width, from
just under the top edge down to about a quarter of the height from the
bottom), sitting in a shallow pocket; below it the plain black plastic,
which goes into the console; grip ribs on both sides near the top.

The label is the picture area (the game's picture, upright when the
cartridge stands upright). In the console it stays upright: the cartridge
goes straight down into the top slot, label to the front.
"""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model  # noqa: E402

SHELL = (30, 30, 32)        # black plastic, front / back
EDGE = (54, 54, 58)         # sides, top: so the outline reads
POCKET = (12, 12, 14)       # label pocket walls, ribs, seam
PANEL = (40, 40, 44)        # back panel
LABEL = (224, 224, 228)     # the label's white frame (picture fallback)

# keep in step with console_colecovision.py
W, H, D = 8.2, 10.3, 2.0
hw = W / 2
ZF, ZB = D / 2, -D / 2
C = 0.12                    # corner chamfer of the outline

m = Model('colecovision', 'media', shell=[SHELL, EDGE, POCKET, PANEL])

# outline, counter-clockwise seen from +Z: chamfered corners
OUT = [(-hw + C, 0), (hw - C, 0), (hw, C), (hw, H - C), (hw - C, H), (-hw + C, H), (-hw, H - C), (-hw, C)]

# sides (the bottom edge is the connector end, built below)
for i in range(len(OUT)):
    (xa, ya), (xb, yb) = OUT[i], OUT[(i + 1) % len(OUT)]
    if i == 0:
        continue
    m.quad((xa, ya, ZF), (xa, ya, ZB), (xb, yb, ZB), (xb, yb, ZF), EDGE)

# front: frame round the label pocket; the label is the picture
LX, LY0, LY1 = 3.7, 2.85, 9.85
LD = 0.08
front = [((-hw + C, 0), (hw - C, 0), (hw, C), (hw, LY0), (-hw, LY0), (-hw, C)),
         ((-hw, LY1), (hw, LY1), (hw, H - C), (hw - C, H), (-hw + C, H), (-hw, H - C)),
         ((-hw, LY0), (-LX, LY0), (-LX, LY1), (-hw, LY1)),
         ((LX, LY0), (hw, LY0), (hw, LY1), (LX, LY1))]
for poly in front:
    m.polygon([(x, y, ZF) for x, y in poly], SHELL, normal=(0, 0, 1))
for t in m.box(-LX, LY0, ZF - LD, LX, LY1, ZF, POCKET, faces={'front': None, 'back': None}):
    i0, i1, i2, c = m.tris[t]
    m.tris[t] = (i1, i0, i2, c)          # the pocket's walls face inwards
m.image_xy(-LX, LY0, LX, LY1, ZF - LD, fallback=LABEL, lift=0.02)
# the seam under the label
m.decal_xy([(-hw + 0.25, 2.35), (hw - 0.25, 2.35), (hw - 0.25, 2.45), (-hw + 0.25, 2.45)], ZF, POCKET)

# back: plain, with a shallow panel
m.polygon([(x, y, ZB) for x, y in OUT], SHELL, normal=(0, 0, -1))
m.polygon([(3.4, 1.2, ZB - 0.02), (-3.4, 1.2, ZB - 0.02), (-3.4, 9.4, ZB - 0.02), (3.4, 9.4, ZB - 0.02)], PANEL,
          normal=(0, 0, -1))

# grip ribs on both sides near the top
for s in (1, -1):
    for k in range(5):
        y = H - 0.75 - k * 0.42
        x = s * (hw + 0.02)
        m.polygon([(x, y, ZB + 0.3), (x, y, ZF - 0.3), (x, y + 0.16, ZF - 0.3), (x, y + 0.16, ZB + 0.3)],
                  POCKET, normal=(s, 0, 0))

# bottom (connector end): closed here; it is never seen from above
m.polygon([(-hw + C, 0, ZF), (-hw + C, 0, ZB), (hw - C, 0, ZB), (hw - C, 0, ZF)], EDGE, normal=(0, -1, 0))

if __name__ == '__main__':
    print(m.stats())
    print(m.save())

# SPDX-License-Identifier: GPL-3.0-or-later
"""Mattel Intellivision cartridge, low-poly: a flat dark slab lying on its
underside (the side with the door), the connector end to -Z, the grip end
to +Z.

Size 6.6 x 1.6 x 9.0 cm (W x H x L): Science Museum Group, object 2007-5023
("cartridge: 90 mm x 66 mm x 16 mm").

Built after the cartridge photos of the Intellivision Lives! / Intellivision
Funhouse "cartridge cases" page (intvfunhouse.com/mattel/cart/cases.php:
the top with "INSERT TO THIS LINE", the underside with its door) and the
cover of the Master Component owner's manual:
  * a plain very dark grey-green case; the top carries a line across it
    5.0 cm from the connector end ("INSERT TO THIS LINE": the cartridge
    goes into the console up to it), and between that line and the grip end
    five grip grooves on each side
  * the grip end is bevelled, sloping down and out; the bevel carries the
    cartridge's only label, the game's name: the picture area here, upright
    when the cartridge lies with that end towards the viewer

In the console it lies flat, label up, and goes into the slot in the right
end connector first, so the bevel with the label faces up and out to the
right (owner's manual cover; "hold the cartridge so the name of the game is
on top").
"""
import math
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model  # noqa: E402

SHELL = (40, 46, 44)        # case, top
SIDE = (60, 66, 64)         # sides and ends: so the outline reads
GROOVE = (16, 18, 18)       # the line and the grip grooves
LABEL = (206, 196, 160)     # picture fallback

# keep in step with console_intellivision.py
W, T, L = 6.6, 1.6, 9.0
LINE = 5.0                  # "INSERT TO THIS LINE", from the connector end
hw = W / 2
Z0, Z1 = -L / 2, L / 2      # connector end, grip end
ZB = Z1 - 1.3               # where the bevel leaves the top
YE = 0.3                    # height of the grip end below the bevel

m = Model('intellivision', 'media', shell=[SHELL, SIDE, GROOVE])

# side profile (z, y), round from the connector end's bottom; the underside
# (it points straight down) is left out
PROF = [(Z0, 0), (Z1, 0), (Z1, YE), (ZB, T), (Z0, T)]
for s, x in ((1, hw), (-1, -hw)):
    m.polygon([(x, y, z) for z, y in PROF], SIDE, normal=(s, 0, 0))
m.polygon([(-hw, 0, Z1), (hw, 0, Z1), (hw, YE, Z1), (-hw, YE, Z1)], SIDE, normal=(0, 0, 1))      # grip end
m.polygon([(hw, 0, Z0), (-hw, 0, Z0), (-hw, T, Z0), (hw, T, Z0)], SIDE, normal=(0, 0, -1))      # connector end
m.polygon([(-hw, T, Z0), (-hw, T, ZB), (hw, T, ZB), (hw, T, Z0)], SHELL, normal=(0, 1, 0))      # top
BN = (0, Z1 - ZB, T - YE)                                                                          # the bevel
m.polygon([(-hw, YE, Z1), (hw, YE, Z1), (hw, T, ZB), (-hw, T, ZB)], SHELL, normal=BN)

# the label on the bevel: the picture area, u along +X, v up the bevel
bl = math.hypot(Z1 - ZB, T - YE)
d = (0, (T - YE) / bl, (ZB - Z1) / bl)                   # up the bevel
n = (0, (Z1 - ZB) / bl, (T - YE) / bl)                   # off the bevel
LIFT, INSET, LW = 0.02, 0.09, 6.2
o = (-LW / 2, YE + d[1] * INSET + n[1] * LIFT, Z1 + d[2] * INSET + n[2] * LIFT)
ll = bl - 2 * INSET
m.image_rect(o, (LW, 0, 0), (0, d[1] * ll, d[2] * ll), fallback=LABEL)

# the "insert to this line" line and the grip grooves on the top
zl = Z0 + LINE
m.decal_xz([(-hw + 0.1, zl - 0.05), (hw - 0.1, zl - 0.05), (hw - 0.1, zl + 0.05), (-hw + 0.1, zl + 0.05)],
           T, GROOVE)
for k in range(5):
    z = zl + 0.47 + k * 0.46
    for x0, x1 in ((-hw + 0.1, -1.55), (1.55, hw - 0.1)):
        m.decal_xz([(x0, z - 0.06), (x1, z - 0.06), (x1, z + 0.06), (x0, z + 0.06)], T, GROOVE)

if __name__ == '__main__':
    print(m.stats())
    print(m.save())

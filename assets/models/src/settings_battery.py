# SPDX-License-Identifier: GPL-3.0-or-later
"""
The battery block for the settings page: a clear glass block with rounded
edges and a terminal nub, and inside it a glowing block that fills from the
left with the charge. A lightning bolt glows in front of it while the
console charges.

6.6 x 3 x 2.4 cm with the nub. Groups (see tools/models/settings.py, type
"level", and settings/battery.json):

  body   the glass block and its nub
  level  the glowing charge, modelled full (x = -2.92 to 2.72); at a charge
         f it is squeezed towards the left end, and recoloured by the
         charge (green, then amber and red when low)
  bolt   the charging sign, drawn only while charging
"""
import math
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(__file__), '..', '..', '..', 'tools', 'models'))
from x7model import Model, color_name, glass, glow, material, rgb565, save_json  # noqa: E402

SHELL = glass((214, 234, 250), 0.25)
GREEN = (56, 240, 112)
LEVEL = glow(GREEN)
BOLT = glow((255, 252, 220))
LOW = [(0.10, (240, 64, 64)), (0.20, (248, 176, 48)), (1.0, GREEN)]   # charge up to, colour
F0, F1 = -2.92, 2.72                  # the charge block's ends (empty, full)


def rounded(z0, y0, z1, y1, r, n):
    """A rounded rectangle cross-section, (z, y) points, n steps a corner."""
    pts = []
    for cz, cy, a0 in ((z1 - r, y1 - r, 0), (z0 + r, y1 - r, 90), (z0 + r, y0 + r, 180), (z1 - r, y0 + r, 270)):
        for i in range(n + 1):
            a = math.radians(a0 + 90 * i / n)
            pts.append((round(cz + r * math.cos(a), 4), round(cy + r * math.sin(a), 4)))
    return pts


m = Model('battery', 'settings')
m.extrude_yz(rounded(-1.2, 0, 1.2, 3.0, 0.6, 3), -3.2, 3.0, SHELL)
m.extrude_yz(rounded(-0.55, 0.85, 0.55, 2.15, 0.25, 2), 3.0, 3.4, SHELL, left=False)
with m.part('level'):
    m.extrude_yz(rounded(-0.88, 0.32, 0.88, 2.68, 0.32, 2), F0, F1, LEVEL)
with m.part('bolt'):
    bolt = [(0.30, 2.45), (-0.20, 2.45), (-0.55, 1.30), (-0.05, 1.30), (-0.30, 0.55), (0.55, 1.75), (0.05, 1.75)]
    m.extrude_xy([(x - 0.1, y) for x, y in bolt], 0.9, 0.98, BOLT, back=False)

path = m.save()
print(path, m.stats())

hexc = lambda c: '#%02X%02X%02X' % rgb565(*c)  # noqa: E731
cfg = {
    'type': 'level',
    'model': 'battery.obj',
    'view': [24, 20],
    'fill': {'groups': ['level'], 'axis': 'x', 'from': F0, 'to': F1},
    'materials': [color_name(material(LEVEL))],
    'colors': [{'upto': u, 'color': hexc(c)} for u, c in LOW],
    'charging': ['bolt'],
}
save_json(os.path.join(os.path.dirname(path), 'battery.json'), cfg)

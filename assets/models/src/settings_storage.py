# SPDX-License-Identifier: GPL-3.0-or-later
"""
The storage block for the settings page: a horizontal bar with rounded
edges, filled from the left with one coloured stretch per kind of file
(games, saves, music, ...), the free space a smoked-glass rest, after the
storage view of phones (a stacked cylinder) laid on its side.

12 x 3 x 3 cm. The stretches are drawn at run time from these groups
(see tools/models/settings.py, type "segments", and settings/storage.json):

  seg       the bar's outside from x = -6 to 6, no ends; drawn once per
            kind of file, squeezed onto its stretch and recoloured
  cap_l     the left end (x = -6), in the first stretch's colour
  cap_r     the right end, modelled at x = 6, moved to the end of the last
            stretch and given its colour (seen through the free glass)
  free      the free space: smoked glass, squeezed onto what is left
  free_cap  the glass end at x = 6
"""
import math
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(__file__), '..', '..', '..', 'tools', 'models'))
from x7model import Model, color_name, glass, material, rgb565, save_json  # noqa: E402

X0, X1 = -6.0, 6.0
HY, HZ, R = 3.0, 1.5, 0.7             # height, half depth, edge radius
SEG = (128, 128, 128)                 # placeholder: every stretch is recoloured
FREE = glass((52, 52, 60), 0.5)
CATEGORIES = [                        # id, name, colour (suggested)
    ('games', 'Games', (248, 204, 48)),
    ('saves', 'Saves and states', (246, 146, 56)),
    ('music', 'Music', (238, 72, 72)),
    ('video', 'Video', (200, 76, 226)),
    ('photos', 'Photos and screenshots', (56, 124, 246)),
    ('ebooks', 'E-books', (64, 210, 120)),
    ('bios', 'BIOS', (48, 200, 214)),
    ('other', 'Other files', (92, 100, 132)),
    ('system', 'X7 Game system', (170, 168, 200)),
]
PREVIEW = {'games': 0.30, 'saves': 0.02, 'music': 0.05, 'video': 0.08, 'photos': 0.02,
           'ebooks': 0.01, 'bios': 0.03, 'other': 0.04, 'system': 0.04}


def profile():
    """The bar's cross-section, (z, y) points: a rounded square."""
    pts = []
    for cz, cy, a0 in ((HZ - R, HY - R, 0), (-HZ + R, HY - R, 90), (-HZ + R, R, 180), (HZ - R, R, 270)):
        for i in range(4):
            a = math.radians(a0 + 30 * i)
            pts.append((round(cz + R * math.cos(a), 4), round(cy + R * math.sin(a), 4)))
    return pts


m = Model('storage', 'settings')
P = profile()
with m.part('seg'):
    m.extrude_yz(P, X0, X1, SEG, right=False, left=False)
with m.part('cap_l'):
    m.extrude_yz(P, X0, X1, SEG, right=False, side=False)
with m.part('cap_r'):
    m.extrude_yz(P, X0, X1, SEG, left=False, side=False)
with m.part('free'):
    m.extrude_yz(P, X0, X1, FREE, right=False, left=False)
with m.part('free_cap'):
    m.extrude_yz(P, X0, X1, FREE, left=False, side=False)

path = m.save()
print(path, m.stats())

hexc = lambda c: '#%02X%02X%02X' % rgb565(*c)  # noqa: E731
cfg = {
    'type': 'segments',
    'model': 'storage.obj',
    'view': [22, 20],
    'axis': 'x', 'from': X0, 'to': X1,
    'segment': 'seg', 'material': color_name(material(SEG)),
    'start_cap': 'cap_l', 'end_cap': 'cap_r',
    'free': ['free', 'free_cap'],
    'categories': [{'id': i, 'name': n, 'color': hexc(c)} for i, n, c in CATEGORIES],
    'preview': PREVIEW,
}
save_json(os.path.join(os.path.dirname(path), 'storage.json'), cfg)

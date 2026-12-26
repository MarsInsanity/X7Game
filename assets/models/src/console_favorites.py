# SPDX-License-Identifier: GPL-3.0-or-later
"""Favorites, the Games page's own entry: a thick golden five-pointed star,
standing upright. No hardware to copy: a simple shape, few polygons (36
triangles each for the console and its small media star)."""
import math
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model  # noqa: E402
from x7shapes import save_system  # noqa: E402

GOLD = (214, 160, 38)
LIGHT = (246, 202, 72)
DARK = (166, 118, 22)


def star(r, rin, n=5):
    pts = []
    for i in range(2 * n):
        a = math.pi / 2 + i * math.pi / n
        rr = r if i % 2 == 0 else rin
        pts.append((rr * math.cos(a), rr * math.sin(a)))
    return pts


def make(name, kind, r, rin, half):
    m = Model(name, kind)
    pts = star(r, rin)
    lo = min(y for _, y in pts)
    pts = [(x, y - lo) for x, y in pts]
    m.extrude_xy(pts, -half, half, GOLD, front=LIGHT, back=DARK)
    print(m.stats())
    print(m.save())
    return m


make('favorites', 'console', 10.0, 4.6, 1.8)
make('favorites', 'media', 4.2, 1.9, 0.9)

if __name__ == '__main__':
    print(save_system('favorites', [24, 20],
                      [((0, 12.0, 3.0), (0, 0, 0)),
                       ((0, 12.0, 0.0), (0, 0, 0))],
                      steps=[{'time': 0.6, 'media': [0, 1]}]))

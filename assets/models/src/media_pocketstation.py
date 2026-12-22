# SPDX-License-Identifier: GPL-3.0-or-later
"""Sony PocketStation (1999), 4.2 x 6.4 x 1.35 cm, standing on its memory
card end with the screen to +Z.

Its programs came on PlayStation discs and were copied into it through the
memory card slot, so the PocketStation itself is the medium: the game's
picture is on its little LCD. From Commons "Sony-PocketStation.jpg" (straight
front). Signature features: the white shell with the half round top, the
clear infrared window in it, the blue-grey surround of the square LCD, the
four small round buttons and the bigger one, the seam of the cover over the
memory card contacts. The lowest 1.3 cm, which go into the slot, are as thin
as a memory card.
"""
import math
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model  # noqa: E402
from x7shapes import back, front  # noqa: E402

WHITE = (239, 239, 243)
SIDE = (206, 207, 214)
SEAM = (156, 158, 169)
BEZEL = (140, 162, 194)       # round the LCD
WINDOW = (82, 93, 107)        # the infrared window
HOLE = (41, 40, 49)
GOLD = (222, 178, 72)
LCD = (173, 182, 173)         # plain LCD (picture fallback)

R, H, YT = 2.1, 6.4, 1.3      # half width, height, top of the thin end
ZF, ZB = 0.72, -0.6
N = 8


def outline(y0, inset=0.0):
    top = [((R - inset) * math.cos(math.pi * i / N), H - R + (R - inset) * math.sin(math.pi * i / N)) for i in range(N + 1)]
    return [(-R + inset, y0), (R - inset, y0)] + top


def unit(m, white=WHITE, side=SIDE, picture=True):
    """the PocketStation; also used docked in console_pocketstation.py"""
    m.extrude_xy(outline(YT), ZB, ZF - 0.2, white, front=False, side=side)
    a, b = outline(YT), outline(YT, 0.2)
    b[0], b[1] = (-R + 0.2, YT), (R - 0.2, YT)
    for i in range(1, len(a)):                           # the rounded front edge
        j = (i + 1) % len(a)
        m.polygon([(*a[i], ZF - 0.2), (*a[j], ZF - 0.2), (*b[j], ZF), (*b[i], ZF)], side,
                  normal=(a[j][1] - a[i][1], a[i][0] - a[j][0], 1.0))
    f = front(m, ZF)
    f.poly(b, white)
    m.extrude_xy([(-R, 0.15), (-R + 0.15, 0), (R - 0.15, 0), (R, 0.15), (R, YT), (-R, YT)], -0.4, 0.4, white, side=side)
    f.poly([(-1.35, 3.05), (1.35, 3.05), (1.55, 3.3), (1.55, 5.45), (1.2, 5.75), (-1.2, 5.75), (-1.55, 5.45), (-1.55, 3.3)], BEZEL, 0.02)
    f.disc(0, 6.0, 0.62, WINDOW, 0.02, seg=8, ry=0.17)
    f.rect(-R + 0.2, 2.82, R - 0.2, 2.9, SEAM)
    for x, y, r in ((-0.79, 2.42, 0.27), (-1.42, 2.02, 0.27), (-0.18, 1.98, 0.27), (-0.85, 1.6, 0.27), (1.12, 2.05, 0.38)):
        f.disc(x, y, r + 0.07, SEAM, 0.02, seg=6)
        f.stud(x, y, r, 0.1, white, seg=6, inset=0.04)
    if picture:
        m.image_xy(-1.2, 3.25, 1.2, 5.5, ZF, fallback=LCD, lift=0.04)
    else:
        f.rect(-1.2, 3.25, 1.2, 5.5, LCD, 0.04)


m = Model('pocketstation', 'media', shell=[WHITE, SIDE])
unit(m)
b = back(m, -0.4)                                        # the memory card contacts
b.rect(-1.7, 0.1, 1.7, 0.75, HOLE)
for i in range(8):
    b.rect(-1.55 + i * 0.4, 0.15, -1.27 + i * 0.4, 0.7, GOLD, 0.03)
back(m, ZB).rect(-1.4, 2.2, 1.4, 4.6, SEAM)
back(m, ZB).rect(-1.32, 2.28, 1.32, 4.52, WHITE, 0.03)

if __name__ == '__main__':
    print(m.stats())
    print(m.save())

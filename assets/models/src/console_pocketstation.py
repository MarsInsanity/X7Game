# SPDX-License-Identifier: GPL-3.0-or-later
"""Sony PS one (2000) with a PocketStation in memory card slot 2, low-poly;
the PS one is 19.3 x 14.4 x 3.8 cm.

A PocketStation gets its programs from a PlayStation, through the memory
card slot, so its console is the PlayStation: the small PS one, to tell it
from the `psx` system's grey one, with a second, clear PocketStation docked
beside the free slot. From Commons "Sony-PSone-Console-FR.jpg" and
"...-01.jpg" (open). What makes it a PS one:
  * the small white slab with big round corners
  * the round disc lid that fills most of the top
  * a round button in each front corner: power, eject
  * two memory card slots in the front, each over its controller port

The game's PocketStation goes into slot 1, the left one, face up, the
contacts first.
"""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model  # noqa: E402
from x7shapes import front, level, rect, save_system  # noqa: E402
import media_pocketstation  # noqa: E402

WHITE = (231, 231, 235)
SEAM = (165, 166, 173)
LID = (239, 239, 243)
PORT = (99, 101, 107)
HOLE = (24, 24, 28)
GREEN = (66, 200, 66)
BLUE = (74, 146, 206)
CLEAR = (173, 186, 198)       # the clear PocketStation
CLEAR2 = (132, 146, 162)

m = Model('pocketstation', 'console')
X, Z, H = 9.65, 7.2, 3.8
g = level(m, 0.0)
o = Model.rounded_rect(-X, -Z, X, Z, 2.6, segments=4)    # (a, b = -z)
fr = [i for i in range(len(o)) if abs(o[i][1] + Z) < 1e-6 and abs(o[(i + 1) % len(o)][1] + Z) < 1e-6]
g.raise_(o, 2.75, WHITE, base=0.25, top=False, skip=fr)
g.raise_(o, 0.45, WHITE, base=3.0, inset=0.55)
XS = max(p[0] for p in o if abs(p[1] + Z) < 1e-6)
S1, S2, SY = -3.3, 3.3, 2.3                              # the slots' middles, their height
SW, SH = 2.25, 0.5                                       # half width, half height
f = front(m, Z)
hole = (S1 - SW, SY - SH, S1 + SW, SY + SH)
f.sheet(rect(-XS, 0.25, XS, 3.0), [hole], WHITE)
f.well(*hole, depth=1.9, color=HOLE)
for c in (S1, S2):                                       # slot frames, controller ports
    f.walls(rect(c - 2.6, 0.3, c + 2.6, 2.98), 0, 0.02, SEAM)
    f.rect(c - 2.6, 1.68, c + 2.6, 1.76, SEAM)
    f.poly([(c - 2.35, 0.55), (c - 2.1, 0.4), (c + 2.1, 0.4), (c + 2.35, 0.55), (c + 2.35, 1.4), (c + 2.1, 1.55), (c - 2.1, 1.55),
            (c - 2.35, 1.4)], PORT, 0.02)
    for d in (-1.45, 0.0, 1.45):
        f.rect(c + d - 0.62, 0.68, c + d + 0.62, 1.27, HOLE, 0.03)
# the disc lid and the two buttons
t = level(m, 3.45)
t.disc(0, 0.85, 6.15, SEAM, 0.02, seg=24)
t.stud(0, 0.85, 5.95, 0.32, LID, seg=24, inset=0.35)
t.rect(-0.9, -5.35, 0.9, -5.15, SEAM, 0.03)
for x, c in ((-7.5, GREEN), (7.5, BLUE)):
    t.disc(x, -4.55, 1.22, SEAM, 0.02, seg=12)
    t.stud(x, -4.55, 1.1, 0.12, LID, seg=12, inset=0.06)
    t.disc(x, -4.55, 0.32, c, 0.14, seg=6)
level(m, 3.77).disc(1.9, -2.6, 0.5, SEAM, 0.02, seg=6)
# the clear PocketStation in slot 2: contacts to the back, face up
n0 = len(m.tris)
media_pocketstation.unit(m, CLEAR, CLEAR2, picture=False)
ry, rx = m.rot_y(180), m.rot_x(-90)
m.transform(range(n0, len(m.tris)), lambda p: (lambda q: (q[0] + S2, q[1] + SY, q[2] + Z - 1.32))(ry(rx(p))))

if __name__ == '__main__':
    print(m.stats())
    print(m.save())
    print(save_system('pocketstation', [18, 38], [((S1, SY, Z + 4.5), (-90, 180, 0)), ((S1, SY, Z - 1.28), (-90, 180, 0))],
                      steps=[{'time': 0.9, 'media': [0, 1]}]))

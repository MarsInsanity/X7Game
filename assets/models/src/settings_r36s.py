# SPDX-License-Identifier: GPL-3.0-or-later
"""
The R36S handheld for the settings page: a see-through shell over the
insides (screen module, button membrane, battery), recoloured to any of the
colours the R36S is sold in (settings/r36s.json, "presets").

About 8.2 x 12.8 x 2.1 cm. The top half (screen) is thin; the bottom half
(grip) is thicker at the back, and the four shoulder buttons sit on the
step between them. Right side: volume buttons and the TF1 (OS) card slot;
left side: power and reset buttons and the TF2 (games) slot; bottom: two
USB-C ports and the headphone jack.

The screen is a picture area (4:3), so the frontend can show something on
it; the shell is one glass material, listed in r36s.json as "shell".
"""
import math
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(__file__), '..', '..', '..', 'tools', 'models'))
from x7model import Model, color_name, glass, glow, material, rgb565, save_json  # noqa: E402

PRESETS = [                                   # name, colour, opacity
    ('Transparent purple', (116, 88, 222), 0.5),
    ('Transparent black', (36, 36, 44), 0.625),
    ('Transparent white', (236, 238, 244), 0.375),
    ('Transparent orange', (244, 128, 36), 0.5),
    ('Transparent blue', (56, 120, 232), 0.5),
    ('White', (236, 236, 236), 1.0),
    ('Red', (210, 44, 52), 1.0),
    ('Yellow', (246, 206, 60), 1.0),
    ('Macaron pink', (244, 176, 196), 1.0),
    ('Macaron blue', (150, 196, 238), 1.0),
    ('Macaron green', (164, 220, 176), 1.0),
]
SHELL = glass(PRESETS[0][1], PRESETS[0][2])
BLACK = (26, 26, 30)
DARK = (50, 50, 58)
METAL = (168, 172, 184)
BOARD = (196, 198, 206)
BATTERY = (150, 156, 170)
STRIPE = (112, 118, 135)
BLUE, GREEN, RED, YELLOW = (70, 130, 240), (80, 200, 90), (235, 70, 70), (245, 210, 60)
LED = glow((80, 220, 240))

W2, H = 4.1, 12.8                 # half width, height
ZF, ZBK, ZBN = 1.05, -1.05, -0.35  # front, back of the grip, back of the top half
YB, YT = 6.45, 7.25               # the step: grip back up to YB, top-half back from YT
RB, RT = 1.1, 0.4                 # corner radii (front view): bottom, top
BX, BY0, BY1 = 3.8, 6.2, 12.4     # screen bezel: half width, bottom, top


def arc(cx, cy, r, a0, a1, n):
    return [(cx + r * math.cos(math.radians(a0 + (a1 - a0) * i / n)),
             cy + r * math.sin(math.radians(a0 + (a1 - a0) * i / n))) for i in range(n + 1)]


def zback(y):
    if y <= YB:
        return ZBK
    if y >= YT:
        return ZBN
    return ZBK + (ZBN - ZBK) * (y - YB) / (YT - YB)


m = Model('r36s', 'settings')

# ---------------------------------------------------------------- the shell
# outline seen from the front, counter-clockwise, from the bezel's bottom
# left corner level down the left side
left_low = [(-W2, BY0)]
bottom = arc(-W2 + RB, RB, RB, 180, 270, 4) + arc(W2 - RB, RB, RB, 270, 360, 4)
right_side = [(W2, BY0), (W2, YB), (W2, YT)]
top = arc(W2 - RT, H - RT, RT, 0, 90, 3) + arc(-W2 + RT, H - RT, RT, 90, 180, 3)
left_side = [(-W2, YT), (-W2, YB)]
outline = left_low + bottom + right_side + top + left_side

# front: below the bezel, beside it, above it
m.polygon([(x, y, ZF) for x, y in left_low + bottom + [(W2, BY0)]], SHELL, normal=(0, 0, 1))
m.quad((-W2, BY0, ZF), (-BX, BY0, ZF), (-BX, BY1, ZF), (-W2, BY1, ZF), SHELL)
m.quad((BX, BY0, ZF), (W2, BY0, ZF), (W2, BY1, ZF), (BX, BY1, ZF), SHELL)
m.polygon([(x, y, ZF) for x, y in top], SHELL, normal=(0, 0, 1))
# back: the grip, the step, the top half
m.polygon([(x, y, ZBK) for x, y in [(-W2, YB)] + left_low + bottom + [(W2, BY0), (W2, YB)]],
          SHELL, normal=(0, 0, -1))
m.quad((W2, YB, ZBK), (-W2, YB, ZBK), (-W2, YT, ZBN), (W2, YT, ZBN), SHELL)
m.polygon([(x, y, ZBN) for x, y in [(W2, YT)] + top + [(-W2, YT)]], SHELL, normal=(0, 0, -1))
# the walls round the outline
for i in range(len(outline)):
    (xa, ya), (xb, yb) = outline[i], outline[(i + 1) % len(outline)]
    m.quad((xa, ya, ZF), (xa, ya, zback(ya)), (xb, yb, zback(yb)), (xb, yb, ZF), SHELL)

# ---------------------------------------------------------------- the insides
# screen: a black glass bezel standing just proud of the shell, the picture on it
m.box(-BX, BY0, 0.95, BX, BY1, 1.08, BLACK, faces={'back': None})
m.image_xy(-3.555, 6.635, 3.555, 11.965, 1.08, fallback=(20, 22, 30))
# the screen module behind it, seen through the back
m.box(-3.85, 6.3, -0.22, 3.85, 12.5, 0.94, METAL)
# the button membrane under the front of the grip, and the speaker on it
board = [(-3.9, 6.2)] + arc(-3.0, 1.1, 0.9, 180, 270, 3) + arc(3.0, 1.1, 0.9, 270, 360, 3) + [(3.9, 6.2)]
m.polygon([(x, y, 0.92) for x, y in board], BOARD, normal=(0, 0, 1))
m.polygon([(0.7 * math.cos(2 * math.pi * i / 8), 5.3 + 0.7 * math.sin(2 * math.pi * i / 8), 0.93)
           for i in range(8)], DARK, normal=(0, 0, 1))
# the battery filling the grip, its label lines seen through the back
m.box(-3.3, 0.7, -0.95, 3.3, 5.9, 0.85, BATTERY)
for y in (1.8, 3.0, 4.2):
    m.polygon([(-2.9, y, -0.97), (2.9, y, -0.97), (2.9, y + 0.12, -0.97), (-2.9, y + 0.12, -0.97)],
              STRIPE, normal=(0, 0, -1))

# ---------------------------------------------------------------- the front
for y, slots in ((5.65, ((-0.6, -0.1), (0.1, 0.6))),
                 (5.3, ((-0.75, -0.3), (-0.2, 0.2), (0.3, 0.75))),
                 (4.95, ((-0.6, -0.1), (0.1, 0.6)))):
    for x0, x1 in slots:
        m.decal_xy([(x0, y - 0.06), (x1, y - 0.06), (x1, y + 0.06), (x0, y + 0.06)], ZF, DARK)
# D-pad
cx, cy, a, L = -2.6, 4.5, 0.31, 0.95
cross = [(cx - a, cy - L), (cx + a, cy - L), (cx + a, cy - a), (cx + L, cy - a), (cx + L, cy + a),
         (cx + a, cy + a), (cx + a, cy + L), (cx - a, cy + L), (cx - a, cy + a), (cx - L, cy + a),
         (cx - L, cy - a), (cx - a, cy - a)]
m.extrude_xy(cross, 0.92, 1.32, BLACK, back=False)
# X, Y, A, B with their letter colours as a mark
for dx, dy, col in ((0, 0.72, BLUE), (-0.72, 0, GREEN), (0.72, 0, RED), (0, -0.72, YELLOW)):
    x, y = 2.6 + dx, 4.5 + dy
    m.cylinder_z(x, y, 0.4, 0.92, 1.36, BLACK, segments=8, back=False)
    m.decal_xy([(x, y - 0.16), (x + 0.16, y), (x, y + 0.16), (x - 0.16, y)], 1.36, col)
# FN, SELECT, START and the power light
for x, y in ((0, 3.65), (-0.62, 2.9), (0.62, 2.9)):
    m.cylinder_z(x, y, 0.32, 0.92, 1.25, BLACK, segments=6, back=False)
m.decal_xy([(-0.06, 3.0), (0.06, 3.0), (0.06, 3.12), (-0.06, 3.12)], ZF, LED)
# the two sticks: a dark base in the shell, a black cap
for x in (-2.55, 2.55):
    m.cylinder_z(x, 2.15, 0.95, 0.92, 1.12, DARK, segments=8, back=False)
    m.cylinder_z(x, 2.15, 0.68, 1.12, 1.55, BLACK, segments=8, back=False)

# ---------------------------------------------------------------- around it
# shoulder buttons on the step at the back (L1 outermost left, as held)
trigger = [(-0.37, 7.22), (-1.08, 6.42), (-1.14, 7.3), (-0.98, 8.2), (-0.62, 8.5), (-0.37, 8.42)]
for x0, x1 in ((-3.95, -2.45), (-2.3, -0.8), (0.8, 2.3), (2.45, 3.95)):
    m.extrude_yz(trigger, x0, x1, BLACK)
# right side: volume buttons, TF1 (OS) slot; left side: power, reset, TF2 (games) slot
m.box(W2, 9.4, 0.13, W2 + 0.18, 11.2, 0.57, BLACK, faces={'left': None})
m.box(-W2 - 0.18, 10.3, 0.15, -W2, 11.1, 0.55, BLACK, faces={'right': None})
for sx in (1, -1):
    x = sx * (W2 + 0.02)
    m.polygon([(x, 6.7, 0.27), (x, 7.7, 0.27), (x, 7.7, 0.43), (x, 6.7, 0.43)], DARK, normal=(sx, 0, 0))
m.polygon([(-W2 - 0.02, 9.75, 0.28), (-W2 - 0.02, 9.95, 0.28), (-W2 - 0.02, 9.95, 0.42),
           (-W2 - 0.02, 9.75, 0.42)], DARK, normal=(-1, 0, 0))
# bottom: two USB-C ports, the headphone jack between them
for x in (-1.35, 1.35):
    m.polygon([(x - 0.4, -0.02, -0.14), (x + 0.4, -0.02, -0.14), (x + 0.4, -0.02, 0.14),
               (x - 0.4, -0.02, 0.14)], METAL, normal=(0, -1, 0))
    m.polygon([(x - 0.3, -0.04, -0.06), (x + 0.3, -0.04, -0.06), (x + 0.3, -0.04, 0.06),
               (x - 0.3, -0.04, 0.06)], DARK, normal=(0, -1, 0))
m.polygon([(0.2 * math.cos(math.pi * i / 3), -0.02, 0.2 * math.sin(math.pi * i / 3)) for i in range(6)],
          DARK, normal=(0, -1, 0))
# screws at the back
for x, y, z in ((-3.3, 7.8, ZBN), (3.3, 7.8, ZBN), (-3.3, 12.0, ZBN), (3.3, 12.0, ZBN),
                (-3.3, 0.9, ZBK), (3.3, 0.9, ZBK)):
    m.polygon([(x, y - 0.13, z - 0.02), (x + 0.13, y, z - 0.02), (x, y + 0.13, z - 0.02),
               (x - 0.13, y, z - 0.02)], METAL, normal=(0, 0, -1))

path = m.save()
print(path, m.stats())

# ---------------------------------------------------------------- r36s.json
cfg = {
    'type': 'shell',
    'model': 'r36s.obj',
    'view': [28, 14],
    'shell': [color_name(material(SHELL))],
    'presets': [{'name': n, 'color': '#%02X%02X%02X' % rgb565(*c), 'opacity': o} for n, c, o in PRESETS],
    'default': PRESETS[0][0],
}
save_json(os.path.join(os.path.dirname(path), 'r36s.json'), cfg)

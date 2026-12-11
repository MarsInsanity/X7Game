# SPDX-License-Identifier: GPL-3.0-or-later
"""
The R36S, for the ports folder (games ported to the handheld itself): the
console X7 Game runs on, in transparent purple, its microSD card going into
the TF1 slot.

The same handheld as settings_r36s.py, at real size (about 8.2 x 12.8 x
2.1 cm): a see-through shell over the insides, the four shoulder buttons on
the step at the back, the volume buttons on the right side, power and reset
on the left, two USB-C ports and the headphone jack at the bottom.

The card slot (from photos and the Handhelds Wiki's slot diagram):
- TF1, the slot for the system card, is on the right side, level with the
  bottom of the screen; TF2 is the same on the left. X7 Game runs from TF1
  and doesn't use TF2, so the card goes into TF1.
- The slot is a slit in the side wall, 1.2 x 0.18 cm, with the card lying
  flat, parallel to the screen. Behind it is the card socket, a metal
  sleeve on the front of the main board, between the board and the screen
  module; the card slides 1.5 cm in, towards the middle, and its end stays
  just proud of the wall.
- The sockets don't show on the back of the main board in photos, so they
  sit on its front: the card's contacts face the board (the back) and its
  label faces the screen.

The insides show through the shell: the screen module and the main board
behind the screen, the button membrane and speaker in the grip, the battery
behind them, and the card socket.

The shell is one glass material (g_RRGGBB_N), drawn as the README's "Glass
and glow" says.
"""
import math
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(__file__), '..', '..', '..', 'tools', 'models'))
from x7model import Model, glass, glow  # noqa: E402

SHELL = glass((116, 88, 222), 0.5)    # Transparent purple, as settings/r36s.json's default
BLACK = (26, 26, 30)
DARK = (50, 50, 58)
SCREEN = (20, 22, 30)
PCB = (34, 34, 40)
METAL = (168, 172, 184)
BOARD = (196, 198, 206)
BATTERY = (150, 156, 170)
BLUE, GREEN, RED, YELLOW = (70, 130, 240), (80, 200, 90), (235, 70, 70), (245, 210, 60)
LED = glow((80, 220, 240))

W2, H = 4.1, 12.8                 # half width, height
ZF, ZBK, ZBN = 1.05, -1.05, -0.35  # front, back of the grip, back of the top half
YB, YT = 6.45, 7.25               # the step: grip back up to YB, top-half back from YT
RB, RT = 1.1, 0.4                 # corner radii (front view): bottom, top
BX, BY0, BY1 = 3.8, 6.2, 12.4     # screen bezel: half width, bottom, top

# the TF1 slot in the right wall, and the socket behind it
SY0, SY1 = 6.6, 7.8               # the slit: bottom, top
SZ0, SZ1 = 0.26, 0.44             # the slit: back, front
SX = 2.5                          # the socket's inner end
ZPCB = 0.2                        # the main board's back, behind the socket
ZLCD = 0.6                        # the screen module's back, in front of it


def arc(cx, cy, r, a0, a1, n):
    return [(cx + r * math.cos(math.radians(a0 + (a1 - a0) * i / n)),
             cy + r * math.sin(math.radians(a0 + (a1 - a0) * i / n))) for i in range(n + 1)]


def zback(y):
    if y <= YB:
        return ZBK
    if y >= YT:
        return ZBN
    return ZBK + (ZBN - ZBK) * (y - YB) / (YT - YB)


def right_wall(m):
    """The straight right side, x = W2 from the bottom corner up to the top
    one, with the TF1 slit cut out. Faces +x."""
    ys = sorted({RB, BY0, YB, YT, SY0, SY1, H - RT})

    def strip(ya, yb, za, zb, zc, zd):
        # from (ya: za..zb) to (yb: zc..zd), the lower z first
        m.quad((W2, ya, zb), (W2, ya, za), (W2, yb, zc), (W2, yb, zd), SHELL)

    for ya, yb in zip(ys, ys[1:]):
        if SY0 <= ya and yb <= SY1:          # beside the slit: above and below it
            strip(ya, yb, SZ1, ZF, SZ1, ZF)
            strip(ya, yb, zback(ya), SZ0, zback(yb), SZ0)
        else:
            strip(ya, yb, zback(ya), ZF, zback(yb), ZF)


def socket(m):
    """The card socket: a metal sleeve from the slit to SX, open at the
    wall. Its inside is seen through the slit, its outside through the
    shell."""
    x0, x1 = SX, W2
    # inside: top, bottom, back, front, and the end
    m.quad((x0, SY1, SZ1), (x1, SY1, SZ1), (x1, SY1, SZ0), (x0, SY1, SZ0), DARK)
    m.quad((x0, SY0, SZ0), (x1, SY0, SZ0), (x1, SY0, SZ1), (x0, SY0, SZ1), DARK)
    m.polygon([(x0, SY0, SZ0), (x0, SY1, SZ0), (x1, SY1, SZ0), (x1, SY0, SZ0)], METAL, normal=(0, 0, 1))
    m.polygon([(x0, SY0, SZ1), (x0, SY1, SZ1), (x1, SY1, SZ1), (x1, SY0, SZ1)], METAL, normal=(0, 0, -1))
    m.polygon([(x0, SY0, SZ0), (x0, SY0, SZ1), (x0, SY1, SZ1), (x0, SY1, SZ0)], BLACK, normal=(1, 0, 0))
    # outside: the sleeve's top and bottom edges and its inner end (the
    # front is under the screen module, the back on the main board)
    m.polygon([(x0, SY1, SZ0), (x0, SY1, SZ1), (x1, SY1, SZ1), (x1, SY1, SZ0)], METAL, normal=(0, 1, 0))
    m.polygon([(x0, SY0, SZ0), (x0, SY0, SZ1), (x1, SY0, SZ1), (x1, SY0, SZ0)], METAL, normal=(0, -1, 0))
    m.polygon([(x0, SY0, SZ0), (x0, SY0, SZ1), (x0, SY1, SZ1), (x0, SY1, SZ0)], METAL, normal=(-1, 0, 0))


def drop_undersides(m):
    """Leave out the solid faces that point straight down (as the Lynx
    does): every frontend camera looks from above, at a pitch of 8 to 30
    degrees, so they are never seen. Glass stays whole: it is drawn from
    both sides, so its lower faces show through the rest of the shell."""
    keep = []
    for t, (ia, ib, ic, col) in enumerate(m.tris):
        a, b, c = m.verts[ia], m.verts[ib], m.verts[ic]
        u = [b[k] - a[k] for k in range(3)]
        v = [c[k] - a[k] for k in range(3)]
        n = (u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0])
        if col == SHELL or n[1] > -0.98 * math.sqrt(n[0] ** 2 + n[1] ** 2 + n[2] ** 2):
            keep.append(t)
    m.tris = [m.tris[t] for t in keep]
    m.parts = {i: m.parts[t] for i, t in enumerate(keep) if t in m.parts}
    m.uvs = {i: m.uvs[t] for i, t in enumerate(keep) if t in m.uvs}


m = Model('ports', 'console')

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
# the walls round the outline; the straight right side has the slit
for i in range(len(outline)):
    (xa, ya), (xb, yb) = outline[i], outline[(i + 1) % len(outline)]
    if xa == W2 and xb == W2:
        continue
    m.quad((xa, ya, ZF), (xa, ya, zback(ya)), (xb, yb, zback(yb)), (xb, yb, ZF), SHELL)
right_wall(m)

# ---------------------------------------------------------------- the insides
# screen: a black glass bezel just proud of the shell, the panel on it
m.quad((-BX, BY0, 1.08), (BX, BY0, 1.08), (BX, BY1, 1.08), (-BX, BY1, 1.08), BLACK)
m.decal_xy([(-3.555, 6.635), (3.555, 6.635), (3.555, 11.965), (-3.555, 11.965)], 1.08, SCREEN, lift=0.01)
# the screen module behind it, and the main board behind that
m.box(-3.85, 6.3, ZLCD, 3.85, 12.5, 0.94, METAL, faces={'front': None})
m.polygon([(-3.9, 6.3, ZPCB), (3.9, 6.3, ZPCB), (3.9, 12.5, ZPCB), (-3.9, 12.5, ZPCB)], PCB, normal=(0, 0, -1))
socket(m)
# the button membrane under the front of the grip, and the speaker on it
board = [(-3.9, 6.2)] + arc(-3.0, 1.1, 0.9, 180, 270, 3) + arc(3.0, 1.1, 0.9, 270, 360, 3) + [(3.9, 6.2)]
m.polygon([(x, y, 0.92) for x, y in board], BOARD, normal=(0, 0, 1))
m.polygon([(0.7 * math.cos(2 * math.pi * i / 8), 5.3 + 0.7 * math.sin(2 * math.pi * i / 8), 0.93)
           for i in range(8)], DARK, normal=(0, 0, 1))
# the battery filling the grip
m.box(-3.3, 0.7, -0.95, 3.3, 5.9, 0.85, BATTERY, faces={'front': None})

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
    m.decal_xy([(x + 0.95 * math.cos(2 * math.pi * i / 8), 2.15 + 0.95 * math.sin(2 * math.pi * i / 8))
                for i in range(8)], ZF, DARK)
    m.cylinder_z(x, 2.15, 0.68, ZF, 1.55, BLACK, segments=8, back=False)

# ---------------------------------------------------------------- around it
# shoulder buttons on the step at the back (L1 outermost left, as held)
trigger = [(-0.37, 7.22), (-1.08, 6.42), (-1.14, 7.35), (-0.8, 8.45), (-0.37, 8.42)]
for x0, x1, ends in ((-3.95, -2.45, {'right': False}), (-2.3, -0.8, {'left': False}),
                     (0.8, 2.3, {'right': False}), (2.45, 3.95, {'left': False})):
    m.extrude_yz(trigger, x0, x1, BLACK, **ends)
# right side: volume buttons (the TF1 slit is in the wall); left side:
# power and reset buttons, the TF2 slot
m.box(W2, 9.4, 0.13, W2 + 0.18, 11.2, 0.57, BLACK, faces={'left': None})
m.box(-W2 - 0.18, 10.3, 0.15, -W2, 11.1, 0.55, BLACK, faces={'right': None})
m.polygon([(-W2 - 0.02, SY0, SZ0), (-W2 - 0.02, SY1, SZ0), (-W2 - 0.02, SY1, SZ1),
           (-W2 - 0.02, SY0, SZ1)], DARK, normal=(-1, 0, 0))
m.polygon([(-W2 - 0.02, 9.75, 0.28), (-W2 - 0.02, 9.95, 0.28), (-W2 - 0.02, 9.95, 0.42),
           (-W2 - 0.02, 9.75, 0.42)], DARK, normal=(-1, 0, 0))
drop_undersides(m)
path = m.save()
print(path, m.stats())

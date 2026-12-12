# SPDX-License-Identifier: GPL-3.0-or-later
"""ColecoVision (Coleco, 1982), low-poly.

Size: 38.1 x 24.1 cm and 10.2 cm tall with a cartridge in (Computer History
Museum, catalogue 102626599: "15w x 4h x 9 1/2l (in)", "Donkey Kong
cartridge inside"); the 24.1 cm include the expansion-module box on the
front, the bottom-view photo gives the body 0.605 of the width deep
(23.0 cm). Height of the case, 5.7 cm, from the front and back photos.

Built after Evan Amos' Commons photos (ColecoVision-Console-FL / -FR /
-Front / -Back / -BR / -Bottom, -Empty-FL / -Empty-FR, -wController-L):
  * a glossy black slab with rounded corners and a bevelled top edge, on a
    slightly inset dark base
  * front: a long brushed-silver band with a black stripe along its lower
    part (where the logo is, here plain) and, low on the right, the
    expansion-module interface: a black box reaching up to that stripe and
    standing 1 cm proud of the front, with its cover on
  * top, left half: the controller bay, a well in which the two hand
    controllers lie side by side, joystick to the left, keypad (4 x 3 light
    keys, * and # dark) to the right; in front of it a strip of vent slots
  * top, right half: vent slots along the back, then the textured dark
    panel; its front edge steps back round the cartridge slot, a raised
    black frame with the light grey spring flap inside; in front of the
    slot the silver label plate (ON / OFF, INSERT CARTRIDGE HERE, RESET),
    the power slider to its left and the square RESET button to its right
  * back: power socket, RF jack, channel switch

The cartridge (media/colecovision.obj) goes straight DOWN into the slot,
label to the front (towards the label plate and the player), the end with
the grip ribs up. The flap ("flap", hinged on its back edge) swings down
against the slot's back wall ahead of it. Seated, the cartridge's top is
10.6 cm above the table: the museum's "4 in" with a cartridge in, which
can only be rounded (the case alone is 5.7 cm, and 4.9 cm of the 10.3 cm
cartridge stand out of the slot in the photos with a cartridge in:
CBS Coleco Vision (26347188020).jpg, Colecovision.jpg).
"""
import math
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model  # noqa: E402

BODY = (26, 26, 28)          # glossy black case
EDGE = (44, 44, 48)          # bevelled top edge: so the outline reads
BASE = (14, 14, 16)          # inset base
DARK = (6, 6, 8)             # wells, vent slots, sockets
PANEL = (54, 54, 56)         # textured panel
SILVER = (196, 198, 204)     # front band, label plate, knob tops
BEZEL = (40, 40, 42)         # slot frame, reset bezel, expansion box cover
CTRL = (34, 34, 36)          # controller bodies
KEY = (206, 206, 200)        # light keys
FLAP = (150, 152, 156)       # the slot's spring flap

HX, HZ, H = 19.05, 11.5, 5.7     # half width, half depth, case height
YB = 0.5                         # base / case seam
BI = 0.5                         # base inset
CH = 0.8                         # corner chamfer (plan view)
TB = 0.45                        # top bevel (in and down)

# the cartridge and its slot (shared with media_colecovision.py)
CART_W, CART_H, CART_T = 8.2, 10.3, 2.0
SLOT_X = 8.15                    # slot centre x
FLAP_T = 0.12
SLX = CART_W / 2 + 0.15          # slot half length (x)
SZ0 = 1.6                        # slot back wall
SZ1 = SZ0 + FLAP_T + 0.08 + CART_T + 0.25   # slot front wall
SEAT = 0.3                       # the cartridge's bottom when seated
FR = 0.65                        # slot frame width
FRH = 0.2                        # slot frame height above the top
CART_Z = SZ0 + 0.02 + FLAP_T + 0.08 + CART_T / 2   # cartridge centre z when seated

m = Model('colecovision', 'console')


def octagon(hx, hz, c):
    return [(-hx + c, hz), (hx - c, hz), (hx, hz - c), (hx, -hz + c),
            (hx - c, -hz), (-hx + c, -hz), (-hx, -hz + c), (-hx, hz - c)]


def clip(poly, a, b, c):
    """keep the part of a convex 2D polygon where a*x + b*z <= c"""
    out = []
    n = len(poly)
    for i in range(n):
        p, q = poly[i], poly[(i + 1) % n]
        dp, dq = a * p[0] + b * p[1] - c, a * q[0] + b * q[1] - c
        if dp <= 0:
            out.append(p)
        if (dp < 0 < dq) or (dq < 0 < dp):
            t = dp / (dp - dq)
            out.append((p[0] + (q[0] - p[0]) * t, p[1] + (q[1] - p[1]) * t))
    return out


def top_piece(poly, x0=None, x1=None, z0=None, z1=None):
    for a, b, c in ((-1, 0, None if x0 is None else -x0), (1, 0, x1),
                    (0, -1, None if z0 is None else -z0), (0, 1, z1)):
        if c is not None:
            poly = clip(poly, a, b, c)
    if len(poly) >= 3:
        m.polygon([(x, H, z) for x, z in poly], BODY, normal=(0, 1, 0))


def well(x0, x1, z0, z1, y0, y1, color):
    """walls (facing in) and floor of a rectangular well from y1 down to y0"""
    m.polygon([(x0, y0, z1), (x0, y1, z1), (x1, y1, z1), (x1, y0, z1)], color, normal=(0, 0, -1))
    m.polygon([(x0, y0, z0), (x1, y0, z0), (x1, y1, z0), (x0, y1, z0)], color, normal=(0, 0, 1))
    m.polygon([(x0, y0, z0), (x0, y1, z0), (x0, y1, z1), (x0, y0, z1)], color, normal=(1, 0, 0))
    m.polygon([(x1, y0, z0), (x1, y0, z1), (x1, y1, z1), (x1, y1, z0)], color, normal=(-1, 0, 0))
    m.polygon([(x0, y0, z0), (x0, y0, z1), (x1, y0, z1), (x1, y0, z0)], color, normal=(0, 1, 0))


def top_rect(x0, z0, x1, z1, color, lift=0.02):
    m.decal_xz([(x0, z0), (x1, z0), (x1, z1), (x0, z1)], H, color, lift=lift)


# ---------------------------------------------------------------- case
m.prism(octagon(HX - BI, HZ - BI, CH - 0.2), 0, YB, BASE, top=False, bottom=False)
m.prism(octagon(HX, HZ, CH), YB, H - TB, BODY, top=False, bottom=False)
lo, hi = octagon(HX, HZ, CH), octagon(HX - TB, HZ - TB, CH - 0.2)
for i in range(8):
    j = (i + 1) % 8
    m.polygon([(lo[i][0], H - TB, lo[i][1]), (lo[j][0], H - TB, lo[j][1]),
               (hi[j][0], H, hi[j][1]), (hi[i][0], H, hi[i][1])], EDGE,
              normal=(lo[i][0] + lo[j][0] - hi[i][0] - hi[j][0], 2 * TB,
                      lo[i][1] + lo[j][1] - hi[i][1] - hi[j][1]))
# the base's underside of the case (the 0.5 cm ledge) points down: left out

# top surface round the controller bay and the slot (with its frame)
BX0, BX1, BZ0, BZ1 = -17.4, -0.3, -10.2, 3.4          # controller bay
FX0, FX1 = SLOT_X - SLX - FR, SLOT_X + SLX + FR        # slot frame (outer)
FZ0, FZ1 = SZ0 - FR, SZ1 + FR
top = hi
top_piece(top, x1=BX0)
top_piece(top, x0=BX0, x1=BX1, z1=BZ0)
top_piece(top, x0=BX0, x1=BX1, z0=BZ1)
top_piece(top, x0=BX1, x1=FX0)
top_piece(top, x0=FX0, x1=FX1, z1=FZ0)
top_piece(top, x0=FX0, x1=FX1, z0=FZ1)
top_piece(top, x0=FX1)

# ---------------------------------------------------------------- front
ZF = HZ + 0.02
m.decal_xy([(-HX + 0.9, 1.7), (HX - 0.9, 1.7), (HX - 0.9, 4.5), (-HX + 0.9, 4.5)], HZ, SILVER)
# its lower part is a black stripe (the logo's, left plain) over a thin silver line
m.decal_xy([(-HX + 1.05, 1.85), (HX - 1.05, 1.85), (HX - 1.05, 2.85), (-HX + 1.05, 2.85)], HZ, BEZEL, lift=0.04)
# expansion-module interface: a black box with its cover on
EX0, EX1, EY1, EZ1 = 3.45, 14.6, 2.9, HZ + 1.05
m.box(EX0, 0.1, HZ, EX1, EY1, EZ1, BODY, faces={'back': None, 'bottom': None, 'top': EDGE})
m.decal_xy([(EX0 + 0.35, 0.4), (EX1 - 0.35, 0.4), (EX1 - 0.35, EY1 - 0.3), (EX0 + 0.35, EY1 - 0.3)],
           EZ1, BEZEL)
m.decal_xy([(7.8, 0.75), (10.25, 0.75), (10.25, 1.05), (7.8, 1.05)], EZ1, DARK, lift=0.04)

# ---------------------------------------------------------------- back
for x0, x1, y0, y1 in ((-4.6, -3.7, 2.4, 3.2), (-2.9, -1.4, 1.6, 3.4), (11.2, 12.6, 2.2, 3.0)):
    m.polygon([(x1, y0, -HZ - 0.02), (x0, y0, -HZ - 0.02), (x0, y1, -HZ - 0.02), (x1, y1, -HZ - 0.02)],
              DARK, normal=(0, 0, -1))

# ---------------------------------------------------------------- top, right half
# vent slots along the back
for i in range(18):
    x = 1.0 + i * 0.92
    top_rect(x, -10.55, x + 0.42, -8.35, DARK)
# the textured panel, stepping back round the slot frame
m.decal_xz([(0.6, -8.05), (17.6, -8.05), (17.6, 3.4), (FX1 + 0.15, 3.4), (FX1 + 0.15, FZ0 - 0.15),
            (FX0 - 0.15, FZ0 - 0.15), (FX0 - 0.15, 3.4), (0.6, 3.4)], H, PANEL)
# the label plate in front of the slot, the power slider left of it, RESET right of it
top_rect(2.4, FZ1 + 0.2, 14.0, 9.55, SILVER)
top_rect(2.55, FZ1 + 0.35, 4.6, FZ1 + 1.05, BEZEL, lift=0.04)
top_rect(-0.25, 6.6, 1.65, 8.7, DARK)
m.box(0.05, H, 6.85, 1.35, H + 0.25, 7.55, BEZEL, faces={'bottom': None})
top_rect(14.35, 6.2, 17.0, 9.2, BEZEL)
m.decal_xz([(15.7 + 0.8 * math.cos(math.radians(a)), 7.7 - 0.8 * math.sin(math.radians(a)))
            for a in range(0, 360, 45)], H, DARK, lift=0.04)

# the slot: raised frame, well, spring flap
FT = H + FRH
SX0, SX1 = SLOT_X - SLX, SLOT_X + SLX
m.box(FX0, H, FZ0, FX1, FT, FZ1, BEZEL, faces={'bottom': None, 'top': None})
for poly in ([(FX0, FZ1), (FX1, FZ1), (SX1, SZ1), (SX0, SZ1)], [(SX0, SZ0), (SX1, SZ0), (FX1, FZ0), (FX0, FZ0)],
             [(FX0, FZ0), (SX0, SZ0), (SX0, SZ1), (FX0, FZ1)], [(SX1, SZ0), (FX1, FZ0), (FX1, FZ1), (SX1, SZ1)]):
    m.polygon([(x, FT, z) for x, z in poly], BEZEL, normal=(0, 1, 0))
well(SX0, SX1, SZ0, SZ1, SEAT - 0.05, FT, DARK)

FY = H - 0.3                     # the flap's underside, closed
PIVOT = (SLOT_X, FY, SZ0 + 0.02)
with m.part('flap'):
    m.box(SX0 + 0.05, FY, SZ0 + 0.02, SX1 - 0.05, FY + FLAP_T, SZ1 - 0.04, FLAP,
          faces={'bottom': DARK, 'back': DARK, 'left': DARK, 'right': DARK, 'front': DARK})

# ---------------------------------------------------------------- top, left half
# vent slots in front of the controller bay
for i in range(16):
    x = -17.15 + i * 0.79
    top_rect(x, 4.95, x + 0.38, 10.2, DARK)
# the bay: a dark well the controllers lie in
BF = H - 1.3
well(BX0, BX1, BZ0, BZ1, BF, H, DARK)

CT = H - 0.12                    # controller top


def controller(z0, z1):
    x0, x1 = BX0 + 0.3, BX1 - 0.9
    m.box(x0, BF, z0, x1, CT, z1, CTRL, faces={'bottom': None})
    zc = (z0 + z1) / 2
    # keypad: 4 rows of 3 keys, lying sideways (rows along x); * and # dark
    for r in range(4):
        for c in range(3):
            kx = x1 - 6.2 + r * 1.5
            kz = zc - 1.35 + c * 1.35
            dark = r == 3 and c != 1
            m.decal_xz([(kx, kz - 0.5), (kx + 1.15, kz - 0.5), (kx + 1.15, kz + 0.5), (kx, kz + 0.5)],
                       CT, DARK if dark else KEY, lift=0.03)
    # joystick: base cup, stalk, knob with a silver top
    jx = x0 + 2.0
    m.decal_xz([(jx + 1.45 * math.cos(math.radians(a)), zc - 1.45 * math.sin(math.radians(a)))
                for a in range(0, 360, 45)], CT, DARK, lift=0.03)
    m.cylinder(jx, zc, 0.32, CT, CT + 1.9, BEZEL, segments=4, top=False, bottom=False)
    m.cylinder(jx, zc, 1.6, CT + 1.9, CT + 3.3, CTRL, segments=8, top=SILVER, bottom=False)
    m.decal_xz([(x0 + 4.2, zc - 1.0), (x0 + 6.6, zc - 1.0), (x0 + 6.6, zc + 1.0), (x0 + 4.2, zc + 1.0)],
               CT, BEZEL, lift=0.03)


controller(BZ0 + 0.3, BZ0 + 6.75)       # player 1, at the back
controller(BZ0 + 7.05, BZ1 - 0.3)       # player 2, in front

if __name__ == '__main__':
    path = m.save()
    print(path, m.stats())
    print('slot x %.3f..%.3f z %.3f..%.3f seat %.3f  cart z %.4f  flap pivot %s' % (
        SX0, SX1, SZ0, SZ1, SEAT, CART_Z, [round(v, 4) for v in PIVOT]))

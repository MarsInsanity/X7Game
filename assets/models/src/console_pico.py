# SPDX-License-Identifier: GPL-3.0-or-later
"""Sega Pico (Kids Computer Pico, Japan 1993; Sega Pico, West 1994), open
as it is used, low-poly.

Colourway: the Japanese HPC-0007's yellow and dark blue (yellow base with a
dark blue drawing pad, dark blue lid). Japan sold most Picos (3.4 million
against about 400,000 in North America, per Wikipedia), and Sega Retro
calls the HPC-0007 the "standard" Pico there for years; the Western
model's teal / purple is the same body.

Size: 37 x 25 cm footprint (370 x 250 mm, Pokepedia's specification of
the console; one source only). The shape and layout come from the photos:
Wikimedia Commons "Kids Computer Pico-01.jpg" (open, yellow / dark blue,
a Storyware book open in the lid), "SEGA Pico folded.png" and "Closed Sega
Pico.jpg" (the Western model closed), and the Centre for Computing
History's photo of a Western Pico open with "A Year at Pooh Corner" in it
(computinghistory.org.uk/det/39949).

  * the base, like a laptop's: the drawing pad (dark blue, a grid of white
    dots) in the middle; on the left the big red button and the four small
    ones (blue, white, orange, green) on a raised oval; on the right the
    Magic Pen lying in its trough; the front edge set back between the
    rounded corners
  * the lid, open and leaning back 14 degrees: a tray in its face; the
    closed book stands in its right half, its pages opening out to the
    left half; across the bottom of the lid a thicker ledge, whose right
    half is the yellow cartridge cover (the slot); the red latch on the
    lid's right side, the folded carry handle along its top
  * the hinge barrel between base and lid

Insertion (the Pico manual: "Once the tab at the base of the book has been
inserted, gently push the cartridge back until it clicks into place"; a
user's guide: put it into the yellow cart cover "while the cart is leaning
toward you", then "push the cart away from you so that it latches"; the
Centre for Computing History: the slot pivots): the yellow cover, moving
part "slot", tips forward 18 degrees about its bottom front edge; the
closed Storyware, cover facing the player and its spine on the left, drops
its tab into the cover's top; then cover and book swing back against the
lid together.

Front faces +Z, origin at the bottom centre.
"""
import math
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model

YEL = (248, 210, 40)        # base, cartridge cover
YEL_D = (206, 162, 22)      # their sides, the pen trough, the button plate
NAVY = (52, 60, 156)        # lid face, pen
NAVY_T = (40, 46, 126)      # the lid's tray
NAVY_D = (28, 32, 92)       # lid sides and back, pad, hinge, tray walls
WHITE = (236, 236, 236)
RED = (222, 36, 36)
ORANGE = (236, 100, 36)
GREEN = (44, 168, 72)
DARK = (16, 16, 30)         # inside the slot

# ---------------------------------------------------------------- base
BW = 18.5                   # half width (37 cm)
BD = 25.0                   # depth
ZF = 15.97                  # front (the model is centred in z)
ZBK = ZF - BD               # back
YB = 3.2                    # base top
REC = 1.3                   # the front edge is set back this far between the rounded corners

m = Model('pico', 'console')


def arc(cx, cz, r, a0, a1, n):
    return [(cx + r * math.cos(math.radians(a0 + (a1 - a0) * i / n)),
             cz + r * math.sin(math.radians(a0 + (a1 - a0) * i / n))) for i in range(n + 1)]


outline = ([(-BW, ZBK), (BW, ZBK)] + arc(BW - 2.5, ZF - 2.5, 2.5, 0, 90, 2)
           + [(12.4, ZF), (11.2, ZF - REC), (-9.4, ZF - REC), (-10.6, ZF)]
           + arc(-BW + 3.0, ZF - 3.0, 3.0, 90, 180, 2))
m.prism(outline, 0.0, YB, YEL, top=YEL, bottom=False, side=YEL_D)

# drawing pad with its grid of dots
PX0, PX1, PZ0, PZ1 = -10.0, 11.8, ZF - 19.0, ZF - 2.6
m.decal_xz([(PX0, PZ0), (PX1, PZ0), (PX1, PZ1), (PX0, PZ1)], YB, NAVY_D, lift=0.02)
for i in range(6):
    for j in range(5):
        x = PX0 + 1.75 + i * (PX1 - PX0 - 3.5) / 5
        z = PZ0 + 1.6 + j * (PZ1 - PZ0 - 3.2) / 4
        m.decal_xz([(x - 0.2, z + 0.15), (x + 0.2, z + 0.15), (x, z - 0.2)], YB, WHITE, lift=0.04)

# buttons: the big red one, and the four small ones on a raised oval plate
m.cylinder(-12.5, ZF - 12.6, 1.45, YB, YB + 0.5, RED, segments=10, bottom=False)
CX, CZ = -15.0, ZF - 8.8
m.decal_xz([(CX + 2.3 * math.cos(math.radians(a)), CZ + 1.9 * math.sin(math.radians(a))) for a in range(0, 360, 45)],
           YB, YEL_D, lift=0.02)
for dx, dz, col in ((-0.68, -0.62, NAVY), (0.68, -0.62, WHITE), (-0.68, 0.62, ORANGE), (0.68, 0.62, GREEN)):
    m.cylinder(CX + dx, CZ + dz, 0.58, YB, YB + 0.38, col, segments=6, bottom=False)

# the Magic Pen lying in its trough along the right edge, tip to the front
TX = 15.25
m.decal_xz([(TX - 1.6, ZF - 17.4), (TX + 1.6, ZF - 17.4), (TX + 1.6, ZF - 1.5), (TX - 1.6, ZF - 1.5)], YB, YEL_D,
           lift=0.02)
PY, PR = YB + 0.55, 0.7
m.cylinder_z(TX, PY, PR, ZF - 15.8, ZF - 3.6, NAVY, segments=6)
m.cylinder_z(TX, PY, PR + 0.04, ZF - 12.6, ZF - 10.8, WHITE, segments=6, front=False, back=False)
ring = [(TX + PR * math.cos(2 * math.pi * i / 6), PY + PR * math.sin(2 * math.pi * i / 6), ZF - 3.6) for i in range(6)]
tip = (TX, PY - 0.1, ZF - 2.1)
for i in range(6):
    m.tri(ring[i], ring[(i + 1) % 6], tip, RED)

# the small red key in the front edge
m.box(3.6, 1.0, ZF - REC - 0.01, 5.2, 2.2, ZF - REC + 0.3, RED, faces={'bottom': None, 'back': None})

# ---------------------------------------------------------------- lid (open)
PHI = 14.0                  # the lid leans back this far from upright
CP, SP = math.cos(math.radians(PHI)), math.sin(math.radians(PHI))
YH, ZH = YB + 1.0, ZBK + 1.2    # hinge axis
LH, LR = 24.0, 2.0          # lid height, top corner radius
NB, NR, NL = -2.4, 1.2, 2.6     # lid back, rim face, ledge face (the tray floor is n = 0)
TX0, TU0, TU1 = 17.2, 0.8, 22.0  # tray: x +-TX0, u TU0..TU1
LX1 = -1.15                 # the ledge's right end
SX0, SX1, SU0, SU1 = -1.05, 17.15, 0.85, 5.0   # the cartridge cover (slot)


def L(x, u, n):
    """lid space (x across, u up the lid from the hinge, n out of its face) -> model space"""
    return (x, YH + u * CP + n * SP, ZH - u * SP + n * CP)


def LN(nx, nu, nn):
    """a direction in lid space -> model space"""
    return (nx, nu * CP + nn * SP, -nu * SP + nn * CP)


def lpoly(pts, color, normal):
    """a polygon given in lid space (x, u, n) with its outward normal in lid space"""
    return m.polygon([L(*p) for p in pts], color, normal=LN(*normal))


def lbox(x0, u0, n0, x1, u1, n1, color, skip=()):
    """a box in lid space; `skip` names sides to leave out"""
    sides = {
        'front': ([(x0, u0, n1), (x1, u0, n1), (x1, u1, n1), (x0, u1, n1)], (0, 0, 1)),
        'back': ([(x0, u0, n0), (x1, u0, n0), (x1, u1, n0), (x0, u1, n0)], (0, 0, -1)),
        'top': ([(x0, u1, n0), (x1, u1, n0), (x1, u1, n1), (x0, u1, n1)], (0, 1, 0)),
        'bottom': ([(x0, u0, n0), (x1, u0, n0), (x1, u0, n1), (x0, u0, n1)], (0, -1, 0)),
        'left': ([(x0, u0, n0), (x0, u1, n0), (x0, u1, n1), (x0, u0, n1)], (-1, 0, 0)),
        'right': ([(x1, u0, n0), (x1, u1, n0), (x1, u1, n1), (x1, u0, n1)], (1, 0, 0)),
    }
    out = []
    for k, (pts, nrm) in sides.items():
        if k not in skip:
            out += lpoly(pts, color if not isinstance(color, dict) else color.get(k, color['*']), nrm)
    return out


# the slab: outline in (x, u), with points where the face's frame changes
lo = ([(-BW, 0.0), (BW, 0.0), (BW, TU0)] + arc(BW - LR, TU1, LR, 0, 90, 2)
      + arc(-BW + LR, TU1, LR, 90, 180, 2) + [(-BW, TU0)])
lpoly([(x, u, NB) for x, u in lo], NAVY_D, (0, 0, -1))
for i in range(len(lo)):
    (xa, ua), (xb, ub) = lo[i], lo[(i + 1) % len(lo)]
    nrm = (ub - ua, -(xb - xa), 0)                # outward (the outline runs counter-clockwise)
    lpoly([(xa, ua, NB), (xb, ub, NB), (xb, ub, NR), (xa, ua, NR)], NAVY_D, nrm)

# the face: a frame around the tray
lpoly([(-BW, 0.0, NR), (BW, 0.0, NR), (BW, TU0, NR), (TX0, TU0, NR), (-TX0, TU0, NR), (-BW, TU0, NR)], NAVY, (0, 0, 1))
lpoly([(TX0, TU0, NR), (BW, TU0, NR), (BW, TU1, NR), (TX0, TU1, NR)], NAVY, (0, 0, 1))
lpoly([(-BW, TU0, NR), (-TX0, TU0, NR), (-TX0, TU1, NR), (-BW, TU1, NR)], NAVY, (0, 0, 1))
top = [(-BW, TU1), (-TX0, TU1), (TX0, TU1)] + arc(BW - LR, TU1, LR, 0, 90, 2) + arc(-BW + LR, TU1, LR, 90, 180, 2)[:-1]
lpoly([(x, u, NR) for x, u in top], NAVY, (0, 0, 1))
# the tray: floor and walls (its bottom wall is hidden by the ledge and the cover)
lpoly([(-TX0, TU0, 0), (TX0, TU0, 0), (TX0, TU1, 0), (-TX0, TU1, 0)], NAVY_T, (0, 0, 1))
lpoly([(-TX0, TU0, 0), (-TX0, TU1, 0), (-TX0, TU1, NR), (-TX0, TU0, NR)], NAVY_D, (1, 0, 0))
lpoly([(TX0, TU0, 0), (TX0, TU1, 0), (TX0, TU1, NR), (TX0, TU0, NR)], NAVY_D, (-1, 0, 0))
lpoly([(-TX0, TU1, 0), (TX0, TU1, 0), (TX0, TU1, NR), (-TX0, TU1, NR)], NAVY_D, (0, -1, 0))
# the ledge across the bottom of the tray, left of the cartridge cover
lbox(-TX0, TU0, 0, LX1, SU1, NL, {'*': NAVY, 'right': NAVY_D, 'bottom': NAVY_D}, skip=('back', 'left'))
lpoly([(-TX0, TU0, NR), (-TX0, SU1, NR), (-TX0, SU1, NL), (-TX0, TU0, NL)], NAVY_D, (-1, 0, 0))
# the latch on the right side; the carry handle, folded down along the top
lbox(BW, 7.0, -1.3, BW + 0.5, 9.2, 0.8, RED, skip=('left',))
lbox(-13.0, LH, -2.1, 13.0, LH + 0.9, 0.9, {'*': NAVY, 'front': NAVY_D, 'left': NAVY_D, 'right': NAVY_D},
     skip=('bottom',))

# the hinge: the base's barrel between the lid's knuckles at the ends
HC = L(0.0, 0.0, -0.6)       # its axis, under the middle of the lid's foot
m.cylinder_x(HC[2], HC[1], 1.0, -BW + 2.4, BW - 2.4, YEL, segments=8)
for x0, x1 in ((-BW + 0.3, -BW + 2.4), (BW - 2.4, BW - 0.3)):
    m.cylinder_x(HC[2], HC[1], 1.05, x0, x1, NAVY_D, segments=8)

# ---------------------------------------------------------------- the cartridge cover (moving part)
MC = 8.2                    # the book's middle (x)
TABX, TABN0, TABN1 = 5.0, 0.2, 0.7    # the book's tab: x +-TABX about MC, n TABN0..TABN1 when seated
OX0, OX1 = MC - TABX - 0.15, MC + TABX + 0.15  # the opening in the cover's top
ON0, ON1 = TABN0 - 0.1, TABN1 + 0.1
OU = 3.55                   # the opening's floor
SN0 = 0.02                  # the cover's back (just off the tray floor)
with m.part('slot'):
    lbox(SX0, SU0, SN0, SX1, SU1, NL, {'*': YEL, 'left': YEL_D, 'right': YEL_D, 'bottom': YEL_D, 'back': YEL_D},
         skip=('top',))
    # its top around the opening
    for pts in ([(SX0, SU1, ON1), (SX1, SU1, ON1), (SX1, SU1, NL), (SX0, SU1, NL)],
                [(SX0, SU1, SN0), (SX1, SU1, SN0), (SX1, SU1, ON0), (SX0, SU1, ON0)],
                [(SX0, SU1, ON0), (OX0, SU1, ON0), (OX0, SU1, ON1), (SX0, SU1, ON1)],
                [(OX1, SU1, ON0), (SX1, SU1, ON0), (SX1, SU1, ON1), (OX1, SU1, ON1)]):
        lpoly(pts, YEL, (0, 1, 0))
    # the opening's walls and floor
    lpoly([(OX0, OU, ON1), (OX1, OU, ON1), (OX1, SU1, ON1), (OX0, SU1, ON1)], DARK, (0, 0, -1))
    lpoly([(OX0, OU, ON0), (OX1, OU, ON0), (OX1, SU1, ON0), (OX0, SU1, ON0)], DARK, (0, 0, 1))
    lpoly([(OX0, OU, ON0), (OX0, SU1, ON0), (OX0, SU1, ON1), (OX0, OU, ON1)], DARK, (1, 0, 0))
    lpoly([(OX1, OU, ON0), (OX1, SU1, ON0), (OX1, SU1, ON1), (OX1, OU, ON1)], DARK, (-1, 0, 0))
    lpoly([(OX0, OU, ON0), (OX1, OU, ON0), (OX1, OU, ON1), (OX0, OU, ON1)], DARK, (0, 1, 0))
    # grip grooves across its front
    for u in (2.0, 2.9, 3.8):
        lpoly([(SX0 + 0.6, u, NL + 0.02), (SX1 - 0.6, u, NL + 0.02), (SX1 - 0.6, u + 0.22, NL + 0.02),
               (SX0 + 0.6, u + 0.22, NL + 0.02)], YEL_D, (0, 0, 1))

# ---------------------------------------------------------------- the insertion, for the system file
OPEN = 18.0                 # the cover tips forward this far
PIVOT = L(0.0, SU0, NL)     # about its bottom front edge
SEAT_U, SEAT_N = SU1 + 0.02 - 1.4, TABN0 + 0.8   # the book's origin (its tab's foot) when seated; media_pico's tab is 1.4 tall, z -0.8..-0.3


def rot_about_pivot(p, a):
    c, s = math.cos(math.radians(a)), math.sin(math.radians(a))
    y, z = p[1] - PIVOT[1], p[2] - PIVOT[2]
    return (p[0], PIVOT[1] + y * c - z * s, PIVOT[2] + y * s + z * c)


def poses():
    seat = L(MC, SEAT_U, SEAT_N)
    out = []
    up = (0.0, math.cos(math.radians(OPEN - PHI)), math.sin(math.radians(OPEN - PHI)))
    t = rot_about_pivot(seat, OPEN)
    out.append(([t[0], t[1] + 9.0 * up[1], t[2] + 9.0 * up[2]], [OPEN - PHI, 0, 0]))
    for a in (OPEN, OPEN * 2 / 3, OPEN / 3, 0.0):
        p = rot_about_pivot(seat, a)
        out.append((list(p), [a - PHI, 0, 0]))
    return out


if __name__ == '__main__':
    print(m.stats())
    print(m.save())
    print('pivot', [round(v, 4) for v in PIVOT], 'angle', OPEN)
    for pos, rot in poses():
        print('{"pos": [%s], "rot": [%s]},' % (', '.join('%.4g' % round(v, 4) for v in pos),
                                               ', '.join('%.4g' % round(v, 4) for v in rot)))

# SPDX-License-Identifier: GPL-3.0-or-later
"""Two-player multi-game arcade cabinet, low poly: MAME's (the arcade
folder). FBNeo's classic single-game cabinet is console_fbneo.py.

72 x 178 x 87 cm. The kind of cabinet people build to run MAME, dressed in
the look of MAME's branding: deep indigo space, a big blue planet rising,
purple nebulae, chrome-blue angular strokes like the slanted letters of
its logo and a fireball streaking across. Its logo and the game characters
that usually crowd that artwork are left out (no text, logos or
trademarks).

The body: straight edges, navy black, deep indigo side panels with
chrome-blue T-molding all round, a wide two-player control panel jutting
out at waist height, a near-upright 4:3 monitor flush with the front, a
speaker panel with two round grilles and the marquee at the top.

Front, top to bottom: the marquee (space, the top of the planet, four
two-tone chrome strokes leaning right, a white strip below them where the
tagline would be and a fireball crossing it), the speaker panel, the
monitor showing a game-select menu (a grid of six games, one picked, in a
chrome-blue frame), the control panel (an indigo overlay; for each player
a ball-top joystick and six buttons in two rows of three, a trackball in
the middle, two white start buttons behind it, chrome T-molding along the
front edge), the lower front with a metal coin door (two lit coin entries,
coin returns, lock) and the recessed toe kick. The side art is a space
scene: the planet rising from the bottom with a chrome atmosphere, two
nebulae, stars and a fireball diving from the upper back to the front.

Back: as on FBNeo's cabinet, so the game board goes in the same way (see
systems/arcade.json). The upper rear door (two round fan vents, a lock)
and, at 43-57 cm, the board hatch: a metal panel (moving part "hatch",
hinged along its bottom edge) that folds down to open the board
compartment. Inside, a plywood shelf with two guide rails and the edge
connector of the wiring harness at the front: the game board slides in
flat, connector first, and plugs in.
"""
import math
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model  # noqa: E402

BODY = (14, 14, 30)          # navy black: front, monitor bezel, speaker panel, back
SPACE = (34, 26, 92)         # deep indigo: side panels, marquee, menu, overlay, rear door
NEBULA = (118, 52, 178)      # purple nebulae, the trackball, a button
CHROME = (164, 200, 236)     # chrome-blue T-molding, the strokes' highlights, grilles
STEEL = (46, 96, 196)        # the planet, the strokes' lower halves, player 2
FLAME = (250, 128, 24)       # the fireballs' tails, a game in the menu
YELLOW = (250, 206, 40)      # the fireballs' cores, a button
RED = (226, 30, 42)          # player 1, lit coin slots
GREEN = (60, 200, 90)
WHITE = (245, 245, 245)      # stars, the tagline strip, start buttons, harness connector
METAL = (112, 112, 124)      # coin door, trackball ring, board hatch, rails
WOOD = (186, 146, 92)        # plywood shelf in the board compartment
INNER = (8, 8, 12)           # compartment inside, slots, vents

m = Model('arcade', 'console')

HW = 36.0                    # half width at the side panels' outer faces
IN = 34.2                    # inner face of a side panel (body half width)
BACK = -37.0                 # the back (vertical, full height)
TOP = 178.0

# ---------------------------------------------------------------- profiles
# (z, y) side profile of the side panels, all straight edges: bottom, the
# vertical lower front, the control panel jutting out, the edge running up
# beside the monitor, the speaker box stepping forward, the straight top
# front beside the marquee, the top and the back
SIDE_PROF = [(BACK, 0.0), (34.0, 0.0), (34.0, 78.0), (50.0, 85.0), (50.0, 93.0), (31.0, 98.0),
             (23.0, 140.0), (28.5, 145.0), (28.5, TOP), (BACK, TOP)]
# the black middle between the side panels: each front edge from this point
# to the next (the bottom and the back are built separately)
BODY_FRONT = [(30.0, 0.0),            # toe kick
              (30.0, 8.0),            # underside of the lower front
              (33.0, 8.0),            # lower front (coin door)
              (33.0, 78.0),           # control panel underside
              (49.0, 85.0),           # control panel front edge
              (49.0, 92.6),           # control panel top (overlay on it)
              (30.5, 97.5),           # monitor bezel, leaning back a little
              (22.5, 139.5),          # underside of the speaker box
              (27.5, 145.0),          # speaker panel and marquee
              (27.5, TOP)]            # top


def clip(poly, a, b, c):
    """Keep the part of a 2D polygon where a*p0 + b*p1 <= c (Sutherland-Hodgman)."""
    out = []
    n = len(poly)
    for i in range(n):
        p, q = poly[i], poly[(i + 1) % n]
        fp, fq = a * p[0] + b * p[1] - c, a * q[0] + b * q[1] - c
        if fp <= 0:
            out.append(p)
        if (fp < 0 < fq) or (fq < 0 < fp):
            t = fp / (fp - fq)
            out.append((p[0] + (q[0] - p[0]) * t, p[1] + (q[1] - p[1]) * t))
    return out


def clip_rect(poly, x0, y0, x1, y1):
    for a, b, c in ((-1, 0, -x0), (1, 0, x1), (0, -1, -y0), (0, 1, y1)):
        poly = clip(poly, a, b, c)
    return poly


def circle(cx, cy, r, segments=12):
    return [(cx + r * math.cos(2 * math.pi * k / segments), cy + r * math.sin(2 * math.pi * k / segments))
            for k in range(segments)]


def octagon(cx, cy, r, rot=22.5):
    return [(cx + r * math.cos(math.radians(rot + 45 * k)), cy + r * math.sin(math.radians(rot + 45 * k)))
            for k in range(8)]


def hexagon(cx, cy, r):
    return [(cx + r * math.cos(math.radians(60 * k)), cy + r * math.sin(math.radians(60 * k))) for k in range(6)]


def fireball(head, tip, width):
    """A fireball's three layers (tail, core, white-hot head) as 2D
    polygons, from its head towards the tip of its tail."""
    dx, dy = tip[0] - head[0], tip[1] - head[1]
    ln = math.hypot(dx, dy)
    d = (dx / ln, dy / ln)
    p = (-d[1], d[0])

    def at(a, b):                       # a along the tail, b across it
        return (head[0] + d[0] * a + p[0] * b, head[1] + d[1] * a + p[1] * b)
    w = width / 2.0
    return [([at(-w * 0.9, 0), at(0, w), tip, at(0, -w)], FLAME),
            ([at(-w * 0.6, 0), at(0, w * 0.55), at(ln * 0.45, 0), at(0, -w * 0.55)], YELLOW),
            ([at(-w * 0.45, 0), at(0, w * 0.38), at(w * 0.45, 0), at(0, -w * 0.38)], WHITE)]


# ---------------------------------------------------------------- side panels
n = len(SIDE_PROF)
for sx in (1, -1):
    xo, xi = sx * HW, sx * IN
    # T-molding all round (the bottom is never seen)
    for i in range(n):
        (za, ya), (zb, yb) = SIDE_PROF[i], SIDE_PROF[(i + 1) % n]
        if ya == 0.0 and yb == 0.0:
            continue
        m.polygon([(xo, ya, za), (xi, ya, za), (xi, yb, zb), (xo, yb, zb)], CHROME,
                  normal=(0.0, -(zb - za), (yb - ya)))
    m.polygon([(xo, y, z) for z, y in SIDE_PROF], SPACE, normal=(sx, 0, 0))

# side art, a space scene, as (z, y) polygons in layers (each layer a little
# further out): the planet rising from the bottom with its chrome
# atmosphere, two nebulae high up, stars, and a fireball diving from the
# upper back towards the front
ART = [(clip_rect(circle(0.0, 8.0, 48.5), BACK + 0.8, 0.0, 33.2, 78.0), CHROME, 0.05),
       (clip_rect(circle(0.0, 8.0, 46.0), BACK + 0.8, 0.0, 33.2, 78.0), STEEL, 0.1),
       # a ragged nebula drifting across the upper back, and a wisp lower down
       ([(-34.0, 142.0), (-27.0, 147.0), (-22.0, 140.0), (-12.0, 146.0), (-2.0, 143.0), (6.0, 152.0),
         (16.0, 154.0), (8.0, 160.0), (-4.0, 158.0), (-14.0, 167.0), (-22.0, 160.0), (-34.0, 165.0)],
        NEBULA, 0.05),
       ([(-34.0, 100.0), (-24.0, 104.0), (-14.0, 100.0), (-6.0, 106.0), (-12.0, 112.0), (-24.0, 110.0),
         (-34.0, 114.0)], NEBULA, 0.05)]
for z, y, r in ((-26.0, 126.0, 2.2), (16.0, 166.0, 1.6), (12.0, 128.0, 1.6), (-28.0, 88.0, 1.6),
                (18.0, 68.0, 1.4), (-6.0, 172.0, 1.4), (2.0, 118.0, 1.2)):
    ART.append(([(z, y - r * 1.5), (z + r, y), (z, y + r * 1.5), (z - r, y)], WHITE, 0.05))
ART += [(pts, col, 0.1 + 0.05 * k) for k, (pts, col) in
        enumerate(fireball((20.0, 88.0), (-24.0, 128.0), 13.0))]
for pts, col, lift in ART:
    for sx in (1, -1):
        m.polygon([(sx * (HW + lift), y, z) for z, y in pts], col, normal=(sx, 0, 0))

# the inner faces of the side panels: only the strip in front of the black
# middle shows
strip = SIDE_PROF[1:-1] + BODY_FRONT[::-1]
for sx in (1, -1):
    m.polygon([(sx * IN, y, z) for z, y in strip], SPACE, normal=(-sx, 0, 0))

# ---------------------------------------------------------------- black middle
prof = BODY_FRONT + [(BACK, TOP)]
for i in range(len(prof) - 1):
    (za, ya), (zb, yb) = prof[i], prof[i + 1]
    m.polygon([(IN, ya, za), (-IN, ya, za), (-IN, yb, zb), (IN, yb, zb)], BODY,
              normal=(0.0, -(zb - za), (yb - ya)))

# the back with the board-compartment opening
OX, OY0, OY1 = 16.0, 44.0, 56.0          # opening x -16..16, y 44..56
for x0, y0, x1, y1 in ((-IN, 0.0, IN, OY0), (-IN, OY1, IN, TOP), (-IN, OY0, -OX, OY1), (OX, OY0, IN, OY1)):
    m.polygon([(x0, y0, BACK), (x1, y0, BACK), (x1, y1, BACK), (x0, y1, BACK)], BODY, normal=(0, 0, -1))

# control panel front edge: a strip of chrome T-molding along the top
m.decal_xy([(-IN, 90.4), (IN, 90.4), (IN, 92.4), (-IN, 92.4)], 49.0, CHROME, lift=0.05)

# ---------------------------------------------------------------- coin door
# metal coin door standing 1.2 cm proud of the lower front
CD = (-12.0, 26.0, 12.0, 56.0)
m.box(CD[0], CD[1], 33.0, CD[2], CD[3], 34.2, BODY, faces={'back': None, 'bottom': None, 'front': METAL})
ZD = 34.2


def dec(x0, y0, x1, y1, col, z=ZD, lift=0.05):
    m.decal_xy([(x0, y0), (x1, y0), (x1, y1), (x0, y1)], z, col, lift=lift)


for cx in (-5.5, 5.5):
    dec(cx - 2.8, 43.5, cx + 2.8, 53.0, BODY)        # coin entry plate
    dec(cx - 0.6, 45.0, cx + 0.6, 51.5, RED, lift=0.1)   # lit coin slot
    dec(cx - 2.3, 34.5, cx + 2.3, 38.0, INNER)       # coin return
dec(-0.9, 29.0, 0.9, 31.2, WHITE)                    # lock

# ---------------------------------------------------------------- speaker panel and marquee
MZ = 27.5
for cx in (-20.0, 20.0):
    m.decal_xy(octagon(cx, 149.0, 3.8), MZ, CHROME, lift=0.05)   # grille ring
    m.decal_xy(octagon(cx, 149.0, 3.0), MZ, INNER, lift=0.1)     # grille
MX0, MY0, MX1, MY1 = -32.5, 154.5, 32.5, 176.5
m.decal_xy([(MX0, MY0), (MX1, MY0), (MX1, MY1), (MX0, MY1)], MZ, SPACE, lift=0.05)
# the top of the planet with its atmosphere, rising from the bottom edge
m.decal_xy(clip_rect(circle(0.0, 119.0, 40.5, 16), MX0, MY0, MX1, MY1), MZ, CHROME, lift=0.1)
m.decal_xy(clip_rect(circle(0.0, 119.0, 39.0, 16), MX0, MY0, MX1, MY1), MZ, STEEL, lift=0.15)
# four chrome strokes leaning right, like the slanted letters of a logo:
# a chrome top half over a steel-blue lower half
SY0, SY1, SYM, LEAN = 162.5, 174.5, 168.0, 5.0
for k in range(4):
    x0 = -29.5 + 14.0 * k
    w = 12.0
    sl = lambda y: LEAN * (y - SY0) / (SY1 - SY0)      # noqa: E731
    m.decal_xy([(x0 + sl(SY0), SY0), (x0 + w + sl(SY0), SY0), (x0 + w + sl(SYM), SYM), (x0 + sl(SYM), SYM)],
               MZ, STEEL, lift=0.1)
    m.decal_xy([(x0 + sl(SYM), SYM), (x0 + w + sl(SYM), SYM), (x0 + w + sl(SY1), SY1), (x0 + sl(SY1), SY1)],
               MZ, CHROME, lift=0.1)
# a white strip where the tagline would be, and a fireball crossing it
m.decal_xy([(-27.5, 159.6), (30.0, 159.6), (30.0, 160.6), (-27.5, 160.6)], MZ, WHITE, lift=0.2)
for k, (pts, col) in enumerate(fireball((-3.0, 160.1), (-24.0, 157.0), 3.2)):
    m.decal_xy(pts, MZ, col, lift=0.25 + 0.05 * k)

# ---------------------------------------------------------------- monitor
# the bezel runs from (z 30.5, y 97.5) up to (z 22.5, y 139.5)
BZ0, BY0, BZ1, BY1 = 30.5, 97.5, 22.5, 139.5
BL = math.hypot(BZ1 - BZ0, BY1 - BY0)
BN = (0.0, (BZ0 - BZ1) / BL, (BY1 - BY0) / BL)     # outward normal


def brect(x0, s0, x1, s1, col, lift):
    """A rectangle on the bezel; s is cm up along the bezel from its bottom."""
    pts = [(x0, s0), (x1, s0), (x1, s1), (x0, s1)]
    m.polygon([(x, BY0 + (BY1 - BY0) * s / BL + BN[1] * lift, BZ0 + (BZ1 - BZ0) * s / BL + BN[2] * lift)
               for x, s in pts], col, normal=BN)


S0, S1, SX = 3.2, 39.2, 24.0                        # the picture: 48 x 36 cm (4:3)
brect(-SX - 1.2, S0 - 1.2, SX + 1.2, S1 + 1.2, STEEL, 0.04)   # the monitor's frame
brect(-SX, S0, SX, S1, SPACE, 0.08)
# the game-select menu: a title bar and a grid of six games, one picked
brect(-21.0, S1 - 4.2, 21.0, S1 - 2.4, NEBULA, 0.12)
TILES = [RED, YELLOW, GREEN, STEEL, NEBULA, FLAME]
for k, col in enumerate(TILES):
    cx = -14.0 + 14.0 * (k % 3)
    s0 = S0 + 17.0 - 13.0 * (k // 3)
    if k == 1:
        brect(cx - 6.2, s0 - 1.0, cx + 6.2, s0 + 11.0, WHITE, 0.12)
    brect(cx - 5.2, s0, cx + 5.2, s0 + 10.0, col, 0.16)

# ---------------------------------------------------------------- control panel
# its top runs from (z 49, y 92.6) back up to (z 30.5, y 97.5)
CPA = math.degrees(math.atan2(97.5 - 92.6, 49.0 - 30.5))
CPZ, CPY = (49.0 + 30.5) / 2, (92.6 + 97.5) / 2      # middle of the top
place = lambda p: Model.move(0.0, CPY, CPZ)(Model.rot_x(CPA)(p))  # noqa: E731
HALF = math.hypot(18.5, 4.9) / 2                   # half depth of the top along the slope


def ball(cx, cy, cz, r, color, lon=6, lat=3):
    out = []
    rings = []
    for j in range(1, lat):
        a = math.pi * j / lat
        rings.append([(cx + r * math.sin(a) * math.cos(2 * math.pi * (i + 0.5 * j) / lon),
                       cy + r * math.cos(a),
                       cz + r * math.sin(a) * math.sin(2 * math.pi * (i + 0.5 * j) / lon)) for i in range(lon)])
    top, bot = (cx, cy + r, cz), (cx, cy - r, cz)

    def face(a, b, c):
        nrm = ((b[1] - a[1]) * (c[2] - a[2]) - (b[2] - a[2]) * (c[1] - a[1]),
               (b[2] - a[2]) * (c[0] - a[0]) - (b[0] - a[0]) * (c[2] - a[2]),
               (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]))
        g = [(a[k] + b[k] + c[k]) / 3 - (cx, cy, cz)[k] for k in range(3)]
        if nrm[0] * g[0] + nrm[1] * g[1] + nrm[2] * g[2] < 0:
            b, c = c, b
        return m.tri(a, b, c, color)
    for i in range(lon):
        k = (i + 1) % lon
        out += face(top, rings[0][i], rings[0][k])
        out += face(bot, rings[-1][k], rings[-1][i])
        for j in range(len(rings) - 1):
            out += face(rings[j][i], rings[j + 1][i], rings[j + 1][k])
            out += face(rings[j][i], rings[j + 1][k], rings[j][k])
    return out


cp = []
# local x across, local z towards the player (+z is the front edge)
cp += m.decal_xz([(-IN + 0.6, -HALF + 0.8), (IN - 0.6, -HALF + 0.8), (IN - 0.6, HALF - 0.8),
                  (-IN + 0.6, HALF - 0.8)], 0.0, SPACE, lift=0.05)
BUTTONS = [RED, YELLOW, GREEN, STEEL, NEBULA, WHITE]   # top row, then bottom row
for stick_x, ball_col in ((-24.5, RED), (10.5, STEEL)):
    # joystick: dust washer, shaft, ball top
    cp += m.decal_xz(hexagon(stick_x, 1.0, 2.2), 0.0, BODY, lift=0.1)
    cp += m.cylinder(stick_x, 1.0, 0.5, 0.1, 5.4, BODY, segments=4, top=False, bottom=False)
    cp += ball(stick_x, 6.7, 1.0, 2.0, ball_col)
    # six buttons, two rows of three, the top row arched
    for k, col in enumerate(BUTTONS):
        bx = stick_x + 6.5 + 4.0 * (k % 3)
        bz = (-2.4 if k < 3 else 1.8) + (0.0, -0.7, -0.3)[k % 3]
        cp += m.decal_xz(hexagon(bx, bz, 1.5), 0.0, col, lift=0.1)
# trackball in its ring, start buttons behind
cp += m.decal_xz(octagon(0.0, 0.5, 3.4), 0.0, METAL, lift=0.1)
cp += ball(0.0, 0.6, 0.5, 2.6, NEBULA)
for bx in (-6.0, 6.0):
    cp += m.decal_xz(hexagon(bx, -6.0, 1.1), 0.0, WHITE, lift=0.1)
m.transform(cp, place)

# ---------------------------------------------------------------- back
# upper rear door with two round fan vents and a lock
m.polygon([(23.0, 92.0, BACK - 0.05), (-23.0, 92.0, BACK - 0.05), (-23.0, 160.0, BACK - 0.05),
           (23.0, 160.0, BACK - 0.05)], SPACE, normal=(0, 0, -1))
for cy in (143.0, 112.0):
    m.polygon([(x, y, BACK - 0.1) for x, y in octagon(0.0, cy, 6.5)][::-1], INNER, normal=(0, 0, -1))
m.polygon([(-19.0, 125.0, BACK - 0.1), (-21.0, 125.0, BACK - 0.1), (-21.0, 129.0, BACK - 0.1),
           (-19.0, 129.0, BACK - 0.1)], METAL, normal=(0, 0, -1))

# ---------------------------------------------------------------- board compartment
# a dark box behind the opening; its floor is the plywood shelf
CZ = -7.0                                # front wall of the compartment
m.polygon([(-OX, OY1, BACK), (OX, OY1, BACK), (OX, OY1, CZ), (-OX, OY1, CZ)], INNER, normal=(0, -1, 0))
m.polygon([(-OX, OY0, BACK), (-OX, OY1, BACK), (-OX, OY1, CZ), (-OX, OY0, CZ)], INNER, normal=(1, 0, 0))
m.polygon([(OX, OY0, BACK), (OX, OY1, BACK), (OX, OY1, CZ), (OX, OY0, CZ)], INNER, normal=(-1, 0, 0))
m.polygon([(-OX, OY0, CZ), (OX, OY0, CZ), (OX, OY1, CZ), (-OX, OY1, CZ)], INNER, normal=(0, 0, -1))
m.polygon([(-OX, OY0, BACK), (OX, OY0, BACK), (OX, OY0, CZ), (-OX, OY0, CZ)], WOOD, normal=(0, 1, 0))
# guide rails along both walls (the board's edges run between them)
RX = 15.15
for sx in (1, -1):
    x0, x1 = sorted((sx * RX, sx * OX))
    m.box(x0, OY0, BACK, x1, OY0 + 1.6, CZ, METAL,
          faces={'bottom': None, 'front': None, ('right' if sx > 0 else 'left'): None})
# the harness's edge connector: two jaws the board's gold tab slides between
m.box(-6.5, OY0, CZ - 0.9, 6.5, 44.78, CZ, WHITE, faces={'bottom': None, 'front': None})
m.box(-6.5, 45.12, CZ - 0.9, 6.5, 46.0, CZ, WHITE, faces={'front': None})
# wires of the harness going up the front wall
for x in (-5.0, -1.5, 2.0, 5.0):
    m.polygon([(x - 0.5, 46.0, CZ - 0.05), (x + 0.5, 46.0, CZ - 0.05), (x + 0.5, OY1, CZ - 0.05),
               (x - 0.5, OY1, CZ - 0.05)], RED if x < 0 else YELLOW, normal=(0, 0, -1))

# ---------------------------------------------------------------- board hatch (moving part)
# a metal panel screwed over the opening, hinged along its bottom edge;
# it folds down and back to open (see systems/arcade.json)
HX, HY0, HY1, HT = 17.5, 43.0, 57.0, 0.8
with m.part('hatch'):
    m.box(-HX, HY0, BACK - HT, HX, HY1, BACK, METAL)
    zb = BACK - HT
    for y in (52.5, 50.5, 48.5):            # vent slits
        m.polygon([(12.0, y, zb - 0.05), (-12.0, y, zb - 0.05), (-12.0, y + 0.8, zb - 0.05),
                   (12.0, y + 0.8, zb - 0.05)], INNER, normal=(0, 0, -1))
    m.polygon([(1.2, 54.4, zb - 0.05), (-1.2, 54.4, zb - 0.05), (-1.2, 56.0, zb - 0.05),
               (1.2, 56.0, zb - 0.05)], WHITE, normal=(0, 0, -1))    # latch

print(m.stats())
m.save()

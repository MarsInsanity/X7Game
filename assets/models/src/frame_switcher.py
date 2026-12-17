# SPDX-License-Identifier: GPL-3.0-or-later
"""
The Game Switcher's picture frame: a classic wall frame in dark walnut,
the picture of where the game was left set back behind it.

The moulding is one profile swept round the opening, with mitred corners:
from the picture outwards, a light inner lip (the fillet), a dark step, a
broad face sloping up and out, a raised outer bead, and the outer side. Its
back is the frame's raw wood round a kraft-paper backing board.

Built for a 4:3 opening of 12 x 9 cm (the picture fills it), centred on the
origin: unlike the consoles, which stand on y = 0, the frame hangs, so the
opening's centre is the origin. The picture plane is z = 0 and the front of
the moulding z = 1.65; the back is z = -0.2.

It stretches to any picture from 1:2 to 2:1 (switcher/frame.json): every
vertex lies in one corner of the frame (no vertex has x = 0 or y = 0), so
a wider or taller opening is the four corners moved apart, each as a whole,
by the change of the opening's half-width and half-height. The corners keep
their mitred shape and the four rails lengthen or shorten.
"""
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(__file__), '..', '..', '..', 'tools', 'models'))
from x7model import Model, save_json  # noqa: E402

HW, HH = 6.0, 4.5          # the opening's half-width and half-height (4:3)
BACK_Z = -0.2              # the back of the frame
BOARD_T = 0.3              # the backing board reaches this far under the moulding

WALNUT = (96, 60, 38)      # the broad sloping face
WALNUT_MID = (116, 74, 46)  # the small flats beside it
HIGHLIGHT = (140, 92, 56)  # the top of the outer bead, where the light catches
DARK = (62, 38, 24)        # the steps that face the picture or the bead's inner rise
SIDE = (80, 50, 32)        # the outer side
LIP = (200, 168, 112)      # the light inner lip (fillet) next to the picture
BACK_WOOD = (120, 92, 64)  # the back of the moulding, unstained
BOARD = (168, 140, 100)    # the kraft-paper backing board
PICTURE = (48, 52, 64)     # drawn when there is no picture

# The profile, (t, z): t is the distance outwards from the opening's edge,
# z the depth (the picture plane is 0, the front is +). Each segment between
# two points is one facet, in the colour of its end point.
PROFILE = [
    (0.00, 0.00, None),
    (0.00, 0.30, LIP),         # the lip's wall, up from the picture
    (0.15, 0.38, LIP),         # its rounded-off top edge
    (0.25, 0.38, LIP),         # its top
    (0.25, 0.70, DARK),        # the step up to the moulding
    (0.55, 0.80, WALNUT_MID),  # a narrow flat
    (1.30, 1.25, WALNUT),      # the broad face, sloping up and out
    (1.45, 1.55, DARK),        # the bead's inner rise
    (1.70, 1.65, HIGHLIGHT),   # the bead's top
    (1.95, 1.55, WALNUT_MID),  # its outer fall
    (2.10, 1.30, WALNUT),      # the outer chamfer
    (2.10, BACK_Z, SIDE),      # the outer side
]
OUTER = PROFILE[-1][0]
FRONT_Z = max(z for _, z, _ in PROFILE)
CORNERS = [(1, 1), (-1, 1), (-1, -1), (1, -1)]   # counter-clockwise seen from the front


def corner(sx, sy, t, z):
    return (sx * (HW + t), sy * (HH + t), z)


def facet(m, pts, color, normal):
    """A flat quad, wound to face `normal`."""
    a, b, c = pts[0], pts[1], pts[2]
    n = ((b[1] - a[1]) * (c[2] - a[2]) - (b[2] - a[2]) * (c[1] - a[1]),
         (b[2] - a[2]) * (c[0] - a[0]) - (b[0] - a[0]) * (c[2] - a[2]),
         (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]))
    if n[0] * normal[0] + n[1] * normal[1] + n[2] * normal[2] < 0:
        pts = pts[::-1]
    return m.quad(*pts, color)


m = Model('frame', 'switcher')
# the moulding: each profile segment once round the frame, one mitred
# trapezoid per rail. The rail between two neighbouring corners faces out
# along their shared axis; the profile's own normal (-dz, dt) says how far
# out and how far forward.
for (t0, z0, _), (t1, z1, col) in zip(PROFILE, PROFILE[1:]):
    nt, nz = -(z1 - z0), t1 - t0
    for k in range(4):
        (ax, ay), (bx, by) = CORNERS[k], CORNERS[(k + 1) % 4]
        out = ((ax + bx) / 2, (ay + by) / 2)      # (0, 1), (-1, 0), ...
        normal = (out[0] * nt, out[1] * nt, nz)
        facet(m, [corner(ax, ay, t0, z0), corner(bx, by, t0, z0),
                  corner(bx, by, t1, z1), corner(ax, ay, t1, z1)], col, normal)
# the back: the moulding's raw wood round the backing board
for k in range(4):
    (ax, ay), (bx, by) = CORNERS[k], CORNERS[(k + 1) % 4]
    facet(m, [corner(ax, ay, OUTER, BACK_Z), corner(bx, by, OUTER, BACK_Z),
              corner(bx, by, BOARD_T, BACK_Z), corner(ax, ay, BOARD_T, BACK_Z)],
          BACK_WOOD, (0, 0, -1))
facet(m, [corner(sx, sy, BOARD_T, BACK_Z) for sx, sy in CORNERS], BOARD, (0, 0, -1))
# the picture, filling the opening at z = 0
m.image_rect((-HW, -HH, 0.0), (2 * HW, 0, 0), (0, 2 * HH, 0), fallback=PICTURE)

path = m.save()
st = m.stats()
print(path, st)
assert st['triangles'] <= 300 and st['colors'] <= 14, st

cfg = {
    'type': 'stretch',
    'model': 'frame.obj',
    'view': [0, 0],
    'opening': {
        'width': 2 * HW,
        'height': 2 * HH,
        # bottom left, bottom right, top right, top left: where the picture goes
        'corners': [[-HW, -HH], [HW, -HH], [HW, HH], [-HW, HH]],
    },
    'picture_z': 0.0,
    'front_z': FRONT_Z,
    'back_z': BACK_Z,
    # the picture's width:height that the frame takes; outside it the
    # picture is cropped to the nearer end, centred
    'aspect': [0.5, 2.0],
    # How a picture of aspect a (width / height) stretches the frame:
    # its opening is a fitted inside width x height (the larger side
    # reaches it, as the switcher's pictures are fitted inside 320 x 240),
    # W x H. Then dx = W / 2 - width / 2 and dy = H / 2 - height / 2, and
    # every vertex (x, y, z) moves to (x + sign(x) * dx, y + sign(y) * dy, z).
    'stretch': 'corners',
}
save_json(os.path.join(os.path.dirname(path), 'frame.json'), cfg)

# SPDX-License-Identifier: GPL-3.0-or-later
"""Commodore 64 (1982) and VIC-20 (1980), low-poly: the same "breadbin"
case, so this writes consoles/c64 and consoles/vic20 and their systems/.

Real size 40.4 x 20.4 x 7 cm. The side profile is traced from a straight
photo of a VIC-20's right end (Commons "Commovc20side5580-01
(retuschiert).jpg"), the top from "Commodore-64-Computer-FL.jpg" and
"Commodore-VIC-20-FL.jpg", the back from "Commodore-64-Computer-BL.jpg".
What makes it the breadbin:
  * the thick rounded nose, the top rising to the back in one slope, a
    ribbed band along the back edge with the badge and the red power light
  * four rows of tall dark brown keys and a long space bar, and the four
    wide function keys on their own at the right: grey on the C64, orange
    on the VIC-20
  * colours: the C64 beige with its rainbow badge, the VIC-20 off-white
    with a black and gold one (plain here: no text, no logos)
  * the black panel in the right end: joystick ports (two on the C64, one
    on the VIC-20), the power switch, the power socket

The cartridge slot is in the BACK, at the right: the cartridge lies flat,
label up, and goes in towards the front, so the label reads upright from
the keyboard. The C64's takes a 6.9 cm wide cartridge, the VIC-20's a
13.2 cm one. Then the power switch goes to on.
"""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model  # noqa: E402
from x7shapes import back, body, front, level, rect, right, save_system, slope  # noqa: E402

HOLE = (14, 14, 16)
PANEL = (34, 34, 38)          # the black panel in the end
SOCKET = (120, 122, 128)      # plugs and pins in it
RED = (206, 34, 38)           # power light
RAINBOW = [RED, (240, 146, 40), (244, 214, 60), (84, 172, 80), (62, 120, 190)]

X = 20.2                      # half width
#        z      y             the side profile, from the front's bottom edge over the top
PROF = [(8.85, 0), (9.83, 0.8), (10.2, 1.9), (10.2, 3.3), (9.7, 4.5), (8.4, 5.0), (-5.75, 6.55), (-8.7, 6.55),
        (-9.5, 6.05), (-10.1, 2.5), (-10.1, 0)]
U = 1.9                       # one key
KX = -18.5                    # left edge of the keys
ROWS = [(9.36, [1] * 16), (7.5, [1.5] + [1] * 13 + [1.5]), (5.63, [1, 1] + [1] * 12 + [2]),
        (3.82, [1, 1.5] + [1] * 10 + [1.5, 1, 1])]
KH, KD = 1.2, 0.87            # key height, half depth


def build(name, case, line, key, fkey, gap, badge, slot, cart, ports):
    m = Model(name, 'console')
    body(m, PROF, -X, X, case, faces={5: None, 9: None, 10: None})
    top = slope(m, 5.0, 8.4, 6.55, -5.75)
    top.rect(-X, 0, X, top.len, case, 0)
    # the seam between the halves of the case
    front(m, 10.2).rect(-X, 2.42, X, 2.54, line)
    for sx in (-1, 1):
        m.polygon([(sx * (X + 0.02), y, z) for z, y in ((10.2, 2.42), (10.2, 2.54), (-10.1, 2.54), (-10.1, 2.42))],
                  line, normal=(sx, 0, 0))
    # the keys: on a dark ground, rows from the back to the front, the space bar
    kr = KX + 16 * U
    sp0, sp1 = KX + 2.8 * U, KX + 11.8 * U
    top.poly([(sp0 - 0.1, 1.05), (sp1 + 0.1, 1.05), (sp1 + 0.1, 2.85), (kr + 0.1, 2.85), (kr + 0.1, 10.4),
              (KX - 0.1, 10.4), (KX - 0.1, 2.85), (sp0 - 0.1, 2.85)], gap, 0.02)
    for b, ws in ROWS:
        top.keys(KX, b - KD, b + KD, [w * U for w in ws], key, gap, h=KH, inset=0.2, space=0.24, skip=())
    top.block(sp0, 2.06 - KD, sp1, 2.06 + KD, KH - 0.1, key, inset=0.2)
    top.rect(13.6, 2.85, 16.65, 10.4, gap)
    for b, _ in ROWS:
        top.block(13.7, b - KD, 16.55, b + KD, KH, fkey, inset=0.2)
    # the ribbed band, the badge, the power light
    band = level(m, 6.55)
    for z in (-6.1, -6.62, -7.14, -7.66, -8.18):
        band.rect(-X, -z - 0.07, X, -z + 0.07, line)
    band.rect(*badge[0], badge[1], 0.04)
    if name == 'c64':
        for i, c in enumerate(RAINBOW):
            band.rect(-12.8, 7.4 - i * 0.16 - 0.16, -9.9, 7.4 - i * 0.16, c, 0.06)
    else:
        band.rect(-12.2, 6.6, -9.2, 7.6, (206, 170, 92), 0.06)
    band.rect(13.9, 6.75, 15.6, 7.45, line, 0.04)
    band.stud(15.0, 7.1, 0.3, 0.25, RED, base=0.04, seg=6)
    # the panel in the right end
    e = right(m, X)
    e.rect(-1.75, 0.7, 8.7, 3.1, PANEL)
    for a in ports:
        e.poly([(a - 0.85, 1.9), (a - 0.7, 1.1), (a + 0.7, 1.1), (a + 0.85, 1.9)], SOCKET, 0.04)
    e.disc(7.25, 1.75, 0.75, SOCKET, 0.04)
    e.disc(7.25, 1.75, 0.55, HOLE, 0.05)
    e.rect(3.3, 0.9, 4.7, 2.35, HOLE, 0.04)
    with m.part('switch'):
        e.block(3.4, 0.95, 4.6, 1.65, 0.3, SOCKET, base=0.05)

    # the back below the seam, with the cartridge slot open in it
    sx0, sx1 = slot
    B = back(m, -10.1)
    B.sheet(rect(-X, 0, X, 2.5), [], case) if sx0 is None else None
    for a0, b0, a1, b1 in ((-X, 0, -sx1, 2.5), (-sx0, 0, X, 2.5), (-sx1, 2.35, -sx0, 2.5), (-sx1, 0, -sx0, 0.2)):
        B.rect(a0, b0, a1, b1, case, 0)
    B.well(-sx1, 0.2, -sx0, 2.35, 4.6, HOLE)
    # the other sockets: channel switch, aerial, two DIN sockets, cassette, user port
    x = sx0
    B.rect(-x + 1.6, 0.9, -x + 2.3, 1.7, HOLE)
    B.disc(-x + 3.7, 1.2, 0.5, SOCKET, 0.02, seg=6)
    for d in (5.9, 7.9):
        if x - d > -8.2:
            B.disc(-x + d, 1.3, 0.75, HOLE)
    for a0, a1 in ((8.8 - (9.6 - x if x < 9 else 0), 12.9 - (9.6 - x if x < 9 else 0)), (13.4, 19.2)):
        if a1 > -x + 9:
            B.rect(a0 if a0 > -x + 9.2 else -x + 9.2, 0.25, a1, 1.6, HOLE)

    print(m.stats())
    print(m.save())
    # the cartridge: its contact end `depth` cm in, lying in the slot, label up
    w, t, depth, view = cart
    cx, cz = (sx0 + sx1) / 2, -10.1 + depth
    cy = 0.2 + 0.08 + t / 2
    print(save_system(name, view, [((cx, cy, cz - 13.5), (-90, 0, 0)), ((cx, cy, cz), (-90, 0, 0))],
                      parts={'switch': {'slide': [0, 0.6, 0]}},
                      steps=[{'time': 0.9, 'media': [0, 1]}, {'time': 0.25, 'open': ['switch']}]))


if __name__ == '__main__':
    build('c64', case=(206, 198, 173), line=(165, 154, 132), key=(74, 60, 49), fkey=(140, 134, 123), gap=(33, 28, 24),
          badge=((-18.4, 6.6, -7.7, 7.6), (181, 178, 165)), slot=(9.6, 17.0), cart=(6.9, 1.9, 3.4, [60, 34]),
          ports=(-0.4, 1.9))
    build('vic20', case=(239, 235, 222), line=(198, 194, 181), key=(74, 52, 49), fkey=(231, 166, 99), gap=(33, 24, 24),
          badge=((-18.4, 6.6, -12.2, 7.6), (34, 34, 38)), slot=(4.7, 18.1), cart=(13.2, 1.9, 1.5, [60, 34]),
          ports=(0.8,))

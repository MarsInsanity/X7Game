# SPDX-License-Identifier: GPL-3.0-or-later
"""5.25" floppy disk, 13.3 x 13.3 x 0.16 cm, standing upright with the
label at the top, to +Z.

From Commons "5.25-floppy-front.jpg" and "Tetris (PC-88VA) - Floppy disk
and sleeve label.jpg". Signature features: the thin black jacket, the round
hole in the middle with the lighter hub ring, the long oval at the bottom
where the drive reads the disk, the write notch in the right edge, the small
index hole, the label along the top edge and the maker's sticker beside it.

It goes into a drive label up, the oval first. The label's top is at the
end that stays outside, so it is upside down to whoever puts it in: that is
how these disks are. The same disk goes into three computers: this writes
media/dos, media/pc88 and media/x1.
"""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model  # noqa: E402
from x7shapes import back, front, ngon  # noqa: E402

JACKET = (49, 48, 53)
EDGE = (82, 81, 87)           # the folded edges, lighter than the faces so the thin disk reads
FOLD = (66, 65, 70)           # the welded flaps on the back
RING = (181, 178, 165)        # hub ring
DISK = (99, 77, 66)           # the magnetic disk in the oval
HOLE = (20, 20, 24)
STICK = (198, 200, 206)       # the maker's sticker
PAPER = (239, 235, 222)       # plain label (picture fallback)

W, T, R = 6.65, 0.08, 1.43
C = 6.65                      # the hub's height

m = Model('dos', 'media', shell=[JACKET, EDGE, FOLD])
out = [(-W, 0), (W, 0), (W, 9.5), (W - 0.55, 9.5), (W - 0.55, 10.2), (W, 10.2), (W, 2 * W), (-W, 2 * W)]
hub = ngon(0, C, R, 12)
for p, s in ((front(m, T), 1), (back(m, -T), -1)):
    o = [(s * x, y) for x, y in out]
    p.sheet(o if s > 0 else o[::-1], [hub], JACKET)
    p.sheet(ngon(0, C, 1.9, 12), [hub], RING, 0.02)
    p.poly([(-0.65, 0.95), (-0.35, 0.5), (0.35, 0.5), (0.65, 0.95), (0.65, 3.6), (0.35, 4.05), (-0.35, 4.05), (-0.65, 3.6)], DISK, 0.02)
    p.disc(s * 2.45, C - 0.6, 0.3, HOLE, seg=6)
f = front(m, T)
f.walls(hub, -2 * T, 0, EDGE, inward=True)
n = len(out)
for i in range(n):
    (x0, y0), (x1, y1) = out[i], out[(i + 1) % n]
    m.polygon([(x0, y0, -T), (x1, y1, -T), (x1, y1, T), (x0, y0, T)], EDGE, normal=(y1 - y0, x0 - x1, 0))
m.image_xy(-6.25, 8.85, 1.75, 12.95, T, fallback=PAPER)
f.rect(2.2, 10.75, 5.75, 12.95, STICK)
f.rect(2.2, 10.75, 5.75, 11.15, (49, 97, 181), 0.03)
b = back(m, -T)                                          # the flaps folded over on the back
b.poly([(-W, 0), (-W + 1.1, 0.8), (-W + 1.1, 12.5), (-W, 13.3)][::-1], FOLD, 0.02)
b.poly([(W, 0), (W - 1.1, 0.8), (W - 1.1, 9.0), (W, 9.4)], FOLD, 0.02)
b.poly([(-W + 0.3, 0), (W - 0.3, 0), (W - 1.3, 0.35), (-W + 1.3, 0.35)], FOLD, 0.03)

if __name__ == '__main__':
    print(m.stats())
    print(m.save())
    for m.name in ('pc88', 'x1'):  # the same disk for the PC-8801 and the X1
        print(m.save())

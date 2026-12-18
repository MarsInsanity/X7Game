# SPDX-License-Identifier: GPL-3.0-or-later
"""PICO-8 cartridge, standing upright, its face (the picture) to +Z.

PICO-8 is a fantasy console: there is no real cartridge. A PICO-8 game is
itself a picture of one: every .p8.png is 160 x 205 pixels, a grey
cartridge with a black outline, the game's 128 x 128 label, and the title
panel under it, with the program hidden in the pixels' low bits. So this
cartridge is that picture made solid: its outline is the .p8.png's, pixel
for pixel (read from the alpha of BBS carts, the same in every one), and
the whole picture is its face. The frontend draws the game file itself
there, uncropped (`image_aspect` is 160/205). A .p8 text cart, which has no
picture, shows the fallback: the picture's grey.

The outline, in the picture's pixels (y down): three corners cut by 3 px
(top-left, top-right, bottom-left), and the bottom-right corner cut by
11 px, from (160, 194) to (149, 205), like a cartridge's keying corner.

Size: 0.04 cm per pixel, 6.4 x 8.2 cm (a little bigger than a Game Boy
cartridge), 0.8 cm thick.

Insertion (pico8): the cartridge goes DOWN into the slot on top of the
console, face to the front. Its lower 2.0 cm go in: the title panel (from
1.88 cm down) hides in the slot and the whole label stays in view.

Envelope: x -3.2..3.2, y 0..8.2, z -0.4..0.4.
"""
import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model

GREY = (100, 100, 100)       # the picture's cartridge grey: shell, and the fallback face
PX = 0.04                    # cm per pixel of the .p8.png
PW, PH = 160, 205            # the .p8.png's size
T = 0.4                      # half thickness

# the outline in the picture's pixels (x right, y down), clockwise from the top-left
OUTLINE_PX = [(3, 0), (157, 0), (160, 3), (160, 194), (149, 205), (3, 205), (0, 202), (0, 3)]


def to_cm(px, py):
    """A point of the picture (pixels, y down) in the model (cm, y up, bottom centre)."""
    return ((px - PW / 2) * PX, (PH - py) * PX)


outline = [to_cm(x, y) for x, y in OUTLINE_PX]
X1, Y1 = to_cm(PW, 0)        # the picture's top-right corner: (3.2, 8.2)

m = Model('pico8', 'media', shell=[GREY])

# the shell: grey sides and back; its face is the picture
m.extrude_xy(outline, -T, T, GREY, front=False)
m.image_xy(-X1, 0.0, X1, Y1, T, fallback=GREY, lift=0.0, outline=outline)

if __name__ == '__main__':
    print(m.stats())
    print(m.save())

# SPDX-License-Identifier: GPL-3.0-or-later
"""Sega Pico Storyware: a picture book bound to a cartridge, closed,
standing upright with its cover to +Z; origin at the bottom of its
cartridge tab.

From the photos: Wikimedia Commons "Kids Computer Pico-01.jpg" (a book open
in a Japanese Pico) and the Centre for Computing History's Western Pico
with "A Year at Pooh Corner" closed in its lid (computinghistory.org.uk/
det/39949). No measurement was found: the book is sized to fill the
right half of the Pico's lid above the cartridge cover (17 x 16.8 cm),
which is how it sits in both photos.

  * the yellow plastic back board, which carries the pages and the
    cartridge, and the tab at its foot that goes into the console (the
    manual: "Once the tab at the base of the book has been inserted, gently
    push the cartridge back until it clicks into place")
  * the closed pages, cover on top: the cover is the picture area
  * the spine on the left with its three yellow rings, the coloured page
    tabs along the right edge
"""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model

YEL = (248, 210, 40)        # back board, spine, rings, tab
YEL_D = (206, 162, 22)      # their edges
PAGE = (240, 232, 208)      # page edges
COVER = (110, 190, 226)     # cover (picture fallback)
TABS = [(222, 36, 36), (44, 168, 72), (52, 96, 200), (236, 100, 36)]

m = Model('pico', 'media', shell=[YEL, YEL_D])

BX = 8.5                    # back board: x +-BX
BY0, BY1 = 1.4, 18.2        # its foot and top (y); the tab is below it
BZ0, BZ1 = -0.8, -0.3       # its thickness
PX0, PX1 = -7.9, 8.3        # the pages and cover
PY0, PY1 = 1.7, 18.0
PZ1 = 0.8                   # the cover's face

# the back board
m.box(-BX, BY0, BZ0, BX, BY1, BZ1, YEL, faces={'bottom': None, 'front': YEL, 'left': YEL_D, 'right': YEL_D, 'top': YEL_D})
# the cartridge tab at its foot
m.box(-5.0, 0.0, BZ0, 5.0, BY0, BZ1, YEL_D, faces={'bottom': None, 'top': None})
# the pages, the cover on top of them
m.box(PX0, PY0, BZ1, PX1, PY1, PZ1, PAGE, faces={'bottom': None, 'back': None, 'front': None})
m.image_xy(PX0, PY0, PX1, PY1, PZ1, fallback=COVER, lift=0.0)
# the spine and its three rings
m.box(-BX, BY0, BZ1, PX0, BY1, PZ1 + 0.1, YEL, faces={'bottom': None, 'back': None, 'left': YEL_D, 'top': YEL_D})
for yc in (4.6, 10.1, 15.6):
    m.box(-BX - 0.25, yc - 0.6, BZ0 - 0.1, PX0 + 0.5, yc + 0.6, PZ1 + 0.3, YEL,
          faces={'bottom': None, 'left': YEL_D, 'right': YEL_D})
# the page tabs along the right edge
for k, col in enumerate(TABS):
    y = 14.6 - k * 3.2
    m.box(PX1, y, BZ1 + 0.1, PX1 + 0.45, y + 1.3, PZ1 - 0.1, col, faces={'bottom': None, 'left': None})

if __name__ == '__main__':
    print(m.stats())
    print(m.save())

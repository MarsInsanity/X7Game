# SPDX-License-Identifier: GPL-3.0-or-later
"""The boot screen mockups (docs/BOOT-SCREEN-HANDOFF.md).

  python3 tools/mockups/bootscreen.py [picture] [post]

Writes into tools/mockups/out/ (not in git):
  boot_picture.png   the bootloader's power-on picture (xgame-logo.bmp)
  boot_post.png      what Linux shows once it has the screen: a POST-style
                     text page on the framebuffer console (tty1)

The picture: "X7" on the left on black, and on the right a lineup of the
R36S in four of the frontend's colourways (handheld.c), each standing in a
slanted band of its own colour. The model is the project's own
(assets/models/settings/r36s.obj), rendered with the models' renderer; its
screen shows one of the Easter egg's emoticons (egg.c's faces). It is
drawn by br2-external/board/r36sx/mklogo.py, which the firmware build runs
for cubegm/xgame-logo.bmp: change the picture there.

The POST page: the console's own 8x16 font, 80 x 30 cells, an ASCII
handheld beside "X7" in ASCII letters, then lines of real system facts as
the start scripts reach them (here mock values)."""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, '..', '..'))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(REPO, 'br2-external', 'board', 'r36sx'))
import storagepage as P    # noqa: E402
import ledgerender as L    # noqa: E402

W, H = 640, 480
OUT = L.OUT


def page(bg):
    P.W, P.H = W, H
    P.scr = [[list(bg) for _ in range(W)] for _ in range(H)]


def save(name):
    path = os.path.join(OUT, name)
    L.png(path, [[tuple(int(round(v)) for v in q) for q in row] for row in P.scr], False)
    return path


# ---------------------------------------------------------------- the picture
# The firmware build draws it (br2-external/board/r36sx/mklogo.py): its
# mark, colourways, faces and layout live there, and this is that picture.
def picture():
    import mklogo
    path = os.path.join(OUT, 'boot_picture.png')
    L.png(path, mklogo.picture(), False)
    return path


# ---------------------------------------------------------------- the POST page
# The kernel's console font is font_8x16 (linux-x7.fragment: CONFIG_FONT_8x16),
# the IBM VGA 8x16 design. The mockup reads the same design from a PSF1 file
# (console-setup's Lat15-VGA16, not in git): put it at out/vga16.psf.
FONT_PSF = os.path.join(OUT, 'vga16.psf')
COLS, ROWS = 80, 30

# the Linux console's palette can be set (ESC ] P n rrggbb); these would be it
BG = (0x0B, 0x0E, 0x1E)
GREY = (0xB8, 0xBD, 0xCC)
WHITE = (0xFF, 0xFF, 0xFF)
LAV = (0xB3, 0xAC, 0xFF)
EMBLEM = [(0xD6, 0xD2, 0xFF), (0xC2, 0xBC, 0xFF), (0xAA, 0xA2, 0xFA),
          (0x93, 0x89, 0xF2), (0x7D, 0x72, 0xE8), (0x6A, 0x5E, 0xE0)]

# the R36S in ASCII (23 columns, 15 rows), laid out as settings_r36s.py
# places it: a screen almost as wide as the shell over the top half; below
# it the D-pad left, the speaker's slots (2, 3, 2) in the middle and X/Y/A/B
# right; FN, then SELECT and START, under the speaker; the two sticks under
# the D-pad and the buttons
HANDHELD = [
    r".---------------------.",
    r"|.-------------------.|",
    r"||                   ||",
    r"||        ^_^        ||",
    r"||                   ||",
    r"||                   ||",
    r"|'-------------------'|",
    r"|    _    = =    o    |",
    r"|  _| |_ = = = o   o  |",
    r"| |_   _| = =    o    |",
    r"|   |_|    o          |",
    r"|   .-.  o   o  .-.   |",
    r"|  ( @ )       ( @ )  |",
    r"|   '-'         '-'   |",
    r"'---------------------'",
]
# X, Y, A, B carry their letter colours, as on the model (row, column)
ABXY = [(7, 17, (0x46, 0x82, 0xF0)), (8, 15, (0x50, 0xC8, 0x5A)),
        (8, 19, (0xEB, 0x46, 0x46)), (9, 17, (0xF5, 0xD2, 0x3C))]
LETTERS_COL = 27        # "X7" in letters, right of the handheld

# "X7" in ASCII letters: the X's rising stroke and the 7's stem lean alike
LETTERS = [
    r" ____      ____    ______________ ",
    r" \   \    /   /   |_________    / ",
    r"  \   \  /   /             /   /  ",
    r"   \   \/   /             /   /   ",
    r"    >      <             /   /    ",
    r"   /   /\   \           /   /     ",
    r"  /   /  \   \         /   /      ",
    r" /___/    \___\       /___/       ",
]

POST_LINES = [   # (row, column, [(text, colour), ...]); mock values
    (16, 1, [('X7 Game 1.0  (C) 2026, GPL-3.0', WHITE)]),
    (18, 1, [('R36SX Handheld  HiChip E3100  Board HC16E3100V20', WHITE)]),
    (19, 1, [('CPU: ', GREY), ('MIPS 74Kc @ 900MHz', WHITE)]),
    (20, 1, [(' Speed: ', GREY), ('900MHz', WHITE)]),
    (21, 1, [('Total Memory: ', GREY), ('117MB (DDR3)', WHITE)]),
    (23, 1, [('Devices total: ', GREY), ('1 Card, 1 Gamepad, 2 Sticks, 1 Battery', WHITE)]),
    (24, 1, [('Card TF1: ', GREY), ('SD64G  59.5GB', WHITE)]),
    (25, 1, [(' BOOT:   ', GREY), ('FAT32   1.0GB', WHITE)]),
    (26, 1, [(' X7DATA: ', GREY), ('exFAT  58.5GB  1,284 games', WHITE)]),
    (27, 1, [('Battery: ', GREY), ('87% (on battery)', WHITE)]),
    (29, 1, [('Starting X7 Game...', WHITE), ('_', WHITE)]),
]


def load_psf1(path):
    """PSF1 -> {character: 16 row bytes}"""
    d = open(path, 'rb').read()
    assert d[:2] == b'\x36\x04', 'not a PSF1 font'
    mode, size = d[2], d[3]
    n = 512 if mode & 1 else 256
    glyphs = [d[4 + i * size:4 + (i + 1) * size] for i in range(n)]
    out = {}
    if mode & 2:                        # the Unicode table: codepoints per glyph
        pos, g = 4 + n * size, 0
        while g < n and pos + 1 < len(d):
            u = d[pos] | d[pos + 1] << 8
            pos += 2
            if u == 0xFFFF:
                g += 1
            elif u != 0xFFFE:
                out.setdefault(chr(u), glyphs[g])
    else:
        out = {chr(i): glyphs[i] for i in range(n)}
    return out


def post():
    if not os.path.exists(FONT_PSF):
        sys.exit('bootscreen.py: put an 8x16 VGA PSF1 font at %s' % FONT_PSF)
    font = load_psf1(FONT_PSF)
    cells = [[(' ', GREY)] * COLS for _ in range(ROWS)]

    def put_text(row, col, s, c):
        for i, ch in enumerate(s):
            if 0 <= col + i < COLS:
                cells[row][col + i] = (ch, c)
    for r, line in enumerate(HANDHELD):
        put_text(r, 1, line, EMBLEM[min(len(EMBLEM) - 1, r * len(EMBLEM) // len(HANDHELD))])
    put_text(3, 1 + HANDHELD[3].index('^_^'), '^_^', WHITE)    # the screen: the egg's smile
    for r, col, c in ABXY:
        put_text(r, 1 + col, HANDHELD[r][col], c)
    for r, line in enumerate(LETTERS):
        put_text(3 + r, LETTERS_COL, line, WHITE)
    game = 'G     A     M     E'
    put_text(12, LETTERS_COL + (len(LETTERS[0].rstrip()) - len(game)) // 2, game, LAV)
    for row, col, parts in POST_LINES:
        for s, c in parts:
            put_text(row, col, s, c)
            col += len(s)
    page(BG)
    for r in range(ROWS):
        for col in range(COLS):
            ch, c = cells[r][col]
            g = font.get(ch)
            if ch == ' ' or g is None:
                continue
            for j in range(16):
                bits = g[j]
                row = P.scr[r * 16 + j]
                for i in range(8):
                    if bits & (0x80 >> i):
                        row[col * 8 + i] = list(c)
    return save('boot_post.png')


def main(args):
    os.makedirs(OUT, exist_ok=True)
    todo = args or ['picture', 'post']
    if 'picture' in todo:
        print(picture())
    if 'post' in todo:
        print(post())


if __name__ == '__main__':
    main(sys.argv[1:])

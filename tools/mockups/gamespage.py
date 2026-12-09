# SPDX-License-Identifier: GPL-3.0-or-later
"""Storage > Games, 640x480: what A opens on the Storage page with Games
picked. The games biggest first, the picked one's disc standing on a shelf
at the right with what deleting it would free. Same chrome and drawing as
storagepage.py. Made-up titles and sizes."""
import math
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import storagepage as P  # noqa: E402
L, T, R = P.L, P.T, P.R

SCENE_X, SCENE_Y = 404, 74           # the shelf column
LIST_X0, LIST_X1, LIST_Y, ROW = 10, 390, 78, 40
GAME_YELLOW = (0xF7, 0xCB, 0x31)     # the Games colour of the storage bar

GAMES = [                            # title, system (systems.txt names), MB
    ('Starfall Tactics', 'PlayStation', 684),
    ('Crystal Hollow', 'PlayStation', 652),
    ('Neon Drift 2', 'PlayStation', 598),
    ('Moonlit Caravan', 'Sega CD / Mega CD', 541),
    ('Iron Harbor', 'PlayStation', 487),
    ('Paper Knights', 'PC Engine CD / TurboGrafx-CD', 402),
    ('Velvet Circuit', 'PlayStation', 371),
    ('Ember Road', 'PlayStation', 344),
    ('Tidebreaker', 'Neo Geo', 58),
]
SEL = 0
DETAILS = [('Game files', '684 MB'), ('Saves', '2 \xb7 256 KB'), ('Save states', '5 \xb7 18.4 MB')]


def placeholder_art(w=128, h=128):
    """an original stand-in picture: dusk sky, sun, hills"""
    img = []
    for y in range(h):
        t = y / (h - 1)
        sky = (int(70 + 170 * t), int(40 + 90 * t), int(150 - 40 * t))
        row = []
        for x in range(w):
            c = sky
            if (x - 84) ** 2 + (y - 60) ** 2 < 18 ** 2:
                c = (255, 214, 120)
            if y > 74 + 10 * math.sin(x / 14.0) + 4 * math.sin(x / 5.0):
                c = (64, 36, 96)
            if y > 88 + 7 * math.sin(x / 9.0 + 1.7):
                c = (36, 22, 60)
            if 22 <= y < 36 and 18 <= x < w - 18:      # a title band, no text
                c = (250, 244, 230) if (26 <= y < 32 and 28 <= x < w - 28) else (30, 20, 50)
            row.append(c)
        img.append(row)
    return img


def posed_disc():
    """the PlayStation disc, leaning back a little and turned to the left"""
    m = L.R.load_model(os.path.join(P.L.REPO, 'assets', 'models', 'media', 'psx.obj'))
    a, b = math.radians(9), math.radians(-24)
    vs = []
    for x, y, z in m['verts']:
        y, z = y * math.cos(a) + z * math.sin(a), z * math.cos(a) - y * math.sin(a)
        x, z = x * math.cos(b) + z * math.sin(b), -x * math.sin(b) + z * math.cos(b)
        vs.append((x, y, z))
    lo = min(v[1] for v in vs)
    m = dict(m)
    m['verts'] = [(x, y - lo, z) for x, y, z in vs]
    return m


def draw():
    """the page without its hints"""
    P.scr = [[list(P.PAGE) for _ in range(P.W)] for _ in range(P.H)]
    P.header()

    # breadcrumb: Settings > Storage > Games
    x = 10
    for i, part in enumerate(('Settings', 'Storage', 'Games')):
        last = i == 2
        P.text(x, 50, 16, P.C_BLACK if last else P.C_MGREY, part)
        x += P.text_width(16, part)
        if not last:
            P.chevron(x + 8, 55, 10, P.C_LGREY)
            x += 22
    P.text_right(630, 50, 16, P.C_MGREY, '412 games \xb7 19.2 GB')

    # the shelf column: the picked game's disc
    L.FW, L.FILL = (640 - SCENE_X) // 2, 0.62
    res = L.shoot_scene(posed_disc(), 'games_scene', L.LEDGE, total=P.H - SCENE_Y, pitch=16,
                        art=R.image_sampler(placeholder_art()))
    for j, row in enumerate(res['img']):
        for i, p in enumerate(row):
            if p[3]:
                P.cover(SCENE_X + i, SCENE_Y + j, p[:3], p[3] / 255.0)
    top = SCENE_Y + int(math.ceil(res['edge_y']))
    print('panel top', top)

    # the details on the shelf's front: what the game takes, what goes with it
    x0, x1 = SCENE_X + 16, 624
    title, system, _ = GAMES[SEL]
    P.text(x0, top + 14, 20, P.C_BLACK, title)
    P.text(x0, top + 40, 15, P.C_PANEL_2ND, system)
    for k, (label, value) in enumerate(DETAILS):
        y = top + 70 + 22 * k
        P.text(x0, y, 15, P.C_PANEL_2ND, label)
        P.text_right(x1, y, 15, P.C_BLACK, value)

    # the list, biggest first
    big = max(g[2] for g in GAMES)
    w = LIST_X1 - LIST_X0
    for i, (title, system, mb) in enumerate(GAMES):
        y = LIST_Y + i * ROW
        sel = i == SEL
        if sel:
            P.round_rect(LIST_X0, y + 2, w, ROW - 4, 10, P.C_TRIG)
        P.text(LIST_X0 + 12, y + 5, 16, P.C_ACCENT if sel else P.C_BLACK, title)
        P.text(LIST_X0 + 12, y + 23, 12, P.C_ACCENT if sel else P.C_MGREY, system)
        P.text_right(LIST_X1 - 12, y + 5, 16, P.C_ACCENT if sel else P.C_BLACK, '%d MB' % mb)
        bw = 72                                         # how big, next to the biggest
        bx = LIST_X1 - 12 - bw
        P.round_rect(bx, y + 27, bw, 5, 2, (0xFF, 0xFF, 0xFF) if sel else P.C_GREY)
        P.round_rect(bx, y + 27, max(4, int(round(bw * mb / big))), 5, 2, GAME_YELLOW)
    # where in the 412 the list is
    track_x = LIST_X1 + 5
    P.round_rect(track_x, LIST_Y + 2, 4, ROW * len(GAMES) - 4, 2, P.C_GREY)
    P.round_rect(track_x, LIST_Y + 2, 4, 18, 2, P.C_LGREY)



def save(name):
    out = [[tuple(R.rgb565(*p)) for p in row] for row in P.scr]
    os.makedirs(L.OUT, exist_ok=True)
    path = os.path.join(L.OUT, name + '.png')
    L.png(path, out, False)
    print(path)


def main():
    draw()
    P.hints([('X', 'OPTIONS'), ('B', 'BACK'), ('A', 'OPEN')])
    save('storage_games_page')


if __name__ == '__main__':
    main()

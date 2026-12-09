# SPDX-License-Identifier: GPL-3.0-or-later
"""Storage > Games with X pressed: the game's options, drawn the way
options.c draws the frontend's options panel (draw_panel_chrome at x 90,
460 wide, centred; title 20, info lines 15 every 22 px, rows 30 high every
34 px, the picked row a lavender round rect with the label in the accent
colour). On this page every row is about space, and says how much it frees."""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import gamespage as G  # noqa: E402
P = G.P

OPT_X, OPT_W = 90, 460
TITLE = 'Starfall Tactics'
INFO = ['System: PlayStation',
        'File: Starfall Tactics.chd',
        'Saves: 2 (256 KB)   Save states: 5 (18.4 MB)']
ROWS = [('Delete the game, keep its saves', 'frees 684 MB'),
        ('Delete its save states', 'frees 18.4 MB'),
        ('Delete the game, saves and states', 'frees 702.7 MB')]
SEL = 0


def chrome(x, y, w, h):
    """ui.c draw_panel_chrome(): C_TRIG round rect, white inside it"""
    P.round_rect(x, y, w, h, 10, P.C_TRIG)
    P.round_rect(x + 2, y + 2, w - 4, h - 4, 8, P.C_WHITE)


def scrim(alpha=0.6, col=None):
    """darken the page behind the panel a little so the panel stands out
    (the frontend's panels don't do this yet; the list's text around the
    panel is too busy without it)"""
    col = col or P.PAGE
    for row in P.scr:
        for p in row:
            for k in range(3):
                p[k] = p[k] * (1 - alpha) + col[k] * alpha


def main():
    G.draw()
    scrim(0.3, (40, 42, 52))
    h = 70 + 22 * len(INFO) + 34 * len(ROWS)
    T = (480 - h) // 2
    chrome(OPT_X, T, OPT_W, h)
    P.text(110, T + 16, 20, P.C_BLACK, TITLE)
    y = T + 48
    for line in INFO:
        P.text(110, y, 15, P.C_BLACK, line)
        y += 22
    ry = y + 10
    for i, (label, frees) in enumerate(ROWS):
        sel = i == SEL
        if sel:
            P.round_rect(100, ry, 440, 30, 10, P.C_TRIG)
        P.text(110, ry + 7, 16, P.C_ACCENT if sel else P.C_BLACK, label)
        P.text_right(530, ry + 8, 15, P.C_ACCENT if sel else P.C_MGREY, frees)
        ry += 34
    P.hints([('B', 'CLOSE'), ('A', 'SELECT')])
    G.save('storage_games_options')


if __name__ == '__main__':
    main()

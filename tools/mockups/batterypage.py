# SPDX-License-Identifier: GPL-3.0-or-later
"""The Battery settings page, 640x480, drawn the way the frontend would: the
header, breadcrumb and hints exactly as ui.c draws them, the list rows exactly
as wlist.c draws the settings pages (full-width C_TRIG focus, title 20 at y+10,
descriptor 15 at y+36, a 44x24 switch), all text in Roboto from font_roboto.h
(the big number too: it carries 48).

The 3D battery from settings/battery.json is rendered on its own (no shelf),
transparent with its glow, with the charge in Roboto 48 beside it. Under it a
solid lavender tab bar switches three views with the D-pad. The tab bar is a
focus stop above the list: Up from the list's first row reaches it, Left /
Right there switch the view, Down goes back into the list (where Left / Right
keep wlist's meaning: they change the picked row's value). On Graph, which has
no list, the tab bar always has the focus:
  - Graph:   the charge over the last 24 hours.
  - Apps:    what has used the most battery.
  - Options: the battery settings.
Apps and Options are wlist rows (68 px with a descriptor), clipped at
WL_BOTTOM with wlist's scrollbar, as the device would scroll them.

The icon is rendered 1:1 at 640x480. On the device r3d draws in its 320x240
frame and doubles it, halo and its dither included, so the device's icon is
coarser than these images: docs/BATTERY-PAGE-HANDOFF.md, section 4.

Labels in pills and tabs are centred on their cap height (measured from the
glyphs), so they sit in the middle of their box rather than low in it.

Mock data: 87 %, on battery, about 4 h 20 m left."""
import os
import pickle
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import storagepage as P   # noqa: E402  the chrome, primitives and colours
import ledgerender as L   # noqa: E402  the 3D renderer + matte/double helpers
R = L.R

W, H = P.W, P.H
PAD = 20                               # wlist.c's left / right margin
WL_BOTTOM = 450                        # wlist.h: the rows end here, hints below

# ---------------------------------------------------------------- the mock state
PCT = 87
CHARGING = False
TIME_LEFT = 'about 4h 20m left'
STATE = '%.2f%s' % (PCT / 100.0, ',charging' if CHARGING else '')

# ---------------------------------------------------------------- extra colours
C_GREEN = (0x1F, 0xB0, 0x63)          # battery green as ink on the page
C_GREEN_SOFT = (0xC6, 0xE9, 0xD4)     # the graph's fill under the line
C_GREEN_BAND = (0xDA, 0xEC, 0xE3)     # a charging stretch behind the graph
C_GRID = (0xD0, 0xD3, 0xDB)           # graph gridlines on the page
C_TRACK = (0xD9, 0xDB, 0xE2)          # the empty part of a bar
C_BAR = P.C_TRIG                      # the solid tab bar: the header L / R lavender

# ---------------------------------------------------------------- the tab bar's measures
TAB_INSET = 5           # the solid highlight's margin inside the bar, every side
TAB_PILL_H = 30         # the highlight: a 16 px label (12 px caps) with room
TAB_HPAD = 22           # the label's side padding inside a tab
TAB_H = TAB_PILL_H + 2 * TAB_INSET                     # 40
R_OUT = 12                                             # the bar's corners
R_PILL = R_OUT - TAB_INSET                             # concentric: 7
TAB_X = PAD                            # the bar starts at the page's margin

ICON_X, ICON_Y = 16, 80               # the battery icon, clear of the breadcrumb
HERO_GAP = 23                         # the hero -> the tab bar
LIST_GAP = 12                         # the tab bar -> the list
ROW_H = 68                            # wlist.c row_h() for a row with a descriptor
ICON_YAW, ICON_PITCH = 20, 20
ICON_W, ICON_H, ICON_GLOW = 188, 100, 150   # rendered 1:1, not doubled: finer
ICON_GAP = 18                               # than r3d's doubled 320 frame

_ICON = None


# ---------------------------------------------------------------- text, centred properly
def cap(size):
    return -P.FONTS[size].glyphs[ord('H') - 32][4]


def ink_span(size, s):
    """the ink's left and right edge, relative to the pen's start"""
    f = P.FONTS[size]
    pen, lo, hi = 0, 1 << 20, -(1 << 20)
    for ch in s:
        off, w, h, xo, yo, adv = f.glyphs[ord(ch) - 32]
        gx = (pen + 32) >> 6
        if w:
            lo, hi = min(lo, gx + xo), max(hi, gx + xo + w)
        pen += adv
    return lo, hi


def text_at(x, cy, size, c, s, align='left'):
    """text whose cap height is centred on cy; align left / center / right,
    centre by the ink, not the advance"""
    f = P.FONTS[size]
    top = int(round(cy + cap(size) / 2.0)) - f.ascent
    if align == 'center':
        lo, hi = ink_span(size, s)
        P.text(int(round(x - (lo + hi) / 2.0)), top, size, c, s)
    elif align == 'right':
        P.text_right(x, top, size, c, s)
    else:
        P.text(x, top, size, c, s)


def crop_box(img, thresh=20, m=1):
    """trim transparent rows and columns so the icon's box hugs the battery
    (its faint outer halo included down to `thresh` alpha)"""
    hh, ww = len(img), len(img[0])
    rows = [j for j in range(hh) if any(img[j][i][3] > thresh for i in range(ww))]
    cols = [i for i in range(ww) if any(img[j][i][3] > thresh for j in range(hh))]
    if not rows or not cols:
        return img
    j0, j1 = max(0, rows[0] - m), min(hh, rows[-1] + 1 + m)
    i0, i1 = max(0, cols[0] - m), min(ww, cols[-1] + 1 + m)
    return [row[i0:i1] for row in img[j0:j1]]


# ---------------------------------------------------------------- the battery icon
def battery_icon():
    """Render the 3D battery on its own and matte it to a transparent, glowing
    icon. Memoised in-process; set BATT_REUSE=1 to reuse the disk cache while
    tweaking the 2D layout."""
    global _ICON
    if _ICON is not None:
        return _ICON
    key = 'batticon_%s_%d_%d_%d_%d_%d' % (STATE.replace(',', '_'), ICON_YAW, ICON_PITCH,
                                          ICON_W, ICON_H, ICON_GLOW)
    cache = os.path.join(L.OUT, key + '.pkl')
    if os.environ.get('BATT_REUSE') and os.path.exists(cache):
        _ICON = pickle.load(open(cache, 'rb'))
        return _ICON
    sc = L.SettingsModel(os.path.join(L.SET, 'battery.json')).scene(STATE)
    cam = R.Camera(ICON_YAW, ICON_PITCH, [sc['verts']], w=ICON_W, h=ICON_H)
    black = R.render(sc, cam, sampler=R.test_card, bg=(0, 0, 0), glow=ICON_GLOW)
    white = R.render(sc, cam, sampler=R.test_card, bg=(255, 255, 255), glow=ICON_GLOW)
    _ICON = crop_box(L.matte(black, white))     # rendered at final size, no doubling
    os.makedirs(L.OUT, exist_ok=True)
    pickle.dump(_ICON, open(cache, 'wb'))
    return _ICON


# ---------------------------------------------------------------- the chrome
def header_batt(pct, charging):
    """ui.c's header, but with the real charge in the corner."""
    P.round_rect(10, 10, 30, 30, 10, P.C_TRIG)
    P.text_center(25, 13, 20, P.C_ACCENT, 'L')
    x = 50
    for tab in ('Games', 'Apps', 'Settings'):
        P.text(x, 14, 20, P.C_ACCENT if tab == 'Settings' else P.C_BLACK, tab)
        x += P.text_width(20, tab) + P.text_width(20, '  ')
    P.round_rect(262, 10, 30, 30, 10, P.C_TRIG)
    P.text_center(277, 13, 20, P.C_ACCENT, 'R')
    P.text_right(590, 16, 16, P.C_BLACK, '%d%%' % pct)
    bx, by, bw, bh = 602, 16, 28, 18          # draw_battery()
    P.fill(bx, by, bw, bh, P.C_LGREY)
    P.fill(bx + 2, by + 2, bw - 4, bh - 4, P.C_WHITE)
    P.fill(bx - 2, by + 5, 2, bh - 10, P.C_LGREY)
    inner = bw - 6
    fillw = max(1, int(round(inner * pct / 100.0)))
    P.fill(bx + 3 + inner - fillw, by + 3, fillw, bh - 6, P.C_BLACK)


def breadcrumb(status):
    P.text(PAD, 50, 16, P.C_MGREY, 'Settings')
    x = PAD + P.text_width(16, 'Settings') + 8
    P.chevron(x, 55, 10, P.C_LGREY)
    P.text(x + 14, 50, 16, P.C_BLACK, 'Battery')
    P.text_right(W - PAD, 50, 16, P.C_MGREY, status)


def tabbar(y, labels, active, focused):
    """a solid lavender bar; the current view's tab a solid pill inset
    TAB_INSET all round. With the focus on the bar the pill is C_ACCENT with
    a white label; with the focus down in the list it is white with a
    C_ACCENT label, so it still says which view this is without competing
    with the list's picked row"""
    cells = [P.text_width(16, t) + 2 * TAB_HPAD for t in labels]
    cont_x = TAB_X
    cont_w = 2 * TAB_INSET + sum(cells)
    P.round_rect(cont_x, y, cont_w, TAB_H, R_OUT, C_BAR)             # the solid bar
    cx = cont_x + TAB_INSET
    for i, t in enumerate(labels):
        cw = cells[i]
        if i == active:
            P.round_rect(cx, y + TAB_INSET, cw, TAB_PILL_H, R_PILL,
                         P.C_ACCENT if focused else P.C_WHITE)
        ink = P.C_WHITE if (i == active and focused) else P.C_ACCENT
        text_at(cx + cw / 2.0, y + TAB_H / 2.0, 16, ink, t, 'center')
        cx += cw


# ---------------------------------------------------------------- shared top half
def draw_top(active_view, tabs_focused):
    P.scr = [[list(P.PAGE) for _ in range(W)] for _ in range(H)]
    header_batt(PCT, CHARGING)
    breadcrumb('Charging' if CHARGING else 'On battery')

    icon = battery_icon()
    for j, row in enumerate(icon):
        for i, p in enumerate(row):
            if p[3]:
                P.cover(ICON_X + i, ICON_Y + j, p[:3], p[3] / 255.0)
    icon_mid = ICON_Y + len(icon) / 2.0
    hx = ICON_X + len(icon[0]) + ICON_GAP          # the % sits right of the icon

    # the big number (Roboto 48) and one status line, the pair centred on the
    # icon: caps 34 px, a 14 px gap, then the status line's 12 px caps
    num_cy = icon_mid - (34 + 14 + 12) / 2.0 + 34 / 2.0            # = mid - 13
    stat_cy = num_cy + 34 / 2.0 + 14 + 12 / 2.0                    # = mid + 24
    text_at(hx, num_cy, 48, P.C_BLACK, '%d%%' % PCT)
    P.circle(hx + 5, int(round(stat_cy)), 4, C_GREEN)
    status = ('Charging' if CHARGING else 'Discharging') + '  \xb7  ' + TIME_LEFT
    text_at(hx + 16, stat_cy, 16, P.C_MGREY, status)

    # the tab bar, 18 px under whichever ends lower (the icon or the status
    # line's descenders), with the view's context label beside it
    ty = int(max(ICON_Y + len(icon), stat_cy + 6 + P.FONTS[16].descent)) + HERO_GAP
    tabbar(ty, ('Graph', 'Apps', 'Options'), active_view, tabs_focused)
    ctx = ('Last 24 hours', 'Most battery used', '')[active_view]
    if ctx:
        text_at(W - PAD, ty + TAB_H / 2.0, 16, P.C_MGREY, ctx, 'right')
    top = ty + TAB_H + LIST_GAP
    print('  tab bar y %d, content from %d' % (ty, top))
    return top


# ---------------------------------------------------------------- the graph view
# hourly charge over the last 24 h: unplugged full, a top-up mid-afternoon, now 87
CURVE = [100, 97, 92, 86, 80, 75, 71, 66, 61, 57, 54, 62, 88, 97, 95, 90,
         86, 83, 80, 77, 75, 82, 86, 87, 87]
CHARGE_SPANS = [(10.4, 12.2), (20.6, 22.0)]      # hours-ago stretches that were charging


def interp(frac):
    t = frac * (len(CURVE) - 1)
    i = min(len(CURVE) - 2, int(t))
    return CURVE[i] + (CURVE[i + 1] - CURVE[i]) * (t - i)


def graph(top):
    """straight on the page: no card"""
    gx0, gx1 = PAD + 30, W - PAD
    gy0, gy1 = top + 12, 426
    gw = gx1 - gx0

    def X(f):
        return gx0 + f * gw

    def Y(p):
        return gy1 - p / 100.0 * (gy1 - gy0)

    for a, b in CHARGE_SPANS:                                 # charging stretches
        xa, xb = int(X(1 - a / 24.0)), int(X(1 - b / 24.0))
        if xa > xb:
            xa, xb = xb, xa
        P.fill(xa, int(gy0), xb - xa, int(gy1 - gy0), C_GREEN_BAND)

    for p in (0, 50, 100):                                    # gridlines + y labels
        y = int(round(Y(p)))
        P.fill(gx0, y, gw, 1, C_GRID)
        text_at(gx0 - 8, y + 0.5, 12, P.C_LGREY, '%d' % p, 'right')

    for px in range(int(gw)):                                 # area under the line
        y = int(round(Y(interp(px / float(gw - 1)))))
        for py in range(y, int(gy1)):
            P.cover(gx0 + px, py, C_GREEN_SOFT, 1.0)
    P.fill(gx0, int(gy1), gw, 1, C_GRID)                     # the zero line over the fill
    prev = None                                              # the line
    for px in range(int(gw)):
        y = Y(interp(px / float(gw - 1)))
        if prev is None:
            P.fill(gx0 + px, int(round(y)) - 1, 1, 3, C_GREEN)
        else:
            n = max(1, int(abs(y - prev)))
            for s in range(n + 1):
                yy = prev + (y - prev) * s / n
                P.fill(gx0 + px, int(round(yy)) - 1, 1, 3, C_GREEN)
        prev = y

    P.circle(X(1.0) - 2, Y(CURVE[-1]), 5, C_GREEN)           # the 'now' dot
    P.circle(X(1.0) - 2, Y(CURVE[-1]), 2, P.PAGE)

    ly = gy1 + 14                                            # x labels
    text_at(gx0, ly, 12, P.C_LGREY, '24h ago')
    text_at(X(0.5), ly, 12, P.C_LGREY, '12h', 'center')
    text_at(gx1, ly, 12, P.C_LGREY, 'now', 'right')


# ---------------------------------------------------------------- the list area
def clip_list(top, total):
    """wlist.c wl_draw(): the rows are clipped to [view_top, WL_BOTTOM); a page
    taller than that gets draw_scrollbar()'s thin bar at the right edge (shown
    here at scroll 0)"""
    P.fill(0, WL_BOTTOM, W, H - WL_BOTTOM, P.PAGE)
    vh = WL_BOTTOM - top
    if total <= vh:
        return
    th = max(24, vh * vh // total)
    P.round_rect(W - 5, top, 3, th, 1, P.C_LGREY)


# ---------------------------------------------------------------- the apps view
APPS = [
    ('RetroArch', 'Active 2h 40m', 44),
    ('PPSSPP', 'Active 1h 05m', 20),
    ('Standby', 'Screen off 9h 12m', 13),
    ('X7 Home', 'Active 22m', 9),
    ('Media Player', 'Active 48m', 8),
]
APP_SEL = 0


def apps(top):
    """each app is a wlist row with a descriptor (68 px, title 20 at y+10,
    descriptor 15 at y+36); the share sits right, on the title's line, and its
    bar under it, on the descriptor's"""
    big = max(a[2] for a in APPS)
    for i, (name, sub, pc) in enumerate(APPS):
        y = top + i * ROW_H
        sel = i == APP_SEL
        if sel:
            P.fill(0, y, W, ROW_H, P.C_TRIG)                  # full-width focus, like wlist
        ink = P.C_ACCENT if sel else P.C_BLACK
        subc = P.C_ACCENT if sel else P.C_MGREY
        P.text(PAD, y + 10, 20, ink, name)
        P.text(PAD, y + 36, 15, subc, sub)
        P.text_right(W - PAD, y + 10, 20, ink, '%d%%' % pc)
        bw, bh = 180, 6
        bx, by = W - PAD - bw, y + 42                         # centred on the descriptor's caps
        P.round_rect(bx, by, bw, bh, 3, P.C_WHITE if sel else C_TRACK)
        P.round_rect(bx, by, max(6, int(round(bw * pc / big))), bh, 3, C_GREEN)
    clip_list(top, len(APPS) * ROW_H)


# ---------------------------------------------------------------- the options view
OPTS = [
    ('Battery percentage', 'Show the charge in the status bar', 'switch', True),
    ('Standby mode', 'Dim and sleep when idle', 'value', 'After 5 min'),
    ('Low-battery warning', 'Warn before the battery runs out', 'value', 'At 15%'),
    ('Battery health', 'Estimated capacity vs new', 'value', 'Good'),
]
OPT_SEL = 1


def draw_switch(x, cy, on, sel):
    """wlist.c draw_switch(): a 44x24 track and a white knob"""
    track = P.C_ACCENT if on else (P.C_MGREY if sel else P.C_LGREY)
    P.round_rect(x, cy - 12, 44, 24, 12, track)
    P.circle(x + (32 if on else 12), cy, 9, P.C_WHITE)


def options(top):
    rh = ROW_H
    for i, (label, sub, kind, val) in enumerate(OPTS):
        y = top + i * rh
        sel = i == OPT_SEL
        cy = y + rh // 2
        if sel:
            P.fill(0, y, W, rh, P.C_TRIG)                     # full-width focus, like wlist
        ink = P.C_ACCENT if sel else P.C_BLACK
        subc = P.C_ACCENT if sel else P.C_MGREY
        right = W - PAD
        if kind == 'switch':
            draw_switch(right - 44, cy, val, sel)
        else:
            P.chevron(right - 7, cy - 6, 12, P.C_LGREY)
            right -= 15
            P.text_right(right, cy - 10, 16, P.C_ACCENT if sel else P.C_MGREY, val)
        P.text(PAD, y + 10, 20, ink, label)                   # wlist.c's row with a descriptor
        P.text(PAD, y + 36, 15, subc, sub)
    clip_list(top, len(OPTS) * rh)


# ---------------------------------------------------------------- hints
def dpad_ud_pill(gx):
    """storagepage's D-pad pill, but up and down: what moves these lists"""
    bw = 34
    P.round_rect(gx, 450, bw, 20, 10, P.C_GREY)
    cx = gx + bw / 2
    P.polygon([(cx - 10.5, 463), (cx - 1.5, 463), (cx - 6, 456.5)], P.C_BLACK)
    P.polygon([(cx + 1.5, 457), (cx + 10.5, 457), (cx + 6, 463.5)], P.C_BLACK)
    return bw


def hints_ud(groups):
    """P.hints() with the up / down D-pad pill"""
    keep = P.dpad_pill
    P.dpad_pill = dpad_ud_pill
    try:
        P.hints(groups)
    finally:
        P.dpad_pill = keep


# ---------------------------------------------------------------- outputs
def save(name):
    out = [[tuple(R.rgb565(*p)) for p in row] for row in P.scr]
    os.makedirs(L.OUT, exist_ok=True)
    path = os.path.join(L.OUT, name + '.png')
    L.png(path, out, False)
    print(path)


def graph_page():
    graph(draw_top(0, True))                    # no list: the bar has the focus
    P.hints([('DPAD', 'VIEW'), ('B', 'BACK')])   # left / right
    save('battery_graph_page')


def apps_page():
    apps(draw_top(1, False))                    # the focus is in the list
    hints_ud([('DPAD', 'MOVE'), ('A', 'DETAILS'), ('B', 'BACK')])
    save('battery_apps_page')


def options_page():
    options(draw_top(2, False))
    hints_ud([('DPAD', 'MOVE'), ('A', 'CHANGE'), ('B', 'BACK')])
    save('battery_options_page')


def main():
    which = sys.argv[1:] or ['graph', 'apps', 'options']
    if 'graph' in which:
        graph_page()
    if 'apps' in which:
        apps_page()
    if 'options' in which:
        options_page()


if __name__ == '__main__':
    main()

#!/usr/bin/env python3
"""rtlcheck - rtl.sh's checks: <log dir> <snapshot dir> <walk>...

Each walk ran left to right (snapshots RTLL-<walk>-<name>) and mirrored
(RTLR-<walk>-<name>: X7FE_FORCE_RTL=1, the side keys swapped). For each
pair (docs/RTL-PLAN.md 4.3):

  behaviour  the trace lines up to the snapshot (hints, pages, picks,
             states, ripples) are the same; a ripple's x is mirrored;
  geometry   every record of the left-to-right draw log (text, paragraph
             box, icon, rect, circle, shape) has a partner in the mirrored
             one: same tag, top and height, at x' = 640 - x - w (+-1); a
             directional icon (the chevron) is drawn flipped there, any
             other is not;
  pixels     the left-to-right picture flipped against the mirrored one,
             the text boxes, the unflipped icons and the page's
             stay-left-to-right regions masked: at most 0.1 % of the
             pixels differ by more than a small channel delta.

A snapshot is "expected mirrored" (EXPECT below) or "not yet". An
expected page fails on any check; a not-yet page only reports, and says
when it already passes (it can be flipped). A snapshot without its partner
fails either way.

stdlib only; Pillow makes the pixel check fast when it is there."""
import os
import re
import sys

LOG, OUT = sys.argv[1], sys.argv[2]
WALKS = sys.argv[3:]
W, H = 640, 480
PIX_DELTA = 48		# a channel further off than this differs
PIX_RATIO = 0.001	# at most this share of the compared pixels may differ
SRC = os.environ.get('SRC') or os.path.join(
    os.path.dirname(os.path.abspath(__file__)), '..', '..', 'br2-external',
    'package', 'x7-frontend', 'src')

# --------------------------------------------------------------- the pages
#
# "<walk>-<snapshot>": 'mirrored' once the page's batch has landed; every
# other snapshot is "not yet" (it reports, it does not fail). To flip a
# page: add it here (docs/RTL-PLAN.md 4.3, "Flipping a page").
EXPECT = {
    # B2 (ui.c header, nav.c tabs): the Apps tab of the test tree is its
    # "No apps yet" page (nav.c), the header and the hints
    'tabs-apps': 'mirrored',
    # B1 + B2 (the list widgets, the header, tabs and breadcrumb)
    'tabs-settings': 'mirrored',
    'settings-root': 'mirrored',
    'settings-set-about': 'mirrored',
    'settings-set-customization': 'mirrored',
    'settings-set-display': 'mirrored',
    'settings-set-security': 'mirrored',
    'settings-set-sound': 'mirrored',
    'settings-set-system': 'mirrored',
    'widgets-autodim': 'mirrored',
    'widgets-bright': 'mirrored',
    'widgets-hide': 'mirrored',
    'widgets-hide-on': 'mirrored',
    'widgets-move': 'mirrored',
    'widgets-volume': 'mirrored',
    # B3 (Home: the carousels' slots, the list views, the shelf's end;
    # home-home-opt also needs B5's options panel, which passes)
    'home-home': 'mirrored',
    'home-home-next': 'mirrored',
    'home-home-jump': 'mirrored',
    'home-home-opt': 'mirrored',
    'home-game': 'mirrored',
    'home-game-next': 'mirrored',
    'home-game-opt': 'mirrored',
    'lists-hlist': 'mirrored',
    'lists-hlist-page': 'mirrored',
    'lists-glist': 'mirrored',
    'lists-glist-down': 'mirrored',
    # B4: the usage pages (usage.c, storage.c, mempage.c, batpage.c), in
    # the Settings walk and in their own (rtlwalks.sh rtl_walks_b4)
    'settings-set-battery': 'mirrored',
    'settings-set-memory': 'mirrored',
    'settings-set-storage': 'mirrored',
    'b4-bat-graph': 'mirrored',
    'b4-bat-apps': 'mirrored',
    'b4-bat-apps-row': 'mirrored',
    'b4-bat-details': 'mirrored',
    'b4-bat-options': 'mirrored',
    'b4-st-main': 'mirrored',
    'b4-st-main-saves': 'mirrored',
    'b4-st-saves': 'mirrored',
    'b4-st-saves-child': 'mirrored',
    'b4-st-child': 'mirrored',
    'b4-st-child-files': 'mirrored',
    'b4-st-child-panel': 'mirrored',
    'b4-st-games': 'mirrored',
    'b4-st-games-2': 'mirrored',
    'b4-st-gpanel': 'mirrored',
    'b4-st-gconfirm': 'mirrored',
    'b4-st-clean': 'mirrored',
    'b4-st-photos': 'mirrored',
    'b4-st-bios': 'mirrored',
    'b4-mem': 'mirrored',
    'b4-mem-sys': 'mirrored',
    'b4-mem-procs': 'mirrored',
    'b4-mem-procs-down': 'mirrored',
    # B7: the FN menu (ingame.c) over a fake game
    'fn-top': 'mirrored',
    'fn-save': 'mirrored',
    'fn-cheats': 'mirrored',
    'fn-controls': 'mirrored',
    # B7: x7ui's dialogs (tests/x7ui's walk "x7ui")
    'x7ui-input': 'mirrored',
    'x7ui-list': 'mirrored',
    'x7ui-list-multi': 'mirrored',
    'x7ui-menu': 'mirrored',
    'x7ui-msgbox': 'mirrored',
    'x7ui-picker': 'mirrored',
    'x7ui-progress': 'mirrored',
    'x7ui-slider': 'mirrored',
    'x7ui-text': 'mirrored',
    'x7ui-yesno': 'mirrored',
}
# ---- B6: the Settings pages and pickers (custpage, reset, secpage,
# pinpick, clockpick, legal; the list pages they open inherit wlist.c).
# The Customization pages' previews are viewcards.c's (B3): b6-cust-view,
# -carts, -colors and the handheld row (-hand, and -hand-r: Right moves
# the shells right on the screen, D1) pass with it.
EXPECT.update({
    'b6-cust-view': 'mirrored',
    'b6-cust-carts': 'mirrored',
    'b6-cust-colors': 'mirrored',
    'b6-cust-hand': 'mirrored',
    'b6-cust-hand-r': 'mirrored',
    'b6-cust-reset': 'mirrored',
    'b6-cust-reset-sel': 'mirrored',
    'b6-pin-len': 'mirrored',
    'b6-pin-len5': 'mirrored',
    'b6-pin-wheel': 'mirrored',
    'b6-pin-wheel2': 'mirrored',
    'b6-pin-wheel3': 'mirrored',
    'b6-sec-review': 'mirrored',
    'b6-sec-remove': 'mirrored',
    'b6-sec-remove-sel': 'mirrored',
    'b6-sec-games': 'mirrored',
    'b6-sec-games-off': 'mirrored',
    'b6-langs': 'mirrored',
    'b6-date': 'mirrored',
    'b6-date-month': 'mirrored',
    'b6-time': 'mirrored',
    'b6-time-min': 'mirrored',
    'b6-devopts': 'mirrored',
    'b6-reset': 'mirrored',
    'b6-reset-sel': 'mirrored',
    'b6-lic': 'mirrored',
    'b6-lic-down': 'mirrored',
    'b6-attr': 'mirrored',
})
# ---- Security's PIN rows, the start-up switch and its two questions
# (secpage.c's ask dialog, mirrored as the removal's)
EXPECT.update({
    'ports-home': 'mirrored',
    'ports-list': 'mirrored',
    'ports-diablo': 'mirrored',
    'ports-needs': 'mirrored',
    'sec2-page': 'mirrored',
    'sec2-boot-pin': 'mirrored',
    'sec2-ask-child': 'mirrored',
    'sec2-page-pin': 'mirrored',
    'sec2-ask-remove': 'mirrored',
})
# ---- B2: the status bar with its clock. Left to right "10:11AM  86%" is
# one text; right to left the time and the percent are two boxes (the
# percent next to the battery), so that text is exempt here; the Arabic
# tour holds their order to this one.
EXPECT.update({
    'b2status-clock': 'mirrored',
    'b2status-clock-crumb': 'mirrored',
})
# ---- B5: the games-side pages and Apps (options, ginfo, search, apps,
# about, egg). The Game page's panels sit over the carousel (B3; exempt
# round them, ALLOW), the egg's game-over panel over Charge Hop (game art,
# left to right).
EXPECT.update({
    'home-search': 'mirrored',
    'b5game-options': 'mirrored',
    'b5game-info': 'mirrored',
    'b5game-colour': 'mirrored',
    'b5game-colour-next': 'mirrored',
    'b5game-delete': 'mirrored',
    'b5game-rename': 'mirrored',
    'b5search-query': 'mirrored',
    'b5search-results': 'mirrored',
    'b5search-results2': 'mirrored',
    'b5apps-grid': 'mirrored',
    'b5apps-grid-right': 'mirrored',
    'b5apps-grid-down': 'mirrored',
    'b5apps-grid-sort': 'mirrored',
    'b5apps-opt': 'mirrored',
    'b5apps-confirm': 'mirrored',
    'b5about-devname': 'mirrored',
    'b5about-egg': 'mirrored',
    'b5about-egg-title': 'mirrored',
    'b5about-egg-over': 'mirrored',
})

# The regions that stay left to right (docs/RTL-PLAN.md 1.3), in the
# left-to-right design's screen coordinates (x0, y0, x1, y1, why). Each is
# exempt where it is and where it would be mirrored: an object picture that
# moves to the other side is not flipped, and one that stays (the pill)
# stays. GLOBAL applies to every snapshot.
GLOBAL = [
    # the glyph's own box (body 602..630, nub from 600, rows 16..34): no
    # wider, or the R badge next to it would be exempt too
    (599, 15, 631, 35, 'the status bar battery glyph: placed, not flipped'),
]
CAROUSEL_3D = (0, 74, 640, 440, 'the 3D carousel: models, not flipped; '
               'their slots are checked by the boxes')
SHELF_3D = (396, 74, 640, 444, 'the list view\'s 3D shelf column: the ledge '
            'and its model, placed, not flipped')
KEYBOARD = (20, 298, 620, 442, 'the keyboard: Latin QWERTY, unmirrored (D4)')
ALLOW = {
    'home-home': [CAROUSEL_3D],
    'home-home-opt': [CAROUSEL_3D],
    'home-search': [KEYBOARD],
    'home-game': [CAROUSEL_3D],
    'home-game-opt': [CAROUSEL_3D],
    'home-home-next': [CAROUSEL_3D],
    'home-home-jump': [CAROUSEL_3D],
    'home-game-next': [CAROUSEL_3D],
    'lists-hlist': [SHELF_3D],
    'lists-hlist-page': [SHELF_3D],
    'lists-glist': [SHELF_3D],
    'lists-glist-down': [SHELF_3D],
    # the Ports system: its model (an R36S) on Home, the port's microSD
    # card on the list's shelf (the box art on it is a picture, not
    # flipped)
    'ports-home': [CAROUSEL_3D],
    'ports-list': [SHELF_3D],
    'ports-diablo': [SHELF_3D],
}

# ---- B4: the usage pages (docs/RTL-PLAN.md 2.1, 2.5) ----
# Battery's 3D battery: its picture's box (batpage.c PIC_X0..+PIC_W, rows
# PIC_Y0..+PIC_H, where it floats), placed at the other side, not flipped.
# Storage's and Memory's shelf: the bar is mirrored geometry but lit from
# the same side (a lit object), so its shading and its shadows on the shelf
# are not a mirror image; nor is the legend lying on the shelf (its layout
# is mirrored inside its canvas, its letters read as they do), from the
# scene's top (usage.c SCENE_Y) to the shelf's front edge. The front's text
# under it is checked. The Games and Photos pages' column (storage.c
# GAME_X, D2): the ledge and the game's model or the photo, placed, not
# flipped, down to the hint row's band (FOOT_Y).
BATTERY_3D = (0, 66, 188, 190, 'the 3D battery: placed, not flipped')
USAGE_SCENE = (0, 74, 640, 326, 'the usage bar on its shelf and the legend '
               'lying there: mirrored geometry and layout, lit and lettered '
               'as they are')
STORAGE_COL = (404, 74, 640, 442, 'Storage\'s Games/Photos shelf column: the '
               'ledge and its model or photo, placed, not flipped')
ALLOW['settings-set-battery'] = [BATTERY_3D]
for _k in ('settings-set-storage', 'settings-set-memory', 'b4-st-main',
           'b4-st-main-saves', 'b4-st-clean', 'b4-mem', 'b4-mem-sys'):
    ALLOW[_k] = [USAGE_SCENE]
for _k in ('b4-bat-graph', 'b4-bat-apps', 'b4-bat-apps-row', 'b4-bat-details',
           'b4-bat-options'):
    ALLOW[_k] = [BATTERY_3D]
for _k in ('b4-st-games', 'b4-st-games-2', 'b4-st-gpanel', 'b4-st-gconfirm',
           'b4-st-photos'):
    ALLOW[_k] = [STORAGE_COL]
# Battery's apps with a row picked: the hint line's ▲▼ pill (hints.c
# draw_dpad_pill) moves to the other side but keeps ▲ before ▼ (1.3: Up
# and Down don't turn), so its two triangles are not each other's mirror;
# the pill's place is checked by the labels round it
ALLOW['b4-bat-apps-row'] = [BATTERY_3D, (402, 449, 438, 471,
                                         'the hint line\'s up/down glyph: '
                                         'placed, its order kept')]
# the Dark mode cards' mocks (themecards.c) on Display: each mock's battery
# moves as a box and is not flipped, as the status bar's is not (the rows:
# the chosen card lifted or not)
MOCK_BATTERIES = [(272, 94, 290, 114, 'the Light card mock\'s battery: '
                   'moved, not flipped'),
                  (522, 94, 540, 114, 'the Dark card mock\'s battery: '
                   'moved, not flipped')]
for _k in ('settings-set-display', 'widgets-bright', 'widgets-autodim'):
    ALLOW[_k] = MOCK_BATTERIES

# ---- B6: the Settings pages and pickers (docs/RTL-PLAN.md 1.3, 2.5) ----
# The PIN wheel's slots (pinpick.c: from y 140, 110 high) and the time
# picker's fields (clockpick.c: 140..310) keep their left-to-right order;
# the licence texts are English and stay left-aligned (legal.c: from x 20,
# up to the track's room at 626; the track itself is checked)
PIN_WHEEL = (0, 136, 640, 254, 'the PIN wheel: a number, left to right')
TIME_FIELDS = (0, 136, 640, 314, 'the time picker: hh : mm [AM/PM] left to '
               'right, as a clock reads (Android\'s TimePicker)')
LICENCE = (18, 70, 626, 466, 'the licence texts: English, left-aligned by '
           'their own direction (the foot\'s line cut at 450 included)')
# the Colors page's R36S pictures (viewcards.c, B3's): placed, not flipped
HANDHELDS = (24, 206, 616, 438, 'the R36S in its shells: 3D pictures, '
             'placed, not flipped')
for _k in ('b6-cust-hand', 'b6-cust-hand-r'):
    ALLOW[_k] = [HANDHELDS]
for _k in ('b6-pin-wheel', 'b6-pin-wheel2', 'b6-pin-wheel3'):
    ALLOW[_k] = [PIN_WHEEL]
for _k in ('b6-time', 'b6-time-min'):
    ALLOW[_k] = [TIME_FIELDS]
for _k in ('b6-lic', 'b6-lic-down', 'b6-attr'):
    ALLOW[_k] = [LICENCE]

# ---- About handheld's top (aboutcards.c, docs/RTL-PLAN.md 1.3) ----
# The banner: the X7 lockup is a logo (its order is its own, the mark not
# flipped), and the R36S on its band is a 3D picture of an object: the art
# side swaps with the direction (the band's slant mirrored, the device
# leaning the other way, not a flipped picture), so the whole banner is
# placed, not flipped. The cards under it are checked (their boxes, texts
# and the pill are mirrored; their icons are unflipped objects).
ABOUT_BANNER = (20, 70, 620, 230, 'the About banner: the X7 lockup and the '
                'R36S on its band, placed, not flipped')
ALLOW['settings-set-about'] = [ABOUT_BANNER]
for _k in ('about-top', 'about-r1', 'about-battery', 'about-down', 'about-cpu',
           'about-display'):
    ALLOW[_k] = [ABOUT_BANNER]
# the row of cards starts at the right and Left/Right are the screen's (D1):
# the same presses mirrored reach the same cards; the details pages are
# panels (symmetric)
EXPECT.update({
    'about-top': 'mirrored',
    'about-r1': 'mirrored',
    'about-battery': 'mirrored',
    'about-cpu': 'mirrored',
    'about-display': 'mirrored',
    'about-down': 'mirrored',
})

# ---- B7: the in-game menu and x7ui (docs/RTL-PLAN.md 2.6) ----
# The FN menu's walk draws over a game picture that is its own mirror image
# (rtlwalks.sh's rtl_prep_fn), so nothing of it needs exempting. x7ui's
# input page has the same keyboard as Search.
ALLOW['x7ui-input'] = [KEYBOARD]

# ---- B5: the games-side pages and Apps (docs/RTL-PLAN.md 1.3, 2.4) ----
# A typed Latin text keeps its own direction (Android's EditText): it stays
# at the field's left with its caret. Around a panel over the Game page's
# carousel, the 3D models (not flipped); the panel itself is checked.
# Charge Hop is game art and stays left to right, HUD included: around
# its game-over panel all of it; the R36S on its shelf with its bubbles;
# the title's sprite.
FIELD = (42, 98, 598, 134, 'the text typed: its own direction (Latin, '
         'left to right)')


def around(x0, y0, x1, y1, top, bottom, why, r=10):
    """the region top..bottom outside the panel x0, y0, x1, y1, and its
    rounded corners (radius r, draw_panel_chrome's 10), where what is
    behind shows"""
    return [(0, top, 640, y0, why), (0, y1, 640, bottom, why),
            (0, y0, x0, y1, why), (x1, y0, 640, y1, why),
            (x0, y0, x0 + r, y0 + r, why), (x1 - r, y0, x1, y0 + r, why),
            (x0, y1 - r, x0 + r, y1, why), (x1 - r, y1 - r, x1, y1, why)]


for _k in ('b5game-rename', 'b5search-query', 'b5search-results',
           'b5search-results2', 'b5about-devname'):
    ALLOW[_k] = [KEYBOARD, FIELD]
for _k in ('b2status-clock', 'b2status-clock-crumb'):
    ALLOW[_k] = [(380, 14, 592, 34, 'the status text: one text left to '
                  'right, the time and the percent two boxes right to left')]
ALLOW['b2status-clock'].append(CAROUSEL_3D)	# (on Home)
# (the game's options: the Android list dialog's card, 80..560 by 22..426)
ALLOW['b5game-options'] = around(80, 22, 560, 426, 12, 446,
                                 'the 3D carousel round the options dialog',
                                 r=16)
ALLOW['b5game-colour'] = around(170, 364, 470, 408, 74, 450,
                                'the 3D carousel round the colour page')
ALLOW['b5game-colour-next'] = ALLOW['b5game-colour']
# (the Android dialog's card, 80..560 by 120..328, radius 16: dialog.c; the
# scrim and its shadow lie over the 3D models round it)
ALLOW['b5game-delete'] = around(80, 120, 560, 328, 74, 446,
                                'the 3D carousel round the delete dialog',
                                r=16)
ALLOW['b5about-egg'] = [(0, 74, 640, 446, 'the R36S on its shelf and its '
                         'bubbles: the 3D scene, not mirrored')]
ALLOW['b5about-egg-title'] = [(298, 98, 342, 162, 'Charge Hop\'s sprite: '
                               'game art')]
ALLOW['b5about-egg-over'] = around(90, 143, 550, 337, 60, 447,
                                   'Charge Hop\'s playfield and HUD: game '
                                   'art, left to right as a game is')
# Records known by the clip they were drawn under (rows clip_y0..clip_y1),
# by snapshot: Charge Hop's playfield is drawn clipped to its shelves, so
# a stack running under the game-over panel's edge is game art by its
# clip, not by its box (the panel over it is checked)
ALLOW_CLIP = {
    'b5about-egg-over': [(70, 440, 'Charge Hop\'s playfield: game art')],
}

# The shoulder badges' letters name physical buttons (docs/RTL-PLAN.md 1.2,
# 1.4): right to left the badge at the tab group's left end still says L,
# so the partner of the header's "L" at x is the "R" at 640 - x - w, and
# the other way round.
PHYSICAL = {'L': 'R', 'R': 'L'}
HEADER_Y1 = 50

fails = 0


# A list view's game row (listview.c's meta_fit()): the " · " after the
# stars goes last in a line that reads left to right, so that it stays
# next to the stars once they are at the right.
DOT = ' · '


def ltr_text(s):
    """no right-to-left letter in s (its own direction: left to right or
    none)"""
    return not any(0x0590 <= ord(c) <= 0x08FF or 0xFB1D <= ord(c) <= 0xFEFC
                   for c in s)


def partner_tag(r):
    """the tag a record's mirrored partner carries"""
    if r['k'] == 'T' and r['y'] < HEADER_Y1:
        return PHYSICAL.get(r['tag'], r['tag'])
    if (r['k'] == 'T' and r['tag'].startswith(DOT) and
            re.search(r'[A-Za-z]', r['tag']) and ltr_text(r['tag'])):
        return r['tag'][len(DOT):] + DOT
    return r['tag']


def say(ok, msg):
    global fails
    print(('ok: RTL: ' if ok else 'FAIL: RTL: ') + msg)
    if not ok:
        fails += 1


# ------------------------------------------------------------ the icons


def directional_icons():
    """the icon ids that turn round (rtl_icon(..., 1)): the chevron"""
    try:
        h = open(os.path.join(SRC, 'icons.h'), encoding='utf-8').read()
    except OSError:
        return set()
    body = h[h.find('enum icon_id {'):]
    body = body[:body.find('}')]
    names = re.findall(r'^\s*(ICON_\w+)', body, re.M)
    return {'icon%d' % names.index(n) for n in ('ICON_CHEVRON',)
            if n in names}


DIRECTIONAL = directional_icons()

# ------------------------------------------------------------ the logs


def err(tag):
    try:
        return open(os.path.join(LOG, tag + '.err'), encoding='utf-8',
                    errors='replace').read()
    except OSError:
        return ''


# (x7ui's dialogs, tests/x7ui, say theirs as x7ui:)
TRACE = re.compile(r'^x7(?:fe|ui): (?:t=\d+ ms: )?((?:hints |page |pick |ripple at |'
                   r'settings |listview pick|state |snapshot ).*)$')


def traces(tag, prefix):
    """the trace lines, times dropped, a ripple's x mirrored back for the
    mirrored run; split at the snapshots: {snapshot: lines before it}"""
    out, cur = {}, []
    for line in err(tag).splitlines():
        m = TRACE.match(line)
        if not m:
            continue
        t = m.group(1)
        if t.startswith('snapshot '):
            name = t.split()[1]
            if name.startswith(prefix):
                out[name[len(prefix):]] = list(cur)
            continue
        r = re.match(r'ripple at (-?\d+),(-?\d+) (\d+)x(\d+)', t)
        if r and prefix.startswith('RTLR'):
            x, y, w, h = map(int, r.groups())
            # the keyboard stays left to right (D4): a key's press is
            # where it is in both runs (a key: inside the keyboard's
            # panel and narrower than any row)
            kx0, ky0, kx1, ky1 = KEYBOARD[:4]
            if not (x >= kx0 and x + w <= kx1 and y >= ky0 and
                    y + h <= ky1 and w < 200):
                t = 'ripple at %d,%d %dx%d' % (W - x - w, y, w, h)
        cur.append(t)
    return out


def draw_log(name):
    try:
        lines = open(os.path.join(OUT, name + '.draw'),
                     encoding='utf-8', errors='replace').read().splitlines()
    except OSError:
        return None
    recs = []
    for ln in lines:
        # kind x y w h bx bw clipx0 clipy0 clipx1 clipy1 tag (gfx.c)
        f = ln.split('\t', 11)
        if len(f) < 12:
            continue
        recs.append(dict(k=f[0], x=int(f[1]), y=int(f[2]), w=int(f[3]),
                         h=int(f[4]), bx=int(f[5]), bw=int(f[6]),
                         cy0=int(f[8]), cy1=int(f[10]), tag=f[11]))
    return recs


def mirrored_rect(r):
    x0, y0, x1, y1 = r[:4]
    return (W - x1, y0, W - x0, y1)


def inside(rec, rects):
    for r in rects:
        x0, y0, x1, y1 = r[:4]
        if (rec['x'] >= x0 - 1 and rec['x'] + rec['w'] <= x1 + 1 and
                rec['y'] >= y0 - 1 and rec['y'] + rec['h'] <= y1 + 1):
            return True
    return False


GROUP = {'T': 'T', 'P': 'P', 'I': 'I', 'F': 'I', 'R': 'R', 'C': 'C',
         'V': 'V'}


def geometry(ltr, rtl, allow, clips=()):
    """(matched, total, misses): each left-to-right record's mirrored
    partner; records in an allowed region (or its mirror), or drawn under
    an allowed clip (ALLOW_CLIP), are exempt"""
    rects = allow + [mirrored_rect(r) for r in allow]
    clipped = {(c[0], c[1]) for c in clips}

    def exempt(r):
        return inside(r, rects) or (r['cy0'], r['cy1']) in clipped

    pool = {}
    for r in rtl:
        if exempt(r):
            continue
        pool.setdefault((GROUP.get(r['k']), r['tag'], r['y'], r['h']),
                        []).append(r)
    matched, total, misses = 0, 0, []
    for r in ltr:
        if exempt(r):
            continue
        total += 1
        cand = pool.get((GROUP.get(r['k']), partner_tag(r), r['y'], r['h']),
                        [])
        hit = None
        for c in cand:
            if r['k'] == 'P':
                ok = abs(c['bx'] - (W - r['bx'] - r['bw'])) <= 1 and \
                     c['bw'] == r['bw']
            else:
                ok = abs(c['x'] - (W - r['x'] - r['w'])) <= 1 and \
                     abs(c['w'] - r['w']) <= 1
            if ok and GROUP[r['k']] == 'I':
                want_flip = (r['k'] == 'I') == (r['tag'] in DIRECTIONAL)
                ok = (c['k'] == 'F') == want_flip
            if ok:
                hit = c
                break
        if hit is not None:
            cand.remove(hit)
            matched += 1
        else:
            misses.append('%s %r at %d,%d %dx%d' % (r['k'], r['tag'][:24],
                                                    r['x'], r['y'], r['w'],
                                                    r['h']))
    return matched, total, misses


# ------------------------------------------------------------ the pixels


def ppm(name):
    try:
        d = open(os.path.join(OUT, name + '.ppm'), 'rb').read()
    except OSError:
        return None
    f = d.split(None, 4)
    return f[4][-W * H * 3:]


def masks(ltr, rtl, allow):
    """the boxes not compared, in the mirrored picture's coordinates"""
    boxes = []
    rects = GLOBAL + allow
    for r in rects:
        boxes.append(r[:4])
        boxes.append(mirrored_rect(r))
    for recs, flip in ((ltr, True), (rtl, False)):
        for r in recs or []:
            if r['k'] in 'TP' or (r['k'] == 'I' and r['tag'] not in
                                  DIRECTIONAL):
                # the text reads the same way in both; an icon that does
                # not turn is not flipped (+-2: anti-aliasing)
                x0, y0 = r['x'] - 2, r['y'] - 2
                x1, y1 = r['x'] + r['w'] + 2, r['y'] + r['h'] * 2 + 2
                if r['k'] in 'TP':
                    y0 = r['y'] - r['h'] // 2
                if flip:
                    x0, x1 = W - x1, W - x0
                boxes.append((x0, y0, x1, y1))
    return boxes


def pixel_diff(a, b, boxes):
    """the share of the unmasked pixels that differ: the left-to-right
    picture a flipped against b"""
    try:
        from PIL import Image, ImageChops, ImageDraw
    except ImportError:
        Image = None
    if Image is not None:
        ia = Image.frombytes('RGB', (W, H), a).transpose(Image.FLIP_LEFT_RIGHT)
        ib = Image.frombytes('RGB', (W, H), b)
        m = Image.new('L', (W, H), 255)
        dr = ImageDraw.Draw(m)
        for x0, y0, x1, y1 in boxes:
            dr.rectangle((x0, y0, x1 - 1, y1 - 1), fill=0)
        d = ImageChops.difference(ia, ib)
        r, g, bb = d.split()
        mx = ImageChops.lighter(ImageChops.lighter(r, g), bb)
        hit = mx.point(lambda v: 255 if v > PIX_DELTA else 0)
        hit = ImageChops.multiply(hit, m)
        n = hit.histogram()[255]
        total = m.histogram()[255]
        return n / max(1, total)
    # without Pillow: row by row
    mask = bytearray(b'\x01') * (W * H)
    for x0, y0, x1, y1 in boxes:
        for y in range(max(0, y0), min(H, y1)):
            for x in range(max(0, x0), min(W, x1)):
                mask[y * W + x] = 0
    n = total = 0
    for y in range(H):
        ra = a[y * W * 3:(y + 1) * W * 3]
        rb = b[y * W * 3:(y + 1) * W * 3]
        for x in range(W):
            if not mask[y * W + x]:
                continue
            total += 1
            pa = ra[(W - 1 - x) * 3:(W - x) * 3]
            pb = rb[x * 3:x * 3 + 3]
            if max(abs(pa[i] - pb[i]) for i in range(3)) > PIX_DELTA:
                n += 1
    return n / max(1, total)


# ------------------------------------------------------- the self-test


def synthetic(ld):
    """the draw log a perfectly mirrored page would have: each box at
    640 - x - w, a paragraph's lines left in their mirrored box, a
    directional icon flipped"""
    out = []
    for r in ld:
        s = dict(r)
        s['tag'] = partner_tag(r)
        if r['k'] == 'P':
            s['bx'] = W - r['bx'] - r['bw']
            s['x'] = s['bx'] + (r['x'] - r['bx'])
        else:
            s['x'] = W - r['x'] - r['w']
        if r['k'] == 'I' and r['tag'] in DIRECTIONAL:
            s['k'] = 'F'
        out.append(s)
    return out


def flipped(a):
    rows = []
    for y in range(H):
        row = a[y * W * 3:(y + 1) * W * 3]
        rows.append(b''.join(row[i:i + 3] for i in range(len(row) - 3, -1, -3)))
    return b''.join(rows)


def selftest(key):
    """the checks themselves: a perfect mirror of a page must pass them,
    and the page against itself unmirrored must not"""
    ld, a = draw_log('RTLL-' + key), ppm('RTLL-' + key)
    if not ld or not a:
        say(False, 'self-test: no left-to-right snapshot %s' % key)
        return
    allow = ALLOW.get(key, [])
    m, tot, miss = geometry(ld, synthetic(ld), allow + GLOBAL)
    px = pixel_diff(a, flipped(a), masks(ld, synthetic(ld), allow))
    say(m == tot and px <= PIX_RATIO,
        'self-test: %s mirrored by hand passes (geometry %d/%d, pixels '
        '%.2f %%)%s' % (key, m, tot, 100.0 * px, '' if m == tot else
                        ': %s' % miss[:3]))
    m, tot, _ = geometry(ld, ld, allow + GLOBAL)
    px = pixel_diff(a, a, masks(ld, ld, allow))
    say(not (m == tot and px <= PIX_RATIO),
        'self-test: %s unmirrored does not pass (geometry %d/%d, pixels '
        '%.2f %%)' % (key, m, tot, 100.0 * px))


# ------------------------------------------------------------- the pairs
pairs = []
for w in WALKS:
    lt, rt = traces('rtl_%s_L' % w, 'RTLL-%s-' % w), \
        traces('rtl_%s_R' % w, 'RTLR-%s-' % w)
    names = sorted(set(lt) | set(rt), key=lambda n: (n not in lt, n))
    for n in names:
        pairs.append((w, n, lt.get(n), rt.get(n)))

# the checks are proven on a page with rows, text and icons (Settings; in
# tests/x7ui, x7ui's menu)
for k in ('settings-root', 'tabs-settings', 'x7ui-menu'):
    if os.path.isfile(os.path.join(OUT, 'RTLL-%s.draw' % k)):
        selftest(k)
        break
else:
    say(False, 'self-test: no Settings snapshot to prove the checks on')

stats = {'mirrored': [0, 0], 'not yet': [0, 0]}
ready, report = [], []
for w, n, lt, rt in pairs:
    key = '%s-%s' % (w, n)
    want = EXPECT.get(key, 'not yet')
    if lt is None or rt is None:
        say(False, '%s: no %s partner' % (key, 'left-to-right' if lt is None
                                          else 'mirrored'))
        continue
    lname, rname = 'RTLL-' + key, 'RTLR-' + key
    ld, rd = draw_log(lname), draw_log(rname)
    if ld is None or rd is None or not ld:
        say(False, '%s: no draw log (X7FE_DRAWLOG)' % key)
        continue
    allow = ALLOW.get(key, [])
    beh = lt == rt
    m, tot, misses = geometry(ld, rd, allow + GLOBAL,
                              ALLOW_CLIP.get(key, ()))
    a, b = ppm(lname), ppm(rname)
    px = pixel_diff(a, b, masks(ld, rd, allow)) if a and b else 1.0
    ok = beh and m == tot and px <= PIX_RATIO
    line = ('%s: behaviour %s, geometry %d/%d mirrored, pixels %.2f %% '
            'differ' % (key, 'same' if beh else 'differs', m, tot,
                        100.0 * px))
    stats[want][0] += 1
    stats[want][1] += ok
    if want == 'mirrored':
        say(ok, line + ('' if ok else '; first misses: %s' % misses[:3]))
    else:
        report.append('not yet: RTL: ' + line +
                      (' - passes: can be marked mirrored' if ok else
                       '; first misses: %s' % misses[:3] if misses else ''))
        if ok:
            ready.append(key)
for r in report:
    print(r)
print('info: RTL: %d expected mirrored (%d pass), %d not yet (%d already '
      'pass%s)' % (stats['mirrored'][0], stats['mirrored'][1],
                   stats['not yet'][0], stats['not yet'][1],
                   ': ' + ', '.join(ready) if ready else ''))
print('rtl checks: %s' % ('PASS' if not fails else '%d FAILED' % fails))
sys.exit(1 if fails else 0)

#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""hide_check - the checks of hide.sh (Customization's Hide switches),
from the runs' logs, saved settings and snapshots.

    python3 hide_check.py LOGDIR SHOTDIR

The fixture (hide.sh): nes has 6 files, of which 2 are games for sure
(one <hidden>false</hidden>, one "ZZZ Top Hits"), 2 are marked
"ZZZ(notgame)", 1 is <hidden>true</hidden> and 1 has no entry; gb has one
file, marked not a game; gba has no gamelist. snes, psx and fbneo come
from the common tree (no gamelist)."""
import os
import re
import sys

LOG, OUT = sys.argv[1], sys.argv[2]
fail = 0


def ck(msg, ok, detail=''):
    global fail
    if ok:
        print('ok: HD: ' + msg)
    else:
        print('FAIL: HD: %s (%s)' % (msg, detail))
        fail = 1


def err(tag):
    try:
        return open(os.path.join(LOG, tag + '.err'), errors='replace').read()
    except OSError:
        return ''


def counts(tag, why):
    """the 'x7fe: hide <why>' lines of a run: [(nongames, unscraped,
    {folder: count})] in order"""
    out = []
    for m in re.finditer(r'x7fe: hide %s nongames=(\d) unscraped=(\d):(.*)'
                         % why, err(tag)):
        d = dict((k, int(v)) for k, v in
                 re.findall(r'(\S+)=(\d+)', m.group(3)))
        out.append((int(m.group(1)), int(m.group(2)), d))
    return out


def searches(tag, q):
    return [int(n) for n in re.findall(r'x7fe: search "%s": (\d+) matches'
                                       % re.escape(q), err(tag))]


def tab(tag):
    m = re.findall(r'x7fe: hide games tab state=(\d+) cur=(\S*) n=(\d+) '
                   r'sel=(\d+)', err(tag))
    return m[-1] if m else None


def cfg(tag):
    try:
        return open(os.path.join(LOG, tag + '.cfg')).read().split('\n')
    except OSError:
        return []


def shot(name):
    return os.path.isfile(os.path.join(OUT, name + '.ppm'))


def ppm(name):
    try:
        return open(os.path.join(OUT, name + '.ppm'), 'rb').read()
    except OSError:
        return b''


BASE = {'snes': 3, 'gba': 2, 'psx': 1, 'fbneo': 2}


def has(d, want):
    return all(d.get(k) == v for k, v in want.items())


# the defaults: non-games hidden, unscraped files shown
c = counts('hd_def', 'page')
ck('defaults: Hide non-games on, Hide unscraped files off',
   bool(c) and c[0][:2] == (1, 0), c[:1])
ck('defaults: nes shows its 2 games and the file without an entry (3 of 6)',
   bool(c) and has(c[0][2], dict(BASE, nes=3)), c[:1])
ck('defaults: gb (nothing but a non-game) is gone from Home',
   bool(c) and 'gb' not in c[0][2], c[:1])
ck('defaults: the systems without a gamelist keep every file',
   bool(c) and has(c[0][2], BASE), c[:1])

# Hide non-games off: everything is there, saved, used at once
c = counts('hd_off', 'changed')
ck('Hide non-games off: used at once (nes 6, gb back with 1)',
   bool(c) and c[0][:2] == (0, 0) and has(c[0][2], dict(BASE, nes=6, gb=1)),
   c[:1])
ck('Hide non-games off: saved', 'hide_nongames=0' in cfg('hd_off'),
   cfg('hd_off'))
ck('Hide non-games off: the page rebuilt with the new counts',
   len(counts('hd_off', 'page')) >= 2 and
   counts('hd_off', 'page')[-1][2].get('gb') == 1)

# Hide unscraped files on (with non-games hidden): nes keeps its 2 games;
# gb, gba (no gamelist entries to go by) as before
c = counts('hd_uns', 'changed')
ck('Hide unscraped files on: used at once (nes 2)',
   bool(c) and c[0][:2] == (1, 1) and has(c[0][2], dict(BASE, nes=2)),
   c[:1])
ck('Hide unscraped files on: a system without a gamelist keeps its files',
   bool(c) and c[0][2].get('gba') == 2 and c[0][2].get('snes') == 3, c[:1])
ck('Hide unscraped files on: saved', 'hide_unscraped=1' in cfg('hd_uns'),
   cfg('hd_uns'))

# a start with the switches as saved: the counts at start follow them
c = counts('hd_saved', 'page')
ck('saved switches: read at start (non-games shown, unscraped hidden)',
   bool(c) and c[0][:2] == (0, 1), c[:1])
ck('saved switches: the start counts follow them (nes 5, gb 1)',
   bool(c) and has(c[0][2], dict(BASE, nes=5, gb=1)), c[:1])

# a Game page open while the switch changes
t = tab('hd_live')
ck('live: the open nes Game page stays, with its new list (2 games)',
   t is not None and t[0] == '2' and t[1] == 'nes' and t[2] == '2', t)
s = searches('hd_live', 'a')
ck('live: the search of the system follows (2 matches, then 1)',
   s == [2, 1], s)
ck('live: snapshots', shot('HD-live-before') and shot('HD-live-after'))
ck('live: the Game page changed', ppm('HD-live-before') !=
   ppm('HD-live-after'))

# the picked game after a change: the name at the picked place of the
# list logged with each change
def picks(tag):
    e = err(tag)
    sels = [int(s) for s in re.findall(
        r'x7fe: hide games tab state=\d+ cur=\S* n=\d+ sel=(\d+)', e)]
    lists = [re.findall(r'\[([^\]]*)\]', l)
             for l in re.findall(r'x7fe: hide list:(.*)', e)]
    return [(s, l[s] if s < len(l) else None, len(l))
            for s, l in zip(sels, lists)]


p = picks('hd_keep')
ck('the picked game stays picked while games come before it and go '
   '(Super Mario Bros. 3rd of 6, then 2nd of 3)',
   p == [(2, 'Super Mario Bros.', 6), (1, 'Super Mario Bros.', 3)], p)
p = picks('hd_next')
ck('a picked game that is hidden gives its place to the next one '
   '(ZZZ Top Hits)', len(p) == 1 and p[0][1] == 'ZZZ Top Hits', p)

# the Game page of a system that loses every game
t = tab('hd_gone')
c = counts('hd_gone', 'changed')
ck('all hidden: the Games tab goes back to Home', t is not None and
   t[0] == '0' and t[2] == '0', t)
ck('all hidden: gb is gone from the systems',
   bool(c) and 'gb' not in c[0][2] and c[0][2].get('nes') == 3, c[:1])
ck('all hidden: snapshots', shot('HD-gone-before') and shot('HD-gone-after'))

# search over every system: "a" is in Super Mario Bros., extra, mario,
# zelda, alpha, beta, Metal Slug ..., Street Fighter II': Champion
# Edition (8) and in the three marked names
s = searches('hd_search', 'a')
ck('search: the hidden games are not found, then found when shown (8, 11)',
   s == [8, 11], s)

# Reset all settings: the defaults again, at once
c = counts('hd_reset', 'changed')
ck('reset: the defaults at once (nes 3, gb gone)',
   bool(c) and c[-1][:2] == (1, 0) and has(c[-1][2], dict(BASE, nes=3)) and
   'gb' not in c[-1][2], c[-1:])
ck('reset: the switches leave the settings file',
   bool(cfg('hd_reset')) and
   not any(l.startswith('hide_') for l in cfg('hd_reset')), cfg('hd_reset'))
ck('reset: snapshot', shot('HD-reset-home'))

# the arcade names: fbneo has mslug and sf2ce (games the built-in names
# know), neogeo (a BIOS) and pacman (no core here runs it: listed, not
# hidden); Hide non-games off, then on again
if os.environ.get('HD_ARCADE') == '1':
    lists = re.findall(r'x7fe: hide list:(.*)', err('hd_arc'))
    c = counts('hd_arc', 'changed')
    st = counts('hd_arc', 'page')
    named = [l for l in lists if 'Street Fighter' in l and 'Metal Slug' in l]
    ck('arcade: the BIOS is not counted at start (fbneo 3)',
       bool(st) and st[0][2].get('fbneo') == 3, st[:1])
    ck('arcade: two changes logged with the fbneo list open',
       len(lists) == 2 and len(c) == 2, (len(lists), c))
    ck('arcade: off: the BIOS is listed and counted (4)',
       len(lists) == 2 and lists[0].count('[') == 4 and
       c[0][2].get('fbneo') == 4, lists[:1])
    ck('arcade: on again: the BIOS is gone again (3, counted 3)',
       len(lists) == 2 and lists[1].count('[') == 3 and
       c[1][2].get('fbneo') == 3, lists[1:])
    ck('arcade: the arcade name survives both changes',
       len(named) == 2, lists)
    ck('arcade: snapshots', shot('HD-arc-before') and shot('HD-arc-after'))

    # the sets no core here runs, in the list view and the carousel
    ck('unsupported: snapshots', all(shot(n) for n in (
        'HD-unsup-list', 'HD-unsup-list-a', 'HD-unsup-list-ok',
        'HD-unsup-car', 'HD-unsup-car-a', 'HD-unsup-car-ok')))
    ck('unsupported: a supported game in the same list draws otherwise',
       ppm('HD-unsup-list-a') != ppm('HD-unsup-list-ok'))
    for tag in ('hd_unl', 'hd_unc'):
        ck('unsupported (%s): A starts nothing' % tag,
           'launching' not in err(tag), tag)
        if os.environ.get('HD_UNSUP_A') == '1':
            ck('unsupported (%s): A says why' % tag,
               'x7fe: toast Not supported on this console' in err(tag), tag)
            ck('unsupported (%s): the message ends when the selection '
               'moves on' % tag,
               'x7fe: toast ends: the selection moved' in err(tag), tag)

ck('the Customization page snapshots',
   shot('HD-cust') and shot('HD-off') and shot('HD-uns'))
sys.exit(fail)

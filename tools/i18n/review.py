#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""
review.py - the translation review kit: an HTML review page per
language, and a safe merge of the reviewer's corrections into the TSV.

    python3 tools/i18n/review.py LANG [--out DIR] [--shots DIR]
    python3 tools/i18n/review.py --merge LANG CORRECTIONS.tsv
                                 [--into FILE] [--dry-run]

LANG is one of the fifteen draft languages (pt-BR, zh-CN, ru, de, it, fr,
es, ja, ar, id, tl, vi, th, cnr, uk; English is the source, not a
draft).  Python 3 standard library
only; check.py and gen.py (this directory) are imported for their rules -
the width logic, the placeholder and plural rules, the build's format
gate - not copied.

The review page: one row per key of assets/i18n/strings.tsv, in its
order - the English text and where it is used (file:line, and the screen
it appears on where the file says), the current translation, the plural
forms side by side with the English ones, the pixel width of the
translation against the space it has (check.py's width logic, the real
font advances), flags (too long, placeholder problems, same as English,
missing, ...), and a free "suggested fix" field the reviewer fills in.
A search box, filters, a counter; typed fixes survive a reload (the
browser's local storage).  "Download my corrections" writes the changed
rows as a TSV (key<TAB>new text).  With --shots DIR, the language's
screenshots (the tests' LG-* snapshots, PNG or PPM, embedded as data
URIs) next to the English ones, per screen.  Everything is inline: the
page opens with no network.

The merge applies a corrections file to assets/i18n/LANG.tsv (or
--into FILE, e.g. a copy): the file keeps its order and its comments,
every corrected value is validated first - check.py's rules (the
placeholders, the plural forms, the glyphs; the widths stay warnings)
and gen.py's format gate (the build's own: the arguments in order and of
the same types, the language's form count) - and the bad rows are
refused, listed with their reasons, and never written.  A refused row
makes the exit status 1.  --dry-run validates and reports, writing
nothing.  After a merge, run check.py and gen.py --check (the tool
prints the commands).
"""
import argparse
import base64
import datetime
import html
import os
import re
import struct
import sys
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, '..', '..'))
sys.path.insert(0, HERE)
import check          # the width, placeholder, plural and glyph rules
import gen            # the build's format gate and the language table

LANG_RULE = dict((lid, rule) for lid, _n, rule in gen.LANGS)
LANG_NAME = dict((lid, name) for lid, name, _r in gen.LANGS)

# which screen a source file's strings appear on (extract.py's files)
FILE_SCREEN = {
    'about.c': 'About handheld',
    'apps.c': 'Apps tab',
    'clockpick.c': 'Time & date pickers',
    'custpage.c': 'Customization',
    'dispage.c': 'Display page',
    'egg.c': 'About › Easter egg',
    'frame.c': 'Boot / loading',
    'games.c': 'Games page (warnings)',
    'ginfo.c': 'Game info',
    'ingame.c': 'In-game menu (FN)',
    'kbd.c': 'Keyboard',
    'launch.c': 'Launching a game',
    'main.c': 'Boot',
    'nav.c': 'Hints & navigation',
    'options.c': 'Options panel',
    'reset.c': 'Reset all settings',
    'search.c': 'Search page',
    'setpages.c': 'Settings pages',
    'storage.c': 'Storage page',
    'sysinfo.c': 'About handheld (readings)',
    'syspage.c': 'System page',
    'themecards.c': 'Display page (theme cards)',
    'tint.c': 'Customization (colors)',
    'ui.c': 'Header, tabs & toasts',
    'wlist.c': 'Settings list (widgets)',
}

# friendly names for the tests' LG-* snapshot screens
SCREEN_LABELS = {
    'home': 'Home (Games tab)',
    'home2': 'Home, another system',
    'list': 'Settings list',
    'about': 'About handheld',
    'apps': 'Apps tab',
    'apps-grid': 'Apps grid, scrolled',
    'apps-confirm': 'Apps: the reset confirmation',
    'display': 'Display page',
    'display-end': 'Display page, the end',
    'search': 'Search page',
    'rename': 'Rename (device name)',
    'opt-home': 'Options panel (Home)',
    'opt-game': 'Options panel (a game)',
    'ginfo': 'Game info',
    'games-back': 'Games page',
    'badge': 'the badge / options panel',
    'delete': 'the delete confirmation (Storage)',
    'reset': 'Reset all settings',
    'reset-sel': 'Reset: the confirmation',
    'dev': 'Developer options',
    'system': 'System page',
    'custom': 'Customization',
    'custom-reset': 'Customization: reset the colors',
    'colour': 'Color profiles',
    'toast': 'a toast',
    'time': 'Time & date',
    'pick-date': 'the date picker',
    'pick-date2': 'the date picker, months',
    'pick-time': 'the time picker',
    'languages': 'System › Languages',
    'licenses': 'Third party licenses',
    'start-settings': 'Settings, from the start',
    'start-system': 'System, from the start',
    'boot': 'boot: the loading line',
    'boot-repair': 'the X7DATA repair question',
}


def esc(s):
    return html.escape(s, quote=True)


def read_sources(path):
    """[(key, [file:line, ...])] in the file's order."""
    out = []
    for line in open(path, encoding='utf-8'):
        line = line.rstrip('\n')
        if not line or line.startswith('#') or '\t' not in line:
            continue
        key, src = line.split('\t', 1)
        out.append((key, [p.strip() for p in src.split(';') if p.strip()]))
    return out


def screens_of(sources):
    """The screens the key's sources are on, in order, no duplicates."""
    seen = []
    for part in sources:
        f = part.rsplit(':', 1)[0]
        s = FILE_SCREEN.get(f, f[:-2] if f.endswith('.c') else f)
        if s not in seen:
            seen.append(s)
    return seen

def validate_value(key, val, lang, fonts):
    """The problems and the warnings for one translation, by check.py's
    rules and gen.py's format gate (the build's own).  Each is a
    (kind, message) tuple.  val None: the key is missing from the TSV."""
    probs, warns = [], []
    if val is None:
        return [('missing', 'no translation in the TSV: English shows')], warns
    if not val.strip():
        probs.append(('empty', 'the translation is empty'))
    if '\t' in val or '\n' in val:
        probs.append(('control', 'a tab or a newline in the value'))
    plural = key in check.PLURAL_KEYS
    forms = val.split(' | ') if plural else [val]
    if plural:
        for i, f in enumerate(forms):
            if i and '%s' not in check.phs(key) and '%d' in check.phs(key) \
                    and '%d' not in check.phs(f):
                probs.append(('plural', 'form %d has no %%d' % i))
            if len(forms) == 1 and '%d' in check.phs(key) \
                    and '%d' not in check.phs(f):
                probs.append(('plural', 'the single form has no %%d'))
            if lang in check.KEEP_NUMBER and '%d' not in check.phs(f):
                probs.append(('plural', 'form %d has no %%d: this language '
                            'uses the first form for more numbers than 1' % i))
            extra = [p for p in check.phs(f) if p not in check.phs(key)]
            if extra:
                probs.append(('placeholder', 'form %d has %s, which the key '
                              'has none of' % (i, ' '.join(extra))))
    elif check.phs(val) != check.phs(key):
        probs.append(('placeholder', 'placeholders %s, the key has %s' % (
            ' '.join(check.phs(val)) or 'none',
            ' '.join(check.phs(key)) or 'none')))
    msgs = []
    if not gen.forms_ok(key, forms, LANG_RULE[lang], msgs.append):
        probs.append(('format', 'the build would leave it out: %s'
                      % '; '.join(msgs)))
    if val == key and len(key) > 15 and ' ' in key:
        warns.append(('same', 'same as English: the key shows anyway'))
    lost = sorted({c for c in val if not check.has_glyph(fonts, ord(c))})
    if lost:
        probs.append(('glyph', 'no glyph for %s: it would show as "?"'
                      % ''.join(lost)))
    # check.py's width warnings.  A plural key is drawn one form at a
    # time, so the width that matters is the widest form, not the whole
    # "a | b" string; check.width() and the size/limit rules are check.py's.
    probe = max(forms, key=lambda f: check.width(fonts, 15, f) or 0)
    if re.fullmatch(r'[A-Z0-9 ./+_-]+', key):
        w = check.width(fonts, check.HINT_SIZE, probe)
        if w is not None and w > check.HINT_MAX:
            warns.append(('long', '%d px at %d (hint)' % (w, check.HINT_SIZE)))
    elif len(key) <= 40:
        w = check.width(fonts, 20, probe)
        if w is not None and w > 440:
            warns.append(('long', '%d px at 20 (short label)' % w))
    elif ' ' not in probe and not any(ord(c) >= 0x2E80 for c in probe):
        w = check.width(fonts, 15, probe)
        if w is not None and w > 600:
            warns.append(('long', '%d px at 15 (long word)' % w))
    return probs, warns


def width_row(key, val, lang, fonts):
    """(px, limit, size, kind) for the width column: the widest plural
    form is what the screen draws.  None when there is no value."""
    if val is None:
        return None
    forms = val.split(' | ') if key in check.PLURAL_KEYS else [val]
    widest = max(forms, key=lambda f: check.width(fonts, 15, f) or 0)
    if re.fullmatch(r'[A-Z0-9 ./+_-]+', key):
        size, limit, kind = check.HINT_SIZE, check.HINT_MAX, 'hint'
    elif len(key) <= 40:
        size, limit, kind = 20, 440, 'short label'
    elif ' ' not in widest and not any(ord(c) >= 0x2E80 for c in widest):
        size, limit, kind = 15, 600, 'long word'
    else:
        size, limit, kind = 15, None, 'wraps'
    return check.width(fonts, size, widest), limit, size, kind

def read_p6(data):
    """(w, h, maxval, rgb) of a P6 PPM; comments in the header allowed."""
    pos = [0]

    def ws():
        return data[pos[0]:pos[0] + 1] in (b' ', b'\t', b'\r', b'\n')

    def tok():
        while pos[0] < len(data) and ws():
            pos[0] += 1
        if data[pos[0]:pos[0] + 1] == b'#':
            while pos[0] < len(data) and data[pos[0]:pos[0] + 1] \
                    not in (b'\r', b'\n'):
                pos[0] += 1
            return tok()
        s = pos[0]
        while pos[0] < len(data) and not ws():
            pos[0] += 1
        return data[s:pos[0]]

    if tok() != b'P6':
        raise ValueError('not a P6 PPM')
    w, h, maxv = int(tok()), int(tok()), int(tok())
    pos[0] += 1                      # the one whitespace after maxval
    return w, h, maxv, data[pos[0]:pos[0] + w * h * 3]


def png_bytes(w, h, rgb):
    def chunk(tag, d):
        c = tag + d
        return struct.pack('>I', len(d)) + c + \
            struct.pack('>I', zlib.crc32(c) & 0xffffffff)
    raw = bytearray()
    for y in range(h):
        raw.append(0)                # filter: none
        raw += rgb[y * w * 3:(y + 1) * w * 3]
    return (b'\x89PNG\r\n\x1a\n'
            + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0))
            + chunk(b'IDAT', zlib.compress(bytes(raw), 6))
            + chunk(b'IEND', b''))


def img_uri(path):
    """A PNG data URI: the file as it is, a P6 PPM encoded with zlib."""
    data = open(path, 'rb').read()
    if data[:8] == b'\x89PNG\r\n\x1a\n':
        return 'data:image/png;base64,' + base64.b64encode(data).decode()
    w, h, maxv, rgb = read_p6(data)
    if maxv != 255:
        rgb = bytes(min(255, v * 255 // maxv) for v in rgb)
    return 'data:image/png;base64,' + base64.b64encode(
        png_bytes(w, h, rgb)).decode()


def en_candidates(screen):
    """The English counterpart names of one LG screen, best first."""
    yield 'L-%s.png' % screen
    yield 'L-%s.ppm' % screen
    yield 'LG-%s-en.png' % screen
    yield 'LG-%s-en.ppm' % screen
    m = re.fullmatch(r'(.+)-(\d+)', screen)
    if m:                            # LG-names-ja-1 <-> LG-names-en-1
        yield 'LG-%s-en-%s.png' % (m.group(1), m.group(2))
        yield 'LG-%s-en-%s.ppm' % (m.group(1), m.group(2))


# The tests' shot families that carry a language and an English
# counterpart: LG-<lang>-<screen> (the main one), LG-names-<lang>-<n>
# and LG-boot-<lang>.  The others (LG-desc-*, LG-switch-*, LG-reset-*)
# are about the language switch itself, not one language's screens.
SHOT_FAMILIES = {'names', 'boot'}


def shot_screen(fn, lang):
    """The screen a shot file shows in LANG, or None when it is not one
    of the language's screens.  LG-<lang>-<screen...> and, for the two
    families above, LG-<family>-<lang>-<suffix>: the screen name is what
    is left, the English counterpart found by en_candidates()."""
    stem = fn[:-4]
    if not stem.startswith('LG-'):
        return None
    toks = stem[3:].split('-')
    lt = lang.split('-')
    n = len(lt)
    if toks[:n] == lt and len(toks) > n:            # LG-<lang>-<screen>
        return '-'.join(toks[n:])
    if toks[0] in SHOT_FAMILIES and len(toks) >= n + 1 \
            and toks[1:1 + n] == lt:                # LG-<family>-<lang>[-<n>]
        rest = toks[1 + n:]
        return toks[0] if not rest else toks[0] + '-' + '-'.join(rest)
    return None


def find_shots(shots_dir, lang):
    """[(screen, target path, english path or None)] for the language's
    shots, in name order; the PNG when both a PNG and a PPM exist."""
    out = []
    for fn in sorted(os.listdir(shots_dir)):
        if not fn.endswith(('.png', '.ppm')):
            continue
        screen = shot_screen(fn, lang)
        if screen is None:
            continue
        tgt = os.path.join(shots_dir, fn)
        other = tgt[:-4] + ('.ppm' if fn.endswith('.png') else '.png')
        if os.path.exists(other):
            tgt = other              # embed the PNG, not the PPM
        en = None
        for cand in en_candidates(screen):
            p = os.path.join(shots_dir, cand)
            if os.path.exists(p):
                en = p
                break
        out.append((screen, tgt, en))
    return out

FORM_NAMES = {'ONE': ('one', 'other'), 'ZERO_ONE': ('zero or one', 'other'),
              'SLAVIC': ('one', 'few', 'many'), 'NONE': ('text',)}

CSS = """
:root { color-scheme: light dark; }
body { font: 14px/1.45 system-ui, sans-serif; margin: 0; padding: 0 16px 48px;
       background: Canvas; color: CanvasText; }
header { padding: 18px 0 6px; }
h1 { font-size: 20px; margin: 0 0 4px; }
h2 { font-size: 16px; margin: 28px 0 8px; }
.sub { color: GrayText; margin: 0; }
.banner { background: color-mix(in srgb, Orange 18%, Canvas); border: 1px solid
          Orange; border-radius: 6px; padding: 8px 12px; margin: 10px 0; }
#bar { position: sticky; top: 0; z-index: 2; display: flex; gap: 8px;
       align-items: center; flex-wrap: wrap; padding: 10px 0;
       background: Canvas; border-bottom: 1px solid GrayText; }
#q { flex: 1 1 260px; min-width: 200px; padding: 6px 10px; font: inherit;
     border: 1px solid GrayText; border-radius: 6px; background: Field;
     color: FieldText; }
#f { padding: 6px; font: inherit; border: 1px solid GrayText; border-radius: 6px;
     background: Field; color: FieldText; }
#count { color: GrayText; white-space: nowrap; }
button { padding: 6px 12px; font: inherit; border: 1px solid GrayText;
         border-radius: 6px; background: ButtonFace; color: ButtonText;
         cursor: pointer; }
button:hover { border-color: currentColor; }
.hint { color: GrayText; margin: 8px 0; }
.hint code { background: color-mix(in srgb, GrayText 15%, Canvas);
             padding: 1px 4px; border-radius: 4px; }
table { border-collapse: collapse; width: 100%; }
th, td { border-bottom: 1px solid color-mix(in srgb, GrayText 40%, Canvas);
         padding: 6px 8px; vertical-align: top; text-align: left; }
th { position: sticky; top: 52px; background: Canvas; font-size: 12px;
     text-transform: uppercase; letter-spacing: .04em; color: GrayText; }
tr.changed { background: color-mix(in srgb, Green 10%, Canvas); }
td.n { color: GrayText; }
td.key code { font-family: ui-monospace, Consolas, monospace; font-size: 13px;
              overflow-wrap: anywhere; }
.src { display: block; color: GrayText; font-size: 12px; margin-top: 2px;
       overflow-wrap: anywhere; }
.chip { display: inline-block; font-size: 11px; border: 1px solid GrayText;
        border-radius: 10px; padding: 0 8px; margin: 2px 2px 0 0;
        color: GrayText; white-space: nowrap; }
td.en, td.cur { max-width: 340px; overflow-wrap: anywhere; }
td.cur { color: GrayText; }
td.forms { font-size: 13px; }
.pf { white-space: nowrap; margin: 1px 0; }
.pf .tag { display: inline-block; min-width: 3.2em; color: GrayText;
           font-size: 11px; }
td.w { white-space: nowrap; font-size: 12px; }
.bar { display: inline-block; vertical-align: middle; width: 70px; height: 8px;
       border: 1px solid GrayText; border-radius: 4px; margin-right: 6px;
       overflow: hidden; }
.bar i { display: block; height: 100%; background: Green; }
.bar i.over { background: OrangeRed; }
.kind { display: block; color: GrayText; font-size: 11px; }
.chip.bad { border-color: OrangeRed; color: OrangeRed; cursor: help; }
.chip.warn { border-color: DarkOrange; color: DarkOrange; cursor: help; }
td.fix { min-width: 220px; }
.edit { min-height: 1.4em; min-width: 200px; border: 1px dashed GrayText;
        border-radius: 4px; padding: 3px 6px; outline: none;
        overflow-wrap: anywhere; white-space: pre-wrap; }
.edit:focus { border: 1px solid CornflowerBlue; border-style: solid; }
tr.changed .edit { border-color: Green; }
nav.shots { margin: 8px 0; }
nav.shots a { margin-right: 10px; }
section.shot { margin: 0 0 26px; }
section.shot h3 { font-size: 14px; margin: 10px 0 4px; }
section.shot h3 .file { color: GrayText; font-weight: normal; font-size: 12px; }
.pair { display: flex; gap: 12px; flex-wrap: wrap; }
figure { margin: 0; }
figcaption { font-size: 12px; color: GrayText; margin-bottom: 3px; }
.pair img { width: 320px; image-rendering: pixelated; border: 1px solid
            GrayText; border-radius: 4px; display: block; }
figure.none { width: 320px; }
figure.none .box { height: 180px; border: 1px dashed GrayText; border-radius: 4px;
                   display: flex; align-items: center; justify-content: center;
                   color: GrayText; font-size: 12px; }
footer { margin-top: 36px; color: GrayText; font-size: 12px; }
"""

JS = """
(function () {
  var LANG = document.currentScript.getAttribute('data-lang');
  var store = 'x7review-' + LANG;
  var rows = [].slice.call(document.querySelectorAll('#rows tr'));
  var fixes = {};
  try { fixes = JSON.parse(localStorage.getItem(store)) || {}; } catch (e) {}
  function save() {
    try { localStorage.setItem(store, JSON.stringify(fixes)); } catch (e) {}
  }
  function count() {
    var n = Object.keys(fixes).length;
    document.getElementById('count').textContent =
      rows.length + ' keys · ' + n + ' changed';
  }
  function apply() {
    var q = document.getElementById('q').value.toLowerCase();
    var f = document.getElementById('f').value, shown = 0;
    rows.forEach(function (tr) {
      var show = true;
      if (q) show = (tr.getAttribute('data-search') || '').indexOf(q) >= 0;
      if (show && f === 'flagged') show = !!tr.querySelector('.chip.bad');
      if (show && f === 'edited') show = tr.classList.contains('changed');
      if (show && f === 'plural') show = tr.getAttribute('data-plural') === '1';
      if (show && f === 'long') show = tr.getAttribute('data-long') === '1';
      if (show && f === 'same') show = tr.getAttribute('data-same') === '1';
      tr.style.display = show ? '' : 'none';
      if (show) shown++;
    });
    document.getElementById('shown').textContent = shown + ' shown';
  }
  rows.forEach(function (tr) {
    var ed = tr.querySelector('.edit'), key = tr.getAttribute('data-key');
    if (fixes[key] != null && fixes[key] !== tr.getAttribute('data-orig')) {
      ed.textContent = fixes[key];
    }
    tr.classList.toggle('changed', ed.textContent !== tr.getAttribute('data-orig'));
    ed.addEventListener('input', function () {
      var t = ed.textContent;
      var same = t === tr.getAttribute('data-orig');
      tr.classList.toggle('changed', !same);
      if (same) delete fixes[key]; else fixes[key] = t;
      save(); count();
    });
    ed.addEventListener('paste', function (e) {
      e.preventDefault();
      var t = (e.clipboardData || window.clipboardData).getData('text');
      document.execCommand('insertText', false, t);
    });
  });
  document.getElementById('dl').addEventListener('click', function () {
    var out = [];
    rows.forEach(function (tr) {
      var key = tr.getAttribute('data-key');
      if (fixes[key] != null) out.push(key + '\\t' + fixes[key]);
    });
    var blob = new Blob([out.join('\\n') + (out.length ? '\\n' : '')],
                        { type: 'text/tab-separated-values;charset=utf-8' });
    var a = document.createElement('a');
    a.href = URL.createObjectURL(blob);
    a.download = 'corrections-' + LANG + '.tsv';
    document.body.appendChild(a);
    a.click();
    setTimeout(function () { URL.revokeObjectURL(a.href); a.remove(); }, 0);
  });
  document.getElementById('q').addEventListener('input', apply);
  document.getElementById('f').addEventListener('change', apply);
  count(); apply();
})();
"""

def width_cell(key, val, lang, fonts):
    """The width cell: a bar against the space the string has, in px."""
    row = width_row(key, val, lang, fonts)
    if row is None or row[0] is None:
        return '<td class=w>&mdash;</td>'
    px, limit, size, kind = row
    if limit:
        pct = min(100, px * 100 // limit)
        over = px > limit
        note = '%d / %d px' % (px, limit)
    else:
        pct = min(100, px * 100 // 640)
        over = False
        note = '%d px' % px
    return ('<td class=w><span class=bar><i class="%s" style="width:%d%%">'
            '</i></span>%s<span class=kind>%s · %d px font</span></td>'
            % ('over' if over else '', pct, note, esc(kind), size))


def forms_cell(key, en_val, val, lang):
    """The plural forms side by side: the English ones, then this
    language's, each labelled."""
    if key not in check.PLURAL_KEYS:
        return '<td class=forms>&mdash;</td>'
    en_rule = 'ONE'
    lv_rule = LANG_RULE[lang]
    out = []
    for tag, v, rule in (('en', en_val, en_rule), (lang, val, lv_rule)):
        names = FORM_NAMES[rule]
        for i, f in enumerate((v or '').split(' | ')):
            nm = names[i] if i < len(names) else str(i + 1)
            out.append('<div class=pf><span class=tag>%s&middot;%s</span>%s'
                       '</div>' % (esc(tag), esc(nm), esc(f)))
    if val is None:
        out.append('<div class=pf><span class=tag>%s</span>(missing)'
                   % esc(lang))
    return '<td class=forms>%s</td>' % ''.join(out)


def flags_cell(probs, warns):
    chips = []
    for kind, msg in probs:
        chips.append('<span class="chip bad" title="%s">%s</span>'
                     % (esc(msg), esc(kind)))
    for kind, msg in warns:
        chips.append('<span class="chip warn" title="%s">%s</span>'
                     % (esc(msg), esc(kind)))
    return '<td class=fl>%s</td>' % ''.join(chips)


def render_row(i, key, sources, en_val, val, lang, fonts):
    """One table row.  The fix field starts at the current value; the
    row is 'changed' when the reviewer edits it away."""
    plural = key in check.PLURAL_KEYS
    probs, warns = validate_value(key, val, lang, fonts)
    search = '\n'.join([key, en_val or '', val or '']
                       + [m for _k, m in probs + warns]).lower()
    src = ' &middot; '.join(esc(s) for s in sources)
    screens = ''.join('<span class=chip>%s</span>' % esc(s)
                      for s in screens_of(sources))
    cur = val if val is not None else '(missing)'
    return (
        '<tr data-key="%s" data-orig="%s" data-search="%s" data-plural="%d"'
        ' data-long="%d" data-same="%d">'
        '<td class=n>%d</td>'
        '<td class=key><code>%s</code><span class=src>%s</span>%s</td>'
        '<td class=en>%s</td>'
        '<td class=cur>%s</td>'
        '%s%s%s'
        '<td class=fix><div class=edit contenteditable="true"'
        ' spellcheck="false">%s</div></td></tr>'
        % (esc(key), esc(val or ''), esc(search), int(plural),
           int(any(k == 'long' for k, _m in warns)),
           int(any(k == 'same' for k, _m in warns)),
           i + 1, esc(key), src, screens,
           esc(en_val or ''), esc(cur),
           forms_cell(key, en_val, val, lang),
           width_cell(key, val, lang, fonts),
           flags_cell(probs, warns),
           esc(val or '')))


def generate(lang, out_dir, shots_dir=None):
    """The review page for LANG; returns the path written."""
    if lang not in check.LANGS:
        sys.exit('error: %s is not one of the draft languages (%s); '
                 'English is the source, not a draft'
                 % (lang, ', '.join(check.LANGS)))
    strings_path = check.STRINGS
    sources = read_sources(strings_path)
    keys = [k for k, _s in sources]
    en_vals, _ = check.read_lang(os.path.join(check.I18N, 'en.tsv'))
    tsv = os.path.join(check.I18N, lang + '.tsv')
    if not os.path.exists(tsv):
        sys.exit('error: no %s' % tsv)
    vals, dups = check.read_lang(tsv)
    check.LANG[0] = lang                    # ja: the JP shapes first
    fonts = check.parse_font(check.FONT_H)
    banners = []
    if dups:
        banners.append('%s.tsv has duplicate keys: %s'
                       % (lang, ', '.join(sorted(set(dups)))))
    extra = sorted(k for k in vals if k not in en_vals)
    if extra:
        banners.append('%s.tsv has %d key(s) strings.tsv does not have: %s'
                       % (lang, len(extra), ', '.join(extra[:8])
                          + (' …' if len(extra) > 8 else '')))
    n_flag = sum(1 for k in keys
                 if validate_value(k, vals.get(k), lang, fonts)[0])
    parts = []
    a = parts.append
    a('<!doctype html>\n<html lang="%s">\n<head>\n<meta charset="utf-8">\n'
      '<meta name="viewport" content="width=device-width, initial-scale=1">\n'
      '<title>Review %s &mdash; X7Game</title>\n<style>%s</style>\n</head>\n'
      '<body>\n' % (esc(lang), esc(lang), CSS))
    a('<header>\n<h1>Review: %s (%s)</h1>\n' % (esc(LANG_NAME.get(lang, lang)),
                                               esc(lang)))
    a('<p class=sub>%d keys, %d flagged &middot; %s against en.tsv &middot; '
      'generated %s by tools/i18n/review.py &middot; this file works '
      'offline: nothing is fetched, your fixes stay in this browser until '
      'you download them.</p>\n'
      % (len(keys), n_flag, esc(tsv), datetime.date.today().isoformat()))
    for b in banners:
        a('<div class=banner>%s</div>\n' % esc(b))
    a('</header>\n')
    a('<div id=bar>\n<input id=q type=search placeholder="search key, '
      'English, translation, flag …" autocomplete="off">\n'
      '<select id=f><option value=all>all rows</option>'
      '<option value=flagged>flagged only</option>'
      '<option value=edited>my edits only</option>'
      '<option value=plural>plural keys</option>'
      '<option value=long>too long</option>'
      '<option value=same>same as English</option></select>\n'
      '<span id=count></span> <span id=shown></span>\n'
      '<button id=dl type=button>Download my corrections</button>\n</div>\n')
    a('<p class=hint>Type your fix in the last column (it starts at the '
      'current value &mdash; change what is wrong).  Changed rows turn '
      'green and survive a reload.  &ldquo;Download my corrections&rdquo; '
      'saves <code>corrections-%s.tsv</code> (key TAB new text, only the '
      'changed rows); send it to the maintainer, who merges it with '
      '<code>python3 tools/i18n/review.py --merge %s corrections-%s.tsv'
      '</code>.</p>\n' % (esc(lang), esc(lang), esc(lang)))
    a('<table>\n<thead><tr><th>#</th><th>key &amp; where it is used</th>'
      '<th>English</th><th>current</th><th>plural forms</th><th>width</th>'
      '<th>flags</th><th>suggested fix</th></tr></thead>\n<tbody id=rows>\n')
    for i, (key, srcs) in enumerate(sources):
        a(render_row(i, key, srcs, en_vals.get(key, key), vals.get(key),
                     lang, fonts))
        a('\n')
    a('</tbody>\n</table>\n')
    if shots_dir:
        parts.extend(gallery(lang, shots_dir))
    a('<footer>Regenerate with <code>python3 tools/i18n/review.py %s'
      '</code>.  Widths are measured with the frontend&rsquo;s own font '
      'advances (check.py); the flags are check.py&rsquo;s rules plus the '
      'build&rsquo;s format gate (gen.py).</footer>\n' % esc(lang))
    a('<script data-lang="%s">%s</script>\n</body>\n</html>\n'
      % (esc(lang), JS))
    os.makedirs(out_dir, exist_ok=True)
    path = os.path.join(out_dir, 'review-%s.html' % lang)
    tmp = path + '.tmp'
    with open(tmp, 'w', encoding='utf-8', newline='\n') as f:
        f.write(''.join(parts))
    os.replace(tmp, path)
    return path

def gallery(lang, shots_dir):
    """The screenshots section: the language's shots next to the English
    ones, per screen.  Embedded as data URIs, so the page stays one file."""
    shots = find_shots(shots_dir, lang)
    out = ['<h2 id=shots>Screenshots</h2>\n']
    if not shots:
        have = set()
        pat = re.compile(r'^LG-(%s)-' % '|'.join(check.LANGS))
        for fn in os.listdir(shots_dir):
            m = pat.match(fn)
            if m:
                have.add(m.group(1))
        out.append('<p class=hint>No screenshots for %s in %s%s</p>\n'
                   % (esc(lang), esc(shots_dir),
                      (' (the tests shot %s)' % ', '.join(sorted(have))
                       if have else '')))
        return out
    out.append('<p class=hint>%d screens from the tests&rsquo; snapshots '
               '(<code>%s</code>), each next to the English one.  The '
               'screen names are the tests&rsquo; tour steps.</p>\n'
               % (len(shots), esc(shots_dir)))
    out.append('<nav class=shots>jump to: ')
    ids = []
    for screen, _tgt, _en in shots:
        sid = 'shot-' + re.sub(r'[^A-Za-z0-9]+', '-', screen)
        ids.append((screen, sid))
        out.append('<a href="#%s">%s</a>' % (sid, esc(
            SCREEN_LABELS.get(screen, screen))))
    out.append('</nav>\n')
    for (screen, tgt, en), (_s2, sid) in zip(shots, ids):
        out.append('<section class=shot id="%s">\n<h3>%s <span class=file>'
                   '%s</span></h3>\n<div class=pair>\n'
                   % (sid, esc(SCREEN_LABELS.get(screen, screen)),
                      esc(os.path.basename(tgt))))
        out.append('<figure><figcaption>%s</figcaption><img loading="lazy" '
                   'alt="%s: %s" src="%s"></figure>\n'
                   % (esc(lang), esc(lang), esc(screen), img_uri(tgt)))
        if en:
            out.append('<figure><figcaption>English (%s)</figcaption>'
                       '<img loading="lazy" alt="English: %s" src="%s">'
                       '</figure>\n' % (esc(os.path.basename(en)),
                                        esc(screen), img_uri(en)))
        else:
            out.append('<figure class=none><figcaption>English</figcaption>'
                       '<div class=box>no English shot for this screen'
                       '</div></figure>\n')
        out.append('</div>\n</section>\n')
    return out


def read_corr(path):
    """[(key, value, line no)] of a corrections file; comments and blank
    lines skipped, malformed rows are (None, text, no)."""
    out = []
    for no, line in enumerate(open(path, encoding='utf-8-sig'), 1):
        line = line.rstrip('\n').rstrip('\r')
        if not line or line.startswith('#'):
            continue
        if '\t' not in line:
            out.append((None, line, no))
            continue
        key, val = line.split('\t', 1)
        out.append((key, val, no))
    return out


def merge(lang, corr_path, into, dry):
    """Apply a corrections file to the language's TSV: keep its order and
    comments, validate every value first, refuse the bad rows."""
    if lang not in check.LANGS:
        sys.exit('error: %s is not one of the draft languages (%s)'
                 % (lang, ', '.join(check.LANGS)))
    target = into or os.path.join(check.I18N, lang + '.tsv')
    if not os.path.exists(target):
        sys.exit('error: no %s' % target)
    if not os.path.exists(corr_path):
        sys.exit('error: no %s' % corr_path)
    check.LANG[0] = lang
    fonts = check.parse_font(check.FONT_H)
    known = set(check.read_strings(check.STRINGS))
    lines = open(target, encoding='utf-8').read().split('\n')
    if lines and lines[-1] == '':
        lines.pop()                        # the file ends with a newline
    where = {}                              # key -> [line index, ...]
    for i, line in enumerate(lines):
        if line and not line.startswith('#') and '\t' in line:
            where.setdefault(line.split('\t', 1)[0], []).append(i)
    corr = read_corr(corr_path)
    applied, refused, warns = [], [], []
    for key, val, no in corr:
        if key is None:
            refused.append((no, val, 'no TAB in the row: it must be '
                            '"key<TAB>new text"'))
            continue
        if key not in known:
            refused.append((no, key, 'no such key in strings.tsv: the '
                            'review page cannot offer it'))
            continue
        idx = where.get(key)
        if not idx:
            refused.append((no, key, 'no such key in %s'
                            % os.path.basename(target)))
            continue
        probs, mw = validate_value(key, val, lang, fonts)
        for kind, msg in mw:
            warns.append((no, key, msg))
        if probs:
            refused.append((no, key, '; '.join(m for _k, m in probs)))
            continue
        old = lines[idx[0]].split('\t', 1)[1]
        for i in idx:
            k0, _v0 = lines[i].split('\t', 1)
            lines[i] = k0 + '\t' + val
        applied.append((no, key, old, val, len(idx)))
    print('%s: %d applied, %d refused, %d warnings (%s)'
          % (lang, len(applied), len(refused), len(warns),
             'dry run, nothing written' if dry else target))
    for no, key, old, val, n in applied:
        print('  line %d  %s: %r -> %r%s' % (no, key, old, val,
              '  (%d rows replaced)' % n if n > 1 else ''))
    for no, key, msg in warns:
        print('  warn  line %d  %s: %s' % (no, key, msg))
    for no, key, msg in refused:
        print('  ERROR line %d  %s: %s' % (no, key, msg))
    if dry:
        print('dry run: %s untouched' % target)
    elif applied:
        tmp = target + '.tmp'
        with open(tmp, 'w', encoding='utf-8', newline='\n') as f:
            f.write('\n'.join(lines) + '\n')
        os.replace(tmp, target)
        print('merged %d row(s) into %s' % (len(applied), target))
    elif not refused:
        print('no corrections applied')
    if refused:
        print('the %d refused row(s) are not applied; fix them and run '
              'again' % len(refused))
        return 1
    if applied:
        print('now run the checks:')
        print('  python3 tools/i18n/check.py --lang %s' % lang)
        print('  python3 tools/i18n/gen.py assets/i18n <where the build '
              'puts i18n.h> --check')
    return 0


def main(argv):
    ap = argparse.ArgumentParser(
        description='the translation review kit: an HTML review page per '
                    'language, and a safe merge of the corrections')
    ap.add_argument('lang', help='the language: %s' % ', '.join(check.LANGS))
    ap.add_argument('corrections', nargs='?',
                    help='the corrections TSV (with --merge)')
    ap.add_argument('--merge', action='store_true',
                    help='apply CORRECTIONS to the TSV instead of '
                         'generating a page')
    ap.add_argument('--into', metavar='FILE',
                    help='merge into FILE instead of assets/i18n/LANG.tsv '
                         '(e.g. a copy)')
    ap.add_argument('--dry-run', action='store_true',
                    help='validate and report, write nothing')
    ap.add_argument('--out', metavar='DIR',
                    help='where the review page goes (default: review/)')
    ap.add_argument('--shots', metavar='DIR',
                    help='a directory of the tests\' LG-* screenshots to '
                         'embed next to the English ones')
    a = ap.parse_args(argv)
    if a.merge:
        if not a.corrections:
            ap.error('--merge needs the corrections file')
        if a.shots or a.out:
            ap.error('--merge takes --into and --dry-run only')
        return merge(a.lang, a.corrections, a.into, a.dry_run)
    if a.corrections:
        ap.error('unexpected argument: %s (did you mean --merge?)'
                 % a.corrections)
    if a.shots and not os.path.isdir(a.shots):
        ap.error('--shots: no directory %s' % a.shots)
    out = a.out or os.path.join(ROOT, 'review')
    path = generate(a.lang, out, a.shots)
    print('wrote %s' % path)
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""
check.py - validate the translation drafts against the extracted strings.

    python3 tools/i18n/check.py [--lang DIR] [--src DIR]

Checks every assets/i18n/<lang>.tsv against assets/i18n/strings.tsv:

  * unknown keys, duplicate keys, missing keys;
  * printf placeholders: the same argument types in the same order (a
    plural form that serves one number alone may omit a trailing %d,
    as in "1 game");
  * control characters (tab/newline) and empty translations;
  * line width, measured with the advances the frontend draws with:
    br2-external/package/x7-frontend/src/font_roboto.h (Latin-1 and its
    Cyrillic table) and assets/i18n/fonts/*.x7f (Chinese, Japanese; the
    Japanese UI looks in the JP table first; Arabic shaped as the frontend
    shapes it, tools/i18n/arabic.py): an all-caps hint over 150 px
    at size 15 (hints.h's HINT_TEXT), a short label over 440 px at size
    20, or a long word over 600 px at size 15 is reported;
  * plurals: every key of en.tsv has its rule's full set of forms
    ("1 game | %d games", one | few | many, six for Arabic, one for a
    language with no plural); only a form that serves one number alone
    may drop a trailing %d, so too few forms or a dropped %d elsewhere
    is an error;
  * direction: Arabic text whose first strong character would be Latin
    (a Latin word, or a %s that may be a game name) must start with RLM,
    else the line reads left to right;
  * glyphs: a character that neither Roboto nor a CJK table has at every
    UI size is an error (it would show as '?'): add it to mkfont.py's
    EXTRA_CPS or re-bake the .x7f tables (docs/I18N.md).

Exit status: 1 when there is an error, else 0.  Width problems and
untranslated values are warnings, not errors.
"""
import argparse
import glob
import os
import re
import struct
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
I18N = os.path.join(ROOT, 'assets', 'i18n')
STRINGS = os.path.join(I18N, 'strings.tsv')
FONT_H = os.path.join(ROOT, 'br2-external', 'package', 'x7-frontend',
                      'src', 'font_roboto.h')
LANGS = ['pt-BR', 'zh-CN', 'ru', 'de', 'it', 'fr', 'es', 'ja', 'ar',
         'id', 'tl', 'vi', 'th', 'cnr', 'uk']
CJK_FONTS = [os.path.join(I18N, 'fonts', f)
             for f in ('NotoSansSC.x7f', 'NotoSansJP.x7f')]
ARABIC_FONT = os.path.join(I18N, 'fonts', 'NotoSansArabic.x7f')
THAI_FONT = os.path.join(I18N, 'fonts', 'NotoSansThai.x7f')
# the hint row: its text size (hints.h HINT_TEXT) and the widest a hint
# label should get (review.py uses the same two)
HINT_SIZE, HINT_MAX = 15, 150
# every form written out: zero, one, two, few, many, other
RULE_FORMS = {'ONE': 2, 'ZERO_ONE': 2, 'SLAVIC': 3, 'NONE': 1, 'ARABIC': 6}
# only a form that serves one number alone may write it in words,
# dropping the last %d ("1 game", Arabic's zero, one and two); gen.py
# uses the same rule so the two tools accept exactly the same forms
ONE_NUMBER_FORMS = {'ONE': {0}, 'ARABIC': {0, 1, 2}}

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import arabic  # noqa: E402
import gen  # noqa: E402  (args_of: accept exactly what gen.py accepts)

# each language's plural rule (i18n.c's enum; gen.py's LANGS)
RULES = {lid: rule for lid, _name, rule in gen.LANGS}


def plural_keys():
    """The keys the C code passes to i18n_ntr(): those of en.tsv. A value
    may hold several forms separated by " | " (one | few | many); the
    one-form may leave out the %d where it only serves 1 ("1 game")."""
    path = os.path.join(I18N, 'en.tsv')
    out = set()
    for line in open(path, encoding='utf-8'):
        if line.startswith('#') or '\t' not in line:
            continue
        out.add(line.split('\t', 1)[0])
    return out


PLURAL_KEYS = plural_keys()
# Placeholders, %% excluded.
PH = re.compile(r'%(?:%|[-+ #0-9.*]*[diouxXeEfgGcs])')


def read_strings(path):
    keys = []
    for ln, line in enumerate(open(path, encoding='utf-8'), 1):
        line = line.rstrip('\n')
        if not line or line.startswith('#'):
            continue
        key = line.split('\t', 1)[0]
        keys.append(key)
    return keys


def read_lang(path):
    out, dup = {}, []
    for line in open(path, encoding='utf-8-sig'):
        line = line.rstrip('\n')
        if not line or line.startswith('#'):
            continue
        if '\t' not in line:
            continue
        key, val = line.split('\t', 1)
        if key in out:
            dup.append(key)
        out[key] = val
    return out, dup


def phs(s):
    return sorted(m.group(0) for m in PH.finditer(s) if m.group(0) != '%%')


def parse_font(path):
    """size -> {code point: advance (1/64 px)}: Roboto's Latin-1 tables
    and their sparse Cyrillic ones."""
    fonts = {}
    blocks = []         # [size, advances, cps]
    in_cps = False
    for line in open(path, encoding='utf-8'):
        m = re.match(r'/\* size (\d+):', line)
        if m:
            blocks.append([int(m.group(1)), [], []])
            continue
        if re.match(r'static const uint16_t x7_roboto\d+x_cps', line):
            in_cps = True
            continue
        if in_cps:
            if line.startswith('}'):
                in_cps = False
            else:
                blocks[-1][2] += [int(v, 16) for v in
                                  re.findall(r'0x([0-9A-F]+)', line)]
            continue
        m = re.match(r'\s*\{ \d+, \d+, \d+, -?\d+, -?\d+, (\d+) \},', line)
        if m and blocks:
            blocks[-1][1].append(int(m.group(1)))
    for size, advs, cps in blocks:
        t = fonts.setdefault(size, {})
        if cps:
            t.update(zip(cps, advs))
        else:
            t.update((32 + i, a) for i, a in enumerate(advs))
    return fonts


def parse_x7f(path):
    """size -> {code point: advance} of a CJK table, {} without it."""
    out = {}
    try:
        data = open(path, 'rb').read()
    except OSError:
        return out
    if data[:4] != b'X7F1':
        return out
    n = struct.unpack_from('<H', data, 4)[0]
    for i in range(n):
        size, _, _, _, cnt, co, go, _, _ = struct.unpack_from(
            '<BBBBIIIII', data, 8 + 24 * i)
        cps = struct.unpack_from('<%dI' % cnt, data, co)
        t = out.setdefault(size, {})
        for j, cp in enumerate(cps):
            t[cp] = struct.unpack_from('<H', data, go + 12 * j + 8)[0]
    return out


CJK = [parse_x7f(p) for p in CJK_FONTS]
ARABIC = parse_x7f(ARABIC_FONT)
THAI = parse_x7f(THAI_FONT)
LANG = ['']        # the language measured (Japanese: JP shapes first)


def is_arabic(cp):
    """the Arabic table's code points (cjkfont.c's arabic_cp())"""
    return 0x0600 <= cp <= 0x08FF or 0xFB50 <= cp <= 0xFDFF or \
        0xFE70 <= cp <= 0xFEFF


def drawn(text):
    """The code points the frontend draws for text: Arabic is shaped
    (contextual forms, lam-alef, the marks and RLM not drawn), as gfx.c
    does for any text with a right-to-left character or in an Arabic UI.
    The order does not change a width."""
    if LANG[0] == 'ar' or any(arabic.bidi_class(ord(c)) in ('R', 'AL')
                              for c in text):
        return [d for d, _ in arabic.shape(text) if d]
    return [ord(c) for c in text]


def width(fonts, size, text):
    """Width in px as the frontend draws it ('?' for a code point that no
    table has, as on the screen); None when the size is not baked."""
    adv = fonts.get(size)
    if not adv:
        return None
    order = CJK[::-1] if LANG[0] == 'ja' else CJK
    pen = 0
    for cp in drawn(text):
        a = adv.get(cp)
        for t in ([ARABIC] if is_arabic(cp) else
                  [THAI] if is_thai(cp) else order):
            if a is None:
                a = t.get(size, {}).get(cp)
        pen += a if a is not None else adv[ord('?')]
    return (pen + 32) >> 6


def is_thai(cp):
    """the Thai table's code points (cjkfont.c's thai_cp())"""
    return 0x0E00 <= cp <= 0x0E7F


def has_glyph(fonts, cp):
    """cp is drawn at every UI size (12-24 px) by Roboto or a CJK table
    (an Arabic or a Thai code point: by its own table alone)"""
    tables = [ARABIC] if is_arabic(cp) else \
             [THAI] if is_thai(cp) else CJK
    for size in (12, 15, 16, 20, 24):
        if cp not in fonts.get(size, {}) and \
                not any(cp in t.get(size, {}) for t in tables):
            return False
    return True


def check_lang(lang, keys, fonts):
    path = os.path.join(I18N, lang + '.tsv')
    if not os.path.exists(path):
        print('%s: MISSING FILE' % lang)
        return 1, 0
    vals, dup = read_lang(path)
    LANG[0] = lang
    errors = []
    warns = []
    for d in dup:
        errors.append('duplicate key: %s' % d)
    for k in keys:
        if k not in vals:
            errors.append('missing: %s' % k)
    for k in vals:
        if k not in keys:
            errors.append('unknown key: %s' % k)
    widest = (0, '')
    for k in keys:
        v = vals.get(k)
        if v is None:
            continue
        if not v.strip():
            errors.append('empty: %s' % k)
        if '\t' in v or '\n' in v:
            errors.append('control char: %s' % k)
        forms = v.split(' | ') if k in PLURAL_KEYS else [v]
        if k in PLURAL_KEYS:
            rule = RULES.get(lang, 'ONE')
            want_forms = RULE_FORMS[rule]
            if len(forms) != want_forms:
                errors.append('%d plural forms, %s has %d: %s'
                              % (len(forms), lang, want_forms, k))
            try:
                want = gen.args_of(k)
            except ValueError as e:
                errors.append('the key is no plain format (%s): %s' % (e, k))
                want = None
            for i, f in enumerate(forms):
                try:
                    got = gen.args_of(f)
                except ValueError as e:
                    errors.append('%s: %s' % (e, k))
                    continue
                if want is None or got == want:
                    continue
                # only a form serving one number alone may drop the
                # last %d; the other arguments are still its own
                if i in ONE_NUMBER_FORMS.get(rule, ()) and \
                        len(forms) > 1 and want and want[-1] == 'int' and \
                        got == want[:-1]:
                    continue
                errors.append('arguments %s != %s: %s' % (got, want, k))
        else:
            if phs(v) != phs(k):
                errors.append('placeholders %s != %s: %s' %
                              (phs(v), phs(k), k))
        if v == k and len(v) > 15 and ' ' in v:
            warns.append('same as English: %s' % k)
        lost = sorted({chr(c) for c in drawn(v) if not has_glyph(fonts, c)})
        if lost:
            errors.append('no glyph for %s: %s' % (''.join(lost), k))
        if lang in arabic.RTL_LANGS and any(is_arabic(ord(c)) for c in v) \
                and arabic.first_strong(PH.sub(
                    lambda m: 'A' if m.group(0)[-1] == 's' else '0', v)) != 1:
            # Arabic text that starts with a Latin word or a %s (a game
            # name ...) would read left to right: start it with RLM
            errors.append('reads left to right (start it with RLM): %s' % k)
        # Width: only the shapes that do not wrap or fit are checked, each
        # plural form on its own (one of them is drawn).
        def wmax(size):
            ws = [width(fonts, size, f) for f in forms]
            return None if None in ws else max(ws)
        if re.fullmatch(r'[A-Z0-9 ./+_-]+', k):
            # the hint row's text size (hints.h HINT_TEXT); a label of
            # more than ~150 px pushes the groups on its left off the row
            w = wmax(HINT_SIZE)
            if w is not None and w > HINT_MAX:
                warns.append('%d px at %d (hint): %s' % (w, HINT_SIZE, v))
        elif len(k) <= 40:
            w = wmax(20)
            if w is not None and w > 440:
                warns.append('%d px at 20 (short label): %s' % (w, v))
        elif ' ' not in v and not any(ord(c) >= 0x2E80 for c in v):
            # (CJK text breaks between its characters: no long word)
            w = wmax(15)
            if w is not None and w > 600:
                warns.append('%d px at 15 (long word): %s' % (w, v))
        w20 = wmax(20)
        if w20 is not None and w20 > widest[0]:
            widest = (w20, v)
    print('%-6s %3d keys, %3d errors, %3d warnings; widest %d px: %r'
          % (lang, len(vals), len(errors), len(warns), widest[0],
             widest[1][:40]))
    for e in errors:
        print('  ERROR %s' % e)
    for w in warns:
        print('  warn  %s' % w)
    return len(errors), len(warns)


# What goes into the in-game menu's toast: say() of ingame.c, its msg for
# one, and the notice launch*.c (every part of it) hands it
SRC = os.path.join(ROOT, 'br2-external', 'package', 'x7-frontend', 'src')
TOAST_CALLS = {
    'ingame.c': r'\bsay\(&?m,|snprintf\(msg, sizeof\(msg\),|->notice\s*=',
    'launch*.c': r'(?:->|\.)notice\s*=',
}
TOAST_T = re.compile(r'\bT\(\s*((?:"(?:[^"\\]|\\.)*"\s*)+)\)')


def check_toasts(langs):
    """The in-game toast is a fixed buffer: a translation that does not fit
    is cut, maybe in the middle of a character. -> the number of errors"""
    keys, size = set(), 0
    for name, call in TOAST_CALLS.items():
        src = ''
        for path in sorted(glob.glob(os.path.join(SRC, name))):
            with open(path, encoding='utf-8') as f:
                src += f.read()
        if name == 'ingame.c':
            size = min(int(n) for n in re.findall(
                r'\bchar (?:toast|line\[48\], msg)\[(\d+)\];', src))
        for args in re.findall(r'(?:%s)([^;]*);' % call, src):
            for lit in TOAST_T.findall(args):
                keys.add(''.join(re.findall(r'"((?:[^"\\]|\\.)*)"', lit)))
    errors = [] if len(keys) >= 7 else ['only %d toasts found' % len(keys)]
    for lang in ['en'] + list(langs):
        vals = {} if lang == 'en' else \
            read_lang(os.path.join(I18N, lang + '.tsv'))[0]
        for k in sorted(keys):
            v = vals.get(k, k)
            n = len(v.encode('utf-8'))
            if n >= size:
                errors.append('%s: %d bytes, the toast holds %d: %s' %
                              (lang, n, size - 1, k))
    print('%d in-game toasts, %d errors' % (len(keys), len(errors)))
    for e in errors:
        print('  ERROR %s' % e)
    return len(errors)


def main(argv):
    ap = argparse.ArgumentParser()
    ap.add_argument('--lang', action='append', help='check only this language')
    a = ap.parse_args(argv)
    keys = read_strings(STRINGS)
    fonts = parse_font(FONT_H)
    if not fonts:
        print('warning: no font advances read from %s' % FONT_H,
              file=sys.stderr)
    langs = a.lang or LANGS
    total_e = 0
    for lang in langs:
        e, _ = check_lang(lang, keys, fonts)
        total_e += e
    total_e += check_toasts(langs)
    print('%d strings, %d languages, %d errors' % (len(keys), len(langs),
                                                   total_e))
    return 1 if total_e else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

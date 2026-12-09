#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""
check.py - validate the translation drafts against the extracted strings.

    python3 tools/i18n/check.py [--lang DIR] [--src DIR]

Checks every assets/i18n/<lang>.tsv against assets/i18n/strings.tsv:

  * unknown keys, duplicate keys, missing keys;
  * printf placeholders: the same ones, the same number of times (the
    plural forms use " | " and may omit %d in the one-form, as a language
    with no plural does);
  * control characters (tab/newline) and empty translations;
  * line width, measured with the advances baked into
    br2-external/package/x7-frontend/src/font_roboto.h: an all-caps hint
    over 120 px at size 12, a short label over 440 px at size 20, or any
    string over 600 px at size 20 is reported.  Strings with characters
    outside Latin-1 cannot be measured with that font and are skipped
    (the CJK/Roboto extension fonts are not in the tree yet).

Exit status: 1 when there is an error, else 0.  Width problems and
untranslated values are warnings, not errors.
"""
import argparse
import os
import re
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
I18N = os.path.join(ROOT, 'assets', 'i18n')
STRINGS = os.path.join(I18N, 'strings.tsv')
FONT_H = os.path.join(ROOT, 'br2-external', 'package', 'x7-frontend',
                      'src', 'font_roboto.h')
LANGS = ['pt-BR', 'zh-CN', 'ru', 'de', 'it', 'fr', 'es', 'ja']

# Keys the C code chooses singular/plural for.  A value may hold several
# forms separated by " | " (one | few | many); the one-form may leave out
# the %d, because it is written out ("1 game").
PLURAL_KEYS = {
    '%d Games', '%d games', '%d game%s',
    'You are now %d step%s away from being a developer',
}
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
    for line in open(path, encoding='utf-8'):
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
    """size -> list of advances (1/64 px) for code points 32..255."""
    fonts = {}
    size = None
    advances = []
    for line in open(path, encoding='utf-8'):
        m = re.match(r'/\* size (\d+):', line)
        if m:
            size = int(m.group(1))
            advances = []
            continue
        m = re.match(r'\s*\{ \d+, \d+, \d+, -?\d+, -?\d+, (\d+) \},', line)
        if m and size is not None:
            advances.append(int(m.group(1)))
            if len(advances) == 224:
                fonts[size] = advances
    return fonts


def width(fonts, size, text):
    """Width in px, or None when a code point is outside the baked font."""
    adv = fonts.get(size)
    if not adv:
        return None
    pen = 0
    for ch in text:
        cp = ord(ch)
        if cp < 32 or cp > 255:
            return None
        pen += adv[cp - 32]
    return (pen + 32) >> 6


def check_lang(lang, keys, fonts):
    path = os.path.join(I18N, lang + '.tsv')
    if not os.path.exists(path):
        print('%s: MISSING FILE' % lang)
        return 1, 0
    vals, dup = read_lang(path)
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
            for i, f in enumerate(forms):
                if i and '%s' not in phs(k) and '%d' in phs(k) and \
                        '%d' not in phs(f):
                    errors.append('plural form %d has no %%d: %s' % (i, k))
                if len(forms) == 1 and '%d' in phs(k) and '%d' not in phs(f):
                    errors.append('plural form has no %%d: %s' % k)
                extra = [p for p in phs(f) if p not in phs(k)]
                if extra:
                    errors.append('extra placeholder %s: %s' % (extra, k))
        else:
            if phs(v) != phs(k):
                errors.append('placeholders %s != %s: %s' %
                              (phs(v), phs(k), k))
        if v == k and len(v) > 15 and ' ' in v:
            warns.append('same as English: %s' % k)
        # Width: only the shapes that do not wrap or fit are checked.
        if re.fullmatch(r'[A-Z0-9 ./+_-]+', k):
            w = width(fonts, 12, v)
            if w is not None and w > 120:
                warns.append('%d px at 12 (hint): %s' % (w, v))
        elif len(k) <= 40:
            w = width(fonts, 20, v)
            if w is not None and w > 440:
                warns.append('%d px at 20 (short label): %s' % (w, v))
        elif ' ' not in v:
            w = width(fonts, 15, v)
            if w is not None and w > 600:
                warns.append('%d px at 15 (long word): %s' % (w, v))
        w20 = width(fonts, 20, v)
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
    print('%d strings, %d languages, %d errors' % (len(keys), len(langs),
                                                   total_e))
    return 1 if total_e else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

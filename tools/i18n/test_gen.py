#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""
test_gen.py - gen.py refuses what printf could misread, keeps the rest.

    python3 tools/i18n/test_gen.py

Every line of tests/bad.tsv (lang, key, translation) must be left out of
the generated tables, every line of tests/good.tsv kept; a language file
that is not UTF-8 is skipped and the others still built; a BOM is
allowed. Exit 1 when anything is wrong.
"""
import contextlib
import io
import os
import re
import shutil
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import gen  # noqa: E402
import check  # noqa: E402
import review  # noqa: E402


def entries(path):
    out = []
    for line in open(os.path.join(HERE, 'tests', path), encoding='utf-8'):
        if line.startswith('#') or not line.strip():
            continue
        out.append(tuple(line.rstrip('\n').split('\t', 2)))
    return out


def built(lang, key, val, extra=None):
    """Whether gen.py keeps key -> val for lang (alone in its file)."""
    d = tempfile.mkdtemp()
    try:
        shutil.copy(os.path.join(HERE, '..', '..', 'assets', 'i18n',
                                 'en.tsv'), d)
        with open(os.path.join(d, lang + '.tsv'), 'w',
                  encoding='utf-8') as f:
            f.write('%s\t%s\n' % (key, val))
        if extra:
            extra(d)
        out = os.path.join(d, 'x.h')
        with contextlib.redirect_stderr(io.StringIO()) as err:
            gen.build(d, out)
        text = open(out, encoding='ascii').read()
        table = text.split('i18n_tbl_%s[' % lang.replace('-', '_'), 1)[1]
        table = table.split('};', 1)[0]
        return gen.cstr(key) in table, err.getvalue()
    finally:
        shutil.rmtree(d)


def check_errs(lang, key, val):
    """How many errors check.py reports for one translation, alone in
    its file; its own printout stays out of the test log."""
    d = tempfile.mkdtemp()
    old = check.I18N
    try:
        check.I18N = d
        with open(os.path.join(d, lang + '.tsv'), 'w', encoding='utf-8') as f:
            f.write('%s\t%s\n' % (key, val))
        with contextlib.redirect_stdout(io.StringIO()):
            errs, _warns = check.check_lang(
                lang, [key], check.parse_font(check.FONT_H))
        return errs
    finally:
        check.I18N = old
        shutil.rmtree(d)


def main():
    fails = 0
    for lang, key, val in entries('bad.tsv'):
        kept, err = built(lang, key, val)
        ok = not kept and 'left out' in err
        print('%s: %s %r -> %r refused' % ('ok' if ok else 'FAIL', lang,
                                           key, val))
        fails += not ok
    for lang, key, val in entries('good.tsv'):
        kept, err = built(lang, key, val)
        print('%s: %s %r -> %r kept' % ('ok' if kept else 'FAIL', lang,
                                        key, val))
        fails += not kept

    def latin1_it(d):
        with open(os.path.join(d, 'it.tsv'), 'wb') as f:
            f.write('Slot %d\tSlot n\xb0 %d\n'.encode('latin-1'))
    kept, err = built('de', 'Slot %d', 'Platz %d', latin1_it)
    ok = kept and 'it.tsv: not UTF-8' in err
    print('%s: a file that is not UTF-8 is skipped, the others built'
          % ('ok' if ok else 'FAIL'))
    fails += not ok

    def bom(d):
        p = os.path.join(d, 'de.tsv')
        data = open(p, 'rb').read()
        open(p, 'wb').write(b'\xef\xbb\xbf' + data)
    kept, _ = built('de', 'Slot %d', 'Platz %d', bom)
    print('%s: a BOM at the start is allowed' % ('ok' if kept else 'FAIL'))
    fails += not kept

    # A plural key needs its rule's full set of forms. gen.py used to
    # reject only too many, check.py only Arabic's, so a missing form
    # reached the table and pick() reused the previous form at run time.
    lang, key, val = 'uk', '%d games', '%d гри | %d гри'
    kept, err = built(lang, key, val)
    ok = not kept and 'left out' in err
    print('%s: %s leaves out a plural form (%r) - gen.py'
          % ('ok' if ok else 'FAIL', lang, val))
    fails += not ok
    n = check_errs(lang, key, val)
    ok = n > 0
    print('%s: %s leaves out a plural form (%r) - check.py'
          % ('ok' if ok else 'FAIL', lang, val))
    fails += not ok

    # Only a form serving one number alone may write the number out,
    # and only when %d is the last argument. check.py's old default
    # skipped form 0 of every non-Arabic language, so it let a form
    # drop the %d in a key whose last argument is a %s; gen.py refused.
    lang = 'de'
    key = '%d old save state deleted: %s freed'
    val = ('Alte Speicherdatei gelöscht: %s frei | '
           '%d alte Speicherdateien gelöscht: %s frei')
    kept, err = built(lang, key, val)
    ok = not kept and 'left out' in err
    print('%s: %s form 0 drops a non-last %%d - gen.py'
          % ('ok' if ok else 'FAIL', lang))
    fails += not ok
    n = check_errs(lang, key, val)
    ok = n > 0
    print('%s: %s form 0 drops a non-last %%d - check.py'
          % ('ok' if ok else 'FAIL', lang))
    fails += not ok

    # The full, valid form sets still pass both tools (no over-reject).
    for lang, key, val in (('de', '%d games', '1 Spiel | %d Spiele'),
                           ('uk', '%d games', '%d гра | %d гри | %d ігор')):
        kept, _ = built(lang, key, val)
        n = check_errs(lang, key, val)
        ok = kept and n == 0
        print('%s: %s %r kept by gen.py and check.py'
              % ('ok' if ok else 'FAIL', lang, val))
        fails += not ok

    # review.py's page for Arabic crashed (FORM_NAMES had no ARABIC), and
    # its glyph flag read the raw letters, which the Arabic font lacks,
    # instead of the shaped forms it holds.
    fonts = check.parse_font(check.FONT_H)
    old_lang = check.LANG[0]
    try:
        ok = len(review.FORM_NAMES['ARABIC']) == 6
        print('%s: review.py names Arabic\'s six plural forms'
              % ('ok' if ok else 'FAIL'))
        fails += not ok
        probs, _warns = review.validate_value('anything', 'مرحبا', 'ar', fonts)
        ok = not [p for p in probs if p[0] == 'glyph']
        print('%s: review.py finds the Arabic shaped glyphs (%s)'
              % ('ok' if ok else 'FAIL',
                 ', '.join(m for _k, m in probs) or 'none'))
        fails += not ok
    finally:
        check.LANG[0] = old_lang

    # a language file with a BOM is read, not rejected (gen.py allows it)
    d = tempfile.mkdtemp()
    try:
        p = os.path.join(d, 'de.tsv')
        with open(p, 'wb') as f:
            f.write('\ufeffSlot %d\tPlatz %d\n'.encode('utf-8'))
        vals, _dups = check.read_lang(p)
        ok = vals.get('Slot %d') == 'Platz %d'
        print('%s: check.py reads a language file with a BOM'
              % ('ok' if ok else 'FAIL'))
        fails += not ok
    finally:
        shutil.rmtree(d)

    # review.py's merge read the target TSV with plain utf-8: on a
    # BOM-first file whose first line is a key, that key never matched
    # (refused as unknown). check.py and gen.py read it with utf-8-sig.
    d = tempfile.mkdtemp()
    old_lang = check.LANG[0]
    try:
        tgt = os.path.join(d, 'de.tsv')
        corr = os.path.join(d, 'corr.tsv')
        key, val = 'Slot %d', 'Platz %d'
        with open(tgt, 'wb') as f:
            f.write(('\ufeff%s\talt\n' % key).encode('utf-8'))
        with open(corr, 'w', encoding='utf-8') as f:
            f.write('%s\t%s\n' % (key, val))
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            rc = review.merge('de', corr, tgt, False)
        got = open(tgt, encoding='utf-8-sig').read()
        ok = rc == 0 and ('%s\t%s' % (key, val)) in got
        print('%s: review.py merges into a BOM-first TSV (its first key)'
              % ('ok' if ok else 'FAIL'))
        fails += not ok
    finally:
        check.LANG[0] = old_lang
        shutil.rmtree(d)

    # the generated tables' names never take a function's: the id "id"
    # would make a table i18n_id, which i18n.h declares (i18n.c defines)
    d = tempfile.mkdtemp()
    try:
        out = os.path.join(d, 'x.h')
        with contextlib.redirect_stderr(io.StringIO()):
            gen.build(os.path.join(HERE, '..', '..', 'assets', 'i18n'), out)
        text = open(out, encoding='ascii').read()
        hdr = open(os.path.join(HERE, '..', '..', 'br2-external', 'package',
                                'x7-frontend', 'src', 'i18n.h'),
                   encoding='utf-8').read()
        names = re.findall(r'\b(i18n_[a-z0-9_]+)\s*\(', hdr)
        clash = sorted(n for n in names if re.search(r'\b%s\[' % n, text))
        ok = not clash
        print('%s: the tables take no function\'s name (%s)'
              % ('ok' if ok else 'FAIL', ', '.join(clash) or 'none'))
        fails += not ok
    finally:
        shutil.rmtree(d)
    print('test_gen: %s' % ('PASS' if not fails else 'FAIL (%d)' % fails))
    return 1 if fails else 0


if __name__ == '__main__':
    sys.exit(main())

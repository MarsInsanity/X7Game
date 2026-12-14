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

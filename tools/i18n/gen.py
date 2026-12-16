#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""
gen.py - the frontend's translation tables, from the TSV files.

    python3 tools/i18n/gen.py assets/i18n OUT.h [--check]

Run by the frontend's Makefile (src/Makefile, rule i18n_data.h; the
Buildroot package passes it the paths): the TSV files are the only source,
nothing generated is committed. Python 3 is already a build requirement of
the package (mkmodels.py runs in the same build step); this script uses
the standard library only.

Reads assets/i18n/en.tsv (the English plural forms) and <lang>.tsv for
every language of LANGS, and writes two tables per language, each sorted
by strcmp() order of the UTF-8 keys (i18n.c binary-searches them): every
key with its string (a plural key: its first form)

    { "key", "value" }

and the plural keys (the keys of en.tsv, a handful) with all their forms,
out of line so that the many plain strings do not carry six slots each

    { "key", { "form 1", "form 2", ... } }

A plural key holds its rule's full set of forms, " | " between them:
one | other (most languages), one | few | many (the Slavic rules),
zero | one | two | few | many | other (Arabic), or a single form
(Chinese, Japanese, Indonesian, Vietnamese, Thai).  A missing form is
refused, not silently reused by pick() at run time.

A translation is a printf format whenever its key is one, so its
arguments must be the key's, in the same order and of the same types,
length modifiers included (%d and %02d are both an int, %ld is a long,
%ls a wide string; %.*s takes an int and a string). Only the plain forms
are accepted: a % that does not start a known conversion, %n, %a/%A, %m,
the ' flag and positional arguments (%1$s) are refused. A translation
that fails is left out with a warning - the English key is shown instead
- rather than let snprintf() read the wrong argument. In a language whose
first plural form is used for 1 only, that form may leave out a trailing
%d ("1 game"). A file that is not UTF-8 is skipped with a warning (the
language falls back to English). --check: exit 1 when anything was left
out (check.py and the tests use that).
"""
import os
import re
import sys

# id, the language's own name, the plural rule (i18n.c's enum)
LANGS = [
    ('en', 'English', 'ONE'),
    ('pt-BR', 'Português (Brasil)', 'ZERO_ONE'),
    ('zh-CN', '简体中文', 'NONE'),
    ('ru', 'Русский', 'SLAVIC'),
    ('de', 'Deutsch', 'ONE'),
    ('it', 'Italiano', 'ONE'),
    ('fr', 'Français', 'ZERO_ONE'),
    ('es', 'Español', 'ONE'),
    ('ja', '日本語', 'NONE'),
    ('ar', 'العربية', 'ARABIC'),
    ('id', 'Bahasa Indonesia', 'NONE'),
    ('tl', 'Tagalog', 'ONE'),
    ('vi', 'Tiếng Việt', 'NONE'),
    ('th', 'ไทย', 'NONE'),
    ('cnr', 'Crnogorski', 'SLAVIC'),
    ('uk', 'Українська', 'SLAVIC'),
]
# the forms a rule has
FORMS = {'ONE': 2, 'ZERO_ONE': 2, 'SLAVIC': 3, 'NONE': 1, 'ARABIC': 6}
# written right to left
RTL = {'ar'}
# the forms that serve one number each (Arabic's zero, one, two): they
# may say it in words, without %d
ONE_NUMBER_FORMS = {'ONE': {0}, 'ARABIC': {0, 1, 2}}

# one conversion, matched at a '%': flags, width, precision, length, type
SPEC = re.compile(r'%([-+ #0]*)(\*|\d+)?(?:\.(\*|\d*))?'
                  r'(hh|h|ll|l|L|z|j|t)?([diouxXeEfgGcsp%])')


def args_of(fmt):
    """The argument types a printf format takes, in order, the length
    modifier kept (%ld is 'lint', %ls 'ls'). ValueError for anything but
    the plain conversions: a lone %, %n, %a, %m, ' and positional $."""
    out = []
    i = 0
    while True:
        i = fmt.find('%', i)
        if i < 0:
            return out
        m = SPEC.match(fmt, i)
        if not m:
            raise ValueError('a %% that starts no plain conversion at %r'
                             % fmt[i:i + 6])
        flags, width, prec, length, conv = m.groups()
        i = m.end()
        if conv == '%':
            if m.group(0) != '%%':
                raise ValueError('a %% with flags: %r' % m.group(0))
            continue
        if width == '*':
            out.append('int')
        if prec == '*':
            out.append('int')
        length = length or ''
        if conv in 'di':
            out.append(length + 'int')
        elif conv in 'ouxX':
            out.append(length + 'uint')
        elif conv in 'eEfgG':
            out.append(length + 'double')
        elif conv == 'c':
            out.append(length + 'char')
        elif conv == 's':
            out.append(length + 's')
        else:
            out.append(length + conv)


def read_tsv(path):
    """key -> value; a BOM at the start is allowed. UnicodeDecodeError
    when the file is not UTF-8."""
    out = {}
    for line in open(path, encoding='utf-8-sig'):
        line = line.rstrip('\n').rstrip('\r')
        if not line or line.startswith('#') or '\t' not in line:
            continue
        key, val = line.split('\t', 1)
        out[key] = val
    return out


def cstr(s):
    """A C string literal: ASCII as is, the rest as octal escapes (a hex
    escape would swallow a following digit or letter)."""
    out = []
    for b in s.encode('utf-8'):
        c = chr(b)
        if c in '"\\':
            out.append('\\' + c)
        elif 0x20 <= b < 0x7f and c != '?':
            out.append(c)
        else:
            out.append('\\%03o' % b)
    return '"' + ''.join(out) + '"'


def forms_ok(key, forms, rule, warn, plural):
    try:
        want = args_of(key)
    except ValueError as e:
        warn('the key is no plain format (%s)' % e)
        return False
    for i, f in enumerate(forms):
        try:
            got = args_of(f)
        except ValueError as e:
            warn(str(e))
            return False
        if got == want:
            continue
        # only where a form serves one number alone may it write the
        # number out ("1 game", Arabic's zero, one and two); fr and pt-BR
        # use the first for 0 too, Russian for 21, 31 ...
        if i in ONE_NUMBER_FORMS.get(rule, ()) and len(forms) > 1 and \
                want and want[-1] == 'int' and got == want[:-1]:
            continue
        warn('arguments %s, not %s' % (got, want))
        return False
    # a plural key needs the rule's full set of forms: omitting one
    # would make pick() in i18n.c silently reuse the previous form
    if plural and len(forms) != FORMS[rule]:
        warn('%d forms, the language has %d' % (len(forms), FORMS[rule]))
        return False
    return True


def build(i18n_dir, out):
    plural = read_tsv(os.path.join(i18n_dir, 'en.tsv'))
    dropped = 0
    tables = []
    for lid, name, rule in LANGS:
        if lid == 'en':
            vals = dict(plural)
        else:
            path = os.path.join(i18n_dir, lid + '.tsv')
            try:
                vals = read_tsv(path) if os.path.exists(path) else {}
            except UnicodeDecodeError as e:
                print('gen.py: %s: not UTF-8 (%s): the language is left '
                      'in English' % (path, e), file=sys.stderr)
                dropped += 1
                vals = {}
        entries = []
        for key, val in vals.items():
            def warn(msg, key=key, lid=lid):
                print('gen.py: %s: %r left out: %s' % (lid, key, msg),
                      file=sys.stderr)
            if not val.strip() or '\t' in val:
                warn('empty')
                dropped += 1
                continue
            forms = val.split(' | ') if key in plural else [val]
            if not forms_ok(key, forms, rule, warn, key in plural):
                dropped += 1
                continue
            if lid != 'en' and key not in plural and val == key:
                continue    # the same as English: the key is shown anyway
            entries.append((key.encode('utf-8'), key, forms))
        entries.sort()
        plurals = [e for e in entries if e[1] in plural]
        tables.append((lid, name, rule, entries, plurals))

    with open(out + '.tmp', 'w', encoding='ascii', newline='\n') as f:
        f.write('/* GENERATED by tools/i18n/gen.py from assets/i18n/<lang>.tsv '
                '- do not edit */\n\n')
        for lid, name, rule, entries, plurals in tables:
            # i18n_tbl_<id>, not i18n_<id>: the id "id" would name a table
            # i18n_id, which i18n.c's own i18n_id() is
            cname = 'i18n_tbl_' + lid.replace('-', '_')
            f.write('static const struct i18n_entry %s[%d] = {\n'
                    % (cname, max(1, len(entries))))
            for _, key, forms in entries:
                f.write('\t{ %s, %s },\n' % (cstr(key), cstr(forms[0])))
            if not entries:
                f.write('\t{ "", "" },\n')
            f.write('};\n')
            f.write('static const struct i18n_plural %s_pl[%d] = {\n'
                    % (cname, max(1, len(plurals))))
            for _, key, forms in plurals:
                vals = ', '.join(cstr(v) for v in forms)
                f.write('\t{ %s, { %s } },\n' % (cstr(key), vals))
            if not plurals:
                f.write('\t{ "", { "" } },\n')
            f.write('};\n\n')
        f.write('static const struct i18n_lang i18n_langs[] = {\n')
        for lid, name, rule, entries, plurals in tables:
            cname = 'i18n_tbl_' + lid.replace('-', '_')
            f.write('\t{ %s, %s, PL_%s, %d, %s, %d, %s_pl, %d },\n'
                    % (cstr(lid), cstr(name), rule, lid in RTL, cname,
                       len(entries), cname, len(plurals)))
        f.write('};\n')
    os.replace(out + '.tmp', out)
    return dropped


def main(argv):
    check = '--check' in argv
    argv = [a for a in argv if a != '--check']
    if len(argv) != 2:
        print('usage: gen.py I18N_DIR OUT.h [--check]', file=sys.stderr)
        return 2
    dropped = build(argv[0], argv[1])
    return 1 if check and dropped else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

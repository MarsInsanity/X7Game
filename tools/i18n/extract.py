#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""
extract.py - find the x7-frontend's user-visible English strings.

    python3 tools/i18n/extract.py [--src DIR] [--out FILE] [--stats]
    python3 tools/i18n/extract.py --check
    python3 tools/i18n/extract.py --check-keys

Scans the frontend C sources (br2-external/package/x7-frontend/src by
default) and writes assets/i18n/strings.tsv: one row per distinct string,

    <English key>\t<file:line; file:line ...>

The key is the English text itself (English-as-key): the C code keeps its
literals, and the translation table is looked up by them at run time.  The
keys are the literals the code marks: T("..."), N_("...") (kept in a table,
translated where it is used) and i18n_ntr("...", n) (a plural).

--check writes nothing: it lists the literals that look user-visible (the
heuristic below) but are not marked, and exits 1 when there is one.
--check-keys writes nothing either: it exits 1 when the keys of
strings.tsv are not exactly the marked literals of the sources (a new T()
string nobody extracted would otherwise stay English everywhere).  A
tab-separated file is used instead of .pot because it is trivial for the
native reviewers to edit (one string per line, no quoting), keeps the
source locations beside each key, and needs only the Python standard
library.  A leading '#' line is a comment; no key contains a tab or a
newline (a multi-line C literal is joined first).

What counts as user-visible is a heuristic (see SINKS/ARRAYS below):

  * the literal arguments of the drawing/row/toast calls: gfx_text*(),
    set_toast(), wl_row/wl_info/wl_section/wl_choice/wl_bar/wl_slider/
    wl_cards/wl_toggle/wl_disabled/wl_text/wl_entry, radio_open();
  * the .name = "..." of a page_def;
  * the string literals of tables that hold option/hint labels
    (dim_opts, home_labels, item_name, ...), but not the tables that hold
    physical button names (home_letters, ...);
  * a printf-style literal that contains a letter and is formatted into a
    buffer (e.g. "Size: %.1f MB", "Deleted %s"), except log lines.

Deliberately not extracted (denylisted below): log/trace lines, paths,
file names and extensions, XML and config keys, printf format strings
with no words, test-only code (X7_HEADLESS), and legal.c (the licence and
attribution texts ship in English on purpose).  A string that slips
through can be added to DENY, or the call site can be marked with
/* i18n: no */ on the same or the previous line.
"""
import argparse
import os
import re
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
SRC = os.path.join(ROOT, 'br2-external', 'package', 'x7-frontend', 'src')
OUT = os.path.join(ROOT, 'assets', 'i18n', 'strings.tsv')

# Files that hold no shipping UI text, or whose text is kept in English.
SKIP_FILES = {
    'legal.c',          # GPL/OFL/attribution notices stay as written
    'widgetdemo.c',     # X7_HEADLESS test page
    'gfx.c', 'fb.c', 'bootfile.c', 'display.c', 'input.c', 'sysclock.c',
    'sysconf.c', 'settings.c', 'scene.c', 'setmodel.c', 'r3d.c',
    'motion.c', 'slide.c', 'stars.c', 'colors.c',
    'storscan.c', 'shelf.c',     # the Storage scan's file names, the shelf
    'labels.c', 'gmeta.c', 'frametime.c', 'theme.c', 'radio.c',
}

# The marks: a literal that is an argument of one of these is a key.
WRAPS = {'T', 'N_', 'i18n_tr', 'i18n_ntr'}

# A string literal whose preceding call is one of these is user-visible.
SINKS = {
    'set_toast': (0,),
    'gfx_text': (4,), 'gfx_text_center': (4,), 'gfx_text_right': (4,),
    'gfx_text_fit': (4,),
    'wl_text': (1,),
    'wl_section': (1,),
    'wl_row': (2, 3, 4),
    'wl_info': (2, 3),
    'wl_choice': (2,), 'wl_bar': (2,), 'wl_slider': (2,),
    'wl_cards': (2,), 'wl_toggle': (2, 3), 'wl_disabled': (2,),
    'wl_entry': (3, 4),
    'radio_open': (1,),
    'draw_title': (0,),           # ingame.c: "Save", "Load", ...
    'say': (1,),                  # ingame.c toasts
    'card': (4,),                 # themecards.c
    'add_line': (0,),             # ginfo.c: "No description"
    'add_row': (0,),              # ginfo.c: Rating, Released, ...
    'wrap': (0,),                 # reset.c paragraphs
}
# Arrays that hold text shown on screen.  The button-name arrays end in
# "letters" and are excluded; their contents are physical buttons anyway.
ARRAY_RE = re.compile(r'(?:static\s+)?const\s+char\s*\*\s*const\s+(\w+)\s*'
                      r'(?:\[\s*[^\]]*\])?(?:\s*\[\s*[^\]]*\])?\s*=\s*\{')
# Arrays that are not UI text (file/media extensions, an ignore list,
# the process names the launcher matches on).
ARRAY_DENY = {'skip', 'sv', 'tr', 'pri', 'emu_names', 'box_names',
              'cheatless_emus'}

# Strings that are never translated.  Every pattern is matched against
# the decoded literal with re.fullmatch().
DENY = [re.compile(p) for p in (
    r'',                                   # empty
    r'[A-Z]',                              # bare button letters, replaced below
    r'%[-+ #0-9.*hlLzjt]*[diouxXeEfgGcspn%]+',
    r'/', r'\S+\.(?:c|h|o|so|xml|json|txt|png|ppm|x7[slmf]|cfg|log|cht|sav|state)',
    r'(?:X7DATA|X7FE_\w*|SC_\w+|K_\w+)',
    r'(?:[A-Za-z0-9_]+=.*|.*=.*)',         # config keys and "key=value"
    r'(?:%s|%d|%u|%lld|%02d|%04d)(?:[/: .-]*(?:%s|%d|%u|%lld|%02d|%04d))*',
)]
# lowercase words that are still shown in the UI
ALLOW_LOWER = {'unknown'}
# Physical button words: the console's labels, not UI text.
BUTTONS = {'A', 'B', 'X', 'Y', 'L', 'R', 'L1', 'R1', 'L2', 'R2',
           'START', 'SELECT', 'FN', 'D-pad', 'D-Pad', 'D-PAD'}
# Products / proper names.
DENY_WORDS = {'R36SX', 'RetroArch', 'PCSX4All', 'libretro', 'X7DATA',
              'X7 Game', 'Roboto', 'ScreenScraper', 'FILE',
              'LOAD_STATE_SLOT', 'SAVE_STATE_SLOT', 'MENU_TOGGLE'}
# Complete strings the heuristics would otherwise take (format joiners,
# emulator commands, paths that survive the patterns below).
DENY_KEYS = {
    '%s%.*s', '%s.tmp', '%s/%d/status', '%s/%s/comm', '%31s %159s %n',
    '%.*s.img', '%.*s.sub', '%.*s/.%s.tmp', 'ID 0x%02lx',
    'MemAvailable: %ld', "' ? '", '/proc/meminfo', '/share', '/share/',
    'X7DATA/%s', 'X7DATA/system/pcsx4all/cheats/', '-', '.', ',', '&', '!',
    '%.1f GB', '%llu GB', '%llu KB', '%llu MB',
    # arcadedb.c: a game name with its region ("Street Fighter II (USA)")
    # and a players range, both built from the arcade cores' own data
    '%s (%s)', '1-%u',
}
# Fragments that mark a log/trace line.
LOG_MARKS = ('x7fe:', 'x7-frontend:', 'warning:', 'error:')

CALL_RE = re.compile(r'(\w+)\s*$')
SNPRINTF_FUNCS = {'snprintf', 'strncpy'}

STR_RE = re.compile(r'"((?:\\.|[^"\\])*)"', re.S)
ESC = {'n': '\n', 't': '\t', 'r': '\r', '"': '"', '\\': '\\', "'": "'",
       '0': '\0'}


def unescape(s):
    out = []
    i = 0
    while i < len(s):
        c = s[i]
        if c != '\\':
            out.append(c)
            i += 1
            continue
        i += 1
        if i >= len(s):
            break
        e = s[i]
        if e in ESC:
            out.append(ESC[e])
            i += 1
        elif e == 'x' and i + 2 < len(s):
            try:
                out.append(chr(int(s[i + 1:i + 3], 16)))
                i += 3
            except ValueError:
                out.append(e)
                i += 1
        elif e in '01234567':
            j = i
            while j < len(s) and j < i + 3 and s[j] in '01234567':
                j += 1
            out.append(chr(int(s[i:j], 8)))
            i = j
        else:
            out.append(e)
            i += 1
    return ''.join(out)


def denied(key, prev_line):
    if '/* i18n: no */' in prev_line:
        return True
    k = key.strip()
    if not k or k in BUTTONS or k in DENY_WORDS or k in DENY_KEYS:
        return True
    if k in ALLOW_LOWER:
        return False
    if len(k) < 2:
        return True
    # English source keys are ASCII: a literal with a BOM, a stray byte or
    # already-translated text is not a key.
    if any(ord(c) < 0x20 or ord(c) > 0x7e for c in k):
        return True
    if any(m in k for m in LOG_MARKS):
        return True
    if k.startswith('X7DATA/') or k.startswith('/'):
        return True
    for rx in DENY:
        if rx.fullmatch(k):
            return True
    return False


def strip_comments(text):
    """Blank out // and /* */ comments and the inside of character
    literals (a '"' would start a string), keeping every byte offset."""
    out = list(text)
    i, n = 0, len(text)
    while i < n:
        c = text[i]
        if c == "'":
            i += 1
            while i < n and text[i] != "'" and text[i] != '\n':
                if text[i] == '\\':
                    out[i] = ' '
                    i += 1
                out[i] = ' '
                i += 1
            i += 1
            continue
        if c == '"':
            i += 1
            while i < n:
                if text[i] == '\\':
                    i += 2
                elif text[i] == '"':
                    i += 1
                    break
                else:
                    i += 1
            continue
        if c == '/' and i + 1 < n and text[i + 1] == '/':
            while i < n and text[i] != '\n':
                out[i] = ' '
                i += 1
            continue
        if c == '/' and i + 1 < n and text[i + 1] == '*':
            while i < n and not (text[i] == '*' and i + 1 < n and
                                 text[i + 1] == '/'):
                if text[i] != '\n':
                    out[i] = ' '
                i += 1
            for _ in range(2):
                if i < n:
                    out[i] = ' '
                    i += 1
            continue
        i += 1
    return ''.join(out)


def strip_headless(text):
    """Blank #ifdef X7_HEADLESS branches (test-only text), keeping the
    #else branch when there is one; every byte offset is preserved."""
    out = list(text)
    frames = []          # [is_headless, blank_this_branch, parent_blank]
    pos = 0
    for line in text.splitlines(keepends=True):
        s = line.lstrip()
        parent_blank = frames[-1][1] if frames else False
        if s.startswith('#'):
            d = s[1:].lstrip()
            word = d.split()[0] if d.split() else ''
            rest = d[len(word):].strip()
            if word in ('if', 'ifdef', 'ifndef'):
                headless = word == 'ifdef' and rest.split()[0:1] == ['X7_HEADLESS']
                frames.append([headless, parent_blank or headless,
                               parent_blank])
            elif word in ('else', 'elif') and frames:
                if frames[-1][0]:
                    frames[-1][1] = frames[-1][2]
                else:
                    frames[-1][1] = frames[-1][2]
            elif word == 'endif' and frames:
                frames.pop()
        elif parent_blank:
            for k in range(pos, pos + len(line)):
                if out[k] != '\n':
                    out[k] = ' '
        pos += len(line)
    return ''.join(out)


def scan_file(path, add, unwrapped, wrap=False):
    name = os.path.basename(path)
    if name in SKIP_FILES:
        return
    edits = [] if wrap else None
    raw = open(path, encoding='utf-8').read()
    text = strip_headless(strip_comments(raw))
    lines = raw.splitlines()
    line_starts = [0]
    for ln in lines:
        line_starts.append(line_starts[-1] + len(ln) + 1)

    def lineno(pos):
        lo, hi = 0, len(line_starts) - 1
        while lo < hi:
            mid = (lo + hi + 1) // 2
            if line_starts[mid] <= pos:
                lo = mid
            else:
                hi = mid - 1
        return lo + 1

    # The span of every array initializer, so a literal can be attributed
    # to the array it sits in (and only there).
    arrays = []
    for m in ARRAY_RE.finditer(text):
        depth, j = 0, m.end() - 1
        while j < len(text):
            if text[j] in '([{':
                depth += 1
            elif text[j] in ')]}':
                depth -= 1
                if depth == 0:
                    break
            j += 1
        arrays.append((m.end() - 1, j, m.group(1)))
    arrays.sort()

    def array_at(pos):
        best = None
        for start, end, nm in arrays:
            if start < pos < end and (best is None or start > best[0]):
                best = (start, nm)
        return best[1] if best else None

    # Adjacent C string literals are one string ("a" "b" is "ab").
    groups = []
    prev = None
    for m in STR_RE.finditer(text):
        if prev is not None and not text[prev.end():m.start()].strip():
            groups[-1].append(m)
        else:
            groups.append([m])
        prev = m

    # The call frames open at every literal: (function, argument index).
    # Commas and parentheses inside literals are skipped, so a literal's
    # own commas never count.
    frames_at = {}
    stack = []
    i = 0
    n = len(text)
    while i < n:
        c = text[i]
        if c == '"':
            frames_at[i] = tuple((f, a) for f, a in stack)
            i += 1
            while i < n:
                if text[i] == '\\':
                    i += 2
                elif text[i] == '"':
                    i += 1
                    break
                else:
                    i += 1
            continue
        if c == "'":
            i += 1
            while i < n:
                if text[i] == '\\':
                    i += 2
                elif text[i] == "'":
                    i += 1
                    break
                else:
                    i += 1
            continue
        if c == '(':
            mm = CALL_RE.search(text[max(0, i - 80):i])
            stack.append([mm.group(1) if mm else '', 0])
        elif c == ',':
            if stack:
                stack[-1][1] += 1
        elif c == ')':
            if stack:
                stack.pop()
        i += 1

    for grp in groups:
        m = grp[0]
        key = ''.join(unescape(g.group(1)) for g in grp)
        if '\n' in key or '\t' in key:
            continue
        pos = m.start()
        ln = lineno(pos)
        prev_line = lines[ln - 2] if ln >= 2 else ''
        frames = frames_at.get(pos, ())
        before = text[:pos]
        # The statement/expression the literal starts: enough for the
        # assignment and return forms, which do not depend on the call.
        cut = max(before.rfind(';'), before.rfind('{'), before.rfind('}'))
        frag = before[cut + 1:]

        # marked: a key (the first argument of i18n_ntr only)
        if frames and frames[-1][0] in WRAPS:
            if frames[-1][0] != 'i18n_ntr' or frames[-1][1] == 0:
                add(key, '%s:%d' % (name, lineno(pos)))
            continue

        visible = False
        for func, argi in reversed(frames):
            if func in SINKS:
                visible = argi in SINKS[func]
                break
            if func in SNPRINTF_FUNCS:
                visible = argi == 2
                break
        if not visible:
            if re.search(r'\.name\s*=\s*$', frag):
                visible = True
            elif re.search(r'\blabel\s*=\s*$', frag):
                visible = True   # kbd.c: label = "Shift";
            elif re.search(r'\breturn\s*$', frag):
                # a returned sentence (games.c's X7DATA warnings); a bare
                # word here is a config value, an extension or a brand
                visible = len(key) > 20 and ' ' in key
            elif re.search(r'\bwhen\s*(?:\[[^\]]*\])?\s*=\s*$', frag):
                visible = True   # ingame.c: "Empty"
            elif array_at(pos):
                an = array_at(pos)
                if 'letter' not in an.lower() and an not in ARRAY_DENY:
                    visible = True
        if not visible or denied(key, prev_line):
            continue
        unwrapped.append('%s:%d: %s' % (name, lineno(pos), key))
        if edits is not None:
            # a table's entry or a page's name: marked, translated where
            # it is used; anything else is translated where it stands
            table = array_at(pos) or re.search(r'\.name\s*=\s*$', frag)
            edits.append((m.start(), grp[-1].end(), 'N_' if table else 'T'))
    if edits:
        out = raw
        for start, end, mark in sorted(edits, reverse=True):
            out = out[:start] + mark + '(' + out[start:end] + ')' + out[end:]
        with open(path, 'w', encoding='utf-8', newline='\n') as f:
            f.write(out)


def main(argv):
    ap = argparse.ArgumentParser()
    ap.add_argument('--src', default=SRC)
    ap.add_argument('--out', default=OUT)
    ap.add_argument('--stats', action='store_true')
    ap.add_argument('--check', action='store_true')
    ap.add_argument('--check-keys', action='store_true',
                    help='write nothing: exit 1 when the keys of --out '
                         '(strings.tsv) differ from the sources\' keys')
    ap.add_argument('--wrap', nargs='*', metavar='FILE.c',
                    help='mark the unmarked literals of these files '
                         'in place (development aid)')
    a = ap.parse_args(argv)

    found = {}          # key -> list of sources
    unwrapped = []

    def add(key, where):
        found.setdefault(key, [])
        if where not in found[key]:
            found[key].append(where)

    for fn in sorted(os.listdir(a.src)):
        if fn.endswith('.c'):
            scan_file(os.path.join(a.src, fn), add, unwrapped,
                      a.wrap is not None and fn in a.wrap)

    if a.check:
        for u in unwrapped:
            print('not marked: %s' % u)
        print('%d keys, %d unmarked user-visible strings'
              % (len(found), len(unwrapped)))
        return 1 if unwrapped else 0
    if a.check_keys:
        # the keys only: the file:line column moves with every edit
        have = set()
        with open(a.out, encoding='utf-8') as f:
            for line in f:
                if not line.startswith('#') and '\t' in line:
                    have.add(line.split('\t', 1)[0])
        want = set(k.replace('\t', ' ') for k in found)
        for k in sorted(want - have):
            print('not in %s: %r' % (os.path.basename(a.out), k))
        for k in sorted(have - want):
            print('no longer in the sources: %r' % k)
        print('%d keys in the sources, %d in %s: %s'
              % (len(want), len(have), os.path.basename(a.out),
                 'up to date' if want == have else
                 'out of date (run tools/i18n/extract.py)'))
        return 0 if want == have else 1
    os.makedirs(os.path.dirname(a.out), exist_ok=True)
    keys = sorted(found, key=lambda s: (s.lower(), s))
    with open(a.out, 'w', encoding='utf-8', newline='\n') as f:
        f.write('# x7-frontend user-visible strings (English-as-key)\n')
        f.write('# key\tsources\n')
        for k in keys:
            f.write('%s\t%s\n' % (k.replace('\t', ' '),
                                  '; '.join(found[k])))
    print('wrote %s: %d strings' % (a.out, len(keys)))
    if a.stats:
        per = {}
        for k, ws in found.items():
            per.setdefault(ws[0].split(':')[0], 0)
            per[ws[0].split(':')[0]] += 1
        for fn in sorted(per):
            print('  %-14s %d' % (fn, per[fn]))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

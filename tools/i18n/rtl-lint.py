#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""
rtl-lint.py - the right-to-left lint (docs/RTL-PLAN.md 4.5).

    python3 tools/i18n/rtl-lint.py [--src DIR] [FILE...]
    python3 tools/i18n/rtl-lint.py --selftest
    python3 tools/i18n/rtl-lint.py --list

A file opts in with the comment /* rtl: mirrored */ near its top; then
each of its draw calls must place its x the right-to-left way:

  gfx_text, gfx_text_right, gfx_text_center, gfx_text_para, gfx_fill,
  gfx_round_rect, gfx_circle, gfx_ring, gfx_mask, gfx_set_clip,
  icon_draw, icon_draw_flipped

The x argument is accepted when it is:

  * a call to rtl_* (or hints.c's M());
  * a local variable assigned from an rtl_* call in the same function;
  * centred: 320 (a centre or a point: gfx_text_center, gfx_circle,
    gfx_ring), or a box symmetric about x = 320 (x + w/2 = 320, the
    full width 0..640 included), the numbers worked out from the file's
    own #defines;
  * or the call (or the line before it) carries /* rtl: same - why */.

In such a file it also flags a gfx_triangle or gfx_stroke whose points are
not passed through rtl_points() in the function, and K_LEFT/K_RIGHT in a
function with no rtl_key() (unless /* rtl: screen */ is in the function or
the file: kbd.c, the PIN wheel). A helper that draws at a place its caller
has mirrored already (hints.c's glyphs, drawn at M(x)) carries
/* rtl: placed */ in its body: its x and shapes are then the caller's.

In every file, opted in or not, it flags double mirroring: an rtl_* call
inside the arguments of a component that mirrors itself (listkit's
drawing: lk_var_back, lk_var_track, lk_track(_g), lk_row_back(_g); wl_*,
usage_list_*, draw_hints, draw_panel_chrome, themecards_draw, stars_draw).

Exit 1 when anything is flagged.
"""
import argparse
import os
import re
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
SRC = os.path.join(ROOT, 'br2-external', 'package', 'x7-frontend', 'src')
W = 640

OPT_IN = re.compile(r'/\*\s*rtl:\s*mirrored\s*\*/')
SAME = re.compile(r'/\*\s*rtl:\s*same\b')
SCREEN = re.compile(r'/\*\s*rtl:\s*screen\b')
PLACED = re.compile(r'/\*\s*rtl:\s*placed\b')

# call -> (index of x, index of the width or of x1 (clip), how x is read):
# 'start' a text's start, 'end' its end, 'centre' a centre, 'box' a box
CALLS = {
    'gfx_text': (0, None, 'start'),
    'gfx_text_right': (0, None, 'end'),
    'gfx_text_center': (0, None, 'centre'),
    'gfx_text_para': (0, 4, 'box'),
    'gfx_fill': (0, 2, 'box'),
    'gfx_round_rect': (0, 2, 'box'),
    'gfx_circle': (0, None, 'centre'),
    'gfx_ring': (0, None, 'centre'),
    'gfx_mask': (0, 2, 'box'),
    'gfx_set_clip': (0, 2, 'clip'),
    'icon_draw': (1, None, 'start'),
    'icon_draw_flipped': (1, None, 'start'),
}
SELF_MIRRORING = re.compile(r'\b(lk_(?:var_back|var_track|track_g|track|'
                            r'row_back_g|row_back)|wl_\w+|usage_list_\w+|'
                            r'draw_hints|draw_panel_chrome|themecards_draw|'
                            r'stars_draw)\s*\(')
CALL_RE = re.compile(r'\b(%s)\s*\(' % '|'.join(sorted(CALLS, key=len,
                                                       reverse=True)))


def strip_comments(s):
    """comments and strings blanked, the line breaks kept (so the offsets
    and line numbers stay)"""
    out = []
    i, n = 0, len(s)
    while i < n:
        if s.startswith('/*', i):
            j = s.find('*/', i + 2)
            j = n if j < 0 else j + 2
            out.append(re.sub(r'[^\n]', ' ', s[i:j]))
            i = j
        elif s.startswith('//', i):
            j = s.find('\n', i)
            j = n if j < 0 else j
            out.append(' ' * (j - i))
            i = j
        elif s[i] in '"\'':
            q, j = s[i], i + 1
            while j < n and s[j] != q:
                j += 2 if s[j] == '\\' else 1
            j = min(n, j + 1)
            out.append(q + re.sub(r'[^\n]', ' ', s[i + 1:j - 1]) + q)
            i = j
        else:
            out.append(s[i])
            i += 1
    return ''.join(out)


def args_at(s, open_paren):
    """the top-level arguments of the call whose ( is at open_paren, and
    the offset after its )"""
    depth, i, start, args = 0, open_paren, open_paren + 1, []
    while i < len(s):
        c = s[i]
        if c in '([{':
            depth += 1
        elif c in ')]}':
            depth -= 1
            if depth == 0:
                args.append(s[start:i].strip())
                return args, i + 1
        elif c == ',' and depth == 1:
            args.append(s[start:i].strip())
            start = i + 1
        i += 1
    return args, len(s)


def defines(s):
    d = {}
    for name, val in re.findall(r'^#define\s+(\w+)\s+([^\n/]+)', s, re.M):
        d[name] = val.strip()
    d.setdefault('SCREEN_W', '640')
    return d


def evaluate(expr, defs, depth=0):
    """an integer expression of numbers and the file's #defines, or None"""
    if depth > 8:
        return None
    e = expr
    for _ in range(8):
        names = set(re.findall(r'\b[A-Za-z_]\w*\b', e))
        if not names:
            break
        for nme in names:
            if nme not in defs:
                return None
            e = re.sub(r'\b%s\b' % nme, '(%s)' % defs[nme], e)
    if not re.fullmatch(r'[\d\s+\-*/()]+', e):
        return None
    try:
        return int(eval(e.replace('/', '//'), {'__builtins__': {}}))
    except Exception:
        return None


def functions(clean):
    """(name, start, end) of each function body at column 0"""
    out = []
    for m in re.finditer(r'^[A-Za-z_][^;{}=]*?\b(\w+)\s*\([^;{}]*\)\s*\n\{',
                         clean, re.M):
        start = m.end() - 1
        depth, i = 0, start
        while i < len(clean):
            if clean[i] == '{':
                depth += 1
            elif clean[i] == '}':
                depth -= 1
                if depth == 0:
                    break
            i += 1
        out.append((m.group(1), m.start(), i + 1))
    return out


def lint_text(path, text):
    """the problems in one file: (line, message)"""
    clean = strip_comments(text)
    lines = text.split('\n')
    opted = bool(OPT_IN.search(text[:4000]))
    file_screen = bool(SCREEN.search(text[:4000]))
    defs = defines(clean)
    probs = []

    def line_of(off):
        return clean.count('\n', 0, off) + 1

    def marked(l0, l1, rx):
        lo = max(0, l0 - 2)
        return any(rx.search(lines[k]) for k in range(lo, min(len(lines), l1)))

    for fname, f0, f1 in functions(clean):
        body = clean[f0:f1]
        rtl_vars = set(re.findall(r'\b(\w+)\s*=\s*[^;=]*\brtl_\w+\s*\(', body))
        # double mirroring: everywhere
        for m in SELF_MIRRORING.finditer(body):
            a, end = args_at(body, m.end() - 1)
            if any(re.search(r'\brtl_\w+\s*\(', x) for x in a):
                probs.append((line_of(f0 + m.start()),
                              'double mirroring: rtl_* passed to %s(), which '
                              'mirrors itself (pass LTR coordinates)' %
                              m.group(1)))
        if not opted:
            continue
        fn_text = '\n'.join(lines[line_of(f0) - 1:line_of(f1)])
        # a helper that draws at a place its caller has mirrored already
        # (hints.c's glyphs, drawn at M(x)): its x and shapes are not its own
        placed = bool(PLACED.search(fn_text))
        for m in ([] if placed else CALL_RE.finditer(body)):
            call = m.group(1)
            if body[m.start() - 1:m.start()] in ('_',):
                continue
            a, end = args_at(body, m.end() - 1)
            xi, wi, how = CALLS[call]
            if len(a) <= xi:
                continue
            x = a[xi]
            l0, l1 = line_of(f0 + m.start()), line_of(f0 + end)
            if re.search(r'\brtl_\w+\s*\(|\bM\(', x):
                continue
            if re.fullmatch(r'\w+', x) and x in rtl_vars:
                continue
            if marked(l0, l1, SAME):
                continue
            xv = evaluate(x, defs)
            ok = False
            if how == 'centre':
                ok = xv == W // 2
            elif how in ('box', 'clip') and wi is not None and len(a) > wi:
                wv = evaluate(a[wi], defs)
                if xv is not None and wv is not None:
                    ok = (xv + wv == W - xv) if how == 'box' else \
                         (xv + wv == W)
            if not ok:
                probs.append((l0, 'raw x in %s(%s, ...): use rtl_* (or mark '
                              'the line /* rtl: same - why */)' %
                              (call, x[:40])))
        # shapes: their points through rtl_points
        for m in ([] if placed else
                  re.finditer(r'\b(gfx_triangle|gfx_stroke)\s*\(', body)):
            a, _ = args_at(body, m.end() - 1)
            pts = re.sub(r'^&', '', a[0]) if a else ''
            pts = re.split(r'[\[\s]', pts)[0]
            if not re.search(r'\brtl_points\s*\(\s*&?%s\b' % re.escape(pts),
                             body) and not marked(
                                 line_of(f0 + m.start()),
                                 line_of(f0 + m.start()) + 1, SAME):
                probs.append((line_of(f0 + m.start()),
                              '%s(%s): its points are not passed through '
                              'rtl_points() in %s()' % (m.group(1), pts,
                                                        fname)))
        # the D-pad's sides (a function marked rtl: screen keeps them)
        if (re.search(r'\bK_(LEFT|RIGHT)\b', body) and
                not re.search(r'\brtl_key\s*\(', body) and not file_screen and
                not SCREEN.search(fn_text)):
            probs.append((line_of(f0), 'K_LEFT/K_RIGHT in %s() with no '
                          'rtl_key() (or /* rtl: screen */ for a layout '
                          'that stays left to right)' % fname))
    return opted, probs


def opted_files(src):
    out = []
    for f in sorted(os.listdir(src)):
        if f.endswith('.c'):
            t = open(os.path.join(src, f), encoding='utf-8',
                     errors='replace').read()
            if OPT_IN.search(t[:4000]):
                out.append(f)
    return out


# ------------------------------------------------------------ self-test
GOOD = r'''/* rtl: mirrored */
#define PANEL_X 100
#define PANEL_W 440
static void a(void)
{
	int x = rtl_x(10, 50), cx;
	float p[6] = { 0 };

	gfx_fill(x, 0, 50, 10, 0);
	gfx_fill(rtl_x(10, 50), 0, 50, 10, 0);
	gfx_fill(0, 0, 640, 10, 0);
	gfx_round_rect(PANEL_X, 0, PANEL_W, 10, 4, 0);
	gfx_set_clip(0, 0, 640, 480);
	gfx_text_center(320, 10, 16, 0, "x");
	rtl_text_start(10, 10, 16, 0, "x");
	gfx_text(10, 10, 16, 0, "x");	/* rtl: same - a number */
	rtl_points(p, 3);
	gfx_triangle(p, 0);
	cx = 1;
	(void)cx;
	lk_row_back_g(g, 10, 390, 78, 1);
}
static int k(int key)
{
	switch (rtl_key(key)) {
	case K_LEFT:
		return 1;
	}
	return 0;
}
static void glyph(int x, int y)
{
	float p[6] = { 0 };

	/* rtl: placed - x is the caller's M(x) */
	gfx_round_rect(x, y, 20, 10, 4, 0);
	gfx_triangle(p, 0);
}
'''
BAD = r'''/* rtl: mirrored */
static void a(void)
{
	float p[6] = { 0 };

	gfx_fill(10, 0, 50, 10, 0);
	gfx_text(10, 10, 16, 0, "x");
	gfx_text_right(630, 10, 16, 0, "x");
	icon_draw(ICON_CHEVRON, 600, 10, 16, 0);
	gfx_circle(100, 10, 4, 0);
	gfx_triangle(p, 0);
}
static int k(int key)
{
	return key == K_LEFT;
}
'''
DOUBLE = r'''static void a(void)
{
	lk_row_back_g(g, rtl_x(10, 380), 390, 78, 1);
}
'''


def selftest():
    ok = True
    _, p = lint_text('good.c', GOOD)
    if p:
        print('FAIL: rtl-lint self-test: the good file is flagged: %s' % p)
        ok = False
    _, p = lint_text('bad.c', BAD)
    want = 7	# fill, text, text_right, icon, circle, triangle, K_LEFT
    if len(p) != want:
        print('FAIL: rtl-lint self-test: the bad file: %d problems, not %d: '
              '%s' % (len(p), want, p))
        ok = False
    _, p = lint_text('double.c', DOUBLE)
    if len(p) != 1 or 'double mirroring' not in p[0][1]:
        print('FAIL: rtl-lint self-test: double mirroring not caught: %s' % p)
        ok = False
    print('rtl-lint self-test: %s' % ('ok' if ok else 'FAILED'))
    return ok


def main():
    ap = argparse.ArgumentParser(description='the right-to-left lint')
    ap.add_argument('--src', default=SRC)
    ap.add_argument('--selftest', action='store_true')
    ap.add_argument('--list', action='store_true')
    ap.add_argument('files', nargs='*')
    a = ap.parse_args()
    if a.selftest:
        return 0 if selftest() else 1
    if a.list:
        for f in opted_files(a.src):
            print(f)
        return 0
    files = a.files or sorted(f for f in os.listdir(a.src) if f.endswith('.c'))
    total, opted = 0, 0
    for f in files:
        path = f if os.path.isabs(f) or os.path.exists(f) else \
            os.path.join(a.src, f)
        t = open(path, encoding='utf-8', errors='replace').read()
        o, probs = lint_text(path, t)
        opted += o
        for line, msg in probs:
            print('%s:%d: %s' % (os.path.relpath(path, ROOT), line, msg))
        total += len(probs)
    print('rtl-lint: %d files, %d marked mirrored, %d problems' %
          (len(files), opted, total))
    return 1 if total else 0


if __name__ == '__main__':
    sys.exit(main())

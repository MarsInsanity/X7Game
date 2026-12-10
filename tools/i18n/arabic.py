# SPDX-License-Identifier: GPL-3.0-or-later
"""
arabic.py - the frontend's Arabic shaping and bidi, in Python: the
reference the C code (br2-external/package/x7-frontend/src/textshape.c)
is tested against, what check.py measures Arabic with, and what
mkfont_cjk.py --arabic bakes (the glyphs the shaper can produce).

Shaping: the letters of Modern Standard Arabic, U+0621..U+064A, take
their contextual form (isolated, final, initial, medial: Arabic
Presentation Forms-B) from their Unicode joining types (ArabicShaping.txt:
D dual, R right, U none, C join-causing, T transparent). Lam followed by
an alef (plain, madda, hamza above or below) becomes one of the four
lam-alef ligatures. Tashkeel and the other marks are transparent for
joining and are not drawn (presentation forms cannot place them).
ZWJ (join-causing) and ZWNJ (non-joining) act and are not drawn; so are
LRM, RLM and ALM. Other letters (Persian, Urdu ...) are drawn as they are.

Bidi: a simplified UAX #9 for one line of UI text: no explicit
embeddings or isolates. The paragraph's direction is its first strong
character's (LRM and RLM count), else the UI's. Rules W1-W7, N0 (paired
() [] {}, without its mark rule), N1-N2, I1-I2, L1 (trailing spaces) and
L2, and bracket mirroring on odd levels.

    python3 tools/i18n/arabic.py TEXT...   shows each line as drawn
"""
import sys

# base: (joining type, isolated, final, initial, medial); 0 = no such form
FORMS = {
    0x0621: ('U', 0xFE80, 0, 0, 0),
    0x0622: ('R', 0xFE81, 0xFE82, 0, 0),
    0x0623: ('R', 0xFE83, 0xFE84, 0, 0),
    0x0624: ('R', 0xFE85, 0xFE86, 0, 0),
    0x0625: ('R', 0xFE87, 0xFE88, 0, 0),
    0x0626: ('D', 0xFE89, 0xFE8A, 0xFE8B, 0xFE8C),
    0x0627: ('R', 0xFE8D, 0xFE8E, 0, 0),
    0x0628: ('D', 0xFE8F, 0xFE90, 0xFE91, 0xFE92),
    0x0629: ('R', 0xFE93, 0xFE94, 0, 0),
    0x062A: ('D', 0xFE95, 0xFE96, 0xFE97, 0xFE98),
    0x062B: ('D', 0xFE99, 0xFE9A, 0xFE9B, 0xFE9C),
    0x062C: ('D', 0xFE9D, 0xFE9E, 0xFE9F, 0xFEA0),
    0x062D: ('D', 0xFEA1, 0xFEA2, 0xFEA3, 0xFEA4),
    0x062E: ('D', 0xFEA5, 0xFEA6, 0xFEA7, 0xFEA8),
    0x062F: ('R', 0xFEA9, 0xFEAA, 0, 0),
    0x0630: ('R', 0xFEAB, 0xFEAC, 0, 0),
    0x0631: ('R', 0xFEAD, 0xFEAE, 0, 0),
    0x0632: ('R', 0xFEAF, 0xFEB0, 0, 0),
    0x0633: ('D', 0xFEB1, 0xFEB2, 0xFEB3, 0xFEB4),
    0x0634: ('D', 0xFEB5, 0xFEB6, 0xFEB7, 0xFEB8),
    0x0635: ('D', 0xFEB9, 0xFEBA, 0xFEBB, 0xFEBC),
    0x0636: ('D', 0xFEBD, 0xFEBE, 0xFEBF, 0xFEC0),
    0x0637: ('D', 0xFEC1, 0xFEC2, 0xFEC3, 0xFEC4),
    0x0638: ('D', 0xFEC5, 0xFEC6, 0xFEC7, 0xFEC8),
    0x0639: ('D', 0xFEC9, 0xFECA, 0xFECB, 0xFECC),
    0x063A: ('D', 0xFECD, 0xFECE, 0xFECF, 0xFED0),
    0x0640: ('C', 0x0640, 0x0640, 0x0640, 0x0640),   # tatweel
    0x0641: ('D', 0xFED1, 0xFED2, 0xFED3, 0xFED4),
    0x0642: ('D', 0xFED5, 0xFED6, 0xFED7, 0xFED8),
    0x0643: ('D', 0xFED9, 0xFEDA, 0xFEDB, 0xFEDC),
    0x0644: ('D', 0xFEDD, 0xFEDE, 0xFEDF, 0xFEE0),
    0x0645: ('D', 0xFEE1, 0xFEE2, 0xFEE3, 0xFEE4),
    0x0646: ('D', 0xFEE5, 0xFEE6, 0xFEE7, 0xFEE8),
    0x0647: ('D', 0xFEE9, 0xFEEA, 0xFEEB, 0xFEEC),
    0x0648: ('R', 0xFEED, 0xFEEE, 0, 0),
    0x0649: ('D', 0xFEEF, 0xFEF0, 0xFBE8, 0xFBE9),   # alef maksura
    0x064A: ('D', 0xFEF1, 0xFEF2, 0xFEF3, 0xFEF4),
}
# lam + this alef: (isolated, final) ligature
LAM = 0x0644
LAM_ALEF = {0x0622: (0xFEF5, 0xFEF6), 0x0623: (0xFEF7, 0xFEF8),
            0x0625: (0xFEF9, 0xFEFA), 0x0627: (0xFEFB, 0xFEFC)}
ZWNJ, ZWJ, LRM, RLM, ALM = 0x200C, 0x200D, 0x200E, 0x200F, 0x061C
# the marks: transparent, not drawn
MARKS = [(0x0610, 0x061A), (0x064B, 0x065F), (0x0670, 0x0670),
         (0x06D6, 0x06DC), (0x06DF, 0x06E4), (0x06E7, 0x06E8),
         (0x06EA, 0x06ED)]
# brackets that turn round on a right-to-left level
MIRROR = {0x28: 0x29, 0x29: 0x28, 0x3C: 0x3E, 0x3E: 0x3C, 0x5B: 0x5D,
          0x5D: 0x5B, 0x7B: 0x7D, 0x7D: 0x7B, 0xAB: 0xBB, 0xBB: 0xAB,
          0x2039: 0x203A, 0x203A: 0x2039}


def is_mark(cp):
    return any(a <= cp <= b for a, b in MARKS)


def jtype(cp):
    if cp in FORMS:
        return FORMS[cp][0]
    if is_mark(cp) or cp in (LRM, RLM, ALM):
        return 'T'
    if cp == ZWJ:
        return 'C'
    return 'U'


def shape(text):
    """[(drawn code point or 0, the original)] in logical order."""
    cps = [ord(c) for c in text]
    jt = [jtype(c) for c in cps]
    n = len(cps)
    out = [[c, c] for c in cps]
    skip = set()
    for i in range(n):
        c = cps[i]
        if jt[i] == 'T' or c in (ZWJ, ZWNJ):
            out[i][0] = 0
            continue
        if i in skip:
            out[i][0] = 0       # the alef of a lam-alef
            continue
        if c not in FORMS:
            continue
        p = i - 1
        while p >= 0 and jt[p] == 'T':
            p -= 1
        q = i + 1
        while q < n and jt[q] == 'T':
            q += 1
        jp = jt[i] in 'DRC' and p >= 0 and jt[p] in 'DC'
        jn = jt[i] in 'DC' and q < n and jt[q] in 'DRC'
        if c == LAM and q < n and cps[q] in LAM_ALEF:
            out[i][0] = LAM_ALEF[cps[q]][1 if jp else 0]
            skip.add(q)
            continue
        _, iso, fin, ini, med = FORMS[c]
        f = med if jp and jn else fin if jp else ini if jn else iso
        out[i][0] = f or iso
    return [tuple(x) for x in out]


def drawn_cps(text):
    return {d for d, _ in shape(text) if d}


def all_forms():
    """Every code point the shaper can draw for an Arabic letter."""
    out = set()
    for _, iso, fin, ini, med in FORMS.values():
        out |= {f for f in (iso, fin, ini, med) if f}
    for pair in LAM_ALEF.values():
        out |= set(pair)
    return out


# ----------------------------------------------------------------- bidi

def bidi_class(cp):
    if 0x30 <= cp <= 0x39 or cp in (0xB2, 0xB3, 0xB9) or \
            0x06F0 <= cp <= 0x06F9:
        return 'EN'
    if 0x0660 <= cp <= 0x0669 or cp in (0x066B, 0x066C) or \
            0x0600 <= cp <= 0x0605:
        return 'AN'
    if cp in (0x2B, 0x2D):
        return 'ES'
    if cp in (0x23, 0x24, 0x25, 0xA2, 0xA3, 0xA4, 0xA5, 0xB0, 0xB1, 0x066A,
              0x2030, 0x2031) or 0x20A0 <= cp <= 0x20CF:
        return 'ET'
    if cp in (0x2C, 0x2E, 0x2F, 0x3A, 0xA0, 0x060C, 0x202F):
        return 'CS'
    if cp == 0x20 or 0x2000 <= cp <= 0x200A:
        return 'WS'
    if cp == LRM:
        return 'L'
    if cp == RLM:
        return 'R'
    if cp == ALM:
        return 'AL'
    if is_mark(cp):
        return 'NSM'
    if cp in (ZWJ, ZWNJ):
        return 'BN'
    if 0x0590 <= cp <= 0x05FF or 0x07C0 <= cp <= 0x085F or \
            0xFB1D <= cp <= 0xFB4F:
        return 'R'
    if 0x0600 <= cp <= 0x07BF or 0x0860 <= cp <= 0x08FF or \
            0xFB50 <= cp <= 0xFDFF or 0xFE70 <= cp <= 0xFEFF:
        return 'AL'
    if cp < 0x80:
        return 'L' if chr(cp).isalpha() else 'ON'
    if 0xA1 <= cp <= 0xBF or cp in (0xD7, 0xF7) or \
            0x2010 <= cp <= 0x2027 or 0x2032 <= cp <= 0x205E or \
            0x2190 <= cp <= 0x2BFF:
        return 'ON'
    return 'L'


RTL_LANGS = {'ar'}


def first_strong(text):
    """1 when the text's first strong character is right to left, 0 when
    it is left to right, None without one (textshape.c's ts_direction():
    the first 640 characters, those a line's layout looks at)."""
    for c in text[:640]:
        b = bidi_class(ord(c))
        if b == 'L':
            return 0
        if b in ('R', 'AL'):
            return 1
    return None


# the paired brackets (BD16): opening -> closing
OPEN = {0x28: 0x29, 0x5B: 0x5D, 0x7B: 0x7D}


def bracket_pairs(cps, t):
    """(opening, closing) index pairs, by the opening's position; at most
    63 open at once (more: the rest of the line has no pairs)."""
    stack, pairs = [], []
    for i, c in enumerate(cps):
        if t[i] != 'ON':
            continue
        if c in OPEN:
            if len(stack) == 63:
                break
            stack.append((OPEN[c], i))
        else:
            for k in range(len(stack) - 1, -1, -1):
                if stack[k][0] == c:
                    pairs.append((stack[k][1], i))
                    del stack[k:]
                    break
    return sorted(pairs)


def levels(cls, default_rtl, force=None, cps=None):
    """The embedding level of each character, and the paragraph's (force:
    0 or 1, the paragraph's direction whatever the text says; cps: the
    code points, for the brackets)."""
    n = len(cls)
    para = force
    for c in cls:
        if para is None and c in ('L', 'R', 'AL'):
            para = 0 if c == 'L' else 1
            break
    if para is None:
        para = 1 if default_rtl else 0
    sos = 'R' if para else 'L'
    t = list(cls)
    # BN: as if not there (they take the type before them)
    for i in range(n):
        if t[i] in ('NSM', 'BN'):
            t[i] = t[i - 1] if i else sos
    last = sos
    for i in range(n):                    # W2
        if t[i] in ('L', 'R', 'AL'):
            last = t[i]
        elif t[i] == 'EN' and last == 'AL':
            t[i] = 'AN'
    t = ['R' if c == 'AL' else c for c in t]     # W3
    for i in range(1, n - 1):             # W4
        if t[i] == 'ES' and t[i - 1] == t[i + 1] == 'EN':
            t[i] = 'EN'
        elif t[i] == 'CS' and t[i - 1] == t[i + 1] and \
                t[i - 1] in ('EN', 'AN'):
            t[i] = t[i - 1]
    i = 0                                  # W5
    while i < n:
        if t[i] == 'ET':
            j = i
            while j < n and t[j] == 'ET':
                j += 1
            if (i > 0 and t[i - 1] == 'EN') or (j < n and t[j] == 'EN'):
                for k in range(i, j):
                    t[k] = 'EN'
            i = j
        else:
            i += 1
    t = ['ON' if c in ('ES', 'ET', 'CS') else c for c in t]   # W6
    last = sos
    for i in range(n):                    # W7
        if t[i] in ('L', 'R'):
            last = t[i]
        elif t[i] == 'EN' and last == 'L':
            t[i] = 'L'
    # N0: a bracket pair takes the paragraph's direction when its inside
    # has a strong character of it, else the inside's when the text before
    # the opening bracket goes that way too (numbers count as R)
    def strong(x):
        return 'L' if x == 'L' else 'R' if x in ('R', 'EN', 'AN') else None
    e = sos
    for o, c in bracket_pairs(cps or [], t):
        inside = {strong(t[k]) for k in range(o + 1, c)} - {None}
        if not inside:
            continue
        if e in inside:
            d = e
        else:
            before = sos
            for k in range(o - 1, -1, -1):
                if strong(t[k]):
                    before = strong(t[k])
                    break
            d = before if before != e else e
        t[o] = t[c] = d
    i = 0                                  # N1, N2
    while i < n:
        if t[i] in ('ON', 'WS'):
            j = i
            while j < n and t[j] in ('ON', 'WS'):
                j += 1
            before = sos if i == 0 else ('L' if t[i - 1] == 'L' else 'R')
            after = sos if j == n else ('L' if t[j] == 'L' else 'R')
            d = before if before == after else sos
            for k in range(i, j):
                t[k] = d
            i = j
        else:
            i += 1
    lv = []
    for c in t:                            # I1, I2
        if para == 0:
            lv.append(0 if c == 'L' else 1 if c == 'R' else 2)
        else:
            lv.append(1 if c == 'R' else 2)
    k = n                                  # L1: trailing spaces
    while k > 0 and cls[k - 1] in ('WS', 'BN', 'NSM'):
        k -= 1
    for i in range(k, n):
        lv[i] = para
    return lv, para


def visual(text, default_rtl=False, force=None):
    """The code points drawn, left to right."""
    sh = shape(text)
    cls = [bidi_class(o) for _, o in sh]
    lv, _ = levels(cls, default_rtl, force, [o for _, o in sh])
    idx = list(range(len(sh)))
    top = max(lv) if lv else 0
    lowest_odd = min([v for v in lv if v % 2] or [top + 1])
    for level in range(top, lowest_odd - 1, -1):      # L2
        i = 0
        while i < len(idx):
            if lv[idx[i]] >= level:
                j = i
                while j < len(idx) and lv[idx[j]] >= level:
                    j += 1
                idx[i:j] = idx[i:j][::-1]
                i = j
            else:
                i += 1
    out = []
    for i in idx:
        d = sh[i][0]
        if not d:
            continue
        if lv[i] % 2 and d in MIRROR:
            d = MIRROR[d]
        out.append(d)
    return out


def main(argv):
    for text in argv:
        print(' '.join('%04X' % c for c in visual(text)))
        print(''.join(chr(c) for c in visual(text)))


if __name__ == '__main__':
    main(sys.argv[1:])

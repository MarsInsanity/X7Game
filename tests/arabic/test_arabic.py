#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""
test_arabic.py - the Arabic shaping and bidi order: known answers for the
Python reference (tools/i18n/arabic.py), then the C engine
(textshape.c, through tsdump) against the reference on every
translation and a set of hard cases, in both UI directions.

    python3 -B tests/arabic/test_arabic.py TSDUMP
"""
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.join(HERE, '..', '..')
sys.path.insert(0, os.path.join(REPO, 'tools', 'i18n'))
import arabic  # noqa: E402

fails = 0


def ck(msg, cond):
    global fails
    print(('ok: ' if cond else 'FAIL: ') + msg)
    if not cond:
        fails += 1


def cps(s):
    return [ord(c) for c in s]


def known_answers():
    v = arabic.visual
    ck('lam-alef: "لا" is one glyph, U+FEFB', v('لا') == [0xFEFB])
    ck('lam-alef after a joining letter: "بلا" is beh initial, the final '
       'ligature', v('بلا') == [0xFEFC, 0xFE91])
    ck('the four lam-alefs (madda, hamza above, below, plain)',
       [v('ل' + a) for a in 'آأإا'] ==
       [[0xFEF5], [0xFEF7], [0xFEF9], [0xFEFB]])
    ck('"محمد": initial, medial, medial, final; drawn right to left',
       v('محمد') == [0xFEAA, 0xFEE4, 0xFEA4, 0xFEE3])
    ck('"سلام": the lam-alef joins the seen, the meem stands alone',
       v('سلام') == [0xFEE1, 0xFEFC, 0xFEB3])
    ck('a right-joining letter cuts the word: "دار" is three isolated '
       'forms', v('دار') == [0xFEAD, 0xFE8D, 0xFEA9])
    ck('ZWNJ stops the joining and is not drawn',
       v('ب‌ب') == [0xFE8F, 0xFE8F])
    ck('ZWJ makes the letter before it join forward and is not drawn',
       v('ب‍') == [0xFE91])
    ck('tashkeel is transparent for joining and not drawn',
       v('بَب') == [0xFE90, 0xFE91])
    ck('tatweel joins both sides', v('بـب') == [0xFE90, 0x0640, 0xFE91])
    ck('alef maksura medial (Presentation Forms-A)',
       v('بىب') == [0xFE90, 0xFBE9, 0xFE91])
    x7 = 'X7 Game 2.0'
    got = v('إصدار %s جاهز' % x7)
    ck('"X7 Game 2.0" inside Arabic stays left to right, the Arabic words '
       'right to left around it',
       got == [0xFEB0, 0xFEEB, 0xFE8E, 0xFE9F, 0x20] + cps(x7) +
       [0x20, 0xFEAD, 0xFE8D, 0xFEAA, 0xFEBB, 0xFE87])
    ck('Arabic inside English: the paragraph is left to right, the Arabic '
       'word turns', v('Hi سلام you') == cps('Hi ') +
       [0xFEE1, 0xFEFC, 0xFEB3] + cps(' you'))
    ck('a digit after Arabic letters is an Arabic number (W2): it goes '
       'with the Arabic run', v('Hi سلام 2') == cps('Hi 2 ') +
       [0xFEE1, 0xFEFC, 0xFEB3])
    ck('brackets mirror on a right-to-left level: "(لا)" shows as (..)',
       v('(لا)') == [0x28, 0xFEFB, 0x29])
    ck('paired brackets (N0): "(مرحبا)" after Arabic in an English line '
       'stays one Arabic piece, brackets the right way round',
       v('Go لا (مرحبا) end') == cps('Go ') +
       [0x28, 0xFE8E, 0xFE92, 0xFEA3, 0xFEAE, 0xFEE3, 0x29, 0x20, 0xFEFB] +
       cps(' end'))
    ck('paired brackets (N0): Latin inside stays with the English line',
       v('Go لا (ok) end') == cps('Go ') + [0xFEFB] + cps(' (ok) end'))
    ck('"(3)" in a right-to-left UI keeps its brackets the right way',
       v('(3)', default_rtl=True) == cps('(3)'))
    ck('European digits after Arabic letters keep their order',
       v('عدد 25') == cps('25 ') + [0xFEA9, 0xFEAA, 0xFECB])
    ck('Arabic-Indic digits keep their order',
       v('رقم ١٢') == [0x661, 0x662, 0x20, 0xFEE2, 0xFED7, 0xFEAD])
    ck('a time: "10:05 ص" shows the time then the mark at its left',
       v('10:05 ص') == [0xFEB9, 0x20] + cps('10:05'))
    ck('the trailing space takes the paragraph level (L1)',
       v('لا ') == [0x20, 0xFEFB])
    ck('RLM makes a Latin-first line right to left and is not drawn',
       v('‏FN (نقرة)') == [0x28, 0xFE93, 0xFEAE, 0xFED8, 0xFEE7, 0x29,
                                0x20] + cps('FN'))
    ck('no strong character: the UI\'s direction (paragraph level)',
       arabic.levels(['EN'], True)[1] == 1 and
       arabic.levels(['EN'], False)[1] == 0)
    ck('first_strong: Latin 0, Arabic 1, none None',
       (arabic.first_strong('a ب'), arabic.first_strong('3 ب'),
        arabic.first_strong('3 .')) == (0, 1, None))
    forms = arabic.all_forms()
    ck('all_forms(): every contextual form and ligature (%d), no base '
       'letter' % len(forms),
       len(forms) == 128 and not any(0x0621 <= c <= 0x064A and c != 0x0640
                                     for c in forms))


def corpus():
    """every translation (each plural form), and the hard cases"""
    out = []
    d = os.path.join(REPO, 'assets', 'i18n')
    for f in sorted(os.listdir(d)):
        if not f.endswith('.tsv'):
            continue
        for line in open(os.path.join(d, f), encoding='utf-8'):
            if line.startswith('#') or '\t' not in line:
                continue
            k, val = line.rstrip('\n').split('\t', 1)
            out.append(k)
            out += val.split(' | ')
    out += ['لا', 'بلا', 'سلام عليكم', 'إصدار X7 Game 2.0 جاهز',
            '(مرحبا) [عالم] {x} <y>', '«لعبة»', '‹ رجوع ›', 'a‹b›',
            'ب‌ب', 'ب‍ب', '‍ب', 'بَبُّ', 'ـ', 'بـــب',
            'عدد: 1,234.5 - 10% +3 $4 #5', '١٢٣ + ٤', 'x ١٢ y', '12:30 م',
            '‏X7DATA (بطاقة SD)', '‎لا', 'שלום עולם', 'a שלום b',
            '؟؛،', 'ڤيديو پ', 'لأ لإ لآ', 'للا', 'ل', 'ا', '', ' ', '   ب   ',
            'Hello world', '(3)', '-5', '1.5 GB', '%d%% / %s',
            'مرحبا؜عالم', 'A‏B', 'ب ' * 300,
            'Go لا (مرحبا) end', 'x (a [ب) c] d', 'ب (( x )) ي', '(]',
            'a ' + '(' * 70 + 'ب' + ')' * 70, '{ب [a (ج) b] د}', 'ب (1)']
    return out


def compare(tsdump):
    lines = [s for s in corpus() if '\n' not in s]
    data = ''.join(s + '\n' for s in lines).encode('utf-8')
    for name, rtl in (('ltr', False), ('rtl', True)):
        got = subprocess.run([tsdump, name], input=data, capture_output=True,
                             check=True).stdout.decode().splitlines()
        bad = []
        for s, g in zip(lines, got):
            sh = arabic.shape(s)
            _, para = arabic.levels([arabic.bidi_class(o) for _, o in sh],
                                    rtl)
            want = 'P%d:' % para + ''.join(' %04X' % c
                                           for c in arabic.visual(s, rtl))
            if g != want:
                bad.append((s, g, want))
        ck('C and Python agree on %d lines, %s UI' % (len(lines), name),
           len(got) == len(lines) and not bad)
        for s, g, w in bad[:5]:
            print('   %r\n     C  %s\n     py %s' % (s, g, w))


def main(argv):
    known_answers()
    if argv:
        compare(argv[0])
    return 1 if fails else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

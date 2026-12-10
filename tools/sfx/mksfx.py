#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""mksfx.py - the frontend's UI sounds (assets/sfx/*.wav), synthesised.

    mksfx.py [-o DIR]        write the clips (default: assets/sfx)
    mksfx.py --check [DIR]   exit 1 if DIR's clips are not exactly what
                             would be written (missing, extra or different)
    mksfx.py --list          the clips, their sizes and durations

The owner's style: soft clicks - short, subtle ticks and pops, made by us.
Every clip is made here from sines, a sweep or two and filtered noise, so
they are ours (GPL like the rest, no samples from anywhere), small (16-bit
mono at 22.05 kHz: x7-frontend resamples to what the card plays) and the
same on every machine: the maths is +, -, *, / and floor on IEEE doubles
only (sine and exp are series written out here, the noise an integer
LCG), which Python rounds the same everywhere, so --check compares bytes.

Why the clips are committed and not made at build time: they are assets
to listen to and review like a picture (a change of sound is a change in
the repository, heard before it ships); the build then needs no synthesis
and cannot change a sound by itself. tests/sfx/run-tests.sh runs --check,
so the files are always what this script makes.

A clip is <action>-<variant>.wav; the actions and their variants are
x7-frontend's sfx.c table, which must name the same files.
"""
import argparse
import io
import math
import os
import sys
import wave

SR = 22050
TWO_PI = 6.283185307179586
PI = 3.141592653589793

# ------------------------------------------------------------ exact maths

_FACT = [1.0]
for _i in range(1, 30):
    _FACT.append(_FACT[-1] * _i)


def dsin(x):
    """sin(x) with basic operations only: x brought into -pi..pi, then
    r - r^3/3! + ... up to r^23/23! (|error| < 1e-12)"""
    k = math.floor(x / TWO_PI + 0.5)
    r = x - k * TWO_PI
    r2 = r * r
    term = r
    total = r
    n = 1
    while n < 23:
        term = -term * r2 / ((n + 1) * (n + 2))
        total += term
        n += 2
    return total


def dexp(x):
    """exp(x) with basic operations only"""
    n = 0
    while abs(x) > 0.5:
        x = x / 2.0
        n += 1
    term = 1.0
    total = 1.0
    for i in range(1, 16):
        term = term * x / i
        total += term
    for _ in range(n):
        total = total * total
    return total


class Noise:
    """white noise in -1..1 from a 32-bit LCG (Numerical Recipes')"""

    def __init__(self, seed):
        self.s = seed & 0xFFFFFFFF

    def __call__(self):
        self.s = (self.s * 1664525 + 1013904223) & 0xFFFFFFFF
        return (self.s >> 8) / 8388608.0 - 1.0


# ------------------------------------------------------- building blocks

def length(ms):
    return int(SR * ms / 1000.0)


def silence(ms):
    return [0.0] * length(ms)


def env(i, attack, tau):
    """a linear attack of attack samples, then an exponential decay with
    time constant tau samples"""
    if i < attack:
        return (i + 1.0) / attack
    return dexp(-(i - attack) / tau)


def tone(f0, f1, ms, attack_ms=0.5, tau_ms=20.0, harm=()):
    """a sine sweeping linearly f0 -> f1 over ms; harm: (multiple, level)
    partials on top"""
    n = length(ms)
    a = max(1, length(attack_ms))
    tau = max(1.0, SR * tau_ms / 1000.0)
    out = []
    ph = 0.0
    for i in range(n):
        f = f0 + (f1 - f0) * i / n
        ph += TWO_PI * f / SR
        v = dsin(ph)
        for mult, lvl in harm:
            v += lvl * dsin(ph * mult)
        out.append(v * env(i, a, tau))
    return out


def noise(ms, seed, attack_ms=0.3, tau_ms=3.0):
    n = length(ms)
    a = max(1, length(attack_ms))
    tau = max(1.0, SR * tau_ms / 1000.0)
    rnd = Noise(seed)
    return [rnd() * env(i, a, tau) for i in range(n)]


def lowpass(x, fc):
    """one pole; fc in Hz"""
    k = 1.0 - dexp(-TWO_PI * fc / SR)
    y = 0.0
    out = []
    for v in x:
        y += k * (v - y)
        out.append(y)
    return out


def highpass(x, fc):
    lp = lowpass(x, fc)
    return [a - b for a, b in zip(x, lp)]


def band(x, lo, hi):
    return lowpass(highpass(x, lo), hi)


def at(ms, clip):
    """clip starting ms in"""
    return silence(ms) + clip


def scale(clip, k):
    return [v * k for v in clip]


def mix(*clips):
    n = max(len(c) for c in clips)
    out = [0.0] * n
    for c in clips:
        for i, v in enumerate(c):
            out[i] += v
    return out


def finish(clip, peak):
    """to peak (of full scale), a 0.5 ms fade in and a 3 ms fade out, so
    no clip starts or ends with a step"""
    m = max(abs(v) for v in clip) or 1.0
    k = peak / m
    n = len(clip)
    fi, fo = max(1, length(0.5)), max(1, length(3))
    out = []
    for i, v in enumerate(clip):
        g = k
        if i < fi:
            g *= (i + 1.0) / fi
        if n - i <= fo:
            g *= (n - i - 1.0) / fo
        out.append(v * g)
    return out


# levels (of full scale): the UI's ticks well under the games' sounds
QUIET, SOFT, MID, FULL = 0.25, 0.32, 0.45, 0.63

# --------------------------------------------------------------- the clips


def tick():
    return finish(mix(band(noise(25, 11, 0.3, 2.5), 2500, 7000),
                      scale(tone(3200, 3200, 25, 0.3, 3), 0.4)), QUIET)


def pip():
    return finish(tone(2000, 2000, 30, 1, 6, harm=((2, 0.15),)), QUIET)


def wood():
    return finish(mix(tone(1100, 1100, 30, 0.5, 5),
                      scale(tone(1650, 1650, 30, 0.5, 3), 0.5),
                      scale(lowpass(noise(30, 12, 0.2, 1), 3000), 0.8)),
                  QUIET)


def pop(up=True):
    f0, f1 = (500, 1100) if up else (1100, 500)
    return finish(tone(f0, f1, 55, 1, 15, harm=((2, 0.1),)), SOFT)


def bloop(up=True):
    a, b = (660, 990) if up else (990, 660)
    return finish(mix(tone(a, a, 40, 1, 12), at(30, tone(b, b, 45, 1, 15))),
                  SOFT)


def tap(up=True):
    f0, f1 = (240, 160) if up else (200, 130)
    return finish(mix(tone(f0, f1, 50, 0.5, 12),
                      scale(lowpass(noise(50, 13, 0.2, 1.5), 4000), 0.6)),
                  SOFT)


def swish():
    n = noise(80, 14, 15, 25)
    return finish(band(n, 900, 5000), QUIET)


def double_tick():
    a = mix(band(noise(20, 15, 0.3, 2), 2000, 6000),
            scale(tone(2600, 2600, 20, 0.3, 3), 0.4))
    b = mix(band(noise(20, 16, 0.3, 2), 2500, 7000),
            scale(tone(3400, 3400, 20, 0.3, 3), 0.4))
    return finish(mix(a, at(28, b)), QUIET)


def slide_tone():
    return finish(tone(800, 1500, 70, 4, 30), QUIET)


def snap():
    return finish(mix(highpass(noise(22, 17, 0.2, 1.2), 3000),
                      scale(tone(2600, 2600, 22, 0.2, 2), 0.6)), SOFT)


def pip_pip():
    return finish(mix(tone(1500, 1500, 30, 1, 6),
                      at(30, tone(2250, 2250, 30, 1, 6))), QUIET)


def click_ui():
    t = lowpass(noise(10, 18, 0.1, 1), 5000)
    return finish(mix(t, at(6, scale(t, 0.7)),
                      scale(tone(3500, 3500, 30, 0.2, 4), 0.5)), SOFT)


def thud():
    return finish(mix(tone(150, 110, 70, 1, 25),
                      scale(lowpass(noise(70, 19, 0.5, 6), 600), 0.7)), MID)


def knock():
    k = mix(tone(280, 260, 40, 0.5, 10),
            scale(lowpass(noise(40, 20, 0.2, 2), 2000), 0.4))
    return finish(mix(k, at(45, scale(k, 0.8))), SOFT)


def low_tick():
    return finish(mix(lowpass(noise(35, 21, 0.3, 3), 1500),
                      tone(600, 600, 35, 0.5, 5)), QUIET)


def note(f, ms, tau_ms, attack_ms=2):
    return tone(f, f, ms, attack_ms, tau_ms, harm=((2, 0.2), (3, 0.05)))


C5, E5, G5, B5 = 523.25, 659.26, 783.99, 987.77
C6, E6, G6 = 1046.5, 1318.51, 1567.98


def chime(up=True):
    a, b = (C6, G6) if up else (G6, C6)
    return finish(mix(note(a, 260, 120), at(90, note(b, 290, 130))), MID)


def plug_pop(up=True):
    f0, f1 = (440, 880) if up else (880, 440)
    end = 1320 if up else 330
    return finish(mix(tone(f0, f1, 60, 1, 30),
                      at(60, note(end, 100, 40))), MID)


def thump():
    return finish(mix(tone(120, 55, 220, 1, 60),
                      scale(lowpass(noise(80, 22, 0.5, 15), 1200), 0.8)), FULL)


def smack():
    return finish(mix(scale(lowpass(noise(150, 23, 0.3, 20), 3500), 0.9),
                      tone(180, 140, 150, 0.5, 30)), FULL)


def boing():
    n = length(350)
    out = []
    ph = 0.0
    for i in range(n):
        t = i / SR
        f = 220.0 * (1.0 + 0.3 * dsin(TWO_PI * 18 * t) * dexp(-t / 0.15))
        ph += TWO_PI * f / SR
        out.append(dsin(ph) * env(i, length(2), SR * 0.18))
    return finish(out, MID)


def spring():
    return finish(tone(300, 900, 140, 2, 70, harm=((2, 0.1),)), MID)


def chirp():
    return finish(tone(500, 1200, 60, 1, 40, harm=((3, 0.3),)), SOFT)


def blip():
    return finish(mix(tone(880, 880, 40, 1, 20),
                      at(40, tone(1320, 1320, 40, 1, 20))), SOFT)


def coin():
    return finish(mix(note(B5, 70, 60, 1), at(60, note(E6, 200, 90, 1))), MID)


def sparkle():
    return finish(mix(note(1760, 100, 40, 1), at(40, note(2349.3, 100, 40, 1)),
                      at(80, note(2637, 140, 50, 1))), SOFT)


def ping():
    return finish(tone(1568, 1568, 110, 1, 50, harm=((2, 0.15),)), SOFT)


def crunch():
    return finish(mix(scale(lowpass(noise(260, 24, 0.5, 60), 2500), 0.9),
                      tone(90, 70, 260, 1, 80)), FULL)


def bonk():
    return finish(mix(tone(330, 180, 160, 0.5, 50),
                      scale(lowpass(noise(30, 25, 0.2, 2), 4000), 0.5)), MID)


def heavy_thud():
    return finish(mix(tone(100, 60, 250, 1, 90),
                      scale(lowpass(noise(120, 26, 0.5, 20), 400), 0.8)), FULL)


def fall():
    return finish(tone(880, 220, 700, 5, 350, harm=((2, 0.1),)), MID)


def tune():
    return finish(mix(note(G5, 200, 120), at(180, note(E5, 200, 120)),
                      at(360, note(C5, 560, 260))), MID)


def sad_bloop():
    return finish(mix(tone(523, 500, 200, 2, 80), at(200, tone(392, 375, 200, 2, 80)),
                      at(400, tone(262, 240, 300, 2, 120))), MID)


def slide_noise():
    n = band(noise(270, 27, 120, 60), 600, 2500)
    rum = scale(tone(300, 260, 270, 120, 60), 0.15)
    return finish(mix(n, rum), SOFT)


def glide():
    return finish(mix(tone(300, 600, 250, 60, 120),
                      scale(band(noise(250, 28, 60, 80), 800, 3000), 0.3)),
                  SOFT)


def click_cart():
    t = highpass(noise(12, 29, 0.1, 1.5), 2000)
    return finish(mix(t, at(9, scale(t, 0.8)),
                      scale(tone(3800, 3800, 60, 0.2, 6), 0.5)), MID)


def snap_cart():
    return finish(mix(tone(2200, 2200, 60, 0.2, 4),
                      tone(300, 260, 60, 0.5, 6),
                      scale(highpass(noise(10, 30, 0.1, 1), 2500), 0.6)), MID)


# action -> [(variant, maker)], the order of sfx.c's table (the first is
# the default)
CLIPS = [
    ('move', [('tick', tick), ('pip', pip), ('wood', wood)]),
    ('open', [('pop', pop), ('bloop', bloop), ('tap', tap)]),
    ('back', [('pop', lambda: pop(False)), ('bloop', lambda: bloop(False)),
              ('tap', lambda: tap(False))]),
    ('tab', [('swish', swish), ('tick', double_tick), ('slide', slide_tone)]),
    ('toggle', [('snap', snap), ('pip', pip_pip), ('click', click_ui)]),
    ('bump', [('thud', thud), ('knock', knock), ('tick', low_tick)]),
    ('plug', [('chime', chime), ('pop', plug_pop)]),
    ('unplug', [('chime', lambda: chime(False)),
                ('pop', lambda: plug_pop(False))]),
    ('punch', [('thump', thump), ('smack', smack), ('boing', boing)]),
    ('hop', [('spring', spring), ('chirp', chirp), ('blip', blip)]),
    ('collect', [('coin', coin), ('sparkle', sparkle), ('pip', ping)]),
    ('hit', [('crunch', crunch), ('bonk', bonk), ('thud', heavy_thud)]),
    ('gameover', [('fall', fall), ('tune', tune), ('bloop', sad_bloop)]),
    ('slide', [('slide', slide_noise), ('glide', glide)]),
    ('click', [('click', click_cart), ('snap', snap_cart)]),
]


def wav_bytes(clip):
    b = io.BytesIO()
    w = wave.open(b, 'wb')
    w.setnchannels(1)
    w.setsampwidth(2)
    w.setframerate(SR)
    data = bytearray()
    for v in clip:
        s = int(round(v * 32767.0))
        s = -32768 if s < -32768 else 32767 if s > 32767 else s
        data += (s & 0xFFFF).to_bytes(2, 'little')
    w.writeframes(bytes(data))
    w.close()
    return b.getvalue()


def all_clips():
    for action, variants in CLIPS:
        for variant, make in variants:
            yield '%s-%s.wav' % (action, variant), wav_bytes(make())


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    default = os.path.normpath(os.path.join(here, '..', '..', 'assets', 'sfx'))
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('-o', '--out', default=default)
    ap.add_argument('--check', nargs='?', const=default)
    ap.add_argument('--list', action='store_true')
    a = ap.parse_args()
    clips = dict(all_clips())
    if a.list:
        for name, data in clips.items():
            n = (len(data) - 44) // 2
            print('%-22s %6d bytes %5.0f ms' % (name, len(data), 1000.0 * n / SR))
        return 0
    if a.check:
        have = {f for f in os.listdir(a.check) if f.endswith('.wav')} \
            if os.path.isdir(a.check) else set()
        bad = sorted(set(clips) ^ have)
        for name, data in clips.items():
            if name in have and open(os.path.join(a.check, name),
                                     'rb').read() != data:
                bad.append(name)
        for name in bad:
            print('mksfx: %s is not what this script makes' % name,
                  file=sys.stderr)
        print('mksfx: %d clips %s' % (len(clips), 'differ' if bad else 'ok'))
        return 1 if bad else 0
    os.makedirs(a.out, exist_ok=True)
    for f in os.listdir(a.out):
        if f.endswith('.wav') and f not in clips:
            os.remove(os.path.join(a.out, f))
    for name, data in clips.items():
        with open(os.path.join(a.out, name), 'wb') as f:
            f.write(data)
    print('mksfx: %d clips in %s' % (len(clips), a.out))
    return 0


if __name__ == '__main__':
    sys.exit(main())

#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""mksfx.py - the frontend's UI sounds (assets/sfx/*.wav), synthesised.

    mksfx.py [-o DIR]        write the clips (default: assets/sfx)
    mksfx.py --check [DIR]   exit 1 if DIR's clips are not exactly what
                             would be written (missing, extra or different)
    mksfx.py --list          the clips, their sizes and durations

The owner's style: tactile, mechanical - detents, button presses, switch
snaps, plastic sliding into a slot (the first round's soft electronic
ticks and pops were dropped). Every clip is made here from damped sines,
resonators, a sweep or two and filtered noise, so
they are ours (GPL like the rest, no samples from anywhere), small (16-bit
mono at 22.05 kHz: x7-frontend resamples to what the card plays) and the
same on every machine: the maths is +, -, *, / and floor on IEEE doubles
only (sine and exp are series written out here, the noise an integer
LCG), which Python rounds the same everywhere, so --check compares bytes.

Why the clips are committed and not made at build time: they are assets
to listen to and review like a picture (a change of sound is a change in
the repository, heard before it ships); the build then needs no synthesis
and cannot change a sound by itself. tests/frontend/sound.sh runs
--check, so the files are always what this script makes.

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
    """a 0.5 ms fade in and a 3 ms fade out, so no clip starts or ends
    with a step, then to peak (of full scale): the strike at the very
    start keeps its height"""
    n = len(clip)
    fi, fo = max(1, length(0.5)), max(1, length(3))
    out = []
    for i, v in enumerate(clip):
        g = 1.0
        if i < fi:
            g *= (i + 1.0) / fi
        if n - i <= fo:
            g *= (n - i - 1.0) / fo
        out.append(v * g)
    m = max(abs(v) for v in out) or 1.0
    return [v * peak / m for v in out]


# levels (of full scale): the UI's clicks well under the games' sounds
QUIET, SOFT, MID, FULL = 0.30, 0.38, 0.50, 0.66

# ------------------------------------------------------ the tactile parts
#
# The owner's style (second round): tactile, mechanical - the sounds of
# real hardware. A contact is a short burst of band-limited noise (the
# strike) over the damped resonances of what was struck (a plastic shell, a
# metal spring: sines decaying each at its own rate); a slide is noise
# through the body's resonances, its loudness fluttering with the ridges it
# runs over. No clip is shorter than 55 ms: the strike comes first, the
# body rings after it.


def norm(x):
    m = max(abs(v) for v in x) or 1.0
    return [v / m for v in x]


def dcos(x):
    return dsin(x + PI / 2.0)


def reson(x, f, bw):
    """a two-pole resonator at f Hz, bw Hz wide"""
    r = dexp(-PI * bw / SR)
    a1 = 2.0 * r * dcos(TWO_PI * f / SR)
    a2 = -r * r
    y1 = y2 = 0.0
    out = []
    for v in x:
        y = v + a1 * y1 + a2 * y2
        y2 = y1
        y1 = y
        out.append(y)
    return out


def strike(seed, ms=3.0, tau_ms=0.5, lo=1500, hi=9000):
    """a contact's transient: a few ms of band-limited noise"""
    return norm(band(noise(ms, seed, 0.05, tau_ms), lo, hi))


def body(modes, ms):
    """(Hz, decay ms, level) damped sines: what rings after the strike"""
    return mix(*[scale(tone(f, f, ms, 0.2, tau), lvl) for f, tau, lvl in modes])


def contact(seed, modes, ms, hit=1.0, lo=1500, hi=9000, hit_ms=3.0):
    return mix(scale(strike(seed, hit_ms, 0.5, lo, hi), hit), body(modes, ms))


def shape(x, in_ms, out_ms):
    """a linear fade in over in_ms and out over out_ms"""
    a, b, n = max(1, length(in_ms)), max(1, length(out_ms)), len(x)
    return [v * min(1.0, (i + 1.0) / a, (n - i) / b) for i, v in enumerate(x)]


def flutter(x, rate, depth):
    """loudness going up and down rate times a second (the ridges)"""
    return [v * (1.0 - depth + depth * (0.5 + 0.5 * dsin(TWO_PI * rate * i / SR)))
            for i, v in enumerate(x)]


# --------------------------------------------------------------- the clips

# move: a soft detent click

def notch():
    """a dial's detent"""
    return finish(contact(101, ((1850, 7, 0.5), (3150, 3.5, 0.35),
                                (720, 12, 0.3), (420, 16, 0.3)), 60, 0.8),
                  QUIET)


def pad():
    """a rubber-dome D-pad: muffled, a second contact just after"""
    a = mix(scale(lowpass(strike(102, 4, 0.8, 600, 6000), 2500), 0.8),
            body(((520, 10, 0.5), (1240, 6, 0.3), (300, 18, 0.35)), 60))
    b = scale(lowpass(strike(103, 2, 0.4, 800, 5000), 2000), 0.3)
    return finish(mix(a, at(7, b)), QUIET)


def dial():
    """a metal dial's click"""
    return finish(contact(104, ((2650, 6, 0.45), (4150, 4, 0.3),
                                (1300, 9, 0.2), (900, 14, 0.2)), 60, 0.9, 2500, 9500,
                          2.0),
                  QUIET)


# open: a firm button press (down, then the bottom-out)

def press():
    down = contact(111, ((2200, 5, 0.4), (3600, 3, 0.2)), 40, 0.7)
    bottom = mix(scale(lowpass(strike(112, 6, 1.5, 200, 3000), 1500), 0.6),
                 body(((180, 22, 0.9), (420, 14, 0.5), (960, 8, 0.25)), 90))
    return finish(mix(down, at(16, bottom)), SOFT)


def key_down():
    """a keyboard's key: the switch, then the keycap's clack"""
    click = contact(113, ((3000, 4, 0.4),), 25, 1.0, 2500, 9500, 2.0)
    clack = mix(scale(norm(reson(strike(114, 5, 1.0, 300, 8000), 1400, 220)),
                      0.7),
                body(((900, 12, 0.4), (260, 18, 0.5)), 80))
    return finish(mix(click, at(10, clack)), SOFT)


def clack():
    """a heavy plastic button"""
    return finish(contact(115, ((1100, 10, 0.6), (1800, 7, 0.4),
                                (300, 16, 0.6)), 90, 0.8, 300, 8000, 4.0),
                  SOFT)


# back: a lighter release click

def lift():
    return finish(contact(121, ((2800, 4, 0.4), (1500, 6, 0.25),
                            (600, 14, 0.25)), 65, 0.6),
                  QUIET)


def key_up():
    return finish(contact(122, ((1600, 6, 0.45), (3400, 3, 0.2),
                                (300, 16, 0.3)), 70, 0.7), QUIET)


def flick():
    """a fingernail flicking plastic"""
    return finish(contact(123, ((2100, 5, 0.5), (4200, 3, 0.3),
                            (800, 12, 0.2)), 60, 1.0,
                          3000, 9500, 1.5), QUIET)


# tab: a sliding switch, a shutter

def slide_switch():
    scrape = scale(shape(band(noise(40, 131, 0.5, 30), 1500, 6000), 15, 10),
                   0.35)
    click = contact(132, ((2600, 5, 0.45), (900, 9, 0.3)), 60, 0.9)
    return finish(mix(scrape, at(40, click)), SOFT)


def shutter():
    """a camera shutter: open and shut, a whirr between"""
    a = contact(133, ((3300, 3, 0.5), (5200, 2, 0.3), (1200, 6, 0.2)), 40)
    b = contact(134, ((3000, 3, 0.5), (4700, 2, 0.3), (1100, 6, 0.2)), 50,
                0.8)
    whirr = scale(shape(band(noise(30, 135, 0.5, 30), 4000, 8000), 5, 5), 0.15)
    return finish(mix(a, at(5, whirr), at(38, b)), SOFT)


def rocker():
    """a rocker switch's thock"""
    return finish(mix(body(((240, 18, 0.8), (610, 10, 0.5)), 85),
                      at(4, contact(136, ((2000, 4, 0.35),), 40, 0.6))), SOFT)


# toggle: a switch's snap

def snap():
    return finish(contact(141, ((3300, 14, 0.5), (5100, 7, 0.25),
                                (800, 12, 0.3)), 75, 1.0, 3000, 9500, 1.5),
                  SOFT)


def flip():
    """a lever switch: the lever's travel, then the snap"""
    tick = contact(142, ((2400, 3, 0.3),), 15, 0.4)
    sn = contact(143, ((1900, 10, 0.5), (450, 12, 0.4)), 70, 1.0)
    return finish(mix(tick, at(14, sn)), SOFT)


def latch():
    """a metal latch: it catches, then settles"""
    a = contact(144, ((1900, 16, 0.6), (2900, 12, 0.5), (4700, 8, 0.3)), 95)
    b = scale(contact(145, ((2100, 6, 0.4),), 30, 0.6), 0.4)
    return finish(mix(a, at(20, b)), SOFT)


# bump: a dull stop

def stop():
    return finish(mix(body(((140, 28, 1.0), (310, 16, 0.5)), 120),
                      scale(lowpass(strike(151, 6, 1.5, 100, 2000), 600), 0.6)),
                  SOFT)


def rubber():
    """a rubber bumper"""
    return finish(shape(mix(tone(210, 150, 110, 3, 30),
                            scale(lowpass(noise(40, 152, 2, 8), 400), 0.3)),
                        0, 30), SOFT)


def block():
    """a wooden block"""
    return finish(mix(body(((620, 14, 0.8), (1340, 9, 0.4)), 90),
                      scale(lowpass(strike(153, 3, 0.6, 800, 7000), 5000),
                            0.6)), SOFT)


# plug / unplug: a connector's click with a short low chime, or a jack

def note(f, ms, tau_ms, attack_ms=2):
    return tone(f, f, ms, attack_ms, tau_ms, harm=((2, 0.2), (3, 0.05)))


G4, D5 = 392.0, 587.33


def plug_chime(up=True):
    click = contact(161 if up else 162, ((2400, 6, 0.5), (700, 10, 0.3)), 50)
    a, b = (G4, D5) if up else (D5, G4)
    ch = mix(note(a, 260, 120), at(110, note(b, 290, 140)))
    return finish(shape(mix(scale(click, 0.9), at(50, scale(ch, 0.7))), 0, 90),
                  MID)


def jack(up=True):
    scrape = scale(shape(band(noise(35, 163, 0.5, 30), 2000, 6000), 10, 8),
                   0.3)
    click = contact(164, ((2400, 6, 0.5), (700, 10, 0.4)), 70)
    if up:
        return finish(mix(scrape, at(38, click)), MID)
    pull = contact(165, ((2900, 5, 0.45), (800, 8, 0.3)), 50, 0.8)
    return finish(shape(mix(pull, at(30, scrape)), 0, 15), MID)


# the cartridge: plastic sliding into the slot, then seating

def slot():
    n = noise(260, 171, 50, 400)
    s = mix(norm(reson(n, 950, 500)), scale(norm(reson(noise(260, 172, 50, 400),
                                                       2400, 900)), 0.5))
    return finish(shape(flutter(s, 60, 0.45), 60, 90), SOFT)


def rail():
    n = noise(240, 173, 40, 400)
    s = mix(norm(reson(n, 650, 300)), scale(norm(reson(noise(240, 174, 40, 400),
                                                       1300, 500)), 0.4))
    return finish(shape(flutter(s, 35, 0.15), 70, 100), SOFT)


def cart_latch():
    """it catches, then seats"""
    catch = contact(175, ((2700, 5, 0.45), (1300, 8, 0.25)), 40, 0.8)
    seat = contact(176, ((1600, 8, 0.4), (340, 20, 0.7)), 100, 0.9)
    return finish(mix(catch, at(24, seat)), MID)


def cart_seat():
    """a deeper thunk, a small rattle after"""
    thunk = contact(177, ((150, 30, 1.0), (420, 15, 0.5), (2200, 4, 0.25)),
                    130, 0.6)
    rattle = scale(contact(178, ((1800, 4, 0.3),), 25, 0.5), 0.3)
    return finish(mix(thunk, at(35, rattle)), MID)


# the R36S punched: plastic

def thump():
    """a hollow plastic thump"""
    return finish(mix(scale(lowpass(strike(181, 8, 2.0, 100, 2000), 1200), 0.7),
                      body(((110, 45, 1.0), (230, 30, 0.6), (470, 18, 0.35),
                            (900, 10, 0.15)), 220)), FULL)


def knock():
    """knuckles on the case"""
    return finish(contact(182, ((620, 14, 0.8), (1050, 10, 0.5),
                                (1700, 6, 0.3), (300, 20, 0.5)), 150, 0.7,
                          400, 6000, 4.0), FULL)


def shell():
    """the empty shell ringing"""
    return finish(contact(183, ((410, 40, 0.8), (730, 30, 0.6),
                                (1170, 22, 0.4), (1880, 12, 0.2)), 220, 0.5,
                          300, 5000, 4.0), MID)


# Charge Hop: playful, from the same drawer

def spring():
    """a metal spring: sproing"""
    n = length(180)
    out = []
    ph = 0.0
    for i in range(n):
        t = i / SR
        f = 260.0 * (1.0 + 0.6 * t / 0.18) * \
            (1.0 + 0.5 * dsin(TWO_PI * 28 * t) * dexp(-t / 0.09))
        ph += TWO_PI * f / SR
        out.append((dsin(ph) + 0.3 * dsin(2 * ph)) * env(i, length(1), SR * 0.07))
    return finish(shape(mix(out, scale(strike(191, 2, 0.4, 2000, 8000), 0.4)),
                        0, 40), MID)


def pop_toy():
    """a pop-up toy"""
    return finish(mix(scale(lowpass(strike(192, 4, 1.0, 300, 6000), 3000), 0.8),
                      tone(350, 900, 40, 0.5, 15),
                      body(((700, 15, 0.4),), 100)), MID)


def twang():
    """a rubber band"""
    return finish(shape(mix(tone(170, 150, 150, 1, 50, harm=((2, 0.5), (3, 0.3))),
                            scale(strike(193, 2, 0.4, 1000, 6000), 0.3)),
                        0, 40), MID)


def coin():
    """a coin's clink, and a smaller one on it"""
    a = contact(201, ((2960, 70, 1.0), (4430, 45, 0.6), (6120, 30, 0.4),
                      (8050, 18, 0.2)), 260, 0.5, 4000, 10000, 1.5)
    b = contact(202, ((3120, 50, 1.0), (4710, 35, 0.5), (6400, 22, 0.3)),
                200, 0.5, 4000, 10000, 1.5)
    return finish(mix(a, at(55, scale(b, 0.55))), MID)


def bell():
    """a small bell's ting"""
    return finish(shape(contact(203, ((2093, 110, 1.0), (4800, 60, 0.4),
                                      (7100, 30, 0.2)), 400, 0.3, 4000,
                                10000, 1.5), 0, 80), SOFT)


def chip():
    """two plastic chips"""
    a = contact(204, ((1750, 8, 0.5), (2900, 5, 0.3)), 60)
    b = contact(205, ((1600, 8, 0.5), (2700, 5, 0.3)), 70)
    return finish(mix(a, at(32, scale(b, 0.7))), SOFT)


def bonk():
    """wood"""
    return finish(mix(tone(330, 230, 180, 0.5, 40),
                      body(((760, 20, 0.5),), 180),
                      scale(lowpass(strike(211, 4, 0.8, 500, 6000), 3000), 0.6)),
                  FULL)


def clunk():
    """metal"""
    return finish(mix(body(((140, 50, 1.0), (520, 30, 0.6), (1270, 20, 0.35),
                            (2210, 10, 0.2)), 220),
                      scale(lowpass(strike(212, 5, 1.0, 300, 6000), 3000), 0.7)),
                  FULL)


def crack():
    """plastic giving: three cracks over a thump"""
    c = [scale(strike(213 + k, 2.5, 0.5, 1200, 9000), g)
         for k, g in enumerate((1.0, 0.7, 0.5))]
    return finish(mix(c[0], at(9, c[1]), at(21, c[2]),
                      body(((300, 25, 0.8), (1400, 8, 0.3)), 190)), FULL)


def wind_down():
    """clockwork running down: its ticks slow, their pitch falls, a clunk"""
    parts, t, gap, f, g = [], 0.0, 45.0, 2600.0, 1.0
    for k in range(11):
        parts.append(at(t, scale(contact(221 + k, ((f, 6, 0.5), (f * 0.5, 9, 0.3)),
                                         40, 0.8), g)))
        t += gap
        gap *= 1.1
        f *= 0.93
        g *= 0.9
    parts.append(at(t + 40, scale(contact(240, ((160, 30, 1.0), (500, 12, 0.4)),
                                          140, 0.5), 0.8)))
    return finish(mix(*parts), MID)


def spin_top():
    """a top slowing, wobbling, and falling over"""
    n = length(800)
    out = []
    ph = 0.0
    wob = 0.0
    for i in range(n):
        t = i / SR
        k = t / 0.8
        f = 180.0 - 125.0 * k
        ph += TWO_PI * f / SR
        wob += TWO_PI * (12.0 - 9.0 * k) / SR
        v = dsin(ph) + 0.4 * dsin(2 * ph) + 0.2 * dsin(3 * ph)
        out.append(v * (0.65 + 0.35 * dsin(wob)) * (1.0 - 0.6 * k))
    clatter = mix(contact(241, ((900, 10, 0.5), (300, 20, 0.5)), 80),
                  at(30, scale(contact(242, ((1000, 8, 0.4),), 60), 0.6)),
                  at(55, scale(contact(243, ((800, 8, 0.4),), 60), 0.4)))
    return finish(mix(shape(out, 20, 60), at(780, clatter)), MID)


def drop():
    """a ball let go: its bounces closer and softer"""
    parts, t, g = [], 0.0, 1.0
    for k, gap in enumerate((200, 150, 110, 80, 58, 42, 30, 22, 16)):
        parts.append(at(t, scale(contact(251 + k, ((600, 18, 0.7), (1500, 8, 0.3),
                                                   (250, 25, 0.5)), 90, 0.6), g)))
        t += gap
        g *= 0.78
    return finish(mix(*parts), MID)


# action -> [(variant, maker)], the order of sfx.c's table (the first is
# the default)
CLIPS = [
    ('move', [('notch', notch), ('pad', pad), ('dial', dial)]),
    ('open', [('press', press), ('key', key_down), ('clack', clack)]),
    ('back', [('lift', lift), ('key', key_up), ('flick', flick)]),
    ('tab', [('slide', slide_switch), ('shutter', shutter),
             ('rocker', rocker)]),
    ('toggle', [('snap', snap), ('flip', flip), ('latch', latch)]),
    ('bump', [('stop', stop), ('rubber', rubber), ('block', block)]),
    ('plug', [('chime', plug_chime), ('jack', jack)]),
    ('unplug', [('chime', lambda: plug_chime(False)),
                ('jack', lambda: jack(False))]),
    ('punch', [('thump', thump), ('knock', knock), ('shell', shell)]),
    ('hop', [('spring', spring), ('pop', pop_toy), ('twang', twang)]),
    ('collect', [('coin', coin), ('bell', bell), ('chip', chip)]),
    ('hit', [('bonk', bonk), ('clunk', clunk), ('crack', crack)]),
    ('gameover', [('wind', wind_down), ('spin', spin_top), ('drop', drop)]),
    ('slide', [('slot', slot), ('rail', rail)]),
    ('click', [('latch', cart_latch), ('seat', cart_seat)]),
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

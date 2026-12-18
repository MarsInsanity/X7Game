#!/usr/bin/env python3
"""sound_check - the checks of sound.sh: <log dir> <snapshot dir>.

A run's sound is <log>/<tag>.wav (16-bit stereo, 44.1 kHz: what the card
would have played, on the test build's clock), its sounds the log's
"sfx <action>-<sound> vol=<v>" lines with their times."""
import os
import re
import struct
import sys
import wave

LOG, OUT = sys.argv[1], sys.argv[2]
HOOKS = os.environ.get('SND_HOOKS') == '1'
CLIPS = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..',
                     'assets', 'sfx')
fails = 0


def ck(msg, cond, detail=''):
    global fails
    print(('ok: SND: ' if cond else 'FAIL: SND: ') + msg +
          ('' if cond or detail == '' else ' (%s)' % (detail,)))
    if not cond:
        fails += 1


def err(tag):
    try:
        return open(os.path.join(LOG, tag + '.err'), errors='replace').read()
    except OSError:
        return ''


def plays(tag):
    """(t ms, action, sound, vol) of every sound started, but those an Off
    previewed the same instant hushed"""
    e = err(tag)
    hush = set(int(t) for t in re.findall(r't=(\d+) ms: sfx hush', e))
    return [(int(t), a, s, int(v)) for t, a, s, v in re.findall(
        r't=(\d+) ms: sfx (\w+)-(\w+) vol=(\d+)', e) if int(t) not in hush]


def heard(tag):
    """(at ms, action, sound, vol): when each sound is heard (a card that
    starts plays its pre-roll of silence first)"""
    e = err(tag)
    hush = set(int(t) for t in re.findall(r't=(\d+) ms: sfx hush', e))
    return [(int(at), a, s, int(v)) for t, a, s, v, at in re.findall(
        r't=(\d+) ms: sfx (\w+)-(\w+) vol=(\d+) at=(\d+)', e)
        if int(t) not in hush]


def previews(tag):
    """the Sound page's previews: (t ms, action, sound, vol)"""
    return [(int(t), a, s, int(v)) for t, a, s, v in re.findall(
        r't=(\d+) ms: sfx (\w+)-(\w+) vol=(\d+) at=\d+ preview', err(tag))]


def pcm(tag):
    """the left channel, or None without the file"""
    try:
        w = wave.open(os.path.join(LOG, tag + '.wav'), 'rb')
    except (OSError, wave.Error, EOFError):
        return None
    if w.getframerate() != 44100 or w.getnchannels() != 2:
        return None
    raw = w.readframes(w.getnframes())
    return struct.unpack('<%dh' % (len(raw) // 2), raw)[0::2]


def peak(s, t0, t1):
    a, b = max(0, int(t0 * 44.1)), max(0, int(t1 * 44.1))
    return max((abs(v) for v in s[a:b]), default=0)


def clip_ms(action, sound):
    w = wave.open(os.path.join(CLIPS, '%s-%s.wav' % (action, sound)), 'rb')
    return 1000.0 * w.getnframes() / w.getframerate()


def heard_as_logged(tag):
    """every sound is in the file from its time on, and nothing sounds
    where none plays: (ok, what failed)"""
    s, p = pcm(tag), heard(tag)
    if s is None or not p:
        return False, 'no file or no sound'
    spans = []
    for t, a, snd, v in p:
        d = clip_ms(a, snd)
        if peak(s, t, t + min(d, 40)) < 200:
            return False, 'not heard at %d ms: %s-%s' % (t, a, snd)
        spans.append((int(t * 44.1), int((t + d + 2) * 44.1)))
    # outside every sound's span, the file is exactly zero
    spans.sort()
    pos = 0
    for a, b in spans + [(len(s), len(s))]:
        if a > pos and any(s[pos:a]):
            i = next(k for k in range(pos, a) if s[k])
            return False, 'sound at %.0f ms, where none plays' % (i / 44.1)
        pos = max(pos, b)
    return True, ''


# ---------------------------------------------------------- the page
p = previews('snd_page')
names = ['%s-%s' % (a, s) for _, a, s, _ in p]
ck('the Sound page: the volume step previews at 60 (%s)' % names[:1],
   bool(p) and (p[0][1], p[0][3]) == ('move', 60))
ck('Move -> Pad previewed, Dial chosen from its list previewed, Off silent '
   '(%s)' % names, names == ['move-notch', 'move-pad', 'move-dial'])
last = plays('snd_page')[-1:]
ck('Off: nothing sounds, the switch\'s own sound hushed with it (%s)' %
   last, bool(p and last) and last[0] == p[-1] and
   'sfx hush' in err('snd_page'))
cfg = open(os.path.join(LOG, 'snd_page.cfg')).read().split('\n')
ck('saved: the volume 60, Move Off', 'sfx_volume=60' in cfg and
   'sfx_move=off' in cfg, [c for c in cfg if c.startswith('sfx_')])
ok, why = heard_as_logged('snd_page')
ck('the mixer: each sound heard when it starts, silence between', ok, why)
for n in ('SND-page', 'SND-pip', 'SND-radio', 'SND-wood', 'SND-off',
          'SND-silent'):
    ck('snapshot %s' % n, os.path.isfile(os.path.join(OUT, n + '.ppm')))
loud, quiet = pcm('snd_page'), pcm('snd_quiet')
pl = [t for t, a, s, _ in heard('snd_page') if (a, s) == ('move', 'pad')]
pq = [t for t, a, s, _ in heard('snd_quiet') if (a, s) == ('move', 'pad')]
if loud and quiet and pl and pq:
    r = peak(quiet, pq[0], pq[0] + 40) / max(1, peak(loud, pl[0], pl[0] + 40))
else:
    r = None
ck('the UI volume: Pad at 25 is (25/60)^2 of Pad at 60 (%s)' %
   (None if r is None else round(r, 3)),
   r is not None and abs(r - 625.0 / 3600) < 0.02)
s0 = pcm('snd_page0')
ck('the console at volume 0: the preview is silent, the file all zero',
   'sfx move silent' in err('snd_page0') and not plays('snd_page0') and
   s0 is not None and peak(s0, 0, len(s0) / 44.1) == 0)

# ------------------------------------------------ Sound output (mono/stereo)
e = err('snd_mode')
saves = re.findall(r'x7fe: audio mono=([01]) \(ok\)', e)
ck('Sound output: Stereo then Mono, both saved (%s)' % saves,
   saves == ['0', '1'])
for n in ('SND-stereo', 'SND-mono'):
    ck('snapshot %s' % n, os.path.isfile(os.path.join(OUT, n + '.ppm')))
cfg_on = open(os.path.join(LOG, 'snd_mode_on.cfg')).read()
asound_on = open(os.path.join(LOG, 'snd_mode_on.asound')).read()
cfg_mono = open(os.path.join(LOG, 'snd_mode.cfg')).read()
asound_mono = open(os.path.join(LOG, 'snd_mode.asound')).read()
ck('Stereo saves audio_mono=0, keeps the other card lines, and writes the '
   'straight ALSA path at once',
   'audio_mono=0' in cfg_on and 'volume_percent=25' in cfg_on and
   '# X7 Game settings' in cfg_on and 'hw:0,0' in asound_on and
   'route' not in asound_on, [cfg_on.strip(), asound_on.strip()])
ck('Mono saves audio_mono=1 and restores the route at once',
   'audio_mono=1' in cfg_mono and 'x7-route-mono' in asound_mono,
   [cfg_mono.strip(), asound_mono.strip()])
grammar = open(os.path.join(LOG, 'snd_grammar.cfg')).read()
ck('the card grammar: comment, leading space and bad value stay; the last '
   'kept line is rewritten (%r)' % grammar,
   grammar == ('# audio_mono=0\n audio_mono=0\naudio_mono=0\n'
               'audio_mono=1 2 garbage\n'))

# ---------------------------------------------- the launch, the R36S
e = err('snd_launch')
st = [(int(t), int(b)) for t, b in re.findall(
    r't=(\d+) ms: state -?\d+ -> (\d+)', e)]
p = plays('snd_launch')
t4 = [t for t, b in st if b == 4]
t5 = [t for t, b in st if b == 5]
seq = [(t, a) for t, a, _, _ in p if a in ('slide', 'click')]
ck('the launch: the cartridge slides in, then clicks; the return: it '
   'clicks, then slides out (%s)' % seq,
   bool(t4 and t5) and [a for _, a in seq] == ['slide', 'click', 'click',
                                                'slide'] and
   t4[0] <= seq[0][0] < seq[1][0] < t5[0] <= seq[2][0] < seq[3][0])
ck('the slide starts as the cartridge drops (0.2 s into the launch)',
   bool(t4 and seq) and 150 <= seq[0][0] - t4[0] <= 260)
ok, why = heard_as_logged('snd_launch')
ck('the launch\'s sounds heard as logged', ok, why)

# ------------------------------------- the card's stretches, the pre-roll
PRE = 150	# sfx.h: SFX_PREROLL_MS


def opens(tag):
    return [(int(t), int(p)) for t, p in re.findall(
        r't=(\d+) ms: sfx open cold pre-roll=(\d+) ms', err(tag))]


e = err('snd_idle')
lg = [(int(t), int(at)) for t, at in re.findall(
    r't=(\d+) ms: sfx move-\w+ vol=\d+ at=(\d+) preview', e)]
closes = [int(t) for t in re.findall(r't=(\d+) ms: sfx close idle', e)]
s = pcm('snd_idle')
ck('a cold card: the first sound after a pre-roll of %d ms, the next at '
   'once while it plays, a cold one again after it closed (%s, opens %s, '
   'closes %s)' % (PRE, lg, opens('snd_idle'), closes),
   len(lg) == 3 and [at - t for t, at in lg] == [PRE, 0, PRE] and
   [t for t, _ in opens('snd_idle')][-2:] == [lg[0][0], lg[2][0]] and
   len([c for c in closes if c > lg[0][0]]) == 1 and
   lg[1][0] < closes[-1] < lg[2][0] and closes[-1] - lg[1][1] >= 3000)
ck('the pre-roll is silence, the sound right after it',
   s is not None and len(lg) == 3 and
   all(peak(s, t, at - 1) == 0 and peak(s, at, at + 30) > 200
       for t, at in (lg[0], lg[2])))
ok, why = heard_as_logged('snd_idle')
ck('the stretches\' sounds heard as logged', ok, why)

# ------------------------------- the release: in full first, then silence
e = err('snd_launch')
rel = [int(t) for t in re.findall(r't=(\d+) ms: sfx release\n', e)]
clk = [(at, s_) for at, a, s_, _ in heard('snd_launch') if a == 'click']
s = pcm('snd_launch')
ck('the cartridge\'s click heard in full before the card goes to the game '
   '(%s, release %s)' % (clk[:1], rel[:1]),
   bool(clk and rel) and clk[0][0] + clip_ms('click', clk[0][1]) <= rel[0])
ck('nothing plays once the game has started (the release to the return)',
   s is not None and bool(rel and t5) and peak(s, rel[0] + 1, t5[0]) == 0)
e = err('snd_launchmax')
w = [(int(t), int(ms)) for t, ms in re.findall(
    r't=(\d+) ms: sfx release waited (\d+) ms', e)]
hm = heard('snd_launchmax')
lastsnd = [(at, a, s_) for at, a, s_, _ in hm if w and at <= w[0][0]]
s = pcm('snd_launchmax')
ck('Reduce motion Max: the game starts as A\'s sound plays: the release '
   'waits for it, %s ms (at most 300), it is heard to its end (%s)' %
   (w[:1], lastsnd[-1:]),
   bool(w and lastsnd) and 0 < w[0][1] <= 300 and
   lastsnd[-1][0] + clip_ms(lastsnd[-1][1], lastsnd[-1][2]) <=
   w[0][0] + w[0][1] + 2 and s is not None and
   peak(s, lastsnd[-1][0], lastsnd[-1][0] + 30) > 200)
nxt = [x[0] for x in hm if w and x[0] > w[0][0]]
end = min(nxt) if nxt else (len(s) / 44.1 if s is not None else 0)
ck('... then nothing until the game is over (%s ms of silence)' %
   (int(end - w[0][0] - w[0][1]) if w else None),
   s is not None and bool(w) and peak(s, w[0][0] + w[0][1] + 2, end) == 0)
ck('the punch sounds', any(a == 'punch' for _, a, _, _ in plays('snd_egg')))
p = [(t, a) for t, a, _, _ in plays('snd_hop')
     if a in ('hop', 'collect', 'hit', 'gameover')]
acts = [a for _, a in p]
hit = [t for t, a in p if a == 'hit']
over = [t for t, a in p if a == 'gameover']
ck('Charge Hop: jumps, then one hit, then game over (%s)' %
   sorted(set(acts)), 'hop' in acts and len(hit) == 1 and len(over) == 1 and
   acts.index('hop') < acts.index('hit') < acts.index('gameover'))
# the run shortens the panel's wait to 300 ms (X7FE_EGG_OVER_MS)
ck('the game-over sound with the panel, 300 ms after the hit\'s (%s ms)' %
   (over[0] - hit[0] if hit and over else None),
   bool(hit and over) and 300 <= over[0] - hit[0] <= 400)
ok, why = heard_as_logged('snd_hop')
ck('Charge Hop\'s sounds heard as logged', ok, why)

# -------------------------------------------------- with the hook lines
if HOOKS:
    p = plays('snd_nav')
    acts = [a for _, a, _, _ in p]
    ck('Settings: L1, Down, Up, Up at the top, A, B, R1: tab, move, move, '
       'bump, open, back, tab (%s)' % acts,
       acts == ['tab', 'move', 'move', 'bump', 'open', 'back', 'tab'])
    ok, why = heard_as_logged('snd_nav')
    ck('the buttons\' sounds heard as logged', ok, why)
    e = err('snd_mute')
    s0 = pcm('snd_mute')
    ck('the console at volume 0: no button sounds, the file all zero',
       e.count('silent') >= 6 and not plays('snd_mute') and
       s0 is not None and peak(s0, 0, len(s0) / 44.1) == 0)
    acts = [a for _, a, _, _ in plays('snd_charger')]
    ck('the charger: plugged in, then pulled out (%s)' % acts,
       acts == ['plug', 'unplug'])
    e = err('snd_launch')
    rel = [int(t) for t in re.findall(r't=(\d+) ms: sfx release', e)]
    lau = [int(t) for t in re.findall(r't=(\d+) ms: launching', e)]
    ck('the card given back before the game starts',
       bool(rel and lau) and rel[0] <= lau[0] and
       re.search(r'sfx release[\s\S]*launching', e) is not None)
    opn = [int(t) for t in re.findall(r't=(\d+) ms: sfx open', e)]
    ck('and taken again by the return\'s first sound',
       bool(t5 and opn) and any(t >= t5[0] for t in opn))
    # the in-game menu is silent (the owner's choice): from the launch to
    # the return no sound starts and the card is not opened
    e = err('snd_fn')
    lau = [int(t) for t in re.findall(r't=(\d+) ms: launching', e)]
    ret = [int(t) for t in re.findall(r't=(\d+) ms: back to the menu', e)]
    during = [x for x in plays('snd_fn')
              if lau and ret and lau[0] <= x[0] <= ret[0]]
    opened = [int(t) for t in re.findall(r't=(\d+) ms: sfx open', e)
              if lau and ret and lau[0] <= int(t) <= ret[0]]
    ck('the in-game menu (Down, Down, A, B, B) is silent: no sound, the '
       'card not opened (%s, %s)' % (during, opened),
       bool(lau and ret) and not during and not opened)
    ws = pcm('snd_fn')
    ck('... and the file is all zero from the launch to the return',
       ws is not None and bool(lau and ret) and
       peak(ws, lau[0] + 1, ret[0]) == 0)

m = re.findall(r'sfx mixed (\d+) ms of sound in ([\d.]+) ms CPU',
               ''.join(err(t) for t in ('snd_page', 'snd_nav', 'snd_launch')))
if m:
    snd, cpu = sum(int(a) for a, _ in m), sum(float(b) for _, b in m)
    print('info: SND: the mixer: %d ms of sound in %.3f ms CPU (%.2f %%, '
          'x86 with ASan)' % (snd, cpu, 100.0 * cpu / max(1, snd)))
print('sound checks: %s' % ('PASS' if not fails else '%d FAILED' % fails))
sys.exit(1 if fails else 0)

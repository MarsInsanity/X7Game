#!/usr/bin/env python3
"""bios_check - the checks of bios.sh: <log dir> <snapshot dir>."""
import os
import re
import sys

LOG, OUT = sys.argv[1:3]
fails = 0


def ck(msg, cond, detail=''):
    global fails
    print(('ok: BIOS: ' if cond else 'FAIL: BIOS: ') + msg +
          ('' if cond or not detail else ' (%s)' % detail))
    if not cond:
        fails += 1


def lines(tag):
    try:
        return open(os.path.join(LOG, tag + '.err'),
                    errors='replace').read().splitlines()
    except OSError:
        return []


light = lines('bios_light')
dark = lines('bios_dark')

ck('the test data was parsed',
   any('bios data systems=3 files=5' in l for l in light))

order = {}
for l in light:
    m = re.search(r'bios checklist (\d+) (.+?) status=(\d+)', l)
    if m:
        order[int(m.group(1))] = (m.group(2), int(m.group(3)))
ck('the checklist has one row per system', sorted(order) == [0, 1, 2],
   repr(order))
names = [order[i][0] for i in sorted(order)]
ck('systems with games come first, then data order',
   names == ['Test System One', 'Test System Two', 'Test System Three'],
   repr(names))
ck('a system with a good one-of file and a wrong one is all good',
   order[0][1] == 1, repr(order.get(0)))
ck('a missing required file is reported', order[1][1] == 2,
   repr(order.get(1)))
ck('an optional file with no checksum is found, not checked',
   order[2][1] == 1, repr(order.get(2)))

detail = {}
for l in light:
    m = re.search(r'bios detail (\S+) (\S+) state=(\d+)(?: (.*))?$', l)
    if m:
        detail[(m.group(1), m.group(2))] = (int(m.group(3)), m.group(4) or '')
ck('the case-insensitive file matched a known dump',
   detail.get(('ts1', 'bios/scph1001.bin')) ==
   (2, 'Test dump (USA)'), repr(detail.get(('ts1', 'bios/scph1001.bin'))))
ck('a file with an unknown MD5 is a wrong file',
   detail.get(('ts1', 'bios/other.bin'), (None,))[0] == 3,
   repr(detail.get(('ts1', 'bios/other.bin'))))
ck('a missing file is Missing',
   detail.get(('ts2', 'bios/missing.bin'), (None,))[0] == 4,
   repr(detail.get(('ts2', 'bios/missing.bin'))))
ck('a file without a checksum is Found, not checked',
   detail.get(('ts3', 'bios/unchecked.bin'), (None,))[0] == 5,
   repr(detail.get(('ts3', 'bios/unchecked.bin'))))
ck('an option-only file shows its note',
   any('bios note bios/syscard2.pce Used if the emulator' in l
       for l in light))
ck('an option-only file does not change the system summary',
   order[0][1] == 1)

for name in ['BIOS-light.ppm', 'BIOS-light-done.ppm', 'BIOS-light-one.ppm',
             'BIOS-light-two.ppm', 'BIOS-light-three.ppm', 'BIOS-dark.ppm',
             'BIOS-dark-done.ppm', 'BIOS-dark-one.ppm', 'BIOS-max.ppm']:
    p = os.path.join(OUT, name)
    ck('snapshot %s' % name, os.path.exists(p) and os.path.getsize(p) > 1000)


def ppm(name):
    try:
        return open(os.path.join(OUT, name), 'rb').read()
    except OSError:
        return b''


ck('the dark page is not the light page',
   ppm('BIOS-light-done.ppm') != ppm('BIOS-dark-done.ppm'))
ck('the checklist and the system page differ',
   ppm('BIOS-light-done.ppm') != ppm('BIOS-light-one.ppm'))

print('bios_check: %d failures' % fails)
sys.exit(1 if fails else 0)

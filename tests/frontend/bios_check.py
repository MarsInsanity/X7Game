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
   any('bios data systems=9 files=16' in l for l in light))

order = {}
status_rows = []
for l in light:
    m = re.search(r'bios checklist (\d+) (.+?) status=(\d+)', l)
    if m:
        order[int(m.group(1))] = (m.group(2), int(m.group(3)))
        status_rows.append((int(m.group(1)), m.group(2), int(m.group(3))))
ck('the checklist has one row per system',
   sorted(order) == [0, 1, 2, 3, 4, 5, 6, 7, 8], repr(order))
names = [order[i][0] for i in sorted(order)]
ck('systems with games come first, then data order',
   names == ['Test System One', 'Test System Two', 'Test System Three',
             'Test System Four', 'Test System Five', 'Test System Six',
             'Test System Seven', 'Test System Eight', 'Test System Nine'],
   repr(names))
ck('a system with a good one-of file and a wrong one is all good',
   order[0][1] == 1, repr(order.get(0)))
ck('a missing required file is reported', order[1][1] == 2,
   repr(order.get(1)))
ck('an optional file with no checksum is found, not checked',
   order[2][1] == 1, repr(order.get(2)))
ck('optional files missing do not break the summary',
   all(order[i][1] == 1 for i in (3, 4, 5, 6, 7, 8)),
   repr([order.get(i) for i in (3, 4, 5, 6, 7, 8)]))

# The row's sub-text is the summary the user reads. The two headless loops
# print every row's status then every row's sub, so zip the last build's.
subs = []
for l in light:
    m = re.search(r'bios checklist sub (.*)$', l)
    if m:
        subs.append(m.group(1))
subs_by_name = {}
for (_, name, _), sub in zip(status_rows[-len(order):], subs[-len(order):]):
    subs_by_name[name] = sub
ck('nothing missing says All good',
   subs_by_name.get('Test System One') == 'All good', repr(subs_by_name))
ck('a required file missing keeps Something missing',
   subs_by_name.get('Test System Two') == 'Something missing',
   repr(subs_by_name))
ck('one optional BIOS missing shows the singular',
   subs_by_name.get('Test System Four') == 'Okay • 1 optional BIOS missing',
   repr(subs_by_name))
ck('two optional BIOS missing show the plural',
   subs_by_name.get('Test System Five') == 'Okay • 2 optional BIOS missing',
   repr(subs_by_name))
ck('a covered one-of group does not count its missing alternative',
   subs_by_name.get('Test System Six') == 'All good', repr(subs_by_name))
ck('uncovered regions are a note, not an optional BIOS count',
   subs_by_name.get('Test System Seven') == 'All good · Not covered: Europe',
   repr(subs_by_name))
ck('a provided row is never counted as missing',
   subs_by_name.get('Test System Eight') == 'All good', repr(subs_by_name))
ck('an unsatisfied optional group counts once, not once per name',
   subs_by_name.get('Test System Nine') == 'Okay • 1 optional BIOS missing',
   repr(subs_by_name))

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
ck('the covered alternative is still shown as Missing',
   detail.get(('ts6', 'bios/grp2.bin'), (None,))[0] == 4,
   repr(detail.get(('ts6', 'bios/grp2.bin'))))
ck('the missing region alias is still shown as Missing',
   detail.get(('ts7', 'bios/rgus2.bin'), (None,))[0] == 4,
   repr(detail.get(('ts7', 'bios/rgus2.bin'))))
ck('a missing provided row is shown as Missing but not counted',
   detail.get(('ts8', 'bios/provided.bin'), (None,))[0] == 4,
   repr(detail.get(('ts8', 'bios/provided.bin'))))

for name in ['BIOS-light.ppm', 'BIOS-light-done.ppm', 'BIOS-light-one.ppm',
             'BIOS-light-two.ppm', 'BIOS-light-three.ppm', 'BIOS-light-six.ppm',
             'BIOS-light-seven.ppm', 'BIOS-light-eight.ppm', 'BIOS-dark.ppm',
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

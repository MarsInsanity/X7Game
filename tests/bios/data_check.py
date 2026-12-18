#!/usr/bin/env python3
"""Check assets/bios/bios.tsv against the Owner's Guide and systems.txt.

The guide's systems table and the checklist data must name the same
systems (and the same BIOS files), so a new core or a renamed file cannot
be added to one without the other.  Strings inside a guide cell are
matched without their bracketed notes; a cell that says "..." or names a
family (C-BIOS, PicoDrive's longer names, bios/fuse/) covers that family.
"""
import os
import re
import sys

root = sys.argv[1] if len(sys.argv) > 1 else '.'
guide = open(os.path.join(root, 'docs/USER-GUIDE.md'), encoding='utf-8').read()
systems = {}
for line in guide.splitlines():
    m = re.match(r'^\|\s+`([a-z0-9]+)`\s+\|', line)
    if not m:
        continue
    cols = [c.strip() for c in line.split('|')]
    if len(cols) < 5:
        continue
    systems[m.group(1)] = (cols[2], cols[4])

txt = open(os.path.join(root,
    'br2-external/board/r36sx/overlay/usr/share/x7game/systems.txt'),
    encoding='utf-8').read()
folders = set()
names = {}
for line in txt.splitlines():
    if line.startswith('#') or not line.strip():
        continue
    cols = line.split()
    if len(cols) >= 3:
        folders.add(cols[0])
        names[cols[0]] = ' '.join(cols[2:])

data = {}
for line in open(os.path.join(root, 'assets/bios/bios.tsv'),
                 encoding='utf-8'):
    line = line.rstrip('\n')
    if line.startswith('#') or not line.strip():
        continue
    col = line.split('\t')
    if len(col) < 8:
        print('FAIL: data row has fewer than 8 columns:', line)
        sys.exit(1)
    for sid in col[0].split(','):
        entry = data.setdefault(sid, {'name': col[1], 'files': set()})
        entry['files'].add(os.path.basename(col[2]))

errors = []
for sid, e in sorted(data.items()):
    if sid not in systems:
        errors.append('%s: no row in the USER-GUIDE systems table' % sid)
        continue
    gname, bios = systems[sid]
    if gname != e['name']:
        errors.append('%s: guide says %r, data says %r' %
                      (sid, gname, e['name']))
    if sid not in folders:
        errors.append('%s: not in systems.txt' % sid)
    elif names[sid] != e['name']:
        errors.append('%s: systems.txt says %r, data says %r' %
                      (sid, names[sid], e['name']))
    if bios.startswith('—'):
        errors.append('%s: the guide says no BIOS but the data has %d' %
                      (sid, len(e['files'])))
        continue
    loose = ('...' in bios or '…' in bios or 'also accepts' in bios or
             'C-BIOS' in bios or 'bios/fuse' in bios or 'scph' in bios)
    for f in sorted(e['files']):
        if not loose and f.lower() not in bios.lower():
            errors.append('%s: %s is in the data but not in the guide' %
                          (sid, f))
    for f in re.findall(r'`([^`]+\.(?:bin|rom|img|pce|min|nes|zip|pal))`',
                        bios, re.I):
        f = os.path.basename(f)
        if f.lower() not in {x.lower() for x in e['files']}:
            errors.append('%s: %s is in the guide but not in the data' %
                          (sid, f))

# A guide row that names a BIOS file must be in the data, too.
for sid, (_, bios) in systems.items():
    if (bios.startswith('—') or not
        re.search(r'`[^`]+\.(?:bin|rom|img|pce|min|nes|zip)`', bios, re.I)):
        continue
    if sid not in data:
        errors.append('%s: the guide names a BIOS file but the data has no '
                      'row' % sid)

if errors:
    for e in errors:
        print('FAIL:', e)
    sys.exit(1)
print('ok: %d systems, %d files in the data match the Owner\'s Guide and '
      'systems.txt' % (len(data), sum(len(e['files']) for e in data.values())))

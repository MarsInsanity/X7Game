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
import shutil
import subprocess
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
# the shipped Fuse reads names directly in /share/bios
if any(line.split('\t')[2].startswith('bios/fuse/')
       for line in open(os.path.join(root, 'assets/bios/bios.tsv'),
                        encoding='utf-8')
       if line.strip() and not line.startswith('#')):
    errors.append('Fuse ROMs must be in bios/, not bios/fuse/')
for sid in ('neogeo', 'mame', 'fbneo'):
    want = 'roms/%s/neogeo.zip' % sid
    rows = [l.rstrip('\n').split('\t')
            for l in open(os.path.join(root, 'assets/bios/bios.tsv'),
                          encoding='utf-8')
            if l.strip() and not l.startswith('#') and
            l.split('\t')[0] == sid]
    if any(r[2] != want for r in rows):
        errors.append('%s: neogeo.zip must be at %s' % (sid, want))
raw = open(os.path.join(root, 'assets/bios/bios.tsv'),
           encoding='utf-8').read()
for bad in ('eb201d2d98251a598af467d4347bb62f',
            '81328b966e6dcf7ea1e32e55e1c104bb'):
    if bad in raw:
        errors.append('bad dump %s must not be listed' % bad)
# x7-launch copies blueMSX's Machines/ on the first MSX launch, so those
# files are provided by X7 Game and must never be counted as missing.
for line in raw.splitlines():
    col = line.split('\t')
    if len(col) > 3 and col[2].startswith('bios/Machines/') and \
            col[3] != 'provided':
        errors.append('%s: %s must be provided (X7 copies it)' %
                      (col[0], col[2]))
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
             'C-BIOS' in bios or 'scph' in bios or '24 names' in bios or
             'BIOS option is changed' in bios or 'longer names' in bios or
             'Pentagon/Scorpion' in bios)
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

# The table's emulator column: every emulator of the system (systems.txt), by
# the name the frontend shows (emus.c), the one that starts by itself first.
shown = dict(re.findall(r'\{ "([a-z0-9_]+)", "([^"]+)"', open(os.path.join(
    root, 'br2-external/package/x7-frontend/src/emus.c'),
    encoding='utf-8').read()))
used = {e for line in txt.splitlines() if line.strip() and
        not line.startswith('#') for e in line.split()[1].split(',')}
# (the longest name first: "Snes9x 2005 Plus" does not name Snes9x 2005)
names_re = re.compile(r'(?<!\w)(?:%s)(?!\w)' % '|'.join(
    re.escape(n) for n in sorted({shown.get(e, e) for e in used} |
                                 set(shown.values()), key=len, reverse=True)))


def places(text):
    """Where each emulator's name first is in a text."""
    at = {}
    for m in names_re.finditer(text):
        at.setdefault(m.group(0), m.start())
    return at


assert places('Snes9x 2005 Plus; Snes9x 2002') == {
    'Snes9x 2005 Plus': 0, 'Snes9x 2002': 18}
for line in txt.splitlines():
    if line.startswith('#') or not line.strip():
        continue
    sid, emus = line.split()[:2]
    row = re.search(r'^\|\s+`%s`\s+\|(.*)\|\s*$' % sid, guide, re.M)
    if not row:
        errors.append('%s: no row in the USER-GUIDE systems table' % sid)
        continue
    cell = row.group(1).split('|')[1]
    at = [places(cell).get(shown.get(e, e), -1) for e in emus.split(',')]
    if -1 in at:
        errors.append('%s: the guide does not name %s' %
                      (sid, shown.get(emus.split(',')[at.index(-1)])))
    elif at[0] != min(at):
        errors.append('%s: the guide does not begin with %s' %
                      (sid, shown.get(emus.split(',')[0])))

# ... and each has its place in Settings > System > Legal (legal.c).
credits = re.sub(r'"\s*"', '', open(os.path.join(
    root, 'br2-external/package/x7-frontend/src/legal.c'),
    encoding='utf-8').read())
for e in sorted(used):
    if shown.get(e, e) not in places(credits):
        errors.append('legal.c does not name %s' % shown.get(e, e))

# A guide row that names a BIOS file must be in the data, too.
for sid, (_, bios) in systems.items():
    if (bios.startswith('—') or not
        re.search(r'`[^`]+\.(?:bin|rom|img|pce|min|nes|zip)`', bios, re.I)):
        continue
    if sid not in data:
        errors.append('%s: the guide names a BIOS file but the data has no '
                      'row' % sid)

# PCSX4All's auto-selected names come from known_bios[] in its fork's port;
# the checklist must match that list exactly (other names can only be picked
# by hand in its menu, so they must not say "OK" under the shipped defaults).
src = subprocess.run(
    ['bash', os.path.join(root, 'tests/lib/fork-src.sh'), 'pcsx4all',
     'check-constants, check-paths and data_check'],
    capture_output=True, text=True)
if src.returncode == 2:
    errors.append(src.stdout.strip().replace('FAIL: ', '', 1))
elif src.returncode:
    print(src.stdout.strip())
else:
    pc_src = src.stdout.strip()
    try:
        port = open(os.path.join(pc_src, 'src/port/r36sx/port.c'),
                    encoding='utf-8').read()
    finally:
        shutil.rmtree(pc_src)
    m = re.search(r'known_bios\[\] = \{(.*?)\};', port, re.S)
    if not m:
        errors.append('known_bios[] not found in PCSX4All')
    else:
        known = set(re.findall(r'"([^"]+)"', m.group(1)))
        listed = {os.path.basename(p) for p in data['psx']['files']} \
            if 'psx' in data else set()
        if known != listed:
            errors.append('PCSX4All known_bios[] differs from the PS1 rows: '
                          'missing %s, extra %s' %
                          (sorted(known - listed), sorted(listed - known)))

if errors:
    for e in errors:
        print('FAIL:', e)
    sys.exit(1)
print('ok: %d systems, %d files in the data match the Owner\'s Guide and '
      'systems.txt' % (len(data), sum(len(e['files']) for e in data.values())))

#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Make a section ordering file (GNU ld 2.43 and newer) for one of the programs
the console's start needs (README.md: what for).

  mkorder.py --until FRONTEND_ELF NAME.order MAP:TOUCH_DIR...

NAME is the program's: busybox, x7-early or x7-frontend. Every MAP:TOUCH_DIR is
a recorded start: the link map of the program that ran (its section names are
the lists' names), and the folder with the touch-*.txt of touch.c. A piece that
only one of the starts used counts as well. --until: the frontend that ran; the
start ends where it first uses the name of the file it makes after its first
picture (/run/x7-menu-up). What came later is left out.

The order, all of it in .text, constants too:
  - what the start uses well, in the order of its first use
  - the pool of merged strings and numbers (the linker makes one of all)
  - big pieces of which it uses little: among the others they would only
    spread them
Prints the 128 KB blocks (squashfs) the start then needs.
"""
import argparse
import bisect
import re
import struct
import sys
from pathlib import Path

BLOCK = 1 << 17
GRAIN = 16                   # touch.c's
BIG, WELL = 5000, 30         # "big": bytes; "well used": per cent
MARK = b'/run/x7-menu-up\0'
KINDS = ('.data.rel.ro', '.text', '.rodata', '.sdata', '.data')
POOL = re.compile(r'\.(str\d+|cst\d+)(\.\d+)?$')
POOL_LINE = '  *(.rodata.cst* .rodata.*.cst* .rodata.str* .rodata.*.str*)\n'


def kind(section):
    """.text for .text.main and so on; None: not a section to sort"""
    for name in KINDS:
        if section == name or section.startswith(name + '.'):
            return name
    return None


def sections(link_map):
    """[(address, size, section, object)] of a linker map, by address"""
    found, name, on = [], None, False
    for line in link_map.open(errors='replace'):
        on = on or line.startswith('Linker script and memory map')
        if not on:
            continue
        alone = re.match(r'^ (\.\S+)\s*$', line)      # a long name: the rest
        if alone:                                     # is on the next line
            name = alone[1]
            continue
        m = re.match(r'^ (\.\S+)\s+0x([0-9a-f]+)\s+0x([0-9a-f]+) (\S.*)$', line)
        if m:
            found.append((int(m[2], 16), int(m[3], 16), m[1], m[4].strip()))
        elif name:
            m = re.match(r'^\s+0x([0-9a-f]+)\s+0x([0-9a-f]+) (\S.*)$', line)
            if m:
                found.append((int(m[1], 16), int(m[2], 16), name, m[3].strip()))
        name = None
    return sorted(s for s in found if s[1] and s[0] >= 0x400000)


def file_name(obj):
    """an object as an ordering file names it, whatever folder it was built in"""
    m = re.match(r'(?:.*/)?([^/]+\.a)\((.*)\)$', obj)
    return f'*{m[1]}:{m[2]}' if m else '*' + obj.split('/')[-1]


def end_of_start(elf, touched):
    """the number at which the frontend first used MARK"""
    data = elf.read_bytes()
    ph, count = struct.unpack_from('<I', data, 28)[0], struct.unpack_from('<H', data, 44)[0]
    segments = [struct.unpack_from('<5I', data, ph + 32 * i) for i in range(count)]
    places, at = set(), data.find(MARK)
    while at >= 0:
        places |= {(at - off + va) // GRAIN * GRAIN for typ, off, va, _, size in segments
                   if typ == 1 and off <= at < off + size}
        at = data.find(MARK, at + 1)
    numbers = [int(n) for n, _, va in map(str.split, touched.open()) if int(va, 16) in places]
    if not numbers:
        sys.exit(f'{touched}: the frontend never used {MARK[:-1].decode()}: another program than {elf}?')
    return min(numbers)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--until', type=Path, required=True, metavar='FRONTEND_ELF')
    ap.add_argument('out', type=Path, metavar='NAME.order')
    ap.add_argument('starts', nargs='+', metavar='MAP:TOUCH_DIR')
    a = ap.parse_args()

    size, first, used = {}, {}, {}      # by (object, section)
    for start in a.starts:
        link_map, folder = map(Path, start.split(':'))
        end = end_of_start(a.until, folder / 'touch-x7-frontend.txt')
        secs = sections(link_map)
        starts = [s[0] for s in secs]
        new = 0
        for line in (folder / f'touch-{a.out.stem}.txt').open():
            number, how, va = line.split()
            number, how, va = int(number), int(how), int(va, 16)
            if number > end:
                continue
            i = bisect.bisect_right(starts, va + GRAIN - 1) - 1
            while i >= 0 and secs[i][0] + secs[i][1] > va:
                at, length, section, obj = secs[i]
                i -= 1
                # only written to: not this program, but the kernel clearing
                # a page that lies at the same address in the next one
                if kind(section) in ('.text', '.rodata') and not how & 3:
                    continue
                if not kind(section) or 'stubs' in obj or section.startswith('.text..'):
                    continue
                key = (file_name(obj), section)
                new += key not in used
                size[key] = max(length, size.get(key, 0))
                used.setdefault(key, set()).add(max(0, va - at))
                first[key] = min(first.get(key, 9), number / end)
        print(f'  {folder}: {new} more pieces')

    def little(key):
        return size[key] > BIG and 100 * GRAIN * len(used[key]) < WELL * size[key]

    code = [k for k in used if kind(k[1]) in ('.text', '.rodata') and not POOL.search(k[1])]
    well = sorted((k for k in code if not little(k)), key=lambda k: first[k])
    big = sorted((k for k in code if little(k)), key=lambda k: size[k])
    pool = max([size[k] for k in used if POOL.search(k[1])] + [0])

    def lines(keys):
        return ''.join(f'  {obj}({section})\n' for obj, section in keys)

    text = '.text : {\n  KEEP (*(SORT_NONE(.fini)))\n' + lines(well) + POOL_LINE + lines(big) + '}\n'
    for name in ('.data.rel.ro', '.data', '.sdata'):
        keys = sorted((k for k in used if kind(k[1]) == name), key=lambda k: first[k])
        if keys:
            text += f'{name} : {{\n{lines(keys)}}}\n'
    a.out.write_text(text, newline='\n')

    at, blocks = 0x400, set()           # (behind the ELF header)
    for keys, extra in ((well, pool), (big, 0)):
        for k in keys:
            at = at + 15 & ~15
            blocks |= {(at + u) // BLOCK for u in used[k]}
            at += size[k]
        blocks |= {(at + x) // BLOCK for x in range(0, extra, 4096)}
        at += extra
    print(f'{a.out.name}: {len(well)} pieces {sum(size[k] for k in well) >> 10} KB, pool {pool >> 10} KB, '
          f'{len(big)} big ones {sum(size[k] for k in big) >> 10} KB; blocks {sorted(blocks)}')


if __name__ == '__main__':
    main()

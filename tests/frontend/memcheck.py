"""memcheck - the checks of memory.sh (Settings > Memory): its runs' traces
against what memfix.py's fake /proc says.

    memcheck.py <logdir> <game: 0|1>
"""
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import memfix  # noqa: E402

LOG = sys.argv[1]
GAME = sys.argv[2] == '1'
KB = 1024
fails = 0


def ok(cond, what):
    global fails
    print(('ok: ' if cond else 'FAIL: ') + 'MEM: ' + what)
    if not cond:
        fails += 1


def lines(tag):
    p = os.path.join(LOG, tag + '.err')
    if not os.path.exists(p):
        return []
    with open(p, errors='replace') as f:
        return [l.rstrip('\n') for l in f if l.startswith('x7fe: ')]


def mb(b):
    """sysinfo_size(): whole MB from 999500 bytes"""
    return '%d MB' % ((b + 500000) // 1000000)


def expected(rss):
    m = memfix.MEMINFO
    total = m['MemTotal'] * KB
    fe = sys_ = mapped = 0
    procs = []
    for pid, comm, pss, pss_file, r, r_file in memfix.PROCS:
        size, fil = (r, r_file) if rss else (pss, pss_file)
        if comm == 'x7-frontend':
            fe += size
        else:
            sys_ += size
        mapped += fil
        procs.append((comm, pid, size * KB))
    free = m['MemFree']
    used = m['MemTotal'] - free
    cache = max(m['Cached'] + m['Buffers'] - m['Shmem'] - mapped, 0)
    kernel = used - fe - sys_ - cache
    seg = [fe * KB, sys_ * KB, kernel * KB, cache * KB, free * KB]
    return total, seg, procs


READ = re.compile(r'x7fe: mem read files=(\d+) procs=(\d+) kthreads=(\d+) '
                  r'pss=(\d) us=(-?\d+) total=(\d+) seg=([\d,]+)$')
NAMES = {'x7-frontend': 'X7 Game', 'x7-hwmon': 'Hardware monitor',
         'x7-padd': 'Controller daemon'}


def reads(ls):
    out = []
    for l in ls:
        m = READ.match(l)
        if m:
            out.append({'files': int(m.group(1)), 'procs': int(m.group(2)),
                        'kthreads': int(m.group(3)), 'pss': int(m.group(4)),
                        'us': int(m.group(5)), 'total': int(m.group(6)),
                        'seg': [int(x) for x in m.group(7).split(',')]})
    return out


def rows(ls):
    """the last rows the page drew: [(title, bytes, shown size)]"""
    last = None
    for l in ls:
        if l.startswith('x7fe: mem rows'):
            last = re.findall(r'\[([^|\]]*)\|(\d+)\|([^\]]*)\]', l)
    return [(t, int(b), s) for t, b, s in (last or [])]


def check_numbers(tag, rss):
    ls = lines(tag)
    rd = reads(ls)
    total, seg, procs = expected(rss)
    ok(len(rd) > 0, '%s: /proc read when the page opened' % tag)
    ok(all(sum(r['seg']) == r['total'] for r in rd),
       '%s: the five parts add up to MemTotal in every read' % tag)
    ok(all(r['total'] == total and r['seg'] == seg for r in rd),
       '%s: the parts are the fixture\'s (%s)' % (tag, ','.join(map(str, seg))))
    ok(all(r['procs'] == len(memfix.PROCS) for r in rd),
       '%s: %d user processes (the zombie left out)' % (tag, len(memfix.PROCS)))
    nk = len(memfix.KTHREADS) + len(memfix.KTHREADS_OLD)
    ok(all(r['kthreads'] == nk for r in rd),
       '%s: %d kernel threads, with and without the Kthread line' % (tag, nk))
    ok(all(r['pss'] == (0 if rss else 1) for r in rd),
       '%s: the sizes are %s' % (tag, 'RSS (no smaps_rollup)' if rss
                                 else 'PSS (smaps_rollup)'))
    ok(any(l == 'x7fe: mem sizes ' + ('rss (said on the page)' if rss
                                      else 'pss') for l in ls),
       '%s: the page says %s' % (tag, 'the sizes are RSS' if rss
                                 else 'nothing about RSS'))
    # the rows: the processes and the kernel's, largest first, named
    want = sorted([(NAMES.get(c, c), b) for c, _, b in procs] +
                  [('Kernel', seg[2])], key=lambda r: -r[1])
    got = [(t, b) for t, b, _ in rows(ls) if not t.startswith('Last game')]
    ok(got == want, '%s: the rows, largest first: %s' %
       (tag, ', '.join('%s %s' % (t, mb(b)) for t, b in got)))
    ok(not any('x7-thumb' in t for t, _ in got),
       '%s: no row for the zombie' % tag)
    fe = [r for r in rows(ls) if r[0] == 'X7 Game']
    ok(bool(fe) and fe[0][2] == mb(seg[0]),
       '%s: X7 Game shows %s' % (tag, mb(seg[0])))
    pct = (seg[0] * 100 + total // 2) // total
    use = mb(seg[0] + seg[1] + seg[2])
    front = 'x7fe: mem front X7 Game: %s · %d%% of the memory |  | ' \
            'total %s, in use %s' % (mb(seg[0]), pct, mb(total), use)
    ok(front in ls, '%s: the front: %s' % (tag, front[len('x7fe: mem '):]))
    return ls, rd


# the light page, PSS: the numbers; the reads only while the page is up
ls, rd = check_numbers('mem_pss', False)
state, bad, opened, polls = 'closed', 0, 0, 0
for l in ls:
    if l == 'x7fe: mem open':
        state = 'open'
        opened += 1
    elif l == 'x7fe: mem closed':
        state = 'closed'
    elif READ.match(l):
        if state != 'open':
            bad += 1
        else:
            polls += 1
ok(opened == 1 and bad == 0,
   'mem_pss: /proc is read only while the page is open (%d read%s outside)'
   % (bad, '' if bad == 1 else 's'))
# 5 s open: the read at the opening and one every 2 s (2000, 4000)
ok(3 <= polls <= 4, 'mem_pss: read at the opening and every 2 s while up '
   '(%d reads in 5 s)' % polls)
ok(any(l.startswith('x7fe: mem front File cache: ') and
       '| Given back when a game needs it |' in l for l in ls),
   'mem_pss: File cache picked: said to be given back')
ok(all(r['us'] >= 0 for r in rd), 'mem_pss: a read costs %s us on this PC '
   '(%d files)' % (max(r['us'] for r in rd) if rd else -1,
                   rd[0]['files'] if rd else 0))

check_numbers('mem_dark', False)
check_numbers('mem_rss', True)

# the bar's grow-in (usage.c, Storage's own): once as the page opens (not
# again back from the processes), its frames painting the bar alone;
# Reduce motion Mild: none
ls = lines('mem_pss')
boxes = sum(l.startswith('x7fe: mem bar box') for l in ls)
ok(sum(l == 'x7fe: mem grow armed' for l in ls) == 1 and
   any(l.startswith('x7fe: mem grow done') for l in ls) and boxes >= 5,
   'mem_pss: the bar grows in once, as Storage\'s (%d frames of the bar '
   'alone)' % boxes)
ls = lines('mem_rm')
ok(any(l == 'x7fe: mem grow off (Reduce motion)' for l in ls) and
   not any(l.startswith('x7fe: mem grow ms=') for l in ls),
   'mem_rm: Reduce motion Mild: the bar as it ends, at once')

# the last game: VmHWM sampled by launch.c's hooks, the first row
if GAME:
    for tag in ('mem_game', 'mem_game_dark'):
        ls = lines(tag)
        hwm = memfix.GAME_HWM * KB
        r = rows(ls)
        ok(any(l.startswith('x7fe: mem game sample ') and
               'peak=%d' % hwm in l for l in ls),
           '%s: the game\'s VmHWM sampled in the wait loop' % tag)
        ok(any(l.startswith('x7fe: mem last game ') and
               l.endswith('peak=%d' % hwm) for l in ls),
           '%s: kept as the last game\'s peak' % tag)
        ok(bool(r) and r[0][0].startswith('Last game: ') and
           r[0][1] == hwm and r[0][2] == mb(hwm),
           '%s: the first row is "%s", %s' %
           (tag, r[0][0] if r else '-', r[0][2] if r else '-'))
        samples = sum(l.startswith('x7fe: mem game sample ') for l in ls)
        ok(1 <= samples <= 4, '%s: sampled at a low rate (%d samples in '
           'a ~6 s game)' % (tag, samples))
        # no page read while the game ran (the page was closed)
        st, bad = 'closed', 0
        for l in ls:
            if l == 'x7fe: mem open':
                st = 'open'
            elif l == 'x7fe: mem closed':
                st = 'closed'
            elif READ.match(l) and st != 'open':
                bad += 1
        ok(bad == 0, '%s: no page read outside the page' % tag)
else:
    print('SKIP: MEM: the last game row (launch.c has no mem_* hooks yet)')

sys.exit(1 if fails else 0)

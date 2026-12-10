#!/bin/bash
# reopen - the Storage sub-pages are never blank: Storage > Games opened,
# left and opened again, with and without the storage cache, with a scan
# running, after leaving the Settings tab and after leaving Storage in the
# middle of a first scan; an empty category says so, only once the card is
# read. Runs the frontend's test build (tests/frontend/common.sh) in a work
# directory of its own.
#
#   bash tests/storscan/reopen.sh          (X7_SRC: another source tree)
#
# The test build logs what each list shows when it changes:
#   x7fe: storage list <page> <rows|checking|noread|empty> rows=N visit=V
# (visit: how many times a sub-page was opened). Checked here: every visit
# of a list with games shows its rows or "Checking the card... N%", never
# "empty" or nothing; the list area of each snapshot is not blank.
HERE_RO=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
REPO_RO=$(cd "$HERE_RO/../.." && pwd)
# a /share of our own: never the one another suite of the run uses
PGSHARE=/dev/shm/x7-reopen-$$
export PGSHARE
if [ -n "${X7TEST_WORK:-}" ]; then
	# a directory of our own in the runner's work directory (the
	# frontend suites' files stay as they are)
	X7TEST_WORK=$X7TEST_WORK/storage-reopen
	rm -rf "$X7TEST_WORK"
	mkdir -p "$X7TEST_WORK"
	export X7TEST_WORK
	# common.sh's trap removes PGSHARE (it ends in our pid); this
	# directory of ours goes with it, unless it is to be kept
	x7_cleanup_more() {
		[ "${X7TEST_KEEP:-0}" = 1 ] || rm -rf "$X7TEST_WORK"
	}
fi
# (run alone: common.sh makes the work directory and removes it, and
# PGSHARE with it)
. "$REPO_RO/tests/frontend/common.sh"
mkdir -p "$OUT" "$LOG"
build_asan

mktree "$PGBASE"
chmod -R u+w "$PGBASE"
# enough files that a scan of one entry a frame (X7FE_STOR_BUDGET=0) takes
# seconds: the pages are opened and left while it runs
mkdir -p "$PGBASE/share/music/Many"
for i in $(seq -w 1 150); do
	printf 'song %s' "$i" >"$PGBASE/share/music/Many/song$i.mp3"
done
fresh() {
	rm -rf "$PGROOT" "$PGSHARE"
	cp -a "$PGBASE" "$PGROOT"
	mv "$PGROOT/share" "$PGSHARE" && ln -s "$PGSHARE" "$PGROOT/share"
}
CACHE=$PGSHARE/system/x7-storage.cache
# Settings > Storage, Games picked (the first category)
STOR='R1,w500,R1,w600,D,A,w900'
SLOW=X7FE_STOR_BUDGET=0

# 1. no cache, a slow first scan: Games opened, left, opened again while
# the card is read, then once it is read; Storage left at the end (the
# cache is written then if it was still being written)
fresh
run ro_first "$PGROOT" "$STOR,sRO-main,A,w600,sRO-first-1,B,w600,A,w600,sRO-first-2,B,w600,A,w600,sRO-first-3,w40000,sRO-first-done,B,w600,A,w600,sRO-first-4,B,w600,B,w600,q" $SLOW
ck "no cache: the storage cache is there after the first scan" test -s "$CACHE"

# 2. the cache, nothing changed: the rows at once, every visit
run ro_cache "$PGROOT" "$STOR,A,w600,sRO-cache-1,B,w600,A,w600,sRO-cache-2,B,w600,A,w600,sRO-cache-3,q"

# 3. the cache, the card changed: a scan runs while the cached rows show
printf 'new' >"$PGSHARE/roms/snes/newgame.smc"
run ro_rescan "$PGROOT" "$STOR,A,w600,sRO-rescan-1,B,w600,A,w600,sRO-rescan-2,B,w600,A,w40000,sRO-rescan-3,q" $SLOW

# 4. no cache: the Settings tab left and come back to while on Games, and
# Storage left in the middle of the first scan and opened again
fresh
run ro_tab "$PGROOT" "$STOR,A,w600,sRO-tab-1,L1,w600,R1,w600,sRO-tab-2,B,w600,B,w600,A,w900,A,w600,sRO-tab-3,w40000,sRO-tab-4,q" $SLOW

# 5. no games at all: "checking" while the card is read, then the empty
# message (and only then)
fresh
rm -rf "$PGSHARE/roms"/*
run ro_empty "$PGROOT" "$STOR,A,w600,sRO-empty-1,w40000,sRO-empty-2,q" $SLOW

python3 - "$LOG" "$OUT" <<'EOF' || fail=1
import os, re, sys
log, out = sys.argv[1], sys.argv[2]
bad = 0

def ck(msg, ok):
    global bad
    print(("ok: " if ok else "FAIL: ") + msg)
    if not ok:
        bad = 1

def lists(tag, page='games'):
    """(visit, state, rows) for each logged change of the page's list"""
    t = open(os.path.join(log, tag + '.err'), errors='replace').read()
    return [(int(v), s, int(r)) for p, s, r, v in re.findall(
        r'storage list (\S+) (\S+) rows=(\d+) visit=(\d+)', t) if p == page]

def visits(tag):
    v = {}
    for visit, st, rows in lists(tag):
        v.setdefault(visit, []).append((st, rows))
    return v

def ppm(name):
    with open(os.path.join(out, name + '.ppm'), 'rb') as f:
        data = f.read()
    m = re.match(rb'P6\s+(\d+)\s+(\d+)\s+(\d+)\s', data)
    w, h = int(m.group(1)), int(m.group(2))
    return w, h, data[m.end():]

def list_area_drawn(name, x0=10, x1=390, y0=78, y1=438):
    """more than the page's own colour in the list area"""
    w, h, px = ppm(name)
    seen = set()
    for y in range(y0, y1, 2):
        for x in range(x0, x1, 2):
            i = 3 * (y * w + x)
            seen.add(px[i:i + 3])
    return len(seen) > 2

for tag, n in (('ro_first', 4), ('ro_cache', 3), ('ro_rescan', 3),
               ('ro_tab', 2)):
    v = visits(tag)
    ck('%s: %d visits of Storage > Games logged (%s)' % (tag, n, sorted(v)),
       len(v) >= n)
    ck('%s: never an empty or unreadable list where there are games (%s)'
       % (tag, [x for x in lists(tag) if x[1] not in ('rows', 'checking')]),
       all(s in ('rows', 'checking') for _, s, _ in lists(tag)))
    # (ro_first and ro_tab leave some visits while the card is still
    # read: there the last one, made after it, must end with the rows)
    early = tag in ('ro_first', 'ro_tab')
    ck('%s: %s ends showing the rows' % (tag, 'the last visit' if early
                                         else 'every visit'),
       bool(v) and (v[max(v)][-1][0] == 'rows' if early else
                    all(states[-1][0] == 'rows' for states in v.values())))

v = visits('ro_first')
ck('no cache: the first visits say the card is being checked (%s)'
   % [v.get(1), v.get(2)],
   v.get(1, [('?',)])[0][0] == 'checking' and
   v.get(2, [('?',)])[0][0] == 'checking')
ck('no cache: once read, every visit shows the rows at once (%s)'
   % [v.get(4)], v.get(4, [('?',)])[0][0] == 'rows')
t = open(os.path.join(log, 'ro_first.err'), errors='replace').read()
ck('no cache: the main page said how far it was (%s)'
   % re.findall(r'storage main (.*)', t)[:2],
   re.search(r'storage main Checking the card\.\.\. \d+%', t) is not None)
pct = [int(p) for p in re.findall(r'storage main Checking the card\.\.\. (\d+)%', t)]
ck('no cache: the progress never goes back, and moves (%s)' % pct[:12],
   pct == sorted(pct) and len(set(pct)) >= 2)
v = visits('ro_cache')
ck('cache: every visit shows its rows at once (%s)' % v,
   all(states[0][0] == 'rows' for states in v.values()))
v = visits('ro_rescan')
ck('a scan running, the cache there: the cached rows at once (%s)' % v,
   all(states[0][0] == 'rows' for states in v.values()))
t = open(os.path.join(log, 'ro_rescan.err'), errors='replace').read()
ck('a scan running: it did run and found the change',
   'storage scan done changed=1' in t)
v = visits('ro_tab')
ck('Settings tab left and back on Games: still a list or its state (%s)'
   % v, all(s in ('rows', 'checking') for st in v.values() for s, _ in st))
t = open(os.path.join(log, 'ro_tab.err'), errors='replace').read()
ck('Storage left in a first scan and opened again: checked again '
   '(%d scans opened without a cache)'
   % t.count('storage open cache=0 scanning=1'),
   t.count('storage open cache=0 scanning=1') >= 2)
e = lists('ro_empty')
ck('no games: "checking" first, then the empty message (%s)' % e,
   e and e[0][1] == 'checking' and e[-1][1] == 'empty' and
   all(s != 'empty' for _, s, _ in e[:-1]))
for name in ('RO-first-1', 'RO-first-2', 'RO-first-3', 'RO-first-done',
             'RO-first-4', 'RO-cache-1', 'RO-cache-2', 'RO-cache-3',
             'RO-rescan-1', 'RO-rescan-2', 'RO-rescan-3', 'RO-tab-1',
             'RO-tab-2', 'RO-tab-3', 'RO-tab-4', 'RO-empty-1', 'RO-empty-2'):
    ck('%s: the list area is not blank' % name, list_area_drawn(name))
ck('RO-main: the main page is not blank',
   list_area_drawn('RO-main', 10, 630, 330, 400))
sys.exit(bad)
EOF
echo "== storage reopen: $([ "$fail" -eq 0 ] && echo PASS || echo FAIL) =="
exit "$fail"

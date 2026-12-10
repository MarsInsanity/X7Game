#!/bin/bash
# gone - what a delete on the Storage pages took away shows at once, before
# the rescan that follows it says so itself: a game's save states deleted,
# then the game with its saves and states (the second delete of the same
# game, merged into the first one's note). Runs the frontend's test build
# (tests/frontend/common.sh) in a work directory of its own, as reopen.sh.
#
#   bash tests/storscan/gone.sh            (X7_SRC: another source tree)
#
# The test build logs what the Games list shows when it changes
# ("x7fe: storage list games rows rows=N visit=V"), each delete
# ("storage freed action=A") and the end of a scan ("storage scan done").
# Checked: after the game is deleted, the list has one row fewer before
# the (slow) rescan ends.
HERE_GO=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
REPO_GO=$(cd "$HERE_GO/../.." && pwd)
PGSHARE=/dev/shm/x7-reopen-$$
export PGSHARE
if [ -n "${X7TEST_WORK:-}" ]; then
	X7TEST_WORK=$X7TEST_WORK/storage-gone
	rm -rf "$X7TEST_WORK"
	mkdir -p "$X7TEST_WORK"
	export X7TEST_WORK
	x7_cleanup_more() {
		[ "${X7TEST_KEEP:-0}" = 1 ] || rm -rf "$X7TEST_WORK"
	}
fi
. "$REPO_GO/tests/frontend/common.sh"
mkdir -p "$OUT" "$LOG"
build_asan

mktree "$PGBASE"
chmod -R u+w "$PGBASE"
# enough files that a scan of one entry a frame takes seconds
mkdir -p "$PGBASE/share/music/Many" "$PGBASE/share/saves/snes"
for i in $(seq -w 1 150); do
	printf 'song %s' "$i" >"$PGBASE/share/music/Many/song$i.mp3"
done
# zelda: the biggest game (its states), the first row of the list
head -c 9000 /dev/zero >"$PGBASE/share/saves/snes/zelda.state1"
printf 'srm' >"$PGBASE/share/saves/snes/zelda.srm"
rm -rf "$PGROOT" "$PGSHARE"
cp -a "$PGBASE" "$PGROOT"
mv "$PGROOT/share" "$PGSHARE" && ln -s "$PGSHARE" "$PGROOT/share"
# Settings > Storage, the Games list
STOR='R1,w500,R1,w600,D,A,w900,A,w600'

# 1. the cache, made at the normal pace
run go_cache "$PGROOT" "$STOR,B,w600,B,w600,q"
ck "the storage cache is there" test -s "$PGSHARE/system/x7-storage.cache"

# 2. one entry a frame: X on zelda, "Delete its save states", Delete; then
# X again, "Delete the game, saves and states", Delete - while the rescan
# the first delete started still runs
run go_del "$PGROOT" "$STOR,X,w300,D,A,w600,D,A,w900,X,w300,D,A,w600,D,A,w900,q" \
    X7FE_STOR_BUDGET=0
ck "zelda's file is gone" test ! -e "$PGSHARE/roms/snes/zelda.smc"

python3 - "$LOG/go_del.err" <<'EOF' || fail=1
import re, sys
t = open(sys.argv[1], errors='replace').read().splitlines()
bad = 0

def ck(msg, ok):
    global bad
    print(("ok: " if ok else "FAIL: ") + msg)
    if not ok:
        bad = 1

freed = [i for i, l in enumerate(t) if 'storage freed action=' in l]
ck('two deletes (%d)' % len(freed), len(freed) == 2)
if len(freed) == 2:
    rows = [(i, int(m.group(1))) for i, l in enumerate(t)
            for m in [re.search(r'storage list games \S+ rows=(\d+)', l)] if m]
    before = [r for i, r in rows if i < freed[1]]
    done = [i for i, l in enumerate(t) if 'storage scan done' in l and
            i > freed[1]]
    end = done[0] if done else len(t)
    after = [r for i, r in rows if freed[1] < i < end]
    ck('the game deleted second is gone from the list before the rescan '
       'ends (rows before %s, after %s, scan done at %s)'
       % (before[-1:], after, done[:1]),
       bool(before) and before[-1] - 1 in after)
sys.exit(bad)
EOF
echo "== storage gone: $([ "$fail" -eq 0 ] && echo PASS || echo FAIL) =="
exit "$fail"

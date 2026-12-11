#!/bin/bash
# glassshell - a console whose shell is glass (the Ports R36S: its OBJ's g_
# material) in the Games tab:
#   - scene.c keeps a .x7s's glass and glow bits, and x7s_shell() recolours
#     exactly the shell (shelltest.c), the counts as the OBJ has them;
#   - the carousel draws the glass (frame.c flushes it after the solids;
#     before, a game model's glass never showed);
#   - the shell follows Settings > Customization > Colors > Handheld color
#     (handheld.c's colourways): a see-through and a solid one at start,
#     and a change while the frontend runs shows on Home and in the list
#     view (its shelf posed again: views.c releases the list views while
#     Settings is up).
# The Ports R36S stands in for the SNES's console here (ports.x7s copied to
# snes.x7s), so none of it depends on the Ports system. Snapshots GS-*.
# Sourced by pages.sh after the other scenarios, or run alone (it then
# builds and makes its own tree).
if [ -z "${PGDIR:-}" ] || ! type run >/dev/null 2>&1; then
	PGDIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
	. "$PGDIR/common.sh"
	mkdir -p "$OUT" "$LOG"
	build_asan
	GS_ALONE=1
fi

echo "== GS: the glass shell: scene.c, x7s_shell() (shelltest) =="
GST=$X7TEST_WORK/shelltest
GSM=usr/share/x7game/frontend/models
rm -rf "$GST" && mkdir -p "$GST"
mktree "$GST/root"
if gcc -O1 -g -fsanitize=address,undefined -std=gnu11 -DX7_HEADLESS -Wall \
    -Wextra -Wno-unused-parameter -I"$SRC" -o "$GST/bin" \
    "$PGDIR/shelltest.c" -lm 2>"$LOG/shelltest.log"; then
	ASAN_OPTIONS=detect_leaks=1 "$GST/bin" "$GST/root/$GSM/ports.x7s" \
		>"$LOG/shelltest.out" 2>&1 || fail=1
	grep -E '^(ok|FAIL)' "$LOG/shelltest.out"
	grep -qE 'AddressSanitizer|runtime error' "$LOG/shelltest.out" &&
		{ echo "FAIL: sanitizer in shelltest"; fail=1; }
	# the triangles by material as the OBJ files have them
	python3 -B - "$LOG/shelltest.out" "$REPO/assets/models" <<'EOF' || fail=1
import re, sys
out, models = sys.argv[1:]
got = {}
for ln in open(out):
    f = ln.split()
    if len(f) >= 3 and f[0] in ('console', 'media') and f[1] != 'nshell':
        got[tuple(f[:-1])] = int(f[-1])

def obj(path):
    """triangles per kind: glass by opacity, glow, the rest"""
    n, mat = {}, ''
    for ln in open(path):
        if ln.startswith('usemtl '):
            mat = ln.split()[1]
        elif ln.startswith('f '):
            k = len(ln.split()) - 3
            m = re.match(r'g_[0-9A-Fa-f]{6}_(\d)$', mat)
            key = ('glass', m.group(1)) if m else \
                  ('glow',) if mat.startswith('e_') else ('solid',)
            n[key] = n.get(key, 0) + k
    return n
fails = 0
for part, folder in (('console', 'consoles'), ('media', 'media')):
    want = obj('%s/%s/ports.obj' % (models, folder))
    for key, n in sorted(want.items()):
        g = got.get((part,) + key, 0)
        ok = g == n
        fails += not ok
        print('%s: GS %s %s: %d triangles, the OBJ has %d'
              % ('ok' if ok else 'FAIL', part, ' '.join(key), g, n))
    extra = [k for k in got if k[0] == part and k[1:] not in want and got[k]]
    fails += bool(extra)
    print('%s: GS %s: no kind the OBJ does not have (%s)'
          % ('FAIL' if extra else 'ok', part, extra))
sys.exit(1 if fails else 0)
EOF
else
	echo "FAIL: shelltest build"; cat "$LOG/shelltest.log"; fail=1
fi

echo "== GS: the glass shell on Home and in the list, its Handheld color =="
# the R36S as the SNES's console, the SNES alone
gs_tree() {	# gs_tree <settings lines...>
	mktree "$PGROOT"
	rm -rf "$PGROOT/share/roms/psx" "$PGROOT/share/roms/fbneo"
	cp "$PGROOT/$GSM/ports.x7s" "$PGROOT/$GSM/snes.x7s"
	[ $# -gt 0 ] && printf '%s\n' "$@" >>"$PGROOT/share/system/x7-settings.cfg"
}
# Settings > Customization > Colors > Handheld color, Right eight times
# (Transparent purple, the first, to Yellow, the last: handheld.c), back to
# the Games tab (L1 twice)
. "$PGDIR/rtlwalks.sh"
gs_cust=$(rtl_set_rows | grep -n -x Customization | cut -d: -f1)
gs_to=$(printf ',D%.0s' $(seq $((${gs_cust:-1} - 1))))
GS_SWITCH="L1,w700${gs_to},A,w800,D,D,D,A,w900,D,w300$(printf ',R,w200%.0s' $(seq 8)),w300,sGS-@-colors,B,w600,B,w600,L1,w700,L1,w900"
gs_tree
run gs-purple "$PGROOT" "w900,sGS-purple,q"
gs_tree handheld_color=yellow
run gs-yellow "$PGROOT" "w900,sGS-yellow,q"
gs_tree
run gs-live "$PGROOT" "w900,sGS-live-before,${GS_SWITCH//@/live},sGS-live-after,q"
cp "$PGROOT/share/system/x7-settings.cfg" "$LOG/gs-live.cfg"
gs_tree systems_view=list
run gs-list "$PGROOT" "w900,sGS-list-before,${GS_SWITCH//@/list},sGS-list-after,q"
python3 -B - "$OUT" "$LOG/gs-live.cfg" <<'EOF' || fail=1
import os, sys
out, cfg = sys.argv[1:]

def counts(name, box):
    """pixels of the shell's two colourways in box: Transparent purple
    blended over the page (blue over green, red over green) and Yellow,
    shaded (red and green high, blue low)"""
    with open(os.path.join(out, name + '.ppm'), 'rb') as f:
        data = f.read().split(b'\n', 3)[3]
    x0, y0, x1, y1 = box
    p = y = 0
    for yy in range(y0, y1):
        row = data[(yy * 640 + x0) * 3:(yy * 640 + x1) * 3]
        for i in range(0, len(row), 3):
            r, g, b = row[i], row[i + 1], row[i + 2]
            if b - g > 30 and r - g > 8:
                p += 1
            if r > 150 and g > 120 and r - b > 70 and g - b > 50:
                y += 1
    return p, y

HOME = (0, 60, 640, 440)
LIST = (396, 74, 640, 444)
fails = 0

def ck(ok, msg):
    global fails
    print(('ok: ' if ok else 'FAIL: ') + msg)
    fails += not ok

def purple(name, box, what):
    p, y = counts(name, box)
    ck(p > 1500 and y < p / 10, '%s: the shell is glass in Transparent '
       'purple (%d purple, %d yellow px)' % (what, p, y))

def yellow(name, box, what):
    p, y = counts(name, box)
    ck(y > 1500 and p < y / 10, '%s: the shell is solid Yellow (%d yellow, '
       '%d purple px)' % (what, y, p))

purple('GS-purple', HOME, 'Home, Handheld color unset')
yellow('GS-yellow', HOME, 'Home, handheld_color=yellow')
purple('GS-live-before', HOME, 'Home before the change')
yellow('GS-live-after', HOME, 'Home after Yellow was picked in Settings')
ck('handheld_color=yellow\n' in open(cfg).read(),
   'the change was saved (handheld_color=yellow)')
purple('GS-list-before', LIST, 'the list view before the change')
yellow('GS-list-after', LIST, 'the list view after it (the shelf posed '
       'again)')
sys.exit(1 if fails else 0)
EOF
unset gs_cust gs_to GS_SWITCH
if [ -n "${GS_ALONE:-}" ]; then
	echo "== glassshell: $([ "$fail" -eq 0 ] && echo PASS || echo FAIL) =="
	exit "$fail"
fi

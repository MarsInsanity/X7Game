#!/bin/bash
# grow - the Storage page's bar filling as the page opens, over the
# frontend's test build: every stretch from its left end to its size, left
# to right, staggered, ending by 800 ms; the frames between painting the
# bar's rows alone; the end the same picture as the bar at rest; Reduce
# motion Mild and Max the end at once; a return from a category's page not
# playing it again; new numbers (a clean-up) moving only to them; right to
# left (forced) the same growth from the bar's right end, leftwards. Runs in
# a work directory and a /share of its own.
#
#   bash tests/storscan/grow.sh          (X7_SRC: another source tree)
#   STRIP_DIR=dir bash tests/storscan/grow.sh   (the 6-frame strips, PNG)
HERE_GR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
REPO_GR=$(cd "$HERE_GR/../.." && pwd)
PGSHARE=/dev/shm/x7-grow-$$
export PGSHARE
if [ -n "${X7TEST_WORK:-}" ]; then
	X7TEST_WORK=$X7TEST_WORK/storage-grow
	rm -rf "$X7TEST_WORK"
	mkdir -p "$X7TEST_WORK"
	export X7TEST_WORK
	trap 'rm -rf "$PGSHARE"; [ "${X7TEST_KEEP:-0}" = 1 ] || rm -rf "$X7TEST_WORK"' EXIT
fi
. "$REPO_GR/tests/frontend/common.sh"
mkdir -p "$OUT" "$LOG"
build_asan

mktree "$PGBASE"
chmod -R u+w "$PGBASE"
S=$PGBASE/share
mkdir -p "$S/music/Album" "$S/videos" "$S/books" "$S/bios" "$S/saves/snes" \
	 "$S/photos" "$S/system/retroarch/cache"
# a card of many categories (sparse files: the sizes of a real card)
truncate -s 3G "$S/roms/snes/mario.smc"
truncate -s 4G "$S/roms/psx/Chrono Cross/game.bin"
truncate -s 700M "$S/saves/snes/mario.state"
truncate -s 2500M "$S/music/Album/01 Long song.flac"
truncate -s 4G "$S/videos/clip.mp4"
truncate -s 600M "$S/books/novel.epub"
truncate -s 900M "$S/bios/scph1001.bin"
truncate -s 1300M "$S/photos/beach.jpg"
truncate -s 1500M "$S/stuff.zip"
# RetroArch's cache: "Clear the cache" gives the open page new numbers
truncate -s 400M "$S/system/retroarch/cache/core.tmp"
CARD="X7FE_STOR_CARD=64000000000,43000000000"
fresh() {
	rm -rf "$PGROOT" "$PGSHARE"
	cp -a "$PGBASE" "$PGROOT"
	mv "$PGROOT/share" "$PGSHARE" && ln -s "$PGSHARE" "$PGROOT/share"
}
cfg() { printf '%s\n' "$@" >>"$PGSHARE/system/x7-settings.cfg"; }
# the scan once, its cache kept in the tree: every run then opens on the
# numbers at once (a first visit would grow System alone, the card not
# read yet, then move to the scan's numbers)
fresh
run gr_warm "$PGROOT" "R1,w500,R1,w600,D,A,w3000,q" $CARD
cp -a "$PGSHARE/system/x7-storage.cache" "$S/system/" 2>/dev/null ||
	{ echo "FAIL: no storage cache after the warm-up"; fail=1; }

OPEN='R1,w500,R1,w600,D,A'
for th in light dark; do
	t=${th:0:1}
	fresh
	[ $th = dark ] && cfg theme=dark
	# the opening frame by frame (the slide takes 250 ms), the end, then
	# Games and back (no replay), a while at rest
	run gr_$t "$PGROOT" "$OPEN,w260,sGR-$t-0,w150,sGR-$t-1,w150,sGR-$t-2,w150,sGR-$t-3,w150,sGR-$t-4,w600,sGR-$t-end,A,w900,B,w900,sGR-$t-back,q" $CARD
	# Reduce motion Mild: the end in the slide's first frame after
	fresh
	[ $th = dark ] && cfg theme=dark
	cfg reduce_motion=1
	run gr_${t}m "$PGROOT" "$OPEN,w260,sGR-$t-mild-0,w1100,sGR-$t-mild-end,q" $CARD
done
# Reduce motion Max: no slide, the end at once
fresh
cfg reduce_motion=2
run gr_x "$PGROOT" "$OPEN,w40,sGR-max-0,q" $CARD
# new numbers on the open page: a song added since the cache was written,
# found by the rescan behind the page once the opening is over (the scan
# slowed to an entry a frame); the card's used stays (X7FE_STOR_CARD), so
# Music's stretch grows and System's gives way
fresh
truncate -s 3G "$PGSHARE/music/Album/03 New song.flac"
touch -d '2030-01-01' "$PGSHARE/music/Album" "$PGSHARE/music"
run gr_c "$PGROOT" "$OPEN,w9000,q" $CARD X7FE_STOR_BUDGET=0
# right to left (forced, docs/RTL-PLAN.md 4.1): the same growth on the
# mirrored bar, each stretch from its right end, leftwards
fresh
# (the shoulders are the screen's there, D1: L1 twice reaches Settings)
run gr_r "$PGROOT" "L1,w500,L1,w600,D,A,w260,sGR-r-0,w150,sGR-r-1,w150,sGR-r-2,w150,sGR-r-3,w150,sGR-r-4,w600,sGR-r-end,q" \
    $CARD X7FE_FORCE_RTL=1

python3 - "$LOG" "$OUT" <<'EOF' || fail=1
import os, re, sys
log, out = sys.argv[1], sys.argv[2]
bad = 0

def ck(msg, ok):
    global bad
    print(("ok: " if ok else "FAIL: ") + msg)
    if not ok:
        bad = 1

def err(tag):
    return open(os.path.join(log, tag + ".err"), errors="replace").read()

def ppm(name):
    with open(os.path.join(out, name + ".ppm"), "rb") as f:
        d = f.read()
    m = re.match(rb"P6\s+(\d+)\s+(\d+)\s+(\d+)\s", d)
    w, h = int(m.group(1)), int(m.group(2))
    return w, h, d[m.end():]

def below_header(img, y0=40):
    # the page under the status bar (its clock is the wall's)
    w, h, d = img
    return d[3 * w * y0:]

def plan(e):
    p = re.findall(r"storage grow plan n=(\d+) stagger=([\d.]+) seg=([\d.]+) "
                   r"end=([\d.]+)((?: \S+:\d+:[\d.]+)*)", e)
    if not p:
        return None
    n, st, sg, end, cats = p[-1]
    c = {}
    for x in cats.split():
        k, r, v = x.split(":")
        c[k] = (int(r), float(v))
    return int(n), float(st), float(sg), float(end), c

def frames(e):
    v = []
    for m in re.finditer(r"storage grow ms=(\d+)((?: \w+=[\d.]+)*)", e):
        d = {k: float(x) for k, x in re.findall(r"(\w+)=([\d.]+)",
                                                  m.group(2))}
        v.append((int(m.group(1)), d))
    return v

for t in ("l", "d"):
    e = err("gr_" + t)
    p = plan(e)
    ck("%s: a plan: %s" % (t, p and p[:4]), p is not None and p[0] >= 5 and
       40 <= p[1] <= 60 and p[3] <= 800 and p[2] <= 600)
    if p is None:
        continue
    n, st, sg, end, cats = p
    fr = frames(e)
    ck("%s: the growth's frames (%d, %d..%d ms)" % (t, len(fr),
       fr[0][0] if fr else -1, fr[-1][0] if fr else -1),
       len(fr) >= 10 and fr[-1][0] <= end)
    # monotonic: no stretch ever shrinks on its way
    mono = all(fr[i + 1][1][k] >= fr[i][1][k] - 1e-7
               for i in range(len(fr) - 1) for k in cats)
    ck("%s: every stretch only grows" % t, mono)
    # mid-way: partial, and ordered left to right (a stretch further left
    # is further along)
    mid = [f for f in fr if 250 <= f[0] <= 450]
    order = sorted(cats, key=lambda k: cats[k][0])
    def prog(f, k):
        return f[1][k] / cats[k][1] if cats[k][1] > 0 else 1
    part = any(0 < prog(f, k) < 0.98 for f in mid for k in cats)
    ordered = all(prog(f, a) >= prog(f, b) - 1e-4 for f in mid
                  for a, b in zip(order, order[1:]))
    ck("%s: mid-way the stretches are partial, the left ones further on "
       "(%s)" % (t, [round(prog(mid[0], k), 2) for k in order] if mid
                 else "no frame"), bool(mid) and part and ordered)
    ck("%s: the last stretch starts (n-1) x the stagger later" % t,
       any(f[1][order[-1]] == 0 for f in fr if f[0] < (n - 1) * st - 5) and
       all(f[1][order[-1]] > 0 for f in fr if f[0] >= (n - 1) * st + 1))
    boxes = e.count("storage bar box")
    ck("%s: the frames between paint the bar's rows alone (%d boxes for %d "
       "frames)" % (t, boxes, len(fr)), boxes >= len(fr) - 2)
    ck("%s: done, the legend and the text up" % t,
       "storage grow done" in e)
    # the mid snapshots differ from the end, the end equals the bar at rest
    # (Reduce motion's), the return from Games is the same picture again
    g = {s: ppm("GR-%s-%s" % (t, s)) for s in ("0", "1", "2", "3", "4",
                                              "end", "back", "mild-0",
                                              "mild-end")}
    ck("%s: the frames on the way differ from the end" % t,
       all(below_header(g[s]) != below_header(g["end"])
           for s in ("0", "1", "2")))
    ck("%s: the end is the bar at rest (Reduce motion's picture)" % t,
       below_header(g["end"]) == below_header(g["mild-end"]))
    ck("%s: Reduce motion Mild: the end in the first frame" % t,
       below_header(g["mild-0"]) == below_header(g["mild-end"]) and
       "storage grow off (Reduce motion)" in err("gr_%sm" % t) and
       "storage grow ms=" not in err("gr_%sm" % t))
    ck("%s: back from Games: no replay, the same picture" % t,
       e.count("storage grow armed") == 1 and
       below_header(g["back"]) == below_header(g["end"]))
gx = err("gr_x")
ck("Reduce motion Max: the end at once (no growth frame)",
   "storage grow off (Reduce motion)" in gx and "storage grow ms=" not in gx
   and below_header(ppm("GR-max-0")) == below_header(ppm("GR-l-end")))
ec = err("gr_c")
ch = ec[ec.find("storage grow change"):] if "storage grow change" in ec \
    else ""
cms = [int(x) for x in re.findall(r"storage grow ms=(\d+)", ch)]
cfr = frames(ch)
ck("new numbers (a rescan behind the open page): the stretches move to "
   "them in 250 ms, music up, system down (%s ms)" % cms[-3:],
   ec.find("storage grow done") < ec.find("storage grow change") and
   bool(cms) and max(cms) <= 250 and "storage grow done" in ch and
   len(cfr) >= 2 and cfr[-1][1]["music"] > cfr[0][1]["music"] and
   cfr[-1][1]["system"] < cfr[0][1]["system"] and
   ch.count("storage bar box") >= len(cfr) - 1)

# right to left: the same plan; mid-way the coloured stretches start at the
# bar's right end (left to right: at its left end); at rest the coloured
# span is at the mirrored place. The bar's colours are read on a row
# through its front (the light stays where it is, so the shades differ a
# little; the ends do not)
def coloured(img, y):
    w, h, d = img
    r = d[3 * w * y:3 * w * (y + 1)]
    return [x for x in range(w)
            if max(r[3 * x:3 * x + 3]) - min(r[3 * x:3 * x + 3]) > 40]

def bar_row(img):
    # the bar's middle: the row with the most coloured pixels above the
    # legend (the bar is in rows 80..200)
    best, by = -1, 0
    for y in range(80, 200, 2):
        n = len(coloured(img, y))
        if n > best:
            best, by = n, y
    return by

def span(img, y):
    c = coloured(img, y)
    return (min(c), max(c)) if c else None

er = err("gr_r")
pl, pr = plan(err("gr_l")), plan(er)
ck("right to left: the same growth (the plan %s)" % (pr and pr[:4],),
   pl is not None and pr is not None and pl[:4] == pr[:4] and
   {k: v[0] for k, v in pl[4].items()} == {k: v[0] for k, v in pr[4].items()})
gl_, gr_ = ppm("GR-l-end"), ppm("GR-r-end")
y = bar_row(gl_)
a, b = span(gl_, y) or (0, 0), span(gr_, y) or (0, 0)
ck("right to left at rest: the coloured stretches at the mirrored place "
   "(row %d: %s, mirrored %s)" % (y, a, b),
   abs(b[0] - (639 - a[1])) <= 3 and abs(b[1] - (639 - a[0])) <= 3)
ml, mr = span(ppm("GR-l-1"), y), span(ppm("GR-r-1"), y)
ck("right to left mid-way: the stretches grow from the bar's right end, "
   "leftwards (%s at rest %s; left to right %s at rest %s)" % (mr, b, ml, a),
   ml is not None and mr is not None and abs(ml[0] - a[0]) <= 3 and
   ml[1] < a[1] - 20 and abs(mr[1] - b[1]) <= 3 and mr[0] > b[0] + 20)
sys.exit(bad)
EOF
if [ -n "${STRIP_DIR:-}" ] && png_available; then
	mkdir -p "$STRIP_DIR"
	python3 - "$OUT" "$LOG" "$STRIP_DIR" <<'EOF'
import os, re, sys
from PIL import Image, ImageDraw
out, log, dst = sys.argv[1:4]
for t, name in (("l", "light"), ("d", "dark"), ("r", "rtl-light")):
    e = open(os.path.join(log, "gr_%s.err" % t), errors="replace").read()
    # each snapshot's time in the growth: the last grow line before it
    shots = ["0", "1", "2", "3", "4", "end"]
    when = {}
    last = 0
    for line in e.splitlines():
        m = re.search(r"storage grow ms=(\d+)", line)
        if m:
            last = int(m.group(1))
        m = re.search(r"snapshot GR-%s-(\S+)" % t, line)
        if m:
            when[m.group(1)] = last
        if "storage grow done" in line:
            last = -1
    pics = [Image.open(os.path.join(out, "GR-%s-%s.ppm" % (t, s)))
            for s in shots]
    gap, cap = 12, 28
    W = 6 * 640 + 5 * gap
    strip = Image.new("RGB", (W, 480 + cap),
                      (230, 232, 238) if t == "l" else (32, 34, 40))
    d = ImageDraw.Draw(strip)
    for i, (s, p) in enumerate(zip(shots, pics)):
        x = i * (640 + gap)
        strip.paste(p, (x, 0))
        lab = ("end (legend and text appear)" if s == "end" or
               when.get(s, 0) < 0 else "%d ms" % when.get(s, 0))
        d.text((x + 8, 486), lab, fill=(60, 60, 70) if t == "l"
               else (200, 202, 210))
    strip.save(os.path.join(dst, "storage-strip-%s.png" % name))
    print("strip:", os.path.join(dst, "storage-strip-%s.png" % name))
EOF
fi
echo "== storage grow: $([ "$fail" -eq 0 ] && echo PASS || echo FAIL) =="
exit "$fail"

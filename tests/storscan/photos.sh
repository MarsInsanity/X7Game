#!/bin/bash
# photos - the Storage file pages over the frontend's test build: the
# picked photo as a framed print with its thumbnail, a file deleted from
# Photos and from Music (X, Delete, the confirmation naming it), the
# refusals the page itself makes, and the light page's storage block (a
# light Free, still apart from System; the dark page as it was). Runs in
# a work directory and a /share of its own.
#
#   bash tests/storscan/photos.sh          (X7_SRC: another source tree)
#   SNAP_PNG=dir bash tests/storscan/photos.sh   (the snapshots as PNGs)
HERE_PH=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
REPO_PH=$(cd "$HERE_PH/../.." && pwd)
PGSHARE=/dev/shm/x7-photos-$$
export PGSHARE
if [ -n "${X7TEST_WORK:-}" ]; then
	X7TEST_WORK=$X7TEST_WORK/storage-photos
	rm -rf "$X7TEST_WORK"
	mkdir -p "$X7TEST_WORK"
	export X7TEST_WORK
	trap 'rm -rf "$PGSHARE"; [ "${X7TEST_KEEP:-0}" = 1 ] || rm -rf "$X7TEST_WORK"' EXIT
fi
. "$REPO_PH/tests/frontend/common.sh"
mkdir -p "$OUT" "$LOG"
build_asan

FIX=$HERE_PH/fixtures
mktree "$PGBASE"
chmod -R u+w "$PGBASE"
# the decoder program where the console has it (the test build finds it
# under its root), built with the sanitizers like the frontend
mkdir -p "$PGBASE/usr/libexec"
if gcc -O1 -g -fsanitize=address,undefined -std=gnu11 -Wall -Wextra -Werror \
	-I"$SRC" -o "$PGBASE/usr/libexec/x7-thumb" "$SRC/x7thumb.c" \
	2>"$LOG/x7-thumb-build.log"; then
	echo "ok: x7-thumb built, zero warnings"
else
	echo "FAIL: x7-thumb build"; cat "$LOG/x7-thumb-build.log"; fail=1
fi
S=$PGBASE/share
mkdir -p "$S/screenshots" "$S/photos/Trip" "$S/music/Album" "$S/videos" \
	 "$S/books" "$S/bios" "$S/saves/snes"
# the pictures, newest first in the list: the screenshot, the photo, a
# picture too big to open, one with a name too long for the list, one
# that is no picture
cp "$FIX/shot.png" "$S/screenshots/Mario-261209-101112.png"
cp "$FIX/photo.jpg" "$S/photos/Trip/beach.jpg"
truncate -s 1100M "$S/photos/Trip/huge.jpg"
LONG=photos/$(printf 'L%.0s' $(seq 1 200)).png
cp "$FIX/wide.png" "$S/$LONG"
printf 'not a picture\n' >"$S/photos/notes.jpg"
touch -d '2026-03-01 10:00' "$S/photos/notes.jpg"
touch -d '2026-03-02 10:00' "$S/$LONG"
touch -d '2026-03-03 10:00' "$S/photos/Trip/huge.jpg"
touch -d '2026-03-04 10:00' "$S/photos/Trip/beach.jpg"
touch -d '2026-03-05 10:00' "$S/screenshots/Mario-261209-101112.png"
# a card two thirds free, as the owner's (sparse files: the sizes of a
# real card, nothing written)
truncate -s 3G "$S/roms/snes/mario.smc"
truncate -s 4G "$S/roms/psx/Chrono Cross/game.bin"
truncate -s 700M "$S/saves/snes/mario.state"
truncate -s 2500M "$S/music/Album/01 Long song.flac"
truncate -s 9M "$S/music/Album/02 Song.mp3"
truncate -s 4G "$S/videos/clip.mp4"
truncate -s 600M "$S/books/novel.epub"
truncate -s 900M "$S/bios/scph1001.bin"
truncate -s 1500M "$S/stuff.zip"
# an app's file: listed in Other (it takes space), never deleted from here
mkdir -p "$S/apps/myapp"
truncate -s 2G "$S/apps/myapp/app.bin"
# (the used part the files above explain, so the page has nothing "not
# accounted for")
CARD="X7FE_STOR_CARD=64000000000,44400000000 X7FE_THUMB_WAIT=1"
fresh() {
	rm -rf "$PGROOT" "$PGSHARE"
	cp -a "$PGBASE" "$PGROOT"
	mv "$PGROOT/share" "$PGSHARE" && ln -s "$PGSHARE" "$PGROOT/share"
}
cfg_theme() { printf 'theme=%s\n' "$1" >>"$PGSHARE/system/x7-settings.cfg"; }
# n copies of a token list: reps R,w150 3 -> R,w150,R,w150,R,w150,
reps() { local i s=''; for ((i = 0; i < $2; i++)); do s="$s$1,"; done; printf '%s' "$s"; }
STOR='R1,w500,R1,w600,D,A,w1200'
# Photos is the fifth category: Games, Saves, Music, Video, Photos
PHOTOS="$STOR,R,w300,R,w300,R,w300,R,w300,A,w1500"
MUSIC="$STOR,R,w300,R,w300,A,w900"

for th in light dark; do
	t=${th:0:1}
	fresh
	[ $th = dark ] && cfg_theme dark
	# the block; Free picked (its swatch); the Photos page with the
	# print; the panel and the confirmation of the picked photo; then
	# down the list: the big one (no preview), the long name (its
	# Delete off), the one that is no picture
	run ph_$t "$PGROOT" "$STOR,sPH-$t-main,$(reps R,w150 9)w400,sPH-$t-free,$(reps L,w150 5)w400,A,w1500,sPH-$t-photos,X,w300,sPH-$t-panel,A,w600,sPH-$t-confirm,B,w300,B,w300,D,w1200,sPH-$t-photo2,D,w1200,sPH-$t-huge,D,w600,X,w300,sPH-$t-cut,A,w300,sPH-$t-cut-a,B,w300,D,w1200,sPH-$t-notpic,q" $CARD
done
# a photo deleted: X, Delete, the confirmation's Delete
fresh
run ph_del "$PGROOT" "$PHOTOS,X,w300,A,w600,D,A,w1500,sPH-deleted,w3000,q" $CARD
DEL_GONE=$([ -e "$PGSHARE/screenshots/Mario-261209-101112.png" ] && echo 0 || echo 1)
DEL_KEPT=$(ls "$PGSHARE/photos/Trip" | tr '\n' ' ')
# a song deleted from Music (the biggest first: the long song)
run mu_del "$PGROOT" "$MUSIC,X,w300,A,w600,D,A,w1500,q" $CARD
MU_GONE=$([ -e "$PGSHARE/music/Album/01 Long song.flac" ] && echo 0 || echo 1)
MU_KEPT=$([ -e "$PGSHARE/music/Album/02 Song.mp3" ] && echo 1 || echo 0)
# the long name (the third now the screenshot is gone): X, then A on its
# Delete: nothing happens
run ph_cut "$PGROOT" "$PHOTOS,D,w300,D,w300,X,w300,A,w300,A,w300,A,w600,q" $CARD
CUT_KEPT=$([ -e "$PGSHARE/$LONG" ] && echo 1 || echo 0)
# Other: the app's file comes first (the biggest); X: its Delete is off,
# A does nothing
OTHER="$STOR,$(reps R,w150 7)w300,A,w900"
run ph_app "$PGROOT" "$OTHER,X,w300,sPH-app,A,w300,A,w300,A,w600,q" $CARD
APP_KEPT=$([ -e "$PGSHARE/apps/myapp/app.bin" ] && echo 1 || echo 0)
BIOS_KEPT=$([ -e "$PGSHARE/bios/scph1001.bin" ] && echo 1 || echo 0)

python3 - "$LOG" "$OUT" "$DEL_GONE" "$DEL_KEPT" "$MU_GONE" "$MU_KEPT" \
	"$CUT_KEPT" "$BIOS_KEPT" "$APP_KEPT" <<'EOF' || fail=1
import os, re, sys
log, out = sys.argv[1], sys.argv[2]
del_gone, del_kept, mu_gone, mu_kept, cut_kept, bios_kept, app_kept = \
    sys.argv[3:10]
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
    return int(m.group(1)), int(m.group(2)), d[m.end():]

def px(img, x, y):
    w, h, d = img
    i = 3 * (y * w + x)
    return d[i], d[i + 1], d[i + 2]

def lum(c):
    return (299 * c[0] + 587 * c[1] + 114 * c[2]) // 1000

for t in ("l", "d"):
    e = err("ph_" + t)
    th = re.findall(r"storage thumb (done|none) (\d+)x(\d+) (\S+)", e)
    ck("%s: the screenshot's thumbnail came, 192x144 (%s)" % (t, th[:1]),
       ("done", "192", "144", "screenshots/Mario-261209-101112.png") in th)
    ck("%s: the photo's too (%s)" % (t, th[1:2]),
       ("done", "192", "144", "photos/Trip/beach.jpg") in th)
    ck("%s: the 1.1 GB picture is not even handed to the decoder" % t,
       "storage thumb start photos/Trip/huge.jpg state=-1" in e)
    ck("%s: a file that is no picture: no preview" % t,
       any(x[0] == "none" and x[3] == "photos/notes.jpg" for x in th))
    ck("%s: the long name gets no picture (its path is cut)" % t,
       re.search(r"storage thumb start photos/L+\S* state=-1", e) is not None)
    ck("%s: the confirmation was a dry run of the picked file" % t,
       "storage file dry ok=1 bytes=808 screenshots/Mario-261209-101112.png"
       in e)
    shots = ["main", "free", "photos", "panel", "confirm", "photo2", "huge",
             "cut", "notpic"]
    imgs = {s: ppm("PH-%s-%s" % (t, s)) for s in shots}
    ck("%s: every snapshot differs from the one before it" % t,
       all(imgs[a][2] != imgs[b][2] for a, b in zip(shots, shots[1:])
           if (a, b) != ("cut", "notpic")))
    # the print: the thumbnail's red (left) and blue (right) halves on the
    # ledge's column (x 404..640, the print above the front's top)
    p = imgs["photos"]
    reds = blues = 0
    for y in range(90, 300, 3):
        for x in range(404, 640, 3):
            r, g, b = px(p, x, y)
            reds += r > 170 and g < 80 and b < 80
            blues += b > 170 and r < 80 and g < 90
    ck("%s: the print shows the picture (%d red, %d blue samples)"
       % (t, reds, blues), reds > 40 and blues > 40)
    p2 = imgs["huge"]
    reds = sum(1 for y in range(90, 300, 3) for x in range(404, 640, 3)
               if px(p2, x, y)[0] > 170 and px(p2, x, y)[1] < 80)
    ck("%s: no picture on the print of the big one (%d red samples)"
       % (t, reds), reds == 0)

# the storage block: the light page's Free a light grey, the dark page's
# as it was (dark). Free is the bar's right end: the bar's middle row,
# the rightmost run of the bar before the shelf's top
def free_sample(img):
    w, h, d = img
    # the bar lies on the shelf between rows 110 and 230: find the row
    # with the longest run of non-top pixels, take the run's right part
    top = px(img, 6, 300)
    best = None
    for y in range(110, 240, 2):
        xs = [x for x in range(20, 620) if abs(lum(px(img, x, y)) -
                                               lum(top)) > 6]
        if xs and (best is None or len(xs) > len(best[1])):
            best = (y, xs)
    y, xs = best
    x1 = max(xs)
    return [px(img, x, y) for x in range(x1 - 60, x1 - 20, 4)]

lf = free_sample(ppm("PH-l-free"))
df = free_sample(ppm("PH-d-free"))
ll = sum(lum(c) for c in lf) // len(lf)
dl = sum(lum(c) for c in df) // len(df)
ck("light: the Free part is light (mean luminance %d > 170)" % ll, ll > 170)
ck("dark: the Free part stays dark (mean luminance %d < 90)" % dl, dl < 90)
ck("light: Free is apart from System's #ADAAC6 (not the same grey)",
   all(abs(c[0] - 0xAD) + abs(c[1] - 0xAA) + abs(c[2] - 0xC6) > 30
       for c in lf))

e = err("ph_del")
ck("delete: the screenshot is gone from the card", del_gone == "1")
ck("delete: the other photos stay (%s)" % del_kept,
   "beach.jpg" in del_kept and "huge.jpg" in del_kept)
ck("delete: freed exactly the file (%s)"
   % re.findall(r"storage freed action=5 .*", e),
   "storage freed action=5 bytes=808 files=1" in e)
ck("delete: the toast says so",
   re.search(r"x7fe: toast Deleted Mario-261209-101112\.png: .+ freed", e)
   is not None)
ck("delete: the page rescans after it",
   e.count("storage scan done") >= 2)
e = err("mu_del")
ck("music: the song is gone, the other stays", mu_gone == "1" and
   mu_kept == "1")
ck("music: freed its size (%s)" % re.findall(r"storage freed action=5 .*", e),
   "storage freed action=5 bytes=2621440000 files=1" in e)
e = err("ph_cut")
ck("a name too long for the list: its Delete is off, the file stays",
   cut_kept == "1" and "storage confirm action=5" not in e)
ck("BIOS untouched by all of it", bios_kept == "1")
e = err("ph_app")
ck("Other: an app's file has its Delete off, the file stays (%s)"
   % re.findall(r"storage file panel .*", e),
   "storage file panel ok=0 apps/myapp/app.bin" in e and
   "storage confirm action=5" not in e and app_kept == "1")
for tag in ("ph_l", "ph_d", "ph_del", "ph_cut"):
    ck("%s: the decoder never stopped by its filter or crashed" % tag,
       "x7fe: thumb:" not in err(tag).replace(
           "x7fe: thumb: no answer", ""))
sys.exit(bad)
EOF
if [ -n "${SNAP_PNG:-}" ] && png_available; then
	mkdir -p "$SNAP_PNG"
	python3 - "$OUT" "$SNAP_PNG" <<'EOF'
import os, sys
from PIL import Image
src, dst = sys.argv[1], sys.argv[2]
for f in sorted(os.listdir(src)):
    if f.endswith(".ppm") and f.startswith("PH-"):
        Image.open(os.path.join(src, f)).save(os.path.join(dst, f[:-4] + ".png"))
EOF
fi
echo "== storage photos: $([ "$fail" -eq 0 ] && echo PASS || echo FAIL) =="
exit "$fail"

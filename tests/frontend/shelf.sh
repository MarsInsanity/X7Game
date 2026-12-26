#!/bin/bash
# shelf - the Shelf views of the Games tab (shelfview.c): Home's systems
# and a Game page's games as spines on a shelf, the pick on the shelf above
# (Home: its console; a Game page: its box art, a folder's first pictures),
# in both themes, in Japanese and right to left (Arabic); the buttons (the
# row's moves, its ends, the jumps, a folder opened and left, the launch
# and the return), the moves between the pages, the pick's turn (as the
# List view's), Reduce motion Mild and Max, the launch taking the ledge and
# the spines' shelf down and the return bringing them up, and the
# Customization card. Snapshots SH-*. Sourced by pages.sh, or run alone
# (it then builds and makes its own tree).
if [ -z "${PGDIR:-}" ] || ! type run >/dev/null 2>&1; then
	PGDIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
	. "$PGDIR/common.sh"
	mkdir -p "$OUT" "$LOG" "$SHOTS_WIN"
	build_asan
	SH_ALONE=1
fi
SHNOW='2026-12-18 10:11:12'
SHBASE=$FE/shbase
SHCFG=share/system/x7-settings.cfg

sh_fresh() {
	rm -rf "$PGROOT" "$PGSHARE"
	cp -a "$SHBASE" "$PGROOT"
	if [ "${PG_SEPARATE:-1}" = 1 ]; then
		mv "$PGROOT/share" "$PGSHARE" && ln -s "$PGSHARE" "$PGROOT/share"
	fi
}
sh_cfg() { printf '%s\n' "$@" >>"$PGROOT/$SHCFG"; }
sh_run() {
	local tag=$1 toks=$2
	shift 2
	run "$tag" "$PGROOT" "$toks" X7FE_NOW="$SHNOW" "$@"
}
sh_set_std() {
	sh_fresh
	sh_cfg systems_view=shelf games_view=shelf
}
sh_set_empty() {
	sh_fresh
	rm -rf "$PGROOT/share/roms/"*
	sh_cfg systems_view=shelf games_view=shelf
}
sh_set_del() {
	sh_fresh
	rm -rf "$PGROOT/share/roms/"*
	mkdir -p "$PGROOT/share/roms/psx/Cat"
	printf 'a' >"$PGROOT/share/roms/psx/Cat/a.sfc"
	printf 'b' >"$PGROOT/share/roms/psx/Cat/b.sfc"
	sh_cfg systems_view=shelf games_view=shelf
}
sh_pair() {	# sh_pair <tag> <fresh fn> <tokens>: and again every frame whole
	local toks=$3
	"$2"
	sh_run "$1" "$toks"
	"$2"
	sh_run "$1-fd" "$(printf '%s' "$toks" | sed 's/,sSH-/,sSH-fd-/g')" \
	    X7FE_FULLDIRTY=1
}

# The tree: Home is nes, snes, gb, gba, megadrive, psx, fbneo. snes has
# a category folder "RPGs" (three games) and 18 games; nine of them have
# box art (a picture of bands and a disc, each its own colours), some what
# the scraper writes. Its list: RPGs, then 1942, Aladdin, Axelay, ...
if [ ! -d "$SHBASE" ]; then
	mktree "$SHBASE"
	chmod -R u+w "$SHBASE"
	for s in nes gb gba megadrive; do
		mkdir -p "$SHBASE/share/roms/$s"
		printf '%s' "$s" >"$SHBASE/share/roms/$s/one.rom"
		printf '%s' "$s" >"$SHBASE/share/roms/$s/two.rom"
	done
	for g in 1942 aladdin axelay bomberman castlevania contra donkey \
		 earthbound fzero gradius kirby megaman metroid pilotwings \
		 starfox tetris; do
		printf '%s' "$g" >"$SHBASE/share/roms/snes/$g.smc"
	done
	# a nested game's picture is keyed by its path (media/x7/RPGs/...)
	mkdir -p "$SHBASE/share/roms/snes/RPGs" \
		 "$SHBASE/share/roms/snes/media/x7/RPGs"
	for g in chrono secret lufia; do
		printf '%s' "$g" >"$SHBASE/share/roms/snes/RPGs/$g.smc"
	done
	python3 - "$SHBASE" <<'EOF'
import math, struct, sys
root = sys.argv[1] + "/share/roms/snes"


def rgb565(r, g, b):
    return ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)


def label(path, w, h, top, bottom, disc):
    px = []
    for y in range(h):
        k = y / (h - 1)
        r, g, b = (int(top[i] + (bottom[i] - top[i]) * k) for i in range(3))
        for x in range(w):
            d = math.hypot(x - w * 0.62, y - h * 0.45)
            if d < h * 0.28:
                px.append(rgb565(*disc))
            elif y > h * 0.8:
                px.append(rgb565(r // 2, g // 2, b // 2))
            else:
                px.append(rgb565(r, g, b))
    with open(path, "wb") as f:
        f.write(b"X7L1" + struct.pack("<HH", w, h) +
                struct.pack("<%dH" % len(px), *px))


arts = {
    "aladdin": ((40, 30, 120), (230, 120, 40), (250, 220, 90)),
    "axelay": ((10, 20, 60), (40, 140, 200), (240, 240, 250)),
    "bomberman": ((250, 250, 250), (60, 150, 230), (220, 40, 40)),
    "castlevania": ((20, 10, 20), (120, 20, 30), (240, 230, 200)),
    "contra": ((200, 60, 20), (40, 20, 10), (250, 200, 40)),
    "donkey": ((30, 90, 30), (150, 90, 30), (250, 210, 60)),
    "earthbound": ((250, 70, 150), (40, 200, 230), (255, 160, 20)),
    "kirby": ((250, 200, 220), (120, 200, 250), (240, 90, 150)),
    "starfox": ((10, 10, 40), (60, 60, 140), (230, 230, 250)),
}
for g, (top, bottom, disc) in arts.items():
    label(root + "/media/x7/" + g + ".smc.x7l", 128, 92, top, bottom, disc)
for g, (top, bottom, disc) in (
        ("chrono", ((250, 160, 30), (120, 20, 60), (250, 250, 200))),
        ("secret", ((40, 160, 80), (20, 40, 100), (250, 230, 120)))):
    label(root + "/media/x7/RPGs/" + g + ".smc.x7l", 128, 92, top, bottom,
          disc)
EOF
	cat >"$SHBASE/share/roms/snes/gamelist.xml" <<'EOF'
<?xml version="1.0"?>
<gameList>
  <game>
    <path>./mario.smc</path>
    <name>Super Mario World</name>
    <rating>0.9</rating>
    <releasedate>19901121T000000</releasedate>
    <genre>Platform, Action</genre>
    <players>1-2</players>
  </game>
  <game>
    <path>./aladdin.smc</path>
    <name>Aladdin</name>
    <rating>0.7</rating>
    <releasedate>19931121T000000</releasedate>
    <genre>Platform</genre>
    <players>1</players>
  </game>
  <game>
    <path>./earthbound.smc</path>
    <name>EarthBound</name>
    <rating>0.95</rating>
    <releasedate>19940827T000000</releasedate>
    <genre>Role-playing game</genre>
    <players>1</players>
  </game>
  <game>
    <path>./contra.smc</path>
    <name>Contra III: The Alien Wars of the Long Name</name>
    <releasedate>19920228T000000</releasedate>
  </game>
</gameList>
EOF
fi

# Home's shelf: nes first (the pick), Right to snes. The Game page of snes:
# RPGs (the folder), 1942, Aladdin, Axelay, bomberman, castlevania, ...
SHHOME='w300,sSH-@-home,R,w700,sSH-@-home-snes'
SHGAMES='A,w1200,sSH-@-folder,R,R,w700,sSH-@-aladdin,R,R,R,R,R,R,w700,sSH-@-earthbound'

echo "== SH: the Shelf views, light and dark =="
for th in L D; do
	sh_fresh
	sh_cfg systems_view=shelf games_view=shelf
	[ $th = D ] && sh_cfg theme=dark
	sh_run sh$th "${SHHOME//@/$th},${SHGAMES//@/$th},R,R,R,R,R,R,R,R,R,R,R,R,w700,sSH-$th-end,q"
done

echo "== SH: a folder opened and left; the jumps; the ends =="
sh_fresh
sh_cfg systems_view=shelf games_view=shelf
sh_run shnav "w300,R,w600,A,w1200,A,w1200,sSH-in-folder,R,w600,sSH-in-folder-r,B,w1200,sSH-left-folder,R2,w300,sSH-r2,R2,w300,R2,w300,sSH-r2x3,D,w600,sSH-down,U,U,w600,sSH-up,L,w600,sSH-l-top,q"

echo "== SH: the languages, right to left =="
for lg in ja ar; do
	sh_fresh
	sh_cfg systems_view=shelf games_view=shelf language=$lg
	toks="${SHHOME//@/$lg},${SHGAMES//@/$lg},q"
	# right to left the row runs from the right: Left is on
	[ $lg = ar ] && toks=$(printf '%s' "$toks" | sed 's/\bR\b/L/g')
	sh_run sh$lg "$toks"
done

echo "== SH: the moves, the launch and the return =="
sh_fresh
sh_cfg systems_view=shelf games_view=shelf
sh_run shmv "w300,R,w600,A,w150,sSH-mv-1,w150,sSH-mv-2,w150,sSH-mv-3,w700,R,R,w700,A,w100,sSH-ln-1,w200,sSH-ln-2,w3000,w3000,sSH-ln-back,B,w150,sSH-mvb-1,w150,sSH-mvb-2,w700,sSH-mvb-end,q"

echo "== SH: Reduce motion Max =="
sh_fresh
sh_cfg systems_view=shelf games_view=shelf reduce_motion=2
sh_run shmax "w300,R,w40,sSH-max-pick,A,w60,sSH-max-open,R,w40,sSH-max-game,q"

echo "== SH: the pick turns (spines, consoles, cartridges), Reduce motion Mild =="
sh_fresh
sh_cfg systems_view=shelf games_view=shelf
sh_run shturn "w400,sSH-turn-rest,R,w100,sSH-turn-1,w100,sSH-turn-2,w100,sSH-turn-3,w100,sSH-turn-4,w600,sSH-turn-end,q"
sh_fresh
sh_cfg systems_view=shelf games_view=shelf
sh_run shturng "w300,R,w600,A,w1200,R,w700,R,w700,sSH-gturn-rest,R,w100,sSH-gturn-1,w100,sSH-gturn-2,w100,sSH-gturn-3,w600,sSH-gturn-end,q"
sh_fresh
sh_cfg systems_view=shelf games_view=shelf reduce_motion=1
sh_run shmild "w400,R,w60,sSH-mild-pick,q"

echo "== SH: the launch takes the ledge and the spines' shelf down =="
sh_fresh
sh_cfg systems_view=shelf games_view=shelf
sh_run shslide "w300,R,w600,A,w1200,R,w700,sSH-sl-rest,A,w100,sSH-sl-1,w40,sSH-sl-2,w128,sSH-sl-3,w3984,sSH-ret-1,w100,sSH-ret-2,w100,sSH-ret-3,w100,sSH-ret-4,q"

echo "== SH: the per-frame work (counts, not the wall clock) =="
# The frontend's work counters (perf.h): what a frame does at rest on Home
# and on a Game page with many games (its model floats over the page's
# text, which stays as it is), and while the pick moves and the models
# turn. The checks pin what is redrawn and how much, never milliseconds.
sh_fresh
sh_cfg systems_view=shelf games_view=shelf
sh_run shperfhome 'w4000,q'
sh_fresh
sh_cfg systems_view=shelf games_view=shelf
sh_run shperfgame 'w300,R,w800,A,w1000,R,R,w4000,q'
sh_fresh
sh_cfg systems_view=shelf games_view=shelf
sh_run shperfmove 'w300,R,w800,A,w1400,R,w180,R,w180,R,w180,R,w180,R,w180,R,w1500,q'

# One move to a game with box art (Aladdin -> Axelay): the card is read once,
# in a frame that draws little, and the page is drawn whole once, for the
# press. A button held along the row reads no picture it only passes.
sh_fresh
sh_cfg systems_view=shelf games_view=shelf
sh_run shone 'w300,R,w800,A,w1000,R,R,w2500,R,w3000,q'
sh_fresh
sh_cfg systems_view=shelf games_view=shelf
sh_run shheld 'w300,R,w800,A,w1000,R,R,w2500,+R,w1100,-R,w2500,q'
sh_fresh
sh_cfg systems_view=shelf games_view=shelf reduce_motion=1
sh_run shheldm 'w300,R,w800,A,w1000,R,R,w2500,+R,w1100,-R,w2500,q'

echo "== SH: the full-frame reference: empty pages, deletions and the rest =="
# The same frames with every row drawn whole and cleared first must agree:
# the resting shelf (its model's rectangle), the rows gliding and lifting,
# a toast over the page, the empty Games page, and the shelf after deleting
# the last game of an open folder (options.c:520-531) and an out-of-memory
# list on the Game page (the views' early returns paint the page too).
sh_pair sheq sh_set_std "w400,sSH-eq-home0,w300,sSH-eq-home1,R,w700,A,w1200,R,w80,sSH-eq-glide1,w80,sSH-eq-glide2,w120,sSH-eq-glide3,R,w80,sSH-eq-glide4,T=Time_settings,w200,sSH-eq-toast,w300,sSH-eq-toast2,q"
# a pick's turn, frame for frame (the swap redraws the model alone)
sh_pair sheqt sh_set_std "w300,R,w600,A,w1200,R,R,w1200,R,w60,sSH-eq-turn0,w100,sSH-eq-turn1,w40,sSH-eq-turn2,w20,sSH-eq-turn3,w20,sSH-eq-turn4,w40,sSH-eq-turn5,w100,sSH-eq-turn6,w400,sSH-eq-turn7,q"
sh_pair sheq-empty sh_set_empty "w400,sSH-eq-empty0,w600,sSH-eq-empty1,w700,sSH-eq-empty2,q"
sh_pair sheq-del sh_set_del "w300,A,w1200,A,w1200,sSH-eq-del0,X,w100,D,D,D,D,D,A,w50,R,A,w800,sSH-eq-del1,X,w100,D,D,D,D,D,A,w50,R,A,w800,sSH-eq-del2,w800,sSH-eq-del3,q"
sh_set_del
sh_run sheq-oom "w300,A,w1200,sSH-eq-oom0,w400,sSH-eq-oom1,q" X7FE_LIST_OOM=psx
sh_set_del
sh_run sheq-oom-fd "$(printf '%s' "w300,A,w1200,sSH-eq-oom0,w400,sSH-eq-oom1,q" | sed 's/,sSH-/,sSH-fd-/g')" X7FE_FULLDIRTY=1 X7FE_LIST_OOM=psx

echo "== SH: Customization: the cards, the choice saved and used =="
sh_fresh
sh_run shcust "w300,L1,w600,D,D,D,D,D,A,w600,A,w600,R,R,w600,sSH-cust-sys,D,w300,R,R,w600,sSH-cust-games,R1,w800,sSH-cust-home,A,w1200,sSH-cust-games-page,q"
cp "$PGROOT/$SHCFG" "$LOG/shcust.cfg"

echo "== SH: the checks =="
python3 -B "$PGDIR/shelf_check.py" "$LOG" "$OUT" || fail=1

if png_available; then
	python3 -B - "$OUT" "$SHOTS_WIN" <<'EOF' || true
import os, sys
from PIL import Image
src, dst = sys.argv[1], sys.argv[2]
os.makedirs(dst, exist_ok=True)
for n in sorted(os.listdir(src)):
    if n.startswith("SH-") and n.endswith(".ppm"):
        Image.open(os.path.join(src, n)).save(
            os.path.join(dst, n[:-4] + ".png"))
EOF
fi

if [ "${SH_ALONE:-0}" = 1 ]; then
	if [ "$fail" = 0 ]; then
		echo "== result: PASS =="
	else
		echo "== result: FAIL =="
		exit 1
	fi
fi

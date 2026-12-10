#!/bin/bash
# views - the Games tab's views (Customization: Systems view, Games view):
# the lists in both themes and in German and Japanese, the buttons in list
# mode (moves, jumps, A, X, START, B, the launch and the return), the
# cartridge colours on the shelf, the Customization card, the setting saved
# and used at once, a reset, and the work the shelf does (built when the
# model changes, drawn when the pick changes, the slow work waiting while a
# button is held). Snapshots VW-*. Sourced by pages.sh after the other
# scenarios, or run alone (it then builds and makes its own tree).
if [ -z "${PGDIR:-}" ] || ! type run >/dev/null 2>&1; then
	PGDIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
	. "$PGDIR/common.sh"
	mkdir -p "$OUT" "$LOG" "$SHOTS_WIN"
	build_asan
	VW_ALONE=1
fi
VWNOW='2026-03-04 10:11:12'
VWBASE=$FE/vwbase
VWCFG=share/system/x7-settings.cfg
VWGAMES=share/system/frontend-games.cfg

vw_fresh() {
	rm -rf "$PGROOT" "$PGSHARE"
	cp -a "$VWBASE" "$PGROOT"
	if [ "${PG_SEPARATE:-1}" = 1 ]; then
		mv "$PGROOT/share" "$PGSHARE" && ln -s "$PGSHARE" "$PGROOT/share"
	fi
}
vw_cfg() { printf '%s\n' "$@" >>"$PGROOT/$VWCFG"; }
vw_run() {
	local tag=$1 toks=$2
	shift 2
	run "$tag" "$PGROOT" "$toks" X7FE_NOW="$VWNOW" "$@"
}

# the tree: ten systems; snes with 19 games over several letters, a few of
# them with what the scraper writes (stars, year, genre, players) and red
# label pictures for six of them
if [ ! -d "$VWBASE" ]; then
	mktree "$VWBASE"
	chmod -R u+w "$VWBASE"
	for s in nes gb gbc gba megadrive gamegear ngp; do
		mkdir -p "$VWBASE/share/roms/$s"
		printf '%s' "$s" >"$VWBASE/share/roms/$s/one.rom"
		printf '%s' "$s" >"$VWBASE/share/roms/$s/two.rom"
	done
	for g in 1942 aladdin axelay bomberman castlevania contra donkey \
		 earthbound fzero gradius kirby megaman metroid pilotwings \
		 starfox tetris; do
		printf '%s' "$g" >"$VWBASE/share/roms/snes/$g.smc"
	done
	python3 - "$VWBASE" <<'EOF'
import struct, sys
px = struct.pack("<H", 0xF800) * 64
for g in ("aladdin", "axelay", "bomberman", "castlevania", "contra",
          "donkey"):
    open(sys.argv[1] + "/share/roms/snes/media/x7/" + g + ".smc.x7l",
         "wb").write(b"X7L1" + struct.pack("<HH", 8, 8) + px)
EOF
	cat >"$VWBASE/share/roms/snes/gamelist.xml" <<'EOF'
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
    <path>./axelay.smc</path>
    <name>Axelay</name>
    <rating>0.75</rating>
    <releasedate>19920911T000000</releasedate>
    <genre>Shoot'em Up</genre>
  </game>
  <game>
    <path>./contra.smc</path>
    <name>Contra III: The Alien Wars of the Long Name</name>
    <releasedate>19920228T000000</releasedate>
  </game>
</gameList>
EOF
fi

# The Games page's list of snes, sorted: 1942, Aladdin, Axelay, bomberman,
# castlevania, Contra III..., donkey, earthbound, fzero, gradius, kirby,
# megaman, metroid, pilotwings, sonic, starfox, Super Mario World, tetris,
# zelda. Home: nes, snes, gb, gbc, gba, megadrive, gamegear, ngp, psx,
# fbneo.

echo "== VW: the list views, light and dark =="
for th in L D; do
	vw_fresh
	vw_cfg systems_view=list games_view=list
	[ $th = D ] && vw_cfg theme=dark
	vw_run vw$th "w300,sVW-$th-home,D,w300,sVW-$th-home-snes,R2,w300,sVW-$th-home-r2,L2,w300,U,w300,D,A,w100,sVW-$th-games,D,w300,sVW-$th-games-meta,D,D,w400,sVW-$th-games-3,R2,w100,sVW-$th-badge,w900,X,w200,sVW-$th-opt,B,w200,ST,w300,sVW-$th-search,B,w300,B,w300,sVW-$th-back-home,q"
done

echo "== VW: the languages =="
for lg in de ja; do
	vw_fresh
	vw_cfg systems_view=list games_view=list language=$lg
	vw_run vw$lg "w300,sVW-$lg-home,D,A,w300,D,w300,sVW-$lg-games,q"
done

echo "== VW: Home's list: the jumps, its ends, a Game page of cartridges =="
vw_fresh
vw_cfg systems_view=list
vw_run vwsys "w300,U,w300,sVW-sys-top,R2,w300,R2,w300,R2,w300,sVW-sys-end,L2,w300,sVW-sys-l2,R,w300,L,w300,sVW-sys-rl,A,w1200,sVW-sys-carts,B,w1200,sVW-sys-back,q"

echo "== VW: the Game page's list: letters, a page, launch and return =="
vw_fresh
vw_cfg games_view=list
vw_run vwgame "w300,R,w600,A,w1200,sVW-g-list,R2,w100,R2,w100,R2,w100,sVW-g-r2x3,L2,w100,sVW-g-l2,w900,R,w300,sVW-g-page,L,w300,A,w30,sVW-g-launch-early,w3000,w3000,sVW-g-returned,B,w1200,sVW-g-home,q"

echo "== VW: cartridge colours on the shelf =="
vw_fresh
vw_cfg games_view=list
printf '*\t*\tauto_colors\ton\n' >"$PGROOT/$VWGAMES"
vw_run vwcolor "w300,R,w600,A,w1200,sVW-color-plain,D,w300,sVW-color-red,q"

echo "== VW: a held button, then a rest =="
vw_fresh
vw_cfg systems_view=list games_view=list
vw_run vwheld "w300,D,A,w300,D,D,D,D,D,D,w20,sVW-held-moving,w400,sVW-held-rest,w1000,q"
vw_run vwheldsys "w300,D,D,D,D,D,w20,sVW-heldsys-moving,w400,sVW-heldsys-rest,w1000,q"

echo "== VW: Customization: the card, the rows, saved and used at once =="
vw_fresh
vw_run vwcust "w300,L1,w600,D,D,D,A,w600,sVW-cust-sys,R,w60,sVW-cust-slide,w500,sVW-cust-sys-list,D,w300,sVW-cust-games,R,w500,sVW-cust-games-list,D,w300,sVW-cust-colors,D,w300,sVW-cust-colors2,U,U,U,A,w600,sVW-cust-radio,U,A,w600,sVW-cust-back,R1,w800,sVW-cust-home,q"
cp "$PGROOT/$VWCFG" "$LOG/vwcust.cfg"
vw_fresh
vw_run vwlive "w300,L1,w600,D,D,D,A,w600,R,w500,D,R,w500,R1,w800,sVW-live-home,A,w300,sVW-live-games,q"
cp "$PGROOT/$VWCFG" "$LOG/vwlive.cfg"
vw_fresh
vw_cfg theme=dark
vw_run vwcustD "w300,L1,w600,D,D,D,A,w600,sVW-D-cust-sys,R,w500,sVW-D-cust-sys-list,D,w300,sVW-D-cust-games,D,w300,sVW-D-cust-colors,q"
vw_fresh
vw_cfg reduce_motion=2
vw_run vwcustM "w300,L1,w600,D,D,D,A,w600,R,w20,sVW-M-cust-slide,q"

echo "== VW: a reset brings the carousels back =="
vw_fresh
vw_cfg systems_view=list games_view=list
vw_run vwreset "w300,L1,w600,D,D,D,D,D,A,w500,D,D,D,D,A,w500,D,A,w800,B,w500,R1,w800,sVW-reset-home,q"
cp "$PGROOT/$VWCFG" "$LOG/vwreset.cfg"

echo "== VW: the checks =="
python3 -B "$PGDIR/views_check.py" "$LOG" "$OUT" || fail=1
if [ -n "${VW_ALONE:-}" ]; then
	echo "== views: $([ "$fail" -eq 0 ] && echo PASS || echo FAIL) =="
	exit "$fail"
fi

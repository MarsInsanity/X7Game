#!/bin/bash
# views - the Games tab's views (Customization: Systems view, Games view):
# the lists in both themes and in German and Japanese, the buttons in list
# mode (moves, jumps, A, X, START, B, the launch and the return), the
# cartridge colours on the shelf, the Customization card, the setting saved
# and used at once, a reset, and the work the shelf does (built when the
# model changes, drawn when the pick changes, the slow work waiting while a
# button is held), the lists' moves (both lists, the mixed pages, the
# launch and the return), the model's spin and swap, the ledge's height,
# Reduce motion, and what an idle list costs. Snapshots VW-*. Sourced by pages.sh after the other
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
	vw_run vw$th "w300,sVW-$th-home,D,w600,sVW-$th-home-snes,R2,w600,sVW-$th-home-r2,L2,w300,U,w300,D,A,w900,sVW-$th-games,D,w600,sVW-$th-games-meta,D,D,w700,sVW-$th-games-3,R2,w100,sVW-$th-badge,w900,X,w200,sVW-$th-opt,B,w200,ST,w300,sVW-$th-search,B,w300,B,w800,sVW-$th-back-home,q"
done

echo "== VW: the languages =="
for lg in de ja; do
	vw_fresh
	vw_cfg systems_view=list games_view=list language=$lg
	vw_run vw$lg "w300,sVW-$lg-home,D,A,w900,D,w600,sVW-$lg-games,q"
done

# The moves of the lists (light and dark): Home -> a Game page and back
# with both lists (key frames for the owner's sheet), the model's spin
# and swap on a pick (a game: the same cartridge, another label; a
# system: another console, the ledge to its height), and the launch's
# slide-out
echo "== VW: the lists' moves, the spin, the launch =="
for th in L D; do
	vw_fresh
	vw_cfg systems_view=list games_view=list
	[ $th = D ] && vw_cfg theme=dark
	vw_run vwmv$th "w300,sVW-$th-mv-0,A,w150,sVW-$th-mv-1,w150,sVW-$th-mv-2,w150,sVW-$th-mv-3,w150,sVW-$th-mv-4,w600,sVW-$th-mv-5,B,w150,sVW-$th-mvb-1,w150,sVW-$th-mvb-2,w150,sVW-$th-mvb-3,w150,sVW-$th-mvb-4,w600,sVW-$th-mvb-5,D,w100,sVW-$th-sp-1,w100,sVW-$th-sp-2,w100,sVW-$th-sp-3,w100,sVW-$th-sp-4,w400,sVW-$th-sp-5,A,w900,D,D,w100,sVW-$th-gs-1,w100,sVW-$th-gs-2,w100,sVW-$th-gs-3,w500,sVW-$th-gs-4,A,w100,sVW-$th-ln-1,w100,sVW-$th-ln-2,w100,sVW-$th-ln-3,w150,sVW-$th-ln-4,w200,sVW-$th-ln-5,w3000,w3000,sVW-$th-ln-back,q"
done

# the mixed pages: Home a carousel, the Game page a list, and the other
# way round; both ways
echo "== VW: carousel <-> list =="
vw_fresh
vw_cfg games_view=list
vw_run vwmx1 "w300,A,w200,sVW-mx1-1,w300,sVW-mx1-2,w600,sVW-mx1-3,B,w200,sVW-mx1-4,w800,q"
vw_fresh
vw_cfg systems_view=list
vw_run vwmx2 "w300,A,w200,sVW-mx2-1,w300,sVW-mx2-2,w600,sVW-mx2-3,B,w200,sVW-mx2-4,w800,q"

# Reduce motion: Mild opens at once but floats and spins; Max: at once,
# still; both on an idle list for the cost (the test build's report)
echo "== VW: Reduce motion and the idle list =="
vw_fresh
vw_cfg systems_view=list games_view=list
vw_run vwidle "w3200,q"
vw_fresh
vw_cfg systems_view=list games_view=list reduce_motion=1
vw_run vwmild "w300,A,w60,sVW-mild-open,w1000,B,w60,sVW-mild-back,w300,D,w40,sVW-mild-spin,w500,sVW-mild-float1,w700,sVW-mild-float2,w3000,q"
# Mild, the carousels: a system opened and closed (Off: the console
# turning into its cartridges, frame by frame; Mild: the end at once)
for lv in 0 1; do
	vw_fresh
	vw_cfg reduce_motion=$lv
	vw_run vwopen$lv "w300,A,w1200,B,w1200,q"
done
vw_fresh
vw_cfg systems_view=list games_view=list reduce_motion=2
vw_run vwmax "w300,A,w60,sVW-max-open,w600,B,w60,sVW-max-back,w300,D,w40,sVW-max-pick,w3000,q"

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
vw_run vwcolor "w300,R,w600,A,w1200,sVW-color-plain,D,w600,sVW-color-red,q"

echo "== VW: a held button, then a rest =="
vw_fresh
vw_cfg systems_view=list games_view=list
vw_run vwheld "w300,D,A,w900,D,D,D,D,D,D,w20,sVW-held-moving,w400,sVW-held-rest,w1000,q"
vw_run vwheldsys "w300,D,D,D,D,D,w20,sVW-heldsys-moving,w400,sVW-heldsys-rest,w1000,q"

# One move to a game with a label (Aladdin -> Axelay): the card is read in a
# frame that is not drawn whole. With the timing on (a development build's),
# every frame of the Games page is "slow" from 0 ms: the line it writes, for
# more frames than the 60 a run may log
echo "== VW: the card read of one move, the slow-frame line =="
vw_fresh
vw_cfg games_view=list
vw_run vwone "w300,R,w600,A,w1200,D,w2500,D,w3000,q"
vw_fresh
vw_cfg games_view=list
vw_run vwslow "w300,R,w600,A,w1200,D,w3000,q" X7FE_MOVELOG=0

echo "== VW: Customization: the card, the rows, saved and used at once =="
vw_fresh
vw_run vwcust "w300,L1,w600,D,D,D,D,D,A,w600,A,w600,sVW-cust-sys,R,w60,sVW-cust-slide,w500,sVW-cust-sys-list,D,w300,sVW-cust-games,R,w500,sVW-cust-games-list,B,w600,D,A,w600,sVW-cust-colors,D,w300,sVW-cust-colors2,B,w600,U,A,w600,A,w600,sVW-cust-radio,U,A,w600,sVW-cust-back,R1,w800,sVW-cust-home,q"
cp "$PGROOT/$VWCFG" "$LOG/vwcust.cfg"
vw_fresh
vw_run vwlive "w300,L1,w600,D,D,D,D,D,A,w600,A,w600,R,w500,D,R,w500,R1,w800,sVW-live-home,A,w900,sVW-live-games,q"
cp "$PGROOT/$VWCFG" "$LOG/vwlive.cfg"
vw_fresh
vw_cfg theme=dark
vw_run vwcustD "w300,L1,w600,D,D,D,D,D,A,w600,A,w600,sVW-D-cust-sys,R,w500,sVW-D-cust-sys-list,D,w300,sVW-D-cust-games,B,w600,D,A,w600,sVW-D-cust-colors,q"
vw_fresh
vw_cfg reduce_motion=2
vw_run vwcustM "w300,L1,w600,D,D,D,D,D,A,w600,A,w600,R,w20,sVW-M-cust-slide,q"

echo "== VW: a reset brings the carousels back =="
vw_fresh
vw_cfg systems_view=list games_view=list
vw_run vwreset "w300,L1,w600,D,D,D,D,D,D,D,D,A,w500,D,D,D,D,D,D,D,D,A,w500,R,A,w800,B,w500,R1,w800,sVW-reset-home,q"
cp "$PGROOT/$VWCFG" "$LOG/vwreset.cfg"

# Rows of two heights: 56 px with a second line, 40 with a name alone.
# The snes list is mixed (Aladdin, Axelay, Contra III and Super Mario
# World tall): the top, a page down, then Down one at a time to the end.
# gba gets 14 games with nothing known (all short), megadrive 14 with a
# year each (all tall): the same walk in each.
echo "== VW: rows of two heights =="
VWWALK='sVW-@-top,R,w500,sVW-@-page,L,w500'
for i in $(seq 1 18); do VWWALK="$VWWALK,D,w150"; done
VWWALK="$VWWALK,w500,sVW-@-end,q"
vw_fresh
vw_cfg games_view=list
vw_run vwmix "w300,R,w600,A,w1200,${VWWALK//@/mix}"
vw_fresh
vw_cfg systems_view=list games_view=list
for i in $(seq -w 1 12); do
	printf 'g%s' "$i" >"$PGROOT/share/roms/gba/g$i.rom"
	printf 'm%s' "$i" >"$PGROOT/share/roms/megadrive/m$i.rom"
done
{
	echo '<?xml version="1.0"?>'
	echo '<gameList>'
	for f in one two $(seq -f 'm%02g' 1 12); do
		printf '  <game><path>./%s.rom</path><name>Game %s</name><releasedate>1991%s</releasedate></game>\n' \
			"$f" "$f" '0101T000000'
	done
	echo '</gameList>'
} >"$PGROOT/share/roms/megadrive/gamelist.xml"
cp -a "$PGROOT/share/roms" "$FE/vwrows-roms"
vw_run vwshort "w300,D,D,D,D,A,w1200,${VWWALK//@/short}"
vw_fresh
vw_cfg systems_view=list games_view=list
rm -rf "$PGROOT/share/roms" && cp -a "$FE/vwrows-roms" "$PGROOT/share/roms"
vw_run vwtall "w300,D,D,D,D,D,A,w1200,${VWWALK//@/tall}"
rm -rf "$FE/vwrows-roms"

echo "== VW: the checks =="
python3 -B "$PGDIR/views_check.py" "$LOG" "$OUT" || fail=1
if [ -n "${VW_ALONE:-}" ]; then
	echo "== views: $([ "$fail" -eq 0 ] && echo PASS || echo FAIL) =="
	exit "$fail"
fi

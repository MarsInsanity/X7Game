#!/bin/bash
# hide - Customization's "Hide non-games" (on by default) and "Hide
# unscraped files" (off): a gamelist with not-a-game entries (the
# scraper's "ZZZ(notgame)" names, in two spellings), a <hidden> entry, a
# normal one and a file it has no entry for; a system of only non-games
# (gone from Home while they are hidden); a system without a gamelist
# (never "unscraped"). The counts, search, the switches saved and used at
# once (also with a Game page open), a settings reset. Sourced by pages.sh
# after the other scenarios, or run alone (it then builds and makes its
# own tree).
if [ -z "${PGDIR:-}" ] || ! type run >/dev/null 2>&1; then
	PGDIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
	. "$PGDIR/common.sh"
	mkdir -p "$OUT" "$LOG"
	build_asan
	HD_ALONE=1
fi
HDNOW='2026-03-04 10:11:12'
HDBASE=$FE/hdbase
HDCFG=share/system/x7-settings.cfg

hd_fresh() {
	rm -rf "$PGROOT" "$PGSHARE"
	cp -a "$HDBASE" "$PGROOT"
	if [ "${PG_SEPARATE:-1}" = 1 ]; then
		mv "$PGROOT/share" "$PGSHARE" && ln -s "$PGSHARE" "$PGROOT/share"
	fi
}
hd_cfg() { printf '%s\n' "$@" >>"$PGROOT/$HDCFG"; }
hd_run() {
	local tag=$1 toks=$2
	shift 2
	run "$tag" "$PGROOT" "$toks" X7FE_NOW="$HDNOW" "$@"
}

if [ ! -d "$HDBASE" ]; then
	mktree "$HDBASE"
	chmod -R u+w "$HDBASE"
	R=$HDBASE/share/roms
	mkdir -p "$R/nes" "$R/gb" "$R/gba"
	# nes, scraped: two games (one says <hidden>false</hidden>, one's
	# name starts with ZZZ but is no mark), two non-games, a hidden
	# entry, a file the scraper did not find, and an entry for a file
	# that is not there
	for f in smb zzztop bios menu demo extra; do
		printf '%s' "$f" >"$R/nes/$f.nes"
	done
	cat >"$R/nes/gamelist.xml" <<'EOF'
<?xml version="1.0"?>
<gameList>
  <game><path>./smb.nes</path><name>Super Mario Bros.</name><hidden>false</hidden></game>
  <game><path>./zzztop.nes</path><name>ZZZ Top Hits</name></game>
  <game><path>./bios.nes</path><name>ZZZ(notgame):#NONGAME</name></game>
  <game><path>./menu.nes</path><name>zzz (NotGame) Menu</name></game>
  <game><path>./demo.nes</path><name>Demo Disk</name><hidden>true</hidden></game>
  <game><path>./gone.nes</path><name>Gone</name></game>
</gameList>
EOF
	# gb: nothing but a non-game: the system is gone while it is hidden
	printf 'gb' >"$R/gb/readme.gb"
	cat >"$R/gb/gamelist.xml" <<'EOF'
<gameList><game><path>./readme.gb</path><name>ZZZ(notgame):#README</name></game></gameList>
EOF
	# gba: no gamelist: nothing in it is "unscraped"
	printf 'a' >"$R/gba/alpha.gba"
	printf 'b' >"$R/gba/beta.gba"
fi

# Settings > Customization from Home; its rows: Systems view, Games view,
# Cartridge colors, Systems (Per system), Reset cartridge colors, Hide
# non-games, Hide unscraped files
CUST='L1,w600,D,D,D,A,w600'
NONG='D,D,D,D,D'
UNSC='D,D,D,D,D,D'

echo "== HD: Hide non-games, Hide unscraped files =="
hd_fresh
hd_run hd_def "w300,${CUST},sHD-cust,q"
hd_fresh
hd_run hd_off "w300,${CUST},${NONG},A,w300,sHD-off,R1,w800,sHD-off-home,q"
cp "$PGROOT/$HDCFG" "$LOG/hd_off.cfg"
hd_fresh
hd_run hd_uns "w300,${CUST},${UNSC},A,w300,sHD-uns,q"
cp "$PGROOT/$HDCFG" "$LOG/hd_uns.cfg"
# the counts after a start with the switches as saved
hd_fresh
hd_cfg hide_nongames=0 hide_unscraped=1
hd_run hd_saved "w300,${CUST},q"
# search: the keyboard starts on "1", two rows down is "a"; B deletes
# the letter, B on the empty query closes the page
SRCH='ST,w300,D,D,A,w300,B,w300,B,w500'
# a Game page open (nes) while a switch changes: it follows at once, and
# the search of that system with it
hd_fresh
hd_run hd_live "w300,A,w1200,sHD-live-before,${SRCH},${CUST},${UNSC},A,w300,R1,w800,sHD-live-after,${SRCH},q"
# the picked game stays picked: Super Mario Bros. (2nd of 3) while the
# non-games come before it and go again (3rd of 6, then 2nd of 3)
hd_fresh
hd_run hd_keep "w300,A,w1200,R,w600,${CUST},${NONG},A,w300,A,w300,R1,w800,sHD-keep,q"
# a non-game picked (zzz (NotGame) Menu, 4th of 6) is hidden: the game
# that took its place is picked (ZZZ Top Hits)
hd_fresh
hd_cfg hide_nongames=0
hd_run hd_next "w300,A,w1200,R,w400,R,w400,R,w600,${CUST},${NONG},A,w300,R1,w800,sHD-next,q"
# the Game page of a system that loses all its games (gb, two to the
# right of nes): back to Home, on the system that took its place
hd_fresh
hd_cfg hide_nongames=0
hd_run hd_gone "w300,R,w400,R,w400,A,w1200,sHD-gone-before,${CUST},${NONG},A,w300,R1,w800,sHD-gone-after,q"
# search over every system, with and without the hiding
hd_fresh
hd_run hd_search "w300,${SRCH},${CUST},${NONG},A,w300,R1,w800,${SRCH},q"
# Reset all settings: the defaults again, used at once
hd_fresh
hd_cfg hide_nongames=0 hide_unscraped=1
hd_run hd_reset "w300,L1,w600,D,D,D,D,D,A,w500,D,D,D,D,A,w500,D,A,w800,R1,w800,sHD-reset-home,q"
cp "$PGROOT/$HDCFG" "$LOG/hd_reset.cfg"

# the built-in arcade names (arcadedb.c): a BIOS is a non-game, and a
# switch turned off and on again keeps the names. The fbneo Game page
# (four to the right of nes) is open meanwhile. Only once games.c calls
# them
HD_ARCADE=0
if grep -q 'arcadedb_apply' "$SRC/games.c"; then
	HD_ARCADE=1
	hd_fresh
	printf 'bios' >"$PGROOT/share/roms/fbneo/neogeo.zip"
	printf 'pac' >"$PGROOT/share/roms/fbneo/pacman.zip"
	hd_run hd_arc "w300,R,w400,R,w400,R,w400,R,w400,A,w1200,sHD-arc-before,${CUST},${NONG},A,w300,A,w300,R1,w800,sHD-arc-after,q"
	# a set no core here runs (pacman: MAME's, not these cores'), between
	# Metal Slug and Street Fighter II': listed, greyed, "Not supported
	# on this console"; A on it says so instead of starting it, and the
	# message ends when the selection moves on. The list, the carousel
	hd_fresh
	printf 'pac' >"$PGROOT/share/roms/fbneo/pacman.zip"
	hd_cfg games_view=list
	hd_run hd_unl "w300,R,w400,R,w400,R,w400,R,w400,A,w1200,D,w600,sHD-unsup-list,A,w300,sHD-unsup-list-a,D,w600,sHD-unsup-list-ok,q"
	hd_fresh
	printf 'pac' >"$PGROOT/share/roms/fbneo/pacman.zip"
	hd_run hd_unc "w300,R,w400,R,w400,R,w400,R,w400,A,w1200,R,w800,sHD-unsup-car,A,w300,sHD-unsup-car-a,R,w800,sHD-unsup-car-ok,q"
else
	echo "SKIP: HD: the arcade names (games.c does not use arcadedb yet)"
fi

echo "== HD: the checks =="
# A on a set no core runs: the toast once start_game() (launch.c) knows
HD_UNSUP_A=0
grep -q 'views_game_unsupported' "$SRC/launch.c" && HD_UNSUP_A=1
HD_ARCADE=$HD_ARCADE HD_UNSUP_A=$HD_UNSUP_A \
	python3 -B "$PGDIR/hide_check.py" "$LOG" "$OUT" || fail=1
if [ -n "${HD_ALONE:-}" ]; then
	echo "== hide: $([ "$fail" -eq 0 ] && echo PASS || echo FAIL) =="
	exit "$fail"
fi

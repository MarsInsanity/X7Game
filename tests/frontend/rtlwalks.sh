#!/bin/bash
# rtlwalks - the walks the right-to-left harness takes (rtl.sh, and the
# real-Arabic tour in tests/arabic), sourced. A walk is a name, its
# settings lines and its script; '@' in a snapshot token is replaced by the
# run's prefix. In the mirrored run (rtl_mirror_toks) the keys that name a
# screen side swap, as docs/RTL-PLAN.md 1.4 decides: L <-> R, L1 <-> R1,
# and L2 <-> R2 where they move sideways (a carousel: write them ~L2 and
# ~R2); plain L2/R2 (vertical jumps) and Up/Down stay. Left and Right on a
# part that stays left to right (1.3: the PIN wheel, the time picker) are
# the same press in both runs: write them ^L and ^R.
#
# A batch adds a walk (or a snapshot in one) for each page it mirrors;
# docs/RTL-PLAN.md 4.3 says how a page then becomes "expected mirrored".
#
# Needs SRC (the frontend sources: Settings' rows are read from
# setpages.c, so the walks follow its order).
#
# RTLCARD: the card every run of every walk reads (a run must pass it): the
# Storage page, Settings' Storage line and About's X7DATA rows show sizes,
# and the test tree's /share is a folder of the PC's /dev/shm, whose free
# space moves between a walk's two runs with whatever else is running.
RTLCARD=X7FE_STOR_CARD=64000000000,26200000000

# Settings' rows, in order, one a line (setpages.c's settings_build). Every
# wl_entry is a row, whatever draws its icon: the Apps row draws a flat glyph
# itself (WL_NOICON), it is not a baked ICON_*; skipping it would shift every
# walk's Down counts from Apps onwards (the walks that follow this list).
rtl_set_rows() {
	python3 -B - "$SRC/setpages.c" <<'EOF'
import re, sys
src = open(sys.argv[1], encoding='utf-8').read()
body = src[src.find('static void settings_build'):]
body = body[:body.find('\n}\n')]
for r in re.findall(r'wl_entry\(&p->wl, E_\w+, (?:ICON_\w+|WL_NOICON),\s*T\("([^"]+)"\)',
                    body):
    print(r)
EOF
}

# the walks: RTL_WALKS (names), RTL_CFG_<name>, RTL_TOKS_<name>
rtl_walks_init() {
	local name prev=0 cur i t rows
	RTL_WALKS="home tabs lists settings"
	# Home's carousel, its options, Search, a Game page and its options;
	# the carousels moved (B3, D1: Right brings the item on the right,
	# R2 jumps that way; mirrored, Left and L2 the same items)
	RTL_CFG_home=''
	RTL_TOKS_home='w300,s@home,R,w600,s@home-next,~R2,w600,s@home-jump,~L2,w600,L,w600,X,w300,s@home-opt,B,w300,ST,w400,s@search,B,w400,A,w1300,s@game,R,w600,s@game-next,X,w300,s@game-opt,B,w300,q'
	# the tabs: Apps, then Settings (R1 twice; L1 twice when mirrored)
	RTL_CFG_tabs=''
	RTL_TOKS_tabs='w300,R1,w700,s@apps,R1,w700,s@settings,q'
	# the list views: Home's list and a Game page's; Right pages on (B3:
	# mirrored, Left), a move down
	RTL_CFG_lists='systems_view=list games_view=list'
	RTL_TOKS_lists='w300,s@hlist,R,w600,s@hlist-page,L,w600,A,w1300,s@glist,D,w600,s@glist-down,q'
	# Settings (L1 from Home) and each of its pages, in its order: B
	# leaves the focus on the row, the next one is Down from there
	RTL_CFG_settings=''
	t='w300,L1,w700,s@root'
	cur=0
	while IFS= read -r name; do
		for ((i = prev; i < cur; i++)); do t+=",D"; done
		name=${name%% *}
		t+=",A,w800,s@set-${name,,},B,w500"
		prev=$cur
		cur=$((cur + 1))
	done < <(rtl_set_rows)
	RTL_TOKS_settings="$t,q"
	# the widgets' Left and Right (wlist.c, D1): the mirrored run presses
	# the other side, which must give the same values at the mirrored
	# places - the brightness bar up twice and Auto-dim's choice on
	# Display, the UI sounds slider and Move's choice on Sound, a switch
	# on Customization > Hide Games
	RTL_CFG_widgets=''
	t='w300,L1,w700'
	prev=0
	for name in Display Sound Customization; do
		cur=$(rtl_set_rows | grep -n -x "$name" | cut -d: -f1)
		cur=$((${cur:-1} - 1))
		for ((i = prev; i < cur; i++)); do t+=",D"; done
		prev=$cur
		case $name in
		Display)
			t+=',A,w800,D,w200,R,w300,R,w300,s@bright,D,w200,R,w300,s@autodim,B,w500' ;;
		Sound)
			t+=',A,w800,R,w300,s@volume,D,w200,R,w300,s@move,B,w500' ;;
		Customization)
			t+=',A,w800,D,D,A,w800,s@hide,R,w300,s@hide-on,B,w500,B,w500' ;;
		esac
	done
	RTL_TOKS_widgets="$t,q"
	RTL_WALKS="$RTL_WALKS widgets"
	rtl_walks_b4
	rtl_walks_b6
	rtl_walks_b7
	rtl_walks_b5
	rtl_walks_b2
	rtl_walks_sec2
	rtl_walks_ports
	rtl_walks_about
}

# ---- B4: the usage pages (docs/RTL-PLAN.md 2.1, 2.5) ---------------------
# Battery: the graph (D5), the apps and a row's details, the options;
# Storage: the main page and a picked category's drawer, Saves and Saves >
# Child mode (a game's child files and a file's panel), Games (the shelf
# column, D2: a game's panel and a confirmation), the clean-up panel,
# Photos (the photo column) and BIOS (an info page); Memory: the main page,
# System picked, Processes. Left and Right walk the categories and the
# tabs (D1: swapped when mirrored). rtl_prep_b4 gives each page something
# to show: x7-hwmon's battery files, a card with every category, a /proc.
rtl_walks_b4() {
	local name prev=0 cur i t
	RTL_CFG_b4=''
	# (the card is rtl.sh's, frozen for every walk)
	t='w300,L1,w700'
	for name in Battery Storage Memory; do
		cur=$(rtl_set_rows | grep -n -x "$name" | head -1 | cut -d: -f1)
		[ -n "$cur" ] || continue
		cur=$((cur - 1))
		for ((i = prev; i < cur; i++)); do t+=",D"; done
		prev=$cur
		# (each page: its slide, 250 ms, then its fill or its bar's
		# growth, 760 ms at most)
		case $name in
		Battery)
			t+=',A,w1200,s@bat-graph,R,w300,s@bat-apps,D,w200'
			t+=',s@bat-apps-row,A,w200,s@bat-details,B,w200,U,w200'
			t+=',R,w300,s@bat-options,B,w700' ;;
		Storage)
			t+=',A,w1200,s@st-main,R,w400,s@st-main-saves,A,w800'
			t+=',s@st-saves,D,D,D,D,w300,s@st-saves-child,A,w900'
			t+=',s@st-child,A,w900,s@st-child-files,X,w400'
			t+=',s@st-child-panel,B,w300,B,w600,B,w600,B,w800'
			t+=',L,w400,A,w900,s@st-games,D,w300,s@st-games-2,X,w300'
			t+=',s@st-gpanel,A,w500,s@st-gconfirm,B,B,w300,B,w800'
			t+=',X,w500,s@st-clean,B,w300,R,R,R,R,w400,A,w900'
			t+=',s@st-photos,B,w800,R,R,w400,A,w800,s@st-bios,B,w800'
			t+=',B,w600' ;;
		Memory)
			t+=',A,w1200,s@mem,R,w400,s@mem-sys,A,w900,s@mem-procs'
			t+=',D,w300,s@mem-procs-down,B,w800,B,w600' ;;
		esac
	done
	RTL_TOKS_b4="$t,q"
	RTL_WALKS="$RTL_WALKS b4"
}

rtl_prep_b4() {	# rtl_prep_b4 <tree>
	local r=$1 S=$1/share
	# x7-hwmon's files (tests/frontend/battery.sh's, shorter): 24 h of ON
	# time, a boot running down, a gap, a second boot charging, full,
	# then down to 63 %; the apps' estimate
	printf '%s\n' percent=63 charging=0 charger=0 minutes_left=260 \
		minutes_to_full=-1 cycles=12.3 full_at=1796741400 warn_seq=0 \
		>"$r/run/x7-battery.state"
	python3 -I - "$r/run/x7-battery.log" <<'EOF'
import sys
end = 200000
s0 = [(int(round(97 - i * 0.42)), 'b', 'o') for i in range(110)]
s1, pct = [], 41.0
for i in range(30):
    pct = min(100, pct + 2.0)
    s1.append((int(pct), 'c', 'o'))
s1 += [(100, 'f', 'o')] * 12
while len(s1) < 178:
    pct = max(63, pct - 0.33)
    s1.append((int(round(pct)), 'b', 'o'))
with open(sys.argv[1], 'w') as f:
    f.write('v=1\ninterval=300\nspan=86400\nend=%d\n' % end)
    for on, wall, ss in ((110600, 0, s0), (end - 177 * 300, 1796700000, s1)):
        f.write('seg=%d %d %s\n' % (on, wall,
                                    ' '.join('%d%s%s' % s for s in ss)))
EOF
	printf '%s\n' v=1 span=86400 total_m=54000 \
		'emu retroarch 7200 18000 333 3600' 'menu menu 5400 21000 389 0' \
		'standby standby 14400 4000 74 900' 'app app 600 3000 56 20000' \
		>"$r/run/x7-battery.apps"
	# a card with every category (sparse files, a real card's sizes)
	mkdir -p "$S/music/Album" "$S/photos" "$S/bios" "$S/saves/snes" \
		 "$S/saves-child/snes" "$S/system/retroarch/cache"
	truncate -s 3M "$S/roms/snes/mario.smc"
	truncate -s 2M "$S/roms/snes/zelda.smc"
	truncate -s 684M "$S/roms/psx/Chrono Cross/game.bin"
	truncate -s 8K "$S/saves/snes/mario.srm" "$S/saves/snes/zelda.srm"
	truncate -s 2M "$S/saves/snes/mario.state1"
	truncate -s 8K "$S/saves-child/snes/mario.srm"
	truncate -s 2M "$S/saves-child/snes/mario.state1"
	truncate -s 3200M "$S/music/Album/02 Long song.flac"
	truncate -s 1300M "$S/photos/beach.jpg"
	truncate -s 1900M "$S/bios/scph1001.bin"
	truncate -s 3M "$S/system/retroarch/cache/core.tmp"
	touch -d '2026-01-02 10:00' "$S/saves/snes/mario.state1" \
	      "$S/saves-child/snes/mario.state1"
	touch -d '2026-01-01 10:00' "$S/saves/snes/mario.srm" \
	      "$S/saves/snes/zelda.srm" "$S/saves-child/snes/mario.srm"
	touch -d '2026-02-01 10:00' "$S/photos/beach.jpg"
	# Memory's /proc (memory.sh's: an idle console of 117 MB)
	rm -rf "$r/proc"
	mkdir -p "$r/proc"
	printf '5025.37 1000.00\n' >"$r/proc/uptime"
	python3 -B "$RTL_HERE/memfix.py" "$r"
}

# ---- B6: the Settings pages and pickers (docs/RTL-PLAN.md 2.5) ----------
# Customization's pages (the previews are viewcards.c's, B3) and the
# cartridge colours' reset; Security: the PIN's length cards and its wheel
# (^L: the wheel stays left to right), the games' review, X's dialog, a
# system's games and a switch; System: Languages, the date picker
# (mirrored) and the time picker (^R: it stays left to right), Developer
# options, Reset all settings; About: the two licence texts
rtl_walks_b6() {
	local name prev=0 cur i t
	RTL_CFG_b6='dev_options=1'
	t='w300,L1,w700'
	for name in Customization Security System About; do
		cur=$(rtl_set_rows | grep -n "^$name" | head -1 | cut -d: -f1)
		cur=$((${cur:-1} - 1))
		for ((i = prev; i < cur; i++)); do t+=",D"; done
		prev=$cur
		case $name in
		Customization)
			t+=',A,w800,A,w800,s@cust-view,B,w500,D,A,w800,s@cust-carts'
			t+=',D,D,A,w800,s@cust-reset,R,w300,s@cust-reset-sel,B,w500'
			t+=',B,w500,D,D,A,w900,s@cust-colors,D,w900,s@cust-hand'
			t+=',R,w900,s@cust-hand-r,B,w500,B,w500' ;;
		Security)
			# (Set PIN is the first row, then Lock at start-up:
			# the review list is six rows down)
			t+=',A,w800,A,w800,s@pin-len,R,w300,s@pin-len5,A,w300'
			t+=',s@pin-wheel,U,A,U,U,w300,s@pin-wheel2,^L,w300'
			t+=',s@pin-wheel3,B,w800,D,D,D,D,D,D,A,w800,s@sec-review'
			t+=',X,w600,s@sec-remove,D,w300,s@sec-remove-sel,B,w600'
			t+=',A,w900,s@sec-games,A,w300,s@sec-games-off,B,w600'
			t+=',B,w500,B,w500' ;;
		System)
			t+=',A,w800,A,w800,s@langs,B,w600,D,A,w800,A,w800'
			t+=',s@date,R,w200,U,w300,s@date-month,B,w600,D,A,w800'
			t+=',s@time,^R,w200,U,w300,s@time-min,B,w600,B,w600'
			t+=',D,D,D,D,D,D,D,A,w800,s@devopts,B,w600,D,A,w800,s@reset,R,w300'
			t+=',s@reset-sel,B,w600,B,w500' ;;
		About)
			# the licence texts are the last rows: Down past the end
			# stays on the last one
			t+=",A,w800$(printf ',D%.0s' $(seq 30)),w400,A,w800,s@attr"
			t+=',B,w600,U,A,w800,s@lic,R2,w700,s@lic-down,B,w600,B,w500' ;;
		esac
	done
	RTL_TOKS_b6="$t,q"
	RTL_WALKS="$RTL_WALKS b6"
}

# ---- B7: the in-game menu (docs/RTL-PLAN.md 2.6) -------------------------
# A walk may also have rtl_prep_<name> <tree> (run on each fresh tree) and
# RTL_ENV_<name> (one VAR=value for the run); rtl.sh and the Arabic tour
# use both. The FN menu over a fake game (scenarios2.sh's F): its first
# page, Save (a slot with a date), Cheats (none: where the files go) and
# Controls. x7ui's dialogs have their own walk in tests/x7ui.
RTL_HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
rtl_walks_b7() {
	RTL_CFG_fn=''
	RTL_ENV_fn="X7FE_FAKE_GAME=exec python3 -I $RTL_HERE/igaux/fakeemu.py $PGROOT"
	RTL_TOKS_fn='w500,A,w1500,A,w4500,FN,!state,w100,s@top,D,A,w100,s@save'
	RTL_TOKS_fn+=',B,D,D,D,A,w100,s@cheats,B,D,A,w100,s@controls,B,B,w300'
	RTL_WALKS="$RTL_WALKS fn"
}

# the FN menu's world: the fake game's files, its command pipe, and a game
# picture that is its own mirror image (the picture behind the menu is not
# flipped, 1.3: a symmetric one lets the pixels be compared all the same)
rtl_prep_fn() {	# rtl_prep_fn <tree>
	local r=$1
	mkdir -p "$r/dev" "$r/run" "$r/share/saves/snes" \
		 "$r/sys/bus/platform/devices/1883a000.framebuffer"
	python3 -I - "$r/dev/fb0" <<'EOF'
import struct, sys
out = bytearray()
for page in range(2):
    for y in range(480):
        t = y / 480
        if y >= 390:
            rgb = (70, 150, 60)			# the ground
        else:
            rgb = (int(90 + 130 * t), int(170 - 60 * t),
                   int(240 - 150 * t))		# the sky
        row = []
        for x in range(640):
            c = rgb
            if 260 <= x < 380 and 300 <= y < 390:
                c = (200, 110, 50)		# a box in the middle
            if (x - 319.5) ** 2 + (y - 120) ** 2 < 45 ** 2:
                c = (255, 220, 60)		# the sun, centred
            row.append(struct.pack('<H', ((c[0] >> 3) << 11) |
                                   ((c[1] >> 2) << 5) | (c[2] >> 3)))
        out += b''.join(row)
open(sys.argv[1], 'wb').write(out)
EOF
	echo off >"$r/sys/bus/platform/devices/1883a000.framebuffer/scale"
	printf 'emu=retroarch\nstate=/share/saves/snes/Mario %%d.state\ncheats=/share/cheats/x.cht\n' \
		>"$r/run/x7-emu.info"
	: >"$r/run/x7-emu.cheats"
	printf 'state' >"$r/share/saves/snes/Mario 1.state"
	touch -d '2026-03-04 09:30:00' "$r/share/saves/snes/Mario 1.state"
	rm -f "$r/run/x7-emu.cmd"
	mkfifo -m 600 "$r/run/x7-emu.cmd"
}

# ---- B5: the games-side pages and Apps (docs/RTL-PLAN.md 2.4) -----------
# b5game: a Game page's options - Game info, the cartridge colour page
# (Delete's row less one: the colour row) and Right on it, the delete
# question, Rename; b5search: Search all games with "o" typed (^R: the
# keyboard stays left to right, D4) and its results; b5apps: a grid of
# five apps (rtl_prep_b5apps), Right and Down on it, the sort, an app's
# options and RetroArch's reset question; b5about: About's Device name
# page and the Easter egg: the R36S, Charge Hop's title and its game-over
# panel (the game itself stays left to right, as a game does)
# ---- About handheld's top: the banner and the Device facts cards --------
# (aboutcards.c) the page open on the cards, Right along them to the last,
# Left back, the CPU's details, the Display's, and Down into the list (the
# banner scrolls up); the clock limit nzclk= on the kernel's command line
rtl_walks_about() {
	local i cur t
	cur=$(rtl_set_rows | grep -n '^About' | head -1 | cut -d: -f1)
	t='w300,L1,w700'
	for ((i = 1; i < ${cur:-10}; i++)); do t+=',D'; done
	t+=',A,w900,s@top,R,w600,s@r1,R,R,R,w900,s@battery,L,L,L,L,w700,A,w800'
	t+=',s@cpu,B,w700,R,R,R,A,w800,s@display,B,w700,D,w700,s@down,q'
	RTL_CFG_about=''
	RTL_TOKS_about=$t
	RTL_WALKS="$RTL_WALKS about"
}
rtl_prep_about() {	# rtl_prep_about <tree>
	printf 'root=/dev/mmcblk0p2 rootwait nzclk=900 loglevel=3\n' \
		>"$1/proc/cmdline"
}

rtl_walks_b5() {
	local i cur t d10=''

	for ((i = 0; i < 10; i++)); do d10+=',D'; done
	RTL_CFG_b5game=''
	RTL_TOKS_b5game="w300,A,w1300,X,w300,s@options,A,w600,s@info,B,w300${d10},U,A"
	RTL_TOKS_b5game+=",w900,s@colour,R,w600,s@colour-next,B,w600,X,w300"
	RTL_TOKS_b5game+="${d10},A,w300,s@delete,B,w300,B,w300,X,w300,D,D,A"
	RTL_TOKS_b5game+=',w600,s@rename,SE,w600,q'
	RTL_CFG_b5search=''
	RTL_TOKS_b5search='w300,ST,w400,D,^R,^R,^R,^R,^R,^R,^R,^R,A,w300'
	RTL_TOKS_b5search+=',s@query,ST,w300,s@results,D,w300,s@results2,q'
	RTL_CFG_b5apps=''
	RTL_TOKS_b5apps='w300,R1,w700,s@grid,X,w300,s@opt,D,D,A,w300,s@confirm'
	RTL_TOKS_b5apps+=',B,B,w300,R,w400,s@grid-right,D,w500,s@grid-down'
	RTL_TOKS_b5apps+=',Y,w400,s@grid-sort,q'
	RTL_CFG_b5about=''
	cur=$(rtl_set_rows | grep -n '^About' | head -1 | cut -d: -f1)
	t='w300,L1,w700'
	for ((i = 1; i < ${cur:-10}; i++)); do t+=',D'; done
	t+=',A,w800,D,A,w800,s@devname,SE,w600,D,D,w300,A,A,A,A,A,w900,s@egg'
	t+=',A,A,A,A,A,A,A,A,A,A,w1800,s@egg-title,A,w300,A,w200,w4000'
	t+=',s@egg-over,q'
	RTL_TOKS_b5about=$t
	RTL_WALKS="$RTL_WALKS b5game b5search b5apps b5about"
}

# ---- Security's PIN and start-up lock (docs/SECURITY.md 4.2) ------------
# The page without a PIN (Set PIN, the start-up switch off; on it would
# make a PIN: its length cards, then back out), child mode
# turned on: a PIN made on the wheel, then the question before it goes on
# (Cancel); the page with the PIN (Change, Remove, the switch off: made for
# child mode); Remove PIN's question
rtl_walks_sec2() {
	local cur i t pin='U,A,U,A,U,A,U,A,w300'

	RTL_CFG_sec2=''
	cur=$(rtl_set_rows | grep -n '^Security' | head -1 | cut -d: -f1)
	t='w300,L1,w700'
	for ((i = 1; i < ${cur:-8}; i++)); do t+=',D'; done
	t+=",A,w800,s@page,D,A,w800,s@boot-pin,B,w800"
	t+=",D,A,w800,A,w300,$pin,$pin,w900,s@ask-child"
	t+=',L,w300,A,w900,s@page-pin,U,U,U,U,D,w300,A,w900,s@ask-remove'
	t+=',B,w600,q'
	RTL_TOKS_sec2=$t
	# the security file where the test can write it (the test build's
	# X7FE_SEC_DIR; /boot cannot be written here)
	RTL_ENV_sec2="X7FE_SEC_DIR=$PGROOT/boot/x7game"
	RTL_WALKS="$RTL_WALKS sec2"
}

rtl_prep_sec2() {	# rtl_prep_sec2 <tree>
	mkdir -p "$1/boot/x7game"
	rm -f "$1/boot/x7game/security" "$1/boot/x7game/playtime"
}

# ---- Ports (docs/PORTS-PLAN.md) ------------------------------------------
# Home on the Ports system (the last one: Right three times, mirrored
# Left), its list (a row that starts, a greyed one with its reason, one
# that needs its game files), that port picked, its "Needs game files"
# page (the files, the address, the QR: a picture, the same mirrored)
rtl_walks_ports() {
	RTL_CFG_ports='games_view=list'
	RTL_TOKS_ports='w300,R,w500,R,w500,R,w700,s@home,A,w1200,s@list'
	RTL_TOKS_ports+=',D,w300,D,w900,s@diablo,A,w600,s@needs,B,w600,q'
	# the box art and the QR decoded before the frame goes on
	RTL_ENV_ports='X7FE_THUMB_WAIT=1'
	RTL_WALKS="$RTL_WALKS ports"
}

rtl_prep_ports() {	# rtl_prep_ports <tree>
	. "$RTL_HERE/portsfix.sh"
	ports_fixture "$1" small >/dev/null 2>&1 ||
		echo "rtl_prep_ports: no fake ports tree (x7-portcfg.c?)" >&2
}

# ---- B2: the status bar with its clock (ui.c) ---------------------------
# the time and the percent: right to left two boxes, the percent next to
# the battery, in Arabic as in English (the Arabic tour checks the order)
rtl_walks_b2() {
	RTL_CFG_b2status='clock_show=1'
	# (Settings > Sound for the breadcrumb: a page with no 3D)
	RTL_TOKS_b2status='w300,s@clock,L1,w700,D,D,D,D,A,w800,s@clock-crumb,q'
	RTL_WALKS="$RTL_WALKS b2status"
}

# the Game page's first game (sonic) scraped in full, for Game info: two
# paragraphs, the rating's stars and every row
rtl_prep_b5game() {	# rtl_prep_b5game <tree>
	cat >"$1/share/roms/snes/gamelist.xml" <<'EOF'
<?xml version="1.0"?>
<gameList>
  <game><path>./mario.smc</path><name>Super Mario World</name><rating>0.9</rating><releasedate>19901121T000000</releasedate><genre>Platform</genre></game>
  <game><path>./sonic.smc</path><name>sonic</name><desc>A blue hedgehog runs through loops and springs at full speed, collecting rings on the way.
Seven zones, each with two acts and a boss at its end.</desc><rating>0.7</rating><releasedate>19910623T000000</releasedate><genre>Platform</genre><players>1</players><developer>Sonic Team</developer><publisher>Sega</publisher></game>
</gameList>
EOF
}

# the Apps tab's world: five apps, two of them with their own icons
rtl_prep_b5apps() {	# rtl_prep_b5apps <tree>
	local d=$1/usr/share/x7game/apps
	mkdir -p "$d"
	printf 'Name=RetroArch\nIcon=retroarch\nExec=--app retroarch\nOrder=1\n' \
		>"$d/retroarch.app"
	printf 'Name=PCSX4All\nIcon=pcsx4all\nExec=--app pcsx4all\nOrder=2\n' \
		>"$d/pcsx4all.app"
	printf 'Name=Notes\nExec=/usr/bin/true\nOrder=3\n' >"$d/notes.app"
	printf 'Name=Clock\nExec=/usr/bin/true\nOrder=4\n' >"$d/clock.app"
	printf 'Name=Music\nExec=/usr/bin/true\nOrder=5\n' >"$d/music.app"
}

# the script as the mirrored run presses it
rtl_mirror_toks() {
	local IFS=, t out=()
	for t in $1; do
		case $t in
		L) t=R ;;
		R) t=L ;;
		L1) t=R1 ;;
		R1) t=L1 ;;
		'~L2') t=R2 ;;
		'~R2') t=L2 ;;
		'^L') t=L ;;
		'^R') t=R ;;
		esac
		out+=("$t")
	done
	printf '%s' "${out[*]}"
}

# the script as the left-to-right run presses it (the ~ and ^ marks
# dropped)
rtl_plain_toks() {
	local t=${1//\~/}
	printf '%s' "${t//^/}"
}

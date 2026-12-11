#!/bin/bash
# rtlwalks - the walks the right-to-left harness takes (rtl.sh, and the
# real-Arabic tour in tests/arabic), sourced. A walk is a name, its
# settings lines and its script; '@' in a snapshot token is replaced by the
# run's prefix. In the mirrored run (rtl_mirror_toks) the keys that name a
# screen side swap, as docs/RTL-PLAN.md 1.4 decides: L <-> R, L1 <-> R1,
# and L2 <-> R2 where they move sideways (a carousel: write them ~L2 and
# ~R2); plain L2/R2 (vertical jumps) and Up/Down stay.
#
# A batch adds a walk (or a snapshot in one) for each page it mirrors;
# docs/RTL-PLAN.md 4.3 says how a page then becomes "expected mirrored".
#
# Needs SRC (the frontend sources: Settings' rows are read from
# setpages.c, so the walks follow its order).

# Settings' rows, in order, one a line (setpages.c's settings_build)
rtl_set_rows() {
	python3 -B - "$SRC/setpages.c" <<'EOF'
import re, sys
src = open(sys.argv[1], encoding='utf-8').read()
body = src[src.find('static void settings_build'):]
body = body[:body.find('\n}\n')]
for r in re.findall(r'wl_entry\(&p->wl, E_\w+, ICON_\w+, T\("([^"]+)"\)',
                    body):
    print(r)
EOF
}

# the walks: RTL_WALKS (names), RTL_CFG_<name>, RTL_TOKS_<name>
rtl_walks_init() {
	local name prev=0 cur i t rows
	RTL_WALKS="home tabs lists settings"
	# Home's carousel, its options, Search, a Game page and its options
	RTL_CFG_home=''
	RTL_TOKS_home='w300,s@home,X,w300,s@home-opt,B,w300,ST,w400,s@search,B,w400,A,w1300,s@game,X,w300,s@game-opt,B,w300,q'
	# the tabs: Apps, then Settings (R1 twice; L1 twice when mirrored)
	RTL_CFG_tabs=''
	RTL_TOKS_tabs='w300,R1,w700,s@apps,R1,w700,s@settings,q'
	# the list views: Home's list and a Game page's
	RTL_CFG_lists='systems_view=list games_view=list'
	RTL_TOKS_lists='w300,s@hlist,A,w1300,s@glist,q'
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
		esac
		out+=("$t")
	done
	printf '%s' "${out[*]}"
}

# the script as the left-to-right run presses it (the ~ marks dropped)
rtl_plain_toks() {
	printf '%s' "${1//\~/}"
}

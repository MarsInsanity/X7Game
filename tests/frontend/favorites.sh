#!/bin/bash
# favorites - favourite games in the menu (issue #12):
#   FA1  gamelist.xml: <favorite> read and written as EmulationStation
#        keeps it; every other byte survives; damaged, empty and too-big
#        files are left alone;
#   FA2  favourites first in a system's list and in an open folder; the
#        letter jump gives them a group of their own (a star in the badge);
#   FA3  the Favorites entry on Home: first, only when it has a game, its
#        games from every system sorted by name, not counted twice by
#        Search, and X on it does nothing silly;
#   FA4  starting a game from Favorites: the same x7-launch command line
#        as from its own system, and back in Favorites on that game;
#   FA5  Rename and Delete from Favorites;
#   FA6  a hidden game is never in Favorites, and child mode has favourites
#        of its own (the Security page's), the gamelist's are back after it;
#   FA7  the count cache (x7-games.cache) holds the favourites, a good
#        cache starts without reading any gamelist, a damaged one is
#        counted again, and a switch writes the file anew;
#   FA11 what a review found: odd lists, files that are gone, two systems
#        with a game of one name, the pages before and after a launch;
#   FA12 the mark counts in any entry of the game; a full card, no memory.
# Sourced by pages.sh, or run alone (it then builds and makes its own tree).
if [ -z "${PGDIR:-}" ] || ! type run >/dev/null 2>&1; then
	PGDIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
	. "$PGDIR/common.sh"
	mkdir -p "$OUT" "$LOG"
	build_asan
	FAV_ALONE=1
fi
echo "== FAV: favourite games =="
FAVBASE=$FE/favbase
if [ ! -d "$FAVBASE" ]; then
	mktree "$FAVBASE"
	chmod -R u+w "$FAVBASE"
	rm -rf "$FAVBASE/share/roms/fbneo"
fi
fav_fresh() {
	rm -rf "$PGROOT" "$PGSHARE"
	cp -a "$FAVBASE" "$PGROOT"
	mv "$PGROOT/share" "$PGSHARE" && ln -s "$PGSHARE" "$PGROOT/share"
	FAVR=$PGSHARE/roms
	FAVS=$PGSHARE/system
	FAVG=$FAVR/snes/gamelist.xml
}
fav_run() {	# fav_run <tag> <tokens> [ENV=VALUE...]
	local tag=$1 toks=$2
	shift 2
	run "$tag" "$PGROOT" "$toks" "$@"
}
fav_view() {	# fav_view <tag> <n>: the n-th "x7fe: view" line, without prefix
	grep '^x7fe: view ' "$LOG/$1.err" | sed -n "${2}p" |
		sed 's/^x7fe: view //; s/ n=[0-9]*:/:/'
}
fav_has() { grep -qF -- "$2" "$LOG/$1.err"; }
fav_hasnt() { ! fav_has "$@"; }
fav_toast() { sed -n 's/^x7fe: toast //p' "$LOG/$1.err" | tail -1; }
fav_rows() { grep '^x7fe: options:' "$LOG/$1.err" | tail -1; }
# the tokens to reach a game's options row: X, then Downs from the first row
# (snes in the short system list has no Emulator row: [Game info] [Add to
# favorites / Remove from favorites] [Rename] [Search this system] [Change
# cartridge color] [Delete])
FAV_DEL='X,w200,D,D,D,D,D,A,w300,R,A,w700'
FAV_REN='X,w200,D,D,A,w400,A,w200,ST,w500'

fav_fresh
cat >"$FAVG" <<'EOF'
<?xml version="1.0"?>
<gameList>
	<game>
		<path>./mario.smc</path>
		<name>Mario</name>
		<favorite> YES </favorite>
	</game>
	<game>
		<path>./sonic.smc</path>
		<name>Sonic</name>
		<favorite>1</favorite>
	</game>
	<game>
		<path>./zelda.smc</path>
		<name>Zelda</name>
		<favorite>false</favorite>
	</game>
</gameList>
EOF
fav_run fa1a "w300,A,w900,q"
ck "FA1: true in any case, yes and 1 with spaces are favourites" \
	sh -c "test \"\$(grep '^x7fe: view ' '$LOG/fa1a.err' | head -1)\" = 'x7fe: view open favorites \"\" sel=0 n=2: [Mario] [Sonic]'"
cat >"$FAVG" <<'EOF'
<gameList>
	<game><path>./mario.smc</path><name>Mario</name><favorite>TrUe</favorite></game>
	<game><path>./sonic.smc</path><name>Sonic</name><favorite>yes</favorite></game>
	<game><path>./zelda.smc</path><name>Zelda</name><favorite> 1 </favorite></game>
</gameList>
EOF
fav_run fa1b "w300,A,w900,q"
ck "FA1: all three on values are favourites" \
	sh -c "grep '^x7fe: view open favorites' '$LOG/fa1b.err' | grep -q 'n=3: \[Mario\] \[Sonic\] \[Zelda\]'"
cat >"$FAVG" <<'EOF'
<gameList>
	<game><path>./mario.smc</path><name>Mario</name><favorite>truely</favorite></game>
	<game><path>./sonic.smc</path><name>Sonic</name><favorite>yes</favorite></game>
	<game><path>./zelda.smc</path><name>Zelda</name><favorite>0</favorite></game>
</gameList>
EOF
fav_run fa1c "w300,A,w900,q"
ck "FA1: anything else is off (and a favourite at all only makes the entry)" \
	sh -c "grep '^x7fe: view open favorites' '$LOG/fa1c.err' | grep -q 'n=1: \[Sonic\]'"
fav_fresh
cat >"$FAVG" <<'EOF'
<?xml version="1.0"?>
<gameList>
	<game>
		<path>./mario.smc</path>
		<name>Mario</name>
		<favorite>false</favorite>
	</game>
	<game>
		<path>./sonic.smc</path>
		<name>Sonic</name>
	</game>
</gameList>
EOF
cp "$FAVG" "$FE/fa.orig"
fav_run fa1d "w300,A,w900,X,w200,D,A,w400,q"
cat >"$FE/fa.want" <<'EOF'
<?xml version="1.0"?>
<gameList>
	<game>
		<path>./mario.smc</path>
		<name>Mario</name>
		<favorite>true</favorite>
	</game>
	<game>
		<path>./sonic.smc</path>
		<name>Sonic</name>
	</game>
</gameList>
EOF
ck "FA1: on with a <favorite> false: only its text changes, the file is otherwise byte for byte the same" \
	cmp -s "$FAVG" "$FE/fa.want"
ck "FA1: the toast says Added to favorites" \
	test "$(fav_toast fa1d)" = "Added to favorites"
fav_fresh
cat >"$FAVG" <<'EOF'
<?xml version="1.0"?>
<gameList>
	<game>
		<path>./mario.smc</path>
		<name>Mario</name>
	</game>
	<game>
		<path>./sonic.smc</path>
		<name>Sonic</name>
	</game>
</gameList>
EOF
fav_run fa1e "w300,A,w900,X,w200,D,A,w400,q"
cat >"$FE/fa.want" <<'EOF'
<?xml version="1.0"?>
<gameList>
	<game>
		<path>./mario.smc</path>
		<name>Mario</name>
		<favorite>true</favorite>
	</game>
	<game>
		<path>./sonic.smc</path>
		<name>Sonic</name>
	</game>
</gameList>
EOF
ck "FA1: on with no <favorite>: one line as the last child, with its neighbours' indent" \
	cmp -s "$FAVG" "$FE/fa.want"
fav_fresh
cat >"$FAVG" <<'EOF'
<?xml version="1.0"?>
<gameList>
	<game>
		<path>./sonic.smc</path>
		<name>Sonic</name>
	</game>
</gameList>
EOF
fav_run fa1f "w300,A,w900,X,w200,D,A,w400,q"
cat >"$FE/fa.want" <<'EOF'
<?xml version="1.0"?>
<gameList>
	<game>
		<path>./sonic.smc</path>
		<name>Sonic</name>
	</game>
	<game>
		<path>./mario.smc</path>
		<name>mario</name>
		<favorite>true</favorite>
	</game>
</gameList>
EOF
ck "FA1: on with no <game> element: a new one before </gameList>" \
	cmp -s "$FAVG" "$FE/fa.want"
fav_fresh
fav_run fa1g "w300,A,w900,X,w200,D,A,w400,q"
cat >"$FE/fa.want" <<'EOF'
<?xml version="1.0"?>
<gameList>
	<game>
		<path>./mario.smc</path>
		<name>mario</name>
		<favorite>true</favorite>
	</game>
</gameList>
EOF
ck "FA1: on with no gamelist.xml: a new file with the XML header and <gameList>" \
	cmp -s "$FAVG" "$FE/fa.want"
# off: every <favorite> of the game goes, its line with it
fav_fresh
cat >"$FAVG" <<'EOF'
<?xml version="1.0"?>
<gameList>
	<game>
		<path>./mario.smc</path>
		<name>Mario</name>
		<favorite>true</favorite>
	</game>
	<game>
		<path>./sonic.smc</path>
		<name>Sonic</name>
	</game>
</gameList>
EOF
fav_run fa1h "w300,A,w900,X,w200,D,A,w400,q"
cat >"$FE/fa.want" <<'EOF'
<?xml version="1.0"?>
<gameList>
	<game>
		<path>./mario.smc</path>
		<name>Mario</name>
	</game>
	<game>
		<path>./sonic.smc</path>
		<name>Sonic</name>
	</game>
</gameList>
EOF
ck "FA1: off takes the <favorite> and its line, the rest byte for byte" \
	cmp -s "$FAVG" "$FE/fa.want"
ck "FA1: the toast says Removed from favorites" \
	test "$(fav_toast fa1h)" = "Removed from favorites"
# two elements for one game: a mark in one of them is enough; off clears
# both of them
fav_fresh
cat >"$FAVG" <<'EOF'
<?xml version="1.0"?>
<gameList>
	<game>
		<path>./mario.smc</path>
		<name>Mario</name>
		<favorite>false</favorite>
	</game>
	<game>
		<path>./mario.smc</path>
		<name>Mario copy</name>
		<favorite>true</favorite>
	</game>
	<game>
		<path>./sonic.smc</path>
		<name>Sonic</name>
		<favorite>true</favorite>
	</game>
</gameList>
EOF
fav_run fa1i "w300,A,w900,q"
ck "FA1: two elements for one game: the mark of either counts" \
	sh -c "grep '^x7fe: view open favorites' '$LOG/fa1i.err' | grep -q 'n=2: \[Mario\] \[Sonic\]'"
fav_fresh
cat >"$FAVG" <<'EOF'
<?xml version="1.0"?>
<gameList>
	<game>
		<path>./mario.smc</path>
		<name>Mario</name>
		<favorite>true</favorite>
	</game>
	<game>
		<path>./mario.smc</path>
		<name>Mario copy</name>
		<favorite>true</favorite>
	</game>
	<game>
		<path>./sonic.smc</path>
		<name>Sonic</name>
	</game>
</gameList>
EOF
fav_run fa1j "w300,A,w900,X,w200,D,A,w400,q"
cat >"$FE/fa.want" <<'EOF'
<?xml version="1.0"?>
<gameList>
	<game>
		<path>./mario.smc</path>
		<name>Mario</name>
	</game>
	<game>
		<path>./mario.smc</path>
		<name>Mario copy</name>
	</game>
	<game>
		<path>./sonic.smc</path>
		<name>Sonic</name>
	</game>
</gameList>
EOF
ck "FA1: off clears both elements of the game (and only its)" \
	cmp -s "$FAVG" "$FE/fa.want"
# CRLF and no last line end: added then removed gives the very same bytes
fav_fresh
printf '<?xml version="1.0"?>\r\n<gameList>\r\n\t<game>\r\n\t\t<path>./mario.smc</path>\r\n\t\t<name>Mario</name>\r\n\t</game>\r\n\t<game>\r\n\t\t<path>./sonic.smc</path>\r\n\t\t<name>Sonic</name>\r\n\t</game>\r\n</gameList>' >"$FAVG"
cp "$FAVG" "$FE/fa.crlf"
fav_run fa1k "w300,A,w900,X,w200,D,A,w400,q"
python3 -B - "$FAVG" <<'PY' || fail=1
import sys
b = open(sys.argv[1], 'rb').read()
want = (b'<?xml version="1.0"?>\r\n<gameList>\r\n\t<game>\r\n'
        b'\t\t<path>./mario.smc</path>\r\n\t\t<name>Mario</name>\r\n'
        b'\t\t<favorite>true</favorite>\r\n\t</game>\r\n\t<game>\r\n'
        b'\t\t<path>./sonic.smc</path>\r\n\t\t<name>Sonic</name>\r\n'
        b'\t</game>\r\n</gameList>')
if b == want:
    print('ok: FA1: CRLF file: one CRLF line added, the last line still has no end')
else:
    print('FAIL: FA1: CRLF file changed wrong: %r' % b)
    sys.exit(1)
PY
fav_run fa1l "w300,A,w900,X,w200,D,A,w400,q"
ck "FA1: off on that CRLF file gives the very same bytes again" \
	cmp -s "$FAVG" "$FE/fa.crlf"
# CDATA and entities in names stay; a new element escapes &
fav_fresh
cat >"$FAVG" <<'EOF'
<?xml version="1.0"?>
<gameList>
	<game>
		<path>./mario.smc</path>
		<name><![CDATA[Mario & Luigi]]></name>
	</game>
	<game>
		<path>./sonic.smc</path>
		<name>Sonic &amp; Knuckles</name>
	</game>
</gameList>
EOF
fav_run fa1m "w300,A,w900,X,w200,D,A,w400,q"
ck "FA1: CDATA and &amp; in names: the shown name is decoded, the new line added" \
	sh -c "grep -q '<name><!\[CDATA\[Mario & Luigi\]\]></name>' '$FAVG' && grep -A4 'mario.smc' '$FAVG' | grep -q '<favorite>true</favorite>'"
fav_fresh
printf x >"$FAVR/snes/A&B.smc"
rm -f "$FAVR/snes/mario.smc" "$FAVR/snes/sonic.smc" "$FAVR/snes/zelda.smc"
cat >"$FAVG" <<'EOF'
<?xml version="1.0"?>
<gameList>
</gameList>
EOF
fav_run fa1n "w300,A,w900,X,w200,D,A,w400,q"
ck "FA1: a new element with & in the name escapes it" \
	sh -c "grep -q '<name>A&amp;B</name>' '$FAVG' && ! grep -q 'A&B' '$FAVG'"
# a text that looks like the list's end is not the end: the new element goes
# behind it (Rename writes its new element at the same place)
fav_fresh
cat >"$FAVG" <<'EOF'
<?xml version="1.0"?>
<gameList>
	<!-- </gameList> -->
	<game>
		<path>./sonic.smc</path>
		<name>Sonic</name>
		<desc><![CDATA[The end: </game></gameList>]]></desc>
	</game>
</gameList>
EOF
{ sed '$d' "$FAVG"; printf '\t<game>\n\t\t<path>./mario.smc</path>\n\t\t<name>mario</name>\n\t\t<favorite>true</favorite>\n\t</game>\n</gameList>\n'; } >"$FE/fa.want"
fav_run fa1t "w300,A,w900,X,w200,D,A,w400,q"
ck "FA1: </gameList> in a CDATA text or a comment is not the list's end" \
	cmp -s "$FAVG" "$FE/fa.want"
printf '<gameList>\n<game><path>./sonic.smc</path><name>S</name><desc><![CDATA[</gameList>]]></desc></game>\n' >"$FAVG"
cp "$FAVG" "$FE/fa.bad"
fav_run fa1u "w300,A,w900,X,w200,D,A,w400,q"
ck "FA1: ...and a list with no other end is damaged: left alone" \
	sh -c "cmp -s '$FAVG' '$FE/fa.bad' && grep -qF 'x7fe: toast gamelist.xml is damaged: favorites not saved' '$LOG/fa1u.err'"
# a game in a sub-folder: the new element names its path there
fav_fresh
mkdir -p "$FAVR/snes/Cat"
printf a >"$FAVR/snes/Cat/alpha.smc"
printf b >"$FAVR/snes/Cat/beta.smc"
cat >"$FAVG" <<'EOF'
<?xml version="1.0"?>
<gameList>
</gameList>
EOF
fav_run fa1o "w300,A,w900,A,w900,X,w200,D,A,w400,q"
ck "FA1: a game in a category folder: path ./Cat/alpha.smc" \
	sh -c "grep -q '<path>./Cat/alpha.smc</path>' '$FAVG' && grep -q '<name>alpha</name>' '$FAVG'"
# a folder that is one game (a multi-disc folder): its startable file's path
fav_fresh
cat >"$FAVR/psx/gamelist.xml" <<'EOF'
<?xml version="1.0"?>
<gameList>
</gameList>
EOF
fav_run fa1p "w300,R,w500,A,w900,X,w200,D,D,A,w400,q"
ck "FA1: a folder of one game (psx Chrono Cross): path of the file the scan starts" \
	sh -c "grep -q '<path>./Chrono Cross/game.cue</path>' '$FAVR/psx/gamelist.xml' && grep -q '<favorite>true</favorite>' '$FAVR/psx/gamelist.xml'"
# an empty file is no list yet, a damaged file and a too-big file are left alone
fav_fresh
: >"$FAVG"
fav_run fa1q "w300,A,w900,X,w200,D,A,w400,q"
ck "FA1: a 0-byte gamelist.xml: a new one is written" \
	sh -c "grep -q '<favorite>true</favorite>' '$FAVG' && test \"\$(head -1 '$FAVG')\" = '<?xml version=\"1.0\"?>'"
printf '<gameList><game><path>./mario.smc</path><name>Mario</name>' >"$FAVG"
cp "$FAVG" "$FE/fa.bad"
fav_run fa1r "w300,A,w900,X,w200,D,A,w400,q"
ck "FA1: a damaged gamelist.xml (no </gameList>): an error, left alone" \
	sh -c "cmp -s '$FAVG' '$FE/fa.bad' && grep -qF 'x7fe: toast gamelist.xml is damaged: favorites not saved' '$LOG/fa1r.err'"
python3 - "$FAVG" <<'PY'
import sys
open(sys.argv[1], "w").write(
    "<gameList>\n" + "<game></game>\n" * 65537 + "</gameList>\n")
PY
cp "$FAVG" "$FE/fa.big"
fav_run fa1s "w300,A,w900,X,w200,D,A,w400,q"
ck "FA1: a gamelist.xml too big to edit: an error, left alone" \
	sh -c "cmp -s '$FAVG' '$FE/fa.big' && grep -qF 'x7fe: toast gamelist.xml is too big to edit' '$LOG/fa1s.err'"

# ------------------------------------------------------------- FA2: order
echo "== FA2: favourites first, the letter jump's own group =="
fav_fresh
mkdir -p "$FAVR/snes/Cat"
printf a >"$FAVR/snes/Cat/alpha.smc"
printf b >"$FAVR/snes/Cat/beta.smc"
printf b >"$FAVR/snes/bomberman.smc"
cat >"$FAVG" <<'EOF'
<?xml version="1.0"?>
<gameList>
	<game>
		<path>./zelda.smc</path>
		<name>Zelda</name>
		<favorite>true</favorite>
	</game>
	<game>
		<path>./mario.smc</path>
		<name>Mario</name>
		<favorite>true</favorite>
	</game>
	<game>
		<path>./Cat/alpha.smc</path>
		<name>alpha</name>
		<favorite>true</favorite>
	</game>
</gameList>
EOF
fav_run fa2a "w300,R,w500,A,w900,q"
ck "FA2: in a system's list: favourites first (by name), then folders, then the rest" \
	sh -c "test \"\$(grep '^x7fe: view ' '$LOG/fa2a.err' | head -1)\" = 'x7fe: view open snes \"\" sel=0 n=5: [Mario] [Zelda] [Cat/] [bomberman] [sonic]'"
fav_run fa2b "w300,R,w500,A,w900,R,w300,R,w300,A,w900,q"
ck "FA2: inside an open folder too: its favourite first" \
	sh -c "grep '^x7fe: view folder snes \"Cat\"' '$LOG/fa2b.err' | grep -q 'sel=0 n=2: \[alpha\] \[beta\]'"
fav_fresh
printf b >"$FAVR/snes/bomberman.smc"
cat >"$FAVG" <<'EOF'
<?xml version="1.0"?>
<gameList>
	<game>
		<path>./mario.smc</path>
		<name>Mario</name>
		<favorite>true</favorite>
	</game>
	<game>
		<path>./zelda.smc</path>
		<name>Zelda</name>
		<favorite>true</favorite>
	</game>
</gameList>
EOF
printf 'games_view=list\n' >>"$FAVS/x7-settings.cfg"
fav_run fa2c "w300,R,w500,A,w900,R2,w300,R2,w300,L2,w300,L2,w300,q"
ck "FA2: R2 jumps over the favourites group as one group to the next letter (bomberman, sonic)" \
	sh -c "grep 'listview pick game=' '$LOG/fa2c.err' | sed -n '1p' | grep -q 'game=2' && grep 'listview pick game=' '$LOG/fa2c.err' | sed -n '2p' | grep -q 'game=3'"
ck "FA2: L2 goes back by groups: to bomberman, then to the first favourite" \
	sh -c "grep 'listview pick game=' '$LOG/fa2c.err' | sed -n '3p' | grep -q 'game=2' && grep 'listview pick game=' '$LOG/fa2c.err' | sed -n '4p' | grep -q 'game=0'"

# ---------------------------------------------------- FA3: Favorites on Home
echo "== FA3: the Favorites entry on Home =="
fav_fresh
fav_run fa3a "w300,A,w900,q"
ck "FA3: no favourite: no Favorites entry (Home opens snes)" \
	sh -c "test \"\$(grep '^x7fe: view ' '$LOG/fa3a.err' | head -1)\" = 'x7fe: view open snes \"\" sel=0 n=3: [mario] [sonic] [zelda]'"
fav_fresh
cat >"$FAVG" <<'EOF'
<?xml version="1.0"?>
<gameList>
	<game>
		<path>./zelda.smc</path>
		<name>Zelda</name>
		<favorite>true</favorite>
	</game>
</gameList>
EOF
fav_run fa3b "w300,A,w900,B,w900,R,w300,A,w900,q"
ck "FA3: one favourite: Favorites is the first entry and holds it" \
	sh -c "test \"\$(grep '^x7fe: view ' '$LOG/fa3b.err' | sed -n '1p')\" = 'x7fe: view open favorites \"\" sel=0 n=1: [Zelda]'"
ck "FA3: and the systems are after it on Home (favourites first in them too)" \
	sh -c "test \"\$(grep '^x7fe: view ' '$LOG/fa3b.err' | sed -n '2p')\" = 'x7fe: view open snes \"\" sel=0 n=3: [Zelda] [mario] [sonic]'"
fav_fresh
cat >"$FAVG" <<'EOF'
<?xml version="1.0"?>
<gameList>
	<game>
		<path>./mario.smc</path>
		<name>Mario</name>
		<favorite>true</favorite>
	</game>
	<game>
		<path>./zelda.smc</path>
		<name>Zelda</name>
		<favorite>true</favorite>
	</game>
</gameList>
EOF
cat >"$FAVR/psx/gamelist.xml" <<'EOF'
<?xml version="1.0"?>
<gameList>
	<game>
		<path>./Chrono Cross/game.cue</path>
		<name>Chrono Cross</name>
		<favorite>true</favorite>
	</game>
</gameList>
EOF
fav_run fa3c "w300,A,w900,q"
ck "FA3: all systems' favourites together, sorted by name" \
	sh -c "test \"\$(grep '^x7fe: view ' '$LOG/fa3c.err' | head -1)\" = 'x7fe: view open favorites \"\" sel=0 n=3: [Chrono Cross] [Mario] [Zelda]'"
fav_run fa3d "w300,X,w300,A,w900,q"
ck "FA3: X on Home on Favorites opens nothing (no crash, no nonsense)" \
	sh -c "! grep -q '^x7fe: options:' '$LOG/fa3d.err' && grep -q '^x7fe: view open favorites' '$LOG/fa3d.err'"
# Search all games does not count the favourites twice
fav_fresh
printf 'games_view=list\n' >>"$FAVS/x7-settings.cfg"
fav_run fa3e "w300,ST,w300,D,D,A,w300,sFAV-s1,B,w300,B,w500,q"
cat >"$FAVG" <<'EOF'
<?xml version="1.0"?>
<gameList>
	<game>
		<path>./mario.smc</path>
		<name>Mario</name>
		<favorite>true</favorite>
	</game>
	<game>
		<path>./zelda.smc</path>
		<name>Zelda</name>
		<favorite>true</favorite>
	</game>
</gameList>
EOF
fav_run fa3f "w300,ST,w300,D,D,A,w300,sFAV-s2,B,w300,B,w500,q"
ck "FA3: Search all games finds the same matches with favourites (not twice)" \
	sh -c "test \"\$(grep '^x7fe: search ' '$LOG/fa3e.err' | head -1)\" = \"\$(grep '^x7fe: search ' '$LOG/fa3f.err' | head -1)\""

# ------------------------------------------------------ FA4: starting a game
echo "== FA4: starting a game from Favorites =="
fav_fresh
cat >"$FAVG" <<'EOF'
<?xml version="1.0"?>
<gameList>
	<game>
		<path>./mario.smc</path>
		<name>Mario</name>
		<favorite>true</favorite>
	</game>
</gameList>
EOF
cat >"$FAVR/psx/gamelist.xml" <<'EOF'
<?xml version="1.0"?>
<gameList>
	<game>
		<path>./Chrono Cross/game.cue</path>
		<name>Chrono Cross</name>
		<favorite>true</favorite>
	</game>
</gameList>
EOF
# psx keeps its emulators in the short systems.txt; the folder's own key is
# its name ("Chrono Cross")
printf '# frontend choices\npsx\tChrono Cross\temulator\tpcsx_rearmed\n' \
	>"$FAVS/frontend-games.cfg"
FAKEG='printf "%s|%s\n" "$1" "$2" >"$X7FE_ROOT/run/args"'
fav_run fa4a "w300,A,w900,A,w4000,w3000,q" X7FE_FAKE_GAME="$FAKEG"
cp "$PGROOT/run/args" "$FE/fa.args1"
FAVL1=$(sed -n 's/^x7fe: t=[0-9]* ms: //p' "$LOG/fa4a.err" | grep '^launching ')
ck "FA4: from Favorites: the folder game's own emulator choice and its real file run" \
	sh -c "grep -q '^pcsx_rearmed|.*/psx/Chrono Cross/game.cue$' '$FE/fa.args1'"
ck "FA4: afterwards back in Favorites on the same game" \
	fav_has fa4a "x7fe: back in favorites sel=0 n=2"
ck "FA4: the last played is remembered as its own system's game" \
	sh -c "grep -q '^system=psx$' '$FAVS/frontend.state' && grep -q '^game=game.cue$' '$FAVS/frontend.state'"
rm -f "$FAVS/frontend.state"
fav_run fa4b "w300,R,w500,R,w500,A,w900,A,w4000,w3000,q" X7FE_FAKE_GAME="$FAKEG"
cp "$PGROOT/run/args" "$FE/fa.args2"
FAVL2=$(sed -n 's/^x7fe: t=[0-9]* ms: //p' "$LOG/fa4b.err" | grep '^launching ')
ck "FA4: from its own system: the very same x7-launch command line and emulator" \
	test "$FAVL1" = "$FAVL2" -a "$(cat "$FE/fa.args1")" = "$(cat "$FE/fa.args2")"
rm -f "$FAVS/frontend.state"
fav_run fa4c "w300,A,w900,A,w4000,w3000,X,w200,q" X7FE_FAKE_GAME="exit 0"
ck "FA4: back in Favorites, the panel offers Remove from favorites" \
	sh -c "grep -q '^x7fe: back in favorites' '$LOG/fa4c.err' && grep '^x7fe: options:' '$LOG/fa4c.err' | tail -1 | grep -q '\[Remove from favorites\]'"

# ------------------------------------------------- FA5: Rename and Delete
echo "== FA5: Rename and Delete from Favorites =="
fav_fresh
cat >"$FAVG" <<'EOF'
<?xml version="1.0"?>
<gameList>
	<game>
		<path>./mario.smc</path>
		<name>Mario</name>
		<favorite>true</favorite>
	</game>
</gameList>
EOF
fav_run fa5a "w300,A,w900,${FAV_REN},X,w200,q"
ck "FA5: Rename from Favorites writes the gamelist and keeps the game selected" \
	sh -c "grep -q '<name>Mario1</name>' '$FAVG' && grep -q '^x7fe: dialog title=\[Mario1\]' '$LOG/fa5a.err' && grep '^x7fe: options:' '$LOG/fa5a.err' | tail -1 | grep -q '\[Remove from favorites\]'"
fav_fresh
cat >"$FAVG" <<'EOF'
<?xml version="1.0"?>
<gameList>
	<game>
		<path>./mario.smc</path>
		<name>Mario</name>
		<favorite>true</favorite>
	</game>
	<game>
		<path>./zelda.smc</path>
		<name>Zelda</name>
		<favorite>true</favorite>
	</game>
</gameList>
EOF
fav_run fa5b "w300,A,w900,${FAV_DEL},X,w200,q"
ck "FA5: Delete from Favorites removes the game, its gamelist element and leaves the next favourite selected" \
	sh -c "test ! -e '$FAVR/snes/mario.smc' && ! grep -q 'mario.smc' '$FAVG' && grep -q '^x7fe: dialog title=\[Zelda\]' '$LOG/fa5b.err' && grep -q '^x7fe: toast Deleted Mario' '$LOG/fa5b.err'"
fav_run fa5c "w300,A,w900,${FAV_DEL},A,w900,q"
ck "FA5: deleting the last favourite drops Favorites from Home (the next system opens)" \
	sh -c "test ! -e '$FAVR/snes/zelda.smc' && test \"\$(grep '^x7fe: view ' '$LOG/fa5c.err' | sed -n 2p)\" = 'x7fe: view open snes \"\" sel=0 n=1: [sonic]'"
fav_run fa5d "w300,A,w900,q"
ck "FA5: with no favourite left Home opens the first system" \
	sh -c "grep '^x7fe: view open snes' '$LOG/fa5d.err' | grep -q 'n=1: \[sonic\]'"
# a multi-disc folder deleted from Favorites
fav_fresh
cat >"$FAVR/psx/gamelist.xml" <<'EOF'
<?xml version="1.0"?>
<gameList>
	<game>
		<path>./Chrono Cross/game.cue</path>
		<name>Chrono Cross</name>
		<favorite>true</favorite>
	</game>
</gameList>
EOF
# psx rows: [Emulator] [Game info] [Remove from favorites] [Rename] [Search] [Delete]
fav_run fa5e "w300,A,w900,X,w200,D,D,D,D,D,A,w300,R,A,w900,q"
ck "FA5: Delete from Favorites takes a multi-disc folder whole and its gamelist element" \
	sh -c "test ! -e '$FAVR/psx/Chrono Cross' && ! grep -q 'Chrono Cross' '$FAVR/psx/gamelist.xml' && grep -q '^x7fe: toast Deleted Chrono Cross' '$LOG/fa5e.err'"

# ------------------------------------------- FA6: child mode, hidden games
echo "== FA6: child mode and hidden games =="
fav_fresh
cat >"$FAVG" <<'EOF'
<?xml version="1.0"?>
<gameList>
	<game>
		<path>./mario.smc</path>
		<name>Mario</name>
		<favorite>true</favorite>
	</game>
	<game>
		<path>./sonic.smc</path>
		<name>Sonic</name>
		<favorite>true</favorite>
	</game>
	<game>
		<path>./zelda.smc</path>
		<name>Zelda</name>
		<hidden>true</hidden>
		<favorite>true</favorite>
	</game>
</gameList>
EOF
fav_run fa6a "w300,A,w900,q"
ck "FA6: a hidden game is not in Favorites (and no entry when it is the only one)" \
	sh -c "test \"\$(grep '^x7fe: view ' '$LOG/fa6a.err' | head -1)\" = 'x7fe: view open favorites \"\" sel=0 n=2: [Mario] [Sonic]'"
cat >"$FAVG" <<'EOF'
<?xml version="1.0"?>
<gameList>
	<game>
		<path>./zelda.smc</path>
		<name>Zelda</name>
		<hidden>true</hidden>
		<favorite>true</favorite>
	</game>
</gameList>
EOF
fav_run fa6b "w300,A,w900,q"
ck "FA6: a hidden game alone does not make Favorites appear" \
	sh -c "grep '^x7fe: view open snes' '$LOG/fa6b.err' | grep -q 'n=2: \[mario\] \[sonic\]'"
printf 'hide_nongames=0\n' >>"$FAVS/x7-settings.cfg"
fav_run fa6c "w300,A,w900,q"
ck "FA6: with Hide non-games off it is shown and favourite again" \
	sh -c "test \"\$(grep '^x7fe: view ' '$LOG/fa6c.err' | head -1)\" = 'x7fe: view open favorites \"\" sel=0 n=1: [Zelda]'"
# a hidden system: its only game is hidden and a favourite: no Favorites
fav_fresh
rm -f "$FAVR/snes/sonic.smc" "$FAVR/snes/zelda.smc"
cat >"$FAVG" <<'EOF'
<?xml version="1.0"?>
<gameList>
	<game>
		<path>./mario.smc</path>
		<name>Mario</name>
		<hidden>true</hidden>
		<favorite>true</favorite>
	</game>
</gameList>
EOF
fav_run fa6d "w300,q"
ck "FA6: a hidden system does not show its favourite (no Favorites; the next shown system opens)" \
	sh -c "grep '^x7fe: systems:' '$LOG/fa6d.err' | grep -q ' snes=0 '"
# child mode: the favourites are the child's own (fav_game= in the security
# file, what the parent marked on the Security page), never the gamelist's
fav_fresh
printf 'other' >"$FAVR/psx/Other.cue"
cat >"$FAVG" <<'EOF'
<?xml version="1.0"?>
<gameList>
	<game>
		<path>./mario.smc</path>
		<name>Mario</name>
	</game>
	<game>
		<path>./sonic.smc</path>
		<name>Sonic</name>
		<favorite>true</favorite>
	</game>
	<game>
		<path>./zelda.smc</path>
		<name>Zelda</name>
		<favorite>true</favorite>
	</game>
</gameList>
EOF
cp "$FAVG" "$FE/fa.orig"
FAV_SALT=00112233445566778899aabbccddeeff
FAV_HASH=$(python3 -I -c 'import hashlib, sys
print(hashlib.pbkdf2_hmac("sha256", b"0000", bytes.fromhex(sys.argv[1]), 1).hex())' "$FAV_SALT")
FAV_PIN='U,A,U,A,U,A,U,A,w300'	# 0000 on the wheel
fav_sec() {	# fav_sec <line...>: the security file, the PIN 0000 and these
	mkdir -p "$FE/favsec"
	printf '%s\n' version=1 pin_len=4 pin_iters=1 "pin_salt=$FAV_SALT" \
		"pin_hash=$FAV_HASH" boot_lock=0 "$@" >"$FE/favsec/security"
	chmod 600 "$FE/favsec/security"
}
fav_srun() { fav_run "$@" X7FE_SEC_DIR="$FE/favsec"; }
# fav_is <tag> <n> <text>: the n-th view line, whole
fav_is() { [ "$(grep '^x7fe: view ' "$LOG/$1.err" | sed -n "${2}p")" = "x7fe: view $3" ]; }
fav_sec child=1 mode=block
fav_srun fa6e "w300,A,w900,X,w200,q"
ck "FA6: child mode has none of the parent's favourites: no Favorites on Home, none of them goes first" \
	fav_is fa6e 1 'open snes "" sel=0 n=3: [Mario] [Sonic] [Zelda]'
ck "FA6: child mode's options panel has no favourite switch (nor Rename/Delete)" \
	sh -c "grep '^x7fe: options:' '$LOG/fa6e.err' | grep -q '\[Game info\]' && ! grep '^x7fe: options:' '$LOG/fa6e.err' | grep -qE 'favorites|\[Rename\]|\[Delete\]'"
FAV_OWN=(block_game=snes/zelda.smc block_sys=psx fav_game=snes/zelda.smc
	 'fav_game=psx/Chrono Cross' fav_game=fbneo/gone.zip)
FAV_ALL3='w300,A,w900,B,w900,R,w300,A,w900,B,w900,R,w300,A,w900'
fav_sec child=1 mode=block "${FAV_OWN[@]}"
fav_srun fa6f "$FAV_ALL3,q"
ck "FA6: the child's own favourites are in Favorites, blocked or not, in a blocked system too" \
	fav_is fa6f 1 'open favorites "" sel=0 n=2: [Chrono Cross] [Zelda]'
ck "FA6: in a list the child's goes first, the parent's does not" \
	fav_is fa6f 2 'open snes "" sel=0 n=3: [Zelda] [Mario] [Sonic]'
ck "FA6: a blocked system has nothing but the child's favourite in it" \
	fav_is fa6f 3 'open psx "" sel=0 n=1: [Chrono Cross]'
ck "FA6: a mark whose game is gone brings no system" \
	sh -c "grep '^x7fe: systems: ' '$LOG/fa6f.err' | grep -q '^x7fe: systems: 3 of '"
# Allow selected with nothing allowed: the marks alone
fav_sec child=1 mode=allow "${FAV_OWN[@]}"
fav_srun fa6g "$FAV_ALL3,q"
ck "FA6: Allow selected: the marked games alone are there" \
	sh -c "grep '^x7fe: view ' '$LOG/fa6g.err' | cut -d' ' -f3- | tr '\n' '|' | grep -qxF 'open favorites \"\" sel=0 n=2: [Chrono Cross] [Zelda]|open snes \"\" sel=0 n=1: [Zelda]|open psx \"\" sel=0 n=1: [Chrono Cross]|'"
# SELECT and the PIN leave child mode: everything is the parent's again
fav_sec child=1 mode=block "${FAV_OWN[@]}"
fav_srun fa6h "w300,A,w900,B,w900,SE,w300,$FAV_PIN,w900,A,w900,B,w900,R,w300,A,w900,q"
ck "FA6: after child mode the parent's favourites are in Favorites again" \
	fav_is fa6h 2 'open favorites "" sel=0 n=2: [Sonic] [Zelda]'
ck "FA6: and first in their list, with every game" \
	fav_is fa6h 3 'open snes "" sel=0 n=3: [Sonic] [Zelda] [Mario]'
ck "FA6: the gamelist is as it was, the child's favourites are kept" \
	sh -c "cmp -s '$FAVG' '$FE/fa.orig' && test \$(grep -c '^fav_game=' '$FE/favsec/security') = 3"
# child mode turned on in Settings: the child's at once
fav_row() {	# fav_row <tag> <n> <title>: the Downs to this row of the n-th page
	grep '^x7fe: page ' "$LOG/$1.err" | sed -n "${2}p" | grep -o '\[[^]]*\]' |
		grep -n -x -F "[$3]" | cut -d: -f1 | head -1 |
		awk '{ for (i = 1; i < $1; i++) printf "D,w150," }'
}
fav_sec child=0 mode=block "${FAV_OWN[@]}"
FAV_SET='w300,A,w900,B,w900,R1,w600,R1,w800'
fav_srun fa6i "$FAV_SET,q"
FAV_SET="$FAV_SET,$(fav_row fa6i 1 Security)A,w800"
fav_srun fa6j "$FAV_SET,q"
fav_srun fa6k "$FAV_SET,$(fav_row fa6j 2 'Child mode')A,w800,A,w1200,A,w900,q"
ck "FA6: with child mode off the marks do nothing: the parent's favourites" \
	fav_is fa6k 1 'open favorites "" sel=0 n=2: [Sonic] [Zelda]'
ck "FA6: child mode turned on: Favorites is the child's" \
	sh -c "grep -qx child=1 '$FE/favsec/security' && grep '^x7fe: view ' '$LOG/fa6k.err' | tail -1 | grep -qxF 'x7fe: view open favorites \"\" sel=0 n=2: [Chrono Cross] [Zelda]'"
# the cache holds the parent's, before child mode, in it and after it
FCACHE=$FAVS/x7-games.cache
fav_sec child=0 mode=block "${FAV_OWN[@]}"
fav_srun fa6l "w1,w800,q" X7FE_COUNTS=1
cp "$FCACHE" "$FE/fa.cache"
ck "FA6: the cache has the parent's favourites" \
	sh -c "test \"\$(sed -n 's/^fav \([^\t]*\)\t.*/\1/p' '$FCACHE' | tr '\n' ' ')\" = 'sonic.smc zelda.smc '"
fav_sec child=1 mode=block "${FAV_OWN[@]}"
fav_srun fa6m "w1,w800,A,w900,q" X7FE_COUNTS=1
ck "FA6: child mode neither takes them from there nor writes its own" \
	sh -c "cmp -s '$FCACHE' '$FE/fa.cache' && grep '^x7fe: view ' '$LOG/fa6m.err' | grep -q 'open favorites \"\" sel=0 n=2: \[Chrono Cross\] \[Zelda\]'"
fav_srun fa6n "w1,w800,SE,w300,$FAV_PIN,w900,w3000,q" X7FE_COUNTS=1
ck "FA6: and after child mode it has the parent's" cmp -s "$FCACHE" "$FE/fa.cache"

# --------------------------------------------------------- FA7: the cache
echo "== FA7: favourites in x7-games.cache =="
fav_fresh
cat >"$FAVG" <<'EOF'
<?xml version="1.0"?>
<gameList>
	<game>
		<path>./mario.smc</path>
		<name>Mario</name>
		<favorite>true</favorite>
	</game>
	<game>
		<path>./sonic.smc</path>
		<name>Sonic</name>
	</game>
	<game>
		<path>./zelda.smc</path>
		<name>Zelda</name>
		<hidden>true</hidden>
	</game>
</gameList>
EOF
FCACHE=$FAVS/x7-games.cache
fav_run fa7a "w1,w800,q" X7FE_COUNTS=1
ck "FA7: the first start counts and writes the favourites into the cache" \
	bash -c "grep -q 'x7fe: game counts: counted' '$LOG/fa7a.err' && test \"\$(head -1 '$FCACHE')\" = 'x7-games 2 1 0' && grep -q '^snes 2 3 .* 1\$' '$FCACHE' && grep -q \$'^fav mario.smc\tMario\$' '$FCACHE'"
cp "$FCACHE" "$FE/fa.cache"
fav_run fa7b "w1,w800,q" X7FE_COUNTS=1
ck "FA7: the next start takes them from the cache, with no gamelist read" \
	sh -c "grep -q 'x7fe: game counts: from the last time' '$LOG/fa7b.err' && grep '^x7fe: systems:' '$LOG/fa7b.err' | grep -q ' snes=2 '"
# a good cache: a damaged gamelist on the card changes nothing before the
# first picture (the process is slow: it does not look at the card)
printf 'not a gamelist at all' >"$FAVG"
fav_run fa7c "w1,sFAV-chome,w300,A,w900,q" X7FE_COUNTS=slow
ck "FA7: a good cache: the count is the cache's and Favorites opens from it though the gamelist is damaged" \
	sh -c "grep -q 'x7fe: game counts: from the last time' '$LOG/fa7c.err' && grep '^x7fe: systems:' '$LOG/fa7c.err' | grep -q ' snes=2 ' && grep '^x7fe: view open favorites' '$LOG/fa7c.err' | grep -q 'n=1: \[Mario\]'"
# restore the gamelist; a damaged or cut cache is counted again and rewritten
cat >"$FAVG" <<'EOF'
<?xml version="1.0"?>
<gameList>
	<game>
		<path>./mario.smc</path>
		<name>Mario</name>
		<favorite>true</favorite>
	</game>
	<game>
		<path>./sonic.smc</path>
		<name>Sonic</name>
	</game>
	<game>
		<path>./zelda.smc</path>
		<name>Zelda</name>
		<hidden>true</hidden>
	</game>
</gameList>
EOF
fav_badcache() {	# fav_badcache <tag> <what>
	fav_run "$1" "w1,w800,q" X7FE_COUNTS=1
	ck "FA7 cache $2: counted again" \
		sh -c "grep -q 'x7fe: game counts: counted' '$LOG/$1.err'"
	ck "FA7 cache $2: the file is right again (with the favourite)" \
		bash -c "grep -q '^snes 2 3 .* 1\$' '$FCACHE' && grep -q \$'^fav mario.smc\tMario\$' '$FCACHE'"
}
cp "$FE/fa.cache" "$FCACHE"; sed -i '$d' "$FCACHE"; fav_badcache fa7d "cut short"
cp "$FE/fa.cache" "$FCACHE"; sed -i '1s/.*/x7-games 1 1 0/' "$FCACHE"; fav_badcache fa7e "of another version"
cp "$FE/fa.cache" "$FCACHE"; grep -v '^fav ' "$FCACHE" >"$FCACHE.x" && mv "$FCACHE.x" "$FCACHE"; fav_badcache fa7f "without its favourite line"
head -c 5000 /dev/urandom >"$FCACHE"; fav_badcache fa7g "garbage"
: >"$FCACHE"; fav_badcache fa7h "empty"
# the switch writes the file anew: the next start is right and reads no gamelist
cp "$FE/fa.cache" "$FCACHE"
printf 'games_view=list\n' >>"$FAVS/x7-settings.cfg"
fav_run fa7i "w300,R,w500,A,w900,R,w300,X,w200,D,A,w1200,q" X7FE_COUNTS=1
ck "FA7: switching a favourite writes the cache anew (two favourites)" \
	bash -c "grep -q '^snes 2 3 .* 2\$' '$FCACHE' && grep -q \$'^fav mario.smc\tMario\$' '$FCACHE' && grep -q \$'^fav sonic.smc\tSonic\$' '$FCACHE'"
fav_run fa7j "w1,w800,q" X7FE_COUNTS=1
ck "FA7: the next start has both from the cache without any count change" \
	sh -c "grep -q 'x7fe: game counts: from the last time' '$LOG/fa7j.err' && ! grep -q 'game count ' '$LOG/fa7j.err'"
fav_run fa7k "w300,A,w900,q" X7FE_COUNTS=1
ck "FA7: Favorites comes from the cache after the switch" \
	sh -c "test \"\$(grep '^x7fe: view ' '$LOG/fa7k.err' | head -1)\" = 'x7fe: view open favorites \"\" sel=0 n=2: [Mario] [Sonic]'"

# ------------------------------- FA8: what the background process finds
echo "== FA8: the background process's favourites reach the running menu =="
FCACHE=$FAVS/x7-games.cache
fav_fresh
cat >"$FAVG" <<'EOF'
<?xml version="1.0"?>
<gameList>
	<game><path>./mario.smc</path><name>Mario</name><favorite>true</favorite></game>
</gameList>
EOF
fav_run fa8a "w1,w800,q" X7FE_COUNTS=1
cp "$FCACHE" "$FE/fa8.cache"
# a PC adds and removes favourites, with a new size and date
cat >"$FAVG" <<'EOF'
<?xml version="1.0"?>
<gameList>
	<game><path>./mario.smc</path><name>Mario</name></game>
	<game><path>./sonic.smc</path><name>Sonic</name><favorite>true</favorite></game>
</gameList>
EOF
cat >"$FAVR/psx/gamelist.xml" <<'EOF'
<?xml version="1.0"?>
<gameList>
	<game><path>./Chrono Cross/game.cue</path><name>Chrono Cross</name><favorite>true</favorite></game>
</gameList>
EOF
touch -d '+2 seconds' "$FAVG" "$FAVR/psx/gamelist.xml"
fav_run fa8b "w100,A,w900,B,w1500,A,w900,q" X7FE_COUNTS=1
ck "FA8: the first picture still has the cache's favourite" \
	sh -c "test \"\$(grep '^x7fe: view ' '$LOG/fa8b.err' | head -1)\" = 'x7fe: view open favorites \"\" sel=0 n=1: [Mario]'"
ck "FA8: the process's favourites reach Home in this same session" \
	sh -c "test \"\$(grep '^x7fe: view ' '$LOG/fa8b.err' | tail -1)\" = 'x7fe: view open favorites \"\" sel=0 n=2: [Chrono Cross] [Sonic]'"
cp "$FCACHE" "$FE/fa8b.cache"
ck "FA8: the cache file has them too" \
	bash -c "grep -q \$'^fav sonic.smc\tSonic\$' '$FE/fa8b.cache' && grep -q \$'^fav Chrono Cross\tChrono Cross\$' '$FE/fa8b.cache'"
# Favorites coming and going on Home in the same session
cp "$FE/fa8b.cache" "$FE/fa8.full"
grep -v '^fav ' "$FE/fa8.cache" >"$FCACHE"
cat >"$FAVG" <<'EOF'
<?xml version="1.0"?>
<gameList>
	<game><path>./mario.smc</path><name>Mario</name><favorite>true</favorite></game>
</gameList>
EOF
rm -f "$FAVR/psx/gamelist.xml"
touch -d '+4 seconds' "$FAVG"
fav_run fa8c "w100,A,w900,B,w1500,A,w900,q" X7FE_COUNTS=1
ck "FA8: Favorites comes on Home without a second start" \
	sh -c "test \"\$(grep '^x7fe: view ' '$LOG/fa8c.err' | tail -1)\" = 'x7fe: view open favorites \"\" sel=0 n=1: [Mario]'"
cp "$FE/fa8.full" "$FCACHE"
cat >"$FAVG" <<'EOF'
<?xml version="1.0"?>
<gameList>
	<game><path>./mario.smc</path><name>Mario</name></game>
	<game><path>./sonic.smc</path><name>Sonic</name></game>
</gameList>
EOF
printf '<?xml version="1.0"?>\n<gameList>\n</gameList>\n' >"$FAVR/psx/gamelist.xml"
touch -d '+6 seconds' "$FAVG" "$FAVR/psx/gamelist.xml"
fav_run fa8d "w100,A,w900,B,w1500,A,w900,q" X7FE_COUNTS=1
ck "FA8: Favorites goes on Home without a second start" \
	sh -c "test \"\$(grep '^x7fe: view ' '$LOG/fa8d.err' | tail -1)\" = 'x7fe: view open snes \"\" sel=0 n=3: [Mario] [Sonic] [zelda]'"
# a PC change, then a switch in the menu after the process was through
cp "$FE/fa8.cache" "$FCACHE"
cat >"$FAVG" <<'EOF'
<?xml version="1.0"?>
<gameList>
	<game><path>./mario.smc</path><name>Mario</name><favorite>true</favorite></game>
	<game><path>./sonic.smc</path><name>Sonic</name><favorite>true</favorite></game>
</gameList>
EOF
touch -d '+8 seconds' "$FAVG"
fav_run fa8e "w100,A,w900,B,w1500,A,w900,X,w200,D,A,w1200,q" X7FE_COUNTS=1
ck "FA8: the menu switch after the process keeps the outside favourite" \
	bash -c "grep -q \$'^fav sonic.smc\tSonic\$' '$FCACHE' && ! grep -q \$'^fav mario.smc\tMario\$' '$FCACHE'"
fav_run fa8f "w300,A,w900,q" X7FE_COUNTS=1
ck "FA8: the next start has the outside and menu favourites together" \
	sh -c "test \"\$(grep '^x7fe: view ' '$LOG/fa8f.err' | head -1)\" = 'x7fe: view open favorites \"\" sel=0 n=1: [Sonic]'"
# a PC change, then a switch in the menu BEFORE the slow process is through
cp "$FE/fa8.cache" "$FCACHE"
cat >"$FAVG" <<'EOF'
<?xml version="1.0"?>
<gameList>
	<game><path>./mario.smc</path><name>Mario</name><favorite>true</favorite></game>
	<game><path>./sonic.smc</path><name>Sonic</name><favorite>true</favorite></game>
</gameList>
EOF
touch -d '+10 seconds' "$FAVG"
fav_run fa8g "w100,A,w900,X,w200,D,A,w1200,q" X7FE_COUNTS=slow
ck "FA8: a switch before the slow process: the file has no favourite and no date" \
	bash -c "grep -q '^snes 3 3 .* -1 0\$' '$FCACHE' && ! grep -q '^fav ' '$FCACHE'"
# (Favorites comes on Home beside the system it is on)
fav_run fa8h "w1500,L,w500,A,w900,q" X7FE_COUNTS=1
ck "FA8: and the next start looks again and has the outside favourite" \
	sh -c "test \"\$(grep '^x7fe: view ' '$LOG/fa8h.err' | head -1)\" = 'x7fe: view open favorites \"\" sel=0 n=1: [Sonic]'"
# not on Home when the process ends: nothing moves until Home is up
cp "$FCACHE" "$FE/fa8.sonic"
cp "$FE/fa8.cache" "$FCACHE"
cat >"$FAVG" <<'EOF'
<?xml version="1.0"?>
<gameList>
	<game><path>./mario.smc</path><name>Mario</name></game>
	<game><path>./sonic.smc</path><name>Sonic</name><favorite>true</favorite></game>
</gameList>
EOF
touch -d '+12 seconds' "$FAVG"
printf 'system=snes\ngame=\n' >"$FAVS/frontend.state"
fav_run fa8i "w100,A,w2000,sFAV-fa8i-game,B,w1000,sFAV-fa8i-home,L,w300,A,w900,q" X7FE_COUNTS=1
ck "FA8: nothing changes while another page is up, and Home is right once it is" \
	sh -c "awk '/FAV-fa8i-game/ { g = NR } /FAV-fa8i-home/ { h = NR } /systems changed/ { c = NR } END { exit !(c && g && h && c > g && c < h) }' '$LOG/fa8i.err'"
ck "FA8: Favorites holds the process's game after returning Home" \
	sh -c "test \"\$(grep '^x7fe: view ' '$LOG/fa8i.err' | tail -1)\" = 'x7fe: view open favorites \"\" sel=0 n=1: [Sonic]'"

# ------------------------------- FA1x: the gamelist writer's edges
echo "== FA1x: closing tags, names, legacy keys, empty roots =="
# a. </game > and </game + line end + > are valid XML
fav_fresh
cat >"$FAVG" <<'EOF'
<?xml version="1.0"?>
<gameList>
	<game><path>./mario.smc</path><name>Mario</name></game >
</gameList>
EOF
fav_run fa1t1 "w300,A,w900,X,w200,D,A,w400,q"
cat >"$FE/fa.want" <<'EOF'
<?xml version="1.0"?>
<gameList>
	<game><path>./mario.smc</path><name>Mario</name><favorite>true</favorite></game >
</gameList>
EOF
ck "FA1x: on before </game > keeps the closing tag whole" cmp -s "$FAVG" "$FE/fa.want"
fav_fresh
printf '<?xml version="1.0"?>\n<gameList>\n\t<game><path>./mario.smc</path><name>Mario</name></game\n\t>\n</gameList>\n' >"$FAVG"
fav_run fa1t2 "w300,A,w900,X,w200,D,A,w400,q"
printf '<?xml version="1.0"?>\n<gameList>\n\t<game><path>./mario.smc</path><name>Mario</name><favorite>true</favorite></game\n\t>\n</gameList>\n' >"$FE/fa.want"
ck "FA1x: on before </game + line end + > keeps the closing tag whole" \
	cmp -s "$FAVG" "$FE/fa.want"
# b. an element with no shown name: the mark alone, it stays without one
fav_fresh
cat >"$FAVG" <<'EOF'
<?xml version="1.0"?>
<gameList>
	<game>
		<path>./mario.smc</path>
		<name>   </name>
	</game>
</gameList>
EOF
fav_run fa1t3 "w300,A,w900,X,w200,D,A,w400,q"
cat >"$FE/fa.want" <<'EOF'
<?xml version="1.0"?>
<gameList>
	<game>
		<path>./mario.smc</path>
		<name>   </name>
		<favorite>true</favorite>
	</game>
</gameList>
EOF
ck "FA1x: on in an element with no shown name writes only the mark" \
	cmp -s "$FAVG" "$FE/fa.want"
fav_run fa1t4 "w300,A,w900,q"
ck "FA1x: and the game is in Favorites by its file name" \
	sh -c "grep '^x7fe: view open favorites' '$LOG/fa1t4.err' | grep -q 'n=1: \[mario\]'"
# c. off clears the legacy key of a folder that used to be one game
fav_fresh
cat >"$FAVR/psx/gamelist.xml" <<'EOF'
<?xml version="1.0"?>
<gameList>
	<game>
		<path>./Chrono Cross</path>
		<name>Chrono Cross</name>
		<favorite>true</favorite>
	</game>
</gameList>
EOF
fav_run fa1t5 "w300,A,w900,X,w200,D,D,A,w700,q"
ck "FA1x: off clears the legacy <favorite> of the folder's old key" \
	sh -c "! grep -q '<favorite>' '$FAVR/psx/gamelist.xml'"
fav_run fa1t6 "w300,A,w900,q"
ck "FA1x: and the legacy favourite does not come back at the next start" \
	sh -c "! grep -q '^x7fe: view open favorites' '$LOG/fa1t6.err'"
# c0. a folder of one game: on writes the startable file, off clears it
fav_fresh
printf '<?xml version="1.0"?>\n<gameList>\n</gameList>\n' >"$FAVR/psx/gamelist.xml"
fav_run fa1c0a "w300,R,w500,A,w900,X,w200,D,D,A,w400,q"
ck "FA1x c0: on marks the folder's startable file" \
	grep -q '<path>./Chrono Cross/game.cue</path>' "$FAVR/psx/gamelist.xml"
fav_run fa1c0b "w300,A,w900,X,w200,D,D,A,w700,q"
ck "FA1x c0: off clears the mark of the folder of one game" \
	sh -c "! grep -q '<favorite>' '$FAVR/psx/gamelist.xml'"
fav_run fa1c0c "w300,A,w900,q"
ck "FA1x c0: a third start has no Favorites" \
	sh -c "! grep -q '^x7fe: view open favorites' '$LOG/fa1c0c.err'"
fav_fresh
cat >"$FAVR/psx/gamelist.xml" <<'EOF'
<?xml version="1.0"?>
<gameList>
	<game><path>./Chrono Cross</path><name>CC folder</name><favorite>true</favorite></game>
	<game><path>./Chrono Cross/game.cue</path><name>CC cue</name><favorite>true</favorite></game>
</gameList>
EOF
fav_run fa1c0d "w300,A,w900,X,w200,D,D,A,w700,q"
ck "FA1x c0: off clears both the folder and the file element" \
	sh -c "! grep -q '<favorite>' '$FAVR/psx/gamelist.xml'"
fav_run fa1c0e "w300,A,w900,q"
ck "FA1x c0: no Favorites at the next start" \
	sh -c "! grep -q '^x7fe: view open favorites' '$LOG/fa1c0e.err'"
# c2. a category folder's old key: off clears only that exact path,
# not elements inside the folder (those are other games)
fav_fresh
mkdir -p "$FAVR/snes/Cat"
printf a >"$FAVR/snes/Cat/alpha.smc"
printf b >"$FAVR/snes/Cat/beta.smc"
cat >"$FAVG" <<'EOF'
<?xml version="1.0"?>
<gameList>
	<game><path>./Cat</path><name>Cat Legacy</name><favorite>true</favorite></game>
	<game><path>./Cat/beta.smc</path><name>Other game</name><favorite>true</favorite></game>
</gameList>
EOF
fav_run fa1t11 "w300,A,w900,q"
ck "FA1x c2: a legacy folder key marks its game as a favourite" \
	sh -c "grep '^x7fe: view open favorites' '$LOG/fa1t11.err' | grep -q '\[Cat Legacy\] \[Other game\]'"
fav_run fa1t12 "w300,A,w900,X,w200,D,A,w700,q"
python3 - "$FAVG" <<'PY'
import re, sys
s = open(sys.argv[1]).read()
a = re.search(r'<path>\./Cat</path>.*?</game>', s, re.S).group(0)
b = re.search(r'<path>\./Cat/beta\.smc</path>.*?</game>', s, re.S).group(0)
sys.exit(0 if '<favorite>' not in a and '<favorite>true</favorite>' in b else 1)
PY
ck "FA1x c2: off clears the legacy key, not elements inside the folder" test $? -eq 0
fav_run fa1t13 "w300,A,w900,q"
ck "FA1x c2: only the other game's favourite is left" \
	sh -c "test \"\$(grep '^x7fe: view open favorites' '$LOG/fa1t13.err' | head -1)\" = 'x7fe: view open favorites \"\" sel=0 n=1: [Other game]'"
# d. whitespace-only and 0 bytes are no list yet; NUL bytes are damaged
fav_fresh
printf '  \r\n\t \n' >"$FAVG"
fav_run fa1t7 "w300,A,w900,X,w200,D,A,w400,q"
cat >"$FE/fa.want" <<'EOF'
<?xml version="1.0"?>
<gameList>
	<game>
		<path>./mario.smc</path>
		<name>mario</name>
		<favorite>true</favorite>
	</game>
</gameList>
EOF
ck "FA1x: a whitespace-only gamelist.xml is no list yet: a new one is written" \
	cmp -s "$FAVG" "$FE/fa.want"
printf '<gameList>\0</gameList>\n' >"$FAVG"
cp "$FAVG" "$FE/fa.nul"
fav_run fa1t8 "w300,A,w900,X,w200,D,A,w400,q"
ck "FA1x: a NUL byte in gamelist.xml is damaged: left alone" \
	cmp -s "$FAVG" "$FE/fa.nul"
ck "FA1x: a NUL byte says so" \
	test "$(fav_toast fa1t8)" = 'gamelist.xml is damaged: favorites not saved'
# e. <gameList/> and <gameList .../> are good empty lists
for tag in '<gameList/>' '<gameList version="1.0" />'; do
  fav_fresh
  printf '<?xml version="1.0"?>\n%s\n' "$tag" >"$FAVG"
  fav_run fa1t9 "w300,A,w900,X,w200,D,A,w400,q"
  ck "FA1x: $tag is a good empty list: a new game is written" \
	grep -q '<favorite>true</favorite>' "$FAVG"
  ck "FA1x: $tag says Added to favorites" \
	test "$(fav_toast fa1t9)" = 'Added to favorites'
done
# f. an unclosed comment ends the scan, so a </gameList> after it is not seen
fav_fresh
printf '<gameList>\n<!-- never closed\n</gameList>\n' >"$FAVG"
cp "$FAVG" "$FE/fa.unclosed"
fav_run fa1t10 "w300,A,w900,X,w200,D,A,w400,q"
ck "FA1x: an unclosed comment makes the rest unseen, the file is left alone" \
	cmp -s "$FAVG" "$FE/fa.unclosed"
ck "FA1x: an unclosed comment says so" \
	test "$(fav_toast fa1t10)" = 'gamelist.xml is damaged: favorites not saved'
# g. a large real-looking gamelist: only the one line changes (on, off, on)
fav_fresh
python3 - "$FAVG" <<'PY'
import sys
desc = "A long description of this game, with details about the release, " * 9
out = ['<?xml version="1.0"?>', '<gameList>',
       '\t<game>', '\t\t<path>./mario.smc</path>',
       '\t\t<name>Mario</name>',
       '\t\t<desc>' + desc + '</desc>',
       '\t\t<favorite>false</favorite>', '\t</game>']
for i in range(3000):
    out += ['\t<game>', '\t\t<path>./zz%04d.smc</path>' % i,
            '\t\t<name>Zz Game %04d</name>' % i,
            '\t\t<desc>' + desc + '</desc>', '\t</game>']
out.append('</gameList>')
open(sys.argv[1], 'w').write('\n'.join(out) + '\n')
PY
cp "$FAVG" "$FE/fa.large.orig"
fav_run fa1u1 "w300,A,w900,X,w200,D,A,w400,q"
cp "$FAVG" "$FE/fa.large.on"
python3 - "$FE/fa.large.orig" "$FE/fa.large.on" <<'PY'
import sys
a = open(sys.argv[1], 'rb').read()
b = open(sys.argv[2], 'rb').read()
ok = a.replace(b'<favorite>false</favorite>', b'<favorite>true</favorite>', 1) == b
print('ok: only the one line changed' if ok else 'FAIL: large file changed elsewhere')
sys.exit(0 if ok else 1)
PY
ck "FA1x: a large gamelist on: only the favourite line changed" test $? -eq 0
grep -v '<favorite>false</favorite>' "$FE/fa.large.orig" >"$FE/fa.large.off"
fav_run fa1u2 "w300,A,w900,X,w200,D,A,w400,q"
ck "FA1x: a large gamelist off: byte for byte the original minus its favourite line" \
	cmp -s "$FAVG" "$FE/fa.large.off"
fav_run fa1u3 "w300,A,w900,X,w200,D,A,w400,q"
ck "FA1x: a large gamelist on again: byte for byte the same" \
	cmp -s "$FAVG" "$FE/fa.large.on"

# ------------------------------- FA9: rename in memory, letter jump
echo "== FA9: rename from Favorites refreshes the real list; Favorites jumps by letters =="
fav_fresh
cat >"$FAVG" <<'EOF'
<?xml version="1.0"?>
<gameList>
	<game><path>./mario.smc</path><name>Mario</name><favorite>true</favorite></game>
</gameList>
EOF
fav_run fa9a "w300,R,w300,A,w900,B,w900,L,w300,A,w900,${FAV_REN},B,w900,R,w300,A,w900,q"
ck "FA9: renaming from Favorites updates the real system's list in memory" \
	sh -c "grep '^x7fe: view open snes' '$LOG/fa9a.err' | grep -q '\[Mario1\]'"
fav_fresh
cat >"$FAVG" <<'EOF'
<?xml version="1.0"?>
<gameList>
	<game><path>./mario.smc</path><name>Mario</name><favorite>true</favorite></game>
	<game><path>./sonic.smc</path><name>Sonic</name><favorite>true</favorite></game>
	<game><path>./zelda.smc</path><name>Zelda</name><favorite>true</favorite></game>
</gameList>
EOF
cat >"$FAVR/psx/gamelist.xml" <<'EOF'
<?xml version="1.0"?>
<gameList>
	<game><path>./Chrono Cross/game.cue</path><name>Chrono Cross</name><favorite>true</favorite></game>
</gameList>
EOF
printf 'games_view=list\n' >>"$FAVS/x7-settings.cfg"
fav_run fa9b "w300,A,w900,R2,w300,R2,w300,L2,w300,q"
ck "FA9: on Favorites L2/R2 jump by letters, not one favourites group" \
	sh -c "grep 'listview pick game=' '$LOG/fa9b.err' | sed -n '1p' | grep -q 'game=1' && grep 'listview pick game=' '$LOG/fa9b.err' | sed -n '2p' | grep -q 'game=2' && grep 'listview pick game=' '$LOG/fa9b.err' | sed -n '3p' | grep -q 'game=1'"

# ------------------------------- FA10: counts taken while the process works
echo "== FA10: early counts carry a -1 date so a later save cannot hide outside favourites =="
fav_fresh
FCACHE=$FAVS/x7-games.cache
cat >"$FAVG" <<'EOF'
<?xml version="1.0"?>
<gameList>
	<game><path>./mario.smc</path><name>Mario</name><favorite>true</favorite></game>
</gameList>
EOF
fav_run fa10a "w1,w800,q" X7FE_COUNTS=1
# a PC adds a favourite with a new size and date
cat >"$FAVG" <<'EOF'
<?xml version="1.0"?>
<gameList>
	<game><path>./mario.smc</path><name>Mario</name><favorite>true</favorite></game>
	<game><path>./sonic.smc</path><name>Sonic</name><favorite>true</favorite></game>
</gameList>
EOF
touch -d '+2 seconds' "$FAVG"
# no room for what the process hands over: the menu has only the count from
# it, and then switches another favourite from its own store
mkdir "$PGROOT/run/.x7-games.new.tmp"
fav_run fa10b "w1500,R,w300,A,w900,R,w300,R,w300,X,w200,D,A,w2500,q" X7FE_COUNTS=1
rmdir "$PGROOT/run/.x7-games.new.tmp"
ck "FA10: the early count's date is unknown (-1) in the file written later" \
	sh -c "grep -q '^snes .* -1 [0-9]*\$' '$FCACHE'"
fav_run fa10c "w1500,A,w900,q" X7FE_COUNTS=1
ck "FA10: the next start has both the PC's and the menu's favourites" \
	sh -c "test \"\$(grep '^x7fe: view open favorites' '$LOG/fa10c.err' | head -1)\" = 'x7fe: view open favorites \"\" sel=0 n=3: [Mario] [Sonic] [zelda]'"

# ------------------------------- FA11: odd lists, a changed card
echo "== FA11: odd gamelists, a changed card, two systems with a game of one name =="
# fav_edit <tag> <before> <after> <what>: the switch on the first game makes
# the list <after> of <before> (both as printf has them)
fav_edit() {
	fav_fresh
	printf "$2" >"$FAVG"
	printf "$3" >"$FE/fa.want"
	fav_run "$1" "w300,A,w900,X,w200,D,A,w400,q"
	ck "FA11: $4" cmp -s "$FAVG" "$FE/fa.want"
}
FAVNEW='\t<game>\n\t\t<path>./mario.smc</path>\n\t\t<name>mario</name>\n\t\t<favorite>true</favorite>\n\t</game>\n'
fav_edit fa11a \
	'<gameList>\n\t<game><path>./sonic.smc</path><name>Sonic</name></game>\n</gameList >\n' \
	"<gameList>\n\t<game><path>./sonic.smc</path><name>Sonic</name></game>\n$FAVNEW</gameList >\n" \
	"a new element goes before </gameList >"
fav_edit fa11b '<?xml version="1.0"?>\n<gameList version="2" lang="en"/>\n' \
	"<?xml version=\"1.0\"?>\n<gameList version=\"2\" lang=\"en\">\n$FAVNEW</gameList>\n" \
	"an empty <gameList .../> keeps its attributes"
fav_edit fa11c \
	'<gameList>\n\t<game>\n\t\t<name/>\n\t\t<path>./mario.smc</path>\n\t</game>\n</gameList>\n' \
	'<gameList>\n\t<game>\n\t\t<name/>\n\t\t<path>./mario.smc</path>\n\t\t<favorite>true</favorite>\n\t</game>\n</gameList>\n' \
	"an element with an empty <name/> gets the mark"
fav_run fa11c2 "w300,A,w900,${FAV_REN},q"
ck "FA11: ...the game is in Favorites" \
	sh -c "grep '^x7fe: view open favorites' '$LOG/fa11c2.err' | grep -q 'n=1: \[mario\]'"
ck "FA11: ...and Rename fills that <name/> (a name behind it would not be read)" \
	grep -q '^		<name>mario1</name>$' "$FAVG"
fav_edit fa11d \
	'<gameList>\n\t<game><path>./mario.smc</path><name>Mario</name><favorite><!-- mine -->false</favorite></game>\n</gameList>\n' \
	'<gameList>\n\t<game><path>./mario.smc</path><name>Mario</name><favorite>true<!-- mine --></favorite></game>\n</gameList>\n' \
	"a comment inside <favorite> stays"
# (it ends where the next one begins, for the reader too)
fav_edit fa11e \
	'<gameList>\n\t<game><path>./mario.smc</path><name>Mario</name><favorite>true</favorite>\n\t<game><path>./sonic.smc</path><name>Sonic</name><favorite>true</favorite></game>\n</gameList>\n' \
	'<gameList>\n\t<game><path>./mario.smc</path><name>Mario</name>\n\t<game><path>./sonic.smc</path><name>Sonic</name><favorite>true</favorite></game>\n</gameList>\n' \
	"a <game> that is never closed loses its own mark only"
# the reader takes 16 MB, so nothing longer may be written
fav_fresh
python3 - "$FAVG" <<'PY'
import sys
a = b'<gameList>\n<!--'
z = b'-->\n<game><path>./mario.smc</path><name>Mario</name></game>\n</gameList>\n'
open(sys.argv[1], 'wb').write(a + b'x' * ((16 << 20) - len(a + z)) + z)
PY
cp "$FAVG" "$FE/fa.full"
fav_run fa11f "w300,A,w900,X,w200,D,A,w400,q"
ck "FA11: a gamelist.xml that would grow past 16 MB is left alone, and it says so" \
	sh -c "cmp -s '$FAVG' '$FE/fa.full' && grep -qF 'x7fe: toast gamelist.xml is too big to edit' '$LOG/fa11f.err'"
rm -f "$FE/fa.full"
# a file name with nothing left of it but tags: the game has a name all the same
fav_fresh
rm -f "$FAVR"/snes/*.smc
printf x >"$FAVR/snes/ (USA).smc"
fav_run fa11g "w300,A,w900,X,w200,D,A,w1200,q" X7FE_COUNTS=1
fav_run fa11g2 "w300,A,w900,q" X7FE_COUNTS=1
ck "FA11: a favourite whose file name is only a tag: the next start takes the counts from the file" \
	fav_has fa11g2 'x7fe: game counts: from the last time'
ck "FA11: ...and Favorites has it by its file name" \
	sh -c "grep '^x7fe: view open favorites' '$LOG/fa11g2.err' | grep -qF 'n=1: [ (USA).smc]'"
# deleted on a PC: not in Favorites, before the count has seen it too
fav_fresh
printf '<gameList>\n<game><path>./mario.smc</path><name>Mario</name><favorite>true</favorite></game>\n<game><path>./sonic.smc</path><name>Sonic</name><favorite>true</favorite></game>\n</gameList>\n' >"$FAVG"
fav_run fa11h "w1,w800,q" X7FE_COUNTS=1
rm "$FAVR/snes/mario.smc"
fav_run fa11h2 "w300,A,w900,q" X7FE_COUNTS=slow
ck "FA11: a favourite whose file is gone is not in Favorites" \
	sh -c "grep '^x7fe: view open favorites' '$LOG/fa11h2.err' | grep -q 'n=1: \[Sonic\]'"
rm "$FAVR/snes/sonic.smc"
for v in cartridges list shelf; do
	printf 'games_view=%s\n' $v >"$FAVS/x7-settings.cfg"
	fav_run fa11i$v "w300,A,w1200,sFAV-none-$v,A,w300,X,w300,D,w300,R2,w300,B,w900,sFAV-none-$v-home,q" X7FE_COUNTS=slow
	ck "FA11: all of them gone ($v): an empty page, nothing starts, B goes back" \
		sh -c "grep -q '^x7fe: view open favorites \"\" sel=0 n=0:' '$LOG/fa11i$v.err' && ! grep -qE 'launching |x7fe: options:' '$LOG/fa11i$v.err'"
done
# a system without a model: its favourite wears Favorites' own cartridge
fav_two() {	# Mario and Zelda of snes are favourites
	fav_fresh
	printf '<gameList>\n<game><path>./mario.smc</path><name>Mario</name><favorite>true</favorite></game>\n<game><path>./sonic.smc</path><name>Sonic</name></game>\n<game><path>./zelda.smc</path><name>Zelda</name><favorite>true</favorite></game>\n</gameList>\n' >"$FAVG"
}
fav_two
rm "$PGROOT/usr/share/x7game/frontend/models/snes.x7s"
fav_run fa11j "w300,A,w1200,A,w4000,w3000,q" X7FE_FAKE_GAME="exit 0"
ck "FA11: a favourite of a system without a model: its page, the game, the way back" \
	fav_has fa11j 'x7fe: back in favorites sel=0 n=2'
# out of the favourites on that page: the next one is picked, after the last
# one Home is there
fav_two
fav_run fa11k "w300,A,w900,X,w200,D,A,w700,X,w300,D,A,w700,A,w900,q"
ck "FA11: Remove from favorites in Favorites: the next one is picked" \
	sh -c "grep '^x7fe: dialog title=' '$LOG/fa11k.err' | sed -n 2p | grep -q 'title=\[Zelda\]'"
ck "FA11: ...and after the last one Home, without Favorites" \
	sh -c "grep '^x7fe: view ' '$LOG/fa11k.err' | sed -n 2p | grep -q '^x7fe: view open snes '"
# the folder was one game once, and its emulator was chosen then
fav_fresh
mkdir -p "$FAVR/psx/Cat"
printf a >"$FAVR/psx/Cat/a.cue"
printf b >"$FAVR/psx/Cat/b.cue"
printf '<gameList>\n<game><path>./Cat/a.cue</path><name>Cat A</name><favorite>true</favorite></game>\n<game><path>./Cat/b.cue</path><name>Cat B</name><favorite>true</favorite></game>\n</gameList>\n' >"$FAVR/psx/gamelist.xml"
printf '# frontend choices\npsx\tCat\temulator\tpcsx_rearmed\n' >"$FAVS/frontend-games.cfg"
fav_run fa11l "w300,A,w900,X,w200,B,w300,R,w400,X,w200,q"
ck "FA11: an emulator chosen for the folder is its game's in Favorites, not the other's" \
	test "$(sed -n 's/^x7fe: options: \[\([^]]*\)\].*/\1/p' "$LOG/fa11l.err" | tr '\n' '|')" = \
	"Emulator: < PCSX ReARMed >|Emulator: < System default (PCSX4All) >|"
fav_run fa11m "w300,A,w900,X,w200,R,w300,B,w300,q"
ck "FA11: ...and System default takes it away there" \
	sh -c "! grep -q '^psx' '$FAVS/frontend-games.cfg'"
# Search has a system's games by name, not the favourites first
fav_fresh
rm -f "$FAVR"/snes/*.smc
for f in 1 2 3; do printf $f >"$FAVR/snes/Game $f.smc"; done
printf '<gameList>\n<game><path>./Game 3.smc</path><name>Game 3</name><favorite>true</favorite></game>\n</gameList>\n' >"$FAVG"
fav_run fa11n "w300,ST,w300,D,D,A,w300,ST,w300,A,w900,q"
ck "FA11: Search shows equal matches by name (the first one is Game 1)" \
	fav_has fa11n 'x7fe: view result snes "" sel=1 n=3: [Game 3] [Game 1] [Game 2]'
# the launch: the Favorites page leaves (its one cartridge, not its system's
# three), and is there for all of the way back
fav_fresh
printf '<gameList>\n<game><path>./mario.smc</path><name>Mario</name><favorite>true</favorite></game>\n</gameList>\n' >"$FAVG"
t="w300,A,w1200,A"
for i in $(seq -w 1 30); do t="$t,w200,sFAV-l$i"; done
fav_run fa11o "$t,q" X7FE_FAKE_GAME="exit 0"
ck "FA11: a launch from Favorites: its page leaves, not the system's" \
	fav_has fa11o 'x7fe: stage step1 items=1 '
ck "FA11: ...and it is Favorites before the way back is drawn" \
	sh -c "awk '/: launching / { g = 1 } g && /back in favorites/ { ok = 1 } g && !ok && /snapshot FAV-l/ { exit } END { exit !ok }' '$LOG/fa11o.err'"
# (whole frames of 16 ms, for the same moment in both)
rm "$FAVS/frontend.state"
fav_run fa11o2 "w320,A,w1200,A,w1600,sFAV-stage-fav,q" X7FE_FAKE_GAME="exit 0"
rm "$FAVS/frontend.state"
fav_run fa11o3 "w320,R,w640,A,w1200,A,w1600,sFAV-stage-own,q" X7FE_FAKE_GAME="exit 0"
ck "FA11: ...on the stage is the game's own console, as from its system" \
	sh -c "cmp '$OUT/FAV-stage-fav.ppm' '$OUT/FAV-stage-own.ppm' && ! cmp -s '$OUT/FAV-stage-own.ppm' '$OUT/FAV-l01.ppm'"
# pictures: a color, the star, the lifted cartridge
fav_fresh
mkdir -p "$FAVR/gb" "$FAVR/gbc"
for f in gb gbc; do
	printf $f >"$FAVR/$f/Game.zip"
	printf '<gameList>\n<game><path>./Game.zip</path><name>Game %s</name><favorite>true</favorite></game>\n</gameList>\n' $f >"$FAVR/$f/gamelist.xml"
done
fav_run fa11p "w300,A,w1200,R,w900,sFAV-color-none,q"
printf '# frontend choices\ngb\tGame.zip\tcolor\tred\n' >"$FAVS/frontend-games.cfg"
fav_run fa11q "w300,A,w1200,R,w900,sFAV-color-gb,q"
fav_two
printf 'games_view=list\n' >>"$FAVS/x7-settings.cfg"
fav_run fa11r "w300,R,w600,A,w900,D,w600,D,w900,sFAV-star,q"
fav_run fa11s "w300,A,w1200,A,w48,sFAV-lift,w4000,w2000,q" X7FE_FAKE_GAME="exit 0"
python3 -B - "$OUT" <<'PY' || fail=1
import re, sys
bad = 0
def ck(ok, what):
    global bad
    print(('ok: ' if ok else 'FAIL: ') + 'FA11: ' + what)
    bad |= not ok
def load(name):
    d = open('%s/FAV-%s.ppm' % (sys.argv[1], name), 'rb').read()
    m = re.match(rb'P6\s+(\d+)\s+(\d+)\s+(\d+)\s', d)
    w, h, o = int(m.group(1)), int(m.group(2)), m.end()
    return [[tuple(d[k:k + 3]) for k in range(o + 3 * w * y, o + 3 * w * (y + 1), 3)]
            for y in range(h)]
def cut(p, x0, x1, y0, y1):
    return [r[x0:x1] for r in p[y0:y1]]
a, b = load('color-none'), load('color-gb')
ck(cut(a, 0, 120, 160, 310) != cut(b, 0, 120, 160, 310),
   'the color of a Game.zip is on its cartridge')
ck(cut(a, 220, 420, 130, 360) == cut(b, 220, 420, 130, 360),
   "...and not on another system's Game.zip")
p = load('star')
rows = [y for y in range(75, 125) if any(max(c) - min(c) > 60 for c in p[y][20:50])]
ck(rows and len(rows) == rows[-1] - rows[0] + 1 and len(rows) < 13,
   'one star on a row that has only a name (rows %s)' % (rows[:1] + rows[-1:]))
p = load('lift')
bg = p[60][300]
full = [y for y in range(30, 150) if sum(c != bg for c in p[y][460:580]) > 60]
ck(full and len(full) == full[-1] - full[0] + 1,
   'the cartridge that lifts off the list has no gap (rows %s, %d)' % (full[:1] + full[-1:], len(full)))
sys.exit(bad)
PY

# ------------------------------- FA12: the mark, wherever it is
echo "== FA12: a mark in any entry of the game, a full card, no memory =="
# without a name: the mark counts all the same, and none is put in
fav_edit fa12a \
	'<gameList>\n\t<game>\n\t\t<path>./mario.smc</path>\n\t</game>\n</gameList>\n' \
	'<gameList>\n\t<game>\n\t\t<path>./mario.smc</path>\n\t\t<favorite>true</favorite>\n\t</game>\n</gameList>\n' \
	"on in an element without a name adds the mark, no name"
fav_run fa12a2 "w300,A,w900,q"
ck "FA12: ...and the game is in Favorites by its file name" \
	sh -c "grep '^x7fe: view open favorites' '$LOG/fa12a2.err' | grep -q 'n=1: \[mario\]'"
# Rename to nothing takes the name away, not the star
fav_fresh
printf '<gameList>\n<game><path>./mario.smc</path><name>Mario</name><favorite>true</favorite></game>\n</gameList>\n' >"$FAVG"
fav_run fa12b "w300,A,w900,X,w200,D,D,A,w400,B,w100,B,w100,B,w100,B,w100,B,w100,ST,w500,q"
ck "FA12: Rename to nothing in Favorites: the name goes, the mark stays" \
	test "$(sed -n 2p "$FAVG")" = '<game><path>./mario.smc</path><favorite>true</favorite></game>'
fav_run fa12b2 "w300,A,w900,q"
ck "FA12: ...and the next start has it in Favorites by its file name" \
	sh -c "grep '^x7fe: view open favorites' '$LOG/fa12b2.err' | grep -q 'n=1: \[mario\]'"
# a favourite by the entry of its folder, which was one game once
fav_cat() {	# the marks of Cat, of Cat/alpha.smc
	fav_fresh
	mkdir -p "$FAVR/snes/Cat"
	printf a >"$FAVR/snes/Cat/alpha.smc"
	printf b >"$FAVR/snes/Cat/beta.smc"
	printf '<gameList>\n<game><path>./Cat</path><name>Cat Legacy</name>%s</game>\n%s</gameList>\n' "$1" "$2" >"$FAVG"
}
fav_cat '<favorite>true</favorite>'
fav_run fa12c "w300,A,w900,${FAV_REN},q"
ck "FA12: Rename gives such a game an entry of its own" \
	grep -q '<path>./Cat/alpha.smc</path>' "$FAVG"
fav_run fa12c2 "w300,A,w900,q"
ck "FA12: ...and it is a favourite still, by its new name" \
	sh -c "grep '^x7fe: view open favorites' '$LOG/fa12c2.err' | grep -q 'n=1: \[Cat Legacy1\]'"
fav_cat '<favorite>true</favorite>' '<game><path>./Cat/alpha.smc</path><name>Alpha</name><favorite>true</favorite></game>
'
fav_run fa12d "w300,A,w900,X,w200,D,A,w700,q"
ck "FA12: off takes both marks, its own and the folder's, and nothing else" \
	test "$(cat "$FAVG")" = '<gameList>
<game><path>./Cat</path><name>Cat Legacy</name></game>
<game><path>./Cat/alpha.smc</path><name>Alpha</name></game>
</gameList>'
# 65536 elements are the most: one more could not be read, nor taken out again
fav_fresh
python3 - "$FAVG" <<'PY'
import sys
open(sys.argv[1], "w").write(
    "<gameList>\n" + "<game></game>\n" * 65536 + "</gameList>\n")
PY
cp "$FAVG" "$FE/fa.most"
fav_run fa12e "w300,A,w900,X,w200,D,A,w400,q"
ck "FA12: a list with the most elements takes no new one: left alone, and it says so" \
	sh -c "cmp -s '$FAVG' '$FE/fa.most' && grep -qF 'x7fe: toast gamelist.xml is too big to edit' '$LOG/fa12e.err'"
fav_run fa12e2 "w300,A,w900,${FAV_REN},q"
ck "FA12: ...nor from Rename" cmp -s "$FAVG" "$FE/fa.most"
rm -f "$FE/fa.most"
# a row of Favorites that is no game of its system (a damaged cache file):
# Delete does not follow it out of the folder
fav_fresh
FCACHE=$FAVS/x7-games.cache
printf '<gameList>\n<game><path>./mario.smc</path><name>Mario</name><favorite>true</favorite></game>\n</gameList>\n' >"$FAVG"
fav_run fa12f "w1,w800,q" X7FE_COUNTS=1
cp "$FCACHE" "$FE/fa12.cache"
sed -i 's|^fav mario.smc|fav ../../system/mine.smc|' "$FCACHE"
echo mine >"$FAVS/mine.smc"
fav_run fa12f2 "w300,A,w900,${FAV_DEL},q" X7FE_COUNTS=slow
ck "FA12: Delete in Favorites: only a game that its system has" \
	sh -c "test -s '$FAVS/mine.smc' && test -s '$FAVR/snes/mario.smc' && grep -q '^x7fe: toast Could not delete the game' '$LOG/fa12f2.err'"
# a name the process has read before the Rename does not come back with its
# counts (they wait for Home)
fav_marks() {	# fav_marks <game>...: the snes gamelist, each a favourite
	local g
	{ echo '<gameList>'
	  for g; do echo "<game><path>./$g.smc</path><name>$g</name><favorite>true</favorite></game>"; done
	  echo '</gameList>'; } >"$FAVG"
	touch -d "+$((++fav_t * 2)) seconds" "$FAVG"
}
fav_t=0
fav_marks mario
sed 's/^fav mario.smc.*/fav mario.smc\tmario/' "$FE/fa12.cache" >"$FCACHE"
echo gb >"$FAVR/psx/new.chd"
fav_run fa12g "w100,A,w2000,${FAV_REN},B,w900,w1500,A,w900,q" X7FE_COUNTS=1
ck "FA12: a Rename in Favorites while a count waits for Home: the new name stays" \
	sh -c "grep '^x7fe: view open favorites' '$LOG/fa12g.err' | tail -1 | grep -q '\[mario1\]'"
ck "FA12: ...in the file for the next start, too" \
	bash -c "grep -q \$'^fav mario.smc\tmario1\$' '$FCACHE'"
# a full card (its temp file cannot be made): what the process found reaches
# Home from memory
fav_marks mario sonic
sed 's/^fav mario.smc.*/fav mario.smc\tmario/' "$FE/fa12.cache" >"$FCACHE"
cp "$FCACHE" "$FE/fa12.was"
mkdir "$FAVS/.x7-games.cache.tmp"
fav_run fa12h "w100,A,w900,B,w1500,A,w900,q" X7FE_COUNTS=1
ck "FA12: a full card: the PC's favourites are on Home all the same" \
	sh -c "test \"\$(grep '^x7fe: view ' '$LOG/fa12h.err' | tail -1)\" = 'x7fe: view open favorites \"\" sel=0 n=2: [mario] [sonic]'"
ck "FA12: ...the file stays, and nothing is left in /run" \
	sh -c "cmp -s '$FCACHE' '$FE/fa12.was' && test ! -e '$PGROOT/run/x7-games.new' && grep -q 'could not be kept' '$LOG/fa12h.err'"
rmdir "$FAVS/.x7-games.cache.tmp"
# no memory for the process's favourites: those shown stay, all of them, the
# numbers are the new ones, and the next start looks at that list again
fav_marks mario sonic zelda
echo gb >"$FAVR/snes/luigi.smc"
sed 's/^fav mario.smc.*/fav sonic.smc\tsonic\nfav zelda.smc\tzelda/; /^snes /s/ 1$/ 2/' "$FE/fa12.cache" >"$FCACHE"
fav_run fa12i "w100,A,w900,B,w1500,A,w900,X,w200,D,A,w700,B,w900,A,w900,q" \
	X7FE_COUNTS=1 X7FE_FAV_OOM=mario.smc
ck "FA12: no memory for the new favourites: the old ones stay" \
	sh -c "test \"\$(grep '^x7fe: view ' '$LOG/fa12i.err' | sed -n 2p)\" = 'x7fe: view open favorites \"\" sel=0 n=2: [sonic] [zelda]'"
ck "FA12: ...all of them: taking one out leaves the other" \
	sh -c "test \"\$(grep '^x7fe: view ' '$LOG/fa12i.err' | tail -1)\" = 'x7fe: view open favorites \"\" sel=0 n=1: [zelda]'"
ck "FA12: ...the new count is shown" \
	sh -c "grep 'game count snes ' '$LOG/fa12i.err' | tail -1 | grep -q ' 3 -> 4\$'"
fav_run fa12i2 "w1,w800,w300,A,w900,q" X7FE_COUNTS=1
ck "FA12: ...and the next start has the new one, too" \
	sh -c "grep '^x7fe: view open favorites' '$LOG/fa12i2.err' | grep -q 'n=2: \[mario\] \[zelda\]'"

if [ -n "${FAV_ALONE:-}" ]; then
	echo
	if [ "$fail" -eq 0 ]; then echo "== favorites: PASS =="; else echo "== favorites: FAIL =="; fi
	exit "$fail"
fi

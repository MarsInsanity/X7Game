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
#   FA6  child mode and hidden games: never in Favorites;
#   FA7  the count cache (x7-games.cache) holds the favourites, a good
#        cache starts without reading any gamelist, a damaged one is
#        counted again, and a switch writes the file anew.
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
# two elements for one game: the reader's rule decides which one counts;
# off clears both of them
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
ck "FA1: two elements for one game: the first one the reader shows counts (off there)" \
	sh -c "grep '^x7fe: view open favorites' '$LOG/fa1i.err' | grep -q 'n=1: \[Sonic\]'"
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
# child mode: blocked game never in Favorites, no switch in the panel, cache unused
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
</gameList>
EOF
mkdir -p "$FE/favsec"
printf '%s\n' version=1 pin_len=4 pin_iters=1 "pin_salt=$(printf '%032d' 0)" \
	"pin_hash=$(printf '%064d' 0)" child=1 boot_lock=0 mode=block \
	block_game=snes/sonic.smc >"$FE/favsec/security"
fav_run fa6e "w300,A,w900,X,w200,q" X7FE_SEC_DIR="$FE/favsec"
ck "FA6: child mode leaves the blocked favourite out of Favorites" \
	sh -c "test \"\$(grep '^x7fe: view ' '$LOG/fa6e.err' | head -1)\" = 'x7fe: view open favorites \"\" sel=0 n=1: [Mario]'"
ck "FA6: child mode's options panel has no favourite switch (nor Rename/Delete)" \
	sh -c "grep '^x7fe: options:' '$LOG/fa6e.err' | grep -q '\[Game info\]' && ! grep '^x7fe: options:' '$LOG/fa6e.err' | grep -qE 'favorites|\[Rename\]|\[Delete\]'"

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
# b. an element with no shown name gets its name written too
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
		<name>mario</name>
		<favorite>true</favorite>
	</game>
</gameList>
EOF
ck "FA1x: on in an element with no shown name writes the name too" \
	cmp -s "$FAVG" "$FE/fa.want"
fav_run fa1t4 "w300,A,w900,q"
ck "FA1x: and the game is in Favorites by its new name" \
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
# nowrite: the process finds it but does not write; the menu takes the
# count early and then switches another favourite from its own store
fav_run fa10b "w1500,R,w300,A,w900,R,w300,R,w300,X,w200,D,A,w2500,q" X7FE_COUNTS=nowrite
ck "FA10: the early count's date is unknown (-1) in the file written later" \
	sh -c "grep -q '^snes .* -1 [0-9]*\$' '$FCACHE'"
fav_run fa10c "w1500,A,w900,q" X7FE_COUNTS=1
ck "FA10: the next start has both the PC's and the menu's favourites" \
	sh -c "test \"\$(grep '^x7fe: view open favorites' '$LOG/fa10c.err' | head -1)\" = 'x7fe: view open favorites \"\" sel=0 n=3: [Mario] [Sonic] [zelda]'"

if [ -n "${FAV_ALONE:-}" ]; then
	echo
	if [ "$fail" -eq 0 ]; then echo "== favorites: PASS =="; else echo "== favorites: FAIL =="; fi
	exit "$fail"
fi

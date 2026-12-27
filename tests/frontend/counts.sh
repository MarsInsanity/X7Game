#!/bin/bash
# counts - Home comes up with the game counts of the last time (gamecount.c):
#   - the first start counts and writes them down (x7-games.cache); the next
#     one has them on Home before any game folder is read, and a process then
#     looks at the card: a number that changed, a system that got its first
#     game or lost its last, a changed gamelist, each put right in place and
#     in the file;
#   - Home stays on its system when others come or go, and nothing comes or
#     goes while another page is up;
#   - a file that is cut short, damaged, of another version, of other Hide
#     switches or without one of the systems is not used;
#   - child mode and a safe start neither read nor write it;
#   - a delete, a Hide switch: the file follows;
#   - the process ends before a game starts and with the menu, and what it
#     runs for Ports ends with it; what Home shows is in the file by then;
#   - its file cannot be read back: it is looked at again, and stays.
# Sourced by pages.sh, or run alone (it then builds and makes its own tree).
if [ -z "${PGDIR:-}" ] || ! type run >/dev/null 2>&1; then
	PGDIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
	. "$PGDIR/common.sh"
	mkdir -p "$OUT" "$LOG"
	build_asan
	CN_ALONE=1
fi
echo "== CN: the game counts of the last time =="
CNBASE=$FE/cnbase
if [ ! -d "$CNBASE" ]; then
	mktree "$CNBASE"
	chmod -R u+w "$CNBASE"
fi
cn_fresh() {
	rm -rf "$PGROOT" "$PGSHARE"
	cp -a "$CNBASE" "$PGROOT"
	mv "$PGROOT/share" "$PGSHARE" && ln -s "$PGSHARE" "$PGROOT/share"
	CNF=$PGSHARE/system/x7-games.cache
	CNR=$PGSHARE/roms
}
cn_run() {	# cn_run <tag> <tokens> [ENV=VALUE...]
	local tag=$1 toks=$2
	shift 2
	run "$tag" "$PGROOT" "$toks" X7FE_COUNTS=1 "$@"
}
# cn_has <tag> <fixed text>; cn_hasnt; cn_order <tag> <re> <re>: both, in
# that order
cn_has() { grep -qF -- "$2" "$LOG/$1.err"; }
cn_hasnt() { ! cn_has "$@"; }
cn_order() { awk -v a="$2" -v b="$3" '$0 ~ a { x = 1 } x && $0 ~ b { y = 1 } END { exit !y }' "$LOG/$1.err"; }
# cn_num <folder>: the count in the file
cn_num() { awk -v f="$1" '$1 == f { print $2 }' "$CNF"; }
cn_is() { [ "$(cn_num "$1")" = "$2" ]; }	# cn_is <folder> <count>
cn_remember() { printf 'system=%s\ngame=\n' "$1" >"$PGSHARE/system/frontend.state"; }
CNW='w1,w800,q'

# ------------------------------------------- the first start, the second
cn_fresh
cn_run cn1 "$CNW"
ck "no file yet: the games are counted first" cn_has cn1 'x7fe: game counts: counted'
ck "and written down after the first picture" test -s "$CNF"
ck "its first line has the version and the Hide switches" \
	test "$(head -1 "$CNF")" = 'x7-games 2 1 0'
ck "a line a system, the last one Ports, then end" \
	sh -c "test \$(grep -cv -e '^x7-games ' -e '^end\$' '$CNF') = \$((\$(grep -vc -e '^#' -e '^\$' '$PGROOT/usr/share/x7game/systems.txt') + 1)) &&
	       tail -2 '$CNF' | head -1 | grep -q '^ports 0 ' && test \"\$(tail -1 '$CNF')\" = end"
ck "with the counts" sh -c "grep -q '^snes 3 3 ' '$CNF' && grep -q '^psx 1 1 ' '$CNF' && grep -q '^nes 0 0 ' '$CNF'"
cp "$CNF" "$FE/cn.first"
cn_run cn2 "$CNW"
ck "the second start has them from there" cn_has cn2 'x7fe: game counts: from the last time'
ck "the same systems as counted" test \
	"$(grep 'x7fe: systems:' "$LOG/cn1.err")" = "$(grep 'x7fe: systems:' "$LOG/cn2.err")"
ck "the card is looked at after the first picture" \
	cn_order cn2 'x7fe: systems:' 'game counts looked at again'
ck "nothing changed: nothing is taken, the file stays" \
	sh -c "! grep -q 'game count ' '$LOG/cn2.err' && cmp -s '$CNF' '$FE/cn.first'"

# ------------------------------------------------- the card changed since
# (fbneo, the third of three, is remembered: psx before it goes, gb comes)
cn_remember fbneo
echo 4 >"$CNR/snes/kirby.smc"
rm -rf "$CNR/psx/Chrono Cross"
mkdir -p "$CNR/gb" && echo t >"$CNR/gb/tetris.gb"
cn_run cn3 "w1,scn3-old,w800,scn3-new,q"
ck "the first picture has the old counts" sh -c "grep 'x7fe: systems: 3 of ' '$LOG/cn3.err' | grep -q ' snes=3 .*psx=1 '"
ck "a changed number is put right" cn_has cn3 'game count snes 3 -> 4'
ck "a first game brings its system, a last one takes it" \
	sh -c "grep -q 'game count gb 0 -> 1' '$LOG/cn3.err' && grep -q 'game count psx 1 -> 0' '$LOG/cn3.err'"
ck "Home stays on its system" cn_has cn3 'x7fe: systems changed: 3 shown, on fbneo'
ck "the file says so" sh -c "grep -q '^snes 4 4 ' '$CNF' && grep -q '^psx 0 ' '$CNF' && grep -q '^gb 1 1 ' '$CNF'"
cn_run cn3b "$CNW"
ck "and the next start has it right at once" \
	sh -c "grep 'x7fe: systems: 3 of ' '$LOG/cn3b.err' | grep -q ' snes=4 gb=1 ' && ! grep -q 'game count ' '$LOG/cn3b.err'"
# the system Home stands on is the one that goes: the next one is there
cn_remember gb
rm "$CNR/gb/tetris.gb"
cn_run cn4 "$CNW"
ck "Home's own system goes: the one in its place" cn_has cn4 'x7fe: systems changed: 2 shown, on fbneo'
# the last one goes, and the first one comes
rm -rf "$CNR"/*
mkdir -p "$CNR/snes"
cn_run cn5 "w1,w800,scn5-empty,q"
ck "no game at all any more: the page that says so" \
	cn_has cn5 'x7fe: systems changed: 0 shown, on -'
echo 1 >"$CNR/snes/mario.smc"
cn_run cn6 "w1,w800,w800,A,w800,q"
ck "the first game on the empty page: Home, and it opens" \
	cn_order cn6 'systems changed: 1 shown, on snes' 'x7fe: view open snes .* n=1'

# ------------------------------------------------- not while a page is up
cn_fresh
cn_run cn7a "$CNW"
echo 4 >"$CNR/snes/kirby.smc"
mkdir -p "$CNR/gb" && echo t >"$CNR/gb/tetris.gb"
cn_run cn7 "w1,A,w1500,A,w6000,B,w2000,B,w2000,q"
ck "a system opened first: its list is the card's" cn_has cn7 'x7fe: view open snes "" sel=0 n=4'
ck "its number is taken there" cn_has cn7 'game count snes 3 -> 4'
ck "a new system waits until Home is back" \
	cn_order cn7 'x7fe: launching|launching ' 'x7fe: systems changed: 4 shown'
ck "(it was found before the game)" \
	sh -c "awk '/looked at again/ { l = NR } /launching / { g = NR } END { exit !(l && g && l < g) }' '$LOG/cn7.err'"

# ------------------------------------------------------ the names, the list
cn_fresh
cn_run cn8a "$CNW"
mv "$CNR/snes/mario.smc" "$CNR/snes/mario.srm"
echo 4 >"$CNR/snes/kirby.smc"
cn_run cn8 "$CNW"
ck "one game for another: the same number, the file knows the new names" \
	sh -c "grep -q 'game count snes 3 -> 3' '$LOG/cn8.err' && grep -q '^snes 3 3 ' '$CNF' && ! grep -qxF '$(grep '^snes ' "$FE/cn.first")' '$CNF'"
cat >"$CNR/snes/gamelist.xml" <<'EOF'
<gameList><game><path>./kirby.smc</path><name>Kirby</name><hidden>true</hidden></game></gameList>
EOF
cn_run cn9 "$CNW"
ck "a gamelist that hides one: the number follows" cn_has cn9 'game count snes 3 -> 2'
ck "the file has the files and the shown games" sh -c "grep -q '^snes 2 3 ' '$CNF'"

# --------------------------------------------------- a file that is no good
cn_bad() {	# cn_bad <tag> <what>
	cn_run "$1" "$CNW"
	ck "$2: the games are counted" cn_has "$1" 'x7fe: game counts: counted'
	ck "$2: and the file is right again" cmp -s "$CNF" "$FE/cn.first"
}
cn_fresh
cp -a "$CNR" "$FE/cn.roms" 2>/dev/null
cn_run cn10 "$CNW"; cp "$CNF" "$FE/cn.first"
sed -i '$d' "$CNF"; cn_bad cn11 "cut short"
sed -i '/^snes /d' "$CNF"; cn_bad cn12 "without a system"
sed -i '/^ports /d' "$CNF"; cn_bad cn13 "without Ports"
sed -i '1s/.*/x7-games 3 1 0/' "$CNF"; cn_bad cn14 "another version"
sed -i 's/^snes 3 /snes -3 /' "$CNF"; cn_bad cn15 "a number below 0"
sed -i 's/^snes 3 /snes 99999999 /' "$CNF"; cn_bad cn16 "a number too big"
head -c 5000 /dev/urandom >"$CNF"; cn_bad cn17 "garbage"
: >"$CNF"; cn_bad cn18 "empty"
h=$(head -1 "$CNF")
{ echo "$h"; for i in $(seq 300); do echo "s$i 1 1 0 0 0"; done; echo end; } >"$CNF"
cn_bad cn19 "too many systems"
# (as many as there can be, with Ports)
cp "$PGROOT/usr/share/x7game/systems.txt" "$FE/cn.systems"
e=$(awk '$1 == "snes" { print $2 }' "$FE/cn.systems")
for i in $(seq 95); do echo "s$i $e System $i"; done >"$PGROOT/usr/share/x7game/systems.txt"
mkdir -p "$CNR/s95" && echo 1 >"$CNR/s95/mario.smc"
cn_run cn19a "$CNW"
ck "95 systems and Ports: all in the file" test "$(grep -c ' ' "$CNF")" = 97
cn_run cn19b "$CNW"
ck "and it is used" \
	sh -c "grep -q 'game counts: from the last time' '$LOG/cn19b.err' && grep -q 'x7fe: systems: .* s95=1(' '$LOG/cn19b.err'"
rm -rf "$CNR/s95" "$CNF"
cp "$FE/cn.systems" "$PGROOT/usr/share/x7game/systems.txt"
rm "$CNF"; mkdir "$CNF"
cn_run cn20 "$CNW"
ck "a folder in its place: the menu goes on, and says so" \
	cn_has cn20 'the game counts could not be kept'
rmdir "$CNF"

# ----------------------------------------- the Hide switches, a delete
printf 'hide_nongames=0\n' >>"$PGSHARE/system/x7-settings.cfg"
cp "$FE/cn.first" "$CNF"
cn_run cn21 "$CNW"
ck "another Hide switch: the games are counted" cn_has cn21 'x7fe: game counts: counted'
ck "and the file names it" test "$(head -1 "$CNF")" = 'x7-games 2 0 0'
cn_fresh
cn_run cn22a "$CNW"
cn_run cn22 "w1,A,w800,X,w300,D,D,D,D,D,A,w300,R,A,w1500,q"
ck "a delete: the file has the new number" \
	sh -c "test ! -e '$CNR/snes/mario.smc' && grep -q '^snes 2 2 ' '$CNF'"

# --------------------------------------------- child mode, a safe start
cn_fresh
cn_run cn23a "$CNW"; cp "$CNF" "$FE/cn.first"
echo 4 >"$CNR/snes/kirby.smc"
cn_run cn23 "$CNW" X7FE_SAFE=1
ck "a safe start counts, and leaves the file alone" \
	sh -c "! grep -q 'game counts' '$LOG/cn23.err' && grep -q ' snes=4 ' '$LOG/cn23.err' && cmp -s '$CNF' '$FE/cn.first'"
mkdir -p "$FE/cnsec"
# (its PIN lines only have to be whole: no PIN is asked for here)
printf '%s\n' version=1 pin_len=4 pin_iters=1 "pin_salt=$(printf '%032d' 0)" \
	"pin_hash=$(printf '%064d' 0)" child=1 boot_lock=0 mode=block \
	block_game=snes/mario.smc >"$FE/cnsec/security"
cn_run cn24 "$CNW" X7FE_SEC_DIR="$FE/cnsec"
ck "child mode counts what it shows" sh -c "grep 'x7fe: systems:' '$LOG/cn24.err' | grep -q ' snes=3 '"
ck "and leaves the file alone" sh -c "! grep -q 'game counts [kl]' '$LOG/cn24.err' && cmp -s '$CNF' '$FE/cn.first'"

# ---------------------------------------- the process ends when it has to
cn_left() { pgrep -f "^$BIN" >/dev/null; }	# (this run's own binary)
cn_fresh
cn_run cn25a "$CNW"
t0=$SECONDS
cn_run cn25 "w1,w800,A,w800,A,w4000,w2000,B,w800,q" X7FE_COUNTS=slow
ck "a game started while the card is looked at: it starts at once" \
	cn_order cn25 'game counts looked at again' 'launching '
ck "the look starts over after it" \
	sh -c "awk '/launching / { g = 1 } g && /looked at again/ { x = 1 } END { exit !x }' '$LOG/cn25.err'"
ck "the menu leaves, and it is gone too (within $((SECONDS - t0)) s)" \
	sh -c "test $((SECONDS - t0)) -lt 40"
sleep 0.3
ck "no process is left" sh -c "! pgrep -f '^$BIN\$' >/dev/null"
# A system the PC added, a game of it while the rest is still counted, and the
# power goes in the game: the next start goes back into it by the file. (The
# count hangs in Ports here, the last one, as on a card that stalls)
cn_fresh
cn_run cn26a "$CNW"
sed -i 's/^ports 0 /ports 1 /' "$CNF"
mkdir -p "$PGROOT/usr/bin"
printf '#!/bin/sh\nexec sleep 47.3\n' >"$PGROOT/usr/bin/x7-portcfg"
chmod 755 "$PGROOT/usr/bin/x7-portcfg"
mkdir -p "$CNR/gb" "$CNR/ports/p1" && echo t >"$CNR/gb/tetris.gb"
rm -f "$FE/cn.atgame" "$FE/cn.left"
cn_run cn26 "w1,w800,w800,R,w800,A,w1200,A,w4000,w2000,q" X7FE_COUNTS=first \
	X7FE_FAKE_GAME="cp '$CNF' '$FE/cn.atgame'; pgrep -f 'slee[p] 47.3' >'$FE/cn.left'; exit 0"
ck "a new system's game starts while the count goes on" \
	cn_order cn26 'game count gb 0 -> 1' 'launching .*tetris'
ck "the file has that system while the game runs" grep -q '^gb 1 1 ' "$FE/cn.atgame"
ck "x7-portcfg has ended with the count" sh -c "test -f '$FE/cn.left' && ! test -s '$FE/cn.left'"
pkill -f 'slee[p] 47.3'
cn_run cn27 "w1,q"
ck "and the next start shows it at once" \
	sh -c "grep -q 'game counts: from the last time' '$LOG/cn27.err' && grep 'x7fe: systems: ' '$LOG/cn27.err' | head -1 | grep -q ' gb=1 '"
# who goes straight into the last game at every start never sees Home
cn_fresh
cn_run cn28 "q"
ck "a start that ends before anything was looked at leaves the file" \
	sh -c "grep -q 'game counts: counted' '$LOG/cn28.err' && ! grep -q 'game counts kept' '$LOG/cn28.err' && test \"\$(tail -1 '$CNF')\" = end"
# no file, and X7DATA was not closed cleanly: the count waits for the answer,
# and the question must not stay up as if it hung
cn_fresh
: >"$PGROOT/run/x7-data.dirty"
rm -f "$OUT/loading.ppm"
cn_run cn29 "w300,sCN-ask,B,w300,q"
ck "the question about X7DATA is answered: the loading line, then the count" \
	sh -c "awk '/snapshot loading / { l = NR } /game counts: counted/ { c = NR } END { exit !(l && c > l) }' '$LOG/cn29.err' &&
	       cmp -s '$OUT/loading.ppm' '$OUT/boot.ppm' && ! cmp -s '$OUT/loading.ppm' '$OUT/CN-ask.ppm'"

# The process wrote its file and the menu cannot read it back (the card, or no
# memory): it looks again after 5 s, three times in a row at most, and saves
# nothing over that file, which is newer than what it shows
cn_lost() { grep -c 'could not be read back' "$LOG/$1.err"; }
cn_looks() { grep -c 'game counts looked at again' "$LOG/$1.err"; }
cn_fresh
cn_run cn30a "$CNW"
echo 4 >"$CNR/snes/kirby.smc"
cn_run cn30 "w1,w800,w3000,scn30-wait,w3000,q" X7FE_COUNTS=lost1
ck "the process's file cannot be read back: a second look" \
	test "$(cn_lost cn30) $(cn_looks cn30)" = "1 2"
ck "...some seconds later, and then the new number is there" \
	cn_order cn30 'snapshot cn30-wait' 'game counts from the process'
cn_fresh
cn_run cn31a "$CNW"
echo 4 >"$CNR/snes/kirby.smc"
cn_run cn31 "w1,w800,w30000,A,w900,A,w4000,w2000,q" X7FE_COUNTS=lost9 \
	X7FE_FAKE_GAME="cp '$CNF' '$FE/cn.lost'; exit 0"
ck "never: three looks, then none in this session" \
	test "$(cn_lost cn31) $(cn_looks cn31)" = "3 3"
ck "...Home keeps its numbers, and the process's file stays (a game was started, too)" \
	sh -c "! grep -q 'game counts from the process' '$LOG/cn31.err' && grep -q 'launching ' '$LOG/cn31.err' && grep -q '^snes 4 4 ' '$FE/cn.lost' && cmp -s '$CNF' '$FE/cn.lost'"

if [ -n "${CN_ALONE:-}" ]; then
	echo
	if [ "$fail" -eq 0 ]; then echo "== counts: PASS =="; else echo "== counts: FAIL =="; fi
	exit "$fail"
fi

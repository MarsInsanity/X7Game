#!/bin/bash
# emus - more emulators and more systems, each tree with a systems.txt of
# its own:
#   - 100 systems and Ports: 95 and Ports, the rest named on stderr;
#   - the options panel with 1, 2 and 8 emulators (a ninth is named on
#     stderr), and the files only some emulators run: .neo beside .zip,
#     .crt beside .d64; a saved choice that cannot run the file, or is not
#     installed; what the launch starts;
#   - what is a game in pocketstation, scummvm, openbor, dos and j2me, what
#     their Delete takes, and that another system lists those files as before.
# Snapshots EM-*. Sourced by pages.sh after the other scenarios, or run alone.
if [ -z "${PGDIR:-}" ] || ! type run >/dev/null 2>&1; then
	PGDIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
	. "$PGDIR/common.sh"
	mkdir -p "$OUT" "$LOG"
	build_asan
	EM_ALONE=1
fi
EMNOW='2026-03-04 10:11:12'
EMBASE=$FE/embase
EMCFG=share/system/x7-settings.cfg
EMGCFG=share/system/frontend-games.cfg
EMTXT=usr/share/x7game/systems.txt
. "$PGDIR/portsfix.sh"

em_fresh() {
	rm -rf "$PGROOT" "$PGSHARE"
	cp -a "$EMBASE" "$PGROOT"
	if [ "${PG_SEPARATE:-1}" = 1 ]; then
		mv "$PGROOT/share" "$PGSHARE" && ln -s "$PGSHARE" "$PGROOT/share"
	fi
	mkdir -p "$PGROOT/run"
}
em_cfg() { printf '%s\n' "$@" >>"$PGROOT/$EMCFG"; }
# em_choice <system> <entry> <core>: a saved emulator choice (* the system's)
em_choice() { printf '%s\t%s\temulator\t%s\n' "$@" >>"$PGROOT/$EMGCFG"; }
em_run() {
	local tag=$1 toks=$2
	shift 2
	run "$tag" "$PGROOT" "$toks" X7FE_NOW="$EMNOW" "$@"
}
# em_tree: an empty tree with the lines of stdin as its systems.txt
em_tree() {
	rm -rf "$EMBASE"
	mktree "$EMBASE"
	chmod -R u+w "$EMBASE"
	rm -rf "$EMBASE/share/roms"
	mkdir -p "$EMBASE/share/roms"
	cat >"$EMBASE/$EMTXT"
	printf 'reduce_motion=1\n' >>"$EMBASE/$EMCFG"
}
# em_files <system> <path>...: a small file each
em_files() {
	local d=$EMBASE/share/roms/$1 f
	shift
	for f in "$@"; do
		mkdir -p "$(dirname "$d/$f")"
		printf 'x' >"$d/$f"
	done
}
em_rs() { local i s=; for ((i = 0; i < $1; i++)); do s+="R,w200,"; done; printf %s "$s"; }
em_ds() { local i s=; for ((i = 0; i < $1; i++)); do s+="D,w120,"; done; printf %s "$s"; }
# from Home: the n-th system's games
em_open() { printf 'w300,%sA,w900' "$(em_rs $(($1 - 1)))"; }
em_has() { grep -qF -- "$2" "$LOG/$1.err"; }
em_count() { grep -cF -- "$2" "$LOG/$1.err"; }
# the games of a system's list, sorted, one space between
em_list() {
	grep "^x7fe: list $2:" "$LOG/$1.err" | tail -1 | grep -o '\[[^]]*\]' |
		tr -d '[]' | LC_ALL=C sort | tr '\n' ' ' | sed 's/ $//'
}
em_emus() { grep '^x7fe: emulators: ' "$LOG/$1.err" | sed -n "${2:-1}p" | sed 's/^x7fe: emulators: //'; }
em_rows() { grep '^x7fe: options:' "$LOG/$1.err" | sed -n "${2:-1}p"; }
# em_row <tag> <label start>: the row's place in the options panel, from 0
em_row() {
	em_rows "$1" | grep -o '\[[^]]*\]' | grep -n -F "[$2" | head -1 |
		cut -d: -f1 | awk '{ print $1 - 1 }'
}
em_eq() {	# em_eq <msg> <got> <wanted>
	if [ "$2" = "$3" ]; then
		echo "ok: $1"
	else
		echo "FAIL: $1: got <$2>, wanted <$3>"
		fail=1
	fi
}

echo "== EM1: 100 systems and Ports =="
for i in $(seq 1 100); do
	printf 's%03d gambatte Name %03d\n' "$i" "$i"
done | em_tree
for i in $(seq 1 100); do
	em_files "$(printf 's%03d' "$i")" "$(printf 'g%03d.gb' "$i")"
done
if ports_fixture "$EMBASE" small >"$LOG/em-ports.log" 2>&1; then
	em_fresh
	# Home wraps: one to the left of the first is the last, Ports
	em_run em_last "w300,L,w300,sEM-100-ports,A,w900,q"
	em_fresh
	em_run em_95 "w300,L,w300,L,w300,A,w900,q"
	em_eq "five systems are left out, each named" \
		"$(em_count em_last 'left out, more than 95 systems')" 5
	ck "the first one left out is s096" em_has em_last \
		'x7fe: games: s096: left out, more than 95 systems'
	ck "Ports is there, the 96th, after them" em_has em_last \
		'x7fe: home -1: target -1, system 95 of 96'
	em_eq "the last listed system before Ports is the 95th" \
		"$(em_list em_95 s095)" g095
	# Customization's and Security's pages have a row for every system
	em_fresh
	em_run em_c "w300,R1,w600,R1,w800,q"
	k=$(grep '^x7fe: page ' "$LOG/em_c.err" | sed -n 1p | grep -o '\[[^]]*\]' |
		grep -n -x -F '[Customization]' | cut -d: -f1)
	em_fresh
	em_run em_c2 "w300,R1,w600,R1,w800,$(em_ds $((k - 1)))A,w800,q"
	k2=$(grep '^x7fe: page ' "$LOG/em_c2.err" | sed -n 2p | grep -o '\[[^]]*\]' |
		grep -n -x -F '[Cartridge Colors]' | head -1 | cut -d: -f1)
	em_fresh
	em_run em_c3p "w300,R1,w600,R1,w800,$(em_ds $((k - 1)))A,w800,$(em_ds $((${k2:-1} - 1)))A,w800,q"
	k3=$(grep '^x7fe: page ' "$LOG/em_c3p.err" | sed -n 3p | grep -o '\[[^]]*\]' |
		grep -n -x -F '[Systems]' | head -1 | cut -d: -f1)
	em_fresh
	em_run em_c3 "w300,R1,w600,R1,w800,$(em_ds $((k - 1)))A,w800,$(em_ds $((${k2:-1} - 1)))A,w800,$(em_ds $((${k3:-1} - 1)))A,w800,sEM-100-custom,q"
	em_eq "Customization's Systems page names all 95" \
		"$(grep '^x7fe: page ' "$LOG/em_c3.err" | sed -n 4p |
		   grep -o '\[Name [0-9]*\]' | wc -l)" 95
else
	echo "FAIL: EM1: the fake ports"; cat "$LOG/em-ports.log"; fail=1
fi

echo "== EM2: one, two and eight emulators =="
em_tree <<'EOF'
nes    fceumm   Nintendo
gb     gambatte,gearboy   Game Boy
snes   snes9x2005,snes9x2005_plus,snes9x2002,snes9x2010,mgba,gpsp,nestopia,newcore,gambatte   Super Nintendo
neogeo fbalpha2012_neogeo,geolith   Neo Geo
c64    frodo,vice_x64   Commodore 64
mame   fbalpha2012_cps1,mame2000   Arcade
EOF
em_files nes one.nes
em_files gb two.gb
em_files snes eight.smc
em_files neogeo mslug.zip metal.neo
em_files c64 a.d64 b.crt
em_files mame captcommu.zip ffight.zip
# what was started, as core|file, one space between
em_args() {
	sed -n 's,^x7fe: t=[0-9]* ms: launching .*/\(.*\) on \(.*\) (headless)$,\2|\1,p' \
		"$LOG/$1.err" | tr '\n' ' ' | sed 's/ $//'
}

em_fresh
em_run em_1 "$(em_open 1),X,w400,sEM-panel-one,q"
em_eq "one emulator: no choice" "$(em_emus em_1)" \
	"1 of 1: fceumm, starts fceumm"
ck "one emulator: no Emulator row" test -z "$(em_row em_1 'Emulator:')"

em_fresh
em_run em_2 "$(em_open 2),X,w400,sEM-panel-two,R,w300,R,w300,q"
em_eq "two emulators: both offered" "$(em_emus em_2)" \
	"2 of 2: gambatte gearboy, starts gambatte"
ck "two emulators: the system default names the one that starts" \
	em_has em_2 '[Emulator: < System default (Gambatte) >]'
em_eq "two presses right: the second one saved for the game" \
	"$(cut -f1,2,4 "$PGROOT/$EMGCFG" | tr '\t' ' ')" \
	"gb two.gb gearboy"

em_fresh
em_run em_8 "$(em_open 3),X,w400,sEM-panel-eight,L,w300,sEM-panel-eight-last,q"
em_eq "eight emulators are offered" "$(em_emus em_8)" \
	"8 of 8: snes9x2005 snes9x2005_plus snes9x2002 snes9x2010 mgba gpsp nestopia newcore, starts snes9x2005"
ck "the ninth is named" em_has em_8 \
	'x7fe: games: snes: emulator gambatte left out, more than 8'
em_eq "left from the system default is the eighth" \
	"$(cut -f4 "$PGROOT/$EMGCFG")" newcore
em_fresh
em_choice snes eight.smc newcore
em_run em_8n "$(em_open 3),X,w400,sEM-panel-unknown,q"
ck "a core the table does not have shows its own name" \
	em_has em_8n '[Emulator: < RetroArch: newcore >]'

echo "== EM3: files only some emulators run =="
# the list: metal (.neo), mslug (.zip: "Metal Slug" by the arcade names)
em_fresh
em_choice neogeo '*' fbalpha2012_neogeo
em_run em_neo "$(em_open 4),X,w400,sEM-panel-neo,B,w300,A,w3000,w3000,q"
em_neo1=$(em_emus em_neo)
em_neofirst=$(em_args em_neo)
em_fresh
em_choice neogeo '*' geolith
em_run em_zip "$(em_open 4),R,w300,X,w400,B,w300,A,w3000,w3000,q"
# which of the two the list shows first is by name: read it from the run
case $em_neofirst in
*'|metal.neo')
	em_eq ".neo: only Geolith, whatever the system's default" "$em_neo1" \
		"1 of 2: geolith, starts geolith"
	em_eq ".neo starts in Geolith" "$em_neofirst" "geolith|metal.neo"
	em_eq ".zip: only FB Alpha, whatever the system's default" \
		"$(em_emus em_zip)" \
		"1 of 2: fbalpha2012_neogeo, starts fbalpha2012_neogeo"
	em_eq ".zip starts in FB Alpha" "$(em_args em_zip)" \
		"fbalpha2012_neogeo|mslug.zip" ;;
*'|mslug.zip')
	em_eq ".zip: only FB Alpha, whatever the system's default" "$em_neo1" \
		"1 of 2: fbalpha2012_neogeo, starts fbalpha2012_neogeo"
	em_eq ".zip starts in FB Alpha" "$em_neofirst" \
		"fbalpha2012_neogeo|mslug.zip"
	em_eq ".neo: only Geolith, whatever the system's default" \
		"$(em_emus em_zip)" "1 of 2: geolith, starts geolith"
	em_eq ".neo starts in Geolith" "$(em_args em_zip)" "geolith|metal.neo" ;;
*)
	echo "FAIL: EM3: nothing started in neogeo: <$em_neofirst>"; fail=1 ;;
esac
# the system's panel on Home still offers both
em_fresh
em_run em_neoh "w300,$(em_rs 3)X,w400,q"
em_eq "the system's panel lists all" "$(em_emus em_neoh)" \
	"2 of 2: fbalpha2012_neogeo geolith, starts -"
# the game's own choice: kept when it runs the file, else left out
em_fresh
em_choice neogeo metal.neo fbalpha2012_neogeo
em_choice neogeo mslug.zip geolith
em_run em_own "$(em_open 4),A,w3000,w3000,R,w300,A,w3000,w3000,q"
em_eq "a saved choice that cannot run the file is not used" \
	"$(em_args em_own | tr ' ' '\n' | LC_ALL=C sort | tr '\n' ' ' | sed 's/ $//')" \
	"fbalpha2012_neogeo|mslug.zip geolith|metal.neo"
# .d64 runs in both, .crt not in Frodo
em_fresh
em_choice c64 '*' frodo
em_run em_crt "$(em_open 5),R,w300,X,w400,B,w300,A,w3000,w3000,q"
em_eq ".crt: not Frodo, though it is the system's default" "$(em_emus em_crt)" \
	"1 of 2: vice_x64, starts vice_x64"
em_eq ".crt starts in VICE" "$(em_args em_crt)" "vice_x64|b.crt"
em_fresh
em_choice c64 a.d64 vice_x64
em_run em_d64 "$(em_open 5),X,w400,B,w300,A,w3000,w3000,q"
em_eq ".d64: both, the game's own choice starts" "$(em_emus em_d64)" \
	"2 of 2: frodo vice_x64, starts vice_x64"
em_eq ".d64 starts in the chosen one" "$(em_args em_d64)" "vice_x64|a.d64"
em_fresh
em_choice c64 '*' vice_x64
em_choice c64 a.d64 gone_core
em_run em_gone "$(em_open 5),A,w3000,w3000,q"
em_eq "a saved choice that is not installed: the first that runs the file" \
	"$(em_args em_gone)" "frodo|a.d64"

# an arcade set both cores know (Final Fight, the second of the list): the
# first listed one, or the system's default. MAME 2000 does not know the
# other (Captain Commando, USA)
em_fresh
em_run em_arc "$(em_open 6),R,w300,A,w3000,w3000,q"
em_eq "an arcade set two emulators know: the first listed" \
	"$(em_args em_arc)" "fbalpha2012_cps1|ffight.zip"
em_fresh
em_choice mame '*' mame2000
em_run em_arcd "$(em_open 6),R,w300,A,w3000,w3000,q"
em_eq "or the system's default, when it knows the set" \
	"$(em_args em_arcd)" "mame2000|ffight.zip"
em_fresh
em_choice mame '*' mame2000
em_run em_arcn "$(em_open 6),A,w3000,w3000,q"
em_eq "and not when it does not" \
	"$(em_args em_arcn)" "fbalpha2012_cps1|captcommu.zip"
# a set of another MAME version: MAME 2000 ends with an error, and the
# message says what it needs. Another emulator's error stays the plain one
em_toast() { sed -n 's/^x7fe: toast //p' "$LOG/$1.err" | head -1; }
em_fresh
em_choice mame '*' mame2000
em_run em_arcf "$(em_open 6),R,w300,A,w3000,w3000,q" X7FE_FAKE_GAME="exit 1"
em_eq "MAME 2000 cannot use the files" "$(em_toast em_arcf)" \
	"MAME 2000 could not start this game. It needs the romset of MAME 0.37b5."
em_fresh
em_run em_arcg "$(em_open 6),A,w3000,w3000,q" X7FE_FAKE_GAME="exit 1"
em_eq "FB Alpha cannot, and MAME 2000 does not know the set" \
	"$(em_args em_arcg): $(em_toast em_arcg)" \
	"fbalpha2012_cps1|captcommu.zip: The emulator stopped with error 1. Log: /share/system/logs/last-game.log"
# FB Alpha gives the set up, MAME 2000 knows it: it starts at once, and by
# itself from then on. ($1 is x7-launch's emulator)
em_mame='case "$1" in fbalpha*) exit 1;; esac'
em_fresh
em_run em_arch "$(em_open 6),R,w300,A,w3000,w3000,w3000,A,w3000,w3000,q" \
	X7FE_FAKE_GAME="$em_mame"
em_eq "FB Alpha cannot: MAME 2000, at once and from then on" \
	"$(em_args em_arch)" \
	"fbalpha2012_cps1|ffight.zip mame2000|ffight.zip mame2000|ffight.zip"
em_eq "without a message" "$(em_toast em_arch)" ""
em_fresh
em_run em_arci "$(em_open 6),R,w300,A,w3000,w3000,w3000,q" X7FE_FAKE_GAME="exit 1"
em_eq "neither can: one try each, and MAME's message" \
	"$(em_args em_arci): $(em_toast em_arci)" \
	"fbalpha2012_cps1|ffight.zip mame2000|ffight.zip: MAME 2000 could not start this game. It needs the romset of MAME 0.37b5."
em_eq "nothing is remembered then" \
	"$(grep mame2000 "$PGROOT/$EMGCFG" 2>/dev/null)" ""
# a crash, and a start that x7-launch refused, are no reason for another one
for em_end in 'kill -SEGV $$' 'exit 3' 'exit 5'; do
	em_fresh
	em_run em_arcj "$(em_open 6),R,w300,A,w3000,w3000,q" X7FE_FAKE_GAME="$em_end"
	em_eq "no second emulator after: $em_end" "$(em_args em_arcj)" \
		"fbalpha2012_cps1|ffight.zip"
done
# Beetle Lynx needs the boot ROM that Handy, the first one, does without
em_tree <<'EOF'
lynx handy,mednafen_lynx Lynx
EOF
em_files lynx game.lnx
em_fresh
em_choice lynx '*' mednafen_lynx
em_run em_lyb "$(em_open 1),A,w3000,w3000,q" X7FE_FAKE_GAME="exit 1"
em_eq "Beetle Lynx gave up: the BIOS message" \
	"$(em_args em_lyb): $(em_toast em_lyb)" \
	"mednafen_lynx|game.lnx: This system needs a BIOS file; see Settings > System > BIOS Checklist."
em_fresh
em_run em_lyh "$(em_open 1),A,w3000,w3000,q" X7FE_FAKE_GAME="exit 1"
em_eq "Handy did: the plain one" "$(em_args em_lyh): $(em_toast em_lyh)" \
	"handy|game.lnx: The emulator stopped with error 1. Log: /share/system/logs/last-game.log"

echo "== EM4: what is a game =="
em_tree <<'EOF'
pocketstation pokket  PocketStation
scummvm       scummvm ScummVM
openbor       openbor OpenBOR
dos           dosbox_pure DOS
j2me          j2me    Java ME
gb            gambatte Game Boy
EOF
em_files pocketstation app.mcd other.mcs app.srm Cat/in.mcd Cat/keep.mcs
# ScummVM: a game's folder full of data (deeper than the lists go), a
# category of game folders, stray files
em_files scummvm Monkey/monkey.scummvm Monkey/MONKEY.000 Monkey/read.exe \
	Monkey/a/b/c/d/e/deep.dat LucasArts/Sam/sam.scummvm \
	LucasArts/Sam/SAM.000 LucasArts/Loom/loom.scummvm stray.zip
em_files openbor beat.pak pic.zip Folder/inside.pak Folder/notes.dat
em_files dos other.zip top.img cd.cue cd.bin cd2.cue cd2.img \
	Keen/KEEN.EXE Keen/SETUP.EXE Keen/KEEN.CFG Keen/DATA/LEVEL.DAT \
	floppy/disk1.img floppy/disk2.img data.dat
printf 'FILE "cd.bin" BINARY\n' >"$EMBASE/share/roms/dos/cd.cue"
printf 'FILE "cd2.img" BINARY\n' >"$EMBASE/share/roms/dos/cd2.cue"
em_files j2me a.jar a.jad b.jar c.jad Cat/d.jar Cat/d.jad Cat/e.jar
em_files gb disk1.img disk2.img g.jad g.jar setup.exe x.pak y.scummvm z.mcd

for i in 1 2 3 4 5 6; do
	em_fresh
	em_run em_l$i "$(em_open $i),sEM-list-$i,q"
done
em_eq "pocketstation: .mcd is a game, .srm is not" \
	"$(em_list em_l1 pocketstation)" "app in keep other"
em_eq "scummvm: the .scummvm files only, a game's folder is one game" \
	"$(em_list em_l2 scummvm)" "Loom Monkey Sam"
em_eq "openbor: .pak only" "$(em_list em_l3 openbor)" "Folder beat"
# a folder is a category like any other: its programs and images
em_eq "dos: DOSBox Pure's files; data and CD tracks are no games" \
	"$(em_list em_l4 dos)" \
	"KEEN SETUP cd cd2 disk1 disk2 other top"
em_eq "j2me: a .jar and its .jad are one game" "$(em_list em_l5 j2me)" \
	"a b c d e"
em_eq "another system lists them as before" "$(em_list em_l6 gb)" \
	"disk1 disk2 g g setup x y"

# Delete, from the game's options: <tag> <system> <presses to the game>
em_del() {
	local tag=$1 sysn=$2 walk=$3 n
	em_fresh
	em_run "${tag}_p" "$(em_open "$sysn"),${walk}X,w400,q"
	n=$(em_row "${tag}_p" 'Delete')
	em_fresh
	em_run "$tag" "$(em_open "$sysn"),${walk}X,w400,$(em_ds "${n:-0}")A,w400,sEM-$tag,R,w200,A,w900,q"
}
em_left() { (cd "$PGROOT/share/roms/$1/" && find . -type f ! -path './media/*' |
	sed 's,^\./,,' | grep -v gamelist | LC_ALL=C sort | tr '\n' ' ' | sed 's/ $//'); }

# the lists: folders first, then by name
em_del em_dmcd 1 'R,w300,'
em_eq "pocketstation: deleting the .mcd game takes it" \
	"$(em_left pocketstation)" "Cat/in.mcd Cat/keep.mcs app.srm other.mcs"
em_del em_dcat 1 'A,w900,'
em_eq "pocketstation: a .mcd game in a folder goes too" \
	"$(em_left pocketstation)" "Cat/keep.mcs app.mcd app.srm other.mcs"
em_del em_dscu 2 'R,w300,'
em_eq "scummvm: a game goes with all its data" "$(em_left scummvm)" \
	"LucasArts/Loom/loom.scummvm LucasArts/Sam/SAM.000 LucasArts/Sam/sam.scummvm stray.zip"
em_del em_dpak 3 ''
em_eq "openbor: a .pak alone is one file" "$(em_left openbor)" \
	"Folder/inside.pak Folder/notes.dat pic.zip"
em_del em_dpakf 3 'R,w300,'
em_eq "openbor: a folder with one .pak is one game, with its data" \
	"$(em_left openbor)" "beat.pak pic.zip"
em_del em_djar 5 'R,w300,'
em_eq "j2me: the .jad goes with its .jar" "$(em_left j2me)" \
	"Cat/d.jad Cat/d.jar Cat/e.jar b.jar c.jad"
em_del em_djarc 5 'A,w900,'
em_eq "j2me: the same in a folder of games" "$(em_left j2me)" \
	"Cat/e.jar a.jad a.jar b.jar c.jad"

if png_available; then
	python3 -B - "$OUT" "$SHOTS_WIN" <<'EOF'
import glob, os, sys
from PIL import Image
os.makedirs(sys.argv[2], exist_ok=True)
for p in glob.glob(os.path.join(sys.argv[1], "EM-*.ppm")):
    Image.open(p).save(os.path.join(sys.argv[2],
                       os.path.basename(p)[:-4] + ".png"))
EOF
fi
if [ "${EM_ALONE:-0}" = 1 ]; then
	echo "== overall: $([ "$fail" -eq 0 ] && echo PASS || echo FAIL) =="
	exit "$fail"
fi

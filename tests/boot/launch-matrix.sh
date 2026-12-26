# shellcheck shell=bash
# The launch matrix: everything x7-launch does for about a hundred kinds of
# start, against recorded golden files (launch-golden/). It is the net under
# changes that must change nothing (moving a part of x7-launch to a file of
# its own, a helper it shares): any difference in the program started, its
# arguments and environment, a file made, changed or removed, a message, an
# exit code or the order of writes fails, with a diff.
#
# Sourced by run-tests.sh, which gives it the fake console (new_env, stub,
# prep) and runs t_launchmatrix under each shell. To work on it alone:
#
#   X7BOOT_ONLY=t_launchmatrix tests/boot/run-tests.sh
#   X7_LAUNCH_GOLDEN=write X7BOOT_ONLY=t_launchmatrix tests/boot/run-tests.sh
#       writes the golden files again from the script as it is now (read the
#       git diff: each line is a change a player's console would see). Such a
#       run ends as failed: it compared nothing.
#
# A case is lm_case, what its card holds, and one or more lm_run (a second
# start sees what the first left). A case without a golden file fails, and so
# does a golden file without a case. x7-launch and every /usr/libexec file are
# put through prep() and lm_paths(), so a part moved to /usr/libexec needs
# nothing here.
#
# The programs around x7-launch are stand-ins with fixed answers: the
# emulators, x7-sandbox (each writes down how it was started), x7-arcadeset,
# x7-portcfg, pidof, date, sleep. x7-childmode is the real one. The RetroArch
# files and the ports table are small ones of this file's own, so that a new
# default there changes no golden file.

. "$HERE/standins.sh"
LM_GOLDEN=$HERE/launch-golden

# the paths prep() leaves alone; an x7-launch path still not under $T would
# reach this computer's own files (t_launchmatrix checks that none is left)
lm_paths() {	# lm_paths <file>
	perl -pi -e '
		BEGIN { $T = $ENV{T} }
		s{(?<![\w./-])/usr/share/}{$T/usrshare/}g;
		s{(?<![\w./-])/usr/lib/}{$T/usrlib/}g;
		s{(?<![\w./-])/usr/bin/}{$T/bin/}g;
		s{(?<![\w./-])/usr/libexec/}{$T/libexec/}g;
		# (BusyBox ash has a sleep of its own, before the stub on PATH)
		s{^(\s*)sleep (?=\d)}{$1$T/stub/sleep };
	' "$1"
}

lm_recorder() {	# lm_recorder <program>: writes down how it was started
	cat > "$T/bin/$1" <<EOF
#!/bin/sh
R=$T/lm.rec
# (\$(...), not a redirection: dash makes that in this shell, before the fork)
echo \$\$ > "\$R/pid"
printf '%s' "\$0" > "\$R/program"
: > "\$R/argv"
for a; do printf '%s\\0' "\$a" >> "\$R/argv"; done
for i in 0 1 2; do
	l=\$("$T/real/readlink" /proc/\$\$/fd/\$i)
	f=\$("$T/real/cat" /proc/\$\$/fdinfo/\$i)
	printf '%s' "\$l" > "\$R/fd\$i"
	printf '%s' "\$f" > "\$R/fdinfo\$i"
done
"$T/real/readlink" /proc/\$\$/cwd > "\$R/cwd"
umask > "\$R/umask"
"$T/real/cat" /proc/\$\$/environ > "\$R/environ"
exit "\$("$T/real/cat" "$T/exit.status" 2>/dev/null || echo 0)"
EOF
	chmod +x "$T/bin/$1"
}

lm_env() {
	new_env launchmatrix
	local f p
	export T
	cp "$HERE/launch-record.py" "$T/record.py"
	mkdir -p "$T/bin" "$T/usrlib/libretro" "$T/usrshare/bluemsx/Machines/MSX2" \
		"$T/usrshare/bluemsx/Databases" "$T/usrshare/x7game/apps" \
		"$T/usrshare/x7game/retroarch-overrides" "$T/ports"

	# x7-launch, and all it could read or run from /usr/libexec
	prep "$OVL/usr/bin/x7-launch" "$T/x7-launch"
	lm_paths "$T/x7-launch"
	for f in "$OVL"/usr/libexec/*; do
		p=$T/libexec/${f##*/}
		prep "$f" "$p"
		lm_paths "$p"
		# (one run as a program: with the shell under test as well)
		sed -i "1s|^#!/bin/sh|#!$SHC|" "$p"
		chmod +x "$p"
	done

	for p in retroarch pcsx4all x7-files x7-sandbox; do lm_recorder $p; done
	for p in snes9x2005 gpsp gambatte picodrive bluemsx mednafen_pce_fast pcsx_remipsed \
		fceumm quicknes nestopia snes9x2010 mgba mame2000 geolith gearboy \
		handy mednafen_lynx \
		fbalpha2012_cps1 fbalpha2012_cps2 fbalpha2012_neogeo; do
		: > "$T/usrlib/libretro/${p}_libretro.so"
	done
	echo machine > "$T/usrshare/bluemsx/Machines/MSX2/config.ini"
	echo database > "$T/usrshare/bluemsx/Databases/msxromdb.xml"
	: > "$T/usrshare/x7game/apps/files.app"
	printf 'MemTotal:         117000 kB\nMemFree:          80000 kB\nMemAvailable:     90000 kB\n' \
		> "$T/proc/meminfo"
	{
		echo '# the shipped defaults'
		echo 'input_player1_a_btn = "1"'
		echo 'input_exit_emulator_btn = "9"'
		echo 'video_scale_integer = "true"'
		echo 'video_smooth = "false"'
	} > "$T/usrshare/x7game/retroarch.cfg"
	{
		echo '# the fixed settings'
		echo 'savefile_directory = "/share/saves"'
		echo 'stdin_cmd_enable = "true"'
	} > "$T/usrshare/x7game/retroarch-fixed.cfg"
	echo 'core_option = "auto"' > "$T/usrshare/x7game/retroarch-core-options.cfg"
	echo 2 > "$T/usrshare/x7game/retroarch-defaults.version"
	echo 'video_scale_integer = "false"' > "$T/usrshare/x7game/retroarch-overrides/PCSX-ReMIPSed.cfg"
	mkdir -p "$T/usrshare/x7game/retroarch-remaps"
	echo 'input_player1_btn_select = "14"' > "$T/usrshare/x7game/retroarch-remaps/DOSBox-pure.rmp"
	cat > "$T/usrshare/x7game/ports.txt" <<'EOF'
# a comment, a blank line and another port's lines

other		args=-other
	# an indented comment
tabled		cwd=gamedata
tabled		home=home
tabled		mkdir=home/.local/share/x
tabled	env=DATA={port}/gamedata
tabled		env=SPACED=a b  c
tabled		private=maps
tabled		private=worlds
tabled		args=-b  *.dcb {port}/x
lr		private=data
lr		env=NOT=for a core
lr		args=-not -for -a -core
script.sh	env=NOT=for a script
EOF
	printf 'dos\t\tenv=DOS=1\r\ndos\t\targs=-dos\r\n' >> "$T/usrshare/x7game/ports.txt"

	stub date 'echo "(the date)"'
	stub pidof 'echo "pidof $*" >> "$EV"
for n; do test -e "$T/running.$n" && exit 0; done
exit 1'
	# sleep.ends: how many sleeps the memory still takes
	stub sleep 'echo "sleep $*" >> "$EV"
n=$(cat "$T/sleep.ends" 2>/dev/null) || exit 0
echo $((n - 1)) > "$T/sleep.ends"
test "$n" -gt 1 || echo released > "$T/run/x7-ram.state"'
	cat > "$T/bin/x7-arcadeset" <<EOF
#!/bin/sh
printf 'x7-arcadeset [%s] [%s]\n' "\$1" "\$2" >> "$EV"
case "\$1:\$2" in
sf2:*cps1*) echo fbalpha2012_cps1 ;;
xmvsf:*cps2*) echo fbalpha2012_cps2 ;;
mslug.v2:*neogeo*) echo fbalpha2012_neogeo ;;
sf2:*|xmvsf:*) echo "this set needs another arcade core"; exit 1 ;;
pacman:*) echo "no arcade core of this console runs this set"; exit 1 ;;
*) exit 2 ;;
esac
EOF
	# ports/<id> is what it says, ports/<id>.rc its exit status
	cat > "$T/bin/x7-portcfg" <<EOF
#!/bin/sh
echo "x7-portcfg \$*" >> "$EV"
"$T/real/cat" "$T/ports/\$3" 2>/dev/null
exit "\$("$T/real/cat" "$T/ports/\$3.rc" 2>/dev/null || echo 0)"
EOF
	chmod +x "$T/bin/x7-arcadeset" "$T/bin/x7-portcfg"

	# the card of a console in use: its folders, RetroArch's files as an
	# earlier start left them, a setting changed in its menu
	mkdir -p "$T/share"/{saves,screenshots,bios,cheats,apps} "$T/share/system/logs" \
		"$T/share/system/retroarch"/{cache,logs,remaps/DOSBox-pure,playlists,PCSX-ReMIPSed}
	{
		echo 'audio_latency = "99"'
		echo 'input_exit_emulator_btn = "9"'
		echo 'input_player1_a_btn = "7"'
		echo 'savefile_directory = "/elsewhere"'
		echo 'video_vsync = "true"'
	} > "$T/share/system/retroarch/retroarch.cfg"
	echo 'core_option = "mine"' > "$T/share/system/retroarch/retroarch-core-options.cfg"
	echo 2 > "$T/share/system/retroarch/defaults.version"
	rm -rf "$T/tmp" "$T/card"
	mkdir -p "$T/tmp" "$T/card"
	cp -a "$T/run" "$T/share" "$T/boot" "$T/tmp" "$T/usrshare" "$T/usrlib" "$T/libexec" "$T/card/"
	SH_=$T/share
	RUN_=$T/run
	SEC_=$T/boot/x7game/security
	RA_=$T/share/system/retroarch
}

# lm_case <name> <what it is>: the console as lm_env made it. "lm_case -e":
# the shells' echo differs here ("\n" in a text), so there are two golden
# files, NAME.txt for the console's BusyBox (echo leaves it alone) and
# NAME.echo-escapes.txt
lm_case() {
	local suffix=
	lm_end
	if [ "$1" = -e ]; then
		shift
		# shellcheck disable=SC2016
		[ "$($SHC -c 'echo "a\tb"')" = 'a\tb' ] || suffix=.echo-escapes
	fi
	LM_NAME=$1$suffix
	LM_TITLE=$2
	LM_N=0
	LM_SEEN="$LM_SEEN $LM_NAME"
	LM_CASES=$((LM_CASES + 1))
	rm -rf "$T/run" "$T/share" "$T/boot" "$T/tmp" "$T/usrshare" "$T/usrlib" "$T/libexec" \
		"$T"/running.* "$T/ro.share" "$T/sleep.ends" "$T/exit.status" "$T/ports"
	cp -a "$T/card/." "$T/"
	mkdir "$T/ports"
	printf '%s\n' "$T/boot" "$T/share" > "$T/mounted"
	printf '# %s: %s\n' "$LM_NAME" "$LM_TITLE" > "$T/got"
}

lm_run() {	# lm_run [-e NAME=VALUE]... <x7-launch arguments>
	local e=(-e X7_EXTERNAL_MENU=1)
	while [ "${1:-}" = -e ]; do
		e+=(-e "$2")
		shift 2
	done
	LM_N=$((LM_N + 1))
	LM_RUNS=$((LM_RUNS + 1))
	# shellcheck disable=SC2086
	python3 -I -S "$T/record.py" run "$T" "$T/got" "$LM_N" "${e[@]}" -- $SHC -- \
		"$T/x7-launch" "$@" || echo "launch-record.py failed" >> "$T/got"
}

lm_end() {	# the case's result against its golden file
	[ -n "$LM_NAME" ] || return 0
	local g=$LM_GOLDEN/$LM_NAME.txt name="LAUNCH $LM_NAME: $LM_TITLE"
	if [ "${X7_LAUNCH_GOLDEN:-}" = write ] && ! [ -e "$WORK/lm.written.$LM_NAME" ]; then
		# (once: the next shells are compared with the first one's)
		mkdir -p "$LM_GOLDEN"
		cp "$T/got" "$g"
		: > "$WORK/lm.written.$LM_NAME"
		echo "wrote [$SHN] $g"
	elif ! [ -s "$g" ]; then
		bad "$name (no golden file $g: see launch-matrix.sh)"
	elif cmp -s "$g" "$T/got"; then
		ok "$name"
	else
		bad "$name"
		diff -u --label "golden/$LM_NAME.txt" --label "x7-launch now" "$g" "$T/got" | head -n 60
	fi
	LM_NAME=
}

# a live process whose command line starts with <path>, its pid as the app's
lm_app_runs() {	# lm_app_runs <path under $T>
	local i=0
	mkdir -p "${1%/*}"
	cp "$FAKEGAME" "$1"
	si_start "$1" app
	LM_PID=$SI_PID
	while [ $i -lt 100 ] && ! tr '\0' ' ' < "/proc/$LM_PID/cmdline" 2>/dev/null | grep -q "^$1"; do
		sleep 0.05
		i=$((i + 1))
	done
	echo "$LM_PID" > "$RUN_/x7-app.pid"
}
lm_app_ends() { si_end "$T/" >> "$T/got"; }

lm_secure() { printf '%s\n' "$@" > "$SEC_"; }	# the security file's lines

lm_pin() {	# a whole PIN's lines, for lm_secure
	echo pin_salt=00112233445566778899aabbccddeeff
	echo pin_hash=00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff
}

# lm_full <file in /run>: it opens but takes no line, as on a full /run
# (x7-launch's rm leaves it there). lm_full alone: over
lm_full() {
	rm -f "$T/stub/rm"
	[ $# -gt 0 ] || return 0
	ln -s /dev/full "$RUN_/$1"
	stub rm 'for a; do
	shift
	test "$("$REAL/readlink" "$a" 2>/dev/null)" = /dev/full || set -- "$@" "$a"
done
exec "$REAL/rm" "$@"'
}

# --- games ----------------------------------------------------------------------
lm_games() {
	local s

	lm_case game-first-start "a cartridge game on a new card, then the next start"
	rm -rf "$SH_"
	mkdir "$SH_"
	lm_run snes9x2005 /share/roms/snes/game.smc
	lm_run snes9x2005 /share/roms/snes/game.smc

	lm_case game-cartridge "a cartridge game, whole-number scaling"
	lm_run snes9x2005 /share/roms/snes/game.smc

	lm_case game-small-screens "each small screen gets the sharp-bilinear config, the next game loses it"
	for s in gba gb gbc gamegear ngp ngpc wswan wswanc lynx pico8; do
		lm_run gambatte "/share/roms/$s/game.bin"
	done
	lm_run snes9x2005 /share/roms/snes/game.smc

	lm_case game-small-screen-fails "the small screen's config cannot be written: whole-number scaling"
	mkdir "$RUN_/x7-scale.cfg"
	lm_run gpsp /share/roms/gba/game.gba

	lm_case game-bios-msx "blueMSX: the firmware's machines are copied once"
	lm_run bluemsx /share/roms/msx1/game.rom
	lm_run bluemsx /share/roms/msx1/game.rom

	lm_case game-bios-msx-own "blueMSX: a Machines folder of the user's stays; none to copy in the image"
	mkdir "$SH_/bios/Machines"
	lm_run bluemsx /share/roms/msx2/game.rom
	rm -r "$SH_/bios/Databases" "$T/usrshare/bluemsx"
	lm_run bluemsx /share/roms/msx2/game.rom

	lm_case game-disc "a disc game, and one with its discs in a folder"
	lm_run mednafen_pce_fast /share/roms/pcenginecd/game.cue
	lm_run mednafen_pce_fast "/share/roms/pcenginecd/Big Game/Big Game.m3u"

	lm_case game-psx "PlayStation: PCSX4All, first of the list, and the other core"
	lm_run pcsx4all,pcsx_remipsed "/share/roms/psx/Game (Disc 1).cue"
	lm_run pcsx4all "/share/roms/psx/Game (Disc 1).cue"
	lm_run pcsx_remipsed "/share/roms/psx/Game (Disc 1).cue"

	lm_case game-psx-profile "PCSX4All with a child's saves"
	lm_run -e X7_SAVE_PROFILE=child pcsx4all /share/roms/psx/game.cue

	lm_case game-psx-override "PCSX-ReMIPSed's override: copied once, and tried again after a failure"
	rm -rf "$RA_/PCSX-ReMIPSed"
	mv "$T/usrshare/x7game/retroarch-overrides/PCSX-ReMIPSed.cfg" "$T/away"
	lm_run pcsx_remipsed /share/roms/psx/game.cue
	mv "$T/away" "$T/usrshare/x7game/retroarch-overrides/PCSX-ReMIPSed.cfg"
	lm_run pcsx_remipsed /share/roms/psx/game.cue

	lm_case game-arcade "arcade: the core that runs the set, from a list or the only one"
	s=fbalpha2012_cps1,fbalpha2012_cps2,fbalpha2012_neogeo
	lm_run $s /share/roms/mame/sf2.zip
	lm_run $s /share/roms/mame/xmvsf.zip
	lm_run $s /share/roms/fbneo/mslug.v2.zip
	lm_run fbalpha2012_cps1 /share/roms/mame/sf2.zip
	lm_run $s /share/roms/mame/unknown.zip

	lm_case game-arcade-refused "arcade: a set no core runs, or not the one given: exit 5"
	lm_run fbalpha2012_cps1,fbalpha2012_cps2 /share/roms/mame/pacman.zip
	lm_run fbalpha2012_cps2 "/share/roms/mame/My Sets/sf2.zip"

	lm_case game-arcade-no-table "arcade: without x7-arcadeset the first core of the list"
	chmod -x "$T/bin/x7-arcadeset"
	lm_run fbalpha2012_cps2,fbalpha2012_cps1 /share/roms/mame/sf2.zip
	chmod +x "$T/bin/x7-arcadeset"

	lm_case game-neo "a .neo file of a list is Geolith's, a zip is not; the BIOS from beside the games when bios/ has none"
	s=fbalpha2012_neogeo,geolith
	lm_run $s /share/roms/neogeo/homebrew.neo
	mkdir -p "$SH_/roms/neogeo"
	echo bios > "$SH_/roms/neogeo/neogeo.zip"
	lm_run $s /share/roms/neogeo/Sub/mslug.v2.NEO
	echo bios > "$SH_/bios/neogeo.zip"
	lm_run $s /share/roms/neogeo/homebrew.neo
	lm_run $s /share/roms/neogeo/mslug.v2.zip
	lm_run fbalpha2012_neogeo /share/roms/neogeo/homebrew.neo

	lm_case game-no-core "an emulator this image lacks: exit 3"
	lm_run no_such_core /share/roms/snes/game.smc

	lm_case game-odd-names "spaces, quotes, wildcards, other alphabets in the file's name"
	lm_run snes9x2005 "/share/roms/snes/It's  a \"Game\" & \$HOME; *?[x] (1) %s |.smc"
	lm_run snes9x2005 "/share/roms/snes/ポケモン é.smc"
	lm_run snes9x2005 /share/roms/snes/-L.smc
	lm_run snes9x2005 "/share/roms/snes/two
lines.smc"
	lm_run snes9x2005 /share/roms/snes/.hidden

	lm_case -e game-backslash "a backslash in the file's name (no card can hold one)"
	lm_run snes9x2005 '/share/roms/snes/a\tb.smc'

	lm_case game-odd-folders "a path that names no plain system or sub-folder"
	lm_run gpsp /share/roms/gba/../snes/game.smc
	lm_run gpsp /share/roms/gba//game.gba
	lm_run gpsp /share/roms/gba/./sub/game.gba
	lm_run gpsp "/share/roms/GBA games/game.gba"
	lm_run gpsp /share/roms/gba
	lm_run gpsp /tmp/usb/gba/game.gba
	lm_run gpsp "/share/roms/gba/a \"quoted\" one/game.gba"
	lm_run gpsp "/share/roms/gba/two
lines/game.gba"
}

# RetroArch makes a folder with the core's name in the one it is given
# (saves/gba/gpSP/): the saves are in there, unless the user turned that off
# ("...-flat")
lm_flat() { echo 'sort_savefiles_enable = "false"' >> "$RA_/retroarch.cfg"; }

lm_nested() {
	lm_case nested-new "a game in a sub-folder has saves of its own"
	lm_run gpsp /share/roms/gba/Favorites/Game.v1.gba

	lm_case nested-old-saves "saves from before its folder moved: copied once, own ones kept"
	mkdir -p "$SH_/saves/Favorites/gpSP" "$SH_/saves/Favorites/FCEUmm" "$SH_/saves/.folders/gba/Favorites/gpSP"
	echo old-save > "$SH_/saves/Favorites/gpSP/Game.srm"
	echo old-state > "$SH_/saves/Favorites/gpSP/Game.state99"
	echo another-game > "$SH_/saves/Favorites/gpSP/Game 2.srm"
	echo another-game > "$SH_/saves/Favorites/gpSP/Game.v1.srm"
	echo old-picture > "$SH_/saves/Favorites/gpSP/Game.state3.png"
	echo another-systems > "$SH_/saves/Favorites/FCEUmm/Other.srm"
	echo own-state > "$SH_/saves/.folders/gba/Favorites/gpSP/Game.state99"
	# (v0.5.0-rc2 wrote this one and copied nothing)
	: > "$SH_/saves/.folders/gba/Favorites/.x7-copied.Game"
	lm_run gpsp /share/roms/gba/Favorites/Game.gba
	rm -f "$SH_/saves/.folders/gba/Favorites/gpSP/Game.srm"
	lm_run gpsp /share/roms/gba/Favorites/Game.gba

	lm_case nested-old-saves-played "already played on in its folder: its save stays, and the old one's clock and automatic state are left out"
	mkdir -p "$SH_/saves/Favorites/Gambatte" "$SH_/saves/.folders/gb/Favorites/Gambatte"
	echo old-save > "$SH_/saves/Favorites/Gambatte/Game.srm"
	echo old-clock > "$SH_/saves/Favorites/Gambatte/Game.rtc"
	echo old-state > "$SH_/saves/Favorites/Gambatte/Game.state99"
	echo old-picture > "$SH_/saves/Favorites/Gambatte/Game.state99.png"
	echo old-state-1 > "$SH_/saves/Favorites/Gambatte/Game.state1"
	echo own-save > "$SH_/saves/.folders/gb/Favorites/Gambatte/Game.srm"
	lm_run gambatte /share/roms/gb/Favorites/Game.gb

	lm_case nested-old-saves-clock "an empty save of its own: the old one comes with its clock"
	mkdir -p "$SH_/saves/Favorites/Gambatte" "$SH_/saves/.folders/gb/Favorites/Gambatte"
	echo old-save > "$SH_/saves/Favorites/Gambatte/Game.srm"
	echo old-clock > "$SH_/saves/Favorites/Gambatte/Game.rtc"
	head -c 512 /dev/zero | tr '\0' '\377' > "$SH_/saves/.folders/gb/Favorites/Gambatte/Game.srm"
	echo own-clock > "$SH_/saves/.folders/gb/Favorites/Gambatte/Game.rtc"
	lm_run gambatte /share/roms/gb/Favorites/Game.gb

	lm_case nested-old-saves-empty "an empty save of its own does not count, whatever wrote it: the place loaded at a later start too"
	mkdir -p "$SH_/saves/FF7/PCSX-ReMIPSed" "$SH_/saves/.folders/psx/FF7/PCSX-ReMIPSed"
	echo old-card > "$SH_/saves/FF7/PCSX-ReMIPSed/Game.srm"
	echo old-card-2 > "$SH_/saves/FF7/PCSX-ReMIPSed/pcsx-card2.mcd"
	head -c 2048 /dev/zero > "$SH_/saves/.folders/psx/FF7/PCSX-ReMIPSed/Game.srm"
	lm_run pcsx_remipsed /share/roms/psx/FF7/Game.m3u
	head -c 2048 /dev/zero | tr '\0' '\377' > "$SH_/saves/.folders/psx/FF7/PCSX-ReMIPSed/Game.srm"
	rm "$SH_/saves/.folders/psx/FF7/PCSX-ReMIPSed/pcsx-card2.mcd"
	lm_run pcsx_remipsed /share/roms/psx/FF7/Game.m3u

	lm_case nested-old-saves-flat "the same without the cores' folders"
	mkdir -p "$SH_/saves/Favorites" "$SH_/saves/.folders/gba/Favorites"
	lm_flat
	echo old-save > "$SH_/saves/Favorites/Game.srm"
	echo old-state > "$SH_/saves/Favorites/Game.state99"
	echo another-game > "$SH_/saves/Favorites/Game 2.srm"
	echo own-state > "$SH_/saves/.folders/gba/Favorites/Game.state99"
	lm_run gpsp /share/roms/gba/Favorites/Game.gba
	rm -f "$SH_/saves/.folders/gba/Favorites/Game.srm"
	lm_run gpsp /share/roms/gba/Favorites/Game.gba

	lm_case nested-copy-fails "a copy that fails leaves no marker: the next start tries again"
	mkdir -p "$SH_/saves/Favorites/gpSP"
	echo old-save > "$SH_/saves/Favorites/gpSP/Game.srm"
	touch "$T/ro.share"
	lm_run gpsp /share/roms/gba/Favorites/Game.gba
	rm -f "$T/ro.share"
	lm_run gpsp /share/roms/gba/Favorites/Game.gba

	lm_case nested-deep "two folders down, spaces and a % in them: nothing is copied"
	mkdir -p "$SH_/saves/Sonic 100%/PicoDrive"
	echo old-save > "$SH_/saves/Sonic 100%/PicoDrive/Game.srm"
	lm_run picodrive "/share/roms/megadrive/My Games/Sonic 100%/Game.md"

	lm_case nested-profile "a sub-folder's game with a child's saves"
	mkdir -p "$SH_/saves/Favorites/gpSP" "$SH_/saves-child/Favorites/gpSP"
	echo parent-save > "$SH_/saves/Favorites/gpSP/Game.srm"
	echo child-save > "$SH_/saves-child/Favorites/gpSP/Game.srm"
	lm_run -e X7_SAVE_PROFILE=child gpsp /share/roms/gba/Favorites/Game.gba

	lm_case nested-no-folder "its save folder cannot be made: it starts all the same"
	echo a-file > "$SH_/saves/.folders"
	lm_run snes9x2005 /share/roms/snes/Favorites/Game.smc

	lm_case nested-no-config "its config cannot be written: exit 3"
	mkdir "$RUN_/x7-nested.cfg"
	lm_run snes9x2005 /share/roms/snes/Favorites/Game.smc

	lm_case nested-config-full "its config opens but takes no line: exit 3"
	lm_full x7-nested.cfg
	lm_run snes9x2005 /share/roms/snes/Favorites/Game.smc
	lm_full
}

# --- a system's second emulators (ra_second) ------------------------------------
lm_seconds() {
	lm_case second-new "a second emulator's saves are apart; the first one's stay where they are (a pair that ra_srm_alike() has not)"
	mkdir -p "$SH_/saves/lynx/Handy"
	echo first-save > "$SH_/saves/lynx/Handy/Game.srm"
	echo first-state > "$SH_/saves/lynx/Handy/Game.state99"
	lm_run mednafen_lynx /share/roms/lynx/Game.lnx
	lm_run handy /share/roms/lynx/Game.lnx

	lm_case second-copy "the battery save is copied once, and only that: not the states, not the clock"
	mkdir -p "$SH_/saves/nes/FCEUmm"
	echo first-save > "$SH_/saves/nes/FCEUmm/Game.v1.srm"
	echo first-state > "$SH_/saves/nes/FCEUmm/Game.v1.state99"
	echo first-clock > "$SH_/saves/nes/FCEUmm/Game.v1.rtc"
	echo another-game > "$SH_/saves/nes/FCEUmm/Game.srm"
	lm_run quicknes /share/roms/nes/Game.v1.nes
	echo own-save > "$SH_/saves/.cores/quicknes/nes/QuickNES/Game.v1.srm"
	echo newer-first-save > "$SH_/saves/nes/FCEUmm/Game.v1.srm"
	lm_run quicknes /share/roms/nes/Game.v1.nes
	rm "$SH_/saves/.cores/quicknes/nes/QuickNES/Game.v1.srm"
	lm_run quicknes /share/roms/nes/Game.v1.nes
	lm_run nestopia /share/roms/nes/Game.v1.nes

	lm_case second-copy-empty "an empty save of its own gives way at any start: with Snes9x's bytes, and what an older place left"
	mkdir -p "$SH_/saves/snes/Snes9x 2005" "$SH_/saves/.cores/snes9x2010/snes/Snes9x 2010"
	echo first-save > "$SH_/saves/snes/Snes9x 2005/Game.srm"
	head -c 2048 /dev/zero | tr '\0' '\140' > "$SH_/saves/.cores/snes9x2010/snes/Snes9x 2010/Game.srm"
	lm_run snes9x2010 /share/roms/snes/Game.smc
	head -c 2048 /dev/zero > "$SH_/saves/.cores/snes9x2010/snes/Snes9x 2010/Game.srm"
	lm_run snes9x2010 /share/roms/snes/Game.smc

	lm_case second-copy-flat "the same without the cores' folders: right in saves/<system>/"
	mkdir -p "$SH_/saves/nes/FCEUmm"
	lm_flat
	echo older-save > "$SH_/saves/nes/FCEUmm/Game.srm"
	echo first-save > "$SH_/saves/nes/Game.srm"
	lm_run quicknes /share/roms/nes/Game.nes

	lm_case second-copy-later "no save to copy yet, an empty one: no marker, it comes over once there is one"
	lm_run quicknes /share/roms/nes/Game.nes
	mkdir -p "$SH_/saves/nes/FCEUmm"
	: > "$SH_/saves/nes/FCEUmm/Game.srm"
	lm_run quicknes /share/roms/nes/Game.nes
	echo first-save > "$SH_/saves/nes/FCEUmm/Game.srm"
	lm_run quicknes /share/roms/nes/Game.nes

	lm_case second-copy-own "its own save is there before the first one's: kept, and never copied over"
	mkdir -p "$SH_/saves/nes/FCEUmm" "$SH_/saves/.cores/quicknes/nes/QuickNES"
	echo first-save > "$SH_/saves/nes/FCEUmm/Game.srm"
	echo own-save > "$SH_/saves/.cores/quicknes/nes/QuickNES/Game.srm"
	lm_run quicknes /share/roms/nes/Game.nes

	lm_case second-copy-fails "a full card: no marker, no half save, the game starts; the next start copies"
	mkdir -p "$SH_/saves/nes/FCEUmm"
	echo first-save > "$SH_/saves/nes/FCEUmm/Game.srm"
	touch "$T/ro.share"
	lm_run quicknes /share/roms/nes/Game.nes
	rm -f "$T/ro.share"
	lm_run quicknes /share/roms/nes/Game.nes

	lm_case second-copy-cut "power cuts: half a copy is not a save, a copy without its marker stays"
	mkdir -p "$SH_/saves/snes/Snes9x 2005" "$SH_/saves/.cores/snes9x2010/snes/Snes9x 2010"
	echo first-save > "$SH_/saves/snes/Snes9x 2005/Game.srm"
	printf fir > "$SH_/saves/.cores/snes9x2010/snes/Snes9x 2010/.x7-copy"
	lm_run snes9x2010 /share/roms/snes/Game.smc
	rm "$SH_/saves/.cores/snes9x2010/snes/Snes9x 2010/.x7-copied.Game"
	echo newer-first-save > "$SH_/saves/snes/Snes9x 2005/Game.srm"
	lm_run snes9x2010 /share/roms/snes/Game.smc

	lm_case second-read-only "a read-only card: with its folder it starts, without it does not (exit 3)"
	mkdir -p "$SH_/saves/nes/FCEUmm" "$SH_/saves/.cores/quicknes/nes/QuickNES"
	echo first-save > "$SH_/saves/nes/FCEUmm/Game.srm"
	echo own-save > "$SH_/saves/.cores/quicknes/nes/QuickNES/Other.srm"
	chmod -R a-w "$SH_/saves"
	lm_run quicknes /share/roms/nes/Game.nes
	lm_run quicknes /share/roms/nes/Other.nes
	lm_run nestopia /share/roms/nes/Game.nes
	lm_run fceumm /share/roms/nes/Game.nes
	chmod -R u+w "$SH_/saves"

	lm_case second-nested "in a sub-folder: the same layout below its own folder, the save of the game there"
	mkdir -p "$SH_/saves/.folders/nes/Favorites/FCEUmm" "$SH_/saves/Favorites/FCEUmm" "$SH_/saves/.folders/nes/A/B/FCEUmm" "$SH_/saves/B/FCEUmm"
	echo first-save > "$SH_/saves/.folders/nes/Favorites/FCEUmm/Game.srm"
	echo older-place > "$SH_/saves/Favorites/FCEUmm/Game.srm"
	echo older-place > "$SH_/saves/Favorites/FCEUmm/Only.srm"
	echo older-state > "$SH_/saves/Favorites/FCEUmm/Only.state99"
	echo another-folder > "$SH_/saves/B/FCEUmm/Game.srm"
	lm_run quicknes /share/roms/nes/Favorites/Game.nes
	lm_run quicknes /share/roms/nes/Favorites/Only.nes
	lm_run quicknes /share/roms/nes/A/B/Game.nes
	lm_run quicknes /share/roms/nes/1942/Game.nes

	lm_case second-nested-digits "the first emulator, a sub-folder with a number for a name: its old saves come over"
	mkdir -p "$SH_/saves/1942/FCEUmm"
	echo old-save > "$SH_/saves/1942/FCEUmm/Game.srm"
	lm_run fceumm /share/roms/nes/1942/Game.nes

	lm_case second-nested-read-only "the first emulator's marker cannot be written: the game starts"
	mkdir -p "$SH_/saves/Favorites/FCEUmm" "$SH_/saves/.folders/nes/Favorites/FCEUmm"
	echo old-save > "$SH_/saves/Favorites/FCEUmm/Game.srm"
	echo own-save > "$SH_/saves/.folders/nes/Favorites/FCEUmm/Game.srm"
	chmod a-w "$SH_/saves/.folders/nes/Favorites/FCEUmm"
	lm_run fceumm /share/roms/nes/Favorites/Game.nes
	chmod u+w "$SH_/saves/.folders/nes/Favorites/FCEUmm"

	lm_case second-nested-deleted "a save deleted since the first emulator took the old ones over stays deleted"
	mkdir -p "$SH_/saves/Favorites/FCEUmm"
	echo old-save > "$SH_/saves/Favorites/FCEUmm/Game.srm"
	lm_run fceumm /share/roms/nes/Favorites/Game.nes
	rm "$SH_/saves/.folders/nes/Favorites/FCEUmm/Game.srm"
	lm_run quicknes /share/roms/nes/Favorites/Game.nes

	lm_case second-nested-system "a sub-folder named like a system: not the save of that system's own game"
	mkdir -p "$SH_/saves/gbc/Gambatte" "$SH_/roms/gbc"
	echo game > "$SH_/roms/gbc/Own.gbc"
	echo own-games-save > "$SH_/saves/gbc/Gambatte/Own.srm"
	echo old-save > "$SH_/saves/gbc/Gambatte/Game.srm"
	lm_run gearboy /share/roms/gb/gbc/Own.gbc
	lm_run gearboy /share/roms/gb/gbc/Game.gbc
	lm_run gambatte /share/roms/gb/gbc/Own.gbc
	lm_run gambatte /share/roms/gb/gbc/Game.gbc

	lm_case second-child "a child's second emulator: the child's saves, copied from the child's"
	mkdir -p "$SH_/saves/nes/FCEUmm" "$SH_/saves-child/nes/FCEUmm" "$SH_/saves-child/.folders/nes/Favorites/FCEUmm"
	echo parent-save > "$SH_/saves/nes/FCEUmm/Game.srm"
	echo parent-save > "$SH_/saves/nes/FCEUmm/Parents.srm"
	echo child-save > "$SH_/saves-child/nes/FCEUmm/Game.srm"
	echo child-save > "$SH_/saves-child/.folders/nes/Favorites/FCEUmm/Game.srm"
	lm_run -e X7_SAVE_PROFILE=child quicknes /share/roms/nes/Game.nes
	lm_run -e X7_SAVE_PROFILE=child quicknes /share/roms/nes/Parents.nes
	lm_run -e X7_SAVE_PROFILE=child quicknes /share/roms/nes/Favorites/Game.nes
	lm_run quicknes /share/roms/nes/Game.nes

	lm_case second-elsewhere "the same emulators where they are the first, and outside of roms/<system>/"
	lm_run mgba /share/roms/snes/Game.gba
	lm_run mgba /tmp/usb/gba/Game.gba
	lm_run mgba /share/roms/Game.gba
	lm_run --app retroarch

	lm_case second-arcade "a list of the user's with a second arcade emulator"
	lm_run mame2000 /share/roms/mame/pacman.v1.zip

	lm_case second-no-folder "its folder cannot be made: exit 3, not the first one's saves"
	echo a-file > "$SH_/saves/.cores"
	lm_run mgba /share/roms/gba/Game.gba
	lm_run gpsp /share/roms/gba/Game.gba

	lm_case second-no-config "its config cannot be written: exit 3"
	mkdir "$RUN_/x7-cores.cfg"
	lm_run mgba /share/roms/gba/Game.gba

	lm_case second-config-full "its config opens but takes no line: exit 3, not the first one's saves"
	lm_full x7-cores.cfg
	lm_run mgba /share/roms/gba/Game.gba
	lm_full

	lm_case second-nested-no-folder "its sub-folder cannot be made: no save is copied from a folder that another system's games may share"
	mkdir -p "$SH_/saves/Favorites/FCEUmm" "$SH_/saves/.cores/quicknes"
	echo whose-save > "$SH_/saves/Favorites/FCEUmm/Game.srm"
	echo a-file > "$SH_/saves/.cores/quicknes/.folders"
	lm_run quicknes /share/roms/nes/Favorites/Game.nes
}

lm_config() {
	lm_case config-v1 "RetroArch defaults version 1: only the scaling changes"
	echo 1 > "$RA_/defaults.version"
	echo 'video_scale_integer = "false"' >> "$RA_/retroarch.cfg"
	lm_run snes9x2005 /share/roms/snes/game.smc

	lm_case config-new-options "a newer system's core options: added once, what the file has stays"
	cp "$T/usrshare/x7game/retroarch-core-options.cfg" "$T/away"
	{
		echo '# a comment = of the shipped file'
		echo 'new_option = "auto"'
		echo 'with-a-dash="1"'
	} >> "$T/usrshare/x7game/retroarch-core-options.cfg"
	printf '# mine\nmy_option = "a = b"\ncore_option="mine"' > "$RA_/retroarch-core-options.cfg"
	lm_run snes9x2005 /share/roms/snes/game.smc
	sed -i 's/new_option = "auto"/new_option = "changed"/' "$RA_/retroarch-core-options.cfg"
	lm_run snes9x2005 /share/roms/snes/game.smc
	mv "$T/away" "$T/usrshare/x7game/retroarch-core-options.cfg"

	lm_case config-v1-none "version 1 without a config: the defaults"
	echo 1 > "$RA_/defaults.version"
	rm "$RA_/retroarch.cfg"
	lm_run snes9x2005 /share/roms/snes/game.smc

	lm_case config-no-shipped-version "no version in the image: the user's config stays"
	rm "$T/usrshare/x7game/retroarch-defaults.version"
	lm_run snes9x2005 /share/roms/snes/game.smc

	lm_case config-v1-fails "version 1, and the card refuses the change: left as it is"
	echo 1 > "$RA_/defaults.version"
	touch "$T/ro.share"
	lm_run snes9x2005 /share/roms/snes/game.smc

	lm_case config-other-version "defaults of another version: a new copy, the old one kept"
	echo 0 > "$RA_/defaults.version"
	lm_run snes9x2005 /share/roms/snes/game.smc

	lm_case config-no-version "no version file: a new copy"
	rm "$RA_/defaults.version"
	lm_run snes9x2005 /share/roms/snes/game.smc

	lm_case config-cut-short "a config cut short: replaced, kept as .old"
	printf 'input_exit_emulator_btn = "9"\ninput_player1_a_btn = "7"\naudio_la' > "$RA_/retroarch.cfg"
	echo older > "$RA_/retroarch.cfg.old"
	lm_run snes9x2005 /share/roms/snes/game.smc

	lm_case config-empty "an empty config and empty core options: replaced, no .old"
	: > "$RA_/retroarch.cfg"
	: > "$RA_/retroarch-core-options.cfg"
	lm_run snes9x2005 /share/roms/snes/game.smc

	lm_case config-read-only "a card that takes no config: RetroArch gets the image's"
	rm -rf "$SH_/system/retroarch"
	echo a-file > "$SH_/system/retroarch"
	lm_run snes9x2005 /share/roms/snes/game.smc

	lm_case config-no-mirror "no mirror of the config for a restart: the start goes on without"
	rm "$T/usrshare/x7game/retroarch-fixed.cfg"
	lm_run snes9x2005 /share/roms/snes/game.smc

	lm_case reset-config "--reset-config: moved aside, the next game has the defaults"
	echo the-last-game > "$SH_/system/logs/last-game.log"
	echo older > "$RA_/retroarch.cfg.old"
	lm_run --reset-config retroarch
	lm_run --reset-config retroarch
	lm_run snes9x2005 /share/roms/snes/game.smc

	lm_case reset-config-fails "--reset-config on a card that refuses: exit 1"
	touch "$T/ro.share"
	lm_run --reset-config retroarch

	lm_case reset-config-child "--reset-config in child mode"
	lm_secure child=1 "$(lm_pin)"
	lm_run -e X7_SAVE_PROFILE=child --reset-config retroarch
}

# --- child mode and save profiles ----------------------------------------------
lm_child() {
	local p

	lm_case child-profile "a child's game: own saves, RetroArch's menu shut"
	lm_run -e X7_SAVE_PROFILE=child snes9x2005 /share/roms/snes/game.smc
	lm_run snes9x2005 /share/roms/snes/game.smc

	lm_case child-profile-small "a child's game on a small screen, in a sub-folder"
	lm_run -e X7_SAVE_PROFILE=kid2 gpsp /share/roms/gba/Mine/Game.gba

	lm_case child-file "child mode in the security file alone: the menu shut, the usual saves"
	lm_secure child=1 "$(lm_pin)"
	lm_run snes9x2005 /share/roms/snes/game.smc
	lm_run pcsx4all /share/roms/psx/game.cue

	lm_case child-off "a security file that says no child mode"
	lm_secure child=0 "$(lm_pin)"
	lm_run snes9x2005 /share/roms/snes/game.smc

	lm_case child-file-damaged "a security file that cannot be trusted counts as child mode"
	: > "$SEC_"
	lm_run snes9x2005 /share/roms/snes/game.smc

	lm_case child-no-helper "no x7-childmode: child mode"
	rm "$T/libexec/x7-childmode"
	lm_run snes9x2005 /share/roms/snes/game.smc

	lm_case child-bad-profile "a profile that is no plain word: the menu shut, no folder made"
	for p in ../x Child 'a b' abcdefghijklmnopq; do
		lm_run -e "X7_SAVE_PROFILE=$p" snes9x2005 /share/roms/snes/game.smc
	done
	lm_run -e X7_SAVE_PROFILE=../x pcsx4all /share/roms/psx/game.cue

	lm_case child-longest-profile "a profile of 16 letters, and an empty one"
	lm_run -e X7_SAVE_PROFILE=abcdefghijklmnop pcsx4all /share/roms/psx/game.cue
	lm_run -e X7_SAVE_PROFILE= pcsx4all /share/roms/psx/game.cue

	lm_case child-no-folder "the child's folders cannot be made: exit 3, not the parent's saves"
	echo a-file > "$SH_/saves-child"
	lm_run -e X7_SAVE_PROFILE=child snes9x2005 /share/roms/snes/game.smc

	lm_case child-no-config "the child's config cannot be written: exit 3"
	mkdir "$RUN_/x7-profile.cfg"
	lm_run -e X7_SAVE_PROFILE=child snes9x2005 /share/roms/snes/game.smc

	lm_case child-config-full "the child's config opens but takes no line: exit 3, not the parent's saves"
	lm_full x7-profile.cfg
	lm_run -e X7_SAVE_PROFILE=child snes9x2005 /share/roms/snes/game.smc
	lm_full
}

# --- built-in apps -------------------------------------------------------------
lm_apps() {
	lm_case app-retroarch "the RetroArch app"
	lm_run --app retroarch

	lm_case app-pcsx4all "the PCSX4All app"
	lm_run --app pcsx4all

	lm_case app-files "the File Manager"
	lm_run --app files

	lm_case app-child "apps in child mode: exit 6, by the profile, a bad one, or the file"
	echo from-the-last-game > "$RUN_/x7-emu.info"
	lm_run -e X7_SAVE_PROFILE=child --app retroarch
	lm_run -e X7_SAVE_PROFILE=../x --app pcsx4all
	lm_secure child=1 "$(lm_pin)"
	lm_run --app files
}

# --- the start itself ----------------------------------------------------------
lm_common() {
	local i

	lm_case usage "bad arguments: exit 2, nothing touched (but for the File Manager in a list)"
	lm_run
	lm_run snes9x2005
	lm_run "" /share/roms/snes/game.smc
	lm_run --app
	lm_run --app snes9x2005
	lm_run --reset-config
	lm_run --reset-config pcsx4all
	lm_run files /share/roms/snes/game.smc
	lm_run files,snes9x2005 /share/roms/snes/game.smc
	lm_run --port
	for i in "" Upper 1digit .dot a..b dot. a/b "a b" abcdefghijklmnopqrstuvwxyz123456; do
		lm_run --userapp "$i"
	done

	lm_case running-emulator "an emulator runs: exit 4 for every kind of start, its files kept"
	echo id=tabled > "$RUN_/x7-emu.port"
	echo emu=retroarch > "$RUN_/x7-emu.info"
	for i in retroarch pcsx4all x7-files; do
		: > "$T/running.$i"
		lm_run snes9x2005 /share/roms/snes/game.smc
		rm "$T/running.$i"
	done
	: > "$T/running.retroarch"
	lm_run --app files
	lm_run --reset-config retroarch
	lm_run --userapp demo
	lm_run --port tabled

	lm_case running-app "a user app runs (its box, or its own process): exit 4"
	lm_app_runs "$T/bin/x7-sandbox.d/x7-sandbox"
	lm_run snes9x2005 /share/roms/snes/game.smc
	lm_run --port tabled
	lm_app_ends
	lm_app_runs "$SH_/apps/demo/run"
	lm_run snes9x2005 /share/roms/snes/game.smc
	lm_app_ends

	lm_case running-stale "an app's pid file that names no app: the start goes on"
	for i in "" x7 1 "$$" "$LM_PID" "-5"; do
		echo "$i" > "$RUN_/x7-app.pid"
		lm_run pcsx4all /share/roms/psx/game.cue
	done

	lm_case leftovers "what the last game left in /run goes, an app's last brightness stays"
	for i in x7-emu.info x7-emu.cheats x7-emu.app x7-emu.port x7-emu.cmd x7-profile.cfg x7-port.cfg \
		x7-emu.core x7-scale.cfg x7-nested.cfg x7-cores.cfg x7-app.pid.tmp x7-display.req.app.tmp x7-display.req.app; do
		echo old > "$RUN_/$i"
	done
	mkdir -p "$RUN_/x7-retroarch/retroarch"
	echo old > "$RUN_/x7-retroarch/retroarch/retroarch.cfg"
	echo old > "$RUN_/x7-retroarch/other"
	lm_run snes9x2005 /share/roms/snes/game.smc

	lm_case memory-wait "the AVP memory is on its way: the start waits, then goes on"
	echo pending > "$RUN_/x7-ram.state"
	echo 3 > "$T/sleep.ends"
	lm_run pcsx4all /share/roms/psx/game.cue
	lm_run pcsx4all /share/roms/psx/game.cue

	lm_case memory-early "S40x7ram has not come to it yet, its driver is there: the same wait"
	mkdir -p "$T/sys/bus/platform/devices/avp-free-ram"
	echo 3 > "$T/sleep.ends"
	lm_run pcsx4all /share/roms/psx/game.cue
	rm -rf "$T/sys/bus/platform/devices/avp-free-ram"

	lm_case memory-never "the AVP memory never comes: 30 seconds, then the start"
	echo pending > "$RUN_/x7-ram.state"
	lm_run pcsx4all /share/roms/psx/game.cue

	lm_case accent "the user's colours for the emulators' bars"
	printf 'fill=0a1B2c\ntrack=445566\ntext=FFFFFF\n' > "$RUN_/x7-accent.state"
	lm_run -e X7_OSD_FILL=ffffff snes9x2005 /share/roms/snes/game.smc
	printf 'other=1\ntext=FFFFFF\nfill=000000\nfill=0a1B2c\ntrack=445566' > "$RUN_/x7-accent.state"
	lm_run pcsx4all /share/roms/psx/game.cue

	lm_case accent-bad "colours that are not three RRGGBB: none passed on"
	for i in 'fill=0a1B2c\ntrack=445566\n' 'fill=0a1B2g\ntrack=445566\ntext=FFFFFF\n' \
		'fill=0a1B2c \ntrack=445566\ntext=FFFFFF\n' '' \
		'a=1\na=1\na=1\na=1\na=1\na=1\nfill=0a1B2c\ntrack=445566\ntext=FFFFFF\n'; do
		# shellcheck disable=SC2059
		printf "$i" > "$RUN_/x7-accent.state"
		lm_run -e X7_OSD_FILL=ffffff -e X7_OSD_TRACK=ffffff -e X7_OSD_TEXT=ffffff \
			pcsx4all /share/roms/psx/game.cue
	done

	lm_case environment "the caller's own variables go through"
	lm_run -e XDG_CONFIG_HOME=/elsewhere -e PCSX4ALL_SAVE_DIR=/elsewhere -e ODD='a  b=c' \
		pcsx4all /share/roms/psx/game.cue
	lm_run -e XDG_CONFIG_HOME=/elsewhere snes9x2005 /share/roms/snes/game.smc

	lm_case no-fifo "no FIFO for the in-game menu: the game starts without"
	mkdir "$RUN_/x7-emu.cmd"
	lm_run pcsx4all /share/roms/psx/game.cue

	lm_case no-log "no log can be written: the game starts"
	rm -rf "$SH_/system/logs"
	echo a-file > "$SH_/system/logs"
	lm_run snes9x2005 /share/roms/snes/game.smc
	lm_run fbalpha2012_cps1 /share/roms/mame/pacman.zip

	lm_case no-data "no data partition: the state goes to /tmp"
	echo "$T/boot" > "$T/mounted"
	lm_run snes9x2005 /share/roms/snes/game.smc
	lm_run -e X7_SAVE_PROFILE=child pcsx4all /share/roms/psx/game.cue
	lm_run --reset-config retroarch
	lm_run --userapp demo
	lm_run --port tabled

	lm_case emulator-status "the emulator's own exit status is x7-launch's"
	echo 7 > "$T/exit.status"
	lm_run snes9x2005 /share/roms/snes/game.smc
	lm_run pcsx4all /share/roms/psx/game.cue
	lm_run --app files

	lm_case emulator-missing "no emulator program in the image: exit 127"
	mv "$T/bin/retroarch" "$T/bin/away"
	lm_run snes9x2005 /share/roms/snes/game.smc
	mv "$T/bin/away" "$T/bin/retroarch"
}

# --- user apps -----------------------------------------------------------------
lm_ua() {	# lm_ua <line>...: the app "demo" with these app.conf lines
	mkdir -p "$SH_/apps/demo"
	printf '%s\n' "$@" > "$SH_/apps/demo/app.conf"
	echo 'echo hello' > "$SH_/apps/demo/run.sh"
}
lm_grants() {	# lm_grants <line>...
	mkdir -p "$T/boot/x7game/apps"
	printf '%s\n' "$@" > "$T/boot/x7game/apps/demo.perms"
}
lm_root() {	# lm_root <author> <version> <args>: the grant for the folder as it is
	lm_grants root=1 display=1 \
		"root_author=$(python3 -I -S "$T/record.py" fingerprint "$SH_/apps/demo" demo "$1" run.sh "$2" "$3")"
}

lm_userapps() {
	local s all long root
	all='Permissions=storage.games,storage.saves, storage.photos,storage.music,storage.video,storage.books,storage.other,display,input,audio,settings'
	s="Id=demo Name=Demo Entry=run.sh"

	lm_case userapp-plain "a user app that asks for nothing"
	lm_ua Id=demo Name=Demo Entry=run.sh
	lm_run --userapp demo

	lm_case userapp-full "every key of the manifest, every grant"
	lm_ua '# a comment' '' ' Id = demo' 'Name=My  Demo é' 'Entry=bin/run-1.sh' 'Args=-a  two *.x --four' \
		"$all" 'Author=Ann "A" B' 'Version=1.2-rc1' MinVersion=0.9.1 'No equals sign' Unknown=1
	lm_grants '# grants' storage.games=ro storage.saves=rw storage.photos=ro storage.music=rw storage.video=ro \
		storage.books=rw storage.other=ro display=1 input=1 audio=1 settings=1
	lm_run --userapp demo

	lm_case userapp-asked-not-granted "every permission asked for, no grants file"
	lm_ua Id=demo Name=Demo Entry=run.sh "$all"
	lm_run --userapp demo

	lm_case userapp-granted-not-asked "only what is asked for and exactly granted"
	lm_ua Id=demo Name=Demo Entry=run.sh 'Permissions=display,input,storage.games,storage.saves,display,nonsense'
	lm_grants display=1 input=yes audio=1 storage.games=RO storage.saves=ro storage.saves=rw storage.photos=rw root=1
	lm_run --userapp demo

	lm_case userapp-dos-lines "CR LF line ends in both files"
	lm_ua Id=demo Name=Demo Entry=run.sh Permissions=display,audio Args=-x
	lm_grants display=1 audio=1
	sed -i 's/$/\r/' "$SH_/apps/demo/app.conf" "$T/boot/x7game/apps/demo.perms"
	lm_run --userapp demo

	lm_case userapp-grants-owner "grants belong to the app that got them (Name and Author)"
	lm_ua Id=demo Name=Demo Entry=run.sh Author=Ann Permissions=display
	lm_grants display=1 "app=$(printf 'Demo\nAnn\n' | sha256sum | cut -d' ' -f1)"
	lm_run --userapp demo
	lm_ua Id=demo Name=Demo Entry=run.sh Author=Bob Permissions=display
	lm_run --userapp demo

	lm_case userapp-root "root for the folder it was granted for, not for a changed one"
	lm_ua Id=demo Name=Demo Entry=run.sh Root=ask Author=Ann Version=1 'Args=-a  b' Permissions=display
	mkdir "$SH_/apps/demo/lib"
	echo v1 > "$SH_/apps/demo/lib/a helper"
	lm_root Ann 1 '-a b'
	lm_run --userapp demo
	echo v2 > "$SH_/apps/demo/lib/a helper"
	lm_run --userapp demo

	lm_case userapp-root-refused "root granted, but: child mode, a link inside, too long an Author, not asked"
	lm_ua Id=demo Name=Demo Entry=run.sh Root=ask Author=Ann Permissions=display
	lm_root Ann '' ''
	lm_run -e X7_SAVE_PROFILE=child --userapp demo
	lm_secure child=1 "$(lm_pin)"
	lm_run --userapp demo
	rm "$SEC_"
	ln -s /etc/passwd "$SH_/apps/demo/link"
	lm_run --userapp demo
	rm "$SH_/apps/demo/link"
	long=$(printf 'x%.0s' $(seq 64))
	lm_ua Id=demo Name=Demo Entry=run.sh Root=ask "Author=$long"
	lm_root "$long" '' ''
	lm_run --userapp demo
	lm_ua Id=demo Name=Demo Entry=run.sh Root=yes
	lm_root '' '' ''
	lm_run --userapp demo

	lm_case userapp-profile "a user app in a child's hands, and with a bad profile"
	lm_ua Id=demo Name=Demo Entry=run.sh Permissions=storage.saves,display Args=-x
	lm_grants storage.saves=rw display=1
	lm_run -e X7_SAVE_PROFILE=child --userapp demo
	lm_run -e X7_SAVE_PROFILE=../x --userapp demo

	lm_case userapp-look "the theme and language it draws with"
	lm_ua Id=demo Name=Demo Entry=run.sh
	printf 'theme=dark\nlanguage=pt-BR\n' > "$SH_/system/x7-settings.cfg"
	lm_run --userapp demo
	printf '# theme=dark\n theme = light \n;x\ntheme =\tdark \r\nlanguage=xx\n' > "$SH_/system/x7-settings.cfg"
	lm_run --userapp demo
	printf dark > "$T/boot/x7game/theme"
	printf 'uk\r\n' > "$T/boot/x7game/language"
	: > "$SH_/system/x7-settings.cfg"
	lm_run --userapp demo
	rm "$SH_/system/x7-settings.cfg"
	lm_run --userapp demo
	printf 'dark\nmore\n' > "$T/boot/x7game/theme"
	{ echo theme=dark; head -c 1048576 /dev/zero | tr '\0' '\n'; } > "$SH_/system/x7-settings.cfg"
	lm_run --userapp demo

	lm_case userapp-languages "every language of the frontend"
	lm_ua Id=demo Name=Demo Entry=run.sh
	for s in en pt-BR zh-CN ru de it fr es ja ar id tl vi th cnr uk; do
		echo "language=$s" > "$SH_/system/x7-settings.cfg"
		lm_run --userapp demo
	done

	lm_case userapp-bad-manifest "a manifest that is refused: exit 3, the reason said"
	long=$(printf 'x%.0s' $(seq 257))
	lm_ua Name=Demo Entry=run.sh
	lm_run --userapp demo
	lm_ua Id=other Name=Demo Entry=run.sh
	lm_run --userapp demo
	lm_ua Id=demo Entry=run.sh
	lm_run --userapp demo
	lm_ua Id=demo "Name=${long:0:65}" Entry=run.sh
	lm_run --userapp demo
	for s in '' /bin/sh ../run.sh a//b -x 'a b' "${long:0:121}"; do
		lm_ua Id=demo Name=Demo "Entry=$s"
		lm_run --userapp demo
	done
	lm_ua Id=demo Name=Demo Entry=run.sh 'Args=1 2 3 4 5'
	lm_run --userapp demo
	lm_ua Id=demo Name=Demo Entry=run.sh "Args=$long"
	lm_run --userapp demo
	lm_ua Id=demo Name=Demo Entry=run.sh "${long:0:33}=1"
	lm_run --userapp demo
	lm_ua Id=demo Name=Demo Entry=run.sh "$(printf 'Author=a\001b')"
	lm_run --userapp demo
	lm_ua Id=demo Name=Demo Entry=run.sh MinVersion=v2
	lm_run --userapp demo

	lm_case userapp-min-version "an app for a newer X7 Game: exit 3 (a build without a number runs it)"
	lm_ua Id=demo Name=Demo Entry=run.sh MinVersion=1.0.1
	lm_run --userapp demo
	cp "$T/etc/x7game-release" "$T/away"
	echo X7_VERSION=dev > "$T/etc/x7game-release"
	lm_run --userapp demo
	echo X7_VERSION=v1.10 > "$T/etc/x7game-release"
	lm_ua Id=demo Name=Demo Entry=run.sh MinVersion=1.9
	lm_run --userapp demo
	mv "$T/away" "$T/etc/x7game-release"

	lm_case userapp-bad-files "a file that is refused: exit 3"
	lm_run --userapp demo
	mkdir -p "$SH_/apps/files"
	printf 'Id=files\nName=F\nEntry=run.sh\n' > "$SH_/apps/files/app.conf"
	lm_run --userapp files
	lm_ua Id=demo Name=Demo Entry=run.sh "$(printf '#%.0s' $(seq 8192))"
	lm_run --userapp demo
	printf 'Id=demo\nName=De\0mo\nEntry=run.sh\n' > "$SH_/apps/demo/app.conf"
	lm_run --userapp demo
	lm_ua Id=demo Name=Demo Entry=run.sh
	mv "$SH_/apps/demo/app.conf" "$SH_/apps/demo/real.conf"
	ln -s real.conf "$SH_/apps/demo/app.conf"
	lm_run --userapp demo
	# the link gone, or the next run is refused for it, not for the grants'
	rm "$SH_/apps/demo/app.conf" "$SH_/apps/demo/real.conf"
	lm_ua Id=demo Name=Demo Entry=run.sh
	mkdir -p "$T/boot/x7game/apps"
	ln -s /dev/null "$T/boot/x7game/apps/demo.perms"
	lm_run --userapp demo
	mv "$SH_/apps/demo" "$SH_/apps/real"
	ln -s real "$SH_/apps/demo"
	lm_run --userapp demo

	lm_case userapp-status "the box's own refusals (125, 126) and the app's status"
	lm_ua Id=demo Name=Demo Entry=run.sh
	for s in 125 126 9; do
		echo $s > "$T/exit.status"
		lm_run --userapp demo
	done

	lm_case userapp-common "colours and leftovers with a user app"
	lm_ua Id=demo Name=Demo Entry=run.sh
	printf 'fill=0a1B2c\ntrack=445566\ntext=FFFFFF\n' > "$RUN_/x7-accent.state"
	echo id=old > "$RUN_/x7-emu.port"
	lm_run --userapp demo
}

# --- ports ---------------------------------------------------------------------
lm_pt() {	# lm_pt <id> <exit status> <line>...: x7-portcfg's answer for a port
	local id=$1 rc_=$2
	shift 2
	echo "$rc_" > "$T/ports/$id.rc"
	if [ $# -gt 0 ]; then printf '%s\n' "$@"; fi > "$T/ports/$id"
}

lm_ports() {
	local s f

	lm_case port-libretro "a port that is a RetroArch core, with a private folder"
	lm_pt lr 0 result=ok 'name=A  "Port" %s' type=libretro binary=core.so 'content=data/the game.dat' argc=0
	mkdir -p "$SH_/saves/ports/lr/.config/retroarch"
	echo secret > "$SH_/saves/ports/lr/.config/retroarch/retroarch.cfg"
	lm_run --port lr

	lm_case port-libretro-no-content "a core without content, on a card that takes no config"
	lm_pt lr2 0 result=ok name=P type=libretro binary=core.so argc=0
	rm -rf "$SH_/system/retroarch"
	echo a-file > "$SH_/system/retroarch"
	lm_run --port lr2

	lm_case port-libretro-child "a core for a child: own saves, the menu shut"
	lm_pt lr 0 result=ok name=P type=libretro binary=core.so content=x.dat argc=0
	lm_run -e X7_SAVE_PROFILE=child --port lr

	lm_case port-native "a program with its own arguments"
	lm_pt nat 0 result=ok name=P type=native binary=bin/nat argc=8 arg=-x 'arg=a  b' 'arg=*' arg= 'arg=$HOME' \
		arg=6 arg=7 'arg=type=8'
	lm_run --port nat

	lm_case port-native-table "a program with X7 Game's table lines"
	lm_pt tabled 0 result=ok name=P type=native binary=run argc=0
	lm_run --port tabled
	lm_run -e X7_SAVE_PROFILE=child --port tabled
	lm_pt tabled 0 result=ok name=P type=native binary=run argc=1 arg=-own
	lm_run --port tabled
	lm_pt dos 0 result=ok name=P type=native binary=run argc=0
	lm_run --port dos

	lm_case port-no-table "no table in the image"
	rm "$T/usrshare/x7game/ports.txt"
	lm_pt tabled 0 result=ok name=P type=native binary=run argc=0
	lm_run --port tabled

	lm_case port-script "a launcher script: no table lines, an app's menu"
	lm_pt script.sh 0 result=ok name=P type=script 'binary=My Script.sh' argc=0
	lm_run --port script.sh
	lm_run -e X7_SAVE_PROFILE=child --port script.sh

	lm_case port-child-lists "child mode's lists: which ports start, which exit 6"
	lm_pt nat 0 result=ok name=P type=native binary=run argc=0
	for s in 'child=1' 'child=1|block_sys=ports' 'child=1|block_game=ports/nat' 'child=1|block_game=ports/other' \
		'child=1|block_game=ports/nat ' 'child=1| block_game=ports/nat' 'child=1|mode=allow' \
		'child=1|mode=allow|allow_sys=ports' 'child=1|mode=allow|allow_game=ports/nat' \
		'child=1|mode=allow|allow_sys=ports|allow_hide_game=ports/nat' \
		'child=1|mode=allow|block_sys=ports|allow_sys=ports' 'child=1|mode=other|block_sys=ports' \
		'child=0|block_sys=ports'; do
		tr '|' '\n' <<< "$s" > "$SEC_"
		echo "--- security: $s" >> "$T/got"
		lm_run --port nat
	done

	lm_case port-child-profile "the lists with a save profile, and without a security file"
	lm_pt nat 0 result=ok name=P type=native binary=run argc=0
	lm_secure child=0 block_game=ports/nat
	lm_run -e X7_SAVE_PROFILE=child --port nat
	lm_run -e X7_SAVE_PROFILE=../x --port nat
	rm "$SEC_"
	lm_run -e X7_SAVE_PROFILE=../x --port nat

	lm_case port-child-damaged "a security file that cannot be trusted lets no port through"
	lm_pt nat 0 result=ok name=P type=native binary=run argc=0
	for s in '' 'mode=block' 'child=1|pin_salt=00' 'child=1|pin_hash=xx' 'child=1|has_end=1' 'child=1|has_end=1|end=1' \
		'child=1|pin_salt=00112233445566778899aabbccddeeff'; do
		if [ -n "$s" ]; then tr '|' '\n' <<< "$s"; fi > "$SEC_"
		echo "--- security: $s" >> "$T/got"
		lm_run --port nat
	done
	echo "--- security: the same with a NUL, CR LF, a link, a folder, 1 MiB, only the .tmp" >> "$T/got"
	printf 'child=1\0\n' > "$SEC_"
	lm_run --port nat
	printf 'child=1\r\nblock_game=ports/nat\r\n' > "$SEC_"
	lm_run --port nat
	rm "$SEC_"
	echo child=1 > "$SEC_.real"
	ln -s security.real "$SEC_"
	lm_run --port nat
	rm "$SEC_"
	mkdir "$SEC_"
	lm_run --port nat
	rmdir "$SEC_"
	{ echo child=1; head -c 1048576 /dev/zero | tr '\0' '\n'; } > "$SEC_"
	lm_run --port nat
	rm "$SEC_"
	printf 'child=1\nblock_game=ports/nat\n' > "$SEC_.tmp"
	lm_run --port nat

	lm_case port-child-no-helper "no x7-childmode: no port starts"
	lm_pt nat 0 result=ok name=P type=native binary=run argc=0
	rm "$T/libexec/x7-childmode"
	lm_run --port nat
	lm_secure child=0
	lm_run --port nat

	lm_case port-invalid "a port that is refused: exit 7, the reason said"
	echo id=old > "$RUN_/x7-emu.port"
	for s in Upper .dot -dash a..b dot. a/b "a b" abcdefghijklmnopqrstuvwxyz1234567; do
		lm_run --port "$s"
	done
	lm_pt p 1 result=invalid 'reason=no "launch" in config.json'
	lm_run --port p
	lm_pt p 1 result=invalid
	lm_run --port p
	lm_pt p 3 result=arch reason=x86
	lm_run --port p
	lm_pt p 0
	lm_run --port p
	lm_pt p 139
	lm_run --port p
	lm_pt p 0 result=ok name=P type=other binary=run argc=0
	lm_run --port p
	lm_pt p 0 result=ok name=P type=native argc=0
	lm_run --port p
	lm_pt p 0 result=ok name=P type=native binary=run argc=2 arg=1
	lm_run --port p
	lm_pt p 0 result=ok name=P type=native binary=run argc=9 arg=1 arg=2 arg=3 arg=4 arg=5 arg=6 arg=7 arg=8 arg=9
	lm_run --port p

	lm_case port-missing "a port whose game files are missing: exit 8, all of them named"
	lm_pt p 2 result=missing missing=game.pak
	lm_run --port p
	lm_pt p 2 result=missing missing=game.pak 'missing=a or b'
	lm_run --port p
	lm_pt p 2 result=missing
	lm_run --port p

	lm_case port-no-config "a core's config cannot be written: exit 3"
	lm_pt lr 0 result=ok name=P type=libretro binary=core.so argc=0
	mkdir "$RUN_/x7-port.cfg"
	lm_run --port lr

	lm_case port-config-full "a core's config opens but takes no line: exit 3"
	lm_pt lr 0 result=ok name=P type=libretro binary=core.so argc=0
	lm_full x7-port.cfg
	lm_run --port lr
	lm_full

	lm_case port-status "the box's own refusals and the port's status (6 to 8 too)"
	lm_pt nat 0 result=ok name=P type=native binary=run argc=0
	for s in 125 126 6 8; do
		echo $s > "$T/exit.status"
		lm_run --port nat
	done
}

t_launchmatrix() {
	local f left
	LM_NAME=
	LM_SEEN=
	LM_CASES=0
	LM_RUNS=0
	lm_env
	left=$(cat "$T/x7-launch" "$T"/libexec/x7-launch-*.sh | sed "s|$T/|T./|g" |
		grep -nE '(^|[^][:alnum:]_./-])/(usr|run|share|boot|etc|tmp|proc)(/|[^[:alnum:]]|$)' |
		grep -vE '^[0-9]+:[[:space:]]*#|"/proc/\$p/cmdline"|partition at /share, so|cache_directory = "/tmp"')
	if [ -n "$left" ]; then
		echo "$left" | head
		bad "LAUNCH every path of x7-launch is moved under the test's folder"
		return
	fi
	ok "LAUNCH every path of x7-launch is moved under the test's folder"
	lm_common
	lm_games
	lm_nested
	lm_seconds
	lm_config
	lm_child
	lm_apps
	lm_userapps
	lm_ports
	lm_end
	check "LAUNCH nothing is left running" si_end "$T/"
	left=
	for f in "$LM_GOLDEN"/*.txt; do
		f=${f##*/}
		f=${f%.txt}
		# (the other echo's file: for another shell)
		case " $LM_SEEN " in *" ${f%.echo-escapes} "*|*" ${f%.echo-escapes}.echo-escapes "*) ;; *) left="$left $f" ;; esac
	done
	check "LAUNCH each golden file belongs to a case, each case has its own${left:+ (without a case:$left)}" \
		[ -z "$left" -a "$(printf '%s\n' $LM_SEEN | sort -u | wc -l)" = "$LM_CASES" ]
	echo "note: launch matrix [$SHN]: $LM_CASES cases, $LM_RUNS starts"
	if [ "${X7_LAUNCH_GOLDEN:-}" = write ]; then
		bad "LAUNCH golden files written, nothing compared: run again without X7_LAUNCH_GOLDEN"
	fi
}

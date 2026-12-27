#!/bin/sh
# X7 Game: the RetroArch config part of x7-launch: its games, its app, a port that is a core
#
# Sourced by x7-launch, by that kind of start alone (see "the parts" there).
# Functions and constants only: x7-launch calls nothing in it before it has
# seen the last line, so that a file cut short starts nothing. Keep that line
# the last one, and let no command run while the file is read.

# A RetroArch config that is safe to start with: RetroArch writes every input
# key when it saves (unbound ones as "nul"), so a copy without these two is
# missing, empty or cut short (X7DATA full or read-only). It writes its keys
# sorted, the video ones after the input ones: a save cut off after the
# buttons has no video_smooth (nor video_vsync, sorted after it; either will
# do, so that one of the lines deleted by hand does not reset the file).
cfg_ok() {
	grep -q '^input_player1_a_btn' "$1" 2>/dev/null &&
		grep -q '^input_exit_emulator_btn' "$1" 2>/dev/null &&
		grep -Eq '^video_(smooth|vsync)[[:space:]]*=' "$1" 2>/dev/null
}

# Small screens are drawn sharp-bilinear by default instead of in
# whole-number steps: x7fb prescales the core's frame by the largest whole
# factor that fits (nearest pixels) and the GMA's hardware filter does the
# small remaining step up to the aspect-correct window in 640x480. These are
# the ones that whole-number scaling leaves small. <system> is the game's
# folder under roms/; 0: sharp-bilinear, 1: the integer default.
ra_sharp_system() {	# <system> <emulator>
	case "$1" in
	# a small screen that is not 4:3: GBA 240x160, GB/GBC and Game Gear
	# 160x144, NGP 160x152, WonderSwan 224x144, Lynx 160x102, PICO-8
	# 128x128, TIC-80 240x136, LowRes NX 160x128
	gba|gb|gbc|gamegear|ngp|ngpc|wswan|wswanc|lynx|pico8) return 0 ;;
	tic80|lowresnx) return 0 ;;
	# too wide to fit twice: Virtual Boy 384x224, Intellivision 352x224,
	# Videopac 340x250, Amstrad CPC 384x272, VIC-20 352x184. (No CPU work
	# in these: the factor is 1, the GMA does it all)
	virtualboy|intellivision|o2em|amstradcpc|vic20) return 0 ;;
	esac
	# arcade goes by the emulator: CPS-1 and CPS-2 are 384x224 and many of
	# MAME's games upright, 224x288; the Neo Geo's 320x224 fits twice
	case "$2" in
	fbalpha2012_cps1|fbalpha2012_cps2|mame2000) return 0 ;;
	esac
	return 1
}

# The emulators that are a system's second choice: they keep their saves and
# states in saves/.cores/<emulator>/ (a child's: saves-<profile>/.cores/...),
# today's layout inside. One emulator cannot load another's states, and most
# cannot tell; so an emulator that is not a system's only one or its oldest
# must be here BEFORE an image has it, and must never leave the list (its
# saves would no longer be found). An emulator that is not here keeps
# saves/<system>/, as before there was a choice: at most one RetroArch core of
# a system may do that (the FB Alpha 2012 ones count as one: no set runs in
# two of them). The frontend has the same list (launch_emu.c), tests/seconds
# holds both together and against systems.txt.
ra_second() {	# <system> <emulator>
	case "$1:$2" in
	nes:quicknes|nes:nestopia) return 0 ;;
	fds:quicknes|fds:nestopia) return 0 ;;
	snes:snes9x2002|snes:snes9x2005_plus|snes:snes9x2010) return 0 ;;
	gb:gearboy|gb:tgbdual|gb:mgba) return 0 ;;
	gbc:gearboy|gbc:tgbdual|gbc:mgba) return 0 ;;
	gba:mgba|gba:vba_next) return 0 ;;
	mastersystem:gearsystem|mastersystem:genesis_plus_gx) return 0 ;;
	gamegear:gearsystem|gamegear:genesis_plus_gx) return 0 ;;
	sg1000:gearsystem|sg1000:genesis_plus_gx) return 0 ;;
	megadrive:genesis_plus_gx|segacd:genesis_plus_gx) return 0 ;;
	pcengine:mednafen_supergrafx|pcenginecd:mednafen_supergrafx) return 0 ;;
	lynx:mednafen_lynx) return 0 ;;
	psx:pcsx_rearmed) return 0 ;;
	neogeo:geolith) return 0 ;;
	pico8:fake08) return 0 ;;
	mame:mame2000|fbneo:mame2000) return 0 ;;
	amstradcpc:crocods) return 0 ;;
	c64:frodo) return 0 ;;
	esac
	return 1
}

# RetroArch puts a game's saves and states into a folder with the core's own
# name, below the folder that x7-launch gives it: saves/gba/gpSP/<game>.srm
# ("Sort Saves into Folders by Core Name", on unless the user turned it off).

# The second emulators that read the first one's battery save (.srm) as it
# is: the game's is copied to them once, at its first start there. A pair is
# listed only after a save of the first was loaded in the second. srm_from and
# srm_to: the folders with the two cores' names (tests/seconds has every
# core's; the image is built only with cores that have these names).
ra_srm_alike() {	# <system> <emulator>
	case "$1" in
	nes) srm_from=FCEUmm ;;
	snes) srm_from='Snes9x 2005' ;;
	gb|gbc) srm_from=Gambatte ;;
	gba) srm_from=gpSP ;;
	mastersystem|gamegear|megadrive) srm_from=PicoDrive ;;
	pcengine|pcenginecd) srm_from='Beetle PCE Fast' ;;
	psx) srm_from=PCSX-ReMIPSed ;;
	esac
	case "$1:$2" in
	nes:quicknes) srm_to=QuickNES ;;
	nes:nestopia) srm_to=Nestopia ;;
	snes:snes9x2002) srm_to='Snes9x 2002' ;;
	snes:snes9x2005_plus) srm_to='Snes9x 2005 Plus' ;;
	snes:snes9x2010) srm_to='Snes9x 2010' ;;
	gb:gearboy|gbc:gearboy) srm_to=Gearboy ;;
	gb:tgbdual|gbc:tgbdual) srm_to='TGB Dual' ;;
	gb:mgba|gbc:mgba|gba:mgba) srm_to=mGBA ;;
	# (VBA-Next looks for an EEPROM's data elsewhere in the file: such a
	# game starts without its save there, the others have theirs)
	gba:vba_next) srm_to='VBA Next' ;;
	mastersystem:gearsystem|gamegear:gearsystem) srm_to=Gearsystem ;;
	mastersystem:genesis_plus_gx|gamegear:genesis_plus_gx) srm_to='Genesis Plus GX' ;;
	megadrive:genesis_plus_gx) srm_to='Genesis Plus GX' ;;
	pcengine:mednafen_supergrafx|pcenginecd:mednafen_supergrafx) srm_to='Beetle SuperGrafx' ;;
	# (memory card 1; PCSX4All's cards are files of its own)
	psx:pcsx_rearmed) srm_to=PCSX-ReARMed ;;
	*) return 1 ;;
	esac
}

# Are saves/<folder>/<game>.* the ones of a game in roms/<system>/<folder>/?
# Before each such folder had saves of its own, they were there. A folder can
# have the name of a system (roms/gb/gbc): what is there is then the save of
# that system's own game, if it has one of this name.
ra_old_saves() {	# <folder> <the game's name>
	local f
	for f in "/share/roms/$1/$2".*; do
		test -e "$f" && return 1
	done
	return 0
}

# Is a battery save empty? RetroArch writes one each time a game is left, so
# a game that was only looked at has one too: nothing but the bytes its
# emulator fills the memory with (00 and FF; Snes9x takes 60, for some games
# 6B), or the formatted memory a disc emulator starts with. One that cannot
# be read is not empty.
ra_srm_empty() {	# <file>
	case "$(md5sum < "$1" 2>/dev/null)" in
	4899f80c65657f78035d962bfb5b3ef4*) return 0 ;;	# PlayStation card
	2c063b192787ac9e7528c0e2096fc034*) return 0 ;;	# PC Engine
	0c0dc69bd15bd1e70939a7cf9f4ed251*) return 0 ;;	# Mega CD (PicoDrive)
	esac
	tr '\377\140\153' '\000\000\000' < "$1" 2>/dev/null |
		cmp -s -n "$(wc -c < "$1" 2>/dev/null)" - /dev/zero 2>/dev/null
}

# Copy a save file into another save folder. Not 0: that failed, and the next
# start tries again; the game starts all the same.
ra_save_copy() {	# <file> <folder>
	local t=$2/.x7-copy

	# On the card before it gets the name: a half-written save under it
	# would be kept. (One name for all: what a power cut leaves, the next
	# copy replaces.)
	if mkdir -p "$2" 2>> "$LOG" &&
	   cp "$1" "$t" 2>> "$LOG" &&
	   sync &&
	   mv "$t" "$2/${1##*/}" 2>> "$LOG"; then
		echo "X7 Game: copied $1 to $2" >> "$LOG"
		return 0
	fi
	rm -f "$t" 2>/dev/null
	echo "X7 Game: could not copy $1 to $2: trying again at the next start" >> "$LOG"
	return 1
}

# The marker: this game's older saves were copied to that folder, so what is
# missing there later was deleted, and does not come back. After the copies
# are on the card: a power cut must not leave the marker without them. (true,
# not ":": a card that refuses would end the shell with that one)
ra_save_mark() {	# <the game's name> <folder>
	sync
	true 2>/dev/null > "$2/.x7-copied.$1"
}

# Copy a game's battery save from the first emulator (ra_srm_alike), once:
# only the .srm (states are the emulator's own, a clock file has its own
# format), and never over one that is there. But an empty one there gives way
# to a real one at any start, marker or not: the Game Switcher's place can be
# an older one with an empty battery save in it, and RetroArch writes that
# over the copy. Without a save to copy there is no marker: the first emulator
# may still make one before this one has its own.
ra_srm_copy() {	# <the game's name> <to: folder> <from: folder>...
	local b=$1 to=$2 own= d
	shift 2

	test -n "$b" || return 0
	# (no folders with the cores' names: the files are right in these)
	grep -qs '^sort_savefiles_enable = "false"' \
		"$SYS/retroarch/retroarch.cfg" && srm_from= srm_to=
	to=$to${srm_to:+/$srm_to}
	if test -e "$to/$b.srm"; then
		own=1
	elif test -e "$to/.x7-copied.$b"; then
		return 0
	fi
	for d; do
		d=$d${srm_from:+/$srm_from}
		if test -f "$d/$b.srm"; then
			if test -n "$own" && ! ra_srm_empty "$to/$b.srm"; then
				test -e "$to/.x7-copied.$b" ||
					ra_save_mark "$b" "$to"
				return 0
			fi
			own=
			if ! ra_srm_empty "$d/$b.srm"; then
				ra_save_copy "$d/$b.srm" "$to" &&
					ra_save_mark "$b" "$to"
				return 0
			fi
		fi
		# (the first emulator took the older ones over: one that is
		# not here was deleted)
		test -e "$d/.x7-copied.$b" && return 0
	done
}

# Copy a game's files (saves, states and their pictures) that are in one
# folder into another one, once. What is there stays, but an empty battery
# save gives way to a real one, as above, and the clock file with it. Whoever
# has a real save there already played on without the old one: the old
# automatic state (slot 99) is left out then, as the Game Switcher would load
# it, and its older battery save with it. (PCSX-ReMIPSed's second memory card
# has one name for all the games of a folder)
ra_old_copy() {	# <the game's name> <to: folder> <from: folder>
	local f n new once= own= take= seen= ok=1

	test -e "$2/.x7-copied.$1" && once=1
	# own: the battery save there is a real one (1) or an empty one (0)
	if test -e "$2/$1.srm" &&
	   { test -z "$once" || test -f "$3/$1.srm"; }; then
		own=1
		ra_srm_empty "$2/$1.srm" && own=0
	fi
	test "$own" = 0 && test -f "$3/$1.srm" &&
		! ra_srm_empty "$3/$1.srm" && take=1
	for f in "$3/$1".* "$3/pcsx-card2.mcd"; do
		test -f "$f" || continue
		n=${f##*/}
		new=
		test -z "$once" && ! test -e "$2/$n" && new=1
		case "$own:$n" in
		"0:$1.srm"|"0:$1.rtc") new=$take ;;
		"1:$1.rtc"|"1:$1.state99"|"1:$1.state99."*) new= ;;
		*:pcsx-card2.mcd)
			test -e "$2/$n" && ra_srm_empty "$2/$n" &&
				! ra_srm_empty "$f" && new=1 ;;
		"$own:$1.state"*) ;;
		"$own:$1."*.*) continue ;;	# of a game "<name>.v1"
		esac
		seen=1
		test -z "$new" || ra_save_copy "$f" "$2" || ok=
	done
	test -z "$once" && test -n "$seen" && test -n "$ok" &&
		ra_save_mark "$1" "$2"
	return 0
}

# Write the appended config that gives a sharp-bilinear system its picture
# (video_scale_integer off, video_smooth on: x7fb's sharp-bilinear mode), or
# remove it for any other system. It is appended after retroarch-fixed.cfg,
# which pins the integer default for every other game (RetroArch writes the
# settings in force back into retroarch.cfg on quit), and a game's or core's
# override saved in RetroArch's menu still wins. 0: done (also when it cannot
# be written: the game then starts with the integer default, logged), the
# caller appends the file only when it exists.
ra_scale_config() {	# <system> <emulator>
	local f=/run/x7-scale.cfg

	if ! ra_sharp_system "$1" "$2"; then
		rm -f "$f" 2>/dev/null
		return 0
	fi
	if ! printf '%s\n' \
		"# X7 Game: sharp-bilinear scaling for $1 (small screen), made by x7-launch" \
		'video_scale_integer = "false"' \
		'video_smooth = "true"' > "$f" 2>> "$LOG"; then
		rm -f "$f" 2>/dev/null
		echo "X7 Game: cannot write $f: $1 starts with the integer default" >> "$LOG"
	fi
	return 0
}

# Child mode's RetroArch: the lines that keep its own menu shut (see the
# RetroArch case below for why each is there)
ra_lock_lines() {
	echo 'config_save_on_exit = "false"'
	for b in menu_toggle close_content; do
		echo "input_${b} = \"nul\""
		echo "input_${b}_btn = \"nul\""
		echo "input_${b}_axis = \"nul\""
		echo "input_${b}_mbtn = \"nul\""
	done
	echo 'input_menu_toggle_gamepad_combo = "0"'
	echo 'input_autodetect_enable = "false"'
	echo 'quit_on_close_content = "1"'
	echo 'load_dummy_on_core_shutdown = "false"'
	echo 'pause_on_disconnect = "false"'
	echo 'network_cmd_enable = "false"'
	echo 'menu_show_load_content = "false"'
	echo 'menu_show_load_core = "false"'
	echo 'content_show_history = "false"'
	echo 'content_show_playlists = "false"'
	# a restarted instance has no content and opens at the main menu
	# (ra_restart_config): its Settings must not bring Load Content, the
	# playlists or the core loader back by turning the menu_show_ lines
	# above on again. Kiosk mode (no password) hides Settings. Only the
	# lines of a child's start are these: the adult's RetroArch app and
	# games never get them.
	echo 'kiosk_mode_enable = "true"'
}

# v1 -> v2 only adds pixel-exact scaling (integer steps, duplicate mode).
# Change those two keys in the user's file and keep everything else, through
# a temporary file so a full card can't leave a half-written config. 0: done
# (or nothing to do - cfg_ok creates the file from the defaults below),
# 1: refused, leave both the config and its version untouched.
ra_migrate_v1_v2() {
	local tmp=$CFG.mig

	test -f "$CFG" || return 0
	sed -e 's/^video_scale_integer[[:space:]]*=.*/video_scale_integer = "true"/' \
	    -e 's/^video_smooth[[:space:]]*=.*/video_smooth = "false"/' \
	    "$CFG" 2>> "$LOG" > "$tmp" || {
		rm -f "$tmp" 2>/dev/null
		return 1
	}
	grep -q '^video_scale_integer[[:space:]]*=' "$tmp" ||
		printf 'video_scale_integer = "true"\n' >> "$tmp" 2>> "$LOG"
	grep -q '^video_smooth[[:space:]]*=' "$tmp" ||
		printf 'video_smooth = "false"\n' >> "$tmp" 2>> "$LOG"
	if ! mv -f "$tmp" "$CFG" 2>> "$LOG"; then
		rm -f "$tmp" 2>/dev/null
		return 1
	fi
	return 0
}

# X7 Game's starting core options: the whole file where the user has none.
# Later only the lines that are missing there, at its end: those of the
# emulators a new system brought. What the file says of an option stays, and
# once a core has run, RetroArch keeps all of that core's options in it.
ra_core_options() {	# <the image's file> <the user's>
	local new

	if ! test -s "$2"; then
		cp "$1" "$2" 2>> "$LOG"
		return 0
	fi
	new=$(LC_ALL=C awk '
		{ k = $0; sub(/[ \t]*=.*/, "", k) }
		k !~ /^[a-z0-9]/ { next }
		FNR == NR { have[k] = 1; next }
		!(k in have)' "$2" "$1" 2>/dev/null)
	test -n "$new" || return 0
	# (whole and on the card before it takes the old one's place)
	if { cat "$2" && printf '\n%s\n' "$new"; } 2>> "$LOG" > "$2.new" &&
	   sync &&
	   mv -f "$2.new" "$2" 2>> "$LOG"; then
		echo "X7 Game: the starting options of new emulators are in $2" >> "$LOG"
	else
		rm -f "$2.new" 2>/dev/null
	fi
	return 0
}

# A core's own file of X7 Game's (a RetroArch override, the buttons of one),
# copied once, when the core's folder is made: RetroArch's menu can change or
# remove it, and a removed one is not copied back. A copy that fails (a full
# card) takes the folder with it, so the next start tries again.
ra_core_file() {	# <the image's file, named as the core> <where the folder is>
	local n=${1##*/} d
	d=$2/${n%.*}

	test -f "$1" && ! test -d "$d" && mkdir "$d" 2>> "$LOG" || return 0
	cp "$1" "$d/$n" 2>> "$LOG" && return 0
	rm -f "$d/$n"
	rmdir "$d" 2>/dev/null
	return 0
}

# The user's copy of the defaults (RetroArch saves menu changes into it),
# checked before every start; sets CFG. A bad copy is replaced through a
# temporary file, so a full card can't leave a half-written one in its
# place. If even that fails, RetroArch gets the read-only defaults: without
# a readable --config it ignores --appendconfig and shows no picture, and
# with an empty one no button works, not even quit.
ra_user_config() {
	RA=$SYS/retroarch
	mkdir -p "$RA/cache" "$RA/logs" "$RA/remaps" "$RA/playlists" 2>/dev/null
	DEF=/usr/share/x7game/retroarch.cfg
	CFG=$RA/retroarch.cfg
	ra_core_options /usr/share/x7game/retroarch-core-options.cfg \
		"$RA/retroarch-core-options.cfg"
	# PCSX-ReMIPSed: the picture at the PlayStation's 4:3 instead of in
	# whole-number steps (a PlayStation game's pixel shape changes with its
	# screen mode). DOSBox Pure: its menu and keyboard on a button this
	# console has
	for f in /usr/share/x7game/retroarch-overrides/*.cfg; do
		ra_core_file "$f" "$RA"
	done
	for f in /usr/share/x7game/retroarch-remaps/*.rmp; do
		ra_core_file "$f" "$RA/remaps"
	done
	# X7 Game's defaults have a version number (RetroArch drops comments
	# when it saves, so the version lives in its own file). Most changes
	# still need a full reset: the user's copy is kept as retroarch.cfg.old
	# and the new defaults are copied below. v1 -> v2 only adds integer
	# scaling and the duplicate mode, so it is migrated in place instead:
	# losing every button, audio and hotkey to turn on one video setting
	# would not be worth it.
	defver=
	userver=
	ra_migrated=1
	read -r defver 2>/dev/null < /usr/share/x7game/retroarch-defaults.version
	read -r userver 2>/dev/null < "$RA/defaults.version"
	if test -n "$defver" && test "$defver" != "$userver"; then
		if test "$userver" = 1 && test "$defver" = 2; then
			if ra_migrate_v1_v2; then
				echo "X7 Game: RetroArch defaults v1 -> v2: pixel-exact scaling migrated, the other settings are kept" >> "$LOG"
			else
				ra_migrated=0
				echo "X7 Game: could not migrate the v1 RetroArch config: it is left untouched" >> "$LOG"
			fi
		else
			if test -f "$CFG" && mv -f "$CFG" "$CFG.old" 2>> "$LOG"; then
				echo "X7 Game: new RetroArch defaults (version $defver): the old settings are in $CFG.old" >> "$LOG"
			fi
		fi
		if test "$ra_migrated" = 1; then
			# on the card before it takes the old one's place (the
			# config just written with it): an empty version file
			# would reset the config at the next start
			echo "$defver" > "$RA/defaults.version.new" 2>> "$LOG" &&
				sync &&
				mv -f "$RA/defaults.version.new" "$RA/defaults.version" 2>> "$LOG" ||
				rm -f "$RA/defaults.version.new"
		fi
	fi
	if ! cfg_ok "$CFG"; then
		echo "X7 Game: $CFG missing or damaged: copying the defaults" >> "$LOG"
		if cp "$DEF" "$CFG.new" 2>> "$LOG"; then
			# the rejected file is kept, once the defaults are there to
			# take its place (an empty one is not worth an older .old)
			if test -s "$CFG" && mv -f "$CFG" "$CFG.old" 2>> "$LOG"; then
				echo "X7 Game: the rejected settings are in $CFG.old" >> "$LOG"
			fi
			mv -f "$CFG.new" "$CFG" 2>> "$LOG"
		fi
		if ! cfg_ok "$CFG"; then
			rm -f "$CFG.new" 2>/dev/null
			echo "X7 Game: could not write $CFG: using $DEF, menu changes will not be kept" >> "$LOG"
			CFG=$DEF
		fi
	fi
}

# A restart of RetroArch's own ("Restart RetroArch": hidden by
# retroarch-fixed.cfg, but the menu can turn it back on in a session)
# execs the binary again with no arguments at all (RetroArch 1.22.2,
# frontend_unix_exec: execv(path, {path, NULL}) - same pid, no --config,
# no --appendconfig, no core or content). A start without --config reads
# the default file, $XDG_CONFIG_HOME/retroarch/retroarch.cfg
# ($HOME/.config/retroarch/retroarch.cfg without it), so this launch's
# whole config is mirrored there, and the restarted instance is then the
# same console - a child's menu stays shut, a save profile keeps its
# saves, the in-game menu's FIFO (stdin, inherited over the exec) still
# reaches it - and it can be left normally instead of holding the launch
# page up. A game is lost to the menu, as upstream intends; the entry is
# hidden, so this is only the way back if it is reached anyway.
#
# The mirror is the files in reverse order, last appended first and the
# main config last. Inside one file RetroArch's parser keeps the FIRST
# occurrence of a key (config_file_load_internal); --appendconfig files
# win over the main config and over earlier appends because each is
# loaded apart and overwrites the map (config_append_file). Reversing
# the concatenation gives a single file the same effective values.
# Returns non-zero (and removes the half-written mirror) if a file
# cannot be read, so the caller can leave the environment alone.
ra_restart_config() {	# <dest file> <main config> <appended files, | between, in --appendconfig order>
	ra_dest=$1
	ra_tmp=$ra_dest.tmp
	ra_ifs=$IFS
	# the user's whole config, secrets included: root's alone to read
	ra_um=$(umask)
	umask 077
	IFS='|'
	set -f
	ra_rev=
	for ra_f in $3; do
		test -n "$ra_f" && ra_rev="$ra_f${ra_rev:+|$ra_rev}"
	done
	{
		ra_ok=1
		for ra_f in $ra_rev; do
			test -n "$ra_f" && { cat "$ra_f" || ra_ok=0; }
		done
		cat "$2" || ra_ok=0
		test "$ra_ok" = 1
	} > "$ra_tmp" 2>> "$LOG"
	ra_rc=$?
	set +f
	IFS=$ra_ifs
	umask "$ra_um"
	if test "$ra_rc" != 0; then
		echo "X7 Game: cannot mirror the RetroArch config to $ra_dest" >> "$LOG"
		rm -f "$ra_tmp"
		return 1
	fi
	# (a leftover temp file of an earlier start keeps its old mode)
	chmod 600 "$ra_tmp" 2>> "$LOG" && mv -f "$ra_tmp" "$ra_dest" 2>> "$LOG"
}

# Everything RetroArch reads at this start, for a game or the app: sets CFG
# and APPEND.
ra_configure() {
	mkdir -p /share/saves /share/screenshots /share/bios /share/cheats 2>/dev/null
	# blueMSX reads its machines (the free C-BIOS ones, BIOS ROMs
	# included) and its ROM databases from the system folder: the
	# firmware's set (/usr/share/bluemsx) is copied there once, so MSX
	# games start without BIOS files of the user's. A Machines or
	# Databases folder already there is the user's and is kept.
	if test "$emu" = bluemsx; then
		for d in Machines Databases; do
			test -d "/share/bios/$d" ||
				cp -R "/usr/share/bluemsx/$d" /share/bios/ 2>> "$LOG"
		done
	fi
	# The per-system picture default: the game's system folder
	# (roms/<system>/..., also for a game in one of its sub-folders; a plain
	# name only: no empty, "." or ".." part, no quote or control character).
	# A small screen gets /run/x7-scale.cfg (sharp-bilinear: integer steps
	# off, smooth filter on); any other game, the app included, removes it.
	# It is appended right after retroarch-fixed.cfg (whose integer default
	# it overrides; overrides saved in RetroArch's menu still win).
	ra_sys=
	case "$rom" in
	/share/roms/*/*)
		ra_sys=${rom#/share/roms/}
		ra_sys=${ra_sys%%/*}
		case "$ra_sys" in
		''|.|..|*[!a-z0-9_-]*) ra_sys= ;;
		esac
		;;
	esac
	ra_scale_config "$ra_sys" "$emu"

	# A child profile keeps its saves and states away from the parent's:
	# same layout, another root. The profile config comes after the fixed
	# one, and RetroArch takes an appended file's keys over the main
	# config's (the last appended wins), so these win over both.
	#
	# Child mode (a save profile, or the security file) also keeps
	# RetroArch's own menu shut: its Load Content browses /share/roms and
	# would start any game, also one child mode blocks. Every way it
	# opens a menu here: the menu toggle (FN+X; also its keyboard key,
	# axis, mouse button and the pad combo, and an autoconfig profile's
	# toggle, which only counts with autodetection on), close content
	# (it goes to the menu unless set to quit), a core that shuts itself
	# down (the dummy core's menu), a pad that disconnects (pause opens
	# the menu) and the network command port. The stdin channel's
	# MENU_TOGGLE is the frontend's, which leaves Native Menu out in child
	# mode. Nothing of this may be saved into the parent's retroarch.cfg
	# on quit, so the child changes none of the parent's settings either.
	# And should the menu open some other way, it has no Load Content,
	# Load Core, history or playlists to start another game from. A game
	# that fails to load (a missing BIOS, a bad zip) ends RetroArch: it
	# was started with content on its command line and without
	# --load-menu-on-error, so it does not fall back to its menu
	# (retroarch_main_init, RetroArch 1.22.2).
	APPEND=/usr/share/x7game/retroarch-fixed.cfg
	test -f /run/x7-scale.cfg && APPEND=$APPEND"|/run/x7-scale.cfg"
	child=
	child_mode && child=1
	if test -n "$profile" || test -n "$child"; then
		# (the lines first, then one write, here and in the configs
		# below: of one echo after the other into the file only the
		# last one's result counts, and a full /run could leave the
		# save folders out without a word)
		ra_lines=$(
			echo "# X7 Game: ${profile:+save profile $profile, }${child:+child mode, }made by x7-launch"
			echo 'menu_show_restart_retroarch = "false"'
			if test -n "$profile"; then
				echo "savefile_directory = \"$PROFILE_SAVES\""
				echo "savestate_directory = \"$PROFILE_SAVES\""
				echo "screenshot_directory = \"$PROFILE_SAVES/screenshots\""
			fi
			if test -n "$child"; then
				ra_lock_lines
			fi
		)
		if ! printf '%s\n' "$ra_lines" > /run/x7-profile.cfg 2>/dev/null; then
			echo "X7 Game: cannot write /run/x7-profile.cfg: not starting with the parent's saves or open to the menu" >> "$LOG"
			exit 3
		fi
		APPEND=$APPEND"|/run/x7-profile.cfg"
	fi
	# A second emulator (ra_second) saves under .cores/<emulator>/ of the
	# same root, parent's or child's. After the profile's config, so it
	# wins over it. Without that folder nothing starts: RetroArch leaves a
	# savefile_directory that is no folder out, and would take the first
	# emulator's saves.
	saves_root=/share/saves
	test -n "$profile" && saves_root=$PROFILE_SAVES
	first_root=$saves_root
	second=
	rm -f /run/x7-cores.cfg
	if test -z "$app" && ra_second "$ra_sys" "$emu"; then
		second=1
		saves_root=$first_root/.cores/$emu
		if ! mkdir -p "$saves_root" 2>> "$LOG"; then
			echo "X7 Game: cannot create $saves_root: not starting with another emulator's saves" >> "$LOG"
			exit 3
		fi
		ra_lines=$(
			echo "# X7 Game: the saves of $emu, made by x7-launch"
			echo "savefile_directory = \"$saves_root\""
			echo "savestate_directory = \"$saves_root\""
			# Geolith asks the bios folder for the Neo Geo's BIOS,
			# FB Alpha the games' own: one neogeo.zip does for both
			if test "$emu" = geolith && ! test -e /share/bios/neogeo.zip &&
			   test -e /share/roms/neogeo/neogeo.zip; then
				echo 'system_directory = "/share/roms/neogeo"'
			fi
		)
		if ! printf '%s\n' "$ra_lines" > /run/x7-cores.cfg 2>/dev/null; then
			echo "X7 Game: cannot write /run/x7-cores.cfg: not starting with another emulator's saves" >> "$LOG"
			exit 3
		fi
		APPEND=$APPEND"|/run/x7-cores.cfg"
	fi
	# A game in a sub-folder of its system's folder (a category of the
	# Games page) keeps its saves and states in a folder of its own:
	# RetroArch sorts them by the name of the content's folder, and two
	# categories of one name ("Favorites", "Sonic") or a game's folder of
	# the name of a system's would share them, slot 99 (Resume, the
	# Switcher) included. A game at the top of its system's folder keeps
	# today's saves/<system>/. Last in APPEND, so it wins over the profile
	# and over retroarch-fixed.cfg, which turns the sorting back on for
	# every other game: RetroArch writes what was in force back into
	# retroarch.cfg when it quits, and this file's "false" must not stay
	# there.
	rm -f /run/x7-nested.cfg
	nest_dir=
	nest_lost=
	case "$rom" in
	/share/roms/?*/?*/?*)
		nest_rel=${rom#/share/roms/}
		nest_sys=${nest_rel%%/*}
		nest_rel=${nest_rel#*/}
		nest_dir=${nest_rel%/*}
		# a plain path only: no empty, "." or ".." part, no quote, no
		# control character (a newline would write a line of its own
		# into the config)
		case "/$nest_sys/$nest_rel/" in
		*//*|*/./*|*/../*|*\"*|*[[:cntrl:]]*) nest_dir= ;;
		esac
		;;
	esac
	if test -n "$nest_dir"; then
		nest_root=$saves_root
		nest_new=$nest_root/.folders/$nest_sys/$nest_dir
		if ! mkdir -p "$nest_new" 2>> "$LOG"; then
			# a card that is read-only or full: the game starts as
			# before (saves/<folder>/<game>.*; on such a card
			# nothing new is saved anyway), no other game's saves
			# are touched by the move
			echo "X7 Game: cannot create $nest_new: starting with the saves of the folder's name" >> "$LOG"
			nest_dir=
			nest_lost=1
		fi
	fi
	# (not into the folder's name alone: another system can have one of that
	# name, with a game of this one's)
	if test -n "$second" && test -z "$nest_lost" && ra_srm_alike "$ra_sys" "$emu"; then
		srm_base=${rom##*/}
		srm_base=${srm_base%.*}
		if test -z "$nest_dir"; then
			# (the folder RetroArch sorts by: the content's)
			srm_dir=${rom%/*}
			srm_dir=${srm_dir##*/}
			case "$srm_dir" in
			''|.|..) ;;
			*) ra_srm_copy "$srm_base" "$saves_root/$srm_dir" "$first_root/$srm_dir" ;;
			esac
		else
			# the first emulator's folder for it, or the one it had
			# before (its own copy, below, comes at its next start)
			set -- "$first_root/.folders/$nest_sys/$nest_dir"
			case "$nest_dir" in
			*/*) ;;
			*)
				! ra_old_saves "$nest_dir" "$srm_base" ||
					set -- "$1" "$first_root/$nest_dir"
				;;
			esac
			ra_srm_copy "$srm_base" "$nest_new" "$@"
		fi
	fi
	if test -n "$nest_dir"; then
		# the saves a game's folder had when it sat at the top of its
		# system's folder (saves/<folder's name>/<core's name>/<game>.*,
		# also the multi-disc folder of a game): copied, never moved,
		# only for a folder that was at the top (no unrelated folder's
		# saves are borrowed). Into folders of the same names, each with
		# a marker of its own: v0.5.0-rc2 looked only right in
		# saves/<folder's name>/, and has a marker in $nest_new for a
		# game whose saves it did not find
		# (a second emulator had none there)
		case "${second:+/}$nest_dir" in
		*/*) ;;
		*)
			nest_base=${rom##*/}
			nest_base=${nest_base%.*}
			nest_old=$nest_root/$nest_dir
			if test -d "$nest_old" &&
			   ra_old_saves "$nest_dir" "$nest_base"; then
				ra_old_copy "$nest_base" "$nest_new" "$nest_old"
				for d in "$nest_old"/*/; do
					d=${d%/}
					ra_old_copy "$nest_base" "$nest_new/${d##*/}" "$d"
				done
			fi
			;;
		esac
		ra_lines=$(
			echo "# X7 Game: a game in a sub-folder, made by x7-launch"
			echo 'sort_savefiles_by_content_enable = "false"'
			echo 'sort_savestates_by_content_enable = "false"'
			echo "savefile_directory = \"$nest_new\""
			echo "savestate_directory = \"$nest_new\""
		)
		if ! printf '%s\n' "$ra_lines" > /run/x7-nested.cfg 2>/dev/null; then
			echo "X7 Game: cannot write /run/x7-nested.cfg: not starting with the other games' saves" >> "$LOG"
			exit 3
		fi
		APPEND=$APPEND"|/run/x7-nested.cfg"
	fi
	ra_user_config
	# the default-config mirror a restart would read (see
	# ra_restart_config): under /run, gone at the next start and
	# written again then. XDG_CONFIG_HOME is set only when the mirror
	# is whole, so the first instance (started with --config, which
	# wins) is unaffected either way.
	ra_dir=/run/x7-retroarch
	rm -rf "$ra_dir"
	# the disks of an Amiga or Atari ST game that was killed: up to 15 MB
	# of memory (the Amiga and Atari ST cores remove them when a game ends)
	rm -rf /tmp/x7-disks
	if mkdir -p "$ra_dir/retroarch" 2>> "$LOG" &&
	   ra_restart_config "$ra_dir/retroarch/retroarch.cfg" "$CFG" "$APPEND"; then
		XDG_CONFIG_HOME=$ra_dir
		export XDG_CONFIG_HOME
	fi
}

x7_part=retroarch

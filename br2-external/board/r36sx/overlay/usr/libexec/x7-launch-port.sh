#!/bin/sh
# X7 Game: the port part of x7-launch: --port <id>
#
# Sourced by x7-launch, by that kind of start alone (see "the parts" there).
# Functions and constants only: x7-launch calls nothing in it before it has
# seen the last line, so that a file cut short starts nothing. Keep that line
# the last one, and let no command run while the file is read.

# --- a port: its config.json through x7-portcfg ---------------------------
PORTCFG=/usr/bin/x7-portcfg
# what each native port's run.sh sets, as data (the file says how)
PORTS_TABLE=/usr/share/x7game/ports.txt

# Before the log of this launch exists, as for a user app; the status is
# the port's (6 child mode, 7 invalid, 8 game files missing).
pt_refuse() {	# <exit status> <reason>
	refuse "$1" "port $port" "$2"
}

# Does child mode let this port start? The parent's lists as the frontend
# reads them, in the one reading of the security file (x7-childmode --port,
# whose header has the rules). Only its 0 is a yes: no answer from the
# helper starts nothing.
pt_child_allows() {
	"$CHILDMODE" --port "$port" "$UA_BOOT/security" > /dev/null 2>&1
}

# Everything that can refuse the port, child mode aside, before anything is
# touched; sets the pt_ values pt_start needs.
pt_check() {
	# the id rule (x7-portcfg's and x7-sandbox's): 1-32 of a-z 0-9 . _ -,
	# not starting with . or -, no "..", not ending with .
	case "$port" in
	[.-]*|*[!a-z0-9._-]*|*..*|*.)
		pt_refuse 7 "the id is not 1-32 of a-z 0-9 . _ -" ;;
	esac
	test ${#port} -le 32 || pt_refuse 7 "the id is longer than 32"
	mountpoint -q /share || pt_refuse 3 "no data partition at /share"
	# x7-portcfg checks config.json, the paths and the binary, and says
	# what it found one "key=value" per line; no value holds a line break,
	# and none is ever evaluated
	pt_out=$("$PORTCFG" --root /share "$port" 2>/dev/null)
	pt_rc=$?
	pt_result= pt_reason= pt_name= pt_type= pt_bin= pt_content=
	pt_argc=0 pt_n=0 pt_missing=
	pt_a1= pt_a2= pt_a3= pt_a4= pt_a5= pt_a6= pt_a7= pt_a8=
	while IFS= read -r line; do
		case "$line" in
		result=*) pt_result=${line#result=} ;;
		reason=*) pt_reason=${line#reason=} ;;
		name=*) pt_name=${line#name=} ;;
		type=*) pt_type=${line#type=} ;;
		binary=*) pt_bin=${line#binary=} ;;
		content=*) pt_content=${line#content=} ;;
		argc=*) pt_argc=${line#argc=} ;;
		missing=*) pt_missing=$pt_missing${pt_missing:+, }${line#missing=} ;;
		arg=*)
			pt_n=$((pt_n + 1))
			v=${line#arg=}
			case $pt_n in
			1) pt_a1=$v ;; 2) pt_a2=$v ;; 3) pt_a3=$v ;; 4) pt_a4=$v ;;
			5) pt_a5=$v ;; 6) pt_a6=$v ;; 7) pt_a7=$v ;; 8) pt_a8=$v ;;
			esac
			;;
		esac
	done <<EOF
$pt_out
EOF
	case "$pt_rc:$pt_result" in
	0:ok) ;;
	2:missing) pt_refuse 8 "game files missing: ${pt_missing:-?}" ;;
	1:invalid) pt_refuse 7 "${pt_reason:-invalid config.json}" ;;
	3:arch) pt_refuse 7 "not a port for this console: ${pt_reason:-?}" ;;
	*) pt_refuse 7 "config.json could not be checked (x7-portcfg status $pt_rc)" ;;
	esac
	case "$pt_type" in
	native|libretro|script) ;;
	*) pt_refuse 7 "no launch type" ;;
	esac
	test -n "$pt_bin" && test "$pt_argc" = "$pt_n" && test "$pt_n" -le 8 ||
		pt_refuse 7 "x7-portcfg's answer is not complete"
}

# A port: x7-sandbox runs it as "apps" (the core or program is code from
# the card), with its folder and its save folder; the pid and the id are
# written as for a user app, plus /run/x7-emu.port (id= and type=) for the
# frontend's in-game menu: a libretro port is a RetroArch game there (save
# states, cheats), a native one an app (Continue, Exit), and so is a launcher
# script, which says type=native there. Not
# /run/x7-emu.app: that would make the menu leave the states out.
pt_start() {
	PT_DIR=/share/roms/ports/$port
	if test -n "$profile"; then
		PT_SAVES=$DATA/saves-$profile/ports/$port
	else
		PT_SAVES=$DATA/saves/ports/$port
	fi
	echo "X7 Game: port $port: $pt_type, ${pt_bin}${pt_content:+ with $pt_content}" >> "$LOG"
	set -- --port "$pt_type"
	test -n "$profile" && set -- "$@" --saves-profile "$profile"
	# X7 Game's table: this port's lines, {port} made its folder;
	# x7-sandbox checks every value again. Either kind of port: private=
	# (folders a child gets of its own); a native one: all the rest too.
	# A launcher script has no line there: it sets its own environment
	pt_set=
	if test "$pt_type" != script; then
		pt_set=$(LC_ALL=C awk -v id="$port" -v pd="$PT_DIR" '
			{ sub(/\r$/, "") }
			/^[ \t]*(#|$)/ || $1 != id { next }
			{
				v = $0
				sub(/^[ \t]*[^ \t]+[ \t]+/, "", v)
				gsub(/[{]port[}]/, pd, v)
				print v
			}' "$PORTS_TABLE" 2>/dev/null)
	fi
	pt_targs=
	while IFS= read -r line; do
		case "$line" in
		private=*) set -- "$@" --private "${line#private=}" ;;
		cwd=*) test "$pt_type" = native && set -- "$@" --cwd "${line#cwd=}" ;;
		home=*) test "$pt_type" = native && set -- "$@" --home "${line#home=}" ;;
		mkdir=*) test "$pt_type" = native && set -- "$@" --mkdir "${line#mkdir=}" ;;
		env=*) test "$pt_type" = native && set -- "$@" --env "${line#env=}" ;;
		args=*) test "$pt_type" = native && pt_targs=${line#args=} ;;
		esac
	done <<EOF
$pt_set
EOF
	test -n "$pt_set" &&
		echo "X7 Game: port $port: X7 Game's settings: $(printf '%s' "$pt_set" | tr '\n' ' ')" >> "$LOG"
	if test "$pt_type" = libretro; then
		ra_user_config
		ra_which=user
		test "$CFG" = "$DEF" && ra_which=default
		# RetroArch's folders for this port, over the user's config and
		# the fixed one (the last appended file wins): its saves,
		# states, screenshots, core options, remaps and cheats in the
		# save folder, its system files in its own folder (where the
		# collection's cores look for them), nothing in the user's
		# RetroArch folder, which the box does not show, and nothing
		# saved on quit (the box holds a copy of the config)
		# (one write, as in x7-launch-retroarch.sh: all of it or an error)
		ra_lines=$(
			echo "# X7 Game: port $port${profile:+, save profile $profile}, made by x7-launch"
			echo 'config_save_on_exit = "false"'
			echo 'menu_show_restart_retroarch = "false"'
			echo "savefile_directory = \"$PT_SAVES\""
			echo "savestate_directory = \"$PT_SAVES\""
			echo "screenshot_directory = \"$PT_SAVES/screenshots\""
			echo "system_directory = \"$PT_DIR\""
			echo "core_options_path = \"$PT_SAVES/retroarch-core-options.cfg\""
			echo "input_remapping_directory = \"$PT_SAVES/remaps\""
			echo "playlist_directory = \"$PT_SAVES/playlists\""
			echo "content_history_path = \"$PT_SAVES/content_history.lpl\""
			echo 'history_list_enable = "false"'
			echo 'cache_directory = "/tmp"'
			echo "log_dir = \"$PT_SAVES/logs\""
			echo "rgui_config_directory = \"$PT_SAVES\""
			echo "rgui_browser_directory = \"$PT_DIR\""
			echo "cheat_database_path = \"$PT_SAVES/cheats\""
			if child_mode; then
				ra_lock_lines
			fi
		)
		if ! printf '%s\n' "$ra_lines" > /run/x7-port.cfg 2>/dev/null; then
			echo "X7 Game: cannot write /run/x7-port.cfg: not starting" >> "$LOG"
			exit 3
		fi
		# A restart execs RetroArch with no arguments (see
		# ra_restart_config). The mirror of this launch's config for
		# it is made by x7-sandbox, in the box's own /run, from the
		# user's config WITHOUT the secrets it filters out for the
		# box (XDG_CONFIG_HOME points there). It is NOT written here:
		# the port's save folder is the port's, its code reads it and
		# it stays on the card, and the user's whole retroarch.cfg
		# holds the RetroAchievements and netplay logins and tokens.
		# An older start's copy in the save folder is removed.
		rm -f "$PT_SAVES/.config/retroarch/retroarch.cfg" \
			"$PT_SAVES/.config/retroarch/retroarch.cfg.tmp" 2>/dev/null
		set -- "$@" --ra-config "$ra_which" -- "$port" "$pt_bin"
		test -n "$pt_content" && set -- "$@" "$pt_content"
	else
		set -- "$@" -- "$port" "$pt_bin"
		if test "$pt_n" -gt 0; then
			n=0
			for a in "$pt_a1" "$pt_a2" "$pt_a3" "$pt_a4" "$pt_a5" "$pt_a6" \
				"$pt_a7" "$pt_a8"; do
				n=$((n + 1))
				test "$n" -le "$pt_n" && set -- "$@" "$a"
			done
		else
			# the table's words (config.json gives none); no globbing
			set -f
			for a in $pt_targs; do
				set -- "$@" "$a"
			done
			set +f
		fi
	fi
	echo $$ > "$APP_PID" 2>/dev/null
	pt_menu=$pt_type
	test "$pt_type" = script && pt_menu=native
	printf 'id=%s\ntype=%s\n' "$port" "$pt_menu" > /run/x7-emu.port 2>/dev/null
	box_exec "$@"
}

x7_part=port

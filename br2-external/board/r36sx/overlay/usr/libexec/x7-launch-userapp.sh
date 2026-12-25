#!/bin/sh
# X7 Game: the user app part of x7-launch: --userapp <id>
#
# Sourced by x7-launch, by that kind of start alone (see "the parts" there).
# Functions and constants only: x7-launch calls nothing in it before it has
# seen the last line, so that a file cut short starts nothing. Keep that line
# the last one, and let no command run while the file is read.

# --- a user app: its manifest and the user's grants ------------------------
BUILTIN_APPS=/usr/share/x7game/apps
RELEASE=/etc/x7game-release

# Before the log of this launch exists, as for a game: the reason goes to
# the console's stderr and to last-game.log, which then holds only this.
ua_refuse() {
	refuse 3 "user app $userapp" "$1"
}

# The manifest (docs/APP-PLATFORM.md 1.2), checked line by line. Prints
# "ok" and then one value per line in a fixed order: Name, Entry, the
# number of Args and four argument lines, the Permissions (space
# separated, known ones only), Root (1 for "ask"), Author, Version,
# MinVersion. Or one line "bad <reason>". No value is ever evaluated.
ua_manifest() {	# <app.conf> <folder name>
	LC_ALL=C awk -v want="$2" '
	function trim(s) {
		sub(/^[ \t]+/, "", s)
		sub(/[ \t]+$/, "", s)
		return s
	}
	function bad(why) {
		print "bad " why
		failed = 1
		exit
	}
	# a relative path of plain names: no "/" first, no "." or "..",
	# no empty name, no name starting with "-"
	function entry_ok(e,   n, i, c) {
		if (e == "" || length(e) > 120)
			return 0
		n = split(e, c, "/")
		for (i = 1; i <= n; i++)
			if (c[i] !~ /^[A-Za-z0-9._+-]+$/ || c[i] == "." ||
			    c[i] == ".." || substr(c[i], 1, 1) == "-")
				return 0
		return 1
	}
	{
		line = $0
		sub(/\r$/, "", line)
		t = line
		gsub(/\t/, " ", t)
		if (t ~ /[[:cntrl:]]/)
			bad("control character on line " NR)
		s = trim(line)
		if (s == "" || substr(s, 1, 1) == "#")
			next
		eq = index(s, "=")
		if (!eq)
			next
		k = trim(substr(s, 1, eq - 1))
		if (length(k) > 32)
			bad("a key longer than 32 bytes on line " NR)
		kv[k] = trim(substr(s, eq + 1))
		has[k] = 1
	}
	END {
		if (failed)
			exit
		if (!has["Id"])
			bad("no Id")
		if (kv["Id"] != want)
			bad("Id is not the folder name")
		if (!has["Name"] || kv["Name"] == "" || length(kv["Name"]) > 64)
			bad("Name missing or longer than 64 bytes")
		if (!entry_ok(kv["Entry"]))
			bad("Entry missing or not a plain relative path in the folder")
		nargs = 0
		if (kv["Args"] != "")
			nargs = split(kv["Args"], a, /[ \t]+/)
		if (nargs > 4)
			bad("more than 4 Args")
		for (i = 1; i <= nargs; i++)
			if (length(a[i]) > 256)
				bad("an argument longer than 256 bytes")
		known = " storage.games storage.saves storage.photos storage.music" \
			" storage.video storage.books storage.other display input" \
			" audio settings "
		perms = ""
		np = split(kv["Permissions"], p, ",")
		for (i = 1; i <= np; i++) {
			w = trim(p[i])
			if (w != "" && index(known, " " w " ") &&
			    !index(" " perms " ", " " w " "))
				perms = perms (perms == "" ? "" : " ") w
		}
		mv = kv["MinVersion"]
		if (mv != "" && mv !~ /^[0-9]+(\.[0-9]+)*$/)
			bad("MinVersion is not a version (like 1.2)")
		print "ok"
		print kv["Name"]
		print kv["Entry"]
		print nargs
		for (i = 1; i <= 4; i++)
			print (i <= nargs ? a[i] : "")
		print perms
		print (kv["Root"] == "ask" ? 1 : 0)
		print kv["Author"]
		print kv["Version"]
		print mv
	}' "$1"
}

# The grants the user gave, /boot/x7game/apps/<id>.perms (written by the
# frontend; Key=Value, the last one wins). Prints one line per key in a
# fixed order: root (1 or 0), root_author (64 hex digits or empty), the
# seven storage areas (ro, rw or empty), display, input, audio, settings
# (1 or 0). Anything not exactly a grant is no grant.
ua_grants() {	# <file>
	LC_ALL=C awk '
	{
		sub(/\r$/, "")
		eq = index($0, "=")
		if (!eq || substr($0, 1, 1) == "#")
			next
		v[substr($0, 1, eq - 1)] = substr($0, eq + 1)
	}
	END {
		print (v["root"] == "1" ? 1 : 0)
		print (v["root_author"] ~ /^[0-9a-f]+$/ && \
		       length(v["root_author"]) == 64 ? v["root_author"] : "")
		n = split("games saves photos music video books other", s, " ")
		for (i = 1; i <= n; i++) {
			m = v["storage." s[i]]
			print (m == "ro" || m == "rw" ? m : "")
		}
		n = split("display input audio settings", f, " ")
		for (i = 1; i <= n; i++)
			print (v[f[i]] == "1" ? 1 : 0)
	}' "$1"
}

# The digest of a whole app folder, for the root fingerprint: the SHA-256 of
# the list of every plain file, one line "<sha256>  <bytes>  <path>" each,
# sorted by path (C locale), paths relative to the folder. Covering every
# file, not only the entry, is what makes "an update loses root" true for a
# script entry that runs other files. Fails (no digest, so no root) for a
# folder holding anything but plain files and folders (a link could point
# anywhere), a name with a control character or a backslash (a line break
# could forge the list, and sha256sum writes such names escaped), or more
# than 1000 files or 32 MiB, which would take too long to read at each start.
# The limits are checked from the file system's sizes before anything is
# read; the sizes and the hashes then come from one pass each (find -exec
# ... {} +: a few processes, not two per file).
#
# NOT one snapshot: the digest comes from separate walks with no fd held,
# so a writer that can reach /share/apps (uid 1000, which X7DATA is mounted
# for) and that changes a file after it was hashed and before x7-sandbox
# opens it runs its new bytes under the grant checked against the old ones.
# The window needs a writer concurrent with this launch, and it is the
# frontend's grant (made against the same fingerprint) plus the user's
# decision, not the app's own: one app runs at a time, so the app being
# started cannot be the writer. Closing it would mean copying the folder
# into a private directory and starting that copy, which changes what
# "the app's folder" is; it is worth doing only with the frontend's grant
# path changed in step.
ua_folder_sum() {	# <folder>
	(
		cd "$1" 2>/dev/null || exit 1
		ctl=$(printf '\001-\037')
		sep=$(printf '\001')
		test -z "$(find . ! -type f ! -type d 2>/dev/null | head -n 1)" || exit 1
		test -z "$(find . -name "*[$ctl]*" 2>/dev/null | head -n 1)" || exit 1
		test -z "$(find . -name '*\\*' 2>/dev/null | head -n 1)" || exit 1
		n=$(find . -type f 2>/dev/null | wc -l)
		test "$n" -le 1000 2>/dev/null || exit 1
		test -z "$(find . -type f -size +32768k 2>/dev/null | head -n 1)" || exit 1
		kb=$(du -sk . 2>/dev/null | cut -f1)
		# (the folders' own blocks on top of 32 MiB of files)
		test "$kb" -le 33792 2>/dev/null || exit 1
		sizes=$(find . -type f -exec wc -c {} + 2>/dev/null) || exit 1
		# one line per file, "<path><sep><sha256>  <bytes>  <path without ./>",
		# sorted on the path, then the path cut off; x7-bad for a file
		# without a size or a total over 32 MiB
		# (the sizes through the environment: an awk -v value has its
		# backslashes and line breaks treated differently by each awk)
		list=$(find . -type f -exec sha256sum {} + 2>/dev/null |
			X7_SIZES=$sizes LC_ALL=C awk -v sep="$sep" '
			BEGIN {
				n = split(ENVIRON["X7_SIZES"], l, "\n")
				for (i = 1; i <= n; i++) {
					line = l[i]
					sub(/^[ \t]+/, "", line)
					s = line
					sub(/[ \t].*/, "", s)
					p = line
					sub(/^[0-9]+[ \t]/, "", p)
					if (substr(p, 1, 2) == "./") {
						size[p] = s
						total += s
					}
				}
			}
			{
				h = $1
				p = $0
				sub(/^[0-9a-f]+  /, "", p)
				if (!(p in size))
					bad = 1
				print p sep h "  " size[p] "  " substr(p, 3)
			}
			END {
				if (bad || total > 33554432)
					print "x7-bad"
			}' | LC_ALL=C sort -t "$sep" -k1,1 | cut -d "$sep" -f2-)
		test -n "$list" || exit 1
		printf '%s\n' "$list" | grep -qx x7-bad && exit 1
		printf '%s\n' "$list" | sha256sum | cut -d' ' -f1
	)
}

# one setting of x7-settings.cfg, read as the frontend's sysconf does: the
# last "key=value" line wins, blanks round key and value and a CR at the
# end are not part of them, "#" and ";" start comments
ua_setting() {	# <file> <key>
	LC_ALL=C awk -v want="$2" '
	{
		sub(/\r$/, "")
		s = $0
		sub(/^[ \t]+/, "", s)
		c = substr(s, 1, 1)
		eq = index(s, "=")
		if (c == "#" || c == ";" || !eq)
			next
		k = substr(s, 1, eq - 1)
		sub(/[ \t]+$/, "", k)
		if (k != want)
			next
		v = substr(s, eq + 1)
		sub(/^[ \t]+/, "", v)
		sub(/[ \t]+$/, "", v)
		val = v
	}
	END { print val }' "$1" 2>/dev/null
}

# a boot copy (theme, language) read as the frontend's theme_boot() and
# i18n_boot() read it: the first 15 bytes, blanks, CR and LF at the end
# dropped; a line break inside stays, so "dark" then more is not "dark"
ua_bootfile() {	# <file>
	head -c 15 "$1" 2>/dev/null | LC_ALL=C awk 'BEGIN { RS = "\001" }
		{ s = s $0 } END { sub(/[ \t\r\n]+$/, "", s); printf "%s", s }'
}

# "is MinVersion newer than this image": dotted numbers; a build whose
# version is not one (a "dev" build) runs everything
ua_too_new() {	# <MinVersion>
	test -n "$1" || return 1
	img=$(sed -n 's/^X7_VERSION=//p' "$RELEASE" 2>/dev/null)
	img=${img#v}
	case "$img" in
	''|*[!0-9.]*) return 1 ;;
	esac
	LC_ALL=C awk -v need="$1" -v have="$img" 'BEGIN {
		n = split(need, a, "."); m = split(have, b, ".")
		for (i = 1; i <= (n > m ? n : m); i++) {
			x = (i <= n ? a[i] + 0 : 0); y = (i <= m ? b[i] + 0 : 0)
			if (x != y)
				exit !(x > y)
		}
		exit 1
	}'
}

# Everything that can refuse the app, before anything is touched, and what
# ua_start needs: the manifest's values, ua_args, ua_root and the look.
ua_check() {
	mountpoint -q /share || ua_refuse "no data partition at /share"
	# a built-in app's id belongs to the built-in (the in-game menu and
	# the tab find apps by id)
	test -e "$BUILTIN_APPS/$userapp.app" &&
		ua_refuse "the id is a built-in app's"
	UA_DIR=/share/apps/$userapp
	UA_CONF=$UA_DIR/app.conf
	# no link anywhere on the way: a link on the card could point at
	# another app or out of X7DATA (x7-sandbox checks this again)
	if test -L /share/apps || test -L "$UA_DIR" || test -L "$UA_CONF" ||
	   ! test -d "$UA_DIR" || ! test -f "$UA_CONF"; then
		ua_refuse "no $UA_CONF"
	fi
	size=$(wc -c < "$UA_CONF" 2>/dev/null | tr -d ' ')
	case "$size" in
	''|*[!0-9]*) ua_refuse "cannot read $UA_CONF" ;;
	esac
	test "$size" -le 8192 || ua_refuse "app.conf is larger than 8 KiB"
	nonul=$(tr -d '\000' < "$UA_CONF" | wc -c | tr -d ' ')
	test "$nonul" = "$size" || ua_refuse "app.conf holds a NUL byte"
	ua_out=$(ua_manifest "$UA_CONF" "$userapp" 2>&1) ||
		ua_refuse "cannot read $UA_CONF"
	{
		IFS= read -r ua_status
		IFS= read -r ua_name
		IFS= read -r ua_entry
		IFS= read -r ua_nargs
		IFS= read -r ua_a1
		IFS= read -r ua_a2
		IFS= read -r ua_a3
		IFS= read -r ua_a4
		IFS= read -r ua_perms
		IFS= read -r ua_wants_root
		IFS= read -r ua_author
		IFS= read -r ua_version
		IFS= read -r ua_minver
	} <<EOF
$ua_out
EOF
	case "$ua_status" in
	ok) ;;
	bad\ *) ua_refuse "app.conf: ${ua_status#bad }" ;;
	*) ua_refuse "cannot read $UA_CONF" ;;
	esac
	ua_too_new "$ua_minver" &&
		ua_refuse "needs X7 Game $ua_minver or newer"

	# what is in effect: asked for in the manifest AND granted
	g_root=0 g_author= g_games= g_saves= g_photos= g_music= g_video=
	g_books= g_other= g_display=0 g_input=0 g_audio=0 g_settings=0
	UA_PERMS=$UA_BOOT/apps/$userapp.perms
	if test -L "$UA_PERMS"; then
		ua_refuse "$UA_PERMS is a link"
	elif test -f "$UA_PERMS"; then
		ua_g=$(ua_grants "$UA_PERMS") || ua_refuse "cannot read $UA_PERMS"
		# grants belong to the app that got them: app= is appperm.c's
		# SHA-256 of Name and Author (its first 63 bytes), which an
		# update keeps. Another app under this id gets none of them. A
		# file from before app= counts; the frontend records it.
		ua_for=$(LC_ALL=C awk '{ sub(/\r$/, "") } /^app=/ { v = $0 }
			END { print v }' "$UA_PERMS") ||
			ua_refuse "cannot read $UA_PERMS"
		ua_tag=$(printf '%s\n%s\n' "$ua_name" \
			"$(printf '%s' "$ua_author" | head -c 63)" | sha256sum)
		test -z "$ua_for" || test "$ua_for" = "app=${ua_tag%% *}" ||
			ua_g=
		{
			read -r g_root
			read -r g_author
			read -r g_games
			read -r g_saves
			read -r g_photos
			read -r g_music
			read -r g_video
			read -r g_books
			read -r g_other
			read -r g_display
			read -r g_input
			read -r g_audio
			read -r g_settings
		} <<EOF
$ua_g
EOF
	fi
	# (the words come from ua_manifest's fixed list: no quoting needed)
	ua_args=
	for p in $ua_perms; do
		m=
		case "$p" in
		storage.games) m=$g_games ;;
		storage.saves) m=$g_saves ;;
		storage.photos) m=$g_photos ;;
		storage.music) m=$g_music ;;
		storage.video) m=$g_video ;;
		storage.books) m=$g_books ;;
		storage.other) m=$g_other ;;
		display) test "$g_display" = 1 && ua_args="$ua_args --display" ;;
		input) test "$g_input" = 1 && ua_args="$ua_args --input" ;;
		audio) test "$g_audio" = 1 && ua_args="$ua_args --audio" ;;
		settings) test "$g_settings" = 1 && ua_args="$ua_args --settings" ;;
		esac
		case "$m" in
		ro|rw) ua_args="$ua_args --area ${p#storage.}:$m" ;;
		esac
	done
	# Root: offered by the manifest, granted by the user for exactly
	# this app as it was then (Id, Author, Entry, Version, Args and every
	# file in its folder: any update, or another app put in the folder,
	# loses the grant), and never in child mode, where the app runs boxed
	# with its other grants. Args are the words joined by one space.
	ua_root=
	ua_root_note=
	if test "$ua_wants_root" = 1 && test "$g_root" = 1; then
		ua_argline=
		n=0
		for a in "$ua_a1" "$ua_a2" "$ua_a3" "$ua_a4"; do
			n=$((n + 1))
			test "$n" -le "$ua_nargs" && ua_argline=${ua_argline:+$ua_argline }$a
		done
		if ua_child_mode; then
			ua_root_note="root granted, but not in child mode: boxed"
		elif test "$(printf '%s' "$ua_author" | wc -c)" -gt 63 ||
		     test "$(printf '%s' "$ua_version" | wc -c)" -gt 31; then
			# the frontend (appperm.c) reads these fields into 63 and
			# 31 bytes and cannot hash what it cuts: both sides
			# refuse root rather than disagree about the fingerprint
			ua_root_note="root not possible: Author or Version too long: boxed"
		elif ! ua_dirsum=$(ua_folder_sum "$UA_DIR"); then
			ua_root_note="root granted, but the app's folder cannot be checked (a link or a special file in it, a line break in a name, or more than 1000 files or 32 MiB): boxed"
		else
			fp=$(printf '%s\n%s\n%s\n%s\n%s\n%s\n' "$userapp" "$ua_author" \
				"$ua_entry" "$ua_version" "$ua_argline" "$ua_dirsum" | sha256sum)
			fp=${fp%% *}
			if test -n "$g_author" && test "$fp" = "$g_author"; then
				ua_root=1
			else
				ua_root_note="root granted to another version of this app: boxed"
			fi
		fi
	fi

	# The look x7ui draws with, which it cannot read inside the box: as
	# the frontend, x7-settings.cfg when it can be read (theme=, language=;
	# light and en when a key is missing), else the boot partition's
	# copies. Anything but a known value is the default.
	# (over 1 MiB the frontend does not read the file either)
	ua_cfg=$SYS/x7-settings.cfg
	size=$(wc -c < "$ua_cfg" 2>/dev/null | tr -d ' ')
	case "$size" in
	''|*[!0-9]*) size=-1 ;;
	esac
	if test -f "$ua_cfg" && test -r "$ua_cfg" && test "$size" -ge 0 &&
	   test "$size" -le 1048576; then
		t=$(ua_setting "$ua_cfg" theme)
		l=$(ua_setting "$ua_cfg" language)
	else
		t=$(ua_bootfile "$UA_BOOT/theme")
		l=$(ua_bootfile "$UA_BOOT/language")
	fi
	ua_theme=light
	test "$t" = dark && ua_theme=dark
	ua_lang=en
	# the ids must match the frontend's LANGS (tools/i18n/gen.py), or a
	# chosen language would silently fall back to en for user card apps
	case "$l" in
	en|pt-BR|zh-CN|ru|de|it|fr|es|ja|ar|id|tl|vi|th|cnr|uk) ua_lang=$l ;;
	esac
}

# A user app: the same short in-app menu as a built-in one (its id never
# equals a built-in's, see above), the pid for Settings > Apps and for the
# one-at-a-time check (x7-launch's pid is x7-sandbox's after the exec; when
# it was started as a process group leader, a job of the USB shell,
# x7-sandbox puts its child's pid there instead, the x7-sandbox that leads
# the app's session - app_running() still finds an x7-sandbox), then the
# box. stdin, the log and the session are set up as for a game.
ua_start() {
	echo "$userapp" > /run/x7-emu.app 2>/dev/null
	echo $$ > "$APP_PID" 2>/dev/null
	echo "X7 Game: user app $userapp: ${ua_name}${ua_version:+ $ua_version}, entry $ua_entry" >> "$LOG"
	if test -n "$ua_root"; then
		echo "X7 Game: user app $userapp: runs as root, outside the box (granted)" >> "$LOG"
	else
		echo "X7 Game: user app $userapp: grants:${ua_args:- none}${profile:+ --saves-profile $profile}" >> "$LOG"
		test -n "$ua_root_note" &&
			echo "X7 Game: user app $userapp: $ua_root_note" >> "$LOG"
	fi
	# unquoted on purpose: ua_args holds only words from the fixed list
	set -- $ua_args
	test -n "$profile" && set -- "$@" --saves-profile "$profile"
	test -n "$ua_root" && set -- "$@" --root
	set -- "$@" --theme "$ua_theme" --lang "$ua_lang" -- "$userapp" "$ua_entry"
	n=0
	for a in "$ua_a1" "$ua_a2" "$ua_a3" "$ua_a4"; do
		n=$((n + 1))
		test "$n" -le "$ua_nargs" && set -- "$@" "$a"
	done
	box_exec "$@"
}

x7_part=userapp

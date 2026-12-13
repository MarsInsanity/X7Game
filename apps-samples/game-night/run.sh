#!/bin/sh
# Game Night: browse the game library, pick a surprise game, plan the
# evening, keep game notes and see how the library adds up. An X7 Game app
# (docs/MAKING-APPS.md): POSIX sh on BusyBox ash, every dialog a function
# of x7ui.sh. The games folder is only ever read; everything written stays
# in $HOME, the app's own folder on the card, and scratch in $TMPDIR.
. /usr/share/x7game/x7ui.sh

# --- the places ----------------------------------------------------------
ROMS=/share/roms				# the games (storage.games)
SYSTEMS=/usr/share/x7game/systems.txt	# folder name -> display name
LINEUP="$HOME/lineup.tsv"			# folder TAB display TAB game TAB done
NOTES="$HOME/notes.tsv"			# folder TAB display TAB game TAB note
CACHE="$HOME/gn-cache"			# the last scan's counts: games TAB systems
T="${TMPDIR:-/tmp}"				# this run's scratch, gone when it ends
GAMES="$T/gn-games"				# folder TAB game TAB bytes
ROWS="$T/gn-rows"				# folder TAB display name
# x7ui shows at most 10,000 lines in a list: never feed it more
CAP=10000
picks=0					# the surprise's own dice, so two
						# picks in the same second differ

# --- leaving --------------------------------------------------------------
# Everything is written as it changes, so on SIGTERM ("Exit App") there is
# nothing to keep back: save() only makes sure the two files are there.
save() {
	[ -f "$LINEUP" ] || : > "$LINEUP"
	[ -f "$NOTES" ] || : > "$NOTES"
}
trap 'save; exit 0' TERM

# --- small helpers ---------------------------------------------------------
# count_lines FILE: how many lines, 0 when there is no file
count_lines() {
	if [ -f "$1" ]; then
		wc -l < "$1"
	else
		echo 0
	fi
}

# games_allowed: the games folder was granted and can be read. The grants
# are comma-separated entries -- "games:ro", "games:rw", or a bare "games"
# (the sandbox writes them so; x7ui's own code reads them the same way):
# the commas round the variable make each entry a word of its own.
games_allowed() {
	case ",$X7_APP_AREAS," in
	*,games,*|*,games:ro,*|*,games:rw,*) ;;
	*) return 1 ;;
	esac
	[ -d "$ROMS" ] && [ -r "$ROMS" ] && [ -x "$ROMS" ]
}

# no_games_message: the friendly way to say there are no games to show
no_games_message() {
	msgbox "Game Night" \
		"Game Night found no games in $ROMS. Give it the games permission, or put game folders there (one per system, as the console's own list has them)."
}

# sys_rows: every system of systems.txt as "folder TAB display name".
# The file's columns are apart by spaces (the console reads them the same
# way: a word, a word, the rest of the line is the name), so the words are
# split on any run of whitespace here, and the name is the words from the
# third on, joined with single spaces.
sys_rows() {
	[ -r "$SYSTEMS" ] || return 0
	awk '$1 != "" && $1 !~ /^#/ && NF >= 3 {
		name = $3
		for (i = 4; i <= NF; i++)
			name = name " " $i
		print $1 "\t" name
	}' "$SYSTEMS" 2>/dev/null
}

# game_rows FOLDER: one "game name TAB bytes" per game file, with tabs in
# names turned to spaces so the files stay line-based. A game file is any
# file that is not hidden and not a label picture (media/), the same rule
# the console's own game list follows. The name loses its extension; sizes
# come from one wc per folder, not one per file.
game_rows() {
	find "$1" -type f ! -name '.*' ! -path '*/media/*' -exec wc -c {} + \
		2>/dev/null |
		awk '{
			if ($2 == "total")		# wc ends a multi-file run with "N total"
				next
			path = substr($0, length($1) + 2)
			n = path
			sub(/^.*\//, "", n)		# the file name itself
			dot = 0
			for (i = 1; i <= length(n); i++)
				if (substr(n, i, 1) == ".")
					dot = i
			if (dot > 1)
				n = substr(n, 1, dot - 1)
			gsub(/\t/, " ", n)
			printf "%s\t%s\n", n, $1
		}'
}

# sysname DIR: the display name of one system folder
sysname() {
	awk -F'\t' -v d="$1" '$1 == d { print $2; exit }' "$ROWS"
}

# --- the scan ---------------------------------------------------------------
# scan: read the game folder once into $GAMES and $ROWS, with a progress
# bar that moves per system. 0 done, 1 cancelled, 2 no system folder with
# games at all.
scan() {
	syst="$T/gn-syst"
	sys_rows > "$syst"
	n=0
	while read -r dir name; do
		[ -d "$ROMS/$dir" ] || continue
		n=$((n + 1))
	done < "$syst"
	[ "$n" -gt 0 ] || return 2

	i=0
	: > "$GAMES"
	{
		while read -r dir name; do
			[ -d "$ROMS/$dir" ] || continue
			i=$((i + 1))
			printf '#%s\n' "$name"			# what is read now
			game_rows "$ROMS/$dir" |
				awk -F'\t' -v d="$dir" \
					'{ print d FS $1 FS $2 }' >> "$GAMES"
			printf '%d\n' "$i"			# one system more done
		done < "$syst"
	} | progress "Scanning the library" \
		--text "Reading $ROMS" --max "$n"
	rc=$?
	if [ "$rc" -ne 0 ]; then
		: > "$GAMES"
		[ "$rc" -eq 1 ] && return 1
		exit 0				# stopped or no screen
	fi
	# the systems that hold games, in the order of systems.txt
	cut -f1 "$GAMES" | sort -u > "$T/gn-dirs"
	: > "$ROWS"
	while read -r dir name; do
		grep -qxF "$dir" "$T/gn-dirs" &&
			printf '%s\t%s\n' "$dir" "$name" >> "$ROWS"
	done < "$syst"
	# the x7ui list limit, however big the library is
	head -n "$CAP" "$GAMES" > "$T/gn-games.cut" &&
		mv "$T/gn-games.cut" "$GAMES"
	[ -s "$ROWS" ] || return 2
	# the counts for the menu's second line, kept for the next run
	printf '%s\t%s\n' "$(wc -l < "$GAMES")" "$(wc -l < "$ROWS")" \
		> "$CACHE"
	return 0
}

# ensure_scan: the scan once per run, however the app was entered
ensure_scan() {
	[ -s "$GAMES" ] && [ -s "$ROWS" ] && return 0
	scan
	case $? in
	0) return 0 ;;
	1) return 1 ;;
	esac
	no_games_message
	return 1
}

# --- the library -------------------------------------------------------------
# show_system DIR: the games of one system with their sizes, until B
show_system() {
	awk -F'\t' -v d="$1" '$1 == d {
		b = $3
		if (b < 1024) s = b " B"
		else if (b < 1048576) s = sprintf("%.0f KB", b / 1024)
		else if (b < 1073741824) s = sprintf("%.1f MB", b / 1048576)
		else s = sprintf("%.1f GB", b / 1073741824)
		print $2 "\t" s
	}' "$GAMES" | head -n "$CAP" > "$T/gn-show"
	title=$(sysname "$1")
	while :; do
		sel=$(list "$title" --cols 2 < "$T/gn-show") || return 0
		name=$(printf '%s' "$sel" | cut -f1)
		size=$(printf '%s' "$sel" | cut -f2-)
		msgbox "$name" "On the shelf: $size."
	done
}

# library: scan, then the systems, then the games of one of them
library() {
	games_allowed || { no_games_message; return; }
	ensure_scan || return
	awk -F'\t' '
	FNR == NR { n[$1]++; b[$1] += $3; next }
	n[$1] > 0 {
		x = n[$1] " games"
		if (n[$1] == 1)
			x = "1 game"
		s = b[$1]
		if (s < 1024) z = s " B"
		else if (s < 1048576) z = sprintf("%.0f KB", s / 1024)
		else if (s < 1073741824) z = sprintf("%.1f MB", s / 1048576)
		else z = sprintf("%.1f GB", s / 1073741824)
		print $2 "\t" x "\t" z
	}' "$GAMES" "$ROWS" | head -n "$CAP" > "$T/gn-lib"
	# --index: the line chosen, so the folder need not be guessed from
	# the name (two systems could share one display name)
	sel=$(list "My library" --index --cols 3 < "$T/gn-lib") || return
	dir=$(sed -n "$((sel + 1))p" "$ROWS" | cut -f1)
	[ -n "$dir" ] || return
	show_system "$dir"
}
# --- the surprise ------------------------------------------------------------
# shuffle N: the picking animation, a busy bar for a second, then full
shuffle() {
	{
		printf '#%s\n' "Shuffling $1 games..."
		printf '%s\n' '-1'
		sleep 1
		printf '#%s\n' "One game, please..."
		printf '%s\n' '100'
	} | progress "Surprise me" --max 100
}

# add_lineup DIR DISPLAY NAME: the game joins tonight, once
add_lineup() {
	{
		cat "$LINEUP" 2>/dev/null
		printf '%s\t%s\t%s\t0\n' "$1" "$2" "$3"
	} | awk -F'\t' -v OFS='\t' '!seen[$1 FS $3]++' > "$LINEUP.tmp" &&
		mv "$LINEUP.tmp" "$LINEUP"
}

surprise() {
	games_allowed || { no_games_message; return; }
	ensure_scan || return
	# from the whole library, or from one system
	{
		tot=$(wc -l < "$GAMES")
		if [ "$tot" -eq 1 ]; then g="1 game"; else g="$tot games"; fi
		printf 'All systems\t%s\n' "$g"
		awk -F'\t' '
		FNR == NR { n[$1]++; next }
		n[$1] > 0 { print $2 "\t" (n[$1] == 1 ? "1 game" : n[$1] " games") }
		' "$GAMES" "$ROWS"
	} | head -n "$CAP" > "$T/gn-where"
	sel=$(list "Surprise me" --cols 2 < "$T/gn-where") || return
	dir=""
	sys=$(printf '%s' "$sel" | cut -f1)
	if [ "$sys" != "All systems" ]; then
		dir=$(awk -F'\t' -v n="$sys" '$2 == n { print $1; exit }' \
			"$ROWS")
		[ -n "$dir" ] || return
	fi
	while :; do
		if [ -n "$dir" ]; then
			awk -F'\t' -v d="$dir" \
				'$1 == d { print $1 FS $2 }' \
				"$GAMES" > "$T/gn-pick"
		else
			cut -f1,2 "$GAMES" > "$T/gn-pick"
		fi
		n=$(wc -l < "$T/gn-pick")
		[ "$n" -gt 0 ] || {
			msgbox "Nothing to pick" "There are no games there."
			return
		}
		shuffle "$n" || return			# B during the shuffle
		# the chance: the clock, this run's number and the pick's own
		# count, so two picks never land on the same game by accident
		# (GN_SEED fixes the dice: the PC test harness sets it to land
		# on a known game; on the console it is never set)
		picks=$((picks + 1))
		seed=${GN_SEED:-$(( $(date +%s) + $$ + picks * 7919 ))}
		k=$(awk -v n="$n" -v s="$seed" \
			'BEGIN { srand(s); print int(rand() * n) + 1 }')
		line=$(sed -n "${k}p" "$T/gn-pick")
		gdir=$(printf '%s' "$line" | cut -f1)
		game=$(printf '%s' "$line" | cut -f2-)
		sys=$(sysname "$gdir")
		if yesno "Surprise!" \
			"Add $game ($sys) to tonight's lineup?"; then
			add_lineup "$gdir" "$sys" "$game" &&
				toast "$game joins tonight"
			return
		fi
		# "No" (or B): another pick, or done for now
		yesno "Another pick?" "Shuffle again?" || return
	done
}

# --- tonight's lineup ----------------------------------------------------------
# lineup_rows: what the list shows in three columns -- the game as the
# title, its system as the second line, and "Played" at the right once
# it is done; mark and drop below match on the game and the system
lineup_rows() {
	awk -F'\t' '{
		print $3 FS $2 FS ($4 == 1 ? "Played" : "")
	}' "$LINEUP" 2>/dev/null
}

lineup() {
	while :; do
		lineup_rows | head -n "$CAP" > "$T/gn-line"
		[ -s "$T/gn-line" ] || {
			msgbox "Tonight's lineup" \
				"Nothing planned yet. Use Surprise me, or the games of your library, to fill the evening."
			return
		}
		# --select: tick a game with A, START finishes, the ticked
		# lines print one a line, as they were read
		sel=$(list "Tonight's lineup" --cols 3 --select \
			< "$T/gn-line") || return
		if [ -z "$sel" ]; then
			msgbox "Nothing ticked" \
				"Tick a game with A, then press START."
			continue
		fi
		printf '%s\n' "$sel" > "$T/gn-tick"
		choice=$(menu "The ticks" "Mark done or undo" \
			"Remove from lineup" "Back") || return
		case $choice in
		0)
			awk -F'\t' -v OFS='\t' '
			NR == FNR { tick[$1 FS $2] = 1; next }
			{
				if (($3 FS $2) in tick)
					$4 = 1 - $4
				print
			}' "$T/gn-tick" "$LINEUP" > "$LINEUP.tmp" &&
				mv "$LINEUP.tmp" "$LINEUP" &&
				toast "Done marked"
			;;
		1)
			awk -F'\t' -v OFS='\t' '
			NR == FNR { tick[$1 FS $2] = 1; next }
			{
				if (!(($3 FS $2) in tick))
					print
			}' "$T/gn-tick" "$LINEUP" > "$LINEUP.tmp" &&
				mv "$LINEUP.tmp" "$LINEUP" &&
				toast "Removed from tonight"
			;;
		*)
			return
			;;
		esac
	done
}
# --- the game notes -----------------------------------------------------------
# note_find DIR NAME: the note of one game, if there is one
note_find() {
	awk -F'\t' -v d="$1" -v g="$2" \
		'$1 == d && $3 == g { print $4; exit }' \
		"$NOTES" 2>/dev/null
}

# write_note: pick a game, type its note, keep it in $HOME
write_note() {
	games_allowed || { no_games_message; return; }
	ensure_scan || return
	awk -F'\t' '
	FNR == NR { n[$1]++; next }
	n[$1] > 0 { print $2 }
	' "$GAMES" "$ROWS" | head -n "$CAP" > "$T/gn-nsys"
	sel=$(list "A note for which system?" < "$T/gn-nsys") || return
	dir=$(awk -F'\t' -v n="$sel" '$2 == n { print $1; exit }' "$ROWS")
	[ -n "$dir" ] || return
	awk -F'\t' -v d="$dir" '$1 == d { print $2 }' "$GAMES" |
		head -n "$CAP" > "$T/gn-ngame"
	game=$(list "A note for which game?" < "$T/gn-ngame") || return
	sys=$(sysname "$dir")
	old=$(note_find "$dir" "$game")
	# the keyboard: START keeps what is typed, B (on an empty line)
	# cancels; the old note comes back as the text to edit
	note=$(input "Note for $game" "$old") || return
	if [ -z "$(printf '%s' "$note" | tr -d '[:space:]')" ]; then
		toast "No note kept"
		return
	fi
	{
		awk -F'\t' -v d="$dir" -v g="$game" \
			'!($1 == d && $3 == g)' "$NOTES" 2>/dev/null
		printf '%s\t%s\t%s\t%s\n' "$dir" "$sys" "$game" "$note"
	} > "$NOTES.tmp" && mv "$NOTES.tmp" "$NOTES"
	toast "Note kept"
}

# read_notes: all the notes, one text page
read_notes() {
	if [ ! -s "$NOTES" ]; then
		msgbox "Game notes" \
			"No notes yet. Write one from the Game notes menu."
		return
	fi
	awk -F'\t' '{
		printf "%s (%s)\n", $3, $2
		printf "  %s\n\n", $4
	}' "$NOTES" > "$T/gn-nview"
	textview "$T/gn-nview" "Game notes"
}

notes() {
	while :; do
		choice=$(menu "Game notes" "Write a note" \
			"Read all notes" "Back") || return
		case $choice in
		0) write_note ;;
		1) read_notes ;;
		*) return ;;
		esac
	done
}

# --- the stats ------------------------------------------------------------------
# stats: how the library adds up, one text page with character bars
stats() {
	games_allowed || { no_games_message; return; }
	ensure_scan || return
	{
		printf 'Games:   %s\n' "$(wc -l < "$GAMES")"
		printf 'Size:    %s\n' "$(awk -F'\t' '{ s += $3 } END {
			if (s < 1024) printf "%d B", s
			else if (s < 1048576) printf "%.0f KB", s / 1024
			else if (s < 1073741824) printf "%.1f MB", s / 1048576
			else printf "%.1f GB", s / 1073741824 }' "$GAMES")"
		printf 'Systems: %s\n\n' "$(wc -l < "$ROWS")"
		printf 'By system (the longest bar is the system with the most games):\n\n'
		awk -F'\t' '
		FNR == NR { n[$1]++; b[$1] += $3; next }
		n[$1] > 0 { print $2 "\t" n[$1] "\t" b[$1] }
		' "$GAMES" "$ROWS" |
		awk -F'\t' '
		function hsize(s) {
			if (s < 1024) return s " B"
			if (s < 1048576) return sprintf("%.0f KB", s / 1024)
			if (s < 1073741824) return sprintf("%.1f MB", s / 1048576)
			return sprintf("%.1f GB", s / 1073741824)
		}
		{
			if ($2 > max)
				max = $2
			name[NR] = $1; cnt[NR] = $2; siz[NR] = $3
		}
		END {
			for (i = 1; i <= NR; i++) {
				bar = ""
				w = int(cnt[i] * 24 / max + 0.5)
				if (w < 1)
					w = 1
				for (j = 0; j < w; j++)
					bar = bar "#"
				g = cnt[i] == 1 ? "1 game" : cnt[i] " games"
				printf "%s\n", name[i]
				printf "  %s  %s, %s\n", bar, g, hsize(siz[i])
			}
		}'
		printf '\nThe five biggest games:\n\n'
		sort -t"$(printf '\t')" -k3,3nr "$GAMES" | head -5 > "$T/gn-big"
		awk -F'\t' '
		FNR == NR { d[$1] = $2; next }
		{
			s = $3
			if (s < 1024) z = s " B"
			else if (s < 1048576) z = sprintf("%.0f KB", s / 1024)
			else if (s < 1073741824) z = sprintf("%.1f MB", s / 1048576)
			else z = sprintf("%.1f GB", s / 1073741824)
			printf "%s (%s)\n", $2, d[$1]
			printf "  %s\n", z
		}' "$ROWS" "$T/gn-big"
		printf '\nTonight: %s in the lineup, %s of them done.\n' \
			"$(count_lines "$LINEUP")" \
			"$(awk -F'\t' '$4 == 1' "$LINEUP" 2>/dev/null | wc -l)"
		printf 'Notes kept: %s.\n\n' "$(count_lines "$NOTES")"
		printf 'Happy gaming!\n'
	} > "$T/gn-stats"
	textview "$T/gn-stats" "Stats"
}

# --- about ------------------------------------------------------------------------
about() {
	msgbox "Game Night" \
		"Game Night 1.0 for X7 Game. Browse the library, let the app pick tonight's surprise, keep the lineup and your notes, and see how the collection adds up. The games folder is read-only; the lineup and the notes stay in the app's own folder."
}

# --- the main menu ------------------------------------------------------------------
# menu_rows: the six entries for list --cols 3 --index, "title TAB second
# line" a row. The library's counts come from the last scan's cache
# ($HOME/gn-cache, written by scan): without it, the second line is left
# out rather than scanning the whole library at every menu.
menu_rows() {
	lib=""
	if [ -s "$CACHE" ]; then
		cg=$(cut -f1 "$CACHE")
		cs=$(cut -f2 "$CACHE")
		if [ "$cg" = "1" ]; then g="1 game"; else g="$cg games"; fi
		if [ "$cs" = "1" ]; then s="1 system"; else s="$cs systems"; fi
		lib="$g on $s"
	fi
	ln=$(count_lines "$LINEUP")
	ld=$(awk -F'\t' '$4 == 1' "$LINEUP" 2>/dev/null | wc -l)
	if [ "$ln" = "1" ]; then lg="1 game"; else lg="$ln games"; fi
	nn=$(count_lines "$NOTES")
	if [ "$nn" = "1" ]; then nt="1 note"; else nt="$nn notes"; fi
	{
		printf 'Surprise me\tLet Game Night pick tonight'\''s game\n'
		printf 'My library\t%s\n' "$lib"
		printf 'Tonight'\''s lineup\t%s, %s played\n' "$lg" "$ld"
		printf 'Game notes\t%s\n' "$nt"
		printf 'Stats\tYour library in numbers\n'
		printf 'About\tVersion 1.0 for X7 Game\n'
	} > "$T/gn-menu"
}

main() {
	while :; do
		menu_rows
		# the same choosing and cancelling as the old menu: A picks
		# a row (its number, from 0), B goes back out of the app
		choice=$(list "Game Night" --index --cols 3 \
			< "$T/gn-menu") || exit 0
		case $choice in
		0) surprise ;;
		1) library ;;
		2) lineup ;;
		3) notes ;;
		4) stats ;;
		5) about ;;
		esac
	done
}

main
exit 0
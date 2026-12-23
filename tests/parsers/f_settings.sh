# f_settings.sh - /share/system/x7-settings.cfg and the boot copies
# /boot/x7game/{theme,language,accent}.
#
# Readers: sysconf.c (the frontend's), x7ui_core.c's load_look(), theme.c and
# i18n.c's boot-copy reading, and x7-launch's ua_setting(), ua_bootfile() and
# the block that picks a user app's look.

reason I-keeps-nothing "sysconf.c keeps no line of a file it cannot hold whole (NUL, over 4096 lines: a later write must not drop the rest), so the frontend and x7ui keep the boot copies' look"
reason I-guard "x7-launch calls ua_setting only for a readable plain file of at most 1 MiB"
reason I-nocfg "no settings file is an empty store for sysconf (the defaults, and theme_init() and i18n.c then rewrite the boot copies to them); x7ui and x7-launch take 'cannot be read' and use the copies, which the frontend has rewritten by then"
reason F1 "x7-launch's ua_setting reads a settings file the frontend refuses (a NUL byte, or over 4096 lines): a user app gets the theme/language of the file, the console shows the boot copies'"
reason F2 "a NUL byte in a boot copy: theme.c/i18n.c drop trailing NULs, i18n.c also reads only up to one inside; the shell's command substitution drops every NUL and joins what is round it"

SYS_SRC=$SRC
LAUNCH=$OVL/usr/libexec/x7-launch-userapp.sh

# the shell readers, verbatim
UA=$W/ua.sh
: >"$UA"
extract_fn "$LAUNCH" ua_setting "$UA"
extract_fn "$LAUNCH" ua_bootfile "$UA"
cp "$UA" "$W/ua-get.sh"
echo 'printf "[%s]\n" "$(ua_setting "$1" "$2" | tr "\000" "~")"' >>"$W/ua-get.sh"
cp "$UA" "$W/ua-look.sh"
# from "ua_cfg=$SYS/x7-settings.cfg" to the end of the language case
extract "$LAUNCH" '^	ua_cfg=\$SYS/x7-settings.cfg$' '^	esac$' "$W/ua-look.tmp"
grep -q 'ua_lang=en' "$W/ua-look.tmp" || extract "$LAUNCH" '^	ua_lang=en$' '^	esac$' "$W/ua-look.tmp"
# the first esac is the size check's: go on to the language's
: >"$W/ua-look.tmp"
awk '/^	ua_cfg=\$SYS\/x7-settings.cfg$/ { on = 1 }
	on { print }
	on && /ua_lang=\$l/ { last = 1 }
	on && last && /^	esac$/ { found = 1; exit }
	END { exit !found }' "$LAUNCH" >"$W/ua-look.tmp" || {
	echo "FAIL: x7-launch's look block is not where the test looks"
	exit 1
}
cat "$W/ua-look.tmp" >>"$W/ua-look.sh"
echo 'echo "$ua_theme/$ua_lang"' >>"$W/ua-look.sh"

SC=$W/sc		# the fake card: share/system, boot/x7game, run
CFG=$SC/share/system/x7-settings.cfg

card() {	# a new card with nothing on it
	rm -rf "$SC"
	mkdir -p "$SC/share/system" "$SC/boot/x7game" "$SC/run"
}

# ---------------------------------------------- A: one key of the file
# shellcheck disable=SC2046
family "settings/value" sysconf $(shell_readers launch)

get_answers() {	# get_answers <key>
	local s

	ANS[sysconf]=$(X7FE_ROOT=$SC "$BIN/look" get "$1" 2>"$W/err" | tr '\000' '~')
	for s in "${SHELLS[@]}"; do
		ANS[launch.$s]=$(sh_run "$s" "$W/ua-get.sh" "$CFG" "$1" 2>&1)
	done
}

# value <case> <file, printf %b> <want> [overrides]
value() {
	local name=$1 text=$2

	shift 2
	card
	printf '%b' "$text" >"$CFG"
	get_answers theme
	judge "$name" "$@"
}

value "LF" 'theme=dark\n' "[dark]"
value "CRLF" 'theme=dark\r\nlanguage=de\r\n' "[dark]"
value "blanks round key and value" '  theme \t= \tdark  \n' "[dark]"
value "no final newline" 'language=de\ntheme=dark' "[dark]"
value "no final newline, CR" 'theme=dark\r' "[dark]"
value "duplicate key: the last wins" 'theme=dark\ntheme=light\n' "[light]"
value "duplicate key: the last is empty" 'theme=dark\ntheme=\n' "[]"
value "empty value" 'theme=\n' "[]"
value "blank value" 'theme=   \n' "[]"
value "a second = belongs to the value" 'theme=dark=1\n' "[dark=1]"
value "a comment after the value is part of it" 'theme=dark # x\n' "[dark # x]"
value "commented out with #" '#theme=dark\n' "[]"
value "commented out with ;" '  ;theme=dark\n' "[]"
value "key in capitals" 'THEME=dark\n' "[]"
value "another key that starts the same" 'theme2=dark\nthemes=dark\n' "[]"
value "a UTF-8 byte order mark before the key" '\0357\0273\0277theme=dark\n' "[]"
value "CR line ends only (old Mac)" 'theme=dark\rlanguage=de\r' "[dark"$'\r'"language=de]"
value "two CRs at the end" 'theme=dark\r\r\n' "[dark"$'\r'"]"
value "a form feed is no blank" 'theme=dark\f\n' "[dark"$'\f'"]"
value "a value of 5000 bytes" "theme=$(head -c 5000 /dev/zero | tr '\0' x)\n" \
	"[$(head -c 5000 /dev/zero | tr '\0' x)]"
value "a line of 100000 bytes before it" \
	"note=$(head -c 100000 /dev/zero | tr '\0' y)\ntheme=dark\n" "[dark]"
value "empty file" '' "[]"
value "4096 lines" "theme=dark\n$(yes '#' | head -n 4095)\n" "[dark]"
value "4097 lines" "theme=dark\n$(yes '#' | head -n 4096)\n" "[dark]" \
	sysconf@I-keeps-nothing=unread
value "a NUL byte on another line" 'theme=dark\n\0\n' "[dark]" \
	sysconf@I-keeps-nothing=unread
# (BusyBox awk, the console's, ends the value at the NUL; the others do not)
value "a NUL byte inside the value" 'theme=da\0rk\n' "[da~rk]" \
	sysconf@I-keeps-nothing=unread ${TOOLBOX:+"launch.busybox@F1=[da]"}
card
get_answers theme
judge "no file at all" "[]"
card
mkdir "$CFG"
get_answers theme
judge "a folder in the file's place" "[]" sysconf@I-guard=unread
if [ "$(id -u)" != 0 ]; then
	card
	printf 'theme=dark\n' >"$CFG"
	chmod 000 "$CFG"
	get_answers theme
	judge "an unreadable file" "[]" sysconf@I-guard=unread
	chmod 644 "$CFG"
fi
family_end

# ---------------------------------------------- B: the look, theme/language
# shellcheck disable=SC2046
family "settings/look" fe x7ui $(shell_readers launch)

look_setup() {	# look_setup <boot theme> <boot language> <boot accent>
	printf '%b' "$1" >"$SC/boot/x7game/theme"
	printf '%b' "$2" >"$SC/boot/x7game/language"
	printf '%b' "$3" >"$SC/boot/x7game/accent"
}

# every reader gets its own copy of the card: the frontend writes the copies
look_answers() {	# fills COL["<reader> look"] and COL["<reader> accent"]
	local r s out

	COL=()
	for r in fe x7ui; do
		copy_card "$SC" "$SC.$r"
		out=$(X7FE_ROOT=$SC.$r "$BIN/look" "$r" 2>"$W/err.$r" |
			tail -n 1)
		COL["$r look"]=${out% *}
		COL["$r accent"]=${out##* }
	done
	for s in "${SHELLS[@]}"; do
		COL["launch.$s look"]=$(XENV="SYS=$SC/share/system UA_BOOT=$SC/boot/x7game" \
			sh_run "$s" "$W/ua-look.sh" 2>"$W/err.$s")
	done
}

# look <case> <want> [overrides]: the card as it is set up
look() {
	look_answers
	take look
	judge "$@"
}

# cfg <case> <file, printf %b> <want> [overrides]: boot copies dark, de - so
# that "from the file" and "from the copies" differ
cfg() {
	local name=$1 text=$2

	shift 2
	card
	look_setup 'dark\n' 'de\n' 'teal\n'
	printf '%b' "$text" >"$CFG"
	look "$name" "$@"
}

card
look_setup 'light\n' 'en\n' 'purple\n'
printf 'theme=dark\nlanguage=de\n' >"$CFG"
look "the file wins over the copies" dark/de
cfg "CRLF" 'theme=light\r\nlanguage=fr\r\n' light/fr
cfg "blanks round key and value" ' theme = light \n\tlanguage\t=\tfr\t\n' light/fr
cfg "no final newline" 'theme=light\nlanguage=fr' light/fr
cfg "duplicate keys: the last wins" 'theme=dark\nlanguage=de\ntheme=light\nlanguage=fr\n' light/fr
cfg "empty values are the defaults, not the copies" 'theme=\nlanguage=\n' light/en
cfg "a file with neither key: the defaults" 'device_name=x\n' light/en
cfg "an empty file: the defaults" '' light/en
cfg "unknown values: the defaults" 'theme=Dark\nlanguage=xx\n' light/en
cfg "a byte order mark hides the first key" '\0357\0273\0277theme=dark\nlanguage=fr\n' light/fr
cfg "CR line ends only: one long line" 'theme=dark\rlanguage=fr\r' light/en
cfg "a value too long to be one" "theme=dark$(head -c 5000 /dev/zero | tr '\0' x)\nlanguage=fr\n" light/fr
cfg "4096 lines: read" "theme=light\nlanguage=fr\n$(yes '#' | head -n 4094)\n" light/fr
cfg "4097 lines" "theme=light\nlanguage=fr\n$(yes '#' | head -n 4095)\n" dark/de \
	launch@F1=light/fr
cfg "a NUL byte in the file" 'theme=light\nlanguage=fr\n\0\n' dark/de \
	launch@F1=light/fr

card
look_setup 'dark\n' 'de\n' 'teal\n'
{
	printf 'theme=light\nlanguage=fr\n#'
	head -c $((1048576 - 26)) /dev/zero | tr '\0' x
	printf '\n'
} >"$CFG"
[ "$(wc -c <"$CFG")" = 1048576 ] || fail "the 1 MiB file is $(wc -c <"$CFG") bytes"
look "a file of exactly 1 MiB: read" light/fr
echo >>"$CFG"
look "a file over 1 MiB: the copies" dark/de

card
look_setup 'dark\n' 'de\n' 'teal\n'
look "no settings file at all" dark/de fe@I-nocfg=light/en
# ... and what the frontend leaves behind: the others agree after its start
# (look_answers ran it on $SC.fe)
for s in "${SHELLS[@]}"; do
	COL["launch.$s after"]=$(XENV="SYS=$SC.fe/share/system UA_BOOT=$SC.fe/boot/x7game" \
		sh_run "$s" "$W/ua-look.sh" 2>"$W/err.$s")
done
for r in fe x7ui; do
	out=$(X7FE_ROOT=$SC.fe "$BIN/look" "$r" 2>"$W/err.$r" | tail -n 1)
	COL["$r after"]=${out% *}
done
take after
judge "no settings file, after the frontend has started once" light/en

card
look_setup 'dark\n' 'de\n' 'teal\n'
mkdir "$CFG"
look "a folder in the file's place: the copies" dark/de
if [ "$(id -u)" != 0 ]; then
	card
	look_setup 'dark\n' 'de\n' 'teal\n'
	printf 'theme=light\n' >"$CFG"
	chmod 000 "$CFG"
	look "an unreadable file: the copies" dark/de
	chmod 644 "$CFG"
fi

# the boot copies themselves (a folder stands in the settings file's place,
# so that every reader takes the copies)
# copy <case> <theme bytes> <language bytes> <want> [overrides]
copy() {
	local name=$1 t=$2 l=$3

	shift 3
	card
	mkdir "$CFG"
	look_setup "$t" "$l" ''
	look "copies: $name" "$@"
}

copy "as written" 'dark\n' 'pt-BR\n' dark/pt-BR
copy "no newline" 'dark' 'de' dark/de
copy "CRLF" 'dark\r\n' 'de\r\n' dark/de
copy "blanks at the end" 'dark \t \n' 'de \t\n' dark/de
copy "blank lines after" 'dark\n\n\n' 'de\n\n' dark/de
copy "a blank before" ' dark\n' ' de\n' light/en
copy "a second line" 'dark\nlight\n' 'de\nfr\n' light/en
copy "capitals" 'DARK\n' 'DE\n' light/en
copy "empty" '' '' light/en
copy "only a newline" '\n' '\n' light/en
copy "something else" 'blue\n' 'zz\n' light/en
copy "longer than the 15 bytes read" 'dark                    x\n' \
	'de                      x\n' dark/de
copy "15 bytes of which the last is not blank" 'dark          x\n' \
	'de            x\n' light/en
copy "a NUL after the word" 'dark\0\n' 'de\0\n' dark/de
copy "NULs only after the word" 'dark\0\0\0' 'de\0\0' dark/de
copy "a NUL inside the word" 'da\0rk\n' 'd\0e\n' light/en launch@F2=dark/de
copy "a NUL before the word" '\0dark\n' '\0de\n' light/en launch@F2=dark/de
# (theme.c compares the length too, i18n.c only the C string)
copy "a NUL, then more" 'dark\0x\n' 'de\0x\n' light/en fe@F2=light/de x7ui@F2=light/de
card
mkdir "$CFG"
look "copies: none at all" light/en
card
mkdir "$CFG" "$SC/boot/x7game/theme" "$SC/boot/x7game/language"
look "copies: folders in their place" light/en
card
mkdir "$CFG"
look_setup "dark$(head -c 2000000 /dev/zero | tr '\0' ' ')" "de\n$(head -c 100000 /dev/zero | tr '\0' x)" ''
look "copies: very large files" dark/en
if [ "$(id -u)" != 0 ]; then
	card
	mkdir "$CFG"
	look_setup 'dark\n' 'de\n' ''
	chmod 000 "$SC/boot/x7game/theme" "$SC/boot/x7game/language"
	look "copies: unreadable" light/en
	chmod 644 "$SC/boot/x7game/theme" "$SC/boot/x7game/language"
fi
family_end

# ---------------------------------------------- C: the accent (two readers)
# x7-launch does not read the accent: theme.c's copy and the setting, as the
# frontend and as x7ui read them
family "settings/accent" fe x7ui

# accent <case> <cfg, printf %b, or DIR or NONE> <copy, printf %b> <want> [overrides]
accent() {
	local name=$1 text=$2 cp=$3

	shift 3
	card
	look_setup 'light\n' 'en\n' "$cp"
	case $text in
	DIR) mkdir "$CFG" ;;
	NONE) ;;
	*) printf '%b' "$text" >"$CFG" ;;
	esac
	look_answers
	take accent
	judge "$name" "$@"
}

accent "the setting over the copy" 'accent=blue\n' 'teal\n' blue
accent "CRLF" 'accent=blue\r\n' 'teal\r\n' blue
accent "blanks" ' accent = blue \n' 'teal' blue
accent "no accent= in the file: purple" 'theme=light\n' 'teal\n' purple
accent "unknown accent: purple" 'accent=gold\n' 'teal\n' purple
accent "the copy, settings not readable" DIR 'teal\n' teal
accent "the copy, CRLF" DIR 'teal\r\n' teal
accent "the copy, a NUL after the word" DIR 'teal\0\n' teal
accent "the copy, unknown" DIR 'gold\n' purple
accent "the copy, longer than 15 bytes" DIR 'graphite               x' graphite
accent "a NUL in the file: the copy" 'accent=blue\n\0\n' 'teal\n' teal
accent "no settings file" NONE 'teal\n' teal fe@I-nocfg=purple
family_end

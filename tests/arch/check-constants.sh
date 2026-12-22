#!/bin/bash
# check-constants - constants written twice, in two programs, must agree:
# save-state slots, x7-launch's exit codes, the language ids, and the file
# names and message words that programs spell out for each other. Every
# copy is read from the sources; a copy that is not found where it is
# expected fails too, so no check can pass on nothing. A new copy of a
# constant belongs in this file. Reads sources only: nothing is built or
# written.
cd "$(dirname "${BASH_SOURCE[0]}")/../.." || exit 1
export LC_ALL=C

FE=br2-external/package/x7-frontend/src
HW=br2-external/package/x7-hwmon/src
SB=br2-external/package/x7-sandbox/src
RM=br2-external/package/x7-remote/src
OVL=br2-external/board/r36sx/overlay
RA=br2-external/package/retroarch
PX=br2-external/package/pcsx4all
BIN=$OVL/usr/bin
SBIN=$OVL/usr/sbin
LIBEXEC=$OVL/usr/libexec
INIT=$OVL/etc/init.d
LAUNCH=$BIN/x7-launch
SP='[[:space:]]+'
rc=0

ok() { echo "ok: $*"; }
fail() { echo "FAIL: $*"; rc=1; }

# ------------------------------------------------------------ a family
# begin <name>, then copy/put each place, then agree
begin() { fam=$1 where=() got=() broken=0 prefix=; }
put() { where+=("$1"); got+=("$2"); }
miss() { fail "$fam: $*"; broken=1; }

# copy <file> <before> <value> [<after>]: every <before><value><after> in
# the file holds one copy of <value> (EREs; no '@' in them). $prefix is put
# in front of it (a folder the source writes separately)
copy() {
	local f=$1 pre=$2 val=$3 suf=${4:-} found line v
	local strip=(-e "s@^([0-9]+):(${pre#^})@\\1 @")
	[ -n "$suf" ] && strip+=(-e "s@(${suf})\$@@")
	found=$(grep -noE -e "$pre($val)$suf" "$f" | sed -E "${strip[@]}")
	if [ -z "$found" ]; then
		miss "no copy found in $f (pattern: $pre($val)$suf)"
		return 1
	fi
	while read -r line v; do
		put "$f:$line" "$prefix$v"
	done <<<"$found"
}

agree() {
	local i bad=0
	if [ ${#got[@]} -lt 1 ]; then
		miss "no copy at all"
		return
	fi
	for ((i = 1; i < ${#got[@]}; i++)); do
		[ "${got[i]}" = "${got[0]}" ] && continue
		fail "$fam: ${where[0]} says '${got[0]}', ${where[i]} says '${got[i]}'"
		bad=1
	done
	[ $bad = 0 ] && [ $broken = 0 ] &&
		ok "$fam: '${got[0]}' (${#got[@]}: ${where[*]})"
}

# value <file> <before> <value> [<after>]: the one copy, into $v
value() {
	begin "$1"
	copy "$@" || { v=; return 1; }
	v=${got[0]}
	if [ ${#got[@]} != 1 ]; then
		miss "${#got[@]} values in $1 for $2"
		return 1
	fi
}

# the sources of the programs (no generated or third-party data)
sources() {
	find $FE $HW $SB $RM -type f \( -name '*.c' -o -name '*.h' \) \
		! -name font_roboto.h ! -name icons_data.h \
		! -name arcade_db.h ! -name stb_image.h
	find $OVL -type f
}
SOURCES=$(sources | sort)
PATCHES=$(ls $RA/*.patch $PX/*.patch 2>/dev/null)
[ -n "$SOURCES" ] && [ -n "$PATCHES" ] || fail "no sources or no patches found"

# ====================================================== save-state slots
echo "== save-state slots =="
begin "slot of a Game Switcher position"
copy $FE/positions.h "#define${SP}POS_SLOT$SP" '[0-9]+'
copy $HW/x7-position.c "#define${SP}STATE_SLOT$SP" '[0-9]+'
copy $HW/x7-position.c 'SAVE_STATE_SLOT ' '[0-9]+'
agree
pos=${got[0]}
value $FE/security.c "#define${SP}SEC_LIMIT_SLOT$SP" '[0-9]+'
lim=$v
value $FE/ingame.c "#define${SP}SLOTS$SP" '[0-9]+'
menu=$v

# any slot number typed into a command anywhere is one of the two
found=$(grep -noE '(SAVE|LOAD)_STATE_SLOT( %d\\n)?"?,?[[:space:]]*[0-9]+' \
	$SOURCES /dev/null)
[ -n "$found" ] || fail "slot numbers in commands: none found at all"
n=0 bad=0
while IFS=: read -r f line text; do
	num=${text##*[!0-9]}
	n=$((n + 1))
	[ "$num" = "$pos" ] || [ "$num" = "$lim" ] || {
		fail "slot in a command: $f:$line says $num;" \
			"POS_SLOT ($FE/positions.h) is $pos, SEC_LIMIT_SLOT ($FE/security.c) is $lim"
		bad=1
	}
done <<<"$found"
[ -n "$found" ] && [ $bad = 0 ] && ok "slot numbers typed into commands: $n read"
found=$(grep -noE "#define[[:space:]]+[A-Z0-9_]*_SLOT[[:space:]]+[0-9]+" \
	$SOURCES /dev/null)
while IFS=: read -r f line text; do
	read -r _ name _ <<<"$text"
	case $name in
	POS_SLOT|STATE_SLOT|SEC_LIMIT_SLOT) ;;
	*) fail "slot: $f:$line defines $name, which this check does not know" ;;
	esac
done <<<"$found"

# the ranges: the FN menu's slots stay below both special ones, and both
# emulators and the menu's reader of last= take them
value $FE/ingame.c 'v > ' '[0-9]+'
readmax=$v
value $RA/0002-x7-command-channel.patch 'command_parse_uint\(&arg, ' '[0-9]+' ', &slot'
ramax=$v
pxline=$(grep -nE "^\+#define${SP}X7_STATE_SLOT_MAX$SP[0-9]+" $PX/*.patch |
	tail -n 1)
pxmax=${pxline##*[!0-9]}
[ -n "$pxmax" ] || fail "slot: no X7_STATE_SLOT_MAX in $PX/*.patch"
bad=0
[ -n "$pos" ] && [ -n "$lim" ] && [ -n "$menu" ] || bad=1
if [ $bad = 0 ]; then
	[ "$menu" -lt "$lim" ] && [ "$menu" -lt "$pos" ] && [ "$lim" != "$pos" ] || {
		fail "slot: the FN menu's SLOTS ($FE/ingame.c) is $menu, SEC_LIMIT_SLOT" \
			"($FE/security.c) $lim, POS_SLOT ($FE/positions.h) $pos: they overlap"
		bad=1
	}
	for max in "$readmax:$FE/ingame.c (parse_last)" "$ramax:$RA/0002 (command_state_slot)" \
		"$pxmax:${pxline%%:*} (X7_STATE_SLOT_MAX)"; do
		m=${max%%:*}
		[ -n "$m" ] && [ "$pos" -le "$m" ] && [ "$lim" -le "$m" ] || {
			fail "slot: ${max#*:} takes up to '$m', the slots are $pos and $lim"
			bad=1
		}
	done
fi
[ $bad = 0 ] && ok "slot ranges: menu 1-$menu, time's up $lim, position $pos;" \
	"RetroArch 0-$ramax, PCSX4All 0-$pxmax, ingame reads 0-$readmax"

# ============================================================ exit codes
echo "== x7-launch's exit codes =="
# what launch.c makes of a code: "line codes message" for each comparison
# of the exit status, with the first message that follows it
lc=$(awk '
/(code|WEXITSTATUS\(status\)) == [0-9]+/ {
	s = $0; codes = ""; at = NR
	while (match(s, /(code|WEXITSTATUS\(status\)) == [0-9]+/)) {
		m = substr(s, RSTART, RLENGTH); sub(/.*== /, "", m)
		codes = codes (codes == "" ? "" : ",") m
		s = substr(s, RSTART + RLENGTH)
	}
}
codes != "" && match($0, /T\("[^"]*/) {
	print at, codes, substr($0, RSTART + 3, RLENGTH - 3)
	codes = ""
}
END { if (codes != "") print at, codes, "(no message)" }' $FE/launch.c)
[ -n "$lc" ] || fail "exit codes: no comparison of x7-launch's status in $FE/launch.c"

MSG_BUSY='A game is already running'
MSG_CHILD='Not available in child mode'
MSG_ARCADE='This arcade game needs another emulator'
MSG_ARCH='Not a port for this console'
MSG_FILES='Needs game files'
MSG_START='Could not start the port'
MSG_BOX='This port needs a newer X7 Game system'
# readers <message>: launch.c's codes for it, each a copy
readers() {
	local line codes msg n=0
	while read -r line codes msg; do
		case $msg in
		"$1"*) put "$FE/launch.c:$line" "$codes"; n=$((n + 1)) ;;
		esac
	done <<<"$lc"
	[ $n -gt 0 ] || miss "$FE/launch.c compares no exit code for \"$1\""
}
# after <file> <text>: the "exit N" within 3 lines after the line with text
after() {
	local found
	found=$(awk -v mark="$2" '
	index($0, mark) { at = NR; next }
	at && NR <= at + 3 && match($0, /exit [0-9]+/) {
		print NR, substr($0, RSTART + 5, RLENGTH - 5); at = 0
	}' "$1")
	[ -n "$found" ] || { miss "no exit after \"$2\" in $1"; return 1; }
	after_line=${found%% *} after_code=${found##* }
}

begin "exit code: a game is already running"
readers "$MSG_BUSY"
after $LAUNCH 'a game is already running' &&
	put "$LAUNCH:$after_line" "$after_code"
agree
begin "exit code: not available in child mode"
readers "$MSG_CHILD"
copy $LAUNCH 'refuse ' '[0-9]+' ' ("app \$app" )?"not available in child mode"'
agree
begin "exit code: an arcade set no core runs"
readers "$MSG_ARCADE"
copy $LAUNCH 'refuse ' '[0-9]+' ' "\$\{rom##\*/\}" "\$pick"'
copy $HW/x7-browser.c 'WEXITSTATUS\(status\) == ' '[0-9]+'
agree
begin "exit code: invalid port, or not for this console"
readers "$MSG_ARCH"
copy $LAUNCH '1:invalid\) pt_refuse ' '[0-9]+'
copy $LAUNCH '3:arch\) pt_refuse ' '[0-9]+'
agree
begin "exit code: a port's game files are missing"
readers "$MSG_FILES"
copy $LAUNCH '2:missing\) pt_refuse ' '[0-9]+'
agree
begin "exit codes: bad usage, or no data partition"
readers "$MSG_START"
usage= nodata=
after $LAUNCH 'usage: x7-launch --port <id>' && usage=$after_code at=$after_line
nodata=$(sed -nE 's/.*pt_refuse ([0-9]+) "no data partition.*/\1/p' $LAUNCH)
[ -n "$nodata" ] || miss "no 'no data partition' refusal of a port in $LAUNCH"
[ -n "$usage" ] && [ -n "$nodata" ] && put "$LAUNCH:$at" "$usage,$nodata"
agree
begin "exit code: the box could not be built"
readers "$MSG_BOX"
copy $SB/x7-sandbox.c "#define${SP}EXIT_BOX$SP" '[0-9]+'
agree

# both ways: no comparison in launch.c this check does not know, and no
# refusal in x7-launch that launch.c does not name
bad=0 known=" "
while read -r line codes msg; do
	case $msg in
	"$MSG_BUSY"*|"$MSG_CHILD"*|"$MSG_ARCADE"*|"$MSG_ARCH"*|"$MSG_FILES"*) ;;
	"$MSG_START"*|"$MSG_BOX"*) ;;
	*) fail "exit codes: $FE/launch.c:$line compares $codes (\"$msg\")," \
		"which this check does not know"; bad=1 ;;
	esac
	known="$known${codes//,/ } "
done <<<"$lc"
made=$(grep -nvE '^[[:space:]]*#' $LAUNCH |
	grep -E '\b(exit|refuse|pt_refuse) [0-9]+')
[ -n "$made" ] || fail "exit codes: none found in $LAUNCH"
while IFS=: read -r line text; do
	for num in $(echo "$text" | grep -oE '\b(exit|refuse) [0-9]+|pt_refuse [0-9]+' |
		grep -oE '[0-9]+$'); do
		[ "$num" -lt 2 ] && continue
		case $known in
		*" $num "*) ;;
		*) fail "exit codes: $LAUNCH:$line exits $num," \
			"which $FE/launch.c never compares"; bad=1 ;;
		esac
	done
done <<<"$made"
[ $bad = 0 ] && ok "exit codes: launch.c and x7-launch know no others"

echo "== x7-portcfg's answers (x7-launch and ports.c read them) =="
PC=$SB/x7-portcfg.c
for name in OK INVALID MISSING ARCH; do
	value $PC "EXIT_$name = " '[0-9]+'
	num=$v
	word=${name,,}
	begin "x7-portcfg status $word"
	put "$PC (EXIT_$name)" "$num $word"
	prefix="$num "
	case $name in
	OK) copy $PC 'result=' 'ok' '\\n' ;;
	INVALID) copy $PC 'EXIT_ARCH \? "arch" : "' '[a-z]+' '"' ;;
	*) copy $PC "EXIT_$name \\? \"" '[a-z]+' '"' ;;
	esac
	prefix=
	# the consumers: the number and the word, as one value
	f=$LAUNCH
	found=$(grep -nE "^[[:space:]]*[0-9]+:$word\)" $f)
	[ -n "$found" ] || miss "no '<status>:$word)' case in $f"
	[ -n "$found" ] && put "$f:${found%%:*}" \
		"$(echo "${found#*:}" | sed -E 's/^[[:space:]]*([0-9]+):([a-z]+).*/\1 \2/')"
	if [ $name != INVALID ]; then
		f=$FE/ports.c
		found=$(grep -nE "status == [0-9]+ && !strcmp\(result, \"$word\"\)" $f)
		[ -n "$found" ] || miss "no 'status == N' for \"$word\" in $f"
		[ -n "$found" ] && put "$f:${found%%:*}" "$(echo "${found#*:}" |
			sed -E 's/.*status == ([0-9]+) && !strcmp\(result, "([a-z]+)".*/\1 \2/')"
	fi
	agree
done

# ========================================================== language ids
echo "== language ids and their order =="
GEN=tools/i18n/gen.py
# quoted strings of the lines from the one matching $2 to the one matching
# $3, comments left out, in order, on one line
block() {
	FROM=$2 TO=$3 awk -v q="$4" '
	BEGIN { from = ENVIRON["FROM"]; to = ENVIRON["TO"] }
	$0 ~ from { on = 1 }
	on {
		s = $0
		gsub(/\/\*[^*]*\*\//, "", s)
		if (incom) { if (sub(/^.*\*\//, "", s)) incom = 0; else s = "" }
		if (sub(/\/\*.*/, "", s)) incom = 1
		if (q == "py")		# the first of each ( ... ) row
			{ if (match(s, /^[[:space:]]*\(\047[^\047]+/)) {
				s = substr(s, RSTART, RLENGTH); sub(/.*\047/, "", s)
				printf "%s ", s } }
		else while (match(s, q "[^" q "]+" q)) {
			printf "%s ", substr(s, RSTART + 1, RLENGTH - 2)
			s = substr(s, RSTART + RLENGTH) }
		if ($0 ~ to) exit
	}' "$1"
}
lineof() { grep -nE -e "$2" "$1" | head -n 1 | cut -d: -f1; }
ids=$(block $GEN '^LANGS = \[' '^\]' py)
ids=${ids% }
[ "$(echo $ids | wc -w)" -ge 2 ] && [ "${ids%% *}" = en ] ||
	fail "languages: cannot read LANGS from $GEN (got '$ids')"

begin "language ids, in order"
put "$GEN:$(lineof $GEN '^LANGS = \[')" "$ids"
f=$LAUNCH
line=$(lineof $f '^[[:space:]]*en\|[^)]*\) ua_lang=\$l')
if [ -n "$line" ]; then
	put "$f:$line" "$(sed -n "${line}p" $f |
		sed -E 's/^[[:space:]]*//; s/\).*//; s/\|/ /g')"
else
	miss "no 'en|...) ua_lang=\$l' case in $f"
fi
f=$SB/x7-sandbox.c
v=$(block $f 'static const char \*const langs\[\] = \{' '\};' '"')
[ -n "$v" ] && put "$f:$(lineof $f 'const langs\[\]')" "${v% }" ||
	miss "no langs[] in $f"
f=$FE/x7ui.h
line=$(lineof $f '\(an i18n id:')
v=$(sed -n '/(an i18n id:/,/)/p' $f | tr '\n' ' ' |
	sed -E 's/.*\(an i18n id://; s/\).*//; s/ or / /; s/[*,]/ /g')
v=$(echo $v)
[ -n "$line" ] && [ -n "$v" ] && put "$f:$line" "$v" ||
	miss "no '(an i18n id: ...)' list in $f"
f=tools/i18n/check.py
v=$(block $f '^LANGS = \[' '\]' "'")
[ -n "$v" ] && put "$f:$(lineof $f '^LANGS = \[')" "en ${v% }" ||
	miss "no LANGS in $f"
agree

sorted() { echo $1 | tr ' ' '\n' | sort | tr '\n' ' '; }
begin "language ids: the translation files"
put "$GEN" "$(sorted "$ids")"
v=$(ls assets/i18n/*.tsv 2>/dev/null | sed 's@.*/@@; s@\.tsv$@@' |
	grep -vx strings)
put "assets/i18n/*.tsv" "$(sorted "$v")"
agree

begin "languages that write a decimal comma"
f=$FE/sysinfo.c
v=$(block $f 'static const char \*const v\[\] = \{' '\};' '"')
[ -n "$v" ] && put "$f:$(lineof $f 'int decimal_comma\(')" "$(sorted "$v")" ||
	miss "no decimal_comma() list in $f"
f=$FE/x7files.c
v=$(sed -nE 's/.*static const char langs\[\] = "([^"]*)".*/\1/p' $f)
[ -n "$v" ] && put "$f:$(lineof $f 'static const char langs\[\]')" "$(sorted "$v")" ||
	miss "no comma_lang() list in $f"
agree
# single ids: each one is a language there is
in_c=$(grep -noE 'strcmp\(i18n_langs\[[a-z]+\]\.id, "[^"]+"|strcmp\(i18n_id\([^)]*\)\), "[^"]+"' \
	$FE/*.c | sed -E 's/(:[0-9]+):.*"([^"]+)"/\1 \2/')
in_app=$(grep -noE '^Name\.[A-Za-z-]+=' $OVL/usr/share/x7game/apps/*.app |
	sed -E 's/(:[0-9]+):Name\.([^=]+)=/\1 \2/')
[ -n "$in_c" ] || fail "languages: no i18n id comparison found in $FE"
[ -n "$in_app" ] || fail "languages: no Name.<id>= found in the .app files"
single=$in_c$'\n'$in_app
bad=0 n=0
while read -r at id; do
	n=$((n + 1))
	for x in $ids; do [ "$x" = "$id" ] && continue 2; done
	fail "languages: $at names '$id', which $GEN does not list"
	bad=1
done <<<"$single"
for x in $v; do
	case " $ids " in
	*" $x "*) ;;
	*) fail "languages: $FE/x7files.c names '$x', which $GEN does not list"; bad=1 ;;
	esac
done
[ $bad = 0 ] && ok "single language ids ($n: i18n comparisons, .app names) are all listed"

# ============================================================ file names
echo "== file names two programs share =="
str='[^"]+'
word='[^[:space:];]+'

begin "the emulator's command FIFO"
for f in $FE/ingame.c:CMD_FIFO $FE/launch.c:EMU_CMD $HW/x7-hwmon.c:EMU_CMD \
	$HW/x7-position.c:EMU_CMD; do
	copy ${f%:*} "#define$SP${f#*:}$SP\"" "$str"
done
copy $LAUNCH '^IN=' "$word"
agree

# the RetroArch patch writes the folder apart from the name
value $RA/0002-x7-command-channel.patch "\\+#define${SP}X7_RUN_DIR$SP\"" "$str"
ra_run=$v
emu_file() {	# emu_file <info|cheats> <frontend's> <patches'> <sandbox's macro>
	begin "the emulator's $1 file"
	copy $FE/ingame.c "#define$SP$2$SP\"" "$str"
	local f found
	found=$(grep -lE "^\+#define$SP$3$SP\"" $PX/*.patch)
	[ -n "$found" ] || miss "no $3 in $PX/*.patch"
	for f in $found; do
		copy $f "\\+#define$SP$3$SP\"" "$str"
	done
	prefix=$ra_run
	copy $RA/0002-x7-command-channel.patch \
		"\\+#define$SP$3${SP}X7_RUN_DIR \"" "$str"
	prefix=/run/		# the box's own /run is relayed to the real one
	copy $SB/x7-sandbox.c "#define$SP$4$SP\"" "$str"
	prefix=
}
emu_file info INFO_FILE X7_INFO_FILE INFO_NAME
copy $FE/launch.c "#define${SP}EMU_INFO$SP\"" "$str"
copy $HW/x7-hwmon.c "#define${SP}EMU_INFO$SP\"" "$str"
copy $HW/x7-position.c "#define${SP}EMU_INFO$SP\"" "$str"
copy $RM/x7-remoted.c '"' '/run/[^"]*\.info' '",'
agree
emu_file cheats CHEATS_FILE X7_CHEATS_FILE CHEATS_NAME
agree

begin "the running app's marker"
copy $LAUNCH 'echo "\$(app|userapp)" > ' "$word"
copy $FE/ingame.c 'path_of\(path, sizeof\(path\), "' '/run/x7-emu[^"]*'
copy $FE/launch.c "#define${SP}APP_FILE$SP\"" "$str"
copy $HW/x7-hwmon.c "#define${SP}EMU_APP$SP\"" "$str"
agree
begin "the running port's marker"
copy $LAUNCH 'test -n "\$port" && rm -f ' "$word"
copy $LAUNCH '"\$port" "\$pt_menu" > ' "$word"
copy $FE/launch.c "#define${SP}PORT_FILE$SP\"" "$str"
agree

begin "the app pid file"
copy $LAUNCH '^APP_PID=' "$word"
copy $INIT/S90x7games 'test -f ' "$word" ' && read -r app'
prefix=/run/
copy $BIN/x7-bench '\$RUN/' 'x7-app[^"]*' '" && read'
prefix=
copy $FE/launch.c 'path_of\(path, sizeof\(path\), "' '/run/[^"]*\.pid' '"'
copy $HW/x7-hwmon.c "#define${SP}APP_PID$SP\"" "$str"
prefix=/run
copy $SB/x7-sandbox.c 'SB_RUN "' '/x7-app[^"]*\.pid' '"'
prefix=
agree

begin "the power-off marker"
copy $FE/launch.c "#define${SP}POWER_OFF_MARK$SP\"" "$str"
copy $HW/x7-hwmon.c "#define${SP}POWER_OFF_MARK$SP\"" "$str"
agree
begin "the power-off resume note"
copy $FE/launch.c "#define${SP}POWER_RESUME$SP\"" "$str"
copy $HW/x7-hwmon.c "#define${SP}POWER_RESUME$SP\"" "$str"
agree

begin "the USB transfer guard"
copy $SBIN/x7-usb-transfer '^GUARD=' "$word"
copy $INIT/S05x7data 'test -e ' "$word" ' \|\|'
copy $SBIN/x7-datarepair 'test -e ' "$word" '; then'
copy $HW/x7-hwmon.c "#define${SP}USB_TRANSFER$SP\"" "$str"
copy $FE/x7files.c "#define${SP}USB_FLAG$SP\"" "$str"
agree
begin "the transfer check's mark"
copy $SBIN/x7-usb-transfer '^CHECK=' "$word"
copy $FE/usbxfer.c "#define${SP}XFER_CHECK$SP\"" "$str"
agree
begin "the data card's dirty marker"
copy $INIT/S05x7data '(rm -f |echo "\$fs" > )' '/run/x7-data[^[:space:];]*'
copy $INIT/S07x7kexec '^if test -e ' "$word" '; then'
copy $SBIN/x7-datarepair '^test -f ' "$word" ' && read'
copy $SBIN/x7-datarepair '^rm -f ' "$word"
copy $SBIN/x7-usb-transfer '(echo "\$1" > |: > |rm -f )' '/run/x7-data\.[^[:space:];]*'
copy $FE/main.c "#define${SP}DIRTY_FILE$SP\"" "$str"
copy $FE/storage.c '"' '/run/x7-data\.[^"]*' '"'
copy $HW/x7-browser.c 'access\("' '/run/x7-data[^"]*' '"'
agree
begin "the repair lock"
copy $SBIN/x7-usb-transfer '^REPAIRLOCK=' "$word"
copy $SBIN/x7-datarepair '^LOCK=' "$word"
copy $INIT/S90x7games '^REPAIRLOCK=' "$word"
copy $FE/input.c '"' '/run/x7-datarepair[^"/]*' '["/]'
agree

begin "the charge-only mark"
copy $SBIN/x7-usb-transfer '^CHARGE=' "$word"
copy $LIBEXEC/x7-devopts '^CHARGE=' "$word"
copy $FE/usbxfer.c "#define${SP}USB_CHARGE$SP\"" "$str"
copy $RM/x7-remoted.c '"' '/run/x7-usb-charge[^".]*' '",'
agree
begin "the charge-only cable-out mark"
copy $SBIN/x7-usb-transfer '^AWAY=' "$word"
copy $LIBEXEC/x7-devopts '^AWAY=' "$word"
copy $RM/x7-remoted.c '"' '/run/x7-usb-charge\.[^"]*' '",'
agree
begin "the gadget's bind time"
copy $SBIN/x7-usb-transfer '^BOUND=' "$word"
copy $LIBEXEC/x7-devopts '^BOUND=' "$word"
copy $SBIN/x7-usb-gadget '^BOUND=' "$word"
copy $RM/x7-remoted.c '"' '/run/x7-usb-bound[^"]*' '",'
agree

begin "the /boot mount's state file"
copy $INIT/S00x7boot '^BOOTSTATE=' "$word"
copy $INIT/S07x7kexec 'echo mount-failed 2>/dev/null > ' "$word"
copy $FE/security.c "#define${SP}SEC_BOOT_STATE$SP\"" "$str"
agree
begin "the AVP memory's state file"
copy $INIT/S40x7ram '^S=' "$word"
copy $INIT/S41x7zram 'test -f ' "$word" ' && read'
copy $LAUNCH '^RAMSTATE=' "$word"
copy $FE/launch.c "#define${SP}RAM_STATE$SP\"" "$str"
agree
begin "the accent state file"
copy $FE/theme.c "#define${SP}ACCENT_STATE$SP\"" "$str"
copy $LAUNCH '^ACCENT=' "$word"
agree

# a misspelt name in a copy nobody listed above: every name of these three
# kinds is one of the known ones
found=$(grep -noE '/run/x7-(emu|app|power)[A-Za-z0-9._-]*' $SOURCES /dev/null
	grep -noE '/run/x7-(emu|app|power)[A-Za-z0-9._-]*' $PATCHES /dev/null)
[ -n "$found" ] || fail "names: no /run/x7-emu, x7-app or x7-power name anywhere"
bad=0
while IFS=: read -r f line name; do
	name=${name%.}
	case ${name#/run/} in
	x7-emu.cmd|x7-emu.info|x7-emu.cheats|x7-emu.app|x7-emu.port) ;;
	x7-emu.|x7-emu|x7-emu.log) ;;	# x7-launch's glob, the remote's log
	x7-app.pid|x7-app.pid.tmp) ;;
	x7-power-off|x7-power-resume) ;;
	*) fail "names: $f:$line spells '$name', none of the known names"; bad=1 ;;
	esac
done <<<"$found"
[ $bad = 0 ] && ok "names: every /run/x7-{emu,app,power}* spelt is a known one"

# ========================================================= message words
echo "== message words =="
# the lines of a patch series that a later patch takes out again, as
# "file:line": they are not in the emulator any more, so their words do not
# count (the patches are read in the order they are applied)
DEAD=$(awk '
/^diff / { hunk = 0; next }
!hunk && /^\+\+\+ / { target = $2; next }
/^@@/ { hunk = 1; next }
hunk && /^\+/ { k = target SUBSEP substr($0, 2); at[k] = at[k] FILENAME ":" FNR "\n" }
hunk && /^-/ {
	k = target SUBSEP substr($0, 2)
	if (match(at[k], /[^\n]+\n$/)) {
		printf "%s", substr(at[k], RSTART)
		at[k] = substr(at[k], 1, RSTART - 1)
	}
}' $PATCHES)

# words <pattern> <what precedes the word> <files...>: "file:line word" lines,
# added to $W; a pattern that reads nothing fails
words() {
	local pat=$1 pre=$2 found
	shift 2
	found=$(grep -noE -e "$pat" "$@" /dev/null |
		awk -F: -v dead="$DEAD" '
		BEGIN { n = split(dead, d, "\n"); for (i = 1; i <= n; i++) gone[d[i]] = 1 }
		!(($1 ":" $2) in gone)' |
		sed -E "s@^([^:]+:[0-9]+):($pre)@\\1 @; s@^([^ ]+ [A-Za-z0-9_-]+=?).*@\\1@")
	[ -n "$found" ] || fail "message words: nothing matches '$pat' in $*"
	W="$W${W:+$'\n'}$found"
}
# among <what> <senders' list> <receivers' words> <receivers' name>
among() {
	local at w n=0 bad=0
	while read -r at w; do
		[ -n "$w" ] || continue
		n=$((n + 1))
		case " $3 " in
		*" $w "*) ;;
		*) fail "$1: $at says '$w', which $4 does not ($3)"; bad=1 ;;
		esac
	done <<<"$2"
	if [ $n = 0 ]; then
		fail "$1: nothing read for $4"
	elif [ -z "$3" ]; then
		fail "$1: no words read from $4"
	elif [ $bad = 0 ]; then
		ok "$1: $n uses, all in $4"
	fi
}
list() { echo "$1" | awk '{ print $2 }' | sort -u | tr '\n' ' '; }

C_SEND="$FE/*.c $HW/*.c"
W=; words '"[A-Z][A-Z0-9]*_[A-Z0-9_]*( [^"]*)?\\n"|"RESET\\n"|slot_command\(m, "[A-Z0-9_]+"' \
	'(slot_command\(m, )?"' $C_SEND; sent=$W
# (MENU_TOGGLE and RESET are RetroArch's own commands, not in our patches)
W=; words '\{ *"[A-Z0-9_]+", *command_' '\{ *"' $RA/*.patch; ra=$W
W=; words '^\+.*match_cmd\(line, "[A-Z0-9_]+"' '\+.*match_cmd\(line, "' $PX/*.patch; px=$W
among "emulator commands" "$sent" "$(list "$ra") MENU_TOGGLE RESET " \
	"RetroArch's command table"
among "emulator commands" "$sent" "$(list "$px")" "PCSX4All's match_cmd()"

W=; words '"X7_OSD [a-z]+ ' '"X7_OSD ' $C_SEND
	words 'overlay_name\[\] = \{ "[a-z]+"' 'overlay_name\[\] = \{ "' $HW/x7-hwmon.c
	words 'overlay_name\[\] = \{ "[a-z]+", "[a-z]+"' \
		'overlay_name\[\] = \{ "[a-z]+", "' $HW/x7-hwmon.c
kinds=$W
for e in retroarch:$RA pcsx4all:$PX; do
	W=; words '^\+.*strncmp\(s, "[a-z]+"' '\+.*strncmp\(s, "' ${e#*:}/*.patch
	got_k=$W
	among "X7_OSD kinds" "$kinds" "$(list "$got_k")" "${e%%:*}'s patches"
done

# the info file's keys: what is read is what each writer writes
W=; words 'x7_info_get\("[a-z]+=' 'x7_info_get\("' $FE/*.c
	words 'strncmp\(line, "[a-z]+=' 'strncmp\(line, "' \
		$HW/x7-position.c $SB/x7-sandbox.c
	words 'strcmp\(line, "emu=' 'strcmp\(line, "' $SB/x7-sandbox.c
asked=$W
for e in retroarch:$RA pcsx4all:$PX; do
	W=; words '^\+[^"]*"(emu|state|cheats|last)=([^"]*\\n)?"' '\+[^"]*"' \
		${e#*:}/*.patch
	wrote=$W
	among "info file keys" "$asked" "$(list "$wrote")" "${e%%:*}'s writer"
done
# the emulators' names in emu=: the menu knows what they write
W=; words 'strcmp\(name, "[a-z0-9]+"\)' 'strcmp\(name, "' $FE/ingame.c; knows=$W
W=; words '^\+[^"]*"emu=[a-z0-9]+\\n"' '\+[^"]*"emu=' $RA/*.patch
	words '^\+.*x7_cmd_write_info\(X7_INFO_FILE, "[a-z0-9]+"' \
		'\+.*x7_cmd_write_info\(X7_INFO_FILE, "' $PX/*.patch
	words '"emu=[a-z0-9]+"' '"emu=' $SB/x7-sandbox.c
names=$W
among "emulator names (emu=)" "$names" "$(list "$knows")" "$FE/ingame.c"

# words in the state files
begin "the /boot mount's word for success"
copy $INIT/S00x7boot 'echo ' 'ok' ' > "\$BOOTSTATE"'
copy $FE/security.c 'return strcmp\(buf, "' '[a-z-]+' '"\) != 0'
agree
begin "the AVP memory's word for 'on its way'"
copy $INIT/S40x7ram 'echo ' 'pending' ' > "\$S"'
copy $INIT/S41x7zram 'test "\$s" = ' '[a-z]+'
copy $LAUNCH 'test "\$ram" = ' '[a-z]+'
copy $FE/launch.c 'ram_pending = !strcmp\(buf, "' '[a-z]+' '"\)'
agree

# the accent: x7-launch reads the keys theme.c writes, and the variables
# it exports are the ones the emulators and the sandbox name
W=; words '^[[:space:]]+[a-z]+\) a_[a-z]+=' '[[:space:]]+' $LAUNCH; keys=$W
W=; words '(\\n|")[a-z]+=' '\\n|"' <(
	sed -n '/^static int accent_state_write/,/^}/p' $FE/theme.c)
written=$(echo "$W" | tr -d '=')
among "accent state keys" "$keys" "$(list "$written")" "$FE/theme.c"
begin "the accent's environment variables"
v=$(grep -oE 'export X7_OSD_[A-Z0-9_ ]+' $LAUNCH | grep -oE 'X7_OSD_[A-Z]+')
[ -n "$v" ] && put "$LAUNCH (export)" "$(sorted "$v")" ||
	miss "no export of X7_OSD_* in $LAUNCH"
v=$(grep -oE '"X7_OSD_[A-Z]+"' $SB/x7-sandbox.c | tr -d '"')
[ -n "$v" ] && put "$SB/x7-sandbox.c" "$(sorted "$v")" ||
	miss "no X7_OSD_* in $SB/x7-sandbox.c"
for d in $RA $PX; do
	v=$(grep -hE '^\+.*x7[a-z]*_osd_env\("X7_OSD_' $d/*.patch |
		grep -oE 'X7_OSD_[A-Z]+')
	[ -n "$v" ] && put "$d/*.patch" "$(sorted "$v")" ||
		miss "no X7_OSD_* read in $d"
done
agree

[ $rc = 0 ] && ok "check-constants: all copies agree"
exit $rc

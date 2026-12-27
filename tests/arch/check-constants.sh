#!/bin/bash
# check-constants - constants written twice, in two programs, must agree:
# save-state slots, the exit codes of x7-launch, x7-usb-transfer,
# x7-datarepair and x7-position, the language ids, and the file names and
# message words that programs spell out for each other. Every copy is read
# from the sources; a family that finds fewer copies than it names as its
# minimum fails, so no check can pass on nothing. A new copy of a constant
# belongs in this file. Reads sources only: nothing is built or written.
cd "$(dirname "${BASH_SOURCE[0]}")/../.." || exit 1
export LC_ALL=C

FE=br2-external/package/x7-frontend/src
HW=br2-external/package/x7-hwmon/src
SB=br2-external/package/x7-sandbox/src
RM=br2-external/package/x7-remote/src
OVL=br2-external/board/r36sx/overlay
RA=br2-external/package/retroarch
pc_out=$(bash tests/lib/fork-src.sh pcsx4all \
	"check-constants, check-paths and data_check")
case $? in
0)
	PC_SRC=$pc_out
	trap 'rm -rf "$PC_SRC"' EXIT
	PC_PORT=$PC_SRC/src/port/r36sx
	pc_gone=0
	;;
1)
	PC_PORT=
	pc_gone=1
	echo "$pc_out"
	;;
*)
	printf '%s\n' "$pc_out"
	exit 1
	;;
esac
BIN=$OVL/usr/bin
SBIN=$OVL/usr/sbin
LIBEXEC=$OVL/usr/libexec
INIT=$OVL/etc/init.d
COMMON=br2-external/common
SP='[[:space:]]+'
rc=0

ok() { echo "ok: $*"; }
fail() { echo "FAIL: $*"; rc=1; }

# ------------------------------------------------ where the copies live
# The programs that are, or are about to be, more than one file. After a
# split or a rename, change the list here and nowhere else.
#
# A constant that moves into br2-external/common/ (C) or x7-data.sh (the
# data card's scripts) needs no change here when the pattern of its family
# still finds its definition there: the family's minimum then no longer
# applies, and writing the value out again fails (see agree). A definition
# under a new name is not found: add the name to the family's pattern.
# need <list> <files>: they must be there. may <list> <files>: added when a
# split has made them. Neither adds a file twice. (No $(...) around these:
# fail has to reach rc.)
need() {
	local f
	for f in "${@:2}"; do
		[ -f "$f" ] || fail "listed file missing: $f"
	done
	may "$@"
}
may() {
	local f
	for f in "${@:2}"; do
		[ -f "$f" ] || continue
		case " ${!1} " in
		*" $f "*) ;;
		*) printf -v "$1" '%s' "${!1:+${!1} }$f" ;;
		esac
	done
}
LAUNCH_C= LAUNCH_SH= HWMON_C= CARD_SH= POSITION_C= INGAME_C= USBXFER_C=
BROWSER_C= COMMON_C=

# the frontend's launcher (launch.c and its launch_*.c)
need LAUNCH_C $FE/launch.c $FE/launch.h
may LAUNCH_C $FE/play.[ch] $FE/fnhold.[ch] $FE/apps_run.[ch] $FE/launch[-_]*.[ch]
# x7-launch and its parts: every /usr/libexec file it sources, x7-launch*
need LAUNCH_SH $BIN/x7-launch
for p in $(sed -E 's/^[[:space:]]*#.*//' $BIN/x7-launch |
	grep -oE '(^|&&|\|\||;|then|\$\()[[:space:]]*\.[[:space:]]+[^[:space:];]+' |
	sed -E 's/.*\.[[:space:]]+//; s/["\x27]//g'); do
	if [ -f "$LIBEXEC/${p##*/}" ]; then
		may LAUNCH_SH "$LIBEXEC/${p##*/}"
	else
		case $p in
		*libexec*|\$*) fail "$BIN/x7-launch sources '$p':" \
			"no such file in $LIBEXEC" ;;
		esac
	fi
done
may LAUNCH_SH $LIBEXEC/x7-launch*
# x7-hwmon (one program; hwmon-*.c and hwmon.h once split)
need HWMON_C $HW/x7-hwmon.c
may HWMON_C $HW/hwmon.h $HW/hwmon-*.c
# the scripts that change the data card (x7-data.sh: what they will share)
need CARD_SH $SBIN/x7-usb-transfer $SBIN/x7-datarepair $INIT/S05x7data
may CARD_SH $LIBEXEC/x7-data.sh
need POSITION_C $HW/x7-position.c
need INGAME_C $FE/ingame.c
need USBXFER_C $FE/usbxfer.c
need BROWSER_C $HW/x7-browser.c
may COMMON_C $COMMON/*.[ch]
# ------------------------------------------------------------ a family
# begin <name>, then copy/copies/put each place, then agree <minimum>
begin() { fam=$1 where=() got=() broken=0 prefix=; }
put() { where+=("$1"); got+=("$2"); }
miss() { fail "$fam: $*"; broken=1; }

# every <before><value><after> in the file holds one copy of <value> (EREs;
# no '@' in them). $prefix is put in front of it (a folder the source writes
# separately). 1 when the file holds none
copy_in() {
	local f=$1 pre=$2 val=$3 suf=${4:-} found line v
	local strip=(-e "s@^([0-9]+):(${pre#^})@\\1 @")
	[ -n "$suf" ] && strip+=(-e "s@(${suf})\$@@")
	found=$(grep -noE -e "$pre($val)$suf" "$f" | sed -E "${strip[@]}")
	[ -n "$found" ] || return 1
	while read -r line v; do
		put "$f:$line" "$prefix$v"
	done <<<"$found"
}
# copy <file> <before> <value> [<after>]: the file must hold a copy
copy() {
	copy_in "$@" ||
		miss "no copy found in $1 (pattern: $2($3)${4:-})"
}
# copies "<files>" <before> <value> [<after>]: over a list; a file without
# one is no error here, agree counts the family's copies
copies() {
	local f
	for f in $1; do
		copy_in "$f" "$2" "$3" "${4:-}"
	done
}

# the C sources that must not write out again what common/ defines
C_USERS=$(find $FE $HW $SB $RM -type f \( -name '*.c' -o -name '*.h' \) \
	! -name font_roboto.h ! -name icons_data.h ! -name arcade_db.h \
	! -name stb_image.h | sort)

# agree [<minimum copies>]
agree() {
	local min=${1:-1} i bad=0 chome= shome= line
	if [ ${#got[@]} -lt 1 ]; then
		miss "no copy at all"
		return
	fi
	for i in "${where[@]}"; do
		case $i in
		$COMMON/*) chome=1 ;;
		$LIBEXEC/x7-data.sh:*) shome=1 ;;
		esac
	done
	for ((i = 1; i < ${#got[@]}; i++)); do
		[ "${got[i]}" = "${got[0]}" ] && continue
		fail "$fam: ${where[0]} says '${got[0]}', ${where[i]} says '${got[i]}'"
		bad=1
	done
	# one definition in a shared home: its users must not write it again.
	# x7-remoted is built without common/: a copy of its own may stay, when
	# it is one of those compared above
	case ${got[0]} in
	/*)
		if [ -n "$chome" ]; then
			while read -r line; do
				[ -n "$line" ] || continue
				case $line in
				$RM/*) case " ${where[*]} " in
					*" ${line%:*} "*) continue ;;
					esac ;;
				esac
				fail "$fam: ${line%:*} writes \"${got[0]}\" out again; $COMMON/ defines it"
				bad=1
			done <<<"$(grep -nF "\"${got[0]}\"" $C_USERS /dev/null | cut -d: -f1-3)"
		fi
		if [ -n "$shome" ]; then
			for i in $CARD_SH; do
				[ "$i" = $LIBEXEC/x7-data.sh ] && continue
				line=$(grep -vE '^[[:space:]]*#' $i |
					grep -cE "${got[0]//./\\.}([^A-Za-z0-9._-]|\$)")
				[ "$line" = 0 ] && continue
				fail "$fam: $i writes ${got[0]} out again; x7-data.sh defines it"
				bad=1
			done
		fi
		;;
	esac
	if [ -z "$chome$shome" ] && [ ${#got[@]} -lt $min ]; then
		fail "$fam: ${#got[@]} copies (${where[*]}), at least $min expected:" \
			"a copy was lost, renamed or moved to a file not in the lists above"
		bad=1
	fi
	[ $bad = 0 ] && [ $broken = 0 ] &&
		ok "$fam: '${got[0]}' (${#got[@]}: ${where[*]})"
}

# value "<files>" <before> <value> [<after>]: the one copy, into $v
value() {
	begin "$2"
	copies "$@"
	v=${got[0]:-}
	if [ ${#got[@]} != 1 ]; then
		miss "${#got[@]} values in $1 for $2"
		return 1
	fi
}

# the sources of the programs (no generated or third-party data)
sources() {
	echo "$C_USERS"
	[ -n "$COMMON_C" ] && printf '%s\n' $COMMON_C
	find $OVL -type f
}
SOURCES=$(sources | sort)
PATCHES=$(ls $RA/*.patch ${PC_PORT:+"$PC_PORT"/*.c "$PC_PORT"/*.h} 2>/dev/null)
[ -n "$SOURCES" ] && [ -n "$PATCHES" ] || fail "no sources or no patches found"

# ====================================================== save-state slots
echo "== save-state slots =="
begin "slot of a Game Switcher position"
copies "$FE/positions.h $POSITION_C $COMMON_C" \
	"#define${SP}[A-Z0-9_]*(POS_SLOT|STATE_SLOT)$SP" '[0-9]+'
copies "$POSITION_C $COMMON_C" 'SAVE_STATE_SLOT ' '[0-9]+'
agree 4
pos=${got[0]}
slot_home=
for i in "${where[@]}"; do
	case $i in $COMMON/*) slot_home=1 ;; esac
done
value "$FE/security.c $COMMON_C" "#define${SP}[A-Z0-9_]*LIMIT_SLOT$SP" '[0-9]+'
lim=$v
value "$INGAME_C $COMMON_C" "#define${SP}(X7[A-Z0-9_]*_)?SLOTS$SP" '[0-9]+'
menu=$v

# any slot number typed into a command anywhere is one of the two
found=$(grep -noE '(SAVE|LOAD)_STATE_SLOT( %d\\n)?"?,?[[:space:]]*[0-9]+' \
	$SOURCES /dev/null)
# (once common/ holds the slots, no command need type a number)
[ -n "$found" ] || [ -n "$slot_home" ] ||
	fail "slot numbers in commands: none found at all"
n=0 bad=0
while IFS=: read -r f line text; do
	[ -n "$f" ] || continue
	num=${text##*[!0-9]}
	n=$((n + 1))
	[ "$num" = "$pos" ] || [ "$num" = "$lim" ] || {
		fail "slot in a command: $f:$line says $num;" \
			"the position's slot is $pos, the time's-up state's $lim"
		bad=1
	}
	case $slot_home:$f in
	1:$COMMON/*) ;;
	1:*.[ch])
		fail "slot: $f:$line writes $num out again; $COMMON/ defines the slots"
		bad=1 ;;
	esac
done <<<"$found"
[ -n "$found" ] && [ $bad = 0 ] && ok "slot numbers typed into commands: $n read"
found=$(grep -noE "#define[[:space:]]+[A-Z0-9_]*_SLOT[[:space:]]+[0-9]+" \
	$SOURCES /dev/null)
while IFS=: read -r f line text; do
	read -r _ name _ <<<"$text"
	case $name in
	*POS_SLOT|*STATE_SLOT|*LIMIT_SLOT) ;;
	*) fail "slot: $f:$line defines $name, which this check does not know" ;;
	esac
done <<<"$found"

# the ranges: the FN menu's slots stay below both special ones, and both
# emulators and the menu's reader of last= take them
value "$INGAME_C $COMMON_C" 'v > ' '[0-9]+'
readmax=$v
value $RA/0002-x7-command-channel.patch 'command_parse_uint\(&arg, ' '[0-9]+' ', &slot'
ramax=$v
pxline=
if [ -n "$PC_PORT" ]; then
	pxline=$(grep -nE "^#define${SP}X7_STATE_SLOT_MAX$SP[0-9]+" \
		"$PC_PORT"/*.c "$PC_PORT"/*.h | tail -n 1)
fi
pxmax=${pxline##*[!0-9]}
[ -n "$pxmax" ] || [ -z "$PC_PORT" ] ||
	fail "slot: no X7_STATE_SLOT_MAX in $PC_PORT"
bad=0
[ -n "$pos" ] && [ -n "$lim" ] && [ -n "$menu" ] || bad=1
if [ $bad = 0 ]; then
	[ "$menu" -lt "$lim" ] && [ "$menu" -lt "$pos" ] && [ "$lim" != "$pos" ] || {
		fail "slot: the FN menu's SLOTS ($FE/ingame.c) is $menu, the" \
			"time's-up state's slot $lim, the position's $pos: they overlap"
		bad=1
	}
	ranges=("$readmax:the reader of last=" \
		"$ramax:$RA/0002 (command_state_slot)")
	[ -z "$pxmax" ] || ranges+=("$pxmax:${pxline%%:*} (X7_STATE_SLOT_MAX)")
	for max in "${ranges[@]}"; do
		m=${max%%:*}
		[ -n "$m" ] && [ "$pos" -le "$m" ] && [ "$lim" -le "$m" ] || {
			fail "slot: ${max#*:} takes up to '$m', the slots are $pos and $lim"
			bad=1
		}
	done
fi
[ $bad = 0 ] && ok "slot ranges: menu 1-$menu, time's up $lim, position $pos;" \
	"RetroArch 0-$ramax, ${pxmax:+PCSX4All 0-$pxmax, }ingame reads" \
	"0-$readmax"

# ============================================================ exit codes
echo "== x7-launch's exit codes =="
# what the frontend makes of a code: "file line codes message" for each
# comparison of the exit status, with the first message that follows it
lc=$(for f in $LAUNCH_C; do
	awk -v f="$f" '
	/(code|WEXITSTATUS\(status\)) == [0-9]+/ {
		s = $0; codes = ""; at = NR
		while (match(s, /(code|WEXITSTATUS\(status\)) == [0-9]+/)) {
			m = substr(s, RSTART, RLENGTH); sub(/.*== /, "", m)
			codes = codes (codes == "" ? "" : ",") m
			s = substr(s, RSTART + RLENGTH)
		}
	}
	codes != "" && match($0, /T\("[^"]*/) {
		print f, at, codes, substr($0, RSTART + 3, RLENGTH - 3)
		codes = ""
	}
	END { if (codes != "") print f, at, codes, "(no message)" }' "$f"
done)
[ -n "$lc" ] || fail "exit codes: no comparison of x7-launch's status in $LAUNCH_C"

MSG_BUSY='A game is already running'
MSG_CHILD='Not available in child mode'
MSG_ARCADE='This arcade game needs another emulator'
MSG_ARCH='Not a port for this console'
MSG_FILES='Needs game files'
MSG_START='Could not start the port'
MSG_BOX='This port needs a newer X7 Game system'
# readers <message>: the frontend's codes for it, each a copy
readers() {
	local f line codes msg n=0
	while read -r f line codes msg; do
		case $msg in
		"$1"*) put "$f:$line" "$codes"; n=$((n + 1)) ;;
		esac
	done <<<"$lc"
	[ $n -gt 0 ] || miss "no exit code compared for \"$1\" in $LAUNCH_C"
}
# after <text>: the "exit N" within 3 lines after the line with text, in
# x7-launch or a part of it
after() {
	local found
	found=$(awk -v mark="$1" '
	FNR == 1 { at = 0 }
	index($0, mark) { at = FNR; next }
	at && FNR <= at + 3 && match($0, /exit [0-9]+/) {
		print FILENAME ":" FNR, substr($0, RSTART + 5, RLENGTH - 5); at = 0
	}' $LAUNCH_SH)
	[ -n "$found" ] || { miss "no exit after \"$1\" in $LAUNCH_SH"; return 1; }
	after_at=${found%% *} after_code=${found##* }
}

begin "exit code: a game is already running"
readers "$MSG_BUSY"
after 'a game is already running' && put "$after_at" "$after_code"
agree 2
begin "exit code: not available in child mode"
readers "$MSG_CHILD"
copies "$LAUNCH_SH" 'refuse ' '[0-9]+' ' ("app \$app" )?"not available in child mode"'
agree 4
begin "exit code: an arcade set no core runs"
readers "$MSG_ARCADE"
copies "$LAUNCH_SH" 'refuse ' '[0-9]+' ' "\$\{rom##\*/\}" "\$pick"'
copy $BROWSER_C 'WEXITSTATUS\(status\) == ' '[0-9]+'
agree 3
begin "exit code: invalid port, or not for this console"
readers "$MSG_ARCH"
copies "$LAUNCH_SH" '1:invalid\) pt_refuse ' '[0-9]+'
copies "$LAUNCH_SH" '3:arch\) pt_refuse ' '[0-9]+'
agree 3
begin "exit code: a port's game files are missing"
readers "$MSG_FILES"
copies "$LAUNCH_SH" '2:missing\) pt_refuse ' '[0-9]+'
agree 2
begin "exit codes: bad usage, or no data partition"
readers "$MSG_START"
usage= nodata=
after 'usage: x7-launch --port <id>' && usage=$after_code at=$after_at
nodata=$(sed -nE 's/.*pt_refuse ([0-9]+) "no data partition.*/\1/p' $LAUNCH_SH)
[ -n "$nodata" ] || miss "no 'no data partition' refusal of a port in $LAUNCH_SH"
[ -n "$usage" ] && [ -n "$nodata" ] && put "$at" "$usage,$nodata"
agree 2
begin "exit code: the box could not be built"
readers "$MSG_BOX"
copy $SB/x7-sandbox.c "#define${SP}EXIT_BOX$SP" '[0-9]+'
agree 2

# both ways: no comparison in the frontend's launcher this check does not
# know, and no refusal in x7-launch that the launcher does not name
bad=0 known=" "
while read -r f line codes msg; do
	case $msg in
	"$MSG_BUSY"*|"$MSG_CHILD"*|"$MSG_ARCADE"*|"$MSG_ARCH"*|"$MSG_FILES"*) ;;
	"$MSG_START"*|"$MSG_BOX"*) ;;
	*) fail "exit codes: $f:$line compares $codes (\"$msg\")," \
		"which this check does not know"; bad=1 ;;
	esac
	known="$known${codes//,/ } "
done <<<"$lc"
# other comparisons than ==: only x7-datarepair's (checked below)
while IFS=: read -r f line text; do
	[ -n "$f" ] || continue
	case $text in
	*'WEXITSTATUS(status) >= '*) ;;
	# the missing BIOS message and the try with MAME 2000: not for a start
	# that x7-launch refused (it exits with nothing else, checked below)
	*'WEXITSTATUS(status) != '[345]) ;;
	*) fail "exit codes: $f:$line compares with $text, which this check does not know"
		bad=1 ;;
	esac
done <<<"$(grep -noE '(\bcode|WEXITSTATUS\(status\)) (!=|>=|<=|>|<) [0-9]+' $LAUNCH_C /dev/null)"
# an exit status read in a file that is not in the list would go unchecked
for f in $FE/*.c $FE/*.h; do
	case " $LAUNCH_C " in *" $f "*) continue ;; esac
	found=$(grep -nE '(\bcode|WEXITSTATUS\([a-z_]+\)) *(==|!=|>=|<=|>|<) *[0-9]+' $f |
		head -n 1)
	[ -z "$found" ] && continue
	fail "exit codes: $f:${found%%:*} compares an exit status: add the file" \
		"to LAUNCH_C if it is part of the launcher"
	bad=1
done
for f in $LIBEXEC/*; do
	case " $LAUNCH_SH " in *" $f "*) continue ;; esac
	grep -qE '^[^#]*\b(pt_)?refuse [0-9]+' "$f" || continue
	fail "exit codes: $f refuses a launch and is not in LAUNCH_SH"
	bad=1
done
made=$(grep -nvE '^[[:space:]]*#' $LAUNCH_SH /dev/null |
	grep -E '\b(exit|refuse|pt_refuse) [0-9]+')
[ -n "$made" ] || fail "exit codes: none found in $LAUNCH_SH"
while IFS=: read -r f line text; do
	for num in $(echo "$text" | grep -oE '\b(exit|refuse) [0-9]+|pt_refuse [0-9]+' |
		grep -oE '[0-9]+$'); do
		[ "$num" -lt 2 ] && continue
		case $known in
		*" $num "*) ;;
		*) fail "exit codes: $f:$line exits $num," \
			"which the frontend never compares"; bad=1 ;;
		esac
	done
done <<<"$made"
[ $bad = 0 ] && ok "exit codes: the frontend and x7-launch know no others"

echo "== x7-usb-transfer's exit codes (usbxfer.c reads them) =="
# The frontend acts differently on 0, 1, 2, 3 and 9, and takes every other
# failure alike. Both sides are written down here: when one changes, read
# the other, then change the line. Script, per function ("-": outside
# them): how many returns give each of 0 1 2 3 9, and which other codes.
XFER=$SBIN/x7-usb-transfer
# sh_codes <file> <function|->: the literal return/exit/rc= codes in it
sh_codes() {
	awk -v fn="$2" '
	/^[a-z_0-9]+\(\)[ \t]*\{/ { cur = $1; sub(/\(.*/, "", cur) }
	/^\}/ { cur = ""; next }
	{
		s = $0; sub(/(^|[ \t])#.*/, "", s)
		while (match(s, /(^|[ \t;{|&\047])(return |exit |rc=)[0-9]+/)) {
			m = substr(s, RSTART, RLENGTH); sub(/.*[ =]/, "", m)
			if ((cur == "" ? "-" : cur) == fn) print m
			s = substr(s, RSTART + RLENGTH)
		}
	}' "$1"
}
# xfer <function> "<code:count ...>" "<other codes>"
xfer() {
	local got told other c
	got=$(sh_codes $XFER "$1")
	told=$(echo $(echo "$got" | grep -xE '[01239]' | sort -n | uniq -c |
		awk '{ print $2 ":" $1 }'))
	other=$(echo $(echo "$got" | grep -vxE '[01239]' | sort -nu))
	if [ "$told" = "$2" ] && [ "$other" = "$3" ]; then
		ok "x7-usb-transfer $1: codes (code:returns) ${told:-none}, others ${other:-none}"
		return
	fi
	fail "x7-usb-transfer $1: codes (code:returns) '$told', others '$other';" \
		"this check has '$2', others '$3': see what $USBXFER_C does with them"
}
xfer start '0:2 1:2 2:4 3:1 9:2' '4 5 6'
xfer stop '0:2 1:3 2:2 3:1 9:2' ''
xfer mount_again '0:1 2:2 3:1' '6'
xfer locked '' '7 8'
xfer - '0:3' '64'
# usbxfer.c: how often it compares a result with each code
USBX_READS='!=0:1 !=1:2 !=2:1 !=3:1 !=9:1 ==0:3 ==1:3 ==2:1 ==3:1 ==9:4 >0:1'
found=$(echo $(grep -ohE '\brc (==|!=|>=|<=|>|<) -?[0-9]+' $USBXFER_C |
	awk '{ print $2 $3 }' | sort | uniq -c | awk '{ print $2 ":" $1 }' | sort))
if [ "$found" = "$USBX_READS" ]; then
	ok "x7-usb-transfer: usbxfer.c's comparisons ($found)"
else
	fail "x7-usb-transfer: $USBXFER_C compares '$found', this check has" \
		"'$USBX_READS': see what $XFER returns there"
fi

echo "== x7-datarepair's exit codes (the frontend and x7-browser read them) =="
DR=$SBIN/x7-datarepair
begin "datarepair exit: no problems"
copy $DR 'Exit: ' '[0-9]+' ' no problems'
copy $DR '^[[:space:]]*0\) result=' '[0-9]+'
agree 2
dr_ok=${got[0]}
begin "datarepair exit: problems repaired"
copy $DR 'no problems, ' '[0-9]+' ' problems repaired'
copy $DR '^[[:space:]]*1\) result=' '[0-9]+'
agree 2
dr_fixed=${got[0]}
begin "datarepair exit: problems left, and the lowest the readers take as failed"
copy $DR 'repaired, ' '[0-9]+' ' problems left'
copy $DR '^[[:space:]]*\*\) result=' '[0-9]+'
copy $DR 'test \$result -lt ' '[0-9]+'
copy $DR '&& result=' '[0-9]+'
copies "$LAUNCH_C" 'WEXITSTATUS\(status\) >= ' '[0-9]+'
copy $BROWSER_C 'WEXITSTATUS\(status\) >= ' '[0-9]+'
agree 6
dr_left=${got[0]}
begin "datarepair exit: could not run"
copy $DR 'left, ' '[0-9]+' ' could not run'
copy $DR '\bexit ' '[0-9]+'
agree 2
if [ "$dr_ok" -lt "$dr_left" ] && [ "$dr_fixed" -lt "$dr_left" ] &&
	[ "${got[0]}" -gt "$dr_left" ] && grep -qxF 'exit $result' $DR; then
	ok "datarepair exits: $dr_ok, $dr_fixed below $dr_left, could not run ${got[0]} above"
else
	fail "datarepair exits: no problems $dr_ok and repaired $dr_fixed must be" \
		"below 'left' $dr_left, 'could not run' ${got[0]} above it, and $DR" \
		"must end with 'exit \$result'"
fi

echo "== x7-position's exit codes (the frontend reads them) =="
# (x7-hwmon starts x7-position too, but ignores SIGCHLD and reads no status)
# c_returns <function>: "file:line N" for each literal return of it
c_returns() {
	awk -v fn="$1" '
	FNR == 1 { on = 0; head = 0 }
	!on && /^[a-z]/ && index($0, " " fn "(") { head = 1 }
	head && /;[ \t]*$/ { head = 0 }
	head && /^\{/ { on = 1; head = 0; next }
	on && /^\}/ { on = 0 }
	on && match($0, /return [0-9]+;/) {
		print FILENAME ":" FNR, substr($0, RSTART + 7, RLENGTH - 8)
	}' $POSITION_C
}
saved=$(c_returns save_inner)
used=$(c_returns usage)
[ -n "$saved" ] && [ -n "$used" ] ||
	fail "x7-position: no return read from save_inner() or usage() in $POSITION_C"
# returns "<lines>" <yes|no>: the zero returns, or the others
returns() {
	local at n
	while read -r at n; do
		[ -n "$at" ] || continue
		case $2:$n in
		yes:0|no:[!0]*) put "$at" "$n" ;;
		esac
	done <<<"$1"
}
begin "x7-position exit: saved"
returns "$saved" yes
[ ${#got[@]} = 1 ] || miss "save_inner() returns 0 in ${#got[@]} places, 1 expected"
copies "$LAUNCH_C" '"\(' '[0-9]+' ' saved, '
agree 2
begin "x7-position exit: not saved"
returns "$saved" no
copies "$LAUNCH_C" 'saved, ' '[0-9]+' ' it failed'
agree 2
begin "x7-position exit: bad usage"
returns "$used" yes
returns "$used" no
copies "$LAUNCH_C" 'says why, ' '[0-9]+' ' usage'
agree 2
# any code but 0 is "not saved" to the launcher
found=$(for f in $LAUNCH_C; do
	awk '/rc = position_save\(/ { at = NR }
	at && NR > at && /if \(rc/ { sub(/^[ \t]*/, ""); print; at = 0 }' "$f"
done)
if [ "$found" = 'if (rc) {' ]; then
	ok "x7-position: the launcher takes every code but 0 as not saved"
else
	fail "x7-position: after 'rc = position_save(' the launcher has '$found'," \
		"expected 'if (rc) {' ($LAUNCH_C)"
fi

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
	found=$(grep -nE "^[[:space:]]*[0-9]+:$word\)" $LAUNCH_SH /dev/null)
	[ -n "$found" ] || miss "no '<status>:$word)' case in $LAUNCH_SH"
	[ -n "$found" ] && put "$(echo "$found" | cut -d: -f1,2)" \
		"$(echo "$found" | cut -d: -f3- |
			sed -E 's/^[[:space:]]*([0-9]+):([a-z]+).*/\1 \2/')"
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
found=
for f in $LAUNCH_SH; do
	line=$(lineof $f '^[[:space:]]*en\|[^)]*\) ua_lang=\$l')
	[ -n "$line" ] || continue
	found=1
	put "$f:$line" "$(sed -n "${line}p" $f |
		sed -E 's/^[[:space:]]*//; s/\).*//; s/\|/ /g')"
done
[ -n "$found" ] || miss "no 'en|...) ua_lang=\$l' case in $LAUNCH_SH"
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
f=docs/I18N.md
v=$(tr '\n' ' ' <$f |
	sed -nE 's/.*uses a comma +in ([^.]*), a point otherwise.*/\1/p' |
	sed 's/ and / /; s/,/ /g')
[ -n "$v" ] && put "$f:$(lineof $f 'uses a comma')" "$(sorted "$v")" ||
	miss "no 'uses a comma in ..., a point otherwise' in $f"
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

# The lists written out by hand, in documents and tests: each names every
# language, English or not, in any order. A list: 12 or more ids in a row,
# with no other word, bracket or full stop between them. After each file, how
# many it has.
lists_in() {	# lists_in <file>: "<line> <its ids>" of each list
	awk -v ids="$ids" '
	BEGIN { n = split(ids, a, " "); for (i = 1; i <= n; i++) is[a[i]] = 1 }
	function done_() { if (len >= 12) print at run; len = 0; run = "" }
	{
		s = $0
		gsub(/[().]/, " = ", s)
		m = split(s, w, /[^A-Za-z0-9_=-]+/)
		for (i = 1; i <= m; i++) {
			if (w[i] == "")
				continue
			if (!(w[i] in is))
				done_()
			else {
				if (!len++)
					at = NR
				run = run " " w[i]
			}
		}
	}
	END { done_() }' "$1"
}
all=$(sorted "$ids")
drafts=$(sorted "${ids#en }")
bad=0 n=0
for at in docs/APP-PLATFORM.md:2 docs/MAKING-APPS.md:4 docs/I18N.md:1 \
	tools/i18n/review.py:1 tests/sandbox/run-tests.sh:2 \
	tests/frontend/scenarios2.sh:1; do
	f=${at%:*}
	found=0
	while read -r line list; do
		[ -n "$line" ] || continue
		found=$((found + 1))
		case $(sorted "$list") in
		"$all" | "$drafts") ;;
		*) fail "languages: $f:$line lists '$list', $GEN lists '$ids'"; bad=1 ;;
		esac
	done <<<"$(lists_in "$f")"
	[ "$found" = "${at#*:}" ] || {
		fail "languages: $f has $found written-out lists, not ${at#*:}"
		bad=1
	}
	n=$((n + found))
done
[ $bad = 0 ] && ok "written-out language lists ($n: documents, tests) are complete"

# ============================================================ file names
echo "== file names two programs share =="
str='[^"]+'
word='[^[:space:];]+'
# C: every program that writes the name, and common/ once it holds it
EMU_C="$INGAME_C $LAUNCH_C $HWMON_C $POSITION_C $COMMON_C"

begin "the emulator's command FIFO"
copies "$EMU_C" "#define$SP[A-Z0-9_]*(CMD_FIFO|EMU_CMD)$SP\"" "$str"
copies "$LAUNCH_SH" '^IN=' "$word"
agree 5

# the RetroArch patch writes the folder apart from the name
value $RA/0002-x7-command-channel.patch "\\+#define${SP}X7_RUN_DIR$SP\"" "$str"
ra_run=$v
emu_file() {	# emu_file <info|cheats> <C macros> <fork's> <sandbox's>
	begin "the emulator's $1 file"
	copies "$EMU_C" "#define$SP[A-Z0-9_]*($2)$SP\"" "$str"
	local f found
	if [ -n "$PC_PORT" ]; then
		found=$(grep -lE "^#define$SP$3$SP\"" \
			"$PC_PORT"/*.c "$PC_PORT"/*.h)
		[ -n "$found" ] || miss "no $3 in $PC_PORT"
		for f in $found; do
			copy "$f" "#define$SP$3$SP\"" "$str"
		done
	fi
	prefix=$ra_run
	copy $RA/0002-x7-command-channel.patch \
		"\\+#define$SP$3${SP}X7_RUN_DIR \"" "$str"
	prefix=/run/		# the box's own /run is relayed to the real one
	copy $SB/x7-sandbox.c "#define$SP$4$SP\"" "$str"
	prefix=
}
emu_file info 'INFO_FILE|EMU_INFO' X7_INFO_FILE INFO_NAME
copy $RM/x7-remoted.c '"' '/run/[^"]*\.info' '",'
agree $((8 - pc_gone))
emu_file cheats CHEATS_FILE X7_CHEATS_FILE CHEATS_NAME
agree $((4 - pc_gone))

begin "the running app's marker"
copies "$LAUNCH_SH" 'echo "\$(app|userapp)" > ' "$word"
copies "$INGAME_C $COMMON_C" 'path_of\(path, sizeof\(path\), "' '/run/x7-emu[^"]*'
copies "$EMU_C" "#define$SP[A-Z0-9_]*(APP_FILE|EMU_APP)$SP\"" "$str"
agree 5
begin "the running port's marker"
copies "$LAUNCH_SH" 'test -n "\$port" && rm -f ' "$word"
copies "$LAUNCH_SH" '"\$port" "\$pt_menu" > ' "$word"
copies "$EMU_C" "#define$SP[A-Z0-9_]*PORT_FILE$SP\"" "$str"
agree 3

begin "the app pid file"
copies "$LAUNCH_SH" '^APP_PID=' "$word"
copy $INIT/S90x7games 'test -f ' "$word" ' && read -r app'
prefix=/run/
copy $BIN/x7-bench '\$RUN/' 'x7-app[^"]*' '" && read'
prefix=
copies "$LAUNCH_C" 'path_of\(path, sizeof\(path\), "' '/run/[^"]*\.pid' '"'
copies "$LAUNCH_C $HWMON_C $COMMON_C" "#define$SP[A-Z0-9_]*APP_PID$SP\"" "$str"
prefix=/run
copy $SB/x7-sandbox.c 'SB_RUN "' '/x7-app[^"]*\.pid' '"'
prefix=
agree 8

begin "the power-off marker"
copies "$LAUNCH_C $HWMON_C $COMMON_C" "#define$SP[A-Z0-9_]*POWER_OFF_MARK$SP\"" "$str"
agree 2
begin "the power-off resume note"
copies "$LAUNCH_C $HWMON_C $COMMON_C" "#define$SP[A-Z0-9_]*POWER_RESUME$SP\"" "$str"
agree 2

begin "the USB transfer guard"
copies "$CARD_SH" '^GUARD=' "$word"
copies "$CARD_SH" 'test -e ' '/run/x7-usb-transfer[^[:space:];]*' '( \|\||; then)'
copies "$HWMON_C $COMMON_C" "#define$SP[A-Z0-9_]*USB_TRANSFER$SP\"" "$str"
copy $FE/x7files.c "#define${SP}USB_FLAG$SP\"" "$str"
agree 6
begin "the transfer check's mark"
copy $SBIN/x7-usb-transfer '^CHECK=' "$word"
copy $USBXFER_C "#define${SP}XFER_CHECK$SP\"" "$str"
agree 2
begin "the data card's dirty marker"
copies "$CARD_SH" '(DIRTY=|rm -f |echo "\$[a-z0-9]+" > |: > |test -f )' \
	'/run/x7-data\.d[^[:space:];"]*'
copy $INIT/S07x7kexec '^if test -e ' "$word" '; then'
copy $FE/main.c "#define${SP}DIRTY_FILE$SP\"" "$str"
copy $FE/storage.c '"' '/run/x7-data\.[^"]*' '"'
copy $BROWSER_C 'access\("' '/run/x7-data[^"]*' '"'
agree 12
begin "the repair lock"
copies "$CARD_SH $INIT/S90x7games" '^REPAIRLOCK=' "$word"
copies "$SBIN/x7-datarepair" '^LOCK=' "$word"
copy $FE/input.c '"' '/run/x7-datarepair[^"/]*' '["/]'
agree 5

begin "the charge-only mark"
copy $SBIN/x7-usb-transfer '^CHARGE=' "$word"
copy $LIBEXEC/x7-devopts '^CHARGE=' "$word"
copy $USBXFER_C "#define${SP}USB_CHARGE$SP\"" "$str"
copy $RM/x7-remoted.c '"' '/run/x7-usb-charge[^".]*' '",'
agree 4
begin "the charge-only cable-out mark"
copy $SBIN/x7-usb-transfer '^AWAY=' "$word"
copy $LIBEXEC/x7-devopts '^AWAY=' "$word"
copy $RM/x7-remoted.c '"' '/run/x7-usb-charge\.[^"]*' '",'
agree 3
begin "the gadget's bind time"
copy $SBIN/x7-usb-transfer '^BOUND=' "$word"
copy $LIBEXEC/x7-devopts '^BOUND=' "$word"
copy $SBIN/x7-usb-gadget '^BOUND=' "$word"
copy $RM/x7-remoted.c '"' '/run/x7-usb-bound[^"]*' '",'
agree 4

begin "the /boot mount's state file"
copy $INIT/S00x7boot '^BOOTSTATE=' "$word"
copy $INIT/S07x7kexec 'echo mount-failed 2>/dev/null > ' "$word"
copy $FE/security.c "#define${SP}SEC_BOOT_STATE$SP\"" "$str"
agree 3
begin "the AVP memory's state file"
copy $INIT/S40x7ram '^S=' "$word"
copy $INIT/S41x7zram 'test -f ' "$word" ' && read'
copies "$LAUNCH_SH" '^RAMSTATE=' "$word"
copies "$LAUNCH_C" "#define${SP}RAM_STATE$SP\"" "$str"
agree 4
begin "the AVP memory's driver"
copy $INIT/S40x7ram 'for D in ' '/sys/[^;]*' ';'
copies "$LAUNCH_SH" 'for D in ' '/sys/[^;]*' ';'
copies "$LAUNCH_C" "#define${SP}RAM_DRIVER$SP\"" "$str"
agree 3
begin "the mark of the menu's first picture"
copy $FE/main.c 'path_of\(path, sizeof\(path\), "' '/run/x7-menu[^"]*' '"'
copy $INIT/rcL '^MENU=' "$word"
copies "$HWMON_C" "#define${SP}MENU_UP$SP\"" "$str"
copy $SBIN/x7-report 'read -r up _ 2>/dev/null < ' "$word"
agree 4
begin "the mark of the start's second half"
copy $INIT/rcL '^DONE=' "$word"
copy $LIBEXEC/x7-after 'while ! test -e ' '/run/[^ ]*' ' &&'
agree 2
begin "the pid of the start's second half"
copy $INIT/rcL '^PIDFILE=' "$word"
copy $INIT/rcK 'test -f ' '/run/x7-late[^ ]*' ' && read'
copy $INIT/rcK 'read -r late < ' "$word"
agree 3
begin "the mark of boot_console"
copy $INIT/S00x7boot 'echo on 2>/dev/null > ' "$word"
copy $INIT/rcS 'test -e ' '/run/x7-boot-console[^ ]*' ' && console=on'
agree 2
begin "the accent state file"
copy $FE/theme.c "#define${SP}ACCENT_STATE$SP\"" "$str"
copies "$LAUNCH_SH" '^ACCENT=' "$word"
agree 2

# a misspelt name in a copy nobody listed above: every name of these kinds
# is one of the known ones
NAMES='/run/x7-(emu|app|power|data|usb-t)[A-Za-z0-9._-]*'
found=$(grep -noE "$NAMES" $SOURCES /dev/null
	grep -noE "$NAMES" $PATCHES /dev/null)
[ -n "$found" ] || fail "names: no /run/x7-emu, x7-app or x7-power name anywhere"
bad=0
while IFS=: read -r f line name; do
	name=${name%.}
	case ${name#/run/} in
	x7-emu.cmd|x7-emu.info|x7-emu.cheats|x7-emu.app|x7-emu.port|x7-emu.core) ;;
	x7-emu.|x7-emu|x7-emu.log) ;;	# x7-launch's glob, the remote's log
	x7-app.pid|x7-app.pid.tmp) ;;
	x7-power-off|x7-power-resume) ;;
	x7-data.dirty|x7-data.state|x7-datarepair.lock) ;;
	x7-usb-transfer|x7-usb-transfer.lock|x7-usb-transfer.check) ;;
	*) fail "names: $f:$line spells '$name', none of the known names"; bad=1 ;;
	esac
done <<<"$found"
[ $bad = 0 ] && ok "names: every /run/x7-{emu,app,power,data,usb-t}* spelt is a known one"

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

C_SEND="$FE/*.c $HW/*.c $COMMON_C"
W=; words '"[A-Z][A-Z0-9]*_[A-Z0-9_]*( [^"]*)?\\n"|"RESET\\n"|slot_command\(m, "[A-Z0-9_]+"' \
	'(slot_command\(m, )?"' $C_SEND; sent=$W
# (MENU_TOGGLE and RESET are RetroArch's own commands, not in its patches)
W=; words '\{ *"[A-Z0-9_]+", *command_' '\{ *"' $RA/*.patch; ra=$W
among "emulator commands" "$sent" "$(list "$ra") MENU_TOGGLE RESET " \
	"RetroArch's command table"
if [ -n "$PC_PORT" ]; then
	W=; words 'match_cmd\(line, "[A-Z0-9_]+"' 'match_cmd\(line, "' \
		"$PC_PORT"/*.c
	among "emulator commands" "$sent" "$(list "$W")" \
		"PCSX4All's match_cmd()"
fi

W=; words '"X7_OSD [a-z]+ ' '"X7_OSD ' $C_SEND
	words 'overlay_name\[\] = \{ "[a-z]+"' 'overlay_name\[\] = \{ "' $HWMON_C
	words 'overlay_name\[\] = \{ "[a-z]+", "[a-z]+"' \
		'overlay_name\[\] = \{ "[a-z]+", "' $HWMON_C
kinds=$W
W=; words '^\+.*strncmp\(s, "[a-z]+"' '\+.*strncmp\(s, "' $RA/*.patch
among "X7_OSD kinds" "$kinds" "$(list "$W")" "retroarch patches"
if [ -n "$PC_PORT" ]; then
	W=; words 'strncmp\(s, "[a-z]+"' 'strncmp\(s, "' "$PC_PORT"/*.c
	among "X7_OSD kinds" "$kinds" "$(list "$W")" "PCSX4All's fork"
fi

# the info file's keys: what is read is what each writer writes
W=; words 'x7_info_get\("[a-z]+=' 'x7_info_get\("' $FE/*.c $COMMON_C
	words 'x7emu_info_find\(f, "[a-z]+=' 'x7emu_info_find\(f, "' $POSITION_C
	words 'strncmp\(line, "[a-z]+=' 'strncmp\(line, "' \
		$POSITION_C $SB/x7-sandbox.c $COMMON_C
	words 'strcmp\(line, "emu=' 'strcmp\(line, "' $SB/x7-sandbox.c
asked=$W
W=; words '^\+[^"]*"(emu|state|cheats|last)=([^"]*\\n)?"' '\+[^"]*"' \
	$RA/*.patch
among "info file keys" "$asked" "$(list "$W")" "retroarch patches"
if [ -n "$PC_PORT" ]; then
	W=; words '"(emu|state|cheats|last)=([^"]*\\n)?"' '"' "$PC_PORT"/*.c
	among "info file keys" "$asked" "$(list "$W")" "PCSX4All's fork"
fi
# the emulators' names in emu=: the menu knows what they write
W=; words 'strcmp\(name, "[a-z0-9]+"\)' 'strcmp\(name, "' $INGAME_C $COMMON_C; knows=$W
W=; words '^\+[^"]*"emu=[a-z0-9]+\\n"' '\+[^"]*"emu=' $RA/*.patch
	words '"emu=[a-z0-9]+"' '"emu=' $SB/x7-sandbox.c
if [ -n "$PC_PORT" ]; then
	words 'x7_cmd_write_info\(X7_INFO_FILE, "[a-z0-9]+"' \
		'x7_cmd_write_info\(X7_INFO_FILE, "' "$PC_PORT"/*.c
fi
names=$W
among "emulator names (emu=)" "$names" "$(list "$knows")" "$FE/ingame.c"

# words in the state files
begin "the /boot mount's word for success"
copy $INIT/S00x7boot 'echo ' 'ok' ' > "\$BOOTSTATE"'
copy $FE/security.c 'return strcmp\(buf, "' '[a-z-]+' '"\) != 0'
agree 2
begin "the AVP memory's word for 'on its way'"
copy $INIT/S40x7ram 'echo ' 'pending' ' > "\$S"'
copy $INIT/S41x7zram 'test "\$s" = ' '[a-z]+'
copies "$LAUNCH_SH" 'test "\$ram" = ' '[a-z]+'
copies "$LAUNCH_C" 'ram_pending = .*!strcmp\(buf, "' '[a-z]+' '"\)'
agree 5

# the accent: x7-launch reads the keys theme.c writes, and the variables
# it exports are the ones the emulators and the sandbox name
W=; words '^[[:space:]]+[a-z]+\) a_[a-z]+=' '[[:space:]]+' $LAUNCH_SH; keys=$W
W=; words '(\\n|")[a-z]+=' '\\n|"' <(
	sed -n '/^static int accent_state_write/,/^}/p' $FE/theme.c)
written=$(echo "$W" | tr -d '=')
among "accent state keys" "$keys" "$(list "$written")" "$FE/theme.c"
begin "the accent's environment variables"
v=$(grep -ohE 'export X7_OSD_[A-Z0-9_ ]+' $LAUNCH_SH | grep -oE 'X7_OSD_[A-Z]+')
[ -n "$v" ] && put "x7-launch (export)" "$(sorted "$v")" ||
	miss "no export of X7_OSD_* in $LAUNCH_SH"
v=$(grep -oE '"X7_OSD_[A-Z]+"' $SB/x7-sandbox.c | tr -d '"')
[ -n "$v" ] && put "$SB/x7-sandbox.c" "$(sorted "$v")" ||
	miss "no X7_OSD_* in $SB/x7-sandbox.c"
v=$(grep -hE '^\+.*x7[a-z]*_osd_env\("X7_OSD_' $RA/*.patch |
	grep -oE 'X7_OSD_[A-Z]+')
[ -n "$v" ] && put "$RA/*.patch" "$(sorted "$v")" ||
	miss "no X7_OSD_* read in $RA"
if [ -n "$PC_PORT" ]; then
	v=$(grep -hE 'x7[a-z]*_osd_env\("X7_OSD_' "$PC_PORT"/*.c |
		grep -oE 'X7_OSD_[A-Z]+')
	[ -n "$v" ] && put "$PC_PORT" "$(sorted "$v")" ||
		miss "no X7_OSD_* read in $PC_PORT"
fi
agree $((4 - pc_gone))

[ $rc = 0 ] && ok "check-constants: all copies agree"
exit $rc

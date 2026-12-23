# lib.sh - the differential checks' shared parts (sourced by run-tests.sh).
#
# A family names its readers in READERS ("name" for a C reader, "name.shell"
# for a shell one), puts each reader's answer for one input in ANS[reader],
# and calls
#
#   judge <case> <want> [<reader>[.<shell>]@<TAG>=<answer>]...
#
# <want> is the answer every reader gives, except those listed after it,
# each with the TAG of the written-down reason it differs (reason()). A
# "name@TAG=" entry covers every shell of that reader; "name.shell@TAG=" one.
# I-... tags are intended differences, F... tags are findings: differences
# with no reason in the code, pinned here as today's behaviour so that a
# change in either reader shows up.
#
# Nothing compares silently: a reader with no answer fails, and so do an
# entry that names no reader of the family, one that equals <want> (stale)
# and a tag without a reason.

declare -A ANS REASON USED
READERS=()
FAMILY=
CHECKS=0
CASES=0
FAILS=0
FAM_CASES=0
FAM_CHECKS=0

reason() {	# reason <TAG> <text>
	REASON[$1]=$2
}

fail() {
	echo "FAIL: ${FAMILY:+$FAMILY: }$*"
	FAILS=$((FAILS + 1))
}

family() {	# family <name> <reader>...
	FAMILY=$1
	shift
	READERS=("$@")
	ANS=()
	FAM_CASES=0
	FAM_CHECKS=0
	echo "== $FAMILY: ${READERS[*]} =="
}

family_end() {
	[ "$FAM_CASES" -gt 0 ] || fail "no case ran"
	echo "-- $FAMILY: $FAM_CASES cases, $FAM_CHECKS answers checked"
}

judge() {
	local name=$1 want=$2 r base exp got spec key bad= tags=
	local -A over=() tag=() hit=()

	shift 2
	CASES=$((CASES + 1))
	FAM_CASES=$((FAM_CASES + 1))
	for spec in "$@"; do
		key=${spec%%@*}
		spec=${spec#*@}
		tag[$key]=${spec%%=*}
		over[$key]=${spec#*=}
		[ -n "${REASON[${tag[$key]}]+x}" ] ||
			bad="$bad [$key: no reason written for ${tag[$key]}]"
		[ "${over[$key]}" != "$want" ] ||
			bad="$bad [$key@${tag[$key]} says the common answer: stale]"
	done
	for r in "${READERS[@]}"; do
		base=${r%%.*}
		got=${ANS[$r]-}
		if [ -n "${over[$r]+x}" ]; then
			key=$r
		elif [ -n "${over[$base]+x}" ]; then
			key=$base
		else
			key=
		fi
		if [ -n "$key" ]; then
			exp=${over[$key]}
			hit[$key]=1
			USED[${tag[$key]}]=1
			case " $tags " in
			*" ${tag[$key]} "*) ;;
			*) tags="$tags ${tag[$key]}" ;;
			esac
		else
			exp=$want
		fi
		CHECKS=$((CHECKS + 1))
		FAM_CHECKS=$((FAM_CHECKS + 1))
		if [ -z "$got" ]; then
			bad="$bad [$r gave no answer]"
		elif [ "$got" != "$exp" ]; then
			bad="$bad [$r says '$got', expected '$exp']"
		fi
	done
	for key in "${!over[@]}"; do
		[ -n "${hit[$key]+x}" ] || bad="$bad [$key names no reader]"
	done
	# X7_ANSWERS=<file>: every answer, to compare two trees with diff
	if [ -n "${X7_ANSWERS:-}" ]; then
		for r in "${READERS[@]}"; do
			printf '%s|%s|%s|%q\n' "$FAMILY" "$name" "$r" "${ANS[$r]-}"
		done >>"$X7_ANSWERS"
	fi
	if [ -n "$bad" ]; then
		fail "$name:$bad"
	else
		echo "ok: $FAMILY: $name${tags:+ (differs:$tags)}"
	fi
	ANS=()
}

# the answers of one input that start with a column's name: the family's
# reader functions fill COL["<reader> <column>"], take() picks one column
declare -A COL
take() {	# take <column>
	local r

	ANS=()
	for r in "${READERS[@]}"; do
		ANS[$r]=${COL["$r $1"]-}
	done
}

# <card> <copy>: a copy of a fake card, its unreadable files unreadable there
# too (cp would leave them out, and the reader would meet no file at all)
copy_card() {
	local f
	local -a locked

	rm -rf "$2"
	mapfile -t locked < <(find "$1" -type f -perm 000)
	for f in "${locked[@]}"; do chmod 644 "$f"; done
	cp -a "$1" "$2" || fail "cannot copy the fake card"
	for f in "${locked[@]}"; do chmod 000 "$f" "$2${f#"$1"}"; done
}

# ---------------------------------------------------------------- shells
SHELLS=(sh dash)

# a PATH of BusyBox's own applets, as the console's (and tests/boot's)
bb_toolbox() {
	local a

	[ -n "${X7_BUSYBOX:-}" ] || return 0
	TOOLBOX=$W/bbtools
	mkdir -p "$TOOLBOX"
	for a in awk basename cat chmod cksum cmp cp cut date dd du echo env expr \
		false find grep head ln ls mkdir mv od printf readlink rm sed \
		sha256sum sleep sort stat tail test touch tr true uname wc xargs; do
		ln -sf "$X7_BUSYBOX" "$TOOLBOX/$a"
	done
	SHELLS+=(busybox)
}

# sh_run <shell> <script> [args...]: an empty environment but PATH and HOME
# (XENV="VAR=value ..." adds to it)
sh_run() {
	local shell=$1
	shift
	# shellcheck disable=SC2086 # XENV is words
	case $shell in
	busybox) env -i PATH="$TOOLBOX" HOME="$W" ${XENV:-} "$X7_BUSYBOX" sh "$@" ;;
	*) env -i PATH=/usr/bin:/bin HOME="$W" ${XENV:-} "$shell" "$@" ;;
	esac
}

# shell_readers <name>...: the reader keys "name.shell" for every shell
shell_readers() {
	local n s

	for n in "$@"; do
		for s in "${SHELLS[@]}"; do
			printf '%s.%s ' "$n" "$s"
		done
	done
}

# ---------------------------------------------------------------- extraction
# Product text copied out verbatim, so the reader under test is the product's
# own. A pattern that no longer matches ends the suite: never an empty reader.
extract() {	# extract <src> <first-line regex> <last-line regex> <out>
	local out=$4

	# (the patterns through the environment: awk -v eats their backslashes)
	X7_A=$2 X7_B=$3 awk '
		BEGIN { a = ENVIRON["X7_A"]; b = ENVIRON["X7_B"] }
		!on && $0 ~ a { on = 1 }
		on { print; if ($0 ~ b) { found = 1; exit } }
		END { exit !found }' "$1" >>"$out" || {
		echo "FAIL: ${1##*/} has no block from /$2/ to /$3/ (the test cannot take the reader out)"
		exit 1
	}
}

# one top-level shell function
extract_fn() {	# extract_fn <src> <name> <out>
	extract "$1" "^$2\\(\\) \\{" '^}$' "$3"
}

# <text> <old> <new>: every literal <old> in the file replaced; it must be there
rewrite() {
	local f=$1 old=$2 new=$3 text

	text=$(cat "$f")
	case $text in
	*"$old"*) ;;
	*)
		echo "FAIL: ${f##*/} no longer holds '$old' (the test's rewrite)"
		exit 1
		;;
	esac
	printf '%s\n' "${text//"$old"/"$new"}" >"$f"
}

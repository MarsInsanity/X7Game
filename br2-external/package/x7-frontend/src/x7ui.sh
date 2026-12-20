# SPDX-License-Identifier: GPL-3.0-or-later
# x7ui.sh - X7 Game's dialogs for shell apps, one function each.
#
#   . /usr/share/x7game/x7ui.sh
#   msgbox "Saved" "Your game was copied."
#   if yesno "Delete?" "The file goes for good."; then rm -f "$f"; fi
#   name=$(input "Name" "") || exit 1
#   sel=$(menu "Main" "Play" "Settings" "Quit") || exit 1
#   printf '%s\n' 10 40 70 | progress "Copying" --max 100
#
# Each function runs x7ui and returns its exit status: 0 ok, 1 cancelled
# (B, "no", a timeout), 2 not permitted or unreadable, 3 cannot run, 130
# stopped. The answer, if any, is printed (catch it with $(...)). Options
# of x7ui itself may follow the arguments: yesno "Q" "T" --default no.
# Sourced by BusyBox sh: POSIX only; it sets nothing but X7UI and names
# that start with _x7.

X7UI=${X7UI:-/usr/bin/x7ui}

# _x7n N COUNT: the smaller of the two (shift N fails in a function when
# fewer arguments are there, and ends a script that is not interactive)
_x7n() {
	if [ "$2" -lt "$1" ]; then echo "$2"; else echo "$1"; fi
}

msgbox() {	# msgbox TITLE TEXT [--ok WORD]
	_x7t=${1-} _x7x=${2-}; shift "$(_x7n 2 $#)"
	"$X7UI" msgbox --title "$_x7t" --text "$_x7x" "$@"
}

yesno() {	# yesno TITLE TEXT [--default no] [--yes WORD --no WORD]
	_x7t=${1-} _x7x=${2-}; shift "$(_x7n 2 $#)"
	"$X7UI" yesno --title "$_x7t" --text "$_x7x" "$@"
}

input() {	# input TITLE [TEXT] [--placeholder P --max N --min N --password]
	_x7t=${1-} _x7x=; shift "$(_x7n 1 $#)"
	case ${1-} in
	--*) ;;
	*) if [ $# -gt 0 ]; then _x7x=$1; shift; fi ;;
	esac
	"$X7UI" input --title "$_x7t" --text "$_x7x" "$@"
}

password() {	# password TITLE [--min 4 --max 6]: digits
	_x7t=${1-}; shift "$(_x7n 1 $#)"
	"$X7UI" password --title "$_x7t" "$@"
}

menu() {	# menu TITLE ITEM...: prints the index, from 0
	_x7t=${1-}; shift "$(_x7n 1 $#)"
	"$X7UI" menu --title "$_x7t" -- "$@"
}

list() {	# list TITLE [--cols N --select --index] < lines
	_x7t=${1-}; shift "$(_x7n 1 $#)"
	"$X7UI" list --title "$_x7t" --stdin "$@"
}

progress() {	# progress TITLE [--text T --max N] < values
	_x7t=${1-}; shift "$(_x7n 1 $#)"
	"$X7UI" progress --title "$_x7t" "$@"
}

slider() {	# slider TITLE MIN MAX [VALUE] [--step N --text T]
	_x7t=${1-} _x7a=${2-0} _x7b=${3-100}; shift "$(_x7n 3 $#)"
	_x7v=$_x7a
	case ${1-} in
	--*) ;;
	*) if [ $# -gt 0 ]; then _x7v=$1; shift; fi ;;
	esac
	"$X7UI" slider --title "$_x7t" --min "$_x7a" --max "$_x7b" \
		--value "$_x7v" "$@"
}

picker() {	# picker TITLE AREA [--filter '*.nes' --dir D --save]
	_x7t=${1-} _x7x=${2-}; shift "$(_x7n 2 $#)"
	"$X7UI" picker --title "$_x7t" --area "$_x7x" "$@"
}

toast() {	# toast TEXT [--ms N --wait]
	_x7x=${1-}; shift "$(_x7n 1 $#)"
	"$X7UI" toast --text "$_x7x" "$@"
}

image() {	# image FILE [TITLE]: .x7c or .x7i
	"$X7UI" image --file "${1-}" --title "${2-}"
}

textview() {	# textview FILE [TITLE]
	"$X7UI" text --file "${1-}" --title "${2-}"
}

waitkey() {	# waitkey TEXT [KEY|any] [--ms N]: prints the button
	_x7x=${1-} _x7k=A; shift "$(_x7n 1 $#)"
	case ${1-} in
	--*) ;;
	*) if [ $# -gt 0 ]; then _x7k=$1; shift; fi ;;
	esac
	"$X7UI" wait --text "$_x7x" --key "$_x7k" "$@"
}

#!/bin/sh
# Hello: the five-minute X7 Game app
. /usr/share/x7game/x7ui.sh

# $HOME is this app's own folder on the card: what is written there stays
file="$HOME/name.txt"
name=$(cat "$file" 2>/dev/null)

if [ -z "$name" ]; then
	name=$(input "What is your name?") || exit 0
	[ -n "$name" ] || name="friend"
	printf '%s\n' "$name" > "$file"
fi

while :; do
	choice=$(menu "Hello, $name!" "Say hello" "Forget my name" "Quit") ||
		exit 0
	case $choice in
	0)
		msgbox "Hello" "Hello, $name! Have a nice day."
		;;
	1)
		if yesno "Forget" "Forget your name?" --default no; then
			rm -f "$file"
			toast "Forgotten"
			exit 0
		fi
		;;
	*)
		exit 0
		;;
	esac
done

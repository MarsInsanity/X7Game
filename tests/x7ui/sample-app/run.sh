#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# A sample X7 Game shell app: the x7ui.sh functions one after another, the
# way an app uses them. It says on stdout what each one gave, so the test
# can compare it with what the buttons it was driven by should give.
. "${X7UI_SH:-/usr/share/x7game/x7ui.sh}"

msgbox "Hello" "This is a sample app." && echo "msgbox ok"
if yesno "Continue?" "Go on with the demo?"; then echo "yes"; else echo "no"; fi
if yesno "Really?" "Default is no here." --default no; then echo "yes"; else echo "no"; fi
name=$(input "Your name" "Ann") && echo "name=$name"
name=$(input "Cancel me" --max 8) || echo "input cancelled $?"
sel=$(menu "Main" "Play" "Settings" "Quit") && echo "menu=$sel"
printf '%s\n' 10 '#Almost there' 70 100 | progress "Copying" --max 100 &&
	echo "progress done"
v=$(slider "Volume" 0 10 5) && echo "slider=$v"
v=$(slider "Step" 0 100 --step 10) && echo "slider=$v"
f=$(picker "A game" games --filter '*.smc') && echo "picked=$f"
picker "Saves" saves --save >/dev/null 2>&1 || echo "picker refused $?"
got=$(printf 'Beta\tsecond\nAlpha\tfirst\n' | list "Two" --cols 2 --select) &&
	printf 'list=%s\n' "$got" | tr '\n' ' ' && echo
toast "Saved" --ms 500 && echo "toast ok"
k=$(waitkey "Press START" START) && echo "key=$k"
pin=$(password "PIN") || echo "pin cancelled"
textview /no/such/file "Missing" || echo "textview $?"
echo "done"

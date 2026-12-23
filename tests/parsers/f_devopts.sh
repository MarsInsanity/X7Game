# f_devopts.sh - /boot/x7game/devopts: usb_shell, boot_console, usb_connect.
#
# Readers: devopts.c (the frontend), x7-devopts (the shell, the gadget, rcS,
# rcK and the reports ask it), x7-remoted's devopts_on() (usb_shell only),
# and S00x7boot's usb_shell_once, which reads the whole file byte for byte.
# Columns: eff (the USB shell is allowed, no per-cable marker), console,
# connect.

reason I-bound "x7-remoted counts a file at its 1 MiB bound or larger as off (its comment on devopts_on)"
reason F3 "devopts.c reads only the first 511 bytes (bootfile_read into buf[512]); the others read the whole file. Settings and the next rewrite of the file see another file than the USB shell does"
reason F4 "a line that is just 'usb_connect' (no =) fails closed in x7-devopts (k=line, v empty), and is skipped by devopts.c and x7-remoted"
reason F5 "devopts.c drops every blank and CR inside a key or value (squeeze()), the others only those round it: Settings reads a broken word as the word"
reason F6 "form feed and vertical tab are blanks to x7-devopts ([:space:]) and x7-remoted (ltrim/rtrim), not to devopts.c"
reason F7 "a NUL byte: devopts.c and x7-remoted stop reading the file there; the shell's read drops NULs and goes on"
reason F8 "a single '=' after the value: the shell's read with IFS='=' drops it (sh, dash, BusyBox), devopts.c and x7-remoted keep it, so the shell is allowed while Settings shows it off"

family "devopts" fe $(shell_readers devopts) remoted
# the columns x7-remoted does not answer are judged without it
DEV_ALL=("${READERS[@]}")
DEV_NOREM=()
for r in "${DEV_ALL[@]}"; do
	[ "$r" = remoted ] || DEV_NOREM+=("$r")
done

XDEV=$W/x7-devopts
cp "$OVL/usr/libexec/x7-devopts" "$XDEV"
DV=$W/dv	# the fake card
DF=$DV/boot/x7game/devopts
rewrite "$XDEV" "FILE=/boot/x7game/devopts" "FILE=$DF"
rewrite "$XDEV" "CHARGE=/run/x7-usb-charge" "CHARGE=$DV/run/x7-usb-charge"
rewrite "$XDEV" "AWAY=/run/x7-usb-charge.away" "AWAY=$DV/run/x7-usb-charge.away"

# S00x7boot's one-time step, verbatim, with its paths on the fake card
S00=$W/s00-once.sh
: >"$S00"
extract "$OVL/etc/init.d/S00x7boot" '^usb_shell_once\(\) \{' '^}$' "$S00"
rewrite "$S00" "/boot/x7game" "$DV/boot/x7game"
rewrite "$S00" "/dev/kmsg" "/dev/null"
echo 'usb_shell_once' >>"$S00"

dv_card() {
	rm -rf "$DV"
	mkdir -p "$DV/boot/x7game" "$DV/run"
}

dev_answers() {	# fills COL["<reader> <column>"]
	local s out

	COL=()
	out=$(X7FE_ROOT=$DV "$BIN/devopts" read 2>"$W/err")
	COL["fe eff"]=$(sed -n 's/^eff=\([^ ]*\).*/\1/p' <<<"$out")
	COL["fe console"]=$(sed -n 's/.* console=\([^ ]*\).*/\1/p' <<<"$out")
	COL["fe connect"]=${out##* connect=}
	for s in "${SHELLS[@]}"; do
		COL["devopts.$s eff"]=$(sh_run "$s" "$XDEV" usb_shell 2>"$W/err.$s")
		COL["devopts.$s console"]=$(sh_run "$s" "$XDEV" boot_console 2>"$W/err.$s")
		COL["devopts.$s connect"]=$(sh_run "$s" "$XDEV" usb_connect 2>"$W/err.$s")
	done
	out=$(X7R_CHARGE=$DV/run/x7-usb-charge X7R_CHARGE_AWAY=$DV/run/x7-usb-charge.away \
		"$BIN/remoted" --gate "$DF" "$DV/no-security" 2>"$W/err")
	case $out in
	"usb_shell=1 "*) COL["remoted eff"]=on ;;
	"usb_shell=0 "*) COL["remoted eff"]=off ;;
	esac
}

# S00x7boot's step on this file: does it take it for the one it wrote?
migrates() {
	local s=$1 before after

	rm -rf "$DV.m"
	cp -a "$DV" "$DV.m"
	: >"$DV/boot/x7game/usb-shell-default"
	touch -d @315532800 "$DV/boot/x7game/usb-shell-default"
	[ -f "$DF" ] && touch -d @315532800 "$DF"
	before=$(cksum "$DF" 2>/dev/null)
	sh_run "$s" "$S00" >"$W/s00.out" 2>&1
	after=$(cksum "$DF" 2>/dev/null)
	rm -rf "$DV"
	mv "$DV.m" "$DV"
	[ "$before" = "$after" ] && echo kept || echo off-again
}

# dev <case> <eff> <console> <connect> [<column>:<override>]...
# the card as it is set up
dev_judge() {
	local name=$1 eff=$2 con=$3 uc=$4 col want spec
	local -a over

	shift 4
	dev_answers
	for col in eff console connect; do
		over=()
		for spec in "$@"; do
			[ "${spec%%:*}" = "$col" ] && over+=("${spec#*:}")
		done
		case $col in
		eff) want=$eff; READERS=("${DEV_ALL[@]}") ;;
		console) want=$con; READERS=("${DEV_NOREM[@]}") ;;
		connect) want=$uc; READERS=("${DEV_NOREM[@]}") ;;
		esac
		take "$col"
		judge "$name [$col]" "$want" "${over[@]}"
	done
	READERS=("${DEV_ALL[@]}")
}

# dev <case> <file, printf %b> <eff> <console> <connect> [overrides]
dev() {
	local name=$1 text=$2

	shift 2
	dv_card
	printf '%b' "$text" >"$DF"
	dev_judge "$name" "$@"
}

dev "shell on" 'usb_shell=on\n' on off ask
dev "both on" 'usb_shell=on\nboot_console=on\n' on on ask
dev "both off" 'usb_shell=off\nboot_console=off\n' off off ask
dev "empty file" '' off off ask
dev "CRLF" 'usb_shell=on\r\nboot_console=on\r\nusb_connect=files\r\n' on on files
dev "blanks round key and value" ' usb_shell\t= on \t\n  boot_console = on\n usb_connect = debug \n' on on debug
dev "no final newline" 'boot_console=on\nusb_shell=on' on on ask
dev "duplicate: on then off" 'usb_shell=on\nusb_shell=off\n' off off ask
dev "duplicate: off then on" 'usb_shell=off\nusb_shell=on\n' on off ask
dev "a bad value leaves the one before" 'usb_shell=on\nusb_shell=maybe\nboot_console=on\nboot_console=\n' on on ask
dev "empty values" 'usb_shell=\nboot_console=\n' off off ask
dev "capitals" 'usb_shell=On\nUSB_SHELL=on\nboot_console=ON\n' off off ask
dev "charge closes the shell" 'usb_shell=on\nusb_connect=charge\n' off off charge
dev "unknown usb_connect fails closed" 'usb_shell=on\nusb_connect=banana\n' off off charge
dev "empty usb_connect fails closed" 'usb_shell=on\nusb_connect=\n' off off charge
dev "duplicate usb_connect: the last wins" 'usb_shell=on\nusb_connect=charge\nusb_connect=ask\n' on off ask
dev "comments" '# usb_shell=on\n;boot_console=on\n' off off ask
dev "a comment after the value" 'usb_shell=on # yes\n' off off ask
dev "two = signs" 'usb_shell==on\nboot_console=on=on\n' off off ask
dev "a byte order mark hides the first line" '\0357\0273\0277usb_shell=on\nboot_console=on\n' off on ask
dev "CR line ends only (old Mac)" 'usb_shell=on\rboot_console=on\r' off off ask
dev "a value too long to be one" "usb_shell=on$(head -c 100 /dev/zero | tr '\0' x)\nboot_console=on\n" off on ask
dev "a key too long to be one" "usb_shell$(head -c 100 /dev/zero | tr '\0' x)=on\nboot_console=on\n" off on ask
dev "a bare usb_connect line" 'usb_shell=on\nusb_connect\n' on off ask \
	eff:devopts@F4=off connect:devopts@F4=charge
dev "a bare usb_shell line" 'usb_shell\n' off off ask
dev "a blank inside the value" 'usb_shell=o n\nboot_console=o n\n' off off ask \
	eff:fe@F5=on console:fe@F5=on
dev "a blank inside the key" 'usb _shell=on\n' off off ask eff:fe@F5=on
dev "a CR inside the word" 'usb_shell=o\rn\n' off off ask eff:fe@F5=on
dev "a blank inside usb_connect's word" 'usb_shell=on\nusb_connect=as k\n' off off charge \
	eff:fe@F5=on connect:fe@F5=ask
dev "form feed after the value" 'usb_shell=on\f\n' on off ask eff:fe@F6=off
dev "vertical tab before the value" 'usb_shell=\von\n' on off ask eff:fe@F6=off
dev "a trailing = after the value" 'usb_shell=on=\n' off off ask eff:devopts@F8=on

# NUL bytes
dev "a NUL line, then off" 'usb_shell=on\n\0\nusb_shell=off\nboot_console=on\n' on off ask \
	eff:devopts@F7=off console:devopts@F7=on
dev "a NUL inside the value" 'usb_shell=o\0n\n' off off ask eff:devopts@F7=on

# length: devopts.c's 511 bytes
PAD=$(for _ in $(seq 1 12); do printf '# %.0s=' $(seq 1 24); printf '\\n'; done)
PAD=$(yes '# a note somebody added on a PC, one of many' | head -n 14)
dev "off after 511 bytes" "usb_shell=on\n$PAD\nusb_shell=off\n" off off ask eff:fe@F3=on
dev "on after 511 bytes" "usb_shell=off\n$PAD\nusb_shell=on\n" on off ask eff:fe@F3=off
dev "usb_connect=charge after 511 bytes" "usb_shell=on\n$PAD\nusb_connect=charge\n" off off charge \
	eff:fe@F3=on connect:fe@F3=ask
dev "boot_console after 511 bytes" "$PAD\nboot_console=on\n" off on ask console:fe@F3=off
# ... and what the frontend's own rewrite of such a file does: the line is gone
dv_card
printf '%b' "usb_shell=on\n$PAD\nusb_connect=charge\n" >"$DF"
X7FE_ROOT=$DV "$BIN/devopts" console >"$W/rewrite.out" 2>&1 ||
	fail "devopts_set on the long file failed"
dev_judge "after Settings changes the boot text on that file: charge is lost, the shell opens" on on ask

dv_card
{
	printf 'usb_shell=on\n#'
	head -c $((1048576 - 16)) /dev/zero | tr '\0' x
	printf '\n'
} >"$DF"
[ "$(wc -c <"$DF")" = 1048575 ] || fail "the file just under 1 MiB is $(wc -c <"$DF") bytes"
dev_judge "a file just under 1 MiB" on off ask
printf '\n' >>"$DF"
dev_judge "a file of 1 MiB" on off ask eff:remoted@I-bound=off

dv_card
dev_judge "no file at all" off off ask
dv_card
mkdir "$DF"
dev_judge "a folder in the file's place" off off ask
if [ "$(id -u)" != 0 ]; then
	dv_card
	printf 'usb_shell=on\nboot_console=on\n' >"$DF"
	chmod 000 "$DF"
	dev_judge "an unreadable file" off off ask
	chmod 644 "$DF"
fi
family_end

# S00x7boot's step takes exactly the one line it wrote itself: every other
# file is the owner's, whatever the readers above make of it
# shellcheck disable=SC2046
family "devopts/migration" $(shell_readers s00)
mig() {	# mig <case> <file, printf %b> <kept|off-again>
	local s

	dv_card
	printf '%b' "$2" >"$DF"
	for s in "${SHELLS[@]}"; do
		ANS[s00.$s]=$(migrates "$s")
	done
	judge "$1" "$3"
}
mig "the line the old step wrote" 'usb_shell=on\n' off-again
mig "the same, CRLF" 'usb_shell=on\r\n' kept
mig "the same, no newline" 'usb_shell=on' kept
mig "the same, a blank after" 'usb_shell=on \n' kept
mig "the same, then a NUL" 'usb_shell=on\n\0' kept
mig "two lines (the menu's)" 'usb_shell=on\nboot_console=off\n' kept
mig "off" 'usb_shell=off\n' kept
mig "empty" '' kept
family_end

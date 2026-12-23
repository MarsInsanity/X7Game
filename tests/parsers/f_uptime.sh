# f_uptime.sh - up_cs(): x7-usb-gadget, x7-devopts and x7-usb-transfer get it
# from x7-uptime.sh, and x7-remoted.c has uptime_cs().

reason I-kernel "an input /proc/uptime never gives: the kernel writes two numbers with two decimals each, no leading zero, and a newline"

# shellcheck disable=SC2046
family "uptime" $(shell_readers gadget devopts transfer) remoted

UP=$W/uptime
UPLIB=$W/uptime-lib.sh
cp "$OVL/usr/libexec/x7-uptime.sh" "$UPLIB"
rewrite "$UPLIB" "/proc/uptime" "$UP"
for p in gadget:usr/sbin/x7-usb-gadget devopts:usr/libexec/x7-devopts \
	transfer:usr/sbin/x7-usb-transfer; do
	f=$W/up-${p%%:*}.sh
	: >"$f"
	extract_fn "$OVL/${p#*:}" up_cs "$f"
	rewrite "$f" /usr/libexec/x7-uptime.sh "$UPLIB"
	cat >>"$f" <<'EOF'
if v=$(up_cs); then echo "$v"; else echo "fail${v:+ and printed $v}"; fi
EOF
done

up_answers() {
	local n s

	for s in "${SHELLS[@]}"; do
		for n in gadget devopts transfer; do
			# (an arithmetic error ends the shell: no line at all)
			ANS[$n.$s]=$(sh_run "$s" "$W/up-$n.sh" 2>"$W/err")
			[ -n "${ANS[$n.$s]}" ] || ANS[$n.$s]=fail
		done
	done
	ANS[remoted]=$("$BIN/uptime" "$UP" 2>"$W/err")
}

up() {	# up <case> <file, printf %b> <want> [overrides]
	local name=$1 text=$2

	shift 2
	rm -rf "$UP"
	printf '%b' "$text" >"$UP"
	up_answers
	judge "$name" "$@"
}

up "as the kernel writes it" '12345.67 8901.23\n' 1234567
up "zero" '0.00 0.00\n' 0
up "a fraction with a leading zero" '1.08 1.00\n' 108
up "fraction 09" '1.09 1.00\n' 109
up "fraction 00" '10.00 1.00\n' 1000
up "a month" '2592000.99 1.00\n' 259200099
up "one field" '7.25\n' 725
up "no dot" '7 1\n' 700
up "one decimal (read as hundredths by all)" '5.8 1\n' 508
up "three decimals (read as hundredths by all)" '12.345 1\n' 1545
up "blanks before" '  \t12.34 5.00\n' 1234
up "CR before the newline, two fields" '12.34 5.00\r\n' 1234
up "CR before the newline, one field" '12.34\r\n' fail
up "letters" 'abc def\n' fail
up "a negative number" '-5.00 1\n' fail
up "two dots" '1.2.3 1\n' fail
up "a leading dot" '.50 1\n' fail
up "empty file" '' fail
up "only a newline" '\n' fail
up "blanks only" '   \n' fail
up "no final newline" '12.34 5.00' fail remoted@I-kernel=1234
up "a leading zero in the seconds" '012.34 1\n' 1034 remoted@I-kernel=1234
up "a fraction that stays octal after one zero" '12.009 1\n' fail remoted@I-kernel=1209
rm -rf "$UP"
up_answers
judge "no file at all" fail
mkdir "$UP"
up_answers
judge "a folder in the file's place" fail
rm -rf "$UP"
if [ "$(id -u)" != 0 ]; then
	printf '12.34 5.00\n' >"$UP"
	chmod 000 "$UP"
	up_answers
	judge "an unreadable file" fail
	chmod 644 "$UP"
	rm -f "$UP"
fi
family_end

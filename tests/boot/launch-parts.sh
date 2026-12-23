# shellcheck shell=bash
# x7-launch's parts (/usr/libexec/x7-launch-*.sh) missing or cut short, as a
# damaged image leaves them: the kind of start that needs the part is refused
# (exit 3, the log names it) and starts nothing, and every other kind starts
# as before. A cut user-app part must never be a start with fewer checks.
#
# Sourced by run-tests.sh after launch-matrix.sh, whose fake console and
# stand-ins it uses. The cuts: after each function, in the middle of its last
# line, at regular steps, and in the last line itself. Every line of every
# part (a minute for each shell):
#
#   X7_LAUNCH_CUTS=all X7BOOT_ONLY=t_launchparts tests/boot/run-tests.sh

lp_run() {	# lp_run [NAME=VALUE...] -- <x7-launch arguments>: status in lrc
	local e=()
	while [ "$1" != -- ]; do
		e+=("$1")
		shift
	done
	shift
	rm -rf "$T/lm.rec"
	mkdir "$T/lm.rec"
	rm -f "$LP_LOG"
	env -i PATH="$T/stub:$T/real" HOME=/root "${e[@]}" timeout 30 \
		$SHC "$T/x7-launch" "$@" > "$T/out" 2>&1 < /dev/null
	lrc=$?
}

# what was started, with its arguments, on one line; nothing: "-"
lp_started() {
	if [ -e "$T/lm.rec/program" ]; then
		printf '%s ' "$(cat "$T/lm.rec/program")"
		tr '\0' ' ' < "$T/lm.rec/argv"
	else
		echo -
	fi
}

lp_whole() {	# every part as it is in the image, no trace of an earlier start
	rm -rf "${T:?}/run"/* "$T/share/system/retroarch"
	cp -a "$T/card/share/system/retroarch" "$T/share/system/"
	rm -rf "$T"/libexec/x7-launch-*.sh
	cp "$T"/card/libexec/x7-launch-*.sh "$T/libexec/"
}

# the last start was refused for this part: the status, one reason in the
# log and on stderr, nothing started, nothing left in /run
lp_refused() {	# lp_refused <part>
	[ "$lrc" = 3 ] && [ "$(lp_started)" = - ] &&
		[ "$(grep -c "not started: .*/x7-launch-$1\.sh is missing or damaged$" "$LP_LOG" 2>/dev/null)" = 1 ] &&
		grep -q "^X7 Game: .*/x7-launch-$1\.sh is missing or damaged$" "$T/out" &&
		[ -z "$(ls "$T/run")" ]
}

lp_offsets() {	# lp_offsets <file>: where to cut it, in bytes
	LC_ALL=C awk -v all="${X7_LAUNCH_CUTS:-}" '
		{
			n += length($0) + 1
			if (all == "all" || $0 == "}" || NR % 25 == 0)
				print n
			if ($0 == "}")
				print n - 1 "\n" n - 2
			last = length($0) + 1
		}
		# the last line: gone, half there, one letter short
		END { print 0 "\n" n - last "\n" n - 5 "\n" n - 2 }' "$1" | sort -nu
}

lp_cuts() {	# lp_cuts <part> <x7-launch arguments>: each cut is refused
	local part=$1 f n=0 wrong= at whole size
	shift
	lp_whole
	f=$T/libexec/x7-launch-$part.sh
	whole=$T/card/libexec/x7-launch-$part.sh
	size=$(wc -c < "$whole")
	for at in $(lp_offsets "$whole"); do
		# (the last two bytes: cut to a whole file but for its last newline)
		[ "$at" -lt $((size - 1)) ] || continue
		n=$((n + 1))
		head -c "$at" "$whole" > "$f"
		# (the marker already in the environment must not count)
		lp_run "x7_part=$part" "part=$part" -- "$@"
		lp_refused "$part" || wrong="$wrong $at:$lrc:$(lp_started | head -c 60)"
	done
	check "PARTS $part cut at $n places of its $size bytes: exit 3, nothing started${wrong:+ (wrong:$wrong)}" \
		[ -z "$wrong" -a "$n" -gt 10 ]
	# the length of the whole file, but only zeros after the cut
	head -c $((size / 2)) "$whole" > "$f"
	truncate -s "$size" "$f"
	lp_run -- "$@"
	check "PARTS $part with zeros in its second half" lp_refused "$part"
	rm -f "$f"
	lp_run -- "$@"
	check "PARTS $part missing" lp_refused "$part"
	mkdir "$f"
	lp_run -- "$@"
	check "PARTS $part a folder" lp_refused "$part"
	rmdir "$f"
	head -c $((size - 1)) "$whole" > "$f"
	lp_run -- "$@"
	check "PARTS $part without its last newline is whole: starts" [ "$(lp_started)" != - ]
	lp_whole
}

# this start needs these parts and no other: with only them it is the start
# it is with all of them
lp_needs() {	# lp_needs <what it is> "<parts>" <x7-launch arguments>
	local what=$1 needs=$2 want p
	shift 2
	lp_whole
	lp_run -- "$@"
	want="$lrc $(lp_started) $(cat "$LP_LOG" 2>/dev/null)"
	lp_whole
	rm -f "$T"/libexec/x7-launch-*.sh
	for p in $needs; do cp "$T/card/libexec/x7-launch-$p.sh" "$T/libexec/"; done
	lp_run -- "$@"
	check "PARTS $what: starts with ${needs:-no part} alone" \
		[ "$lrc $(lp_started) $(cat "$LP_LOG" 2>/dev/null)" = "$want" ]
	[ "$1" = --reset-config ] ||
		check "PARTS ...and it is a start" [ "$(lp_started)" != - ]
	lp_whole
}

t_launchparts() {
	local p f
	LM_NAME=
	lm_env
	LP_LOG=$T/share/system/logs/last-game.log
	printf '%s\n' "$T/boot" "$T/share" > "$T/mounted"
	# an app that asks for much and was granted little; two ports
	lm_ua Id=demo Name=Demo Entry=run.sh Root=ask 'Permissions=display,input,audio,storage.saves'
	lm_grants display=1 root=1
	lm_pt nat 0 result=ok name=P type=native binary=run argc=0
	lm_pt lr 0 result=ok name=P type=libretro binary=core.so argc=0

	for f in "$OVL"/usr/libexec/x7-launch-*.sh; do
		p=${f##*/x7-launch-}
		p=${p%.sh}
		check "PARTS $p: its last line is the one x7-launch looks for" \
			[ "$(tail -n 1 "$f")" = "x7_part=$p" -a "$(grep -c "^[^#]*x7_part=" "$f")" = 1 ]
		# nothing but functions, constants and that line at the top level
		check "PARTS $p: reading it runs nothing" [ -z "$(awk '
			infn { if ($0 == "}") infn = 0; next }
			/^[a-z_0-9]+\(\) \{/ { infn = 1; next }
			!/^($|#|[A-Z_]+=[\/a-z0-9._-]+$|x7_part=)/' "$f")" ]
	done

	lp_needs "a user app" userapp --userapp demo
	lp_needs "a port that is a program" port --port nat
	lp_needs "a port that is a core" "port retroarch" --port lr
	lp_needs "a RetroArch game" retroarch snes9x2005 /share/roms/snes/game.smc
	lp_needs "the RetroArch app" retroarch --app retroarch
	lp_needs "a PCSX4All game" "" pcsx4all /share/roms/psx/game.cue
	lp_needs "the PCSX4All app" "" --app pcsx4all
	lp_needs "the File Manager" "" --app files
	lp_needs "--reset-config" "" --reset-config retroarch

	lp_cuts userapp --userapp demo
	lp_cuts port --port nat
	lp_cuts retroarch snes9x2005 /share/roms/snes/game.smc
	rm -f "$T/libexec/x7-launch-retroarch.sh"
	lp_run -- --port lr
	check "PARTS a port that is a core, without the RetroArch part" lp_refused retroarch
	lp_run -- --app retroarch
	check "PARTS the RetroArch app without the RetroArch part" lp_refused retroarch
	lp_run -- snes9x2005 /share/roms/snes/
	check "PARTS a game path that ends in / without the RetroArch part" lp_refused retroarch
	lp_whole
	rm -f "$T/libexec/x7-launch-userapp.sh"
	: > "$T/mounted"
	LP_LOG=$T/tmp/x7-system/logs/last-game.log
	lp_run -- --userapp demo
	check "PARTS no data partition either: the reason is in /tmp's log" lp_refused userapp
}

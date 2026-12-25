#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# run-tests - a system's second emulators keep their saves in a folder of
# their own, and which emulators those are is written down twice: ra_second()
# in x7-launch-retroarch.sh and seconds[] in launch_emu.c. Here: both say the
# same, and with systems.txt no two emulators of a system share a folder.
# first.txt has the emulator that has saves/<system>/ since before there was a
# choice; it stays the one, also when systems.txt gets another default.
# folders.txt has the folder RetroArch puts each core's saves in, and the
# names in ra_srm_alike() must be those.
# "run-tests.sh" checks the repository, then itself on broken copies.
set -u
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
LC_ALL=C
export LC_ALL
O=$REPO/br2-external/board/r36sx/overlay/usr
SH=$O/libexec/x7-launch-retroarch.sh
SYS=$O/share/x7game/systems.txt
C=${X7_SRC:-$REPO/br2-external/package/x7-frontend/src}/launch_emu.c
FIRST=$HERE/first.txt
FOLDERS=$HERE/folders.txt
. "$REPO/tests/lib/common.sh"
x7_work_init
W=$X7TEST_WORK/seconds
rm -rf "$W"
mkdir -p "$W"
fail=0

# "<system> <emulator>", sorted
sh_list() {	# <the script> [the function]
	sed -n "/^${2:-ra_second}()/,/^}/p" "$1" | sed 's/#.*//' |
		grep -oE '[a-z0-9]+:[a-z0-9_]+' | tr ':' ' ' | sort
}
c_list() {
	sed -n '/seconds\[\] = {/,/^};/p' "$1" |
		grep -oE '\{ *"[a-z0-9]+", *"[a-z0-9_]+" *\}' |
		tr -d '{},"' | awk '{ print $1, $2 }' | sort
}

# check <the script> <launch_emu.c> <systems.txt> <first.txt>: a line for
# each problem
check() {
	sh_list "$1" >"$W/sh"
	c_list "$2" >"$W/c"
	[ -s "$W/sh" ] || echo "no list found in the script"
	[ -s "$W/c" ] || echo "no list found in launch_emu.c"
	uniq -d "$W/sh" | sed 's/^/twice in the script: /'
	uniq -d "$W/c" | sed 's/^/twice in launch_emu.c: /'
	comm -23 "$W/sh" "$W/c" | sed 's/^/only in the script: /'
	comm -13 "$W/sh" "$W/c" | sed 's/^/only in launch_emu.c: /'
	# who gets a copy of the first one's battery save has saves of its own
	sh_list "$1" ra_srm_alike >"$W/alike"
	[ -s "$W/alike" ] || echo "no ra_srm_alike list found in the script"
	comm -23 "$W/alike" "$W/sh" | sed 's/^/copied to, but not in the list: /'
	# ... out of the first one's folder, into its own
	sed -n '/^ra_srm_alike()/,/^}/p' "$1" >"$W/fn.sh"
	while read -r s e; do
		sh -c '. "$1"; ra_srm_alike "$2" "$3"; printf "%s\t%s\n" "$srm_from" "$srm_to"' \
			sh "$W/fn.sh" "$s" "$e" >"$W/got"
		awk -F '\t' -v s="$s" -v e="$e" -v first="$4" '
		BEGIN { while ((getline l < first) > 0) if (split(l, a, " ") == 2 && a[1] == s) o = a[2] }
		/^#/ { next }
		$1 == o { from = $2 }
		$1 == e { to = $2 }
		END { print from "\t" to }' "$FOLDERS" | cmp -s - "$W/got" ||
			echo "$s $e: the folders are not those of folders.txt: $(cat "$W/got")"
	done <"$W/alike"
	# every core of systems.txt has a line there
	awk -F '\t' -v folders="$FOLDERS" '
	BEGIN { while ((getline l < folders) > 0) { split(l, a, "\t"); has[a[1]] = 1 } }
	/^#/ { next }
	{ split($0, c, " "); n = split(c[2], e, ",")
	  for (i = 1; i <= n; i++) if (e[i] != "pcsx4all" && !(e[i] in has)) print c[1] ": no folder for " e[i] " in folders.txt" }' \
		"$3"
	# what the shell makes of the list: the function itself is asked
	sed -n '/^ra_second()/,/^}/p' "$1" >"$W/fn.sh"
	while read -r s e; do
		sh -c '. "$1"; ra_second "$2" "$3"' sh "$W/fn.sh" "$s" "$e" ||
			echo "the script's function does not know: $s $e"
	done <"$W/c"
	# pcsx4all is no RetroArch core and has its own files; the FB Alpha
	# 2012 cores count as one: no set runs in two of them
	awk -v second="$W/sh" -v first="$4" '
	BEGIN {
		while ((getline l < second) > 0)
			sec[l] = 1
		while ((getline l < first) > 0)
			if (l !~ /^#/ && split(l, a, " ") == 2)
				old[a[1]] = a[2]
	}
	/^#/ || NF < 3 { next }
	{
		n = split($2, e, ",")
		free = ""
		for (i = 1; i <= n; i++) {
			if (e[i] == "pcsx4all" || ($1 " " e[i]) in sec)
				continue
			f = e[i]
			sub(/^fbalpha2012_.*/, "fbalpha2012", f)
			if (free != "" && f != free)
				print $1 ": " free " and " f " share saves/" $1 "/"
			free = f
			if ($1 in old && f != old[$1])
				print $1 ": " f " would get the saves of " old[$1]
		}
	}
	END {
		for (l in sec) {
			split(l, a, " ")
			f = a[2]
			sub(/^fbalpha2012_.*/, "fbalpha2012", f)
			if (a[1] in old && f == old[a[1]])
				print a[1] ": " f " has its saves in saves/" a[1] "/ and must not be in the list"
		}
	}' "$3"
}

echo "== the second emulators =="
bad=$(check "$SH" "$C" "$SYS" "$FIRST")
if [ -z "$bad" ]; then
	echo "ok: $(wc -l <"$W/sh") second emulators, the same in both lists; no two emulators share a folder"
else
	echo "$bad" | sed 's/^/FAIL: /'
	echo "(the rule is at ra_second() in x7-launch-retroarch.sh)"
	fail=1
fi

# wrong <what it must say, or nothing> <which file> <sed script>
wrong() {
	local got
	cp "$SH" "$W/a.sh"; cp "$C" "$W/a.c"; cp "$SYS" "$W/a.txt"
	sed "$3" "$W/a.$2" >"$W/b"
	if cmp -s "$W/a.$2" "$W/b"; then
		echo "FAIL: self: nothing to break for \"$1\""; fail=1
		return
	fi
	mv "$W/b" "$W/a.$2"
	got=$(check "$W/a.sh" "$W/a.c" "$W/a.txt" "$FIRST")
	if [ -n "$1" ] && printf '%s\n' "$got" | grep -qF -- "$1" ||
	    [ -z "$1$got" ]; then
		echo "ok: self: ${1:-passes: $3}"
	else
		echo "FAIL: self: should say \"$1\", says \"$got\""; fail=1
	fi
}
wrong "only in the script: psx pcsx_rearmed" c '/"pcsx_rearmed"/d'
wrong "only in launch_emu.c: psx pcsx_rearmed" sh '/psx:pcsx_rearmed)/d'
wrong "the script's function does not know: psx pcsx_rearmed" sh \
	's/psx:pcsx_rearmed) return 0/psx:pcsx_rearmed) return 1/'
wrong "nes: fceumm and other share saves/nes/" txt \
	's/^nes  *fceumm[^ ]* /nes fceumm,other /'
wrong "nes: other would get the saves of fceumm" txt \
	's/^nes  *fceumm[^ ]* /nes other /'
wrong "nes: fceumm has its saves in saves/nes/" sh \
	's/nes:quicknes|/nes:fceumm|&/'
wrong "copied to, but not in the list: nes other" sh \
	'/^ra_srm_alike()/,/^}/s/nes:nestopia/nes:other/'
wrong "nes nestopia: the folders are not those of folders.txt" sh \
	's/srm_to=Nestopia/srm_to=nestopia/'
wrong "snes snes9x2010: the folders are not those of folders.txt" sh \
	"s/srm_from='Snes9x 2005'/srm_from='Snes9x'/"
wrong "nes: no folder for new_core in folders.txt" txt \
	's/^nes  *fceumm[^ ]* /nes fceumm,new_core /'
# what may come: second ones as the default, a fourth FB Alpha core
wrong "" txt 's/^nes  *fceumm[^ ]* /nes quicknes,fceumm /'
{ cat "$FOLDERS"; printf 'fbalpha2012_cps3\tFB Alpha 2012 CPS-3\n'; } >"$W/folders"
FOLDERS=$W/folders
wrong "" txt '/^mame /s/fbalpha2012_cps2/&,fbalpha2012_cps3/'

[ "$fail" = 0 ] && echo "seconds: all passed" || echo "seconds: FAILED"
exit "$fail"

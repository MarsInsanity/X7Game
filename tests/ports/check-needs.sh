#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# check-needs.sh TARGET [NEEDS] - does a built root file system (Buildroot's
# output/target) have what TreeFrogUI's ports need (port-needs.txt): every
# soname they are linked with, under that soname; every symbol version they
# ask of it; every unversioned symbol they take. Reads ELF headers only
# (readelf works on any architecture). Prints the installed size of the
# port libraries. Exit status 0 = all there.
set -u
T=$1
NEEDS=${2:-$(dirname "${BASH_SOURCE[0]}")/port-needs.txt}
fail=0
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

# the file a soname resolves to (lib, then usr/lib), symlinks followed
# inside the target
resolve() {
	local d f l n
	for d in lib usr/lib; do
		f=$T/$d/$1
		n=0
		while [ -L "$f" ] && [ $n -lt 8 ]; do
			l=$(readlink "$f")
			case $l in
			/*) f=$T$l ;;
			*) f=$(dirname "$f")/$l ;;
			esac
			n=$((n + 1))
		done
		[ -f "$f" ] && { echo "$f"; return 0; }
	done
	return 1
}

# every soname some port binary needs
awk '$1 == "bin" { for (i = 3; i <= NF; i++) print $i }' "$NEEDS" | sort -u >"$tmp/sonames"
: >"$tmp/files"
while read -r so; do
	f=$(resolve "$so") || {
		# a port that ships it in its own folder (libSDL_ttf-2.0.so.0) still
		# needs the system's copy: X7 Game puts its own first
		echo "FAIL: $so is not in $T"
		fail=1
		continue
	}
	got=$(readelf -d "$f" 2>/dev/null | sed -n 's/.*(SONAME).*\[\(.*\)\]/\1/p')
	if [ "$got" != "$so" ]; then
		echo "FAIL: $so: $f has the soname '${got}'"
		fail=1
	fi
	printf '%s %s\n' "$so" "$f" >>"$tmp/files"
done <"$tmp/sonames"
echo "ok: $(wc -l <"$tmp/files") of $(wc -l <"$tmp/sonames") sonames present"

# the versions each library defines
nver=0
while read -r _ so v; do
	f=$(awk -v s="$so" '$1 == s { print $2 }' "$tmp/files")
	[ -n "$f" ] || continue	# reported above
	if ! readelf -V -W "$f" | awk '/Version definition section/ { d = 1; next }
			/Version (needs|symbols) section/ { d = 0 }
			d && /Name:/ { for (i = 1; i <= NF; i++) if ($i == "Name:") print $(i + 1) }' |
	    grep -qxF "$v"; then
		echo "FAIL: $so does not define the version $v"
		fail=1
	fi
	nver=$((nver + 1))
done < <(grep '^ver ' "$NEEDS")
echo "ok: $nver symbol versions checked"

# every symbol the libraries export
awk '{ print $2 }' "$tmp/files" | sort -u | while read -r f; do
	readelf --dyn-syms -W "$f" | awk '$7 != "UND" && $8 != "" { sub(/@.*/, "", $8); print $8 }'
done | sort -u >"$tmp/defined"
grep '^sym ' "$NEEDS" | awk '{ print $2 }' | sort -u >"$tmp/wanted"
comm -23 "$tmp/wanted" "$tmp/defined" >"$tmp/missing"
if [ -s "$tmp/missing" ]; then
	echo "FAIL: $(wc -l <"$tmp/missing") symbols no library exports:"
	sed 's/^/  /' "$tmp/missing"
	fail=1
else
	echo "ok: all $(wc -l <"$tmp/wanted") unversioned symbols exported"
fi

# the installed size of what the ports bring
echo "== installed size (stripped, as on the console) =="
total=0
for so in libSDL-1.2.so.0 libSDL_image-1.2.so.0 libSDL_ttf-2.0.so.0 libSDL2-2.0.so.0 \
    libSDL2_image-2.0.so.0 libpng16.so.16 libz.so.1 libfreetype.so.6 x7-tfdriver.so; do
	f=$(resolve "$so") || { echo "  $so: missing"; continue; }
	s=$(stat -c %s "$f")
	total=$((total + s))
	printf '  %-24s %8d\n' "$so" "$s"
done
printf '  %-24s %8d (%d KiB)\n' total "$total" $((total / 1024))
exit $fail

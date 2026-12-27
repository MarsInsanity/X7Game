#!/bin/bash
# fork-src.sh <package> <what>: unpack the pinned source archive of a package
# whose site is a fork into a temporary folder and print its path (the caller
# removes it). The version comes from the package's .mk file, and the archive
# is looked for as in tests/osd/run-tests.sh: $X7_DL_DIR, $BR2_DL_DIR and
# ~/.buildroot-dl, in Buildroot's <dir>/<package>/<file> layout or flat.
# Without it, print one skip line naming <what> and exit 1; a damaged archive
# prints FAIL and exits 2.
set -u
PKG=${1:?usage: fork-src.sh <package> <what>}
WHAT=${2:?usage: fork-src.sh <package> <what>}
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
VAR=$(echo "$PKG" | tr 'a-z-' 'A-Z_')_VERSION
VER=$(sed -n "s/^$VAR[[:space:]]*=[[:space:]]*//p" \
	"$REPO/br2-external/package/$PKG/$PKG.mk" | head -n 1)
FILE=$PKG-$VER.tar.gz

skip() {
	echo "skip: $PKG's comparisons ($WHAT) are left out" \
		"(no source archive; run tests/osd/fetch-archives.sh DIR," \
		"then X7_DL_DIR=DIR)"
	exit 1
}

[ -n "$VER" ] || skip
for d in ${X7_DL_DIR:-} ${BR2_DL_DIR:-} "$HOME/.buildroot-dl"; do
	[ -n "$d" ] || continue
	for f in "$d/$PKG/$FILE" "$d/$FILE"; do
		[ -f "$f" ] || continue
		tmp=$(mktemp -d) || exit 1
		if ! tar xzf "$f" -C "$tmp" --strip-components=1; then
			rm -rf "$tmp"
			echo "FAIL: could not unpack $f"
			exit 2
		fi
		echo "$tmp"
		exit 0
	done
done
skip

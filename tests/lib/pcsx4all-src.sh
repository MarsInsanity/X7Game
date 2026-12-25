#!/bin/bash
# pcsx4all-src.sh: unpack the pinned PCSX4All fork's source archive into a
# temporary folder and print its path (the caller removes it). The version
# comes from pcsx4all.mk, and the archive is looked for as in
# tests/osd/run-tests.sh: $X7_DL_DIR, $BR2_DL_DIR and ~/.buildroot-dl, in
# Buildroot's <dir>/<package>/<file> layout or flat. Without it, print one
# skip line and exit 1.
set -u
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
VER=$(sed -n 's/^PCSX4ALL_VERSION[[:space:]]*=[[:space:]]*//p' \
	"$REPO/br2-external/package/pcsx4all/pcsx4all.mk" | head -n 1)
FILE=pcsx4all-$VER.tar.gz

skip() {
	echo "skip: PCSX4All's source archive is missing (the check-constants," \
		"check-paths and bios data_check checks are left out; run" \
		"tests/osd/fetch-archives.sh DIR, then X7_DL_DIR=DIR)"
	exit 1
}

[ -n "$VER" ] || skip
for d in ${X7_DL_DIR:-} ${BR2_DL_DIR:-} "$HOME/.buildroot-dl"; do
	[ -n "$d" ] || continue
	for f in "$d/pcsx4all/$FILE" "$d/$FILE"; do
		[ -f "$f" ] || continue
		tmp=$(mktemp -d) || exit 1
		if ! tar xzf "$f" -C "$tmp" --strip-components=1; then
			rm -rf "$tmp"
			echo "FAIL: could not unpack $f"
			exit 1
		fi
		echo "$tmp"
		exit 0
	done
done
skip

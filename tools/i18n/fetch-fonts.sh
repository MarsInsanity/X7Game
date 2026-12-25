#!/bin/bash
# fetch-fonts.sh <dir>: the pinned fonts of tools/i18n/fonts.txt into <dir>,
# each checked against its sha256. A file already there with the right hash
# is not fetched again (CI caches the directory). Exit 1 on any download or
# hash failure.
set -u
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
DIR=${1:?usage: fetch-fonts.sh <dir>}
mkdir -p "$DIR"
rc=0
while read -r name want url; do
	case $name in '' | '#'*) continue ;; esac
	f=$DIR/$name
	if [ -f "$f" ] && [ "$(sha256sum < "$f" | cut -d' ' -f1)" = "$want" ]; then
		echo "cached: $name"
		continue
	fi
	rm -f "$f.part"
	# (a busy server, a 503: up to four minutes of patience, as a failed
	# download ends a whole release run)
	if ! curl -sSfL --retry 8 --retry-connrefused -o "$f.part" "$url"; then
		echo "FAIL: could not download $url"
		rm -f "$f.part"
		rc=1
		continue
	fi
	got=$(sha256sum < "$f.part" | cut -d' ' -f1)
	if [ "$got" != "$want" ]; then
		echo "FAIL: $name: sha256 $got, expected $want"
		rm -f "$f.part"
		rc=1
		continue
	fi
	mv -f "$f.part" "$f"
	echo "fetched: $name"
done < "$HERE/fonts.txt"
exit $rc

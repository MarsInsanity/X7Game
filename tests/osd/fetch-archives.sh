#!/bin/bash
# fetch-archives.sh <dir>: put the source archives the osd suite needs into
# <dir>/<package>/<file> (Buildroot's download layout), the versions and
# sites read from the packages' .mk files, and check each against the
# package's .hash file, or tests/osd/archives.sha256 when the package has
# none. An archive already there with the right hash is not fetched again
# (CI caches the directory). Exit 1 on any download or hash failure.
set -u
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
PKG=$REPO/br2-external/package
DL=${1:?usage: fetch-archives.sh <dir>}

mkvar() {	# mkvar <file.mk> <VARIABLE>
	sed -n "s/^$2[[:space:]]*=[[:space:]]*//p" "$1" | head -n 1
}

# $(call github,<owner>,<repo>,$(VERSION)) -> "<owner>/<repo>"
gh_repo() {	# gh_repo <file.mk> <SITE variable>
	mkvar "$1" "$2" | sed -n 's/^\$(call github,\([^,]*\),\([^,]*\),.*/\1\/\2/p'
}

# the expected sha256: the package's .hash file first, else ours
want_hash() {	# want_hash <package> <file>
	local f

	for f in "$PKG/$1/$1.hash" "$HERE/archives.sha256"; do
		[ -f "$f" ] || continue
		awk -v n="$2" '$1 == "sha256" && $3 == n { print $2; exit }' "$f" |
			grep . && return 0
	done
	return 1
}

rc=0
fetch() {	# fetch <package> <file> <url>
	local dir=$DL/$1 want got

	want=$(want_hash "$1" "$2") || {
		echo "FAIL: no sha256 for $2 (add it to tests/osd/archives.sha256)"
		rc=1
		return
	}
	mkdir -p "$dir"
	if [ -f "$dir/$2" ] && [ "$(sha256sum < "$dir/$2" | cut -d' ' -f1)" = "$want" ]; then
		echo "cached: $2"
		return
	fi
	rm -f "$dir/$2.part"
	# (a busy server, a 503: up to four minutes of patience, as a failed
	# download ends a whole release run)
	if ! curl -sSfL --retry 8 --retry-connrefused -o "$dir/$2.part" "$3"; then
		echo "FAIL: could not download $3"
		rm -f "$dir/$2.part"
		rc=1
		return
	fi
	got=$(sha256sum < "$dir/$2.part" | cut -d' ' -f1)
	if [ "$got" != "$want" ]; then
		echo "FAIL: $2: sha256 $got, expected $want"
		rm -f "$dir/$2.part"
		rc=1
		return
	fi
	mv -f "$dir/$2.part" "$dir/$2"
	echo "fetched: $2"
}

RA_MK=$PKG/retroarch/retroarch.mk
PC_MK=$PKG/pcsx4all/pcsx4all.mk
UA_MK=$PKG/libretro-uae/libretro-uae.mk
CA_MK=$PKG/libretro-castaway/libretro-castaway.mk
RA_VER=$(mkvar "$RA_MK" RETROARCH_VERSION)
PC_VER=$(mkvar "$PC_MK" PCSX4ALL_VERSION)
UA_VER=$(mkvar "$UA_MK" LIBRETRO_UAE_VERSION)
CA_VER=$(mkvar "$CA_MK" LIBRETRO_CASTAWAY_VERSION)
RA_GH=$(gh_repo "$RA_MK" RETROARCH_SITE)
PC_GH=$(gh_repo "$PC_MK" PCSX4ALL_SITE)
UA_GH=$(gh_repo "$UA_MK" LIBRETRO_UAE_SITE)
CA_GH=$(gh_repo "$CA_MK" LIBRETRO_CASTAWAY_SITE)
if [ -z "$RA_VER" ] || [ -z "$PC_VER" ] || [ -z "$UA_VER" ] ||
   [ -z "$CA_VER" ] || [ -z "$RA_GH" ] || [ -z "$PC_GH" ] ||
   [ -z "$UA_GH" ] || [ -z "$CA_GH" ]; then
	echo "FAIL: could not read the versions and sites from the .mk files"
	exit 1
fi

# Buildroot's github helper: <site>/archive/<version>/<package>-<version>.tar.gz
fetch retroarch "retroarch-$RA_VER.tar.gz" \
	"https://github.com/$RA_GH/archive/$RA_VER/retroarch-$RA_VER.tar.gz"
fetch pcsx4all "pcsx4all-$PC_VER.tar.gz" \
	"https://github.com/$PC_GH/archive/$PC_VER/pcsx4all-$PC_VER.tar.gz"
fetch libretro-uae "libretro-uae-$UA_VER.tar.gz" \
	"https://github.com/$UA_GH/archive/$UA_VER/libretro-uae-$UA_VER.tar.gz"
fetch libretro-castaway "libretro-castaway-$CA_VER.tar.gz" \
	"https://github.com/$CA_GH/archive/$CA_VER"\
"/libretro-castaway-$CA_VER.tar.gz"
exit $rc

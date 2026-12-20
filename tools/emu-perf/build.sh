#!/bin/bash
# Cross-build the X7 PCSX4ALL fork for the R36SX inside WSL.
#
# Copies the checkout (uncommitted edits included, .git and build output
# left out) to a native Linux folder (much faster than a Windows drive under
# WSL), and builds it with the X7 Buildroot toolchain, the same way
# br2-external/package/pcsx4all/pcsx4all.mk does (Makefile.r36sx, -O3).
#
#   BR_OUT=... SRC=... bash tools/emu-perf/build.sh [clean] [OPT=...] [make args]
#
# BR_OUT: an X7 Game Buildroot output folder (for its toolchain); SRC: a
# PCSX4ALL checkout (X7-Game/PCSX4ALL branch x7 with X7's patches applied)
#
# The binary ends up in $DST/pcsx4all and is copied to $X7PCSX_OUT (default:
# out/ next to this script), and kept in $X7PCSX_OUT/builds/<hash>/.
set -euo pipefail

HERE=$(cd "$(dirname "$0")" && pwd)
SRC=${SRC:?set SRC to a PCSX4ALL checkout}
DST=${DST:-$HOME/x7pcsx4all-build}
BR_OUT=${BR_OUT:?set BR_OUT to the output folder of an X7 Game Buildroot build}
CROSS=$BR_OUT/host/bin/mipsel-buildroot-linux-gnu-
OPT=${OPT:--O3}

if [ "${1:-}" = clean ]; then
	shift
	rm -rf "$DST"
fi

mkdir -p "$DST"
rsync -a --delete --exclude=.git --exclude=/obj --exclude=/pcsx4all \
	"$SRC"/ "$DST"/

# Makefile.r36sx has no header dependencies: a header newer than the last
# binary rebuilds everything
if [ -e "$DST/pcsx4all" ] && [ -n "$(find "$DST/src" -name '*.h' -newer "$DST/pcsx4all" -print -quit)" ]; then
	echo "headers changed: full rebuild"
	rm -rf "$DST/obj"
fi

export PATH=$BR_OUT/host/bin:$PATH
make -C "$DST" -f Makefile.r36sx -j"$(nproc)" \
	CC="${CROSS}gcc" CXX="${CROSS}g++" OPT="$OPT" "$@"

O=${X7PCSX_OUT:-$HERE/out}
mkdir -p "$O"
cp "$DST/pcsx4all" "$O/pcsx4all"
"${CROSS}strip" -o "$O/pcsx4all.stripped" "$DST/pcsx4all"
"${CROSS}nm" -n -S --defined-only "$DST/pcsx4all" > "$O/pcsx4all.nm"
# every build kept by the hash of what runs on the console, with its symbols
H=$(sha256sum "$O/pcsx4all.stripped" | cut -c1-8)
mkdir -p "$O/builds/$H"
cp "$O/pcsx4all" "$O/pcsx4all.stripped" "$O/pcsx4all.nm" "$O/builds/$H/"
ls -l "$O/pcsx4all.stripped"
echo "BUILD $H"

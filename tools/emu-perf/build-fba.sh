#!/bin/bash
# Cross-build the FB Alpha 2012 Neo Geo libretro core for the R36SX inside WSL,
# the way X7 Game's package (libretro-fbalpha2012-neogeo.mk) builds it:
# platform=unix with the Buildroot toolchain, X7_LIBRETRO_CC/CXX_FLAGS plus
# the package's -fsigned-char -fno-strict-aliasing (-Wno-narrowing for C++).
#
#   BR_OUT=... SRC=... LIBRETRO_INC=... bash tools/emu-perf/build-fba.sh [clean] [make args]
#
# SRC: an fbalpha2012_neogeo checkout (X7-Game/fbalpha2012_neogeo branch x7)
#
# The core and the libretro bench runner are put in $X7PCSX_OUT/builds/fba-<first 8
# hex of the core's sha256>/ the way x7pcsx.py wants a libretro build
# (pcsx4all.stripped = runner, core.so, core.nm, libc.nm); the last line
# printed is "BUILD fba-<hash>".
set -euo pipefail

HERE=$(cd "$(dirname "$0")" && pwd)
SRC=${SRC:?set SRC to an fbalpha2012_neogeo checkout}
DST=${DST:-$HOME/x7fba-build}
BR_OUT=${BR_OUT:?set BR_OUT to the output folder of an X7 Game Buildroot build}
CROSS=$BR_OUT/host/bin/mipsel-buildroot-linux-gnu-

if [ "${1:-}" = clean ]; then
	shift
	rm -rf "$DST"
fi

mkdir -p "$DST"
rsync -a --exclude=.git --exclude='*.o' --exclude='*.so' "$SRC"/ "$DST"/

CCF="-mtune=74kf2_1 -fcommon -Wno-error=implicit-function-declaration \
-Wno-error=incompatible-pointer-types -Wno-error=int-conversion \
-Wno-error=implicit-int -Wno-error=return-mismatch \
-fsigned-char -fno-strict-aliasing"
CXF="-mtune=74kf2_1 -fsigned-char -fno-strict-aliasing -Wno-narrowing"
VER=$(git -C "$SRC" rev-parse --short=7 HEAD 2>/dev/null || echo x7)

export PATH=$BR_OUT/host/bin:$PATH
make -C "$DST" -f makefile.libretro -j"$(nproc)" platform=unix \
	CC="${CROSS}gcc $CCF" CXX="${CROSS}g++ $CXF" \
	AR="${CROSS}ar" STRIP="${CROSS}strip" GIT_VERSION="\" $VER\"" "$@" >"$DST/build.log" 2>&1 ||
	{ grep -E "error|Error" "$DST/build.log" | head -20; exit 1; }

SO=$DST/fbalpha2012_neogeo_libretro.so
H=fba-$(sha256sum "$SO" | cut -c1-8)
D=${X7PCSX_OUT:-$HERE/out}/builds/$H
mkdir -p "$D" "$HOME/x7lr"
${CROSS}gcc -O2 -Wall -Wextra -Wno-unused-parameter \
	-I"${LIBRETRO_INC:?set LIBRETRO_INC to a libretro-common include folder, e.g. PCSX-ReMIPSed/deps/libretro-common/include}" \
	-o "$HOME/x7lr/x7lr-fba" "$HERE/lrbench/x7lr.c" -ldl -lrt
${CROSS}strip -o "$D/pcsx4all.stripped" "$HOME/x7lr/x7lr-fba"
${CROSS}strip -o "$D/core.so" "$SO"
cp "$SO" "$D/core.unstripped.so"
${CROSS}nm -S -n -C "$SO" > "$D/core.nm"
${CROSS}nm -S -n -D --defined-only "$BR_OUT/host/mipsel-buildroot-linux-gnu/sysroot/lib/libc.so.6" |
	sed 's/@.*//' > "$D/libc.nm"
echo "BUILD $H"

#!/bin/bash
# Put the libretro bench runner and a core built by build-rearmed.sh into
# $X7PCSX_OUT/builds/lr-<first 8 hex of the core's sha256>/ the way x7pcsx.py wants a
# build: pcsx4all.stripped = the runner, core.so = the stripped core,
# core.nm = the core's symbols (addresses relative to its load base).
#   BR_OUT=... LIBRETRO_INC=... bash tools/emu-perf/mk-lr-build.sh [CORE.so]
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
BR_OUT=${BR_OUT:?set BR_OUT to the output folder of an X7 Game Buildroot build}
CROSS=$BR_OUT/host/bin/mipsel-buildroot-linux-gnu-
CORE=${1:-$HOME/x7rearmed-build/pcsx_rearmed_libretro.so}
RUNNER=$HOME/x7lr/x7lr
${CROSS}gcc -O2 -Wall -Wextra -Wno-unused-parameter \
	-I"${LIBRETRO_INC:?set LIBRETRO_INC to a libretro-common include folder, e.g. PCSX-ReMIPSed/deps/libretro-common/include}" \
	-o "$RUNNER" "$HERE/lrbench/x7lr.c" -ldl -lrt
H=lr-$(sha256sum "$CORE" | cut -c1-8)
D=${X7PCSX_OUT:-$HERE/out}/builds/$H
mkdir -p "$D"
${CROSS}strip -o "$D/pcsx4all.stripped" "$RUNNER"
${CROSS}strip -o "$D/core.so" "$CORE"
[ "$CORE" -ef "$D/core.unstripped.so" ] || cp "$CORE" "$D/core.unstripped.so"
${CROSS}nm -S -n "$CORE" > "$D/core.nm"
# libc's exported symbols (it is stripped), for profiles: libc_base= in them
${CROSS}nm -S -n -D --defined-only "$BR_OUT/host/mipsel-buildroot-linux-gnu/sysroot/lib/libc.so.6" |
	sed 's/@.*//' > "$D/libc.nm"
echo "BUILD $H"

#!/bin/bash
# Cross-build the PCSX-ReARMed libretro core for the R36SX inside WSL.
#
# Same idea as build.sh: copy the checkout to a native Linux folder and
# build there with the X7 Buildroot toolchain, with the flags X7's
# X7_LIBRETRO_MAKE uses for every libretro core (br2-external/external.mk).
# gpu_unai (BUILTIN_GPU=unai); the dynarec comes from DYNAREC= (default
# lightrec, the only one upstream has for MIPS).
#
#   BR_OUT=... SRC=... bash tools/emu-perf/build-rearmed.sh [clean] [make args]
#
# SRC: a PCSX-ReARMed or PCSX-ReMIPSed checkout. For ReMIPSed as X7 builds it:
# DYNAREC=mipsrec GPU_UNAI_MIPS74K=1 CD_READAHEAD_DEFAULT=0
#
# The core ends up in $DST/pcsx_rearmed_libretro.so (pcsx_remipsed_libretro.so
# with DYNAREC=mipsrec); the last line printed is
# "BUILD <first 8 hex of its sha256>".
set -euo pipefail

HERE=$(cd "$(dirname "$0")" && pwd)
SRC=${SRC:?set SRC to a PCSX-ReARMed or PCSX-ReMIPSed checkout}
DST=${DST:-$HOME/x7rearmed-build}
BR_OUT=${BR_OUT:?set BR_OUT to the output folder of an X7 Game Buildroot build}
CROSS=$BR_OUT/host/bin/mipsel-buildroot-linux-gnu-

if [ "${1:-}" = clean ]; then
	shift
	rm -rf "$DST"
fi

mkdir -p "$DST"
rsync -a --delete --exclude=.git --exclude=/obj --exclude='*.so' \
	"$SRC"/ "$DST"/

CCF="-mtune=74kf2_1 -fcommon -Wno-error=implicit-function-declaration \
-Wno-error=incompatible-pointer-types -Wno-error=int-conversion \
-Wno-error=implicit-int -Wno-error=return-mismatch"

export PATH=$BR_OUT/host/bin:$PATH
make -C "$DST" -f Makefile.libretro -j"$(nproc)" platform=unix ARCH=mips \
	BUILTIN_GPU=unai \
	CC="${CROSS}gcc $CCF" CXX="${CROSS}g++ -mtune=74kf2_1" \
	AR="${CROSS}ar" STRIP="${CROSS}strip" "$@"

# pcsx_remipsed_libretro.so when DYNAREC=mipsrec
SO=$(ls -t "$DST"/pcsx_*_libretro.so | head -1)
echo "BUILT $(basename "$SO")"
echo "BUILD $(sha256sum "$SO" | cut -c1-8)"

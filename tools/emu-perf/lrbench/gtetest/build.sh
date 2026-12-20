#!/bin/bash
# Build gtetest: libpcsxcore/gte.c as built for X7 (MIPS, with the
# multiply-accumulate fast path) against the same file without the fast path.
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
R=${REARMED_SRC:?set REARMED_SRC to a PCSX-ReMIPSed checkout}
B=${BR_OUT:?set BR_OUT to the output folder of an X7 Game Buildroot build}/host/bin/mipsel-buildroot-linux-gnu-
O=${OUT:-$HOME/x7gtetest}
GTEFLAGS=${GTEFLAGS:-}
mkdir -p "$O"
F="-O2 -mtune=74kf2_1 -I$R/include -I$R/libpcsxcore -ffunction-sections -fno-pic -mno-abicalls $GTEFLAGS"
${B}gcc $F -c "$R/libpcsxcore/gte.c" -o "$O/new.o"
${B}gcc $F -DGTE_NO_DOT3_FASTPATH -c "$R/libpcsxcore/gte.c" -o "$O/ref.o"
${B}gcc $F -c "$R/libpcsxcore/gte_divider.c" -o "$O/div.o"
${B}objcopy --keep-global-symbol=gteDispatch "$O/new.o" "$O/new1.o"
${B}objcopy --redefine-sym gteDispatch=ref_gteDispatch "$O/ref.o" "$O/ref0.o"
${B}objcopy --keep-global-symbol=ref_gteDispatch "$O/ref0.o" "$O/ref1.o"
${B}gcc -O2 -fno-pic -mno-abicalls -static -o "$O/gtetest" "$HERE/gtetest.c" "$O/new1.o" "$O/ref1.o" "$O/div.o"
echo "built $O/gtetest"

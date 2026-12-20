#!/bin/bash
# Build cspacetest: frontend/cspace.c as built for X7 (MIPS versions, with
# PREF 30 replaced by a scribble over the line, so a line claimed but not
# fully written shows up under qemu), against ReARMed's generic version.
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
R=${REARMED_SRC:?set REARMED_SRC to a PCSX-ReMIPSed checkout}
B=${BR_OUT:?set BR_OUT to the output folder of an X7 Game Buildroot build}/host/bin/mipsel-buildroot-linux-gnu-
O=${OUT:-$HOME/x7cspacetest}
mkdir -p "$O"
F="-O2 -mtune=74kf2_1 -I$R/include -I$R/frontend -ffunction-sections"
${B}gcc $F -DCSPACE_MIPS_PREPARE_FOR_STORE \
	'-DCSPACE_PFS(d_)=memset((void *)((uintptr_t)(d_) & ~(uintptr_t)31), 0xa5, 32)' -c "$R/frontend/cspace.c" -o "$O/new.o"
${B}gcc $F -U__mips__ -c "$R/frontend/cspace.c" -o "$O/ref.o"
FN="bgr555_to_rgb565 bgr555_to_rgb565_512_to_320"
keep() { local a=(); for f in $FN; do a+=(--keep-global-symbol=$1$f); done; ${B}objcopy "${a[@]}" "$2" "$3"; }
ren() { local a=(); for f in $FN; do a+=(--redefine-sym $f=ref_$f); done; ${B}objcopy "${a[@]}" "$1" "$2"; }
keep "" "$O/new.o" "$O/new1.o"
ren "$O/ref.o" "$O/ref0.o"
keep ref_ "$O/ref0.o" "$O/ref1.o"
${B}gcc -O2 -o "$O/cspacetest" "$HERE/cspacetest.c" "$O/new1.o" "$O/ref1.o"
echo "built $O/cspacetest"
# the same with the real PREF 30, for timing on the console
${B}gcc $F -DCSPACE_MIPS_PREPARE_FOR_STORE -c "$R/frontend/cspace.c" -o "$O/newpf.o"
keep "" "$O/newpf.o" "$O/newpf1.o"
${B}gcc -O2 -o "$O/cspacebench" "$HERE/cspacebench.c" "$O/newpf1.o" "$O/ref1.o" -lrt
echo "built $O/cspacebench"

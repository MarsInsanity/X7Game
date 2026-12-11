#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# run-tests - what TreeFrogUI's native ports run on (docs/PORTS-PLAN.md,
# "SDL for ports"):
#
#  1. x7-tfdriver.so, the test build (-DX7TF_TEST), driven by tftest the
#     way the ports drive it: a 640x960x2 file for the framebuffer (2x,
#     1:1, letterbox, pillarbox, page flips, refusals), a file for the
#     sound, a FIFO for the pad's event device (every button into
#     TreeFrogUI's joy_key bits, FN/volume/power kept out, a stale segment
#     taken over, the segment removed at unload). ASan, strict.
#  2. MIPS (mipsel-linux-gnu-gcc): the console's x7-tfdriver.so and tftest
#     --device build with zero warnings; the library exports exactly the
#     driver interface; its sonames.
#  3. With X7_BR_OUT (a Buildroot output directory the firmware was built
#     in): output/target has every soname, symbol version and symbol the
#     ports (port-needs.txt, from their ELF headers) need, and the size.
set -u
HT=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
REPO=$(cd "$HT/../.." && pwd)
SRC=$REPO/br2-external/package/x7-ports/src
. "$REPO/tests/lib/common.sh"
x7_work_init
W=$X7TEST_WORK/ports
rm -rf "$W"
mkdir -p "$W/input"
fail=0
STRICT="-Wall -Wextra -Wmissing-prototypes -Wmissing-declarations -Wshadow \
-Wstrict-prototypes -Wformat=2 -Werror"
API="video_drivers_init video_driver_deinit video_driver_disp_frame \
sound_driver_init sound_driver_playframe sound_driver_deinit"

echo "== x7-tfdriver.so on a fake framebuffer, sound file and event device =="
if gcc -std=gnu11 -O1 -g -fsanitize=address,undefined -fPIC -shared \
    -fvisibility=hidden -DX7TF_TEST $STRICT -o "$W/x7-tfdriver-test.so" \
    "$SRC/x7-tfdriver.c" -lpthread -ldl 2>"$W/build.log" &&
    gcc -std=gnu11 -O1 -g -fsanitize=address,undefined $STRICT \
    -o "$W/tftest" "$HT/tftest.c" -ldl -lm 2>>"$W/build.log"; then
	echo "ok: the test builds (ASan, strict, zero warnings)"
	truncate -s $((640 * 960 * 2)) "$W/fb"
	mkfifo "$W/input/event0"
	# a key of its own: ftok() of a file only this run has
	if X7TF_FB=$W/fb X7TF_INPUT=$W/input X7TF_JOYKEY=$W/joy_key \
	    X7TF_PCM=$W/pcm ASAN_OPTIONS=detect_leaks=0 \
	    timeout 60 "$W/tftest" --host "$W/x7-tfdriver-test.so" >"$W/run.log" 2>&1; then
		cat "$W/run.log"
	else
		cat "$W/run.log"
		echo "FAIL: tftest --host"
		fail=1
	fi
else
	echo "FAIL: the test build"
	cat "$W/build.log"
	fail=1
fi

echo "== the console's build (MIPS) =="
if have_mips; then
	# the package's Makefile, built in the work directory (nothing left
	# in the source tree)
	cp "$SRC/Makefile" "$SRC/x7-tfdriver.c" "$W/"
	if make -s -C "$W" CC=mipsel-linux-gnu-gcc \
	    CFLAGS="-march=mips32r2 -O2 -Werror $STRICT" >"$W/mips.log" 2>&1 &&
	    mipsel-linux-gnu-gcc -march=mips32r2 -O2 -std=gnu11 $STRICT \
	    -o "$W/tftest.mips" "$HT/tftest.c" -ldl -lm >>"$W/mips.log" 2>&1; then
		echo "ok: x7-tfdriver.so and tftest --device for MIPS, zero warnings"
		exports=$(readelf --dyn-syms -W "$W/x7-tfdriver.so" |
			awk '$7 != "UND" && $5 == "GLOBAL" && $4 == "FUNC" { print $8 }' |
			sort | tr '\n' ' ')
		want=$(printf '%s\n' $API | sort | tr '\n' ' ')
		if [ "$exports" = "$want" ]; then
			echo "ok: it exports exactly the driver interface"
		else
			echo "FAIL: it exports: $exports"
			echo "      want:       $want"
			fail=1
		fi
		soname=$(readelf -d "$W/x7-tfdriver.so" | sed -n 's/.*(SONAME).*\[\(.*\)\]/\1/p')
		needed=$(readelf -d "$W/x7-tfdriver.so" | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p' | tr '\n' ' ')
		echo "   soname $soname; needs: $needed"
		case " $needed " in
		*libasound*) echo "FAIL: linked with libasound (it must load it when sound starts)"; fail=1 ;;
		esac
	else
		echo "FAIL: the MIPS build"
		cat "$W/mips.log"
		fail=1
	fi
else
	x7_skip "x7-tfdriver.so for MIPS - no mipsel-linux-gnu-gcc"
fi

echo "== the ports' libraries in a built root file system =="
if [ -n "${X7_BR_OUT:-}" ] && [ -d "$X7_BR_OUT/target" ]; then
	bash "$HT/check-needs.sh" "$X7_BR_OUT/target" "$HT/port-needs.txt" || fail=1
else
	x7_skip "the ports' sonames and symbol versions - no Buildroot output (set X7_BR_OUT to one the firmware was built in)"
fi

echo
[ $fail = 0 ] && echo "ALL PORTS TESTS PASSED" || echo "SOME PORTS TESTS FAILED"
exit $fail

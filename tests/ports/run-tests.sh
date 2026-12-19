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
#  2. cubevol (the button daemon the launcher scripts run under), the test
#     build, driven by tftest --cubevol: the 64-byte segment (a dead small
#     one made again, a dead big one taken over), the buttons for readers
#     attaching with size 4 and 8, FN/volume/power kept out, SIGTERM and
#     SIGINT, one server at a time, "cubevol -- PROGRAM" (its status, 128+
#     the signal, the signals ignored while it runs, no mapping in the
#     program, the process's name), and x7-tfdriver.so taking over a
#     64-byte segment and backing off from a live one. ASan, strict.
#  3. MIPS (mipsel-linux-gnu-gcc): the console's x7-tfdriver.so, cubevol and
#     tftest --device build with zero warnings; the library exports exactly
#     the driver interface; its sonames; what make install puts in the image
#     (video_player included).
#  4. With X7_BR_OUT (a Buildroot output directory the firmware was built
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

echo "== cubevol, the test build, with x7-tfdriver.so's =="
# the daemon the launcher scripts run under (docs/PORTS-PLAN.md, "Launcher
# scripts"): the segment, the buttons as a port reads them (sizes 4 and 8),
# one server at a time, the program run under it and its status, and
# x7-tfdriver.so taking over its 64-byte segment and backing off from it
if [ -f "$W/x7-tfdriver-test.so" ] &&
    gcc -std=gnu11 -O1 -g -fsanitize=address,undefined -DX7TF_TEST $STRICT \
    -o "$W/cubevol" "$SRC/cubevol.c" -lpthread 2>"$W/cv-build.log"; then
	echo "ok: the test builds (ASan, strict, zero warnings)"
	rm -f "$W/joy_key" "$W/joy_key.child"
	if X7TF_INPUT=$W/input X7TF_JOYKEY=$W/joy_key X7TF_FB=$W/fb \
	    X7TF_PCM=$W/pcm2 ASAN_OPTIONS=detect_leaks=0 \
	    timeout 120 "$W/tftest" --cubevol "$W/cubevol" "$W/x7-tfdriver-test.so" \
	    >"$W/cv-run.log" 2>&1; then
		cat "$W/cv-run.log"
	else
		cat "$W/cv-run.log"
		echo "FAIL: tftest --cubevol"
		fail=1
	fi
else
	echo "FAIL: the cubevol test build"
	cat "$W/cv-build.log" 2>/dev/null
	fail=1
fi

echo "== the console's build (MIPS) =="
if have_mips; then
	# the package's Makefile, built in the work directory (nothing left
	# in the source tree)
	mkdir -p "$W/mips" && cp "$SRC/Makefile" "$SRC/x7-tfdriver.c" "$SRC/cubevol.c" \
		"$SRC/x7-joykey.h" "$SRC/video_player" "$W/mips/"
	if make -s -C "$W/mips" CC=mipsel-linux-gnu-gcc \
	    CFLAGS="-march=mips32r2 -O2 -Werror $STRICT" >"$W/mips.log" 2>&1 &&
	    mipsel-linux-gnu-gcc -march=mips32r2 -O2 -std=gnu11 $STRICT \
	    -o "$W/tftest.mips" "$HT/tftest.c" -ldl -lm >>"$W/mips.log" 2>&1; then
		echo "ok: x7-tfdriver.so, cubevol and tftest --device for MIPS, zero warnings"
		exports=$(readelf --dyn-syms -W "$W/mips/x7-tfdriver.so" |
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
		soname=$(readelf -d "$W/mips/x7-tfdriver.so" | sed -n 's/.*(SONAME).*\[\(.*\)\]/\1/p')
		needed=$(readelf -d "$W/mips/x7-tfdriver.so" | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p' | tr '\n' ' ')
		echo "   soname $soname; needs: $needed"
		case " $needed " in
		*libasound*) echo "FAIL: linked with libasound (it must load it when sound starts)"; fail=1 ;;
		esac
		# what the image gets: the driver, the daemon, the sound player
		rm -rf "$W/root"
		if make -s -C "$W/mips" DESTDIR="$W/root" PREFIX=/usr install >>"$W/mips.log" 2>&1 &&
		    [ -x "$W/root/usr/lib/x7-tfdriver.so" ] && [ -x "$W/root/usr/bin/cubevol" ] &&
		    [ -x "$W/root/usr/share/x7game/tf/video_player" ] &&
		    [ "$(stat -c %a "$W/root/usr/bin/cubevol")" = 755 ] &&
		    [ "$(stat -c %a "$W/root/usr/share/x7game/tf/video_player")" = 755 ] &&
		    [ "$(head -n 1 "$W/root/usr/share/x7game/tf/video_player")" = '#!/bin/sh' ] &&
		    [ "$(stat -c %s "$W/root/usr/share/x7game/tf/video_player")" -lt 1048576 ] &&
		    grep -qx 'exec /usr/bin/aplay -q -- "\$1"' "$W/root/usr/share/x7game/tf/video_player"; then
			echo "ok: installed: usr/lib/x7-tfdriver.so, usr/bin/cubevol, usr/share/x7game/tf/video_player (a /bin/sh script, 0755, under 1 MiB)"
		else
			echo "FAIL: what make install puts in the image"
			find "$W/root" -type f 2>/dev/null
			fail=1
		fi
		cneeded=$(readelf -d "$W/mips/cubevol" | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p' | tr '\n' ' ')
		case " $cneeded " in
		*libasound*) echo "FAIL: cubevol is linked with libasound"; fail=1 ;;
		*) echo "ok: cubevol needs: $cneeded" ;;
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

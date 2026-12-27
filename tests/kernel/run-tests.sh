#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# run-tests - the kernel patch suite.
#
# 0020 (hc16xx-gma page flipping): one hc_yoffset_ok() answers the yoffset
# range test for check_var and pan_display; it subtracts, because
# yoffset + HEIGHT overflows and would let a huge yoffset reach the
# descriptor's pixel address (the review's M3). The helper and the two call
# sites are extracted from the patch and compiled, so a patch edit that moves
# them stops the suite instead of passing. The same patch must keep one flip
# routine, called only from hc_pan_display, and hc_set_par must not apply the
# caller's yoffset: the core's fb_pan_display() does that (review L1).
#
# 0006 (AVP-free RAM): one avp_areas[] table, the gap above the boot-fb logo
# in it, and release refusing a region the rows do not cover exactly (L3).
# The table and the tile test are extracted and compiled too.
#
# 0006 + 0015 + 0029 + 0032 (the same driver as the console gets it): it runs
# here with a made-up memory, clock and AVP firmware (avpcheck.c). What it takes
# for X7 Game's stand-in is what mkx7boot.py makes, and the device tree keeps
# the page the bootloader puts it in.
#
# 0017 (power button, headphone jack): the idle safety poll that keeps both
# working when the interrupt never arrives (L2). Source checks only: the
# behaviour needs the board.
#
# 0019 (fbdev hc16xx-gma upscaling): the "scale" attribute is DEVICE_ATTR_RW
# (0644), not ADMIN_RW (0600): x7ui inside an app's sandbox (uid "apps")
# must be able to read it, and only root writes it. Source checks only.
#
# 0022/0023 (musb gadget RX packet loss, "Transfer files"): 0023's
# musb_ep_restart() hunk is applied to a file rebuilt from its own context
# and removed lines; after applying, the OUT path must not write
# MUSB_RXCSR_FLUSHFIFO and must queue the rx_kick work item instead. If the
# hunk moves, update the extraction.
#
# Every patch's hunk headers are checked against their bodies, since a
# hunk count off by one fails `patch` on the console build alone.
set -u
KD=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
REPO=$(cd "$KD/../.." && pwd)
PDIR=$REPO/br2-external/board/r36sx/patches/linux
PATCH=$PDIR/0020-fbdev-hc16xx-gma-page-flipping.patch
P0006=$PDIR/0006-soc-add-the-R36S-AVP-free-RAM-release-driver.patch
P0017=$PDIR/0017-nzeus-r36s-interrupts-for-the-power-button-and-headphone-jack.patch
P0019=$PDIR/0019-fbdev-hc16xx-gma-hardware-upscaling.patch
P0004=$PDIR/0004-misc-add-the-HC16xx-AVP-RPC-mailbox-driver-display-r.patch
P0022=$PDIR/0022-usb-musb-gadget-count-givebacks-in-busy.patch
P0023=$PDIR/0023-usb-musb-gadget-dont-flush-a-waiting-RX-packet-when-queueing-a-request.patch
. "$REPO/tests/lib/common.sh"
x7_work_init
W=$X7TEST_WORK/kernel
mkdir -p "$W"
fail=0

STRICT="-Wall -Wextra -Wmissing-prototypes -Wmissing-declarations \
-Wshadow -Wstrict-prototypes -Wformat=2 -Werror"

# --- every patch's hunk headers match their bodies
echo "== hunk counts =="
for p in "$PDIR"/*.patch; do
	if ! bad=$(awk '
/^@@ -/ {
	# a new hunk starts: check the previous one before resetting
	if (state && (ctx + del != obody || ctx + add != nbody))
		printf "%s: header says old=%d new=%d, body has old=%d new=%d\n",
		    FILENAME, obody, nbody, ctx + del, ctx + add
	# "@@ -old[,n] +new[,m] @@": git leaves the count out when it is 1
	s = $0
	sub(/^@@ -/, "", s)
	split(s, b, " ")
	split(b[1], o, ","); obody = (2 in o) ? o[2] : 1
	split(b[2], nw, ","); nbody = (2 in nw) ? nw[2] : 1
	add=0; del=0; ctx=0
	state=1
	next
}
!state { next }
/^\\/ { next }		# "\ No newline at end of file"
/^\+/ { add++; next }
/^-/ { del++; next }
/^ / { ctx++; next }
/^(Index|diff|---|\+\+\+|-- )/ {
	state=0
	if (ctx + del != obody || ctx + add != nbody)
		printf "%s: header says old=%d new=%d, body has old=%d new=%d\n",
		    FILENAME, obody, nbody, ctx + del, ctx + add
}
END {
	if (state && (ctx + del != obody || ctx + add != nbody))
		printf "%s: last hunk says old=%d new=%d, body has old=%d new=%d\n",
		    FILENAME, obody, nbody, ctx + del, ctx + add
}
' "$p" 2>&1); then
		echo "FAIL: $bad"
		fail=1
	elif [ -n "$bad" ]; then
		echo "FAIL: bad hunk header:"; echo "$bad"
		fail=1
	fi
done
[ $fail = 0 ] && echo "ok: every hunk's counts match its body"

# --- 0022/0023: musb_ep_restart() must not flush a waiting RX packet
echo "== 0022/0023: musb_ep_restart() queues rx_kick, no FIFO flush =="
awk '
/^@@ / {
	if (inhunk)
		exit
	if ($0 ~ /musb_ep_restart\(/) {
		inhunk = 1
		print
		next
	}
}
inhunk && /^diff --git / { exit }
inhunk { print }
' "$P0023" > "$W/restart.hunk"
old=$(sed -n 's/^@@ -\([0-9]*\),.*/\1/p' "$W/restart.hunk")
if [ -n "$old" ] && [ -s "$W/restart.hunk" ]; then
	{
		echo "--- a/drivers/usb/musb/musb_gadget.c"
		echo "+++ b/drivers/usb/musb/musb_gadget.c"
		cat "$W/restart.hunk"
	} > "$W/restart.patch"
	# the pre-patch file: the hunk's context and removed lines, padded to the
	# hunk's old start line so it applies at its recorded line
	awk -v old="$old" '
	BEGIN { for (i = 1; i < old; i++) print "/* padding */" }
	/^ / || /^-/ { print substr($0, 2) }
	' "$W/restart.hunk" > "$W/restart.pre"
	rm -f "$W/restart.post"
	if patch -s -o "$W/restart.post" "$W/restart.pre" < "$W/restart.patch" >/dev/null 2>&1 &&
	   [ -s "$W/restart.post" ]; then
		if grep -q 'MUSB_RXCSR_FLUSHFIFO' "$W/restart.post"; then
			echo "FAIL: 0023 no longer removes the RX FIFO flush from musb_ep_restart()"
			fail=1
		elif ! grep -q 'queue_work(system_bh_wq, &req->ep->rx_kick)' "$W/restart.post"; then
			echo "FAIL: 0023's musb_ep_restart() no longer queues rx_kick for a waiting packet"
			fail=1
		else
			echo "ok: musb_ep_restart() queues rx_kick instead of flushing RXPKTRDY"
		fi
	else
		echo "FAIL: 0023's musb_ep_restart hunk does not apply"
		fail=1
	fi
else
	echo "FAIL: 0023 has no musb_ep_restart hunk (the patch moved; update the extraction)"
	fail=1
fi

# --- 0020: the range helper, and the two places that ask it
echo "== 0020: hc_yoffset_ok() and its call sites =="
helper=$(sed -n '/^+static bool hc_yoffset_ok(/,/^+}/p' "$PATCH" | sed 's/^+//')
# check_var: a condition line among the || chain
cv=$(sed -n 's/^+[[:space:]]*\(v->xoffset || !hc_yoffset_ok(v->yoffset, v->yres_virtual)\)[[:space:]]*||$/\1/p' "$PATCH")
# pan_display: the guard in front of the mutex, on the caller's var
pd=$(sed -n 's/^+[[:space:]]*if (\(v->xoffset || !hc_yoffset_ok(v->yoffset, info->var\.yres_virtual)\))$/\1/p' "$PATCH")
ndef=$(grep -c '^+static bool hc_yoffset_ok(' "$PATCH")
ncalls=$(grep -c '^+.*!hc_yoffset_ok(' "$PATCH")
if [ -n "$helper" ] &&
   printf '%s\n' "$helper" | grep -qxF '	if (yres_virtual < HEIGHT)' &&
   printf '%s\n' "$helper" | grep -qxF '	return yoffset <= yres_virtual - HEIGHT;' &&
   [ "$ndef" = 1 ] && [ "$ncalls" = 2 ] &&
   [ "$(printf '%s' "$cv" | grep -c .)" = 1 ] &&
   [ "$(printf '%s' "$pd" | grep -c .)" = 1 ]; then
	echo "ok: one helper (with the short-buffer guard), check_var and pan_display each ask it once"
else
	echo "FAIL: the helper or its two call sites are not where the suite looks for them (the patch moved; update the extraction)"
	echo "helper=[$helper] defs=$ndef calls=$ncalls check_var=[$cv] pan_display=[$pd]"
	fail=1
fi
# the overflowable form must not come back anywhere in the code
if grep -n '^+.*yoffset + HEIGHT >' "$PATCH"; then
	echo "FAIL: an overflowable yoffset + HEIGHT > form is in the patch"
	fail=1
fi
# ... and neither must an inline subtraction outside the helper
if grep -n '^+.*yoffset > .*yres_virtual - HEIGHT' "$PATCH"; then
	echo "FAIL: an inline yoffset range test is in the patch, not in hc_yoffset_ok()"
	fail=1
fi

# --- 0020: the L1 fix, one flip routine, the locked wait
echo "== 0020: one flip, set_par without a yoffset, ioctl under the lock =="
# set_par rebuilt the live descriptor for a new yoffset and fb_pan_display
# then saw nothing to do: the frame tore. It must not read it at all now.
if grep -n '^+.*info->var\.yoffset' "$PATCH"; then
	echo "FAIL: set_par reads the caller's yoffset again (the core's fb_pan_display must be the only place a page changes)"
	fail=1
else
	echo "ok: no added code reads info->var.yoffset"
fi
nflip=$(grep -c '^+static void hc_flip_locked(' "$PATCH")
nflipcall=$(grep -c '^+.*hc_flip_locked(g);' "$PATCH")
panbody=$(sed -n '/^+static int hc_pan_display(/,/^+}/p' "$PATCH")
if [ "$nflip" = 1 ] && [ "$nflipcall" = 1 ] &&
   printf '%s\n' "$panbody" | grep -q 'hc_flip_locked(g);'; then
	echo "ok: one hc_flip_locked(), called only from hc_pan_display"
else
	echo "FAIL: hc_flip_locked(): $nflip definition(s), $nflipcall call(s), and the one call is not inside hc_pan_display"
	fail=1
fi
ioctlbody=$(sed -n '/^+static int hc_ioctl(/,/^+}/p' "$PATCH")
if printf '%s\n' "$ioctlbody" | grep -q 'mutex_lock(&g->lock);' &&
   printf '%s\n' "$ioctlbody" | grep -q 'hc_wait_flip_locked(g);'; then
	echo "ok: FBIO_WAITFORVSYNC waits under g->lock"
else
	echo "FAIL: hc_ioctl does not take g->lock around the flip wait (a concurrent flip swaps the target)"
	fail=1
fi

# --- 0020: the extracted code, compiled as the kernel runs it
if [ $fail = 0 ]; then
	# info->var (struct fb_var_screeninfo inside fb_info) becomes iv,
	# the harness's struct fbv
	pd=${pd//info->var./iv->}
	cat >"$W/checks.h" <<EOF
/* generated by tests/kernel/run-tests.sh from patch 0020 - do not edit */
$helper
#define CK_CHECKVAR(v)	( $cv )
#define CK_PAN(v, iv)	( $pd )
/* the overflowed form the review found (yoffset + HEIGHT wraps in
 * unsigned int) - kept here to show the fixed form rejects values it
 * would have passed */
#define CK_OLD_ADD(yoff, vyres)	( (yoff) + HEIGHT > (vyres) )
EOF
	echo "== the checks against boundary offsets =="
	if gcc -std=gnu11 -O2 -fsanitize=address,undefined -I"$W" $STRICT \
	    -o "$W/offsettest" "$KD/offsettest.c" 2>"$W/build.log"; then
		echo "ok: offsettest builds (ASan + UBSan, strict, zero warnings)"
		"$W/offsettest" || fail=1
	else
		echo "FAIL: offsettest"; cat "$W/build.log"; fail=1
	fi
fi

# --- 0006: one AVP area table that tiles the region, and a release that
# refuses when it does not
echo "== 0006: the AVP area table =="
adef=$(sed -n '/^+#define REGION_START/,/^+#define EARLY_GAP_MS/p' "$P0006" | sed 's/^+//')
astruct=$(sed -n '/^+struct avp_area {/,/^+};/p' "$P0006" | sed 's/^+//')
atable=$(sed -n '/^+static const struct avp_area avp_areas\[\] = {/,/^+};/p' "$P0006" | sed 's/^+//')
atile=$(sed -n '/^+static bool avp_areas_tile(/,/^+}/p' "$P0006" | sed 's/^+//')
relbody=$(sed -n '/^+static ssize_t release_store(/,/^+}/p' "$P0006")
if [ -n "$adef" ] && [ -n "$astruct" ] && [ -n "$atable" ] && [ -n "$atile" ] &&
   printf '%s\n' "$atable" | grep -q '"GAP"' &&
   printf '%s\n' "$relbody" | grep -q 'avp_areas_tile(r->start, r->end)'; then
	echo "ok: the table has the gap row and release_store refuses a region it does not tile"
	if [ $fail = 0 ]; then
		{
			echo '/* generated by tests/kernel/run-tests.sh from patch 0006 - do not edit */'
			echo '#include <stdbool.h>'
			echo '#include <stddef.h>'
			echo 'typedef unsigned long long phys_addr_t;'
			echo '#define ARRAY_SIZE(x) (sizeof(x) / sizeof((x)[0]))'
			printf '%s\n' "$adef"
			printf '%s\n' "$astruct"
			printf '%s\n' "$atable"
			printf '%s\n' "$atile"
		} >"$W/avp.c"
		echo "== the table against the region =="
		if gcc -std=gnu11 -O2 -fsanitize=address,undefined -I"$W" $STRICT \
		    -o "$W/avptest" "$KD/avptest.c" 2>"$W/avp-build.log"; then
			echo "ok: avptest builds (ASan + UBSan, strict, zero warnings)"
			"$W/avptest" || fail=1
		else
			echo "FAIL: avptest"; cat "$W/avp-build.log"; fail=1
		fi
	fi
else
	echo "FAIL: the AVP area table, the gap row or the release check is not where the suite looks for it (the patch moved; update the extraction)"
	fail=1
fi

# --- the whole driver, put together from every patch that touches it, with a
# made-up memory, clock and AVP firmware
echo "== the AVP memory driver at work =="
D=$W/avpdrv
rm -rf "$D"; mkdir -p "$D/src" "$D/inc"
whole=1
for p in "$PDIR"/*.patch; do
	grep -q '^+++ b/drivers/soc/nzeus-ram\.c' "$p" || continue
	# this file's part only: the others it changes are not here
	awk '/^diff --git /{ on = / b\/drivers\/soc\/nzeus-ram\.c$/ } on' "$p" > "$D/part"
	(cd "$D/src" && patch -s -p1 < "$D/part") > "$D/log" 2>&1 ||
		{ echo "FAIL: ${p##*/} does not apply to drivers/soc/nzeus-ram.c"; cat "$D/log"; whole=0; fail=1; }
done
if [ $whole = 1 ]; then
	# its kernel headers: empty, avpcheck.c has what it needs
	sed -n 's/^#include <\(.*\)>$/\1/p' "$D/src/drivers/soc/nzeus-ram.c" | while read -r h; do
		mkdir -p "$D/inc/$(dirname "$h")"; : > "$D/inc/$h"
	done
	if gcc -std=gnu11 -O2 -Wall -Wextra -Wno-unused-function -Wno-unused-parameter -Werror \
	    -I"$D/inc" -I"$D/src/drivers/soc" -o "$D/avpcheck" "$KD/avpcheck.c" 2>"$D/log"; then
		"$D/avpcheck" || fail=1
	else
		echo "FAIL: avpcheck"; cat "$D/log"; fail=1
	fi
	# the driver's five words, mkx7boot.py's and avpcheck.c's; the page in the
	# device tree, and the driver told of it
	B=$REPO/br2-external/board/r36sx
	words() { grep -oE '0x[0-9a-f]{8}' | tr '\n' ' '; }
	drv=$(sed -n '/^static const u32 stand_in\[\]/,/^};/p' "$D/src/drivers/soc/nzeus-ram.c" | words)
	own=$(sed -n "s/^ *assert code\[:20\] == struct\.pack('<5I', \(.*\), 0) .*/\1/p" "$B/mkx7boot.py" | words)
	chk=$(sed -n 's/^\tstatic const u32 five\[\] = { \(.*\), 0 };/\1/p' "$KD/avpcheck.c" | words)
	at=$(sed -n 's/^#define AVP_LOAD[[:space:]]*\(0x[0-9a-f]*\).*/\1/p' "$D/src/drivers/soc/nzeus-ram.c")
	load=$(sed -n 's/^AVP_LOAD = \(0x[0-9A-Fa-f]*\).*/\1/p' "$B/mkx7boot.py")
	page=$(awk '/avp_code: avp-code@1100000 [{]/ { getline; print $3, $4 }' "$B/x7game-r36sx.dts" | tr -d '<>;')
	if test "$drv" = "${own}0x00000000 " && test "$chk" = "$own" && test -n "$own" &&
	    test $((load & 0x1fffffff)) = $((at)) && test "$page" = "$at 0x4000" &&
	    grep -q 'memory-region = <&avp_area>, <&avp_code>;' "$B/x7game-r36sx.dts"; then
		echo "ok: the stand-in the driver looks for is mkx7boot.py's, and its page ($at) is kept"
	else
		echo "FAIL: the stand-in: the driver has '$drv' at $at, mkx7boot.py '$own' at $load, avpcheck.c '$chk', the device tree keeps '$page'"
		fail=1
	fi
fi

# --- 0017: the idle safety poll. Source checks: the behaviour needs the
# board, but a patch that goes back to stopping the work after the first
# sample fails here.
echo "== 0017: the 500 ms safety poll =="
s17=0
patterns=(
	'#define BUTTON_SAFETY_MS[[:space:]]+500'
	'#define HP_SAFETY_MS[[:space:]]+500'
	'delay = BUTTON_SAFETY_MS;'
	'delay = HP_SAFETY_MS;'
	'schedule_delayed_work\(&p->poll, msecs_to_jiffies\(delay\)\);'
	'schedule_delayed_work\(&a->hp_work, msecs_to_jiffies\(delay\)\);'
)
for pat in "${patterns[@]}"; do
	if ! grep -qE "^\+[[:space:]]*$pat" "$P0017"; then
		echo "FAIL: 0017 no longer has: $pat"
		s17=1
	fi
done
if grep -n '^+.*if (!a->hp_irq || raw < 0' "$P0017" ||
   grep -n '^+.*if (!p->irq_mode || pressed' "$P0017"; then
	echo "FAIL: a work that stops scheduling once idle is back (L2: a lost interrupt kills the button or the jack)"
	s17=1
fi
if [ $s17 = 0 ]; then
	echo "ok: both works keep an idle 500 ms safety poll, and neither stops scheduling"
else
	fail=1
fi

# --- 0019: the scale attribute must be readable by non-root. x7ui inside an
# app's sandbox (uid "apps") reads it in fb.c's read_scale() and refuses to
# draw when it cannot; DEVICE_ATTR_ADMIN_RW made it 0600, so every sample
# app died with "no screen: /dev/fb0 cannot be used".
echo "== 0019: the scale attribute readable by non-root =="
if [ "$(grep -c '^+static DEVICE_ATTR_RW(scale);' "$P0019")" = 1 ] &&
   ! grep -q 'DEVICE_ATTR_ADMIN_RW(scale)' "$P0019" &&
   ! grep -qE 'root.only' "$P0019"; then
	echo "ok: DEVICE_ATTR_RW(scale) once, no ADMIN_RW, and the patch no longer calls the read root-only"
else
	echo "FAIL: 0019's scale attribute is not world-readable (DEVICE_ATTR_ADMIN_RW is 0600: x7ui in an app's box gets EACCES and the sample apps do not open), or the patch text still says the read is root-only"
	fail=1
fi

# --- 0019: the GMA powers up in its polyphase filter mode (h[8] = 0).
# A program that enables scaling with a "W H [OW OH]" line and no mode word
# would get a blurred picture, and the first frame before an emulator writes
# "sharp" would too. The console default is pixel-exact (duplicate) and a
# mode-less line keeps whichever mode is already set.
echo "== 0019: pixel-exact is the default scale mode =="
if grep -q 'g->sharp = true;' "$P0019" &&
   grep -q 'if (strstr(buf, "sharp") || strstr(buf, "smooth"))' "$P0019" &&
   grep -q 'g->sharp = strstr(buf, "sharp") != NULL;' "$P0019"; then
	echo "ok: the scaler defaults to duplicate mode and a mode-less scale line keeps it"
else
	echo "FAIL: 0019 leaves the GMA in its blurry power-on filter mode, or a mode-less scale line resets the mode"
	fail=1
fi

echo
[ $fail = 0 ] && echo "ALL KERNEL PATCH TESTS PASSED" ||
	echo "SOME KERNEL PATCH TESTS FAILED"
exit $fail

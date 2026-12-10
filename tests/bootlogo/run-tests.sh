#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# run-tests - the power-on picture (mklogo.py, cubegm/xgame-logo.bmp): made
# without Pillow or numpy, the stock BMP's size and header, the mockup's
# pixels (docs/mockups/boot/boot_picture.png) within a tolerance, and
# handheld.c's colourways. X7TEST_KEEP=1 keeps the BMP.
set -u
HT=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
REPO=$(cd "$HT/../.." && pwd)
. "$REPO/tests/lib/common.sh"
x7_work_init
W=$X7TEST_WORK/bootlogo
rm -rf "$W"
mkdir -p "$W"
fail=0
python3 -B "$HT/test_mklogo.py" "$W" || fail=1
echo
[ $fail = 0 ] && echo "ALL BOOT LOGO TESTS PASSED" || echo "SOME BOOT LOGO TESTS FAILED"
exit $fail

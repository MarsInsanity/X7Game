#!/bin/bash
# smoke - a quick look: build, tree, a few page snapshots (the PNG
# conversion is a convenience and skips itself without Pillow)
PGDIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
. "$PGDIR/common.sh"
mkdir -p "$OUT" "$LOG"
build_asan
mktree "$PGROOT"
run s1 "$PGROOT" 'w300,s01-home,R1,w100,s02-mid,w500,s03-apps,R1,w500,s04-settings,D,D,D,D,D,D,D,D,D,w600,s05-about-sel,A,w500,s06-about,D,D,D,D,D,w300,s07-about-b,q'
tail -5 "$LOG/s1.err"
if png_available; then
	mkdir -p "$SHOTS_WIN/smoke"
	python3 - "$OUT" "$SHOTS_WIN/smoke" <<'EOF'
import os, sys
from PIL import Image
src, dst = sys.argv[1], sys.argv[2]
os.makedirs(dst, exist_ok=True)
for f in sorted(os.listdir(src)):
    if f.endswith(".ppm"):
        Image.open(os.path.join(src, f)).save(os.path.join(dst, f[:-4] + ".png"))
print("png written")
EOF
else
	echo "SKIP: the PNG conversion (no Pillow)"
fi
echo "== result: $([ "$fail" -eq 0 ] && echo PASS || echo FAIL) =="
exit "$fail"

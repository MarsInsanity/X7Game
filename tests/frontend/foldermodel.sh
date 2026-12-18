#!/bin/bash
# foldermodel - the folder model (assets/models/folder/folder.json: the file
# folder a sub-folder is shown as, with its first games' media standing in
# its pocket, in the accent's colours) and what loads and draws it:
#   FD1  mkmodels.py packs it (folder/folder.x7f), refuses what cannot be
#        drawn, and packs the same bytes twice;
#   FD2  foldermodel.c reads it back and places the media of every system
#        for 1, 2 and 3 games as tools/models/folder.py does (foldercheck.py
#        compares every triangle), r3d.c draws the games with it (foldertest.c,
#        ASan/UBSan), and the loader refuses a damaged file;
#   FD3  what a screen of folders costs against a screen of games (an
#        optimised build). The accent's colours are checked by subfolders.sh,
#        which runs the whole frontend.
# Sourced by pages.sh, or run alone (it then makes its own work directory).
if [ -z "${PGDIR:-}" ] || ! type x7_work_init >/dev/null 2>&1; then
	PGDIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
	. "$PGDIR/common.sh"
	mkdir -p "$OUT" "$LOG"
	FD_ALONE=1
fi

FDT=$X7TEST_WORK/foldermodel
rm -rf "$FDT" && mkdir -p "$FDT/models" "$FDT/mut"
FDFL="-O1 -g -fsanitize=address,undefined -std=gnu11 -DX7_HEADLESS -Wall \
-Wextra -Wno-unused-parameter -Werror"
OBJ=$REPO/assets/models/folder/folder.obj
for _i in $(seq 1 200); do grep -m1 '^f ' "$OBJ"; done >"$FDT/faces.txt"

echo "== FD1: mkmodels.py packs it =="
python3 -B "$REPO/tools/frontend/mkmodels.py" "$REPO/assets/models" \
	"$FDT/models" >"$LOG/fd-mkmodels.log" 2>&1 &&
	echo "ok: the models pack" ||
	{ echo "FAIL: mkmodels"; cat "$LOG/fd-mkmodels.log"; fail=1; }
ck "folder/folder.x7f is packed" test -s "$FDT/models/folder/folder.x7f"
ck "no _folder.x7s of the old image1..3 model is left" \
   test ! -e "$FDT/models/_folder.x7s"
mkdir -p "$FDT/models2"
python3 -B "$REPO/tools/frontend/mkmodels.py" "$REPO/assets/models" \
	"$FDT/models2" >/dev/null 2>&1
ck "packing twice gives the same bytes (every model, the folder's too)" \
   bash -c 'cd "$0" && find . -type f | sort | xargs md5sum >"$2/a.md5"; cd "$1" && find . -type f | sort | xargs md5sum >"$2/b.md5"; cmp "$2/a.md5" "$2/b.md5"' \
   "$FDT/models" "$FDT/models2" "$FDT"
# a folder.json or model that cannot be drawn: refused, nothing half-written
fd_refuses() {	# fd_refuses <name> <what> <python edit of cfg 'c'> [<obj sed>]
	local d=$FDT/mut/$1
	rm -rf "$d"
	mkdir -p "$d"
	cp -r "$REPO/assets/models" "$d/models"
	python3 -B - "$d/models/folder/folder.json" "$3" <<'PY'
import json, sys
p = sys.argv[1]
c = json.load(open(p))
exec(sys.argv[2])
json.dump(c, open(p, 'w'))
PY
	[ -n "${4:-}" ] && sed -i -e "$4" "$d/models/folder/folder.obj"
	[ -n "${5:-}" ] && sed -i -e "$5" "$d/models/folder/folder.mtl"
	if python3 -B "$REPO/tools/frontend/mkmodels.py" "$d/models" "$d/out" \
	    >"$LOG/fd-refuse-$1.log" 2>&1; then
		echo "FAIL: mkmodels packed a folder $2"
		fail=1
	else
		echo "ok: mkmodels refuses a folder $2"
	fi
	ck "and writes no folder.x7f for it" test ! -e "$d/out/folder/folder.x7f"
}
fd_refuses accent "whose accent material is not in the model" \
	'c["accent"]["c_123456"] = c["accent"].pop("c_FFCF00")'
fd_refuses slots "with two slots for three games" \
	'c["slots"]["3"].pop()'
fd_refuses noslots "with no slots for two games" 'del c["slots"]["2"]'
fd_refuses nobox "with no box" 'del c["box"]'
fd_refuses depth "with a depth_max of 0" 'c["depth_max"] = 0'
fd_refuses empty "whose empty group is not in the model" 'c["empty"] = ["nothing"]'
fd_refuses many "of more than 250 triangles" 'pass' '$r '"$FDT/faces.txt"
fd_refuses colour "with a colour that is not RGB565" 'pass' '' \
	's/^Kd 1.000000 0.811765 0.000000$/Kd 1.000000 0.811765 0.010000/'

echo "== FD2: foldermodel.c and r3d.c (foldertest.c) =="
if gcc $FDFL -I"$SRC" -o "$FDT/foldertest" "$PGDIR/foldertest.c" -lm \
    2>"$LOG/foldertest.build"; then
	ASAN_OPTIONS=detect_leaks=1 "$FDT/foldertest" "$FDT/models" check \
		>"$LOG/foldertest.out" 2>&1 || fail=1
	grep -E '^FAIL' "$LOG/foldertest.out"
	grep -qE 'AddressSanitizer|runtime error' "$LOG/foldertest.out" &&
		{ echo "FAIL: sanitizer in foldertest"; fail=1; }
	grep -E '^-- ' "$LOG/foldertest.out"
	tail -1 "$LOG/foldertest.out"
	# the placement, against the reference, for every system's medium
	SYSIDS=$(cd "$REPO/assets/models/systems" && ls *.json | sed 's/\.json$//')
	ASAN_OPTIONS=detect_leaks=1 "$FDT/foldertest" "$FDT/models" dump $SYSIDS \
		>"$FDT/dump.txt" 2>"$LOG/foldertest-dump.err" || fail=1
	python3 -B "$PGDIR/foldercheck.py" "$REPO" "$FDT/dump.txt" \
		>"$LOG/foldercheck.out" 2>&1 || fail=1
	grep -E '^FAIL' "$LOG/foldercheck.out"
	echo "folder placement checks ok: $(grep -c '^ok:' "$LOG/foldercheck.out")"
	tail -1 "$LOG/foldercheck.out"
else
	echo "FAIL: foldertest build"; cat "$LOG/foldertest.build"; fail=1
fi

echo "== FD3: what a screen of folders costs (an optimised build) =="
if gcc -O2 -ffast-math -fno-finite-math-only -std=gnu11 -DX7_HEADLESS \
    -I"$SRC" -o "$FDT/foldertest-perf" "$PGDIR/foldertest.c" -lm \
    2>"$LOG/foldertest-perf.build"; then
	"$FDT/foldertest-perf" "$FDT/models" perf >"$LOG/foldertest-perf.out" 2>&1 ||
		fail=1
	grep -E '^FAIL|^-- ' "$LOG/foldertest-perf.out"
	grep -q '^FAIL' "$LOG/foldertest-perf.out" && fail=1
else
	echo "FAIL: foldertest perf build"; cat "$LOG/foldertest-perf.build"
	fail=1
fi

if [ -n "${FD_ALONE:-}" ]; then
	[ "$fail" = 0 ] && echo "== result: PASS ==" || echo "== result: FAIL =="
	exit "$fail"
fi

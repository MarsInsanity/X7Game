#!/bin/bash
# fix4_appspage - the Settings > Apps fixes of review round 4 (group FC),
# each with a check that fails without its fix (appspage.c):
#   G3/F1 = G1/F4  the app page re-resolves its app by id after the Apps tab
#                  re-sorts or removes an app, and pops back when it is gone
#   G3/F2          the Apps list's cached sizes reset when apps[] moves
#   G3/F3          Clear data re-measures the app page (and Uninstall's size)
#   G3/F6          Clear data reports a refused/partial removal as a failure
#   G1/F8 = G3/F4  Show in child mode says so when the save fails
#   G1/F9          a built-in has no Storage & cache row (no stray appdata)
#   G3/F8          the fallback first-letter glyph is the whole UTF-8
#                  character, in the list row and the app page header
# Sourced by pages.sh after the other scenarios, or run alone (it then
# builds and makes its own tree).
if [ -z "${PGDIR:-}" ] || ! type run >/dev/null 2>&1; then
	PGDIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
	. "$PGDIR/common.sh"
	mkdir -p "$OUT" "$LOG"
	build_asan
	F4_ALONE=1
fi
F4NOW='2026-03-04 10:11:12'
F4BASE=$FE/fix4base
# from Home to Settings > Apps' entry
F4NAV='R1,w600,R1,w600,D,D,D,D,D,D,w300'

if [ ! -d "$F4BASE" ]; then
	mktree "$F4BASE"
	chmod -R u+w "$F4BASE"
fi
f4_fresh() {
	rm -rf "$PGROOT" "$PGSHARE"
	cp -a "$F4BASE" "$PGROOT"
	if [ "${PG_SEPARATE:-1}" = 1 ]; then
		mv "$PGROOT/share" "$PGSHARE" &&
			ln -s "$PGSHARE" "$PGROOT/share"
	fi
	mkdir -p "$PGROOT/share/apps" "$PGROOT/boot/x7game"
}
f4_app() {	# f4_app <id> <Name> [Order]
	local d="$PGROOT/share/apps/$1"

	mkdir -p "$d"
	printf 'Id=%s\nName=%s\nVersion=1.0\nAuthor=Ann\nEntry=run.sh\nOrder=%s\n' \
		"$1" "$2" "${3:-1000}" >"$d/app.conf"
	printf '#!/bin/sh\nexit 0\n' >"$d/run.sh"
}
f4_builtin() {	# f4_builtin <id> <Name> <Order>
	mkdir -p "$PGROOT/usr/share/x7game/apps"
	printf 'Name=%s\nOrder=%s\nExec=--app %s\n' "$2" "$3" "$1" \
		>"$PGROOT/usr/share/x7game/apps/$1.app"
}
f4_run() {
	local tag=$1 toks=$2
	shift 2
	run "$tag" "$PGROOT" "$toks" X7FE_NOW="$F4NOW" "$@"
}
f4_ck() {	# f4_ck <msg> <condition command...>
	local m=$1
	shift
	if "$@"; then echo "ok: $m"; else echo "FAIL: $m"; fail=1; fi
}

# draw-log helpers: a T record's tag is its last field, whole UTF-8
f4_draw_has() {	# f4_draw_has <draw> <exact text>
	python3 - "$1" "$2" <<'EOF'
import sys
want = sys.argv[2].encode('utf-8')
for raw in open(sys.argv[1], 'rb').read().split(b'\n'):
	f = raw.split(b'\t')
	if len(f) == 12 and f[0] == b'T' and f[11] == want:
		sys.exit(0)
sys.exit(1)
EOF
}
f4_list_sizes() {	# f4_list_sizes <draw>: the row values, "Name=Size ..."
	F4_DRAW=$1 python3 - <<'EOF'
import os, re, sys
recs = []
for raw in open(os.environ['F4_DRAW'], 'rb').read().split(b'\n'):
	f = raw.split(b'\t')
	if len(f) != 12 or f[0] != b'T':
		continue
	recs.append((int(f[1]), int(f[2]), f[11].decode('utf-8', 'replace')))
out = {}
names = os.environ.get('F4_NAMES', 'Aardvark Zzz').split()
for n in names:
	titles = [r for r in recs if r[2] == n]
	if not titles:
		continue
	ty = titles[-1][1]
	vals = [r for r in recs
		if re.fullmatch(r'\d+ (KB|MB|GB)', r[2]) and abs(r[1] - ty) < 16]
	if vals:
		out[n] = min(vals, key=lambda r: abs(r[1] - ty))[2]
print(' '.join('%s=%s' % (n, out.get(n, '-')) for n in names))
EOF
}

echo "== F4/F1: the app page follows its app across an Apps-tab re-sort =="
# a card app and a built-in so Y really reorders them: order sort has Zzz
# (built-in, Order 10) first and Aardvark (card) second; alpha sort puts
# Aardvark first. Open Aardvark (row 1), L1 to the Apps tab, Y, R1 back
# to Settings: the page must still be Aardvark, and Uninstall must name
# and remove it.
f4_fresh
f4_builtin zed Zzz 10
f4_app hello Aardvark
f4_run f4_sort \
	"$F4NAV,A,w300,D,w200,A,w700,sF4-sort-open,L1,w800,Y,w500,R1,w800,sF4-sort-back,D,D,D,D,w200,A,w500,sF4-sort-un,D,w150,R,w150,A,w800,q"
f4_ck "after the re-sort the app page is still Aardvark (last app-head: $(grep 'x7fe: app-head:' "$LOG/f4_sort.err" | tail -1))" \
	sh -c "grep '^x7fe: app-head:' '$LOG/f4_sort.err' | tail -1 |
	       grep -q '^x7fe: app-head: name=Aardvark '"
f4_ck "Uninstall asks about Aardvark, not the app now at the old index" \
	grep -q 'x7fe: dialog title=\[Uninstall Aardvark?\]' "$LOG/f4_sort.err"
f4_ck "Confirming removes Aardvark (the app named in the dialog), Zzz stays" \
	sh -c "grep -q 'x7fe: uninstall hello data=1 ok=1' '$LOG/f4_sort.err' &&
	       test ! -e '$PGROOT/share/apps/hello' &&
	       test -e '$PGROOT/usr/share/x7game/apps/zed.app'"

echo "== F4/F1: an app removed on the Apps tab pops the stale app page =="
f4_fresh
f4_builtin zed Zzz 10
f4_app hello Aardvark
# open Aardvark's page in Settings, go to the Apps tab (left), uninstall
# Aardvark there (tile 2: Right, X, Down Down, A, then the confirmation),
# come back: the page must pop to the list, and A there opens Zzz's page
f4_run f4_gone \
	"$F4NAV,A,w300,D,w200,A,w700,L1,w800,R,w300,X,w300,D,D,w200,A,w300,D,w150,R,w150,A,w1000,R1,w900,sF4-gone-back,A,w500,sF4-gone-open,q"
f4_ck "the uninstall on the Apps tab removed Aardvark" \
	sh -c "grep -q 'x7fe: apps uninstall hello data=1 ok=1' '$LOG/f4_gone.err' &&
	       test ! -e '$PGROOT/share/apps/hello' &&
	       test -e '$PGROOT/usr/share/x7game/apps/zed.app'"
f4_ck "back in Settings the stale app page popped to the list (app-gone)" \
	grep -q 'x7fe: app-gone hello' "$LOG/f4_gone.err"
f4_ck "the Apps list is on top: A opens Zzz's page, not Aardvark's stale one" \
	sh -c "grep -q '^x7fe: app-head: name=Zzz ' '$LOG/f4_gone.err' &&
	       ! grep -q 'name=(null)' '$LOG/f4_gone.err'"

echo "== F4/F2: the Apps list sizes follow an Apps-tab re-sort =="
# order sort Zzz (built-in, 10 files = 41 KB) then Aardvark (card, 8 KB);
# after Y (alpha) and back to Settings each row keeps its own size
f4_fresh
f4_builtin zed Zzz 10
f4_app hello Aardvark
mkdir -p "$PGROOT/share/apps/zed"
for n in 0 1 2 3 4 5 6 7 8 9; do
	head -c 4096 /dev/zero >"$PGROOT/share/apps/zed/f$n"
done
f4_run f4_lsize \
	"$F4NAV,A,w1500,sF4-lsize1,L1,w800,Y,w500,R1,w1500,sF4-lsize2,q" \
	X7FE_DRAWLOG=1
f4_s1=$(f4_list_sizes "$OUT/F4-lsize1.draw")
f4_s2=$(f4_list_sizes "$OUT/F4-lsize2.draw")
f4_ck "the list measured both apps before the sort (got '$f4_s1')" \
	test "$f4_s1" = "Aardvark=8 KB Zzz=41 KB"
f4_ck "after the re-sort the sizes stay with their apps (before '$f4_s1', after '$f4_s2')" \
	test "$f4_s2" = "$f4_s1"
# an uninstall from the Apps tab shifts the rows up: the surviving row must
# not show the removed app's old size
f4_fresh
f4_app alpha Alpha
f4_app beta Beta
for n in 0 1 2 3 4 5 6 7 8 9; do
	head -c 4096 /dev/zero >"$PGROOT/share/apps/alpha/f$n"
done
f4_run f4_usize \
	"$F4NAV,A,w1500,sF4-usize1,L1,w800,X,w300,D,D,w200,A,w300,D,w150,R,w150,A,w1000,R1,w1200,sF4-usize2,q" \
	X7FE_DRAWLOG=1
f4_u1=$(F4_NAMES='Alpha Beta' f4_list_sizes "$OUT/F4-usize1.draw")
f4_u2=$(F4_NAMES='Alpha Beta' f4_list_sizes "$OUT/F4-usize2.draw")
f4_ck "the list measured both card apps before the uninstall (got '$f4_u1')" \
	sh -c "case '$f4_u1' in Alpha=49\ KB\ Beta=8\ KB) exit 0;; esac; exit 1"
f4_ck "after the Apps-tab uninstall Beta keeps its own size (after '$f4_u2')" \
	test "$f4_u2" = "Alpha=- Beta=8 KB"

echo "== F4/F3: Clear data re-measures the page and Uninstall's Keep size =="
f4_fresh
f4_app hello Hello 1
head -c 4096 /dev/zero >"$PGROOT/share/apps/hello/app.bin"
mkdir -p "$PGROOT/share/appdata/hello"
for n in a b c; do head -c 4096 /dev/zero >"$PGROOT/share/appdata/hello/$n"; done
f4_run f4_clear \
	"$F4NAV,A,w300,A,w1300,D,D,A,w300,R,A,w1300,sF4-cleared,D,D,A,w400,sF4-keep,B,w200,q" \
	X7FE_DRAWLOG=1
f4_last_sz=$(grep 'x7fe: appsize: hello ' "$LOG/f4_clear.err" | tail -1)
f4_ck "after Clear data the page measured 0 B of data (last: $f4_last_sz)" \
	sh -c "grep -qE 'x7fe: clear hello freed=[1-9][0-9]* ok=1' '$LOG/f4_clear.err' &&
	       grep '^x7fe: appsize: hello ' '$LOG/f4_clear.err' | tail -1 |
	       grep -q 'data=0 KB appb=[1-9][0-9]* datab=0$'"
f4_ck "Uninstall's 'Keep <size>' quotes the new 0 KB, not the old 12 KB" \
	sh -c "grep -q 'Keep 0 KB of app data\.' '$OUT/F4-keep.draw' &&
	       ! grep -q 'Keep 12 KB of app data\.' '$OUT/F4-keep.draw'"
f4_ck "Clear data success still says Data cleared" \
	grep -qE 'x7fe: toast Data cleared: [1-9][0-9]* KB freed' "$LOG/f4_clear.err"

echo "== F4/F6: Clear data refused (a link at the folder) says it failed =="
f4_fresh
f4_app hello Hello 1
mkdir -p "$PGROOT/keepdata"
printf 'save' >"$PGROOT/keepdata/save.dat"
mkdir -p "$PGROOT/share/appdata"
ln -s "$PGROOT/keepdata" "$PGROOT/share/appdata/hello"
f4_run f4_clrfail \
	"$F4NAV,A,w300,A,w700,D,D,A,w300,R,A,w1000,q"
f4_ck "the refusal is a failure toast, not 'Data cleared' (ok=0)" \
	sh -c "grep -q 'x7fe: toast Could not clear everything: 0 KB freed' '$LOG/f4_clrfail.err' &&
	       ! grep -q 'x7fe: toast Data cleared' '$LOG/f4_clrfail.err' &&
	       grep -q 'x7fe: clear hello freed=0 ok=0' '$LOG/f4_clrfail.err'"
f4_ck "the linked target survives and the link is still there" \
	sh -c "test -e '$PGROOT/keepdata/save.dat' && test -L '$PGROOT/share/appdata/hello'"

echo "== F4/F8: Show in child mode reports a failed save =="
# a security.tmp directory blocks the security file's save
f4_fresh
f4_app hello Hello 1
mkdir -p "$PGROOT/f4sec/security.tmp"
printf 'version=1\nboot_lock=0\nchild=0\n' >"$PGROOT/f4sec/security"
chmod 600 "$PGROOT/f4sec/security"
f4_run f4_child \
	"$F4NAV,A,w300,A,w700,D,D,D,w150,A,w600,q" \
	X7FE_SEC_DIR="$PGROOT/f4sec"
f4_ck "the failed toggle toasts Could not save the setting" \
	sh -c "grep -q 'x7fe: toast Could not save the setting' '$LOG/f4_child.err' &&
	       grep -q 'x7fe: app child rule hello' '$LOG/f4_child.err'"
f4_ck "the rule was not written to the card" \
	sh -c "! grep -q 'block_app=hello' '$PGROOT/f4sec/security'"

echo "== F4/F9: a built-in has no Storage & cache row =="
f4_fresh
mkdir -p "$PGROOT/usr/share/x7game/apps"
cp "$REPO/br2-external/board/r36sx/overlay/usr/share/x7game/apps/retroarch.app" \
	"$PGROOT/usr/share/x7game/apps/"
# D,D is now the disabled child-mode row (not Storage & cache); A/R/A there
# must never open Clear data or make /share/appdata/retroarch
f4_run f4_builtin "$F4NAV,A,w300,A,w600,D,D,A,w200,R,A,w600,q"
f4_ck "the built-in's page has no Storage & cache row ($(grep '^x7fe: page RetroArch:' "$LOG/f4_builtin.err" | head -1))" \
	sh -c "grep '^x7fe: page RetroArch:' '$LOG/f4_builtin.err' | head -1 |
	       grep -qF '[Open] [Permissions] [Show in child mode] [Part of X7 Game]' &&
	       ! grep -q 'x7fe: app-page: 4|' '$LOG/f4_builtin.err'"
f4_ck "no Clear data ran and no stray appdata folder was made" \
	sh -c "! grep -q 'x7fe: clear retroarch' '$LOG/f4_builtin.err' &&
	       test ! -e '$PGROOT/share/appdata/retroarch'"

echo "== F4/F8: the fallback first-letter glyph keeps the whole UTF-8 character =="
# a card app with no icon: its first letter (É, two bytes) is drawn on the
# list row and the app page header
f4_fresh
f4_app eclair $'\303\211clair' 1
f4_run f4_glyph \
	"$F4NAV,A,w700,sF4-glyph-list,A,w700,sF4-glyph-app,q" \
	X7FE_DRAWLOG=1
f4_ck "the list row's glyph is the whole É" \
	f4_draw_has "$OUT/F4-glyph-list.draw" $'\303\211'
f4_ck "the app page header's glyph is the whole É" \
	f4_draw_has "$OUT/F4-glyph-app.draw" $'\303\211'

if [ -n "${F4_ALONE:-}" ]; then
	echo "== fix4_appspage: $([ "$fail" -eq 0 ] && echo PASS || echo FAIL) =="
	exit "$fail"
fi

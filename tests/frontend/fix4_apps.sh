#!/bin/bash
# fix4 - review round 4, the app-security fixes (apps.c, appperm.c,
# launch.c, appstore.c, security.c, nav.c, appspage.c's Open): by trace and
# by file, no pixels.
#   F1  child mode: the Apps tab's X panel has no Uninstall and no App Info
#   F2  Settings > Apps > app > Open on an app with a first-start prompt:
#       the Apps tab comes up with the prompt, which B then cancels
#   F3  Force stop sees a box whose cmdline is /usr/bin/x7-sandbox ...
#   F5  a manifest that asks for nothing starts without a prompt; one that
#       only asks for root (Root=ask) still gets it
#   F6  uninstall drops the id's allow_app / block_app lines
#   F7  an Entry of 120 bytes hashes as x7-launch hashes it; an Author over
#       63 bytes is never granted root (and x7-launch says why)
#   F10 rm_tree removes an app of more than 5000 files and 20 folders deep
#   G3F7 copy_value does not read past a truncated UTF-8 lead byte
# Sourced by pages.sh after fix3_appperm.sh, or run alone.
if [ -z "${PGDIR:-}" ] || ! type run >/dev/null 2>&1; then
	PGDIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
	. "$PGDIR/common.sh"
	mkdir -p "$OUT" "$LOG"
	build_asan
	F4_ALONE=1
fi
F4NOW='2026-03-04 10:11:12'
F4_FAKE='printf "%s %s\n" "$0" "$*" >>"'$PGROOT'/run/app-args"; exit 0'
# from boot to the Apps tab, sorted
F4OPEN='R1,w600,Y,w400'
# from boot into Settings > Apps' list
F4SET='R1,w600,R1,w600,D,D,D,D,D,D,w300,A,w300'

F4BASE=$FE/fix4base
if [ ! -d "$F4BASE" ]; then
	mktree "$F4BASE"
	chmod -R u+w "$F4BASE"
fi
f4_fresh() {
	rm -rf "$PGROOT" "$PGSHARE"
	cp -a "$F4BASE" "$PGROOT"
	mv "$PGROOT/share" "$PGSHARE" && ln -s "$PGSHARE" "$PGROOT/share"
	mkdir -p "$PGROOT/boot/x7game/apps"
}
f4_app() { # <id> <name> <extra manifest lines...>: a card app of its own
	local id=$1 d="$PGROOT/share/apps/$1"

	shift
	mkdir -p "$d"
	{
		printf 'Id=%s\nName=%s\nEntry=run.sh\n' "$id" "$1"
		shift
		printf '%s\n' "$@"
	} >"$d/app.conf"
	printf '#!/bin/sh\nexit 0\n' >"$d/run.sh"
}
f4_sec() { # <dir> <child> <extra lines...>: PIN 0000 and the lines
	local dir=$1 child=$2 salt=00112233445566778899aabbccddeeff hash

	shift 2
	mkdir -p "$dir"
	hash=$(python3 -I -c 'import hashlib,sys
print(hashlib.pbkdf2_hmac("sha256", b"0000", bytes.fromhex(sys.argv[1]), 1).hex())' "$salt")
	printf 'version=1\npin_len=4\npin_iters=1\npin_salt=%s\npin_hash=%s\nboot_lock=0\nchild=%s\n' \
		"$salt" "$hash" "$child" >"$dir/security"
	[ $# -gt 0 ] && printf '%s\n' "$@" >>"$dir/security"
	chmod 600 "$dir/security"
}
f4_run() {
	local tag=$1 toks=$2

	shift 2
	run "$tag" "$PGROOT" "$toks" X7FE_NOW="$F4NOW" "$@"
}
f4_ck() { # <msg> <command...>
	local m=$1

	shift
	if "$@"; then echo "ok: $m"; else echo "FAIL: $m"; fail=1; fi
}
# the launcher's fingerprint of one app: Id, Author, Entry, Version, no
# Args, and the folder digest (as fix3's, for any manifest)
f4_fingerprint() { # <id> <author> <entry> <version>
	python3 -I - "$PGROOT/share/apps/$1" "$1" "$2" "$3" "$4" <<'EOF'
import hashlib, os, sys
top, id_, author, entry, ver = sys.argv[1:6]
rows = []
for d, _, files in os.walk(top):
    for f in files:
        p = os.path.join(d, f)
        b = open(p, 'rb').read()
        rows.append((os.path.relpath(p, top), b))
lst = ''.join('%s  %d  %s\n' % (hashlib.sha256(b).hexdigest(), len(b), r)
              for r, b in sorted(rows, key=lambda x: x[0].encode()))
folder = hashlib.sha256(lst.encode()).hexdigest()
fp = '%s\n%s\n%s\n%s\n\n%s\n' % (id_, author, entry, ver, folder)
print(hashlib.sha256(fp.encode()).hexdigest())
EOF
}

echo "== FIX4: the app-security fixes =="

# ---- F1: child mode's X panel
f4_fresh; f4_app only Only 'Permissions=display'
printf 'asked=1\n' >"$PGROOT/boot/x7game/apps/only.perms"
f4_run f4f1p "$F4OPEN,X,w300,q"
f4_fresh; f4_app only Only 'Permissions=display'
printf 'asked=1\n' >"$PGROOT/boot/x7game/apps/only.perms"
f4_sec "$PGROOT/f4sec1" 1
f4_run f4f1c "$F4OPEN,X,w300,q" X7FE_SEC_DIR="$PGROOT/f4sec1"
f4_ck "F1: outside child mode a card app's options are Open, App Info, Uninstall" \
	grep -q 'x7fe: app options only: \[Open\] \[App Info\] \[Uninstall\]' "$LOG/f4f1p.err"
f4_ck "F1: in child mode the options are Open alone (no Uninstall, no App Info)" \
	grep -qx 'x7fe: app options only: \[Open\]' "$LOG/f4f1c.err"

# ---- F2: Open on the app's Settings page puts the prompt where it is seen
f4_fresh; f4_app hello Hello 'Permissions=display,input'
f4_run f4f2 "$F4SET,A,w300,A,w300,A,w600,B,w400,q" X7FE_FAKE_GAME="$F4_FAKE"
f4_ck "F2: Open on an unanswered app switches to the Apps tab" \
	grep -q 'x7fe: perm gate hello prompt' "$LOG/f4f2.err" 
f4_ck "F2: ... and B there cancels the prompt (it is on the screen and takes the keys)" \
	grep -q 'x7fe: perm cancel hello' "$LOG/f4f2.err"

# ---- F3: Force stop and a real-looking x7-sandbox cmdline
f4_fresh; f4_app hello Hello 'Permissions=display,input'
printf 'asked=1\n' >"$PGROOT/boot/x7game/apps/hello.perms"
sleep 300 &
f4box=$!
mkdir -p "$PGROOT/proc/$f4box"
printf 'sleeper\n' >"$PGROOT/proc/$f4box/comm"	# (a box's comm is end_orphans' business)
printf '/usr/bin/x7-sandbox\0--\0hello\0run.sh\0' >"$PGROOT/proc/$f4box/cmdline"
printf '%s\n' "$f4box" >"$PGROOT/run/x7-app.pid"
f4_run f4f3 "$F4SET,A,w300,R,A,w400,q" X7FE_PROC="$PGROOT/proc"
f4_ck "F3: the page sees the box running (cmdline /usr/bin/x7-sandbox ...)" \
	grep -q 'x7fe: app-running: hello 1' "$LOG/f4f3.err"
f4_ck "F3: Force stop removes the pid file" \
	test ! -e "$PGROOT/run/x7-app.pid"
kill -KILL -- -"$f4box" 2>/dev/null
kill -KILL "$f4box" 2>/dev/null

# ---- F5: the gate for a manifest that asks for nothing / only for root
f4_fresh; f4_app plain Plain
f4_run f4f5a "$F4OPEN,A,w1500,q" X7FE_PERM_FORCE_ID=plain X7FE_FAKE_GAME="$F4_FAKE"
f4_ck "F5: an app that asks for nothing starts at once (no prompt)" \
	grep -q 'x7fe: perm gate plain nothing asked' "$LOG/f4f5a.err"
f4_ck "F5: ... and it did start" test -s "$PGROOT/run/app-args"
f4_fresh; f4_app ronly Ronly 'Root=ask'
f4_run f4f5b "$F4OPEN,A,w600,q" X7FE_PERM_FORCE_ID=ronly X7FE_FAKE_GAME="$F4_FAKE"
f4_ck "F5: an app that only asks for root (Root=ask) still gets its prompt" \
	grep -q 'x7fe: perm gate ronly prompt' "$LOG/f4f5b.err"

# ---- F7: the fingerprint's limits
E120=$(printf 'a%.0s' $(seq 1 120))
f4_fresh; f4_app e120 E120 'Author=Ann' 'Version=1' 'Root=ask'
sed -i "s/^Entry=run.sh/Entry=$E120/" "$PGROOT/share/apps/e120/app.conf"
f4_run f4f7a "$F4OPEN,A,w600,A,w600,R,A,w600,R,A,w600,q" \
	X7FE_PERM_FORCE_ID=e120 X7FE_FAKE_GAME="$F4_FAKE"
cp "$PGROOT/boot/x7game/apps/e120.perms" "$LOG/f4f7a.perms" 2>/dev/null ||
	echo none >"$LOG/f4f7a.perms"
f4_fingerprint e120 Ann "$E120" 1 >"$LOG/f4f7a.fp"
f4_ck "F7: an Entry of 120 bytes: the granted fingerprint is the launcher's" \
	sh -c "grep -q '^root=1\$' '$LOG/f4f7a.perms' &&
	       [ \"\$(sed -n 's/^root_author=//p' '$LOG/f4f7a.perms')\" = \"\$(cat '$LOG/f4f7a.fp')\" ]"
A70=$(printf 'b%.0s' $(seq 1 70))
f4_fresh; f4_app longa Longa "Author=$A70" 'Version=1' 'Root=ask'
f4_run f4f7b "$F4OPEN,A,w600,A,w600,R,A,w600,R,A,w600,q" \
	X7FE_PERM_FORCE_ID=longa X7FE_FAKE_GAME="$F4_FAKE"
cp "$PGROOT/boot/x7game/apps/longa.perms" "$LOG/f4f7b.perms" 2>/dev/null ||
	echo none >"$LOG/f4f7b.perms"
f4_ck "F7: an Author over 63 bytes is refused root (not granted with a cut fingerprint)" \
	sh -c "! grep -q '^root=1\$' '$LOG/f4f7b.perms' && ! grep -q root_author '$LOG/f4f7b.perms'"

# ---- F6 and F10: uninstall (one card app, so the focus is on it)
f4_fresh; f4_app gone Gone 'Permissions=display'
printf 'asked=1\n' >"$PGROOT/boot/x7game/apps/gone.perms"
f4_sec "$PGROOT/f4sec6" 0 mode=allow allow_app=gone allow_app=other
f4_run f4f6 "$F4OPEN,X,w300,D,D,A,w400,D,R,A,w600,q" X7FE_SEC_DIR="$PGROOT/f4sec6"
f4_ck "F6: the uninstall ran" grep -q 'x7fe: apps uninstall gone data=1 ok=1' "$LOG/f4f6.err"
f4_ck "F6: the id's allow_app line is gone from the security file ..." \
	sh -c "! grep -qx 'allow_app=gone' '$PGROOT/f4sec6/security'"
f4_ck "F6: ... and another app's stays" \
	grep -qx 'allow_app=other' "$PGROOT/f4sec6/security"

# ---- G3 F5: a dialog refilled in place keeps its opening (no fade-in again)
# The opening is 150 ms; the checks below wait 64 ms after the refill, so a
# line drawn at once can only be one whose t0 was kept. The options of a
# card app: X opens, Down Down is Uninstall, A its confirmation, 400 ms so
# it is fully open, then the key under test.
f4_fresh; f4_app gone Gone 'Permissions=display'
printf 'asked=1\n' >"$PGROOT/boot/x7game/apps/gone.perms"
f4_run f4f5chk "$F4OPEN,X,w300,D,D,A,w400,A,w64,q"
f4_ck "G3F5: the Uninstall data checkbox refills the dialog without a new opening" \
	sh -c "grep 'title=\[Uninstall Gone?\]' '$LOG/f4f5chk.err' | grep -q 'check=1'"
# (a wait between the moves: the frame clock draws at 33 ms, and two keys
# 16 ms apart would be drawn together - the focus=2 line must be there twice)
f4_run f4f5b "$F4OPEN,X,w300,D,w100,D,w100,A,w400,B,w64,q"
f4_ck "G3F5: B on the confirmation draws the options again at once (kept t0)" \
	sh -c "[ \$(grep -c 'title=\[Gone\] rows=3 .*focus=2' '$LOG/f4f5b.err') -ge 2 ]"
f4_run f4f5x "$F4OPEN,X,w300,D,w100,D,w100,A,w400,X,w64,q"
f4_ck "G3F5: X on the confirmation likewise (its own branch)" \
	sh -c "[ \$(grep -c 'title=\[Gone\] rows=3 .*focus=2' '$LOG/f4f5x.err') -ge 2 ]"

# ---- F10 on the real rm_tree, then the panel itself with a big app
F4U=$X7TEST_WORK/fix4unit
mkdir -p "$F4U"
f4_unit() { # <appstore.c to use> <out> [extra flags...]
	gcc -O1 -g -fsanitize=address,undefined -std=gnu11 -Wall -Wno-unused-parameter \
		"${@:3}" -I"$SRC" -o "$2" "$PGDIR/fix4test.c" "$1" 2>"$LOG/f4unit.$(basename "$2").log"
}
mkbig() { # <dir>: 5300 files in one folder and a chain 22 folders deep
	mkdir -p "$1/a"
	local i p=$1/a
	for i in $(seq 1 5300); do : >"$1/a/f$i"; done
	for i in $(seq 1 22); do p=$p/d$i; mkdir -p "$p"; : >"$p/x"; done
}
mkdeep() { # <dir> <folders>: a chain, each with a file
	local i d=$1
	for i in $(seq 1 "$2"); do d=$d/d$i; mkdir -p "$d"; : >"$d/x"; done
}
if f4_unit "$SRC/appstore.c" "$F4U/rm-new"; then
	mkbig "$F4U/t-new/app"
	"$F4U/rm-new" rm "$F4U/t-new/app" >"$LOG/f4rm.new" 2>&1
	f4_ck "F10: rm_tree removes 5300 files and 22 folders deep, whole" \
		grep -qx 'rm rc=0 gone=1' "$LOG/f4rm.new"
	# the bounds: well past any real app it stops, and says it failed
	mkdeep "$F4U/t-deep/app" 70
	"$F4U/rm-new" rm "$F4U/t-deep/app" >"$LOG/f4rm.deep" 2>&1
	f4_ck "F10: rm_tree stops past 64 folders deep with an honest failure" \
		grep -qx 'rm rc=-1 gone=0' "$LOG/f4rm.deep"
else
	echo "FAIL: F10: fix4test (appstore.c) build"; cat "$LOG/f4unit.rm-new.log"; fail=1
fi
if f4_unit "$SRC/appstore.c" "$F4U/rm-small" -DRM_MAX_ENTRIES=100; then
	mkdir -p "$F4U/t-many/app"
	for i in $(seq 1 150); do : >"$F4U/t-many/app/f$i"; done
	"$F4U/rm-small" rm "$F4U/t-many/app" >"$LOG/f4rm.many" 2>&1
	f4_ck "F10: rm_tree stops at its entry ceiling with an honest failure" \
		grep -qx 'rm rc=-1 gone=0' "$LOG/f4rm.many"
else
	echo "FAIL: F10: fix4test (appstore.c, small cap) build"; cat "$LOG/f4unit.rm-small.log"; fail=1
fi

# ---- G3 F7: copy_value on a truncated UTF-8 lead byte
sed -n '/^static int copy_value(/,/^}/p' "$SRC/apps.c" >"$F4U/copy_value.c"
if [ -s "$F4U/copy_value.c" ]; then
	if gcc -O1 -g -fsanitize=address,undefined -std=gnu11 -DWANT_COPY \
	    -DCOPY_VALUE_C="\"$F4U/copy_value.c\"" -I"$SRC" -o "$F4U/copy-new" \
	    "$PGDIR/fix4test.c" "$SRC/appstore.c" 2>"$LOG/f4unit.copy.log"; then
		"$F4U/copy-new" copy 'ab\xf0' >"$LOG/f4copy.1" 2>&1
		"$F4U/copy-new" copy 'a\xe2\x82' >"$LOG/f4copy.2" 2>&1
		"$F4U/copy-new" copy 'a\xe2\x82\xac' >"$LOG/f4copy.3" 2>&1
		f4_ck "G3 F7: a value ending in a lead byte is read without leaving it (ASan quiet)" \
			sh -c "grep -qx 'copy len=3' '$LOG/f4copy.1' &&
			       ! grep -q AddressSanitizer '$LOG/f4copy.1'"
		f4_ck "G3 F7: a cut three-byte character likewise" \
			sh -c "grep -qx 'copy len=3' '$LOG/f4copy.2' &&
			       ! grep -q AddressSanitizer '$LOG/f4copy.2'"
		f4_ck "G3 F7: a whole three-byte character is kept" \
			grep -qx 'copy len=4' "$LOG/f4copy.3"
	else
		echo "FAIL: G3 F7: fix4test (copy_value) build"; cat "$LOG/f4unit.copy.log"; fail=1
	fi
else
	echo "FAIL: G3 F7: copy_value not found in apps.c"; fail=1
fi

if [ -n "${F4_ALONE:-}" ]; then
	echo "== fix4_apps: $([ "$fail" -eq 0 ] && echo PASS || echo FAIL) =="
	exit "$fail"
fi

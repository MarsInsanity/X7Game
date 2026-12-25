#!/bin/bash
# fix3 - the app-permission fixes in appperm.c, by trace and grant file
# (no pixels): fx1 the Settings root grant writes the page's app, not
# the prompt's (root_grant's id); fx2 the PIN wheel opens from Settings
# and the page comes back with one pop (confirm_key/page_pin_done); fx3
# Allow records asked=1 even with no switch changed (modal_launch); fx4
# Cancel hands back the grant the prompt opened with (modal_orig), and
# a Root=ask app keeps the refusal ??9.1 names. Sourced by pages.sh after
# the other scenarios, or run alone (it then builds and makes its tree).
if [ -z "${PGDIR:-}" ] || ! type run >/dev/null 2>&1; then
	PGDIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
	. "$PGDIR/common.sh"
	mkdir -p "$OUT" "$LOG"
	build_asan
	FX_ALONE=1
fi
FXNOW='2026-03-04 10:11:12'
# the fake launcher the same scenarios2's b9 uses, so a launch leaves a line
BP_FAKE='printf "%s %s\n" "$0" "$*" >>"'$PGROOT'/run/app-args"; exit 0'
# from boot to a card app on the Apps tab, sorted, one up: the gate
FXOPEN='R1,w600,Y,w400,U,w300,A,w300'
# from the Apps tab into Settings, its Apps entry and the app's list
FXSET='R1,w600,D,D,D,D,D,D,w300,A,w300'

FXBASE=$FE/fix3base
if [ ! -d "$FXBASE" ]; then
	mktree "$FXBASE"
	chmod -R u+w "$FXBASE"
fi
fx_fresh() {
	rm -rf "$PGROOT" "$PGSHARE"
	cp -a "$FXBASE" "$PGROOT"
	if [ "${PG_SEPARATE:-1}" = 1 ]; then
		mv "$PGROOT/share" "$PGSHARE" &&
			ln -s "$PGSHARE" "$PGROOT/share"
	fi
}

fx_tree() {
	local d="$PGROOT/share/apps" b="$PGROOT/boot/x7game/apps"

	mkdir -p "$d"/hello "$d"/netapp "$d"/stor "$d"/rooter "$b"
	printf 'Id=hello\nName=Hello\nVersion=1.0\nAuthor=Ann\nEntry=run.sh\nPermissions=display,input\n' >"$d/hello/app.conf"
	printf '#!/bin/sh\nexit 0\n' >"$d/hello/run.sh"
	printf 'Id=netapp\nName=Net App\nEntry=run.sh\nPermissions=display,network\n' >"$d/netapp/app.conf"
	printf '#!/bin/sh\nexit 0\n' >"$d/netapp/run.sh"
	printf 'Id=stor\nName=Storage App\nEntry=run.sh\nPermissions=storage.games\n' >"$d/stor/app.conf"
	printf '#!/bin/sh\nexit 0\n' >"$d/stor/run.sh"
	printf 'Id=rooter\nName=Rooter\nAuthor=Ann\nVersion=1\nEntry=run.sh\nRoot=ask\nPermissions=display\n' >"$d/rooter/app.conf"
	printf '#!/bin/sh\nexit 0\n' >"$d/rooter/run.sh"
}

fx_pin() { # <dir>: PIN 0000 (boot_lock=0), as scenarios2's ap_sec_pin
	local dir=$1 salt=00112233445566778899aabbccddeeff hash

	mkdir -p "$dir"
	hash=$(python3 -I -c 'import hashlib,sys
print(hashlib.pbkdf2_hmac("sha256", b"0000", bytes.fromhex(sys.argv[1]), 1).hex())' "$salt")
	printf 'version=1\npin_len=4\npin_iters=1\npin_salt=%s\npin_hash=%s\nboot_lock=0\nchild=%s\n' \
		"$salt" "$hash" "${2:-0}" >"$dir/security"
	chmod 600 "$dir/security"
}

fx_perms() { # <id> <out>: the grant file, "none" when there is none
	cp "$PGROOT/boot/x7game/apps/$1.perms" "$LOG/$2" 2>/dev/null ||
		echo none >"$LOG/$2"
}

fx_run() {
	local tag=$1 toks=$2

	shift 2
	run "$tag" "$PGROOT" "$toks" X7FE_NOW="$FXNOW" "$@"
}

fx_fingerprint() { # <folder>: the launcher's fingerprint, as b13's
	python3 -I - "$1" <<'EOF'
import hashlib, os, sys
top = sys.argv[1]
rows = []
for d, _, files in os.walk(top):
    for f in files:
        p = os.path.join(d, f)
        b = open(p, 'rb').read()
        rows.append((os.path.relpath(p, top), b))
lst = ''.join('%s  %d  %s\n' % (hashlib.sha256(b).hexdigest(), len(b), r)
              for r, b in sorted(rows, key=lambda x: x[0].encode()))
folder = hashlib.sha256(lst.encode()).hexdigest()
fp = 'rooter\nAnn\nrun.sh\n1\n\n%s\n' % folder
print(hashlib.sha256(fp.encode()).hexdigest())
EOF
}

echo "== FX: the app-permission fixes =="
# FX1: the Settings grant goes to the page's app. The prompt for Hello
# is answered first (Cancel), so the process' modal_id says hello while
# the page's app is Rooter (Root=ask, no PIN: the confirm grants at
# once); Rooter must get the grant and Hello must keep its own.
fx_fresh; fx_tree
fx_run fx1 "$FXOPEN,B,w300,$FXSET,D,D,w200,A,w600,D,w200,A,w600,D,w200,A,w300,R,w200,A,w600,q" \
	X7FE_PERM_FORCE_ID=hello X7FE_FAKE_GAME="$BP_FAKE"
fx_perms rooter fx1.rooter
fx_perms hello fx1.hello
fx_fingerprint "$PGROOT/share/apps/rooter" >"$LOG/fx1.fp"

# FX2: with a PIN, the wheel comes up from Settings, a correct PIN
# grants, and the page is back with one pop: B from the Permissions
# page opens the app's page once more and the Apps list is never rebuilt.
fx_fresh; fx_tree; fx_pin "$PGROOT/fx2sec" 0
fx_run fx2 "$FXOPEN,B,w300,$FXSET,D,D,w200,A,w600,D,w200,A,w600,D,w200,A,w300,R,w200,A,w300,U,A,U,A,U,A,U,A,w600,B,w600,q" \
	X7FE_SEC_DIR="$PGROOT/fx2sec" X7FE_FAKE_GAME="$BP_FAKE"
fx_perms rooter fx2.rooter

# FX3: Allow with no changed switch records asked=1 and the prompt does
# not repeat (Net App's display switch is left alone both times).
fx_fresh; fx_tree
fx_run fx3 "$FXOPEN,D,w200,D,w200,A,w2000,q" \
	X7FE_PERM_FORCE_ID=netapp X7FE_FAKE_GAME="$BP_FAKE"
fx_run fx3again "$FXOPEN,A,w2000,q" \
	X7FE_PERM_FORCE_ID=netapp X7FE_FAKE_GAME="$BP_FAKE"
fx_perms netapp fx3.perms

# FX4: a toggle before Cancel grants nothing (Storage App); a Cancel on
# a Root=ask app's prompt keeps the refusal ??9.1 names.
fx_fresh; fx_tree
fx_run fx4 "$FXOPEN,A,w300,B,w300,q" \
	X7FE_PERM_FORCE_ID=stor X7FE_FAKE_GAME="$BP_FAKE"
fx_perms stor fx4.perms
fx_fresh; fx_tree
fx_run fx4root "$FXOPEN,B,w300,q" X7FE_PERM_FORCE_ID=rooter
fx_perms rooter fx4root.perms

# FX5-7: the grants belong to the app that got them (app= in the file, a
# hash of Name and Author). hello's file is Ann's; the folder then holds
# Ann's update, or Eve's app under the same id.
fx_tag() { # <Name> <Author>
	printf '%s\n%s\n' "$1" "$(printf '%s' "$2" | head -c 63)" | sha256sum | cut -d' ' -f1
}
fx_hello() { # <Author> <Version> <.perms text>
	printf 'Id=hello\nName=Hello\nVersion=%s\nAuthor=%s\nEntry=run.sh\nPermissions=display,storage.saves\n' \
		"$2" "$1" >"$PGROOT/share/apps/hello/app.conf"
	printf '%b' "$3" >"$PGROOT/boot/x7game/apps/hello.perms"
}
FXOLD="app=$(fx_tag Hello Ann)\nstorage.saves=rw\ndisplay=1\n"

# (fx5's Author is past the 63 bytes that are hashed)
FXLONG=$(printf 'Zo\303\253 %070d' 7)
FXKEPT="app=$(fx_tag Hello "$FXLONG")\nstorage.saves=rw\ndisplay=1\n"
fx_fresh; fx_tree; fx_hello "$FXLONG" 2.0 "$FXKEPT"
fx_run fx5 "$FXOPEN,w2000,q" X7FE_PERM_FORCE_ID=hello X7FE_FAKE_GAME="$BP_FAKE"
fx_perms hello fx5.perms
printf '%b' "$FXKEPT" >"$LOG/fx5.want"

fx_fresh; fx_tree; fx_hello Eve 1.0 "$FXOLD"
fx_run fx6 "$FXOPEN,B,w300,q" X7FE_PERM_FORCE_ID=hello X7FE_FAKE_GAME="$BP_FAKE"
fx_perms hello fx6.perms

# FX7: a file from before app= keeps its grants and gets the line
fx_fresh; fx_tree; fx_hello Ann 1.0 'storage.saves=rw\ndisplay=1\n'
fx_run fx7 "$FXOPEN,w2000,q" X7FE_PERM_FORCE_ID=hello X7FE_FAKE_GAME="$BP_FAKE"
fx_perms hello fx7.perms

# FX8: child mode (Allow list): the allowance was for Ann's app. Eve's does
# not start and loses it; Ann's update starts and keeps it.
for who in Ann Eve; do
	fx_fresh; fx_tree; fx_hello "$who" 2.0 "$FXOLD"
	fx_pin "$PGROOT/fx8sec" 1
	printf 'mode=allow\nallow_app=hello\n' >>"$PGROOT/fx8sec/security"
	fx_run "fx8$who" "R1,w600,A,w2000,q" \
		X7FE_SEC_DIR="$PGROOT/fx8sec" X7FE_FAKE_GAME="$BP_FAKE"
	grep -c '^allow_app=hello$' "$PGROOT/fx8sec/security" >"$LOG/fx8$who.rule"
	grep -c -- '--userapp hello' "$PGROOT/run/app-args" >"$LOG/fx8$who.ran" 2>/dev/null ||
		echo 0 >"$LOG/fx8$who.ran"
done

# FX9: Eve's app under hello's id, both lists naming it: in either mode the
# Allow entry goes and the block stays
for m in block allow; do
	fx_fresh; fx_tree; fx_hello Eve 1.0 "$FXOLD"
	fx_pin "$PGROOT/fx9sec" 0
	printf 'mode=%s\nallow_app=hello\nblock_app=hello\n' "$m" >>"$PGROOT/fx9sec/security"
	fx_run "fx9$m" "w600,q" X7FE_SEC_DIR="$PGROOT/fx9sec"
	grep '_app=' "$PGROOT/fx9sec/security" >"$LOG/fx9$m.rules"
	fx_perms hello "fx9$m.perms"
done

# FX10: the security file cannot be saved (a folder where its temp file
# goes): the grant file stays, to be tried again
fx_fresh; fx_tree; fx_hello Eve 1.0 "$FXOLD"
fx_pin "$PGROOT/fx10sec" 1
printf 'mode=allow\nallow_app=hello\n' >>"$PGROOT/fx10sec/security"
mkdir "$PGROOT/fx10sec/security.tmp"
fx_run fx10 "R1,w600,A,w2000,q" X7FE_SEC_DIR="$PGROOT/fx10sec" X7FE_FAKE_GAME="$BP_FAKE"
grep '_app=' "$PGROOT/fx10sec/security" >"$LOG/fx10.rules"
fx_perms hello fx10.perms
printf '%b' "$FXOLD" >"$LOG/fx10.want"

# FX11: an rc1/rc2 file gets its app= line at start-up, with no visit to the
# Apps tab; an app without a file gets none and a current one is not rewritten
fx_fresh; fx_tree; fx_hello Ann 1.0 'storage.saves=rw\ndisplay=1\n'
printf 'app=%s\nasked=1\n' "$(fx_tag 'Net App' '')" >"$PGROOT/boot/x7game/apps/netapp.perms"
fx_run fx11 "w600,q"
fx_perms hello fx11.hello
fx_perms stor fx11.stor

# FX12: a safe start (X7FE_SAFE) leaves the start-up pass out - nothing is
# written - and child mode still refuses Eve's app when it is opened
fx_fresh; fx_tree; fx_hello Ann 1.0 'storage.saves=rw\ndisplay=1\n'
fx_run fx12 "w600,q" X7FE_SAFE=1
fx_perms hello fx12.perms
fx_fresh; fx_tree; fx_hello Eve 2.0 "$FXOLD"
fx_pin "$PGROOT/fx12sec" 1
printf 'mode=allow\nallow_app=hello\n' >>"$PGROOT/fx12sec/security"
fx_run fx12quiet "w600,q" X7FE_SEC_DIR="$PGROOT/fx12sec" X7FE_SAFE=1
fx_perms hello fx12quiet.perms
grep -c '^allow_app=hello$' "$PGROOT/fx12sec/security" >"$LOG/fx12quiet.rule"
fx_run fx12open "R1,w600,A,w2000,q" X7FE_SEC_DIR="$PGROOT/fx12sec" \
	X7FE_SAFE=1 X7FE_FAKE_GAME="$BP_FAKE"
grep -c '^allow_app=hello$' "$PGROOT/fx12sec/security" >"$LOG/fx12open.rule"
grep -c -- '--userapp hello' "$PGROOT/run/app-args" >"$LOG/fx12open.ran" 2>/dev/null ||
	echo 0 >"$LOG/fx12open.ran"
# FX13-28: a grant file or app.conf that cannot be read (the card) is not
# written, removed or taken back, and a change that is not saved says so.
# freadfail.so makes the read fail, for the file named by the end of its path.
# A test about one moment does not count the reads before it: its script takes
# a snapshot there ("s<name>"), and nothing fails until that file exists.
FXBAD=$FE/freadfail.so
gcc -shared -fPIC -O1 -Wall -Wextra -o "$FXBAD" "$PGDIR/igaux/freadfail.c" -ldl ||
	{ echo "FAIL: freadfail.so"; fail=1; }
fx_bad_run() { # <tag> <tokens> X7T_<CALL>_FAIL=<path ending> [ENV=VALUE...]
	local tag=$1 toks=$2

	shift 2
	rm -f "$OUT/$tag-arm.ppm"
	fx_run "$tag" "$toks" LD_PRELOAD="$FXBAD" \
		ASAN_OPTIONS=detect_leaks=0:verify_asan_link_order=0 "$@"
}
# the token that arms the failures of fx_bad_run <tag> ... X7T_FAIL_AFTER=...
fx_arm() { printf 's%s-arm,w200' "$1"; }
fx_ran() { # <tag>: how many times hello was started
	grep -c -- '--userapp hello' "$PGROOT/run/app-args" >"$LOG/$1.ran" 2>/dev/null ||
		echo 0 >"$LOG/$1.ran"
}
FXRC1='storage.saves=rw\ndisplay=1\n'
# Settings > Apps > the app in the given row > Permissions
fx_perm_page() { # <downs to the app, "D,D," for the third>
	printf 'R1,w600,%s,%sw200,A,w600,D,w200,A,w600' "$FXSET" "$1"
}

# FX13: an rc1/rc2 file that cannot be read at start-up, nor when the app
# is opened: no prompt, the app starts, the file is as it was
fx_fresh; fx_tree; fx_hello Ann 1.0 "$FXRC1"
fx_bad_run fx13 "$FXOPEN,w2000,q" X7T_FREAD_FAIL=/hello.perms \
	X7FE_PERM_FORCE_ID=hello X7FE_FAKE_GAME="$BP_FAKE"
fx_perms hello fx13.perms
fx_ran fx13

# FX14: a current file of which only the start of the app= line comes: not
# another app's, the file and child mode's Allow entry stay
fx_fresh; fx_tree; fx_hello Ann 1.0 "$FXOLD"
fx_pin "$PGROOT/fx14sec" 1
printf 'mode=allow\nallow_app=hello\n' >>"$PGROOT/fx14sec/security"
fx_bad_run fx14 "w600,q" X7T_FREAD_FAIL=/hello.perms X7T_FREAD_GOOD=20 \
	X7FE_SEC_DIR="$PGROOT/fx14sec"
fx_perms hello fx14.perms
grep -c '^allow_app=hello$' "$PGROOT/fx14sec/security" >"$LOG/fx14.rule"

# FX15: the same when app.conf stops short of its Author line, as the app is
# opened in child mode. Armed on the Apps tab: the Apps list's own read of
# app.conf (apps.c) is over and whole, so this is appperm.c's read alone,
# whatever apps.c makes of a short read. "perm unread" is the proof that the
# grant's reader met the failure: without that line the test tests nothing.
fx_fresh; fx_tree; fx_hello Ann 1.0 "$FXOLD"
printf 'Id=hello\nName=Hello\nEntry=run.sh\nAuthor=Ann\n' >"$PGROOT/share/apps/hello/app.conf"
fx_pin "$PGROOT/fx15sec" 1
printf 'mode=allow\nallow_app=hello\n' >>"$PGROOT/fx15sec/security"
fx_bad_run fx15 "R1,w600,$(fx_arm fx15),A,w2000,q" \
	X7T_FREAD_FAIL=/hello/app.conf X7T_FREAD_GOOD=33 \
	X7T_FAIL_AFTER="$OUT/fx15-arm.ppm" \
	X7FE_SEC_DIR="$PGROOT/fx15sec" X7FE_FAKE_GAME="$BP_FAKE"
fx_perms hello fx15.perms
grep -c '^allow_app=hello$' "$PGROOT/fx15sec/security" >"$LOG/fx15.rule"

# FX16: an rc1/rc2 file of exactly the 4096 bytes that are read gets its app=
# line; one byte more and it is not written over with its first part
fx_sized() { # <bytes>: hello's rc1/rc2 file, FXRC1 and comment lines
	python3 -I -c 'import sys
n, out = int(sys.argv[1]), b"storage.saves=rw\ndisplay=1\n"
while len(out) < n:
    k = min(80, n - len(out))
    out += b"#" * (k - 1) + b"\n"
sys.stdout.buffer.write(out)' "$1" >"$PGROOT/boot/x7game/apps/hello.perms"
}
for n in 4096 4097; do
	fx_fresh; fx_tree; fx_hello Ann 1.0 ''
	fx_sized $n
	cp "$PGROOT/boot/x7game/apps/hello.perms" "$LOG/fx16-$n.was"
	fx_run fx16-$n "w600,q"
	fx_perms hello fx16-$n.perms
done

# FX17: a switch on the Permissions page, and the read before its write
# fails, once: nothing is written, a toast says so, and the page - read again
# - shows the switch on, as the file has it
fx_fresh; fx_tree; fx_hello Ann 1.0 "$FXOLD"
cp "$PGROOT/boot/x7game/apps/hello.perms" "$LOG/fx17.want"
fx_bad_run fx17 "$(fx_perm_page ''),$(fx_arm fx17),A,w600,q" \
	X7T_FREAD_FAIL=/hello.perms X7T_FAIL_AFTER="$OUT/fx17-arm.ppm" \
	X7T_FAIL_TIMES=1
fx_perms hello fx17.perms

# FX18: full control taken back on that page (Rooter's, granted), the same
# failure: it stays granted, and the page says and shows so
fx_fresh; fx_tree
printf 'app=%s\nroot=1\nroot_author=%s\nroot_at=2026-03-04T10:11\nasked=1\n' \
	"$(fx_tag Rooter Ann)" "$(fx_fingerprint "$PGROOT/share/apps/rooter")" \
	>"$PGROOT/boot/x7game/apps/rooter.perms"
cp "$PGROOT/boot/x7game/apps/rooter.perms" "$LOG/fx18.want"
fx_bad_run fx18 "$(fx_perm_page 'D,D,'),D,w200,$(fx_arm fx18),A,w600,q" \
	X7T_FREAD_FAIL=/rooter.perms X7T_FAIL_AFTER="$OUT/fx18-arm.ppm" \
	X7T_FAIL_TIMES=1
fx_perms rooter fx18.perms

# FX19: full control granted there (no PIN: the confirm grants at once), and
# the file cannot be read from the confirm on: nothing is written
fx_fresh; fx_tree
printf 'app=%s\nasked=1\n' "$(fx_tag Rooter Ann)" >"$PGROOT/boot/x7game/apps/rooter.perms"
cp "$PGROOT/boot/x7game/apps/rooter.perms" "$LOG/fx19.want"
fx_bad_run fx19 "$(fx_perm_page 'D,D,'),D,w200,A,w300,$(fx_arm fx19),R,w200,A,w600,q" \
	X7T_FREAD_FAIL=/rooter.perms X7T_FAIL_AFTER="$OUT/fx19-arm.ppm"
fx_perms rooter fx19.perms

# FX20: the file is read but the write fails (a folder where its temporary
# file goes): the same toast, and the switch on again
fx_fresh; fx_tree; fx_hello Ann 1.0 "$FXOLD"
mkdir "$PGROOT/boot/x7game/apps/.hello.perms.tmp"
fx_run fx20 "$(fx_perm_page ''),A,w600,q"
fx_perms hello fx20.perms

# FX21: the file cannot be opened (fopen), or looked at (lstat), when the
# app is opened: as FX13
for how in FOPEN LSTAT; do
	fx_fresh; fx_tree; fx_hello Ann 1.0 "$FXRC1"
	fx_bad_run fx21$how "$FXOPEN,w2000,q" X7T_${how}_FAIL=/hello.perms \
		X7FE_PERM_FORCE_ID=hello X7FE_FAKE_GAME="$BP_FAKE"
	fx_perms hello fx21$how.perms
	fx_ran fx21$how
done

# FX22: a switch turned on in the prompt is written at once; Cancel, whose
# write fails, removes the file, and the next press asks again
fx_fresh; fx_tree
fx_bad_run fx22 "$FXOPEN,A,w300,$(fx_arm fx22),B,w300,q" \
	X7T_FOPEN_FAIL=/.stor.perms.tmp X7T_FAIL_AFTER="$OUT/fx22-arm.ppm" \
	X7FE_PERM_FORCE_ID=stor X7FE_FAKE_GAME="$BP_FAKE"
fx_perms stor fx22.perms
fx_run fx22again "$FXOPEN,w600,q" X7FE_PERM_FORCE_ID=stor

# FX23: the same, and the file cannot be removed either: it says so
fx_fresh; fx_tree
fx_bad_run fx23 "$FXOPEN,A,w300,$(fx_arm fx23),B,w300,q" \
	X7T_FOPEN_FAIL=/.stor.perms.tmp X7T_UNLINK_FAIL=/stor.perms \
	X7T_FAIL_AFTER="$OUT/fx23-arm.ppm" \
	X7FE_PERM_FORCE_ID=stor X7FE_FAKE_GAME="$BP_FAKE"
fx_perms stor fx23.perms

# FX24: full control granted in the prompt (without a PIN it asks twice),
# then that Cancel
fx_fresh; fx_tree
fx_bad_run fx24 "$FXOPEN,D,w200,A,w300,R,w200,A,w300,R,w200,A,w300,$(fx_arm fx24),B,w300,q" \
	X7T_FOPEN_FAIL=/.rooter.perms.tmp X7T_FAIL_AFTER="$OUT/fx24-arm.ppm" \
	X7FE_PERM_FORCE_ID=rooter X7FE_FAKE_GAME="$BP_FAKE"
fx_perms rooter fx24.perms

# FX25, FX26: on the Permissions page, full control taken back and granted,
# and the write fails (a folder where the temporary file goes)
fx_fresh; fx_tree
printf 'app=%s\nroot=1\nroot_author=%s\nroot_at=2026-03-04T10:11\nasked=1\n' \
	"$(fx_tag Rooter Ann)" "$(fx_fingerprint "$PGROOT/share/apps/rooter")" \
	>"$PGROOT/boot/x7game/apps/rooter.perms"
mkdir "$PGROOT/boot/x7game/apps/.rooter.perms.tmp"
fx_run fx25 "$(fx_perm_page 'D,D,'),D,w200,A,w600,q"
fx_perms rooter fx25.perms
fx_fresh; fx_tree
printf 'app=%s\nasked=1\n' "$(fx_tag Rooter Ann)" >"$PGROOT/boot/x7game/apps/rooter.perms"
mkdir "$PGROOT/boot/x7game/apps/.rooter.perms.tmp"
fx_run fx26 "$(fx_perm_page 'D,D,'),D,w200,A,w300,R,w200,A,w600,q"
fx_perms rooter fx26.perms

# FX27: the file cannot be read from a switch on and stays so: the page, read
# again, has no rows
fx_fresh; fx_tree; fx_hello Ann 1.0 "$FXOLD"
fx_bad_run fx27 "$(fx_perm_page ''),$(fx_arm fx27),A,w600,q" \
	X7T_FREAD_FAIL=/hello.perms X7T_FAIL_AFTER="$OUT/fx27-arm.ppm"
fx_perms hello fx27.perms

# FX28: another app's file is kept while child mode's Allow entry cannot be
# taken back (the card). A Cancel that cannot be written keeps it too, so
# that the entry still goes once the card takes writes again
fx_fresh; fx_tree; fx_hello Eve 1.0 "app=$(fx_tag Hello Ann)\nstorage.saves=rw\n"
cp "$PGROOT/boot/x7game/apps/hello.perms" "$LOG/fx28.want"
fx_pin "$PGROOT/fx28sec"
printf 'mode=allow\nallow_app=hello\n' >>"$PGROOT/fx28sec/security"
mkdir "$PGROOT/boot/x7game/apps/.hello.perms.tmp"
fx_bad_run fx28 "$FXOPEN,B,w300,q" X7T_FOPEN_FAIL=/security.tmp \
	X7FE_SEC_DIR="$PGROOT/fx28sec" X7FE_PERM_FORCE_ID=hello \
	X7FE_FAKE_GAME="$BP_FAKE"
fx_perms hello fx28.perms
grep -c '^allow_app=hello$' "$PGROOT/fx28sec/security" >"$LOG/fx28.rule"
rmdir "$PGROOT/boot/x7game/apps/.hello.perms.tmp"
fx_run fx28again "w600,q" X7FE_SEC_DIR="$PGROOT/fx28sec"
fx_perms hello fx28again.perms
grep -c '^allow_app=hello$' "$PGROOT/fx28sec/security" >"$LOG/fx28again.rule"

echo "== FX: the checks =="
fx_is() { # <label> <command...>
	local label=$1

	shift
	if "$@"; then
		echo "ok: $label"
	else
		echo "FAIL: $label"
		fail=1
	fi
}
fx_is "fx5: an updated app keeps its grants and is not asked" sh -c \
	"cmp -s '$LOG/fx5.perms' '$LOG/fx5.want' && grep -q 'perm gate hello answered' '$LOG/fx5.err'"
fx_is "fx6: another author's app gets no old grant and is asked" sh -c \
	"grep -q 'perm gate hello prompt' '$LOG/fx6.err' &&
	 [ \"\$(cat '$LOG/fx6.perms')\" = \"app=$(fx_tag Hello Eve)
asked=1\" ]"
fx_is "fx7: a file without app= keeps its grants and records the app" sh -c \
	"grep -q 'perm gate hello answered' '$LOG/fx7.err' &&
	 [ \"\$(cat '$LOG/fx7.perms')\" = \"app=$(fx_tag Hello Ann)
storage.saves=rw
display=1\" ]"
fx_is "fx8: child mode: the same app starts and stays allowed" \
	test "$(cat "$LOG/fx8Ann.ran") $(cat "$LOG/fx8Ann.rule")" = "1 1"
fx_is "fx8: child mode: another app does not inherit the allowance" \
	test "$(cat "$LOG/fx8Eve.ran") $(cat "$LOG/fx8Eve.rule")" = "0 0"
# fx1: the grant, its fingerprint and the untouched prompt app
fxroot=$(sed -n 's/^root_author=//p' "$LOG/fx1.rooter")
if grep -q '^root=1$' "$LOG/fx1.rooter" && [ -n "$fxroot" ] &&
   [ "$fxroot" = "$(cat "$LOG/fx1.fp")" ]; then
	echo "ok: fx1: the Settings grant lands on the page's app, with Rooter's own fingerprint"
else
	echo "FAIL: fx1: the Settings grant lands on the page's app, with Rooter's own fingerprint"
	echo "  rooter.perms: $(cat "$LOG/fx1.rooter")"
	fail=1
fi
if grep -q '^asked=1$' "$LOG/fx1.hello" &&
   ! grep -q '^root=1$' "$LOG/fx1.hello"; then
	echo "ok: fx1: the prompt's app keeps its own grant, no root"
else
	echo "FAIL: fx1: the prompt's app keeps its own grant, no root"
	echo "  hello.perms: $(cat "$LOG/fx1.hello")"
	fail=1
fi
# fx2: the wheel, the grant and the single pop
if grep -q '^root=1$' "$LOG/fx2.rooter" &&
   grep -q 'x7fe: pinpick lock confirm' "$LOG/fx2.err" &&
   grep -q 'x7fe: perm root rooter ok=1' "$LOG/fx2.err"; then
	echo "ok: fx2: the PIN wheel opens from Settings and a correct PIN grants"
else
	echo "FAIL: fx2: the PIN wheel opens from Settings and a correct PIN grants"
	echo "  rooter.perms: $(cat "$LOG/fx2.rooter")"
	grep 'x7fe: pinpick\|x7fe: perm root' "$LOG/fx2.err" | head -5
	fail=1
fi
# the pop count after the lock: the app's page opens once more on B,
# the Apps list's rows never rebuild below it
fxp=$(sed -n '/pinpick lock over/,$p' "$LOG/fx2.err" |
	grep -c 'x7fe: app-head: name=Rooter')
fxa=$(sed -n '/pinpick lock over/,$p' "$LOG/fx2.err" |
	grep -c 'x7fe: apps-page:')
if [ "$fxp" = 1 ] && [ "$fxa" = 0 ]; then
	echo "ok: fx2: the page came back with one pop (B reopens the app's page once, the Apps list is never rebuilt)"
else
	echo "FAIL: fx2: the page came back with one pop (B reopens the app's page once, the Apps list is never rebuilt)"
	echo "  app-page builds: $fxp, apps-list row lines: $fxa"
	fail=1
fi
# fx3: the answer is recorded and the prompt does not repeat
if [ "$(grep -v '^app=' "$LOG/fx3.perms")" = "asked=1" ] &&
   grep -q 'x7fe: perm write netapp' "$LOG/fx3.err"; then
	echo "ok: fx3: Allow with no toggle writes asked=1"
else
	echo "FAIL: fx3: Allow with no toggle writes asked=1"
	echo "  netapp.perms: $(cat "$LOG/fx3.perms")"
	fail=1
fi
if grep -q 'x7fe: perm gate netapp answered' "$LOG/fx3again.err" &&
   ! grep -q 'x7fe: perm gate netapp prompt' "$LOG/fx3again.err"; then
	echo "ok: fx3: the second launch is answered, no prompt again"
else
	echo "FAIL: fx3: the second launch is answered, no prompt again"
	grep 'x7fe: perm gate netapp' "$LOG/fx3again.err" | head -5
	fail=1
fi
# fx4: Cancel restores the grant the prompt opened with
if [ "$(grep -v '^app=' "$LOG/fx4.perms")" = "asked=1" ]; then
	echo "ok: fx4: Cancel after a toggle leaves the grant the prompt opened with"
else
	echo "FAIL: fx4: Cancel after a toggle leaves the grant the prompt opened with"
	echo "  stor.perms: $(cat "$LOG/fx4.perms")"
	fail=1
fi
if grep -q '^root=refused$' "$LOG/fx4root.perms" &&
   grep -q '^asked=1$' "$LOG/fx4root.perms"; then
	echo "ok: fx4: Cancel on a Root=ask app's prompt keeps the refusal"
else
	echo "FAIL: fx4: Cancel on a Root=ask app's prompt keeps the refusal"
	echo "  rooter.perms: $(cat "$LOG/fx4root.perms")"
	fail=1
fi
for m in block allow; do
	fx_is "fx9: $m mode: another app loses the Allow entry, the block stays" \
		test "$(cat "$LOG/fx9$m.rules") $(cat "$LOG/fx9$m.perms")" = "block_app=hello none"
done
fx_is "fx10: a failed save keeps the grant file and the entry" sh -c \
	"cmp -s '$LOG/fx10.perms' '$LOG/fx10.want' && grep -qx allow_app=hello '$LOG/fx10.rules'"
fx_is "fx11: start-up adds app= to an rc1/rc2 file, and writes nothing else" sh -c \
	"[ \"\$(cat '$LOG/fx11.hello')\" = \"app=$(fx_tag Hello Ann)
storage.saves=rw
display=1\" ] && [ \"\$(cat '$LOG/fx11.stor')\" = none ] &&
	 grep -q 'perm write hello' '$LOG/fx11.err' &&
	 ! grep -q 'perm write netapp' '$LOG/fx11.err'"
fx_is "fx12: a safe start writes no grant file at start-up" sh -c \
	"[ \"\$(cat '$LOG/fx12.perms')\" = 'storage.saves=rw
display=1' ]"
printf '%b' "$FXOLD" >"$LOG/fx12.want"
fx_is "fx12: ...nor removes another app's, or its Allow entry" sh -c \
	"cmp -s '$LOG/fx12quiet.perms' '$LOG/fx12.want' && [ \"\$(cat '$LOG/fx12quiet.rule')\" = 1 ]"
fx_is "fx12: ...and opening it in child mode is still refused" \
	test "$(cat "$LOG/fx12open.ran") $(cat "$LOG/fx12open.rule")" = "0 0"
fx_is "fx13: an unreadable rc1/rc2 file is not rewritten" sh -c \
	"grep -q 'x7t: fread fails' '$LOG/fx13.err' &&
	 [ \"\$(cat '$LOG/fx13.perms')\" = 'storage.saves=rw
display=1' ]"
fx_is "fx13: ...no prompt over it, and the app starts" sh -c \
	"grep -q 'perm gate hello unread' '$LOG/fx13.err' &&
	 ! grep -q 'perm gate hello prompt' '$LOG/fx13.err' &&
	 [ \"\$(cat '$LOG/fx13.ran')\" = 1 ]"
printf '%b' "$FXOLD" >"$LOG/fx14.want"
fx_is "fx14: a partly read file is not another app's: it and the Allow entry stay" sh -c \
	"grep -q 'x7t: fread fails' '$LOG/fx14.err' &&
	 grep -q 'perm unread hello' '$LOG/fx14.err' &&
	 cmp -s '$LOG/fx14.perms' '$LOG/fx14.want' && [ \"\$(cat '$LOG/fx14.rule')\" = 1 ]"
fx_is "fx15: the grant's reader met the short app.conf (or this tests nothing)" sh -c \
	"grep -q 'x7t: fread fails: /hello/app.conf' '$LOG/fx15.err' &&
	 grep -q 'perm unread hello' '$LOG/fx15.err'"
fx_is "fx15: a partly read app.conf names no other owner: they stay" sh -c \
	"cmp -s '$LOG/fx15.perms' '$LOG/fx14.want' && [ \"\$(cat '$LOG/fx15.rule')\" = 1 ]"
fx_is "fx16: a file of exactly 4096 bytes is read whole and gets its app= line" sh -c \
	"[ \"\$(wc -c <'$LOG/fx16-4096.was')\" = 4096 ] &&
	 [ \"\$(cat '$LOG/fx16-4096.perms')\" = \"app=$(fx_tag Hello Ann)
storage.saves=rw
display=1\" ]"
fx_is "fx16: one of 4097 bytes is not rewritten from its first part" sh -c \
	"[ \"\$(wc -c <'$LOG/fx16-4097.was')\" = 4097 ] &&
	 cmp -s '$LOG/fx16-4097.perms' '$LOG/fx16-4097.was' &&
	 ! grep -q 'perm write hello' '$LOG/fx16-4097.err'"
fx_is "fx17: a switch is not written from a grant that could not be read" sh -c \
	"[ \"\$(grep -c 'x7t: fread fails' '$LOG/fx17.err')\" = 1 ] &&
	 ! grep -q 'perm write hello' '$LOG/fx17.err' &&
	 cmp -s '$LOG/fx17.perms' '$LOG/fx17.want'"
fx_is "fx17: ...a toast says it was not saved" \
	grep -qx 'x7fe: toast Could not save the setting' "$LOG/fx17.err"
fx_is "fx17: ...and the switch is on again, as the file has it" sh -c \
	"sed -n '/^x7fe: toast Could not save/,\$p' '$LOG/fx17.err' |
	 grep -m1 'perm row hello [0-9]* toggle ' | grep -q ' | 1 | [0-9]*\$'"
fx_is "fx18: full control is not taken back from a grant that could not be read" sh -c \
	"[ \"\$(grep -c 'x7t: fread fails' '$LOG/fx18.err')\" = 1 ] &&
	 ! grep -q 'perm write rooter' '$LOG/fx18.err' &&
	 cmp -s '$LOG/fx18.perms' '$LOG/fx18.want'"
fx_is "fx18: ...a toast says so, and its switch is on again" sh -c \
	"sed -n '/^x7fe: toast Could not save the setting\$/,\$p' '$LOG/fx18.err' |
	 grep -q 'perm row rooter [0-9]* toggle .* | 1 | [0-9]*\$'"
fx_is "fx19: full control is not granted over a file that could not be read" sh -c \
	"grep -q 'x7t: fread fails' '$LOG/fx19.err' &&
	 grep -q 'perm root rooter ok=1' '$LOG/fx19.err' &&
	 ! grep -q 'perm write rooter' '$LOG/fx19.err' &&
	 cmp -s '$LOG/fx19.perms' '$LOG/fx19.want'"
fx_is "fx19: ...and a toast says it was not saved" \
	grep -qx 'x7fe: toast Could not save the setting' "$LOG/fx19.err"
fx_is "fx20: a write that fails leaves the file, and a toast says so" sh -c \
	"grep -q 'perm write hello' '$LOG/fx20.err' &&
	 grep -qx 'x7fe: toast Could not save the setting' '$LOG/fx20.err' &&
	 cmp -s '$LOG/fx20.perms' '$LOG/fx17.want'"
fx_is "fx20: ...and the switch is on again" sh -c \
	"sed -n '/^x7fe: toast Could not save/,\$p' '$LOG/fx20.err' |
	 grep -m1 'perm row hello [0-9]* toggle ' | grep -q ' | 1 | [0-9]*\$'"
for how in FOPEN LSTAT; do
	call=$(echo $how | tr A-Z a-z)
	fx_is "fx21: $call fails: no rewrite, no prompt, the app starts" sh -c \
		"grep -q 'x7t: $call fails' '$LOG/fx21$how.err' &&
		 grep -q 'perm gate hello unread' '$LOG/fx21$how.err' &&
		 ! grep -q 'perm gate hello prompt' '$LOG/fx21$how.err' &&
		 [ \"\$(cat '$LOG/fx21$how.perms')\" = 'storage.saves=rw
display=1' ] && [ \"\$(cat '$LOG/fx21$how.ran')\" = 1 ]"
done
fx_is "fx22: a Cancel that cannot be written removes the grant file" sh -c \
	"grep -q 'x7t: fopen fails' '$LOG/fx22.err' &&
	 [ \"\$(cat '$LOG/fx22.perms')\" = none ] &&
	 ! grep -qx 'x7fe: toast Could not save the setting' '$LOG/fx22.err'"
fx_is "fx22: ...and the next press asks again" \
	grep -q 'perm gate stor prompt' "$LOG/fx22again.err"
fx_is "fx23: one that cannot be removed either says so" sh -c \
	"grep -q 'x7t: unlink fails' '$LOG/fx23.err' &&
	 grep -q '^storage.games=ro\$' '$LOG/fx23.perms' &&
	 grep -qx 'x7fe: toast Could not save the setting' '$LOG/fx23.err'"
fx_is "fx24: full control granted in that prompt does not survive it" sh -c \
	"grep -q 'perm root rooter ok=1' '$LOG/fx24.err' &&
	 grep -q 'x7t: fopen fails' '$LOG/fx24.err' &&
	 [ \"\$(cat '$LOG/fx24.perms')\" = none ]"
fx_is "fx25: a revoke whose write fails says so, full control still on" sh -c \
	"grep -q '^root=1\$' '$LOG/fx25.perms' &&
	 sed -n '/^x7fe: toast Could not save the setting\$/,\$p' '$LOG/fx25.err' |
	 grep -q 'perm row rooter [0-9]* toggle .* | 1 | [0-9]*\$'"
fx_is "fx26: a grant whose write fails says so, and grants nothing" sh -c \
	"grep -q 'perm root rooter ok=1' '$LOG/fx26.err' &&
	 ! grep -q '^root=1\$' '$LOG/fx26.perms' &&
	 grep -qx 'x7fe: toast Could not save the setting' '$LOG/fx26.err'"
fx_is "fx27: a read that keeps failing leaves the page with no rows" sh -c \
	"grep -q 'perm row hello [0-9]* toggle ' '$LOG/fx27.err' &&
	 sed -n '/^x7fe: toast Could not save the setting\$/,\$p' '$LOG/fx27.err' >'$LOG/fx27.after' &&
	 grep -q 'perm unread hello' '$LOG/fx27.after' &&
	 ! grep -q 'perm row hello' '$LOG/fx27.after'"
fx_is "fx28: a Cancel that cannot be written keeps another app's file and the entry" sh -c \
	"grep -q 'perm another app hello' '$LOG/fx28.err' &&
	 grep -q 'perm cancel hello' '$LOG/fx28.err' &&
	 cmp -s '$LOG/fx28.perms' '$LOG/fx28.want' && [ \"\$(cat '$LOG/fx28.rule')\" = 1 ]"
fx_is "fx28: ...and both go once the card takes writes again" sh -c \
	"[ \"\$(cat '$LOG/fx28again.perms')\" = none ] &&
	 [ \"\$(cat '$LOG/fx28again.rule')\" = 0 ]"
if [ -n "${FX_ALONE:-}" ]; then
	echo "== fix3_appperm: $([ "$fail" -eq 0 ] && echo PASS || echo FAIL) =="
	exit "$fail"
fi

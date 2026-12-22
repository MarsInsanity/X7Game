#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# run-tests - the built-image audit (tools/ci/image-audit.py). The audit
# is what keeps the classes the built-image review caught out of the
# releases (the FN-menu save crash of defect 0006 was only visible in
# the built binaries), so every one of its checks is tested here:
#
#   - a tiny fake rootfs of real ELF files (host compiler; readelf
#     parses any architecture) must pass, with and without an
#     .x7update, and with x7-bootpage (sourced, 0644, no shebang) and a
#     weak undefined symbol in it - both allowed;
#   - a rootfs doctored for exactly one check must fail, naming the
#     file and the defect: a missing NEEDED, an unresolved symbol, a
#     missing _IO_stdin_used, a wrong interpreter, a duplicate SONAME,
#     a missing core and an unused core, a non-executable script, a
#     missing shebang interpreter, an init script without a shebang,
#     and a rootfs without the systems table;
#   - .x7update fixtures (built the way mkupdate.py builds them): a
#     stale hash, a wrong X7U_ROOT_BYTES, a file missing from
#     SHA256SUMS, a ghost line in it, identical slot kernels, a wrong
#     X7U_FORMAT, a member escaping x7update/, a missing required
#     member or manifest key, and --squashfs being (not) the squashfs
#     the package carries, or not being there at all.
#
# and build-folder.sh: scripts/build.sh builds our own packages again in an
# output folder that has them already.
#
# X7TEST_KEEP=1 keeps the fixtures.
set -u
HT=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
REPO=$(cd "$HT/../.." && pwd)
AUDIT=$REPO/tools/ci/image-audit.py
. "$REPO/tests/lib/common.sh"
x7_work_init
W=$X7TEST_WORK/image
rm -rf "$W"
mkdir -p "$W"
fail=0

say() { printf '== %s\n' "$*"; }

python3 -B "$HT/mkfixtures.py" "$W/fixtures" || { echo "FAIL: the ELF fixtures"; exit 1; }
python3 -B "$HT/mkupdate_fixtures.py" "$W/updates" || { echo "FAIL: the update fixtures"; exit 1; }
GOOD=$W/fixtures/good
BAD=$W/fixtures/bad
U=$W/updates

expect_pass() {	# expect_pass <what> <rootfs> [audit args...]
	local what=$1 root=$2
	shift 2
	if python3 -B "$AUDIT" "$root" "$@" >"$W/out.log" 2>&1; then
		echo "ok: $what"
	else
		echo "FAIL: $what: the audit failed:"; cat "$W/out.log"; fail=1
	fi
}

expect_fail() {	# expect_fail <what> <rootfs> <grep> [audit args...]
	local what=$1 root=$2 want=$3
	shift 3
	if python3 -B "$AUDIT" "$root" "$@" >"$W/out.log" 2>&1; then
		echo "FAIL: $what: exit 0, wanted a failure about \"$want\""
		fail=1
	elif grep -q -- "$want" "$W/out.log"; then
		echo "ok: $what"
	else
		echo "FAIL: $what: no \"$want\" in:"; cat "$W/out.log"; fail=1
	fi
}

# --- the good rootfs passes, alone and with its update
say "the good rootfs"
expect_pass "the good rootfs alone" "$GOOD"
expect_pass "the good rootfs with its update" "$GOOD" \
	--update "$U/update-good.x7update"
expect_pass "the update's squashfs is the audited one" "$GOOD" \
	--update "$U/update-good.x7update" --squashfs "$U/squashfs-embedded"
# a missing readelf is an error of its own (exit 2), never a silent pass
if python3 -B "$AUDIT" "$GOOD" --readelf /nonexistent >"$W/out.log" 2>&1; then
	echo "FAIL: --readelf /nonexistent passed"; fail=1
elif ! grep -q "no readelf" "$W/out.log"; then
	echo "FAIL: the no-readelf message:"; cat "$W/out.log"; fail=1
else
	echo "ok: a missing readelf is reported"
fi
# likewise a --squashfs path that is not there (exit 2): the comparison
# must not be skipped silently
if python3 -B "$AUDIT" "$GOOD" --update "$U/update-good.x7update" \
		--squashfs "$W/squashfs-absent" >"$W/out.log" 2>&1; then
	echo "FAIL: a --squashfs path that does not exist passed"; fail=1
elif ! grep -q "no squashfs" "$W/out.log"; then
	echo "FAIL: the no-squashfs message:"; cat "$W/out.log"; fail=1
else
	echo "ok: a missing --squashfs is reported"
fi
if python3 -B "$AUDIT" "$GOOD" --squashfs "$U/squashfs-embedded" \
		>"$W/out.log" 2>&1; then
	echo "FAIL: --squashfs without --update passed (nothing to compare with)"; fail=1
elif ! grep -q "give --update too" "$W/out.log"; then
	echo "FAIL: the --squashfs-without-update message:"; cat "$W/out.log"; fail=1
else
	echo "ok: --squashfs without --update is reported"
fi

# --- one defect at a time: a fresh copy of good/, then the bad file in
say "one defect per check"
doctor() {	# a fresh copy of good/ in $W/doctor
	rm -rf "$W/doctor"
	cp -a "$GOOD" "$W/doctor"
}

# 1. NEEDED not in the rootfs
doctor; cp -a "$BAD/usr/bin/app-needed" "$W/doctor/usr/bin/"
expect_fail "a missing NEEDED library" "$W/doctor" \
	"usr/bin/app-needed: NEEDED libgone.so is not in the rootfs"

# 2. an undefined symbol no library of the closure provides
doctor; cp -a "$BAD/usr/bin/app-sym" "$W/doctor/usr/bin/"
expect_fail "an unresolved symbol" "$W/doctor" \
	"usr/bin/app-sym: undefined foo3@FOO_1"
# (the weak one of the good rootfs is not reported: it passes above)
# and one whose library is there but lacks the version asked for
doctor; cp -a "$BAD/usr/bin/app-sym" "$W/doctor/usr/bin/"
expect_fail "an unresolved symbol names the closure" "$W/doctor" \
	"NEEDED closure libfoo.so"

# 3. the 0006 defect: no _IO_stdin_used in a program linked against libc
doctor; cp -a "$BAD/usr/bin/app-strio" "$W/doctor/usr/bin/"
expect_fail "no _IO_stdin_used" "$W/doctor" \
	"usr/bin/app-strio: program linked against libc.so.6 does not define _IO_stdin_used"

# 4. the interpreter
doctor; cp -a "$BAD/usr/bin/app-interp" "$W/doctor/usr/bin/"
expect_fail "a wrong interpreter" "$W/doctor" \
	"usr/bin/app-interp: interpreter /lib/ld.so.9 is not /lib/ld.so.1"
doctor; rm "$W/doctor/lib/ld.so.1"
expect_fail "a missing interpreter file" "$W/doctor" \
	"usr/bin/app-ok: interpreter /lib/ld.so.1 is not /lib/ld.so.1 or does not exist"

# 5. a SONAME shipped twice
doctor; cp -a "$BAD/lib/dupsoname.so" "$W/doctor/lib/"
expect_fail "a duplicate SONAME" "$W/doctor" \
	"SONAME libc.so.6 is also claimed by lib/dupsoname.so"

# 6. the core/system tables
doctor; rm "$W/doctor/usr/lib/libretro/test_libretro.so"
expect_fail "a core systems.txt names but the rootfs lacks" "$W/doctor" \
	"emulator test is not installed (no usr/lib/libretro/test_libretro.so)"
doctor; cp "$W/doctor/usr/lib/libretro/test_libretro.so" \
	"$W/doctor/usr/lib/libretro/extra_libretro.so"
expect_fail "a shipped core no system uses" "$W/doctor" \
	"usr/lib/libretro/extra_libretro.so is shipped but no system of systems.txt uses it"
doctor; rm "$W/doctor/usr/share/x7game/systems.txt"
expect_fail "a rootfs without the systems table" "$W/doctor" \
	"usr/share/x7game/systems.txt is not in the rootfs"
doctor; printf 'bad-onion\t\tmadeup=wrong\n' >>"$W/doctor/usr/share/x7game/ports.txt"
expect_fail "an unknown ports.txt setting" "$W/doctor" "unknown setting madeup="

# 7. the scripts
doctor; cp -a "$BAD/usr/bin/script-noexec" "$W/doctor/usr/bin/"
expect_fail "a script left not executable" "$W/doctor" \
	"usr/bin/script-noexec: script is not executable (mode 0o644)"
doctor; cp -a "$BAD/usr/bin/script-noenv" "$W/doctor/usr/bin/"
expect_fail "a shebang interpreter not shipped" "$W/doctor" \
	"usr/bin/script-noenv: shebang /bin/shx is not in the rootfs"
doctor; cp -a "$BAD/etc/init.d/S99noshebang" "$W/doctor/etc/init.d/"
expect_fail "an init script without a shebang" "$W/doctor" \
	"etc/init.d/S99noshebang: init script has no shebang"
# (x7-bootpage, sourced only and 0644, is allowed: the good rootfs passes)

# --- the update package itself
say "the .x7update checks"
expect_fail "a stale hash in SHA256SUMS" "$GOOD" \
	"SHA256SUMS says [0-9a-f]*..., file hashes" --update "$U/update-hash.x7update"
expect_fail "X7U_ROOT_BYTES not the squashfs size" "$GOOD" \
	"X7U_ROOT_BYTES is 99, the squashfs is 36" --update "$U/update-rootbytes.x7update"
expect_fail "a file with no SHA256SUMS line" "$GOOD" \
	"x7update/SHA256SUMS: no line for boot/VERSION.txt" --update "$U/update-nosums.x7update"
expect_fail "a ghost line in SHA256SUMS" "$GOOD" \
	"SHA256SUMS: hashes boot/ghost.bin, which the package does not contain" \
	--update "$U/update-ghost.x7update"
expect_fail "identical slot kernels" "$GOOD" \
	"kernel-a and kernel-b are identical" --update "$U/update-kernels.x7update"
expect_fail "a wrong X7U_FORMAT" "$GOOD" \
	"X7U_FORMAT is '2', not 1" --update "$U/update-format.x7update"
expect_fail "a member escaping x7update/" "$GOOD" \
	"unsafe member x7update/../evil" --update "$U/update-unsafe.x7update"
expect_fail "--squashfs not the squashfs shipped" "$GOOD" \
	"is not the squashfs the update carries" \
	--update "$U/update-squash.x7update" --squashfs "$U/squashfs-other"
# the package's own contract (the required members and manifest keys): a
# package missing one fails, rather than skips the check that needs it
expect_fail "a manifest without X7U_ROOT_BYTES" "$GOOD" \
	"no X7U_ROOT_BYTES" --update "$U/update-norootbytes.x7update"
expect_fail "a package without the slot-B kernel" "$GOOD" \
	"no boot/kernel-b.uImage in the package" --update "$U/update-nokernel.x7update"
expect_fail "a package without the embedded squashfs" "$GOOD" \
	"no root/rootfs.squashfs in the package" --update "$U/update-nosquash.x7update"
expect_fail "a package without boot/avp.uImage" "$GOOD" \
	"no boot/avp.uImage in the package" --update "$U/update-noavp.x7update"
expect_fail "a SHA256SUMS path listed twice" "$GOOD" \
	"boot/kernel-a.uImage is listed twice" --update "$U/update-dup.x7update"
expect_fail "a SHA256SUMS path outside boot/ and root/" "$GOOD" \
	"etc/evil is not under boot/ or root/" --update "$U/update-badpath.x7update"

say "scripts/build.sh and an output folder used before"
bash "$HT/build-folder.sh" "$W/build-folder" || fail=1

echo
[ $fail = 0 ] && echo "ALL IMAGE AUDIT TESTS PASSED" || echo "SOME IMAGE AUDIT TESTS FAILED"
exit $fail

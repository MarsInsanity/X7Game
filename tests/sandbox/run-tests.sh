#!/bin/bash
# The user-app path: x7-sandbox's builds, the scripts' syntax, x7-launch
# --userapp's manifest and grant handling (dry runs: a stub stands in for
# x7-sandbox and records what it would get), then root-tests.sh, which
# starts the real box and proves each refusal. That part needs root: it is
# run directly when this runs as root, through "sudo -n" when that works
# without a password, and skipped (said so) if not.
set -u
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
SRC=$REPO/br2-external/package/x7-sandbox/src/x7-sandbox.c
LAUNCH=$REPO/br2-external/board/r36sx/overlay/usr/bin/x7-launch
DATA=$REPO/br2-external/board/r36sx/overlay/etc/init.d/S05x7data
GAMES=$REPO/br2-external/board/r36sx/overlay/etc/init.d/S90x7games
# x7_work_init, X7_BUSYBOX, have_mips, x7_skip
. "$REPO/tests/lib/common.sh"
x7_work_init
WORK=$X7TEST_WORK/sandbox
rc=0
pass=0
failn=0

rm -rf "$WORK"
mkdir -p "$WORK"

ok() { pass=$((pass + 1)); echo "ok   $*"; }
bad() { failn=$((failn + 1)); rc=1; echo "FAIL $*"; }

# --- builds: no warning at all, on the host and for the console ----------
echo "== host build -Wall -Wextra =="
if gcc -std=gnu11 -Wall -Wextra -O2 -o "$WORK/x7-sandbox" "$SRC" 2> "$WORK/host.err" &&
   ! [ -s "$WORK/host.err" ]; then
	ok "host build, no warnings"
else
	cat "$WORK/host.err"
	bad "host build"
fi
echo "== MIPS cross-compile -Wall -Wextra =="
if have_mips; then
	if mipsel-linux-gnu-gcc -std=gnu11 -Wall -Wextra -O2 -mips32r2 \
		-o "$WORK/x7-sandbox-mips" "$SRC" 2> "$WORK/mips.err" &&
	   ! [ -s "$WORK/mips.err" ]; then
		ok "mipsel build, no warnings"
	else
		cat "$WORK/mips.err"
		bad "mipsel build"
	fi
else
	x7_skip "the MIPS build - no mipsel-linux-gnu-gcc"
fi

# --- the scripts parse in every shell the console or a PC may use --------
echo "== sh -n =="
for f in "$LAUNCH" "$DATA" "$GAMES"; do
	for sh in sh dash busybox; do
		case $sh in
		busybox) [ -n "$X7_BUSYBOX" ] || continue
			 cmd=("$X7_BUSYBOX" sh -n) ;;
		*) command -v $sh > /dev/null || continue
		   cmd=("$sh" -n) ;;
		esac
		label="$sh -n"
		[ $sh = busybox ] && label="busybox sh -n"
		if "${cmd[@]}" "$f"; then
			ok "$label $(basename "$f")"
		else
			bad "$label $(basename "$f")"
		fi
	done
done
[ -n "$X7_BUSYBOX" ] ||
	x7_skip "BusyBox sh -n: none here (set X7_BUSYBOX); dash is the stand-in for BusyBox ash"

# --- the boot path: only the mount options changed ------------------------
echo "== S05x7data mount options =="
if grep -q 'mount -t exfat -o rw,noatime,iocharset=utf8,gid=1000,dmask=0007,fmask=0007 "$PART" "$MNT" 2>/dev/null' "$DATA" &&
   grep -q 'mount -t vfat -o rw,noatime,utf8,gid=1000,umask=0007,flush "$PART" "$MNT" 2>/dev/null' "$DATA"; then
	ok "S05x7data mounts X7DATA root:apps, group-writable"
else
	bad "S05x7data mount lines"
fi
for d in apps appdata; do
	if grep -qx "$d" "$REPO/br2-external/board/r36sx/overlay/usr/share/x7game/data-folders.txt"; then
		ok "data-folders.txt has $d"
	else
		bad "data-folders.txt lacks $d"
	fi
done

# --- x7-launch --userapp: dry runs ----------------------------------------
echo "== x7-launch --userapp (dry runs) =="
T=$WORK/launch
mkdir -p "$T/bin" "$T/run" "$T/boot/x7game/apps" "$T/share/apps" \
	"$T/share/appdata" "$T/share/system/logs" "$T/usrshare/x7game/apps"
echo "X7_VERSION=1.4.0" > "$T/release"
: > "$T/usrshare/x7game/apps/retroarch.app"
# the real script with its paths moved under $T (/usr/share first, so the
# /share rule does not catch it)
sed -e "s|/usr/share/|@USRSHARE@|g" \
	-e "s|/share|$T/share|g" \
	-e "s|@USRSHARE@|$T/usrshare/|g" \
	-e "s|/run/|$T/run/|g" \
	-e "s|^UA_BOOT=.*|UA_BOOT=$T/boot/x7game|" \
	-e "s|^SANDBOX=.*|SANDBOX=$T/bin/stub-sandbox|" \
	-e "s|^RELEASE=.*|RELEASE=$T/release|" \
	"$LAUNCH" > "$T/x7-launch"
for v in UA_BOOT SANDBOX RELEASE; do
	grep -q "^$v=$T" "$T/x7-launch" || bad "could not move $v in the test copy"
done
cat > "$T/bin/stub-sandbox" <<EOF
#!/bin/sh
for a in "\$@"; do printf '%s\n' "\$a"; done > "$T/args"
env > "$T/env"
exit 0
EOF
printf '#!/bin/sh\nexit 0\n' > "$T/bin/mountpoint"
printf '#!/bin/sh\nexit 1\n' > "$T/bin/pidof"
chmod +x "$T/bin/stub-sandbox" "$T/bin/mountpoint" "$T/bin/pidof"
LOGF=$T/share/system/logs/last-game.log

# one app: <id> then the manifest text on stdin
mkapp() {
	rm -rf "$T/share/apps/$1"
	mkdir -p "$T/share/apps/$1"
	cat > "$T/share/apps/$1/app.conf"
	printf '#!/bin/sh\necho hi\n' > "$T/share/apps/$1/run.sh"
}
# run it: launch <id> [env...]; sets lrc
launch() {
	local id=$1
	shift
	rm -f "$T/args" "$T/env"
	env -i PATH="$T/bin:$T/bb:/usr/bin:/bin" "$@" $LSH "$T/x7-launch" --userapp "$id" \
		> "$T/out" 2>&1
	lrc=$?
}
args_are() {	# <expected, one per line; the look (--theme, --lang) aside>
	if [ -f "$T/args" ] && [ "$(no_look < "$T/args")" = "$1" ]; then
		return 0
	fi
	echo "--- got:"; cat "$T/args" 2>/dev/null; echo "--- want:"; echo "$1"
	return 1
}
no_look() { awk 'skip { skip = 0; next } /^--(theme|lang)$/ { skip = 1; next } { print }'; }
look_is() {	# <theme> <lang>: what x7-sandbox was given
	local got
	got=$(awk 'w { print; w = 0 } /^--(theme|lang)$/ { w = 1 }' "$T/args" 2>/dev/null | tr '\n' ' ')
	[ "$got" = "$1 $2 " ] || { echo "look: got '$got', want '$1 $2 '"; return 1; }
}
refused() {	# <id> <what the log must say> <name>
	launch "$1"
	if [ "$lrc" = 3 ] && ! [ -f "$T/args" ] && grep -q -- "$2" "$LOGF"; then
		ok "$3"
	else
		echo "rc=$lrc"; cat "$T/out"; cat "$LOGF" 2>/dev/null
		bad "$3"
	fi
}

# A running user app as x7-launch and S90x7games see it: a process whose
# command line starts with .../x7-sandbox. Built here, not a copy of the
# system's sleep: a multi-call coreutils (uutils) picks its program from
# the name it is started as, and refuses this one.
cat > "$T/standin.c" <<'EOF'
/* sleeps argv[1] seconds (30 without one), under any name */
#include <stdlib.h>
#include <unistd.h>

int main(int argc, char **argv)
{
	unsigned int left = argc > 1 ? (unsigned int)atoi(argv[1]) : 30;

	while (left)
		left = sleep(left);
	return 0;
}
EOF
if ! gcc -std=gnu11 -Wall -Wextra -O2 -o "$T/x7-sandbox" "$T/standin.c"; then
	bad "could not build the running-app stand-in"
fi

# every awk at hand: the console's is BusyBox's, so nothing GNU-only
dry_runs() {
mkapp hello <<'EOF'
# a plain app
Id=hello
Name=Hello
Entry=run.sh
Version=1.0
EOF
launch hello
if [ "$lrc" = 0 ] && args_are "--
hello
run.sh"; then
	ok "a plain app gets the box and nothing else"
else
	bad "a plain app"
fi
grep -q "X7 Game: user app hello" "$LOGF" && ok "the log names the user app" ||
	bad "the log's first line"
[ "$(cat "$T/run/x7-emu.app" 2>/dev/null)" = hello ] &&
	ok "/run/x7-emu.app holds the id" || bad "/run/x7-emu.app"
[ -s "$T/run/x7-app.pid" ] && ok "/run/x7-app.pid written" || bad "/run/x7-app.pid"
[ -p "$T/run/x7-emu.cmd" ] && ok "the command FIFO is made as for games" ||
	bad "the command FIFO"

printf 'Id=crlf\r\nName=CRLF\r\nEntry=run.sh\r\n' | mkapp crlf
launch crlf
[ "$lrc" = 0 ] && args_are "--
crlf
run.sh" && ok "CRLF manifest" || bad "CRLF manifest"

# hostile manifests
mkapp other <<'EOF'
Id=hello
Name=X
Entry=run.sh
EOF
refused other "Id is not the folder name" "Id must be the folder name"
printf 'Id=noname\nEntry=run.sh\n' | mkapp noname
refused noname "Name missing" "Name is required"
printf 'Id=longname\nName=%s\nEntry=run.sh\n' "$(printf 'x%.0s' $(seq 65))" | mkapp longname
refused longname "Name missing or longer" "Name over 64 bytes"
for e in /bin/sh ../hello/run.sh run/../../x "-rf" "a//b" "./run.sh" "run sh" \
	'run.sh;id' '$(id)' "$(printf 'x%.0s' $(seq 121))"; do
	printf 'Id=badentry\nName=B\nEntry=%s\n' "$e" | mkapp badentry
	refused badentry "Entry missing or not" "Entry refused: ${e:0:20}"
done
printf 'Id=noentry\nName=N\n' | mkapp noentry
refused noentry "Entry missing" "Entry is required"
printf 'Id=args5\nName=A\nEntry=run.sh\nArgs=1 2 3 4 5\n' | mkapp args5
refused args5 "more than 4 Args" "five Args refused"
printf 'Id=ctl\nName=A\033[2J\nEntry=run.sh\n' | mkapp ctl
refused ctl "control character" "an escape character refused"
printf 'Id=nul\nName=A\nEntry=run.sh\nAuthor=a\000b\n' | mkapp nul
refused nul "NUL byte" "a NUL byte refused"
{ printf 'Id=big\nName=B\nEntry=run.sh\n'; for i in $(seq 900); do echo "# padding $i"; done; } | mkapp big
refused big "larger than 8 KiB" "a manifest over 8 KiB refused"
printf 'Id=longkey\nName=B\nEntry=run.sh\n%s=1\n' "$(printf 'K%.0s' $(seq 33))" | mkapp longkey
refused longkey "longer than 32 bytes" "a key over 32 bytes refused"
printf 'Id=minv\nName=B\nEntry=run.sh\nMinVersion=1.10\n' | mkapp minv
refused minv "needs X7 Game 1.10" "MinVersion newer than the image refused"
printf 'Id=minv2\nName=B\nEntry=run.sh\nMinVersion=1.4\n' | mkapp minv2
launch minv2
[ "$lrc" = 0 ] && ok "MinVersion older than the image runs" || bad "MinVersion older"
printf 'Id=minv3\nName=B\nEntry=run.sh\nMinVersion=latest\n' | mkapp minv3
refused minv3 "MinVersion is not a version" "a malformed MinVersion refused"
printf 'Id=retroarch\nName=R\nEntry=run.sh\n' | mkapp retroarch
refused retroarch "built-in" "a built-in's id refused"

# links on the card
mkdir -p "$T/share/apps/real"
printf 'Id=real\nName=R\nEntry=run.sh\n' > "$T/share/apps/real/app.conf"
ln -sfn real "$T/share/apps/linked"
refused linked "no " "an app folder that is a link refused"
mkdir -p "$T/share/apps/conflink"
printf 'Id=conflink\nName=R\nEntry=run.sh\n' > "$T/share/apps/conflink/real.conf"
ln -sf real.conf "$T/share/apps/conflink/app.conf"
refused conflink "no " "an app.conf that is a link refused"
mkdir -p "$T/share/apps/nofile"
refused nofile "no " "a folder without app.conf refused"

# bad ids never reach anything (exit 2)
for id in Hello 1app .hidden "a..b" "a b" "a/b" "$(printf 'a%.0s' $(seq 32))" "" "app."; do
	launch "$id"
	if [ "$lrc" = 2 ] && ! [ -f "$T/args" ]; then
		ok "id refused: '${id:0:12}'"
	else
		bad "id refused: '$id' (rc $lrc)"
	fi
done

# injection: values are data, never code
mkapp inject <<'EOF'
Id=inject
Name=$(touch /tmp/x7sb-pwned1)`touch /tmp/x7sb-pwned2`
Entry=run.sh
Args=$(id) `id` ;id |id
Author=$(touch /tmp/x7sb-pwned3)
Version=1;touch /tmp/x7sb-pwned4
EOF
rm -f /tmp/x7sb-pwned*
launch inject
if [ "$lrc" = 0 ] && ! ls /tmp/x7sb-pwned* > /dev/null 2>&1 && args_are '--
inject
run.sh
$(id)
`id`
;id
|id' ; then
	ok "manifest values are never run (and Args pass literally)"
else
	bad "manifest injection"
fi
printf 'Id=glob\nName=G\nEntry=run.sh\nArgs=* ?\n' | mkapp glob
launch glob
[ "$lrc" = 0 ] && args_are '--
glob
run.sh
*
?' && ok "Args are not globbed" || bad "Args globbing"

# --- grants -----------------------------------------------------------
echo "== grants =="
mkapp perm <<'EOF'
Id=perm
Name=P
Entry=run.sh
Permissions=storage.games, storage.saves,display,input,network,background,storage.music,storage.system,root
Author=Ann
Version=2.0
EOF
rm -f "$T/boot/x7game/apps/perm.perms"
launch perm
[ "$lrc" = 0 ] && args_are "--
perm
run.sh" && ok "asked but not granted: nothing" || bad "no grants file"
cat > "$T/boot/x7game/apps/perm.perms" <<'EOF'
storage.games=ro
storage.saves=rw
storage.music=yes
storage.photos=rw
display=1
input=0
audio=1
settings=1
EOF
launch perm
[ "$lrc" = 0 ] && args_are "--area
games:ro
--area
saves:rw
--display
--
perm
run.sh" && ok "in effect = asked AND granted (bad values are no grant)" ||
	bad "grant intersection"
ln -sf perm.perms "$T/boot/x7game/apps/permlink.perms"
printf 'Id=permlink\nName=P\nEntry=run.sh\nPermissions=display\n' | mkapp permlink
refused permlink "is a link" "a grants file that is a link refused"

# root: the fingerprint as docs/APP-PLATFORM.md 2.7 defines it (the last
# line: the digest of the whole app folder, as x7-launch's ua_folder_sum)
fp() {	# <id> <author> <entry> <version> <args> <app folder>
	local list
	list=$(cd "$6" && find . -type f | LC_ALL=C sort | while IFS= read -r f; do
		printf '%s  %s  %s\n' "$(sha256sum < "$f" | cut -d' ' -f1)" \
			"$(wc -c < "$f" | tr -d ' ')" "${f#./}"
	done)
	printf '%s\n%s\n%s\n%s\n%s\n%s\n' "$1" "$2" "$3" "$4" "$5" \
		"$(printf '%s\n' "$list" | sha256sum | cut -d' ' -f1)" | sha256sum | cut -d' ' -f1
}
mkapp rooty <<'EOF'
Id=rooty
Name=R
Entry=run.sh
Args=-v   --fast
Root=ask
Permissions=storage.games
Author=Ann
Version=2.0
EOF
printf 'root=1\nroot_author=%s\nstorage.games=rw\n' \
	"$(fp rooty Ann run.sh 2.0 '-v --fast' "$T/share/apps/rooty")" \
	> "$T/boot/x7game/apps/rooty.perms"
launch rooty
[ "$lrc" = 0 ] && args_are "--area
games:rw
--root
--
rooty
run.sh
-v
--fast" && ok "a valid root grant passes --root" || bad "root grant"
launch rooty X7_SAVE_PROFILE=child
[ "$lrc" = 0 ] && args_are "--area
games:rw
--saves-profile
child
--
rooty
run.sh
-v
--fast" && grep -q "not in child mode" "$LOGF" &&
	ok "child mode (save profile): root is inert, saves profile passed" ||
	bad "root in child mode (profile)"
launch rooty X7_SAVE_PROFILE='bad word!'
[ "$lrc" = 0 ] && ! grep -qx -- --root "$T/args" &&
	ok "an invalid save profile still counts as child mode for root" ||
	bad "root with a bad profile"
printf 'version=1\nchild=1\nmode=block\n' > "$T/boot/x7game/security"
launch rooty
[ "$lrc" = 0 ] && ! grep -qx -- --root "$T/args" &&
	ok "child mode (security file): root is inert" || bad "root in child mode (file)"
printf 'version=1\nchild=0\n' > "$T/boot/x7game/security"
launch rooty
grep -qx -- --root "$T/args" && ok "child=0: root again" || bad "child=0"
printf 'child=1\nchild=0x\n' > "$T/boot/x7game/security"
launch rooty
! grep -qx -- --root "$T/args" && ok "child= unparseable: no root" ||
	bad "child= garbage"
if [ "$(id -u)" != 0 ]; then
	printf 'child=0\n' > "$T/boot/x7game/security"
	chmod 000 "$T/boot/x7game/security"
	launch rooty
	! grep -qx -- --root "$T/args" && ok "unreadable security file: no root" ||
		bad "unreadable security file"
	chmod 644 "$T/boot/x7game/security"
fi
rm -f "$T/boot/x7game/security"
sed -i 's/^Version=2.0/Version=2.1/' "$T/share/apps/rooty/app.conf"
launch rooty
! grep -qx -- --root "$T/args" && grep -q "another version" "$LOGF" &&
	ok "an update (new Version) drops root" || bad "root after an update"
sed -i 's/^Version=2.1/Version=2.0/; s/^Author=Ann/Author=Bob/' "$T/share/apps/rooty/app.conf"
launch rooty
! grep -qx -- --root "$T/args" && ok "another Author drops root" || bad "root, Author"
sed -i 's/^Author=Bob/Author=Ann/; s/^Args=.*/Args=-v --slow/' "$T/share/apps/rooty/app.conf"
launch rooty
! grep -qx -- --root "$T/args" && ok "other Args drop root" || bad "root, Args"
# (app.conf is one of the hashed files now: back byte for byte, three spaces)
sed -i 's/^Args=.*/Args=-v   --fast/' "$T/share/apps/rooty/app.conf"
launch rooty
grep -qx -- --root "$T/args" && ok "back as granted: root again" || bad "root, restored"
echo '# changed' >> "$T/share/apps/rooty/run.sh"
launch rooty
! grep -qx -- --root "$T/args" && ok "a changed entry file drops root" ||
	bad "root, entry file"
sed -i '$d' "$T/share/apps/rooty/run.sh"
sed -i 's/^Root=ask/Root=yes/' "$T/share/apps/rooty/app.conf"
launch rooty
! grep -qx -- --root "$T/args" && ok "root only when the manifest says Root=ask" ||
	bad "root without Root=ask"

# the look: x7-settings.cfg when readable, else the boot copies
CFG=$T/share/system/x7-settings.cfg
look() {	# <name> <theme> <lang>
	launch hello
	[ "$lrc" = 0 ] && look_is "$2" "$3" && ok "look: $1" || bad "look: $1"
}
rm -f "$CFG" "$T/boot/x7game/theme" "$T/boot/x7game/language"
look "nothing anywhere: light, en" light en
printf 'dark\n' > "$T/boot/x7game/theme"
printf 'ja \r\n' > "$T/boot/x7game/language"
look "no settings file: the boot copies" dark ja
printf 'Dark\n' > "$T/boot/x7game/theme"
printf ' ru\n' > "$T/boot/x7game/language"
look "boot copies not exactly a value: defaults" light en
printf 'dark \r\n\n\t' > "$T/boot/x7game/theme"
printf 'pt-BR\t\r\n\n' > "$T/boot/x7game/language"
look "boot copies: blanks, CR and LF at the end dropped" dark pt-BR
printf 'dark\nlight\n' > "$T/boot/x7game/theme"
printf 'de\nfr\n' > "$T/boot/x7game/language"
look "boot copies: more after a line break is not the value" light en
printf 'darkxxxxxxxxxxxxxxxxxxx\n' > "$T/boot/x7game/theme"
look "boot copies: only the first 15 bytes are read" light en
printf 'dark\n' > "$T/boot/x7game/theme"
printf 'ja\n' > "$T/boot/x7game/language"
{ printf 'theme=light\nlanguage=de\n'; head -c 1048577 /dev/zero | tr '\0' '#'; } > "$CFG"
look "a settings file over 1 MiB: the boot copies" dark ja
printf 'dark\n' > "$T/boot/x7game/theme"
printf 'ja\n' > "$T/boot/x7game/language"
printf '# x\nwifi=0\n' > "$CFG"
look "a settings file without the keys wins: light, en" light en
printf 'theme=light\n ; language=ru\n  theme = dark \r\nlanguage=de\nlanguage =  pt-BR\t\r\n' > "$CFG"
look "settings: last one wins, blanks and CR trimmed" dark pt-BR
printf 'theme=$(id)\nlanguage=pt-BR;id\n' > "$CFG"
look "settings: unknown values are the defaults" light en
printf 'theme=dark\nlanguage=fr\n' > "$CFG"
if [ "$(id -u)" != 0 ]; then
	chmod 000 "$CFG"
	look "an unreadable settings file: the boot copies" dark ja
	chmod 644 "$CFG"
fi
rm -f "$CFG" "$T/boot/x7game/theme" "$T/boot/x7game/language"

# one at a time
printf '999999\n' > "$T/run/x7-app.pid"
launch hello
[ "$lrc" = 0 ] && ok "a stale /run/x7-app.pid does not block" || bad "stale pid"
sleep 30 &
fake=$!
"$T/x7-sandbox" 30 &
live=$!
echo "$live" > "$T/run/x7-app.pid"
launch hello
[ "$lrc" = 4 ] && ok "a running user app blocks another launch (exit 4)" ||
	bad "running app not detected (rc $lrc)"
echo "$fake" > "$T/run/x7-app.pid"
launch hello
[ "$lrc" = 0 ] && ok "a reused pid that is not x7-sandbox does not block" ||
	bad "pid reuse"
kill "$fake" "$live" 2>/dev/null
wait 2>/dev/null

printf '#!/bin/sh\nexit 1\n' > "$T/bin/mountpoint"
launch hello
[ "$lrc" = 3 ] && ok "no data partition: refused" || bad "no /share"
printf '#!/bin/sh\nexit 0\n' > "$T/bin/mountpoint"
}

# shell and awk: dash with GNU awk and mawk, then BusyBox's own ash and awk
# (what the console runs) when a busybox binary is at hand
LSH=dash
for awk in gawk mawk busybox; do
	if [ $awk = busybox ]; then
		path=$X7_BUSYBOX
		[ -n "$path" ] || {
			x7_skip "x7-launch under BusyBox sh and awk: none here (set X7_BUSYBOX)"
			continue; }
	else
		path=$(command -v $awk) || { echo "note: no $awk here"; continue; }
	fi
	if [ $awk = busybox ]; then
		LSH="$path sh"
		mkdir -p "$T/bb"
		for a in awk tr wc sed head mkfifo date sha256sum cut cat mkdir rm; do
			ln -sf "$path" "$T/bb/$a"
		done
		ln -sf "$T/bb/awk" "$T/bin/awk"
	else
		ln -sf "$path" "$T/bin/awk"
	fi
	echo "-- x7-launch under $LSH, awk: $awk --"
	dry_runs
done
rm -f "$T/bin/awk"

# --- S90x7games: a user app gets SIGTERM at power-off too ------------------
echo "== S90x7games (dry run) =="
sed -e "s|/run/x7-app.pid|$T/run/x7-app.pid|g" "$GAMES" > "$T/S90x7games"
printf '#!/bin/sh\nexec sleep 0.1\n' > "$T/bin/usleep"
chmod +x "$T/bin/usleep"
# a stopped "app" (the in-game menu left it so): only SIGCONT lets the
# pending SIGTERM end it
setsid "$T/x7-sandbox" 60 &
fake=$!
sleep 0.2
kill -STOP "$fake"
echo "$fake" > "$T/run/x7-app.pid"
t0=$(date +%s)
# (under the last shell the dry runs used: BusyBox's when there is one)
env -i PATH="$T/bin:$T/bb:/usr/bin:/bin" $LSH "$T/S90x7games" stop
sleep 0.2
if ! kill -0 "$fake" 2> /dev/null && [ $(($(date +%s) - t0)) -le 3 ]; then
	ok "power-off: the user app got SIGTERM (and SIGCONT) and was waited for"
else
	kill -9 "$fake" 2> /dev/null
	bad "power-off: the user app is still running"
fi
wait "$fake" 2> /dev/null
sleep 60 &
other=$!
echo "$other" > "$T/run/x7-app.pid"
env -i PATH="$T/bin:$T/bb:/usr/bin:/bin" $LSH "$T/S90x7games" stop
if kill -0 "$other" 2> /dev/null; then
	ok "power-off: a pid in the file that is not x7-sandbox is left alone"
else
	bad "power-off: signalled a process that is not x7-sandbox"
fi
kill "$other" 2> /dev/null
wait "$other" 2> /dev/null
rm -f "$T/run/x7-app.pid"

# --- the box itself, as root -----------------------------------------------
echo "== the box (root) =="
ROOT_TESTS=$HERE/root-tests.sh
if [ "$(id -u)" = 0 ]; then
	bash "$ROOT_TESTS" "$SRC" || rc=1
elif sudo -n true 2> /dev/null; then
	sudo -n bash "$ROOT_TESTS" "$SRC" || rc=1
else
	x7_skip "the box itself: it needs root (run this as root, or allow sudo without a password)"
fi

echo "== sandbox (non-root part): $pass passed, $failn failed =="
exit $rc

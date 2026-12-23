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
PCSRC=$REPO/br2-external/package/x7-sandbox/src/x7-portcfg.c
MKELF=$HERE/mkelf.py
LAUNCH=$REPO/br2-external/board/r36sx/overlay/usr/bin/x7-launch
LAUNCH_PARTS=$REPO/br2-external/board/r36sx/overlay/usr/libexec
DATA=$REPO/br2-external/board/r36sx/overlay/etc/init.d/S05x7data
DATALIB=$REPO/br2-external/board/r36sx/overlay/usr/libexec/x7-data.sh	# its mount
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
echo "== host build of ctlprobe -Wall -Wextra =="
if gcc -std=gnu11 -Wall -Wextra -O2 -o "$WORK/ctlprobe" "$HERE/ctlprobe.c" 2> "$WORK/host.err" &&
   ! [ -s "$WORK/host.err" ]; then
	ok "host build of ctlprobe, no warnings"
else
	cat "$WORK/host.err"
	bad "host build of ctlprobe"
fi
if gcc -std=gnu11 -Wall -Wextra -O2 -o "$WORK/esc-probe" "$HERE/esc.c" 2> "$WORK/host.err" &&
   gcc -std=gnu11 -Wall -Wextra -O2 -DX7P_NO_DROP -o "$WORK/x7-portcfg" "$PCSRC" 2>> "$WORK/host.err" &&
   ! [ -s "$WORK/host.err" ]; then
	ok "host build of x7-portcfg, no warnings"
else
	cat "$WORK/host.err"
	bad "host build of x7-portcfg"
fi
echo "== MIPS cross-compile -Wall -Wextra =="
if have_mips; then
	for f in "$SRC" "$PCSRC"; do
		if mipsel-linux-gnu-gcc -std=gnu11 -Wall -Wextra -O2 -mips32r2 \
			-o "$WORK/mips.out" "$f" 2> "$WORK/mips.err" &&
		   ! [ -s "$WORK/mips.err" ]; then
			ok "mipsel build of $(basename "$f"), no warnings"
		else
			cat "$WORK/mips.err"
			bad "mipsel build of $(basename "$f")"
		fi
	done
	rm -f "$WORK/mips.out"
	# The filter refuses syscalls by number and takes the numbers from the
	# toolchain's headers; pin them to the kernel's MIPS o32 table
	# (arch/mips/kernel/syscalls/syscall_o32.tbl, whose numbers are
	# offsets from __NR_Linux = 4000), so the numbers compiled in cannot
	# silently be another ABI's or the host's.
	cat > "$WORK/nr-o32.c" <<'EOF'
#include <sys/syscall.h>
_Static_assert(__NR_setsid == 4000 + 66, "setsid o32");
_Static_assert(__NR_setpgid == 4000 + 57, "setpgid o32");
_Static_assert(__NR_perf_event_open == 4000 + 333, "perf_event_open o32");
_Static_assert(__NR_io_uring_setup == 4000 + 425, "io_uring_setup o32");
_Static_assert(__NR_io_uring_enter == 4000 + 426, "io_uring_enter o32");
_Static_assert(__NR_io_uring_register == 4000 + 427, "io_uring_register o32");
_Static_assert(__NR_add_key == 4000 + 280, "add_key o32");
_Static_assert(__NR_request_key == 4000 + 281, "request_key o32");
_Static_assert(__NR_keyctl == 4000 + 282, "keyctl o32");
int main(void) { return 0; }
EOF
	if mipsel-linux-gnu-gcc -std=gnu11 -Wall -Wextra -mips32r2 \
		-o "$WORK/nr-o32" "$WORK/nr-o32.c" 2> "$WORK/mips.err" &&
	   ! [ -s "$WORK/mips.err" ]; then
		ok "the filter's syscall numbers are the kernel's MIPS o32 ones"
	else
		cat "$WORK/mips.err"
		bad "the filter's syscall numbers are not the MIPS o32 ones"
	fi
	rm -f "$WORK/nr-o32"
else
	x7_skip "the MIPS build - no mipsel-linux-gnu-gcc"
fi

# --- --lang: every language the frontend offers (tools/i18n/gen.py LANGS) --
echo "== x7-sandbox --lang (the 16 languages) =="
# An invalid app id keeps parsing honest: a language in the list gets as
# far as the id complaint, an unknown one is thrown out as usage first.
# Nothing is mounted (the id check fails before run_app) and both ways
# leave with 125, so the message tells them apart.
SB=$WORK/x7-sandbox
for l in en pt-BR zh-CN ru de it fr es ja ar id tl vi th cnr uk; do
	out=$(timeout 5 "$SB" --lang "$l" -- BADID run.sh 2>&1)
	if [ $? = 125 ] && printf '%s\n' "$out" | grep -q 'as an app id'; then
		ok "--lang $l accepted"
	else
		printf '%s\n' "$out"
		bad "--lang $l accepted"
	fi
done
out=$(timeout 5 "$SB" --lang xx -- BADID run.sh 2>&1)
[ $? = 125 ] && printf '%s\n' "$out" | grep -q 'read the request' &&
	ok "an unknown language is usage (exit 125)" ||
	{ printf '%s\n' "$out"; bad "an unknown language is usage (exit 125)"; }

# --- x7-portcfg: a port's config.json, strictly ---------------------------
echo "== x7-portcfg =="
P=$WORK/pc
PC=$WORK/x7-portcfg
# mkport <id> <type> <binary> [extra JSON members]: a port that is valid
# but for what the test changes afterwards (the files on the card)
mkport() {	# writes $P/roms/ports/<id>
	local id=$1 type=$2 bin=$3 extra=${4:-} d=$P/roms/ports/$1
	rm -rf "$d"
	mkdir -p "$d/$(dirname "$bin")"
	if [ "$type" = libretro ]; then
		python3 "$MKELF" "$d/$bin" lib
	else
		python3 "$MKELF" "$d/$bin" exec
	fi
	printf '{"schema_version": 1, "id": "%s", "name": "Port %s", "launcher": "%s.sh",
 "launch": {"type": "%s", "binary": "%s"%s}}\n' "$id" "$id" "$id" "$type" "$bin" "$extra" \
		> "$d/config.json"
}
pc() {	# pc <id>: runs it; pcrc, pcout (a hang fails, never waits: 124)
	pcout=$(timeout 20 "$PC" --root "$P" "$1" 2>&1)
	pcrc=$?
}
pc_ok() {	# pc_ok <id> <what the output must hold, one line each> <name>
	pc "$1"
	local miss
	miss=$(printf '%s\n' "$2" | while IFS= read -r l; do
		printf '%s\n' "$pcout" | grep -qxF -- "$l" || echo "$l"; done)
	if [ "$pcrc" = 0 ] && [ -z "$miss" ] && printf '%s\n' "$pcout" | grep -qx 'result=ok'; then
		ok "$3"
	else
		echo "rc=$pcrc"; printf '%s\n' "$pcout"; echo "missing: $miss"
		bad "$3"
	fi
}
pc_bad() {	# pc_bad <id> <rc 1|2> <text in reason=> <name>
	pc "$1"
	if [ "$pcrc" = "$2" ] && printf '%s\n' "$pcout" | grep -q "^reason=.*$3"; then
		ok "$4: $(printf '%s\n' "$pcout" | sed -n 's/^reason=//p')"
	else
		echo "rc=$pcrc"; printf '%s\n' "$pcout"
		bad "$4"
	fi
}
# a config.json of the test's own: pc_json <id> <text>
pc_json() { mkdir -p "$P/roms/ports/$1"; printf '%s' "$2" > "$P/roms/ports/$1/config.json"; }

mkport doom libretro prboom_libretro.so ', "content": "data/doom1.wad"}, "required_file_sets": [["data/doom1.wad"], ["data/doom.wad"]], "setup_guide": "Copy\nthe WAD", "setup_guide_url": "https://example.org/doom"'
# (the members after "binary" close the launch object themselves)
sed -i 's/}}$/}/' "$P/roms/ports/doom/config.json"
mkdir -p "$P/roms/ports/doom/data"
echo wad > "$P/roms/ports/doom/data/doom1.wad"
pc_ok doom 'id=doom
name=Port doom
type=libretro
binary=prboom_libretro.so
content=data/doom1.wad
argc=0
setup_guide=Copy the WAD
setup_guide_url=https://example.org/doom' "a valid libretro port: every field, one line each"
rm "$P/roms/ports/doom/data/doom1.wad"
pc_bad doom 2 "game files missing" "no complete file set: missing (2)"
printf '%s\n' "$pcout" | grep -qx 'missing=data/doom1.wad' &&
	ok "...and which file the set still needs" || bad "missing= lines"
echo wad > "$P/roms/ports/doom/data/doom.wad"
pc doom
[ "$pcrc" = 2 ] && printf '%s\n' "$pcout" | grep -qx 'missing=data/doom1.wad' &&
	ok "a set complete, but the content named is not there: missing (2)" ||
	bad "content missing beside a complete set (rc $pcrc)"
mkport sets native prog ', "args": []}, "required_file_sets": [["a.dat", "b.dat"], ["c.dat"]], "x": {'
pc sets
[ "$pcrc" = 2 ] && [ "$(printf '%s\n' "$pcout" | grep '^missing=')" = "missing=c.dat" ] &&
	ok "the most complete set is the one reported (c.dat, not a.dat b.dat)" ||
	{ printf '%s\n' "$pcout"; bad "the set reported (rc $pcrc)"; }
: > "$P/roms/ports/sets/c.dat"
pc sets
[ "$pcrc" = 0 ] && ok "the second set complete: ok" || bad "the second set (rc $pcrc)"

mkport cave native bin/cave.mipsel ', "args": ["--data", "$(id) ; x", "two words"]'
pc_ok cave 'type=native
binary=bin/cave.mipsel
argc=3
arg=--data
arg=$(id) ; x
arg=two words' "a valid native port: its arguments as they are, in order"
python3 "$MKELF" "$P/roms/ports/cave/bin/cave.mipsel" mips1
pc cave
[ "$pcrc" = 0 ] && ok "a MIPS I program runs on a MIPS32r2 core" || bad "MIPS I (rc $pcrc)"
for k in be elf64 n32 r6 x86; do
	python3 "$MKELF" "$P/roms/ports/cave/bin/cave.mipsel" $k
	pc_bad cave 3 "launch.binary" "a $k binary: not for this console (3)"
	printf '%s\n' "$pcout" | grep -qx 'result=arch' || bad "$k: result=arch"
done
python3 "$MKELF" "$P/roms/ports/cave/bin/cave.mipsel" short
pc_bad cave 1 "not an ELF" "a cut-off header: damaged (1)"
rm -f "$P/roms/ports/cave/bin/cave.mipsel"
mkfifo "$P/roms/ports/cave/bin/cave.mipsel"
pcout=$(timeout 5 "$PC" --root "$P" cave 2>&1)
pcrc=$?
[ "$pcrc" = 1 ] && printf '%s\n' "$pcout" | grep -q '^reason=launch.binary is not a plain file' &&
	ok "a FIFO as the binary: refused at once, not waited on" ||
	{ printf '%s\n' "$pcout"; bad "a FIFO as the binary (rc $pcrc)"; }
# (gone at once: a shell redirection to a FIFO would wait for a reader)
rm -f "$P/roms/ports/cave/bin/cave.mipsel"
mkport fifo native a.out
rm "$P/roms/ports/fifo/config.json"
mkfifo "$P/roms/ports/fifo/config.json"
pcout=$(timeout 5 "$PC" --root "$P" fifo 2>&1)
pcrc=$?
[ "$pcrc" = 1 ] && printf '%s\n' "$pcout" | grep -q '^reason=config.json is not a plain file' &&
	ok "a FIFO as config.json: refused at once" ||
	{ printf '%s\n' "$pcout"; bad "a FIFO as config.json (rc $pcrc)"; }
rm -rf "$P/roms/ports/fifo"
printf '#!/bin/sh\necho hi\n' > "$P/roms/ports/cave/bin/cave.mipsel"
pc_bad cave 1 "not an ELF" "a script as the binary is refused"
mkport doom2 libretro core.so
python3 "$MKELF" "$P/roms/ports/doom2/core.so" exec
pc_bad doom2 1 "shared library" "a core that is not a shared object"

# the id: the folder's, and the rule
mkport good native a.out
for id in Good .. . -x a..b x. "$(printf 'a%.0s' $(seq 33))" "a b" 'a/b' ''; do
	pc "$id"
	[ "$pcrc" = 1 ] && printf '%s\n' "$pcout" | grep -q '^reason=the id' ||
		{ [ "$pcrc" = 64 ] && case "$id" in ''|-*) true ;; *) false ;; esac; } ||
		{ echo "rc=$pcrc"; printf '%s\n' "$pcout"; bad "the id '$id'"; continue; }
	ok "the id '$id' is refused"
done
mkport other native a.out
sed -i 's/"id": "other"/"id": "good"/' "$P/roms/ports/other/config.json"
pc_bad other 1 "id is not the folder name" "an id that is not its folder's"
pc_bad nothere 1 "no port folder" "no such port"

# paths out of the folder, and links
for b in ../good/a.out /bin/sh 'a\\b' 'x//y' './a.out' 'bin/' "$(printf 'a\001b')"; do
	mkport bad native a.out
	sed -i "s|\"binary\": \"a.out\"|\"binary\": \"$(printf '%s' "$b" | sed 's/[|&]/\\&/g')\"|" \
		"$P/roms/ports/bad/config.json"
	pc_bad bad 1 "launch.binary\|config.json" "the binary path '$b' is refused"
done
mkport lnk native bin/prog
ln -sf /bin/ls "$P/roms/ports/lnk/bin/prog"
pc_bad lnk 1 "link" "a binary that is a link out of the folder"
mkport lnk native bin/prog
mv "$P/roms/ports/lnk/bin" "$WORK/elsewhere-bin"
ln -s "$WORK/elsewhere-bin" "$P/roms/ports/lnk/bin"
pc_bad lnk 1 "link" "a folder on the way that is a link"
rm -rf "$WORK/elsewhere-bin"
mkport lnk2 libretro core.so ', "content": "game/x.dat"}, "required_file_sets": [["game/x.dat"]]'
sed -i 's/}}$/}/' "$P/roms/ports/lnk2/config.json"
ln -s /etc "$P/roms/ports/lnk2/game"
pc_bad lnk2 1 "link" "a required file through a link"
mkport real native a.out
ln -s real "$P/roms/ports/linked"
pc_bad linked 1 "link" "a port folder that is a link"
mkport cfgl native a.out
mv "$P/roms/ports/cfgl/config.json" "$WORK/cfgl.json"
ln -s "$WORK/cfgl.json" "$P/roms/ports/cfgl/config.json"
pc_bad cfgl 1 "link" "a config.json that is a link"

# the file itself: size, encoding, strict JSON
mkport big native a.out
{ printf '{"id": "big", "name": "B", "launch": {"type": "native", "binary": "a.out"}, "pad": "'
  head -c 70000 /dev/zero | tr '\0' x; printf '"}\n'; } > "$P/roms/ports/big/config.json"
pc_bad big 1 "larger than 64 KiB" "an oversized config.json"
J='"name": "J", "launch": {"type": "native", "binary": "a.out"}'
jbad() {	# jbad <text after the id member> <reason text> <name>
	mkport j native a.out
	pc_json j "{\"id\": \"j\", $1"
	pc_bad j 1 "$2" "$3"
}
jbad "$J, \"name\": \"twice\"}" "same name twice" "a duplicate key"
jbad "$J,}" "member without a name" "a trailing comma"
jbad "$J} // more" "more after the end" "a comment after the object"
jbad "$J}}" "more after the end" "a second closing brace"
jbad "$J, \"x\": \"$(printf '\377')\"}" "not UTF-8" "bytes that are not UTF-8"
jbad "$J, \"x\": \"$(printf '\300\257')\"}" "not UTF-8" "an overlong UTF-8 slash"
jbad "$J, \"x\": \"a$(printf '\t')b\"}" "control character" "a raw tab in a string"
jbad "$J, \"x\": \"\\u0000\"}" "NUL" "an escaped NUL"
jbad "$J, \"x\": \"\\ud800\"}" "surrogate" "half a surrogate pair"
jbad "$J, \"x\": $(printf '[%.0s' $(seq 20))$(printf ']%.0s' $(seq 20))}" "16 levels" "20 levels deep"
jbad "$J, \"x\": 01}" "" "a number with a leading zero"
jbad "$J, \"x\": tru}" "unknown word" "a misspelt true"
jbad "\"name\": \"bad\\nname\", \"launch\": {\"type\": \"native\", \"binary\": \"a.out\"}}" \
	"name" "a name with a line break"
jarch() {	# jarch <text after the id member> <reason text> <name>: status 3
	mkport j native a.out
	pc_json j "{\"id\": \"j\", $1"
	pc_bad j 3 "$2" "$3"
}
jarch "$J, \"schema_version\": 2}" "schema_version" "schema_version 2: not for this console (3)"
jarch "\"name\": \"J\", \"launch\": {\"type\": \"shell\", \"binary\": \"a.out\"}}" \
	"launch.type" "a launch type that is neither: not for this console (3)"
jbad "\"name\": \"J\", \"launch\": {\"binary\": \"a.out\"}}" "no launch.type" "no launch type: damaged (1)"
jbad "\"name\": \"J\", \"launch\": {\"type\": \"native\", \"binary\": \"a.out\", \"args\": [\"a\\nb\"]}}" \
	"launch.args" "an argument with a line break"
jbad "\"name\": \"J\", \"launch\": {\"type\": \"native\", \"binary\": \"a.out\", \"args\": [$(printf '"a",%.0s' $(seq 9))\"a\"]}}" \
	"more than 8" "ten arguments"
mkport j native a.out
printf '{"id": "j", "name": "J", "launch": {"type": "native", "binary": "a.out"}}\0' \
	> "$P/roms/ports/j/config.json"
pc_bad j 1 "NUL" "a NUL byte in the file"
mkport j native a.out
printf '\357\273\277{"id": "j", "name": "J\\u00e9 \\ud83d\\ude00", "launch": {"type": "native", "binary": "a.out"}, "setup_guide_url": "javascript:alert(1)"}' \
	> "$P/roms/ports/j/config.json"
pc j
[ "$pcrc" = 0 ] && printf '%s\n' "$pcout" | grep -qx "name=Jé 😀" &&
	! printf '%s\n' "$pcout" | grep -q '^setup_guide_url=' &&
	ok "a byte order mark, escapes decoded to UTF-8, a URL that is not http(s) left out" ||
	{ printf '%s\n' "$pcout"; bad "BOM / escapes / URL (rc $pcrc)"; }
# several ports in one run: each in a port= ... end= block, exactly a
# single run's lines and status; hidden folders and media left out
mkdir -p "$P/roms/ports/.hidden" "$P/roms/ports/media" "$P/roms/ports/$(printf 'nl\nname')"
lout=$(timeout 20 "$PC" --root "$P" --list 2>&1)
lrc=$?
want=$(cd "$P/roms/ports" && ls -A | grep -v -e '^\.' -e '^media$' | grep -c .)
# (the folder with a line break counts twice in ls's lines, once as a port)
want=$((want - 1))
got=$(printf '%s\n' "$lout" | grep -c '^port=')
[ "$lrc" = 0 ] && [ "$got" = "$want" ] && [ "$(printf '%s\n' "$lout" | grep -c '^end=')" = "$want" ] &&
	! printf '%s\n' "$lout" | grep -qx -e 'port=.hidden' -e 'port=media' &&
	printf '%s\n' "$lout" | grep -qx 'port=nl?name' &&
	ok "--list: one block per port folder ($got), hidden and media left out, a line break shown as ?" ||
	{ printf '%s\n' "$lout" | grep -e '^port=' -e '^end='; bad "--list ($lrc, $got of $want)"; }
block_of() {	# the lines between port=$1 and its end=, the end line too
	printf '%s\n' "$lout" | awk -v id="$1" '$0 == "port=" id { on = 1; next }
		on { print } on && /^end=/ { exit }'
}
same=1
for id in doom sets cave j linked; do
	pc "$id"
	[ "$(block_of "$id")" = "$(printf '%s\nend=%s' "$pcout" "$pcrc")" ] ||
		{ same=0; echo "--- $id: block"; block_of "$id"; echo "--- single"; printf '%s\n' "$pcout"; }
done
[ "$same" = 1 ] && ok "--list: each block is the single run's answer and status" ||
	bad "--list blocks differ from single runs"
lout=$(timeout 20 "$PC" --root "$P" doom nothere cave 2>&1)
lrc=$?
[ "$lrc" = 0 ] && [ "$(printf '%s\n' "$lout" | grep -e '^port=' -e '^end=' | tr '\n' ' ')" = \
	"port=doom end=2 port=nothere end=1 port=cave end=1 " ] &&
	ok "several ids: their blocks in the order given" ||
	{ printf '%s\n' "$lout"; bad "several ids ($lrc)"; }
timeout 20 "$PC" --root "$P" $(seq 257) > /dev/null 2>&1
[ $? = 64 ] && ok "257 ids: refused (at most 256)" || bad "257 ids"
timeout 20 "$PC" --root "$P" doom --list > /dev/null 2>&1
[ $? = 64 ] && ok "--list among ids: bad usage" || bad "--list among ids"
for a in --list-all -x --root -- -; do
	timeout 20 "$PC" --root "$P" "$a" > /dev/null 2>&1
	[ $? = 64 ] && ok "a single id '$a': bad usage, never an option in disguise" ||
		bad "the single id '$a'"
done
# a folder named like an option: --list shows it, as a damaged port
mkdir -p "$P/roms/ports/--list"
lout=$(timeout 20 "$PC" --root "$P" --list 2>&1)
printf '%s\n' "$lout" | awk '$0 == "port=--list" { on = 1; next } on && /^end=/ { print; exit }' |
	grep -qx 'end=1' && ok "a folder named --list is listed as damaged (its id is no id)" ||
	bad "a folder named --list"
rmdir "$P/roms/ports/--list"
# a list of thousands of short strings must not reserve the rest of the
# file for each (the address space is capped to catch it)
mkport many native a.out
{ printf '{"id": "many", "name": "M", "launch": {"type": "native", "binary": "a.out"}, "x": ['
  for i in $(seq 1 4000); do printf '"a",'; done; printf '"a"]}'; } > "$P/roms/ports/many/config.json"
mout=$( (ulimit -v 30000; timeout 20 "$PC" --root "$P" many 2>&1) )
mrc=$?
[ "$mrc" = 0 ] && ok "4000 short strings in a 64 KiB file: parsed in a small address space" ||
	{ printf '%s\n' "$mout"; bad "many short strings (rc $mrc)"; }
mkdir -p "$WORK/many/roms/ports"
for i in $(seq 1 257); do mkdir "$WORK/many/roms/ports/p$i"; done
lout=$(timeout 60 "$PC" --root "$WORK/many" --list 2>&1)
[ "$(printf '%s\n' "$lout" | grep -c '^port=')" = 256 ] &&
	[ "$(printf '%s\n' "$lout" | tail -n 1)" = "truncated=1" ] &&
	ok "--list stops at 256 ports and says so" || bad "--list over 256"
rm -rf "$WORK/many" "$P/roms/ports/$(printf 'nl\nname')"
lout=$(timeout 20 "$PC" --root "$WORK/nowhere" --list 2>&1)
[ $? = 0 ] && [ -z "$lout" ] && ok "--list without roms/ports: no ports" || bad "--list, no folder"

# --- launcher scripts are ports (type=script) -------------------------------
echo "== x7-portcfg: TreeFrogUI launcher scripts =="
S=$WORK/sc
rm -rf "$S"
mkdir -p "$S/roms/ports"
SCENV=		# "NAME=value ..." for the next runs (env)
sc() {		# sc <args>: runs it; scrc, scout
	scout=$(timeout 20 env $SCENV "$PC" --root "$S" "$@" 2>&1)
	scrc=$?
}
mkscript() { printf '#!/bin/sh\necho hi\n' > "$S/roms/ports/$1"; }
sc_is() {	# sc_is <id> <status> <the whole answer> <name>
	sc "$1"
	if [ "$scrc" = "$2" ] && [ "$scout" = "$3" ]; then
		ok "$4"
	else
		echo "rc=$scrc"; printf '%s\n' "$scout"; echo "--- wanted rc $2:"; printf '%s\n' "$3"
		bad "$4"
	fi
}
sc_block() {	# the lines of --list between port=$1 and its end=, the end too
	timeout 20 env $SCENV "$PC" --root "$S" --list 2>&1 | awk -v id="$1" '$0 == "port=" id { on = 1; next }
		on { print } on && /^end=/ { exit }'
}

mkscript Pico8.sh
mkscript 'Bad Onion.sh'
sc_is pico8.sh 0 'id=pico8.sh
result=ok
name=Pico8
type=script
binary=Pico8.sh' "a launcher script is a port: id from its name, type=script, binary its file name"
sc_is bad-onion.sh 0 'id=bad-onion.sh
result=ok
name=Bad Onion
type=script
binary=Bad Onion.sh' "a name with a space: the id has a '-', the name keeps its space"
sc pico8.sh
[ "$(sc_block pico8.sh)" = "$(printf '%s\nend=0' "$scout")" ] &&
	ok "--list: the script's block is the single run's answer and status" ||
	{ sc_block pico8.sh; bad "--list block of a script"; }
# the id rule, case by case: file name -> id
idcase() {	# idcase <file name> <id, or "-" when the script is damaged>
	rm -f "$S/roms/ports/"*.sh
	mkscript "$1"
	local blk first
	blk=$(timeout 20 "$PC" --root "$S" --list 2>&1)
	first=$(printf '%s\n' "$blk" | sed -n '1p')
	if [ "$2" = - ]; then
		if [ "$(printf '%s\n' "$blk" | grep -c '^end=1$')" = 1 ] &&
		   printf '%s\n' "$blk" | grep -q '^result=invalid$'; then
			ok "the script name '$1' makes no id: damaged"
		else
			printf '%s\n' "$blk"; bad "the script name '$1' makes no id"
		fi
	elif [ "$first" = "port=$2" ] && printf '%s\n' "$blk" | grep -qx 'end=0'; then
		sc "$2"
		[ "$scrc" = 0 ] && printf '%s\n' "$scout" | grep -qx "id=$2" &&
			ok "'$1' -> $2" || { printf '%s\n' "$scout"; bad "'$1' -> $2, asked by its id"; }
	else
		printf '%s\n' "$blk"; bad "'$1' -> $2"
	fi
}
idcase 'Pico8.sh' pico8.sh
idcase 'Bad Onion.sh' bad-onion.sh
idcase '  x  .sh' x.sh
idcase 'foo-.sh' foo.sh
idcase 'A_B-C.sh' a_b-c.sh
idcase 'a.b.sh' a.b.sh
idcase '-foo.sh' foo.sh
idcase 'foo.....sh' foo.sh
idcase 'foo - bar.sh' foo-bar.sh
idcase 'a---b.sh' a-b.sh
idcase "$(printf 'a%.0s' $(seq 40)).sh" "$(printf 'a%.0s' $(seq 29)).sh"
idcase "$(printf 'a%.0s' $(seq 28))-bcd.sh" "$(printf 'a%.0s' $(seq 28)).sh"
idcase "$(printf 'a%.0s' $(seq 28)).-.sh" "$(printf 'a%.0s' $(seq 28)).sh"
idcase 'A..B.sh' -
idcase 'é.sh' -
idcase '---.sh' -
idcase 'Père Noël.sh' 'p-re-no-l.sh'
idcase $'a\tb.sh' -
idcase 'x.sh.sh' x.sh.sh
sc_is Pico8.sh 1 'result=invalid
reason=the id is not 1-32 of a-z 0-9 . _ - (not starting with . or -, no .., not ending with .)' \
	"x7-portcfg Pico8.sh: an id is lower case (the script's id is pico8.sh)"
rm -f "$S/roms/ports/"*.sh

# the list: scripts among folders, sorted by name, a launcher hides its script
mkscript Pico8.sh
mkscript 'Bad Onion.sh'
mkscript cave.sh
mkscript .hidden.sh
mkscript notes.txt
mkscript 'Upper.SH'
P=$S
mkport cave native bin/prog
mkport plain native a.out
P=$WORK/pc
mkdir -p "$S/roms/ports/media" "$S/roms/ports/.dot"
sc --list
[ "$scrc" = 0 ] && [ "$(printf '%s\n' "$scout" | grep '^port=' | tr '\n' ' ')" = \
	"port=cave port=plain port=bad-onion.sh port=pico8.sh " ] &&
	ok "--list: the folders sorted, then the scripts sorted; the launcher's script, hidden files, other suffixes and media left out" ||
	{ printf '%s\n' "$scout"; bad "--list with scripts (rc $scrc)"; }
sc cave.sh
[ "$scrc" = 1 ] && printf '%s\n' "$scout" | grep -q '^reason=no script' &&
	ok "x7-portcfg cave.sh: a script a config.json launches is no port" ||
	{ printf '%s\n' "$scout"; bad "the launcher's script by id"; }
sc cave
[ "$scrc" = 0 ] && printf '%s\n' "$scout" | grep -qx 'type=native' &&
	ok "the folder port is as before (its own config.json starts it)" ||
	{ printf '%s\n' "$scout"; bad "the folder port beside its launcher"; }
# a config.json that does not parse, or a launcher that is no plain file
# name, hides nothing
for j in '{"id": "plain", "launcher": "Pico8.sh"' '{"id": "plain", "launcher": 7}' \
	 '{"id": "plain", "launcher": "sub/Pico8.sh"}' '{"id": "plain", "launcher": ["Pico8.sh"]}' \
	 '{"id": "plain", "launcher": "Pico8.sh", "launcher": "x"}' '[]' \
	 '{"id": "plain", "launcher": "Pico8.sh\u0001"}'; do
	printf '%s' "$j" > "$S/roms/ports/plain/config.json"
	sc --list
	printf '%s\n' "$scout" | grep -qx 'port=pico8.sh' &&
		ok "a config.json like $j hides no script" ||
		{ printf '%s\n' "$scout"; bad "hiding by $j"; }
done
printf '\357\273\277{"id": "plain", "launcher": "Pico8.sh"}' > "$S/roms/ports/plain/config.json"
sc --list
! printf '%s\n' "$scout" | grep -qx 'port=pico8.sh' &&
	ok "a launcher in a config.json with a byte order mark hides its script" ||
	bad "hiding through a BOM"
# the card's file systems do not tell Pico8.sh from pico8.sh: nor does the hiding
printf '%s' '{"id": "plain", "launcher": "pico8.sh"}' > "$S/roms/ports/plain/config.json"
sc --list
! printf '%s\n' "$scout" | grep -qx 'port=pico8.sh' && printf '%s\n' "$scout" | grep -qx 'port=bad-onion.sh' &&
	ok "a launcher named pico8.sh hides the script Pico8.sh (ASCII case ignored), and only it" ||
	{ printf '%s\n' "$scout"; bad "hiding ignoring case"; }
printf '%s' '{"id": "plain", "launcher": "PICO8.SH"}' > "$S/roms/ports/plain/config.json"
sc --list
! printf '%s\n' "$scout" | grep -qx 'port=pico8.sh' &&
	ok "...in either direction" || bad "hiding ignoring case, the other way"
printf '%s' '{"id": "plain", "launcher": "Pic\u00f98.sh"}' > "$S/roms/ports/plain/config.json"
sc --list
printf '%s\n' "$scout" | grep -qx 'port=pico8.sh' &&
	ok "a launcher that differs by more than ASCII case hides nothing" || bad "hiding by a near name"
rm -rf "$S/roms/ports/plain" "$S/roms/ports/cave" "$S/roms/ports/cave.sh" \
	"$S/roms/ports/.hidden.sh" "$S/roms/ports/notes.txt" "$S/roms/ports/Upper.SH"

# TreeFrogUI's layout: Pico8.sh runs what is in Pico8/, a folder with no
# config.json: the script is the port, the folder is no port of its own.
# A folder with a config.json that is wrong is still a (damaged) port, and
# without any script a folder with no config.json is listed, damaged, as
# before (a port copied one folder too deep says what is wrong).
mkdir -p "$S/roms/ports/Pico8" "$S/roms/ports/broken"
printf 'ELF' > "$S/roms/ports/Pico8/pico8_emu"
printf '{"id": ' > "$S/roms/ports/broken/config.json"
sc --list
[ "$scrc" = 0 ] && [ "$(printf '%s\n' "$scout" | grep '^port=' | tr '\n' ' ')" = \
	"port=broken port=bad-onion.sh port=pico8.sh " ] &&
	[ "$(sc_block pico8.sh | grep -x 'result=ok')" = result=ok ] &&
	ok "a script's folder without config.json is not listed; one with a bad config.json still is" ||
	{ printf '%s\n' "$scout"; bad "a script's data folder in the list"; }
mv "$S/roms/ports/Pico8.sh" "$WORK/Pico8.sh.aside"
mv "$S/roms/ports/Bad Onion.sh" "$WORK/BadOnion.sh.aside"
sc --list
printf '%s\n' "$scout" | grep -qx 'port=Pico8' &&
	[ "$(sc_block Pico8 | grep -x 'end=1')" = end=1 ] &&
	ok "without scripts, a folder with no config.json is still listed, damaged" ||
	{ printf '%s\n' "$scout"; bad "a folder with no config.json and no scripts"; }
mv "$WORK/Pico8.sh.aside" "$S/roms/ports/Pico8.sh"
mv "$WORK/BadOnion.sh.aside" "$S/roms/ports/Bad Onion.sh"
rm -rf "$S/roms/ports/Pico8" "$S/roms/ports/broken"

rm -f "$S/roms/ports/Bad Onion.sh"
# a folder named like a script's id: the folder wins (it is the port, by its
# id and in the list), the script is damaged and shown by its file name; no
# id is in two blocks
mkdir "$S/roms/ports/pico8.sh"
sc --list
[ "$(printf '%s\n' "$scout" | grep -cx 'port=pico8.sh')" = 1 ] && [ "$(printf '%s\n' "$scout" | grep -cx 'port=Pico8.sh')" = 1 ] &&
	[ "$(sc_block pico8.sh | grep '^reason=')" = "reason=no config.json" ] &&
	[ "$(sc_block Pico8.sh | grep '^reason=')" = "reason=a folder in roms/ports has the same name" ] &&
	! sc_block Pico8.sh | grep -q '^id=' &&
	ok "a folder named like a script's id: the folder is the port, the script is damaged, listed by its file name, no id twice" ||
	{ printf '%s\n' "$scout"; bad "folder named like the script's id"; }
sc pico8.sh
[ "$scrc" = 1 ] && printf '%s\n' "$scout" | grep -qx 'reason=no config.json' &&
	ok "...and x7-portcfg pico8.sh asks the folder, not the script" || { printf '%s\n' "$scout"; bad "folder/script id by id"; }
rmdir "$S/roms/ports/pico8.sh"
# a folder port whose name ends in .sh starts by its id
P=$S
mkport pico8.sh native a.out
P=$WORK/pc
sc pico8.sh
[ "$scrc" = 0 ] && printf '%s\n' "$scout" | grep -qx 'type=native' && printf '%s\n' "$scout" | grep -qx 'id=pico8.sh' &&
	ok "a config.json port in a folder named pico8.sh is a folder port by its id (type=native), not a script" ||
	{ printf '%s\n' "$scout"; bad "a folder port named *.sh by id"; }
sc --list
[ "$(printf '%s\n' "$scout" | grep -c '^port=')" = 2 ] && [ "$(sc_block pico8.sh | tail -n 1)" = end=0 ] &&
	[ "$(sc_block Pico8.sh | tail -n 1)" = end=1 ] &&
	ok "...and in the list: the folder port ok, the script (Pico8.sh) damaged" ||
	{ printf '%s\n' "$scout"; bad "a folder port named *.sh in the list"; }
sc pico8.sh other.sh
[ "$(printf '%s\n' "$scout" | grep -c '^port=')" = 2 ] && printf '%s\n' "$scout" | sed -n '/^port=pico8.sh/,/^end=/p' | grep -qx 'type=native' &&
	ok "...and in a run of several ids" || { printf '%s\n' "$scout"; bad "a folder port named *.sh among several ids"; }
rm -rf "$S/roms/ports/pico8.sh"
# two scripts, one id: both damaged, neither chosen, each listed by its file name
mkscript pico8.sh
sc --list
[ "$(printf '%s\n' "$scout" | grep -c '^reason=another script makes the same id$')" = 2 ] &&
	[ "$(printf '%s\n' "$scout" | grep -c '^port=')" = 2 ] && [ "$(printf '%s\n' "$scout" | grep -c '^id=')" = 0 ] &&
	[ "$(printf '%s\n' "$scout" | grep '^port=' | sort | tr '\n' ' ')" = "port=Pico8.sh port=pico8.sh " ] &&
	ok "two scripts with one id (Pico8.sh, pico8.sh): both damaged, by their file names, no id emitted twice" ||
	{ printf '%s\n' "$scout"; bad "two scripts, one id"; }
sc pico8.sh
[ "$scrc" = 1 ] && printf '%s\n' "$scout" | grep -qx 'reason=another script makes the same id' &&
	ok "...and by id too: damaged (1)" || { printf '%s\n' "$scout"; bad "duplicate by id"; }
rm -f "$S/roms/ports/pico8.sh"

# sizes, kinds of file, links
head -c 65536 /dev/zero | tr '\0' '#' > "$S/roms/ports/Pico8.sh"
sc pico8.sh
[ "$scrc" = 0 ] && ok "a script of 64 KiB is a port" || { printf '%s\n' "$scout"; bad "a 64 KiB script"; }
head -c 65537 /dev/zero | tr '\0' '#' > "$S/roms/ports/Pico8.sh"
sc pico8.sh
[ "$scrc" = 1 ] && printf '%s\n' "$scout" | grep -qx 'reason=the script is larger than 64 KiB' &&
	ok "a script of 64 KiB and a byte: damaged" || { printf '%s\n' "$scout"; bad "a 65537 byte script"; }
rm -f "$S/roms/ports/Pico8.sh"
mkfifo "$S/roms/ports/fifo.sh"
scout=$(timeout 5 "$PC" --root "$S" fifo.sh 2>&1)
scrc=$?
[ "$scrc" = 1 ] && printf '%s\n' "$scout" | grep -qx 'reason=the script is not a plain file' &&
	ok "a FIFO as a script: refused at once, not waited on" || { printf '%s\n' "$scout"; bad "a FIFO script (rc $scrc)"; }
sc --list
[ "$(sc_block fifo.sh | tail -n 1)" = end=1 ] && ok "--list: a FIFO script is a damaged port" ||
	bad "--list with a FIFO script"
rm -f "$S/roms/ports/fifo.sh"
echo secret > "$WORK/sc-target"
ln -s "$WORK/sc-target" "$S/roms/ports/lnk.sh"
sc lnk.sh
[ "$scrc" = 1 ] && printf '%s\n' "$scout" | grep -qx 'reason=the script is a link' &&
	ok "a link as a script is not followed: damaged" || { printf '%s\n' "$scout"; bad "a link script"; }
sc --list
[ "$(sc_block lnk.sh | tail -n 1)" = end=1 ] && ok "--list: a link named *.sh is one damaged script, not a folder" ||
	bad "--list with a link script"
rm -f "$S/roms/ports/lnk.sh"
mkdir "$WORK/sc-dir"
ln -s "$WORK/sc-dir" "$S/roms/ports/dirlink.sh"
sc dirlink.sh
[ "$scrc" = 1 ] && printf '%s\n' "$scout" | grep -qx 'reason=the script is a link' &&
	ok "a link to a folder named *.sh: damaged, not entered" || { printf '%s\n' "$scout"; bad "a link to a folder as a script"; }
rm -f "$S/roms/ports/dirlink.sh"
mkscript real.sh
mv "$S/roms/ports" "$S/roms/ports.real"
ln -s ports.real "$S/roms/ports"
sc --list
[ -z "$scout" ] && ok "roms/ports itself a link: no ports, not followed" || { printf '%s\n' "$scout"; bad "roms/ports a link"; }
rm "$S/roms/ports"
mv "$S/roms/ports.real" "$S/roms/ports"
sc nothere.sh
[ "$scrc" = 1 ] && printf '%s\n' "$scout" | grep -q '^reason=no script in roms/ports has the id nothere.sh$' &&
	ok "no such script: damaged (1)" || { printf '%s\n' "$scout"; bad "no such script"; }
sc real.sh other.sh
[ "$scrc" = 0 ] && [ "$(printf '%s\n' "$scout" | grep -e '^port=' -e '^end=' | tr '\n' ' ')" = \
	"port=real.sh end=0 port=other.sh end=1 " ] &&
	ok "several ids: a script and a missing one, their blocks in order" ||
	{ printf '%s\n' "$scout"; bad "several script ids"; }
# the run as root reads the scripts as the card's group (the id rule is the
# same program): nothing more to check here

# scripts count toward the 256, but never take a folder's place
rm -rf "$S/roms/ports"
mkdir -p "$S/roms/ports"
# (each folder with a config.json, even a bad one: one without is a
# script's data folder beside script ports, never listed)
mkfolders() { for i in $(seq 1 "$1"); do mkdir "$S/roms/ports/p$i"; echo '{}' > "$S/roms/ports/p$i/config.json"; done; }
mkfolders 254
for i in 1 2 3 4; do mkscript "s$i.sh"; done
sc --list
[ "$(printf '%s\n' "$scout" | grep -c '^port=')" = 256 ] && [ "$(printf '%s\n' "$scout" | tail -n 1)" = truncated=1 ] &&
	[ "$(printf '%s\n' "$scout" | grep -c '^port=p')" = 254 ] && [ "$(printf '%s\n' "$scout" | grep '^port=s' | tr '\n' ' ')" = "port=s1.sh port=s2.sh " ] &&
	ok "--list: 254 folders and 4 scripts: all the folders, the first two scripts (sorted), then truncated=1" ||
	{ printf '%s\n' "$scout" | grep -c '^port='; bad "scripts and the 256 limit"; }
rm -rf "$S/roms/ports"
mkdir -p "$S/roms/ports"
mkfolders 256
for i in 1 2 3; do mkscript "s$i.sh"; done
sc --list
[ "$(printf '%s\n' "$scout" | grep -c '^port=')" = 256 ] && [ "$(printf '%s\n' "$scout" | grep -c '^port=s')" = 0 ] &&
	[ "$(printf '%s\n' "$scout" | tail -n 1)" = truncated=1 ] &&
	ok "--list: 256 folders and scripts: not one script pushes a folder off the list" ||
	{ printf '%s\n' "$scout" | grep -c '^port=s'; bad "scripts pushed folders off"; }
rm -rf "$S/roms/ports"
mkdir -p "$S/roms/ports"
mkfolders 40
for i in $(seq 1 300); do mkscript "s$(printf %04d $i).sh"; done
sc --list
[ "$(printf '%s\n' "$scout" | grep -c '^port=')" = 256 ] && [ "$(printf '%s\n' "$scout" | grep -c '^port=s')" = 216 ] &&
	[ "$(printf '%s\n' "$scout" | grep '^port=s' | head -n 1)" = port=s0001.sh ] &&
	[ "$(printf '%s\n' "$scout" | grep '^port=s' | tail -n 1)" = port=s0216.sh ] &&
	[ "$(printf '%s\n' "$scout" | tail -n 1)" = truncated=1 ] &&
	ok "--list: 40 folders and 300 scripts: the first 216 scripts in name order fill the room, truncated=1" ||
	{ printf '%s\n' "$scout" | grep -c '^port=s'; bad "300 scripts"; }
# the folders' own order and answers are those of a card without scripts
rm -rf "$S/roms/ports"
mkdir -p "$S/roms/ports"
for i in 3 1 2; do mkdir "$S/roms/ports/p$i"; done
sc --list
[ "$(printf '%s\n' "$scout" | grep '^port=' | tr '\n' ' ')" = "port=p1 port=p2 port=p3 " ] &&
	ok "--list: folders only, as before" || bad "--list of folders only"

# a launcher read that stalls does not stall the list beyond the limit, and
# hides nothing. (A FIFO is no stall: the walk opens without blocking and
# refuses it. A card that hangs is stood in for by a preloaded read() that
# sleeps for the one file stall/config.json: the program is unchanged.)
cat > "$WORK/stall.c" <<'EOF'
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
ssize_t read(int fd, void *buf, size_t n)
{
	static ssize_t (*real)(int, void *, size_t);
	char l[64], t[512];
	ssize_t k;

	if (!real)
		real = (ssize_t (*)(int, void *, size_t))dlsym(RTLD_NEXT, "read");
	if (getenv("X7T_STALL")) {
		snprintf(l, sizeof(l), "/proc/self/fd/%d", fd);
		k = readlink(l, t, sizeof(t) - 1);
		if (k > 0) {
			t[k] = 0;
			if (strstr(t, "/stall/config.json"))
				sleep(30);
		}
	}
	return real(fd, buf, n);
}
EOF
sed -i 's/#include <string.h>/#include <stdio.h>\n#include <string.h>/' "$WORK/stall.c"
if gcc -shared -fPIC -o "$WORK/stall.so" "$WORK/stall.c" -ldl 2>> "$WORK/host.err"; then
SCENV="LD_PRELOAD=$WORK/stall.so X7T_STALL=1"
rm -rf "$S/roms/ports"
mkdir -p "$S/roms/ports/stall"
echo '{"launcher": "Pico8.sh"}' > "$S/roms/ports/stall/config.json"
mkscript Pico8.sh
start=$(date +%s)
sc --list
took=$(( $(date +%s) - start ))
[ "$scrc" = 0 ] && [ "$took" -ge 2 ] && [ "$took" -lt 15 ] && printf '%s\n' "$scout" | grep -qx 'port=pico8.sh' &&
	[ "$(sc_block stall | tail -n 1)" = end=1 ] &&
	ok "--list: a launcher read that stalls ends at the limit ($took s), nothing is hidden, the other ports are listed" ||
	{ printf '%s\n' "$scout"; bad "--list over a stalled launcher read ($took s)"; }
start=$(date +%s)
sc pico8.sh
took=$(( $(date +%s) - start ))
[ "$scrc" = 0 ] && [ "$took" -ge 2 ] && [ "$took" -lt 10 ] && printf '%s\n' "$scout" | grep -qx 'type=script' &&
	ok "x7-portcfg pico8.sh: the same limit on the launcher reads ($took s)" ||
	{ printf '%s\n' "$scout"; bad "a script by id over a stalled launcher read ($took s)"; }
# in a run of several ids the launcher reads are inside the id's own 3 s: a
# stalled one ends earlier, hides nothing, and is no "check did not finish"
start=$(date +%s)
sc pico8.sh other.sh
took=$(( $(date +%s) - start ))
[ "$scrc" = 0 ] && [ "$took" -ge 1 ] && [ "$took" -lt 5 ] &&
	[ "$(printf '%s\n' "$scout" | sed -n '/^port=pico8.sh/,/^end=/p' | tr '\n' ' ')" = \
	  "port=pico8.sh id=pico8.sh result=ok name=Pico8 type=script binary=Pico8.sh end=0 " ] &&
	ok "several ids, a stalled launcher read: the script is answered ok, not 'the check did not finish' ($took s)" ||
	{ printf '%s\n' "$scout"; bad "a script among several ids over a stalled launcher read ($took s)"; }
SCENV=
else
	bad "building the read() that stalls (see host.err)"
fi
# without a script in the list no config.json is read for it: no wait
rm -f "$S/roms/ports/Pico8.sh"
start=$(date +%s)
sc --list
took=$(( $(date +%s) - start ))
[ "$scrc" = 0 ] && [ "$took" -lt 2 ] &&
	ok "--list without scripts reads no launcher ($took s): a card with only folders is as fast as before" ||
	bad "--list without scripts took $took s"
rm -rf "$S" "$WORK/sc-target" "$WORK/sc-dir"

# no answer line ever holds a control character (each is one field)
for id in doom cave j; do
	pc "$id"
	if printf '%s' "$pcout" | LC_ALL=C grep -q "$(printf '[\001-\011\013-\037\177]')"; then
		bad "$id: a control character in the answer"
	else
		ok "$id: the answer has no control character"
	fi
done

# --- the scripts parse in every shell the console or a PC may use --------
echo "== sh -n =="
CM=$REPO/br2-external/board/r36sx/overlay/usr/libexec/x7-childmode
for f in "$LAUNCH" "$LAUNCH_PARTS"/x7-launch-*.sh "$CM" "$DATA" "$DATALIB" "$GAMES"; do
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
if grep -q 'mount -t exfat -o rw,noatime,iocharset=utf8,gid=1000,dmask=0007,fmask=0007 "$PART" "$MNT" 2>/dev/null' "$DATALIB" &&
   grep -q 'mount -t vfat -o rw,noatime,utf8,gid=1000,umask=0007,flush "$PART" "$MNT" 2>/dev/null' "$DATALIB"; then
	ok "S05x7data mounts X7DATA root:apps, group-writable"
else
	bad "x7-data.sh mount lines"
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
# the one child-mode reader (x7-launch calls it): the real script, at the
# path the copy asks for
mkdir -p "$T/usrlibexec"
cp "$REPO/br2-external/board/r36sx/overlay/usr/libexec/x7-childmode" \
	"$T/usrlibexec/x7-childmode"
# the pid rule, its /share moved as the script's is
sed "s|/share|$T/share|g" \
	"$REPO/br2-external/board/r36sx/overlay/usr/libexec/x7-apppid.sh" \
	>"$T/usrlibexec/x7-apppid.sh"
# the real script with its paths moved under $T (/usr/share first, so the
# /share rule does not catch it)
cp "$LAUNCH" "$T/x7-launch"
cp "$LAUNCH_PARTS"/x7-launch-*.sh "$T/usrlibexec/"
sed -i -e "s|/usr/share/|@USRSHARE@|g" \
	-e "s|/share|$T/share|g" \
	-e "s|@USRSHARE@|$T/usrshare/|g" \
	-e "s|/run/|$T/run/|g" \
	-e "s|/usr/lib/libretro/|$T/libretro/|g" \
	-e "s|/usr/bin/retroarch|$T/bin/stub-retroarch|g" \
	-e "s|/usr/bin/pcsx4all|$T/bin/stub-pcsx4all|g" \
	-e "s|/usr/bin/x7-files|$T/bin/stub-x7files|g" \
	-e "s|/usr/libexec/x7-launch-|$T/usrlibexec/x7-launch-|g" \
	-e "s|^UA_BOOT=.*|UA_BOOT=$T/boot/x7game|" \
	-e "s|^SANDBOX=.*|SANDBOX=$T/bin/stub-sandbox|" \
	-e "s|^RELEASE=.*|RELEASE=$T/release|" \
	-e "s|^CHILDMODE=.*|CHILDMODE=$T/usrlibexec/x7-childmode|" \
	-e "s|^PORTCFG=.*|PORTCFG=$WORK/x7-portcfg|" \
	-e "s|/usr/libexec/x7-apppid.sh|$T/usrlibexec/x7-apppid.sh|g" \
	"$T/x7-launch" "$T"/usrlibexec/x7-launch-*.sh
for v in UA_BOOT SANDBOX RELEASE CHILDMODE; do
	grep -q "^$v=$T" "$T/x7-launch" "$T"/usrlibexec/x7-launch-*.sh || bad "could not move $v in the test copy"
done
cat > "$T/bin/stub-sandbox" <<EOF
#!/bin/sh
for a in "\$@"; do printf '%s\n' "\$a"; done > "$T/args"
env > "$T/env"
exit 0
EOF
# RetroArch for the game launches: what it was given, and the profile
# config as it was when it started
cat > "$T/bin/stub-retroarch" <<EOF
#!/bin/sh
for a in "\$@"; do printf '%s\n' "\$a"; done > "$T/ra-args"
cp "$T/run/x7-profile.cfg" "$T/ra-profile" 2>/dev/null
cp "$T/run/x7-nested.cfg" "$T/ra-nested" 2>/dev/null
# what RetroArch would hold for the two sort keys: --config, then each
# --appendconfig file in order, the last one to name a key winning
# (config_append_file); and, with config_save_on_exit on, it writes what is
# in force back into that --config file when it quits
cfg=; app=; nx=
for a in "\$@"; do
	case "\$nx" in c) cfg=\$a ;; p) app=\$a ;; esac
	nx=
	case "\$a" in --config) nx=c ;; --appendconfig) nx=p ;; esac
done
eff() {
	v=
	for f in "\$cfg" \$(printf %s "\$app" | tr "|" " "); do
		l=\$(grep "^\$1 = " "\$f" 2>/dev/null | tail -n 1)
		if test -n "\$l"; then v=\$l; fi
	done
	printf "%s\n" "\$v"
}
{ eff sort_savefiles_by_content_enable; eff sort_savestates_by_content_enable; } > "$T/ra-sort"
if [ "\$(eff config_save_on_exit)" = "config_save_on_exit = \"true\"" ] && [ -f "\$cfg" ]; then
	grep -v "^sort_sav" "\$cfg" > "\$cfg.new"
	cat "$T/ra-sort" >> "\$cfg.new"
	mv "\$cfg.new" "\$cfg"
fi
exit 0
EOF
cat > "$T/bin/stub-pcsx4all" <<EOF
#!/bin/sh
for a in "\$@"; do printf '%s\n' "\$a"; done > "$T/pc-args"
exit 0
EOF
cat > "$T/bin/stub-x7files" <<EOF
#!/bin/sh
for a in "\$@"; do printf '%s\n' "\$a"; done > "$T/xf-args"
echo started >> "$T/xf-args"
exit 0
EOF
chmod +x "$T/bin/stub-pcsx4all" "$T/bin/stub-x7files"
mkdir -p "$T/libretro" "$T/share/roms/snes"
: > "$T/libretro/snes9x_libretro.so"
: > "$T/share/roms/snes/game.sfc"
cp "$REPO/br2-external/board/r36sx/overlay/usr/share/x7game/retroarch.cfg" \
	"$REPO/br2-external/board/r36sx/overlay/usr/share/x7game/retroarch-fixed.cfg" \
	"$T/usrshare/x7game/"
printf '#!/bin/sh\nexit 0\n' > "$T/bin/mountpoint"
# pidof: nothing runs, unless the test says a game does
printf '#!/bin/sh\ntest -e "%s/pidof-yes"\n' "$T" > "$T/bin/pidof"
chmod +x "$T/bin/stub-sandbox" "$T/bin/stub-retroarch" "$T/bin/mountpoint" "$T/bin/pidof"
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
# a game in RetroArch: launch_game [env...]; sets lrc
launch_game() {
	rm -f "$T/ra-args" "$T/ra-profile" "$T/run/x7-profile.cfg"
	env -i PATH="$T/bin:$T/bb:/usr/bin:/bin" "$@" $LSH "$T/x7-launch" snes9x \
		"$T/share/roms/snes/game.sfc" > "$T/out" 2>&1
	lrc=$?
}
# an app tile: launch_tile <retroarch|pcsx4all> [env...]; sets lrc
launch_tile() {
	local a=$1
	shift
	rm -f "$T/ra-args" "$T/pc-args" "$T/ra-profile" "$T/xf-args"
	env -i PATH="$T/bin:$T/bb:/usr/bin:/bin" "$@" $LSH "$T/x7-launch" --app "$a" \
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
# app= ties the grants to Name and Author: x7-launch and appperm.c hash the
# same two lines (the Author's first 63 bytes)
tag() {	# <Name> <Author>
	printf '%s\n%s\n' "$1" "$(printf '%s' "$2" | head -c 63)" | sha256sum | cut -d' ' -f1
}
owned() {	# <id> <app= value>
	printf 'app=%s\nstorage.saves=rw\ndisplay=1\n' "$2" > "$T/boot/x7game/apps/$1.perms"
}
granted() {	# <id>
	args_are "--area
saves:rw
--display
--
$1
run.sh"
}
ownapp() {	# <Name> <Author> <Version>
	printf 'Id=own\nName=%s\nAuthor=%s\nVersion=%s\nEntry=run.sh\nPermissions=storage.saves,display\n' \
		"$1" "$2" "$3" | mkapp own
}
long=$(printf 'Zo\303\253 %070d' 7)
owned own "$(tag Notes Ann)"
ownapp Notes Ann 1.0
launch own
[ "$lrc" = 0 ] && granted own && ok "grants: the app that got them" || bad "own grants"
ownapp Notes Ann 2.0
echo new > "$T/share/apps/own/data.txt"
launch own
[ "$lrc" = 0 ] && granted own && ok "grants: an update keeps them" || bad "update grants"
for other in 'Notes|Eve' 'Notes|' 'Game|Ann'; do
	ownapp "${other%|*}" "${other#*|}" 1.0
	launch own
	[ "$lrc" = 0 ] && args_are "--
own
run.sh" && ok "grants: none for another app ($other)" || bad "another app's grants ($other)"
done
ownapp Notes "$long  " 1.0
owned own "$(tag Notes "$long")"
launch own
[ "$lrc" = 0 ] && granted own && ok "grants: a long Author is hashed by its first 63 bytes" ||
	bad "long Author grants"
owned own ''
launch own
[ "$lrc" = 0 ] && ! grep -qx -- --display "$T/args" &&
	ok "grants: an empty app= is nobody's" || bad "empty app="
# the app= line that cannot be read is not "no line": refused, as the grants
mkdir -p "$T/awkfail"
printf '#!/bin/sh\ncase "$*" in *"/^app=/"*) exit 1 ;; esac\nexec "%s/bin/awk" "$@"\n' \
	"$T" > "$T/awkfail/awk"
chmod +x "$T/awkfail/awk"
owned own "$(tag Other Eve)"
launch own PATH="$T/awkfail:$T/bin:$T/bb:/usr/bin:/bin"
[ "$lrc" = 3 ] && [ ! -f "$T/args" ] && grep -q "cannot read" "$LOGF" &&
	ok "grants: a failed read of app= refuses the start" || bad "app= read failure (rc $lrc)"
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
# the value's grammar is security.c's parse_int(): blanks round the number
printf 'version=1\nchild=0 \n' > "$T/boot/x7game/security"
launch rooty
grep -qx -- --root "$T/args" && ok "child=0 with a trailing blank: off, as the frontend reads it" ||
	bad "child=0 with a trailing blank (the drift the helper removed)"
printf 'version=1\nchild= 0\r\n' > "$T/boot/x7game/security"
launch rooty
grep -qx -- --root "$T/args" && ok "child= 0 (blank and CR): off" || bad "child= 0"
printf 'child=1\nchild=\n' > "$T/boot/x7game/security"
launch rooty
! grep -qx -- --root "$T/args" && ok "child= then an empty child=: the 1 stands (the line does not parse)" ||
	bad "child=1 then child="
printf 'child=0 # off\n' > "$T/boot/x7game/security"
launch rooty
! grep -qx -- --root "$T/args" && ok "child=0 with a comment: not an integer, child mode" ||
	bad "child=0 with a comment"
printf 'child=1\nchild=0x\n' > "$T/boot/x7game/security"
launch rooty
! grep -qx -- --root "$T/args" && ok "child= unparseable: no root" ||
	bad "child= garbage"
# a crash between the rename's halves: only security.tmp is there, and the
# launcher must read it (x7-usb-shell and x7-usb-gadget already did)
rm -f "$T/boot/x7game/security"
printf 'child=1\n' > "$T/boot/x7game/security.tmp"
launch rooty
! grep -qx -- --root "$T/args" && ok "only security.tmp (child=1): no root" ||
	bad "root with a security.tmp"
printf 'child=0\n' > "$T/boot/x7game/security.tmp"
launch rooty
grep -qx -- --root "$T/args" && ok "only security.tmp (child=0): root" ||
	bad "root with a security.tmp saying 0"
rm -f "$T/boot/x7game/security.tmp"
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
printf 'theme=dark\nlanguage=ar\n' > "$CFG"
look "settings: Arabic is a language (docs/RTL-PLAN.md 5)" dark ar
rm -f "$CFG"
printf 'ar\n' > "$T/boot/x7game/language"
look "boot copy: Arabic" dark ar
# every language the frontend offers (tools/i18n/gen.py LANGS) reaches the
# box as itself; a language it does not know is still the default
for l in en pt-BR zh-CN ru de it fr es ja ar id tl vi th cnr uk; do
	printf 'theme=dark\nlanguage=%s\n' "$l" > "$CFG"
	look "settings: $l passes as itself" dark "$l"
done
printf 'theme=dark\nlanguage=xx\n' > "$CFG"
look "settings: an unknown language is the default" dark en
rm -f "$CFG"
for l in id tl vi th cnr uk; do
	printf '%s\n' "$l" > "$T/boot/x7game/language"
	look "boot copy: $l" dark "$l"
done
printf 'ja\n' > "$T/boot/x7game/language"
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
# the other shape the pid file takes: the app's own process under
# /share/apps (x7-sandbox writes its child's pid there when x7-launch was a
# process group leader). x7-hwmon's app_pid_live() counts it; so must this.
# (The path is $T's: the x7-launch copy above has every /share from its
# sources rewritten to $T/share, the app_running rule included.)
cat > "$T/argv0.c" <<EOF
/* starts itself again with argv[0] = "$T/share/apps/hello/run.sh" and
 * sleeps: the cmdline x7-sandbox leaves in /run/x7-app.pid then */
#include <unistd.h>

int main(int argc, char **argv)
{
	char *av[] = { "$T/share/apps/hello/run.sh", "30", 0 };

	(void)argv;
	if (argc > 1) {
		sleep(30);
		return 0;
	}
	execv("/proc/self/exe", av);
	return 1;
}
EOF
if gcc -std=gnu11 -Wall -Wextra -O2 -o "$T/argv0" "$T/argv0.c"; then
	"$T/argv0" &
	appsh=$!
	sleep 0.2
	echo "$appsh" > "$T/run/x7-app.pid"
	launch hello
	[ "$lrc" = 4 ] &&
		ok "a pid whose command line is an app under /share/apps blocks too" ||
		bad "the /share/apps shape of the pid file was not seen (rc $lrc)"
	kill "$appsh" 2>/dev/null
	wait "$appsh" 2>/dev/null
else
	bad "could not build the /share/apps stand-in"
fi

printf '#!/bin/sh\nexit 1\n' > "$T/bin/mountpoint"
launch hello
[ "$lrc" = 3 ] && ok "no data partition: refused" || bad "no /share"
printf '#!/bin/sh\nexit 0\n' > "$T/bin/mountpoint"

# The accent for the emulators' pill: x7-launch exports X7_OSD_FILL,
# _TRACK and _TEXT from /run/x7-accent.state, only when all three are
# exactly RRGGBB; else none (and none that came from the caller)
accent_env() {	# accent_env <fill> <track> <text>: what the launch exported
	local got
	got=$(grep -E '^X7_OSD_(FILL|TRACK|TEXT)=' "$T/env" 2>/dev/null | sort | tr '\n' ' ')
	[ "$got" = "${1:+X7_OSD_FILL=$1 X7_OSD_TEXT=${3:-} X7_OSD_TRACK=${2:-} }" ] ||
		{ echo "accent: got '$got', want '${1:-} ${2:-} ${3:-}'"; return 1; }
}
A=$T/run/x7-accent.state
printf 'fill=0A84FF\ntrack=1c1c1e\ntext=FFFFFF\n' > "$A"
launch hello
[ "$lrc" = 0 ] && accent_env 0A84FF 1c1c1e FFFFFF &&
	ok "accent: all three exported as given" || bad "accent: a good file"
printf 'text=F0F0F4\nfill=6A5EE0\ntrack=2C2C33' > "$A"	# any order, no last line end
launch hello
accent_env 6A5EE0 2C2C33 F0F0F4 && ok "accent: any order, no final line end" ||
	bad "accent: order"
rm -f "$A"
launch hello X7_OSD_FILL=123456 X7_OSD_TRACK=123456 X7_OSD_TEXT=123456
[ "$lrc" = 0 ] && accent_env && ! grep -q "x7-accent" "$LOGF" &&
	ok "accent: no file, no variables (not even the caller's)" || bad "accent: no file"
for bad_file in 'fill=#0A84FF\ntrack=1C1C1E\ntext=FFFFFF\n' \
	'fill=0A84F\ntrack=1C1C1E\ntext=FFFFFF\n' \
	'fill=0A84FFF\ntrack=1C1C1E\ntext=FFFFFF\n' \
	'fill=0A84FG\ntrack=1C1C1E\ntext=FFFFFF\n' \
	'fill=0A84FF\r\ntrack=1C1C1E\r\ntext=FFFFFF\r\n' \
	'fill = 0A84FF\ntrack=1C1C1E\ntext=FFFFFF\n' \
	'fill=0A84FF\ntrack=1C1C1E\n' \
	''; do
	printf "$bad_file" > "$A"
	launch hello
	if ! { [ "$lrc" = 0 ] && accent_env &&
	       grep -q "x7-accent.state is not three RRGGBB" "$LOGF"; }; then
		bad "accent: a bad file was used ($(printf '%s' "$bad_file" | head -c 40))"
		accent_bad=1
	fi
done
[ "${accent_bad:-0}" = 0 ] &&
	ok "accent: a bad file (#, 5 or 7 digits, not hex, CRLF, spaces, a key missing, empty) is ignored and logged"
accent_bad=0
rm -f "$A"

# B2: in child mode RetroArch's own menu stays shut (its Load Content
# would start a blocked game) and nothing is saved into the parent's
# retroarch.cfg; outside it, no such file at all
LOCK='config_save_on_exit = "false"
input_menu_toggle = "nul"
input_menu_toggle_btn = "nul"
input_menu_toggle_axis = "nul"
input_menu_toggle_mbtn = "nul"
input_close_content = "nul"
input_close_content_btn = "nul"
input_close_content_axis = "nul"
input_close_content_mbtn = "nul"
input_menu_toggle_gamepad_combo = "0"
input_autodetect_enable = "false"
quit_on_close_content = "1"
load_dummy_on_core_shutdown = "false"
pause_on_disconnect = "false"
network_cmd_enable = "false"
menu_show_load_content = "false"
menu_show_load_core = "false"
content_show_history = "false"
content_show_playlists = "false"'
has_lock() {	# the profile RetroArch started with holds every lock line
	local l
	[ -f "$T/ra-profile" ] || return 1
	printf '%s\n' "$LOCK" | while IFS= read -r l; do
		grep -qxF -- "$l" "$T/ra-profile" || { echo "missing: $l"; exit 1; }
	done
}
appended() { grep -A1 -x -- --appendconfig "$T/ra-args" 2>/dev/null | tail -n 1; }
launch_game
[ "$lrc" = 0 ] && [ -f "$T/ra-args" ] && [ ! -e "$T/ra-profile" ] &&
	[ "$(appended)" = "$T/usrshare/x7game/retroarch-fixed.cfg" ] &&
	ok "RetroArch, not child mode: no profile config, the menu as usual" ||
	{ cat "$T/out"; bad "RetroArch outside child mode (rc $lrc, append '$(appended)')"; }
launch_game X7_SAVE_PROFILE=kid
[ "$lrc" = 0 ] && has_lock &&
	grep -qx "savefile_directory = \"$T/share/saves-kid\"" "$T/ra-profile" &&
	[ "$(appended)" = "$T/usrshare/x7game/retroarch-fixed.cfg|$T/run/x7-profile.cfg" ] &&
	! grep -qx -- --load-menu-on-error "$T/ra-args" &&
	ok "RetroArch, save profile: its folders, the menu shut, nothing saved, a failed load quits" ||
	{ cat "$T/ra-profile" 2>/dev/null; bad "RetroArch child profile (rc $lrc)"; }
launch_game X7_SAVE_PROFILE='bad word!'
[ "$lrc" = 0 ] && has_lock && ! grep -q '^savefile_directory' "$T/ra-profile" &&
	ok "RetroArch, an invalid save profile: still child mode, the parent's folders" ||
	{ cat "$T/ra-profile" 2>/dev/null; bad "RetroArch with a bad profile (rc $lrc)"; }
printf 'version=1\nchild=1\n' > "$T/boot/x7game/security"
launch_game
[ "$lrc" = 0 ] && has_lock && ! grep -q '^savefile_directory' "$T/ra-profile" &&
	ok "RetroArch, child mode without a profile: the menu shut, the parent's folders" ||
	{ cat "$T/ra-profile" 2>/dev/null; bad "RetroArch child mode from the security file (rc $lrc)"; }
printf 'version=1\nchild=0\n' > "$T/boot/x7game/security"
launch_game
[ "$lrc" = 0 ] && [ ! -e "$T/ra-profile" ] &&
	ok "RetroArch, child=0: no profile config" || bad "RetroArch with child=0"

# The app tiles (the emulators' own menus load any game): never for a
# child, exit 6 before anything starts; outside child mode as before, and
# a game in the same emulator still starts in child mode
tile_refused() {	# <app>: refused with exit 6, nothing started, said so
	[ "$lrc" = 6 ] && [ ! -e "$T/ra-args" ] && [ ! -e "$T/pc-args" ] &&
		[ ! -e "$T/xf-args" ] &&
		grep -qx "X7 Game: app $1: not started: not available in child mode" "$LOGF" &&
		grep -q "not available in child mode" "$T/out"
}
for a in retroarch pcsx4all files; do
	printf 'version=1\nchild=1\n' > "$T/boot/x7game/security"
	launch_tile $a
	tile_refused $a && ok "--app $a, child=1: refused (exit 6), nothing started" ||
		{ cat "$T/out"; bad "--app $a in child mode (rc $lrc)"; }
	rm -f "$T/boot/x7game/security"
	launch_tile $a X7_SAVE_PROFILE=kid
	tile_refused $a && ok "--app $a, a save profile: refused (exit 6)" ||
		bad "--app $a with a save profile (rc $lrc)"
	launch_tile $a X7_SAVE_PROFILE='bad word!'
	tile_refused $a && ok "--app $a, an invalid save profile: refused (exit 6)" ||
		bad "--app $a with a bad profile (rc $lrc)"
	printf 'version=1\nchild=0\n' > "$T/boot/x7game/security"
	launch_tile $a
	if [ "$lrc" = 0 ] && { [ -e "$T/ra-args" ] || [ -e "$T/pc-args" ] || [ -e "$T/xf-args" ]; }; then
		ok "--app $a, child=0: started as before"
	else
		cat "$T/out"; bad "--app $a with child=0 (rc $lrc)"
	fi
done
grep -qx -- --menu "$T/ra-args" 2>/dev/null || launch_tile retroarch
grep -qx -- --menu "$T/ra-args" && ok "--app retroarch outside child mode opens its menu" ||
	bad "--app retroarch without --menu"
# the game form is no way to the File Manager: only "--app files" carries
# the child-mode refusal, so "files" as an emulator is a usage error (2),
# in child mode or not, and nothing starts
for cm in 1 0; do
	printf 'version=1\nchild=%s\n' $cm > "$T/boot/x7game/security"
	rm -f "$T/xf-args"
	env -i PATH="$T/bin:$T/bb:/usr/bin:/bin" $LSH "$T/x7-launch" files \
		"$T/share/roms/foo.zip" > "$T/out" 2>&1
	lrc=$?
	[ "$lrc" = 2 ] && [ ! -e "$T/xf-args" ] &&
		ok "x7-launch files <game>, child=$cm: a usage error (2), the File Manager not started" ||
		{ cat "$T/out"; bad "x7-launch files <game> child=$cm (rc $lrc)"; }
done
env -i PATH="$T/bin:$T/bb:/usr/bin:/bin" $LSH "$T/x7-launch" files > "$T/out" 2>&1
lrc=$?
[ "$lrc" = 2 ] && [ ! -e "$T/xf-args" ] &&
	ok "x7-launch files (no game): a usage error (2)" ||
	bad "x7-launch files alone (rc $lrc)"
rm -f "$T/boot/x7game/security"
printf 'version=1\nchild=1\n' > "$T/boot/x7game/security"
launch_game
[ "$lrc" = 0 ] && [ -e "$T/ra-args" ] && has_lock &&
	ok "child=1: a game in RetroArch still starts (with the menu shut)" ||
	bad "child=1: the game did not start (rc $lrc)"
mkdir -p "$T/share/roms/psx"
: > "$T/share/roms/psx/game.cue"
rm -f "$T/pc-args"
env -i PATH="$T/bin:$T/bb:/usr/bin:/bin" $LSH "$T/x7-launch" pcsx4all \
	"$T/share/roms/psx/game.cue" > "$T/out" 2>&1
lrc=$?
[ "$lrc" = 0 ] && grep -qx -- -iso "$T/pc-args" 2>/dev/null &&
	ok "child=1: a game in PCSX4All still starts" ||
	{ cat "$T/out"; bad "child=1: the PCSX4All game did not start (rc $lrc)"; }
rm -f "$T/boot/x7game/security"

# A game in a sub-folder of its system's folder (a category of the Games
# page) keeps its saves and states in a folder of its own: RetroArch sorts
# them by the content's folder name, so "Favorites" in two systems, or a
# game folder named like a system, would share them (and slot 99, which
# Resume and the Switcher use). A game at the top of its system's folder
# keeps saves/<system>/ exactly.
launch_rom() {	# launch_rom <emulator> <rom> [env...]; sets lrc
	local emu=$1 rom=$2
	shift 2
	rm -f "$T/ra-args" "$T/pc-args" "$T/ra-profile" "$T/ra-nested" \
		"$T/run/x7-profile.cfg" "$T/run/x7-nested.cfg"
	env -i PATH="$T/bin:$T/bb:/usr/bin:/bin" "$@" $LSH "$T/x7-launch" \
		"$emu" "$rom" > "$T/out" 2>&1
	lrc=$?
}
has_nested() {	# <dir>: the nested config gives the game this save folder
	[ -f "$T/ra-nested" ] &&
	grep -qx "savefile_directory = \"$1\"" "$T/ra-nested" &&
	grep -qx "savestate_directory = \"$1\"" "$T/ra-nested" &&
	grep -qx 'sort_savefiles_by_content_enable = "false"' "$T/ra-nested" &&
	grep -qx 'sort_savestates_by_content_enable = "false"' "$T/ra-nested" &&
	[ -d "$1" ]
}
NSV=$T/share/saves
rm -rf "$NSV" "$T/share/saves-kid"	# (this part runs once for each shell)
mkdir -p "$T/share/roms/snes/Favorites" "$T/share/roms/psx/Favorites" \
	"$T/share/roms/snes/MGS" "$T/share/roms/psx/PcOnly" \
	"$T/share/roms/snes/A/B/C/D"
: > "$T/share/roms/snes/Favorites/Sonic.sfc"
: > "$T/share/roms/psx/Favorites/Sonic.sfc"
: > "$T/share/roms/snes/MGS/Game.cue"
: > "$T/share/roms/psx/PcOnly/Game.cue"
: > "$T/share/roms/snes/A/B/C/D/deep.sfc"
launch_rom snes9x "$T/share/roms/snes/game.sfc"
[ "$lrc" = 0 ] && [ ! -e "$T/ra-nested" ] && [ ! -d "$NSV/.folders" ] &&
	[ "$(appended)" = "$T/usrshare/x7game/retroarch-fixed.cfg" ] &&
	ok "a game at the top of its system's folder: saves where they were, no nested config" ||
	{ cat "$T/out"; echo "appended: $(appended)"; ls -a "$NSV"; ls "$T/ra-nested" 2>&1
	  bad "top-level game saves (rc $lrc)"; }
launch_rom snes9x "$T/share/roms/snes/Favorites/Sonic.sfc"
[ "$lrc" = 0 ] && has_nested "$NSV/.folders/snes/Favorites" &&
	[ "$(appended)" = "$T/usrshare/x7game/retroarch-fixed.cfg|$T/run/x7-nested.cfg" ] &&
	ok "a game in a folder: its own save and state folder, sorting by content off" ||
	{ cat "$T/ra-nested" 2>/dev/null; bad "nested game saves (rc $lrc)"; }
launch_rom snes9x "$T/share/roms/psx/Favorites/Sonic.sfc"
[ "$lrc" = 0 ] && has_nested "$NSV/.folders/psx/Favorites" &&
	[ -d "$NSV/.folders/snes/Favorites" ] &&
	ok "the same folder and file names in another system: another folder" ||
	{ cat "$T/ra-nested" 2>/dev/null; bad "nested game saves, two systems (rc $lrc)"; }
launch_rom snes9x "$T/share/roms/snes/A/B/C/D/deep.sfc"
[ "$lrc" = 0 ] && has_nested "$NSV/.folders/snes/A/B/C/D" &&
	ok "a game four folders down: the whole path" ||
	{ cat "$T/ra-nested" 2>/dev/null; bad "nested game saves, four deep (rc $lrc)"; }
# The per-system picture default: a small non-4:3 system (GBA) runs with
# /run/x7-scale.cfg appended right after retroarch-fixed.cfg (sharp-bilinear:
# video_scale_integer off, video_smooth on), a game in a sub-folder of it
# too; any other system gets no scaling config and a stale one is removed
mkdir -p "$T/share/roms/gba/Favorites"
: > "$T/libretro/gpsp_libretro.so"
: > "$T/share/roms/gba/game.gba"
: > "$T/share/roms/gba/Favorites/Sonic.gba"
launch_rom gpsp "$T/share/roms/gba/game.gba"
[ "$lrc" = 0 ] &&
	[ "$(appended)" = "$T/usrshare/x7game/retroarch-fixed.cfg|$T/run/x7-scale.cfg" ] &&
	grep -qx 'video_scale_integer = "false"' "$T/run/x7-scale.cfg" &&
	grep -qx 'video_smooth = "true"' "$T/run/x7-scale.cfg" &&
	grep -qx '# X7 Game: sharp-bilinear scaling for gba (small screen), made by x7-launch' \
		"$T/run/x7-scale.cfg" &&
	ok "GBA: the sharp-bilinear config is appended after the fixed config" ||
	{ cat "$T/out"; echo "appended: $(appended)"; ls -l "$T/run/x7-scale.cfg" 2>&1
	  cat "$T/run/x7-scale.cfg" 2>/dev/null; bad "GBA scaling config (rc $lrc)"; }
launch_rom gpsp "$T/share/roms/gba/Favorites/Sonic.gba"
[ "$lrc" = 0 ] &&
	[ "$(appended)" = "$T/usrshare/x7game/retroarch-fixed.cfg|$T/run/x7-scale.cfg|$T/run/x7-nested.cfg" ] &&
	ok "GBA in a sub-folder: still sharp-bilinear, before the nested saves config" ||
	{ cat "$T/out"; echo "appended: $(appended)"; bad "GBA sub-folder scaling config (rc $lrc)"; }
launch_rom gpsp "$T/share/roms/gba/game.gba" X7_SAVE_PROFILE=kid
[ "$lrc" = 0 ] &&
	[ "$(appended)" = "$T/usrshare/x7game/retroarch-fixed.cfg|$T/run/x7-scale.cfg|$T/run/x7-profile.cfg" ] &&
	ok "GBA with a save profile: the profile config comes after the scaling config" ||
	{ cat "$T/out"; echo "appended: $(appended)"; bad "GBA profile scaling config (rc $lrc)"; }
launch_rom snes9x "$T/share/roms/snes/game.sfc"
[ "$lrc" = 0 ] && [ "$(appended)" = "$T/usrshare/x7game/retroarch-fixed.cfg" ] &&
	[ ! -e "$T/run/x7-scale.cfg" ] &&
	ok "SNES after GBA: no scaling config, the stale one removed (integer default)" ||
	{ cat "$T/out"; echo "appended: $(appended)"; bad "SNES scaling config (rc $lrc)"; }
: > "$T/run/x7-scale.cfg"
launch_rom gpsp "$T/share/roms/./gba/game.gba"
[ "$lrc" = 0 ] && [ "$(appended)" = "$T/usrshare/x7game/retroarch-fixed.cfg" ] &&
	[ ! -e "$T/run/x7-scale.cfg" ] &&
	ok "an odd path to a GBA game: no scaling config (integer default)" ||
	{ cat "$T/out"; echo "appended: $(appended)"; bad "odd-path GBA scaling config (rc $lrc)"; }
: > "$T/run/x7-scale.cfg"
launch_tile retroarch
[ "$lrc" = 0 ] && [ "$(appended)" = "$T/usrshare/x7game/retroarch-fixed.cfg" ] &&
	[ ! -e "$T/run/x7-scale.cfg" ] &&
	ok "--app retroarch: no scaling config, a stale one removed" ||
	{ cat "$T/out"; echo "appended: $(appended)"; bad "--app retroarch scaling config (rc $lrc)"; }
# a former top-level game folder: its saves under saves/<folder>/ are
# copied (never moved) on the first start, the files of that game only, and
# what is already in the new folder is kept
mkdir -p "$NSV/MGS"
printf 'old' > "$NSV/MGS/Game.srm"
printf 'oldstate' > "$NSV/MGS/Game.state"
printf 'oldpos' > "$NSV/MGS/Game.state99"
printf 'oldpng' > "$NSV/MGS/Game.state99.png"
printf 'other' > "$NSV/MGS/Other.srm"
launch_rom snes9x "$T/share/roms/snes/MGS/Game.cue"
[ "$lrc" = 0 ] && has_nested "$NSV/.folders/snes/MGS" &&
	[ "$(cat "$NSV/.folders/snes/MGS/Game.srm")" = old ] &&
	[ "$(cat "$NSV/.folders/snes/MGS/Game.state99")" = oldpos ] &&
	[ -f "$NSV/.folders/snes/MGS/Game.state" ] &&
	[ -f "$NSV/.folders/snes/MGS/Game.state99.png" ] &&
	[ ! -e "$NSV/.folders/snes/MGS/Other.srm" ] &&
	[ "$(cat "$NSV/MGS/Game.srm")" = old ] &&
	[ -f "$NSV/MGS/Game.state99" ] &&
	ok "a former top-level game folder: its saves, states and position copied, none moved" ||
	{ ls -la "$NSV/.folders/snes/MGS"; cat "$T/out"; bad "copy of the old saves (rc $lrc)"; }
printf 'new' > "$NSV/.folders/snes/MGS/Game.srm"
rm -f "$NSV/.folders/snes/MGS/Game.state"
launch_rom snes9x "$T/share/roms/snes/MGS/Game.cue"
[ "$lrc" = 0 ] && [ "$(cat "$NSV/.folders/snes/MGS/Game.srm")" = new ] &&
	ok "a save already in the new folder is not overwritten by the old one" ||
	bad "the old save came over the new one (rc $lrc)"
# the child profile: the same, one root down
launch_rom snes9x "$T/share/roms/snes/MGS/Game.cue" X7_SAVE_PROFILE=kid
[ "$lrc" = 0 ] && has_nested "$T/share/saves-kid/.folders/snes/MGS" &&
	[ ! -e "$T/share/saves-kid/.folders/snes/MGS/Game.srm" ] &&
	[ "$(appended)" = "$T/usrshare/x7game/retroarch-fixed.cfg|$T/run/x7-profile.cfg|$T/run/x7-nested.cfg" ] &&
	[ ! -d "$NSV/.folders/snes/MGS-kid" ] &&
	ok "the child profile: saves-kid/.folders/<system>/<path>, after the profile's config" ||
	{ cat "$T/ra-nested" 2>/dev/null; bad "nested game saves, child profile (rc $lrc)"; }
mkdir -p "$T/share/saves-kid/MGS"
printf 'kidold' > "$T/share/saves-kid/MGS/Game.srm"
# (the start above was the first one of this game, and its marker is there:
# this is a first start again)
rm -f "$T/share/saves-kid/.folders/snes/MGS/.x7-copied.Game"
launch_rom snes9x "$T/share/roms/snes/MGS/Game.cue" X7_SAVE_PROFILE=kid
[ "$lrc" = 0 ] &&
	[ "$(cat "$T/share/saves-kid/.folders/snes/MGS/Game.srm")" = kidold ] &&
	[ "$(cat "$NSV/.folders/snes/MGS/Game.srm")" = new ] &&
	ok "the child's old saves are copied into the child's folder, not the parent's" ||
	bad "the child's saves came wrong (rc $lrc)"
# PCSX4All keeps its own save folder: nothing of this
launch_rom pcsx4all "$T/share/roms/psx/PcOnly/Game.cue"
[ "$lrc" = 0 ] && grep -qx -- -iso "$T/pc-args" 2>/dev/null &&
	[ ! -e "$T/ra-nested" ] && [ ! -e "$T/run/x7-nested.cfg" ] &&
	[ ! -e "$NSV/.folders/psx/PcOnly" ] &&
	ok "PCSX4All: no nested config, no folder made" ||
	bad "PCSX4All was touched by the nested saves (rc $lrc)"
# a path that is not plain gets no folder (nothing outside saves/ is made)
mkdir -p "$T/share/roms/snes/x"
: > "$T/share/roms/snes/x/y.sfc"
launch_rom snes9x "$T/share/roms/snes/x/../x/y.sfc"
[ "$lrc" = 0 ] && [ ! -e "$T/ra-nested" ] && [ ! -d "$NSV/.folders/snes/x" ] &&
	ok "a path with .. : no nested folder" ||
	bad "a path with .. was taken (rc $lrc)"
# a "." system part, and a control character (a newline would write a line
# of its own into the config): no nested folder either
mkdir -p "$T/share/roms/snes/x"
launch_rom snes9x "$T/share/roms/./snes/x/y.sfc"
[ "$lrc" = 0 ] && [ ! -e "$T/ra-nested" ] &&
	[ ! -e "$NSV/.folders/snes/x" ] &&
	ok "a path with a . part: no nested folder" ||
	bad "a path with a . part was taken (rc $lrc)"
NLD="$T/share/roms/snes/Nl
Inj"
mkdir -p "$NLD"
: > "$NLD/g.sfc"
launch_rom snes9x "$NLD/g.sfc"
[ "$lrc" = 0 ] && [ ! -e "$T/ra-nested" ] && [ ! -e "$T/run/x7-nested.cfg" ] &&
	ok "a newline in the path: no nested config (no line injected)" ||
	bad "a newline in the path was taken (rc $lrc)"
rm -rf "$NLD"
# RetroArch writes the config in force back when it quits (config_save_on_exit):
# the "false" a nested game ran with must not stay in retroarch.cfg and send
# every other game's saves to saves/<game>.* (retroarch-fixed.cfg says "true"
# again, in the first file appended; the later nested one wins for its game)
launch_rom snes9x "$T/share/roms/snes/Favorites/Sonic.sfc"
RC=$T/share/system/retroarch/retroarch.cfg
[ "$lrc" = 0 ] && [ "$(cat "$T/ra-sort")" = 'sort_savefiles_by_content_enable = "false"
sort_savestates_by_content_enable = "false"' ] &&
	grep -qx 'sort_savefiles_by_content_enable = "false"' "$RC" &&
	ok "a nested game runs with sorting off, and RetroArch's quit wrote that into retroarch.cfg" ||
	{ cat "$T/ra-sort"; grep sort_ "$RC"; bad "nested game: sort keys (rc $lrc)"; }
launch_rom snes9x "$T/share/roms/snes/game.sfc"
[ "$lrc" = 0 ] && [ "$(cat "$T/ra-sort")" = 'sort_savefiles_by_content_enable = "true"
sort_savestates_by_content_enable = "true"' ] &&
	[ ! -e "$T/ra-nested" ] &&
	ok "the next top-level game still sorts by content, whatever the file kept" ||
	{ cat "$T/ra-sort"; grep sort_ "$RC"; bad "top-level game after a nested one: sort keys (rc $lrc)"; }
launch_rom snes9x "$T/share/roms/snes/Favorites/Sonic.sfc"
[ "$lrc" = 0 ] && grep -q '^sort_savefiles_by_content_enable = "false"' "$T/ra-sort" &&
	ok "and a nested game after that has it off again" ||
	bad "nested game after a top-level one: sort keys (rc $lrc)"
# the old saves are copied once: files deleted since (in Storage) stay gone,
# and the marker is no save of the game's
mkdir -p "$T/share/roms/snes/Once" "$NSV/Once"
: > "$T/share/roms/snes/Once/Game.sfc"
printf 'o1' > "$NSV/Once/Game.srm"
printf 'o2' > "$NSV/Once/Game.state"
launch_rom snes9x "$T/share/roms/snes/Once/Game.sfc"
[ "$lrc" = 0 ] && [ "$(cat "$NSV/.folders/snes/Once/Game.srm")" = o1 ] &&
	[ -e "$NSV/.folders/snes/Once/.x7-copied.Game" ] &&
	[ -z "$(ls -A "$NSV/.folders/snes/Once" | grep '^\.x7-copy\.')" ] &&
	ok "the old saves are copied, a marker says so, no temporary file is left" ||
	{ ls -la "$NSV/.folders/snes/Once"; bad "copy once: first launch (rc $lrc)"; }
rm -f "$NSV/.folders/snes/Once/Game.srm" "$NSV/.folders/snes/Once/Game.state"
launch_rom snes9x "$T/share/roms/snes/Once/Game.sfc"
[ "$lrc" = 0 ] && [ ! -e "$NSV/.folders/snes/Once/Game.srm" ] &&
	[ ! -e "$NSV/.folders/snes/Once/Game.state" ] &&
	ok "saves deleted in Storage do not come back from the old folder" ||
	bad "the deleted saves came back (rc $lrc)"
# the copies are on the card before the marker says they are: a sync runs
# with the new save there and no marker yet
mkdir -p "$T/share/roms/snes/Synced" "$NSV/Synced"
: > "$T/share/roms/snes/Synced/G.sfc"
printf 's' > "$NSV/Synced/G.srm"
rm -f "$T/sync-log"
cat > "$T/bin/sync" <<EOF
#!/bin/sh
d=$NSV/.folders/snes/Synced
[ -e "\$d/G.srm" ] && [ ! -e "\$d/.x7-copied.G" ] && echo before-marker >> "$T/sync-log"
exit 0
EOF
chmod +x "$T/bin/sync"
launch_rom snes9x "$T/share/roms/snes/Synced/G.sfc"
rm -f "$T/bin/sync"
[ "$lrc" = 0 ] && [ -e "$NSV/.folders/snes/Synced/.x7-copied.G" ] &&
	grep -q before-marker "$T/sync-log" 2>/dev/null &&
	ok "the copied saves are synced before the marker is written" ||
	bad "the marker was written without a sync of the copies (rc $lrc)"
# each copy is on the card before it gets the save's name: after a power
# cut a half-written file under that name would be kept as the save
mkdir -p "$T/share/roms/snes/Named" "$NSV/Named"
: > "$T/share/roms/snes/Named/G.sfc"
printf 's' > "$NSV/Named/G.srm"
rm -f "$T/sync-log"
cat > "$T/bin/sync" <<EOF
#!/bin/sh
d=$NSV/.folders/snes/Named
ls "\$d"/.x7-copy.* >/dev/null 2>&1 && [ ! -e "\$d/G.srm" ] && echo before-rename >> "$T/sync-log"
exit 0
EOF
chmod +x "$T/bin/sync"
launch_rom snes9x "$T/share/roms/snes/Named/G.sfc"
[ "$lrc" = 0 ] && [ -e "$NSV/.folders/snes/Named/G.srm" ] &&
	grep -q before-rename "$T/sync-log" 2>/dev/null &&
	ok "a copied save is synced before it gets its name" ||
	bad "a copy was renamed without a sync (rc $lrc)"
# and a sync that fails: no save under its name, no marker, tried again
mkdir -p "$T/share/roms/snes/Failed" "$NSV/Failed"
: > "$T/share/roms/snes/Failed/G.sfc"
printf 's' > "$NSV/Failed/G.srm"
printf '#!/bin/sh\nexit 1\n' > "$T/bin/sync"
launch_rom snes9x "$T/share/roms/snes/Failed/G.sfc"
rm -f "$T/bin/sync"
d=$NSV/.folders/snes/Failed
[ "$lrc" = 0 ] && [ ! -e "$d/G.srm" ] && [ ! -e "$d/.x7-copied.G" ] &&
	! ls "$d"/.x7-copy.* >/dev/null 2>&1 &&
	ok "a sync that fails: no copy under the save's name, no marker" ||
	bad "a copy that was never synced was kept (rc $lrc)"
# only a folder that sat at the top of the system's folder lends its saves:
# Cat2/Sub2/Game must not take saves/Sub2/Game.* (another folder's)
mkdir -p "$T/share/roms/snes/Cat2/Sub2" "$NSV/Sub2"
: > "$T/share/roms/snes/Cat2/Sub2/Game.sfc"
printf 'mine?' > "$NSV/Sub2/Game.srm"
launch_rom snes9x "$T/share/roms/snes/Cat2/Sub2/Game.sfc"
[ "$lrc" = 0 ] && has_nested "$NSV/.folders/snes/Cat2/Sub2" &&
	[ ! -e "$NSV/.folders/snes/Cat2/Sub2/Game.srm" ] &&
	[ -f "$NSV/Sub2/Game.srm" ] &&
	ok "a folder two down borrows no top-level folder's saves" ||
	bad "an unrelated folder's saves were copied (rc $lrc)"
if [ "$(id -u)" != 0 ]; then
	# a read-only or full card: the game starts as before (the folder's
	# name's saves), it is not refused
	mkdir -p "$T/share/roms/snes/Ro" "$NSV/.folders/snes"
	: > "$T/share/roms/snes/Ro/g.sfc"
	chmod 555 "$NSV/.folders/snes"
	launch_rom snes9x "$T/share/roms/snes/Ro/g.sfc"
	chmod 755 "$NSV/.folders/snes"
	[ "$lrc" = 0 ] && [ ! -e "$T/ra-nested" ] && [ -f "$T/ra-args" ] &&
		grep -q 'cannot create .*/\.folders/snes/Ro' "$LOGF" &&
		ok "the folder cannot be made: the game starts without it, the log says why" ||
		{ cat "$T/out"; bad "unwritable saves folder (rc $lrc)"; }
	# a copy that fails leaves no temporary file
	mkdir -p "$T/share/roms/snes/Bad" "$NSV/Bad"
	: > "$T/share/roms/snes/Bad/G.sfc"
	printf 'x' > "$NSV/Bad/G.srm"
	chmod 000 "$NSV/Bad/G.srm"
	launch_rom snes9x "$T/share/roms/snes/Bad/G.sfc"
	chmod 600 "$NSV/Bad/G.srm"
	[ "$lrc" = 0 ] && has_nested "$NSV/.folders/snes/Bad" &&
		[ ! -e "$NSV/.folders/snes/Bad/G.srm" ] &&
		[ -z "$(ls -A "$NSV/.folders/snes/Bad" | grep '^\.x7-copy\.')" ] &&
		ok "a save that cannot be read: not copied, no temporary file, the game starts" ||
		{ ls -la "$NSV/.folders/snes/Bad"; bad "failed copy (rc $lrc)"; }
	# and no marker, so the next start tries again (a full card)
	[ ! -e "$NSV/.folders/snes/Bad/.x7-copied.G" ] &&
		ok "a copy that failed leaves no marker" ||
		bad "marker written after a failed copy"
	launch_rom snes9x "$T/share/roms/snes/Bad/G.sfc"
	[ "$lrc" = 0 ] && [ "$(cat "$NSV/.folders/snes/Bad/G.srm")" = x ] &&
		[ -e "$NSV/.folders/snes/Bad/.x7-copied.G" ] &&
		ok "the next start copies it, then writes the marker" ||
		{ ls -la "$NSV/.folders/snes/Bad"; bad "retry after a failed copy (rc $lrc)"; }
fi
rm -f "$T/boot/x7game/security"
port_dry_runs
}

# --- x7-launch --port (docs/PORTS-PLAN.md) ---------------------------------
PT=$T/share/roms/ports
mkdir -p "$PT"
# the ports on the test card: a libretro one with its content, a native
# one with arguments, one whose game files are missing, one whose program
# is not for the console
mkp() {	# mkp <id> <type> <binary> <elf kind> [members after "binary"]
	rm -rf "${PT:?}/$1"
	mkdir -p "$PT/$1/$(dirname "$3")"
	python3 "$MKELF" "$PT/$1/$3" "$4"
	printf '{"id": "%s", "name": "Port %s", "launch": {"type": "%s", "binary": "%s"%s}}' \
		"$1" "$1" "$2" "$3" "${5:-}" > "$PT/$1/config.json"
}
mkp lr libretro core.so lib ', "content": "data/game.dat"'
mkdir -p "$PT/lr/data"
: > "$PT/lr/data/game.dat"
mkp nat native bin/nat exec ', "args": ["--data", "$(id) ; x"]'
mkp miss native prog exec '}, "required_file_sets": [["data/need.dat"]], "x": {'
mkp x86 native prog x86
mkp tbl native bin/tbl exec
# X7 Game's table of what each run.sh sets (the image's, here the test's)
cat > "$T/usrshare/x7game/ports.txt" <<'EOF'
# the test's table
lr	private=maps
lr	env=IGNORED=1
lr	cwd=ignored
tbl	private=games
tbl	cwd=gamedata
tbl  home=home
tbl	mkdir=home/.cfg
tbl	env=FOO={port}/data
tbl	env=TWO=a b
   # a comment, indented
tbl	args=-b game.dcb *
nat	args=-x never
other	env=NOT=mine
tblx	env=NOT=mine
EOF
launch_port() {	# launch_port <id> [env...]; sets lrc
	local id=$1
	shift
	rm -f "$T/args" "$T/env" "$T/run/x7-port.cfg" "$T/run/x7-emu.port" "$T/run/x7-app.pid"
	timeout 20 env -i PATH="$T/bin:$T/bb:/usr/bin:/bin" "$@" $LSH "$T/x7-launch" --port "$id" \
		> "$T/out" 2>&1
	lrc=$?
}
port_cfg_has() {	# every line of $1 in /run/x7-port.cfg
	printf '%s\n' "$1" | while IFS= read -r l; do
		grep -qxF -- "$l" "$T/run/x7-port.cfg" 2>/dev/null ||
			{ echo "x7-port.cfg lacks: $l"; exit 1; }
	done
}
port_refused() {	# port_refused <rc> <id> <log text> <name>
	if [ "$lrc" = "$1" ] && ! [ -f "$T/args" ] && ! [ -e "$T/run/x7-emu.port" ] &&
	   grep -q -- "X7 Game: port $2: not started: .*$3" "$LOGF"; then
		ok "$4 (exit $1)"
	else
		echo "rc=$lrc"; cat "$T/out"; cat "$LOGF" 2>/dev/null
		bad "$4"
	fi
}
SV=$T/share/saves/ports
port_dry_runs() {
	echo "-- x7-launch --port --"
	launch_port lr
	if [ "$lrc" = 0 ] && args_are "--port
libretro
--private
maps
--ra-config
user
--
lr
core.so
data/game.dat" && port_cfg_has "config_save_on_exit = \"false\"
savefile_directory = \"$SV/lr\"
savestate_directory = \"$SV/lr\"
screenshot_directory = \"$SV/lr/screenshots\"
system_directory = \"$PT/lr\"
core_options_path = \"$SV/lr/retroarch-core-options.cfg\"
cheat_database_path = \"$SV/lr/cheats\"
rgui_browser_directory = \"$PT/lr\"
cache_directory = \"/tmp\"" && ! grep -q '^input_menu_toggle' "$T/run/x7-port.cfg"; then
		ok "a libretro port: RetroArch in the box, its folders, the menu as for games, the table's private= only (its cwd= and env= are for native ports)"
	else
		cat "$T/out"; cat "$T/run/x7-port.cfg" 2>/dev/null; bad "a libretro port (rc $lrc)"
	fi
	[ "$(cat "$T/run/x7-emu.port" 2>/dev/null)" = "$(printf 'id=lr\ntype=libretro')" ] &&
		[ -s "$T/run/x7-app.pid" ] && ! [ -e "$T/run/x7-emu.app" ] &&
		ok "/run/x7-emu.port says id and type, the pid is written, no x7-emu.app" ||
		bad "the run files of a port"
	grep -qx "X7 Game: port lr (libretro): Port lr" "$LOGF" &&
		ok "the log names the port" || bad "the log's first line for a port"
	[ -f "$T/share/system/retroarch/retroarch.cfg" ] &&
		ok "the user's RetroArch config is checked (made) as for games" ||
		bad "no user RetroArch config made"

	launch_port lr X7_SAVE_PROFILE=kid
	[ "$lrc" = 0 ] && args_are "--port
libretro
--saves-profile
kid
--private
maps
--ra-config
user
--
lr
core.so
data/game.dat" && port_cfg_has "savefile_directory = \"$T/share/saves-kid/ports/lr\"
$LOCK" && ok "a libretro port with a save profile: the child's folders, the menu shut" ||
		{ cat "$T/run/x7-port.cfg" 2>/dev/null; bad "libretro port, save profile (rc $lrc)"; }
	printf 'version=1\nchild=1\n' > "$T/boot/x7game/security"
	launch_port lr
	[ "$lrc" = 0 ] && port_cfg_has "savefile_directory = \"$SV/lr\"
$LOCK" && ok "child=1, nothing listed: the port starts, its menu shut" ||
		bad "libretro port in child mode (rc $lrc)"
	rm -f "$T/boot/x7game/security"

	launch_port nat
	[ "$lrc" = 0 ] && args_are '--port
native
--
nat
bin/nat
--data
$(id) ; x' && ! [ -e "$T/run/x7-port.cfg" ] &&
		ok "a native port: its program and arguments as they are, no RetroArch config" ||
		bad "a native port (rc $lrc)"
	[ "$(cat "$T/run/x7-emu.port" 2>/dev/null)" = "$(printf 'id=nat\ntype=native')" ] &&
		ok "/run/x7-emu.port for a native port" || bad "x7-emu.port (native)"
	launch_port nat X7_SAVE_PROFILE=kid
	[ "$lrc" = 0 ] && grep -qx -- --saves-profile "$T/args" &&
		ok "a native port with a save profile: --saves-profile" || bad "native, profile"
	launch_port tbl
	[ "$lrc" = 0 ] && args_are "--port
native
--private
games
--cwd
gamedata
--home
home
--mkdir
home/.cfg
--env
FOO=$PT/tbl/data
--env
TWO=a b
--
tbl
bin/tbl
-b
game.dcb
*" && ok "the table: its settings for this port only, {port} filled in, its arguments unglobbed" ||
		bad "the table's settings (rc $lrc)"
	grep -q "X7 Game: port tbl: X7 Game's settings: private=games cwd=gamedata" "$LOGF" &&
		ok "the table's settings are in the log" || bad "the log of the table's settings"

	# a game already running: exit 4, nothing touched - the running
	# port's /run/x7-emu.port stays
	launch_port lr
	printf 'id=running\ntype=native\n' > "$T/run/x7-emu.port"
	: > "$T/pidof-yes"
	rm -f "$T/args"
	timeout 20 env -i PATH="$T/bin:$T/bb:/usr/bin:/bin" $LSH "$T/x7-launch" --port nat \
		> "$T/out" 2>&1
	lrc=$?
	rm -f "$T/pidof-yes"
	[ "$lrc" = 4 ] && ! [ -f "$T/args" ] &&
		[ "$(cat "$T/run/x7-emu.port")" = "$(printf 'id=running\ntype=native')" ] &&
		ok "a port started while a game runs: exit 4, the running port's /run/x7-emu.port kept" ||
		{ cat "$T/out"; bad "a second start (rc $lrc)"; }

	# refusals: nothing started, said in the log, no x7-emu.port (also
	# not the last port's)
	for id in Bad ../lr a..b x. -x "$(printf 'a%.0s' $(seq 33))"; do
		printf 'id=lr\ntype=libretro\n' > "$T/run/x7-emu.port"
		rm -f "$T/args"
		timeout 20 env -i PATH="$T/bin:$T/bb:/usr/bin:/bin" $LSH "$T/x7-launch" --port "$id" \
			> "$T/out" 2>&1
		lrc=$?
		port_refused 7 "$id" "the id" "the id '$id'"
	done
	launch_port x86
	port_refused 7 x86 "launch.binary: not a 32-bit" "a port whose program is not MIPS"
	launch_port nothere
	port_refused 7 nothere "no port folder" "a port that is not on the card"
	launch_port miss
	port_refused 8 miss "game files missing: data/need.dat" "a port without its game files"
	rm -f "$WORK/x7-portcfg.away"
	mv "$WORK/x7-portcfg" "$WORK/x7-portcfg.away"
	launch_port lr
	mv "$WORK/x7-portcfg.away" "$WORK/x7-portcfg"
	port_refused 7 lr "could not be checked" "no x7-portcfg: refused, not started unchecked"

	# child mode: the parent's lists, as for a game (system "ports",
	# game "ports/<id>")
	sec() { printf "$1" > "$T/boot/x7game/security"; }
	sec 'version=1\nchild=1\nblock_sys=ports\n'
	launch_port nat
	port_refused 6 nat "not available in child mode" "child mode, the Ports system blocked"
	sec 'version=1\nchild=1\nmode=block\n  block_game=ports/nat\r\nblock_game=ports/lr\n'
	launch_port nat
	port_refused 6 nat "not available in child mode" "child mode, this port blocked (CRLF, blanks)"
	sec 'version=1\nchild=1\nblock_game=ports/lr\nblock_game=nes/ports/nat\n'
	launch_port nat
	[ "$lrc" = 0 ] && ok "child mode, another port blocked: this one starts" ||
		bad "child mode block list (rc $lrc)"
	sec 'version=1\nchild=1\nmode=allow\nallow_game=ports/lr\n'
	launch_port nat
	port_refused 6 nat "not available in child mode" "child mode allow: a port not listed"
	launch_port lr
	[ "$lrc" = 0 ] && ok "child mode allow: the listed port starts" || bad "allow_game (rc $lrc)"
	sec 'version=1\nchild=1\nmode=allow\nallow_sys=ports\nallow_hide_game=ports/nat\n'
	launch_port nat
	port_refused 6 nat "not available in child mode" "child mode allow: the system, this port hidden"
	launch_port lr
	[ "$lrc" = 0 ] && ok "child mode allow: the system allowed, its other ports start" ||
		bad "allow_sys (rc $lrc)"
	# security.c's sec_game_visible: the hide wins over the port's own
	# allow_game too, not only over allow_sys
	sec 'version=1\nchild=1\nmode=allow\nallow_game=ports/nat\nallow_hide_game=ports/nat\n'
	launch_port nat
	port_refused 6 nat "not available in child mode" "child mode allow: allow_game and the hide for the same port"
	sec 'version=1\nchild=1\nblock_game=ports/nat\n'
	launch_port nat
	port_refused 6 nat "not available in child mode" "no mode line: the lists read as block"
	# take_line() cuts a line at its first CR and compares the value
	# verbatim: "ports/nat\rjunk" is ports/nat, "ports/nat " is not
	sec 'version=1\nchild=1\nblock_game=ports/nat\rjunk\n'
	launch_port nat
	port_refused 6 nat "not available in child mode" "a CR in the middle of the line: as take_line reads it"
	sec 'version=1\nchild=1\nblock_game=ports/nat \n'
	launch_port nat
	[ "$lrc" = 0 ] && ok "a trailing blank in the value: another value, no match" ||
		bad "trailing blank in block_game (rc $lrc)"
	sec 'version=1\nchild=0\nblock_sys=ports\n'
	launch_port nat
	[ "$lrc" = 0 ] && ok "child=0: the lists do not apply" || bad "child=0 (rc $lrc)"
	launch_port nat X7_SAVE_PROFILE=kid
	port_refused 6 nat "not available in child mode" "a save profile is child mode: the lists apply"
	rm -f "$T/boot/x7game/security"
	mkdir "$T/boot/x7game/security"
	launch_port nat
	port_refused 6 nat "not available in child mode" "an unreadable security file lets no port through"
	rmdir "$T/boot/x7game/security"
	launch_port nat X7_SAVE_PROFILE=kid
	[ "$lrc" = 0 ] && ok "a save profile, no security file: nothing listed, the port starts" ||
		bad "profile without a security file (rc $lrc)"
	# only the .tmp a crash left behind: sec_init reads it, so the second
	# lock must too (the frontend blocked the tile from it)
	printf 'version=1\nchild=1\nblock_game=ports/nat\n' > "$T/boot/x7game/security.tmp"
	launch_port nat
	port_refused 6 nat "not available in child mode" "only security.tmp, this port blocked"
	printf 'version=1\nchild=1\n' > "$T/boot/x7game/security.tmp"
	launch_port nat
	[ "$lrc" = 0 ] && ok "only security.tmp, nothing listed: the port starts" ||
		bad "security.tmp without lists (rc $lrc)"
	rm -f "$T/boot/x7game/security.tmp"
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
sed -e "s|/run/x7-app.pid|$T/run/x7-app.pid|g" \
	-e "s|/usr/libexec/x7-apppid.sh|$REPO/br2-external/board/r36sx/overlay&|g" "$GAMES" > "$T/S90x7games"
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

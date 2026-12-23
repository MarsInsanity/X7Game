# f_apps.sh - a card app: its manifest app.conf, its grants file
# /boot/x7game/apps/<id>.perms and its folder's fingerprint.
#
# Readers: apps.c (read_user_app: the Apps tab; ua_conf_get), appperm.c
# (appperm_conf, appperm_load, appperm_read, appperm_fingerprint), batpage.c
# (manifest_name) and x7-launch (ua_manifest and the size/NUL checks before
# it, ua_grants with the app= check, ua_folder_sum and the fp line). The
# common answer of a manifest or grant value is x7-launch's under sh: it "is
# the authority at run time" (appperm.c).
#
# No grant case depends on whether appperm_read() then WRITES the file, so
# the table also holds where an unreadable or cut file is left alone.

reason I-lang "the Apps tab shows Name.<lang>; grants, the log and the Battery page keep Name"
reason I-cut "struct app keeps 15 bytes of Version and 31 of Author for the screen"
reason I-refused "root=refused is the frontend's own word; x7-launch knows only root=1"
reason I-link "a link at the grants file: x7-launch refuses the start, the frontend reads no grant (both fail closed)"
reason F17 "a CR inside a line (or two at its end): apps.c allows any CR and lists the app, x7-launch refuses it as a control character"
reason F18 "duplicate keys: apps.c judges every line (a bad earlier Name or Entry, Args counted over all lines), x7-launch only the last"
reason F19 "appperm_conf() cuts a line at 599 bytes, x7-launch reads it whole: other Args, so another fingerprint"
reason F20 "appperm_conf() keeps 255 bytes of Permissions: the ones past them are not offered"
reason F21 "batpage.c takes the first line starting 'Name=' as it is: no blanks round =, no last-wins, blanks at the end kept"
reason F22 "ua_conf_get() (the app page's Description) wants 'Key=' at the start of the line"
reason F23 "apps.c does not check MinVersion's form: the app is listed, x7-launch refuses it"
reason F24 "appperm.c trims blanks round keys and values, x7-launch's ua_grants and app= line do not (the frontend itself writes none)"
reason F25 "a later value that is not a grant: appperm.c keeps the earlier one, x7-launch takes the last"
reason F26 "appperm_read() reads the first 4096 bytes of the grants file, x7-launch all of it"
reason F27 "a NUL byte: appperm.c stops there, awk goes on"
reason F28 "a DEL in a file name: appperm.c gives no fingerprint, ua_folder_sum does"
reason F29 "ua_folder_sum also limits the space the files take (du, 33792 KiB); appperm.c counts bytes only: the frontend says 'granted', the launch boxes the app"
reason F30 "appperm.c stops 16 folders deep, ua_folder_sum has no depth limit"
reason F31 "appperm_load() cuts a Permissions item to 31 bytes before it trims it: a word behind many blanks is not offered, and a longer unknown one can read as a known one; x7-launch trims the whole item"

LAUNCH=$OVL/usr/libexec/x7-launch-userapp.sh
AR=$W/apps		# the fake card: share/apps/demo, boot/x7game
APPD=$AR/share/apps/demo
CONF=$APPD/app.conf
PERMS=$AR/boot/x7game/apps/demo.perms

# ------------------------------------------------ x7-launch's three readers
MANI=$W/ua-mani.sh
cat >"$MANI" <<'EOF'
userapp=demo
ua_refuse() { printf 'verdict=[refuse]\n'; exit 0; }
EOF
extract_fn "$LAUNCH" ua_manifest "$MANI"
awk '/^\tUA_DIR=\/share\/apps\/\$userapp$/ { on = 1 }
	on { print }
	on && /case "\$ua_status" in/ { last = 1 }
	on && last && /^\tesac$/ { found = 1; exit }
	END { exit !found }' "$LAUNCH" >"$W/mani.tmp" || {
	echo "FAIL: x7-launch's manifest block is not where the test looks"
	exit 1
}
cat "$W/mani.tmp" >>"$MANI"
rewrite "$MANI" "UA_DIR=/share/apps/" "UA_DIR=$AR/share/apps/"
rewrite "$MANI" "test -L /share/apps " "test -L $AR/share/apps "
FPS=$W/ua-fp.sh
cp "$MANI" "$FPS"
cat >>"$MANI" <<'EOF'
printf 'verdict=[ok]\n'
EOF
extract "$LAUNCH" '^		ua_tag=\$\(printf' 'sha256sum\)$' "$MANI"
cat >>"$MANI" <<'EOF'
args=
n=0
for a in "$ua_a1" "$ua_a2" "$ua_a3" "$ua_a4"; do
	n=$((n + 1))
	test "$n" -le "$ua_nargs" && args=$args${args:+|}$a
done
perms=$(for p in $ua_perms; do echo "$p"; done | LC_ALL=C sort | tr '\n' ' ')
printf 'name=[%s]\nauthor=[%s]\nver=[%s]\nentry=[%s]\nargs=[%s]\n' \
	"$ua_name" "$ua_author" "$ua_version" "$ua_entry" "$args"
printf 'root=[%s]\nperms=[%s]\ntag=[%s]\n' "$ua_wants_root" "${perms% }" "${ua_tag%% *}"
EOF
# the fingerprint: the Args line, the two length limits, the folder, the hash
extract_fn "$LAUNCH" ua_folder_sum "$FPS"
extract "$LAUNCH" '^		ua_argline=$' '^		done$' "$FPS"
extract "$LAUNCH" '^		elif test "\$\(printf .%s. "\$ua_author"' '\-gt 31; then$' "$W/fp.if"
rewrite "$W/fp.if" "elif test" "if test"
cat "$W/fp.if" >>"$FPS"
echo 'echo none' >>"$FPS"
extract "$LAUNCH" '^		elif ! ua_dirsum=\$\(ua_folder_sum' 'then$' "$FPS"
echo 'echo none' >>"$FPS"
echo 'else' >>"$FPS"
extract "$LAUNCH" '^			fp=\$\(printf' '^			fp=\$\{fp%% \*\}$' "$FPS"
printf 'echo "$fp"\nfi\n' >>"$FPS"

GRS=$W/ua-grants.sh
cat >"$GRS" <<EOF
userapp=demo
UA_BOOT=$AR/boot/x7game
ua_refuse() { echo refused; exit 0; }
EOF
extract_fn "$LAUNCH" ua_grants "$GRS"
extract "$LAUNCH" '^	g_root=0 g_author=' '^	fi$' "$GRS"
cat >>"$GRS" <<'EOF'
echo "root=${g_root:-0} author=${g_author:--} ${g_games:--} ${g_saves:--} ${g_photos:--} ${g_music:--} ${g_video:--} ${g_books:--} ${g_other:--} ${g_display:-0} ${g_input:-0} ${g_audio:-0} ${g_settings:-0}"
EOF

ap_card() {
	rm -rf "$AR"
	mkdir -p "$APPD" "$AR/boot/x7game/apps"
}

# ------------------------------------------------------------- the manifest
BASE='Id=demo\nName=Demo App\nAuthor=me\nEntry=run.sh\nVersion=1.0\n'
APPS_R=(list conf $(shell_readers launch) batname)

# fills COL["<reader> <column>"]; batname has a name column only
mani_answers() {
	local s r line out

	COL=()
	out=$(X7FE_ROOT=$AR "$BIN/apps" "$AR/share/apps" demo 2>"$W/err")
	while IFS= read -r line; do
		case $line in
		list=skip) COL["list verdict"]="[refuse]" ;;
		list=ok) COL["list verdict"]="[ok]" ;;
		name=* | ver=* | author=* | root=*)
			COL["list ${line%%=*}"]="[${line#*=}]"
			;;
		get.*)
			line=${line#get.}
			COL["confget ${line%%=*}"]="[${line#*=}]"
			;;
		esac
	done <<<"$out"
	out=$(X7FE_ROOT=$AR "$BIN/perm" conf demo 2>"$W/err")
	while IFS= read -r line; do
		case $line in
		*=*) COL["conf ${line%%=*}"]="[${line#*=}]" ;;
		esac
	done <<<"$out"
	for s in "${SHELLS[@]}"; do
		out=$(sh_run "$s" "$MANI" 2>"$W/err.$s")
		while IFS= read -r line; do
			case $line in
			*=\[*) COL["launch.$s ${line%%=*}"]=${line#*=} ;;
			esac
		done <<<"$out"
	done
	COL["batname name"]="[$("$BIN/batname" "$CONF" 2>"$W/err")]"
}

# man_judge <case> <ok|refuse> [<column>:<override>]...
man_judge() {
	local name=$1 verdict=$2 col spec
	local -a over

	shift 2
	mani_answers
	for col in verdict name author ver entry args root perms tag; do
		case $col in
		verdict) READERS=(list $(shell_readers launch)) ;;
		name) READERS=("${APPS_R[@]}") ;;
		author | ver | root) READERS=(list conf $(shell_readers launch)) ;;
		*) READERS=(conf $(shell_readers launch)) ;;
		esac
		# a folder apps.c skips has no values (its verdict is judged)
		if [ "$col" != verdict ] && [ "${COL["list verdict"]-}" = "[refuse]" ] &&
		   [ "${READERS[0]}" = list ]; then
			READERS=("${READERS[@]:1}")
		fi
		over=()
		for spec in "$@"; do
			[ "${spec%%:*}" = "$col" ] && over+=("${spec#*:}")
		done
		take "$col"
		if [ "$col" = verdict ]; then
			judge "$name [verdict]" "[$verdict]" "${over[@]}"
		elif [ "$verdict" = ok ]; then
			judge "$name [$col]" "${COL["launch.sh $col"]-none}" "${over[@]}"
		fi
	done
}

man() {	# man <case> <app.conf, printf %b> <ok|refuse> [overrides]
	local name=$1 text=$2

	shift 2
	ap_card
	printf '%b' "$text" >"$CONF"
	man_judge "$name" "$@"
}

family "apps/manifest" "${APPS_R[@]}"

man "a plain manifest" "${BASE}Args=-a b\nRoot=ask\nPermissions=display,input,storage.games\n" ok
man "CRLF" 'Id=demo\r\nName=Demo App\r\nAuthor=me\r\nEntry=run.sh\r\nVersion=1.0\r\nPermissions=display,input\r\n' ok
man "blanks and tabs round keys and values" '  Id = demo \n\tName\t=\tDemo App \nAuthor = me\n Entry= run.sh\nVersion =1.0\n' ok \
	name:batname@F21="[-]"
man "no final newline" 'Id=demo\nName=Demo App\nAuthor=me\nVersion=1.0\nEntry=run.sh' ok
man "comments and lines with no =" "# Name=No\n  # Entry=../x\njunk line\n${BASE}" ok
man "duplicate Name and Entry: the last wins" "${BASE}Name=Second\nEntry=bin/two\n" ok \
	name:batname@F21="[Demo App]"
man "duplicate Version and Author" "${BASE}Version=2.0\nAuthor=you\n" ok
man "duplicate Entry: a bad one, then a good one" "Id=demo\nName=Demo App\nEntry=../x\nEntry=run.sh\n" ok \
	verdict:list@F18="[refuse]"
man "duplicate Name: too long, then short" "Id=demo\nName=$(printf '%070d' 0)\nName=Demo App\nEntry=run.sh\n" ok \
	verdict:list@F18="[refuse]" name:batname@F21="[$(printf '%047d' 0)]"
man "duplicate Args: 3 and 3" "${BASE}Args=a b c\nArgs=d e f\n" ok \
	verdict:list@F18="[refuse]"
man "a localised Name" "${BASE}Name.en=Local Name\nName.de=Anderer\n" ok \
	name:list@I-lang="[Local Name]"
man "a Name in UTF-8" 'Id=demo\nName=T\0303\0274r \0346\0227\0245\nAuthor=m\0303\0251\nEntry=run.sh\n' ok
man "empty Version and Author" 'Id=demo\nName=Demo App\nAuthor=\nVersion=\nEntry=run.sh\n' ok
man "no Id" 'Name=Demo App\nEntry=run.sh\n' refuse
man "another Id" 'Id=other\nName=Demo App\nEntry=run.sh\n' refuse
man "no Name" 'Id=demo\nEntry=run.sh\n' refuse
man "an empty Name" 'Id=demo\nName=\nEntry=run.sh\n' refuse
man "a Name of 64 bytes" "Id=demo\nName=$(printf '%064d' 0)\nEntry=run.sh\n" ok \
	name:batname@F21="[$(printf '%047d' 0)]"
man "a Name of 65 bytes" "Id=demo\nName=$(printf '%065d' 0)\nEntry=run.sh\n" refuse
man "a key of 33 bytes" "${BASE}$(printf '%033d' 0)=1\n" refuse
man "no Entry" 'Id=demo\nName=Demo App\n' refuse
for e in /abs ../x a//b -x 'a b' dir/ ./run "$(printf '%0121d' 0)"; do
	man "Entry=${e:0:12}" "Id=demo\nName=Demo App\nEntry=$e\n" refuse
done
man "an Entry of 120 bytes in folders" "Id=demo\nName=Demo App\nEntry=bin/$(printf '%0116d' 0)\n" ok
man "4 Args with many blanks" "${BASE}Args= a \t b   c\td \n" ok
man "5 Args" "${BASE}Args=a b c d e\n" refuse
man "an argument of 256 bytes" "${BASE}Args=$(printf '%0256d' 0)\n" ok
man "an argument of 257 bytes" "${BASE}Args=$(printf '%0257d' 0)\n" refuse
man "an Args line over 599 bytes" "${BASE}Args=$(printf '%0200d %0200d %0200d %0200d' 1 2 3 4)\n" ok \
	args:conf@F19="[$(printf '%0200d|%0200d|%0192d' 1 2 0)]"
man "a Version of 32 bytes" "Id=demo\nName=Demo App\nEntry=run.sh\nVersion=$(printf '%032d' 0)\n" ok \
	ver:list@I-cut="[$(printf '%015d' 0)]" ver:conf@I-cut="[$(printf '%031d' 0)]"
man "an Author of 64 bytes" "Id=demo\nName=Demo App\nEntry=run.sh\nAuthor=$(printf '%064d' 0)\n" ok \
	author:list@I-cut="[$(printf '%031d' 0)]" author:conf@I-cut="[$(printf '%063d' 0)]"
man "permissions: unknown and repeated words" "${BASE}Permissions=display,banana,display,,storage.saves,network\n" ok
man "permissions with a blank after the comma" "${BASE}Permissions=display, input, storage.music\n" ok
man "permissions with a blank before the comma" "${BASE}Permissions=display ,input\n" ok
man "permissions with tabs round the commas" "${BASE}Permissions=display\t,\tinput,\t storage.music\t,audio\n" ok
man "an empty permissions item" "${BASE}Permissions=display,,input\n" ok
man "an empty item of blanks" "${BASE}Permissions=, display, ,\t,input\n" ok
man "a comma and a blank at the end" "${BASE}Permissions=display, \n" ok
# (B n: n blanks) appperm_load() takes 31 bytes of an item, blanks and all
B() { printf '%*s' "$1" ''; }
man "an item of 31 bytes, blanks before the word" "${BASE}Permissions=display,$(B 26)input\n" ok
man "an item of 32 bytes, blanks before the word" "${BASE}Permissions=display,$(B 27)input\n" ok \
	perms:conf@F31="[display]"
man "an item of blanks past 31 bytes, then a word" "${BASE}Permissions=display,$(B 40)input\n" ok \
	perms:conf@F31="[display]"
man "a word with blanks past 31 bytes after it" "${BASE}Permissions=display,input$(B 40),audio\n" ok
man "an unknown word of 31 bytes between blanks" "${BASE}Permissions=display, $(printf '%031d' 0) ,input\n" ok
man "a known word, blanks, then more past 31 bytes" "${BASE}Permissions=input,display$(B 24)x\n" ok \
	perms:conf@F31="[display input]"
man "permissions past 255 bytes" "${BASE}Permissions=display,$(printf 'x,%.0s' $(seq 1 130))input\n" ok \
	perms:conf@F20="[display]"
man "Root=ask with blanks" "${BASE}Root = ask \n" ok
man "Root=yes" "${BASE}Root=yes\n" ok
man "MinVersion=1.2" "${BASE}MinVersion=1.2\n" ok
man "MinVersion that is no version" "${BASE}MinVersion=soon\n" refuse \
	verdict:list@F23="[ok]"
man "a control character" "${BASE}Description=a\01b\n" refuse
man "a DEL" "${BASE}Description=a\0177b\n" refuse
man "a CR inside a line" "${BASE}Description=a\rb\n" refuse \
	verdict:list@F17="[ok]"
man "two CRs at a line's end" 'Id=demo\r\r\nName=Demo App\r\r\nEntry=run.sh\r\r\n' refuse \
	verdict:list@F17="[ok]"
man "a NUL byte" "${BASE}\0\n" refuse
man "8192 bytes" "${BASE}#$(printf "%0$((8192 - $(printf '%b' "$BASE" | wc -c) - 2))d" 0)\n" ok
[ "$(wc -c <"$CONF")" = 8192 ] || fail "the 8192 byte manifest is $(wc -c <"$CONF") bytes"
man "8193 bytes" "${BASE}#$(printf "%0$((8193 - $(printf '%b' "$BASE" | wc -c) - 2))d" 0)\n" refuse
man "an empty file" '' refuse
ap_card
man_judge "no app.conf" refuse
ap_card
mkdir "$CONF"
man_judge "a folder in app.conf's place" refuse
ap_card
printf '%b' "$BASE" >"$AR/real.conf"
ln -s "$AR/real.conf" "$CONF"
man_judge "app.conf is a link" refuse
if [ "$(id -u)" != 0 ]; then
	ap_card
	printf '%b' "$BASE" >"$CONF"
	chmod 000 "$CONF"
	man_judge "an unreadable app.conf" refuse
	chmod 644 "$CONF"
fi
family_end

# the Description only apps.c reads: held to the manifest's line grammar
family "apps/description" confget
desc() {	# desc <case> <lines, printf %b> <want> [overrides]
	local name=$1 text=$2

	shift 2
	ap_card
	printf '%b' "$BASE$text" >"$CONF"
	mani_answers
	take Description
	judge "$name" "$@"
}
desc "as written" 'Description=A thing\n' "[A thing]"
desc "CRLF" 'Description=A thing\r\n' "[A thing]"
desc "blank after =" 'Description= A thing \n' "[A thing]"
desc "blank before =" 'Description = A thing\n' "[A thing]" confget@F22="[]"
desc "indented" '  Description=A thing\n' "[A thing]" confget@F22="[]"
family_end

# --------------------------------------------------------------- the grants
# the tag of "Demo App" by "me", as x7-launch made it above
ap_card
printf '%b' "$BASE" >"$CONF"
mani_answers
TAG=${COL["conf tag"]-}
TAG=${TAG#[}
TAG=${TAG%]}
[ "${#TAG}" = 64 ] || fail "no app= tag to test the grants with"
A64=$(printf 'a%.0s' $(seq 1 64))
NONE="root=0 author=- - - - - - - - 0 0 0 0"

# shellcheck disable=SC2046
family "apps/grants" fe $(shell_readers launch)

grant_answers() {
	local s

	for s in "${SHELLS[@]}"; do
		ANS[launch.$s]=$(XENV="ua_name=Demo_App ua_author=me" sh_run "$s" \
			"$W/ua-grants-run.sh" 2>"$W/err.$s")
	done
	# the frontend last and on a copy: it may write or remove the file
	copy_card "$AR" "$AR.fe"
	ANS[fe]=$(X7FE_ROOT=$AR.fe "$BIN/perm" grants demo 2>"$W/err")
}
# (XENV is words: the name's blank is put back inside)
{
	echo 'ua_name="Demo App"'
	cat "$GRS"
} >"$W/ua-grants-run.sh"

gcard() {
	ap_card
	printf '%b' "$BASE" >"$CONF"
}
grant() {	# grant <case> <perms, printf %b; %T is the tag> <want> [overrides]
	local name=$1 text=${2//%T/$TAG}

	shift 2
	gcard
	printf '%b' "$text" >"$PERMS"
	grant_answers
	judge "$name" "$@"
}

ALL="root=1 author=$A64 ro rw ro - - - - 1 1 1 1"
FULL="app=%T\nroot=1\nroot_author=$A64\nstorage.games=ro\nstorage.saves=rw\nstorage.photos=ro\ndisplay=1\ninput=1\naudio=1\nsettings=1\n"
grant "a full file" "$FULL" "$ALL"
grant "CRLF" "${FULL//\\n/\\r\\n}" "$ALL"
grant "no final newline" "app=%T\nstorage.games=rw\ndisplay=1" \
	"root=0 author=- rw - - - - - - 1 0 0 0"
grant "a file from before app=" "display=1\n" "root=0 author=- - - - - - - - 1 0 0 0"
grant "empty file" '' "$NONE"
grant "empty values" 'app=%T\nroot=\nroot_author=\nstorage.games=\ndisplay=\n' "$NONE"
grant "duplicate keys: the last wins" 'display=1\ndisplay=0\ninput=0\ninput=1\nstorage.games=ro\nstorage.games=rw\n' \
	"root=0 author=- rw - - - - - - 0 1 0 0"
grant "root refused" 'app=%T\nroot=refused\n' "$NONE" \
	fe@I-refused="root=refused author=- - - - - - - - 0 0 0 0"
grant "root=1 then root=0" 'root=1\nroot=0\n' "$NONE"
grant "values that are no grants" 'root=yes\nstorage.games=rwx\ndisplay=true\ninput=on\n' "$NONE"
grant "a root_author of 65 digits" "root_author=${A64}a\n" "$NONE"
grant "a root_author in capitals" "root_author=${A64//a/A}\n" "$NONE"
grant "a key in capitals" 'Display=1\n' "$NONE"
grant "a commented line" '#display=1\n  # input=1\n' "$NONE"
grant "blanks round =" 'app=%T\ndisplay = 1\n' "$NONE" \
	fe@F24="root=0 author=- - - - - - - - 1 0 0 0"
grant "a blank before the key" 'app=%T\n  display=1\n' "$NONE" \
	fe@F24="root=0 author=- - - - - - - - 1 0 0 0"
grant "a blank after the value" 'app=%T\nstorage.games=rw \n' "$NONE" \
	fe@F24="root=0 author=- rw - - - - - - 0 0 0 0"
grant "a value, 700 blanks, then more" "app=%T\ndisplay=1$(printf '%700s' '')x\n" "$NONE" \
	fe@F24="root=0 author=- - - - - - - - 1 0 0 0"
grant "a good value, then a bad one" "root_author=$A64\nroot_author=zz\nstorage.games=rw\nstorage.games=no\n" \
	"$NONE" fe@F25="root=0 author=$A64 rw - - - - - - 0 0 0 0"
grant "another app's file" 'app=0000\ndisplay=1\n' "$NONE"
grant "an empty app=" 'app=\ndisplay=1\n' "$NONE"
grant "two app= lines: ours last" 'app=0000\napp=%T\ndisplay=1\n' \
	"root=0 author=- - - - - - - - 1 0 0 0"
grant "two app= lines: ours first" 'app=%T\napp=0000\ndisplay=1\n' "$NONE"
grant "a blank after our app= value" 'app=%T \ndisplay=1\n' "$NONE" \
	fe@F24="root=0 author=- - - - - - - - 1 0 0 0"
grant "another app's app= line with a blank before it" ' app=0000\ndisplay=1\n' \
	"root=0 author=- - - - - - - - 1 0 0 0" fe@F24="$NONE"
grant "a NUL line, then more" 'app=%T\ndisplay=1\n\0\ninput=1\n' \
	"root=0 author=- - - - - - - - 1 1 0 0" \
	fe@F27="root=0 author=- - - - - - - - 1 0 0 0"
grant "more than 4096 bytes" "app=%T\ndisplay=1\n#$(printf '%04096d' 0)\ninput=1\n" \
	"root=0 author=- - - - - - - - 1 1 0 0" \
	fe@F26="root=0 author=- - - - - - - - 1 0 0 0"
grant "exactly 4096 bytes" "app=%T\n#$(printf '%04015d' 0)\ndisplay=1\n" \
	"root=0 author=- - - - - - - - 1 0 0 0"
[ "$(wc -c <"$PERMS")" = 4096 ] || fail "the 4096 byte grants file is $(wc -c <"$PERMS") bytes"
gcard
grant_answers
judge "no file at all" "$NONE"
gcard
mkdir "$PERMS"
grant_answers
judge "a folder in the file's place" "$NONE"
gcard
printf 'display=1\n' >"$AR/real.perms"
ln -s "$AR/real.perms" "$PERMS"
grant_answers
judge "a link in the file's place" "refused" fe@I-link="$NONE"
if [ "$(id -u)" != 0 ]; then
	gcard
	printf 'display=1\n' >"$PERMS"
	chmod 000 "$PERMS"
	grant_answers
	judge "an unreadable file" refused fe@I-link="$NONE"
	chmod 644 "$PERMS"
fi
# what the frontend itself writes, read by both
gcard
X7FE_ROOT=$AR "$BIN/perm" write demo >"$W/write.out" 2>&1 ||
	fail "appperm_write failed"
grant_answers
judge "a file as appperm_write() makes it" "root=1 author=$A64 ro rw ro rw ro rw ro 1 1 1 1"
family_end

# ----------------------------------------------------------- the fingerprint
# shellcheck disable=SC2046
family "apps/fingerprint" fe $(shell_readers launch)

# the answers as "hex" (the reference: x7-launch's under sh, else the
# frontend's), "other-hex" or "none"
fp() {	# fp <case> <hex|none> [overrides]: the folder as it is set up
	local s ref= r v out

	for s in "${SHELLS[@]}"; do
		ANS[launch.$s]=$(sh_run "$s" "$FPS" 2>"$W/err.$s" | tail -n 1)
		case ${ANS[launch.$s]} in
		'verdict=[refuse]') ANS[launch.$s]=none ;;
		esac
	done
	out=$(X7FE_ROOT=$AR "$BIN/perm" conf demo 2>"$W/err")
	case $out in
	conf=none) ANS[fe]=none ;;
	*) ANS[fe]=$(sed -n 's/^fp=//p' <<<"$out") ;;
	esac
	for r in launch.sh fe; do
		v=${ANS[$r]-}
		[ -z "$ref" ] && [[ $v =~ ^[0-9a-f]{64}$ ]] && ref=$v
	done
	for r in "${READERS[@]}"; do
		v=${ANS[$r]-}
		if [[ $v =~ ^[0-9a-f]{64}$ ]]; then
			[ "$v" = "$ref" ] && ANS[$r]=hex || ANS[$r]=other-hex
		fi
	done
	judge "$@"
}

fcard() {	# fcard [extra app.conf lines]: a plain app folder
	ap_card
	printf '%b' "$BASE${1:-}" >"$CONF"
	printf '#!/bin/sh\n' >"$APPD/run.sh"
}

fcard
fp "a plain folder" hex
fcard 'Args= -a \t b \n'
fp "Args with blanks and tabs" hex
fcard 'Version=2\nAuthor=you\n'
fp "duplicate Version and Author" hex
fcard
mkdir -p "$APPD/a" "$APPD/a-b" "$APPD/a.b" "$APPD/B" "$APPD/empty"
for f in a/x a-b/x a.b/x B/x _u 'sp ace' '-dash' '[b]' '*' 'x7-bad' \
	"$(printf 'T\303\274r')"; do
	echo "$f" >"$APPD/$f"
done
: >"$APPD/zero"
fp "nested folders and awkward names: one order" hex
fcard "Args=$(printf '%0200d %0200d %0200d %0200d' 1 2 3 4)\n"
fp "an Args line over 599 bytes" hex fe@F19=other-hex
fcard "Version=$(printf '%031d' 0)\nAuthor=$(printf '%063d' 0)\n"
fp "a Version of 31 and an Author of 63 bytes" hex
fcard "Version=$(printf '%032d' 0)\n"
fp "a Version of 32 bytes" none
fcard "Author=$(printf '%064d' 0)\n"
fp "an Author of 64 bytes" none
for bad in "$(printf 'n\nl')" 'back\slash' "$(printf 'ta\tb')"; do
	fcard
	: >"$APPD/$bad"
	fp "a name with a $(printf '%q' "$bad")" none
done
fcard
: >"$APPD/$(printf 'de\177l')"
fp "a name with a DEL" hex fe@F28=none
fcard
ln -s run.sh "$APPD/link"
fp "a link in the folder" none
fcard
mkfifo "$APPD/pipe"
fp "a fifo in the folder" none
if [ "$(id -u)" != 0 ]; then
	fcard
	echo x >"$APPD/secret"
	chmod 000 "$APPD/secret"
	fp "an unreadable file in the folder" none
	chmod 644 "$APPD/secret"
fi
fcard
for i in $(seq 1 998); do : >"$APPD/f$i"; done
fp "1000 files" hex
: >"$APPD/f999"
fp "1001 files" none
fcard
used=$(cat "$CONF" "$APPD/run.sh" | wc -c)
truncate -s $((33554432 - used)) "$APPD/big"
fp "32 MiB of files" hex
truncate -s $((33554432 - used + 1)) "$APPD/big"
fp "32 MiB and a byte" none
fcard
head -c 32769 /dev/zero >"$W/32k"
for i in $(seq 1 998); do cp "$W/32k" "$APPD/f$i"; done
if [ "$(du -sk "$APPD" | cut -f1)" -gt 33792 ]; then
	fp "under 32 MiB of bytes, over 33 MiB on disk" none fe@F29=hex
else
	x7_skip "the fingerprint's on-disk limit (this file system's blocks are too small to show it)"
fi
fcard
d=$APPD
for i in $(seq 1 16); do d=$d/d; done
mkdir -p "$d"
: >"$d/x"
fp "a file 16 folders down" hex
mkdir "$d/e"
: >"$d/e/x"
fp "a file 17 folders down" hex fe@F30=none
family_end

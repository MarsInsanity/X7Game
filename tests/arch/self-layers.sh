#!/bin/bash
# self-layers - check-layers.py's own test: a small tree of its own, which
# passes, then one mistake per rule, each of which must fail with that
# rule's message and nothing that is not about the mistake. The tree has its
# own map, list, parts table and constants, so nothing here follows the
# frontend's.
#
# Not tested because it is not stopped: two files that swap layers in
# layers.map keep the counts, and pass when no include breaks. A digest of
# the whole map in the check would stop it, at the price of a new unreadable
# number for every file added.
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
unset X7_SRC		# the tree's own sources
T=$(mktemp -d) || exit 1
trap 'rm -rf "$T"' EXIT
F=br2-external/package/x7-frontend/src
O=br2-external/common
A=tests/arch
rc=0
cases=0

# put <file of the clean tree> <line>...
put() {
	local f=$T/clean/$1
	shift
	mkdir -p "$(dirname "$f")"
	printf '%s\n' "$@" >"$f"
}

# ------------------------------------------------------------- the clean tree
put "$A/layers.map" \
	'store sysconf.c sysconf.h' \
	'draw gfx.c gfx.h theme.c' \
	'widgets toast.c' \
	'services games.c games.h launch.c launch_play.c' \
	'pages page.h app.h apps.c' \
	'shell nav.c nav.h main.c'
put "$A/layers.allow" \
	'games.c -> page.h' \
	'launch.c -> nav.h' \
	'toast.c declares games_init'
put docs/CONTRACTS.md \
	'<!-- parts:begin -->' \
	'' \
	'| Program | Its files |' \
	'|---|---|' \
	'| `x7-hwmon.c` | `x7-hwmon.c`, `hwmon-*.c` |' \
	'| `launch.c` | `launch.c`, `launch_*.c` |' \
	'' \
	'<!-- parts:end -->'
put "$F/sysconf.h" 'int sysconf_set(const char *key);'
put "$F/sysconf.c" '#include "sysconf.h"' \
	'int sysconf_set(const char *key) { return !key; }'
put "$F/gfx.h" 'void gfx_fill(void);'
put "$F/gfx.c" '#include <stdio.h>' '#include "gfx.h"' \
	'/* #include "games.h": a comment is not an include */' \
	'void gfx_fill(void) {}'
# (the one file of draw and widgets that writes the settings)
put "$F/theme.c" '#include "sysconf.h"' \
	'void theme_set(void) { sysconf_set("theme"); }'
put "$F/toast.c" '#include "gfx.h"' '#include "x7pos.h"' \
	'void games_init(void);' \
	'void toast(void) { gfx_fill(); games_init(); }'
put "$F/games.h" 'void games_init(void);'
put "$F/games.c" '#include "games.h"' '#include "page.h"' \
	'void games_init(void) {}'
put "$F/launch.c" '#include "games.h"' '#include "nav.h"' \
	'void launch(void) { nav_pop(); }'
# a part: the header launch.c has already, and launch.c's function by hand
put "$F/launch_play.c" '#include "nav.h"' \
	'void play(void)' '{' \
	'	void launch(void);' \
	'	launch();' \
	'}'
put "$F/page.h" 'void nav_pop(void);'
put "$F/app.h" 'extern int state;'
put "$F/apps.c" '#include "page.h"' '#include "app.h"' \
	'void apps(void) { nav_pop(); }'
put "$F/nav.h" '#include "page.h"'
put "$F/nav.c" '#include "nav.h"' 'void nav_pop(void) {}'
put "$F/main.c" '#include "app.h"' 'int state;' 'int main(void) { return 0; }'
put "$O/x7pos.h" 'int x7pos_key(void);'
put "$O/x7pos.c" '#include "x7pos.h"' 'int x7pos_key(void) { return 1; }'

# the check, with the tree's own numbers
python3 -B - "$HERE/check-layers.py" "$T/clean/$A/check-layers.py" <<'EOF' || exit 1
import re
import sys

text = open(sys.argv[1], encoding="utf-8").read()
for name, value in (
        ("ALLOW_MAX", "3"),
        ("LAYER_FILES", '{"store": 2, "draw": 3, "widgets": 1, "services": 4, '
                        '"pages": 3, "shell": 3}'),
        ("STORE_WRITERS", '{"theme.c"}')):
    old = r"^%s = (\{[^}]*\}|\d+)$" % name
    text, n = re.subn(old, lambda m: "%s = %s" % (name, value), text,
                      flags=re.M)
    if n != 1:
        sys.exit("FAIL: self-layers: check-layers.py has no line '%s = ...'" %
                 name)
open(sys.argv[2], "w", encoding="utf-8").write(text)
EOF

# ------------------------------------------------------------------ the cases
# t <what> <the rule's message, empty: it passes> <commands, run in a copy
#   of the clean tree> [<the other FAIL lines the same mistake brings>]
t() {
	local what=$1 want=$2 may=${4:-$2} out got
	cases=$((cases + 1))
	rm -rf "$T/case"
	cp -r "$T/clean" "$T/case"
	(cd "$T/case" && eval "$3") || {
		echo "FAIL: self-layers: $what: the tree could not be doctored"
		rc=1
		return
	}
	out=$(python3 -B "$T/case/$A/check-layers.py" 2>&1)
	got=$?
	if [ -z "$want" ]; then
		if [ "$got" = 0 ]; then
			echo "ok: self-layers: passes: $what"
			return
		fi
	elif [ "$got" != 0 ] &&
	    printf '%s\n' "$out" | grep '^FAIL: ' | grep -Eq -- "$want" &&
	    ! printf '%s\n' "$out" | grep '^FAIL: ' | grep -Evq -- "$want|$may"; then
		echo "ok: self-layers: fails: $what"
		return
	fi
	echo "FAIL: self-layers: $what: exit $got, wanted ${want:-a pass}; the check said:"
	printf '%s\n' "$out" | sed 's/^/    /'
	rc=1
}

add() {		# add <file> <line>
	mkdir -p "$(dirname "$1")" && printf '%s\n' "$2" >>"$1"
}

t "the clean tree" "" true

# layers
t "an upward include" 'gfx\.c \(draw\) includes "games\.h" \(services\)' \
	'add $F/gfx.c "#include \"games.h\""'
t "store includes drawing" 'sysconf\.c \(store\) includes "gfx\.h" \(draw\)' \
	'add $F/sysconf.c "#include \"gfx.h\""'
t "common includes the frontend" 'common/x7pos\.c \(common\) includes "games\.h"' \
	'add $O/x7pos.c "#include \"games.h\""'
t "a quoted include of nothing here" '"gone\.h", which is not in the frontend' \
	'add $F/gfx.c "#include \"gone.h\""'
t "a name in common and in the frontend" 'gfx\.h is in the frontend and in' \
	'add $O/gfx.h ""'

# the list
t "a listed include that is gone" 'games\.c -> page\.h, which is no violation' \
	'sed -i /page.h/d $F/games.c'
t "a line over ALLOW_MAX" 'has 4 lines, ALLOW_MAX is 3: the list only shrinks' \
	'add $F/gfx.c "#include \"games.h\"" && add $A/layers.allow "gfx.c -> games.h"'
t "ALLOW_MAX not lowered" 'lower ALLOW_MAX in check-layers\.py to 2' \
	'sed -i /page.h/d $F/games.c && sed -i /games\.c/d $A/layers.allow'
t "a line twice" 'layers\.allow: games\.c -> page\.h is listed twice' \
	'add $A/layers.allow "games.c -> page.h"'
t "a line that cannot be read" 'layers\.allow: cannot read' \
	'add $A/layers.allow "games.c page.h"'

# the map
t "a file in no layer" 'extra\.c has no layer' \
	'add $F/extra.c ""'
t "a file the map lists and is not there" 'lists apps\.c, which is not there' \
	'rm $F/apps.c'
t "a file listed twice" 'layers\.map: gfx\.h is listed twice' \
	'add $A/layers.map "draw gfx.h"'
t "an unknown layer" "unknown layer 'middle'" \
	'add $A/layers.map "middle zz.c"'
t "a file moved by the map alone" '(widgets|services) has .* LAYER_FILES' \
	'sed -i "s/^widgets toast.c/widgets/; s/^services /services toast.c /" $A/layers.map'

# declarations by hand
t "a prototype by hand" 'gfx\.c declares nav_pop by hand' \
	'add $F/gfx.c "void nav_pop(void);"'
t "an extern by hand" 'gfx\.c declares state by hand' \
	'add $F/gfx.c "extern int state;"'
t "an extern inside a function" 'gfx\.c declares state by hand' \
	'add $F/gfx.c "int peek(void) { extern int state; return state; }"'
t "a prototype inside a function" 'gfx\.c declares nav_pop by hand' \
	'add $F/gfx.c "void poke(void) { void nav_pop(void); nav_pop(); }"'
t "a common file declares the frontend's" 'common/x7pos\.c declares nav_pop by hand' \
	'add $O/x7pos.c "void nav_pop(void);"'
t "the C library's extern" "" \
	'add $F/gfx.c "extern char **environ;"'

# a program of several files
# (swapped with app.h, so that the counts stay)
t "a part in another layer than its first file" 'launch_play\.c is in pages and launch\.c' \
	'sed -i "s/ launch_play.c/ app.h/; s/ app.h apps.c/ launch_play.c apps.c/" $A/layers.map'
t "a header no part had, through a part" 'launch_play\.c \(services\) includes "app\.h" \(pages\)' \
	'add $F/launch_play.c "#include \"app.h\""'
t "a line that names a part" 'a part of launch\.c' \
	'sed -i "s/^launch.c /launch_play.c /" $A/layers.allow' \
	'includes "nav\.h"'
t "no parts table" 'no parts:begin' \
	'sed -i /parts:/d docs/CONTRACTS.md' \
	'launch_play\.c'
t "a parts row that cannot be read" 'CONTRACTS\.md: not two cells' \
	'sed -i "s/^<!-- parts:end -->/| a | b | c |\n&/" docs/CONTRACTS.md'

# the stored settings
t "drawing code writes a setting" 'toast\.c \(widgets\) writes the stored settings \(sysconf_set\)' \
	'add $F/toast.c "#include \"sysconf.h\"" && add $F/toast.c "void save(void) { sysconf_set(\"a\"); }"'
t "a listed writer that writes nothing" 'STORE_WRITERS names theme\.c' \
	'sed -i "s/sysconf_set(\"theme\");//" $F/theme.c'
t "a service writes a setting" "" \
	'add $F/games.c "#include \"sysconf.h\"" && add $F/games.c "void save(void) { sysconf_set(\"a\"); }"'

if [ $rc = 0 ]; then
	echo "ok: self-layers: check-layers.py, $cases cases"
fi
exit $rc

#!/bin/bash
# check-sdk - x7ui.h is a promise to the authors of apps.
# 1. Every public prototype (and function-pointer typedef) of the header is
#    in tests/arch/sdk-api.txt, return type, name and parameter types.
#    Removing or changing one fails: apps built against it break. Adding
#    one fails until its line is in the list.
# 2. The header declares every x7ui_* function it names. tests/x7ui
#    compares libx7ui.a's symbols with every "x7ui_...(" in x7ui.h,
#    comments included: a declaration dropped while a comment still names
#    the function would pass there.
# The library's symbols are not compared again here. Reads the header and
# the list only. "check-sdk.sh --list" prints the header's list.
# Not covered: structs, enums and #define values.
cd "$(dirname "${BASH_SOURCE[0]}")/../.." || exit 1
export LC_ALL=C
H=br2-external/package/x7-frontend/src/x7ui.h
API=tests/arch/sdk-api.txt

# the header without its comments
code=$(awk '{
	s = $0; out = ""
	while (length(s)) {
		if (incom) {
			i = index(s, "*/")
			if (!i) break
			s = substr(s, i + 2); incom = 0; out = out " "
		} else {
			i = index(s, "/*"); j = index(s, "//")
			if (j && (!i || j < i)) { out = out substr(s, 1, j - 1); break }
			if (!i) { out = out s; break }
			out = out substr(s, 1, i - 1); s = substr(s, i + 2); incom = 1
		}
	}
	print out
}' $H)

# one line per declaration of a function or function type: no preprocessor
# lines, bodies or attributes, one space, no parameter names
prototypes() {
	echo "$code" | awk '
	cont || /^[ \t]*#/ { cont = /\\$/; next }
	{ text = text " " $0 }
	END {
		gsub(/extern "C" \{/, "", text)
		while (sub(/\{[^{}]*\}/, ";", text)) ;
		gsub(/__attribute__\(\([a-z_]+\([^()]*\)\)\)/, "", text)
		gsub(/[ \t]+/, " ", text)
		n = split(text, d, ";")
		for (i = 1; i <= n; i++) {
			s = d[i]
			if (s !~ /x7ui_[a-z0-9_]+ ?\(|\(\* ?x7ui_[a-z0-9_]+\)/)
				continue
			gsub(/ ?\* ?/, " *", s)
			while (sub(/\* \*/, "**", s)) ;
			gsub(/\( /, "(", s); gsub(/ \)/, ")", s)
			gsub(/ \(/, "(", s); gsub(/ ,/, ",", s)
			sub(/^ /, "", s); sub(/ $/, "", s)
			# drop the parameter names (not the x7ui_ types)
			p = index(s, "(")
			if (s ~ /^typedef/) { p = index(s, ")(") + 1 }
			head = substr(s, 1, p); rest = substr(s, p + 1); out = ""
			while (match(rest, /[A-Za-z_][A-Za-z0-9_]*(\[[0-9]*\])?[,)]/)) {
				before = substr(rest, 1, RSTART - 1)
				word = substr(rest, RSTART, RLENGTH)
				if (before ~ /[A-Za-z0-9_*] ?$/ && before !~ /\($/ &&
				    word !~ /^x7ui_/)
					sub(/^[A-Za-z_][A-Za-z0-9_]*/, "", word)
				else if (before ~ /\(\*$/)
					sub(/^[A-Za-z_][A-Za-z0-9_]*/, "", word)
				sub(/ $/, "", before)
				out = out before word
				rest = substr(rest, RSTART + RLENGTH)
			}
			print head out rest ";"
		}
	}' | sort -u
}
have=$(prototypes)
if [ "${1:-}" = --list ]; then
	echo "$have"
	exit 0
fi
names() { grep -oE '\bx7ui_[a-z0-9_]+\(' | tr -d '(' | sort -u; }
named=$(names <$H)
declared=$(echo "$code" | names)
if [ -z "$declared" ]; then
	echo "FAIL: no x7ui_* declaration read from $H"
	exit 1
fi
rc=0
for n in $named; do
	echo "$declared" | grep -qx "$n" && continue
	line=$(grep -n "$n(" $H | head -n 1 | cut -d: -f1)
	echo "FAIL: $H:$line names $n() in a comment but does not declare it"
	rc=1
done

# the name a prototype declares
name_of() { echo "$1" | grep -oE 'x7ui_[a-z0-9_]+ ?\(|\(\*x7ui_[a-z0-9_]+\)' |
	head -n 1 | grep -oE 'x7ui_[a-z0-9_]+'; }
listed=$(grep -vE '^(#|$)' $API | tr -d '\r' | sort -u)
if [ -z "$listed" ] || [ -z "$have" ]; then
	echo "FAIL: no prototype read from $API or from $H"
	exit 1
fi
gone=$(comm -23 <(echo "$listed") <(echo "$have"))
new=$(comm -13 <(echo "$listed") <(echo "$have"))
while IFS= read -r p; do
	[ -n "$p" ] || continue
	n=$(name_of "$p")
	now=$(echo "$new" | grep -E "(^|[ *])$n\(|\(\*$n\)")
	if [ -n "$now" ]; then
		echo "FAIL: $n changed: was '$p', is '$(echo $now)'"
	else
		echo "FAIL: $n is gone or renamed: was '$p'"
	fi
	echo "      a removal or a change breaks apps built against x7ui.h: put it back"
	rc=1
done <<<"$gone"
while IFS= read -r p; do
	[ -n "$p" ] || continue
	n=$(name_of "$p")
	echo "$gone" | grep -qE "(^|[ *])$n\(|\(\*$n\)" && continue
	echo "FAIL: $n is new. An addition is fine (raise X7UI_API_VERSION); a" \
		"removal or a change breaks apps. Add this line to $API:"
	echo "$p"
	rc=1
done <<<"$new"
[ $rc = 0 ] &&
	echo "ok: x7ui.h has the $(echo "$have" | wc -l) prototypes of $API, and declares every x7ui_* it names"
exit $rc

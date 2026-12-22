#!/bin/bash
# check-sdk - x7ui.h declares every x7ui_* function it names. tests/x7ui
# compares libx7ui.a's symbols with every "x7ui_...(" in x7ui.h, comments
# included: a declaration dropped while a comment still names the function
# would pass there. This is that missing half; the symbols themselves are
# not compared again here. Reads x7ui.h only.
cd "$(dirname "${BASH_SOURCE[0]}")/../.." || exit 1
export LC_ALL=C
H=br2-external/package/x7-frontend/src/x7ui.h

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
[ $rc = 0 ] &&
	echo "ok: x7ui.h declares all $(echo "$declared" | wc -l) x7ui_* functions it names"
exit $rc

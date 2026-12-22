#!/bin/bash
# check-sdk - x7ui.h is a promise to the authors of apps.
# 1. Every public prototype (and function-pointer typedef) of the header is
#    in tests/arch/sdk-api.txt, return type, name and parameter types.
#    Removing or changing one fails: apps built against it break. Adding
#    one fails until its line is in the list.
#    So are the structs (fields in order), the enums (names and values in
#    order) and the #defines (values), one line each. A new name at the end
#    of an enum (or before its closing X7UI_NKEYS count), a new #define and
#    a raised X7UI_API_VERSION fail only until the list has them.
# 2. The header declares every x7ui_* function it names. tests/x7ui
#    compares libx7ui.a's symbols with every "x7ui_...(" in x7ui.h,
#    comments included: a declaration dropped while a comment still names
#    the function would pass there.
# The library's symbols are not compared again here. Reads the header and
# the list only. "check-sdk.sh --list" prints the header's list.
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
# one line per #define, struct, union and enum: "define NAME value",
# "struct name { field; field; }", "enum { A=0, B=1 }"
types() {
	echo "$code" | awk '
	function norm(s) {
		gsub(/[ \t]+/, " ", s); gsub(/ ?\* ?/, " *", s)
		while (sub(/\* \*/, "**", s)) ;
		sub(/^ /, "", s); sub(/ $/, "", s)
		return s
	}
	# s cut at each sep that is outside every bracket, into part[]
	function cut(s, sep, part,    i, c, d, n, cur) {
		for (i = 1; i <= length(s); i++) {
			c = substr(s, i, 1)
			if (c == "(" || c == "{" || c == "[") d++
			if (c == ")" || c == "}" || c == "]") d--
			if (c == sep && !d) { part[++n] = cur; cur = "" }
			else cur = cur c
		}
		if (norm(cur) != "") part[++n] = cur
		return n
	}
	function define(s) {
		sub(/^[ \t]*#[ \t]*define[ \t]+/, "", s); s = norm_define(s)
		if (s !~ /^X7UI_H( |$)/ && s !~ /^(X7UI|x7ui)__/)
			print "define " s
	}
	function norm_define(s) {
		gsub(/[ \t]+/, " ", s); sub(/ $/, "", s)
		return s
	}
	function type(s,    head, body, tail, kind, tag, n, i, part, m, j, decl,
		      base, out, name, val, expr, lit, num, p) {
		p = index(s, "{")
		head = norm(substr(s, 1, p - 1))
		if (head !~ /^(typedef )?(struct|union|enum)( [A-Za-z0-9_]+)?$/)
			return
		match(s, /\}[^}]*$/)
		body = substr(s, p + 1, RSTART - p - 1)
		tail = norm(substr(s, RSTART + 1))
		sub(/^typedef /, "", head)
		kind = head; sub(/ .*/, "", kind)
		tag = head; if (!sub(/^[a-z]+ /, "", tag)) tag = tail
		if (kind == "enum") {
			n = cut(body, ",", part)
			lit = ""; num = -1
			for (i = 1; i <= n; i++) {
				name = norm(part[i]); expr = ""
				if ((j = index(name, "="))) {
					expr = norm(substr(name, j + 1))
					name = norm(substr(name, 1, j - 1))
				}
				if (expr == "") num++
				else if (expr ~ /^-?[0-9]+$/) { lit = ""; num = expr + 0 }
				else { lit = expr; num = 0 }
				val = lit == "" ? num : lit (num ? "+" num : "")
				out = out (i > 1 ? ", " : "") name "=" val
			}
			print "enum " (tag == "" ? "" : tag " ") "{ " out " }"
			return
		}
		n = cut(body, ";", part)
		for (i = 1; i <= n; i++) {
			if (index(part[i], "{")) {
				out = out " " norm(part[i]) ";"; continue
			}
			m = cut(part[i], ",", decl)
			base = norm(decl[1])
			sub(/[ *]*[A-Za-z_][A-Za-z0-9_]*( ?\[[^]]*\])*( ?:[^:]*)?$/, "", base)
			for (j = 1; j <= m; j++)
				out = out " " norm(j == 1 ? decl[j] : base " " decl[j]) ";"
		}
		print kind " " tag " {" out " }"
	}
	cont { d = d " " $0; cont = sub(/\\$/, "", d); if (!cont && def) define(d); next }
	/^[ \t]*#/ {
		d = $0; cont = sub(/\\$/, "", d)
		def = d ~ /^[ \t]*#[ \t]*define[ \t]/
		if (!cont && def) define(d)
		next
	}
	{ text = text " " $0 }
	END {
		gsub(/extern "C" \{/, "", text)
		for (i = 1; i <= length(text); i++) {
			c = substr(text, i, 1)
			if (c == ";" && !depth) {
				if (index(s, "{")) type(s)
				s = ""; continue
			}
			if (c == "{" && !depth) body_of_function = s ~ /\)[ \t]*$/
			if (c == "{") depth++
			s = s c
			# (a function body has no ; after it)
			if (c == "}" && !--depth && body_of_function) s = ""
		}
	}' | awk '!seen[$0]++'
}
TYPE_LINE='^(define |enum ([A-Za-z0-9_]+ )?\{|(struct|union) [A-Za-z0-9_]* ?\{)'
have=$(prototypes)
have_types=$(types)
if [ "${1:-}" = --list ]; then
	echo "$have"
	echo "$have_types"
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
all=$(grep -vE '^(#|$)' $API | tr -d '\r')
listed=$(echo "$all" | grep -vE "$TYPE_LINE" | sort -u)
listed_types=$(echo "$all" | grep -E "$TYPE_LINE")
if [ -z "$listed" ] || [ -z "$have" ]; then
	echo "FAIL: no prototype read from $API or from $H"
	exit 1
fi
if [ -z "$listed_types" ] || [ -z "$have_types" ]; then
	echo "FAIL: no struct, enum or #define read from $API or from $H"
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
# the structs, enums and #defines, matched by name (an enum by any of its
# names): what was listed must still be there, unchanged
{
	echo "$listed_types" | sed 's/^/L /'
	echo "$have_types" | sed 's/^/H /'
} | awk -v api=$API '
function breaks(what) {
	print "FAIL: " what
	print "      this breaks apps built against the old x7ui.h: put it back"
	bad = 1
}
function addition(what, line) {
	print "FAIL: " what ". An addition is fine (raise X7UI_API_VERSION); put this line in " api ":"
	print line
	bad = 1
}
# the names of a line: of a define or struct its own, of an enum its members
function names(s, out,    n, i, part, t) {
	split("", out)
	if (s ~ /^define /) { split(s, part, /[ (]/); out[1] = "define " part[2]; return 1 }
	if (s !~ /^enum /) { split(s, part, " "); out[1] = part[1] " " part[2]; return 1 }
	t = s; sub(/^[^{]*\{ /, "", t); sub(/ \}$/, "", t)
	n = split(t, part, ", ")
	for (i = 1; i <= n; i++) { sub(/=.*/, "", part[i]); out[i] = part[i] }
	return n
}
function head(s) { sub(/\{.*/, "", s); return s }
function inside(s) { sub(/^[^{]*\{ ?/, "", s); sub(/ ?\}$/, "", s); return s }
# new holds old, and more after it
function grown(old, new, sep) { return index(new sep, old sep) == 1 }
/^L / { l[++nl] = substr($0, 3); in_l[l[nl]] = 1; next }
/^H / {
	h[++nh] = substr($0, 3); in_h[h[nh]] = 1
	n = names(h[nh], a)
	for (i = 1; i <= n; i++) at[a[i]] = nh
}
END {
	for (k = 1; k <= nl; k++) {
		old = l[k]; new = ""; n = names(old, a)
		for (i = 1; i <= n; i++)
			if (a[i] in at) { new = h[at[a[i]]]; matched[at[a[i]]] = 1; break }
		if (old in in_h) continue
		what = a[1]
		if (old ~ /^enum /) what = "the enum of " a[1]
		if (new == "") { breaks(what " is gone or renamed: was: " old); continue }
		changed = what " changed: was: " old "\n      is: " new
		if (old ~ /^define X7UI_API_VERSION / && split(old, o, " ") &&
		    split(new, w, " ") && w[3] + 0 > o[3] + 0) {
			print "FAIL: X7UI_API_VERSION is raised. Put this line in " api ":"
			print new
			bad = 1
		} else if (old ~ /^define /) {
			breaks(changed)
		} else if (head(old) != head(new)) {
			breaks(changed)
		} else if (old ~ /^enum /) {
			x = inside(old); y = inside(new)
			count = ""
			if (match(x, /, X7UI_([A-Z0-9_]*_)?(NKEYS|COUNT)=[0-9]+$/)) {
				count = substr(x, RSTART + 2); sub(/=.*/, "", count)
				x = substr(x, 1, RSTART - 1)
				if (match(y, ", " count "=[0-9]+$")) y = substr(y, 1, RSTART - 1)
				else count = "gone"
			}
			if (count != "gone" && grown(x, y, ","))
				addition(what " has a new name at its end", new)
			else
				breaks(changed)
		} else if (grown(inside(old), inside(new), " ")) {
			print "FAIL: " what " has a new field. Think of apps compiled with the old size:"
			print "      sizeof and the step through an array of them (x7ui_list) differ, and"
			print "      they do not set the field. If that is all right, raise X7UI_API_VERSION"
			print "      and put this line in " api ":"
			print new
			bad = 1
		} else {
			breaks(changed)
		}
	}
	for (k = 1; k <= nh; k++) {
		if (matched[k] || h[k] in in_l) continue
		names(h[k], a)
		addition((h[k] ~ /^enum / ? "the enum of " : "") a[1] " is new", h[k])
	}
	exit bad
}' || rc=1
[ $rc = 0 ] &&
	echo "ok: x7ui.h matches $API ($(echo "$have" | wc -l) prototypes," \
		"$(echo "$have_types" | grep -cE '^(struct|union) ') struct," \
		"$(echo "$have_types" | grep -c '^enum ') enums," \
		"$(echo "$have_types" | grep -c '^define ') #defines) and declares every x7ui_* it names"
exit $rc

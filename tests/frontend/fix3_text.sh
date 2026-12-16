#!/bin/bash
# fix3_text - the text/i18n fixes of lane 3, one check per finding:
#   V1  wlist row buffers (wlist.h, wlist.c): the row strings of every
#       assets/i18n TSV fit or are cut on a UTF-8 character boundary; the
#       longest real row strings are not cut at all;
#   V2  dlg_upper() (dialog.c): Latin Extended-A, Cyrillic (đ/ђ/ћ/љ/њ/џ/ѕ/ј,
#       і/ї/є/ґ) and the Vietnamese precomposed block (alternating case) are
#       uppercased as Unicode says; the verified Hủy/Otkaži/дані examples;
#   V3  the checkbox tick (dialog.c): its interior is C_FILL, so the white
#       tick has >= 4.5:1 contrast in the light and the dark theme;
#   V4  app.conf Name.<lang> before Name= (apps.c): the localized name wins;
#   V5  decimal separator (sysinfo.c): uk, cnr, vi and id write 1,3;
#   V6  the status clock (ui.c): the Thai 12-hour time and the joined
#       "time  pct%" line are not truncated.
# Unit harnesses are built in the work directory against the sources; the
# dialog screenshot check builds dialogtest like tests/x7ui does.
# Snapshots CK-*. Sourced by pages.sh later, or run alone (it then builds
# the frontend and makes its own work tree).
if [ -z "${PGDIR:-}" ] || ! type run >/dev/null 2>&1; then
	PGDIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
	. "$PGDIR/common.sh"
	mkdir -p "$OUT" "$LOG"
	build_asan
	FIX3_ALONE=1
fi
mkdir -p "$OUT" "$LOG"
GEN=$LOG/gen
[ -f "$GEN/i18n_data.h" ] || {
	mkdir -p "$GEN"
	python3 -B "$REPO/tools/i18n/gen.py" "$REPO/assets/i18n" \
		"$GEN/i18n_data.h" --check >/dev/null ||
		{ echo "FAIL: gen.py"; fail=1; }
}
W=$X7TEST_WORK/fix3_text
rm -rf "$W"
mkdir -p "$W"

fix3_cc() {	# fix3_cc <name> <source.c>; compiles "$W/<name>" and logs
	local name=$1 src=$2 log=$LOG/fix3-$1-build.log

	if gcc -O1 -g -fsanitize=address,undefined -std=gnu11 -DX7_HEADLESS \
	    -ffunction-sections -fdata-sections -I"$SRC" -I"$GEN" \
	    -o "$W/$name" "$src" -Wl,--gc-sections -lm 2>"$log"; then
		echo "ok: $name builds"
	else
		echo "FAIL: $name build"; head -20 "$log"; fail=1
		return 1
	fi
}

# ---------------------------------------------------------------- V1
echo "== V1: wlist row text keeps UTF-8 whole =="
cat >"$W/wlprobe.c" <<'EOF'
#include <stdio.h>
#include <string.h>

#include "wlist.h"
#include "wlist.c"

int main(void)
{
	static struct wlist l;
	static char in[65536];
	size_t n = 0;
	int c;

	while ((c = getchar()) != EOF) {
		if (c == 0) {
			char s[65536];

			memcpy(s, in, n);
			s[n] = 0;
			wl_begin(&l, 0);
			wl_row(&l, 1, s, s, s, 0);
			fwrite(l.rows[0].title, 1,
			       strlen(l.rows[0].title), stdout);
			putchar(0);
			fwrite(l.rows[0].sub, 1,
			       strlen(l.rows[0].sub), stdout);
			putchar(0);
			fwrite(l.rows[0].value, 1,
			       strlen(l.rows[0].value), stdout);
			putchar(0);
			n = 0;
		} else if (n + 1 < sizeof(in)) {
			in[n++] = (char)c;
		}
	}
	return 0;
}
EOF
if fix3_cc wlprobe "$W/wlprobe.c"; then
	python3 -B - "$W/wlprobe" "$REPO" <<'EOF' || fail=1
import glob, os, subprocess, sys

probe, repo = sys.argv[1], sys.argv[2]
CAPS = (120, 168, 128)      # wrow title, sub, value (including the NUL)
fails = 0


def run_probe(strings):
    inp = b"".join(s.encode("utf-8") + b"\0" for s in strings)
    p = subprocess.run([probe], input=inp, stdout=subprocess.PIPE,
                       stderr=subprocess.PIPE, timeout=90)
    if p.returncode != 0:
        raise SystemExit("wlprobe exited %d: %s" %
                         (p.returncode, p.stderr.decode(errors="replace")))
    parts = p.stdout.split(b"\0")
    if parts and parts[-1] == b"":
        parts.pop()
    if len(parts) != 3 * len(strings):
        raise SystemExit("wlprobe returned %d fields for %d strings" %
                         (len(parts), len(strings)))
    return [tuple(parts[i * 3:i * 3 + 3]) for i in range(len(strings))]


# every translated value (each plural form) in all language TSVs
allv = []
bykey = {}
for f in sorted(glob.glob(os.path.join(repo, "assets/i18n/*.tsv"))):
    if os.path.basename(f) == "strings.tsv":
        continue
    for line in open(f, encoding="utf-8"):
        line = line.rstrip("\n")
        if not line or line.startswith("#"):
            continue
        parts = line.split("\t")
        key = parts[0]
        for p in parts[1:]:
            for alt in p.split(" | "):
                if not alt:
                    continue
                allv.append(alt)
                bykey.setdefault(key, {}).setdefault(
                    os.path.basename(f), []).append(alt)

out = run_probe(allv)
bad_utf8, bad_prefix, cut_short = 0, 0, 0
for s, (t, sb, v) in zip(allv, out):
    raw = s.encode("utf-8")
    for name, got, cap in (("title", t, CAPS[0]), ("sub", sb, CAPS[1]),
                           ("value", v, CAPS[2])):
        try:
            got.decode("utf-8")
        except UnicodeDecodeError:
            bad_utf8 += 1
            if bad_utf8 <= 3:
                print("FAIL: V1 %s is not UTF-8: %r" % (name, got))
            continue
        if not raw.startswith(got):
            bad_prefix += 1
        if len(raw) < cap and got != raw:
            cut_short += 1
            if cut_short <= 3:
                print("FAIL: V1 %s cut a %d-byte string that fits: %r" %
                      (name, len(raw), s))
for ok, msg in ((bad_utf8 == 0, "V1 every truncated row string ends on a "
                 "UTF-8 boundary"),
                (bad_prefix == 0, "V1 every row string is a prefix of its "
                 "source"),
                (cut_short == 0, "V1 all TSV values under the buffer sizes "
                 "are kept whole")):
    if ok:
        print("ok: " + msg)
    else:
        print("FAIL: " + msg)
        fails += 1

# the longest real row strings are not cut in their field
fields = {
    "title": [
        "Developer options", "Reset all settings",
        "Boot and shutdown text", "Hide unscraped files",
        "Silent while the console's volume is 0",
        "Show time in status bar",
        "Start from all systems, then remove",
        "Save the battery when it sleeps long",
        "Show the system messages while starting and stopping",
    ],
    "sub": [
        "In scraped systems, files the scraper didn't find",
        "Entries the scraper marked as not a game",
        "Nothing is allowed yet - add systems or games below",
        "RSS sizes: shared memory counts in each",
        "Estimated over the last 24 hours switched on",
    ],
    "value": [
        "Non-games, unscraped files",
    ],
}
idx = {"title": 0, "sub": 1, "value": 2}
names = []
expect = []
checked = 0
for field, keys in fields.items():
    for key in keys:
        if key not in bykey:
            print("FAIL: V1 key missing from the TSVs: %s" % key)
            fails += 1
            continue
        for tsv, alts in sorted(bykey[key].items()):
            for alt in alts:
                names.append((field, key, tsv, alt))
                expect.append(alt)
if expect:
    out2 = run_probe(expect)
    for (field, key, tsv, alt), res in zip(names, out2):
        got = res[idx[field]]
        checked += 1
        if got != alt.encode("utf-8"):
            fails += 1
            print("FAIL: V1 %s cut %s %s (%d bytes -> %d): %r" %
                  (field, tsv, key, len(alt.encode()), len(got), got))
if fails == 0:
    print("ok: V1 the longest row strings in all languages are kept whole "
          "(%d checks)" % checked)
sys.exit(1 if fails else 0)
EOF
fi

# ---------------------------------------------------------------- V2
echo "== V2: dlg_upper on vi / cnr / uk letters =="
cat >"$W/upprobe.c" <<'EOF'
#include <stdio.h>
#include <string.h>

#include "dialog.h"
#include "dialog.c"

int main(void)
{
	static char in[4096];
	size_t n = 0;
	int c;

	while ((c = getchar()) != EOF) {
		if (c == 0) {
			char s[4096], out[8192];

			memcpy(s, in, n);
			s[n] = 0;
			dlg_upper(out, (int)sizeof(out), s);
			fwrite(out, 1, strlen(out), stdout);
			putchar(0);
			n = 0;
		} else if (n + 1 < sizeof(in)) {
			in[n++] = (char)c;
		}
	}
	return 0;
}
EOF
if fix3_cc upprobe "$W/upprobe.c"; then
	python3 -B - "$W/upprobe" <<'EOF' || fail=1
import subprocess, sys

probe = sys.argv[1]
strings = []
# every code point of the three blocks, plus the verified button labels
ranges = [(0x0100, 0x017F), (0x0400, 0x04FF), (0x1EA0, 0x1EF9)]
for a, b in ranges:
    strings.extend(chr(cp) for cp in range(a, b + 1))
examples = [
    ("Hủy", "HỦY"), ("Gỡ cài đặt", "GỠ CÀI ĐẶT"),
    ("Đặt lại tất cả cài đặt", "ĐẶT LẠI TẤT CẢ CÀI ĐẶT"),
    ("Otkaži", "OTKAŽI"), ("Obriši podatke", "OBRIŠI PODATKE"),
    ("Izbriši", "IZBRIŠI"), ("Очистити дані", "ОЧИСТИТИ ДАНІ"),
    ("Скинути всі налаштування", "СКИНУТИ ВСІ НАЛАШТУВАННЯ"),
]
inp = b"".join(s.encode("utf-8") + b"\0" for s in strings)
p = subprocess.run([probe], input=inp, stdout=subprocess.PIPE,
                   timeout=30)
parts = p.stdout.split(b"\0")
if parts and parts[-1] == b"":
    parts.pop()
if p.returncode != 0 or len(parts) != len(strings):
    print("FAIL: V2 upprobe failed (%d)" % p.returncode)
    sys.exit(1)
fails = 0
for s, gotb in zip(strings, parts):
    up = s.upper()
    want = up if len(up) == 1 else s
    got = gotb.decode("utf-8")
    if got != want:
        fails += 1
        if fails <= 5:
            print("FAIL: V2 U+%04X -> U+%04X, wanted %r, got %r" %
                  (ord(s), ord(got[0]) if got else 0, want, got))
for low, want in examples:
    inp = low.encode("utf-8") + b"\0"
    got = subprocess.run([probe], input=inp, stdout=subprocess.PIPE,
                         timeout=10).stdout.split(b"\0")[0]
    if got.decode("utf-8") != want:
        fails += 1
        print("FAIL: V2 %r -> %r, wanted %r" %
              (low, got.decode("utf-8"), want))
if fails == 0:
    print("ok: V2 %d code points and %d button labels uppercase correctly" %
          (len(strings), len(examples)))
sys.exit(1 if fails else 0)
EOF
fi

# ---------------------------------------------------------------- V3
echo "== V3: checkbox tick contrast in both themes =="
LIBSRC=$(make -s --no-print-directory -C "$SRC" -f Makefile \
	-f <(printf 'print-var:\n\t@echo $(X7UI_LIB_SOURCES)\n') print-var |
	tr ' ' '\n' | sed "s|^|$SRC/|")
DTSRC=$(printf '%s\n' $LIBSRC | grep -v '/x7ui_core.c$')
if [ -n "$DTSRC" ] && gcc -O1 -g -fsanitize=address,undefined -std=gnu11 \
    -DX7_HEADLESS -Wall -Wextra -Wno-unused-parameter \
    -Wmissing-prototypes -Wmissing-declarations -I"$SRC" -I"$GEN" \
    -o "$W/dialogtest" "$REPO/tests/frontend/dialogtest.c" $DTSRC -lm \
    2>"$LOG/fix3-dt-build.log"; then
	echo "ok: dialogtest builds"
	CKROOT=$W/root
	for th in light dark; do
		rm -rf "$CKROOT"
		mkdir -p "$CKROOT/dev" "$CKROOT/run" \
			"$CKROOT/share/system" "$CKROOT/share/saves" \
			"$CKROOT/usr/share/x7game/frontend/fonts"
		python3 -c 'import sys; sys.stdout.buffer.write(b"\x00\xf8" * 640 * 960)' \
			>"$CKROOT/dev/fb0"
		printf 'theme=%s\n' "$th" \
			>"$CKROOT/share/system/x7-settings.cfg"
		cp "$REPO"/assets/i18n/fonts/*.x7f \
			"$CKROOT/usr/share/x7game/frontend/fonts/"
		timeout 60 env X7FE_ROOT="$CKROOT" X7FE_OUT="$OUT" \
			X7FE_SCRIPT="w300,sCK-$th,q" \
			ASAN_OPTIONS=detect_leaks=0 "$W/dialogtest" \
			--title "Uninstall" \
			--check "Keep 12 MB of app data.||1" \
			--btn Cancel --btn Uninstall \
			>"$LOG/fix3-chk-$th.out" 2>"$LOG/fix3-chk-$th.err"
		rc=$?
		if [ "$rc" -ne 0 ] ||
		   grep -qE 'AddressSanitizer|UndefinedBehaviorSanitizer|runtime error' \
			"$LOG/fix3-chk-$th.err"; then
			echo "FAIL: V3 dialogtest $th exited $rc"
			tail -5 "$LOG/fix3-chk-$th.err"
			fail=1
		fi
	done
	if [ -f "$OUT/CK-light.ppm" ] && [ -f "$OUT/CK-dark.ppm" ]; then
		python3 -B - "$OUT/CK-light.ppm" "$OUT/CK-dark.ppm" <<'EOF' || fail=1
import sys

fails = 0
for path, th in zip(sys.argv[1:], ("light", "dark")):
    with open(path, "rb") as f:
        data = f.read()
    parts = data.split(b"\n", 3)
    img = parts[3]

    def px(x, y):
        i = (y * 640 + x) * 3
        return tuple(img[i:i + 3])

    # dialog.c: card x=80, tx=80+24=104, CHECK_SZ=18; title "Uninstall"
    # (one line), one 40 px row, two buttons: rows_y=201 -> box y=212;
    # the interior is the 2 px inset: x 106..119, y 214..227
    colors = {}
    for y in range(214, 228):
        for x in range(106, 120):
            c = px(x, y)
            colors[c] = colors.get(c, 0) + 1
    if not colors:
        print("FAIL: V3 %s: empty checkbox region" % th)
        fails += 1
        continue
    bg = max(colors, key=lambda c: colors[c])
    tick = max(colors, key=lambda c: 0.2126 * c[0] + 0.7152 * c[1] +
               0.0722 * c[2])

    def lum(rgb):
        def f(v):
            v /= 255.0
            return v / 12.92 if v <= 0.03928 else ((v + 0.055) /
                                                   1.055) ** 2.4
        r, g, b = map(f, rgb)
        return 0.2126 * r + 0.7152 * g + 0.0722 * b
    la, lb = lum(tick), lum(bg)
    if la < lb:
        la, lb = lb, la
    ratio = (la + 0.05) / (lb + 0.05)
    if ratio >= 4.5 and colors.get(tick, 0) >= 4:
        print("ok: V3 %s tick contrast %.1f:1 (tick %s on %s)" %
              (th, ratio, tick, bg))
    else:
        print("FAIL: V3 %s tick %s on %s: contrast %.2f:1 (need 4.5, "
              "tick pixels %d)" % (th, tick, bg, ratio,
                                   colors.get(tick, 0)))
        fails += 1
sys.exit(1 if fails else 0)
EOF
	else
		echo "FAIL: V3 no CK snapshots"
		fail=1
	fi
else
	echo "FAIL: dialogtest build"
	head -20 "$LOG/fix3-dt-build.log"
	fail=1
fi

# ---------------------------------------------------------------- V4
echo "== V4: Name.<lang> before Name= in app.conf =="
cat >"$W/appname.c" <<'EOF'
#include <stdio.h>
#include <string.h>

#include "apps.c"

static const char *cur_lang = "vi";

int i18n_current(void)
{
	return 0;
}

const char *i18n_id(int i)
{
	(void)i;
	return cur_lang;
}

int main(int argc, char **argv)
{
	struct app a;
	char want[80];

	if (argc != 4)
		return 2;
	cur_lang = argv[2];
	if (read_user_app(argv[1], "hello", &a))
		return 3;
	snprintf(want, sizeof(want), "%s", argv[3]);
	if (strcmp(a.name, want)) {
		fprintf(stderr, "name [%s], wanted [%s] (lang %s)\n",
			a.name, want, cur_lang);
		return 1;
	}
	return 0;
}
EOF
if fix3_cc appname "$W/appname.c"; then
	mkdir -p "$W/apps/hello" "$W/appnormal/hello"
	printf 'Id=hello\nName.vi=Tên ứng dụng\nName=English name\nEntry=run.sh\n' \
		>"$W/apps/hello/app.conf"
	printf 'Id=hello\nName=English name\nName.vi=Tên ứng dụng\nEntry=run.sh\n' \
		>"$W/appnormal/hello/app.conf"
	ck "V4 Name.vi before Name= gives the Vietnamese name" \
		"$W/appname" "$W/apps/hello" vi "Tên ứng dụng"
	ck "V4 Name= alone is used in another language" \
		"$W/appname" "$W/apps/hello" en "English name"
	ck "V4 Name.vi after Name= still wins" \
		"$W/appname" "$W/appnormal/hello" vi "Tên ứng dụng"
fi

# ---------------------------------------------------------------- V5
echo "== V5: decimal comma for uk, cnr, vi, id =="
cat >"$W/sizecomma.c" <<'EOF'
#include <stdio.h>
#include <string.h>

#include "sysinfo.c"

static const char *cur_id = "en";

int i18n_current(void)
{
	return 0;
}

const char *i18n_id(int i)
{
	(void)i;
	return cur_id;
}

const char *i18n_tr(const char *key)
{
	return key;
}

const char *i18n_ntr(const char *key, long n)
{
	(void)n;
	return key;
}

int main(void)
{
	static const struct {
		const char *id;
		const char *want;
	} cases[] = {
		/* i18n: no */
		{ "de", "64,2" }, { "es", "64,2" }, { "fr", "64,2" },
		{ "it", "64,2" }, { "pt-BR", "64,2" }, { "ru", "64,2" },
		{ "uk", "64,2" }, { "cnr", "64,2" }, { "vi", "64,2" },
		{ "id", "64,2" },
		{ "en", "64.2" }, { "ar", "64.2" }, { "ja", "64.2" },
		{ "zh-CN", "64.2" }, { "th", "64.2" }, { "tl", "64.2" },
	};
	unsigned i;
	int fails = 0;

	for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		char num[24], whole[24];
		const char *unit;

		cur_id = cases[i].id;
		sysinfo_size_split(num, sizeof(num), &unit,
				   64200000000ULL);
		if (strcmp(num, cases[i].want)) {
			fprintf(stderr, "%s: got %s, wanted %s\n",
				cur_id, num, cases[i].want);
			fails++;
		}
		sysinfo_size_split(whole, sizeof(whole), &unit,
				   64000000000ULL);
		if (strcmp(whole, "64")) {
			fprintf(stderr, "%s: whole number %s\n",
				cur_id, whole);
			fails++;
		}
	}
	if (!fails)
		printf("ok: V5 10 comma languages and 6 point languages\n");
	return fails ? 1 : 0;
}
EOF
if fix3_cc sizecomma "$W/sizecomma.c"; then
	if ASAN_OPTIONS=detect_leaks=0 "$W/sizecomma" \
	    2>"$LOG/fix3-v5.err"; then
		cat "$LOG/fix3-v5.err"
	else
		cat "$LOG/fix3-v5.err"
		echo "FAIL: V5 decimal separator for uk/cnr/vi/id"
		fail=1
	fi
fi

# ---------------------------------------------------------------- V6
echo "== V6: Thai 12-hour status clock and the joined line =="
cat >"$W/clockui.c" <<'EOF'
#include <stdio.h>
#include <string.h>

#include "ui.c"

static int fake_hour = 10, fake_min = 30;
static const char *tr_am = "%d:%02d ก่อนเที่ยง";
static const char *tr_pm = "%d:%02d หลังเที่ยง";
static char shown[256];
static int shown_right;
static const struct palette dummy_pal;
const struct palette *pal = &dummy_pal;

int sysconf_get_bool(const char *key, int def)
{
	if (!strcmp(key, SC_CLOCK_SHOW) || !strcmp(key, SC_BATTERY_PCT))
		return 1;
	return def;
}

void sysclock_now(struct tm *tm)
{
	memset(tm, 0, sizeof(*tm));
	tm->tm_hour = fake_hour;
	tm->tm_min = fake_min;
	tm->tm_sec = 0;
}

int sysclock_is_set(const struct tm *tm)
{
	(void)tm;
	return 1;
}

int sysclock_24h(void)
{
	return 0;
}

const char *i18n_tr(const char *key)
{
	if (!strcmp(key, "%d:%02dAM"))
		return tr_am;
	if (!strcmp(key, "%d:%02dPM"))
		return tr_pm;
	return key;
}

int rtl_on(void)
{
	return 0;
}

void rtl_text_end(int right, int top, int size, uint16_t c, const char *s)
{
	(void)top;
	(void)size;
	(void)c;
	shown_right = right;
	snprintf(shown, sizeof(shown), "%s", s);
}

int gfx_text_width(int size, const char *s)
{
	(void)size;
	return (int)strlen(s) * 8;
}

static int t_hm(int hour, int min, int pct, const char *want)
{
	char hm[256], pctbuf[16];

	cap_pct = pct;
	fake_hour = hour;
	fake_min = min;
	status_parts(hm, sizeof(hm), pctbuf, sizeof(pctbuf));
	if (strcmp(hm, want)) {
		fprintf(stderr, "hm[%d:%02d] = [%s], wanted [%s]\n",
			hour, min, hm, want);
		return 1;
	}
	return 0;
}

int main(void)
{
	int fails = 0;
	char hm[256], pctbuf[16], want[512];

	fails += t_hm(10, 30, -1, "10:30 ก่อนเที่ยง");
	fails += t_hm(22, 30, -1, "10:30 หลังเที่ยง");
	fails += t_hm(0, 0, -1, "12:00 ก่อนเที่ยง");
	fails += t_hm(12, 0, -1, "12:00 หลังเที่ยง");

	/* the joined line: time + two spaces + percent, no cut */
	cap_pct = 100;
	fake_hour = 10;
	fake_min = 30;
	tr_am = "%d:%02d 1234567890123456789012345678901234567890123456789012345";
	status_parts(hm, sizeof(hm), pctbuf, sizeof(pctbuf));
	snprintf(want, sizeof(want), "%s  %s", hm, pctbuf);
	draw_status();
	if (strcmp(shown, want)) {
		fprintf(stderr, "status [%s] (%d B), wanted [%s] (%d B)\n",
			shown, (int)strlen(shown), want, (int)strlen(want));
		fails++;
	}
	if (!fails)
		printf("ok: V6 Thai 12-hour clock and joined status line whole\n");
	return fails ? 1 : 0;
}
EOF
if fix3_cc clockui "$W/clockui.c"; then
	if ASAN_OPTIONS=detect_leaks=0 "$W/clockui" \
	    2>"$LOG/fix3-v6.err"; then
		cat "$LOG/fix3-v6.err"
	else
		cat "$LOG/fix3-v6.err"
		echo "FAIL: V6 Thai 12-hour clock / joined status line"
		fail=1
	fi
fi

if [ -n "${FIX3_ALONE:-}" ]; then
	echo "== fix3_text: $([ "$fail" -eq 0 ] && echo PASS || echo FAIL) =="
	exit "$fail"
fi

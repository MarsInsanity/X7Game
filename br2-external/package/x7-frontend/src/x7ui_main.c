// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * x7ui - X7 Game's dialogs for shell apps: a thin command line over
 * libx7ui.a (x7ui.h).
 *
 *   x7ui <command> [--option value]... [--] [items]
 *
 * One answer on stdout, newline-terminated; messages for the developer on
 * stderr; the exit code is the result (x7ui.h: 0 ok, 1 cancelled, 2 not
 * permitted or unreadable, 3 cannot run, 130 stopped by a signal). The
 * screen is put back as it was before the answer is written.
 */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "x7ui.h"

#define T(s)	x7ui_tr(s)
#define MAX_ITEMS	10000
#define MAX_INPUT	(1 << 20)	/* what --stdin and --file read */
#define PROGRESS_TAKE	4096		/* progress's stdin bytes a pass */

static const char usage[] =
"usage: x7ui <command> [options]\n"
"  msgbox   --title T --text S [--ok WORD]\n"
"  yesno    --title T --text S [--yes WORD --no WORD] [--default yes|no]\n"
"  menu     --title T --item S [--item S]... (or the items after --)\n"
"  list     --title T --stdin [--cols 1|2|3] [--select] [--index]\n"
"  input    --title T [--text S --placeholder S --min N --max N --password]\n"
"  password --title T [--min 4 --max 6]\n"
"  progress --title T [--text S] [--max N]   (values on stdin, #text lines)\n"
"  slider   --title T --min N --max N [--value N --step N --text S]\n"
"  picker   --title T --area NAME [--filter '*.nes'] [--dir PATH]"
" [--save|--open]\n"
"  toast    --text S [--ms N] [--wait]\n"
"  image    --file F.x7c|F.x7i [--title T]\n"
"  text     --file F [--title T]   (or --text S)\n"
"  wait     --text S [--key A|any] [--ms N]\n"
"exit: 0 ok, 1 cancelled, 2 not permitted or unreadable, 3 cannot run,\n"
"130 stopped\n";

/* the commands, and the options that are flags (every other one is
 * --name value): names on the command line, not words for the user */
/* i18n: no */
static const char cmd_names[] = " msgbox yesno menu list input password "
	"progress slider picker toast image text wait ";
/* i18n: no */
static const char flag_names[] = " password select index save open wait "
	"stdin ";
/* i18n: no */
static const char value_names[] = " title text ok yes no default cols "
	"placeholder min max value step area filter dir ms file key ";

#define MAX_OPTS	64
static struct opt {
	const char *name, *val;
} opts[MAX_OPTS];
static int nopts;
static const char *items[MAX_ITEMS];
static int nitems;

/* name is one of the words of list (" a b c ") */
static int one_of(const char *list, const char *name)
{
	char w[40];

	if (!name[0] || strchr(name, ' ') || strlen(name) > sizeof(w) - 3)
		return 0;
	snprintf(w, sizeof(w), " %s ", name);
	return strstr(list, w) != NULL;
}

static int is_flag(const char *name)
{
	return one_of(flag_names, name);
}

/* the last value of --name, or def */
static const char *opt(const char *name, const char *def)
{
	int i;

	for (i = nopts - 1; i >= 0; i--)
		if (!strcmp(opts[i].name, name))
			return opts[i].val;
	return def;
}

static int has(const char *name)
{
	return opt(name, NULL) != NULL;
}

/* a whole number in --name, or def; *bad is set when it is not one */
static int num(const char *name, int def, int *bad)
{
	const char *s = opt(name, NULL);
	char *end;
	long v;

	if (!s)
		return def;
	errno = 0;
	v = strtol(s, &end, 10);
	if (errno || end == s || *end || v < -1000000000L || v > 1000000000L) {
		fprintf(stderr, "x7ui: --%s wants a number, not \"%s\"\n",
			name, s);
		*bad = 1;
		return def;
	}
	return (int)v;
}

static int parse(int argc, char **argv)
{
	int i;

	for (i = 2; i < argc; i++) {
		const char *a = argv[i];

		if (!strcmp(a, "--")) {
			for (i++; i < argc && nitems < MAX_ITEMS; i++)
				items[nitems++] = argv[i];
			break;
		}
		if (strncmp(a, "--", 2) || !a[2]) {
			fprintf(stderr, "x7ui: unexpected \"%s\"\n", a);
			return -1;
		}
		/* A name x7ui does not know is named and left out, with the
		 * value that follows it, if one does (we cannot know whether
		 * it takes one). What follows is never taken when it is an
		 * option itself ("--"...): `--bogus --title T` keeps
		 * its title. */
		if (strcmp(a, "--item") && !one_of(flag_names, a + 2) &&
		    !one_of(value_names, a + 2)) {
			fprintf(stderr, "x7ui: %s is not an option of x7ui: left "
				"out\n", a);
			if (i + 1 < argc && strncmp(argv[i + 1], "--", 2))
				i++;
			continue;
		}
		if (!is_flag(a + 2) && i + 1 >= argc) {
			fprintf(stderr, "x7ui: %s wants a value\n", a);
			return -1;
		}
		/* the items are not options: as many as MAX_ITEMS */
		if (!strcmp(a, "--item")) {
			if (nitems < MAX_ITEMS)
				items[nitems++] = argv[i + 1];
			i++;
			continue;
		}
		if (nopts >= MAX_OPTS) {
			fprintf(stderr, "x7ui: more than %d options\n", MAX_OPTS);
			return -1;
		}
		opts[nopts].name = a + 2;
		opts[nopts++].val = is_flag(a + 2) ? "" : argv[++i];
	}
	return 0;
}

/* all of a stream, NUL-terminated (at most MAX_INPUT bytes); NULL */
static char *slurp(FILE *f)
{
	size_t n = 0, cap = 4096;
	char *buf = malloc(cap);

	while (buf) {
		size_t r;

		if (n + 1 >= cap) {
			char *nb;

			if (cap >= MAX_INPUT) {
				fprintf(stderr, "x7ui: more than %d bytes: "
					"the rest is left out\n", MAX_INPUT);
				break;
			}
			nb = realloc(buf, cap * 2);
			if (!nb) {
				free(buf);
				return NULL;
			}
			buf = nb;
			cap *= 2;
		}
		r = fread(buf + n, 1, cap - n - 1, f);
		if (!r)
			break;
		n += r;
	}
	if (buf)
		buf[n] = 0;
	return buf;
}

static char *read_file(const char *path)
{
	FILE *f = fopen(path, "re");
	char *s;

	if (!f)
		return NULL;
	s = slurp(f);
	fclose(f);
	return s;
}

static void on_signal(int sig)
{
	(void)sig;
	x7ui_stop();
}

/* a crash: the scaler as the app had it, then the crash goes on as it
 * would have (the handler is reset first: the signal comes again) */
static void on_crash(int sig)
{
	x7ui_crash_restore();
	raise(sig);
}

static void catch_signals(void)
{
	static const int crashes[] = { SIGSEGV, SIGBUS, SIGABRT, SIGFPE,
				       SIGILL };
	struct sigaction sa;
	size_t i;

	memset(&sa, 0, sizeof(sa));
	sa.sa_handler = on_signal;
	sigemptyset(&sa.sa_mask);
	/* no SA_RESTART: a wait for the pad ends at once */
	sigaction(SIGTERM, &sa, NULL);
	sigaction(SIGINT, &sa, NULL);
	sigaction(SIGHUP, &sa, NULL);
	sa.sa_handler = on_crash;
	sa.sa_flags = SA_RESETHAND | SA_NODEFER;
	for (i = 0; i < sizeof(crashes) / sizeof(crashes[0]); i++)
		sigaction(crashes[i], &sa, NULL);
}

/* ------------------------------------------------------------ commands */

/* The rows chosen (ticked with --select), one a line: each as it was
 * read, or its index with --index. A row that could not be kept (no
 * memory) says nothing. Writes into dst when it is not NULL (room for
 * what the call without it measured, and a NUL); the length either way. */
static size_t list_answer(const struct x7ui_item *it, char *const *raw, int n,
			  int chosen, char *dst)
{
	size_t len = 0;
	int i, k;

	for (i = 0; i < n; i++) {
		if (has("select") ? !it[i].on : i != chosen)
			continue;
		if (has("index"))
			k = dst ? sprintf(dst + len, "%d\n", i) :
				  snprintf(NULL, 0, "%d\n", i);
		else if (raw[i])
			k = dst ? sprintf(dst + len, "%s\n", raw[i]) :
				  snprintf(NULL, 0, "%s\n", raw[i]);
		else
			k = 0;
		len += (size_t)(k > 0 ? k : 0);
	}
	if (dst)
		dst[len] = 0;
	return len;
}

static int cmd_list(char *out, size_t outn, char **outv)
{
	struct x7ui_item *it;
	char **raw;
	int cols = 1, bad = 0, n = 0, i, r, chosen = 0;
	char *in, *p;

	cols = num("cols", 1, &bad);
	if (bad || cols < 1 || cols > 3) {
		fprintf(stderr, "x7ui: --cols is 1, 2 or 3\n");
		return X7UI_ERROR;
	}
	in = has("stdin") ? slurp(stdin) : NULL;
	if (has("stdin") && !in)
		return X7UI_ERROR;
	it = calloc(MAX_ITEMS, sizeof(*it));
	raw = calloc(MAX_ITEMS, sizeof(*raw));
	if (!it || !raw) {
		free(it);
		free(raw);
		free(in);
		return X7UI_ERROR;
	}
	/* one row a line: title, or title<TAB>value, or
	 * title<TAB>sub<TAB>value */
	for (p = in; p && *p && n < MAX_ITEMS; ) {
		char *nl = strchr(p, '\n'), *f[3] = { p, NULL, NULL };
		int k;

		if (nl)
			*nl = 0;
		if (nl > p && nl[-1] == '\r')
			nl[-1] = 0;
		raw[n] = strdup(p);
		for (k = 1; k < cols; k++) {
			char *tab = f[k - 1] ? strchr(f[k - 1], '\t') : NULL;

			if (tab)
				*tab = 0;
			f[k] = tab ? tab + 1 : NULL;
		}
		it[n].title = f[0];
		if (cols == 2)
			it[n].value = f[1];
		if (cols == 3) {
			it[n].sub = f[1];
			it[n].value = f[2];
		}
		n++;
		if (!nl)
			break;
		p = nl + 1;
	}
	for (i = 0; i < nitems && n < MAX_ITEMS; i++, n++) {
		raw[n] = strdup(items[i]);
		it[n].title = items[i];
	}
	r = x7ui_list(opt("title", ""), it, n, has("select"), &chosen);
	if (r == X7UI_OK) {
		/* measured, then written, by the same rules */
		size_t len = list_answer(it, raw, n, chosen, NULL);

		*outv = malloc(len + 1);
		if (*outv)
			list_answer(it, raw, n, chosen, *outv);
		else
			r = X7UI_ERROR;
	}
	for (i = 0; i < n; i++)
		free(raw[i]);
	free(raw);
	free(it);
	free(in);
	return r;
}

/* s without a UTF-8 character cut off at its end (a line that did not fit
 * is cut at a byte, which may be in the middle of one) */
static void utf8_whole(char *s)
{
	size_t n = strlen(s), k = n;

	while (k && ((unsigned char)s[k - 1] & 0xC0) == 0x80)
		k--;			/* continuation bytes */
	if (k && (unsigned char)s[k - 1] >= 0xC0) {
		unsigned char lead = (unsigned char)s[k - 1];
		size_t want = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : 2;

		if (n - (k - 1) < want)
			s[k - 1] = 0;	/* its end is missing: drop it */
	}
}

/* one line of progress's stdin: a number, -1 (no measure), or "#text"
 * for the line above the bar. A line is read up to 511 bytes (the rest is
 * left out, never in the middle of a character) and the page shows the
 * first 3 lines the text wraps to. */
static void progress_line(const char *line, int max, int *value, char *text,
			  size_t textn)
{
	char *end;
	long v;

	if (line[0] == '#') {
		snprintf(text, textn, "%s", line + 1);
		utf8_whole(text);
		return;
	}
	v = strtol(line, &end, 10);
	if (end != line)
		*value = v < 0 ? -1 : v > max ? max : (int)v;
}

/* the values arrive on stdin while the page shows; the end of stdin is
 * the end of the work */
static int cmd_progress(void)
{
	char line[512], text[512];
	size_t len = 0;
	int bad = 0, max = num("max", 100, &bad), value = 0, dirty = 1, eof = 0;
	int fl = fcntl(0, F_GETFL), r = X7UI_OK;
	const char *title = opt("title", "");

	if (bad || max < 1)
		return X7UI_ERROR;
	snprintf(text, sizeof(text), "%s", opt("text", ""));
	utf8_whole(text);
	/* a line written in two pieces must not hold the pad up: stdin is
	 * read without waiting, and the piece kept for the next look */
	if (fl >= 0)
		fcntl(0, F_SETFL, fl | O_NONBLOCK);
	while (!eof) {
		struct pollfd pfd = { 0, POLLIN, 0 };
		int wait = value < 0 ? 16 : 100;

		if (x7ui_stopped()) {
			r = X7UI_STOPPED;
			break;
		}
		if (x7ui_pill_tick(&wait))
			dirty = 1;
		if (dirty || value < 0) {
			x7ui_progress(title, text, value, max);
			dirty = 0;
		}
		/* at most a few KiB a pass: a writer that never pauses
		 * (yes 50 | x7ui progress) must not hold up the drawing and
		 * B; what is left is read at the next pass. A line cut at the
		 * end of a read waits in line[] for its rest. */
		if (poll(&pfd, 1, wait) > 0) {
			char buf[PROGRESS_TAKE];
			ssize_t n = read(0, buf, sizeof(buf)), k;

			if (n == 0 || (n < 0 && errno != EAGAIN &&
				       errno != EINTR))
				eof = 1;
			for (k = 0; k < n; k++) {
				if (buf[k] != '\n') {
					if (len < sizeof(line) - 1)
						line[len++] = buf[k];
					continue;
				}
				line[len] = 0;
				len = 0;
				progress_line(line, max, &value, text,
					      sizeof(text));
				dirty = 1;
			}
			if (eof && len) {
				line[len] = 0;
				len = 0;
				progress_line(line, max, &value, text,
					      sizeof(text));
				dirty = 1;
			}
		}
		if (!eof && x7ui_progress_cancelled()) {
			r = X7UI_CANCEL;	/* B (a stop is seen at the top) */
			break;
		}
	}
	/* the last line, one that no newline ended, is on the page too */
	if (r == X7UI_OK && dirty)
		x7ui_progress(title, text, value, max);
	if (fl >= 0)
		fcntl(0, F_SETFL, fl);
	return r;
}

static int cmd_picker(char *out, size_t outn)
{
	const char *area = opt("area", NULL);
	char root[512];
	int rw = 0, r;

	if (!area) {
		fprintf(stderr, "x7ui: picker wants --area\n");
		return X7UI_ERROR;
	}
	r = x7ui_area(area, root, sizeof(root), &rw);
	if (r == X7UI_OK && has("save") && !rw)
		r = X7UI_DENIED;
	if (r != X7UI_OK) {
		fprintf(stderr, "x7ui: the app may not %s \"%s\" "
			"(X7_APP_AREAS)\n", has("save") ? "write to" : "open",
			area);
		x7ui_toast(T("This app may not open that folder"), 2500, 0);
		return X7UI_DENIED;
	}
	r = x7ui_pick(opt("title", ""), root, opt("dir", NULL),
		      opt("filter", NULL), has("save"), out, outn);
	if (r == X7UI_DENIED)
		fprintf(stderr, "x7ui: --dir is outside the area\n");
	return r;
}

static int run_cmd(const char *cmd, char *out, size_t outn, char **outv)
{
	const char *title = opt("title", "");
	int bad = 0, r, k, got = -1;

	out[0] = 0;
	if (!strcmp(cmd, "msgbox"))
		return x7ui_msgbox(title, opt("text", ""), opt("ok", NULL));
	if (!strcmp(cmd, "yesno")) {
		const char *def = opt("default", "yes");

		if (strcmp(def, "yes") && strcmp(def, "no")) {
			fprintf(stderr, "x7ui: --default is yes or no\n");
			return X7UI_ERROR;
		}
		return x7ui_yesno(title, opt("text", ""), opt("yes", NULL),
				  opt("no", NULL), !strcmp(def, "no"));
	}
	if (!strcmp(cmd, "menu")) {
		if (!nitems) {
			fprintf(stderr, "x7ui: menu wants items\n");
			return X7UI_ERROR;
		}
		k = 0;
		r = x7ui_menu(title, items, nitems, &k);
		if (r == X7UI_OK)
			snprintf(out, outn, "%d\n", k);
		return r;
	}
	if (!strcmp(cmd, "list"))
		return cmd_list(out, outn, outv);
	if (!strcmp(cmd, "input") || !strcmp(cmd, "password")) {
		int pw = !strcmp(cmd, "password");
		int min = num("min", pw ? 4 : 0, &bad);
		int max = num("max", pw ? 6 : 255, &bad);
		char text[1024];

		if (bad || min < 0 || max < 1 || max > 1000 || min > max)
			return X7UI_ERROR;
		snprintf(text, sizeof(text), "%s", pw ? "" : opt("text", ""));
		r = x7ui_input(title, opt("placeholder", NULL), text,
			       sizeof(text), min, max,
			       pw ? X7UI_SECRET | X7UI_DIGITS :
			       has("password") ? X7UI_SECRET : 0);
		if (r == X7UI_OK)
			snprintf(out, outn, "%s\n", text);
		return r;
	}
	if (!strcmp(cmd, "progress"))
		return cmd_progress();
	if (!strcmp(cmd, "slider")) {
		int min = num("min", 0, &bad), max = num("max", 100, &bad);
		int v = num("value", min, &bad), step = num("step", 1, &bad);

		if (bad || max <= min || step < 1) {
			fprintf(stderr, "x7ui: slider wants --min < --max "
				"and --step >= 1\n");
			return X7UI_ERROR;
		}
		r = x7ui_slider(title, opt("text", NULL), min, max, step, &v);
		if (r == X7UI_OK)
			snprintf(out, outn, "%d\n", v);
		return r;
	}
	if (!strcmp(cmd, "picker")) {
		r = cmd_picker(out, outn - 1);
		if (r == X7UI_OK)
			strcat(out, "\n");
		return r;
	}
	if (!strcmp(cmd, "toast")) {
		k = num("ms", 2000, &bad);
		return bad ? X7UI_ERROR :
		       x7ui_toast(opt("text", ""), k, has("wait"));
	}
	if (!strcmp(cmd, "image"))
		return has("file") ? x7ui_image(title, opt("file", NULL)) :
		       X7UI_ERROR;
	if (!strcmp(cmd, "text")) {
		char *s = has("file") ? read_file(opt("file", "")) :
			  has("text") ? strdup(opt("text", "")) : NULL;

		if (!s) {
			if (has("file"))
				fprintf(stderr, "x7ui: cannot read %s\n",
					opt("file", ""));
			return has("file") ? X7UI_DENIED : X7UI_ERROR;
		}
		r = x7ui_text_view(title, s);
		free(s);
		return r;
	}
	if (!strcmp(cmd, "wait")) {
		const char *key = opt("key", "A");
		int ms = num("ms", 0, &bad);

		k = strcmp(key, "any") ? x7ui_key_of(key) : -1;
		if (bad || ms < 0 || (strcmp(key, "any") && k < 0) ||
		    k == X7UI_L2 || k == X7UI_R2) {
			fprintf(stderr, "x7ui: --key is a button name (A, B, "
				"START ...) or any\n");
			return X7UI_ERROR;
		}
		r = x7ui_wait(opt("text", ""), k, ms, &got);
		if (r == X7UI_OK && x7ui_key_name(got))
			snprintf(out, outn, "%s\n", x7ui_key_name(got));
		return r;
	}
	fprintf(stderr, "x7ui: no command \"%s\"\n%s", cmd, usage);
	return X7UI_ERROR;
}

/* what the screen is not needed for: arguments that cannot work */
static int check(const char *cmd)
{
	if (!one_of(cmd_names, cmd)) {
		fprintf(stderr, "x7ui: no command \"%s\"\n%s", cmd, usage);
		return -1;
	}
	if (!strcmp(cmd, "image") && !has("file")) {
		fprintf(stderr, "x7ui: image wants --file\n");
		return -1;
	}
	if (!strcmp(cmd, "text") && !has("file") && !has("text")) {
		fprintf(stderr, "x7ui: text wants --file or --text\n");
		return -1;
	}
	return 0;
}

int main(int argc, char **argv)
{
	static char out[65536];
	char *outv = NULL;
	int r;

	if (argc < 2 || !strcmp(argv[1], "--help") || !strcmp(argv[1], "-h")) {
		fputs(usage, argc < 2 ? stderr : stdout);
		return argc < 2 ? X7UI_ERROR : X7UI_OK;
	}
	if (parse(argc, argv) || check(argv[1]))
		return X7UI_ERROR;
	/* No hook of the library's table (hooktab.h) is set, on purpose: x7ui
	 * has no pages, toast or slide to follow a new theme or language, one
	 * screen per run, and no security.c, devopts.c, usbxfer.c or thumb.c.
	 * The same goes for the apps that link libx7ui.a */
	signal(SIGPIPE, SIG_IGN);
	catch_signals();
	if (x7ui_open()) {
		fprintf(stderr, "x7ui: %s\n", x7ui_error());
		return X7UI_ERROR;
	}
	r = run_cmd(argv[1], out, sizeof(out), &outv);
	/* the screen as it was, then the answer */
	x7ui_close();
	if (r == X7UI_OK) {
		fputs(outv ? outv : out, stdout);
		fflush(stdout);
	}
	free(outv);
	return r;
}

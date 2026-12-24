// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * mempage - Settings > Memory, see mempage.h. Built on usage.c, the
 * Storage page's own code: the same segmented bar on the same shelf (the
 * parts in the palette's colours, the picked one sliding out like a
 * drawer), the labels lying on the shelf, the picked part at the left of
 * the shelf's front (its name at 24, its lines at 20) and what is in use
 * at the right (the figure at 75), the bar growing in as the page opens.
 * A opens the processes, largest first, as Storage's category pages list
 * their files (usage.c's rows: listkit's lk_rows48, the same side
 * padding and pill).
 *
 * The bar's place for each part is a slot of the storage model (its order
 * is the bar's); the part has the palette colour of the Storage category
 * it is most like: X7 Game the Games yellow, System System's lavender,
 * Kernel Other's slate, File cache the BIOS teal, Free as Storage draws
 * it on each page.
 *
 * Right to left everything here is usage.c's, which mirrors itself
 * (docs/RTL-PLAN.md 2.1): the page passes the design's coordinates.
 */
/* rtl: mirrored */
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "app.h"
#include "emus.h"
#include "gfx.h"
#include "hints.h"
#include "i18n.h"
#include "input.h"
#include "listkit.h"
#include "mempage.h"
#include "memstat.h"
#include "page.h"
#include "sysinfo.h"
#include "theme.h"
#include "usage.h"

#define POLL_MS		2000	/* the numbers again, while the page is up */
#define MODEL_FILE	"/usr/share/x7game/frontend/models/settings/storage.x7m"
#define LIST_Y		LK_Y	/* the processes' list: Storage's lists' top */

static const struct usage_part parts[MS_NSEG] = {
	[MS_FE] = { "games", NULL, N_("X7 Game"), "fe" },
	[MS_SYS] = { "saves", "system", N_("System"), "sys" },
	[MS_KERNEL] = { "music", "other", N_("Kernel"), "kernel" },
	[MS_CACHE] = { "video", "bios", N_("File cache"), "cache" },
	[MS_FREE] = { "free", NULL, N_("Free"), "free" },
};

/* ------------------------------------------------------------ the data */

static struct memstat M;	/* the sample shown */
static int have;		/* M holds a sample */
static int page_up;		/* the page is open: only then is /proc read */
static unsigned sig;		/* what the last sample showed, roughly */
static int seq;			/* bumped when the numbers shown change */

/* the numbers as the page shows them, in 64 KiB steps: a change below
 * that draws nothing again */
static unsigned signature(const struct memstat *m)
{
	unsigned h = 2166136261u;
	int i;

#define MIX(v)	(h = (h ^ (unsigned)(v)) * 16777619u)
	for (i = 0; i < MS_NSEG; i++)
		MIX(m->seg[i] >> 16);
	for (i = 0; i < m->nshown; i++) {
		MIX(m->p[i].pid);
		MIX(m->p[i].bytes >> 16);
	}
	MIX(m->nkthreads);
	MIX(m->pss);
	MIX(m->ok);
#undef MIX
	return h;
}

/* a sample; 1 when what the page shows changed */
static int sample(void)
{
	unsigned s;
	int rc = memstat_read(&M);

	have = rc == 0;
	s = have ? signature(&M) : 0;
	if (s == sig)
		return 0;
	sig = s;
	seq++;
	return 1;
}

/* ------------------------------------------------- usage.c's client */

static uint16_t mem_bg(void)
{
	return C_BG;
}

static void mem_numbers(struct usage_numbers *n)
{
	int i;

	memset(n, 0, sizeof(*n));
	n->seq = seq;
	n->known = have;
	n->total = have ? M.total : 0;
	for (i = 0; i < MS_NSEG && have; i++) {
		n->bar[i] = M.seg[i];
		n->label[i] = M.seg[i];
	}
}

static const struct usage_client mem_usage = {
	/* i18n: no */	/* the test build's log name, not text */
	.name = "mem",
	.model = MODEL_FILE,
	.nparts = MS_NSEG,
	.parts = parts,
	.widest = 888000000ULL,		/* "888 MB": the widest a size gets */
	/* Storage's shelf and front: the room of its two rows of labels,
	 * the five here in the middle of it */
	.legend_rows = 2,
	.bg = mem_bg,
	.numbers = mem_numbers,
	.panel_up = NULL,
};

/* ------------------------------------------------------------ the rows */

enum { R_LAST, R_PROC, R_KERNEL };

static struct {
	int kind, idx;
	uint64_t bytes;
} rows[MS_MAXP + 2];
static int nrows;
static struct usage_list L;

/* the rows for M: the last game first, then the processes and the
 * kernel's row, largest first */
static void make_rows(void)
{
	const struct mem_last *g = mem_last_game();
	int i, kernel_done = 0;

	nrows = 0;
	if (g->have) {
		rows[nrows].kind = R_LAST;
		rows[nrows].idx = 0;
		rows[nrows++].bytes = g->peak;
	}
	if (!have)
		return;
	for (i = 0; i <= M.nshown; i++) {
		uint64_t b = i < M.nshown ? M.p[i].bytes : 0;

		if (!kernel_done && M.seg[MS_KERNEL] >= b) {
			rows[nrows].kind = R_KERNEL;
			rows[nrows].idx = 0;
			rows[nrows++].bytes = M.seg[MS_KERNEL];
			kernel_done = 1;
		}
		if (i < M.nshown) {
			rows[nrows].kind = R_PROC;
			rows[nrows].idx = i;
			rows[nrows++].bytes = b;
		}
	}
}

static void list_clamp(void)
{
	L.n = nrows;
	usage_list_clamp(&L);
}

/* a process's name as the page says it */
static const char *proc_name(const struct ms_proc *p)
{
	if (p->self || !strcmp(p->comm, "x7-frontend"))
		return T("X7 Game");
	if (!strcmp(p->comm, "x7-hwmon"))
		return T("Hardware monitor");
	if (!strcmp(p->comm, "x7-padd"))
		return T("Controller daemon");
	return p->comm;
}

/* the last game's emulator, as a line */
static void emu_line(char *dst, size_t n, const char *emu)
{
	const char *name = emus_name(emu);
	char e[64];

	if (!emu[0])
		snprintf(e, sizeof(e), "%s", T("App"));
	else if (!emus_libretro(emu))
		snprintf(e, sizeof(e), "%s", name ? name : emu);
	else
		/* i18n: no */
		snprintf(e, sizeof(e), "RetroArch · %s", name ? name : emu);
	snprintf(dst, n, T("The most it used, in %s"), e);
}

static void row_text(int i, char *title, size_t tn, char *sub, size_t sn,
		     uint16_t *col)
{
	const struct mem_last *g = mem_last_game();

	switch (rows[i].kind) {
	case R_LAST:
		snprintf(title, tn, T("Last game: %s"), g->name);
		emu_line(sub, sn, g->emu);
		*col = C_ACCENT;
		break;
	case R_KERNEL:
		snprintf(title, tn, "%s", T("Kernel"));
		snprintf(sub, sn, i18n_ntr("%d kernel threads",
					   M.nkthreads), M.nkthreads);
		*col = usage_color(MS_KERNEL);
		break;
	default: {
		const struct ms_proc *p = &M.p[rows[i].idx];
		const char *nm = proc_name(p);

		snprintf(title, tn, "%s", nm);
		/* the process's own name under a name of ours */
		if (nm != p->comm)
			snprintf(sub, sn, T("%s · PID %d"), p->comm, p->pid);
		else
			snprintf(sub, sn, T("PID %d"), p->pid);
		*col = usage_color(p->self ? MS_FE : MS_SYS);
		break;
	}
	}
}

#ifdef X7_HEADLESS
/* the test build says the rows, when they change */
static void log_rows(void)
{
	static char last[1600];
	char now[1600], sz[32], title[200], sub[200];
	uint16_t col;
	size_t o = 0;
	int i;

	now[0] = 0;
	for (i = 0; i < nrows && o < sizeof(now) - 1; i++) {
		row_text(i, title, sizeof(title), sub, sizeof(sub), &col);
		sysinfo_size(sz, sizeof(sz), rows[i].bytes);
		o += (size_t)snprintf(now + o, sizeof(now) - o, " [%s|%llu|%s]",
				      title, (unsigned long long)rows[i].bytes,
				      sz);
	}
	if (strcmp(now, last)) {
		snprintf(last, sizeof(last), "%s", now);
		fprintf(stderr, "x7fe: mem rows%s\n", now);
	}
}
#endif

/* ------------------------------------------------------------ the front */

/* what is in use at the right, the picked part at the left (usage.c's
 * front, as Storage's) */
static void draw_front(void)
{
	char num[24], buf[200], a[32], b[32], l2[160], l3[160], now[320];
	const char *unit;
	int right_l, pct, pick = usage_pick();

	sysinfo_size(a, sizeof(a), M.total);
	sysinfo_size(b, sizeof(b), M.seg[MS_FREE]);
	snprintf(buf, sizeof(buf), T("of %s · %s free"), a, b);
	right_l = usage_figure(memstat_in_use(&M), buf, now, sizeof(now));

	/* the picked part */
	sysinfo_size(a, sizeof(a), M.seg[pick]);
	pct = M.total ? (int)((M.seg[pick] * 100 + M.total / 2) / M.total) :
	      0;
	snprintf(l2, sizeof(l2), T("%s · %d%% of the memory"), a, pct);
	l3[0] = 0;
	switch (pick) {
	case MS_SYS:
		snprintf(l3, sizeof(l3), i18n_ntr("%d processes",
			 M.nproc - 1), M.nproc > 0 ? M.nproc - 1 : 0);
		break;
	case MS_KERNEL:
		sysinfo_size(a, sizeof(a), M.slab);
		sysinfo_size(b, sizeof(b), M.ptables);
		snprintf(l3, sizeof(l3), T("Slab %s · page tables %s"), a, b);
		break;
	case MS_CACHE:
		snprintf(l3, sizeof(l3), "%s",
			 T("Given back when a game needs it"));
		break;
	}
	/* (the text appears as the bar's growth finishes) */
	if (!usage_growing())
		usage_front_left(l2, l3, "", right_l);
#ifdef X7_HEADLESS
	{
		/* the test build says what the front says, when it changes */
		static char last[600];
		char line[600];

		sysinfo_size_split(num, sizeof(num), &unit, M.total);
		sysinfo_size(a, sizeof(a), memstat_in_use(&M));
		snprintf(line, sizeof(line), "%s: %s | %s | total %s %s, in "
			 "use %s", parts[pick].name, l2, l3, num, unit, a);
		if (strcmp(line, last)) {
			snprintf(last, sizeof(last), "%s", line);
			fprintf(stderr, "x7fe: mem front %s\n", line);
			fprintf(stderr, "x7fe: mem figure %s\n", now);
		}
	}
#else
	(void)num;
	(void)unit;
#endif
}

/* the sizes are RSS (a kernel without smaps_rollup): said where Storage
 * says how far it read the card */
static void rss_note(void)
{
	char buf[160];

	if (M.pss)
		return;
	gfx_text_fit(buf, sizeof(buf), 15, 380,
		     T("RSS sizes: shared memory counts in each"));
	usage_crumb_info(buf);
}

/* ------------------------------------------------------------ the page */

static void mem_draw(struct page *p)
{
	(void)p;
	gfx_set_clip(0, 0, 640, 480);
	if (!have) {
		gfx_text_center(320, 238, 16, C_INK2,
				T("The memory use could not be read."));
		return;
	}
#ifdef X7_HEADLESS
	{
		static int said = -1;

		if (said != M.pss) {
			said = M.pss;
			fprintf(stderr, "x7fe: mem sizes %s\n",
				M.pss ? "pss" : "rss (said on the page)");
		}
	}
#endif
	usage_use(&mem_usage);
	if (usage_draw_scene()) {
		gfx_text_center(320, 238, 16, C_INK,
				T("The memory page could not be drawn."));
		return;
	}
	draw_front();
	rss_note();
}

static void mem_build(struct page *p)
{
	usage_use(&mem_usage);
	usage_open(!p->built);
	if (page_up)
		return;		/* a beat's build: poll() has sampled */
	/* opened, or back on top: the numbers now */
	page_up = 1;
	sig = 0;
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: mem open\n");
#endif
	sample();
}

/* every POLL_MS while the page (or its processes) is on top (nav.c asks
 * only then) */
static int mem_poll(struct page *p)
{
	(void)p;
	if (!page_up)
		return 0;
	return sample();
}

static void mem_leave(struct page *p)
{
	(void)p;
	page_up = 0;
	usage_release();
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: mem closed\n");
#endif
}

static int mem_anim(struct page *p, double dt)
{
	(void)p;
	usage_use(&mem_usage);
	return usage_anim(dt);
}

static const struct page_def pd_mem_procs;

static int mem_key(struct page *p, int k)
{
	(void)p;
	usage_use(&mem_usage);
	if (usage_key(k))
		return 1;
	if (k == K_A && have) {
		/* a page above: the bar is done growing when it comes back */
		usage_grow_end();
		nav_push(&pd_mem_procs, NULL);
		return 1;
	}
	return 0;
}

static int mem_hints(struct page *p, const char *const **l,
		     const char *const **n)
{
	/* as Storage's: A opens the processes */
	static const char *const letters[] = { HINT_DPAD_H, "B", "A" };
	static const char *const labels[] = { N_("CATEGORY"), N_("BACK"),
		N_("OPEN") };

	(void)p;
	*l = letters;
	*n = labels;
	return have ? 3 : 2;
}

const struct page_def pd_memory = {
	.name = N_("Memory"),
	.build = mem_build,
	.key = mem_key,
	.draw = mem_draw,
	.hints = mem_hints,
	.anim = mem_anim,
	.bg = mem_bg,
	.leave = mem_leave,
	.tick_ms = POLL_MS,
	.poll = mem_poll,
};

/* -------------------------------------------------- Memory > Processes */

/* the processes, largest first (the last game's peak first, the kernel's
 * row among them), in Storage's category pages' rows */
static void procs_draw(struct page *p)
{
	char title[200], sub[200], buf[64];
	uint64_t big = 0;
	uint16_t col;
	int i;

	(void)p;
	gfx_set_clip(0, 0, 640, 480);
	make_rows();
	list_clamp();
#ifdef X7_HEADLESS
	log_rows();
#endif
	if (!nrows) {
		gfx_text_center(320, 238, 16, C_INK2,
				T("The memory use could not be read."));
		return;
	}
	for (i = 0; i < nrows; i++)
		if (rows[i].bytes > big)
			big = rows[i].bytes;
	for (i = L.first; i < nrows && i < L.first + usage_list_rows(); i++) {
		row_text(i, title, sizeof(title), sub, sizeof(sub), &col);
		usage_list_row(10, 620, LIST_Y + (i - L.first) *
			       usage_list_row_h(), i == L.sel, title, sub,
			       rows[i].bytes, big, col);
	}
	usage_list_track(&L, 625);
	snprintf(buf, sizeof(buf), i18n_ntr("%d processes", M.nproc),
		 M.nproc);
	usage_crumb_info(buf);
}

static int procs_key(struct page *p, int k)
{
	(void)p;
	make_rows();
	list_clamp();
	return usage_list_key(&L, k);
}

static int procs_hints(struct page *p, const char *const **l,
		       const char *const **n)
{
	static const char *const letters[] = { "B" };
	static const char *const labels[] = { N_("BACK") };

	(void)p;
	*l = letters;
	*n = labels;
	return 1;
}

static void procs_build(struct page *p)
{
	if (!p->built)
		memset(&L, 0, sizeof(L));
	/* a tab round-trip leaves every page of the stack (leave_all(), so
	 * mem_leave() cleared the flag) and comes back to this one: sample
	 * again, as mem_build() does, or the 2 s tick would never read /proc
	 * again and the page would keep the old rows and numbers */
	if (!page_up) {
		page_up = 1;
		sig = 0;
		sample();
	}
}

static const struct page_def pd_mem_procs = {
	.name = N_("Processes"),
	.build = procs_build,
	.key = procs_key,
	.draw = procs_draw,
	.hints = procs_hints,
	.bg = mem_bg,
	.tick_ms = POLL_MS,
	.poll = mem_poll,
};

void mempage_sub(char *dst, size_t n)
{
	uint64_t total, freeb;
	char a[24], b[24];

	if (memstat_quick(&total, &freeb)) {
		snprintf(dst, n, "%s", T("Not available"));
		return;
	}
	sysinfo_size(a, sizeof(a), total);
	sysinfo_size(b, sizeof(b), freeb);
	snprintf(dst, n, T("%s RAM - %s free"), a, b);
}

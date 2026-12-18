// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * biospage - Settings > BIOS Checklist (see biospage.h).
 *
 * The list puts systems with games first, the rest after it, in the data
 * file's (systems.txt's) order. A opens the system's files. Hashing runs
 * a few milliseconds at a time through .poll, so a 512 KiB PS1 BIOS never
 * holds up a frame; rows say "Checking..." until the digest is known.
 */
#include <stdio.h>
#include <string.h>

#include "bioscheck.h"
#include "biospage.h"
#include "i18n.h"
#include "nav.h"
#include "wlist.h"

/* the row ids: 1 + the index in the ordered systems */
#define BIO_SYS_ID(i)	(1 + (i))

static struct bios gb;
static const struct page_def pd_bios_detail;
static int current_sys;
static int order[BIOS_MAX_SYS];
static int norder;

static int cmp_order(int a, int b)
{
	int ga = bios_has_games(&gb, a), gb2 = bios_has_games(&gb, b);

	if (ga != gb2)
		return gb2 - ga;	/* systems with games first */
	return a - b;			/* then the usual system order */
}

/* insertion sort: at most BIOS_MAX_SYS entries, stable for ties */
static void build_order(void)
{
	int i, j, k;

	norder = gb.nsys;
	for (i = 0; i < norder; i++)
		order[i] = i;
	for (i = 1; i < norder; i++) {
		k = order[i];
		for (j = i; j > 0 && cmp_order(order[j - 1], k) > 0; j--)
			order[j] = order[j - 1];
		order[j] = k;
	}
}

static const char *summary_text(int s)
{
	switch (s) {
	case BIOS_SUM_CHECKING:	return T("Checking...");
	case BIOS_SUM_GOOD:	return T("All good");
	case BIOS_SUM_MISSING:	return T("Something missing");
	default:		return T("A wrong file");
	}
}

static void checklist_build(struct page *p)
{
	struct wlist *l = &p->wl;
	int i, last = -1;

	if (!gb.loaded) {
		if (bios_load(&gb, NULL)) {
			wl_begin(l, l->view_top);
			wl_text(l, T("No BIOS files to check"));
			wl_end(l);
			return;
		}
		build_order();
	}
	if (!p->built)
		bios_scan(&gb);
#ifdef X7_HEADLESS
	for (i = 0; i < norder; i++)
		fprintf(stderr, "x7fe: bios checklist %d %s status=%d\n", i,
			bios_system_name(&gb, order[i]),
			bios_system_status(&gb, order[i]));
#endif
	wl_begin(l, l->view_top);
	for (i = 0; i < norder; i++) {
		int s = order[i], with = bios_has_games(&gb, s);

		if (i == 0 || with != last) {
			wl_section(l, with ? T("Your systems") :
					     T("Other systems"));
			last = with;
		}
		wl_row(l, BIO_SYS_ID(i), bios_system_name(&gb, s),
		       summary_text(bios_system_status(&gb, s)), NULL,
		       WF_CHEVRON);
	}
	if (!norder)
		wl_text(l, T("No BIOS files to check"));
	wl_end(l);
}

static void checklist_act(struct page *p, int ev, int id)
{
	int i = id - 1;

	if (ev != WL_ACTIVATE || i < 0 || i >= norder)
		return;
	current_sys = order[i];
	nav_push(&pd_bios_detail, bios_system_name(&gb, current_sys));
}

/* the page the system row opens --------------------------------------- */
static const char *state_text(const struct bios_file *f, char *buf, size_t n)
{
	switch (f->state) {
	case BIOS_OK:
		if (f->matched[0]) {
			snprintf(buf, n, T("OK: %s"), f->matched);
			return buf;
		}
		return T("All good");
	case BIOS_WRONG:	return T("Wrong file or bad copy");
	case BIOS_MISSING:	return T("Missing");
	case BIOS_CHECKING:	return T("Checking...");
	case BIOS_FOUND_UNCHECKED: return T("Found, not checked");
	default:		return T("Checking...");
	}
}

static void detail_build(struct page *p)
{
	struct wlist *l = &p->wl;
	const struct bios_system *y;
	char sub[240], value[200];
	const char *last_group = NULL;
	int i;

	if (current_sys < 0 || current_sys >= gb.nsys)
		current_sys = 0;
	y = &gb.sys[current_sys];
	wl_begin(l, l->view_top);
	for (i = y->first; i < y->first + y->nfiles && i < gb.nfiles; i++) {
		const struct bios_file *f = &gb.files[i];
		const char *slash = strrchr(f->path, '/');
		const char *name = slash ? slash + 1 : f->path;
		const char *group = f->group[0] ? f->group : NULL;

		if (group && (!last_group || strcmp(group, last_group)))
			wl_section(l, T("One of these is enough"));
		last_group = group;
		snprintf(sub, sizeof(sub), "%s · %s", f->path,
			 f->optional ? T("Optional") : T("Required"));
		wl_row(l, BIO_SYS_ID(i), name, sub,
		       state_text(f, value, sizeof(value)), 0);
#ifdef X7_HEADLESS
		fprintf(stderr, "x7fe: bios detail %s %s state=%d %s\n",
			y->id, f->path, f->state, f->matched);
#endif
	}
	/* notes for the two systems whose cores have a built-in fallback */
	if (!strcmp(y->id, "psx"))
		wl_text(l, T("Any file chosen in PCSX4All's BIOS menu works"));
	else if (!strcmp(y->id, "msx1") || !strcmp(y->id, "msx2"))
		wl_text(l, T("blueMSX copies these files itself"));
	wl_end(l);
}

static void detail_act(struct page *p, int ev, int id)
{
	(void)p;
	(void)ev;
	(void)id;
}

static int bios_poll(struct page *p)
{
	unsigned was;

	(void)p;
	was = bios_take_dirty(&gb);
	bios_step(&gb, 6);
	if (bios_take_dirty(&gb))
		return 1;
	return was != 0;
}

const struct page_def pd_bios = {
	.name = N_("BIOS Checklist"),
	.build = checklist_build,
	.act = checklist_act,
	.poll = bios_poll,
	.tick_ms = 16,
};

static const struct page_def pd_bios_detail = {
	.name = N_("BIOS files"),
	.build = detail_build,
	.act = detail_act,
	.poll = bios_poll,
	.tick_ms = 16,
};

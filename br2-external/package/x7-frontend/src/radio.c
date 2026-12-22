// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * radio - the list of options a choice row opens. One of these pages is
 * up at a time (it opens no page of its own), so what it shows is kept
 * here and not in the page.
 */
#include <stddef.h>

#include "i18n.h"
#include "page.h"
#include "radio.h"
#include "wlist.h"

static const char *const *r_opts;
static int r_n, r_cur;
static void (*r_done)(int idx, void *ctx);
static void *r_ctx;

static void radio_build(struct page *p)
{
	int i, fresh = !p->built;

	wl_begin(&p->wl, p->wl.view_top);
	for (i = 0; i < r_n; i++)
		wl_radio(&p->wl, i + 1, T(r_opts[i]), NULL, i == r_cur);
	if (fresh)
		p->wl.focus = r_cur;	/* the chosen one is where the focus is */
	wl_end(&p->wl);
}

static void radio_act(struct page *p, int ev, int id)
{
	int idx = id - 1;

	if (ev != WL_ACTIVATE || idx < 0 || idx >= r_n)
		return;
	r_cur = idx;
	if (r_done)
		r_done(idx, r_ctx);
	nav_pop();
}

static const struct page_def pd_radio = {
	.name = "Choose",
	.build = radio_build,
	.act = radio_act,
	.flags = PF_PROMPT,
};

int radio_open(const char *title, const char *const *opts, int nopts,
	       int cur, void (*done)(int idx, void *ctx), void *ctx)
{
	r_opts = opts;
	r_n = nopts;
	r_cur = cur < 0 || cur >= nopts ? 0 : cur;
	r_done = done;
	r_ctx = ctx;
	return nav_push(&pd_radio, title) ? 0 : -1;
}

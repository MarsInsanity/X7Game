// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * dispage - the Display page: Dark mode (the two preview cards), Screen
 * brightness, Auto-dim, Auto-sleep, three entries that are not there yet
 * and Reduce motion.
 *
 * The theme and the motion level are the frontend's own and are saved in
 * the system settings (theme, reduce_motion) and used at once. The
 * brightness and the two idle timers belong to x7-hwmon: they are asked
 * for through display.c, and what the page shows comes from the state
 * x7-hwmon reports, so the slider also moves when FN+VOL is pressed.
 */
#include <stdio.h>
#include <stdlib.h>

#include "dispage.h"
#include "display.h"
#include "i18n.h"
#include "icons.h"
#include "motion.h"
#include "page.h"
#include "radio.h"
#include "sysconf.h"
#include "theme.h"
#include "toast.h"
#include "wlist.h"

enum {
	D_THEME = 1, D_BRIGHT, D_DIM, D_SLEEP, D_BLUE, D_READ, D_COLOR,
	D_MOTION,
};

#define STATE_POLL_MS	250	/* how often the state file is looked at */
#define BRIGHT_STEP	5	/* percent per press */

static const char *const dim_opts[] = { N_("Never"), N_("30 s"),
					N_("1 min"), N_("2 min"),
					N_("5 min") };
static const int dim_val[] = { 0, 30, 60, 120, 300 };
static const char *const sleep_opts[] = { N_("Never"), N_("1 min"),
					  N_("3 min"), N_("5 min"),
					  N_("10 min"), N_("30 min") };
static const int sleep_val[] = { 0, 60, 180, 300, 600, 1800 };
static const char *const motion_opts[] = { N_("Off"), N_("Mild"), N_("Max") };
/* what each level does, under the row */
static const char *const motion_what[] = {
	N_("Everything moves as designed"),
	N_("Pages open and models switch instantly"),
	N_("No animation"),
};

#define N(a)	((int)(sizeof(a) / sizeof((a)[0])))

/* the option whose value is nearest to x (the timers hold what x7-hwmon
 * has, which can be a value the list does not offer) */
static int nearest(const int *v, int n, int x)
{
	int i, best = 0;

	for (i = 1; i < n; i++)
		if (abs(v[i] - x) < abs(v[best] - x))
			best = i;
	return best;
}

static void display_build(struct page *p)
{
	struct wlist *l = &p->wl;
	struct wrow *r;
	int pct;

	if (!p->built)
		display_poll();	/* what x7-hwmon says now */
	pct = display_pct_of_level(display_brightness());
	wl_begin(l, l->view_top);
	wl_cards(l, D_THEME, T("Dark mode"), theme_is_dark());
	r = wl_bar(l, D_BRIGHT, T("Screen brightness"), ICON_SUN, 0, 100,
		   BRIGHT_STEP, pct);
	snprintf(r->value, sizeof(r->value), "%d%%", pct);
	wl_choice(l, D_DIM, T("Auto-dim"), dim_opts, N(dim_opts),
		  nearest(dim_val, N(dim_val), display_dim_s()));
	r = wl_choice(l, D_SLEEP, T("Auto-sleep"), sleep_opts, N(sleep_opts),
		      nearest(sleep_val, N(sleep_val), display_off_s()));
	snprintf(r->sub, sizeof(r->sub), "%s", T("Turns the console off"));
#ifdef X7_SOON
	/* hidden for now (the owner's call, docs/FRONTEND-HANDOFF.md "Hidden
	 * for now"): build with -DX7_SOON to bring the three greyed rows back */
	wl_disabled(l, D_BLUE, T("Blue light care"));
	wl_disabled(l, D_READ, T("Reading mode"));
	wl_disabled(l, D_COLOR, T("Color profiles"));
#endif
	r = wl_choice(l, D_MOTION, T("Reduce motion"), motion_opts,
		      N(motion_opts), motion_level());
	snprintf(r->sub, sizeof(r->sub), "%s", T(motion_what[motion_level()]));
	wl_end(l);
}

static void save_failed(void)
{
	set_toast(T("Could not save the setting"));
}

static void set_theme(int dark)
{
	theme_set(dark);
	if (sysconf_set(SC_THEME, dark ? "dark" : "light"))
		save_failed();
}

static void set_motion(int level)
{
	motion_set(level);
	if (sysconf_set_int(SC_REDUCE_MOTION, level))
		save_failed();
}

static void set_dim(int i)
{
	if (display_ask("dim_after_s", dim_val[i]))
		save_failed();
}

static void set_sleep(int i)
{
	if (display_ask("off_after_s", sleep_val[i]))
		save_failed();
}

/* what a radio list chose */
static void picked(int idx, void *ctx)
{
	switch (*(const int *)ctx) {
	case D_DIM:
		set_dim(idx);
		break;
	case D_SLEEP:
		set_sleep(idx);
		break;
	case D_MOTION:
		set_motion(idx);
		break;
	}
}

static void display_act(struct page *p, int ev, int id)
{
	static const int which_dim = D_DIM, which_sleep = D_SLEEP,
			 which_motion = D_MOTION;
	const struct wrow *r = &p->wl.rows[p->wl.focus];

	switch (id) {
	case D_THEME:
		set_theme(r->pos);
		break;
	case D_BRIGHT:
		if (display_ask("brightness", display_level_of_pct(r->pos)))
			save_failed();
		break;
	case D_DIM:
		if (ev == WL_ACTIVATE)
			radio_open("Auto-dim", dim_opts, N(dim_opts), r->pos,
				   picked, (void *)&which_dim);
		else
			set_dim(r->pos);
		break;
	case D_SLEEP:
		if (ev == WL_ACTIVATE)
			radio_open("Auto-sleep", sleep_opts, N(sleep_opts),
				   r->pos, picked, (void *)&which_sleep);
		else
			set_sleep(r->pos);
		break;
	case D_MOTION:
		if (ev == WL_ACTIVATE)
			radio_open("Reduce motion", motion_opts,
				   N(motion_opts), r->pos, picked,
				   (void *)&which_motion);
		else
			set_motion(r->pos);
		break;
	}
}

/* the state file changed (FN+VOL, or x7-hwmon took a request): show it */
static int display_poll_page(struct page *p)
{
	return display_poll();
}

const struct page_def pd_display = {
	.name = N_("Display"),
	.build = display_build,
	.act = display_act,
	.tick_ms = STATE_POLL_MS,
	.poll = display_poll_page,
};

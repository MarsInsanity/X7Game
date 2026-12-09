// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * widgetdemo - one of every widget, so the tests can drive them: the
 * toggle, the choice with its list, the slider, the rows, the readings,
 * the disabled row, and enough of them to scroll.
 */
#ifdef X7_HEADLESS

#include <stdio.h>
#include <stdlib.h>

#include "icons.h"
#include "radio.h"
#include "widgetdemo.h"
#include "wlist.h"

enum { D_TOGGLE = 1, D_ROW, D_OPEN, D_CHOICE, D_SLIDER, D_PAD = 20 };

static const char *const motion[] = { "Off", "Mild", "Max" };

static int d_on, d_choice, d_slider = 60;

int widgetdemo_wanted(void)
{
	return getenv("X7FE_DEMO") != NULL;
}

static void demo_build(struct page *p)
{
	struct wlist *l = &p->wl;
	struct wrow *r;
	char buf[32];
	int i;

	wl_begin(l, l->view_top);
	wl_section(l, "Switches and choices");
	wl_toggle(l, D_TOGGLE, "Show hints", "A switches it", d_on);
	wl_choice(l, D_CHOICE, "Reduce motion", motion, 3, d_choice);
	r = wl_slider(l, D_SLIDER, "Screen brightness", ICON_SUN, 0, 100, 5,
		      d_slider);
	snprintf(r->value, sizeof(r->value), "%d%%", d_slider);
	wl_spacer(l, 20, 1);
	wl_section(l, "Rows");
	wl_row(l, D_ROW, "A row", "with a subtitle", "a value", 0);
	wl_row(l, D_OPEN, "A row that opens a page", NULL, NULL, WF_CHEVRON);
	wl_info(l, 0, "An info row", "its value");
	wl_disabled(l, 0, "A row that is not there yet");
	wl_spacer(l, 20, 1);
	wl_section(l, "More rows, to scroll");
	for (i = 0; i < 12; i++) {
		snprintf(buf, sizeof(buf), "Row number %d", i + 1);
		wl_row(l, D_PAD + i, buf, NULL, NULL, 0);
	}
	wl_end(l);
}

static void picked(int idx, void *ctx)
{
	d_choice = idx;
	fprintf(stderr, "x7fe: demo picked %d\n", idx);
}

static void demo_act(struct page *p, int ev, int id)
{
	switch (id) {
	case D_TOGGLE:
		d_on = p->wl.rows[p->wl.focus].on;
		break;
	case D_CHOICE:
		if (ev == WL_ACTIVATE)
			radio_open("Reduce motion", motion, 3, d_choice,
				   picked, NULL);
		else
			d_choice = p->wl.rows[p->wl.focus].pos;
		break;
	case D_SLIDER:
		d_slider = p->wl.rows[p->wl.focus].pos;
		break;
	}
	fprintf(stderr, "x7fe: demo toggle=%d choice=%d slider=%d\n", d_on,
		d_choice, d_slider);
}

const struct page_def pd_widgetdemo = {
	.name = "Widget demo",
	.build = demo_build,
	.act = demo_act,
};

#endif

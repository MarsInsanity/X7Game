// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * sndpage - Settings › Sound, see sndpage.h.
 */
#include <stdio.h>
#include <string.h>

#include "audiomono.h"
#include "i18n.h"
#include "icons.h"
#include "page.h"
#include "radio.h"
#include "sfx.h"
#include "sndpage.h"
#include "toast.h"
#include "wlist.h"

#define N(a)		((int)(sizeof(a) / sizeof((a)[0])))
#define VOL_STEP	10
#define POLL_MS		250	/* how often the console's volume is looked
				   at (the "silent" line follows it) */

/* the rows' ids: the volume, the sound output, then 3 + an action's number */
enum { S_VOL = 1, S_MODE, S_ACT = 3 };

static const char *const mode_opts[] = { N_("Mono"), N_("Stereo") };

static int was_silent = -1;

static void sound_build(struct page *p)
{
	struct wlist *l = &p->wl;
	struct wrow *r;
	const char *group = NULL;
	int id, vol = sfx_volume();

	was_silent = sfx_silent();
	wl_begin(l, l->view_top);
	r = wl_slider(l, S_VOL, T("UI sounds"), ICON_VOL3, 0, 100, VOL_STEP,
		      vol);
	snprintf(r->value, sizeof(r->value), "%d%%", vol);
	/* MONO is the default: the console has one speaker. Stereo is for
	 * headphones; the change also reaches /run at once (audiomono.c). */
	wl_choice(l, S_MODE, T("Sound output"), mode_opts, N(mode_opts),
		  audio_mono_get() ? 0 : 1);
	/* the buttons' volume is not the console's: say why nothing plays */
	if (was_silent)
		wl_text(l, T("Silent while the console's volume is 0"));
	for (id = 0; id < SFX_COUNT; id++) {
		const char *const *opts;
		int n;

		if (!group || strcmp(group, sfx_group(id))) {
			group = sfx_group(id);
			wl_section(l, T(group));
		}
		opts = sfx_options(id, &n);
		wl_choice(l, S_ACT + id, T(sfx_label(id)), opts, n,
			  sfx_choice(id));
	}
	wl_end(l);
}

static void choose(int id, int i)
{
	if (sfx_set_choice(id, i))
		set_toast(T("Could not save the setting"));
	sfx_preview(id);	/* Off plays nothing */
}

/* what a radio list chose */
static void picked(int idx, void *ctx)
{
	choose(*(const int *)ctx, idx);
}

static void set_mode(int idx)
{
	if (audio_mono_set(idx == 0))
		set_toast(T("Could not save the setting"));
}

/* what the Sound output radio list chose */
static void picked_mode(int idx, void *ctx)
{
	(void)ctx;
	set_mode(idx);
}

static void sound_act(struct page *p, int ev, int id)
{
	static int which[SFX_COUNT];
	const struct wrow *r = &p->wl.rows[p->wl.focus];
	const char *const *opts;
	int a = id - S_ACT, n;

	if (id == S_VOL) {
		if (sfx_set_volume(r->pos))
			set_toast(T("Could not save the setting"));
		sfx_preview(SFX_MOVE);	/* how loud it is now */
		return;
	}
	if (id == S_MODE) {
		if (ev == WL_ACTIVATE)
			radio_open(T("Sound output"), mode_opts, N(mode_opts),
				   r->pos, picked_mode, NULL);
		else
			set_mode(r->pos);
		return;
	}
	if (a < 0 || a >= SFX_COUNT)
		return;
	if (ev == WL_ACTIVATE) {
		which[a] = a;
		opts = sfx_options(a, &n);
		radio_open(sfx_label(a), opts, n, r->pos, picked, &which[a]);
	} else {
		choose(a, r->pos);
	}
}

/* the console's volume went to 0 or came back: the page says so */
static int sound_poll(struct page *p)
{
	return sfx_silent() != was_silent;
}

const struct page_def pd_sound = {
	.name = N_("Sound"),
	.build = sound_build,
	.act = sound_act,
	.tick_ms = POLL_MS,
	.poll = sound_poll,
};

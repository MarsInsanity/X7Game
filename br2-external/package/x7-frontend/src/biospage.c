// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * biospage - Settings > System > BIOS Checklist (see biospage.h).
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
#include "page.h"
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

/* The data file names these strings; keep their literals here too, so
 * extract.py sees every user-visible key and translations cannot drift. */
static const char *const region_keys[] = { N_("USA"), N_("Europe"),
					   N_("Japan") };
static const char *const region_vals[] = { N_("USA"), N_("Europe"),
					   N_("Japan") };
static const char *const note_keys[] = {
	N_("Used if the emulator's BIOS option is set to System Card 1"),
	N_("Used if the emulator's BIOS option is set to System Card 2"),
	N_("Used if the emulator's BIOS option is set to System Card 2 US"),
	N_("Used if the emulator's BIOS option is set to System Card 3 US"),
	N_("Used if the emulator's BIOS option is set to Games Express"),
	N_("Used if the emulator's BIOS option is set to c52.bin"),
	N_("Used if the emulator's BIOS option is set to g7400.bin"),
	N_("Used if the emulator's BIOS option is set to jopac.bin"),
	N_("Used if True Drive Emulation is turned on"),
	N_("Put it next to the games"),
	N_("Provided by X7 Game"),
};

static const char *region_text(const char *r)
{
	int i;

	for (i = 0; i < 3; i++)
		if (!strcmp(r, region_keys[i]))
			return T(region_vals[i]);
	return T(r);
}

static const char *note_text(const char *k)
{
	int i;

	for (i = 0; i < (int)(sizeof(note_keys) / sizeof(note_keys[0])); i++)
		if (!strcmp(k, note_keys[i]))
			return T(note_keys[i]);
	return T(k);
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

/* the system row's sub-text: the summary, plus the regions a Sega CD
 * setup does not cover (one region is enough for "All good"). A system
 * that works but is missing a BIOS says so instead of "All good". */
static const char *summary_sub(int sys, char *dst, size_t n)
{
	char sum[200], regions[120], names[160], note[200];
	char *p, *next;
	int first = 1, status, optional;

	status = bios_system_status(&gb, sys);
	optional = status == BIOS_SUM_GOOD ?
		   bios_system_optional_missing(&gb, sys) : 0;
	if (optional)
		snprintf(sum, sizeof(sum),
			 i18n_ntr("Okay • %d optional BIOS missing", optional),
			 optional);
	else
		snprintf(sum, sizeof(sum), "%s", summary_text(status));
	snprintf(dst, n, "%s", sum);
	if (!bios_system_uncovered(&gb, sys, regions, sizeof(regions)))
		return dst;
	p = regions;
	names[0] = 0;
	for (;;) {
		next = strchr(p, ',');
		if (next)
			*next = 0;
		if (!first)
			strncat(names, ", ", sizeof(names) - strlen(names) - 1);
		strncat(names, region_text(p), sizeof(names) - strlen(names) - 1);
		first = 0;
		if (!next)
			break;
		p = next + 1;
	}
	snprintf(note, sizeof(note), T("Not covered: %s"), names);
	strncat(dst, " · ", n - strlen(dst) - 1);
	strncat(dst, note, n - strlen(dst) - 1);
	return dst;
}

/* the data file, read once. 0, or -1 when it is missing or damaged */
static int load_list(void)
{
	if (gb.loaded)
		return 0;
	if (bios_load(&gb, NULL))
		return -1;
	build_order();
	return 0;
}

int biospage_lacks(const char *folder)
{
	int s;

	if (load_list())
		return 0;
	s = bios_system_detail(&gb, folder);
	if (s < 0)
		return 0;	/* a system without BIOS files */
	bios_scan(&gb);
	return bios_system_lacks(&gb, s);
}

static void checklist_build(struct page *p)
{
	struct wlist *l = &p->wl;
	char sub[220];
	int i, last = -1;

	if (load_list()) {
		wl_begin(l, l->view_top);
		wl_text(l, T("No BIOS files to check"));
		wl_end(l);
		return;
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
		       summary_sub(s, sub, sizeof(sub)), NULL, WF_CHEVRON);
#ifdef X7_HEADLESS
		fprintf(stderr, "x7fe: bios checklist sub %s\n", sub);
#endif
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
	char sub[240], value[200], head[200], roles[48];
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
		char region[BIOS_GROUP_MAX];

		if (group && (!last_group || strcmp(group, last_group))) {
			if (bios_group_is_region(group, region, sizeof(region))) {
				snprintf(head, sizeof(head),
					 T("Needed for %s games"),
					 region_text(region));
				wl_section(l, head);
			} else {
				wl_section(l, T("One of these is enough"));
			}
		}
		last_group = group;
		snprintf(roles, sizeof(roles), "%s",
			 f->roletype == BIOS_ROLE_OPTION_ONLY ||
			 f->roletype == BIOS_ROLE_OPTIONAL ||
			 f->roletype == BIOS_ROLE_PROVIDED ?
			 T("Optional") : T("Required"));
		snprintf(sub, sizeof(sub), "%s · %s%s%s", f->path, roles,
			 f->note[0] ? " · " : "",
			 f->note[0] ? note_text(f->note) : "");
		wl_row(l, BIO_SYS_ID(i), name, sub,
		       state_text(f, value, sizeof(value)), 0);
#ifdef X7_HEADLESS
		fprintf(stderr, "x7fe: bios detail %s %s state=%d %s\n",
			y->id, f->path, f->state, f->matched);
		if (f->note[0])
			fprintf(stderr, "x7fe: bios note %s %s\n", f->path,
				f->note);
#endif
	}
	/* notes for the two systems whose cores have a built-in fallback */
	if (!strcmp(y->id, "psx"))
		wl_text(l, T("PCSX4All uses these BIOS names automatically"));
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

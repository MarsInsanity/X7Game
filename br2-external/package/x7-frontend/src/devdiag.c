// SPDX-License-Identifier: GPL-3.0-or-later
/* devdiag - scrolling Developer Options visibility pages. */
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "devdiag.h"
#include "diagdata.h"
#include "gfx.h"
#include "hints.h"
#include "i18n.h"
#include "input.h"
#include "listkit.h"
#include "mirror.h"
#include "theme.h"

struct diag_list {
	int n, sel, first;
};

static struct diag_report R;
static struct diag_list systems_list, files_list;
static int systems_up, files_up, file_system;
static char file_folder[512];

static void list_clamp(struct diag_list *l)
{
	if (l->sel >= l->n)
		l->sel = l->n - 1;
	if (l->sel < 0)
		l->sel = 0;
	lk_first_follow_g(&lk_rows56, &l->first, l->sel, l->n);
}

static int list_key(struct diag_list *l, int k)
{
	if (k == K_UP)
		l->sel--;
	else if (k == K_DOWN)
		l->sel++;
	else if (k == K_L2)
		l->sel -= lk_rows56.rows;
	else if (k == K_R2)
		l->sel += lk_rows56.rows;
	else
		return 0;
	list_clamp(l);
	return 1;
}

static void row(int y, int picked, const char *title, const char *sub,
		const char *value)
{
	char fit[1024];
	int width = 610 - 10 - 2 * lk_rows56.inset - 90;

	lk_row_back_g(&lk_rows56, 10, 620, y, picked);
	gfx_text_fit(fit, sizeof(fit), 16, width, title);
	rtl_text_start(10 + lk_rows56.inset, y + lk_rows56.name_y, 16,
		       picked ? C_ACCENT : C_INK, fit);
	gfx_text_fit(fit, sizeof(fit), 15, width, sub);
	rtl_text_start(10 + lk_rows56.inset, y + lk_rows56.sub_y, 15,
		       picked ? C_ACCENT : C_INK2, fit);
	rtl_text_end(610, y + (lk_rows56.row_h - 14) / 2, 14,
		     picked ? C_ACCENT : C_INK2, value);
}

static void header(int sel, int n)
{
	char buf[32];

	snprintf(buf, sizeof(buf), "%d / %d", n ? sel + 1 : 0, n);
	rtl_text_end(630, 52, 14, C_INK2, buf);
}

static void notice(const char *message)
{
	char fit[256];

	gfx_text_fit(fit, sizeof(fit), 14, 610, message);
	rtl_text_start(10, 430, 14, C_INK2, fit);
}

static void warning(int error, const char *message)
{
	char buf[256];

	if (!error)
		return;
	snprintf(buf, sizeof(buf), "%s (%s)", message, strerror(error));
	notice(buf);
}

static void systems_draw(struct page *p)
{
	int i;

	gfx_set_clip(0, 0, 640, 480);
	systems_list.n = R.nsystems;
	list_clamp(&systems_list);
	header(systems_list.sel, R.nsystems);
	if (R.nsystems)
		warning(R.load_error, T("Some systems could not be loaded"));
	if (!R.nsystems) {
		char buf[256];

		snprintf(buf, sizeof(buf),
			 T("Could not read systems.txt or the ROM folder (%s)"),
			 strerror(R.load_error));
		gfx_text_center(320, 238, 16, C_INK2, buf);
		return;
	}
	for (i = systems_list.first;
	     i < R.nsystems && i < systems_list.first + lk_rows56.rows; i++) {
		char reason[512], sub[1024];

		snprintf(sub, sizeof(sub), "%s: %s", R.systems[i].folder,
			 diag_system_reason(&R, i, reason, sizeof(reason)));
		row(LK_Y + (i - systems_list.first) * lk_rows56.row_h,
			i == systems_list.sel, R.systems[i].name, sub,
			diag_system_value(&R, i));
	}
	lk_track_g(&lk_rows56, (float)systems_list.first, R.nsystems, 625);
}

static void files_draw(struct page *p)
{
	int i;

	gfx_set_clip(0, 0, 640, 480);
	files_list.n = R.nfiles;
	list_clamp(&files_list);
	header(files_list.sel, R.nfiles);
	if (R.nfiles) {
		if (R.scan_error)
			warning(R.scan_error,
				T("Scan incomplete; some entries may be missing"));
		else if (R.scan_skips) {
			char buf[256];

			snprintf(buf, sizeof(buf),
				 T("Scanner skips at name, path, depth or count limits: %d"),
				 R.scan_skips);
			notice(buf);
		}
	}
	if (!R.nfiles) {
		char buf[256];

		if (R.scan_error)
			snprintf(buf, sizeof(buf), T("Could not scan this folder (%s)"),
				 strerror(R.scan_error));
		else
			snprintf(buf, sizeof(buf), "%s", T("No files in this folder"));
		gfx_text_center(320, 238, 16, C_INK2, buf);
		return;
	}
	for (i = files_list.first;
	     i < R.nfiles && i < files_list.first + lk_rows56.rows; i++) {
		char reason[512];

		row(LK_Y + (i - files_list.first) * lk_rows56.row_h,
			i == files_list.sel, R.files[i].rel,
			diag_file_reason(&R, i, reason, sizeof(reason)),
			diag_file_value(&R, i));
	}
	lk_track_g(&lk_rows56, (float)files_list.first, R.nfiles, 625);
}

static void systems_build(struct page *p)
{
	if (systems_up)
		return;
	systems_up = 1;
	memset(&systems_list, 0, sizeof(systems_list));
	diag_systems_load(&R);
	systems_list.n = R.nsystems;
#ifdef X7_HEADLESS
	int i;

	fprintf(stderr, "x7fe: devsystems %d\n", R.nsystems);
	if (R.load_error)
		fprintf(stderr, "x7fe: devloaderror %d\n", R.load_error);
	for (i = 0; i < R.nsystems; i++) {
		char reason[512];

		fprintf(stderr, "x7fe: devsystem %s|%d|%s|%s\n",
			R.systems[i].folder, R.systems[i].reason,
			diag_system_value(&R, i),
			diag_system_reason(&R, i, reason, sizeof(reason)));
	}
#endif
}

static void systems_leave(struct page *p)
{
	systems_up = 0;
	diag_report_free(&R);
}

static int systems_key(struct page *p, int k)
{
	if (list_key(&systems_list, k))
		return 1;
	if (k == K_A && R.nsystems) {
		systems_list.n = R.nsystems;
		list_clamp(&systems_list);
		file_system = systems_list.sel;
		snprintf(file_folder, sizeof(file_folder), "%s",
			 R.systems[file_system].folder);
		nav_push(&pd_devfiles, R.systems[file_system].name);
		return 1;
	}
	return 0;
}

static int systems_hints(struct page *p, const char *const **letters,
			 const char *const **labels)
{
	static const char *const l[] = { HINT_DPAD_V, "B", "A" };
	static const char *const n[] = { N_("MOVE"), N_("BACK"), N_("FILES") };

	*letters = l;
	*labels = n;
	return R.nsystems ? 3 : 2;
}

static void files_build(struct page *p)
{
	if (files_up)
		return;
	files_up = 1;
	memset(&files_list, 0, sizeof(files_list));
	if (file_system >= R.nsystems) {
		/* Tab return rebuilds only this page; restore the report the systems
		 * page below uses, and find the same folder by name, not its old index. */
		diag_report_free(&R);
		systems_up = 1;
		(void)diag_systems_load(&R);
		for (file_system = 0; file_system < R.nsystems; file_system++)
			if (!strcmp(R.systems[file_system].folder, file_folder))
				break;
		systems_list.n = R.nsystems;
		systems_list.sel = file_system;
		list_clamp(&systems_list);
		if (file_system == R.nsystems) {
			R.scan_error = R.load_error ? R.load_error : ENOENT;
			return;
		}
	}
	(void)diag_files_load(&R, file_system);
	files_list.n = R.nfiles;
}

static void files_leave(struct page *p)
{
	files_up = 0;
	diag_files_clear(&R);
}

static int files_key(struct page *p, int k)
{
	int handled = list_key(&files_list, k);

#ifdef X7_HEADLESS
	if (handled)
		fprintf(stderr, "x7fe: devfilesel %d/%d\n", files_list.sel,
			files_list.n);
#endif
	return handled;
}

static int files_hints(struct page *p, const char *const **letters,
		       const char *const **labels)
{
	static const char *const l[] = { HINT_DPAD_V, "B" };
	static const char *const n[] = { N_("MOVE"), N_("BACK") };

	*letters = l;
	*labels = n;
	return 2;
}

const struct page_def pd_devsystems = {
	.name = N_("System visibility"),
	.build = systems_build,
	.key = systems_key,
	.draw = systems_draw,
	.hints = systems_hints,
	.leave = systems_leave,
};

const struct page_def pd_devfiles = {
	.name = N_("Files"),
	.build = files_build,
	.key = files_key,
	.draw = files_draw,
	.hints = files_hints,
	.leave = files_leave,
};

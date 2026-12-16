/* dialogtest - one Android dialog (dialog.c) of any shape, driven by the
 * test script's buttons, for tests/frontend/dialogs.sh: x7ui's loop (it
 * includes x7ui_core.c for it) around a struct dlg the command line fills.
 *
 *   dialogtest [--title T] [--msg M] [--btn B]... [--row "text[|note[|off]]"]...
 *              [--check "text[|note[|on]]"]...
 *              [--destructive] [--focus N]
 *
 * "\n" in --msg ends a paragraph. At most three buttons, ten rows. The
 * exit code says how it ended: 100 + n a press on button n, 200 + n a row
 * chosen, 90 B (cancel), 0 the script ending first. Built with
 * -DX7_HEADLESS against the library's sources (but x7ui_core.c). */
#include "x7ui_core.c"

static struct dlg td;

static int td_tick(struct uloop *u, double dt)
{
	(void)u;
	(void)dt;
	return dialog_animating();
}

static void td_draw(struct uloop *u)
{
	const char *const *l, *const *n;
	int k;

	(void)u;
	page_bg(NULL);
	dlg_draw(&td);
	k = dlg_hints(&td, &l, &n);
	draw_hints(l, n, k);
}

static int td_key(struct uloop *u, int k)
{
	(void)u;
	switch (dlg_key(&td, k)) {
	case DLG_PRESS:
		fprintf(stderr, "dialogtest: press button %d\n", td.pick);
		return 100 + td.pick;
	case DLG_SELECT:
		fprintf(stderr, "dialogtest: row %d\n", td.pick);
		return 200 + td.pick;
	case DLG_CANCEL:
		fprintf(stderr, "dialogtest: cancel\n");
		return 90;
	}
	return -1;
}

int main(int argc, char **argv)
{
	const char *title = NULL, *msg = NULL;
	static char rowbuf[DLG_ROW_MAX][3][160];
	static int checkv[DLG_ROW_MAX];
	int destructive = 0, focus = -1, i, r;
	struct uloop u = { td_draw, td_key, td_tick, NULL, 0, 0 };

	memset(&td, 0, sizeof(td));
	/* the strings first (dlg_begin keeps pointers), then the dialog */
	for (i = 1; i < argc; i++)
		if (!strcmp(argv[i], "--title") && i + 1 < argc)
			title = argv[++i];
		else if (!strcmp(argv[i], "--msg") && i + 1 < argc)
			msg = argv[++i];
		else if (!strcmp(argv[i], "--destructive"))
			destructive = 1;
		else if (!strcmp(argv[i], "--focus") && i + 1 < argc)
			focus = atoi(argv[++i]);
		else if (i + 1 < argc)
			i++;
	if (x7ui_open())
		return 3;
	dlg_begin(&td, title, msg, destructive ? DLG_DESTRUCTIVE : 0);
	for (i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "--btn") && i + 1 < argc) {
			dlg_button(&td, argv[++i]);
		} else if (!strcmp(argv[i], "--row") && i + 1 < argc &&
			   td.nrows < DLG_ROW_MAX) {
			char *a = rowbuf[td.nrows][0], *b = rowbuf[td.nrows][1];
			char *bar;
			int off = 0;

			snprintf(a, 160, "%s", argv[++i]);
			b[0] = 0;
			bar = strchr(a, '|');
			if (bar) {
				*bar++ = 0;
				snprintf(b, 160, "%s", bar);
				bar = strchr(b, '|');
				if (bar) {
					*bar = 0;
					off = 1;
				}
			}
			dlg_row(&td, a, b[0] ? b : NULL, off);
		} else if (!strcmp(argv[i], "--check") && i + 1 < argc &&
			   td.nrows < DLG_ROW_MAX) {
			char *a = rowbuf[td.nrows][0], *b = rowbuf[td.nrows][1];
			char *bar;
			int on = 0;

			snprintf(a, 160, "%s", argv[++i]);
			b[0] = 0;
			bar = strchr(a, '|');
			if (bar) {
				*bar++ = 0;
				snprintf(b, 160, "%s", bar);
				bar = strchr(b, '|');
				if (bar) {
					*bar++ = 0;
					on = atoi(bar);
				}
			}
			checkv[td.nrows] = on;
			dlg_check(&td, a, b[0] ? b : NULL,
				  &checkv[td.nrows]);
		} else if (i + 1 < argc && strncmp(argv[i], "--destr", 7)) {
			i++;
		}
	}
	dlg_default_focus(&td);
	if (focus >= 0)
		dlg_focus(&td, focus);
	r = run(&u);
	x7ui_close();
	return r == X7UI_STOPPED ? 0 : r;
}

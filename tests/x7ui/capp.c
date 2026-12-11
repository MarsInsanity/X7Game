// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * capp - a compiled app on libx7ui.a, using nothing but x7ui.h: a menu,
 * the keyboard, a slider, a progress loop and a screen of its own drawn
 * on the canvas. The tests build it against the library (to prove the
 * header is enough) and run it in the test build.
 */
#include <stdio.h>

#include "x7ui.h"

static void own_screen(void)
{
	static const char *const l[] = { "A" };
	static const char *const n[] = { "CONTINUE" };

	x7ui_fill(0, 0, 640, 480, x7ui_color(X7UI_C_BG));
	x7ui_round_rect(120, 160, 400, 120, 16, x7ui_color(X7UI_C_SURFACE));
	x7ui_text_center(320, 200, 20, x7ui_color(X7UI_C_ACCENT),
			 "Drawn by the app");
	x7ui_hints(l, n, 1);
	x7ui_present();
}

int main(void)
{
	static const char *const items[] = { "New game", "Load", "Quit" };
	char name[64] = "Ann";
	int k = 0, v = 4, i, r, key;

	if (x7ui_open()) {
		fprintf(stderr, "capp: %s\n", x7ui_error());
		return X7UI_ERROR;
	}
	r = x7ui_menu("C app", items, 3, &k);
	printf("menu %d %d\n", r, k);
	r = x7ui_input("Name", NULL, name, sizeof(name), 1, 20, 0);
	printf("input %d %s\n", r, name);
	r = x7ui_slider("Level", "Difficulty", 1, 9, 1, &v);
	printf("slider %d %d\n", r, v);
	for (i = 0; i <= 4 && !x7ui_progress_cancelled(); i++)
		x7ui_progress("Loading", "Reading the level", i, 4);
	printf("progress %d\n", i);
	own_screen();
	while ((key = x7ui_key(-1)) != X7UI_A && !x7ui_stopped())
		;
	printf("key %s lang %s dark %d rtl %d\n", x7ui_key_name(key),
	       x7ui_lang(), x7ui_dark(), x7ui_rtl());
	x7ui_close();
	return 0;
}

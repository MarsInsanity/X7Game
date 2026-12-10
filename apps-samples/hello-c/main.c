// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * hello-c - a compiled X7 Game app on libx7ui: a menu, the keyboard, a
 * screen of its own, its name kept in $HOME (docs/MAKING-APPS.md).
 */
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <x7ui.h>

/* "Exit App" in the console's menu sends SIGTERM: every dialog then ends
 * with X7UI_STOPPED and the app saves and leaves */
static void on_term(int sig)
{
	(void)sig;
	x7ui_stop();
}

/* a screen of the app's own, in the user's theme, until A or B */
static void say_hello(const char *name)
{
	static const char *const keys[] = { "A" };
	static const char *const words[] = { "CLOSE" };
	char line[128];
	int k;

	x7ui_fill(0, 0, 640, 480, x7ui_color(X7UI_C_BG));
	x7ui_round_rect(120, 150, 400, 140, 16, x7ui_color(X7UI_C_SURFACE));
	snprintf(line, sizeof(line), "Hello, %s!", name);
	x7ui_text_center(320, 206, 24, x7ui_color(X7UI_C_ACCENT), line);
	x7ui_hints(keys, words, 1);
	x7ui_present();
	do
		k = x7ui_key(-1);
	while (k != X7UI_A && k != X7UI_B && !x7ui_stopped());
}

int main(void)
{
	static const char *const items[] = { "Say hello", "Change my name",
					     "Quit" };
	const char *home = getenv("HOME");
	char path[512], name[64] = "";
	int choice = 0;
	FILE *f;

	signal(SIGTERM, on_term);
	snprintf(path, sizeof(path), "%s/name.txt", home ? home : ".");
	f = fopen(path, "r");
	if (f) {
		if (fgets(name, sizeof(name), f))
			name[strcspn(name, "\n")] = 0;
		fclose(f);
	}
	if (x7ui_open() != X7UI_OK) {
		/* why (no screen, no buttons) goes to the console's log */
		fprintf(stderr, "hello-c: %s\n", x7ui_error());
		return 1;
	}
	while (x7ui_menu("Hello from C", items, 3, &choice) == X7UI_OK &&
	       choice != 2) {
		if (choice == 1 || !name[0]) {
			if (x7ui_input("Your name", NULL, name, sizeof(name), 1,
				       40, 0) != X7UI_OK)
				continue;
			f = fopen(path, "w");
			if (f) {
				fprintf(f, "%s\n", name);
				fclose(f);
			}
		}
		if (choice == 0)
			say_hello(name);
	}
	x7ui_close();
	return 0;
}

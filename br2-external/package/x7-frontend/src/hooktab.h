// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * hooktab - what the shared files (input, theme, i18n, ripple, lift,
 * security) ask of the program they are built into. They are linked into
 * programs that do not have the file that answers, so they never name it:
 * they call through this table, and only where the pointer is set.
 *
 * Each program's main() sets what it has, once, before anything else; the
 * rest stays NULL, and a NULL hook is not called:
 *   x7-frontend  all of them (hooks_set(), hooks.c)
 *   x7-files     security.c's two (x7files.c)
 *   x7ui, apps   none
 * tests/frontend/builds.sh fails when x7-frontend leaves one NULL.
 */
#ifndef X7_HOOKTAB_H
#define X7_HOOKTAB_H

enum devopt;			/* devopts.h's */

struct hooktab {
	/* What has to follow a new palette, called by theme_boot() (boot 1:
	 * the slide's background) and theme_set() (boot 0: that, and every
	 * page drawn again) */
	void (*theme_follow)(int boot);
	/* what has to follow a new language: the toast is dropped and
	 * everything drawn again */
	void (*i18n_follow)(void);
	/* what is on the screen: the page, its depth, the panel or dialog
	 * that is up (a number that changes with them). A ripple belongs to
	 * one of these, and a lift starts risen on a screen that has just
	 * come. Ask with hook_screen_id() */
	long (*screen_id)(void);
	/* security.h's: every button press, for the play time's idle pause */
	void (*sec_press)(long long mono_ms);
	/* devopts.h's: security.c closes the USB root shell with it when a
	 * first PIN is set or child mode comes on */
	int (*devopts_set)(enum devopt o, int on);
	/* for the test build's script alone (input.c, X7_HEADLESS); here in
	 * every build, so that the table is the same in all of them */
	int (*sec_init)(void);
	void (*usbx_manual)(void);
	unsigned (*thumb_job)(void);
};

/* The x7ui__ is the prefix libx7ui.a gives the names inside it (Makefile);
 * this one has it in the source too, because x7-files sets the table that
 * is in the library */
extern struct hooktab x7ui__hooks;

/* the screen's number; without the hook there is one screen, 0 */
static inline long hook_screen_id(void)
{
	return x7ui__hooks.screen_id ? x7ui__hooks.screen_id() : 0;
}

/* hooks.c: x7-frontend's table, whole */
void hooks_set(void);

#ifdef X7_HEADLESS
/* the test build says on stderr where each hook points; the number of
 * NULLs */
int hooktab_dump(void);
#endif

#endif

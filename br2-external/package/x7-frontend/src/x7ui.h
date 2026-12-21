// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * x7ui - X7 Game's dialogs, keyboard and drawing for apps (libx7ui.a).
 *
 * The same code the console's own pages are drawn with: the palette of the
 * user's theme (light or dark), the user's language for x7ui's own words,
 * the on-screen keyboard, the list rows, the toast and the volume /
 * brightness pill. The x7ui program is a thin command line over this
 * library; a compiled app can link it and call the same functions.
 *
 * The screen. x7ui draws into the page that is on the screen when
 * x7ui_open() runs, keeps what was on it, and puts it back in
 * x7ui_close(). It never changes the mode, the pan offset or the console's
 * KD mode, and never double-buffers: the FN menu of the console draws over
 * a stopped app by reading the page that is shown, and refuses a panned,
 * re-moded or scaled screen it cannot read back. An app that uses x7ui
 * must keep to that too while x7ui is open (one page, no FBIOPAN_DISPLAY).
 * When the screen is not in 640x480 RGB565 (run from a text console over
 * a serial line), x7ui takes it over as the frontend does and gives the
 * console back on close.
 *
 * The buttons. The pad's own event devices, never the virtual pad (a
 * uinput device, which whatever may write to it could press buttons with).
 * They are read beside the app, not grabbed: FN (the console's menu) and
 * the volume keys keep working while a dialog is up.
 *
 * Every function returns an X7UI_* result. B cancels everywhere (X7UI_CANCEL)
 * except where it only closes something that asks nothing (x7ui_msgbox,
 * x7ui_text_view, x7ui_image, x7ui_toast): there it is X7UI_OK. After
 * x7ui_stop() (from a signal handler: SIGTERM, SIGINT) every dialog ends
 * with X7UI_STOPPED; x7ui_close() still puts the screen back.
 *
 * Every name the library defines starts with x7ui_: those below are the
 * API, the ones that start with x7ui__ are its insides (reserved).
 *
 * Threads: none of it is thread-safe. Call it from one thread, the one
 * that called x7ui_open(). Strings: the ones passed in are only read,
 * during the call (nothing keeps a pointer to them); answers go into the
 * caller's buffers; the strings returned (x7ui_tr, x7ui_lang,
 * x7ui_key_name) are the library's, constant, never to be freed.
 *
 * Licence: GPL-3.0-or-later, as the console's frontend it is built from.
 * A program that links it is a GPL-3.0-or-later work; it also carries
 * the Roboto and Noto Sans glyphs, under the SIL Open Font License 1.1.
 */
#ifndef X7UI_H
#define X7UI_H

#include <stddef.h>
#include <stdint.h>

/* this header's API: raised when a function is added or one changes */
#define X7UI_API_VERSION	4	/* 4: x7ui_pinpad() */

/* results (also the x7ui program's exit codes) */
enum {
	X7UI_OK = 0,		/* confirmed, chosen, done */
	X7UI_CANCEL = 1,	/* B, a timeout, "no" */
	X7UI_DENIED = 2,	/* not permitted, or a file that cannot be
				   read */
	X7UI_ERROR = 3,		/* no screen, no memory, bad arguments */
	X7UI_STOPPED = 130,	/* x7ui_stop() was called */
};

/* the buttons, as x7ui_key() returns them */
enum {
	X7UI_UP, X7UI_DOWN, X7UI_LEFT, X7UI_RIGHT, X7UI_A, X7UI_B, X7UI_X,
	X7UI_Y, X7UI_L1, X7UI_R1, X7UI_L2, X7UI_R2, X7UI_START, X7UI_SELECT,
	X7UI_NKEYS,
};

/* the palette's colours (x7ui_color()) */
enum {
	X7UI_C_BG,		/* the page */
	X7UI_C_INK,		/* text */
	X7UI_C_INK2,		/* secondary text */
	X7UI_C_INK3,		/* greyed text, thin lines */
	X7UI_C_SURFACE,		/* buttons, tracks, the toast */
	X7UI_C_ACCENT,		/* accent text and icons */
	X7UI_C_FILL,		/* a filled accent (a slider, a focused key) */
	X7UI_C_ONACC,		/* text on C_FILL */
	X7UI_C_SEL,		/* the selected row */
	X7UI_C_PANEL,		/* the inside of a panel */
	X7UI_C_BORDER,		/* the edge of a panel */
};

/* ------------------------------------------------------------ session */

/* Take the screen and the pad, read the user's theme and language:
 * X7UI_OK, or X7UI_ERROR when there is no usable screen (an app without
 * the display permission), no button device (without the input
 * permission: no dialog could ever be answered) or no memory;
 * x7ui_error() says which. The theme and the language are the system
 * settings' (what the frontend shows); X7_THEME (light|dark) and X7_LANG
 * (an i18n id: en, pt-BR, zh-CN, ru, de, it, fr, es, ja, ar, id, tl, vi,
 * th, cnr or uk) in the environment win over them. */
int  x7ui_open(void);
/* why the last x7ui_open() failed, in English, for a log ("" after a
 * success) */
const char *x7ui_error(void);
/* the page that was on the screen comes back; the pad is let go */
void x7ui_close(void);
/* For a handler of SIGSEGV, SIGABRT and the like (async-signal-safe):
 * the hardware scaler back as it was, if a dialog had switched it off.
 * The pixels are not put back: the frontend redraws after an app. */
void x7ui_crash_restore(void);
/* async-signal-safe: every dialog ends with X7UI_STOPPED */
void x7ui_stop(void);
int  x7ui_stopped(void);

/* The next button press (with the pad's auto-repeat), or -1 after
 * timeout_ms (-1: no limit). It also returns -1, within 100 ms, once
 * x7ui_stop() was called (from a signal handler: the FN menu's Exit App is
 * a SIGTERM): an app that waits here for ever still gets to save and leave.
 * Meanwhile the volume / brightness pill is kept up to date: when it
 * appears, moves or fades, the canvas is presented again with the pill over
 * it, so draw your screen and x7ui_present() it before waiting. */
int  x7ui_key(int timeout_ms);
/* "A", "B", "UP" ... for X7UI_A ...; NULL for anything else */
const char *x7ui_key_name(int k);
/* X7UI_A ... for "A", "B", "UP" ... (any case); -1 */
int  x7ui_key_of(const char *name);

/* The English text in the user's language, when x7ui's tables have it,
 * else the English text itself. A text with a % conversion keeps the same
 * conversions in every language, so snprintf(buf, n, x7ui_tr("Saved %d"),
 * 3) is as safe as with the literal (the compiler checks the arguments
 * against the English text). */
#ifdef __GNUC__
const char *x7ui_tr(const char *english) __attribute__((format_arg(1)));
#else
const char *x7ui_tr(const char *english);
#endif
const char *x7ui_lang(void);	/* "en", "pt-BR", ... */
int  x7ui_dark(void);		/* 1: the dark theme */
/* 1: the user's language reads right to left (Arabic). The dialogs then
 * mirror themselves; what the app draws itself it mirrors too, the way
 * the console's pages do: a box w wide at x goes to 640 - x - w, text
 * that starts at x ends at 640 - x, the D-pad's Left and Right keep
 * meaning the screen's sides. Pictures (game art, photos) and numbers
 * stay as they are; text in any script is laid out and ordered by
 * x7ui_text() itself. */
int  x7ui_rtl(void);

/* ------------------------------------------------------------- canvas */

/* the 640x480 RGB565 picture the dialogs draw into, row by row; an app
 * may draw into it too and show it with x7ui_present() */
uint16_t *x7ui_canvas(void);
uint16_t x7ui_color(int id);
void x7ui_fill(int x, int y, int w, int h, uint16_t c);
void x7ui_round_rect(int x, int y, int w, int h, int r, uint16_t c);
/* These draw at the app's coordinates as given, in either direction
 * (mirror them with x7ui_rtl()). text: size 12, 15, 16, 20 or 24 px,
 * top-left at x, top */
void x7ui_text(int x, int top, int size, uint16_t c, const char *utf8);
void x7ui_text_center(int cx, int top, int size, uint16_t c,
		      const char *utf8);
int  x7ui_text_width(int size, const char *utf8);
/* the button hints at the bottom right (left, right to left: they mirror
 * themselves): letters "A", "B", "START" ..., labels in English
 * (translated here) */
void x7ui_hints(const char *const *letters, const char *const *labels,
		int n);
/* the canvas to the screen, with the volume / brightness pill over it
 * when x7-hwmon says one is up */
void x7ui_present(void);
/* The pill changed since the last x7ui_present() (it fades): present
 * again; *wait_ms is lowered to when it next will (it is INT_MAX for no
 * limit, so a caller that waits for -1 converts it back). x7ui_key() does
 * all this by itself; an app with a loop of its own that never calls it
 * uses this. wait_ms may be NULL. */
int  x7ui_pill_tick(int *wait_ms);

/* ------------------------------------------------------------ dialogs */

/* a message in a panel; ok: the button's word (NULL: "OK") */
int x7ui_msgbox(const char *title, const char *text, const char *ok);
/* yes/no: X7UI_OK for yes, X7UI_CANCEL for no or B. def_no: No has the
 * focus first */
int x7ui_yesno(const char *title, const char *text, const char *yes,
	       const char *no, int def_no);
/* A function called once after a dialog's first frame has been drawn and
 * put on the screen (NULL: none). The File Manager logs when its delete
 * question is drawn with it. */
void x7ui_dialog_drawn(void (*fn)(void));
/* one of n items: *chosen is its index */
int x7ui_menu(const char *title, const char *const *items, int n,
	      int *chosen);

/* a row of x7ui_list(): a title, an optional line under it, an optional
 * value at the right; on: ticked (multi) */
struct x7ui_item {
	const char *title, *sub, *value;
	int on;
};
/* a list of n rows: A chooses one (*chosen), or with multi A ticks and
 * unticks rows (their .on) and START is done */
int x7ui_list(const char *title, struct x7ui_item *items, int n, int multi,
	      int *chosen);

#define X7UI_SECRET	1	/* shown as dots */
#define X7UI_DIGITS	2	/* only 0-9 are typed */
/* text from the on-screen keyboard into text (size bytes, holding the
 * text it starts with), at most max bytes (0: size - 1), at least min
 * characters to be done. START or the Done key is done; B deletes, and
 * cancels when the text is empty; SELECT cancels at any time.
 * X7UI_ERROR when text is NULL, size is below 2 or above 1024, or min is
 * more than the room there is (max, or size - 1, bytes): it could never be
 * done. With X7UI_DIGITS a starting text that is not all digits is
 * replaced by an empty one. */
int x7ui_input(const char *title, const char *placeholder, char *text,
	       size_t size, int min, int max, int flags);

/* The console's PIN digit wheel (docs/SECURITY.md 3.4), the same one the
 * frontend's PIN pages draw: digits 0-9 only, shown in slots (not masked);
 * Left/Right pick a slot, Up/Down its digit, A the next slot (on the last:
 * verify), START verifies, B backs out a slot and cancels on the first.
 * ndig is the slots shown (4, 5 or 6), or 0 to ask "4, 5 or 6 digits?"
 * with the wheel's length cards first (for a PIN whose stored length the
 * file does not say). title is the page's heading (NULL: "Enter PIN").
 * verify(ctx, digits) is called with the full wheel when A or START is
 * pressed: return X7UI_OK when they matched (the pad closes and
 * x7ui_pinpad returns X7UI_OK), X7UI_PIN_WRONG to stay up (the pad then
 * shows "tries left: N" from tries_left), or any other X7UI_* result to
 * close the pad and return it. wait_s(ctx) gives the cool-down seconds:
 * while it is over 0 A and START do nothing and the wheel shows "Try again
 * in M:SS", counting down as it changes. wait_s and tries_left may be NULL
 * (no cool-down / no tries-left line). Returns X7UI_OK, X7UI_CANCEL (B on
 * the first slot), X7UI_ERROR
 * when verify is NULL or ndig is not 0 or 4..6, or X7UI_STOPPED. */
#define X7UI_PIN_WRONG	4	/* verify(): not the PIN; stay up */
typedef int (*x7ui_pin_verify)(void *ctx, const char *digits);
typedef int (*x7ui_pin_state)(void *ctx);
int x7ui_pinpad(const char *title, int ndig, x7ui_pin_verify verify,
		x7ui_pin_state wait_s, x7ui_pin_state tries_left, void *ctx);

/* a value from min to max in steps of step: *value is where it starts
 * and what was chosen; the D-pad moves it, L1/R1 by ten steps */
int x7ui_slider(const char *title, const char *label, int min, int max,
		int step, int *value);

/* One frame of a progress page: value of max (value < 0: still working,
 * no measure). Not waiting for anything: call it again as the work goes
 * on, and x7ui_progress_cancelled() in between. text is shown in at most 3
 * wrapped lines (the rest is left out). */
void x7ui_progress(const char *title, const char *text, int value, int max);
/* B was pressed since the last call (it looks at the pad, briefly). A stop
 * is not B: ask x7ui_stopped() as well. */
int  x7ui_progress_cancelled(void);

/* A storage folder's path for the app, when X7_APP_AREAS (the sandbox's
 * "games:ro,saves:rw") grants it: X7UI_OK and *writable 1 for rw;
 * X7UI_DENIED when not granted or the area is not one of these;
 * X7UI_ERROR when an argument is missing or root (n bytes) is too small
 * (root is then left empty; *writable is set only when X7UI_OK comes
 * back). The folders and the grant (permission storage.<grant>) that
 * opens each:
 *   games -> /share/roms (games)      saves -> /share/saves (saves)
 *   photos -> /share/photos (photos)  screenshots -> /share/screenshots
 *   music -> /share/music (music)       (photos)
 *   video, videos -> /share/videos (video)   books -> /share/books (books)
 *   downloads -> /share/downloads (other)
 *   userscripts -> /share/userscripts (other)
 *   appdata -> /share/appdata/<X7_APP_ID>: the app's own, always,
 *              writable */
int x7ui_area(const char *area, char *root, size_t n, int *writable);
/* A file under root, in the folder start (relative to root; NULL: root
 * itself), the files whose names match filter (a shell pattern, "*.nes";
 * NULL: all) shown with every folder. save: a name may be typed for a new
 * file ("Save here"). Nothing above root can be reached, through ".." or a
 * link: X7UI_DENIED when start tries (also when it does not exist but
 * would be outside), or root is not there; a start that is not there but
 * would be under root shows root. root may be "/". The full path goes to
 * out; X7UI_ERROR (and out empty) when it does not fit n bytes. */
int x7ui_pick(const char *title, const char *root, const char *start,
	      const char *filter, int save, char *out, size_t n);

/* the toast over what is on the screen (the app's canvas, which is the
 * same after it), for ms (0: 2000); with wait, it
 * stays until a button is pressed */
int x7ui_toast(const char *text, int ms, int wait);
/* a text to read: wrapped, scrolled with the D-pad (left/right and
 * L1/R1 a page) */
int x7ui_text_view(const char *title, const char *text);
/* an image in X7 Game's own formats: .x7i (a one-colour mask, drawn in
 * the theme's accent) or .x7c (full colour, RGB565); X7UI_DENIED when the
 * file cannot be read or is neither. There is no PNG or JPEG decoder. */
int x7ui_image(const char *title, const char *path);
/* text until key is pressed (-1: any button), at most ms (0: no limit):
 * X7UI_OK with *got the button, X7UI_CANCEL after ms. X7UI_ERROR for L2 and
 * R2: they never reach an app. */
int x7ui_wait(const char *text, int key, int ms, int *got);

#endif

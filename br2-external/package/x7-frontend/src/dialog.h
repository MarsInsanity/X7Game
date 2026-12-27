// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * dialog - Android (Material) style dialogs, one component for every
 * confirmation, alert and option list of the frontend and of x7ui:
 *
 *   - a scrim dims the page under it;
 *   - a card (the panel colour: light, dark in the dark theme) with a soft
 *     shadow, 24 px of padding, rounded corners;
 *   - the title (20 px, drawn a little heavier, one weight being all the
 *     font has), the message under it (16 px, paragraphs apart by "\n",
 *     scrolls inside the card when it is too long);
 *   - for a list dialog, the rows: a text and a note, a disabled one
 *     greyed, the focused one on a selection band;
 *   - text buttons at the bottom end, UPPERCASE, in the accent colour,
 *     "NEGATIVE   POSITIVE" in the order the caller gives them; the focused
 *     one is an accent pill (Android TV).
 *
 * Right to left the whole card is mirrored: the buttons are at the bottom
 * left, the positive one nearest the corner, the text starts at the right.
 * Opening plays Android's fade and scale (about 150 ms; Reduce motion Mild
 * halves it, Max has none).
 *
 * Keys (dlg_key()): Left and Right move between the buttons (screen
 * directions), Up and Down move through the rows and then onto the button
 * row (without rows they scroll a long message), A presses what has the
 * focus, B cancels. A destructive dialog (delete, remove, reset,
 * overwrite) opens on its negative button; any other on its positive one,
 * or on its first row.
 *
 * The strings are translated by the caller (T()); the dialog never
 * translates, except the hints.
 *
 * Use, with the state kept by the caller:
 *
 *   static struct dlg d;
 *   dlg_begin(&d, T("Remove the PIN?"), T("Child mode ..."), DLG_DESTRUCTIVE);
 *   dlg_button(&d, T("Cancel"));        // the negative one first
 *   dlg_button(&d, T("Remove PIN"));
 *   ... on a key:  switch (dlg_key(&d, k)) { case DLG_PRESS: d.pick ... }
 *   ... when drawing:  dlg_draw(&d);  then draw_hints(dlg_hints(&d, &l, &n)..)
 */
#ifndef X7_DIALOG_H
#define X7_DIALOG_H

#include <stdint.h>

#define DLG_BTN_MAX	3
#define DLG_ROW_MAX	10

#define DLG_W		480	/* the card, centred */
#define DLG_PAD		24

/* dlg_begin()'s flags */
#define DLG_DESTRUCTIVE	1	/* opens on the negative button (the first) */
#define DLG_NOANIM	2	/* no fade and scale (a refill of what is up, or
				   what the first frame has to show whole) */
#define DLG_COMPACT	4	/* rows without a note get lower, 40 px down to
				   34, when the card would else cut the
				   message */

struct dlg_row {
	const char *text;	/* translated */
	const char *sub;	/* a note under it, or NULL */
	int off;		/* greyed: the focus passes it, A does nothing */
	int *on;		/* not NULL: a checkbox bound to this value */
	int radio;		/* 1: a radio button (lit when radio_on) */
	int radio_on;
};

struct dlg {
	const char *title;	/* translated, or NULL */
	const char *msg;	/* translated, or NULL; "\n" ends a paragraph */
	struct dlg_row rows[DLG_ROW_MAX];
	int nrows;
	const char *btn[DLG_BTN_MAX];	/* translated, negative first */
	int nbtn;
	int flags;
	/* 0..nrows-1 a row; nrows.. a button */
	int focus;
	int pick;		/* the row or button a press chose */
	int scroll;		/* the message's scroll, px */
	int bdef;		/* the button that has the focus when it comes
				   back from the rows */
	long long t0;		/* when it opened (now_ms()) */
};

enum {
	DLG_NONE,	/* the key is not the dialog's (Left or Right on a row:
			   the caller may use it) */
	DLG_MOVED,	/* the focus or the scroll moved: draw again */
	DLG_PRESS,	/* A on a button: d->pick is its index */
	DLG_SELECT,	/* A on a row: d->pick is its index */
	DLG_CANCEL,	/* B */
	DLG_CHECK,	/* A on a checkbox row: its value was flipped */
};

/* a new dialog: nothing in it yet, the animation starts now */
void dlg_begin(struct dlg *d, const char *title, const char *msg, int flags);
/* add a button (the negative one first, the positive one last) */
void dlg_button(struct dlg *d, const char *label);
/* add a row of a list dialog */
void dlg_row(struct dlg *d, const char *text, const char *sub, int off);
/* add a checkbox row bound to *on (0 unchecked, 1 ticked). Unlike a
 * disabled dlg_row() it keeps the D-pad focus and A flips *on; the key
 * reports DLG_CHECK. B still cancels the whole dialog. */
void dlg_check(struct dlg *d, const char *text, const char *sub, int *on);
/* add a radio row: a round button at the start, lit when lit is not 0.
 * The dialog does not move the light: it says what is chosen now, and A
 * on the row reports DLG_SELECT as on any row (the caller acts on it) */
void dlg_radio(struct dlg *d, const char *text, const char *sub, int lit);
/* the focus where the flags say (call after the buttons and the rows are
 * in): the first row that is on, else the negative button of a
 * destructive dialog, else the positive one */
void dlg_default_focus(struct dlg *d);
/* focus a row or (row >= nrows) a button, as dlg_key() numbers them */
void dlg_focus(struct dlg *d, int focus);

int  dlg_key(struct dlg *d, int k);

/* the dialog over what is drawn: the scrim over the clip, the card, its
 * contents. Plays the opening when it is up (and draws whole frames then:
 * dialog_animating()). The hint line is the caller's, drawn after this
 * (dlg_hints()). */
void dlg_draw(struct dlg *d);

/* the hint line of a dialog: B CANCEL, A SELECT (the message that scrolls
 * has the up/down pill too); the groups for draw_hints() */
int  dlg_hints(const struct dlg *d, const char *const **letters,
	       const char *const **labels);

/* 1 while an opening plays (the frame loop draws whole frames and does not
 * sleep) */
int  dialog_animating(void);
/* The same, for the start of a frame of a loop that draws other things too:
 * this frame has to be a whole one. The opening is over unless this frame draws
 * it on (its dialog may have gone meanwhile) */
int  dialog_frame(void);

/* "cancel" -> "CANCEL": the letters of the text uppercased (ASCII, Latin-1
 * and Cyrillic; other scripts as they are) */
void dlg_upper(char *dst, int n, const char *src);

/* The test build says "x7fe: dialog title=[..] rows=N buttons=[A][B]
 * focus=F card=x,y,w,h scroll=s/max" when a dialog stands still and
 * something of it changed. */

#endif

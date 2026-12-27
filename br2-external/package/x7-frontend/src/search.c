// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * search - the Search / Rename page (state ST_SEARCH): the query, its
 * matching and ranking over the game lists, the results, the keyboard
 * handling and the drawing of the page.
 *
 * Right to left (docs/RTL-PLAN.md 2.4): the title, the placeholder and the
 * result rows (names at the right, systems and the count at the left)
 * mirror; the field is symmetric, and the typed text follows its own
 * direction (Android's EditText): a Latin query stays at the left with
 * its caret after it. The keyboard stays the Latin QWERTY, unmirrored
 * (D4), and keeps its keys.
 */
/* rtl: mirrored */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>		/* strcasecmp(): the search orders its
				   rows the way the game lists do */

#include "app.h"
#include "fb.h"
#include "games.h"
#include "gfx.h"
#include "i18n.h"
#include "input.h"
#include "kbd.h"
#include "page.h"
#include "mirror.h"
#include "search.h"
#include "toast.h"

/* the Search / Rename page (state ST_SEARCH) */
#define SRCH_LIMIT	100		/* the query */
#define REN_LIMIT	127		/* a name */
#define RES_MAX		500		/* results kept; the count line shows
					   the real total */
#define RES_ROWS	4		/* the rows on the page (the keyboard
					   panel starts at y 298) */

/* one search result: a game of a shown system */
struct sres {
	int sys;			/* the shown system's index */
	int game;			/* the game's index in its list */
};

static int search_all;			/* 1 every shown system, 0 the one
					   system srch_sys */
static int srch_sys;			/* the searched system when
					   !search_all */
static int srch_home;			/* Home opened the page: leaving
					   goes back there */
static int search_ren;		/* 1 the Rename page (no results) */
static int res_sel;			/* the selected result row */
static char srch_text[REN_LIMIT + 5];	/* the typed text */
static const struct ggame *srch_g[G_SHOWN_MAX];
					/* the game list of every searched
					   system (kept, as on the Game
					   page) */
static int srch_n[G_SHOWN_MAX];
static int srch_base[G_SHOWN_MAX];	/* the flat index of the system's
					   first game in srch_lowp */
static char *srch_low;			/* every lowercased name, NUL
					   separated, built once per
					   opened search */
static const char **srch_lowp;		/* one pointer per game */
static unsigned char *srch_rank;	/* per game: the match rank + 1,
					   0 when it does not match;
					   built once per query so the
					   count and the groups all read
					   the same ranks */
static int srch_tot;			/* games in the working set */
static struct sres *res_list;		/* the matching games, ranked */
static int res_n;			/* entries in res_list */
static int res_total;			/* the real total */
static int res_hasq;			/* 1 the query is not empty: the
					   count line says something */

/* -------------------------------------------------- the search page */

/* lowercase an ASCII letter (the matching is case-insensitive ASCII;
 * every other byte stays as it is) */
static char low_char(char c)
{
	return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c;
}

/* the working set's game lists are kept (games_list() caches them, as
 * on the Game page); the lowercased names are built once here, so
 * every key press only compares. The lists stay cached when the page
 * closes (they are freed before a game, as always). */
static void search_run(void);

static void open_search(int all, int sys)
{
	int n = games_nshown(), i, g, k = 0, len = 0;

	search_all = all;
	srch_sys = sys;
	search_ren = 0;
	res_sel = 0;
	res_total = 0;
	res_hasq = 0;
	srch_text[0] = 0;
	srch_tot = 0;
	srch_low = NULL;
	srch_lowp = NULL;
	srch_rank = NULL;
	for (i = 0; i < G_SHOWN_MAX; i++) {
		srch_g[i] = NULL;
		srch_n[i] = 0;
		srch_base[i] = 0;
	}
	for (i = 0; i < n && i < G_SHOWN_MAX; i++) {
		/* Search all games does not count Favorites' games twice:
		 * they are in their own systems' lists */
		if ((all && games_is_favorites(i)) ||
		    (!all && i != sys))
			srch_n[i] = 0;
		else		/* every game of the system, in every folder */
			srch_g[i] = games_all(i, &srch_n[i]);
		srch_base[i] = k;
		for (g = 0; g < srch_n[i]; g++)
			len += (int)strlen(srch_g[i][g].name) + 1;
		k += srch_n[i];
	}
	srch_tot = k;
	res_list = malloc(RES_MAX * sizeof(*res_list));
	if (srch_tot) {
		char *p;

		srch_lowp = calloc((size_t)srch_tot, sizeof(*srch_lowp));
		srch_low = malloc((size_t)len + 1);
		srch_rank = calloc((size_t)srch_tot, sizeof(*srch_rank));
		if (!srch_lowp || !srch_low || !srch_rank) {
			/* no memory for the copies or the ranks: the
			 * matching then lowercases on the spot
			 * (res_name()) and walks the games three times
			 * (search_run()) */
			free(srch_lowp);
			free(srch_low);
			free(srch_rank);
			srch_lowp = NULL;
			srch_low = NULL;
			srch_rank = NULL;
		} else {
			p = srch_low;
			for (i = 0; i < G_SHOWN_MAX; i++) {
				for (g = 0; g < srch_n[i]; g++) {
					const char *nm = srch_g[i][g].name;

					srch_lowp[srch_base[i] + g] = p;
					while (*nm)
						*p++ = low_char(*nm++);
					*p++ = 0;
				}
			}
		}
	}
	search_run();
}

/* the search's own allocations go; the game lists stay cached */
static void search_free(void)
{
	free(srch_low);
	free(srch_lowp);
	free(srch_rank);
	free(res_list);
	srch_low = NULL;
	srch_lowp = NULL;
	srch_rank = NULL;
	res_list = NULL;
}

/* leave the page: back to where it was opened, the selection
 * unchanged */
static void close_search(void)
{
	search_free();
	state = srch_home ? ST_HOME : ST_GAME;
	trans_t = 0;
	float_a = 0;
	ui_seq++;
}

/* the lowercase name of a game: the precomputed copy when the search
 * opened, else lowercased on the spot (lowbuf) */
static char lowbuf[160];

static const char *res_name(int si, int g)
{
	const char *nm = srch_g[si][g].name;
	char *p;

	if (srch_low)
		return srch_lowp[srch_base[si] + g];
	p = lowbuf;
	while (*nm) {
		*p++ = low_char(*nm++);
	}
	*p = 0;
	return lowbuf;
}

/* the rank of the lowercased name: 0 it starts with the whole query,
 * 1 a word of it starts with the first query word, 2 it only contains
 * every query word somewhere; -1 when a query word is missing */
static int res_rank(const char *low, const char *q,
		    const char *const *words, int nwords)
{
	int i;
	const char *p;

	for (i = 0; i < nwords; i++)
		if (!memmem(low, strlen(low), words[i], strlen(words[i])))
			return -1;
	if (!strncmp(low, q, strlen(q)))
		return 0;
	p = low;
	while (p && *p) {
		if (!strncmp(p, words[0], strlen(words[0])))
			return 1;
		p = strchr(p, ' ');
		if (p)
			p++;
	}
	return 2;
}

/* does the game name a come before b in the lists' own order? The
 * lists' own comparison, so the merged results can never be ordered
 * differently from the systems' lists. Equal names: 0, the caller keeps
 * the system order */
static int res_cmp(const char *a, const char *b)
{
	return games_name_cmp(a, b);
}

/* the first game at or after g in the system si with the rank, or the
 * system's count. The ranks come from the array; without it (no memory
 * for it) the name is matched again */
static int res_next(int si, int g, int rank, const char *q,
		    const char *const *words, int nwords)
{
	for (; g < srch_n[si]; g++) {
		if (srch_rank) {
			if (srch_rank[srch_base[si] + g] ==
			    (unsigned char)(rank + 1))
				break;
		} else if (res_rank(res_name(si, g), q, words,
				    nwords) == rank) {
			break;
		}
	}
	return g;
}

/* fill res_list, group by group (the whole-query group, the first-word
 * group, the rest). Every system's list is already sorted, so a group
 * is a merge of the lists: take the earliest of the systems' next
 * matches until the rows are full. No game is moved once it is placed,
 * so a short query over thousands of games stays quick */
static void res_fill(const char *q, const char *const *words, int nwords)
{
	int head[G_SHOWN_MAX];
	int rank, si;

	for (rank = 0; rank < 3 && res_n < RES_MAX; rank++) {
		for (si = 0; si < G_SHOWN_MAX; si++)
			head[si] = srch_g[si] ? res_next(si, 0, rank, q,
							 words, nwords) : 0;
		while (res_n < RES_MAX) {
			int best = -1;

			for (si = 0; si < G_SHOWN_MAX; si++) {
				if (!srch_g[si] || head[si] >= srch_n[si])
					continue;
				if (best < 0 ||
				    res_cmp(srch_g[si][head[si]].name,
					    srch_g[best][head[best]].name) < 0)
					best = si;
			}
			if (best < 0)
				break;		/* the group is done */
			res_list[res_n].sys = best;
			res_list[res_n].game = head[best];
			res_n++;
			head[best] = res_next(best, head[best] + 1, rank, q,
					      words, nwords);
		}
	}
}

/* run the query over the working set: every game is ranked and counted
 * once, then res_list gets at most RES_MAX of them in ranked order; the
 * selection restarts with every query change. */
static void search_run(void)
{
	char q[SRCH_LIMIT + 1];
	const char *words[64];
	int nwords = 0, si, g, qlen, rank;
	const char *p;

	res_n = 0;
	res_total = 0;
	if (search_ren) {
		res_hasq = 0;
		return;
	}
	/* the trimmed, lowercased query */
	p = srch_text;
	while (*p == ' ')
		p++;
	qlen = (int)strlen(p);
	while (qlen && p[qlen - 1] == ' ')
		qlen--;
	if (qlen > SRCH_LIMIT)
		qlen = SRCH_LIMIT;
	for (int i = 0; i < qlen; i++)
		q[i] = low_char(p[i]);
	q[qlen] = 0;
	res_hasq = qlen > 0;
	if (!res_hasq) {
		res_sel = 0;
		return;
	}
	/* the words */
	p = q;
	while (*p) {
		while (*p == ' ')
			p++;
		if (!*p)
			break;
		if (nwords < (int)(sizeof(words) / sizeof(words[0])))
			words[nwords++] = p;
		while (*p && *p != ' ')
			p++;
	}
	if (!nwords) {
		res_hasq = 0;
		res_sel = 0;
		return;
	}
	/* res_rank() matches one word at a time: end each at its space.
	 * The whole query keeps its spaces in a copy of its own */
	{
		char split[SRCH_LIMIT + 1];
		int i;

		memcpy(split, q, (size_t)qlen + 1);
		for (i = 0; i < nwords; i++) {
			char *w = split + (words[i] - q);

			words[i] = w;
			w += strcspn(w, " ");
			*w = 0;
		}
		for (si = 0; si < G_SHOWN_MAX; si++) {
			if (!srch_g[si])
				continue;
			for (g = 0; g < srch_n[si]; g++) {
				rank = res_rank(res_name(si, g), q, words,
						nwords);
				if (srch_rank)
					srch_rank[srch_base[si] + g] =
						(unsigned char)(rank + 1);
				if (rank >= 0)
					res_total++;
			}
		}
		if (res_list)
			res_fill(q, words, nwords);
	}
#ifdef X7_HEADLESS
	/* the test harness checks the drawn rows against this line */
	fprintf(stderr,
		"x7fe: search \"%s\": %d matches, %d rows kept\n",
		q, res_total, res_n);
#endif
	res_sel = 0;
}

/* reading the lists of every system takes a while the first time: say
 * so, as at boot, instead of leaving the page that was up looking
 * stuck */
static void show_search_loading(void)
{
	int i, n = games_nshown();

	for (i = 0; i < n && games_loaded(i); i++)
		;
	if (i == n)
		return;
	gfx_set_clip(0, 0, 640, 480);
	gfx_fill(0, 0, 640, 480, C_BG);
	gfx_text_center(320, 232, 16, C_INK2, T("Loading games..."));
	fb_present(gfx_hi[0], 0, 480);
	/* every row of the screen changed behind draw_frame()'s back */
	prev_hy0 = 0;
	prev_hy1 = 480;
	force_next_full = 1;
#ifdef X7_HEADLESS
	script_snapshot("loading");
#endif
}

/* open the Search page: all = every shown system, else the one sys;
 * home says whether leaving goes back to Home */
void open_search_page(int all, int sys, int home)
{
	srch_home = home;
	if (all)
		show_search_loading();
	open_search(all, sys);
	kbd_open(0, srch_text);	/* the matching ignores case: no capitals */
	state = ST_SEARCH;
	trans_t = 0;
	float_a = 0;
	ui_seq++;
}

/* open the Rename page for the selected game: the keyboard over its
 * current display name, no results */
void open_rename(void)
{
	open_search(0, cur_sys);
	search_ren = 1;
	res_hasq = 0;
	snprintf(srch_text, sizeof(srch_text), "%s",
		 cur_games[sel_game].name);
	kbd_open(1, srch_text);	/* names start each word in a capital */
	state = ST_SEARCH;
	trans_t = 0;
	float_a = 0;
	ui_seq++;
}

/* DONE/START on the Rename page: save the name (an empty one removes
 * the game's own name, the file name shows) and return to the Game
 * page with the same game selected (it may have moved in the sorted
 * list). On a failure the page stays, so the text can be fixed or
 * SELECT can cancel. */
static void rename_save(void)
{
	int ni = games_rename(cur_sys, sel_game, srch_text);

	if (ni < 0) {
		if (ni == -2)
			set_toast(T("gamelist.xml is damaged: rename not "
				    "saved"));
		else if (ni == -3)
			set_toast(T("Could not save the name: the card "
				  "refused the write."));
		else if (ni == -4)
			set_toast(T("gamelist.xml is too big to edit"));
		else
			set_toast(T("Could not save the name."));
		return;
	}
	sel_game = ni;
	gscroll = gscroll_target = (float)sel_game;
	search_free();
	state = ST_GAME;
	trans_t = 0;
	float_a = 0;
	ui_seq++;
}

/* open the selected result: that system's Game page with the game
 * selected and centred at once (no scroll animation) */
static void open_result(void)
{
	struct sres r = res_list[res_sel];
	char file[512];
	int place;

	snprintf(file, sizeof(file), "%s", srch_g[r.sys][r.game].file);
	search_free();
	open_system(r.sys);
	/* the result may be in a folder: that folder is opened, and the
	 * game's place there is what is selected */
	place = games_reveal(r.sys, file);
	if (place >= 0) {
		cur_games = games_list(r.sys, &cur_ngames);
		r.game = place;
	}
	/* Home should show the system the result belongs to when the
	 * Game page is left again: select it there and centre the
	 * carousel on it at once (the game scroll is set below, after
	 * the selection is clamped) */
	sel_sys = r.sys;
	scroll = scroll_target = (float)r.sys;
	sel_game = r.game;
	if (sel_game >= cur_ngames)
		sel_game = cur_ngames - 1;
	if (sel_game < 0)
		sel_game = 0;
	gscroll = gscroll_target = (float)sel_game;
#ifdef X7_HEADLESS
	view_dump("result");
#endif
}

/* the hint groups of the page while the keyboard has the focus, for
 * draw_ui(): the letters and labels (the arrays stay valid until the
 * next call) and how many there are. 0 when the results have the focus
 * (ui.c has the hints of that). draw_hints() shortens a line that is
 * wider than the screen, from the left. */
int search_hints(const char *const **letters, const char *const **labels)
{
	static const char *const sl[] = { "X", "Y", "B", "START", "A" };
	static const char *const rl[] = { "SELECT", "X", "Y", "B", "START",
		"A" };
	static const char *sn[5] = { N_("SHIFT"), N_("SPACE"), N_("DELETE"),
		N_("RESULTS"), N_("TYPE") };
	static const char *rn[6] = { N_("CANCEL"), N_("SHIFT"), N_("SPACE"),
		N_("DELETE"), N_("SAVE"), N_("TYPE") };
	int n = search_ren ? 6 : 5;

	if (!search_ren && !kbd_focus_on())
		return 0;
	*letters = search_ren ? rl : sl;
	*labels = search_ren ? rn : sn;
	/* B closes the page while the query is truly empty (not even
	 * spaces), deletes a character otherwise */
	sn[2] = srch_text[0] ? N_("DELETE") : N_("CLOSE");
	/* a line too wide for the screen is draw_hints()'s to shorten */
	return n;
}

/* the Search / Rename page: the title, the text field, the results
 * (Search only) and the keyboard. The page is static: it redraws only
 * when something changed (the full-frame rule watches ui_seq and
 * kbd_seq). */
void draw_search(void)
{
	char title[160], buf[160], count[32];
	int i, win, y, titlew = 560;

	if (search_ren)
		snprintf(title, sizeof(title), "%s", T("Rename"));
	else if (search_all)
		snprintf(title, sizeof(title), "%s", T("Search all games"));
	else {
		const struct gsystem *s = games_get(srch_sys);

		snprintf(title, sizeof(title), T("Search %s"),
			 s ? s->name : "?");
	}
	/* the count line: nothing when there is no query. The title
	 * stops short of it */
	count[0] = 0;
	if (!search_ren && res_hasq) {
		if (!res_total)
			snprintf(count, sizeof(count), "%s",
				 T("No games found"));
		else
			snprintf(count, sizeof(count),
				 i18n_ntr("%d games", res_total), res_total);
		titlew -= gfx_text_width(15, count) + 12;
	}
	gfx_text_fit(buf, sizeof(buf), 20, titlew, title);
	rtl_text_start(40, 62, 20, C_INK, buf);
	/* the text field: C_SEL with a 2 px white border, like the
	 * panels; the query at size 20 with 12 px padding and the caret
	 * after it (no blinking, no redraws when nothing changes); the
	 * grey placeholder when empty. A query longer than the field
	 * scrolls so the caret stays at its right edge */
	gfx_round_rect(40, 96, 560, 40, 10, C_BORDER);
	gfx_round_rect(42, 98, 556, 36, 8, C_PANEL);
	if (srch_text[0]) {
		int tw = gfx_text_width(20, srch_text);
		int off = tw > 536 ? tw - 536 + 2 : 0;

		int c[4];

		/* the field's clip inside the frame's: a frame that redraws
		 * only some rows (a toast fading) must not draw the query
		 * again over itself outside them */
		gfx_get_clip(&c[0], &c[1], &c[2], &c[3]);
		gfx_set_clip(c[0] > 42 ? c[0] : 42, c[1] > 98 ? c[1] : 98,	/* rtl: same - the field, symmetric */
			     c[2] < 598 ? c[2] : 598, c[3] < 134 ? c[3] : 134);
		/* by the text's own direction: a right-to-left query
		 * reads from the right, its caret at its left end */
		if (gfx_text_is_rtl(srch_text)) {
			gfx_text_right(588 + off, 106, 20, C_INK, srch_text);	/* rtl: same - the text's own direction */
			gfx_fill(584 - tw + off, 104, 2, 24, C_ACCENT);	/* rtl: same - its caret */
		} else {
			gfx_text(52 - off, 106, 20, C_INK, srch_text);	/* rtl: same - the text's own direction */
			gfx_fill(52 + tw - off + 2, 104, 2, 24, C_ACCENT);	/* rtl: same - its caret */
		}
		gfx_set_clip(c[0], c[1], c[2], c[3]);	/* rtl: same - the clip as it was */
	} else {
		rtl_text_start(52, 106, 20, C_INK2, T("Type a name"));
	}
	if (!search_ren) {
		/* the rows: the window scrolls to keep the selected one
		 * visible; the selected row has the C_SEL background
		 * and C_ACCENT text, as the options panel's rows */
		win = res_sel > RES_ROWS / 2 ? res_sel - RES_ROWS / 2 : 0;
		if (win > res_n - RES_ROWS)
			win = res_n - RES_ROWS;
		if (win < 0)
			win = 0;
		/* while the keyboard has the focus the rows stay
		 * plain (only one thing is highlighted at a time);
		 * the selected row is highlighted once the results
		 * have the focus */
		for (i = win; i < res_n && i < win + RES_ROWS; i++) {
			const struct sres *r = &res_list[i];
			const struct gsystem *rs = games_get(r->sys);
			int maxw = 536;

			y = 148 + (i - win) * 32;
			if (i == res_sel && !kbd_focus_on())
				gfx_round_rect(40, y, 560, 30, 8, C_SEL);
			if (search_all && rs) {
				maxw = 536 - gfx_text_width(15, rs->name) -
				       12;
				if (maxw < 40)
					maxw = 40;
			}
			gfx_text_fit(buf, sizeof(buf), 16, maxw,
				     srch_g[r->sys][r->game].name);
			rtl_text_start(52, y + 7, 16,
				       i == res_sel && !kbd_focus_on() ?
				       C_ACCENT : C_INK, buf);
			if (search_all && rs)
				rtl_text_end(588, y + 8, 15, C_INK2,
					     rs->name);
		}
		/* at the end beside the title, on its baseline */
		if (count[0])
			rtl_text_end(600, 67, 15, C_INK2, count);
	}
	kbd_draw();
}

/* the Search / Rename page owns the buttons. The keyboard types
 * (START/DONE is DONE); on the Search page START/DONE moves the
 * focus to the results, the results navigate and open, B goes back
 * to the keyboard. B on a truly empty query (not even spaces - a
 * query of spaces only deletes its last one) or on an empty Rename
 * field closes the page, selection unchanged */
void search_key(int k)
{
	if (search_ren) {
		if (k == K_SELECT || (k == K_B && !srch_text[0])) {
			search_free();
			state = ST_GAME;
			trans_t = 0;
			float_a = 0;
			ui_seq++;
		} else if (kbd_key(k, srch_text, sizeof(srch_text),
				   REN_LIMIT))
			rename_save();
		return;
	}
	if (kbd_focus_on()) {
		char before[sizeof(srch_text)];

		if (k == K_B && !srch_text[0]) {
			close_search();
			return;
		}
		memcpy(before, srch_text, sizeof(before));
		if (kbd_key(k, srch_text, sizeof(srch_text),
			   SRCH_LIMIT)) {
			/* DONE/START: the results, when there are any */
			if (res_n > 0) {
				kbd_focus(0);
				ui_seq++;
			}
		} else if (strcmp(before, srch_text))
			search_run();	/* the query changed (a move of the
					   focus or of Shift leaves it) */
		return;
	}
	/* the results have the focus */
	if (k == K_UP) {
		if (res_sel > 0) {
			res_sel--;
			ui_seq++;
		} else {
			kbd_focus(1);
			ui_seq++;
		}
	} else if (k == K_DOWN) {
		if (res_sel < res_n - 1) {
			res_sel++;
			ui_seq++;
		}
	} else if (k == K_L2) {
		res_sel -= RES_ROWS;
		if (res_sel < 0)
			res_sel = 0;
		ui_seq++;
	} else if (k == K_R2) {
		res_sel += RES_ROWS;
		if (res_sel > res_n - 1)
			res_sel = res_n - 1;
		ui_seq++;
	} else if (k == K_A) {
		open_result();
	} else if (k == K_B || k == K_START) {
		kbd_focus(1);	/* back to the keyboard */
		ui_seq++;
	}
}

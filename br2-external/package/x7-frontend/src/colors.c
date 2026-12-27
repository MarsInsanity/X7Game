// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * colors - where a game's cartridge colour comes from. The setting is
 * looked up through the settings API, but a settings file can be long and
 * the carousel asks for several games every frame, so the answers are kept
 * in a small cache keyed by the game's entry name (which survives sorting
 * and renaming of the shown list). The shell reference of a media model is
 * a property of the model, so it is computed once per system.
 */
#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "colors.h"
#include "games.h"
#include "labels.h"
#include "scene.h"
#include "settings.h"
#include "tint.h"

/* the two tables must offer the same presets in the same order */
typedef char colors_npresets_check[
	COLORS_NPRESETS == TINT_NPRESETS ? 1 : -1];

/*
 * The setting values are tint_preset_names in lower case, derived here at
 * run time: binding them by position to a second hand-written table would
 * silently map a saved "red" to another colour if tint.c's order ever
 * changed.
 */
static char preset_value[COLORS_NPRESETS][16];
static int preset_ready;

static void preset_init(void)
{
	int i, k;

	if (preset_ready)
		return;
	preset_ready = 1;
	for (i = 0; i < COLORS_NPRESETS && i < TINT_NPRESETS; i++) {
		for (k = 0; k < (int)sizeof(preset_value[i]) - 1 &&
			    tint_preset_names[i][k]; k++)
			preset_value[i][k] = (char)tolower(
				(unsigned char)tint_preset_names[i][k]);
		preset_value[i][k] = 0;
	}
}

/* the setting's mode, -1 until it has been read, and each system's own
 * switch (by its index in the full list: 0 not read, 1 off, 2 on) */
static int auto_mode = -1;
static signed char sys_auto[G_SLOTS];

/* -------------------------------------------------------- the choices */

/*
 * A cache of setting reads. Keyed by the system's own index and the game's
 * entry name; the least recently used entry goes out when it is full.
 * 24 entries of ~300 bytes is manageable on the console and covers a
 * carousel edge and the options/colour pages several times over.
 */
#define CHOICE_CACHE	24
struct choice {
	int used;
	int gen;
	int si;
	unsigned long long tick;
	char entry[G_ENTRY_MAX];
	char value[16];
};
static struct choice ccache[CHOICE_CACHE];
static int ccache_gen = 1;
static unsigned long long ccache_tick;

static struct choice *cache_find(int si, const char *entry)
{
	int i;

	for (i = 0; i < CHOICE_CACHE; i++) {
		struct choice *c = &ccache[i];

		if (c->used && c->gen == ccache_gen && c->si == si &&
		    !strcmp(c->entry, entry)) {
			c->tick = ++ccache_tick;	/* a hit is recent */
			return c;
		}
	}
	return NULL;
}

static struct choice *cache_put(int si, const char *entry,
				const char *value)
{
	struct choice *c = cache_find(si, entry);
	size_t n;
	int i;

	if (!c) {
		for (i = 0; i < CHOICE_CACHE; i++)
			if (!ccache[i].used) {
				c = &ccache[i];
				break;
			}
	}
	if (!c) {
		c = &ccache[0];
		for (i = 1; i < CHOICE_CACHE; i++)
			if (ccache[i].gen != ccache_gen ||
			    ccache[i].tick < c->tick)
				c = &ccache[i];
	}
	n = strlen(entry);
	if (n >= sizeof(c->entry))
		n = sizeof(c->entry) - 1;
	memcpy(c->entry, entry, n);
	c->entry[n] = 0;
	if (value)
		snprintf(c->value, sizeof(c->value), "%s", value);
	else
		c->value[0] = 0;
	c->used = 1;
	c->gen = ccache_gen;
	c->si = si;
	c->tick = ++ccache_tick;
	return c;
}

static int preset_index(const char *value)
{
	int i;

	preset_init();
	for (i = 0; i < COLORS_NPRESETS; i++)
		if (!strcmp(value, preset_value[i]))
			return i;
	return -1;
}

/* only the values this build knows are a choice: anything else reads
 * back as "the game has none" */
static int value_known(const char *value)
{
	return value && (!strcmp(value, "original") ||
			 !strcmp(value, "auto") ||
			 preset_index(value) >= 0);
}

void colors_invalidate(void)
{
	ccache_gen++;
	auto_mode = -1;
	memset(sys_auto, 0, sizeof(sys_auto));
}

const char *colors_choice(int sys, int game)
{
	struct choice *c;
	char entry[G_ENTRY_MAX];
	int si;

	/* (on the Favorites page too, the game's own system: two systems may
	 * have a game of one name) */
	if (games_entry(sys, game, entry, sizeof(entry)) ||
	    (si = games_sys_index(games_game_sys(sys, game))) < 0)
		return NULL;
	c = cache_find(si, entry);
	if (!c) {
		const char *v = games_setting_own(sys, game, "color");

		if (!value_known(v))
			v = NULL;
		c = cache_put(si, entry, v);
	}
	return c->value[0] ? c->value : NULL;
}

int colors_set_choice(int sys, int game, const char *value)
{
	char entry[G_ENTRY_MAX];
	int si;

	if (games_entry(sys, game, entry, sizeof(entry)) ||
	    (si = games_sys_index(games_game_sys(sys, game))) < 0)
		return -1;
	if (!value_known(value))
		value = NULL;
	if (games_setting_set(sys, game, "color", value))
		return -1;
	/* The cached answer is updated with the file: a later lookup is a
	 * cache hit and does not re-read the setting, so the browse result
	 * has to be live here at once. */
	cache_put(si, entry, value);
	return 0;
}

/* --------------------------------------------- the automatic colours */

/* the systems the default colours: the Game Boys (systems.txt's folders) */
/* i18n: no */
static const char *const default_on[] = { "gb", "gbc", "gba", NULL };

/* nothing stored: the default is in force */
static int auto_default(void)
{
	return !settings_get("*", "*", "auto_colors");
}

static int default_has(const char *folder)
{
	int i;

	for (i = 0; default_on[i]; i++)
		if (!strcmp(folder, default_on[i]))
			return 1;
	return 0;
}

/* the default written out, before the first change made from it: Per
 * system, and the three systems' own lines (also those with no games
 * yet: theirs applies once games appear). Inside a hold, one write. */
static int auto_materialize(void)
{
	int i, rc = 0;

	if (!auto_default())
		return 0;
	settings_hold();
	/* i18n: no */
	rc |= settings_set("*", "*", "auto_colors", "system");
	for (i = 0; default_on[i]; i++)
		rc |= settings_set(default_on[i], "*", "auto_colors", "on");
	rc |= settings_release();
	return rc ? -1 : 0;
}

int colors_auto_mode(void)
{
	if (auto_mode < 0) {
		const char *v = settings_get("*", "*", "auto_colors");

		/* i18n: no */
		auto_mode = !v ? COLORS_AUTO_SYSTEMS :
			    !strcmp(v, "on") ? COLORS_AUTO_ALL :
			    !strcmp(v, "system") ? COLORS_AUTO_SYSTEMS :
			    COLORS_AUTO_OFF;
#ifdef X7_HEADLESS
		fprintf(stderr, "x7fe: colors mode=%d stored=%s\n", auto_mode,
			v ? v : "-");
#endif
	}
	return auto_mode;
}

int colors_auto_set_mode(int mode)
{
	/* Off is a line of its own now: no line is the default */
	/* i18n: no */
	const char *v = mode == COLORS_AUTO_ALL ? "on" :
			mode == COLORS_AUTO_SYSTEMS ? "system" : "off";

	/* Per system chosen from the default keeps the Game Boys on */
	if (mode == COLORS_AUTO_SYSTEMS && auto_materialize())
		return -1;
	if (settings_set("*", "*", "auto_colors", v))
		return -1;
	auto_mode = mode;
	memset(sys_auto, 0, sizeof(sys_auto));
	return 0;
}

int colors_auto_sys(int sys)
{
	const struct gsystem *s = games_get(sys);
	int si = games_sys_index(sys);

	if (!s || si < 0 || games_is_favorites(sys))
		return 0;
	if (!sys_auto[si]) {
		const char *v = settings_get(s->folder, "*", "auto_colors");

		if (auto_default())
			sys_auto[si] = default_has(s->folder) ? 2 : 1;
		else
			sys_auto[si] = v && !strcmp(v, "on") ? 2 : 1;
#ifdef X7_HEADLESS
		fprintf(stderr, "x7fe: colors auto %s=%d mode=%d default=%d\n",
			s->folder, sys_auto[si] == 2, colors_auto_mode(),
			auto_default());
#endif
	}
	return sys_auto[si] == 2;
}

int colors_auto_sys_set(int sys, int on)
{
	const struct gsystem *s = games_get(sys);
	int si = games_sys_index(sys);

	if (!s || si < 0 || games_is_favorites(sys))
		return -1;
	if (auto_materialize())
		return -1;
	if (settings_set(s->folder, "*", "auto_colors", on ? "on" : NULL))
		return -1;
	memset(sys_auto, 0, sizeof(sys_auto));
	sys_auto[si] = on ? 2 : 1;
	return 0;
}

int colors_auto_for(int sys)
{
	switch (colors_auto_mode()) {
	case COLORS_AUTO_ALL:
		return 1;
	case COLORS_AUTO_SYSTEMS:
		return colors_auto_sys(sys);
	}
	return 0;
}

int colors_auto_toggle_system(int sys)
{
	int mode = colors_auto_mode(), on = colors_auto_for(sys);
	int n = games_nshown(), i, rc = 0;

	/* the default written out first (a hold of its own: holds do not
	 * nest), then several lines change, written to the card once */
	if (auto_materialize())
		return -1;
	settings_hold();
	if (mode == COLORS_AUTO_SYSTEMS) {
		rc |= colors_auto_sys_set(sys, !on);
	} else {
		/* All -> this one off, the others on; Off -> only this one */
		for (i = 0; i < n; i++)
			if (!games_is_favorites(i))
				rc |= colors_auto_sys_set(i,
					mode == COLORS_AUTO_ALL ? i != sys :
					i == sys);
		rc |= colors_auto_set_mode(COLORS_AUTO_SYSTEMS);
	}
	rc |= settings_release();
	/* whatever happened, read it again from what the settings hold */
	colors_invalidate();
	return rc ? -1 : 0;
}

int colors_reset_choices(void)
{
	int rc = settings_drop_key("color");

	ccache_gen++;	/* every cached choice is gone */
	return rc;
}
/* ------------------------------------------------- the shell reference */

static uint16_t sys_ref[G_SLOTS];
static signed char sys_ref_ok[G_SLOTS];	/* 0 unknown, 1 none,
					   2 has shell */

int colors_shell_ref(int sys, uint16_t *ref)
{
	int si = games_sys_index(sys);

	if (si < 0)
		return 0;
	if (!sys_ref_ok[si]) {
		struct x7_system *s = games_model(sys);
		uint16_t r;

		/* a NULL model (out of memory, say) is not "no shell":
		 * leave it uncached, so a later frame after the model is
		 * loaded can still find its shell reference */
		if (!s)
			return 0;
		r = tint_shell_ref(&s->media);
		sys_ref[si] = r;
		sys_ref_ok[si] = r ? 2 : 1;
	}
	if (ref)
		*ref = sys_ref[si];
	return sys_ref_ok[si] == 2;
}

int colors_label_auto(int sys, int game, uint16_t *out)
{
	return games_label_auto(sys, game, out);
}

/* -------------------------------------------------- the effective tint */

static int pv_on, pv_sys = -1, pv_game = -1;
static uint16_t pv_tint;

void colors_preview_set(int sys, int game, uint16_t tint)
{
	pv_on = 1;
	pv_sys = sys;
	pv_game = game;
	pv_tint = tint;
}

void colors_preview_clear(void)
{
	pv_on = 0;
	pv_sys = pv_game = -1;
}

int colors_game_tint(int sys, int game, uint16_t *tint, uint16_t *ref)
{
	const char *choice;
	uint16_t r, a;
	int i, ms = games_game_sys(sys, game);

	if (ms < 0)
		ms = sys;
	if (!colors_shell_ref(ms, &r))
		return 0;
	if (pv_on && sys == pv_sys && game == pv_game) {
		if (!pv_tint)
			return 0;	/* browsing Original */
		if (tint)
			*tint = pv_tint;
		if (ref)
			*ref = r;
		return 1;
	}
	choice = colors_choice(sys, game);
	if (choice) {
		if (!strcmp(choice, "original"))
			return 0;
		if (!strcmp(choice, "auto")) {
			if (!colors_label_auto(sys, game, &a))
				return 0;
		} else if ((i = preset_index(choice)) >= 0) {
			a = tint_presets[i];
		} else {
			return 0;
		}
	} else if (colors_auto_for(ms) && colors_label_auto(sys, game, &a)) {
		/* the setting fills in a game with no own choice */
	} else {
		return 0;
	}
	if (tint)
		*tint = a;
	if (ref)
		*ref = r;
	return 1;
}

const char *colors_preset_label(int i)
{
	return i >= 0 && i < TINT_NPRESETS ? tint_preset_names[i] : "";
}

const char *colors_preset_value(int i)
{
	preset_init();
	return i >= 0 && i < COLORS_NPRESETS ? preset_value[i] : "";
}

uint16_t colors_preset_tint(int i)
{
	return i >= 0 && i < TINT_NPRESETS ? tint_presets[i] : 0;
}

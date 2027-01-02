// SPDX-License-Identifier: GPL-3.0-or-later
/* diagdata - the system side of the visibility inspector. */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "diagdata.h"
#include "gmeta.h"
#include "i18n.h"
#include "ports.h"
#include "security.h"

static int find_menu(const char *folder)
{
	int i;

	for (i = 0; i < games_total(); i++)
		if (!strcmp(games_sys(i)->folder, folder))
			return i;
	return -1;
}

static int add_system(struct diag_report *r, const char *folder,
		      const char *name, const char *emus, int defined)
{
	struct diag_system *ns, *s;
	char list[256], *tok, *save;

	ns = realloc(r->systems, (size_t)(r->nsystems + 1) * sizeof(*ns));
	if (!ns) {
		errno = ENOMEM;
		return -1;
	}
	r->systems = ns;
	s = &ns[r->nsystems];
	memset(s, 0, sizeof(*s));
	s->folder = strdup(folder);
	if (!s->folder) {
		errno = ENOMEM;
		return -1;
	}
	snprintf(s->name, sizeof(s->name), "%s", name);
	snprintf(s->emus, sizeof(s->emus), "%s", emus);
	s->defined = defined;
	s->menu_index = -1;
	s->top_entries = -1;
	s->folder_error = ENOENT;
	s->reason = DS_SCAN_ERROR;
	snprintf(list, sizeof(list), "%s", emus);
	for (tok = strtok_r(list, ",", &save); tok;
	     tok = strtok_r(NULL, ",", &save)) {
		size_t used;

		if (!games_emu_there(tok))
			continue;
		s->nemu++;
		used = strlen(s->installed);
		snprintf(s->installed + used, sizeof(s->installed) - used,
			 "%s%s", used ? "," : "", tok);
	}
	r->nsystems++;
	return r->nsystems - 1;
}

static void folder_state(struct diag_system *s)
{
	char path[300], full[600];
	struct dirent *de;
	DIR *d;

	s->menu_index = find_menu(s->folder);
	snprintf(path, sizeof(path), "%s/%s", ROMS, s->folder);
	path_of(full, sizeof(full), path);
	d = opendir(full);
	if (!d) {
		s->top_entries = -1;
		s->folder_error = errno;
		return;
	}
	s->top_entries = 0;
	s->folder_error = 0;
	while ((errno = 0, de = readdir(d)))
		if (strcmp(de->d_name, ".") && strcmp(de->d_name, ".."))
			s->top_entries++;
	if (errno) {
		s->top_entries = -1;
		s->folder_error = errno;
	}
	closedir(d);
	if (s->menu_index >= 0) {
		int ci = ports_is(s->folder) ? G_PORTS : s->menu_index;
		const char *cf = games_count_folder(ci);

		if (cf && !strcmp(cf, s->folder)) {
			const struct gcount *c = games_count_get(ci);

			s->all_games = c->files;
			s->shown_games = c->games;
		}
	}
}

static int same_file(const char *a, const char *b)
{
	struct stat x, y;

	return !stat(a, &x) && !stat(b, &y) &&
	       x.st_dev == y.st_dev && x.st_ino == y.st_ino;
}

static int game_reason_for(const struct diag_system *s, const struct ggame *g)
{
	char entry[G_ENTRY_MAX];

	if (!s->defined)
		return DF_UNKNOWN_FOLDER;
	if (!s->nemu)
		return DF_NO_EMULATOR;
	if (s->menu_index < 0 && s->defined != 2)
		return DF_LIST_FULL;
	if (gmeta_hides(&g->meta)) {
		if (gmeta_hide_nongames() && (g->meta.flags & GMETA_NOTGAME))
			return DF_NOTGAME;
		if (gmeta_hide_nongames() && (g->meta.flags & GMETA_HIDDEN))
			return DF_META_HIDDEN;
		if (gmeta_hide_unscraped() && (g->meta.flags & GMETA_SCRAPED) &&
		    !(g->meta.flags & GMETA_LISTED))
			return DF_UNSCRAPED;
		return DF_CUSTOM_HIDDEN;
	}
	if (sec_child_on()) {
		if (games_key_of(s->folder, g, entry, sizeof(entry)))
			return DF_PATH_LONG;
		if (!sec_game_visible(s->folder, entry))
			return sec_system_visible(s->folder) ? DF_CHILD_GAME :
			       DF_CHILD_SYSTEM;
	}
	if (g->meta.flags & GMETA_UNSUPPORTED)
		return DF_UNSUPPORTED;
	return DF_SHOWN;
}

int diag_game_reason(struct diag_report *r, int game)
{
	if (r->current < 0 || r->current >= r->nsystems ||
	    game < 0 || game >= r->ngames)
		return DF_SCAN_ERROR;
	return game_reason_for(&r->systems[r->current], &r->games[game]);
}

static int scan_visibility(const struct diag_system *s, int *all, int *custom,
			   int *child, int *shown, int *skips)
{
	struct gscan_diag diag = { 0 };
	struct ggame *g = NULL;
	int i, n;

	*all = *custom = *child = *shown = *skips = 0;
	n = games_scan_unfiltered(s->folder, &g, &diag);
	*skips = diag.count;
	if (n < 0)
		return -1;
	*all = n;
	for (i = 0; i < n; i++) {
		int reason = game_reason_for(s, &g[i]);

		if (reason == DF_SHOWN || reason == DF_UNSUPPORTED)
			(*shown)++;
		else if (reason >= DF_NOTGAME && reason <= DF_CUSTOM_HIDDEN)
			(*custom)++;
		else if (reason == DF_CHILD_SYSTEM || reason == DF_CHILD_GAME ||
			 reason == DF_PATH_LONG)
			(*child)++;
	}
	free(g);
	return 0;
}

static void set_reason(struct diag_system *s)
{
	int all, custom, child, shown, skips;

	if (!s->defined)
		s->reason = DS_UNKNOWN_FOLDER;
	else if (!s->nemu)
		s->reason = DS_NO_EMULATOR;
	else if (s->menu_index < 0 && s->defined != 2)
		s->reason = DS_LIST_FULL;
	else if (s->top_entries < 0)
		s->reason = DS_NO_FOLDER;
	else if (!s->top_entries)
		s->reason = DS_EMPTY_FOLDER;
	else if (s->all_games > 0 && s->shown_games > 0)
		s->reason = DS_SHOWN;
	else if (s->defined == 2 && s->menu_index < 0)
		s->reason = DS_NO_GAMES;
	else if (s->defined == 2 && s->all_games > 0 && sec_child_on())
		s->reason = DS_CHILD_HIDDEN;
	else if (scan_visibility(s, &all, &custom, &child, &shown, &skips)) {
		s->reason = DS_SCAN_ERROR;
		s->folder_error = ENOMEM;
	} else {
		s->all_games = all;
		s->shown_games = shown;
		s->skips = skips;
		if (shown > 0)
			s->reason = DS_SHOWN;
		else if (!all)
			s->reason = skips ? DS_SCAN_LIMIT : DS_NO_GAMES;
		else if (custom == all)
			s->reason = DS_CUSTOM_HIDDEN;
		else if (child == all)
			s->reason = DS_CHILD_HIDDEN;
		else
			s->reason = DS_MIXED_HIDDEN;
	}
}

static int parse_systems(struct diag_report *r)
{
	char full[600], line[512];
	FILE *f;
	int i, found, at;

	path_of(full, sizeof(full), G_SYSTEMS_FILE);
	f = fopen(full, "re");
	if (!f)
		return -1;
	while ((errno = 0, fgets(line, sizeof(line), f))) {
		char folder[32], emus[256], *name;
		int used, cut, c;

		cut = !strchr(line, '\n') && !feof(f);
		if (cut)
			while ((c = getc(f)) != EOF && c != '\n')
				;
		if (line[0] == '#' ||
		    sscanf(line, "%31s %255s %n", folder, emus, &used) < 2)
			continue;
		name = line + used;
		name[strcspn(name, "\r\n")] = 0;
		at = add_system(r, folder, *name ? name : folder, emus, 1);
		if (at < 0) {
			int error = errno ? errno : ENOMEM;

			fclose(f);
			errno = error;
			return -1;
		}
		r->systems[at].line_long = cut;
		folder_state(&r->systems[at]);
	}
	if (ferror(f)) {
		int error = errno ? errno : EIO;

		fclose(f);
		errno = error;
		return -1;
	}
	if (fclose(f))
		return -1;
	for (i = 0, found = 0; i < r->nsystems; i++)
		if (!strcmp(r->systems[i].folder, PORTS_FOLDER))
			found = 1;
	if (!found) {
		at = add_system(r, PORTS_FOLDER, T("Ports"), PORTS_EMU, 2);
		if (at < 0)
			return -1;
		r->systems[at].nemu = ports_available() ? 1 : 0;
		if (r->systems[at].nemu)
			snprintf(r->systems[at].installed,
				 sizeof(r->systems[at].installed), "%s", PORTS_EMU);
		else
			r->systems[at].installed[0] = 0;
		folder_state(&r->systems[at]);
	}
	return 0;
}

static int add_unknown(struct diag_report *r)
{
	char root[600], full[1400], defined[600], path[300];
	struct dirent *de;
	DIR *d;
	int error;

	path_of(root, sizeof(root), ROMS);
	d = opendir(root);
	if (!d)
		return -1;
	while ((errno = 0, de = readdir(d))) {
		struct stat st;
		int i, at;

		if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, ".."))
			continue;
		if (snprintf(full, sizeof(full), "%s/%s", root, de->d_name) >=
		    (int)sizeof(full) || stat(full, &st) || !S_ISDIR(st.st_mode))
			continue;
		for (i = 0; i < r->nsystems; i++) {
			snprintf(path, sizeof(path), "%s/%s", ROMS,
				 r->systems[i].folder);
			path_of(defined, sizeof(defined), path);
			if (!strcmp(de->d_name, r->systems[i].folder) ||
			    (!strcasecmp(de->d_name, r->systems[i].folder) &&
			     same_file(full, defined)))
				break;
		}
		if (i < r->nsystems)
			continue;
		at = add_system(r, de->d_name, de->d_name, "", 0);
		if (at < 0) {
			error = errno ? errno : ENOMEM;
			closedir(d);
			errno = error;
			return -1;
		}
		folder_state(&r->systems[at]);
	}
	error = errno;
	if (closedir(d) && !error)
		error = errno;
	if (error) {
		errno = error;
		return -1;
	}
	return 0;
}

int diag_systems_load(struct diag_report *r)
{
	int i, error = 0;

	memset(r, 0, sizeof(*r));
	r->current = -1;
#ifdef X7_HEADLESS
	/* the tests force a systems reload error after a page was open */
	{
		const char *t = getenv("X7FE_SYSTEMS_LOAD_ERROR");
		int forced = t ? atoi(t) : 0;

		if (forced) {
			r->load_error = forced;
			return -1;
		}
	}
#endif
	if (parse_systems(r))
		error = errno ? errno : EIO;
	if (add_unknown(r) && !error)
		error = errno ? errno : EIO;
	/* Keep and explain everything read before an error, rather than
	 * replacing a useful partial report with one generic failure. */
	for (i = 0; i < r->nsystems; i++)
		set_reason(&r->systems[i]);
	r->load_error = error;
	return error ? -1 : 0;
}

void diag_report_free(struct diag_report *r)
{
	int i;

	diag_files_clear(r);
	for (i = 0; i < r->nsystems; i++)
		free(r->systems[i].folder);
	free(r->systems);
	memset(r, 0, sizeof(*r));
	r->current = -1;
}

const char *diag_system_value(const struct diag_report *r, int i)
{
	return r->systems[i].reason == DS_SHOWN ? T("Shown") : T("Hidden");
}

const char *diag_system_reason(const struct diag_report *r, int i,
			       char *buf, size_t n)
{
	const struct diag_system *s = &r->systems[i];
	size_t used;

	if (!n)
		return buf;
	switch (s->reason) {
	case DS_SHOWN:
		snprintf(buf, n, T("games shown: %d; startable before filters: %d"),
			 s->shown_games, s->all_games);
		break;
	case DS_UNKNOWN_FOLDER:
		snprintf(buf, n, "%s", T("Hidden: this folder is not listed in systems.txt"));
		break;
	case DS_NO_EMULATOR:
		snprintf(buf, n, T("Hidden: no listed emulator is installed (%s)"),
			 s->emus);
		break;
	case DS_NO_FOLDER:
		snprintf(buf, n, T("Hidden: %s/%s is missing or unreadable (%s)"),
			 ROMS, s->folder, strerror(s->folder_error));
		break;
	case DS_EMPTY_FOLDER:
		snprintf(buf, n, "%s", T("Hidden: the ROM folder is empty"));
		break;
	case DS_NO_GAMES:
		snprintf(buf, n, "%s", T("Hidden: no startable games; every entry is non-game data or grouped content"));
		break;
	case DS_CUSTOM_HIDDEN:
		snprintf(buf, n, T("Hidden: all games excluded by Customization: %d"),
			 s->all_games);
		break;
	case DS_CHILD_HIDDEN:
		snprintf(buf, n, T("Hidden: all games excluded by child mode: %d"),
			 s->all_games);
		break;
	case DS_MIXED_HIDDEN:
		snprintf(buf, n, T("Hidden: games excluded by Customization or child mode: %d"),
			 s->all_games);
		break;
	case DS_LIST_FULL:
		snprintf(buf, n, "%s", T("Hidden: the frontend system list is full"));
		break;
	case DS_SCAN_LIMIT:
		snprintf(buf, n, T("Hidden: scanner skips at name, path, depth or count limits: %d"),
			 s->skips);
		break;
	default:
		snprintf(buf, n, T("Hidden: the folder could not be scanned (%s)"),
			 strerror(s->folder_error));
		break;
	}
	used = strlen(buf);
	if (s->line_long && used < n)
		snprintf(buf + used, n - used, "%s", T("; systems.txt line is cut"));
	return buf;
}

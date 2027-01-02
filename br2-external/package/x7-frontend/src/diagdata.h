// SPDX-License-Identifier: GPL-3.0-or-later
/* diagdata - what the Developer Options visibility inspector explains. */
#ifndef X7_DIAGDATA_H
#define X7_DIAGDATA_H

#include <stddef.h>

#include "games.h"

enum diag_sys_reason {
	DS_SHOWN, DS_UNKNOWN_FOLDER, DS_NO_EMULATOR, DS_NO_FOLDER,
	DS_EMPTY_FOLDER, DS_NO_GAMES, DS_CUSTOM_HIDDEN, DS_CHILD_HIDDEN,
	DS_MIXED_HIDDEN, DS_LIST_FULL, DS_SCAN_LIMIT, DS_SCAN_ERROR,
};

enum diag_file_reason {
	DF_SHOWN, DF_UNSUPPORTED, DF_GAME_FOLDER, DF_GROUPED, DF_CATEGORY,
	DF_UNKNOWN_FOLDER,
	DF_NO_EMULATOR, DF_LIST_FULL, DF_NOTGAME, DF_META_HIDDEN,
	DF_UNSCRAPED, DF_CUSTOM_HIDDEN, DF_CHILD_SYSTEM, DF_CHILD_GAME,
	DF_DOTFILE, DF_GAMELIST, DF_SAVE_FILE, DF_EXTENSION, DF_DATA_FILE,
	DF_MEDIA_FOLDER, DF_NAME_LONG, DF_PATH_LONG, DF_DEPTH_LIMIT,
	DF_NEST_LIMIT,
	DF_TRACK_FILE, DF_SIDECAR_FILE, DF_LINK, DF_EMPTY_FOLDER,
	DF_NOT_STARTABLE, DF_PARENT_EXCLUDED, DF_SCAN_ERROR,
};

struct diag_system {
	char *folder;
	char name[512];
	char emus[256];
	char installed[256];
	int defined;		/* 0 unknown folder, 1 systems.txt, 2 built in */
	int line_long;
	int nemu;
	int menu_index;
	int all_games, shown_games, top_entries, skips;
	int folder_error;
	int reason;
};

struct diag_file {
	char *rel;
	int is_dir, is_link, link_bad, depth;
	unsigned flags;
	int game;		/* index in report.games, or -1 */
	int reason, error, walk_error, stop;
};

struct diag_report {
	struct diag_system *systems;
	int nsystems;
	struct diag_file *files;
	int nfiles;
	struct ggame *games;
	int ngames;
	int current;
	int scan_error, load_error, scan_skips, games_error;
	char **skip_files;
	int nskip_files;
	char *base;
};

int diag_systems_load(struct diag_report *r);
int diag_files_load(struct diag_report *r, int system);
void diag_files_clear(struct diag_report *r);
void diag_report_free(struct diag_report *r);
/* shared with diagfiles.c: the current system and one scanned game */
int diag_game_reason(struct diag_report *r, int game);

const char *diag_system_value(const struct diag_report *r, int i);
const char *diag_system_reason(const struct diag_report *r, int i,
			       char *buf, size_t n);
const char *diag_file_value(const struct diag_report *r, int i);
const char *diag_file_reason(const struct diag_report *r, int i,
			     char *buf, size_t n);

#endif

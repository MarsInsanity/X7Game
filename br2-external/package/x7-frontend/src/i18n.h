// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * i18n - the frontend in the owner's languages: English (the source),
 * Português (Brasil), 简体中文, Русский, Deutsch, Italiano, Français, Español,
 * 日本語, العربية, Bahasa Indonesia, Tagalog, Tiếng Việt, ไทย, Crnogorski and
 * Українська.
 *
 * The English text is the key: T("Device name") is the string in the UI
 * language, or the key itself when the language is English or the string
 * has no translation. The tables are generated from the TSV files of
 * assets/i18n by tools/i18n/gen.py when the frontend is built, sorted, and
 * searched in halves (about eight strcmp for the whole set), so T() is
 * called where the text is drawn or, for the Settings rows, when a page is
 * filled.
 *
 * A string kept in a table and translated where it is used is marked
 * N_("...") (nothing at run time; tools/i18n/extract.py finds it).
 *
 * The language is the setting language= (x7-settings.cfg); its copy on
 * the boot partition gives the loading screen and the X7DATA repair
 * question their language before X7DATA is read, as the theme's does.
 */
#ifndef X7_I18N_H
#define X7_I18N_H

#define T(s)	i18n_tr(s)
#define N_(s)	(s)

#define LANG_MIRROR	"/boot/x7game/language"

/* the string in the UI language (the key when there is none). A format
 * stays checked by the compiler against its arguments (format_arg);
 * gen.py checks every translation against its key */
const char *i18n_tr(const char *key) __attribute__((format_arg(1)));
/* a plural: the form of key for the number n, in the UI language (the
 * caller still formats it with n: snprintf(b, sz, i18n_ntr(k, n), n)) */
const char *i18n_ntr(const char *key, long n) __attribute__((format_arg(1)));

/* before the loading screen: the language of the boot partition's copy */
void i18n_boot(void);
/* once the settings are read: the setting's language (the copy follows) */
void i18n_init(void);
/* change to language index i: everything is drawn again, the copy is
 * written; the setting is the caller's */
void i18n_set(int i);
/* language index i for the strings alone: nothing drawn again, no copy
 * written (x7ui, which runs for an app and may write nothing of the
 * system's) */
void i18n_set_silent(int i);
/* what has to follow a new language: the frontend drops its toast and
 * draws everything again. It defines it; without it, nothing follows */
void i18n_follow(void);

int i18n_count(void);
/* the UI language is written right to left (Arabic): pages mirror their
 * layout (mirror.h) */
int i18n_rtl(void);
int i18n_current(void);
const char *i18n_id(int i);	/* "en", "pt-BR", ... */
const char *i18n_name(int i);	/* the language's own name */
/* the index of id, -1 when it is none of them */
int i18n_find(const char *id);

#endif

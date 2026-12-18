// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * theme - the colours of the frontend: one palette for the light theme and
 * one for the dark theme, and a pointer to the one in use. Every page, panel,
 * the keyboard and the in-game menu take their colours from pal->..., so
 * switching the theme is one pointer and a full redraw. The 3D models keep
 * their own colours.
 *
 * The light palette is the colours the frontend always had; the names tell
 * what a colour is for, not what it looks like (the "ink" of the dark theme
 * is near white).
 *
 * The accent (Settings > Customization > Colors) is one of a few presets:
 * each gives a primary colour, and the accent's family in both themes (the
 * accent text, the filled accent, the selection and the L/R pills' tint,
 * the borders, the keyboard's accent edges) is derived from it, checked
 * for contrast. The first preset is the purple the frontend always had,
 * its values unchanged. pal points at the palette of the theme in use with
 * the accent in use; pal_light and pal_dark are the bases.
 */
#ifndef X7_THEME_H
#define X7_THEME_H

#include <stdint.h>

struct palette {
	uint16_t bg;		/* the page */
	uint16_t ink;		/* text, rings, the battery's level */
	uint16_t ink2;		/* secondary text */
	uint16_t ink3;		/* greyed text, thin lines, scroll bars */
	uint16_t surface;	/* hint buttons, the toast, a switch that is off
				   and cannot be used, the brightness bar */
	uint16_t accent;	/* accent text, icons and lines on the page */
	uint16_t accent_fill;	/* a filled accent (a switch that is on, the
				   slider, a focused key); on_accent is the
				   ink on it */
	uint16_t on_accent;
	uint16_t sel;		/* the selected row, the L and R buttons */
	uint16_t panel;		/* the inside of a panel or a text field */
	uint16_t border;	/* the edge of a panel or a text field */
	uint16_t knob;		/* the knob of a switch */
	/* the on-screen keyboard */
	uint16_t kb_panel, kb_key, kb_key_sh, kb_spec, kb_spec_sh;
	uint16_t kb_acc_sh;	/* the accent key's lower edge */
	uint16_t kb_sel_sh;	/* a lit Shift key's lower edge */
	/* the in-game menu, over the dimmed game picture */
	uint16_t ovl_text, ovl_hi, ovl_text2, ovl_text3;
	uint16_t ovl_pill;	/* hint buttons and the toast */
	uint16_t ovl_bar;	/* the hint bar */
	uint8_t ovl_tint[3];	/* the panel's colour over the dimmed picture */
};

extern const struct palette pal_light, pal_dark;	/* the bases */
extern const struct palette *pal;	/* the one in use */

/* the accent: its setting (in x7-settings.cfg, an id below; the first
 * preset when unset) and the presets */
#define SC_ACCENT	"accent"
#define THEME_NACCENTS	8
/* "purple", "blue", "teal", "green", "orange", "red", "pink", "graphite"
 * (their names on the page: viewcards.c) */
const char *theme_accent_id(int i);
uint16_t theme_accent_swatch(int i);	/* its primary, for a swatch */
int  theme_accent(void);		/* the one in use */
/* use accent i from now on and redraw everything; the copy on the boot
 * partition (/boot/x7game/accent) follows. The setting is the caller's
 * to save */
void theme_set_accent(int i);
/* the palette of a theme (0 light, 1 dark) with accent i, for a preview:
 * a copy kept until the next call with the same theme */
const struct palette *theme_preview(int dark, int accent);
/* A colour in accent i's hue (the preset's primary) at lightness l, with
 * its saturation times s (at most 1), as the nearest RGB565: what the folder
 * model is drawn in (tools/models/folder.py shade()). */
uint16_t theme_shade(int i, double l, double s);
/* differs for every palette (theme and accent): a key for what caches
 * pictures drawn in the palette's colours */
int  theme_key(void);

/* the colours as the code reads them */
#define C_BG		(pal->bg)
#define C_INK		(pal->ink)
#define C_INK2		(pal->ink2)
#define C_INK3		(pal->ink3)
#define C_SURFACE	(pal->surface)
#define C_ACCENT	(pal->accent)
#define C_FILL		(pal->accent_fill)
#define C_ONACC		(pal->on_accent)
#define C_SEL		(pal->sel)
#define C_PANEL		(pal->panel)
#define C_BORDER	(pal->border)
#define C_KNOB		(pal->knob)
/* the same for the in-game menu */
#define C_OVL_TEXT	(pal->ovl_text)
#define C_OVL_HI	(pal->ovl_hi)
#define C_OVL_TEXT2	(pal->ovl_text2)
#define C_OVL_TEXT3	(pal->ovl_text3)
#define C_OVL_PILL	(pal->ovl_pill)
/* the black the screen goes to before a game starts: not a theme colour */
#define COLOR_BLACK	((uint16_t)0)

/* before anything is drawn: the theme of the copy in /boot/x7game/theme
 * (one line, "light" or "dark"), for the screens up before X7DATA is read */
void theme_boot(void);
/* once X7DATA is read (and after a reset): the theme the system settings
 * (theme=light|dark) name; the copy on the boot partition follows it */
void theme_init(void);
/* use the dark (1) or the light (0) palette from now on and redraw
 * everything, the slide background included. The copy on the boot
 * partition is rewritten when it says otherwise; the setting itself is
 * the caller's to save */
void theme_set(int dark);
int  theme_is_dark(void);
/* the palette alone: no redraw, no copy written (x7ui, which runs for an
 * app and may write nothing of the system's) */
void theme_set_silent(int dark);
/* What has to follow a new palette, called by theme_boot() (boot 1: the
 * slide's background) and theme_set() (boot 0: that, and every page drawn
 * again). The frontend defines it; without it, nothing follows. */
void theme_follow(int boot);

#endif

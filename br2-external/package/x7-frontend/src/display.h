// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * display - the frontend's side of the display contract with x7-hwmon,
 * which owns the backlight and the idle timers.
 *
 * The frontend only asks: it writes /run/x7-display.req (a temporary file
 * and a rename) with lines key=value, any subset of
 *   brightness=<10..255>  dim_after_s=<0 = never, seconds>
 *   off_after_s=<0 = never, seconds>
 * x7-hwmon applies and deletes it. It reports in /run/x7-display.state
 * (brightness, dim_after_s, off_after_s, dimmed): the settings read what
 * is there, also after FN+VOL moved the brightness.
 *
 * One more request line, active=1, counts as a button press to x7-hwmon
 * (the idle timers start again and the screen undims): the in-game menu
 * sends it while it has the raw pad grabbed, when x7-hwmon cannot see the
 * buttons itself.
 */
#ifndef X7_DISPLAY_H
#define X7_DISPLAY_H

#define DISP_BRIGHT_MIN		10
#define DISP_BRIGHT_MAX		255
#define DISP_BRIGHT_DEFAULT	153	/* 60 % of 255 (x7-hwmon's own) */
#define DISP_DIM_DEFAULT	60	/* s */
#define DISP_OFF_DEFAULT	0	/* never */

/* the brightness as a percent (0..100 over 10..255) and back */
int  display_pct_of_level(int level);
int  display_level_of_pct(int pct);

/* read the state file; 1 when it is different from what was last read
 * (cheap: a stat when nothing changed) */
int  display_poll(void);
/* the values to show: a request that x7-hwmon has not taken yet, else the
 * state file, else what was asked for last, else the default */
int  display_brightness(void);		/* 10..255 */
int  display_dim_s(void);
int  display_off_s(void);

/* ask for a value (key as above); 0 ok, -1 the request could not be
 * written. A request that is still waiting is rewritten with the new one,
 * so a quick second ask does not lose the first. */
int  display_ask(const char *key, int value);
/* A button was pressed that x7-hwmon cannot see: ask it to count it. At
 * most once a second; a request that is still waiting keeps its other
 * lines. 0 ok or nothing to do, -1 the request could not be written. */
int  display_active(void);
/* the display settings back to the defaults, in one request */
int  display_reset(void);

#endif

// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * widgetdemo - a page with one of every widget, for the test build only
 * (it is in the System page when X7FE_DEMO is set); the console's build
 * has none of it.
 */
#ifndef X7_WIDGETDEMO_H
#define X7_WIDGETDEMO_H

#ifdef X7_HEADLESS

#include "page.h"

extern const struct page_def pd_widgetdemo;
int widgetdemo_wanted(void);

#endif

#endif

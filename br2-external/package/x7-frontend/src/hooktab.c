// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * hooktab - the table of hooks, see hooktab.h. All NULL until the
 * program's main() sets it.
 */
#ifdef X7_HEADLESS
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#endif

#include "hooktab.h"

struct hooktab x7ui__hooks;

#ifdef X7_HEADLESS
int hooktab_dump(void)
{
	/* in the struct's order */
	static const char *const names[] = {
		"theme_follow", "i18n_follow", "screen_id", "sec_press",
		"devopts_set", "sec_init", "usbx_manual", "thumb_job",
	};
	void (*fn[sizeof(names) / sizeof(names[0])])(void);
	int i, nulls = 0;

	/* a hook added to the struct has to be named here */
	_Static_assert(sizeof(fn) == sizeof(x7ui__hooks), "hooktab_dump()");
	memcpy(fn, &x7ui__hooks, sizeof(fn));
	for (i = 0; i < (int)(sizeof(names) / sizeof(names[0])); i++) {
		/* where it points, from this function: check-weak.sh finds
		 * the name there in the program's symbols */
		if (fn[i])
			fprintf(stderr, "x7fe: hook %s %ld\n", names[i],
				(long)((intptr_t)fn[i] -
				       (intptr_t)hooktab_dump));
		else
			fprintf(stderr, "x7fe: hook %s NULL\n", names[i]);
		nulls += !fn[i];
	}
	return nulls;
}
#endif

/* x7-remoted's "is a game running" answer (its status command), from the
 * daemon itself: run-tests.sh sends its replies here instead of to a client.
 *
 *   rem <info file>...
 */
#include "x7-remoted-test.c"	/* built with -Dmain=remoted_main */
#undef main

#include "session.h"

static char got[1600];

static void x7s_reply(const char *body)
{
	snprintf(got, sizeof(got), "%s", body);
}

int main(int argc, char **argv)
{
	int i;

	for (i = 1; i < argc; i++) {
		const char *r;

		P.emu_info = argv[i];
		cmd_state();
		r = strstr(got, "\"running\":");
		if (!r)
			return 2;
		printf("%s remoted.running %s\n", x7s_name(argv[i]),
		       r[10] == '1' ? "yes" : "no");
	}
	return 0;
}

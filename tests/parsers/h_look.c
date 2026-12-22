/*
 * h_look - the C readers of the settings and of the boot copies, run as the
 * programs run them (x7ui_core.c included for its static load_look(), as
 * tests/frontend/dialogtest.c does).
 *
 *   h_look get <key>   sysconf.c's value: "[value]", or "unread" when the
 *                      file was not read whole
 *   h_look fe          the frontend's start: theme_boot(), i18n_boot()
 *                      (main.c), then sysconf_init() (load_games_in()) and
 *                      theme_init(), i18n_init() (nav_init())
 *   h_look x7ui        x7ui_open()'s load_look()
 * fe and x7ui print "<theme>/<language> <accent>".
 */
#include "x7ui_core.c"

int main(int argc, char **argv)
{
	if (argc == 3 && !strcmp(argv[1], "get")) {
		sysconf_init();
		if (!sysconf_loaded())
			printf("unread\n");
		else
			printf("[%s]\n", sysconf_get(argv[2], ""));
		return 0;
	}
	if (argc != 2)
		return 2;
	if (!strcmp(argv[1], "fe")) {
		theme_boot();
		i18n_boot();
		sysconf_init();
		theme_init();
		i18n_init();
	} else if (!strcmp(argv[1], "x7ui")) {
		load_look();
	} else {
		return 2;
	}
	printf("%s/%s %s\n", theme_is_dark() ? "dark" : "light",
	       i18n_id(i18n_current()), theme_accent_id(theme_accent()));
	return 0;
}

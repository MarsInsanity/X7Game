/*
 * h_apps <apps folder> <id> - apps.c's two readings of app.conf: the Apps
 * tab's read_user_app() (language "en") and ua_conf_get(). apps.c is
 * included whole; --gc-sections drops the rest of it.
 *
 * Prints "list=skip", or list=ok with name=, ver=, author=, root=; then
 * get.Version=, get.Author=, get.Description= (ua_conf_get).
 */
#include "apps.c"

int i18n_current(void)
{
	return 0;
}

const char *i18n_id(int i)
{
	(void)i;
	return "en";
}

void path_of(char *dst, size_t n, const char *path)
{
	const char *root = getenv("X7FE_ROOT");

	snprintf(dst, n, "%s%s", root ? root : "", path);
}

int main(int argc, char **argv)
{
	static const char *const keys[] = { "Version", "Author",
					    "Description" };
	char folder[900], v[1024];
	struct app a;
	int i;

	if (argc != 3)
		return 2;
	snprintf(folder, sizeof(folder), "%s/%s", argv[1], argv[2]);
	if (read_user_app(folder, argv[2], &a))
		printf("list=skip\n");
	else
		printf("list=ok\nname=%s\nver=%s\nauthor=%s\nroot=%d\n", a.name,
		       a.ver, a.author, !!(a.flags & APPF_ROOT_ASK));
	for (i = 0; i < 3; i++) {
		ua_conf_get(argv[2], keys[i], v, sizeof(v));
		printf("get.%s=%s\n", keys[i], v);
	}
	return 0;
}

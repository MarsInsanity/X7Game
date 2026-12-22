/*
 * h_perm - appperm.c's readers, under $X7FE_ROOT. appperm.c is included
 * whole (it builds on the version with and without the unreadable-grant
 * change); --gc-sections drops its pages.
 *
 *   h_perm conf <id>    appperm_conf() and what hangs on it: "conf=none", or
 *                       name, author, ver, entry, args (joined with |),
 *                       root, cut, the app= tag, the Permissions page's
 *                       switches (appperm_load, sorted) and the folder
 *                       fingerprint ("none" when it gives none)
 *   h_perm grants <id>  appperm_read()'s grant, in x7-launch's order
 *   h_perm write <id>   appperm_write() of a grant of everything
 */
#include "appperm.c"

void path_of(char *dst, size_t n, const char *path)
{
	const char *root = getenv("X7FE_ROOT");

	snprintf(dst, n, "%s%s", root ? root : "", path);
}

void apps_vis_changed(void)
{
}

static int by_name(const void *a, const void *b)
{
	return strcmp(*(const char *const *)a, *(const char *const *)b);
}

int main(int argc, char **argv)
{
	static const char *const k[] = {
		"storage.games", "storage.saves", "storage.photos",
		"storage.music", "storage.video", "storage.books",
		"storage.other", "display", "input", "audio", "settings" };
	const char *asked_names[AP_SETTINGS + 1];
	struct appperm g;
	struct ua_perms asked;
	struct ua_conf c;
	char tag[65], fp[65];
	int i, n = 0;

	if (argc != 3)
		return 2;
	if (!strcmp(argv[1], "conf")) {
		if (appperm_conf(argv[2], &c)) {
			printf("conf=none\n");
			return 0;
		}
		printf("conf=ok\nname=%s\nauthor=%s\nver=%s\nentry=%s\nargs=",
		       c.name, c.author, c.ver, c.entry);
		for (i = 0; i < c.nargs; i++)
			printf("%s%s", i ? "|" : "", c.args[i]);
		printf("\nroot=%d\ncut=%d\n", c.root_ask, c.cut);
		if (app_tag(tag, argv[2]))
			return 1;
		printf("tag=%s\n", tag);
		appperm_load(argv[2], &g, &asked);
		for (i = 0; i <= AP_SETTINGS; i++)
			if (asked.asked[i])
				asked_names[n++] = k[i];
		qsort(asked_names, (size_t)n, sizeof(asked_names[0]), by_name);
		printf("perms=");
		for (i = 0; i < n; i++)
			printf("%s%s", i ? " " : "", asked_names[i]);
		printf("\nfp=%s\n", appperm_fingerprint(fp, argv[2], &c) ?
		       "none" : fp);
		return 0;
	}
	if (!strcmp(argv[1], "write")) {
		memset(&g, 0, sizeof(g));
		g.root = 1;
		memset(g.root_author, 'a', 64);
		for (i = 0; i < 7; i++)
			strcpy(g.storage[i], i % 2 ? "rw" : "ro");
		g.display = g.input = g.audio = g.settings = g.asked = 1;
		return appperm_write(argv[2], &g) ? 1 : 0;
	}
	if (strcmp(argv[1], "grants"))
		return 2;
	appperm_read(argv[2], &g);
	printf("root=%s author=%s",
	       g.root == 1 ? "1" : g.root == 2 ? "refused" : "0",
	       g.root_author[0] ? g.root_author : "-");
	for (i = 0; i < 7; i++)
		printf(" %s", g.storage[i][0] ? g.storage[i] : "-");
	printf(" %d %d %d %d\n", g.display, g.input, g.audio, g.settings);
	return 0;
}

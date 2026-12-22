/*
 * h_pid_fe - launch.c's app_running(): the pid file under $X7FE_ROOT, the
 * process looked up under $X7FE_PROC (the test gives the real /proc).
 * launch.c is included whole; --gc-sections drops everything else it has.
 */
#include "launch.c"

/* what app_pid() and cmdline_first() take from games.c */
void path_of(char *dst, size_t n, const char *path)
{
	const char *root = getenv("X7FE_ROOT");

	snprintf(dst, n, "%s%s", root ? root : "", path);
}

int main(void)
{
	printf("%s\n", app_running() ? "running" : "no");
	return 0;
}

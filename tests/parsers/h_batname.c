/*
 * h_batname <app.conf> - batpage.c's manifest_name(), the Battery page's
 * reading of an app's Name ("-" when it finds none). batpage.c is included
 * whole; --gc-sections drops the rest of it.
 */
#include "batpage.c"

void path_of(char *dst, size_t n, const char *path)
{
	snprintf(dst, n, "%s", path);
}

int main(int argc, char **argv)
{
	char name[48];

	if (argc != 2)
		return 2;
	printf("%s\n", manifest_name(argv[1], name, sizeof(name)) ? name : "-");
	return 0;
}

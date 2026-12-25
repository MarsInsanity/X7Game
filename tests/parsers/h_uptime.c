/*
 * h_uptime <file> - x7-remoted's uptime_cs(), the C copy of up_cs(): the
 * hundredths of a second, or "fail". The daemon's source is included whole
 * for its static function.
 */
#define main x7t_remoted_main
#include "x7-remoted.c"
#undef main

int main(int argc, char **argv)
{
	long long v;

	if (argc != 2)
		return 2;
	P.uptime = argv[1];
	if (uptime_cs(&v))
		printf("%lld\n", v);
	else
		printf("fail\n");
	return 0;
}

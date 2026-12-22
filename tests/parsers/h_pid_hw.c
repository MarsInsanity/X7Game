/*
 * h_pid_hw - x7-hwmon's app_pid_live(). hwmon.c is a copy of x7-hwmon.c
 * whose APP_PID is the test's file (run-tests.sh, as tests/hwmon does).
 */
#define main x7t_hwmon_main
#include "hwmon.c"
#undef main

int main(void)
{
	char comm[16];

	printf("%s\n", app_pid_live(comm, sizeof(comm)) > 0 ? "running" : "no");
	return 0;
}

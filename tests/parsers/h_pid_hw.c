/*
 * h_pid_hw - x7-hwmon's app_pid_live() (hwmon-standby.c), built against a
 * copy of hwmon.h whose APP_PID is the test's file (run-tests.sh).
 */
#include "hwmon.h"

int main(void)
{
	char comm[16];

	printf("%s\n", app_pid_live(comm, sizeof(comm)) > 0 ? "running" : "no");
	return 0;
}

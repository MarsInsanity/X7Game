/*
 * pauser - a process to be found in /proc under any argv[0]:
 *   pauser                 pauses
 *   pauser zombie <file>   makes a child that ends at once and is never
 *                          reaped, writes its pid to <file>, pauses
 */
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

int main(int argc, char **argv)
{
	if (argc == 3 && !strcmp(argv[1], "zombie")) {
		siginfo_t si;
		FILE *f;
		pid_t pid = fork();

		if (pid < 0)
			return 1;
		if (!pid)
			_exit(0);
		/* dead, and left to stay so */
		if (waitid(P_PID, pid, &si, WEXITED | WNOWAIT))
			return 1;
		f = fopen(argv[2], "w");
		if (!f)
			return 1;
		fprintf(f, "%d", (int)pid);
		fclose(f);
	}
	for (;;)
		pause();
}

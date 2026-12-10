// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * mkpad - input devices for root-tests.sh: one uinput device per argument
 * "<name>:<key code>,<key code>...", then one line per device on stdout,
 * "<name><TAB><major>:<minor><TAB><eventN>", and a wait until killed (the
 * devices go with the process). The test copies the numbers into its fake
 * /dev/input, so x7-sandbox opens real evdev devices with these names and
 * keys.
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <fcntl.h>
#include <linux/uinput.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

static int make(char *spec)
{
	struct uinput_setup s;
	char *colon = strchr(spec, ':'), *code, sys[64], path[600], dev[32];
	int fd = open("/dev/uinput", O_WRONLY | O_NONBLOCK);
	DIR *d;
	struct dirent *e;
	FILE *f;

	if (fd < 0 || !colon)
		return -1;
	*colon = 0;
	if (ioctl(fd, UI_SET_EVBIT, EV_KEY))
		return -1;
	for (code = strtok(colon + 1, ","); code; code = strtok(NULL, ","))
		if (ioctl(fd, UI_SET_KEYBIT, atoi(code)))
			return -1;
	memset(&s, 0, sizeof(s));
	s.id.bustype = BUS_VIRTUAL;
	snprintf(s.name, sizeof(s.name), "%s", spec);
	if (ioctl(fd, UI_DEV_SETUP, &s) || ioctl(fd, UI_DEV_CREATE) ||
	    ioctl(fd, UI_GET_SYSNAME(sizeof(sys)), sys) < 0)
		return -1;
	snprintf(path, sizeof(path), "/sys/devices/virtual/input/%s", sys);
	d = opendir(path);
	if (!d)
		return -1;
	while ((e = readdir(d)) != NULL) {
		if (strncmp(e->d_name, "event", 5))
			continue;
		snprintf(path, sizeof(path), "/sys/devices/virtual/input/%s/%s/dev",
			 sys, e->d_name);
		f = fopen(path, "r");
		if (!f || !fgets(dev, sizeof(dev), f))
			return -1;
		fclose(f);
		dev[strcspn(dev, "\n")] = 0;
		printf("%s\t%s\t%s\n", spec, dev, e->d_name);
		break;
	}
	closedir(d);
	return 0;
}

int main(int argc, char **argv)
{
	int i;

	for (i = 1; i < argc; i++)
		if (make(argv[i])) {
			perror("mkpad");
			return 1;
		}
	fflush(stdout);
	fclose(stdout);
	pause();
	return 0;
}

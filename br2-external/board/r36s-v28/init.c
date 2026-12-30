// SPDX-License-Identifier: GPL-3.0-or-later
/* PID 1 runs entirely from RAM. Leave the last result on screen for a photo. */
#include <fcntl.h>
#include <linux/fs.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <unistd.h>

static const char card[] = "/dev/mmcblk0";
static const char root[] = "/dev/mmcblk0p4";

static const char *check_card(void)
{
	static const char marker[] = "X7 Game R36S_V28 diagnostic 1\n";
	char buf[sizeof(marker)];
	int fd, ro = 0;
	ssize_t n;

	if (mount("devtmpfs", "/dev", "devtmpfs", 0, NULL))
		return "E0  Cannot open device list";
	for (int i = 0; i < 10 && access(root, F_OK); i++)
		sleep(1);
	if (access(card, F_OK))
		return "E1  SD card not detected";
	if (access(root, F_OK))
		return "E2  No fourth partition";

	fd = open(card, O_RDONLY);
	if (fd < 0)
		return "E1  Cannot open SD card";
	if (ioctl(fd, BLKROGET, &ro))
		ro = 0;
	close(fd);
	if (!ro)
		return "E6  SD read-only check failed";

	printf("\033[8;4H\033[1;36m2   SD partition 4 found\033[0m");
	if (mount(root, "/check", "squashfs", MS_RDONLY | MS_NODEV | MS_NOSUID | MS_NOEXEC, NULL))
		return "E3  Cannot mount SquashFS";
	fd = open("/check/v28.txt", O_RDONLY | O_NOFOLLOW);
	if (fd < 0)
		return "E4  Diagnostic file missing";
	n = read(fd, buf, sizeof(buf));
	close(fd);
	if (n != sizeof(marker) - 1 || memcmp(marker, buf, sizeof(marker) - 1))
		return "E5  Diagnostic file read failed";
	return NULL;
}

int main(void)
{
	const char *error;
	unsigned int tick = 0;

	printf("\033[0m\033[2J\033[?25l\033[3;4H\033[1;37;44m X7 GAME   R36S_V28   TEST 01 \033[0m"
	       "\033[6;4H\033[1;36m1   Linux running from RAM\033[0m");
	sleep(2);
	error = check_card();
	if (error)
		printf("\033[10;4H\033[1;37;41m %s \033[0m", error);
	else
		printf("\033[10;4H\033[1;37;42m 3   PASS: read-only SD check \033[0m");
	for (;;) {
		printf("\033[13;4HLIVE  %c", "|/-\\"[tick++ % 4]);
		sleep(1);
	}
}

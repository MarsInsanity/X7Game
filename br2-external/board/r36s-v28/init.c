// SPDX-License-Identifier: GPL-3.0-or-later
/* PID 1 runs entirely from RAM. Leave the last result on screen for a photo. */
#include <fcntl.h>
#include <linux/fb.h>
#include <linux/fs.h>
#include <linux/kd.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

static const char card[] = "/dev/mmcblk0";
static const char root[] = "/dev/mmcblk0p4";

static const char *check_card(void)
{
	static const char marker[] = "X7 Game R36S_V28 diagnostic 3\n";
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

/* Only the framebuffer, buttons and playback PCM. No mixer, console,
 * block devices, writable procfs, sysfs or privileged helpers. */
static const char *run_menu(void)
{
	static const char pcm[] = "/dev/snd/pcmC0D0p";
	struct fb_var_screeninfo mode;
	char path[40];
	int fb, tty, status;
	pid_t child;

	if (mount("proc", "/proc", "proc", MS_RDONLY | MS_NOSUID | MS_NODEV | MS_NOEXEC, NULL))
		return "E7  Cannot read RAM status";
	/* A missing card must not hide the battery readings. */
	if (!chown(pcm, 0, 1000))
		chmod(pcm, 0620);
	for (int i = 0; i < 16; i++) {
		snprintf(path, sizeof(path), "/dev/input/event%d", i);
		if (access(path, F_OK))
			continue;
		if (chown(path, 0, 1000) || chmod(path, 0640))
			return "E8  Cannot grant button access";
	}
	fb = open("/dev/fb0", O_RDWR | O_CLOEXEC);
	tty = open("/dev/tty0", O_RDWR | O_CLOEXEC);
	if (fb < 0 || tty < 0 || ioctl(fb, FBIOGET_VSCREENINFO, &mode) ||
	    chown("/dev/fb0", 0, 1000) || chmod("/dev/fb0", 0660) ||
	    ioctl(tty, KDSETMODE, KD_GRAPHICS))
		return "E9  Cannot start graphics";

	child = fork();
	if (!child) {
		char *args[] = { "x7-frontend", NULL };
		char *env[] = { NULL };
		int fd = open("/dev/null", O_RDWR);

		if (fd < 0 || dup2(fd, 0) < 0 || dup2(fd, 1) < 0 || dup2(fd, 2) < 0)
			_exit(126);
		close(fd);
		if (syscall(__NR_setgid, 1000) || syscall(__NR_setuid, 1000))
			_exit(126);
		execve("/x7-frontend", args, env);
		_exit(127);
	}
	if (child > 0)
		while (waitpid(child, &status, 0) < 0 && errno == EINTR)
			;
	/* Restore the original 32-bit console even if the 16-bit menu crashed. */
	mode.activate = FB_ACTIVATE_NOW;
	ioctl(fb, FBIOPUT_VSCREENINFO, &mode);
	ioctl(tty, KDSETMODE, KD_TEXT);
	close(tty);
	close(fb);
	printf("\033[0m\033[2J\033[3;4H X7 GAME   R36S_V28   TEST 03");
	return child < 0 ? "E10 Cannot start menu" : "E11 Menu stopped";
}

int main(void)
{
	const char *error;
	unsigned int tick = 0;

	printf("\033[0m\033[2J\033[?25l\033[3;4H\033[1;37;44m X7 GAME   R36S_V28   TEST 03 \033[0m"
	       "\033[6;4H\033[1;36m1   Linux running from RAM\033[0m");
	sleep(2);
	error = check_card();
	if (!error) {
		printf("\033[10;4H\033[1;37;42m 3   PASS: read-only SD check \033[0m");
		sleep(2);
		error = run_menu();
	}
	printf("\033[10;4H\033[1;37;41m %s \033[0m", error);
	for (;;) {
		printf("\033[13;4HLIVE  %c", "|/-\\"[tick++ % 4]);
		sleep(1);
	}
}

// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * x7-keyheld - is this button held down right now?
 *
 *   x7-keyheld NAME
 *
 * NAME is one of A B X Y L1 R1 L2 R2 SELECT START FN UP DOWN LEFT RIGHT
 * (the names x7-hwmon uses; case does not matter).
 *
 *   exit 0   it is held
 *   exit 1   it is not
 *   exit 2   no answer: an unknown name, or no input device with that button
 *            (the devices are waited for a moment, see WAIT_MS)
 *
 * Start scripts use it: at S07x7kexec time x7-hwmon and x7-padd are not
 * running yet, so there is no "X7 Game Gamepad" to ask, and the script must
 * not wait for a daemon. It reads the kernel's own button devices (every
 * /dev/input/eventN that has the button) with EVIOCGKEY, which returns what
 * is held at this moment. A button held on any one device counts.
 *
 * The console's buttons come from the shift-register device (D-pad, A, B,
 * X, Y, L1, R1, SELECT, START) and the gpio keys (L2, R2, FN, volume); the
 * kernel polls the first only while the device is open (the serializer
 * starts on open); opening it resets the remembered states and polls once,
 * synchronously, and gpio_keys_open reports the state of the keys right then.
 * So the state read after the open is the real one, held since power-on or
 * not. The device nodes are made by devtmpfs before any start script runs;
 * the wait is only for a slow driver or a USB pad plugged in at the same
 * moment.
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/ioctl.h>
#include <unistd.h>

#define INPUT_DIR	"/dev/input"
#define WAIT_MS		300	/* how long to wait for a device that has the button */
#define POLL_MS		20

static const struct {
	const char *name;
	unsigned int code;
} buttons[] = {
	{ "A", BTN_EAST }, { "B", BTN_SOUTH }, { "X", BTN_NORTH },
	{ "Y", BTN_WEST }, { "L1", BTN_TL }, { "R1", BTN_TR },
	{ "L2", BTN_TL2 }, { "R2", BTN_TR2 }, { "SELECT", BTN_SELECT },
	{ "START", BTN_START }, { "FN", BTN_MODE },
	{ "UP", BTN_DPAD_UP }, { "DOWN", BTN_DPAD_DOWN },
	{ "LEFT", BTN_DPAD_LEFT }, { "RIGHT", BTN_DPAD_RIGHT },
};

#define LONG_BITS (8 * sizeof(long))
#define KEY_LONGS ((KEY_MAX + LONG_BITS) / LONG_BITS)
#define TEST(bits, n) (((bits)[(n) / LONG_BITS] >> ((n) % LONG_BITS)) & 1)

/* this device: 1 = the button is held, 0 = it has the button and it is up,
 * -1 = it has no such button (or cannot be read) */
static int device_state(const char *path, unsigned int code)
{
	unsigned long caps[KEY_LONGS], now[KEY_LONGS];
	int fd, held;

	fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
	if (fd < 0)
		return -1;
	memset(caps, 0, sizeof(caps));
	memset(now, 0, sizeof(now));
	if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(caps)), caps) < 0 ||
	    !TEST(caps, code) ||
	    ioctl(fd, EVIOCGKEY(sizeof(now)), now) < 0) {
		close(fd);
		return -1;
	}
	held = TEST(now, code);
	close(fd);
	return held;
}

/* every input device once: 1 = held on one of them, 0 = on none of the ones
 * that have the button, -1 = no device has it */
static int scan(unsigned int code)
{
	DIR *d = opendir(INPUT_DIR);
	struct dirent *e;
	int result = -1;

	if (!d)
		return -1;
	while ((e = readdir(d))) {
		char path[sizeof(INPUT_DIR) + sizeof(e->d_name)];
		int s;

		if (strncmp(e->d_name, "event", 5))
			continue;
		snprintf(path, sizeof(path), INPUT_DIR "/%s", e->d_name);
		s = device_state(path, code);
		if (s == 1) {
			result = 1;
			break;
		}
		if (s == 0)
			result = 0;
	}
	closedir(d);
	return result;
}

int main(int argc, char **argv)
{
	unsigned int code = 0;
	size_t i;
	int waited, r;

	if (argc != 2) {
		fprintf(stderr, "usage: x7-keyheld A|B|X|Y|L1|R1|L2|R2|SELECT|START|FN|UP|DOWN|LEFT|RIGHT\n");
		return 2;
	}
	for (i = 0; i < sizeof(buttons) / sizeof(buttons[0]); i++)
		if (!strcasecmp(argv[1], buttons[i].name))
			code = buttons[i].code;
	if (!code) {
		fprintf(stderr, "x7-keyheld: unknown button '%s'\n", argv[1]);
		return 2;
	}
	for (waited = 0;; waited += POLL_MS) {
		r = scan(code);
		if (r >= 0)
			return r ? 0 : 1;
		if (waited >= WAIT_MS)
			break;
		usleep(POLL_MS * 1000);
	}
	fprintf(stderr, "x7-keyheld: no input device with %s\n", argv[1]);
	return 2;
}

/* Host test for x7-keyheld: the real source (run-tests.sh points /dev/input at
 * a scratch folder and the two device ioctls at test_evioc()). Every scratch
 * "event" file is a fake button device: its text says what it has and what
 * it holds, "caps=B,A held=B" (button names as the program's), or "fail" for
 * a device whose ioctls fail. */
#define main keyheld_main
#include "x7-keyheld-test.c"
#undef main

#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>

static int fails;
static const char *dir;

#define CHECK(cond) do { \
	if (!(cond)) { \
		printf("FAIL line %d: %s\n", __LINE__, #cond); \
		fails++; \
	} \
} while (0)

/* the buttons a list names ("B,A") as a bit set over the codes used here */
static int names_have(const char *list, unsigned int code)
{
	const char *p = list;

	while (*p && *p != ' ') {
		const char *e = p;
		unsigned int c = 0;

		while (*e && *e != ',' && *e != ' ')
			e++;
		if (e - p == 1 && *p == 'B')
			c = BTN_SOUTH;
		else if (e - p == 1 && *p == 'A')
			c = BTN_EAST;
		if (c == code)
			return 1;
		p = *e == ',' ? e + 1 : e;
	}
	return 0;
}

int test_evioc(int fd, unsigned long req, void *arg)
{
	char spec[128] = "";
	ssize_t n = pread(fd, spec, sizeof(spec) - 1, 0);
	const char *caps, *held;
	unsigned long *bits = arg;
	unsigned int c;

	if (n < 0 || !strncmp(spec, "fail", 4)) {
		errno = EIO;
		return -1;
	}
	caps = strstr(spec, "caps=");
	held = strstr(spec, "held=");
	caps = caps ? caps + 5 : "";
	held = held ? held + 5 : "";
	memset(arg, 0, _IOC_SIZE(req));
	if (_IOC_NR(req) == _IOC_NR(EVIOCGBIT(EV_KEY, 0))) {
		for (c = BTN_MISC; c < KEY_MAX; c++)
			if (names_have(caps, c))
				bits[c / LONG_BITS] |= 1UL << (c % LONG_BITS);
		return 0;
	}
	if (_IOC_NR(req) == _IOC_NR(EVIOCGKEY(0))) {
		for (c = BTN_MISC; c < KEY_MAX; c++)
			if (names_have(held, c))
				bits[c / LONG_BITS] |= 1UL << (c % LONG_BITS);
		return 0;
	}
	errno = ENOTTY;
	return -1;
}

static void dev(const char *name, const char *spec)
{
	char path[600];
	FILE *f;

	snprintf(path, sizeof(path), "%s/%s", dir, name);
	f = fopen(path, "w");
	if (!f) {
		perror(path);
		exit(1);
	}
	fputs(spec, f);
	fclose(f);
}

static void clear_devs(void)
{
	char cmd[700];

	snprintf(cmd, sizeof(cmd), "rm -f %s/*", dir);
	if (system(cmd))
		exit(1);
}

static int run1(const char *name)
{
	char *argv[] = { "x7-keyheld", (char *)name, NULL };

	return keyheld_main(2, argv);
}

static long ms_since(const struct timespec *t0)
{
	struct timespec t1;

	clock_gettime(CLOCK_MONOTONIC, &t1);
	return (t1.tv_sec - t0->tv_sec) * 1000 + (t1.tv_nsec - t0->tv_nsec) / 1000000;
}

int main(int argc, char **argv)
{
	struct timespec t0;
	pid_t kid;

	if (argc != 2) {
		printf("usage: keyheld_test <scratch /dev/input>\n");
		return 1;
	}
	dir = argv[1];

	/* held, not held */
	clear_devs();
	dev("event0", "caps=B held=B");
	CHECK(run1("B") == 0);
	dev("event0", "caps=B held=");
	CHECK(run1("B") == 1);
	/* the other button of the same device is another question */
	dev("event0", "caps=A,B held=A");
	CHECK(run1("B") == 1);
	CHECK(run1("A") == 0);
	/* the name's case does not matter */
	CHECK(run1("b") == 1);
	dev("event0", "caps=B held=B");
	CHECK(run1("b") == 0);

	/* held on any one of the devices; a device that fails or lacks the
	 * button does not hide it */
	clear_devs();
	dev("event0", "fail");
	dev("event1", "caps=A held=A");
	dev("event2", "caps=B held=");
	dev("event3", "caps=A,B held=B");
	CHECK(run1("B") == 0);
	dev("event3", "caps=A,B held=");
	CHECK(run1("B") == 1);

	/* files that are not event devices are not read */
	clear_devs();
	dev("mouse0", "caps=B held=B");
	clock_gettime(CLOCK_MONOTONIC, &t0);
	CHECK(run1("B") == 2);
	/* ... after waiting for one to appear */
	CHECK(ms_since(&t0) >= WAIT_MS - POLL_MS);
	CHECK(ms_since(&t0) < WAIT_MS + 1000);

	/* no device has the button: no answer (not "not held") */
	clear_devs();
	dev("event0", "caps=A held=A");
	CHECK(run1("B") == 2);

	/* no input folder at all */
	{
		char cmd[700];

		snprintf(cmd, sizeof(cmd), "rm -rf %s", dir);
		if (system(cmd))
			return 1;
	}
	CHECK(run1("B") == 2);
	if (mkdir(dir, 0755))
		return 1;

	/* a device that comes up while it waits */
	clear_devs();
	kid = fork();
	if (kid == 0) {
		usleep(100000);
		dev("event0", "caps=B held=B");
		_exit(0);
	}
	clock_gettime(CLOCK_MONOTONIC, &t0);
	CHECK(run1("B") == 0);
	CHECK(ms_since(&t0) < WAIT_MS);
	waitpid(kid, NULL, 0);

	/* bad use */
	clear_devs();
	dev("event0", "caps=B held=B");
	CHECK(run1("Q") == 2);
	CHECK(run1("") == 2);
	{
		char *none[] = { "x7-keyheld", NULL };
		char *two[] = { "x7-keyheld", "A", "B", NULL };

		CHECK(keyheld_main(1, none) == 2);
		CHECK(keyheld_main(3, two) == 2);
	}

	if (fails) {
		printf("FAILED: %d check(s)\n", fails);
		return 1;
	}
	printf("x7-keyheld: all checks passed\n");
	return 0;
}

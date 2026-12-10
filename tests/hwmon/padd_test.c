/* Host test for x7-padd: the real source (run-tests.sh points /dev/input at a
 * scratch folder and the device ioctls at test_evioc()), the virtual pad a
 * pipe whose events are read back. */
#define main padd_main
#include "x7-padd-test.c"
#undef main

static int fails, rd = -1;

#define CHECK(cond) do { \
	if (!(cond)) { \
		printf("FAIL line %d: %s\n", __LINE__, #cond); \
		fails++; \
	} \
} while (0)

/* every scratch "event" file is a pad with the B button (BTN_SOUTH) */
int test_evioc(int fd, unsigned long req, void *arg)
{
	(void)fd;
	if (_IOC_NR(req) == _IOC_NR(EVIOCGNAME(0))) {
		snprintf(arg, _IOC_SIZE(req), "test pad");
		return 0;
	}
	if (_IOC_NR(req) == _IOC_NR(EVIOCGBIT(EV_KEY, 0))) {
		unsigned long *bits = arg;

		memset(arg, 0, _IOC_SIZE(req));
		bits[BTN_SOUTH / LONG_BITS] |= 1UL << (BTN_SOUTH % LONG_BITS);
		return 0;
	}
	errno = ENOTTY;
	return -1;
}

/* what the virtual pad got since the last call: "K304=1 X=-1 Y=0 S " */
static const char *got(void)
{
	static char out[512];
	struct input_event ev;
	size_t len = 0;

	out[0] = 0;
	while (read(rd, &ev, sizeof(ev)) == (ssize_t)sizeof(ev) && len < sizeof(out) - 32) {
		if (ev.type == EV_KEY)
			len += snprintf(out + len, sizeof(out) - len, "K%u=%d ", ev.code, ev.value);
		else if (ev.type == EV_ABS)
			len += snprintf(out + len, sizeof(out) - len, "%c=%d ",
					ev.code == ABS_HAT0X ? 'X' : 'Y', ev.value);
		else if (ev.type == EV_SYN)
			len += snprintf(out + len, sizeof(out) - len, "S ");
	}
	return out;
}

static void key(int src, unsigned int code, int value)
{
	struct input_event ev;

	memset(&ev, 0, sizeof(ev));
	ev.type = EV_KEY;
	ev.code = code;
	ev.value = value;
	forward(src, &ev);
}

static int null_fd(void)
{
	return open("/dev/null", O_RDONLY | O_CLOEXEC);
}

/* HW-15: one shared state for all sources let one source's release cut
 * another's held button or direction */
static void test_union(void)
{
	nsrc = 2;
	src_fd[0] = null_fd();
	src_fd[1] = null_fd();
	got();

	key(0, BTN_SOUTH, 1);
	CHECK(!strcmp(got(), "K304=1 S "));
	key(1, BTN_SOUTH, 1);
	CHECK(!strcmp(got(), ""));
	key(1, BTN_SOUTH, 0);			/* the other still holds it */
	CHECK(!strcmp(got(), ""));
	key(0, BTN_SOUTH, 0);
	CHECK(!strcmp(got(), "K304=0 S "));

	key(0, BTN_DPAD_LEFT, 1);
	CHECK(!strcmp(got(), "X=-1 Y=0 S "));
	key(1, BTN_DPAD_LEFT, 1);
	CHECK(!strcmp(got(), ""));
	key(1, BTN_DPAD_LEFT, 0);		/* still left */
	CHECK(!strcmp(got(), ""));
	key(1, BTN_DPAD_UP, 1);
	CHECK(!strcmp(got(), "X=-1 Y=-1 S "));
	key(0, BTN_DPAD_LEFT, 0);
	CHECK(!strcmp(got(), "X=0 Y=-1 S "));
	key(1, BTN_DPAD_UP, 0);
	CHECK(!strcmp(got(), "X=0 Y=0 S "));

	/* a device that goes away releases only what nobody else holds */
	key(0, BTN_EAST, 1);
	key(1, BTN_EAST, 1);
	key(1, BTN_DPAD_DOWN, 1);
	got();
	drop_source(1);
	CHECK(nsrc == 1);
	CHECK(!strcmp(got(), "X=0 Y=0 S "));
	drop_source(0);
	CHECK(nsrc == 0);
	CHECK(!strcmp(got(), "K305=0 S "));
}

/* HW-15: a device plugged in later is read too, the ones read already
 * are not opened twice */
static void test_rescan(const char *dir)
{
	char path[600];
	int fd;

	nsrc = 0;
	snprintf(path, sizeof(path), "%s/event0", dir);
	fd = open(path, O_WRONLY | O_CREAT | O_CLOEXEC, 0644);
	close(fd);
	snprintf(path, sizeof(path), "%s/mouse0", dir);
	fd = open(path, O_WRONLY | O_CREAT | O_CLOEXEC, 0644);
	close(fd);
	open_sources();
	CHECK(nsrc == 1);
	snprintf(path, sizeof(path), "%s/event1", dir);
	fd = open(path, O_WRONLY | O_CREAT | O_CLOEXEC, 0644);
	close(fd);
	open_sources();
	CHECK(nsrc == 2);
	open_sources();
	CHECK(nsrc == 2);
	CHECK(fds[0].fd == src_fd[0] && fds[1].fd == src_fd[1]);
	CHECK(fds[1].events == POLLIN);
}

/* one inotify record named name (padded as the kernel does) into buf at
 * off; the new offset */
static size_t ino_rec(char *buf, size_t off, const char *name)
{
	struct inotify_event e;
	size_t len = (strlen(name) + 1 + 15) & ~(size_t)15;

	memset(&e, 0, sizeof(e));
	e.mask = IN_CREATE;
	e.len = (uint32_t)len;
	memcpy(buf + off, &e, sizeof(e));
	memset(buf + off + sizeof(e), 0, len);
	memcpy(buf + off + sizeof(e), name, strlen(name));
	return off + sizeof(e) + len;
}

/* review nit: only an eventN node is worth the settle wait and a rescan */
static void test_event_names(void)
{
	char buf[1024] __attribute__((aligned(__alignof__(struct inotify_event))));
	size_t n;

	n = ino_rec(buf, 0, "js0");
	n = ino_rec(buf, n, "mouse1");
	CHECK(!names_event_node(buf, (ssize_t)n));
	n = ino_rec(buf, n, "event5");
	CHECK(names_event_node(buf, (ssize_t)n));
	n = ino_rec(buf, 0, "event12");
	CHECK(names_event_node(buf, (ssize_t)n));
	CHECK(!names_event_node(buf, 4));	/* a cut record: nothing */
}

int main(int argc, char **argv)
{
	int p[2];

	if (argc != 2 || pipe2(p, O_NONBLOCK | O_CLOEXEC)) {
		printf("usage: padd_test <scratch /dev/input>\n");
		return 1;
	}
	rd = p[0];
	ufd = p[1];
	test_union();
	test_rescan(argv[1]);
	test_event_names();
	if (fails) {
		printf("FAILED: %d check(s)\n", fails);
		return 1;
	}
	printf("x7-padd: all checks passed\n");
	return 0;
}

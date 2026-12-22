// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * hwmon-input - the input devices and their events: which there are, what a
 * button, a stick or a held POWER does.
 */
#include "hwmon.h"

struct input inputs[MAX_INPUTS];
int ninputs;

/* the axes that mean "the user moved something", in abs_*[] order: the
 * sticks and triggers of a pad, then its hat. A pad has six of the former
 * (two sticks and two triggers); a hat's two follow and are not read the
 * same way (its range is -1..1, a stick's is its own). */
#define STICK_AXES	6
static const unsigned int abs_axes[STICK_AXES + 2] = {
	ABS_X, ABS_Y, ABS_RX, ABS_RY, ABS_Z, ABS_RZ, ABS_HAT0X, ABS_HAT0Y
};

/* keep what the device says about one axis. Reading it when the device is
 * opened catches the stick or trigger at rest; the first event may already
 * be a move, and that would make the moved value look like the rest. */
static void abs_set_info(struct input *in, int i, const struct input_absinfo *info)
{
	in->abs_seen[i] = 1;
	in->abs_min[i] = info->minimum;
	in->abs_max[i] = info->maximum;
	in->abs_rest[i] = info->value;
}

/* --------------------------------------------------------------- buttons */

static const char *key_name(unsigned int code)
{
	switch (code) {
	case BTN_EAST:		return "A";
	case BTN_SOUTH:		return "B";
	case BTN_NORTH:		return "X";
	case BTN_WEST:		return "Y";
	case BTN_TL:		return "L1";
	case BTN_TR:		return "R1";
	case BTN_TL2:		return "L2";
	case BTN_TR2:		return "R2";
	case BTN_SELECT:	return "SELECT";
	case BTN_START:		return "START";
	case BTN_MODE:		return "FN";
	case BTN_DPAD_UP:	return "D-PAD UP";
	case BTN_DPAD_DOWN:	return "D-PAD DOWN";
	case BTN_DPAD_LEFT:	return "D-PAD LEFT";
	case BTN_DPAD_RIGHT:	return "D-PAD RIGHT";
	case KEY_VOLUMEUP:	return "VOL+";
	case KEY_VOLUMEDOWN:	return "VOL-";
	case KEY_POWER:		return "POWER";
	}
	return NULL;
}

static void add_input(const char *node)
{
	struct input *in;
	int i, fd;

	for (i = 0; i < ninputs; i++)
		if (!strcmp(inputs[i].node, node))
			return;
	if (ninputs >= MAX_INPUTS)
		return;
	fd = open(node, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
	if (fd < 0)
		return;
	in = &inputs[ninputs];
	memset(in->abs_seen, 0, sizeof(in->abs_seen));
	memset(in->abs_last, 0, sizeof(in->abs_last));
	memset(in->abs_rest, 0, sizeof(in->abs_rest));
	memset(in->abs_min, 0, sizeof(in->abs_min));
	memset(in->abs_max, 0, sizeof(in->abs_max));
	if (ioctl(fd, EVIOCGNAME(sizeof(in->name)), in->name) < 0)
		snprintf(in->name, sizeof(in->name), "?");
	/* x7-padd's virtual pad repeats the real buttons: don't count them twice */
	if (!strcmp(in->name, "X7 Game Gamepad")) {
		close(fd);
		return;
	}
	in->fd = fd;
	snprintf(in->node, sizeof(in->node), "%s", node);
	/* read once, at open: is this the console's own key device (FN is
	 * BTN_MODE there, see console_keys())? */
	{
		unsigned long keys[KEY_LONGS];

		memset(keys, 0, sizeof(keys));
		in->vol_keys = ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keys)), keys) == 0 &&
			       ((keys[KEY_VOLUMEUP / (8 * sizeof(long))] >>
				 (KEY_VOLUMEUP % (8 * sizeof(long)))) & 1);
	}
	/* at rest, before any event can have moved them */
	for (i = 0; i < STICK_AXES; i++) {
		struct input_absinfo info;

		if (ioctl(fd, EVIOCGABS(abs_axes[i]), &info) == 0)
			abs_set_info(in, i, &info);
	}
	ninputs++;
	input_grab_new(in);
}

void scan_inputs(void)
{
	DIR *d = opendir("/dev/input");
	struct dirent *e;
	char node[32];

	if (!d)
		return;
	while ((e = readdir(d)))
		if (!strncmp(e->d_name, "event", 5)) {
			snprintf(node, sizeof(node), "/dev/input/%.20s", e->d_name);	/* eventN */
			add_input(node);
		}
	closedir(d);
}

void drop_input(int i)
{
	close(inputs[i].fd);
	inputs[i] = inputs[--ninputs];
}

static int fn_held;

double power_down_at;	/* uptime POWER went down; 0 = not held */
static int power_woke;		/* that press woke the console: its release is spent */
static int power_let_go;	/* power_tick found it up before its release was read */

/* POWER as the devices have it now: 1 down, 0 up, -1 not every device
 * can say (then the timer alone decides, as before) */
static int power_key_state(void)
{
	int i, r, all = 1;

	for (i = 0; i < ninputs; i++) {
		r = input_key_down(&inputs[i], KEY_POWER);
		if (r == 1)
			return 1;
		if (r < 0)
			all = 0;
	}
	return ninputs && all ? 0 : -1;
}

/* POWER held down long enough: turn off, released or not */
void power_tick(double now)
{
	/* "now >= power_down_at + POWER_HOLD", the very sum the main loop
	 * sleeps until: "now - power_down_at >= POWER_HOLD" can round to just
	 * under POWER_HOLD for some uptimes (about 1 in 30,000) and miss the
	 * deadline it was woken for */
	if (power_down_at > 0 && now >= power_down_at + POWER_HOLD) {
		/* The time may include a stall of ours (the mixer when a
		 * press woke the console) with the release still unread: if
		 * the key is up, it was a press, not a hold. Its release (if
		 * it comes) decides as for a short press. */
		if (power_key_state() == 0) {
			power_down_at = 0;
			power_let_go = 1;
			return;
		}
		power_down_at = 0;
		power_woke = 0;
		say(C_BTN, "POWER held %.1f s", POWER_HOLD);
		power_off("Power button");
	}
}

/* the axes that mean "the user moved something": the sticks and the hat of
 * a USB pad or another raw device */
static int axis_index(unsigned int code)
{
	int i;

	for (i = 0; i < 8; i++)
		if (code == abs_axes[i])
			return i;
	return -1;
}

/* A stick further than about a quarter of its range from where it rests, or
 * any hat change, counts as input. The rest value and range come from
 * add_input(), which reads them when the device is opened, so the value can
 * not have moved yet; the first event reads them only if that failed. A
 * trigger rests at its minimum and a stick in the middle, so measuring from
 * the device's own rest value keeps a noisy trigger from counting. A value
 * that repeats is ignored, so a resting axis cannot keep the screen awake by
 * itself. */
static void abs_activity(struct input *in, unsigned int code, int value)
{
	struct input_absinfo info;
	int i = axis_index(code);
	long long range, dead;

	if (i < 0)
		return;
	if (!in->abs_seen[i]) {
		/* fallback only: add_input() normally read this at rest */
		if (i < STICK_AXES && ioctl(in->fd, EVIOCGABS(code), &info) == 0) {
			abs_set_info(in, i, &info);
		} else {
			struct input_absinfo fallback = {
				.minimum = i < STICK_AXES ? -32768 : -1,
				.maximum = i < STICK_AXES ? 32767 : 1,
				.value = 0,
			};

			abs_set_info(in, i, &fallback);
		}
	}
	if (value == in->abs_last[i])
		return;
	in->abs_last[i] = value;
	/* full 32-bit ranges do not fit in an int */
	range = (long long)in->abs_max[i] - in->abs_min[i];
	dead = range / 4;
	if (llabs((long long)value - in->abs_rest[i]) > dead)
		activity();
}

/* The console's own key devices: the one whose key bitmap has VOL+/- (the
 * DT's r36s-keys, which has FN and POWER too), or the DT's console key
 * devices by name. Only their BTN_MODE is FN: a USB pad's guide button is
 * the same code, and held down it must not turn VOL+/- into the screen
 * brightness. x7-sandbox tells a pad from these devices by the same keys. */
static int console_keys(const struct input *in)
{
	return in->vol_keys || !strcmp(in->name, "r36s-keys") ||
	       !strcmp(in->name, "serializer-keys");
}

void handle_event(struct input *in, const struct input_event *ev)
{
	const char *name;

	if (ev->type == EV_SW && ev->code == SW_HEADPHONE_INSERT) {
		report_headphones(ev->value, 0);
		return;
	}
	if (ev->type == EV_ABS) {
		abs_activity(in, ev->code, ev->value);
		return;
	}
	if (ev->type != EV_KEY)
		return;
	name = key_name(ev->code);
	if (ev->code == BTN_MODE && console_keys(in))
		fn_held = ev->value != 0;
	/* the waking key is let go: the game and the frontend may have the
	 * buttons again (they never saw its press) */
	if (grabbed && !standby && ev->value == 0)
		inputs_grab(0);
	if (standby) {
		/* a key let go is not a wake-up: it was held from before.
		 * A device left free for it is taken once its last key is up */
		if (ev->value == 0) {
			if (in->grab_wait)
				input_grab_one(in, 1);
			return;
		}
		/* The button that asked for standby (or was down when it began)
		 * is still held: its auto-repeat must not wake it, or every
		 * menu-entered standby would come straight back. Below this
		 * point the value is 1. */
		if (ev->value == 2)
			return;
		/* the press only wakes; holding POWER on still switches off */
		if (ev->code == KEY_POWER && ev->value == 1) {
			power_down_at = uptime();
			power_woke = 1;
			power_let_go = 0;
		}
		/* only the keys below the PIN wheel does not use are named */
		say(C_BTN, "%s pressed: waking up",
		    ev->code == KEY_POWER || ev->code == KEY_VOLUMEUP ||
		    ev->code == KEY_VOLUMEDOWN || ev->code == BTN_MODE ?
		    name : "a button");
		standby_wake(uptime(), "button");
		return;
	}
	if (ev->value == 2) {		/* auto-repeat: the button is still held */
		activity();
		return;
	}
	activity();		/* presses and releases both count */
	if (ev->code == KEY_POWER) {
		/* Only a press seen while running counts: if the button is still
		 * held from switching on, the first event is its release. */
		if (ev->value == 1) {
			say(C_BTN, "POWER pressed");
			if (!use_standby) {	/* off on the press, no wait */
				power_off("Power button");
				return;
			}
			power_down_at = uptime();
			power_woke = 0;
			power_let_go = 0;
		} else if (ev->value == 0 && (power_down_at > 0 || power_let_go)) {
			/* found up before this was read: a short press */
			double held = power_let_go ? 0 : uptime() - power_down_at;

			power_down_at = 0;
			power_let_go = 0;
			if (power_woke) {	/* it woke the console: done */
				power_woke = 0;
				return;
			}
			/* decided on the release: until then it may still
			 * become a hold, which switches off */
			if (held < POWER_HOLD) {
				say(C_BTN, "POWER released after %.1f s: standby", held);
				standby_enter(uptime(), "Power button");
			}
		}
		return;
	}
	if (ev->code == KEY_VOLUMEUP || ev->code == KEY_VOLUMEDOWN) {
		if (ev->value == 1 && fn_held) {
			brightness_step(ev->code == KEY_VOLUMEUP);
		} else if (ev->value == 1) {
			volume_step(ev->code == KEY_VOLUMEUP);
			if (volume >= 0)
				say(C_BTN, "%s pressed  (volume %d%%)", name, (volume * 100 + 127) / 255);
			else
				say(C_BTN, "%s pressed", name);
		} else {
			say(C_BTN, "%s released", name);
		}
		return;
	}
	/* FN only: which game or navigation button was pressed is never
	 * logged, nor that one was (the presses between two moves of the PIN
	 * wheel would still count out the digit) */
	if (ev->code == BTN_MODE)
		say(C_BTN, "%s %s", name, ev->value ? "pressed" : "released");
}

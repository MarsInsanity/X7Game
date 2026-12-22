/* x7-hwmon's side of the emulator session: emu_running(), emu_cmd_send()
 * and the two places that make a line, taken out of hwmon-osd.c as they are
 * (run-tests.sh makes hw_*.h).
 *
 *   hw read <info file>...
 *   hw send <work dir>
 */
#define _GNU_SOURCE
#include "session.h"

static char hw_info[600];
#define EMU_INFO	hw_info
#define EMU_CMD		x7s_fifo

#include "hw_send.h"

static void send_volume(void *arg)
{
	overlay_kind = OV_VOLUME;
	overlay_percent = *(int *)arg;
	overlay_pending = 1;
	overlay_flush();
	printf(" %s", overlay_pending ? "kept-for-next-tick" : "done");
}

static void send_brightness(void *arg)
{
	overlay_kind = OV_BRIGHTNESS;
	overlay_percent = *(int *)arg;
	overlay_pending = 1;
	overlay_flush();
	printf(" %s", overlay_pending ? "kept-for-next-tick" : "done");
}

static void send_battery(void *arg)
{
	warn_percent = *(int *)arg;
	warn_pending = 1;
	warn_flush();
	printf(" %s", warn_pending ? "kept-for-next-tick" : "done");
}

int main(int argc, char **argv)
{
	int i, volume = 100, brightness = 0, battery = 15;

	if (argc > 2 && !strcmp(argv[1], "read")) {
		for (i = 2; i < argc; i++) {
			snprintf(hw_info, sizeof(hw_info), "%s", argv[i]);
			printf("%s hwmon.running %s\n", x7s_name(argv[i]),
			       emu_running() ? "yes" : "no");
		}
		return 0;
	}
	if (argc != 3 || strcmp(argv[1], "send"))
		return 2;
	snprintf(x7s_fifo, sizeof(x7s_fifo), "%s/hw.cmd", argv[2]);
	/* any file: the monitor only asks whether it exists */
	snprintf(hw_info, sizeof(hw_info), "%s/hw.info", argv[2]);
	if (!fopen(hw_info, "w"))
		return 2;
	x7s_fifo_cases("x7-hwmon X7_OSD volume", send_volume, &volume);
	x7s_fifo_cases("x7-hwmon X7_OSD brightness", send_brightness,
		       &brightness);
	x7s_fifo_cases("x7-hwmon X7_OSD battery", send_battery, &battery);
	/* and with no game: nothing is written */
	unlink(hw_info);
	x7s_fifo_cases("x7-hwmon X7_OSD volume, no info file", send_volume,
		       &volume);
	return 0;
}

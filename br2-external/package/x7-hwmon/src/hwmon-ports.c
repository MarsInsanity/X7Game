// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * hwmon-ports - the OTG port and the extra cards.
 */
#include "hwmon.h"

/* --------------------------------------------------------------- OTG port */

static int otg_state = -2;	/* -1 no controller, 0 off, 1 setting up, 2 connected, 3 suspended */

static int otg_now(char *raw, size_t len)
{
	char path[256];

	find_path("/sys/class/udc/*/state", path, sizeof(path));
	if (!path[0] || read_file(path, raw, len))
		return -1;
	if (!strcmp(raw, "not attached"))
		return 0;
	if (!strcmp(raw, "configured"))
		return 2;
	if (!strcmp(raw, "suspended"))
		return 3;
	return 1;
}

void otg_tick(int initial)
{
	char raw[128] = "";
	int s = otg_now(raw, sizeof(raw));

	if (s == otg_state && !initial)
		return;
	otg_state = s;
	switch (s) {
	case -1:
		say(C_USB, "OTG port: no USB device controller found");
		break;
	case 0:
		say(C_USB, "OTG port: %s", initial ? "not connected" : "DISCONNECTED from the computer");
		break;
	case 1:
		say(C_USB, "OTG port: cable detected, the computer is setting it up (%s)", raw);
		break;
	case 2:
		say(C_USB, "OTG port: CONNECTED to a computer");
		say(C_USB, "  shell: PuTTY > Session > Connection type Serial, Serial line COMx, Speed 115200 > Open, press Enter");
		if (!read_file("/run/x7-usb-shell.state", raw, sizeof(raw)))
			say(C_USB, "  (USB shell: %s)", raw);
		break;
	case 3:
		say(C_USB, "OTG port: connected, the computer has suspended the port");
		break;
	}
}

/* -------------------------------------- extra cards (USB storage, SD 2) */

#define MAX_CARDS 8
static char cards[MAX_CARDS][32];
static int ncards = -1;

static int is_extra_card(const char *name)
{
	if (!strncmp(name, "mmcblk", 6))
		return strcmp(name, "mmcblk0") && !strstr(name, "boot") && !strstr(name, "rpmb");
	return name[0] == 's' && name[1] == 'd' && isalpha((unsigned char)name[2]) && !name[3];
}

static void card_report(const char *name, int inserted)
{
	char path[128], size[32];
	unsigned long long sectors;
	const char *slot = name[0] == 's' ? "USB storage" : "SD card 2";

	if (!inserted) {
		say(C_CARDS, "%s: card REMOVED (%s)", slot, name);
		return;
	}
	snprintf(path, sizeof(path), "/sys/block/%.31s/size", name);	/* cards[] names */
	sectors = (unsigned long long)read_long(path, 0);
	format_size(sectors * 512ULL, size, sizeof(size));
	say(C_CARDS, "%s: card INSERTED - %s (%llu bytes, /dev/%s)", slot, size, sectors * 512ULL, name);
}

void cards_tick(int initial)
{
	char now[MAX_CARDS][32];
	int n = 0, i, j;
	DIR *d = opendir("/sys/block");
	struct dirent *e;

	(void)initial;
	if (d) {
		while ((e = readdir(d)) && n < MAX_CARDS)
			if (is_extra_card(e->d_name))
				snprintf(now[n++], sizeof(now[0]), "%.31s", e->d_name);
		closedir(d);
	}
	for (i = 0; i < n; i++) {		/* new cards */
		for (j = 0; j < (ncards < 0 ? 0 : ncards); j++)
			if (!strcmp(now[i], cards[j]))
				break;
		if (ncards < 0 || j == ncards)
			card_report(now[i], 1);
	}
	for (j = 0; j < (ncards < 0 ? 0 : ncards); j++) {	/* removed cards */
		for (i = 0; i < n; i++)
			if (!strcmp(now[i], cards[j]))
				break;
		if (i == n)
			card_report(cards[j], 0);
	}
	memcpy(cards, now, sizeof(now));
	ncards = n;
}

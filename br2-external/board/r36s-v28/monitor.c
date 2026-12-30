// SPDX-License-Identifier: GPL-3.0-or-later
/* R36S_V28 diagnostic 3. This is a voltage probe, not a charge gauge. */
#include <stdio.h>
#include <unistd.h>

#include "fb.h"
#include "frameclock.h"
#include "gfx.h"
#include "icons.h"
#include "input.h"

#define BG	RGB(14, 16, 22)
#define PANEL	RGB(32, 38, 52)
#define WHITE	RGB(242, 244, 248)
#define GREY	RGB(187, 196, 216)
#define BLUE	RGB(118, 201, 255)
#define AMBER	RGB(255, 190, 83)

const char *v28_play(void);

/* Factory S30battery: 4010 mV at count 173. VBAT follows the charger
 * when connected and cannot tell us the cell's state of charge. */
static int millivolts(int count)
{
	int mv = count * 2318 / 100;
	return mv >= 2500 && mv <= 4500 ? mv : -1;
}

static void draw(long long elapsed, const char *sound)
{
	FILE *f = fopen("/proc/v28_adc", "r");
	int bat = -1, usb = -1, mv;
	char buf[64];

	if (f) {
		if (fscanf(f, "%d %d", &bat, &usb) != 2)
			bat = usb = -1;
		fclose(f);
	}
	mv = millivolts(bat);
	gfx_fill(0, 0, 640, 480, BG);
	gfx_text(20, 16, 26, WHITE, "Audio & Battery");
	gfx_text(20, 48, 16, GREY, "X7 Game  /  R36S_V28  /  Test 03");
	snprintf(buf, sizeof(buf), "LIVE   %lld s", elapsed / 1000);
	gfx_text_right(620, 20, 20, BLUE, buf);

	gfx_round_rect(20, 86, 290, 132, 15, PANEL);
	gfx_round_rect(330, 86, 290, 132, 15, PANEL);
	gfx_text(40, 102, 17, GREY, "BATTERY  /  VBAT");
	gfx_text(350, 102, 17, GREY, "USB POWER");
	snprintf(buf, sizeof(buf), "~%d mV", mv);
	gfx_text(40, 132, 28, mv < 0 || mv < 3300 ? AMBER : WHITE,
		 mv < 0 ? "No reading" : buf);
	gfx_text(350, 132, 28, usb < 0 ? AMBER : WHITE,
		 usb < 0 ? "No reading" : usb > 30 ? "Connected" : "Unplugged");
	snprintf(buf, sizeof(buf), "ADC 1     %d", bat);
	gfx_text(40, 181, 16, GREY, bat < 0 ? "ADC 1     --" : buf);
	snprintf(buf, sizeof(buf), "ADC 5     %d", usb);
	gfx_text(350, 181, 16, GREY, usb < 0 ? "ADC 5     --" : buf);
	gfx_text(24, 234, 16, GREY, usb > 30 ?
		 "USB raises VBAT. This is not a charge or battery level reading." :
		 "Estimated voltage only. No automatic low-battery shutdown.");

	gfx_round_rect(20, 278, 600, 128, 15, PANEL);
	icon_draw_fit(ICON_VOL2, 42, 295, 24, 24, BLUE);
	gfx_text(78, 298, 17, BLUE, "SPEAKER  /  750 Hz");
	gfx_text(40, 330, 24, WHITE, sound);
	gfx_text(40, 371, 16, GREY, "Leave headphones unplugged. The tone stops by itself.");
	gfx_text(24, 436, 20, BLUE, "X    Play one quiet tone");
	gfx_text_right(616, 436, 20, WHITE, "B    Menu");
	fb_present(gfx_hi[0], 0, 480);
}

void v28_monitor(void)
{
	int x0, y0, x1, y1;
	long long start = now_ms(), ready = start + 500;
	const char *sound = access("/dev/snd/pcmC0D0p", W_OK) ?
		"PCM unavailable" : "Silent";

	gfx_get_clip(&x0, &y0, &x1, &y1);
	gfx_set_clip(0, 0, 640, 480);
	input_open_raw();
	for (;;) {
		int key;
		draw(now_ms() - start, sound);
		key = input_poll(500);
		if (key == K_B || !input_ndev())
			break;
		if (key == K_X && now_ms() >= ready) {
			draw(now_ms() - start, "Testing...");
			sound = v28_play();
			/* Drain presses during the burst, never queue another tone. */
			input_close();
			input_open_raw();
			ready = now_ms() + 500;
		}
	}
	input_close();
	gfx_set_clip(x0, y0, x1, y1);
}

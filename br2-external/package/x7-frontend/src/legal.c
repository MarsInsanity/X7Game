// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * legal - two text pages that scroll. The licenses text follows the
 * README's "Credits and licences"; the attribution lists what is used
 * under a licence that asks for a credit (data, the font, research).
 *
 * The text is wrapped once when a page opens: a line is a stretch of its
 * paragraph's text (no copy), with its height from the top of the text.
 *
 * Right to left (docs/RTL-PLAN.md 1.3): the texts are English in every
 * language and read left to right, so they stay left-aligned (their own
 * paragraph direction); only the scroll track moves, to the left edge as
 * the lists' does.
 */
/* rtl: mirrored */
#include <math.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "app.h"
#include "games.h"
#include "gfx.h"
#include "input.h"
#include "legal.h"
#include "mirror.h"
#include "page.h"
#include "wlist.h"

enum { P_BODY, P_HEAD, P_BULLET };

struct para {
	int style;
	const char *text;
};

static const struct para licenses[] = {
	{ P_BODY, "X7 Game is free software under the GNU General Public "
		  "License v3.0 or later. The kernel patches and the board "
		  "description are under GPL-2.0, like the Linux kernel. X7 "
		  "Game builds directly on:" },
	{ P_BULLET, "NZEUS Deck by NZEUS LAB (Naser Ashknani), "
		    "GPL-3.0-or-later; its Linux kernel code is GPL-2.0. X7 "
		    "Game takes from it the R36S kernel drivers (framebuffer, "
		    "sound, battery, charger and power button, AVP memory "
		    "release, USB, AVP mailbox), the CPU timer and clock "
		    "patches, the kernel configuration, the board "
		    "description, the boot container and entry shim, the AVP "
		    "stand-in, the V2.7 boot-file wrapper, the power-on "
		    "picture format and the USB serial shell, plus the "
		    "hardware findings behind all of them." },
	{ P_BULLET, "linux-hichip by Siarhei Volkau, GPL-2.0: the HiChip "
		    "HC16xx Linux kernel." },
	{ P_BULLET, "Buildroot, GPL-2.0-or-later: the build system. Every "
		    "package keeps its own licence (BusyBox GPL-2.0, glibc "
		    "LGPL-2.1, alsa-lib LGPL-2.1, alsa-utils GPL-2.0, ...)." },
	{ P_HEAD, "Emulation" },
	{ P_BULLET, "RetroArch 1.22.2 by the libretro team, "
		    "GPL-3.0-or-later: the frontend for the libretro cores, "
		    "built with X7 Game's own x7fb video driver." },
	{ P_BULLET, "libudev-zero by illiliti, ISC: libudev without a udev "
		    "daemon, for RetroArch's input drivers." },
	{ P_BODY, "The libretro cores, each under its own licence. Several "
		  "allow only non-commercial use (n-c); X7 Game is free and "
		  "never sold, and anyone selling a product based on it must "
		  "leave those cores out:" },
	{ P_BULLET, "FCEUmm: GPL-2.0-or-later" },
	{ P_BULLET, "QuickNES: GPL-2.0; its nes_emu LGPL-2.1-or-later" },
	{ P_BULLET, "Nestopia: GPL-2.0-or-later; its picture filter "
		    "LGPL-2.1-or-later" },
	{ P_BULLET, "Snes9x 2005 (X7 Game's fork), Snes9x 2002, Snes9x 2010: "
		    "Snes9x licence (n-c)" },
	{ P_BULLET, "Snes9x 2005 Plus: Snes9x licence (n-c); parts MIT and "
		    "GPL-2.0-or-later" },
	{ P_BULLET, "Gambatte: GPL-2.0" },
	{ P_BULLET, "Gearboy: GPL-3.0-or-later; its sound code "
		    "LGPL-2.1-or-later; miniz MIT" },
	{ P_BULLET, "TGB Dual: GPL-2.0-or-later" },
	{ P_BULLET, "gpSP: GPL-2.0-or-later" },
	{ P_BULLET, "VBA-Next: GPL-2.0" },
	{ P_BULLET, "mGBA: MPL-2.0; inih BSD-3-Clause" },
	{ P_BULLET, "PokeMini: GPL-3.0-or-later (its free Pok\xC3\xA9mon mini "
		    "BIOS included)" },
	{ P_BULLET, "Beetle VB, Beetle PCE Fast, Beetle SuperGrafx, Beetle "
		    "WonderSwan, Beetle Lynx (Mednafen): GPL-2.0-or-later; "
		    "Beetle Lynx's Handy code zlib licence" },
	{ P_BULLET, "GW (Game & Watch, by Andre Leiradella): Zlib; Lua MIT; "
		    "bzip2 bzip2 licence; stb_image public domain" },
	{ P_BULLET, "PicoDrive: PicoDrive licence (n-c); its SH2 code MAME "
		    "licence (n-c); libchdr BSD-3-Clause; emu2413 MIT; zlib "
		    "Zlib; Tremor BSD-3-Clause; dr_libs Unlicense or MIT-0; "
		    "LZMA SDK public domain; zstd BSD-3-Clause or GPL-2.0" },
	{ P_BULLET, "Genesis Plus GX: Genesis Plus GX licence (n-c), parts "
		    "MAME licence (n-c); sound chips and picture filter "
		    "LGPL-2.1-or-later; libchdr, Tremor and libFLAC "
		    "BSD-3-Clause; minimp3 CC0-1.0; zlib Zlib; LZMA SDK "
		    "public domain" },
	{ P_BULLET, "Gearsystem: GPL-3.0-or-later; its YM2413 code Genesis "
		    "Plus GX licence (n-c); other sound code "
		    "LGPL-2.1-or-later; miniz MIT" },
	{ P_BULLET, "RACE: GPL-2.0-or-later" },
	{ P_BULLET, "Potator: Unlicense; its M65C02 code non-commercial "
		    "(n-c)" },
	{ P_BULLET, "Stella 2014: GPL-2.0" },
	{ P_BULLET, "a5200: GPL-2.0" },
	{ P_BULLET, "ProSystem: GPL-2.0-or-later; bupboop Zlib" },
	{ P_BULLET, "Handy: zlib licence (Blip_Buffer LGPL-2.1-or-later)" },
	{ P_BULLET, "Gearcoleco: GPL-3.0" },
	{ P_BULLET, "FreeIntv: GPL-2.0-or-later" },
	{ P_BULLET, "vecx: GPL-3.0" },
	{ P_BULLET, "O2EM: Artistic-2.0" },
	{ P_BULLET, "FreeChaF: GPL-3.0-or-later" },
	{ P_BULLET, "blueMSX: blueMSX licence (zlib-style); its openMSX-derived "
		    "parts GPL-2.0-or-later; the C-BIOS MSX, MSX2 and MSX2+ "
		    "BIOS ROMs installed with it BSD-2-Clause (only these; "
		    "none of the repository's other machine ROMs)" },
	{ P_BULLET, "Fuse: GPL-3.0-or-later (the libretro port), Fuse and "
		    "libspectrum GPL-2.0-or-later, zlib Zlib, bzip2 bzip2 "
		    "licence; the ZX Spectrum ROMs it builds in are (C) "
		    "Amstrad, which allows their distribution with emulators" },
	{ P_BULLET, "EightyOne: GPL-3.0; the ZX81 ROM it builds in is (C) Nine "
		    "Tiles Networks, which allows its distribution under "
		    "GPL-2.0-or-later" },
	{ P_BULLET, "Caprice32: GPL-2.0-or-later; CrocoDS: MIT; the Amstrad "
		    "CPC ROMs they build in are (C) Amstrad, which allows "
		    "their distribution with emulators" },
	{ P_BULLET, "VICE (Commodore 64 and VIC-20) and Frodo: "
		    "GPL-2.0-or-later; X7 Game takes the Commodore ROMs out" },
	{ P_BULLET, "UAE (UAE4ALL): GPL-2.0; CaSTaway: GPL-2.0-or-later; both "
		    "with the FAME 68000 core by Oscar Orallo Pel\xC3\xA1""ez; "
		    "EmuTOS, the Atari ST system that comes with X7 Game: "
		    "GPL-2.0-or-later" },
	{ P_BULLET, "Atari800: GPL-2.0-or-later; the AltirraOS and Altirra "
		    "BASIC ROMs it builds in are (C) Avery Lee, who allows "
		    "their distribution" },
	{ P_BULLET, "QUASI88: BSD-3-Clause; its sound code from MAME, MAME "
		    "licence (n-c), and fmgen by cisc (n-c)" },
	{ P_BULLET, "X Millennium: BSD-3-Clause" },
	{ P_BULLET, "DOSBox Pure: GPL-2.0-or-later" },
	{ P_BULLET, "ScummVM: GPL-3.0-or-later; parts BSD-3-Clause, "
		    "LGPL-2.1-or-later and MIT" },
	{ P_BULLET, "Picante8 (a fork of Retro8 by Jack): GPL-3.0; Lua MIT; "
		    "Eris MIT" },
	{ P_BULLET, "FAKE-08: MIT; z8lua WTFPL-2; PicoLove code Zlib; LodePNG "
		    "Zlib" },
	{ P_BULLET, "TIC-80: MIT; Lua, MoonScript, Fennel, QuickJS, Wren, "
		    "Squirrel and GIFLIB MIT; blip_buf LGPL-2.1-or-later; "
		    "libpng libpng licence; zlib Zlib" },
	{ P_BULLET, "LowRes NX: Zlib" },
	{ P_BULLET, "Ardens: MIT; bitsery, miniz and yyjson MIT" },
	{ P_BULLET, "JAXE: MIT; its letters Bitstream Vera licence" },
	{ P_BULLET, "VaporSpec: MIT" },
	{ P_BULLET, "FB Alpha 2012 CPS-1, FB Alpha 2012 CPS-2, FB Alpha 2012 "
		    "Neo Geo (X7 Game's fork): FB Alpha licence (n-c), MAME "
		    "licence (n-c); zlib and minizip Zlib; Neo Geo also LZMA "
		    "SDK public domain, un7z BSD-3-Clause" },
	{ P_BULLET, "Geolith: BSD-3-Clause; Musashi, miniz and the Z80 code "
		    "MIT; LZMA SDK public domain; zstd BSD-3-Clause or "
		    "GPL-2.0" },
	{ P_BULLET, "MAME 2000 (MAME 0.37b5): MAME licence (n-c); zlib Zlib" },
	{ P_BULLET, "PCSX4All, gameblabla's RG350 fork (from PCSX / "
		    "PCSX-df / PCSX-R, with work by Franxis & Chui, Unai, "
		    "Ulrich Hecht, notaz (PCSX ReARMed), Dmitry Smagin, "
		    "senquack and gameblabla), GPL-2.0-or-later, its MIPS "
		    "dynarec MIT, minizip Zlib: the PlayStation emulator." },
	{ P_BULLET, "libchdr by Romain Tisserand, BSD-3-Clause: CHD disc "
		    "images for PCSX4All." },
	{ P_BULLET, "PCSX-ReMIPSed, X7 Game's fork of PCSX ReARMed (notaz "
		    "and the libretro team, from PCSX / PCSX-df / PCSX-R) with "
		    "PCSX4All's MIPS recompiler: GPL-2.0; the recompiler MIT and "
		    "GPL-2.0-or-later; libchdr BSD-3-Clause; LZMA SDK public "
		    "domain; zstd BSD-3-Clause or GPL-2.0; miniz MIT; "
		    "libretro-common MIT: the PlayStation core for RetroArch." },
	{ P_BULLET, "PCSX ReARMed by notaz and the libretro team: "
		    "GPL-2.0-or-later; lightrec LGPL-2.1; GNU lightning "
		    "LGPL-3.0-or-later; libchdr BSD-3-Clause; miniz MIT; LZMA "
		    "SDK public domain; zstd BSD-3-Clause or GPL-2.0: the "
		    "other PlayStation core for RetroArch." },
	{ P_BULLET, "Pokket, the PocketStation emulator: MIT, its libretro "
		    "part GPL-3.0" },
	{ P_BULLET, "SDL 1.2, LGPL-2.1-or-later; SDL 2, SDL_image, "
		    "SDL2_image and SDL_ttf, Zlib: for the ports." },
	{ P_BULLET, "FreeType, FTL or GPL-2.0-or-later: portions of this "
		    "software are copyright (C) 2026 The FreeType Project "
		    "(www.freetype.org). All rights reserved." },
	{ P_BULLET, "libpng, libpng License 2.0." },
	{ P_BULLET, "zlib by Jean-loup Gailly and Mark Adler, Zlib." },
	{ P_BULLET, "x7-tfdriver, X7 Game's own, Zlib: the ports' screen, "
		    "sound and buttons." },
	{ P_HEAD, "Frontend" },
	{ P_BULLET, "Roboto, Copyright 2011 The Roboto Project Authors, SIL "
		    "Open Font License 1.1: the frontend's font." },
	{ P_BULLET, "Noto Sans SC and Noto Sans JP, Copyright 2014-2021 "
		    "Adobe (http://www.adobe.com/), with Reserved Font Name "
		    "'Source', SIL Open Font License 1.1: the Chinese and "
		    "Japanese characters." },
	{ P_BULLET, "Noto Sans Arabic, Copyright 2022 The Noto Project "
		    "Authors (https://github.com/notofonts/arabic), SIL Open "
		    "Font License 1.1: the Arabic characters." },
	{ P_BULLET, "Noto Sans Thai, Copyright 2022 The Noto Project "
		    "Authors (https://github.com/notofonts/thai), SIL Open "
		    "Font License 1.1: the Thai characters." },
	{ P_BULLET, "stb_image 2.34 by Sean Barrett and contributors "
		    "(github.com/nothings/stb, commit 6b5799b), MIT or public "
		    "domain (Unlicense): reads the pictures of the Storage "
		    "page's photo previews, PNG and JPEG only, in a separate "
		    "locked-down process." },
};

static const struct para attribution[] = {
	{ P_HEAD, "Game information" },
	{ P_BODY, "Names, descriptions and pictures that a scraper "
		  "downloads come from ScreenScraper (screenscraper.fr) and "
		  "are used under the Creative Commons BY-NC-SA 4.0 licence: "
		  "credit to ScreenScraper, non-commercial use, share "
		  "alike." },
	{ P_HEAD, "Font" },
	{ P_BODY, "Roboto, Copyright 2011 The Roboto Project Authors, SIL "
		  "Open Font License 1.1. The frontend has it built in as "
		  "pre-rendered glyphs." },
	{ P_BODY, "Noto Sans SC and Noto Sans JP, Copyright 2014-2021 Adobe "
		  "(http://www.adobe.com/), with Reserved Font Name 'Source', "
		  "SIL Open Font License 1.1. The frontend carries a part of "
		  "each as pre-rendered glyphs: the characters of its Chinese "
		  "and Japanese text and the common characters of game "
		  "names." },
	{ P_BODY, "Noto Sans Arabic, Copyright 2022 The Noto Project "
		  "Authors (https://github.com/notofonts/arabic), SIL Open "
		  "Font License 1.1. The frontend carries a part of it as "
		  "pre-rendered glyphs: the letters of Arabic in their "
		  "joined forms and Arabic punctuation." },
	{ P_BODY, "Noto Sans Thai, Copyright 2022 The Noto Project Authors "
		  "(https://github.com/notofonts/thai), SIL Open Font License "
		  "1.1. The frontend carries a part of it as pre-rendered "
		  "glyphs: the Thai letters, vowels, tone marks and "
		  "punctuation." },
	{ P_HEAD, "Hardware research (no code copied)" },
	{ P_BULLET, "TreeFrogUI (frontend CC BY-NC-SA 4.0, other parts "
		    "under their own licences): the R36SX card format, the "
		    "second-SD-slot investigation, battery and charger ADC "
		    "values, the OTG controller, and which libretro cores "
		    "and build switches suit this CPU." },
	{ P_BULLET, "LilSmokeOS (MPL-2.0): stock board-file analysis and "
		    "evidence that stock cards may carry a second "
		    "partition." },
	{ P_BULLET, "ShallotsOS (CC BY-NC-SA 4.0): the idea and PC-side "
		    "workflow of the USB serial shell." },
	{ P_HEAD, "Stock board files" },
	{ P_BODY, "Bubbles.scr and dtb.bin are the console manufacturer's "
		  "own board description files from the stock V2.6 and V2.7 "
		  "firmware, unmodified. The factory bootloader reads them "
		  "at power-on. They remain the manufacturer's." },
	{ P_HEAD, "Software" },
	{ P_BODY, "The licences of the software X7 Game is built from are "
		  "under Third party licenses." },
};

/* ------------------------------------------------- the fonts' licences */

/* The SIL Open Font License wants its text to travel with the font: the
 * image carries the files, and the Third party licenses page shows them
 * after the summary above. Each is read when the page opens, at most
 * OFL_MAX bytes. */
#define OFL_DIR		"/usr/share/x7game/licenses"
#define OFL_MAX		16384
#define OFL_PARAS	96

static const struct {
	const char *file, *head;
} ofl[] = {
	{ "OFL-Roboto.txt", "Roboto: the SIL Open Font License 1.1" },
	{ "OFL-NotoSansSC.txt", "Noto Sans SC: the SIL Open Font License 1.1" },
	{ "OFL-NotoSansJP.txt", "Noto Sans JP: the SIL Open Font License 1.1" },
	{ "OFL-NotoSansArabic.txt",
	  "Noto Sans Arabic: the SIL Open Font License 1.1" },
	{ "OFL-NotoSansThai.txt",
	  "Noto Sans Thai: the SIL Open Font License 1.1" },
};
#define NOFL	((int)(sizeof(ofl) / sizeof(ofl[0])))

static char ofl_text[NOFL][OFL_MAX + 1];
static char ofl_missing[NOFL][160];
static struct para lic_paras[sizeof(licenses) / sizeof(licenses[0]) +
			     NOFL * (OFL_PARAS + 2)];

/* licence file k as paragraphs: a blank line ends one, the line breaks
 * inside it are blanks (the wrapping is the page's own). Returns how many
 * were added after n. A missing file is said, not hidden. */
static int add_ofl(struct para *ps, int n, int k)
{
	char path[600], rel[120];
	struct stat st;
	ssize_t got = -1;
	char *r, *w, *par;
	int fd, start = n;

	ps[n].style = P_HEAD;
	ps[n++].text = ofl[k].head;
	snprintf(rel, sizeof(rel), "%s/%s", OFL_DIR, ofl[k].file);
	path_of(path, sizeof(path), rel);
	fd = open(path, O_RDONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC);
	if (fd >= 0) {
		if (!fstat(fd, &st) && S_ISREG(st.st_mode))
			got = read(fd, ofl_text[k], OFL_MAX);
		close(fd);
	}
	if (got <= 0) {
		snprintf(ofl_missing[k], sizeof(ofl_missing[k]),
			 "The licence text file (" OFL_DIR "/%s) is missing "
			 "from this system.", ofl[k].file);
		ps[n].style = P_BODY;
		ps[n++].text = ofl_missing[k];
#ifdef X7_HEADLESS
		fprintf(stderr, "x7fe: licenses ofl %s missing\n", ofl[k].file);
#endif
		return n - start;
	}
	ofl_text[k][got] = 0;
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: licenses ofl %s %zd bytes\n", ofl[k].file, got);
#endif
	/* in place: paragraphs split at blank lines, runs of white space
	 * made one blank */
	r = w = par = ofl_text[k];
	for (;;) {
		int blank_line = 0;
		char *e = strchr(r, '\n');

		if (!e)
			e = r + strlen(r);
		{
			char *q;
			int only_ws = 1;

			for (q = r; q < e; q++)
				if (*q != ' ' && *q != '\t' && *q != '\r')
					only_ws = 0;
			blank_line = only_ws;
		}
		if (blank_line) {
			if (w > par && n < OFL_PARAS + start) {
				while (w > par && w[-1] == ' ')
					w--;
				*w++ = 0;
				ps[n].style = P_BODY;
				ps[n++].text = par;
				par = w;
			}
		} else {
			char *q;

			if (w > par)
				*w++ = ' ';
			for (q = r; q < e; q++) {
				char c = *q == '\t' || *q == '\r' ? ' ' : *q;

				if (c == ' ' && (w == par || w[-1] == ' '))
					continue;
				*w++ = c;
			}
		}
		if (!*e)
			break;
		r = e + 1;
	}
	if (w > par && n < OFL_PARAS + start) {
		while (w > par && w[-1] == ' ')
			w--;
		*w = 0;
		ps[n].style = P_BODY;
		ps[n++].text = par;
	}
	return n - start;
}

/* ------------------------------------------------------- the wrapping */

#define LINES_MAX	900	/* the summary and the five licence texts */
#define TEXT_X		20
#define BULLET_X	34	/* the text of a bullet */
#define TEXT_W		590	/* the room for a line of body text */
#define TOP_PAD		8
#define STEP		40	/* px per Up/Down */
#define PAGE		320	/* px per L2/R2 */

struct tline {
	const char *s;
	short len;
	unsigned char style;
	unsigned char first;	/* the first line of its paragraph */
	int y;			/* from the top of the text */
};

static struct tline lines[LINES_MAX];
static int nlines;
static int total_h;		/* the text's height */
static float scr, target;	/* the scroll, and where it heads */

static int size_of(int style)
{
	return style == P_HEAD ? 16 : 15;
}

static int line_h(int style)
{
	return style == P_HEAD ? 24 : 20;
}

static void add_line(const char *s, int len, int style, int first, int *y)
{
	if (nlines >= LINES_MAX)
		return;
	lines[nlines].s = s;
	lines[nlines].len = (short)len;
	lines[nlines].style = (unsigned char)style;
	lines[nlines].first = (unsigned char)first;
	lines[nlines].y = *y;
	nlines++;
	*y += line_h(style);
}

static void wrap(const struct para *ps, int np)
{
	int i, y = 0;

	nlines = 0;
	for (i = 0; i < np; i++) {
		const char *t = ps[i].text, *ls = t, *p, *we;
		int style = ps[i].style, first = 1;
		int maxw = TEXT_W - (style == P_BULLET ? BULLET_X - TEXT_X : 0);

		if (i)
			y += style == P_HEAD ? 12 : 4;	/* a gap above */
		for (p = t;; p = we + 1) {
			char tmp[256];
			size_t cl;

			for (we = p; *we && *we != ' '; we++)
				;
			cl = (size_t)(we - ls);
			if (cl >= sizeof(tmp))
				cl = sizeof(tmp) - 1;
			memcpy(tmp, ls, cl);
			tmp[cl] = 0;
			if (p > ls && gfx_text_width(size_of(style), tmp) >
				      maxw) {
				add_line(ls, (int)(p - 1 - ls), style, first,
					 &y);
				first = 0;
				ls = p;
			}
			if (!*we)
				break;
		}
		add_line(ls, (int)(we - ls), style, first, &y);
	}
	total_h = y + 2 * TOP_PAD;
}

/* ------------------------------------------------------------ the page */

static int view_h(const struct page *p)
{
	return WL_BOTTOM - p->wl.view_top;
}

static float max_scroll(const struct page *p)
{
	return total_h > view_h(p) ? (float)(total_h - view_h(p)) : 0.0f;
}

/* The page opening: the text is wrapped and the scroll starts at the top.
 * A rebuild of the page that is up (build() runs again) keeps the scroll. */
static void open_text(struct page *p)
{
	if (p->def == &pd_licenses) {
		int n = (int)(sizeof(licenses) / sizeof(licenses[0]));

		int k;

		memcpy(lic_paras, licenses, sizeof(licenses));
		for (k = 0; k < NOFL; k++)
			n += add_ofl(lic_paras, n, k);
		wrap(lic_paras, n);
	} else {
		wrap(attribution,
		     (int)(sizeof(attribution) / sizeof(attribution[0])));
	}
	if (!p->built)
		scr = target = 0;
	else if (target > max_scroll(p))
		target = max_scroll(p);
}

static void draw_text(struct page *p)
{
	int top = p->wl.view_top, i, y0 = top + TOP_PAD - (int)(scr + 0.5f);

	gfx_set_clip(0, top, 640, WL_BOTTOM);
	for (i = 0; i < nlines; i++) {
		const struct tline *ln = &lines[i];
		int y = y0 + ln->y, h = line_h(ln->style);
		char buf[256];
		int len = ln->len < (int)sizeof(buf) ? ln->len :
			  (int)sizeof(buf) - 1;

		if (y + h <= top || y >= WL_BOTTOM)
			continue;
		memcpy(buf, ln->s, (size_t)len);
		buf[len] = 0;
		if (ln->style == P_HEAD) {
			/* rtl: same - English text, left to right */
			gfx_text(TEXT_X, y, 16, C_ACCENT, buf);
		} else if (ln->style == P_BULLET) {
			if (ln->first)
				/* rtl: same - English text, left to right */
				gfx_text(TEXT_X, y, 15, C_INK, "-");
			/* rtl: same - English text, left to right */
			gfx_text(BULLET_X, y, 15, C_INK, buf);
		} else {
			/* rtl: same - English text, left to right */
			gfx_text(TEXT_X, y, 15, C_INK, buf);
		}
	}
	/* the bar of a page taller than the screen, as in the lists */
	if (total_h > view_h(p)) {
		int vh = view_h(p), th = vh * vh / total_h, ty;

		if (th < 24)
			th = 24;
		ty = top + (int)((float)(vh - th) * scr / max_scroll(p) +
				 0.5f);
		gfx_round_rect(rtl_x(635, 3), ty, 3, th, 1, C_INK3);
	}
	gfx_set_clip(0, 0, 640, 480);
}

static int text_key(struct page *p, int k)
{
	float t = target;

	if (k == K_UP)
		t -= STEP;
	else if (k == K_DOWN)
		t += STEP;
	else if (k == K_L2)
		t -= PAGE;
	else if (k == K_R2)
		t += PAGE;
	else
		return 0;
	if (t < 0)
		t = 0;
	if (t > max_scroll(p))
		t = max_scroll(p);
	target = t;
	return 1;
}

static int text_anim(struct page *p, double dt)
{
	static struct glide g;

	(void)p;
	return glide_step(&g, &scr, target, dt, EASE_SCROLL);
}

static int text_hints(struct page *p, const char *const **letters,
		      const char *const **labels)
{
	static const char *const l[] = { "B" }, *const n[] = { "BACK" };

	*letters = l;
	*labels = n;
	return 1;
}

const struct page_def pd_licenses = {
	.name = "Third party licenses",
	.build = open_text,
	.key = text_key,
	.draw = draw_text,
	.hints = text_hints,
	.anim = text_anim,
};

const struct page_def pd_attribution = {
	.name = "Attribution",
	.build = open_text,
	.key = text_key,
	.draw = draw_text,
	.hints = text_hints,
	.anim = text_anim,
};

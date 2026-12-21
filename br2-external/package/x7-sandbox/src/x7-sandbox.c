// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * x7-sandbox - start a user app from the SD card in a box of its own.
 *
 * x7-launch --userapp <id> reads the app's manifest and the user's grants
 * and then execs this, as root, with one argument line:
 *
 *   x7-sandbox [--area NAME:ro|rw]... [--display] [--input] [--audio]
 *              [--settings] [--saves-profile WORD] [--root]
 *              -- ID ENTRY [ARG]...
 *
 *   NAME     games saves photos music video books other (the storage
 *            areas the user granted; the folders are this file's table,
 *            never a path from the command line)
 *   ID       the app's folder name in /share/apps
 *   ENTRY    the manifest's Entry, relative to that folder
 *   ARG      the manifest's Args (at most four)
 *
 * Without --root the app runs as uid/gid 1000 ("apps") in a mount, PID and
 * network namespace where it sees the read-only system, its own folder
 * (read-only), its data folder /share/appdata/ID (read-write), the granted
 * areas, an empty /boot and /run (but for a copy of the console's ALSA
 * mono/stereo override, so its sound matches the rest of the system), a
 * small /tmp, and a /dev with only the device nodes its permissions allow.
 * Every step that fails stops the
 * start with exit status 125 and one line naming the step: an app is never
 * started with less protection than asked for. 126 means the box was
 * built but the entry could not be executed.
 *
 * With --root (x7-launch passes it only for a valid root grant outside
 * child mode) the app runs as root with no box at all: half a box would
 * only pretend. The checks on ID and ENTRY and the clean environment still
 * apply, and x7-sandbox still stays as the parent the frontend waits on.
 *
 * Processes: x7-sandbox stays the parent the frontend waits on. Its child
 * is process 1 of the new PID namespace, a small init that passes on
 * SIGTERM and friends, reaps orphans and relays the app's requests for
 * x7-hwmon (brightness, "still active"); the app is its child. The kernel ignores signals to a namespace's process 1
 * that it has no handler for, so an app that was process 1 itself would
 * not even get "Exit App"'s SIGTERM. When the app's main process ends,
 * that init ends, and the kernel kills whatever the app left behind.
 *
 * The app's stdout and stderr are a file of its own in the box's /tmp
 * (/tmp/x7-app.log), not the log x7-launch redirected into (the card's
 * last-game.log): they are code from the card, so they could otherwise fill
 * that log, and empty it through /proc/self/fd/1, with no storage grant.
 * Process 1 copies the last 256 KiB of the box's log out when the app
 * ends (the crash trace is at its end), so the app's output still reaches
 * the user's log (relay_app_log()).
 * A --root app is outside the box and writes to the log as it did.
 *
 * The frontend talks to this process: SIGTERM is passed to every process
 * of the app; x7-sandbox starts its own session, so kill(-pid, SIGSTOP)
 * and kill(-pid, SIGCONT) stop and continue the whole app, and
 * kill(-pid, SIGKILL) ends it all at once. (Started as a process group
 * leader, from the USB shell, it forks once for the session and the first
 * process only waits and passes signals on.)
 *
 * A port (docs/PORTS-PLAN.md, x7-launch --port <id> after x7-portcfg
 * found it valid) runs in the same box, as the same user:
 *
 *   x7-sandbox --port native [--saves-profile WORD] [--cwd DIR]
 *              [--home DIR] [--mkdir DIR]... [--env NAME=VALUE]...
 *              [--private DIR]... -- ID BINARY [ARG]...
 *   x7-sandbox --port libretro --ra-config user|default
 *              [--saves-profile WORD] [--private DIR]... -- ID CORE [CONTENT]
 *   x7-sandbox --port script [--saves-profile WORD] -- ID FILE
 *
 *   ID       the port's folder name in /share/roms/ports
 *   BINARY   its program, CORE its libretro core, CONTENT what the core
 *            loads: paths inside that folder
 *   DIR      a folder inside it (--home .: the folder itself)
 *   NAME=VALUE  a setting from X7 Game's table of what each port's run.sh
 *            sets (x7-launch reads /usr/share/x7game/ports.txt)
 *
 * It sees its own folder and its save folder /share/saves/ports/ID
 * (saves-WORD/ports/ID with a profile), both writable and at their real
 * paths, the framebuffer, the sound card and the virtual pad, and nothing
 * else of the card; its folder is also at /mnt/sdcard/roms/ports/ID, where
 * TreeFrogUI's cores look for it (bind_mnt()). With a save profile each
 * --private DIR (a folder of the port's, where it writes: Minecraft PE's
 * worlds) is the child's own, from its save folder. A native port draws, plays and reads the buttons
 * through TreeFrogUI's driver interface, X7 Game's x7-tfdriver.so
 * (TF_DRIVER, preloaded, and bound read-only at
 * /mnt/sdcard/cubegm/driver_sf3500.so), with SDL on its dummy drivers and
 * no library path into its folder; it works in its folder (or --cwd), HOME
 * there (or --home; a child's in its save folder). A libretro port runs in
 * RetroArch, also as "apps" (the core is code from the card): the box
 * holds a copy of the RetroArch config (the user's, or the image's
 * defaults) and of x7-launch's /run/x7-port.cfg, and process 1 passes the
 * two files RetroArch writes for the in-game menu (x7-emu.info,
 * x7-emu.cheats) out to the real /run, checked.
 *
 * A launcher script (--port script): a TreeFrogUI launcher,
 * roms/ports/FILE, that no config.json names; ID is the id x7-portcfg made
 * of FILE's name (x7-script.h: it is made again here, and a mismatch is
 * refused). The box is a native port's, with no folder of its own to
 * show, and the card as TreeFrogUI shows it at /mnt/sdcard (open_script(),
 * bind_card()): the port's save folder's "sdcard" folder, writable (where
 * the port's writes to the card's top persist), with all of /share/roms at
 * /mnt/sdcard/roms, read-only. The script runs under /usr/bin/cubevol,
 * which serves the buttons: cubevol -- /bin/sh /mnt/sdcard/roms/ports/FILE.
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <getopt.h>
#include <grp.h>
#include <limits.h>
#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/input.h>
#include <linux/seccomp.h>
#include <poll.h>
#include <sched.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/signalfd.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/sysmacros.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <sound/asound.h>	/* the control ioctls keep_mixer_readonly refuses */
#include <time.h>
#include <unistd.h>

#include "x7-script.h"
#include "x7-walk.h"

/* where things are; the tests build with other values */
#ifndef SB_SHARE
#define SB_SHARE	"/share"
#endif
#ifndef SB_BOOT
#define SB_BOOT		"/boot"
#endif
#ifndef SB_RUN
#define SB_RUN		"/run"
#endif
#ifndef SB_TMP
#define SB_TMP		"/tmp"
#endif
#ifndef SB_DEV
#define SB_DEV		"/dev"		/* the app's /dev */
#endif
#ifndef SB_DEVSRC
#define SB_DEVSRC	"/dev"		/* where the real nodes are read */
#endif
#ifndef SB_PROC
#define SB_PROC		"/proc"
#endif
#ifndef SB_SYS
#define SB_SYS		"/sys"
#endif
#ifndef SB_USRSHARE
#define SB_USRSHARE	"/usr/share"
#endif
#ifndef SB_RETROARCH
#define SB_RETROARCH	"/usr/bin/retroarch"
#endif
/* the ELF a native port or a core must be; the tests run the host's */
#ifndef SB_ELF_MACHINE
#define SB_ELF_MACHINE	8		/* EM_MIPS */
#endif
#ifndef SB_ELF_CLASS
#define SB_ELF_CLASS	1		/* ELFCLASS32 */
#endif
/* TreeFrogUI's device driver interface on X7 Game (package x7-ports): the
 * native ports draw, play and read the buttons through it */
#ifndef SB_TFDRIVER
#define SB_TFDRIVER	"/usr/lib/x7-tfdriver.so"
#endif
/* the screen's write-combining switch (kernel patch 0018): a launcher
 * script's box runs with it off, as TreeFrogUI's framebuffer is (the test
 * build uses a file of its own) */
#ifndef SB_WC_PARAM
#define SB_WC_PARAM	"/sys/module/hc16xx_gma_fb/parameters/mmap_wc"
#endif
/* where three ports open it whatever TF_DRIVER says: a bind under a cover
 * of SB_MNT */
#ifndef SB_MNT
#define SB_MNT		"/mnt"
#endif
#define TF_DEFAULT_REL	"sdcard/cubegm/driver_sf3500.so"
/* a launcher script's helpers (package x7-ports): cubevol serves the
 * buttons and runs the script; the stand-in for TreeFrogUI's
 * cubegm/video_player plays the sounds the script's program asks for */
#ifndef SB_CUBEVOL
#define SB_CUBEVOL	"/usr/bin/cubevol"
#endif
#ifndef SB_SHELL
#define SB_SHELL	"/bin/sh"
#endif
#ifndef SB_VIDEOPLAYER
#define SB_VIDEOPLAYER	SB_USRSHARE "/x7game/tf/video_player"
#endif
/* TreeFrogUI's card has a button map (frogui/keymap.txt): its ports read it
 * before their own defaults, which are older than cubevol's layout */
#ifndef SB_KEYMAP
#define SB_KEYMAP	SB_USRSHARE "/x7game/tf/keymap.txt"
#endif

/* "apps", the image's users table (the tests use an id of their own) */
#ifndef APP_UID
#define APP_UID		1000
#endif
#ifndef APP_GID
#define APP_GID		1000
#endif
#define ID_MAX		31
#define ENTRY_MAX	120
#define ARGS_MAX	4
#define ARG_LEN_MAX	256
#define NODES_MAX	48
#define BINDS_MAX	16
#define PROFILE_MAX	16
#define PAD_NAME	"X7 Game Gamepad"
#define REQ_NAME	"x7-display.req"
/* the real /run's file for what the app asks: its own, not the frontend's
 * x7-display.req, so neither replaces a request of the other's */
#define RELAY_NAME	"x7-display.req.app"
#define OVL_NAME	"x7-overlay.state"
/* fork bombs: one app at a time runs as "apps", and none needs this many */
#define NPROC_MAX	256

/* ports */
#define PORT_ID_MAX	32
#define PORT_PATH_MAX	255
#define PORT_ARGS_MAX	8
#define PORT_ENV_MAX	24	/* the table's settings (x7-launch) */
#define PORT_MKDIR_MAX	4
#define PORT_PRIVATE_MAX 4	/* folders a child gets of its own */
#define RA_CFG_NAME	"x7-ra.cfg"	/* the box's /run: RetroArch's config */
#define PORT_CFG_NAME	"x7-port.cfg"	/* x7-launch's, copied in */
/* A restart of RetroArch ("Restart RetroArch": hidden, but a session can
 * turn it back on) execs it with no arguments, so it reads its default
 * config file, $XDG_CONFIG_HOME/retroarch/retroarch.cfg. The box sets
 * XDG_CONFIG_HOME to this folder of its /run, root's and not the port's to
 * write, and puts there the effective config of the start (the filtered
 * user config, the fixed one, the port's: put_restart_config()). */
#define XDG_NAME	"x7-xdg"
#define RA_CFG_MAX	(1024 * 1024)
#define PORT_CFG_MAX	65536
/* what RetroArch tells the in-game menu (0002-x7-command-channel.patch) */
#define INFO_NAME	"x7-emu.info"
#define CHEATS_NAME	"x7-emu.cheats"
#define INFO_MAX	16384
#define CHEATS_MAX	(256 * 1024)

/* The app's stdout and stderr: a file of its own in the box's /tmp, relayed
 * into the log x7-sandbox was started with when the app ends. In the box,
 * /tmp is a tmpfs of its own, so this can be neither the card's
 * last-game.log nor anything else the app did not get. */
#define APPLOG_NAME	"x7-app.log"
#define APPLOG_MAX	(256 * 1024)	/* what reaches the real log, at most */

enum { PORT_NONE, PORT_NATIVE, PORT_LIBRETRO, PORT_SCRIPT };
enum { RA_NONE, RA_USER, RA_DEFAULT };

#define EXIT_BOX	125
#define EXIT_EXEC	126

static const char *app_id = "?";

/* one line on stderr (the launch log) and the box is not started */
static void __attribute__((noreturn, format(printf, 1, 2)))
fail(const char *fmt, ...)
{
	int e = errno;
	va_list ap;

	fprintf(stderr, "x7-sandbox: %s: cannot ", app_id);
	va_start(ap, fmt);
	vfprintf(stderr, fmt, ap);
	va_end(ap);
	if (e)
		fprintf(stderr, ": %s", strerror(e));
	fputc('\n', stderr);
	_exit(EXIT_BOX);
}

/* --------------------------------------------------------------- request */

struct area {
	const char *name;
	const char *dirs[2];	/* under /share */
};

/* the permission table's storage rows (/share/system is never one) */
static const struct area areas[] = {
	{ "games",  { "roms", NULL } },
	{ "saves",  { "saves", NULL } },
	{ "photos", { "photos", "screenshots" } },
	{ "music",  { "music", NULL } },
	{ "video",  { "videos", NULL } },
	{ "books",  { "books", NULL } },
	{ "other",  { "downloads", "userscripts" } },
};

#define NAREAS	(sizeof(areas) / sizeof(areas[0]))

enum { NONE, RO, RW };

/* the look x7ui draws with (the frontend's theme and i18n_id() values):
 * inside the box it cannot read /boot or /share/system itself */
static const char *const themes[] = { "light", "dark" };
static const char *const langs[] = {
	"en", "pt-BR", "zh-CN", "ru", "de", "it", "fr", "es", "ja", "ar",
	/* keep in step with the frontend's LANGS (tools/i18n/gen.py):
	 * a language the box offers but not this list would fall back
	 * to English inside every user card app */
	"id", "tl", "vi", "th", "cnr", "uk",
};

static struct {
	int area[NAREAS];
	int display, input, audio, settings, root;
	char profile[PROFILE_MAX + 1];
	const char *theme, *lang;	/* from the lists above, or NULL */
	const char *id, *entry;
	char *const *args;
	int nargs;
	int port;			/* PORT_* */
	int ra_config;			/* RA_*: libretro only */
	int areas_given;		/* --area seen (not for a port) */
	/* a native port's settings from X7 Game's table (x7-launch) */
	const char *cwd, *home;		/* in its folder, or NULL */
	const char *mkdirs[PORT_MKDIR_MAX];
	int nmkdir;
	const char *privates[PORT_PRIVATE_MAX];	/* either kind of port */
	int nprivate;
	const char *envs[PORT_ENV_MAX];
	int nenv;
} req;

/* a port's paths as the box shows them (the real ones too) */
static char port_dir[256], saves_dir[256];	/* SB_SHARE + at most 62 */
static char port_home[256 + PORT_PATH_MAX + 2], port_cwd[256 + PORT_PATH_MAX + 2];

/* the list's own string for s, or NULL */
static const char *one_of(const char *s, const char *const *list, size_t n)
{
	size_t i;

	for (i = 0; i < n; i++)
		if (!strcmp(s, list[i]))
			return list[i];
	return NULL;
}

/* the app id: the manifest's rule, [a-z][a-z0-9._-]{0,30}, no "..", no
 * '.' at the end (Windows drops it, so the folder on a PC is another) */
static int id_ok(const char *s)
{
	size_t n = strlen(s), i;

	if (!n || n > ID_MAX || s[0] < 'a' || s[0] > 'z' || strstr(s, "..") ||
	    s[n - 1] == '.')
		return 0;
	for (i = 0; i < n; i++)
		if (!((s[i] >= 'a' && s[i] <= 'z') ||
		      (s[i] >= '0' && s[i] <= '9') ||
		      s[i] == '.' || s[i] == '_' || s[i] == '-'))
			return 0;
	return 1;
}

/* Entry: a relative path of plain names inside the app's folder. No
 * absolute path, no "." or "..", no empty name, no name starting with '-'
 * and only characters a PC file name and a shell agree on. */
static int entry_ok(const char *s)
{
	size_t n = strlen(s), i, start = 0;

	if (!n || n > ENTRY_MAX)
		return 0;
	for (i = 0; i <= n; i++) {
		char c = s[i];

		if (c == '/' || !c) {
			size_t len = i - start;

			if (!len || (len == 1 && s[start] == '.') ||
			    (len == 2 && s[start] == '.' && s[start + 1] == '.') ||
			    s[start] == '-')
				return 0;
			start = i + 1;
			continue;
		}
		if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
		      (c >= '0' && c <= '9') ||
		      c == '.' || c == '_' || c == '-' || c == '+'))
			return 0;
	}
	return 1;
}

/* an argument for the app: any text without control characters */
static int arg_ok(const char *s)
{
	size_t n = strlen(s), i;

	if (n > ARG_LEN_MAX)
		return 0;
	for (i = 0; i < n; i++)
		if ((unsigned char)s[i] < 0x20 || s[i] == 0x7f)
			return 0;
	return 1;
}

static int word_ok(const char *s, size_t max)
{
	size_t n = strlen(s), i;

	if (!n || n > max)
		return 0;
	for (i = 0; i < n; i++)
		if (!((s[i] >= 'a' && s[i] <= 'z') || (s[i] >= '0' && s[i] <= '9')))
			return 0;
	return 1;
}

/* a port's id: x7-portcfg's rule, 1..32 of [a-z0-9._-], not starting with
 * '.' or '-', no "..", not ending with '.' */
static int port_id_ok(const char *s)
{
	size_t n = strlen(s), i;

	if (!n || n > PORT_ID_MAX || s[0] == '.' || s[0] == '-' ||
	    s[n - 1] == '.' || strstr(s, ".."))
		return 0;
	for (i = 0; i < n; i++)
		if (!((s[i] >= 'a' && s[i] <= 'z') || (s[i] >= '0' && s[i] <= '9') ||
		      s[i] == '.' || s[i] == '_' || s[i] == '-'))
			return 0;
	return 1;
}

/* a path in a port's folder: x7-portcfg's rule, plain names joined by '/'
 * (none empty, "." or ".."), no backslash, no control character */
static int port_path_ok(const char *s)
{
	size_t n = strlen(s), i, start = 0;

	if (!n || n > PORT_PATH_MAX)
		return 0;
	for (i = 0; i <= n; i++) {
		unsigned char c = (unsigned char)s[i];

		if (i < n && (c < 0x20 || c == 0x7f || c == '\\'))
			return 0;
		if (i == n || c == '/') {
			size_t len = i - start;

			if (!len || (len == 1 && s[start] == '.') ||
			    (len == 2 && s[start] == '.' && s[start + 1] == '.'))
				return 0;
			start = i + 1;
		}
	}
	return 1;
}

static void __attribute__((noreturn)) usage(void)
{
	errno = 0;
	fail("read the request (x7-sandbox [--area NAME:ro|rw]... [--display] "
	     "[--input] [--audio] [--settings] [--saves-profile WORD] [--root] "
	     "[--theme light|dark] [--lang ID] -- ID ENTRY [ARG]... | "
	     "x7-sandbox --port native|libretro [--ra-config user|default] "
	     "[--saves-profile WORD] -- ID BINARY [ARG]... | "
	     "x7-sandbox --port script [--saves-profile WORD] -- ID FILE)");
}

/* A setting from X7 Game's table: NAME=VALUE, NAME [A-Z_][A-Z0-9_]{0,31},
 * VALUE a line of at most 256 bytes; never one the box sets itself (the
 * paths, the library path and preload, the driver, SDL's drivers, X7's) */
static int env_ok(const char *s)
{
	static const char *const own[] = {
		"PATH", "HOME", "TMPDIR", "TF_DRIVER", "SDL_VIDEODRIVER",
		"SDL_AUDIODRIVER", "SDL_NOMOUSE", "IFS", "ENV", "BASH_ENV",
	};
	size_t n = strcspn(s, "="), i;

	if (!n || n > 32 || !s[n] || !arg_ok(s + n + 1) ||
	    !((s[0] >= 'A' && s[0] <= 'Z') || s[0] == '_'))
		return 0;
	for (i = 0; i < n; i++)
		if (!((s[i] >= 'A' && s[i] <= 'Z') || (s[i] >= '0' && s[i] <= '9') ||
		      s[i] == '_'))
			return 0;
	if (!strncmp(s, "LD_", 3) || !strncmp(s, "X7_", 3) || !strncmp(s, "GCONV", 5))
		return 0;
	for (i = 0; i < sizeof(own) / sizeof(own[0]); i++)
		if (strlen(own[i]) == n && !strncmp(s, own[i], n))
			return 0;
	return 1;
}

/* a launcher script's file name: a plain name in roms/ports ending in
 * ".sh", no folder in it, no control character */
static int script_file_ok(const char *s)
{
	size_t n = strlen(s), i;

	if (!script_name(s) || n > PORT_PATH_MAX)
		return 0;
	for (i = 0; i < n; i++)
		if ((unsigned char)s[i] < 0x20 || s[i] == 0x7f || s[i] == '/')
			return 0;
	return 1;
}

/* a port's request: its id and paths, and nothing an app may ask for */
static void parse_port(void)
{
	int i;

	errno = 0;
	if (req.port == PORT_SCRIPT && (req.cwd || req.home || req.nmkdir ||
					req.nenv || req.nprivate))
		fail("give a launcher script a port's settings");
	if (req.port == PORT_LIBRETRO && (req.cwd || req.home || req.nmkdir || req.nenv))
		fail("give a libretro port a native port's settings");
	if (req.cwd && !port_path_ok(req.cwd))
		fail("use \"%s\" as the working folder", req.cwd);
	if (req.home && strcmp(req.home, ".") && !port_path_ok(req.home))
		fail("use \"%s\" as the home folder", req.home);
	for (i = 0; i < req.nmkdir; i++)
		if (!port_path_ok(req.mkdirs[i]))
			fail("make the folder \"%s\"", req.mkdirs[i]);
	for (i = 0; i < req.nprivate; i++)
		if (!port_path_ok(req.privates[i]))
			fail("use \"%s\" as a private folder", req.privates[i]);
	for (i = 0; i < req.nenv; i++)
		if (!env_ok(req.envs[i]))
			fail("set \"%.40s\" for the port", req.envs[i]);
	if (req.areas_given || req.display || req.input || req.audio ||
	    req.settings || req.root || req.theme || req.lang)
		fail("combine --port with an app's grants");
	if (!port_id_ok(req.id)) {
		app_id = "?";
		fail("use \"%s\" as a port id", req.id);
	}
	app_id = req.id;
	if (req.port == PORT_SCRIPT) {
		char want[PORT_ID_MAX + 1];

		if (req.ra_config != RA_NONE)
			fail("give --ra-config to a launcher script");
		if (req.nargs)
			fail("pass arguments to a launcher script");
		if (!script_file_ok(req.entry))
			fail("use \"%s\" as the launcher script", req.entry);
		/* the id is made of the file name by one rule (x7-script.h):
		 * the script that runs is the one the id stands for */
		if (!script_id(req.entry, want) || strcmp(want, req.id))
			fail("use \"%s\" as the id of the script \"%s\"", req.id,
			     req.entry);
		req.display = req.input = req.audio = 1;
		return;
	}
	if (!port_path_ok(req.entry))
		fail("use \"%s\" as the port's %s", req.entry,
		     req.port == PORT_LIBRETRO ? "core" : "program");
	if (req.port == PORT_LIBRETRO) {
		if (req.ra_config == RA_NONE)
			fail("start RetroArch without --ra-config");
		if (req.nargs > 1)
			fail("pass more than one content path to the core");
		if (req.nargs && !port_path_ok(req.args[0]))
			fail("use \"%s\" as the content", req.args[0]);
	} else {
		if (req.ra_config != RA_NONE)
			fail("give --ra-config to a native port");
		if (req.nargs > PORT_ARGS_MAX)
			fail("pass %d arguments (at most %d)", req.nargs,
			     PORT_ARGS_MAX);
		for (i = 0; i < req.nargs; i++)
			if (!arg_ok(req.args[i]))
				fail("pass argument %d", i + 1);
	}
	/* what every port needs: the screen, the buttons, the sound */
	req.display = req.input = req.audio = 1;
}

static void parse(int argc, char **argv)
{
	static const struct option opts[] = {
		{ "area", required_argument, NULL, 'a' },
		{ "display", no_argument, NULL, 'd' },
		{ "input", no_argument, NULL, 'i' },
		{ "audio", no_argument, NULL, 'u' },
		{ "settings", no_argument, NULL, 's' },
		{ "saves-profile", required_argument, NULL, 'p' },
		{ "root", no_argument, NULL, 'r' },
		{ "theme", required_argument, NULL, 't' },
		{ "lang", required_argument, NULL, 'l' },
		{ "port", required_argument, NULL, 'P' },
		{ "ra-config", required_argument, NULL, 'R' },
		{ "cwd", required_argument, NULL, 'C' },
		{ "home", required_argument, NULL, 'H' },
		{ "mkdir", required_argument, NULL, 'M' },
		{ "env", required_argument, NULL, 'E' },
		{ "private", required_argument, NULL, 'V' },
		{ NULL, 0, NULL, 0 }
	};
	int c, i;

	/* '+': stop at the first word that is not an option, so nothing
	 * after the id is ever taken for one. getopt's own message would be
	 * a second line: usage() says it. */
	opterr = 0;
	while ((c = getopt_long(argc, argv, "+", opts, NULL)) != -1) {
		switch (c) {
		case 'a': {
			char *colon = strchr(optarg, ':');
			size_t k;
			int mode;

			if (!colon)
				usage();
			*colon = 0;
			if (!strcmp(colon + 1, "ro"))
				mode = RO;
			else if (!strcmp(colon + 1, "rw"))
				mode = RW;
			else
				usage();
			for (k = 0; k < NAREAS; k++)
				if (!strcmp(optarg, areas[k].name))
					break;
			if (k == NAREAS) {
				errno = 0;
				fail("grant the unknown storage area \"%s\"", optarg);
			}
			req.area[k] = mode;
			req.areas_given = 1;
			break;
		}
		case 'P':
			if (!strcmp(optarg, "native"))
				req.port = PORT_NATIVE;
			else if (!strcmp(optarg, "libretro"))
				req.port = PORT_LIBRETRO;
			else if (!strcmp(optarg, "script"))
				req.port = PORT_SCRIPT;
			else
				usage();
			break;
		case 'R':
			if (!strcmp(optarg, "user"))
				req.ra_config = RA_USER;
			else if (!strcmp(optarg, "default"))
				req.ra_config = RA_DEFAULT;
			else
				usage();
			break;
		case 'C':
			if (req.cwd)
				usage();
			req.cwd = optarg;
			break;
		case 'H':
			if (req.home)
				usage();
			req.home = optarg;
			break;
		case 'M':
			if (req.nmkdir == PORT_MKDIR_MAX) {
				errno = 0;
				fail("make more than %d folders", PORT_MKDIR_MAX);
			}
			req.mkdirs[req.nmkdir++] = optarg;
			break;
		case 'V':
			if (req.nprivate == PORT_PRIVATE_MAX) {
				errno = 0;
				fail("give more than %d private folders", PORT_PRIVATE_MAX);
			}
			req.privates[req.nprivate++] = optarg;
			break;
		case 'E':
			if (req.nenv == PORT_ENV_MAX) {
				errno = 0;
				fail("set more than %d settings", PORT_ENV_MAX);
			}
			req.envs[req.nenv++] = optarg;
			break;
		case 'd': req.display = 1; break;
		case 'i': req.input = 1; break;
		case 'u': req.audio = 1; break;
		case 's': req.settings = 1; break;
		case 'r': req.root = 1; break;
		case 't':
			req.theme = one_of(optarg, themes,
					   sizeof(themes) / sizeof(themes[0]));
			if (!req.theme)
				usage();
			break;
		case 'l':
			req.lang = one_of(optarg, langs,
					  sizeof(langs) / sizeof(langs[0]));
			if (!req.lang)
				usage();
			break;
		case 'p':
			if (!word_ok(optarg, PROFILE_MAX)) {
				errno = 0;
				fail("use the save profile \"%s\"", optarg);
			}
			strcpy(req.profile, optarg);
			break;
		default:
			usage();
		}
	}
	if (argc - optind < 2)
		usage();
	req.id = argv[optind];
	req.entry = argv[optind + 1];
	req.args = argv + optind + 2;
	req.nargs = argc - optind - 2;
	errno = 0;
	if (req.port) {
		parse_port();
		return;
	}
	if (req.ra_config != RA_NONE)
		fail("give --ra-config to an app");
	if (req.cwd || req.home || req.nmkdir || req.nenv || req.nprivate)
		fail("give a port's settings to an app");
	if (!id_ok(req.id)) {
		app_id = "?";
		fail("use \"%s\" as an app id", req.id);
	}
	app_id = req.id;
	if (!entry_ok(req.entry))
		fail("use \"%s\" as the entry", req.entry);
	if (req.nargs > ARGS_MAX)
		fail("pass %d arguments (at most %d)", req.nargs, ARGS_MAX);
	for (i = 0; i < req.nargs; i++)
		if (!arg_ok(req.args[i]))
			fail("pass argument %d", i + 1);
}

/* ------------------------------------------------------------ the files */

/*
 * Open a directory under base, one name at a time and following no
 * symbolic link, so a link planted on the card cannot point a bind at
 * /boot or at another app's data. mk: create missing directories (as
 * root; on X7DATA the mount options decide who may write them).
 * (The walk itself is x7-walk.h, shared with x7-portcfg.)
 */
static int open_dir_beneath(int base, const char *rel, int mk)
{
	struct walk o = { mk, O_PATH | O_DIRECTORY, 0 };

	return walk_beneath(base, rel, &o);
}

/*
 * Write the whole of buf into dirfd/name and close it: a new file (excl:
 * O_EXCL, put_run_file) or the old contents replaced (O_TRUNC, the relays'
 * temp files). -1 when any step fails, with errno (a short write is EIO):
 * the descriptor is closed on the way out, whichever step failed.
 */
static int write_at(int dirfd, const char *name, const char *buf, size_t len,
		    mode_t mode, int excl)
{
	int fd, e = 0;
	ssize_t w;

	fd = openat(dirfd, name, O_WRONLY | O_CREAT | O_NOFOLLOW | O_CLOEXEC |
		    (excl ? O_EXCL : O_TRUNC), mode);
	if (fd < 0)
		return -1;
	w = write(fd, buf, len);
	/* errno is write()'s only when it returned -1: a short write that
	 * left it alone would be reported as some earlier failure */
	if (w != (ssize_t)len)
		e = (w < 0 && errno) ? errno : EIO;
	if (close(fd) && !e)
		e = errno;
	if (e) {
		errno = e;
		return -1;
	}
	return 0;
}

/* the entry must be a regular file reached without any symbolic link */
static void check_entry(int appfd)
{
	char dir[ENTRY_MAX + 1], *slash;
	int fd = -1, dfd;
	const char *name = req.entry;
	struct stat st;

	strcpy(dir, req.entry);
	slash = strrchr(dir, '/');
	if (slash) {
		*slash = 0;
		name = slash + 1;
		dfd = open_dir_beneath(appfd, dir, 0);
	} else {
		dfd = dup(appfd);
	}
	if (dfd >= 0)
		fd = openat(dfd, name, O_PATH | O_NOFOLLOW | O_CLOEXEC);
	if (fd < 0 || fstat(fd, &st))
		fail("find the entry %s", req.entry);
	if (!S_ISREG(st.st_mode)) {
		errno = 0;
		fail("start the entry %s: not a plain file", req.entry);
	}
	close(fd);
	close(dfd);
}

/* a path in a port's folder, reached without any link: an fd (flags
 * O_PATH or O_RDONLY) and its stat; -1 when it is not there that way */
static int open_in_port(int portfd, const char *rel, int flags, struct stat *st)
{
	char dir[PORT_PATH_MAX + 1], *slash;
	const char *name = rel;
	int dfd, fd = -1;

	snprintf(dir, sizeof(dir), "%s", rel);
	slash = strrchr(dir, '/');
	if (slash) {
		*slash = 0;
		name = rel + (slash - dir) + 1;
		dfd = open_dir_beneath(portfd, dir, 0);
	} else {
		dfd = dup(portfd);
	}
	if (dfd >= 0) {
		fd = openat(dfd, name, flags | O_NOFOLLOW | O_CLOEXEC);
		close(dfd);
	}
	if (fd >= 0 && fstat(fd, st)) {
		close(fd);
		fd = -1;
	}
	if (fd >= 0 && S_ISLNK(st->st_mode)) {
		close(fd);
		errno = ELOOP;
		fd = -1;
	}
	return fd;
}

/* the port's program or core: a plain file, a 32-bit little-endian MIPS
 * ELF (o32, MIPS32r2 or older; a core a shared object), as x7-portcfg
 * found it; checked again on what is opened now */
static void check_port_binary(int portfd)
{
	unsigned char h[52];
	struct stat st;
	int fd = open_in_port(portfd, req.entry, O_RDONLY, &st), lib;
	unsigned short type, machine;
	unsigned int flags, arch;

	lib = req.port == PORT_LIBRETRO;
	if (fd < 0)
		fail("find the port's %s %s", lib ? "core" : "program", req.entry);
	errno = 0;
	if (!S_ISREG(st.st_mode))
		fail("start %s: not a plain file", req.entry);
	if (pread(fd, h, sizeof(h), 0) != (ssize_t)sizeof(h) ||
	    memcmp(h, "\177ELF", 4) || h[4] != SB_ELF_CLASS || h[5] != 1)
		fail("start %s: not a %d-bit little-endian ELF", req.entry,
		     SB_ELF_CLASS == 1 ? 32 : 64);
	close(fd);
	type = (unsigned short)(h[16] | h[17] << 8);
	machine = (unsigned short)(h[18] | h[19] << 8);
	if (machine != SB_ELF_MACHINE)
		fail("start %s: not for this processor", req.entry);
	if (lib ? type != 3 : (type != 2 && type != 3))
		fail("start %s: not a %s", req.entry,
		     lib ? "shared library" : "program");
	if (SB_ELF_MACHINE == 8) {
		flags = (unsigned int)h[36] | (unsigned int)h[37] << 8 |
			(unsigned int)h[38] << 16 | (unsigned int)h[39] << 24;
		arch = flags & 0xf0000000u;
		if ((flags & 0x20u) || ((flags & 0xf000u) && (flags & 0xf000u) != 0x1000u) ||
		    (arch != 0 && arch != 0x10000000u && arch != 0x50000000u &&
		     arch != 0x70000000u))
			fail("start %s: not for o32 MIPS32r2", req.entry);
	}
	if (req.port == PORT_LIBRETRO && req.nargs) {
		fd = open_in_port(portfd, req.args[0], O_PATH, &st);
		if (fd < 0)
			fail("find the content %s", req.args[0]);
		close(fd);
		errno = 0;
		if (!S_ISREG(st.st_mode) && !S_ISDIR(st.st_mode))
			fail("load %s: not a file or a folder", req.args[0]);
	}
}

/* a whole small file into a new buffer (at most max bytes); -1 when it
 * cannot be read so, with *len its length */
static char *slurp(int fd, size_t max, size_t *len)
{
	struct stat st;
	char *buf;
	ssize_t n;

	if (fd < 0 || fstat(fd, &st) || !S_ISREG(st.st_mode) ||
	    st.st_size > (off_t)max)
		return NULL;
	buf = malloc(max + 1);
	if (!buf)
		return NULL;
	n = read(fd, buf, max + 1);
	if (n < 0 || (size_t)n > max) {
		free(buf);
		return NULL;
	}
	*len = (size_t)n;
	return buf;
}

/* the RetroArch config, X7 Game's fixed one and x7-launch's port config,
 * read before the covers hide them; written into the box's /run by
 * put_run_file() */
static char *ra_cfg, *port_cfg, *fixed_cfg;
static size_t ra_cfg_len, port_cfg_len, fixed_cfg_len;

/*
 * A key of the config that can hold a secret (RetroArch 1.22.2's
 * configuration.c): the RetroAchievements login and token, the netplay
 * passwords, WebDAV's login, the kiosk password, the stream keys, and the
 * AI service's URL (it can carry an API key). Matched by what the name
 * holds, in any case, so a key added by a later RetroArch with
 * "password", "token", "secret", "username" or "stream_key" in it goes
 * too. A port in the box has no business with any of them, and the config
 * it reads is the user's whole file.
 */
static int secret_key(const char *k, size_t n)
{
	static const char *const parts[] = {
		"password", "token", "secret", "username", "stream_key",
		"api_key", "service_url",
	};
	char low[256];
	size_t i, j;

	if (n >= sizeof(low))
		return 1;		/* no key is this long: not kept */
	for (i = 0; i < n; i++)
		low[i] = (char)((k[i] >= 'A' && k[i] <= 'Z') ? k[i] + 32 : k[i]);
	low[n] = 0;
	for (j = 0; j < sizeof(parts) / sizeof(parts[0]); j++)
		if (strstr(low, parts[j]))
			return 1;
	return 0;
}

/* the config without its secret lines (in place; the new length) */
static size_t strip_secrets(char *buf, size_t len)
{
	size_t in = 0, out = 0;

	while (in < len) {
		char *nl = memchr(buf + in, '\n', len - in);
		size_t end = nl ? (size_t)(nl - buf) + 1 : len, ks = in, ke;
		const char *eq;

		while (ks < end && (buf[ks] == ' ' || buf[ks] == '\t'))
			ks++;
		eq = memchr(buf + ks, '=', end - ks);
		ke = eq ? (size_t)(eq - buf) : ks;
		while (ke > ks && (buf[ke - 1] == ' ' || buf[ke - 1] == '\t'))
			ke--;
		if (!(eq && secret_key(buf + ks, ke - ks))) {
			memmove(buf + out, buf + in, end - in);
			out += end - in;
		}
		in = end;
	}
	return out;
}

static void read_port_configs(int share)
{
	int fd, dfd;

	if (req.ra_config == RA_USER) {
		dfd = open_dir_beneath(share, "system/retroarch", 0);
		fd = dfd < 0 ? -1 : openat(dfd, "retroarch.cfg",
					   O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
		if (dfd >= 0)
			close(dfd);
	} else {
		fd = open(SB_USRSHARE "/x7game/retroarch.cfg",
			  O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
	}
	ra_cfg = slurp(fd, RA_CFG_MAX, &ra_cfg_len);
	if (!ra_cfg)
		fail("read the RetroArch config (%s, at most 1 MiB)",
		     req.ra_config == RA_USER ? "the user's" : "the image's");
	close(fd);
	ra_cfg_len = strip_secrets(ra_cfg, ra_cfg_len);
	fd = open(SB_RUN "/" PORT_CFG_NAME, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
	port_cfg = slurp(fd, PORT_CFG_MAX, &port_cfg_len);
	if (!port_cfg)
		fail("read " SB_RUN "/" PORT_CFG_NAME " (at most 64 KiB)");
	close(fd);
	/* the fixed config RetroArch is started with (--appendconfig), for the
	 * restart's copy */
	fd = open(SB_USRSHARE "/x7game/retroarch-fixed.cfg",
		  O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
	fixed_cfg = slurp(fd, PORT_CFG_MAX, &fixed_cfg_len);
	if (!fixed_cfg)
		fail("read the fixed RetroArch config (at most 64 KiB)");
	close(fd);
}

/* a file of root's in the box's /run that the port may read, not change */
static void put_run_file(const char *name, const char *buf, size_t len)
{
	char path[PATH_MAX];

	snprintf(path, sizeof(path), SB_RUN "/%s", name);
	if (write_at(AT_FDCWD, path, buf, len, 0644, 1))
		fail("write %s", path);
}

/* The console's mono/stereo ALSA override, read from the real /run through
 * the descriptor opened before the cover and written into the fresh one as
 * root's 0644, like the port's config: an app must hear what every other
 * program hears. run_dir still names the real /run after the cover. A
 * missing file, a link, one that is not a plain root-owned file and one
 * larger than a few KiB are skipped: no override means MONO, the console's
 * default. Nothing else from the real /run is let into the box. */
static void put_asound_config(int run_dir)
{
	static const char name[] = "x7-asound.conf";
	char buf[4097];
	struct stat st;
	ssize_t n;
	int fd;

	if (run_dir < 0)
		return;
	/* O_NONBLOCK: a FIFO in its place must not hang the start before
	 * fstat() refuses it */
	fd = openat(run_dir, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
	if (fd < 0)
		return;
	if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_uid != 0 ||
	    st.st_size > (off_t)(sizeof(buf) - 1)) {
		close(fd);
		return;
	}
	n = read(fd, buf, sizeof(buf) - 1);
	close(fd);
	if (n < 0)
		return;
	put_run_file(name, buf, (size_t)n);
}

/* The config a restarted RetroArch finds (see XDG_NAME): what the start
 * used, as one file. RetroArch's parser keeps the first line of a key
 * within a file, and an appended file wins over the main config, so the
 * file is the appended files in reverse order (the port's, then the fixed
 * one) and the main config last - the same effective values. It is made
 * of what the box already holds, the user's config WITHOUT its secrets
 * (strip_secrets): the box is never given the whole file, here or in x7-ra.cfg.
 * A part without a closing newline gets one, so a key cannot run into the
 * next file's first line. */
static void put_restart_config(void)
{
	static const char sub[] = XDG_NAME "/retroarch";
	const char *part[3] = { port_cfg, fixed_cfg, ra_cfg };
	size_t plen[3] = { port_cfg_len, fixed_cfg_len, ra_cfg_len };
	size_t total = 0, o = 0;
	char path[PATH_MAX], *buf;
	int i;

	for (i = 0; i < 3; i++)
		total += plen[i] + 1;
	buf = malloc(total);
	if (!buf)
		fail("make the RetroArch restart config");
	for (i = 0; i < 3; i++) {
		memcpy(buf + o, part[i], plen[i]);
		o += plen[i];
		if (plen[i] && part[i][plen[i] - 1] != '\n')
			buf[o++] = '\n';
	}
	/* root's 0755 folders in the box's /run: the port reads, never
	 * writes (its group may add files only to /run itself) */
	snprintf(path, sizeof(path), SB_RUN "/%s", XDG_NAME);
	if ((mkdir(path, 0755) && errno != EEXIST) || chmod(path, 0755))
		fail("make %s", path);
	snprintf(path, sizeof(path), SB_RUN "/%s", sub);
	if ((mkdir(path, 0755) && errno != EEXIST) || chmod(path, 0755))
		fail("make %s", path);
	put_run_file(XDG_NAME "/retroarch/retroarch.cfg", buf, o);
	free(buf);
}

struct bind {
	int fd;			/* the source, opened before the covers */
	char dst[PATH_MAX];	/* where the app sees it */
	int rw;
	int noexec;
};

static struct bind binds[BINDS_MAX];
static int nbinds;

static void add_bind(int fd, int rw, int noexec, const char *fmt, ...)
{
	va_list ap;
	struct bind *b = &binds[nbinds];

	if (nbinds == BINDS_MAX) {
		errno = 0;
		fail("bind more than %d folders", BINDS_MAX);
	}
	va_start(ap, fmt);
	vsnprintf(b->dst, sizeof(b->dst), fmt, ap);
	va_end(ap);
	b->fd = fd;
	b->rw = rw;
	b->noexec = noexec;
	nbinds++;
}

/* ------------------------------------------------------------- devices */

struct node {
	char name[32];		/* under /dev */
	dev_t rdev;
};

static struct node nodes[NODES_MAX];
static int nnodes;

static void add_node(const char *name, dev_t rdev)
{
	int i;

	if (nnodes == NODES_MAX) {
		errno = 0;
		fail("make more than %d device nodes", NODES_MAX);
	}
	/* Defensive: nothing asks for the same node twice (collect_nodes()
	 * takes the sound's control node once, for either permission), but a
	 * second mknod of a name would fail with EEXIST and stop the start. */
	for (i = 0; i < nnodes; i++)
		if (!strcmp(nodes[i].name, name))
			return;
	snprintf(nodes[nnodes].name, sizeof(nodes[nnodes].name), "%s", name);
	nodes[nnodes].rdev = rdev;
	nnodes++;
}

/* a node that must exist: its numbers come from the real one */
static void need_node(const char *name)
{
	char path[PATH_MAX];
	struct stat st;

	snprintf(path, sizeof(path), SB_DEVSRC "/%s", name);
	if (stat(path, &st))
		fail("find %s", path);
	if (!S_ISCHR(st.st_mode)) {
		errno = 0;
		fail("use %s: not a character device", path);
	}
	add_node(name, st.st_rdev);
}

#define LONG_BITS	(8 * sizeof(long))
#define TEST(bits, n)	(((bits)[(n) / LONG_BITS] >> ((n) % LONG_BITS)) & 1)

/*
 * The buttons: the raw devices that carry the main buttons, nothing else.
 * A device with FN, power or volume keys is left out: an app holding it
 * with EVIOCGRAB would take FN from the frontend and power-off and volume
 * from x7-hwmon. The virtual pad is left out too: the frontend's FN menu
 * grabs and reads it, and an app holding it would leave that menu deaf.
 * (An app can still grab the raw pad it was given, which silences the
 * virtual pad fed from it; the frontend's menu does not depend on either
 * of those two for FN: see the port's case below.)
 *
 * A port gets the virtual pad and nothing else: what RetroArch reads for
 * every game (FN included: its menu combo), what x7-tfdriver.so reads for
 * a native port (L2 and R2 too, which the raw devices an app gets lack),
 * and what the frontend's in-game menu grabs while it is up, so the port
 * goes deaf to the menu's presses exactly as a game does. Volume and
 * power stay x7-hwmon's (they are not on the virtual pad). A port can
 * grab the virtual pad itself (EVIOCGRAB), and the kernel then gives the
 * frontend nothing from it: the frontend notices (input.c, watch_grab())
 * and reads, and grabs for the menu, the raw button devices instead,
 * which are not in the box. So FN's tap opens the in-game menu (Exit
 * stops the port) and POWER held 7 s switches off (x7-hwmon) whatever a
 * port does with its pad, and the frontend ends a port that does not
 * answer SIGTERM with SIGKILL to its process group (see keep_in_group()
 * for why that reaches every process of the box).
 */
static void input_nodes(int virtual_only)
{
	DIR *d = opendir(SB_DEVSRC "/input");
	struct dirent *e;

	if (!d)
		fail("read " SB_DEVSRC "/input");
	while ((e = readdir(d)) != NULL) {
		unsigned long keys[(KEY_MAX + LONG_BITS) / LONG_BITS];
		char path[PATH_MAX], name[96] = "", node[32];
		struct stat st;
		int fd, ok;

		if (strncmp(e->d_name, "event", 5) || strlen(e->d_name) > 16)
			continue;
		snprintf(path, sizeof(path), SB_DEVSRC "/input/%s", e->d_name);
		fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
		if (fd < 0)
			continue;
		memset(keys, 0, sizeof(keys));
		if (fstat(fd, &st) || !S_ISCHR(st.st_mode) ||
		    ioctl(fd, EVIOCGNAME(sizeof(name) - 1), name) < 0 ||
		    ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keys)), keys) < 0) {
			close(fd);
			continue;
		}
		if (virtual_only)
			ok = !strcmp(name, PAD_NAME);
		else
			ok = strcmp(name, PAD_NAME) &&
			     (TEST(keys, BTN_SOUTH) || TEST(keys, BTN_DPAD_UP)) &&
			     !TEST(keys, BTN_MODE) && !TEST(keys, KEY_POWER) &&
			     !TEST(keys, KEY_VOLUMEUP) && !TEST(keys, KEY_VOLUMEDOWN);
		close(fd);
		if (ok) {
			snprintf(node, sizeof(node), "input/%s", e->d_name);
			add_node(node, st.st_rdev);
		}
	}
	closedir(d);
}

/* the sound card's nodes: the sound itself (audio), or just the controls
 * (settings: the volume). The audio permission needs the control node too:
 * alsa-lib's snd_pcm_hw_open() -- the "hw" slave of the asound.conf
 * "default" -- opens /dev/snd/controlC0 before it opens the PCM device, to
 * ask for its subdevice (SNDRV_CTL_IOCTL_PCM_PREFER_SUBDEVICE) even when
 * the subdevice is already 0; without the node every snd_pcm_open fails
 * with ENOENT and nothing in the box can play. A mixer setting the box
 * changed would stay after it, which is why the node was left out: for a
 * box that holds it only because its sound needs it (a port, an app with
 * audio but without settings) keep_mixer_readonly() refuses the control's
 * state-changing ioctls, so its sound can be opened but its volume cannot
 * be touched. An app with the settings permission is not in that filter:
 * it may set the volume, as the permission table says. */
static void sound_nodes(int mixer_only)
{
	DIR *d = opendir(SB_DEVSRC "/snd");
	struct dirent *e;
	int n = 0;

	if (!d)
		fail("read " SB_DEVSRC "/snd");
	while ((e = readdir(d)) != NULL) {
		char path[PATH_MAX], node[32];
		struct stat st;
		int want;

		want = mixer_only ? !strncmp(e->d_name, "controlC", 8) :
		       (!strncmp(e->d_name, "pcmC", 4) ||
			!strncmp(e->d_name, "controlC", 8) ||
			!strcmp(e->d_name, "timer"));
		if (!want || strlen(e->d_name) > 20)
			continue;
		snprintf(path, sizeof(path), SB_DEVSRC "/snd/%s", e->d_name);
		if (lstat(path, &st) || !S_ISCHR(st.st_mode))
			continue;
		snprintf(node, sizeof(node), "snd/%s", e->d_name);
		add_node(node, st.st_rdev);
		n++;
	}
	closedir(d);
	if (!n) {
		errno = 0;
		fail("find the sound card in " SB_DEVSRC "/snd");
	}
}

static void collect_nodes(void)
{
	static const char *const always[] = {
		"null", "zero", "full", "random", "urandom", "tty",
	};
	size_t i;

	for (i = 0; i < sizeof(always) / sizeof(always[0]); i++)
		need_node(always[i]);
	if (req.display)
		need_node("fb0");
	if (req.input)
		input_nodes(req.port != PORT_NONE);
	/* the control node comes with either permission: taken once (the
	 * second mknod would fail with EEXIST and stop the start) */
	if (req.audio)
		sound_nodes(0);
	else if (req.settings)
		sound_nodes(1);
}

/* ------------------------------------------------------------- mounts */

static void mount_or_fail(const char *src, const char *dst, const char *type,
			  unsigned long flags, const char *data, const char *step)
{
	if (mount(src, dst, type, flags, data))
		fail("%s (%s)", step, dst);
}

/* an empty tmpfs over dst: what was there is simply not in the box */
static void cover(const char *dst, unsigned long flags, const char *data)
{
	mount_or_fail("tmpfs", dst, "tmpfs", flags, data, "cover");
}

/* make one mount read-only; only this mount, not the file system */
static void make_ro(const char *dst, unsigned long flags)
{
	mount_or_fail(NULL, dst, NULL,
		      MS_REMOUNT | MS_BIND | MS_RDONLY | flags, NULL,
		      "make read-only");
}

static void mkdir_p(const char *path)
{
	char buf[PATH_MAX], *p;

	snprintf(buf, sizeof(buf), "%s", path);
	for (p = buf + 1; *p; p++) {
		if (*p != '/')
			continue;
		*p = 0;
		if (mkdir(buf, 0755) && errno != EEXIST)
			fail("make %s", buf);
		*p = '/';
	}
	if (mkdir(buf, 0755) && errno != EEXIST)
		fail("make %s", buf);
}

/* bind the opened folder or file fd at dst, with the flags the box's
 * mounts get, and close it: rw, or read-only; noexec for data that is
 * never a program (a save folder, a child's own) */
static void bind_and_flag(int fd, const char *dst, int rw, int noexec)
{
	char src[64];

	/* the opened directory itself, not a path that could have changed
	 * since it was checked. Not MS_REC: a mount below the folder is not
	 * carried into the box. */
	snprintf(src, sizeof(src), "/proc/self/fd/%d", fd);
	mount_or_fail(src, dst, NULL, MS_BIND, NULL, "bind");
	mount_or_fail(NULL, dst, NULL,
		      MS_REMOUNT | MS_BIND | MS_NOSUID | MS_NODEV |
		      (noexec ? MS_NOEXEC : 0) | (rw ? 0 : MS_RDONLY), NULL,
		      rw ? "set the flags of" : "make read-only");
	close(fd);
}

static void do_binds(void)
{
	int i;

	for (i = 0; i < nbinds; i++) {
		struct bind *b = &binds[i];

		mkdir_p(b->dst);
		bind_and_flag(b->fd, b->dst, b->rw, b->noexec);
	}
}

static void make_dev(void)
{
	int i;

	cover(SB_DEV, MS_NOSUID | MS_NOEXEC, "mode=0755,size=64k,nr_inodes=256");
	for (i = 0; i < nnodes; i++) {
		char path[PATH_MAX], *slash;

		snprintf(path, sizeof(path), SB_DEV "/%s", nodes[i].name);
		slash = strrchr(path, '/');
		*slash = 0;
		mkdir_p(path);
		*slash = '/';
		/* 0600 and the app's own: /dev/snd is root:audio on the
		 * console, which a bind would keep out of reach */
		if (mknod(path, S_IFCHR | 0600, nodes[i].rdev))
			fail("make the device node %s", path);
		if (chown(path, APP_UID, APP_GID))
			fail("give %s to the app", path);
	}
	if (symlink("/proc/self/fd", SB_DEV "/fd") ||
	    symlink("/proc/self/fd/0", SB_DEV "/stdin") ||
	    symlink("/proc/self/fd/1", SB_DEV "/stdout") ||
	    symlink("/proc/self/fd/2", SB_DEV "/stderr"))
		fail("make the links in " SB_DEV);
	mkdir_p(SB_DEV "/shm");
	mount_or_fail("tmpfs", SB_DEV "/shm", "tmpfs",
		      MS_NOSUID | MS_NODEV | MS_NOEXEC, "mode=1777,size=1m",
		      "mount");
	make_ro(SB_DEV, MS_NOSUID | MS_NOEXEC);
}

/* ------------------------------------------------------------ the app */

static char env_theme[32], env_xlang[32];
static char env_home[PATH_MAX], env_id[64], env_areas[256], env_lang[48],
	    env_dir[PATH_MAX];

/* LANG passes only as a plain locale name */
static void keep_lang(void)
{
	const char *l = getenv("LANG");
	size_t i, n;

	if (!l)
		return;
	n = strlen(l);
	if (!n || n > 32)
		return;
	for (i = 0; i < n; i++)
		if (!((l[i] >= 'a' && l[i] <= 'z') || (l[i] >= 'A' && l[i] <= 'Z') ||
		      (l[i] >= '0' && l[i] <= '9') ||
		      l[i] == '_' || l[i] == '.' || l[i] == '-' || l[i] == '@'))
			return;
	snprintf(env_lang, sizeof(env_lang), "LANG=%s", l);
}

/* The box's /run/x7-display.req: brightness for "settings", and active=1
 * for "input" (an app reading the raw pad, or holding it, takes the
 * presses x7-hwmon counts as activity: it says so instead) */
static int has_request_file(void)
{
	/* (a port asks x7-hwmon for nothing: x7-hwmon sees the presses on
	 * the raw pad the virtual one is fed from) */
	return !req.port && (req.settings || req.input);
}

static void build_env(char **envp)
{
	size_t k;
	int n = 0;
	char *p = env_areas;

	/* a root app can reach every area anyway: say so, so x7ui's picker
	 * offers them all */
	p += sprintf(p, "X7_APP_AREAS=");
	for (k = 0; k < NAREAS; k++)
		if (req.area[k] || req.root)
			p += sprintf(p, "%s%s:%s", p[-1] == '=' ? "" : ",",
				     areas[k].name,
				     req.root || req.area[k] == RW ? "rw" : "ro");
	if (req.theme)
		snprintf(env_theme, sizeof(env_theme), "X7_THEME=%s", req.theme);
	if (req.lang)
		snprintf(env_xlang, sizeof(env_xlang), "X7_LANG=%s", req.lang);
	snprintf(env_home, sizeof(env_home), "HOME=" SB_SHARE "/appdata/%s", req.id);
	snprintf(env_dir, sizeof(env_dir), "X7_APP_DIR=" SB_SHARE "/apps/%s", req.id);
	snprintf(env_id, sizeof(env_id), "X7_APP_ID=%s", req.id);
	envp[n++] = req.root ? "PATH=/usr/sbin:/usr/bin:/sbin:/bin" :
			       "PATH=/usr/bin:/bin";
	envp[n++] = env_home;
	envp[n++] = "TMPDIR=/tmp";
	if (env_lang[0])
		envp[n++] = env_lang;
	envp[n++] = env_id;
	envp[n++] = env_dir;
	envp[n++] = env_areas;
	envp[n++] = "X7_UI=/usr/bin/x7ui";
	if (env_theme[0])
		envp[n++] = env_theme;
	if (env_xlang[0])
		envp[n++] = env_xlang;
	if (has_request_file() && !req.root)
		envp[n++] = "X7_DISPLAY_REQ=" SB_RUN "/" REQ_NAME;
	if (req.root)
		envp[n++] = "X7_APP_ROOT=1";
	envp[n] = NULL;
}

/* the pill's colours (x7-launch's X7_OSD_*): exactly six hex digits each,
 * else not passed */
static char env_osd[3][24];

static void keep_osd(void)
{
	static const char *const names[3] = {
		"X7_OSD_FILL", "X7_OSD_TRACK", "X7_OSD_TEXT"
	};
	int i;

	for (i = 0; i < 3; i++) {
		const char *v = getenv(names[i]);

		if (v && strlen(v) == 6 && strspn(v, "0123456789abcdefABCDEF") == 6)
			snprintf(env_osd[i], sizeof(env_osd[i]), "%s=%s", names[i], v);
	}
}

/*
 * TreeFrogUI's framebuffer mapping is ordinary uncached memory. A launcher
 * script's program may map /dev/fb0 itself and copy its rows in with
 * memcpy (PICO-8's pico8_emu does); on this console memcpy into the
 * write-combined mapping corrupts words (docs/HARDWARE.md "Display").
 * While a launcher script's box runs, the screen is therefore mapped
 * uncached (mmap_wc off), and the switch's previous value is put back
 * when the box ends. A kernel without the switch (or a test build with no
 * file) leaves nothing to do.
 */
static int wc_fd = -1, wc_off;
static char wc_orig;

static void wc_open(void)
{
	int e;

	if (req.port != PORT_SCRIPT)
		return;
	wc_fd = open(SB_WC_PARAM, O_RDWR | O_CLOEXEC);
	if (wc_fd < 0) {
		if (errno != ENOENT)
			fprintf(stderr, "x7-sandbox: %s: cannot open the screen's "
				"mmap_wc switch " SB_WC_PARAM ": %s\n",
				app_id, strerror(errno));
		return;
	}
	errno = 0;
	if (read(wc_fd, &wc_orig, 1) != 1) {
		e = errno;
		fprintf(stderr, "x7-sandbox: %s: cannot read the screen's mmap_wc "
			"switch: %s\n", app_id, e ? strerror(e) : "empty file");
		close(wc_fd);
		wc_fd = -1;
	}
}

static void wc_uncached(void)
{
	if (wc_fd < 0)
		return;
	if (pwrite(wc_fd, "0", 1, 0) == 1) {
		wc_off = 1;
		fprintf(stderr, "x7-sandbox: %s: the screen maps uncached "
			"(TreeFrogUI's framebuffer) while the launcher script runs\n",
			app_id);
	} else {
		fprintf(stderr, "x7-sandbox: %s: cannot turn the screen's "
			"write-combining off (mmap_wc): %s\n", app_id,
			strerror(errno));
	}
}

static void wc_restore(void)
{
	if (wc_fd < 0)
		return;
	if (wc_off) {
		ssize_t r = pwrite(wc_fd, &wc_orig, 1, 0);

		if (r != 1)
			fprintf(stderr, "x7-sandbox: %s: cannot put the screen's "
				"mmap_wc back: %s\n", app_id,
				(r < 0) ? strerror(errno) : "short write");
	}
	close(wc_fd);
	wc_fd = -1;
	wc_off = 0;
}

static char env_pid[64], env_pdir[PATH_MAX + 16], env_sdir[PATH_MAX + 16],
	    env_phome[sizeof(port_home) + 8];

/* does the table set NAME (the first n bytes of a NAME=VALUE)? */
static int table_sets(const char *name)
{
	size_t n = strcspn(name, "=");
	int i;

	for (i = 0; i < req.nenv; i++)
		if (!strncmp(req.envs[i], name, n) && req.envs[i][n] == '=')
			return 1;
	return 0;
}

/* a port's environment: no more than this, whatever started us */
static void build_port_env(char **envp)
{
	int n = 0, i;

	snprintf(env_pid, sizeof(env_pid), "X7_PORT_ID=%s", req.id);
	snprintf(env_pdir, sizeof(env_pdir), "X7_PORT_DIR=%s", port_dir);
	snprintf(env_sdir, sizeof(env_sdir), "X7_SAVE_DIR=%s", saves_dir);
	/* RetroArch's home: the save folder (it writes nothing there
	 * through HOME: its paths are set); a native port's: open_port()'s;
	 * a launcher script's: the card (open_script()) */
	snprintf(env_phome, sizeof(env_phome), "HOME=%s",
		 req.port == PORT_LIBRETRO ? saves_dir : port_home);
	envp[n++] = "PATH=/usr/bin:/bin";
	envp[n++] = env_phome;
	envp[n++] = "TMPDIR=/tmp";
	if (env_lang[0] && !table_sets("LANG="))
		envp[n++] = env_lang;
	envp[n++] = env_pid;
	/* (a script has no folder of its own) */
	if (req.port != PORT_SCRIPT)
		envp[n++] = env_pdir;
	envp[n++] = env_sdir;
	/* a restarted RetroArch's default config: in the box's /run, built
	 * from the filtered config (put_restart_config()) - never in the
	 * port's own save folder, where its code could read it for good */
	if (req.port == PORT_LIBRETRO)
		envp[n++] = "XDG_CONFIG_HOME=" SB_RUN "/" XDG_NAME;
	if (req.port != PORT_LIBRETRO) {
		/* TreeFrogUI's driver interface, preloaded so that the
		 * buttons' shared word exists before the port's main(); SDL
		 * only for timers, surfaces and fonts. No library path: the
		 * system's SDL_ttf wins over a copy in the port's folder
		 * (the binaries have no RUNPATH). A launcher script's
		 * programs are not preloaded: cubevol serves the buttons
		 * for the whole script (and many of its programs are
		 * static, which a preload cannot reach) */
		envp[n++] = "TF_DRIVER=" SB_TFDRIVER;
		if (req.port == PORT_NATIVE)
			envp[n++] = "LD_PRELOAD=" SB_TFDRIVER;
		envp[n++] = "SDL_VIDEODRIVER=dummy";
		envp[n++] = "SDL_AUDIODRIVER=dummy";
		envp[n++] = "SDL_NOMOUSE=1";
		/* SDL2 turns SIGTERM into an SDL_QUIT event a port may
		 * ignore: with this it keeps the default action, so the
		 * frontend's SIGTERM ends the port */
		envp[n++] = "SDL_NO_SIGNAL_HANDLERS=1";
		for (i = 0; i < req.nenv; i++)
			envp[n++] = (char *)req.envs[i];
	}
	for (i = 0; i < 3; i++)
		if (env_osd[i][0])
			envp[n++] = env_osd[i];
	envp[n] = NULL;
}

static void reset_signals(void)
{
	sigset_t none;
	int s;

	for (s = 1; s < NSIG; s++)
		signal(s, SIG_DFL);	/* EINVAL for KILL/STOP and gaps: fine */
	sigemptyset(&none);
	sigprocmask(SIG_SETMASK, &none, NULL);
}

static void close_others(void)
{
	int fd;

	if (!close_range(3, ~0U, 0))
		return;
	for (fd = 3; fd < 1024; fd++)
		close(fd);
}

/* a port: its program with its arguments, or RetroArch with its core and
 * content, the configs in the box's /run */
static void exec_port(void)
{
	static char path[PATH_MAX], core[PATH_MAX], content[PATH_MAX];
	char *argv[PORT_ARGS_MAX + 12], *envp[PORT_ENV_MAX + 24];
	int i, n = 0;

	build_port_env(envp);
	if (req.port == PORT_SCRIPT) {
		/* cubevol serves the buttons while the script runs and ends
		 * with it; the script as the card shows it, read-only */
		snprintf(path, sizeof(path), "%s", SB_CUBEVOL);
		snprintf(content, sizeof(content), SB_MNT "/sdcard/roms/ports/%s",
			 req.entry);
		argv[n++] = path;
		argv[n++] = "--";
		argv[n++] = SB_SHELL;
		argv[n++] = content;
	} else if (req.port == PORT_NATIVE) {
		snprintf(path, sizeof(path), "%s/%s", port_dir, req.entry);
		argv[n++] = path;
		for (i = 0; i < req.nargs; i++)
			argv[n++] = req.args[i];
	} else {
		snprintf(path, sizeof(path), "%s", SB_RETROARCH);
		snprintf(core, sizeof(core), "%s/%s", port_dir, req.entry);
		argv[n++] = path;
		argv[n++] = "--verbose";
		argv[n++] = "--config";
		argv[n++] = SB_RUN "/" RA_CFG_NAME;
		argv[n++] = "--appendconfig";
		argv[n++] = SB_USRSHARE "/x7game/retroarch-fixed.cfg|"
			    SB_RUN "/" PORT_CFG_NAME;
		argv[n++] = "-L";
		argv[n++] = core;
		if (req.nargs) {
			snprintf(content, sizeof(content), "%s/%s", port_dir,
				 req.args[0]);
			argv[n++] = content;
		}
	}
	argv[n] = NULL;
	reset_signals();
	close_others();
	execve(path, argv, envp);
	fprintf(stderr, "x7-sandbox: %s: cannot start %s: %s\n",
		req.id, path, strerror(errno));
	_exit(EXIT_EXEC);
}

static void exec_app(void)
{
	char path[PATH_MAX], *argv[ARGS_MAX + 2], *envp[16];
	int i;

	if (req.port)
		exec_port();
	snprintf(path, sizeof(path), SB_SHARE "/apps/%s/%s", req.id, req.entry);
	argv[0] = path;
	for (i = 0; i < req.nargs; i++)
		argv[i + 1] = req.args[i];
	argv[req.nargs + 1] = NULL;
	build_env(envp);
	reset_signals();
	close_others();
	execve(path, argv, envp);
	fprintf(stderr, "x7-sandbox: %s: cannot start %s: %s\n",
		req.id, req.entry, strerror(errno));
	_exit(EXIT_EXEC);
}

/* Read back what the kernel says the app is: a uid that did not change or
 * a capability that stayed would be a box with a hole in it. */
static void verify_creds(void)
{
	char uid[64], gid[64], groups[32];
	const char *const want[] = {
		uid, gid, groups,
		"CapInh:\t0000000000000000\n",
		"CapPrm:\t0000000000000000\n",
		"CapEff:\t0000000000000000\n",
		"CapAmb:\t0000000000000000\n",
		"NoNewPrivs:\t1\n",
	};
	char buf[4096];
	ssize_t n;
	size_t i;
	int fd;

	snprintf(uid, sizeof(uid), "Uid:\t%d\t%d\t%d\t%d\n",
		 APP_UID, APP_UID, APP_UID, APP_UID);
	snprintf(gid, sizeof(gid), "Gid:\t%d\t%d\t%d\t%d\n",
		 APP_GID, APP_GID, APP_GID, APP_GID);
	snprintf(groups, sizeof(groups), "Groups:\t%d", APP_GID);
	fd = open(SB_PROC "/self/status", O_RDONLY | O_CLOEXEC);
	if (fd < 0)
		fail("read " SB_PROC "/self/status");
	n = read(fd, buf, sizeof(buf) - 1);
	close(fd);
	if (n <= 0)
		fail("read " SB_PROC "/self/status");
	buf[n] = 0;
	errno = 0;
	for (i = 0; i < sizeof(want) / sizeof(want[0]); i++) {
		char *at = strstr(buf, want[i]);

		/* "Groups:\t1000" must be the whole line (one group) */
		if (at && want[i] == groups) {
			at += strlen(want[i]);
			while (*at == ' ')
				at++;
			if (*at != '\n')
				at = NULL;
		}
		if (!at)
			fail("confirm the app's identity (%.*s)",
			     (int)strcspn(want[i], ":"), want[i]);
	}
}

static int oom_first(void)
{
	int fd = open(SB_PROC "/self/oom_score_adj", O_WRONLY | O_CLOEXEC);
	int ok;

	if (fd < 0)
		return -1;
	ok = write(fd, "1000\n", 5) == 5;
	close(fd);
	return ok ? 0 : -1;
}

/*
 * The frontend's in-game menu and x7-hwmon's standby stop an app (or a
 * port) with kill(-pid, SIGSTOP), the process group x7-sandbox leads, and
 * SIGSTOP cannot be caught or ignored. A process that left the group
 * (setsid, setpgid) would be out of reach of that. There is no cgroup
 * freezer on this kernel and the box's process 1 is stopped with the rest,
 * so the way out is closed instead: setsid() and setpgid() (setpgrp() is
 * the same call) fail with EPERM for everything in the box, and so does
 * the same call in any process it starts (a seccomp filter, inherited;
 * no_new_privs is on). A call from another ABI (32-bit on a 64-bit
 * kernel) is refused whole. A --root app is outside the box and the
 * filter: root can do what it likes.
 *
 * The same filter refuses perf_event_open() with EPERM: the performance
 * counters (docs/PERF-HARNESS.md) are for x7-perfstat, which runs outside
 * the box as root; a port or an app has no use for them, and a process that
 * can count its own cache misses can time other processes' secrets.
 *
 * It refuses io_uring the same way: with IORING_SETUP_SQPOLL the
 * submission happens on a kernel worker of the ring's own, not under
 * this filter, and the ring's operations are calls the kernel itself
 * would perform -- a hole exactly where the refusals above are. The
 * kernel keyring is closed too (keyctl, add_key, request_key): a port
 * has no use for it, and a key is a place the kernel keeps bytes, so
 * an exploit can leave its payload there and read it back later.
 */
#if defined(__x86_64__)
#define SB_AUDIT_ARCH	AUDIT_ARCH_X86_64
#elif defined(__mips__) && defined(__MIPSEL__) && _MIPS_SIM == _MIPS_SIM_ABI32
#define SB_AUDIT_ARCH	AUDIT_ARCH_MIPSEL
#elif defined(__aarch64__)
#define SB_AUDIT_ARCH	AUDIT_ARCH_AARCH64
#elif defined(__i386__)
#define SB_AUDIT_ARCH	AUDIT_ARCH_I386
#elif defined(__arm__)
#define SB_AUDIT_ARCH	AUDIT_ARCH_ARM
#else
#error "no seccomp architecture for the process-group filter: add one"
#endif

static void __attribute__((unused)) keep_in_group(void)
{
	struct sock_filter f[] = {
		BPF_STMT(BPF_LD | BPF_W | BPF_ABS,
			 offsetof(struct seccomp_data, arch)),
		BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SB_AUDIT_ARCH, 1, 0),
		BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_KILL),
		BPF_STMT(BPF_LD | BPF_W | BPF_ABS,
			 offsetof(struct seccomp_data, nr)),
#ifdef __x86_64__
		/* the x32 ABI shares the arch value: its numbers have this bit */
		BPF_JUMP(BPF_JMP | BPF_JGE | BPF_K, 0x40000000u, 0, 1),
		BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_KILL),
#endif
		BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_setsid, 9, 0),
		BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_setpgid, 8, 0),
		BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_perf_event_open, 7, 0),
		BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_io_uring_setup, 6, 0),
		BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_io_uring_enter, 5, 0),
		BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_io_uring_register, 4, 0),
		BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_keyctl, 3, 0),
		BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_add_key, 2, 0),
		BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_request_key, 1, 0),
		BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
		BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | EPERM),
	};
	struct sock_fprog prog = { .len = sizeof(f) / sizeof(f[0]), .filter = f };

	if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) ||
	    prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &prog))
		fail("keep the app in its process group (seccomp)");
}

/*
 * The control node the sound needs is a state of the console: through it
 * a process can write "Master Playback Volume" (the level x7-hwmon keeps,
 * the card's only control), lock the element against other control files'
 * writes (SNDRV_CTL_IOCTL_ELEM_LOCK has no capability check, so x7-hwmon's
 * volume would fail with EPERM for as long as the box ran), or add a
 * control of its own -- and what it changed would stay after the box.
 * A box that holds the node only because its sound needs it (sound_nodes())
 * gets this second filter stacked under the group's one: every filter must
 * allow. The filter cannot tell descriptors apart, so it goes by the
 * ioctl's request: every type but the control's ('U', the low byte of
 * request >> 8) is allowed whole -- the pcm's own ioctls are type 'A', the
 * timer's 'T', and input, fb and terminal ioctls a port may need -- while
 * a 'U' request must be one of the reads and asks that opening and using a
 * pcm costs (alsa-lib 1.2.8 calls PVERSION in snd_ctl_hw_open() and
 * PCM_PREFER_SUBDEVICE in snd_ctl_pcm_prefer_subdevice(); the list also
 * keeps the reads of a mixer client working). Anything else, including a
 * struct-size change of a newer UAPI (compared on request & 0xffff, the
 * type and the number), fails with EPERM before the driver sees it. An app
 * with the settings permission is granted the node to change the volume
 * and is not put under this filter; a --root app is outside every filter
 * anyway.
 */
static void __attribute__((unused)) keep_mixer_readonly(void)
{
/* the allowed 'U' requests below (MIXER_U_N of them); the jump of the i-th
 * one (0-based) to the allow return is MIXER_U_N - i */
#define MIXER_U_N	11
	struct sock_filter f[] = {
		BPF_STMT(BPF_LD | BPF_W | BPF_ABS,
			 offsetof(struct seccomp_data, arch)),
		BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SB_AUDIT_ARCH, 1, 0),
		BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_KILL),
		BPF_STMT(BPF_LD | BPF_W | BPF_ABS,
			 offsetof(struct seccomp_data, nr)),
#ifdef __x86_64__
		/* the x32 ABI shares the arch value: its numbers have this
		 * bit (the group's filter refuses it too; this filter
		 * stands on its own) */
		BPF_JUMP(BPF_JMP | BPF_JGE | BPF_K, 0x40000000u, 0, 1),
		BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_KILL),
#endif
		/* (the MIPS arch value does not tell o32 from n32 or n64:
		 * moot on the console's 32-bit kernel, where no 64-bit ABI
		 * number can come up) */
		/* not an ioctl at all: allow */
		BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_ioctl, 0,
			 7 + MIXER_U_N),
		BPF_STMT(BPF_LD | BPF_W | BPF_ABS,
			 offsetof(struct seccomp_data, args[1])),
		/* the request's type byte: not a control's ('U')? allow */
		BPF_STMT(BPF_ALU | BPF_RSH | BPF_K, 8),
		BPF_STMT(BPF_ALU | BPF_AND | BPF_K, 0xff),
		BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, 0x55, 0, 3 + MIXER_U_N),
		BPF_STMT(BPF_LD | BPF_W | BPF_ABS,
			 offsetof(struct seccomp_data, args[1])),
		/* the request on 16 bits (type and number) */
		BPF_STMT(BPF_ALU | BPF_AND | BPF_K, 0xffff),
		BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K,
			 SNDRV_CTL_IOCTL_PVERSION & 0xffff, MIXER_U_N, 0),
		BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K,
			 SNDRV_CTL_IOCTL_CARD_INFO & 0xffff, MIXER_U_N - 1, 0),
		BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K,
			 SNDRV_CTL_IOCTL_ELEM_LIST & 0xffff, MIXER_U_N - 2, 0),
		BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K,
			 SNDRV_CTL_IOCTL_ELEM_INFO & 0xffff, MIXER_U_N - 3, 0),
		BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K,
			 SNDRV_CTL_IOCTL_ELEM_READ & 0xffff, MIXER_U_N - 4, 0),
		BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K,
			 SNDRV_CTL_IOCTL_TLV_READ & 0xffff, MIXER_U_N - 5, 0),
		BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K,
			 SNDRV_CTL_IOCTL_PCM_NEXT_DEVICE & 0xffff,
			 MIXER_U_N - 6, 0),
		BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K,
			 SNDRV_CTL_IOCTL_PCM_INFO & 0xffff, MIXER_U_N - 7, 0),
		BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K,
			 SNDRV_CTL_IOCTL_PCM_PREFER_SUBDEVICE & 0xffff,
			 MIXER_U_N - 8, 0),
		BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K,
			 SNDRV_CTL_IOCTL_SUBSCRIBE_EVENTS & 0xffff,
			 MIXER_U_N - 9, 0),
		BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K,
			 SNDRV_CTL_IOCTL_POWER_STATE & 0xffff, 1, 0),
		BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | EPERM),
		BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
	};
	struct sock_fprog prog = { .len = sizeof(f) / sizeof(f[0]), .filter = f };

	if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) ||
	    prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &prog))
		fail("keep the sound controls read-only (seccomp)");
#undef MIXER_U_N
}

/* the app's process: drop to "apps", then exec */
static void __attribute__((noreturn)) run_app(void)
{
	gid_t g = APP_GID;
	uid_t ru, eu, su;
	gid_t rg, eg, sg;
	struct rlimit core = { 0, 0 }, nproc = { NPROC_MAX, NPROC_MAX };
	char home[PATH_MAX];

	if (setrlimit(RLIMIT_CORE, &core) || setrlimit(RLIMIT_NPROC, &nproc))
		fail("set the process limits");
	/* when memory runs out, the app goes first, not the frontend or
	 * x7-hwmon (an app cannot lower this again without root) */
	if (oom_first())
		fail("make the app the first to go when memory runs out");
	if (setgroups(1, &g))
		fail("set the groups");
	if (setresgid(APP_GID, APP_GID, APP_GID))
		fail("set the group id");
	if (setresuid(APP_UID, APP_UID, APP_UID))
		fail("set the user id");
	if (getresuid(&ru, &eu, &su) || getresgid(&rg, &eg, &sg) ||
	    ru != APP_UID || eu != APP_UID || su != APP_UID ||
	    rg != APP_GID || eg != APP_GID || sg != APP_GID) {
		errno = EPERM;
		fail("drop root");
	}
	verify_creds();
#ifndef SB_TEST_NO_SECCOMP	/* (the tests prove theirs would notice) */
	/* the sound's control node is read-only for whatever holds it only
	 * because its sound needs it (see sound_nodes()) */
	if (req.audio && !req.settings)
		keep_mixer_readonly();
	keep_in_group();
#endif
	/* a port works in its own folder (its files are relative to it), or
	 * where the table says, inside it */
	if (req.port)
		snprintf(home, sizeof(home), "%s", port_cwd);
	else
		snprintf(home, sizeof(home), SB_SHARE "/appdata/%s", req.id);
	if (chdir(home))
		fail("enter %s", home);
	umask(022);
	exec_app();
	_exit(EXIT_EXEC);
}

/* ------------------------------------------- process 1 of the namespace */

/*
 * Requests from the app for x7-hwmon: it writes into its own
 * /run/x7-display.req (a file in the box), and this copies what it may ask,
 * checked, into the real /run/x7-display.req.app (x7-hwmon takes only these
 * two keys from it): brightness=10..255 with "settings",
 * active=1 (resets the idle timers) with "input", at most once a second.
 * The display timers are not an app's business. The real /run never
 * enters the box: it holds other programs' requests and the in-game
 * command channel.
 */
static int run_dir = -1;
static int last_bright = -1;		/* sent; x7-hwmon may not have it yet */
static long long active_sent = -1000000;	/* ms */

#define ACTIVE_EVERY_MS	1000

static long long mono_ms(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec * 1000LL + ts.tv_nsec / 1000000;
}

/* a "key=<number>" line; -1 if it is not one */
static long num_of(const char *line, const char *key)
{
	size_t k = strlen(key);
	char *end;
	long v;

	if (strncmp(line, key, k) || line[k] != '=')
		return -1;
	errno = 0;
	v = strtol(line + k + 1, &end, 10);
	if (errno || end == line + k + 1 || (*end && *end != '\r') || v < 0)
		return -1;
	return v;
}

static void relay_request(void)
{
	/* the version last read */
	static char seen_buf[256];
	static ssize_t seen_n = -1;
	static struct timespec seen_at;
	struct stat st;
	char buf[256], out[48], *line, *p;
	int fd, bright = -1, active = 0, len;
	long long now = mono_ms();
	ssize_t n;

	/* Only read, never written or emptied: closing a descriptor opened
	 * for writing would be another IN_CLOSE_WRITE (this loop would wake
	 * itself for good), and truncate() waits up to 45 s for a lease the
	 * app may hold on its own file (O_NONBLOCK makes open() say so
	 * instead). What was relayed is known by its time stamp and bytes: a
	 * close that changed nothing is not relayed twice, while the same
	 * text written again (a new time stamp) or new text written within
	 * one clock tick (new bytes) is. (The app cannot swap the file: /run
	 * in the box is not writable for it.) */
	fd = open(SB_RUN "/" REQ_NAME, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
	if (fd < 0)
		return;
	n = fstat(fd, &st) ? -1 : read(fd, buf, sizeof(buf) - 1);
	close(fd);
	if (n < 0 || (n == seen_n && !memcmp(buf, seen_buf, n) &&
		      st.st_mtim.tv_sec == seen_at.tv_sec &&
		      st.st_mtim.tv_nsec == seen_at.tv_nsec))
		return;
	seen_n = n;
	memcpy(seen_buf, buf, n);
	seen_at = st.st_mtim;
	if (!n)
		return;
	buf[n] = 0;
	for (p = buf; (line = strsep(&p, "\n")) != NULL; ) {
		long v;

		if (req.settings && (v = num_of(line, "brightness")) >= 10 && v <= 255)
			bright = (int)v;
		else if (req.input && num_of(line, "active") == 1)
			active = 1;
	}
	if (active && now - active_sent < ACTIVE_EVERY_MS)
		active = 0;
	/* a brightness sent earlier and not taken yet would be lost under
	 * this new file: send it again */
	if (bright < 0 && last_bright >= 0 && !faccessat(run_dir, RELAY_NAME, F_OK, 0))
		bright = last_bright;
	if (bright < 0 && !active)
		return;
	len = 0;
	if (bright >= 0)
		len += snprintf(out + len, sizeof(out) - len, "brightness=%d\n", bright);
	if (active)
		len += snprintf(out + len, sizeof(out) - len, "active=1\n");
	if (write_at(run_dir, RELAY_NAME ".tmp", out, (size_t)len, 0644, 0)) {
		unlinkat(run_dir, RELAY_NAME ".tmp", 0);
		return;
	}
	if (renameat(run_dir, RELAY_NAME ".tmp", run_dir, RELAY_NAME)) {
		unlinkat(run_dir, RELAY_NAME ".tmp", 0);
		return;
	}
	if (active)
		active_sent = now;
	if (bright >= 0)
		last_bright = bright;
}

/*
 * The volume/brightness pill's state for x7ui (it draws the pill while a
 * dialog is up): x7-hwmon writes /run/x7-overlay.state with temp + rename,
 * so a bind of the file would keep showing the first version, and binding
 * /run itself would bring the other programs' files in. Process 1 copies
 * the file's bytes into the box's /run whenever x7-hwmon replaces it: the
 * app gets a read-only copy (root's file in root's directory) and nothing
 * else of the real /run.
 */
static void copy_overlay(void)
{
	char buf[256];
	ssize_t n;
	int fd;

	fd = openat(run_dir, OVL_NAME, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
	if (fd < 0)
		return;
	n = read(fd, buf, sizeof(buf));
	close(fd);
	if (n <= 0)
		return;
	if (write_at(AT_FDCWD, SB_RUN "/" OVL_NAME ".new", buf, (size_t)n, 0644, 0)) {
		unlink(SB_RUN "/" OVL_NAME ".new");
		return;
	}
	if (rename(SB_RUN "/" OVL_NAME ".new", SB_RUN "/" OVL_NAME))
		unlink(SB_RUN "/" OVL_NAME ".new");
}

/*
 * A libretro port: RetroArch (code from the card runs in it) describes the
 * running game for the in-game menu in the box's /run, and the frontend,
 * root, reads the real /run. Process 1 copies what may pass: from
 * x7-emu.info "emu=retroarch", a "state=" printf pattern (the frontend
 * fills in the slot number: exactly one %d, every other % doubled) and a
 * "cheats=" path, both in the port's save folder with no "." or ".."; from
 * x7-emu.cheats the lines "<index> TAB <0|1> TAB <text>", control
 * characters made spaces. A file too big, or gone, is gone outside too.
 */
static int under_saves(const char *v)
{
	size_t n = strlen(saves_dir);
	const char *p;

	if (strncmp(v, saves_dir, n) || v[n] != '/' || strlen(v) >= PATH_MAX)
		return 0;
	for (p = v + n; *p == '/'; ) {
		size_t len = strcspn(p + 1, "/");

		if (!len || (len == 1 && p[1] == '.') ||
		    (len == 2 && p[1] == '.' && p[2] == '.'))
			return 0;
		p += 1 + len;
	}
	return 1;
}

static int one_slot_pattern(const char *v)
{
	int slots = 0;

	for (; *v; v++) {
		if (*v != '%')
			continue;
		if (v[1] == '%')
			v++;
		else if (v[1] == 'd')
			slots++, v++;
		else
			return 0;
	}
	return slots == 1;
}

/* write len bytes of buf as the real /run's name (temp + rename) */
static void put_real_run(const char *name, const char *buf, size_t len)
{
	char tmp[64];

	snprintf(tmp, sizeof(tmp), "%s.relay", name);
	if (write_at(run_dir, tmp, buf, len, 0644, 0) ||
	    renameat(run_dir, tmp, run_dir, name))
		unlinkat(run_dir, tmp, 0);
}

static void relay_emu_file(const char *name, size_t max, int cheats)
{
	char path[PATH_MAX], *in, *out, *line, *p;
	size_t len, o = 0;
	int fd;

	snprintf(path, sizeof(path), SB_RUN "/%s", name);
	fd = open(path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
	in = slurp(fd, max, &len);
	if (fd >= 0)
		close(fd);
	if (!in) {
		/* gone, or nothing that may pass: none outside either */
		unlinkat(run_dir, name, 0);
		return;
	}
	in[len] = 0;
	out = malloc(len + 1);
	if (!out) {
		free(in);
		return;
	}
	for (p = in; (line = strsep(&p, "\n")) != NULL; ) {
		size_t n = strlen(line), i;
		int keep = 0;

		if (n && line[n - 1] == '\r')
			line[--n] = 0;
		if (cheats) {
			/* "<index>\t<0|1>\t<text>" */
			size_t d = strspn(line, "0123456789");

			keep = d >= 1 && d <= 6 && line[d] == '\t' &&
			       (line[d + 1] == '0' || line[d + 1] == '1') &&
			       line[d + 2] == '\t';
			/* the text: one field, so no tab either */
			for (i = d + 3; keep && i < n; i++)
				if ((unsigned char)line[i] < 0x20 || line[i] == 0x7f)
					line[i] = ' ';
		} else {
			for (i = 0; i < n; i++)
				if ((unsigned char)line[i] < 0x20 || line[i] == 0x7f)
					break;
			if (i < n)
				continue;
			keep = !strcmp(line, "emu=retroarch") ||
			       (!strncmp(line, "state=", 6) && under_saves(line + 6) &&
				one_slot_pattern(line + 6)) ||
			       (!strncmp(line, "cheats=", 7) && under_saves(line + 7) &&
				!strchr(line + 7, '%'));
		}
		if (!keep)
			continue;
		memcpy(out + o, line, n);
		o += n;
		out[o++] = '\n';
	}
	put_real_run(name, out, o);
	free(in);
	free(out);
}

/* write all of buf on fd 1, the log x7-sandbox was started with; a write
 * that fails or makes no progress (write() returning 0) ends it */
static void emit_log(const char *buf, size_t len)
{
	size_t o = 0;
	ssize_t n;

	while (o < len) {
		n = write(1, buf + o, len - o);
		if (n <= 0) {
			if (n < 0 && errno == EINTR)
				continue;
			return;
		}
		o += (size_t)n;
	}
}

/*
 * The app's stdout and stderr never reach the log x7-launch started
 * x7-sandbox with: they are a file in the box's /tmp (APPLOG_NAME), which
 * the app holds and process 1 holds open too. Without that, a box with no
 * storage grant could fill the card's last-game.log through the descriptors
 * it inherits, and empty it through /proc/self/fd/1 (L1). What it wrote
 * comes out here when app ends, the last APPLOG_MAX bytes of it, so a box
 * that floods its own log cannot flood the card's, and what matters most
 * - the crash trace, at the end - is what survives the cut; it is not a
 * live tail, which a log that cannot be written faster than the app
 * writes needs anyway.
 */
static void relay_app_log(int fd)
{
	static const char head[] = "\n--- the app's own stdout and stderr ---\n";
	static char buf[4096];
	struct stat st;
	off_t start, end, off;
	ssize_t n;

	if (fd < 0 || fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size <= 0)
		return;
	end = st.st_size;
	start = end > APPLOG_MAX ? end - APPLOG_MAX : 0;
	emit_log(head, sizeof(head) - 1);
	if (start) {
		char cut[128];
		int m;

		m = snprintf(cut, sizeof(cut),
			     "--- (the first %lld bytes of the app's log "
			     "are not here) ---\n", (long long)start);
		if (m > 0 && (size_t)m < sizeof(cut))
			emit_log(cut, (size_t)m);
	}
	for (off = start; off < end; off += n) {
		size_t want = sizeof(buf);

		if ((off_t)want > end - off)
			want = (size_t)(end - off);
		n = pread(fd, buf, want, off);
		if (n <= 0)
			break;
		emit_log(buf, (size_t)n);
	}
}

/* what the queued inotify events ask for: *req the app's request file
 * (watch wd_req, -1 without one), *ovl the pill's state in the real /run
 * (watch wd_run, -1 for a port), *emu the libretro port's files in the
 * box's /run (watch wd_box, -1 without; bit 1 the info, bit 2 the cheats) */
static void take_events(int ifd, int wd_req, int wd_run, int wd_box, int *req,
			int *ovl, int *emu)
{
	char ev[2048] __attribute__((aligned(__alignof__(struct inotify_event))));
	ssize_t n;

	while ((n = read(ifd, ev, sizeof(ev))) > 0) {
		char *p = ev;

		while (p < ev + n) {
			struct inotify_event *e = (struct inotify_event *)p;

			if (e->mask & IN_Q_OVERFLOW) {
				/* events were lost: do all. (Its wd is -1,
				 * as wd_req's without a request file, so
				 * this is tested first.) */
				*req = wd_req >= 0;
				*ovl = wd_run >= 0;
				*emu = wd_box >= 0 ? 3 : 0;
			} else if (wd_req >= 0 && e->wd == wd_req) {
				*req = 1;
			} else if (wd_run >= 0 && e->wd == wd_run && e->len &&
				   !strcmp(e->name, OVL_NAME)) {
				*ovl = 1;
			} else if (wd_box >= 0 && e->wd == wd_box && e->len) {
				if (!strcmp(e->name, INFO_NAME))
					*emu |= 1;
				else if (!strcmp(e->name, CHEATS_NAME))
					*emu |= 2;
			}
			p += sizeof(*e) + e->len;
		}
	}
}

static void __attribute__((noreturn))
ns_init(sigset_t *fwd, int status_w, int life_r)
{
	struct pollfd pfd[3];
	int sfd, ifd, wd_req = -1, wd_run = -1, wd_box = -1, st, logfd;
	char runpath[64];
	pid_t app;

	/* The parent's death (also SIGKILL) ends the box. A death before
	 * this line is seen on the life pipe: getppid() cannot tell, it is
	 * 0 for every parent outside a new PID namespace. */
	if (prctl(PR_SET_PDEATHSIG, SIGKILL))
		fail("follow x7-sandbox's end");
	pfd[0].fd = life_r;
	pfd[0].events = POLLIN;
	if (poll(pfd, 1, 0) != 0)
		_exit(EXIT_BOX);
	if (mount("proc", SB_PROC, "proc", MS_NOSUID | MS_NODEV | MS_NOEXEC, NULL))
		fail("mount the box's " SB_PROC);
	/* blocked, so they queue for the signalfd (SIGCHLD would otherwise
	 * be dropped: its default is to be ignored) */
	sigaddset(fwd, SIGCHLD);
	sigprocmask(SIG_BLOCK, fwd, NULL);
	sfd = signalfd(-1, fwd, SFD_CLOEXEC | SFD_NONBLOCK);
	if (sfd < 0)
		fail("watch the signals");
	ifd = inotify_init1(IN_CLOEXEC | IN_NONBLOCK);
	if (ifd < 0)
		fail("watch the files");
	if (has_request_file()) {
		wd_req = inotify_add_watch(ifd, SB_RUN "/" REQ_NAME, IN_CLOSE_WRITE);
		if (wd_req < 0)
			fail("watch the request file");
	}
	if (!req.port) {
		/* the real /run, through the descriptor opened before the
		 * cover (x7ui draws the pill; a port does not read it) */
		snprintf(runpath, sizeof(runpath), SB_PROC "/self/fd/%d", run_dir);
		wd_run = inotify_add_watch(ifd, runpath, IN_CLOSE_WRITE | IN_MOVED_TO);
		if (wd_run < 0)
			fail("watch " SB_RUN " for " OVL_NAME);
		copy_overlay();
	}
	if (req.port == PORT_LIBRETRO) {
		/* the box's /run, where RetroArch writes for the menu */
		wd_box = inotify_add_watch(ifd, SB_RUN, IN_CLOSE_WRITE | IN_MOVED_TO |
					   IN_MOVED_FROM | IN_DELETE);
		if (wd_box < 0)
			fail("watch the box's " SB_RUN);
	}
	/* The app's log, which its stdout and stderr become: a file in the
	 * box's own /tmp, held open here too, so what the app writes there
	 * only reaches x7-sandbox's log through relay_app_log() below. The
	 * app owns it (it may reopen /dev/stdout, which leads here), and the
	 * box's /tmp is 4 MiB: a flood fills the box's own /tmp, nothing of
	 * the card's. */
	logfd = open(SB_TMP "/" APPLOG_NAME,
		     O_RDWR | O_APPEND | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC,
		     0600);
	if (logfd < 0)
		fail("make the app's log");
	if (fchown(logfd, APP_UID, APP_GID))
		fail("give the app its log");
	app = fork();
	if (app < 0)
		fail("start the app process");
	if (!app) {
		close(sfd);
		close(status_w);
		close(life_r);
		close(ifd);
		close(run_dir);
		if (dup2(logfd, 1) < 0 || dup2(logfd, 2) < 0)
			fail("give the app its log");
		close(logfd);
		run_app();
	}
	pfd[0].fd = sfd;
	pfd[0].events = POLLIN;
	pfd[1].fd = life_r;
	pfd[1].events = POLLIN;
	pfd[2].fd = ifd;
	pfd[2].events = POLLIN;
	for (;;) {
		struct signalfd_siginfo si;
		pid_t pid;

		if (poll(pfd, 3, -1) < 0) {
			if (errno == EINTR)
				continue;
			_exit(EXIT_BOX);
		}
		/* x7-sandbox is gone: so is the app (the kernel ends every
		 * process of the namespace when this one ends) */
		if (pfd[1].revents)
			_exit(EXIT_BOX);
		if (pfd[2].revents) {
			int req = 0, ovl = 0, emu = 0;

			take_events(ifd, wd_req, wd_run, wd_box, &req, &ovl, &emu);
			if (req)
				relay_request();
			if (ovl)
				copy_overlay();
			/* the cheat list first: RetroArch writes it before the
			 * info file, which says it is there */
			if (emu & 2)
				relay_emu_file(CHEATS_NAME, CHEATS_MAX, 1);
			if (emu & 1)
				relay_emu_file(INFO_NAME, INFO_MAX, 0);
		}
		while (read(sfd, &si, sizeof(si)) == sizeof(si)) {
			if (si.ssi_signo != SIGCHLD)
				/* to every process of the app (not to this
				 * one): each gets its chance to save */
				kill(-1, (int)si.ssi_signo);
		}
		while ((pid = waitpid(-1, &st, WNOHANG)) > 0) {
			if (pid != app)
				continue;	/* an orphan of the app */
			/* before the status: x7-sandbox ends when it has it,
			 * and the log is complete when it does */
			relay_app_log(logfd);
			if (write(status_w, &st, sizeof(st)) != sizeof(st))
				_exit(EXIT_BOX);
			_exit(0);
		}
	}
}

/* ------------------------------------------------------------- outside */

/* how a waiting x7-sandbox passes a signal on */
enum {
	PASS_PID,	/* to the one process it waits for (process 1 of the box,
			 * which passes it to every process of the app) */
	PASS_GROUP,	/* to its whole process group: a root app and what it
			 * started, as the box does for a boxed one */
	PASS_SESSION,	/* to the child that started the session, and SIGCONT
			 * to that session's group (the USB shell case) */
};

static volatile pid_t box_pid;
static int pass_how;

static void pass_on(int sig)
{
	int e = errno;

	if (box_pid <= 0)
		return;
	if (pass_how == PASS_GROUP) {
		struct sigaction ign, me;

		/* this process is in the group too: it ignores its own copy.
		 * That works only while the signal is not blocked (a blocked
		 * one is queued even when ignored), hence SA_NODEFER. */
		memset(&ign, 0, sizeof(ign));
		ign.sa_handler = SIG_IGN;
		sigaction(sig, &ign, &me);
		kill(0, sig);
		sigaction(sig, &me, NULL);
	} else if (sig == SIGCONT) {
		kill(-box_pid, SIGCONT);
	} else {
		kill(box_pid, sig);
	}
	errno = e;
}

static const int fwd_sigs[] = {
	SIGTERM, SIGINT, SIGHUP, SIGQUIT, SIGUSR1, SIGUSR2,
};

#define NFWD	(sizeof(fwd_sigs) / sizeof(fwd_sigs[0]))

/* end the same way the app did, so the frontend sees its exit or signal */
static void __attribute__((noreturn)) mirror(int st)
{
	if (WIFEXITED(st))
		_exit(WEXITSTATUS(st));
	if (WIFSIGNALED(st)) {
		int sig = WTERMSIG(st);
		sigset_t none;

		signal(sig, SIG_DFL);
		sigemptyset(&none);
		sigprocmask(SIG_SETMASK, &none, NULL);
		raise(sig);
		_exit(128 + sig);
	}
	_exit(EXIT_BOX);
}

static void open_standard_fds(void)
{
	int fd;

	/* a closed 0, 1 or 2 would be taken by the next open() */
	while ((fd = open("/dev/null", O_RDWR)) >= 0 && fd <= 2)
		;
	if (fd > 2)
		close(fd);
}

/* the card, the app's folder (with its entry checked) and its data folder
 * (made at the first start); returns the card's fd */
static int open_app(int *appfd, int *datafd)
{
	char rel[64];
	int share = open(SB_SHARE, O_PATH | O_DIRECTORY | O_CLOEXEC);

	if (share < 0)
		fail("open " SB_SHARE);
	snprintf(rel, sizeof(rel), "apps/%s", req.id);
	*appfd = open_dir_beneath(share, rel, 0);
	if (*appfd < 0)
		fail("open the app folder " SB_SHARE "/%s", rel);
	check_entry(*appfd);
	snprintf(rel, sizeof(rel), "appdata/%s", req.id);
	*datafd = open_dir_beneath(share, rel, 1);
	if (*datafd < 0)
		fail("open the data folder " SB_SHARE "/%s", rel);
	return share;
}

static int keymap_fd = -1;

static void open_keymap(void)
{
	keymap_fd = open(SB_KEYMAP, O_PATH | O_CLOEXEC);
	if (keymap_fd < 0)
		fail("find " SB_KEYMAP " (TreeFrogUI's keymap, package x7-ports)");
}

/* x7-tfdriver.so, opened before the covers: bound in the box where three
 * ports look for TreeFrogUI's driver */
static int tf_fd = -1;

/*
 * A native port's settings from X7 Game's table: the folders it needs made
 * (in its folder), its working folder (there, it must exist) and HOME: a
 * folder in its own one (made), or the folder itself; a child's (a save
 * profile) is in its save folder instead, so the parent's saves stay the
 * parent's. Nothing is made through a link.
 */
static void native_settings(int portfd, int savesfd)
{
	int i, fd;

	for (i = 0; i < req.nmkdir; i++) {
		size_t h = req.home ? strlen(req.home) : 0;

		fd = open_dir_beneath(portfd, req.mkdirs[i], 1);
		if (fd < 0)
			fail("make %s in the port's folder", req.mkdirs[i]);
		close(fd);
		/* one inside HOME: a child's HOME is in the save folder */
		if (req.profile[0] && h && strcmp(req.home, ".") &&
		    !strncmp(req.mkdirs[i], req.home, h) && req.mkdirs[i][h] == '/') {
			fd = open_dir_beneath(savesfd, req.mkdirs[i], 1);
			if (fd < 0)
				fail("make %s in the port's save folder", req.mkdirs[i]);
			close(fd);
		}
	}
	if (req.cwd) {
		fd = open_dir_beneath(portfd, req.cwd, 0);
		if (fd < 0)
			fail("find the working folder %s", req.cwd);
		close(fd);
		snprintf(port_cwd, sizeof(port_cwd), "%s/%s", port_dir, req.cwd);
	}
	snprintf(port_home, sizeof(port_home), "%s",
		 req.profile[0] ? saves_dir : port_dir);
	if (req.home && strcmp(req.home, ".")) {
		fd = open_dir_beneath(req.profile[0] ? savesfd : portfd, req.home, 1);
		if (fd < 0)
			fail("make the home folder %s", req.home);
		close(fd);
		snprintf(port_home, sizeof(port_home), "%s/%s",
			 req.profile[0] ? saves_dir : port_dir, req.home);
	}
	tf_fd = open(SB_TFDRIVER, O_PATH | O_CLOEXEC);
	if (tf_fd < 0)
		fail("find " SB_TFDRIVER " (the ports' driver, package x7-ports)");
}

/* the port's folder (and the child's private folders in it), kept open for
 * the second place it is bound at: TreeFrogUI's card layout */
static int mnt_port_fd = -1;
static int mnt_priv_fd[PORT_PRIVATE_MAX];

/*
 * TreeFrogUI's card layout, which its ports and cores hard-code (ClassiCube
 * opens /mnt/sdcard/roms/ports/classicube/texpacks/default.zip, Minecraft
 * PE keeps its worlds under /mnt/sdcard/roms/ports/mcpe): a tmpfs over SB_MNT
 * holding only
 *
 *   /mnt/sdcard/roms/ports/<id>  the port's own folder again (the same
 *                                files and rights as at /share/roms/...,
 *                                and the child's private folders in it)
 *   /mnt/sdcard/cubegm/driver_sf3500.so  x7-tfdriver.so, read-only (a
 *                                native port: three ignore TF_DRIVER)
 *   /mnt/sdcard/frogui/keymap.txt  TreeFrogUI's button map, read-only (a
 *                                native port: the programs read it before
 *                                their own defaults, which are older; the
 *                                bits cubevol writes are TreeFrogUI's; a
 *                                libretro port reads no joy_key and gets none)
 *   /mnt/sdcard                  a 1 MiB scratch tmpfs of the box's own for
 *                                the files a core writes at the card's top
 *                                (a log: Quake's q2.log), so that a failed
 *                                open there does not stop it; gone with the
 *                                box, never the card
 *
 * Nothing else of the card: other ports and /share/saves stay invisible.
 * The folders on the way are root's, so the port cannot add to them.
 */
static void bind_mnt(void)
{
	char dst[PATH_MAX];
	int i, fd;

	cover(SB_MNT, MS_NOSUID | MS_NODEV | MS_NOEXEC, "mode=0755,size=16k");
	mkdir_p(SB_MNT "/sdcard");
	mount_or_fail("tmpfs", SB_MNT "/sdcard", "tmpfs",
		      MS_NOSUID | MS_NODEV | MS_NOEXEC,
		      "mode=1777,size=1m,nr_inodes=64", "mount");
	if (tf_fd >= 0) {
		mkdir_p(SB_MNT "/sdcard/cubegm");
		fd = open(SB_MNT "/" TF_DEFAULT_REL,
			  O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
		if (fd < 0)
			fail("make " SB_MNT "/" TF_DEFAULT_REL);
		close(fd);
		bind_and_flag(tf_fd, SB_MNT "/" TF_DEFAULT_REL, 0, 0);
	}
	if (keymap_fd >= 0) {
		mkdir_p(SB_MNT "/sdcard/frogui");
		fd = open(SB_MNT "/sdcard/frogui/keymap.txt",
			  O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
		if (fd < 0)
			fail("make " SB_MNT "/sdcard/frogui/keymap.txt");
		close(fd);
		bind_and_flag(keymap_fd, SB_MNT "/sdcard/frogui/keymap.txt", 0, 0);
	}
	snprintf(dst, sizeof(dst), SB_MNT "/sdcard/roms/ports/%s", req.id);
	mkdir_p(dst);
	bind_and_flag(mnt_port_fd, dst, 1, 0);
	for (i = 0; i < req.nprivate && req.profile[0]; i++) {
		snprintf(dst, sizeof(dst), SB_MNT "/sdcard/roms/ports/%s/%s",
			 req.id, req.privates[i]);
		bind_and_flag(mnt_priv_fd[i], dst, 1, 1);
	}
	make_ro(SB_MNT, MS_NOSUID | MS_NODEV | MS_NOEXEC);
}

/* what a launcher script's card is made of, opened before the covers: the
 * port's "sdcard" folder in its save folder, all of /share/roms, and the
 * stand-in for TreeFrogUI's video player (tf_fd is the driver, above) */
static int sd_fd = -1, roms_fd = -1, vp_fd = -1;

/*
 * What is in the way of a mount point is not the port's to keep: the port
 * writes this folder (the card's file system is writable by its group), and
 * a start it could make fail for ever would be a port that cannot be
 * played again. It is moved aside as "<name>.x7-old", or the first of
 * ".x7-old2" ... ".x7-old9" that is not there: nothing is removed, nothing
 * is replaced (a name that exists, whatever it is, is skipped), nothing is
 * followed (rename() moves a link itself), and the port's files stay for
 * the owner to find on the card. The file system may refuse
 * RENAME_NOREPLACE (old kernels, FAT): then the name is checked just
 * before the plain rename, which is safe here, as no code of the port runs
 * while the box is set up. Only when all nine names are taken does the start
 * fail, and the log says so.
 */
static void move_aside(int dirfd, const char *name)
{
	char to[NAME_MAX + 16];
	struct stat st;
	int i, r;

	for (i = 0; i < 9; i++) {
		if (i)
			snprintf(to, sizeof(to), "%s.x7-old%d", name, i + 1);
		else
			snprintf(to, sizeof(to), "%s.x7-old", name);
		if (fstatat(dirfd, to, &st, AT_SYMLINK_NOFOLLOW) == 0 || errno != ENOENT)
			continue;	/* taken (or not to be looked at: not ours) */
		r = renameat2(dirfd, name, dirfd, to, RENAME_NOREPLACE);
		if (r && (errno == EINVAL || errno == ENOSYS))
			r = renameat(dirfd, name, dirfd, to);
		if (!r) {
			fprintf(stderr, "x7-sandbox: %s: %s was in the way of a mount "
				"point of the card: moved aside as %s\n", app_id, name, to);
			return;
		}
		if (errno != EEXIST && errno != ENOTEMPTY)
			fail("move %s aside: it is in the way of a mount point", name);
	}
	errno = 0;
	fail("move %s aside: it is in the way of a mount point, and every name "
	     "%s.x7-old ... %s.x7-old9 is taken", name, name, name);
}
/*
 * A mount point in the folder dirfd: the folder (dir) or file (not dir)
 * called name, made as root if it is not there, and its descriptor
 * (O_PATH) to mount onto. The folder is the port's own writable card, so
 * the port may have left anything there: nothing is opened through a link
 * (O_NOFOLLOW), a file is made with O_EXCL, an entry of the wrong kind is
 * removed when it is an empty file or an empty folder and moved aside
 * (move_aside()) when it is anything else.
 */
static int mount_point(int dirfd, const char *name, int dir)
{
	int pass, fd;

	for (pass = 0; pass < 2; pass++) {
		struct stat st;

		fd = openat(dirfd, name, O_PATH | O_NOFOLLOW | O_CLOEXEC);
		if (fd < 0 && errno != ENOENT)
			fail("open the mount point %s", name);
		if (fd >= 0) {
			if (fstat(fd, &st))
				fail("look at the mount point %s", name);
			if (dir ? S_ISDIR(st.st_mode) : S_ISREG(st.st_mode))
				return fd;
			close(fd);
			errno = 0;
			if (S_ISREG(st.st_mode) && !st.st_size) {
				if (unlinkat(dirfd, name, 0))
					fail("replace the empty file %s by a folder", name);
			} else if (!S_ISDIR(st.st_mode) ||
				   unlinkat(dirfd, name, AT_REMOVEDIR)) {
				move_aside(dirfd, name);
			}
		}
		if (dir) {
			if (mkdirat(dirfd, name, 0755))
				fail("make the mount point %s", name);
		} else {
			fd = openat(dirfd, name, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW |
				    O_CLOEXEC, 0644);
			if (fd < 0)
				fail("make the mount point %s", name);
			close(fd);
		}
	}
	errno = 0;
	fail("make the mount point %s", name);
}
/*
 * Bind src (a descriptor, closed here) onto the mount point name of dirfd:
 * through /proc/self/fd of the mount point's own descriptor, not by a path;
 * then the flags (nosuid, nodev, read-only unless rw; programs may run)
 * set on what is bound there, found again by name below dirfd, which must
 * be the very object bound (the same inode of the same device).
 */
static void bind_point(int dirfd, const char *name, int dir, int src, int rw)
{
	char from[64], to[64];
	struct stat want, got;
	int at, top;

	at = mount_point(dirfd, name, dir);
	snprintf(from, sizeof(from), "/proc/self/fd/%d", src);
	snprintf(to, sizeof(to), "/proc/self/fd/%d", at);
	if (mount(from, to, NULL, MS_BIND, NULL))
		fail("bind onto the mount point %s", name);
	close(at);
	top = openat(dirfd, name, O_PATH | O_NOFOLLOW | O_CLOEXEC);
	if (top < 0 || fstat(src, &want) || fstat(top, &got))
		fail("find what is bound at %s", name);
	if (want.st_dev != got.st_dev || want.st_ino != got.st_ino) {
		errno = 0;
		fail("check what is bound at %s", name);
	}
	snprintf(to, sizeof(to), "/proc/self/fd/%d", top);
	if (mount(NULL, to, NULL, MS_REMOUNT | MS_BIND | MS_NOSUID | MS_NODEV |
		  (rw ? 0 : MS_RDONLY), NULL))
		fail("set the flags of the mount point %s", name);
	close(top);
	close(src);
}

/*
 * The card as a launcher script of TreeFrogUI sees it: a tmpfs over SB_MNT
 * holding only /mnt/sdcard, which is the port's own "sdcard" folder (in
 * its save folder: what the port writes at the card's top, picoarch/...,
 * stays from one start to the next), writable, never a place for programs
 * (noexec: TreeFrogUI's card is noexec too, so the scripts copy their
 * programs to /tmp), with the mount points made inside it as root, and
 *
 *   /mnt/sdcard/roms                     all of /share/roms, read-only (the
 *                                        programs of the ports live there)
 *   /mnt/sdcard/cubegm/driver_sf3500.so  x7-tfdriver.so, read-only
 *   /mnt/sdcard/cubegm/video_player      the stand-in player, read-only
 *
 * Nothing else of the card: no other port's save folder, no /share/saves.
 */
static void bind_card(void)
{
	int base, cube, key;

	cover(SB_MNT, MS_NOSUID | MS_NODEV | MS_NOEXEC, "mode=0755,size=16k");
	mkdir_p(SB_MNT "/sdcard");
	bind_and_flag(sd_fd, SB_MNT "/sdcard", 1, 1);
	base = open(SB_MNT "/sdcard", O_PATH | O_DIRECTORY | O_CLOEXEC);
	if (base < 0)
		fail("open " SB_MNT "/sdcard");
	bind_point(base, "roms", 1, roms_fd, 0);
	cube = mount_point(base, "cubegm", 1);
	bind_point(cube, "driver_sf3500.so", 0, tf_fd, 0);
	bind_point(cube, "video_player", 0, vp_fd, 0);
	close(cube);
	key = mount_point(base, "frogui", 1);
	bind_point(key, "keymap.txt", 0, keymap_fd, 0);
	close(key);
	close(base);
	make_ro(SB_MNT, MS_NOSUID | MS_NODEV | MS_NOEXEC);
}

/* a launcher script: the script itself checked (a plain file of the ports
 * folder, at most 64 KiB, reached through no link), its save folder and the
 * "sdcard" in it (made at the first start), the card's parts opened; only
 * the save folder is bound at its real path; returns the card's fd */
static int open_script(void)
{
	char rel[96];	/* saves-WORD/ports/ID: at most 61 */
	int share = open(SB_SHARE, O_PATH | O_DIRECTORY | O_CLOEXEC), portsfd, fd,
	    savesfd;
	struct stat st;

	if (share < 0)
		fail("open " SB_SHARE);
	portsfd = open_dir_beneath(share, "roms/ports", 0);
	if (portsfd < 0)
		fail("open the ports folder " SB_SHARE "/roms/ports");
	/* (O_NONBLOCK: a FIFO in its place must not hold the open up) */
	fd = open_in_port(portsfd, req.entry, O_RDONLY | O_NONBLOCK, &st);
	if (fd < 0)
		fail("find the script %s", req.entry);
	close(fd);
	close(portsfd);
	errno = 0;
	if (!S_ISREG(st.st_mode))
		fail("start %s: not a plain file", req.entry);
	if (st.st_size > SCRIPT_MAX)
		fail("start %s: larger than 64 KiB", req.entry);
	if (req.profile[0])
		snprintf(rel, sizeof(rel), "saves-%s/ports/%s", req.profile, req.id);
	else
		snprintf(rel, sizeof(rel), "saves/ports/%s", req.id);
	savesfd = open_dir_beneath(share, rel, 1);
	if (savesfd < 0)
		fail("open the save folder " SB_SHARE "/%s", rel);
	snprintf(saves_dir, sizeof(saves_dir), SB_SHARE "/%s", rel);
	/* the port writes this folder: a link or a file where the card
	 * folder goes is moved aside, not a start that fails for ever */
	if (!fstatat(savesfd, "sdcard", &st, AT_SYMLINK_NOFOLLOW) && !S_ISDIR(st.st_mode))
		move_aside(savesfd, "sdcard");
	sd_fd = open_dir_beneath(savesfd, "sdcard", 1);
	if (sd_fd < 0)
		fail("make the card folder sdcard in " SB_SHARE "/%s", rel);
	roms_fd = open_dir_beneath(share, "roms", 0);
	if (roms_fd < 0)
		fail("open " SB_SHARE "/roms");
	tf_fd = open(SB_TFDRIVER, O_PATH | O_CLOEXEC);
	if (tf_fd < 0)
		fail("find " SB_TFDRIVER " (the ports' driver, package x7-ports)");
	vp_fd = open(SB_VIDEOPLAYER, O_PATH | O_CLOEXEC);
	if (vp_fd < 0)
		fail("find " SB_VIDEOPLAYER " (the sound player, package x7-ports)");
	snprintf(port_cwd, sizeof(port_cwd), SB_MNT "/sdcard/roms/ports");
	snprintf(port_home, sizeof(port_home), SB_MNT "/sdcard");
	open_keymap();
	/* the save folder at its real path too (the port's X7_SAVE_DIR):
	 * data, never programs */
	add_bind(savesfd, 1, 1, "%s", saves_dir);
	return share;
}

/* a port: its folder (its program or core checked) and its save folder
 * (made at the first start), bound where they are on the card; returns the
 * card's fd */
static int open_port(void)
{
	char rel[96];	/* saves-WORD/ports/ID: at most 61 */
	int share = open(SB_SHARE, O_PATH | O_DIRECTORY | O_CLOEXEC), portfd,
	    savesfd;

	if (share < 0)
		fail("open " SB_SHARE);
	snprintf(rel, sizeof(rel), "roms/ports/%s", req.id);
	portfd = open_dir_beneath(share, rel, 0);
	if (portfd < 0)
		fail("open the port folder " SB_SHARE "/%s", rel);
	snprintf(port_dir, sizeof(port_dir), SB_SHARE "/%s", rel);
	check_port_binary(portfd);
	/* a child's saves stay apart from the parent's, as for games */
	if (req.profile[0])
		snprintf(rel, sizeof(rel), "saves-%s/ports/%s", req.profile, req.id);
	else
		snprintf(rel, sizeof(rel), "saves/ports/%s", req.id);
	savesfd = open_dir_beneath(share, rel, 1);
	if (savesfd < 0)
		fail("open the save folder " SB_SHARE "/%s", rel);
	snprintf(saves_dir, sizeof(saves_dir), SB_SHARE "/%s", rel);
	snprintf(port_cwd, sizeof(port_cwd), "%s", port_dir);
	if (req.port == PORT_NATIVE)
		native_settings(portfd, savesfd);
	mnt_port_fd = dup(portfd);
	if (mnt_port_fd < 0)
		fail("keep the port folder open");
	add_bind(portfd, 1, 0, "%s", port_dir);
	/* saves are data, never programs */
	add_bind(savesfd, 1, 1, "%s", saves_dir);
	/*
	 * Child mode: a port that writes inside its own folder (Minecraft PE's
	 * worlds, ClassiCube's maps) would write the parent's. The table names
	 * those folders; for a child each is bound over from the child's own
	 * save folder (saves-WORD/ports/ID/data/DIR, made empty), at both
	 * places the port can reach its folder. The folder itself is made in
	 * the port's folder if it is not there (an empty one).
	 */
	for (int i = 0; i < req.nprivate && req.profile[0]; i++) {
		char sub[PORT_PATH_MAX + 8];
		int dfd, sfd;

		dfd = open_dir_beneath(portfd, req.privates[i], 1);
		if (dfd < 0)
			fail("make %s in the port's folder", req.privates[i]);
		close(dfd);
		snprintf(sub, sizeof(sub), "data/%s", req.privates[i]);
		sfd = open_dir_beneath(savesfd, sub, 1);
		if (sfd < 0)
			fail("make %s in the port's save folder", sub);
		mnt_priv_fd[i] = dup(sfd);
		if (mnt_priv_fd[i] < 0)
			fail("keep a private folder open");
		add_bind(sfd, 1, 1, "%s/%s", port_dir, req.privates[i]);
	}
	if (req.port == PORT_LIBRETRO)
		read_port_configs(share);
	if (req.port == PORT_NATIVE)
		open_keymap();
	return share;
}

/* Pass the signals on (as "how" says), wait for pid and end as it did (or
 * as the app did, when status_fd brings the app's own status). */
static void __attribute__((noreturn))
stand_by(pid_t pid, const sigset_t *fwd, const sigset_t *old, int status_fd,
	 int how)
{
	struct sigaction sa;
	size_t k;
	int st, app_st;

	box_pid = pid;
	pass_how = how;
	memset(&sa, 0, sizeof(sa));
	sa.sa_handler = pass_on;
	sa.sa_flags = how == PASS_GROUP ? SA_NODEFER : 0;
	sigemptyset(&sa.sa_mask);
	for (k = 0; k < NFWD; k++)
		sigaction(fwd_sigs[k], &sa, NULL);
	if (how == PASS_SESSION)
		sigaction(SIGCONT, &sa, NULL);
	sigprocmask(SIG_SETMASK, old, NULL);
	sigprocmask(SIG_UNBLOCK, fwd, NULL);
	while (waitpid(pid, &st, 0) < 0) {
		if (errno == EINTR)
			continue;
		wc_restore();
		fail("wait for the box");
	}
	if (status_fd >= 0 &&
	    read(status_fd, &app_st, sizeof(app_st)) == sizeof(app_st)) {
		wc_restore();
		mirror(app_st);
	}
	wc_restore();
	mirror(st);
}

/*
 * /run/x7-app.pid names the app for x7-hwmon's standby, which stops its
 * process group (kill -STOP -pid). x7-launch wrote this process's pid; when
 * the app runs in a child's session instead, the file must name the child,
 * or standby would stop only this waiting process. Only a file naming us
 * is changed (an app x7-launch started); a failure leaves it as it was.
 */
static void app_pid_moved(pid_t from, pid_t to)
{
	char buf[24];
	ssize_t n;
	int fd;

	fd = open(SB_RUN "/x7-app.pid", O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
	if (fd < 0)
		return;
	n = read(fd, buf, sizeof(buf) - 1);
	close(fd);
	if (n <= 0)
		return;
	buf[n] = 0;
	if (strtol(buf, NULL, 10) != (long)from)
		return;
	n = snprintf(buf, sizeof(buf), "%d\n", (int)to);
	if (write_at(AT_FDCWD, SB_RUN "/x7-app.pid.tmp", buf, (size_t)n, 0644, 0) ||
	    rename(SB_RUN "/x7-app.pid.tmp", SB_RUN "/x7-app.pid"))
		unlink(SB_RUN "/x7-app.pid.tmp");
}

/*
 * Its own session: no controlling terminal for the app (so /dev/tty leads
 * nowhere) and one process group the frontend can stop. A process group
 * leader cannot start one (a job started from the USB shell is one): a
 * child can, and this process then only waits for it.
 */
static void own_session(const sigset_t *fwd, const sigset_t *old)
{
	pid_t parent = getpid(), pid;

	if (setsid() >= 0)
		return;
	if (errno != EPERM)
		fail("start a session of its own");
	pid = fork();
	if (pid < 0)
		fail("start a session of its own");
	if (!pid) {
		if (setsid() < 0)
			fail("start a session of its own");
		/* the waiting parent killed: this ends, and the box with it
		 * (the same PID namespace here, so getppid() tells a parent
		 * that died before this line) */
		if (prctl(PR_SET_PDEATHSIG, SIGKILL))
			fail("follow the waiting x7-sandbox's end");
		if (getppid() != parent)
			_exit(EXIT_BOX);
		return;
	}
	app_pid_moved(parent, pid);
	/* SIGTERM and friends to the child, SIGCONT to its whole session:
	 * a "kill -CONT -<pid>" for the pid x7-launch wrote (power-off)
	 * reaches only this process's own group otherwise */
	stand_by(pid, fwd, old, -1, PASS_SESSION);
}

/*
 * --root: no box (half a box would only pretend), the checks still apply.
 * x7-sandbox stays as the waiting parent, so /run/x7-app.pid always names
 * an x7-sandbox (a script entry's process is "/bin/sh ...") and signals
 * behave as for a boxed app: SIGTERM to every process of the app.
 */
static void __attribute__((noreturn))
run_root(int appfd, int datafd, const sigset_t *fwd, const sigset_t *old)
{
	pid_t parent = getpid(), pid;
	char home[PATH_MAX];

	close(appfd);
	close(datafd);
	pid = fork();
	if (pid < 0)
		fail("start the app process");
	if (pid) {
		stand_by(pid, fwd, old, -1, PASS_GROUP);
	}
	/* x7-sandbox killed: the app ends too (it is root, it could undo
	 * this; a boxed app cannot) */
	if (prctl(PR_SET_PDEATHSIG, SIGKILL))
		fail("follow x7-sandbox's end");
	if (getppid() != parent)
		_exit(EXIT_BOX);
	snprintf(home, sizeof(home), SB_SHARE "/appdata/%s", req.id);
	if (chdir(home))
		fail("enter %s", home);
	/* the same default as boxed apps; root could undo it */
	oom_first();
	exec_app();
	_exit(EXIT_EXEC);
}

/* the box's namespaces; the tests can pretend the kernel has no IPC one */
static int make_namespaces(void)
{
#ifdef SB_TEST_NO_IPCNS
	errno = EINVAL;
	return -1;
#else
	return unshare(CLONE_NEWNS | CLONE_NEWPID | CLONE_NEWNET | CLONE_NEWIPC);
#endif
}

int main(int argc, char **argv)
{
	sigset_t fwd, old;
	int share, appfd, datafd, sp[2], lp[2];
	struct rlimit core = { 0, 0 };
	size_t k;
	pid_t pid;

	open_standard_fds();
	/* mirror() may raise the app's fatal signal here: no core file */
	if (setrlimit(RLIMIT_CORE, &core))
		fail("set the core size limit");
	/* signals wait until the box can pass them on (none is lost) */
	sigemptyset(&fwd);
	for (k = 0; k < NFWD; k++)
		sigaddset(&fwd, fwd_sigs[k]);
	sigprocmask(SIG_BLOCK, &fwd, &old);

	parse(argc, argv);
	keep_lang();
	keep_osd();
	if (geteuid() != 0) {
		errno = EPERM;
		fail("build the box without root");
	}
	own_session(&fwd, &old);
	wc_open();

	if (req.root) {
		share = open_app(&appfd, &datafd);
		close(share);
		run_root(appfd, datafd, &fwd, &old);
	}

	/* step 2: no exec can ever give the app more rights than it has */
	if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0))
		fail("set no_new_privs");

	/* step 3: a mount, PID, network and System V IPC namespace of its
	 * own; the console's mounts reach the box, nothing goes back. (IPC:
	 * a shared memory segment, as the ports' button word, dies with the
	 * box, and no segment of the system's is in reach) */
	if (make_namespaces()) {
		/* A kernel without CONFIG_IPC_NS: a port needs the namespace
		 * (its button segment must die with it, and none of the
		 * system's may be in reach), so it does not start. An app
		 * never relied on it: it goes on without that one namespace
		 * as it always has (a kernel older than the image's, say),
		 * and the log says so. Every other step fails closed. */
		if (req.port || errno != EINVAL) {
			if (errno == EINVAL)
				fprintf(stderr, "x7-sandbox: %s: the kernel has no "
					"IPC namespace (CONFIG_IPC_NS), which ports need\n",
					app_id);
			fail("make the namespaces");
		}
		if (unshare(CLONE_NEWNS | CLONE_NEWPID | CLONE_NEWNET))
			fail("make the namespaces");
		fprintf(stderr, "x7-sandbox: %s: no IPC namespace (kernel without "
			"CONFIG_IPC_NS): System V shared memory is the console's\n",
			app_id);
	}
	mount_or_fail(NULL, "/", NULL, MS_REC | MS_SLAVE, NULL,
		      "stop mount propagation from the box");

	/* Everything the box shows is opened now: inside the new mount
	 * namespace (the kernel binds only from mounts of the caller's own)
	 * and before the covers hide the real paths. */
	if (req.port == PORT_SCRIPT) {
		share = open_script();
	} else if (req.port) {
		share = open_port();
	} else {
		share = open_app(&appfd, &datafd);
		add_bind(appfd, 0, 0, SB_SHARE "/apps/%s", req.id);
		add_bind(datafd, 1, 0, SB_SHARE "/appdata/%s", req.id);
	}
	for (k = 0; k < NAREAS; k++) {
		int j;

		if (!req.area[k])
			continue;
		for (j = 0; j < 2 && areas[k].dirs[j]; j++) {
			const char *dir = areas[k].dirs[j];
			char src[64];
			int fd;

			/* a child's saves and screenshots stay apart from
			 * the parent's, where x7-launch puts them */
			if (req.profile[0] && !strcmp(dir, "saves")) {
				snprintf(src, sizeof(src), "saves-%s", req.profile);
				dir = src;
			} else if (req.profile[0] && !strcmp(dir, "screenshots")) {
				snprintf(src, sizeof(src), "saves-%s/screenshots",
					 req.profile);
				dir = src;
			}
			fd = open_dir_beneath(share, dir, 1);
			if (fd < 0)
				fail("open " SB_SHARE "/%s", dir);
			add_bind(fd, req.area[k] == RW, 0, SB_SHARE "/%s",
				 areas[k].dirs[j]);
		}
	}
	close(share);
	collect_nodes();
	/* the real /run for process 1: the requests it relays, the pill's
	 * state it copies */
	run_dir = open(SB_RUN, O_PATH | O_DIRECTORY | O_CLOEXEC);
	if (run_dir < 0)
		fail("open " SB_RUN);

	/* steps 4 and 7: the card is an empty folder with the binds in it */
	cover(SB_SHARE, MS_NOSUID | MS_NODEV | MS_NOEXEC, "mode=0755,size=64k");
	do_binds();
	make_ro(SB_SHARE, MS_NOSUID | MS_NODEV | MS_NOEXEC);
	cover(SB_BOOT, MS_NOSUID | MS_NODEV | MS_NOEXEC, "mode=0755,size=16k");
	make_ro(SB_BOOT, MS_NOSUID | MS_NODEV | MS_NOEXEC);
	/* /run stays writable for root (process 1 keeps the pill's state
	 * there); the folder is root's 0755, so the app writes nothing in it
	 * but its own request file */
	if (req.port == PORT_LIBRETRO) {
		/* RetroArch writes its two files for the menu here: the
		 * group may add files, the sticky bit keeps root's (the
		 * configs below) its own */
		char opts[64];

		snprintf(opts, sizeof(opts), "mode=1775,gid=%d,size=4m", APP_GID);
		cover(SB_RUN, MS_NOSUID | MS_NODEV | MS_NOEXEC, opts);
		put_run_file(RA_CFG_NAME, ra_cfg, ra_cfg_len);
		put_run_file(PORT_CFG_NAME, port_cfg, port_cfg_len);
		put_restart_config();
		put_asound_config(run_dir);
	} else {
		cover(SB_RUN, MS_NOSUID | MS_NODEV | MS_NOEXEC, "mode=0755,size=64k");
		put_asound_config(run_dir);
	}
	if (has_request_file()) {
		/* step 8: the one file the app may write in /run */
		int fd = open(SB_RUN "/" REQ_NAME,
			      O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);

		if (fd < 0 || fchown(fd, APP_UID, APP_GID))
			fail("make the request file");
		close(fd);
	}
	cover(SB_TMP, MS_NOSUID | MS_NODEV, "mode=1777,size=4m");
	if (req.port == PORT_SCRIPT)
		bind_card();
	else if (req.port)
		bind_mnt();
	/* /sys: a fresh read-only one (of the box's own network namespace),
	 * without what is mounted below the console's (configfs: the USB
	 * gadget) */
	mount_or_fail("sysfs", SB_SYS, "sysfs",
		      MS_RDONLY | MS_NOSUID | MS_NODEV | MS_NOEXEC, NULL,
		      "mount a read-only");
	/* step 5 */
	make_dev();

	if (pipe2(sp, O_CLOEXEC) || pipe2(lp, O_CLOEXEC))
		fail("make the status pipes");
	/* step 6: process 1 of the new PID namespace mounts its /proc */
	wc_uncached();
	pid = fork();
	if (pid < 0) {
		wc_restore();
		fail("start the box");
	}
	if (!pid) {
		if (wc_fd >= 0) {
			close(wc_fd);
			wc_fd = -1;
		}
		close(sp[0]);
		close(lp[1]);
		ns_init(&fwd, sp[1], lp[0]);
	}
	close(sp[1]);
	close(lp[0]);
	if (run_dir >= 0)
		close(run_dir);
	stand_by(pid, &fwd, &old, sp[0], PASS_PID);
}

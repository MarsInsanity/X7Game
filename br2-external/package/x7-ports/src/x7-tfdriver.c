// SPDX-License-Identifier: Zlib
/*
 * x7-tfdriver - the device driver interface of TreeFrogUI's native ports,
 * on X7 Game.
 *
 * TreeFrogUI's native ports (github.com/tzubertowski/TreeFrogUI_PortsCollection)
 * do not draw, play or read buttons through SDL: SDL runs with its dummy
 * drivers, and each port dlopen()s the device's driver library ($TF_DRIVER,
 * default /mnt/sdcard/cubegm/driver_sf3500.so) for the screen and the sound,
 * and reads the buttons from a SysV shared memory word (ftok("/tmp/joy_key",
 * 'a'), 4 bytes) that a daemon on the device keeps up to date. This library
 * is that driver on X7 Game:
 *
 *   int  video_drivers_init(void)                         > 0: ready
 *   int  video_driver_disp_frame(void *rgb565, int w, int h, int pitch)
 *   void video_driver_deinit(void)
 *   int  sound_driver_init(void *device, int rate, int channels)   >= 0: ready
 *   int  sound_driver_playframe(const void *s16, int frames)  blocks, ALSA
 *   int  sound_driver_deinit(void)
 *
 * Screen: /dev/fb0 at 640x480 RGB565. A frame (at most 640x480, as on the
 * SF3500) is scaled to fit the screen with its shape kept (nearest pixel;
 * 2x and 1:1 without a lookup), written into the hidden page with plain
 * sequential 32-bit stores (the screen memory is write-combined: never
 * memcpy into it, docs/HARDWARE.md "Display") and shown with FBIOPAN_DISPLAY
 * at the next frame. One page when the kernel offers no second one.
 *
 * Sound: ALSA "default", signed 16-bit interleaved, through libasound.so.2
 * loaded when the port first asks for sound (a port that only draws maps
 * nothing of it).
 *
 * Buttons: when the library is loaded (LD_PRELOAD, so before the port's
 * main(); or the port's own dlopen) it creates the joy_key segment if no
 * live process serves it, and a thread keeps it up to date from the pad's
 * event devices in /dev/input (the "X7 Game Gamepad" and the raw button
 * devices, whichever the box shows), in TreeFrogUI's bit layout. FN, volume
 * and power are not passed on: they belong to the console.
 *
 * Built with -DX7TF_TEST (tests/ports): the device paths come from the
 * environment (X7TF_FB, X7TF_INPUT, X7TF_JOYKEY), a plain file of
 * 640x960x2 bytes stands in for the framebuffer, a FIFO for an event device,
 * and the sound goes to the file X7TF_PCM instead of ALSA.
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <poll.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/ipc.h>
#include <sys/mman.h>
#include <sys/shm.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "x7-joykey.h"

#define EXPORT __attribute__((visibility("default")))

/* the interface (what the ports dlsym) */
EXPORT int video_drivers_init(void);
EXPORT void video_driver_deinit(void);
EXPORT int video_driver_disp_frame(void *src, int w, int h, int pitch);
EXPORT int sound_driver_init(void *device, int rate, int channels);
EXPORT int sound_driver_playframe(const void *buf, int frames);
EXPORT int sound_driver_deinit(void);
#ifdef X7TF_TEST
EXPORT int x7tf_test_shown_page(void);
#endif

#define SCR_MAX_W	640
#define SCR_MAX_H	480

#ifdef X7TF_TEST
#define FB_PATH		env_or("X7TF_FB", "/dev/fb0")
#else
#define FB_PATH		"/dev/fb0"
#endif

static void logmsg(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void logmsg(const char *fmt, ...)
{
	va_list ap;

	fputs("x7-tfdriver: ", stderr);
	va_start(ap, fmt);
	vfprintf(stderr, fmt, ap);
	va_end(ap);
	fputc('\n', stderr);
}

/* ------------------------------------------------------------------ screen */

static struct {
	int active;
	int fd;
	uint8_t *mem;
	size_t size;
	unsigned w, h, line;		/* the screen, bytes per row */
	unsigned page_rows;		/* rows from one page to the next (yres) */
	unsigned pages, back;		/* back: the hidden page, drawn into */
	int flip_pending;
	int fake;			/* X7TF_TEST: a plain file */
	unsigned shown;			/* X7TF_TEST: the page a flip showed */
	struct fb_var_screeninfo var, orig;
	int changed;			/* orig must be put back */
	/* where the current source size goes */
	unsigned src_w, src_h, out_x, out_y, out_w, out_h;
	unsigned need_clear;		/* pages whose borders need clearing */
	uint16_t xmap[SCR_MAX_W];
	uint16_t ymap[SCR_MAX_H];
	/* one output row in cached memory, two pixels a word (little-endian:
	 * the left one in the low half) */
	uint32_t row[SCR_MAX_W / 2];
} V = { .fd = -1 };

static uint8_t *page_at(unsigned page)
{
	return V.mem + (size_t)page * V.page_rows * V.line;
}

/* plain sequential 32-bit stores (write-combined screen memory) */
static void put_row(uint8_t *page, unsigned y, unsigned x, const uint32_t *src,
		    unsigned words)
{
	volatile uint32_t *dst = (volatile uint32_t *)(page + (size_t)y * V.line + x * 2);
	unsigned i;

	for (i = 0; i < words; i++)
		dst[i] = src[i];
}

static void clear_page(uint8_t *page)
{
	unsigned y, i, words = V.w / 2;

	for (y = 0; y < V.h; y++) {
		volatile uint32_t *dst = (volatile uint32_t *)(page + (size_t)y * V.line);
		for (i = 0; i < words; i++)
			dst[i] = 0;
	}
}

static int pan_to(unsigned page)
{
	if (V.fake) {
		V.shown = page;
		return 0;
	}
	V.var.xoffset = 0;
	V.var.yoffset = page * V.page_rows;
	V.var.activate = FB_ACTIVATE_NOW;
	return ioctl(V.fd, FBIOPAN_DISPLAY, &V.var);
}

static int screen_open(void)
{
	struct fb_fix_screeninfo fix;
	struct fb_var_screeninfo var;

	V.fd = open(FB_PATH, O_RDWR | O_CLOEXEC);
	if (V.fd < 0) {
		logmsg("cannot open %s: %s", FB_PATH, strerror(errno));
		return -1;
	}
	if (ioctl(V.fd, FBIOGET_VSCREENINFO, &var) < 0) {
#ifdef X7TF_TEST
		struct stat st;

		/* a plain file: 640x480 RGB565, two pages if it holds two */
		if (fstat(V.fd, &st) == 0 && S_ISREG(st.st_mode) &&
		    st.st_size >= SCR_MAX_W * SCR_MAX_H * 2) {
			V.fake = 1;
			V.w = SCR_MAX_W;
			V.h = SCR_MAX_H;
			V.line = SCR_MAX_W * 2;
			V.page_rows = SCR_MAX_H;
			V.size = (size_t)st.st_size;
			V.pages = V.size >= 2 * (size_t)V.h * V.line ? 2 : 1;
			goto map;
		}
#endif
		logmsg("%s is no framebuffer", FB_PATH);
		return -1;
	}
	V.orig = var;
	/* RGB565 and, where the kernel offers it, a second page */
	if (var.bits_per_pixel != 16 || var.yres_virtual < var.yres * 2 || var.yoffset) {
		var.bits_per_pixel = 16;
		var.yres_virtual = var.yres * 2;
		var.xoffset = var.yoffset = 0;
		var.activate = FB_ACTIVATE_NOW;
		if (ioctl(V.fd, FBIOPUT_VSCREENINFO, &var) < 0) {
			var.yres_virtual = var.yres;
			if (ioctl(V.fd, FBIOPUT_VSCREENINFO, &var) < 0)
				logmsg("cannot set 16 bits a pixel: %s", strerror(errno));
		}
		V.changed = 1;
	}
	if (ioctl(V.fd, FBIOGET_VSCREENINFO, &var) < 0 || var.bits_per_pixel != 16 ||
	    ioctl(V.fd, FBIOGET_FSCREENINFO, &fix) < 0) {
		logmsg("the framebuffer has no 16-bit mode");
		return -1;
	}
	V.var = var;
	V.w = var.xres < SCR_MAX_W ? var.xres : SCR_MAX_W;
	V.h = var.yres < SCR_MAX_H ? var.yres : SCR_MAX_H;
	V.w &= ~1u;
	V.line = fix.line_length;
	V.page_rows = var.yres;
	V.size = fix.smem_len;
	/* every row on a 32-bit boundary (the stores are 32-bit) */
	if (V.line % 4 || V.line < V.w * 2 || V.size < (size_t)V.h * V.line) {
		logmsg("unusable framebuffer layout (%u bytes a row)", V.line);
		return -1;
	}
	V.pages = var.yres_virtual >= var.yres * 2 &&
		  V.size >= 2 * (size_t)var.yres * V.line ? 2 : 1;
#ifdef X7TF_TEST
map:
#endif
	V.mem = mmap(NULL, V.size, PROT_READ | PROT_WRITE, MAP_SHARED, V.fd, 0);
	if (V.mem == MAP_FAILED) {
		V.mem = NULL;
		logmsg("cannot map the framebuffer: %s", strerror(errno));
		return -1;
	}
	return 0;
}

static void screen_close(void)
{
	unsigned p;

	if (V.mem) {
		for (p = 0; p < V.pages; p++)
			clear_page(page_at(p));
		if (V.pages > 1)
			pan_to(0);
		munmap(V.mem, V.size);
	}
	if (V.fd >= 0) {
		if (V.changed) {
			V.orig.activate = FB_ACTIVATE_NOW;
			V.orig.xoffset = V.orig.yoffset = 0;
			ioctl(V.fd, FBIOPUT_VSCREENINFO, &V.orig);
		}
		close(V.fd);
	}
	memset(&V, 0, sizeof(V));
	V.fd = -1;
}

EXPORT int video_drivers_init(void)
{
	unsigned p;

	if (V.active)
		return 1;
	if (screen_open() < 0) {
		screen_close();
		return 0;
	}
	for (p = 0; p < V.pages; p++)
		clear_page(page_at(p));
	if (V.pages > 1 && pan_to(0) < 0)
		V.pages = 1;		/* no flipping: draw on the shown page */
	V.back = V.pages - 1;
	V.active = 1;
	logmsg("%ux%u RGB565, %s", V.w, V.h, V.pages > 1 ? "page flipping" : "one page");
	return 1;
}

EXPORT void video_driver_deinit(void)
{
	if (!V.active)
		return;
	screen_close();
}

/* where a w x h frame goes: as big as fits, its shape kept */
static void set_output(unsigned w, unsigned h)
{
	unsigned ow, oh, i;

	if ((uint64_t)w * V.h >= (uint64_t)h * V.w) {
		ow = V.w;
		oh = (unsigned)((uint64_t)h * V.w / w);
	} else {
		oh = V.h;
		ow = (unsigned)((uint64_t)w * V.h / h);
	}
	ow &= ~1u;			/* whole 32-bit words a row */
	if (ow < 2)
		ow = 2;
	if (oh < 1)
		oh = 1;
	V.src_w = w;
	V.src_h = h;
	V.out_w = ow;
	V.out_h = oh;
	V.out_x = ((V.w - ow) / 2) & ~1u;
	V.out_y = (V.h - oh) / 2;
	for (i = 0; i < ow; i++)
		V.xmap[i] = (uint16_t)((uint64_t)i * w / ow);
	for (i = 0; i < oh; i++)
		V.ymap[i] = (uint16_t)((uint64_t)i * h / oh);
	V.need_clear = V.pages;
}

EXPORT int video_driver_disp_frame(void *src, int w, int h, int pitch)
{
	uint8_t *page;
	unsigned words, x, y;
	int last = -1;

	if (!V.active || !src || w <= 0 || h <= 0)
		return -1;
	if ((unsigned)w > V.w || (unsigned)h > V.h)
		return -1;		/* as on the SF3500: too large */
	if (pitch <= 0)
		pitch = w * 2;
	/* 16-bit pixels on 16-bit boundaries (MIPS faults on others) */
	if (pitch < w * 2 || (pitch & 1) || ((uintptr_t)src & 1))
		return -1;
	if ((unsigned)w != V.src_w || (unsigned)h != V.src_h)
		set_output((unsigned)w, (unsigned)h);

	/* the hidden page was on the screen until the last flip took effect */
	if (V.flip_pending && !V.fake) {
		uint32_t crtc = 0;
		ioctl(V.fd, FBIO_WAITFORVSYNC, &crtc);
	}
	V.flip_pending = 0;
	page = page_at(V.back);
	if (V.need_clear) {
		clear_page(page);
		V.need_clear--;
	}
	words = V.out_w / 2;

	if (V.out_w == (unsigned)w * 2 && V.out_h == (unsigned)h * 2) {
		/* 2x (320x240 -> 640x480) */
		for (y = 0; y < (unsigned)h; y++) {
			const uint16_t *s = (const uint16_t *)((const uint8_t *)src + (size_t)y * pitch);
			for (x = 0; x < (unsigned)w; x++)
				V.row[x] = (uint32_t)s[x] | (uint32_t)s[x] << 16;
			put_row(page, V.out_y + 2 * y, V.out_x, V.row, words);
			put_row(page, V.out_y + 2 * y + 1, V.out_x, V.row, words);
		}
	} else if (V.out_w == ((unsigned)w & ~1u) && V.out_h == (unsigned)h) {
		/* 1:1 (an odd last column is left out) */
		for (y = 0; y < (unsigned)h; y++) {
			memcpy(V.row, (const uint8_t *)src + (size_t)y * pitch, V.out_w * 2);
			put_row(page, V.out_y + y, V.out_x, V.row, words);
		}
	} else {
		for (y = 0; y < V.out_h; y++) {
			unsigned sy = V.ymap[y];
			if ((int)sy != last) {
				const uint16_t *s = (const uint16_t *)((const uint8_t *)src + (size_t)sy * pitch);
				for (x = 0; x < words; x++)
					V.row[x] = (uint32_t)s[V.xmap[2 * x]] |
						   (uint32_t)s[V.xmap[2 * x + 1]] << 16;
				last = (int)sy;
			}
			put_row(page, V.out_y + y, V.out_x, V.row, words);
		}
	}

	if (V.pages > 1) {
		if (pan_to(V.back) < 0) {
			logmsg("page flipping refused: drawing on the screen");
			V.pages = 1;
			V.back = 0;
			pan_to(0);
			V.need_clear = 1;
		} else {
			V.back ^= 1;
			V.flip_pending = 1;
		}
	}
	return 0;
}

#ifdef X7TF_TEST
/* the tests: the page the last flip showed (a plain file cannot pan) */
EXPORT int x7tf_test_shown_page(void)
{
	return (int)V.shown;
}
#endif

/* ------------------------------------------------------------------- sound */

#ifdef X7TF_TEST
static FILE *pcm_file;
static int pcm_frame_bytes;

EXPORT int sound_driver_init(void *device, int rate, int channels)
{
	const char *path = getenv("X7TF_PCM");

	(void)device;
	(void)rate;
	if (pcm_file)
		return 0;
	if (!path || channels < 1 || channels > 2)
		return -1;
	pcm_file = fopen(path, "ab");
	pcm_frame_bytes = 2 * channels;
	return pcm_file ? 0 : -1;
}

EXPORT int sound_driver_playframe(const void *buf, int frames)
{
	if (!pcm_file || !buf || frames <= 0)
		return -1;
	return (int)fwrite(buf, (size_t)pcm_frame_bytes, (size_t)frames, pcm_file);
}

EXPORT int sound_driver_deinit(void)
{
	if (pcm_file)
		fclose(pcm_file);
	pcm_file = NULL;
	return 0;
}
#else
/* the few libasound calls used (a stable ABI), loaded on first use */
typedef struct snd_pcm snd_pcm_t;
#define PCM_STREAM_PLAYBACK		0
#define PCM_FORMAT_S16_LE		2
#define PCM_ACCESS_RW_INTERLEAVED	3

static struct {
	void *lib;
	int (*open)(snd_pcm_t **, const char *, int, int);
	int (*set_params)(snd_pcm_t *, int, int, unsigned, unsigned, int, unsigned);
	long (*writei)(snd_pcm_t *, const void *, unsigned long);
	int (*recover)(snd_pcm_t *, int, int);
	int (*drop)(snd_pcm_t *);
	int (*close)(snd_pcm_t *);
	const char *(*strerror)(int);
} A;
static snd_pcm_t *pcm;
static int pcm_frame_bytes;

static int alsa_load(void)
{
	if (A.lib)
		return 0;
	A.lib = dlopen("libasound.so.2", RTLD_NOW | RTLD_LOCAL);
	if (!A.lib) {
		logmsg("no ALSA: %s", dlerror());
		return -1;
	}
	*(void **)&A.open = dlsym(A.lib, "snd_pcm_open");
	*(void **)&A.set_params = dlsym(A.lib, "snd_pcm_set_params");
	*(void **)&A.writei = dlsym(A.lib, "snd_pcm_writei");
	*(void **)&A.recover = dlsym(A.lib, "snd_pcm_recover");
	*(void **)&A.drop = dlsym(A.lib, "snd_pcm_drop");
	*(void **)&A.close = dlsym(A.lib, "snd_pcm_close");
	*(void **)&A.strerror = dlsym(A.lib, "snd_strerror");
	if (!A.open || !A.set_params || !A.writei || !A.recover || !A.drop ||
	    !A.close || !A.strerror) {
		logmsg("libasound.so.2 lacks a function");
		dlclose(A.lib);
		memset(&A, 0, sizeof(A));
		return -1;
	}
	return 0;
}

/* init and deinit may come from another thread than the port's audio
 * thread, which may be inside playframe: one at a time (a deinit waits for
 * the write in progress, at most the 60 ms the card holds) */
static pthread_mutex_t sound_lock = PTHREAD_MUTEX_INITIALIZER;

static int sound_init_locked(int rate, int channels)
{
	int err;

	if (pcm)
		return 0;
	if (rate <= 0)
		rate = 48000;
	if (channels < 1 || channels > 2)
		return -1;
	if (alsa_load() < 0)
		return -1;
	err = A.open(&pcm, "default", PCM_STREAM_PLAYBACK, 0);
	if (err < 0) {
		logmsg("cannot open the sound card: %s", A.strerror(err));
		pcm = NULL;
		return -1;
	}
	/* 60 ms in the card: the ports feed it 10 ms at a time */
	err = A.set_params(pcm, PCM_FORMAT_S16_LE, PCM_ACCESS_RW_INTERLEAVED,
			   (unsigned)channels, (unsigned)rate, 1, 60000);
	if (err < 0) {
		logmsg("the sound card refuses %d Hz, %d channels: %s", rate, channels,
		       A.strerror(err));
		A.close(pcm);
		pcm = NULL;
		return -1;
	}
	pcm_frame_bytes = 2 * channels;
	return 0;
}

EXPORT int sound_driver_init(void *device, int rate, int channels)
{
	int r;

	(void)device;			/* the SF3500's device name */
	pthread_mutex_lock(&sound_lock);
	r = sound_init_locked(rate, channels);
	pthread_mutex_unlock(&sound_lock);
	return r;
}

EXPORT int sound_driver_playframe(const void *buf, int frames)
{
	const uint8_t *p = buf;
	long left = frames, n;
	int stalls = 0, r = frames;

	if (!buf || frames <= 0)
		return -1;
	pthread_mutex_lock(&sound_lock);
	if (!pcm)
		r = -1;
	while (pcm && left > 0) {
		n = A.writei(pcm, p, (unsigned long)left);
		if (n == -EAGAIN || n == 0) {
			/* (a blocking stream should not; never spin on it) */
			if (++stalls > 50) {
				r = frames - (int)left;
				break;
			}
			usleep(2000);
			continue;
		}
		if (n < 0) {
			/* an underrun or a suspend: prepared again, the rest written */
			if (A.recover(pcm, (int)n, 1) < 0 || ++stalls > 50) {
				r = -1;
				break;
			}
			continue;
		}
		p += n * pcm_frame_bytes;
		left -= n;
	}
	pthread_mutex_unlock(&sound_lock);
	return r;
}

EXPORT int sound_driver_deinit(void)
{
	pthread_mutex_lock(&sound_lock);
	if (pcm) {
		A.drop(pcm);
		A.close(pcm);
		pcm = NULL;
	}
	pthread_mutex_unlock(&sound_lock);
	return 0;
}
#endif

/* ----------------------------------------------------------------- buttons */

/* the bit table, the devices and pump() are x7-joykey.h's (cubevol, the
 * daemon the launcher scripts run under, keeps the word with the same
 * code); what is ours is the segment: created when this library is loaded,
 * unless a live process serves it */
static struct {
	int shmid;
	int running;
	pthread_t thread;
} J = { .shmid = -1 };

/* A child of the port (fork without exec) has no pump thread and must not
 * remove the segment its parent serves when it exits: it lets go of it. */
static void joykey_forked(void)
{
	int i;

	J.running = 0;
	for (i = 0; i < PAD.ndev; i++)
		close(PAD.fd[i]);
	PAD.ndev = 0;
	if (PAD.word)
		shmdt((const void *)PAD.word);
	PAD.word = NULL;
	J.shmid = -1;
}

/* the segment the ports attach: ours, unless a live process serves it */
__attribute__((constructor)) static void joykey_start(void)
{
	const char *path = JOYKEY_PATH;
	struct shmid_ds ds;
	key_t key;
	void *mem;
	int fd;

	fd = open(path, O_RDONLY | O_CREAT | O_CLOEXEC, 0644);
	if (fd >= 0)
		close(fd);
	key = ftok(path, 'a');
	if (key == (key_t)-1)
		return;
	J.shmid = shmget(key, 4, IPC_CREAT | IPC_EXCL | 0600);
	if (J.shmid < 0) {
		if (errno != EEXIST)
			return;
		J.shmid = shmget(key, 4, 0600);
		/* left by a process of ours that died: take it over */
		if (J.shmid < 0 || shmctl(J.shmid, IPC_STAT, &ds) < 0 || ds.shm_nattch ||
		    ds.shm_segsz < 4 || ds.shm_perm.uid != geteuid()) {
			J.shmid = -1;
			return;
		}
	}
	mem = shmat(J.shmid, NULL, 0);
	if (mem == (void *)-1) {
		shmctl(J.shmid, IPC_RMID, NULL);
		J.shmid = -1;
		return;
	}
	PAD.word = mem;
	*PAD.word = 0;
	pthread_atfork(NULL, NULL, joykey_forked);
	if (pthread_create(&J.thread, NULL, pump, NULL) == 0)
		J.running = 1;
}

__attribute__((destructor)) static void joykey_stop(void)
{
	int i;

	if (J.running) {
		PAD.stop = 1;
		pthread_join(J.thread, NULL);
		J.running = 0;
	}
	for (i = PAD.ndev - 1; i >= 0; i--)
		drop_device(i);
	if (PAD.word) {
		shmdt((const void *)PAD.word);
		PAD.word = NULL;
	}
	if (J.shmid >= 0) {
		shmctl(J.shmid, IPC_RMID, NULL);
		J.shmid = -1;
	}
}

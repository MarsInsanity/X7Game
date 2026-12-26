// SPDX-License-Identifier: GPL-3.0-or-later
// avpcheck - the AVP memory driver (drivers/soc/nzeus-ram.c, put together from
// the patches) runs here with a made-up memory, clock and AVP firmware.
//
// The driver gives 79 MiB to Linux once two readings, 10 s apart, found them
// the same. If it gives them away while the firmware still writes there, both
// are corrupted. So: every byte is read twice, at least 10 s apart, from RAM
// and not from the CPU cache; one changed byte anywhere starts the check
// again; memory that keeps changing stays locked.
//
// With X7 Game's stand-in on the AVP there is no firmware: the brightness comes
// at once and the memory after a short second look at the areas a firmware
// would write to. Whatever is not exactly the stand-in goes the long way.
//
// Time passes only in msleep() and, a little, while memory is read.
#include <errno.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/types.h>

typedef uint8_t u8;
typedef uint32_t u32;
typedef uint64_t phys_addr_t;

/* ---- the kernel, as far as the driver sees it ---- */

#define HZ		250
#define PAGE_SHIFT	14
#define PAGE_SIZE	(1UL << PAGE_SHIFT)
#define GFP_KERNEL	0
#define MAX_NICE	19
#define __iomem
#define BIT(n)		(1U << (n))
#define ARRAY_SIZE(a)	(sizeof(a) / sizeof((a)[0]))
#define DIV_ROUND_CLOSEST(a, b)	(((a) + (b) / 2) / (b))
#define min_t(t, a, b)	((t)(a) < (t)(b) ? (t)(a) : (t)(b))
#define offset_in_page(p)	((uintptr_t)(p) & (PAGE_SIZE - 1))
#define IS_ERR(p)	((uintptr_t)(p) >= (uintptr_t)-4095)
#define PTR_ERR(p)	((long)(intptr_t)(p))
#define EXPORT(x)

static unsigned long jiffies;
static unsigned long slept;		/* jiffies spent in msleep() */

#define time_in_range_open(a, b, c) \
	((long)((a) - (b)) >= 0 && (long)((a) - (c)) < 0)
static unsigned long msecs_to_jiffies(unsigned int m) { return (m * HZ + 999UL) / 1000; }
static unsigned int jiffies_to_msecs(unsigned long j) { return j * (1000 / HZ); }

struct device { void *drv; const void *of_node; };
struct attribute { const char *name; };
struct device_attribute { struct attribute attr; };
struct platform_device { struct device dev; };
struct device_node { int x; };
struct of_device_id { const char *compatible; };
struct reserved_mem { phys_addr_t base, size; };
struct mutex { int held; };
struct completion { int done; };
struct task_struct { int nice; };
struct platform_driver {
	int (*probe)(struct platform_device *);
	struct {
		const char *name;
		const struct of_device_id *of_match_table;
		void *dev_groups;
		bool suppress_bind_attrs;
	} driver;
};
struct backlight_properties { int type, max_brightness, scale, brightness; };
struct backlight_device { void *data; int level; };
struct backlight_ops { int (*update_status)(struct backlight_device *); };
#define BACKLIGHT_RAW			1
#define BACKLIGHT_SCALE_NON_LINEAR	2

#define DEVICE_ATTR_ADMIN_RO(n) \
	struct device_attribute dev_attr_##n = { { #n } }; \
	ssize_t (*show_##n)(struct device *, struct device_attribute *, char *) = n##_show
#define DEVICE_ATTR_ADMIN_RW(n) \
	struct device_attribute dev_attr_##n = { { #n } }; \
	ssize_t (*show_##n)(struct device *, struct device_attribute *, char *) = n##_show
#define ATTRIBUTE_GROUPS(n)	static void *n##_groups[] = { n##_attrs, NULL }
#define builtin_platform_driver(d) \
	static struct platform_driver *the_driver = &d

/* ---- memory: the region, and whether the cache was emptied for each page ---- */

static u8 *ram;				/* what is at REGION_START */
static phys_addr_t ram_base, ram_size;
static u8 *dropped;			/* per piece: its line is out of the cache */
static void *phys_to_virt(phys_addr_t p) { return ram + (p - ram_base); }

static int fails;
static void must(int cond, const char *fmt, ...)
{
	va_list ap;

	if (cond)
		return;
	fails++;
	printf("FAIL: ");
	va_start(ap, fmt);
	vprintf(fmt, ap);
	va_end(ap);
	printf("\n");
	if (fails == 20) {
		puts("FAIL: ...and so on");
		exit(1);
	}
}

static void dma_cache_wback_inv(unsigned long p, unsigned long n)
{
	size_t at = (u8 *)p - ram;

	must(at + n <= ram_size, "the cache is emptied outside the region");
	memset(dropped + at / 16, 1, (at + n + 15) / 16 - at / 16);
}
static void dma_cache_wback(unsigned long p, unsigned long n) { (void)p; (void)n; }

/* when each piece of the region was read first and last, and how often (no
 * piece belongs to two areas: those start at multiples of 16) */
#define PIECE	16
static u32 *first_at, *last_at;
static unsigned int *reads;
static u32 xxh32(const void *data, size_t len, u32 seed)
{
	const u8 *p = data;
	size_t at = p - ram, i;
	uint64_t h = seed ^ 0x9e3779b97f4a7c15ULL, w;

	must(at + len <= ram_size, "memory outside the region is read");
	must(at % PIECE == 0, "a reading starts inside a piece: +0x%zx", at);
	for (i = at / PIECE; i < (at + len + PIECE - 1) / PIECE; i++) {
		must(dropped[i], "a line at +0x%zx is read that may come from the cache", i * PIECE);
		dropped[i] = 0;
		if (!reads[i]++)
			first_at[i] = jiffies;
		last_at[i] = jiffies;
	}
	for (i = 0; i + 8 <= len; i += 8) {
		memcpy(&w, p + i, 8);
		h = (h ^ w) * 0x100000001b3ULL;
		h ^= h >> 29;
	}
	for (; i < len; i++)
		h = (h ^ p[i]) * 0x100000001b3ULL;
	return h ^ h >> 32;
}

/* ---- the AVP firmware: writes when its time has come ---- */

static struct { bool on; size_t at; unsigned long next, every; u8 *last; } avp;
static void avp_runs(void)
{
	while (avp.on && (long)(jiffies - avp.next) >= 0) {
		ram[avp.at]++;
		avp.next += avp.every;
		if (!avp.every)
			avp.on = false;
	}
}
static void cond_resched(void)
{
	static unsigned int n;

	/* 79 MiB take about 1.3 s, the time of the console's RAM */
	if (!(++n % 15)) {
		jiffies++;
		avp_runs();
	}
}
static void msleep(unsigned int ms)
{
	unsigned long j = msecs_to_jiffies(ms) + 1;

	must(ms <= 10008, "sleeps %u ms at once", ms);
	slept += j;
	while (j--) {
		jiffies++;
		avp_runs();
	}
}

/* ---- the rest ---- */

static struct task_struct me, *current = &me;
static void set_user_nice(struct task_struct *t, int n) { t->nice = n; }
static bool no_thread;
static int (*thread_fn)(void *);
static void *thread_arg;
static void *kthread_run(int (*fn)(void *), void *arg, const char *name)
{
	(void)name;
	if (no_thread)
		return (void *)(intptr_t)-ENOMEM;
	thread_fn = fn;
	thread_arg = arg;
	return &me;
}
static int bls, bls_done;		/* backlights; those there when release may go on */
static void init_completion(struct completion *c) { c->done = 0; }
static void complete_all(struct completion *c)
{
	if (!c->done)
		bls_done = bls;
	c->done = 1;
}
static void wait_for_completion(struct completion *c)
{
	must(c->done, "release waits for a reading that will never come");
}
static void mutex_init(struct mutex *m) { m->held = 0; }
static void mutex_lock(struct mutex *m) { must(!m->held, "locked twice"); m->held = 1; }
static void mutex_unlock(struct mutex *m) { must(m->held, "not locked"); m->held = 0; }

static unsigned long freed;		/* pages */
static unsigned long free_reserved_area(void *a, void *b, int poison, const char *s)
{
	(void)poison; (void)s;
	must(a == ram && b == ram + ram_size, "not the whole region is given to Linux");
	freed += ((u8 *)b - (u8 *)a) >> PAGE_SHIFT;
	return freed;
}

static u32 pwm[3];
static struct backlight_device bl;
static void *devm_ioremap(struct device *d, unsigned long a, size_t n) { (void)d; (void)a; (void)n; return pwm; }
static u32 readl(const void *p) { return *(const u32 *)p; }
static u8 readb(const void *p) { return *(const u8 *)p; }
static void writel(u32 v, void *p) { *(u32 *)p = v; }
static void writeb(u8 v, void *p) { *(u8 *)p = v; }
static void *bl_get_data(struct backlight_device *b) { return b->data; }
static int backlight_get_brightness(struct backlight_device *b) { return b->level; }
static struct backlight_device *devm_backlight_device_register(struct device *d, const char *n,
	struct device *p, void *data, const struct backlight_ops *o, struct backlight_properties *pr)
{
	(void)d; (void)n; (void)p; (void)o; (void)pr;
	bl.data = data;
	bls++;
	return &bl;
}

static char said[4096];			/* the kernel log */
static void dev_say(const char *fmt, ...)
{
	size_t n = strlen(said);
	va_list ap;

	va_start(ap, fmt);
	vsnprintf(said + n, sizeof(said) - n, fmt, ap);
	va_end(ap);
}
#define dev_info(d, ...)	dev_say(__VA_ARGS__)
#define dev_warn(d, ...)	dev_say(__VA_ARGS__)
#define dev_err(d, ...)		dev_say(__VA_ARGS__)
#define dev_err_probe(d, e, ...)	(dev_say(__VA_ARGS__), e)
static ssize_t sysfs_emit_at(char *buf, int at, const char *fmt, ...)
{
	va_list ap;
	int n;

	va_start(ap, fmt);
	n = vsnprintf(buf + at, 4096 - at, fmt, ap);
	va_end(ap);
	return n;
}
#define sysfs_emit(b, ...)	sysfs_emit_at(b, 0, __VA_ARGS__)
static bool sysfs_streq(const char *a, const char *b)
{
	size_t n = strlen(b);

	return !strncmp(a, b, n) && (!a[n] || !strcmp(a + n, "\n"));
}
static void *dev_get_drvdata(struct device *d) { return d->drv; }
static void platform_set_drvdata(struct platform_device *p, void *v) { p->dev.drv = v; }
static void *devm_kzalloc(struct device *d, size_t n, int f) { (void)d; (void)f; return calloc(1, n); }
/* the device tree's memory-regions: the AVP's memory, and what it was given to
 * run, a page at 0x01100000 */
static struct device_node nodes[2];
static struct reserved_mem region, code_region;
static bool no_code_region;
static u32 code_page[4096];
static struct device_node *of_parse_phandle(const void *n, const char *p, int i)
{
	(void)n; (void)p;
	return i > 1 || (i == 1 && no_code_region) ? NULL : &nodes[i];
}
static struct reserved_mem *of_reserved_mem_lookup(struct device_node *n)
{
	return n == &nodes[1] ? &code_region : &region;
}
static void of_node_put(struct device_node *n) { (void)n; }
static char _text[1];
#define __pa_symbol(p)	((phys_addr_t)(uintptr_t)(p))
static uintptr_t CKSEG1ADDR(phys_addr_t p)
{
	return p == 0x01100000 ? (uintptr_t)code_page : (uintptr_t)p;
}

#include "nzeus-ram.c"

/* ---- the checks ---- */

static struct platform_device pdev;
#define SEC	((unsigned long)HZ)
#define REGION	((size_t)(REGION_END - REGION_START))

/* what the bootloader gave the AVP: X7 Game's five instructions, or others */
static void given(bool stand_in_code)
{
	static const u32 five[] = { 0x3c08b880, 0x24090002, 0xa109006b, 0x03e00008, 0 };

	memset(code_page, 0, sizeof(code_page));
	memcpy(code_page, five, sizeof(five));
	if (!stand_in_code)
		code_page[1] = 0x24090003;
	code_region = (struct reserved_mem){ 0x01100000, 0x4000 };
	no_code_region = false;
}

static int bls_probe;			/* the backlight was there right away */

/* a new start of the console at the time j; writes: when and where the
 * firmware writes (every 0: once); without the thread: none could be made */
static struct nzeus_ram *start(unsigned long j, bool thread)
{
	free(pdev.dev.drv);
	memset(&pdev, 0, sizeof(pdev));
	jiffies = j;
	slept = 0;
	freed = 0;
	bls = 0;
	said[0] = 0;

	memset(reads, 0, (REGION / PIECE + 2) * sizeof(*reads));
	memset(dropped, 0, REGION / 16 + 1);
	pwm[0] = 0x80;
	pwm[1] = 0;
	pwm[2] = 100u << 16 | 170;	/* what the bootloader leaves */
	no_thread = !thread;
	thread_fn = NULL;
	me.nice = 0;
	must(the_driver->probe(&pdev) == 0, "the driver does not start");
	bls_probe = bls;
	if (thread) {
		must(thread_fn != NULL, "no thread for the start's reading");
		if (thread_fn)
			thread_fn(thread_arg);
		must(me.nice == MAX_NICE, "the start's reading is not at the lowest priority");
		/* (release holds the lock for its 10 s, and registering a
		 * backlight needs it) */
		must(bls_done == bls, "release may go on before the backlight is there");
	}
	return pdev.dev.drv;
}

static void writes(size_t at, unsigned long when, unsigned long every)
{
	avp.on = true;
	avp.at = at;
	avp.next = when;
	avp.every = every;
}

static ssize_t release(void)
{
	return release_store(&pdev.dev, NULL, "release\n", 8);
}

/* every place was read at least twice, and the last reading was made at least
 * 10 s after the first */
static void read_well(const char *what)
{
	size_t i, few = 0;
	u32 least = ~0u;

	for (i = 0; i < REGION / PIECE; i++) {
		few += reads[i] < 2;
		if (last_at[i] - first_at[i] < least)
			least = last_at[i] - first_at[i];
	}
	must(!few, "%s: %zu pieces were not read twice", what, few);
	must(least >= 10 * SEC, "%s: a place's last reading came %u ms after its first", what, least * 4);
}

/* the stand-in's way: the areas a firmware would write to were read twice, at
 * least 250 ms apart, and nothing else */
static void read_quickly(const char *what)
{
	size_t i, k, wrong = 0;
	u32 least = ~0u;

	for (k = 0; k < ARRAY_SIZE(avp_areas); k++) {
		size_t from = avp_areas[k].start - REGION_START, to = from + avp_areas[k].len;

		for (i = from / PIECE; i < to / PIECE; i++) {
			wrong += reads[i] != (avp_areas[k].early ? 2 : 0);
			if (avp_areas[k].early && last_at[i] - first_at[i] < least)
				least = last_at[i] - first_at[i];
		}
	}
	must(!wrong, "%s: %zu pieces were not read as often as they should", what, wrong);
	must(least >= SEC / 4, "%s: a place's last reading came %u ms after its first", what, least * 4);
}

/* anything but exactly the stand-in: the long way */
static void the_long_way(const char *what)
{
	unsigned long t = 1000;

	start(t, true);
	must(!bls_probe && bls == 1, "%s: %d backlight(s) at once, %d after a second", what, bls_probe, bls);
	must(release() == 8 && freed && jiffies - t >= 10 * SEC, "%s: released after %lu ms", what, (jiffies - t) * 4);
	read_well(what);
}

int main(void)
{
	static const unsigned long starts[] = { 0, 1000, -300UL * HZ, -12UL * HZ, -5UL * HZ, -2UL * HZ, -1UL };
	size_t places[64], i, k, np = 0;
	struct nzeus_ram *r;
	char buf[4096];
	unsigned long t;
	ssize_t rc;

	region.base = ram_base = REGION_START;
	region.size = ram_size = REGION;
	/* (a page more on both sides, not to be touched) */
	ram = mmap(NULL, REGION + 2 * PAGE_SIZE + 65536, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
	ram = (u8 *)(((uintptr_t)ram + PAGE_SIZE + 16383) & ~16383UL) ;
	/* the region starts 0x3000 behind a page's start, as on the console */
	if (mprotect(ram, (REGION + 0x3000 + 16383) & ~16383UL, PROT_READ | PROT_WRITE))
		return perror("mprotect"), 2;
	ram += REGION_START & 16383;
	dropped = malloc(REGION / 16 + 1);
	reads = calloc(REGION / PIECE + 2, sizeof(*reads));
	first_at = calloc(REGION / PIECE + 2, sizeof(*first_at));
	last_at = calloc(REGION / PIECE + 2, sizeof(*last_at));
	for (i = 0; i + 4 <= REGION; i += 4096)
		memcpy(ram + i, &(u32){ (u32)i * 2654435761u }, 4);

	/* nothing writes: given to Linux once, after 10 s, wherever the
	 * kernel's clock stands (it starts 5 minutes before its overflow) */
	given(false);
	for (i = 0; i < ARRAY_SIZE(starts); i++) {
		r = start(starts[i], true);
		must(bls == 1, "no early backlight though nothing writes");
		must(jiffies - starts[i] < 4 * SEC, "the start's part takes %lu ms", (jiffies - starts[i]) * 4);
		jiffies = starts[i] + 5 * SEC;	/* the menu is up long since */
		t = slept;
		rc = release();
		must(rc == 8 && freed == REGION >> PAGE_SHIFT && r->released, "quiet memory is not released (%zd, %lu pages)", rc, freed);
		must(slept - t < 9 * SEC, "release waited %lu ms: not only for the rest of the 10 s", (slept - t) * 4);
		read_well("quiet");
		must(bls == 1, "two backlights");
		must(release() == -EALREADY && freed == REGION >> PAGE_SHIFT, "released twice");
		must(avp_check_show(&pdev.dev, NULL, buf) > 0 && !strncmp(buf, "RELEASED", 8), "avp_check after the release: %s", buf);
	}
	/* asked a minute later: no wait at all */
	start(0, true);
	jiffies = 60 * SEC;
	t = slept;
	must(release() == 8 && slept == t, "waits %lu ms though the first reading is a minute old", (slept - t) * 4);
	read_well("a minute later");
	/* no thread at the start: both readings now */
	start(0, false);
	must(!bls && strstr(said, "no thread"), "nothing said about the missing thread");
	must(release() == 8 && jiffies >= 10 * SEC && freed, "without the thread there is no release");
	must(bls == 1, "without the thread there is no backlight");
	read_well("without the thread");
	puts("ok: quiet memory is given to Linux once, every byte read twice from RAM, 10 s apart");

	/* one byte anywhere: at each area's edges, at a page's, and some more */
	for (i = 0; i < ARRAY_SIZE(avp_areas); i++) {
		size_t at = avp_areas[i].start - REGION_START, len = avp_areas[i].len;

		places[np++] = at;
		places[np++] = at + len - 1;
		places[np++] = at + len / 3;
		places[np++] = ((at + len / 2) & ~(PAGE_SIZE - 1)) - (REGION_START & (PAGE_SIZE - 1));
	}
	srand(1);
	while (np < 28)
		places[np++] = (((size_t)rand() << 15) ^ (size_t)rand()) % REGION;
	for (k = 0; k < np; k++) {
		/* once, after the start's readings: the check begins anew, and
		 * the memory is given away when that one finds it quiet */
		r = start(0, true);
		writes(places[k], jiffies + SEC / 2, 0);
		t = jiffies;
		rc = release();
		must(rc == 8 && r->released, "+0x%zx written once: refused for good (%zd)", places[k], rc);
		must(!avp.on && strstr(said, "another 10 s") && jiffies - t >= 20 * SEC,
		     "+0x%zx written once: not noticed (released after %lu ms)", places[k], (jiffies - t) * 4);
		/* again and again: never */
		r = start(0, true);
		writes(places[k], jiffies + SEC, 3 * SEC);
		rc = release();
		must(rc == -EBUSY && !freed && !r->released, "+0x%zx keeps changing and is released (%zd)", places[k], rc);
		must(strstr(said, "memory stays locked") != NULL, "nothing said about it");
		rc = release();
		must(rc == -EBUSY && !freed, "+0x%zx keeps changing: released when asked again", places[k]);
		must(avp_check_show(&pdev.dev, NULL, buf) > 0 && strstr(buf, "CHANGED") && strstr(buf, "AVP_RUNNING"), "avp_check: %s", buf);
		avp.on = false;
	}
	puts("ok: one byte changed anywhere: checked again; one that keeps changing: stays locked");

	/* the backlight a second after the start: only if the two areas the
	 * firmware always writes are quiet */
	for (i = 0; i < ARRAY_SIZE(avp_areas); i++) {
		writes(avp_areas[i].start - REGION_START + 77, 0, SEC / 4);
		start(0, true);
		must(bls == !avp_areas[i].early, "%s is written to: %d backlight(s) after a second", avp_areas[i].name, bls);
		must(release() == -EBUSY && !freed, "%s is written to and released", avp_areas[i].name);
		avp.on = false;
	}
	puts("ok: the early backlight only while the firmware's own areas are quiet");

	/* the stand-in: brightness at once, the memory as soon as it is asked
	 * for, and only the areas a firmware would write to are looked at */
	given(true);
	for (i = 0; i < ARRAY_SIZE(starts); i++) {
		r = start(starts[i], true);
		must(bls_probe == 1 && bls == 1, "stand-in: %d backlight(s) at once, %d later", bls_probe, bls);
		must(jiffies - starts[i] < SEC, "stand-in: the start's part takes %lu ms", (jiffies - starts[i]) * 4);
		t = slept;
		rc = release();
		must(rc == 8 && freed == REGION >> PAGE_SHIFT && r->released, "stand-in: not released (%zd, %lu pages)", rc, freed);
		must(slept - t <= SEC / 4 + 3, "stand-in: release waited %lu ms", (slept - t) * 4);
		must(jiffies - starts[i] < SEC, "stand-in: released only after %lu ms", (jiffies - starts[i]) * 4);
		read_quickly("stand-in");
		must(bls == 1, "stand-in: two backlights");
		must(release() == -EALREADY && freed == REGION >> PAGE_SHIFT, "stand-in: released twice");
	}
	/* asked for later: no wait */
	start(0, true);
	jiffies = 2 * SEC;
	t = slept;
	must(release() == 8 && slept == t, "stand-in: waits %lu ms though the first reading is a second old", (slept - t) * 4);
	/* no thread: the full check, as nothing was read yet */
	start(0, false);
	must(bls_probe == 1 && release() == 8 && jiffies >= 10 * SEC, "stand-in, without the thread: released after %lu ms", jiffies * 4);
	read_well("stand-in, without the thread");
	/* it is there, and something writes all the same */
	for (i = 0; i < ARRAY_SIZE(avp_areas); i++) {
		if (!avp_areas[i].early)
			continue;
		for (k = 0; k < 3; k++) {
			size_t at = avp_areas[i].start - REGION_START + k * (avp_areas[i].len - 1) / 2;

			start(0, true);
			writes(at, jiffies + 1, SEC / 100);
			must(release() == -EBUSY && !freed, "stand-in: +0x%zx is written to and released", at);
			must(strstr(said, "another 10 s") && strstr(said, "stays locked"), "stand-in: nothing said about the writing");
			start(0, true);
			writes(at, jiffies + 1, 0);
			must(release() == 8 && jiffies >= 10 * SEC, "stand-in: +0x%zx written once: released after %lu ms", at, jiffies * 4);
			avp.on = false;
		}
	}
	/* exactly the stand-in, in its own page, or the long way */
	for (i = 0; i < 5; i++) {
		given(true);
		code_page[i] ^= 1u << (i * 7);
		the_long_way("another program");
	}
	given(true);
	no_code_region = true;
	the_long_way("no page kept");
	given(true);
	code_region.base += 0x4000;
	the_long_way("another page kept");
	given(true);
	code_region.size = 16;
	the_long_way("too small a page kept");
	puts("ok: with the stand-in the brightness comes at once and the memory within a second; anything else goes the long way");

	/* not our word, not our region */
	given(false);
	start(0, true);
	must(release_store(&pdev.dev, NULL, "releas\n", 7) == -EINVAL && !freed, "another word releases");
	region.size -= 4;
	must(the_driver->probe(&pdev) == -EINVAL, "another region is accepted");

	printf(fails ? "SOME AVP CHECKS FAILED\n" : "ALL AVP CHECKS PASSED\n");
	return fails != 0;
}

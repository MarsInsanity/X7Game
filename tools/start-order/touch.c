/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * touch - a QEMU plug-in that writes down which parts of a program are used,
 * and in which order (README.md: what for).
 *
 *   qemu-system-mipsel ... -plugin file=touch.so,out=DIR,p=ELF[,p=ELF...]
 *
 * ELF: a statically linked program for a fixed address, exactly the file the
 * emulated console runs. DIR gets a touch-NAME.txt for each: a line per 16
 * bytes of the program that were run, read or written,
 *
 *   NUMBER KIND ADDRESS
 *
 * NUMBER counts up over all programs, KIND is the sum of 1 (run), 2 (read)
 * and 4 (written), ADDRESS is hexadecimal.
 *
 * All of these programs start at the same address, so a piece of code is
 * recognised by its bytes. Data belongs to the program whose code ran last;
 * so does what the kernel reads and writes for it.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "qemu-plugin.h"

QEMU_PLUGIN_EXPORT int qemu_plugin_version = QEMU_PLUGIN_VERSION;

#define BASE	0x400000u		/* where the programs start */
#define SPAN	0x800000u		/* and the most they may take */
#define GRAIN	16
#define PROGS	12
#define SEGS	8

struct prog {
	const char *name;
	uint8_t *file;
	size_t size;
	struct { uint32_t off, va, len; } seg[SEGS];	/* what gets loaded */
	int nseg;
	uint32_t *first;		/* per grain: its NUMBER, 0 = not used */
	uint8_t *kind;
};

struct block {				/* a piece of translated code */
	int prog;			/* -1: none of ours */
	uint32_t va, len;
	int seen;
};

static struct prog prog[PROGS];
static int nprog, running = -1;		/* whose code ran last */
static uint32_t number;
static const char *out = ".";

static uint32_t le32(const uint8_t *b)
{
	return b[0] | b[1] << 8 | b[2] << 16 | (uint32_t)b[3] << 24;
}

static void stop(const char *what, const char *which)
{
	fprintf(stderr, "touch: %s: %s\n", which, what);
	exit(1);
}

static void load(const char *path)
{
	const char *slash = strrchr(path, '/');
	struct prog *p = &prog[nprog];
	FILE *f = fopen(path, "rb");
	uint32_t ph;
	int i, n;

	if (nprog == PROGS || !f)
		stop(f ? "too many programs" : "cannot be opened", path);
	fseek(f, 0, SEEK_END);
	p->size = ftell(f);
	rewind(f);
	p->file = malloc(p->size + 1);
	if (fread(p->file, 1, p->size, f) != p->size || p->size < 52 ||
	    memcmp(p->file, "\177ELF\1\1", 6))
		stop("not a 32-bit little-endian ELF file", path);
	fclose(f);
	p->name = strdup(slash ? slash + 1 : path);
	ph = le32(p->file + 28);
	n = p->file[44];
	if (ph + 32 * n > p->size)
		stop("cut short", path);
	for (i = 0; i < n && p->nseg < SEGS; i++) {
		const uint8_t *h = p->file + ph + 32 * i;

		if (le32(h) != 1)	/* PT_LOAD */
			continue;
		p->seg[p->nseg].off = le32(h + 4);
		p->seg[p->nseg].va = le32(h + 8);
		p->seg[p->nseg].len = le32(h + 16);
		if (p->seg[p->nseg].off + p->seg[p->nseg].len > p->size)
			stop("cut short", path);
		p->nseg++;
	}
	p->first = calloc(SPAN / GRAIN, sizeof(*p->first));
	p->kind = calloc(SPAN / GRAIN, 1);
	nprog++;
}

/* are these the program's bytes at that address? */
static int is_of(const struct prog *p, uint32_t va, const uint8_t *b, uint32_t n)
{
	int s;

	for (s = 0; s < p->nseg; s++)
		if (va >= p->seg[s].va &&
		    va + n <= p->seg[s].va + p->seg[s].len)
			return !memcmp(p->file + p->seg[s].off +
				       (va - p->seg[s].va), b, n);
	return 0;
}

static void mark(struct prog *p, uint32_t va, int kind)
{
	uint32_t g = (va - BASE) / GRAIN;

	if (va - BASE >= SPAN)
		return;
	if (!p->first[g])
		p->first[g] = ++number;
	p->kind[g] |= kind;
}

static void on_run(unsigned int cpu, void *arg)
{
	struct block *b = arg;
	uint32_t a;

	(void)cpu;
	running = b->prog;
	if (running < 0 || b->seen)
		return;
	b->seen = 1;
	for (a = b->va & ~(GRAIN - 1); a < b->va + b->len; a += GRAIN)
		mark(&prog[running], a, 1);
}

static void on_memory(unsigned int cpu, qemu_plugin_meminfo_t info,
		      uint64_t va, void *arg)
{
	int p = (int)(intptr_t)arg;	/* -1: the kernel */

	(void)cpu;
	if (p < 0)
		p = running;
	if (p >= 0 && (uint32_t)va - BASE < SPAN)
		mark(&prog[p], va, qemu_plugin_mem_is_store(info) ? 4 : 2);
}

static void on_translate(qemu_plugin_id_t id, struct qemu_plugin_tb *tb)
{
	uint32_t va = qemu_plugin_tb_vaddr(tb), len = 0;
	size_t n = qemu_plugin_tb_n_insns(tb), i;
	int p = -1;

	(void)id;
	if (va < 0x80000000u) {		/* not the kernel */
		struct block *b = calloc(1, sizeof(*b));
		uint8_t code[4096];

		for (i = 0; i < n && len + 4 <= sizeof(code); i++, len += 4)
#if QEMU_PLUGIN_VERSION >= 3	/* from QEMU 9.1 on */
			qemu_plugin_insn_data(qemu_plugin_tb_get_insn(tb, i),
					      code + len, 4);
#else
			memcpy(code + len, qemu_plugin_insn_data(
			       qemu_plugin_tb_get_insn(tb, i)), 4);
#endif
		if (running >= 0 && is_of(&prog[running], va, code, len))
			p = running;
		for (i = 0; p < 0 && (int)i < nprog; i++)
			if (is_of(&prog[i], va, code, len))
				p = i;
		b->prog = p;
		b->va = va;
		b->len = len;
		qemu_plugin_register_vcpu_tb_exec_cb(tb, on_run,
						     QEMU_PLUGIN_CB_NO_REGS, b);
		if (p < 0)
			return;
	}
	for (i = 0; i < n; i++)
		qemu_plugin_register_vcpu_mem_cb(
			qemu_plugin_tb_get_insn(tb, i), on_memory,
			QEMU_PLUGIN_CB_NO_REGS, QEMU_PLUGIN_MEM_RW,
			(void *)(intptr_t)p);
}

static void on_exit_(qemu_plugin_id_t id, void *arg)
{
	int i;

	(void)id;
	(void)arg;
	for (i = 0; i < nprog; i++) {
		uint32_t g, n = 0;
		char path[512];
		FILE *f;

		snprintf(path, sizeof(path), "%s/touch-%s.txt", out, prog[i].name);
		f = fopen(path, "w");
		if (!f)
			stop("cannot be written", path);
		for (g = 0; g < SPAN / GRAIN; g++) {
			if (!prog[i].first[g])
				continue;
			fprintf(f, "%u %u %x\n", prog[i].first[g],
				prog[i].kind[g], BASE + g * GRAIN);
			n++;
		}
		fclose(f);
		fprintf(stderr, "touch: %s: %u KB used\n", prog[i].name,
			n * GRAIN >> 10);
	}
}

QEMU_PLUGIN_EXPORT int qemu_plugin_install(qemu_plugin_id_t id,
		const qemu_info_t *info, int argc, char **argv)
{
	int i;

	(void)info;
	for (i = 0; i < argc; i++) {
		if (!strncmp(argv[i], "out=", 4))
			out = strdup(argv[i] + 4);
		else if (!strncmp(argv[i], "p=", 2))
			load(argv[i] + 2);
		else
			stop("unknown option", argv[i]);
	}
	qemu_plugin_register_vcpu_tb_trans_cb(id, on_translate);
	qemu_plugin_register_atexit_cb(id, on_exit_, NULL);
	return 0;
}

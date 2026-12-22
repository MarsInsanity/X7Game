// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * memstat - where the RAM goes, read from /proc: the Memory page's numbers
 * (mempage.c) and the last game's peak. No drawing here, so the reading
 * can be measured on its own.
 *
 * One sample (memstat_read()) reads /proc/meminfo, then for every process
 * its status and, for a user process, its smaps_rollup (PSS; the kernel
 * has it: CONFIG_PROC_PAGE_MONITOR, Linux >= 4.14). A kernel without it
 * gives RSS instead (m->pss 0): shared pages then count in every process
 * that maps them. The bar's five parts add up to MemTotal:
 *
 *   X7 Game     the frontend's PSS
 *   System      the other user processes' PSS
 *   File cache  Cached + Buffers - Shmem, less the file pages the
 *               processes map (those are in their PSS already): what the
 *               kernel gives back when a game needs it
 *   Free        MemFree
 *   Kernel      what is left: Slab, KernelStack, PageTables, vmalloc,
 *               zram's pool, tmpfs files nobody maps
 *
 * The test build reads a fixture: X7FE_ROOT's proc/ (path_of()), or
 * X7FE_MEM_PROC when set (a whole proc directory, e.g. the PC's own /proc
 * to measure a sample).
 */
#ifndef X7_MEMSTAT_H
#define X7_MEMSTAT_H

#include <stdint.h>
#include <sys/types.h>

/* the bar's parts, left to right */
enum { MS_FE, MS_SYS, MS_KERNEL, MS_CACHE, MS_FREE, MS_NSEG };

#define MS_MAXP		64	/* user processes kept (the largest) */

struct ms_proc {
	int pid;
	int self;		/* the frontend itself (MS_FE) */
	char comm[16];		/* /proc/<pid>/status's Name */
	uint64_t bytes;		/* PSS, or RSS (memstat.pss 0) */
};

struct memstat {
	int ok;			/* /proc/meminfo was read */
	int pss;		/* the sizes are PSS; 0: RSS (no smaps_rollup) */
	uint64_t total;		/* MemTotal */
	uint64_t seg[MS_NSEG];	/* bytes; they add up to total */
	uint64_t slab, kstack, ptables;	/* the Kernel part's named pieces */
	int nkthreads;		/* kernel threads (one row on the page) */
	int nproc;		/* user processes, all of them */
	int nshown;		/* in p[], largest first */
	struct ms_proc p[MS_MAXP];
	int files;		/* files read by the sample: its cost */
};

/* one sample; 0 ok, -1 /proc/meminfo could not be read */
int memstat_read(struct memstat *m);
/* MemTotal and MemFree alone (one small read, no process); 0 ok */
int memstat_quick(uint64_t *total, uint64_t *freeb);
/* X7 Game + System + Kernel: what is in use (not free, not cache) */
uint64_t memstat_in_use(const struct memstat *m);

/* ------------------------------------------------- the last game
 *
 * launch*.c's hooks around the game (or app) it waits for:
 *   mem_game_begin(name, emu)  before the fork (the name is copied)
 *   mem_note_game(pid)         every turn of the wait loop: it reads
 *                              /proc/<pid>/status (VmHWM) at most every
 *                              MEM_GAME_MS, else returns at once
 *   mem_game_end()             after the loop: the peak is kept as the
 *                              last game's
 * An app run by x7-sandbox (the pid is the sandbox, waiting): its
 * children's peaks are looked up too, by PPid (the kernel has no
 * /proc/<pid>/task/<pid>/children: CONFIG_PROC_CHILDREN is off).
 */
#define MEM_GAME_MS	3000

void mem_game_begin(const char *name, const char *emu);
void mem_note_game(pid_t pid);
void mem_game_end(void);

struct mem_last {
	int have;
	char name[128];		/* the game's name as the list shows it */
	char emu[32];		/* its emulator (a core, pcsx4all), "" an app */
	uint64_t peak;		/* VmHWM, bytes */
};
const struct mem_last *mem_last_game(void);

#endif

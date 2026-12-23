// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * memstat - where the RAM goes, see memstat.h.
 */
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "games.h"
#include "frameclock.h"
#include "memstat.h"

#ifdef X7_HEADLESS
static long cpu_us(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts);
	return (long)ts.tv_sec * 1000000L + ts.tv_nsec / 1000;
}
#endif

/* "/proc" + rel, where this build reads it */
static void proc_path(char *dst, size_t n, const char *rel)
{
	char p[96];

#ifdef X7_HEADLESS
	const char *e = getenv("X7FE_MEM_PROC");

	if (e && e[0]) {
		snprintf(dst, n, "%s%s", e, rel);
		return;
	}
#endif
	snprintf(p, sizeof(p), "/proc%s", rel);
	path_of(dst, n, p);
}

/* the file whole (up to n - 1 bytes), 0-terminated; its length, -1 */
static int slurp(const char *path, char *buf, size_t n)
{
	size_t got = 0;
	ssize_t r;
	int fd = open(path, O_RDONLY | O_CLOEXEC);

	if (fd < 0)
		return -1;
	while (got < n - 1) {
		r = read(fd, buf + got, n - 1 - got);
		if (r < 0 && errno == EINTR)
			continue;
		if (r <= 0)
			break;
		got += (size_t)r;
	}
	close(fd);
	buf[got] = 0;
	return (int)got;
}

/* the line "key:  value" of buf: its value's start, NULL */
static const char *field(const char *buf, const char *key)
{
	size_t kl = strlen(key);
	const char *s = buf;

	while (s && *s) {
		if (!strncmp(s, key, kl) && s[kl] == ':')
			return s + kl + 1;
		s = strchr(s, '\n');
		if (s)
			s++;
	}
	return NULL;
}

/* "key:   1234 kB" in bytes; -1 when the line is not there */
static long long kb_field(const char *buf, const char *key)
{
	const char *v = field(buf, key);

	return v ? strtoll(v, NULL, 10) * 1024 : -1;
}

/* "key:  12" as a number; -1 when the line is not there */
static long long int_field(const char *buf, const char *key)
{
	const char *v = field(buf, key);

	return v ? strtoll(v, NULL, 10) : -1;
}

static uint64_t pos(long long v)
{
	return v > 0 ? (uint64_t)v : 0;
}

int memstat_quick(uint64_t *total, uint64_t *freeb)
{
	char path[600], buf[2048];
	long long t, f;

	proc_path(path, sizeof(path), "/meminfo");
	if (slurp(path, buf, sizeof(buf)) <= 0)
		return -1;
	t = kb_field(buf, "MemTotal");
	f = kb_field(buf, "MemFree");
	if (t <= 0 || f < 0)
		return -1;
	*total = (uint64_t)t;
	*freeb = (uint64_t)f > (uint64_t)t ? (uint64_t)t : (uint64_t)f;
	return 0;
}

uint64_t memstat_in_use(const struct memstat *m)
{
	return m->seg[MS_FE] + m->seg[MS_SYS] + m->seg[MS_KERNEL];
}

/* a user process into p[]: the largest MS_MAXP are kept */
static void keep(struct memstat *m, const struct ms_proc *pr)
{
	int i, small = 0;

	if (m->nshown < MS_MAXP) {
		m->p[m->nshown++] = *pr;
		return;
	}
	for (i = 1; i < MS_MAXP; i++)
		if (m->p[i].bytes < m->p[small].bytes)
			small = i;
	if (pr->bytes > m->p[small].bytes)
		m->p[small] = *pr;
}

static int by_size(const void *a, const void *b)
{
	const struct ms_proc *x = a, *y = b;

	if (x->bytes != y->bytes)
		return x->bytes < y->bytes ? 1 : -1;
	return x->pid - y->pid;
}

/* the frontend is this process (the test build's fixture: the process
 * named x7-frontend) */
static int is_self(int pid, const char *comm)
{
#ifdef X7_HEADLESS
	(void)pid;
	return !strcmp(comm, "x7-frontend");
#else
	(void)comm;
	return pid == (int)getpid();
#endif
}

int memstat_read(struct memstat *m)
{
	char path[600], buf[4096];
	long long cached, buffers, shmem, mfree;
	uint64_t used, procs, mapped_file = 0, cache;
	int npss = 0, nrss = 0;
	DIR *d;
	struct dirent *e;
#ifdef X7_HEADLESS
	long t0 = cpu_us();
#endif

	memset(m, 0, sizeof(*m));
	proc_path(path, sizeof(path), "/meminfo");
	if (slurp(path, buf, sizeof(buf)) <= 0)
		return -1;
	m->files = 1;
	m->total = pos(kb_field(buf, "MemTotal"));
	mfree = kb_field(buf, "MemFree");
	cached = kb_field(buf, "Cached");
	buffers = kb_field(buf, "Buffers");
	shmem = kb_field(buf, "Shmem");
	m->slab = pos(kb_field(buf, "Slab"));
	m->kstack = pos(kb_field(buf, "KernelStack"));
	m->ptables = pos(kb_field(buf, "PageTables"));
	if (!m->total || mfree < 0)
		return -1;
	m->ok = 1;

	proc_path(path, sizeof(path), "");
	d = opendir(path);
	while (d && (e = readdir(d))) {
		struct ms_proc pr;
		long long rss, rss_file, pss, pss_file;
		const char *v;
		int pid, kthread;
		size_t k;

		if (!isdigit((unsigned char)e->d_name[0]))
			continue;
		pid = atoi(e->d_name);
		{
			char p[64];

			snprintf(p, sizeof(p), "/%d/status", pid);
			proc_path(path, sizeof(path), p);
		}
		m->files++;
		if (slurp(path, buf, sizeof(buf)) <= 0)
			continue;	/* gone meanwhile */
		memset(&pr, 0, sizeof(pr));
		pr.pid = pid;
		v = field(buf, "Name");
		if (v) {
			v += strspn(v, " \t");
			for (k = 0; k < sizeof(pr.comm) - 1 && v[k] &&
			     v[k] != '\n'; k++)
				pr.comm[k] = v[k];
		}
		/* a kernel thread has no memory map: no VmSize (a zombie
		 * neither, but it is no kernel thread) */
		v = field(buf, "Kthread");
		if (v)
			kthread = atoi(v) == 1;
		else
			kthread = !field(buf, "VmSize") &&
				  (pid == 2 || int_field(buf, "PPid") == 2);
		if (kthread) {
			m->nkthreads++;
			continue;
		}
		if (!field(buf, "VmSize"))
			continue;	/* a zombie: nothing left */
		rss = kb_field(buf, "VmRSS");
		rss_file = kb_field(buf, "RssFile");
		/* PSS: the shared pages split between the processes that
		 * map them, so the parts add up */
		{
			char p[64];

			snprintf(p, sizeof(p), "/%d/smaps_rollup", pid);
			proc_path(path, sizeof(path), p);
		}
		m->files++;
		pss = pss_file = -1;
		if (slurp(path, buf, sizeof(buf)) > 0) {
			pss = kb_field(buf, "Pss");
			pss_file = kb_field(buf, "Pss_File");
		}
		if (pss >= 0) {
			pr.bytes = (uint64_t)pss;
			mapped_file += pos(pss_file >= 0 ? pss_file : 0);
			npss++;
		} else {
			pr.bytes = pos(rss);
			mapped_file += pos(rss_file);
			nrss++;
		}
		pr.self = is_self(pid, pr.comm);
		m->nproc++;
		if (pr.self)
			m->seg[MS_FE] += pr.bytes;
		else
			m->seg[MS_SYS] += pr.bytes;
		keep(m, &pr);
	}
	if (d)
		closedir(d);
	/* PSS when every process (or most: one may have gone between its
	 * two files) had it; a kernel without smaps_rollup has it for none */
	m->pss = npss > 0 && npss >= nrss;
	qsort(m->p, (size_t)m->nshown, sizeof(m->p[0]), by_size);

	/* the parts, adding up to MemTotal */
	m->seg[MS_FREE] = (uint64_t)mfree > m->total ? m->total :
			  (uint64_t)mfree;
	used = m->total - m->seg[MS_FREE];
	cache = pos(cached) + pos(buffers);
	cache = cache > pos(shmem) ? cache - pos(shmem) : 0;
	cache = cache > mapped_file ? cache - mapped_file : 0;
	procs = m->seg[MS_FE] + m->seg[MS_SYS];
	if (procs > used) {
		/* RSS counts shared pages more than once: never more than
		 * what is used (System gives way first) */
		uint64_t over = procs - used;

		if (m->seg[MS_SYS] >= over) {
			m->seg[MS_SYS] -= over;
		} else {
			m->seg[MS_FE] -= over - m->seg[MS_SYS];
			m->seg[MS_SYS] = 0;
		}
		procs = used;
	}
	if (cache > used - procs)
		cache = used - procs;
	m->seg[MS_CACHE] = cache;
	m->seg[MS_KERNEL] = used - procs - cache;
#ifdef X7_HEADLESS
	/* the test build says each read (none may happen while the page is
	 * closed) and what it cost on this PC (CPU time, user + kernel) */
	fprintf(stderr, "x7fe: mem read files=%d procs=%d kthreads=%d pss=%d "
		"us=%ld total=%llu seg=%llu,%llu,%llu,%llu,%llu\n", m->files,
		m->nproc, m->nkthreads, m->pss, cpu_us() - t0,
		(unsigned long long)m->total,
		(unsigned long long)m->seg[MS_FE],
		(unsigned long long)m->seg[MS_SYS],
		(unsigned long long)m->seg[MS_KERNEL],
		(unsigned long long)m->seg[MS_CACHE],
		(unsigned long long)m->seg[MS_FREE]);
#endif
	return 0;
}

/* ------------------------------------------------- the last game */

static struct {
	int on;
	char name[128], emu[32];
	uint64_t peak;
	long long next;		/* the next sample, now_ms() */
} G;
static struct mem_last last;

void mem_game_begin(const char *name, const char *emu)
{
	memset(&G, 0, sizeof(G));
	snprintf(G.name, sizeof(G.name), "%s", name ? name : "");
	snprintf(G.emu, sizeof(G.emu), "%s", emu ? emu : "");
	G.on = 1;
}

/* VmHWM of pid (and its comm), -1 when it is gone */
static long long hwm_of(int pid, char *comm, size_t cn, long long *ppid)
{
	char path[600], p[48], buf[2048];
	const char *v;
	long long h;
	size_t k;

	snprintf(p, sizeof(p), "/%d/status", pid);
	proc_path(path, sizeof(path), p);
	if (slurp(path, buf, sizeof(buf)) <= 0)
		return -1;
	if (comm && cn) {
		comm[0] = 0;
		v = field(buf, "Name");
		if (v) {
			v += strspn(v, " \t");
			for (k = 0; k < cn - 1 && v[k] && v[k] != '\n'; k++)
				comm[k] = v[k];
			comm[k] = 0;
		}
	}
	if (ppid)
		*ppid = int_field(buf, "PPid");
	h = kb_field(buf, "VmHWM");
	return h < 0 ? 0 : h;
}

void mem_note_game(pid_t pid)
{
	long long now = now_ms(), h;
	char comm[16];

	if (!G.on || pid <= 0 || now < G.next)
		return;
	G.next = now + MEM_GAME_MS;
	h = hwm_of((int)pid, comm, sizeof(comm), NULL);
	if (h > 0 && (uint64_t)h > G.peak)
		G.peak = (uint64_t)h;
	/* a user app: x7-sandbox waits, the app is its child */
	if (h >= 0 && !strcmp(comm, "x7-sandbox")) {
		char path[600];
		DIR *d;
		struct dirent *e;

		proc_path(path, sizeof(path), "");
		d = opendir(path);
		while (d && (e = readdir(d))) {
			long long pp = 0, c;

			if (!isdigit((unsigned char)e->d_name[0]))
				continue;
			c = hwm_of(atoi(e->d_name), NULL, 0, &pp);
			if (pp == (long long)pid && c > 0 &&
			    (uint64_t)c > G.peak)
				G.peak = (uint64_t)c;
		}
		if (d)
			closedir(d);
	}
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: mem game sample pid=%d comm=%s peak=%llu\n",
		(int)pid, h >= 0 ? comm : "-", (unsigned long long)G.peak);
#endif
}

void mem_game_end(void)
{
	if (G.on && G.peak) {
		last.have = 1;
		snprintf(last.name, sizeof(last.name), "%s", G.name);
		snprintf(last.emu, sizeof(last.emu), "%s", G.emu);
		last.peak = G.peak;
#ifdef X7_HEADLESS
		fprintf(stderr, "x7fe: mem last game %s (%s) peak=%llu\n",
			last.name, last.emu, (unsigned long long)last.peak);
#endif
	}
	G.on = 0;
}

const struct mem_last *mem_last_game(void)
{
	return &last;
}

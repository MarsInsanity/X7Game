// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * gamecount - the game counts from one start to the next, see gamecount.h.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

#include "cfgwrite.h"
#include "frameclock.h"
#include "gamecount.h"
#include "games.h"
#include "gmeta.h"
#include "security.h"

/* The first line names the version and the two Hide switches the counts were
 * made with; then a line for each system, Ports the last; then "end". */
#define COUNT_FILE	"/share/system/x7-games.cache"
#define COUNT_HEAD	"x7-games 2"
#define COUNT_MAX	1000000	/* games of one system: more is a damaged file */
/* from the first picture, or from a change made here (a delete, a transfer),
 * to the process: the page has the core first */
#define SETTLE_MS	300
/* the process's file could not be read back: when to look again, and how many
 * times in a row that may happen */
#define AGAIN_MS	5000
#define FAILS_MAX	3

/* what the process has found so far, in memory both see */
static struct job {
	int part;		/* 1: the systems without a game are looked
				   at, so new ones show first; 2: all are */
	struct gcount c[G_MAX_SYSTEMS];
	unsigned char have[G_MAX_SYSTEMS];	/* to be taken from c[] */
	unsigned char wrote;		/* the process wrote the file after
					   finding something */
} *job;
static pid_t pid = -1;
static int on;			/* not in a safe start */
static int check_due;		/* the counts shown are the file's */
static int save_due;		/* they are not what the file says */
static unsigned seen_gen;
static long long not_before;
static int fails;		/* its file could not be read back, in a row */

/* ------------------------------------------------------------ the file */

/* one favourite line of the file, into the kept copy */
static int kfav_add(struct gkept *k, const char *folder, const char *entry,
		    const char *name)
{
	size_t el = strlen(entry), nl = strlen(name);

	if (k->nfav >= G_FAV_MAX ||
	    el >= sizeof(k->fav[0].entry) || nl >= sizeof(k->fav[0].name))
		return -1;
	if (k->nfav == k->favcap) {
		int nc = k->favcap ? k->favcap * 2 : 32;
		void *p = realloc(k->fav, (size_t)nc * sizeof(*k->fav));

		if (!p)
			return -1;
		k->fav = p;
		k->favcap = nc;
	}
	snprintf(k->fav[k->nfav].folder, sizeof(k->fav[0].folder),
		 "%s", folder);
	memcpy(k->fav[k->nfav].entry, entry, el + 1);
	memcpy(k->fav[k->nfav].name, name, nl + 1);
	k->nfav++;
	return 0;
}

static int kept_read(struct gkept *k)
{
	char path[300], line[160], fline[600], head[64];
	FILE *f;
	int ok = 0;

	memset(k, 0, sizeof(*k));
	path_of(path, sizeof(path), COUNT_FILE);
	f = fopen(path, "re");
	if (!f)
		return -1;
	/* i18n: no */
	snprintf(head, sizeof(head), COUNT_HEAD " %d %d\n",
		 gmeta_hide_nongames(), gmeta_hide_unscraped());
	if (fgets(line, sizeof(line), f) && !strcmp(line, head)) {
		while (fgets(line, sizeof(line), f)) {
			struct gcount *c;
			int nfav = 0, j;

			ok = !strcmp(line, "end\n");
			if (ok || k->n == G_MAX_SYSTEMS)
				break;
			c = &k->s[k->n].c;
			/* i18n: no */
			if (sscanf(line, "%31s %d %d %x %lld %lld %d",
				   k->s[k->n].folder, &c->games, &c->files,
				   &c->names, &c->list_size, &c->list_time,
				   &nfav) != 7 ||
			    c->games < 0 || c->games > COUNT_MAX ||
			    nfav < 0 || nfav > G_FAV_MAX)
				break;
			for (j = 0; j < nfav; j++) {
				char *tab, *name;
				size_t l;

				if (!fgets(fline, sizeof(fline), f) ||
				    strncmp(fline, "fav ", 4))
					goto bad;
				l = strlen(fline);
				if (!l || fline[l - 1] != '\n')
					goto bad;
				fline[--l] = 0;
				if (l && fline[l - 1] == '\r')
					fline[--l] = 0;
				tab = strchr(fline + 4, '\t');
				if (!tab)
					goto bad;
				*tab = 0;
				name = tab + 1;
				if (!fline[4] || !*name ||
				    kfav_add(k, k->s[k->n].folder,
					     fline + 4, name))
					goto bad;
			}
			k->n++;
		}
	}
bad:
	fclose(f);
	if (!ok) {
		free(k->fav);
		memset(k, 0, sizeof(*k));
	}
	return ok ? 0 : -1;
}

#ifdef X7_HEADLESS
/* the kept count for one folder, NULL when the file has not got it */
static const struct gcount *kept_of(const struct gkept *k, const char *folder)
{
	int i;

	for (i = 0; i < k->n; i++)
		if (!strcmp(k->s[i].folder, folder))
			return &k->s[i].c;
	return NULL;
}
#endif

/* a line of the file kept for cfgwrite_file() */
static int line_put(char ***raw, int *n, int *cap, const char *fmt, ...)
{
	va_list ap;
	int l;

	va_start(ap, fmt);
	l = vsnprintf(NULL, 0, fmt, ap);
	va_end(ap);
	if (l < 0)
		return -1;
	if (*n == *cap) {
		int nc = *cap ? *cap * 2 : 32;
		char **nr = realloc(*raw, (size_t)nc * sizeof(*nr));

		if (!nr)
			return -1;
		*raw = nr;
		*cap = nc;
	}
	(*raw)[*n] = malloc((size_t)l + 1);
	if (!(*raw)[*n])
		return -1;
	va_start(ap, fmt);
	vsnprintf((*raw)[*n], (size_t)l + 1, fmt, ap);
	va_end(ap);
	(*n)++;
	return 0;
}

static void lines_free(char **raw, int n)
{
	int i;

	for (i = 0; i < n; i++)
		free(raw[i]);
	free(raw);
}

/* found: which counts are newer in job->c[] (in the process) */
static int kept_write(const unsigned char *found)
{
	char path[300];
	char **raw = NULL;
	int i, j, n = 0, cap = 0, rc = -1;

	/* i18n: no */
	if (line_put(&raw, &n, &cap, COUNT_HEAD " %d %d\n",
		     gmeta_hide_nongames(), gmeta_hide_unscraped()))
		goto out;
	for (i = 0; i < G_MAX_SYSTEMS; i++) {
		const char *folder = games_count_folder(i);
		const struct gcount *c = found[i] ? &job->c[i] :
						    games_count_get(i);
		int nf;

		if (!folder)
			continue;
		nf = games_fav_count(folder);
		/* i18n: no */
		if (line_put(&raw, &n, &cap,
			     "%s %d %d %x %lld %lld %d\n",
			     folder, c->games, c->files, c->names, c->list_size,
			     c->list_time, nf))
			goto out;
		for (j = 0; j < nf; j++) {
			char entry[G_ENTRY_MAX], name[128];

			if (games_fav_get(folder, j, entry, sizeof(entry),
					  name, sizeof(name)))
				continue;
			/* i18n: no */
			if (line_put(&raw, &n, &cap, "fav %s\t%s\n",
				     entry, name))
				goto out;
		}
	}
	/* i18n: no */
	if (line_put(&raw, &n, &cap, "end\n"))
		goto out;
	path_of(path, sizeof(path), COUNT_FILE);
	rc = cfgwrite_file(path, (const char *const *)raw, n);
out:
	lines_free(raw, n);
	return rc ? -1 : 0;
}

/* --------------------------------------------------------- the process */

static int same(const struct gcount *a, const struct gcount *b)
{
	return a->games == b->games && a->files == b->files &&
	       a->names == b->names && a->list_size == b->list_size &&
	       a->list_time == b->list_time;
}

/* in the process: look at the card, write the file when it says something
 * else. 0 ok */
static int job_run(int check, int save)
{
	/* (its own: the menu takes the marks in job->have[] away) */
	unsigned char found[G_MAX_SYSTEMS] = { 0 };
	int part, i, changed = 0;
#ifdef X7_HEADLESS
	int nowrite = !strcmp(getenv("X7FE_COUNTS"), "nowrite");
#endif

	for (part = 0; check && part < 2; part++) {
		for (i = 0; i < G_MAX_SYSTEMS; i++) {
			const char *folder = games_count_folder(i);
			const struct gcount *was = games_count_get(i);

			/* (out of memory: the count stays as it is) */
			if (!folder || (was->games > 0) != part ||
			    games_tally(folder, was, &job->c[i]) ||
			    same(was, &job->c[i]))
				continue;
			__sync_synchronize();
			job->have[i] = found[i] = 1;
			changed = save = 1;
		}
		__sync_synchronize();
		job->part = part + 1;
	}
	if (!save)
		return 0;
#ifdef X7_HEADLESS
	/* a test mode: find the changes, but leave the file alone */
	if (nowrite && changed)
		return 1;
#endif
	if (kept_write(found))
		return 1;
	/* the menu reads the file when it is Home and nothing changed there */
	job->wrote = changed;
	__sync_synchronize();
	return 0;
}

static void job_start(void)
{
	pid_t menu = getpid();

	if (!job) {
		job = mmap(NULL, sizeof(*job), PROT_READ | PROT_WRITE,
			   MAP_SHARED | MAP_ANONYMOUS, -1, 0);
		if (job == MAP_FAILED)
			job = NULL;
	}
	if (job) {
		memset(job, 0, sizeof(*job));
		pid = fork();
	}
	if (pid == 0) {
		/* it never outlives the menu, and is the last in line for
		 * the core and (class 3: idle) for the card */
		prctl(PR_SET_PDEATHSIG, SIGKILL);
		if (getppid() != menu)
			_exit(1);
		/* with what it starts (x7-portcfg) a group of its own, which
		 * job_end() ends as a whole */
		setpgid(0, 0);
		signal(SIGTERM, SIG_DFL);
		signal(SIGHUP, SIG_DFL);
		setpriority(PRIO_PROCESS, 0, 19);
		syscall(SYS_ioprio_set, 1, 0, 3 << 13);
#ifdef X7_HEADLESS
		if (!strcmp(getenv("X7FE_COUNTS"), "slow"))
			sleep(60);
#endif
		_exit(job_run(check_due, save_due) ? 1 : 0);
	}
	if (pid < 0) {
		/* no memory for it: the numbers stay as they are */
		check_due = save_due = 0;
		return;
	}
	setpgid(pid, pid);	/* (whoever of the two comes first) */
#ifdef X7_HEADLESS
	/* the test build's clock is not the real one: it waits here, and what
	 * the process found is there at the same frame every time (but for
	 * "slow": a process that is still at it when it has to end; "first":
	 * it waits for the systems that come, and no longer) */
	fprintf(stderr, "x7fe: t=%lld ms: game counts %s\n", now_ms(),
		check_due ? "looked at again" : "kept");
	if (!strcmp(getenv("X7FE_COUNTS"), "first")) {
		while (!job->part)
			usleep(1000);
	} else if (strcmp(getenv("X7FE_COUNTS"), "slow")) {
		siginfo_t si;

		while (waitid(P_PID, (id_t)pid, &si, WEXITED | WNOWAIT) &&
		       errno == EINTR)
			;
	}
#endif
}

#ifdef X7_HEADLESS
/* a test mode, "lostN": the process's file cannot be read back N times */
static int test_lost(void)
{
	const char *m = getenv("X7FE_COUNTS");

	return !strncmp(m, "lost", 4) && fails < atoi(m + 4);
}
#else
#define test_lost()	0
#endif

/* take what was found: the numbers now, a system that comes or goes only
 * with <home>. As gamecount_tick() */
static int job_take(int home)
{
	int i, r = 0, k, part = job->part;

	__sync_synchronize();
	if (job->wrote) {
		/* the process's file has all counts and all favourites: take
		 * them whole, once Home is up and nothing changed here */
		struct gkept *kept;
		int rc;

		if (!home || pid > 0 || sec_child_on())
			return 0;
		if (seen_gen != games_counts_gen) {
			memset(job, 0, sizeof(*job));
			check_due = 1;
			return 0;
		}
		kept = malloc(sizeof(*kept));
		if (!kept)
			goto failed;
		if (kept_read(kept) || test_lost()) {
			free(kept->fav);
			free(kept);
			goto failed;
		}
#ifdef X7_HEADLESS
		for (i = 0; i < G_MAX_SYSTEMS; i++) {
			const char *folder = games_count_folder(i);
			const struct gcount *was, *now;

			if (!folder)
				continue;
			was = games_count_get(i);
			now = kept_of(kept, folder);
			if (!now || same(was, now))
				continue;
			fprintf(stderr, "x7fe: t=%lld ms: game count %s %d -> %d\n",
				now_ms(), folder, was->games, now->games);
		}
#endif
		rc = games_kept_take(kept);
		free(kept->fav);
		free(kept);
		if (rc < 0)
			goto failed;
		fails = 0;
		memset(job, 0, sizeof(*job));
#ifdef X7_HEADLESS
		fprintf(stderr, "x7fe: t=%lld ms: game counts from the process\n",
			now_ms());
#endif
		return 2;
	}
	for (i = 0; i < G_MAX_SYSTEMS; i++) {
		int shows = games_count_get(i)->games > 0;

		struct gcount c = job->c[i];

		/* those that come, and the rest, each together. The process
		 * has not put its favourites in the menu's store yet: -1
		 * makes the next look read this folder again. The whole
		 * file it writes later puts the right date in. */
		c.list_time = -1;
		if (!job->have[i] || part < (shows ? 2 : 1) ||
		    (shows != (c.games > 0) && !home))
			continue;
#ifdef X7_HEADLESS
		fprintf(stderr, "x7fe: t=%lld ms: game count %s %d -> %d\n",
			now_ms(), games_count_folder(i),
			games_count_get(i)->games, c.games);
#endif
		k = games_count_set(i, &c);
		job->have[i] = 0;
		if (k > r)
			r = k;
	}
	if (r == 2)
		games_counts_show();
	return r;
failed:
	/* The card, or no memory for it. What is shown stays, and so does the
	 * file, which is newer: a process looks again in a while. After the
	 * last try nothing is looked at or saved in this session */
	fprintf(stderr, "x7fe: the game counts could not be read back (%d)\n",
		++fails);
	memset(job, 0, sizeof(*job));
	check_due = on = fails < FAILS_MAX;
	save_due = 0;
	not_before = now_ms() + AGAIN_MS;
	return 0;
}

/* ------------------------------------------------------------ the menu */

void gamecount_init(void)
{
	struct gkept *k = NULL;

	/* i18n: no */
	on = !getenv("X7FE_SAFE");
#ifdef X7_HEADLESS
	/* most tests have a card that changes under them, and one start */
	on = on && getenv("X7FE_COUNTS");
#endif
	if (on && !sec_child_on())
		k = malloc(sizeof(*k));
	check_due = k && !kept_read(k) && !games_init_kept(k);
	if (k) {
		free(k->fav);
		free(k);
	}
	if (!check_due)
		games_init();
	else
		seen_gen = games_counts_gen;
#ifdef X7_HEADLESS
	if (on)
		fprintf(stderr, "x7fe: game counts: %s\n",
			check_due ? "from the last time" : "counted");
#endif
}

static void job_end(void)
{
	if (pid <= 0)
		return;		/* what it found waits for Home */
	kill(-pid, SIGKILL);
	while (waitpid(pid, NULL, 0) < 0 && errno == EINTR)
		;
	pid = -1;
	memset(job, 0, sizeof(*job));
	not_before = 0;
}

int gamecount_tick(int home)
{
	int r, st;

	if (!on)
		return 0;
	if (seen_gen != games_counts_gen) {
		/* counted here meanwhile: what the process found is older,
		 * and what of it still waits for Home is looked for again */
		job_end();
		if (job && (job->wrote ||
			    memchr(job->have, 1, sizeof(job->have)))) {
			memset(job, 0, sizeof(*job));
			check_due = 1;
		}
		seen_gen = games_counts_gen;
		save_due = 1;
		not_before = 0;
	}
	if (pid > 0) {
		/* (asked first: what it found is complete once it is gone) */
		if (waitpid(pid, &st, WNOHANG) == pid) {
			pid = -1;
			check_due = save_due = 0;
			if (!WIFEXITED(st) || WEXITSTATUS(st))
				fprintf(stderr, "x7fe: the game counts could "
					"not be kept (%x)\n", st);
		}
		r = job_take(home);
		if (r && pid > 0)
			save_due = 1;	/* it has not written it yet */
		return r;
	}
	r = job ? job_take(home) : 0;
	if ((check_due || save_due) && !sec_child_on()) {
		if (!not_before)
			not_before = now_ms() + SETTLE_MS;
		else if (now_ms() >= not_before && games_share_ready())
			job_start();
	}
	return r;
}

void gamecount_stop(void)
{
	static const unsigned char none[G_MAX_SYSTEMS];

	job_end();
	/* The game that starts now may end with the power, and the next start
	 * goes back into it: its system has to be in the file by then. And who
	 * always goes on that way never sees Home, so the file is made here */
	if (on && (save_due || seen_gen != games_counts_gen) &&
	    !sec_child_on() && games_share_ready() && !kept_write(none))
		save_due = 0;
}

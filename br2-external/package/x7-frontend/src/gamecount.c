// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * gamecount - the game counts from one start to the next, see gamecount.h.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <signal.h>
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
#define COUNT_HEAD	"x7-games 1"
#define COUNT_MAX	1000000	/* games of one system: more is a damaged file */
/* from the first picture, or from a change made here (a delete, a transfer),
 * to the process: the page has the core first */
#define SETTLE_MS	300

/* what the process has found so far, in memory both see */
static struct job {
	int part;		/* 1: the systems without a game are looked
				   at, so new ones show first; 2: all are */
	struct gcount c[G_MAX_SYSTEMS];
	unsigned char have[G_MAX_SYSTEMS];	/* to be taken from c[] */
} *job;
static pid_t pid = -1;
static int on;			/* not in a safe start */
static int check_due;		/* the counts shown are the file's */
static int save_due;		/* they are not what the file says */
static unsigned seen_gen;
static long long not_before;

/* ------------------------------------------------------------ the file */

static int kept_read(struct gkept *k)
{
	char path[300], line[160], head[64];
	FILE *f;
	int ok = 0;

	k->n = 0;
	path_of(path, sizeof(path), COUNT_FILE);
	f = fopen(path, "re");
	if (!f)
		return -1;
	/* i18n: no */
	snprintf(head, sizeof(head), COUNT_HEAD " %d %d\n",
		 gmeta_hide_nongames(), gmeta_hide_unscraped());
	if (fgets(line, sizeof(line), f) && !strcmp(line, head))
		while (fgets(line, sizeof(line), f)) {
			struct gcount *c;

			ok = !strcmp(line, "end\n");
			if (ok || k->n == G_MAX_SYSTEMS)
				break;
			c = &k->s[k->n].c;
			/* i18n: no */
			if (sscanf(line, "%31s %d %d %x %lld %lld",
				   k->s[k->n].folder, &c->games, &c->files,
				   &c->names, &c->list_size,
				   &c->list_time) != 6 ||
			    c->games < 0 || c->games > COUNT_MAX)
				break;
			k->n++;
		}
	fclose(f);
	return ok ? 0 : -1;
}

/* found: which counts are newer in job->c[] (in the process) */
static int kept_write(const unsigned char *found)
{
	char path[300], (*line)[160];
	const char *raw[G_MAX_SYSTEMS + 2];
	int i, n = 0, rc;

	line = malloc((G_MAX_SYSTEMS + 2) * sizeof(*line));
	if (!line)
		return -1;
	/* i18n: no */
	snprintf(line[n], sizeof(*line), COUNT_HEAD " %d %d\n",
		 gmeta_hide_nongames(), gmeta_hide_unscraped());
	raw[n] = line[n];
	n++;
	for (i = 0; i < G_MAX_SYSTEMS; i++) {
		const char *folder = games_count_folder(i);
		const struct gcount *c = found[i] ? &job->c[i] :
						    games_count_get(i);

		if (!folder)
			continue;
		/* i18n: no */
		snprintf(line[n], sizeof(*line), "%s %d %d %x %lld %lld\n",
			 folder, c->games, c->files, c->names, c->list_size,
			 c->list_time);
		raw[n] = line[n];
		n++;
	}
	raw[n++] = "end\n";
	path_of(path, sizeof(path), COUNT_FILE);
	rc = cfgwrite_file(path, raw, n);
	free(line);
	return rc;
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
	int part, i;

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
			job->have[i] = found[i] = save = 1;
		}
		__sync_synchronize();
		job->part = part + 1;
	}
	return save ? kept_write(found) : 0;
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

/* take what was found: the numbers now, a system that comes or goes only
 * with <home>. As gamecount_tick() */
static int job_take(int home)
{
	int i, r = 0, k, part = job->part;

	__sync_synchronize();
	for (i = 0; i < G_MAX_SYSTEMS; i++) {
		int shows = games_count_get(i)->games > 0;

		/* those that come, and the rest, each together */
		if (!job->have[i] || part < (shows ? 2 : 1) ||
		    (shows != (job->c[i].games > 0) && !home))
			continue;
#ifdef X7_HEADLESS
		fprintf(stderr, "x7fe: t=%lld ms: game count %s %d -> %d\n",
			now_ms(), games_count_folder(i),
			games_count_get(i)->games, job->c[i].games);
#endif
		k = games_count_set(i, &job->c[i]);
		job->have[i] = 0;
		if (k > r)
			r = k;
	}
	if (r == 2)
		games_counts_show();
	return r;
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
	free(k);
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
		if (job && memchr(job->have, 1, sizeof(job->have))) {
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

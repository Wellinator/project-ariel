/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the menu thread never waits for a drive. Header-only, CPU only; used by launcher.c and
 * shell/slow_drive_test. The worker's side is launcher/slow_at.h; the rule and the list of the
 * calls are in shell/docs/slow-drives.md.
 *
 * Work that can reach a drive's or the internal SSD's folders is a job on a thread of its own (slow_start), one at a time
 * for each task; the menu thread looks once a turn whether it ended (slow_take) and never waits, joins or locks for it.
 *
 * Not answering. A call that did not return in SLOW_LIMIT_NS makes its storage "not answering" (slow_turn): the job is
 * left behind (it frees itself when the call returns, and nothing it found is used), and every later job is refused
 * there. The limit is 15 s: a sleeping hard disk needs 5 to 10 s to spin up and must not be taken for a dead one, and the
 * kernel gives a disk command 30 s before it resets the device (SD_TIMEOUT, drivers/scsi/sd.h), so a drive that stopped is
 * told of before the first reset. Passing it is not free for a slow drive: a start or an answer given meanwhile is refused.
 *
 * The end. While a storage does not answer a probe tries it: its folder, then 4 KiB of its device with O_DIRECT, so that
 * no cache answers for it. The probe's thread waits as long as the call does; the next one is SLOW_AGAIN_NS later. The
 * state ends when a probe succeeds and no thread left behind there still waits: block 0 may answer while the read that
 * hung goes on hanging. So a silent drive holds at most one thread of each task and one probe, however often it comes and
 * goes. It ends at once when the storage is unmounted or mounted again (/proc/self/mountinfo, which touches no drive; its
 * poll(2) tells of a change, proc_pid_mountinfo(5)). A job that was in the storage then is left behind too: what it read
 * may be of two drives.
 *
 * A relapse. A storage silent again within SLOW_CALM limits of its last end is in the same episode: it is not told of
 * again (slow_tell), and its probes must succeed for a longer time each time before the state ends: one limit, then twice
 * as long, SLOW_NEED_MAX limits at most.
 */
#ifndef ARIEL_LAUNCHER_SLOW_IO_H
#define ARIEL_LAUNCHER_SLOW_IO_H

#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <stdlib.h>
#include "slow_at.h"

#ifndef O_DIRECT
#define O_DIRECT __O_DIRECT     /* glibc's own name for it, given without _GNU_SOURCE too (bits/fcntl-linux.h) */
#endif

#define SLOW_LIMIT_NS 15000000000ull
#define SLOW_AGAIN_NS 5000000000ull     /* from one probe of a silent storage to the next */
#define SLOW_NEED_MAX 20                /* limits (5 min): the longest a storage that relapses must answer for */
#define SLOW_CALM 40                    /* limits (10 min): silent again within it, the same episode */
#define SLOW_MOUNTS_NS 1000000000ull    /* the mounts read again without an event too */
#define SLOW_TASKS 16
#define SLOW_DEV 128

enum { SLOW_CTL_NEVER = 1u << 0,        /* control: no call is ever too long */
       SLOW_CTL_LATE = 1u << 1,         /* control: a job on a storage mounted anew is kept, its result used */
       SLOW_CTL_FLAP = 1u << 2,         /* control: one probe that succeeds ends the state, each one is told of */
       SLOW_CTL_TYPE = 1u << 3 };       /* control: another file system with the same mount ID and device not seen */

/* The menu's hold on one job. */
struct slow_task {
	struct slow_job *j;             /* NULL: none */
	bool listed;                    /* slow_turn looks at it */
	unsigned lost;                  /* jobs left behind since the owner last asked (slow_lost) */
};
struct slow_store {
	bool mounted;
	unsigned gen;                   /* another number for each mount */
	unsigned long id;               /* mountinfo's mount ID */
	char dev[SLOW_DEV];             /* its source */
	char type[16];                  /* and its file system, the kernel's name for it ("exfat") */
	struct slow_task probe;
	bool ask;                       /* slow_ask */
	uint64_t again;                 /* the next probe not before */
	uint64_t since;                 /* silent since */
	uint64_t good;                  /* its probes succeed since (0: the last one did not) */
	uint64_t need;                  /* for how long they must, for the state to end */
	uint64_t ended;                 /* the state's last end (0: none on this mount) */
};
struct slow_io {
	struct slow_set set;
	struct slow_task *task[SLOW_TASKS];
	unsigned ntask;
	struct slow_store s[SLOW_N];
	const char *mounts;             /* "/proc/self/mountinfo"; a test's file */
	int fd;
	uint64_t mounts_at;
	uint64_t limit, again;
	unsigned news;                  /* bit k: it began or ended being silent, or was mounted or unmounted */
	unsigned tell;                  /* bit k: an episode began, the user is to be told */
	unsigned ctl;
};

static inline bool slow_silent(const struct slow_io *io, int k)
{
	return k >= 0 && (atomic_load(&io->set.silent) >> k & 1u);
}
/* The storage's name in a sentence ("USB drive 1"), as Settings > Storage has it. */
static inline const char *slow_name(int k, char *out, size_t n)
{
	if (k == SLOW_SSD)
		snprintf(out, n, "the internal SSD");
	else if (k == SLOW_NONE)
		snprintf(out, n, "its storage");        /* one the launcher has no name for */
	else
		snprintf(out, n, "USB drive %d", k + 1);
	return out;
}

/* ---- the jobs ---- */

static inline void *slow_thread(void *arg)
{
	struct slow_job *j = arg;
	slow_me = j;
	j->run(j);
	atomic_store(&j->at, 0);
	int was = SLOW_RUN;
	if (!atomic_compare_exchange_strong(&j->state, &was, SLOW_DONE)) {
		atomic_fetch_sub(j->left, 1);
		j->drop(j);
	}
	return NULL;
}
/* j (its run and drop set, the rest 0) on a thread of its own. false: one runs already, or no thread; j is dropped. */
static inline bool slow_start(struct slow_io *io, struct slow_task *t, struct slow_job *j)
{
	pthread_attr_t at;
	pthread_t th;
	bool ok = !t->j && !pthread_attr_init(&at);
	if (ok) {
		j->set = &io->set;
		atomic_store(&j->state, SLOW_RUN);
		pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
		ok = !pthread_create(&th, &at, slow_thread, j);
		pthread_attr_destroy(&at);
	}
	if (!ok) {
		j->drop(j);
		return false;
	}
	t->j = j;
	if (!t->listed && io->ntask < SLOW_TASKS) {
		io->task[io->ntask++] = t;
		t->listed = true;
	}
	return true;
}
/* The job that ended (the caller's from here, to drop), or NULL. */
static inline struct slow_job *slow_take(struct slow_task *t)
{
	struct slow_job *j = t->j;
	if (!j || atomic_load(&j->state) != SLOW_DONE)
		return NULL;
	t->j = NULL;
	return j;
}
/* The job left behind in storage k (SLOW_NONE: in one with no name): nothing of it is used. */
static inline void slow_leave(struct slow_io *io, struct slow_task *t, int k)
{
	struct slow_job *j = t->j;
	int was = SLOW_RUN;
	if (!j)
		return;
	t->j = NULL;
	j->left = k >= 0 ? &io->set.left[k][io->s[k].gen % SLOW_GENS] : &io->set.left_other;
	atomic_fetch_add(j->left, 1);
	if (!atomic_compare_exchange_strong(&j->state, &was, SLOW_LEFT)) {
		atomic_fetch_sub(j->left, 1);
		j->drop(j);
	}
}
/* The task's job was left behind by slow_turn since the last call. */
static inline bool slow_lost(struct slow_task *t)
{
	const bool l = t->lost;
	t->lost = 0;
	return l;
}
/* The job is on storage k. */
static inline bool slow_on(const struct slow_task *t, int k)
{
	return t->j && atomic_load(&t->j->state) == SLOW_RUN && atomic_load(&t->j->at) == k + 1;
}
/* No job goes into storage k from now on (shut), or they may again. Then slow_on tells whether one is still there. */
static inline void slow_shut(struct slow_io *io, int k, bool shut)
{
	if (shut)
		atomic_fetch_or(&io->set.closed, 1u << k);
	else
		atomic_fetch_and(&io->set.closed, ~(1u << k));
}
static inline bool slow_any_on(const struct slow_io *io, int k)
{
	bool on = slow_on(&io->s[k].probe, k);
	for (unsigned g = 0; g < SLOW_GENS; g++)        /* a thread left behind has its folder open still */
		on |= atomic_load(&io->set.left[k][g]) > 0;
	for (unsigned i = 0; i < io->ntask; i++)
		on |= slow_on(io->task[i], k);
	return on;
}

/* ---- the probe ---- */

struct slow_probe { struct slow_job j; int k; char mp[PATH_MAX], dev[SLOW_DEV]; bool ok; };
static inline void slow_probe_run(struct slow_job *j)
{
	struct slow_probe *p = (struct slow_probe *)j;
	slow_beat();
	atomic_store(&j->at, p->k + 1);         /* not slow_at: a probe is what goes into a silent one */
	DIR *d = opendir(p->mp);
	if (!d)
		return;
	errno = 0;
	p->ok = readdir(d) || !errno;
	closedir(d);
	const int fd = p->ok && p->dev[0] == '/' ? open(p->dev, O_RDONLY | O_DIRECT | O_CLOEXEC | O_NONBLOCK) : -1;
	if (fd < 0)                             /* no device to read (a test's folder): the folder's word */
		return;
	_Alignas(4096) char b[4096];
	p->ok = pread(fd, b, sizeof b, 0) >= 0;
	close(fd);
}
static inline void slow_probe_drop(struct slow_job *j) { free(j); }

/* Storage k is to be tried (a helper on it says nothing, a call there failed): not answering when it does not. */
static inline void slow_ask(struct slow_io *io, int k)
{
	if (k >= 0 && k < SLOW_N && io->s[k].mounted)
		io->s[k].ask = true;
}
static inline void slow_ask_all(struct slow_io *io, unsigned mask)
{
	for (int k = 0; k < SLOW_N; k++)
		if (mask >> k & 1u)
			slow_ask(io, k);
}

static inline void slow_mark(struct slow_io *io, int k, bool silent, uint64_t now, const char *why)
{
	char name[32];
	struct slow_store *s = &io->s[k];
	if (silent)
		s->good = 0;
	if (slow_silent(io, k) == silent)
		return;
	if (silent) {
		const bool relapse = s->ended && now - s->ended < SLOW_CALM * io->limit && !(io->ctl & SLOW_CTL_FLAP);
		s->need = !relapse ? 0 : !s->need ? io->limit : 2 * s->need < SLOW_NEED_MAX * io->limit ? 2 * s->need : SLOW_NEED_MAX * io->limit;
		if (!relapse)
			io->tell |= 1u << k;
		atomic_fetch_or(&io->set.silent, 1u << k);
		s->since = now;
		s->again = now;
		printf("[drive] %s is not answering: %s\n", slow_name(k, name, sizeof name), why);
	} else {
		atomic_fetch_and(&io->set.silent, ~(1u << k));
		s->ended = now ? now : 1;
		printf("[drive] %s: %s after %.1f s\n", slow_name(k, name, sizeof name), why, (double)(now - s->since) / 1e9);
	}
	fflush(stdout);
	io->news |= 1u << k;
}

static inline void slow_probe_turn(struct slow_io *io, int k, uint64_t now)
{
	struct slow_store *s = &io->s[k];
	struct slow_probe *p = (struct slow_probe *)slow_take(&s->probe);
	if (p) {
		if (!p->ok)
			slow_mark(io, k, true, now, "a read failed");
		else {
			s->good = s->good ? s->good : now;
			if ((now - s->good >= s->need && atomic_load(&io->set.left[k][s->gen % SLOW_GENS]) <= 0) || (io->ctl & SLOW_CTL_FLAP))
				slow_mark(io, k, false, now, "it answers again");
		}
		s->again = now + (slow_silent(io, k) ? io->again : 0);
		slow_probe_drop(&p->j);
	} else if (s->probe.j && now - atomic_load(&s->probe.j->beat) > io->limit && now > atomic_load(&s->probe.j->beat))
		slow_mark(io, k, true, now, "a read does not end");
	if (s->probe.j || !s->mounted || !(s->ask || slow_silent(io, k)) || now < s->again)
		return;
	s->ask = false;
	if (!(p = calloc(1, sizeof *p)))
		return;
	p->j.run = slow_probe_run;
	p->j.drop = slow_probe_drop;
	atomic_store(&p->j.beat, now);
	p->k = k;
	snprintf(p->dev, sizeof p->dev, "%s", s->dev);
	if (k == SLOW_SSD)
		snprintf(p->mp, sizeof p->mp, "%s/mnt/ext1", io->set.root);
	else
		snprintf(p->mp, sizeof p->mp, "%s/mnt/usb%d", io->set.root, k);
	/* never closed off: the SSD's own window (ssd_guard.h) must find no folder open there */
	if (atomic_load(&io->set.closed) >> k & 1u)
		slow_probe_drop(&p->j);
	else {
		slow_start(io, &s->probe, &p->j);
		s->again = now;
	}
}

/* ---- the mounts ---- */

struct slow_mount { unsigned long id; char dev[SLOW_DEV], type[16]; };
/* mountinfo's text: "ID parent major:minor root mount-point options [fields] - type source ..." (proc_pid_mountinfo(5));
 * the last line of a mount point is the one seen there. */
static inline void slow_mounts_parse(const char *text, const char *root, struct slow_mount m[SLOW_N])
{
	memset(m, 0, sizeof m[0] * SLOW_N);
	for (const char *l = text; *l;) {
		const size_t n = strcspn(l, "\n");
		char line[1024], mp[PATH_MAX], dev[SLOW_DEV] = "", type[16] = "";
		unsigned long id;
		snprintf(line, sizeof line, "%.*s", (int)(n < sizeof line - 1 ? n : sizeof line - 1), l);
		l += n + (l[n] == '\n');
		if (sscanf(line, "%lu %*s %*s %*s %1023s", &id, mp) != 2)
			continue;
		const int k = slow_key_text(root, mp);
		if (k < 0 || strlen(mp) != strlen(root) + 9)    /* the mount point itself, "/mnt/usb<k>" or "/mnt/ext1" */
			continue;
		const char *dash = strstr(line, " - ");
		if (dash) {                             /* apart: a longer type is cut, and what is left of it is not the source */
			sscanf(dash, " - %15s", type);
			sscanf(dash, " - %*s %127s", dev);
		}
		m[k].id = id;
		snprintf(m[k].dev, sizeof m[k].dev, "%s", dev);
		snprintf(m[k].type, sizeof m[k].type, "%s", type);
	}
}
static inline void slow_mounts_turn(struct slow_io *io, uint64_t now)
{
	static char text[65536];
	struct pollfd p = { .fd = io->fd, .events = POLLPRI };
	const bool event = io->fd >= 0 && poll(&p, 1, 0) > 0;
	if (!event && io->mounts_at && now - io->mounts_at < SLOW_MOUNTS_NS)
		return;
	io->mounts_at = now ? now : 1;
	size_t n = 0;
	if (io->fd < 0 || lseek(io->fd, 0, SEEK_SET) < 0)
		return;
	for (ssize_t r; n < sizeof text - 1 && (r = read(io->fd, text + n, sizeof text - 1 - n)) > 0;)
		n += (size_t)r;
	text[n] = 0;
	struct slow_mount m[SLOW_N];
	slow_mounts_parse(text, io->set.root, m);
	for (int k = 0; k < SLOW_N; k++) {
		struct slow_store *s = &io->s[k];
		if (s->mounted == (m[k].id != 0) && s->id == m[k].id && !strcmp(s->dev, m[k].dev) &&
		    (!strcmp(s->type, m[k].type) || io->ctl & SLOW_CTL_TYPE))
			continue;
		s->mounted = m[k].id != 0;
		s->id = m[k].id;
		snprintf(s->dev, sizeof s->dev, "%s", m[k].dev);
		snprintf(s->type, sizeof s->type, "%s", m[k].type);
		s->ask = false;
		s->again = 0;
		io->news |= 1u << k;
		slow_leave(io, &s->probe, k);
		slow_mark(io, k, false, now, s->mounted ? "mounted again" : "removed");
		s->ended = s->need = s->good = 0;       /* another drive, or the same one afresh */
		for (unsigned i = 0; i < io->ntask && !(io->ctl & SLOW_CTL_LATE); i++)
			if (slow_on(io->task[i], k)) {
				slow_leave(io, io->task[i], k);
				io->task[i]->lost++;
			}
		s->gen++;                       /* after: what was left behind is counted in its own mount */
	}
}

/* root: the system root ("/" or a test's folder); links: the library's folder (NULL: none); mounts NULL: the kernel's. */
static inline void slow_open(struct slow_io *io, const char *root, const char *links, const char *mounts, unsigned ctl)
{
	memset(io, 0, sizeof *io);
	snprintf(io->set.root, sizeof io->set.root, "%s", strcmp(root, "/") ? root : "");
	snprintf(io->set.links, sizeof io->set.links, "%s", links ? links : "");
	io->mounts = mounts ? mounts : "/proc/self/mountinfo";
	io->fd = open(io->mounts, O_RDONLY | O_CLOEXEC);
	io->limit = SLOW_LIMIT_NS;
	io->again = SLOW_AGAIN_NS;
	io->ctl = ctl;
	for (int k = 0; k < SLOW_N; k++)
		io->s[k].probe.listed = true;   /* slow_probe_turn's, not slow_turn's */
	slow_mounts_turn(io, slow_now());
	io->news = 0;
}

/* Once a turn of the menu's loop, and of the open title's. */
static inline void slow_turn(struct slow_io *io, uint64_t now)
{
	slow_mounts_turn(io, now);
	for (unsigned i = 0; i < io->ntask; i++) {
		struct slow_task *t = io->task[i];
		struct slow_job *j = t->j;
		const int k = j && atomic_load(&j->state) == SLOW_RUN ? atomic_load(&j->at) - 1 : -1;
		if (k < 0 || (io->ctl & SLOW_CTL_NEVER))
			continue;
		const uint64_t beat = atomic_load(&j->beat), waits = now > beat ? now - beat : 0;
		/* another job has said so already: a tenth of the limit is enough */
		if (waits <= (slow_silent(io, k) ? io->limit / 10 : io->limit))
			continue;
		slow_mark(io, k, true, now, "a call on it does not return");
		slow_leave(io, t, k);
		t->lost++;
	}
	for (int k = 0; k < SLOW_N; k++)
		if (!(io->ctl & SLOW_CTL_NEVER))
			slow_probe_turn(io, k, now);
}
/* The storages whose state or mount changed since the last call. */
static inline unsigned slow_news(struct slow_io *io)
{
	const unsigned n = io->news;
	io->news = 0;
	return n;
}

/* The storages to be told of as not answering: once an episode, whatever happens in it. */
static inline unsigned slow_tell(struct slow_io *io)
{
	const unsigned n = io->tell & atomic_load(&io->set.silent);
	io->tell = 0;
	return n;
}

#endif /* ARIEL_LAUNCHER_SLOW_IO_H */

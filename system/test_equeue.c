// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/kernel_equeue.c (event queues, user events) against
 * research/libkernel-spec/sync.md, "Event queues" (each expectation names what it checks).
 * Run by `make -C system check`, also against kernel_equeue.c built with EQUEUE_MUTATION 1..16, each of
 * which must fail the check of the rule it breaks. Exit 0 = every expectation held and the control
 * failed as it must.
 */
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "process.h"

struct ariel_process g_ariel;

static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }

void ariel_stop(const char *why)
{
	printf("[stop] %s", why);
	fflush(stdout);
	_exit(9);
}

struct kev {
	uintptr_t ident;
	int16_t filter;
	uint16_t flags;
	uint32_t fflags;
	intptr_t data;
	void *udata;
};

int sceKernelCreateEqueue(uint64_t *out, const char *name);
int sceKernelDeleteEqueue(uint64_t eq);
int sceKernelWaitEqueue(uint64_t eq, struct kev *ev, int num, int *out, const unsigned *timo);
int sceKernelAddUserEventEdge(uint64_t eq, int id);
int sceKernelTriggerUserEvent(uint64_t eq, int id, void *udata);
int sceKernelDeleteUserEvent(uint64_t eq, int id);
int sceKernelGetEventFilter(const struct kev *ev);
uintptr_t sceKernelGetEventId(const struct kev *ev);
void *sceKernelGetEventUserData(const struct kev *ev);
int sceKernelAddReadEvent(uint64_t eq, int fd, size_t size, void *udata);
int sceKernelAddWriteEvent(uint64_t eq, int fd, size_t size, void *udata);
int sceKernelDeleteReadEvent(uint64_t eq, int fd);
int sceKernelDeleteWriteEvent(uint64_t eq, int fd);
extern bool ariel_equeue_test_no_count;     /* kernel_equeue.c's test hook */

#define S_ENOENT    ((int)0x80020002u)
#define S_EBADF     ((int)0x80020009u)
#define S_EFAULT    ((int)0x8002000Eu)
#define S_EINVAL    ((int)0x80020016u)
#define S_ETIMEDOUT ((int)0x8002003Cu)

static int g_bad, g_checks;
static int expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got == want)
		return 1;
	printf("[bad] %s: got %#llx, want %#llx\n", what, (unsigned long long)got, (unsigned long long)want);
	g_bad++;
	return 0;
}

static double now_ms(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

static uint64_t g_q;
static void *trigger_later(void *arg)
{
	usleep(30000);
	sceKernelTriggerUserEvent(g_q, 7, arg);
	return NULL;
}
static int g_waiter_result;
static void *wait_forever(void *arg)
{
	struct kev ev;
	int n = -1;
	g_waiter_result = sceKernelWaitEqueue(*(uint64_t *)arg, &ev, 1, &n, NULL);
	return NULL;
}

/* ---- descriptor events (research/clean-room/kernel_equeue_aio.md, 3.1 and section 6: the answers
 * follow FreeBSD releng/11.4's filters, cited per check, and the decisions of that file's section 4) ---- */
#define EV_EOF 0x8000
static int g_controls_ok = 1;

/* a wrong expectation that must fail: proves the check above it sees the defect */
static void control(const char *what, long long got, long long wrong_want)
{
	int before = g_bad;
	printf("[equeue] control (must fail): %s\n", what);
	if (expect(what, got, wrong_want)) {
		printf("[bad] control: a wrong expectation was not seen\n");
		g_controls_ok = 0;
	} else {
		g_bad = before;
		printf("[equeue] control failed as it must\n");
	}
}

/* ---- the rules E1 to E21 of research/clean-room/lot6-tests.md, section 2: what each filter reports
 * (FreeBSD releng/11.4 sys/kern: sys_pipe.c, vfs_subr.c, uipc_socket.c, kern_event.c; kqueue(2)).
 * A message starts with the rule it checks: `check` finds the rule each EQUEUE_MUTATION breaks by it.
 *
 * The byte counts are all above 40, so none of them can be mistaken for a descriptor's number. ---- */
#define FILT_READ  (-1)
#define FILT_WRITE (-2)
#define ON_ADD     0x1u
static const unsigned g_at_once = 0;            /* a poll */
static const unsigned g_brief = 12000;          /* a wait that should find nothing: several of the library's 1 ms looks */
static const unsigned g_patient = 2500000;      /* a wait that should find something: only a broken library uses it up */
static char g_tag[4];                           /* the udata of the adds: addresses, so never a count */

/* one wait: the number of events, 0 for ETIMEDOUT with the count 0, -1 for any other pair of answers */
static int look(uint64_t q, struct kev ev[4], const unsigned *limit)
{
	int n = -7;
	memset(ev, 0x99, 4 * sizeof *ev);
	int rc = sceKernelWaitEqueue(q, ev, 4, &n, limit);
	if (rc == 0 && n > 0)
		return n;
	return rc == S_ETIMEDOUT && n == 0 ? 0 : -1;
}

static void quiet(const char *rule, uint64_t q)
{
	struct kev ev[4];
	expect(rule, look(q, ev, &g_brief), 0);
}

/* the queue reports one event, and every field of it is the one wanted (fflags 0: no error) */
static void reports(const char *rule, uint64_t q, const unsigned *limit, int fd, int filter, unsigned flags,
		    long long data, const void *udata)
{
	struct kev ev[4];
	char what[160];
	snprintf(what, sizeof what, "%s: one event", rule);
	if (!expect(what, look(q, ev, limit), 1))
		return;
	snprintf(what, sizeof what, "%s: the descriptor and the filter", rule);
	expect(what, ev[0].ident == (uintptr_t)fd && ev[0].filter == filter, 1);
	snprintf(what, sizeof what, "%s: flags", rule);
	expect(what, ev[0].flags, flags);
	snprintf(what, sizeof what, "%s: fflags", rule);
	expect(what, ev[0].fflags, 0);
	snprintf(what, sizeof what, "%s: data", rule);
	expect(what, ev[0].data, data);
	snprintf(what, sizeof what, "%s: the add's udata", rule);
	expect(what, ev[0].udata == udata, 1);
}

static void feed(int fd, size_t n)
{
	static const char stuff[256];
	expect("fixture: bytes written", write(fd, stuff, n), (long long)n);
}
static void drain(int fd, size_t n)
{
	char sink[256];
	expect("fixture: bytes read", read(fd, sink, n), (long long)n);
}

/* the title's close: libkernel tells the event queues first, then closes (kernel_file.c) */
static void title_close(int fd)
{
	ariel_equeue_descriptor_closed(fd);
	close(fd);
}

/* ---- a thread that sleeps in a wait ---- */
struct sleeper {
	uint64_t q;
	const unsigned *limit;
	atomic_int tid, back;
	int rc, n;
	struct kev ev[4];
};
static void *sleeper_main(void *arg)
{
	struct sleeper *s = arg;
	s->n = -7;
	atomic_store(&s->tid, (int)gettid());
	s->rc = sceKernelWaitEqueue(s->q, s->ev, 4, &s->n, s->limit);
	atomic_store(&s->back, 1);
	return NULL;
}

/* 1 once the kernel shows the thread asleep (state S, proc(5)) and it has still not returned a while
 * later; 0 when it returned or never slept. The caller makes the event right after */
static int is_asleep(struct sleeper *s)
{
	int slept = 0;
	for (int k = 0; k < 4000 && !slept && !atomic_load(&s->back); k++) {
		char path[64], line[256] = "";
		int tid = atomic_load(&s->tid);
		snprintf(path, sizeof path, "/proc/self/task/%d/stat", tid);
		FILE *f = tid ? fopen(path, "r") : NULL;
		if (f) {
			const char *name_end = fgets(line, sizeof line, f) ? strrchr(line, ')') : NULL;
			slept = name_end && name_end[1] == ' ' && name_end[2] == 'S';
			fclose(f);
		}
		if (!slept)
			usleep(500);
	}
	usleep(35000);
	return slept && !atomic_load(&s->back);
}

static int is_back_within(struct sleeper *s, double ms)
{
	for (double end = now_ms() + ms; !atomic_load(&s->back) && now_ms() < end;)
		usleep(500);
	return atomic_load(&s->back);
}

/* a pipe's read end: E1 to E7 */
static void pipe_rules(uint64_t q)
{
	int p[2], n = -7;
	struct kev ev[4];
	expect("fixture: a pipe", pipe(p), 0);
	static const size_t sizes[] = { 0, 1, SIZE_MAX, 700 };  /* the last one stays: more than is ever buffered */
	for (unsigned k = 0; k < sizeof sizes / sizeof *sizes; k++)
		expect("E7: any size is accepted on a pipe", sceKernelAddReadEvent(q, p[0], sizes[k], &g_tag[0]), 0);
	expect("E1: nothing ready is ETIMEDOUT", sceKernelWaitEqueue(q, ev, 4, &n, &g_brief), S_ETIMEDOUT);
	expect("E1: and the count is 0", n, 0);
	quiet("E4: an empty pipe is not ready", q);

	feed(p[1], 41);
	reports("E7: 41 bytes are enough for an add of size 700", q, &g_patient, p[0], FILT_READ, ON_ADD, 41, &g_tag[0]);
	reports("E4: nothing read, reported again", q, &g_at_once, p[0], FILT_READ, ON_ADD, 41, &g_tag[0]);
	expect("E2: a wait for the accessor", look(q, ev, &g_patient), 1);
	expect("E2: GetEventUserData is the add's udata, not data", sceKernelGetEventUserData(&ev[0]) == &g_tag[0], 1);
	feed(p[1], 58);
	reports("E6: data counts both writes", q, &g_patient, p[0], FILT_READ, ON_ADD, 41 + 58, &g_tag[0]);
	drain(p[0], 41 + 58);
	quiet("E4: gone once the bytes are read", q);

	/* the writer goes with bytes left: three amounts, the last one 0 */
	feed(p[1], 120);
	close(p[1]);
	reports("E6: no writer, 120 bytes left", q, &g_patient, p[0], FILT_READ, ON_ADD | EV_EOF, 120, &g_tag[0]);
	drain(p[0], 50);
	reports("E6: no writer, 70 bytes left", q, &g_patient, p[0], FILT_READ, ON_ADD | EV_EOF, 70, &g_tag[0]);
	drain(p[0], 70);
	for (int k = 0; k < 2; k++)
		reports("E6: no writer, nothing left, still reported", q, &g_patient, p[0], FILT_READ, ON_ADD | EV_EOF, 0,
			&g_tag[0]);
	expect("E16: delete a pipe's READ event", sceKernelDeleteReadEvent(q, p[0]), 0);
	title_close(p[0]);

	/* a wait with no timeout, on a queue of its own: deleting it frees a waiter that never wakes */
	struct sleeper s = { .limit = NULL };
	pthread_t t;
	expect("fixture: a second pipe and queue", pipe(p) || sceKernelCreateEqueue(&s.q, "no timeout"), 0);
	expect("E5: add", sceKernelAddReadEvent(s.q, p[0], 1, &g_tag[1]), 0);
	expect("fixture: a thread", pthread_create(&t, NULL, sleeper_main, &s), 0);
	expect("E5: the wait with no timeout sleeps", is_asleep(&s), 1);
	feed(p[1], 66);
	expect("E5: the bytes wake it", is_back_within(&s, 5000), 1);
	sceKernelDeleteEqueue(s.q);
	pthread_join(t, NULL);
	expect("E5: it returns the event", s.rc == 0 && s.n == 1 && s.ev[0].ident == (uintptr_t)p[0] &&
	       s.ev[0].data == 66 && s.ev[0].udata == &g_tag[1], 1);
	title_close(p[0]);
	close(p[1]);
}

/* a regular file, empty at first: E8 to E10 */
static void file_rules(uint64_t q, int fd, const char *path)
{
	const int size = 137, pos = 52;         /* 85 left: neither the size nor the position */
	feed(fd, (size_t)size);
	lseek(fd, pos, SEEK_SET);
	expect("E8: add", sceKernelAddReadEvent(q, fd, 1, &g_tag[2]), 0);
	reports("E8: data is the size less the position", q, &g_patient, fd, FILT_READ, ON_ADD, size - pos, &g_tag[2]);
	lseek(fd, 0, SEEK_END);
	quiet("E8: at the end, not ready", q);
	int other = open(path, O_WRONLY | O_APPEND);
	feed(other, 64);
	close(other);
	reports("E8: another descriptor appended", q, &g_patient, fd, FILT_READ, ON_ADD, 64, &g_tag[2]);
	lseek(fd, size + 64 + 77, SEEK_SET);
	reports("E9: past the end, ready and negative", q, &g_patient, fd, FILT_READ, ON_ADD, -77, &g_tag[2]);
	expect("E16: delete a file's READ event", sceKernelDeleteReadEvent(q, fd), 0);

	expect("E10: add", sceKernelAddWriteEvent(q, fd, 0, &g_tag[3]), 0);
	reports("E10: a file is always writable, data 0", q, &g_at_once, fd, FILT_WRITE, ON_ADD, 0, &g_tag[3]);
	lseek(fd, pos, SEEK_SET);
	reports("E10: at another position too", q, &g_at_once, fd, FILT_WRITE, ON_ADD, 0, &g_tag[3]);
	expect("E16: delete a file's WRITE event", sceKernelDeleteWriteEvent(q, fd), 0);
}

/* a loopback connection through `door`: end[0] the title's, end[1] its peer */
static void connected(int door, const struct sockaddr_in *at, int end[2])
{
	end[0] = socket(AF_INET, SOCK_STREAM, 0);
	int rc = connect(end[0], (const struct sockaddr *)at, sizeof *at);
	end[1] = accept(door, NULL, NULL);
	expect("fixture: a connection", rc == 0 && end[1] >= 0, 1);
}

/* TCP: E11 to E15. *mine and *peer are left open and connected, nothing queued */
static void tcp_rules(uint64_t q, int *mine, int *peer)
{
	int door = socket(AF_INET, SOCK_STREAM, 0), caller[3];
	struct sockaddr_in at = { .sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };  /* port 0: the host picks */
	socklen_t len = sizeof at;
	struct kev ev[4];
	expect("fixture: a listener", bind(door, (struct sockaddr *)&at, sizeof at) || listen(door, 6) ||
	       getsockname(door, (struct sockaddr *)&at, &len), 0);
	expect("E11: add", sceKernelAddReadEvent(q, door, 1, &g_tag[0]), 0);
	quiet("E11: no connection, not ready", q);
	for (int k = 0; k < 3; k++) {
		caller[k] = socket(AF_INET, SOCK_STREAM, 0);
		expect("fixture: a caller", connect(caller[k], (struct sockaddr *)&at, sizeof at), 0);
	}
	/* a connect may return a moment before the listener counts it */
	for (double end = now_ms() + 1500; now_ms() < end && !(look(q, ev, &g_at_once) == 1 && ev[0].data == 3);)
		usleep(1000);
	reports("E11: three connections wait", q, &g_patient, door, FILT_READ, ON_ADD, 3, &g_tag[0]);
	close(accept(door, NULL, NULL));
	reports("E11: one accepted, two wait", q, &g_patient, door, FILT_READ, ON_ADD, 2, &g_tag[0]);
	close(accept(door, NULL, NULL));
	close(accept(door, NULL, NULL));
	quiet("E11: all accepted, not ready", q);
	expect("E16: delete a listener's READ event", sceKernelDeleteReadEvent(q, door), 0);
	for (int k = 0; k < 3; k++)
		close(caller[k]);

	int a[2], b[2], c[2];
	connected(door, &at, a);
	connected(door, &at, b);
	connected(door, &at, c);
	title_close(door);

	/* the first connection stays open on both sides */
	expect("E12: add", sceKernelAddWriteEvent(q, a[0], 1, &g_tag[1]), 0);
	expect("E12: a connected socket is writable", look(q, ev, &g_patient), 1);
	expect("E12: the socket, WRITE, the add's flags and udata", ev[0].ident == (uintptr_t)a[0] &&
	       ev[0].filter == FILT_WRITE && ev[0].flags == ON_ADD && ev[0].udata == &g_tag[1], 1);
	expect("E12: data, the send room, is above 0", ev[0].data > 0, 1);
	/* nothing is queued, so the room follows the buffer: 3 times the size gives more. Both sizes are
	 * under Linux's default limit (net.core.wmem_max, socket(7)), so neither is cut to it */
	long long room[2] = { 0 };
	for (int k = 0; k < 2; k++) {
		const int size = k ? 49152 : 16384;
		expect("fixture: a send buffer size", setsockopt(a[0], SOL_SOCKET, SO_SNDBUF, &size, sizeof size), 0);
		expect("E12: still writable", look(q, ev, &g_patient), 1);
		room[k] = ev[0].data;
	}
	expect("E12: a larger send buffer has more room", room[1] > room[0], 1);
	expect("E16: delete a socket's WRITE event", sceKernelDeleteWriteEvent(q, a[0]), 0);
	expect("E13: add", sceKernelAddReadEvent(q, a[0], 1, &g_tag[2]), 0);
	quiet("E13: nothing sent, not ready", q);
	feed(a[1], 91);
	reports("E13: the bytes waiting", q, &g_patient, a[0], FILT_READ, ON_ADD, 91, &g_tag[2]);
	drain(a[0], 43);
	reports("E13: the bytes still waiting", q, &g_patient, a[0], FILT_READ, ON_ADD, 48, &g_tag[2]);
	drain(a[0], 48);
	quiet("E13: all read, not ready", q);
	expect("E16: delete a socket's READ event", sceKernelDeleteReadEvent(q, a[0]), 0);

	/* the second: the title shuts its own read side with bytes queued */
	expect("E14: add", sceKernelAddReadEvent(q, b[0], 0, &g_tag[3]), 0);
	feed(b[1], 73);
	reports("E14: bytes queued before the shutdown", q, &g_patient, b[0], FILT_READ, ON_ADD, 73, &g_tag[3]);
	expect("fixture: shutdown", shutdown(b[0], SHUT_RD), 0);
	ariel_equeue_receive_shut(b[0]);
	reports("E14: read side shut, the bytes dropped", q, &g_at_once, b[0], FILT_READ, ON_ADD | EV_EOF, 0, &g_tag[3]);
	expect("E14: delete", sceKernelDeleteReadEvent(q, b[0]), 0);
	title_close(b[0]);
	close(b[1]);

	/* the third, never shut by the title: its end of file can only come from the peer */
	expect("E15: add", sceKernelAddReadEvent(q, c[0], 1, &g_tag[0]), 0);
	feed(c[1], 57);
	drain(c[0], 57);
	quiet("E15: the peer still open, not ready", q);
	close(c[1]);
	reports("E15: the peer closed", q, &g_patient, c[0], FILT_READ, ON_ADD | EV_EOF, 0, &g_tag[0]);
	reports("E15: the peer closed, still reported", q, &g_at_once, c[0], FILT_READ, ON_ADD | EV_EOF, 0, &g_tag[0]);
	expect("E15: delete", sceKernelDeleteReadEvent(q, c[0]), 0);
	title_close(c[0]);
	*mine = a[0];
	*peer = a[1];
}

/* the queue's own rules, E16 to E20, on a socket and a file that are both ready */
static void registration_rules(uint64_t q, int sock, int peer, int file)
{
	feed(peer, 71);
	expect("E16: add READ", sceKernelAddReadEvent(q, sock, 1, &g_tag[0]), 0);
	expect("E16: add WRITE", sceKernelAddWriteEvent(q, sock, 1, &g_tag[1]), 0);
	expect("E16: delete the live READ event", sceKernelDeleteReadEvent(q, sock), 0);
	expect("E16: delete it again, ENOENT", sceKernelDeleteReadEvent(q, sock), S_ENOENT);
	struct kev ev[4];
	expect("E16: the WRITE event alone is left", look(q, ev, &g_patient) == 1 && ev[0].filter == FILT_WRITE, 1);
	expect("E16: delete the live WRITE event", sceKernelDeleteWriteEvent(q, sock), 0);
	expect("E16: delete that again, ENOENT", sceKernelDeleteWriteEvent(q, sock), S_ENOENT);
	quiet("E16: nothing is left, though the socket is ready", q);

	expect("E17: add", sceKernelAddReadEvent(q, sock, 1, &g_tag[2]), 0);
	expect("E17: the same add again", sceKernelAddReadEvent(q, sock, 1, &g_tag[3]), 0);
	reports("E17: one event, the second udata", q, &g_patient, sock, FILT_READ, ON_ADD, 71, &g_tag[3]);
	expect("E17: one delete", sceKernelDeleteReadEvent(q, sock), 0);
	expect("E17: takes the only event", sceKernelDeleteReadEvent(q, sock), S_ENOENT);
	expect("E17: add WRITE", sceKernelAddWriteEvent(q, file, 0, &g_tag[1]), 0);
	expect("E17: the same WRITE add again", sceKernelAddWriteEvent(q, file, 0, &g_tag[0]), 0);
	reports("E17: one WRITE event, the second udata", q, &g_patient, file, FILT_WRITE, ON_ADD, 0, &g_tag[0]);
	expect("E17: delete it", sceKernelDeleteWriteEvent(q, file), 0);
	drain(sock, 71);

	int twin = dup(file);
	expect("E18: add READ and WRITE", sceKernelAddReadEvent(q, twin, 1, NULL) || sceKernelAddWriteEvent(q, twin, 1, NULL), 0);
	title_close(twin);
	quiet("E18: closed, nothing is reported", q);
	expect("E18: closed, delete READ is ENOENT", sceKernelDeleteReadEvent(q, twin), S_ENOENT);
	expect("E18: closed, delete WRITE is ENOENT", sceKernelDeleteWriteEvent(q, twin), S_ENOENT);
	expect("E18: closed, add READ is EBADF", sceKernelAddReadEvent(q, twin, 1, NULL), S_EBADF);
	expect("E18: closed, add WRITE is EBADF", sceKernelAddWriteEvent(q, twin, 1, NULL), S_EBADF);

	uint64_t dead[3] = { 0, 1ull << 40, 0 };        /* none, one never given, one deleted */
	expect("E19: a queue to delete", sceKernelCreateEqueue(&dead[2], "short") || sceKernelDeleteEqueue(dead[2]), 0);
	for (int k = 0; k < 3; k++) {
		expect("E19: no such queue, add READ", sceKernelAddReadEvent(dead[k], file, 1, NULL), S_EBADF);
		expect("E19: no such queue, add WRITE", sceKernelAddWriteEvent(dead[k], file, 1, NULL), S_EBADF);
		expect("E19: no such queue, delete READ", sceKernelDeleteReadEvent(dead[k], file), S_EBADF);
		expect("E19: no such queue, delete WRITE", sceKernelDeleteWriteEvent(dead[k], file), S_EBADF);
	}

	/* the queue is empty, so the waiter has no descriptor to look at again: only the add can wake it.
	 * A library that does not would find the event when the wait's 9 s run out: too late here */
	static const unsigned nine_s = 9000000;
	struct sleeper s = { .limit = &nine_s };
	pthread_t t;
	expect("E20: a queue", sceKernelCreateEqueue(&s.q, "woken by an add"), 0);
	expect("fixture: a thread", pthread_create(&t, NULL, sleeper_main, &s), 0);
	expect("E20: the waiter sleeps on the empty queue", is_asleep(&s), 1);
	expect("E20: add a ready descriptor", sceKernelAddWriteEvent(s.q, file, 1, &g_tag[2]), 0);
	expect("E20: the add wakes the waiter", is_back_within(&s, 3000), 1);
	sceKernelDeleteEqueue(s.q);
	pthread_join(t, NULL);
	expect("E20: it returns the event", s.rc == 0 && s.n == 1 && s.ev[0].ident == (uintptr_t)file &&
	       s.ev[0].filter == FILT_WRITE && s.ev[0].udata == &g_tag[2], 1);
}

/* the exit status of an add run in a child: 9 is ariel_stop's (a named stop); an answer: 0 for 0,
 * 3 for EBADF, 4 for any other code */
static int child_userdata(const struct kev *e)
{
	pid_t pid = fork();
	if (pid == 0) {
		void *u = sceKernelGetEventUserData(e);
		printf("[child] GetEventUserData answered %p\n", u);
		fflush(stdout);
		_exit(0);
	}
	int st = -1;
	waitpid(pid, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static int child_add(int read_event, int fd, size_t size)
{
	pid_t pid = fork();
	if (pid == 0) {
		uint64_t cq = 0;
		sceKernelCreateEqueue(&cq, "child");
		int r = read_event ? sceKernelAddReadEvent(cq, fd, size, NULL) : sceKernelAddWriteEvent(cq, fd, size, NULL);
		printf("[child] the add answered %#x\n", (unsigned)r);
		fflush(stdout);
		_exit(r == 0 ? 0 : r == S_EBADF ? 3 : 4);
	}
	int st = -1;
	waitpid(pid, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* child_add on descriptor 0, made a copy of `source` first (-1: closed), in a child of its own */
static int child_add_at_0(int read_event, int source)
{
	fflush(stdout);
	pid_t pid = fork();
	if (pid == 0) {
		if (source < 0)
			close(0);
		else if (dup2(source, 0))
			_exit(5);
		_exit(child_add(read_event, 0, 1));
	}
	int st = -1;
	waitpid(pid, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static void descriptor_events(void)
{
	uint64_t q = 0;
	struct kev ev[4];
	int n = -1, marker = 0;
	unsigned t20 = 20000, t1s = 1000000;
	char b[8];
	expect("fd: create", sceKernelCreateEqueue(&q, "fd"), 0);

	/* E1 to E20; `app`, `ac` and `ls` also serve the stop checks at the end */
	char path[] = "/tmp/ariel-equeue-XXXXXX";
	int app = mkstemp(path), ac = -1, ls = -1;
	expect("fixture: a file", app >= 0, 1);
	pipe_rules(q);
	file_rules(q, app, path);
	tcp_rules(q, &ac, &ls);
	registration_rules(q, ac, ls, app);

	/* a local (AF_UNIX) listener: data is the real count of connections waiting, as FreeBSD's
	 * so_qlen (spec section 4, item 6) */
	{
		int ul = socket(AF_UNIX, SOCK_STREAM, 0), u1 = socket(AF_UNIX, SOCK_STREAM, 0), u2 = socket(AF_UNIX, SOCK_STREAM, 0);
		struct sockaddr_un ua = { .sun_family = AF_UNIX };
		snprintf(ua.sun_path + 1, sizeof ua.sun_path - 1, "ariel-equeue-%d", (int)getpid());
		socklen_t ul_len = (socklen_t)(offsetof(struct sockaddr_un, sun_path) + 1 + strlen(ua.sun_path + 1));
		expect("unix: listen", bind(ul, (struct sockaddr *)&ua, ul_len) || listen(ul, 4), 0);
		expect("unix: two connects", connect(u1, (struct sockaddr *)&ua, ul_len) || connect(u2, (struct sockaddr *)&ua, ul_len), 0);
		expect("unix: add read on the listener", sceKernelAddReadEvent(q, ul, 1, NULL), 0);
		expect("unix: listener readable", sceKernelWaitEqueue(q, ev, 4, &n, &t1s) == 0 && n == 1, 1);
		expect("unix: data 2, the two connections waiting", ev[0].data, 2);
		/* control: a fixed answer of 1 (any listener with someone waiting) would be seen */
		control("a local listener answers 1 for two connections", ev[0].data, 1);
		sceKernelDeleteReadEvent(q, ul);
		/* a host that cannot count (the board image's kernel has no sock_diag): the event stays
		 * correct, ready with data 1, the lowest count known true; no stop (spec section 4,
		 * item 6; section 7). Forced through the test hook */
		ariel_equeue_test_no_count = true;
		expect("no count: add read on the listener", sceKernelAddReadEvent(q, ul, 1, NULL), 0);
		expect("no count: listener readable", sceKernelWaitEqueue(q, ev, 4, &n, &t1s) == 0 && n == 1, 1);
		expect("no count: data 1 (the lowest count known true)", ev[0].data, 1);
		/* control: the real count (2) is not known on this path; a check that wanted it is seen */
		control("no count: the listener answers its two connections", ev[0].data, 2);
		int a1 = accept(ul, NULL, NULL), a2 = accept(ul, NULL, NULL);
		expect("no count: both accepted", a1 >= 0 && a2 >= 0, 1);
		expect("no count: none waiting ETIMEDOUT", sceKernelWaitEqueue(q, ev, 4, &n, &t20), S_ETIMEDOUT);
		ariel_equeue_test_no_count = false;
		sceKernelDeleteReadEvent(q, ul);
		close(a1), close(a2), close(u1), close(u2), close(ul);
	}

	/* title F's case: a READ event, size 1, on a datagram socket (spec 3.1, "Callers seen"). Ready
	 * with datagrams queued; data the next datagram's size, Linux's answer, a recorded deviation
	 * from FreeBSD's whole-buffer count (spec section 4, item 11) */
	{
		int ur = socket(AF_INET, SOCK_DGRAM, 0), us = socket(AF_INET, SOCK_DGRAM, 0);
		struct sockaddr_in da = { .sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
		socklen_t dl = sizeof da;
		expect("udp: bind", bind(ur, (struct sockaddr *)&da, sizeof da) ||
		       getsockname(ur, (struct sockaddr *)&da, &dl), 0);
		expect("udp: add read, size 1", sceKernelAddReadEvent(q, ur, 1, &marker), 0);
		expect("udp: empty ETIMEDOUT", sceKernelWaitEqueue(q, ev, 4, &n, &t20), S_ETIMEDOUT);
		expect("udp: send 5", sendto(us, "first", 5, 0, (struct sockaddr *)&da, sizeof da), 5);
		expect("udp: send 9", sendto(us, "second-dg", 9, 0, (struct sockaddr *)&da, sizeof da), 9);
		memset(ev, 0, sizeof ev);
		expect("udp: readable", sceKernelWaitEqueue(q, ev, 4, &n, &t1s), 0);
		expect("udp: one event, ident the socket, READ, the marker",
		       n == 1 && ev[0].ident == (uintptr_t)ur && ev[0].filter == -1 && ev[0].udata == &marker, 1);
		expect("udp: data 5, the first datagram's size", ev[0].data, 5);
		expect("udp: flags EV_ADD, no EV_EOF", ev[0].flags, 0x1);
		/* control: FreeBSD's count of the whole buffer (14) would be seen */
		control("a datagram socket's data counts both datagrams", ev[0].data, 14);
		expect("udp: recv 5", recv(ur, b, sizeof b, 0), 5);
		expect("udp: still readable, data 9", sceKernelWaitEqueue(q, ev, 4, &n, &t1s) == 0 && n == 1 &&
		       ev[0].data == 9, 1);
		expect("udp: recv the second", recv(ur, b, sizeof b, 0), 8);
		expect("udp: drained ETIMEDOUT", sceKernelWaitEqueue(q, ev, 4, &n, &t20), S_ETIMEDOUT);
		expect("udp: delete read", sceKernelDeleteReadEvent(q, ur), 0);
		close(ur), close(us);
	}

	/* the named stops (spec 3.1, "Which descriptors", and section 4, items 2-4 and 10): another
	 * kind of descriptor; a size > 1 on a socket or a regular file. A descriptor that is not open
	 * answers EBADF whatever the size (FreeBSD looks it up before any filter) */
	int dn = open("/dev/null", O_RDWR);
	int wp[2];
	(void)!pipe(wp);
	expect("stop: read event on /dev/null (a character device)", child_add(1, dn, 0), 9);
	expect("stop: write event on a pipe's write end (section 4, item 3)", child_add(0, wp[1], 1), 9);
	expect("stop: read event on a pipe's write end", child_add(1, wp[1], 0), 9);
	/* E21: the project's own rule, for want of a source: a watermark above 1 (2 is the first) on a
	 * socket or a regular file is a named stop, and so is descriptor 0 */
	for (int reading = 0; reading < 2; reading++) {
		expect("E21: stop: size 2 on a socket", child_add(reading, ac, 2), 9);
		expect("E21: stop: size 4096 on a socket", child_add(reading, ac, 4096), 9);
		expect("E21: stop: size 2 on a file", child_add(reading, app, 2), 9);
		expect("E21: stop: size 4096 on a file", child_add(reading, app, 4096), 9);
		/* descriptor 0 as a copy of a file, which is taken under any other number; then closed */
		expect("E21: stop: descriptor 0, open on a file", child_add_at_0(reading, app), 9);
		expect("E21: descriptor 0 closed: EBADF (child 3)", child_add_at_0(reading, -1), 3);
	}
	/* a number surely not open: a fresh dup, closed at once */
	int gone = dup(app);
	close(gone);
	expect("closed fd, size 2: EBADF, no stop (section 4, item 4; child 3)", child_add(1, gone, 2), 3);
	/* control: the old order (the stop before EBADF) would be seen */
	control("a closed fd with size 2 ends in a stop", child_add(1, gone, 2), 9);
	expect("no stop: size 1 on a file answers", child_add(1, app, 1), 0);
	/* control: a supported add is not a stop; a check that wanted one would be seen */
	control("a supported add (a file, size 0) ends in a stop", child_add(0, app, 0), 9);

	close(dn), close(wp[0]), close(wp[1]), close(ac), close(ls), close(app);
	unlink(path);
	expect("fd: delete queue", sceKernelDeleteEqueue(q), 0);
}

int main(void)
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	uint64_t q = 0, q2 = 0;
	struct kev ev[4];
	int n = -1;
	unsigned zero = 0, t50 = 50000;

	/* create (Equeue.cpp:691-704): EINVAL on a null out or name; handles from 1, distinct */
	expect("create null out EINVAL", sceKernelCreateEqueue(NULL, "q"), S_EINVAL);
	expect("create null name EINVAL", sceKernelCreateEqueue(&q, NULL), S_EINVAL);
	expect("create", sceKernelCreateEqueue(&q, "title"), 0);
	expect("create second", sceKernelCreateEqueue(&q2, "other"), 0);
	expect("handle nonzero", q != 0, 1);
	expect("handles distinct", q != q2, 1);

	/* wait's argument checks: EBADF, EFAULT, EINVAL; a poll with nothing is ETIMEDOUT, *out 0 */
	expect("wait bad queue EBADF", sceKernelWaitEqueue(0x9999, ev, 1, &n, &zero), S_EBADF);
	expect("wait null events EFAULT", sceKernelWaitEqueue(q, NULL, 1, &n, &zero), S_EFAULT);
	expect("wait num 0 EINVAL", sceKernelWaitEqueue(q, ev, 0, &n, &zero), S_EINVAL);
	expect("wait null out EINVAL", sceKernelWaitEqueue(q, ev, 1, NULL, &zero), S_EINVAL);
	expect("poll empty ETIMEDOUT", sceKernelWaitEqueue(q, ev, 1, &n, &zero), S_ETIMEDOUT);
	expect("poll empty out 0", n, 0);

	/* user events, edge: reported once per trigger, data = udata = the argument */
	expect("trigger absent ENOENT", sceKernelTriggerUserEvent(q, 7, NULL), S_ENOENT);
	expect("add edge", sceKernelAddUserEventEdge(q, 7), 0);
	expect("add edge bad queue EBADF", sceKernelAddUserEventEdge(0x9999, 7), S_EBADF);
	expect("untriggered poll ETIMEDOUT", sceKernelWaitEqueue(q, ev, 4, &n, &zero), S_ETIMEDOUT);
	expect("trigger", sceKernelTriggerUserEvent(q, 7, (void *)0x1234), 0);
	memset(ev, 0, sizeof ev);
	expect("wait one", sceKernelWaitEqueue(q, ev, 4, &n, &zero), 0);
	expect("one event", n, 1);
	expect("ident 7", ev[0].ident, 7);
	expect("filter USER -11", ev[0].filter, -11);
	expect("flags ADD|CLEAR", ev[0].flags, 0x21);
	expect("data = argument", ev[0].data, 0x1234);
	expect("udata = argument", (long long)(uintptr_t)ev[0].udata, 0x1234);
	expect("GetEventId", sceKernelGetEventId(&ev[0]), 7);
	expect("GetEventFilter", sceKernelGetEventFilter(&ev[0]), -11);
	expect("GetEventFilter null 0", sceKernelGetEventFilter(NULL), 0);
	/* GetEventUserData: the udata field (EventAccessors.cpp:43-45; GuestEqueueEvents.cpp:55) */
	expect("GetEventUserData = udata", (long long)(uintptr_t)sceKernelGetEventUserData(&ev[0]), 0x1234);
	/* a null event: a named stop (the reference throws, EventAccessors.cpp:10-14; RejectsNull,
	 * GuestEqueueEvents.cpp:550), in a child that must end with ariel_stop's status 9 */
	expect("GetEventUserData null: a named stop", child_userdata(NULL), 9);
	/* control: a valid event answers, so the check above sees a stop that is not there */
	control("GetEventUserData on a valid event ends in a stop", child_userdata(&ev[0]), 9);
	expect("edge: not reported again", sceKernelWaitEqueue(q, ev, 4, &n, &zero), S_ETIMEDOUT);

	/* two events in list order (the order of adding); num limits the copy */
	expect("add edge 8", sceKernelAddUserEventEdge(q, 8), 0);
	sceKernelTriggerUserEvent(q, 8, (void *)8);
	sceKernelTriggerUserEvent(q, 7, (void *)7);
	expect("wait num 1", sceKernelWaitEqueue(q, ev, 1, &n, &zero), 0);
	expect("first in list order: 7", ev[0].ident, 7);
	expect("then 8", sceKernelWaitEqueue(q, ev, 4, &n, &zero) == 0 && n == 1 && ev[0].ident == 8, 1);

	/* a timed wait: woken by a trigger from another thread; a timeout gives ETIMEDOUT. The first has
	 * a long limit: on a loaded machine the thread's trigger can come well after its 30 ms */
	g_q = q;
	pthread_t t;
	pthread_create(&t, NULL, trigger_later, (void *)0x77);
	double t0 = now_ms();
	expect("timed wait woken", sceKernelWaitEqueue(q, ev, 4, &n, &g_patient), 0);
	pthread_join(t, NULL);
	expect("woken by 7 / 0x77", ev[0].ident == 7 && ev[0].data == 0x77, 1);
	t0 = now_ms();
	expect("timed wait times out", sceKernelWaitEqueue(q, ev, 4, &n, &t50), S_ETIMEDOUT);
	double waited = now_ms() - t0;
	expect("waited about 50 ms (>= 49)", waited >= 49.0, 1);

	/* delete a user event: ENOENT after */
	expect("delete user event", sceKernelDeleteUserEvent(q, 8), 0);
	expect("delete again ENOENT", sceKernelDeleteUserEvent(q, 8), S_ENOENT);
	expect("trigger deleted ENOENT", sceKernelTriggerUserEvent(q, 8, NULL), S_ENOENT);

	/* Ariel's producer calls: a level event stays reported, a oneshot goes */
	expect("producer add level", ariel_equeue_add(q, 0x100, -13, 0, (void *)0xabc), 0);
	expect("producer add oneshot", ariel_equeue_add(q, 0x101, -14, 0x10, NULL), 0);
	expect("producer trigger level", ariel_equeue_trigger(q, 0x100, -13, 5, 42, false, NULL), 0);
	expect("producer trigger oneshot", ariel_equeue_trigger(q, 0x101, -14, 0, 1, false, NULL), 0);
	expect("both reported", sceKernelWaitEqueue(q, ev, 4, &n, &zero) == 0 && n == 2, 1);
	expect("level keeps udata and data", ev[0].ident == 0x100 && ev[0].udata == (void *)0xabc && ev[0].data == 42 &&
	       ev[0].fflags == 5, 1);
	expect("level again", sceKernelWaitEqueue(q, ev, 4, &n, &zero) == 0 && n == 1 && ev[0].ident == 0x100, 1);
	expect("oneshot gone", ariel_equeue_trigger(q, 0x101, -14, 0, 1, false, NULL), S_ENOENT);
	expect("producer remove", ariel_equeue_remove(q, 0x100, -13), 0);
	expect("queue valid", ariel_equeue_valid(q), 1);

	/* delete the queue: a blocked waiter returns EBADF; the handle is then bad */
	pthread_create(&t, NULL, wait_forever, &q2);
	usleep(20000);
	expect("delete queue", sceKernelDeleteEqueue(q2), 0);
	pthread_join(t, NULL);
	expect("waiter on a deleted queue EBADF", g_waiter_result, S_EBADF);
	expect("delete again EBADF", sceKernelDeleteEqueue(q2), S_EBADF);
	expect("deleted queue not valid", ariel_equeue_valid(q2), 0);
	expect("delete q", sceKernelDeleteEqueue(q), 0);

	descriptor_events();

	/* control: an edge event expected to be reported twice must be seen as wrong */
	uint64_t c = 0;
	sceKernelCreateEqueue(&c, "control");
	sceKernelAddUserEventEdge(c, 1);
	sceKernelTriggerUserEvent(c, 1, NULL);
	sceKernelWaitEqueue(c, ev, 4, &n, &zero);
	int before = g_bad;
	printf("[equeue] control (must fail):\n");
	expect("control: the edge event reported a second time", sceKernelWaitEqueue(c, ev, 4, &n, &zero), 0);
	if (g_bad == before + 1) {
		g_bad = before;
		printf("[equeue] control failed as it must\n");
	} else {
		printf("[bad] control: a wrong expectation was not seen\n");
		g_bad = before + 1;
	}
	if (!g_controls_ok)
		g_bad++;
	printf("[equeue] %d expectations, %d wrong (timed wait %.1f ms)\n", g_checks, g_bad, waited);
	return g_bad ? 1 : 0;
}

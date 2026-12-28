// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libkernel's POSIX sockets, import-coverage batch 2c (research/libkernel-spec/
 * sockets.md): the board's sockets, on the board's network (docs/DECISIONS.md 2026-11-10, the
 * network is real; sdk/PROPOSAL-net.md 2A, the switch, 2026-11-13).
 *
 * - Descriptors are the host's (kernel_file.c): a socket is a Linux socket, read, written and
 *   closed by the file calls.
 * - The title's values are FreeBSD 11's (the PS5's kernel), each translated to the Linux symbol of
 *   the same meaning, never passed by number: families, types and their flags, addresses (a
 *   FreeBSD sockaddr starts with a length byte), socket / TCP / IP / IPv6 options, message flags,
 *   poll events, fcntl commands and flags, ioctl requests. The values: FreeBSD release/11.0.0
 *   sys/sys/socket.h, sys/netinet/in.h, tcp.h, sys/netinet6/in6.h, sys/sys/un.h, filio.h, poll.h,
 *   fcntl.h, select.h, errno.h (read for this file); AnyPS5 6c1efc7 core/libs/prx/libkernel/
 *   Socket (level 3, read, not copied) where it adds what FreeBSD does not say.
 * - Addresses go to the host as asked: connect and sendto reach whatever the board's routes reach,
 *   a bind to 0.0.0.0 or :: stays on every interface, and a failure is the board's kernel's
 *   (ENETUNREACH with no route, EADDRNOTAVAIL for an address the board does not have), translated.
 *   Until 2026-11-13 Ariel refused everything past loopback itself (the offline console of
 *   2026-11-09). AF_INET6 sockets start V6ONLY, FreeBSD's default (net.inet6.ip6.v6only 1; AnyPS5
 *   Udp.cpp:1511 does the same).
 * - Sends never raise SIGPIPE in Ariel's process: MSG_NOSIGNAL always (EPIPE is answered; FreeBSD
 *   would signal the title unless SO_NOSIGPIPE or MSG_NOSIGNAL; a title's SIGPIPE handler is not
 *   called).
 * - What no title has shown yet stops the run naming itself: an option, flag, command or request
 *   not in the tables below, an AF_UNIX path, a raw socket.
 * POSIX names: -1 with the FreeBSD errno in the title's cell (kernel_file.c's bsd_errno).
 */
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/eventfd.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include "process.h"

int bsd_errno(int linux_errno);

/* FreeBSD errno values (sys/sys/errno.h) this file answers itself */
#define B_EBADF          9
#define B_EFAULT         14
#define B_EINVAL         22
#define B_ENOSPC         28
#define B_EAFNOSUPPORT   47
#define B_EOPNOTSUPP     45
#define B_EPROTONOSUPPORT 43
#define B_ENOPROTOOPT    42
#define B_EADDRNOTAVAIL  49
#define B_ENAMETOOLONG   63

/* families (socket.h:199-230), types and their flags (socket.h:100-113) */
#define B_AF_UNIX        1
#define B_AF_INET        2
#define B_AF_INET6       28
#define B_SOCK_STREAM    1
#define B_SOCK_DGRAM     2
#define B_SOCK_RAW       3
#define B_SOCK_SEQPACKET 5
#define B_SOCK_CLOEXEC   0x10000000
#define B_SOCK_NONBLOCK  0x20000000
#define B_SOCK_MAXADDRLEN 255           /* socket.h: the longest address getsockaddr copies */

static int fail(int bsd)
{
	ariel_thread()->errno_bsd = bsd;
	return -1;
}

static int fail_host(void)
{
	return fail(bsd_errno(errno));
}

static void stop_unknown(const char *fn, const char *what, long long value)
{
	char why[200];
	snprintf(why, sizeof why, "%s: %s %#llx (not seen in a title yet; not translated)\n", fn, what, value);
	ariel_stop(why);
}

/* ---- addresses ----
 * FreeBSD (in.h:95, in6.h:123, un.h:47): {u8 len, u8 family, ...}; Linux: {u16 family, ...}; the
 * rest of sockaddr_in (16 bytes) and sockaddr_in6 (28) lies at the same offsets. */
struct baddr {
	struct sockaddr_storage ss;
	socklen_t len;
};

/* The title's address into Linux's; 0, or a FreeBSD errno. A null address with a length is
 * EFAULT, a length past 255 ENAMETOOLONG, shorter than its family's struct EINVAL (FreeBSD
 * getsockaddr and in_pcbbind / in6_pcbbind's length checks). */
static int addr_in(const char *fn, const void *a, uint32_t len, struct baddr *out)
{
	if (!a)
		return B_EFAULT;
	if (len > B_SOCK_MAXADDRLEN)
		return B_ENAMETOOLONG;
	if (len < 2)
		return B_EINVAL;
	const uint8_t *b = a;
	memset(out, 0, sizeof *out);
	switch (b[1]) {
	case B_AF_INET: {
		if (len < 16)
			return B_EINVAL;
		struct sockaddr_in *s = (struct sockaddr_in *)&out->ss;
		s->sin_family = AF_INET;
		memcpy(&s->sin_port, b + 2, 2);
		memcpy(&s->sin_addr, b + 4, 4);
		out->len = sizeof *s;
		return 0;
	}
	case B_AF_INET6: {
		if (len < 28)
			return B_EINVAL;
		struct sockaddr_in6 *s = (struct sockaddr_in6 *)&out->ss;
		s->sin6_family = AF_INET6;
		memcpy(&s->sin6_port, b + 2, 2);
		memcpy(&s->sin6_flowinfo, b + 4, 4);
		memcpy(&s->sin6_addr, b + 8, 16);
		memcpy(&s->sin6_scope_id, b + 24, 4);
		out->len = sizeof *s;
		return 0;
	}
	case B_AF_UNIX:
		stop_unknown(fn, "an AF_UNIX path address, family", B_AF_UNIX);
		return B_EINVAL;
	default:
		return B_EAFNOSUPPORT;
	}
}

/* Linux's address into the title's buffer: *len in, the bytes written out (FreeBSD copies
 * min(*len, sa_len) and answers that, sys/kern/uipc_syscalls.c kern_getsockname). An unnamed
 * AF_UNIX address is FreeBSD's sun_noname, {16, AF_LOCAL}, 16 bytes (uipc_usrreq.c). */
static int addr_out(const struct sockaddr *la, socklen_t llen, void *a, uint32_t *len)
{
	uint8_t b[28];
	uint32_t n;
	memset(b, 0, sizeof b);
	if (la->sa_family == AF_INET && llen >= sizeof(struct sockaddr_in)) {
		const struct sockaddr_in *s = (const struct sockaddr_in *)la;
		n = 16;
		memcpy(b + 2, &s->sin_port, 2);
		memcpy(b + 4, &s->sin_addr, 4);
		b[1] = B_AF_INET;
	} else if (la->sa_family == AF_INET6 && llen >= sizeof(struct sockaddr_in6)) {
		const struct sockaddr_in6 *s = (const struct sockaddr_in6 *)la;
		n = 28;
		memcpy(b + 2, &s->sin6_port, 2);
		memcpy(b + 4, &s->sin6_flowinfo, 4);
		memcpy(b + 8, &s->sin6_addr, 16);
		memcpy(b + 24, &s->sin6_scope_id, 4);
		b[1] = B_AF_INET6;
	} else if (la->sa_family == AF_UNIX && llen <= sizeof(sa_family_t) + 1) {
		n = 16;
		b[1] = B_AF_UNIX;
	} else {
		stop_unknown("addresses", "a host address of family", la->sa_family);
		return B_EINVAL;
	}
	b[0] = (uint8_t)n;
	if (!len)
		return B_EFAULT;
	uint32_t m = *len < n ? *len : n;
	if (m && !a)
		return B_EFAULT;
	memcpy(a, b, m);
	*len = m;
	return 0;
}

/* ---- socket, socketpair ---- */

static int type_in(int type, int *linux_type)
{
	int base = type & ~(B_SOCK_CLOEXEC | B_SOCK_NONBLOCK);
	int t;
	switch (base) {
	case B_SOCK_STREAM: t = SOCK_STREAM; break;
	case B_SOCK_DGRAM: t = SOCK_DGRAM; break;
	case B_SOCK_SEQPACKET: t = SOCK_SEQPACKET; break;
	case B_SOCK_RAW:
		stop_unknown("socket", "a raw socket, type", type);
		return -1;
	default:
		return -1;
	}
	if (type & B_SOCK_CLOEXEC)
		t |= SOCK_CLOEXEC;
	if (type & B_SOCK_NONBLOCK)
		t |= SOCK_NONBLOCK;
	*linux_type = t;
	return 0;
}

int ariel_socket(int family, int type, int protocol)
{
	ARIEL_CALL("%d, %#x, %d", family, type, protocol);
	int lf = family == B_AF_INET ? AF_INET : family == B_AF_INET6 ? AF_INET6 : family == B_AF_UNIX ? AF_UNIX : -1;
	if (lf < 0)
		return fail(B_EAFNOSUPPORT);
	int lt;
	if (type_in(type, &lt))
		return fail(B_EPROTONOSUPPORT);         /* FreeBSD socreate: no protosw for the type */
	int d = socket(lf, lt, protocol);
	if (d < 0)
		return fail_host();
	if (lf == AF_INET6) {
		int one = 1;
		setsockopt(d, IPPROTO_IPV6, IPV6_V6ONLY, &one, sizeof one);
	}
	return d;
}

/* socketpair: AF_UNIX only (FreeBSD's TCP and UDP have no pru_connect2: EOPNOTSUPP; an unknown
 * family EAFNOSUPPORT); a protocol other than 0 EPROTONOSUPPORT; a null result EFAULT */
int ariel_socketpair(int family, int type, int protocol, int *sv)
{
	ARIEL_CALL("%d, %#x, %d, %p", family, type, protocol, (void *)sv);
	if (family == B_AF_INET || family == B_AF_INET6)
		return fail(B_EOPNOTSUPP);
	if (family != B_AF_UNIX)
		return fail(B_EAFNOSUPPORT);
	if (protocol)
		return fail(B_EPROTONOSUPPORT);
	int lt;
	if (type_in(type, &lt))
		return fail(B_EPROTONOSUPPORT);
	if (!sv)
		return fail(B_EFAULT);
	int h[2];
	if (socketpair(AF_UNIX, lt, 0, h))
		return fail_host();
	sv[0] = h[0], sv[1] = h[1];
	return 0;
}

/* ---- the wait of a blocking call (sdk/PROPOSAL-net-abort.md 2A, approved 2026-11-15) ----
 * A call on a blocking socket does not sleep in the board's kernel, where nothing could cut it
 * short: it is registered on the socket, tried without blocking (MSG_DONTWAIT; accept and connect
 * as below), and waits in ppoll on the socket and an eventfd of its own, made only when the call
 * has to wait (shadPS4 811bfcd src/core/net/guest_net.cpp:371-408, its RunBlocking; level 3).
 * ariel_socket_wake ends every wait registered on a socket with EINTR (libSceNet's abort, step 2
 * of the proposal). The console's kernel is FreeBSD 11's, so its rules are kept (release/11.0.0):
 * - a receive or send waits SO_RCVTIMEO / SO_SNDTIMEO at most for each sleep, the time starting
 *   again after each wake (sbwait, sys/kern/uipc_sockbuf.c:259-267), then EAGAIN;
 * - accept and connect have no timeout (msleep with 0, uipc_syscalls.c:375-376, :577-578; Linux
 *   would apply the socket's timeouts there);
 * - a call cut short (EINTR) or timed out (EAGAIN) after moving bytes answers the count
 *   (kern_sendit, kern_recvit, uipc_syscalls.c:850, :1045); any other error answers the error;
 * - a blocking stream send sends everything (sosend_generic), MSG_WAITALL on a stream receive
 *   fills the buffer or stops at the end of the stream.
 * A host signal during the wait does not end it (the wait goes on; FreeBSD restarts the call
 * with SA_RESTART and answers EINTR without). Not interruptible: read and write on a socket
 * (kernel_file.c), and an accept that loses a connection to another thread's accept between the
 * ppoll and the accept (it waits in the kernel for the next one). */
struct sock_wait {
	int d;
	dev_t dev;
	ino_t ino;
	int efd;                 /* -1 until the call waits */
	int woken;               /* set by ariel_socket_wake */
	struct sock_wait *next;
};

#define SOCK_WAIT_BUCKETS 256
static pthread_mutex_t g_wait_lock = PTHREAD_MUTEX_INITIALIZER;
static struct sock_wait *g_wait[SOCK_WAIT_BUCKETS];

static void wait_begin(struct sock_wait *w, int d)
{
	struct stat st;
	memset(w, 0, sizeof *w);
	w->d = d, w->efd = -1;
	if (!fstat(d, &st))
		w->dev = st.st_dev, w->ino = st.st_ino;
	pthread_mutex_lock(&g_wait_lock);
	struct sock_wait **b = &g_wait[(unsigned)d % SOCK_WAIT_BUCKETS];
	w->next = *b, *b = w;
	pthread_mutex_unlock(&g_wait_lock);
}

static void wait_end(struct sock_wait *w)
{
	pthread_mutex_lock(&g_wait_lock);
	for (struct sock_wait **p = &g_wait[(unsigned)w->d % SOCK_WAIT_BUCKETS]; *p; p = &(*p)->next)
		if (*p == w) {
			*p = w->next;
			break;
		}
	pthread_mutex_unlock(&g_wait_lock);
	if (w->efd >= 0)
		close(w->efd);
}

static int wait_woken(struct sock_wait *w)
{
	return __atomic_load_n(&w->woken, __ATOMIC_ACQUIRE);
}

/* Wake every call waiting on socket d (it answers EINTR); the number woken. A call on a socket
 * that was closed and replaced at the same descriptor is not woken (the inode differs). */
int ariel_socket_wake(int d)
{
	struct stat st;
	if (d < 0 || fstat(d, &st))
		return 0;
	int n = 0;
	pthread_mutex_lock(&g_wait_lock);
	for (struct sock_wait *w = g_wait[(unsigned)d % SOCK_WAIT_BUCKETS]; w; w = w->next)
		if (w->d == d && w->dev == st.st_dev && w->ino == st.st_ino && !w->woken) {
			__atomic_store_n(&w->woken, 1, __ATOMIC_RELEASE);
			if (w->efd >= 0) {
				uint64_t one = 1;
				ssize_t r = write(w->efd, &one, sizeof one);
				(void)r;
			}
			n++;
		}
	pthread_mutex_unlock(&g_wait_lock);
	return n;
}

/* One sleep: 0 = the socket has an event (try again), else a Linux errno: EINTR woken, EAGAIN the
 * time ran out, ENOBUFS no eventfd (shadPS4 answers NoBufs there, guest_net.cpp:318-320). */
static int wait_for(struct sock_wait *w, short ev, const struct timespec *to)
{
	pthread_mutex_lock(&g_wait_lock);
	if (w->efd < 0 && !w->woken)
		w->efd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
	int efd = w->efd, woken = w->woken;
	pthread_mutex_unlock(&g_wait_lock);
	if (woken)
		return EINTR;
	if (efd < 0)
		return ENOBUFS;
	for (;;) {
		struct pollfd p[2] = { { .fd = w->d, .events = ev }, { .fd = efd, .events = POLLIN } };
		int n = ppoll(p, 2, to, NULL);
		if (n < 0 && errno == EINTR)
			continue;
		if (n < 0)
			return errno;
		if (p[1].revents || wait_woken(w))
			return EINTR;
		return n ? 0 : EAGAIN;
	}
}

/* the socket's own timeout (SO_RCVTIMEO / SO_SNDTIMEO, set by libkernel's setsockopt or
 * libSceNet's 0x1105 / 0x1106): 1 and *to, or 0 for none */
static int sock_timeo(int d, int opt, struct timespec *to)
{
	struct timeval tv;
	socklen_t l = sizeof tv;
	if (getsockopt(d, SOL_SOCKET, opt, &tv, &l) || (tv.tv_sec == 0 && tv.tv_usec == 0))
		return 0;
	to->tv_sec = tv.tv_sec, to->tv_nsec = tv.tv_usec * 1000L;
	return 1;
}

/* the call blocks: a blocking socket and no MSG_DONTWAIT */
static int sock_blocks(int d, int lflags)
{
	int fl = fcntl(d, F_GETFL);
	return !(lflags & MSG_DONTWAIT) && fl >= 0 && !(fl & O_NONBLOCK);
}

static int sock_stream(int d)
{
	int type = 0;
	socklen_t tl = sizeof type;
	return !getsockopt(d, SOL_SOCKET, SO_TYPE, &type, &tl) && type == SOCK_STREAM;
}

/* one non-blocking attempt of a receive or send: done = the bytes already moved by this call */
typedef ssize_t (*sock_op)(void *ctx, int lflags, size_t done);

/* A blocking receive (POLLIN, SO_RCVTIMEO) or send (POLLOUT, SO_SNDTIMEO): whole = 1 goes on
 * until total bytes (a stream send, a stream MSG_WAITALL receive) or the end of the stream. */
static int64_t sock_blocking(int d, short ev, int lflags, size_t total, int whole, sock_op op, void *ctx)
{
	struct sock_wait w;
	struct timespec to;
	int has_to = sock_timeo(d, ev == POLLIN ? SO_RCVTIMEO : SO_SNDTIMEO, &to);
	wait_begin(&w, d);
	size_t done = 0;
	int err = 0;
	for (;;) {
		if (wait_woken(&w)) {
			err = EINTR;
			break;
		}
		ssize_t r = op(ctx, lflags | MSG_DONTWAIT, done);
		if (r >= 0) {
			done += (size_t)r;
			if (!whole || r == 0 || done >= total)
				break;
			continue;
		}
		if (errno != EAGAIN && errno != EWOULDBLOCK) {
			err = errno;
			break;
		}
		err = wait_for(&w, ev, has_to ? &to : NULL);
		if (err)
			break;
	}
	wait_end(&w);
	if (err && done && (err == EINTR || err == EAGAIN))
		err = 0;
	if (err) {
		errno = err;
		return fail_host();
	}
	return (int64_t)done;
}

/* ---- bind, connect, listen, accept, shutdown, names ---- */

int ariel_bind(int d, const void *addr, uint32_t len)
{
	ARIEL_CALL("%d, %p, %u", d, addr, len);
	struct baddr a;
	int e = addr_in(__func__, addr, len, &a);
	if (e)
		return fail(e);
	return bind(d, (struct sockaddr *)&a.ss, a.len) ? fail_host() : 0;
}

/* connect, bounded by libSceNet's connect timeout (0x1109, net.c) when us > 0: a blocking stream
 * socket waits at most us microseconds in all for the connection; 1 = the time ran out, the
 * attempt left running in the kernel (as AnyPS5 2f9ad54 does; the socket keeps its blocking mode).
 * us <= 0: no limit (FreeBSD's connect has no timeout, above). The wait of a blocking stream
 * socket is the interruptible one (above): woken, it answers EINTR and the connection goes on in
 * the background, as FreeBSD's does (uipc_syscalls.c:577-584: the sleep interrupted, the socket
 * still connecting). Any other socket is connect's own answer. 0, or -1 with the FreeBSD errno. */
int ariel_connect_within(int d, const void *addr, uint32_t len, int us)
{
	ARIEL_CALL("%d, %p, %u, %d", d, addr, len, us);
	struct baddr a;
	int e = addr_in(__func__, addr, len, &a);
	if (e)
		return fail(e);
	int fl = fcntl(d, F_GETFL);
	if (fl < 0)
		return fail(B_EBADF);
	if ((fl & O_NONBLOCK) || !sock_stream(d))
		return connect(d, (struct sockaddr *)&a.ss, a.len) ? fail_host() : 0;
	struct sock_wait w;
	wait_begin(&w, d);
	if (fcntl(d, F_SETFL, fl | O_NONBLOCK)) {
		wait_end(&w);
		return fail_host();
	}
	int err = connect(d, (struct sockaddr *)&a.ss, a.len) ? errno : 0;
	struct timespec end;
	clock_gettime(CLOCK_MONOTONIC, &end);
	end.tv_sec += us / 1000000;
	end.tv_nsec += (long)(us % 1000000) * 1000;
	if (end.tv_nsec >= 1000000000L)
		end.tv_sec++, end.tv_nsec -= 1000000000L;
	int ran_out = 0;
	while (err == EINPROGRESS) {
		struct timespec left, *to = NULL;
		if (us > 0) {
			struct timespec now;
			clock_gettime(CLOCK_MONOTONIC, &now);
			long long ns = (long long)(end.tv_sec - now.tv_sec) * 1000000000LL + (end.tv_nsec - now.tv_nsec);
			if (ns <= 0) {
				ran_out = 1;
				break;
			}
			left.tv_sec = ns / 1000000000LL, left.tv_nsec = ns % 1000000000LL;
			to = &left;
		}
		int r = wait_for(&w, POLLOUT, to);
		if (r == EAGAIN)
			continue;               /* the deadline is checked above */
		if (r) {
			err = r;
			break;
		}
		int so = 0;
		socklen_t sl = sizeof so;
		err = getsockopt(d, SOL_SOCKET, SO_ERROR, &so, &sl) ? errno : so;
	}
	fcntl(d, F_SETFL, fl);
	wait_end(&w);
	if (ran_out)
		return 1;
	if (err) {
		errno = err;
		return fail_host();
	}
	return 0;
}

int ariel_connect(int d, const void *addr, uint32_t len)
{
	ARIEL_CALL("%d, %p, %u", d, addr, len);
	return ariel_connect_within(d, addr, len, 0);
}

int ariel_listen(int d, int backlog)
{
	ARIEL_CALL("%d, %d", d, backlog);
	return listen(d, backlog) ? fail_host() : 0;
}

int ariel_accept(int d, void *addr, uint32_t *len)
{
	ARIEL_CALL("%d, %p, %p", d, addr, (void *)len);
	struct sockaddr_storage ss;
	socklen_t sl = sizeof ss;
	if (sock_blocks(d, 0)) {        /* the interruptible wait (above), no timeout as FreeBSD's */
		struct sock_wait w;
		wait_begin(&w, d);
		int r = wait_for(&w, POLLIN, NULL);
		wait_end(&w);
		if (r) {
			errno = r;
			return fail_host();
		}
	}
	int c = accept(d, (struct sockaddr *)&ss, &sl);
	if (c < 0)
		return fail_host();
	if (addr) {
		int e = addr_out((struct sockaddr *)&ss, sl, addr, len);
		if (e) {
			close(c);
			return fail(e);
		}
	}
	return c;
}

/* shutdown: SHUT_RD 0, SHUT_WR 1, SHUT_RDWR 2 (socket.h:563-565), Linux's the same */
int ariel_shutdown(int d, int how)
{
	ARIEL_CALL("%d, %d", d, how);
	if (shutdown(d, how))
		return fail_host();
	if (how != 1)                       /* the read side shut (title-e-lot2.md; Udp.cpp:1904) */
		ariel_equeue_receive_shut(d);
	return 0;
}

static int name_of(int peer, int d, void *addr, uint32_t *len)
{
	struct sockaddr_storage ss;
	socklen_t sl = sizeof ss;
	if ((peer ? getpeername : getsockname)(d, (struct sockaddr *)&ss, &sl))
		return fail_host();
	int e = addr_out((struct sockaddr *)&ss, sl, addr, len);
	return e ? fail(e) : 0;
}

int ariel_getsockname(int d, void *addr, uint32_t *len)
{
	ARIEL_CALL("%d, %p, %p", d, addr, (void *)len);
	return name_of(0, d, addr, len);
}

int ariel_getpeername(int d, void *addr, uint32_t *len)
{
	ARIEL_CALL("%d, %p, %p", d, addr, (void *)len);
	return name_of(1, d, addr, len);
}

/* ---- data ----
 * Message flags (socket.h:417-434 -> Linux bits/socket.h): OOB, PEEK, DONTROUTE the same; EOR 0x8,
 * TRUNC 0x10, CTRUNC 0x20, WAITALL 0x40, DONTWAIT 0x80, NOSIGNAL 0x20000 by name. */
static int msg_flags(const char *fn, int f)
{
	static const struct { int b, l; } t[] = {
		{ 0x1, MSG_OOB }, { 0x2, MSG_PEEK }, { 0x4, MSG_DONTROUTE }, { 0x8, MSG_EOR }, { 0x10, MSG_TRUNC },
		{ 0x20, MSG_CTRUNC }, { 0x40, MSG_WAITALL }, { 0x80, MSG_DONTWAIT }, { 0x20000, MSG_NOSIGNAL },
	};
	int l = 0, seen = 0;
	for (unsigned i = 0; i < sizeof t / sizeof t[0]; i++)
		if (f & t[i].b)
			l |= t[i].l, seen |= t[i].b;
	if (f & ~seen)
		stop_unknown(fn, "message flags", f & ~seen);
	return l;
}

/* the arguments of one receive or send, for its non-blocking attempts */
struct io_ctx {
	int d;
	void *buf;
	size_t n;
	struct sockaddr *sa;     /* sendto: the address; recvfrom: where the sender goes, or NULL */
	socklen_t salen;
	socklen_t *sal;          /* recvfrom: the sender's length */
};

static ssize_t op_sendto(void *p, int lflags, size_t done)
{
	struct io_ctx *c = p;
	return sendto(c->d, (char *)c->buf + done, c->n - done, lflags, c->sa, c->salen);
}

static ssize_t op_recvfrom(void *p, int lflags, size_t done)
{
	struct io_ctx *c = p;
	if (c->sal)
		*c->sal = sizeof(struct sockaddr_storage);
	return recvfrom(c->d, (char *)c->buf + done, c->n - done, lflags, c->sa, c->sal);
}

int64_t ariel_sendto(int d, const void *buf, size_t n, int flags, const void *addr, uint32_t len)
{
	ARIEL_CALL_HOT("%d, %p, %#zx, %#x, %p, %u", d, buf, n, flags, addr, len);
	int lf = msg_flags(__func__, flags) | MSG_NOSIGNAL;
	struct baddr a;
	if (addr) {
		int e = addr_in(__func__, addr, len, &a);
		if (e)
			return fail(e);
	}
	struct io_ctx c = { d, (void *)buf, n, addr ? (struct sockaddr *)&a.ss : NULL, addr ? a.len : 0, NULL };
	if (sock_blocks(d, lf))
		return sock_blocking(d, POLLOUT, lf, n, sock_stream(d), op_sendto, &c);
	ssize_t r = op_sendto(&c, lf, 0);
	return r < 0 ? fail_host() : r;
}

int64_t ariel_send(int d, const void *buf, size_t n, int flags)
{
	ARIEL_CALL_HOT("%d, %p, %#zx, %#x", d, buf, n, flags);
	return ariel_sendto(d, buf, n, flags, NULL, 0);
}

int64_t ariel_recvfrom(int d, void *buf, size_t n, int flags, void *addr, uint32_t *len)
{
	ARIEL_CALL_HOT("%d, %p, %#zx, %#x, %p, %p", d, buf, n, flags, addr, (void *)len);
	struct sockaddr_storage ss;
	socklen_t sl = sizeof ss;
	int lf = msg_flags(__func__, flags);
	struct io_ctx c = { d, buf, n, addr ? (struct sockaddr *)&ss : NULL, 0, addr ? &sl : NULL };
	int64_t r;
	if (sock_blocks(d, lf)) {
		int whole = (lf & MSG_WAITALL) && sock_stream(d);
		if (whole && (lf & MSG_PEEK))
			stop_unknown(__func__, "MSG_PEEK with MSG_WAITALL on a blocking stream, flags", flags);
		r = sock_blocking(d, POLLIN, whole ? lf & ~MSG_WAITALL : lf, n, whole, op_recvfrom, &c);
		if (r < 0)
			return r;
	} else {
		r = op_recvfrom(&c, lf, 0);
		if (r < 0)
			return fail_host();
	}
	if (addr) {
		if (sl == 0) {                  /* a connected stream: no address (FreeBSD answers length 0) */
			if (len)
				*len = 0;
		} else {
			int e = addr_out((struct sockaddr *)&ss, sl, addr, len);
			if (e)
				return fail(e);
		}
	}
	return r;
}

int64_t ariel_recv(int d, void *buf, size_t n, int flags)
{
	ARIEL_CALL_HOT("%d, %p, %#zx, %#x", d, buf, n, flags);
	return ariel_recvfrom(d, buf, n, flags, NULL, NULL);
}

/* ---- sendmsg, recvmsg (research/libkernel-spec/sockets.md, lot 10) ----
 * FreeBSD's msghdr (socket.h:407-415) is 48 bytes: name +0, namelen u32 +8, iov +16, iovlen int
 * +24, control +32, controllen u32 +40, flags int +44; Linux's has size_t iovlen and controllen
 * (56 bytes), so it is rebuilt. The iovec {base, size_t len} is the same on both and is passed as
 * it is. An iovlen past UIO_MAXIOV 1024 (or below 0: copyiniov takes it unsigned) EMSGSIZE 40, a
 * total length past SSIZE_MAX EINVAL (sys_sendmsg / sys_recvmsg, kern_sendit / kern_recvit,
 * uipc_syscalls.c). Control data no title has shown: a send with it, or a receive offering a
 * buffer for it, stops. */
struct bmsghdr {
	void *name;
	uint32_t namelen;
	struct iovec *iov;
	int iovlen;
	void *control;
	uint32_t controllen;
	int flags;
};
_Static_assert(sizeof(struct bmsghdr) == 48, "FreeBSD msghdr");

#define B_EMSGSIZE 40
#define B_UIO_MAXIOV 1024

static int iov_check(const struct bmsghdr *m)
{
	if (m->iovlen < 0 || m->iovlen > B_UIO_MAXIOV)
		return B_EMSGSIZE;
	if (m->iovlen && !m->iov)
		return B_EFAULT;
	size_t total = 0;
	for (int i = 0; i < m->iovlen; i++) {
		if (m->iov[i].iov_len > (size_t)SSIZE_MAX - total)
			return B_EINVAL;
		total += m->iov[i].iov_len;
	}
	return 0;
}

struct msg_ctx {
	int d;
	struct msghdr *h;
	struct iovec *iov;       /* the title's vector */
	int iovlen;
	struct iovec *copy;      /* the rest of it after a part was sent, or NULL */
};

/* one attempt of a sendmsg; after a stream send sent part, the rest of the vector from where it
 * stopped (a copy: the title's vector is not changed) */
static ssize_t op_sendmsg(void *p, int lflags, size_t done)
{
	struct msg_ctx *c = p;
	if (done) {
		if (!c->copy && !(c->copy = malloc(sizeof *c->copy * (size_t)c->iovlen))) {
			errno = ENOBUFS;
			return -1;
		}
		int k = 0;
		size_t skip = done;
		for (int i = 0; i < c->iovlen; i++) {
			if (skip >= c->iov[i].iov_len) {
				skip -= c->iov[i].iov_len;
				continue;
			}
			c->copy[k].iov_base = (char *)c->iov[i].iov_base + skip;
			c->copy[k].iov_len = c->iov[i].iov_len - skip;
			skip = 0, k++;
		}
		c->h->msg_iov = c->copy;
		c->h->msg_iovlen = (size_t)k;
	}
	return sendmsg(c->d, c->h, lflags);
}

int64_t ariel_sendmsg(int d, const struct bmsghdr *m, int flags)
{
	ARIEL_CALL_HOT("%d, %p, %#x", d, (const void *)m, flags);
	if (!m)
		return fail(B_EFAULT);
	int e = iov_check(m);
	if (e)
		return fail(e);
	if (m->control && m->controllen)
		stop_unknown(__func__, "control data, bytes", m->controllen);
	struct baddr a;
	struct msghdr h = { .msg_iov = m->iov, .msg_iovlen = (size_t)m->iovlen };
	if (m->name) {
		e = addr_in(__func__, m->name, m->namelen, &a);
		if (e)
			return fail(e);
		h.msg_name = &a.ss;
		h.msg_namelen = a.len;
	}
	int lf = msg_flags(__func__, flags) | MSG_NOSIGNAL;
	if (sock_blocks(d, lf)) {
		size_t total = 0;
		for (int i = 0; i < m->iovlen; i++)
			total += m->iov[i].iov_len;
		struct msg_ctx c = { d, &h, m->iov, m->iovlen, NULL };
		int64_t r = sock_blocking(d, POLLOUT, lf, total, sock_stream(d), op_sendmsg, &c);
		free(c.copy);
		return r;
	}
	ssize_t r = sendmsg(d, &h, lf);
	return r < 0 ? fail_host() : r;
}

/* The header back as FreeBSD writes it (sys_recvmsg copies the whole msghdr out): namelen the
 * bytes of the sender copied (0 for a connected stream), controllen 0, flags the call's flags with
 * what the receive found ORed in (soreceive's *flagsp |= flags): EOR, TRUNC, CTRUNC, OOB. */
static ssize_t op_recvmsg(void *p, int lflags, size_t done)
{
	struct msg_ctx *c = p;
	(void)done;
	if (c->h->msg_name)
		c->h->msg_namelen = sizeof(struct sockaddr_storage);
	return recvmsg(c->d, c->h, lflags);
}

int64_t ariel_recvmsg(int d, struct bmsghdr *m, int flags)
{
	ARIEL_CALL_HOT("%d, %p, %#x", d, (void *)m, flags);
	if (!m)
		return fail(B_EFAULT);
	int e = iov_check(m);
	if (e)
		return fail(e);
	if (m->control && m->controllen)
		stop_unknown(__func__, "a buffer for control data, bytes", m->controllen);
	struct sockaddr_storage ss;
	struct msghdr h = { .msg_iov = m->iov, .msg_iovlen = (size_t)m->iovlen };
	if (m->name) {
		h.msg_name = &ss;
		h.msg_namelen = sizeof ss;
	}
	int lf = msg_flags(__func__, flags);
	ssize_t r;
	if (sock_blocks(d, lf)) {
		if ((lf & MSG_WAITALL) && sock_stream(d))
			stop_unknown(__func__, "MSG_WAITALL on a blocking stream, flags", flags);
		struct msg_ctx c = { d, &h, m->iov, m->iovlen, NULL };
		r = sock_blocking(d, POLLIN, lf, 0, 0, op_recvmsg, &c);
		if (r < 0)
			return r;
	} else {
		r = recvmsg(d, &h, lf);
		if (r < 0)
			return fail_host();
	}
	if (m->name) {
		if (h.msg_namelen == 0) {
			m->namelen = 0;
		} else {
			e = addr_out((struct sockaddr *)&ss, h.msg_namelen, m->name, &m->namelen);
			if (e)
				return fail(e);
		}
	} else {
		m->namelen = 0;
	}
	m->controllen = 0;
	int out = flags;
	if (h.msg_flags & MSG_EOR)
		out |= 0x8;
	if (h.msg_flags & MSG_TRUNC)
		out |= 0x10;
	if (h.msg_flags & MSG_CTRUNC)
		out |= 0x20;
	if (h.msg_flags & MSG_OOB)
		out |= 0x1;
	m->flags = out;
	return r;
}

/* ---- options ----
 * One row per option a title has set or read: FreeBSD level and name, Linux level and name, the
 * kind of value. Levels: SOL_SOCKET 0xffff (socket.h:190), IPPROTO_IP 0, IPPROTO_TCP 6,
 * IPPROTO_IPV6 41 (in.h:41-126). */
enum { V_INT, V_LINGER, V_TIMEVAL, V_NONE, V_MREQ6 };

struct opt {
	int blevel, bname;
	int llevel, lname;      /* -1: accepted and recorded nowhere (see its comment) */
	int kind;
	const char *what;
};

static const struct opt g_opts[] = {
	/* SO_ACCEPTCONN (socket.h:120), read only: a read answers FreeBSD's bit, 0x2 when listening
	 * (sogetopt, uipc_socket.c:2768-2772: so_options & the name), Linux's SO_ACCEPTCONN 0 / 1 */
	{ 0xffff, 0x0002, SOL_SOCKET, SO_ACCEPTCONN, V_INT, "SO_ACCEPTCONN" },
	{ 0xffff, 0x0004, SOL_SOCKET, SO_REUSEADDR, V_INT, "SO_REUSEADDR" },          /* socket.h:121 */
	{ 0xffff, 0x0008, SOL_SOCKET, SO_KEEPALIVE, V_INT, "SO_KEEPALIVE" },          /* :122 */
	{ 0xffff, 0x0010, SOL_SOCKET, SO_DONTROUTE, V_INT, "SO_DONTROUTE" },          /* :123 */
	{ 0xffff, 0x0020, SOL_SOCKET, SO_BROADCAST, V_INT, "SO_BROADCAST" },          /* :124 */
	{ 0xffff, 0x0080, SOL_SOCKET, SO_LINGER, V_LINGER, "SO_LINGER" },             /* :128 */
	{ 0xffff, 0x0100, SOL_SOCKET, SO_OOBINLINE, V_INT, "SO_OOBINLINE" },          /* :129 */
	{ 0xffff, 0x0200, SOL_SOCKET, SO_REUSEPORT, V_INT, "SO_REUSEPORT" },          /* :131 */
	/* SO_NOSIGPIPE (:133): Ariel never raises SIGPIPE (MSG_NOSIGNAL on every send) */
	{ 0xffff, 0x0800, -1, -1, V_INT, "SO_NOSIGPIPE" },
	{ 0xffff, 0x1001, SOL_SOCKET, SO_SNDBUF, V_INT, "SO_SNDBUF" },                /* :143 */
	{ 0xffff, 0x1002, SOL_SOCKET, SO_RCVBUF, V_INT, "SO_RCVBUF" },                /* :144 */
	{ 0xffff, 0x1004, SOL_SOCKET, SO_RCVLOWAT, V_INT, "SO_RCVLOWAT" },            /* :146 */
	{ 0xffff, 0x1005, SOL_SOCKET, SO_SNDTIMEO, V_TIMEVAL, "SO_SNDTIMEO" },        /* :147 */
	{ 0xffff, 0x1006, SOL_SOCKET, SO_RCVTIMEO, V_TIMEVAL, "SO_RCVTIMEO" },        /* :148 */
	{ 0xffff, 0x1007, SOL_SOCKET, SO_ERROR, V_INT, "SO_ERROR" },                  /* :149, read only */
	{ 0xffff, 0x1008, SOL_SOCKET, SO_TYPE, V_INT, "SO_TYPE" },                    /* :150, read only */
	/* 0x1200: the console's own non-blocking switch, an int (AnyPS5 SocketOptions.cpp:42, 206-221,
	 * level 3; not in FreeBSD's header): FIONBIO */
	{ 0xffff, 0x1200, -2, -2, V_INT, "non-blocking (0x1200)" },
	{ 6, 1, IPPROTO_TCP, TCP_NODELAY, V_INT, "TCP_NODELAY" },                     /* tcp.h:160 */
	{ 6, 2, IPPROTO_TCP, TCP_MAXSEG, V_INT, "TCP_MAXSEG" },                       /* :162 */
	{ 6, 0x100, IPPROTO_TCP, TCP_KEEPIDLE, V_INT, "TCP_KEEPIDLE" },               /* :170, seconds both */
	{ 6, 0x200, IPPROTO_TCP, TCP_KEEPINTVL, V_INT, "TCP_KEEPINTVL" },             /* :171 */
	{ 6, 0x400, IPPROTO_TCP, TCP_KEEPCNT, V_INT, "TCP_KEEPCNT" },                 /* :172 */
	{ 0, 3, IPPROTO_IP, IP_TOS, V_INT, "IP_TOS" },                                /* in.h:409 */
	{ 0, 4, IPPROTO_IP, IP_TTL, V_INT, "IP_TTL" },                                /* :410 */
	/* IP_RECVDSTADDR (in.h:413) and IPV6_RECVPKTINFO (in6.h:451) ask for control data that only
	 * recvmsg delivers; no title imports recvmsg: accepted, nothing to deliver */
	{ 0, 7, -1, -1, V_INT, "IP_RECVDSTADDR" },
	/* IP_HDRINCL (in.h:408) is raw IP's alone (raw_ip.c:583, 636 rip_ctloutput); Ariel makes no
	 * raw socket (socket stops), so every socket that gets here is UDP or TCP: answered below */
	{ 0, 2, -4, -4, V_INT, "IP_HDRINCL" },
	/* IP_DONTFRAG (in.h:470), the DF bit and no local fragmentation: Linux has no such option; its
	 * IP_MTU_DISCOVER IP_PMTUDISC_DO does the same (a datagram past the path's MTU EMSGSIZE), off is
	 * IP_PMTUDISC_WANT, Linux's default (ip(7)). Read back: stops (not seen) */
	{ 0, 67, -3, -3, V_INT, "IP_DONTFRAG" },
	{ 41, 27, IPPROTO_IPV6, IPV6_V6ONLY, V_INT, "IPV6_V6ONLY" },                   /* in6.h:430 */
	{ 41, 36, -1, -1, V_INT, "IPV6_RECVPKTINFO" },
	{ 41, 62, IPPROTO_IPV6, IPV6_DONTFRAG, V_INT, "IPV6_DONTFRAG" },               /* in6.h:487 */
	/* multicast (in6.h:411-414; ip6_setmoptions / ip6_getmoptions, in6_mcast.c), the checks below.
	 * The interface is an index on both, u_int on FreeBSD, int on Linux (linux/in6.h:60-66,
	 * v6.18); 0 is "no interface named": the route to the group picks it on both
	 * (in6p_lookup_mcast_ifp, in6_mcast.c:1773-1792; ip6_mc_find_dev, net/ipv6/mcast.c). */
	{ 41, 9, IPPROTO_IPV6, IPV6_MULTICAST_IF, V_INT, "IPV6_MULTICAST_IF" },
	{ 41, 11, IPPROTO_IPV6, IPV6_MULTICAST_LOOP, V_INT, "IPV6_MULTICAST_LOOP" },
	/* struct ipv6_mreq {in6_addr, index} 20 bytes on both (in6.h:541-544) */
	{ 41, 12, IPPROTO_IPV6, IPV6_ADD_MEMBERSHIP, V_MREQ6, "IPV6_JOIN_GROUP" },
};

static const struct opt *opt_find(const char *fn, int level, int name)
{
	for (unsigned i = 0; i < sizeof g_opts / sizeof g_opts[0]; i++)
		if (g_opts[i].blevel == level && g_opts[i].bname == name)
			return &g_opts[i];
	char why[160];
	snprintf(why, sizeof why, "%s: level %#x option %#x (not seen in a title yet; not translated)\n", fn,
		 level, name);
	ariel_stop(why);
	return NULL;
}

/* the value sizes (FreeBSD: int 4, struct linger {int, int} 8, struct timeval {time_t, long} 16
 * on amd64; Linux's the same) */
static uint32_t opt_size(int kind)
{
	return kind == V_LINGER ? 8u : kind == V_TIMEVAL ? 16u : kind == V_MREQ6 ? 20u : 4u;
}

/* the socket's family and type, the host's (the same numbers for the ones Ariel makes); -1 on a
 * bad descriptor or a non-socket, errno set */
static int sock_int(int d, int name)
{
	int v = -1;
	socklen_t l = sizeof v;
	return getsockopt(d, SOL_SOCKET, name, &v, &l) ? -1 : v;
}

static int is_mc6(const struct opt *o)
{
	return o->blevel == 41 && (o->bname == 9 || o->bname == 11 || o->bname == 12);
}

/* IPv6 multicast options on a socket: an AF_INET socket's protocol hands the IPv6 level to
 * ip_ctloutput, which refuses another level with EINVAL (udp_usrreq.c:993-1007, tcp_ctloutput
 * tcp_usrreq.c:1388-1401, ip_output.c:947-948); on an AF_INET6 socket, a stream EOPNOTSUPP
 * (ip6_setmoptions in6_mcast.c:2561-2565, ip6_getmoptions :1697-1704; Linux takes some of them on
 * TCP). 0, a FreeBSD errno, or -1 with errno for the host's refusal. */
static int mc6_refusal(int d)
{
	int fam = sock_int(d, SO_DOMAIN);
	if (fam < 0)
		return -1;
	if (fam != AF_INET6)
		return B_EINVAL;
	return sock_int(d, SO_TYPE) == SOCK_STREAM ? B_EOPNOTSUPP : 0;
}

/* IP_HDRINCL on a UDP or TCP socket: AF_INET, ip_ctloutput's default ENOPROTOOPT
 * (ip_output.c:1211-1212 set, :1371-1372 get); AF_INET6, ip6_ctloutput refuses the IP level with
 * EINVAL (ip6_output.c:1395-1396). Never read the value. */
static int hdrincl(const char *fn, int d)
{
	int fam = sock_int(d, SO_DOMAIN);
	if (fam < 0)
		return fail_host();
	if (fam == AF_INET6)
		return fail(B_EINVAL);
	if (fam != AF_INET)
		stop_unknown(fn, "IP_HDRINCL on a socket of family", fam);
	return fail(B_ENOPROTOOPT);
}

/* IPV6_JOIN_GROUP (in6p_join_group, in6_mcast.c:1801-1905): a nonzero index is looked at first
 * (:1844-1849, EADDRNOTAVAIL past the last interface): it stops; then the group not multicast
 * EINVAL (:1901-1902, Linux the same); no interface for it EADDRNOTAVAIL (:1904-1905, Linux
 * ENODEV); a group this socket already joined EINVAL (:1969, Linux EADDRINUSE). */
static int join6(const void *val)
{
	uint8_t m[20];
	uint32_t idx;
	memcpy(m, val, 20);
	memcpy(&idx, m + 16, 4);
	if (idx)
		stop_unknown("ariel_setsockopt", "IPV6_JOIN_GROUP on interface index", idx);
	if (m[0] != 0xff)
		return fail(B_EINVAL);
	return 0;
}

int ariel_setsockopt(int d, int level, int name, const void *val, uint32_t len)
{
	ARIEL_CALL("%d, %#x, %#x, %p, %u", d, level, name, val, len);
	const struct opt *o = opt_find(__func__, level, name);
	if (o->blevel == 0xffff && (o->bname == 0x0002 || o->bname == 0x1007 || o->bname == 0x1008))
		return fail(B_ENOPROTOOPT);     /* read only: sosetopt's SOL_SOCKET default (uipc_socket.c:2681-2686) */
	if (o->llevel == -4)
		return hdrincl(__func__, d);
	if (is_mc6(o)) {        /* FreeBSD: EFAULT and EBADF / ENOTSOCK (kern_setsockopt), then the
				 * family and type (above), before any length (ip6_setmoptions) */
		if (!val && len)
			return fail(B_EFAULT);
		int r = mc6_refusal(d);
		if (r)
			return r < 0 ? fail_host() : fail(r);
	}
	if (len < opt_size(o->kind))
		return fail(B_EINVAL);
	if (!val)
		return fail(B_EFAULT);
	if (fcntl(d, F_GETFD) < 0)
		return fail(B_EBADF);
	if (o->llevel == -2) {                          /* the console's non-blocking switch */
		int on = *(const int *)val != 0;
		return ioctl(d, FIONBIO, &on) ? fail_host() : 0;
	}
	if (o->llevel == -1)
		return 0;
	if (is_mc6(o)) {
		/* IF and LOOP: exactly a u_int, else EINVAL (in6_mcast.c:2340-2341, :2601-2602; Linux
		 * takes longer); LOOP 0 or 1 (:2608-2609, Linux the same) */
		uint32_t u;
		memcpy(&u, val, 4);
		if (o->bname != 12 && len != 4)
			return fail(B_EINVAL);
		if (o->bname == 11 && u > 1)
			return fail(B_EINVAL);
		if (o->bname == 9 && u)         /* an index: Ariel has not seen where a title takes one */
			stop_unknown(__func__, "IPV6_MULTICAST_IF with interface index", u);
		if (o->bname == 12) {
			if (join6(val) < 0)
				return -1;
			if (!setsockopt(d, IPPROTO_IPV6, IPV6_ADD_MEMBERSHIP, val, 20))
				return 0;
			return errno == ENODEV ? fail(B_EADDRNOTAVAIL) : errno == EADDRINUSE ? fail(B_EINVAL) : fail_host();
		}
	}
	if (o->llevel == -3) {                          /* IP_DONTFRAG */
		int pmtu = *(const int *)val ? IP_PMTUDISC_DO : IP_PMTUDISC_WANT;
		return setsockopt(d, IPPROTO_IP, IP_MTU_DISCOVER, &pmtu, sizeof pmtu) ? fail_host() : 0;
	}
	return setsockopt(d, o->llevel, o->lname, val, opt_size(o->kind)) ? fail_host() : 0;
}

int ariel_getsockopt(int d, int level, int name, void *val, uint32_t *len)
{
	ARIEL_CALL("%d, %#x, %#x, %p, %p", d, level, name, val, (void *)len);
	const struct opt *o = opt_find(__func__, level, name);
	if (!len || !val)
		return fail(B_EFAULT);
	if (o->llevel == -4)
		return hdrincl(__func__, d);
	if (is_mc6(o)) {
		int r = mc6_refusal(d);
		if (o->bname == 12)             /* JOIN is set only: ip6_ctloutput's get default (ip6_output.c:2121-2122) */
			r = r == B_EOPNOTSUPP ? 0 : r;
		if (r)
			return r < 0 ? fail_host() : fail(r);
		if (o->bname == 12)
			return fail(B_ENOPROTOOPT);
	}
	if (o->llevel < 0)
		stop_unknown(__func__, "an option Ariel takes but cannot read back,", name);
	uint8_t v[16];
	socklen_t vl = sizeof v;
	if (getsockopt(d, o->llevel, o->lname, v, &vl))
		return fail_host();
	if (o->blevel == 0xffff && o->bname == 0x1007) {      /* SO_ERROR: the pending error, FreeBSD's number */
		int e;
		memcpy(&e, v, 4);
		e = e ? bsd_errno(e) : 0;
		memcpy(v, &e, 4);
	}
	if (o->blevel == 0xffff && o->bname == 2) {        /* SO_ACCEPTCONN: FreeBSD's bit, not Linux's 1 */
		int e;
		memcpy(&e, v, 4);
		e = e ? 0x0002 : 0;
		memcpy(v, &e, 4);
	}
	/* SO_TYPE: SOCK_STREAM 1, DGRAM 2, RAW 3, SEQPACKET 5 on both */
	uint32_t n = opt_size(o->kind);
	if (*len < n)
		n = *len;               /* FreeBSD sooptcopyout copies min(len, size) and answers it */
	memcpy(val, v, n);
	*len = n;
	return 0;
}

/* ---- select, poll ---- */

/* select (FreeBSD sys/kern/sys_generic.c:1013-1019 kern_select): nfds below 0 EINVAL; FreeBSD
 * trims nfds to the highest open descriptor + 1, Ariel to FD_SETSIZE 1024 (select.h:59, the size of
 * the sets; descriptors past it are not in them); the sets are the same bitmaps of 64-bit words on both; the timeout
 * a struct timeval {i64, i64}, left unchanged (FreeBSD does not write it back: a copy goes to
 * Linux), a negative or past-a-second microsecond field EINVAL */
int ariel_select(int nfds, void *r, void *w, void *x, const void *timeout)
{
	ARIEL_CALL_HOT("%d, %p, %p, %p, %p", nfds, r, w, x, timeout);
	if (nfds < 0)
		return fail(B_EINVAL);
	if (nfds > FD_SETSIZE)
		nfds = FD_SETSIZE;
	struct timeval tv, *tp = NULL;
	if (timeout) {
		int64_t t[2];
		memcpy(t, timeout, 16);
		if (t[0] < 0 || t[1] < 0 || t[1] >= 1000000)
			return fail(B_EINVAL);
		tv.tv_sec = t[0], tv.tv_usec = t[1];
		tp = &tv;
	}
	size_t words = ((size_t)nfds + 63) / 64;
	fd_set s[3];
	void *const in[3] = { r, w, x };
	for (int i = 0; i < 3; i++) {
		FD_ZERO(&s[i]);
		if (in[i])
			memcpy(&s[i], in[i], words * 8);
	}
	int n = select(nfds, r ? &s[0] : NULL, w ? &s[1] : NULL, x ? &s[2] : NULL, tp);
	if (n < 0)
		return fail_host();
	for (int i = 0; i < 3; i++)
		if (in[i])
			memcpy(in[i], &s[i], words * 8);
	return n;
}

/* poll: struct pollfd {int fd; short events, revents} on both; the event bits (poll.h:61-80):
 * IN 1, PRI 2, OUT 4 (= WRNORM), ERR 8, HUP 0x10, NVAL 0x20, RDNORM 0x40, RDBAND 0x80 the same as
 * Linux's; WRBAND 0x100 is Linux's 0x200. POLLINIGNEOF 0x2000 and other bits stop. A timeout
 * below -1 (INFTIM) is EINVAL, nfds past both the open limit and FD_SETSIZE EINVAL
 * (sys_generic.c:1333-1336, 1382-1383; Linux takes any negative timeout as INFTIM); here past
 * 1024. */
struct bpollfd {
	int fd;
	short events, revents;
};

int ariel_poll(struct bpollfd *fds, unsigned nfds, int timeout)
{
	ARIEL_CALL_HOT("%p, %u, %d", (void *)fds, nfds, timeout);
	if (nfds > FD_SETSIZE || timeout < -1)
		return fail(B_EINVAL);
	if (nfds && !fds)
		return fail(B_EFAULT);
	struct pollfd *p = nfds ? calloc(nfds, sizeof *p) : NULL;
	if (nfds && !p)
		return fail(12 /* ENOMEM */);
	for (unsigned i = 0; i < nfds; i++) {
		int e = fds[i].events;
		if (e & ~0x1ff)
			stop_unknown(__func__, "poll events", e & ~0x1ff);
		p[i].fd = fds[i].fd;
		p[i].events = (short)((e & 0xff) | (e & 0x100 ? POLLWRBAND : 0));
	}
	int n = poll(p, nfds, timeout);
	if (n < 0) {
		int e = errno;
		free(p);
		return fail(bsd_errno(e));
	}
	for (unsigned i = 0; i < nfds; i++) {
		int v = p[i].revents;
		fds[i].revents = (short)((v & 0xff) | (v & POLLWRNORM ? 0x4 : 0) | (v & POLLWRBAND ? 0x100 : 0));
	}
	free(p);
	return n;
}

/* ---- fcntl, ioctl ----
 * fcntl (fcntl.h:218-249): F_DUPFD 0, F_GETFD 1, F_SETFD 2, F_GETFL 3, F_SETFL 4, F_DUP2FD 10,
 * F_DUPFD_CLOEXEC 17, FD_CLOEXEC 1 (Linux's the same bit). The status flags (fcntl.h:76-95):
 * O_ACCMODE 3 the same, O_NONBLOCK 4, O_APPEND 8, O_ASYNC 0x40, O_FSYNC 0x80, O_DIRECT 0x10000 by
 * name; F_SETFL takes only those (FreeBSD FCNTLFLAGS, others ignored as there). Any descriptor,
 * files too. The other commands (owner, locks) stop. AnyPS5 answers F_DUPFD_CLOEXEC on a socket
 * with EOPNOTSUPP (Udp.cpp:1404); FreeBSD 11 duplicates any descriptor: Ariel does. */
static const struct { int b, l; } g_fl[] = {
	{ 0x4, O_NONBLOCK }, { 0x8, O_APPEND }, { 0x40, O_ASYNC }, { 0x80, O_SYNC }, { 0x10000, O_DIRECT },
};

void ariel_file_duplicated(int from, int to);  /* kernel_file.c: a duplicate of an /app0 file is one too */

int ariel_fcntl(int d, int cmd, intptr_t arg)
{
	ARIEL_CALL("%d, %d, %#lx", d, cmd, (long)arg);
	int r;
	switch (cmd) {
	case 0:
		r = fcntl(d, F_DUPFD, (int)arg);
		if (r >= 0)
			ariel_file_duplicated(d, r);
		break;
	case 17:
		r = fcntl(d, F_DUPFD_CLOEXEC, (int)arg);
		if (r >= 0)
			ariel_file_duplicated(d, r);
		break;
	case 10:
		if (fcntl(d, F_GETFD) < 0)
			return fail(B_EBADF);
		r = (int)arg == d ? d : dup2(d, (int)arg);
		/* the replaced descriptor's events go once the host's dup2 succeeded, as the reference's
		 * Linux dup2 (AnyPS5 5e58891 File/src/Stdio.cpp:1072-1078); a failed one keeps them */
		if (r >= 0 && r != d) {
			ariel_equeue_descriptor_closed(r);
			ariel_file_duplicated(d, r);
		}
		break;
	case 1:
		r = fcntl(d, F_GETFD);
		if (r >= 0)
			r &= FD_CLOEXEC;
		break;
	case 2:
		r = fcntl(d, F_SETFD, (int)arg & 1 ? FD_CLOEXEC : 0);
		break;
	case 3: {
		int l = fcntl(d, F_GETFL);
		if (l < 0)
			return fail_host();
		r = l & O_ACCMODE;
		for (unsigned i = 0; i < sizeof g_fl / sizeof g_fl[0]; i++)
			if ((l & g_fl[i].l) == g_fl[i].l)
				r |= g_fl[i].b;
		return r;
	}
	case 4: {
		int l = 0;
		for (unsigned i = 0; i < sizeof g_fl / sizeof g_fl[0]; i++)
			if ((int)arg & g_fl[i].b)
				l |= g_fl[i].l;
		r = fcntl(d, F_SETFL, l);
		break;
	}
	case 5: case 6: case 7: case 8: case 9: case 11: case 12: case 13:
		stop_unknown(__func__, "command", cmd);
		return -1;
	default:
		return fail(B_EINVAL);
	}
	return r < 0 ? fail_host() : r;
}

/* ioctl: FIONBIO _IOW('f', 126, int) and FIONREAD _IOR('f', 127, int) (filio.h:46-47; IOC_IN
 * 0x80000000, IOC_OUT 0x40000000, length << 16, group << 8, number: sys/sys/ioccom.h), the two
 * AnyPS5 answers on sockets (Udp.cpp:1862-1916); any other request stops naming itself */
#define B_FIONBIO  0x8004667eull
#define B_FIONREAD 0x4004667full

int ariel_ioctl(int d, uint64_t request, void *arg)
{
	ARIEL_CALL("%d, %#llx, %p", d, (unsigned long long)request, arg);
	if (request != B_FIONBIO && request != B_FIONREAD)
		stop_unknown(__func__, "request", (long long)request);
	if (!arg)
		return fail(B_EFAULT);
	return ioctl(d, request == B_FIONBIO ? FIONBIO : FIONREAD, arg) ? fail_host() : 0;
}

/* ---- the address text ----
 * __inet_ntop(family, src, dst, size) / __inet_pton(family, src, dst) (NIDs 4pYihoPggn8,
 * fyPeCKJ94Hg; AnyPS5 6c1efc7 AddressConversion.cpp:191-221): AF_INET 2 and AF_INET6 28 only, else
 * EAFNOSUPPORT (ntop: null; pton: -1); ntop's text too long for size ENOSPC (FreeBSD inet_ntop(3)).
 * The text is the host's (RFC 5952 forms on both). libScePosix's inet_ntop (5jRCs2axtr4) is the
 * same function (AnyPS5 5e58891 Socket/src/Socket.cpp:148-150).
 * A family 28 answer zeroes the rest of dst up to size; a family 2 answer writes the text and its
 * terminator only (AnyPS5 5e58891 AddressConversion.cpp:224, and the byte images its
 * tests/GuestAddressConversion.cpp:174-429 records as the console's, sizes up to 65536). */
const char *ariel_inet_ntop(int family, const void *src, char *dst, uint32_t size)
{
	ARIEL_CALL("%d, %p, %p, %u", family, src, (void *)dst, size);
	int lf = family == B_AF_INET ? AF_INET : family == B_AF_INET6 ? AF_INET6 : -1;
	if (lf < 0) {
		fail(B_EAFNOSUPPORT);
		return NULL;
	}
	const char *r = inet_ntop(lf, src, dst, size);
	if (!r) {
		fail(errno == ENOSPC ? B_ENOSPC : bsd_errno(errno));
		return NULL;
	}
	if (family == B_AF_INET6) {
		size_t n = strlen(dst) + 1;
		memset(dst + n, 0, size - n);
	}
	return r;
}

int ariel_inet_pton(int family, const char *src, void *dst)
{
	ARIEL_CALL("%d, \"%s\", %p", family, src ? src : "(null)", dst);
	int lf = family == B_AF_INET ? AF_INET : family == B_AF_INET6 ? AF_INET6 : -1;
	if (lf < 0)
		return fail(B_EAFNOSUPPORT);
	return inet_pton(lf, src, dst);
}

/* tcgetattr / tcsetattr on a socket (kernel_file.c asks): FreeBSD hands a socket's ioctl it does
 * not know to the protocol's pru_control (sys/kern/sys_socket.c:240-258): an internet socket
 * answers EADDRNOTAVAIL, a local one EOPNOTSUPP (AnyPS5 File/src/Terminal.cpp:72-77, the same
 * answers); 0 for a descriptor that is no socket */
int ariel_socket_terminal_error(int d)
{
	int dom;
	socklen_t l = sizeof dom;
	if (getsockopt(d, SOL_SOCKET, SO_DOMAIN, &dom, &l))
		return 0;
	return dom == AF_UNIX ? B_EOPNOTSUPP : B_EADDRNOTAVAIL;
}


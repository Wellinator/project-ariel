/* SPDX-License-Identifier: MIT */
/*
 * ariel-logd: the launcher log's reader (sdk/PROPOSAL-launcher-log.md, 1A 2A 3A 4A).
 *
 * PID 1 makes one pipe at boot and keeps its read end open for the life of the system; the
 * launcher (and every title it starts) writes to the write end. This program inherits the read
 * end on fd 0 and does three things with every byte it reads:
 *   - appends it to the board's file (default /run/ariel/launcher.log, a tmpfs: RAM); at
 *     32 MiB the file is renamed <file>.1 (rename(2) replaces the older .1) and a new one is
 *     opened, so the board holds at most 2 x 32 MiB (2A);
 *   - keeps it in a 64 MiB ring of bytes not yet sent to the network client (4A); when the ring
 *     would overflow the oldest unsent bytes are dropped (to the end of their line) and counted,
 *     and the next bytes sent to the client are preceded by "[log] N bytes lost (network)";
 *   - serves the ring to one client at a time on a Unix socket (default /run/ariel/log.sock),
 *     read on the PC as `ssh board ariel-logcat` (3A). A new client replaces the one connected
 *     (told "[log] replaced by a new client" if its socket has room, then closed): a stale ariel-logcat left behind by a
 *     dropped SSH session never holds the only place. A client starts at a whole line: if the
 *     ring's head is in the middle of one (the previous client got its start), the rest of that
 *     line is skipped. The socket is written non-blocking
 *     (MSG_DONTWAIT | MSG_NOSIGNAL, send(2)): a slow or stalled client costs ring space, never
 *     the reading of the pipe. The rule the proposal keeps: the log never holds the title.
 *
 * Nothing here waits on the client, and the file is the only blocking write (one write(2) to
 * tmpfs at a time). The pipe's read end is set O_NONBLOCK so the read loop can drain it.
 *
 * On EOF of the pipe (every write end closed: only in the tests, PID 1 keeps one) the file is
 * already written; a connected client is served what is left in the ring for up to 5 s, then the
 * program exits 0.
 *
 * Usage: ariel-logd [--fd N] [--file PATH] [--sock PATH] [--rotate BYTES] [--ring BYTES]
 *                   [--drain-ms MS]
 *   --fd N        the pipe's read end (default 0, how PID 1 starts it)
 *   --rotate 0    no rotation (only the test's control uses it)
 * The defaults are the proposal's: 32 MiB file, 64 MiB ring. Diagnostics go to stderr as lines
 * "ariel-logd: ..." (PID 1 points stderr at /run/ariel/logd.log).
 *
 * Defects built on purpose for os/logd/test_logd.sh's controls, never in the image:
 *   -DLOGD_BLOCKING_CLIENT    the client written with blocking sends (control of check c)
 *   -DLOGD_KEEP_FIRST_CLIENT  a new client refused while one is connected (control of check e)
 *   -DLOGD_NO_LINE_SKIP       a new client starts wherever the ring's head is (control of check e)
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#define BLOCK (64 * 1024)               /* one read(2) of the pipe */
#define READS_PER_TURN 16               /* at most 1 MiB read before the client gets a turn */

static const char *g_file = "/run/ariel/launcher.log";
static const char *g_sock = "/run/ariel/log.sock";
static uint64_t g_rotate = 32ull << 20;
static size_t g_cap = 64u << 20;
static int g_drain_ms = 5000;

static char g_file1[4096];
static int g_out = -1;                  /* the board's file */
static uint64_t g_size;                 /* its size */
static int g_file_err;                  /* a write error already reported (until the next success) */
static int g_open_err;                  /* an open error already reported (until the next success) */

static char *g_ring;                    /* bytes not yet sent to the client */
static size_t g_head, g_used;
static uint64_t g_lost;                 /* dropped since the last notice sent */
static char g_note[96];                 /* the "[log] N bytes lost" line being sent */
static size_t g_note_len, g_note_off;
static uint64_t g_note_lost;            /* the count the notice carries */
static int g_last_nl = 1;               /* the last byte sent to the client was '\n' */
static int g_prev = '\n';               /* the last byte that left the ring's head (sent or dropped) */
static int g_skip;                      /* a new client is waiting for the end of a split line */

static int g_client = -1;

static void diag(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void diag(const char *fmt, ...)
{
	char line[512];
	va_list ap;
	va_start(ap, fmt);
	int n = vsnprintf(line, sizeof(line) - 1, fmt, ap);
	va_end(ap);
	if (n < 0)
		return;
	if ((size_t)n > sizeof(line) - 2)
		n = (int)sizeof(line) - 2;
	line[n++] = '\n';
	if (write(2, "ariel-logd: ", 12) > 0 && write(2, line, (size_t)n) > 0) {
	}
}

static int64_t now_ms(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

/* ---------------------------------------------------------------- the board's file (2A) */

static void open_file(int trunc)
{
	g_out = open(g_file, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC | (trunc ? O_TRUNC : 0), 0644);
	struct stat st;
	g_size = g_out >= 0 && fstat(g_out, &st) == 0 ? (uint64_t)st.st_size : 0;
	if (g_out < 0 && !g_open_err)
		diag("open %s: %s (the bytes go to the network ring only, until it opens)", g_file, strerror(errno));
	if (g_out >= 0 && g_open_err)
		diag("open %s: works again", g_file);
	g_open_err = g_out < 0;         /* one line per change of state, never one per block */
}

static void rotate(void)
{
	if (g_out >= 0)
		close(g_out);
	if (rename(g_file, g_file1))
		diag("rename %s -> %s: %s", g_file, g_file1, strerror(errno));
	open_file(1);
}

static void file_write(const char *p, size_t n)
{
	while (n) {
		if (g_out < 0)
			open_file(0);   /* tried again at each block: a full tmpfs may have room later */
		if (g_out < 0)
			return;
		size_t take = n;
		int fills = 0;          /* this write takes the file to its limit: rotate after it */
		if (g_rotate) {
			if (g_size >= g_rotate) {
				rotate();
				continue;
			}
			const uint64_t room = g_rotate - g_size;
			if (take >= room) {
				/* cut after the last whole line that fits, so a line is rarely split
				 * between the two files; a line longer than the room is cut at it */
				take = (size_t)room;
				const char *nl = memrchr(p, '\n', take);
				if (nl)
					take = (size_t)(nl - p) + 1;
				fills = 1;
			}
		}
		ssize_t w = write(g_out, p, take);
		if (w < 0 && errno == EINTR)
			continue;
		if (w <= 0) {
			if (!g_file_err)
				diag("write %s: %s (bytes dropped from the file until it works again)", g_file,
				     w < 0 ? strerror(errno) : "wrote nothing");
			g_file_err = 1;
			return;         /* never retried in a loop: the pipe must keep being read */
		}
		g_file_err = 0;
		g_size += (uint64_t)w;
		p += w;
		n -= (size_t)w;
		if (fills && (size_t)w == take)
			rotate();
	}
}

/* ---------------------------------------------------------------- the network ring (4A) */

/* drop n bytes from the ring's head; the value of the last byte dropped in *last */
static void ring_drop(size_t n, int *last)
{
	if (n > g_used)
		n = g_used;
	if (!n)
		return;
	*last = (unsigned char)g_ring[(g_head + n - 1) % g_cap];
	g_prev = *last;
	g_head = (g_head + n) % g_cap;
	g_used -= n;
	g_lost += n;
}

/* drop on to the end of the current line, so the client gets whole lines after a loss */
static void ring_drop_line(void)
{
	while (g_used) {
		const size_t seg = g_cap - g_head < g_used ? g_cap - g_head : g_used;
		const char *nl = memchr(g_ring + g_head, '\n', seg);
		int last;
		if (nl) {
			ring_drop((size_t)(nl - (g_ring + g_head)) + 1, &last);
			return;
		}
		ring_drop(seg, &last);
	}
}

static void ring_put(const char *p, size_t n)
{
	int last = '\n', cut = 0;
	if (g_skip) {                   /* the rest of a line a previous client got the start of */
		const char *nl = memchr(p, '\n', n);
		if (!nl)
			return;
		n -= (size_t)(nl + 1 - p);
		p = nl + 1;
		g_skip = 0;
		g_prev = '\n';
		if (!n)
			return;
	}
	if (n > g_cap) {                /* one block larger than the ring: only its end is kept */
		ring_drop(g_used, &last);
		g_lost += n - g_cap;
		cut = p[n - g_cap - 1] != '\n';
		p += n - g_cap;
		n = g_cap;
	} else if (g_used + n > g_cap) {
		ring_drop(g_used + n - g_cap, &last);
		cut = last != '\n';
	}
	const size_t tail = (g_head + g_used) % g_cap;
	const size_t first = g_cap - tail < n ? g_cap - tail : n;
	memcpy(g_ring + tail, p, first);
	memcpy(g_ring, p + first, n - first);
	g_used += n;
	if (cut)
		ring_drop_line();
}

static void client_close(const char *why)
{
	if (g_client < 0)
		return;
	close(g_client);
	g_client = -1;
	if (g_note_off < g_note_len)
		g_lost += g_note_lost;  /* an unsent notice goes back to the count, for the next client */
	g_note_len = g_note_off = 0;
	if (why)
		diag("client closed: %s", why);
}

/* the ring to the client until it would block or is gone */
static void client_send(void)
{
#ifdef LOGD_BLOCKING_CLIENT
	const int flags = MSG_NOSIGNAL;                 /* the test's defect: a stalled client stalls the pipe */
#else
	const int flags = MSG_NOSIGNAL | MSG_DONTWAIT;
#endif
	while (g_client >= 0) {
		if (g_note_off == g_note_len && g_lost && g_used) {
			int k = snprintf(g_note, sizeof(g_note), "%s[log] %llu bytes lost (network)\n",
			                 g_last_nl ? "" : "\n", (unsigned long long)g_lost);
			g_note_len = (size_t)k;
			g_note_off = 0;
			g_note_lost = g_lost;
			g_lost = 0;
		}
		const char *p;
		size_t n;
		int note = g_note_off < g_note_len;
		if (note) {
			p = g_note + g_note_off;
			n = g_note_len - g_note_off;
		} else if (g_used) {
			p = g_ring + g_head;
			n = g_cap - g_head < g_used ? g_cap - g_head : g_used;
		} else {
			return;
		}
		ssize_t w = send(g_client, p, n, flags);
		if (w < 0 && errno == EINTR)
			continue;
		if (w < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
			return;
		if (w <= 0) {
			client_close(w < 0 ? strerror(errno) : "sent nothing");
			return;
		}
		g_last_nl = p[w - 1] == '\n';
		if (note) {
			g_note_off += (size_t)w;
		} else {
			g_prev = (unsigned char)p[w - 1];
			g_head = (g_head + (size_t)w) % g_cap;
			g_used -= (size_t)w;
		}
	}
}

/* ---------------------------------------------------------------- the socket (3A) */

static int listen_sock(void)
{
	struct sockaddr_un a = { .sun_family = AF_UNIX };
	if (strlen(g_sock) >= sizeof(a.sun_path)) {
		diag("socket path too long: %s", g_sock);
		return -1;
	}
	strcpy(a.sun_path, g_sock);
	int s = socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
	if (s < 0) {
		diag("socket: %s", strerror(errno));
		return -1;
	}
	unlink(g_sock);                 /* a previous instance's, killed before it removed it */
	/* 0600: connect(2) needs write permission on the socket file (unix(7), "Pathname socket
	 * ownership and permissions"); the image's SSH login is uid 0 (post-build.sh) */
	const mode_t um = umask(077);
	const int b = bind(s, (struct sockaddr *)&a, sizeof(a));
	umask(um);
	if (b || listen(s, 2)) {
		diag("bind/listen %s: %s (no network copy, the file still works)", g_sock, strerror(errno));
		close(s);
		return -1;
	}
	return s;
}

static void accept_one(int ls)
{
	int c = accept4(ls, NULL, NULL, SOCK_NONBLOCK | SOCK_CLOEXEC);
	if (c < 0)
		return;
	if (g_client >= 0) {
#ifdef LOGD_KEEP_FIRST_CLIENT
		close(c);               /* the test's defect: the old refusal */
		return;
#endif
		/* one client at a time (3A): the newest wins. The old one is told why (best effort,
		 * non-blocking) and closed; `ariel log` reads that line as a failure */
		const char *bye = g_last_nl ? "[log] replaced by a new client\n" : "\n[log] replaced by a new client\n";
		if (send(g_client, bye, strlen(bye), MSG_NOSIGNAL | MSG_DONTWAIT) < 0) {
		}
		client_close("replaced by a new client");
	}
#ifdef LOGD_BLOCKING_CLIENT
	fcntl(c, F_SETFL, fcntl(c, F_GETFL) & ~O_NONBLOCK);
#endif
#ifndef LOGD_NO_LINE_SKIP
	if (g_prev != '\n') {
		/* the head is inside a line whose start went to the previous client: the new one
		 * starts at the next whole line (these bytes are not counted as lost: the network
		 * copy got them, only split) */
		const uint64_t lost = g_lost;
		ring_drop_line();
		g_lost = lost;
		g_skip = g_prev != '\n';        /* the line's end not read yet: skipped as it comes */
	}
#endif
	g_client = c;
	g_last_nl = 1;
}

/* the client's side: nothing is expected from it; its end (0 or an error) closes it */
static void client_input(void)
{
	char sink[512];
	ssize_t r = recv(g_client, sink, sizeof(sink), MSG_DONTWAIT);
	if (r == 0)
		client_close(NULL);
	else if (r < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)
		client_close(strerror(errno));
}

/* ---------------------------------------------------------------- main */

static int arg_u64(const char *s, uint64_t *v)
{
	char *e;
	errno = 0;
	unsigned long long x = strtoull(s, &e, 0);
	if (errno || e == s || *e)
		return -1;
	*v = x;
	return 0;
}

int main(int argc, char **argv)
{
	int in = 0;
	for (int i = 1; i < argc; i++) {
		uint64_t v;
		const char *o = argv[i], *val = i + 1 < argc ? argv[i + 1] : NULL;
		if (!val)
			goto usage;
		if (!strcmp(o, "--fd") && !arg_u64(val, &v) && v < 1024)
			in = (int)v;
		else if (!strcmp(o, "--file"))
			g_file = val;
		else if (!strcmp(o, "--sock"))
			g_sock = val;
		else if (!strcmp(o, "--rotate") && !arg_u64(val, &v))
			g_rotate = v;
		else if (!strcmp(o, "--ring") && !arg_u64(val, &v) && v >= 4096 && v <= (1ull << 32))
			g_cap = (size_t)v;
		else if (!strcmp(o, "--drain-ms") && !arg_u64(val, &v) && v <= 600000)
			g_drain_ms = (int)v;
		else
			goto usage;
		i++;
	}
	if (snprintf(g_file1, sizeof(g_file1), "%s.1", g_file) >= (int)sizeof(g_file1))
		goto usage;
	signal(SIGPIPE, SIG_IGN);       /* belt and braces beside MSG_NOSIGNAL */
	/* malloc of this size is an mmap: pages become RAM as the ring fills, 64 MiB at most */
	g_ring = malloc(g_cap);
	if (!g_ring) {
		diag("no memory for a %zu-byte ring", g_cap);
		return 1;
	}
	fcntl(in, F_SETFL, fcntl(in, F_GETFL) | O_NONBLOCK);
	/* the file is opened at the first byte (file_write), so a boot that starts no launcher has
	 * none (the safe mode's check, os/image/qemu-test.sh); a restart appends to the last one's */
	const int ls = listen_sock();
	diag("started: fd %d, %s rotated at %llu bytes, ring %zu bytes, socket %s", in, g_file,
	     (unsigned long long)g_rotate, g_cap, ls >= 0 ? g_sock : "none");

	static char buf[BLOCK];
	int eof = 0;
	int64_t drain_until = 0;
	for (;;) {
		struct pollfd pf[3];
		nfds_t np = 0;
		int ip = -1, il = -1, ic = -1;
		if (!eof) {
			ip = (int)np;
			pf[np++] = (struct pollfd){ .fd = in, .events = POLLIN };
		}
		if (ls >= 0 && !eof) {
			il = (int)np;
			pf[np++] = (struct pollfd){ .fd = ls, .events = POLLIN };
		}
		if (g_client >= 0) {
			ic = (int)np;
			pf[np++] = (struct pollfd){ .fd = g_client,
			                            .events = (short)(POLLIN | (g_used || g_note_off < g_note_len ? POLLOUT : 0)) };
		}
		if (eof && (g_client < 0 || (!g_used && g_note_off == g_note_len) || now_ms() >= drain_until))
			break;
		int64_t left = drain_until - now_ms();
		int timeout = !eof ? -1 : left > 0 ? (int)left : 0;
		if (poll(pf, np, timeout) < 0 && errno != EINTR) {
			diag("poll: %s", strerror(errno));
			return 1;
		}
		if (ip >= 0 && pf[ip].revents) {
			for (int k = 0; k < READS_PER_TURN; k++) {
				ssize_t r = read(in, buf, sizeof(buf));
				if (r > 0) {
					file_write(buf, (size_t)r);
					ring_put(buf, (size_t)r);
					continue;
				}
				if (r == 0) {
					eof = 1;
					drain_until = now_ms() + g_drain_ms;
				} else if (errno != EAGAIN && errno != EINTR) {
					diag("read fd %d: %s", in, strerror(errno));
					eof = 1;
					drain_until = now_ms() + g_drain_ms;
				}
				break;
			}
		}
		if (il >= 0 && pf[il].revents & POLLIN)
			accept_one(ls);
		if (ic >= 0 && g_client >= 0 && pf[ic].revents & (POLLIN | POLLHUP | POLLERR))
			client_input();
		if (g_client >= 0)
			client_send();
	}
	if (ls >= 0) {
		close(ls);
		unlink(g_sock);
	}
	if (g_client >= 0 && (g_used || g_note_off < g_note_len))
		diag("pipe closed: %zu bytes not sent to the client in %d ms", g_used, g_drain_ms);
	client_close(NULL);
	if (g_out >= 0)
		close(g_out);
	diag("pipe closed: exit");
	return 0;

usage:
	diag("usage: ariel-logd [--fd N] [--file PATH] [--sock PATH] [--rotate BYTES] [--ring BYTES] "
	     "[--drain-ms MS]");
	return 2;
}

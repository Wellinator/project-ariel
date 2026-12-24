/* SPDX-License-Identifier: MIT */
/*
 * The offline test of ariel-logd (sdk/PROPOSAL-launcher-log.md), run by os/logd/test_logd.sh on
 * the build machine (no board, no image). The parent plays PID 1: it makes the pipe, raises it to
 * 1 MiB, holds the read end and starts ariel-logd on it as fd 0. A writer child writes numbered
 * lines of exactly LINE bytes ("L<12 digits> xxx...\n") as fast as it can, with SIGPIPE at its
 * default, like the launcher.
 *
 * Usage: test_logd <ariel-logd> <case>   (exit 0 the check passed, 1 it failed, 2 a test error)
 *   a          100 MiB, a 1 MiB file, a 2 MiB ring, no client: file + .1 never above 2 MiB (sampled
 *              all along and at the end), the newest line last in the file
 *   a-control  the same with --rotate 0: must fail (the file grows past the bound)
 *   b          a client connected from the start, 48 MiB (a burst written in a fraction of a
 *              second; below the ring, which 100 MiB at that speed overflows), the default 64 MiB
 *              ring: every line,
 *              in order, no "[log]" line
 *   b-control  the client starts reading 1 s late with a 256 KiB ring: must fail (lines lost)
 *   c          a client that reads nothing while 100 MiB are written (1 MiB file, 2 MiB ring):
 *              the writer ends within 8 s; then the client reads: a "[log] N bytes lost" line,
 *              the bytes received plus the bytes counted lost are exactly what was written, the
 *              last line arrives. Its control is this case run on ariel-logd built with
 *              -DLOGD_BLOCKING_CLIENT: the writer must not end within 8 s
 *   d          ariel-logd killed (SIGKILL) halfway through 64 MiB; the parent plays PID 1 while
 *              it is down: holds the read end and reads it with PID 1's own code
 *              (os/init/log_drain.h) into the file for the 1 s before the restart. The writer is
 *              not killed and is not held: it finishes the other 32 MiB within that 1 s. A new
 *              ariel-logd on the same read end then appends after PID 1's part: one more line
 *              written by the parent arrives last, and every line in the file is whole and in
 *              order (lines in ariel-logd's buffer at the kill may be missing, none repeated)
 *   d-nodrain  control: the parent holds the read end but does not read it: must fail (the
 *              writer is held past the 1 s; the new ariel-logd then lets it finish)
 *   d-control  control: the parent closes its read end before the kill: must fail (the writer
 *              dies of SIGPIPE)
 *   e          a second client replaces the first: client 1 (reading nothing, so the ring's head
 *              is left inside a line) gets the end of its stream (the "[log] replaced by a new
 *              client" line is best effort: a full socket, as here, has no room for it, so it is
 *              reported, not judged); client 2 starts at a whole line and gets every later line in order, to the
 *              last. Its controls are this case run on ariel-logd built with
 *              -DLOGD_KEEP_FIRST_CLIENT (the old refusal) and -DLOGD_NO_LINE_SKIP (client 2's
 *              first line cut): both must fail
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "../init/log_drain.h"         /* PID 1's reading of the pipe while ariel-logd is down */

#define LINE 100
#define MiB (1ull << 20)

static const char *g_bin;
static char g_dir[256], g_file[300], g_file1[304], g_sock[300], g_err[300];

static int64_t now_ms(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static void sleep_ms(int ms)
{
	struct timespec t = { ms / 1000, (long)(ms % 1000) * 1000000 };
	nanosleep(&t, NULL);
}

static void make_line(char *b, uint64_t seq)
{
	memset(b, 'x', LINE);
	int k = snprintf(b, LINE, "L%012llu ", (unsigned long long)seq);
	b[k] = ' ';
	b[LINE - 1] = '\n';
}

static pid_t start_logd(int rfd, int wfd, uint64_t rotate, uint64_t ring)
{
	char r1[32], r2[32];
	snprintf(r1, sizeof(r1), "%llu", (unsigned long long)rotate);
	snprintf(r2, sizeof(r2), "%llu", (unsigned long long)ring);
	pid_t p = fork();
	if (p == 0) {
		dup2(rfd, 0);           /* as PID 1 does: the read end on fd 0 */
		if (wfd >= 0)
			close(wfd);
		int e = open(g_err, O_WRONLY | O_CREAT | O_APPEND, 0644);
		if (e >= 0)
			dup2(e, 2);
		execl(g_bin, "ariel-logd", "--file", g_file, "--sock", g_sock, "--rotate", r1, "--ring", r2,
		      "--drain-ms", "2000", (char *)NULL);
		_exit(127);
	}
	return p;
}

static int wait_sock(void)
{
	struct stat st;
	for (int i = 0; i < 400; i++) {
		if (stat(g_sock, &st) == 0)
			return 0;
		sleep_ms(5);
	}
	return -1;
}

static int connect_client(void)
{
	struct sockaddr_un a = { .sun_family = AF_UNIX };
	if (strlen(g_sock) >= sizeof(a.sun_path))
		return -1;
	memcpy(a.sun_path, g_sock, strlen(g_sock) + 1);
	int s = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
	if (s < 0 || connect(s, (struct sockaddr *)&a, sizeof(a)))
		return -1;
	return s;
}

/* lines [0, n) to wfd; after half of them one byte on note (if >= 0), then, with go >= 0, one
 * byte read from go before the second half */
static pid_t start_writer2(int wfd, int rfd, uint64_t n, int note, int go)
{
	pid_t p = fork();
	if (p)
		return p;
	if (rfd >= 0)
		close(rfd);
	signal(SIGPIPE, SIG_DFL);
	static char buf[LINE * 64];
	uint64_t seq = 0;
	while (seq < n) {
		size_t k = 0;
		while (k < 64 && seq < n)
			make_line(buf + LINE * k++, seq++);
		for (size_t off = 0; off < k * LINE;) {
			ssize_t w = write(wfd, buf + off, k * LINE - off);
			if (w < 0 && errno == EINTR)
				continue;
			if (w <= 0)
				_exit(3);
			off += (size_t)w;
		}
		if (note >= 0 && seq >= n / 2) {
			if (write(note, "h", 1) < 0) {
			}
			close(note);
			note = -1;
			char g;
			if (go >= 0 && read(go, &g, 1) != 1)
				_exit(4);
		}
	}
	_exit(0);
}

static pid_t start_writer(int wfd, int rfd, uint64_t n, int note)
{
	return start_writer2(wfd, rfd, n, note, -1);
}

/* waits for pid up to ms; 1 and its status if it ended */
static int wait_for(pid_t pid, int ms, int *st)
{
	const int64_t end = now_ms() + ms;
	do {
		pid_t r = waitpid(pid, st, WNOHANG);
		if (r == pid)
			return 1;
		sleep_ms(2);
	} while (now_ms() < end);
	return 0;
}

static uint64_t fsize(const char *p)
{
	struct stat st;
	return stat(p, &st) ? 0 : (uint64_t)st.st_size;
}

static int last_line_is(uint64_t seq)
{
	char want[LINE], got[LINE];
	make_line(want, seq);
	int f = open(g_file, O_RDONLY);
	off_t sz = f >= 0 ? lseek(f, 0, SEEK_END) : -1;
	int ok = sz >= LINE && pread(f, got, LINE, sz - LINE) == LINE && !memcmp(want, got, LINE);
	if (f >= 0)
		close(f);
	return ok;
}

static void make_pipe(int p[2])
{
	if (pipe2(p, O_CLOEXEC)) {
		perror("pipe2");
		exit(2);
	}
	if (fcntl(p[1], F_SETPIPE_SZ, (int)MiB) < 0)
		fprintf(stderr, "  F_SETPIPE_SZ 1 MiB refused: %s (the pipe stays at its default)\n",
		        strerror(errno));
}

static int end_logd(int *wfd, pid_t logd)
{
	int st;
	if (*wfd >= 0)
		close(*wfd);
	*wfd = -1;
	if (!wait_for(logd, 10000, &st)) {
		kill(logd, SIGKILL);
		waitpid(logd, &st, 0);
		printf("  ariel-logd did not exit within 10 s of the pipe's end\n");
		return 0;
	}
	if (!WIFEXITED(st) || WEXITSTATUS(st)) {
		printf("  ariel-logd ended with status 0x%x, not exit 0\n", st);
		return 0;
	}
	return 1;
}

/* ---------------------------------------------------------------- a: the bound */

static int case_a(int control)
{
	const uint64_t rot = control ? 0 : MiB, lines = 100 * MiB / LINE;
	int p[2];
	make_pipe(p);
	pid_t logd = start_logd(p[0], p[1], rot, 2 * MiB);
	if (wait_sock())
		return printf("  no socket\n"), 2;
	pid_t w = start_writer(p[1], p[0], lines, -1);
	uint64_t max = 0;
	int st, done = 0;
	const int64_t t0 = now_ms();
	while (!done && now_ms() - t0 < 30000) {
		const uint64_t s = fsize(g_file) + fsize(g_file1);
		if (s > max)
			max = s;
		done = waitpid(w, &st, WNOHANG) == w;
	}
	if (!done)
		return printf("  the writer did not end in 30 s\n"), 1;
	int ok = end_logd(&p[1], logd);
	const uint64_t s = fsize(g_file) + fsize(g_file1);
	if (s > max)
		max = s;
	const int newest = last_line_is(lines - 1);
	printf("  %llu lines written in %lld ms; largest launcher.log + .1 seen: %llu bytes (bound %llu); "
	       "the newest line last in launcher.log: %s\n",
	       (unsigned long long)lines, (long long)(now_ms() - t0), (unsigned long long)max,
	       (unsigned long long)(2 * MiB), newest ? "yes" : "no");
	return ok && WIFEXITED(st) && !WEXITSTATUS(st) && max <= 2 * MiB && newest ? 0 : 1;
}

/* ---------------------------------------------------------------- the client's stream */

struct stream {
	char part[LINE + 256];
	size_t plen;
	int64_t next;           /* the next sequence number expected (whole lines); -1: any */
	uint64_t data, lost, lost_lines, bad, gaps, partial;
	int seen_last;
	uint64_t last;
};

static void take_line(struct stream *s, const char *l, size_t len, int partial_ok)
{
	unsigned long long n;
	if (len > 6 && !memcmp(l, "[log] ", 6)) {
		char tmp[128];
		snprintf(tmp, sizeof(tmp), "%.*s", (int)(len < 127 ? len : 127), l);
		if (sscanf(tmp, "[log] %llu bytes lost (network)", &n) == 1) {
			s->lost += n;
			s->lost_lines++;
		} else {
			s->bad++;
		}
		return;
	}
	char want[LINE];
	if (len == LINE - 1 && l[0] == 'L' && sscanf(l + 1, "%12llu", &n) == 1) {
		make_line(want, n);
		if (memcmp(want, l, LINE - 1)) {
			s->bad++;
			return;
		}
		if (s->next >= 0 && (int64_t)n != s->next)
			s->gaps++;
		if (s->next >= 0 && (int64_t)n < s->next)
			s->bad++;       /* out of order or repeated */
		s->next = (int64_t)n + 1;
		s->data += LINE;
		if (n == s->last)
			s->seen_last = 1;
		return;
	}
	/* a line cut by a loss: ariel-logd ended it with its own '\n' before the notice */
	if (partial_ok && len < LINE - 1) {
		s->data += len;
		s->partial++;
		return;
	}
	s->bad++;
}

static void feed(struct stream *s, const char *b, size_t n)
{
	for (size_t i = 0; i < n; i++) {
		if (b[i] != '\n') {
			if (s->plen < sizeof(s->part))
				s->part[s->plen] = b[i];
			s->plen++;
			continue;
		}
		/* a cut line is recognised by the notice that follows it: kept until then */
		take_line(s, s->part, s->plen < sizeof(s->part) ? s->plen : sizeof(s->part), 1);
		s->plen = 0;
	}
}

/* reads the client until the last line or ms; 1 if the last line came */
static int read_until_last(int c, struct stream *s, int ms)
{
	static char buf[256 * 1024];
	const int64_t end = now_ms() + ms;
	while (!s->seen_last && now_ms() < end) {
		struct pollfd pf = { .fd = c, .events = POLLIN };
		if (poll(&pf, 1, 100) <= 0)
			continue;
		ssize_t r = read(c, buf, sizeof(buf));
		if (r <= 0)
			break;
		feed(s, buf, (size_t)r);
	}
	return s->seen_last;
}

/* ---------------------------------------------------------------- b: every line, in order */

static int case_b(int control)
{
	const uint64_t lines = 48 * MiB / LINE;   /* below the ring: no loss is allowed whatever the client's speed */
	int p[2];
	make_pipe(p);
	pid_t logd = start_logd(p[0], p[1], 32 * MiB, control ? 256 * 1024 : 64 * MiB);
	if (wait_sock())
		return printf("  no socket\n"), 2;
	int c = connect_client();
	if (c < 0)
		return printf("  no connection: %s\n", strerror(errno)), 2;
	struct stream s = { .last = lines - 1 };
	pid_t w = start_writer(p[1], p[0], lines, -1);
	if (control)
		sleep_ms(1000);
	read_until_last(c, &s, 30000);
	int st;
	const int wend = wait_for(w, 10000, &st);
	int ok = end_logd(&p[1], logd);
	close(c);
	printf("  %llu lines written; received %llu bytes of lines, the last line: %s; gaps %llu, "
	       "malformed or out of order %llu, cut lines %llu, \"[log] lost\" lines %llu (%llu bytes)\n",
	       (unsigned long long)lines, (unsigned long long)s.data, s.seen_last ? "yes" : "no",
	       (unsigned long long)s.gaps, (unsigned long long)s.bad, (unsigned long long)s.partial,
	       (unsigned long long)s.lost_lines, (unsigned long long)s.lost);
	return ok && wend && WIFEXITED(st) && !WEXITSTATUS(st) && s.seen_last && !s.gaps && !s.bad &&
	       !s.partial && !s.lost_lines && s.data == lines * LINE ? 0 : 1;
}

/* ---------------------------------------------------------------- c: a stalled client */

static int case_c(void)
{
	const uint64_t lines = 100 * MiB / LINE;
	const int bound = 8000;
	int p[2];
	make_pipe(p);
	pid_t logd = start_logd(p[0], p[1], MiB, 2 * MiB);
	if (wait_sock())
		return printf("  no socket\n"), 2;
	int c = connect_client();
	if (c < 0)
		return printf("  no connection: %s\n", strerror(errno)), 2;
	const int64_t t0 = now_ms();
	pid_t w = start_writer(p[1], p[0], lines, -1);
	int st;
	const int in_time = wait_for(w, bound, &st);
	const int64_t took = now_ms() - t0;
	struct stream s = { .last = lines - 1 };
	read_until_last(c, &s, 20000);          /* the client resumes */
	if (!in_time)
		waitpid(w, &st, 0);
	int ok = end_logd(&p[1], logd);
	close(c);
	const uint64_t total = lines * LINE;
	printf("  the writer %s (%lld ms, bound %d ms); the client then got %llu bytes of lines and "
	       "%llu \"[log] lost\" line(s) counting %llu bytes: sum %llu of %llu written; the last line: "
	       "%s; malformed or out of order %llu\n",
	       in_time ? "ended in time" : "did NOT end in time", (long long)took, bound,
	       (unsigned long long)s.data, (unsigned long long)s.lost_lines, (unsigned long long)s.lost,
	       (unsigned long long)(s.data + s.lost), (unsigned long long)total,
	       s.seen_last ? "yes" : "no", (unsigned long long)s.bad);
	return ok && in_time && WIFEXITED(st) && !WEXITSTATUS(st) && s.lost_lines >= 1 &&
	       s.data + s.lost == total && s.seen_last && !s.bad ? 0 : 1;
}

/* ---------------------------------------------------------------- d: ariel-logd killed */

/* the file's lines in order (none repeated); one cut line allowed (*cut): ariel-logd killed
 * between writing a block that ends inside a line and the next. The last line's number in *last */
static int file_in_order(int64_t *last, uint64_t *count, int *cut)
{
	FILE *f = fopen(g_file, "r");
	if (!f)
		return 0;
	char l[4 * LINE], want[LINE];
	int64_t prev = -1;
	int ok = 1;
	*count = 0;
	*cut = 0;
	while (fgets(l, sizeof(l), f)) {
		unsigned long long n;
		if (strlen(l) != LINE || sscanf(l, "L%12llu", &n) != 1) {
			if (++*cut > 1 || strlen(l) == sizeof(l) - 1) {
				ok = 0;
				break;
			}
			continue;
		}
		make_line(want, n);
		if (memcmp(want, l, LINE) || (int64_t)n <= prev) {
			ok = 0;
			break;
		}
		prev = (int64_t)n;
		(*count)++;
	}
	fclose(f);
	*last = prev;
	return ok;
}

/* control: 0 the check, 1 nobody else holds the read end, 2 the read end held but not read */
static int case_d(int control)
{
	const uint64_t lines = 64 * MiB / LINE;
	const int down_ms = 1000;               /* PID 1 starts ariel-logd again 1 s after an end */
	int p[2], n[2];
	make_pipe(p);
	if (pipe2(n, O_CLOEXEC))
		return 2;
	/* the file never rotates here (128 MiB), so the whole stream can be read back in order */
	pid_t logd = start_logd(p[0], p[1], 128 * MiB, 2 * MiB);
	if (wait_sock())
		return printf("  no socket\n"), 2;
	pid_t w = start_writer(p[1], p[0], lines, n[1]);
	close(n[1]);
	char h;
	if (read(n[0], &h, 1) != 1)
		return printf("  the writer did not reach half way\n"), 1;
	if (control == 1) {
		close(p[0]);    /* the defect: nobody else holds the read end */
		p[0] = -1;
	}
	kill(logd, SIGKILL);
	int st;
	waitpid(logd, &st, 0);
	/* ariel-logd down: PID 1 (here the parent) reads the pipe, with PID 1's code */
	const int64_t t0 = now_ms();
	unsigned long long dropped = 0;
	if (p[0] >= 0)
		fcntl(p[0], F_SETFL, fcntl(p[0], F_GETFL) | O_NONBLOCK);
	int ended = 0;
	while (!ended && now_ms() - t0 < down_ms) {
		if (control == 0) {
			struct pollfd pf = { .fd = p[0], .events = POLLIN };
			if (poll(&pf, 1, 10) > 0)
				log_drain(p[0], g_file, g_file1, 128 * MiB, &dropped);
		} else {
			sleep_ms(10);
		}
		ended = waitpid(w, &st, WNOHANG) == w;
	}
	const int64_t took = now_ms() - t0;
	if (ended && !(WIFEXITED(st) && !WEXITSTATUS(st))) {
		printf("  the writer ended while ariel-logd was down: %s %d\n", WIFSIGNALED(st) ? "signal" : "exit",
		       WIFSIGNALED(st) ? WTERMSIG(st) : WEXITSTATUS(st));
		close(p[1]);
		return 1;
	}
	if (p[0] < 0)
		return printf("  no read end left\n"), 1;
	logd = start_logd(p[0], p[1], 128 * MiB, 2 * MiB);
	int fin = ended || wait_for(w, 15000, &st);
	/* one more line after the new ariel-logd started, by the parent itself: it must come last */
	char extra[LINE];
	make_line(extra, lines);
	if (wait_sock() || write(p[1], extra, LINE) != LINE)
		return printf("  the new ariel-logd did not start\n"), 2;
	int ok = end_logd(&p[1], logd);
	int64_t last = -1;
	uint64_t count = 0;
	int cut = 0;
	const int order = file_in_order(&last, &count, &cut);
	printf("  the writer %s while ariel-logd was down (%lld ms, bound %d ms)%s; the file: %llu whole "
	       "lines in order: %s (cut at the kill: %d), the last one written after the restart last: %s; "
	       "PID 1 dropped %llu bytes\n",
	       ended ? "ended, exit 0," : "was held", (long long)took, down_ms,
	       ended ? "" : fin ? ", ended after the restart" : ", did not end after the restart either",
	       (unsigned long long)count, order ? "yes" : "no", cut, last == (int64_t)lines ? "yes" : "no", dropped);
	return ok && ended && order && last == (int64_t)lines && !dropped ? 0 : 1;
}

/* ---------------------------------------------------------------- e: a second client replaces the first */

static int case_e(void)
{
	const uint64_t lines = 2 * MiB / LINE;  /* half before client 2, half after */
	int p[2], n[2], go[2];
	make_pipe(p);
	if (pipe2(n, O_CLOEXEC) || pipe2(go, O_CLOEXEC))
		return 2;
	pid_t logd = start_logd(p[0], p[1], 32 * MiB, 2 * MiB);
	if (wait_sock())
		return printf("  no socket\n"), 2;
	int c1 = connect_client();
	if (c1 < 0)
		return printf("  no connection 1: %s\n", strerror(errno)), 2;
	pid_t w = start_writer2(p[1], p[0], lines, n[1], go[0]);
	close(n[1]);
	close(go[0]);
	char h;
	if (read(n[0], &h, 1) != 1)
		return printf("  the writer did not reach half way\n"), 2;
	sleep_ms(200);          /* client 1's socket fills, mid-line; the rest waits in the ring */
	int c2 = connect_client();
	if (c2 < 0)
		return printf("  no connection 2: %s\n", strerror(errno)), 2;
	sleep_ms(100);
	/* client 1: what its socket held, then the replaced line and the end */
	static char buf[256 * 1024];
	char tail[128] = "";
	size_t tl = 0;
	int eof1 = 0;
	const int64_t end1 = now_ms() + 3000;
	while (!eof1 && now_ms() < end1) {
		struct pollfd pf = { .fd = c1, .events = POLLIN };
		if (poll(&pf, 1, 100) <= 0)
			continue;
		ssize_t r = read(c1, buf, sizeof(buf));
		if (r <= 0) {
			eof1 = r == 0;
			break;
		}
		for (ssize_t i = 0; i < r; i++) {
			if (tl == sizeof(tail) - 1) {
				memmove(tail, tail + 1, tl - 1);
				tl--;
			}
			tail[tl++] = buf[i];
		}
		tail[tl] = 0;
	}
	static const char bye[] = "[log] replaced by a new client\n";
	const int told = tl >= sizeof(bye) - 1 && !strcmp(tail + tl - (sizeof(bye) - 1), bye);
	if (write(go[1], "g", 1) != 1)
		return 2;
	struct stream s = { .last = lines - 1, .next = -1 };
	read_until_last(c2, &s, 5000);
	int st;
	const int wend = wait_for(w, 5000, &st);
	if (!wend) {
		kill(w, SIGKILL);
		waitpid(w, &st, 0);
	}
	int ok = end_logd(&p[1], logd);
	close(c1);
	close(c2);
	printf("  client 1: the end of its stream: %s, told it was replaced: %s; client 2: %llu bytes of "
	       "whole lines, the last line: %s, gaps %llu, cut lines %llu, malformed or out of order %llu, "
	       "\"[log] lost\" lines %llu\n",
	       eof1 ? "yes" : "no", told ? "yes" : "no", (unsigned long long)s.data, s.seen_last ? "yes" : "no",
	       (unsigned long long)s.gaps, (unsigned long long)s.partial, (unsigned long long)s.bad,
	       (unsigned long long)s.lost_lines);
	return ok && wend && eof1 && s.seen_last && !s.gaps && !s.partial && !s.bad && !s.lost_lines &&
	       s.data > 0 ? 0 : 1;
}

int main(int argc, char **argv)
{
	if (argc != 3) {
		fprintf(stderr, "usage: test_logd <ariel-logd> a|a-control|b|b-control|c|d|d-nodrain|d-control|e\n");
		return 2;
	}
	g_bin = argv[1];
	const char *t = getenv("TMPDIR");
	snprintf(g_dir, sizeof(g_dir), "%s/logd-test-XXXXXX", t && *t ? t : "/tmp");
	if (!mkdtemp(g_dir))
		return perror("mkdtemp"), 2;
	snprintf(g_file, sizeof(g_file), "%s/launcher.log", g_dir);
	snprintf(g_file1, sizeof(g_file1), "%s.1", g_file);
	snprintf(g_sock, sizeof(g_sock), "%s/log.sock", g_dir);
	snprintf(g_err, sizeof(g_err), "%s/logd.err", g_dir);
	signal(SIGPIPE, SIG_IGN);
	const char *c = argv[2];
	int r = !strcmp(c, "a") ? case_a(0) : !strcmp(c, "a-control") ? case_a(1)
	      : !strcmp(c, "b") ? case_b(0) : !strcmp(c, "b-control") ? case_b(1)
	      : !strcmp(c, "c") ? case_c()
	      : !strcmp(c, "d") ? case_d(0) : !strcmp(c, "d-control") ? case_d(1)
	      : !strcmp(c, "d-nodrain") ? case_d(2) : !strcmp(c, "e") ? case_e() : 2;
	char cmd[400];
	snprintf(cmd, sizeof(cmd), "rm -rf '%s'", g_dir);
	if (system(cmd)) {
	}
	return r;
}

// SPDX-License-Identifier: MIT
/*
 * Project Ariel - the HTTP/1.x engine of libSceHttp and libSceHttp2 (http_xfer.h;
 * sdk/PROPOSAL-http2.md 1A, step 1; moved from http.c with no change in what it does).
 *
 * Ariel's HTTP/1.1 client on libSceNet (sdk/PROPOSAL-net.md 4A, research/libSceHttp-spec.md
 * "Sending and reading"). The console's layering: the libraries take a libSceNet pool, so a
 * request goes through libSceNet's resolver and sockets (net.c), not a host HTTP library, and
 * https:// through libSceSsl's TLS (ssl.c). Which failure a console answers with which code is
 * not measured: the mappings below are Ariel's reading of the names, each one stated, and each
 * library gives its own values (struct http_codes); a failure with no mapping stops the run
 * naming it.
 *
 * And the HTTP/2 engine of libSceHttp2's version 3 requests (below, "HTTP/2"; sdk/PROPOSAL-http2.md,
 * amendment 2, 2A): nghttp2, the library AnyPS5's libSceHttp2 uses, over the same socket and TLS.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include <nghttp2/nghttp2.h>

#include "http_xfer.h"
#include "process.h"
#include "tls.h"

#define NET_RESOLVER_ENODNS           ((int)0x804101E1)   /* net.c */
#define NET_RESOLVER_ETIMEDOUT        ((int)0x804101E2)
#define NET_RESOLVER_ENOHOST          ((int)0x804101E6)
#define NET_ERROR_BASE                ((int)0x80410100)   /* net.c: base | FreeBSD errno */
#define NET_EAGAIN                    35                   /* FreeBSD errno.h */
#define NET_EINPROGRESS               36
#define NET_ECONNRESET                54

int bsd_errno(int linux_errno);                            /* kernel_file.c */

int sceNetSocket(const char *name, int family, int type, int protocol);
int sceNetSocketClose(int s);
int sceNetConnect(int s, const void *addr, uint32_t addrlen);
int64_t sceNetSend(int s, const void *buf, size_t len, int flags);
int64_t sceNetRecv(int s, void *buf, size_t len, int flags);
int sceNetResolverCreate(const char *name, int memid, int flags);
int sceNetResolverDestroy(int rid);
int sceNetResolverStartNtoa(int rid, const char *hostname, void *addr, int timeout, int retry, int flags);

static const char *const k_method[] = { "GET", "POST", "HEAD", "OPTIONS", "PUT", "DELETE", "TRACE" };

enum { CHUNK_SIZE, CHUNK_DATA, CHUNK_CRLF, CHUNK_TRAILER };

static void stop_fmt(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void stop_fmt(const char *fmt, ...)
{
	char why[400];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(why, sizeof why, fmt, ap);
	va_end(ap);
	ariel_stop(why);
}

static void out_of_memory(const struct http_codes *c)
{
	stop_fmt("%s: out of host memory\n", c->lib);
}

static void h2_close(struct http_xfer *x);   /* the HTTP/2 engine's, below */

/* code, or the run stops naming the failure when the library has no code for it (0) */
static int answer(const struct http_codes *c, const char *fn, int id, int code, const char *what)
{
	if (!code)
		stop_fmt("%s: request %d: %s (no source gives %s's answer)\n", fn, id, what, c->lib);
	return code;
}

long long http_now_ns(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (long long)t.tv_sec * 1000000000LL + t.tv_nsec;
}

struct http_xfer *http_xfer_new(const struct http_codes *codes, int id, int conn, const char *conn_url)
{
	struct http_xfer *x = calloc(1, sizeof *x);
	if (!x || pipe2(x->wake, O_CLOEXEC | O_NONBLOCK))
		stop_fmt("%s: out of host memory or descriptors\n", codes->lib);
	x->codes = codes;
	x->id = id;
	x->conn = conn;
	x->fd = -1;
	if (!(x->conn_url = strdup(conn_url)))
		out_of_memory(codes);
	return x;
}

void http_xfer_close(struct http_xfer *x)
{
	h2_close(x);                         /* the HTTP/2 session first: its GOAWAY goes over the TLS */
	ariel_tls_free(x->tls);
	x->tls = NULL;
	if (x->fd >= 0)
		sceNetSocketClose(x->fd);
	x->fd = -1;
}

void http_xfer_free(struct http_xfer *x)
{
	if (!x)
		return;
	if (x->busy)
		stop_fmt("%s: a request deleted (or its last context ended) while a call on it runs (the console's "
			 "answer is not known)\n", x->codes->lib);
	http_xfer_close(x);
	close(x->wake[0]);
	close(x->wake[1]);
	free(x->conn_url);
	free(x->head);
	free(x->h2_block);
	free(x->h2_in);
	free(x->buf);
	free(x);
}

/* an http:// or https:// URL (ports 80 and 443 by default, RFC 9110 4.2); anything else stops the
 * run naming it. User info, IPv6 literals and a port outside 1..65535 have not been seen in a
 * title. */
void http_url_parse(const struct http_codes *c, int id, const char *url, struct http_url *u)
{
	const char *p;
	u->secure = !strncasecmp(url, "https://", 8);
	if (!strncasecmp(url, "http://", 7))
		p = url + 7;
	else if (u->secure)
		p = url + 8;
	else
		stop_fmt("%s: request %d, %s: a scheme other than http:// or https:// (not seen in a title yet)\n",
			 c->send_fn, id, url);
	size_t n = strcspn(p, "/?#");
	if (memchr(p, '@', n) || (n && p[0] == '['))
		stop_fmt("%s: request %d, %s: user info or an IPv6 literal in the URL (not seen in a title yet)\n",
			 c->send_fn, id, url);
	const char *colon = memchr(p, ':', n);
	size_t hn = colon ? (size_t)(colon - p) : n;
	if (!hn || hn >= sizeof u->host)
		stop_fmt("%s: request %d, %s: no host or a host past 255 bytes\n", c->send_fn, id, url);
	memcpy(u->host, p, hn);
	u->host[hn] = 0;
	u->port = u->secure ? 443 : 80;
	if (colon) {
		unsigned long port = 0;
		const char *d = colon + 1;
		for (; d < p + n && *d >= '0' && *d <= '9' && port <= 65535; d++)
			port = port * 10 + (unsigned long)(*d - '0');
		if (d != p + n || d == colon + 1 || !port || port > 65535)
			stop_fmt("%s: request %d, %s: a port Ariel does not read (the console's answer is not known)\n",
				 c->send_fn, id, url);
		u->port = (uint16_t)port;
	}
	const char *rest = p + n;
	size_t rn = strcspn(rest, "#");          /* the fragment is not sent (RFC 9110 7.1) */
	u->target = malloc(rn + 2);
	if (!u->target)
		out_of_memory(c);
	if (rest[0] == '/')
		snprintf(u->target, rn + 2, "%.*s", (int)rn, rest);
	else
		snprintf(u->target, rn + 2, "/%.*s", (int)rn, rest);
}

/* 0 when fd is ready for ev, else the phase's timeout code or ABORTED. A wait is bounded by the
 * title's timeout for that phase, per wait (Ariel's reading: the time without progress), and by the
 * request's overall end when the library sets one (x->total_end_ns, libSceHttp2). A timeout of 0
 * stops the run: Kyty keeps it, no source says what the console does with it. */
enum { W_CONNECT, W_HANDSHAKE, W_SEND, W_RECV };
static int wait_fd(struct http_xfer *x, int fd, short ev, uint32_t us, int phase)
{
	static const char *const k_phase[] = { "connect", "TLS handshake", "send", "receive" };
	const struct http_codes *c = x->codes;
	if (!us)
		stop_fmt("%s: request %d: a %s timeout of 0 (the console's meaning is not known)\n", c->prefix, x->id,
			 k_phase[phase]);
	long long end = http_now_ns() + (long long)us * 1000;
	int total = x->total_end_ns && x->total_end_ns < end;
	if (total)
		end = x->total_end_ns;
	for (;;) {
		if (__atomic_load_n(&x->aborted, __ATOMIC_ACQUIRE))
			return c->aborted;
		long long left_ns = end - http_now_ns();
		if (left_ns <= 0) {
			int tls_send = phase == W_SEND && x->tls;
			int code = total ? c->timeout_total : phase == W_CONNECT ? c->timeout_connect :
				   phase == W_HANDSHAKE ? c->timeout_handshake : phase == W_RECV ? c->timeout_recv :
				   tls_send ? c->timeout_tls_send : c->timeout_send;
			char why[96];
			snprintf(why, sizeof why, "the %s%s time ran out", total ? "request's overall" : k_phase[phase],
				 tls_send ? " (TLS)" : "");
			return answer(c, c->prefix, x->id, code, why);
		}
		struct pollfd p[2] = { { fd, ev, 0 }, { x->wake[0], POLLIN, 0 } };
		int r = poll(p, 2, (int)((left_ns + 999999) / 1000000));
		if (r < 0 && errno != EINTR)
			stop_fmt("%s: request %d: the host's poll failed (errno %d)\n", c->prefix, x->id, errno);
		if (r > 0 && p[1].revents)
			return c->aborted;
		if (r > 0 && p[0].revents)
			return 0;
	}
}

/* the libSceNet errno of a failed sceNetSend / sceNetRecv / sceNetConnect */
static int net_errno(int64_t r)
{
	return (int)((uint32_t)r & 0xff);
}

/* a failed sceNetSend (below 0, or 0) or sceNetRecv (below 0): NETWORK, or with net_passthrough
 * libSceNet's own answer for a reset (measured, libSceHttp2) and a stop for anything else */
static int sock_fail(struct http_xfer *x, int64_t r, const char *fn, const char *call)
{
	const struct http_codes *c = x->codes;
	if (!c->net_passthrough)
		return c->network;
	if (r < 0 && net_errno(r) == NET_ECONNRESET)
		return (int)r;
	stop_fmt("%s: request %d: %s answered %#x (of the socket failures only a reset has a measured %s answer)\n",
		 fn, x->id, call, (unsigned)r, c->lib);
	return c->network;
}

/* the resolver (net.c, the board's DNS), bounded by the handle's resolve timeout and retries */
static int resolve(const struct http_codes *c, const struct http_send *s, const char *host, uint32_t *addr)
{
	int rid = sceNetResolverCreate(c->lib, s->net_pool, 0);
	int r = sceNetResolverStartNtoa(rid, host, addr, (int)s->resolve_us, s->retry, 0);
	sceNetResolverDestroy(rid);
	/* the resolver's three failures as the library's codes of the same names (libSceHttp: Kyty
	 * Errno.h:589-598, vitasdk http.h; level 6, an inference); anything else (an EINVAL for a
	 * resolve timeout below 1 s, for one) stops the run */
	switch (r) {
	case 0: return 0;
	case NET_RESOLVER_ENODNS: return answer(c, c->send_fn, s->id, c->resolver_enodns, "no DNS server answered");
	case NET_RESOLVER_ETIMEDOUT: return answer(c, c->send_fn, s->id, c->resolver_etimedout, "the lookup timed out");
	case NET_RESOLVER_ENOHOST: return answer(c, c->send_fn, s->id, c->resolver_enohost, "the host has no address");
	}
	stop_fmt("%s: request %d: the resolver answered %#x for \"%s\" (resolve timeout %u us, %d retries), a case "
		 "with no %s answer mapped\n", c->send_fn, s->id, (unsigned)r, host, s->resolve_us, s->retry, c->lib);
	return c->resolver_enodns;
}

/* a libSceNet stream socket connected to addr:port within the connect timeout. Any failure to
 * reach the server (refused, unreachable, reset) answers NETWORK: AnyPS5's libSceHttp answers
 * NETWORK for every send (Export.cpp:295-299), the name says the rest (level 3 / 6). */
static int open_socket(struct http_xfer *x, const struct http_send *s, uint32_t addr, uint16_t port)
{
	const struct http_codes *c = x->codes;
	int fd = sceNetSocket(c->lib, 2 /* AF_INET */, 1 /* SOCK_STREAM */, 0);
	if (fd < 0)
		stop_fmt("%s: request %d: sceNetSocket answered %#x\n", c->send_fn, s->id, (unsigned)fd);
	x->fd = fd;
	/* the descriptor is the host's (kernel_socket.c): the waits are the host's poll */
	if (fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK))
		stop_fmt("%s: request %d: fcntl failed (errno %d)\n", c->send_fn, s->id, errno);
	uint8_t sa[16] = { 16, 2 };                    /* FreeBSD sockaddr_in: len, family, port, addr */
	sa[2] = (uint8_t)(port >> 8);
	sa[3] = (uint8_t)port;
	memcpy(sa + 4, &addr, 4);
	int r = sceNetConnect(fd, sa, sizeof sa);
	if (r < 0 && net_errno(r) != NET_EINPROGRESS)
		return c->net_passthrough ? r : c->network;
	if (r < 0) {
		int w = wait_fd(x, fd, POLLOUT, s->connect_us, W_CONNECT);
		if (w)
			return w;
		int err = 0;
		socklen_t len = sizeof err;
		if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len))
			stop_fmt("%s: request %d: the host's getsockopt failed (errno %d)\n", c->send_fn, s->id, errno);
		/* with net_passthrough, the error sceNetConnect would have answered (libSceNet's base | the
		 * FreeBSD errno; prosper #2894 via AnyPS5's note, a refusal measured) */
		if (err)
			return c->net_passthrough ? NET_ERROR_BASE | bsd_errno(err) : c->network;
	}
	return 0;
}

/* a TLS answer below 0 as the library's, once the handshake is done: the socket failed or the
 * stream broke, HTTPS_ERROR_IO (Ariel's reading of the name, level 6) */
static int tls_error(struct http_xfer *x, long r)
{
	const struct http_codes *c = x->codes;
	if (r == ARIEL_TLS_CERT)
		return answer(c, c->prefix, x->id, c->https_cert, "a certificate check failed");
	if (r == ARIEL_TLS_HANDSHAKE)
		return answer(c, c->prefix, x->id, c->https_handshake, "the TLS handshake failed");
	return answer(c, c->prefix, x->id, c->https_io, "the TLS stream failed or closed");
}

static int send_all(struct http_xfer *x, uint32_t send_us, const void *data, size_t n)
{
	const char *p = data;
	short ev = POLLOUT;
	while (n) {
		int w = wait_fd(x, x->fd, ev, send_us, W_SEND);
		if (w)
			return w;
		ev = POLLOUT;
		if (x->tls) {
			long r = ariel_tls_write(x->tls, p, n);
			if (r == ARIEL_TLS_WANT_READ || r == ARIEL_TLS_WANT_WRITE) {
				ev = r == ARIEL_TLS_WANT_READ ? POLLIN : POLLOUT;
				continue;
			}
			if (r < 0)
				return tls_error(x, r);
			p += r;
			n -= (size_t)r;
			continue;
		}
		int64_t r = sceNetSend(x->fd, p, n, 0);
		if (r < 0 && net_errno(r) == NET_EAGAIN)
			continue;
		if (r <= 0)
			return sock_fail(x, r, x->codes->send_fn, "sceNetSend");
		p += r;
		n -= (size_t)r;
	}
	return 0;
}

/* more bytes into buf: >0 the count, 0 the server closed, <0 an error answer */
static int fill(struct http_xfer *x)
{
	if (x->lo == x->hi)
		x->lo = x->hi = 0;
	else if (x->hi == HTTP_BUF) {
		memmove(x->buf, x->buf + x->lo, x->hi - x->lo);
		x->hi -= x->lo;
		x->lo = 0;
	}
	if (x->hi == HTTP_BUF)
		stop_fmt("%s: request %d: a response line or head past %d bytes (Ariel's buffer; the console's limit "
			 "is not known)\n", x->codes->prefix, x->id, HTTP_BUF);
	for (;;) {
		/* TLS may hold a decrypted record already: it is read first, then the socket waited on for
		 * what the TLS asks (a renegotiation can ask to write) */
		if (x->tls) {
			if (__atomic_load_n(&x->aborted, __ATOMIC_ACQUIRE))
				return x->codes->aborted;
			long r = ariel_tls_read(x->tls, x->buf + x->hi, HTTP_BUF - x->hi);
			if (r >= 0) {
				x->hi += (size_t)r;
				return (int)r;
			}
			if (r != ARIEL_TLS_WANT_READ && r != ARIEL_TLS_WANT_WRITE)
				return tls_error(x, r);
			int w = wait_fd(x, x->fd, r == ARIEL_TLS_WANT_READ ? POLLIN : POLLOUT, x->recv_us, W_RECV);
			if (w)
				return w;
			continue;
		}
		int w = wait_fd(x, x->fd, POLLIN, x->recv_us, W_RECV);
		if (w)
			return w;
		int64_t r = sceNetRecv(x->fd, x->buf + x->hi, HTTP_BUF - x->hi, 0);
		if (r < 0 && net_errno(r) == NET_EAGAIN)
			continue;
		if (r < 0)
			return sock_fail(x, r, x->codes->prefix, "sceNetRecv");
		x->hi += (size_t)r;
		return (int)r;
	}
}

/* the value of the first header field called name in a head (case ignored, the blanks around it
 * dropped), copied into out; 0 when there is none */
int http_head_field(const char *head, size_t len, const char *name, char *out, size_t out_len)
{
	size_t nl = strlen(name);
	const char *end = head + len;
	const char *line = memchr(head, '\n', len);         /* the status line is not a field */
	while (line && ++line < end) {
		const char *eol = memchr(line, '\n', (size_t)(end - line));
		if (!eol)
			break;
		if ((size_t)(eol - line) > nl && !strncasecmp(line, name, nl) && line[nl] == ':') {
			const char *v = line + nl + 1, *ve = eol;
			while (v < ve && (*v == ' ' || *v == '\t'))
				v++;
			while (ve > v && (ve[-1] == '\r' || ve[-1] == ' ' || ve[-1] == '\t'))
				ve--;
			snprintf(out, out_len, "%.*s", (int)(ve - v), v);
			return 1;
		}
		line = eol;
	}
	return 0;
}

/* reads one response head into x->head; 0, or an error answer. stale: a reused connection's first
 * head, where the server closing before any byte answers HTTP_STALE (it closed the idle connection
 * while the request went out, RFC 9112 9.3.1) */
#define HTTP_STALE 1
static int read_head(struct http_xfer *x, int stale)
{
	for (;;) {
		char *at = x->hi > x->lo ? memmem(x->buf + x->lo, x->hi - x->lo, "\r\n\r\n", 4) : NULL;
		if (at) {
			size_t n = (size_t)(at + 4 - (x->buf + x->lo));
			free(x->head);
			x->head = malloc(n + 1);
			if (!x->head)
				out_of_memory(x->codes);
			memcpy(x->head, x->buf + x->lo, n);
			x->head[n] = 0;
			x->head_len = n;
			x->lo += n;
			return 0;
		}
		int r = fill(x);
		if (r < 0)
			return r;
		if (r == 0 && stale && x->hi == 0)
			return HTTP_STALE;
		if (r == 0)
			return answer(x->codes, x->codes->send_fn, x->id, x->codes->closed_head,
				      "the server closed before the end of the response head");
	}
}

/* the status and the body's framing from the head (RFC 9112 6.3) */
static void parse_head(struct http_xfer *x, int method)
{
	const char *fn = x->codes->send_fn;
	int major, minor, status;
	char sp;
	if (sscanf(x->head, "HTTP/%d.%d %3d%c", &major, &minor, &status, &sp) != 4 || major != 1 ||
	    (sp != ' ' && sp != '\r') || status < 100 || status > 999)
		stop_fmt("%s: request %d: a status line Ariel does not read: \"%.60s\" (the console's answer is not "
			 "known)\n", fn, x->id, x->head);
	x->status = status;
	x->minor = minor;
	char te[128], cl[64];
	int has_te = http_head_field(x->head, x->head_len, "Transfer-Encoding", te, sizeof te);
	int has_cl = http_head_field(x->head, x->head_len, "Content-Length", cl, sizeof cl);
	x->eof = 0;
	if (method == 2 || status == 204 || status == 304 || status < 200) {
		x->body = BODY_NONE;
		x->eof = 1;
	} else if (has_te) {
		if (strcasecmp(te, "chunked"))
			stop_fmt("%s: request %d: Transfer-Encoding \"%s\" (only chunked is read; not seen in a title "
				 "yet)\n", fn, x->id, te);
		x->body = BODY_CHUNKED;
		x->chunk = CHUNK_SIZE;
	} else if (has_cl) {
		char *e;
		errno = 0;
		unsigned long long v = strtoull(cl, &e, 10);
		if (!cl[0] || *e || errno || cl[0] == '-')
			stop_fmt("%s: request %d: Content-Length \"%s\" (Ariel reads one decimal number; the console's "
				 "answer is not known)\n", fn, x->id, cl);
		x->body = BODY_LENGTH;
		x->left = v;
		x->eof = v == 0;
	} else
		x->body = BODY_CLOSE;
}

/* the next URL of a redirect: absolute, scheme-relative or an absolute path; 0 when Ariel does
 * not follow it */
char *http_redirect_url(const struct http_codes *c, const char *from, const char *loc)
{
	char *out;
	if (!strncasecmp(loc, "http://", 7) || !strncasecmp(loc, "https://", 8))
		out = strdup(loc);
	else if (loc[0] == '/' && loc[1] == '/') {           /* the scheme of the URL it came from */
		if (asprintf(&out, "%.*s%s", (int)(strchr(from, ':') + 1 - from), from, loc) < 0)
			out = NULL;
	} else if (loc[0] == '/') {
		const char *auth = strstr(from, "://") + 3;
		size_t n = strcspn(auth, "/?#");
		if (asprintf(&out, "%.*s%s", (int)(auth + n - from), from, loc) < 0)
			out = NULL;
	} else
		return NULL;
	if (!out)
		out_of_memory(c);
	return out;
}

/* a failed handshake or verification of a library that passes libSceSsl's codes on: the code
 * when it is one the library lists, else a stop naming the failure and libSceSsl's code */
static int tls_passed(struct http_xfer *x, int id, const char *what)
{
	const struct http_codes *c = x->codes;
	int code = ariel_tls_code(x->tls);
	for (int i = 0; code && i < c->ntls_passthrough; i++)
		if (c->tls_passthrough[i] == code)
			return code;
	if (code)
		stop_fmt("%s: request %d: %s, libSceSsl's %#x (the library's answer for it is not known)\n",
			 c->send_fn, id, what, (unsigned)code);
	stop_fmt("%s: request %d: %s (the console's answer is not known)\n", c->send_fn, id, what);
	return 0;
}

/* after a handshake with the checks deferred: the title's SSL callback, when one is set, with the
 * SSL context, the bits of the checks that are on and failed, the server's chain and its argument;
 * 0 goes on, any other answer stops the run (the console's code for a refusal is not known: AnyPS5
 * 5e58891 docs/dev/debt/libSceHttp2.md, "libSceHttp2 SSL callbacks"). Without one, a failed check
 * answers libSceSsl's code for it (tls_passed). */
static int tls_verified(struct http_xfer *x, const struct http_send *s)
{
	uint32_t failed = ariel_tls_failed(x->tls);
	if (s->ssl_cb) {
		void *certs[16];
		int n = ariel_tls_peer_chain(x->tls, certs, 16);
		int d = s->ssl_cb(s->ssl_context, failed, certs, n, s->ssl_arg);
		printf("[http] request %d: the SSL callback (failed checks %#x, %d certificates) answered %d\n", s->id,
		       failed, n, d);
		if (d)
			stop_fmt("%s: request %d: the title's SSL callback refused the server (answer %d, failed checks "
				 "%#x; the console's code for a refusal is not known)\n", x->codes->send_fn, s->id, d, failed);
		return 0;
	}
	if (!failed)
		return 0;
	printf("[http] request %d: certificate checks failed %#x\n", s->id, failed);
	return tls_passed(x, s->id, "a certificate check failed");
}

/* after the handshake and its checks, the protocol the server selected by ALPN (libSceHttp2: s->alpn):
 * a version 3 request offered "h2" and must get it; versions 1 and 2 offered "http/1.1" and take
 * that or no selection (AnyPS5 6c1efc7 Transport.cpp:557, :568-570, rank 6). Anything else stops the
 * run: AnyPS5 throws ("server negotiated an unsupported protocol"), its note lists the negotiation
 * fallback as not done, and no source gives the console's code. A server that refuses the offer with
 * a fatal alert (RFC 7301 3.2, no_application_protocol) has failed the handshake before this, with
 * libSceSsl's code for a server's alert. */
static void alpn_selected(struct http_xfer *x, const struct http_send *s)
{
	const char *got = ariel_tls_alpn(x->tls);
	int ok = s->version == 3 ? got && !strcmp(got, "h2") : !got || !strcmp(got, "http/1.1");
	if (!ok)
		stop_fmt("%s: request %d: the server selected %s%s by ALPN for an HTTP version %d request, which "
			 "offered \"%s\" (the console's answer is not known)\n", x->codes->send_fn, s->id,
			 got ? "protocol " : "no protocol", got ? got : "", s->version, s->version == 3 ? "h2" : "http/1.1");
	printf("[http] request %d: ALPN %s\n", s->id, got ? got : "not selected");
}

/* the TLS handshake of an https:// exchange over the connected socket, bounded by the connect
 * timeout (as AnyPS5's libSceHttp2 bounds its handshake, Transport.cpp:563-568). The handle's
 * sslFlags (research/libSceHttp-spec.md, "https://"): SERVER_VERIFY 0x1 must be on (off is not
 * seen in a title; the console's meaning is not measured); CN_CHECK 0x4, NOT_AFTER_CHECK 0x8,
 * NOT_BEFORE_CHECK 0x10 and KNOWN_CA_CHECK 0x20 select the checks (ssl.c); CLIENT_VERIFY 0x2 has
 * nothing to send, as no client certificate is loaded; 0x80, in the default 0xA7 (Kyty) and named
 * by no source, is not read. Any other bit stops the run. Answers (level 6, readings of the
 * names): a check failed HTTPS_ERROR_CERT, another handshake failure HTTPS_ERROR_HANDSHAKE, the
 * socket failed or closed in it HTTPS_ERROR_IO. A library with tls_passthrough (libSceHttp2)
 * instead reads the checks after the handshake and answers libSceSsl's own codes (tls_verified,
 * tls_passed), and offers ALPN (alpn_selected). */
static int tls_start(struct http_xfer *x, const struct http_send *s, const struct http_url *u)
{
	const struct http_codes *c = x->codes;
	uint32_t f = s->ssl_flags;
	if (!(f & 0x1) || (f & ~0xBFu))
		stop_fmt("%s: request %d: https:// with sslFlags %#x (SERVER_VERIFY 0x1 off, or a bit outside 0x3f "
			 "and 0x80: not seen in a title yet)\n", c->send_fn, s->id, f);
	x->tls = ariel_tls_new(s->ssl_context, x->fd, u->host, f, c->ntls_passthrough > 0);
	if (s->alpn)
		ariel_tls_set_alpn(x->tls, s->version == 3 ? "h2" : "http/1.1");
	for (;;) {
		int r = ariel_tls_handshake(x->tls);
		if (!r) {
			if (c->ntls_passthrough && (r = tls_verified(x, s)))
				return r;
			if (s->alpn)
				alpn_selected(x, s);
			return 0;
		}
		if (r == ARIEL_TLS_WANT_READ || r == ARIEL_TLS_WANT_WRITE) {
			int w = wait_fd(x, x->fd, r == ARIEL_TLS_WANT_READ ? POLLIN : POLLOUT, s->connect_us, W_HANDSHAKE);
			if (w)
				return w;
			continue;
		}
		if (r == ARIEL_TLS_CERT)
			printf("[http] request %d: certificate checks failed %#x\n", s->id, ariel_tls_failed(x->tls));
		if (c->ntls_passthrough)
			return tls_passed(x, s->id, "the TLS handshake failed");
		return tls_error(x, r);
	}
}

/* a "close" token in a Connection field's value (RFC 9110 7.6.1: a comma-separated list) */
static int close_token(const char *v)
{
	for (const char *t = v; *t;) {
		t += strspn(t, " \t,");
		size_t n = strcspn(t, " \t,");
		if (n == 5 && !strncasecmp(t, "close", 5))
			return 1;
		t += n;
	}
	return 0;
}

/*
 * ---- HTTP/2 (research/clean-room/http2-engine.md; sdk/PROPOSAL-http2.md amendment 2, 2A) ----
 * A libSceHttp2 version 3 request over https://: one request, one stream, one connection, spoken by
 * nghttp2 (MIT) through its memory interface, so that every byte still goes through libSceSsl's TLS
 * and libSceNet's socket with this file's waits. The response is left in the state the HTTP/1.x
 * engine leaves (status, head, body through http_read_body).
 *
 * The body the server sends is held in buf[lo..hi). The library does not open the receive windows
 * by itself: they are opened as the title takes bytes (nghttp2_session_consume), so the unread body
 * never passes the initial window of 65535 bytes (RFC 9113 6.9.2; the spec's D9), which buf holds.
 *
 * HTTP2_ENGINE_MUTATION (test builds only, system/Makefile): 0 in every real build. 1 keeps the
 * fields of an informational (1xx) block in the head, 2 never opens the receive windows again,
 * 3 cuts the title's host at 299 bytes in :authority; system/test_http2.c's HTTP/2 checks
 * (`test_http2 h2`) must fail against each.
 */
#ifndef HTTP2_ENGINE_MUTATION
#define HTTP2_ENGINE_MUTATION 0
#endif

#define H2_IN 16384                /* one TLS read handed to the session */

enum {
	H2_HEAD = 1,               /* the final header block is in (x->head, x->status) */
	H2_END = 2,                /* the server ended the response's stream */
	H2_SENT = 4,               /* the request's stream is ended on our side: the receive phase */
	H2_LENT = 8,               /* the title's body may be framed (the send call runs) */
	H2_GONE = 16,              /* the connection cannot take a GOAWAY of ours any more */
	H2_CLOSING = 32,           /* h2_close runs */
};

enum { H2_UNTIL_HEAD, H2_UNTIL_DATA };

static void h2_close(struct http_xfer *x);

/* the run stops naming the request, the call it is in and what went wrong; the callbacks then
 * answer the library's failure */
static int h2_stop(struct http_xfer *x, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static int h2_stop(struct http_xfer *x, const char *fmt, ...)
{
	char what[300];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(what, sizeof what, fmt, ap);
	va_end(ap);
	if (x->h2_state & H2_CLOSING)
		return 0;              /* what the session reports while it is being ended is not the title's */
	const char *fn = x->h2_state & H2_HEAD ? x->codes->read_fn : x->codes->send_fn;
	stop_fmt("%s: request %d over HTTP/2: %s (the console's answer is not known)\n", fn, x->id, what);
	return NGHTTP2_ERR_CALLBACK_FAILURE;
}

static int h2_library_failed(struct http_xfer *x, int code, const char *doing)
{
	if (code == NGHTTP2_ERR_NOMEM)
		out_of_memory(x->codes);
	return h2_stop(x, "nghttp2 failed %s: %s", doing, nghttp2_strerror(code));
}

static int h2_ours(const struct http_xfer *x, const nghttp2_frame *f)
{
	return f->hd.stream_id == x->h2_stream;
}

static int h2_begin_headers(nghttp2_session *s, const nghttp2_frame *f, void *arg)
{
	struct http_xfer *x = arg;
	(void)s;
	if (f->hd.type != NGHTTP2_HEADERS || !h2_ours(x, f))
		return 0;
	if (x->h2_state & H2_HEAD)
		return h2_stop(x, "a header block after the final one (response trailers)");
	if (HTTP2_ENGINE_MUTATION != 1)
		x->h2_block_len = 0;
	x->h2_block_status = 0;
	return 0;
}

static int h2_header(nghttp2_session *s, const nghttp2_frame *f, const uint8_t *name, size_t nl, const uint8_t *value,
		     size_t vl, uint8_t flags, void *arg)
{
	struct http_xfer *x = arg;
	(void)s;
	(void)flags;
	if (f->hd.type != NGHTTP2_HEADERS || !h2_ours(x, f))
		return 0;
	if (nl == 7 && !memcmp(name, ":status", 7)) {
		if (vl != 3 || value[0] < '1' || value[0] > '9' || value[1] < '0' || value[1] > '9' ||
		    value[2] < '0' || value[2] > '9')
			return h2_stop(x, ":status \"%.*s\" is not three digits", (int)(vl < 20 ? vl : 20), (const char *)value);
		x->h2_block_status = (value[0] - '0') * 100 + (value[1] - '0') * 10 + (value[2] - '0');
		return 0;
	}
	if (nl && name[0] == ':')
		return 0;              /* no other pseudo-header field is a line of the head */
	size_t need = x->h2_block_len + nl + vl + 4;
	if (need > HTTP_BUF)
		return h2_stop(x, "a response header block past %d bytes (Ariel's limit)", HTTP_BUF);
	if (need > x->h2_block_cap) {
		size_t cap = x->h2_block_cap ? x->h2_block_cap : 1024;
		while (cap < need)
			cap *= 2;
		char *grown = realloc(x->h2_block, cap);
		if (!grown)
			out_of_memory(x->codes);
		x->h2_block = grown;
		x->h2_block_cap = cap;
	}
	char *o = x->h2_block + x->h2_block_len;
	memcpy(o, name, nl);
	memcpy(o + nl, ": ", 2);
	memcpy(o + nl + 2, value, vl);
	memcpy(o + nl + 2 + vl, "\r\n", 2);
	x->h2_block_len += nl + vl + 4;
	return 0;
}

/* the final header block as the head's lines: the console's status line, a line per field, the
 * empty line (research/clean-room/http2-engine.md 3) */
static int h2_final_block(struct http_xfer *x)
{
	char line[40];
	int ln = snprintf(line, sizeof line, "HTTP/2.0 %d HTTP2 NO PHRASE\r\n", x->h2_block_status);
	size_t n = (size_t)ln + x->h2_block_len + 2;
	if (n > HTTP_BUF)
		return h2_stop(x, "a response head past %d bytes (Ariel's limit)", HTTP_BUF);
	char *head = malloc(n + 1);
	if (!head)
		out_of_memory(x->codes);
	memcpy(head, line, (size_t)ln);
	if (x->h2_block_len)
		memcpy(head + ln, x->h2_block, x->h2_block_len);
	memcpy(head + ln + x->h2_block_len, "\r\n", 3);
	free(x->head);
	x->head = head;
	x->head_len = n;
	x->status = x->h2_block_status;
	x->h2_state |= H2_HEAD;
	return 0;
}

static int h2_frame_recv(nghttp2_session *s, const nghttp2_frame *f, void *arg)
{
	struct http_xfer *x = arg;
	(void)s;
	int ends = (f->hd.flags & NGHTTP2_FLAG_END_STREAM) != 0;
	switch (f->hd.type) {
	case NGHTTP2_HEADERS:
		if (!h2_ours(x, f))
			return 0;
		if (!x->h2_block_status)
			return h2_stop(x, "a response header block without :status");
		if (x->h2_block_status < 200) {
			if (ends)
				return h2_stop(x, "the stream ended before a final header block");
			if (HTTP2_ENGINE_MUTATION != 1)
				x->h2_block_len = 0;   /* an informational block is not the response (RFC 9110 15.2) */
			return 0;
		}
		if (h2_final_block(x))
			return NGHTTP2_ERR_CALLBACK_FAILURE;
		break;
	case NGHTTP2_DATA:
		if (!h2_ours(x, f))
			return 0;
		break;
	case NGHTTP2_GOAWAY:
		x->h2_state |= H2_GONE;
		if (f->goaway.error_code != NGHTTP2_NO_ERROR)
			return h2_stop(x, "the server sent GOAWAY with %s", nghttp2_http2_strerror(f->goaway.error_code));
		if (f->goaway.last_stream_id < x->h2_stream)
			return h2_stop(x, "the server's GOAWAY leaves the request's stream %d out (last stream %d)",
				       x->h2_stream, f->goaway.last_stream_id);
		return 0;
	case NGHTTP2_RST_STREAM:
		if (h2_ours(x, f))
			return h2_stop(x, "the server reset the stream (%s)", nghttp2_http2_strerror(f->rst_stream.error_code));
		return 0;
	default:
		return 0;
	}
	if (ends)
		x->h2_state |= H2_END;
	return 0;
}

static int h2_data(nghttp2_session *s, uint8_t flags, int32_t stream, const uint8_t *data, size_t len, void *arg)
{
	struct http_xfer *x = arg;
	(void)s;
	(void)flags;
	if (stream != x->h2_stream)
		return 0;
	if (x->hi + len > HTTP_BUF && x->lo) {
		memmove(x->buf, x->buf + x->lo, x->hi - x->lo);
		x->hi -= x->lo;
		x->lo = 0;
	}
	if (x->hi + len > HTTP_BUF)
		return h2_stop(x, "the server sent more unread body than the receive window allows");
	memcpy(x->buf + x->hi, data, len);
	x->hi += len;
	return 0;
}

static int h2_stream_close(nghttp2_session *s, int32_t stream, uint32_t error_code, void *arg)
{
	struct http_xfer *x = arg;
	(void)s;
	if (stream != x->h2_stream)
		return 0;
	if (error_code != NGHTTP2_NO_ERROR)
		return h2_stop(x, "the stream was reset (%s)", nghttp2_http2_strerror(error_code));
	if (!(x->h2_state & H2_END))
		return h2_stop(x, "the stream closed before the end of the response");
	return 0;
}

static int h2_invalid_frame(nghttp2_session *s, const nghttp2_frame *f, int code, void *arg)
{
	(void)s;
	(void)f;
	return h2_stop(arg, "a frame nghttp2 refused: %s", nghttp2_strerror(code));
}

static int h2_not_sent(nghttp2_session *s, const nghttp2_frame *f, int code, void *arg)
{
	(void)s;
	(void)f;
	return h2_stop(arg, "a frame nghttp2 could not send: %s", nghttp2_strerror(code));
}

static int h2_frame_sent(nghttp2_session *s, const nghttp2_frame *f, void *arg)
{
	struct http_xfer *x = arg;
	(void)s;
	if (h2_ours(x, f) && (f->hd.type == NGHTTP2_HEADERS || f->hd.type == NGHTTP2_DATA) &&
	    (f->hd.flags & NGHTTP2_FLAG_END_STREAM))
		x->h2_state |= H2_SENT;
	return 0;
}

/* the request body as DATA frames, within the windows the server gives; none after the send call
 * returns (the title's buffer is only lent for it; the spec's D8) */
static nghttp2_ssize h2_body_out(nghttp2_session *s, int32_t stream, uint8_t *buf, size_t length, uint32_t *flags,
				 nghttp2_data_source *source, void *arg)
{
	struct http_xfer *x = arg;
	(void)s;
	(void)stream;
	(void)source;
	if (!(x->h2_state & H2_LENT))
		return NGHTTP2_ERR_DEFERRED;
	size_t n = length < x->h2_out_left ? length : x->h2_out_left;
	memcpy(buf, x->h2_out, n);
	x->h2_out += n;
	x->h2_out_left -= n;
	if (!x->h2_out_left)
		*flags |= NGHTTP2_DATA_FLAG_EOF;
	return (nghttp2_ssize)n;
}

/* what the session has to send, written out */
static int h2_flush(struct http_xfer *x)
{
	for (;;) {
		const uint8_t *p;
		nghttp2_ssize n = nghttp2_session_mem_send2(x->h2, &p);
		if (n < 0)
			return h2_library_failed(x, (int)n, "framing what goes out");
		if (!n)
			return 0;
		int r = send_all(x, x->h2_send_us, p, (size_t)n);
		if (r) {
			x->h2_state |= H2_GONE;
			return r;
		}
	}
}

static int h2_ready(const struct http_xfer *x, int until)
{
	if (until == H2_UNTIL_HEAD)
		return (x->h2_state & H2_HEAD) != 0;
	return x->lo < x->hi || (x->h2_state & H2_END);
}

/* the session driven until the head is in, or until body bytes or the stream's end are: 0, or an
 * error answer. While the request is not all sent a wait is in the send phase, bounded by the send
 * time; then in the receive phase (both also by the overall time, wait_fd). */
static int h2_drive(struct http_xfer *x, int until)
{
	for (;;) {
		if (__atomic_load_n(&x->aborted, __ATOMIC_ACQUIRE))
			return x->codes->aborted;
		int r = h2_flush(x);
		if (r)
			return r;
		if (h2_ready(x, until))
			return 0;
		if (!nghttp2_session_want_read(x->h2) && !nghttp2_session_want_write(x->h2))
			return h2_stop(x, "the session ended before the response did");
		long got = ariel_tls_read(x->tls, x->h2_in, H2_IN);
		if (got > 0) {
			nghttp2_ssize used = nghttp2_session_mem_recv2(x->h2, x->h2_in, (size_t)got);
			if (used < 0)
				return h2_library_failed(x, (int)used, "reading the server's frames");
			continue;
		}
		if (got == 0) {
			x->h2_state |= H2_GONE;
			return h2_stop(x, "the server closed the connection before the end of the response");
		}
		if (got != ARIEL_TLS_WANT_READ && got != ARIEL_TLS_WANT_WRITE) {
			x->h2_state |= H2_GONE;
			return tls_error(x, got);
		}
		int sending = (x->h2_state & (H2_SENT | H2_LENT)) == H2_LENT;
		r = wait_fd(x, x->fd, got == ARIEL_TLS_WANT_READ ? POLLIN : POLLOUT, sending ? x->h2_send_us : x->recv_us,
			    sending ? W_SEND : W_RECV);
		if (r)
			return r;
	}
}

static nghttp2_nv h2_field(const char *name, const char *value)
{
	return (nghttp2_nv){ (uint8_t *)(uintptr_t)name, (uint8_t *)(uintptr_t)value, strlen(name), strlen(value),
			     NGHTTP2_NV_FLAG_NONE };
}

/* one request over the connected, handshaken x->tls (ALPN "h2"); 0 with the head in, or an error
 * answer */
static int h2_exchange(struct http_xfer *x, const struct http_send *s, const struct http_url *u, int method,
		       const void *post, size_t size)
{
	const struct http_codes *c = x->codes;
	const char *host_field = NULL;
	int own_ua = 0;
	for (int i = 0; i < s->nheaders; i++) {
		if (!strcasecmp(s->headers[i].name, "host"))
			host_field = s->headers[i].value;      /* the last one */
		own_ua |= !strcasecmp(s->headers[i].name, "user-agent");
	}
	/* :authority is the title's host as given, whatever its length; without one the URL's (at most 255
	 * bytes, struct http_url), with the port when it is not 443 */
	char url_host[300], length[24];
	const char *authority = url_host;
	if (host_field && HTTP2_ENGINE_MUTATION != 3)
		authority = host_field;
	else if (host_field)
		snprintf(url_host, sizeof url_host, "%s", host_field);
	else if (u->port == 443)
		snprintf(url_host, sizeof url_host, "%s", u->host);
	else
		snprintf(url_host, sizeof url_host, "%s:%u", u->host, u->port);

	/* pseudo-header fields first (RFC 9113 8.3.1), the user agent, the title's fields but host, the
	 * length after them */
	nghttp2_nv *nv = malloc(sizeof *nv * (size_t)(s->nheaders + 6));
	if (!nv)
		out_of_memory(c);
	size_t n = 0;
	nv[n++] = h2_field(":method", k_method[method]);
	nv[n++] = h2_field(":scheme", "https");
	nv[n++] = h2_field(":authority", authority);
	nv[n++] = h2_field(":path", u->target);
	if (!own_ua && s->user_agent[0])
		nv[n++] = h2_field("user-agent", s->user_agent);
	for (int i = 0; i < s->nheaders; i++)
		if (strcasecmp(s->headers[i].name, "host"))
			nv[n++] = h2_field(s->headers[i].name, s->headers[i].value);
	if (!s->no_length && (size || method == 1 || method == 4)) {
		snprintf(length, sizeof length, "%zu", size);
		nv[n++] = h2_field("content-length", length);
	}

	if (!x->h2_in && !(x->h2_in = malloc(H2_IN)))
		out_of_memory(c);
	x->lo = x->hi = 0;
	x->eof = 0;
	x->h2_state = 0;
	x->h2_block_len = 0;
	x->h2_block_status = 0;
	x->h2_error = 0;
	x->h2_send_us = s->send_us;

	nghttp2_session_callbacks *cb;
	nghttp2_option *opt;
	if (nghttp2_session_callbacks_new(&cb) || nghttp2_option_new(&opt))
		out_of_memory(c);
	nghttp2_session_callbacks_set_on_begin_headers_callback(cb, h2_begin_headers);
	nghttp2_session_callbacks_set_on_header_callback(cb, h2_header);
	nghttp2_session_callbacks_set_on_frame_recv_callback(cb, h2_frame_recv);
	nghttp2_session_callbacks_set_on_data_chunk_recv_callback(cb, h2_data);
	nghttp2_session_callbacks_set_on_stream_close_callback(cb, h2_stream_close);
	nghttp2_session_callbacks_set_on_invalid_frame_recv_callback(cb, h2_invalid_frame);
	nghttp2_session_callbacks_set_on_frame_not_send_callback(cb, h2_not_sent);
	nghttp2_session_callbacks_set_on_frame_send_callback(cb, h2_frame_sent);
	nghttp2_option_set_no_auto_window_update(opt, 1);
	int rv = nghttp2_session_client_new2(&x->h2, cb, x, opt);
	nghttp2_session_callbacks_del(cb);
	nghttp2_option_del(opt);
	if (rv)
		h2_library_failed(x, rv, "making the session");

	/* no server push: the library has no call that could take a pushed response (RFC 9113 8.4) */
	nghttp2_settings_entry push_off = { NGHTTP2_SETTINGS_ENABLE_PUSH, 0 };
	rv = nghttp2_submit_settings(x->h2, NGHTTP2_FLAG_NONE, &push_off, 1);
	if (rv)
		h2_library_failed(x, rv, "queueing SETTINGS");
	x->h2_out = post;
	x->h2_out_left = size;
	x->h2_state |= H2_LENT;
	nghttp2_data_provider2 body = { .read_callback = h2_body_out };
	int32_t stream = nghttp2_submit_request2(x->h2, NULL, nv, n, size ? &body : NULL, NULL);
	free(nv);
	if (stream < 0)
		h2_library_failed(x, stream, "queueing the request");
	x->h2_stream = stream;
	printf("[http] request %d: %s https://%s:%u%s over HTTP/2 (stream %d)\n", s->id, k_method[method], u->host, u->port,
	       u->target, stream);

	int r = h2_drive(x, H2_UNTIL_HEAD);
	x->h2_state &= ~(unsigned)H2_LENT;
	x->h2_out = NULL;
	x->h2_out_left = 0;
	if (r)
		return r;
	x->body = BODY_H2;
	x->minor = 0;
	x->left = 0;
	x->eof = (x->h2_state & H2_END) && x->lo == x->hi;
	return 0;
}

/* the next body bytes, as the HTTP/1.x reader answers: >0 the count, 0 the end, or an error answer */
static int h2_read(struct http_xfer *x, char *data, size_t size)
{
	if (x->h2_error) {
		int e = x->h2_error;
		x->h2_error = 0;
		return e;
	}
	if (!x->h2)
		stop_fmt("%s: request %d: an HTTP/2 body read after its connection was closed\n", x->codes->read_fn, x->id);
	if (x->lo == x->hi && !(x->h2_state & H2_END)) {
		int r = h2_drive(x, H2_UNTIL_DATA);
		if (r)
			return r;
	}
	if (x->lo == x->hi) {
		x->eof = 1;
		return 0;
	}
	size_t n = x->hi - x->lo;
	if (n > size)
		n = size;
	memcpy(data, x->buf + x->lo, n);
	x->lo += n;
	if (x->lo == x->hi && (x->h2_state & H2_END)) {
		x->eof = 1;
		return (int)n;
	}
	/* the bytes taken open the windows again (RFC 9113 6.9); the WINDOW_UPDATE goes out now, a
	 * failure to write it is the next call's answer */
	if (HTTP2_ENGINE_MUTATION != 2) {
		int rv = nghttp2_session_consume(x->h2, x->h2_stream, n);
		if (rv == NGHTTP2_ERR_NOMEM)
			out_of_memory(x->codes);
	}
	if (nghttp2_session_want_write(x->h2)) {
		int r = h2_flush(x);
		if (r)
			x->h2_error = r;
	}
	return (int)n;
}

/* the session's end: a GOAWAY with NO_ERROR when the connection can still take it (RFC 9113 6.8;
 * the spec's D7), written once without waiting (only the server sees it), then the session freed;
 * the TLS and the socket are closed by the caller */
static void h2_close(struct http_xfer *x)
{
	if (!x->h2)
		return;
	x->h2_state |= H2_CLOSING;
	if (x->tls && !(x->h2_state & H2_GONE) && !__atomic_load_n(&x->aborted, __ATOMIC_ACQUIRE) &&
	    !nghttp2_session_terminate_session(x->h2, NGHTTP2_NO_ERROR)) {
		const uint8_t *p;
		nghttp2_ssize n;
		while ((n = nghttp2_session_mem_send2(x->h2, &p)) > 0)
			if (ariel_tls_write(x->tls, p, (size_t)n) != (long)n)
				break;
	}
	nghttp2_session_del(x->h2);
	x->h2 = NULL;
}

/* one exchange: 0 with the head read, or an error answer. The connection is the one the request
 * took from its connection handle (x->fd already set, keep-alive) or a new one. A kept connection
 * that turns out closed is replaced (research/libSceHttp-spec.md, "Keep-alive"). x->buf must hold
 * HTTP_BUF bytes. */
int http_exchange(struct http_xfer *x, const struct http_send *s, const char *url, int method, const void *post,
		  size_t size)
{
	const struct http_codes *c = x->codes;
	struct http_url u;
	http_url_parse(c, s->id, url, &u);
	int reused = x->fd >= 0, r;
	x->persist = 0;
	/* HTTP/2 is spoken over https:// only (the library sends a version 3 request to http:// as
	 * version 2), one connection per request */
	if (s->version == 3 && (!u.secure || reused || !s->alpn))
		stop_fmt("%s: request %d: HTTP/2 asked of the engine over http://, on a kept connection or without "
			 "ALPN\n", c->send_fn, s->id);
	if (reused) {
		/* an idle connection with something to read was closed (or written to) by the server
		 * while it waited: not used (RFC 9112 9.3.1, 9.6) */
		struct pollfd pf = { x->fd, POLLIN, 0 };
		if (poll(&pf, 1, 0) != 0) {
			printf("[http] request %d: connection %d's kept connection was closed by the server\n", s->id,
			       x->conn);
			http_xfer_close(x);
			reused = 0;
		} else
			printf("[http] request %d: connection %d's kept connection reused\n", s->id, x->conn);
	}
again:
	if (!reused) {
		uint32_t addr = 0;
		r = __atomic_load_n(&x->aborted, __ATOMIC_ACQUIRE) ? c->aborted : resolve(c, s, u.host, &addr);
		if (!r)
			r = open_socket(x, s, addr, u.port);
		if (!r && u.secure)
			r = tls_start(x, s, &u);
		if (r) {
			free(u.target);
			return r;
		}
	}
	if (s->version == 3) {                /* HTTP/2 from here (below, "HTTP/2") */
		r = h2_exchange(x, s, &u, method, post, size);
		free(u.target);
		return r;
	}
	/* the request: line, Host, User-Agent, the title's fields, Content-Length, Connection. A field
	 * the title set itself replaces Ariel's of that name. */
	size_t cap = 1024 + strlen(u.target) + strlen(s->user_agent);
	for (int i = 0; i < s->nheaders; i++)
		cap += strlen(s->headers[i].name) + strlen(s->headers[i].value) + 4;
	char *req = malloc(cap), *p = req;
	if (!req)
		out_of_memory(c);
	int own_host = 0, own_ua = 0, own_cl = 0, own_conn = 0, own_close = 0;
	for (int i = 0; i < s->nheaders; i++) {
		own_host |= !strcasecmp(s->headers[i].name, "Host");
		own_ua |= !strcasecmp(s->headers[i].name, "User-Agent");
		own_cl |= !strcasecmp(s->headers[i].name, "Content-Length");
		int cn = !strcasecmp(s->headers[i].name, "Connection");
		own_conn |= cn;
		own_close |= cn && close_token(s->headers[i].value);
	}
	p += sprintf(p, "%s %s HTTP/1.%d\r\n", k_method[method], u.target, s->version == 2);
	if (!own_host)
		p += u.port == (u.secure ? 443 : 80) ? sprintf(p, "Host: %s\r\n", u.host)
						      : sprintf(p, "Host: %s:%u\r\n", u.host, u.port);
	if (!own_ua)
		p += sprintf(p, "User-Agent: %s\r\n", s->user_agent);
	for (int i = 0; i < s->nheaders; i++)
		p += sprintf(p, "%s: %s\r\n", s->headers[i].name, s->headers[i].value);
	int chunked = s->no_length && size;
	if (!own_cl && !s->no_length && (size || method == 1 || method == 4))
		p += sprintf(p, "Content-Length: %zu\r\n", size);
	if (chunked)
		p += sprintf(p, "Transfer-Encoding: chunked\r\n");
	if (!own_conn && !s->keep_alive)
		p += sprintf(p, "Connection: close\r\n");
	p += sprintf(p, "\r\n");
	printf("[http] request %d: %s %s://%s:%u%s\n", s->id, k_method[method], u.secure ? "https" : "http",
	       u.host, u.port, u.target);
	r = send_all(x, s->send_us, req, (size_t)(p - req));
	free(req);
	if (!r && chunked) {                     /* the body as one chunk, then the last (RFC 9112 7.1) */
		char size_line[32];
		int n = snprintf(size_line, sizeof size_line, "%zx\r\n", size);
		r = send_all(x, s->send_us, size_line, (size_t)n);
		if (!r)
			r = send_all(x, s->send_us, post, size);
		if (!r)
			r = send_all(x, s->send_us, "\r\n0\r\n\r\n", 7);
	} else if (!r && size)
		r = send_all(x, s->send_us, post, size);
	x->lo = x->hi = 0;
	/* a 1xx answer is followed by the real one (RFC 9110 15.2); 101 switches protocols */
	int first = 1;
	while (!r && !(r = read_head(x, reused && first))) {
		first = 0;
		parse_head(x, method);
		if (x->status >= 200)
			break;
		if (x->status == 101)
			stop_fmt("%s: request %d: 101 Switching Protocols (not seen in a title yet)\n", c->send_fn, s->id);
	}
	/* a kept connection that failed before any answer (the server closed it as the request went
	 * out): the request goes again on a new connection when its method is idempotent (GET, HEAD,
	 * OPTIONS, PUT, DELETE: RFC 9110 9.2.2, RFC 9112 9.3.1); a POST is not sent twice and answers
	 * NETWORK, the answer of a send failure (Ariel's reading, as above) */
	if (reused && (r == HTTP_STALE || (c->network && r == c->network) || (c->https_io && r == c->https_io))) {
		http_xfer_close(x);
		reused = 0;
		if (method != 1) {
			printf("[http] request %d: the kept connection failed before an answer, sent again on a new "
			       "one\n", s->id);
			goto again;
		}
		r = c->network;
	}
	free(u.target);
	if (!r) {
		char conn[256] = "";
		http_head_field(x->head, x->head_len, "Connection", conn, sizeof conn);
		/* persistent (RFC 9112 9.3): HTTP/1.1 both ways, keep-alive on, no close on either side,
		 * a body framed by its length or chunks (one to the close ends the connection) */
		x->persist = s->keep_alive && s->version == 2 && !own_close && x->minor >= 1 && !close_token(conn) &&
			     x->body != BODY_CLOSE;
	}
	return r;
}

/* a line ending in CRLF at buf[lo..hi), read until it is there; its length without the CRLF, or
 * an error answer (below 0) */
static long chunk_line(struct http_xfer *x)
{
	for (;;) {
		char *at = x->hi > x->lo ? memmem(x->buf + x->lo, x->hi - x->lo, "\r\n", 2) : NULL;
		if (at)
			return at - (x->buf + x->lo);
		int r = fill(x);
		if (r < 0)
			return r;
		if (r == 0)
			stop_fmt("%s: request %d: the server closed inside the chunked framing (the console's answer is "
				 "not known)\n", x->codes->read_fn, x->id);
	}
}

/* the next body bytes into data: >0 the count, 0 the end, or an error answer */
int http_read_body(struct http_xfer *x, char *data, size_t size)
{
	const char *fn = x->codes->read_fn;
	if (x->body == BODY_H2 && !x->eof)
		return h2_read(x, data, size);
	while (!x->eof) {
		if (x->body == BODY_CHUNKED && x->chunk != CHUNK_DATA) {
			long n = chunk_line(x);
			if (n < 0)
				return (int)n;
			char *line = x->buf + x->lo;
			x->lo += (size_t)n + 2;
			if (x->chunk == CHUNK_CRLF) {
				if (n)
					stop_fmt("%s: request %d: a chunk longer than its size (the console's answer is not "
						 "known)\n", fn, x->id);
				x->chunk = CHUNK_SIZE;
			} else if (x->chunk == CHUNK_TRAILER) {
				if (!n)
					x->eof = 1;
			} else {
				char *e;
				unsigned long long v = strtoull(line, &e, 16);
				if (e == line || (e < line + n && *e != ';' && *e != ' ' && *e != '\t'))
					stop_fmt("%s: request %d: a chunk size Ariel does not read (the console's answer is "
						 "not known)\n", fn, x->id);
				x->left = v;
				x->chunk = v ? CHUNK_DATA : CHUNK_TRAILER;
			}
			continue;
		}
		if (x->lo == x->hi) {
			int r = fill(x);
			if (r < 0)
				return r;
			if (r == 0) {
				int short_end = x->body == BODY_LENGTH && x->codes->short_body_ends && !x->tls;
				if (x->body != BODY_CLOSE && !short_end)
					stop_fmt("%s: request %d: the server closed %llu bytes before the end of the body (the "
						 "console's answer is not known)\n", fn, x->id, (unsigned long long)x->left);
				x->eof = 1;
				break;
			}
		}
		size_t n = x->hi - x->lo;
		if (n > size)
			n = size;
		if (x->body != BODY_CLOSE && n > x->left)
			n = (size_t)x->left;
		memcpy(data, x->buf + x->lo, n);
		x->lo += n;
		if (x->body != BODY_CLOSE) {
			x->left -= n;
			if (!x->left) {
				if (x->body == BODY_LENGTH)
					x->eof = 1;
				else
					x->chunk = CHUNK_CRLF;
			}
		}
		return (int)n;
	}
	return 0;
}

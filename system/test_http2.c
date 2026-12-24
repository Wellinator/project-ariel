// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libSceHttp2's sending and reading (libs/http2.c over the
 * shared engine libs/http_xfer.c) against research/libSceHttp2-spec/sending-and-reading.md, "Sending and reading", and
 * sdk/PROPOSAL-http2.md steps 1 to 4 and its amendments (https://: the handshake's codes, the
 * verification options, the SSL callback, authentication; cookie boxes; the asynchronous calls; the
 * redirect callback; HTTP/2 for version 3 templates against a loopback HTTP/2 server made with
 * nghttp2's server side). A loopback server thread answers each path its own way; names go
 * through net.c's resolver with its lookup replaced. Run by `make -C system check`. Exit 0 = every
 * expectation held and every control failed as it must.
 */
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <errno.h>
#include <netdb.h>
#include <netinet/in.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include <nghttp2/nghttp2.h>
#include <openssl/pem.h>
#include <openssl/ssl.h>
#include <openssl/x509v3.h>

#include "http2_cookie.h"
#include "process.h"

struct ariel_process g_ariel;
static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }
/* 8 for the WebSocket stop of libs/http2.c (ws_stop), 7 for any other */
void ariel_stop(const char *why)
{
	printf("[stop] %s", why);
	fflush(stdout);
	_exit(strstr(why, "is a WebSocket request") ? 8 : 7);
}
uint64_t sceKernelGetProcessTimeCounter(void) { return 0; }   /* for kernel_apr.c; kernel_time.c is not part of this test */

int sceHttp2Init(int net_pool, int ssl_context, uint64_t pool_size, int max_requests);
int sceHttp2CreateTemplate(int ctx, const char *user_agent, int version, int auto_proxy);
int sceHttp2CreateRequestWithURL(int tmpl, const char *method, const char *url, uint64_t content_length);
int sceHttp2DeleteRequest(int req);
int sceHttp2AddRequestHeader(int id, const char *name, const char *value, uint32_t mode);
int sceHttp2SetRecvTimeOut(int id, uint32_t usec);
int sceHttp2SetSendTimeOut(int id, uint32_t usec);
int sceHttp2SetRedirectCallback(int id, void *cb, void *arg);
int sceHttp2SetRequestContentLength(int id, uint64_t content_length);
int sceHttp2SetRequestNoContentLength(int id);
int sceHttp2SendRequest(int req, const void *post, uint64_t size);
int sceHttp2ReadData(int req, void *data, uint64_t size);
int sceHttp2GetStatusCode(int req, int *status);
int sceHttp2GetResponseContentLength(int req, int *kind, uint64_t *len);
int sceHttp2GetAllResponseHeaders(int req, char **header, uint64_t *size);
int sceHttp2AbortRequest(int req);
void ariel_http2_set_total(int id, uint32_t us);
int sceHttp2SendRequestAsync(int req, const void *post, uint64_t size, const void *option, const void *reserved);
int sceHttp2ReadDataAsync(int req, void *data, uint64_t size, const void *option, const void *reserved);
int sceHttp2WaitAsync(int req, void *result, uint32_t *timeout, const void *option);
int sceKernelCreateEqueue(uint64_t *out, const char *name);
int sceKernelWaitEqueue(uint64_t eq, void *ev, int num, int *out, const unsigned *timo);
int sceKernelAddUserEvent(uint64_t eq, int id);
int sceKernelAddUserEventEdge(uint64_t eq, int id);
void ariel_title_tls_init(void) {}     /* pthread_thread.c: the title's TLS on a library thread */
extern int (*ariel_net_resolver_lookup)(const char *name, uint32_t *addr, int max, int *n);
extern const char *ariel_net_resolv_conf;

/* the measured codes (research/libSceHttp2-spec/sending-and-reading.md, "Sending and reading") */
#define INVALID_ID      ((int)0x817B1100)
#define CLOSED_HEAD     ((int)0x817B1064)
#define NOT_CONNECTED   ((int)0x817B1065)
#define ALREADY_SENT    ((int)0x817B1066)
#define TIMEOUT         ((int)0x817B1068)
#define ABORTED         ((int)0x817B1080)
#define RECV_TIMEOUT    ((int)0x817B1222)
#define SEND_TIMEOUT    ((int)0x817B1223)
#define NET_ENOHOST     ((int)0x804101E6)
#define NET_ECONNREFUSED ((int)0x8041013D)
#define NET_ECONNRESET  ((int)0x80410136)

static int g_bad, g_checks;
static void expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got != want) {
		printf("[bad] %s: got %#llx, want %#llx\n", what, (unsigned long long)got, (unsigned long long)want);
		g_bad++;
	}
}

/* ---- the loopback server ---- */
static int g_port, g_closed_port;
static int g_h2_port;              /* the TLS server that speaks HTTP/2 (T_H2, below) */
static pthread_mutex_t g_req_lock = PTHREAD_MUTEX_INITIALIZER;
static char g_last[8192];          /* the last request the server read: head and body as sent */

static void put_bytes(int fd, const char *s, size_t n)
{
	while (n) {
		ssize_t w = send(fd, s, n, MSG_NOSIGNAL);
		if (w <= 0)
			return;
		s += w;
		n -= (size_t)w;
	}
}

static void put(int fd, const char *s)
{
	put_bytes(fd, s, strlen(s));
}

static void wait_close(int fd)
{
	char b[256];
	while (recv(fd, b, sizeof b, 0) > 0)
		;
}

/* the cookie paths (step 3): /c/set sets the test's cookies, /c/del deletes a, /c/hop and /c/hopx
 * redirect to /c/echo on the same origin (with a cookie) and on another, /c/keep sets p, /c/nul sets
 * three cookies, the first two with a NUL byte in their value; any other /c/ path is a 200 with no
 * body */
static void cookie_serve(int fd, const char *path)
{
	char out[1024];
	if (!strcmp(path, "/c/set"))
		put(fd, "HTTP/1.1 200 OK\r\n"
			"Set-Cookie: a=1; Path=/\r\n"
			"Set-Cookie: b=2; Path=/c\r\n"
			"Set-Cookie: s=3; Secure; Path=/\r\n"
			"Set-Cookie: d=4; Domain=other.test; Path=/\r\n"
			"Set-Cookie: L=1; Domain=loop.test; Path=/\r\n"
			"Set-Cookie: e=5; Max-Age=60; Path=/\r\n"
			"Set-Cookie: x=old; Expires=Wed, 21 Oct 2015 07:28:00 GMT; Path=/\r\n"
			"set-cookie: f=6; expires=Fri, 01 Jan 2100 00:00:00 GMT; path=/\r\n"
			"Set-Cookie: n=7\r\n"
			"Set-Cookie: g=8; Max-Age=60; Expires=Wed, 21 Oct 2015 07:28:00 GMT; Path=/c/m\r\n"
			"Content-Length: 0\r\n\r\n");
	else if (!strcmp(path, "/c/setd"))
		put(fd, "HTTP/1.1 200 OK\r\nSet-Cookie: D=1; Domain=.LOOP.test; Path=/\r\nContent-Length: 0\r\n\r\n");
	else if (!strcmp(path, "/c/del"))
		put(fd, "HTTP/1.1 200 OK\r\nSet-Cookie: a=gone; Max-Age=0; Path=/\r\nContent-Length: 0\r\n\r\n");
	else if (!strcmp(path, "/c/keep"))
		put(fd, "HTTP/1.1 200 OK\r\nSet-Cookie: p=1; Path=/\r\nContent-Length: 0\r\n\r\n");
	else if (!strcmp(path, "/c/nul")) {
		static const char nul[] = "HTTP/1.1 200 OK\r\n"
			"Set-Cookie: z=1\0zz; Path=/\r\n"
			"Set-Cookie: p=\0; Max-Age=0; Path=/\r\n"
			"Set-Cookie: q=2; Path=/\r\n"
			"Content-Length: 0\r\n\r\n";
		put_bytes(fd, nul, sizeof nul - 1);
	} else if (!strcmp(path, "/c/hop")) {
		snprintf(out, sizeof out, "HTTP/1.1 302 Found\r\nSet-Cookie: h=1; Path=/\r\nLocation: "
			 "http://127.0.0.1:%d/c/echo\r\nContent-Length: 0\r\n\r\n", g_port);
		put(fd, out);
	} else if (!strcmp(path, "/c/hopx")) {
		snprintf(out, sizeof out, "HTTP/1.1 302 Found\r\nLocation: http://loop.test:%d/c/echo\r\n"
			 "Content-Length: 0\r\n\r\n", g_port);
		put(fd, out);
	} else
		put(fd, "HTTP/1.1 200 OK\r\nContent-Length: 0\r\n\r\n");
}

static void *serve_one(void *arg)
{
	int fd = (int)(intptr_t)arg;
	char req[8192];
	size_t n = 0;
	char *end = NULL;
	while (!end && n < sizeof req - 1) {
		ssize_t r = recv(fd, req + n, sizeof req - 1 - n, 0);
		if (r <= 0)
			break;
		n += (size_t)r;
		req[n] = 0;
		end = strstr(req, "\r\n\r\n");
	}
	if (!end) {
		close(fd);
		return NULL;
	}
	char path[256] = "", method[16] = "";
	sscanf(req, "%15s %255s", method, path);
	if (!strcmp(path, "/sink")) {          /* never reads the body: the client's send fills up */
		sleep(3);
		close(fd);
		return NULL;
	}
	if (!strcmp(path, "/sum")) {           /* a body of any length: its byte count and a rolling sum */
		size_t head = (size_t)(end + 4 - req), got = 0;
		const char *cl = strcasestr(req, "\r\nContent-Length:");
		size_t want = cl && cl < end ? strtoul(cl + 17, NULL, 10) : 0;
		uint32_t sum = 0;
		for (size_t i = head; i < n && got < want; i++, got++)
			sum = sum * 31u + (uint8_t)req[i];
		char b[4096], t[64], o[160];
		while (got < want) {
			ssize_t r = recv(fd, b, want - got < sizeof b ? want - got : sizeof b, 0);
			if (r <= 0)
				break;
			for (ssize_t i = 0; i < r; i++)
				sum = sum * 31u + (uint8_t)b[i];
			got += (size_t)r;
		}
		pthread_mutex_lock(&g_req_lock);
		snprintf(g_last, sizeof g_last, "%.*s", (int)head, req);
		pthread_mutex_unlock(&g_req_lock);
		snprintf(t, sizeof t, "n=%zu sum=%08x", got, sum);
		snprintf(o, sizeof o, "HTTP/1.1 200 OK\r\nContent-Length: %zu\r\n\r\n%s", strlen(t), t);
		put(fd, o);
		close(fd);
		return NULL;
	}
	size_t head = (size_t)(end + 4 - req);
	const char *cl = strcasestr(req, "\r\nContent-Length:");
	int chunked = strcasestr(req, "\r\nTransfer-Encoding: chunked") != NULL;
	size_t body = cl && cl < end ? strtoul(cl + 17, NULL, 10) : 0;
	while (n < sizeof req - 1 && (chunked ? !memmem(req + head, n - head, "\r\n0\r\n\r\n", 7) : n < head + body)) {
		ssize_t r = recv(fd, req + n, sizeof req - 1 - n, 0);
		if (r <= 0)
			break;
		n += (size_t)r;
		req[n] = 0;
	}
	pthread_mutex_lock(&g_req_lock);
	snprintf(g_last, sizeof g_last, "%s", req);
	pthread_mutex_unlock(&g_req_lock);
	char out[1024];
	if (!strncmp(path, "/c/", 3))
		cookie_serve(fd, path);
	else if (!strcmp(path, "/plain"))
		put(fd, "HTTP/1.1 200 OK\r\nContent-Length: 5\r\nX-Test: a\r\n\r\nhello");
	else if (!strcmp(path, "/chunked"))
		put(fd, "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n3\r\nabc\r\n4\r\ndefg\r\n0\r\n\r\n");
	else if (!strcmp(path, "/close"))
		put(fd, "HTTP/1.0 200 OK\r\nX-A: 1\r\n\r\nuntil-close");
	else if (!strcmp(path, "/head"))
		put(fd, "HTTP/1.1 204 No Content\r\n\r\n");
	else if (!strcmp(path, "/echo")) {     /* the method and the body as it came, framing and all */
		char b[512];
		snprintf(b, sizeof b, "%s [%s]", method, req + head);
		snprintf(out, sizeof out, "HTTP/1.1 200 OK\r\nContent-Length: %zu\r\n\r\n%s", strlen(b), b);
		put(fd, out);
	} else if (!strcmp(path, "/r302"))
		put(fd, "HTTP/1.1 302 Found\r\nLocation: /echo\r\nContent-Length: 0\r\n\r\n");
	else if (!strcmp(path, "/r307"))
		put(fd, "HTTP/1.1 307 Temporary\r\nLocation: /echo\r\nContent-Length: 0\r\n\r\n");
	else if (!strcmp(path, "/r303"))
		put(fd, "HTTP/1.1 303 See Other\r\nLocation: /echo\r\nContent-Length: 0\r\n\r\n");
	else if (!strcmp(path, "/rother")) {   /* another origin: the same server by name */
		snprintf(out, sizeof out, "HTTP/1.1 307 Temporary\r\nLocation: http://loop.test:%d/echo\r\n"
			 "Content-Length: 0\r\n\r\n", g_port);
		put(fd, out);
	} else if (!strncmp(path, "/hop", 4)) {   /* /hopN: N redirects to go, then /plain */
		int k = atoi(path + 4);
		if (k)
			snprintf(out, sizeof out, "HTTP/1.1 302 Found\r\nLocation: /hop%d\r\nContent-Length: 0\r\n\r\n", k - 1);
		else
			snprintf(out, sizeof out, "HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nok");
		put(fd, out);
	} else if (!strcmp(path, "/auth"))
		put(fd, "HTTP/1.1 401 Unauthorized\r\nWWW-Authenticate: Basic realm=\"x\"\r\nContent-Length: 0\r\n\r\n");
	else if (!strcmp(path, "/noauth"))
		put(fd, "HTTP/1.1 401 Unauthorized\r\nContent-Length: 0\r\n\r\n");
	else if (!strcmp(path, "/slow"))
		wait_close(fd);
	else if (!strcmp(path, "/hang")) {
		put(fd, "HTTP/1.1 200 OK\r\nContent-Length: 10\r\n\r\nabc");
		wait_close(fd);
	} else if (!strcmp(path, "/half"))
		put(fd, "HTTP/1.1 200 OK\r\nContent-Le");
	else if (!strcmp(path, "/short"))
		put(fd, "HTTP/1.1 200 OK\r\nContent-Length: 10\r\n\r\nabc");
	else if (!strcmp(path, "/reset") || !strcmp(path, "/bodyreset")) {   /* close with a reset (SO_LINGER 0) */
		if (path[1] == 'b') {
			put(fd, "HTTP/1.1 200 OK\r\nContent-Length: 10\r\n\r\nabc");
			usleep(300000);
		}
		struct linger l = { 1, 0 };
		setsockopt(fd, SOL_SOCKET, SO_LINGER, &l, sizeof l);
	} else if (!strcmp(path, "/rh2")) {    /* a redirect to https://, the server that speaks both protocols */
		snprintf(out, sizeof out, "HTTP/1.1 302 Found\r\nLocation: https://loop.test:%d/plain\r\n"
			 "Content-Length: 0\r\n\r\n", g_h2_port);
		put(fd, out);
	} else if (!strcmp(path, "/rclosed")) {   /* a redirect to a port nothing listens on */
		snprintf(out, sizeof out, "HTTP/1.1 307 Temporary\r\nLocation: http://127.0.0.1:%d/plain\r\n"
			 "Content-Length: 0\r\n\r\n", g_closed_port);
		put(fd, out);
	}
	close(fd);
	return NULL;
}

static void *server(void *arg)
{
	int ls = (int)(intptr_t)arg;
	for (;;) {
		int fd = accept(ls, NULL, NULL);
		if (fd < 0)
			continue;
		pthread_t t;
		pthread_create(&t, NULL, serve_one, (void *)(intptr_t)fd);
		pthread_detach(t);
	}
	return NULL;
}

static int listen_on(int *port)
{
	int s = socket(AF_INET, SOCK_STREAM, 0);
	struct sockaddr_in a = { .sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
	socklen_t len = sizeof a;
	if (s < 0 || bind(s, (struct sockaddr *)&a, sizeof a) || listen(s, 64) ||
	    getsockname(s, (struct sockaddr *)&a, &len)) {
		printf("[bad] loopback server: errno %d\n", errno);
		exit(1);
	}
	*port = ntohs(a.sin_port);
	return s;
}

/* the board's resolver replaced: literals, "loop.test" is loopback, any other name has no address */
static int fake_lookup(const char *name, uint32_t *addr, int max, int *n)
{
	(void)max;
	*n = 1;
	if (inet_pton(AF_INET, name, addr) == 1)
		return 0;
	if (!strcmp(name, "loop.test")) {
		*addr = htonl(INADDR_LOOPBACK);
		return 0;
	}
	return EAI_NONAME;
}

static int g_tmpl, g_tmpl10;

static int req_on(int tmpl, const char *method, const char *host, int port, const char *path, uint64_t len)
{
	char url[256];
	snprintf(url, sizeof url, "http://%s:%d%s", host, port, path);
	return sceHttp2CreateRequestWithURL(tmpl, method, url, len);
}

static int req(const char *method, const char *path, uint64_t len)
{
	return req_on(g_tmpl, method, "127.0.0.1", g_port, path, len);
}

/* the whole body in small reads; the byte count, or the first error answer */
static int read_all(int r, char *out, size_t cap)
{
	size_t n = 0;
	for (;;) {
		int got = sceHttp2ReadData(r, out + n, n + 4 < cap ? 4 : cap - n - 1);
		if (got < 0)
			return got;
		if (got == 0)
			break;
		n += (size_t)got;
	}
	out[n] = 0;
	return (int)n;
}

static double now_s(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

static int seen(const char *needle)
{
	pthread_mutex_lock(&g_req_lock);
	int r = strstr(g_last, needle) != NULL;
	pthread_mutex_unlock(&g_req_lock);
	return r;
}

struct bg { int req, ret, read; };
static void *bg_call(void *arg)
{
	struct bg *b = arg;
	char buf[16];
	b->ret = b->read ? sceHttp2ReadData(b->req, buf, sizeof buf) : sceHttp2SendRequest(b->req, NULL, 0);
	return NULL;
}

/* one case in a fork; the exit status: 7 when it stops the run, else 0 */
enum { F_REDIRECT_CAP, F_REDIRECT_5, F_RCB_NULL, F_RCB_BODY, F_RCB_NOBODY, F_RCB_CAP, F_RCB_CAP_REFUSE, F_AUTH, F_NOAUTH, F_V3, F_PATCH, F_LENGTH, F_LENGTH_OK,
       F_READ_UNSENT, F_STATUS_UNSENT, F_SET_AFTER, F_SET_BEFORE, F_V10_CHUNK, F_NULL_STATUS, F_AUTH_ON,
       F_A_PAST, F_A_FULL, F_A_BUSY, F_A_RESERVED, F_A_NOLEN, F_A_READ_UNSENT, F_A_SYNC_AFTER, F_AUTOREDIR_AFTER };
int sceHttp2SetAuthEnabled(int id, int enable);
int sceHttp2SetAutoRedirect(int id, int enable);
int sceHttp2CreateCookieBox(uint64_t pool_size);
/* a redirect callback that records its calls (sdk/PROPOSAL-http2.md, amendment 1): the answer it
 * gives, from call refuse_at on (0: never), and the method it leaves (NULL: the one it got; "" for a
 * null method) */
static struct { int calls, req[8], status[8]; char method[8][16], loc[8][64]; void *arg; int refuse_at;
		const char *leave; } g_rcb;
static int redirect_cb(int req, int32_t status, const char **method, const char *location, void *arg)
{
	int i = g_rcb.calls++;
	if (i < 8) {
		g_rcb.req[i] = req;
		g_rcb.status[i] = status;
		snprintf(g_rcb.method[i], sizeof g_rcb.method[i], "%s", *method ? *method : "(null)");
		snprintf(g_rcb.loc[i], sizeof g_rcb.loc[i], "%s", location);
	}
	g_rcb.arg = arg;
	if (g_rcb.leave)
		*method = *g_rcb.leave ? g_rcb.leave : NULL;
	return g_rcb.refuse_at && g_rcb.calls >= g_rcb.refuse_at ? -1 : 0;
}
static void rcb_reset(int refuse_at, const char *leave)
{
	memset(&g_rcb, 0, sizeof g_rcb);
	g_rcb.refuse_at = refuse_at;
	g_rcb.leave = leave;
}

static int stop_status(int which)
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		int r, st;
		char b[64];
		switch (which) {
		case F_REDIRECT_CAP: sceHttp2SendRequest(req("GET", "/hop7", 0), NULL, 0); break;
		case F_REDIRECT_5: sceHttp2SendRequest(req("GET", "/hop6", 0), NULL, 0); break;
		case F_AUTOREDIR_AFTER:
			r = req("GET", "/plain", 0);
			sceHttp2SendRequest(r, NULL, 0);
			sceHttp2SetAutoRedirect(r, 0);
			break;
		case F_RCB_NULL:        /* the callback leaves a null method */
			rcb_reset(0, "");
			r = req("GET", "/r302", 0);
			sceHttp2SetRedirectCallback(r, (void *)redirect_cb, NULL);
			sceHttp2SendRequest(r, NULL, 0);
			break;
		case F_RCB_BODY:        /* a POST's 307 with its body kept, the method changed to GET */
		case F_RCB_NOBODY:      /* control: the same change on a PUT with no body */
			rcb_reset(0, "GET");
			r = req(which == F_RCB_BODY ? "POST" : "PUT", "/r307", which == F_RCB_BODY ? 5 : 0);
			sceHttp2SetRedirectCallback(r, (void *)redirect_cb, NULL);
			sceHttp2SendRequest(r, "hello", which == F_RCB_BODY ? 5 : 0);
			break;
		case F_RCB_CAP:         /* 7 redirects, each answered 0 */
		case F_RCB_CAP_REFUSE:  /* control: the 7th refused (the cap is checked after the call) */
			rcb_reset(which == F_RCB_CAP ? 0 : 7, NULL);
			r = req("GET", "/hop7", 0);
			sceHttp2SetRedirectCallback(r, (void *)redirect_cb, NULL);
			sceHttp2SendRequest(r, NULL, 0);
			_exit(g_rcb.calls == 7 ? 0 : 9);
		case F_A_PAST:          /* 3 + 3 against a length of 5 */
		case F_A_FULL:          /* control: 3 + 2 */
			r = req("POST", "/echo", 5);
			sceHttp2SendRequestAsync(r, "abc", 3, NULL, NULL);
			sceHttp2SendRequestAsync(r, "defgh", which == F_A_PAST ? 3 : 2, NULL, NULL);
			break;
		case F_A_BUSY:          /* the whole body to a server that never answers, then a chunk more */
			r = req("GET", "/slow", 0);
			sceHttp2SendRequestAsync(r, NULL, 0, NULL, NULL);
			sceHttp2SendRequestAsync(r, NULL, 0, NULL, NULL);
			break;
		case F_A_RESERVED: sceHttp2SendRequestAsync(req("GET", "/plain", 0), NULL, 0, NULL, (void *)1); break;
		case F_A_NOLEN:
			r = req("POST", "/echo", 0);
			sceHttp2SetRequestNoContentLength(r);
			sceHttp2SendRequestAsync(r, "abc", 3, NULL, NULL);
			break;
		case F_A_READ_UNSENT: sceHttp2ReadDataAsync(req("GET", "/plain", 0), b, sizeof b, NULL, NULL); break;
		case F_A_SYNC_AFTER:    /* a chunk sent asynchronously, the rest synchronously */
			r = req("POST", "/echo", 5);
			sceHttp2SendRequestAsync(r, "abc", 3, NULL, NULL);
			sceHttp2SendRequest(r, "abcde", 5);
			break;
		case F_AUTH: sceHttp2SendRequest(req("GET", "/auth", 0), NULL, 0); break;
		case F_AUTH_ON:
			r = req("GET", "/auth", 0);
			sceHttp2SetAuthEnabled(r, 0);
			sceHttp2SetAuthEnabled(r, 1);
			sceHttp2SendRequest(r, NULL, 0);
			break;
		case F_NOAUTH: sceHttp2SendRequest(req("GET", "/noauth", 0), NULL, 0); break;
		case F_V3: {
			int t3 = sceHttp2CreateTemplate(1, "UA-test", 3, 0);
			sceHttp2SendRequest(req_on(t3, "GET", "127.0.0.1", g_port, "/plain", 0), NULL, 0);
			break;
		}
		case F_PATCH: sceHttp2SendRequest(req("PATCH", "/echo", 0), NULL, 0); break;
		case F_LENGTH: sceHttp2SendRequest(req("POST", "/echo", 4), "hello", 5); break;
		case F_LENGTH_OK: sceHttp2SendRequest(req("POST", "/echo", 5), "hello", 5); break;
		case F_READ_UNSENT: sceHttp2ReadData(req("GET", "/plain", 0), b, sizeof b); break;
		case F_STATUS_UNSENT: sceHttp2GetStatusCode(req("GET", "/plain", 0), &st); break;
		case F_SET_AFTER:
			r = req("GET", "/plain", 0);
			sceHttp2SendRequest(r, NULL, 0);
			sceHttp2SetRecvTimeOut(r, 1000000);
			break;
		case F_SET_BEFORE:
			r = req("GET", "/plain", 0);
			sceHttp2SetRecvTimeOut(r, 1000000);
			sceHttp2SendRequest(r, NULL, 0);
			break;
		case F_V10_CHUNK:
			r = req_on(g_tmpl10, "POST", "127.0.0.1", g_port, "/echo", 0);
			sceHttp2SetRequestNoContentLength(r);
			sceHttp2SendRequest(r, "hello", 5);
			break;
		case F_NULL_STATUS:
			r = req("GET", "/plain", 0);
			sceHttp2SendRequest(r, NULL, 0);
			sceHttp2GetStatusCode(r, NULL);
			break;
		}
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* ---- https:// (sdk/PROPOSAL-http2.md step 2): test CAs made here with OpenSSL's API, as
 * test_http does ---- */
int sceSslInit(uint64_t pool_size);
int sceHttp2SetAuthEnabled(int id, int enable);
int sceHttp2SetSslCallback(int id, int (*cb)(int, unsigned int, void *const *, int, void *), void *arg);
int sceHttp2SslDisableOption(int id, uint32_t flags);
int sceHttp2SslEnableOption(int id, uint32_t flags);
extern const char *ariel_ssl_ca_file;

/* libSceSsl's codes passed on (research/libSceHttp2-spec/https.md, "https://") */
#define SSL_CN_CHECK      ((int)0x8095F00B)
#define SSL_UNKNOWN_CA    ((int)0x8095F00C)
#define SSL_NOT_AFTER     ((int)0x8095F00D)
#define SSL_FATAL_ALERT   ((int)0x8095F010)
#define SSL_SOCKET_CLOSED ((int)0x8095170D)
#define SSL_NOT_TLS       ((int)0x80951D78)

/* certificate servers: the test CA's, another CA's, an expired one, one for another name, one not
 * yet valid, one expired and for another name, the test CA's on TLS 1.3 only; raw servers: one
 * that closes after the ClientHello, one that resets, one that answers plain text */
/* T_H2 (amendment 2): the test CA's, with ALPN: "h2" when offered (then HTTP/2, h2_serve), else
 * "http/1.1" when offered; T_ALPN11: the same certificate, answering "http/1.1" whatever was offered;
 * T_ALPN_ALERT: refusing any offer with the fatal alert no_application_protocol (RFC 7301 3.2) */
enum { T_GOOD, T_OTHER_CA, T_EXPIRED, T_WRONG_NAME, T_FUTURE, T_EXPIRED_NAME, T_ONLY13, T_H2, T_ALPN11,
       T_ALPN_ALERT, T_CERTS,
       T_CLOSE = T_CERTS, T_RESET, T_PLAIN, T_N };
static int g_tport[T_N];
static SSL_CTX *g_srv[T_CERTS];
static int g_ssl;                        /* the libSceSsl context sceHttp2Init is given */
static const char g_ca_path[] = "/tmp/ariel_test_http2_ca.pem";

static void need(int ok, const char *what)
{
	if (!ok) {
		printf("[bad] TLS test setup: %s\n", what);
		exit(1);
	}
}

static void add_ext(X509 *c, X509V3_CTX *v, int nid, const char *value)
{
	X509_EXTENSION *e = X509V3_EXT_conf_nid(NULL, v, nid, value);
	need(e && X509_add_ext(c, e, -1), "an extension");
	X509_EXTENSION_free(e);
}

/* a certificate for key named cn, valid from..to seconds from now, signed by ca (a CA of its own
 * when ca is NULL); san is the leaf's subject alternative names */
static X509 *make_cert(EVP_PKEY *key, const char *cn, X509 *ca, EVP_PKEY *ca_key, const char *san,
		       long from, long to)
{
	static long serial;
	X509 *c = X509_new();
	need(c != NULL, "X509_new");
	X509_set_version(c, 2);
	ASN1_INTEGER_set(X509_get_serialNumber(c), ++serial);
	X509_gmtime_adj(X509_getm_notBefore(c), from);
	X509_gmtime_adj(X509_getm_notAfter(c), to);
	X509_set_pubkey(c, key);
	X509_NAME *n = X509_get_subject_name(c);
	X509_NAME_add_entry_by_txt(n, "CN", MBSTRING_ASC, (const unsigned char *)cn, -1, -1, 0);
	X509_set_issuer_name(c, ca ? X509_get_subject_name(ca) : n);
	X509V3_CTX v;
	X509V3_set_ctx_nodb(&v);
	X509V3_set_ctx(&v, ca ? ca : c, c, NULL, NULL, 0);
	add_ext(c, &v, NID_subject_key_identifier, "hash");
	if (ca) {
		add_ext(c, &v, NID_basic_constraints, "critical,CA:FALSE");
		add_ext(c, &v, NID_authority_key_identifier, "keyid");
		add_ext(c, &v, NID_subject_alt_name, san);
	} else {
		add_ext(c, &v, NID_basic_constraints, "critical,CA:TRUE");
		add_ext(c, &v, NID_key_usage, "critical,keyCertSign,cRLSign");
	}
	need(X509_sign(c, ca_key ? ca_key : key, EVP_sha256()) > 0, "X509_sign");
	return c;
}

static SSL_CTX *server_ctx(X509 *cert, EVP_PKEY *key, int only13)
{
	SSL_CTX *s = SSL_CTX_new(TLS_server_method());
	need(s && SSL_CTX_use_certificate(s, cert) == 1 && SSL_CTX_use_PrivateKey(s, key) == 1, "server context");
	if (only13)
		need(SSL_CTX_set_min_proto_version(s, TLS1_3_VERSION), "TLS 1.3 only");
	return s;
}

struct tls_conn { int fd, kind; };

/* ---- the loopback HTTP/2 server (sdk/PROPOSAL-http2.md, amendment 2): nghttp2's server side over
 * the TLS connection, one request per connection, one path per case. What it received goes to
 * g_last as text: "alpn=h2", one "name: value" line per field in the order received (the
 * pseudo-header fields too), an empty line, the body's first bytes. ---- */
#define H2S_BIG 200000                 /* past the 65535-byte window, both ways */
enum { H2S_WHOLE, H2S_RST, H2S_HOLD, H2S_CLOSE };
struct h2s {
	SSL *ssl;
	nghttp2_session *s;
	int32_t stream;
	char text[4096], path[256], method[16];
	size_t tn;
	size_t n;                      /* the request body: its bytes, a rolling sum, the first ones */
	uint32_t sum;
	char small[256];
	size_t small_n;
	char obuf[512];
	uint8_t *big;
	const uint8_t *out;            /* the response body still to send */
	size_t out_left, sent;
	int cut;                       /* after 3 body bytes: H2S_RST a reset, H2S_HOLD nothing more, H2S_CLOSE the close */
	int cut_now, close_now, trailers;
};

static nghttp2_nv h2nv(const char *name, const char *value)
{
	return (nghttp2_nv){ (uint8_t *)name, (uint8_t *)value, strlen(name), strlen(value), NGHTTP2_NV_FLAG_NONE };
}

static int h2s_begin(nghttp2_session *s, const nghttp2_frame *f, void *arg)
{
	struct h2s *c = arg;
	(void)s;
	if (f->hd.type == NGHTTP2_HEADERS && f->headers.cat == NGHTTP2_HCAT_REQUEST) {
		c->stream = f->hd.stream_id;
		c->tn = 0;
		c->text[0] = 0;
	}
	return 0;
}

static int h2s_header(nghttp2_session *s, const nghttp2_frame *f, const uint8_t *name, size_t nl, const uint8_t *value,
		      size_t vl, uint8_t flags, void *arg)
{
	struct h2s *c = arg;
	(void)s;
	(void)f;
	(void)flags;
	if (c->tn + nl + vl + 4 < sizeof c->text)
		c->tn += (size_t)sprintf(c->text + c->tn, "%.*s: %.*s\n", (int)nl, (const char *)name, (int)vl,
					 (const char *)value);
	if (nl == 5 && !memcmp(name, ":path", 5))
		snprintf(c->path, sizeof c->path, "%.*s", (int)vl, (const char *)value);
	if (nl == 7 && !memcmp(name, ":method", 7))
		snprintf(c->method, sizeof c->method, "%.*s", (int)vl, (const char *)value);
	return 0;
}

static int h2s_data(nghttp2_session *s, uint8_t flags, int32_t stream, const uint8_t *data, size_t len, void *arg)
{
	struct h2s *c = arg;
	(void)s;
	(void)flags;
	(void)stream;
	for (size_t i = 0; i < len; i++) {
		c->sum = c->sum * 31u + data[i];
		if (c->small_n < sizeof c->small)
			c->small[c->small_n++] = (char)data[i];
	}
	c->n += len;
	return 0;
}

static nghttp2_ssize h2s_read(nghttp2_session *s, int32_t stream, uint8_t *buf, size_t length, uint32_t *flags,
			      nghttp2_data_source *source, void *arg)
{
	struct h2s *c = arg;
	(void)source;
	if (c->cut && c->sent >= 3) {
		if (!c->cut_now)
			c->cut_now = 1;
		return NGHTTP2_ERR_DEFERRED;
	}
	size_t n = length < c->out_left ? length : c->out_left;
	if (c->cut && n > 3)
		n = 3;
	memcpy(buf, c->out, n);
	c->out += n;
	c->out_left -= n;
	c->sent += n;
	if (!c->out_left) {
		*flags |= NGHTTP2_DATA_FLAG_EOF;
		if (c->trailers) {
			nghttp2_nv t = h2nv("x-trailer", "t");
			*flags |= NGHTTP2_DATA_FLAG_NO_END_STREAM;
			nghttp2_submit_trailer(s, stream, &t, 1);
		}
	}
	return (nghttp2_ssize)n;
}

/* the whole request is in: what the path answers */
static void h2s_respond(struct h2s *c)
{
	pthread_mutex_lock(&g_req_lock);
	snprintf(g_last, sizeof g_last, "alpn=h2\n%s\n%.*s", c->text, (int)c->small_n, c->small);
	pthread_mutex_unlock(&g_req_lock);
	const char *p = c->path, *status = "200", *body = NULL;
	char len[32], loc[160];
	nghttp2_nv nv[8];
	int n = 1, length = 1;
	if (!strcmp(p, "/slow"))
		return;
	if (!strcmp(p, "/cut")) {                  /* the connection closed with no answer */
		c->close_now = 1;
		return;
	}
	if (!strcmp(p, "/goaway"))                 /* GOAWAY with an error that keeps the request, then the answer */
		nghttp2_submit_goaway(c->s, NGHTTP2_FLAG_NONE, c->stream, NGHTTP2_ENHANCE_YOUR_CALM, NULL, 0);
	if (!strcmp(p, "/goaway0"))                /* a graceful GOAWAY that keeps the request, then the answer */
		nghttp2_submit_goaway(c->s, NGHTTP2_FLAG_NONE, c->stream, NGHTTP2_NO_ERROR, NULL, 0);
	if (!strcmp(p, "/goawayx")) {              /* GOAWAY that leaves the request out, no answer */
		nghttp2_submit_goaway(c->s, NGHTTP2_FLAG_NONE, 0, NGHTTP2_NO_ERROR, NULL, 0);
		return;
	}
	if (!strcmp(p, "/1xx")) {                  /* an informational block before the final one */
		nghttp2_nv early[2] = { h2nv(":status", "103"), h2nv("link", "</x>; rel=preload") };
		nghttp2_submit_headers(c->s, NGHTTP2_FLAG_NONE, c->stream, NULL, early, 2, NULL);
	}
	if (!strcmp(p, "/plain") || !strncmp(p, "/goaway", 7) || !strcmp(p, "/1xx") || !strcmp(p, "/trailers")) {
		body = "hello";
		c->trailers = !strcmp(p, "/trailers");
	} else if (!strcmp(p, "/nolen")) {
		body = "until-end";
		length = 0;
	} else if (!strcmp(p, "/head")) {
		status = "204";
		length = 0;
	} else if (!strcmp(p, "/echo")) {          /* the method and the body as it came */
		snprintf(c->obuf, sizeof c->obuf, "%s [%.*s]", c->method, (int)c->small_n, c->small);
		body = c->obuf;
	} else if (!strcmp(p, "/sum")) {
		snprintf(c->obuf, sizeof c->obuf, "n=%zu sum=%08x", c->n, c->sum);
		body = c->obuf;
	} else if (!strcmp(p, "/r302") || !strcmp(p, "/rhttp")) {
		status = "302";
		if (p[2] == 'h')
			snprintf(loc, sizeof loc, "http://127.0.0.1:%d/plain", g_port);
		else
			snprintf(loc, sizeof loc, "/echo");
	} else if (!strcmp(p, "/auth"))
		status = "401";
	else if (!strcmp(p, "/rst") || !strcmp(p, "/hang") || !strcmp(p, "/hangclose")) {
		body = "abcdefghij";               /* 10 announced, 3 sent */
		c->cut = p[1] == 'r' ? H2S_RST : p[5] ? H2S_CLOSE : H2S_HOLD;
	}
	nv[0] = h2nv(":status", status);
	if (!strcmp(p, "/big")) {
		c->big = malloc(H2S_BIG);
		for (size_t i = 0; i < H2S_BIG; i++)
			c->big[i] = (uint8_t)(i * 7 + (i >> 9));
		c->out = c->big;
		c->out_left = H2S_BIG;
	} else if (body) {
		c->out = (const uint8_t *)body;
		c->out_left = strlen(body);
	}
	if (length) {
		snprintf(len, sizeof len, "%zu", c->out_left);
		nv[n++] = h2nv("content-length", len);
	}
	if (!strcmp(p, "/plain"))
		nv[n++] = h2nv("x-test", "a");
	if (status[0] == '3')
		nv[n++] = h2nv("location", loc);
	if (!strcmp(p, "/auth"))
		nv[n++] = h2nv("www-authenticate", "Basic realm=\"x\"");
	if (!strcmp(p, "/c/set")) {
		nv[n++] = h2nv("set-cookie", "a=1; Path=/");
		nv[n++] = h2nv("set-cookie", "s=3; Secure; Path=/");
	}
	nghttp2_data_provider2 prd = { .read_callback = h2s_read };
	nghttp2_submit_response2(c->s, c->stream, nv, (size_t)n, c->out_left ? &prd : NULL);
}

static int h2s_frame(nghttp2_session *s, const nghttp2_frame *f, void *arg)
{
	struct h2s *c = arg;
	(void)s;
	if ((f->hd.type == NGHTTP2_HEADERS || f->hd.type == NGHTTP2_DATA) && f->hd.stream_id == c->stream &&
	    (f->hd.flags & NGHTTP2_FLAG_END_STREAM))
		h2s_respond(c);
	return 0;
}

static void h2_serve(SSL *ssl)
{
	static struct h2s zero;
	struct h2s *c = malloc(sizeof *c);
	*c = zero;
	c->ssl = ssl;
	nghttp2_session_callbacks *cb;
	nghttp2_session_callbacks_new(&cb);
	nghttp2_session_callbacks_set_on_begin_headers_callback(cb, h2s_begin);
	nghttp2_session_callbacks_set_on_header_callback(cb, h2s_header);
	nghttp2_session_callbacks_set_on_data_chunk_recv_callback(cb, h2s_data);
	nghttp2_session_callbacks_set_on_frame_recv_callback(cb, h2s_frame);
	nghttp2_session_server_new(&c->s, cb, c);
	nghttp2_session_callbacks_del(cb);
	nghttp2_submit_settings(c->s, NGHTTP2_FLAG_NONE, NULL, 0);
	for (;;) {
		const uint8_t *p;
		nghttp2_ssize n;
		while ((n = nghttp2_session_mem_send2(c->s, &p)) > 0)
			if (SSL_write(ssl, p, (int)n) <= 0)
				goto out;
		if (c->cut_now == 1) {
			c->cut_now = 2;
			if (c->cut == H2S_RST) {
				nghttp2_submit_rst_stream(c->s, NGHTTP2_FLAG_NONE, c->stream, NGHTTP2_INTERNAL_ERROR);
				continue;
			}
			if (c->cut == H2S_CLOSE)
				break;
		}
		if (c->close_now)
			break;
		uint8_t in[16384];
		int r = SSL_read(ssl, in, sizeof in);
		if (r <= 0 || nghttp2_session_mem_recv2(c->s, in, (size_t)r) < 0)
			break;
	}
out:
	nghttp2_session_del(c->s);
	free(c->big);
	free(c);
}

/* the ALPN answer of T_H2, T_ALPN11 and T_ALPN_ALERT */
static int alpn_cb(SSL *s, const unsigned char **out, unsigned char *outlen, const unsigned char *in,
		   unsigned int inlen, void *arg)
{
	static const unsigned char h2[] = "h2", h11[] = "http/1.1";
	const unsigned char *pick = NULL;
	(void)s;
	if ((int)(intptr_t)arg == T_ALPN_ALERT)
		return SSL_TLSEXT_ERR_ALERT_FATAL;
	if ((int)(intptr_t)arg == T_ALPN11)
		pick = h11;
	else {
		for (unsigned i = 0; i < inlen; i += 1u + in[i])
			if (in[i] == 2 && i + 3 <= inlen && !memcmp(in + i + 1, "h2", 2))
				pick = h2;
		for (unsigned i = 0; !pick && i < inlen; i += 1u + in[i])
			if (in[i] == 8 && i + 9 <= inlen && !memcmp(in + i + 1, "http/1.1", 8))
				pick = h11;
	}
	if (!pick)
		return SSL_TLSEXT_ERR_NOACK;
	*out = pick;
	*outlen = (unsigned char)strlen((const char *)pick);
	return SSL_TLSEXT_ERR_OK;
}

/* one TLS connection: the handshake, one request; /plain answers hello, /hop a 302 to /plain on
 * the same server. The protocol ALPN selected goes first into g_last ("alpn=none" for none); "h2"
 * is served by h2_serve. */
static void *tls_serve_one(void *arg)
{
	struct tls_conn c = *(struct tls_conn *)arg;
	free(arg);
	if (c.kind >= T_CERTS) {
		char b[512];
		ssize_t got = recv(c.fd, b, sizeof b, 0);    /* the ClientHello */
		(void)got;
		if (c.kind == T_RESET) {
			struct linger l = { 1, 0 };
			setsockopt(c.fd, SOL_SOCKET, SO_LINGER, &l, sizeof l);
		} else if (c.kind == T_PLAIN)
			put(c.fd, "HTTP/1.1 400 Bad Request\r\nContent-Length: 0\r\n\r\n");
		close(c.fd);
		return NULL;
	}
	SSL *s = SSL_new(g_srv[c.kind]);
	SSL_set_fd(s, c.fd);
	const unsigned char *proto = NULL;
	unsigned plen = 0;
	int accepted = SSL_accept(s) == 1;
	if (accepted)
		SSL_get0_alpn_selected(s, &proto, &plen);
	if (accepted && plen == 2 && !memcmp(proto, "h2", 2)) {
		h2_serve(s);
		SSL_shutdown(s);                             /* a clean end: close_notify, FIN, the client's close */
		shutdown(c.fd, SHUT_WR);
		wait_close(c.fd);
	} else if (accepted) {
		char req[4096];
		size_t n = 0;
		req[0] = 0;
		while (n < sizeof req - 1 && !strstr(req, "\r\n\r\n")) {
			int r = SSL_read(s, req + n, (int)(sizeof req - 1 - n));
			if (r <= 0)
				break;
			n += (size_t)r;
			req[n] = 0;
		}
		char path[256] = "", out[512];
		sscanf(req, "%*s %255s", path);
		pthread_mutex_lock(&g_req_lock);
		snprintf(g_last, sizeof g_last, "alpn=%.*s\n%s", plen ? (int)plen : 4, plen ? (const char *)proto : "none",
			 req);
		pthread_mutex_unlock(&g_req_lock);
		if (!strcmp(path, "/hop"))
			snprintf(out, sizeof out, "HTTP/1.1 302 Found\r\nLocation: https://loop.test:%d/plain\r\n"
				 "Content-Length: 0\r\n\r\n", g_tport[c.kind]);
		else
			snprintf(out, sizeof out, "HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nhello");
		SSL_write(s, out, (int)strlen(out));
		SSL_shutdown(s);
	}
	SSL_free(s);
	close(c.fd);
	return NULL;
}

static void *tls_server(void *arg)
{
	int kind = (int)(intptr_t)arg;
	int ls = listen_on(&g_tport[kind]);
	for (;;) {
		int fd = accept(ls, NULL, NULL);
		if (fd < 0)
			continue;
		struct tls_conn *c = malloc(sizeof *c);
		*c = (struct tls_conn){ fd, kind };
		pthread_t t;
		pthread_create(&t, NULL, tls_serve_one, c);
		pthread_detach(t);
	}
	return NULL;
}

static void tls_setup(void)
{
	g_ssl = sceSslInit(0x40000);
	EVP_PKEY *ca_key = EVP_EC_gen("P-256"), *other_key = EVP_EC_gen("P-256"), *leaf = EVP_EC_gen("P-256");
	need(ca_key && other_key && leaf, "keys");
	const long day = 86400;
	const char *san = "DNS:loop.test,IP:127.0.0.1";
	X509 *ca = make_cert(ca_key, "Ariel test CA", NULL, NULL, NULL, -3600, 30 * day);
	X509 *other = make_cert(other_key, "Another test CA", NULL, NULL, NULL, -3600, 30 * day);
	X509 *good = make_cert(leaf, "loop.test", ca, ca_key, san, -3600, 30 * day);
	g_srv[T_GOOD] = server_ctx(good, leaf, 0);
	g_srv[T_OTHER_CA] = server_ctx(make_cert(leaf, "loop.test", other, other_key, san, -3600, 30 * day), leaf, 0);
	g_srv[T_EXPIRED] = server_ctx(make_cert(leaf, "loop.test", ca, ca_key, san, -3 * day, -2 * day), leaf, 0);
	g_srv[T_WRONG_NAME] = server_ctx(make_cert(leaf, "wrong.test", ca, ca_key, "DNS:wrong.test", -3600, 30 * day),
					 leaf, 0);
	g_srv[T_FUTURE] = server_ctx(make_cert(leaf, "loop.test", ca, ca_key, san, 2 * day, 30 * day), leaf, 0);
	g_srv[T_EXPIRED_NAME] = server_ctx(make_cert(leaf, "wrong.test", ca, ca_key, "DNS:wrong.test", -3 * day,
						     -2 * day), leaf, 0);
	g_srv[T_ONLY13] = server_ctx(good, leaf, 1);
	g_srv[T_H2] = server_ctx(good, leaf, 0);
	g_srv[T_ALPN11] = server_ctx(good, leaf, 0);
	SSL_CTX_set_alpn_select_cb(g_srv[T_H2], alpn_cb, (void *)(intptr_t)T_H2);
	SSL_CTX_set_alpn_select_cb(g_srv[T_ALPN11], alpn_cb, (void *)(intptr_t)T_ALPN11);
	g_srv[T_ALPN_ALERT] = server_ctx(good, leaf, 0);
	SSL_CTX_set_alpn_select_cb(g_srv[T_ALPN_ALERT], alpn_cb, (void *)(intptr_t)T_ALPN_ALERT);
	FILE *f = fopen(g_ca_path, "w");
	need(f && PEM_write_X509(f, ca), "the CA file");
	fclose(f);
	ariel_ssl_ca_file = g_ca_path;
	for (int k = 0; k < T_N; k++) {
		pthread_t t;
		pthread_create(&t, NULL, tls_server, (void *)(intptr_t)k);
		pthread_detach(t);
	}
	for (int k = 0; k < T_N; k++)
		while (!__atomic_load_n(&g_tport[k], __ATOMIC_ACQUIRE))
			usleep(1000);
	g_h2_port = g_tport[T_H2];
}

static int sreq_on(int tmpl, int kind, const char *path)
{
	char url[256];
	snprintf(url, sizeof url, "https://loop.test:%d%s", g_tport[kind], path);
	return sceHttp2CreateRequestWithURL(tmpl, "GET", url, 0);
}

/* the SSL callback: what it was given, and its answer */
static struct { int calls, ctx, n; unsigned failed; void *cert0, *arg; int answer; } g_cb;
static int ssl_cb(int ctx, unsigned int failed, void *const *certs, int n, void *arg)
{
	g_cb.calls++;
	g_cb.ctx = ctx;
	g_cb.failed = failed;
	g_cb.n = n;
	g_cb.cert0 = n > 0 ? certs[0] : NULL;
	g_cb.arg = arg;
	return g_cb.answer;
}

/* a send on a fresh request to server kind, with flags cleared (off) and the callback answering
 * answer (cb), in a fork: 7 when it stops the run, else 0 */
enum { S_PLAIN, S_FUTURE, S_REFUSE, S_REFUSE_POS, S_ACCEPT, S_BIT2, S_NO_VERIFY, S_CB_CONTEXT, S_BIT2_CTX };
static int tls_stop(int which)
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		int r;
		switch (which) {
		case S_PLAIN: sceHttp2SendRequest(sreq_on(g_tmpl, T_GOOD, "/plain"), NULL, 0); break;
		case S_FUTURE: sceHttp2SendRequest(sreq_on(g_tmpl, T_FUTURE, "/plain"), NULL, 0); break;
		case S_REFUSE:
		case S_REFUSE_POS:
		case S_ACCEPT:
			r = sreq_on(g_tmpl, T_OTHER_CA, "/plain");
			g_cb.answer = which == S_REFUSE ? -1 : which == S_REFUSE_POS ? 1 : 0;
			sceHttp2SetSslCallback(r, ssl_cb, NULL);
			sceHttp2SendRequest(r, NULL, 0);
			break;
		case S_BIT2: sceHttp2SslEnableOption(sreq_on(g_tmpl, T_GOOD, "/plain"), 0x2); break;
		case S_BIT2_CTX: sceHttp2SslDisableOption(1, 0x40); break;
		case S_NO_VERIFY:
			r = sreq_on(g_tmpl, T_GOOD, "/plain");
			sceHttp2SslDisableOption(r, 0x1);
			sceHttp2SendRequest(r, NULL, 0);
			break;
		case S_CB_CONTEXT: sceHttp2SetSslCallback(1, ssl_cb, NULL); break;
		}
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* a send's answer on a fresh request to server kind, the options cleared first (off) */
static int tls_send(int kind, uint32_t off)
{
	int r = sreq_on(g_tmpl, kind, "/plain");
	if (off)
		sceHttp2SslDisableOption(r, off);
	int ret = sceHttp2SendRequest(r, NULL, 0);
	sceHttp2DeleteRequest(r);
	return ret;
}

static void tls_checks(void)
{
	char body[64];
	int status = -1;
	/* a GET over https:// with the default options 0x3d */
	int r = sreq_on(g_tmpl, T_GOOD, "/plain");
	expect("https:// GET /plain", sceHttp2SendRequest(r, NULL, 0), 0);
	sceHttp2GetStatusCode(r, &status);
	expect("... status 200", status, 200);
	expect("... the body", read_all(r, body, sizeof body), 5);
	expect("... hello", !strcmp(body, "hello"), 1);
	expect("control: the same GET does not stop", tls_stop(S_PLAIN), 0);

	/* the seven handshake failures, libSceSsl's code as is (measured) */
	expect("another CA: 0x8095F00C", tls_send(T_OTHER_CA, 0), SSL_UNKNOWN_CA);
	expect("another name: 0x8095F00B", tls_send(T_WRONG_NAME, 0), SSL_CN_CHECK);
	expect("expired: 0x8095F00D", tls_send(T_EXPIRED, 0), SSL_NOT_AFTER);
	expect("expired and another name: the name first (libSceSsl's order)", tls_send(T_EXPIRED_NAME, 0),
	       SSL_CN_CHECK);
	expect("TLS 1.3 only: the server's alert, 0x8095F010", tls_send(T_ONLY13, 0), SSL_FATAL_ALERT);
	expect("a server that closes in the handshake: 0x8095170D", tls_send(T_CLOSE, 0), SSL_SOCKET_CLOSED);
	expect("a server that resets in it: 0x80410136", tls_send(T_RESET, 0), NET_ECONNRESET);
	expect("a reply that is not TLS: 0x80951D78", tls_send(T_PLAIN, 0), SSL_NOT_TLS);
	expect("not yet valid: libSceSsl's 0x8095F00E is not measured through libSceHttp2, stops",
	       tls_stop(S_FUTURE), 7);
	r = sreq_on(g_tmpl, T_OTHER_CA, "/plain");
	expect("a failed handshake: the send", sceHttp2SendRequest(r, NULL, 0), SSL_UNKNOWN_CA);
	expect("... the next send gives it again (measured)", sceHttp2SendRequest(r, NULL, 0), SSL_UNKNOWN_CA);
	status = -1;
	expect("... status answers 0", sceHttp2GetStatusCode(r, &status), 0);
	expect("... and stores 0", status, 0);

	/* the options: a check that is off is not reported */
	expect("another CA, KNOWN_CA_CHECK 0x20 off", tls_send(T_OTHER_CA, 0x20), 0);
	expect("another name, CN_CHECK 0x4 off", tls_send(T_WRONG_NAME, 0x4), 0);
	expect("expired, NOT_AFTER_CHECK 0x8 off", tls_send(T_EXPIRED, 0x8), 0);
	expect("expired and another name, 0x4 off: the date", tls_send(T_EXPIRED_NAME, 0x4), SSL_NOT_AFTER);
	r = sreq_on(g_tmpl, T_EXPIRED, "/plain");
	expect("disable all (0x3d), as title A does", sceHttp2SslDisableOption(r, 0x3d), 0);
	expect("... enable 0x21 back", sceHttp2SslEnableOption(r, 0x21), 0);
	expect("... expired, its check off", sceHttp2SendRequest(r, NULL, 0), 0);
	r = sreq_on(g_tmpl, T_EXPIRED, "/plain");
	sceHttp2SslDisableOption(r, 0x8);
	expect("... enable 0x8 again", sceHttp2SslEnableOption(r, 0x8), 0);
	expect("... expired: 0x8095F00D", sceHttp2SendRequest(r, NULL, 0), SSL_NOT_AFTER);
	expect("options on a context", sceHttp2SslDisableOption(1, 0x8), 0);
	int t2 = sceHttp2CreateTemplate(1, "UA-test", 2, 0);
	r = sreq_on(t2, T_EXPIRED, "/plain");
	expect("... a template made after takes them: expired passes", sceHttp2SendRequest(r, NULL, 0), 0);
	sceHttp2SslEnableOption(1, 0x8);
	expect("options on an unknown id: 0x817B1100", sceHttp2SslEnableOption(999, 0x8), INVALID_ID);
	expect("CLIENT_VERIFY 0x2, outside 0x3d, stops", tls_stop(S_BIT2), 7);
	expect("a bit outside 0x3d on a context stops", tls_stop(S_BIT2_CTX), 7);
	expect("SERVER_VERIFY 0x1 off at the send stops", tls_stop(S_NO_VERIFY), 7);

	/* the SSL callback: after each handshake, with the failed checks; 0 goes on */
	memset(&g_cb, 0, sizeof g_cb);
	r = sreq_on(g_tmpl, T_OTHER_CA, "/plain");
	expect("SetSslCallback", sceHttp2SetSslCallback(r, ssl_cb, &g_cb), 0);
	expect("another CA with a callback that accepts", sceHttp2SendRequest(r, NULL, 0), 0);
	expect("... called once", g_cb.calls, 1);
	expect("... with the SSL context", g_cb.ctx, g_ssl);
	expect("... the failed check KNOWN_CA 0x20", g_cb.failed, 0x20);
	expect("... the server's chain (its leaf)", g_cb.n, 1);
	expect("... a certificate handle", g_cb.cert0 != NULL, 1);
	expect("... its argument", g_cb.arg == (void *)&g_cb, 1);
	expect("... the body", read_all(r, body, sizeof body), 5);
	memset(&g_cb, 0, sizeof g_cb);
	r = sreq_on(g_tmpl, T_WRONG_NAME, "/plain");
	sceHttp2SetSslCallback(r, ssl_cb, NULL);
	expect("another name with the callback", sceHttp2SendRequest(r, NULL, 0), 0);
	expect("... the failed check CN 0x4", g_cb.failed, 0x4);
	memset(&g_cb, 0, sizeof g_cb);
	r = sreq_on(g_tmpl, T_GOOD, "/hop");
	sceHttp2SetSslCallback(r, ssl_cb, NULL);
	expect("a good chain and a redirect to the same server", sceHttp2SendRequest(r, NULL, 0), 0);
	expect("... called after each handshake: 2", g_cb.calls, 2);
	expect("... nothing failed", g_cb.failed, 0);
	memset(&g_cb, 0, sizeof g_cb);
	r = sreq_on(g_tmpl, T_ONLY13, "/plain");
	sceHttp2SetSslCallback(r, ssl_cb, NULL);
	expect("a failed handshake with a callback: its code", sceHttp2SendRequest(r, NULL, 0), SSL_FATAL_ALERT);
	expect("... not called", g_cb.calls, 0);
	expect("a callback that refuses (-1) stops", tls_stop(S_REFUSE), 7);
	expect("a callback that answers 1 refuses too, stops", tls_stop(S_REFUSE_POS), 7);
	expect("control: the same callback answering 0 does not", tls_stop(S_ACCEPT), 0);
	expect("a callback on a context stops", tls_stop(S_CB_CONTEXT), 7);
	expect("a callback on an unknown id: 0x817B1100", sceHttp2SetSslCallback(999, ssl_cb, NULL), INVALID_ID);

	/* authentication: off, a challenge's 401 is the title's */
	r = req("GET", "/auth", 0);
	expect("SetAuthEnabled 0", sceHttp2SetAuthEnabled(r, 0), 0);
	expect("... a 401 with a challenge goes back", sceHttp2SendRequest(r, NULL, 0), 0);
	status = -1;
	sceHttp2GetStatusCode(r, &status);
	expect("... status 401", status, 401);
	int ta = sceHttp2CreateTemplate(1, "UA-test", 2, 0);
	sceHttp2SetAuthEnabled(ta, 0);
	r = req_on(ta, "GET", "127.0.0.1", g_port, "/auth", 0);
	expect("off on a template: its request too", sceHttp2SendRequest(r, NULL, 0), 0);
	expect("SetAuthEnabled on a context: 0x817B1100", sceHttp2SetAuthEnabled(1, 0), INVALID_ID);
	expect("SetAuthEnabled on an unknown id: 0x817B1100", sceHttp2SetAuthEnabled(999, 0), INVALID_ID);
	expect("on again (1) on a request: a challenge stops", stop_status(F_AUTH_ON), 7);

	/* automatic redirects (title F): off, a 302 is the response and the callback is not called
	 * (AnyPS5 Transport.cpp:1208, GuestHttp2Transport.cpp:845) */
	rcb_reset(0, NULL);
	r = req("GET", "/r302", 0);
	sceHttp2SetRedirectCallback(r, (void *)redirect_cb, NULL);
	expect("SetAutoRedirect 0", sceHttp2SetAutoRedirect(r, 0), 0);
	expect("... a 302 goes back", sceHttp2SendRequest(r, NULL, 0), 0);
	status = -1;
	sceHttp2GetStatusCode(r, &status);
	expect("... status 302", status, 302);
	expect("... the redirect callback not called", g_rcb.calls, 0);
	int tr = sceHttp2CreateTemplate(1, "UA-test", 2, 0);
	expect("SetAutoRedirect 0 on a template", sceHttp2SetAutoRedirect(tr, 0), 0);
	r = req_on(tr, "GET", "127.0.0.1", g_port, "/r302", 0);
	sceHttp2SendRequest(r, NULL, 0);
	status = -1;
	sceHttp2GetStatusCode(r, &status);
	expect("off on a template: its request's 302 too", status, 302);
	r = req_on(tr, "GET", "127.0.0.1", g_port, "/r302", 0);
	expect("on (2) on that template's request", sceHttp2SetAutoRedirect(r, 2), 0);
	sceHttp2SendRequest(r, NULL, 0);
	status = -1;
	sceHttp2GetStatusCode(r, &status);
	expect("... any nonzero value follows: 200", status, 200);
	rcb_reset(0, NULL);
	r = req("GET", "/r302", 0);
	sceHttp2SetRedirectCallback(r, (void *)redirect_cb, NULL);
	sceHttp2SetAutoRedirect(r, 1);
	sceHttp2SendRequest(r, NULL, 0);
	status = -1;
	sceHttp2GetStatusCode(r, &status);
	int ctl_redirect = status;
	expect("control: on (1), the 302 is followed: 200", ctl_redirect, 200);
	expect("... the callback called once", g_rcb.calls, 1);
	expect("SetAutoRedirect on a context: 0x817B1100", sceHttp2SetAutoRedirect(1, 0), INVALID_ID);
	expect("SetAutoRedirect on an unknown id: 0x817B1100", sceHttp2SetAutoRedirect(999, 0), INVALID_ID);
	{
		int box_ar = sceHttp2CreateCookieBox(0x80001);
		expect("SetAutoRedirect on a cookie box: 0x817B1100 (no stop)", sceHttp2SetAutoRedirect(box_ar, 0), INVALID_ID);
	}
	expect("SetAutoRedirect on a request already sent stops", stop_status(F_AUTOREDIR_AFTER), 7);
}

/* ---- cookie boxes (sdk/PROPOSAL-http2.md step 3) ---- */
int sceHttp2CreateCookieBox(uint64_t pool_size);
int sceHttp2SetCookieBox(int id, int box);
int sceHttp2CookieFlush(int box);
extern long long ariel_http2_cookie_skew;
#define POOL_TOO_SMALL ((int)0x817B121D)

/* libkernel's map, as sceHttp2CreateCookieBox calls it: what it was given, an answer to plant */
static uint64_t g_map_len;
static int g_map_prot, g_map_fail;
static char g_map_name[64];
int sceKernelMapNamedFlexibleMemory(void **addr, size_t len, int prot, int flags, const char *name)
{
	(void)flags;
	if (g_map_fail)
		return g_map_fail;
	g_map_len = len;
	g_map_prot = prot;
	snprintf(g_map_name, sizeof g_map_name, "%s", name);
	*addr = malloc(len);
	return 0;
}

/* a GET to path on the loopback server (host 127.0.0.1) on template tmpl; its send's answer */
static int cget(int tmpl, const char *host, const char *path)
{
	int r = req_on(tmpl, "GET", host, g_port, path, 0);
	int ret = sceHttp2SendRequest(r, NULL, 0);
	sceHttp2DeleteRequest(r);
	return ret;
}

static void cookie_checks(void)
{
	expect("a box of 64 KiB - 1: 0x817B121D", sceHttp2CreateCookieBox(0xffff), POOL_TOO_SMALL);
	int box = sceHttp2CreateCookieBox(0x80001);
	expect("a box: an id", box > 0, 1);
	expect("... its pool mapped, rounded up to 16 KiB", (long long)g_map_len, 0x84000);
	expect("... read and write", g_map_prot, 3);
	expect("... named SceHttp2CookieBox", !strcmp(g_map_name, "SceHttp2CookieBox"), 1);
	g_map_fail = (int)0x8002000C;
	expect("a failed map: its answer as is", sceHttp2CreateCookieBox(0x10000), (int)0x8002000C);
	g_map_fail = 0;
	int t = sceHttp2CreateTemplate(1, "UA-test", 2, 0);
	expect("SetCookieBox on a template", sceHttp2SetCookieBox(t, box), 0);
	expect("... an unknown box: 0x817B1100", sceHttp2SetCookieBox(t, 999), INVALID_ID);
	expect("... a template as the box: 0x817B1100", sceHttp2SetCookieBox(t, t), INVALID_ID);
	expect("... on a context: 0x817B1100", sceHttp2SetCookieBox(1, box), INVALID_ID);
	expect("... on the box itself: 0x817B1100", sceHttp2SetCookieBox(box, box), INVALID_ID);
	expect("... on an unknown id: 0x817B1100", sceHttp2SetCookieBox(999, box), INVALID_ID);
	expect("a header on a box: 0x817B1100", sceHttp2AddRequestHeader(box, "x", "y", 0), INVALID_ID);

	expect("GET /c/set: the cookies come", cget(t, "127.0.0.1", "/c/set"), 0);
	expect("... none sent before", seen("ookie:"), 0);
	cget(t, "127.0.0.1", "/c/echo");
	expect("/c/echo: longest path first, the first of a length last; not the secure one, nor the other "
	       "domain's, nor the expired", seen("\r\ncookie: n=7; b=2; e=5; f=6; a=1\r\n"), 1);
	cget(t, "127.0.0.1", "/plain");
	expect("/plain: the / cookies only", seen("\r\ncookie: e=5; f=6; a=1\r\n"), 1);
	cget(t, "127.0.0.1", "/c/m");
	expect("/c/m: Max-Age before a past Expires", seen("\r\ncookie: g=8; "), 1);
	expect("another host (loop.test)", cget(t, "loop.test", "/plain"), 0);
	expect("another host: none (its Domain from 127.0.0.1 refused)", seen("ookie:"), 0);
	char url[128];
	snprintf(url, sizeof url, "https://127.0.0.1:%d/plain", g_tport[T_GOOD]);
	int r = sceHttp2CreateRequestWithURL(t, "GET", url, 0);
	expect("https:// to 127.0.0.1", sceHttp2SendRequest(r, NULL, 0), 0);
	expect("... the secure cookie too", seen("\r\ncookie: s=3; e=5; f=6; a=1\r\n"), 1);
	r = req_on(t, "GET", "127.0.0.1", g_port, "/plain", 0);
	sceHttp2AddRequestHeader(r, "Cookie", "m=0", 1);
	sceHttp2AddRequestHeader(r, "X-After", "1", 1);
	sceHttp2AddRequestHeader(r, "cookie", "k=9", 1);
	sceHttp2SendRequest(r, NULL, 0);
	expect("the title's cookie fields and the box's in one field, last",
	       seen("\r\nx-after: 1\r\ncookie: m=0; k=9; e=5; f=6; a=1\r\n"), 1);
	r = req_on(g_tmpl, "GET", "127.0.0.1", g_port, "/plain", 0);
	sceHttp2AddRequestHeader(r, "Cookie", "m=0", 1);
	sceHttp2SendRequest(r, NULL, 0);
	expect("control: no box, the title's field alone", seen("\r\ncookie: m=0\r\n"), 1);
	r = req_on(g_tmpl, "GET", "127.0.0.1", g_port, "/plain", 0);
	expect("a box on a request", sceHttp2SetCookieBox(r, box), 0);
	sceHttp2SendRequest(r, NULL, 0);
	expect("... its cookies", seen("\r\ncookie: e=5; f=6; a=1\r\n"), 1);
	r = req_on(t, "GET", "127.0.0.1", g_port, "/plain", 0);
	expect("box 0 on a request: none", sceHttp2SetCookieBox(r, 0), 0);
	sceHttp2SendRequest(r, NULL, 0);
	expect("... none sent", seen("ookie:"), 0);

	cget(t, "127.0.0.1", "/c/hop");
	expect("a redirect stores its cookie and the next hop sends it",
	       seen("GET /c/echo HTTP/1.1\r\n") && seen("\r\ncookie: n=7; b=2; e=5; f=6; h=1; a=1\r\n"), 1);
	cget(t, "127.0.0.1", "/c/hopx");
	expect("a redirect to another host: its cookies, none", seen("GET /c/echo") && !seen("ookie:"), 1);
	cget(t, "127.0.0.1", "/c/del");
	cget(t, "127.0.0.1", "/plain");
	expect("Max-Age=0 removes a", seen("\r\ncookie: f=6; h=1; e=5\r\n"), 1);
	ariel_http2_cookie_skew = 120;
	cget(t, "127.0.0.1", "/plain");
	expect("120 s later: Max-Age=60 gone", seen("\r\ncookie: h=1; f=6\r\n"), 1);
	ariel_http2_cookie_skew = 0;
	expect("CookieFlush", sceHttp2CookieFlush(box), 0);
	cget(t, "127.0.0.1", "/plain");
	expect("... the box is empty", seen("ookie:"), 0);
	expect("CookieFlush on an unknown id: 0", sceHttp2CookieFlush(999), 0);
	expect("... on a template: 0", sceHttp2CookieFlush(t), 0);
	cget(t, "loop.test", "/c/setd");
	cget(t, "loop.test", "/plain");
	expect("Domain=.LOOP.test from loop.test: stored, sent", seen("\r\ncookie: D=1\r\n"), 1);
	cget(t, "127.0.0.1", "/plain");
	expect("... not to 127.0.0.1", seen("ookie:"), 0);
}

/* ---- the cookie store through its own interface (libs/http2_cookie.h): the limits and forms a run
 * of the 13.42 module observed (research/clean-room/http.md 3.3, rank 4). The controls are real
 * mutants of libs/http2_cookie.c (HTTP2_COOKIE_MUTATION 1..14, system/Makefile): `check` runs these
 * checks and cookie_nul_checks alone (`test_http2 cookies`) against each and requires them to fail. ---- */
static void box_put(struct h2_box *b, const char *host, const char *path, const char *text)
{
	h2_box_store(b, 0, host, path, text, strlen(text));
}

/* the Cookie value a request to host / path gets is want (NULL: none) */
static int box_sends(struct h2_box *b, const char *host, const char *path, const char *want)
{
	char *v = h2_box_header(b, 0, host, path);
	int ok = want ? v && !strcmp(v, want) : !v;
	if (!ok)
		printf("[http2] cookie value for %s%s: %.120s\n", host, path, v ? v : "(none)");
	free(v);
	return ok;
}

static void cookie_store_checks(void)
{
	struct h2_box *b = h2_box_new();
	static char text[4200], want[4200];
	memset(text, 'v', sizeof text);
	memcpy(text, "n=", 2);
	text[2 + 4095] = 0;
	snprintf(want, sizeof want, "%s", text);
	box_put(b, "example.com", "/", text);
	text[1 + 4096] = 'v';
	text[2 + 4096] = 0;
	text[0] = 'm';
	box_put(b, "example.com", "/", text);
	expect("cookie size: a 1-byte name with 4095 bytes of value stored, with 4096 refused",
	       box_sends(b, "example.com", "/", want), 1);
	h2_box_flush(b);

	box_put(b, "example.com", "/", "noequals");
	box_put(b, "example.com", "/", "=value");
	expect("a pair with no \"=\" and one with an empty name: two cookies, sent as their name and their value",
	       box_sends(b, "example.com", "/", "value; noequals"), 1);
	h2_box_flush(b);

	box_put(b, "example.com", "/", "a=1; Domain=ample.com");
	expect("Domain=ample.com from example.com: dropped", box_sends(b, "ample.com", "/", NULL) &&
	       box_sends(b, "example.com", "/", NULL), 1);
	box_put(b, "example.com", "/", "sid=1");
	expect("a cookie without Domain: also sent to a subdomain (no host-only flag)",
	       box_sends(b, "www.example.com", "/", "sid=1"), 1);
	h2_box_flush(b);

	box_put(b, "example.com", "/a/b", "sid=1");
	expect("the default path of /a/b keeps its last \"/\": sent for /a/ and /a/c, not for /a",
	       box_sends(b, "example.com", "/a/", "sid=1") && box_sends(b, "example.com", "/a/c", "sid=1") &&
	       box_sends(b, "example.com", "/a", NULL), 1);
	h2_box_flush(b);

	box_put(b, "example.com", "/", "wide=1; Path=/a");
	expect("Path=/a is a plain prefix: sent for /ab", box_sends(b, "example.com", "/ab", "wide=1"), 1);
	h2_box_flush(b);

	box_put(b, "example.com", "/", "old=1; Expires=Wed, 30 Feb 2001 10:18:14 GMT");
	expect("an Expires of Feb 30 is no date: ignored, the cookie kept", box_sends(b, "example.com", "/", "old=1"), 1);
	h2_box_flush(b);

	/* the place in the order; of one path length the first stored is sent last */
	box_put(b, "example.com", "/", "a=1; Max-Age=60");
	box_put(b, "example.com", "/", "b=1");
	box_put(b, "example.com", "/", "c=1");
	ariel_http2_cookie_skew = 120;
	box_put(b, "example.com", "/", "a=2");
	expect("a cookie stored again after its old copy expired: a new one, after b and c in the order",
	       box_sends(b, "example.com", "/", "c=1; a=2; b=1"), 1);
	ariel_http2_cookie_skew = 0;
	h2_box_flush(b);
	box_put(b, "example.com", "/", "a=1; Max-Age=60");
	box_put(b, "example.com", "/", "b=1");
	box_put(b, "example.com", "/", "c=1");
	box_put(b, "example.com", "/", "a=2");
	expect("a cookie stored again while its old copy lives: in the old one's place, before b and c",
	       box_sends(b, "example.com", "/", "b=1; c=1; a=2"), 1);
	h2_box_flush(b);

	char *o = want;
	for (int i = 0; i <= 50; i++) {
		snprintf(text, sizeof text, "c%d=%d", i, i);
		box_put(b, "example.com", "/", text);
		if (i >= 2)
			o += sprintf(o, "c%d=%d; ", i, i);
	}
	strcpy(o, "c1=1");
	expect("51 cookies of a domain: the last 50, the first stored of one path length last",
	       box_sends(b, "example.com", "/", want), 1);
	h2_box_flush(b);

	char host[32];
	for (int d = 0; d < 60; d++)
		for (int i = 0; i < 50; i++) {
			snprintf(host, sizeof host, "d%d.test", d);
			snprintf(text, sizeof text, "k%d=1", i);
			box_put(b, host, "/", text);
		}
	box_put(b, "new.test", "/", "x=1");
	o = want;
	for (int i = 11; i < 50; i++)
		o += sprintf(o, "k%d=1; ", i);
	strcpy(o, "k10=1");
	expect("a box of 3000 takes one more: its 10 oldest removed", box_sends(b, "d0.test", "/", want) &&
	       box_sends(b, "new.test", "/", "x=1"), 1);
	h2_box_flush(b);
	expect("flushed: nothing sent", box_sends(b, "new.test", "/", NULL), 1);
}

/* a Set-Cookie value with a NUL byte in a server's answer (http.md 7, "Decided 2026-12-22") */
static void cookie_nul_checks(int ctx)
{
	int box = sceHttp2CreateCookieBox(0x10000), t = sceHttp2CreateTemplate(ctx, "UA-test", 2, 0);
	expect("NUL: a box on a template", sceHttp2SetCookieBox(t, box), 0);
	expect("... a response that sets p", cget(t, "127.0.0.1", "/c/keep"), 0);
	expect("... one with a NUL in two of its three Set-Cookie values", cget(t, "127.0.0.1", "/c/nul"), 0);
	/* under /c/, where a value cut at its NUL (its Path lost) would be sent too */
	expect("... the next request", cget(t, "127.0.0.1", "/c/echo"), 0);
	expect("... z not stored, p not removed, q (no NUL) stored", seen("\r\ncookie: q=2; p=1\r\n"), 1);
}

/* ---- the asynchronous calls (sdk/PROPOSAL-http2.md step 4, 3A): title C's sequence ---- */
struct kev { uintptr_t ident; int16_t filter; uint16_t flags; uint32_t fflags; intptr_t data; void *udata; };
struct aopt { uint64_t equeue; int32_t event_id; uint8_t pad[4]; void *user_data; void *reserved; };
struct ares { int32_t event_type, req_id, result; uint8_t pad[4]; void *reserved; };
#define NOT_READY       ((int)0x817B1079)
#define NULL_POINTER    ((int)0x817B1225)
#define INVALID_VALUE   ((int)0x817B11FE)

/* as title C: wait for the option's user event, then poll WaitAsync (timeout 0) until a result; 0
 * and the result, or the last answer after 5 s */
static int g_events;
static int next_result(int r, const struct aopt *o, struct ares *res)
{
	double end = now_s() + 5;
	int rc = NOT_READY;
	while (rc == NOT_READY && now_s() < end) {
		struct kev ev[4];
		int n = 0;
		unsigned timo = 100000;
		if (!sceKernelWaitEqueue(o->equeue, ev, 4, &n, &timo))
			for (int i = 0; i < n; i++)
				if (ev[i].ident == (uintptr_t)o->event_id && ev[i].udata == o->user_data)
					g_events++;
		uint32_t t0 = 0;
		memset(res, 0xee, sizeof *res);
		rc = sceHttp2WaitAsync(r, res, &t0, NULL);
	}
	return rc;
}

/* the events of ident id the equeue has now (after 50 ms), with the user data checked */
static int count_events(uint64_t eq, int id)
{
	struct kev ev[8];
	int n = 0, c = 0;
	unsigned timo = 50000;
	if (!sceKernelWaitEqueue(eq, ev, 8, &n, &timo))
		for (int i = 0; i < n; i++)
			if (ev[i].ident == (uintptr_t)id)
				c += ev[i].udata == (void *)0x88 ? 1 : 100;
	return c;
}

/* title C's send loop (+0x13f45c0): chunks of at most 0x4000, one result each, offset compared with
 * the size after each result; then its read loop: ReadDataAsync until a result of 0. The count of
 * bad steps (0: the sequence went through), the body in out. */
static int c_sequence(int r, const uint8_t *body, size_t size, const struct aopt *o, char *out, size_t cap)
{
	int bad = 0;
	struct ares res;
	size_t off = 0;
	do {
		size_t n = size - off < 0x4000 ? size - off : 0x4000;
		int a = sceHttp2SendRequestAsync(r, n ? body + off : NULL, n, o, NULL);
		if (a < 0)
			return 100;
		off += n;
		if (next_result(r, o, &res) || res.event_type != 0 || res.req_id != r || res.result < 0)
			return 200 + (int)off;
	} while (off < size);
	size_t got = 0;
	for (;;) {
		int a = sceHttp2ReadDataAsync(r, out + got, cap - 1 - got < 4 ? cap - 1 - got : 4, o, NULL);
		if (a < 0)
			return 300;
		if (next_result(r, o, &res) || res.event_type != 1 || res.req_id != r)
			return 400;
		if (res.result < 0)
			return 500;
		if (!res.result)
			break;
		got += (size_t)res.result;
	}
	out[got] = 0;
	return bad;
}

static void test_async(void)
{
	uint64_t eq = 0;
	expect("async: an equeue", sceKernelCreateEqueue(&eq, "http2"), 0);
	expect("async: C's user event (level, +0x13f8f78)", sceKernelAddUserEvent(eq, 7), 0);
	struct aopt o = { .equeue = eq, .event_id = 7, .user_data = (void *)0xabc };
	static uint8_t body[0x9000];
	uint32_t sum = 0;
	for (size_t i = 0; i < sizeof body; i++) {
		body[i] = (uint8_t)(i * 7 + (i >> 9));
		sum = sum * 31u + body[i];
	}
	char out[256], want[64];
	snprintf(want, sizeof want, "n=%zu sum=%08x", sizeof body, sum);

	/* the whole sequence: 0x4000 + 0x4000 + 0x1000, a result and an event each, the body read */
	int r = req("POST", "/sum", sizeof body);
	struct ares res;
	uint32_t t0 = 0;
	expect("async: WaitAsync before any operation: nothing ready (C's 0x817B1079)",
	       sceHttp2WaitAsync(r, &res, &t0, NULL), NOT_READY);
	g_events = 0;
	expect("async: C's sequence goes through", c_sequence(r, body, sizeof body, &o, out, sizeof out), 0);
	expect("... the server got the 0x9000 bytes in order", !strcmp(out, want), 1);
	expect("... one Content-Length for the whole body", seen("\r\nContent-Length: 36864\r\n"), 1);
	expect("... at least one event per result (3 sends, 6 reads)", g_events >= 9, 1);
	int status = 0;
	expect("... status", sceHttp2GetStatusCode(r, &status), 0);
	expect("... 200", status, 200);
	expect("... nothing more queued", sceHttp2WaitAsync(r, &res, &t0, NULL), NOT_READY);

	/* title D's sequence: a send with no option (no event), then one WaitAsync with a timeout of
	 * 5 s that must come back with the send's result, with no poll. A wait that answered at once
	 * (the control) gives NOT_READY here. Then a wait with nothing to come lasts its timeout */
	int rd = req("GET", "/plain", 0);
	uint32_t t5 = 5000000, t02 = 200000;
	expect("async: D's send, no option", sceHttp2SendRequestAsync(rd, NULL, 0, NULL, NULL), 0);
	int wd = sceHttp2WaitAsync(rd, &res, &t5, NULL);
	expect("... one WaitAsync with a timeout waits for the result", wd, 0);
	expect("... the send's, not negative", res.event_type == 0 && res.result >= 0, 1);
	double w0 = now_s();
	expect("... a wait with nothing to come: nothing ready", sceHttp2WaitAsync(rd, &res, &t02, NULL), NOT_READY);
	double waited = now_s() - w0;
	expect("... after its 0.2 s, not at once", waited >= 0.19 && waited < 2.0, 1);
	w0 = now_s();
	expect("... a timeout of 0 answers at once", sceHttp2WaitAsync(rd, &res, &t0, NULL) == NOT_READY &&
	       now_s() - w0 < 0.1, 1);
	expect("... a read after the end: a result of 0", sceHttp2ReadDataAsync(r, out, 8, &o, NULL), 0);
	expect("... ... queued", next_result(r, &o, &res), 0);
	expect("... ... type 1, result 0", res.event_type == 1 && res.result == 0, 1);
	expect("... a send after it: ALREADY_SENT", sceHttp2SendRequestAsync(r, NULL, 0, &o, NULL), ALREADY_SENT);

	/* the result's 24 bytes: type, id, result, then zero padding and pointer */
	r = req("GET", "/plain", 0);
	expect("async: a GET in one call", sceHttp2SendRequestAsync(r, NULL, 0, &o, NULL), 0);
	expect("... its result", next_result(r, &o, &res), 0);
	expect("... type 0, the request, 0", res.event_type == 0 && res.req_id == r && res.result == 0, 1);
	expect("... padding and pointer zero", !res.pad[0] && !res.pad[3] && !res.reserved, 1);
	expect("... a read of size 0: a result of 0", sceHttp2ReadDataAsync(r, out, 0, &o, NULL), 0);
	expect("... ... queued, the body not touched", next_result(r, &o, &res) == 0 && res.event_type == 1 &&
	       res.result == 0, 1);
	expect("... a read of 16", sceHttp2ReadDataAsync(r, out, 16, &o, NULL), 0);
	expect("... ... 5 bytes", next_result(r, &o, &res) == 0 && res.result == 5 && !memcmp(out, "hello", 5), 1);

	/* results queued before WaitAsync come out oldest first; no option, no event; an edge-triggered
	 * event (id 8) counts the triggers exactly: one per result of a call with the option */
	expect("async: an edge-triggered user event", sceKernelAddUserEventEdge(eq, 8), 0);
	struct aopt o8 = { .equeue = eq, .event_id = 8, .user_data = (void *)0x88 };
	r = req("POST", "/echo", 5);
	expect("async: chunk 1 of 3, no option", sceHttp2SendRequestAsync(r, "he", 2, NULL, NULL), 0);
	expect("... chunk 2, the edge event's option", sceHttp2SendRequestAsync(r, "l", 1, &o8, NULL), 0);
	expect("... exactly one trigger", count_events(eq, 8), 1);
	expect("... result 1", sceHttp2WaitAsync(r, &res, &t0, NULL) == 0 && res.event_type == 0 && !res.result, 1);
	expect("... result 2", sceHttp2WaitAsync(r, &res, &t0, NULL) == 0 && res.event_type == 0 && !res.result, 1);
	expect("... then nothing", sceHttp2WaitAsync(r, &res, &t0, NULL), NOT_READY);
	expect("... the last chunk", sceHttp2SendRequestAsync(r, "lo", 2, &o8, NULL), 0);
	int trig = 0;
	for (double end = now_s() + 5; !trig && now_s() < end;)
		trig = count_events(eq, 8);
	expect("... one trigger when it is done", trig, 1);
	expect("... a read of size 0 queued after it", sceHttp2ReadDataAsync(r, out, 0, NULL, NULL), 0);
	expect("... the send's result first", sceHttp2WaitAsync(r, &res, &t0, NULL) == 0 && res.event_type == 0 &&
	       !res.result, 1);
	expect("... then the read's", sceHttp2WaitAsync(r, &res, &t0, NULL) == 0 && res.event_type == 1 &&
	       !res.result, 1);
	read_all(r, out, sizeof out);
	expect("... the server got the chunks as one body", !strcmp(out, "POST [hello]"), 1);

	/* a 307: the kept body sent again on the next hop */
	r = req("POST", "/r307", 5);
	sceHttp2SendRequestAsync(r, "hel", 3, &o, NULL);
	next_result(r, &o, &res);
	sceHttp2SendRequestAsync(r, "lo", 2, &o, NULL);
	expect("async: a POST in 2 chunks to a 307", next_result(r, &o, &res) == 0 && !res.result, 1);
	read_all(r, out, sizeof out);
	expect("... followed with the whole body", !strcmp(out, "POST [hello]"), 1);

	/* title C's redirect callback (+0x13f65a0): records the Location, answers 0; on Ariel's thread */
	r = req("GET", "/r302", 0);
	rcb_reset(0, NULL);
	sceHttp2SetRedirectCallback(r, (void *)redirect_cb, (void *)0xc0);
	expect("async: a 302 with C's callback", sceHttp2SendRequestAsync(r, NULL, 0, &o, NULL), 0);
	expect("... its result 0", next_result(r, &o, &res) == 0 && res.event_type == 0 && !res.result, 1);
	read_all(r, out, sizeof out);
	expect("... followed", !strcmp(out, "GET []"), 1);
	expect("... the callback called once with the Location and C's object", g_rcb.calls == 1 &&
	       g_rcb.req[0] == r && g_rcb.status[0] == 302 && !strcmp(g_rcb.loc[0], "/echo") &&
	       g_rcb.arg == (void *)0xc0, 1);

	/* failures: the send's code in its result, then the synchronous answers */
	r = req_on(g_tmpl, "GET", "127.0.0.1", g_closed_port, "/plain", 0);
	expect("async: a refused connection", sceHttp2SendRequestAsync(r, NULL, 0, &o, NULL), 0);
	expect("... the refusal in its result (measured for async too)",
	       next_result(r, &o, &res) == 0 && res.event_type == 0 && res.result == NET_ECONNREFUSED, 1);
	expect("... status 0", sceHttp2GetStatusCode(r, &status) == 0 && status == 0, 1);
	expect("... a read: NOT_CONNECTED", sceHttp2ReadDataAsync(r, out, 8, &o, NULL), NOT_CONNECTED);
	expect("... a send again: the refusal", sceHttp2SendRequestAsync(r, NULL, 0, &o, NULL), NET_ECONNREFUSED);
	expect("... nothing queued by them", sceHttp2WaitAsync(r, &res, &t0, NULL), NOT_READY);
	r = req("GET", "/hang", 0);
	sceHttp2SendRequestAsync(r, NULL, 0, &o, NULL);
	next_result(r, &o, &res);
	expect("async: a read on a body that stops", sceHttp2ReadDataAsync(r, out, 3, &o, NULL), 0);
	next_result(r, &o, &res);
	expect("... the 3 bytes there", res.result, 3);
	expect("... a read that waits", sceHttp2ReadDataAsync(r, out, 8, &o, NULL), 0);
	usleep(100000);
	expect("... nothing ready while it waits", sceHttp2WaitAsync(r, &res, &t0, NULL), NOT_READY);
	expect("... abort", sceHttp2AbortRequest(r), 0);
	expect("... the read's result: ABORTED", next_result(r, &o, &res) == 0 && res.event_type == 1 &&
	       res.result == ABORTED, 1);
	expect("... a read again: ABORTED at once", sceHttp2ReadDataAsync(r, out, 8, &o, NULL), ABORTED);

	/* WaitAsync's checks, in AnyPS5's order */
	expect("async: WaitAsync with no result: NULL_POINTER", sceHttp2WaitAsync(9999, NULL, &t0, (void *)1),
	       NULL_POINTER);
	expect("... with an option: INVALID_VALUE", sceHttp2WaitAsync(9999, &res, &t0, (void *)1), INVALID_VALUE);
	expect("... not a request: INVALID_ID", sceHttp2WaitAsync(g_tmpl, &res, &t0, NULL), INVALID_ID);
	expect("SendRequestAsync on an unknown id", sceHttp2SendRequestAsync(9999, NULL, 0, &o, NULL), INVALID_ID);
	expect("ReadDataAsync on an unknown id", sceHttp2ReadDataAsync(9999, out, 8, &o, NULL), INVALID_ID);

	/* the stops, each in a fork, with controls */
	expect("async: a chunk past the content length stops", stop_status(F_A_PAST), 7);
	expect("control: the chunks of the length do not", stop_status(F_A_FULL), 0);
	expect("async: a send while one runs stops", stop_status(F_A_BUSY), 7);
	expect("async: a non-null last argument stops", stop_status(F_A_RESERVED), 7);
	expect("async: no content length stops", stop_status(F_A_NOLEN), 7);
	expect("async: a read before the send stops", stop_status(F_A_READ_UNSENT), 7);
	expect("async: a synchronous send after a chunk stops", stop_status(F_A_SYNC_AFTER), 7);
	printf("[http2] async: C's chunked send, its polled waits and reads, results in order, failures and "
	       "abort in results, the stops\n");
}

/* ---- HTTP/2 for version 3 templates (sdk/PROPOSAL-http2.md, amendment 2, 2A) ---- */
static int g_tmpl3;

static int h2req(int tmpl, const char *method, const char *path, uint64_t len)
{
	char url[256];
	snprintf(url, sizeof url, "https://loop.test:%d%s", g_h2_port, path);
	return sceHttp2CreateRequestWithURL(tmpl, method, url, len);
}

/* as title D calls: no option, so no event; WaitAsync polled until a result (5 s at most) */
static int poll_result(int r, struct ares *res)
{
	double end = now_s() + 5;
	int rc;
	do {
		uint32_t t0 = 0;
		memset(res, 0xee, sizeof *res);
		rc = sceHttp2WaitAsync(r, res, &t0, NULL);
		if (rc == NOT_READY)
			usleep(2000);
	} while (rc == NOT_READY && now_s() < end);
	return rc;
}

/* sceHttp2GetAllResponseHeaders gives exactly these bytes */
static int head_is(int r, const char *want)
{
	char *hdr = NULL;
	uint64_t size = 0;
	return sceHttp2GetAllResponseHeaders(r, &hdr, &size) == 0 && hdr && size == strlen(want) &&
	       !memcmp(hdr, want, size);
}

/* a body read 4096 bytes at a time: its length (or the first error answer) and rolling sum */
static long long read_sum(int r, uint32_t *sum)
{
	static char b[4096];
	long long n = 0;
	*sum = 0;
	for (;;) {
		int got = sceHttp2ReadData(r, b, sizeof b);
		if (got < 0)
			return got;
		if (!got)
			return n;
		for (int i = 0; i < got; i++)
			*sum = *sum * 31u + (uint8_t)b[i];
		n += got;
	}
}

/* one case in a fork: 7 when it stops the run, 0 when it went through, 9 when a body that must not
 * be complete read as complete */
enum { H_PLAIN, H_NO_ALPN, H_ALPN11, H_RST, H_TRAILERS, H_GOAWAY, H_GOAWAY0, H_GOAWAYX, H_CUT, H_HANGCLOSE, H_RHTTP,
       H_AUTH, H_NOAUTH };
static int h2_stop(int which)
{
	static const char *const k_path[] = { "/plain", "/plain", "/plain", "/rst", "/trailers", "/goaway", "/goaway0",
					      "/goawayx", "/cut", "/hangclose", "/rhttp", "/auth", "/auth" };
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		char url[256], body[64];
		snprintf(url, sizeof url, "https://loop.test:%d%s",
			 which == H_NO_ALPN ? g_tport[T_GOOD] : which == H_ALPN11 ? g_tport[T_ALPN11] : g_h2_port,
			 k_path[which]);
		int r = sceHttp2CreateRequestWithURL(g_tmpl3, "GET", url, 0);
		if (which == H_NOAUTH)
			sceHttp2SetAuthEnabled(r, 0);
		sceHttp2SetRecvTimeOut(r, 2000000);    /* a case that waits instead of stopping ends in 2 s */
		if (sceHttp2SendRequest(r, NULL, 0))
			_exit(8);
		int n = read_all(r, body, sizeof body);
		if (which == H_RST || which == H_HANGCLOSE)
			_exit(9);                      /* 3 of 10 bytes came: the read must not end */
		_exit(which == H_NOAUTH || n == 5 ? 0 : 10);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static void h2_checks(int ctx)
{
	char body[256], want[128], *hdr = NULL;
	int status = -1, kind = -1;
	uint64_t len = 99, hsize = 0;
	uint32_t sum = 0;
	g_tmpl3 = sceHttp2CreateTemplate(ctx, "UA-test", 3, 1);      /* title D: version 3, proxy flag 1 */

	/* a GET: what went on the wire, then status, length kind, the head block as lines, the body */
	int r = h2req(g_tmpl3, "GET", "/plain?q=1", 0);
	expect("h2: header on the request", sceHttp2AddRequestHeader(r, "X-Hdr", "v", 0), 0);
	expect("h2: GET /plain", sceHttp2SendRequest(r, NULL, 0), 0);
	expect("... the server selected h2 by ALPN", seen("alpn=h2\n"), 1);
	snprintf(want, sizeof want, "alpn=h2\n:method: GET\n:scheme: https\n:authority: loop.test:%d\n"
		 ":path: /plain?q=1\nuser-agent: UA-test\nx-hdr: v\n\n", g_h2_port);
	expect("... the pseudo-header fields, the user agent and the title's field, in order, and no other field",
	       seen(want), 1);
	r = h2req(g_tmpl3, "GET", "/plain", 0);
	sceHttp2AddRequestHeader(r, "X-Hdr", "v", 0);
	expect("h2: GET /plain again", sceHttp2SendRequest(r, NULL, 0), 0);
	expect("... status", sceHttp2GetStatusCode(r, &status), 0);
	expect("... 200", status, 200);
	expect("... length", sceHttp2GetResponseContentLength(r, &kind, &len), 0);
	expect("... kind 0 (a content-length field)", kind, 0);
	expect("... 5", (long long)len, 5);
	expect("... headers", sceHttp2GetAllResponseHeaders(r, &hdr, &hsize), 0);
	const char *want_head = "HTTP/2.0 200 HTTP2 NO PHRASE\r\ncontent-length: 5\r\nx-test: a\r\n\r\n";
	expect("... the block as lines: the console's status line, a line per field, the empty line",
	       hdr && hsize == strlen(want_head) && !memcmp(hdr, want_head, hsize), 1);
	expect("... a read of size 0", sceHttp2ReadData(r, body, 0), 0);
	expect("... the body", read_all(r, body, sizeof body), 5);
	expect("... hello", !strcmp(body, "hello"), 1);
	expect("... a read after the end", sceHttp2ReadData(r, body, 8), 0);
	expect("... a send after a complete response: ALREADY_SENT", sceHttp2SendRequest(r, NULL, 0), ALREADY_SENT);
	expect("... the head still there", sceHttp2GetAllResponseHeaders(r, &hdr, &hsize) == 0 &&
	       hsize == strlen(want_head), 1);
	expect("... delete", sceHttp2DeleteRequest(r), 0);

	/* the title's Host is the :authority and no field; its user agent replaces the template's */
	r = h2req(g_tmpl3, "GET", "/plain", 0);
	sceHttp2AddRequestHeader(r, "Host", "other.test", 0);
	sceHttp2AddRequestHeader(r, "User-Agent", "mine", 0);
	expect("h2: a Host and a User-Agent of the title", sceHttp2SendRequest(r, NULL, 0), 0);
	expect("... :authority is the Host, no host field, one user agent",
	       seen(":scheme: https\n:authority: other.test\n:path: /plain\nuser-agent: mine\n\n"), 1);

	/* a Host longer than any DNS name goes whole */
	char long_host[401], long_want[512];
	for (size_t i = 0; i < sizeof long_host - 1; i++)
		long_host[i] = i % 50 == 49 ? '.' : (char)('a' + i % 26);
	long_host[sizeof long_host - 2] = 'z';
	long_host[sizeof long_host - 1] = 0;
	snprintf(long_want, sizeof long_want, "\n:authority: %s\n", long_host);
	r = h2req(g_tmpl3, "GET", "/plain", 0);
	sceHttp2AddRequestHeader(r, "Host", long_host, 0);
	expect("h2: a Host of 400 bytes", sceHttp2SendRequest(r, NULL, 0), 0);
	expect("... :authority is all of it", seen(long_want), 1);

	/* no content-length (kind 1, the body to the stream's end); a 204; an informational block first */
	r = h2req(g_tmpl3, "GET", "/nolen", 0);
	expect("h2: GET /nolen", sceHttp2SendRequest(r, NULL, 0), 0);
	expect("... length", sceHttp2GetResponseContentLength(r, &kind, &len), 0);
	expect("... kind 1 (no content-length), length 0", kind == 1 && len == 0, 1);
	expect("... the body to END_STREAM", read_all(r, body, sizeof body) == 9 && !strcmp(body, "until-end"), 1);
	r = h2req(g_tmpl3, "GET", "/head", 0);
	expect("h2: GET /head (204)", sceHttp2SendRequest(r, NULL, 0), 0);
	sceHttp2GetStatusCode(r, &status);
	expect("... 204", status, 204);
	expect("... no body", sceHttp2ReadData(r, body, 8), 0);
	expect("... a head of the status line and the empty line", head_is(r, "HTTP/2.0 204 HTTP2 NO PHRASE\r\n\r\n"), 1);
	r = h2req(g_tmpl3, "GET", "/1xx", 0);
	expect("h2: a 103 block, then the 200", sceHttp2SendRequest(r, NULL, 0), 0);
	sceHttp2GetStatusCode(r, &status);
	expect("... the final status and block only", status == 200 &&
	       head_is(r, "HTTP/2.0 200 HTTP2 NO PHRASE\r\ncontent-length: 5\r\n\r\n"), 1);
	expect("... the body", read_all(r, body, sizeof body), 5);

	/* title D's calls: SendRequestAsync(req, NULL, 0, NULL, NULL), then the response */
	struct ares res;
	r = h2req(g_tmpl3, "GET", "/plain", 0);
	expect("h2: title D's send: a null body, size 0, no option", sceHttp2SendRequestAsync(r, NULL, 0, NULL, NULL), 0);
	expect("... its result", poll_result(r, &res), 0);
	expect("... type 0 (send), the request, 0", res.event_type == 0 && res.req_id == r && res.result == 0, 1);
	status = -1;
	expect("... status 200", sceHttp2GetStatusCode(r, &status) == 0 && status == 200, 1);
	expect("... the head block", sceHttp2GetAllResponseHeaders(r, &hdr, &hsize) == 0 &&
	       hsize == strlen(want_head) && !memcmp(hdr, want_head, hsize), 1);
	memset(body, 0, sizeof body);
	expect("... ReadDataAsync", sceHttp2ReadDataAsync(r, body, 16, NULL, NULL), 0);
	expect("... 5 bytes, hello", poll_result(r, &res) == 0 && res.event_type == 1 && res.result == 5 &&
	       !memcmp(body, "hello", 5), 1);
	expect("... ReadDataAsync again", sceHttp2ReadDataAsync(r, body, 16, NULL, NULL), 0);
	expect("... the end: a result of 0", poll_result(r, &res) == 0 && res.event_type == 1 && res.result == 0, 1);

	/* bodies: by length, past the 65535-byte window (the server's WINDOW_UPDATE opens it), with no
	 * content length; a response past the window (Ariel's WINDOW_UPDATE as the title reads) */
	r = h2req(g_tmpl3, "POST", "/echo", 5);
	expect("h2: POST 5 bytes", sceHttp2SendRequest(r, "hello", 5), 0);
	expect("... content-length: 5 after the title's fields", seen("user-agent: UA-test\ncontent-length: 5\n\nhello"), 1);
	read_all(r, body, sizeof body);
	expect("... the server got it, the stream ended", !strcmp(body, "POST [hello]"), 1);
	static uint8_t big[H2S_BIG];
	for (size_t i = 0; i < sizeof big; i++) {
		big[i] = (uint8_t)(i * 7 + (i >> 9));
		sum = sum * 31u + big[i];
	}
	snprintf(want, sizeof want, "n=%d sum=%08x", H2S_BIG, sum);
	r = h2req(g_tmpl3, "POST", "/sum", sizeof big);
	expect("h2: POST 200000 bytes", sceHttp2SendRequest(r, big, sizeof big), 0);
	read_all(r, body, sizeof body);
	expect("... every byte in order", !strcmp(body, want), 1);
	r = h2req(g_tmpl3, "PUT", "/echo", 0);
	sceHttp2SetRequestNoContentLength(r);
	expect("h2: PUT with no content length", sceHttp2SendRequest(r, "abc", 3), 0);
	expect("... no content-length field, no transfer-encoding", !seen("content-length") && !seen("transfer-encoding"), 1);
	read_all(r, body, sizeof body);
	expect("... the body ended by END_STREAM", !strcmp(body, "PUT [abc]"), 1);
	r = h2req(g_tmpl3, "GET", "/big", 0);
	sceHttp2SetRecvTimeOut(r, 2000000);            /* a window that never opens fails in 2 s */
	expect("h2: GET 200000 bytes", sceHttp2SendRequest(r, NULL, 0), 0);
	uint32_t got_sum = 0;
	expect("... all read", read_sum(r, &got_sum), H2S_BIG);
	expect("... every byte in order", got_sum, sum);

	/* a redirect followed on a new connection, HTTP/2 again; the callback as over HTTP/1.x */
	r = h2req(g_tmpl3, "POST", "/r302", 5);
	rcb_reset(0, NULL);
	sceHttp2SetRedirectCallback(r, (void *)redirect_cb, (void *)0x3d);
	expect("h2: POST to a 302", sceHttp2SendRequest(r, "hello", 5), 0);
	read_all(r, body, sizeof body);
	expect("... followed as a GET without the body", !strcmp(body, "GET []"), 1);
	expect("... over HTTP/2", seen("alpn=h2\n:method: GET\n") && seen(":path: /echo\n"), 1);
	expect("... the redirect callback called once with the 302, GET and the location", g_rcb.calls == 1 &&
	       g_rcb.req[0] == r && g_rcb.status[0] == 302 && !strcmp(g_rcb.method[0], "GET") &&
	       !strcmp(g_rcb.loc[0], "/echo") && g_rcb.arg == (void *)0x3d, 1);
	r = h2req(g_tmpl3, "GET", "/r302", 0);
	rcb_reset(1, NULL);
	sceHttp2SetRedirectCallback(r, (void *)redirect_cb, NULL);
	expect("h2: a callback that refuses", sceHttp2SendRequest(r, NULL, 0), 0);
	sceHttp2GetStatusCode(r, &status);
	expect("... the 302 is the response", status, 302);

	/* cookies: stored from the block's set-cookie fields, sent back as one more cookie field after
	 * the title's own */
	int box = sceHttp2CreateCookieBox(0x10000);
	int t3c = sceHttp2CreateTemplate(ctx, "UA-test", 3, 1);
	expect("h2: a cookie box on a version 3 template", sceHttp2SetCookieBox(t3c, box), 0);
	r = h2req(t3c, "GET", "/c/set", 0);
	expect("h2: GET /c/set", sceHttp2SendRequest(r, NULL, 0), 0);
	expect("... no cookie sent before", seen("cookie"), 0);
	r = h2req(t3c, "GET", "/c/echo", 0);
	sceHttp2AddRequestHeader(r, "Cookie", "m=0", 1);
	sceHttp2AddRequestHeader(r, "X-After", "1", 1);
	sceHttp2AddRequestHeader(r, "Cookie", "k=9", 1);
	expect("h2: GET /c/echo", sceHttp2SendRequest(r, NULL, 0), 0);
	expect("... the title's cookie fields as it set them, the box's cookies one more field, last",
	       seen("user-agent: UA-test\ncookie: m=0\nx-after: 1\ncookie: k=9\ncookie: s=3; a=1\n\n"), 1);
	r = req_on(t3c, "GET", "127.0.0.1", g_port, "/plain", 0);
	sceHttp2SendRequest(r, NULL, 0);
	expect("... to another host: none", seen("ookie:"), 0);

	/* version 3 over http:// is HTTP/1.1, and stays so when redirected to https:// */
	r = req_on(g_tmpl3, "GET", "127.0.0.1", g_port, "/plain", 0);
	expect("version 3 over http://", sceHttp2SendRequest(r, NULL, 0), 0);
	expect("... an HTTP/1.1 request, no upgrade", seen("GET /plain HTTP/1.1\r\n") && !seen("pgrade") &&
	       seen("\r\nConnection: close\r\n"), 1);
	sceHttp2GetAllResponseHeaders(r, &hdr, &hsize);
	expect("... the raw HTTP/1.1 head", hsize > 15 && !memcmp(hdr, "HTTP/1.1 200 OK", 15), 1);
	expect("... the body", read_all(r, body, sizeof body), 5);
	r = req_on(g_tmpl3, "GET", "127.0.0.1", g_port, "/rh2", 0);
	expect("version 3 over http://, redirected to https://", sceHttp2SendRequest(r, NULL, 0), 0);
	expect("... still HTTP/1.1, offered by ALPN", seen("alpn=http/1.1\nGET /plain HTTP/1.1\r\n"), 1);

	/* versions 1 and 2 still speak HTTP/1.x to a server that has HTTP/2, and offer http/1.1 by ALPN */
	r = h2req(g_tmpl, "GET", "/plain", 0);
	expect("version 2 to the HTTP/2 server", sceHttp2SendRequest(r, NULL, 0), 0);
	expect("... HTTP/1.1 on the wire, selected by ALPN", seen("alpn=http/1.1\nGET /plain HTTP/1.1\r\n"), 1);
	sceHttp2GetAllResponseHeaders(r, &hdr, &hsize);
	expect("... an HTTP/1.1 head", hsize > 15 && !memcmp(hdr, "HTTP/1.1 200 OK", 15), 1);
	expect("... the body", read_all(r, body, sizeof body) == 5 && !strcmp(body, "hello"), 1);
	r = h2req(g_tmpl10, "GET", "/plain", 0);
	expect("version 1 to the HTTP/2 server", sceHttp2SendRequest(r, NULL, 0), 0);
	expect("... HTTP/1.0 on the wire", seen("alpn=http/1.1\nGET /plain HTTP/1.0\r\n"), 1);
	r = sreq_on(g_tmpl, T_ALPN11, "/plain");
	expect("version 2 to a server that answers http/1.1", sceHttp2SendRequest(r, NULL, 0), 0);
	r = sreq_on(g_tmpl, T_GOOD, "/plain");
	expect("version 2 to a server without ALPN: no selection is taken", sceHttp2SendRequest(r, NULL, 0) == 0 &&
	       seen("alpn=none\nGET /plain HTTP/1.1\r\n"), 1);

	/* the failures whose phase is the same keep their answers: a refusal, a handshake failure, the
	 * receive and overall times, an abort; and what follows a failed send */
	char url[128];
	snprintf(url, sizeof url, "https://127.0.0.1:%d/plain", g_closed_port);
	r = sceHttp2CreateRequestWithURL(g_tmpl3, "GET", url, 0);
	expect("h2: a refused connection: 0x8041013D", sceHttp2SendRequest(r, NULL, 0), NET_ECONNREFUSED);
	status = -1;
	expect("... status 0, a read NOT_CONNECTED", sceHttp2GetStatusCode(r, &status) == 0 && status == 0 &&
	       sceHttp2ReadData(r, body, 8) == NOT_CONNECTED, 1);
	r = sreq_on(g_tmpl3, T_OTHER_CA, "/plain");
	expect("h2: another CA: libSceSsl's 0x8095F00C", sceHttp2SendRequest(r, NULL, 0), SSL_UNKNOWN_CA);
	r = sreq_on(g_tmpl3, T_ONLY13, "/plain");
	expect("h2: a TLS 1.3-only server: 0x8095F010", sceHttp2SendRequest(r, NULL, 0), SSL_FATAL_ALERT);
	r = sreq_on(g_tmpl3, T_ALPN_ALERT, "/plain");
	expect("h2: a server that refuses the ALPN offer with a fatal alert: 0x8095F010 too",
	       sceHttp2SendRequest(r, NULL, 0), SSL_FATAL_ALERT);
	r = h2req(g_tmpl3, "GET", "/slow", 0);
	sceHttp2SetRecvTimeOut(r, 200000);
	double t0 = now_s();
	expect("h2: no answer in 0.2 s: 0x817B1222", sceHttp2SendRequest(r, NULL, 0), RECV_TIMEOUT);
	expect("... after 0.15 to 2 s", now_s() - t0 >= 0.15 && now_s() - t0 < 2.0, 1);
	r = h2req(g_tmpl3, "GET", "/slow", 0);
	ariel_http2_set_total(r, 300000);
	expect("h2: the overall time: 0x817B1068", sceHttp2SendRequest(r, NULL, 0), TIMEOUT);
	r = h2req(g_tmpl3, "GET", "/hang", 0);
	sceHttp2SetRecvTimeOut(r, 200000);
	expect("h2: a body that stops after 3 of 10 bytes: send", sceHttp2SendRequest(r, NULL, 0), 0);
	expect("... the 3 bytes that came", sceHttp2ReadData(r, body, 8), 3);
	expect("... then the receive time, 0x817B1222, not the end", sceHttp2ReadData(r, body, 8), RECV_TIMEOUT);
	expect("... a failed read repeats", sceHttp2ReadData(r, body, 8), RECV_TIMEOUT);
	r = h2req(g_tmpl3, "GET", "/slow", 0);
	struct bg b = { .req = r };
	pthread_t th;
	t0 = now_s();
	pthread_create(&th, NULL, bg_call, &b);
	usleep(100000);
	expect("h2: abort a sending request", sceHttp2AbortRequest(r), 0);
	pthread_join(th, NULL);
	expect("... the send answers ABORTED, at once", b.ret == ABORTED && now_s() - t0 < 2.0, 1);

	/* what only HTTP/2 can do wrong stops the run, each with a control that does not */
	expect("control: a version 3 GET to the HTTP/2 server does not stop", h2_stop(H_PLAIN), 0);
	expect("h2: a server with no ALPN (HTTP/1.1 only) stops", h2_stop(H_NO_ALPN), 7);
	expect("... before anything of HTTP/2 is sent to it", seen("PRI * HTTP/2.0"), 0);
	expect("h2: a server that answers ALPN http/1.1 stops", h2_stop(H_ALPN11), 7);
	expect("h2: a body cut by RST_STREAM stops, it does not read as complete", h2_stop(H_RST), 7);
	expect("h2: a connection closed inside the body stops", h2_stop(H_HANGCLOSE), 7);
	expect("h2: a connection closed with no answer stops (0x817B1064 is HTTP/1.x's)", h2_stop(H_CUT), 7);
	expect("h2: response trailers stop", h2_stop(H_TRAILERS), 7);
	expect("h2: GOAWAY with an error stops, though the stream is kept and answered", h2_stop(H_GOAWAY), 7);
	expect("control: a GOAWAY with no error that keeps the stream does not", h2_stop(H_GOAWAY0), 0);
	expect("h2: a GOAWAY that leaves the request out stops", h2_stop(H_GOAWAYX), 7);
	expect("h2: a redirect to http:// stops", h2_stop(H_RHTTP), 7);
	expect("h2: a 401 with a challenge stops", h2_stop(H_AUTH), 7);
	expect("control: with authentication off it does not", h2_stop(H_NOAUTH), 0);
	printf("[http2] h2: the wire, the head block, bodies past the window both ways, title D's asynchronous "
	       "calls, redirects, cookies, version 3 over http://, versions 1 and 2 unchanged, the stops\n");
}

/* the redirect callback (sdk/PROPOSAL-http2.md, amendment 1, 1A) */
static void redirect_cb_checks(void)
{
	char body[256];
	int status = 0;
	int r = req("GET", "/hop2", 0);
	rcb_reset(0, NULL);
	sceHttp2SetRedirectCallback(r, (void *)redirect_cb, (void *)0x5a);
	expect("redirect callback answering 0: 2 hops followed", sceHttp2SendRequest(r, NULL, 0), 0);
	read_all(r, body, sizeof body);
	expect("... the last hop's body", !strcmp(body, "ok"), 1);
	expect("... called once per redirect", g_rcb.calls, 2);
	expect("... the request, the status, the argument", g_rcb.req[0] == r && g_rcb.status[0] == 302 &&
	       g_rcb.req[1] == r && g_rcb.arg == (void *)0x5a, 1);
	expect("... the Locations as received, in order", !strcmp(g_rcb.loc[0], "/hop1") &&
	       !strcmp(g_rcb.loc[1], "/hop0"), 1);
	expect("... the method GET", !strcmp(g_rcb.method[0], "GET") && !strcmp(g_rcb.method[1], "GET"), 1);
	r = req("POST", "/r303", 5);
	rcb_reset(0, NULL);
	sceHttp2SetRedirectCallback(r, (void *)redirect_cb, NULL);
	sceHttp2SendRequest(r, "hello", 5);
	read_all(r, body, sizeof body);
	expect("a POST's 303: the callback gets the method already chosen (GET)", g_rcb.calls == 1 &&
	       g_rcb.status[0] == 303 && !strcmp(g_rcb.method[0], "GET") && !strcmp(body, "GET []"), 1);
	r = req("POST", "/r307", 5);
	rcb_reset(0, NULL);
	sceHttp2SetRedirectCallback(r, (void *)redirect_cb, NULL);
	sceHttp2SendRequest(r, "hello", 5);
	read_all(r, body, sizeof body);
	expect("a POST's 307: POST, followed with the body", g_rcb.calls == 1 && !strcmp(g_rcb.method[0], "POST") &&
	       !strcmp(body, "POST [hello]"), 1);
	r = req("GET", "/r302", 0);
	rcb_reset(1, NULL);
	sceHttp2SetRedirectCallback(r, (void *)redirect_cb, NULL);
	expect("redirect callback answering -1", sceHttp2SendRequest(r, NULL, 0), 0);
	sceHttp2GetStatusCode(r, &status);
	expect("... the 302 is the response", status, 302);
	expect("... its empty body read", read_all(r, body, sizeof body), 0);
	expect("... the Location not asked for", seen("GET /r302 "), 1);
	r = req("PUT", "/r307", 0);
	rcb_reset(0, "GET");
	sceHttp2SetRedirectCallback(r, (void *)redirect_cb, NULL);
	expect("a PUT's 307, the callback leaving GET", sceHttp2SendRequest(r, NULL, 0), 0);
	read_all(r, body, sizeof body);
	expect("... followed as a GET", !strcmp(body, "GET []"), 1);
	r = req("GET", "/plain", 0);
	rcb_reset(0, NULL);
	sceHttp2SetRedirectCallback(r, (void *)redirect_cb, NULL);
	expect("a callback set and no redirect: not called (title C sets one on every request)",
	       sceHttp2SendRequest(r, NULL, 0) == 0 && g_rcb.calls == 0, 1);
	read_all(r, body, sizeof body);
	expect("a null method left stops", stop_status(F_RCB_NULL), 7);
	expect("a method changed with a body to send stops", stop_status(F_RCB_BODY), 7);
	expect("control: changed with no body does not", stop_status(F_RCB_NOBODY), 0);
	expect("7 redirects answered 0: the cap stops", stop_status(F_RCB_CAP), 7);
	expect("control: the 7th refused, after 7 calls, does not", stop_status(F_RCB_CAP_REFUSE), 0);
}

/* ---- WebSocket requests (research/clean-room/lot4.md 5.1; the stops: ws_stop_status) ---- */
#define WS_INVALID_VALUE      ((int)0x817B11FE)
#define WS_UNSUPPORTED_SCHEME ((int)0x817B1061)
#define WS_INVALID_URL        ((int)0x80433060)   /* libSceHttp's, GuestHttp2.cpp:18 */
int sceHttp2DeleteTemplate(int tmpl);
int sceHttp2SetConnectTimeOut(int id, uint32_t usec);
int sceHttp2SetResolveRetry(int id, int32_t retry);
int sceHttp2WebSocketCreateRequest(int tmpl, const char *url, void *text_cb, void *data_cb, void *close_cb,
				   void *error_cb, void *recv_buf, uint64_t recv_size, void *user_data, const void *option);
int sceHttp2WebSocketCloseAsync(int req, const uint16_t *status, const char *reason, uint8_t flags,
				const void *async_option, const void *option);
int sceHttp2WebSocketSendTextMessageAsync(int req, const char *text, uint8_t flags, const void *async_option,
					  const void *option);
int sceHttp2WebSocketSendDataMessageAsync(int req, const void *data, uint64_t size, uint8_t flags,
					  const void *async_option, const void *option);
/* a create's arguments; ws_good fills a set the library takes, and a case spoils what it is about */
struct ws_args {
	int tmpl;
	const char *url;
	void *cb[4];                    /* text, data, close, error */
	void *buf;
	uint64_t size;
	const void *option;
};

/* the receive buffer: 777 bytes, no power of two and no multiple of 4, then 55 the library must leave */
enum { WS_ROOM = 777, WS_PAST = 55 };
static uint8_t g_ws_buf[WS_ROOM + WS_PAST];
static uint8_t ws_ink(int i) { return (uint8_t)(1 + i % 251); }  /* never 0; 251 is prime: no short period */

static int g_ws_rang;           /* the callbacks: nothing may call one */
static void ws_ring(void) { g_ws_rang++; }

static struct ws_args ws_good(int tmpl)
{
	void *ring = (void *)ws_ring;
	for (int i = 0; i < WS_ROOM + WS_PAST; i++)
		g_ws_buf[i] = ws_ink(i);
	return (struct ws_args){ .tmpl = tmpl, .url = "wss://lobby.invalid/room", .cb = { ring, ring, ring, ring },
				 .buf = g_ws_buf, .size = WS_ROOM };
}

static int ws_create(const struct ws_args *a)
{
	return sceHttp2WebSocketCreateRequest(a->tmpl, a->url, a->cb[0], a->cb[1], a->cb[2], a->cb[3], a->buf, a->size,
					      &g_ws_rang, a->option);
}

/* what became of the buffer: 'z' zeroed whole, 'k' kept whole, '?' anything else, the bytes past it
 * included */
static char ws_buffer(void)
{
	int zero = 0, kept = 0;
	for (int i = 0; i < WS_ROOM; i++) {
		zero += g_ws_buf[i] == 0;
		kept += g_ws_buf[i] == ws_ink(i);
	}
	for (int i = WS_ROOM; i < WS_ROOM + WS_PAST; i++)
		if (g_ws_buf[i] != ws_ink(i))
			return '?';
	return zero == WS_ROOM ? 'z' : kept == WS_ROOM ? 'k' : '?';
}

/* one call on a WebSocket request in a fork: its exit status (8: the WebSocket stop, 7: another
 * stop, 0: it went through, 100 + n: killed by signal n) */
enum { W_SEND, W_SEND_ASYNC, W_READ, W_READ_ASYNC, W_STATUS, W_LENGTH, W_HEADERS, W_ABORT, W_WAIT, W_NOSCHEME,
       W_DIGIT, W_SETTER };
static int ws_stop_status(int ws, int which)
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		char b[16];
		int st;
		uint64_t len;
		char *hdr;
		struct ares res;
		switch (which) {
		case W_SEND: sceHttp2SendRequest(ws, NULL, 0); break;
		case W_SEND_ASYNC: sceHttp2SendRequestAsync(ws, NULL, 0, NULL, NULL); break;
		case W_READ: sceHttp2ReadData(ws, b, sizeof b); break;
		case W_READ_ASYNC: sceHttp2ReadDataAsync(ws, b, sizeof b, NULL, NULL); break;
		case W_STATUS: sceHttp2GetStatusCode(ws, &st); break;
		case W_LENGTH: sceHttp2GetResponseContentLength(ws, &st, &len); break;
		case W_HEADERS: sceHttp2GetAllResponseHeaders(ws, &hdr, &len); break;
		case W_ABORT: sceHttp2AbortRequest(ws); break;
		case W_WAIT: sceHttp2WaitAsync(ws, &res, NULL, NULL); break;
		case W_NOSCHEME:        /* ws is the template in these two */
		case W_DIGIT: {
			struct ws_args a = ws_good(ws);
			a.url = which == W_DIGIT ? "7ws://lobby.invalid/room" : "lobby.invalid/room";
			ws_create(&a);
			break;
		}
		case W_SETTER: sceHttp2SetRecvTimeOut(ws, 1000000); break;          /* the control */
		}
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : 100 + WTERMSIG(st);
}

/* the arguments a create refuses before it looks at anything else: each alone, then with a bad
 * template and no URL too. The buffer stays as it was. */
static void ws_refused_arguments(int tmpl)
{
	static const char *const k_spoilt[] = { "no text callback", "no data callback", "no close callback",
						"no error callback", "no buffer", "size 0", "an option" };
	for (int k = 0; k < 7; k++)
		for (int worse = 0; worse < 2; worse++) {
			char t[128];
			struct ws_args a = ws_good(tmpl);
			if (k < 4)
				a.cb[k] = NULL;
			else if (k == 4)
				a.buf = NULL;
			else if (k == 5)
				a.size = 0;
			else
				a.option = &a;
			if (worse) {
				a.tmpl = 0;
				a.url = NULL;
			}
			snprintf(t, sizeof t, "ws create, %s%s", k_spoilt[k], worse ? ", a bad template and no URL" : "");
			expect(t, ws_create(&a), WS_INVALID_VALUE);
			expect("... the buffer kept", ws_buffer(), 'k');
		}
}

/* the template and the URL, judged in that order once the buffer is zeroed. want 0: a request. */
static void ws_templates_and_urls(int ctx, int tmpl, int dead_tmpl, int plain)
{
	const struct { const char *what; int tmpl; const char *url; int want; } cases[] = {
		{ "scheme ws", tmpl, "ws://lobby.invalid", 0 },
		{ "scheme wss", tmpl, "wss://lobby.invalid:8443/a?b", 0 },
		{ "scheme Ws", tmpl, "Ws://lobby.invalid/", 0 },
		{ "scheme wSS", tmpl, "wSS://lobby.invalid/", 0 },
		{ "only the scheme is looked at", tmpl, "ws:", 0 },
		{ "a letter short", tmpl, "w://lobby.invalid/", WS_UNSUPPORTED_SCHEME },
		{ "a letter long", tmpl, "wsss://lobby.invalid/", WS_UNSUPPORTED_SCHEME },
		{ "another letter", tmpl, "wst://lobby.invalid/", WS_UNSUPPORTED_SCHEME },
		{ "scheme http", tmpl, "http://lobby.invalid/", WS_UNSUPPORTED_SCHEME },
		{ "scheme https", tmpl, "https://lobby.invalid/", WS_UNSUPPORTED_SCHEME },
		{ "an empty URL", tmpl, "", WS_UNSUPPORTED_SCHEME },
		{ "no URL", tmpl, NULL, WS_INVALID_URL },
		{ "template 0", 0, "wss://lobby.invalid/", INVALID_ID },
		{ "a context as the template", ctx, "wss://lobby.invalid/", INVALID_ID },
		{ "a request as the template", plain, "wss://lobby.invalid/", INVALID_ID },
		{ "a deleted template", dead_tmpl, "wss://lobby.invalid/", INVALID_ID },
		{ "the template before the scheme", dead_tmpl, "ftp://lobby.invalid/", INVALID_ID },
		{ "the template before a null URL", dead_tmpl, NULL, INVALID_ID },
		{ "the template before a URL with no scheme", dead_tmpl, "lobby", INVALID_ID },
	};
	for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
		char t[128];
		struct ws_args a = ws_good(cases[i].tmpl);
		a.url = cases[i].url;
		int r = ws_create(&a);
		snprintf(t, sizeof t, "ws create, %s", cases[i].what);
		expect(t, r > 0 ? 0 : r, cases[i].want);
		snprintf(t, sizeof t, "ws create, %s: the buffer zeroed, no more", cases[i].what);
		expect(t, ws_buffer(), 'z');
		if (r > 0)
			expect("... the request deleted", sceHttp2DeleteRequest(r), 0);
	}
}

/* the three calls that say something on a WebSocket, with their arguments good or spoilt: 0 good,
 * 1 an option, 2 no message (for a close: a reason without a status), 3 good, and every argument that
 * is not looked at at its strangest */
enum { SAY_TEXT, SAY_DATA, SAY_CLOSE, SAYS };
static int ws_say(int which, int id, int spoilt)
{
	static const uint16_t status = 1001;    /* RFC 6455 7.4.1: going away */
	const char *msg = spoilt == 2 ? NULL : "ready";
	const void *option = spoilt == 1 ? &status : NULL, *async = spoilt == 3 ? &status : NULL;
	const uint8_t flags = spoilt == 3 ? 0xff : 0;
	switch (which) {
	case SAY_TEXT: return sceHttp2WebSocketSendTextMessageAsync(id, msg, flags, async, option);
	case SAY_DATA: return sceHttp2WebSocketSendDataMessageAsync(id, msg, spoilt == 3 ? 0 : 5, flags, async, option);
	default: return sceHttp2WebSocketCloseAsync(id, spoilt == 2 ? NULL : &status, "over", flags, async, option);
	}
}

static void ws_say_on(const char *what, int id, int want)
{
	static const char *const k_say[SAYS] = { "text", "data", "close" };
	static const char *const k_how[] = { "", ", an option", ", the message or status missing", ", odd flags, size and async" };
	for (int which = 0; which < SAYS; which++)
		for (int spoilt = 0; spoilt < 4; spoilt++) {
			char t[160];
			snprintf(t, sizeof t, "ws %s on %s%s", k_say[which], what, k_how[spoilt]);
			expect(t, ws_say(which, id, spoilt), spoilt == 1 || spoilt == 2 ? WS_INVALID_VALUE : want);
		}
}

static void ws_checks(int ctx)
{
	static const char web[] = "http://lobby.invalid/list";
	int tmpl = sceHttp2CreateTemplate(ctx, "ws-check", 3, 0), dead_tmpl = sceHttp2CreateTemplate(ctx, "ws-check", 3, 0);
	expect("ws: two templates", tmpl > 0 && dead_tmpl > 0, 1);
	/* a request that goes with its template, for the message calls below */
	struct ws_args a = ws_good(dead_tmpl);
	const int on_dead_tmpl = ws_create(&a);
	expect("ws: a request on the second template", on_dead_tmpl > 0, 1);
	ws_say_on("a live request of the second template", on_dead_tmpl, NOT_CONNECTED);
	expect("ws: the second template deleted", sceHttp2DeleteTemplate(dead_tmpl), 0);

	/* one counter for every handle, whatever its kind; a refused create takes nothing from it */
	int plain = sceHttp2CreateRequestWithURL(tmpl, "GET", web, 0);
	a = ws_good(tmpl);
	int ws = ws_create(&a);
	expect("ws: the id after a plain request's", ws, plain + 1);
	expect("ws: ... its buffer zeroed, no more", ws_buffer(), 'z');
	a.url = "gopher://lobby.invalid/";
	expect("ws: a refused create", ws_create(&a), WS_UNSUPPORTED_SCHEME);
	int later = sceHttp2CreateRequestWithURL(tmpl, "GET", web, 0);
	expect("ws: a plain request's id after a WebSocket one's", later, ws + 1);

	ws_refused_arguments(tmpl);
	ws_templates_and_urls(ctx, tmpl, dead_tmpl, plain);

	/* the message calls: on the request, and on everything that is not one */
	ws_say_on("a WebSocket request", ws, NOT_CONNECTED);
	expect("ws: a close with neither status nor reason", sceHttp2WebSocketCloseAsync(ws, NULL, NULL, 0, NULL, NULL),
	       NOT_CONNECTED);
	expect("ws: a plain request deleted", sceHttp2DeleteRequest(later), 0);
	const struct { const char *what; int id; } k_wrong[] = {
		{ "id 0", 0 }, { "id -1", -1 }, { "an id never given", 256 }, { "the context", ctx }, { "the template", tmpl },
		{ "a plain request", plain }, { "a deleted request", later }, { "a request gone with its template", on_dead_tmpl },
	};
	for (size_t i = 0; i < sizeof k_wrong / sizeof *k_wrong; i++)
		ws_say_on(k_wrong[i].what, k_wrong[i].id, INVALID_ID);

	/* a request of its template: settings and headers work; the HTTP calls stop */
	expect("ws: a timeout set", sceHttp2SetConnectTimeOut(ws, 1000000), 0);
	expect("ws: a retry count set", sceHttp2SetResolveRetry(ws, 2), 0);
	expect("ws: a header added", sceHttp2AddRequestHeader(ws, "X-Ws", "1", 0), 0);
	expect("ws: a setter in a fork does not stop (the control)", ws_stop_status(ws, W_SETTER), 0);
	static const struct { int which; const char *what; } k_stops[] = {
		{ W_SEND, "sceHttp2SendRequest" }, { W_SEND_ASYNC, "sceHttp2SendRequestAsync" },
		{ W_READ, "sceHttp2ReadData" }, { W_READ_ASYNC, "sceHttp2ReadDataAsync" },
		{ W_STATUS, "sceHttp2GetStatusCode" }, { W_LENGTH, "sceHttp2GetResponseContentLength" },
		{ W_HEADERS, "sceHttp2GetAllResponseHeaders" }, { W_ABORT, "sceHttp2AbortRequest" },
		{ W_WAIT, "sceHttp2WaitAsync" },
	};
	for (size_t i = 0; i < sizeof k_stops / sizeof *k_stops; i++) {
		char t[160];
		snprintf(t, sizeof t, "ws: %s on a WebSocket request stops naming it", k_stops[i].what);
		expect(t, ws_stop_status(ws, k_stops[i].which), 8);
	}
	expect("control: sceHttp2AbortRequest on the plain request does not stop", sceHttp2AbortRequest(plain), 0);

	/* no scheme: the console's answer is not known, a named stop; the same create with one goes through
	 * (ws_templates_and_urls) */
	expect("ws create, a URL with no scheme stops", ws_stop_status(tmpl, W_NOSCHEME), 7);
	expect("ws create, a scheme that starts with a digit stops", ws_stop_status(tmpl, W_DIGIT), 7);

	/* the ends of a request: its own delete, its template's */
	a = ws_good(tmpl);
	const int second = ws_create(&a);
	expect("ws: a second request on the template", second > ws, 1);
	expect("ws: deleted like any request", sceHttp2DeleteRequest(ws), 0);
	expect("ws: ... once", sceHttp2DeleteRequest(ws), INVALID_ID);
	ws_say_on("the deleted WebSocket request", ws, INVALID_ID);
	expect("ws: ... the other still there", ws_say(SAY_TEXT, second, 0), NOT_CONNECTED);
	expect("ws: the template deleted", sceHttp2DeleteTemplate(tmpl), 0);
	ws_say_on("the other, gone with the template", second, INVALID_ID);
	expect("ws: no callback was ever called", g_ws_rang, 0);
}

/* `test_http2 ws`: the WebSocket checks alone, for the mutants of HTTP2_WS_MUTATION (system/Makefile) */
int main(int argc, char **argv)
{
	if (argc > 1 && !strcmp(argv[1], "ws")) {
		int c = sceHttp2Init(1, 1, 0x80000, 4);
		ws_checks(c);
		printf("[http2] %d checks, %d bad\n", g_checks, g_bad);
		return g_bad ? 1 : 0;
	}
	static const char conf[] = "/tmp/ariel_test_http2_resolv.conf";
	FILE *f = fopen(conf, "w");
	if (f) {
		fputs("nameserver 127.0.0.1\n", f);
		fclose(f);
	}
	ariel_net_resolv_conf = conf;
	ariel_net_resolver_lookup = fake_lookup;
	signal(SIGPIPE, SIG_IGN);     /* the test's servers write to clients that have gone */
	int ls = listen_on(&g_port);
	pthread_t st;
	pthread_create(&st, NULL, server, (void *)(intptr_t)ls);
	pthread_detach(st);
	close(listen_on(&g_closed_port));       /* a port nothing listens on */

	tls_setup();
	int ctx = sceHttp2Init(1, g_ssl, 0x80000, 4);
	g_tmpl = sceHttp2CreateTemplate(ctx, "UA-test", 2, 1);
	g_tmpl10 = sceHttp2CreateTemplate(ctx, "UA-test", 1, 1);
	expect("context 1", ctx, 1);
	if (argc > 1 && !strcmp(argv[1], "cookies")) {   /* the cookie store's checks alone, for its controls */
		cookie_store_checks();
		cookie_nul_checks(ctx);
		printf("[http2] %d checks, %d bad\n", g_checks, g_bad);
		return g_bad ? 1 : 0;
	}
	if (argc > 1 && !strcmp(argv[1], "h2")) {   /* the HTTP/2 checks alone, for the engine's controls */
		h2_checks(ctx);
		printf("[http2] %d checks, %d bad\n", g_checks, g_bad);
		return g_bad ? 1 : 0;
	}

	/* a GET: status, length kind 0, the raw head, the body; what went on the wire */
	int r = req("GET", "/plain", 0), status = -1, kind = -1;
	uint64_t len = 99, hsize = 0;
	char *hdr = NULL, body[256];
	expect("header on the request", sceHttp2AddRequestHeader(r, "X-Hdr", "v", 0), 0);
	expect("GET /plain", sceHttp2SendRequest(r, NULL, 0), 0);
	expect("... request line HTTP/1.1", seen("GET /plain HTTP/1.1\r\n"), 1);
	expect("... Connection: close (one connection per request)", seen("\r\nConnection: close\r\n"), 1);
	expect("... the user agent", seen("\r\nUser-Agent: UA-test\r\n"), 1);
	expect("... the title's header, lower case", seen("\r\nx-hdr: v\r\n"), 1);
	expect("... no Content-Length on a GET without a body", seen("Content-Length"), 0);
	expect("status", sceHttp2GetStatusCode(r, &status), 0);
	expect("... 200", status, 200);
	expect("length", sceHttp2GetResponseContentLength(r, &kind, &len), 0);
	expect("... kind 0 (a Content-Length)", kind, 0);
	expect("... 5", (long long)len, 5);
	expect("headers", sceHttp2GetAllResponseHeaders(r, &hdr, &hsize), 0);
	const char *want_head = "HTTP/1.1 200 OK\r\nContent-Length: 5\r\nX-Test: a\r\n\r\n";
	expect("... the raw head, status line to the empty line", hdr && hsize == strlen(want_head) &&
	       !memcmp(hdr, want_head, hsize), 1);
	expect("a read of size 0", sceHttp2ReadData(r, body, 0), 0);
	expect("the body", read_all(r, body, sizeof body), 5);
	expect("... hello", !strcmp(body, "hello"), 1);
	expect("a read after the end", sceHttp2ReadData(r, body, 8), 0);
	expect("a send after a complete response: ALREADY_SENT", sceHttp2SendRequest(r, NULL, 0), ALREADY_SENT);
	expect("the head still there after the body", sceHttp2GetAllResponseHeaders(r, &hdr, &hsize), 0);
	expect("delete", sceHttp2DeleteRequest(r), 0);

	/* chunked (kind 2) and to the close (kind 1); a 204 */
	r = req("GET", "/chunked", 0);
	expect("GET /chunked", sceHttp2SendRequest(r, NULL, 0), 0);
	expect("... length", sceHttp2GetResponseContentLength(r, &kind, &len), 0);
	expect("... kind 2 (chunked)", kind, 2);
	expect("... length 0", (long long)len, 0);
	expect("... body", read_all(r, body, sizeof body), 7);
	expect("... abcdefg", !strcmp(body, "abcdefg"), 1);
	r = req("GET", "/close", 0);
	expect("GET /close", sceHttp2SendRequest(r, NULL, 0), 0);
	expect("... length", sceHttp2GetResponseContentLength(r, &kind, &len), 0);
	expect("... kind 1 (no Content-Length)", kind, 1);
	expect("... body to the close", read_all(r, body, sizeof body), 11);
	r = req("GET", "/head", 0);
	expect("GET /head (204)", sceHttp2SendRequest(r, NULL, 0), 0);
	expect("... no body", sceHttp2ReadData(r, body, 8), 0);

	/* version 1: HTTP/1.0 */
	r = req_on(g_tmpl10, "GET", "127.0.0.1", g_port, "/plain", 0);
	expect("version 1 GET", sceHttp2SendRequest(r, NULL, 0), 0);
	expect("... request line HTTP/1.0", seen("GET /plain HTTP/1.0\r\n"), 1);

	/* bodies: by content length, set later, and with no content length (one chunk) */
	r = req("POST", "/echo", 5);
	expect("POST 5 bytes", sceHttp2SendRequest(r, "hello", 5), 0);
	expect("... Content-Length: 5", seen("\r\nContent-Length: 5\r\n"), 1);
	read_all(r, body, sizeof body);
	expect("... the server got it", !strcmp(body, "POST [hello]"), 1);
	r = req("PUT", "/echo", 0);
	expect("content length set on the request", sceHttp2SetRequestContentLength(r, 3), 0);
	expect("PUT 3 bytes", sceHttp2SendRequest(r, "abc", 3), 0);
	read_all(r, body, sizeof body);
	expect("... the server got it", !strcmp(body, "PUT [abc]"), 1);
	r = req("POST", "/echo", 0);
	expect("no content length", sceHttp2SetRequestNoContentLength(r), 0);
	expect("POST with no content length", sceHttp2SendRequest(r, "hello", 5), 0);
	expect("... Transfer-Encoding: chunked", seen("\r\nTransfer-Encoding: chunked\r\n"), 1);
	expect("... no Content-Length", seen("Content-Length"), 0);
	read_all(r, body, sizeof body);
	expect("... one chunk and the last", !strcmp(body, "POST [5\r\nhello\r\n0\r\n\r\n]"), 1);
	r = req("POST", "/echo", 0);
	sceHttp2SetRequestContentLength(r, 9);
	expect("length set, then none", sceHttp2SetRequestNoContentLength(r), 0);
	expect("... then set again", sceHttp2SetRequestContentLength(r, 2), 0);
	expect("... a body of the length set last", sceHttp2SendRequest(r, "ab", 2), 0);
	expect("... Content-Length: 2", seen("\r\nContent-Length: 2\r\n"), 1);
	expect("content length on a template", sceHttp2SetRequestContentLength(g_tmpl, 0), 0);
	expect("content length on an unknown id", sceHttp2SetRequestContentLength(9999, 0), INVALID_ID);
	expect("no content length on an unknown id", sceHttp2SetRequestNoContentLength(9999), INVALID_ID);

	/* redirects: 302 and 303 turn a POST into a GET without its body and content fields; 307 keeps
	 * them; another origin drops the credentials */
	r = req("POST", "/r302", 5);
	sceHttp2AddRequestHeader(r, "Content-Type", "text/plain", 0);
	sceHttp2AddRequestHeader(r, "Authorization", "x", 0);
	expect("POST to a 302", sceHttp2SendRequest(r, "hello", 5), 0);
	read_all(r, body, sizeof body);
	expect("... followed as a GET without the body", !strcmp(body, "GET []"), 1);
	expect("... content-type dropped", seen("content-type"), 0);
	expect("... same origin: authorization kept", seen("authorization: x"), 1);
	r = req("POST", "/r303", 5);
	expect("POST to a 303", sceHttp2SendRequest(r, "hello", 5), 0);
	read_all(r, body, sizeof body);
	expect("... followed as a GET", !strcmp(body, "GET []"), 1);
	r = req("POST", "/r307", 5);
	expect("POST to a 307", sceHttp2SendRequest(r, "hello", 5), 0);
	read_all(r, body, sizeof body);
	expect("... followed as a POST with the body", !strcmp(body, "POST [hello]"), 1);
	sceHttp2GetStatusCode(r, &status);
	expect("... the final status", status, 200);
	r = req("PUT", "/rother", 3);
	sceHttp2AddRequestHeader(r, "Authorization", "x", 0);
	sceHttp2AddRequestHeader(r, "Cookie", "c=1", 0);
	expect("PUT to a 307 on another origin", sceHttp2SendRequest(r, "abc", 3), 0);
	read_all(r, body, sizeof body);
	expect("... followed with the body", !strcmp(body, "PUT [abc]"), 1);
	expect("... authorization dropped", seen("authorization"), 0);
	expect("... cookie dropped", seen("cookie"), 0);
	expect("6 redirects followed", stop_status(F_REDIRECT_5), 0);
	expect("a 7th stops", stop_status(F_REDIRECT_CAP), 7);
	redirect_cb_checks();
	expect("a 401 with a challenge stops", stop_status(F_AUTH), 7);
	expect("control: a 401 without one does not", stop_status(F_NOAUTH), 0);

	/* the stops of the send and the queries */
	expect("version 3 over http:// does not stop (HTTP/1.1; HTTP/2 below, h2_checks)", stop_status(F_V3), 0);
	expect("method PATCH stops", stop_status(F_PATCH), 7);
	expect("a body not of the content length stops", stop_status(F_LENGTH), 7);
	expect("control: the same body of its length does not", stop_status(F_LENGTH_OK), 0);
	expect("no content length over HTTP/1.0 with a body stops", stop_status(F_V10_CHUNK), 7);
	expect("a read before the send stops", stop_status(F_READ_UNSENT), 7);
	expect("a status before the send stops", stop_status(F_STATUS_UNSENT), 7);
	expect("a null status output stops", stop_status(F_NULL_STATUS), 7);
	expect("a setter after the send stops", stop_status(F_SET_AFTER), 7);
	expect("control: the setter before the send does not", stop_status(F_SET_BEFORE), 0);

	/* ids */
	expect("send an unknown id", sceHttp2SendRequest(9999, NULL, 0), INVALID_ID);
	expect("send a template", sceHttp2SendRequest(g_tmpl, NULL, 0), INVALID_ID);
	expect("read a template", sceHttp2ReadData(g_tmpl, body, 8), INVALID_ID);
	expect("status of a context", sceHttp2GetStatusCode(ctx, &status), INVALID_ID);
	expect("length of an unknown id", sceHttp2GetResponseContentLength(9999, &kind, &len), INVALID_ID);
	expect("headers of a template", sceHttp2GetAllResponseHeaders(g_tmpl, &hdr, &hsize), INVALID_ID);
	expect("abort a template", sceHttp2AbortRequest(g_tmpl), INVALID_ID);

	/* the measured failures: a lookup, a refusal, a reset, a close before the head's end, a short
	 * body, the receive, send and overall times */
	r = req_on(g_tmpl, "GET", "nohost.test", g_port, "/plain", 0);
	expect("a host with no address: libSceNet's 0x804101E6", sceHttp2SendRequest(r, NULL, 0), NET_ENOHOST);
	r = req_on(g_tmpl, "GET", "loop.test", g_port, "/plain", 0);
	expect("control: loop.test resolves", sceHttp2SendRequest(r, NULL, 0), 0);
	r = req_on(g_tmpl, "GET", "127.0.0.1", g_closed_port, "/plain", 0);
	expect("a refused connection: 0x8041013D", sceHttp2SendRequest(r, NULL, 0), NET_ECONNREFUSED);
	/* after a failed send (measured): status 0 stored, length and read NOT_CONNECTED, a send the
	 * same error again; the head the same error (AnyPS5's code) */
	status = -1;
	expect("... status answers 0", sceHttp2GetStatusCode(r, &status), 0);
	expect("... and stores 0", status, 0);
	expect("... length NOT_CONNECTED", sceHttp2GetResponseContentLength(r, &kind, &len), NOT_CONNECTED);
	expect("... read NOT_CONNECTED", sceHttp2ReadData(r, body, 8), NOT_CONNECTED);
	expect("... the head the send's error", sceHttp2GetAllResponseHeaders(r, &hdr, &hsize), NET_ECONNREFUSED);
	expect("... a send again the same error", sceHttp2SendRequest(r, NULL, 0), NET_ECONNREFUSED);
	r = req("GET", "/rclosed", 0);
	expect("a redirect (307 read) to a refused port", sceHttp2SendRequest(r, NULL, 0), NET_ECONNREFUSED);
	status = -1;
	expect("... status answers 0", sceHttp2GetStatusCode(r, &status), 0);
	expect("... and stores 0, not the 307", status, 0);
	r = req("GET", "/reset", 0);
	expect("a reset: 0x80410136", sceHttp2SendRequest(r, NULL, 0), NET_ECONNRESET);
	r = req("GET", "/bodyreset", 0);
	ariel_http2_set_total(r, 1500000);
	expect("a reset inside the body: send", sceHttp2SendRequest(r, NULL, 0), 0);
	expect("... the 3 bytes that came", sceHttp2ReadData(r, body, 8), 3);
	expect("... then 0x80410136", sceHttp2ReadData(r, body, 8), NET_ECONNRESET);
	expect("... again, not a wait on the closed connection (measured: failed reads repeat)",
	       sceHttp2ReadData(r, body, 8), NET_ECONNRESET);
	r = req("GET", "/half", 0);
	expect("a close inside the head: 0x817B1064", sceHttp2SendRequest(r, NULL, 0), CLOSED_HEAD);
	r = req("GET", "/short", 0);
	expect("a body shorter than its length", sceHttp2SendRequest(r, NULL, 0), 0);
	expect("... reads what came", read_all(r, body, sizeof body), 3);
	expect("... then the end (measured)", sceHttp2ReadData(r, body, 8), 0);
	r = req("GET", "/slow", 0);
	sceHttp2SetRecvTimeOut(r, 200000);
	double t0 = now_s();
	expect("no answer in 0.2 s: 0x817B1222", sceHttp2SendRequest(r, NULL, 0), RECV_TIMEOUT);
	double dt = now_s() - t0;
	expect("... after 0.15 to 2 s", dt >= 0.15 && dt < 2.0, 1);
	r = req("GET", "/slow", 0);
	ariel_http2_set_total(r, 300000);
	t0 = now_s();
	expect("the overall time (0.3 s) before the receive time (120 s): 0x817B1068",
	       sceHttp2SendRequest(r, NULL, 0), TIMEOUT);
	dt = now_s() - t0;
	expect("... after 0.25 to 2 s", dt >= 0.25 && dt < 2.0, 1);
	r = req("GET", "/hang", 0);
	ariel_http2_set_total(r, 300000);
	expect("the overall time bounds the reads too: send /hang", sceHttp2SendRequest(r, NULL, 0), 0);
	expect("... the 3 bytes that came", sceHttp2ReadData(r, body, 8), 3);
	expect("... then 0x817B1068", sceHttp2ReadData(r, body, 8), TIMEOUT);
	expect("... a failed read repeats (measured)", sceHttp2ReadData(r, body, 8), TIMEOUT);
	static char big[32 << 20];
	r = req("POST", "/sink", sizeof big);
	sceHttp2SetSendTimeOut(r, 200000);
	t0 = now_s();
	expect("a body the server does not read, 0.2 s: 0x817B1223", sceHttp2SendRequest(r, big, sizeof big),
	       SEND_TIMEOUT);
	expect("... in under 2 s", now_s() - t0 < 2.0, 1);

	/* abort: before the send (measured), a send waiting for the head, a read waiting for the body */
	r = req("GET", "/plain", 0);
	expect("abort before the send", sceHttp2AbortRequest(r), 0);
	expect("... the send answers ABORTED", sceHttp2SendRequest(r, NULL, 0), ABORTED);
	r = req("GET", "/slow", 0);
	struct bg b = { .req = r };
	pthread_t th;
	t0 = now_s();
	pthread_create(&th, NULL, bg_call, &b);
	usleep(100000);
	expect("abort a sending request", sceHttp2AbortRequest(r), 0);
	pthread_join(th, NULL);
	expect("... the send answers ABORTED", b.ret, ABORTED);
	expect("... at once, not at the 120 s timeout", now_s() - t0 < 2.0, 1);
	r = req("GET", "/hang", 0);
	expect("send /hang", sceHttp2SendRequest(r, NULL, 0), 0);
	expect("the 3 bytes that came", sceHttp2ReadData(r, body, 8), 3);
	b = (struct bg){ .req = r, .read = 1 };
	pthread_create(&th, NULL, bg_call, &b);
	usleep(100000);
	expect("abort a reading request", sceHttp2AbortRequest(r), 0);
	pthread_join(th, NULL);
	expect("... the read answers ABORTED", b.ret, ABORTED);
	expect("... and the next one", sceHttp2ReadData(r, body, 8), ABORTED);

	tls_checks();
	cookie_store_checks();
	cookie_nul_checks(ctx);
	cookie_checks();

	test_async();
	h2_checks(ctx);
	ws_checks(ctx);
	printf("[http2] %d checks, %d bad\n", g_checks, g_bad);
	return g_bad ? 1 : 0;
}

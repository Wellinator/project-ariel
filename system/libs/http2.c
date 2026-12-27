// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceHttp2, the PS5's HTTP/2 client (research/libSceHttp2-spec.md). Functions
 * are added as the titles reach them. The network is real, only PSN is refused (docs/DECISIONS.md,
 * 2026-11-10). A request is sent and read over the HTTP/1.x engine libSceHttp shares
 * (http_xfer.c; sdk/PROPOSAL-http2.md 1A, 2A), one connection per request, with the codes a PS5
 * answered (below, "Sending and reading"); a version 3 request over https:// goes as HTTP/2, the
 * nghttp2 engine of the same file (amendment 2 of the proposal, 2A).
 *
 * One table of handles: library contexts, templates and requests share one id counter from 1
 * (AnyPS5 6c1efc7 core/libs/prx/libSceHttp2/Export.cpp:46, :163, :180, :225; level 3, the
 * console's id ranges are not known). A template copies its context's settings, a request its
 * template's; deleting a template or terminating a context deletes what it owns (Export.cpp:60-73).
 * Error codes: Export.cpp:21-26, which follow a run of the 13.42 module in an emulator (AnyPS5's
 * note docs/dev/debt/libSceHttp2.md, "request options"), not a console. What no source answers
 * (a null user agent, an HTTP version outside 1-3, a zero timeout, a setter on a context) stops
 * the run naming it.
 *
 * sceHttp2Init: measured on a PS5 (firmware 12.70, the same note): a request count of 0 answers
 * 0x817B11FE; a count of 1 with a 64 KiB pool answers 0x817B121D (pool too small). A negative
 * count and the smallest accepted pool were not measured: a negative count stops the run, and a
 * pool above 64 KiB is accepted (titles pass 256 KiB to 2.75 MiB, the same note).
 */
#include <pthread.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>

#include "http2_cookie.h"
#include "http_xfer.h"
#include "process.h"

int sceKernelMapNamedFlexibleMemory(void **addr, size_t len, int prot, int flags, const char *name);
int sceKernelTriggerUserEvent(uint64_t eq, int id, void *udata);

#define HTTP2_ERROR_INVALID_ID         ((int)0x817B1100)   /* Export.cpp:21 */
#define HTTP2_ERROR_INVALID_VALUE      ((int)0x817B11FE)   /* Export.cpp:24; measured (Init) */
#define HTTP2_ERROR_POOL_TOO_SMALL     ((int)0x817B121D)   /* measured, AnyPS5's note */
#define HTTP2_ERROR_NULL_POINTER       ((int)0x817B1225)   /* Export.cpp:22 */
#define HTTP2_ERROR_HTTP_INVALID_VALUE ((int)0x804311FE)   /* Export.cpp:25, a "Connection" header */
#define HTTP2_MAX_HANDLES 1024

/* HTTP2_WS_MUTATION (test builds only, system/Makefile): 0 in every real build. 1..5 each break one
 * answer of the WebSocket calls (below, "WebSocket requests"), and system/test_http2.c must fail
 * against each: 1 the receive buffer not zeroed, 2 the URL checked before the template, 3 a send
 * on a WebSocket request answering 0 instead of NOT_CONNECTED, 4 an http:// URL accepted, 5 a
 * synchronous send of a WebSocket request not stopped. */
#ifndef HTTP2_WS_MUTATION
#define HTTP2_WS_MUTATION 0
#endif
/* the cookie store's mutants (libs/http2_cookie.c, its header); 14 is in store_cookies */
#ifndef HTTP2_COOKIE_MUTATION
#define HTTP2_COOKIE_MUTATION 0
#endif

/* Sending and reading (research/libSceHttp2-spec/sending-and-reading.md, "Sending and reading"). These codes were
 * measured by a payload on a PS5 with firmware 13.590.001 (AnyPS5 5e58891 docs/dev/debt/libSceHttp2.md,
 * "libSceHttp2 measured failures", rank 4; the values also in Transport.cpp:42-51): */
#define HTTP2_ERROR_CLOSED_HEAD        ((int)0x817B1064)   /* an HTTP/1.x peer closed before the head's end */
#define HTTP2_ERROR_NOT_CONNECTED      ((int)0x817B1065)   /* read or length after a failed send ("error paths") */
#define HTTP2_ERROR_ALREADY_SENT       ((int)0x817B1066)   /* a send after a complete response */
#define HTTP2_ERROR_TIMEOUT            ((int)0x817B1068)   /* the overall time */
#define HTTP2_ERROR_ABORTED            ((int)0x817B1080)
#define HTTP2_ERROR_CONNECT_TIMEOUT    ((int)0x817B1221)   /* over http:// */
#define HTTP2_ERROR_RECV_TIMEOUT       ((int)0x817B1222)
#define HTTP2_ERROR_SEND_TIMEOUT       ((int)0x817B1223)   /* over http:// */
#define NET_RESOLVER_ENOHOST           ((int)0x804101E6)   /* a failed lookup, libSceNet's code as is */
#define HTTP2_MAX_REDIRECTS 6   /* SharpProspero Http2.cs:327-334, as AnyPS5 Transport.cpp:1146 (rank 6) */

/* A failed TLS handshake answers libSceSsl's code unchanged when it is one of seven, those a payload
 * on a PS5 (firmware 13.59) got from TLS servers on loopback (AnyPS5 5e58891
 * docs/dev/debt/libSceHttp2.md, "libSceHttp2 error paths", #11922; Transport.cpp:52-54): a name
 * check, an unknown CA, an expired certificate, the server's fatal alert, a server that closes, one
 * that resets, a reply that is not TLS. */
static const int k_tls_pass[] = {
	(int)0x8095F00B, (int)0x8095F00C, (int)0x8095F00D, (int)0x8095F010,
	(int)0x8095170D, (int)0x80410136, (int)0x80951D78,
};

/* What has no measured code is 0 here, and stops the run naming it: a resolver with no DNS server
 * or a lookup timeout (the note: 0x804101E2 came after 32 s with 1 s set), a TLS handshake or TLS
 * send that runs out of time, any other TLS failure (a not-yet-valid certificate, a chain fault no
 * option names, a refusal by the title's SSL callback, a failure after the handshake), a socket
 * failure other than a reset. A refused or failed connect answers libSceNet's code (prosper #2894
 * via the note; a refusal measured as 0x8041013D), a reset over http:// too (0x80410136,
 * measured). */
static const struct http_codes k_codes = {
	.lib = "libSceHttp2", .prefix = "sceHttp2", .send_fn = "sceHttp2SendRequest", .read_fn = "sceHttp2ReadData",
	.net_passthrough = 1,
	.timeout_connect = HTTP2_ERROR_CONNECT_TIMEOUT, .timeout_send = HTTP2_ERROR_SEND_TIMEOUT,
	.timeout_recv = HTTP2_ERROR_RECV_TIMEOUT, .timeout_total = HTTP2_ERROR_TIMEOUT,
	.aborted = HTTP2_ERROR_ABORTED, .closed_head = HTTP2_ERROR_CLOSED_HEAD,
	.short_body_ends = 1,          /* measured over http:// ("a short body reading as ended") */
	.resolver_enohost = NET_RESOLVER_ENOHOST,
	.tls_passthrough = k_tls_pass, .ntls_passthrough = (int)(sizeof k_tls_pass / sizeof k_tls_pass[0]),
};

enum http2_kind { HTTP2_FREE, HTTP2_CONTEXT, HTTP2_TEMPLATE, HTTP2_REQUEST, HTTP2_COOKIE_BOX };

/* what a template hands its requests; the defaults are Ariel's own, but for the two flags read on
 * a module run (research/clean-room/http.md 3.4). Header names are kept in lower case. */
struct http2_settings {
	char *user_agent;
	struct http_header *headers;
	int nheaders;
	uint32_t connect_us, send_us, recv_us, resolve_us;
	uint32_t total_us;                 /* the request's overall time, from its send */
	int32_t resolve_retry;
	/* sceHttp2SetRedirectCallback: int cb(int req, int32_t status, const char **method, const char
	 * *location, void *arg) (title C's callback, eboot.bin+0x13f65a0; AnyPS5 Transport.cpp:1137-1145) */
	int (*redirect_cb)(int, int32_t, const char **, const char *, void *);
	void *redirect_arg;
	uint64_t content_length;
	int no_length;                     /* sceHttp2SetRequestNoContentLength */
	uint32_t ssl_flags;                /* the verification options */
	int (*ssl_cb)(int, unsigned int, void *const *, int, void *);
	void *ssl_arg;
	int auth;                          /* sceHttp2SetAuthEnabled */
	int auto_redirect;                 /* sceHttp2SetAutoRedirect: 0 makes a 3xx the response */
	int cookie_box;                    /* sceHttp2SetCookieBox: the box's id, 0 for none */
};

struct http2_handle {
	enum http2_kind kind;
	int owner;                         /* the context of a template, the template of a request */
	int net_pool, ssl_context, max_requests, version;
	uint64_t pool_size;
	struct http2_settings set;
	char *method, *url;
	struct http_xfer *x;               /* a request's transfer */
	int started;                       /* a request: sceHttp2SendRequest was called */
	int websocket;                     /* a request made by sceHttp2WebSocketCreateRequest (no transfer, x NULL) */
	int net_result, read_result;       /* the failed send's or read's answer, given again */
	struct h2_box *box;                /* a cookie box's cookies */
	uint8_t *abody;                    /* sceHttp2SendRequestAsync: the body's chunks so far */
	uint64_t alen;
	int achunks;                       /* chunks taken (the body is sent with the last) */
	struct h2_done *done;              /* the asynchronous results not yet taken by WaitAsync, oldest first */
	unsigned ndone, cap_done;
};

/* an asynchronous call's result (AnyPS5 SceTypes.hpp:1475-1481, 24 bytes; title C reads +0 and +8):
 * event type 0 a send finished, 1 a read finished */
struct h2_done { int32_t event_type, req_id, result; uint8_t pad[4]; void *reserved; };
_Static_assert(sizeof(struct h2_done) == 24, "Http2AsyncResult is 24 bytes");

/* the option of an asynchronous call (AnyPS5 SceTypes.hpp:1483-1489, 32 bytes; title C zeroes 32
 * bytes and fills the equeue and the event id, +0x13f2a02) */
struct h2_async_option { uint64_t equeue; int32_t event_id; uint8_t pad[4]; void *user_data; void *reserved; };
_Static_assert(sizeof(struct h2_async_option) == 32, "Http2AsyncOption is 32 bytes");

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_done_cond = PTHREAD_COND_INITIALIZER;   /* a result was queued (WaitAsync) */
static int g_next = 1;
static struct http2_handle g_h[HTTP2_MAX_HANDLES + 1];

/* What a library context starts from (research/clean-room/http.md 3.4). Automatic redirect and
 * authentication on: sceHttp2GetAutoRedirect and sceHttp2GetAuthEnabled read 1 on a new template in a
 * run of the 13.42 module (AnyPS5's note, rank 4). The rest are Ariel's choices (the spec's D2): the
 * connect, send and receive times are libSceHttp's defaults in Kyty (30 s, 120 s, 120 s), the resolve
 * time and the request's overall time have no source, and the verification options are every check
 * bit libSceSsl names (SERVER_VERIFY 0x1, CN_CHECK 0x4, NOT_AFTER_CHECK 0x8, NOT_BEFORE_CHECK 0x10,
 * KNOWN_CA_CHECK 0x20). */
static const struct http2_settings k_default = {
	.connect_us = 30 * 1000000u,
	.send_us = 120 * 1000000u,
	.recv_us = 120 * 1000000u,
	.resolve_us = 30 * 1000000u,
	.total_us = 120 * 1000000u,
	.ssl_flags = 0x1 | 0x4 | 0x8 | 0x10 | 0x20,
	.auth = 1,
	.auto_redirect = 1,
};

static struct http2_handle *find(int id, enum http2_kind kind)   /* kind FREE = any live handle */
{
	if (id <= 0 || id > HTTP2_MAX_HANDLES || g_h[id].kind == HTTP2_FREE)
		return NULL;
	return kind == HTTP2_FREE || g_h[id].kind == kind ? &g_h[id] : NULL;
}

static char *dup_or_stop(const char *s)
{
	char *d = strdup(s);
	if (!d)
		ariel_stop("libSceHttp2: out of host memory\n");
	return d;
}

static void copy_settings(struct http2_settings *to, const struct http2_settings *from)
{
	*to = *from;
	to->user_agent = from->user_agent ? dup_or_stop(from->user_agent) : NULL;
	to->headers = NULL;
	if (from->nheaders) {
		to->headers = malloc(sizeof(*to->headers) * (size_t)from->nheaders);
		if (!to->headers)
			ariel_stop("libSceHttp2: out of host memory\n");
		for (int i = 0; i < from->nheaders; i++)
			to->headers[i] = (struct http_header){ dup_or_stop(from->headers[i].name),
							       dup_or_stop(from->headers[i].value) };
	}
}

static void free_settings(struct http2_settings *s)
{
	for (int i = 0; i < s->nheaders; i++) {
		free(s->headers[i].name);
		free(s->headers[i].value);
	}
	free(s->headers);
	free(s->user_agent);
}

/* a request deleted (or its template or context) while a call on it runs stops the run
 * (http_xfer_free; AnyPS5's note lists it as unmeasured) */
static void free_handle(int id)
{
	struct http2_handle *h = &g_h[id];
	http_xfer_free(h->x);
	free_settings(&h->set);
	free(h->method);
	free(h->url);
	free(h->abody);
	free(h->done);
	memset(h, 0, sizeof(*h));
}

static void free_owned(int owner)   /* what owner owns, and what that owns */
{
	for (int id = 1; id <= HTTP2_MAX_HANDLES; id++)
		if (g_h[id].kind != HTTP2_FREE && g_h[id].owner == owner) {
			free_owned(id);
			free_handle(id);
		}
}

/* a new handle's id, the lock held; permissive, 0 when Ariel's table is full (the caller's handle
 * lands in the unused slot 0 and is never found again, instead of stopping the run) */
static int new_id(void)
{
	if (g_next > HTTP2_MAX_HANDLES) {
		static unsigned noted;
		if (noted++ < 4)
			printf("[http2] more than %d handles; returning 0 for this one\n", HTTP2_MAX_HANDLES);
		return 0;
	}
	return g_next++;
}

/* int sceHttp2Init(int libnetMemId, int libsslCtxId, size_t poolSize, int maxConcurrentRequest) */
int sceHttp2Init(int net_pool, int ssl_context, uint64_t pool_size, int max_requests)
{
	ARIEL_CALL("%d, %d, %#lx, %d", net_pool, ssl_context, (unsigned long)pool_size, max_requests);
	if (max_requests == 0)
		return HTTP2_ERROR_INVALID_VALUE;
	if (max_requests < 0) {
		static unsigned noted;
		if (noted++ < 4)
			printf("[http2] sceHttp2Init: negative request count %d; using 1\n", max_requests);
		max_requests = 1;
	}
	if (pool_size <= 0x10000)
		return HTTP2_ERROR_POOL_TOO_SMALL;
	pthread_mutex_lock(&g_lock);
	int id = new_id();
	g_h[id] = (struct http2_handle){ .kind = HTTP2_CONTEXT, .net_pool = net_pool,
		.ssl_context = ssl_context, .max_requests = max_requests, .pool_size = pool_size,
		.set = k_default };
	pthread_mutex_unlock(&g_lock);
	printf("[http2] context %d: pool %#lx bytes, %d requests, net pool %d, ssl context %d\n", id,
	       (unsigned long)pool_size, max_requests, net_pool, ssl_context);
	return id;
}

/* int sceHttp2Term(int libHttp2CtxId) */
int sceHttp2Term(int ctx)
{
	ARIEL_CALL("%d", ctx);
	pthread_mutex_lock(&g_lock);
	int ret = HTTP2_ERROR_INVALID_ID;
	if (find(ctx, HTTP2_CONTEXT)) {
		free_owned(ctx);
		free_handle(ctx);
		ret = 0;
	}
	pthread_mutex_unlock(&g_lock);
	return ret;
}

/* int sceHttp2CreateTemplate(int libHttp2CtxId, const char *userAgent, int httpVer,
 * int isAutoProxyConf). Versions 1-3 and a proxy flag of 0 or 1 (AnyPS5 Export.cpp:173); the
 * flag changes nothing: libSceNetCtl reports no proxy (the same note, "automatic proxy"). */
int sceHttp2CreateTemplate(int ctx, const char *user_agent, int version, int auto_proxy)
{
	ARIEL_CALL("%d, %p, %d, %d", ctx, (const void *)user_agent, version, auto_proxy);
	pthread_mutex_lock(&g_lock);
	struct http2_handle *c = find(ctx, HTTP2_CONTEXT);
	if (!c) {
		pthread_mutex_unlock(&g_lock);
		return HTTP2_ERROR_INVALID_ID;
	}
	if (!user_agent) {
		static unsigned noted;
		if (noted++ < 4)
			printf("[http2] sceHttp2CreateTemplate: null user agent; using \"\"\n");
		user_agent = "";
	}
	if (version < 1 || version > 3 || (auto_proxy != 0 && auto_proxy != 1)) {
		static unsigned noted_v;
		if (noted_v++ < 4)
			printf("[http2] sceHttp2CreateTemplate: HTTP version %d, proxy flag %d; accepting as given\n",
			       version, auto_proxy);
	}
	int id = new_id();
	c = &g_h[ctx];
	struct http2_handle *t = &g_h[id];
	*t = (struct http2_handle){ .kind = HTTP2_TEMPLATE, .owner = ctx, .ssl_context = c->ssl_context,
		.version = version };
	copy_settings(&t->set, &c->set);
	t->set.user_agent = dup_or_stop(user_agent);
	pthread_mutex_unlock(&g_lock);
	printf("[http2] template %d: context %d, HTTP version %d, proxy flag %d\n", id, ctx, version,
	       auto_proxy);
	return id;
}

/* int sceHttp2DeleteTemplate(int templateId): its requests go with it */
int sceHttp2DeleteTemplate(int tmpl)
{
	ARIEL_CALL("%d", tmpl);
	pthread_mutex_lock(&g_lock);
	int ret = HTTP2_ERROR_INVALID_ID;
	if (find(tmpl, HTTP2_TEMPLATE)) {
		free_owned(tmpl);
		free_handle(tmpl);
		ret = 0;
	}
	pthread_mutex_unlock(&g_lock);
	return ret;
}

/* int sceHttp2CreateRequestWithURL(int templateId, const char *method, const char *url,
 * uint64_t contentLength): the method and URL are kept as given and read when the request is
 * sent (AnyPS5 checks them there, Transport.cpp:361) */
int sceHttp2CreateRequestWithURL(int tmpl, const char *method, const char *url, uint64_t content_length)
{
	ARIEL_CALL("%d, %p, %p, %#lx", tmpl, (const void *)method, (const void *)url,
		   (unsigned long)content_length);
	pthread_mutex_lock(&g_lock);
	if (!find(tmpl, HTTP2_TEMPLATE)) {
		pthread_mutex_unlock(&g_lock);
		return HTTP2_ERROR_INVALID_ID;
	}
	if (!method || !url) {
		static unsigned noted;
		if (noted++ < 4)
			printf("[http2] sceHttp2CreateRequestWithURL: null method or URL; using \"\"\n");
		if (!method)
			method = "";
		if (!url)
			url = "";
	}
	int id = new_id();
	struct http2_handle *t = &g_h[tmpl], *r = &g_h[id];
	*r = (struct http2_handle){ .kind = HTTP2_REQUEST, .owner = tmpl, .ssl_context = t->ssl_context,
		.version = t->version };
	copy_settings(&r->set, &t->set);
	r->set.content_length = content_length;
	r->method = dup_or_stop(method);
	r->url = dup_or_stop(url);
	r->x = http_xfer_new(&k_codes, id, 0, url);
	pthread_mutex_unlock(&g_lock);
	printf("[http2] request %d: template %d, %s %s\n", id, tmpl, method, url);
	return id;
}

/* int sceHttp2DeleteRequest(int requestId) */
int sceHttp2DeleteRequest(int req)
{
	ARIEL_CALL("%d", req);
	pthread_mutex_lock(&g_lock);
	int ret = HTTP2_ERROR_INVALID_ID;
	if (find(req, HTTP2_REQUEST)) {
		free_handle(req);
		ret = 0;
	}
	pthread_mutex_unlock(&g_lock);
	return ret;
}

/* the settings of a template or request, the lock held; NULL after unlocking with
 * HTTP2_ERROR_INVALID_ID in *ret for an unknown id; a context, and a request already sent, stop
 * the run (AnyPS5 throws for both, Export.cpp:135-140: no source for the console's answer) */
enum { CTX_STOPS, CTX_INVALID, CTX_KEEPS };   /* what a setter does on a library context */
static struct http2_settings *settings_on(int id, const char *fn, int *ret, int on_context)
{
	pthread_mutex_lock(&g_lock);
	struct http2_handle *h = find(id, HTTP2_FREE);
	int other = h && h->kind != HTTP2_TEMPLATE && h->kind != HTTP2_REQUEST;   /* a context or a box */
	if (!h || (other && on_context == CTX_INVALID)) {
		pthread_mutex_unlock(&g_lock);
		*ret = HTTP2_ERROR_INVALID_ID;
		return NULL;
	}
	if (other && (on_context == CTX_STOPS || h->kind == HTTP2_COOKIE_BOX)) {
		static unsigned noted;
		if (noted++ < 4)
			printf("[http2] %s: set on %s %d; INVALID_ID\n", fn,
			       h->kind == HTTP2_CONTEXT ? "library context" : "cookie box", id);
		pthread_mutex_unlock(&g_lock);
		*ret = HTTP2_ERROR_INVALID_ID;
		return NULL;
	}
	if (h->started) {
		static unsigned noted_sent;
		if (noted_sent++ < 4)
			printf("[http2] %s: set on request %d after it was sent; INVALID_ID\n", fn, id);
		pthread_mutex_unlock(&g_lock);
		*ret = HTTP2_ERROR_INVALID_ID;
		return NULL;
	}
	return &h->set;
}

static struct http2_settings *settings_of(int id, const char *fn, int *ret)
{
	return settings_on(id, fn, ret, CTX_STOPS);
}

/* a timeout in microseconds; zero stops the run (AnyPS5 throws, Export.cpp:271) */
static int set_timeout(int id, uint32_t usec, const char *fn, size_t field)
{
	int ret = 0;
	struct http2_settings *s = settings_of(id, fn, &ret);
	if (!s)
		return ret;
	if (!usec) {
		static unsigned noted;
		if (noted++ < 4)
			printf("[http2] %s: zero timeout; accepted\n", fn);
	}
	*(uint32_t *)(void *)((char *)s + field) = usec;
	pthread_mutex_unlock(&g_lock);
	return 0;
}

int sceHttp2SetConnectTimeOut(int id, uint32_t usec)
{
	ARIEL_CALL("%d, %u", id, usec);
	return set_timeout(id, usec, "sceHttp2SetConnectTimeOut", offsetof(struct http2_settings, connect_us));
}

int sceHttp2SetSendTimeOut(int id, uint32_t usec)
{
	ARIEL_CALL("%d, %u", id, usec);
	return set_timeout(id, usec, "sceHttp2SetSendTimeOut", offsetof(struct http2_settings, send_us));
}

int sceHttp2SetRecvTimeOut(int id, uint32_t usec)
{
	ARIEL_CALL("%d, %u", id, usec);
	return set_timeout(id, usec, "sceHttp2SetRecvTimeOut", offsetof(struct http2_settings, recv_us));
}

int sceHttp2SetResolveTimeOut(int id, uint32_t usec)
{
	ARIEL_CALL("%d, %u", id, usec);
	return set_timeout(id, usec, "sceHttp2SetResolveTimeOut", offsetof(struct http2_settings, resolve_us));
}

/* int sceHttp2SetResolveRetry(int id, int retry): a negative count stops the run (Export.cpp:427) */
int sceHttp2SetResolveRetry(int id, int32_t retry)
{
	ARIEL_CALL("%d, %d", id, retry);
	int ret = 0;
	struct http2_settings *s = settings_of(id, "sceHttp2SetResolveRetry", &ret);
	if (!s)
		return ret;
	if (retry < 0) {
		static unsigned noted;
		if (noted++ < 4)
			printf("[http2] sceHttp2SetResolveRetry: negative count %d; using 0\n", retry);
		retry = 0;
	}
	s->resolve_retry = retry;
	pthread_mutex_unlock(&g_lock);
	return 0;
}

/* int sceHttp2SetRedirectCallback(int id, cb, void *userArg): kept; a send calls it before each
 * redirect (send_run) */
int sceHttp2SetRedirectCallback(int id, void *cb, void *arg)
{
	ARIEL_CALL("%d, %p, %p", id, cb, arg);
	int ret = 0;
	struct http2_settings *s = settings_of(id, "sceHttp2SetRedirectCallback", &ret);
	if (!s)
		return ret;
	s->redirect_cb = (int (*)(int, int32_t, const char **, const char *, void *))cb;
	s->redirect_arg = arg;
	pthread_mutex_unlock(&g_lock);
	return 0;
}

/* int sceHttp2SetAutoRedirect(int id, int enable): kept on a template or request, copied into the
 * requests a template creates; a library context or a cookie box answers INVALID_ID (AnyPS5
 * Export.cpp:321-322, the 13.42 module's run in an emulator: its note, "libSceHttp2 request
 * options", rank 4). Off (0), a send makes a 301/302/303/307/308 with a Location the response and
 * does not call the redirect callback (AnyPS5 Transport.cpp:1208, its test GuestHttp2Transport.cpp:845,
 * rank 4); any other value is on (AnyPS5 tests it as a truth value). Set on a request already sent:
 * the run stops (settings_on). */
int sceHttp2SetAutoRedirect(int id, int enable)
{
	ARIEL_CALL("%d, %d", id, enable);
	int ret = 0;
	struct http2_settings *s = settings_on(id, "sceHttp2SetAutoRedirect", &ret, CTX_INVALID);
	if (!s)
		return ret;
	s->auto_redirect = enable != 0;
	pthread_mutex_unlock(&g_lock);
	return 0;
}

/* int sceHttp2SetAuthEnabled(int id, int isEnable): kept; a library context answers INVALID_ID
 * (AnyPS5 Export.cpp:299-300, the 13.42 module's run in an emulator: the note, "libSceHttp2 request
 * options"). With authentication on (the default) a 401 or 407 that carries a challenge stops the
 * send; off, its status and body are the title's. */
int sceHttp2SetAuthEnabled(int id, int enable)
{
	ARIEL_CALL("%d, %d", id, enable);
	int ret = 0;
	struct http2_settings *s = settings_on(id, "sceHttp2SetAuthEnabled", &ret, CTX_INVALID);
	if (!s)
		return ret;
	s->auth = enable != 0;
	pthread_mutex_unlock(&g_lock);
	return 0;
}

/* int sceHttp2SetSslCallback(int id, cb, void *userArg): kept; called after each handshake of the
 * request's https:// connections (http_xfer.c, tls_verified). Signature: etaHEN's libhttp2.h:22-27
 * via AnyPS5's note ("libSceHttp2 SSL callbacks"), AnyPS5 SceTypes.hpp:1455 (rank 6); 0 accepts
 * (SharpProspero Http.cs:700-708 via the same note). A context stops the run (Export.cpp:357). */
int sceHttp2SetSslCallback(int id, int (*cb)(int, unsigned int, void *const *, int, void *), void *arg)
{
	ARIEL_CALL("%d, %p, %p", id, (void *)cb, arg);
	int ret = 0;
	struct http2_settings *s = settings_of(id, "sceHttp2SetSslCallback", &ret);
	if (!s)
		return ret;
	s->ssl_cb = cb;
	s->ssl_arg = arg;
	pthread_mutex_unlock(&g_lock);
	return 0;
}

/* sceHttp2SslDisableOption / sceHttp2SslEnableOption(int id, uint32_t sslFlags): clear or set
 * verification options, the bits libSceSsl's sceSslEnableVerifyOption takes (SERVER_VERIFY 0x1,
 * CN_CHECK 0x4, NOT_AFTER_CHECK 0x8, NOT_BEFORE_CHECK 0x10, KNOWN_CA_CHECK 0x20; AnyPS5's
 * libSceSsl note). A context keeps them for the templates made after (AnyPS5 Export.cpp:371-383,
 * prosper hle_http2.cpp:461-478; PPSA06866 sets them on its context, AnyPS5 #13715); a bit outside
 * 0x3d stops the run (AnyPS5 throws). A send with SERVER_VERIFY off stops (http_xfer.c: what the
 * console checks then is not known). */
static int ssl_option(int id, uint32_t flags, int on, const char *fn)
{
	int ret = 0;
	struct http2_settings *s = settings_on(id, fn, &ret, CTX_KEEPS);
	if (!s)
		return ret;
	if (flags & ~0x3du) {
		char why[160];
		snprintf(why, sizeof why, "%s: flags %#x, a bit outside 0x3d (the console's answer is not known)\n", fn,
			 flags);
		ariel_stop(why);
	}
	s->ssl_flags = on ? s->ssl_flags | flags : s->ssl_flags & ~flags;
	pthread_mutex_unlock(&g_lock);
	return 0;
}

int sceHttp2SslDisableOption(int id, uint32_t flags)
{
	ARIEL_CALL("%d, %#x", id, flags);
	return ssl_option(id, flags, 0, "sceHttp2SslDisableOption");
}

int sceHttp2SslEnableOption(int id, uint32_t flags)
{
	ARIEL_CALL("%d, %#x", id, flags);
	return ssl_option(id, flags, 1, "sceHttp2SslEnableOption");
}

/* ---- cookie boxes (research/libSceHttp2-spec/cookies.md, "Cookies"; http2_cookie.c). The box calls answer
 * as firmware 13.42's module did under an emulator (AnyPS5 5e58891 docs/dev/debt/libSceHttp2.md, "cookie
 * boxes", "sceHttp2SetCookieBox and sceHttp2GetCookieBox"; Export.cpp:438-477). ---- */

/* int sceHttp2CreateCookieBox(size_t poolSize): a pool below 64 KiB answers POOL_TOO_SMALL; any other
 * becomes flexible memory in 16 KiB steps, the size rounded up (the largest one overflows to 0), and a
 * failed mapping's error comes back as is (13.42's run). The map's name, "SceHttp2CookieBox", is AnyPS5's
 * (assumed, the note). A box's id comes from the handles' one counter (AnyPS5 Export.cpp:449). */
int sceHttp2CreateCookieBox(uint64_t pool_size)
{
	ARIEL_CALL("%#lx", (unsigned long)pool_size);
	if (pool_size < 0x10000)
		return HTTP2_ERROR_POOL_TOO_SMALL;
	uint64_t mapped = (pool_size + 0x3fff) & ~(uint64_t)0x3fff;
	void *addr = NULL;
	int r = sceKernelMapNamedFlexibleMemory(&addr, mapped, 3, 0, "SceHttp2CookieBox");
	if (r)
		return r;
	pthread_mutex_lock(&g_lock);
	int id = new_id();
	g_h[id] = (struct http2_handle){ .kind = HTTP2_COOKIE_BOX, .pool_size = pool_size, .box = h2_box_new() };
	pthread_mutex_unlock(&g_lock);
	printf("[http2] cookie box %d: pool %#lx bytes, %#lx mapped at %p\n", id, (unsigned long)pool_size,
	       (unsigned long)mapped, addr);
	return id;
}

/* int sceHttp2SetCookieBox(int id, int cookieBoxId): a template or request takes a live box or 0 (no
 * box); any other id, a library context, a box as id, or an unknown box answers INVALID_ID (13.42's
 * run). A request copies its template's box. */
int sceHttp2SetCookieBox(int id, int box)
{
	ARIEL_CALL("%d, %d", id, box);
	int ret = 0;
	struct http2_settings *s = settings_on(id, "sceHttp2SetCookieBox", &ret, CTX_INVALID);
	if (!s)
		return ret;
	if (box && !find(box, HTTP2_COOKIE_BOX)) {
		pthread_mutex_unlock(&g_lock);
		return HTTP2_ERROR_INVALID_ID;
	}
	s->cookie_box = box;
	pthread_mutex_unlock(&g_lock);
	return 0;
}

/* int sceHttp2CookieFlush(int cookieBoxId): the box emptied; 0 for any id (13.42's run) */
int sceHttp2CookieFlush(int box)
{
	ARIEL_CALL("%d", box);
	pthread_mutex_lock(&g_lock);
	struct http2_handle *h = find(box, HTTP2_COOKIE_BOX);
	struct h2_box *b = h ? h->box : NULL;
	pthread_mutex_unlock(&g_lock);
	if (b)
		h2_box_flush(b);
	return 0;
}

/* a URL's host in lower case and its path without the query ("/" for none), for the box */
static void cookie_url(int req, const char *url, int *secure, char *host, size_t host_len, char **path)
{
	struct http_url u;
	http_url_parse(&k_codes, req, url, &u);
	*secure = u.secure;
	snprintf(host, host_len, "%s", u.host);
	for (char *c = host; *c; c++)
		if (*c >= 'A' && *c <= 'Z')
			*c = (char)(*c - 'A' + 'a');
	u.target[strcspn(u.target, "?#")] = 0;
	if (u.target[0] != '/') {
		free(u.target);
		u.target = dup_or_stop("/");
	}
	*path = u.target;
}

static void stop_fmt(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

static char k_cookie_name[] = "cookie";

/* Build the request header list for one hop (HTTP/1.x combines all cookie fields last; HTTP/2
 * appends the box's cookies as a final cookie field). */
static struct http_header *hop_headers(const struct http2_settings *set, int is_h2, struct h2_box *box, int req,
				       const char *url, int *out_count, char **out_own)
{
	char *jar_val = NULL;
	if (box) {
		int secure = 0;
		char host[256], *path = NULL;
		cookie_url(req, url, &secure, host, sizeof host, &path);
		jar_val = h2_box_header(box, secure, host, path);
		free(path);
	}

	if (is_h2) {
		int total = set->nheaders + (jar_val ? 1 : 0);
		struct http_header *hdrs = total ? malloc(sizeof *hdrs * (size_t)total) : NULL;
		if (total && !hdrs)
			ariel_stop("libSceHttp2: out of host memory\n");
		for (int i = 0; i < set->nheaders; i++)
			hdrs[i] = set->headers[i];
		if (jar_val)
			hdrs[set->nheaders] = (struct http_header){ k_cookie_name, jar_val };
		*out_count = total;
		*out_own = jar_val;
		return hdrs;
	}

	int non_cookie = 0;
	size_t joined_len = 0;
	int pieces = 0;
	for (int i = 0; i < set->nheaders; i++) {
		if (!strcasecmp(set->headers[i].name, k_cookie_name)) {
			size_t vlen = strlen(set->headers[i].value);
			if (vlen > 0) {
				joined_len += (pieces ? 2u : 0u) + vlen;
				pieces++;
			}
		} else {
			non_cookie++;
		}
	}
	if (jar_val && jar_val[0]) {
		joined_len += (pieces ? 2u : 0u) + strlen(jar_val);
		pieces++;
	}

	char *combined = NULL;
	if (pieces > 0) {
		combined = malloc(joined_len + 1);
		if (!combined)
			ariel_stop("libSceHttp2: out of host memory\n");
		char *dst = combined;
		int first = 1;
		for (int i = 0; i < set->nheaders; i++) {
			if (!strcasecmp(set->headers[i].name, k_cookie_name) && set->headers[i].value[0]) {
				size_t vlen = strlen(set->headers[i].value);
				if (!first) {
					*dst++ = ';';
					*dst++ = ' ';
				}
				memcpy(dst, set->headers[i].value, vlen);
				dst += vlen;
				first = 0;
			}
		}
		if (jar_val && jar_val[0]) {
			size_t vlen = strlen(jar_val);
			if (!first) {
				*dst++ = ';';
				*dst++ = ' ';
			}
			memcpy(dst, jar_val, vlen);
			dst += vlen;
		}
		*dst = '\0';
	}
	free(jar_val);

	int total = non_cookie + (combined ? 1 : 0);
	struct http_header *hdrs = total ? malloc(sizeof *hdrs * (size_t)total) : NULL;
	if (total && !hdrs)
		ariel_stop("libSceHttp2: out of host memory\n");
	int idx = 0;
	for (int i = 0; i < set->nheaders; i++)
		if (strcasecmp(set->headers[i].name, k_cookie_name))
			hdrs[idx++] = set->headers[i];
	if (combined)
		hdrs[idx++] = (struct http_header){ k_cookie_name, combined };

	*out_count = total;
	*out_own = combined;
	return hdrs;
}

/* every Set-Cookie field of the response head, stored in the box for the URL it came from
 * (Transport.cpp:753-754) */
static void store_cookies(struct h2_box *box, int req, const char *url, const char *head, size_t head_len)
{
	int secure;
	char host[256], *path;
	cookie_url(req, url, &secure, host, sizeof host, &path);
	const char *end = head + head_len, *p = memchr(head, '\n', head_len);   /* past the status line */
	while (p && ++p < end) {
		const char *e = memchr(p, '\n', (size_t)(end - p));
		if (!e)
			e = end;
		const char *le = e > p && e[-1] == '\r' ? e - 1 : e;
		const char *colon = memchr(p, ':', (size_t)(le - p));
		if (colon && colon - p == 10 && !strncasecmp(p, "set-cookie", 10)) {
			const char *v = colon + 1, *ve = le;
			while (v < ve && (*v == ' ' || *v == '\t'))
				v++;
			while (ve > v && (ve[-1] == ' ' || ve[-1] == '\t'))
				ve--;
			size_t n = (size_t)(ve - v);       /* as received: a NUL inside is the store's to see */
			h2_box_store(box, secure, host, path, v, HTTP2_COOKIE_MUTATION == 14 ? strnlen(v, n) : n);
		}
		p = e < end ? e : NULL;
	}
	free(path);
}

/* RFC 9110 section 5.6.2 token character (tchar) */
static int token_char(unsigned char ch)
{
	if ((ch >= '0' && ch <= '9') || (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z'))
		return 1;
	switch (ch) {
	case '!': case '#': case '$': case '%': case '&': case '\'': case '*':
	case '+': case '-': case '.': case '^': case '_': case '`': case '|': case '~':
		return 1;
	default:
		return 0;
	}
}

/* the request headers whose answer on the console is not known stop the run, each named
 * (research/clean-room/http.md 3.1 item 5): a name that is not a token; a value with CR or LF or
 * with blanks at either end (RFC 9110 5.5, RFC 9113 8.2.1); the connection-specific fields of RFC
 * 9113 8.2.2 (TE only with a value other than "trailers"); and, Ariel's choices (the spec's D5),
 * content-length (the library frames the body itself) and a host that is empty or has blanks.
 * name is in lower case. */
static void header_check(int id, const char *name, const char *value)
{
	static const char fn[] = "sceHttp2AddRequestHeader";
	static const char *const k_hop_by_hop[] = { "proxy-connection", "keep-alive", "transfer-encoding", "upgrade" };
	const char *why = NULL;
	size_t vn = strlen(value);
	if (!name[0])
		why = "an empty name";
	for (const char *p = name; !why && *p; p++)
		if (!token_char((unsigned char)*p))
			why = "a name with a character outside RFC 9110's token";
	if (!why && strpbrk(value, "\r\n"))
		why = "a value with CR or LF";
	if (!why && vn && (value[0] == ' ' || value[0] == '\t' || value[vn - 1] == ' ' || value[vn - 1] == '\t'))
		why = "a value with a space or tab at an end";
	for (size_t i = 0; !why && i < sizeof k_hop_by_hop / sizeof k_hop_by_hop[0]; i++)
		if (!strcmp(name, k_hop_by_hop[i]))
			why = "a connection-specific field (RFC 9113 8.2.2)";
	if (!why && !strcmp(name, "te") && strcasecmp(value, "trailers"))
		why = "TE with a value other than trailers (RFC 9113 8.2.2)";
	if (!why && !strcmp(name, "content-length"))
		why = "content-length (the library sends the body's length itself)";
	if (!why && !strcmp(name, "host") && (!vn || strpbrk(value, " \t")))
		why = "a host that is empty or has a space or tab";
	if (why)
		stop_fmt("%s: id %d, header \"%.60s\": %s (the console's answer is not known)\n", fn, id, name, why);
}

/* the stored headers of that name removed, the lock held */
static void header_drop(struct http2_settings *s, const char *name)
{
	int k = 0;
	for (int i = 0; i < s->nheaders; i++) {
		if (!strcmp(s->headers[i].name, name)) {
			free(s->headers[i].name);
			free(s->headers[i].value);
			continue;
		}
		s->headers[k++] = s->headers[i];
	}
	s->nheaders = k;
}

/* int sceHttp2AddRequestHeader(int id, const char *name, const char *value, uint32_t mode): a header
 * of a template (copied into the requests it creates after) or of a request not yet sent; mode 0
 * replaces every header of that name, 1 adds one. The answers, the first that applies (a run of the
 * 13.42 module, AnyPS5's note, rank 4): a mode above 1 INVALID_VALUE; a name "connection" in any case
 * libSceHttp's INVALID_VALUE, before the id; an id that is not a template or request INVALID_ID; a
 * null name or value INVALID_VALUE (mode 0 with a name removes that name's headers first). Names
 * compare without case and are kept in lower case, values as given, in the order they go on the
 * wire. On a request already sent the run stops, as for every setter (settings_on; the spec's D4). */
int sceHttp2AddRequestHeader(int id, const char *name, const char *value, uint32_t mode)
{
	ARIEL_CALL("%d, %p, %p, %u", id, (const void *)name, (const void *)value, mode);
	if (mode > 1)
		return HTTP2_ERROR_INVALID_VALUE;
	if (name && !strcasecmp(name, "connection"))
		return HTTP2_ERROR_HTTP_INVALID_VALUE;
	int ret = 0;
	struct http2_settings *s = settings_on(id, "sceHttp2AddRequestHeader", &ret, CTX_INVALID);
	if (!s)
		return ret;
	char *lname = name ? dup_or_stop(name) : NULL;
	for (char *p = lname; p && *p; p++)
		if (*p >= 'A' && *p <= 'Z')
			*p = (char)(*p - 'A' + 'a');
	if (lname && value)
		header_check(id, lname, value);
	if (lname && mode == 0)
		header_drop(s, lname);
	if (!lname || !value) {
		pthread_mutex_unlock(&g_lock);
		free(lname);
		return HTTP2_ERROR_INVALID_VALUE;
	}
	struct http_header *grown = realloc(s->headers, sizeof *grown * (size_t)(s->nheaders + 1));
	if (!grown)
		ariel_stop("libSceHttp2: out of host memory\n");
	s->headers = grown;
	s->headers[s->nheaders++] = (struct http_header){ lname, dup_or_stop(value) };
	pthread_mutex_unlock(&g_lock);
	return 0;
}

/* int sceHttp2GetMemoryPoolStats(int libHttp2CtxId, SceHttp2MemoryPoolStats *stats): three
 * size_t and an int32 (AnyPS5 include/Http2.hpp:7-12). Ariel takes nothing from the pool (its
 * allocations are the host's), so the use is 0: a deviation, as in AnyPS5 (the note, "TLS
 * settings"). A null pointer is checked first; an unknown context zeroes the stats. */
struct http2_pool_stats { uint64_t pool_size, max_inuse, cur_inuse; int32_t reserved; };
#define HTTP2_POOL_STATS_BYTES (offsetof(struct http2_pool_stats, reserved) + 4)

int sceHttp2GetMemoryPoolStats(int ctx, void *stats)
{
	ARIEL_CALL("%d, %p", ctx, stats);
	if (!stats)
		return HTTP2_ERROR_NULL_POINTER;
	struct http2_pool_stats st = { 0 };
	pthread_mutex_lock(&g_lock);
	struct http2_handle *c = find(ctx, HTTP2_CONTEXT);
	if (c)
		st.pool_size = c->pool_size;
	pthread_mutex_unlock(&g_lock);
	memcpy(stats, &st, HTTP2_POOL_STATS_BYTES);
	return c ? 0 : HTTP2_ERROR_INVALID_ID;
}

/* ---- sending and reading (sdk/PROPOSAL-http2.md 1A, 2A; research/libSceHttp2-spec/sending-and-reading.md) ---- */

/* int sceHttp2SetRequestContentLength(int id, uint64_t contentLength) and
 * sceHttp2SetRequestNoContentLength(int id): on a template or request before it is sent (AnyPS5
 * Export.cpp:339-341, :479-481) */
int sceHttp2SetRequestContentLength(int id, uint64_t content_length)
{
	ARIEL_CALL("%d, %#lx", id, (unsigned long)content_length);
	int ret = 0;
	struct http2_settings *s = settings_of(id, "sceHttp2SetRequestContentLength", &ret);
	if (!s)
		return ret;
	s->content_length = content_length;
	s->no_length = 0;
	pthread_mutex_unlock(&g_lock);
	return 0;
}

int sceHttp2SetRequestNoContentLength(int id)
{
	ARIEL_CALL("%d", id);
	int ret = 0;
	struct http2_settings *s = settings_of(id, "sceHttp2SetRequestNoContentLength", &ret);
	if (!s)
		return ret;
	s->no_length = 1;
	pthread_mutex_unlock(&g_lock);
	return 0;
}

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

/* a call that would send or read a WebSocket request as an HTTP exchange, the lock held: it stops
 * the run naming it. On the PS5 sending one is an upgrade handshake with its own failure codes and
 * error callback (AnyPS5 5e58891 docs/dev/debt/libSceHttp2.md:55, measured on firmware 13.40);
 * Ariel has no handshake, and no source gives the answer of the HTTP calls on such a request
 * (research/libSceHttp2-spec/websocket.md, "Named stops"). */
static void ws_stop(const struct http2_handle *h, int req, const char *fn)
{
	if (h && h->websocket)
		stop_fmt("%s: request %d is a WebSocket request (sceHttp2WebSocketCreateRequest): Ariel has no "
			 "WebSocket handshake, and the console's answer here is not known\n", fn, req);
}

/* the engine's number of a method name (http_xfer.h: GET 0 .. DELETE 5); methods are
 * case-sensitive (RFC 9110 9.1). Others stop the run: not seen in a title yet. */
static const char *const k_method[] = { "GET", "POST", "HEAD", "OPTIONS", "PUT", "DELETE" };
static int method_number(const char *fn, int req, const char *m)
{
	for (int i = 0; i < 6; i++)
		if (!strcmp(m, k_method[i]))
			return i;
	stop_fmt("%s: request %d: method \"%.40s\" (GET, POST, HEAD, OPTIONS, PUT and DELETE are sent; not seen in a "
		 "title yet)\n", fn, req, m);
	return 0;
}

/* The fields a followed redirect stops sending (research/clean-room/http.md 3.2, the spec's D3).
 * When the method became GET without the body: the content fields RFC 9110 15.4 lists. When the
 * target is another origin: the credentials, authorization and cookie (RFC 9110 15.4) and the
 * proxy's, proxy-authorization (RFC 9110 11.7.2). Names in lower case, as the headers are kept. */
static const char *const k_content_fields[] = { "content-encoding", "content-language", "content-location",
						"content-type", "content-length", "digest", "last-modified" };
static const char *const k_credential_fields[] = { "authorization", "cookie", "proxy-authorization" };

/* Remove any stored headers matching the given lower-case field list. */
static void drop_fields(struct http2_settings *s, const char *const *fields, size_t nfields)
{
	for (size_t i = 0; i < nfields; i++)
		header_drop(s, fields[i]);
}

/* the origin of two URLs differs: scheme, host without case, port */
static int other_origin(int req, const char *a, const char *b)
{
	struct http_url ua, ub;
	http_url_parse(&k_codes, req, a, &ua);
	http_url_parse(&k_codes, req, b, &ub);
	free(ua.target);
	free(ub.target);
	return ua.secure != ub.secure || ua.port != ub.port || strcasecmp(ua.host, ub.host);
}

/* int sceHttp2SendRequest(int reqId, const void *postData, size_t size): connects, sends the
 * request and reads the response head; the body is read by sceHttp2ReadData. Versions 1 and 2
 * speak HTTP/1.0 and HTTP/1.1 (AnyPS5's note, "libSceHttp2 transport"), one connection per request
 * with "Connection: close" (AnyPS5 Transport.cpp:780, "a request uses one connection"); version 3
 * speaks HTTP/2 over https://, with ALPN "h2" offered and required, and HTTP/1.1 over http://
 * (send_prepare; http_xfer.c, "HTTP/2"; the proposal's amendment 2). Versions 1 and 2 offer ALPN
 * "http/1.1" over https:// (AnyPS5 Transport.cpp:557). The body must be the request's content length unless
 * sceHttp2SetRequestNoContentLength was called (then one chunk, HTTP/1.1 only; AnyPS5
 * Transport.cpp:800-802, :1100-1101). The overall time starts here and bounds every later wait of
 * the request. Redirects (301, 302, 303, 307, 308 with a Location) are followed, up to 6: 303 and a
 * POST's 301 or 302 go on as GET without the body (research/clean-room/http.md 3.2);
 * a redirect callback set is called before each one (send_run: 0 follows, another answer makes the
 * 3xx the response; sdk/PROPOSAL-http2.md, amendment 1). A 401 or
 * 407 that carries a challenge stops the run while authentication is on (the default, AnyPS5
 * Transport.hpp:51; answering it is not done); off, the status is the title's. https:// uses the
 * request's verification options and SSL callback (sceHttp2SslEnableOption, SetSslCallback). After a failed send every send gives that answer
 * again; after a complete response a send answers ALREADY_SENT (both measured). */
/* a send's state between its checks (the lock held) and its exchange (without it) */
struct send_job {
	int req;
	struct http2_handle *h;
	struct http_xfer *x;
	struct http2_settings set;         /* a copy of what the exchange reads */
	char *url;
	struct http_send s;
	struct h2_box *box;
	const void *body;
	uint64_t size;
	const char *fn;
	struct h2_async_option opt;        /* an asynchronous send's option (has_opt) */
	int has_opt;
};

/* the answer of a send on a request already sent, the lock held: 1 when it may be sent, else the
 * answer in *ret (a failed send's answer again, ALREADY_SENT after a complete response; both
 * measured); a request whose response is not read to the end stops the run */
static int send_allowed(struct http2_handle *h, int req, const char *fn, int *ret)
{
	if (!h->started)
		return 1;
	if (h->net_result) {
		*ret = h->net_result;
		return 0;
	}
	if (!h->x->busy && h->x->eof) {
		*ret = HTTP2_ERROR_ALREADY_SENT;
		return 0;
	}
	stop_fmt("%s: request %d sent again before its response was read to the end, or while a call on it runs "
		 "(the console's answer is not known)\n", fn, req);
	return 0;
}

/* the checks of a send and its job, the lock held and send_allowed passed; the request is then busy */
static void send_prepare(struct http2_handle *h, int req, const void *post, uint64_t size, const char *fn,
			 struct send_job *j)
{
	struct http_xfer *x = h->x;
	/* version 3 is HTTP/2 over https://; when the URL is http://, the request counts as version 2
	 * from its creation on, its redirects too (AnyPS5 6c1efc7 Transport.cpp:359; its note, "version 3
	 * over HTTP": inferred from homebrew that uses version 3 for http:// URLs, not measured) */
	int version = h->version;
	if (version == 3) {
		struct http_url u;
		http_url_parse(&k_codes, req, h->url, &u);
		free(u.target);
		if (!u.secure)
			version = 2;
	}
	if (size && !post)
		stop_fmt("%s: request %d: a null body of %#lx bytes (the console's answer is not known)\n", fn, req,
			 (unsigned long)size);
	if (!h->set.no_length && size != h->set.content_length)
		stop_fmt("%s: request %d: %#lx bytes of body against a content length of %#lx (the console's answer "
			 "is not known)\n", fn, req, (unsigned long)size, (unsigned long)h->set.content_length);
	if (h->set.no_length && size && h->version == 1)
		stop_fmt("%s: request %d: a body with no content length over HTTP/1.0 (the console's answer is not "
			 "known)\n", fn, req);
	int method = method_number(fn, req, h->method);
	struct http2_handle *bh = h->set.cookie_box ? find(h->set.cookie_box, HTTP2_COOKIE_BOX) : NULL;
	memset(j, 0, sizeof *j);
	j->req = req, j->h = h, j->x = x, j->fn = fn, j->body = post, j->size = size;
	j->box = bh ? bh->box : NULL;      /* boxes are never freed (no delete is bound) */
	copy_settings(&j->set, &h->set);
	j->url = dup_or_stop(h->url);
	j->s = (struct http_send){ .id = req, .method = method, .version = version, .keep_alive = 0, .alpn = 1,
		.net_pool = g_h[g_h[h->owner].owner].net_pool, .ssl_context = h->ssl_context,
		.retry = j->set.resolve_retry, .connect_us = j->set.connect_us, .send_us = j->set.send_us,
		.recv_us = j->set.recv_us, .resolve_us = j->set.resolve_us, .user_agent = j->set.user_agent,
		.ssl_flags = j->set.ssl_flags, .ssl_cb = j->set.ssl_cb, .ssl_arg = j->set.ssl_arg,
		.no_length = j->set.no_length };
	h->started = 1;
	x->busy = 1;
	x->recv_us = j->set.recv_us;
	x->total_end_ns = http_now_ns() + (long long)j->set.total_us * 1000;
	if (!x->buf && !(x->buf = malloc(HTTP_BUF)))
		ariel_stop("libSceHttp2: out of host memory\n");
}

static int redirect_status(int status)
{
	return status == 301 || status == 302 || status == 303 || status == 307 || status == 308;
}

/* A send's exchange and its redirects, without the lock (research/clean-room/http.md 3.2); the
 * request's state set after, under it. The job's URL and settings copy are freed here; the caller
 * clears busy. */
static int send_run(struct send_job *j)
{
	struct http_xfer *x = j->x;
	char *url = j->url;
	int method = j->s.method, followed = 0, ret;
	const void *body = j->body;
	uint64_t size = j->size;
	for (;;) {
		char *own;
		int count;
		struct http_header *list = hop_headers(&j->set, j->s.version == 3, j->box, j->req, url, &count, &own);
		struct http_send s = j->s;
		s.method = method;
		s.headers = list;
		s.nheaders = count;
		ret = http_exchange(x, &s, url, method, body, size);
		free(list);
		free(own);
		if (ret)
			break;
		if (j->box)   /* a redirect's cookies too, for the URL that set them */
			store_cookies(j->box, j->req, url, x->head, x->head_len);
		char location[2048];
		int status = x->status;
		if (!j->set.auto_redirect || !redirect_status(status) ||
		    !http_head_field(x->head, x->head_len, "Location", location, sizeof location))
			break;

		/* GET without the body: a 303 (but for HEAD), a POST's 301 or 302 (WHATWG Fetch,
		 * "HTTP-redirect fetch"; RFC 9110 15.4.2-15.4.4) */
		int as_get = (status == 303 && method != 2) || ((status == 301 || status == 302) && method == 1);
		int next_method = as_get ? 0 : method;
		const void *next_body = as_get ? NULL : body;
		uint64_t next_size = as_get ? 0 : size;
		if (j->set.redirect_cb) {
			const char *m = k_method[next_method];
			int answer = j->set.redirect_cb(j->req, status, &m, location, j->set.redirect_arg);
			printf("[http2] request %d: redirect callback (%d, %s, \"%s\") answered %d, method %s\n", j->req, status,
			       k_method[next_method], location, answer, m ? m : "(null)");
			if (answer)
				break;   /* the 3xx is the response */
			if (!m)
				stop_fmt("%s: request %d: the redirect callback left a null method (the console's answer is not "
					 "known)\n", j->fn, j->req);
			int chosen = method_number(j->fn, j->req, m);
			if (chosen != next_method && next_size)
				stop_fmt("%s: request %d: the redirect callback changed the method to %s while the body is still "
					 "to be sent (the console's answer is not known)\n", j->fn, j->req, m);
			next_method = chosen;
		}
		if (++followed > HTTP2_MAX_REDIRECTS)
			stop_fmt("%s: request %d: a redirect past the %d followed (the console's answer is not known)\n", j->fn,
				 j->req, HTTP2_MAX_REDIRECTS);
		char *next = http_redirect_url(&k_codes, url, location);
		if (!next)
			stop_fmt("%s: request %d: a Location Ariel does not resolve: \"%.200s\" (not seen in a title yet)\n",
				 j->fn, j->req, location);
		if (j->s.version == 3 && !strncasecmp(next, "http://", 7))
			stop_fmt("%s: request %d: an HTTP/2 request redirected to %.200s, http:// (the console's answer is not "
				 "known)\n", j->fn, j->req, next);
		if (next_method == 0 && method != 0)
			drop_fields(&j->set, k_content_fields, sizeof k_content_fields / sizeof k_content_fields[0]);
		if (other_origin(j->req, url, next))
			drop_fields(&j->set, k_credential_fields, sizeof k_credential_fields / sizeof k_credential_fields[0]);
		printf("[http2] request %d: %d, redirected to %s %s\n", j->req, status, k_method[next_method], next);
		http_xfer_close(x);   /* every hop on a new connection */
		free(url);
		url = next;
		method = next_method;
		body = next_body;
		size = next_size;
	}

	/* a challenge is not answered: with authentication on, a final 401 or 407 that carries one stops */
	if (!ret && j->set.auth) {
		char challenge[512];
		if ((x->status == 401 && http_head_field(x->head, x->head_len, "WWW-Authenticate", challenge, sizeof challenge)) ||
		    (x->status == 407 && http_head_field(x->head, x->head_len, "Proxy-Authenticate", challenge, sizeof challenge)))
			stop_fmt("%s: request %d: %d with the challenge \"%.100s\" (answering it is not done in Ariel)\n", j->fn,
				 j->req, x->status, challenge);
	}

	pthread_mutex_lock(&g_lock);
	if (ret) {
		j->h->net_result = ret;
		http_xfer_close(x);
		printf("[http2] request %d: the send failed, %#x\n", j->req, (unsigned)ret);
	} else {
		x->sent = 1;
		if (x->eof)
			http_xfer_close(x);
		printf("[http2] request %d: status %d\n", j->req, x->status);
	}
	pthread_mutex_unlock(&g_lock);
	free(url);
	free_settings(&j->set);
	return ret;
}

int sceHttp2SendRequest(int req, const void *post, uint64_t size)
{
	ARIEL_CALL("%d, %p, %#lx", req, post, (unsigned long)size);
	pthread_mutex_lock(&g_lock);
	int ret = 0;
	struct http2_handle *h = find(req, HTTP2_REQUEST);
	if (HTTP2_WS_MUTATION != 5)
		ws_stop(h, req, "sceHttp2SendRequest");
	if (!h || !send_allowed(h, req, "sceHttp2SendRequest", &ret)) {
		pthread_mutex_unlock(&g_lock);
		return h ? ret : HTTP2_ERROR_INVALID_ID;
	}
	if (h->achunks)
		stop_fmt("sceHttp2SendRequest: request %d: after %d chunk(s) sent by sceHttp2SendRequestAsync (the "
			 "console's answer is not known)\n", req, h->achunks);
	struct send_job j;
	send_prepare(h, req, post, size, "sceHttp2SendRequest", &j);
	pthread_mutex_unlock(&g_lock);
	ret = send_run(&j);
	pthread_mutex_lock(&g_lock);
	j.x->busy = 0;
	pthread_mutex_unlock(&g_lock);
	return ret;
}

/* the request of a call that reads its response, the lock held: INVALID_ID for an id that is not
 * a request; a request not sent, or with a call on it running, stops the run (AnyPS5
 * Export.cpp:166-174 throws: "request has not been sent") */
static struct http2_handle *sent_request(int req, const char *fn, int *ret)
{
	struct http2_handle *h = find(req, HTTP2_REQUEST);
	ws_stop(h, req, fn);
	*ret = h ? 0 : HTTP2_ERROR_INVALID_ID;
	if (h && (!h->started || h->x->busy))
		stop_fmt("%s: request %d %s (the console's answer is not known)\n", fn, req,
			 h->started ? "while a call on it runs" : "before it was sent");
	return h;
}

/* a read of a busy request, without the lock; its state set after, under it (busy still set) */
static int read_run(struct http2_handle *h, void *data, uint64_t size)
{
	struct http_xfer *x = h->x;
	if (size > 0x7fffffff)
		size = 0x7fffffff;
	int ret = __atomic_load_n(&x->aborted, __ATOMIC_ACQUIRE) ? HTTP2_ERROR_ABORTED : http_read_body(x, data, size);
	pthread_mutex_lock(&g_lock);
	if (ret < 0) {
		h->read_result = ret;
		http_xfer_close(x);
	} else if (x->eof)
		http_xfer_close(x);
	pthread_mutex_unlock(&g_lock);
	return ret;
}

/* int sceHttp2ReadData(int reqId, void *data, size_t size): the next body bytes, as many as have
 * come up to size; 0 at the end, and for a size of 0. After a failed send NOT_CONNECTED; after a
 * failed read that answer again (both measured). A null buffer stops the run. */
int sceHttp2ReadData(int req, void *data, uint64_t size)
{
	ARIEL_CALL_HOT("%d, %p, %#lx", req, data, (unsigned long)size);
	pthread_mutex_lock(&g_lock);
	int ret;
	struct http2_handle *h = find(req, HTTP2_REQUEST);
	if (h && h->net_result)
		ret = HTTP2_ERROR_NOT_CONNECTED;
	else if (h && h->read_result)
		ret = h->read_result;
	else if ((h = sent_request(req, "sceHttp2ReadData", &ret)) && size && !data)
		stop_fmt("sceHttp2ReadData: request %d: a null buffer (the console's answer is not known)\n", req);
	if (ret || !h || !size || h->x->eof) {
		pthread_mutex_unlock(&g_lock);
		return ret;
	}
	struct http_xfer *x = h->x;
	x->busy = 1;
	pthread_mutex_unlock(&g_lock);
	ret = read_run(h, data, size);
	pthread_mutex_lock(&g_lock);
	x->busy = 0;
	pthread_mutex_unlock(&g_lock);
	return ret;
}

/* int sceHttp2GetStatusCode(int reqId, int *statusCode): the final response's status; after a
 * failed send 0 is stored and 0 answered (measured). A null output stops the run. */
int sceHttp2GetStatusCode(int req, int *status)
{
	ARIEL_CALL("%d, %p", req, (void *)status);
	pthread_mutex_lock(&g_lock);
	int ret;
	struct http2_handle *h = find(req, HTTP2_REQUEST);
	if (!(h && h->net_result))
		h = sent_request(req, "sceHttp2GetStatusCode", &ret);
	else
		ret = 0;
	if (h && !status)
		stop_fmt("sceHttp2GetStatusCode: request %d: a null output (the console's answer is not known)\n", req);
	if (h)
		*status = h->net_result ? 0 : h->x->status;
	pthread_mutex_unlock(&g_lock);
	return ret;
}

/* int sceHttp2GetResponseContentLength(int reqId, int *result, uint64_t *contentLength): result 0
 * with the length of a Content-Length field, 1 with no such field, 2 for a chunked body, the
 * length then 0 (SharpProspero via AnyPS5's note; AnyPS5 Transport.cpp:1252-1253; rank 6). A
 * chunked Transfer-Encoding wins over a Content-Length (RFC 9112 6.3, as the engine reads the
 * body). After a failed send NOT_CONNECTED (measured). A null output stops the run. */
int sceHttp2GetResponseContentLength(int req, int *kind, uint64_t *len)
{
	ARIEL_CALL("%d, %p, %p", req, (void *)kind, (void *)len);
	pthread_mutex_lock(&g_lock);
	int ret;
	struct http2_handle *h = find(req, HTTP2_REQUEST);
	if (h && h->net_result) {
		pthread_mutex_unlock(&g_lock);
		return HTTP2_ERROR_NOT_CONNECTED;
	}
	h = sent_request(req, "sceHttp2GetResponseContentLength", &ret);
	if (h) {
		if (!kind || !len)
			stop_fmt("sceHttp2GetResponseContentLength: request %d: a null output (the console's answer is "
				 "not known)\n", req);
		struct http_xfer *x = h->x;
		char te[128], cl[64];
		if (http_head_field(x->head, x->head_len, "Transfer-Encoding", te, sizeof te) && !strcasecmp(te, "chunked")) {
			*kind = 2;
			*len = 0;
		} else if (http_head_field(x->head, x->head_len, "Content-Length", cl, sizeof cl)) {
			char *e;
			unsigned long long v = strtoull(cl, &e, 10);
			if (!cl[0] || *e || cl[0] == '-')
				stop_fmt("sceHttp2GetResponseContentLength: request %d: Content-Length \"%s\" (Ariel reads one "
					 "decimal number; the console's answer is not known)\n", req, cl);
			*kind = 0;
			*len = v;
		} else {
			*kind = 1;
			*len = 0;
		}
	}
	pthread_mutex_unlock(&g_lock);
	return ret;
}

/* int sceHttp2GetAllResponseHeaders(int reqId, char **header, size_t *headerSize): the final
 * response's raw head as received, its status line, fields and empty line, no NUL counted; the
 * library's copy lives until the request is deleted (AnyPS5's note, "sceHttp2GetAllResponseHeaders",
 * and Transport.cpp:1258-1263, which also gives a failed send's answer again). An HTTP/2 response
 * has no such bytes: its head is the line "HTTP/2.0 <status> HTTP2 NO PHRASE" and one "<name>:
 * <value>" line per field of its header block, then the empty line (the
 * console's own serializer, read in the firmware 11.00 module by AnyPS5's note). A null output stops
 * the run. */
int sceHttp2GetAllResponseHeaders(int req, char **header, uint64_t *size)
{
	ARIEL_CALL("%d, %p, %p", req, (void *)header, (void *)size);
	pthread_mutex_lock(&g_lock);
	int ret;
	struct http2_handle *h = find(req, HTTP2_REQUEST);
	if (h && h->net_result) {
		ret = h->net_result;
		pthread_mutex_unlock(&g_lock);
		return ret;
	}
	h = sent_request(req, "sceHttp2GetAllResponseHeaders", &ret);
	if (h) {
		if (!header || !size)
			stop_fmt("sceHttp2GetAllResponseHeaders: request %d: a null output (the console's answer is not "
				 "known)\n", req);
		*header = h->x->head;
		*size = h->x->head_len;
	}
	pthread_mutex_unlock(&g_lock);
	return ret;
}

/* int sceHttp2AbortRequest(int reqId): 0 and the request aborted: a send or read waiting on it
 * answers ABORTED, and so does a send made after it (measured, "abort before a send"); INVALID_ID
 * for an id that is not a request (AnyPS5 Export.cpp:417-422) */
int sceHttp2AbortRequest(int req)
{
	ARIEL_CALL("%d", req);
	pthread_mutex_lock(&g_lock);
	struct http2_handle *h = find(req, HTTP2_REQUEST);
	ws_stop(h, req, "sceHttp2AbortRequest");   /* AnyPS5 Export.cpp:418 asks its transport, not read */
	if (h) {
		__atomic_store_n(&h->x->aborted, 1, __ATOMIC_RELEASE);
		ssize_t w = write(h->x->wake[1], "", 1);
		(void)w;
		printf("[http2] request %d: aborted\n", req);
	}
	pthread_mutex_unlock(&g_lock);
	return h ? 0 : HTTP2_ERROR_INVALID_ID;
}

/*
 * The asynchronous calls (sdk/PROPOSAL-http2.md 3A; research/libSceHttp2-spec/async.md, "Asynchronous
 * calls"). Title C (rank 2) sends a body in chunks of at most 0x4000 bytes, one
 * sceHttp2SendRequestAsync each, waits for the user event of the option's equeue, polls
 * sceHttp2WaitAsync (0x817B1079: nothing ready yet), reads every body through
 * sceHttp2ReadDataAsync. A call checks the request, starts the operation on a thread of Ariel's and
 * answers 0; when it ends a 24-byte result {0 send / 1 read, request id, result} is queued on the
 * request and the user event triggered with the option's user data (AnyPS5 Export.cpp:86-110, its
 * offline path). Ariel's deviation: the chunks before the last are kept and their results queued at
 * once; the body goes on the wire with the last chunk (one exchange, so a 307 can send it again).
 */
#define HTTP2_ERROR_ASYNC_NOT_READY ((int)0x817B1079)   /* title C's "nothing ready" (+0x13f46de); name unknown */

/* an asynchronous operation's end: the request no longer busy, its result queued, then the user
 * event triggered (the lock not held). The request is not freed while busy (http_xfer_free stops). */
static void async_finish(int req, struct http_xfer *x, int type, int result, const struct h2_async_option *opt,
			 const char *fn)
{
	pthread_mutex_lock(&g_lock);
	struct http2_handle *h = find(req, HTTP2_REQUEST);
	if (x)
		x->busy = 0;
	if (h) {
		if (h->ndone == h->cap_done) {
			unsigned cap = h->cap_done ? h->cap_done * 2 : 4;
			struct h2_done *d = realloc(h->done, cap * sizeof *d);
			if (!d)
				ariel_stop("libSceHttp2: out of host memory\n");
			h->done = d;
			h->cap_done = cap;
		}
		h->done[h->ndone++] = (struct h2_done){ .event_type = type, .req_id = req, .result = result };
		pthread_cond_broadcast(&g_done_cond);
	}
	pthread_mutex_unlock(&g_lock);
	printf("[http2] request %d: %s done, result %#x\n", req, type ? "read" : "send", (unsigned)result);
	if (opt) {
		int r = sceKernelTriggerUserEvent(opt->equeue, opt->event_id, opt->user_data);
		if (r)
			stop_fmt("%s: request %d: the option's user event %d on equeue %#llx could not be triggered (%#x; "
				 "the console's answer is not known)\n", fn, req, opt->event_id,
				 (unsigned long long)opt->equeue, (unsigned)r);
	}
}

/* the checks every asynchronous call makes first, the lock held: the reserved argument, the option
 * copied (a null option triggers no event: AnyPS5 Export.cpp:97) */
static void async_args(int req, const void *option, const void *reserved, const char *fn, struct h2_async_option *o,
		       int *has_opt)
{
	if (reserved)
		stop_fmt("%s: request %d: a non-null last argument %p (title C passes NULL; the console's answer is "
			 "not known)\n", fn, req, reserved);
	*has_opt = option != NULL;
	if (option)
		memcpy(o, option, sizeof *o);
}

static void start_thread(void *(*fn)(void *), void *arg, const char *name)
{
	pthread_t t;
	pthread_attr_t a;
	pthread_attr_init(&a);
	pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
	if (pthread_create(&t, &a, fn, arg))
		stop_fmt("%s: no host thread for the asynchronous operation\n", name);
	pthread_attr_destroy(&a);
}

/* the callbacks the exchange may call (SSL) are title code: a library thread of the console has the
 * title's TLS, so this one gets it too (pthread_thread.c) */
static void *send_thread(void *arg)
{
	struct send_job *j = arg;
	ariel_title_tls_init();
	int ret = send_run(j);
	async_finish(j->req, j->x, 0, ret, j->has_opt ? &j->opt : NULL, j->fn);
	free((void *)j->body);
	free(j);
	return NULL;
}

/* int sceHttp2SendRequestAsync(int reqId, const void *postData, size_t size,
 * Http2AsyncOption *option, void *reserved): one chunk of the body (all of it, or none, in one
 * call is one chunk). The chunks must add up to the request's content length (title C creates its
 * request with the body's size, +0x13f83fe); the last one sends the request and reads the response
 * head as sceHttp2SendRequest does, and its result is that send's answer. A chunk past the length,
 * a request with no content length, a chunk while an operation on the request runs stop the run
 * (C never does them). After a failed or complete send the synchronous answers (send_allowed). */
int sceHttp2SendRequestAsync(int req, const void *post, uint64_t size, const void *option, const void *reserved)
{
	ARIEL_CALL("%d, %p, %#lx, %p, %p", req, post, (unsigned long)size, option, reserved);
	static const char fn[] = "sceHttp2SendRequestAsync";
	pthread_mutex_lock(&g_lock);
	int ret = 0;
	struct http2_handle *h = find(req, HTTP2_REQUEST);
	if (!h) {
		pthread_mutex_unlock(&g_lock);
		return HTTP2_ERROR_INVALID_ID;
	}
	ws_stop(h, req, fn);
	struct h2_async_option o;
	int has_opt;
	async_args(req, option, reserved, fn, &o, &has_opt);
	if (!send_allowed(h, req, fn, &ret)) {
		pthread_mutex_unlock(&g_lock);
		return ret;
	}
	if (size && !post)
		stop_fmt("%s: request %d: a null chunk of %#lx bytes (the console's answer is not known)\n", fn, req,
			 (unsigned long)size);
	if (h->set.no_length)
		stop_fmt("%s: request %d: a body with no content length sent asynchronously (title C sets the "
			 "length; not done)\n", fn, req);
	if (size) {                        /* past the content length: send_prepare stops with the sizes */
		uint8_t *b = realloc(h->abody, h->alen + size);
		if (!b)
			ariel_stop("libSceHttp2: out of host memory\n");
		memcpy(b + h->alen, post, size);
		h->abody = b;
		h->alen += size;
	}
	h->achunks++;
	if (h->alen < h->set.content_length) {
		pthread_mutex_unlock(&g_lock);
		async_finish(req, NULL, 0, 0, has_opt ? &o : NULL, fn);
		return 0;
	}
	struct send_job *j = malloc(sizeof *j);
	if (!j)
		ariel_stop("libSceHttp2: out of host memory\n");
	send_prepare(h, req, h->abody, h->alen, fn, j);
	h->abody = NULL;                   /* the thread owns the body now */
	h->alen = 0;
	j->opt = o;
	j->has_opt = has_opt;
	pthread_mutex_unlock(&g_lock);
	start_thread(send_thread, j, fn);
	return 0;
}

struct read_job {
	int req;
	struct http2_handle *h;
	void *data;
	uint64_t size;
	struct h2_async_option opt;
	int has_opt;
};

static void *read_thread(void *arg)
{
	struct read_job *j = arg;
	ariel_title_tls_init();
	int ret = read_run(j->h, j->data, j->size);
	async_finish(j->req, j->h->x, 1, ret, j->has_opt ? &j->opt : NULL, "sceHttp2ReadDataAsync");
	free(j);
	return NULL;
}

/* int sceHttp2ReadDataAsync(int reqId, void *data, size_t size, Http2AsyncOption *option, void
 * *reserved): the next body bytes into data, written by Ariel's thread; the result is what
 * sceHttp2ReadData would answer (bytes, 0 at the end and for a size of 0, a failed read's code).
 * AnyPS5's note reads this function as "mov eax, 0x80436063; ret" (rank 4, firmware not named);
 * title C reads every body with it (rank 2), which the proposal follows (3A). The answers ReadData
 * gives before reading (NOT_CONNECTED after a failed send, a failed read's code again) are answered
 * here too, not queued (not measured either way). */
int sceHttp2ReadDataAsync(int req, void *data, uint64_t size, const void *option, const void *reserved)
{
	ARIEL_CALL_HOT("%d, %p, %#lx, %p, %p", req, data, (unsigned long)size, option, reserved);
	static const char fn[] = "sceHttp2ReadDataAsync";
	pthread_mutex_lock(&g_lock);
	int ret;
	struct http2_handle *h = find(req, HTTP2_REQUEST);
	if (!h) {
		pthread_mutex_unlock(&g_lock);
		return HTTP2_ERROR_INVALID_ID;
	}
	struct h2_async_option o;
	int has_opt;
	async_args(req, option, reserved, fn, &o, &has_opt);
	if (h->net_result)
		ret = HTTP2_ERROR_NOT_CONNECTED;
	else if (h->read_result)
		ret = h->read_result;
	else if ((h = sent_request(req, fn, &ret)) && size && !data)
		stop_fmt("%s: request %d: a null buffer (the console's answer is not known)\n", fn, req);
	if (ret) {
		pthread_mutex_unlock(&g_lock);
		return ret;
	}
	if (!size || h->x->eof) {
		pthread_mutex_unlock(&g_lock);
		async_finish(req, NULL, 1, 0, has_opt ? &o : NULL, fn);
		return 0;
	}
	struct read_job *j = malloc(sizeof *j);
	if (!j)
		ariel_stop("libSceHttp2: out of host memory\n");
	*j = (struct read_job){ .req = req, .h = h, .data = data, .size = size, .opt = o, .has_opt = has_opt };
	h->x->busy = 1;
	pthread_mutex_unlock(&g_lock);
	start_thread(read_thread, j, fn);
	return 0;
}

/* int sceHttp2WaitAsync(int reqId, Http2AsyncResult *result, uint32_t *timeout, void *option): the
 * oldest queued result of the request, 0; HTTP2_ERROR_ASYNC_NOT_READY when there is none (title C,
 * which polls with a timeout of 0 and calls again later; AnyPS5's note has the module abort here,
 * rank 4). The checks in AnyPS5's order (Export.cpp:398-403): a null result NULL_POINTER, an option
 * INVALID_VALUE, not a request INVALID_ID. AnyPS5's note has the module never read the timeout;
 * title D's use says otherwise: it sends with no option (no user event), calls WaitAsync once with
 * a timeout of 5000000 and aborts the request when the answer is not 0. So a timeout above 0 is
 * waited for, in microseconds (the unit of the library's other timeouts), until a result is
 * queued; with none in that time the answer is still ASYNC_NOT_READY (the console's code for an
 * expired wait is not known). A null timeout or 0 answers at once, as C needs. */
int sceHttp2WaitAsync(int req, void *result, uint32_t *timeout, const void *option)
{
	ARIEL_CALL_HOT("%d, %p, %p (%u), %p", req, result, (void *)timeout, timeout ? *timeout : 0, option);
	if (!result)
		return HTTP2_ERROR_NULL_POINTER;
	if (option)
		return HTTP2_ERROR_INVALID_VALUE;
	pthread_mutex_lock(&g_lock);
	struct http2_handle *h = find(req, HTTP2_REQUEST);
	ws_stop(h, req, "sceHttp2WaitAsync");      /* nothing is ever queued on one */
	if (h && !h->ndone && timeout && *timeout) {
		struct timespec end;
		clock_gettime(CLOCK_REALTIME, &end);
		end.tv_sec += *timeout / 1000000;
		end.tv_nsec += (long)(*timeout % 1000000) * 1000;
		if (end.tv_nsec >= 1000000000)
			end.tv_sec++, end.tv_nsec -= 1000000000;
		while ((h = find(req, HTTP2_REQUEST)) && !h->ndone)      /* the request may be deleted meanwhile */
			if (pthread_cond_timedwait(&g_done_cond, &g_lock, &end))
				break;
		h = find(req, HTTP2_REQUEST);
	}
	int ret = h ? HTTP2_ERROR_ASYNC_NOT_READY : HTTP2_ERROR_INVALID_ID;
	if (h && h->ndone) {
		memcpy(result, &h->done[0], sizeof h->done[0]);
		memmove(&h->done[0], &h->done[1], sizeof h->done[0] * --h->ndone);
		ret = 0;
	}
	pthread_mutex_unlock(&g_lock);
	return ret;
}

/* ---- WebSocket requests (title E; research/clean-room/lot4.md 5.1, lot5.md section 7) ----
 * Ariel has no WebSocket handshake. A request can be made, given settings and headers, and deleted
 * like any other; it is never connected, which is what every message call then answers. So its
 * callbacks, buffer and user pointer are taken and not stored: nothing would use them. **Known
 * deviation:** a PS5 whose handshake fails says so through the error callback, from a thread of the
 * library (measured on 13.40, rank 4); here no callback is ever called.
 * Two orders are the console's (rank 4): a null message is refused before the id is looked at
 * (measured), and the template is looked at before the URL (the module). The buffer zeroed even when
 * the template or URL is then refused has one emulator behind it (rank 6), as have the codes lot4.md
 * does not mark. */
#define HTTP2_ERROR_SCHEME        ((int)0x817B1061)   /* a scheme other than ws and wss */
#define HTTP_ERROR_NULL_URL       ((int)0x80433060)   /* libSceHttp's code */

/* 0 for a ws or wss URL, or the create's error. Only the scheme is looked at (RFC 3986 3.1: a letter,
 * then letters, digits, "+", "-", ".", then ":"). A text with no scheme stops the run. */
static int ws_url_error(const char *url)
{
	static const char k_scheme[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+-.";
	static const char *const k_taken[] = { "ws", "wss", "http" };
	const size_t taken = HTTP2_WS_MUTATION == 4 ? 3 : 2;
	if (!url)
		return HTTP_ERROR_NULL_URL;
	if (!*url)
		return HTTP2_ERROR_SCHEME;
	size_t n = strspn(url, k_scheme);
	if (!n || url[n] != ':' || strchr("0123456789+-.", url[0]))
		stop_fmt("sceHttp2WebSocketCreateRequest: the URL \"%.60s\" has no scheme (the console's answer is "
			 "not known)\n", url);
	for (size_t i = 0; i < taken; i++)
		if (n == strlen(k_taken[i]) && !strncasecmp(url, k_taken[i], n))
			return 0;
	return HTTP2_ERROR_SCHEME;
}

/* int sceHttp2WebSocketCreateRequest(int templateId, const char *url, text, data, close and error
 * callbacks, void *buffer, size_t size, void *user, void *option): the new request's id */
int sceHttp2WebSocketCreateRequest(int tmpl, const char *url, void *text_cb, void *data_cb, void *close_cb,
				   void *error_cb, void *buffer, uint64_t size, void *user, const void *option)
{
	ARIEL_CALL("%d, \"%s\", %p, %p, %p, %p, %p, %#llx, %p, %p", tmpl, url ? url : "(null)", text_cb, data_cb,
		   close_cb, error_cb, buffer, (unsigned long long)size, user, option);
	int heard = text_cb && data_cb && close_cb && error_cb;
	if (!heard || !buffer || !size || option)
		return HTTP2_ERROR_INVALID_VALUE;
	if (HTTP2_WS_MUTATION != 1)
		memset(buffer, 0, size);

	pthread_mutex_lock(&g_lock);
	const struct http2_handle *t = find(tmpl, HTTP2_TEMPLATE);
	int ret = t ? 0 : HTTP2_ERROR_INVALID_ID;
	if (!ret || HTTP2_WS_MUTATION == 2) {
		int e = ws_url_error(url);
		ret = e ? e : ret;
	}
	if (!ret) {
		ret = new_id();
		g_h[ret] = (struct http2_handle){ .kind = HTTP2_REQUEST, .websocket = 1, .owner = tmpl,
			.ssl_context = t->ssl_context, .version = t->version,
			.method = dup_or_stop("GET"), .url = dup_or_stop(url) };
		copy_settings(&g_h[ret].set, &t->set);
	}
	pthread_mutex_unlock(&g_lock);
	if (ret > 0)
		printf("[http2] request %d: template %d, WebSocket %s (never connected: no handshake in Ariel)\n", ret,
		       tmpl, url);
	return ret;
}

/* what a message with acceptable arguments gets: there is never a connection to send it on */
static int ws_unsent(int req)
{
	pthread_mutex_lock(&g_lock);
	const struct http2_handle *h = find(req, HTTP2_REQUEST);
	int ws = h && h->websocket;
	pthread_mutex_unlock(&g_lock);
	if (!ws)
		return HTTP2_ERROR_INVALID_ID;
	return HTTP2_WS_MUTATION == 3 ? 0 : HTTP2_ERROR_NOT_CONNECTED;
}

/* int sceHttp2WebSocketSendTextMessageAsync(int reqId, const char *text, uint8_t flags, async option,
 * option); the flags and the async option are not looked at, nor is a data message's size */
int sceHttp2WebSocketSendTextMessageAsync(int req, const char *text, uint8_t flags, const void *async_option,
					  const void *option)
{
	ARIEL_CALL("%d, %p, %#x, %p, %p", req, (const void *)text, flags, async_option, option);
	return text && !option ? ws_unsent(req) : HTTP2_ERROR_INVALID_VALUE;
}

/* int sceHttp2WebSocketSendDataMessageAsync(int reqId, const void *data, size_t size, uint8_t flags,
 * async option, option) */
int sceHttp2WebSocketSendDataMessageAsync(int req, const void *data, uint64_t size, uint8_t flags,
					  const void *async_option, const void *option)
{
	ARIEL_CALL("%d, %p, %#llx, %#x, %p, %p", req, data, (unsigned long long)size, flags, async_option, option);
	return data && !option ? ws_unsent(req) : HTTP2_ERROR_INVALID_VALUE;
}

/* int sceHttp2WebSocketCloseAsync(int reqId, const uint16_t *status, const char *reason, uint8_t flags,
 * async option, option): a reason needs a status; a close may have neither */
int sceHttp2WebSocketCloseAsync(int req, const uint16_t *status, const char *reason, uint8_t flags,
				const void *async_option, const void *option)
{
	ARIEL_CALL("%d, %p, %p, %#x, %p, %p", req, (const void *)status, (const void *)reason, flags, async_option,
		   option);
	if (option || (reason && !status))
		return HTTP2_ERROR_INVALID_VALUE;
	return ws_unsent(req);
}

/* for system/test_http2.c: a request's overall time, which no bound setter changes yet */
void ariel_http2_set_total(int id, uint32_t us)
{
	pthread_mutex_lock(&g_lock);
	struct http2_handle *h = find(id, HTTP2_FREE);
	if (h)
		h->set.total_us = us;
	pthread_mutex_unlock(&g_lock);
}

/* for system/test_net.c: a header of a template or request ("" when it has none), and how many */
const char *ariel_http2_header(int id, const char *name, int *count)
{
	pthread_mutex_lock(&g_lock);
	struct http2_handle *h = find(id, HTTP2_FREE);
	const char *v = "";
	*count = 0;
	for (int i = 0; h && i < h->set.nheaders; i++)
		if (!strcmp(h->set.headers[i].name, name)) {
			v = h->set.headers[i].value;
			++*count;
		}
	pthread_mutex_unlock(&g_lock);
	return v;
}

/* for system/test_net.c: a timeout field (0 connect, 1 send, 2 recv, 3 resolve), or -1 */
long long ariel_http2_timeout(int id, int which)
{
	pthread_mutex_lock(&g_lock);
	struct http2_handle *h = find(id, HTTP2_FREE);
	long long v = -1;
	if (h) {
		const uint32_t f[4] = { h->set.connect_us, h->set.send_us, h->set.recv_us, h->set.resolve_us };
		if (which >= 0 && which < 4)
			v = f[which];
	}
	pthread_mutex_unlock(&g_lock);
	return v;
}

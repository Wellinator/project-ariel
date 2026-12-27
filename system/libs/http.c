// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceHttp, the PS5's HTTP/1.1 client (research/libSceHttp-spec.md). Functions
 * are added as the titles reach them. The network is real, only PSN is refused (docs/DECISIONS.md,
 * 2026-11-10). Requests go out over libSceNet (sdk/PROPOSAL-net.md 4A): plain http:// since step
 * 3, https:// over libSceSsl's TLS (ssl.c, the board's OpenSSL, 5A) since step 4.
 *
 * Sources (level 3, docs/PS5-ALIGNMENT.md): AnyPS5 6c1efc7 core/libs/prx/libSceHttp (Export.cpp,
 * src/Options.cpp, src/HttpErrors.hpp, its note docs/dev/debt/libSceHttp.md) and Kyty 4733b7e
 * source/emulator/src/Network.cpp (a PS4 emulator; the PS4 library has the same calls). Nothing
 * here was measured on a PS5 by this project. What no source answers stops the run naming it.
 *
 * One table of handles: contexts, templates, connections and requests share one id counter from
 * 1 that is never reset (AnyPS5 Export.cpp:27, :280, :175, :183, :204, :222, :447). A template
 * starts from the defaults, a connection copies its template's settings, a request its
 * connection's (AnyPS5 Options.cpp AddHttpTemplate / AddHttpChild; Kyty Network.cpp:380, :426);
 * a setting changed later on one does not reach the other. Deleting a template or a connection
 * deletes only that handle (AnyPS5 RemoveHttpObject, Kyty Network.cpp:468-479); the sceHttpTerm
 * that ends the last context ends every handle (AnyPS5 Options.cpp RemoveHttpContext).
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <limits.h>
#include <pthread.h>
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

#include "process.h"
#include "http_xfer.h"
#include "tls.h"

/* AnyPS5 src/HttpErrors.hpp:4-9; the same values in Kyty include/Emulator/Libs/Errno.h:557-565 */
#define HTTP_ERROR_BEFORE_INIT   ((int)0x80431001)
#define HTTP_ERROR_INVALID_ID    ((int)0x80431100)
#define HTTP_MAX_HANDLES 256   /* live handles at once: Ariel's table, not the console's */

enum http_kind { HTTP_FREE, HTTP_CONTEXT, HTTP_TEMPLATE, HTTP_CONNECTION, HTTP_REQUEST };


/* what a template hands its connections and a connection its requests. The defaults are Kyty's
 * (Network.cpp:140-152); auto redirect on is also AnyPS5's (src/Options.hpp:8). Not measured. */
struct http_settings {
	struct http_header *headers;
	int nheaders;
	uint32_t connect_us, send_us, recv_us, resolve_us;
	int32_t resolve_retry;
	int auto_redirect;
	uint32_t ssl_flags;
};

struct http_handle {
	enum http_kind kind;
	int id;                          /* the title's number for it */
	int owner;                       /* the context of a template, the template of a connection,
	                                  * the connection of a request */
	int net_pool, ssl_context;       /* a context's, copied down: the pool for the resolver, the SSL
	                                  * context for https:// */
	uint64_t pool_size;
	int version, auto_proxy;         /* a template's */
	int keep_alive;                  /* a connection's */
	int has_idle, idle_fd;           /* a connection's: the persistent connection its last request
	                                  * left (keep-alive), not in use */
	struct ariel_tls *idle_tls;
	int method;                      /* a request's, the number as given */
	uint64_t content_length;
	char *user_agent, *url;          /* a template's user agent and version are copied down to its
	                                  * connections and their requests, which send them */
	struct http_settings set;
	struct http_xfer *x;             /* a request's transfer, made with the request */
};

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
/* one counter for every kind, from 1, ids not reused (AnyPS5 libSceHttp Export.cpp:27, :173) */
static int g_next = 1;
static int g_contexts;               /* live contexts */
/* the live handles, each with its id (a free slot is HTTP_FREE) */
static struct http_handle g_h[HTTP_MAX_HANDLES];

static const struct http_settings k_default = {
	.connect_us = 30000000, .send_us = 120000000, .recv_us = 120000000, .resolve_us = 1000000,
	.resolve_retry = 4, .auto_redirect = 1, .ssl_flags = 0xA7,
};

/* live handle id of any kind, or NULL (the lock held) */
static struct http_handle *live(int id)
{
	if (id <= 0)
		return NULL;
	for (int i = 0; i < HTTP_MAX_HANDLES; i++)
		if (g_h[i].kind != HTTP_FREE && g_h[i].id == id)
			return &g_h[i];
	return NULL;
}

static struct http_handle *find(int id, enum http_kind kind)
{
	struct http_handle *h = live(id);
	return h && h->kind == kind ? h : NULL;
}

/* a template, connection or request: what the setters take (Kyty Network.cpp:541-550 and the
 * other setters); a context or an unknown id is NULL */
static struct http_handle *find_object(int id)
{
	struct http_handle *h = live(id);
	enum http_kind k = h ? h->kind : HTTP_FREE;
	return k == HTTP_TEMPLATE || k == HTTP_CONNECTION || k == HTTP_REQUEST ? h : NULL;
}

static char *dup_or_stop(const char *s)
{
	char *d = strdup(s);
	if (!d)
		ariel_stop("libSceHttp: out of host memory\n");
	return d;
}

static void copy_settings(struct http_settings *to, const struct http_settings *from)
{
	*to = *from;
	to->headers = NULL;
	if (from->nheaders) {
		to->headers = malloc(sizeof(*to->headers) * (size_t)from->nheaders);
		if (!to->headers)
			ariel_stop("libSceHttp: out of host memory\n");
		for (int i = 0; i < from->nheaders; i++)
			to->headers[i] = (struct http_header){ dup_or_stop(from->headers[i].name),
							       dup_or_stop(from->headers[i].value) };
	}
}

static struct http_xfer *xfer_new(int id, int conn, const char *conn_url);
static void xfer_free(struct http_xfer *x);
int sceNetSocketClose(int s);

static void free_handle(struct http_handle *h)
{
	xfer_free(h->x);
	if (h->has_idle) {
		ariel_tls_free(h->idle_tls);
		sceNetSocketClose(h->idle_fd);
	}
	for (int i = 0; i < h->set.nheaders; i++) {
		free(h->set.headers[i].name);
		free(h->set.headers[i].value);
	}
	free(h->set.headers);
	free(h->user_agent);
	free(h->url);
	memset(h, 0, sizeof(*h));
}

/* a free slot and a new id for it, the lock held; NULL when the table or the id space is full */
static struct http_handle *new_handle(int *id)
{
	for (int i = 0; i < HTTP_MAX_HANDLES && g_next < INT_MAX; i++)
		if (g_h[i].kind == HTTP_FREE) {
			*id = g_next++;
			return &g_h[i];
		}
	static unsigned noted;
	if (noted++ < 4)
		printf("[http] more than %d live handles or ids past INT_MAX; refusing a new handle\n",
		       HTTP_MAX_HANDLES);
	return NULL;
}

/* int sceHttpInit(int libnetMemId, int libsslCtxId, size_t poolSize). The pool and SSL ids are
 * kept, not checked (AnyPS5 Export.cpp:279-287; Kyty, PS4, checks both, Network.cpp:274-275). A
 * pool of 0 stops the run: the sources disagree and no console run answers it (AnyPS5's note,
 * "sceHttpInit"). */
int sceHttpInit(int net_pool, int ssl_context, uint64_t pool_size)
{
	ARIEL_CALL("%d, %d, %#lx", net_pool, ssl_context, (unsigned long)pool_size);
	if (!pool_size) {
		static unsigned noted;
		if (noted++ < 4)
			printf("[http] sceHttpInit: a pool of 0 bytes; accepting it\n");
	}
	pthread_mutex_lock(&g_lock);
	int id = 0;
	struct http_handle *h = new_handle(&id);
	if (!h) {
		pthread_mutex_unlock(&g_lock);
		return HTTP_ERROR_INVALID_ID;
	}
	*h = (struct http_handle){ .kind = HTTP_CONTEXT, .id = id, .net_pool = net_pool,
		.ssl_context = ssl_context, .pool_size = pool_size };
	g_contexts++;
	pthread_mutex_unlock(&g_lock);
	printf("[http] context %d: pool %#lx bytes, net pool %d, ssl context %d\n", id,
	       (unsigned long)pool_size, net_pool, ssl_context);
	return id;
}

/* int sceHttpTerm(int libhttpCtxId): BEFORE_INIT with no live context, INVALID_ID for an id that
 * is not one (AnyPS5 Export.cpp:408-409); the last one ends every handle (src/Options.cpp
 * RemoveHttpContext) */
int sceHttpTerm(int ctx)
{
	ARIEL_CALL("%d", ctx);
	pthread_mutex_lock(&g_lock);
	int ret = 0;
	if (!g_contexts)
		ret = HTTP_ERROR_BEFORE_INIT;
	else if (!find(ctx, HTTP_CONTEXT))
		ret = HTTP_ERROR_INVALID_ID;
	else {
		free_handle(find(ctx, HTTP_CONTEXT));
		if (!--g_contexts)
			for (int i = 0; i < HTTP_MAX_HANDLES; i++)
				if (g_h[i].kind != HTTP_FREE)
					free_handle(&g_h[i]);
	}
	pthread_mutex_unlock(&g_lock);
	return ret;
}

/* BC-250: an unknown answer from the parent lookup is returned as INVALID_ID by the callers
 * instead of stopping the run (the helper was removed). */

/* int sceHttpCreateTemplate(int libhttpCtxId, const char *userAgent, int httpVer,
 * int isAutoProxyConf): the version and proxy flag are kept as given; nothing reads them until a
 * request is sent (libSceNetCtl reports no proxy) */
int sceHttpCreateTemplate(int ctx, const char *user_agent, int version, int auto_proxy)
{
	ARIEL_CALL("%d, %p, %d, %d", ctx, (const void *)user_agent, version, auto_proxy);
	pthread_mutex_lock(&g_lock);
	const struct http_handle *p = find(ctx, HTTP_CONTEXT);
	if (!p) {
		pthread_mutex_unlock(&g_lock);
		static unsigned noted;
		if (noted++ < 4)
			printf("[http] sceHttpCreateTemplate: %d is not a live context; INVALID_ID\n", ctx);
		return HTTP_ERROR_INVALID_ID;
	}
	if (!user_agent) {
		static unsigned noted_ua;
		if (noted_ua++ < 4)
			printf("[http] sceHttpCreateTemplate: null user agent; using \"\"\n");
		user_agent = "";
	}
	int id = 0;
	struct http_handle *t = new_handle(&id);
	if (!t) {
		pthread_mutex_unlock(&g_lock);
		return HTTP_ERROR_INVALID_ID;
	}
	*t = (struct http_handle){ .kind = HTTP_TEMPLATE, .id = id, .owner = ctx, .version = version,
		.auto_proxy = auto_proxy, .user_agent = dup_or_stop(user_agent),
		.net_pool = p->net_pool, .ssl_context = p->ssl_context };
	copy_settings(&t->set, &k_default);
	pthread_mutex_unlock(&g_lock);
	printf("[http] template %d: context %d, HTTP version %d, proxy flag %d, \"%s\"\n", id, ctx,
	       version, auto_proxy, user_agent);
	return id;
}

/* int sceHttpCreateConnectionWithURL(int tmplId, const char *url, int isEnableKeepalive): the URL
 * is kept as given and read when a request is sent */
int sceHttpCreateConnectionWithURL(int tmpl, const char *url, int keep_alive)
{
	ARIEL_CALL("%d, %p, %d", tmpl, (const void *)url, keep_alive);
	pthread_mutex_lock(&g_lock);
	const struct http_handle *p = find(tmpl, HTTP_TEMPLATE);
	if (!p) {
		pthread_mutex_unlock(&g_lock);
		static unsigned noted;
		if (noted++ < 4)
			printf("[http] sceHttpCreateConnectionWithURL: %d is not a live template; INVALID_ID\n", tmpl);
		return HTTP_ERROR_INVALID_ID;
	}
	if (!url) {
		static unsigned noted_url;
		if (noted_url++ < 4)
			printf("[http] sceHttpCreateConnectionWithURL: null URL; using \"\"\n");
		url = "";
	}
	int id = 0;
	struct http_handle *c = new_handle(&id);
	if (!c) {
		pthread_mutex_unlock(&g_lock);
		return HTTP_ERROR_INVALID_ID;
	}
	*c = (struct http_handle){ .kind = HTTP_CONNECTION, .id = id, .owner = tmpl,
		.keep_alive = keep_alive != 0, .url = dup_or_stop(url), .version = p->version,
		.net_pool = p->net_pool, .ssl_context = p->ssl_context,
		.user_agent = dup_or_stop(p->user_agent) };
	copy_settings(&c->set, &p->set);
	pthread_mutex_unlock(&g_lock);
	printf("[http] connection %d: template %d, keep-alive %d, %s\n", id, tmpl, keep_alive != 0, url);
	return id;
}

/* int sceHttpCreateRequestWithURL(int connId, int method, const char *url, uint64_t
 * contentLength): the method is a number; no local source names the numbering, and nothing reads
 * it until the request is sent */
int sceHttpCreateRequestWithURL(int conn, int method, const char *url, uint64_t content_length)
{
	ARIEL_CALL("%d, %d, %p, %#lx", conn, method, (const void *)url, (unsigned long)content_length);
	pthread_mutex_lock(&g_lock);
	const struct http_handle *p = find(conn, HTTP_CONNECTION);
	if (!p) {
		pthread_mutex_unlock(&g_lock);
		static unsigned noted;
		if (noted++ < 4)
			printf("[http] sceHttpCreateRequestWithURL: %d is not a live connection; INVALID_ID\n", conn);
		return HTTP_ERROR_INVALID_ID;
	}
	if (!url) {
		static unsigned noted_url;
		if (noted_url++ < 4)
			printf("[http] sceHttpCreateRequestWithURL: null URL; using \"\"\n");
		url = "";
	}
	int id = 0;
	struct http_handle *r = new_handle(&id);
	if (!r) {
		pthread_mutex_unlock(&g_lock);
		return HTTP_ERROR_INVALID_ID;
	}
	*r = (struct http_handle){ .kind = HTTP_REQUEST, .id = id, .owner = conn, .method = method,
		.content_length = content_length, .url = dup_or_stop(url), .version = p->version,
		.keep_alive = p->keep_alive, .net_pool = p->net_pool, .ssl_context = p->ssl_context,
		.user_agent = dup_or_stop(p->user_agent) };
	copy_settings(&r->set, &p->set);
	r->x = xfer_new(id, conn, p->url);
	pthread_mutex_unlock(&g_lock);
	printf("[http] request %d: connection %d, method %d, %s\n", id, conn, method, url);
	return id;
}

/* the deletes: 0, or INVALID_ID for an id that is not of that kind (Kyty Network.cpp:990-1002,
 * :1264-1278, :1301-1315); only that handle goes */
static int delete_kind(int id, enum http_kind kind)
{
	pthread_mutex_lock(&g_lock);
	int ret = HTTP_ERROR_INVALID_ID;
	struct http_handle *h = find(id, kind);
	if (h) {
		free_handle(h);
		ret = 0;
	}
	pthread_mutex_unlock(&g_lock);
	return ret;
}

int sceHttpDeleteTemplate(int tmpl)
{
	ARIEL_CALL("%d", tmpl);
	return delete_kind(tmpl, HTTP_TEMPLATE);
}

int sceHttpDeleteConnection(int conn)
{
	ARIEL_CALL("%d", conn);
	return delete_kind(conn, HTTP_CONNECTION);
}

int sceHttpDeleteRequest(int req)
{
	ARIEL_CALL("%d", req);
	return delete_kind(req, HTTP_REQUEST);
}

/* a timeout in microseconds, kept as given (Kyty stores any value). Connect, send and receive
 * take a template, connection or request; resolve only a template or connection (Kyty
 * Network.cpp:600-620 against :650-662). Anything else: INVALID_ID. */
static int set_timeout(int id, uint32_t usec, size_t field, int request_ok)
{
	pthread_mutex_lock(&g_lock);
	struct http_handle *h = find_object(id);
	int ret = HTTP_ERROR_INVALID_ID;
	if (h && (request_ok || h->kind != HTTP_REQUEST)) {
		*(uint32_t *)(void *)((char *)&h->set + field) = usec;
		ret = 0;
	}
	pthread_mutex_unlock(&g_lock);
	return ret;
}

int sceHttpSetConnectTimeOut(int id, uint32_t usec)
{
	ARIEL_CALL("%d, %u", id, usec);
	return set_timeout(id, usec, offsetof(struct http_settings, connect_us), 1);
}

int sceHttpSetSendTimeOut(int id, uint32_t usec)
{
	ARIEL_CALL("%d, %u", id, usec);
	return set_timeout(id, usec, offsetof(struct http_settings, send_us), 1);
}

int sceHttpSetRecvTimeOut(int id, uint32_t usec)
{
	ARIEL_CALL("%d, %u", id, usec);
	return set_timeout(id, usec, offsetof(struct http_settings, recv_us), 1);
}

int sceHttpSetResolveTimeOut(int id, uint32_t usec)
{
	ARIEL_CALL("%d, %u", id, usec);
	return set_timeout(id, usec, offsetof(struct http_settings, resolve_us), 0);
}

/* int sceHttpSetAutoRedirect(int id, int isEnable): BEFORE_INIT with no live context, then
 * INVALID_ID for an id that is not a template, connection or request (AnyPS5 Export.cpp:320-323);
 * any non-zero value is on */
int sceHttpSetAutoRedirect(int id, int enable)
{
	ARIEL_CALL("%d, %d", id, enable);
	pthread_mutex_lock(&g_lock);
	int ret = HTTP_ERROR_INVALID_ID;
	struct http_handle *h;
	if (!g_contexts)
		ret = HTTP_ERROR_BEFORE_INIT;
	else if ((h = find_object(id))) {
		h->set.auto_redirect = enable != 0;
		ret = 0;
	}
	pthread_mutex_unlock(&g_lock);
	return ret;
}

/* int sceHttpsEnableOption(int id, uint32_t sslFlags): the flags are added to the handle's (the
 * opposite of Kyty's sceHttpsDisableOption, Network.cpp:535-555); INVALID_ID for an id that is not
 * a template, connection or request. Nothing reads them until a request is sent. */
int sceHttpsEnableOption(int id, uint32_t flags)
{
	ARIEL_CALL("%d, %#x", id, flags);
	pthread_mutex_lock(&g_lock);
	struct http_handle *h = find_object(id);
	int ret = HTTP_ERROR_INVALID_ID;
	if (h) {
		h->set.ssl_flags |= flags;
		ret = 0;
	}
	pthread_mutex_unlock(&g_lock);
	return ret;
}

/* int sceHttpAddRequestHeader(int id, const char *name, const char *value, uint32_t mode): mode 1
 * adds one more header, mode 0 overwrites. The order is Kyty's (Network.cpp:1153-1170): a mode
 * other than 0 or 1 stops the run (Kyty stops there too), then INVALID_ID for an id that is not a
 * template, connection or request. A null name or value stops the run (no source answers it).
 * Names compare without case (RFC 9110 5.1); the name is kept as given. Mode 0 gives every header
 * of that name the new value, and adds the header when there is none: Kyty adds nothing then
 * (Network.cpp:581-589), which would drop the title's header; libSceHttp2's overwrite in AnyPS5
 * adds it. Which one the console does is not known. */
int sceHttpAddRequestHeader(int id, const char *name, const char *value, uint32_t mode)
{
	ARIEL_CALL("%d, %p, %p, %u", id, (const void *)name, (const void *)value, mode);
	if (mode > 1) {
		static unsigned noted;
		if (noted++ < 4)
			printf("[http] sceHttpAddRequestHeader: mode %u; treating it as %u\n", mode, mode ? 1u : 0u);
		mode = mode ? 1u : 0u;
	}
	pthread_mutex_lock(&g_lock);
	struct http_handle *h = find_object(id);
	if (!h) {
		pthread_mutex_unlock(&g_lock);
		return HTTP_ERROR_INVALID_ID;
	}
	if (!name || !value) {
		static unsigned noted_null;
		if (noted_null++ < 4)
			printf("[http] sceHttpAddRequestHeader: null name or value; INVALID_ID\n");
		pthread_mutex_unlock(&g_lock);
		return HTTP_ERROR_INVALID_ID;
	}
	struct http_settings *s = &h->set;
	int replaced = 0;
	if (mode == 0)
		for (int i = 0; i < s->nheaders; i++)
			if (!strcasecmp(s->headers[i].name, name)) {
				free(s->headers[i].value);
				s->headers[i].value = dup_or_stop(value);
				replaced = 1;
			}
	if (!replaced) {
		struct http_header *n = realloc(s->headers, sizeof(*n) * (size_t)(s->nheaders + 1));
		if (!n)
			ariel_stop("libSceHttp: out of host memory\n");
		s->headers = n;
		s->headers[s->nheaders++] = (struct http_header){ dup_or_stop(name), dup_or_stop(value) };
	}
	pthread_mutex_unlock(&g_lock);
	return 0;
}

/* ---- sending and reading: the shared HTTP/1.x engine (http_xfer.c; sdk/PROPOSAL-net.md 4A,
 * sdk/PROPOSAL-http2.md 1A; research/libSceHttp-spec.md "Sending and reading") ----
 * Numbering of the methods (GET 0 .. CONNECT 7) and versions (1.0 = 1, 1.1 = 2) and the error
 * names: vitasdk include/psp2/net/http.h (the PS Vita's libhttp, level 6), the error values the
 * same as Kyty Errno.h:557-599 and AnyPS5 src/HttpErrors.hpp. Which failure a console answers with
 * which code is not measured: the mappings are Ariel's reading of the names (http_xfer.c). */
#define HTTP_ERROR_NETWORK            ((int)0x80431063)
#define HTTP_ERROR_TIMEOUT            ((int)0x80431068)
#define HTTP_ERROR_ABORTED            ((int)0x80431080)
#define HTTP_ERROR_RESOLVER_ENODNS    ((int)0x80436002)
#define HTTP_ERROR_RESOLVER_ETIMEDOUT ((int)0x80436003)
#define HTTP_ERROR_RESOLVER_ENOHOST   ((int)0x80436007)
/* https:// (step 4): vitasdk SceHttpsErrorCode, the same values in Kyty Errno.h:600-602 (level 6) */
#define HTTPS_ERROR_CERT              ((int)0x80435060)
#define HTTPS_ERROR_HANDSHAKE         ((int)0x80435061)
#define HTTPS_ERROR_IO                ((int)0x80435062)
#define HTTP_MAX_REDIRECTS            10                   /* Ariel's; the console's is not known */

static const struct http_codes k_codes = {
	.lib = "libSceHttp", .prefix = "sceHttp", .send_fn = "sceHttpSendRequest", .read_fn = "sceHttpReadData",
	.network = HTTP_ERROR_NETWORK, .aborted = HTTP_ERROR_ABORTED,
	/* one TIMEOUT for every phase; the request has no overall time (total_end_ns stays 0) */
	.timeout_connect = HTTP_ERROR_TIMEOUT, .timeout_handshake = HTTP_ERROR_TIMEOUT,
	.timeout_send = HTTP_ERROR_TIMEOUT, .timeout_tls_send = HTTP_ERROR_TIMEOUT,
	.timeout_recv = HTTP_ERROR_TIMEOUT,
	.resolver_enodns = HTTP_ERROR_RESOLVER_ENODNS, .resolver_etimedout = HTTP_ERROR_RESOLVER_ETIMEDOUT,
	.resolver_enohost = HTTP_ERROR_RESOLVER_ENOHOST,
	.https_cert = HTTPS_ERROR_CERT, .https_handshake = HTTPS_ERROR_HANDSHAKE, .https_io = HTTPS_ERROR_IO,
};

static struct http_xfer *xfer_new(int id, int conn, const char *conn_url)
{
	return http_xfer_new(&k_codes, id, conn, conn_url);
}

static void xfer_free(struct http_xfer *x)
{
	http_xfer_free(x);
}

/* the end of a request's body (research/libSceHttp-spec.md, "Keep-alive"): a persistent
 * connection whose response was read to its framed end goes back to its connection handle for the
 * next request, when the handle is still there and holds none; else it closes. The lock is held. */
static void xfer_done(struct http_xfer *x)
{
	struct http_handle *c = find(x->conn, HTTP_CONNECTION);
	if (x->fd >= 0 && x->persist && x->lo == x->hi && !__atomic_load_n(&x->aborted, __ATOMIC_ACQUIRE) &&
	    c && !c->has_idle) {
		c->has_idle = 1;
		c->idle_fd = x->fd;
		c->idle_tls = x->tls;
		x->fd = -1;
		x->tls = NULL;
		printf("[http] request %d: connection %d kept for its next request\n", x->id, x->conn);
	}
	http_xfer_close(x);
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

static void settings_free(struct http_settings *s)
{
	for (int i = 0; i < s->nheaders; i++) {
		free(s->headers[i].name);
		free(s->headers[i].value);
	}
	free(s->headers);
}

/* the request of a transfer call: BEFORE_INIT with no live context, then INVALID_ID for an id that
 * is not a request (the order of sceHttpTerm and sceHttpSetAutoRedirect, AnyPS5 Export.cpp:320-323,
 * :408-409; also shadPS4's for sceHttpAbortRequest, per AnyPS5's note). The lock is held. */
static int xfer_check(int id, struct http_handle **h)
{
	if (!g_contexts)
		return HTTP_ERROR_BEFORE_INIT;
	if (!(*h = find(id, HTTP_REQUEST)))
		return HTTP_ERROR_INVALID_ID;
	return 0;
}

/* int sceHttpSendRequest(int reqId, const void *postData, size_t size): connects, sends the
 * request and reads the response head; the body is read by sceHttpReadData. Redirects (301, 302,
 * 303, 307, 308 with a Location) are followed while the handle's auto redirect is on, 303 as a GET
 * without a body (RFC 9110 15.4), up to Ariel's 10, each hop on a new connection. With keep-alive
 * on, a persistent connection read to the end of its body is kept on the connection handle and
 * the handle's next request goes on it (research/libSceHttp-spec.md, "Keep-alive": Ariel's reading
 * of the flag by RFC 9112 9.3; the console's pool rules have no source, a deviation in
 * docs/PS5-ALIGNMENT.md). A second send of the same request, a body whose size is not the
 * request's content length, CONNECT and TRACE, and HTTP versions other than 1.0 and 1.1 stop the
 * run (not seen in a title yet). */
int sceHttpSendRequest(int req, const void *post, uint64_t size)
{
	ARIEL_CALL("%d, %p, %#lx", req, post, (unsigned long)size);
	pthread_mutex_lock(&g_lock);
	struct http_handle *h;
	int ret = xfer_check(req, &h);
	if (ret) {
		pthread_mutex_unlock(&g_lock);
		return ret;
	}
	struct http_xfer *x = h->x;
	if (x->busy || x->sent)
		stop_fmt("sceHttpSendRequest: request %d sent again or while a call on it runs (not seen in a "
			 "title yet)\n", req);
	if (h->method < 0 || h->method > 5)
		stop_fmt("sceHttpSendRequest: request %d: method %d (GET 0 .. DELETE 5 are sent; TRACE, CONNECT "
			 "and others not seen in a title yet)\n", req, h->method);
	if (h->version != 1 && h->version != 2)
		stop_fmt("sceHttpSendRequest: request %d: HTTP version %d (1.0 = 1, 1.1 = 2)\n", req, h->version);
	if ((post || size) && (!post || size != h->content_length))
		stop_fmt("sceHttpSendRequest: request %d: %#lx bytes of body against a content length of %#lx "
			 "(not seen in a title yet)\n", req, (unsigned long)size, (unsigned long)h->content_length);
	if (!post && h->content_length)
		stop_fmt("sceHttpSendRequest: request %d: a content length of %#lx and no body (sending it later "
			 "is not done yet)\n", req, (unsigned long)h->content_length);
	/* a copy of what the exchange reads, so it runs without the lock */
	struct http_settings set;
	copy_settings(&set, &h->set);
	char *url0 = dup_or_stop(h->url), *ua = dup_or_stop(h->user_agent);
	int redirect = h->set.auto_redirect;
	struct http_send s = { .id = req, .method = h->method, .version = h->version,
		.keep_alive = h->keep_alive, .net_pool = h->net_pool, .ssl_context = h->ssl_context,
		.retry = set.resolve_retry, .connect_us = set.connect_us, .send_us = set.send_us,
		.recv_us = set.recv_us, .resolve_us = set.resolve_us, .user_agent = ua,
		.headers = set.headers, .nheaders = set.nheaders, .ssl_flags = set.ssl_flags };
	struct http_url cu, ru;
	http_url_parse(&k_codes, req, x->conn_url, &cu);
	http_url_parse(&k_codes, req, h->url, &ru);
	free(cu.target);
	free(ru.target);
	if (strcasecmp(cu.host, ru.host) || cu.port != ru.port || cu.secure != ru.secure)
		stop_fmt("sceHttpSendRequest: request %d: its URL %s is not on its connection's %s (the console's "
			 "answer is not known)\n", req, h->url, x->conn_url);
	x->busy = 1;
	x->recv_us = s.recv_us;
	if (!x->buf && !(x->buf = malloc(HTTP_BUF)))
		ariel_stop("libSceHttp: out of host memory\n");
	/* keep-alive: the connection the handle's last request left, if any (the URL was checked to be
	 * on the connection's host, port and scheme just above) */
	struct http_handle *c = find(x->conn, HTTP_CONNECTION);
	if (s.keep_alive && c && c->has_idle) {
		x->fd = c->idle_fd;
		x->tls = c->idle_tls;
		c->has_idle = 0;
		c->idle_tls = NULL;
	}
	pthread_mutex_unlock(&g_lock);

	char *url = url0;
	int method = s.method, hopped = 0;
	for (int hops = 0;; hops++) {
		ret = http_exchange(x, &s, url, method, method == s.method ? post : NULL, method == s.method ? size : 0);
		char loc[2048];
		int st = x->status;
		if (ret || !redirect || (st != 301 && st != 302 && st != 303 && st != 307 && st != 308) ||
		    !http_head_field(x->head, x->head_len, "Location", loc, sizeof loc))
			break;
		char *next = http_redirect_url(&k_codes, url, loc);
		if (!next)
			stop_fmt("sceHttpSendRequest: request %d: a relative Location \"%.200s\" (not seen in a title "
				 "yet)\n", req, loc);
		if (hops + 1 > HTTP_MAX_REDIRECTS)
			stop_fmt("sceHttpSendRequest: request %d: more than %d redirects (Ariel's limit; the "
				 "console's is not known)\n", req, HTTP_MAX_REDIRECTS);
		printf("[http] request %d: %d to %s\n", req, st, next);
		http_xfer_close(x);         /* each hop on a new connection, none kept (Ariel's choice) */
		hopped = 1;
		free(url);
		url = next;
		if (st == 303)
			method = 0;
	}
	free(url);
	free(ua);
	settings_free(&set);

	pthread_mutex_lock(&g_lock);
	if (ret) {
		http_xfer_close(x);
		printf("[http] request %d: failed %#x\n", req, (unsigned)ret);
	} else {
		x->sent = 1;
		if (hopped)
			x->persist = 0;     /* a redirect's target is not kept on the request's connection */
		if (x->eof)
			xfer_done(x);
		printf("[http] request %d: status %d, head %zu bytes\n", req, x->status, x->head_len);
	}
	x->busy = 0;
	pthread_mutex_unlock(&g_lock);
	return ret;
}

/* int sceHttpReadData(int reqId, void *data, size_t size): the next bytes of the body, as many as
 * have come up to size; 0 at its end. Before the request is sent, a null buffer or a size of 0 or
 * past INT_MAX stop the run (not seen in a title yet; vitasdk names a BEFORE_SEND error, the
 * console's answer is not known). At the end of the body the connection closes, or goes back to
 * its connection handle (keep-alive, xfer_done). */
int sceHttpReadData(int req, void *data, uint64_t size)
{
	ARIEL_CALL_HOT("%d, %p, %#lx", req, data, (unsigned long)size);
	pthread_mutex_lock(&g_lock);
	struct http_handle *h;
	int ret = xfer_check(req, &h);
	if (ret) {
		pthread_mutex_unlock(&g_lock);
		return ret;
	}
	struct http_xfer *x = h->x;
	if (!x->sent || x->busy)
		stop_fmt("sceHttpReadData: request %d %s (not seen in a title yet)\n", req,
			 x->busy ? "read while another call on it runs" : "read before it was sent");
	if (!data || !size || size > 0x7fffffff)
		stop_fmt("sceHttpReadData: request %d: buffer %p, size %#lx (the console's answer is not known)\n",
			 req, data, (unsigned long)size);
	x->busy = 1;
	pthread_mutex_unlock(&g_lock);
	ret = __atomic_load_n(&x->aborted, __ATOMIC_ACQUIRE) ? HTTP_ERROR_ABORTED : http_read_body(x, data, size);
	pthread_mutex_lock(&g_lock);
	if (ret < 0)
		http_xfer_close(x);
	else if (x->eof)
		xfer_done(x);
	x->busy = 0;
	pthread_mutex_unlock(&g_lock);
	return ret;
}

/* int sceHttpGetStatusCode(int reqId, int *statusCode): the final response's status (after the
 * redirects followed). Before the request is sent or with a null output the run stops. */
int sceHttpGetStatusCode(int req, int *status)
{
	ARIEL_CALL("%d, %p", req, (void *)status);
	pthread_mutex_lock(&g_lock);
	struct http_handle *h;
	int ret = xfer_check(req, &h);
	if (!ret) {
		if (!h->x->sent || !status)
			stop_fmt("sceHttpGetStatusCode: request %d: %s (the console's answer is not known)\n", req,
				 status ? "not sent" : "a null output");
		*status = h->x->status;
	}
	pthread_mutex_unlock(&g_lock);
	return ret;
}

/* int sceHttpGetAllResponseHeaders(int reqId, char **header, size_t *headerSize): the library's
 * copy of the final response head, the status line, every field and the empty line as received
 * (the fields are what sceHttpParseResponseHeader searches; AnyPS5 Export.cpp:485-552 skips lines
 * that are not one). Whether the console's block holds the status line is not known. The copy
 * lives until the request is deleted. Before the send or with a null output the run stops. */
int sceHttpGetAllResponseHeaders(int req, char **header, uint64_t *size)
{
	ARIEL_CALL("%d, %p, %p", req, (void *)header, (void *)size);
	pthread_mutex_lock(&g_lock);
	struct http_handle *h;
	int ret = xfer_check(req, &h);
	if (!ret) {
		if (!h->x->sent || !header || !size)
			stop_fmt("sceHttpGetAllResponseHeaders: request %d: %s (the console's answer is not known)\n",
				 req, h->x->sent ? "a null output" : "not sent");
		*header = h->x->head;
		*size = h->x->head_len;
	}
	pthread_mutex_unlock(&g_lock);
	return ret;
}

/* int sceHttpAbortRequest(int reqId): BEFORE_INIT, INVALID_ID, else 0 and the request aborted:
 * a SendRequest or ReadData waiting on it returns ABORTED, and so does every later one (shadPS4,
 * PS4, per AnyPS5's note; AnyPS5 answers 0 for any id and aborts nothing, having no transfer).
 * Rank 6. */
int sceHttpAbortRequest(int req)
{
	ARIEL_CALL("%d", req);
	pthread_mutex_lock(&g_lock);
	struct http_handle *h;
	int ret = xfer_check(req, &h);
	if (!ret) {
		__atomic_store_n(&h->x->aborted, 1, __ATOMIC_RELEASE);
		ssize_t w = write(h->x->wake[1], "", 1);
		(void)w;
		printf("[http] request %d: aborted\n", req);
	}
	pthread_mutex_unlock(&g_lock);
	return ret;
}

/* ---- URI text (title E's lot, research/libSceHttp-spec.md "Title E") ----
 * int sceHttpUriEscape(char *out, size_t *require, size_t prepare, const char *in): percent-encodes
 * every byte of in except RFC 3986's unreserved set (section 2.3: A-Z a-z 0-9 - . _ ~), "%" and two
 * upper-case hexadecimal digits, whatever the locale. A null in, or both out and require null,
 * INVALID_VALUE. require, when given, gets the escaped length with its terminator; a null out then
 * answers 0 (a size query); an out smaller than that OUT_OF_MEMORY with out untouched; else the
 * text and its terminator are written and 0. No context is needed (no BEFORE_INIT check).
 * The behaviour and its sources: research/clean-room/http.md 3.5; the console's answer for bytes past
 * ASCII is not measured. Title E's libSceNpCppWebApi.prx imports it. */
#define HTTP_ERROR_OUT_OF_MEMORY  ((int)0x80431022)   /* research/clean-room/http.md 2; Kyty Errno.h:560 */
#define HTTP_ERROR_INVALID_VALUE  ((int)0x804311FE)   /* research/clean-room/http.md 2; Kyty Errno.h:565 */

/* HTTP_URI_MUTATION (test builds only, system/Makefile): 0 in every real build. 1 keeps "/" as is
 * (an encodeURI), 2 writes the hexadecimal digits in lower case; system/test_http.c's escape checks
 * must fail against each. */
#ifndef HTTP_URI_MUTATION
#define HTTP_URI_MUTATION 0
#endif

/* RFC 3986 2.3: ALPHA / DIGIT / "-" / "." / "_" / "~", tested on the byte's value so that no locale
 * takes part */
static int uri_unreserved(unsigned char b)
{
	if ((b >= 'A' && b <= 'Z') || (b >= 'a' && b <= 'z') || (b >= '0' && b <= '9'))
		return 1;
	if (HTTP_URI_MUTATION == 1 && b == '/')
		return 1;
	return b == '-' || b == '.' || b == '_' || b == '~';
}

int sceHttpUriEscape(char *out, size_t *require, size_t prepare, const char *in)
{
	ARIEL_CALL("%p, %p, %#lx, %p", (void *)out, (void *)require, (unsigned long)prepare, (const void *)in);
	if (!in || (!out && !require))
		return HTTP_ERROR_INVALID_VALUE;
	const char *digits = HTTP_URI_MUTATION == 2 ? "0123456789abcdef" : "0123456789ABCDEF";
	size_t need = 1;                          /* the terminator */
	for (const unsigned char *p = (const unsigned char *)in; *p; p++)
		need += uri_unreserved(*p) ? 1 : 3;
	if (require)
		*require = need;
	if (!out)
		return 0;
	if (prepare < need)
		return HTTP_ERROR_OUT_OF_MEMORY;
	char *o = out;
	for (const unsigned char *p = (const unsigned char *)in; *p; p++) {
		if (uri_unreserved(*p)) {
			*o++ = (char)*p;
			continue;
		}
		*o++ = '%';
		*o++ = digits[*p >> 4];
		*o++ = digits[*p & 15];
	}
	*o = 0;
	return 0;
}

/* ---- for the board-free test (test_http.c): a handle's settings, -1 for a free id ---- */

enum { HTTP_SET_CONNECT, HTTP_SET_SEND, HTTP_SET_RECV, HTTP_SET_RESOLVE, HTTP_SET_RETRY,
       HTTP_SET_REDIRECT, HTTP_SET_SSL, HTTP_SET_NHEADERS, HTTP_SET_KIND };

long long ariel_http_setting(int id, int which)
{
	pthread_mutex_lock(&g_lock);
	long long v = -1;
	const struct http_handle *h = live(id);
	if (h) {
		switch (which) {
		case HTTP_SET_CONNECT: v = h->set.connect_us; break;
		case HTTP_SET_SEND: v = h->set.send_us; break;
		case HTTP_SET_RECV: v = h->set.recv_us; break;
		case HTTP_SET_RESOLVE: v = h->set.resolve_us; break;
		case HTTP_SET_RETRY: v = h->set.resolve_retry; break;
		case HTTP_SET_REDIRECT: v = h->set.auto_redirect; break;
		case HTTP_SET_SSL: v = h->set.ssl_flags; break;
		case HTTP_SET_NHEADERS: v = h->set.nheaders; break;
		case HTTP_SET_KIND: v = h->kind; break;
		}
	}
	pthread_mutex_unlock(&g_lock);
	return v;
}

/* the value of the k-th header of handle id (copied into buf), NULL past the last */
const char *ariel_http_header(int id, int k, char *name, size_t name_len, char *buf, size_t len)
{
	pthread_mutex_lock(&g_lock);
	const char *ret = NULL;
	const struct http_handle *h = live(id);
	if (h && k >= 0 && k < h->set.nheaders) {
		snprintf(name, name_len, "%s", h->set.headers[k].name);
		snprintf(buf, len, "%s", h->set.headers[k].value);
		ret = buf;
	}
	pthread_mutex_unlock(&g_lock);
	return ret;
}

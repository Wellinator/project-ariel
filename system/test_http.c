// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libSceHttp's handles and settings (libs/http.c) against
 * research/libSceHttp-spec.md. Run by `make -C system check`. Exit 0 = every expectation held and
 * every control failed as it must.
 */
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <errno.h>
#include <netdb.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include <openssl/pem.h>
#include <openssl/ssl.h>
#include <openssl/x509v3.h>

#include "process.h"
#include "tls.h"

struct ariel_process g_ariel;
static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }
void ariel_stop(const char *why) { printf("[stop] %s", why); fflush(stdout); _exit(7); }
uint64_t sceKernelGetProcessTimeCounter(void) { return 0; }   /* for kernel_apr.c; kernel_time.c is not part of this test */

int sceHttpInit(int net_pool, int ssl_context, uint64_t pool_size);
int sceHttpTerm(int ctx);
int sceHttpCreateTemplate(int ctx, const char *user_agent, int version, int auto_proxy);
int sceHttpCreateConnectionWithURL(int tmpl, const char *url, int keep_alive);
int sceHttpCreateRequestWithURL(int conn, int method, const char *url, uint64_t content_length);
int sceHttpDeleteTemplate(int tmpl);
int sceHttpDeleteConnection(int conn);
int sceHttpDeleteRequest(int req);
int sceHttpSetConnectTimeOut(int id, uint32_t usec);
int sceHttpSetSendTimeOut(int id, uint32_t usec);
int sceHttpSetRecvTimeOut(int id, uint32_t usec);
int sceHttpSetResolveTimeOut(int id, uint32_t usec);
int sceHttpSetAutoRedirect(int id, int enable);
int sceHttpsEnableOption(int id, uint32_t flags);
int sceHttpAddRequestHeader(int id, const char *name, const char *value, uint32_t mode);
int sceHttpUriEscape(char *out, size_t *require, size_t prepare, const char *in);
long long ariel_http_setting(int id, int which);
const char *ariel_http_header(int id, int k, char *name, size_t name_len, char *buf, size_t len);

enum { S_CONNECT, S_SEND, S_RECV, S_RESOLVE, S_RETRY, S_REDIRECT, S_SSL, S_NHEADERS, S_KIND };
enum { K_CONTEXT = 1, K_TEMPLATE, K_CONNECTION, K_REQUEST };

#define BEFORE_INIT ((int)0x80431001)
#define INVALID_ID  ((int)0x80431100)

static int g_bad, g_checks;
static void expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got != want) {
		printf("[bad] %s: got %#llx, want %#llx\n", what, (unsigned long long)got, (unsigned long long)want);
		g_bad++;
	}
}

/* one call in a fork; the exit status: 7 when the call stops the run, else 0 */
enum { F_INIT0, F_TMPL_NOTCTX, F_TMPL_NULLUA, F_TMPL_OK, F_CONN_NOTTMPL, F_CONN_NULL, F_REQ_NOTCONN,
       F_REQ_NULL, F_HDR_MODE2, F_HDR_MODE2_BADID, F_HDR_NULLVAL };
static int stop_status(int which, int a)
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		switch (which) {
		case F_INIT0: sceHttpInit(1, 1, 0); break;
		case F_TMPL_NOTCTX: sceHttpCreateTemplate(a, "UA", 2, 1); break;
		case F_TMPL_NULLUA: sceHttpCreateTemplate(a, NULL, 2, 1); break;
		case F_TMPL_OK: sceHttpCreateTemplate(a, "UA", 2, 1); break;
		case F_CONN_NOTTMPL: sceHttpCreateConnectionWithURL(a, "http://x/", 1); break;
		case F_CONN_NULL: sceHttpCreateConnectionWithURL(a, NULL, 1); break;
		case F_REQ_NOTCONN: sceHttpCreateRequestWithURL(a, 0, "http://x/a", 0); break;
		case F_REQ_NULL: sceHttpCreateRequestWithURL(a, 0, NULL, 0); break;
		case F_HDR_MODE2: sceHttpAddRequestHeader(a, "X-A", "1", 2); break;
		case F_HDR_MODE2_BADID: sceHttpAddRequestHeader(9999, "X-A", "1", 2); break;
		case F_HDR_NULLVAL: sceHttpAddRequestHeader(a, "X-A", NULL, 1); break;
		}
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static void expect_header(const char *what, int id, int k, const char *name, const char *value)
{
	char n[64], v[64];
	const char *got = ariel_http_header(id, k, n, sizeof n, v, sizeof v);
	g_checks++;
	if (!got || strcmp(n, name) || strcmp(v, value)) {
		printf("[bad] %s: header %d is %s: %s, want %s: %s\n", what, k, got ? n : "(none)",
		       got ? v : "", name, value);
		g_bad++;
	}
}

/* ---- sending and reading against a loopback server (research/libSceHttp-spec.md, "Sending and
 * reading"). The server is a thread of this process on 127.0.0.1; names go through net.c's resolver
 * with its lookup replaced. ---- */
int sceHttpSendRequest(int req, const void *post, uint64_t size);
int sceHttpReadData(int req, void *data, uint64_t size);
int sceHttpGetStatusCode(int req, int *status);
int sceHttpGetAllResponseHeaders(int req, char **header, uint64_t *size);
int sceHttpAbortRequest(int req);
extern int (*ariel_net_resolver_lookup)(const char *name, uint32_t *addr, int max, int *n);
extern const char *ariel_net_resolv_conf;

#define NETWORK   ((int)0x80431063)
#define TIMEOUT   ((int)0x80431068)
#define ABORTED   ((int)0x80431080)
#define R_ENOHOST ((int)0x80436007)

static int g_port;
static pthread_mutex_t g_req_lock = PTHREAD_MUTEX_INITIALIZER;
static char g_last_req[4096];     /* the last request the server read: head and body */

/* the TLS servers (step 4), one per certificate: a test CA's, another CA's, an expired one, one
 * for another name, and the test CA's on a server that speaks TLS 1.3 only */
enum { TLS_GOOD, TLS_OTHER_CA, TLS_EXPIRED, TLS_WRONG_NAME, TLS_ONLY13, TLS_N };
static int g_tls_port[TLS_N];

static void put(int fd, const char *s)
{
	size_t n = strlen(s);
	while (n) {
		ssize_t w = send(fd, s, n, MSG_NOSIGNAL);
		if (w <= 0)
			return;
		s += w;
		n -= (size_t)w;
	}
}

static void wait_close(int fd)
{
	char b[256];
	while (recv(fd, b, sizeof b, 0) > 0)
		;
}

static void *serve_one(void *arg)
{
	int fd = (int)(intptr_t)arg;
	char req[4096];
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
	const char *cl = strcasestr(req, "\r\nContent-Length:");
	size_t body = cl ? strtoul(cl + 17, NULL, 10) : 0, have = n - (size_t)(end + 4 - req);
	while (have < body && n < sizeof req - 1) {
		ssize_t r = recv(fd, req + n, sizeof req - 1 - n, 0);
		if (r <= 0)
			break;
		n += (size_t)r;
		have += (size_t)r;
		req[n] = 0;
	}
	pthread_mutex_lock(&g_req_lock);
	snprintf(g_last_req, sizeof g_last_req, "%s", req);
	pthread_mutex_unlock(&g_req_lock);
	char path[256] = "", out[1024];
	sscanf(req, "%*s %255s", path);
	if (!strcmp(path, "/plain"))
		put(fd, "HTTP/1.1 200 OK\r\nContent-Length: 5\r\nX-Test: a\r\n\r\nhello");
	else if (!strcmp(path, "/chunked"))
		put(fd, "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n3\r\nabc\r\n4;x=1\r\ndefg\r\n"
			"0\r\nT: 1\r\n\r\n");
	else if (!strcmp(path, "/redir"))
		put(fd, "HTTP/1.1 302 Found\r\nLocation: /plain\r\nContent-Length: 0\r\n\r\n");
	else if (!strcmp(path, "/abs")) {
		snprintf(out, sizeof out, "HTTP/1.1 301 Moved\r\nLocation: http://127.0.0.1:%d/chunked\r\n"
			 "Content-Length: 0\r\n\r\n", g_port);
		put(fd, out);
	} else if (!strcmp(path, "/see"))
		put(fd, "HTTP/1.1 303 See Other\r\nLocation: /method\r\nContent-Length: 0\r\n\r\n");
	else if (!strcmp(path, "/method") || !strcmp(path, "/post")) {
		char m[16] = "";
		sscanf(req, "%15s", m);
		char b[64];
		snprintf(b, sizeof b, "%s %zu", m, have);
		snprintf(out, sizeof out, "HTTP/1.1 200 OK\r\nContent-Length: %zu\r\n\r\n%s", strlen(b), b);
		put(fd, out);
	} else if (!strcmp(path, "/close")) {
		put(fd, "HTTP/1.0 200 OK\r\nX-A: 1\r\n\r\nuntil-close");
	} else if (!strcmp(path, "/cont"))
		put(fd, "HTTP/1.1 100 Continue\r\n\r\nHTTP/1.1 204 No Content\r\n\r\n");
	else if (!strcmp(path, "/missing"))
		put(fd, "HTTP/1.1 404 Not Found\r\nContent-Length: 2\r\n\r\nnf");
	else if (!strcmp(path, "/slow"))
		wait_close(fd);
	else if (!strcmp(path, "/hang")) {
		put(fd, "HTTP/1.1 200 OK\r\nContent-Length: 10\r\n\r\nabc");
		wait_close(fd);
	} else if (!strcmp(path, "/badchunk"))
		put(fd, "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\nzz\r\n");
	else if (!strcmp(path, "/loop"))
		put(fd, "HTTP/1.1 302 Found\r\nLocation: /loop\r\nContent-Length: 0\r\n\r\n");
	else if (!strcmp(path, "/tls")) {
		snprintf(out, sizeof out, "HTTP/1.1 302 Found\r\nLocation: https://loop.test:%d/plain\r\n"
			 "Content-Length: 0\r\n\r\n", g_tls_port[TLS_GOOD]);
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

/* the board's resolver replaced: literals, "loop.test" is loopback, "nohost.test" has no address */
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

/* ---- keep-alive (research/libSceHttp-spec.md, "Keep-alive"): a server that answers request
 * after request on one connection and counts the connections it accepted. /ka answers "ok" by
 * Content-Length; /kachunk "ok" chunked; /kaclose "ok" with Connection: close and stays open (the
 * client must not reuse it all the same); /kafin "ok", then closes; /kadrop "ok", then reads the
 * next request on that connection and closes it with no answer. ---- */
static int g_ka_port, g_ka_accepts;

static void *ka_serve(void *arg)
{
	int fd = (int)(intptr_t)arg, drop_next = 0;
	char req[4096];
	size_t n = 0;
	for (;;) {
		char *end;
		while (!(end = n ? memmem(req, n, "\r\n\r\n", 4) : NULL)) {
			ssize_t r = n < sizeof req - 1 ? recv(fd, req + n, sizeof req - 1 - n, 0) : -1;
			if (r <= 0)
				goto out;
			n += (size_t)r;
		}
		req[n] = 0;
		size_t used = (size_t)(end + 4 - req);
		const char *cl = strcasestr(req, "\r\nContent-Length:");
		size_t body = cl && cl < end ? strtoul(cl + 17, NULL, 10) : 0;
		while (n < used + body) {
			ssize_t r = n < sizeof req - 1 ? recv(fd, req + n, sizeof req - 1 - n, 0) : -1;
			if (r <= 0)
				goto out;
			n += (size_t)r;
		}
		used += body;
		if (drop_next)
			break;
		char path[256] = "";
		sscanf(req, "%*s %255s", path);
		int fin = 0;
		if (!strcmp(path, "/kachunk"))
			put(fd, "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n2\r\nok\r\n0\r\n\r\n");
		else if (!strcmp(path, "/kaclose"))
			put(fd, "HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: 2\r\n\r\nok");
		else
			put(fd, "HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nok");
		fin = !strcmp(path, "/kafin");
		drop_next = !strcmp(path, "/kadrop");
		if (fin)
			break;
		memmove(req, req + used, n - used);
		n -= used;
	}
out:
	close(fd);
	return NULL;
}

static void *ka_server(void *arg)
{
	int ls = (int)(intptr_t)arg;
	for (;;) {
		int fd = accept(ls, NULL, NULL);
		if (fd < 0)
			continue;
		__atomic_add_fetch(&g_ka_accepts, 1, __ATOMIC_RELEASE);
		pthread_t t;
		pthread_create(&t, NULL, ka_serve, (void *)(intptr_t)fd);
		pthread_detach(t);
	}
	return NULL;
}

static int g_tmpl;

/* a connection and a request on base + path */
static int make_req(const char *host, const char *path, int method, uint64_t content_length, int keep_alive)
{
	char url[256];
	snprintf(url, sizeof url, "http://%s:%d%s", host, g_port, path);
	int c = sceHttpCreateConnectionWithURL(g_tmpl, url, keep_alive);
	return sceHttpCreateRequestWithURL(c, method, url, content_length);
}

/* the whole body in small reads; the byte count, or the first error answer */
static int read_all(int r, char *out, size_t cap)
{
	size_t n = 0;
	for (;;) {
		int got = sceHttpReadData(r, out + n, n + 4 < cap ? 4 : cap - n);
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

struct bg { int req, ret, read; };
static void *bg_call(void *arg)
{
	struct bg *b = arg;
	char buf[16];
	b->ret = b->read ? sceHttpReadData(b->req, buf, sizeof buf) : sceHttpSendRequest(b->req, NULL, 0);
	return NULL;
}

/* a send (and a whole read) in a fork; 7 when it stops the run, else 0 */
static int send_status(const char *path, int read)
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		int r = make_req("127.0.0.1", path, 0, 0, 1);
		char buf[64];
		if (sceHttpSendRequest(r, NULL, 0) == 0 && read)
			read_all(r, buf, sizeof buf);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static int has(const char *hay, const char *needle)
{
	return strstr(hay, needle) != NULL;
}

/* ---- https:// (sdk/PROPOSAL-net.md step 4): test CAs made here with OpenSSL's API ---- */

int sceSslInit(uint64_t pool_size);
int sceSslTerm(int id);

#define HTTPS_CERT      ((int)0x80435060)
#define HTTPS_HANDSHAKE ((int)0x80435061)

static int g_ssl;                        /* the libSceSsl context sceHttpInit is given */
static SSL_CTX *g_srv[TLS_N];
static pthread_mutex_t g_tls_lock = PTHREAD_MUTEX_INITIALIZER;
static char g_sni[256];                  /* the server name the last TLS client sent, "" for none */
static int g_tls_version;                /* the version the last TLS handshake agreed */
static const char g_ca_path[] = "/tmp/ariel_test_http_ca.pem";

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

static void tls_put(SSL *s, const char *str)
{
	SSL_write(s, str, (int)strlen(str));
}

struct tls_conn { int fd, kind; };
static int g_tls_handshakes;             /* handshakes the TLS servers completed */

/* one TLS connection: the handshake, one request, an answer by path. /plain answers hello and
 * ends with close_notify; /eof sends a body to the close and closes without one; /hang sends 3 of
 * 10 bytes and waits for the client to go. */
static void *tls_serve_one(void *arg)
{
	struct tls_conn c = *(struct tls_conn *)arg;
	free(arg);
	SSL *s = SSL_new(g_srv[c.kind]);
	SSL_set_fd(s, c.fd);
	if (SSL_accept(s) == 1) {
		__atomic_add_fetch(&g_tls_handshakes, 1, __ATOMIC_RELEASE);
	next:
		pthread_mutex_lock(&g_tls_lock);
		const char *sn = SSL_get_servername(s, TLSEXT_NAMETYPE_host_name);
		snprintf(g_sni, sizeof g_sni, "%s", sn ? sn : "");
		g_tls_version = SSL_version(s);
		pthread_mutex_unlock(&g_tls_lock);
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
		pthread_mutex_lock(&g_req_lock);
		snprintf(g_last_req, sizeof g_last_req, "%s", req);
		pthread_mutex_unlock(&g_req_lock);
		char path[256] = "";
		sscanf(req, "%*s %255s", path);
		if (!strcmp(path, "/plain")) {
			tls_put(s, "HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nhello");
			SSL_shutdown(s);
		} else if (!strcmp(path, "/ka")) {          /* keep-alive: the next request on it */
			tls_put(s, "HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nok");
			goto next;
		} else if (!strcmp(path, "/eof"))
			tls_put(s, "HTTP/1.0 200 OK\r\n\r\nuntil-eof");
		else if (!strcmp(path, "/hang")) {
			tls_put(s, "HTTP/1.1 200 OK\r\nContent-Length: 10\r\n\r\nabc");
			char b[64];
			while (SSL_read(s, b, sizeof b) > 0)
				;
		}
	}
	SSL_free(s);
	close(c.fd);
	return NULL;
}

static void *tls_server(void *arg)
{
	int kind = (int)(intptr_t)arg;
	int ls = listen_on(&g_tls_port[kind]);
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

/* the libSceSsl context, the CAs and certificates, the CA file Ariel trusts, the servers */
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
	g_srv[TLS_GOOD] = server_ctx(good, leaf, 0);
	g_srv[TLS_OTHER_CA] = server_ctx(make_cert(leaf, "loop.test", other, other_key, san, -3600, 30 * day), leaf, 0);
	g_srv[TLS_EXPIRED] = server_ctx(make_cert(leaf, "loop.test", ca, ca_key, san, -3 * day, -2 * day), leaf, 0);
	g_srv[TLS_WRONG_NAME] = server_ctx(make_cert(leaf, "wrong.test", ca, ca_key, "DNS:wrong.test", -3600,
						     30 * day), leaf, 0);
	g_srv[TLS_ONLY13] = server_ctx(good, leaf, 1);
	FILE *f = fopen(g_ca_path, "w");
	need(f && PEM_write_X509(f, ca), "the CA file");
	fclose(f);
	ariel_ssl_ca_file = g_ca_path;
	for (int k = 0; k < TLS_N; k++) {
		pthread_t t;
		pthread_create(&t, NULL, tls_server, (void *)(intptr_t)k);
		pthread_detach(t);
	}
	for (int k = 0; k < TLS_N; k++)
		while (!__atomic_load_n(&g_tls_port[k], __ATOMIC_ACQUIRE))
			usleep(1000);
}

static int make_sreq(int kind, const char *host, const char *path)
{
	char url[256];
	snprintf(url, sizeof url, "https://%s:%d%s", host, g_tls_port[kind], path);
	int c = sceHttpCreateConnectionWithURL(g_tmpl, url, 1);
	return sceHttpCreateRequestWithURL(c, 0, url, 0);
}

/* an https send in a fork: extra sslFlags on the request, the SSL context terminated before the
 * send (term 1) or after it while the body is still open (term 2); 7 when it stops the run */
static int tls_status(uint32_t flags, int term)
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		int r = make_sreq(TLS_GOOD, "loop.test", term == 2 ? "/hang" : "/plain");
		if (flags)
			sceHttpsEnableOption(r, flags);
		if (term == 1)
			sceSslTerm(g_ssl);
		sceHttpSendRequest(r, NULL, 0);
		if (term == 2)
			sceSslTerm(g_ssl);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static void tls_tests(void)
{
	char body[256], want[128];
	int status = 0;

	/* by name: the request decrypted on the server, SNI, TLS 1.2 though the server speaks 1.3 */
	int r = make_sreq(TLS_GOOD, "loop.test", "/plain");
	expect("https by name: send", sceHttpSendRequest(r, NULL, 0), 0);
	sceHttpGetStatusCode(r, &status);
	expect("... status 200", status, 200);
	expect("... body hello", read_all(r, body, sizeof body), 5);
	expect("... is hello", !strcmp(body, "hello"), 1);
	pthread_mutex_lock(&g_req_lock);
	snprintf(want, sizeof want, "\r\nHost: loop.test:%d\r\n", g_tls_port[TLS_GOOD]);
	expect("... the server read GET /plain HTTP/1.1", !strncmp(g_last_req, "GET /plain HTTP/1.1\r\n", 21), 1);
	expect("... Host with the port", has(g_last_req, want), 1);
	pthread_mutex_unlock(&g_req_lock);
	pthread_mutex_lock(&g_tls_lock);
	expect("... SNI is the name", !strcmp(g_sni, "loop.test"), 1);
	expect("... TLS 1.2 (the console's only version)", g_tls_version, TLS1_2_VERSION);
	pthread_mutex_unlock(&g_tls_lock);

	/* an IP literal: no SNI, the certificate's IP name matched */
	r = make_sreq(TLS_GOOD, "127.0.0.1", "/plain");
	expect("https to an IP: send", sceHttpSendRequest(r, NULL, 0), 0);
	pthread_mutex_lock(&g_tls_lock);
	expect("... no SNI", g_sni[0], 0);
	pthread_mutex_unlock(&g_tls_lock);
	expect("... body", read_all(r, body, sizeof body), 5);

	/* a body to a close without close_notify */
	r = make_sreq(TLS_GOOD, "loop.test", "/eof");
	expect("https body to the close: send", sceHttpSendRequest(r, NULL, 0), 0);
	expect("... 9 bytes, no close_notify needed", read_all(r, body, sizeof body), 9);

	/* the checks: another CA and another name refused; an expired certificate passes with
	 * NOT_AFTER_CHECK off (the default 0xA7) and is refused with it on; TLS 1.3 only fails the
	 * handshake */
	r = make_sreq(TLS_OTHER_CA, "loop.test", "/plain");
	expect("control: another CA's certificate: HTTPS_ERROR_CERT", sceHttpSendRequest(r, NULL, 0), HTTPS_CERT);
	r = make_sreq(TLS_WRONG_NAME, "loop.test", "/plain");
	expect("another name: HTTPS_ERROR_CERT", sceHttpSendRequest(r, NULL, 0), HTTPS_CERT);
	r = make_sreq(TLS_EXPIRED, "loop.test", "/plain");
	expect("expired, NOT_AFTER_CHECK off: send", sceHttpSendRequest(r, NULL, 0), 0);
	expect("... body", read_all(r, body, sizeof body), 5);
	r = make_sreq(TLS_EXPIRED, "loop.test", "/plain");
	expect("NOT_AFTER_CHECK 0x8 on", sceHttpsEnableOption(r, 0x8), 0);
	expect("expired, NOT_AFTER_CHECK on: HTTPS_ERROR_CERT", sceHttpSendRequest(r, NULL, 0), HTTPS_CERT);
	r = make_sreq(TLS_ONLY13, "loop.test", "/plain");
	expect("a TLS 1.3-only server: HTTPS_ERROR_HANDSHAKE", sceHttpSendRequest(r, NULL, 0), HTTPS_HANDSHAKE);

	/* an http:// redirect to https:// */
	r = make_req("127.0.0.1", "/tls", 0, 0, 1);
	expect("http to https redirect: send", sceHttpSendRequest(r, NULL, 0), 0);
	sceHttpGetStatusCode(r, &status);
	expect("... 200", status, 200);
	expect("... body", read_all(r, body, sizeof body), 5);

	/* abort a read waiting on a TLS connection */
	r = make_sreq(TLS_GOOD, "loop.test", "/hang");
	expect("https /hang: send", sceHttpSendRequest(r, NULL, 0), 0);
	expect("... the 3 bytes that came", sceHttpReadData(r, body, 8), 3);
	struct bg b = { .req = r, .read = 1 };
	pthread_t th;
	double t0 = now_s();
	pthread_create(&th, NULL, bg_call, &b);
	usleep(100000);
	expect("abort the TLS read", sceHttpAbortRequest(r), 0);
	pthread_join(th, NULL);
	expect("... ABORTED", b.ret, ABORTED);
	expect("... at once", now_s() - t0 < 2.0, 1);

	/* keep-alive over TLS: two requests of one connection handle, one handshake */
	char url[128];
	snprintf(url, sizeof url, "https://loop.test:%d/ka", g_tls_port[TLS_GOOD]);
	int c = sceHttpCreateConnectionWithURL(g_tmpl, url, 1);
	int h0 = __atomic_load_n(&g_tls_handshakes, __ATOMIC_ACQUIRE);
	for (int i = 0; i < 2; i++) {
		r = sceHttpCreateRequestWithURL(c, 0, url, 0);
		expect("https keep-alive: send", sceHttpSendRequest(r, NULL, 0), 0);
		expect("... body ok", read_all(r, body, sizeof body), 2);
		sceHttpDeleteRequest(r);
	}
	expect("... two requests, one handshake", __atomic_load_n(&g_tls_handshakes, __ATOMIC_ACQUIRE) - h0, 1);
	expect("... the connection deleted with its kept TLS connection", sceHttpDeleteConnection(c), 0);

	/* stops: a flag bit no source names, SERVER_VERIFY off is not reachable by EnableOption (it
	 * adds); a terminated SSL context; a term while a connection is open. Control: the same harness
	 * with nothing of that does not stop. */
	expect("control: https in a fork does not stop", tls_status(0, 0), 0);
	expect("sslFlags 0x100 stops at an https send", tls_status(0x100, 0), 7);
	expect("https on a terminated SSL context stops", tls_status(0, 1), 7);
	expect("sceSslTerm while a connection is open stops", tls_status(0, 2), 7);
	unlink(g_ca_path);
}

static int ka_conn(int keep_alive)
{
	char url[128];
	snprintf(url, sizeof url, "http://127.0.0.1:%d/", g_ka_port);
	return sceHttpCreateConnectionWithURL(g_tmpl, url, keep_alive);
}

/* one request of connection conn: sent, its body read whole (unless read is 0), deleted; the body
 * length or the first error answer */
static int ka_req(int conn, const char *path, int method, const char *post, int read)
{
	char url[128], body[64];
	snprintf(url, sizeof url, "http://127.0.0.1:%d%s", g_ka_port, path);
	size_t len = post ? strlen(post) : 0;
	int r = sceHttpCreateRequestWithURL(conn, method, url, len);
	int ret = sceHttpSendRequest(r, post, len);
	if (!ret && read)
		ret = read_all(r, body, sizeof body);
	sceHttpDeleteRequest(r);
	return ret;
}

static int ka_accepted(void)
{
	return __atomic_load_n(&g_ka_accepts, __ATOMIC_ACQUIRE);
}

static void ka_tests(void)
{
	int ls = listen_on(&g_ka_port);
	pthread_t st;
	pthread_create(&st, NULL, ka_server, (void *)(intptr_t)ls);
	pthread_detach(st);

	/* three requests of one keep-alive connection handle on one connection; the control: with
	 * keep-alive off, three connections */
	int c = ka_conn(1), a0 = ka_accepted();
	expect("keep-alive: GET /ka", ka_req(c, "/ka", 0, NULL, 1), 2);
	expect("... GET /kachunk on it", ka_req(c, "/kachunk", 0, NULL, 1), 2);
	expect("... POST /ka on it", ka_req(c, "/ka", 1, "abc", 1), 2);
	expect("... three requests, one connection", ka_accepted() - a0, 1);
	c = ka_conn(0);
	a0 = ka_accepted();
	for (int i = 0; i < 3; i++)
		expect("control: keep-alive off, GET /ka", ka_req(c, "/ka", 0, NULL, 1), 2);
	expect("control: ... three connections", ka_accepted() - a0, 3);

	/* not kept: an answer with Connection: close (the server keeps it open); a body not read to
	 * its end; a server that closed the kept connection while it waited (a POST then: not sent
	 * twice, so the closed one must be seen before the send) */
	c = ka_conn(1);
	a0 = ka_accepted();
	expect("Connection: close answered", ka_req(c, "/kaclose", 0, NULL, 1), 2);
	expect("... the next request", ka_req(c, "/ka", 0, NULL, 1), 2);
	expect("... on a new connection", ka_accepted() - a0, 2);
	c = ka_conn(1);
	a0 = ka_accepted();
	expect("a body left unread", ka_req(c, "/ka", 0, NULL, 0), 0);
	expect("... the next request", ka_req(c, "/ka", 0, NULL, 1), 2);
	expect("... on a new connection", ka_accepted() - a0, 2);
	c = ka_conn(1);
	a0 = ka_accepted();
	expect("the server closes after the answer", ka_req(c, "/kafin", 0, NULL, 1), 2);
	usleep(100000);
	expect("... a POST after it is answered", ka_req(c, "/ka", 1, "abc", 1), 2);
	expect("... on a new connection", ka_accepted() - a0, 2);

	/* the server closes the kept connection as the request goes out: a GET is sent again on a new
	 * connection, a POST answers NETWORK */
	c = ka_conn(1);
	a0 = ka_accepted();
	expect("/kadrop", ka_req(c, "/kadrop", 0, NULL, 1), 2);
	expect("... a GET dropped on the kept connection, sent again", ka_req(c, "/ka", 0, NULL, 1), 2);
	expect("... two connections", ka_accepted() - a0, 2);
	c = ka_conn(1);
	a0 = ka_accepted();
	expect("/kadrop", ka_req(c, "/kadrop", 0, NULL, 1), 2);
	expect("... a POST dropped: NETWORK, not sent twice", ka_req(c, "/ka", 1, "abc", 1), NETWORK);
	expect("... one connection", ka_accepted() - a0, 1);
	expect("... the next GET on a new one", ka_req(c, "/ka", 0, NULL, 1), 2);
	expect("delete a connection holding a kept connection", sceHttpDeleteConnection(c), 0);
}

static void transfer_tests(void)
{
	static const char conf[] = "/tmp/ariel_test_http_resolv.conf";
	FILE *f = fopen(conf, "w");
	if (f) {
		fputs("nameserver 127.0.0.1\n", f);
		fclose(f);
	}
	ariel_net_resolv_conf = conf;
	ariel_net_resolver_lookup = fake_lookup;
	int ls = listen_on(&g_port);
	pthread_t st;
	pthread_create(&st, NULL, server, (void *)(intptr_t)ls);
	pthread_detach(st);

	tls_setup();
	int ctx = sceHttpInit(1, g_ssl, 0x10000);
	g_tmpl = sceHttpCreateTemplate(ctx, "UA-test", 2, 0);
	char body[256], *head = NULL, want[128];
	uint64_t head_len = 0;
	int status = 0;

	/* a plain GET: request line, Host, User-Agent, the title's header; status, head, body */
	int r = make_req("127.0.0.1", "/plain", 0, 0, 0);
	sceHttpAddRequestHeader(r, "X-Title", "1", 1);
	expect("send /plain", sceHttpSendRequest(r, NULL, 0), 0);
	expect("status 200", sceHttpGetStatusCode(r, &status), 0);
	expect("... is 200", status, 200);
	pthread_mutex_lock(&g_req_lock);
	snprintf(want, sizeof want, "\r\nHost: 127.0.0.1:%d\r\n", g_port);
	expect("request line GET /plain HTTP/1.1", !strncmp(g_last_req, "GET /plain HTTP/1.1\r\n", 21), 1);
	expect("Host with the port", has(g_last_req, want), 1);
	expect("User-Agent from the template", has(g_last_req, "\r\nUser-Agent: UA-test\r\n"), 1);
	expect("the title's header sent", has(g_last_req, "\r\nX-Title: 1\r\n"), 1);
	expect("keep-alive off: Connection: close", has(g_last_req, "\r\nConnection: close\r\n"), 1);
	pthread_mutex_unlock(&g_req_lock);
	expect("all headers", sceHttpGetAllResponseHeaders(r, &head, &head_len), 0);
	expect("... start at the status line", head && !strncmp(head, "HTTP/1.1 200 OK\r\n", 17), 1);
	expect("... hold X-Test", head && has(head, "\r\nX-Test: a\r\n"), 1);
	expect("... end at the empty line", head && head_len == strlen(head) && head_len > 4 &&
	       !strcmp(head + head_len - 4, "\r\n\r\n"), 1);
	expect("body by Content-Length: 5 bytes", read_all(r, body, sizeof body), 5);
	expect("... hello", !strcmp(body, "hello"), 1);
	expect("read past the end: 0", sceHttpReadData(r, body, 8), 0);

	/* keep-alive on: no Connection field; a 1.0 template sends HTTP/1.0 */
	r = make_req("127.0.0.1", "/plain", 0, 0, 1);
	expect("send keep-alive", sceHttpSendRequest(r, NULL, 0), 0);
	pthread_mutex_lock(&g_req_lock);
	expect("keep-alive on: no Connection field", has(g_last_req, "Connection:"), 0);
	pthread_mutex_unlock(&g_req_lock);
	int t10 = sceHttpCreateTemplate(ctx, "UA10", 1, 0);
	int save = g_tmpl;
	g_tmpl = t10;
	r = make_req("loop.test", "/plain", 0, 0, 1);
	g_tmpl = save;
	expect("send HTTP/1.0 by name", sceHttpSendRequest(r, NULL, 0), 0);
	pthread_mutex_lock(&g_req_lock);
	expect("request line HTTP/1.0", !strncmp(g_last_req, "GET /plain HTTP/1.0\r\n", 21), 1);
	snprintf(want, sizeof want, "\r\nHost: loop.test:%d\r\n", g_port);
	expect("Host is the name", has(g_last_req, want), 1);
	pthread_mutex_unlock(&g_req_lock);

	/* chunked, with an extension and a trailer */
	r = make_req("127.0.0.1", "/chunked", 0, 0, 1);
	expect("send /chunked", sceHttpSendRequest(r, NULL, 0), 0);
	expect("chunked body 7 bytes", read_all(r, body, sizeof body), 7);
	expect("... abcdefg", !strcmp(body, "abcdefg"), 1);

	/* a body to the close; a 404 is a status, not an error; 100 then 204 */
	r = make_req("127.0.0.1", "/close", 0, 0, 1);
	expect("send /close", sceHttpSendRequest(r, NULL, 0), 0);
	expect("body to the close", read_all(r, body, sizeof body), 11);
	r = make_req("127.0.0.1", "/missing", 0, 0, 1);
	expect("send /missing", sceHttpSendRequest(r, NULL, 0), 0);
	sceHttpGetStatusCode(r, &status);
	expect("... status 404", status, 404);
	expect("... its body", read_all(r, body, sizeof body), 2);
	r = make_req("127.0.0.1", "/cont", 0, 0, 1);
	expect("send /cont", sceHttpSendRequest(r, NULL, 0), 0);
	sceHttpGetStatusCode(r, &status);
	expect("100 skipped, 204", status, 204);
	expect("204: no body", sceHttpReadData(r, body, 8), 0);

	/* a POST body; HEAD reads no body */
	r = make_req("127.0.0.1", "/post", 1, 6, 1);
	expect("send POST 6 bytes", sceHttpSendRequest(r, "abcdef", 6), 0);
	read_all(r, body, sizeof body);
	expect("server got POST 6", !strcmp(body, "POST 6"), 1);
	pthread_mutex_lock(&g_req_lock);
	expect("Content-Length: 6 sent", has(g_last_req, "\r\nContent-Length: 6\r\n"), 1);
	pthread_mutex_unlock(&g_req_lock);
	r = make_req("127.0.0.1", "/plain", 2, 0, 1);
	expect("send HEAD", sceHttpSendRequest(r, NULL, 0), 0);
	expect("HEAD: no body read", sceHttpReadData(r, body, 8), 0);

	/* redirects: a path, an absolute URL, 303 turns a POST into a GET; off gives the 302 */
	r = make_req("127.0.0.1", "/redir", 0, 0, 1);
	expect("send /redir", sceHttpSendRequest(r, NULL, 0), 0);
	sceHttpGetStatusCode(r, &status);
	expect("redirect followed: 200", status, 200);
	expect("... the target's body", read_all(r, body, sizeof body), 5);
	r = make_req("127.0.0.1", "/abs", 0, 0, 1);
	expect("send /abs", sceHttpSendRequest(r, NULL, 0), 0);
	expect("absolute redirect: the chunked body", read_all(r, body, sizeof body), 7);
	r = make_req("127.0.0.1", "/see", 1, 3, 1);
	expect("send POST /see", sceHttpSendRequest(r, "xyz", 3), 0);
	read_all(r, body, sizeof body);
	expect("303: GET without a body", !strcmp(body, "GET 0"), 1);
	r = make_req("127.0.0.1", "/redir", 0, 0, 1);
	sceHttpSetAutoRedirect(r, 0);
	expect("send /redir, redirect off", sceHttpSendRequest(r, NULL, 0), 0);
	sceHttpGetStatusCode(r, &status);
	expect("control: redirect off gives the 302", status, 302);
	sceHttpGetAllResponseHeaders(r, &head, &head_len);
	expect("... with its Location", head && has(head, "\r\nLocation: /plain\r\n"), 1);

	/* failures: no such name, a refused connection, a receive timeout */
	r = make_req("nohost.test", "/plain", 0, 0, 1);
	expect("no such name: RESOLVER_ENOHOST", sceHttpSendRequest(r, NULL, 0), R_ENOHOST);
	int closed_port;
	close(listen_on(&closed_port));
	char url[128];
	snprintf(url, sizeof url, "http://127.0.0.1:%d/x", closed_port);
	int c = sceHttpCreateConnectionWithURL(g_tmpl, url, 1);
	r = sceHttpCreateRequestWithURL(c, 0, url, 0);
	expect("refused: NETWORK", sceHttpSendRequest(r, NULL, 0), NETWORK);
	r = make_req("127.0.0.1", "/slow", 0, 0, 1);
	sceHttpSetRecvTimeOut(r, 200000);
	double t0 = now_s();
	expect("no answer in 0.2 s: TIMEOUT", sceHttpSendRequest(r, NULL, 0), TIMEOUT);
	double dt = now_s() - t0;
	expect("... after 0.15 to 2 s", dt >= 0.15 && dt < 2.0, 1);

	/* abort: a send waiting for the head, a read waiting for the body, every later call */
	r = make_req("127.0.0.1", "/slow", 0, 0, 1);
	struct bg b = { .req = r };
	pthread_t th;
	t0 = now_s();
	pthread_create(&th, NULL, bg_call, &b);
	usleep(100000);
	expect("abort a sending request", sceHttpAbortRequest(r), 0);
	pthread_join(th, NULL);
	expect("... the send answers ABORTED", b.ret, ABORTED);
	expect("... at once, not at the 120 s timeout", now_s() - t0 < 2.0, 1);
	r = make_req("127.0.0.1", "/hang", 0, 0, 1);
	expect("send /hang", sceHttpSendRequest(r, NULL, 0), 0);
	expect("the 3 bytes that came", sceHttpReadData(r, body, 8), 3);
	b = (struct bg){ .req = r, .read = 1 };
	pthread_create(&th, NULL, bg_call, &b);
	usleep(100000);
	expect("abort a reading request", sceHttpAbortRequest(r), 0);
	pthread_join(th, NULL);
	expect("... the read answers ABORTED", b.ret, ABORTED);
	expect("... and the next one", sceHttpReadData(r, body, 8), ABORTED);
	expect("abort an unknown id", sceHttpAbortRequest(9999), INVALID_ID);
	expect("abort a template", sceHttpAbortRequest(g_tmpl), INVALID_ID);
	expect("status of a template", sceHttpGetStatusCode(g_tmpl, &status), INVALID_ID);
	expect("send an unknown id", sceHttpSendRequest(9999, NULL, 0), INVALID_ID);

	/* stops: a broken chunk; endless redirects; reading before the send. Control: a good request
	 * in the same fork harness does not stop. */
	expect("control: /plain in a fork does not stop", send_status("/plain", 1), 0);
	expect("a broken chunk size stops", send_status("/badchunk", 1), 7);
	expect("more than 10 redirects stop", send_status("/loop", 0), 7);
	fflush(stdout);
	int ws = 0;
	pid_t p = fork();
	if (p == 0) {
		sceHttpReadData(make_req("127.0.0.1", "/plain", 0, 0, 1), body, 8);
		_exit(0);
	}
	waitpid(p, &ws, 0);
	expect("a read before the send stops", WIFEXITED(ws) ? WEXITSTATUS(ws) : -1, 7);

	ka_tests();
	tls_tests();

	expect("term", sceHttpTerm(ctx), 0);
	expect("abort with no context: BEFORE_INIT", sceHttpAbortRequest(r), BEFORE_INIT);
	unlink(conf);
}

/* ---- sceHttpUriEscape (research/clean-room/http.md 3.5) ---- */
#define URI_NO_ROOM ((int)0x80431022)
#define URI_VALUE   ((int)0x804311FE)

/* RFC 3986 read again, by its ABNF's numbers: 2.3 unreserved = ALPHA (RFC 5234: %x41-5A / %x61-7A) /
 * DIGIT (%x30-39) / %x2D / %x2E / %x5F / %x7E; anything else is 2.1's pct-encoded, "%" and two
 * upper-case digits. The escaped length of in; the text in want. */
static size_t rfc3986(const char *in, char *want)
{
	size_t n = 0;
	for (; *in; in++) {
		unsigned b = (unsigned char)*in, letter = b & ~0x20u;
		bool plain = (letter >= 0x41 && letter <= 0x5a) || (b >= 0x30 && b <= 0x39) || b == 0x2d || b == 0x2e ||
			     b == 0x5f || b == 0x7e;
		if (plain)
			want[n++] = (char)b;
		else
			n += (size_t)sprintf(want + n, "%%%02X", b);
	}
	want[n] = 0;
	return n;
}

#define URI_SPARE '#'           /* the output before a call: an escaped text never holds it */
static char g_uri[4096];
/* the bytes of the output from `from` on that are no longer URI_SPARE */
static int uri_spilt(size_t from)
{
	int n = 0;
	for (; from < sizeof g_uri; from++)
		n += g_uri[from] != URI_SPARE;
	return n;
}

/* one text through every way to ask: the size alone, then rooms from none to too much */
static void uri_text(const char *name, const char *in)
{
	static char want[4096];
	char t[160];
	const size_t need = rfc3986(in, want) + 1;
	size_t count = 0;
	snprintf(t, sizeof t, "escape %s: the size asked for", name);
	expect(t, sceHttpUriEscape(NULL, &count, 0, in), 0);
	expect(t, (long long)count, (long long)need);
	const struct { const char *name; size_t room; } rooms[] = {
		{ "no room", 0 }, { "one byte short", need - 1 }, { "the exact room", need }, { "room to spare", need + 31 },
	};
	for (int i = 0; i < 4; i++) {
		const bool fits = rooms[i].room >= need;
		memset(g_uri, URI_SPARE, sizeof g_uri);
		count = 0;
		snprintf(t, sizeof t, "escape %s, %s", name, rooms[i].name);
		expect(t, sceHttpUriEscape(g_uri, &count, rooms[i].room, in), fits ? 0 : URI_NO_ROOM);
		snprintf(t, sizeof t, "escape %s, %s: the size", name, rooms[i].name);
		expect(t, (long long)count, (long long)need);
		snprintf(t, sizeof t, "escape %s, %s: the text", name, rooms[i].name);
		if (fits)
			expect(t, memcmp(g_uri, want, need), 0);
		snprintf(t, sizeof t, "escape %s, %s: bytes written past it", name, rooms[i].name);
		expect(t, uri_spilt(fits ? need : 0), 0);
	}
	memset(g_uri, URI_SPARE, sizeof g_uri);
	snprintf(t, sizeof t, "escape %s, no size wanted", name);
	expect(t, sceHttpUriEscape(g_uri, NULL, need, in) == 0 && !memcmp(g_uri, want, need), 1);
}

static void uri_escape_tests(void)
{
	/* every byte a text can hold: alone, three in a row, and between a kept and an escaped neighbour on
	 * each side */
	for (int b = 1; b < 256; b++) {
		const char c = (char)b;
		const char alone[] = { c, 0 }, run[] = { c, c, c, 0 }, among[] = { 'Q', c, '&', c, '5', 0 };
		char t[64];
		snprintf(t, sizeof t, "byte %#04x", b);
		uri_text(t, alone);
		snprintf(t, sizeof t, "byte %#04x three times", b);
		uri_text(t, run);
		snprintf(t, sizeof t, "byte %#04x among others", b);
		uri_text(t, among);
	}
	uri_text("nothing", "");
	uri_text("a path and a query", "/v2/users?name=Jo+Ann&tag=#1");
	uri_text("UTF-8 of 2, 3 and 4 bytes", "\xc3\xa7\xe2\x82\xac\xf0\x9f\x8e\xae");   /* U+00E7, U+20AC, U+1F3AE */
	uri_text("a text escaped already", "50%25%2f");
	/* two literals, so that the reading of the RFC above is not the only judge */
	expect("escape literal", sceHttpUriEscape(g_uri, NULL, sizeof g_uri, "[x]=/y_") || strcmp(g_uri, "%5Bx%5D%3D%2Fy_"), 0);
	expect("escape literal, a percent sign again", sceHttpUriEscape(g_uri, NULL, sizeof g_uri, "%2f") ||
	       strcmp(g_uri, "%252f"), 0);

	/* the pointers */
	size_t count = 4711;
	memset(g_uri, URI_SPARE, sizeof g_uri);
	expect("escape of null", sceHttpUriEscape(g_uri, &count, sizeof g_uri, NULL), URI_VALUE);
	expect("... neither output touched", count == 4711 && !uri_spilt(0), 1);
	expect("escape with no output at all", sceHttpUriEscape(NULL, NULL, 0, "Q"), URI_VALUE);
	expect("... with room claimed", sceHttpUriEscape(NULL, NULL, 64, "Q"), URI_VALUE);
}

int main(int argc, char **argv)
{
	if (argc > 1 && !strcmp(argv[1], "escape")) {
		uri_escape_tests();
		printf("[http] %d checks, %d bad\n", g_checks, g_bad);
		return g_bad ? 1 : 0;
	}
	/* before any context */
	expect("term before init", sceHttpTerm(1), BEFORE_INIT);
	expect("auto redirect before init", sceHttpSetAutoRedirect(1, 1), BEFORE_INIT);
	expect("pool 0 stops", stop_status(F_INIT0, 0), 7);

	/* contexts and the shared counter */
	expect("first context", sceHttpInit(1, 1, 0x100000), 1);
	expect("second context", sceHttpInit(2, 2, 0x40000), 2);
	int t = sceHttpCreateTemplate(1, "ProsperoStore/1.0", 2, 1);
	expect("template id", t, 3);
	expect("template kind", ariel_http_setting(t, S_KIND), K_TEMPLATE);
	expect("default connect 30 s", ariel_http_setting(t, S_CONNECT), 30000000);
	expect("default send 120 s", ariel_http_setting(t, S_SEND), 120000000);
	expect("default recv 120 s", ariel_http_setting(t, S_RECV), 120000000);
	expect("default resolve 1 s", ariel_http_setting(t, S_RESOLVE), 1000000);
	expect("default resolve retry 4", ariel_http_setting(t, S_RETRY), 4);
	expect("default auto redirect on", ariel_http_setting(t, S_REDIRECT), 1);
	expect("default ssl flags 0xa7", ariel_http_setting(t, S_SSL), 0xA7);
	expect("no headers", ariel_http_setting(t, S_NHEADERS), 0);

	/* the create calls' stops; control: the same template call on a context must not stop */
	expect("template on a template stops", stop_status(F_TMPL_NOTCTX, t), 7);
	expect("template on an unknown id stops", stop_status(F_TMPL_NOTCTX, 99), 7);
	expect("template with a null user agent stops", stop_status(F_TMPL_NULLUA, 1), 7);
	expect("control: template on a context does not stop", stop_status(F_TMPL_OK, 1), 0);

	/* settings on the template, then a connection copies them */
	expect("connect timeout on template", sceHttpSetConnectTimeOut(t, 5000000), 0);
	expect("resolve timeout on template", sceHttpSetResolveTimeOut(t, 2000000), 0);
	expect("header X-A 1 (add)", sceHttpAddRequestHeader(t, "X-A", "1", 1), 0);
	int c = sceHttpCreateConnectionWithURL(t, "https://example.invalid/", 1);
	expect("connection id", c, 4);
	expect("connection kind", ariel_http_setting(c, S_KIND), K_CONNECTION);
	expect("connection copied connect", ariel_http_setting(c, S_CONNECT), 5000000);
	expect("connection copied resolve", ariel_http_setting(c, S_RESOLVE), 2000000);
	expect_header("connection copied header", c, 0, "X-A", "1");
	expect("template send later", sceHttpSetSendTimeOut(t, 7000000), 0);
	expect("template sees its own change", ariel_http_setting(t, S_SEND), 7000000);
	expect("connection does not", ariel_http_setting(c, S_SEND), 120000000);
	expect("connection on a context stops", stop_status(F_CONN_NOTTMPL, 1), 7);
	expect("connection with a null URL stops", stop_status(F_CONN_NULL, t), 7);

	/* a request copies its connection's settings */
	expect("recv timeout on connection", sceHttpSetRecvTimeOut(c, 9000000), 0);
	int r = sceHttpCreateRequestWithURL(c, 0, "https://example.invalid/catalog.json", 0);
	expect("request id", r, 5);
	expect("request kind", ariel_http_setting(r, S_KIND), K_REQUEST);
	expect("request copied recv", ariel_http_setting(r, S_RECV), 9000000);
	expect("request copied connect", ariel_http_setting(r, S_CONNECT), 5000000);
	expect("request on a template stops", stop_status(F_REQ_NOTCONN, t), 7);
	expect("request with a null URL stops", stop_status(F_REQ_NULL, c), 7);

	/* which handles a setter takes */
	expect("connect timeout on request", sceHttpSetConnectTimeOut(r, 3000000), 0);
	expect("request sees it", ariel_http_setting(r, S_CONNECT), 3000000);
	expect("resolve timeout on request refused", sceHttpSetResolveTimeOut(r, 3000000), INVALID_ID);
	expect("resolve timeout on connection", sceHttpSetResolveTimeOut(c, 4000000), 0);
	expect("send timeout on context refused", sceHttpSetSendTimeOut(1, 1), INVALID_ID);
	expect("recv timeout on unknown id refused", sceHttpSetRecvTimeOut(99, 1), INVALID_ID);
	expect("zero timeout kept", sceHttpSetSendTimeOut(r, 0), 0);
	expect("zero timeout seen", ariel_http_setting(r, S_SEND), 0);
	expect("auto redirect 7", sceHttpSetAutoRedirect(r, 7), 0);
	expect("auto redirect stored as on", ariel_http_setting(r, S_REDIRECT), 1);
	expect("auto redirect off", sceHttpSetAutoRedirect(r, 0), 0);
	expect("auto redirect seen off", ariel_http_setting(r, S_REDIRECT), 0);
	expect("connection keeps redirect on", ariel_http_setting(c, S_REDIRECT), 1);
	expect("auto redirect on a context refused", sceHttpSetAutoRedirect(1, 1), INVALID_ID);
	expect("https option", sceHttpsEnableOption(c, 0x100), 0);
	expect("https flags added", ariel_http_setting(c, S_SSL), 0xA7 | 0x100);
	expect("https option on a context refused", sceHttpsEnableOption(2, 1), INVALID_ID);

	/* headers */
	expect("header X-A 2 (add)", sceHttpAddRequestHeader(r, "X-A", "2", 1), 0);
	expect("two headers", ariel_http_setting(r, S_NHEADERS), 2);
	expect("header x-a 3 (overwrite, other case)", sceHttpAddRequestHeader(r, "x-a", "3", 0), 0);
	expect("still two headers", ariel_http_setting(r, S_NHEADERS), 2);
	expect_header("overwrite keeps the name", r, 0, "X-A", "3");
	expect_header("overwrite reaches every one", r, 1, "X-A", "3");
	expect("header Accept (overwrite, new)", sceHttpAddRequestHeader(r, "Accept", "*/*", 0), 0);
	expect_header("overwrite of a new name adds it", r, 2, "Accept", "*/*");
	expect_header("the connection's header untouched", c, 0, "X-A", "1");
	expect("header on a context refused", sceHttpAddRequestHeader(1, "X-A", "1", 1), INVALID_ID);
	expect("header on unknown id, null value: the id first", sceHttpAddRequestHeader(99, "X-A", NULL, 1), INVALID_ID);
	expect("header mode 2 stops", stop_status(F_HDR_MODE2, r), 7);
	expect("header mode 2 stops before the id", stop_status(F_HDR_MODE2_BADID, 0), 7);
	expect("header null value stops", stop_status(F_HDR_NULLVAL, r), 7);

	/* deletes: wrong kind refused, only that handle goes, ids not reused */
	expect("delete template on a connection", sceHttpDeleteTemplate(c), INVALID_ID);
	expect("delete connection on a request", sceHttpDeleteConnection(r), INVALID_ID);
	expect("delete request on a template", sceHttpDeleteRequest(t), INVALID_ID);
	expect("delete connection", sceHttpDeleteConnection(c), 0);
	expect("connection gone", ariel_http_setting(c, S_KIND), -1);
	expect("its request stays", ariel_http_setting(r, S_KIND), K_REQUEST);
	expect("delete request", sceHttpDeleteRequest(r), 0);
	expect("delete request again", sceHttpDeleteRequest(r), INVALID_ID);
	int t2 = sceHttpCreateTemplate(2, "UA", 1, 0);
	expect("no id reuse", t2, 6);
	/* handles per request, as title H makes (board run 20261115-103536): ids past Ariel's table
	 * size (256), one counter, not reused; the live ones still found */
	int cycle_ok = 1;
	for (int i = 0; i < 300; i++) {
		int c2 = sceHttpCreateConnectionWithURL(t2, "http://127.0.0.1/", 0);
		cycle_ok &= c2 == 7 + i && sceHttpDeleteConnection(c2) == 0 &&
			    sceHttpDeleteConnection(c2) == INVALID_ID;
	}
	expect("300 connections made and deleted: ids 7..306", cycle_ok, 1);
	expect("template 3 still found", ariel_http_setting(t, S_KIND), K_TEMPLATE);
	expect("template 6 still found", ariel_http_setting(t2, S_KIND), K_TEMPLATE);
	expect("a deleted id stays unknown", ariel_http_setting(200, S_KIND), -1);

	/* term: wrong kind refused; the last context ends every handle */
	expect("term on a template", sceHttpTerm(t), INVALID_ID);
	expect("term context 1", sceHttpTerm(1), 0);
	expect("template of context 1 stays while context 2 lives", ariel_http_setting(t, S_KIND), K_TEMPLATE);
	expect("term context 1 again", sceHttpTerm(1), INVALID_ID);
	expect("term context 2", sceHttpTerm(2), 0);
	expect("every handle ended: template 3", ariel_http_setting(t, S_KIND), -1);
	expect("every handle ended: template 6", ariel_http_setting(t2, S_KIND), -1);
	expect("term after the last", sceHttpTerm(2), BEFORE_INIT);
	expect("a new context after the last term: the counter goes on (7 + 300 cycled)",
	       sceHttpInit(1, 1, 0x1000), 307);

	expect("term the new context", sceHttpTerm(307), 0);
	uri_escape_tests();
	transfer_tests();

	/* control: a refused call's answer must not pass a check that wants an id */
	g_checks++;
	int bad = sceHttpDeleteTemplate(12345);
	if (bad > 0) {
		printf("[bad] control: a refused delete looked like an id\n");
		g_bad++;
	} else {
		printf("[http] control (must fail): a refused delete gives %#x, not an id: seen\n", (unsigned)bad);
	}
	printf("[http] %d checks, %d bad\n", g_checks, g_bad);
	return g_bad ? 1 : 0;
}

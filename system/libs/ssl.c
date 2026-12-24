// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceSsl, the PS5's TLS library (research/libSceSsl-spec.md). Functions are added
 * as the title reaches them. The NP is offline (the author's decision, 2026-11-07).
 *
 * sceSslInit creates a context with a memory pool of the given size (AnyPS5 6c1efc7
 * core/libs/prx/libSceSsl/Export.cpp:700-709, level 3): handles count up from 1 (:544); a size of
 * 0 answers 0x80020016 (:66, the kernel's EINVAL). Ariel keeps the number and the size.
 *
 * The TLS itself (sdk/PROPOSAL-net.md 5A, step 4) is the board's OpenSSL, under libSceHttp's
 * https:// (http.c calls the ariel_tls_* functions below with the SSL context sceHttpInit was
 * given). What the console does, from AnyPS5's note docs/dev/debt/libSceSsl.md (measured on a PS5,
 * system software 13.40, with a payload; level 3 as a report of a measurement):
 * - the console's TLS is Mbed TLS 3.6.7 offering TLS 1.2 only: Ariel sets OpenSSL to TLS 1.2 as
 *   both its lowest and highest version. Its 12 cipher suites are not listed there: OpenSSL's own
 *   TLS 1.2 suites are offered (a deviation, docs/PS5-ALIGNMENT.md);
 * - the handshake runs over the socket the title's number maps to: here a BIO whose reads and
 *   writes are libSceNet's sceNetRecv / sceNetSend (net.c), so no byte bypasses libSceNet;
 * - the verify options SERVER_VERIFY 0x1, CN_CHECK 0x4, NOT_AFTER_CHECK 0x8, NOT_BEFORE_CHECK
 *   0x10, KNOWN_CA_CHECK 0x20 (also the names of libSceHttp's sslFlags bits, vitasdk
 *   include/psp2/net/http.h SceHttpsFlag, level 6) select which failures are reported; a check
 *   that is off is not reported, whatever the chain (the console accepted an expired certificate
 *   with 0x8 off);
 * - an IP literal as the host sends no SNI and is matched against the certificate's IP names;
 * - a stream that ends without close_notify reads as the end (0), as a close_notify does.
 * The CA list is the board's bundle (ariel_ssl_ca_file); the console's own list
 * (/system/common/cert/CA_LIST.cer) is absent, a deviation. A context's pool size is kept, not
 * charged: OpenSSL allocates from the host (a deviation; the console fails a connect whose pool is
 * too small).
 */
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <limits.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <openssl/err.h>
#include <openssl/ssl.h>
#include <openssl/x509v3.h>

#include "process.h"
#include "tls.h"

#define SSL_ERROR_KERNEL_INVALID ((int)0x80020016)   /* AnyPS5 Export.cpp:66 */
#define SSL_ERROR_INVALID_ID     ((int)0x8095F006)   /* AnyPS5's note, measured; Kyty SslTerm */

/* What sceSslConnect answers for a failed handshake (AnyPS5 5e58891 docs/dev/debt/libSceSsl.md,
 * the connection entry: measured on a PS5, system software 13.40, and for the closed, reset and
 * not-TLS cases 13.59, #11922; the values also in core/libs/prx/libSceSsl/Export.cpp:50-63).
 * INVALID_CERT, for a chain fault no option names, is not measured (the same note). */
#define SSL_ERROR_INVALID_CERT    ((int)0x8095F00A)
#define SSL_ERROR_CN_CHECK        ((int)0x8095F00B)
#define SSL_ERROR_UNKNOWN_CA      ((int)0x8095F00C)
#define SSL_ERROR_NOT_AFTER_CHECK ((int)0x8095F00D)
#define SSL_ERROR_NOT_BEFORE_CHECK ((int)0x8095F00E)
#define SSL_ERROR_FATAL_ALERT     ((int)0x8095F010)   /* the server's fatal alert in the handshake */
#define SSL_ERROR_SOCKET_CLOSED   ((int)0x8095170D)   /* the stream ended inside the handshake */
#define SSL_ERROR_NOT_TLS         ((int)0x80951D78)   /* a reply that is not TLS */
#define NET_ERROR_ECONNRESET      ((int)0x80410136)   /* libSceNet's reset, passed on */
#define NET_ECONNRESET 54                             /* FreeBSD errno.h */
#define SSL_MAX_CONTEXTS 16  /* live contexts at once: Ariel's table, not the console's */
#define NET_EAGAIN 35                                /* FreeBSD errno.h */

int64_t sceNetSend(int s, const void *buf, size_t len, int flags);
int64_t sceNetRecv(int s, void *buf, size_t len, int flags);

/* the board's CA bundle (Fedora's ca-certificates, the same path on the board's Bazzite and in the
 * ariel-dev container; checked 2026-11-13); test_http.c points it at its own test CA */
const char *ariel_ssl_ca_file = "/etc/ssl/certs/ca-certificates.crt";

struct ssl_context {
	int live;
	int id;                /* the title's number for it */
	uint64_t pool_size;
	SSL_CTX *ctx;          /* made at the context's first connection */
	int conns;             /* live TLS connections on it */
};

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static int g_next = 1;   /* ids count up from 1 and are not reused (AnyPS5 Export.cpp:545, :705-708) */
/* the live contexts, each with its id (AnyPS5 keeps them in a map by id, :543) */
static struct ssl_context g_ctx[SSL_MAX_CONTEXTS];

/* live context id, or NULL (the lock held) */
static struct ssl_context *ctx_find(int id)
{
	for (int i = 0; i < SSL_MAX_CONTEXTS; i++)
		if (g_ctx[i].live && g_ctx[i].id == id)
			return &g_ctx[i];
	return NULL;
}

/* int sceSslInit(size_t poolSize) */
int sceSslInit(uint64_t pool_size)
{
	ARIEL_CALL("%#lx", (unsigned long)pool_size);
	if (!pool_size)
		return SSL_ERROR_KERNEL_INVALID;
	pthread_mutex_lock(&g_lock);
	int id = 0;
	for (int i = 0; !id && i < SSL_MAX_CONTEXTS && g_next < INT_MAX; i++)
		if (!g_ctx[i].live) {
			id = g_next++;
			g_ctx[i] = (struct ssl_context){ .live = 1, .id = id, .pool_size = pool_size };
		}
	pthread_mutex_unlock(&g_lock);
	if (!id)
		ariel_stop("sceSslInit: more than 16 live contexts, or ids past INT_MAX, in Ariel (the "
			   "console's limit is not known)\n");
	printf("[ssl] context %d: pool %#lx bytes\n", id, (unsigned long)pool_size);
	return id;
}

/* int sceSslTerm(int sslCtxId): 0, and the context is gone; SSL_ERROR_INVALID_ID (0x8095F006) for
 * an id that is not a live context, a second term included (AnyPS5 Export.cpp:711-718 and its note,
 * measured on a PS5; Kyty Network.cpp:256-268, :906-917). Ids are not reused (AnyPS5's counter).
 * A term while one of Ariel's TLS connections still uses the context stops the run: AnyPS5 drops
 * the context's connections (their later calls answer INVALID_ID), what libSceHttp then answers is
 * not known. */
int sceSslTerm(int id)
{
	ARIEL_CALL("%d", id);
	pthread_mutex_lock(&g_lock);
	struct ssl_context *c = ctx_find(id);
	if (!c) {
		pthread_mutex_unlock(&g_lock);
		return SSL_ERROR_INVALID_ID;
	}
	if (c->conns) {
		char why[160];
		snprintf(why, sizeof why, "sceSslTerm: context %d while %d https:// connection(s) use it (the "
			 "console's answer is not known)\n", id, c->conns);
		ariel_stop(why);
	}
	if (c->ctx)
		SSL_CTX_free(c->ctx);
	*c = (struct ssl_context){ 0 };
	pthread_mutex_unlock(&g_lock);
	printf("[ssl] context %d: terminated\n", id);
	return 0;
}

/* ---- TLS for libSceHttp's https:// (http.c) ---- */

struct ariel_tls {
	SSL *ssl;
	int context;
	int fd;                /* the title's socket number (libSceNet's) */
	uint32_t verify;       /* the checks that are on: 0x4, 0x8, 0x10, 0x20 */
	uint32_t failed;       /* the checks that failed and are on, plus 0x2 for a chain fault no
	                        * check names (vitasdk SCE_HTTPS_ERROR_SSL_INVALID_CERT) */
	int net_err;           /* the libSceNet errno of the last failed send / receive */
	int eof;               /* the server closed the stream */
	int defer;             /* a failed check that is on is recorded, the handshake goes on */
	int reason;            /* OpenSSL's reason for the last failure (ERR_LIB_SSL), 0 for none */
	int code;              /* libSceSsl's answer for the failed handshake, 0 when none is known */
	char alpn[256];        /* the ALPN protocol the server selected (ariel_tls_alpn) */
};

/* the BIO: OpenSSL's reads and writes are libSceNet's on the title's socket number */
static int bio_write(BIO *b, const char *buf, int n)
{
	struct ariel_tls *t = BIO_get_data(b);
	BIO_clear_retry_flags(b);
	int64_t r = sceNetSend(t->fd, buf, (size_t)n, 0);
	if (r >= 0)
		return (int)r;
	t->net_err = (int)((uint32_t)r & 0xff);
	if (t->net_err == NET_EAGAIN)
		BIO_set_retry_write(b);
	return -1;
}

static int bio_read(BIO *b, char *buf, int n)
{
	struct ariel_tls *t = BIO_get_data(b);
	BIO_clear_retry_flags(b);
	int64_t r = sceNetRecv(t->fd, buf, (size_t)n, 0);
	if (r == 0)
		t->eof = 1;
	if (r >= 0)
		return (int)r;
	t->net_err = (int)((uint32_t)r & 0xff);
	if (t->net_err == NET_EAGAIN)
		BIO_set_retry_read(b);
	return -1;
}

static long bio_ctrl(BIO *b, int cmd, long num, void *ptr)
{
	/* sends are not buffered here; the end of the stream is told to OpenSSL so that it reads as an
	 * unexpected EOF, which SSL_OP_IGNORE_UNEXPECTED_EOF turns into the end */
	if (cmd == BIO_CTRL_EOF)
		return ((struct ariel_tls *)BIO_get_data(b))->eof;
	return cmd == BIO_CTRL_FLUSH;
}

static BIO_METHOD *g_bio;
static pthread_once_t g_bio_once = PTHREAD_ONCE_INIT;
static void bio_init_method(void)
{
	g_bio = BIO_meth_new(BIO_get_new_index() | BIO_TYPE_SOURCE_SINK, "libSceNet socket");
	if (!g_bio || !BIO_meth_set_write(g_bio, bio_write) || !BIO_meth_set_read(g_bio, bio_read) ||
	    !BIO_meth_set_ctrl(g_bio, bio_ctrl))
		ariel_stop("libSceSsl: OpenSSL could not make a BIO method\n");
}

static int g_ex_index = -1;          /* the ariel_tls of an SSL, for the verify callback */

/* which of the console's checks a chain fault belongs to; 0x2 for one no check names */
static uint32_t check_of(int err)
{
	switch (err) {
	case X509_V_ERR_CERT_HAS_EXPIRED:
		return 0x8;                                        /* NOT_AFTER_CHECK */
	case X509_V_ERR_CERT_NOT_YET_VALID:
		return 0x10;                                       /* NOT_BEFORE_CHECK */
	case X509_V_ERR_HOSTNAME_MISMATCH:
	case X509_V_ERR_IP_ADDRESS_MISMATCH:
		return 0x4;                                        /* CN_CHECK */
	case X509_V_ERR_UNABLE_TO_GET_ISSUER_CERT:
	case X509_V_ERR_UNABLE_TO_GET_ISSUER_CERT_LOCALLY:
	case X509_V_ERR_UNABLE_TO_VERIFY_LEAF_SIGNATURE:
	case X509_V_ERR_DEPTH_ZERO_SELF_SIGNED_CERT:
	case X509_V_ERR_SELF_SIGNED_CERT_IN_CHAIN:
	case X509_V_ERR_CERT_UNTRUSTED:
		return 0x20;                                       /* KNOWN_CA_CHECK */
	}
	return 0x2;
}

/* OpenSSL's verify callback: a fault whose check is off is let through (the console reports only
 * the checks that are on); a fault no check names always fails; with defer, a fault of a check that
 * is on is recorded and the handshake goes on (the console's Mbed TLS verifies after the handshake,
 * AnyPS5 core/libs/prx/libSceSsl/Export.cpp:477-493) */
static int verify_cb(int ok, X509_STORE_CTX *store)
{
	if (ok)
		return 1;
	SSL *ssl = X509_STORE_CTX_get_ex_data(store, SSL_get_ex_data_X509_STORE_CTX_idx());
	struct ariel_tls *t = SSL_get_ex_data(ssl, g_ex_index);
	int err = X509_STORE_CTX_get_error(store);
	uint32_t bit = check_of(err);
	if (bit != 0x2 && !(t->verify & bit))
		return 1;
	t->failed |= bit;
	printf("[ssl] certificate check failed at depth %d: %s\n", X509_STORE_CTX_get_error_depth(store),
	       X509_verify_cert_error_string(err));
	return bit != 0x2 && t->defer;
}

/* the context's OpenSSL context, made at its first connection (the lock held) */
static SSL_CTX *context_ctx(struct ssl_context *c)
{
	if (c->ctx)
		return c->ctx;
	SSL_CTX *ctx = SSL_CTX_new(TLS_client_method());
	if (!ctx || !SSL_CTX_set_min_proto_version(ctx, TLS1_2_VERSION) ||
	    !SSL_CTX_set_max_proto_version(ctx, TLS1_2_VERSION))
		ariel_stop("libSceSsl: OpenSSL could not make a TLS 1.2 client context\n");
	if (SSL_CTX_load_verify_locations(ctx, ariel_ssl_ca_file, NULL) != 1) {
		char why[300];
		snprintf(why, sizeof why, "libSceSsl: the board's CA bundle %s could not be read (OpenSSL: %s)\n",
			 ariel_ssl_ca_file, ERR_reason_error_string(ERR_peek_last_error()));
		ariel_stop(why);
	}
	SSL_CTX_set_verify(ctx, SSL_VERIFY_PEER, verify_cb);
	/* the end of the stream without close_notify is the end of the data (AnyPS5's note, measured) */
	SSL_CTX_set_options(ctx, SSL_OP_IGNORE_UNEXPECTED_EOF);
	c->ctx = ctx;
	return ctx;
}

/* a TLS client on socket fd of the SSL context, for host; verify is the handle's sslFlags. The
 * handshake is run by ariel_tls_handshake. */
struct ariel_tls *ariel_tls_new(int context, int fd, const char *host, uint32_t verify, int defer)
{
	pthread_once(&g_bio_once, bio_init_method);
	pthread_mutex_lock(&g_lock);
	if (g_ex_index < 0)
		g_ex_index = SSL_get_ex_new_index(0, NULL, NULL, NULL, NULL);
	struct ssl_context *c = ctx_find(context);
	if (!c) {
		char why[160];
		snprintf(why, sizeof why, "libSceHttp: https:// on SSL context %d, which is not live (the console's "
			 "answer is not known)\n", context);
		ariel_stop(why);
	}
	SSL_CTX *ctx = context_ctx(c);
	c->conns++;
	pthread_mutex_unlock(&g_lock);

	struct ariel_tls *t = calloc(1, sizeof *t);
	BIO *bio = BIO_new(g_bio);
	if (!t || !bio || !(t->ssl = SSL_new(ctx)))
		ariel_stop("libSceSsl: out of host memory\n");
	t->context = context;
	t->fd = fd;
	t->verify = verify & 0x3c;
	t->defer = defer;
	BIO_set_data(bio, t);
	BIO_set_init(bio, 1);
	SSL_set_bio(t->ssl, bio, bio);
	SSL_set_ex_data(t->ssl, g_ex_index, t);
	unsigned char ip[16];
	int literal = inet_pton(AF_INET, host, ip) == 1 || inet_pton(AF_INET6, host, ip) == 1;
	if (!literal && !SSL_set_tlsext_host_name(t->ssl, host))
		ariel_stop("libSceSsl: OpenSSL refused the server name\n");
	if (t->verify & 0x4) {
		X509_VERIFY_PARAM *p = SSL_get0_param(t->ssl);
		int ok = literal ? X509_VERIFY_PARAM_set1_ip_asc(p, host) : X509_VERIFY_PARAM_set1_host(p, host, 0);
		if (!ok)
			ariel_stop("libSceSsl: OpenSSL refused the host to check\n");
	}
	SSL_set_connect_state(t->ssl);
	return t;
}

/* ALPN for libSceHttp2 (sdk/PROPOSAL-http2.md, amendment 2): the one protocol the ClientHello offers,
 * as the console's library sets it on its connection with sceSslSetAlpn before sceSslConnect: "h2"
 * for an HTTP version 3 request, "http/1.1" otherwise (AnyPS5 6c1efc7 libSceHttp2/Transport.cpp:557,
 * rank 6). OpenSSL takes the list in the wire format, each name after its length (RFC 7301 3.1). A
 * server that selects a name not offered fails the handshake in OpenSSL (RFC 7301 3.2). */
void ariel_tls_set_alpn(struct ariel_tls *t, const char *protocol)
{
	unsigned char wire[256];
	size_t n = strlen(protocol);
	if (!n || n > 255)
		ariel_stop("libSceSsl: an ALPN protocol name outside 1..255 bytes\n");
	wire[0] = (unsigned char)n;
	memcpy(wire + 1, protocol, n);
	if (SSL_set_alpn_protos(t->ssl, wire, (unsigned)(n + 1)))   /* 0 = taken */
		ariel_stop("libSceSsl: OpenSSL refused the ALPN protocol\n");
}

/* the protocol the server selected in the finished handshake, as sceSslGetAlpnSelected gives it
 * (AnyPS5 libSceSsl/Export.cpp:1162-1174: null when none was selected) */
const char *ariel_tls_alpn(struct ariel_tls *t)
{
	const unsigned char *p = NULL;
	unsigned n = 0;
	SSL_get0_alpn_selected(t->ssl, &p, &n);
	if (!p || !n || n >= sizeof t->alpn)
		return NULL;
	memcpy(t->alpn, p, n);
	t->alpn[n] = 0;
	return t->alpn;
}

/* the answer of a failed OpenSSL call r: WANT_READ / WANT_WRITE to wait, END for the end of the
 * stream, CERT, HANDSHAKE (a protocol failure or an alert), or IO (the socket failed) */
static int tls_result(struct ariel_tls *t, int r)
{
	int e = SSL_get_error(t->ssl, r);
	switch (e) {
	case SSL_ERROR_WANT_READ:
		return ARIEL_TLS_WANT_READ;
	case SSL_ERROR_WANT_WRITE:
		return ARIEL_TLS_WANT_WRITE;
	case SSL_ERROR_ZERO_RETURN:
		return ARIEL_TLS_END;
	case SSL_ERROR_SYSCALL:
		ERR_clear_error();
		return t->net_err ? ARIEL_TLS_IO : ARIEL_TLS_END;
	}
	unsigned long err = ERR_peek_last_error();
	t->reason = ERR_GET_LIB(err) == ERR_LIB_SSL ? ERR_GET_REASON(err) : 0;
	if (t->failed || (ERR_GET_LIB(err) == ERR_LIB_SSL && ERR_GET_REASON(err) == SSL_R_CERTIFICATE_VERIFY_FAILED)) {
		ERR_clear_error();
		if (!t->failed)
			t->failed = 0x2;
		return ARIEL_TLS_CERT;
	}
	printf("[ssl] TLS failed: %s\n", ERR_reason_error_string(err) ? ERR_reason_error_string(err) : "?");
	ERR_clear_error();
	return t->net_err && t->net_err != NET_EAGAIN ? ARIEL_TLS_IO : ARIEL_TLS_HANDSHAKE;
}

/* libSceSsl's answer for a handshake that failed with r, as the console's Mbed TLS gives it
 * (AnyPS5 core/libs/prx/libSceSsl/Export.cpp:495-508, the measured cases): a reset, the server's
 * fatal alert (OpenSSL's reasons from SSL_AD_REASON_OFFSET are the alerts it received, ssl.h), a
 * reply that is not TLS (the measured one was plain text, which OpenSSL refuses as "wrong version
 * number"; another record fault is not taken to be the same), the stream's end. Any other failure
 * has no known answer (0). */
static int handshake_code(const struct ariel_tls *t, int r)
{
	if (r == ARIEL_TLS_CERT)
		return 0;                                    /* ariel_tls_code reads the bits */
	if (t->net_err == NET_ECONNRESET)
		return NET_ERROR_ECONNRESET;
	if (t->reason >= SSL_AD_REASON_OFFSET && t->reason < SSL_AD_REASON_OFFSET + 256)
		return SSL_ERROR_FATAL_ALERT;
	if (t->reason == SSL_R_WRONG_VERSION_NUMBER)
		return SSL_ERROR_NOT_TLS;
	if (t->eof && !t->net_err)
		return SSL_ERROR_SOCKET_CLOSED;
	return 0;
}

/* one step of the handshake: 0 done, or a tls_result answer */
int ariel_tls_handshake(struct ariel_tls *t)
{
	t->net_err = 0;
	t->reason = 0;
	int r = SSL_do_handshake(t->ssl);
	if (r == 1)
		return 0;
	r = tls_result(t, r);
	if (r == ARIEL_TLS_END)
		r = ARIEL_TLS_IO;                            /* the end of the stream in the handshake */
	if (r != ARIEL_TLS_WANT_READ && r != ARIEL_TLS_WANT_WRITE)
		t->code = handshake_code(t, r);
	return r;
}

/* libSceSsl's answer for the connection's verification or failed handshake: the first failed check
 * in the console's order (unknown CA, name, not after, not before; Export.cpp:488-492), then a fault
 * no option names, then the handshake's own failure; 0 when nothing failed or the answer is not
 * known */
int ariel_tls_code(const struct ariel_tls *t)
{
	if (t->failed & 0x20)
		return SSL_ERROR_UNKNOWN_CA;
	if (t->failed & 0x4)
		return SSL_ERROR_CN_CHECK;
	if (t->failed & 0x8)
		return SSL_ERROR_NOT_AFTER_CHECK;
	if (t->failed & 0x10)
		return SSL_ERROR_NOT_BEFORE_CHECK;
	if (t->failed & 0x2)
		return SSL_ERROR_INVALID_CERT;
	return t->code;
}

/* the server's chain as it sent it, the leaf first: up to max handles (OpenSSL's X509 objects, which
 * live until ariel_tls_free) and the count; a longer chain stops the run */
int ariel_tls_peer_chain(const struct ariel_tls *t, void **certs, int max)
{
	STACK_OF(X509) *sk = SSL_get_peer_cert_chain(t->ssl);
	int n = sk ? sk_X509_num(sk) : 0;
	if (n > max) {
		char why[120];
		snprintf(why, sizeof why, "libSceSsl: a server chain of %d certificates (Ariel takes %d)\n", n, max);
		ariel_stop(why);
	}
	for (int i = 0; i < n; i++)
		certs[i] = sk_X509_value(sk, i);
	return n;
}

/* the bits of the checks that failed (vitasdk SceHttpsSslErrorCode: 0x2 invalid, 0x4 name,
 * 0x8 / 0x10 dates, 0x20 unknown CA) */
uint32_t ariel_tls_failed(const struct ariel_tls *t)
{
	return t->failed;
}

/* >0 the count, 0 the end of the stream, or a tls_result answer below 0 */
long ariel_tls_read(struct ariel_tls *t, void *buf, size_t n)
{
	t->net_err = 0;
	size_t got = 0;
	int r = SSL_read_ex(t->ssl, buf, n, &got);
	if (r == 1)
		return (long)got;
	r = tls_result(t, 0);
	return r == ARIEL_TLS_END ? 0 : r;
}

/* >0 the count, or a tls_result answer below 0 */
long ariel_tls_write(struct ariel_tls *t, const void *buf, size_t n)
{
	t->net_err = 0;
	size_t put = 0;
	int r = SSL_write_ex(t->ssl, buf, n, &put);
	if (r == 1)
		return (long)put;
	r = tls_result(t, 0);
	return r == ARIEL_TLS_END ? ARIEL_TLS_IO : r;
}

/* the end of a connection: one close_notify if the handshake finished and the socket takes it at
 * once (RFC 5246 7.2.1), then the TLS state is freed; the socket stays the caller's */
void ariel_tls_free(struct ariel_tls *t)
{
	if (!t)
		return;
	if (SSL_is_init_finished(t->ssl))
		SSL_shutdown(t->ssl);
	ERR_clear_error();
	SSL_free(t->ssl);
	pthread_mutex_lock(&g_lock);
	ctx_find(t->context)->conns--;   /* live: sceSslTerm stops while a connection uses it */
	pthread_mutex_unlock(&g_lock);
	free(t);
}

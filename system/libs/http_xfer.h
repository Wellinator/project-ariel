// SPDX-License-Identifier: MIT
/*
 * Project Ariel - the HTTP/1.x engine libSceHttp and libSceHttp2 share (sdk/PROPOSAL-http2.md
 * 1A, step 1): one request's exchange over libSceNet's resolver and sockets and libSceSsl's TLS,
 * its response head and body. What differs between the two libraries is a table (struct
 * http_codes): the error codes each failure answers and the names the run's stops give. What a
 * connection does after its body (libSceHttp's keep-alive on the connection handle) is the
 * library's: the engine only closes.
 *
 * Beside it, the HTTP/2 engine of libSceHttp2's version 3 requests over https:// (amendment 2 of
 * the same proposal, 2A): the nghttp2 library over the same connection, one request per
 * connection, its response in the same state (status, head, body).
 */
#ifndef ARIEL_HTTP_XFER_H
#define ARIEL_HTTP_XFER_H

#include <stddef.h>
#include <stdint.h>

struct ariel_tls;
struct nghttp2_session;

/* A code of 0: no source gives the library's answer for that failure, and it stops the run naming
 * it. */
struct http_codes {
	const char *lib;                /* "libSceHttp": the socket and resolver names, memory stops */
	const char *prefix;             /* "sceHttp": the stops of a wait or the response buffer */
	const char *send_fn;            /* "sceHttpSendRequest": the stops while sending */
	const char *read_fn;            /* "sceHttpReadData": the stops while reading the body */
	int network;                    /* a socket failure, when the library has no finer code */
	int net_passthrough;            /* instead: a failed connect, and a reset over http://, answer
					 * libSceNet's own code; any other socket failure stops */
	int timeout_connect, timeout_handshake, timeout_send, timeout_tls_send, timeout_recv;
	int timeout_total;              /* the request's overall time (http_xfer.total_end) ran out */
	int aborted;
	int closed_head;                /* the server closed before the end of the response head */
	int short_body_ends;            /* over http://, a close before Content-Length is met ends the
					 * body (else it stops the run) */
	int resolver_enodns, resolver_etimedout, resolver_enohost;
	int https_cert, https_handshake, https_io;
	const int *tls_passthrough;     /* instead: a failed handshake answers libSceSsl's own code
					 * when it is one of these (and the checks are read after
					 * the handshake, ariel_tls_new's defer); any other stops */
	int ntls_passthrough;
};

#define HTTP_BUF 65536                  /* Ariel's; a head larger stops the run */

enum { BODY_NONE, BODY_LENGTH, BODY_CHUNKED, BODY_CLOSE, BODY_H2 };   /* BODY_H2: to the stream's end */

struct http_header { char *name, *value; };   /* the name as the title gave it */

struct http_xfer {
	const struct http_codes *codes;
	int id;
	int conn;                 /* the request's connection handle (its id; ids are never reused) */
	int persist;              /* the exchange may leave its connection to the next request */
	int busy;                 /* a send or read call on this request is running */
	int sent;                 /* the response head is in */
	int aborted;              /* the request was aborted: every later wait answers ABORTED */
	int wake[2];              /* the abort's pipe: its read end is polled with the socket */
	int fd;                   /* the socket, -1 when there is none */
	struct ariel_tls *tls;    /* https://: libSceSsl's connection on fd, else NULL */
	char *conn_url;           /* the connection's URL, for the request's host check */
	uint32_t recv_us;
	long long total_end_ns;   /* CLOCK_MONOTONIC: every wait ends by then (timeout_total); 0 = none */
	int status;
	int minor;                /* the response's HTTP/1.x */
	char *head;               /* the last response's status line and header fields, as received
				   * (HTTP/2: the block rebuilt as lines) */
	size_t head_len;
	char *buf;                /* received, not yet given: buf[lo..hi) */
	size_t lo, hi;
	int body, chunk;
	uint64_t left;            /* BODY_LENGTH: bytes still to come; BODY_CHUNKED: of this chunk */
	int eof;                  /* the body is all given */
	/* the HTTP/2 engine's (http_xfer.c, "HTTP/2"): the body bytes it holds are buf[lo..hi) too */
	struct nghttp2_session *h2;       /* the connection's session, NULL when there is none */
	int32_t h2_stream;                /* the request's stream */
	unsigned h2_state;                /* H2_* bits of http_xfer.c */
	int h2_block_status;              /* the :status of the header block being received */
	char *h2_block;                   /* that block's fields as "name: value\r\n" lines */
	size_t h2_block_len, h2_block_cap;
	const uint8_t *h2_out;            /* the request body not yet framed (the title's, during the send call) */
	size_t h2_out_left;
	uint32_t h2_send_us;
	int h2_error;                     /* an answer met while writing, given by the next call */
	uint8_t *h2_in;                   /* what TLS gave, before the session reads it */
};

/* what a send copies from the request under the library's lock, so the network waits run
 * without it. method: GET 0 .. DELETE 5; version: 1.0 = 1, 1.1 = 2 (libSceHttp's numbers), 3 =
 * HTTP/2, over https:// only (libSceHttp2's number; the header names must be in lower case) */
struct http_send {
	int id, method, version, keep_alive, net_pool, ssl_context, retry;
	uint32_t connect_us, send_us, recv_us, resolve_us;
	const char *user_agent;
	const struct http_header *headers;
	int nheaders;
	uint32_t ssl_flags;
	int no_length;            /* no Content-Length: a body goes as one chunk (HTTP/1.1), or with no
				   * content-length field (HTTP/2) */
	int alpn;                 /* https://: ALPN is offered, "h2" for version 3 (and required in the
				   * answer), else "http/1.1" (libSceHttp2) */
	/* the title's SSL callback, after each handshake (tls_passthrough only):
	 * int cb(int sslCtx, unsigned int verifyErr, void *const *sslCert, int certNum, void *userArg) */
	int (*ssl_cb)(int, unsigned int, void *const *, int, void *);
	void *ssl_arg;
};

struct http_url {
	int secure;               /* https:// */
	char host[256];
	uint16_t port;
	char *target;             /* the path and query sent in the request line (malloc'd) */
};

struct http_xfer *http_xfer_new(const struct http_codes *codes, int id, int conn, const char *conn_url);
void http_xfer_close(struct http_xfer *x);
void http_xfer_free(struct http_xfer *x);
long long http_now_ns(void);
void http_url_parse(const struct http_codes *codes, int id, const char *url, struct http_url *u);
int http_head_field(const char *head, size_t len, const char *name, char *out, size_t out_len);
char *http_redirect_url(const struct http_codes *codes, const char *from, const char *loc);
int http_exchange(struct http_xfer *x, const struct http_send *s, const char *url, int method, const void *post,
		  size_t size);
int http_read_body(struct http_xfer *x, char *data, size_t size);

#endif

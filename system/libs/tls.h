// SPDX-License-Identifier: MIT
/*
 * Project Ariel - the TLS connection libSceSsl (ssl.c) gives libSceHttp (http.c) for https://
 * (sdk/PROPOSAL-net.md 5A, step 4). The bytes go through libSceNet's sceNetSend / sceNetRecv on the
 * socket the caller connected; the waits stay the caller's.
 */
#ifndef ARIEL_TLS_H
#define ARIEL_TLS_H

#include <stddef.h>
#include <stdint.h>

/* the answers below 0 of the calls */
enum {
	ARIEL_TLS_WANT_READ = -1,   /* wait until the socket is readable, then call again */
	ARIEL_TLS_WANT_WRITE = -2,  /* wait until it is writable */
	ARIEL_TLS_CERT = -3,        /* a certificate check that is on failed (ariel_tls_failed) */
	ARIEL_TLS_HANDSHAKE = -4,   /* the handshake failed: a protocol failure or the server's alert */
	ARIEL_TLS_IO = -5,          /* the socket failed, or the stream ended inside the handshake */
	ARIEL_TLS_END = -6,         /* internal: the end of the stream */
};

struct ariel_tls;

extern const char *ariel_ssl_ca_file;

/* defer 0: a failed check that is on ends the handshake (libSceHttp); defer 1: it is recorded and
 * the handshake goes on, the caller reads the bits after it (libSceHttp2, as libSceSsl's Mbed TLS
 * verifies after the handshake) */
struct ariel_tls *ariel_tls_new(int ssl_context, int fd, const char *host, uint32_t ssl_flags, int defer);
/* ALPN (RFC 7301), for libSceHttp2: the one protocol name the ClientHello offers ("h2" or
 * "http/1.1"), set before the handshake; after it, the name the server selected, or NULL when it
 * selected none (the pointer lives until ariel_tls_free) */
void ariel_tls_set_alpn(struct ariel_tls *t, const char *protocol);
const char *ariel_tls_alpn(struct ariel_tls *t);
int ariel_tls_handshake(struct ariel_tls *t);
uint32_t ariel_tls_failed(const struct ariel_tls *t);
int ariel_tls_code(const struct ariel_tls *t);
int ariel_tls_peer_chain(const struct ariel_tls *t, void **certs, int max);
long ariel_tls_read(struct ariel_tls *t, void *buf, size_t n);
long ariel_tls_write(struct ariel_tls *t, const void *buf, size_t n);
void ariel_tls_free(struct ariel_tls *t);

#endif

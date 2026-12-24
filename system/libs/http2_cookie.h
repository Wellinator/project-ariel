// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceHttp2's cookie box store (http2_cookie.c; research/libSceHttp2-spec/cookies.md,
 * "Cookies"; sdk/PROPOSAL-http2.md 4A, step 3).
 */
#ifndef ARIEL_HTTP2_COOKIE_H
#define ARIEL_HTTP2_COOKIE_H

#include <stddef.h>

struct h2_box;

struct h2_box *h2_box_new(void);
void h2_box_flush(struct h2_box *b);
/* the Cookie field's value for a request to host / path (secure: https://), malloc'd; NULL when no
 * cookie matches */
char *h2_box_header(struct h2_box *b, int secure, const char *host, const char *path);
/* one Set-Cookie field's value of a response from host / path; a cookie the rules refuse is dropped */
void h2_box_store(struct h2_box *b, int secure, const char *host, const char *path, const char *text, size_t n);

extern long long ariel_http2_cookie_skew;   /* for system/test_http2.c: seconds added to the clock */

#endif

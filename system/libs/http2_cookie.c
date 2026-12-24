// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceHttp2's cookie box store (research/clean-room/http.md 3.3, 4, 5, 7; section
 * numbers below without a name are that file's).
 *
 * The rules are RFC 6265's, but for four that a run of the console's 13.42 module showed otherwise
 * (3.3, rank 4), each noted where it is coded: the path match is a plain prefix (path_matches), the
 * default path keeps its last "/" (derive_default_path), a cookie without Domain goes to subdomains
 * too (h2_box_store), and of the cookies whose paths have one length the first stored comes last
 * (h2_box_header). A value with a NUL byte is ignored whole: Ariel's choice (7, "Decided
 * 2026-12-22").
 *
 * HTTP2_COOKIE_MUTATION (test builds only, system/Makefile): 0 in every real build. Each value breaks
 * one rule, and system/test_http2.c's cookie checks (`test_http2 cookies`) must fail against each:
 *  1 no limit on a cookie's size
 *  2 a pair with no "=" or with an empty name refused
 *  3 Domain not checked against the host
 *  4 a cookie without Domain kept to its host
 *  5 RFC 6265's default path
 *  6 RFC 6265's path match, at a "/" boundary
 *  7 an invalid Expires expires the cookie
 *  8 no limit per domain
 *  9 plain storing order among paths of one length
 * 10 a full box loses one cookie, not a batch
 * 11 the expired purged only after the namesake is looked for
 * 12 a replacing cookie moved to the end of the order
 * 13 a value with a NUL byte stored
 * 14 a value handed to the store only up to its first NUL (libs/http2.c, store_cookies)
 */
#include "http2_cookie.h"
#include "process.h"

#include <limits.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#ifndef HTTP2_COOKIE_MUTATION
#define HTTP2_COOKIE_MUTATION 0
#endif

/* the limits (4) */
#define JAR_MAX_PAIR_BYTES 4096u   /* name + value: the 13.42 module's run (rank 4); RFC 6265 6.1's minimum */
#define JAR_DOMAIN_CAP     50u     /* cookies of a domain: the same run (rank 4); RFC 6265 6.1's minimum */
#define JAR_BOX_CAP        3000u   /* cookies of a box: RFC 6265 6.1's minimum; assumed for this module (D1) */
#define JAR_EVICT_BATCH    10u     /* the oldest removed from a full box: Ariel's choice (D1), consistent with
				    * the module's run (at least 3 at once) */

long long ariel_http2_cookie_skew;

struct jar_entry {
	char *name;
	char *value;
	char *domain;
	char *path;
	size_t name_len;
	size_t value_len;
	size_t path_len;
	int64_t expire_sec;
	uint64_t order_id;
	uint8_t has_eq;
	uint8_t has_expire;
	uint8_t secure_only;
	uint8_t exact_host;
};

struct h2_box {
	pthread_mutex_t lock;
	struct jar_entry *items;
	size_t len;
	size_t cap;
	uint64_t seq_gen;
};

struct parsed_set_cookie {
	const char *name_ptr;
	const char *val_ptr;
	size_t name_len;
	size_t val_len;
	char *domain_alloc;
	char *path_alloc;
	int64_t max_age_at;
	int64_t expires_at;
	uint8_t has_eq;
	uint8_t secure_only;
	uint8_t has_domain;
	uint8_t has_path;
	uint8_t has_max_age;
	uint8_t max_age_expired;
	uint8_t max_age_forever;
	uint8_t has_expires;
	uint8_t expires_bad;
};

static void *jar_alloc(size_t size)
{
	void *p = malloc(size ? size : 1);
	if (!p)
		ariel_stop("libSceHttp2: out of host memory\n");
	return p;
}

static void *jar_realloc(void *ptr, size_t size)
{
	void *p = realloc(ptr, size ? size : 1);
	if (!p)
		ariel_stop("libSceHttp2: out of host memory\n");
	return p;
}

static char *dup_slice(const char *s, size_t n)
{
	char *out = jar_alloc(n + 1);
	if (n)
		memcpy(out, s, n);
	out[n] = '\0';
	return out;
}

static char *dup_lower_slice(const char *s, size_t n)
{
	char *out = dup_slice(s, n);
	for (size_t i = 0; i < n; i++)
		if (out[i] >= 'A' && out[i] <= 'Z')
			out[i] = (char)(out[i] - 'A' + 'a');
	return out;
}

static void trim_ows(const char *s, size_t start, size_t end, const char **out_ptr, size_t *out_len)
{
	while (start < end && (s[start] == ' ' || s[start] == '\t'))
		start++;
	while (end > start && (s[end - 1] == ' ' || s[end - 1] == '\t'))
		end--;
	*out_ptr = s + start;
	*out_len = end - start;
}

static int64_t jar_now_sec(void)
{
	long long skew = __atomic_load_n(&ariel_http2_cookie_skew, __ATOMIC_RELAXED);
	return (int64_t)time(NULL) + (int64_t)skew;
}

static void free_entry(struct jar_entry *e)
{
	free(e->name);
	free(e->value);
	free(e->domain);
	free(e->path);
}

static void drop_entry_at(struct h2_box *b, size_t idx)
{
	free_entry(&b->items[idx]);
	if (idx + 1 < b->len)
		b->items[idx] = b->items[b->len - 1];
	b->len--;
}

static void purge_expired(struct h2_box *b, int64_t now)
{
	size_t i = 0;
	while (i < b->len) {
		if (b->items[i].has_expire && b->items[i].expire_sec <= now)
			drop_entry_at(b, i);
		else
			i++;
	}
}

static int is_ascii_digit(unsigned char ch)
{
	return ch >= '0' && ch <= '9';
}

/* RFC 6265 section 5.1.1 delimiter check */
static int is_date_delim(unsigned char ch)
{
	return ch == 0x09 || (ch >= 0x20 && ch <= 0x2F) || (ch >= 0x3B && ch <= 0x40) ||
	       (ch >= 0x5B && ch <= 0x60) || (ch >= 0x7B && ch <= 0x7E);
}

static int read_digits_range(const char *tok, size_t len, size_t *pos, int min_d, int max_d, int *out)
{
	size_t i = *pos;
	int val = 0;
	int count = 0;
	while (i < len && count < max_d && is_ascii_digit((unsigned char)tok[i])) {
		val = val * 10 + (tok[i] - '0');
		i++;
		count++;
	}
	if (count < min_d)
		return 0;
	*pos = i;
	*out = val;
	return 1;
}

static int match_month_token(const char *tok, size_t len, int *month_out)
{
	static const char *const names[12] = {
		"jan", "feb", "mar", "apr", "may", "jun",
		"jul", "aug", "sep", "oct", "nov", "dec"
	};
	if (len < 3)
		return 0;
	for (int m = 0; m < 12; m++) {
		if (!strncasecmp(tok, names[m], 3)) {
			*month_out = m + 1;
			return 1;
		}
	}
	return 0;
}

static int days_in_month(int year, int month)
{
	static const int table[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
	if (month == 2 && (year % 4 == 0 && (year % 100 != 0 || year % 400 == 0)))
		return 29;
	return table[month - 1];
}

/* Howard Hinnant's public-domain civil date to days since 1970-01-01 */
static int64_t days_from_civil(int y, int m, int d)
{
	int64_t yr = y - (m <= 2);
	int64_t era = (yr >= 0 ? yr : yr - 399) / 400;
	int64_t yoe = yr - era * 400;
	int64_t doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
	int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
	return era * 146097 + doe - 719468;
}

/* RFC 6265 section 5.1.1 cookie-date parser */
static int parse_cookie_date(const char *s, size_t n, int64_t *out_sec)
{
	int got_time = 0, got_day = 0, got_month = 0, got_year = 0;
	int hour = 0, minute = 0, second = 0;
	int day = 0, month = 0, year = 0;

	size_t i = 0;
	while (i < n) {
		while (i < n && is_date_delim((unsigned char)s[i]))
			i++;
		if (i >= n)
			break;
		size_t start = i;
		while (i < n && !is_date_delim((unsigned char)s[i]))
			i++;
		const char *tok = s + start;
		size_t tlen = i - start;

		if (!got_time) {
			size_t k = 0;
			int h = 0, m = 0, sec = 0;
			if (read_digits_range(tok, tlen, &k, 1, 2, &h) && k < tlen && tok[k] == ':' &&
			    (++k, 1) && read_digits_range(tok, tlen, &k, 1, 2, &m) && k < tlen &&
			    tok[k] == ':' && (++k, 1) && read_digits_range(tok, tlen, &k, 1, 2, &sec) &&
			    (k == tlen || !is_ascii_digit((unsigned char)tok[k]))) {
				got_time = 1;
				hour = h;
				minute = m;
				second = sec;
				continue;
			}
		}
		if (!got_day) {
			size_t k = 0;
			int d = 0;
			if (read_digits_range(tok, tlen, &k, 1, 2, &d) &&
			    (k == tlen || !is_ascii_digit((unsigned char)tok[k]))) {
				got_day = 1;
				day = d;
				continue;
			}
		}
		if (!got_month && match_month_token(tok, tlen, &month)) {
			got_month = 1;
			continue;
		}
		if (!got_year) {
			size_t k = 0;
			int y = 0;
			if (read_digits_range(tok, tlen, &k, 2, 4, &y) &&
			    (k == tlen || !is_ascii_digit((unsigned char)tok[k]))) {
				got_year = 1;
				year = y;
				continue;
			}
		}
	}

	if (!got_time || !got_day || !got_month || !got_year)
		return 0;

	if (year >= 70 && year <= 99)
		year += 1900;
	else if (year >= 0 && year <= 69)
		year += 2000;

	if (day < 1 || day > 31 || year < 1601 || hour > 23 || minute > 59 || second > 59)
		return 0;
	if (day > days_in_month(year, month))
		return 0;

	*out_sec = days_from_civil(year, month, day) * 86400LL +
		   (int64_t)hour * 3600LL + (int64_t)minute * 60LL + (int64_t)second;
	return 1;
}

static int parse_max_age(const char *s, size_t n, int64_t now, int *expired_now, int *forever, int64_t *exp_at)
{
	if (n == 0)
		return 0;
	size_t i = 0;
	int neg = 0;
	if (s[0] == '-') {
		neg = 1;
		i = 1;
		if (i >= n)
			return 0;
	}
	for (size_t k = i; k < n; k++)
		if (!is_ascii_digit((unsigned char)s[k]))
			return 0;
	if (neg) {
		*expired_now = 1;
		*forever = 0;
		*exp_at = 0;
		return 1;
	}
	uint64_t delta = 0;
	int overflow = 0;
	for (; i < n; i++) {
		uint64_t d = (uint64_t)(s[i] - '0');
		if (delta > (UINT64_MAX - d) / 10u) {
			overflow = 1;
			break;
		}
		delta = delta * 10u + d;
	}
	if (!overflow && delta == 0) {
		*expired_now = 1;
		*forever = 0;
		*exp_at = 0;
		return 1;
	}
	*expired_now = 0;
	if (overflow || delta > (uint64_t)INT64_MAX || (now > 0 && (int64_t)delta > INT64_MAX - now)) {
		*forever = 1;
		*exp_at = 0;
	} else {
		*forever = 0;
		*exp_at = now + (int64_t)delta;
	}
	return 1;
}

static int is_ip_literal(const char *host)
{
	if (!host[0])
		return 0;
	if (host[0] == '[')
		return 1;
	for (const char *p = host; *p; p++)
		if (!is_ascii_digit((unsigned char)*p) && *p != '.')
			return 0;
	return 1;
}

static int domain_matches(const char *host, const char *domain, int exact_only)
{
	if (!strcmp(host, domain))
		return 1;
	if (exact_only || is_ip_literal(host))
		return 0;
	size_t hlen = strlen(host);
	size_t dlen = strlen(domain);
	if (dlen == 0 || hlen <= dlen)
		return 0;
	return host[hlen - dlen - 1] == '.' && !strcmp(host + (hlen - dlen), domain);
}

/* the request path starts with the cookie's, a plain prefix: Path=/a is sent for /ab (3.3, the
 * module's run). Deviation from RFC 6265 5.1.4, which wants the prefix to end at a "/". */
static int path_matches(const char *req_path, const char *cookie_path, size_t cplen)
{
	if (strncmp(req_path, cookie_path, cplen) != 0)
		return 0;
#if HTTP2_COOKIE_MUTATION == 6
	size_t rlen = strlen(req_path);
	if (rlen == cplen)
		return 1;
	if (cplen > 0 && cookie_path[cplen - 1] == '/')
		return 1;
	return req_path[cplen] == '/';
#else
	return 1;
#endif
}

/* the URL's path up to and with its last "/": /a/b gives /a/ (3.3, the module's run). Deviation from
 * RFC 6265 5.1.4, which drops that "/". */
static char *derive_default_path(const char *req_path)
{
	const char *last = strrchr(req_path, '/');
	if (!last)
		return dup_slice("/", 1);
#if HTTP2_COOKIE_MUTATION == 5
	if (last == req_path)
		return dup_slice("/", 1);
	return dup_slice(req_path, (size_t)(last - req_path));
#else
	return dup_slice(req_path, (size_t)(last - req_path) + 1);
#endif
}

static void parse_attributes(const char *text, size_t start, size_t n, int64_t now, struct parsed_set_cookie *pc)
{
	size_t pos = start;
	while (pos < n) {
		if (text[pos] == ';') {
			pos++;
			continue;
		}
		const char *semi = memchr(text + pos, ';', n - pos);
		size_t seg_end = semi ? (size_t)(semi - text) : n;
		const char *eq = memchr(text + pos, '=', seg_end - pos);

		const char *aname, *aval;
		size_t aname_len, aval_len;
		if (eq) {
			size_t eq_idx = (size_t)(eq - text);
			trim_ows(text, pos, eq_idx, &aname, &aname_len);
			trim_ows(text, eq_idx + 1, seg_end, &aval, &aval_len);
		} else {
			trim_ows(text, pos, seg_end, &aname, &aname_len);
			aval = "";
			aval_len = 0;
		}

		if (aname_len == 7 && !strncasecmp(aname, "expires", 7)) {
			int64_t ts = 0;
			if (parse_cookie_date(aval, aval_len, &ts)) {
				pc->has_expires = 1;
				pc->expires_at = ts;
				pc->expires_bad = 0;
			} else if (HTTP2_COOKIE_MUTATION == 7) {
				pc->expires_bad = 1;
			}
		} else if (aname_len == 7 && !strncasecmp(aname, "max-age", 7)) {
			int exp_now = 0, forever = 0;
			int64_t exp_at = 0;
			if (parse_max_age(aval, aval_len, now, &exp_now, &forever, &exp_at)) {
				pc->has_max_age = 1;
				pc->max_age_expired = (uint8_t)exp_now;
				pc->max_age_forever = (uint8_t)forever;
				pc->max_age_at = exp_at;
			}
		} else if (aname_len == 6 && !strncasecmp(aname, "domain", 6)) {
			if (aval_len > 0) {
				if (aval[0] == '.') {
					aval++;
					aval_len--;
				}
				if (aval_len > 0) {
					free(pc->domain_alloc);
					pc->domain_alloc = dup_lower_slice(aval, aval_len);
					pc->has_domain = 1;
				}
			}
		} else if (aname_len == 4 && !strncasecmp(aname, "path", 4)) {
			free(pc->path_alloc);
			pc->path_alloc = NULL;
			if (aval_len > 0 && aval[0] == '/') {
				pc->path_alloc = dup_slice(aval, aval_len);
				pc->has_path = 1;
			} else {
				pc->has_path = 0;
			}
		} else if (aname_len == 6 && !strncasecmp(aname, "secure", 6)) {
			pc->secure_only = 1;
		}

		pos = seg_end < n ? seg_end + 1 : n;
	}
}

static size_t find_namesake(const struct h2_box *b, const char *name, size_t name_len,
			    const char *domain, const char *path, size_t path_len)
{
	for (size_t i = 0; i < b->len; i++) {
		const struct jar_entry *e = &b->items[i];
		if (e->name_len == name_len && e->path_len == path_len &&
		    !memcmp(e->name, name, name_len) && !strcmp(e->domain, domain) &&
		    !memcmp(e->path, path, path_len))
			return i;
	}
	return SIZE_MAX;
}

#if HTTP2_COOKIE_MUTATION != 8
static void evict_oldest_in_domain(struct h2_box *b, const char *domain)
{
	size_t victim = SIZE_MAX;
	for (size_t i = 0; i < b->len; i++) {
		if (!strcmp(b->items[i].domain, domain)) {
			if (victim == SIZE_MAX || b->items[i].order_id < b->items[victim].order_id)
				victim = i;
		}
	}
	if (victim != SIZE_MAX)
		drop_entry_at(b, victim);
}
#endif

static void evict_oldest_batch(struct h2_box *b, size_t count)
{
	for (size_t k = 0; k < count && b->len > 0; k++) {
		size_t victim = 0;
		for (size_t i = 1; i < b->len; i++)
			if (b->items[i].order_id < b->items[victim].order_id)
				victim = i;
		drop_entry_at(b, victim);
	}
}

struct h2_box *h2_box_new(void)
{
	struct h2_box *b = calloc(1, sizeof *b);
	if (!b)
		ariel_stop("libSceHttp2: out of host memory\n");
	pthread_mutex_init(&b->lock, NULL);
	return b;
}

void h2_box_flush(struct h2_box *b)
{
	if (!b)
		return;
	pthread_mutex_lock(&b->lock);
	for (size_t i = 0; i < b->len; i++)
		free_entry(&b->items[i]);
	free(b->items);
	b->items = NULL;
	b->len = 0;
	b->cap = 0;
	pthread_mutex_unlock(&b->lock);
}

void h2_box_store(struct h2_box *b, int secure, const char *host, const char *path, const char *text, size_t n)
{
	(void)secure;
	if (!b || !host || !path || (!text && n))
		return;
	/* a NUL is not valid in a field value (RFC 9110 5.5) and would cut the Cookie field of every later
	 * request: the whole value is ignored (Ariel's choice; 7, "Decided 2026-12-22") */
	if (HTTP2_COOKIE_MUTATION != 13 && n && memchr(text, 0, n))
		return;

	const char *semi = n ? memchr(text, ';', n) : NULL;
	size_t pair_end = semi ? (size_t)(semi - text) : n;
	const char *eq = pair_end ? memchr(text, '=', pair_end) : NULL;

	struct parsed_set_cookie pc;
	memset(&pc, 0, sizeof pc);
	if (eq) {
		size_t eq_idx = (size_t)(eq - text);
		trim_ows(text, 0, eq_idx, &pc.name_ptr, &pc.name_len);
		trim_ows(text, eq_idx + 1, pair_end, &pc.val_ptr, &pc.val_len);
		pc.has_eq = 1;
	} else {
		trim_ows(text, 0, pair_end, &pc.name_ptr, &pc.name_len);
		pc.val_ptr = "";
		pc.val_len = 0;
		pc.has_eq = 0;
	}

#if HTTP2_COOKIE_MUTATION == 2
	if (!pc.has_eq || pc.name_len == 0)
		return;
#else
	if (pc.name_len == 0 && pc.val_len == 0)
		return;
#endif

#if HTTP2_COOKIE_MUTATION != 1
	if (pc.name_len + pc.val_len > JAR_MAX_PAIR_BYTES)
		return;
#endif

	int64_t now = jar_now_sec();
	if (pair_end < n)
		parse_attributes(text, pair_end + 1, n, now, &pc);

	char *lhost = dup_lower_slice(host, strlen(host));
	char *cookie_domain = NULL;
	int exact_host = 0;
	if (pc.has_domain) {
#if HTTP2_COOKIE_MUTATION != 3
		if (!domain_matches(lhost, pc.domain_alloc, 0)) {
			free(lhost);
			free(pc.domain_alloc);
			free(pc.path_alloc);
			return;
		}
#endif
		cookie_domain = pc.domain_alloc;
		pc.domain_alloc = NULL;
		free(lhost);
	} else {
		/* no host-only flag: the host's subdomains get the cookie too (3.3, the module's run).
		 * Deviation from RFC 6265 5.3 step 6. */
		cookie_domain = lhost;
#if HTTP2_COOKIE_MUTATION == 4
		exact_host = 1;
#endif
	}

	char *cookie_path = pc.has_path ? pc.path_alloc : derive_default_path(path);
	pc.path_alloc = NULL;
	size_t cookie_path_len = strlen(cookie_path);

	int has_expire = 0;
	int64_t expire_sec = 0;
	int expired_now = 0;
	if (pc.has_max_age) {
		if (pc.max_age_expired) {
			expired_now = 1;
		} else if (!pc.max_age_forever) {
			has_expire = 1;
			expire_sec = pc.max_age_at;
		}
	} else if (pc.expires_bad) {
		expired_now = 1;
	} else if (pc.has_expires) {
		has_expire = 1;
		expire_sec = pc.expires_at;
		if (expire_sec <= now)
			expired_now = 1;
	}

	pthread_mutex_lock(&b->lock);

	/* the expired go before the namesake is looked for: a new cookie never takes a dead one's place in
	 * the order (3.3, "Room") */
	if (HTTP2_COOKIE_MUTATION != 11)
		purge_expired(b, now);

	size_t existing = find_namesake(b, pc.name_ptr, pc.name_len, cookie_domain, cookie_path, cookie_path_len);
	if (expired_now) {
		if (existing != SIZE_MAX)
			drop_entry_at(b, existing);
		pthread_mutex_unlock(&b->lock);
		free(cookie_domain);
		free(cookie_path);
		return;
	}

	if (existing != SIZE_MAX) {
		/* a live namesake is replaced in its place: order_id stays (RFC 6265 5.3 step 11.3; D6) */
		struct jar_entry *e = &b->items[existing];
		if (HTTP2_COOKIE_MUTATION == 12)
			e->order_id = ++b->seq_gen;
		free(e->value);
		e->value = dup_slice(pc.val_ptr, pc.val_len);
		e->value_len = pc.val_len;
		e->has_eq = pc.has_eq;
		e->has_expire = (uint8_t)has_expire;
		e->expire_sec = expire_sec;
		e->secure_only = pc.secure_only;
		e->exact_host = (uint8_t)exact_host;
		pthread_mutex_unlock(&b->lock);
		free(cookie_domain);
		free(cookie_path);
		return;
	}

	if (HTTP2_COOKIE_MUTATION == 11)
		purge_expired(b, now);

#if HTTP2_COOKIE_MUTATION != 8
	size_t dom_count = 0;
	for (size_t i = 0; i < b->len; i++)
		if (!strcmp(b->items[i].domain, cookie_domain))
			dom_count++;
	while (dom_count >= JAR_DOMAIN_CAP) {
		evict_oldest_in_domain(b, cookie_domain);
		dom_count--;
	}
#endif

	if (b->len >= JAR_BOX_CAP) {
		size_t batch = HTTP2_COOKIE_MUTATION == 10 ? 1u : JAR_EVICT_BATCH;
		evict_oldest_batch(b, batch);
	}

	if (b->len == b->cap) {
		size_t ncap = b->cap ? b->cap * 2u : 32u;
		b->items = jar_realloc(b->items, ncap * sizeof *b->items);
		b->cap = ncap;
	}

	b->items[b->len++] = (struct jar_entry){
		.name = dup_slice(pc.name_ptr, pc.name_len),
		.value = dup_slice(pc.val_ptr, pc.val_len),
		.domain = cookie_domain,
		.path = cookie_path,
		.name_len = pc.name_len,
		.value_len = pc.val_len,
		.path_len = cookie_path_len,
		.expire_sec = expire_sec,
		.order_id = ++b->seq_gen,
		.has_eq = pc.has_eq,
		.has_expire = (uint8_t)has_expire,
		.secure_only = pc.secure_only,
		.exact_host = (uint8_t)exact_host,
	};

	pthread_mutex_unlock(&b->lock);
}

/* longer paths first, then the storing order (RFC 6265 5.4 step 2) */
static int cmp_match_entries(const void *pa, const void *pb)
{
	const struct jar_entry *const *a = pa;
	const struct jar_entry *const *b = pb;
	if ((*a)->path_len != (*b)->path_len)
		return (*a)->path_len > (*b)->path_len ? -1 : 1;
	if ((*a)->order_id != (*b)->order_id)
		return (*a)->order_id < (*b)->order_id ? -1 : 1;
	return 0;
}

/* the Cookie value while it is written */
struct cookie_text {
	char *s;
	size_t len;
	size_t room;
};

static void text_add(struct cookie_text *t, const char *bytes, size_t n)
{
	if (t->room - t->len <= n) {               /* n bytes and the final NUL */
		t->room = (t->len + n + 1) * 2u;
		t->s = jar_realloc(t->s, t->room);
	}
	memcpy(t->s + t->len, bytes, n);
	t->len += n;
	t->s[t->len] = 0;
}

/* one cookie after those already written: name=value, the value alone when the name is empty, the
 * name alone when the pair had no "=" (3.3, "Text") */
static void text_add_cookie(struct cookie_text *t, const struct jar_entry *e)
{
	if (t->len)
		text_add(t, "; ", 2);
	text_add(t, e->name, e->name_len);
	if (e->has_eq && e->name_len)
		text_add(t, "=", 1);
	text_add(t, e->value, e->value_len);
}

char *h2_box_header(struct h2_box *b, int secure, const char *host, const char *path)
{
	if (!b || !host || !path)
		return NULL;

	char *lhost = dup_lower_slice(host, strlen(host));
	int64_t now = jar_now_sec();

	pthread_mutex_lock(&b->lock);
	purge_expired(b, now);

	const struct jar_entry **hits = NULL;
	size_t nhits = 0, cap = 0;
	for (size_t i = 0; i < b->len; i++) {
		const struct jar_entry *e = &b->items[i];
		if (e->secure_only && !secure)
			continue;
		if (!domain_matches(lhost, e->domain, e->exact_host))
			continue;
		if (!path_matches(path, e->path, e->path_len))
			continue;
		if (nhits == cap) {
			cap = cap ? cap * 2u : 16u;
			hits = jar_realloc(hits, cap * sizeof *hits);
		}
		hits[nhits++] = e;
	}
	free(lhost);

	if (nhits == 0) {
		pthread_mutex_unlock(&b->lock);
		free(hits);
		return NULL;
	}

	qsort(hits, nhits, sizeof *hits, cmp_match_entries);

	/* of the cookies whose paths have one length, the first stored is written last (3.3, "Order": a
	 * rule inferred from the module's runs). Deviation from RFC 6265 5.4 step 2, which has it first.
	 * It waits in `held` until the paths' length changes, or the end. */
	struct cookie_text out = { 0 };
	const struct jar_entry *held = NULL;
	for (size_t i = 0; i < nhits; i++) {
		if (held && held->path_len != hits[i]->path_len) {
			text_add_cookie(&out, held);
			held = NULL;
		}
		if (!held && HTTP2_COOKIE_MUTATION != 9)
			held = hits[i];
		else
			text_add_cookie(&out, hits[i]);
	}
	if (held)
		text_add_cookie(&out, held);

	pthread_mutex_unlock(&b->lock);
	free(hits);
	return out.s;
}

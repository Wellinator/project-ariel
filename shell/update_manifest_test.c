// SPDX-License-Identifier: MIT
/* Project Ariel - update_manifest_test: shell/update_manifest.h, the update manifest's reader, on
 * samples in memory (CPU, no file, no network). Each refusal of the format (os/release.sh, above
 * cmd_manifest) has samples that must be refused for that reason, beside near ones that must be
 * taken. Controls: each rule turned off in turn (um_off) must fail all its own samples and no
 * other. The order of versions is judged on every pair of an ascending list, the answer on a table. */
#include <stdlib.h>
#define UM_CONTROLS
#include "update_manifest.h"

#define SHA  "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"
#define COM  "0123456789abcdef0123456789abcdef01234567"
#define L1   "arielos-update 1\n"
#define VER  "version 0.1.2\n"
#define TAG  "tag v0.1.2\n"
#define CMT  "commit " COM "\n"
#define FIL  "file arielos-0.1.2.efi\n"
#define SIZ  "size 41116672\n"
#define HSH  "sha256 " SHA "\n"
#define DAT  "data-version 1\n"
#define MIN  "min-version 0.1.0\n"
#define REST CMT FIL SIZ HSH DAT MIN
#define GOOD L1 VER TAG REST

struct sample { enum um_rule rule; const char *text; size_t n; };   /* rule UM_R_NONE: taken */
#define S(rule, text) { rule, text, sizeof(text) - 1 }
#define V(v) S(UM_R_VERSION, L1 "version " v "\ntag v" v "\nfile arielos-" v ".efi\n" CMT SIZ HSH DAT MIN)
#define T(t) S(UM_R_TAG, L1 VER "tag " t "\n" REST)
#define Z(z) S(UM_R_SIZE, L1 VER TAG CMT FIL "size " z "\n" HSH DAT MIN)
static const struct sample samples[] = {
	S(UM_R_NONE, GOOD),
	S(UM_R_NONE, L1 MIN DAT HSH SIZ FIL CMT TAG VER),                       /* any order */
	S(UM_R_NONE, GOOD "note a later key, with spaces ~\n" "note again\n"),  /* an unknown key, twice too */
	S(UM_R_NONE, GOOD "note  two spaces\n"),
	S(UM_R_NONE, L1 "version 0.2.0-dev\ntag daily-2028-02-29\nfile arielos-0.2.0-dev.efi\n" CMT SIZ HSH DAT MIN),
	S(UM_R_NONE, L1 "version 65535.0.65535\ntag v65535.0.65535\nfile arielos-65535.0.65535.efi\n"
	  CMT "size 2147483647\n" HSH "data-version 65535\nmin-version 65535.65535.65535\n"),
	S(UM_R_BYTE, L1 VER TAG "note a\tb\n" REST), S(UM_R_BYTE, L1 VER TAG "note a\0b\n" REST),
	S(UM_R_BYTE, GOOD "note \x7f\n"), S(UM_R_BYTE, GOOD "note \xc3\xa9\n"), S(UM_R_BYTE, GOOD "note a\r\n"),
	S(UM_R_LF, GOOD "note x"),
	S(UM_R_FIRST, ""), S(UM_R_FIRST, "arielos-update 2\n" VER TAG REST), S(UM_R_FIRST, "another 1\n" VER TAG REST),
	S(UM_R_FIRST, VER L1 TAG REST), S(UM_R_FIRST, "arielos-update 1 \n" VER TAG REST), S(UM_R_FIRST, "arielos-update 10\n" VER TAG REST),
	S(UM_R_KEY, GOOD "\n"), S(UM_R_KEY, GOOD " value\n"),
	S(UM_R_VALUE, GOOD "note\n"), S(UM_R_VALUE, GOOD "note \n"),
	S(UM_R_TWICE, GOOD VER), S(UM_R_TWICE, GOOD MIN), S(UM_R_TWICE, GOOD L1),
	S(UM_R_MISSING, L1 TAG REST), S(UM_R_MISSING, L1 VER REST), S(UM_R_MISSING, L1 VER TAG FIL SIZ HSH DAT MIN),
	S(UM_R_MISSING, L1 VER TAG CMT SIZ HSH DAT MIN), S(UM_R_MISSING, L1 VER TAG CMT FIL HSH DAT MIN),
	S(UM_R_MISSING, L1 VER TAG CMT FIL SIZ DAT MIN), S(UM_R_MISSING, L1 VER TAG CMT FIL SIZ HSH MIN),
	S(UM_R_MISSING, L1 VER TAG CMT FIL SIZ HSH DAT), S(UM_R_MISSING, L1 "Version 0.1.2\n" TAG REST),
	V("0.1"), V("0.1.2.3"), V("0.01.2"), V("0.1.65536"), V("0.1.2-rc1"), V("v0.1.2"), V("0.1.-2"), V("0..2"), V(" 0.1.2"),
	V("0.1.2 "), V("0.1.2-dev-dev"), V("0.1.99999999999999999999"),
	T("0.1.2"), T("v0.1.3"), T("v0.1.2-dev"), T("daily-2026-13-01"), T("daily-2026-02-29"), T("daily-2026-1-01"),
	T("daily-2026-12-26x"), T("../v0.1.2"), T("latest"), T("daily-2026-12-00"),
	S(UM_R_COMMIT, L1 VER TAG "commit 0123456\n" FIL SIZ HSH DAT MIN),
	S(UM_R_COMMIT, L1 VER TAG "commit 0123456789ABCDEF0123456789abcdef01234567\n" FIL SIZ HSH DAT MIN),
	S(UM_R_FILE, L1 VER TAG "file arielos-0.1.3.efi\n" CMT SIZ HSH DAT MIN),
	S(UM_R_FILE, L1 VER TAG "file ../arielos-0.1.2.efi\n" CMT SIZ HSH DAT MIN),
	Z("2147483648"), Z("041116672"), Z("-1"), Z("0x10"), Z("41116672 "), Z("99999999999999999999999"),
	S(UM_R_SHA, L1 VER TAG CMT FIL SIZ "sha256 " COM "\n" DAT MIN),
	S(UM_R_SHA, L1 VER TAG CMT FIL SIZ "sha256 " SHA "0\n" DAT MIN),
	S(UM_R_SHA, L1 VER TAG CMT FIL SIZ "sha256 g123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\n" DAT MIN),
	S(UM_R_DATA, L1 VER TAG CMT FIL SIZ HSH "data-version 01\n" MIN), S(UM_R_DATA, L1 VER TAG CMT FIL SIZ HSH "data-version 65536\n" MIN),
	S(UM_R_DATA, L1 VER TAG CMT FIL SIZ HSH "data-version one\n" MIN),
	S(UM_R_MIN, L1 VER TAG CMT FIL SIZ HSH DAT "min-version 0.1\n"), S(UM_R_MIN, L1 VER TAG CMT FIL SIZ HSH DAT "min-version 0.1.0-dev\n"),
};
#define N_SAMPLES (sizeof(samples) / sizeof(samples[0]))

static const char *const reason[UM_RULES] = { "", "over 4096", "printable", "at the end", "first line", "no key", "no value",
	"twice", "missing", "version is", "tag is", "commit is", "file is", "size is", "sha256 is", "data-version is", "min-version is" };

static int bad, good;
static void check(int ok, const char *what, long at)
{
	if (ok)
		good++;
	else {
		bad++;
		printf("[bad] %s (%ld)\n", what, at);
	}
}

/* a manifest of n bytes: GOOD and an unknown key filled up to it */
static char *filled(size_t n)
{
	char *p = malloc(n);
	memset(p, 'x', n);
	memcpy(p, GOOD "note ", sizeof(GOOD "note ") - 1);
	p[n - 1] = '\n';
	return p;
}

/* did the sample get the answer its rule asks for? From a copy of its exact length, so a build with
 * -fsanitize=address sees a read past the end */
static int as_expected(const struct sample *s)
{
	struct um_manifest m;
	char *p = malloc(s->n ? s->n : 1);
	memcpy(p, s->text, s->n);
	const char *why = um_parse(p, s->n, &m);
	free(p);
	if (s->rule == UM_R_NONE || !why)
		return s->rule == UM_R_NONE && !why;
	/* a field's reason starts with its name ("version is" is also inside "min-version is") */
	const char *in = strstr(why, reason[s->rule]);
	return in && (in == why || s->rule < UM_R_VERSION);
}

static struct um_version ver(const char *s)
{
	struct um_version v = { 0 };
	check(um_version(s, strlen(s), true, &v), s, 0);
	return v;
}

int main(void)
{
	char *at = filled(UM_MAX), *over = filled(UM_MAX + 1);
	const struct sample edge[2] = { { UM_R_NONE, at, UM_MAX }, { UM_R_LONG, over, UM_MAX + 1 } };
	for (size_t i = 0; i < N_SAMPLES; i++)
		check(as_expected(&samples[i]), "sample", (long)i);
	for (int i = 0; i < 2; i++)
		check(as_expected(&edge[i]), "length", (long)edge[i].n);

	/* each rule off: every sample of that rule must be seen to fail, and no other one */
	for (int r = 1; r < UM_RULES; r++) {
		int own = 0, seen = 0, others = 0;
		um_off = (enum um_rule)r;
		for (size_t i = 0; i < N_SAMPLES + 2; i++) {
			const struct sample *s = i < N_SAMPLES ? &samples[i] : &edge[i - N_SAMPLES];
			const int ok = as_expected(s);
			if ((int)s->rule == r) {
				own++;
				seen += !ok;
			} else
				others += !ok;
		}
		check(own && seen == own && !others, "control: the rule off is not seen by its samples alone", r);
	}
	um_off = UM_R_NONE;

	struct um_manifest m;
	check(!um_parse(GOOD, sizeof(GOOD) - 1, &m) && !strcmp(m.version, "0.1.2") && !strcmp(m.tag, "v0.1.2") &&
	      !strcmp(m.commit, COM) && !strcmp(m.file, "arielos-0.1.2.efi") && m.size == 41116672 &&
	      !strcmp(m.sha256, SHA) && m.data_version == 1 && !strcmp(m.min, "0.1.0") && m.v.y == 1 && m.v.z == 2, "the fields", 0);

	/* the order: each one is higher than all before it */
	static const char *const up[] = { "0.0.9", "0.1.0-dev", "0.1.0", "0.1.1-dev", "0.1.1", "0.1.2", "0.1.10-dev", "0.1.10",
					  "0.2.0-dev", "0.2.0", "0.10.0", "1.0.0-dev", "1.0.0", "10.0.0" };
	for (int i = 0; i < 14; i++)
		for (int j = 0; j < 14; j++) {
			const struct um_version a = ver(up[i]), b = ver(up[j]);
			const int c = um_compare(&a, &b);
			check((c > 0) == (i > j) && (c < 0) == (i < j), "the order of versions", i * 100 + j);
		}

	static const struct { const char *ours, *v, *min; uint32_t data; enum um_answer want; } judge[] = {
		{ "0.1.1", "0.1.2", "0.1.0", 1, UM_UPDATE },       { "0.1.2-dev", "0.1.2", "0.1.0", 1, UM_UPDATE },
		{ "0.1.2", "0.1.2", "0.1.0", 1, UM_NONE },         { "0.1.2", "0.1.2-dev", "0.1.0", 1, UM_NONE },
		{ "0.1.3", "0.1.2", "0.1.0", 1, UM_NONE },         { "0.1.10", "0.1.9", "0.1.0", 1, UM_NONE },
		{ "0.1.1", "0.3.0", "0.2.0", 1, UM_MIN_VERSION },  { "0.2.0-dev", "0.3.0", "0.2.0", 1, UM_MIN_VERSION },
		{ "0.2.0", "0.3.0", "0.2.0", 1, UM_UPDATE },       { "0.1.1", "0.3.0", "0.1.0", 2, UM_DATA_VERSION },
		{ "0.1.1", "0.3.0", "0.1.0", 0, UM_DATA_VERSION }, { "0.3.0", "0.3.0", "0.4.0", 2, UM_NONE },
	};
	for (size_t i = 0; i < sizeof(judge) / sizeof(judge[0]); i++) {
		const struct um_version ours = ver(judge[i].ours);
		m.v = ver(judge[i].v);
		m.min_v = ver(judge[i].min);
		m.data_version = judge[i].data;
		check(um_judge(&m, &ours) == judge[i].want, "the answer", (long)i);
	}
	check(um_tag("v0.1.2", 6) && um_tag("daily-2026-12-26", 16) && um_tag("v0.1.2-dev", 10), "tags taken", 0);
	check(!um_tag("latest", 6) && !um_tag("v0.1.2/..", 9) && !um_tag("v", 1) && !um_tag("", 0), "tags refused", 0);
	free(at);
	free(over);
	printf("update_manifest_test: %d checks, %d failed (%d refusals, each off in turn as its control)\n", good + bad, bad, UM_RULES - 1);
	return bad != 0;
}

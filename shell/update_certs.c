// SPDX-License-Identifier: MIT
/* Project Ariel - update_certs: the certificates of system_update_test.py, made at each run by the
 * container's libcrypto (it has no openssl program). Nothing of it is versioned or in the image.
 *
 *   update_certs DIR    DIR/ca.pem, a CA of its own, and servers' files, certificate then key:
 *                       good.pem (localhost, 127.0.0.1), host.pem (other.test only), expired.pem,
 *                       early.pem (valid from tomorrow), stranger.pem (as good, by a CA not in ca.pem) */
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/x509v3.h>
#include <stdio.h>
#include <stdlib.h>

#define DAY 86400L

static void need(int ok, const char *what)
{
	if (!ok) {
		fprintf(stderr, "update_certs: %s\n", what);
		exit(1);
	}
}

static void ext(X509 *c, X509V3_CTX *v, int nid, const char *value)
{
	X509_EXTENSION *e = X509V3_EXT_conf_nid(NULL, v, nid, value);
	need(e && X509_add_ext(c, e, -1), "an extension");
	X509_EXTENSION_free(e);
}

/* a certificate for key, valid from..to seconds from now; san NULL: a CA, signed by itself */
static X509 *make(EVP_PKEY *key, const char *cn, X509 *ca, EVP_PKEY *ca_key, const char *san, long from, long to)
{
	static long serial;
	X509 *c = X509_new();
	need(c != NULL, "X509_new");
	X509_set_version(c, 2);
	ASN1_INTEGER_set(X509_get_serialNumber(c), ++serial);
	X509_gmtime_adj(X509_getm_notBefore(c), from);
	X509_gmtime_adj(X509_getm_notAfter(c), to);
	X509_set_pubkey(c, key);
	X509_NAME *n = X509_NAME_new();
	need(n && X509_NAME_add_entry_by_txt(n, "CN", MBSTRING_ASC, (const unsigned char *)cn, -1, -1, 0) &&
	     X509_set_subject_name(c, n), "a name");
	X509_NAME_free(n);
	X509_set_issuer_name(c, X509_get_subject_name(san ? ca : c));
	X509V3_CTX v;
	X509V3_set_ctx_nodb(&v);
	X509V3_set_ctx(&v, san ? ca : c, c, NULL, NULL, 0);
	ext(c, &v, NID_subject_key_identifier, "hash");
	ext(c, &v, NID_basic_constraints, san ? "critical,CA:FALSE" : "critical,CA:TRUE");
	if (san) {
		ext(c, &v, NID_authority_key_identifier, "keyid");
		ext(c, &v, NID_subject_alt_name, san);
	} else
		ext(c, &v, NID_key_usage, "critical,keyCertSign,cRLSign");
	need(X509_sign(c, san ? ca_key : key, EVP_sha256()) > 0, "X509_sign");
	return c;
}

static void save(const char *dir, const char *name, X509 *c, EVP_PKEY *key)
{
	char path[4096];
	snprintf(path, sizeof(path), "%s/%s.pem", dir, name);
	FILE *f = fopen(path, "w");
	need(f && PEM_write_X509(f, c) && (!key || PEM_write_PrivateKey(f, key, NULL, NULL, 0, NULL, NULL)) && !fclose(f), path);
}

int main(int argc, char **argv)
{
	const char *const here = "DNS:localhost,IP:127.0.0.1";
	need(argc == 2, "usage: update_certs DIR");
	EVP_PKEY *ck = EVP_EC_gen("P-256"), *ok = EVP_EC_gen("P-256"), *k = EVP_EC_gen("P-256");
	need(ck && ok && k, "a key");
	X509 *ca = make(ck, "Ariel update test CA", NULL, NULL, NULL, -30 * DAY, 30 * DAY);
	X509 *other = make(ok, "Another test CA", NULL, NULL, NULL, -30 * DAY, 30 * DAY);
	save(argv[1], "ca", ca, NULL);
	save(argv[1], "good", make(k, "localhost", ca, ck, here, -DAY, DAY), k);
	save(argv[1], "host", make(k, "other.test", ca, ck, "DNS:other.test", -DAY, DAY), k);
	save(argv[1], "expired", make(k, "localhost", ca, ck, here, -2 * DAY, -DAY), k);
	save(argv[1], "early", make(k, "localhost", ca, ck, here, DAY, 2 * DAY), k);
	save(argv[1], "stranger", make(k, "localhost", other, ok, here, -DAY, DAY), k);
	return 0;
}

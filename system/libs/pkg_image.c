/* SPDX-License-Identifier: MIT */
/* Project Ariel - the outer image of a community package (pkg_image.h). "S n" below: research/pkg-image-format.md,
 * section n. The whole file is hostile input: each place is checked against the size of what holds it before it is
 * used, sums are written as differences so that they cannot wrap, and no loop or stack is driven by the file alone:
 * an open reads at most FOLDER_BLOCKS of each folder, and all the inodes together claim at most the image's blocks. */
#include "pkg_image.h"

#include <errno.h>
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#ifdef PKG_CONTROLS
unsigned pkg_controls;
#define CONTROL(bit) (pkg_controls & (bit))
#else
#define CONTROL(bit) 0
#endif

#define HEADER      0x1000u              /* the container's header */
#define SUPER_READ  0x5A0u               /* what the ICV covers (S 8.1) */
#define PFS_MAGIC   0x01332A0Bu
#define PER_BLOCK   (PKG_BLOCK / 36u)    /* pointers in an indirect block: (digest, u32), 1820 (S 8.3) */
#define NO_BLOCK    UINT32_MAX
#define FOLDER_BLOCKS 16u                /* Ariel's own bound: the names of a whole inode table fit in one block */
enum { MODE_SIGNED = 1, MODE_64 = 2, MODE_ENCRYPTED = 4, MODE_ALWAYS = 8 };

static const struct { const char *code, *verdict, *text; } whys[PKG_WHYS] = {
	[PKG_OK] = { "ok", "opened", "the outer image is open" },
	[PKG_STORE] = { "store", "encrypted-store", "a PlayStation Store package" },
	[PKG_DELTA] = { "changed-blocks", "update-not-supported", "an update made of changed blocks only" },
	[PKG_MAGIC] = { "magic", "unknown-format", "wrong magic: not a package" },
	[PKG_FIRST_BYTE] = { "first-byte-5", "unknown-format", "the first block's byte 5 has a value no source names" },
	[PKG_ALONE] = { "container-alone", "incomplete-split", "a PS5 container without its image" },
	[PKG_CUT] = { "cut", "damaged", "the file ends before the package does" },
	[PKG_CONTAINER] = { "container", "damaged", "the container's header or entry table is not valid" },
	[PKG_TYPE] = { "container-type", "unknown-format", "a container type that is not known" },
	[PKG_ENTRY_KEYS] = { "entry-0x10", "damaged", "entry 0x10 is missing, or not of this content id" },
	[PKG_ENTRY_DIGESTS] = { "entry-0x40a", "damaged", "entry 0x40A is missing or has not one digest per block" },
	[PKG_PLACE] = { "image-place", "damaged", "the image's or the superblock's place is not valid" },
	[PKG_NO_SUPER] = { "no-superblock", "encrypted-image", "no superblock in clear: a store package, or damaged" },
	[PKG_VERSION] = { "image-version", "unknown-format", "an image version not known for this system" },
	[PKG_FORM] = { "image-form", "unknown-format", "a form of image Ariel has no source for" },
	[PKG_PASS_FORM] = { "passcode-form", "encrypted-image", "a passcode is 32 ASCII characters" },
	[PKG_PASSCODE] = { "passcode", "encrypted-image", "the passcode does not open this package" },
	[PKG_ICV] = { "superblock-digest", "damaged", "the superblock does not match its digest" },
	[PKG_TABLE_DIGEST] = { "inode-table-digest", "damaged", "the inode table does not match its digest" },
	[PKG_BLOCK_DIGEST] = { "block-digest", "damaged", "a block does not match its pointer's digest" },
	[PKG_IMAGE_DIGEST] = { "image-digest", "damaged", "a block does not match its digest in entry 0x40A" },
	[PKG_INODE_NUMBER] = { "inode-number", "damaged", "an inode number past the table's count" },
	[PKG_INODE_MODE] = { "inode-mode", "damaged", "an inode is not the file or folder its row says" },
	[PKG_INODE_SIZE_BAD] = { "inode-size", "damaged", "an inode's size does not fit its blocks or the image" },
	[PKG_BLOCK_NUMBER] = { "block-number", "damaged", "a block number outside the image, or the superblock's" },
	[PKG_NO_DIGEST] = { "run-of-blocks", "unknown-format", "a run of blocks with no digest each, in a signed image" },
	[PKG_DEEP] = { "too-many-blocks", "unknown-format", "a file larger than double indirect blocks reach" },
	[PKG_ROW] = { "folder-row", "damaged", "a folder's row is not valid" },
	[PKG_ROW_NAME] = { "row-name", "damaged", "a folder's row has a name that is not allowed" },
	[PKG_TWICE] = { "inode-twice", "damaged", "an inode is named twice" },
	[PKG_NO_DATA] = { "no-pfs-image", "damaged", "there is no uroot/pfs_image.dat" },
	[PKG_IO] = { "io", "io", "the package could not be read" },
	[PKG_MEMORY] = { "memory", "io", "no memory" },
	[PKG_CRYPTO] = { "libcrypto", "io", "libcrypto refused an operation" },
};
const char *pkg_why_code(enum pkg_why w) { return whys[w].code; }
const char *pkg_why_verdict(enum pkg_why w) { return whys[w].verdict; }
const char *pkg_why_text(enum pkg_why w) { return whys[w].text; }

static bool no(struct pkg_err *e, enum pkg_why why, uint64_t at)
{
	*e = (struct pkg_err){ .why = why, .at = at };
	return false;
}

/* x86-64 only, as all of system/: little-endian fields are read as they are */
static uint16_t le16(const uint8_t *p) { uint16_t v; memcpy(&v, p, 2); return v; }
static uint32_t le32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static uint64_t le64(const uint8_t *p) { uint64_t v; memcpy(&v, p, 8); return v; }
static uint16_t be16(const uint8_t *p) { return __builtin_bswap16(le16(p)); }
static uint32_t be32(const uint8_t *p) { return __builtin_bswap32(le32(p)); }
static uint64_t be64(const uint8_t *p) { return __builtin_bswap64(le64(p)); }

int pkg_fd_read(void *fd, uint64_t at, void *buf, size_t n)
{
	for (uint8_t *p = buf; n;) {
		const ssize_t r = pread(*(int *)fd, p, n, (off_t)at);
		if (r < 0 && errno == EINTR)
			continue;
		if (r < 0)
			return errno;
		if (!r)
			return EIO;     /* shorter than it was: the caller asked inside the size */
		p += r;
		at += (uint64_t)r;
		n -= (size_t)r;
	}
	return 0;
}

static bool get(const struct pkg_src *s, uint64_t at, void *buf, size_t n, struct pkg_err *e)
{
	if (at > s->size || n > s->size - at)
		return no(e, PKG_CUT, at);
	const int r = s->read(s->ctx, at, buf, n);
	if (!r)
		return true;
	no(e, PKG_IO, at);
	e->sys = r;
	return false;
}

/* ---- the digests and the cipher ---- */

static bool hash(bool sha3, const void *p, size_t n, uint8_t out[32])
{
	return EVP_Digest(p, n, out, NULL, sha3 ? EVP_sha3_256() : EVP_sha256(), NULL) == 1;
}
static bool hmac(const uint8_t key[32], const void *p, size_t n, uint8_t out[32])
{
	return HMAC(EVP_sha256(), key, 32, p, n, out, NULL) != NULL;
}
/* a clear block's digest: HMAC with the sign key on PS4, plain SHA3-256 on PS5 (S 5) */
static bool block_hash(const struct pkg_image *im, const void *p, size_t n, uint8_t out[32])
{
	return im->ps5 ? hash(true, p, n, out) : hmac(im->sign, p, n, out);
}

/* One block in place (S 4 step 3, S 5). meta: not a block of pfs_image.dat (PS5: bit 47 of the tweak). */
static bool decrypt(const struct pkg_image *im, EVP_CIPHER_CTX *cx, uint8_t *b, uint32_t block, bool meta)
{
	const uint32_t unit = im->ps5 ? PKG_BLOCK : 0x1000;
	for (uint32_t at = 0; at < PKG_BLOCK; at += unit) {
		uint8_t iv[16] = { 0 };
		uint64_t number = im->ps5 ? block : (uint64_t)block * 16 + at / unit;
		int got;
		if (im->ps5 && meta && !CONTROL(PKG_C_NO_BIT47))
			number |= UINT64_C(1) << 47;
		memcpy(iv, &number, 8);
		if (EVP_DecryptInit_ex(cx, NULL, NULL, NULL, iv) != 1 ||
		    EVP_DecryptUpdate(cx, b + at, &got, b + at, (int)unit) != 1 || got != (int)unit)
			return false;
	}
	return true;
}

/* ---- the container ---- */

struct entries { uint64_t keys, digests; uint32_t digests_size; };
struct container {
	uint8_t content_id[48];    /* padded with zeros, as it is hashed (S 4 step 1) */
	uint64_t image, image_size, end, package_size;
	bool new_crypt;
	struct entries ent;
};

static bool container(struct pkg_image *im, uint64_t base, struct container *c, struct pkg_err *e)
{
	uint8_t h[HEADER];
	if (!get(&im->src, base, h, sizeof h, e))
		return false;
	if (memcmp(h, "\x7f" "CNT", 4))
		return no(e, PKG_CONTAINER, base);
	if (be32(h + 4) == 0x20001 && !im->ps5)
		return no(e, PKG_ALONE, 0);
	/* PS4: LibOrbisPkg (PKG/Enums.cs, PKGFlags) names bit 0x40000000 INTERNAL; set on title Q's two packages, which read whole */
	if ((be32(h + 4) & (im->ps5 ? ~0u : ~0x40000000u)) != (im->ps5 ? 0x20001u : 1u))
		return no(e, PKG_TYPE, be32(h + 4));
	const uint32_t count = be32(h + 0x10), table = be32(h + 0x18);
	const uint64_t body = be64(h + 0x20), body_size = be64(h + 0x28), room = im->src.size - base;
	if (count != be16(h + 0x16))
		return no(e, PKG_CONTAINER, 0x10);
	if (body > room || body_size > room - body)
		return no(e, PKG_CUT, base);
	c->end = body + body_size;
	if (table < body || table > c->end || (uint64_t)count * 32 > c->end - table)
		return no(e, PKG_CONTAINER, 0x18);
	for (uint32_t i = 0; i < count; i++) {      /* at most 65535: the count's second copy is 16 bits */
		uint8_t r[32];
		if (!get(&im->src, base + table + i * 32u, r, sizeof r, e))
			return false;
		const uint32_t id = be32(r), at = be32(r + 0x10), size = be32(r + 0x14);
		if (at > c->end || size > c->end - at)
			return no(e, PKG_CONTAINER, id);
		if (id != 0x10 && id != 0x40A)
			continue;
		const enum pkg_why why = id == 0x10 ? PKG_ENTRY_KEYS : PKG_ENTRY_DIGESTS;
		uint64_t *const place = id == 0x10 ? &c->ent.keys : &c->ent.digests;
		if (*place || !at || be32(r + 8) >> 31 || (id == 0x10 && size < 0x100))
			return no(e, why, id);      /* twice, encrypted, or too short for its digests */
		*place = base + at;
		if (id == 0x40A)
			c->ent.digests_size = size;
	}
	memcpy(c->content_id, h + 0x40, 36);
	c->new_crypt = !im->ps5 && be64(h + 0x408) >> 61 & 1;     /* 0x2000000000000000 (S 4) */
	c->image = be64(h + 0x410);
	c->image_size = be64(h + 0x418);
	c->package_size = be64(h + 0x430);
	return true;
}

/* The container, and the image's place in the file; *super_at: the superblock's. The store mark comes first. */
static bool places(struct pkg_image *im, struct container *c, uint64_t *super_at, struct pkg_err *e)
{
	uint8_t f[0x60];
	const uint64_t size = im->src.size;
	if (size < sizeof f)
		return no(e, PKG_MAGIC, 0);
	if (!get(&im->src, 0, f, sizeof f, e))
		return false;
	const bool fih = !memcmp(f, "\x7f" "FIH", 4), lih = !memcmp(f, "\x7f" "LIH", 4);
	if ((fih || lih) && f[5] == 0x80)
		return no(e, PKG_STORE, 0);
	if (lih)
		return no(e, PKG_DELTA, 0);
	if (!fih && memcmp(f, "\x7f" "CNT", 4))
		return no(e, PKG_MAGIC, 0);
	if (fih && f[5])
		return no(e, PKG_FIRST_BYTE, f[5]);
	im->ps5 = fih;
	const uint64_t at = fih ? le64(f + 0x58) : 0;
	if (!container(im, at, c, e))
		return false;
	im->base = c->image;
	if (c->image > size || c->image_size > size - c->image || c->package_size > size)
		return no(e, PKG_CUT, c->image);
	if (fih && (le64(f + 0x10) != c->image || le64(f + 0x18) != c->image_size || c->image != PKG_BLOCK ||
	            c->image + c->image_size > at))
		return no(e, PKG_PLACE, c->image);
	if (!fih && c->image < c->end)
		return no(e, PKG_PLACE, c->image);
	if (!c->image_size || c->image_size % PKG_BLOCK || c->image_size / PKG_BLOCK >= NO_BLOCK)
		return no(e, PKG_PLACE, c->image_size);
	im->nblocks = (uint32_t)(c->image_size / PKG_BLOCK);
	*super_at = fih ? le64(f + 0x20) : c->image;
	if (*super_at < im->base || *super_at - im->base >= c->image_size || (*super_at - im->base) % PKG_BLOCK)
		return no(e, PKG_PLACE, *super_at);
	im->super = (uint32_t)((*super_at - im->base) / PKG_BLOCK);
	return true;
}

/* ---- the keys ---- */

/* K(1) from the content id and the passcode (S 4 step 1), confirmed by entry 0x10 (S 6.2, check 1), then the image's
 * own keys (S 4 step 2, S 5). */
static bool keys(struct pkg_image *im, const struct container *c, const char *passcode, const uint8_t seed[16],
		 struct pkg_err *e)
{
	uint8_t m[96], entry[0x60], d[32], ek[32], k[32], msg[20] = { 1 };
	const uint8_t one[4] = { 0, 0, 0, 1 };        /* BE32(1) */
	bool ok = false;
	if (!passcode)
		passcode = "00000000000000000000000000000000";
	bool form = strnlen(passcode, PKG_PASSCODE_LEN + 1) == PKG_PASSCODE_LEN;
	for (unsigned i = 0; form && i < PKG_PASSCODE_LEN; i++)
		form = (uint8_t)passcode[i] < 0x80;
	if (!form)
		return no(e, PKG_PASS_FORM, 0);
	if (!c->ent.keys)
		return no(e, PKG_ENTRY_KEYS, 0);
	if (!get(&im->src, c->ent.keys, entry, sizeof entry, e))
		return false;
	no(e, PKG_CRYPTO, 0);
	if (!hash(im->ps5, one, 4, m) || !hash(im->ps5, c->content_id, sizeof c->content_id, m + 32))
		goto out;
	memcpy(m + 64, passcode, 32);
	if (!hash(im->ps5, m, sizeof m, ek) || !hash(im->ps5, ek, 32, d))
		goto out;
	for (int i = 0; i < 32; i++)
		d[i] ^= ek[i];
	if (memcmp(entry, m + 32, 32)) {              /* the content id's own digest: the entry, not the passcode */
		no(e, PKG_ENTRY_KEYS, 0);
		goto out;
	}
	if (memcmp(entry + 0x40, d, 32) && !CONTROL(PKG_C_NO_CHECK1)) {
		no(e, PKG_PASSCODE, 0);
		goto out;
	}
	if ((im->ps5 || c->new_crypt || CONTROL(PKG_C_NEW_CRYPT)) && !hmac(ek, seed, 16, ek))
		goto out;
	memcpy(msg + 4, seed, 16);                    /* LE32(1) || seed; LE32(2) for the sign key */
	if (!hmac(ek, msg, sizeof msg, k))
		goto out;
	msg[0] = 2;
	if (!hmac(ek, msg, sizeof msg, im->sign))
		goto out;
	const bool swap = CONTROL(PKG_C_SWAP_KEYS);   /* k: the tweak key first; libcrypto: the data key first */
	memcpy(im->xts, k + (swap ? 0 : 16), 16);
	memcpy(im->xts + 16, k + (swap ? 16 : 0), 16);
	no(e, PKG_OK, 0);
	ok = true;
out:
	OPENSSL_cleanse(m, sizeof m);
	OPENSSL_cleanse(ek, sizeof ek);
	OPENSSL_cleanse(k, sizeof k);
	return ok;
}

/* ---- the superblock ---- */

static bool super(struct pkg_image *im, const struct container *c, uint64_t at, const char *passcode, struct pkg_err *e)
{
	uint8_t s[SUPER_READ], want[32], d[32];
	if (!get(&im->src, at, s, sizeof s, e))
		return false;
	if (le64(s + 8) != PFS_MAGIC)
		return no(e, PKG_NO_SUPER, im->super);
	if (le64(s) != (im->ps5 ? 2u : 1u))
		return no(e, PKG_VERSION, le64(s));
	const uint16_t mode = le16(s + 0x1C);
	im->marker = im->ps5 && !memcmp(s + 0x370, "PPRPLAIN-NOAUTH!", 16);
	im->encrypted = !im->marker && mode & MODE_ENCRYPTED;
	/* PS5 in clear needs no key at all. PS4 in clear still does: its digests are HMACs with the sign key (S 5) */
	if ((im->encrypted || !im->ps5) && !keys(im, c, passcode, s + 0x370, e))
		return false;
	memcpy(want, s + 0x380, 32);
	memset(s + 0x380, 0, 32);
	if (!block_hash(im, s, sizeof s, d))
		return no(e, PKG_CRYPTO, 0);
	if (memcmp(d, want, 32) && !CONTROL(PKG_C_NO_CHECK2))
		return no(e, PKG_ICV, im->super);
	/* The forms the document describes for an outer image, and no other: signed with 32-bit inodes, 64 KiB blocks,
	 * the super root at inode 0 (+0x48 zero), an inode table of one block (S 12: where a second block's pointer
	 * is, the sources do not settle). */
	if ((mode | MODE_ENCRYPTED) != (MODE_SIGNED | MODE_ENCRYPTED | MODE_ALWAYS))
		return no(e, PKG_FORM, 0x1C);
	if (le32(s + 0x20) != PKG_BLOCK)
		return no(e, PKG_FORM, 0x20);
	if (le64(s + 0x48))
		return no(e, PKG_FORM, 0x48);
	if (le64(s + 0x40) != 1)
		return no(e, PKG_FORM, 0x40);
	const uint64_t n = le64(s + 0x30), table = le64(s + 0xD8);
	if (!n || n > PKG_MAX_INODES)
		return no(e, PKG_INODE_NUMBER, n);
	if (table >= im->nblocks || table == im->super)
		return no(e, PKG_BLOCK_NUMBER, table);
	im->ninodes = (uint32_t)n;
	im->table = (uint32_t)table;
	memcpy(im->table_digest, s + 0xB8, 32);
	return true;
}

/* ---- blocks ---- */

struct slot { uint8_t *b; uint32_t block; bool meta; uint8_t digest[32]; };
struct pkg_reader {
	const struct pkg_image *im;
	EVP_CIPHER_CTX *cx;
	uint8_t *seen;            /* pkg_verify: one bit per block read and checked */
	struct slot slot[3];      /* a file's block, its indirect block, the double indirect one */
};

struct pkg_reader *pkg_reader_new(const struct pkg_image *im)
{
	struct pkg_reader *const rd = calloc(1, sizeof *rd);
	uint8_t *const b = malloc(3 * PKG_BLOCK);
	EVP_CIPHER_CTX *const cx = EVP_CIPHER_CTX_new();
	if (!rd || !b || !cx || EVP_DecryptInit_ex(cx, EVP_aes_128_xts(), NULL, im->xts, NULL) != 1) {
		free(rd);
		free(b);
		EVP_CIPHER_CTX_free(cx);
		return NULL;
	}
	EVP_CIPHER_CTX_set_padding(cx, 0);
	rd->im = im;
	rd->cx = cx;
	for (int i = 0; i < 3; i++)
		rd->slot[i] = (struct slot){ .b = b + i * PKG_BLOCK, .block = NO_BLOCK };
	return rd;
}

void pkg_reader_free(struct pkg_reader *rd)
{
	if (!rd)
		return;
	EVP_CIPHER_CTX_free(rd->cx);
	free(rd->slot[0].b);
	free(rd);
}

/* One block in clear, checked, into slot s. digest NULL: a block no pointer names (pkg_verify), check 5 only.
 * bad: the reason when the pointer's digest does not match. */
static const uint8_t *block(struct pkg_reader *rd, int s, uint32_t n, bool meta, const uint8_t *digest,
			    enum pkg_why bad, struct pkg_err *e)
{
	const struct pkg_image *const im = rd->im;
	struct slot *const sl = &rd->slot[s];
	uint8_t want[32] = { 0 }, d[32], image[32];
	if (n >= im->nblocks || (n == im->super && digest)) {
		no(e, PKG_BLOCK_NUMBER, n);
		return NULL;
	}
	if (digest)                     /* a copy: it may lie in the slot this block replaces */
		memcpy(want, digest, 32);
	if (digest && sl->block == n && sl->meta == meta && !memcmp(sl->digest, want, 32))
		return sl->b;
	sl->block = NO_BLOCK;
	if (!get(&im->src, im->base + (uint64_t)n * PKG_BLOCK, sl->b, PKG_BLOCK, e))
		return NULL;
	if ((im->encrypted && n != im->super && !decrypt(im, rd->cx, sl->b, n, meta)) ||
	    !block_hash(im, sl->b, PKG_BLOCK, d)) {
		no(e, PKG_CRYPTO, n);
		return NULL;
	}
	if (digest && memcmp(d, want, 32) && !CONTROL(PKG_C_NO_CHECK4)) {
		no(e, bad, n);
		return NULL;
	}
	if (im->ps5) {                  /* check 5: the same digest, its bytes reversed (S 9) */
		if (!get(&im->src, im->digests + (uint64_t)n * 32, image, 32, e))
			return NULL;
		for (int i = 0; i < 32; i++)
			if (image[i] != d[31 - i]) {
				no(e, PKG_IMAGE_DIGEST, n);
				return NULL;
			}
	}
	if (rd->seen)
		rd->seen[n / 8] |= (uint8_t)(1u << n % 8);
	if (digest) {
		memcpy(sl->digest, want, 32);
		sl->meta = meta;
		sl->block = n;
	}
	return sl->b;
}

/* ---- inodes ---- */

struct node { const uint8_t *i; uint64_t size; uint32_t blocks; bool folder, meta; };

static bool node(const struct pkg_image *im, uint32_t n, struct node *o, struct pkg_err *e)
{
	if (n >= im->ninodes)
		return no(e, PKG_INODE_NUMBER, n);
	o->i = im->inodes + n * PKG_INODE_SIZE;
	const uint16_t kind = le16(o->i) & 0xF000;
	if (kind != 0x8000 && kind != 0x4000)
		return no(e, PKG_INODE_MODE, n);
	o->folder = kind == 0x4000;
	o->meta = true;
	o->size = le64(o->i + 8);
	o->blocks = le32(o->i + 0x60);
	if (o->blocks > im->nblocks || o->size > (uint64_t)o->blocks * PKG_BLOCK)
		return no(e, PKG_INODE_SIZE_BAD, n);
	if (o->blocks > 12u + PER_BLOCK + PER_BLOCK * PER_BLOCK)
		return no(e, PKG_DEEP, n);
	if (o->folder && o->blocks > FOLDER_BLOCKS)
		return no(e, PKG_INODE_SIZE_BAD, n);
	if (o->blocks > 1 && le32(o->i + 0x64 + 36 + 32) == NO_BLOCK)
		return no(e, PKG_NO_DIGEST, n);       /* S 8.3 rule 1: only the first block would have a digest */
	return true;
}

/* The pointer (digest, number) of block k of an inode, k < blocks (S 8.3): 12 direct, one indirect block, one double
 * indirect. It lies in the inode table or in slot 1 */
static const uint8_t *node_pointer(struct pkg_reader *rd, const struct node *o, uint32_t k, struct pkg_err *e)
{
	const uint8_t *p = o->i + 0x64;
	if (k < 12) {
		p += k * 36;
	} else if ((k -= 12) < PER_BLOCK) {
		p += 12 * 36;
		if (!(p = block(rd, 1, le32(p + 32), true, p, PKG_BLOCK_DIGEST, e)))
			return NULL;
		p += k * 36;
	} else {
		k -= PER_BLOCK;
		p += 13 * 36;
		if (!(p = block(rd, 2, le32(p + 32), true, p, PKG_BLOCK_DIGEST, e)))
			return NULL;
		p += k / PER_BLOCK * 36;
		if (!(p = block(rd, 1, le32(p + 32), true, p, PKG_BLOCK_DIGEST, e)))
			return NULL;
		p += k % PER_BLOCK * 36;
	}
	return p;
}
static const uint8_t *node_block(struct pkg_reader *rd, const struct node *o, uint32_t k, struct pkg_err *e)
{
	const uint8_t *const p = node_pointer(rd, o, k, e);
	return p ? block(rd, 0, le32(p + 32), o->meta, p, PKG_BLOCK_DIGEST, e) : NULL;
}

/* ---- folders ---- */

static bool add(struct pkg_image *im, uint32_t parent, uint32_t inode, bool folder, const uint8_t *name, uint32_t len,
		struct pkg_err *e)
{
	struct node o;
	uint64_t claimed = 0;
	if (!node(im, inode, &o, e))
		return false;
	if (o.folder != folder)
		return no(e, PKG_INODE_MODE, inode);
	/* a folder met twice is a loop (S 8.4). A file named twice is refused too, Ariel's own bound: ent[] can
	 * then hold every name, and the outer images have no links */
	for (uint32_t i = 0; i < im->nent; i++)
		if (im->ent[i].inode == inode)
			return no(e, PKG_TWICE, inode);
	/* a block belongs to one inode: more blocks than the image has means pointers that repeat, which would let a
	 * small file ask for hours of reading (pkg_verify) */
	for (uint32_t i = 0; i < im->nent; i++)
		claimed += im->ent[i].blocks;
	if (claimed + o.blocks > im->nblocks)
		return no(e, PKG_INODE_SIZE_BAD, inode);
	struct pkg_ent *const t = &im->ent[im->nent++];
	*t = (struct pkg_ent){ .inode = inode, .blocks = o.blocks, .size = o.size, .parent = (uint8_t)parent, .folder = folder };
	memcpy(t->name, name, len);
	return true;
}

/* the rows of one block of folder ent[f] (S 8.4) */
static bool rows(struct pkg_image *im, uint32_t f, const uint8_t *b, struct pkg_err *e)
{
	for (uint32_t at = 0; at < PKG_BLOCK;) {
		const uint8_t *const r = b + at;
		const uint32_t left = PKG_BLOCK - at;
		if (left < 16) {                /* no room for a row: only zeros may be here */
			for (uint32_t i = 0; i < left; i++)
				if (r[i])
					return no(e, PKG_ROW, im->ent[f].inode);
			return true;
		}
		const uint32_t inode = le32(r), type = le32(r + 4), len = le32(r + 8), size = le32(r + 12);
		if (!size)
			return true;            /* ends this block, not the folder */
		if (len > left || size != ((len + 17 + 7) & ~7u) || size > left || type < 2 || type > 5)
			return no(e, PKG_ROW, im->ent[f].inode);
		if (inode >= im->ninodes)
			return no(e, PKG_INODE_NUMBER, inode);
		const uint8_t *const name = r + 16;
		if (type <= 3) {
			if (!len || len > PKG_NAME_MAX || memchr(name, 0, len) || memchr(name, '/', len) ||
			    (name[0] == '.' && (len == 1 || (len == 2 && name[1] == '.'))))
				return no(e, PKG_ROW_NAME, inode);
			if (!add(im, f, inode, type == 3, name, len, e))
				return false;
		}
		at += size;
	}
	return true;
}

/* The names, from the super root. ent[] is also the queue: a folder's names are added after it, each inode once, so
 * the walk ends without recursion. */
static bool names(struct pkg_image *im, struct pkg_reader *rd, struct pkg_err *e)
{
	uint32_t uroot = 0;
	if (!add(im, 0, 0, true, (const uint8_t *)"", 0, e))
		return false;
	for (uint32_t f = 0; f < im->nent; f++) {
		struct node o;
		if (!im->ent[f].folder)
			continue;
		if (!node(im, im->ent[f].inode, &o, e))
			return false;
		for (uint32_t k = 0; k < o.blocks; k++) {
			const uint8_t *const b = node_block(rd, &o, k, e);
			if (!b || !rows(im, f, b, e))
				return false;
		}
	}
	for (uint32_t i = 1; i < im->nent && !uroot; i++)
		if (im->ent[i].folder && !im->ent[i].parent && !strcmp(im->ent[i].name, "uroot"))
			uroot = i;
	for (uint32_t i = 1; uroot && i < im->nent && !im->data; i++)
		if (!im->ent[i].folder && im->ent[i].parent == uroot && !strcmp(im->ent[i].name, "pfs_image.dat"))
			im->data = i;
	return im->data || no(e, PKG_NO_DATA, 0);
}

/* ---- the interface ---- */

struct pkg_image *pkg_open(const struct pkg_src *src, const char *passcode, struct pkg_err *e)
{
	struct container c = { 0 };
	struct pkg_reader *rd = NULL;
	uint64_t at;
	no(e, PKG_OK, 0);
	struct pkg_image *const im = calloc(1, sizeof *im);
	if (!im) {
		no(e, PKG_MEMORY, 0);
		return NULL;
	}
	im->src = *src;
	if (!places(im, &c, &at, e) || !super(im, &c, at, passcode, e))
		goto fail;
	if (im->ps5 && (!c.ent.digests || c.ent.digests_size != (uint64_t)im->nblocks * 32)) {
		no(e, PKG_ENTRY_DIGESTS, c.ent.digests_size);
		goto fail;
	}
	im->digests = c.ent.digests;
	if (!(rd = pkg_reader_new(im))) {
		no(e, PKG_MEMORY, 0);
		goto fail;
	}
	const uint8_t *b = block(rd, 0, im->table, true, im->table_digest, PKG_TABLE_DIGEST, e);     /* check 3 */
	if (!b)
		goto fail;
	memcpy(im->inodes, b, PKG_BLOCK);
	if (im->ps5 && !block(rd, 0, im->super, true, NULL, PKG_OK, e))    /* the superblock's block has a digest there too */
		goto fail;
	if (!names(im, rd, e))
		goto fail;
	pkg_reader_free(rd);
	return im;
fail:
	pkg_reader_free(rd);
	pkg_close(im);
	return NULL;
}

void pkg_close(struct pkg_image *im)
{
	if (im)
		OPENSSL_clear_free(im, sizeof *im);
}

static bool open_node(const struct pkg_image *im, uint32_t e, struct node *o, struct pkg_err *err)
{
	if (e >= im->nent)
		return no(err, PKG_INODE_NUMBER, e);
	if (!node(im, im->ent[e].inode, o, err))
		return false;
	o->meta = e != im->data;
	return true;
}

int64_t pkg_read(struct pkg_reader *rd, uint32_t ent, uint64_t off, void *buf, size_t n, struct pkg_err *e)
{
	struct node o;
	uint8_t *p = buf;
	no(e, PKG_OK, 0);
	if (!open_node(rd->im, ent, &o, e))
		return -1;
	if (o.folder) {
		no(e, PKG_INODE_MODE, rd->im->ent[ent].inode);
		return -1;
	}
	if (off >= o.size)
		return 0;
	if (n > o.size - off)
		n = (size_t)(o.size - off);
	for (size_t left = n; left;) {
		const uint32_t in = (uint32_t)(off % PKG_BLOCK);
		const size_t part = left < PKG_BLOCK - in ? left : PKG_BLOCK - in;
		const uint8_t *const b = node_block(rd, &o, (uint32_t)(off / PKG_BLOCK), e);
		if (!b)
			return -1;
		memcpy(p, b + in, part);
		p += part;
		off += part;
		left -= part;
	}
	return (int64_t)n;
}

bool pkg_verify(const struct pkg_image *im, uint32_t *checked, struct pkg_err *e)
{
	struct pkg_reader *const rd = pkg_reader_new(im);
	uint8_t *const seen = calloc(1, im->nblocks / 8 + 1);
	bool ok = false;
	*checked = 0;
	no(e, PKG_MEMORY, 0);
	if (!rd || !seen)
		goto out;
	rd->seen = seen;
	if (!block(rd, 0, im->table, true, im->table_digest, PKG_TABLE_DIGEST, e))
		goto out;
	for (uint32_t i = 0; i < im->nent; i++) {
		struct node o;
		if (!open_node(im, i, &o, e))
			goto out;
		for (uint32_t k = 0; k < o.blocks; k++)
			if (!node_block(rd, &o, k, e))
				goto out;
	}
	for (uint32_t n = 0; im->ps5 && n < im->nblocks; n++)
		if (!(seen[n / 8] >> n % 8 & 1) && !block(rd, 0, n, true, NULL, PKG_OK, e))
			goto out;
	for (uint32_t n = 0; n < im->nblocks; n++)
		*checked += seen[n / 8] >> n % 8 & 1;
	no(e, PKG_OK, 0);
	ok = true;
out:
	pkg_reader_free(rd);
	free(seen);
	return ok;
}

/* ---- a copy checked as its blocks pass ---- */

struct pkg_map {
	const struct pkg_image *im;
	EVP_CIPHER_CTX *cx;
	uint8_t *how, *digest;          /* for each block: enum how, and its digest's 32 bytes */
};
enum how { HOW_NONE, HOW_META, HOW_DATA, HOW_CLEAR };

void pkg_map_free(struct pkg_map *m)
{
	if (!m)
		return;
	EVP_CIPHER_CTX_free(m->cx);
	free(m->how), free(m->digest);
	free(m);
}

struct pkg_map *pkg_map_new(const struct pkg_image *im, struct pkg_err *e)
{
	struct pkg_reader *const rd = pkg_reader_new(im);
	struct pkg_map *const m = calloc(1, sizeof *m);
	no(e, PKG_MEMORY, 0);
	if (!rd || !m || !(m->how = calloc(im->nblocks, 1)) || !(m->digest = calloc(im->nblocks, 32)) || !(m->cx = EVP_CIPHER_CTX_new()) ||
	    EVP_DecryptInit_ex(m->cx, EVP_aes_128_xts(), NULL, im->xts, NULL) != 1)
		goto fail;
	EVP_CIPHER_CTX_set_padding(m->cx, 0);
	m->im = im;
	if (im->ps5) {                  /* check 5's digests: every block has one, its bytes reversed (S 9) */
		if (!get(&im->src, im->digests, m->digest, (size_t)im->nblocks * 32, e))
			goto fail;
		for (uint32_t n = 0; n < im->nblocks; n++) {
			uint8_t *const d = m->digest + (size_t)n * 32;
			for (int i = 0; i < 16; i++) {
				const uint8_t t = d[i];
				d[i] = d[31 - i], d[31 - i] = t;
			}
			m->how[n] = HOW_META;
		}
		m->how[im->super] = HOW_CLEAR;
	} else {
		m->how[im->table] = HOW_META;
		memcpy(m->digest + (size_t)im->table * 32, im->table_digest, 32);
	}
	for (uint32_t i = 0; i < im->nent; i++) {
		struct node o;
		if (!open_node(im, i, &o, e))
			goto fail;
		/* its own indirect blocks too: they are read through slots 1 and 2, whose pointers are noted below */
		for (uint32_t k = 0; k < o.blocks; k++) {
			const uint8_t *const p = node_pointer(rd, &o, k, e);
			if (!p)
				goto fail;
			for (int s = 0; s < 3; s++) {
				const uint8_t *const want = s ? rd->slot[s].digest : p;
				const uint32_t n = s ? rd->slot[s].block : le32(p + 32);
				if (s && (k < 12 || n == NO_BLOCK || (s == 2 && k < 12 + PER_BLOCK)))
					continue;
				if (n >= im->nblocks || n == im->super) {
					no(e, PKG_BLOCK_NUMBER, n);
					goto fail;
				}
				uint8_t *const d = m->digest + (size_t)n * 32;
				if (m->how[n] != HOW_NONE && memcmp(d, want, 32)) {
					no(e, PKG_BLOCK_DIGEST, n);
					goto fail;
				}
				memcpy(d, want, 32);
				m->how[n] = s || o.meta ? HOW_META : HOW_DATA;
			}
		}
	}
	pkg_reader_free(rd);
	no(e, PKG_OK, 0);
	return m;
fail:
	pkg_reader_free(rd);
	pkg_map_free(m);
	return NULL;
}

bool pkg_map_has(const struct pkg_map *m, uint32_t n) { return n < m->im->nblocks && m->how[n] != HOW_NONE; }

bool pkg_map_block(struct pkg_map *m, uint32_t n, uint8_t *b, struct pkg_err *e)
{
	uint8_t d[32];
	no(e, PKG_OK, 0);
	if (n >= m->im->nblocks)
		return no(e, PKG_BLOCK_NUMBER, n);
	if (!pkg_map_has(m, n))
		return true;
	if ((m->im->encrypted && m->how[n] != HOW_CLEAR && !decrypt(m->im, m->cx, b, n, m->how[n] == HOW_META)) ||
	    !block_hash(m->im, b, PKG_BLOCK, d))
		return no(e, PKG_CRYPTO, n);
	return !memcmp(d, m->digest + (size_t)n * 32, 32) || CONTROL(PKG_C_NO_CHECK4) || no(e, m->im->ps5 ? PKG_IMAGE_DIGEST : PKG_BLOCK_DIGEST, n);
}

bool pkg_map_print(const struct pkg_map *m, uint8_t out[32])
{
	EVP_MD_CTX *const cx = EVP_MD_CTX_new();
	const bool ok = cx && EVP_DigestInit_ex(cx, EVP_sha256(), NULL) == 1 && EVP_DigestUpdate(cx, m->how, m->im->nblocks) == 1 &&
	                EVP_DigestUpdate(cx, m->digest, (size_t)m->im->nblocks * 32) == 1 && EVP_DigestFinal_ex(cx, out, NULL) == 1;
	EVP_MD_CTX_free(cx);
	return ok;
}

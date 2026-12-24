// SPDX-License-Identifier: MIT
/*
 * Project Ariel - a small JSON reader for the system's own use (not a PS5 library): the files a
 * title ships as JSON (sce_sys/trophy2/trophyNN.ucp's tropconf.json and tropmeta_*.json). RFC 8259
 * text into a tree of nodes; strings are decoded to UTF-8 (\uXXXX and surrogate pairs included);
 * numbers are kept as their text. Limit: 32 levels, Ariel's own (json_read.c); the number of values is
 * bounded by the text.
 */
#ifndef ARIEL_JSON_READ_H
#define ARIEL_JSON_READ_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum jr_type { JR_NULL, JR_FALSE, JR_TRUE, JR_NUMBER, JR_STRING, JR_ARRAY, JR_OBJECT };

struct jr_node {
	uint8_t type;
	uint32_t first;         /* an array's or object's first member (0: none) */
	uint32_t next;          /* the next member of the same parent (0: last) */
	uint32_t key, key_len;  /* an object member's name: offset in the text arena */
	uint32_t str, len;      /* a string's decoded bytes or a number's text: offset in the arena */
};

struct jr_doc {
	struct jr_node *node;   /* node[0] unused; the document is node 1 */
	uint32_t count, cap;
	char *arena;            /* the decoded strings, each NUL-terminated */
	size_t used, size;
};

/* 0 and a tree in d; -1 and a message (with the byte offset) in err */
int jr_parse(struct jr_doc *d, const char *text, size_t n, char *err, size_t errsz);
void jr_free(struct jr_doc *d);

/* an object's member by name, or 0 */
uint32_t jr_get(const struct jr_doc *d, uint32_t object, const char *name);
/* a member of a given type, or 0 */
uint32_t jr_get_type(const struct jr_doc *d, uint32_t object, const char *name, enum jr_type type);
static inline const char *jr_text(const struct jr_doc *d, uint32_t n) { return d->arena + d->node[n].str; }
/* a number or a string of decimal digits only, as an unsigned 64-bit value: 0 and *v; -1 */
int jr_unsigned(const struct jr_doc *d, uint32_t n, uint64_t *v);
static inline bool jr_true(const struct jr_doc *d, uint32_t n) { return n && d->node[n].type == JR_TRUE; }

#endif

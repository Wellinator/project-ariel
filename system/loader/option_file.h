/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the option file of one title (sdk/PROPOSAL-title-speed-options.md, "The model"):
 * system/title-options/<title id>.json read into plain structs, and the bytes its options write into
 * the title's modules in memory. No file, hash or title memory is touched here: the caller gives the
 * text, the modules' SHA-256 and their segments, and makes the writes (loader/option_load.c).
 * tools/title_options.py holds the same rules on the PC; tools/title_options_test.py compares the two.
 * (The user's choices are another file: shell/launcher/title_options.h.)
 *
 * What refuses what:
 * - the FILE is refused whole, by the first error found, for everything the file alone can show
 *   (every code before OPTF_LATE_MODULE); so an unknown key or operation refuses the file;
 * - ONE OPTION is left out, with none of its writes made, for what depends on the title's modules
 *   or on the other chosen options (OPTF_LATE_MODULE and the codes after it).
 *
 * Readings the proposal leaves open:
 * - the default writes nothing: its choice has "set": null; a range's default is one of its values;
 * - a range's value is of * value (/ 100 with "percent"), rounded to the nearest multiple of
 *   "multiple", a half up; without "multiple" an integer type rounds to a whole number and f32
 *   keeps the quotient; a product that is not 0 and rounds to 0 is refused (OPTF_VALUE_FIT);
 * - a number is decimal digits only, except an f32 of a "set", which takes any JSON number;
 * - ids are a-z, 0-9 and '-': one word of the user's file, and never its "flip_rate_cap";
 * - the text is ASCII; a name in another alphabet uses JSON's \u escapes;
 * - "modules" is one set of modules or a list of them: an entry of "versions" may be for several executables
 *   that take the same writes, so a write's module is in every set. No two sets of the file, of one entry or
 *   of two, may match the same modules ("game" does not tell them apart);
 * - "category" is the text its author groups the option under; their order is that of the file.
 *
 * "game": the versions of the title an entry, or one option of it, is for, compared by number with param.json's
 * contentVersion (NN.NNN.NNN: 01.006.000 is 1.6). The hash has to match as well; without "game" it decides alone.
 * - "1.12" one version, "1.13 - 2.0" both ends and all between, "1.2.x" and "1.x" every version that starts so;
 * - one to three numbers, a missing one is 0 EVERYWHERE, a range's end included: "2.0" is 02.000.000 and never
 *   2.0.1, so one text names one version wherever it stands ("1.13 - 2.0.999" takes all of 2.0);
 * - refused: bad text (OPTF_GAME), a range that does not go up (OPTF_GAME_RANGE), an empty list (OPTF_COUNT),
 *   two items with a version in common (OPTF_GAME_OVERLAP), an option's item not wholly inside its entry's
 *   list (OPTF_GAME_OUTSIDE).
 *
 * The versions of a title, the options of a version and the writes of an option have no limit of their own (the
 * author, 2026-12-27): the text bounds them, and every list is judged by sorting, not each against each.
 */
#ifndef ARIEL_LOADER_OPTION_FILE_H
#define ARIEL_LOADER_OPTION_FILE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "json_read.h"

#define OPTF_FORMAT        1u           /* the one format read; tools/title_options.py migrate raises files to it */

/* Ariel's own limits: more is refused by name, never cut.
 * The text: only a guard against a damaged file, which would be read whole into memory. 5000 options of 20
 * writes are about 7 MB; title I's file is 2 KB. */
#define OPTF_MAX_FILE      (16u << 20)  /* bytes */
/* each belongs to one field, or to the short list inside one item */
#define OPTF_MAX_MODULES   8u           /* of a version: each is a whole file to hash at the title's start */
#define OPTF_MAX_CHOICES   32u          /* of an option; at least 2: the player steps through them */
#define OPTF_MAX_VALUES    16u          /* of a choice's "set" */
#define OPTF_MAX_WAS       8u           /* old ids of one option or choice */
#define OPTF_MAX_BYTES     64u          /* of one write */
#define OPTF_MAX_ID        31u          /* characters */
#define OPTF_MAX_NAME      63u          /* bytes of UTF-8 */
#define OPTF_MAX_TEXT      1023u        /* "about", "notes" and any other text */
#define OPTF_MAX_PATH      127u         /* a module's path in the title */
#define OPTF_MAX_RANGE     100000u      /* a range's min, max and step */
#define OPTF_MAX_STEPS     256u         /* the values of a range */

enum optf_code {
	OPTF_OK,
	/* the file is refused */
	OPTF_MEMORY, OPTF_SIZE, OPTF_ASCII, OPTF_JSON, OPTF_DUPLICATE_KEY, OPTF_FORMAT_OTHER, OPTF_WRONG_TYPE,
	OPTF_UNKNOWN_KEY, OPTF_MISSING_KEY, OPTF_TEXT, OPTF_COUNT, OPTF_REVISION, OPTF_TITLE, OPTF_MODULE_PATH,
	OPTF_HASH, OPTF_VERSION_DUPLICATE, OPTF_ID, OPTF_DUPLICATE_ID, OPTF_KIND, OPTF_APPLIES,
	OPTF_CHOICES_OR_RANGE, OPTF_RANGE, OPTF_DEFAULT, OPTF_WRITE_FORM, OPTF_MODULE_UNKNOWN, OPTF_AT, OPTF_BYTES,
	OPTF_AS, OPTF_VALUE_FORM, OPTF_PRODUCT, OPTF_VALUE_MISSING, OPTF_VALUE_FIT, OPTF_OVERLAP, OPTF_LIVE_SIZE,
	OPTF_LIVE_ALIGN, OPTF_GAME, OPTF_GAME_RANGE, OPTF_GAME_OVERLAP, OPTF_GAME_OUTSIDE,
	/* one option is left out */
	OPTF_LATE_MODULE,       /* a write in a module the title loads later: only those loaded at start are changed */
	OPTF_RELOCATION,        /* a write on the 8 bytes of a relocation: the loader writes them after */
	OPTF_LOADER_TABLE,      /* a write on the dynamic, symbol, string or relocation tables, or the process parameters */
	OPTF_OUTSIDE_MODULE,    /* a write not wholly inside one file-backed segment */
	OPTF_LIVE_SEGMENT,      /* a live write not in a writable segment without code */
	OPTF_OPTIONS_OVERLAP,   /* two chosen options write one byte: both are left out */
	OPTF_PICK,              /* not a choice or a value of the option (a caller's error) */
	OPTF_GAME_VERSION,      /* the option, or its whole entry, is for other versions of the title (title_options_for) */
	/* the loader's own, for an option asked for (loader/option_load.c); no function of this file gives them */
	OPTF_NO_OPTION,         /* the title's file has no such option for this version */
	OPTF_IS_DEFAULT,        /* the value asked for is the default: nothing to change */
	OPTF_TWICE,             /* the option was asked for twice */
	OPTF_LIVE_LATER,        /* an option that applies "live": not built yet */
	OPTF_NOT_TESTED,        /* the title's modules are not those of any entry: a version nobody tested */
	OPTF_NO_FILE,           /* the title has no option file */
	OPTF_FILE_READ,         /* it has one that cannot be read */
	OPTF_TITLE_ID,          /* the title's folder gives no title id, or one that is not an id */
	OPTF_TOO_LATE,          /* its modules are already relocated or protected (an error of the loader's) */
	OPTF_CODES
};

struct optf_error {
	enum optf_code code;
	char where[256];        /* for the log: the place and the reason */
};

enum optf_as { OPTF_FIXED, OPTF_U8, OPTF_U16, OPTF_U32, OPTF_F32 };

struct optf_value {
	const char *name, *number;      /* the number as the file writes it */
};

struct optf_choice {
	const char *id, *name;
	const char *was[OPTF_MAX_WAS];
	unsigned nwas;
	bool writes;                    /* false: "set": null */
	struct optf_value *value;
	unsigned nvalues;
};

struct optf_write {
	const char *module;
	uint64_t at;                    /* the address in the module's image (p_vaddr's space) */
	unsigned len;
	enum optf_as as;                /* OPTF_FIXED: bytes; else the value's type */
	uint8_t bytes[OPTF_MAX_BYTES];
	const char *value;              /* a choice's value by name; NULL for a range's product: */
	uint32_t of, multiple;          /* multiple 0: not given */
	bool percent;
};

struct optf_game {
	uint32_t from, to;              /* both included; 1.2.3 is 1002003 */
};

struct optf_option {
	const char *id, *name, *about;
	const char *category;           /* NULL: none */
	struct optf_game *game;         /* sorted, apart; ngame 0: not given */
	unsigned ngame;
	const char *was[OPTF_MAX_WAS];
	unsigned nwas;
	bool picture;                   /* kind: false speed, true picture */
	bool live;                      /* applies: false start, true live */
	const char *tested_date, *tested_ariel;         /* NULL: no "tested" */
	bool range;                     /* min..max by step, else choice[] */
	uint32_t min, max, step;
	struct optf_choice *choice;
	unsigned nchoices;
	uint32_t def;                   /* the default pick */
	struct optf_write *write;
	unsigned nwrites;
};

struct optf_module {
	const char *name, *sha256;      /* 64 lower-case hexadecimal digits */
};

struct optf_id {
	const char *id;                 /* an id, or one it had before */
	unsigned of;                    /* whose: an index */
};

struct optf_set {                       /* one executable: every module of it has to match */
	struct optf_module *module;     /* by name */
	unsigned nmodules;
};

struct optf_version {
	struct optf_set *set;           /* a write's module is in each of them */
	unsigned nsets;
	struct optf_game *game;         /* as an option's */
	unsigned ngame;
	struct optf_option *option;
	unsigned noptions;
	struct optf_id *id;             /* every id of the options, sorted */
	unsigned nids;
};

struct optf_file {
	const char *title;
	uint32_t revision;
	struct optf_version *version;
	unsigned nversions;
	struct jr_doc doc;              /* holds every string above */
};

/* Reads one file's text. title: the id the file must be for, or NULL. 0; -1 and e, with f empty. */
int title_options_parse(struct optf_file *f, const char *text, size_t n, const char *title, struct optf_error *e);
void title_options_free(struct optf_file *f);
const char *title_options_error_name(enum optf_code c);
/* A title id as the console writes it: four letters A-Z, five digits. */
bool title_options_id_ok(const char *id);

/* have[]: the title's modules, each name once, in the order title_options_sort gives. */
void title_options_sort(struct optf_module *have, unsigned n);
const struct optf_module *title_options_module(const struct optf_module *have, unsigned n, const char *name);
/* The version with a set whose every module is in have[] with the same hash, or NULL. "game" is not looked at:
 * title_options_for. */
const struct optf_version *title_options_version(const struct optf_file *f, const struct optf_module *have, unsigned n);
#define OPTF_NO_GAME UINT32_MAX         /* no version, or not NN.NNN.NNN: no "game" takes it */
/* param.json's contentVersion as a number; NULL or bad text: OPTF_NO_GAME. A text with a NUL in it is bad text too:
 * the caller sees that (jr_node's len), not this function. */
uint32_t title_options_game(const char *content_version);
/* The same from param.json's text, read by the rule of libs/json_read.h: its top-level contentVersion. says: for the
 * log, what the title's version is, or why there is none. The file itself is the caller's to read, at most
 * ARIEL_PARAM_JSON_MAX - 1 bytes (title_id_rule.h). */
uint32_t title_options_param(const char *text, size_t n, char *says, size_t saysz);
/* "game" lets this version of the title have the entry and, unless NULL, its option o. */
bool title_options_for(const struct optf_version *v, const struct optf_option *o, uint32_t game);
/* The option with this id, or that had it before ("was"), or NULL. */
const struct optf_option *title_options_option(const struct optf_version *v, const char *id);
/* A stored choice (an id, now or before; a range's value in digits) as a pick: the choice's index or
 * the range's value. 0; -1 with the default in *pick when the option has no such choice. */
int title_options_pick(const struct optf_option *o, const char *stored, uint32_t *pick);

struct optf_range {                     /* the file-backed bytes of one PT_LOAD; or bytes closed to every option */
	const char *module;
	uint64_t at, size;              /* p_vaddr, p_filesz */
	bool write, exec;
	enum optf_code closed;          /* OPTF_OK: a segment; else why a write that meets these bytes is refused:
					 * OPTF_LATE_MODULE, OPTF_RELOCATION or OPTF_LOADER_TABLE, the first of them that applies */
};

struct optf_active {
	const struct optf_option *option;       /* of one version */
	uint32_t pick;
	struct optf_error refused;              /* out: OPTF_OK, or why the option was left out */
};

struct optf_patch {
	const char *module;
	uint64_t at;
	unsigned len;
	uint8_t bytes[OPTF_MAX_BYTES];
	unsigned active;                        /* which a[] it comes from */
};

/* The writes of the chosen options in *out (free() it; NULL for none), each option whole or left out.
 * The number of writes, or -1 (out of memory). An option at its default gives none. */
int title_options_writes(struct optf_active *a, unsigned n, const struct optf_range *r, unsigned nr,
			 struct optf_patch **out);

/* ---- what became of the options asked for ----
 *
 * The launcher makes a memory file (memfd) and the title's process inherits it, its number in ARIEL_OPTION_FD, as it
 * does the frame records' (ARIEL_PERF_FD). The runtime (loader/option_load.c) writes the answer once, before any code
 * of the title runs, and closes it. The text: one line "<id> <code>" for each option asked for, the id as it was asked
 * for, the code a number of enum optf_code (0: applied); then "# <lines> <OPTF_CODES>". That last line is what makes a
 * text whole, and tells a launcher and a runtime of different builds apart. A text that is not exactly so says nothing
 * of any option. */
#define ARIEL_OPTION_FD_ENV "ARIEL_OPTION_FD"
#define OPTF_ANSWER_NAME    "ariel-options"  /* memfd_create's name: the runtime takes no other file */
#define OPTF_ANSWER_LINE    (OPTF_MAX_ID + 16u) /* a line at most */

struct optf_answer {
	char id[OPTF_MAX_ID + 1];
	enum optf_code code;
};
/* The text of a[0..n), its length in *len; free() it. An id that is not one has no line (*lines: those written).
 * NULL: out of memory. */
char *title_options_answer_text(const struct optf_answer *a, unsigned n, unsigned *lines, size_t *len);
/* The text back in a[0..n). false, and a is not to be used: not whole, damaged, of another build, or not n lines. */
bool title_options_answer_read(const char *text, size_t len, struct optf_answer *a, unsigned n);

#endif

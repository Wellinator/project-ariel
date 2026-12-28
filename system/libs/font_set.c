// SPDX-License-Identifier: MIT
/*
 * Project Ariel - the ids of the system's font sets, and which characters a set holds
 * (research/libSceFont-spec.md, "The set ids"). An id is a set of flags: read from the 118 names
 * and ids in title I's executable, where the reading below gives every id from its name. Title G's
 * calls agree: its bold option adds 3 to an id, its italic one 0x100000.
 *
 * A JG2 set is another design of the Japanese type, in the place of its name where the others say STD. No source
 * says how it differs, and the design is what Noto replaces in every set, so it opens like the others.
 * Its ids always carry the JP04 flag (the JIS X 0213:2004 forms of the ideographs, which Noto's Japanese face has).
 *
 * A set is strict (sdk/PROPOSAL-font.md): a character of a script its name does not hold is not in it.
 * Which characters the console's own files hold inside a script is not known; here they are Noto's.
 */
#include "font.h"

enum {
	SET_WEIGHT = 0xf,               /* 3 light, 4 regular, 5 medium, 7 bold */
	SET_VIETNAMESE = 0x10, SET_W1G = 0x40 /* on every id */, SET_ARABIC = 0x80,
	SET_JP04 = 0x100, SET_JAPANESE = 0x400, SET_WIDER = 0x800, SET_THAI = 0x1000, SET_HANGUL = 0x2000, SET_CHINESE = 0x8000,
	SET_IDEOGRAPHS = SET_JAPANESE | SET_WIDER | SET_HANGUL | SET_CHINESE,
	SET_ITALIC = 0x100000, SET_TYPEWRITER = 0x200000, SET_JG2 = 0x2000000,
};

/* the ideograph flags the names hold: JP, JPUH, JPCJK; GB, GBUH, GBCJK (which has the Japanese flag
 * too, and the simplified Chinese forms) */
static int japanese(uint32_t cjk) { return cjk == 0x400 || cjk == 0x2400 || cjk == 0xa400; }
static int chinese(uint32_t cjk) { return cjk == 0x8000 || cjk == 0xa000 || cjk == 0xac00; }

const char *ariel_font_set(uint32_t id, struct font_set *set)
{
	uint32_t cjk = id & SET_IDEOGRAPHS, w = id & SET_WEIGHT;
	int jg2 = id >> 24 == 0x1a;
	if (id >> 28 == 1 && id & SET_TYPEWRITER)
		return "a typewriter set: no file for it";
	if (id >> 28 == 1 && id & SET_ITALIC)
		return "an italic set: no file for it";
	/* 0x1807 European, Vietnamese, Thai; 0x1808 led by Japanese; 0x180c led by simplified Chinese */
	uint32_t lead = (jg2 ? id - SET_JG2 : id) >> 16;
	if (!(lead == 0x1807 && (!cjk || japanese(cjk) || chinese(cjk))) && !(lead == 0x1808 && japanese(cjk)) &&
	    !(lead == 0x180c && chinese(cjk)))
		return "an unknown set";
	if (!(id & SET_W1G) || id & (0x20 | 0x200 | 0x4000) || !!(id & SET_JP04) != jg2)
		return "an unknown set";
	/* the combinations no name has */
	if (jg2 && ((cjk != SET_JAPANESE && cjk != (SET_JAPANESE | SET_HANGUL)) || (w != 3 && w != 7)))
		return "an unknown set";
	int thai = !!(id & SET_THAI), vi = !!(id & SET_VIETNAMESE), arabic = !!(id & SET_ARABIC);
	if ((thai && !vi) || (vi && cjk && cjk != SET_JAPANESE && !thai) || (vi && arabic && !(cjk & SET_HANGUL)))
		return "an unknown set";
	if (w != 3 && w != 4 && w != 5 && w != 7)
		return "an unknown weight";
	if (cjk && !jg2 && w != 4 && !(w == 7 && !(cjk & SET_CHINESE)))       /* of the names, only JG2 ones are light */
		return "an Asian set of a weight no name has";
	set->weight = jg2 && FONT_OPEN_MUTATION == 5 ? 1 : w == 7 ? 3 : (int)w - 3;
	set->jg2 = jg2;
	set->chinese = chinese(cjk);
	set->scripts = FONT_LATIN | (vi ? FONT_VIETNAMESE : 0) | (thai ? FONT_THAI : 0) |
		(arabic && FONT_OPEN_MUTATION != 1 ? FONT_ARABIC : 0) | (cjk ? FONT_HAN | FONT_SYMBOLS : 0) |
		(cjk & SET_JAPANESE ? FONT_KANA : 0) | (cjk & SET_HANGUL ? FONT_HANGUL : 0) | (cjk & SET_CHINESE ? FONT_BOPOMOFO : 0);
	return NULL;
}

/* Blocks of Unicode by script. `needs`: any one of these scripts in the set brings the block. */
static const struct { uint32_t first, last; uint16_t needs; uint8_t file; } k_blocks[] = {
	{ 0x01a0, 0x01a1, FONT_VIETNAMESE, FONT_FILE_LATIN },   /* the letters with a horn */
	{ 0x01af, 0x01b0, FONT_VIETNAMESE, FONT_FILE_LATIN },
	{ 0x0600, 0x06ff, FONT_ARABIC, FONT_FILE_ARABIC },
	{ 0x0750, 0x077f, FONT_ARABIC, FONT_FILE_ARABIC },
	{ 0x0870, 0x08ff, FONT_ARABIC, FONT_FILE_ARABIC },
	{ 0x0e00, 0x0e7f, FONT_THAI, FONT_FILE_THAI },
	{ 0x1100, 0x11ff, FONT_HANGUL, FONT_FILE_CJK },
	{ 0x1ea0, 0x1ef9, FONT_VIETNAMESE, FONT_FILE_LATIN },
	{ 0x2e80, 0x2fdf, FONT_HAN, FONT_FILE_CJK },            /* radicals */
	{ 0x2ff0, 0x303f, FONT_HAN | FONT_HANGUL, FONT_FILE_CJK },      /* punctuation */
	{ 0x3040, 0x30ff, FONT_KANA, FONT_FILE_CJK },
	{ 0x3100, 0x312f, FONT_BOPOMOFO, FONT_FILE_CJK },
	{ 0x3130, 0x318f, FONT_HANGUL, FONT_FILE_CJK },
	{ 0x3190, 0x319f, FONT_KANA, FONT_FILE_CJK },
	{ 0x31a0, 0x31bf, FONT_BOPOMOFO, FONT_FILE_CJK },
	{ 0x31c0, 0x31ef, FONT_HAN, FONT_FILE_CJK },
	{ 0x31f0, 0x31ff, FONT_KANA, FONT_FILE_CJK },
	{ 0x3200, 0x321e, FONT_HANGUL, FONT_FILE_CJK },
	{ 0x3220, 0x325f, FONT_HAN, FONT_FILE_CJK },
	{ 0x3260, 0x327f, FONT_HANGUL, FONT_FILE_CJK },
	{ 0x3280, 0x33ff, FONT_HAN, FONT_FILE_CJK },
	{ 0x3400, 0x4dbf, FONT_HAN, FONT_FILE_CJK },
	{ 0x4e00, 0x9fff, FONT_HAN, FONT_FILE_CJK },
	{ 0xa960, 0xa97f, FONT_HANGUL, FONT_FILE_CJK },
	{ 0xac00, 0xd7ff, FONT_HANGUL, FONT_FILE_CJK },
	{ 0xf900, 0xfaff, FONT_HAN, FONT_FILE_CJK },
	{ 0xfb50, 0xfdff, FONT_ARABIC, FONT_FILE_ARABIC },
	{ 0xfe10, 0xfe1f, FONT_HAN, FONT_FILE_CJK },
	{ 0xfe30, 0xfe6f, FONT_HAN, FONT_FILE_CJK },
	{ 0xfe70, 0xfefe, FONT_ARABIC, FONT_FILE_ARABIC },
	{ 0xff01, 0xff60, FONT_HAN | FONT_HANGUL, FONT_FILE_CJK },      /* full width */
	{ 0xff61, 0xff9f, FONT_KANA, FONT_FILE_CJK },
	{ 0xffa0, 0xffdc, FONT_HANGUL, FONT_FILE_CJK },
	{ 0xffe0, 0xffee, FONT_HAN | FONT_HANGUL, FONT_FILE_CJK },
	{ 0x10ec0, 0x10eff, FONT_ARABIC, FONT_FILE_ARABIC },
	{ 0x1f100, 0x1f2ff, FONT_HAN, FONT_FILE_CJK },
	{ 0x20000, 0x3ffff, FONT_HAN, FONT_FILE_CJK },
};

int ariel_font_set_file(uint32_t scripts, uint32_t code)
{
	for (unsigned i = 0; i < sizeof k_blocks / sizeof k_blocks[0] && k_blocks[i].first <= code; i++)
		if (code <= k_blocks[i].last)
			return k_blocks[i].needs & scripts ? k_blocks[i].file : -1;
	return FONT_FILE_LATIN;         /* and, in an Asian set, the symbols that file lacks: font_open.c */
}

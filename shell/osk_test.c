/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the on-screen keyboard's rules on the CPU (launcher/osk.h; DESIGN.md "On-screen
 * keyboard", shell/design/home.html "The on-screen keyboard (users U4)").
 *
 * One scripted session, the rule-level steps of the prototype's key test
 * (.impeccable/review/tests/kbtest.mjs, local) with the same inputs and expected text, caret,
 * focus, layer, Shift and strip, plus the rules that test reaches only through the page:
 *  1. A name (max 16, auto capital): open on q, empty; the first letter a capital by itself; delete
 *     before the caret; left / right wrap in the row; down from # through / and ! to Delete and
 *     Done (wide keys) and up back to Delete (the column kept); a tap types on release; a hold of 400 ms
 *     opens the strip (399 does not), types nothing, right chooses, the release types and closes;
 *     space; the cursor left / right; Capital once (one letter) / twice (locked) / again off; Close
 *     with the strip open closes only the strip; the accent layer for one letter (ý), then abc; Close
 *     ends, nothing kept; a fresh open; Done on empty and on a space alone refused ("A name needs
 *     one letter"); a name typed and accepted.
 *  2. The 16-character limit, refused with its message; Delete clears it.
 *  3. ÿ and ß have no Latin-1 capital: typed small where a capital is due.
 *  4. The review's findings: a held letter then Close leaves nothing pending (the hold does not
 *     fire, the release types nothing); the first letter a capital on the accent layer too (Ý).
 *  5. The strip on o (its six variants, the source key kept as the focus); left / right stop at its
 *     ends, up / down do nothing; Delete closes it; Space, cursor, Capital, Done do nothing while open.
 *  6. Signs only are no name; a move while the button is down drops the pending letter; the signs
 *     layer stays after a sign; the digits' row is the same in every layer; the accent layer's last
 *     key is empty; Accent toggles it, ABC and the signs' key end theirs; the left, right and Close
 *     keys act as their buttons; every row fills the 11 columns; up from the top row and down from the bottom row do nothing.
 *  7. A title's field (no auto capital, max 8, the text and the caret given at open): the text cut
 *     to the maximum, the caret clamped; small first letter; Done reported and ended with the text
 *     as typed (empty too); a press pending under Done types nothing later.
 *  8. UTF-16 units (sdk/PROPOSAL-ime-dialog-channel.md, 2A): a title's text with a BMP unit beyond
 *     Latin-1 (0x4E2D) and a surrogate pair (0xD83D 0xDE00); a letter typed, the caret moved, a
 *     Latin-1 character deleted, Done: the other units back unchanged; the cursor steps over the
 *     pair (2 units); Delete after it removes both; a caret given inside the pair goes after it, and so does one inside a pair a Delete joined; a lone surrogate is one character; units count
 *     against the maximum (a pair + 1 letter fill 3); the cut at open counts units.
 *
 * Controls (k->ctl), each must make the session fail: OSK_CTL_NO_LOCK (Shift not locking on the
 * second press), OSK_CTL_KEEP_PRESS (the pending press kept after Close), OSK_CTL_COL_LOST (a wide
 * key losing its column), OSK_CTL_ACC_STAYS (the accent layer kept after a letter),
 * OSK_CTL_NO_LIMIT (the maximum not enforced), OSK_CTL_NARROW (units beyond Latin-1 turned into '?'
 * at open, option 2B), OSK_CTL_SPLIT_PAIR (a pair moved over and deleted one unit at a time).
 *
 * Exit: 0 every check passes and every control fails, 1 otherwise.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "launcher/osk.h"

static unsigned ctl;
static bool verbose;
static int checks, failed;
static const char *first_fail;
static uint64_t t;
static struct osk k;

static void check(bool ok, const char *what)
{
	checks++;
	if (!ok) {
		failed++;
		if (!first_fail)
			first_fail = what;
		if (verbose)
			printf("FAIL %s\n", what);
	}
}

static enum osk_event act(enum osk_act a) { t += 50; return osk_act(&k, a, t); }
static void acts(enum osk_act a, int n) { while (n-- > 0) act(a); }
static void tap(void) { act(OSK_TYPE_PRESS); t += 100; osk_act(&k, OSK_TYPE_RELEASE, t); }
/* the bottom button held 600 ms (kbtest's hold): the strip opens on the way */
static void hold(void) { act(OSK_TYPE_PRESS); t += 600; osk_tick(&k, t); osk_act(&k, OSK_TYPE_RELEASE, t); }
/* a Latin-1 literal as UTF-16 units (the test's texts are written as bytes) */
static uint16_t ubuf[OSK_TEXT_MAX];
static const uint16_t *u16(const char *s)
{
	for (unsigned i = 0; s && s[i] && i < OSK_TEXT_MAX; i++)
		ubuf[i] = (uint8_t)s[i];
	return s ? ubuf : NULL;
}
static bool units_are(const uint16_t *u, unsigned n)
{
	if (k.len != n)
		return false;
	for (unsigned i = 0; i < n; i++)
		if (k.text[i] != u[i])
			return false;
	return true;
}
static bool text_is(const char *s) { return units_are(u16(s), (unsigned)strlen(s)); }
static uint8_t focus_id(void) { return osk_focused(&k)->id; }
static uint8_t shown(uint8_t id)   /* what the drawing shows on a letter key */
{
	const uint8_t ch = osk_layers[k.layer][id];
	return osk_caps(&k) ? osk_upper(ch) : ch;
}
static bool open_name(const char *s)
{
	const unsigned n = s ? (unsigned)strlen(s) : 0;
	return osk_open(&k, u16(s), n, n, 16, true, ctl);
}

static void session(void)
{
	uint16_t out[OSK_TEXT_MAX]; unsigned n = 0;

	/* 1. a name */
	check(open_name(NULL) && k.on && k.len == 0 && focus_id() == 11 && shown(11) == 'Q' && k.layer == OSK_LAYER_ABC &&
	      k.shift == 0 && k.msg == OSK_MSG_NONE, "1 open: empty, on q, Q shown");
	tap(); check(text_is("Q") && k.caret == 1 && shown(11) == 'q', "1 q typed as Q, a capital by itself first");
	act(OSK_RIGHT); tap(); check(text_is("Qw") && focus_id() == 12, "1 right, tap: w");
	act(OSK_DELETE); check(text_is("Q") && k.caret == 1, "1 delete before the caret");
	acts(OSK_LEFT, 2); check(focus_id() == 21, "1 left twice wraps to #");
	acts(OSK_DOWN, 3); check(focus_id() == OSK_KEY_DEL, "1 down three times from #: delete");
	act(OSK_DOWN); check(k.r == 5 && focus_id() == OSK_KEY_DONE, "1 down again: Done (the wide key)");
	act(OSK_UP); check(focus_id() == OSK_KEY_DEL, "1 up from Done: delete again (the column kept)");
	acts(OSK_UP, 2); acts(OSK_LEFT, 10); check(focus_id() == 22, "1 up x2, left x10: a (the last column kept)");
	act(OSK_TYPE_PRESS); check(text_is("Q") && k.pend == 'a', "1 a pressed: nothing typed yet");
	t += 100; osk_act(&k, OSK_TYPE_RELEASE, t); check(text_is("Qa") && !k.strip, "1 a tapped types a on release");
	act(OSK_TYPE_PRESS); const uint64_t t0 = t;
	check(!osk_tick(&k, t0 + 399) && !k.strip, "1 a held 399 ms: no strip yet");
	check(osk_tick(&k, t0 + 400) && k.strip && k.strip_of == 'a' && k.strip_i == 0 && text_is("Qa"),
	      "1 a held 400 ms: the strip of a's variants, a chosen first, nothing typed");
	t = t0 + 600; osk_act(&k, OSK_TYPE_RELEASE, t);
	check(k.strip && text_is("Qa") && k.r == 2 && k.c == 0, "1 the release of the hold types nothing; the source key kept");
	acts(OSK_RIGHT, 2); check(k.strip_i == 2 && k.r == 2 && k.c == 0, "1 right x2 in the strip: the third (a circumflex)");
	tap(); check(text_is("Qa\xE2") && !k.strip && focus_id() == 22, "1 a press then release types it and closes the strip");
	act(OSK_SPACE); check(text_is("Qa\xE2 ") && k.caret == 4, "1 space");
	acts(OSK_CURSOR_LEFT, 2); check(k.caret == 2, "1 cursor left twice");
	act(OSK_DELETE); check(text_is("Q\xE2 ") && k.caret == 1, "1 delete at the caret deletes the a");
	act(OSK_CURSOR_RIGHT); check(k.caret == 2, "1 cursor right");
	act(OSK_CAPITAL); check(k.shift == 1 && shown(22) == 'A', "1 Capital: once");
	tap(); check(text_is("Q\xE2" "A ") && k.shift == 0 && shown(22) == 'a', "1 A typed, the capital ends");
	acts(OSK_CAPITAL, 2); check(k.shift == 2, "1 Capital twice: locked");
	tap(); tap(); check(text_is("Q\xE2" "AAA ") && k.shift == 2, "1 two letters, both capitals, still locked");
	act(OSK_CAPITAL); check(k.shift == 0, "1 Capital again: off");
	hold(); check(k.strip, "1 held again: the strip");
	check(act(OSK_CLOSE) == OSK_EV_NONE && k.on && !k.strip && text_is("Q\xE2" "AAA "), "1 Close with the strip closes only the strip");
	acts(OSK_DOWN, 2); acts(OSK_RIGHT, 3); check(focus_id() == OSK_KEY_ACC, "1 down x2, right x3: the accent key");
	act(OSK_TYPE_PRESS); check(k.layer == OSK_LAYER_ACC && shown(11) == 0xE0, "1 the accent layer");
	act(OSK_UP); tap(); check(focus_id() == 39 && text_is("Q\xE2" "AAA\xFD ") && k.layer == OSK_LAYER_ABC,
	                          "1 up to the seventh key over it: y acute typed, then abc again");
	check(act(OSK_CLOSE) == OSK_EV_CLOSED && !k.on, "1 Close ends it");
	check(act(OSK_SPACE) == OSK_EV_NONE && k.len == 7, "1 a closed keyboard ignores actions");
	open_name(NULL); check(k.on && k.len == 0 && k.shift == 0 && k.layer == OSK_LAYER_ABC && focus_id() == 11, "1 a fresh keyboard");
	check(act(OSK_DONE) == OSK_EV_DONE && !osk_name_done(&k, out, &n) && k.on && k.msg == OSK_MSG_NO_LETTER,
	      "1 Done with no name: refused, A name needs one letter");
	act(OSK_SPACE); check(act(OSK_DONE) == OSK_EV_DONE && !osk_name_done(&k, out, &n) && k.on && k.msg == OSK_MSG_NO_LETTER,
	                      "1 a space alone is no name either");
	act(OSK_DELETE); act(OSK_DOWN); acts(OSK_LEFT, 3); tap();
	check(text_is("L") && act(OSK_DONE) == OSK_EV_DONE && osk_name_done(&k, out, &n) && !k.on && n == 1 && out[0] == 'L',
	      "1 L typed, Done: accepted, the keyboard ended");

	/* 2. the limit */
	open_name("abcdefghijklmnop"); check(k.len == 16 && k.caret == 16, "2 sixteen given");
	tap(); check(k.len == 16 && k.msg == OSK_MSG_LIMIT, "2 a 17th refused with the limit's message");
	act(OSK_DELETE); check(k.len == 15 && k.msg == OSK_MSG_NONE, "2 delete clears the message");

	/* 3. no Latin-1 capital */
	open_name("\xFF"); act(OSK_DELETE); acts(OSK_RIGHT, 5); act(OSK_CAPITAL); hold(); act(OSK_RIGHT); tap();
	check(text_is("\xFF") && !k.strip, "3 y diaeresis stays small (first letter, Capital on)");
	open_name(NULL); act(OSK_DOWN); act(OSK_RIGHT); hold(); check(k.strip && k.strip_of == 's', "3 s held: its strip");
	tap(); check(text_is("\xDF"), "3 sharp s stays small as the first letter");

	/* 4. the review */
	open_name(NULL); act(OSK_DOWN); act(OSK_TYPE_PRESS); const uint64_t t1 = t; t += 120;
	check(osk_act(&k, OSK_CLOSE, t) == OSK_EV_CLOSED && k.pend == 0 && !k.hold_armed && !k.held,
	      "4 a letter held, then Close: nothing pending");
	check(!osk_tick(&k, t1 + 600) && !k.strip, "4 the hold does not fire after Close");
	osk_act(&k, OSK_TYPE_RELEASE, t1 + 700); check(k.len == 0, "4 the release after Close types nothing");
	open_name(NULL); acts(OSK_DOWN, 3); acts(OSK_RIGHT, 3); act(OSK_TYPE_PRESS);
	check(k.layer == OSK_LAYER_ACC && shown(11) == 0xC0, "4 the first letter a capital on the accent layer too");
	act(OSK_UP); tap(); check(text_is("\xDD"), "4 ... and typed as one (Y acute)");

	/* 5. the strip on o */
	open_name(NULL); acts(OSK_RIGHT, 8); hold(); n = 0; osk_variants(k.strip_of, &n);
	check(k.strip && k.strip_of == 'o' && n == 6 && k.r == 1 && k.c == 8, "5 o held: six variants, the source key o");
	act(OSK_LEFT); check(k.strip_i == 0, "5 left stops at the strip's first");
	acts(OSK_RIGHT, 9); check(k.strip_i == 5, "5 right stops at its last");
	act(OSK_UP); act(OSK_DOWN); check(k.strip && k.strip_i == 5 && k.r == 1 && k.c == 8, "5 up / down do nothing");
	act(OSK_SPACE); act(OSK_CURSOR_LEFT); act(OSK_CAPITAL); act(OSK_ACCENT);
	check(act(OSK_DONE) == OSK_EV_NONE && k.len == 0 && k.shift == 0 && k.strip && k.layer == OSK_LAYER_ABC,
	      "5 space, cursor, Capital, Accent, Done do nothing");
	act(OSK_DELETE); check(!k.strip && k.len == 0 && k.on, "5 delete closes the strip, types nothing");

	/* 6. the rest */
	open_name("-."); check(act(OSK_DONE) == OSK_EV_DONE && !osk_name_done(&k, out, &n) && k.on, "6 signs only are no name");
	open_name(NULL); act(OSK_DOWN); act(OSK_TYPE_PRESS); act(OSK_RIGHT); t += 100; osk_act(&k, OSK_TYPE_RELEASE, t);
	check(k.len == 0 && focus_id() == 23 && !osk_tick(&k, t + 1000) && !k.strip, "6 a move while pressed drops the letter");
	acts(OSK_DOWN, 2); acts(OSK_RIGHT, 2); act(OSK_TYPE_PRESS);
	check(focus_id() == OSK_KEY_SYM && k.layer == OSK_LAYER_SYM, "6 the signs");
	acts(OSK_UP, 3); tap(); check(text_is("'") && k.layer == OSK_LAYER_SYM, "6 a sign typed, the signs' layer stays");
	act(OSK_UP); tap(); check(text_is("'5") && k.r == 0, "6 a digit from the top row, on the signs' layer too");
	act(OSK_UP); check(k.r == 0, "6 up from the top row does nothing");
	acts(OSK_DOWN, 3); acts(OSK_RIGHT, 6); act(OSK_ACCENT); tap();
	check(focus_id() == 43 && k.layer == OSK_LAYER_ACC && text_is("'5") && k.msg == OSK_MSG_NONE,
	      "6 Accent from the signs: the accents, their last key empty");
	act(OSK_ACCENT); check(k.layer == OSK_LAYER_ABC, "6 Accent again: abc");
	acts(OSK_DOWN, 2); check(focus_id() == OSK_KEY_DONE, "6 down x2 from the last key: Done");
	act(OSK_DOWN); check(focus_id() == OSK_KEY_DONE, "6 down from the bottom row does nothing");
	acts(OSK_RIGHT, 1); tap(); check(focus_id() == OSK_KEY_LEFT && k.caret == 1, "6 right wraps to the left key: the caret moves left");
	act(OSK_RIGHT); tap(); check(focus_id() == OSK_KEY_RIGHT && k.caret == 2, "6 the right key: the caret moves right");
	act(OSK_UP); act(OSK_ACCENT); tap(); check(focus_id() == OSK_KEY_ABC && k.layer == OSK_LAYER_ABC, "6 the ABC key ends the accents");
	tap(); check(k.layer == OSK_LAYER_ABC, "6 the ABC key on abc keeps it");
	act(OSK_RIGHT); tap(); tap(); check(focus_id() == OSK_KEY_SYM && k.layer == OSK_LAYER_ABC, "6 the signs' key twice: abc");
	act(OSK_DOWN); check(focus_id() == OSK_KEY_CLOSE && act(OSK_TYPE_PRESS) == OSK_EV_CLOSED && !k.on, "6 the Close key closes");
	{
		bool full = true, digits = true;
		for (unsigned r = 0; r < OSK_ROWS; r++) {
			unsigned x = 0;
			for (unsigned i = 0; i < osk_row_len[r]; i++) {
				full &= osk_rows[r][i].x0 == x;
				x += osk_rows[r][i].w;
			}
			full &= x == OSK_COLS;
		}
		for (unsigned i = 0; i < OSK_COLS; i++)
			digits &= osk_layers[0][i] == osk_layers[1][i] && osk_layers[0][i] == osk_layers[2][i];
		check(full, "6 every row fills the 11 columns, no gap");
		check(digits, "6 the digits' row is the same in every layer");
	}

	/* 7. a title's field */
	check(!osk_open(&k, NULL, 0, 0, 0, false, ctl) && !osk_open(&k, NULL, 0, 0, OSK_TEXT_MAX + 1, false, ctl),
	      "7 max out of 1 .. 2048 refused");
	osk_open(&k, u16("abcdefghij"), 10, 10, 8, false, ctl);
	check(text_is("abcdefgh") && k.caret == 8, "7 the text cut to the maximum, the caret clamped");
	osk_open(&k, u16("ab\r\ncd\nefgh"), 11, 11, 6, false, ctl);
	check(text_is("abcdef") && k.caret == 6, "7 line breaks dropped before the cut (H imeOpen)");
	osk_open(&k, NULL, 0, 0, 8, false, ctl); check(shown(11) == 'q', "7 a title's field starts small");
	tap(); check(text_is("q"), "7 q typed small");
	check(act(OSK_DONE) == OSK_EV_DONE && k.on, "7 Done reported, the caller ends it");
	osk_end(&k); check(!k.on && text_is("q"), "7 ended with the text as typed");
	osk_open(&k, u16("Hi"), 2, 1, 8, false, ctl); act(OSK_DOWN); act(OSK_TYPE_PRESS);
	check(act(OSK_DONE) == OSK_EV_DONE, "7 Done with a press pending");
	osk_end(&k); osk_act(&k, OSK_TYPE_RELEASE, t + 50);
	check(text_is("Hi") && k.pend == 0 && !osk_tick(&k, t + 1000), "7 the press Done ended types nothing later");

	/* 8. UTF-16 (sdk/PROPOSAL-ime-dialog-channel.md, 2A): units beyond Latin-1 kept, a pair one character */
	static const uint16_t wide[] = { 'a', 0x4E2D, 'b', 0xD83D, 0xDE00, 'c' };
	osk_open(&k, wide, 6, 6, 16, false, ctl);
	check(units_are(wide, 6) && k.caret == 6, "8 a BMP unit beyond Latin-1 and a pair kept at open");
	tap(); check(k.len == 7 && k.text[6] == 'q' && k.caret == 7, "8 q typed after them");
	acts(OSK_CURSOR_LEFT, 2); check(k.caret == 5, "8 cursor left twice: before c");
	act(OSK_CURSOR_LEFT); check(k.caret == 3, "8 cursor left over the pair: 2 units");
	act(OSK_CURSOR_RIGHT); check(k.caret == 5, "8 cursor right over the pair: 2 units");
	act(OSK_CURSOR_LEFT); act(OSK_DELETE);
	check(k.caret == 2 && k.len == 6, "8 delete before the pair: the b only");
	check(act(OSK_DONE) == OSK_EV_DONE, "8 Done reported");
	osk_end(&k);
	static const uint16_t back[] = { 'a', 0x4E2D, 0xD83D, 0xDE00, 'c', 'q' };
	check(!k.on && units_are(back, 6), "8 ended: the units beyond Latin-1 back unchanged");
	osk_open(&k, wide, 6, 5, 16, false, ctl); act(OSK_DELETE);
	static const uint16_t nopair[] = { 'a', 0x4E2D, 'b', 'c' };
	check(units_are(nopair, 4) && k.caret == 3, "8 delete after the pair removes both units");
	osk_open(&k, wide, 6, 4, 16, false, ctl);
	check(k.caret == 5, "8 a caret given inside the pair goes after it");
	act(OSK_DELETE); check(units_are(nopair, 4) && k.caret == 3, "8 Delete there removes the whole pair");
	static const uint16_t halves[] = { 'a', 0xD83D, 'x', 0xDE00, 'c' }, joined[] = { 'a', 0xD83D, 0xDE00, 'c' },
		gone[] = { 'a', 'c' };
	osk_open(&k, halves, 5, 3, 16, false, ctl); act(OSK_DELETE);
	check(units_are(joined, 4) && k.caret == 3, "8 two lone halves a Delete joined: the caret after the pair");
	act(OSK_DELETE); check(units_are(gone, 2) && k.caret == 1, "8 Delete then removes the joined pair whole");
	static const uint16_t lone[] = { 'a', 0xD800, 'b' }, lone_out[] = { 'a', 'b' };
	osk_open(&k, lone, 3, 2, 16, false, ctl); act(OSK_DELETE);
	check(units_are(lone_out, 2) && k.caret == 1, "8 a lone surrogate is one character");
	static const uint16_t full[] = { 0xD83D, 0xDE00, 'x' };
	osk_open(&k, full, 3, 3, 3, false, ctl); tap();
	check(units_are(full, 3) && k.msg == OSK_MSG_LIMIT, "8 units count against max: a pair + 1 letter fill 3");
	osk_open(&k, wide, 6, 6, 4, false, ctl);
	check(units_are(wide, 4) && k.caret == 4, "8 the cut counts units (H imeOpen slice: the pair cut in half)");
}

static bool run(unsigned c, bool v)
{
	ctl = c; verbose = v; checks = failed = 0; first_fail = NULL; t = 1000;
	session();
	return failed == 0;
}

int main(void)
{
	static const struct { unsigned ctl; const char *name; } controls[] = {
		{ OSK_CTL_NO_LOCK, "Shift not locking on the second press" },
		{ OSK_CTL_KEEP_PRESS, "the pending press kept after Close" },
		{ OSK_CTL_COL_LOST, "a wide key losing its column" },
		{ OSK_CTL_ACC_STAYS, "the accent layer kept after a letter" },
		{ OSK_CTL_NO_LIMIT, "the maximum not enforced" },
		{ OSK_CTL_NARROW, "units beyond Latin-1 narrowed to ? at open (2B)" },
		{ OSK_CTL_SPLIT_PAIR, "a surrogate pair moved and deleted by unit" },
	};
	int bad = 0;
	const bool ok = run(0, true);
	printf("osk_test: %d checks, %d failed\n", checks, failed);
	bad += !ok;
	for (size_t i = 0; i < sizeof controls / sizeof controls[0]; i++) {
		const bool seen = !run(controls[i].ctl, false);
		printf("control (%s): %s%s%s\n", controls[i].name, seen ? "seen, first at \"" : "NOT SEEN",
		       seen ? first_fail : "", seen ? "\"" : "");
		bad += !seen;
	}
	printf("%s\n", bad ? "osk_test: FAIL" : "osk_test: all pass, every control seen");
	return bad ? 1 : 0;
}

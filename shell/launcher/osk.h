/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher: the on-screen keyboard's rules (users U4). No drawing, no device,
 * no clock: the caller maps its pad and keyboard onto the abstract actions (enum osk_act), passes
 * a monotonic time in ms with each one, and draws from the state. shell/osk_test runs the rules on
 * the CPU against the prototype's key test (.impeccable/review/tests/kbtest.mjs, local).
 *
 * Sources: DESIGN.md "On-screen keyboard" (D) and the web prototype shell/design/home.html, "The
 * on-screen keyboard (users U4)" (H: KROWS, KLAYERS, KVAR, kCaps, kUp, kbdOpen, kbdEnd, kInsert,
 * kPress, kDelete, kDone, kbdAct, kbdMove; imeOpen for a title's field). Where the two differ the
 * prototype is followed (listed in shell/README.md, "osk_test").
 *
 * Two callers: the launcher's user name (max 16, the first letter a capital by itself, Done
 * checked with osk_name_done) and a title's libSceImeDialog field (max 1..OSK_TEXT_MAX, the
 * title's text at open with the caret at its end, no automatic capital: H kCaps, "a title's field
 * starts small"; Done ends with the text as typed, empty too: H kDone) or its libSceIme panel (the same rules). The text is UTF-16 code
 * units, copied as the caller gave it (sdk/PROPOSAL-ime-dialog-channel.md, 2A: libSceImeDialog's
 * text is UTF-16): a unit beyond Latin-1 at open stays in the text and goes back untouched; the
 * keys type Latin-1 only (the font atlas is Latin-1, D "Layers", "Variants"), and the drawing shows a
 * character beyond it as '?'. The maximum, the length and the caret count units.
 *
 * The rules:
 *   keys      6 rows on a grid of 11 columns, the PS5's (D "Keys", H KROWS): four of characters
 *             (1..0 @; q..p #; a..l " /; z..m - _ ? !), then Shift (2 wide), ABC (2), @#: (2), the
 *             accents (1), Space (2), Delete (2), then left (2), right (2), Close (3), Done (4). The
 *             44 character keys show the layer's character at their index (H KLAYERS: abc, the
 *             signs, the accents); the digits' row is the same in all three; the accent layer's last
 *             key is empty (H kChar: "").
 *   focus     starts on q (D "Focus"). Left / right wrap within the row; up / down keep the
 *             column, stopping at the top and bottom rows: the column is the one a horizontal
 *             move last landed on (the key's first column), so a wide key keeps the column it was
 *             entered from (D "Focus"; H kbdMove: col changes only on left / right).
 *   type      the bottom button on the focused key (H kbdAct "down" / "up"). A letter with
 *             variants (H KVAR) types on release; held 400 ms (H KHOLD) it opens the variant strip
 *             instead and types nothing. Every other key acts on the press (H: kPress at once).
 *             A move while the button is down drops the pending letter (H kbdMove).
 *   strip     the letter's variants (H KVAR), the first chosen, the source key kept as the focus
 *             (drawn marked, D "Layers", "Variants"). Left / right choose, stopping at the ends; up / down do
 *             nothing; a press then its release types the chosen one and closes the strip (H
 *             "up": on the release); Close or Delete closes it typing nothing; Space, the cursor,
 *             Capital, Accent and Done do nothing while it is open (H kbdAct).
 *   insert    at the caret, refused at the maximum with OSK_MSG_LIMIT (D "Limits", H kInsert);
 *             typed as a capital when Shift is on or, with auto_capital, the text is empty (D
 *             "Capitals", any layer); a capital only where Latin-1 has one (ÿ, ß and µ stay
 *             small: H kUp). Any insert (a space too) ends a one-letter Shift and the accent
 *             layer (H kInsert), and clears the message.
 *   characters a surrogate pair (a high unit 0xD800..0xDBFF followed by a low one 0xDC00..0xDFFF)
 *             is one character: the cursor steps over both units and Delete before the caret
 *             removes both; a lone surrogate is one character; the caret never rests inside a
 *             pair (given there at open, or two lone halves a Delete joined: it goes after the
 *             pair). Ariel's rule, no source (the
 *             prototype has no such text): Delete must never leave half a pair to write back into
 *             the title's buffer.
 *   Shift     the Shift key or the Capital action: off -> once -> locked -> off (D "Capitals").
 *   layers    ABC the letters; @#: the signs, the accent key or the Accent action (R3) the accents
 *             (each back to abc when given again; from one to the other directly). The accent
 *             layer lasts one insert.
 *   Delete    deletes the character before the caret (D "Buttons"), clears the message.
 *   cursor    cursor left / right, and the left / right keys, move the caret by one character,
 *             stopping at the ends (D: L1 / R1).
 *   Close     (the button or its key) ends the keyboard without saving (D "Buttons"); the caller keeps its own text.
 *   Done      reported to the caller (OSK_EV_DONE), which ends it: osk_end (a title's field) or
 *             osk_name_done (a name: trimmed, needs one letter, D "Limits", H kDone).
 *   Ending (Close, osk_end, osk_name_done) drops a pending press and the hold, so a press the
 *   keyboard closed under types nothing later (D "Layers", "Variants", H kbdEnd). A closed keyboard ignores
 *   every action.
 *   open      the text cut to the maximum in units (H imeOpen: slice(0, max), which counts UTF-16
 *             units, so a pair can be cut in half), the caret given (clamped to the text), focus
 *             on q, abc, Shift off, no strip, no message (H kbdOpen); a caret given inside a
 *             pair goes after it (Ariel's rule, see "characters").
 *
 * Not here (the caller's or no source): the drawing, labels, hints and blink; the button mapping
 * and key repeat (H lets Backspace repeat); sounds; which messages say what in words.
 *
 * Controls of osk_test only (k->ctl): OSK_CTL_NO_LOCK (Shift's second press turns it off),
 * OSK_CTL_KEEP_PRESS (ending keeps the pending press and the hold), OSK_CTL_COL_LOST (a vertical
 * move takes the landed key's column), OSK_CTL_ACC_STAYS (the accent layer kept after a letter),
 * OSK_CTL_NO_LIMIT (the maximum not enforced), OSK_CTL_NARROW (osk_open replaces each unit beyond
 * Latin-1 with '?': the proposal's option 2B), OSK_CTL_SPLIT_PAIR (Delete and the cursor move one
 * unit, a pair's halves taken apart).
 */
#ifndef ARIEL_LAUNCHER_OSK_H
#define ARIEL_LAUNCHER_OSK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

enum { OSK_TEXT_MAX = 2048, OSK_ROWS = 6, OSK_COLS = 11, OSK_LETTERS = 44, OSK_HOLD_MS = 400 };

/* The keys: 0 .. OSK_LETTERS - 1 are the letter keys (the layer's character at that index). */
enum osk_key_id { OSK_KEY_SHIFT = OSK_LETTERS, OSK_KEY_ABC, OSK_KEY_SYM, OSK_KEY_ACC, OSK_KEY_SPACE, OSK_KEY_DEL,
                  OSK_KEY_LEFT, OSK_KEY_RIGHT, OSK_KEY_CLOSE, OSK_KEY_DONE };
enum osk_layer { OSK_LAYER_ABC, OSK_LAYER_SYM, OSK_LAYER_ACC };
enum osk_act { OSK_UP, OSK_DOWN, OSK_LEFT, OSK_RIGHT, OSK_TYPE_PRESS, OSK_TYPE_RELEASE, OSK_DELETE, OSK_SPACE,
               OSK_CLOSE, OSK_DONE, OSK_CURSOR_LEFT, OSK_CURSOR_RIGHT, OSK_CAPITAL, OSK_ACCENT };
enum osk_event { OSK_EV_NONE, OSK_EV_DONE, OSK_EV_CLOSED };
enum osk_msg { OSK_MSG_NONE, OSK_MSG_LIMIT, OSK_MSG_NO_LETTER };
enum { OSK_CTL_NO_LOCK = 1u << 0, OSK_CTL_KEEP_PRESS = 1u << 1, OSK_CTL_COL_LOST = 1u << 2, OSK_CTL_ACC_STAYS = 1u << 3,
       OSK_CTL_NO_LIMIT = 1u << 4, OSK_CTL_NARROW = 1u << 5, OSK_CTL_SPLIT_PAIR = 1u << 6 };

struct osk_key { uint8_t id, w, x0; };     /* id: enum osk_key_id or a letter index; w, x0 in columns */

#define OSK_ROW_(a) { {(a),1,0}, {(a)+1,1,1}, {(a)+2,1,2}, {(a)+3,1,3}, {(a)+4,1,4}, {(a)+5,1,5}, {(a)+6,1,6}, \
                      {(a)+7,1,7}, {(a)+8,1,8}, {(a)+9,1,9}, {(a)+10,1,10} }
static const struct osk_key osk_rows[OSK_ROWS][OSK_COLS] = {
	OSK_ROW_(0), OSK_ROW_(11), OSK_ROW_(22), OSK_ROW_(33),
	{ {OSK_KEY_SHIFT,2,0}, {OSK_KEY_ABC,2,2}, {OSK_KEY_SYM,2,4}, {OSK_KEY_ACC,1,6}, {OSK_KEY_SPACE,2,7}, {OSK_KEY_DEL,2,9} },
	{ {OSK_KEY_LEFT,2,0}, {OSK_KEY_RIGHT,2,2}, {OSK_KEY_CLOSE,3,4}, {OSK_KEY_DONE,4,7} },
};
#undef OSK_ROW_
static const uint8_t osk_row_len[OSK_ROWS] = { 11, 11, 11, 11, 6, 4 };
enum { OSK_FIRST_ROW = 1 };             /* the row of q, where the focus starts */

/* H KLAYERS, Latin-1. abc is the PS5's (D "Keys"); the signs' order and the accents' are Ariel's. */
static const uint8_t osk_layers[3][OSK_LETTERS] = {
	{ '1','2','3','4','5','6','7','8','9','0','@', 'q','w','e','r','t','y','u','i','o','p','#',
	  'a','s','d','f','g','h','j','k','l','"','/', 'z','x','c','v','b','n','m','-','_','?','!' },
	{ '1','2','3','4','5','6','7','8','9','0','@', '!','?','.',',','\'','"',':',';','&','#','%',
	  '+','-','*','=','/','\\','|','_','~','^','`', '(',')','[',']','{','}','<','>','$',0xA3,0xA5 },
	{ '1','2','3','4','5','6','7','8','9','0','@', 0xE0,0xE1,0xE2,0xE3,0xE4,0xE5,0xE6,0xE7,0xE8,0xE9,0xEA,
	  0xEB,0xEC,0xED,0xEE,0xEF,0xF0,0xF1,0xF2,0xF3,0xF4,0xF5, 0xF6,0xF8,0xF9,0xFA,0xFB,0xFC,0xFD,0xFE,0xFF,0xDF,0 },
};

struct osk {
	bool on;
	bool auto_capital;              /* the first letter a capital by itself (a name; not a title's field) */
	uint16_t text[OSK_TEXT_MAX];    /* UTF-16 code units (the keys type Latin-1 only) */
	unsigned len, caret, max;
	unsigned r, c, col;             /* the focused key (row, index in the row); the kept column */
	enum osk_layer layer;
	unsigned shift;                 /* 0 off, 1 the next letter, 2 locked */
	bool strip;                     /* the variant strip open over the focused key (its source) */
	unsigned strip_i;               /* the chosen variant */
	uint8_t strip_of;               /* the letter whose variants it shows */
	bool held;                      /* the strip opened by this press: its release types nothing */
	uint8_t pend;                   /* the letter a press waits to type on release, 0 none */
	bool hold_armed;                /* the 400 ms hold running, due at hold_at */
	uint64_t hold_at;
	enum osk_msg msg;
	unsigned ctl;
};

/* H KVAR: a letter's variants (Latin-1), NULL when it has none. */
static inline const uint8_t *osk_variants(uint8_t ch, unsigned *n)
{
	static const uint8_t a[] = { 0xE0,0xE1,0xE2,0xE3,0xE4,0xE5,0xE6 }, c[] = { 0xE7 }, d[] = { 0xF0 },
		e[] = { 0xE8,0xE9,0xEA,0xEB }, i[] = { 0xEC,0xED,0xEE,0xEF }, nn[] = { 0xF1 },
		o[] = { 0xF2,0xF3,0xF4,0xF5,0xF6,0xF8 }, s[] = { 0xDF }, t[] = { 0xFE }, u[] = { 0xF9,0xFA,0xFB,0xFC },
		y[] = { 0xFD,0xFF };
	const uint8_t *v = NULL; unsigned k = 0;
#define OSK_V_(x) (v = x, k = sizeof x)
	switch (ch) {
	case 'a': OSK_V_(a); break; case 'c': OSK_V_(c); break; case 'd': OSK_V_(d); break;
	case 'e': OSK_V_(e); break; case 'i': OSK_V_(i); break; case 'n': OSK_V_(nn); break;
	case 'o': OSK_V_(o); break; case 's': OSK_V_(s); break; case 't': OSK_V_(t); break;
	case 'u': OSK_V_(u); break; case 'y': OSK_V_(y); break;
	default: break;
	}
#undef OSK_V_
	if (n)
		*n = k;
	return v;
}

/* H kUp: the capital where Latin-1 has one (ÿ's is U+0178, ß's "SS", µ's U+039C: they stay). */
static inline uint8_t osk_upper(uint8_t ch)
{
	if ((ch >= 'a' && ch <= 'z') || (ch >= 0xE0 && ch <= 0xFE && ch != 0xF7))
		return (uint8_t)(ch - 0x20);
	return ch;
}

/* JavaScript's \p{L} over Latin-1 (H kDone). A unit beyond Latin-1 is not one here (no table): a
 * name's text is the launcher's own, typed on these keys, so it does not arise. */
static inline bool osk_is_letter(uint16_t ch)
{
	if (ch > 0xFF)
		return false;
	return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || ch == 0xAA || ch == 0xB5 || ch == 0xBA ||
	       (ch >= 0xC0 && ch != 0xD7 && ch != 0xF7);
}

/* A surrogate pair's halves (UTF-16). */
static inline bool osk_is_high(uint16_t u) { return u >= 0xD800 && u <= 0xDBFF; }
static inline bool osk_is_low(uint16_t u) { return u >= 0xDC00 && u <= 0xDFFF; }

/* The units of the character starting at i (< len) and of the one ending at i (> 0): 2 for a
 * surrogate pair, 1 otherwise (a lone surrogate too). Ariel's rule, see "characters". */
static inline unsigned osk_units_at(const struct osk *k, unsigned i)
{
	return !(k->ctl & OSK_CTL_SPLIT_PAIR) && i + 1 < k->len && osk_is_high(k->text[i]) && osk_is_low(k->text[i + 1]) ? 2 : 1;
}
static inline unsigned osk_units_before(const struct osk *k, unsigned i)
{
	return !(k->ctl & OSK_CTL_SPLIT_PAIR) && i >= 2 && osk_is_low(k->text[i - 1]) && osk_is_high(k->text[i - 2]) ? 2 : 1;
}

/* The caret never rests between a pair's halves: inside one, it goes after it ("characters"). */
static inline void osk_caret_out_of_pair(struct osk *k)
{
	if (!(k->ctl & OSK_CTL_SPLIT_PAIR) && k->caret > 0 && k->caret < k->len && k->caret < OSK_TEXT_MAX &&
	    osk_is_high(k->text[k->caret - 1]) && osk_is_low(k->text[k->caret]))
		k->caret++;
}

/* H kCaps: what the letters show and type as now. */
static inline bool osk_caps(const struct osk *k)
{
	return k->shift > 0 || (k->len == 0 && k->auto_capital);
}

static inline const struct osk_key *osk_focused(const struct osk *k)
{
	return &osk_rows[k->r][k->c];
}

/* The character a key types on the current layer (lower case), 0 for the function keys and the
 * accent layer's empty last key; the drawing shows osk_caps() ? osk_upper(ch) : ch (H renderKbd). */
static inline uint8_t osk_key_char(const struct osk *k, const struct osk_key *key)
{
	return key->id < OSK_LETTERS ? osk_layers[k->layer][key->id] : 0;
}

/* Open with the caller's text (UTF-16 units, cut to max units) and caret (in units); max 1 ..
 * OSK_TEXT_MAX. false: max out of range. */
static inline bool osk_open(struct osk *k, const uint16_t *text, unsigned len, unsigned caret, unsigned max,
                            bool auto_capital, unsigned ctl)
{
	if (max < 1 || max > OSK_TEXT_MAX)
		return false;
	memset(k, 0, sizeof *k);
	k->on = true;
	k->auto_capital = auto_capital;
	k->max = max;
	k->ctl = ctl;
	/* line breaks dropped before the cut (H imeOpen: replace(/[\r\n]/g, "") then slice(0, max)) */
	k->len = 0;
	for (unsigned i = 0; text && i < len && k->len < max; i++)
		if (text[i] != '\r' && text[i] != '\n')
			k->text[k->len++] = (k->ctl & OSK_CTL_NARROW) && text[i] > 0xFF ? (uint16_t)'?' : text[i];
	k->caret = caret < k->len ? caret : k->len;
	osk_caret_out_of_pair(k);       /* a caret given inside a pair goes after it ("characters") */
	k->layer = OSK_LAYER_ABC;
	k->r = OSK_FIRST_ROW;
	return true;
}

/* Ends the keyboard; a pending press and the hold are dropped (H kbdEnd). */
static inline void osk_end(struct osk *k)
{
	k->on = false;
	k->strip = false;
	if (k->ctl & OSK_CTL_KEEP_PRESS)
		return;
	k->held = false;
	k->pend = 0;
	k->hold_armed = false;
}

/* The keys type Latin-1 only: ch is stored as one unit. */
static inline void osk_insert(struct osk *k, uint8_t ch)
{
	if (k->len >= k->max && !((k->ctl & OSK_CTL_NO_LIMIT) && k->len < OSK_TEXT_MAX)) {
		k->msg = OSK_MSG_LIMIT;
		return;
	}
	if (osk_caps(k))
		ch = osk_upper(ch);
	memmove(k->text + k->caret + 1, k->text + k->caret, (k->len - k->caret) * sizeof k->text[0]);
	k->text[k->caret++] = ch;
	k->len++;
	k->msg = OSK_MSG_NONE;
	if (k->shift == 1)
		k->shift = 0;
	if (k->layer == OSK_LAYER_ACC && !(k->ctl & OSK_CTL_ACC_STAYS))
		k->layer = OSK_LAYER_ABC;
}

static inline void osk_delete(struct osk *k)
{
	if (k->caret > 0) {
		const unsigned n = osk_units_before(k, k->caret);
		memmove(k->text + k->caret - n, k->text + k->caret, (k->len - k->caret) * sizeof k->text[0]);
		k->caret -= n;
		k->len -= n;
		osk_caret_out_of_pair(k);   /* two lone halves the delete joined: after the pair */
	}
	k->msg = OSK_MSG_NONE;
}

/* A layer's key: that layer, or back to abc when it is the one in use. */
static inline void osk_to_layer(struct osk *k, enum osk_layer l)
{
	k->layer = k->layer == l ? OSK_LAYER_ABC : l;
}

static inline void osk_cursor(struct osk *k, bool right)
{
	if (right && k->caret < k->len)
		k->caret += osk_units_at(k, k->caret);
	else if (!right && k->caret > 0)
		k->caret -= osk_units_before(k, k->caret);
}

static inline void osk_shift(struct osk *k)
{
	k->shift = (k->ctl & OSK_CTL_NO_LOCK) ? (k->shift ? 0 : 1) : (k->shift + 1) % 3;
}

/* The time passes: the 400 ms hold opens the strip. true when it opened (redraw). */
static inline bool osk_tick(struct osk *k, uint64_t now_ms)
{
	if (!k->on || !k->hold_armed || now_ms < k->hold_at)
		return false;
	k->hold_armed = false;
	k->held = true;
	k->strip = true;
	k->strip_i = 0;
	k->strip_of = k->pend;
	return true;
}

static inline void osk_move(struct osk *k, int dx, int dy)
{
	if (k->strip) {
		unsigned n; osk_variants(k->strip_of, &n);
		if (dx < 0 && k->strip_i > 0)
			k->strip_i--;
		else if (dx > 0 && k->strip_i + 1 < n)
			k->strip_i++;
		return;
	}
	k->hold_armed = false;
	k->pend = 0;
	if (dx) {
		const unsigned n = osk_row_len[k->r];
		k->c = (k->c + n + (dx > 0 ? 1 : n - 1)) % n;
		k->col = osk_rows[k->r][k->c].x0;
	} else if (dy) {
		const int r = (int)k->r + dy;
		if (r < 0 || r >= OSK_ROWS)
			return;
		k->r = (unsigned)r;
		k->c = 0;
		for (unsigned i = 0; i < osk_row_len[r]; i++)
			if (k->col >= osk_rows[r][i].x0 && k->col < (unsigned)osk_rows[r][i].x0 + osk_rows[r][i].w)
				k->c = i;
		if (k->ctl & OSK_CTL_COL_LOST)
			k->col = osk_rows[r][k->c].x0;
	}
}

/* One action at now_ms (monotonic). OSK_EV_DONE: the caller ends it (osk_end / osk_name_done);
 * OSK_EV_CLOSED: it has ended, nothing saved. */
static inline enum osk_event osk_act(struct osk *k, enum osk_act a, uint64_t now_ms)
{
	if (!k->on)
		return OSK_EV_NONE;
	osk_tick(k, now_ms);
	switch (a) {
	case OSK_UP: osk_move(k, 0, -1); return OSK_EV_NONE;
	case OSK_DOWN: osk_move(k, 0, 1); return OSK_EV_NONE;
	case OSK_LEFT: osk_move(k, -1, 0); return OSK_EV_NONE;
	case OSK_RIGHT: osk_move(k, 1, 0); return OSK_EV_NONE;
	case OSK_TYPE_PRESS: {
		if (k->strip)
			return OSK_EV_NONE;
		k->held = false;
		k->pend = 0;
		const struct osk_key *key = osk_focused(k);
		const uint8_t ch = osk_key_char(k, key);
		if (ch && osk_variants(ch, NULL)) {     /* types on release, or opens the strip when held */
			k->pend = ch;
			k->hold_armed = true;
			k->hold_at = now_ms + OSK_HOLD_MS;
			return OSK_EV_NONE;
		}
		if (ch)
			osk_insert(k, ch);
		else if (key->id == OSK_KEY_DEL)
			osk_delete(k);
		else if (key->id == OSK_KEY_SPACE)
			osk_insert(k, ' ');
		else if (key->id == OSK_KEY_SHIFT)
			osk_shift(k);
		else if (key->id == OSK_KEY_ABC)
			k->layer = OSK_LAYER_ABC;
		else if (key->id == OSK_KEY_SYM || key->id == OSK_KEY_ACC)
			osk_to_layer(k, key->id == OSK_KEY_SYM ? OSK_LAYER_SYM : OSK_LAYER_ACC);
		else if (key->id == OSK_KEY_LEFT || key->id == OSK_KEY_RIGHT)
			osk_cursor(k, key->id == OSK_KEY_RIGHT);
		else if (key->id == OSK_KEY_CLOSE) {
			osk_end(k);
			return OSK_EV_CLOSED;
		}
		else if (key->id == OSK_KEY_DONE)
			return OSK_EV_DONE;
		return OSK_EV_NONE;
	}
	case OSK_TYPE_RELEASE: {
		k->hold_armed = false;
		if (k->strip && !k->held) {
			const uint8_t *v = osk_variants(k->strip_of, NULL);
			if (v)
				osk_insert(k, v[k->strip_i]);
			k->strip = false;
		} else if (!k->strip && !k->held && k->pend) {
			osk_insert(k, k->pend);      /* only the press that waited: a layer may have changed since */
		}
		k->held = false;
		k->pend = 0;
		return OSK_EV_NONE;
	}
	case OSK_CLOSE:
		if (k->strip) {
			k->strip = false;
			return OSK_EV_NONE;
		}
		osk_end(k);
		return OSK_EV_CLOSED;
	case OSK_DELETE:
		if (k->strip)
			k->strip = false;
		else
			osk_delete(k);
		return OSK_EV_NONE;
	default:
		break;
	}
	if (k->strip)
		return OSK_EV_NONE;
	switch (a) {
	case OSK_SPACE: osk_insert(k, ' '); break;
	case OSK_CURSOR_LEFT: osk_cursor(k, false); break;
	case OSK_CURSOR_RIGHT: osk_cursor(k, true); break;
	case OSK_ACCENT: osk_to_layer(k, OSK_LAYER_ACC); break;
	case OSK_CAPITAL: osk_shift(k); break;
	case OSK_DONE: return OSK_EV_DONE;
	default: break;
	}
	return OSK_EV_NONE;
}

/* JavaScript's String.prototype.trim over Latin-1: tab, LF, VT, FF, CR, space, no-break space. A
 * unit beyond Latin-1 is not one here (no table; a name's text is the launcher's own, Latin-1). */
static inline bool osk_is_space(uint16_t ch)
{
	return ch == ' ' || (ch >= 0x09 && ch <= 0x0D) || ch == 0xA0;
}

/* Done for a name (H kDone): the text trimmed must hold one letter; then the keyboard ends and
 * the trimmed name is copied to out (at least OSK_TEXT_MAX units) with *n its length in units, true.
 * Otherwise OSK_MSG_NO_LETTER ("A name needs one letter"), the keyboard stays, false. */
static inline bool osk_name_done(struct osk *k, uint16_t *out, unsigned *n)
{
	unsigned a = 0, b = k->len;
	while (a < b && osk_is_space(k->text[a]))
		a++;
	while (b > a && osk_is_space(k->text[b - 1]))
		b--;
	bool letter = false;
	for (unsigned i = a; i < b; i++)
		letter |= osk_is_letter(k->text[i]);
	if (!letter) {
		k->msg = OSK_MSG_NO_LETTER;
		return false;
	}
	if (out)
		memcpy(out, k->text + a, (b - a) * sizeof k->text[0]);
	if (n)
		*n = b - a;
	osk_end(k);
	return true;
}

#endif

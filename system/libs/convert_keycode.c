// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceConvertKeycode (research/clean-room/final-sweep.md 3.1 and its "Decided" note;
 * research/clean-room/lot4.md 4):
 * sceConvertKeycodeGetVirtualKeycode (title E's executable), a USB keyboard's key code (HID usage,
 * page 0x07) to a virtual-key code for one IME keyboard type (1-39);
 * sceConvertKeycodeGetCharacter and sceConvertKeycodeGetImeKeyboardType (title F's), the character a
 * key types and the user's keyboard type.
 *
 * Provenance. The error codes, the order of the checks, the state word's bits and what the locks and
 * the keypad do are rank 6 (docs/PS5-ALIGNMENT.md: one emulator alone); which types a title has is
 * rank 4 (lot4.md 4). Type 4 answers convert_keycode_base.h (BSD-3-Clause, Chromium's US English
 * layout). Nothing was measured on a console.
 *
 * What stops by name, because no source gives the answer:
 * - every type but 4: a type is a number here, and its layout has no source yet;
 * - GetVirtualKeycode: a key code the table has no row for. Both sides name Windows virtual keys by
 *   USB usage, so every row is answered, on a US 104-key keyboard or not (docs/DECISIONS.md,
 *   2026-12-22);
 * - GetCharacter: a key code outside the US 104-key keyboard, the keys that type a control code, and
 *   AltGr.
 * Title E reaches GetVirtualKeycode only through IME keyboard events, which Ariel does not deliver
 * (system/libs/ime.c), so a stop costs nothing in a normal run.
 *
 * The SDK version compared: the PS5 field PT_SCE_PROCPARAM +0x14 for a PS5 title, the PS4 field
 * +0x10 for a PS4 title (Ariel's choice); 0 when the executable has none.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "process.h"
#include "convert_keycode_base.h"

#define CK_ERROR_INVALID_ADDRESS        ((int)0x80BC0031u)     /* rank 6 */
#define CK_ERROR_INVALID_KEYBOARD_TYPE  ((int)0x80BC001Du)     /* rank 6; lot4.md 4 */
#define CK_TYPES 39
#define CK_NO_KEY 255
#define CK_US 4

/* The keyboard type 4's characters are good for: the US 104-key keyboard, as usages of the Keyboard/Keypad
 * Page (USB-IF, HID Usage Tables 1.5, page 0x07; Chromium's dom_code_data.inc, at the table's commit,
 * gives the same numbers). 46 + 49 + 1 + 8 keys. Between them lie the two keys the page calls "Non-US"
 * (0x32, 0x64); past 0x65 (Application) come Power, Keypad =, F13 and the rest. */
static const struct { uint8_t first, last; } ck_us104[] = {
	{ 0x04, 0x31 },         /* "a and A" ... backslash and | */
	{ 0x33, 0x63 },         /* "; and :" ... "Keypad . and Delete" */
	{ 0x65, 0x65 },         /* Application */
	{ 0xE0, 0xE7 },         /* LeftControl ... Right GUI */
};

static int ck_on_us104(unsigned key)
{
	for (size_t i = 0; i < sizeof ck_us104 / sizeof ck_us104[0]; i++)
		if (key >= ck_us104[i].first && key <= ck_us104[i].last)
			return 1;
	return 0;
}

/* the keys of the 104 whose ASCII meaning is a control code (the same page's names) */
static int ck_types_control_code(unsigned key)
{
	switch (key) {
	case 0x28:      /* Return (ENTER) */
	case 0x29:      /* ESCAPE */
	case 0x2A:      /* DELETE (Backspace) */
	case 0x2B:      /* Tab */
	case 0x4C:      /* Delete Forward */
	case 0x58:      /* Keypad ENTER */
		return 1;
	default:
		return 0;
	}
}

static void ck_stop_type(const char *fn, uint32_t type)
{
	char why[160];
	snprintf(why, sizeof why, "%s: keyboard type %u: no source for its layout yet", fn, type);
	ariel_stop(why);
}

static void ck_stop_key(const char *fn, unsigned key, const char *missing)
{
	char why[200];
	snprintf(why, sizeof why, "%s: key code 0x%02x %s", fn, key, missing);
	ariel_stop(why);
}

/* a PS4 title: its title id starts with "CUSA" (rank 6) */
static int ps4_title(void)
{
	const char *id = ariel_title_id();
	return id && strncmp(id, "CUSA", 4) == 0;
}

static uint32_t sdk_version(int ps4)
{
	uint32_t v = 0;
	if (g_ariel.procparam)
		memcpy(&v, (const uint8_t *)g_ariel.procparam + (ps4 ? 0x10 : 0x14), 4);
	return v;
}

/* The keyboard types a title has, by what it is and the SDK it was built with. From running
 * firmware 13.42's module off the console, natively (research/clean-room/lot4.md 4). Each row: the types after
 * the row before it up to `last`, from the SDK version given on; 0 is every title, also one with no version. */
#define CK_NEVER UINT32_MAX
static const struct { uint32_t last, ps5_sdk, ps4_sdk; } ck_since[] = {
	{ 30, 0,          0 },
	{ 37, 0,          0x05000000 },
	{ 38, 0x06000000, 0x10000000 },
	{ 39, 0x08000000, CK_NEVER },
};

static int ck_type_offered(uint32_t type, int ps4, uint32_t sdk)
{
	size_t row = 0;
	while (type > ck_since[row].last)       /* type <= CK_TYPES, the last row's: checked by the callers */
		row++;
	uint32_t first = ps4 ? ck_since[row].ps4_sdk : ck_since[row].ps5_sdk;
	return first != CK_NEVER && sdk >= first;
}

int sceConvertKeycodeGetVirtualKeycode(uint16_t keycode, uint32_t type, uint16_t *vk)
{
	ARIEL_CALL("%#x, %u, %p", keycode, type, (void *)vk);
	if (!vk)
		return CK_ERROR_INVALID_ADDRESS;
	if (type == 0 || type > CK_TYPES)
		return CK_ERROR_INVALID_KEYBOARD_TYPE;
	int ps4 = ps4_title();
	uint32_t sdk = sdk_version(ps4);
	if (!ck_type_offered(type, ps4, sdk))
		return CK_ERROR_INVALID_KEYBOARD_TYPE;
	if ((size_t)keycode >= sizeof ck_base) {        /* past the table: 255 on every layout */
		*vk = CK_NO_KEY;
		return 0;
	}
	if (type != CK_US) {
		ck_stop_type(__func__, type);
		return CK_ERROR_INVALID_KEYBOARD_TYPE;  /* not reached */
	}
	if (!ck_base[keycode]) {
		ck_stop_key(__func__, keycode, "has no virtual key in the US table: no source for its value");
		return CK_ERROR_INVALID_KEYBOARD_TYPE;  /* not reached */
	}
	/* Types 2, 3 and 12 have Y and Z exchanged here for a PS5 title's SDK below 0x04000000 or a PS4
	 * title's below 0x09000000 (the 13.42 module, rank 4). They stop above, so there is no code for
	 * it: whoever sources one of those layouts adds it. */
	*vk = ck_base[keycode];
	return 0;
}

/* the state word's bits that type 4 reads (rank 6): the HID modifier byte << 8, the LED byte << 16 */
#define CK_SHIFT     0x2200u    /* left or right Shift */
#define CK_ALTGR     0x4000u    /* right Alt, the AltGr layer */
#define CK_NUM_LOCK  0x10000u
#define CK_CAPS_LOCK 0x20000u

/* type 4's character from the Chromium US table (convert_keycode_base.h ck_chars) */
static uint16_t ck_us_character(unsigned key, uint32_t state)
{
	int shifted = (state & CK_SHIFT) != 0;
	/* Keypad 1-9, 0 and decimal (HID Usage Tables: "Keypad 1 and End" ... "Keypad . and Delete"):
	 * a character only with num lock on, the same with or without shift (rank 6) */
	if (key >= 0x59 && key <= 0x63)
		return (state & CK_NUM_LOCK) ? ck_chars[key][0] : 0;
	uint16_t c = ck_chars[key][shifted];
	/* caps lock takes the other column only for a letter (Chromium keyboard_code_conversion.cc
	 * :57-60, DomCodeToUsLayoutDomKey) */
	if ((state & CK_CAPS_LOCK) && ck_chars[key][0] >= 'a' && ck_chars[key][0] <= 'z')
		c = ck_chars[key][!shifted];
	return c;
}

/* The order of the checks: rank 6; which types a title has: research/clean-room/lot4.md 4. */
int sceConvertKeycodeGetCharacter(uint16_t keycode, uint32_t state, uint32_t type, uint16_t *character)
{
	ARIEL_CALL("%#x, %#x, %u, %p", keycode, state, type, (void *)character);
	if (!character)
		return CK_ERROR_INVALID_ADDRESS;
	if (type == 0 || type > CK_TYPES)
		return CK_ERROR_INVALID_KEYBOARD_TYPE;
	int ps4 = ps4_title();
	if (!ck_type_offered(type, ps4, sdk_version(ps4)))
		return CK_ERROR_INVALID_KEYBOARD_TYPE;
	/* Num Lock and the eight modifiers type nothing on every layout; so does a key code past the
	 * tables (rank 6) */
	if (keycode == 0x53 || (keycode >= 0xe0 && keycode <= 0xe7) || keycode >= 256) {
		*character = 0;
		return 0;
	}
	if (type != CK_US) {
		ck_stop_type(__func__, type);
		return CK_ERROR_INVALID_KEYBOARD_TYPE;  /* not reached */
	}
	if (state & CK_ALTGR) {
		char why[200];
		snprintf(why, sizeof why, "sceConvertKeycodeGetCharacter: keyboard type %u, AltGr (state %#x): no "
			 "source for the layout's AltGr layer yet", type, state);
		ariel_stop(why);
		return CK_ERROR_INVALID_KEYBOARD_TYPE;  /* not reached */
	}
	if (!ck_on_us104(keycode)) {
		ck_stop_key(__func__, keycode, "is not on the US 104-key keyboard: no source for its value");
		return CK_ERROR_INVALID_KEYBOARD_TYPE;  /* not reached */
	}
	if (ck_types_control_code(keycode)) {
		ck_stop_key(__func__, keycode, "types a control code: no source for what the console returns");
		return CK_ERROR_INVALID_KEYBOARD_TYPE;  /* not reached */
	}
	*character = ck_us_character(keycode, state);
	return 0;
}

/* Ariel has one user, set to the system language English (US) (user_service.c, system_service.c): its
 * keyboard is type 4, the type the titles themselves pass and the only table Ariel has. The null check: rank 6. */
int sceConvertKeycodeGetImeKeyboardType(int32_t user, uint32_t *type)
{
	ARIEL_CALL("%#x, %p", (unsigned)user, (void *)type);
	if (!type)
		return CK_ERROR_INVALID_ADDRESS;
	if (user != ARIEL_INITIAL_USER) {
		char why[200];
		snprintf(why, sizeof why, "sceConvertKeycodeGetImeKeyboardType: user %#x is not Ariel's user: the "
			 "error code has no source",
			 (unsigned)user);
		ariel_stop(why);
		return CK_ERROR_INVALID_ADDRESS;        /* not reached */
	}
	*type = CK_US;
	return 0;
}

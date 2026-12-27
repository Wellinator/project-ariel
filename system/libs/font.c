// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceFont: title F imports two functions, sceFontCharacterGetBidiLevel and
 * sceFontCloseFont. Ariel has no font engine; the first reads the bidi level the title stored in
 * TextCharacter::flags (AnyPS5 libSceFont/src/Text.cpp:240-242, 684-688: bits 31:24), the second
 * has no handle it opened, so it answers INVALID_FONT_HANDLE (AnyPS5 Open.cpp:502-529).
 */
#include <stdint.h>
#include <string.h>

#include "process.h"

#define FONT_ERROR_INVALID_PARAMETER   ((int)0x80460002)
#define FONT_ERROR_INVALID_FONT_HANDLE ((int)0x80460005)

/* FontTextCharacter::flags at offset 0x38 (AnyPS5 FontTypes.hpp:225-240); the bidi level is
 * (flags >> 24) & 0xff written as an int to *bidi_level. */
int sceFontCharacterGetBidiLevel(const void *text_character, int *bidi_level)
{
	ARIEL_CALL("%p, %p", text_character, (void *)bidi_level);
	if (!text_character || !bidi_level)
		return FONT_ERROR_INVALID_PARAMETER;
	uint64_t flags;
	memcpy(&flags, (const uint8_t *)text_character + 0x38, sizeof flags);
	*bidi_level = (int)((flags >> 24) & 0xffu);
	return 0;
}

int sceFontCloseFont(void *font_handle)
{
	ARIEL_CALL("%p", font_handle);
	return FONT_ERROR_INVALID_FONT_HANDLE;
}

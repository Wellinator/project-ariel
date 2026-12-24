// SPDX-License-Identifier: BSD-3-Clause
/*
 * Project Ariel - libSceConvertKeycode's base tables (convert_keycode.c): a USB keyboard's key code
 * (HID Usage Tables, keyboard / keypad page 0x07) to its Windows virtual-key code, and to the
 * character it types, on the US English layout. Keyboard type 4 (English, US) answers them:
 * GetVirtualKeycode every row of ck_base, GetCharacter the keys of the US 104-key keyboard
 * (convert_keycode.c). In ck_base, 0 = no row: that key code stops by name.
 *
 * Provenance: this file is data taken from Chromium and keeps Chromium's licence (below), not
 * Ariel's MIT. Each entry of ck_base[] is one row of kDomCodeToKeyboardCodeMap[] in
 * ui/events/keycodes/dom_us_layout_data.h (Chromium src, commit
 * dd0eee7fe1fcf304f8243580158fdd2b47ca615e, chromium.googlesource.com/chromium/src; the line is in
 * each comment), a table Chromium describes as "legacy Windows-based VKEY values ... interpreted
 * positionally (located) following a base US English layout". Taken: the rows of USB page 7 outside
 * the file's #if BUILDFLAG(IS_POSIX) / IS_CHROMEOS blocks (the set a Windows build has). The VKEY
 * values are Windows's virtual-key codes (learn.microsoft.com, "Virtual-Key Codes",
 * win32/inputdev/virtual-key-codes; Chromium ui/events/keycodes/keyboard_codes_posix.h has the same
 * numbers). The key names in the comments are the UI Events code names of
 * ui/events/keycodes/dom/dom_code_data.inc (same commit). Generated once by a script that was not
 * kept; research/libSceConvertKeycode-spec.md says how.
 *
 * Usages with no row (0x00-0x03, 0x32, 0x66-0x67, 0x76, 0x78-0x7E, 0x82-0x84, 0x86, 0x8C-0x8F,
 * 0x92-0x9A, 0x9C-0xBA, 0xBC-0xD7, 0xDA-0xDF, 0xE8-0xFF) stay 0: 0x32, Non-US #, is commented out in
 * Chromium's own list, and 0x66 Power is a POSIX-only row. Until 2026-12-22 0x32 had a value inferred
 * from Microsoft's scan code table; no virtual-key table gives it one.
 *
 * The second table, ck_chars[], is the character each key types on the US English layout
 * (sceConvertKeycodeGetCharacter, type 4): each entry is one row of kPrintableCodeMap[] in the same
 * file (:21-90, the line in each comment), its { normal, shifted } pair, the DomCode mapped to its
 * USB usage (page 0x07) by dom_code_data.inc (same commit). All 70 rows are taken; the table has
 * no #if blocks. Keys with no row there (Enter, Tab, Backspace, Escape, the editing and function
 * keys, ...) are in Chromium's kNonPrintableCodeMap[] or in neither, and stay { 0, 0 }: no
 * character. Generated once by a script that was not kept, like the first.
 *
 * Copyright 2015 The Chromium Authors
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are
 * met:
 *
 *    * Redistributions of source code must retain the above copyright
 * notice, this list of conditions and the following disclaimer.
 *    * Redistributions in binary form must reproduce the above
 * copyright notice, this list of conditions and the following disclaimer
 * in the documentation and/or other materials provided with the
 * distribution.
 *    * Neither the name of Google LLC nor the names of its
 * contributors may be used to endorse or promote products derived from
 * this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 * A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 * OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */
#ifndef ARIEL_CONVERT_KEYCODE_BASE_H
#define ARIEL_CONVERT_KEYCODE_BASE_H

#include <stdint.h>

/* key code (HID usage, page 0x07) -> Windows virtual-key code, US English, located */
static const uint8_t ck_base[256] = {
	[0x04] = 0x41, /* KeyA: VK_A (:437) */
	[0x05] = 0x42, /* KeyB: VK_B (:438) */
	[0x06] = 0x43, /* KeyC: VK_C (:439) */
	[0x07] = 0x44, /* KeyD: VK_D (:440) */
	[0x08] = 0x45, /* KeyE: VK_E (:441) */
	[0x09] = 0x46, /* KeyF: VK_F (:442) */
	[0x0a] = 0x47, /* KeyG: VK_G (:443) */
	[0x0b] = 0x48, /* KeyH: VK_H (:444) */
	[0x0c] = 0x49, /* KeyI: VK_I (:445) */
	[0x0d] = 0x4a, /* KeyJ: VK_J (:446) */
	[0x0e] = 0x4b, /* KeyK: VK_K (:447) */
	[0x0f] = 0x4c, /* KeyL: VK_L (:448) */
	[0x10] = 0x4d, /* KeyM: VK_M (:449) */
	[0x11] = 0x4e, /* KeyN: VK_N (:450) */
	[0x12] = 0x4f, /* KeyO: VK_O (:451) */
	[0x13] = 0x50, /* KeyP: VK_P (:452) */
	[0x14] = 0x51, /* KeyQ: VK_Q (:453) */
	[0x15] = 0x52, /* KeyR: VK_R (:454) */
	[0x16] = 0x53, /* KeyS: VK_S (:455) */
	[0x17] = 0x54, /* KeyT: VK_T (:456) */
	[0x18] = 0x55, /* KeyU: VK_U (:457) */
	[0x19] = 0x56, /* KeyV: VK_V (:458) */
	[0x1a] = 0x57, /* KeyW: VK_W (:459) */
	[0x1b] = 0x58, /* KeyX: VK_X (:460) */
	[0x1c] = 0x59, /* KeyY: VK_Y (:461) */
	[0x1d] = 0x5a, /* KeyZ: VK_Z (:462) */
	[0x1e] = 0x31, /* Digit1: VK_1 (:463) */
	[0x1f] = 0x32, /* Digit2: VK_2 (:464) */
	[0x20] = 0x33, /* Digit3: VK_3 (:465) */
	[0x21] = 0x34, /* Digit4: VK_4 (:466) */
	[0x22] = 0x35, /* Digit5: VK_5 (:467) */
	[0x23] = 0x36, /* Digit6: VK_6 (:468) */
	[0x24] = 0x37, /* Digit7: VK_7 (:469) */
	[0x25] = 0x38, /* Digit8: VK_8 (:470) */
	[0x26] = 0x39, /* Digit9: VK_9 (:471) */
	[0x27] = 0x30, /* Digit0: VK_0 (:472) */
	[0x28] = 0x0d, /* Enter: VK_RETURN (:473) */
	[0x29] = 0x1b, /* Escape: VK_ESCAPE (:474) */
	[0x2a] = 0x08, /* Backspace: VK_BACK (:475) */
	[0x2b] = 0x09, /* Tab: VK_TAB (:476) */
	[0x2c] = 0x20, /* Space: VK_SPACE (:477) */
	[0x2d] = 0xbd, /* Minus: VK_OEM_MINUS (:478) */
	[0x2e] = 0xbb, /* Equal: VK_OEM_PLUS (:479) */
	[0x2f] = 0xdb, /* BracketLeft: VK_OEM_4 (:480) */
	[0x30] = 0xdd, /* BracketRight: VK_OEM_6 (:481) */
	[0x31] = 0xdc, /* Backslash: VK_OEM_5 (:482) */
	[0x33] = 0xba, /* Semicolon: VK_OEM_1 (:483) */
	[0x34] = 0xde, /* Quote: VK_OEM_7 (:484) */
	[0x35] = 0xc0, /* Backquote: VK_OEM_3 (:485) */
	[0x36] = 0xbc, /* Comma: VK_OEM_COMMA (:486) */
	[0x37] = 0xbe, /* Period: VK_OEM_PERIOD (:487) */
	[0x38] = 0xbf, /* Slash: VK_OEM_2 (:488) */
	[0x39] = 0x14, /* CapsLock: VK_CAPITAL (:489) */
	[0x3a] = 0x70, /* F1: VK_F1 (:490) */
	[0x3b] = 0x71, /* F2: VK_F2 (:491) */
	[0x3c] = 0x72, /* F3: VK_F3 (:492) */
	[0x3d] = 0x73, /* F4: VK_F4 (:493) */
	[0x3e] = 0x74, /* F5: VK_F5 (:494) */
	[0x3f] = 0x75, /* F6: VK_F6 (:495) */
	[0x40] = 0x76, /* F7: VK_F7 (:496) */
	[0x41] = 0x77, /* F8: VK_F8 (:497) */
	[0x42] = 0x78, /* F9: VK_F9 (:498) */
	[0x43] = 0x79, /* F10: VK_F10 (:499) */
	[0x44] = 0x7a, /* F11: VK_F11 (:500) */
	[0x45] = 0x7b, /* F12: VK_F12 (:501) */
	[0x46] = 0x2c, /* PrintScreen: VK_SNAPSHOT (:502) */
	[0x47] = 0x91, /* ScrollLock: VK_SCROLL (:503) */
	[0x48] = 0x13, /* Pause: VK_PAUSE (:504) */
	[0x49] = 0x2d, /* Insert: VK_INSERT (:505) */
	[0x4a] = 0x24, /* Home: VK_HOME (:506) */
	[0x4b] = 0x21, /* PageUp: VK_PRIOR (:507) */
	[0x4c] = 0x2e, /* Delete: VK_DELETE (:508) */
	[0x4d] = 0x23, /* End: VK_END (:509) */
	[0x4e] = 0x22, /* PageDown: VK_NEXT (:510) */
	[0x4f] = 0x27, /* ArrowRight: VK_RIGHT (:511) */
	[0x50] = 0x25, /* ArrowLeft: VK_LEFT (:512) */
	[0x51] = 0x28, /* ArrowDown: VK_DOWN (:513) */
	[0x52] = 0x26, /* ArrowUp: VK_UP (:514) */
	[0x53] = 0x90, /* NumLock: VK_NUMLOCK (:515) */
	[0x54] = 0x6f, /* NumpadDivide: VK_DIVIDE (:516) */
	[0x55] = 0x6a, /* NumpadMultiply: VK_MULTIPLY (:517) */
	[0x56] = 0x6d, /* NumpadSubtract: VK_SUBTRACT (:518) */
	[0x57] = 0x6b, /* NumpadAdd: VK_ADD (:519) */
	[0x58] = 0x0d, /* NumpadEnter: VK_RETURN (:520) */
	[0x59] = 0x61, /* Numpad1: VK_NUMPAD1 (:521) */
	[0x5a] = 0x62, /* Numpad2: VK_NUMPAD2 (:522) */
	[0x5b] = 0x63, /* Numpad3: VK_NUMPAD3 (:523) */
	[0x5c] = 0x64, /* Numpad4: VK_NUMPAD4 (:524) */
	[0x5d] = 0x65, /* Numpad5: VK_NUMPAD5 (:525) */
	[0x5e] = 0x66, /* Numpad6: VK_NUMPAD6 (:526) */
	[0x5f] = 0x67, /* Numpad7: VK_NUMPAD7 (:527) */
	[0x60] = 0x68, /* Numpad8: VK_NUMPAD8 (:528) */
	[0x61] = 0x69, /* Numpad9: VK_NUMPAD9 (:529) */
	[0x62] = 0x60, /* Numpad0: VK_NUMPAD0 (:530) */
	[0x63] = 0x6e, /* NumpadDecimal: VK_DECIMAL (:531) */
	[0x64] = 0xe2, /* IntlBackslash: VK_OEM_102 (:532) */
	[0x65] = 0x5d, /* ContextMenu: VK_APPS (:533) */
	[0x68] = 0x7c, /* F13: VK_F13 (:538) */
	[0x69] = 0x7d, /* F14: VK_F14 (:539) */
	[0x6a] = 0x7e, /* F15: VK_F15 (:540) */
	[0x6b] = 0x7f, /* F16: VK_F16 (:541) */
	[0x6c] = 0x80, /* F17: VK_F17 (:542) */
	[0x6d] = 0x81, /* F18: VK_F18 (:543) */
	[0x6e] = 0x82, /* F19: VK_F19 (:544) */
	[0x6f] = 0x83, /* F20: VK_F20 (:545) */
	[0x70] = 0x84, /* F21: VK_F21 (:546) */
	[0x71] = 0x85, /* F22: VK_F22 (:547) */
	[0x72] = 0x86, /* F23: VK_F23 (:548) */
	[0x73] = 0x87, /* F24: VK_F24 (:549) */
	[0x74] = 0x2b, /* Open: VK_EXECUTE (:550) */
	[0x75] = 0x2f, /* Help: VK_HELP (:551) */
	[0x77] = 0x29, /* Select: VK_SELECT (:552) */
	[0x7f] = 0xad, /* AudioVolumeMute: VK_VOLUME_MUTE (:559) */
	[0x80] = 0xaf, /* AudioVolumeUp: VK_VOLUME_UP (:560) */
	[0x81] = 0xae, /* AudioVolumeDown: VK_VOLUME_DOWN (:561) */
	[0x85] = 0xbc, /* NumpadComma: VK_OEM_COMMA (:562) */
	[0x87] = 0xe2, /* IntlRo: VK_OEM_102 (:563) */
	[0x88] = 0x15, /* KanaMode: VK_KANA (:564) */
	[0x89] = 0xdc, /* IntlYen: VK_OEM_5 (:565) */
	[0x8a] = 0x1c, /* Convert: VK_CONVERT (:566) */
	[0x8b] = 0x1d, /* NonConvert: VK_NONCONVERT (:567) */
	[0x90] = 0x15, /* Lang1: VK_KANA (:568) */
	[0x91] = 0x19, /* Lang2: VK_KANJI (:569) */
	[0x9b] = 0x03, /* Abort: VK_CANCEL (:573) */
	[0xbb] = 0x08, /* NumpadBackspace: VK_BACK (:577) */
	[0xd8] = 0x0c, /* NumpadClear: VK_CLEAR (:583) */
	[0xd9] = 0x0c, /* NumpadClearEntry: VK_CLEAR (:584) */
	[0xe0] = 0xa2, /* ControlLeft: VK_LCONTROL (:585) */
	[0xe1] = 0xa0, /* ShiftLeft: VK_LSHIFT (:586) */
	[0xe2] = 0xa4, /* AltLeft: VK_LMENU (:587) */
	[0xe3] = 0x5b, /* MetaLeft: VK_LWIN (:588) */
	[0xe4] = 0xa3, /* ControlRight: VK_RCONTROL (:589) */
	[0xe5] = 0xa1, /* ShiftRight: VK_RSHIFT (:590) */
	[0xe6] = 0xa5, /* AltRight: VK_RMENU (:591) */
	[0xe7] = 0x5c, /* MetaRight: VK_RWIN (:592) */
};

/* key code (HID usage, page 0x07) -> { unshifted, shifted } character (UTF-16), US English;
 * { 0, 0 } = no printable character */
static const uint16_t ck_chars[256][2] = {
	[0x04] = { 'a', 'A' }, /* KeyA (:21) */
	[0x05] = { 'b', 'B' }, /* KeyB (:22) */
	[0x06] = { 'c', 'C' }, /* KeyC (:23) */
	[0x07] = { 'd', 'D' }, /* KeyD (:24) */
	[0x08] = { 'e', 'E' }, /* KeyE (:25) */
	[0x09] = { 'f', 'F' }, /* KeyF (:26) */
	[0x0a] = { 'g', 'G' }, /* KeyG (:27) */
	[0x0b] = { 'h', 'H' }, /* KeyH (:28) */
	[0x0c] = { 'i', 'I' }, /* KeyI (:29) */
	[0x0d] = { 'j', 'J' }, /* KeyJ (:30) */
	[0x0e] = { 'k', 'K' }, /* KeyK (:31) */
	[0x0f] = { 'l', 'L' }, /* KeyL (:32) */
	[0x10] = { 'm', 'M' }, /* KeyM (:33) */
	[0x11] = { 'n', 'N' }, /* KeyN (:34) */
	[0x12] = { 'o', 'O' }, /* KeyO (:35) */
	[0x13] = { 'p', 'P' }, /* KeyP (:36) */
	[0x14] = { 'q', 'Q' }, /* KeyQ (:37) */
	[0x15] = { 'r', 'R' }, /* KeyR (:38) */
	[0x16] = { 's', 'S' }, /* KeyS (:39) */
	[0x17] = { 't', 'T' }, /* KeyT (:40) */
	[0x18] = { 'u', 'U' }, /* KeyU (:41) */
	[0x19] = { 'v', 'V' }, /* KeyV (:42) */
	[0x1a] = { 'w', 'W' }, /* KeyW (:43) */
	[0x1b] = { 'x', 'X' }, /* KeyX (:44) */
	[0x1c] = { 'y', 'Y' }, /* KeyY (:45) */
	[0x1d] = { 'z', 'Z' }, /* KeyZ (:46) */
	[0x1e] = { '1', '!' }, /* Digit1 (:47) */
	[0x1f] = { '2', '@' }, /* Digit2 (:48) */
	[0x20] = { '3', '#' }, /* Digit3 (:49) */
	[0x21] = { '4', '$' }, /* Digit4 (:50) */
	[0x22] = { '5', '%' }, /* Digit5 (:51) */
	[0x23] = { '6', '^' }, /* Digit6 (:52) */
	[0x24] = { '7', '&' }, /* Digit7 (:53) */
	[0x25] = { '8', '*' }, /* Digit8 (:54) */
	[0x26] = { '9', '(' }, /* Digit9 (:55) */
	[0x27] = { '0', ')' }, /* Digit0 (:56) */
	[0x2c] = { ' ', ' ' }, /* Space (:57) */
	[0x2d] = { '-', '_' }, /* Minus (:58) */
	[0x2e] = { '=', '+' }, /* Equal (:59) */
	[0x2f] = { '[', '{' }, /* BracketLeft (:60) */
	[0x30] = { ']', '}' }, /* BracketRight (:61) */
	[0x31] = { '\\', '|' }, /* Backslash (:62) */
	[0x33] = { ';', ':' }, /* Semicolon (:63) */
	[0x34] = { '\'', '"' }, /* Quote (:64) */
	[0x35] = { '`', '~' }, /* Backquote (:65) */
	[0x36] = { ',', '<' }, /* Comma (:66) */
	[0x37] = { '.', '>' }, /* Period (:67) */
	[0x38] = { '/', '?' }, /* Slash (:68) */
	[0x54] = { '/', '/' }, /* NumpadDivide (:71) */
	[0x55] = { '*', '*' }, /* NumpadMultiply (:72) */
	[0x56] = { '-', '-' }, /* NumpadSubtract (:73) */
	[0x57] = { '+', '+' }, /* NumpadAdd (:74) */
	[0x59] = { '1', '1' }, /* Numpad1 (:75) */
	[0x5a] = { '2', '2' }, /* Numpad2 (:76) */
	[0x5b] = { '3', '3' }, /* Numpad3 (:77) */
	[0x5c] = { '4', '4' }, /* Numpad4 (:78) */
	[0x5d] = { '5', '5' }, /* Numpad5 (:79) */
	[0x5e] = { '6', '6' }, /* Numpad6 (:80) */
	[0x5f] = { '7', '7' }, /* Numpad7 (:81) */
	[0x60] = { '8', '8' }, /* Numpad8 (:82) */
	[0x61] = { '9', '9' }, /* Numpad9 (:83) */
	[0x62] = { '0', '0' }, /* Numpad0 (:84) */
	[0x63] = { '.', '.' }, /* NumpadDecimal (:85) */
	[0x64] = { '<', '>' }, /* IntlBackslash (:69) */
	[0x67] = { '=', '=' }, /* NumpadEqual (:86) */
	[0x85] = { ',', ',' }, /* NumpadComma (:87) */
	[0x89] = { 0x00a5, '|' }, /* IntlYen (:70) */
	[0xb6] = { '(', '(' }, /* NumpadParenLeft (:88) */
	[0xb7] = { ')', ')' }, /* NumpadParenRight (:89) */
	[0xd7] = { 0x00b1, 0x00b1 }, /* NumpadSignChange, no code name in dom_code_data.inc (:90) */
};

#endif

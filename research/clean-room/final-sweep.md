# Final licence sweep before the first public release (2026-12-22)

Question: does `main` (2026-12-22) still hold expression (code, tables, selections, texts, structure)
taken from a GPL or unlicensed source? The register-defaults tables and the OpenAGC passages of
libSceAgc are rewritten on branch `cr-agc-defaults` and were skipped.

**Answer: a little.** Two small tables in released code (the keycode names and key sets, the frame
counter's digits), and three one-condition decoder fixes that merger probably covers. No larger
block of copied code was found. Pictures with games' art were found too; they are no
longer in the tree (section 1.1).

The implementer reads **section 3 only**, never sections 1 and 2, the notes those sections name, or
`cuts/final-sweep.sh`.

## 1. Findings that block the release

| File | Finding | Verdict |
|---|---|---|
| `system/libs/convert_keycode.c` `ck_names`, and its copy in `system/test_convert_keycode.c` | The layout name of each IME keyboard type is the composition of two AnyPS5 tables, which its own notes call its owner's specification, not firmware. The names only label stop messages; no answer depends on them | **remove** (3.1) |
| the same two files, `ck_disputed`, `ck_char_disputed` | Two key sets that exist only as the difference between Chromium's table and AnyPS5's: a selection derived from its table. The stop texts name AnyPS5 to the user | **rewrite** by an independent rule (3.1) |
| `system/libs/fps_overlay.c` `g_glyph` | The ten digits are the same, row by row, as AnyPS5's performance overlay. Both probably descend from a common 5 x 7 character ROM (Hitachi HD44780; from memory, no datasheet checked), and the three letters differ. The comment "The font is Ariel's own" is not true as it stands | **rewrite** (3.2) |
| `shell/design/measure/`, pictures | Screenshots of the prototype with commercial games' art. The project's rule is that covers are never committed | **Done**: the pictures are not in the tree (section 1.1) |
| `THIRD-PARTY.md` "Projects read as evidence" | Says that some files still hold derived code, "part is done, part is not" | update when this list and `cr-agc-defaults` have landed, not before |

### 1.1 The pictures

Done: the pictures are not in the tree.

- The other 14 pictures outside `site/` were looked at: the project's own samples and synthetic test
  pictures. Clean.

## 2. Findings that do not block

| File | Finding | Verdict |
|---|---|---|
| `system/libs/libatrac9/unpack.c` guard 2, `utility.c` guard 6 | The same text as AnyPS5's patch. Each is one condition or expression with very few natural forms, so probably not protectable. LibAtrac9 is MIT | **rewrite**, cheap: the comments stop naming a GPL text (3.3) |
| `system/libs/libatrac9/decinit.c` guard 1 | The same condition, placed differently | **rewrite** with guards 2 and 6 (3.3) |
| `libatrac9` guards 3, 4, 5 | Bounds from FFmpeg or from the C standard, written differently | clean |
| `system/libs/sync_on_address.c`, the wait table | Shared with AnyPS5: hashed buckets with a mutex each, a waiter on the stack with its own condition variable and flag, a multiplicative hash, arrival order. That is the general design of a sleep queue (FreeBSD `sys/kern/kern_umtx.c`, BSD-2: hashed chains with a lock, golden-ratio hash, wake in order). Different: the containers, bucket count, hash shift, wait loop, and the absence of its signal and fault handling. No shared run of text | **clean**, an independent expression of a common design; optional rewrite (3.4) |
| `system/libs/kernel_direct.c` `PT_POOL` 8192 | One number, not a selection. It has an independent derivation: the console's published 16 GB of memory in 2 MiB blocks is 16 GiB / 2 MiB = 8192 | **clean fact**; re-cite it so in the comment, `kernel_direct.md` 4.1 and `docs/DECISIONS.md`. Still not a measured console value |
| `kernel_direct.c` masks 0x113 / 0x222 (four places) | Unions of protection bits. 1, 2 (CPU) and 0x10, 0x20 (GPU) are also in Kyty's accepted values (MIT); 0x100 and 0x200 are known only from AnyPS5 (rank 6) | **clean fact**; define the bits by name once and build both masks from them, with 0x100 / 0x200 marked rank 6 |
| `system/libs/ime_dialog.c` 1920 x 1080 | Decided on 2026-12-21 as Ariel's own design grid (`misc-ime.md` I3), but the comments at :81 and :455 and `research/libSceImeDialog-spec.md` still call it AnyPS5's | clean; **credit** corrected |
| `system/libs/ngs2.c:187` limits | Accept / refuse limits of the module, restated in `av-audio.md` with ranks; the VAG frame (28 samples, 16 bytes) is a public format | **clean fact**; cite `av-audio.md` instead of files and lines |
| `system/libs/json_read.c`, `.h`: 64 levels, 1 << 20 values | Another program's own choice of limits, not a console fact. Two round numbers | **rewrite** (3.5) |
| `system/libs/nid_names.tsv` | Section 2.1 | **clean fact** |
| `system/libs/http2.c:106` | Points at AnyPS5 for the defaults | point to `http.md` / `http2-engine.md` |
| `system/libs/rtc.c:62` | A leftover cut marker, the only one in the tree | delete |
| `research/libSceConvertKeycode-spec.md` "Keyboard types", both "Comparison" sections, `GetImeKeyboardType` | Restate the names and differences removed in section 1 | **done**: reduced to the current behaviour after 3.1 landed; those sections are gone |
| `tests/perf/lds.comp`, `lds_cl.cl`, `lds_ref.h` | A 32-bit mixer also used by AnyPS5; it is "lowbias32" of `github.com/skeeto/hash-prospector` (Unlicense), constants compared | **credit** in a comment |
| `shell/design/home.html`, the pad drawing | From a CC0 pack, documented in `shell/design/pad/README.md` | **credit** row in `THIRD-PARTY.md` (optional under CC0) |
| 275 source-type files (84 `.tests`, 51 `.sh`, 22 `.c`, 19 `.h`, others) | No licence line of their own. 34 are LibAtrac9's and vgmstream's, covered by the licence beside them; `THIRD-PARTY.md` puts the rest under `LICENSE` | add SPDX lines to the C, Python and shell files; first `shell/ariel_copy.c`, `shell/ariel_report.c`, `os/init/sound-out.c`, `os/image/btrfs-subvol.c` |
| `README.md` | Uses PS5 and Sony's names to describe; the disclaimer is only on the website | add the website's "Not affiliated with AMD or Sony Interactive Entertainment" |
| research notes and proposals | A few phrases of 8 to 20 words shared with AnyPS5's or shadPS4's notes; the longest is in `research/libScePad-spec.md` | **done 2026-12-23**: section 2.2 |

Licence texts: every third-party file with a row in `THIRD-PARTY.md` has its text in the tree (LibAtrac9,
vgmstream, SDL, Mesa, OpenAGC, the two Noto font folders). Versioned shader binaries are builds of
the project's own shaders. No Sony logo or button artwork was found in the pictures viewed;
"PlayStation Network" in `shell/launcher/msg_draw.h` names the service it speaks of.

Secrets: no private key, token or password found. E-mail addresses are those of public signing keys
and third-party copyright notices.

### 2.1 The NID names

- **The names** are Sony's function names, each checked by its hash (`test_nid`): facts.
- **The selection** is Ariel's: what its titles import and nothing provided, joined with a hash match
  (`tools/coverage.py --candidates --add-names`). No reference has this set.
- **The order** is the NIDs' own ASCII order in the first block, later rows appended. Not copied.
- **Sources.** Of 1661 distinct names, 256 are in Kyty (MIT) and 1342 in the PS4 name list that
  shadPS4 also carries. 59 were found locally only as identifiers in AnyPS5 (25 of libSceAgc, 8 of
  libkernel, 7 of the authorized-app dialog, 19 others), and none of those 59 is in the public PS5
  payload SDK. Licences of the public lists seen: OpenOrbis and the payload SDK GPL-3.0; two others
  state none. Since a name is a fact and the set is not theirs, this does not block.

### 2.2 The phrases in the documents (2026-12-23)

A script listed every run of 8 or more identical words (case, punctuation and line breaks ignored)
between the 458 versioned `.md` files and the documents and code comments of AnyPS5 (`1891347`,
`5e58891`, `6c1efc7`) and shadPS4 (`4788f0b`, `8317cf4`), their bundled third-party folders left
out: 130 runs, the longest of 16 words (a list of HTTP methods; in prose, 11). The prose was read
beside its source, the lists and paths were not.

- **Reworded: 53 runs in 41 files**, quotations of the notes included. The longest passage was the count
  of `scePadOpen` calls in `research/libScePad-spec.md`, two runs of 11 and 9 words in one sentence. Facts,
  ranks and citations stay. A second run of the script finds none of them.
- **Left: 77 runs.** 59 are paths, commands, version strings and lists of names or values. 2 are the
  text the console's libc prints for a heap error, 1 is a list of parameter ids, and 15 are common
  wording (8 to 10 words, most of them how a measurement was made and on which firmware), where the
  other text speaks of another function or another case.
- **Code comments: 29 runs reworded in 20 files**, all under `system/`, 8 to 11 words each. This pass first
  counted 23 and changed none; a second script, written for the comments of `system/`, `sdk/`, `shell/`,
  `tools/`, `os/` and `tests/` (884 files), found 22 of them and 7 more. The 23rd is a list of characters
  (`system/libs/http.c`, the unreserved set of RFC 3986) and stays. Only comments changed: in each file the
  code without its comments is the same before and after (gcc's preprocessor and a lexer of our own, each
  seen to notice one changed digit), and so is the number of lines.
- **Left in the code comments: 53 runs.** 18 are licence texts, 21 are paths, 14 are lists of names or
  values (speaker channels, corners of the screen, SSL flags, the channel counts of a port format).
- **Not seen:** a run under 8 words, a paraphrase, a sentence with one word changed every few words, text
  the references hold in string literals or in commits not kept here, and any other project.

## 3. Specifications

General: do not open the old lines, `private/`, this repository's history of these files, or
`research/libSceConvertKeycode-spec.md`. Every new check needs a mutant seen failing.

### 3.1 libSceConvertKeycode: names and unanswered keys (part `main`)

Interface unchanged: the three exported functions, their checks and the order of those checks, the
availability table `ck_since`, the answers past the table, Num Lock and the modifiers. Only what
follows changes.

**Names.** No layout has a name. A stop says the number: "keyboard type N: no source for its layout
yet". Type 4 may be called "US English": it is the layout of the table Ariel ships.

**The keys Ariel answers.** The table is Chromium's US layout (`convert_keycode_base.h`, BSD-3),
which describes a PC with Windows. The keys for which that is good evidence are those of the
standard US 104-key keyboard. As HID usages of page 0x07 (USB-IF, HID Usage Tables, "Keyboard/Keypad
Page"). The ranges here and in the table below were checked against HID Usage Tables 1.5 and Chromium's
`dom_code_data.inc` on 2026-12-22: none differs.

- 0x04-0x31, 0x33-0x63, 0x65, 0xE0-0xE7: 104 keys. (0x32 and 0x64 are the two keys the
  table calls "Non-US"; 0x65 is Application; 0xE3 and 0xE7 are the GUI keys.)

For keyboard type 4, after the existing checks:

| Key code | GetVirtualKeycode | GetCharacter |
|---|---|---|
| one of the 104 | the table's value | the table's character under the existing Shift, Caps Lock and Num Lock rules, 0 when it has none; except the row below |
| a key of the 104 whose ASCII meaning is a control code: Enter 0x28, Escape 0x29, Backspace 0x2A, Tab 0x2B, Delete Forward 0x4C, Keypad Enter 0x58 | the table's value | **stop**: whether the console returns the control code or 0 has no source |
| a usage the HID page defines outside the 104 (0x32, 0x64, 0x66-0xA4, 0xB0-0xDD) | **stop** | **stop** |
| no key: 0x00-0x03 (none and error codes), reserved 0xA5-0xAF, 0xDE-0xDF, 0xE8-0xFF | 255 | 0 |

Stop texts say what is missing, with no project's name: "key code 0xNN is not on the US 104-key
keyboard: no source for its value"; "key code 0xNN types a control code: no source for what the
console returns". Write the rule as ranges in one place used by both functions.

`GetImeKeyboardType`: same answers; reword its stop to "user 0xNN is not Ariel's user: the error code
has no source". The 4 it answers is Ariel's own fact: its one user is set to US English, and 4 is the
type the titles themselves pass and the only table Ariel has. File comments that cite another
project's file and line for a rule cite `research/clean-room/lot4.md` 4 or a rank instead.

**Changed answers, to list in the commit.** Several keys outside the 104 that were answered (a few
keypad extras with a value, and rarely used usages answered 255 or 0) stop now, and GetCharacter
stops at Escape and Delete, where it answered 0. Title F's loop over key codes, if a run reaches it,
stopped at 0x28 before and still does. Title E reaches GetVirtualKeycode only through keyboard events
Ariel does not deliver.

**Tests** (`system/test_convert_keycode.c`). Stand: the check order, letters, digits, punctuation,
keypad, locks, availability, AltGr. Rewritten: the stop-text helpers (number, no name); the expected
answer of all 256 key codes for both functions, from a list written out in the test and not from the
library's own rule; the user stop. The checks that expect 255 at 0x67, 0x76 and 0xD8's old value
become stops. Stand-ins that must fail: a key outside the 104 answered from the table; a
control-code key answered 0; 0x65 taken as outside; 0x32 taken as inside.

### 3.2 The frame counter's digits (part `main`)

`ariel_fps_draw` and `fps_overlay.h` keep their interface: 5 x 7 cells at scale 4, advance 6 cells,
margin 12, text "N fps", 999 at most, box and text colours. The kept drawing code reads
`g_glyph[13][7]`, one byte per row, bit 4 the leftmost column, index 0-9 the digits, then f, p, s.

Do not recall or copy a 5 x 7 font. Build the 13 glyphs by construction from a **seven-segment
display** (public knowledge): on the 5 x 7 cell, a = row 0, g = row 3, d = row 6 (all five columns);
f and b = columns 0 and 4 of rows 0-3; e and c = columns 0 and 4 of rows 3-6. Segments share corners.

| Glyph | Segments | Glyph | Segments | Glyph | Segments |
|---|---|---|---|---|---|
| 0 | abcdef | 5 | acdfg | f | aefg |
| 1 | bc | 6 | acdefg | p | abefg |
| 2 | abdeg | 7 | abc | s | acdfg |
| 3 | abcdg | 8 | abcdefg | | |
| 4 | bcfg | 9 | abcdfg | | |

Either store the segment masks and draw them, or store the rows computed from them; say so in the
comment, which replaces "The font is Ariel's own".

**Tests** (`system/test_fps.c`): "8 fps" sets 23 + 15 + 17 + 19 = 74 cells, 1184 pixels; "0 fps" sets
20 + 51 = 71 cells, 1136 pixels. Count them again by hand from the table. The '8' now starts in
column 0 of its cell: x = 12, y = 10. Add: the ten digits differ from each other. Mutants: one
segment missing in the 8; f and b swapped. Run `test_videoout` too (it links the file). The look is
the UI track's to accept.

### 3.3 LibAtrac9 guards 1, 2 and 6 (part `atrac9`)

The library is MIT (`libatrac9/LICENSE`). Each guard is written from the defect:

1. `decinit.c`, end of the function that parses the configuration header. `ChannelConfigIndex` is a
   3-bit field (0-7); it then indexes `ChannelConfigs`, declared in `tables.h` with fewer entries.
   Refuse with `ERR_BAD_CONFIG_DATA` an index not below the table's own element count, taken from
   the declaration and not typed as a number.
2. `unpack.c`, the check of `GradientEndUnit` before the start-above-end check. The bit allocation
   writes `Gradient[0 .. end - 1]`, and `Gradient`'s length is in `structures.h`. An end unit equal to
   the length is allowed, a larger or negative one answers `ERR_UNPACK_GRAD_END_UNIT_OOB`. Take the
   length from the array. FFmpeg n8.1.3 `libavcodec/atrac9dec.c` refuses the same streams. Upstream
   allowed up to 47.
3. `utility.c` `SignExtend32(value, bits)`, the low `bits` bits as a two's complement number. The
   upstream form shifts a signed int left, undefined in C when it overflows. Use no left shift of
   the value: keep the low bits, flip the sign bit and subtract its weight (public domain: S. E.
   Anderson, "Bit Twiddling Hacks", sign extension from a variable width). Check the range of `bits`
   at every caller first.

The build switch `ATRAC9_GUARD_MUTATION` keeps its numbers: 1 leaves guard 1 out; 2 restores
upstream's bound of 48 exclusive. The cut removes the `#if` lines with the guards. Guard 6 has no
run-time control on GCC; add a table of values for widths 1, 4, 16 and 31 against hand-computed
answers, with a mutant that leaves the sign out. **Tests:** `test_ajm` and its mutants 1 and 2; the
decoded output must stay identical. Then update LibAtrac9's row in `THIRD-PARTY.md`.

### 3.4 The address-wait table (part `wait`, only if decided)

- **Calls.** `sceKernelSyncOnAddressWait8`, `16`, `32`, `64` and `Wait` (= 32):
  `(addr, expected, unsigned *timeout, name)`; `sceKernelSyncOnAddressWake(addr, int32 count)`. The
  Wait exports are kept code; they call `wait_on(const void *addr, uint64_t expected, unsigned width,
  unsigned *timeout)`, width in bytes, as does `_umtx_op`. Provide `wait_on` and the Wake export.
- **Answers.** `*timeout` 0: 0x8002003C at once, before anything else. Null address: 0x8002000E. The
  value differs: 0x80020023, at once. Woken: 0. Time over: 0x8002003C.
- **Timeout.** Microseconds; null waits forever; on return the time left, 0 after a timeout; not
  written when the value differs. A monotonic clock.
- **Guarantees.** A wake after the value was compared is never lost. No 0 without a wake. A waiter
  that both times out and is picked by a wake counts once: the wake's count and the waiter's answer
  agree. Waiters of one address wake in arrival order, whatever their width; other addresses are not
  disturbed. Unaligned addresses are accepted.
- **Wake** returns how many it woke; count of 0 or less wakes one; null address or no waiter: 0.
- **Design source.** FreeBSD 11 `sys/kern/kern_umtx.c` (umtxq chains) and `sys/kern/subr_sleepqueue.c`,
  or a Linux futex word per waiter. Choose the structure on purpose; the table's size is Ariel's.
- **Tests.** `test_soa`, `test_sync`, `test_kbatch3` (`_umtx_op`) stand. Mutants: the value compared
  outside the lock; newest first; the address not compared within a chain.

### 3.5 The JSON reader's limits (no cut: two lines and their messages)

`json_read` reads the trophy files of a title, which nest a few levels. The limits are Ariel's:

- **Depth.** The parser recurses, so depth protects the stack: 32 levels, a constant, its message
  built from the constant.
- **Values.** No constant. Each value takes at least one byte of text, so the text's length already
  bounds the count. Keep a failure for a node count that does not fit `uint32_t` and for `realloc`.

Test: `test_np_trophy2`'s nesting check at 32 and 33 levels.

## 4. The scripted comparison

| Pass | Size | Result |
|---|---|---|
| Files | 2047 tracked files against 21117 distinct reference files (AnyPS5 at three commits, shadPS4 at two, prosper; Kyty only as a possible permissive source) | |
| Runs of 20 or more normalised tokens | 3528 segments, 250 of 36 or more | the 250 read down to about 41 tokens, by place, not all side by side |
| Function against function | 9195 of Ariel's | 519 above the threshold, the list read except its tail, about 40 pairs side by side |
| Prose (8 words), long and rare literals | the list read | citations, enum lists, FreeBSD's texts; the phrases of section 2 |
| Numeric tables, windows of 8 | 5330 windows of 961 files against 20411 files | 17 files; one real finding, the digits |
| Pictures | 22 outside `site/`, all looked at | 8 with games' art |

Confirmed by script or by reading, besides the named items: the digits, the mixer (credit). The
other hits read are forced by an ABI, FreeBSD, UTF-8, PM4 or a file format, or were already
rewritten and reviewed.

## 5. What this sweep cannot prove

- That nothing derived remains: a table shorter than eight entries, a selection, a check order or a
  paraphrase with other names and structure passes under every threshold. Two of the findings above
  were known only because a comment admitted them.
- Anything about a source not in `private/references/`: other emulators, forums, gists, a model's
  recall of public code.
- The unread remainder: segments under 41 tokens; the functions' tail; the regions the audit of
  2026-12-08 left open (`json2.c`, `ngs2.c` voice control and render, `np_trophy2.c` rules) were
  compared by script, not read line by line; table hits in five tests (`test_wgp_boot.c`,
  `test_kbatch3.c`, `test_system_service.c`, `test_videoout.c`, `notif_draw_test.c`).
- The bundled image's packages, which `legal-info` covers.
- It is an engineering review, not legal advice; "probably not protectable" is an opinion.

## 6. To decide

1. **Unanswered keys (3.1).** *Recommended:* the 104-key rule with stops, since it answers only what
   has evidence. Alternative: Chromium's value for every key and no stop, simpler, but it guesses.
2. **The digits (3.2).** *Recommended:* seven-segment shapes, no outside source at all. Alternative:
   the launcher's Noto atlas (OFL), better looking, but ariel-run would then carry a font.
3. **LibAtrac9 guards (3.3).** *Recommended:* rewrite before the release; three small edits. They do
   not block if time is short.
4. **The address-wait table.** *Recommended:* keep it as clean and close the README's queue entry,
   its comments citing FreeBSD's design. It is on every title's hot path, and a rewrite days before
   a release risks lost wakes for little gain. Alternative: 3.4, after the release.
5. **`PT_POOL` (section 2).** *Recommended:* keep 8192 with the 16 GiB / 2 MiB derivation.

**Decided 2026-12-22 (the main session).** 1: a mix. GetVirtualKeycode answers Chromium's value
(BSD) for every key Chromium maps, inside or outside the 104, because both tables are Windows virtual keys by USB
usage, and stops where Chromium has none; the row says it is not measured on a console. GetCharacter follows section
3.1 as written for the 104 and stops outside them. 2: seven-segment digits. 3: rewritten now. 4: kept, the queue entry
closed. 5: kept with the new derivation. The parts `main` and `atrac9` were cut in this commit.

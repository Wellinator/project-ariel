# libSceFont and libSceFontFt specification (title I, 2026-12-24)

The console's system fonts and text drawing, as Ariel supplies them (`system/libs/font.c`, `font_open.c`, `font_set.c`,
`font_files.c`, `font_metrics.c`, `font_draw.c`). Class D; the design, the
fonts and the engine are in `sdk/PROPOSAL-font.md` (approved 2026-12-24). Title I imports 52 functions of libSceFont and
2 of libSceFontFt; all 54 names were confirmed by hashing (`tools/ps5scan/ps5scan.py` `nid()`).

**Sources.** The executables of title I and, since step 2, title G, read statically (rank 2), and nothing else. **Every
layout here is known only from their use.** Addresses are title I's unless they say title G. No source gives a limit, a
default, or any error code but one (step 3), so none is given.

## Index

| Step | Functions | State |
|---|---|---|
| 1. Start-up | 6 | below |
| 2. Open | 9 | below; title G calls 7 of them |
| 3. Metrics | 9 | below; title G calls `sceFontSetScalePixel` and a sister of the glyph metrics |
| 4. Drawing | 5 | below; title G calls 2 of them |
| 5. Text and characters, 6. Writing | 14 + 11 | named traps |

## Step 1: what title I does

`0x187a2c0`, then `0x187bb80`, once, under a lock of the title's own:

1. An mspace of 8 MiB in a region of its own. The descriptor is one zeroed block of 0x40 bytes from that mspace.
2. `0x187a340` `sceFontMemoryInit(desc, region, 0x800000, table, mspace, 0x187a3e0, 0)`, the last argument on the
   stack. Not 0: the descriptor is freed, the mspace destroyed, and the title asserts.
3. `0x187bbff` `sceFontSelectLibraryFt(0)`: the answer is passed on unread.
4. `0x187bc17` `sceFontCreateLibraryWithEdition(desc, selector, 0x0700100000000000, &lib)`. Not 0: assert.
5. `0x187bc27` `sceFontSupportSystemFonts(lib)`: ignored.
6. `0x187bc39` `sceFontSupportExternalFonts(lib, 16, 0x52)`. Not 0: assert.
7. `0x187bc50` `sceFontAttachDeviceCacheBuffer(lib, NULL, 0x100000)`. Not 0: assert.

**The interface** (`0x26581d0`) is four functions, each a jump to the libc's mspace function: `+0x00`
allocate(mspace, size), `+0x08` free(mspace, p), `+0x10` reallocate(mspace, p, size), `+0x18` allocate zeroed(mspace,
count, size). Sizes and counts are **32-bit** (`mov %esi,%esi`, `mov %edx,%edx`). The call convention is the System V one,
the same as Ariel's, so they are called directly.

**Title G** (`0x228be5` and `0x22a3a2`, two copies of one sequence) agrees: 0x40 bytes of its stack for the descriptor, the
same four functions in the same order with 32-bit sizes, the same selectors, edition and 0x52. It differs in three things:
the region, its size, the mspace and the destroy callback are 0 (its functions then use the ordinary heap); its interface
block is 0x30 bytes, two zero words after the four functions; and it passes 4, not 16, to
`sceFontSupportExternalFonts` (`0x228c2d`, `0x22a3ea`). What the two extra words are for is not known: Ariel does not read them.

**The descriptor**: the title reads the interface at `+0x18` and the mspace at `+0x10`, and calls the first two functions
itself (`0x187db09` to `0x187db26`, `0x187dbdd`). Nothing else in it is read.

**The end**: at shut-down the title destroys the mspace (`0x187a3c0`) with no call to this library. So Ariel keeps no
global pointer into it, and whatever a later step allocates (FreeType's memory included) must come from the interface, or it leaks.
One font may be closed after that: "Shut-down of title I", below.

## Step 1: behaviour

"0 is success" is rank 2 where the title checks it. Every other rule is marked.

| Function | Behaviour | Strength |
|---|---|---|
| `sceFontMemoryInit(desc, region, u32 size, interface, mspace, destroy, arg)` | 0; the mspace at `+0x10`, the interface at `+0x18`; allocates nothing | 0 and the two fields: rank 2 |
| | the region, its size and the destroy callback kept at `+0x00`, `+0x08`, `+0x20`; `+0x28` to `+0x40` untouched (checked) | Ariel's own places; the console's are not known |
| `sceFontSelectLibraryFt(0)` | a constant pointer, the FreeType engine's name for the next call | that it is a pointer passed on: rank 2; that `Ft` is FreeType: inference |
| `sceFontCreateLibraryWithEdition(desc, selector, u64 edition, &lib)` | 0; one block from the interface's allocate; writes `lib` only | 0 and `lib`: rank 2; memory through the interface: inference from the call that hands it over |
| `sceFontSupportSystemFonts(lib)` | 0; recorded | 0: convention, the title ignores it |
| `sceFontSupportExternalFonts(lib, u32 count, u32 0x52)` | 0 for a count of 1 to 16; both recorded | 0: rank 2; that the first value counts the title's own fonts open at once, and that 0x52 is a set of formats: inference from two titles (16 and 4, the same 0x52, each before `sceFontOpenFontMemory`) |
| `sceFontAttachDeviceCacheBuffer(lib, NULL, u32 1 MiB)` | 0; the size recorded, no memory taken | 0: rank 2; that NULL means "the library's own buffer": inference |

**What the later steps do with the record.** `sceFontOpenFontSet` needs `system_fonts`; `sceFontOpenFontMemory` needs
`external_max` (0 = not allowed), and one font more than the count stops by name. An open without them stops by name until a source gives the
console's answer. Both allocate through the library's `memory`, which points to the title's descriptor.

**Nothing false is promised.** The six answers say that a library object exists and what it may open. No font,
metric or glyph can be asked for without a function of steps 2 to 6, and each of those stops by name.

**The device cache.** On the console 1 MiB may come out of the title's mspace, whose statistics a debug
page of the title shows (`0x187a440`); Ariel's figure is smaller. A deviation: `docs/PS5-ALIGNMENT.md`.

**Stops by name**: no descriptor; no interface, or one without allocate or free; a last argument of `MemoryInit` that is
not 0; `SelectLibraryFt` of another value; a descriptor not filled, another selector or edition, no place for `lib`; the
interface out of memory; a handle that is not a library; a count that is not 1 to 16, or formats other than 0x52; a buffer, or a size other than
1 MiB; `SupportSystemFonts`, `SupportExternalFonts` or `AttachDeviceCacheBuffer` a second time.

## Step 1: test

`system/test_font.c`, 46 checks: the title's sequence over an mspace with guard bytes around every block (the
descriptor's 0x40 included) and blocks filled with 0xcd; what is written and recorded; a descriptor that is not zeroed, so
that a byte written from +0x28 on shows; title G's count of 4; the title's own allocation through the descriptor; the library
freed through the interface; 19 stops. Controls, `FONT_MUTATION`, each failing one check: 1 the interface moved by 8; 2
`malloc` in place of the interface; 3 a write at +0x30.

## Step 2: what the titles do

| Call | Title I | Title G |
|---|---|---|
| `sceFontOpenFontSet(lib, id, mode, NULL, &font)` | `0x187b133`: mode 2; the place zeroed first; not 0 is logged, the place left as it is | `0x229d17`: mode **3**, id 0x18070444 plus 3 (its bold option) and 0x100000 (its italic one) |
| `sceFontOpenFontMemory(lib, data, u32 size, detail, &font)` | `0x187b282`: detail of 0x20 bytes: +0x0 0xfd2, +0x8 a number (0 at its one call), +0xc -1, the rest 0. A font still NULL after a 0 asserts | `0x229cee`: detail **NULL** |
| `sceFontSelectRendererFt(0)`, `sceFontCreateRendererWithEdition(desc, selector, 0x0700100000000000, &r)` | `0x187bdfa`, `0x187be12`: not 0 asserts | `0x228c34`, `0x228c49` |
| `sceFontOpenFontInstance(font, NULL, &instance)` | `0x187bec3`: not 0 is logged | not imported |
| `sceFontBindRenderer(font, r)` | `0x187b6b9`: the instance; not 0 asserts | `0x229da6`: the font itself, and **one renderer for all its fonts** |
| `sceFontUnbindRenderer(font)`, `sceFontCloseFont(font)`, `sceFontDestroyRenderer(&r)` | in this order (`0x187b5b7` to `0x187b5d6`), answers ignored; `DestroyRenderer` takes the renderer's **place**, which the title clears itself | the same order (`0x229a85` to `0x229aa4`), then the library and the memory |

Title I keeps a font of its own in a buffer that it frees right after `sceFontCloseFont` (`0x187ac27`, `0x187ac4f`), so the
library reads it in place. It closes fonts (`0x187ac10`, `0x187acc0`) and instances without the lock it holds for the opens.

## Shut-down of title I

Read in the executable. The calls and their order inside each function are read; **what each function is for is inferred**
from what it calls and where its pointer lies.

1. **In-game text: instances first, then sets.** Two functions of one table of pointers (`0x262e470`): `0x13cdfb0`, taken as
   the scene's end, leads to `0x17b7bc0`, which unbinds and closes every instance (`0x187b5a0`); `0x13cda90`, taken as its
   term, leads to `0x17b7190`, which closes the five sets when the last user leaves. That the end runs before the
   term is inferred too. In that order the stop for a font with open instances is not met.
2. **The first text's set** belongs to a map of styles (the object at `0x42a2cf0`). An entry starts with a count of 2 and the
   text manager gives back one, so the set stays open. The instances over it are closed where they are made (`0x182acf0`).
3. **The library** (`0x187b460`, from the system's shut-down `0x1842ba0`): the mspace destroyed, its 8 MiB given back
   to the title's global heap, the title's own pointer cleared.
4. **After `main` returns**, `exit` runs the handler `0x3e48e0`: it deletes the map, and `0x187ac10` calls `sceFontCloseFont`
   with the set of point 2. Nothing cleared that handle (a style's holder is only cleared by its own close), so it is **not NULL and
   points into the destroyed mspace**.

**Is point 4 reached? Not shown.** `main` (`0xa820`) returns only when its loop (`0x1842e30`) reads a byte of the application, +0x6d,
that is not 0. The constructor clears it, and no other write to it was found. A linear disassembly has 11 instructions that write one
byte at +0x6d from a register other than the stack's. Seven are in objects whose +0x08 is followed as a pointer, where the application
has a number (`0x183de74`). Two (`0x185d705`, `0x185d71b`) are inside the entries of a list. Two (`0x1883ccd`, which stores a register, and `0x1883cd9`)
keep four state bytes at +0x6c to +0x6f of an object at +0x260 of a larger one, their one caller's (`0x1882e14`). So all 11 look
unrelated, by reading. Nor is there one at the 17 uses of the application's first global pointer (`0x42da3f0`). The second (`0x42949b8`) is written and read by `main`
(`0xa888`), and read by one more function (`0xa910`) for which no caller was found. Wider writes that cover the byte, and a write through
another pointer, were not judged. Ariel ends a title with `_exit` (PS button, SIGTERM, time limit), which runs no handler. The
title's other calls to `exit` do not pass through point 3, so the mspace is alive there.

**What Ariel does if it is reached** (by reading, not run): the memory is still mapped. If the block was reused, the call stops by name,
"not an open font". If it was not, the close goes on to the interface's free, and the title's libc.prx, which cannot lock the
destroyed mspace's mutex, raises `int 0x45`. Neither is a silent success; both come when the title has already ended.
What the console does is not known.

**Proposed, not implemented**: a table of the open handles in Ariel's own memory, checked before a handle is read, so
that both cases stop by one name. It cannot see that the mspace is gone while the bytes are intact: the title
does not say so. It is worth writing only if a run shows point 4.

## Threads

- Title I holds a lock of its own (library object +0x18) for the start-up, the opens, the instances and the renderers, but **not** for the
  closes, the metrics or the drawing (`0x187b720`, `0x187b8d0`, `0x1878430`, `0x1877e10`). So it is written for several threads.
- Each text makes its own instance and renderer (`0x182acf0`; `0x17b93f0`) over a set that others may use. Whether two of them really run
  at once was **not found**: the callers are reached through tables of pointers.
- Every function of steps 2 and 3 that uses shared state holds Ariel's lock (`ariel_font_lock`, `font_state.h`). `ariel_font_glyph` takes none: its caller holds it.
- **Rule for steps 3 and 4.** Sets of one library share a file's FreeType face, and an instance uses its set's. A face
  has one current size and one glyph slot. So a function that uses a face holds the lock from before `ariel_font_glyph`,
  through setting **its own** font's size and effects and loading the glyph, until the last read of the slot (the metrics copied, the
  pixels drawn). A lock inside `ariel_font_glyph` would end too early, and the mutex is not recursive. The size and effects
  are kept in the font or instance, never only in the face. A call that may allocate sets the engine's `fn` first, which
  `ariel_font_glyph` does. Step 3 sets no size on a face at all, so step 4 need not put one back.

## The set ids

Title I's start-up (`0x18126b0`) fills a table of 118 names and ids. The id is read as flags; **each of the 118 ids
is the one its name gives by this reading, none differs**, and title G's bold and italic agree:

| Bits | Meaning (the part of the name) |
|---|---|
| 0x18000000, with 0x070000 / 0x080000 / 0x0c0000 | a set led by the European / the Japanese / the simplified Chinese design |
| 0xf | the weight: 3 light, 4 regular, 5 medium, 7 bold |
| 0x40 (always), 0x10 | `W1G`: Latin, Greek, Cyrillic; `W1GVI`: Vietnamese too |
| 0x80, 0x1000 | Arabic, Thai |
| 0x400, 0x2000, 0x8000 | Japanese (`JP`), Hangul (`UH`), simplified Chinese (`GB`) |
| 0x800 | with the three above, `GBCJK`: Chinese forms with the Japanese characters. `JPCJK` is 0xa400, Japanese forms |
| 0x100000, 0x300000, 0x2000000 | italic, typewriter, `JG2` (always with `JP04`, 0x100 beside the Japanese flag) |

### Which sets title I opens

One instruction calls `sceFontOpenFontSet` (`0x187b133`). Its wrapper `0x187b0e0` is reached only through `0x187acb0`, which has six call
sites: five with a constant id, one with an id looked up by **name**. No pointer to any of them was found.

| Ids | Where from |
|---|---|
| 0x18082444 (twice), 0x180cac44, 0x18070044, 0x180804c7 | constants of the in-game text (`0x17b6ba6`, `0x17b6c73`, `0x17b6d40`, `0x17b6e0d`, `0x17b6eda`), opened whatever the language |
| 0x180700c4 | the name `SST_STD_EUROPEAN_AR_W1G`, in the code: the first text (`0x181ddd1`) and the default of a scene's text component (`0x3e367b`) |
| **any of the 118** | names in the title's data: `0x1810210` hashes a style's name and looks it up in the table (`0x1810370`) |
| of those, **seen** in the eighth run (2026-12-26) | 0x180700c7, then 0x1a0835d7 (`SST_JG2_ASIAN_JP04UH_TH_AR_W1GVI_BOLD`), where it stopped |

- **The data is `data/common/font_settings.xml`.** Right after reading it, `0x180cbf0` walks **every setting and every language in it** and
  opens each style named, a system set or a file of the title's (`0x180cd39`). So the list does not depend on the language in use, all of it
  is opened at start-up, before the first text, and **one run that passes this loop has met every set the file names**.
- Two more callers take a name from a text's setting (`0x182fba1`, `0x183014b`), and three from a scene's text component
  (`0x3e08ce`, `0x3e4ade`, `0x3e4d3e`): a scene could name a set the file does not.
- **The file, read 2026-12-26** (section below), names exactly seven sets: 0x1a0835d7 and 0x1a0835d3 (`SST_JG2_ASIAN_JP04UH_TH_AR_W1GVI`,
  bold and light), 0x180cb0d4 (`SST_STD_ASIAN_GBUH_TH_AR_W1GVI`) and `SST_STD_EUROPEAN_AR_W1G` in its four weights (0x180700c3, c4, c5, c7).
- **Why an earlier reading said five sets**: it took the constants, and for the lookup by name the one name found in the code. It did not
  follow the call at `0x180cd39`, whose name is data. It also took 0x180700c4 for the first set opened: the settings' come before it.

**Opened**: the table's 78 upright `STD` sets and its 32 `JG2` ones, and no other id: `font_set.c` refuses the
combinations no name has (compared with the table: none missed, none too many). Of the Asian names only the `JG2` ones have a light
weight, and none a medium one. **Stops by name**: italic (6 names), typewriter (2), every unknown id.

### The settings file

819 entries: 70 styles, each in 11 languages or more. `0x180c435` compares the FNV-1a hash of each tag (`0x1b3aa30`), and a value out of range leaves
the default of `0x180cad0`. What the values mean is read in the code (rank 2); which entries use them is the file's.

| Value | In the file | In the executable |
|---|---|---|
| `FontEffectSlant`, `FontEffectWeight` | 0.0 and 1.0 in every entry | the effects' two values. **Only neutral ones, so the stops for the others are not met by a style** |
| `FontSize` | 32 to 440 (system sets: 40 to 440); a shadow is drawn at 27.5 to 256 | the em's size in pixels, before the title narrows a text that is too wide |
| `FontStyleType` | 1 in 504, 0 in 315 | 1 a system set, 0 a file of the title's; the other name is not opened. 189 of the 0 name no file: no font, and no text drawn |
| `KerningType` | 0 in 176, 1 in 149, 2 in 494 | **1 chooses the writing functions** (steps 5 and 6): it is the flag of `0x182acf0`, which tests it for 1 only (`0x182b004`, `0x182b19f`, `0x182b423`). 0 and 2 both take the title's own drawing there |
| `WritingDirection` | 1 in 755, 0 in 64 | only read with `KerningType` 1: 0 asks `sceFontTextSourceSetWritingForm` for 0x11, 1 for 0x12 (`0x187e247` to `0x187e2a9`). By the languages, 0 is right to left (inference) |
| `SurfaceSizeOverride` | 24 entries, width 1300 to 3840, height 0 or 240 | a value that is not 0 replaces the measured width or height of the texture (`0x182b1d4`); the width is also the limit a text is narrowed to (`0x182af48`) |

- **`WritingDirection` 0 alone does not lead to the writing functions.** 63 of its 64 entries are in language 21 (Arabic) and have `KerningType` 1; the last, in
  language 18, has 2. `KerningType` 1 is in languages 21 (65), 27 (63) and, for a few styles, 0, 8, 9, 10, 11 and 25 (21 in all), **never in 18**.
- **At start-up**: the first text passes 0 in language 18, both constants. The scene's text component asks for its style in language 18 too
  (`0x3e12b9`), so **no style of the file sends it to a trap; only a component with no style does** (step 4, "Who asks for the writing functions"). The other texts
  take the language from their object; no entry is for language 1, and what stands in for it was not traced.
- **A file of the title's that is missing** is passed over at start-up: `0x187ad80` returns at `0x187ae1d` with no call to this library, no assert and no
  other font in its place, and the style keeps a font whose handle is NULL. A text drawn with that style passes the title's test for "no font" (it looks at the holder,
  `0x182fbaf`), and `sceFontOpenFontInstance` gets NULL (`0x187bec3`). On the console an error is logged and the title goes on with no instance; the
  code has no source, so **Ariel stops by name** ("not an open font") at that text, not at start-up.

### `JP04` and `JG2`

- **`JP04` is the JIS X 0213:2004 forms of the kanji** (inference from the name, strong): the OpenType registry has a feature `jp04`,
  "JIS2004 Forms", for them (`learn.microsoft.com/en-us/typography/opentype/spec/features_fj`, read 2026-12-26). No source of Sony's says it.
- **Noto Sans CJK JP gives those forms by default.** Adobe's "SourceHanSansReadMe.pdf" (the same design; `github.com/adobe-fonts/source-han-sans`):
  "JIS2004 (aka JIS X 0213:2004) glyphs are the default for the relevant code points", and `jp90` gives the JIS X 0208-1990 ones. In the
  two pinned files `jp90` replaces the glyph of 160 characters, U+8FBB and U+845B among them. So a `JP04` set needs nothing more.
- **Should the `STD` sets (`JP`) have the older forms? Likely, not shown.** The name's contrast says so, and the foundry's SST JP is
  "Adobe-Japan1-4" with 15,444 characters (`typeproject.com/fonts/sst-jp/`), while Adobe writes that a font of that supplement needs 83 more glyphs
  to be JIS2004-savvy (`github.com/adobe-type-tools/Adobe-Japan1`). But the font sold may not be the console's file. Ariel changes
  nothing: its `STD` sets show the 2004 forms. If a console frame shows the older ones, `jp90` has them.
- **`JG2` has no source.** The foundry's page, one of Monotype's on SST and web searches for the name (2026-12-26) explain nothing. What the names show: it
  stands where the others say `STD` or `TYPEWRITER`, so it names a design; only with `JP04`; only light and bold.
- **A `JG2` set opens as Noto, like an `STD` one** (deviation 1A of the proposal; `docs/PS5-ALIGNMENT.md`). It is not a false success: the set
  has the scripts, the weight and the kanji forms its name asks for, its glyphs are drawn, and only the design differs, as in every
  other set. That `JG2` is no more than a design is an **inference**; if it also changes widths or which characters the set holds, Ariel does not
  show it. So the log names each such set once. `TYPEWRITER` still stops: that word promises equal widths, which Noto Sans lacks.

**A set is strict**: a character is looked up only in its script's file, and only if the set's name holds that script.
Which characters inside a script the console's files hold is not known; these choices are Ariel's:

- the scripts are Unicode blocks; Vietnamese is U+1EA0 to U+1EF9 and the four letters with a horn (U+01A0, U+01A1, U+01AF, U+01B0);
- kana needs the Japanese flag, Bopomofo the Chinese one; ideographs, their punctuation and the full-width forms
  come with any Asian flag. A Japanese set also answers ideographs only Chinese uses, which `JP` on a console may not;
- symbols Noto Sans lacks (arrows, circled digits, squares) come from the CJK file in the Asian sets, whose standards have them.

## Step 2: behaviour

"0 is success" is rank 2 where title I checks it (its asserts and logs above).

| Function | Behaviour | Strength |
|---|---|---|
| `sceFontOpenFontSet` | 0 and the font; its files mapped and its FreeType faces made now | the flags: rank 2; one face per file shared by the library's sets: Ariel's |
| `sceFontOpenFontMemory` | 0 and the font, over the title's bytes; no detail means the same as title I's | in place: rank 2; that +0x8 is the font's number in a collection: inference, so only 0 |
| `sceFontOpenFontInstance` | 0 and an instance over the font's faces (its size and effects: step 3) | rank 2 |
| `sceFontCloseFont` | 0; a font or an instance; the last user of a file's face frees it | rank 2 |
| `sceFontSelectRendererFt(0)` | a constant pointer | as `SelectLibraryFt` |
| `sceFontCreateRendererWithEdition` | 0 and a renderer from the descriptor's interface | 0: rank 2 |
| `sceFontBindRenderer`, `sceFontUnbindRenderer` | 0; one renderer may hold several fonts | rank 2 (title G) |
| `sceFontDestroyRenderer(&r)` | 0; frees it, does not write the place | rank 2 |

**Stops by name**: a mode other than 2 (title G's 3 is met when its track resumes: what the number means is not
known); a detail for a set; any detail that is not title I's; one external font over the count; data FreeType does not
open; a second argument for an instance; an instance of an instance; **closing a font with instances open or still
bound; destroying a renderer still bound; binding or unbinding twice**; a handle of the wrong kind; no memory left, **FreeType's own requests included**: the stop is
in the allocation itself, because FreeType hides some failures and the set would open without part of its characters.

**The engine.** FreeType 2.15.0 (`system/fonts.mk`), only TrueType, CFF and the smooth rasteriser, no hinting. Its state is
made at the first open, hangs from the library object and lives in the title's mspace: seven of title I's opens
use 3.0 MB of its 8 MiB, about 1 MB for each of the three CJK faces. A variable font opens in its default form.

**The cost of the start-up's opens.** The settings file's seven sets, opened for the first time in a process, take 125 to 171 ms (three runs;
dev container, files in the page cache), nearly all of it the check of the three CJK files' hashes (40 to 55 ms each). They use 3.1 MB of the mspace, 4.1 MB with the in-game ones.
Reading 61 MB from the board's disk comes on top and was not measured.

**The files.** 15 of Noto (`system/libs/font_files.h`), 61.3 MB, 57.7 of them the three CJK files, in `/system/ariel/fonts` or the folder `ARIEL_FONTS` names. Each is mapped
read only and hashed once in a process. **A missing or damaged file stops the run naming the file**; nothing replaces it. A
font of the title's is bounded by its size; damaged, it stops by name with FreeType's error, or opens if FreeType accepts it.
**A limit** (by reading): the hash is judged once, at the first use in a process. The file stays mapped from the disk, so one
written over in place after that is not noticed, and one cut short would fault on a page that is gone. A new file
put in its place under the same name changes nothing for a running title.

## Step 2: test

`system/test_font_open.c`, 380 checks, with the real files: title I's opens and closes in its order; for each of its
constant sets, one `JG2` and eleven more (the rest of the settings file's seven, the other weights, Vietnamese, Thai, a European `JG2`), 13 characters inside and outside its scripts, the ideographs' form
and the weight of each file; title G's one renderer for two fonts and its missing detail; after the sets close, every byte they took given back
(measured from before the first set opens), and by the first font of the title's; each of the 587 allocations of one start-up and its opens failing in turn, all stop by name; guard bytes; 16 ids and 20 calls that must stop, each
for its own reason; 16 external fonts and a 17th; a system file missing, cut short and with one byte changed; 440 damaged
fonts of the title's (cut or overwritten, ending at an unreadable page), each opened and its glyphs drawn: none crashes, also
under the address and undefined-behaviour sanitizers (once, by hand, 2026-12-24). Controls, `FONT_OPEN_MUTATION`: 1 the Arabic
flag ignored (seen on the eight Arabic sets); 2 the hash not judged; 3 the count of external fonts not kept; 4 a system face kept after its last set closes; 5 a `JG2` set in the
regular weight. All 2^24 ids of the `JG2` family are tried: the 32 with a name open, no other; the log names each once.
Planted once by hand, each seen: the Thai and the Vietnamese flag ignored, the light, regular and medium weights exchanged two by two, `DestroyRenderer`
writing the place, FreeType's failed allocations not stopped (180 of the 563 there were then open every font with nothing said).

## Step 3: what the titles do

Title I has two set-up functions over one object: `+0x08`, `+0x0c` the scale, `+0x14`, `+0x1c` the horizontal
layout's second and first float, `+0x10`, `+0x18` the vertical one's.

| Call | Where | Arguments and use |
|---|---|---|
| `sceFontSetScalePixel(font, float w, float h)`, `sceFontSetupRenderScalePixel` (the same) | `0x187b915`, `0x187b97f`; in-game `0x187b757`, `0x187b7ad` | one pair for both. **Fractional, and w may differ from h**: the first text starts at 64 x 64 and lowers w alone by 1 % of h until it fits (`0x182af70`); the in-game text multiplies both by 0.9 (`0x17b7ff6`) |
| `sceFontSetEffectSlant(font, float)`, `sceFontSetupRenderEffectSlant` | `0x187b92a`, `0x187b994` | 0 at the first text (`0x181e5ff`) and by default (`0x182be4d`); others can come from the title's data |
| `sceFontSetEffectWeight(font, float x, float y, u32 mode)`, `sceFontSetupRenderEffectWeight` | `0x187b945`, `0x187b9af` | x = y, 1.0 at the first text and by default (`0x182be58`); mode 0 always |
| `sceFontGetHorizontalLayout(font, out)` | `0x187b959`, `0x187b77b` | asked after the font's scale, **before the drawing's**; 0x10 bytes of room |
| `sceFontGetVerticalLayout(font, out)` | `0x187b767` | in-game only; not 0 asserts; two floats copied, no reader of the copies found in the title's font and text code |
| `sceFontGetRenderCharGlyphMetrics(font, u32 code, out)` | `0x187873e`, `0x187875b` | 0x20 bytes of room; any answer but 0: asked again for `_`, whose answer is not looked at |

Title G calls `sceFontSetScalePixel(font, s, s)` (`0x22b05b`) and `sceFontGetCharGlyphMetrics` (5 sites), with no drawing scale, no
effects and no layout.

**The fields**, from the arithmetic done on them:

| Field | Arithmetic | Strength |
|---|---|---|
| layout `+0` baseline, down from the line's top | added to the y handed to the drawing (`0x1877ed6`) and to a line's lowest and highest point for the texture's height (`0x1878bce` to `0x1878ccc`) | rank 2, sign included |
| layout `+4` the line's height | the height of a text of one line (`0x187891d`). Further lines add h x (1 + spacing / 100), not this | rank 2 |
| metrics `+0` width, `+8` left | a line's width is the pen before the last glyph + its left + its width + 1 (`0x187862d`, `0x18787b5`); a negative first left moves the line right by as much (`0x1878789`) | rank 2; title G draws at -left (`0x2293e7`) |
| metrics `+4` height, `+0xc` top, up from the baseline | least of -top, greatest of height - top, y down (`0x18784c0` to `0x1878523`) | rank 2; title G: greatest top, least top - height (`0x22b0a1` to `0x22b0d2`) |
| metrics `+0x10` advance | added to the pen (`0x1878517`) | rank 2; title G keeps the greatest (`0x22b0e1`) |

**The unit is the pixel** (rank 2): the sums are rounded up to the texture's width and height (`0x182b20d`). **The scale is the size
of the em** (inference): no title shows it; title I spaces its lines by h, letters by h x tracking / 100, as with an em size.

**0x80460042**: title G compares the answer of `sceFontGetCharGlyphMetrics` with it (`0x2293e0`, `0x229803`, `0x22abac`) and leaves the
character out; its two other sites test 0 or nothing. That it means "no such character" is an inference from that use; that the
`Render` function answers the same, another. Title I cannot tell it from any other code.

**Kerning is the title's own**: a table of pairs in percent of h (`0x18786c0`). None of the nine asks for it, and none applies it.

## Step 3: behaviour

- **Scale.** The nine know pixels only: no call gives points or a resolution, so none is assumed. Any finite size above 0, fractional
  or not, w and h apart. It is kept in the font or instance.
- **The font's scale and the drawing's.** The layout uses the font's. The glyph metrics use the one set up for the drawing, or the font's when
  none is; unbinding the renderer forgets the drawing's. From the names; title I always sets both alike, so it cannot show it.
- **Values.** The font's own units x scale / units per em, in floating point, unhinted: FreeType's scaled metrics would be
  rounded to 1/64 pixel. `out` past the last field is not written.
- **Which file gives a set its line.** One, whatever characters follow: Noto Sans for the ids led by 0x1807 or 0x1a07, Noto Sans CJK for 0x1808, 0x1a08
  and 0x180c, whose names begin with the Japanese or Chinese design. The title asks once for each size, before any character, so the answer cannot
  follow the text. Ariel's choice; the console's is not known. A font of the title's gives its own. In ems, baseline / line: Noto Sans
  1.069 / 1.362, CJK 1.160 / 1.448.
- **What reaches above the baseline's offset**: 27 characters in 0x180700c4 and 25 in 0x180804c7 (Arabic: the sets without it have 2, if Asian,
  or 0). In a text's first line they lose their top. Noto's own metrics are kept (the proposal, decision 7).
- **A character outside the set**: 0x80460042, the block left as it was. Every set holds `_`.
- **The vertical layout**: 0, nothing written, said once in the log. A stop would end the title for two values it does not use; a made-up
  value would look like an answer. A deviation: `docs/PS5-ALIGNMENT.md`.
- **Stops by name**: a scale of 0, negative or not finite; **a slant other than 0, a weight other than 1.0 x 1.0, mode 0** (the units have
  no source; the stop gives the value); a layout or metrics before any scale; metrics or drawing set-up with no renderer bound; no place
  for the answer; a font with no outlines; a glyph FreeType refuses; no memory for a glyph.

**Cost** (dev container, the call's log line counted only): 0.4 us a Latin character, 5 us a kana or an ideograph, the first time and again
(the CFF reader takes 5 blocks of the title's memory for each). The first text's worst case, 14 characters at 99 widths, is under
1 ms. The drawing's cost: step 4.

**For step 4.** The drawing call fills the same metrics block, and the title moves its pen by that `+0x10` (`0x1877f41`), so both must come
from one function. It draws at the drawing's scale, w apart from h, at a fractional x and y.

## Step 3: test

`system/test_font_metrics.c`, 186 checks. `test_font_tables.h` reads the font files' own tables without FreeType (cmap, head, hhea, hmtx,
glyf, and a CFF outline walker): every character of seven sets of title I's, a Thai one and a European `JG2` at 64 pixels, one in seven at 16, 23.7, 40.5 x 64 and 700:
428,891 glyphs, 46 layouts, each field within one step of a float. Then the two scales; eight instances, two to a set, over shared faces, each with its own size, in turn and in
eight threads (195,200 answers) while a ninth opens and closes the same set; 18 stops. Controls, `FONT_METRICS_MUTATION`, each
failing its own checks alone: 1 points at 96 an inch for pixels (all seven fields); 2 the top bearing's sign; 3 ascent and descent exchanged; 4 width and height
exchanged; 5 the font's scale for the drawing's; 6 the lock given back before the glyph is read. Planted once by hand, each seen: a European `JG2` set that takes its line from the CJK file; a size kept in the set its instances share. Not covered: a control for one kept in
the shared face, since no size is set there. Under the thread, address and undefined-behaviour sanitizers (once, by hand, 2026-12-24): clean.

## Step 4: what the titles do

| Call | Title I | Title G |
|---|---|---|
| `sceFontRenderSurfaceInit(surface, buffer, u32 stride, u32 pixel, u32 w, u32 h)` | `0x187a6e0`: (w, 1, w, h), over 0x88 bytes it zeroed, its own data from +0x80; answer ignored | `0x229189`, `0x22a960`: a square of its own; answer ignored |
| `sceFontRenderCharGlyphImageHorizontal(font, u32 code, surface, metrics, result, float x, float y)` | `0x1877ee4`, and again with `_` (`0x1877f3c`) if the answer is not 0. x the pen, y the line's y + the layout's baseline + size x [+0x14] / 100 (`0x1877ec4` to `0x1877edf`; the size is the scale's h, and +0x14 of the title's text object is 0 at the first text) | `0x229413`, `0x229848`, `0x22abe9`: x = -left, y = top |
| `sceFontGenerateCharGlyph(font, u32 code, parameter, &glyph)` | `0x1877e7f`: 0x20 bytes, 0xfd3 in the first 16 bits, the bytes +6 and +7 1, the rest 0. The answer is not tested and the place not set before | not imported |
| `sceFontGlyphDefineAttribute(glyph, 0x11, 0)` | `0x1877e92`, ignored | not imported |
| `sceFontDeleteGlyph(NULL, &glyph)` | `0x1877f50`, ignored | not imported |

**Title I draws straight into the surface.** It makes the glyph object before the drawing call and deletes it after, and hands it to nothing
but the attribute call. Its other drawing functions (`0x1877fa0`, `0x18780e0`) have no caller or pointer that was found.

**The surface's fields**

| Field | Read at | Strength |
|---|---|---|
| `+0x00` the buffer | I `0x187ab43`; G `0x229496` | rank 2 |
| `+0x08` u32, the bytes from a row to the next | G `0x22949d`, added for each row | rank 2 |
| `+0x0c` u32, the bytes of a pixel (1) | not read | inference: the argument between two known ones, in the only gap |
| `+0x10`, `+0x14` u32, width and height | I `0x187a803`, `0x187a7f0`, `0x187a863`, `0x187a850`; the width aligns lines (`0x1879023`) | rank 2 |
| `+0x18` to `+0x28` the scissor | not read | Ariel's own place. `sceFontRenderSurfaceSetScissor` is title G's alone and still a trap |

**The format**: one byte a pixel, coverage 0 to 255. Title G copies it, or looks each byte up in a table of 256 of its own; title I uploads it.

**Who clears**: the titles. Title I clears a text's whole surface once (`0x187a6ba`; in-game the text's rows, `0x17b7fbf`), title G before each glyph.

**Glyphs that meet.** Title I then draws one glyph after another at fractional pens, and reads nothing between them, so two neighbours can touch
the same pixel. A call may therefore not clear its box, nor write over what is there. Whether the console adds or keeps the greater
**no title shows**.

**The blocks**: the metrics are step 3's 0x20 bytes, and title I moves its pen by `+0x10` (`0x1877f41`). The result has 0x40 bytes of room; only
`0x1877fa0` reads it (four words from `+0x18`), so their meaning has no source.

## Step 4: behaviour

- **The surface**: 0; its first 0x28 bytes written, the buffer not touched. Stops: no buffer, a pixel that is not 1 byte, a stride below the
  width, an end past the address space. The drawing checks them again, since the title could change the object.
- **Drawing**: the outline in the font's units, x scale / units per em, w apart from h, moved by the whole fractional pen, rounded to 1/64 pixel
  once, then FreeType's smooth rasteriser. The box is worked out in floating point first, so a far pen cannot overflow. The metrics come from
  the function step 3 uses (`ariel_font_measure`), at the same scale.
- **Coverage is added, up to 255** (Ariel's choice). Parts of a pixel that two glyphs cover without overlapping sum to the exact cover, and the
  order does not matter. Where shapes do overlap, the sum is up to twice the true cover.
- **Clipping**: to the surface and its scissor, inside the rasteriser. A glyph wholly outside draws nothing, answers 0 and gives its metrics.
- **Bounds**, Ariel's own, judged only if the glyph meets the surface: a box side of 32,767 pixels (FreeType's spans count in 16 bits) and an outline
  of 1,048,576 pixels in all. Past either, a stop by name with the figure.
- **A character outside the set**: 0x80460042, metrics and surface as they were; title I then draws `_`. `GenerateCharGlyph` writes NULL, which the
  two calls after it accept, because title I does not look.
- **The result block** is left as it was, said once in the log.
- **The glyph object**: one block from the title's interface with a copy of the outline and the scale. It holds that interface itself, so it outlives
  its font, but not the mspace. `DeleteGlyph` frees it and does not write the place.
- **Attribute 0x11 = 0**: 0, nothing changed, said once; what it is has no source.
- **Stops by name**: any other parameter or attribute; a first argument of `DeleteGlyph` that is not 0; a glyph deleted twice or that is not
  one; a position that is not finite; no renderer, no scale, no place for an answer; no memory. A second deletion is seen by the
  freed block's mark, so only until the block is used again.
- **The lock** is held from before the glyph is loaded until its last pixel is written. Two threads that draw into **one surface** are thus in turn.

**Cost** (dev container, one call): a Latin glyph 2.1, 3.4, 5.8 and 10.6 us at 16, 32, 64 and 128 pixels, an ideograph 7.7, 9.9, 14.0 and
21.6; the object adds 0.4 and 4.0 us. The densest ideograph over a 3840 x 2160 surface takes 2.4 ms at most, the longest outline allowed
3.3 ms. No glyph cache by these numbers; the board's are to be read in its run.

**Title I up to its first screen.** Shown: its first text calls functions of steps 1 to 4 only, and those 29 of the 54 are present; the 25 of
steps 5 and 6 stay traps. **Not shown: that no other text comes before or on the first screen.** Who asks for the writing functions:

- A text's texture is made by `0x182acf0`, whose sixth argument points to the flag (a style's `KerningType`; 1 asks for them). The first text's is 0 (`[rbp-0xf8]`, cleared at `0x181e4e6`).
  The in-game text sets its own for language 21, Arabic (`0x17b802f`).
- **One text component always sets it when it names no style**: `0x3e10e0` stores a constant 1 (`0x3e1225`) for its call at `0x3e1387`. With a
  style it passes the style's own flag, at +0x88 (`0x3e16d1`), never 1 in the language it asks for ("The settings file"); six other callers pass a +0x88 too, and four a field of their object. Those values are data, the settings file's where they come from a style.
- **Where that component is**: a type of scene object, registered by name at start-up (`0x3e52b0`). Its constructor has one caller, the type's factory
  (`0x3e2f80`), so scenes make it, not code (rank 2). It draws when it is enabled with a text that is not empty (`0x3e09b5`) and when its text changes. The
  code found that sets its text belongs to online lobbies, player tags, session members, rankings and leaderboards (from
  names near it: inference), all after the first screen by their purpose. A text written in a scene leaves no trace in the
  executable, and the scenes were not read: **before or after the first screen is not known**.
- **The first trap it meets** is `sceFontTextSourceInit` (`0x187e233`), then `TextSourceSetWritingForm`, `TextSourceSetDefaultFont` and
  `CreateString` (`0x187e2a9`, `0x187e2b4`, `0x187db8d`). The first of step 6 in the code's order is `sceFontWritingInit` (`0x187c571`).

## Step 4: test

`system/test_font_draw.c`, 134 checks. **Against `stb_truetype`**, which shares no code with FreeType: a sample of the sets (one ideograph in 97),
29,118 pictures of TrueType shapes read and drawn by stb, and 17,772 of CFF shapes read by the test's own walker (`test_font_tables.h`) and drawn
by stb; at 16 and 64 pixels, w apart from h, and at a fraction of a pixel. The greatest difference is judged in each pixel, in 255ths:

| Outline | Limit | Where it comes from | Worst seen |
|---|---|---|---|
| straight | 10 | a point rounded to 1/64 is off by 1/128 on each axis: 4 an edge, two edges in a pixel, 2 for rounding | 6 |
| TrueType curves | 38 | 1/16 pixel on each axis where FreeType flattens a conic: 32; an edge 4; 2 | 33 |
| CFF curves | 70 | 1/8 pixel for a cubic: 64; an edge 4; 2 | 53 |

The mean difference is 1.2 to 2.2. The curve limits assume one curved edge in a pixel; they are wide, so they do not show a small error of
shape, and the straight glyphs carry the precision of the position.

Then: the box of the pixels against the metrics; the four edges, a scissor inside the surface and one wider than it (41,098 pixels on an edge) with guard bytes; an edge at half a pixel, where
cutting a point to 1/64 instead of rounding shows; the metrics equal to
step 3's; two glyphs in one pixel; the object's life; eight threads over shared faces while a set opens and closes (7,680 glyphs); two threads adding to the same pixels of one surface; 42
allocations failed in turn, each a stop by name; 26 stops; 200 damaged fonts drawn (46 to the end, 155 stops, the whole one included). Controls,
`FONT_DRAW_MUTATION`, each failing its own checks alone: 1 one pixel lower; 2 one pixel past the right edge; 3 w and h exchanged; 4 coverage
written, not added; 5 the lock given back before the drawing; 6 the pen's fraction dropped. Planted once by hand, each seen: the scissor not held to the
surface's width, or height; a point cut down, not rounded; the object's contours not copied; the lock not held while two threads add to one surface. Once by hand on 2026-12-24, FreeType included: the
address, undefined-behaviour and thread sanitizers, clean (leaks not judged there: the test leaves fonts open).

`make -C system font-picture` draws a line of Ariel's own text as title I draws its first, into `system/build/font-first-text.pgm`.

## Open

- Every error code but 0x80460042; the bits of 0x52; what `sceFontMemoryInit`'s last argument is.
- The destroy callback's second argument: the title's (`0x187a3e0`) uses it as the mspace to free the descriptor
  in. Only `sceFontMemoryTerm`, which title I does not import, would call it.
- What the console keeps in the device cache, and where it takes it from.
- The open mode (2, or title G's 3); what sets the `JG2` design apart; whether the `STD` sets have the JIS X 0208-1990 forms; which sets title I's
  scenes name, if any, beyond the settings file's; whether a set led by Japanese or Chinese takes shared
  punctuation from its Asian design (Ariel: always Noto Sans first).
- Whether the console lets a set close before its instances. Title I does not, by the inferred order of its shut-down.
- What the console does with a font closed after its mspace was destroyed ("Shut-down of title I", point 4).
- The effects' units and the vertical layout's two values (step 3). The console's line heights and baselines.
- Whether the console adds coverage or keeps the greater; the result block's fields; attribute 0x11 and the glyph parameter's bytes (step 4).
- On the board (the eighth run, 2026-12-26): the start-up, one set and one font of the title's opened. The metrics and the drawing not yet.

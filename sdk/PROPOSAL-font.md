# Proposal: the system's fonts and text for libSceFont and libSceFontFt (2026-12-24)

Status: **approved 2026-12-24** (the author: "Prossiga com a proposta da Font"), all seven as recommended; the files' place and delivery built on 2026-12-28 (Amendments 1 and 2, at the end). Written by the title I track. Class D
(`docs/DECISIONS.md`, 2026-11-09: one proposal each). It adds no call to the `sdk/` API, but it brings
a new library and new font files into the image, so it is proposed first.

## What is needed

Title I imports 52 functions of libSceFont and 2 of libSceFontFt, and nothing provides them. Six are
called in the system start-up, right after the network block; an error in four of those six ends in the
title's own assert. The library gives the title the console's **system fonts** (SST) and draws glyphs
into the title's memory. Ariel has neither the fonts nor a font engine at run time.

## Facts: what title I does

Read in its executable (evidence rank 2 of `docs/PS5-ALIGNMENT.md`, "When the sources disagree"); no run
has reached it yet. **Every layout below is known only from this title's use**: the offsets it reads,
and the largest size that fits before the next thing on its stack. No public document gives them.

### The calls, in order

| When | Call and arguments | Use of the answer |
|---|---|---|
| Start-up | `sceFontMemoryInit(desc, region, 8 MiB, interface, mspace, destroy callback, 0)`; `desc` is 0x40 zeroed bytes | not 0: the descriptor is freed and the later start-up asserts |
| | `sceFontSelectLibraryFt(0)` | a pointer, passed on unread; no check here |
| | `sceFontCreateLibraryWithEdition(desc, selector, 0x0700100000000000, &lib)` | not 0: assert |
| | `sceFontSupportSystemFonts(lib)` | ignored |
| | `sceFontSupportExternalFonts(lib, 16, 0x52)` | not 0: assert |
| | `sceFontAttachDeviceCacheBuffer(lib, NULL, 1 MiB)` | not 0: assert |
| Text manager | `sceFontOpenFontSet(lib, set, 2, NULL, &font)` | not 0: logged, `font` stays NULL |
| First text | `sceFontSelectRendererFt(0)`, `sceFontCreateRendererWithEdition(desc, selector, edition, &renderer)` | not 0: assert |
| | `sceFontOpenFontInstance(font, NULL, &instance)` | not 0: logged |
| | `sceFontBindRenderer(instance, renderer)` | not 0: assert |
| Each size | `SetScalePixel(w, h)`, `SetEffectSlant`, `SetEffectWeight(x, y, 0)`, `GetHorizontalLayout`, the three `SetupRender*` (and `GetVerticalLayout` on the in-game path) | not 0: assert |
| Each character | `sceFontGetRenderCharGlyphMetrics(font, code, &metrics)` | not 0: asked again for `_` (0x5f) |
| Each texture | `sceFontRenderSurfaceInit(surface, buffer, w, 1, w, h)` | none |
| Each glyph | `GenerateCharGlyph(font, code, param, &glyph)`, `GlyphDefineAttribute(glyph, 0x11, 0)` | ignored |
| | `RenderCharGlyphImageHorizontal(font, code, surface, x, y, &metrics, &result)` | not 0: draws `_` instead |
| | `DeleteGlyph(NULL, &glyph)` | none |

The first text is the texture "No translation" at 64 pixels, slant 0, about 20 calls after the first set
is opened. "Assert" is a message dialog polled until it is answered, then a debug trap.

### The structures the title reads

| Structure | What it reads | Room it leaves |
|---|---|---|
| Memory descriptor | +0x10 the mspace, +0x18 the interface: a table of functions that starts allocate, free, reallocate, allocate zeroed. The title calls the first two itself, from the descriptor | 0x40 |
| Horizontal / vertical layout | two floats: +0 the baseline's offset, +4 the line's advance | 0x10 |
| Glyph metrics | floats: +0 width, +4 height, +8 left bearing, +0xc top bearing (up from the baseline), +0x10 advance | 0x20 |
| Render surface | +0 the buffer, +0x10 the width, +0x14 the height (the last two found in step 4). The title keeps its own data from +0x80 on | 0x80 |
| Render result | nothing | 0x40 |
| Glyph parameter / open detail | the title writes them; first 16-bit words 0xfd3 and 0xfd2 | - |
| Text source | read by the title's own callback: +0x10 the text's end, +0x18 the cursor, +0x30 the default font | 0x60 |
| Writing (the text layout object) | nothing directly | 0x100 |
| Steps returned by `WritingRefersRenderStep`, `WritingLineRefersRenderStep` and per character | several fields each, read in place | pointers of the library |

**The surface is one byte per pixel**, coverage, pitch = width, in the title's own heap, cleared by
the title, then uploaded as a texture by the title. So the drawing is CPU work into ordinary memory, and
no GPU format is involved. `y` is the baseline: the title adds the layout's first float.

**The title shrinks text that does not fit**: both the texture path and the in-game path lower the pixel
size in a loop until the measured width is inside the box. A substitute font that is a little wider gives
slightly smaller text, not text cut off. Nothing similar was found for the height or the baseline.

### Which fonts

- **The set ids.** The executable holds a table of 118 names with their ids. It shows the id is a set of
  flags: the low digit is the weight (3 light, 4 regular, 5 medium, 7 bold), others add Arabic, Thai,
  Vietnamese, Hangul, the Japanese or the simplified Chinese ideographs, italic.
- **At start-up**: the title opens a set by name, `SST_STD_EUROPEAN_AR_W1G`, whose id in the table is
  **0x180700c4**. The earlier note said 0x180700c3; that id is the same set's *light* weight (the
  table's rows were read one off). The run's log will confirm it.
- **For the in-game text**, five sets opened one after the other, with no condition, whatever the
  system's language:

| Id | Name | Kept under language number |
|---|---|---|
| 0x18082444 | Japanese + Hangul, regular | 0 and 9 (opened twice) |
| 0x180cac44 | simplified Chinese with the wider ideographs, regular | 11 |
| 0x18070044 | European (Latin, Greek, Cyrillic), regular | 1 |
| 0x180804c7 | Japanese + Arabic, **bold** | 21 |

  So **the Asian fonts are needed soon after start-up even for a player in English**.
- **Fonts of the title's own**: a style in its settings file is either a system set or a file under
  `data/common/font/`. That file is opened with `sceFontOpenFontMemory`, its only call site. The font
  files' names are not in the executable, and the logs name none (only a missing debug font, which
  the title tolerates). Whether the dump has any was not checked: only the executable is on this PC.

**Corrected 2026-12-26**, after the eighth board run: these are only the sets named in the code. The title's settings file can name any of the
118, and all it names are opened at start-up, first (`research/libSceFont-spec.md`, "Which sets title I opens"). `JG2` sets, not
considered here, open as Noto under 1A. The file names seven sets, one of them Asian and light, so **Noto Sans CJK Light joins the
files**: three CJK files, 57.7 MB in place of the 39.5 below (2A, main's work), 61.3 MB with the others.

### Shaping (the String, TextSource, Writing and Character functions: 25)

**Not reached at start-up**: the first text passes 0 in the flag that chooses them (read at the call).
They run when the language is 21 (Arabic: the in-game text compares the language with 21) or
when a text's settings ask for them. The title gives a UTF-8 callback and a direction (form 0x11 or
0x12), breaks lines itself with the library's measures, and draws each glyph with the same drawing call
as above. The library must supply bidirectional levels, Arabic joining, and positions.

### Other titles (`tools/coverage.py`, `private/coverage/`)

| Titles | Functions |
|---|---|
| G | 18 + 2: 14 are title I's; 4 more: `DestroyLibrary`, `MemoryTerm`, `GetCharGlyphMetrics`, `RenderSurfaceSetScissor`. It ships its own TrueType files and also imports `OpenFontSet` |
| A, C | 2, only from the SDK module `libSceFontGsm.prx` they ship (`GraphicsDrawupFill*`, drawing text by GPU): **out of this proposal** |
| B, D, E, F, H | none found in the coverage tables |

## Facts: what the console does

| Fact | Source, strength |
|---|---|
| libSceFont is a front end; a "selector" from libSceFontFt chooses the engine | the title's calls (rank 2). That `Ft` means FreeType is an inference from the name and the next row |
| The PS4's system software contains **FreeType** (notice "1996-2022 The FreeType Project") | Sony's page "Open Source Software Used in PlayStation 4", `playstation.com/en-us/oss/ps4/freetype/`, read 2026-12-24. Strong for the PS4 |
| The same page for the PS5 does **not** list FreeType, HarfBuzz, ICU or FriBidi | `playstation.com/en-us/oss/ps5/`, read 2026-12-24. So the PS5's engine and shaper are **not known** |
| The system sets are the SST family (Latin, Greek, Cyrillic, Arabic, Thai, Vietnamese, Japanese) | the names in the title's table; Monotype's pages: SST was designed for Sony and is now sold by Monotype, with those scripts |
| Which font file supplies Hangul and simplified Chinese, the sets' metrics, hinting, error codes | **no source** |
| Public documentation of these functions | none found; the search returns only the PSP / Vita library, a different one with the same prefix |

GPL emulators were not opened for this proposal.

## 1. The font files

SST may never be shipped, and the dumps do not have it: no folder of a title on this PC holds a
system font (searched by name to six levels).

**What Ariel has.** The image ships two *pictures* of Noto Sans glyphs for the launcher and the HUD
(`shell/font/`, OFL 1.1, Latin-1, 11 + 4 fixed styles). The font files stay on the build host
(`os/br2-external/package/ariel-font`). The atlases and their look are the UI track's and are not touched.

| | Option | Coverage | Size | For / against |
|---|---|---|---|---|
| **1A** (recommended) | **Noto**: Noto Sans, Noto Sans Arabic, Noto Sans Thai, Noto Sans CJK, unchanged files | every script of the 118 sets; Japanese, Korean and Chinese forms are faces of one file | Latin / Greek / Cyrillic 0.62 MB a weight, Arabic 0.25, Thai 0.04, **CJK 19.5 MB regular, 20.1 bold** | OFL 1.1, already used and credited; one design for all scripts |
| 1B | IBM Plex Sans | the same scripts in separate files | 0.2, 0.24, Japanese 5.7, Korean 2.5, Chinese 8.5 MB, a weight | OFL 1.1; a more marked design; more files. Its glyph coverage against the sets was not checked |
| 1C | Noto without CJK now | no Japanese, Korean, Chinese | about 3.6 MB for four weights | fits the image at once, but title I opens Asian sets always, so it stops there |

**Metrics.** No free font known to have SST's widths was found, and we have no SST numbers to compare. Text
will not be in the console's exact place. The width is covered by the title's own shrinking; the
baseline and line height would be Noto's (1.069 and 0.293 of the size above and below the
baseline, read in the files). If the author later has a frame of the same screen from a console, the
two numbers per set can be corrected from it.

**A set is strict.** Ariel gives a set only the scripts in its name. A character outside it is an error,
as the title's `_` fallback expects, and is not quietly taken from another font.

**Where the files live.** The system is in RAM (`rootfs.cpio`); about 13 MiB are left under its 64 MiB
limit (`TODO/part1-phase6-image.md`). The small fonts, four weights, fit there (about 3.6 MB).
CJK (39.5 MB) does not.

| | Option | Cost |
|---|---|---|
| **2A** (recommended) | CJK as plain read-only files on the system partition (`ARIELBOOT`, 256 MiB), beside the kernel, mapped when a set is opened: only the pages used are in RAM | the partition is unmounted after boot today: it must be mounted read-only for the title; main's `os/` work |
| 2B | the squashfs already planned for the whole user space | the final form, but a larger step of its own; 2A's files move into it later unchanged |
| 2C | on `ARIEL-DATA` or `ARIEL-GAMES` | user storage: can be deleted, and is not part of the image |

**Delivery of 2A** (settled by Amendment 1; what follows is the state before it) (main, 2026-12-24; `os/` work after 0.1.0; it does
not hold steps 1 to 4, whose board runs use a RAM folder, filled by hand, removed after and named in the run's record):

- Room: enough. The partition holds the 41 MB EFI image and needs room for a second one during an update; about
  170 MB stay free (computed from the sizes, not measured).
- The updater (`ariel sync`, `ariel-update`) sends one file, the `.efi`. Files beside it would reach only a newly
  written drive, so it must carry them too, with their hashes and a version.
- The partition is FAT and any PC can write to it: the files are checked against the image's hashes before use. What
  a missing or damaged one does is to be decided then. Proposed: the set does not open and the log and the system's
  message name the file, no quiet change to the small fonts, since a set without its scripts would draw `_`
  for every Asian character with no reason shown.

**A folder for the owner's own console fonts.**

| | Option | Judgement |
|---|---|---|
| **3A** (recommended) | **No such folder now** | nothing in Ariel depends on Sony's files |
| 3B | An optional folder on the user's storage, never filled, linked or explained by Ariel | technically small (the set table points to other files). But the fonts are system software, not part of a game the user owns, so the project's "own dumps" rule does not cover them; the licence is between the user and Sony / Monotype; getting them needs a modified console; and reports would then come from two different font sets |

This is an engineering view, not legal advice.

## 2. The engine

| | Option | For | Against |
|---|---|---|---|
| **4A** (recommended) | **FreeType**, one version pinned by hash, built static and trimmed (TrueType, CFF, the smooth rasteriser), the same tarball for the image and `ariel-dev` | what Sony's PS4 uses; reads Noto's TrueType and CJK's CFF; made for damaged fonts | a new dependency. FreeType License (BSD style, credit in the documentation) or GPL-2: we choose the first, and `THIRD-PARTY.md` and the About page get a row. Buildroot has 2.13.3 and `ariel-dev` the 2.14.3 library with no headers, hence our own pinned build. Its size is to be measured in step 2 (under 1 MB expected) |
| 4B | `stb_truetype.h`, in the repository already (`tools/fontc`) | no new dependency | its author warns against untrusted fonts, and titles bring their own; no hinting |
| 4C | Our own | - | thousands of lines to equal 4A, nothing gained |

Glyphs are drawn **on the CPU into the title's buffer**, as the calls ask, on the title's thread, with the
title's memory interface for the objects Ariel makes. Unhinted, since no source says what the console does.

**Shaping, only for steps 5 and 6.** 5A (recommended): HarfBuzz ("Old MIT" licence; Buildroot 10.3.0) for
joining and positions, and SheenBidi (Apache-2.0) for the bidirectional levels. 5B: FriBidi in SheenBidi's
place (LGPL-2.1: a shared library). 5C: our own Unicode bidi and Arabic joining tables, without the fonts'
own rules.

## 3. The steps

Lines are rough: code + test. Each step has its spec (`research/libSceFont-spec.md`), a claim before it, and one control
that must fail. The answer to an argument no title uses, and any error code, is a **named stop** until a source exists.

| Step | Functions | Lines | Check and control |
|---|---|---|---|
| **1. Start-up** (6) | `MemoryInit`, `SelectLibraryFt`, `CreateLibraryWithEdition`, `SupportSystemFonts`, `SupportExternalFonts`, `AttachDeviceCacheBuffer` | 300 + 250 | the descriptor's +0x10 and +0x18, allocations through the title's interface, nothing written past 0x40 (guard bytes). Control: one field moved by 8. A headless run gets past the six calls |
| **2. Open** (9), with FreeType and the files | `SelectRendererFt`, `CreateRendererWithEdition`, `DestroyRenderer`, `BindRenderer`, `UnbindRenderer`, `OpenFontSet`, `OpenFontMemory`, `OpenFontInstance`, `CloseFont` | 550 + 350 | each of the five sets above opens; characters inside and outside each set's scripts. Control: the Arabic flag ignored |
| **3. Metrics** (9) | `SetScalePixel`, `SetEffectSlant`, `SetEffectWeight`, `SetupRenderScalePixel`, `SetupRenderEffectSlant`, `SetupRenderEffectWeight`, `GetHorizontalLayout`, `GetVerticalLayout`, `GetRenderCharGlyphMetrics` | 350 + 300 | against numbers worked out from the font's tables by a separate reader, within the rounding of FreeType's 1/64 pixel. Control: ascent and descent exchanged |
| **4. Drawing** (5) | `RenderSurfaceInit`, `GenerateCharGlyph`, `GlyphDefineAttribute`, `RenderCharGlyphImageHorizontal`, `DeleteGlyph` | 400 + 350 | glyphs against `stb_truetype`'s of the same outline (tolerance derived in the step), clipping at the four edges, guard bytes. Control: one pixel lower. Then the first text's texture, looked at by the author |
| **5. Text and characters** (14) | `TextSourceInit`, `TextSourceSetWritingForm`, `TextSourceSetDefaultFont`, `CreateString`, `DestroyString`, `StringGetTerminateCode`, `StringGetWritingForm`, `StringRefersTextCharacters`, `StringRefersRenderCharacters`, `CharacterRefersTextNext`, `CharacterGetBidiLevel`, `CharacterLooksWhiteSpace`, `CharacterGetTextFontCode`, `CharacterGetTextOrder` | 900 + 500 | levels against Unicode's `BidiCharacterTest.txt`. Control: right-to-left ignored |
| **6. Writing** (11) | `WritingInit`, `WritingRefersRenderStep`, `WritingRefersRenderStepCharacter`, `WritingGetRenderMetrics`, `CreateWritingLine`, `DestroyWritingLine`, `WritingLineWritesOrder`, `WritingLineGetOrderingSpace`, `WritingLineRefersRenderStep`, `WritingLineGetRenderMetrics`, `WritingLineClear` | 900 + 500 | glyphs and positions of mixed Arabic / Latin lines against HarfBuzz's own `hb-shape`. Control: joining off |

Six + 9 + 9 + 5 + 14 + 11 = 54. Title G's other four functions are small and join steps 1, 3 and 4 when its
track resumes. The three names not in `next-stops.md` (`WritingRefersRenderStep`, `...StepCharacter`,
`WritingGetRenderMetrics`) were confirmed by hashing.

**What stays a trap meanwhile.** After step 1, title I goes on to the text manager and stops at the first
function of step 2. Steps 2 to 4 are therefore one group for the title. After step 4, everything in
steps 5 and 6 stays a named trap: the title would stop with the system in Arabic, or at a text whose settings ask for
the writing functions. Italic and typewriter sets stop by name too.

**Ownership.** The library and its tests: the title I track. FreeType, the font files and the read-only
mount in the image: main (`os/`). The launcher's text: the UI track, unchanged.

## 4. Against the PS5

The checklist of `docs/PS5-ALIGNMENT.md`: no GNM / AGC call, no hardware state and no recorder change is involved.

- **Closest**: 4A. The calls name an `Ft` engine and the PS4 ships FreeType (strong for the PS4, an
  inference for the PS5). CPU drawing into the title's memory is what the calls say (rank 2).
- **Closest in files** would be the console's own (3B). It is refused for the reasons above, so 1A is the nearest that may be shipped.

Deviations that remain, one row each in `docs/PS5-ALIGNMENT.md` when the step lands:

1. Noto in place of SST: shapes, widths, baseline and line height differ; every screen's text looks different.
2. Glyph edges: the console's engine version, hinting, and any gamma are unknown.
3. The effect weight's scale is unknown; at 1.0 (the first text) Ariel changes nothing.
4. `SetScalePixel` is taken as the size of the font's em; not proved.
5. Arabic and mixed lines: HarfBuzz's positions, not the console's.
6. The 1 MiB device cache is accepted and checked, but what the console keeps in it is not known.

## What this proposal could not settle

- The error codes of libSceFont. Title I only tells 0 from not 0; Ariel stops by name in place of a made-up code.
- The bits of 0x52 (the external formats) and the meaning of open mode 2 and glyph attribute 0x11.
- Whether `sceFontGenerateCharGlyph` clears the glyph pointer on an error: the title uses it unchecked, so Ariel writes NULL and accepts it.
- The exact fields of the writing steps (steps 5 and 6): the offsets are readable, some meanings are not. The spec of
  those steps comes first, and `libSceFontGsm.prx`, an SDK module two dumps ship, has not been read for them.

## To decide

1. The font files: **Noto, unchanged (1A)**? Recommended: yes, regular and bold for CJK, four weights for the others.
2. Where the CJK files (39.5 MB) live: **read-only files on the system partition (2A)**, main's work, moved into the
   squashfs when that exists? Recommended: yes.
3. A folder for the owner's own console fonts: recommended **no (3A)**.
4. The engine: **FreeType, pinned and static, under the FreeType License (4A)**? Recommended: yes.
5. Shaping: **HarfBuzz and SheenBidi (5A)**, added only at step 5? Recommended: yes.
6. The order of section 3, with steps 5 and 6 **after** title I shows its first screens, their functions staying named
   traps? Recommended: yes. Arabic would stop until then.
7. Baseline and line height from Noto's own tables, corrected only if a console frame gives the real ones?
   Recommended: yes.

## Amendment 1 (2026-12-28): where the CJK files are, and how they get there

Status: **built, reviewed the same day; how the files get to a disk replaced by Amendment 2**. It carries out 1A and 2A as approved and settles
"Delivery of 2A" above. Tried in QEMU, not on the board.

### Facts

| Fact | Source |
|---|---|
| The boot partition's device is in `/run/ariel/esp-dev`; it is unmounted after the boot | `usr/lib/arielos/bringup`, step 0 |
| Who mounts it to write: `ariel-update`, the first boot's layout, the bring-up's log, PID 1 when it saves the launcher's log | `usr/bin/ariel-update`, `usr/lib/arielos/live-layout`, `bringup`, `os/init/init.c` `save_launcher_log()` |
| Linux keeps one state for a block device: a second mount that differs in read-only gets `EBUSY` | Linux 6.18.62, `fs/super.c:1700-1703` |
| A read-write FAT mount marks the volume dirty until it is unmounted or made read only | the same, `fs/fat/inode.c:817-822` |
| A title is started by the launcher as root, so it may mount | `shell/`, no `setuid` on the way |
| The three CJK files are 57.7 MB; the resident system has a 64 MiB limit | `system/libs/font_files.h`; `sdk/PROPOSAL-system-image.md`, point 4 |

### As built

- **The 12 small files** are in the image, `/system/ariel/fonts`.
- **The CJK files** are on the boot partition as `ARIEL/fonts/<name>-<first 8 digits of the SHA-256>.ttc`. The name carries the
  version, so a new system's fonts never replace those of the system that is running or kept as the way back.
- **Mounted on demand, read only, by `ariel-run`** (`system/libs/font_files.c`, `boot_open()`): when a set first needs one, on a mount
  attached to no folder (`fsopen`, `fsmount`). The mapping keeps it and the kernel ends it with the process, a killed one too. A title
  that opens no CJK set never touches the partition.
- **While somebody writes** the partition the title waits, up to 120 s, and the log says so. **While a title holds a CJK file** an update is refused
  and says to close the title. The launcher's log is still saved: PID 1 joins the read-only mount and makes it writable for that moment,
  except while an update runs (`/run/ariel/update.lock`): then the log is not saved, and the init's line says why.
- **Missing or damaged:** the file's SHA-256 is checked at its first use. The set does not open, and the log and the stop's message name the
  file. The small fonts are never used in its place.
- **A font to an existing disk** (until Amendment 2)**:** the build left `arielos-<version>.fonts` (hashes and names) and `fonts/` beside the `.efi`.
  `ariel sync` asks the board which files it has and sends only the others. On the board `usr/lib/arielos/boot-fonts` checks hashes and room (the
  system file's included), copies, reads back from the drive and renames; only then is the system file replaced. It never opens
  `EFI/BOOT`, so a failure leaves the old system starting.
- **A dropped session** (HUP, INT, PIPE, TERM) stops `boot-fonts` and `ariel-update` with their own `.NEW` files, mount and lock
  removed, so the next try is not refused. From the first rename of the system file on, `ariel-update` ignores them and ends.
- **Licences:** FreeType's hash functions carry a notice of their own (MIT), and the CJK files Adobe's copyright; both texts are in the
  image (`system/libs/LICENSE.freetype-hash`, `LICENSE.noto-fonts`).
- `ariel-run --check-fonts` opens all 15 the way a title does and names each one that fails.

### Joined with the two systems of 0.1.1 (2026-12-28)

Written above for the disk with one system file; what changed is in `os/README/boot-fonts.md`:
- the lock `/run/ariel/update.lock` is 0.1.1's, `flock` on a file that stays (a folder only on a 0.1.0 system), and PID 1 asks for it
  instead of looking whether it exists;
- there is no swap of `BOOTX64.EFI` any more: signals are ignored from the writing of the new system's entry on, and in the move from
  0.1.0's layout;
- a new system's try counter is written although a title holds the partition, as the launcher's log is.

### Rejected

| Alternative | Why |
|---|---|
| Mounted read only from the boot on | every writer above would get `EBUSY` at all times, the system update's too |
| Held read-write, shown read only to the title | the FAT stays marked dirty for the whole session, and an update's read-back would come from memory, not from the drive |
| A loop device over the partition | two views of one FAT: a writer's changes are not seen, or are read half made |
| Copied to RAM | 57.7 MB in every session, against 2A |
| A partition of its own | existing disks would need a new layout |
| Plain names, replaced in place | the running system would find the next one's fonts and refuse them |

## Amendment 2 (2026-12-28): the CJK files travel in the system's file

Status: **the approach approved by the author on 2026-12-28** (`docs/DECISIONS.md`, "A console with no network is never kept from using
ArielOS"); built the same day, tried in QEMU, not on the board. It replaces "A font to an existing disk" and "A dropped session" of
Amendment 1 (the `.fonts` list, `fonts/` and what `ariel sync` sent with them are gone); where a title finds the files stays as it was. How it works and
what was measured: `os/README/boot-fonts.md`.

### Facts

| Fact | Source |
|---|---|
| 0.1.1's updater takes a file up to 2 GiB and only the manifest's known keys: one bigger `.efi` passes, a second file does not | `shell/update_manifest.h`, `UM_SIZE_MAX` |
| What stays in RAM of the initramfs is limited to 64 MiB, about an eighth of the system's 500 MiB budget: past it the user space moves to a squashfs, two files per system. It was at 57.5 | `sdk/PROPOSAL-system-image.md`, point 4; `os/image/check-image.py` |
| The initramfs is compressed with gzip, and again inside the kernel (gzip): wasted on an xz stream | the kernel's `.config`: `CONFIG_INITRAMFS_COMPRESSION_GZIP`, `CONFIG_KERNEL_GZIP` |
| The loader gives the firmware a path; the firmware reads the whole file into a buffer, copies the program's sections out of it and frees it | `research/system-update-loader.md`, `image_start`; EDK2 stable202405, `MdeModulePkg/Core/Dxe/Image/Image.c:1248-1257, 1475-1476`; the board's own firmware is not EDK2's build: to be seen there |
| The kernel's length is in its header, `(setup_sects + 1) * 512 + syssize * 16` | Linux 6.18.62, `Documentation/arch/x86/boot.rst`; equal to the file's size in two builds |
| The image's busybox unpacks xz; `xz -9e` saves 1 % over `-6` and asks for 64 MiB of memory, not 8 | measured, 2026-12-28 |

### Options

| | What | For | Against |
|---|---|---|---|
| **A, built** | xz streams after the kernel in the `.efi`; the system reads them from its own file on the boot partition | no RAM at any start; nothing to give back; not in the initramfs's 64 MiB | 33.2 MB more for the firmware to read at every start |
| B | xz files in the initramfs, removed once written | needs no file of its own on the partition | 33.2 MB of RAM until then, unpacked at every start; 91 MiB against the limit of 64, met only by not counting them |
| C | not compressed, after the kernel, mapped by the title from there: never written elsewhere | no writing, no copy; the partition holds 11 MB less with two systems | 24.5 MB more in every download and at every start; not what was approved |
| D | an EFI section of the `.efi` | the usual way to carry data | the firmware loads sections into RAM |

When the partition cannot take them they are unpacked to `/run/ariel/fonts`: the 57.7 MB of RAM that 2A avoids, for that start only, so
that a title is not stopped by a full drive.

# Proposal: speed options in titles, chosen by the user (2026-12-27)

Status: **approved 2026-12-27** (the author: "Tudo aprovado, documente esse plano com as decisões"): all the recommended options,
"Decided" below. Step 1 done the same day. The rows and pages are the UI track's (the author, the same day: "as alterações de UI
devem ser delegadas a trilha apropriada"); this work gives it the state, the rules and the contract.

An option here makes a title cheaper to draw by changing how the title itself runs. It is a deviation from the PS5:
the user asks for it, per title, and it is off by default. The title's files on the disk are never changed.

## Facts (with sources)

B = the board, C = Ariel's code, S = static reading of title I.

| Fact | Source |
|---|---|
| Title I draws its scene at 3840x2160 and the GPU's time holds its frame rate in open areas | B, `TODO/part3-title-i.md`, 2026-12-27 |
| Its own data files, asking for 1920x1080, change nothing; the size is a constant of its start-up code | B for the first, S for the second |
| With seven bytes of its code changed in memory it draws the scene at 1920x1080 and still shows 3840x2160 buffers | B, a dumped command buffer: 38 draws at 1920x1080, one at 3840x2160 |
| Finding the seven bytes took one static reading and two runs that stopped in the title's code | B |
| The loader reads the executable into memory and copies each segment before it sets the pages' protection, so bytes can be changed there with no write to the disk | C, `system/loader/image.c` `ps5_image_open`, `system/loader/module.c:136` and `:493` |
| A per-title file of the user's options exists, with one option (the frame-rate cap); lines it does not know are kept | C, `shell/launcher/title_options.h`, `sdk/PROPOSAL-frame-rate-cap.md` 2A |
| shadPS4 keeps a patch as data: an XML file per game with its title ids and, for each named patch, the author, the version of the game it is for and a list of typed writes (address, value) | https://github.com/shadps4-emu/ps4_cheats, README, read 2026-12-27 (facts only) |
| PCSX2 ships its patches with its builds from a repository of their own, apart from the emulator's code | https://github.com/PCSX2/pcsx2_patches, README, read 2026-12-27 |
| Title I's executable is 73,111,102 bytes: that is what a hash at the start has to read. The time is not measured | the file |
| Ariel has its own JSON reader with a size-bounded tree and an error with the place in the text; it has no YAML reader | C, `system/libs/json_read.h`; a search of the repository, 2026-12-27 |
| In title I the 1920x1080 path takes its width and height from 32-bit numbers inside instructions: the geometry targets, the main targets and the lighting's tile counts, a pair each. Other places with 1920 or 1080 were seen and not read | S |
| A title's Options on its page and the Home menu over the running title both exist and already show the frame-rate cap; the title keeps running while the menu is open; the menu's values reach it through a shared page | `PRODUCT.md` "A title's own settings"; `sdk/PROPOSAL-home-menu-over-title.md` 3A; C, `system/libs/frame_ring.h` |
| The launcher passes an option to a title on `ariel-run`'s command line | C, the same proposal, 3A |

**What the test measured**, 36 CUs, 1500 MHz:

| | 3840x2160 | 1920x1080 |
|---|---|---|
| Still scene, headless, GPU ms a frame, p50 / p99 | 12.25 / 13.58 | 4.16 / 5.76 |
| The author's play: samples under 58 fps | 32.2 % (479 s) | 6.8 % (302 s) |
| The author's play: samples under 50 fps | 15.0 % | 0.4 % |

The first minute is left out of the play rows. The two plays did not follow the same route and the first one includes a
test of a 30 fps cap, so those rows show a direction, not an exact gain. In the still scene both runs show 60 fps. The
author's verdict on the picture: "praticamente perfeita". No screenshots were compared.

**Step 1, the same day**: by code changes alone, the scene files as they are, the same still scene, 84 s each, no trap and no new
GPU message in the kernel log. The changes are to the size constants and the lighting's tile counts besides the seven bytes:

| Scene | Bytes changed | GPU ms a frame, p50 / p99 | Main targets in a dumped command buffer |
|---|---|---|---|
| 3840x2160, the control | 0 | 12.21 / 13.44 | 39 draws at 3840x2160 |
| 2560x1440 | 22 | 6.29 / 7.63 | 38 at 2560x1440, the smaller ones at a half, a quarter and so on |
| 1920x1080 | 11 | 4.16 / 5.67 | 38 at 1920x1080, the same |

The author played 559 s at 1440p, 1500 MHz: "a perfeição entre FPS e qualidade"; 13.5 % of the samples under 58 fps, 0.6 % under 50. Two history textures of the title stay 1920x1080 at every size (S).

## What this cannot be

- **One switch for every title.** Each title makes its own render targets and descriptors. Ariel does not know which of
  them may shrink, and shrinking a wrong one breaks the picture. Each title needs its own entry, found and tested.
- **A gain where the CPU holds the frame rate.** Each entry starts from a measurement of what holds that title.
- **A replacement for what is already general**: the clock, the WGP map and the frame-rate cap.

## The model

A title's Options page has two parts:

1. **General**: works with every title and needs no file. The frame-rate cap today; a clock or a compute-unit count per title later.
2. **For this title**: what that title's **option file** describes. No file, or none for this version of the title: the part is not shown.

Ariel's code knows only the format and a short list of operations. **A new title is a new file, with no change to the
loader, the launcher or the page.** The page is built from the file: each option gives a row, its name, its explanation
and its choices.

A file, with made-up values:

```json
{
  "format": 1,
  "revision": 3,
  "title": "PPSA00000",
  "versions": [
    {
      "game": ["1.12", "1.13 - 2.0", "2.1.x"],
      "modules": [{ "eboot.bin": "<sha256>" }, { "eboot.bin": "<another sha256>" }],
      "options": [
        {
          "id": "render-size",
          "name": "Render resolution",
          "category": "Resolution",
          "about": "Draws the scene in fewer pixels. The picture is less sharp.",
          "kind": "speed",
          "applies": "start",
          "tested": { "date": "2026-12-27", "ariel": "0.1.1" },
          "default": "original",
          "choices": [
            { "id": "original", "name": "Original", "set": null },
            { "id": "1080p", "name": "1080p", "set": { "w": 1920, "h": 1080 } },
            { "id": "1440p", "name": "1440p", "set": { "w": 2560, "h": 1440 } }
          ],
          "writes": [
            { "module": "eboot.bin", "at": "0x1234", "bytes": "00" },
            { "module": "eboot.bin", "at": "0x5678", "value": "w", "as": "u32" },
            { "module": "eboot.bin", "at": "0x567e", "value": "h", "as": "u32" }
          ]
        }
      ]
    }
  ]
}
```

- **Several versions of a title**: one entry of `versions` for each; only the one whose hashes match is used. An entry may be for
  several executables that take the same writes: `modules` is then a list of complete sets, and every module of one set has to
  match. No two sets of a file may match the same modules, whatever their `game` says.
- **`game`**: the versions of the title an entry is for, or one option of it (the next section). Optional.
- **`category`**: the text the patch's author groups an option under ("Shadows"), 63 bytes on one line. Optional; without it the page
  shows the kind. The categories' order is the order they first appear in the file.
- **Several options in one title**: each is chosen by itself. Two active options that write the same byte are refused by name.
- **Writes**: fixed `bytes`, or a `value` of the choice written as `u8`, `u16`, `u32` or `f32`. `"set": null` writes nothing. Another
  operation is added when a title needs it and a test covers it.
- **All or nothing**: every write of an option is checked before the first one is made.
- **The user's choice** goes in the options file that exists, one line: `<titleId> render-size 1080p`. The option files themselves are
  never written.

### How many

A title has as many options as its file gives, and the player sees them as **Patches**. The versions of a title, the options of a
version, the writes of an option and the options active at once have no limit of their own: the file's text bounds them.

| What still has a limit | Limit | Why |
|---|---|---|
| The file | 16 MiB, refused as `size` | Only a guard: a damaged file would be read whole into memory. 5000 options of 20 writes are about 7 MB, title I's file 2 KB |
| An id, a name, a text, one write | 31 characters, 63 bytes, 1023 bytes, 64 bytes | One field |
| A range | 256 values, up to 100000 | One field |
| Choices of an option | 2 to 32 | The player steps through them one by one |
| Modules of one set | 8 | Each is a whole file to hash at the title's start |
| Values of a choice, old ids of one option or choice | 16, 8 | Short lists inside one item |
| Nesting of the JSON | 32 levels | The reader calls itself for each level |
| `--title-option` arguments | the system's own: 2 MiB for the command line with the usual 8 MiB stack, about 41,000 options of 18 characters or 21,000 of 64 (measured in the build container) | Linux |

Ids, overlaps, versions and relocations are judged by sorting, not each against each. For versions the time also grows with the
number of different lists of module names, one or two in a real file: a file where every version names other modules is compared
as pairs. 40000 versions with one `eboot.bin`, told apart by a second module, take the runtime's reader under a second. On the PC, 5000 options of 20 writes, all
chosen, take the runtime's reader about 0.3 s and the checker about 3 s, process start and printing included; the board is not measured.

### Which versions of the title (`game`)

A list of texts, compared by number with `contentVersion` in the title's `param.json` (`01.006.000` is 1.6):

| Item | Takes | Does not take |
|---|---|---|
| `"1.12"` | 01.012.000 | 01.012.001, 01.120.000 |
| `"1.13 - 2.0"` | 01.013.000 to 02.000.000, both included | 01.012.999, 02.000.001 |
| `"1.2.x"` | 01.002.000 to 01.002.999 | 01.003.000 |
| `"1.x"` | 01.000.000 to 01.999.999 | 02.000.000 |

- One to three numbers; a missing one is 0, **at a range's end too**: "2.0" is 2.0.0, as in a single item, so one text is one
  version everywhere and a later 2.0.1 is not promised by a file that never named it. All of 2.0: `"1.13 - 2.0.999"`.
- **The hash always has to match.** With `game`, the version has to match too; without it the hash decides alone. A title with no
  `contentVersion`, or one not written NN.NNN.NNN, matches no `game`.
- **`param.json` is read by one rule, in the loader and in the checker**: at most 65535 bytes of JSON (RFC 8259) nested at most 32
  levels, where a UTF-8 byte order mark at the start is skipped and the bytes inside a text are not judged as UTF-8; a file outside
  the rule (`NaN`, a comma too many) gives no version, and the line says what is wrong with it.
- An option's `game` narrows its entry's: both have to match, and each of its items has to be inside the entry's list.
- What does not match is not applied and says so by name, with the title's version; the rest of the file is not touched by it.

| Refused, the whole file | Name |
|---|---|
| Text of another form: `"v1.2"`, `"1.2-1.3"` (one space on each side of the dash), `"1.2.x - 1.4"`, a fourth number | `game` |
| A range that does not go up: `"2.0 - 1.13"`, `"1.2 - 1.2"` | `game-range` |
| Two items with a version in common, one covering the other or not | `game-overlap` |
| An option's item outside its entry's list | `game-outside` |
| An empty list | `count` |

### Customizable options

Three kinds of row, all from the same writes:

| Row | In the file | Example |
|---|---|---|
| Choices | `choices`, as above | 1080p, 1440p, Original |
| On / off | `choices` with two entries | Motion blur |
| A number | `"range": { "min": 50, "max": 100, "step": 5 }` in place of `choices`, and values worked out from it | Render scale 75 % |

- For a number, a value is a product with a rounding, `{ "of": 3840, "percent": true, "multiple": 8 }`, and nothing more: no formulas or scripts
  in a file. The checker tries every step of the range.
- **Only what was tested is offered.** A range is allowed when its two ends and a middle value passed on the board.
- **Title I**: 1440p runs, because the size is a plain number in its code and the smaller targets follow it (step 1).
- **A resolution that follows the GPU's load by itself** is another thing. Title I has code for it, used only in its headset mode,
  and it moves between two sizes made at the start. It is a study of its own, not part of this proposal.

### Changing an option while the title runs

`applies` says when a change counts:

- `start`: at the title's next start. Everything that decides the size of memory or targets, title I's resolution included.
- `live`: at once. Allowed only for a value in the title's **data**, aligned, of 1, 2 or 4 bytes, so that no thread can read half of
  it. Never for code, which other threads may be running. The runtime makes the write; it keeps the value it found and puts
  it back when the user returns to the default. The checker refuses a `live` option that breaks these rules.

The file says it per option, and the author's test covers the change in both directions during play.

### Where the user finds it

- **Library, the title's page, Options**: all options of the title.
- **The Home menu over the running title**: the same options. A `live` one changes at once; a `start` one can be chosen there too and
  says "At the next start".

Both are places the frame-rate cap already uses. The rows and their words are the UI track's.

### Versions and migrations

Four things change over time, each with its own answer:

| What changes | Mark | Answer |
|---|---|---|
| The title, by an update | the hash, and `game` where the file gives it | An entry for the new executable, or its hash as one more set of an entry whose writes are the same. Until then nothing is applied, said by name |
| The format | `format`, a whole number | The files and the reader ship together, so the reader knows only the current format. When it changes, `tools/title_options.py migrate` rewrites every file, one step per number (1 to 2, 2 to 3), each step with a test. A file of another format is refused by name |
| A file's content | `revision`, raised at every change | Printed in the log and in error reports with the active options |
| An option or a choice that gets another name, or goes away | `"was": ["old-id"]` in the option or the choice | The user's saved choice follows to the new name at the launcher's start. A choice that no longer exists returns to the default, said in the log. An id is never used again for something else |

If a user's folder is opened one day, its files may be older than the reader. The same steps would then run on the board;
nothing in the files has to change for that.

## Options

### 1. Where the option files come from

| | Form | For | Against |
|---|---|---|---|
| **A** (recommended) | **Shipped with Ariel**, one file per title in the repository and in the image; then, as a later step, a folder of the user's own | Every file shipped was tested on the board; the same format opens to users with no rework | At first a new file arrives with an update of Ariel |
| B | The user's folder from the first version | Anyone can add a title at once | A file can change a title's code in any way; needs its warning, its mark in error reports and its rules first |
| C | A table in Ariel's code | Least work for one title | Does not scale: each title changes the program |

### 1b. The files' format

| | Format | For | Against |
|---|---|---|---|
| **A** (recommended) | **JSON** | Ariel already has a tested reader; nested lists (versions, options, choices, writes) are natural; one meaning per text; Python reads and writes it, so migrations are simple | No comments, so notes go in a `notes` field; addresses are text (`"0x1234"`) |
| B | YAML | The easiest to read and to write by hand; comments | No reader in Ariel: a new library or a large one of our own; the same text can mean different things (an unquoted `no` or `010`) |
| C | Lines of text, as in the first draft | Short; comments | A format and a reader of our own; nesting and migrations are harder |

### 2. When the executable is not one that was tested

**A (recommended)**: that part of the page is not shown, a choice kept from before is not applied, and the log says so by
name. An update moves a title's code, so a guess could change the wrong bytes. B: search for a pattern of bytes; it covers
more versions, less certainly, and the format can take it later as another operation.

### 3. What is published

**A (recommended)**: the hash, the addresses and our new values, never the title's own bytes. B: keep the files out of the
public repository.

### 4. Title I's data files

The test also changed the title's scene files in RAM. **A (recommended)**: first find out whether that is needed at all; by the
static reading they now only set the lighting's tile counts. B: add an operation for data files now.

### 5. When a change takes effect

**A (recommended)**: what each option's `applies` says: `start` for all, `live` only for aligned data values (the model, above).
B: only at the next start.

### 6. Kinds of option

**A (recommended)**: `speed` and `picture` only; trophies and saves work as always. An option that changes the game's rules
(damage, money) is a cheat and is refused by the checker. B: allow cheats, with trophies off.

## How a title gets its file

1. Measure what holds its frame rate. If it is not the GPU, a lower resolution will not help.
2. Find the place by reading the code; write the file.
3. A checker on the PC, `tools/title_options.py`, reads the file against the title's own copy: the hash, each address inside
   its module, overlaps, the kind. It prints the bytes there now, for the author's eyes only.
4. One headless run with the option off and one on: the sizes in a dumped command buffer and the GPU's time.
5. The author's play. Only then the file is shipped, with its `tested` line.

## Steps

1. **Done 2026-12-27**: title I without the changed scene files, and at 1440p (the table above). The author played both sizes.
2. **Done 2026-12-27**: the format's reader and the checker, with tests; a file with an error is refused whole, by name; an option that
   does not fit the title's modules is left out alone.
3. The loader: the hash and the writes, before the pages are protected (`module.c:493`). A made-up executable as the test; controls: a
   wrong hash, an address outside the module, two choices on one byte, every option at its first choice (memory equal to
   the file's, byte for byte). The hash's time measured on the board; it is only paid when an option is on.
4. The stored choice and the launcher's argument, on top of the frame-rate cap's code.
5. The contract for the UI track (the list of rows the page is built from), then its page.
6. Title I's file on the board: headless with the option on and off, then the author's play.
7. The deviation's row in `docs/PS5-ALIGNMENT.md`; the active options in the log and in error reports.
8. A second title, to prove the model: it must need a new file and nothing else.
9. `live` options: the shared page's word, the runtime's write and its way back, with the first title that has one.
10. Later, by its own decision: the user's folder.

## Step 3 as built (2026-12-27, review PASS, on the board with 1440p)

- **Use**: `ariel-run --title-option <option id>=<value>`, repeatable. The files are read from `title-options/` beside the
  program (`/proc/self/exe`); `--title-option-dir` names another folder (tests). Without the argument nothing is read or hashed.
- **Delivered with the system** (2026-12-28): the image installs `title-options/` beside `ariel-run`
  (`os/br2-external/package/ariel-run/ariel-run.mk`), the image check compares every file, and `ariel hot` swaps and restores the
  folder with the program. On an older image an option says "there is no option file" unless `--title-option-dir` is given.
- **Order** (`system/loader/option_load.c`): every start module is read and copied; the option file; the SHA-256 of every module it
  names, the ones the title loads later included; the version; every check of every write; the writes; then the relocations and the
  pages' protection. At the default no module is hashed. A call at a later place applies nothing: each module says how far it is
  (`module.h`, `stage`), and a relocated or protected one refuses every option by name.
- **All or nothing is per option**: a refused option leaves the title and the other options as they are, and never stops the
  title's start. An applied one cannot make a later check of the loader fail (next point). Ariel still reads two things of the title
  after it, for the title: the first values of its thread-local data and its unwind tables; an option may change them. What the title does with its changed
  code or data is what the board run and the author's play test.
- **Refused by name**: a write on the 8 bytes of a relocation or on the dynamic, symbol, string or relocation tables; a write on the
  process parameters (the load check refuses a title without their size and magic); a write in a
  module the title loads later (it could fail after the others were changed); a `live` option, until step 9. The checker
  refuses all but the last as well. A title id in `param.json` that is not four letters and five digits has no option file.
- **The second `libc.prx`** that stands in for a system library is not changed.
- **The log**: an `[option]` line for each option, with the file's revision, or why it is not applied, and the hash's time. The lines are
  repeated at the end of the run (the summary, a trap, a stop, a fault), so an error report that keeps only the log's end has them.
  All of them, however many: the text is made once, at the start, in memory of its own size.
- **Title I on the PC**, loaded and not run: 22 bytes of memory differ from the plain load at 1440p, 11 at 1080p, 0 at the default. The hash
  of its 73,111,102 bytes took 147 to 187 ms there; the board's time is not measured.
- **The reader** is now `system/loader/option_file.[ch]`.

## Step 3b as built (2026-12-27, review PASS, not run on the board)

- `game`, several sets in `modules`, and `category`, in both readers (`system/loader/option_file.[ch]`, `tools/title_options.py`).
  `format` stays 1: nothing has been released. Title I's file is as it was: it has no `game`, so its hash decides alone.
- **The loader** reads `contentVersion` after the hash matched, at the top level of `param.json` only. An `[option]` line for another
  version: `not applied: game-version: option <id> is for other versions of the title: the title is 01.006.000`; for a whole
  entry, `the file's version 1 is for other versions ...`.
- **The checker** with `--title-dir` refuses an entry that is for other versions of that title, and only names such an option: its
  writes are not judged against this executable.
- Two entries for one executable are refused even when their `game` lists are apart: use one entry, and `game` on its options.
- A file over the limit is refused as `size` by the loader too.

## Step 4 as built (2026-12-27, review PASS, not run on the board)

- **The rows and the rules**: `shell/launcher/title_tune.h`. **Which entry is the title's**: `title_tune_look.h`. The functions are in
  `sdk/CONTRACT-title-options-ui.md`. The option files are read by the runtime's own reader, from `title-options/` beside the program of
  `titles.conf`'s `game =` line, so the launcher links OpenSSL's libcrypto (already in the image).
- **The look** is a job of `slow_io.h`, one title at a time, asked for after each read of the library, at a start, and by the UI when a
  page opens. A title without an option file is not touched. While a title is open only its own look starts.
- **The hashes are kept** in `ariel-title-hashes` beside the choices' file, by path, size, mtime and ctime: a changed or replaced
  executable is hashed again when next asked for. What the launcher finds decides what is shown; the runtime hashes again at the start.
- **The choices' file** has no 64 KiB limit any more; the guard against a damaged file is 16 MiB. At the look old names (`was`) are
  rewritten, a value that is gone returns to the default with a line in the log, and lines of other versions' options stay.
- **Saving**: a change is in memory at once and on the disk after 1 s without another, at a title's start, when the UI closes the screen,
  and at the launcher's end. A power cut loses the last second's changes, not the file.
- **The start**: `--title-option <id>=<value>` for each choice that is not the default, before the cap and the folder. Before the version is
  known, or for a version with no entry, the stored lines are passed as they are and the runtime judges them. The words have no limit but the system's.
- **An updated title**: the version already told of is a line `<titleId> patches_told ...` of the choices' file (its form: step 4b).
- **Not built in this step**: which options the last start applied (step 4b, below).
- **On the PC**: title I's executable, 73,111,102 bytes, looked at in 380 ms and in 3 ms the second time; 5000 options: 5 ms at most
  in one turn of the menu. The board is not measured.

## Step 4b as built (2026-12-27, review PASS, on the board from the command line only)

- **What became of each option at the last start** reaches the launcher. It makes a memory file (`memfd`) when a start has
  options, and the title's process inherits it, its number in `ARIEL_OPTION_FD`, as `ARIEL_PERF_FD`. `option_load.c` writes it once, after
  the options are judged and before any code of the title runs: a line `<id> <code>` for each option asked for (0 applied, else
  `enum optf_code`), then `# <lines> <number of codes>`. The format has one writer and one reader, in `option_file.c`.
- **Unknown, never applied**: a file that is missing, short, cut, damaged, with another number of lines than was asked for, or of a
  runtime with another number of codes says nothing. The new codes are the loader's own reasons: no such option, the default, asked twice, `live`,
  not tested, no file, not readable, no title id, too late. A file refused whole gives its code to every option.
- **The title finds nothing**: the runtime closes the descriptor and removes the variable, options or not. Without the variable
  it behaves as before; one that names anything but the launcher's memory file is named in the log, what it names is left
  as it is, and the start goes on. A stale number could name `ariel-run`'s own output under `--log`. The file is known by its link in `/proc/self/fd`,
  `/memfd:ariel-options (deleted)` (memfd_create(2); the kernel's `fs/d_path.c` `simple_dname`). `F_GET_SEALS` was not enough: it fails with
  EINVAL for a disk's file and for a pipe, but succeeds for every file on a tmpfs and every other memfd (`mm/memfd.c` `memfd_file_seals_ptr`).
- **The launcher reads it** in `title_tune_turn`: the file's size once a turn until the text is whole, and a last time when the title
  has ended. It is kept with that title until its next start or another folder, in memory only.
- **An updated title** is now one whose own files changed. While a choice applies, the line `<titleId> patches_for <what it is>` keeps the
  `contentVersion` and, for each module the file names (the first 32), 16 digits of its name's SHA-256 and 32 of its own. Later only what is
  known both times is compared. An option file that lost the version or names one more module is no update; nothing in common, or
  nothing kept, is "not known": 0. `patches_told` has the same form and the same comparison.
- **An open title with no id** (a `titles.conf` program) also keeps other titles' looks from starting.
- **A title asked for in another folder**: its rows' texts are freed at the next turn, as promised, not at once.
- **A choices' file that could not be read at the start** is never written over. `title_opts_save` says so in its note (before, it said "not the
  default library"), and `title_tune_save_failed` tells it once, at the first change. Memory only on purpose (`--games`) is still no failed save.
- **A row says that it is a range**, with its low, high and step (`title_tune_row`, asked for by the UI track).
- **`contentVersion`** is read out of `param.json` by one function, `title_options_param`.
- **Tests**: 21 more controls of `title_tune_test` (16 to 36) and 5 of the loader (12 to 16), each seen by its own check; and
  `tools/title_option_answer_test.py` (`make -C shell check-title-answer`): the launcher's code starts a real `ariel-run` on a made-up title in
  9 ways. `title_options_test.py` wants a case for each error name of the parser, and for the loader's nine one in the loader's test.
  The fsync check sees that the whole `.tmp` is given to `fsync` before its new name, not what a disk does with it.

## Not known

- The picture against 3840x2160 in every level: the author played 302 s. Other places in the title may still expect the 4K
  pipeline; three were found and changed.
- Any size other than the two tried.
- Whether other titles have a lower size built in, as this one does. A title without one may have no cheap entry.

## Decided

- 2026-12-27, the author: only the known, tested option files, fixed, shipped with Ariel ("Vamos deixar esses patches conhecidos de
  forma fixa por enquanto"): 1A. No user's folder for now.
- 2026-12-27, the author, in the UI session: no fixed number of patches per title; the player-facing name is Patches.
- The same day: the files live in this repository with the titles' real ids and hashes ("Isso está permitido para os arquivos
  de patches"): 3A, `system/title-options/<titleId>`. For these files only: the documents still name titles by letter.
- The same day: the files carry a version that allows migrations; the options are reached from the Library and from the menu over
  the running title, there for what can change at once.

- The same day: `game` on an entry or an option, the hash still deciding, several executables in one entry (`docs/DECISIONS.md`).
- The same day, the author, through the UI session: an optional `category` on an option, written by the patch's author.

Approved together, the same day:

- **1b-A**: JSON.
- **2A**: another version of the title: not applied, said by name.
- **4A**: title I's data files: try without them first.
- **5A**: `start` for all, `live` only for aligned data values.
- **6A**: speed and picture; no cheats.
- **Customizable options**: choices, on / off and a tested range, no formulas (the model, above).
- **Versions**: `format`, `revision` and `was` (the model, above).
- **When**: after 0.1.1.

# Title patches: how they work

A **patch** changes how one title runs, for example the size it draws its scene at. The player sees "Patches" and picks a value.
In the code, the files and the command line the same thing is an **option**.

This page is for a contributor who adds or changes a patch, and for a developer who must know the parts. The reasons and the
decisions are in [`sdk/PROPOSAL-title-speed-options.md`](../sdk/PROPOSAL-title-speed-options.md); the functions the screens use are in
[`sdk/CONTRACT-title-options-ui.md`](../sdk/CONTRACT-title-options-ui.md).

## Status (2026-12-28)

| Part | State |
|---|---|
| File format, checker, loader | Built. Three titles' patches were applied on the board, started from the launcher. The change of size was seen in a dump for one of them; for the other two it is not measured |
| Rows, stored choice, start from the launcher | Built, and used on the board |
| Screens | Built, and used on the board. The title page could not keep a patch's last value: fixed there on 2026-12-28 |
| Option files in the system image | Built (2026-12-28), checked in QEMU, not yet on the board. The image has them beside `ariel-run`; `ariel hot` swaps and restores them with it |
| Patches that change while the title runs (`live`) | The format has them; the runtime refuses them |

## What a patch is, and is not

- **Memory only.** Ariel changes its copy of the title in memory. The title's files on the disk are never written.
- **Off by default.** Every patch starts at its default, and the default writes nothing.
- **Only for the exact executable tested.** The SHA-256 of the title's modules must match. A version number alone is never enough.
- **Whole or not at all.** All writes of a patch are checked before the first is made. A refused patch does not stop the title.
- **No original bytes published.** A file holds hashes, addresses and new values, never the bytes that were there.
- **Not a PS5 feature, and not a general switch.** It is a deviation the player asks for. Each title needs its own file, found and tested. A lower resolution helps only when the GPU holds the frame rate.
- **Not cheats.** A patch is for speed or picture. This is a rule for review: a tool cannot see what a write means to the game.

## From the file to the title

```
 system/title-options/<title id>.json
      |                        |
      v                        v
 launcher: rows, choice -- --title-option ID=VALUE --> ariel-run: hash, version, checks
      ^                                                   |
      |                                                   v
      +---- the result of each patch ---- writes in memory, relocations, page protection
                                                          |
                                                          v
                                                    the title runs
```

1. **The launcher looks** at the title in a background job (`shell/launcher/title_tune_look.h`). It reads the option file, hashes the
   modules the file names and picks the entry that matches. Hashes are kept, so an unchanged module is not hashed again.
2. **The player chooses.** The rules and the stored value are in `shell/launcher/title_tune.h`.
3. **The start.** The launcher adds one `--title-option` for each value that is not the default.
4. **The runtime judges again** (`system/loader/option_load.c`). It has the last word. It reads the title's start modules into memory and
   reads the option file. If a value differs from its default, it hashes every module the file names and finds the entry. Then it checks every write.
5. **The writes** come before the relocations and the page protection, so before any code of the title runs.
6. **The answer.** Each option gets an `[option]` line in the log, repeated at the end of the run. The launcher gets the same
   result through a memory file (`ARIEL_OPTION_FD`). The title can see neither the variable nor the file.

Two readers hold the same file rules: `system/loader/option_file.[ch]` (runtime and launcher) and `tools/title_options.py` (PC). A test
compares them. Change both together.

## The file format

One JSON file for each title, named `<title id>.json`, ASCII only. An unknown key refuses the whole file. This example is **made up**: the
id, hashes, addresses, sizes and test notes are not real.

```json
{
  "format": 1, "revision": 3, "title": "PPSA00000",
  "versions": [
    {
      "game": ["1.0", "1.1.x", "1.2 - 1.4"],
      "modules": [
        { "eboot.bin": "1111111111111111111111111111111111111111111111111111111111111111" },
        { "eboot.bin": "2222222222222222222222222222222222222222222222222222222222222222" }
      ],
      "options": [
        {
          "id": "render-size", "was": ["resolution"], "name": "Render resolution", "category": "Resolution",
          "about": "Draws the scene in fewer pixels. The picture is less sharp and the GPU has less work.",
          "kind": "speed", "applies": "start",
          "tested": { "date": "2026-01-31", "ariel": "0.1.1 abcdef12" },
          "notes": "Both sizes: one still scene, headless, 60 s, then 20 minutes of play. Level 2 was not visited.",
          "default": "original",
          "choices": [
            { "id": "original", "name": "Original", "set": null },
            { "id": "1440p", "name": "1440p", "set": { "w": 2560, "h": 1440 } },
            { "id": "1080p", "name": "1080p", "set": { "w": 1920, "h": 1080 } }
          ],
          "writes": [
            { "module": "eboot.bin", "at": "0x1000", "bytes": "00" },
            { "module": "eboot.bin", "at": "0x1010", "value": "w", "as": "u32" },
            { "module": "eboot.bin", "at": "0x1014", "value": "h", "as": "u32" }
          ]
        },
        {
          "id": "shadow-size", "name": "Shadow size", "category": "Shadows",
          "about": "The size of the shadow maps, in percent.",
          "kind": "picture", "applies": "start", "game": ["1.2 - 1.4"],
          "tested": { "date": "2026-01-31", "ariel": "0.1.1 abcdef12" },
          "notes": "50, 75 and 95 on version 1.3, the same scene and play as above.",
          "default": 100, "range": { "min": 50, "max": 100, "step": 5 },
          "writes": [
            { "module": "eboot.bin", "at": "0x2000", "value": { "of": 4096, "percent": true, "multiple": 8 }, "as": "u32" }
          ]
        }
      ]
    },
    {
      "modules": { "eboot.bin": "3333333333333333333333333333333333333333333333333333333333333333" },
      "options": [
        {
          "id": "motion-blur", "name": "Motion blur", "about": "Turns the motion blur off.",
          "kind": "picture", "applies": "start", "tested": { "date": "2026-02-10", "ariel": "0.1.1 abcdef12" },
          "default": "on", "choices": [{ "id": "on", "name": "On", "set": null }, { "id": "off", "name": "Off", "set": {} }],
          "writes": [{ "module": "eboot.bin", "at": "0x3000", "bytes": "9090" }]
        }
      ]
    }
  ]
}
```

### The keys

| Key | Meaning |
|---|---|
| `format` | The format's number, 1 today. Another number refuses the file |
| `revision` | The number of this file's content, from 1. Raise it at every change; it is in the log |
| `versions` | One entry for each group of executables that takes the same writes at the same addresses |
| `modules` | One set of module names and SHA-256, or a list of sets, one for each executable. Every module of one set must match |
| `game` | Optional, on an entry or an option: the title's versions it is for (below) |
| `id` | The stored name: `a-z`, `0-9` and `-`, up to 31 characters. Never use an old one again for something else |
| `was` | Old ids of an option or a choice. A stored choice follows to the new id |
| `name`, `about` | What the player reads, in English |
| `kind`, `category` | `speed` or `picture`; and, optional, the group on the screen. Without a category the screen shows Speed or Picture |
| `applies` | `start`. `live` is read but not applied yet |
| `tested` | `date` and `ariel` (version and commit). Both readers take a file without it, but the test of the shipped files does not |
| `notes` | For people: what was tested and what was not. Never shown to the player |
| `default` | A choice whose `set` is `null`, or a value of the range |
| `choices` or `range` | One of the two. On / off is two choices |
| `writes` | Where and what to write, the same list for every value but the default |

### Names and terms

The same thing has the same name in every title. Before a new name, look for it here and in `system/title-options/`; a new kind of patch adds
its row in the same change.

| Patch | `id` | `name` | `category` | Values |
|---|---|---|---|---|
| The scene's size, set by the patch | `render-size` | Render resolution | Resolution | `1440p`: the height it draws at |
| The scene's size, as a share of the finished picture | `render-scale` | Render resolution | Resolution | id `59pct`, name `59%`: of the width and of the height, rounded |

- The default is `original`, "Original": the title as it came. It is first, then the values from the most pixels to the fewest.
- A value says what the patch does, not the title's own word for it (Quality, Balanced) nor a size that was only computed: these go in `notes`.
- `about` begins with what changes, then the cost: "Draws the scene in fewer pixels. The picture is less sharp and the GPU has less work."
- No "experimental" and no "not tested" in a file that ships: a value that is not tested is not offered.

### Writes

| Form | Writes |
|---|---|
| `"bytes": "9090"` | Fixed bytes, 1 to 64, in hexadecimal |
| `"value": "w", "as": "u32"` | The number `w` of the choice's `set`, as `u8`, `u16`, `u32` or `f32`, little-endian |
| `"value": { "of": 4096, "percent": true, "multiple": 8 }, "as": "u32"` | Ranges only: 4096 x value / 100, rounded to the nearest multiple of 8. `percent` and `multiple` are optional |

`at` is the address in the module's image (`p_vaddr` in the ELF program headers), **not** an offset in the file. It must be inside the bytes
that come from the file. A write may not touch a relocation, the loader's tables or the process parameters. It must be
in a module loaded at the start: `eboot.bin`, or a `.prx` / `.sprx` in `sce_module/`.

### Versions of the title (`game`)

It is compared with `contentVersion` in the title's `param.json`: `01.006.000` is 1.6. **The hash must match as well**; without `game` it
decides alone. `"1.0"` is 1.0.0 only. `"1.1.x"` is 1.1.0 to 1.1.999. `"1.2 - 1.4"` is 1.2.0 to 1.4.0, both included, so not 1.4.1.

Items may not share a version. An option's items must be inside its entry's list. A title with no readable version matches no `game`.

## How to make a patch

1. **Measure first.** Find what holds the frame rate. If it is the CPU, fewer pixels will not help.
2. **Find the place** by reading the code of your own copy. Keep dumps and notes in `private/`.
3. **Take the hash** of each module you change: `sha256sum eboot.bin`.
4. **Write the file**, or add to the title's file and raise `revision`.
5. **Check the file alone**, then against your copy of the title:

   ```
   python -I tools/title_options.py check system/title-options/<title id>.json
   python -I tools/title_options.py check system/title-options/<title id>.json --title-dir <the title's folder>
   ```

   The first ends with `ok ...`, or `refused <name>: <why>` and exit code 1. The second also checks the hashes, the version and every address of
   **the one entry that matches that folder**: run it for each executable. It prints the bytes that are there now. They are the
   title's: do not publish that output.
6. **Test on the board**: one run at the default and one for each value, in the same scene, clock and compute-unit count. Compare the GPU time and,
   for a resolution, the sizes in a dumped command buffer. Look for traps and new kernel messages.
7. **Play it**, long enough to visit different places. For a range, test both ends and a value in the middle. If an end is the default, also test the nearest value to it.
8. **Fill `tested` and `notes`.** Say for each value which scenes, how long, the clock, the number of compute units, and headless or
   played. Say what was **not** tested. The checker cannot see whether this is true.
9. **Run the tests** (below) and send the change for review. Offer only values that were tested.

### Changing a file later

| Change | Do |
|---|---|
| Any change | Raise `revision`. No tool checks this |
| A new id for an option or a choice | Put the old id in `was` |
| A value removed | Delete it. A player who had it goes back to the default, with a line in the log |
| A new executable, same writes and addresses | Test it, then add its hash as one more set in `modules` |
| A new executable, other addresses | Test it, then add a new entry in `versions` |
| The format itself | Raise the number in both readers, add a step and its test, then run `python -I tools/title_options.py migrate <files>` |

`migrate` has no steps yet, because only format 1 exists. It leaves such a file as it is.

## What the player sees

The screens are in the launcher (`DESIGN/screens.md`, "Patches"; `shell/launcher/patches.h`).

- "Patches" is in two places: the title page's Options, and the Home menu over the running title.
- It appears only when the title has patches for its version. Otherwise there is no entry and no message, except the notification
  about an updated title, below.
- Left and right change the value and stop at the ends. Confirm goes to the next value and wraps.
- A change counts from the title's next start. If the title is running with another value, the row says "next start".
- A patch refused at the last start says "not applied", with a short reason when one helps.

The choice is one line in `<root>/system_data/priv/mms/ariel-title-options`, the same file as the frame-rate cap: `PPSA00000 render-size 1080p`.
The default has no line. A change is in memory at once and on the disk about a second later. With `--games` or `--no-games` choices stay in memory only.

## From the command line

```
ariel-run --until-trap --run-for 60 --title-option render-size=1080p --title-option-dir <folder of option files> <title folder>
```

- `--title-option ID=VALUE` can be given many times, once for each option. A range takes its number: `shadow-size=75`.
- Without `--title-option-dir` the files come from `title-options/` beside `ariel-run`. That works in the repository and
  in the image. A 0.1.0 image has no such folder: there, use `ariel hot` or give a folder.
- With `--load-only` in place of `--until-trap --run-for 60` the title is loaded and patched but not run.
- Look for the `[option]` lines, for example `[option] render-size=1080p: applied, 3 write(s); PPSA00000.json revision 3`.

## When a patch is not applied

The title starts without it, the other patches still apply when they can, and the log says why. The names are from `system/loader/option_file.h`.

| Name | Why |
|---|---|
| `not-tested` | The title's modules match no entry: a version nobody tested |
| `game-version` | The hash matches, but `game` does not take the title's version |
| `no-file`, `file-read`, `title-id` | There is no option file, it cannot be read, or the title's folder gives no usable id |
| `no-option`, `pick` | The file has no such option, or no such value, for this version |
| `is-default` | The value asked for is the default: nothing to change |
| `twice` | The same option was given twice: neither is used |
| `options-overlap` | Two chosen patches write the same byte: both are left out |
| `late-module` | A write in a module the title loads later |
| `relocation`, `loader-table`, `outside-module` | A write in a forbidden place |
| `live-later`, `live-segment` | A `live` patch: not built yet; or its write is not in writable data (the checker says this one) |
| `too-late`, `memory` | An error in Ariel, or no memory left |
| Any other name | The file breaks a rule of the format. The whole file is refused, so none of its patches apply |

The screens turn these into a few sentences: it does not fit this title's files, another patch changes the same thing, or no reason.

## When the title is updated

An update changes the executable, so its hash no longer matches. Then:

- the launcher shows no patches for it, and the runtime applies none (`not-tested`);
- the player's choice stays stored, and works again if a later file covers the new version with the same ids;
- the title page says once for each version "Patches are off: this version was not tested". Only a player who had changed a patch gets
  it, and only when the launcher knows that the title itself changed.

An update that leaves the named modules as they were keeps the patches, unless `game` excludes the new version.

## Limits

Versions, options and writes have no limit of their own. The rest: a file of 16 MiB, nested up to 32 levels; 8 modules in a set;
2 to 32 choices; a range of up to 256 values, whole numbers up to 100000; 16 values in a `set`; 8 ids in a `was`; an id of 31
characters; a name or category of 63 bytes; any other text of 1023 bytes.

## Tests to run

They run in the project's container ([how](WORKFLOW/tests-and-commands.md)).

| Command | Checks |
|---|---|
| `make -C system check-title-options` | Both readers agree; every file in `system/title-options/` is valid and has `tested` |
| `make -C system check-option-load` | The writes in memory, on a made-up title |
| `make -C shell check-title-tune` | The rows, the stored choices, the updated title |
| `make -C shell check-title-answer` | The launcher's code with a real `ariel-run` |

For a new or changed file the first one is enough. Run the others when you change code.

## Legal and privacy limits

- Real title ids and hashes are allowed **only** in the files of `system/title-options/`. Not in documents, tests or commit messages.
- No title names anywhere, the files' `notes` included. Documents use a letter ("title I").
- Never publish original bytes, code listings, extracted shaders or the checker's `--title-dir` output.
- Game files and dumps stay in `private/`, which is never committed.

## Not built yet

- `live` patches ("Status").
- The effect on a second title. Two more titles' files were applied on 2026-12-28 with no new code, but the size they draw at and the GPU's
  time against the original are not measured. Until one is, the model is not proven.
- A folder for the player's own files (not planned for now), and finding the place in an executable nobody listed.

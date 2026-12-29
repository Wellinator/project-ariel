# Contract for the UI track: a title's Patches (2026-12-27)

**The name the player sees is "Patches"** (the author, 2026-12-27). "Option" below, in the code and in the files is the same thing.

The plan and its reasons: `sdk/PROPOSAL-title-speed-options.md`, approved 2026-12-27. The author gave every UI change to the UI
track. This file says what the UI shows and may ask; the layout, the words around the rows and the motion are the UI's.

**Built** (steps 4 and 4b, 2026-12-27): the functions below exist, in `shell/launcher/title_tune.h`; 4b changed no signature and
renamed nothing; it added `range`, `low`, `high` and `step` at the end of the row. `last_value` was added after them the same day, asked for by the UI track. The format of the option files is
fixed (`system/title-options/`, `system/loader/option_file.h`).

## What the player sees

Two places, with the same options and the same stored value. The frame-rate cap is in both already.

1. **Library, the title's page, Options.**
2. **The Home menu over the running title.**

The rows come from the title's option file. The UI knows no title and no option by name: a new title brings new rows with no
UI work. A title with no file, or whose version was not tested, has no such rows; the one message is "An updated title", below.

**Which rows a title shows depends on its version**: a file can say, for all its patches or for one, the versions of the title they
are for ("1.6", "1.13 - 2.0", "1.2.x"). One that is for other versions is not in the list, so an update of the title can take
rows away or bring others. The version alone promises nothing: at the start the title's executable is checked too, and a
patch can still be left out then ("An option that could not be applied", below).

## A row

| Field | Limit | Use |
|---|---|---|
| name | 63 bytes of UTF-8 | The row's label, "Render resolution" |
| about | 1023 bytes | One or two sentences, as the cap's note |
| category | 63 bytes, may be absent | The author's own group, "Shadows"; when absent, show the kind. Categories come in the order of first appearance in the file |
| kind | speed or picture | May group the rows |
| values | 2 to 32 choices, or a range of up to 256 steps | The value on the right, "1440p" or "75" |
| the default | one of the values | What the title does on its own |
| applies | at the next start, or at once | See "The rules" |

- A title has any number of rows (the author, 2026-12-27: no fixed number). Title I has one, with three values. The design must
  handle hundreds: finding one, moving through them fast, seeing which are not at the default; and a long name or note.
- Names and notes come in English from the file.
- A range is a plain number; the file has no unit. If the design needs one ("75 %"), ask: it is a change of the format.

## The rules

- **Stepping** as the cap's row: left and right stop at the ends, confirm goes to the next value and wraps.
- **Stored** for that title: in memory at once, on the disk when it has rested for 1 s. A value that could not be saved is
  said, as for the cap; it holds until the launcher restarts.
- **From the title's page**, every option counts from the title's next start.
- **From the Home menu**, an option marked "at once" changes the running title. The others are stored and must say that they count
  from the next start. If the stored value is not the one the title is running with, the row has to show that difference.
- The first version has only options of the next start. The design should have room for the other kind.
- **An option that could not be applied** at the last start: the title runs without it. The row's `last` says so and why
  (since step 4b; "The last start", below).
- **An updated title**: the title itself changed since the user's choices last applied to it, and its file has nothing for
  what it is now. The author approved a notification for it; the UI posts it, once for each title and version.

## The functions (`shell/launcher/title_tune.h`)

`t` is the launcher's `g_tune`; `id` the title id. All are called on the menu thread, never wait, and take a row by its index in
constant time. The texts of a row are valid until the next turn: read it again each turn, or when `title_tune_gen(t)` changes.

| Function | Gives |
|---|---|
| `title_tune_ask(t, id, dir)` | **Call it when the title's page opens** (`title_tune_look.h`): its files are looked at again, later, by a job. The launcher itself asks after each read of the library and at each start |
| `title_tune_state(t, id)` | `TUNE_LOOKING` not known yet; `TUNE_KNOWN` the rows are there; `TUNE_OTHER` a file, but nothing for this version; `TUNE_NONE` no file |
| `title_tune_count(t, id)` | The number of rows, 0 unless known |
| `title_tune_row(t, id, i, &row)` | `id`, `name`, `about`, `category` ("" for none), `picture`, `live`, `nvalues`, and the values by index: `def`, `stored`, `running` (-1: the title is not open); `last`, `unsaved`; `range`, `low`, `high`, `step`; `last_value`. False: no such row |
| `title_tune_value(t, id, i, k, out)` | The text of value k: a choice's name, a range's number. `out` is a `char[OPTF_MAX_NAME + 1]` (64 bytes) |
| `title_tune_step(t, id, i, dir, wrap)` | One value on (1) or back (-1), stopping or wrapping. 1 changed, 0 nothing to change, -1 no memory |
| `title_tune_set(t, id, i, k)`, `title_tune_default(t, id, i)` | The same for value k, or the default |
| `title_tune_flush(t)` | The changes to the disk now. **Call it when the screen with the rows closes**; the launcher does it at a title's start and at its own end |
| `title_tune_save_failed(t, out, n)` | True once after a save that failed, or after the first change when the choices' file could not be read at the start; with the reason: for the pop-up |
| `title_tune_updated(t, id)` | 1: an updated title, to be said; 2: said before for this version; 0: no, or not known yet |
| `title_tune_updated_said(t, id, note, n)` | It was said: kept across restarts |

- **Not known yet** (`TUNE_LOOKING`): the executable is hashed to know its version, a fraction of a second for a large one, longer on a
  slow drive, and then kept. A title seen before takes one turn or a few. A title without a file is in this state for a moment
  too, so do not reserve room for rows: show none, or wait for `title_tune_gen`. On a drive that does not answer it lasts.
- **A title asked for again** keeps its rows until the new answer is there. Its number of rows may then change: keep the focus by the row's `id`.
  Asked for in another folder it has no rows at once; the texts read before are still valid until the next turn.
- **While a title is open** no other title is looked at, a program of `titles.conf` included: a page opened meanwhile for a title not
  seen yet stays `TUNE_LOOKING`.
- **`running`** is what the title was started with; the runtime may still have refused it (`last`).
- **`last`** and **`last_value`**: "The last start", below.
- **"Version" in `title_tune_updated`** is the title's `contentVersion` and the hashes of its modules that the file names, compared
  one by one with what they were when a choice last applied. Only a difference in the title counts: a new option file for the same
  title is no update, and what cannot be known gives 0 (choices from before this was kept, no module known both times). What
  was said is forgotten when the version changes, so going back to an older one says it again.
- **A range**: `range` is true and its values are the numbers `low`, `low + step`, ... `high`: value k is `low + k * step`, `nvalues` of them. For a
  patch with choices `range` is false and the three are 0.
- **The choices' file is there but could not be read at the start** (a disk error, no permission): it is not written over, so the choices hold until
  the launcher ends. `title_tune_save_failed` says so once, at the first change, and `unsaved` is true from then on; later changes are silent.
- Under `--games` the choices are in memory only on purpose; that is not a failed save, and nothing is reported.
- A test that includes `title_tune.h` compiles with `-I../system/libs` and links nothing more.

## The last start (`last`)

| Value | Means |
|---|---|
| `TUNE_LAST_UNKNOWN` (-1) | Nothing to say: the patch was at its default then, the title was not started since the launcher began, or the runtime gave no whole answer (the title ended before, another build). Never shown as applied |
| 0 | Applied |
| another | Not applied: a code of `enum optf_code` (`system/loader/option_file.h`). `title_options_error_name(code)` is its name for a log, not a text for the player |

| The codes a player can meet | Why |
|---|---|
| `OPTF_NOT_TESTED`, `OPTF_GAME_VERSION` | This version of the title is not one the patch is for |
| `OPTF_OPTIONS_OVERLAP` | Two chosen patches change the same place: both are left out |
| `OPTF_NO_OPTION`, `OPTF_PICK` | The file has no such patch or value for this version any more |
| `OPTF_LIVE_LATER` | A patch of the kind "at once", not built yet |
| `OPTF_NO_FILE`, `OPTF_FILE_READ`, `OPTF_TITLE_ID` | No option file, or not readable |
| every other | An error in the option file or in Ariel: one text for all is enough |

- **When it is there**: the runtime says it once, before the title's own code runs. The launcher looks for it once a turn, in memory
  (no drive, nothing waited for), so it comes a moment after the start, with another `title_tune_gen`. Until then it is unknown.
- **How long it is kept**: until that title's next start, or until the title is found in another folder; in memory only, so a new launcher knows none.
  Another title's start, a new look and the title's end leave it.
- **It is about the value the title was started with**, not about one chosen since. **`last_value`** is that value, by index (its text:
  `title_tune_value`), while the title is open and after its end. It comes with `last`, is kept as long and ends with it. It
  follows the value, not its place: after a new option file it is that value's index there, also under a new name.
- **`last_value` is -1** when `last` is unknown, and when the patch has no such value (any more), as after a new option file without it or with
  `OPTF_PICK`; `last` still holds then: say it without a value. 0 is a value like any other. Do not use `running` for this: it is -1 once
  the title is closed.
- When one thing refuses all of them (the title's version, no file), every patch asked for has the same code: say it once.

## To try the design without titles

Fixed data is enough: title I's file (one row: Original, 1440p, 1080p) and a made-up title with 200 rows, among
them a range, a name of 63 bytes, a note of 1023, one with 32 choices, and some that are not at their default.

## Not in this work

A folder of the user's own option files, cheats, a clock or compute-unit count per title.

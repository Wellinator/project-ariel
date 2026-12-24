# Proposal: the system's app database in the PS5's form, app.db (2026-12-10)

Status: **approved 2026-12-10** by the author's instruction "implement SQLite support as close as
possible to the PS5, the complete plan, so the official formats are supported without
modification": the recommended options 1A to 7A. The plan: `TODO/part1-phase7-ui-design-a.md`,
"SQLite for the record, later". Facts: `research/appdb-spec.md` (two rounds, permissive sources
only, rank 4). Step 3 of the plan (SQLite in the dev container and the image) landed in the 2026-12-10 15:52 commit.
**Steps 1 and 2 done 2026-12-10**: `appdb.h` (review fixes of 2026-12-10 16:22, review PASS;
`appdb_test` 173 checks, 17 controls) and the launcher on it (2026-12-10, review PASS;
`library_default_test` 12 new cases, 4 controls; `make -C shell check` 0). Step 3 (the image
built, the board) waits for the next batch.
**Amendment 1 (2026-12-11, approved)**, at the end of this file: the console's own schema from
public listings (the user table's decimal name, the full column sets with types and key, the order
by `lastAccessIndex`); it replaces parts of 3A and 5A.

## What is needed

The launcher keeps the last time each title was played in a text file of its own,
`<root>/system_data/priv/mms/ariel-played` (`shell/launcher/played.h`, 2026-12-10), beside the
place where the PS5 keeps its list of apps, the SQLite file `app.db`. Wanted: the record in the
console's own file and form, so that (a) a PS5's own `app.db` / `appinfo.db` can be put in the
tree and read **unmodified**, and (b) the files Ariel writes have the PS5's tables and columns, for
the tools written for the PS5's files. Nothing invented: a column or value with no source is not
written.

## Facts from the sources

All rank 4 (`docs/PS5-ALIGNMENT.md`, "When the sources disagree"); every citation in
`research/appdb-spec.md` (section in brackets).

| Fact | Where |
|---|---|
| `/system_data/priv/mms/app.db` and `/system_data/priv/mms/appinfo.db` are SQLite files | [1]: S1, S2, S5, S6 |
| `app.db`: `tbl_contentinfo` (one row per content: `titleId`, `titleName`, `AppInfoJson`, `icon0Info`, `pprDeeplinkUri`, `localConceptId`, `installStatus`, `dispLocation`, `contentStatus`, `viewCategory`, `categoryType`, `lastAccessTime`) | [2.1] |
| `app.db`: one `tbl_iconinfo_<n>` per user: `titleId`, `titleName`, `visible` (0 hides, 1 shows), `playedTimeOnConsole` (seconds), `gltTotalPlayedTime`, and the last play under one of `lastPlayedDateOnConsole`, `lastPlayedDate`, `lastAccessTime`, **which one depends on the system version** (S3); S4 (12.70) reads `lastPlayedDate` | [2.3] |
| The suffix `<n>`: the user's `/user/home` folder name, 8 hex digits (S3's rule; "random" by S11; no dump): G3 | [2.3] |
| Dates are text `YYYY-MM-DD HH:MM:SS.fff`, one space, three fractional digits, no zone suffix (S3's code comment, two fixtures); the zone and the "never" value (NULL, `''` or `1970…`) are open | [2.3] round 2 |
| The JSON columns are compact, keys sorted, `/` written `\/`, non-ASCII kept (S5, measured on 13.40) | [2.1] round 2 |
| `appinfo.db`: `tbl_appinfo` (`titleId`, `metaDataId`, `key`, `val`), keys `TITLE`, `TITLE_01`, ... | [3] |
| The home row: last played first, pinned titles kept (S12, S8); the column it sorts on is open: G5 | [6] round 2 |
| No `CREATE TABLE` text of the console: no SQL type, key, default or index is sourced: G6. The installer's full row is not shown: G1. Status codes: G4 | [8] |
| Titles see none of this: no title code names `/system_data` (rank 2, `strings` of the dump) | `research/storage-layout-spec.md` |

## Options

### 1. Where the record lives

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **The PS5's two files**, `<root>/system_data/priv/mms/app.db` and `appinfo.db`, SQLite, the PS5's table and column names | The console's place, file kind and names; a PS5's own files are read where they would be | Only part of the schema is sourced (G1, G6) |
| B | Keep `ariel-played` (text) | Nothing to change | Not the PS5's form; the author asked for it |

### 2. A file that already exists (a PS5's own, or one Ariel made)

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **Opened as it is, its schema never changed**: the columns of each table are read from the file (`PRAGMA table_info`); Ariel reads only the columns present and writes only into columns present; no `ALTER`, no `DROP`, the journal mode and page size left as found. A table Ariel needs that is missing (the user's `tbl_iconinfo_<n>`) is created as in 3A | A console's file works unmodified, whatever its firmware's column set (G8); the same rule as S3, which reads whichever date column is there | A write to a column the file lacks is skipped (said in the log) |
| B | Migrate the file to one fixed schema | One code path | Changes an official file; the fixed schema would be invented |

### 3. A file Ariel creates

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **The sourced tables with their sourced columns only**: `tbl_contentinfo` (the twelve columns of the table above), `tbl_iconinfo_<n>` (`titleId`, `titleName`, `visible`, `playedTimeOnConsole`, `gltTotalPlayedTime`, `lastPlayedDate`), `appinfo.db` `tbl_appinfo` (four columns). Types only where the sources bind one (`TEXT`, `INTEGER`; the dates `TEXT`); no primary key, `UNIQUE`, default or index (none sourced): one row per title is kept by Ariel's code (look up, then update or insert, in one transaction). The last-play column is `lastPlayedDate` (S3 and S4, the one a stated firmware, 12.70, shows) | Nothing invented; a PS5 tool's statements on these names work | The concept tables (`tbl_conceptmetadata`, `tbl_concepticoninfo_<n>`) are not made: a game's `localConceptId` form is not sourced (S2 shows only a system app's) |
| B | Also the concept tables, with `cid:local:<title id>` | Closer to the full shape | That form is sourced only for a system app tile |

### 4. What Ariel writes for a title

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **A rebuild from the library, as S9's tool does for `/user/app`**: when the launcher reads its default library, each title with a title id gets, if missing, a `tbl_contentinfo` row (`titleId`, `titleName`, `AppInfoJson` = `{"TITLE":"<name>"}` in S5's form), a row in the user's `tbl_iconinfo_<n>` (`titleId`, `titleName`, `visible` = 1) and an `appinfo.db` row (`TITLE` = the name). An existing row's other columns are never touched; an existing row's name is set again only when it differs. Columns with no sourced value for a game (`installStatus`, `contentStatus`, `dispLocation`, `categoryType`, `viewCategory`, `localConceptId`, `icon0Info`, `metaDataId`) are left NULL. Rows of titles no longer in the library are kept (a drive pulled; the PS5's uninstall path is not sourced) | Only sourced values; the library stays the source of what is installed, as today | Not the installer's full row (G1); `installStatus` stays NULL until G4 closes |
| B | `register.h` / `ariel_copy` write rows at install | The installer's moment | The installer's row is G1; three writers instead of one |

### 5. The last play and the Home row's order

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **When a title that ran ends**: in the user's `tbl_iconinfo_<n>`, the last-play column the table has (S3's order: `lastPlayedDateOnConsole`, then `lastPlayedDate`, then `lastAccessTime`) set to the end time as `YYYY-MM-DD HH:MM:SS.fff` in UTC, and `playedTimeOnConsole` (when the table has it) increased by the run's seconds. **The Home row** reads the same column: titles with a date first, the latest first, ties and never played (NULL, empty, a value not in that form, or a year 1970) after them in the library's order. Ariel's one rule beyond the sources: an end is stamped `max(now, the table's latest date + 1 ms)`, so the title that ended last is first even after two ends in one millisecond or a clock set back (the review of 2026-12-10 on `played.h`) | The console's column and form; a PS5's own file orders the row by its own dates | UTC is S3's choice (the zone is open); the stamp can run ahead of a clock that was set back (said in the log); the PS5's pins (S8's value) are not modelled (G5) |
| B | Keep the order in a separate Ariel file | Exact end order | Two records; not the PS5's |

Titles of `titles.conf` (test programs such as `Triangle`, `Cube`) have no title id: they are not
apps in the PS5's sense and are not written to `app.db`; on Home they stay after the played titles
in the library's order (today they are ordered by their last run: a small change, test programs
only).

### 6. The text record of before

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **Imported once**: when `ariel-played` exists, its title-id entries are written as last plays in the file's line order (each stamped by 5A's rule, so the order is kept), `conf:` entries are counted and dropped, then the file is renamed `ariel-played.imported` (kept, never read again) | Nothing lost; one record from then on | Two names on disk until the author removes the old one |
| B | Drop it | Simpler | Loses the order the author has today |

### 7. Writing safely

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | Each change one SQLite transaction (`BEGIN IMMEDIATE` ... `COMMIT`) with SQLite's defaults on a file Ariel creates (rollback journal, `synchronous=FULL`); a busy file waited for up to 2 s, then the change skipped and said; the files and the journal owned by the user under sudo (as `played.h` and `backdrop.h` do); only the default library reads or writes them (`--games` / `--no-games` leave them alone, as today) | A power cut leaves the old record or the new one; a console's file is not converted to WAL | A launcher with two writers is not a case today |

## Who builds what

The author's instruction of 2026-12-10 gives the whole plan to `main`, step 4 included (it was the
UI track's, the owner of `played.h`; the UI worktree had no change in flight at the 2026-12-10 commit). The UI
track is told through the hand-off. As built (2026-12-10): the launcher calls `appdb.h` directly
(one layer less, section 2 rule 2 of `docs/SESSION-CONTROL.md`); `played.h` stays only as the
parser of the old text record that the import reads (and `played_pos`); the row's look and
drawing are unchanged.

## Steps and checks

1. `shell/launcher/appdb.h` (header-only, like `played.h`): open or create, the column discovery
   of 2A, the rebuild of 4A, the end of 5A, the order of 5A, the import of 6A. `shell/appdb_test.c`
   with controls that prove each check sees its defect: a file with another firmware's column set
   (only `lastPlayedDateOnConsole`, extra columns, an extra table) is read and written with its
   `sqlite_master` text unchanged (control: a writer that adds its own column); the order with two
   ends in one millisecond and a clock set back (control: by the clock); the import keeps the line
   order (control: by the times); the never values; the date form; a busy file.
2. The launcher on `appdb.h` (its calls at the start, after each library read, at a title's end
   and in `home_reorder`); the run's seconds are CLOCK_MONOTONIC from the title's start to its
   end, time behind Home included (Ariel's choice: what the PS5 counts in `playedTimeOnConsole`
   is not sourced); `-lsqlite3` in `shell/Makefile` and the image's package; `os/check-image.py` checks the
   soname; `make -C shell check` and `make -k -C system check`.
3. The board, in the next batch: the image built from `main`; a title played, the record across a
   reboot and an `ariel update` (`sqlite3` is not on the image: the launcher's `[appdb]` log lines
   say what was read and written).

## To decide (open, not blocking)

- G1, G4, G5, G6: one dump of `app.db` and `appinfo.db` (`.schema` and one installed title's rows)
  from a PS5 of a stated firmware closes them; then `installStatus` and the other NULL columns
  get their values, and the concept tables can be made (3B).
- Whether the Library (not only Home) should be read from `app.db` instead of `/user/app`: after
  G1, a proposal of its own.
- The time zone of the dates (UTC by S3's choice).
- A PS5's own `app.db` put in the tree holds `tbl_iconinfo_<its user's id>`; Ariel's first user is
  `0x10000000`, so the launcher reads and writes `tbl_iconinfo_10000000` beside it and the
  console user's dates are not used (review of step 1, 2026-12-10). Which console user maps to
  Ariel's user (and the suffix's form, G3) is a decision for the users' proposal, not made here.

## Amendment 1: the console's own schema before the first ship (2026-12-11)

Status: **approved 2026-12-11** by the author's instruction "go on with what the internet and
GitHub show; we must support the official format; update or change what is needed so that we
start in the right form" (no dump of the author's console: it holds account data and tokens).
Facts: `research/appdb-schema.md` (round 3; its source rule: GPL and unlicensed repositories read
for facts about the console's files only; classes (a), (m), (b) there). Nothing of the first form
reached the board, so the form changes with no migration.

| # | What changes | Fact (`research/appdb-schema.md`) |
|---|---|---|
| A1 | The user's table is `tbl_iconinfo_<user id, 10 decimal digits, zero padded>`: `tbl_iconinfo_0268435456` for Ariel's first user. Replaces the 8 hex digits | section 1, class (a) twice |
| A2 | A table Ariel creates has **the console's columns, in its order, with its declared types and its primary key**: `tbl_contentinfo` (60 columns, key `titleId`), `tbl_iconinfo_<u>` (88 columns, key `titleId`). Replaces 3A's "sourced columns only, no key". `tbl_appinfo` stays as it is (no console listing). The other tables (`tbl_conceptmetadata`, `tbl_concepticoninfo_<u>`, `tbl_group_<u>`, `tbl_info_<u>`, `tbl_playlist_<u>`, `tbl_addon_<u>`, `tbl_version`) are not made: nothing is written to them and four of them have no listing | section 2, class (a); the `CREATE TABLE` text is Ariel's, composed from the listing (`NOT NULL` / `DEFAULT` unknown) |
| A3 | **A title's launch** is recorded: in the user's table `lastAccessIndex` = the table's largest + 1 and `lastAccessTime` = now (the row made when missing). The PS5's repeated raises while the app stays open are not copied (one title is open at a time: the order is the same) | section 4, class (m) and (b); section 3 |
| A4 | **The Home row's order** is `lastAccessIndex`, largest first; NULL and titles without a row after, in the library's order. A user table without that column (an unknown firmware) is ordered by the last-play date as in 5A. Replaces 5A's order by date | section 4, class (m), 12.00 and 13.60 |
| A5 | **A title's end** writes the end time to `lastPlayedDateOnConsole` and `lastPlayedDate` (each when present; `lastAccessTime` only when the table has neither, as before) and adds the run's **foreground** seconds (the time behind Home left out) to `playedTimeOnConsole`. The stamp is the clock's; 5A's "latest + 1 ms" rule stays only for a table ordered by date (A4's fallback) | section 4: UTC and foreground, class (m); both date columns written is Ariel's reading of their names; "at the end" is a hint only |
| A6 | **A new row's values** (4A's rebuild; an existing row is still never touched beyond its name): `tbl_contentinfo` also gets `localConceptId` = `cid:local:<title id>`, `installStatus` = 0, `dispLocation` = 138, `viewCategory` = `game`; the user's row also `localConceptId`, `installStatus` = 2, `dispLocation` = 138 (and `visible` = 1 as before) | section 3: class (a) for system apps, (m) for 138, (b) for tools' rows; a PS5 game's own row was not found (G1) |
| A7 | "Never played" is NULL: nothing to change (a new row's dates and index are left NULL) | section 3, class (a) |
| A8 | The import of `ariel-played` (6A) records each entry as a launch and an end in the file's line order (the index keeps the order; the dates are the entries' own times) | follows from A3 to A5 |

Not changed, and why:

- **The other columns of a new row stay NULL** (`contentId`, `metaDataPath`, `icon0Info`,
  `categoryType`, `platform`, `appType`, `primaryTitleSort`, `appDrmType`, sizes and dates): a PS5
  game's values are not shown by any source (only a tool's values for PS4 packages).
- **`appinfo.db` keeps the one key `TITLE`**, `metaDataId` NULL: the PS5 game's key set is not
  shown; the slot texts (`normal:internal:0`, `prior:internal:-1`) are one tool's.
- **A title removed** keeps its rows (the PS5 deletes the user's row at an uninstall, class (m)):
  the launcher cannot tell an uninstall from a drive pulled; it belongs to the installer's step
  below.
- **The library is still read from `/user/app`**, and `register.h` / `ariel_copy` do not write
  rows (4B): on the PS5 ShellCore writes them when a title is installed
  (`sceAppInstUtilAppInstallTitleDir`). A proposal of its own, after this form is on the board.
- **Home does not filter by `visible` and `dispLocation`** (the PS5's row does): the library
  decides what is shown.
- A file made by the first form (a developer's tree only) is opened as any other file: its
  12-column `tbl_contentinfo` is used as found, its `tbl_iconinfo_10000000` is left alone, the
  user's table is made anew.

Checks (`shell/appdb_test.c`, each with a control): the table's name; a created file's
`sqlite_master` text (the two tables' columns, types and key equal to the listing); a launch (the
index above every other, the access time, a row made); the order by index (a control that orders
by date); the end (both date columns, the foreground seconds); a new row's values and an existing
row's left alone; a console-shaped file (the 60 and 88 columns, another user's table, the extra
tables) opened with its `sqlite_master` text unchanged but for the user's new table.

# The PS5's system app database, app.db (Part III, 2026-12-10)

Scope: the schema of the SQLite file `/system_data/priv/mms/app.db` (and the files beside it that
the same sources name: `appinfo.db`, `sl2_log.db`), as far as sources with a permissive license or
plain documentation pages show it. The question behind it: can Ariel keep its list of installed
titles, and later the last-played order, in the PS5's own form (TODO: Home's last-played order,
"plans SQLite for the record later")? Nothing here is taken from memory: every table and column has
its source and its rank in the order of `docs/PS5-ALIGNMENT.md`, "When the sources disagree"
(1 measured by us, 2 Sony's code in the dump, 3 FreeBSD, 4 a third party's measurement or firmware
disassembly, 5 two emulators that agree, 6 one emulator). Nothing here is rank 1 or 2: no PS5 and
no dump of the file were looked at.

What counts as a source: code and documents under MIT / BSD / Apache / public domain / CC, and
plain web pages (forum guides, news). GPL, LGPL, AGPL and unlicensed repositories were not read
(their code, their tests and their documents); they are listed at the end with no content from
them. The facts below are restated in our words; the SQL of the sources is not copied.

A word on what "rank 4" means here: every PS5 source below is a tool written for jailbroken
consoles that opens the console's own `app.db`. The table and column names it uses must exist on
the consoles its authors ran it on (the statement would fail otherwise), so a name a tool **reads
or writes** is a strong fact. Types, defaults and meanings are weaker: a tool rarely states them,
and the test fixtures some tools ship are their authors' models, not dumps (said per row).

**Round 3 (2026-12-11): `research/appdb-schema.md`.** Listings from real consoles and tools under
any license, read for facts only, close G2, G3 and G5 and narrow G4, G6 and G8: the per-user
suffix is the user id in **ten decimal digits** (not the 8 hex digits of section 2.3 below), the
full column sets with declared types and keys are known, the Home row is ordered by
`lastAccessIndex`, the dates are UTC and never is NULL. Where this file and that one differ, that
one is right.

## Sources

| # | Source | Rank | License (file opened) | What it gives |
|---|---|---|---|---|
| S1 | `github.com/notmaj0r/JailbreakStore`, `source/main.c`, commit `86f91a02f7` (2026-10-28), read 2026-12-10 | 4 (a payload for jailbroken PS5s that rebrands the Store tile `NPXS40047`) | MIT (`LICENSE`, "Copyright (c) 2026 maj0r") | PS5 `app.db` tables `tbl_contentinfo`, `tbl_conceptmetadata`, `tbl_iconinfo_<n>`, `tbl_concepticoninfo_<n>` and their columns it writes; `appinfo.db` and its `tbl_appinfo` with four columns |
| S2 | `github.com/ghost1372/WelcomeHubActivator`, `dev/db.c`, `dev/config.h`, `README.md`, commit `f770ca7107` (2026-10-30), read 2026-12-10 | 4 (a payload that shows the Welcome Hub tile `NPXS40063`, firmware 10.00 to 13.60 by its README) | MIT (`LICENSE`, "Copyright (c) 2026 Mahdi Hosseini") | The only **insert** of a `tbl_contentinfo` row seen in a permissive source, with the columns and values it gives; `visible` in every `tbl_iconinfo_*` table |
| S3 | `github.com/chongchonghaoman/psstats`, `payload/src/player_playtime.c`, `payload/src/collect_db.c`, `tests/make_fixtures.py`, `tests/make_v1_fixtures.py`, commit `390be6a598` (2026-12-07), read 2026-12-10 | 4 (code, a payload that reads the console's database); its fixtures are the authors' model, **not** a dump: used only as "unconfirmed" | MIT (`LICENSE`, "Copyright (c) 2026 LU YONGCHONG") | The per-user table's suffix (the user's `/user/home` folder name), the play-time and last-played columns and that they vary by system version; `sl2_log.db` |
| S4 | `github.com/Laptopmini/ps5-agentic-ui`, `renderer/src/ps5_system.cpp`, commit `d273037d11` (2026-11-17), read 2026-12-10 | 4 (code reading the console's database; a comment names firmware 12.70) | MIT (`LICENSE`, "Copyright (c) 2026 Laptopmini") | `installStatus`, `gltTotalPlayedTime`, `lastPlayedDate` in the per-user table; its reading of `installStatus` and of a `1970` date |
| S5 | `github.com/Daaboulex/playstation-tools`, `docs/y2jb.md`, `pst.py`, `check.py`, commit `dc91bbe772` (2026-12-06), read 2026-12-10 | 4 (a console tool and its document); `check.py` builds model tables for its tests (not a dump) | MIT (`LICENSE`, 29 lines, MIT text; GitHub shows it as "NOASSERTION") | Where a title's name is kept (seven places), `ConceptInfoJson`, `metaDataPath` in `tbl_conceptmetadata`, that the console writes `/` as `\/` in the JSON columns |
| S6 | `github.com/hotshotz79/PS5-Activity-Log`, `MainMenu.cs`, `README.md`, commit `ef2714d23e` (2024-02-28), read 2026-12-10 | 4 (a PC tool that fetches the console's files by FTP) | MIT (`LICENSE.txt`; the copyright line is the template's placeholder) | `appinfo.db` read for key `TITLE`; the activity log `sl2_log.db`, `tbl_log` |
| S7 | `github.com/valters-tomsons/OrbisDbTools`, `src/OrbisDbTools.PS4/Models/*.cs`, `src/OrbisDbTools.Lib/Providers/AppDbProvider.cs`, `src/OrbisDbTools.Lib/Helpers/DbRowGenerator.cs`, `src/OrbisDbTools.Utils/Extensions/DateTimeExtensions.cs`, commit `3fde1b86a1` (2024-05-11), read 2026-12-10 | 4, **PS4 only** (a PC tool that rebuilds a PS4's `app.db` over FTP) | MIT (GitHub license API: MIT) | The PS4 schema: `tbl_appbrowse_*` columns, `tbl_appinfo` (titleId, key, val) and the keys a rebuild writes, `tbl_version`, the time format |
| S8 | logic-sunrise.com forum, "[TUTO] Guide de modification de l'affichage des applications sur PS5 Jailbreakée", by skysool, 2025-03-17, read 2026-12-10 | 4 (a forum guide written from a console), weak: no firmware named | Forum page (no license; facts only) | PS5 `app.db`: `tbl_iconinfo_<n>` holds the installed list, `visible` = 0 hides; `tbl_contentinfo` holds an order value |
| S9 | psxhax.com, "PS5 DB Rebuilder Ext for M.2 and External USB by Jeroendev One", 2023-11-22, read 2026-12-10 | 4, weak (a news post quoting a README) | News page (facts only); the tool's source was not reachable | A PS5 rebuild tool fetches **both** `app.db` and `appinfo.db` and fills missing entries for titles found under `/user/app` |
| S11 (round 2) | wololo.net, "PS5: FPKG (PS4) Support added to firmware 4.50!" (2023-10-22) and "PS5: Sleirsgoevy's kstuff and FPKG (PS4) Support added to firmware 4.51!" (2023-11-05), both by wololo, read 2026-12-10 | 4, weak (news pages quoting a tip by sleirsgoevy, the kstuff author; the era of firmware 4.03 to 4.51) | News pages (facts only) | `appDrmType` in `tbl_iconinfo_<n>`; the suffix described as "some random" |
| S12 (round 2) | seekingtech.com, "How to change the order of games on your PlayStation 5", by Kevin Chen, no date on the page, read 2026-12-10 | 4, weak (a user-level guide; no firmware) | Web page (facts only) | What the home row shows and in which order (behaviour, no column) |
| S10 | `research/storage-layout-spec.md:17,51` (ps5-pkg-manager `ARCHITECTURE.md`, commit `914311f`) | 4 | **GPL-3.0** (checked 2026-12-10 on the repository page) | **Excluded, not counted.** Cited earlier for paths; listed here only to flag its license (see "Excluded"). No fact in this file rests on it |

Round 2 notes on the sources: S3's `tv_app/` and `companion/` folders bundle GPL-3.0-or-later
components (its `README.en.md:191`, `LICENSES/`); round 2 read only S3's `payload/`, `server/lib/`
and `tests/` (MIT), adding `server/lib/ingest/sessions.js`. S5's `README.md:11` states its console
facts were measured on a launch-model PS5 (CFI-1100) at firmware **13.40**; S4's comment names
12.70; S2 supports 10.00 to 13.60.

`psdevwiki.com/ps5/App.db` and `/ps4/` pages answer 403 to the fetcher, and the web archive is
not reachable from this machine: not read, not counted. Round 2: `playstationdev.wiki/ps5devwiki`
(`App.db`, `Param.json`) and gbatemp's "PS5 Exploit Guide" thread also answer 403. The playstationdev.wiki page `App.db` is the
**PS Vita**'s file (`ur0:shell/db/app.db`) and is not used.

## 1. The files

| Path | What | Rank, source |
|---|---|---|
| `/system_data/priv/mms/app.db` | SQLite. The home screen's content list: one shared table of contents and concepts, plus a pair of tables per user | 4: S1, S2 (`WELCOMEHUB_DB_PATH`), S3, S4, S5, S8, S9 |
| `/system_data/priv/mms/appinfo.db` | SQLite. Per-title key/value parameters (`tbl_appinfo`) | 4: S1 (`APPINFO_DB_PATH`), S5, S6, S9 |
| `/system_data/priv/system_logger2/nobackup/database/sl2_log.db` | The system's activity log; play sessions are rows of `tbl_log` | 4: S3, S6 |
| `/system_data/priv/mms/app.bckdb` | **Not** the console's: S2's own backup name | S2 `config.h`; listed so it is not mistaken for a system file |

S1, S5 and S6 (all MIT, all reading the console) find `tbl_appinfo` in `appinfo.db`. On the PS4
it is in `app.db` (S7). Whether the PS5's `app.db` also still has a `tbl_appinfo` is not shown by
a permissive source: gap G2. Whether the PS5 keeps an add-on database beside these, and its form,
no permissive source shows: gap G7.

## 2. app.db on the PS5

Column types: no permissive source shows the console's `CREATE TABLE` text, so **no SQL type is
sourced** for any PS5 column. Where a type is given below it is what the source's code reads or
binds (integer / text), marked "(as read)".

### 2.1 `tbl_contentinfo` (one table, one row per content)

| Column | Type | Meaning | Source |
|---|---|---|---|
| `titleId` | text (as bound) | The title id; the row's key in every query | S1, S2, S5 |
| `titleName` | text (as bound) | The displayed name; also mirrored in `AppInfoJson` | S1, S2, S5 (`docs/y2jb.md:47`) |
| `AppInfoJson` | text holding a JSON object | A copy of the title's parameters keyed like `appinfo.db`'s keys: `TITLE`, `TITLE_01`, `DEEPLINK_URI`, `icon0Info` are edited inside it with SQLite's `json_set` | S1 (keys `$.TITLE`, `$.TITLE_01`, `$.DEEPLINK_URI`, `$.icon0Info`), S5 (`TITLE`, `TITLE_01`; the console writes `/` as `\/`) |
| `icon0Info` | text (as bound) | The icon's location; S1 writes a path under `/user/appmeta/<title id>/icon0.png` with a `?ts=` suffix | S1 (the suffix is S1's own cache-buster; that the console uses one is not shown) |
| `pprDeeplinkUri` | text (as bound) | A deep-link URI (S1 sets the Store tile's) | S1 |
| `localConceptId` | text | The concept this content belongs to; joins to `tbl_conceptmetadata` and `tbl_concepticoninfo_<n>`. S2 writes the form `cid:local:<title id>` for a system app | S1 (read), S2 (written), S5 |
| `installStatus` | integer (as bound) | Install state. S2 writes 0 for a system app; S4 takes the value 2 as "installed" in the per-user table (its own fallback reading, not a stated fact) | S2, S4; meaning unconfirmed: gap G4 |
| `dispLocation` | integer | Display location; S2 writes 147 | S2 (meaning not stated; on the PS4 a `dispLocation` exists too, S7) |
| `contentStatus` | integer | S2 writes 0 | S2 (meaning not stated) |
| `viewCategory` | text | S2 writes `game` | S2 |
| `categoryType` | integer | S2 writes 67108864 (`0x4000000`) | S2 (meaning not stated) |
| `contentId` | text | The content id (`XXYYYY-<title id>_00-<16 chars>`) | S3 fixture only: unconfirmed |
| `lastAccessTime` | date/time text | Last access | S3 fixture; (round 2) S3's server code reads `tbl_contentinfo.lastAccessTime` by name and takes the newest of it and the icon table's dates (`server/lib/ingest/sessions.js:83-94`, commit `390be6a`); it tolerates a missing column, so presence on every firmware is not shown |
| a sort / order value | ? | S8 says a value from 1 to 99 in this table pins a title first. It spells it "sort prioritaire" (a translation, not a column name). On the PS4 the column is `sortPriority` (S7) | S8, name unconfirmed: gap G5 |

(round 2) The JSON columns' text form: S5's rename (measured on 13.40) parses `AppInfoJson` and
`ConceptInfoJson` and refuses to rewrite a blob unless re-serializing it gives back the same bytes
with **no whitespace** (`,` and `:` separators), **keys sorted**, non-ASCII characters left
unescaped and `/` written as `\/` (`pst.py:1942-1955`, `compact_json` / `dump_compact`, commit
`dc91bbe`). That its renames passed on the console means the console's blobs were in that form on
13.40 (rank 4; one console, one firmware).

S2 inserts a row giving only `titleId`, `titleName`, `installStatus`, `dispLocation`,
`contentStatus`, `viewCategory`, `categoryType`, `localConceptId`. That the insert succeeds on the
firmwares it supports means every other column of the console's table either has a default or
accepts NULL; it does **not** mean the shell shows a title that has only these (S2's tile is a
system app the shell already knows). An inference from S2's code, not a measured fact.

### 2.2 `tbl_conceptmetadata` (one table, one row per concept)

| Column | Type | Meaning | Source |
|---|---|---|---|
| `localConceptId` | text | The concept's key | S1, S5 |
| `conceptName` | text | The concept's name | S1, S5 |
| `icon0Info` | text | The concept's icon | S1 |
| `ConceptInfoJson` | text holding JSON | Concept data; holds `concept_name` fields (with a `size` beside each) | S5 (`docs/y2jb.md:48`, `pst.py`) |
| `metaDataPath` | text | The metadata folder of the app that gives the concept its name | S5 (`docs/y2jb.md:63`) |

### 2.3 `tbl_iconinfo_<n>` (one table per user)

The suffix: S3 takes it from the user's folder name under `/user/home`, an 8-digit hex number (so
for Ariel's first user `0x10000000`, `tbl_iconinfo_10000000`, the user id from
`ARIEL_INITIAL_USER`, `system/libs/process.h:303`; the 8-hex form is S3's own check). S5 matches the suffix as digits only, S8 shows a placeholder
of 15 characters. S3's rule is the most precise and fits the user-id folder; still a tool's choice,
not a measured fact: gap G3. (round 2) S11 (sleirsgoevy, firmware 4.xx era) calls the suffix
"[some random]"; S3's v1 fixture names a table `tbl_iconinfo_1ea2f4d9` (hex letters; fixture,
unconfirmed); S5's rename matches only `tbl_iconinfo_\d+` (digits) and ran on 13.40, so either
that console's id was all digits or its tables were skipped: not determinable. The three agree
with "the user id, as random-looking hex" but none shows a dump.

| Column | Type | Meaning | Source |
|---|---|---|---|
| `titleId` | text | The title | S1, S2, S3, S4 |
| `titleName` | text | The name shown in that user's list | S1, S5 |
| `visible` | integer (as bound) | 0 hides the tile, 1 shows it | S2 (writes it in every `tbl_iconinfo_*`), S8 |
| `playedTimeOnConsole` | integer (as read) | Play time on this console, in **seconds** (S3 reads it as seconds, rejects values above 10^9) | S3 (read unconditionally, `player_playtime.c:101`), S4. Whether every system version has it is not shown |
| `gltTotalPlayedTime` | ? | Play time on all consoles (S4's reading of the name) | S4 (selected if present) |
| `lastPlayedDateOnConsole` | date/time text | Last time played on this console | S3 (read if present, first choice) |
| `lastPlayedDate` | date/time text | Last time played (S4 takes the first 10 characters as the date and treats a value beginning with `1970` as "never") | S3 (second choice), S4 |
| `lastAccessTime` | date/time text | Last access | S3 (third choice) |
| `installStatus` | integer | S4 takes 2 as "installed" when it cannot list `/user/app`. (round 2) S4's test fixture gives 2 to two installed titles and 0 to a title played before but not installed (`renderer/tests/test_main.cpp:882-887`, commit `d273037`) | S4 (its fallback; the fixture is unconfirmed) |
| `appDrmType` (round 2) | integer (as written) | Set to 5 for an app makes "the system now think the app is free" (lifts the license lock, not the whitelist) | S11 (a manual edit, firmware 4.03 to 4.51 era; kstuff later did it itself). Other values not given |

S3's comment states that the three date columns **vary by system version**, and it parses whatever
is there with SQLite's date functions (format `auto`), so the stored form is a text date SQLite
understands, possibly with an explicit offset (S3's comment).

(round 2) The text form, as far as permissive sources show it:

| Fact | Source | Strength |
|---|---|---|
| The console's values look like `2026-11-26 13:48:25.000`: date, **one space**, time, **three fractional digits**, **no zone suffix** | S3 `server/lib/ingest/sessions.js:16-18` (code comment: the console's SQLite DATETIME strings carry no zone suffix; the code accepts any number of fractional digits) | rank 4, a tool author's statement in code, no dump shown |
| Same form in two independent fixtures: S3 `tests/make_v1_fixtures.py:30-62` (columns declared `DATETIME`, values like `2026-11-26 13:48:25.000`) and S4 `test_main.cpp:885` (`2026-11-07 19:28:57.136`) | S3, S4 | unconfirmed (fixtures), but they agree with each other and with the comment |
| Time zone: S3 treats the value as UTC (its own choice); whether the console writes UTC or local time is not stated by any source | S3 | **open** |
| "Never played": S4's code treats a value beginning with `1970` as never; S4's fixture uses an empty string, S3's fixture NULL. Three candidates, no dump | S4, S3 | **open** |
| `gltTotalPlayedTime`: S4 reads it as an integer of seconds (`ps5_system.cpp:171,206`); its fixture holds 440272 | S4 | unconfirmed |

So G6 is narrowed (separator, fraction, no suffix: rank 4, one statement and two fixtures), not
closed: zone and the "never" value stay open.

### 2.4 `tbl_concepticoninfo_<n>` (one table per user)

| Column | Type | Meaning | Source |
|---|---|---|---|
| `localConceptId` | text | The concept | S1, S5 |
| `conceptName` | text | The concept's name in that user's list | S1, S5 |
| `primaryTitleName` | text | The name of the concept's main title | S1 |
| `icon0Info` | text | The icon | S1 |
| `primaryTitleId` | text | The concept's main title id | S3 (`collect_db.c` reads it when a table has no `titleId`); (round 2) S3's server reads `primaryTitleId` and `primaryTitleName` from the `tbl_concepticoninfo*` tables by name (`sessions.js:118-124`): this table, rank 4 |
| `totalPlayedTime` | integer | Play time per concept | S3 fixture only: unconfirmed |

### 2.5 Other tables

- `tbl_version`: present on the PS4 with a `category` / `status` pair (`external_hdd_id`, S7).
  For the PS5 no permissive source names it: gap.
- No permissive source lists the full set of tables in the PS5's `app.db`; S3 and S1 list
  `sqlite_master` at run time instead of naming a fixed set.

## 3. appinfo.db on the PS5: `tbl_appinfo`

| Column | Type | Meaning | Source |
|---|---|---|---|
| `titleId` | text | The title | S1, S5, S6 |
| `metaDataId` | ? (S1 copies the value of an existing row) | An id shared by a title's rows; S1 reads it from any row of the title and reuses it for a new key | S1 |
| `key` | text | A parameter name | S1, S5, S6 |
| `val` | text | Its value | S1, S5, S6 |

Keys seen on the PS5: `TITLE` (S1, S5, S6), `TITLE_01` (S5), `TITLE_ID` (S5 fixture), `_sort`
(S5 fixture: unconfirmed), `DEEPLINK_URI` (S1: absent for the Store tile until S1 adds it). The
full key set a PS5 installer writes is not shown: gap G1. S5 (`docs/y2jb.md:74`) says a damaged
database "can delete installed games and saves": the shell trusts these files.

(round 2) A second key/value table in `appinfo.db`: S1 updates `tbl_conceptinfo` with columns
`local_concept_id`, `key`, `val` and keys `concept_name`, `concept_name_01` (`source/main.c:356-360`,
commit `86f91a0`), the concept's counterpart of `TITLE` / `TITLE_01`. Weaker than S1's other
names: S1 logs and goes on when a statement fails (`exec_update`, `main.c:89-109`), so the
table's existence is S1's expectation, not proven by a hard failure. S5's seven places (section 5)
do not name it.

## 4. sl2_log.db: where play sessions are recorded

`tbl_log` with columns `event_id`, `created_date`, `log` (a JSON text), `log_header` (holds the
user id), `record_id` (S6 reads the first four; S3 reads `event_id`, `created_date`, `log`).
Session events: `ApplicationSessionEnd` (S6, S3), whose `log` holds the title id and `totalFgTime`
/ `fgTime` in seconds (S6 sums `fgTime`). S3's fixture adds `ApplicationSessionStart`,
`ApplicationSessionEndBi`, `ApplicationSessionCrash` and an `appTitleId` field (fixture:
unconfirmed). This file is the system's own event log, not the home list; named here because it is
the other place a "last played" can come from.

## 5. What a writer puts in a row for an installed title

- **PS5, a retail or packaged title:** no permissive source shows an insert. S9 says a rebuild tool
  "fills" missing entries in `app.db` and `appinfo.db` for titles found under `/user/app`, without
  the columns. The installer's own row is not known: gap G1.
- **PS5, a system app tile:** S2 inserts the partial `tbl_contentinfo` row of 2.1 and sets
  `visible` = 1 in each `tbl_iconinfo_<n>`.
- **PS5, a rename** (to see which copies must agree): `tbl_contentinfo.titleName` and
  `AppInfoJson`'s `TITLE` / `TITLE_01`; `tbl_conceptmetadata.conceptName` and `ConceptInfoJson`;
  each `tbl_iconinfo_<n>.titleName`; each `tbl_concepticoninfo_<n>.conceptName`;
  `appinfo.db`'s `TITLE`, `TITLE_01`; the two `param.json` copies under `/user/appmeta/<id>` and
  `/system_data/priv/appmeta/<id>` (S5 `docs/y2jb.md:47-52`; S1 the same minus `param.json`).
  So a title's data is **denormalized** across both files and the per-user tables.
- **PS4** (S7, its rebuild of a missing title): one `tbl_appbrowse_*` row per user table with
  `titleId`, `contentId`, `titleName`, `metaDataPath`, `lastAccessTime`, `contentSize`,
  `installDate`, `hddLocation`, `mTime`, `category`, `sizeOtherHdd`, `parentalLevel` and the
  rest of the columns at the defaults of S7's model; plus about 50 `tbl_appinfo` key rows, among
  them `#_last_access_time`, `#_access_index`, `#_booted`, `#_mtime`, `#_size`, `_org_path`,
  `_metadata_path`, `_sort_priority`, `_uninstallable`, `_view_category`, and the SFO's own
  parameters (`APP_TYPE`, `APP_VER`, `ATTRIBUTE`, `CATEGORY`, `CONTENT_ID`, `TITLE`, `TITLE_ID`,
  `VERSION`, `SYSTEM_VER`, ...). S7 writes times as `yyyy-MM-dd HH:mm:ss.fff` in UTC (its own
  choice, `DateTimeExtensions.cs`). These are S7's values; whether they equal what the PS4 shell
  writes is not stated by S7.

## 6. Last-played and access time

| Field | Platform | Source, rank |
|---|---|---|
| `tbl_iconinfo_<n>.lastPlayedDateOnConsole`, `.lastPlayedDate`, `.lastAccessTime` (per user; which exist depends on the system version) | PS5 | 4: S3 (code), S4 (`lastPlayedDate`). Text dates |
| `tbl_iconinfo_<n>.playedTimeOnConsole` (seconds), `gltTotalPlayedTime` | PS5 | 4: S3, S4 |
| `sl2_log.db` `tbl_log`, `ApplicationSessionEnd` rows with `created_date` | PS5 | 4: S6, S3 |
| `tbl_appbrowse_*.lastAccessTime`, `lastAccessIndex`; `tbl_appinfo` keys `#_last_access_time`, `#_access_index` | PS4 only | 4: S7 |

So yes: the PS5 keeps the last-played time **per user, per title, in the user's
`tbl_iconinfo_<n>` table of app.db**, under one of three column names that depend on the system
version. Which name a given firmware uses, the text form of the value, and whether the home row's
order is computed from it (rather than from a separate order column) are not shown: gaps G5, G6.

(round 2) The order as a user sees it: S12 says the home row lists the titles played most
recently, the newest at the left, about ten of them, and that "Keep in Home" (pinning) keeps a
title there after newer ones are played. S8 says a value from 1 to 99 in `tbl_contentinfo` puts a
title first. So the behaviour is "last played, with pins first"; which column the shell sorts on
(one of the three date columns, an index, or S8's value) is still not sourced: G5 stays open for
the column, narrowed for the behaviour.

## 7. PS4 against PS5

| | PS4 (S7) | PS5 (S1 to S6, S8) |
|---|---|---|
| Per-user list | `tbl_appbrowse_<n>`, about 55 columns (S7's model) | `tbl_iconinfo_<n>` and `tbl_concepticoninfo_<n>` |
| Shared tables | `tbl_appinfo` (key/value) and `tbl_version` in `app.db` | `tbl_contentinfo` and `tbl_conceptmetadata` in `app.db`; `tbl_appinfo` in `appinfo.db` |
| Title parameters | key rows in `tbl_appinfo` only | key rows in `appinfo.db`, and a JSON copy in `tbl_contentinfo.AppInfoJson` |
| `tbl_appinfo` columns | `titleId`, `key`, `val` | `titleId`, `metaDataId`, `key`, `val` (S1) |
| Concepts (a game and its versions as one tile) | none | `localConceptId`, `tbl_conceptmetadata`, `tbl_concepticoninfo_<n>` |
| Hide | `visible` in `tbl_appbrowse_<n>` | `visible` in `tbl_iconinfo_<n>` |
| Last played | `lastAccessTime` in the browse table, `#_last_access_time` key | `lastPlayedDateOnConsole` / `lastPlayedDate` / `lastAccessTime` in the icon table |

PS4-only facts (do not carry them to the PS5 without a PS5 source): every column of
`tbl_appbrowse_*`, every `tbl_appinfo` key starting with `#` or `_`, `tbl_version` and
`external_hdd_id`, the time format of section 5.

## 8. Gaps

Status after round 2 (2026-12-10; about 30 searches and fetches, GitHub code search for every
column name of this file, licenses checked first): no gap closed outright; four narrowed.

- **G1, the installer's row: open, narrowed.** No permissive source shows the full
  `tbl_contentinfo`, `tbl_iconinfo_<n>` or `appinfo.db` rows the PS5 writes for an installed
  title. Round 2 adds: the JSON columns' exact text form (S5, 13.40), `appDrmType` (S11),
  `tbl_contentinfo.lastAccessTime` and `tbl_concepticoninfo_<n>.primaryTitleId` read by code (S3),
  `appinfo.db`'s `tbl_conceptinfo` (S1, weak). The one permissive-looking rebuild tool, S9's
  `jeroendev-one/ps5-db-rebuilder-ext`, has no license: not read.
- **G2, where `tbl_appinfo` lives: open.** `appinfo.db` by S1, S5, S6 (PS5); `app.db` on the PS4
  (S7). Whether the PS5's `app.db` also has one is open.
- **G3, the per-user suffix: open, narrowed.** 8 hex digits of the user's `/user/home` folder
  (S3's rule), "random" (S11), hex letters in a fixture (S3); S5's digits-only match is not
  explained. No dump.
- **G4, meanings of the codes: open.** `installStatus` 2 = installed, 0 = not installed rests on
  S4's fallback and fixture only; `contentStatus`, `dispLocation`, `categoryType`, `viewCategory`
  have only S2's values; `appDrmType` 5 = "free" (S11).
- **G5, the order: open for the column, narrowed for the behaviour** (last played first, pins
  kept: S12, S8).
- **G6, types and text forms: open, narrowed.** Still no `CREATE TABLE` text from the console (no
  SQL type, default, key or index sourced; the fixtures' `DATETIME`, `TEXT PRIMARY KEY` are their
  authors' models). Date form `YYYY-MM-DD HH:MM:SS.fff`, no suffix (rank 4, S3's statement and two
  fixtures); time zone and the "never" value open.
- **G7, add-on content: open.** No permissive PS5 source names an add-on database or its tables.
- **G8, firmware: open, narrowed.** S5's names and JSON form are from 13.40; S4's from 12.70;
  S11's `appDrmType` from the 4.xx era; S2 runs on 10.00 to 13.60. None gives a full column list
  for any version.

Leads not used (license): search summaries show issues and pull requests of excluded GPL
repositories (`Euphoric-Dev/HomeHider` issue 6, `marcelorsdd/OpenPSApp` issue 18 and pull
request 19, `xvvulcanvx/PS5-TabShifter` issue 1, `freefelt/StoreTileHider-PS5` issue 1) that seem
to quote a console's column list, other column names and firmware differences. Nothing here
comes from them; whether issue text written by users may be read is the author's decision.

All of these close at once with one dump of the two files from a PS5 (the `.schema` text and a
row of one installed title), which would be rank 1 or a rank 4 with a known firmware. psdevwiki's
PS5 `App.db` page, read in a browser by the author, may also close G3, G4 and G6.

## Excluded (license)

Exist, not read (code, tests and documents), no content taken:

- GPL-3.0: `itsPLK/ps5-pkg-manager` (S10's repository), `marcelorsdd/OpenPSApp`,
  `leolobato/playden-ps5`, `griches/PS5_ArtSwap`, `freefelt/StoreTileHider-PS5`,
  `Euphoric-Dev/HomeHider`, `lazyboy6791/PS5HomeScreenManager`, `phantomptr/ps5upload`,
  `notmaj0r/CheatRunner`, `notmaj0r/ProsperoMgr`, `EchoStretch/kstuff-ng`,
  `EchoStretch/dump_installer`, `knutwurst/ps5-patchdl`, `quer3q/kraken-mount`,
  `bps2414/lineup`, `elripalda/psgfx`, `X-F1REBALL-X/wk-store`, `xXBneutzerNameXx/PS5-Cleanup`,
  `strongt1me/PS5-Dump-Image-Converter`, `GronedWaffel/etahen-11.00-13.60`, and other hits of a
  code search for the table names. GPL-2.0: `medfa12/prosperismo-public`,
  `exhaustiblewizard/voldemort`. AGPL-3.0: `SvenGDK/PS-Multi-Tools`.
- No license: `TOSanthony/dashboard`, `xvvulcanvx/PS5-TabShifter`, `EchoStretch/kstuff-lite`,
  `duxiaoxiong/playvault`, `Phoenixx1202/Save-Tool-Manager`, `ItssJustAaron/PSN-HUB2`,
  `aloksaurabh/elf-arsenal`, `Nazky/Y2JB-WebUI`.
- (round 2) GPL-3.0: `ramalhoboss/PlayBridge`, `ensamvarg360/spela`, `LisherSong/PS5-Mango`,
  `heydemoura/pkg-shelf`, `Swordpdf/PS5SX2`, `gasb07/ps4mount`, `kerrdec97/ps5-exfat-builder`
  (`LICENSES/GPL-3.0.txt`), `Blaze414/ps5-theme`, `Epinorr/y2jb-update-blocker`,
  `ItsJokerZz/nexHEN`, `MisterTemaki/MediaPlayerClassicPS5`, `RafaelNGP/psbox-cloud-gaming`,
  `Sammsamy02/ps5-mod-project-handoff`, `StonedModder/Prospero-Menu`,
  `TheCriicom/omega-dashboard`, `XavyProd-Git/pkg-mutant-shop`, `barisyild/airpsx`,
  `c0w-ar/ps5-sd-tool`, `ciss84/etaHEN-Plugins-v2.2`, `leobbaroni/ps5-unimount`,
  `lz-anonz/Elf-Arsenal-App`, `niakw/NiakPS5`, `noan511ee-dot/PBOX-PS4`, `paolellad79/VesevOS`,
  `rdiol12/PS5Library`, `sainsaji/EVO-PLAYER-PS5`, `LightningMods/Itemzflow`,
  `Darkatek7/ProsperoThemes`, `etaHEN/etaHEN`, `EchoStretch/dump_runner`, `tidewell/HyperStuff`,
  `p0mpurin/Kasumi`, and every kstuff copy (`sqlite_triggers.c` holds `appDrmType` code; kstuff-ng
  is GPL-3.0). No license: `jeroendev-one/ps5-db-rebuilder-ext` (S9's tool),
  `buzzer-re/playstation_research_utils`, `Lithiumwow/Kstuff`, `Yash8077/SaveState`,
  `nexgen999/evoX-CoreOS-WebUI`, `thanhsondev/PSVIETHOA-FPKG-Builder`,
  `zjoenguyenz/J13-Homebrew`, a gist by SvenGDK on `AppInfoJson`. All rights reserved:
  `desstannsoftware/ps5-pkg-folderizer`. Read and found without `app.db` use (MIT):
  `ArkSama/PS5-Lapy-JB-Daemon`.
- AnyPS5: excluded entirely.
- A web search summary quoted issues and pull requests of some of these GPL repositories (a split
  of the database into two files on some firmwares, a firmware without `playedTimeOnConsole`).
  Those summaries are not used; the facts above come from S1 to S9, S11 and S12 only.
- S10 (ps5-pkg-manager) is GPL-3.0. `research/storage-layout-spec.md:17,51` cites its
  `ARCHITECTURE.md` for paths; this file uses no fact from it (the `app.db` and `appinfo.db`
  paths come from S1 to S9) and flags the license for the author.

## Verdict

**Partial.** Enough is sourced (rank 4, permissive) to **read** a PS5 `app.db` and to describe its
shape: the four table families, the shared/per-user split, the join through `localConceptId`, the
`appinfo.db` key/value table, and that the last-played time sits per user in `tbl_iconinfo_<n>`
(three possible column names). It is **not** enough to propose Ariel **writing** rows as the PS5
does: no `CREATE TABLE` text (types, defaults, keys), no installer row (G1), no meaning for the
status codes (G4), no date text form (G6), no ordering rule (G5), and the column set changes with
the firmware (G8). A proposal can lead with this shape and leave those as "to decide", or wait for
one dump of `app.db` and `appinfo.db` (schema and one installed title's rows) from a PS5 of a
stated firmware, which settles G1 to G6 at once.

**Round 2 (2026-12-10): still partial.** The permissive pool is nearly exhausted: almost every
PS5 tool that writes these tables is GPL-3.0 or unlicensed, including the only PS5 rebuild tool.
Round 2 narrowed four gaps with rank-4 facts: the date text form (`YYYY-MM-DD HH:MM:SS.fff`, no
zone suffix; zone and "never" open), the JSON columns' exact form (compact, sorted keys, `\/`;
13.40), the home row's behaviour (last played first, pins kept; the column open), and the
firmware each source ran on. Enough to write a reader, and to write dates and JSON in the form
the sources report (that the shell accepts Ariel-written values is not shown); still not enough to
claim an installer's row, a schema, or the sort column. The dump from a PS5 of a stated firmware remains the one step that closes G1 to G6.

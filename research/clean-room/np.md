# libSceNpTrophy2 and libSceNpUniversalDataSystem: the behaviour a title sees (clean-room specification)

Status: written 2026-12-21 on `main`, step 1 of the clean-room rewrite (`research/clean-room/README.md`)
of `system/libs/np_trophy2.c` (everything but contexts, handles, the unlock callback, the trophy
list and the icon stops) and of `system/libs/np_uds.c` (the event post, size estimate and text).
The read-only audit of 2026-12-08 rates the trophy statistics, the unlock path, the package reader,
the language table and the record format H or M, and the UDS post, size and text code H. This file
is the whole input of the implementer for those two files. The other NP libraries of the same lot
(libSceNpManager's state callbacks, libSceNpCommerce, libSceNpAuth, libSceNpAuthAuthorizedAppDialog)
are in `research/clean-room/np-auth.md`; one cut script serves both. Nothing here describes how
another implementation is built.

## 0. Rules for the implementer

- Read: this file; `research/clean-room/README.md`; what remains of `system/libs/np_trophy2.c` and
  `system/libs/np_uds.c` after the cut; `system/libs/np_trophy2.h`, `system/libs/json_read.h`,
  `system/libs/json_read.c`, `system/libs/process.h`; `system/test_np_trophy2.c`,
  `system/test_np_uds.c`, `system/Makefile`, `system/libs/nid_table.c`; `docs/PS5-ALIGNMENT.md`
  (the row "Trophy statistics: only `latest` and `max`, and a text filter of Ariel's");
  RFC 8259 (JSON), the MessagePack specification (msgpack.org, public), Unicode / UTF-8 (RFC 3629),
  BCP 47 (language tags), POSIX `rename(2)` / `fsync(2)`.
- Do **not** read: `private/references/` (AnyPS5 and shadPS4 are GPL-2.0; Kyty and prosper are
  evidence for the spec writer only); the removed code in any form (`git log -p`, `git show`,
  `git blame`, `git diff` or an old checkout of the two files); `private/license-audit-20261208/`;
  `research/libSceNpTrophy2-spec.md` and `research/libSceNpUniversalDataSystem-spec.md` (they
  describe the old design step by step, with the emulator's function names).
- Run the cut with `bash research/clean-room/cuts/np.sh` from the repository root **without opening
  the script**. It prints only line counts. It refuses (exit 1, nothing changed) if any of its files
  changed since this spec was written; then ask the main session. It also cuts the files of
  `np-auth.md`: run it once for the whole lot.
- Ranks are those of `docs/PS5-ALIGNMENT.md`, "When the sources disagree": 2 Sony's own data in the
  author's dump (here: the `trophy00.ucp` and `uds00.ucp` of the five titles in `private/games/`,
  read by the spec writer on 2026-12-21; only counts are given here) and a title's call site;
  4 a third party's firmware reading as an emulator's note reports it; 5 two emulators that agree;
  6 one emulator alone. Where a fact is cited to an emulator, it is restated so the source is not
  needed. Nothing here was measured on a PS5.
- Ariel runs titles offline (`docs/DECISIONS.md`, the author 2026-11-07). Trophies are local on a
  console (they unlock offline and sync later), so this library works fully offline. A case whose
  console answer is not known **stops the run** with a named message (the "no false-positive stubs"
  rule): never invent a success.
- Log lines (`[trophy2] ...`, `[uds] ...`) are in your own words. Each refusal, skipped definition
  and changed statistic named below gets one line naming the object and the reason.

## 1. The cut

`bash research/clean-room/cuts/np.sh` (tried on a copy 2026-12-21: exit 0, every marker in place, a
second run refused). In the two files of this spec it removes:

- `np_trophy2.c`: the header comment (a marker line takes its place) and everything after the
  third icon stop: the four queries `sceNpTrophy2GetTrophyInfo`, `sceNpTrophy2GetTrophyInfoArray`,
  `sceNpTrophy2GetGameInfo`, `sceNpTrophy2GetGroupInfo`, the two internal entry points of
  `np_trophy2.h`, and everything that served them. What stays: the SPDX line, the includes, the two
  error constants, the context table and `sceNpTrophy2CreateContext` / `DestroyContext` /
  `RegisterContext` / `CreateHandle` / `DestroyHandle` / `RegisterUnlockCallback` /
  `UnregisterUnlockCallback` / `ShowTrophyList` / `GetRewardIcon`, and the three icon stops
  (`GetGameIcon`, `GetGroupIcon`, `GetTrophyIcon`). The audit rated them clean. Do not change them.
- `np_uds.c`: the header comment, the event-text and size sections, and
  `sceNpUniversalDataSystemPostEvent`, `sceNpUniversalDataSystemEventEstimateSize`,
  `sceNpUniversalDataSystemEventToString` with what served them. What stays: the event model
  (objects, arrays, deep copies), the contexts, handles, `Initialize` / `Terminate` /
  `GetMemoryStat`, `CreateEvent` / `DestroyEvent` and every property setter. Do not change their
  behaviour; you may use the static helpers that remain (a lookup by key, the context owner).
- Write a new header comment for each file (sources as cited here, ranks, the offline rule).
- `np_trophy2.h` is not cut: it is the internal contract (section 5). Its comment names the old
  design; reword the comment, keep the declarations.

## 2. Common facts

- **Calling convention.** SysV x86-64; every function is reached through `system/libs/nid_table.c`
  (libSceNpTrophy2 16 rows, libSceNpUniversalDataSystem 39 rows). Every function returns `int`.
- **Error codes.** libSceNpTrophy2: INVALID_TROPHY_ID `0x8055390A`, ICON_FILE_NOT_FOUND `0x80553911`
  (AnyPS5 and KytyPS5 as AnyPS5's note reports, rank 6). libSceNpUniversalDataSystem: INVALID_ARGUMENT
  `0x80553102`, INVALID_EVENT_NAME `0x8055310D`, INVALID_KEY `0x80553114`, NULL_VALUE `0x80553115`,
  NULL_EVENT `0x80553116`, NULL_OBJECT `0x80553119`, NULL_ARRAY `0x8055311A` (AnyPS5, rank 6;
  `0x80553102` also KytyPS5's).
- **A service label** (`uint32_t`) picks the title's data: `/app0/sce_sys/trophy2/trophyNN.ucp`
  and `/app0/sce_sys/uds/udsNN.ucp`, NN the label in two decimal digits (rank 2: every title read
  ships `trophy00.ucp` and `uds00.ucp` at these paths; titles call with label 0).
- **The container** (rank 2, all ten files of the five titles agree; title A's was the first read,
  2026-11-08): big-endian. At 0 the magic `0xB228C60A`; at 4 the version, 1; at 8 the container's
  size, u64 (equal to the file's size in all ten); at 0x10 the file count, u32; at 0x14 the table's
  offset, u32 (0x40 in all ten); the rest of the 0x40-byte header is not read. The table: a 0x20-byte
  header (all zero in the ten), then 0x40 bytes per file: the name, NUL-padded, in the first 0x20
  bytes; the file's offset (u64) at 0x20 and length (u64) at 0x28; the last 0x10 bytes zero in all
  500 entries, not read. File data lies after the table. No compression, no encryption.
- **What a trophy container holds** (rank 2): `tropconf.json`, one `tropmeta_<tag>.json` per
  language, and PNG icons. `tropconf.json`: `schemaVersion`, `trophySetVersion`, `platform`,
  `trophyNpCommId`, `udsNpCommId`, `defaultLanguage` (a tag), `languages` (the tags shipped),
  optionally `groups` (an array of `{id}`, two of the five titles), and `trophies[]`. Each trophy:
  `id` (a string of digits in all 371), `grade` one of `P`, `G`, `S`, `B`, `hidden` and `hasReward`
  (booleans), optionally `groupId` (a string of digits, 143 trophies), `platinumTrophyId` (223
  trophies) and `unlockCondition` {`udsStatId` (digit string), `comparator`, `targetValue` (digit
  string), `progressive` (boolean), sometimes `locations`}. All 5 platinums have no
  `unlockCondition`; all 366 other trophies have one; every comparator seen is `ge`.
  `tropmeta_<tag>.json`: `metadata.titleMetadata.name`, `metadata.trophyMetadata[]` {`id`, `name`,
  `detail`, optionally `reward`}, optionally `metadata.groupMetadata[]` {`id`, `name`}.
- **What a rules container holds** (rank 2): `stats_definition.json` (`statDefinitionArray[]`:
  `statId`, `statName`, `aggregation`, `dataType`, and some of `minValue`, `maxValue`,
  `initialValue`, `initialValueArray`, `definitionGroup`, `enumDefinition`, `origin`, `sourceId`),
  `stats_extraction.json` (`statsExtractionRuleArray[]`: `condition` {`eventName`, optionally
  `property` {`path`, `comparator`, `value`}} and `action` {`output` {`statId`, ...}, optionally
  `input` and `convert`}), `events_definition.json`, `enum_definition.json`. Counts over the five
  titles: aggregations `count` 344, `collection` 45, `eachLatest` 30, `max` 16, `latest` 15; data
  types `uint64` 345, `enumSet` 50, `enumStatusSet` 30, `int32` 12, `enum` 10, `uint32` 3; 454 rules:
  418 with a `property` filter (comparator `==` in all, `value` a string in all: 345 digit strings,
  73 other text, `path` always `$.<name>`), 110 with an `input` (always `$.<name>`), 344 with only an
  `output`, 38 with a `convert`.
- **The system events** (rank 2, `events_definition.json` of all five): `_UnlockTrophy` with
  `$._trophy_id` int32; `_UpdateTrophyProgress` with `$._trophy_id` int32 and `$._trophy_progress`
  int32.
- **How the titles' data ties trophies to statistics** (rank 2): each of the 344 non-progressive,
  non-platinum trophies names a `count` statistic of type `uint64`, target `"1"`, written by exactly
  one rule: event `_UnlockTrophy`, filter `$._trophy_id == "<that trophy's id>"`, no input. Each of
  the 22 progressive trophies names a `max` statistic fed by the title's own events (21) or by
  `_UpdateTrophyProgress` (1). AnyPS5's note reports the same shape in 94 titles (rank 4 for the
  survey).

## 3. The functions

### 3.1 libSceNpTrophy2 (the four queries; contexts and handles stay as they are)

A **trophy** read from the data has: its id (0..2147483647), its grade (platinum 1, gold 2, silver
3, bronze 4, from `P`, `G`, `S`, `B`; AnyPS5 and KytyPS5, rank 6), its group (the `groupId`, or -1,
the base game, without one; rank 6), hidden, has-reward, the platinum it names (or none), and, from
`unlockCondition`, a statistic id, a comparator (`ge`, `gt`, `le`, `lt`), a target and the
progressive flag. It **has a progress target** when it is progressive and has a target value. Its
texts (name, detail, reward; "" when the chosen `tropmeta` file has no entry) come from one
`tropmeta` file: the system language's tag (section 4.1, `sceSystemServiceParamGetInt` id 1), else
`en-US`, else the file's `defaultLanguage` (rank 6; title A ships no `en-US`, so its texts are its
`defaultLanguage` `en-GB`). A number in these files may be a JSON number or a string of digits (the
titles use strings; the tests use both).

**The groups** of the data: every group id the trophies use (the base game -1 included when a
trophy has no `groupId`), in ascending id. The base game's name is the title's name
(`titleMetadata.name`); another group's name is the `name` of the `groupMetadata` entry with its id
(an entry without an id or without a text name does not count; with several, the last one wins), ""
when there is none (rank 6; AnyPS5's model).

**Loading.** The data of a label is read once, at its first use, and kept for the run. No trophy
container: the title has no trophy data for that label (the queries stop, unlocks are stored
unchecked, section 3.3). A container that does not fit section 2's format, a missing
`tropconf.json`, no `trophies` array or `defaultLanguage`, no usable `tropmeta` file, a trophy
without a valid id or grade, a repeated id, a `groupId` or `platinumTrophyId` or `udsStatId` that
is not an id: the run stops with a line naming the file and the problem (Ariel's rule: a title's
damaged data is not guessed at). A `targetValue` or comparator that is missing or not usable is not
a stop: the trophy then never unlocks through its statistic, and a load line says so.

**The records** of a user and label: which trophies are unlocked, each with its unlock time (an
`SceRtcTick`, microseconds since 0001-01-01 UTC, from `ariel_rtc_current_tick`), and the kept value
of each statistic. They live under the system root at `/user/trophy2/nobackup/<title id>/` (the
prefix is the console's, rank 4, `sdk/PROPOSAL-storage-layout.md`; the names below it and the file
format are Ariel's: section 7, T1). Read at first use, written at every change so that a crash never
leaves a half-written record (write a new file, flush it to disk, rename it over the old one), kept
across runs. A record that cannot be read as its format stops the run naming the file.

**Output records** (all in the title's memory; offsets in bytes; KytyPS5 asserts the sizes, as
AnyPS5's note reports, rank 6; title E's call passes 32-byte data entries, rank 2):

- `SceNpTrophy2Progress`, 16: `int32 type` 0 (1 = a value, 0 = none), 4 reserved bytes, `uint64 value` 8.
- `SceNpTrophy2Details`, 1312: `int32 trophyId` 0, `int32 trophyGrade` 4, `int32 groupId` 8, `bool
  hidden` 12, `bool hasReward` 13, 2 reserved, `Progress target` 16, `char name[128]` 32,
  `char description[1024]` 160, `char reward[128]` 1184.
- `SceNpTrophy2Data`, 32: `int32 trophyId` 0, `bool unlocked` 4, 3 reserved, `Progress progress` 8,
  `uint64 timestampTick` 24.
- `SceNpTrophy2GameDetails`, 152: `uint32 numGroups, numTrophies, numPlatinum, numGold, numSilver,
  numBronze` at 0..20, `char title[128]` 24.
- `SceNpTrophy2GameData`, 24: `uint32 unlockedTrophies, unlockedPlatinum, unlockedGold,
  unlockedSilver, unlockedBronze, progressPercentage`.
- `SceNpTrophy2GroupDetails`, 152: `int32 groupId` 0, `uint32 numTrophies, numPlatinum, numGold,
  numSilver, numBronze` at 4..20, `char title[128]` 24.
- `SceNpTrophy2GroupData`, 32: `int32 groupId` 0, `uint32 unlockedTrophies, unlockedPlatinum,
  unlockedGold, unlockedSilver, unlockedBronze, progressPercentage` at 4..24, 4 reserved.

Every output record a query writes is zeroed first, so reserved bytes and text tails read 0. A text
longer than its field is cut so that it ends with a NUL and never splits a UTF-8 character (the cut
falls before the first byte of the character that does not fit). Hidden trophies report their
texts like any other (rank 6).

**The stops shared by the queries** (each is "not known" on the console; AnyPS5 answers
placeholders or throws, rank 6): the context was never created or was destroyed; the title has no
trophy data for the context's label; and, per function, the null outputs named below. These stop
before any error code is chosen. The handle argument is not checked (a handle has no state).

#### sceNpTrophy2GetTrophyInfo(int context, int handle, int trophyId, SceNpTrophy2Details *details, SceNpTrophy2Data *data) (`EwNylPdWUTM`)

- Both outputs null: stop. Then the shared stops.
- `trophyId` not in the data: `0x8055390A`, nothing written (AnyPS5 and KytyPS5, rank 6).
- Else 0. `details` (if not null): id, grade, group, hidden, has-reward; `target` = {1, target}
  for a trophy with a progress target, else {0, 0}; the three texts. `data` (if not null): id;
  `unlocked` for the context's user; `timestampTick` its unlock time (0 while locked); `progress`,
  for a trophy with a progress target, = {1, v} with v the target once unlocked, else the kept
  statistic capped at the target (0 when the statistic has no kept value); {0, 0} otherwise.
- Title A calls it for trophies 0 to 33 with both outputs (board run 2026-11-08, rank 2).

#### sceNpTrophy2GetTrophyInfoArray(int context, int handle, uint32_t offset, uint32_t limit, SceNpTrophy2Details *detailsArray, SceNpTrophy2Data *dataArray, uint32_t *count) (`y3zHpdZO6ME`)

- `count` null: stop. Then the shared stops.
- The data's trophies in **ascending id** (whatever their order in the file), the first `offset`
  skipped, at most `limit` taken; entry k of each non-null array is exactly what GetTrophyInfo
  writes for that trophy; nothing is written past the entries taken; `*count` = the entries taken
  (0 for an offset past the end or a limit of 0); 0. Either array or both may be null (AnyPS5,
  rank 6).
- Title E (`eboot.bin+0x9774623`, read statically, rank 2): data array only, details null, into a
  zeroed buffer of `limit` 32-byte entries, count preset to 0; on 0 it keeps `*count` entries.

#### sceNpTrophy2GetGameInfo(int context, int handle, SceNpTrophy2GameDetails *details, SceNpTrophy2GameData *data) (`4IzqhhUQ3nk`)

- Both outputs null: stop. Then the shared stops. Else 0.
- `details`: the number of groups (the base game counts when used), of trophies, of each grade;
  `title` the title's name. `data`: the context's user's unlocked trophies, in all and per grade,
  and the progress percentage (section 4.2).

#### sceNpTrophy2GetGroupInfo(int context, int handle, int groupId, SceNpTrophy2GroupDetails *details, SceNpTrophy2GroupData *data) (`DoZWauG8mu0`)

- Both outputs null: stop. Then the shared stops. A `groupId` that is not one of the data's groups
  (a `groupMetadata` entry alone does not make a group): stop (AnyPS5 throws, rank 6). Else 0.
- The same counts as GetGameInfo over the group's trophies only, with `groupId` in both records and
  the group's name as `title`.

### 3.2 libSceNpUniversalDataSystem (the three cut functions; the rest stays)

**sceNpUniversalDataSystemPostEvent(int context, int handle, const SceNpUniversalDataSystemEvent *event, uint64_t options)** (`CzkKf7ahIyU`)

- `event` null, or not an event `CreateEvent` returned and `DestroyEvent` has not freed: stop (no
  source gives the console's code). Otherwise the answer is 0, whatever happens next (AnyPS5, rank
  6; KytyPS5 has errors for an unknown context, not verified, as AnyPS5's note reports). The handle
  and options are not read.
- Offline, nothing is sent. The event goes to libSceNpTrophy2 for the context's owner (the user and
  label given to `CreateContext`):
  - named `_UnlockTrophy`, with a top-level property `_trophy_id` that is an Int32 of 0 or more, to
    a live context: an unlock of that trophy (section 3.3). Without `_trophy_id`, with one of another
    type or negative, or to a context never created or destroyed: nothing, and one `[uds]` line
    gives the reason. Such an event does not go to the statistics rules (see section 7, T3).
  - any other name (`_UpdateTrophyProgress` included), to a live context: the statistics rules
    (section 3.3). To a context never created or destroyed: nothing.
- The log shows the first 64 posted events that are not `_UnlockTrophy` in full, in the text form
  of EventToString (Ariel's choice: a title can post thousands).

**sceNpUniversalDataSystemEventEstimateSize(const SceNpUniversalDataSystemEvent *event, uint64_t *size)** (`+s14jq-KGYw`)

- `event` null: `0x80553116`. Else `size` null: `0x80553102`. Else writes the estimate, 0 (AnyPS5,
  rank 6). The value is Ariel's choice (section 7, U1). The 13.42 module compares a packed size with
  0x5000 bytes in CreateEvent (AnyPS5's note, firmware disassembly, rank 4): not modelled.

**sceNpUniversalDataSystemEventToString(const SceNpUniversalDataSystemEvent *event, char *buf, uint64_t size, uint64_t *length)** (`vj6CQGWtEBg`)

- `event` null: `0x80553116`. Else `buf` null and `length` null: `0x80553102`. Else 0 (AnyPS5,
  rank 6).
- `buf` null with `length` given: only the length is written (`size` ignored). `buf` given: the
  text's first `size - 1` bytes at most, then a NUL; nothing when `size` is 0. `length` (when given)
  receives the whole text's length without the NUL, also when the text was cut.
- The text is Ariel's own (the console's is not known, AnyPS5's note says its own is a debug form):
  section 7, U2. It shows the event name and every property with its key and value, in insertion
  order, nested objects and arrays included.

### 3.3 The trophy side of a posted event (observable through the queries)

**An unlock posted for trophy N** (user U, label L):

- With trophy data for L: N not in the data, N a platinum, or N a trophy with `progressive` true:
  not stored, one `[trophy2]` line says which (AnyPS5 and KytyPS5, rank 6; a progressive trophy
  moves only through its statistic). Otherwise N becomes unlocked with the current time, unless it
  already is (its first time is kept).
- Without trophy data for L: any N of 0 or more is stored (AnyPS5, rank 6).
- **The platinum.** After any trophy T becomes unlocked (by either path), if T names a platinum P
  that is in the data, has grade platinum and is locked, and every trophy naming P is now unlocked,
  P becomes unlocked too, with a time not earlier than T's (KytyPS5 and AnyPS5, rank 6; trophies
  that name no platinum are not required. In the five titles, rank 2: all 223 base-game trophies
  other than the platinums name it, and none of the 143 trophies with a `groupId` names one).

**Statistics** (Ariel's reading of the titles' rules, section 2; `docs/PS5-ALIGNMENT.md` records
the deviation):

- A **statistic definition** is used when its `aggregation` is `latest` or `max` and its `dataType`
  is `uint32` (0..2^32-1), `uint64` (0..2^64-1) or `int32` (0..2^31-1: only values of 0 or more are
  kept). `minValue` and `maxValue`, when present, narrow that range (each must lie in the type's
  range, and `maxValue` not below `minValue`). A `max` statistic starts from `initialValue` when
  present (it must lie in the range), else from `minValue`, else 0. Every other aggregation or type
  is skipped (one load line lists their ids), as is a definition with a bad range or a repeated id
  (the first one is kept).
- A **rule** is used when its condition is an `eventName` alone, or an `eventName` with one
  `property` whose `comparator` is `==`, whose `path` is a property path and whose `value` is an
  unsigned integer (a number or a digit string) or another string; its action has exactly the
  members `input` (a property path) and `output` (with `statId`); and the output names a used
  statistic. A **property path** is `$.` followed by one or more names of letters, digits and `_`,
  joined by single dots. Every other rule is skipped (one line each, or one counting line for the
  rules that write a skipped statistic).
- **An event's properties as paths**: a top-level key `k` is `k`; a key `j` of an object stored at
  key `k` is `k.j` (and so on down); an array is one value at its key, never entered. An Int32,
  UInt32, Int64 or UInt64 of 0 or more is an unsigned integer; a String is a text; every other value
  is neither.
- **Applying an event** of name E: each used rule for E whose filter passes (none, or the property
  at the filter's path is an unsigned integer equal to a numeric filter value, or a text equal to a
  text filter value) takes the property at its input path. If that property is missing, not an
  unsigned integer, or outside the statistic's range, nothing changes and the rule's first such
  problem in the run is logged once. Else the statistic's kept value becomes: for `max`, the largest
  of its kept value, the posted value and its starting value; for `latest`, the posted value. A
  change is logged and persisted.
- **Unlocking by statistic**: after every event that at least one rule accepted, each trophy that
  is not a platinum, has a statistic, a usable target and comparator, is locked, and whose
  statistic's kept value compares true against its target (`ge` >=, `gt` >, `le` <=, `lt` <) becomes
  unlocked (with the platinum rule above). A progressive trophy unlocks only this way.
- **Load lines** (not stops): a trophy whose statistic has no usable target or comparator; a
  progressive trophy whose statistic is skipped or written by no rule ("never unlocks").
- **No rules container** for the label: posted events change no statistic (one load line). A rules
  container without either JSON file or either array: stop (Ariel's rule for the title's data).

## 4. Constants and tables

### 4.1 The language tag of the system language (sceSystemServiceParamGetInt id 1)

The numbers are the PS4/PS5 SDK's language numbers as **Kyty** (MIT, `source/emulator/src/Libs/
LibSystemService.cpp`, the `PARAM_LANG_*` constants; to be cited in `THIRD-PARTY.md` if the table
is taken) and AnyPS5 agree (rank 5). The tags are those the titles' own data spells (`languages`
lists and `tropmeta_<tag>.json` names of the five titles, rank 2):

| # | Language | Tag | # | Language | Tag |
|---|---|---|---|---|---|
| 0 | Japanese | ja-JP | 16 | Polish | pl-PL |
| 1 | English (US) | en-US | 17 | Portuguese (Brazil) | pt-BR |
| 2 | French | fr-FR | 18 | English (UK) | en-GB |
| 3 | Spanish | es-ES | 19 | Turkish | tr-TR |
| 4 | German | de-DE | 20 | Spanish (Latin America) | es-419 |
| 5 | Italian | it-IT | 21 | Arabic | **needs a source** |
| 6 | Dutch | nl-NL | 22 | French (Canada) | fr-CA |
| 7 | Portuguese (Portugal) | pt-PT | 23 | Czech | cs-CZ |
| 8 | Russian | ru-RU | 24 | Hungarian | hu-HU |
| 9 | Korean | ko-KR | 25 | Greek | el-GR |
| 10 | Chinese (traditional) | zh-Hant | 26 | Romanian | **needs a source** |
| 11 | Chinese (simplified) | zh-Hans | 27 | Thai | **needs a source** |
| 12 | Finnish | fi-FI | 28 | Vietnamese | **needs a source** |
| 13 | Swedish | sv-SE | 29 | Indonesian | id-ID |
| 14 | Danish | da-DK | 30 | Ukrainian | uk-UA (tag rank 2; the number 30 **needs a source**) |
| 15 | Norwegian | no-NO | | | |

A language with no tag, or a number outside the table, falls back to `en-US` then `defaultLanguage`.
Section 7, T5.

### 4.2 The progress percentage

`progressPercentage` = unlocked points x 100 / all points, rounded down, over the trophies counted
(the game, or one group); 0 when they have no points. Points: gold 6, silver 2, bronze 1, platinum 0
(AnyPS5 after KytyPS5, rank 6). Sony's published points per grade (gold 90, silver 30, bronze 15)
stand in the same 6:2:1 proportion; whether the PS5's own percentage leaves the platinum out is
**not known** (section 7, T6).

### 4.3 Needs a source or Ariel's own choice

| Item | Old value | Status | Recommendation |
|---|---|---|---|
| Trophies per container | at most 1000 | the emulator's own limit | no fixed limit (memory only) |
| Groups per container | at most 50 | the emulator's own limit | no fixed limit |
| Files per container | at most 4096 | the emulator's own limit | none; the table must fit inside the file |
| One JSON file read whole | at most 16 MiB | Ariel's | keep, a named stop above it |
| Labels with data loaded / user-label records open in one run | 4 / 8 | Ariel's | implementer's choice; a named stop past any bound |
| JSON nesting 64, values 1 << 20 | in `json_read.c` (not cut) | the emulator's own limits, `json_read.h` says | out of this step; queue for the main session |
| EventToString text, EventEstimateSize value | the emulator's | not console facts | section 7, U1, U2 |
| The record format and file names | the emulator's | not console facts | section 7, T1 |

## 5. Internal contract

- **Exported to titles:** the four queries of 3.1 and the three functions of 3.2 with the signatures
  above (the `nid_table.c` prototypes are `void f(void)`, used only for the address).
- **`np_trophy2.h`** (kept): `ariel_trophy2_post_unlock(int32_t user, uint32_t label, int32_t
  trophy_id)` and `ariel_trophy2_post_event(int32_t user, uint32_t label, const char *name, const
  struct trophy2_property *props, unsigned n)`, with `struct trophy2_property {path, kind, value,
  str, text}` and the kinds OTHER, UNSIGNED, STRING. `np_uds.c` calls them (no lock of its own held);
  `test_np_uds.c` replaces them with stand-ins and `test_np_trophy2.c` calls them directly. Meaning:
  `path` the property path without `$.` (3.3), `kind` and `value` / `str` per 3.3, `text` the value
  in the text form of EventToString (for the log). Everything passed is valid only during the call.
  Both functions take any thread; libSceNpTrophy2 serialises its own state.
- **What libSceNpTrophy2 may use** (`test_np_trophy2.c` stubs exactly these, so a new one needs a
  stub there): `ariel_app0_path` (declared in the file, maps `/app0/...`; non-zero when the file
  does not exist), `sceSystemServiceParamGetInt`, `ariel_title_id`, `ariel_root_path`,
  `ariel_mkdir_p`, `ariel_root_own_fd` (give each file Ariel creates under the root to the owner
  under sudo), `ariel_rtc_current_tick`, the `json_read.h` reader, `ariel_stop`, `ARIEL_CALL`.
- **Trophy unlock notices do not reach the launcher today**: nothing under `shell/` or in another
  library reads trophy state or the records (grep `trophy` over `shell/` and `system/libs/`, 2026-12-21:
  only these two files, `json_read.h` and `nid_table.c`). See section 7, T4.

## 6. Tests

- **`system/test_np_trophy2.c`** (board-free; audited clean as code). Every check stands as a
  requirement, its controls included (a destroyed context id not reused; the info-array fault count
  seen on two defective stand-ins; trophy 5 locked before any unlock; trophy 3's progress 0 before
  any event; the 64/65-level JSON control), **except** the checks that read or write record files
  by hand: the exact text of an unlock record and of a statistics record, records written before
  the run, and the damaged records (a carriage return, a repeated id). Rewrite those in the new
  format (T1): an exact-content check of a record after known unlocks; a record written before the
  run read back (a trophy unlocked with its time, a statistic giving a progress); a damaged record
  stopping the run in a child, and a good one not stopping (the control).
- **`system/test_np_uds.c`** (board-free; clean as code). Every check stands except: the exact
  EventToString text (rewrite for U2, keep the length-only call, the cut-to-`size - 1` check and the
  two error codes), the EstimateSize number (rewrite for U1, keep the two error codes), and the
  `text` part of the expectations on the properties handed to libSceNpTrophy2 (follow U2). The paths, kinds and values
  expected there stand (they are section 3.3's rules). Its control (a key set on the source after
  CreateEvent is absent) stands.
- **Worth adding** (each with a real mutant seen failing, README "Lessons"): a filter whose value is
  a digit string against a String property of the same digits does not pass; a `max` whose
  `initialValue` is above a posted value keeps the initial value; GetGroupInfo of the base game in a
  data whose every trophy has a `groupId` stops; a text cut where the field ends exactly before a
  4-byte UTF-8 character; ToString with `size` 1 writes only the NUL and reports the full length.

## 7. To decide (recommendation first; the main session decides)

**T1. The record format** (the old one is the emulator's and is not kept). (a) **One JSON document
per user and label** (RFC 8259, written by Ariel, read back with `json_read.c`), holding a format
name and version, the unlocked trophies with their times, and the statistics with their values,
all numbers written as decimal integers; at `/user/trophy2/nobackup/<title id>/<user %08x>_<label
decimal>.json`; (b) a small binary file of Ariel's own (magic, version, fixed-size little-endian
entries). **Recommend (a)**: one file per user and label instead of two, readable by the author and
by a later launcher trophy screen, and the reader already exists. The console's own file is not
known; the folder prefix stays the console's.

**T2. The trophy data already on the board** (unlock and statistic records from the title runs since
2026-11-13, in the old two-file form under `<root>/user/trophy2/nobackup/`). (a) **A one-time
migration script** written by the main session outside the clean room (it may read the old form; it
never enters `np_trophy2.c`), run by the author in a board batch, converting each pair of old files
to the new file and keeping the old ones in a dated folder until the author confirms; (b) a fresh
start (the old files are moved aside, every trophy reads locked again); (c) the library reading the
old form (rejected: it carries the emulator's format into the new file). **Recommend (a)**, as for
the saves (`research/clean-room/savedata.md`, item M); if the board holds only test-run unlocks the
author does not want, (b). The step's board check: one title A run, its trophy queries answer.

**T3. `_UnlockTrophy` and the `count` statistics.** The titles' data drives every non-progressive
trophy through a `count` statistic fed by `_UnlockTrophy` (section 2, rank 2). (a) **Keep the direct
unlock** of 3.3 and leave `count` unsupported in this step: the same trophies unlock for all 344
cases in the five titles, and behaviour does not change; (b) support `count` (an `output`-only rule
adds 1 per matching event) and send `_UnlockTrophy` through the rules like any event, dropping the
direct path: the console's model as the data shows it, but a behaviour change and a new feature
inside a clean-room step. **Recommend (a)** now, (b) as its own later step.

**T4. Unlock notices for the launcher.** None exists today (section 5). (a) **Not in this step**;
the rewrite keeps every unlock going through one place in the file, so a notice can be added there
later (the drawing is the UI track's); (b) add a notice channel now. **Recommend (a).**

**T5. Language tags without a source** (Arabic 21, Romanian 26, Thai 27, Vietnamese 28; the number
of Ukrainian). (a) **Leave 21, 26, 27, 28 unmapped** (they fall back to `en-US` then
`defaultLanguage`) until a title's data shows the tag, and **map 30 to `uk-UA`** (the tag is rank 2;
the number is the next free one, an assumption to record); (b) guess BCP 47 forms for all four.
**Recommend (a).** Ariel's system language is English (US) today, so neither changes a run.

**T6. The percentage.** (a) **Keep 6:2:1 with the platinum left out**, cited to the published PSN
point values (bronze 15, silver 30, gold 90) and recorded as rank 6 for the platinum; (b) include
the platinum at its published value. **Recommend (a)**: the test pins it and no source shows (b).

**U1. EventEstimateSize's value.** (a) **The size of the event encoded in MessagePack**, a map of
two entries `eventName` (string) and `properties` (the object), each value in its smallest form
under the public MessagePack specification (Int32 / UInt32 / Float32 as 32-bit, the 64-bit kinds as
64-bit, Bool one byte, String as str, Binary as bin, objects as maps, arrays as arrays); derived from
the public specification, Ariel's choice; (b) the length of EventToString's text plus one. **Recommend
(a)**: a size a title may allocate a buffer from, close to an encoded event; the console's encoding
is not known.

**U2. EventToString's text.** (a) **RFC 8259 JSON on one line**, `{"eventName":"<name>",
"properties":{...}}` with keys in insertion order, strings escaped as RFC 8259 requires, integers in
decimal, reals in a shortest round-trip decimal form (NaN and infinities as the strings `"NaN"`,
`"Infinity"`, `"-Infinity"`), booleans as `true` / `false`, binary as a string of lower-case hex;
(b) an indented form of Ariel's own. **Recommend (a)**: a reader can parse it, and it is plainly not
the emulator's typed debug form. Record the choice in the file's header and in the test.

**U3. The 13.42 module's state checks** (AnyPS5's note, the module run in a host harness, rank 4):
a second `Initialize` answers `0x80553118`, and the event and property functions answer `0x80553117`
before `Initialize`. These are in the kept functions, outside this step: **recommend** a separate
main-session step, with title A's call order checked first (it initialises before creating events).

**Decided 2026-12-21 (main session, under the author's "Prossiga" for approach A):** every recommendation is taken as written: T1 one JSON file per user and service label; T2 a one-time migration script written by the main session and run by the author in a board batch, or a fresh start if the board only holds test unlocks; T3 the direct unlock now, count statistics a later step (queued); T4 unlock notices out of this step; the language tags as recommended (Arabic, Romanian, Thai, Vietnamese unmapped; uk-UA marked assumed); the 1000 / 50 / 4096 limits dropped; the 6:2:1 weights kept with their citation.

## 8. Visible changes of the rewrite

Against the code before the rewrite, as the reviews of 2026-12-22 compared them. None is known to be
reached by the five titles.

**Changed: the run now stops where it went on** (damaged data is not guessed at: 3.1, "Loading"):

- a container whose size field is below the file's size (section 2 has them equal);
- a container whose table offset is below 0x40, inside its own header;
- a record that exists but cannot be opened (it was read as empty, so the next unlock replaced it);
- a record of which an earlier write failed although the last flush succeeded (`ferror`): the short
  file replaced the good record.

**Changed: a statistic's first definition holds even when it is not supported.** A later valid
definition of the same id is not used (3.3: a repeated id keeps the first one).

**Kept as before the rewrite:**

- A container's file that lies outside it, a missing title id (a dump with no `param.json`), and a
  `tropmeta` file without `titleMetadata` or `trophyMetadata` stop the run.
- With several `trophyMetadata` entries for one trophy, the first holds (main session, 2026-12-22);
  with several `groupMetadata` entries for one group, the last (3.1).
- A record whose open, flush, fsync, close or rename fails stops the run and leaves the previous
  record in place (main session, 2026-12-22). A later step may log it instead, keep the unlock in
  memory and retry.

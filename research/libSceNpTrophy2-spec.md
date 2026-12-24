# libSceNpTrophy2 specification (Part III step 5, 2026-11-07)

Scope: the libSceNpTrophy2 functions title A's `PSN.prx` imports (15), as Ariel supplies them
(`system/libs/np_trophy2.c`). Trophies are local on the console: they unlock offline and sync
later, so this library is meant to work fully with the NP offline.

**First stage:** contexts, handles, the unlock callback, the trophy list and the reward icon.
**Second stage (started, 2026-11-08):** the package `sce_sys/trophy2/trophyNN.ucp` (NN the
service label; AnyPS5 `src/TitleTrophies.cpp:82`) is read for `GetTrophyInfo`, and since
2026-11-13 for `GetGameInfo` and `GetGroupInfo` (below). The icons (`GetGameIcon`,
`GetGroupIcon`, `GetTrophyIcon`) still stop the run with a message. **The trophy store
(2026-11-13):** an `_UnlockTrophy` posted through libSceNpUniversalDataSystem unlocks a trophy
and the platinum it completes, kept per user and service label under the system root, and
`GetTrophyInfo` reads it. **Statistics
(2026-11-13):** every other posted event goes through the title's `uds/udsNN.ucp` rules into
statistics kept beside the unlock record, and a trophy whose `unlockCondition` a statistic reaches
unlocks, a progressive one included (below). Not yet: statistics of other aggregations than
`latest` and `max` (a known deviation in `docs/PS5-ALIGNMENT.md`), and the title's unlock callback
(never called, below). Title A ships `trophy00.ucp` and `uds/uds00.ucp`.

Rank (`docs/PS5-ALIGNMENT.md`, "When the sources disagree"; stated 2026-11-13, C5): rank 6, AnyPS5
alone (Kyty has none of these functions; the KytyPS5 that AnyPS5 cites for the structure sizes is
not an independent second source).

Sources, evidence level 3 per `docs/PS5-ALIGNMENT.md`: **AnyPS5** `6c1efc7`
(`core/libs/prx/libSceNpTrophy2`: `src/Context.cpp`, `Handle.cpp`, `GameInfo.cpp`,
`GroupInfo.cpp`, `TrophyStore.cpp`, `TitleTrophies.cpp`, `include/NpTrophy2Constants.hpp`; its note
`docs/dev/debt/libSceNpTrophy2.md`). Kyty `4733b7e` has none of these functions (AnyPS5 cites
KytyPS5, a different project, for the structure sizes).
Nothing here was measured on a PS5 by this project.

Error codes (NpTrophy2Constants.hpp): `0x8055390A` invalid trophy id, `0x80553911` icon file not
found.

## Functions (first stage)

- `CreateContext(&ctx, user, serviceLabel, options)`: ids count up from 1 and are not reused; the
  user and service label are kept (the service label picks the trophy package). A null output
  stops the run (AnyPS5 throws; the console's answer is not known). `DestroyContext` 0.
  `RegisterContext` 0, nothing checked or recorded (AnyPS5).
- `CreateHandle(&h)`: always 1, a handle has no state; `DestroyHandle` 0.
- `RegisterUnlockCallback(callback, user)`: kept and never called; neither its arguments nor the
  moment a console would call it is known (AnyPS5's note). `UnregisterUnlockCallback` clears it.
- `ShowTrophyList(ctx)`: logged; Ariel has no system UI yet.
- `GetRewardIcon(ctx, handle, rewardId, buffer, &size)`: size 0, `0x80553911` (AnyPS5, from a
  title's bundled `PSNCore.prx` and SharpProspero).

## The trophy data (second stage)

- **The package** (AnyPS5 `src/TrophyPackage.cpp` `ReadUcp`, `include/TrophyPackage.hpp`): a
  big-endian container, no encryption: magic `0xB228C60A`, version 1, its size (u64 at 8), the
  file count (u32 at `0x10`, up to 4096), the table's offset (u32 at `0x14`); the table's
  `0x20`-byte header, then `0x40` bytes per file: a NUL-padded name of `0x20` bytes, offset and
  length (u64 each). Title A's `trophy00.ucp`: 49 files, the table at `0x40`, the icons
  (`icon0_<language>.png`, `tropNNNN.png`), `tropconf.json` and 11 `tropmeta_<language>.json`.
- **Definitions** (`tropconf.json`, AnyPS5 `readTrophy`): `trophies[]` with `id` (a string of
  digits), `grade` P, G, S or B (1 to 4), `groupId` (the base game -1 without one), `hidden`,
  `hasReward`, `unlockCondition` (`udsStatId`, `comparator`, `targetValue`, `progressive`);
  `defaultLanguage`. A trophy has a progress target only when it is progressive and has a target
  value (AnyPS5 `ProgressTarget`).
- **Texts** (`tropmeta_<language>.json`): `metadata.titleMetadata.name`,
  `metadata.trophyMetadata[]` (`id`, `name`, `detail`, `reward`). The language is the system's
  (`sceSystemServiceParamGetInt` LANG, the tag from AnyPS5 `LanguageTag`), then `en-US`, then
  `defaultLanguage` (AnyPS5 `ParseTrophyPackage`). Title A has no `en-US` file: with the system in
  en-US, its texts are `en-GB`, its `defaultLanguage`.
- Only the two JSON files are read (`system/libs/json_read.c`, a small RFC 8259 reader of the
  system's own; its limit is Ariel's: 32 levels); a package that does not fit its
  format stops the run with the reason.
- **`sceNpTrophy2GetTrophyInfo(ctx, handle, trophyId, details, data)`** (AnyPS5
  `src/TrophyInfo.cpp:68-85`; `NpTrophy2Details` 1312 bytes, `NpTrophy2Data` 32, AnyPS5
  `NpTrophy2Types.hpp` after KytyPS5): details = id, grade, group, hidden, the reward flag, the
  target `{1 VALUE, targetValue}` of a progressive trophy (type 0 otherwise), name, description
  and reward cut at a UTF-8 boundary (AnyPS5 `CopyText`); data = id, unlocked, progress `{1,
  min(statistic, target)}` of a progressive trophy, the unlock tick. Both zeroed first. An id not
  in the package answers `0x8055390A` and writes nothing (AnyPS5, KytyPS5's code; not confirmed
  on a console). Not known, so the run stops: both outputs null (AnyPS5 throws), a context not
  created and a title with no package for its label (AnyPS5 answers placeholders for both).
- **Title A** (`PSN.prx`, after it creates its contexts): trophies 0 to 33 in order, both outputs.
- `platinumTrophyId` (a trophy's platinum, read for the store; an id, or the package stops the
  run) is kept with each definition.

## The game and group queries (2026-11-13)

- **Groups** (AnyPS5 `ParseTrophyPackage`, `TrophyPackage.hpp` `groups`, `MaxGroups`): every
  `groupId` the trophies use, -1 the base game, in ascending id; more than 50 stop the run. The
  base game is named after the title (`titleMetadata.name`); another group by
  `metadata.groupMetadata[]` (`id`, `name`) of the chosen `tropmeta` file, "" without one. An
  entry without an id or a text name, or naming a group no trophy uses, is passed over; a later
  entry for the same id wins.
- **Counts** (AnyPS5 `TitleTrophies.cpp` `CountTrophies`): the trophies of the package or of one
  group, per grade, and those the context's user unlocked (the trophy store).
- **Progress in percent** (AnyPS5 `TrophyCounts::Percentage`, after KytyPS5): gold 6, silver 2,
  bronze 1 point (Sony's published 90, 30 and 15, divided by 15), the platinum left out; unlocked
  points * 100 / all points, rounded down; 0 when the trophies have no points.
- **`sceNpTrophy2GetGameInfo(ctx, handle, details, data)`** (AnyPS5 `src/GameInfo.cpp`;
  `NpTrophy2GameDetails` 152 bytes, `NpTrophy2GameData` 24, AnyPS5 `NpTrophy2Types.hpp` after
  KytyPS5): details = the number of groups (the base game counts), of trophies and of each grade,
  the title's name cut at a UTF-8 boundary; data = the unlocked trophies, of each grade, the
  progress. Each output zeroed first; either may be null.
- **`sceNpTrophy2GetGroupInfo(ctx, handle, groupId, details, data)`** (AnyPS5
  `src/GroupInfo.cpp`; `NpTrophy2GroupDetails` 152 bytes, `NpTrophy2GroupData` 32): the same over
  one group's trophies, with its id and name. A group the package does not have: AnyPS5 throws,
  the run stops (not known).
- Not known, so the run stops, as for `GetTrophyInfo`: both outputs null (AnyPS5 throws), a
  context not created and a title with no package for its label (AnyPS5 answers placeholders).
- **Titles** (offline, their own files, a harness not versioned): A 1 group (the base game), 34
  trophies (P1 G5 S12 B16); B 10 groups, all named, 116 trophies (P1 G1 S14 B100), the groups'
  counts summing to the game's. Which titles call these two is not yet seen.
- `GetGroupInfoArray` (AnyPS5 has it) is not imported by the four titles and is not supplied.

## Title E: sceNpTrophy2GetTrophyInfoArray (2026-11-25)

- **Source.** AnyPS5 `5e58891` `src/TrophyInfo.cpp:100-139` (`6c1efc7` the same answers; it
  writes in place where `5e58891` copies out), its test `tests/TrophyStore.cpp:237`, `:319`, and
  its note `docs/dev/debt/libSceNpTrophy2.md:18`. Level 3, rank 6.
- **`int sceNpTrophy2GetTrophyInfoArray(int context, int handle, uint32_t offset, uint32_t limit,
  NpTrophy2Details *detailsArray, NpTrophy2Data *dataArray, uint32_t *count)`** (NID
  `y3zHpdZO6ME`): the package's trophies in ascending id (AnyPS5 keeps them in a `std::map`,
  `include/TrophyPackage.hpp:93`; Ariel's package keeps the file's order, so the walk picks the
  next larger id each time), skipping `offset` of them, at most `limit`; entry k of each array
  is exactly what `GetTrophyInfo` writes for that id (details and data from the same code,
  `trophy_info`, the trophy store included); nothing is written past the entries; `*count` the
  entries written, 0 for an offset past the last trophy or a limit of 0; 0 answered. Either
  array may be null, both too (only the count; AnyPS5 checks only the count).
- **Stops (not known):** a null count (AnyPS5 throws); a context not created and a title with
  no package for its label, as for `GetTrophyInfo` (AnyPS5 answers one placeholder trophy 0 for
  both, its note :18; Ariel stops there for the single query already).
- **Title E's call** (`eboot.bin+0x9774623`, read statically): the data array only (details
  null), into a zeroed buffer of `limit` 32-byte entries, the count preset to 0; on 0 it keeps
  `*count` entries (it shrinks its list when fewer came back), on any other answer it takes the
  error path. The context, handle, offset and limit come from its caller.
- **Test** (`system/test_np_trophy2.c`, after the store checks, so entries carry unlocks and
  ticks): the test's package now lists trophy 6 before 5 in its file. Data only as title E asks:
  5 trophies in ascending id; one fault count (all entries equal to `GetTrophyInfo`'s for their
  ids, details and data; nothing past the count; offset 1 limit 2; offset 3 giving 5 then 6;
  offset 5 and limit 0 giving 0 and writing nothing; both arrays null giving 5) run on the
  library (0 faults); the stops (a null count, a context not created, no package) and a control
  query in a child that does not stop. Control: the same fault count run on two defective
  stand-ins built on `GetTrophyInfo`, the file's order instead of ascending id and the count of
  every trophy past the offset instead of those written (both must show faults).

## The trophy store (2026-11-13)

AnyPS5 `src/TrophyStore.cpp` (`TrophyStore`, `RecordUnlock`, `NpTrophy2RecordUnlock`) and
`src/TitleTrophies.cpp` (`PlatinumToUnlock`, `PostedUnlockRefusal`); `system/libs/np_trophy2.c`.

- **The record.** One per user and service label: the unlocked trophies with their unlock
  ticks (microseconds since 0001-01-01 UTC, `rtc.c`), read when first needed and written whole at
  every unlock (a `.tmp` file renamed over the record). Its form is AnyPS5's: one
  `<trophy id> <unlock tick>` line per trophy, decimal; the last line may lack its line feed.
- **Where.** The console keeps its trophy data under `/user/trophy2/nobackup/` (rank 4,
  `sdk/PROPOSAL-storage-layout.md`, left out of backups by its name); the names below it are
  Ariel's, the console's are not in the sources: `<root>/user/trophy2/nobackup/<title id>/<user
  id as %08x>_<service label>.txt`. AnyPS5 keeps `<user>_<label>.txt` in a folder per title.
- **A damaged record** (a line that is not a new pair: its id negative or already listed, its value
  not numeric, or a carriage return in it) stops the run, naming the file and the line. AnyPS5 throws
  there; the console's answer is not known.
- **An unlock** (`ariel_trophy2_post_unlock`, from the UDS `_UnlockTrophy`): with the title's
  trophy data, three kinds are not stored, and a `[trophy2] ignored` line says why: a trophy not in
  it, a progressive trophy (only its statistic unlocks it) and the platinum (only the trophies that
  name it do). With no trophy data every id is stored except a negative one (AnyPS5).
  A trophy already unlocked keeps its first tick. After an unlock, the platinum the trophy names
  in `platinumTrophyId` unlocks once every trophy naming it is unlocked (trophies without one
  are not required). AnyPS5 alone (rank 6); the console's rules are not known.
- **The title's unlock callback** is not called: see `RegisterUnlockCallback` above (AnyPS5 does not
  call it either).
- **`GetTrophyInfo`**: `unlocked` and the unlock tick from the record; the progress of an
  unlocked progressive trophy is its target (AnyPS5 `TrophyProgress`), otherwise its statistic
  up to the target (0 while the statistic is not kept).
- Ariel's limits: 8 user and service label pairs in one run (beyond, the run stops); AnyPS5 has
  none.

## Statistics (2026-11-13)

AnyPS5 `src/TrophyPackage.cpp` (`readTrophy`, `readStat`, `readRule`, `ParseStatRules`,
`UnlockCondition::Reached`, `TrophyDefinition::Condition`), `src/TitleTrophies.cpp`
(`ApplyStatRules`, `ReachedTrophies`, `TrophyProgress`, `NpTrophy2ApplyEvent`),
`src/TrophyStore.cpp` (`StatStore`); libSceNpUniversalDataSystem `src/Event.cpp` (`post`) and
`src/UdsEvent.cpp` (`flatten`, `StatEvent`); `system/libs/np_trophy2.c`, `np_uds.c`,
`np_trophy2.h`. AnyPS5 alone (rank 6); nothing here was measured on a console.

- **The rules** (`/app0/sce_sys/uds/udsNN.ucp`, NN the service label; the same container as the
  trophy package): `stats_definition.json` `statDefinitionArray[]` and `stats_extraction.json`
  `statsExtractionRuleArray[]`, read with the trophy package. No file: posted events update no
  statistics (a line says so). A file without either JSON file or either array stops the run
  (Ariel's rule for the trophy data; AnyPS5 runs without the rules).
- **A statistic** (`readStat`): `statId` unsigned; `aggregation` `latest` or `max`; `dataType`
  `uint32`, `uint64` or `int32` (0 to 2147483647); `minValue` and `maxValue` narrow the type's
  range; `initialValue` (a `max` only, else `minValue`) starts a `max`. Other aggregations
  (`count`, `collection`, `eachLatest`) and types (`enum`, `enumSet`, `enumStatusSet`) are not
  supported: one line lists their ids; a bad range, a value the type cannot hold or a second
  definition of an id (the first is kept) are skipped with a line each.
- **A rule** (`readRule`): `condition.eventName`, optionally one `property` `{path, comparator
  "==", value}`; `action.input` a `$.name` path (words of letters, digits and `_` joined by
  dots) and `action.output.statId` a supported statistic. A filter's `value` is an unsigned
  integer (a number or a string of digits, AnyPS5) that an unsigned property must equal, or,
  **Ariel's reading of title A's rules**, any other string that a string property must equal
  (AnyPS5 skips those rules; title A's `events_definition.json` declares the filtered
  `$.statName` a string and every rule feeding its progressive trophies filters on it; the
  author confirmed it 2026-11-13, "the closest to the PS5": a console applies the title's rules,
  so its progressive trophies advance, which skipping them would not). An
  action with members other than `input` and `output` (a `convert`) is skipped with a line
  (AnyPS5 ignores the member). Rules for an unsupported statistic are counted on one line.
- **The event** (np_uds.c): every posted event but `_UnlockTrophy` (AnyPS5 `post`), to a
  context that exists. Its properties become paths: an object's keys joined with `.`, an array
  a value of its own; an Int32, UInt32, Int64 or UInt64 of 0 or more is an unsigned value
  (`unsignedValue`), a string its text, anything else neither.
- **Applying** (`ApplyStatRules`): each rule for the event's name whose filter the event passes
  takes its input property. Missing, not an unsigned integer or outside the statistic's range:
  nothing changes and the rule's first such problem is logged (`firstProblem`). Otherwise `max`
  keeps `max(value, initialValue)` when it is larger than the kept value, `latest` the value; a
  change is logged (`[trophy2] stat N of user U ...`) and the stat record written.
- **Unlocking** (`ReachedTrophies`): after any rule applied, every trophy that is not the
  platinum, has `udsStatId`, `targetValue` and a comparator `ge`, `gt`, `le` or `lt`, whose
  statistic is kept and reaches the target, and is not unlocked, unlocks with the store's
  unlock (and the platinum it completes). A progressive trophy unlocks only this way.
- **Load lines**: a trophy with `udsStatId` but no usable `targetValue` or comparator ("never
  unlocks through its statistic"; a `udsStatId` that is not unsigned stops the run, AnyPS5
  `readTrophy` throws); a progressive trophy whose statistic has no supported definition or no
  rule ("never unlocks").
- **The stat record**: `<root>/user/trophy2/nobackup/<title id>/<user %08x>_<label>.stats.txt`,
  a line for each statistic, `<stat id> <value>` (AnyPS5 `<user>_<label>.stats.txt`), read when first
  needed, written whole (`.tmp` and rename) at a change; a line that is not a new pair stops the
  run (AnyPS5 throws).
- **Title A** (offline, its own files): 34 trophies; 47 statistics, 11 supported (`max int32`),
  36 not (`collection`, `eachLatest`, `enum`, `count`); 11 rules on its own `updateTrophyStat`
  event (`$.value` when `$.statName` is a name) feed its 14 progressive trophies; 42 rules write
  unsupported statistics, among them the 18 `count` statistics its 18 non-progressive trophies name,
  each written only by an `_UnlockTrophy` rule on that trophy's id (the store unlocks those
  directly, AnyPS5's note). A harness over the real files (not versioned) unlocked trophy 1 at
  `toolCount` 1 and read trophy 2's progress 1 of 51.

## The system's notification of an unlock (read 2026-12-22; for the next version)

What the console's system does when a trophy is earned, from Sony's support pages (Sony support, "How to check or delete notifications on PS5 consoles" (`playstation.com/en-us/support/account/manage-notifications-ps5/`) and
"How to earn trophies on PlayStation consoles" (`playstation.com/en-us/support/games/how-to-earn-trophies-on-playstation--consoles/`), both read 2026-12-22, no date shown on either; level 4):

- **Trophies is a notification type** of Settings > Notifications: "See when you earn trophies".
  Like every type, its pop-ups can "turn off automatically while you're playing games, watching
  videos, during broadcasts, or any combination of the three".
- The settings that apply to every type apply to it: Allow Pop-Up Notifications, Show Preview,
  Play Sound, Haptic Feedback, Display Time ("how long you see a pop-up before it disappears").
- Do Not Disturb (control center, Notifications) mutes it with the rest, until it is turned off,
  the user logs out or the console restarts.
- A notification is kept in the control center's Notifications list, newest first.
- Trophy auto-captures are a separate setting (Settings > Captures and Broadcasts > Auto-captures
  > Trophies: Save Trophy Screenshots, Save Trophy Videos, each by grade, and Trophy Video
  Duration).
- **Not stated** by either page: the pop-up's look, its place on the screen, its content (name,
  grade, icon), the Display Time values.

Not done in Ariel: an unlock is recorded and logged (`[trophy2] user ... label ...: trophy N
unlocked`, `np_trophy2.c`), nothing is shown. The author's decision (2026-12-22): trophy
notifications come in the **next version** after 0.1.0, as step 6 of
`sdk/PROPOSAL-notifications.md` (a notification of type Trophies on each unlock, the name and grade
from the title's package; the rest of the content Ariel's). The unlock callback a title registers
stays uncalled (its signature and timing are still not known, the "Statistics" section).

## Test (`system/test_np_trophy2.c`, 118 checks since title E's array, in `make -C system check`)

Contexts from 1, not reused after a destroy; handle 1; register, callback, list; the reward icon's
answer and size. Control: a destroyed context's id must not come back. The JSON reader: a BOM,
`\u00e9` and a surrogate pair decoded to UTF-8, unsigned numbers, text after the document, a lone
low surrogate, `01`, an unterminated string and 65 nested arrays refused, 64 accepted (the
control). The trophy data, from a package the test builds: a progressive bronze trophy of group
1 field by field (its name cut before a 2-byte character), a platinum of the base group, a
target that is not progressive; the `en-GB` texts chosen over `fr-FR` (no `en-US`); an unknown id
that writes nothing; the stops (both outputs null, a context not created, a damaged magic, no
package) and a control query that does not stop. The store (a root made by the test, a tick
that counts): a posted progressive, platinum, unknown or negative id not stored; trophy 4
stored with its tick and the record's exact text; the platinum not before its second trophy, then stored with it; an
unlock again changing nothing; another user's record apart; the context's own query; a record
written before the run read back (its last line without a line feed), a progressive trophy's
progress its target; a carriage return and a repeated id stopping, and a control record that
does not; a label with no trophy data storing any id. Control: trophy 5 reads locked before any
unlock. Statistics (a `uds00.ucp` the test builds, in the forms title A uses): a filter on another
text or on a number applying no rule; a `max` starting at its `initialValue` and keeping the
larger value; a negative, missing or out-of-range input, another trophy id, a `convert` rule
changing nothing; `_UpdateTrophyProgress` raising the statistic and unlocking a progressive
trophy (progress then its target); a nested `$.sub.n` into a `latest` that goes down and unlocks
a trophy at `le 3`; a `count` statistic never written; the record's exact text; another user's
statistics apart; a stat record read back; a repeated id stopping and a control record that does
not. Control: trophy 3's progress reads 0 before any event. Against the code before this step
(`git show HEAD:`, the event entry a no-op), 12 checks fail, as they must. The game and group
queries (the users the store left: trophies 4 and 3; 4, 5 and the platinum; none): 2 groups,
the counts per grade, the title's name; 60 percent with the platinum unlocked or not (it has no
points), 0 with nothing; group -1 named after the title at 50 percent, group 1 named by the later
of two `groupMetadata` entries (one without a name, one for a group no trophy uses) at 100; the
stops (a group not in the package, both outputs null, a context not created, no package) and a
control pair of queries that does not stop. Against the code before this step (`git show
HEAD:`), the test stops at the first `GetGameInfo`, as it must.

## On the board

- `20261107-210156-system` (`run-a`): PSN.prx registers its unlock callback (no context yet); the
  title loads its `CommonDialog.prx` plug-in, configures video out, sets up its save-data memory,
  maps 16 MiB of direct memory, calls `sceSystemServiceHideSplashScreen`, and stops at libSceIme
  `sceImeKeyboardOpen` from `eboot.bin+0x171c9a1`.
- `20261108-081927-system` (`run-a`): `trophy00.ucp` read, 34 trophies with `en-GB` texts;
  `GetTrophyInfo` of trophies 0 to 33. The title goes on to load its asset bundles (563 opens in
  the run), records its next frame and stops at libSceAgc `sceAgcDcbWaitUntilSafeForRendering`
  from `eboot.bin+0x11d76d9`.

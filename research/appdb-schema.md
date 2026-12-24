# The PS5's app.db as consoles show it: round 3 (2026-12-11)

Scope: what public listings taken from real consoles, and tools that run on them, show of
`/system_data/priv/mms/app.db` beyond `research/appdb-spec.md` (rounds 1 and 2, permissive sources
only). Asked by the author on 2026-12-11: no dump of the author's console (it holds account data
and tokens); go on with what the internet and GitHub show, and support the official format.

**Source rule of this round (the author's instruction, 2026-12-11).** GPL, AGPL and unlicensed
repositories are now read, **for facts about the console's files only**: file, table, column and
key names, the declared types and keys a console's file reports, values seen on consoles. No code,
no SQL statement and no table of theirs is copied; every fact is restated in our words with the
source's license beside it. AnyPS5 stays excluded entirely. All of it is rank 4
(`docs/PS5-ALIGNMENT.md`, "When the sources disagree"); within rank 4 each fact carries a class:

| Class | What it is |
|---|---|
| (a) | a listing or dump printed from a real console's file (posted by a user in an issue) |
| (m) | a tool author's statement that says it was measured on a console of a stated firmware |
| (b) | code that reads or writes the name on a console (the name must exist; types and meanings weak) |
| (c) | a test fixture or model written by a tool author (weak) |
| (d) | prose with no measurement stated |

The sources were read by two research agents on 2026-12-11 (reports kept in the session, not in
the repository); S13 was read again by the main session, and the column lists below were generated
from its text by a script, not typed.

## Sources

| # | Source | License | Class, firmware |
|---|---|---|---|
| S13 | `Euphoric-Dev/HomeHider` issue 6, comment 6783392206 (2026-11-11): the tool's diagnostics from a user's console (`pragma_table_info` name, declared type, key; rows of five system apps) | GPL-3.0 (the tool); the text is a user's post | (a), firmware not stated |
| S14 | `freefelt/StoreTileHider-PS5` issue 1 (2026-12-04): a user's report with three profiles | GPL-3.0 (the tool) | (a), 12.40 |
| S15 | `bps2414/lineup`, `docs/ARCHITECTURE.md`, `app/payloads/lineupd.c`, commit `8e8f6e0f0b` | GPL-3.0 | (m), 13.60 (11.00 to 13.60 for the JSON form) |
| S16 | `marcelorsdd/OpenPSApp` issue 18 (2026-11-17), `CHANGELOG.md:40`, commit `974a78ae2d` | GPL-3.0 | (a), 6.02 |
| S17 | `strongt1me/ps5-cooling-system-center-pro`, `src/library.c`, `src/ps4m_core.c`, about `aefd91e9a7` | GPL-3.0 | (m), 12.00 (a PS5 Pro) |
| S18 | `phantomptr/ps5upload`, `payload/src/activity.c`, `payload/include/content_db.h`, commit `50f3e310be` | GPL-3.0 | (m), 13.60 |
| S19 | `aloksaurabh/elf-arsenal`, `src/fpkg_db.c`, commit `2fa298276d`: a writer of rows for PS4 packages on a PS5 | none | (b), "current retail" |
| S20 | `LightningMods/Itemzflow`, `itemzflow/source/sql.cpp`, commit `c7e2156c39` | GPL-3.0 | (b), **PS4** |
| S21 | `itsPLK/ps5-pkg-manager`, `src/app_info.c`, commit `914311f945` | GPL-3.0 | (b) |
| S22 | `Storm21CH/PS5-BackupDB`, `source/main.c`, commit `b99dd4a2b0` | MIT | (b) |
| S23 | `xXBneutzerNameXx/PS5-Cleanup`, `1.7/app/spielstand_db.c`, commit `523ac75030` | GPL-3.0 | (m), 12.00 |
| S24 | `EchoStretch/dump_installer`, `src/main.c`, commit `413b6478ce` | GPL-3.0 | (b), "12.00+" |
| S25 | `xvvulcanvx/PS5-TabShifter`, `main.c`, issues 1, 4, 5, commit `3ee1e3fc0d` | none | (b), (d) |

## 1. The per-user suffix: closes G3

The suffix of `tbl_iconinfo_<u>` and the other per-user tables is **the user id in decimal, ten
digits, zero padded**. The hex form is the user's `/user/home` folder name.

| Fact | Source |
|---|---|
| A console's table list: `tbl_iconinfo_0461557740`, ...; the same file's `AppInfoJson` holds the key `#_access_index_1b82cfec`, and 0x1b82cfec = 461557740 | S13 (a) |
| Three profiles: `tbl_iconinfo_0377766677`, `..78`, `..79`; 21 tables = 3 shared + 6 per user | S14 (a), 12.40 |
| The home folder name read as hex and written as a 10-digit decimal | S15 (m), 13.60 |
| The PS4 builds `tbl_appbrowse_0` followed by the decimal id | S20 (b) |

So Ariel's first user `0x10000000` (`ARIEL_INITIAL_USER`, `system/libs/process.h:303`) has
`tbl_iconinfo_0268435456`. Round 1's hex form (one tool's rule, S3 of the spec) was wrong; the
digits-only match of the spec's S5 is explained.

## 2. The tables of app.db

S13 (a): `tbl_contentinfo`, `tbl_conceptmetadata`, `tbl_version` (shared) and per user
`tbl_iconinfo_<u>`, `tbl_concepticoninfo_<u>`, `tbl_group_<u>`, `tbl_info_<u>`,
`tbl_playlist_<u>`, `tbl_addon_<u>`. S14's count on 12.40 agrees. `tbl_appinfo` and
`tbl_conceptinfo` are in `appinfo.db`, not here (S15, S19, S25): closes G2. Journal mode `delete`
(S13 (a); S17 (m), 12.00: the shell rewrites the file in place under a rollback journal); no source
names a `-wal` file. No trigger or index of the console's own was found (the triggers seen are
added by tools).

The columns below are S13's, in the file's order: name, **declared type**, key. The console's own
`CREATE TABLE` text (its `NOT NULL` and `DEFAULT` clauses) is still not shown by any source.

### 2.1 `tbl_contentinfo`: 60 columns, primary key `titleId`

`titleId`, `contentId`, `titleName`, `metaDataPath` TEXT, `lastAccessTime` DATETIME,
`contentStatus`, `contentLocation`, `ps4parentalLevel`, `sortPriority`, `pathInfo`,
`lastAccessIndex`, `dispLocation`, `uninstallable`, `ps4contentType`, `pathInfo2`, `size` INT,
`promoteTime`, `installTime` DATETIME, `viewCategory` TEXT, `ps4disableLiveDetail` INT,
`ps4serviceIdAddCont1`, `ps4serviceIdAddCont2`, `ps4serviceIdAddCont3`, `ps4serviceIdAddCont4`,
`ps4serviceIdAddCont5`, `ps4serviceIdAddCont6`, `ps4serviceIdAddCont7` TEXT, `hddLocation`,
`externalHddAppStatus` INT, `mTime` DATETIME, `sizeOtherHdd`, `appFormatType`, `categoryType`,
`ps4Attribute`, `pprAttribute3`, `pprAttribute4`, `attributeInternal`, `conceptId` INT,
`localConceptId`, `pprDeeplinkUri`, `pprHubAppUri` TEXT, `platform`, `installStatus` INT,
`snd0Info`, `icon0Info`, `pic0Info`, `pic1Info` TEXT, `discStatus`, `isTitleDiscInserted` INT,
`pprAgeLevel` TEXT, `appType`, `primaryTitleSort` INT, `bgMatteType`, `bgImageId` TEXT,
`appinfoContentType`, `contentBadgeType`, `is3rdPartyVideoApp` INT, `upgradePs5TitleIdList` TEXT,
`packageLocation` INT, `AppInfoJson` TEXT.

### 2.2 `tbl_iconinfo_<u>`: 88 columns, primary key `titleId`

`titleId`, `titleName`, `localConceptId` TEXT, `conceptId` INT, `lastAccessTime` DATETIME,
`lastAccessIndex` INT, `lastPlayedDate` DATETIME, `lastPlayedIndex` INT, `lastPlayedDateOnConsole`
DATETIME, `playedTimeOnConsole` INT, `recentActivityDatePlayedOrPurchased`,
`recentActivityDatePlayedOrInstalled`, `installedDate` DATETIME, `installStatus`, `pinnedStatus`,
`dispLocation`, `visible`, `externalLaunchFlag`, `psNowFlag` INT, `deeplinkUri`, `hubAppUri` TEXT,
`platform`, `appDrmType`, `betaFlag`, `contentBadgeType`, `isVr`, `primaryTitleSort`,
`discStatus`, `lastLaunchMethod` INT, `contentId`, `utmLocalConceptId` TEXT, `utmConceptId`,
`utmCatalogConceptId` INT, `utmTitleName` TEXT, `utmPlatform`, `utmEstimatedSize` INT,
`utmIconUrl`, `utmBgImageUrl`, `utmAgeLevel`, `utmType` TEXT, `utmSpaceType`, `utmDrmType`,
`utmContentBadgeType`, `utmAttribute` INT, `utmRevisionId` TEXT, `utmScpDataStored`,
`entEntitlement`, `entConceptId` INT, `entLastUpdateTime` TEXT, `entPlayabilityDate` DATETIME,
`entContentType`, `entSkuId` TEXT, `entPrimaryParentStatus` INT, `entRelatedTitles1`,
`entRelatedTitles2`, `entRelatedTitles3`, `entRelatedTitles4`, `entRelatedTitles5`,
`entRelatedTitles6`, `entRelatedTitles7` TEXT, `entActiveDate` DATETIME, `entId` TEXT,
`entFreePsPlusContent`, `entActiveFlag`, `entHidden` INT, `entPurchasedDate` DATETIME,
`entStatusType`, `entFilTypeEnt` INT, `entUniId` TEXT, `entUniActiveFlag` INT,
`entUniRewardMembershipType` TEXT, `entUniFeatureType` INT, `entStrId` TEXT, `entStrActiveFlag`,
`entStrStatusType` INT, `entStrRewardMembershipType` TEXT, `entStrFeatureType` INT, `entStrSkuId`
TEXT, `entStrFreePsPlusContent`, `entPreorderPlaceholderFlag` INT, `entGatingEntitlementJson`
TEXT, `gltlastPlayedDate` DATETIME, `gltTotalPlayedTime`, `gltConceptId`, `gltPlayCount` INT,
`gltCategory` TEXT, `emsPushedFlag`, `emsDeletedFlag` INT.

On 6.02 (S16 (a)) the table lacks `playedTimeOnConsole`, `lastLaunchMethod` and six `ent*`
columns, and `discStatus` comes before `primaryTitleSort`; play time is then in
`gltTotalPlayedTime` / `gltlastPlayedDate`. 13.00 to 13.60 share one layout (S25 (d)).

### 2.3 `tbl_concepticoninfo_<u>`: 47 columns, primary key `localConceptId`

`localConceptId` TEXT, `validFlag`, `conceptId` INT, `conceptName` TEXT, `lastAccessIndex` INT,
`lastPlayedDate`, `lastPlayedDateOnConsole` DATETIME, `totalPlayedTime` INT, `primaryTitleId`,
`primaryTitleName` TEXT, `primaryTitlePlatform` INT, `primaryTitleBgMatteType` TEXT,
`lastInteractedTime`, `lastModifiedToNotifyEvent` DATETIME, `dispLocation`,
`filterTypeEntitlement`, `totalEstimatedSize` INT, `purchasedDate`, `promoteTime` DATETIME,
`psNowFlag` INT, `deeplinkUri`, `hubAppUri`, `metaDataPath`, `icon0Info`, `pic0Info`, `snd0Info`
TEXT, `classicGamePlatform`, `minimumAge` INT, `publisherName`, `descriptions`, `type`, `genres`
TEXT, `genreFlags`, `spaceType`, `ucmConceptId` INT, `ucmIcon0Info`, `ucmPic0Info`, `ucmLogoUrl`
TEXT, `ucmClassicGamePlatform`, `ucmMinimumAge` INT, `ucmPublisherName`, `ucmDescriptions`,
`ucmType`, `ucmGenres` TEXT, `ucmSpaceType`, `ucmScpDataStored` INT, `ucmConceptName` TEXT.

### 2.4 `tbl_group_<u>`: primary key (`itemId`, `groupName`)

`itemId`, `groupName`, `type` TEXT, `idx` INT, `lastModifiedDate` TEXT.

Rows seen: `itemId` a title id, `groupName` `MyHome`, `type` `title`, `idx` from 1,
`lastModifiedDate` NULL: the tiles kept on Home (S13 (a)).

### 2.5 Tables without a console listing

`tbl_conceptmetadata` (columns only as a writer names them, S19 (b)), `tbl_version` (`category`,
`status`: models only), `tbl_info_<u>` (key / value; keys `init_order_list`,
`nsx_content_flag_<titleId>`: S25 (b)), `tbl_playlist_<u>`, `tbl_addon_<u>` (names only).

## 3. Values (S13 (a): five system apps; no row of an installed PS5 game was found)

| Column | Value seen | Source |
|---|---|---|
| `tbl_contentinfo.installStatus` | 0 for an installed title | S13 (a); S21 (b) reads 0 as installed |
| `tbl_iconinfo_<u>.installStatus` | 2 for the same title | S13 (a); S19 (b) writes 2 |
| `dispLocation` | 138 = the Games row, 188 = Media (apps); system tiles 146 / 148 / 154 / 156 | S15 (m), 13.60; 146, 188 in S13 (a) |
| `visible` | 1 shown; the console sets an app's tile back to 1 at a restart | S13 (a), S15 (m) |
| `viewCategory` | `game` | S13 (a) |
| `localConceptId` | `cid:local:<titleId>`; `cid:scp:<16 hex digits>` when a PSN concept id is known | S13 (a) (system apps); S19, S25 (b) |
| `icon0Info` | `<folder>/icon0.png?ts=<a number>` | S13 (a) |
| `contentId` | `IV9999-NPXS40047_00-XXXXXXXXXXXXXXXX`; an empty one marks a tile made by a tool, which Sony's uninstall refuses (0x80F50005) | S13 (a); S23 (m), 12.00 |
| `pinnedStatus` | 2 for a tile kept on Home, NULL otherwise | S13 (a) |
| `lastPlayedDate`, `lastPlayedDateOnConsole`, `playedTimeOnConsole` of a title never played | **NULL** | S13 (a) (system apps) |
| `lastAccessTime` (icon table) | the last access, `2026-11-11 00:20:47.842`; equal to `AppInfoJson`'s `#_last_access_time` | S13 (a) |
| `categoryType`, `platform`, `appType`, `appFormatType`, `contentLocation`, `packageLocation`, `primaryTitleSort`, `appDrmType`, `appinfoContentType` | system apps: 67108864, 0, 0, 1, 2, 0, 196611, 0, 4. A PS5 game's values: **not found** (S19's are a tool's, for PS4 packages) | S13 (a) |
| `AppInfoJson` | a flat JSON object on 11.00 and later (`{"#_access_index":579,"#_access_index_<hex user id>":579,"#_contents_status":0,"#_install_time":"...",...`); a `field_list` form on older firmware | S13 (a); S15 (m) |

## 4. Behaviour

| Fact | Source |
|---|---|
| The Home row is ordered by `lastAccessIndex` of `tbl_iconinfo_<u>`, largest first, among rows with `visible` = 1 and `dispLocation` = 138; `lastAccessTime` plays no part. Closes G5 for the column | S15 (m), 13.60; S17 (m), 12.00 |
| Opening an app raises its `lastAccessIndex` (twice, seconds apart; again about every half minute while it stays open); a writer gives a new row the table's largest value plus one | S15 (m); S19 (b) |
| The Home screen reads the table again when an app closes | S15 (m) |
| Installing inserts the user's row; uninstalling deletes it; `/user/appmeta/<id>` stays | S15 (m); S21 (d) |
| `playedTimeOnConsole` equals the sum of the system log's `totalFgTime` per session: **foreground** seconds | S18 (m), 13.60 |
| The dates are UTC (a session that ended at 03:22 local, UTC+2, is stored as 01:22): closes the zone of G6 | S17 (m), 12.00 |
| Whether `lastPlayedDate` is written when a title opens or when it closes: not found (S17's example is a session's end: a hint) | |
| A title is made known to the shell by `sceAppInstUtilAppInstallTitleDir` (ShellCore writes the rows); tools write rows directly only as a fallback | S24, S17 (b) |
| Sony's "Rebuild Database" builds a new database from the drive | playstation.com safe-mode page (d) |

## 5. appinfo.db and the files beside it

- `tbl_appinfo` (`titleId`, `metaDataId`, `key`, `val`) and `tbl_conceptinfo` (`local_concept_id`,
  `key`, `val`): four independent writers (S15, S19, S25 and one more, all (b)). No console
  listing of its columns' types.
- `metaDataId` is a text naming the install slot: `normal:internal:0` (internal storage),
  `prior:internal:-1` (M.2), `prior:external:<device id>` (USB extended storage) (S19 (b) with the
  author's prose).
- The key set of an installed title: only S19's write list for PS4 packages (about 80 keys:
  `TITLE`, `TITLE_ID`, `CONTENT_ID`, `CATEGORY`, `APP_VER`, `_metadata_path`, `_org_path`,
  `#_size`, `#_last_access_time`, `_sort_priority`, ...). A PS5 game's own key set: **not found**.
- Other files in the folder, by tools that copy them (S22 (b), MIT): `addcont.db`,
  `av_content.db`, `av_content_bg.db`, `notification.db`, `notification2.db`. The PS5 schema of
  `addcont.db` is not shown (G7 stays open).

## 6. The gaps of `research/appdb-spec.md` after round 3

| Gap | State |
|---|---|
| G1 the installer's row | **open**: the columns are known (section 2), a PS5 game's values are not (section 3) |
| G2 where `tbl_appinfo` lives | closed: `appinfo.db` |
| G3 the suffix | closed: section 1 |
| G4 the codes | narrowed: `installStatus` 0 / 2, `dispLocation` 138 / 188, `pinnedStatus` 2; no full table |
| G5 the order | closed for the column (`lastAccessIndex`); the pins are `pinnedStatus` and `tbl_group_<u>` |
| G6 types and forms | narrowed: declared types and keys (S13), UTC, never = NULL; the `CREATE TABLE` text still unknown |
| G7 add-ons | open |
| G8 firmware | narrowed: 6.02 (S16), 12.40 (S14), 13.x one layout; S13's firmware not stated |

# libkernel local time and UTC: sceKernelConvertUtcToLocaltime, sceKernelConvertLocaltimeToUtc (clean-room specification)

Status: written 2026-12-20, step 1 of the clean-room rewrite of `system/libs/kernel_tz.c`
(`research/clean-room/README.md`; the 2026-12-08 audit, row 24: the whole file). This file is
the whole input of the implementer of step 2: the title-visible interface, each fact with its
source and rank (`docs/PS5-ALIGNMENT.md`, "Evidence levels", ranks 1-6 for library behaviour),
and the points the main session decided on 2026-12-20 (section 3.1). Where no source says how something works inside, it is
marked **implementer's choice**.

Source labels: **Console note** (rank 4): a measurement on a PS5 by a third party (a payload
process, not a title) as AnyPS5's notes report it (AnyPS5 5e58891 `docs/dev/debt/libkernel.md`,
the entries on these two functions and on `sceKernelGettimezone`), restated here as facts.
**Two emulators** (rank 5): AnyPS5 and shadPS4 agree. **AnyPS5 only** (rank 6). **Public
standard**: RFC 5545, POSIX `TZ` and tzfile(5), glibc's documented `localtime_r`, `tm_gmtoff`,
`tm_isdst`, `timezone`. **Ariel**: Ariel's environment or approved choices.

## 0. Rules for the implementer

- Read this file, Ariel's own headers (`system/libs/process.h`), what remains of
  `system/libs/kernel_tz.c` after the cut, `system/test_tz.c`, `system/Makefile`,
  `system/libs/nid_table.c`, and public documents (glibc manual: time zones, `localtime_r`,
  `mktime`, `tzset`; POSIX `TZ`; tzfile(5); RFC 5545 section 3.3.5).
- Do **not** read `private/references/` (AnyPS5, Kyty, shadPS4, prosper), the removed code or its
  git history (`git log -p`, `git show`, `git blame` of the removed lines, older copies of the
  file), nor the paragraphs on these two functions in `research/libkernel-spec/time_process.md`
  (they describe the old code's passes and search).
- Run the cut (section 1) before opening the file; it removes everything to be rewritten, the
  header comment and the private type included: **no hand deletion**. Then write a new header
  comment (what the file is, its sources from this spec). Keep `struct ps5_timesec` and its size
  assertion (ABI, section 2).
- The points of section 3.1 were decided by the main session on 2026-12-20: implement the
  decided behaviour.

## 1. The cut list

```
python -I tools/clean_room_cut.py system/libs/kernel_tz.c lines:2-14 struct:zone zone_at daylight_amount sceKernelConvertLocaltimeToUtc sceKernelConvertUtcToLocaltime --spec research/clean-room/kernel_tz.md
```

Every definition in the file. Line numbers are those of `main` at the 2026-12-20 15:23 commit (the file unchanged
since the 2026-12-20 15:08 commit): lines 2-14 are the header comment (line 1, the SPDX line, stays). Checked on
copies taken from `HEAD` on 2026-12-20: exit 0, all six items found once; the result looked at:
the SPDX line, the includes, `struct ps5_timesec` and its assertion remain, nothing else.

## 2. The interface

- **The block** a title passes, 16 bytes (Ariel's `struct ps5_timesec`, the name
  `KernelTimesec`): a signed 64-bit time at offset 0, a 32-bit `west_sec` at 8, a 32-bit `dst_sec`
  at 12. Layout: two emulators (AnyPS5 and shadPS4 `OrbisTimesec` {time_t t; u32 west_sec;
  u32 dst_sec}); the console note measured "the 16-byte block" for both calls.
- `west_sec`: the zone's **standard** offset in seconds **east** of UTC, despite the name (UTC-5
  gives -18000 stored as its 32-bit two's complement). Two emulators store seconds east; the
  console note for the sibling call `sceKernelGettimezone` on a PS5 set to US Eastern, in summer:
  -300 minutes and 60 (so east-positive and the standard offset, daylight apart). 7200 and 3600
  are the values one homebrew author reports from a console (zone not recorded).
- `dst_sec`: the daylight-saving seconds **in effect** at the instant (0 in standard time).
  AnyPS5 and shadPS4 agree; the console note: "`dst_sec` ... match the zone's history".

### 2.1 `sceKernelConvertUtcToLocaltime`

- NID `-o5uEDpN+oY`, library libkernel (`nid_table.c`, near line 704). Signature:
  `int sceKernelConvertUtcToLocaltime(int64_t utc, int64_t *local, struct ps5_timesec *tz, int32_t *dst)`.
- `*local` = `utc` + the standard offset east + the daylight seconds in effect at `utc`, the
  local wall-clock time as seconds counted like a UTC time (console note: "the converted times
  match the zone's history"; two emulators).
- `*tz` = {time field: decision T1; `west_sec`; `dst_sec`} at `utc`.
- `*dst` (32 bits, Ariel's choice O2): decision T2.
- Every output pointer is optional: a null one is not written. Returns 0 (console note: both
  calls return 0 with null outputs). An unwritable non-null pointer is not detected: the title
  faults, as it would on the console (the console's answer is unmeasured; AnyPS5's EFAULT
  0x8002000E is its own host fallback; Ariel's approved behaviour since 2026-11-08,
  `time_process.md`).
- Width of the last argument: one homebrew declares it `uint64_t *`; shadPS4 writes 64 bits,
  AnyPS5 32. Ariel writes 32 bits (Ariel's choice, O2).

### 2.2 `sceKernelConvertLocaltimeToUtc`

- NID `0NTHN1NKONI`, library libkernel (`nid_table.c`, near line 703). Signature:
  `int sceKernelConvertLocaltimeToUtc(int64_t local, int64_t reserved, int64_t *utc, struct ps5_timesec *tz, int32_t *dst)`.
- `reserved` is ignored (two emulators). Title A's libc.prx calls this function
  (`libc.prx+0x6e7fc`, run `20261108-135927-system-kms`, `time_process.md`), 33,828 times in a
  45 s run (`docs/BOARD-FACTS/scanout-formats.md`, the cost table: 145 us per call then), so its
  cost matters: a call should cost about what one host local-time conversion costs (how:
  implementer's choice, e.g. caching what does not change between calls).
- `*utc` = `local` - the standard offset east - the daylight seconds in effect at the resulting
  instant: the inverse of 2.1 for every local time that occurs exactly once.
- A local time that occurs twice (the hour repeated when daylight saving ends) or never (the hour
  skipped when it begins): decision T3.
- `*tz` = {time field: decision T1; `west_sec`; `dst_sec`} for the resulting instant.
- `*dst` (32 bits, Ariel's choice O2): decision T2.
- Null outputs skipped, returns 0, unwritable pointers not detected: as in 2.1.

### 2.3 The zone, and out-of-range times

- On the console the zone is the system's time-zone setting. Ariel: the process's zone as glibc
  reads it (`TZ` if set, else `/etc/localtime`), the board's zone until a system setting exists
  (`time_process.md`, approved 2026-11-08). The same zone libc's `localtime` / `mktime` use in
  Ariel (`research/libkernel-spec/libc2.md`, the `localtime` row), so the two always agree. A
  change of `TZ` during the run takes effect at the next call (`test_tz.c` switches zones between
  calls; glibc's `tzset`).
- An instant the host cannot convert (its year out of the host's range): no source.
  **Implementer's choice**, with the requirement: return 0, treat the zone as UTC there (offsets 0,
  `local` = `utc`), never crash.

## 3. Constants and values

No numeric constant of the old file is a console fact. The old file's own choices, all AnyPS5's
(rank 6) and not to be reproduced as such: a "month" of 2629746 s, a search of 11 months each
way for the zone's daylight amount, and a two-step resolution of a local time. The behaviour they
served is decided below.

### 3.1 Needs a source or Ariel's own choice: decided by the main session on 2026-12-20

The console note (rank 4, PS5 13.60, a zone set to UTC-3 with Brazil's history, which had
daylight saving until February 2019) reports, for both calls:

- the block's first 8 bytes held not the instant but **the time of the zone change that was then in
  force**, the latest one not after the instant. The dates tried in 2026 and 2038 all gave
  1550368800 (2019-02-17 02:00 UTC, when the last summer time ended); 1970 gave -57967200;
- the last argument was **3600**, though the zone has no summer time any more (seven years without
  one in 2026). One call alone gave 0: `sceKernelConvertLocaltimeToUtc` for 1970-01-01;
- everything else agreed with the zone's history: the converted times, the offsets and `dst_sec`.
  With null outputs both returned 0.

- **T1, the block's time field.** Options: (A) the instant itself (the old behaviour: the input of
  each call; AnyPS5 and shadPS4, rank 5); (B) the UTC second of the latest zone transition that is
  not after the instant (console note, rank 4). For B, a zone with no transition (UTC, or a POSIX
  `TZ` without rules) has no source: Ariel answers 0 there (decided). For
  `sceKernelConvertLocaltimeToUtc` "the instant" is the converted UTC (inferred: the note does not
  say which). **Decided (2026-12-20): B** (rank 4 over rank 5), with the transition found from the
  zone data glibc reads (implementer's choice how; the cost rule of 2.2 holds).
- **T2, the last argument.** The old behaviour: in UtcToLocaltime the daylight seconds in effect;
  in LocaltimeToUtc the zone's daylight amount whether in effect or not (AnyPS5 only). The console
  note: 3600 in both calls for a zone whose summer time ended years before, 0 once (LocaltimeToUtc,
  1970). **Decided (2026-12-20):** both calls answer the daylight-saving amount of the zone's most recent
  daylight period at or before the instant (0 when the zone never had one); this gives 3600 for
  every 2026 and 2038 case of the note and for US Eastern in winter, 0 for UTC; it does not explain
  the single 1970 LocaltimeToUtc 0: a known open difference (O1), no special case for it.
- **T3, repeated and skipped local times.** No console measurement. **Decided (2026-12-20): RFC 5545
  section 3.3.5** (a public standard for exactly this question): a local time that occurs twice
  means its first occurrence (still in daylight time); a local time that does not occur is read
  with the UTC offset in effect before the gap (standard time). In US Eastern: 2026-11-01 01:30
  local is 05:30 UTC; 2026-03-08 02:30 local is 07:30 UTC (03:30 daylight time).

### 3.2 Open items (decided 2026-12-20)

- **O1.** The console's 0 for LocaltimeToUtc at 1970-01-01 in the Brazil zone. Decided: recorded
  as a known open difference; Ariel adds no special case (T2's rule answers there what it answers
  elsewhere). A run that would settle it: the same calls on a console at several dates before the
  zone's first summer time.
- **O2.** The last argument's width. Evidence: AnyPS5 declares `int32_t *` and writes 32 bits
  (rank 6); shadPS4 writes 64 (rank 6); a homebrew declares `uint64_t *` (not Sony code); every
  measured value (3600, 0) fits in 32 bits. Decided, **Ariel's choice**: write 32 bits. Writing 64
  bits into a 32-bit slot would overwrite the title's neighbouring memory; writing 32 into a 64-bit
  slot leaves its upper half as the title set it (0 when it cleared it). Settled later by a title's
  call site (rank 2) or a console measurement.
- **O3.** shadPS4 types the fourth argument of LocaltimeToUtc as the 8-byte
  `{tz_minuteswest; tz_dsttime}` and fails with EINVAL when it is null; the console note measured a
  16-byte block and 0 with null outputs (rank 4 decides: 16 bytes, null allowed).

## 4. Internal contract

- Exported symbols bound in `system/libs/nid_table.c` (declared there as `void name(void)`):
  `sceKernelConvertLocaltimeToUtc`, `sceKernelConvertUtcToLocaltime`. Names and NIDs must not
  change.
- `system/test_tz.c` declares both with the signatures of section 2 and its own copy of the
  16-byte block. No other file in `system/` calls them or uses anything else from this file
  (searched 2026-12-20). No globals.
- Every export begins with `ARIEL_CALL(fmt, ...)` (`process.h`); title A calls LocaltimeToUtc tens
  of thousands of times, and the call log already caps lines per function.
- Build: `test_tz` is built from `test_tz.c`, `libs/kernel_tz.c` and `libs/kernel_process.c`
  (`system/Makefile`, the `test_tz` rule); the file is also in `ariel-run`'s loader list.

## 5. Tests (`system/test_tz.c`, POSIX zone `EST5EDT,M3.2.0,M11.1.0` and `UTC0`)

Stand as requirements (two emulators or the console note, and the zone's rules):
"utc->local, January", "standard offset east-positive", "daylight in effect 0" (the block's
`dst_sec`), "local->utc, January", "utc->local, July", "daylight in effect", "standard offset
unchanged", "local->utc, July", "all outputs null", "UTC zone: local = utc", "UTC zone: no daylight
amount", and the control "control: July at UTC-5" (must fail). The uuid, getpid and exit checks
in the same program test `kernel_process.c` and are not part of this rewrite.

Pin AnyPS5-only behaviour; the three changes decided 2026-12-20 (T1-B, T2):
- "  t = the input" (line ~72, UtcToLocaltime, January): expects the last transition at or before
  the instant, 2025-11-02 06:00 UTC = 1762063200, not the input.
- "  t = the local input" (line ~75, LocaltimeToUtc, January): expects the same 1762063200.
- "  dst out = in effect" (line ~71, UtcToLocaltime, January): expects 3600, not 0 (the zone's
  most recent daylight amount). "  dst out = the zone's amount" (line ~74, 3600) stands.
- The year of round trips (lines ~83-97: one miss, at 1793512800, read an hour earlier): the
  expected values stand under T3 (RFC 5545, the repeated hour read as its first occurrence); only
  its comment changes, to cite RFC 5545 instead of AnyPS5.

Add with the rewrite, each with a control that must fail: a skipped local time (2026-03-08 02:30
EST5EDT gives 07:30 UTC); the time field 0 in `UTC0` (no transition); the July block's time field
(2026-03-08 07:00 UTC = 1772953200); the cost requirement of 2.2 checked once on the board's
run log of title A (calls and time per call), not as a gate.

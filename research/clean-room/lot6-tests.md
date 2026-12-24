# Copied test blocks in eight test files: clean-room specification

Status: written 2026-12-22 on `cr-lot6`, step 1 of the clean-room rewrite (`research/clean-room/README.md`)
for test blocks the audit of 2026-12-22 found following a GPL-2.0-only emulator's tests. Only tests
are rewritten: no library's behaviour changes. It is the whole input of the implementer. Section 12
waits for the main session; the rest is written as if its recommendations are taken.

## 0. Rules for the implementer

- Run the cut first, from the repository root, once, **without opening the script**:
  `bash research/clean-room/cuts/lot6.sh`. It finds each block by its own hash, so it still works after
  another lot changed another part of a file; if one block is missing it changes nothing (exit 1).
  Tried on copies 2026-12-22: exit 0; a second run and an altered block refused; `test_net.c` as
  `cr-lot4` has it also cut.
- Read: this file; `research/clean-room/README.md`; `research/clean-room/misc.md` 3.4; the test files
  after the cut; the libraries under test in `system/libs/` (their comments cite an emulator by line:
  do not follow those citations); `system/libs/process.h`, `dialog_page.h`; `system/Makefile`;
  FreeBSD, POSIX, Linux manual pages.
- Do **not** read: `private/references/`; `private/license-audit*`; the removed blocks in any form
  (`git log -p`, `git show`, `git blame`, `git diff` across the cut, another worktree's copy); the notes
  that describe the old blocks or list their values: `kernel_equeue_aio.md` and `rtc.md` in this
  folder, `research/libSceImeDialog-spec.md`, `libSceRtc-spec.md`, `libSceAudioOut2-spec.md`,
  `libSceNetCtl-spec.md`, `libSceAgcDriver-spec/registry-and-flat-slot.md` and `batch-3-and-lot-4.md`,
  `libSceNet-spec/pool-mac.md`, `libkernel-spec/sync.md` and `title-e-lot2.md`. What they hold for these blocks is
  restated here.
- **Choose on purpose** your own fixtures, payloads, strings, dates, sentinels, waits, grouping, order
  and messages. Where only one value can test a rule (the first value past a limit), use it and say in
  a comment that it is the limit. Otherwise a comment says why the value was chosen.
- **A real control for each group of rules** (README, "Lessons"): the library built with one rule
  broken (`-D<NAME>_MUTATION=n`, 0 in every real build, as `system/libs/ime_dialog.c` does), or the
  same checker function run on a defective stand-in passed as its argument. A second check that wants
  the opposite of the first is not a control. Each section says which form is accepted.
- Ranks (`docs/PS5-ALIGNMENT.md`, "When the sources disagree"): 2 a title's own calls or a module it
  ships; 3 FreeBSD; 4 a third party's console measurement or firmware reading, as an emulator's note
  reports it; 5 two emulators that agree; 6 one alone. Nothing here was measured on a PS5 by us.

## 1. The cut

| File | What goes | Lines |
|---|---|---|
| `system/test_equeue.c` | in `descriptor_events`: the pipe, regular file and TCP parts, the waiter woken by an add, five stop checks; their two thread helpers | 189, in 5 ranges |
| `system/test_agc_driver.c` | the registry checks and their control; the debug side | 58, in 3 |
| `system/test_ime_dialog.c` | in `main`: from "no dialog" to the last answered field; the result reader; the stop children's parameter; three locals | 145, in 5 |
| `system/test_audio_out2.c` | before Initialize; the context attributes; the speaker report and its checker | 60, in 4 |
| `system/test_audio_out.c` | sceAudioInOpen's single refusals | 6 |
| `system/test_rtc.c` | leap years and days of the week; GetTime_t and its control | 40, in 2 |
| `system/test_net.c` | the resolver's refusals; the callback slots; the MAC address refusals | 44, in 3 |
| `system/test_files.c` | three reachability cases and their comment | 5 |

547 lines. Some ranges are wider than the copied part, because the project's own checks inside them used
the copied fixtures or the page's running request count. Those rules are listed below too, marked
(own): nothing the old blocks checked may be lost.

## 2. `system/test_equeue.c`: descriptor events

**Contract.** `descriptor_events()` keeps its queue `q`, the locals `ev[4]`, `n`, `marker`, `t`, `b`, two
waits (`t20`, `t1s`) that the kept UDP and AF_UNIX parts use, and the helpers `child_add`, `control`,
`now_ms`. Use your own waits. The kept end of the function needs, declared at its scope: `ac` (an open
connected stream socket), `ls` (any other open descriptor to close), `app` (a regular file open for
reading and writing), `path` (its name, unlinked at the end). No event may be left in `q` when a part
ends. The test links `kernel_equeue.c` alone, so where the title's `close` or `shutdown` would call the
hooks `ariel_equeue_descriptor_closed(fd)` and `ariel_equeue_receive_shut(fd)`, the test calls them.

**Rules** (rank 3: FreeBSD releng/11.4; filters READ -1 and WRITE -2, EV_ADD `0x1`, EV_EOF `0x8000` from
`sys/event.h`; codes `0x80020000 | errno`):

| # | Rule | Source |
|---|---|---|
| E1 | Nothing ready within the wait: ETIMEDOUT, the count 0 | the rule of every wait in the library; checks kept in this file show it |
| E2 | An event carries the descriptor in `ident`, its filter, the add's `udata`; `sceKernelGetEventUserData` answers `udata`, not `data` | `struct kevent`; `kern_event.c` |
| E3 | `flags` is exactly EV_ADD while there is no end of file | no EV_CLEAR on the add |
| E4 | Level-triggered: reported at each wait while ready, gone once the bytes are read | the same |
| E5 | A wait with no timeout sleeps until the descriptor becomes ready, then returns the event | `kqueue(2)` |
| E6 | Pipe READ: `data` = the bytes buffered. No writer left: EV_EOF, and `data` still counts the bytes not read, down to 0, still reported | `sys_pipe.c` `filt_piperead` |
| E7 | Any `size` is accepted on a pipe's read end | `filt_piperead` reads no watermark |
| E8 | File READ: `data` = size - position; at the end not ready; ready again when another descriptor appends | `vfs_subr.c` `filt_vfsread` |
| E9 | (own) Position past the end: ready, `data` negative | the same (ready when nonzero) |
| E10 | File WRITE: always ready, `data` 0 | `filt_vfswrite` |
| E11 | Listener READ: not ready with no connection; `data` = the connections waiting | `uipc_socket.c` `filt_solisten` |
| E12 | Connected socket WRITE: ready, `data` = the send room, above 0 | `filt_sowrite` |
| E13 | Connected socket READ: `data` = the bytes waiting, no EV_EOF; not ready once read | `filt_soread` |
| E14 | (own) The title shuts its read side with bytes queued: ready at once, `data` 0, EV_EOF | `soshutdown`, `sorflush` |
| E15 | The peer closes, all read: `data` 0, EV_EOF; (own) `fflags` 0 at a clean close | `filt_soread`: `kn_fflags = so_error` |
| E16 | Delete of a live event 0, a second delete ENOENT, for READ and WRITE | `kqueue_register`, EV_DELETE |
| E17 | Adding the same descriptor and filter again answers 0 and leaves one event | `kqueue_register` |
| E18 | A closed descriptor's events leave the queue: delete answers ENOENT; an add on it EBADF, both filters | `knote_fdclose`; the descriptor lookup |
| E19 | (own) A queue handle that is not live: EBADF for add and delete | `kevent`'s own lookup |
| E20 | A waiter already asleep on a queue wakes when a ready descriptor is added to it | `KNOTE_ACTIVATE` wakes the queue |
| E21 | Named stops (child status 9): `size` above 1 on a socket and on a regular file, READ and WRITE; an open descriptor 0. When 0 is closed at the start the add answers EBADF (child 3) | the project's rule: no source gives an answer |

**What a good test needs**

- E2 needs `data`, `udata` and the descriptor all different, or a mix-up passes.
- E4: two waits in a row with nothing read between them, both reporting.
- E5 and E20: a fixed sleep does not prove the waiter slept, and a waiter that returned early must
  fail. Show that it had not returned just before the event was made. Give a waiter that should be
  woken a bound longer than any plausible delay, so that a broken library fails instead of hanging
  the check.
- E6: more than one unread amount at the end of file, the last one 0.
- E8: a position neither 0 nor the size, so the size alone, or the position alone, is a wrong answer.
- E11: a count above 1, and the count after one is accepted.
- E14 and E15 need **two connections**. A socket the title shut for reading already reads `data` 0 and
  EV_EOF, so the peer's close proves nothing on it (the old block had this hole).
- E17: check that the second add's `udata` is the one reported (new; FreeBSD updates it).
- TCP needs a bound port chosen by the host, so parallel checks do not collide.

**Controls.** `kernel_equeue.c` has no mutants and none in the Makefile depends on these blocks. Add
`EQUEUE_MUTATION` builds, each required to end nonzero with a `[bad]` line of the rule named:

1. an empty pipe ready (E4)
2. no EV_EOF when the writer is gone (E6)
3. `data` 0 at end of file with bytes left (E6)
4. a file's `data` counted from its start (E8)
5. not ready past the end (E9)
6. a file's WRITE `data` its size (E10)
7. a listener always answering 1 (E11)
8. a socket's WRITE `data` 0 (E12)
9. `ariel_equeue_receive_shut` ignored (E14)
10. no EV_EOF at the peer's close (E15)
11. a nonzero `fflags` at a clean close (E15)
12. a delete that answers 0 and keeps the event (E16)
13. `sceKernelGetEventUserData` answering `data` (E2)
14. an add that wakes nobody (E20)
15. closed descriptors' events kept (E18)
16. a socket's WRITE `data` always 1 (E12; added after the review of the 2026-12-22 commit)

They replace the inverse `control()` lines that went with the cut. The kept ones stay.

## 3. `system/test_agc_driver.c`

### 3.1 The rest of the resource registry (title D imports these 11)

The prototypes at the top of the file stay. U = `0x8A6C9018`. Each of these answers U for **any**
arguments, null pointers included, and writes no output: `RegisterGdsResource`,
`UnregisterOwnerAndResources`, `UnregisterAllResourcesForOwner`, `GetOwnerName`, `GetResourceName`,
`GetResourceType`, `GetResourceUserData`, `SetResourceUserData`,
`GetResourceBaseAddressAndSizeInBytes`, `GetResourceShaderGuid`, `FindResourcesPublic` (all
`sceAgcDriver...`). Source: AnyPS5 (rank 6), and the stand-in library title D's dump holds, where each
of the 11 only returns that constant (observed in disassembly; not a PS5 run).

It must cover, for each function: a call with every pointer valid; a call with every pointer null; where
there is an output (GDS handle, two names, type, user data, base **and** size, the shader id's 16 bytes),
the output unchanged. The owner ids passed must include 0. `FindResourcesPublic` takes a callback:
pass a real function and check it was never called (new; an address that is not code would hide a
call). A table of cases with one checker is a natural form. Add the unwritten-output rule for
`GetDefaultOwner`, `RegisterOwner` and `RegisterResource`, whose kept checks look at the answer only.

### 3.2 The debug side (titles A and C)

| Functions (`sceAgcDriver...`) | Answer | Source |
|---|---|---|
| `SetValidationErrorOutputFrequency`, `Set` / `GetSubmitValidationMode`, `Set` / `GetSubmitValidationConfig` | `0x8A6C1000`, nothing read or written | rank 4: the module a title bundles returns the constant (AnyPS5's note); OpenAGC the same |
| `GetShaderDebuggingStatus` | 1 | rank 4: the 5.50 library (the same note); later firmware not known |
| `IsSubmitValidationEnabled`, `IsCaptureInProgress`, `IsTraceInProgress` | false | rank 6, unmeasured |
| `RequestCaptureStart`, `RequestCaptureStop`, `TriggerCapture` | `0x8A6C1000` | rank 6 |

Cover each function, and for the two getters the output unchanged. The configuration's size is not
known, so give a buffer well above a word and check all of it. New and cheap: a null pointer answers the
same.

**Contract.** The kept stream checks after this block pass `&dbg`, a live `uint32_t`: declare it.

### 3.3 Controls

The end of `main` counts the failures of its control: one kept check, plus the two that were cut. Set
the number in `if (g_bad == before + 3)` to what remains there. For the registry and the debug side
run your checker on stand-ins passed to it: one answering 0, one that answers U but writes its output,
one that answers another error for a null pointer. Each must show faults. `AGC_EOS_MUTATION=2` does not
depend on these blocks, but its recipe requires exactly two lines starting
`[bad] end of submission: pending`: no new message may start so.

## 4. `system/test_ime_dialog.c`

**Contract.** `main` keeps the page's creation and the check that the variable was unset; the new checks
follow. Kept helpers: `make_page`, `see_request` (seq, max, enter label, text), `answer`, `u16set`, `u16is`,
`expect_stop`, `struct param`, `struct result`. The kept code needs:

- `static struct param g_cp` and `static void child_param(void)`: a valid parameter for the stop children.
- `static void stop_too_long(void)`: through `answered_body`, an OK answer one unit longer than that
  parameter's max.
- in `main`: a `struct param pa` that is valid but for the max and buffer the kept checks set, `ext` (a
  zeroed buffer of at least 128 bytes passed as the extended parameter), and no dialog open at the end
  of your part.

`make_page(1)` gives a fresh page and may be called again. A request's seq is even and grows by 2 per
Init on a page; take it from the page instead of counting by hand. `abort_seq` is never cleared by a
request.

**Rules.** Codes: BUSY `0x80bc0001`, NOT_OPENED `0x80bc0002`, NOT_IN_USE `0x80bc0107`, BAD_MAX
`0x80bc0016`, BAD_BUFFER `0x80bc0017`, INVALID_ADDRESS `0x80bc0031`. "Page" = the approved channel
(`sdk/PROPOSAL-ime-dialog-channel.md`, `dialog_page.h`), the project's own.

| # | Rule | Source |
|---|---|---|
| I1 | No dialog: GetStatus NONE | rank 5 (AnyPS5, shadPS4) |
| I2 | No dialog: Term, Abort and GetResult with a buffer answer NOT_IN_USE; the buffer is not written | rank 4 (measured, PS5 12.40, AnyPS5's note) |
| I3 | GetResult with a null pointer: NOT_OPENED, with no dialog and with a finished one | rank 6, contradicted (section 12, Q1) |
| I4 | Init: null parameter INVALID_ADDRESS; max 0 or above 2048 BAD_MAX; null buffer BAD_BUFFER; the max before the buffer (own). No dialog opens and no request reaches the page (own) | rank 5; page |
| I5 | Init opens: 0, RUNNING; the request carries max, enter label and the text up to its NUL, at most max units | rank 5; page |
| I6 | Init while a dialog is open: BUSY, no new request (own) | rank 5; page |
| I7 | Unanswered: GetStatus stays RUNNING at every poll and never waits; GetResult NOT_OPENED | RUNNING rank 5; GetResult rank 6, contradicted (Q1) |
| I8 | Answered OK: FINISHED; the text and a NUL in the title's buffer, nothing after the NUL (own); result OK (0) with the 12 reserved bytes zeroed | end states rank 5; NUL and zeroing rank 6 |
| I9 | (own) The answer is taken by the title's next call, whichever it is: the buffer is untouched before it; GetResult, Abort and Term take it too; Abort then answers NOT_OPENED and Term 0, neither raising `abort_seq` | page, the library's model |
| I10 | OK with an empty text: the buffer is the empty string | rank 6 |
| I11 | Finished: Abort NOT_OPENED; Term 0, then NONE, a second Term NOT_IN_USE; `abort_seq` not written by either (own) | Abort rank 6, contradicted (Q1); Term rank 5 |
| I12 | Term while RUNNING: 0, NONE, GetResult then NOT_IN_USE; `abort_seq` = that request (own) | rank 6, contradicted (Q1); page |
| I13 | Answered cancelled: FINISHED, result 1, the buffer kept | rank 5 for the state; buffer rank 6 |
| I14 | Abort while RUNNING: 0, FINISHED, result 2, the buffer kept; `abort_seq` = that request (own); a second Abort NOT_OPENED | rank 5; second Abort rank 6 |
| I15 | (own) An answer that arrives after an Abort is not taken: result and buffer stay | page |
| I16 | (own) An answer with an older request's seq does not finish the new dialog | page |

**What a good test needs**

- The initial text, the typed text and the buffer's earlier content differ in length and in their first
  unit; a shorter typed text over a longer old one shows a missing NUL.
- One initial text longer than max, one shorter with units after its NUL, one exactly max long (new).
- At least one unit above `0xff`, and one surrogate pair, in a request and in an answer (new: every old
  string was ASCII, so a copy of the low byte would have passed). The kept helpers take ASCII only, so
  write that comparison on the units.
- An enter label other than 0 in one request and a different one in another.
- The buffer larger than max + 1, its whole tail checked.
- The number of polls in I7 is yours; also bound their total time, so a call that waits is seen.
- Cases are independent when each opens its own dialog and closes it; a grid of call against state
  (none, running, finished in each of three ways) covers most rows.

**Controls.** `system/Makefile` builds `IME_DIALOG_MUTATION` 1 to 12 and requires each to fail with a
`[bad]` line. Ten depend on the cut checks: 1 the text not written (I8), 2 a cancel writes the buffer
(I13), 3 max 2049 accepted (I4), 4 finished without an answer (I7), 5 Abort does not tell the launcher
(I14), 6 Term does not (I12), 7 the enter label not passed (I5), 10 GetResult with no dialog NOT_OPENED
(I2), 11 no NUL (I8), 12 the initial text not cut at its NUL (I5). 8 and 9 are seen by the kept stops,
which need `child_param`. Add, since nothing proved these: 13 the buffer checked before the max (I4);
14 the reserved bytes left as they were (I8); 15 only GetStatus takes the answer (I9); 16 any answer
taken whatever its seq (I16); 17 Init accepted over a finished dialog (I6).

## 5. `system/test_audio_out2.c`

**Contract.** The code macros stay. The kept mastering checks need `mparam` in `main`: an array of
`uint32_t` whose first word is a parameter set's id. The first block runs before the kept
`sceAudioOut2Initialize`; no other call may precede it.

| # | Rule | Source |
|---|---|---|
| A1 | Before `sceAudioOut2Initialize`, `GetSpeakerInfo`, `MasteringInit`, `MasteringTerm` and `MasteringSetParam` answer `0x80268006` whatever the arguments, nothing written | mastering rank 4 (the 13.60 module, AnyPS5's note); speaker report rank 6 |
| A2 | `ContextSetAttributes`: a handle that is not a live context `0x80260503`, before the list; a null list with a count `0x80260502`; a null list with count 0, 0 | rank 6 |
| A3 | A valid list is accepted, 0. Title D passes one attribute: id 2, a 4-byte value 1 | rank 2 for the call; the answer rank 6 |
| A4 | `GetSpeakerInfo`: null `0x8026800C`, before the flags; flags above 1 `0x80268001`; nothing written | rank 6 |
| A5 | Flags 0 and 1: 0 and the same report, 80 bytes and no more: type 0, available bits `0x3`, slot 0 at azimuth 30, slot 1 at -30, both elevation 0, the 14 others -360 in both fields, every other byte 0 | rank 4: what a console set to a 2-channel television reports (AnyPS5's note); the zero padding rank 6 |

**What a good test needs**

- A1: for each function a call valid in all else, and one with every other argument wrong, so the order
  is proved. Check the report's memory after each.
- A2: the handle 0 and one never given, each with a bad list, so the order is proved. New: a context
  destroyed earlier, if one is at hand without disturbing the kept order.
- A3: title D's call is a fact and is used as it is; new: a list of several attributes, one with a null
  value of size 0.
- A4: the first flag value past the limit and one with only a high bit set; the whole record unchanged.
- A5: compare all 80 bytes with a record built from the rule, over a fill that is not 0 and equals no
  field, with a guard on both sides. Start from a different fill for each flag value.

**Controls.** No mutant of the Makefile depends on these blocks. Stand-ins passed to the checkers are
accepted: left and right exchanged; the empty slots 0; 81 bytes written; the flags before the pointer;
the list before the handle. For A1 one real build (`AO2_MUTATION=1`: the speaker report's arguments
checked before the initialisation), since a stand-in cannot know the library's state.

## 6. `system/test_audio_out.c`: sceAudioInOpen's refusals

`int sceAudioInOpen(int user, uint32_t type, uint32_t index, uint32_t len, uint32_t freq, uint32_t param)`.
`misc.md` 3.4 is the source (rank 4 for the rules and their order, rank 5 for the codes). Each of these
alone, the rest valid: a length other than 128 or 256 `0x80260102`; a frequency other than 48000 or 16000
`0x80260103`; a type above 5 `0x80260104`; an index other than 0 `0x80260106`; a format whose low 4 bits
are above 2, or whose bits 4 to 7 are above 1, `0x80260106`. The four checks kept after the marker prove
the order.

It must cover: several lengths and frequencies on each side of the valid ones, 0 included; the first
type past the limit and a large one; several indexes; the first bad channel code and the first bad
encoding, each with the other half valid, and a larger one of each; the user varied. **A refused Open
takes no port**: the kept checks right after expect the first handle, `0x30000000`, so close anything you
open. Control: the same checker on stand-ins with one rule dropped each (the encoding not looked at;
type 6 taken; any length up to 256), as `system/test_audio_in.c` does. `AO_MUTATION=1` does not depend on
this block.

## 7. `system/test_rtc.c`

**Contract.** Kept and usable: `days_to` (a day count made the long way), `struct dt` and `t`, `want`,
`epoch`, `bad` (hour 24), all declared between the two markers. Nothing after the second marker needs a
name from it.

### 7.1 Leap years and the day of the week (first marker)

- `sceRtcIsLeapYear(year)`: 1 or 0 by the Gregorian rule, with no upper bound; a year below 1
  `0x80B50008` (rank 5).
- `sceRtcGetDayOfWeek(year, month, day)`: 0 Sunday to 6 Saturday, proleptic Gregorian. The first failing
  check answers: month 1 to 12 `0x80B50009`; year 1 to 9999 `0x80B50008`; day of that month `0x80B5000A`
  (rank 4: measured on a PS5, firmware 13.60).

It must cover: the four classes of year (divisible by 400, by 100 only, by 4 only, by none), the lowest
valid year, 0, a negative one, one above 9999; every day of the week at least once, a date in the first
year, one in the last, one on each side of the end of February in a leap and in a common year; the
month before the year and the year before the day (a call wrong in two), both limits of each range, a
day that exists only in a leap year. Derive the expected values from an oracle, not from a list: a sweep
against glibc's `timegm` / `gmtime_r` (proleptic from year 1), or `days_to` with 0001-01-01 a Monday.
Controls: stand-ins with the Julian rule (every fourth year), a week starting on Monday, the year
checked before the month.

### 7.2 sceRtcGetTime_t (second marker; title E)

`int sceRtcGetTime_t(const void *date, int64_t *seconds)`.

| # | Rule | Source |
|---|---|---|
| T1 | Whole seconds since 1970-01-01 00:00:00, 0 for that instant, the microseconds dropped | arithmetic; the call rank 6 |
| T2 | The answer has 64 bits | the same; the output's type |
| T3 | Either pointer null: `0x80B50002` | rank 6 |
| T4 | A date that fails the date check (`sceRtcGetTick`'s, kept above) gives that check's code, nothing written | the check rank 5; nothing written rank 6 |
| T5 | A valid date before 1970: 0 written, `0x80B50008` | rank 6; decided 2026-12-21 (`rtc.md` R3), from a measured sibling |

It must cover: the epoch and its two neighbours one second away; dates in several years whose expected
count comes from `days_to` and the time of day (or `timegm`), never written out; a date with the largest
microsecond, whose second must not round up; a date past the 32-bit unsigned range and one between the
signed and the unsigned limit; the last second of 9999; T4 on at least two fields, and one date both
invalid and before 1970 (the check first: nothing written); T5 far from 1970 as well as near. The output
is preset to a value that is neither 0 nor the expected one, in every bit of its upper half too.

Controls: the checker on stand-ins that cut the answer to 32 bits, that round the microseconds, that
answer a negative count for T5, and that write 0 when the check fails. The Makefile has no mutant here.

## 8. `system/test_net.c`

Lots 4 and 5 change other parts of this file; touch only what stands at your three markers.

### 8.1 sceNetResolverStartNtoa's refusals (in `check_resolver`)

`(rid, name, addr, timeout, retry, flags)`. **Contract**: `r1` and `r2` are live resolvers and `a` is a
`uint32_t` with a kept preset; use your own output if you prefer. EINVAL `0x80410116`: a negative timeout
or retry; a timeout from 1 to 999999 microseconds; a flag bit other than `0x1` and `0x10000`; a null name
or output. Then EBADF `0x80410109` for an id not alive. EINVAL comes before the id. Source: rank 4, a
reading of the module and a run of the 13.42 module, as AnyPS5's note reports them; the null pointers and
their place before the id rank 6.

It must cover: each alone on a live id; each together with a dead id (the order); an id never given and a
destroyed one; both ends of the refused timeout range; a high flag bit, and a bad bit beside an accepted
one; the output untouched by every refusal. No case may reach a lookup: valid arguments on a live id
would. Do not pass `0x1` or `0x10000` alone on a live id: they are named stops. New and cheap: the
library's errno cell (`*sceNetErrnoLoc()`) reads 22 or 9 after each. Controls: stand-ins with the id
checked first; the short timeouts taken; an unknown flag ignored.

### 8.2 The callback slots (in `check_net_ctl`)

**Contract.** At the marker slot 0 holds the callback of `a`, which has seen its one event, and `b` is a
free `struct ctl_seen` for you (declared above, used nowhere else; `ctl_callback` counts calls). After
your part slot 0 must still hold it. Slots 1 to 7 may be left taken or free: the kept lines clear them.

Rules (rank 5: AnyPS5 and shadPS4 agree on the codes, the eight slots and the lowest free one; one event
per change of state is AnyPS5 after KytyPS5): eight callbacks at most, the id is the slot, the lowest
free first; one more answers `0x80412103`, its id output untouched; `sceNetCtlUnregisterCallback` of a
taken slot 0, of an empty one `0x80412104`, of an id outside 0 to 7 `0x80412105`; a callback gets its
first event at the next `sceNetCtlCheckCallback`, one that had it gets none; a callback in a slot used
before starts with no event seen.

It must cover: all of these; **two** slots freed in an order that is not ascending, so that "the lowest"
is told from "the last freed"; ids just outside both ends and far outside; an unregistered callback not
called again (new); per-slot counters, or several `struct ctl_seen`, so that one called twice and another
not at all is seen. Controls: stand-ins for register that give the highest free slot, or write the id on a
refusal; and a check run on a counter that saw one event too many.

### 8.3 sceNetGetMacAddress's refusals (in `main`)

`int sceNetGetMacAddress(void *addr, int flags)`: a null address, or flags other than 0,
`0x80410116`, the six bytes untouched (**rank 6: one emulator alone**). Keep the call
`check_host_mac()` after the marker, and say in its comment that it uses fake trees. Never make a valid
call here: it reads the host's adapter. Cover several flag values, a high bit and all bits among them; a
null address with flags 0 and with a bad flag; every byte of the output with a guard after the sixth.
Control: a stand-in that writes before it checks, and one that looks at the low byte of the flags only.

## 9. `system/test_files.c`: sceKernelCheckReachability through ".."

Three cases go, with their comment; the kept ones around them (a final `.`, a trailing slash, a folder's
`..`, a link loop, the climb out of a mount) stay, so the new comment must also head those that follow.
The tree has the folder `/app0/Data` with the file `Level0.txt`; add another if you prefer.

Rule (POSIX pathname resolution, the ENOENT and ENOTDIR of `stat()`; FreeBSD `stat(2)`, rank 3): every
component before a `..` must exist and be a folder, even when the `..` would cancel it. A missing one
answers ENOENT `0x80020002`; one that is a file ENOTDIR `0x80020014`; so does a component below a file,
also when enough `..` follow to climb out of it again.

It must cover: each of the three with a target that exists, so that a resolver that only edits the text
would answer 0; the missing component at two depths; the file case with one and with several levels
below the file. Your own names and shapes. Control: the checker on a stand-in that removes
`name/..` pairs from the text and asks `sceKernelCheckReachability` for the rest: every case must fail
there. No mutant of the Makefile depends on these three.

## 10. What stays, and why

- `system/test_ksync.c`, semaphore creation (the audit: low, optional). Not copied in substance: the
  arguments differ, and what is alike (a count above the maximum, a maximum of 0, a null name) is the
  call's own list of refusals, which `kernel_sync.md` section 4 has from console measurements (rank 4).
- `system/test_audio_out2.c`, the mastering checks after `sceAudioOut2Initialize` (low, optional). They
  were written in lot 3 from `av-audio.md` section 6 by an implementer who had not seen the old ones; the
  likeness is the call's small state machine.
- `system/test_agc_driver.c`, the registry's first calls and the workload streams; the UDP, AF_UNIX and
  other stop checks of `test_equeue.c`; the order checks of sceAudioInOpen: the project's own.
- Taken although rated optional or not rated: the debug side, the speaker report with its checker, leap
  years and days of the week, the three blocks of `test_net.c`, the reachability cases, the waiter woken
  by an add and five stops. Each repeats argument values or an order, and costs little.

## 11. Comments that cite the emulator

To change with this rewrite (line numbers before the cut):

| File | Lines | Change |
|---|---|---|
| `test_ime_dialog.c` | 6-15, the header | the source of the answers is this file, section 4; state the mutants 1 to 17; no emulator test cited |
| `test_ime_dialog.c` | 42, 56 | the constants and layouts: this file; the layouts as `libs/ime_dialog.c` asserts them |
| `test_ime_dialog.c` | 357, 369 | the longest field: rule I4; the panel size: one emulator's assumption, unmeasured |
| `test_agc_driver.c` | 218 | cite section 3.1 (the stand-in and one emulator), not the emulator alone |
| `test_rtc.c` | 71-72 | 719162 is calendar arithmetic; the check stands without the emulator's name |
| `test_files.c` | 1820-1821, 1826, 1844-1845 | drop the citations of the emulator's tests; keep the rule in words |

The other citations inside the cut go with it. New comments cite this file, FreeBSD, POSIX or a title.
Citations in parts this lot does not touch (`test_equeue.c` 448, 481-484; `test_audio_out.c` 101;
`test_audio_out2.c` 957, 1166, 1224, 1308; `test_rtc.c` 213; the rest of `test_net.c` and
`test_files.c`) are true and are left to the final sweep.

After the review the main session brings up to date the notes that describe the old blocks or count
their checks: the files named in section 0 as not to be read, and `av-audio.md` section 6.

**`system/Makefile`** changes only to add mutant builds, their `check` lines and their names in `clean`.
While working run only the eight tests and their mutants, not the full check.

## 12. To decide (recommendation first)

- **Q1. Four text field answers where the two emulators disagree** and nothing is measured. The library
  follows AnyPS5; shadPS4 (PS4) answers otherwise:

  | Call | The library today | shadPS4 |
  |---|---|---|
  | GetResult, null pointer, finished | `0x80bc0002` | `0x80bc0031` |
  | GetResult, running | `0x80bc0002` | `0x80bc0106` |
  | Term, running | 0, the field closes | `0x80bc0106`, the field stays |
  | Abort, finished | `0x80bc0002` | `0x80bc0105` |

  (With no dialog, shadPS4 answers GetResult's null pointer `0x80bc0107`.) **Recommend keeping the
  library as it is**: this lot changes tests only, and neither side has a higher rank. The new checks say
  "rank 6, contradicted" beside these four, so a later measurement knows what to change.
- **Q2. Rules with one emulator as the only source.** Listed so that nobody takes a passing check for
  evidence about the console: the MAC address refusals; the answers of ContextSetAttributes; the speaker
  report's error order; the three "in progress" queries and three capture requests; GetTime_t's "nothing
  written", null pointers and pre-1970 answer; the resolver's null pointers; the text field's empty
  answer, NUL, zeroed reserved bytes and the four of Q1. **Recommend keeping each check**, as a record
  of what the project decided, marked rank 6 in its comment.
- **Q3. Mutation switches in `kernel_equeue.c` and `audio_out2.c`.** They have none. **Recommend adding
  them** (0 in every real build, the pattern of `ime_dialog.c`); the alternative, stand-ins, cannot reach
  a queue's wait or the library's initialised state.

**Decided 2026-12-22 (the main session): Q1, Q2 and Q3 as recommended.** The library keeps its four
contradicted answers and the checks say so; the rank 6 checks stay, marked; the mutation switches are added
to `kernel_equeue.c` and `audio_out2.c`, 0 in every real build. The cut has been run (the commit after the
spec): the implementer starts from the tree as it is.

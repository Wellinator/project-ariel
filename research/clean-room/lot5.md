# Address text, heap report, utime, makecontext, semaphore memory, WebSocket calls, the texture pattern: clean-room specification

Status: written 2026-12-22 on `cr-lot5`, step 1 of the clean-room rewrite
(`research/clean-room/README.md`) of what the audit of 2026-12-22 and the review of lot 4 found derived
from a GPL-2.0-only emulator in these files. `lot5-ampr.md` holds libSceAmpr and the APR path calls;
`register.md` the launcher's scheduler (UI track). This is the whole input of the implementer for its
files. It holds facts only. Section 10 waits for the main session's decision; the rest is written as if
every recommendation is taken.

## 0. Rules for the implementer

- The rules, the ranks and the cut command of `lot5-ampr.md` section 0 apply. The cut (`bash
  research/clean-room/cuts/lot5.sh main`, run once, **not opened**) serves both files. It needs a tree
  with lots 4 and 6, whose `test_http2.c` and `test_net.c` this work builds on.
- Read: this file; the files of section 1 after the cut; `system/libs/process.h`, `nid_table.c`,
  `kernel_file.c` (`ariel_utimes`), `agc_private.h`; `research/clean-room/lot4.md` 5.1;
  `system/test_kbatch3.c`, `system/test_http2.c`; `system/Makefile`; FreeBSD's sources named below; RFC
  3986, 4291, 5952.
- Do **not** read, besides that list: `research/libSceNet-spec/class-b-steps-1-3.md`,
  `research/libkernel-spec/batch3.md` and `libc-ext.md`, `research/libSceAgc-spec/lots-12c-12d.md`,
  `research/libSceHttp2-spec/websocket.md`: they describe the removed code.
- "A" is AnyPS5 (rank 6 when alone; rank 4 for a console measurement or firmware reading its notes
  report).

## 1. The cut

| File | What goes | Lines |
|---|---|---|
| `system/libs/net.c` | `sceNetInetPton`, `sceNetInetNtop`, their comments and helper | 78 |
| `system/libs/libc_internal.c` | the heap report with its constants and comment; `ariel_utime` and its comment | 43, in 5 ranges |
| `system/libs/kernel_context.c` | `ariel_makecontext`, what it enters, its comment and constants | 49, in 2 ranges |
| `system/libs/agc.c` | the three semaphore-memory calls, their state, constants and comment | 92 |
| `system/libs/http2.c` | the section "WebSocket requests": four calls, their helpers, comment and two codes | 130 |
| `system/test_net.c` | the address-text checks | 45 |
| `system/test_libc_internal.c` | the heap-report and backtrace checks | 34 |
| `system/test_agc.c` | `test_semaphores` and its comment | 84 |
| `tests/agc/agc_draw.c`, `tests/graphics/desc_read_test.c`, `tests/graphics/tex_test.c` | `texel()` | 8 each |

## 2. Address text (`system/libs/net.c`; titles A, B, C and E)

Family numbers are the console's: `NET_AF_INET` 2, `NET_AF_INET6` 28 (the host's differ). The kept
`net_fail(errno)` sets both errno cells and returns `0x80410100 | errno`; the kept defines give EINVAL
22 and EAFNOSUPPORT 47. ENOSPC is 28 (FreeBSD `sys/errno.h`); its define went with the cut and has no
other user. Every direct call in the 53 titles AnyPS5 looked at passes family 2.

**`int sceNetInetPton(int af, const char *src, void *dst)`**: 1 converted, 0 not an address, negative
on an error.

- Null `src`: `0x80410116` (rank 6; L1). Another family: `0x8041012F` (rank 5).
- IPv4 text is four decimal parts with no leading zero, as FreeBSD's and glibc's `inet_pton` take it.
- Measured on a PS5 13.60 and a PS4 10.71 (rank 4): white space (0x20 or 0x09-0x0D) closes the IPv4
  text, and what comes after it is not looked at. White space before the address, or any other byte
  after it (`0x01` and `0xA0` were tried), is 0. A result of 0 leaves `dst` and the errno cell as
  they were.
- Measured on the PS5 (rank 4): `dst` null with IPv4 text answers 1 or 0 and writes nothing. In IPv6
  text with a dotted IPv4 tail, the tail ends the same way and a leading zero in it fails; white space
  after hexadecimal IPv6 text fails. An IPv6 conversion to a null `dst` crashed the process: a **named
  stop** (the kept helper `pton6_null_stops` in the test expects one, exit 7).
- IPv6 text: RFC 4291 2.2.
- Success does not touch the errno cell.

**`const char *sceNetInetNtop(int af, const void *src, char *dst, u32 size)`**: `dst`, or null with
both cells set.

- Null `src` or `dst`: 22 (rank 6; L1). Another family: 47 (rank 5). Text and terminator longer than
  `size`: 28, `dst` untouched (FreeBSD `lib/libc/inet/inet_ntop.c`, ISC licence, and two emulators).
- The text is `inet_ntop(3)`'s: dotted decimal; RFC 5952 for IPv6.

Both use `ARIEL_CALL`.

**Tests** (inside `check_net_b1`, `test_net.c`; the marker is at its end, just before the closing
brace; the socket variables above it are not needed). Prove, with addresses and texts of your own: each
of the six ending bytes, with something after at least one; white space before; a stray control byte
and a byte above 0x7F after; too few, too many, too large and zero-led parts; the destination **and**
the byte after it, and the errno cell, after a success and after a 0; the null destination for both
results; each error code; the IPv6 forms (compressed, full, dotted tail, tail with an ending byte,
zero-led tail, white space after hexadecimal); the stop. For ntop: every error; the exact size and one
less, for both families; a refusal leaving the buffer; a compressed and an uncompressed IPv6 text; a
round trip through both calls over varied addresses. One control: the host's `inet_pton` refuses a text
the library accepts. Real mutants: the ending bytes without VT and FF; leading white space skipped; 0
also setting errno; ntop's size off by one.

## 3. The heap error report (`system/libs/libc_internal.c`; title A)

`void sceLibcInternalHeapErrorReportForGame(void *mspace, void *block, u32 error)` (`al3JzFI9MQ0`).
Title A's `libc.prx` calls it when its check of a heap block fails, then traps on purpose (rank 2).
Written to standard output by a payload on a PS5 13.60 (rank 4, reported by A), each line ending in LF:

```
[SceLibc] A heap error is detected.
[SceLibc] -- Mspace Name --
[SceLibc] <name>
[SceLibc] -- Error reason --
[SceLibc] segment out of range.
[SceLibc] pid:<0x...> tid:<0x...>
```

- `<name>` is the string at `mspace + 0x3B0` (also where title A's `libc.prx` reads it, rank 2), then
  a space and `(%2u)` of the u32 at `mspace + 0x3F4` when it is not 0 (A only). The name must stop before +0x3F4.
- The two reason lines are printed for error 1 only; 38 other values printed none.
- The angle brackets around the two ids are literal characters of the console's output, not
  placeholders: `pid:<0x5a17> tid:<0x2b03c>`. (`<name>` above is a placeholder.)
- The block was not read. A null mspace faulted: see L2.
- Ids: `ariel_getpid` and `scePthreadGetthreadid`, both weak declarations here; 0 when absent.

Ariel adds one line of its own, beginning `[libc]`, with the error, both pointers and the caller. Use
`ARIEL_CALL`.

**Tests**: the kept helpers `captured`, `report` and `backtrace` give what a call prints. The kept end
of `main` reads two ints: `control_ok` (declared earlier) and **`control2_ok`, which you declare**: 1
when a control of this block failed as it must. Prove: the six lines, whole and in order, with a number
of two digits and one of more; the number absent at 0; no reason for 0, 2 and a large value; a name
that fills its field with no terminator; an empty name; the ids equal to the two calls' answers; the
null mspace; the block pointer never read (give an unmapped one); `sceLibcInternalBacktraceForGame`
(kept) printing `[libc] backtrace of heap "<name>"`. Real mutants: the reason for every error; the
number always printed; the name unbounded.

## 4. utime (`system/libs/libc_internal.c`; title H)

`int ariel_utime(const char *path, const struct ps5_utimbuf *times)`; the two structs and
`ariel_utimes`'s prototype are kept. As FreeBSD's `utime(3)`: `utimes` with both times in whole
seconds, or with null for "now". Its answer and errno are the answer. The title's errno must be
unchanged on success. Write it from the manual page and the interface; it is a few lines. FreeBSD's
`lib/libc/gen/utime.c` (BSD) may be read; if its text is copied, keep its notice and add a row to
`THIRD-PARTY.md`. Use `ARIEL_CALL`.

The checks in `test_libc_internal.c` are Ariel's own and stay. Add: both times read back with zero
nanoseconds; a time before 1970; null times within a second of the clock. Real mutant: the two times
exchanged.

## 5. makecontext (`system/libs/kernel_context.c`; title H)

`void ariel_makecontext(struct ps5_ucontext *ucp, void (*start)(void), int argc, ...)`
(libSceLibcInternal, `GipcbdDM5cI`). **Base it on FreeBSD** `lib/libc/amd64/gen/makecontext.c`
(`releng/11.4`, Copyright 2003 Marcel Moolenaar, BSD 2-clause): read it there, keep its copyright,
conditions and disclaimer above the code, and add a row to `THIRD-PARTY.md`. The console's own version
was never compared with it. What it does (rank 3, FreeBSD being the console kernel's and libc's
origin):

- `ucp` null, or a context whose `mc_len` is not the structure's size: nothing is done.
- `argc` below 0 or above 6, a null stack, or a stack below `MINSIGSTKSZ` (2048 on amd64): `mc_len`
  becomes 0, so that a later setcontext refuses it (EINVAL).
- Else the context enters `start` with up to six 64-bit integer arguments, on the top of the given
  stack aligned down to 16, with the alignment the ABI gives a called function. The signal mask, the
  FPU state and the link are not touched.
- When `start` returns: with a link, that context resumes; without one the process exits with status 0.
  `ucp` must still be alive then. If resuming the link fails, `abort()` (L3).

In this repository: address fields **by the names of `struct ps5_ucontext` / `ps5_mcontext`**, never by
number (L4). The length to compare is `MC_LEN` (kept). Resume with `ariel_setcontext`. End the process
with `ariel_exit(0)` (kept declaration; it is `_exit`: `atexit` functions do not run, a known
deviation; say so in the comment). The file's header lists sources; add this one. Use `ARIEL_CALL`.

**Tests**: `test_kbatch3.c`'s makecontext checks were judged Ariel's own and stay. Add: `argc` -1; a
stack of exactly 2048; a stack whose end is not aligned; unused arguments 0 (FreeBSD zeroes them); the
mask and link unchanged; an invalid link (in a fork, L3). Real mutants: the entry stack off by 8; the
sixth argument lost; the link ignored; `mc_len` kept on a refusal.

## 6. Semaphore memory (`system/libs/agc.c`; titles A and C through libSceJobManager)

| Call | NID |
|---|---|
| `int sceAgcSetAmmSemaphoreMemory(void *memory, u64 size)` | `OQTgEXyihvA` |
| `int sceAgcSetSemaphoreMemory(void *memory, u64 size)` | `v3G+IipShZs` |
| `int sceAgcGetSemaphoreLabel(u32 index, void **label)` | `hFQ9pUxoLQ4` |

**A is the only source** for the codes and conditions; its note says they, and the clearing, are the
firmware's (rank 4, a reading; not measured). What the titles do (rank 2): their job manager gives up
on any label answer but 0 and hands the label to `sceAgcAcbMemSemaphore`.

One range per process, shared by both registrations. A registration answers, the first that applies:

1. a range is already registered, by either call: `0x8A6C0048`, whatever the arguments;
2. the size is not a multiple of 0x4000: `0x8A6C0002`;
3. only `sceAgcSetSemaphoreMemory`: a size above `0x40000000`: `0x8A6C000B`;
4. the memory is not a multiple of 0x4000: `0x8A6C0002`.

A refusal writes nothing. Else the whole range is zeroed, exactly, and kept: 0. A size of 0 succeeds
and registers nothing. Null memory with a size, or a range past the end of the address space, faults on
the firmware: a named stop.

A label is 32 bytes: `*label = memory + 32 * index`, 0. Nothing registered: `0x8A6C0049`, the pointer
not looked at. An index at or past `size / 32`: `0x8A6C000B`, `*label` untouched. A null `label`
otherwise: a named stop.

The calls may come from several threads: two registrations at once must give one success. Do not hold a
lock across `ariel_stop`. Each registration logs one line, `[agc] <function>(<memory>, <size>) ->
<answer>`, which board plans look for. `GetSemaphoreLabel` uses `ARIEL_CALL_HOT` (called per job), the
others `ARIEL_CALL`. The comment states the two firmware steps Ariel lacks: a libkernel check of the
range and a message to the driver; their refusals are unknown (`docs/PS5-ALIGNMENT.md`, "The semaphore
memory registration skips two firmware steps").

**Tests**: `static void test_semaphores(void)` in `system/test_agc.c` (its prototype and its call at
the end of `main` are kept). The kept `semaphore_stops(which, memory, size)` forks a registration (0)
or a label into null (1) and gives the exit status, 7 for a stop. State is per process and cannot be
undone, so order matters, or cases may run in forks. Prove: every code; each adjacent pair of the four
conditions with both true, the earlier winning; the limit on one call only, at its edge; a refusal
writing nothing; an empty registration and what it leaves possible; the zeroing exact at both ends;
labels at the first, an inner, the last and the first refused index, and at the largest u32; a refused
label leaving the output; the state after a refused second registration, by both calls; the three
stops; the non-AMM call succeeding (in a process of its own). **Use a layout, sizes, fill values,
indexes and a case order of your own.** Real mutants (`-DAGC_SEM_MUTATION=n`; today there are none):
one more or one fewer byte zeroed; the alignment of memory before the limit; the limit on both calls;
labels 64 bytes apart; the index bound off by one; an empty registration kept.

## 7. The WebSocket calls (`system/libs/http2.c`; title E)

I compared them with A's two revisions: the four calls, the helper behind the three message calls, the
helper for the scheme and the section's comment follow A in tests, order and split. The scheme reader's
body is Ariel's own; it goes too, so that its split does not guide the new code.

**The behaviour is `lot4.md` 5.1, "What the calls do"**, with its ranks; the test written there
(`ws_checks`) stays and must pass. What it does not say:

- Signatures: `test_http2.c` holds the prototypes. NIDs: `-0wUiGX74GQ` create, `BlZ8niq3nHU` close,
  `WYszaHaIkWs` text, `ksn0O9Iilb0` data.
- Two codes went with the cut: `0x817B1061` (scheme) and `0x80433060` (null URL, libSceHttp's code;
  rank 6). The others are the kept `HTTP2_ERROR_...` defines.
- **Order.** Two orders have a source beyond A's code: a null text or data is refused before the id is
  looked at (measured, PS5 13.40, rank 4), and the template is looked at before the URL (the module,
  rank 4). The rest is free where no result changes; see L5 for the buffer.
- The scheme is RFC 3986 3.1: a letter, then letters, digits, `+`, `-`, `.`, then `:`. A URL that has
  none is a named stop: the console's answer is not known.
- The new request belongs to its template like any request (`HTTP2_REQUEST`): owner, SSL context,
  version and a copy of the settings from the template, method `GET`, its URL, the kept field
  `websocket` 1, no transfer. Other kept calls use that field to stop by name. Kept helpers: `find`,
  `new_id`, `copy_settings`, `dup_or_stop`, `stop_fmt`, `g_lock`.
- Callbacks, buffer and user pointer are not stored: Ariel has no handshake, so nothing would use them.
- One log line per created request, beginning `[http2] request <id>:`. `ARIEL_CALL` on all four.
- A PS5 whose handshake fails reports it through the error callback from a thread of the library
  (measured, 13.40, rank 4). Not done: a known deviation; keep it in the comment.

`HTTP2_WS_MUTATION` (a kept macro; `system/Makefile` builds 1 to 5 and requires each to fail): plant 1
the buffer not zeroed, 2 the URL looked at before the template, 3 a message call answering 0, 4 `http`
accepted, again in the new code. 5 is in kept code. The test needs no change; if one is found missing,
add it.

## 8. The texture pattern `texel()` (three GPU tests)

Signatures, kept by the callers: `static uint32_t texel(uint32_t u, uint32_t v)` in `agc_draw.c` and
`desc_read_test.c`; `static uint32_t texel(uint32_t u, uint32_t v, uint32_t k)` in `tex_test.c`, `k`
being the iteration. The result is an RGBA8 texel, R in the low byte. The tests fill a texture with it,
draw or sample, and compare every pixel, so it must make a wrong address, pitch, channel order, table
or stale frame visible:

- the same arguments always give the same value, with no state and no table to prepare;
- different coordinates give different values over the largest texture (4096 x 4096), at best by
  construction (a one-to-one map of the packed coordinates); if not, state the measured number of
  repeats;
- neighbours, exchanged, halved, doubled and 256-byte-shifted coordinates, and another `k`, differ in
  most bytes; every byte takes all 256 values and depends on both coordinates;
- at (0, 0) it is not 0, so memory never written is seen;
- the marker values stay rare enough not to hide a fault (at most a few texels in the largest texture):
  `CLEAR` `0x11223344` (`agc_draw.c`), `MARK` `0x6A6A6A6A` and `PAD` `0xDEADBEEF` (`desc_read_test.c`),
  `PAD` and the per-iteration clear colour (`tex_test.c`), and `0`.

Do not start from memory of "the usual hash". If you use a published mixing function, name it, its
author and its licence. One shared header for the three is allowed.

**What depends on it.** Every expected value is computed by calling `texel()` when the test runs:
`agc_draw.c` in `want_px` and where the texture is filled; `desc_read_test.c` where the textures are
filled (the second table holds the complement) and the reference array; `tex_test.c` where the textures
are filled (complement again) and in the pixel comparison. **No shader and no stored file depends on
it**: `desc_read.comp` only samples and copies, and a search of all 2,023 tracked files for the 20,478
values of the first 64 x 64 texels (four iterations) found none. `tools/texc/tex_pattern.h` is another
pattern, not in this cut.

Test the function on the CPU, once, by a small check of the properties above; name the tolerance for
"most bytes". The three GPU tests run on the board later (author or main session): their controls must
still be seen.

## 9. Contract

- Exported names, NIDs and signatures do not change; `nid_table.c` is not edited.
- `sceNetInetPtonEx` and the byte-order calls in `net.c` are not in this cut.
- Builds to run: `test_net`, `test_libc_internal`, `test_kbatch3`, `test_agc`, `test_http2`,
  `ariel-run`, and the three GPU tests (build only).

## 10. To decide (recommendation first)

- **L1. A null pointer in the address calls.** Today EINVAL (A). shadPS4 answers EFAULT (14) for both
  calls, and it also refuses a null destination that a PS5 was measured accepting. Neither measured the
  null source. **Recommend EINVAL**, rank 6 against rank 6, no change. A title would see another code
  only when passing null; none is known to.
- **L2. A null mspace.** The console faults. **Recommend keeping one `[warn]` line and returning**: the
  caller traps right after, and the line names the cause. A title sees no difference.
- **L3. A link that cannot be resumed.** Today the process ends quietly with status 0; FreeBSD aborts.
  **Recommend `abort()`**: it is the source's behaviour and makes the fault visible. A title would
  notice only with a broken link.
- **L4. The context structure's layout: a step of its own.** Ariel's is FreeBSD's (registers at 0x10,
  `mc_len` 0x320). A later revision of A reports, from two homebrew ports on firmware 9.00, `mc_len`
  0x480 with the registers at 0x40, `rip` 0xE0, `rsp` 0xF8, and the link at 0x4C0 (rank 4; the stack
  fields after it not measured). shadPS4 has the same machine part. Code that writes `rip` and `rsp`
  itself (fibers) would break on Ariel's layout. **Recommend a separate step for getcontext, setcontext
  and makecontext together**, after this rewrite; writing by field name makes it a change of the
  structure only.
- **L5. The WebSocket buffer on a refused create.** Zeroed once the arguments pass, even when the
  template or URL is then refused: A's code only (rank 6). **Recommend keeping it**: lot 4's test
  checks it, and no title was seen depending on either answer. The alternative (zero on success only)
  changes that test.
- **L6. `sceAgcGetSemaphoreLabel`.** The audit left it to this spec. **Recommend cutting it with the
  other two** (done in the script): it reads their state and has the same origin.

For the main session, after the review: the older notes listed in section 0 and in `lot5-ampr.md` still
retell A's notes and code and need rewording; they were not changed here.

**Decided 2026-12-22 (the main session): L1-L6 as recommended.** What a decision leaves to a later step is
queued in `TODO.md`, not part of this lot.

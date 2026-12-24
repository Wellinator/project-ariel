# Clean-room rewrite before the first public release

Status: **finished 2026-12-22**, on `main` since 2026-12-23 (merges of the same day). Started
2026-12-20: the author chose approach A, rewrite, the project stays MIT (`docs/DECISIONS.md` 2026-12-20).
What was rewritten, file by file, and what is left: "The state of each file" below.

## Why

The read-only audit of 2026-12-08 (local, `private/license-audit-20261208/gpl-audit.md`) found
code on `main` copied or closely paraphrased from AnyPS5 (GPL-2.0-only), about 40 files in
`system/libs/` plus some tests. Three libraries were already rewritten this way (libSceAvPlayer,
libSceAjm, libSceAcm, `docs/DECISIONS.md` 2026-12-08). This folder holds the specifications for
the rest.

## The method (three people who never share what they read)

1. **Spec writer.** Reads the current Ariel file, its tests, the existing `research/` notes, the
   board facts, and the references in `private/references/` (AnyPS5, Kyty, shadPS4, prosper)
   **as evidence only**. Writes `research/clean-room/<file>.md`:
   - the title-visible interface: each function's arguments, results, error codes and their
     order, side effects a title can observe, struct layouts the title shares;
   - every fact with its source and evidence rank (`docs/PS5-ALIGNMENT.md`); a fact known only
     from AnyPS5 is restated as a fact ("the console answers X when Y", rank 6), never as its
     steps, its order of statements, its helper names or its private data structures;
   - constants that are AnyPS5's own choices (not console facts) listed separately, each marked
     **implementer's choice** or **needs a source** (the main session decides);
   - Ariel's internal contract that other files depend on: exported symbols, their signatures,
     shared structs and globals, the NIDs bound in `system/libs/nid_table.c`;
   - the cut list: the exact functions (names) the implementer removes before writing;
   - which tests in `system/test_*.c` stand as requirements and which pin copied behaviour
     (to be rewritten from the spec too).
   It never writes code or pseudo-code that follows another implementation.
2. **Implementer.** Has never read the cut functions, AnyPS5 or the spec writer's notes beyond
   the spec. First removes the cut list with `tools/clean_room_cut.py` (without opening the old
   bodies), then writes the functions from the spec, Ariel's own headers and public documents
   (FreeBSD, POSIX, the kernel). Never reads `private/references/`, the removed code, or its git
   history (`git log -p`, `git show`, `git blame` of those lines).
3. **Reviewer.** Compares the new code against AnyPS5 for shape (order of statements, helper
   split, names, private constants), checks it against the spec and the tests, and runs the
   file's test and its controls. A shape match sends the function back to a new implementer.

## Rules

- One file (or one small group of one library) per step; each step buildable and tested,
  committed after its review passes.
- Behaviour a title relies on does not change unless the spec shows the old behaviour was only
  AnyPS5's choice; such a change is listed in the step's commit and in the spec.
- Facts from AnyPS5 that are console facts stay usable (`docs/DECISIONS.md` 2026-11-25: facts,
  not code or tables). Tables are re-derived from a permissive source or the console, never copied.

## Lessons from the first lot (libkernel, 2026-12-20)

- **The cut names leak the old split.** A spec's cut command shows the old helper names, and an
  implementer read `evf_mode_ok` / `evf_match` / `evf_consume` and split the new code the same
  way (judged acceptable there: each helper is one line of a spec rule). From the next lot the cut
  command lives in its own file, `research/clean-room/cuts/<spec>.sh`, which the implementer runs
  without opening; the spec names only what a title sees and the internal contract.
- **Inverse assertions are not controls.** A "control" that fails whenever the main check passes
  proves nothing; each new check needs a real mutant (the code broken on a copy, the check seen
  failing).
- **Worktree agents start from an old commit** (2026-12-20), not `main`: the implementer first
  fast-forwards its own branch to `main`, which holds the spec.

- **A rewrite can match the cut code without seeing it** (lot 3, http, 2026-12-21): the first
  http2_cookie.c matched the removed file statement by statement and used its private names,
  while the implementer reported no access (only the cut script, `git status --short`, the files
  after the cut). The removed code descends from a public project, so a model may recall it. The
  reviewer's shape comparison is what catches it; the part is cut again on its own branch and a new
  implementer, told to choose its own structure on purpose, writes it.

## The state of each file

Checked 2026-12-23 at the 2026-12-23 commit against the three lists: the audit of 2026-12-08, the audit of 2026-12-22
(both local) and `final-sweep.md`. For each file: the lines the audit names, or the lines the cut commit
removed, were compared with the file at HEAD. What is the same is signatures, `ARIEL_CALL` lines, includes,
error-code names, checks an interface forces and code the audits rated clean; no body of a cut function is
back. The originals were not opened for this check: the comparison with them is the reviewers', in each
step's merge.

**Rewritten.** Libraries are `system/libs/<name>.c` and tests `system/test_<name>.c` unless a path is given.

| Specification | Files | Commits |
|---|---|---|
| `research/libSceAvPlayer-spec/`, `libSceAjm-spec/` | avplayer, ajm | 2026-12-08 |
| `kernel_*.md`, `pthread.md` | kernel_file, kernel_sync, sync_on_address (the `_umtx_op` part), kernel_equeue, kernel_aio, kernel_sysinfo, kernel_tz, kernel_direct, kernel_apr, kernel_module, pthread_sync, pthread_thread | 2026-12-20, 2026-12-21 |
| `libc.md`, `rtc.md`, `json2.md`, `savedata.md` | libc_core, libc_internal, libc_stdio, rtc, json2, savedata; test libc_core; `shell/launcher/save_list.h` (reads the new format) | 2026-12-21, 2026-12-22 |
| `http.md`, `http2-engine.md` | http, http2, http2_cookie, http_xfer | 2026-12-21, 2026-12-22 |
| `misc.md`, `misc-ime.md` | ime, system_gesture, web_browser_dialog, audio_in, game_update, keyboard, mouse, app_content, system_service; test web_browser_dialog | 2026-12-21 |
| `np.md`, `np-auth.md` | np_trophy2, np_uds, np_manager, np_commerce, np_auth, np_auth_authorized_app_dialog; tests np_commerce, np_auth, np_auth_authorized_app_dialog | 2026-12-21, 2026-12-22 |
| `av-videoout.md`, `av-audio.md` | videoout, ngs2, audio_out, audio_out2; test audio_out2 | 2026-12-21, 2026-12-22 |
| `av-agc.md`, `agc-shader-facts.md` | agc_shader, agc_cb (the wait, DMA_DATA and COPY_DATA writers); test agc_shader | 2026-12-22 |
| `pad.md`, `lot4.md` | pad, np_session_signaling, signin_dialog, convert_keycode; tests signin_dialog, http, http2, net | 2026-12-22 11:58 |
| `lot5.md`, `lot5-ampr.md` | ampr, `system/libs/apr_cmd.h`, kernel_apr, agc, net, libc_internal, kernel_context, http2; tests agc, libc_internal, net; the pattern of `tests/agc/agc_draw.c`, `tests/graphics/desc_read_test.c` and `tex_test.c` (now `texel.h`) | 2026-12-22 |
| `register.md` (ShadowMountPlus) | the scheduler of `shell/launcher/register.h`, `shell/reg_sched_test.c` | 2026-12-22 14:45 |
| `lot6-tests.md` | tests equeue, agc_driver, ime_dialog, audio_out, audio_out2, rtc, net, files | 2026-12-22 14:09 |
| `final-sweep.md` | convert_keycode, fps_overlay, `system/libs/json_read.c` and `.h`, three guards of `system/libs/libatrac9/`; tests convert_keycode, fps | 2026-12-22 19:58 |
| `agc-defaults.md` | the initial context of `sdk/src/draw.c` (now `initial_ctx.h`), the getters of agc; test agc_submit | 2026-12-22 16:59 |

**Removed.** `system/libs/agc_defaults_v8.c`, `_v10.c`, `_v11.c` and `tools/agc_defaults.py` (2026-12-22),
replaced by `agc_regdefs.c` and `tools/agc_regdefs.py`; prosper's rows out of `system/test_agc_cb.c`.

**Kept, rated low or optional, judged not to need a rewrite** (the checks an interface forces, or a common
idiom): `sceAgcDriverSubmitMultiAcbs` and `MultiDcbs` (`agc_submit.c`), `sceUserServiceGetUserName` and the
accessibility getters (`user_service.c`), `struct sd_param` (`savedata_param.h`), the user-message buttons of
`shell/launcher/dialog_host.h`, the semaphore refusals of `system/test_ksync.c` (`lot6-tests.md` section 10),
the event callback of `net_ctl.c`, the failure priority of `ssl.c`, the 20 ms calibration of
`kernel_time.c`, the wait table of `sync_on_address.c` (below). In `shell/launcher/register.h`, ShadowMountPlus's
configuration files, keys and list of default folders in its order: the format a user's files have
(`register.md` section 4); the scans around it were compared and rated Ariel's own.

**Phrases in the documents: reworded 2026-12-23** (`final-sweep.md` section 2.2 has the method, the
counts and what stays). **In the code comments: reworded the same day**, 29 runs in 20 files under `system/`;
licence texts, paths and lists stay (same section). Code that came after the sweep's base (2026-12-22) was not compared with the references,
except the two rewrites merged on 2026-12-23, which had their own reviews. The other limits of the search are
in `final-sweep.md` section 5.

## Queue found while reviewing

- `system/libs/sync_on_address.c`, the address-wait table: **closed 2026-12-22**. Re-rated clean by the
  final sweep (`final-sweep.md`, sections 2 and 6 item 4): hashed chains with a lock, a multiplicative hash
  and wakes in arrival order are the general design of a sleep queue (FreeBSD `sys/kern/kern_umtx.c`,
  BSD-2), and no text is shared. A rewrite (`final-sweep.md` 3.4) stays optional, after the release.

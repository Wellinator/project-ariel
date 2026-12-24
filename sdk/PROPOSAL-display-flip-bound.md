# Proposal: a time bound on the flip's EBUSY retries (2026-11-13)

Status: **approved 2026-11-13, the recommended options** (the author: "Prossiga com as
recomendações": option A, question 2 counted from before the flip, question 3 the SDK test).
**Implemented 2026-11-13** as in Concretely (A): `sdk/test_display_flip` 18 checks, its control
built against the old `display.c` killed by the 2 s alarm (it was still retrying);
`system/test_videoout` the EBUSY case (away at 1001 ms, back by a modeset) and its control (the
bound off: the old stop, exit 7). The CPU tests pass on the board too, and its kernel (7.2.11)
has the same flip path (`docs/BOARD-FACTS/input-and-display.md`, "The page flip's EBUSY"); the path itself not
run there (`run-b-away`, the author's window).

## Why

`ariel_display_flip()` (`sdk/src/display.c:486`) first waits for the previous flip's event
(`wait_queued(ds, timeout_ms)`), then submits the page flip, and while the kernel answers `EBUSY`
it retries: up to 1000 tries (`display.c:510`), each followed by `ariel_display_dispatch(ds, 17)`
(`display.c:514`). `timeout_ms` does not apply to that loop. The worst case is about 17 s in one
call. The system's flip worker (`system/libs/videoout.c` `display_flip()`) calls it with 1000 ms,
and its own 1 s "away" bound (`VO_AWAY_BOUND_MS`, from the hotplug proposal) starts only after the
call returns 0. So a CRTC that keeps answering `EBUSY` holds the worker for ~17 s: no flip event
reaches the title, and the title's rendering wait stops the run after 2 s
(`system/libs/agc_submit.c:1549`, "a rendering wait on a buffer that does not leave the screen"),
long before the flip gives up. With no rendering wait pending, the flip giving up makes the worker
stop the run itself ("the modeset or the flip was refused", `videoout.c` `display_flip()`). Both
contradict the hotplug proposal's model (the title never waits on the monitor). `display.h` documents the flip only as "0 on success", so bounding it, or giving
`EBUSY` its own answer, changes what the call promises: rule 4.

## Facts

| Fact | Level, source |
|---|---|
| The legacy page flip goes through the atomic helpers on amdgpu: `drm_mode_page_flip_ioctl()` calls `crtc->funcs->page_flip`, amdgpu's DM sets it to `drm_atomic_helper_page_flip()`, which builds a state and calls `drm_atomic_nonblocking_commit()`; amdgpu's `atomic_commit` is `drm_atomic_helper_commit()` | 1, linux master `7e1392a`: `drm_plane.c:1379`, `:1535-1542`; `amdgpu_dm/amdgpu_dm_crtc.c:587`; `drm_atomic_helper.c:3992-4013`; `amdgpu_dm/amdgpu_dm.c:2161` |
| A nonblocking commit whose CRTC's previous commit has not reached `flip_done` gets `-EBUSY` ("Userspace is not allowed to get ahead of the previous commit with nonblocking ones"); the same for a connector's or a plane's previous commit | 1, `drm_atomic_helper.c:2381-2404` (`stall_checks()`), `:2541`, `:2584-2591`, `:2606-2613` (`drm_atomic_helper_setup_commit()`) |
| A blocking commit instead waits up to 10 s for the commit before the previous one to clean up (`cleanup_done timed out`) | 1, `drm_atomic_helper.c:2420-2424` |
| The legacy ioctl also answers `-EBUSY` when the primary plane has no framebuffer: "currently unbound, presumably due to a hotplug event, that userspace has not yet discovered". That one does not clear by waiting: only a new modeset binds a framebuffer | 1, `drm_plane.c:1465-1477` |
| The SDK's placed flip is an atomic `NONBLOCK` + `PAGE_FLIP_EVENT` commit (`place_commit()`), the unplaced one `drmModePageFlip(..., DRM_MODE_PAGE_FLIP_EVENT)`; both end in `stall_checks()` | 1, `sdk/src/display.c:497-501` |
| **EBUSY has never been measured on the board.** Every recorded flip-test summary prints `EBUSY retries: 0` (8 summaries in the two phase 1 kms runs, `20261104-133323-phase1-kms` and `20261104-134812-phase1-kms`; no later run prints the counter). The comment "can happen right after the modeset commit" dates from the first flip code (2026-11-04) and is a reading of the uapi, not an observation. Persistent `EBUSY` (the unbound-plane case, or a predecessor whose `flip_done` never comes while the stream is dead) is **not observed either** | 1 (the counters); the cases: level 1 code, no board evidence |
| The 1000 tries and the 17 ms slice are Ariel's own numbers (one 60 Hz frame), no source | `display.c:493-495` (the C6 comment) |
| Callers: the flip worker (1000 ms, `videoout.c` `display_flip()`); `tests/agc/agc_draw.c`, `tests/core/flip_test.c`, `tests/graphics/cube_kms.c`, `tests/graphics/tri_kms.c`, `shell/launcher/launcher.c` (`FLIP_TIMEOUT_MS` 1000), `tests/agc/scanout.c` (1000). All of them treat any nonzero answer as a failure and end (the launcher: exit 9) | 1, the files |
| The flip worker's 1 s bound: above the largest turn-to-event time measured on the board (455, 553, 595 ms, three kms runs of title B, the first flip's modeset included), below the title's 2 s rendering wait | 1, `videoout.c:1160-1166`; `sdk/PROPOSAL-display-hotplug.md` "Concretely" |
| On the PS5 the title never waits on the display controller: `sceVideoOutSubmitFlip` queues the flip and returns (a full queue of 16 answers `SCE_VIDEO_OUT_ERROR_FLIP_QUEUE_FULL`, `0x80290012`); the system shows it at a vblank | 3, AnyPS5 `src/Buffer.cpp:356-380`, `src/VideoOutDriver.cpp:520-527` (`research/libSceVideoOut-spec.md`, "sceVideoOutSubmitFlip"); Ariel's flip queue does the same (`videoout.c`, "the flip queue") |
| A title keeps running when the display goes away; the system tells it nothing | the author's direction, no source (`docs/PS5-ALIGNMENT.md`, the "display goes away" row; `sdk/PROPOSAL-display-hotplug.md` A) |

So on the PS5 side the question is only the system's: the title is already isolated by the flip
queue. What must not happen is the system's worker sitting longer than the title's 2 s rendering
wait, or ending the run, because the CRTC refuses a flip.

## Options

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **One deadline, and EBUSY its own answer.** `timeout_ms` bounds the whole call: the wait for the previous event and the `EBUSY` retries share one start time; each retry dispatches for at most the time left (and at most 17 ms). Past the deadline while the kernel still says `EBUSY`: one line, return **`-EBUSY`**; other failures stay `-1`. The flip worker passes its away bound and counts it from **before** the flip call; `-EBUSY` (or the bound passed) makes the screen **away**, the same path as a missing event: the title's flips go on the vblank clock, and the worker's watch brings the screen back by a modeset, which is also what clears the unbound-plane `EBUSY` | The worker's worst case becomes 1 s plus one 100 ms dispatch slice for everything the screen does, as the hotplug proposal derived; a refusing CRTC is treated as a screen that went away, as the kernel's own comment suggests; the demos keep their meaning of `timeout_ms` and only end sooner | The call's contract changes (the deadline now covers the retries; a new negative answer); the 17 ms slice stays Ariel's number |
| B | A count: return `-EBUSY` after N tries, `timeout_ms` still only for the wait | Smallest diff | The time still depends on the slice and on how fast the kernel answers; the worker cannot budget it against the 2 s wait |
| C | A bound in refresh periods (N frames of `ds->mode.vrefresh`) | Ties the bound to the mode | Every caller already speaks milliseconds (`timeout_ms`, the worker's 1 s, the 2 s rendering wait); a third unit adds a conversion and no behaviour A lacks |
| D | Keep it, document the 17 s worst case in `display.h` | No change | The worker can still stall past the title's 2 s wait and end the run on a refusing CRTC |

## Concretely (A)

- `sdk/include/ariel/display.h`: the flip's comment becomes "Queues a vblank-synchronized flip to
  'buffer'. `timeout_ms` bounds the whole call (the wait for the previous flip's event and the
  retries while the kernel answers `EBUSY`). 0 on success, `-EBUSY` when the CRTC still refused at
  the deadline, -1 on other errors."
- `sdk/src/display.c` `ariel_display_flip()`: one `t0` before `wait_queued()`; `wait_queued()` gets
  the time left; in the loop, `left = timeout_ms - elapsed`; `left <= 0` -> `[error] the flip to
  buffer N: EBUSY for M ms (K tries)` and `return -EBUSY`; the dispatch slice `min(17, left)`; the
  1000-tries count goes (the deadline replaces it). `flip_ebusy` stays as the statistic.
- `system/libs/videoout.c` `display_flip()`: `t0` taken before `g_sops.flip(..., g_away_bound_ms
  or 1000)`; the event wait counts from that `t0` (today from after the flip); `r == -EBUSY` ->
  `screen_away("the flip refused (EBUSY) for N ms")`, return 1; the overlay retry happens only for
  answers other than `-EBUSY`. The stop stays for the other refusals with the connector there.
- Other callers: no code change (any nonzero still ends them); their `timeout_ms` of 1000 now also
  bounds the retries.
- `docs/PS5-ALIGNMENT.md`: the "display goes away" row gains "or the CRTC refuses flips (EBUSY)
  past the bound". `TODO/part3-title-h-runs.md`: the C6 item closed. `docs/REVIEW-2026-11-12/audits-c4-c6.md` C6: the open note
  closed.
- Tests:
  - SDK (new, CPU, `sdk/test_display_flip.c` in the container): `display.c` linked with
    `-Wl,--wrap=drmModePageFlip` (always `EBUSY`) and a `ds->dev->fd` that is the read end of an
    empty pipe (poll times out for real); `ariel_display_flip(ds, 1, 0, 300)` must answer
    `-EBUSY` in 300-340 ms (tolerance: one 17 ms slice plus scheduling). A second case: `EBUSY`
    three times then 0 -> 0 and `ds->queued` set. **Control:** the same test built against
    `git show HEAD:sdk/src/display.c` must fail (it answers -1 after ~17 s; the test kills it at
    2 s and counts that as seen).
  - `system/test_videoout` (fake display): a fake flip answering `-EBUSY` -> the screen away
    within the bound, the title's flips go on the clock (events, count), the screen back by one
    modeset when the fake flip accepts again. **Control:** the old `display_flip()` (the `-EBUSY`
    branch removed) stops the run (`display_stop` in the child: exit seen).
  - Board: nothing new can make `EBUSY` on demand; `run-b-away` (already queued for the author)
    exercises the path if the monitor's return leaves the plane unbound. Not a gfx-ok case.

## To decide

1. **A** (one deadline + `-EBUSY`, the worker treats it as away), B (a count), C (refresh periods)
   or D (document 17 s)?
2. The worker's budget: the event wait counted from **before** the flip call, so the whole
   "the screen answered" time stays within the 1 s bound (recommended), or kept from after the
   flip (then up to 2 s + 100 ms, past the title's 2 s rendering wait)?
3. The SDK test with `--wrap` (a new test binary under `sdk/`, the SDK has none today): yes, or
   only the `system/test_videoout` fake and the board?

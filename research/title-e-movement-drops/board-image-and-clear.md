# Title E's frame drops in the world: the board's image and the clear after the unlock (2026-12-07)

Part of [Title E's frame drops in the world](../title-e-movement-drops.md).

## The board's own image without a controller (run image1, 2026-12-07)

Main's image (2026-12-05) was put on the board at the author's request, and the walk route run once
with the image's installed `ariel-run`: the launcher running, the first title run after the boot,
no controller connected (the log's `[pad] SDK pad open: no controller connected`; the earlier
runs had one). The route waits on flips, so a slower run reaches each phase later: the walk, from
the stick's first push to its release (the `[pad] sticks` records), is CSV 114.0-174.4 s here
against 94.0-95.6 to 148.2-149.9 s in walk8, walk9, walk12, trace2, mtrace2 and mtrace3.

| the walk | image1 | the six earlier runs |
|---|---|---|
| flips | 3,249 in 60.4 s (53.8 fps) | 3,249-3,252 in 54.2-54.3 s (59.9 fps) |
| flips held 2+ vblanks | 65 | 3-5 |
| the GPU's time per frame, median | 2.22 ms | 2.18-2.28 ms |

The holds come once a second: in CSV 100-160 s, 59 holds of 4+ vblanks (5-9 each), 58 gaps of
0.965-1.054 s (by `cpu_submit_ns`). This is consistent with the SDK pad's rescan without a
controller (`sdk/src/pad.c:406-411` `drain`, `RESCAN_US` 1 s at `:236`; with the pad script
injecting, `scePadReadState` still reaches `drain`; [churn-and-lock.md](churn-and-lock.md), "With the controller attached", and `../title-e-load-stalls.md`): the period matches and the GPU's time is unchanged; the
holds were not timed against the scans (no per-call timing in this run). The run is compared
here only to show that effect, not used as a baseline. The fix (the rescan off the title's
thread) is the SDK's, owned by the main track, which has it in its queue.

Not judged: a run of this image with the controller attached; whether the other differences of
this run (a different binary and image, the launcher running, the first run after the boot) add
to the holds; the author's manual drops of 2026-12-07 (10-25 fps), which ran an `ariel-run` of
2026-12-02 without the fixes of [churn-and-lock.md](churn-and-lock.md) (the binary's date on the board before the update), with no
log kept.

## The clear of reused pages after the memory lock's unlock (2026-12-07, runs clear1, clear2)

How the console does it: the allocation is a kernel call whose result the title sees at its
return; no source read here says whether the console's kernel clears reused pages, or under which
lock (the clear itself follows one emulator, the `pool_zero_reused` comment). What Ariel lacked:
nothing the title sees; the clear's place relative to `g_mem` is not observable at the return.
Decision (section 2.5 of `docs/SESSION-CONTROL.md`): the memsets of an allocation's reused pages
in a pool BO move after the unlock and before the return (`kernel_direct.c` `clear_after`); an
overlay's are made under the lock as before. Test `test_kmem` 10l and control `test_kmem_m28`;
`make -k -C system check` exit 0.

Board, the walk route with no controller connected (so every run has the pad's rescan, the section before):
one more run on the image's `ariel-run` (image2, with image1 the "before") and two with
the 2026-12-07 commit (clear1, clear2), the same image, one after the other:

| | image1, image2 (before) | clear1, clear2 (after) |
|---|---|---|
| `[memory]` seconds with 2,000+ allocations: lock wait, mean | 277-309 ms/s | 100-105 ms/s |
| the same seconds: `g_mem` held, mean | 400-418 ms/s | 311-332 ms/s |
| clear under the lock / after it, mean | 133-142 / 0 ms/s | 1-2 / 158-165 ms/s |
| an allocation's wait for `g_mem` (run-end table) | 62.0-67.9 us | 16.6-21.8 us |
| a map's wait | 4.9-5.1 us | 1.5-1.9 us |
| the walk: flips, held 2+ | 3,249 in 60.3-60.4 s, 62-65 | 3,249 in 60.4-60.5 s, 60-61 |
| 40 s from the world's press: flips, vblanks lost | 2,001-2,025, 375-399 | 2,006-2,010, 389-394 |

The lock's wait falls by about two thirds and its hold by about a fifth (the rest of the hold is
the host's calls). The pictures do not change within the runs' spread: here the pad's rescan holds
a frame every second, and the main thread waited on this lock about 11 % of its long frames
(run trace2). All runs exit 0, one not-supported line as before, no new kernel log line (stack-
depth notes only, as in image1). Not judged: the main thread's own wait after the change (no kernel trace of
these runs); runs with a controller attached.

The review of the 2026-12-07 commit found a race: a display buffer's move to VRAM (`ariel_direct_to_vram`)
copies under the lock the 64 KiB chunks its range touches, so a neighbouring block's reused
bytes, not yet cleared, could be copied into the VRAM overlay and the clear then land on the
abandoned pool pages. Fixed in the next commit: only the block's whole 64 KiB chunks are cleared
after the unlock; its partial edge chunks are cleared under the lock as before (`test_kmem` 10l's
move during a pending clear, control `test_kmem_m29`: 48 KiB of stale bytes without the fix). The
runs above ran the 2026-12-07 commit, before that change; the edge chunks' share of the clear was not measured.
Not rerun after the fix (2026-12-07): title E on the board (the image on the board is main's, without
either commit, until the next batch), and titles D and F (neither run reaches a reused block's clear
any differently at the call's return; the change moves only when, relative to the lock, the pages
are zeroed). The second review passed the fix; the board measurement waits for the next image.

**The author's run with a controller (2026-12-07, `ariel hot` of main of 2026-12-07 12:10, which holds
the 2026-12-07 11:11 commit).** The author played title E's walk by hand with a controller connected before the title
started (the first such run since image1): 89.7 s, exit 0 (Home), no `[trap]` line, one
not-supported line as before (the trophy statistics). Frame pacing of the last 960 flips: 60.0 fps,
screen time p50 16.67 ms, p99 16.68, 1 % low 54.0 fps, 957 flips held one vblank. By 5 s window
(`sessionlog.py`): 15.2 (loading), 57.0, 60.0, 46.6, 45.0, then 59.6-60.0 to the end (53.2 in the
last window, the exit). The two low windows (15-25 s) are the streaming bursts: the lock's wait
up to 370 and 176 ms a second, held up to 328 and 490 ms. 28 of 81 seconds have a lock wait above
100 ms. The author's judgement: far better than their earlier test, nearly a steady 60 fps. Not
judged: the same walk without a controller on the same code (the pad's rescan), the main thread's
own wait (no kernel trace).

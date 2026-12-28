# TODO: Part III: title G, its track closed

Part of the TODO index: [`TODO.md`](../TODO.md). Title G is the author's own dump of a ray-traced
title (which game it is: `private/` only). Its track: `docs/WORKFLOW/parallel-tracks.md`,
"Parallel tracks".

## The track (opened 2026-12-16, closed 2026-12-28)

- Opened 2026-12-16 on `title-g`, paused by the author the same day; **closed by the
  author on 2026-12-28. None of its library code landed**, and nothing of the branch is to be merged
  or cherry-picked.
- The branch `title-g` is kept as a record only. It holds: the import coverage
  (61 functions with nothing behind them in 9 libraries; classes A 30, B 11, D 20); the finding
  that its 440 shader programs hold zero hardware BVH instructions (its ray tracing is ordinary
  shader code); `tools/shader_bvh_scan.py`; its TODO part; and libkernel code for 4 NIDs.
  Title I took the scan tool and the findings (`TODO/part3-title-i.md`), not the code.
- Why the libkernel code is not landed: it was written into `system/libs/pthread_sync.c` and
  `pthread_thread.c` before the clean-room rewrite (`research/clean-room/README.md`, finished
  2026-12-22) replaced those files, and its spec cites AnyPS5 (GPL) for a value. Landing it would
  bring back pre-clean-room text.
- Its claims row (libkernel, the 4 NIDs) said "landed"; corrected 2026-12-28 to an
  empty commit and a note that it never landed on `main` (`private/coverage/claims.tsv`).

## Open on `main`

- [ ] libkernel `scePthreadAttrSetguardsize` (`El+cQ20DynU`) and `scePthreadRwlockattrSettype` (`h-OifiouBd8`): not
      implemented, a title that calls one stops by name. By the clean-room method (`research/clean-room/README.md`)
      when a title needs them. The attribute's Init and Destroy, which title I calls, were written that way on
      2026-12-28 (`research/clean-room/title-i-rwlockattr.md`).

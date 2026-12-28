# TODO: Part III: title G, its track closed with nothing landed

Part of the TODO index: [`TODO.md`](../TODO.md). Title G is the author's own dump of a ray-traced
title (which game it is: `private/` only). Its track: `docs/WORKFLOW/parallel-tracks.md`,
"Parallel tracks".

## The track (opened 2026-12-16, closed 2026-12-28)

- Opened 2026-12-16 (`73398d98` on `title-g`), paused by the author the same day; **closed by the
  author on 2026-12-28. Nothing of `title-g` landed on `main`**, and nothing of it is to be merged
  or cherry-picked.
- The branch `title-g` (tip `6d49957e`) is kept as a record only. It holds: the import coverage
  (61 functions with nothing behind them in 9 libraries; classes A 30, B 11, D 20); the finding
  that its 440 shader programs hold zero hardware BVH instructions (its ray tracing is ordinary
  shader code); `tools/shader_bvh_scan.py`; its TODO part; and libkernel code for 4 NIDs
  (`8bf42d16`).
- Why the libkernel code is not landed: it was written into `system/libs/pthread_sync.c` and
  `pthread_thread.c` before the clean-room rewrite (`research/clean-room/README.md`, finished
  2026-12-22) replaced those files, and its spec cites AnyPS5 (GPL) for a value. Landing it would
  bring back pre-clean-room text.
- Its claims row (libkernel, the 4 NIDs, `8bf42d16`) said "landed"; corrected 2026-12-28 to an
  empty commit and a note that it never landed on `main` (`private/coverage/claims.tsv`).

## Open on `main`

- [ ] libkernel `scePthreadAttrSetguardsize` (`El+cQ20DynU`) and the rwlock attribute
      `scePthreadRwlockattrInit` / `Destroy` / `Settype` (`yOfGg-I1ZII`, `i2ifZ3fS2fo`,
      `h-OifiouBd8`): not implemented on `main`. To be done by the clean-room method
      (`research/clean-room/README.md`) when a title needs them; title I may (its libkernel
      claim covers `scePthreadAttrSetstack` "and the other missing", `TODO/part3-title-i.md`).

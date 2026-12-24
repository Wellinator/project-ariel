# Title E's frame drops in the world: what moves with them

Why title E loses pictures after its world loads and while the player walks, measured on the board
(headless runs of a pad route, the perf CSV, Ariel's `[memory]` lines, kernel traces and stack
samples of the main thread), and what Ariel changed for it. The parts:

- [churn-and-lock.md](title-e-movement-drops/churn-and-lock.md): the drops go with the title's
  direct memory churn; the submission's address checks waited on the memory lock (fixed with a
  table lock of their own); the per-call count off; the rwlock's reader path (runs walk1-walk11).
- [main-thread.md](title-e-movement-drops/main-thread.md): the title's own frame cap; what the
  main thread does in the long frames (about 60 % the title's own code) and what it waits for
  (Ariel's memory lock `g_mem`, 11 %; page faults 3 %); the next steps (runs trace1, mtrace1-3,
  trace2).
- [board-image-and-clear.md](title-e-movement-drops/board-image-and-clear.md): the board's image
  of 2026-12-07 without a controller (the pad's rescan, a hold every second), and the clear of
  reused pages moved after the memory lock's unlock (runs image1, image2, clear1, clear2).

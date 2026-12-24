# Course review of 2026-11-12: the decisions and the queue, in order

[Back to the index](../REVIEW-2026-11-12.md). Sections cited as "above" here: R1..R8 in [findings](findings.md), "C1, done" to "C3, done" in [audits-c1-c3](audits-c1-c3.md), "C4, done" to "C6, done" in [audits-c4-c6](audits-c4-c6.md).

## To decide (the author)

1. R1: design the graphics-ring fallback for the compute queues now (recommended: yes, as an
   amendment ready to implement), and `run-c` judged by compared output.
2. R2: the image's first boot gets board time equal to the Part III screen round (recommended:
   yes; the console claim is not testable without it).
3. R6: the register-default tables kept as data with their provenance in the file header
   (recommended), or regenerated.
4. The order of the sessions below.

**Decided 2026-11-12** (session 75): the author chose the recommended option of all four (yes,
yes, kept as data with the provenance stated, the order below); `docs/DECISIONS.md` row of that
date.

## The queue, in order

1. **Done 2026-11-12.** Docs (R4): `TODO.md` "Now" and marks, `README.md`, `docs/ROADMAP.md`, `docs/HISTORY.md`
   collapse, the proposal status lines, the DECISIONS paragraph and rows, the WORKFLOW table rows,
   the language items. One session; no code.
2. **Done 2026-11-13** (approved 2026-11-12, session 76, "Prossiga"; amendment 1 built,
   the probe run with the author in session 90, the decision in session 91: 1B stays, the
   fallback removed). R1: the graphics-ring fallback amendment to `sdk/PROPOSAL-compute-queue/amendment-1.md`
   (a proposal step, rule 4), and the compared-output criterion written into
   `tests/plans/system-cq.tests`.
3. **Done 2026-11-13** (session 81). R7 + C1 (one session: the hotplug worker and its timing
   test); the results under R7 and "C1, done" above.
4. C2, C3, C4, C5, C6, one per session, each closing with fixes and a control. **C2 done
   2026-11-13** (session 82; "C2, done" above). **C3 done 2026-11-13** (session 83; "C3, done"
   above). **C4 done 2026-11-13** (session 84; "C4, done" above). **C5 done 2026-11-13**
   (session 85; "C5, done" above). **C6 done 2026-11-13** (session 86; "C6, done" above).
5. When the board is back (the author announces it): R3's headless runs in bisection order
   (**done 2026-11-13**, `20261113-133444-system`), then `run-c` (**done 2026-11-13**, with
   the probe) and `run-b-away` with the author, then the image's first boot (R2), then the
   screen round kept from session 46.
6. Only then: offline item F7 (the FPS counter under the launcher) and the real-network batch.

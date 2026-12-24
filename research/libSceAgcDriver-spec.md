# libSceAgcDriver specification (Part III step 5, 2026-11-07)

What Ariel's own libSceAgcDriver (`system/libs/agc_driver.c`, `agc_submit.c`, `agc_submit_gpu.c`;
`sdk/PROPOSAL-agc-runtime.md` options 2A, submission, and 3A, GPU events) does for each function a
PS5 title imports: the signature, what the console does, the sources and their evidence level, the
tests and the board runs. Split by subject on 2026-11-30 (`docs/DOC-RULES.md`); the text is the
original, in order. The sources and their ranks are at the head of the first part.

- [events-and-rings](libSceAgcDriver-spec/events-and-rings.md): The scope and sources, `sceAgcDriverAddEqEvent` / `DeleteEqEvent`, `GetEqContextId` / `GetEqEventType`, `SetTFRing`, `SetHsOffchipParam`.
- [submit-dcb](libSceAgcDriver-spec/submit-dcb.md): `sceAgcDriverSubmitDcb`: the walk, the submission, the rendering wait, the trace, jumps, the tests, the title's buffer as an IB.
- [end-of-submission](libSceAgcDriver-spec/end-of-submission.md): The end-of-submission event (title E, 2026-11-30): queue 0's event after each graphics DCB, a title's pending context kept, the open items.
- [batch-3-and-lot-4](libSceAgcDriver-spec/batch-3-and-lot-4.md): Batch 3 for title H (`GetTFRing`, the rendering-wait packet), lot 4 (title A and C's job manager): `SubmitAcb` / `SubmitMultiAcbs`, "A wait across queues", "The same wait, answered", `SubmitMultiDcbs`, the debug side, the workload streams.
- [registry-and-flat-slot](libSceAgcDriver-spec/registry-and-flat-slot.md): The rest of the resource registry (title D, 2026-11-23), the flat slot of a title's pixel shader (2026-11-15).
- [on-the-board](libSceAgcDriver-spec/on-the-board.md): On the board: the run identifiers.

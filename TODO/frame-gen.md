# TODO: the frame generation track

Part of [TODO](../TODO.md). Track `track/frame-gen`, opened 2026-12-29 (the author: open a track to investigate what is
needed to implement frame generation). Folder `D:\BC-250\Project Ariel-frame-gen`.

**The goal of this stage is an answer, not code**: what frame generation (showing pictures made by the system between a
title's own) needs on this board, whether it is worth doing, and in which form. Nothing is implemented in the product before
the author approves the proposal. Not in any version's scope.

- [ ] **S1, what the PS5 does**: whether the console's system or its libraries generate frames, with sources and evidence
      levels (`docs/PS5-ALIGNMENT.md`). If only titles do it, a system feature is a deviation the user asks for, as the
      frame-rate cap is (`sdk/PROPOSAL-frame-rate-cap.md`).
- [ ] **S2, the methods and their inputs**: from finished pictures only, or with the title's motion vectors and depth; for
      each, the inputs, passes, memory, shader features and licence, read from the source at a pinned commit. A source whose
      licence does not fit MIT gives facts only.
- [ ] **S3, what Ariel can see of a title**: the finished picture, its format and tiling, at the flip; where motion vectors
      and depth could come from, and in which titles. Title D imports `libScePsml_mfsr2` (9 names, `TODO/part3-title-d.md`):
      what it is handed is to be read, not assumed.
- [ ] **S4, where it goes in the flip path**: holding a picture back, the generated flip between two real ones, what the
      title reads (flip status, events, vblank counts) kept as today (statement G1 of `docs/SESSION-CONTROL.md`); with the
      frame-rate cap, the HUD's counters, the Home menu's hold and the overlay plane.
- [ ] **S5, the cost, measured**: the GPU time left per frame in the titles that would use it, the time of a trial pass on
      the board, the added delay from pad to screen, the memory. With the noise, not estimates.
- [ ] **S6, the proposal**: `sdk/PROPOSAL-frame-gen.md` (facts with sources, options, recommendation, "To decide"), with "do
      not do it" among the options; reviewed, then to the author.

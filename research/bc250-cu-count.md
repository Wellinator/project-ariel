# The compute-unit count on the BC-250 (power track S11)

Raising the BC-250's active CUs above the fused 24 (to 36, the PS5's count, and 40): the
registers and SMU messages that decide which WGPs are active, what amdgpu and Ariel derive from the
count, the approved proposal (a kernel patch sets the WGP masks before `get_cu_info()`, patch 0005)
and its board results. Status: **approved 2026-12-11** (1A, 2A, 3A, 4A, 5 yes, 6 yes; the board
test starts at 36, 40 after; the default stays 24 until 36 is validated); the author's words and
the full status line are in the proposal part (`TODO/power.md` S11, `docs/DECISIONS.md` 2026-12-11).

- [facts.md](bc250-cu-count/facts.md): the sources, then sections 1-5: the WGP registers and the
  SMU's WGP messages (1, 1a), what amdgpu reads at init and sizes from the count (2), what Ariel
  and its Mesa paths assume (3), the BC250 Control Center and other community projects (4), risks
  and the per-WGP health test's design (5).
- [proposal.md](bc250-cu-count/proposal.md): the approval status, what is closest to the PS5, the
  options (where, the count, a bad WGP, the in-play switch), the board test plan, "To decide" and
  the open questions O1-O10.
- [board-results.md](bc250-cu-count/board-results.md): the board test results: step 1's register
  reads, step 2's boots at 36 CUs (the `WGP_ID` 8 / 9 numbering, health), the sustained load at 36,
  the masks that hung the SMU under patch 0005 v3, v4 on the board, the launcher's NGG refusal and
  title F at 36 CUs.
- [`research/bc250-cu-count-control.md`](bc250-cu-count-control.md): who chooses the count, the
  board-wide WGP map and the contract for the UI track.

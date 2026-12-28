# TODO: the package track (installing PKG / FPKG)

Part of [TODO](../TODO.md). Track `pkg`, decided 2026-12-15 (the author), **opened 2026-12-28**
(`D:\BC-250\Project Ariel-pkg`, branch `track/pkg`). The proposal: `sdk/PROPOSAL-pkg-install.md`
(points 1, 4, 5, 7 decided; 2, 3, 6, 8 waiting for the author). The plan, the facts observed on title P's package and each task's "done when":
`research/pkg-install.md`. Running a PS4 title is a later stage, outside this track (same file,
section 5).

- [x] **Analysis and plan** (2026-12-15): title P's PS4 package read (header, 28 entries,
      metadata in clear, PFS image encrypted); plan P0-P7 written (`research/pkg-install.md`).
- [x] **P0** (2026-12-28): open the track (worktree `D:\BC-250\Project Ariel-pkg`, branch `track/pkg`, hand-off
      `next_prompt-pkg.md`, a row in `docs/WORKFLOW/parallel-tracks.md` "Parallel tracks").
- [~] **P1**: research the package and PFS formats with cited sources and their licences (PS4,
      then PS5). The part P2 uses: 2026-12-28. Open: FPKG key entries, PFS inodes, PFSC.
- [x] **P2** (2026-12-28, reviewed at `b863d3f`): the package reader on the PC, `tools/pkg/pkgread.py`, with its test and controls.
- [ ] **P3**: the image's decryption for packages not bound to console keys.
- [ ] **P4**: the PFS file system, walk and extract.
- [~] **P5**: `sdk/PROPOSAL-pkg-install.md`, to the author: proposed 2026-12-28, before P1 to P4;
      points 1, 4, 5, 7 decided, 2, 3, 6, 8 open.
- [ ] **P6**: install on the board (a PS5 homebrew package first, then title P, listed as
      "cannot run yet").
- [ ] **P7** (later): mount the image in place, the PS5's model.
- [ ] **Later stage, not this track**: running PS4 titles (gfx1013 backwards compatibility modes
      to research; `research/pkg-install.md` section 5).

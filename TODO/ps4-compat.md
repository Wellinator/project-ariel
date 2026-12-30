# TODO: the PS4 compatibility track (title P)

Part of [TODO](../TODO.md). Track `track/ps4-compat`, opened 2026-12-29 (the author: open a track to analyse title P, so that
backwards compatibility can start). Folder `D:\BC-250\Project Ariel-ps4-compat`. Title P is a PS4 open-world title, the author's own
package (which one it is: `private/` only). Until now running a PS4 title was a later stage (`docs/DECISIONS.md`, 2026-12-15).

**The goal of this stage is an analysis and a proposal, not product code**: what title P needs to run on this board, which way is the
PS5's, and whether that way exists on gfx1013. Nothing is implemented in the product before the author approves the proposal. Not in
any version's scope. Installing and mounting a package is the package track's (`TODO/pkg.md`), not this one's.

## What is known (2026-12-29)

- **No PS4 title ever ran on Ariel.** The "PS4 magic" in the loader's logs is a dump tool's, on PS5 titles (`research/A-report.md`).
- **The three obstacles**, as analysed on 2026-12-15 (`research/pkg-install.md` section 5): the executable (a real PS4 one never went
  through the loader), the libraries (PS4 graphics is `libSceGnmDriver`, not `libSceAgc`; the rest is not measured) and the GPU (GCN
  shaders and command buffers; the instruction encoding of RDNA differs).
- **The PS5's way** is backwards compatibility modes in its GPU (Mark Cerny, "The Road to PS5", 2020). Whether gfx1013 has them, and how
  they are enabled, is stated by no source the project knows.
- **The package can be read**: the package track's reader opens it with the default passcode, and read the base package whole on the PC
  (`track/pkg`: `tools/pkg/README.md`, not on `main` yet). The base package and its update are now only on the board's USB drive.

## Steps

- [ ] **C1, the executable**: title P's `eboot.bin` and modules (base, then update) taken out of the package into `private/`, nothing
      else of it; its SELF and dynamic tables read against what `system/`'s loader accepts: each difference with its source.
- [ ] **C2, the libraries**: the import coverage (`tools/coverage.py`) of title P: what Ariel has, what is missing, by library; for the
      names both consoles have, where the PS4's behaviour or structures differ, with sources. A name in common is not a proof.
- [ ] **C3, the GPU's modes, on paper**: what Mesa, the kernel, LLVM, AMD's register headers and public material say of GCN
      compatibility on gfx10.1 and gfx1013: the shader encoding, the registers, the packets, the tiling. Each claim with its source, or
      "no source". If something can be observed, a board test is written with its risk; none is run without the author's ok on that risk.
- [ ] **C4, what title P asks of the GPU**: the `libSceGnmDriver` calls it imports, how it submits and flips, where its shaders are and
      which stages and instructions they use. Counts and conclusions only; the shaders stay in `private/`.
- [ ] **C5, the board's answer**: C3's tests, one at a time, each with a control. A mode not found is recorded as "not found by these
      tests", not as absent.
- [ ] **C6, the proposal**: `sdk/PROPOSAL-ps4-compat.md` (facts with sources, options, recommendation, "To decide"): the hardware modes
      if C5 finds them; translating the shaders and state to RDNA, with its size and its distance from the PS5's model; and "do not do
      it now". Reviewed, then to the author.

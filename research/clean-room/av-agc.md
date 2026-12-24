# libSceAgc shader helpers and three packet writers: the behaviour a title sees (clean-room specification)

Status: written 2026-12-21 on `main`, step 1 of the clean-room rewrite (`research/clean-room/README.md`)
of parts of `system/libs/agc_shader.c` and `system/libs/agc_cb.c` (libSceAgc). The read-only audit
of 2026-12-08 rates the shader-fusion pair and `sceAgcLinkShaders` H, the `_0100` interpolant
mapping M, a diagnostic branch of the GS oversubscription and the program-register table L
(`agc_shader.c`), the WAIT_REG_MEM writer H and the COPY_DATA writer M, the DMA_DATA writer L
(`agc_cb.c`), plus four copied test-vector sets in `system/test_agc_shader.c`. This file is the
whole input of the implementer of step 2. It holds facts only: the title-visible interface,
observed behaviour with its source and rank, Ariel's internal contract, the requirements in the
tests. Nothing here describes how another implementation is built.

Split by subject on 2026-12-22 (`docs/DOC-RULES.md`); "this file" in the parts means the whole
specification. A section number cited elsewhere is found here:

- [rules-and-cut](av-agc/rules-and-cut.md): sections 0 to 2: what the implementer reads and does not
  read, the evidence ranks, what the cut removes, the calling convention, the shader header, the shader
  types, the error codes.
- [shader-functions](av-agc/shader-functions.md): sections 3.1 to 3.5: the program register of each
  type, the oversubscription's waves, the interpolant mappings, `sceAgcLinkShaders`, the fusion pair.
  Sections 3.2 and 3.3 are amended by [agc-shader-facts](agc-shader-facts.md).
- [packet-writers](av-agc/packet-writers.md): sections 3.6 to 3.8: WAIT_REG_MEM, DMA_DATA, COPY_DATA.
- [decisions](av-agc/decisions.md): section 4 (N1 to N12: what had no source but one emulator) and
  section 7 (to decide, "Decided 2026-12-21", "Decided 2026-12-22").
- [contract-and-tests](av-agc/contract-and-tests.md): sections 5 and 6: the bound symbols, the exported
  helpers, what kept code reads back, which tests stand and which were rewritten.

# S7+S8 amendment 4: the display-topology line (2026-12-01, after run 6)

Part of `research/bc250-power-characterization.md` (section 6, the kernel log). Written AFTER the
data it applies to (run 6), which amendments 1-3 did not do: it is a rule on the kernel log only,
it changes no number of any point, and the author confirmed the cause before it was written.

## What was seen

Run 6 (`captures/20261201-100844-perf-char`, deployed the 2026-11-30 commit, normal boot, run by the author in
their own window): every case exit 0; both visual questions answered "yes" (the launcher's home
screen untouched, no blank, no frozen picture). `r6-set-2000`'s kernel log held its 9
`amdgpu: Unsupported clock type` lines and one more, about 3 s after `launcher-1000` ended:

    [  366.130924] [drm] Failed to add display topology, DTM TA is not initialized.

Section 6 counts it, so `char_judge.py` made it a STOP.

## Its source and cause

- `drivers/gpu/drm/amd/display/modules/hdcp/hdcp_psp.c` lines 131 and 178 (`linux-6.18.62`, the
  volume `ariel-os-build`): `add_display_to_topology_v2/v3()` print it with `DRM_INFO` when the PSP's
  DTM trusted application is not loaded, and mark the display inactive for HDCP.
- They run from `mod_hdcp_add_display()` (`hdcp.c:320`, `:363`), which amdgpu's display manager calls
  when a display path is (re)added: a monitor hotplug, wake or input switch.
- The author switched the shared monitor at that moment (asked 2026-12-01, answered "yes"). The
  line names HDCP's bookkeeping of the display, not the GPU's rings, the SMU or a register access.

## The rule

- A kernel log line of exactly the form `[<time>] [drm] Failed to add display topology, DTM TA is
  not initialized.` is set aside from section 6's count and listed as a note
  (`char_judge.py` `DTM_TOPOLOGY`, `kernel_log()`), like amendment 2's stack-depth line.
- Any other line keeps section 6's rule; a look-alike (another tail) stays a STOP.
  `char_judge_selftest.py` holds both (242 checks).

## Effect

Run 6 is judged with this rule: its two launcher windows are ok, and V3 is judged by `char_fit.py`
as written in amendments 1-3. Nothing else changes. Run 5 (title D's menu, V2) is postponed by the
author (2026-11-30): it waits for title D's track to close its graphics x compute hang fix, a fresh
`ariel-run` build, and a board-side path to the title that keeps the title's ID out of the
repository. Until then V2 is "not judged".

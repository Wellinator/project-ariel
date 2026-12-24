# The CU count: who chooses, and the contract for the UI track (power track S11)

Status: **the author's direction, 2026-12-12**. Two messages in chat:
- "caso o usuário tenha CUs defeituosa ele precisa decidir quais devem ser ligadas/desligadas"
- "Por enquanto o título escolhe apenas quantidade, mas isso será atualizado futuramente para
  sobrescrever a config global com diagrama"

The mechanism and its board results are in `research/bc250-cu-count.md`. This file is the control
design and the contract the UI track draws on. It carries no layout; the drawing is the UI track's.

## Why the user chooses the WGPs

- The health test (`tests/compute/wgp_health*`) proves a WGP computes correctly for 1.4 s at a
  fixed clock. It does not sample images, does not heat the board, and does not run a title. A
  WGP can pass it and still fail warm, under a title, or rarely. The user is the one who sees that.
- Boards differ. The community's survey finds contiguous and scattered factory harvest maps, and
  defects the map does not predict (`research/bc250-cu-count/facts.md` section 4).
- The hardware switches whole WGPs only: one WGP = 2 CUs (K `gfx_v10_0.c:10104-10120`). A bad CU
  costs its WGP.

## The model

1. **The board's WGP map (global, the user's).** 4 rows (SE0.SA0, SE0.SA1, SE1.SA0, SE1.SA1) x 5
   WGPs (positions 0-4 = the bits of the row's mask = `cu_bitmap` CU bits 2w, 2w+1). For each WGP:
   - `on` / `off`: the user's choice.
   - `factory`: on in the fused value (stock `CC_GC_SHADER_ARRAY_CONFIG` 0xfff80000 = positions 0-2
     on this board; read per board at the first init, patch 0005's fused record).
   - `health`: untested / passed / failed, with the clocks of the last run.

   Default: the factory map (24 CUs). Factory WGPs may be switched off.
2. **Rules on the map** (enforced by this track's code, shown by the UI):
   - At least one WGP per SA. Patch 0005 refuses an empty row, which is untested.
   - **SE imbalance: a warning, not a block.** The two SEs' CU totals differ, and the community
     measured that throughput follows the weaker SE (CC `cu_balance.py`, its docstring).
   - **A WGP that failed the health test is shown failed.** Switching it on needs an explicit
     confirmation.
   - **A changed map is pending until validated.** It applies at the next boot, then the health
     test runs on it at 1000 and 2000 MHz. Pass marks it validated; fail restores the previous
     validated map and marks the failing WGPs. A board that does not come up with the new map is
     restored the same way (the mechanism is open, below).
3. **Per title: a count only (for now).** The title's advanced options offer the factory count
   (default), 36 (the PS5's), and "all of the map". Only counts the validated map can supply are
   offered. The system picks which of the map's WGPs to use: equal SE totals where the map allows,
   positions in ascending order. **Later** (the author's word): a per-title diagram that overrides
   the global map for that title.
4. **The diagram.** One grid, four rows of five cells, with the states above. Editable in the
   board's advanced settings; read-only where a title's count is chosen (it shows which WGPs that
   count uses). The positions are the mask bits, not the die's floor plan. The board reports the
   enabled WGPs at positions 3 / 4 as HW_ID1 ids 8 / 9 (`research/bc250-cu-count/board-results.md`, "Step 2, 36 CUs
   active"), and where they sit on the die is not known. The UI should not draw a die picture.

## Where the state lives

- **The board's map:** `system_data/priv/arielos/wgp-map`, a system file, not a title's
  (`sdk/PROPOSAL-cu-map-boot.md`, amendment 1, approved 2026-12-14): 32 bytes in
  `system/libs/wgp_var.h`'s layout, the validated map, a pending map, a one-shot count, their
  states, the boot counter, the flags and the board id (the hardware's: the CRC-32 of DMI
  `product_uuid`, else `board_serial`, else `eth0`'s MAC). The bring-up's `wgp-boot` reads it
  before `modprobe amdgpu` and writes it (durably) only when the decision needs it; a file of
  another board is not applied. `ARIEL/wgp-fused` on the ESP boots the fused map without reading
  it. The boot's outcome is `/run/ariel/wgp-source` (`os/README/boot-system.md`, "amdgpu loaded by
  the bring-up").
- **The health results:** `system_data/priv/arielos/wgp-health`, the per-WGP results (untested /
  passed / failed); this file's former name for them was `wgp-map`. Its format (52 bytes, layout v1,
  with the factory map recorded on a fused boot and the outcome of the last pending map) is in
  `system/libs/wgp_map.h`; the bring-up's `wgp-check` writes it (`sdk/PROPOSAL-cu-map-boot.md`,
  "Step 3 as built").
- **A title's count:** the per-title options file of S12, `system_data/priv/mms/ariel-title-options`
  (`sdk/PROPOSAL-frame-rate-cap.md` 2A). One file per titleId for every advanced option.

## The contract for the UI track (no layout)

- **State to draw:** the 4 x 5 map with `on` / `off`, `factory`, `health` (untested / passed /
  failed), the map's status (validated / pending validation / restored after a failure), the CU
  total per SE and in all, and the imbalance warning.
- **Input:** toggle one WGP; confirm when switching on a failed one; apply, which marks the map
  pending and says it takes effect at the next start; restore factory.
- **The rules** (what may be toggled, the warning, the pending / validated states, the title's
  offered counts) are this track's. They are written as a header plus a test on `main`, as for S12's
  `home_menu.h`, and the UI track's drawing reads them. A shared rules file is edited only after
  agreeing it with the UI track (`docs/WORKFLOW/parallel-tracks.md`, "Parallel tracks", claims).
- **The words to show:** "A WGP is two compute units; the hardware switches them in pairs." "More
  compute units draw more power and heat; under the same power budget the clock may run lower."
  "A changed map is checked at the next start."

### Version 1: what the UI track builds now (2026-12-15)

The author, 2026-12-15: the per-title count goes to version 2; version 1 is the board's map in the
advanced settings (`docs/DECISIONS.md`). The rules, the state and the writes are in
`system/libs/wgp_map.h` (header only; host test `system/test_wgp_map.c`, `make -C system
check-wgp-map`). The launcher includes it; the UI track draws and wires input, and changes nothing in
the header without agreeing it with the power track.

- **Read:** `wgpm_cfg_default(&c)`, then `wgpm_load(&c, &s)` when the screen opens and after every
  action. `struct wgpm_state` gives:
  - `s.wgp[sa][w]` (4 x 5): `on` in the map shown, `factory`, `health` (untested / passed / failed);
  - `s.status`: factory / validated / pending validation / restored after a failure / not applied
    (`wgpm_status_name`);
  - `s.now` and `s.next` with `s.next_differs`: after apply, cancel or restore the map running now is
    not the one of the next start; show "applies at the next start" (`WGPM_TEXT_CHECKED`);
  - `s.cu_se[2]`, `s.cu_total`, `s.imbalance` (a warning, not a block), valid only when
    `s.totals_known`; when it is 0 (the factory map not yet recorded) show the totals as unknown,
    never "0 CUs";
  - `s.overridden`: this boot did not use the file (the command line's mask or `ARIEL/wgp-fused` on
    the ESP); say so, applying still writes the file.
- **Edit (no write):** start from `s.shown`; `wgpm_toggle(edit, sa, w, edit)` refuses a toggle that
  empties an SA (`WGPM_E_EMPTY_SA`); `wgpm_needs_confirm(&s, edit, sa, w)` says a WGP that failed the
  health test needs the user's confirmation before it is switched on.
- **Write (each returns `enum wgpm_err`, `wgpm_err_name`, a reason in `why`):**
  `wgpm_can_apply(&s, edit)` then `wgpm_apply(&c, edit, why, n)` (the map becomes pending: checked
  at the next start, at 1000 and 2000 MHz, kept on a pass, dropped with one restart on a fail);
  `wgpm_cancel_pending(&c, why, n)`; `wgpm_restore_factory(&c, why, n)`. Nothing restarts the board:
  the user does, when they choose (a "restart now" button is the UI's to add).
- **Not in version 1:** a title's count, the one-shot entry, the per-title diagram.
- **Testing without the board:** `wgpm_cfg` points at any folder; `system/test_wgp_map.c` builds
  every state from files (`wgp-map`, `wgp-health`, `wgp-source`).

## Open (each settled by a step with the board)

- **How the map reaches the kernel at boot.** Decided: `sdk/PROPOSAL-cu-map-boot.md`, amendment 1
  (1C, approved 2026-12-14): amdgpu is a module, loaded by the bring-up with `ariel_wgp_mask`
  from the map file (above). Open on the board: cases V1-V4 of the amendment (24 CUs and the boot
  times with the module, 36 from the file, the rollback, a title's count by a restart).
- **Whether position 4 still reports HW_ID1 id 9 when position 3 is off: yes** (board, 2026-12-15,
  mask 0x17: position 4 as id 9 with its waves, position 3 none; `sdk/PROPOSAL-cu-map-boot.md`,
  "Board results of step 3"). Still open for a factory position switched off.
- Power and temperature at 36 / 40 under load (the 93 W budget), M-P refitted, and title F's
  measurement.

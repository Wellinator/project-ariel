# Board facts: observed hardware behaviour: the NGG vertex stage, the command processor, shader compilers, system

Part of [Board facts](../BOARD-FACTS.md), the index of what was measured and observed on the BC-250.

## Observed hardware behaviour (continued)

The NGG vertex stage

- An NGG passthrough vertex shader draws on this board: code in the ES slot, `RSRC` and user
  data in the GS registers, the shader's own primitive export, no LDS, with **64 vertices /
  primitives per subgroup and CU mode** (the values PS5 binaries carry, not RADV's 128 / WGP
  mode). The triangle is right in every judged pixel and its color image has the CRC of the
  legacy VS's image in both iterations; no kernel message (`20261105-133051-phase3`, `tri-draw`
  against `ngg-legacy-tri`).
- **The whole step 1-5 plan on the NGG path** (run `20261105-133125-phase3`, commit of 2026-11-05,
  started 13:31 by an earlier session and found on 2026-11-05 at 15:27): cases 1-89 of the 99 of
  that plan, **89/89**, no kernel message: the 74 cases on the default blobs (64 per subgroup, CU
  mode: depth, varyings, textures, the cube, the B8G8R8A8 target and the rotation's poses) and
  the 15 `ngg-legacy-*` / `ngg-radv-*` / `ngg-ps5v-*` cases. The run then waited at case 90
  (`ngg-ab-ctl-tri`, the `||` defect of the plan line) for 1 h 55 min until it was stopped; cases
  90-99 (the A/B cases and `ngg-repeat-cube`) did not run.
- The A/B by the logs' `[hash]` lines of that run: `tri-draw` = `ngg-legacy-tri` = `ngg-radv-tri`
  = `ngg-ps5v-tri` and `cube-draw` = `ngg-legacy-cube` = `ngg-radv-cube` = `ngg-ps5v-cube` (color
  and depth, both iterations): the PS5's 64 / CU mode, RADV's 128 / WGP mode, the PS5's other
  values and the legacy VS give the same images bit for bit. Read from the logs, not run as cases.
- **More than one subgroup** (run `20261105-163749-phase3`, commit of 2026-11-05, the whole plan of
  137 cases, 137/137, no kernel message): the 192-triangle mesh (`cube_test --grid 4`, three
  subgroups at 64, two at 128, both boundaries inside a face) is right in every judged pixel on
  the default blob (2.76 M judged pixels per iteration, pixels judged in each range of 64 draw
  triangles: 84 677 / 62 049 / 67 463 and 22 212 / 46 359 / 145 491), and its color and depth CRCs
  are equal on the default (64, CU mode), legacy, RADV-configuration (128, WGP mode) and PS5-value
  blobs, now as cases (`ngg-ab-*-cube-grid`, control seen). The control with one wrong index in
  the last subgroup is seen in 2 of 2 iterations. `ngg-repeat-cube`: 48 poses, all right.

Blending (probe with raw registers, `tests/graphics/blend_probe.c`, runs `20261105-150727-phase3-blendprobe`
cases 1-9 and `20261105-151918-phase3-blendprobe` cases 10-16; 16 cases, no hang, no kernel message)

- **`SX_MRT0_BLEND_OPT` is read and obeyed on this board**, although RB+ is not allowed on
  gfx1013 (`rbplus_allowed` false, `DB_SHADER_CONTROL.DUAL_QUAD_DISABLE` set). With the CB
  blending (`CB_BLEND0_CONTROL` ONE / ONE / ADD):
  - SX 0x06000600 (`OPT_COMB_BLEND_DISABLED`, what the SDK's default state writes, copied from
    RADV's "blending off"): the source overwrites the target, the image **bit for bit the one of
    blending off** (CRC 0x92e95be5 in both). The same with the straight-alpha equation: every
    inside pixel wrong;
  - SX 0x01010101 (a lie: "destination ignored"): the result is the source exactly;
  - SX 0x01100110 (a lie: "source ignored"): the result is the destination exactly (the target
    unchanged);
  - SX 0 (`OPT_COMB_NONE`: the kernel's clear state, what radeonsi leaves on this chip, where it
    never writes the register) and RADV's computed word give the **same image bit for bit**
    (CRC, R8G8B8A8 and B8G8R8A8), right in every judged pixel.
  So the SX word must never claim less than the CB does: a blend with the SX left at "disabled"
  silently does not blend. 0 is safe for every equation tried; RADV's word is too.
- **MIN / MAX apply the blend factors**: `COMB_MAX` with factors ZERO / ZERO gives 0 in every
  channel, not max(src, dst) (the "factors applied" model on 691 120 of 691 120 judged channel
  values, both backgrounds). Vulkan and D3D define MIN / MAX without factors; RADV gets that by
  forcing both factors to ONE (`radv_normalize_blend_factor()`).
- **Precision**: the straight-alpha blend of an FP16 source (1, 0, 0.5, 0.25) over two UNORM8
  backgrounds equals the double-precision reference rounded to nearest in every channel of every
  judged pixel (0 off by 1 LSB; results with fractions .25, .75, .875 in 255 units, so truncation
  would have shown). One source, two backgrounds: not a general precision claim.
- **Through the SDK's calls** (run `20261105-163749-phase3`, `tri_blend_test`, 27 cases, 27/27):
  straight alpha, premultiplied, additive (exact and saturating), the constant color, MIN / MAX,
  masks 0x7 / 0 / 0x5, R8G8B8A8 and B8G8R8A8, 2560x1080 and 1000x600. In all 67 histograms
  (got - expected per channel) every judged channel is **exactly** the model: 0 off by 1 LSB,
  also in the cases where the tolerance allowed 1 (the model: the blend in high precision,
  clamp, round to nearest). The five controls (blending off, factors swapped, SX at 0x06000600,
  the blend color missing, the mask not applied) each drew the image their planted state predicts.
- **An R8 texture as coverage** (the font atlas shape, run `20261105-180233-phase3`, `tex_test
  --blend`, 7/7): the alpha the CB blends with is the shader's FP16 export (b / 255 rounded toward
  zero by `v_cvt_pkrtz_f16_f32`), not b / 255: where the two round differently, R, G and A equal
  the FP16 model in every pixel. White text is bit-exact in every channel for every coverage
  value 0..255 over both backgrounds. With a source color of 0.75 (exact in FP16) the B channel
  is off the model by 1 LSB in 0.4 % (background B 0xC0, always -1) and 1.2 % (0x66, always +1)
  of the pixels; inside the tolerance. The product `0.75 * a` rounded to FP16 (to nearest or
  toward zero) does not predict these counts: **the CB's internal blend precision is not
  modelled** for a color whose product with the alpha needs more than 11 significant bits (open;
  the earlier single-source result above had an alpha of 0.25, a power of two).
- **Exact rounding ties** (the launcher's scene, run `20261105-211333-phase7`, `ui_test`): a
  source alpha of 0.5 over an even destination byte puts 255 x result exactly on k + 0.5
  (R = 127.5 + dst / 2). Of 473 361 such pixels per iteration, 358 828 came out **one lower**
  than rounding the tie up, the rest as rounding up; every off-by-one pixel of the scene is in R
  and below the model. So a tie is not rounded by a fixed rule here: the CB's internal precision
  decides it (the open item above). No pixel was off by more than 1.
- **SX at 0 changes no image without blending**: the whole plan on the default state with the
  eight `SX_MRTn_BLEND_OPT` at 0 gives the `[hash]` CRCs of the run with 0x06000600
  (`20261105-133125-phase3`) in all 33 cases that print them (`tools/hash_cmp.py`: 33 equal,
  0 different); the other cases pass per pixel.

HTILE (`sdk/PROPOSAL-htile.md`, runs `20261105-194604`, `-194935`, `-195126-phase3-htilediag`,
`20261105-195544-phase3-htile`)

- **`RELEASE_MEM FLUSH_AND_INV_DB_DATA_TS` with `INT_SEL` 0 and `CACHE_POLICY` 3** (the frame
  fence's form) **never wrote its data**. The `WAIT_REG_MEM` on it hung the GFX ring: a ring
  timeout, no VM fault, the ring reset recovered. After the timeout the dword still held the
  `WRITE_DATA` 0. Two other forms wrote and did not hang:
  - RADV's form, `INT_SEL` 3 (send data and write confirm) with `CACHE_POLICY` LRU;
  - `BOTTOM_OF_PIPE_TS` with `INT_SEL` 0, LRU.

  Not isolated which of the two fields matters. `ariel_cmd_wait_eop()` uses RADV's form, and
  `draw_ib_test` compares it with RADV's dword by dword. The frame fence
  (`CACHE_FLUSH_AND_INV_TS`, `INT_SEL` 0, policy 3) keeps working as before.
- **The DB reads the SDK's HTILE right in both modes**: TC (Z/S encoding, `ZRANGE_PRECISION` from
  the fast-clear value) and depth-only (Z encoding). Colors equal the no-HTILE simulation in every
  judged pixel. In TC mode the depth read through the texture is bit-exact (D32) or rounds to the
  stored word (D16) at 2560x1080 and 1000x600. The cube's color CRCs equal the no-HTILE run's.
- **The fast clear writes only the metadata**: after it, the raw surface still holds the frame's
  fill in 2 867 192 of 2 949 120 D32 elements (TC) and 2 872 600 (depth-only). The derived lower
  bound is 2 341 568: the untouched 8x8 tiles plus the block padding. After a full clear none hold
  it. With every fragment failing the test (fast clear 0.0, `LESS`), all 2 949 120 keep it and the
  texture read is 0.0.
- **Hi-Z rejects whole tiles from the HTILE alone.** With the HTILE rewritten to "cleared to 0.0"
  (Z range [0, 0]) while `DB_DEPTH_CLEAR` says 1.0, A and B (z 0.25 / 0.75, `LESS`) drew 0 of the
  586 554 pixels the per-pixel test would pass, in both modes.
- **The gfx1013 TC Z clear bug was not reproduced** by this probe: TC fast clear 0.0,
  `ZRANGE_PRECISION` inverted to 1, every fragment failing `LESS`; the texture read gave 0.0 in
  2 764 640 of 2 764 640 judged pixels. Mesa's trigger (fragments discarded in the shader, read by
  a copy) is not what this probe does. The SDK keeps Mesa's workaround.

Command processor

- **LOAD_CONTEXT_REG_INDEX in its offset_and_data form works on gfx1013** (2026-11-07,
  `20261107-213039-phase3`, `tests/graphics/tri_uv_test --load-pairs`): opcode `0x9F`, direct address,
  dword 3 = `0x80000000`, dword 4 = the number of `{offset, value}` pairs, offsets relative to the
  context space (AMD PAL's layout; mesa never emits this form). Two SPI_PS_INPUT_CNTL pairs
  loaded over a SET_CONTEXT_REG of other values: every pixel right, the control seen. It is the
  packet a PS5 title's `sceAgcDcbSetCxRegistersIndirect` writes (`research/libSceAgc-spec/packet-writers.md`).
- **So do LOAD_SH_REG_INDEX (`0x63`) and LOAD_UCONFIG_REG_INDEX (`0x64`)** in that form
  (`20261107-213931-phase3`, `20261107-214309-phase3`): six VS argument SGPRs over a SET_SH_REG of
  other values, and VGT_PRIMITIVE_TYPE = triangle list over a point list written with
  SET_UCONFIG_REG_INDEX index 1; every pixel right, the controls seen. The uconfig load carries no
  index, where RADV writes VGT_PRIMITIVE_TYPE only with index 1 on GFX10: one triangle list drew
  right, other primitive types not tried.
- **A LOAD_CONTEXT_REG_INDEX with no pairs is taken and loads nothing visible to compute**
  (2026-11-08, `20261108-080230-part2`, `tests/agc/agc_cs --reset-queue`): address 0, dword 3
  `0x80000000`, dword 4 0, inside a console's `sceAgcDcbResetQueue` words, between a dispatch's
  SH state and its DISPATCH_DIRECT: the fence signalled and the copy was right.
- **A WAIT_REG_MEM on memory sees a CPU write only through an uncached GPU mapping** (2026-11-08,
  `system/test_submit`): a gate label in GTT mapped as the SDK's heaps map it: the CP never saw
  the CPU's write; the ring timed out after about 1 s and was reset, and the context's next
  submission failed (`20261108-082734-system`). The same label in a GTT BO mapped with
  `AMDGPU_VM_MTYPE_UC` (RADV's host-set VkEvent on GFX9+): the CP passed the gate 67 us after the
  write, the work after it held until then, the control seen (`20261108-083022-system`).
- **A GPU write through the GL2 to title memory (MTYPE NC) is not seen by the CPU until a GL2
  write-back; any compute job with Ariel's preamble makes it visible in 0.11-0.29 ms**
  (2026-12-07, `system/label_vis_probe.c` at the 2026-12-07 commit, 20 iterations per case, every case exit 0,
  no kernel message): the title's `WRITE_DATA` (dst_sel 2 TC_L2, WR_CONFIRM, policy LRU) made by
  a graphics job that then waits at a UC gate: the CPU read the old value for 200 ms, 20 of 20,
  and 0x63 once the job ended (`20261207-223151-system-labelvis`); dst_sel 5 with policy LRU the
  same (`-223302`); dst_sel 5 with policy BYPASS seen at once (`-223325`). A compute job on queue
  0x20 handed over while the graphics job waits made it visible 0.108-0.248 ms after its
  hand-over with an `ACQUIRE_MEM` GL2_WB of its own (`-223222`), 0.108-0.292 ms with only Ariel's
  compute preamble (`-223242`), 20 of 20 each. With amendment 3's write-back job in title F
  (2026-12-08, run screen1): 632 waits carried on the CPU held, every one ended after a write-back,
  2792 handed over, 0 failed, no kernel message. Controls: a UC label seen at once (`-223101`), no
  gate: seen after the job's fence (`-223126`). Used by `sdk/PROPOSAL-compute-queue/amendment-3.md`.
- **A write-back job from a second amdgpu VM shows that GL2 write too** (2026-12-08,
  `system/label_vis_probe.c` at the 2026-12-08 commit, 20 iterations per case, exit 0, empty dmesg): amendment
  3's write-back IB from the render node opened a second time (its own DRM file, libdrm handle,
  context and GTT heap, no BO shared with the writer) on compute ring 0 made the write visible
  0.116-0.161 ms after its hand-over, its fence seen before the gate opened, 20 of 20
  (`20261208-172637-system-labelvis`, `l2vm`); the same with a compute job of the title's VM held
  in the scheduler behind the waiting graphics job, 0.115-0.169 ms, 20 of 20
  (`20261208-172702-system-labelvis`, `l2vmblk`). Labels in GTT. Used by
  `sdk/PROPOSAL-compute-queue/amendment-4.md`.
- **A process that exits with the CP at a gate leaves the ring waiting; the kernel resets it**
  (2026-11-09, title B): run-b without `--run-for` killed by the bench's 60 s timeout, the CP at
  a rendering wait's gate (a WAIT_REG_MEM only Ariel's worker opens): `ring gfx_0.0.0 timeout`
  and a ring reset in dmesg (`20261109-163306-system`, `20261109-164747-system`). A run of the
  same title for 150 s with its threads sampled (`eu-stack`): no hang, about 60 buffers a second
  after the first 50 s; a `kill -9` at 150 s gave the same timeout about 2 s later. With the
  queue closed and drained before the exit (`ariel_agc_submit_settle()`) and `--run-for 45`:
  exit 0, dmesg empty (`20261109-170046-system`).
- **A ring reset after the title's VM was gone was followed by CPG write faults, then silence**
  (2026-12-08, title F run 14, `run-20261208-screen3.dmesg` after `===== FOLLOW =====`, ArielOS
  kernel 6.18.62 with `amdgpu.vm_unmap_explicit_sync=1`): the run stopped (`ariel_stop`, no
  settle) with graphics #890 waiting for a compute buffer held on the CPU; the process exited at
  29761.04; at 29768.23 `ring gfx_0.0.0 timeout` with **no "Process ..." line** (no VM for the
  job's pasid), `Ring gfx_0.0.0 reset succeeded`; within 0.3 ms exactly 10 `[gfxhub] page fault`
  (vmid 1, client CPG, `GCVM_L2_PROTECTION_FAULT_STATUS:0x00140C51`, writes, pages
  `0x10d080000`..`0x10d0a1000`; 10 is `printk_ratelimit`'s burst); nothing after, and the board
  froze. Control in the same boot (run screen2, 23566.89): the same stop shape and reset **with**
  `Process ariel-run ...`, no fault, the board ran 1.7 h more. One sample each; analysis and the
  kernel path in `research/teardown-freeze.md` (fix A since: every stop settles first).
- **A second KFD compute queue hung the board** (2026-11-12, `system/kfd_probe.c`,
  `20261112-091725-system`, headless, no sudo; `sdk/PROPOSAL-compute-queue/proposal.md` step 2): KFD
  interface 1.23, node `gpu_id` 59513. `AMDKFD_IOC_ACQUIRE_VM` on Ariel's own render-node file
  passed, and a graphics `WRITE_DATA` on that file worked before it (control) and after it. One
  PM4 queue was created on render-node `VM_ALWAYS_VALID` GTT BOs mapped at CPU address = GPU
  address (CWSR 8,392,704 bytes = `cwsr_size` + 768 waves x 32). The second queue's
  `AMDKFD_IOC_CREATE_QUEUE` answered EIO; the next hwmon read gave "device or resource busy" and
  the board left the network (no ping, no ssh; a power cycle needed). Nothing had run on either
  queue. The kernel log of that boot (read 2026-11-12 after the power cycle, `journalctl -b -1`)
  holds nothing of it: its last kernel line is 07:55 and its last line of any kind 09:17:09,
  before the probe started (09:17:25). The hang came before anything reached the disk, so the
  cause cannot be read there. **KFD runs only with the author at the
  board** (`tests/plans/system-kfd.tests`).
- **The context-state packets from a user IB on gfx1013** (2026-11-23, ArielOS 0.4-dev, kernel
  6.18.62, clock on auto, `tests/core/ctxstate_probe.c`, plan `core-ctxstate`, one case per run,
  each with the register read-back control in its own IB). Passed, exit 0, no kernel line:
  `readback` (`20261123-172708`), `clear` (`-172814`), `cond-exec` (`-172854`: a 0 label dword
  skipped the guarded write, a non-zero one ran it), `push-pop` (`-172937`: CLEAR_STATE 1, a
  write, CLEAR_STATE 2 put the register back), `pushclear-pop` (`-173027`: after CLEAR_STATE 3
  the register read 0, the clear state's value; the pop put the earlier value back).
  **`cc` hung the whole board** (run id `20261123-173228` from the runner's terminal; no report,
  the run folder was in the board's RAM): CONTEXT_CONTROL with load enables 0 and
  shadow enables 0x80018001, then 0x80018003, with no shadow memory set up (amdgpu sets none on
  GFX10), a register write under each. The SSH connection dropped during the run ("server not
  responding"), not a ring reset with exit 2 as the plan expected. The kernel log of that boot
  is lost: after the author's reset ArielOS came back (2026-11-23 22:09), its kernel has no
  pstore (`/proc/filesystems` lists none, no `efi_pstore` / `ramoops`), and `ARIEL/boot.log`
  and `/run/ariel/` hold only the new boot. Whether the GPU or the whole machine stopped is not
  known. After the reset, one case per command, the author present (2026-11-23, ArielOS 0.4-dev,
  deployed the 2026-11-23 19:11 commit), each exit 0 with no kernel line: `atomic` (`20261123-221248`: ATOMIC_MEM
  atomic 0x67 from the PFP turned the label {0, 1} into {1, 0}), `block` (`-221344`: operation 3's
  22-dword label block on {0, 1}, its RELEASE_MEM skipped), `block-int` (`-221451`: on {1, 0} the
  RELEASE_MEM ran, INT_SEL 4 with a context id, amdgpu printed nothing), `op3-op2-nocc`
  (`-221548`: push + defaults list (LOAD_CONTEXT_REG_INDEX, one pair) read 0x3f000000, a write
  0x3f400000, the pop 0x3e800000), `full-nocc` (`-221652`: operations 3 and 2, every word but
  CONTEXT_CONTROL's: the same three values, the label back to {0, 1}). Each fence in 0.045-0.050 ms.
  `push-2sub` (`20261123-222957`, deployed the 2026-11-23 19:26 commit, which holds the 2026-11-23 19:20 commit): operation 3 ending
  one submission, the next opening with Ariel's system preamble (the register then read 0), then
  operation 2: the pop gave 0x3e800000 back, the label {0, 1}, exit 0, no kernel line. **The
  pushed state survives the kernel's packets between two submissions and Ariel's preamble
  (CLEAR_STATE 0 included).** The cases with the same packet (`op1-op2`,
  `op3-op2`, `full`) were not run. **CONTEXT_CONTROL with shadow enables runs only alone with
  the author at the board.**
- **A title's compute buffer runs on an amdgpu context of its own on compute ring 0** (option 1B,
  2026-11-12, the author present; `20261112-125649-system-cq`, rerun `20261112-125929-system-cq`):
  title C's first buffer, 11 IBs with 5 interrupt cuts, done in 227 us and 289 us, no hang, no
  kernel message. Its COPY_DATAs wrote a non-zero GPU timestamp (`0x1d47c9e933`, then
  `0x20f9733a4f`). The four copies the log prints share one address, so only the last value shows.
  Whether compute results are right on this queue (Mesa's "broken compute queue" on gfx1013) is
  not judged by a timestamp copy: no shader ran yet.
- **One amdgpu submission of several IBs runs them in order, wherever they start**
  (2026-11-08, `system/test_submit`, `20261108-072039-system`): five IBs, two of them a title's
  runs at 16 and 4 mod 32 bytes, the others the system's (preamble, end-of-pipe marks); every
  label in order, the control seen. Title A's first buffer as six IBs: done in 214 us
  (`20261108-074607-system`).
- **A shader's GDS access with no GDS window never finishes** (2026-11-08): title A's shader 0525
  (`ds_write_b32 .. gds`, `m0 = 0xC000`) in a submission with no GDS BO: the ring stopped at the
  next `CS_PARTIAL_FLUSH`, a timeout and a ring reset, no VM or GDS fault message
  (`20261108-074218-system`). With a 64 KiB GDS-domain BO in the submission's BO list (the
  kernel then sets the job's `GDS_VMID0_BASE / SIZE`) it runs (`20261108-074607-system`). The
  kernel reports `gds_total_size` 65536, gfx partition 0, compute partition 65536.
- **A buffer V# with `RESOURCE_LEVEL` 0, and `COMPUTE_TMPRING_SIZE` 0x500 with no scratch, change
  nothing in a copy** (`20261108-073752-part2`, `agc_cs --vsharp-word3 0x00014204`, `--tmpring
  0x500`): both are title A's values; the copy is right with each.
- **DISPATCH_DIRECT runs on the gfx ring without the SHADER_TYPE bit** (2026-11-07,
  `20261107-215103-part2`): the console's header `0xc0031500` (RADV sets bit 1) ran two of title
  A's compute shaders right. **USE_THREAD_DIMENSIONS (initiator bit 5) makes x, y, z thread
  counts**: with workgroup counts a 64-thread copy covered 1/64 of its buffer
  (`20261107-215017-part2`).
- **SET_BASE (base index 1) keeps one indirect base per SHADER_TYPE on the gfx ring** (2026-12-18,
  `20261218-165803-compute-setbase`, `tests/compute/set_base_test`): with the graphics-type base on
  arguments {1,1,1} and the compute-type base (header bit 1) on {3,1,1}, a DISPATCH_INDIRECT read
  the compute-type base whichever SET_BASE came last, with its own header bit set (RADV's
  `0xc0011602`) or not (the console's `0xc0011600`); the controls (both bases equal) gave 64 and
  192 dwords. A graphics-type SET_BASE does not disturb the dispatch base. Title F relies on it
  (buffer #34086 of its ray-tracing stop: draws indirect from the graphics base across a
  compute-type SET_BASE). Not measured: that DRAW_INDIRECT reads the graphics-type one (implied).
- **The flat LDS and private apertures are Linux's, not the PS5's; a flat store outside them hangs
  the wave** (2026-12-23, `20261223-213915-compute-ldsaperture`, `tests/compute/lds_aperture_test`):
  in a graphics VMID `src_shared_base` read 0x2000000000000000 and `src_private_base`
  0x1000000000000000 (limits +0xffffffff), as the kernel's `gmc_v10_0.c` aperture starts and
  `gfx_v10_0.c` SH_MEM_BASES say. A flat store at {0x20000000, lane*4} read back through
  `ds_read_b32` (control); one at a global buffer's address left LDS untouched (mutation). The same
  store with high dword 0x80000000 never finished: the gfx ring timed out, its reset succeeded once,
  then failed, and the full GPU reset took the board offline (no shader-side fault in dmesg; the CPG
  faults after it came from the test's freed buffers). That capture's saved kernel log is empty: the
  kernel lines were read live over SSH (`dmesg`) after the 3 s fence timeout and before the board
  left the network, and were not saved to a file. Title F's ray-tracing traversal shader
  hard-codes 0x80000000 (LDS stack, pushed with `flat_store`, popped with `ds_read`) and 0x70000000
  (its overflow to private memory): its GPU hang with ray tracing on. Fix: `sdk/PROPOSAL-ps5-apertures.md`
  (option A, approved 2026-12-23): kernel patch 0007 moves the starts to 0x8000... / 0x7000... on
  GC 10.1.3, on by default from the bring-up (the test now stops with exit 3 before the 0x80000000
  store unless it reads the PS5's starts). On the board since 2026-12-24: the next entry.
- **With the PS5's apertures (kernel patch 0007) the same store lands in LDS** (2026-12-24, image
  0.1.0-dev at the 2026-12-24 commit, `20261224-131402-compute-ldsaperture`): dmesg says `ariel_ps5_apertures:
  shared aperture 0x8000000000000000, private aperture 0x7000000000000000, 4 GiB each`, and a shader
  reads those bases (limits +0xffffffff). The store at high dword 0x80000000 that hung on 2026-12-23
  put 64 of 64 dwords at LDS bytes 256 to 511, nothing in the global buffer; with that store sent to
  the global buffer the same judgement says not landed (control). The run told to expect Linux's
  values stops at the gate with exit 3 (`20261224-131426-compute-ldsaperture`). No new kernel line in
  either. Title F with ray tracing on, and title D, then ran with no ring timeout and no GPU reset
  ([milestones](community-and-milestones.md)). Not judged: a flat store into the private aperture,
  whether the bases survive a queue reset, and the rollback file on the board.

Shader compilers

- Hand-written, LLVM and ACO compute code are bit-exact with each other and within 1 % in the
  memory-bound fill.
- ACO splits GLSL `fma()` on gfx10 when `FLOAT_MODE` flushes FP32 denormals; fused and split
  run at the same speed once the clock is locked.
- RADV's default vertex path on gfx1013 is NGG (`RADV_DEBUG=nongg` selects the legacy VS), and
  RADV keeps binning allowed on this chip.
- **A pixel shader with a color export must export even when no lane is left, or the board
  freezes** (2026-11-15, `tri_blend_test --kill`, `tests/graphics/kill/`, the H row of the milestone
  table). A shader that kills pixels (`KILL_ENABLE` set) and then branches over its only
  `exp mrt0 ... done` when `exec` is 0 hung the first draw and froze the whole machine, 3 times
  out of 3: wave64 and wave32, `DB_SHADER_CONTROL` 0x8050 and 0x50. The kernel logged nothing
  (no ring timeout, no reset). The same code with `exp null off, off, off, off done vm` on that
  path, the export LLVM (`SILateBranchLowering.cpp`, `generateEndPgm`) and ACO make, is exact in
  all four combinations. Rule for hand-written and generated pixel shaders here: every path to
  `s_endpgm` makes one export with `done`. A test that breaks the rule is never put in a plan
  (`tests/plans/graphics.tests` keeps the commands in a comment) and runs only alone, by hand, with the
  author at the board. Title H's interface shader was first read as breaking it (and not
  hanging): that reading came from a program dump cut at the shader's first `s_endpgm`
  (`system/libs/agc_dump.c`, fixed the same day to follow forward branches past it); dumped
  whole (`20261115-163639-system`, 2432 bytes) the shader's no-lane path branches past that
  `s_endpgm` to `exp null off, off, off, off done vm; s_endpgm`, LLVM's early-exit block. H
  keeps the rule; its missing interface has another cause.
- **Read a shader's branches before its pattern.** A dump that ends at the first `s_endpgm`
  hides every block LLVM places after it; a freeze the title itself never shows is evidence the
  test's premise differs from the title, not a reason to repeat the test.
- **gfx1013 executes MIMG opcode 0xa0 as `image_sample`** (2026-12-11, attended,
  `tests/plans/graphics-mimga0.tests`, runs `20261211-103058` / `-103129` / `-103213`). PS5
  titles' pixel shaders carry 0xa0 (image_sample, 0x20, with op bit 7 = word 0 bit 0, LLVM
  `SIInstrFormats.td` `MIMGe_gfx10`), an opcode LLVM, ACO and AMD's RDNA1 / RDNA2 ISA XML do not
  define (`llvm-mc -mcpu=gfx1013`: invalid encoding). On the `lod-r8-256-k0` draw with the one
  image_sample patched to 0xa0 (`tex_test --mimg-patch a0`), every one of the 35,721 inside pixels
  equals its texel in both iterations, no hang, nothing in dmesg; the control with 0x20 is exact and
  the positive control (`--control mimg-dmask1`, the same word to DMASK 0x1) is detected 2 of 2, so
  the patch reaches what the GPU runs. Measured in one form only: 2D, DMASK 0xf, an R8 texture,
  nearest, level 0, the T#'s word 3 reserved bits at 0 (what third parties, level 3, call 0xa0's
  "adjust" reading of them is not exercised). Title F's freeze falls in draws whose pixel shaders
  carry 0xa0 in another form (DMASK 0x8, the title's own T# and S#), untested: the opcode alone is
  an unlikely cause there, not ruled out.
- **gfx1013 executes `image_bvh_intersect_ray` as Mesa and LLVM define it** (2026-12-16,
  `tests/plans/graphics-bvh.tests`, `tests/graphics/bvh_test.c`, commit of the same day, ArielOS,
  one case per run: `20261216-175341` / `-175516` / `-175536`, dmesg empty after each, no hang).
  Mesa states it (`ac_gpu_info.c:340-341`, "GFX1013 is GFX10 plus ray tracing instructions");
  this is the first measurement. The form: MIMG opcode 0xe6, 32-bit node pointer, no a16, one
  contiguous 11-dword address range (no NSA, as ACO below GFX10_3), `image_bvh_intersect_ray
  v[16:19], v[4:14], s[4:7]` = `0xf1989f01 0x00011004` (`llvm-mc -mcpu=gfx1013`; gfx1012 refuses
  it); RADV's GFX10 descriptor `{0, 0x80000000, 0xffffffff, 0x810003ff}` (base 0, so the BVH sat
  below 2^35, at 0x100200000); RADV's box32 / triangle node layouts (`bvh_defines.h`). On six rays
  (64 lanes): the box node returned the hit children's ids nearest first, then 0xffffffff, bit for
  bit as RADV's software box test (a child past the ray extent culled, the extent operand read);
  the triangle hit gave t = d0/d1 = 5, I = 0.275, J = 0.3 within 1e-4 of the double reference.
  Observed, not documented: the triangle result's denominator d1 was negative (0xc07ffffd, about -4) for this
  winding, and a triangle miss returned d0 = -inf (0xff800000) with d1..d3 still computed, so
  t = d0/d1 = +inf, a miss by RADV's `t < tmax`. Controls: the same dispatch with the
  instruction skipped returned each record exactly (dispatch, loads, stores, readback proven
  without it); the BVH moved +3 in x on the GPU side was seen on 61 of 64 lanes. Not exercised:
  the 64-bit form RADV itself uses, a16, NSA, box16 / instance / AABB nodes, a non-zero
  descriptor base (how the hardware adds it to a 32-bit pointer is not in Mesa), the descriptor's
  other bits. Title F's ray tracing stall is therefore not explained by the instruction alone in
  this form; its cause was found later in the title's traversal shader, the flat apertures (the
  entries of 2026-12-23 and 2026-12-24 on them, above).

System

- The GFX ring is shared with the desktop: registers hold what the previous user left, so a
  command buffer must start from the default state.
- The kernel prints "DTM TA is not initialized" / "Unsupported clock type" at modesets and
  during flip loops; it comes from the display path, also in plans that never touch the display
  (`20261104-140531-phase2`). No effect seen.
- The desktop's power manager suspended the board once (2026-11-04); the four sleep targets are
  masked since.
- A GPU unmap followed by a map holds a later compute submission behind a graphics job that is
  running (2026-12-01, image kernel 6.18.62 stock, `vm_unmap_probe`, plan `system-vmunmap`,
  one run per case, each pre-registered). The graphics job waits on the GPU for a label that the
  CPU writes after 800 ms. Meanwhile a thread changes memory and then hands over a compute
  buffer that writes C:
  - `none` (`20261201-171248`): C written 0.79 ms after the thread's start, before the release
    (FREE: compute runs while graphics waits);
  - `map` (`20261201-171312`), a fixed reservation over a mapped block then a fixed map at the
    same address: C not written in 800 ms, written only after the CPU released graphics (HELD);
  - `unmap` (`20261201-171334`), the reservation only: C written 0.90 ms after the start (FREE).
  The dmesg was empty after each run. This is title D's loading stall (`TODO/part3-title-d.md`,
  "Why #19935 did not start"). The kernel path is in `sdk/PROPOSAL-vm-unmap-sync/proposal.md`.
- With patch 0003 and `amdgpu.vm_unmap_explicit_sync=1` (image built from title-d of 2026-12-01,
  the parameter read as 1 on the board), the same three cases all came out FREE on 2026-12-01:
  - `none` (`20261201-185927`): C written 0.92 ms after the thread's start;
  - `map` (`20261201-185944`): C written 1.36 ms after the thread's start, before the release;
  - `unmap` (`20261201-190002`): C written 0.90 ms after the thread's start.
  The dmesg had only a "greatest stack depth" line.
- **PIXEL_PIPE_STAT_DUMP (event 0x39) works on gfx1013, but only after PIXEL_PIPE_STAT_CONTROL (0x38)** (2026-12-24,
  `graphics-pixelpipe`, 12 of 12): with no control word since power on the dumps write nothing; after one, all 16
  backends write and the sum is exact, and ZPASS_DONE stays exact. The control word's state outlives the
  submission and the process. Details: `research/libSceAgc-spec/fusion-and-pixel-pipe-stat.md`, "On the board".
- **A pixel wave with no live lane may end with an export that has done and enables no component**
  (`exp mrtN off, off, off, off done (compr) vm`, or the same to mrtz; 2026-12-26, `graphics-nolane`, 23 of its 31
  cases, all passed, `20261226-221558` to `20261226-222004`): the fence came back, nothing was written where the
  lanes died (color and depth), the live half of the same draw was exact, no kernel message. Measured to mrt0, mrt1
  (wave64 and wave32), mrt4 and mrtz (sample mask, depth), with 64 fully killed draws in one command buffer for mrt0
  and mrt4. Not run: the one-target mrtz forms, a CB_SHADER_MASK without alpha, `null-dead`, `mrt4-quads` and
  `mask2-many`. Not covered: HTILE, DCC, tiled targets, MSAA, blending. That the dead waves took the path follows from
  the shader's code. A wave that ends with NO export still freezes the board (above).

## Packets in a called IB (2026-12-26)

`tests/plans/system-cuts.tests` (`cq_probe`), graphics queue, INDIRECT_BUFFER with CHAIN clear, a buffer of 100 cuts as 4
IBs against one of 40 cuts as 83 or more IBs side by side; every case also run with NOPs in the packets' place. All passed,
kernel log unchanged. In a called IB these work as in an IB of their own, in the forms title I writes:

- LOAD_SH_REG_INDEX, LOAD_UCONFIG_REG_INDEX, LOAD_CONTEXT_REG_INDEX with offset and value pairs, ATOMIC_MEM;
- CLEAR_STATE bodies 1 and 2 (the context push and pop), WAIT_REG_MEM64 on memory (ME, equal);
- WAIT_REG_MEM on a label the CPU writes 50 ms later, then PFP_SYNC_ME (a rendering wait's gate);
- EVENT_WRITE 0x39 with an address (24000 and 15360 samples counted of as many drawn);
- EVENT_WRITE 0x31: the colour caches are written back; with it a NOP, the CP's copy of the target at the end of pipe
  still held all 1024 old pixels. Not judged: the event in a later IB than its draw, and targets with DCC or MSAA.

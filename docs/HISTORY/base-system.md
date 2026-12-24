# History: environment and Part I base system (the snapshot of 2026-11-05)

Part of the history record: see [`docs/HISTORY.md`](../HISTORY.md) (the index).

## Environment
- [x] git repository + `.gitignore` (includes `private/`)
- [x] Docker image `ariel-dev` (Fedora 44) + `scripts/dev.ps1` / `scripts/dev.sh`
- [x] LAN test bench: `tools/ariel.ps1` + runner/report on the board (simulated in the container)
- [x] Runner fix: the plan array was named `LINES`, which bash overwrites with the terminal height
      under `ssh -t` (the first test became "14"); renamed, and malformed lines are reported raw
- [x] First real `ariel.ps1 check` against the BC-250 (Bazzite, Fedora 44, kernel 7.2.11)
- [x] Board Fedora version matches the image (f44): no rebuild needed
- [x] SSH: sshd enabled, dedicated ed25519 key, target in the local `.env`
- [x] Course check 2026-11-04 (`PROJECT.md` section 0): foundation proven with numbers; after this
      session's board runs, Phase 3 (one triangle first) is the critical path; the console shell
      becomes Phase 7 of Part I so the mini console does not depend on AnyPS5
- [x] Mask sleep on the board (powerdevil suspended it on 2026-11-04; sudo, user's window):
      `systemctl mask sleep.target suspend.target hibernate.target hybrid-sleep.target`
      (done 2026-11-04 night: all four `masked`)
- [x] Board facts corrected from the captures: CPU 8C/16T (not 6/12), Mesa 26.2.4 on the board
      (image pins 26.2.6), `pp_dpm_sclk` levels 1000 / 19 / 2000 MHz (idle 19 MHz)

## Part I: base system (PoC)
- [x] **Phase 0:** PM4 hello world (`DMA_DATA`) + KMS (tag `phase0-done`, run `20261104-125203-phase0`)
  - [x] Code + build validated in the container
  - [x] `gpu-only` (`--no-kms`): PASS (fence 0.37 ms, readback OK)
  - [x] `kms-cpu`: PASS (red seen; scanout check: our fb on CRTC 80 for the whole hold)
  - [x] `full`: PASS (red → green seen; scanout check OK; readback OK)
  - [x] Record: 24 CUs (2 SE × 2 SH × 6), GFX IP 10.0, DP-1 2560x1080@60, 8C/16T CPU, 6 GiB VRAM
  - [x] `VRAM_CONTIGUOUS` -22 explained (not user-settable) and removed
  - [ ] Follow-up: kernel prints "DTM TA is not initialized" / "Unsupported clock type" (x4) at the
        modeset and again ~30 s later during flip loops; no effect on flips so far (Phase 1 step 4)
        Also seen during a plan that never touches the display (run `20261104-140531-phase2`):
        it comes from the display path / graphical session, not from our code
- [x] **Phase 1:** SDK foundation (`sdk/`, `tests/core/`) (tag `phase1-done`)
  - [x] Step 1: fixed heaps (VRAM / GTT upload / GTT readback) + linear sub-allocator;
        `VM_ALWAYS_VALID` submit with no BO list; PASS (run `20261104-130302-phase1`)
  - [x] Step 2: PM4 recorder + explicit sync (`RELEASE_MEM`/`ACQUIRE_MEM`), user fence,
        GPU timestamps; flush proven necessary for cached GTT (run `20261104-131011-phase1`)
  - [x] Step 3: submission ring, N frames in flight, per-slot fences; 600/600 frames correct,
        GPU busy 83% → 94% with 2+ in flight (run `20261104-131713-phase1`)
  - [x] Follow-up (Phase 4): same work runs at ~132 µs or ~66 µs depending on load;
        settled 2026-11-04: `oberon-governor` picks 1 or 2 GHz; locked at 2 GHz the ring is
        66.3-66.9 µs, one state (run `20261104-192959-phase1`)
  - [x] Step 4: KMS page flips on vblank (`display.h`), driven by the ring; 60 s triple and double:
        3600/3600 flips, 0 missed vblanks, interval p99 16.673/16.674 ms; stall control detected
        14/14; scanout from an always-valid heap works (runs `20261104-133323-phase1-kms`,
        `20261104-134812-phase1-kms`)
  - [ ] Follow-up: always-valid heap scanout as the default (longer run first)
- [x] **Phase 2:** offline shaders (ACO → blob), compute fill (`tests/compute/`) (tag `phase2-done`)
  - [x] Step 1: hand-written GFX10 ISA (`fill.s`, llvm-mc gfx1013) + `compute.h` dispatch with the
        full compute state; correct at 1 KiB..64 MiB, guard intact, no-dispatch control caught;
        64 MiB fill 171 GB/s vs 32 GB/s CP DMA (run `20261104-140648-phase2`)
  - [x] Step 2: `.asb` blob format (`shader.h`, `tools/asb_pack.py`) with code + header CRC-32 and
        RSRC recomputed by the loader; 15 targeted corruptions and all 1,248 single-bit flips
        refused; blob-loaded shader identical to step 1 and same speed; safety-lock control
        refused a valid but different blob (runs `20261104-144448-phase2`, `20261104-144512-phase2`)
  - [x] Step 3: offline compiler probe (`tests/compute/README.md`). Decision: LLVM now for compute; ACO as
        the main compiler from Phase 3 (graphics, SPIR-V for Part III, same code as RADV for a clean
        comparison); `.asb` v2 with a generic user-SGPR table so the loader is compiler-agnostic
  - [x] Step 4: LLVM fill packed from the code object (`.asb` v2, per-field RSRC rule, kernarg);
        matches step 1; hand-written vs LLVM and WGP vs CU timings
    - [x] CPU part (container): `asb_pack.py --elf` (kernel descriptor + msgpack metadata, whole
          `.text` from the entry); `.asb` v2 with a user-SGPR table and argument block; per-field
          RSRC rule; `ariel_frame_dispatch()` with kernarg in frame scratch; `blob_test` on v1, v2,
          LLVM and LLVM-CU blobs (every corruption refused for the right reason, all bit flips
          refused); RSRC agrees three ways (LLVM descriptor, packer, loader)
    - [x] `tests/plans/compute.tests` on the board: 17/17 PASS (run `20261104-185746-phase2`)
    - [x] `tests/plans/compute-llvm.tests`: 18/18 PASS (run `20261104-190025-phase2-llvm`); LLVM and
          ACO fills correct; hand-written = LLVM = ACO within 1% and WGP = CU (memory-bound);
          64 MiB p50 336 GB/s, max ~171 GB/s = the 2x clock state (step 1 was the slow state)
  - [x] Step 5: N-workgroup test recording which CU ran each one (verify the GFX10 HW_ID layout first)
    - [x] HW_ID1/HW_ID2 layout confirmed in 3 sources; no CU field (WGP only; CU from SIMD is a
          hypothesis); harvesting is per WGP (`cu_bitmap` bits 2w, 2w+1)
    - [x] `hwid.s` + `hwid_test` + 3 blobs (1 wave CU, 4 waves CU, 4 waves WGP), blob-checked
    - [x] `hwid_selftest`: the analysis on synthetic records, one planted defect per case (21 checks)
    - [x] `tests/plans/compute-hwid.tests`: 11/11 PASS (run `20261104-190443-phase2-hwid`); WGPs 0-2
          active in every SA (12 WGPs); CU = SIMD_ID bit 0 ({0,2} / {1,3} in CU mode, all four
          in WGP mode); the "SIMD 0-1 = CU0" hypothesis refuted
- [ ] **Phase 3:** graphics pipeline, textured cube with depth
  - [~] First: pinned Mesa build in the image (drm-shim), then `ariel-shaderc` around
        `aco_compile_shader()` (SPIR-V -> NIR -> ACO with our user-SGPR ABI); see `tests/compute/README.md`
    - [x] `ariel-mesa:26.2.6-f44` (`docker/mesa/`): RADV + ACO + drm-shim; `tools/aco_probe` compiles
          the fill offline on an emulated navi10 (8 instructions; nothing submitted)
    - [x] gfx1013 drm-shim entry: `tests/plans/tools-mesa.tests` 2/2 PASS (run
          `20261104-185938-tools-mesa`); entry from the dump in the image
          (`docker/mesa/gfx1013_device.inc`); emulated gfx1013 and the board's RADV give the
          same fill hash (3203040710; navi10 too, so not a gfx1013-specific check); shaderc
          uses the board's `num_shader_visible_vgprs` (= default, no blob changed)
    - [x] Mesa on the board: `mesa-vulkan-drivers 26.2.4` (run `20261104-140648-phase2`, `env.md`);
          the image pins 26.2.6 (Fedora 44's package)
    - [ ] Before Phase 5: pin the image to the board's Mesa or diff ACO 26.2.4 vs 26.2.6, so "same
          code as RADV" is a checked claim
    - [~] `ariel-shaderc` around `aco_compile_shader()` (`tools/shaderc/`)
      - [x] v0, compute only: SPIR-V -> RADV's NIR passes -> ACO, SDK ABI (push constants in user
            SGPRs); the GLSL fill for gfx1013 = RADV's code (navi10 cross-check), LLVM disassembles
            it, reproducible, packed as `.asb` v2 (`tests/compute/aco/`)
      - [x] regression suite (`tools/shaderc/tests/`): 7 kernels compiled + checked (gold, LLVM
            decode, ABI, asm patterns, `.asb`, `blob_test`), 8 refused by reason, controls for each
            check; found and fixed 2 ACO crashes (RADV passes missing in v0) and a `blob_test` bug
      - [x] LDS end to end on the CPU: loader (RSRC2.LDS_SIZE from bytes, 512-byte granules,
            64 KiB), packer (JSON + `--elf` group segment), shaderc (CU mode as RADV, `--wgp`),
            blob_test; test kernel + under-allocated control (`tests/perf/`, `tests/plans/perf-lds.tests`)
      - [x] LDS on the board: 8/8 lines PASS (run `20261104-190815-phase4-lds`), all five blobs
            bit-exact; ACO ~1.8x faster than LLVM; CU vs WGP within 1% (ACO);
            `lds-under-control` PASS without the desktop (run `20261104-191542-phase4-lds`): all
            threads wrong, no fault or hang, so LDS_SIZE is what the hardware allocates
      - [x] WGP_MODE as a compile-time property (proposal agreed 2026-11-04; AMDGPUUsage memory
            model GFX10: WGP mode needs L0/L1 management for work-group sync, CU mode does not;
            ACO waits for LDS before s_barrier only when compiled for WGP):
        - [x] `asb_pack.py`: WGP_MODE only from the compiler (shaderc JSON / LLVM descriptor);
              no option sets it; `--cu-mode` (WGP -> CU) kept, documented as inferred-safe; refuses code
              already in CU mode (control: LLVM `-mcumode`, in `make -C tests/perf check`)
        - [x] `shader.h`, `blob_test`, `tests/compute/README.md`, `tools/shaderc/README.md`: document that
              the parser cannot tell, so the guarantee lives in the tools that write blobs
        - [x] board test of the inference (bit-exact on the board, run `20261104-190815-phase4-lds`): `lds_cl_big_cu.asb` (LLVM 32 KiB via `--cu-mode`) in
              `tests/perf/Makefile` + a line in `tests/plans/perf-lds.tests` (must be bit-exact)
        - [ ] SDK policy: RADV's rule (WGP without LDS, CU with LDS; per stage in Phase 3);
              WGP for LDS only as a compile option if the board shows it faster
      - [x] the ACO fill on the board (`tests/plans/compute-llvm.tests`): correct, = hand-written speed
      - [x] descriptors: proposal `sdk/PROPOSAL-descriptors.md`; **approved: option A** (one
            resource table per shader, 1 user SGPR with a 32-bit pointer + `address32_hi`, as
            RADV with one set; tables in a 32-bit-VA heap; `.asb` v3 with the table layout)
      - [x] descriptors, implementation (Phase 3 step 2, done 2026-11-05; `tests/graphics/README/steps-1-3.md`):
            D1 encoders = RADV bit for bit; D2 va32 heaps, TABLE32, `.asb` v4, table writes;
            D3 shaderc set-0 lowering, code = RADV (`make radv-cmp`, 5 cases); D4 on the board:
            buffer + texture + sampler through the table, bit-exact, controls seen
      - [ ] proposal: let `ariel_desc_buffer/image()` take canonical high VAs (va32 heaps) as
            RADV does (BASE_ADDRESS_HI keeps 16 bits); today the caller masks to 48 bits
      - [ ] tests for `asb_pack.py`'s refusals (only the SDK loader's are tested today)
      - [~] graphics stages in shaderc: legacy VS + PS done (code = RADV `nongg` on the gfx1013
            drm-shim, minus our ABI; `aco_probe vs.spv fs.spv`); suite 11 compiled / 14 refused;
            next: NGG (RADV's default on gfx1013) after the triangle draws; scratch only when
            a shader needs it
  - [x] Step 3: depth (`sdk/PROPOSAL-depth.md` option A, GNM-style depth target + depth control,
        no HTILE; done 2026-11-05, `tests/graphics/README/steps-1-3.md`): D32 / D16 = RADV's IB (`draw_ib_test`), on
        the board B-behind-A correct per pixel + layout-independent depth histogram, controls seen
        (run `20261105-080312-phase3`, 35/35)
    - [ ] HTILE (Hi-Z, compression, fast clear; reference `radv_ref/tri_depth_htile_*` kept)
    - [ ] stencil, depth bounds, depth bias values
    - [x] per-pixel depth readback through a texture (step 4c)
  - [x] Step 4: interpolants + texture and sampler in the PS + depth read as a texture
        (`sdk/PROPOSAL-texture.md`, approved 2026-11-05: GNM split, masks in the stage words,
        `ariel_desc_image_from_depth`)
    - [x] RADV references: `radv_ref/tri_uv_*` (smooth + flat varyings), `tri_tex_*` (texture
          through set 0 in the PS), `desc_ref/radv_desc_depth.txt` (sampled depth, no HTILE);
          `reg_diff.py` (state diff between references); all reproducible
    - [x] 4a interpolants: shaderc (VS outputs, FS inputs), `ariel_ps_inputs_init` /
          `ariel_cmd_set_ps_inputs`, `draw_ib_test` = `tri_uv` and `tri_tex`, `radv_cmp.py` both
          stages; board `tri_uv_test` (run `20261105-090657-phase3`, 44/44): flat exact, smooth
          within one step, CB FP16 -> UNORM8 round-to-nearest observed
    - [x] 4b texture in the PS: `draw_ib_test` = `tri_tex`; board `tex_test` bit-exact per pixel,
          three controls seen (run `20261105-091202-phase3`)
    - [x] 4c depth as a texture: `ariel_desc_image_from_depth` = RADV (6/6); board
          `tri_depth_test --readback`: D32 bit-exact per pixel, D16 = word / 65535 exactly
          (run `20261105-091728-phase3`, 56/56)
    - [ ] same-submission DB -> texture barrier (RADV: FLUSH_AND_INV_DB + INV_L2 if not
          L2-coherent): when a frame reads its own depth
  - [~] Step 1: one triangle, flat color, no depth (context registers written directly); then
        depth, texture + sampler, the cube. No more compute extras before this draws.
        (`tests/graphics/README/steps-1-3.md`)
    - [x] Part 1: shaders (`tests/graphics/tri.vert`, `tri.frag`) compiled by shaderc as legacy VS / PS
    - [x] Part 2: graphics `.asb` + minimum GFX10 state for a legacy-VS draw, sourced
      - [x] `.asb` v3, one blob per stage (closest to the PS5; decided 2026-11-04): loader
            recomputes the stage's RSRC1/2, `gfx_blob_test` (corruptions, all bit flips)
      - [x] Draw API approved (`sdk/PROPOSAL-draw.md`, option A: stateful recorder, GNM style)
      - [x] GFX10 state + draw packets (`ariel/draw.h`), CPU-tested against RADV's own IB for the
            triangle (`tools/radv_draw_ref`, gfx1013 drm-shim; `tests/graphics/draw_ib_test` replays both
            from the kernel's clear state): 965 registers equal, 30 expected differences (ABI user
            SGPRs, unused stages / compute), 0 unexpected; 8 controls seen
    - [ ] Part 3: board test offscreen (readback: inside = color, outside = clear; controls)
    - [ ] Part 4: on screen (scanout buffer + flip)
- [ ] **Phase 4:** workloads (draws, fill-rate, compute) + telemetry + thermal cutoff
  - [~] ACO vs LLVM on ALU-heavy compute (`tests/perf/`)
    - [x] CPU part: one kernel in GLSL and OpenCL C, same argument block, bit-exact CPU reference
          (fused and split); 4 blobs (ACO GLSL fma = `v_mad_f32`, ACO OpFmaKHR, ACO DenormPreserve,
          LLVM); static comparison (same 25-instruction loop, 16 FMA-class; 20 vs 19 VGPRs;
          occupancy 20 for all); finding: ACO splits GLSL `fma()` on gfx10 when FLOAT_MODE flushes
          FP32 denormals; interface lock proven in the container
    - [x] `tests/plans/perf.tests` on the board: 16/16 PASS (run `20261104-185843-phase4`)
    - [x] `tests/plans/perf-alu.tests`: 21/21 PASS, all bit-exact (run `20261104-190522-phase4-alu`).
          Times take two values 2x apart (ACO 9.17 / 18.18 ms); fused code sits in the slow one
          (p50) but reaches the fast one (min 9173.8 us = split): FMA is full rate, the 2x is a
          clock state (power 78-84 W vs 56-58 W). LLVM 3.6% faster in the fast state
  - [x] Clock lock: `manual` perf level refused by the kernel; the clock is set by
        `oberon-governor` (`/etc/oberon-config.yaml`, managed by the BC-250 Control tool).
        Range 2000-2000 for the runs (backup + restore): every bimodal result became one state;
        split = fused = denorm (9.17 ms), LLVM 3.5% faster, ring 66 µs, fill 4 MiB 16.8 µs
        (was ~29 µs, all slow state), 64 MiB 336 GB/s. Not clock readings here: the middle
        `pp_dpm_sclk` line, `hwmon freq1_input`
  - [ ] SDK/system: a title needs a fixed clock; own the governor range in the Phase 6/7 system
        (benchmark scripts: lock, run, restore)
- [ ] **Phase 5:** comparison with RADV; A/B 24 CUs × unlocked
- [ ] **Phase 6:** mini system (PREEMPT_RT, custom init, Buildroot, USB stick)
  - [ ] Check in the BIOS whether the 6 GiB VRAM carve-out (UMA) is adjustable
- [ ] **Phase 7:** console shell, independent of Part III (added 2026-11-04, `PROJECT.md`)
  - [ ] Launcher drawn with the SDK; `evdev` gamepad input; ALSA audio (tone, then a stream)
  - [ ] Title launch with the reserved slice; display handed back on exit or crash (watchdog)
  - [ ] System overlay on a KMS plane (`modetest -M amdgpu -p`)
  - [ ] First titles: Phase 4 workloads, optional GPL engine port
  - [ ] Power on -> launcher on the Phase 6 image

---

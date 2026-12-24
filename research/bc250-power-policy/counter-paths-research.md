# S9: other ways to read SQ and GL2C every 10 ms (research, 2026-12-10)

Run P and run P2 (`step1-results.md`) showed two things. The CPU alone cannot sample SQ or GL2C.
A per-period IB on the GFX ring waits behind long dispatches (135 ms under L3). This note collects
what public sources say about other paths. It is research and decides nothing; each candidate needs
its own pre-registered board test. Sources: K = kernel 6.18.62, M = Mesa 26.2.6, plus the URLs.
PAL, aqlprofile, Mesa and umr are MIT; nothing was copied.

## Facts found

1. **No public source samples SQ or GL2C by CPU MMIO.** All of them use CP packets:
   - RADV: M `radv_perfcounter.c:618-660`.
   - ROCm aqlprofile: a packet write of `CP_PERFMON_CNTL` = 0x401, then a register copy, on an AQL
     compute queue (github.com/ROCm/rocm-systems, `projects/aqlprofile/gfxip/gfx10/gfx10_primitives.h`,
     `src/pm4/pmc_builder.h`).
   - umr `--top` reads status registers only.

   A hypothesis that no source documents: the 0x401 latches SQ / GL2C only when the CP processes
   it, while GRBM, in the register's own block, latches from a CPU write.
2. **PAL's `waNeverStopSqCounters`, set for every Gfx10 chip.** Its comment: "We can't use
   CP_PERFMON_STATE_STOP_COUNTING when using an SQ counters or they can get stuck off until we
   reboot." (github.com/GPUOpen-Drivers/pal, `gfx9SettingsLoader.cpp`, `SetupGfx10Workarounds`).
   - 0004 and `pc_regs.h` never write STOP.
   - A RADV perf query does, so any SQ board test must start from a fresh boot.
3. **RLC SPM (the streaming performance monitor) on gfx10.**
   - It covers GL2C (M `ac_perfcounter_gfx10.c:555-579`) and SQ per SE (M `ac_spm.c:1990-2016`).
     It does not cover GRBM.
   - The RLC writes per-interval deltas into a memory ring. The interval is 32 to 65535 sclk
     (PAL `gfx9PerfExperiment.cpp:1468`; K `gc_10_1_0_sh_mask.h:32352`).
   - Setup: M `ac_emit_spm_setup` (`ac_spm.c:2061-2120`).
   - MMIO ring pointers exist on gc 10.1: `RLC_SPM_RING_WRPTR` 0x3c94, `RING_RDPTR` 0x3c85
     (K `gc_10_1_0_offset.h`).
   - Open points:
     - The ring is addressed in `RLC_SPM_VMID`'s space; the kernel sets 0xf (K `gfx_v10_0.c:5580`,
       `:5612`).
     - Cyan Skillfish has no golden SPM delay table (K `gfx_v10_0.c:3895-3910`).
     - `CP_PERFMON_CNTL` also holds `SPM_PERFMON_STATE` (bits 7:4), so the per-period word would
       be 0x411.
     - A wrap overrun on GFX IP < 11.0.1 (amd-gfx list, 2026-05-26).
     - A CPU-only start is proven only on gfx12, in ROCm's kernel.
4. **KIQ.** The kernel already reads and writes registers by packet on an MEC pipe, apart from the
   GFX ring: `amdgpu_kiq_rreg` / `amdgpu_kiq_wreg` (K `gfx_v10_0.c:8993-9008`, `amdgpu_gfx.c:1075`).
5. **`GRBM_GFX_INDEX` read-back is undocumented.** Neither K nor M reads it back.
6. **Cyan Skillfish's SMU metrics have no GFX activity field.** They carry the clock, voltage,
   current and power only (K `smu11_driver_if_cyan_skillfish.h:39-77`). Van Gogh has one; it is
   not our chip.

## Candidates, ranked

| | Path | What a board test must prove |
|---|---|---|
| B | **KIQ**: 0x401 by a KIQ register write (or `EVENT_WRITE PERFCOUNTER_SAMPLE` + `COPY_DATA` in one KIQ batch), the counters by KIQ reads | SQ and GL2C move every period, during a long GFX dispatch too; the latency per period. The same run tests the CP-origin hypothesis (fact 1) |
| A | **RLC SPM** for SQ and GL2C, plus GRBM by the CPU latch | `WRPTR` advances during a 135 ms dispatch; the summed SQ matches S7's in-IB counts; GL2C is non-zero under load and 0 at idle; GRBM still latches with 0x411 |
| C | A kernel compute ring with an IB every 10 ms (ROCprofiler's pattern) | Not blocked by a GFX dispatch; values match S7 |
| D | Fallbacks: `GRBM_STATUS` busy bits at 1 kHz or more, or the SMU's GFX power | Correlation with S7's counts; no VALU / LDS / EXP split |

B is the smallest change: the kernel functions exist. A is the strongest: the hardware samples on
its own every few microseconds. It is also the largest change, and the least proven on this chip.

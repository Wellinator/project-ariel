# Proposal: libSceNgs2's reverb voice (2026-11-12)

Status: **approved 2026-11-12** (the author: "Vamos seguir com o caminho mais próximo ao do PS5").
The closest to the console would be B, but B means reproducing GPL-2.0 code, which the project
does not do; so **option A, kept as close to the console as the sources allow**, with the
recommendations on the pattern (accepted, logged, one spacing) and the memory (the title's rack
buffer). `docs/DECISIONS.md` 2026-11-12. Steps 1-4 done on the CPU (`system/libs/ngs2.c`,
`system/test_ngs2` sections 12 and 13, `research/libSceNgs2-spec.md`); step 5 (the board) open. Not an SDK header change: behaviour inside
`system/libs/ngs2.c`, proposed first because the only source for the console's algorithm is code
Ariel may read but not copy (below), and how to fill that gap is the author's choice.

## Why

Title B builds a reverb rack "Reverb0" (0x2001, 16 voices), sets its voice up
(`0x20010000`, `eboot.bin+0x16b7400`) and gives it I3DL2 values once (`0x20010001`,
`eboot.bin+0x15d0d41`; run logs `20261112-123832-system`, `20261112-132212-system-kms`). Ariel's
reverb voice passes nothing (declared in `research/libSceNgs2-spec.md`), so whatever B routes
through it is mute. Many of B's sound effects are mute on the board (the author, 2026-11-10,
11-11, 11-12; `TODO/part3-title-h-runs.md`, B's audio); the pad speaker suspect was refuted on 2026-11-11. The
author (end of session 68): reverb or not, this feature is missing, so it is to be
implemented.

## Facts

| Fact | Level, source |
|---|---|
| The I3DL2 block is 88 bytes: wet, dry (floats), room, room HF (mB), reflection pattern (u32), decay time, decay HF ratio, reflections (mB), reflections delay, reverb (mB), reverb delay, diffusion, density, HF reference, 32 reserved bytes | 3, AnyPS5 6c1efc7 `Ngs2Types.hpp:613-630` (asserted size); the fields past the pattern are the public I3DL2 set |
| The public I3DL2 ranges: room and room HF -10000..0 mB; decay 0.1..20 s; decay HF ratio 0.1..2.0; reflections -10000..1000 mB, delay 0..0.3 s; reverb -10000..2000 mB, delay 0..0.1 s; diffusion and density 0..100 %; HF reference 20..20000 Hz. Reflections and reverb are relative to room | 2 for the standard, Microsoft `XAUDIO2FX_REVERB_I3DL2_PARAMETERS` (xaudio2fx.h), read 2026-11-12 |
| On the console wet and dry are two linear gains (not one wet/dry percentage), and the reflection pattern is a Sony field with no public meaning | 3, AnyPS5 `Reverb.cpp` (clamps wet and dry to 0..32, takes 16 pattern values) |
| AnyPS5's clamps match the public ranges except the decay HF ratio, held to 0.01..2.0 | 3, AnyPS5 `Reverb.cpp` |
| A reverb voice set up but given no I3DL2 values is silent: the setup's own values have room -10000 mB and dry 0 | 3, AnyPS5 `Reverb.cpp` (the setup's values) |
| The LFE channel (channel 3 of 6 or 8) passes the dry path only | 3, AnyPS5 `Reverb.cpp` |
| A reverb rack of reverb size 1 keeps 300 ms of input (the longest reflections delay), the custom rack's small size 100 ms | 3, AnyPS5 `Reverb.cpp` (ring sizes at 48 kHz) |
| AnyPS5's reverb is a fixed network (early-reflection taps chosen by the pattern, a bank of damped combs, per-channel all-pass diffusion, a room HF filter) with numeric tables whose origin it does not state. It is GPL-2.0: Ariel reads it and does not copy or translate it (`docs/PS5-ALIGNMENT.md`, level 3 sources) | 3, AnyPS5 `Reverb.cpp` |
| Kyty and OpenAGC have no Ngs2 reverb | 3, Kyty 4733b7e `Audio.cpp`; OpenAGC has no Ngs2 |
| The textbook reverberator: parallel feedback combs then series all-passes, a comb's gain `g = 10^(-3 d / T60)` for a delay of `d` seconds; a low-pass in the comb loop gives a shorter decay at high frequencies | 2, M. R. Schroeder, "Natural sounding artificial reverberation", JAES 10(3), 1962; J. A. Moorer, "About this reverberation business", CMJ 3(2), 1979; J.-M. Jot and A. Chaigne, AES 90th convention, 1991 (absorptive delay networks) |
| What B sends (its I3DL2 values, which voices it patches to the reverb, at which volume) is not measured yet | step 1 below logs it |

## Options

- **A. Ariel's own I3DL2 reverberator** (recommended). Written in `ngs2.c` from the public
  literature above: the input folded to mono, early reflections from the reflections delay and
  level, a late tail from parallel damped combs (their gains from the decay time, the damping from
  the decay HF ratio at the HF reference) and all-pass diffusion per output channel, room and room
  HF applied, the output `dry x input + wet x reverberated`, the LFE dry only. The console's
  interface facts above are kept (layout, clamps, the silent setup, the 300 ms of input, wet and
  dry as gains). The sound is a reverb with the title's parameters, not the console's sample for
  sample: a level 3 deviation declared in `docs/PS5-ALIGNMENT.md`. The reflection pattern has no
  public meaning: values 0..15 are accepted and one early-reflection spacing serves them all
  (declared, logged once with B's value).
- **B. The console's network as AnyPS5 reconstructs it.** The closest to the console if the
  reconstruction is right, but it means reproducing GPL-2.0 code and its tables, which the
  project's rule for that source excludes. Not offered unless the author changes that rule.
- **C. Dry path only.** The voice outputs `dry x input` and no reverberation. Small and exact for
  that part, but a title that sets dry 0 (the setup's value) and wet 1 stays mute, which is likely
  B's case. A deviation larger than A's.

## Plan for A

1. **Done (this proposal's commit):** the trace. `[ngs2] reverb trace:` lines (32 at most) for
   each patch into a reverb voice and each port volume on such a port, with the source voice and
   the caller, and the I3DL2 values. `test_ngs2` section 12: the three lines and their values; the
   control, a patch into the mastering voice, is not traced. On the board (gfx-ok, headless):
   `run-b-audio-dry` shows B's values and graph.
2. The reverb's state in the title's rack buffer (`RackQueryBufferSize` grows by the input ring
   and the delay lines; the title owns the memory, as for the other racks), the I3DL2 values
   clamped and applied at the next grain, the dry path and the LFE rule.
3. The reverberator itself (option A above).
4. Tests, objective: an impulse in, (a) wet 0 dry 1 returns the input exactly; (b) the first
   reflection's sample index equals `reflections delay x rate` within one sample; (c) the late
   tail's energy, fitted in dB per second over its first 40 dB, gives the decay time within
   10 % (derivation written in the test); (d) the decay is shorter above the HF reference for an
   HF ratio of 0.5 than for 1.0; (e) the LFE output equals `dry x input`; (f) the setup alone is
   silent. Controls: a decay time off by 2x fails (c); a delay off by 10 samples fails (b).
5. Headless `run-b-audio-dry` (gfx-ok): the main port's level per 10 s window against
   `20261112-132212-system-kms`; then the author listens (`run-b-audio`, screen).

## To decide

1. Option A, B or C (recommended: **A**).
2. The reflection pattern under A: accepted and logged, one spacing for all values (recommended),
   or the run stops on any value but 0 until a source gives its meaning.
3. The reverb's memory in the title's rack buffer (recommended, the console's model of title-owned
   Ngs2 memory) or in Ariel's own heap.

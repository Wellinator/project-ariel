# S4: the clock change's latency, and whether in-flight work stalls

Step S4 of `research/bc250-ps5-power-model.md` (section 6): how long after the CPU's `c` write
the new GPU clock is in effect, and whether work already on the GPU pauses while it changes,
measured with S3's sensor (`s_memtime` / `s_memrealtime`) by a sampler wave across the write.
The design was written and pre-registered before any run; every later change to it is an
amendment written before the runs it judges.

- [design.md](bc250-power-clock-switch/design.md): the problem, the facts it rests on, how the
  PS5 does it, the parts, the clocks on one time line, "What is judged" (the pre-registered
  verdict, the noise-bound check included), "The runs", "Tests offline".
- [runs-and-amendments.md](bc250-power-clock-switch/runs-and-amendments.md): the parts as built,
  run 1 and its amendment, run 1 repeated, amendment 2, runs 1-4 with amendment 2, amendment 3,
  the runs after it, and amendment 4 (the start transient and the readers' steps).
- [runs-amendment-4.md](bc250-power-clock-switch/runs-amendment-4.md): the sampler's poll fix,
  runs 1-4 with amendment 4 (VERDICT NONE) and the answer: no stall; the change starts 34-75 us
  before the `c` write returns, down is one step, up ramps (4.9 ms to 1250, 22.5-22.9 ms to 2000).

# libSceAudioOut2: title I (256 object ports, object and type 2 ports)

A part of `research/libSceAudioOut2-spec.md`. 2026-12-23, title I's executable read statically; its
third board run stopped at this context.

- **The context**: 18 ports, 256 object ports, 0 guaranteed, depth 1, flags 1, all constants (its own
  tables: 18 outputs, 256 objects); the grain (256) from its settings. One call site, the answer
  never read, no smaller second try, no other audio output library. Refused, its audio thread would
  ask for its main port for ever and the title would be silent: so the console takes these values
  (rank 5: a shipped title's only path, not a measurement; the console's real limit is not known).
- **The path**: nothing in the call tells the low-latency path. Flags 1 is also titles A, D and F's,
  with grains of 512 and 1024 too; the module's low-latency functions are apart (`Lo...`, AnyPS5's
  note) and title I imports none. So the 0x80 of that path does not bind this call.
- **Ports** at the start, each asked for again until it succeeds: type 0, type 1, then two of type
  `0x100`, mono float, 48000 Hz, flags 0. Later one `0x100` port per channel of a sound object, and
  per user given to its sound library types 3 (mono), 6 and 2 (stereo).
- **Past the limit**: objects of several channels can ask for more than the context's 274 ports. The
  title tolerates a refusal (handle -1); Ariel stops at the 275th port, since the console's error
  code there has no source. Not seen in a run.
- **An object port's attributes**, one list per grain: 0 the data, 1 a gain, 4 a float (the title
  multiplies it by 2 pi), 5 a `u32`, 3 three floats (its position). Attribute 5: the title splits a
  stereo sound into left and right buffers and gives the left port 1, the right one 2; else 0.
- **Per grain**: attributes, Advance, a blocking Push, GetQueueLevel (not used), PortGetState on the
  main port (channels; output bit `0x40`; flags bit 0, taken as 3D audio on), on type 1 (output 0:
  not heard) and type 3 (volume 0), GetSpeakerInfo with flags 0. The answers are not checked.
- **Ariel**: an object port (`0x100`, format `0x100`) plays on both sides, or on one by attribute 5
  (another value stops); its position and attribute 4 are logged and not applied, so objects play at
  the centre (a known deviation: no 3D stage). A type 2 port (format `0x200`) plays in the main mix,
  AnyPS5's routing (rank 6); where a console plays it is not known. PortGetState of either stops.
- **Cost** (dev PC, `test_audio_out2 --cost`, 274 ports open): the mix runs in Advance, under the
  library's lock; 176 us a grain with 272 playing, 6 us with 8, 1 us with none, of 5333 us; the
  mixer thread's work does not depend on the ports. Not measured on the board.

## Test

`system/test_audio_out2.c`: 274 ports, handles distinct from each other and another context's, slots
2, 254 to 257 and 273 heard alone and all 272 objects at once (control: nothing set is silence); stale and
foreign handles refused; attribute 5's sides; the 275th port, 0x101 object ports, attribute 5 = 3,
types and formats past the seen ones stop. Mutants: 2 (8-bit slot), 3 (no side); by hand, a context
of 0x80 or 0x200 object ports, a destroyed port still found: each fails.

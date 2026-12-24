# libSceTextToSpeech2 specification (title E, 2026-11-25): facts before the design

Scope: the seven libSceTextToSpeech2 calls title E's `eboot.bin` imports (Initialize, Open,
Speak, Cancel, GetSpeechStatus, Close, Terminate). The author decided on 2026-11-24 that Ariel
answers them with a real speech engine, not an error code. This file records what was known
before the design (`sdk/PROPOSAL-text-to-speech.md`, approved 2026-11-25) and, at the end, what
steps 1 and 2 implemented. The library is claimed by title E.

## Sources

- **AnyPS5** `5e58891` `core/libs/prx/libSceTextToSpeech2/Export.cpp:20-58`: every call answers
  `0x8002002D` (EOPNOTSUPP). Its own note (`docs/dev/debt/libSceTextToSpeech2.md:3-10`) calls
  this a silent stub and says the console's error for a missing engine is unknown. Its
  `include/Api.hpp:5-36` gives the signatures and three 64-byte parameter layouts (sizes asserted
  in Export.cpp:13-16). These are AnyPS5's declarations, not from an SDK header (level 3).
  `6c1efc7` has the same Api.hpp.
- **Module id** 0x125 (AnyPS5 `5e58891` `core/libs/prx/libSceSysmodule/ModuleTable.hpp:166`).
- No other reference in `private/references` has the library. Title E's dump has no stand-in
  library for it.
- **Title E's own calls** (eboot.bin, read 2026-11-25, conclusions only). The table below says how
  each one was read.

## How title E calls it

| Call | What the title passes | What it does with the result | How read |
|---|---|---|---|
| Initialize, once, at the platform object's construction, after the user service starts | 64 bytes, zero except @0 u32 0x02000000, @4 u32 0x26c, @8 u64 0xc00 | ignored | directly |
| Open, at start and on a language change | 64 bytes, zero except @0 u32 a language code, @4 u32 1 | ignored; the title's own "open" flag is set before the call | directly |
| Speak | 64 bytes, zero except @0 a UTF-16 text pointer, @8 u32 its length in code units without the NUL, @12 0, @16 the title's 1..100 value, @20 1 | ignored | directly; the length's unit inferred |
| GetSpeechStatus(&status) | a zeroed int32 | the return value ignored; only `status == 0` is tested, as "done speaking" | directly; the meaning inferred |
| Cancel | nothing | handed back to a caller not traced | directly |
| Close, on a language change only, after Cancel when status != 0 | nothing | ignored | directly |
| Terminate, at the platform object's destruction | nothing | ignored | directly |

- **The language codes** come from a table of 17 locale names in the title: ja_JP 0, en_US 1,
  fr_FR 2, es_ES 3, de_DE 4, it_IT 5, nl_NL 6, pt_PT 7, ru_RU 8, ko_KR 9, sv_SE 13, pl_PL 16,
  pt_BR 17, en_GB 18, tr_TR 19, es_MX 20, fr_CA 22. An unknown locale skips Open. That these are
  the system-language numbers is inferred from the values; it is not confirmed by a source.
- **No handle.** Open returns nothing the title keeps, and Speak, Cancel and Close take no
  arguments, so there is one implicit session per process (inferred).
- **@4 and @8 of Initialize** fit AnyPS5's names (thread priority 620, CPU affinity mask 0xc00 =
  cores 10 and 11), inferred. **@16 and @20 of Speak**: AnyPS5 calls them volume and speed. The
  title puts its own 1..100 setting at @16 and 1 at @20, so which one is the rate is unknown.

## What no source gives

- The success values (title E ignores every result, so it does not show them).
- Every non-zero speech status and its meaning. Title E only uses "0 = not speaking".
- The error codes, and what the library does when called in the wrong order.
- The voice types, the ranges of @12, @16 and @20, and the audio format and route.
- Whether Speak returns before the speech ends. Title E polls GetSpeechStatus, which suggests it
  does.

## Ariel's implementation (step 1)

`sdk/PROPOSAL-text-to-speech.md` was approved on 2026-11-25 (1A espeak-ng as a separate process,
2A, 3A). Step 1 is `system/libs/text_to_speech2.c`: the seven calls as a state machine, the engine
behind one internal call (`system/libs/text_to_speech2.h`), tested by
`system/test_text_to_speech2.c` with a fake engine, on the CPU only. The layouts are AnyPS5's
(`include/Api.hpp:5-25`, sizes `Export.cpp:13-16`); the NIDs are the hash of each name
(`tools/ps5scan/ps5scan.py` `nid()`), each equal to the NID title E imports.

How the PS5 solves it: the system reads the text aloud for the title, with one implicit session
per process (above). What Ariel lacks to do the same: any source of the console's answers, and,
until step 2, an engine. So every value below is Ariel's own (3A) or a named stop.

### The states (Ariel's own)

| State | Initialize | Open | Speak | Cancel | GetSpeechStatus | Close | Terminate |
|---|---|---|---|---|---|---|---|
| NONE | -> READY, 0 | stop | stop | stop | stop | stop | stop |
| READY | stop | -> OPEN, 0 | stop | stop | stop | stop | -> NONE, 0 |
| OPEN, idle | stop | stop | starts, speaking, 0 | 0, nothing to do | 0 written, 0 | -> READY, 0 | -> NONE, 0 |
| OPEN, speaking | stop | stop | replaces, 0 | ends it, idle, 0 | 1 written, 0 | stop | cancels, -> NONE, 0 |

Permissive only where title E's sequence needs it: Cancel when idle; Close after Cancel on a
language change, and Open again after Close; Terminate from an open session, since title E closes
only on a language change and terminates at the platform object's destruction. Initialize again
after Terminate is allowed (NONE again). Everything else out of order is a stop: Open before
Initialize, a second Initialize, Open twice, Speak / Cancel / GetSpeechStatus / Close before Open,
Close twice, Close while speaking (title E cancels first; no source says whether Close cancels),
Terminate before Initialize or twice.

Title E calls Initialize before its first Open (board, 2026-12-02: Initialize at the start,
Open about 12700 log lines later). Initialize comes from the platform object's construction; Open
from the speech object's own constructor, reached through a function pointer.

### The values (Ariel's own, 3A)

- Every call answers 0 when it did its work.
- GetSpeechStatus writes 0 when not speaking and 1 while speaking.
- Speak returns before the speech ends: it hands the text to the engine and returns.
- A Speak while speaking cancels the running utterance and starts the new one (replace, not
  queue). Ariel's own: with a queue, the title's "status 0 = done" would wait for every queued
  text, and title E never queues on purpose (it polls 0 before it moves on).
- Initialize: @0 must be 0x02000000, the only version title E passes. @4 (priority 620) and @8
  (affinity 0xc00) are read by nothing in step 1: the engine of step 2 is a separate process.
- Open: the language one of title E's 17 codes, kept for the engine as the code itself; @4 (the
  voice type) must be 1.
- Speak: @0 the UTF-16 text, @8 its length in units, @12 must be 0, @16 the volume
  1..100, @20 the rate, 1 only (normal). The text, length, language, volume and rate go to the
  engine unchanged. A length of 0 speaks nothing: the running utterance is cancelled (as any
  Speak replaces it), the engine is not started, status 0, 0 returned. Title E's Speak wrapper
  passes its converted size with no empty check, so an empty string reaches it (the review of
  2026-11-25).

### The named stops

Each `ariel_stop` names its call and why. Out of order: "called while the library is <state> (it
needs <state>)". A NULL Initialize, Open or Speak parameter, a NULL Speak text, a NULL status
pointer: "no source answer". A value title E never passes (version, language code, voice type,
mode, volume outside 1..100, rate other than 1): "<field> <value> is not a value title E
passes". Step 1's "no engine" stop is gone since step 2 (its stops are listed below).

### The engine call (Ariel's own)

`struct ariel_tts2_engine { start(token, language, text, len, volume, rate); cancel(); }`, set with
`ariel_tts2_set_engine`; the engine reports the end with `ariel_tts2_speech_done(token)` from its
own thread. start copies the text and returns before the speech ends; start and cancel run under
the library's mutex and must not call done themselves. Each utterance has a token, so a done that
arrives after a Cancel or a replacing Speak is ignored. Step 1's production engine stopped the run
at Speak; since step 2 it is espeak-ng (below).

### The test

`system/test_text_to_speech2.c`: title E's sequence, the replace and the late done, the end from
another thread while the title polls, and 31 named stops, each in a forked child that must stop at
the call under test (a stop that comes earlier does not count). `TTS2_MUTATION` 1..22 each break
one rule (a missing stop, a wrong status, the volume and rate swapped, a stale done, no cancel on
replace / Cancel / Terminate, a shortened length, Close not leaving OPEN, an over-strict Cancel or
Terminate); `make -C system check` requires each to fail.

## Ariel's implementation (step 2)

Amendment 1 of `sdk/PROPOSAL-text-to-speech.md` was approved on 2026-12-01 (option (a), the
recommended options 1-7). Step 2 is the engine and the mixing, on the CPU, tested without the real
program; the image's espeak-ng is main's `os/` work.

### The system audio source (`system/libs/system_audio.h`, `.c`)

A ring of 48 kHz float stereo frames, 1 s (48000 frames, 384 KB), with its own mutex, always taken
last, and one condition variable for the producer's waits. The producer is the engine: `begin`
(flush, a new utterance number; refused with no consumer attached), `write` (blocks while full:
the reader stops reading the pipe, espeak-ng blocks on its own write; -1 once the utterance was
flushed), `end`, `wait_drained`, `flush`. The consumer is the audio library holding the SDK port:
`attach` (one consumer; a second is refused and does not get the speech), `detach`, `mix` (adds the
next frames into its block), `drop` (takes them, no block). The consumer starts taking an utterance
once the ring holds 2400 frames (50 ms) or its stream ended; after that every frame asked for and
missing is an underrun, until the stream ended. The audio thread never takes the TTS library's lock.

### The hooks

- libSceAudioOut2 (`system/libs/audio_out2.c`): the context attaches at ContextCreate (:270), with a
  device or paced on the clock, and detaches at ContextDestroy (:298) after `g_lock` is released.
  Push adds the speech into its private grain after the grain is taken or mixed and after `g_lock`
  is released, before the device write (:602); without a device it takes and drops the frames
  before the clock wait (:604).
- libSceAudioOut (`system/libs/audio_out.c`): at Open (:215) a main-mix port (not the pad speaker,
  not vibration) attaches if it took the SDK port, or, when the process has no device (the SDK
  answered "not opened" or "busy" for a 48000 Hz port of a size it takes), if it is the first such
  port paced on the clock (Ariel's own). A clock port refused for another reason (its rate, its size,
  the SDK port held by another port) never takes the speech, since a device may exist. A port that
  takes the SDK port while a clock port holds the speech (a device busy at that port's open, free
  now) is a named stop (:219): the speech would never be heard. Output adds the speech into the converted block after `convert`, outside `g_lock`, with
  the port's output mutex held, before `ariel_audio_out_output` (:328); a clock port drops it
  (:330); a null block carries none. Close detaches (:462).
- A detach while the system is speaking stops the run: "<call>: the audio port went away while the
  system was speaking". A Speak with no consumer stops before the engine starts: "no audio port
  open: the system has no output for the speech".

### The engine (`system/libs/tts2_espeak.c`)

- start (under the TTS library's lock; it never waits): the voice of the amendment's table (fr_CA on
  `fr`, logged once), `ariel_sysaudio_begin`, the text to UTF-8 (a surrogate pair is one code
  point; an unpaired surrogate becomes U+FFFD, Ariel's own), two `O_CLOEXEC` pipes, and
  `espeak-ng --stdout --stdin -b 1 -a 100 -v <voice>` found on PATH with `posix_spawnp` (no fork;
  the child closes every descriptor above 2, starts with an empty signal mask and SIGPIPE at its
  default), then one detached reader thread for the utterance. espeak-ng missing is a named stop
  naming the program and the image.
- The text always ends with a newline: espeak-ng 1.52.0, the image's version (main, 2026-12-01),
  drops the last byte `--stdin` reads (`src/espeak-ng.c:765`, checked by main on the image,
  2026-12-01). A "Can't read dictionary file" line on stderr (text in a script whose language is
  not shipped) is espeak-ng's soft fallback, not a failure: stderr is not read.
- The reader writes the text to the child's stdin (non-blocking, through `poll` with the read of
  stdout, so a long text cannot deadlock the two pipes) and closes it; reads the 44-byte WAV header
  (RIFF / WAVE / `fmt ` of 16 / PCM 1 / 1 channel / 16 bits / 22050 Hz / `data`; anything else is a
  named stop; the data size, a placeholder, is ignored and the stream read to its end); resamples,
  copies mono to both channels with the gain volume / 100 (Speak's @16), and writes the ring. At the
  end of the stream: the descriptors closed, the child reaped (a non-zero exit, or no header, is a
  named stop), the end marked, the drain awaited, a log line (seconds of speech, underruns), and only
  then `ariel_tts2_speech_done(token)`, from the reader, with nothing held.
- cancel (under the TTS library's lock; it never waits on the reader): marks the utterance
  cancelled, SIGKILLs the child, flushes the ring. The reader then sees the end of the pipe or a
  refused ring write, reaps the child and exits without a done. The child is reaped in two steps
  (`waitid` with `WNOWAIT`, the pid cleared under the engine's lock, then `waitpid`), so a cancel
  never signals a reused pid.
- SIGPIPE: nothing in the runtime ignores it (`kernel_socket.c` sends with `MSG_NOSIGNAL`), so the
  reader blocks SIGPIPE in its own thread's mask; a write to a dead child's stdin answers EPIPE, and
  the pending signal is taken with `sigtimedwait` before the thread ends.
- Locks, in order: the TTS library's, the engine's (the current utterance, its pid), the ring's.

### The resampler (Ariel's own values)

Mono 22050 Hz to 48000 Hz, the ratio 320 / 147, a polyphase windowed sinc: 320 phases of 24 taps,
the cutoff at 11025 Hz (the input's Nyquist frequency), a Kaiser window of beta 10 (Kaiser's
beta = 0.1102 (A - 8.7) for about 100 dB), each phase normalized to a DC gain of 1; phase 0 passes
the input sample unchanged. Kaiser's length estimate gives a transition of about 7950 to 14100 Hz.
Measured by the test, over one second of output (integer periods, no window): 1 kHz at +0.00002
dB with everything else 113.5 dB under it; 7 kHz at +0.00009 dB, its images (15050 Hz) and the
rest 101.0 dB under; 10 kHz, in the transition band, at -1.24 dB with its image at 12050 Hz 16.3
dB under (the windowed sinc is antisymmetric about its cutoff: 0.867 and 0.133 of the gain). The
judged bounds: the passband level within 0.01 dB (the design's ripple is about 0.0001 dB), the
rest at least 90 dB under at 1 and 7 kHz (10 dB of margin under the design), and at 10 kHz the
tone within 0.2 dB of -1.24 dB and its image at least 15 dB under. Cost: 24 multiply-adds per output
sample on the reader thread, never on the title's.

### The values that are Ariel's own

The 1 s ring, the 50 ms start threshold, the underrun count; the filter above; the linear gain
volume / 100 with espeak-ng at `-a 100`; the rate @20 (1 only) as espeak-ng's default speed; no
ducking; U+FFFD for an unpaired surrogate; a non-zero exit of espeak-ng, or a stream with no
header, as a named stop; the libSceAudioOut clock consumer only with no device, at 48000 Hz; the
first consumer keeping the speech when two would attach (with no device, the first opened).

### The test

`system/test_tts2_engine.c`, CPU only, through the real `audio_out2.c`, `audio_out.c` and the SDK's
port on a fake ALSA device. The test is its own fake espeak-ng: it links itself into a temporary
folder as `espeak-ng`, first on PATH, and, run under that name, records its arguments, pid and
stdin and writes a WAV stream. 165 checks: the ring (the threshold, the underruns, backpressure
and its resume, the flush releasing a blocked producer, the end and the drain, a detach while
speaking stops); the resampler (above, and the output counts); the engine end to end (Speak
returning while the fake has written nothing; the arguments for each of the 17 voices; the UTF-8
bytes on stdin; the 24000 frames on the device through AudioOut2's Push, and through
libSceAudioOut's Output, equal to the test's own resampling times the gain within one step; status
1 while the ring holds frames; one done, after the drain; the child reaped and no descriptor or
thread left; the clock path with no device ending in 94 grains, through AudioOut2's Push and a
libSceAudioOut main port, while the pad speaker, vibration and 44100 Hz ports and a port of a size
the SDK refuses with a device present never take the speech; a cancel killing and reaping the child
with no done; a replace; an espeak-ng that reads 4 KB and closes its stdin while the reader has
200000 bytes left, the writer meeting EPIPE without a SIGPIPE, judged in a forked child that must
end normally); the named stops in forked children (no port, the AudioOut2 context or the
libSceAudioOut port gone while speaking, a port taking the SDK port while a clock port holds the
speech, a stereo and a 44100 Hz WAV, a stream with no header, espeak-ng exiting with status 3,
espeak-ng missing). `SPEECH_MUTATION` 1..17 each break one rule (Push or Output not adding the
speech, the done before the drain, a 4-tap filter, the threshold ignored, no underrun count, no
backpressure, no stop on a detach while speaking, a cancel that does not kill, no gain, an unpaired
surrogate as CESU-8, the header not checked, en_GB on the US voice, the AudioOut2 clock path not
taking the speech, SIGPIPE not blocked in the reader, a libSceAudioOut clock port not taking it, a
clock port attached whatever the SDK answered); `make -C system check` requires each to fail.

### Open

- Two threads pushing one AudioOut2 context at once (the amendment allows it: each takes its own
  grain) each take the speech's next frames under the ring's lock, so the speech's frames can reach
  the device in the other order than they were taken; not seen with title E (FMOD pushes from one
  thread), not handled.
- The image: espeak-ng and its voices (main's `os/`); which of the 17 voices the image's build
  ships is checked there (`espeak-ng --voices`).
- Step 3, the board (2026-12-02, the author, image from main of 2026-12-01 20:15, `ariel-run` hot-swapped from
  the 2026-12-01 20:33 commit; title E from the launcher to its main menu and beyond, then Home): **PASS**. 60
  utterances, all voice `en-us`, volume 100; 7 ran to their end (1.15 to 2.73 s of speech each),
  53 were cancelled by the title (a new menu focus cancels the one speaking), 0 frames short (no
  ring underrun) in any of them; no stop, no "no audio port open" (FMOD's AudioOut2 context and
  port exist long before the first Speak). The author heard the speech over the title's sound. The
  title speaks from its first menu on its own: before the first Speak it read only the system
  parameters 1 (the language) and 208 (0, a value one PS5 answered, meaning unknown) and no
  accessibility call; the author turned the speech off in the title's own options, after which
  it did not speak again. Whether a PS5 with its default settings speaks there too: no source.
  The title calls Cancel at a high rate while idle (beyond the 256 logged calls; each is two
  locks and a ring flush). Title E's audio is libSceAudioOut2, through FMOD (amendment 1,
  "Facts"). Not judged on the board: the latency from Speak to sound (the log has no time stamps
  per line) and the speech's level against the title's beyond "audible".
- Not measured: every answer above; whether @20 is the rate (the title passes 1 there and its
  setting at @16); the language codes' meaning (inferred).
- The title's call to Cancel was not traced to its caller.

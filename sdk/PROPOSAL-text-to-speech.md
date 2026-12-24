# Proposal: the system's speech engine for libSceTextToSpeech2 (2026-11-25)

Status: **approved 2026-11-25** (the author: "Vamos seguir com o espeak-ng conforme as
recomendações. Ele é melhor que não ter o recurso. Aprovo as alterações na proposta, prossiga":
1A as amended below, 2A, 3A). Amendment 1 (the mixing hook, step 2): **approved 2026-12-01**
(the author: "prossiga", the recommended options 1-7). Step 2, the `os/` part (main, 2026-12-01):
**done, review PASS**: eSpeak NG 1.52.0 in the image (`os/br2-external/package/ariel-espeak-ng`, the
16 voices' data, QEMU judgement 19) and in `ariel-dev:f44` (Fedora's 1.52.0-3.fc44); see "The
engine's output" for what 1.52.0 changes. Step 2, the runtime part (title E, 2026-12-01): built,
review PASS (`research/libSceTextToSpeech2-spec.md`, "Ariel's implementation (step 2)"). Step 3,
the board (2026-12-02, the author): **PASS**, title E spoke its menu, 60 utterances, no underrun,
no stop (the spec's "Ariel's implementation (step 2)", last part). Written by the title E track, which holds the libSceTextToSpeech2
claim. The author decided on 2026-11-24 that Ariel answers with a real
engine. This proposal covers how.

## Why

Title E imports seven libSceTextToSpeech2 calls (Initialize, Open, Speak, Cancel,
GetSpeechStatus, Close, Terminate). On a PS5 the system reads text aloud for the title. The facts
are in `research/libSceTextToSpeech2-spec.md`: AnyPS5's layouts (level 3), title E's calls (read
from its eboot), and the list of values no source gives.

## Facts

- Title E ignores every return value. It tests only `status == 0` from GetSpeechStatus, as "done
  speaking" (spec, "How title E calls it"). It polls that status after Speak, so Speak returns
  before the speech ends.
- There is one implicit session per process: no handle is passed (spec).
- Title E's language codes: 17 locales, from ja_JP 0 to fr_CA 22 (spec).
- Ariel's audio: one SDK audio port per process on a raw ALSA device, opened exclusively
  (`sdk/include/ariel/audio.h:21, 32-33`, decision 3A of `sdk/PROPOSAL-audio.md`). The SDK audio
  layer does not mix: the mixing points are in the runtime's libraries. libSceAudioOut2 mixes the
  context's ports into that one port (`system/libs/audio_out2.c:13-19`, `mix_grain` :474-513, Push
  :549-601); libSceAudioOut gives it to the first main-mix port and converts that port's blocks
  (`system/libs/audio_out.c:14-20`, :172-185, :214-243). Nothing else in the process can open a
  second port. (Corrected 2026-11-25 with Amendment 1: the first text named the SDK audio layer as
  the mixing point.)
- On a PS5 the system mixes its own sounds with the title's output. How the PS5 does this for
  speech is not documented in any source here.

## 1. The engine

- **1A. espeak-ng, run as a separate process.** It has a voice for each of title E's 17
  languages. It is small (a program and its voice data, a few MB, to be measured when the image is
  built), synthesizes on the CPU quickly, and its voice sounds robotic. Its quality differs by
  language: Japanese reads kana but handles kanji poorly, so the Japanese voice exists but reads
  much of the text badly. espeak-ng is GPL-3.0 and Ariel is MIT (`LICENSE`, `THIRD-PARTY.md`),
  so it is not linked into `ariel-run`: the runtime starts it as its own program and exchanges
  text and PCM through a pipe, the way the image already ships other GPL programs beside Ariel's
  own. This is the usual reading of the GPL, not legal advice. The engine sits behind one
  internal call, so 1B can replace it per language later. Whether the image's Buildroot version
  packages it must be checked; if it does not, the image adds it (main's `os/` work).
  (Amendment of 2026-11-25, approved with the proposal: the first draft linked it into the
  runtime.)
- **1B. Piper (neural voices).** Its voices sound much closer to a console's. It needs ONNX
  Runtime and one model per language, about 60 MB each. Not every one of the 17 languages has a
  model (to be checked per language). It costs more CPU, alongside a running title.
- **1C. Flite.** Small, but English only: it cannot answer 16 of the 17 languages.

## 2. Where the speech is heard

- **2A. Mixed into the title's own port, in the runtime.** The engine's PCM, resampled to 48 kHz
  stereo, is added at the runtime's mixing point (`system/libs/audio_out2.c`, or
  `system/libs/audio_out.c` for a libSceAudioOut title: Amendment 1; the first text said "the SDK
  audio layer"), so it is heard with the title's sound through the one device, as the system mixes
  on a console. If no port is open when
  Speak is called, that is a named stop until a case needs it.
- **2B. A system-wide mixer in the launcher** that every process's audio goes through. It is the
  general form, but it changes the audio contract of every title and the launcher. It is too large
  for one library.

## 3. The values no source gives

- **3A. Ariel's own and named.** Every call returns 0 when it did its work. GetSpeechStatus writes
  0 when not speaking and 1 while speaking: title E only tells 0 from non-zero. A call out of order
  (Speak before Open, for example) is a named stop, never a made-up error code. Language codes
  outside title E's 17 are a named stop. @16 is used as the volume (1..100) and @20 as the rate
  (1 = normal), as AnyPS5 names them. Each of these is listed as Ariel's own in the spec.
- **3B. Wait for a source** (a console measurement): the library stays a named stop, and title E
  stops at Initialize.

## Steps

1. The library's state machine (Initialize / Open / Speak / status / Cancel / Close / Terminate),
   with the engine behind one internal call and a test that uses a fake engine, CPU only.
2. The engine (1A, a separate process) in the image, its pipe from the runtime, and the mixing
   (2A), tested on the dev container with a WAV capture. The mixing touches the runtime's audio
   libraries (`system/libs/audio_out2.c`, `audio_out.c`; its shape is Amendment 1) and the image
   touches `os/` (main's, decided 2026-11-25): coordinated with the main session first.
3. The board, with the author: title E speaking a menu.

## To decide

1. The engine: **1A**, as a separate process (decided 2026-11-25). It is the only option with a
   voice for all of title E's languages today, and it is cheap. 1B can follow later for the
   voices it has.
2. The output: **2A** (decided 2026-11-25).
3. The values: **3A** (decided 2026-11-25).

## Amendment 1: the mixing hook (step 2)

Status: **approved 2026-12-01** (the author: "prossiga": the recommended options 1-7, (a), the
named stop, the linear gain, no ducking, the buffering, the voice table, title E claims
libSceAudioOut2 and libSceAudioOut). Proposed 2026-11-25. The author decided on 2026-11-25 that
main does `os/` (espeak-ng and its voices in the image) and that title E proposes the shape of the
hook that mixes the speech into what the title hears, before anyone implements it, preferring a
hook at the runtime's mixing point over a change to the `sdk/` API. This amendment covers the
hook, the case of a libSceAudioOut title, the case with no audio port, the volume, ducking, the
buffering, and the 17 voices.

### Facts

**libSceAudioOut2** (`system/libs/audio_out2.c`):
- One context per process holds the SDK port, opened as float stereo at 48000 Hz with a block of
  one grain (:13-14, :47, :228-234, :246-248). The grain is the title's `num_grains` (256 when it
  passes 0, AnyPS5's default) and must be a block the SDK port takes (:48, :224-226). A grain is
  `grain * 2` interleaved floats (:237, :558).
- `mix_grain` (:474-513) sums the oldest buffer of every port, folded to stereo, into a grain,
  under the library's one mutex `g_lock` (:127). Advance calls it into the queue of completed
  grains (:519-537, the call :532); Push takes the oldest completed grain, or mixes one itself when
  the title did not advance (:564-570), then releases `g_lock` (:575) and writes the grain, a
  private `malloc` buffer (:559), to the SDK port, which blocks until the device takes it
  (:577-582). Push is the title's audio clock (:17-19).
- Without a device the context still opens and Push keeps time on the clock, nothing heard
  (:249-251, :584-595).
- If the title stops pushing, nothing reaches the device: no code in the library writes on its
  own. Advance without Push stops the run after 16 grains (:528-531).
- Threads: Push runs on the title's thread that calls it (title D pushes from its own audio thread,
  :609-611). Nothing stops two threads pushing at once; each takes its own grain under `g_lock`.

**libSceAudioOut** (`system/libs/audio_out.c`):
- The first port of a type that plays in the main mix (not the pad speaker, not vibration) takes
  the SDK port, opened as float stereo with the port's length and rate (:14-20, :172-185). The SDK
  port takes 48000 Hz only (`sdk/include/ariel/audio.h:22`), so that port's block is 48 kHz.
- Output converts the title's block into the port's float stereo `block` under `g_lock`
  (:264-265, `convert` :214-243), then writes it to the SDK port outside `g_lock`, with the port's
  own output mutex `g_out[handle - 1]` held (:254, :289-294).
- Every other port, and every port when the SDK port is taken or refused, is paced on the clock
  and not heard (:17-19, :268-279, :295-297). A null block writes nothing (:290;
  `sdk/include/ariel/audio.h:14-15`).

**The SDK port**: one per process, opened exclusively; a second open answers "port full"
(`sdk/include/ariel/audio.h:21, 32-33`). The launcher closes its own port around a title
(`docs/DECISIONS.md:44`, audio 3A), so the device is free while a title runs. Float samples are
clamped to [-1, 1] when converted to the device's S16 (`audio.h:41-43`). The device holds
`ARIEL_AUDIO_PERIODS` periods of one block, 4 by default (`audio.h:28-30, 86`): 21.3 ms with a
256-frame grain.

**Title E's audio**: title E's own `eboot.bin` imports neither libSceAudioOut nor
libSceAudioOut2. Its audio library, FMOD (`libfmod.prx`, shipped in the title's package), imports
12 libSceAudioOut2 functions (Initialize, UserCreate / Destroy, ContextResetParam / QueryMemory /
Create / Destroy, PortCreate / Destroy / SetAttributes, ContextAdvance, ContextPush) and nothing
from libSceAudioOut; no other module of the package imports either library. Read with
`tools/ps5scan/ps5scan.py imports` on each module and `names --lib libSceAudioOut2` with
`system/libs/audio_out2.c` as the candidates (2026-11-25, conclusions only). So title E is an
AudioOut2 title that advances and pushes; its grain is not read (ContextCreate prints it, :222).
Whether FMOD's context exists before the title's first Speak is **not known**: the order of FMOD's
initialization and the speech object's construction was not read, and title E has not run on the
board this far. The board run of step 3 shows it.

**The engine's output** (espeak-ng, `github.com/espeak-ng/espeak-ng` at `ee9fa7cc`, read
2026-11-25):
- `--stdout` writes a WAV stream to stdout (`src/espeak-ng.1.ronn:100-101`): a 44-byte header
  with PCM format 1, 1 channel, 16 bits (`src/espeak-ng.c:209-243`, the header bytes :212-214),
  the rate written from the voice's sample-rate event (:240, :272-275), then the samples as
  `short` (:298). The header's data size is a placeholder (0x7ffff000, :214), since stdout cannot
  be rewound (:250).
- The rate is 22050 Hz by default (`src/libespeak-ng/speech.c:382`, "default sample rate 22050
  Hz"); only an MBROLA voice sets another (`src/libespeak-ng/voices.c:690-705`, 16000), and Ariel
  ships no MBROLA voice. So the engine produces mono S16 at 22050 Hz, and the hook needs 48 kHz
  stereo: a resampler by 320/147 and the mono channel copied to both sides.
- `--stdin` reads the text until the end of the stream (`espeak-ng.1.ronn:23-24`); `-b 1` UTF-8
  input (:71-72); `-a` amplitude 0..200, default 100 (:37-38); `-s` speed, default 175 words a
  minute (:57-58); `-v` the voice (:60).
- **The version shipped** (main, 2026-12-01): the image and `ariel-dev:f44` run the release 1.52.0
  (2024-12-12, Fedora 44's), which `ee9fa7cc` follows by 642 commits (GitHub's compare
  `1.52.0...ee9fa7cc`: ahead 642, behind 0). In 1.52.0 the header code (`OpenWavFile`,
  `src/espeak-ng.c:209-244`) and the 22050 Hz default (`speech.c:363`) are the same. One
  difference matters to the runtime: 1.52.0's `--stdin` drops the last byte it reads
  (`src/espeak-ng.c:764-766`, `p_text[ix-1] = 0`; `ee9fa7cc` writes `p_text[ix] = 0`). Seen on the
  image's build and in `ariel-dev`: `printf 'hello x'` reads "hello", `printf 'hello x\n'` reads
  "hello x" (`-q -x`). So the runtime ends each text with a newline.

**The engine seam** (`system/libs/text_to_speech2.h:8-20`): `start` copies the text and returns
before the speech ends; `start` and `cancel` run under the library's mutex and must not call
`ariel_tts2_speech_done` nor wait on the thread that calls it; the done comes from the engine's own
thread. Speak passes volume 1..100 and rate 1 only (`text_to_speech2.c:79-85`).

**The PS5**: on a console the system mixes its own sounds with the title's output; the console
mixes a context's ports itself (`audio_out2.c:6-11`, AnyPS5, level 3). How it mixes speech, at
what level, and whether it lowers the title under it are not documented in any source here.

### The options

- **(a) A system source, an internal runtime interface in `system/libs/`** (a new
  `system_audio.h` / `.c`, Ariel's own, not `sdk/`). The TTS engine's reader thread writes the
  speech, already 48 kHz float stereo at its volume, into a bounded ring; the one consumer that
  holds the SDK port adds the ring's next frames into its block just before the device write:
  - libSceAudioOut2: in Push, after the grain is taken or mixed (:564-570) and after `g_lock` is
    released (:575), before the device write or the clock wait (:577). The grain is Push's private
    buffer, so the add needs no AudioOut2 lock. Each grain that reaches the output carries the
    speech once, whether the title advanced it or Push mixed it.
  - libSceAudioOut: in Output, on the port that holds the SDK port, after `convert` and outside
    `g_lock`, before `ariel_audio_out_output` (:288-290), with the port's output mutex held. A null
    block carries no speech (nothing is written).
  - Without a device (AudioOut2's clock, :584-595; a libSceAudioOut main-mix port paced on the
    clock) the consumer still takes the frames and drops them, so the speech ends on the title's
    clock and its done arrives, as everything else on that run is unheard.
  - Ordering: the ring has its own lock, taken last; the consumer never holds it while calling out.
    The end of an utterance is seen by the engine's reader thread (end of the pipe, ring drained),
    which calls `ariel_tts2_speech_done`; the audio thread never takes the TTS library's lock.
    Cancel flushes the ring and kills the engine process without waiting on the reader thread
    (`text_to_speech2.h:15-19`).
  - PS5 alignment: the closest. The speech is a system-owned source mixed at the output stage, the
    console's own mixer; the title's ports, port count, port states and queue level are untouched.
    Cost: one small file and about five lines in each audio library; per grain, `2 * grain` float
    additions on the title's audio thread (not measured; 512 at the default grain). The resampling
    runs on the reader thread, never on the title's.
- **(b) The speech as a hidden extra AudioOut2 port.** The TTS library creates a port on the
  title's context and sets one buffer per grain. PS5 alignment: worse. It is visible to the title
  (it counts against `max_ports`, :340; `empty_grains`, :481-483), it is mixed at Advance, up to the
  queue depth ahead of the output, and it reaches into AudioOut2's port table. It does not cover a
  libSceAudioOut title at all: a second mechanism would be needed there. Cost: similar code, more
  coupling.
- **(c) The TTS library opens the SDK port itself when the title has none.** It answers the
  no-port case only. The SDK port is exclusive (`audio.h:21`): while the speech holds it, the
  title's own ContextCreate or Open gets no device, and the title runs unheard for its whole run
  (`audio_out2.c:249-251`, `audio_out.c:17-19`). Closing the port after each utterance drains it
  (`audio.h:18`) and still races a title that opens its audio meanwhile. PS5 alignment: none, a
  console has no such hand-over. Cost: a race in every title that speaks before it opens audio.

### The case with no audio port

The approved 2A: a Speak with no port open is a named stop until a case needs it. With (a) the
system source knows whether a consumer is attached, so Speak stops naming "no audio port open:
the system has no output for the speech" before the engine starts. Whether title E meets it is
not known (above); the board run of step 3 shows it. A consumer that goes away while the system is
speaking (AudioOut2's ContextDestroy, libSceAudioOut's Close of the port holding the SDK port)
is a named stop too, for the same reason. A title that keeps its context but stops pushing holds
the speech where it is, with status 1, until it pushes again (Ariel's: the speech follows the
title's audio clock, a deviation, since a console's system output does not depend on the title).

If a case needs it later, the general answer is 2B (a system mixer in the launcher, every
process's audio through it), not (c).

### The volume, ducking and buffering (Ariel's own)

- **Volume**: Speak's @16, 1..100, is a linear gain `v / 100` applied by the reader thread as it
  writes the ring, fixed per utterance; espeak-ng runs at its default amplitude (`-a 100`). The
  sum with the title is clamped by the SDK's conversion (`audio.h:41-43`): a loud title and the
  speech can clip; Ariel has no mastering stage (`audio_out2.c:743-748`). The rate @20 (1 only)
  is espeak-ng's default speed. No source gives the console's volume curve.
- **Ducking**: no source says whether the PS5 lowers the title's sound while it speaks.
  Recommended: no ducking, nothing invented; a fixed duck can follow if a console measurement
  shows one.
- **Buffering**: one espeak-ng process per utterance, the text on stdin, the WAV on stdout; the
  end of the stream is the end of the speech. The reader thread reads the header (and stops the
  run on a format other than mono S16 at 22050 Hz, which it does not resample), resamples to 48
  kHz with a polyphase windowed-sinc filter (its length set by a test that measures the image
  level in a WAV capture), and writes the ring. The ring holds 1 s (384 KB of float stereo); when
  it is full the reader stops reading the pipe, so espeak-ng blocks on its write and the memory
  stays bounded. The consumer starts taking an utterance when the ring holds 50 ms or the stream
  ended (a start threshold, to be set from the board), and adds what it has when the ring runs
  short (counted, printed at the end like the other audio counters). Latency from Speak to sound:
  the process start and the first synthesized chunk (not measured), the threshold, at most one
  grain to the next Push, and the device's periods (21.3 ms at a 256-frame grain). Where the data
  lives: the ring and the reader thread are in the title's process, under the title, as the
  library is.

### The 17 voices

Title E's codes (`research/libSceTextToSpeech2-spec.md`, "The language codes") against espeak-ng's
list (`docs/languages.md` and `espeak-ng-data/lang/`, at `ee9fa7cc`). The voice is passed with
`-v`.

| Code | Locale | espeak-ng voice | Source | Note |
|---|---|---|---|---|
| 0 | ja_JP | `ja` | languages.md:74 | kana only (footnote 4, :164): kanji read badly |
| 1 | en_US | `en-us` | languages.md:40; lang/gmw/en-US:2 | |
| 2 | fr_FR | `fr` | languages.md:54; lang/roa/fr:2-3 (fr-fr) | |
| 3 | es_ES | `es` | languages.md:130 | |
| 4 | de_DE | `de` | languages.md:59 | |
| 5 | it_IT | `it` | languages.md:73 | |
| 6 | nl_NL | `nl` | languages.md:39 | |
| 7 | pt_PT | `pt` | languages.md:113; lang/roa/pt:2-3 (pt-pt) | |
| 8 | ru_RU | `ru` | languages.md:118 | |
| 9 | ko_KR | `ko` | languages.md:77; lang/ko:2 | |
| 13 | sv_SE | `sv` | languages.md:133 | |
| 16 | pl_PL | `pl` | languages.md:107 | |
| 17 | pt_BR | `pt-br` | languages.md:108 | |
| 18 | en_GB | `en` | languages.md:41 (British); lang/gmw/en:2 (en-gb) | |
| 19 | tr_TR | `tr` | languages.md:140 | |
| 20 | es_MX | `es-419` | languages.md:131; lang/roa/es-419:3 (`language es-mx 6`) | Latin American Spanish, which espeak-ng lists for es-mx; not a Mexican voice |
| 22 | fr_CA | `fr` | no Canadian French in languages.md:53-55 nor `lang/roa` (fr, fr-BE, fr-CH) | **fallback**: France's French |

Which of these the image's espeak-ng build ships is main's `os/` work to check (`espeak-ng
--voices`, `languages.md:6`).

### Recommendation

**(a)**: a system source in `system/libs/`, added at AudioOut2's Push and at libSceAudioOut's
Output on the port that holds the SDK port, outside both libraries' locks. It is the console's
shape (the system mixes its own sound at the output, the title's view unchanged), it covers both
audio libraries with one interface, and it keeps the SDK API as it is. The no-port case stays the
approved named stop; (c) is rejected (it takes the title's exclusive port). Volume as a linear
gain, no ducking, the buffering above, the 17 voices in the table.

### To decide

1. The hook: **(a)**, a system source in `system/libs/`, at AudioOut2's Push and libSceAudioOut's
   Output (recommended), or (b), or (c).
2. No port at Speak, or the port gone while speaking: **a named stop** (recommended, as 2A), or
   (c).
3. The volume: **a linear gain `v / 100`, espeak-ng at its default amplitude** (recommended), or
   espeak-ng's `-a`.
4. Ducking: **none** until a source shows the console's (recommended), or a fixed duck.
5. The buffering: **one process per utterance, a 1 s ring, a 50 ms start threshold to be set on
   the board** (recommended).
6. The voices: **the table above**, fr_CA on France's French as a named fallback (recommended).
7. Who implements the hook: libSceAudioOut2 and libSceAudioOut are landed on main and held by no
   track (`tools/claims.py list`); recommended: title E claims both for this step and lands them
   with the engine, coordinated with main, which does `os/`.

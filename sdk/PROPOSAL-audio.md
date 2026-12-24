# Proposal: audio out in the PS5's port model, on the kernel's ALSA PCM (2026-11-06)

Status: **approved 2026-11-06** ("prossiga": the recommended options 1A, 2A, 3A with PipeWire
handed over by `pw-reserve` in the plans, 4, 5A, 6). Step 0 (the board survey, no screen, no
sudo) is done and points 3 to 5 are written from it. It is the fourth and last part
of the MVP slice of Phase 7 (`docs/ROADMAP.md`, section 2a), after input
(`sdk/PROPOSAL-input.md`), the launcher (`sdk/PROPOSAL-launcher.md`) and the title launch
(`sdk/PROPOSAL-title-launch.md`).

**Step 1 done 2026-11-06** (`shell/README.md`, "Audio out"): `sdk/include/ariel/audio.h`,
`sdk/src/audio.c`; `audio_test` 0 failures, 6/6 controls. **One detail fixed in the
implementation:** the substream keeps the `O_NONBLOCK` it was opened with, so the library clears
it on the file and the open's `PREPARE` copies the file's flags into the substream
(`pcm_native.c` `snd_pcm_prepare()` -> `snd_pcm_pre_prepare()`; the writes read
`substream->f_flags`, `pcm_lib.c`). The rate is judged only without an underrun: the
`PREPARE` that clears one sets `hw_ptr` back to 0 on the stopped stream (`pcm_lib.c`
`snd_pcm_lib_ioctl_reset()`), so that window counts only the frames after it.

**Step 2 done 2026-11-06** (`tests/plans/shell-audio.tests`, `20261106-072208-phase7-audio`, 5/5,
the author listening: yes to all four questions): the device at 47999.77-47999.97 Hz (-0.0001
to -0.0005 %), 0 underruns at 4 and at 2 periods over 60 s, left / right right, float mono,
the stall control counted (1 underrun, one gap heard), the mute control silent.

**Step 3 done 2026-11-06** (`shell/launcher/sound.h`; `tests/plans/shell-kms.tests`,
`20261106-080348-phase7-kms`, 3/3, heard): the launcher's audio thread, a beep per menu move, the
port closed around each title and opened after it: 3 opens, 0 underruns, 30 of 30 beeps begun
and played; the mute control silent. The two open points of step 3: PipeWire and WirePlumber
still run in the runner's `kms` mode, the node idle (no holder); the DP audio plays after the
launcher's own modeset. **The proposal is done.**

## What is needed

The launcher and every title play sound. On the PS5 a title does not see a sound card. It opens
an audio out port for a user, with a block length, a rate and a sample format fixed at open, and
hands the port one block at a time; the call blocks until the port can take the next block, so
the output call is the title's audio clock. The system mixes the ports and owns the device.
Ariel needs the same call shape on Linux, with the board's own sound device as the first device,
and the MVP's check is a tone.

## Facts from the sources

| Fact | Level, source |
|---|---|
| The audio out library's calls: `sceAudioOutInit()`; `sceAudioOutOpen(user_id, type, index, len, freq, param)` returns a handle (> 0) or an error; `sceAudioOutOutput(handle, ptr)`; `sceAudioOutOutputs(param[], num)` (several ports in one call, `{handle, ptr}` pairs); `sceAudioOutSetVolume(handle, flag, vol[])`; `sceAudioOutGetPortState(handle, state)`; `sceAudioOutClose(handle)` | 3, Kyty `4733b7e`, `source/emulator/src/Libs/LibAudio.cpp` (the entry points and their NIDs), `source/emulator/src/Audio.cpp`. Kyty runs PS4 and PS5 titles; which titles import which call was not checked |
| `len` is the number of sample frames in one block; `freq` the rate in Hz; `param` the format: 0 S16 mono, 1 S16 stereo, 2 S16 8 channels, 3 float mono, 4 float stereo, 5 float 8 channels, 6 S16 8 channels "Std", 7 float 8 channels "Std" (the Std layouts swap channel pairs 4-5 and 6-7 in the volume table) | 3, Kyty `AudioOutOpen()`, `Audio::Format`, `Audio::AudioOutSetVolume()` |
| Kyty accepts `user_id` 255 or 1, `type` 0, 1, 3 or 4, `index` 0. `GetPortState` reports `output` 1 for types 0-2, 0 for 3 and 127, 4 for type 4. Kyty gives no names for the types | 3, Kyty `AudioOutOpen()`, `AudioOutGetPortState()` |
| `Output` blocks until one block time (`len / freq`) has passed since the port's last output, then returns `len`; `Outputs` waits for the slowest port of the list. A null `ptr` does not wait (Kyty's reading: a flush) | 3, Kyty `Audio::AudioOutOutputs()` |
| **Kyty plays no sound.** It only sleeps the block time ("Audio output is not yet implemented, so simulate audio delay"); volume is stored, not applied | 3, Kyty `Audio::AudioOutOutputs()` comment |
| Up to 32 out ports at once (Kyty's table); the handle is the slot + 1 | 3, Kyty `Audio::OUT_PORTS_MAX`, `Audio::Id` |
| Volume: one value per channel, chosen by the bits of `flag`; Kyty's value at open is 32768 for each channel | 3, Kyty `Audio::AudioOutOpen()`, `AudioOutSetVolume()` |
| Error codes: `0x80260001` not opened, `...02` busy, `...03` invalid port, `...04` invalid pointer, `...05` port full, `...06` invalid size, `...07` invalid format, `...08` invalid sample freq, `...09` invalid volume, `...0A` invalid port type | 3, Kyty `include/Emulator/Libs/Errno.h` |
| The ALSA PCM ABI: a playback substream is `/dev/snd/pcmC<card>D<device>p`; `SNDRV_PCM_IOCTL_HW_PARAMS` (`'A'` 0x11) takes masks (`ACCESS`, `FORMAT`) and intervals (`CHANNELS`, `RATE`, `PERIOD_SIZE`, `PERIODS`, `BUFFER_SIZE`, ...); `SW_PARAMS` 0x13, `PREPARE` 0x40, `START` 0x42, `DROP` 0x43, `DRAIN` 0x44, `WRITEI_FRAMES` 0x50 (`struct snd_xferi`), `STATUS` 0x20, `DELAY` 0x21; `SNDRV_PCM_ACCESS_RW_INTERLEAVED` 3, `SNDRV_PCM_FORMAT_S16_LE` 2, `FLOAT_LE` 14; protocol 2.0.18 | 1, `include/uapi/sound/asound.h` (kernel-headers 7.2.4 in `ariel-dev`) |
| `HW_PARAMS` refines the request against the hardware, then fixes each parameter still open to its first allowed value; after it, `start_threshold` is 1, `stop_threshold` the buffer size, `avail_min` the period size | 1, `sound/core/pcm_native.c` `snd_pcm_hw_params()`, `snd_pcm_hw_params_choose()` (master, 7.4-rc1, read 2026-11-06; the board runs 7.2.11) |
| `WRITEI_FRAMES` on a blocking file waits until the buffer has room (`wait_for_avail()`); with `O_NONBLOCK` it returns `-EAGAIN`. A buffer that ran empty puts the stream in `XRUN`, and every later write returns `-EPIPE` until `PREPARE` | 1, `sound/core/pcm_lib.c` `__snd_pcm_lib_xfer()`, `pcm_accessible_state()` |
| Opening a substream already in use waits for it to be released; with `O_NONBLOCK` the open returns `-EBUSY` | 1, `sound/core/pcm_native.c` `snd_pcm_open()` |
| An HDMI / DP PCM limits rates, formats and channels to the sink's ELD when the ELD is valid, and refuses the open (`-ENODEV`) when nothing is left | 1, `sound/hda/codecs/hdmi/hdmi.c` `hdmi_pcm_open()` (`static_hdmi_pcm` off by default) |
| The board has one sound card: the GPU's HDA function (`01:00.1`, `1002:13ff`, `snd_hda_intel`, codec "ATI R6xx HDMI" `0x1002aa01`) with two playback PCMs, `hw:0,3` (pin 0x03, the monitor on DP-1: "LG ULTRAWIDE", ELD valid, LPCM 2 channels, 32 / 44.1 / 48 kHz, 16 / 20 / 24 bits) and `hw:0,7` (pin 0x05, nothing connected). No USB or analog device. `hw:0,3` accepts RW or MMAP interleaved, S16_LE or S32_LE, 2 channels, 32000-48000 Hz, periods of 16-524288 frames, 2-32 periods. PipeWire holds `hw:0,3` while its sink plays (S32_LE, period 1024, buffer 32768) and closes it when the sink is idle; WirePlumber owns the D-Bus reservation `org.freedesktop.ReserveDevice1.Audio0`; the user has an ACL on the nodes with the session active | 1, the board, survey of 2026-11-06 (`docs/BOARD-FACTS/sound-titles-image.md`, "Sound devices") |

## Ariel call to the PS5 counterpart (level 3 names)

| Ariel (`sdk/include/ariel/audio.h`, new) | Counterpart |
|---|---|
| `ariel_audio_out_open(type, index, len, freq, format)` -> handle, `ariel_audio_out_close()` | `sceAudioOutOpen(user, type, index, len, freq, param)` (no users on Ariel yet) |
| `ariel_audio_out_output(handle, ptr)` | `sceAudioOutOutput()` |
| `ariel_audio_out_outputs(params, num)` | `sceAudioOutOutputs()` (later, point 3) |
| `ariel_audio_out_set_volume(handle, flag, vol)` | `sceAudioOutSetVolume()` |
| `ariel_audio_out_get_port_state(handle, state)` | `sceAudioOutGetPortState()` (plus Ariel's underrun count, point 6) |
| `ARIEL_AUDIO_OUT_FORMAT_*` 0..7, `ARIEL_AUDIO_OUT_ERROR_*` | the `param` values and error codes above, the same numbers |

## Options

### 1. The shape of the API

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | The PS5's: open a port with `len`, `freq` and a format; `output` hands one block of `len` frames and blocks until the port takes it, returning `len`; the same format numbers and error codes | A converted title's calls map one to one; the title's audio loop keeps its own pacing (the blocking output is its clock). The title never sees ALSA, a card number or a period size | Ariel translates to the device itself: format conversion and the device's own buffer (point 4) |
| B | Hand the title an ALSA PCM (a thin `snd_pcm_*` wrapper) | Less code | Every title deals with hw_params, periods and xruns; a PS5 title would need a translation layer: the abstraction the design criterion refuses |
| C | SDL2 audio, PulseAudio or PipeWire | Device choice and mixing for free | A sound server in the path, a different model, latency the title does not own; the project definition (`PROJECT.md`, Phase 7) already says ALSA without PulseAudio / PipeWire |

### 2. How the library talks to the device

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | The kernel's PCM ioctls on `/dev/snd/pcmC<c>D<d>p` directly (`HW_PARAMS` with every parameter pinned to one value, `SW_PARAMS`, `PREPARE`, blocking `WRITEI_FRAMES`, `STATUS`), from `asound.h` alone | The same stance as the SDK's PM4 path: Ariel says exactly what the device gets, nothing chosen behind it; no new library on the board or the Phase 6 image; every value is a uapi constant, checkable on the CPU against a fake device | Ariel writes the `snd_pcm_hw_params` masks and intervals itself (about 100 lines); no `alsa-lib` conveniences |
| B | `alsa-lib` (`libasound`) on the `hw:` device | The standard client, well tested; `snd_pcm_set_params()` in one call | A new dependency (not in `ariel-dev`; would be installed); its `default` device goes to PipeWire on Bazzite, so the code must insist on `hw:`; it chooses parameters the call did not name |

### 3. Ports, mixing and who owns the device

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended for the MVP) | The library in each process opens the device itself, opened with `O_NONBLOCK` so a busy device is an error (`ARIEL_AUDIO_OUT_ERROR_BUSY`) and not a hang (`pcm_native.c` above), then switched to blocking writes. **One port per process**: a second open returns port full. The launcher closes its port before it starts a title and opens it again when the title ends, as it hands over the display | Small, no IPC; the API does not change when B comes | Not the PS5's mixing: the launcher's sounds and the title's never play together, and a title gets one port. A known deviation in `docs/PS5-ALIGNMENT.md` |
| B | A system audio service owns the device and mixes the ports; titles write blocks into shared memory | The PS5's structure: the system owns the device, ports are mixed, `Outputs` over several ports makes sense | A daemon, a protocol, a real-time mixing thread before there is a second client; better on the Phase 6 image |
| C | A as above, but the library mixes up to N ports of one process into the device block | `Outputs` and several ports per title now | Still no system sounds over a title; mixing to test before anything needs it |

**PipeWire on Bazzite (option A).** The library never talks to PipeWire or D-Bus: it opens the
node and gets busy if PipeWire holds it. The test plans take the device from PipeWire with the
standard reservation, `pw-reserve -n Audio0 -r` (WirePlumber releases the node and takes it back
when the reservation ends), instead of stopping PipeWire: stopping the user units in the survey
worked, but gamescope's PipeWire client did not come back. Whether PipeWire still runs in the
runner's `kms` mode (`systemctl isolate multi-user.target`; the user has no linger) is not
known: step 3 records it. The Phase 6 image has no PipeWire, and the system owns the device.

### 4. The device's format and buffer

- Rate: the port's `freq` must equal the device rate, **48000** (A); anything else returns
  invalid sample freq. Kyty does not say which rates the PS5 takes, so this is Ariel's limit,
  stated in `audio.h`. No resampler.
- The device runs one fixed format, pinned in `HW_PARAMS`: interleaved RW access, S16_LE,
  2 channels, 48000 Hz, **period = the port's `len`**, **4 periods**. The library converts the
  port's format into it (float to S16 with clamping to [-1, 1], mono duplicated to both channels;
  the 8-channel formats refused with invalid format: the sink takes 2 channels and `hw:0,3`
  refines to 2 only) and applies the volume in the same pass. S16 rather than PipeWire's S32:
  the sink's ELD takes 16-bit LPCM, the port formats carry 16 bits or a float the library
  quantizes anyway, and it is half the bytes.
- Every value is inside what `hw:0,3` refines to (step 0): S16_LE, 2 channels, 48000, a period
  of 256 frames in [16, 524288], 4 periods in [2, 32]. A port `len` outside [16, 524288] or not
  a multiple of 16 is refused with invalid size (Ariel's limit; the PS5's set of lengths is not
  in Kyty).
- Why 4 periods: `output` must block on the device's own clock, not a timer (Kyty's sleep). With
  a blocking write and a buffer of N periods, the call returns when the block's last frame is
  in the buffer, which is then full, so the latency is at most N * `len` / 48000 s: with `len`
  256 that is 21.3 ms for N 4, 10.7 ms for N 2. Kyty's pacing (one block time between calls)
  says nothing about the PS5's queue depth. N 2 leaves the least slack against a late process on
  Bazzite's ordinary kernel; N 4 is the start, and step 2 counts underruns at N 2 and N 4 so the
  number is measured, not chosen.
- Uncertain on this board: whether amdgpu (DC) enables the DP audio stream after a modeset done
  by the launcher or a title (a lessee) instead of gamescope. It is checked in step 3, not
  assumed.

### 5. Which device

The board has one candidate, `hw:0,3` (the monitor on DP-1); `hw:0,7` has no sink. Who names it:

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | The system chooses the device: the launcher's config names it (`audio = 0,3`), and the launcher passes it to the title as `ARIEL_AUDIO_DEVICE=0,3`, as it passes the display in `ARIEL_DISPLAY_FD`; without the variable (a title run by hand) the library opens `0,3`, the default named in `audio.h`, and prints which device it took | The PS5's split: the system decides the output, the title opens "the main port" (type 0, index 0) and never names a device; no guessing in the library | One more line in the config and the environment |
| B | The library scans `/proc/asound/card*/eld#*` and takes the first PCM with `monitor_present 1` and `eld_valid 1` | Follows a monitor change by itself | A text format of `/proc` parsed in every title; picks a device behind the system's back |

### 6. Underruns and close

- An underrun (`-EPIPE` on write): the library calls `PREPARE`, writes the block again and adds
  1 to an underrun counter in the port state (an Ariel field after the PS5 layout's fields, like
  the pad's). The title is not told otherwise: on the PS5 the system hides it.
- `close`: `DRAIN` (the queued blocks play out), then close the file. A title that dies loses
  at most the queued blocks; the kernel releases the substream with the file.

## Steps and checks

0. **The board survey, no screen, no sudo. Done 2026-11-06**: `aplay -l`, `/proc/asound`, the
   codec and both ELDs, `/dev/snd` and its ACLs, the holders (`fuser`), PipeWire / WirePlumber,
   and the refinement of both PCMs (`aplay --dump-hw-params`, the format refused before any
   sample was played; `hw:0,3` with PipeWire's user units stopped for a few seconds, then
   started again). Results in `docs/BOARD-FACTS/sound-titles-image.md`, "Sound devices"; points 3 to 5 written
   from them.
1. **CPU** (`make -C sdk`, a new `shell/audio_test` in `ariel-dev`): the ioctl layer is a table
   of functions, so the test runs against a fake device that records each ioctl and plays the
   kernel's state machine (OPEN, PREPARED, RUNNING, XRUN). Checks: the `HW_PARAMS` request has
   every mask and interval pinned to the point 4 values, with the uapi constants; S16 and float
   ports, mono and stereo, give the expected device frames; volume 32768 is unity and 16384
   halves; `output` returns `len` after the fake device took exactly `len` frames; `-EPIPE`
   gives one `PREPARE`, the block written again and the counter at 1; a busy device gives the
   busy error. Controls, each seen failing: left and right swapped, float not clamped (1.5
   wraps), a pinned interval left open, an underrun without `PREPARE`, a second port allowed.
2. **The board, no screen, no sudo** (the user's ACL on the node is enough with the session
   active; the device taken with `pw-reserve -n Audio0 -r` for the run; the author listens at
   the monitor): `tone` plays 440 Hz on the left for 2 s, then on the right for 2 s, then 60 s on both, at
   N 4 and N 2. Objective: the device's `hw_ptr` from `STATUS` advances 48000 frames per second
   within the measured tolerance (its derivation from `CLOCK_MONOTONIC` and the 60 s window in
   `docs/BOARD-FACTS.md`), `output` returns at a mean of `len` / 48000 s, and the underrun count
   at each N. Visual-type answer from the author: heard, left then right, no clicks.
3. **The launcher** (the kms plan, the author runs): a short tone on each menu move, the port
   closed before a title starts and opened again after it ends. Recorded there: whether
   PipeWire still holds the node in the `kms` mode, and whether the DP audio plays after the
   launcher's own modeset (point 4). Then `docs/PS5-ALIGNMENT.md`
   (the call rows, 3A as a deviation), `shell/README.md`, `docs/ROADMAP.md` (the slice done).

## To decide

1. API shape: **A** (the PS5's port model, the same format numbers and error codes)?
2. Device access: **A** (the kernel's PCM ioctls, no `alsa-lib`) or B (`alsa-lib` on `hw:`)?
3. Ports: **A** for the MVP (one port per process, the device opened by the library, the
   launcher closing its port around a title), B on the Phase 6 image? On Bazzite, PipeWire
   handed over by `pw-reserve` in the plans, never by the library?
4. The device format: 48000 only, S16 stereo on the device, period = `len` (16..524288, a
   multiple of 16), 4 periods to start and N measured in step 2?
5. Which device: **A** (the system's config, `0,3`, passed as `ARIEL_AUDIO_DEVICE`)?
6. Underruns hidden and counted; `DRAIN` on close?

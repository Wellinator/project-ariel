# libSceVoiceQoS specification (Part III, title C, 2026-11-11)

Scope: the 12 libSceVoiceQoS functions title C imports, as Ariel supplies them
(`system/libs/voice_qos.c`). The library carries voice chat between players: one local endpoint
(the user's headset input and output), remote endpoints (other players) and connections between
them, with encoded voice moved by `ReadPacket` / `WritePacket`. Class B of the coverage table
(`docs/DECISIONS.md`, 2026-11-09): voice over the network. The NP is offline and the user signed
out (the author's decisions, 2026-11-07 and 2026-11-10), so no remote peer ever exists.

What the library does locally works: its lifecycle, the local endpoint's two ports, the remote
endpoint and connection slots, the volume and mute attributes. Packets, the device attributes
and the cases the source leaves open stop the run with the call's name.

## Sources

None of them was measured on a PS5 by this project. Evidence levels per `docs/PS5-ALIGNMENT.md`,
"When the sources disagree".

- **AnyPS5** `6c1efc7` (`core/libs/prx/libSceVoiceQoS/Export.cpp`, its note
  `docs/dev/debt/libSceVoiceQoS.md`): the note says the console's 11.00 module was read for
  Init's arguments and errors, the endpoint and connection rules and End, and its 4.03 module
  for the selector table of `GetLocalEndpointAttribute`. Level 4 (a third party's reading of the
  module). GPL-2.0: read, no code copied.
- **AnyPS5** `core/libs/prx/libSceVoice/Export.cpp` and `docs/dev/debt/libSceVoice.md`: the
  ports a local endpoint owns (libSceVoice device ports), their volume and mute, and that an input
  device port exists with no device bound (`sceVoiceDeviceInCustomerData` answers 0x804E0803 for
  one, firmware 13.42 run under an emulator). Level 4-5.
- **shadPS4** `4788f0b`: has libSceVoice only, no libSceVoiceQoS. No second source.
- **Title C's eboot.bin**: the call sites, read statically (below).

## Values

Error codes (AnyPS5 Export.cpp, from the 11.00 module): `0x804E0901` not initialised,
`0x804E0902` invalid argument, `0x804E0905` already initialised, `0x804E0907` limit.

Init accepts only a non-null memory block of exactly `0x40000` bytes and the app types
`0x20000000` (game: 7 remote endpoints, 7 connections) and `0x10000000` (15 and 15).

## The functions

The order of the checks, for every function but Init: initialised, then the arguments.

- **Init** `(mem, size, app_type)`: already initialised -> 0x804E0905; a null block, another
  size or another app type -> 0x804E0902. On the console it also initialises and starts
  libSceVoice with the caller's block (Init calls `sceVoiceInit(.., 100)` and `sceVoiceStart`,
  the note). Ariel touches no byte of the block (deviation below).
- **End**: clears every endpoint and connection, returns 0; the library is uninitialised again.
- **CreateLocalEndpoint** `(out id, user, device in, device out)`: null -> 0x804E0902; user -1
  or a second local endpoint -> `*id = -1` and 0x804E0907; else id 0. The endpoint owns an input
  device port and an output device port, volume 1.0, not muted. No headset is needed for the
  ports to exist.
- **DeleteLocalEndpoint** `(id)`: an id other than 0, or no local endpoint -> 0x804E0902.
- **CreateRemoteEndpoint** `(out id)`: the lowest free slot from 0; full -> `*id = -1` and
  0x804E0907. Released slots are reused. No port is created.
- **DeleteRemoteEndpoint** `(id)`: an unknown id -> 0x804E0902; else the slot is freed and the
  first connection to it goes too.
- **Connect** `(out id, local, remote)`: null, local not 0, remote out of range -> 0x804E0902;
  then the lowest free connection slot, or `*id = -1` and 0x804E0907. An endpoint in range that
  was never created **stops the run**: AnyPS5 leaves it open (it throws).
- **Disconnect** `(id)`: out of range -> 0x804E0902; an unused slot in range succeeds.
- **SetLocalEndpointAttribute** `(local, selector, value, size)`: 0 input volume (float, 4
  bytes), 1 input mute (1 byte), 2 output volume, 3 output mute. Null, local not 0, a selector
  outside 0-3, the wrong size or no local endpoint -> 0x804E0902. A volume that is not finite
  **stops the run** (AnyPS5 stores 0.0 for it without naming a source).
- **GetLocalEndpointAttribute** `(local, selector, value, size)`: the sizes of selectors 0-8 are
  4, 1, 4, 1, -, 1, 4, -, 2 (the 4.03 module); 4, 7, anything past 8, the wrong size, null,
  local not 0 or no local endpoint -> 0x804E0902. Selectors 0-3 read the ports. Selectors 5, 6
  and 8 are libSceVoice port attributes 1001, 1002 and 1003 of a device port: no source gives
  their value with no device bound, so they **stop the run**.
- **ReadPacket / WritePacket** `(connection, buffer, in/out size)`: null buffer or size, or a
  connection not in use -> 0x804E0902. On a connection in use they **stop the run**: AnyPS5
  answers "no packet" / "all accepted" without a source (its note lists both as silent stubs).
  Offline no connection can be made to a real peer, so this is reached only if a title connects
  locally.

## Title C's calls

Read statically (`eboot.bin`):

- `+0x6802a80`: loads sysmodule 0x1b, allocates 0x40000 bytes, calls
  `Init(block, 0x40000, 0x20000000)` at `+0x6802b00`. On an error it logs it and returns false
  (voice chat off); on 0 it sets its "initialised" flag. End (`+0x6802c22`) runs only with that
  flag, and logs an error result.
- CreateLocalEndpoint at `+0x6800779` (devices 0 and 0), remote endpoints at `+0x6800811` and
  `+0x680111e`, Connect at `+0x68008b8` and `+0x68012e4`, the deletes at `+0x6800b51`,
  `+0x6800bce`, `+0x6800e43`, Disconnect at `+0x6802533`: a chat session manager.
- Attributes: Set selector 1 (input mute, 1 byte) at `+0x6803d9f` and `+0x6803ebf`; Get
  selector 1 at `+0x6801686` and selector 5 (1 byte) at `+0x6804952`.
- ReadPacket at `+0x68016be`, WritePacket at `+0x680152b`.

## On the board

`20261111-163027-system` (headless `run-c`, PASS, 1 s): C calls Init with its block, gets 0
(7 slots); none of the other eleven is called. C goes on and stops at libSceNet
`sceNetGetMacAddress` (`eboot.bin+0x1955c`).

## Deviation

On the console Init also initialises libSceVoice, so a title that called `sceVoiceInit` itself
afterwards would get libSceVoice's "already initialised" (the note). Ariel has no libSceVoice
(none of the four titles imports it) and keeps the two ports inside libSceVoiceQoS. Recorded in
`docs/PS5-ALIGNMENT.md`.

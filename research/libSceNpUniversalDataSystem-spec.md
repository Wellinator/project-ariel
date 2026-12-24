# libSceNpUniversalDataSystem specification (Part III step 5, 2026-11-07)

Scope: the libSceNpUniversalDataSystem (UDS) functions title A's `PSN.prx` imports (39), as Ariel
supplies them (`system/libs/np_uds.c`). UDS is the PS5's event channel: a title builds named events
out of property objects and arrays and posts them; the system turns them into activity progress,
statistics and trophy unlocks. Trophy events are the names `_UnlockTrophy` and
`_UpdateTrophyProgress` with an Int32 `_trophy_id` (AnyPS5 `include/UdsEvent.hpp`).

Rank (`docs/PS5-ALIGNMENT.md`, "When the sources disagree"; stated 2026-11-13, C5): rank 6, AnyPS5
alone, for every answer here.

Sources, evidence level 3 per `docs/PS5-ALIGNMENT.md`: **AnyPS5** `6c1efc7`
(`core/libs/prx/libSceNpUniversalDataSystem`: `src/Event.cpp`, `EventPropertyObject.cpp`,
`EventPropertyArray.cpp`, `UdsEvent.cpp`, `Context.cpp`, `Handle.cpp`, `System.cpp`; error codes in
`src/NpUniversalDataSystem.hpp`; `NpUniversalDataSystemInitParam` in `core/libs/SceTypes.hpp:1559`;
its note `docs/dev/debt/libSceNpUniversalDataSystem.md`). Kyty `4733b7e` has none of these
functions. Nothing here was measured on a PS5, by this project or (for the event text and size)
by AnyPS5.

The NP is offline (the author's decision, 2026-11-07): a posted event goes to the log (the first
64 in full). A context keeps its owner, the user and service label (AnyPS5 `src/Context.cpp`;
destroyed, its owner is forgotten; Ariel keeps 16 live contexts, AnyPS5 a map). Trophy events
(AnyPS5 `src/UdsEvent.cpp` `RecognizeTrophyEvent`, `src/Event.cpp` `post`), since 2026-11-13:

- `_UnlockTrophy` posted to a live context, its `_trophy_id` an Int32 and not negative: the trophy
  unlocks through libSceNpTrophy2's store for the context's owner
  (`research/libSceNpTrophy2-spec.md`, "The trophy store"). With no `_trophy_id`, one that is not
  an Int32 or is negative, or a context not created or destroyed, the event is ignored with a
  `[uds] ignored` line. The post answers 0 either way.
- `_UpdateTrophyProgress` and every other event, posted to a live context: its properties
  flattened to paths (an object's keys joined with `.`, AnyPS5 `UdsEvent.cpp` `flatten`,
  `StatEvent`) go to the title's statistics rules (`uds/udsNN.ucp`) for the context's owner
  (`research/libSceNpTrophy2-spec.md`, "Statistics"). A context not created: nothing (AnyPS5
  `post`). The first 64 such events are still logged in full.

Error codes: `0x80553102` invalid argument, `0x8055310D` invalid event name, `0x80553114` invalid
key, `0x80553115` null value, `0x80553116` null event, `0x80553119` null object, `0x8055311A` null
array.

## The event model (AnyPS5's)

- An object is an ordered list of keys; setting a key again replaces its value in place. An array
  appends. Values: Int32, UInt32, Int64, UInt64, Float32, Float64, Bool, String, Binary, Object,
  Array.
- Setting an object or array value, and CreateEvent's property object, store a deep copy; the
  pointer handed back (`valuePtr`, `propPtr`) is the stored copy, valid while its parent lives, and
  later changes to the source do not reach the copy.
- Destroying a property object or array frees only one the title created; a stored copy belongs to
  its parent (AnyPS5's registry ignores it).

## Functions

- `Initialize({size, poolSize})`: a size other than 16 or a null parameter stops the run (AnyPS5
  throws; the console's answer is not known). `Terminate` 0. `GetMemoryStat`: the pool size given,
  nothing in use (AnyPS5 reports all zero; Ariel's events live in host memory, not in a pool).
- `CreateContext(&ctx, user, serviceLabel, options)`: ids from 1; `DestroyContext`,
  `RegisterContext` 0. `CreateHandle`: always 1 (a handle has no state); `DestroyHandle` 0.
- `CreateEvent(name, prop, &event, &propPtr)`: an empty or null name `0x8055310D`, a null event
  output `0x80553102`. `DestroyEvent` 0 (ignores what it did not create). `PostEvent(ctx, handle,
  event, options)`: logged; a null event or one the library did not create stops the run.
- `EventToString(event, buf, size, &length)`: a null event `0x80553116`; a null buffer needs a
  length output (`0x80553102`). The text is AnyPS5's `DebugString`: `{"eventName": ...,
  "properties": {...}}` with four-space indents, a comma after every entry, integers tagged
  `(Int32)` etc., reals with six significant digits tagged `(Float32)` / `(Float64)`, strings
  quoted unescaped, binary as upper-case hex tagged `(Binary)`. Truncated to `size - 1` and
  terminated; the length is the full text's.
- `EventEstimateSize(event, &size)`: a null event `0x80553116`, a null size `0x80553102`; the size
  is AnyPS5's MessagePack count of `{"eventName": name, "properties": {...}}` (fixmap/fixstr
  headers below 16 entries / 32 bytes, 5 bytes for 32-bit numbers, 9 for 64-bit, binary with a
  2-byte header below 256 bytes).
- Object setters: a null object `0x80553119`, an empty or null key `0x80553114`, a null string or
  binary value `0x80553115`. Array setters: a null array `0x8055311A`, a null string or binary
  `0x80553115`. SetObject / SetArray with a null value store an empty one.

## Test (`system/test_np_uds.c`, 55 checks, in `make -C system check`)

Initialize and the memory statistics; contexts from 1; handle 1; each argument check; an event
built from an object with every value kind, a replaced key, an array changed after its copy (the
change absent), a child object changed through its stored pointer, a key added through `propPtr`
after the source was destroyed; the full `EventToString` text compared line by line, the length
query and truncation; the MessagePack size against a count by hand; a posted event; an
`_UnlockTrophy` reaching the store with its context's owner (two owners), and not reaching it
with a negative id, an id that is not an Int32, no id, a context not created and a destroyed one;
the posted event reaching the statistics rules once with its owner, its name and every property
flattened (an unsigned, a string, a bool, a real, a UInt64 at its maximum, binary, an array, a
negative Int32 in a child object as `sub.n`), not for a context not created, and no
`_UnlockTrophy` reaching them. Control: a key set on the source object after CreateEvent must not
appear in the event; against the code before the statistics step, 6 checks fail, as they must.

## On the board

- `20261107-205846-system` (`run-a`): PSN.prx initialises UDS with a 0x40000 pool, the title opens
  `resources.assets`, and PSN.prx stops at libSceNpTrophy2 `sUXGfNMalIo` (name not known) from
  `PSN.prx+0x26947`.

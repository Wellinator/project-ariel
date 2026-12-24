# libSceMouse: a stub for now (Part III, 2026-11-07)

Status: **stub, "no mouse connected"**, by the author's decision (2026-11-07: a stub now, documented,
no full specification yet). Code: `system/libs/mouse.c`; board-free checks in `system/test_pad`
(the mouse section).

## What the titles import

Title A's executable imports four libSceMouse functions; title B none (`ps5scan.imported()`
over both titles' folders):

| Function | NID | Signature (AnyPS5) |
|---|---|---|
| sceMouseInit | `Qs0wWulgl7U` | `int sceMouseInit(void)` |
| sceMouseOpen | `RaqxZIf6DvE` | `int sceMouseOpen(int userId, int32_t type, int32_t index, const SceMouseOpenParam* param)` |
| sceMouseClose | `cAnT0Rw-IwU` | `int sceMouseClose(int32_t handle)` |
| sceMouseRead | `x8qnXqh-tiM` | `int sceMouseRead(int32_t handle, SceMouseData* data, int32_t num)` |

Title A calls `sceMouseInit` right after `scePadInit` and its `sceSysmoduleLoadModule(0xa9)`
(run `20261107-160755-system`, `eboot.bin+0x16a8303`).

## Sources

Evidence level 3 (`docs/PS5-ALIGNMENT.md`), read, not copied: AnyPS5 commit `6c1efc7`,
`core/libs/prx/libSceMouse/Export.cpp:10-24`, `include/mouse_structs.h:8-55`,
`src/mouse_impl.cpp:127-230`, `core/libs/SceTypes.hpp:1220-1230`. Kyty `4733b7e` has no
libSceMouse. Nothing here was run on a PS5.

## Facts used

- **Error codes** (`mouse_structs.h:25-29`): INVALID_ARG `0x80df0001`, INVALID_HANDLE
  `0x80df0003`, ALREADY_OPENED `0x80df0004`, NOT_INITIALIZED `0x80df0005` (and NO_HANDLE
  `0x80df0008`, not used by these four).
- **One mouse, handle 1**, a queue of 64 records (`MOUSE_HANDLE`, `MOUSE_MAX_DATA_NUM`).
- **`SceMouseData`**, 40 bytes: `uint64 timestamp` (process time, µs), `bool connected` at 8,
  `uint32 buttons` at 12, `int32 x, y, wheel, tilt` at 16..31, 8 reserved
  (`mouse_structs.h:43-52` asserts the offsets). `SceMouseOpenParam`: 8 bytes, a behaviour flag
  byte whose only valid bit is `0x1` ("merged").
- **The checks, in AnyPS5's order:** every call returns NOT_INITIALIZED before `sceMouseInit`.
  Open: user < 0, type != 0, index != 0 or an unknown behaviour bit -> INVALID_ARG; a second open
  -> ALREADY_OPENED; else handle 1, and one record is queued with the open time and the connected
  flag. Close and Read: a handle other than 1, or not open -> INVALID_HANDLE; Read with null
  `data`, `num <= 0` or `num > 64` -> INVALID_ARG. Read returns the number of queued records
  (0 when none: unlike `scePadRead`, it does not repeat the latest).

## What the stub does

The same checks, in the same order. The board has no mouse for a title (the "Mouse" node `event2`
is the gamepad dongle's second interface, `docs/BOARD-FACTS/input-and-display.md`, "Input devices"), so:

- open succeeds and queues one record: timestamp = process time at open, `connected` = 0,
  everything else 0 (AnyPS5 queues it with its own flag, `connected` true by default);
- the first read returns that record; every later read returns 0 records;
- close works as AnyPS5's.

## Not done (when a title needs a mouse)

- A real mouse on evdev (relative motion, buttons, wheel), behind an SDK input proposal like the
  pad's (`sdk/PROPOSAL-input.md`): an SDK API change, so a proposal first.
- The rest of libSceMouse (absolute position, extension config, hand type, pointer speed); title A
  does not import them.
- Whether the PS5 reports `connected` = 0 in the open record with no mouse, or queues nothing: not
  measured, in neither source.

# libSceRudp specification (title I, 2026-12-24)

Scope: the three calls title I makes at start-up, as Ariel supplies them (`system/libs/rudp.c`). libSceRudp is the
console's reliable transport over UDP sockets between players. Title I imports 13 functions; the other 10 are met
only online and stay traps. The names were confirmed by hashing (`tools/ps5scan/ps5scan.py` `nid()`).

**Class B** (offline, `docs/DECISIONS.md` 2026-12-24), since the PlayStation Network is signed out on Ariel, so there
is never a peer to be given, and making a context still traps. (The network itself is real since 2026-11-13.)

**Sources.** Title I's executable, read statically (rank 2), and nothing else: no document of the repository
describes this library. So there is **no source for any error code, limit or default**, and none is given.

## What title I does

`0x18f8360`, reached with no condition after `sceNetCtlInit`:

1. `sceSysmoduleLoadModule(0x21)`;
2. `0x18f83aa` `sceRudpInit(0x42dedc0, 0x400)`: a static buffer of 1 KiB;
3. `0x18f83c0` `sceRudpSetEventHandler(0x18f85d0, 0)`;
4. `0x18f83d7` `sceRudpEnableInternalIOThread(0x4000, 500)`: by the values and the name, a stack size and a priority.

A negative answer is logged with its value, the rest is skipped and -1 is returned to a caller that ignores it. No
answer is used otherwise. The handler acts on event 2 only ("Socket %d released", its second argument) and
returns 0. The title makes contexts later, online: `sceRudpCreateContext`, `SetOption`, then `sceRudpBind`.

## Behaviour

| Function | Answer | Strength |
|---|---|---|
| `sceRudpInit(void *pool, int size)` | 0; the pool and size kept, the pool's bytes untouched | success is not negative: rank 2; exactly 0: convention |
| `sceRudpSetEventHandler(handler, arg)` | 0; both kept, a later call replaces them; never called, as there is no context to raise an event | the same; the replacement is inference |
| `sceRudpEnableInternalIOThread(stack, priority)` | 0; the request kept and logged; **no thread is made** | the same |

**The start promises nothing false.** With no context there is no socket to read, nothing to resend and no event to
deliver. The first call that needs any of it, `sceRudpCreateContext`, is a trap that stops by name.

**The thread.** Whether the console makes it inside this call is not known. The call hands back no id, and a thread
with no context to serve would do nothing the title can see through this library. Making an idle one would add only
its appearance. Whoever implements contexts makes the thread then, from the kept stack size and priority. A
deviation: `docs/PS5-ALIGNMENT.md`.

**Stops by name**, since no source gives the console's answer: an Init with no pool or a size not above 0; a second
Init (`sceRudpEnd` is not provided); either of the other two before Init; a second `EnableInternalIOThread`.

## Test

`system/test_rudp.c`: 13 checks: title I's start with its values, what is kept, the pool untouched, no event, and
the five stops. Controls, `RUDP_MUTATION`, each failing one check: 1 a second Init answered; 2 the handler dropped;
3 a second `EnableInternalIOThread` answered.

## Open

- Every error code, the least pool size and the limits of the stack size and priority.
- `sceRudpEnd`, which title I calls at its shut-down (`0x18f8739`), is one of the 10 traps: a clean exit stops there.
- Not run on the board yet.

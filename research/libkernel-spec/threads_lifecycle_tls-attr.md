# libkernel spec: threads, the attribute object

Part of [threads_lifecycle_tls.md](threads_lifecycle_tls.md) (the index).

## Functions

### scePthreadAttrDestroy

- **Signature**: `int scePthreadAttrDestroy(PthreadAttr *attr)`.
- **PS5**: frees the object, writes null into the slot.
- **Errors**: EINVAL for a null pointer or null handle (measured: also an uninitialised one).
- **Ariel**: validate the handle against Ariel's set of live attribute objects (an uninitialised
  slot holds garbage), free, clear.
- **Sources**: AnyPS5 `Pthread/src/Attr.cpp:37-41,68-75`, `docs/dev/debt/libkernel.md:107`; Kyty
  `Pthread.cpp:920-936`.

### scePthreadAttrGet

- **Signature**: `int scePthreadAttrGet(Pthread thread, PthreadAttr *attr)` (`*attr` an initialised attribute).
- **PS5**: fills the attribute from the thread: stack address and size, detach state, current
  priority and policy, inherit flag, affinity. Measured (AnyPS5 note): an inheriting thread
  reports inherit 4 with the creator's policy and priority, an explicit one 0 with the
  attribute's; a thread made from a fresh attribute reports policy 1, inherit 4, priority 700.
  `libc.prx` likely reads the stack bounds from it.
- **Errors**: EINVAL for a null thread, null `attr` or null `*attr`; ESRCH for a thread that is not
  live (AnyPS5 notes a title that relies on ESRCH, `0x80020003`, for an ended thread).
- **Ariel**: copy the recorded fields; the stack is the region the title asked for (Ariel's
  margin excluded); for the main thread, the Linux stack from `pthread_getattr_np`.
- **Sources**: AnyPS5 `Attr.cpp:118-134`, `docs/dev/debt/libkernel.md:109,239`; Kyty
  `Pthread.cpp:938-948` (copies the thread's attribute; no ESRCH).

### scePthreadAttrGetaffinity

- **Signature**: `int scePthreadAttrGetaffinity(const PthreadAttr *attr, KernelCpumask *mask)`.
- **PS5**: the attribute's mask (default 0x1FFF).
- **Errors**: EINVAL for a null attribute; a null `mask` crashed the console (AnyPS5 throws; Kyty EINVAL).
- **Ariel**: store the mask; EINVAL for null `mask` too.
- **Sources**: AnyPS5 `Attr.cpp:136-141`, `debt/libkernel.md:107`; Kyty `Pthread.cpp:950-962`.

### scePthreadAttrGetdetachstate

- **Signature**: `int scePthreadAttrGetdetachstate(const PthreadAttr *attr, int *state)`.
- **PS5**: 0 joinable, 1 detached.
- **Errors**: EINVAL for a null attribute or null `state` (measured).
- **Ariel**: as modelled.
- **Sources**: AnyPS5 `Attr.cpp:143-147`; Kyty `Pthread.cpp:964-985`.

### scePthreadAttrGetschedparam

- **Signature**: `int scePthreadAttrGetschedparam(const PthreadAttr *attr, KernelSchedParam *param)`.
- **PS5**: the attribute's priority.
- **Errors**: EINVAL for a null attribute or `param` (measured).
- **Ariel**: the recorded PS5 priority (not a Linux value).
- **Sources**: AnyPS5 `Attr.cpp:161-167`; Kyty `Pthread.cpp:1031-1058` (maps its Windows priority
  back to 767 / 700 / 256; the NID is not registered in Kyty).

### scePthreadAttrInit

- **Signature**: `int scePthreadAttrInit(PthreadAttr *attr)`.
- **PS5**: allocates an attribute: stack 64 KiB on the console (AnyPS5 1 MiB), joinable,
  priority 700, policy 1, inherit 4, affinity 0x1FFF (not explicit), guard 0x1000.
- **Errors**: ENOMEM; a null `attr` crashed the console.
- **Ariel**: allocate an Ariel attribute object with those values, the stack size reported as
  64 KiB (the PS5 value); Ariel's own stack margin is added at creation, not here.
- **Sources**: AnyPS5 `Attr.cpp:53-66`, `Pthread.hpp:115-128`, `debt/libkernel.md:107`; Kyty
  `Pthread.cpp:888-918` (affinity 0x7f, the PS4's; stack from the host's `pthread_attr_init`).

### scePthreadAttrSetaffinity

- **Signature**: `int scePthreadAttrSetaffinity(PthreadAttr *attr, KernelCpumask mask)`.
- **PS5**: stores any mask (measured: any accepted), marks it explicit; a thread created from an
  attribute without an explicit mask inherits its creator's.
- **Errors**: EINVAL for a null attribute.
- **Ariel**: as modelled; the mask is applied to Linux at creation.
- **Sources**: AnyPS5 `Attr.cpp:194-199`, `Thread.cpp:566-570` (inheritance); Kyty `Pthread.cpp:1141-1153`.

### scePthreadAttrSetdetachstate

- **Signature**: `int scePthreadAttrSetdetachstate(PthreadAttr *attr, int state)`.
- **PS5**: 0 or 1.
- **Errors**: EINVAL for a null attribute or another value (measured).
- **Ariel**: as modelled; mapped to `PTHREAD_CREATE_DETACHED` / `JOINABLE` by name at creation.
- **Sources**: AnyPS5 `Attr.cpp:77-83`; Kyty `Pthread.cpp:1155-1170` (aborts on another value).

### scePthreadAttrSetinheritsched

- **Signature**: `int scePthreadAttrSetinheritsched(PthreadAttr *attr, int inherit)`.
- **PS5**: 0 explicit (use the attribute's policy and priority), 4 inherit the creator's.
- **Errors**: EINVAL null attribute; ENOTSUP (`0x8002002D`) for another value (measured).
- **Ariel**: as modelled; affects only the recorded priority and policy.
- **Sources**: AnyPS5 `Attr.cpp:208-216`, `Thread.cpp:571-577`; Kyty `Pthread.cpp:1198-1222`.

### scePthreadAttrSetschedparam

- **Signature**: `int scePthreadAttrSetschedparam(PthreadAttr *attr, const KernelSchedParam *param)`.
- **PS5**: stores the priority.
- **Errors**: EINVAL null attribute; ENOTSUP for a null `param` or a priority outside 256..767 (measured).
- **Ariel**: record only.
- **Sources**: AnyPS5 `Attr.cpp:85-97`, `debt/libkernel.md:107`; Kyty `Pthread.cpp:1224-1252`
  (EINVAL for null; maps <= 478 to Windows +2, >= 733 to -2).

### scePthreadAttrSetschedpolicy

- **Signature**: `int scePthreadAttrSetschedpolicy(PthreadAttr *attr, int policy)`.
- **PS5**: 1 (FIFO) or 3 (RR).
- **Errors**: EINVAL null attribute; ENOTSUP for another value (measured).
- **Ariel**: record only (no Linux real-time policy).
- **Sources**: AnyPS5 `Attr.cpp:218-225`; Kyty `Pthread.cpp:1254-1272` (stores, host `SCHED_OTHER`).

### scePthreadAttrSetstacksize

- **Signature**: `int scePthreadAttrSetstacksize(PthreadAttr *attr, size_t size)`.
- **PS5**: stores the size.
- **Errors**: EINVAL null attribute or size < 16384 (measured).
- **Ariel**: as modelled.
- **Sources**: AnyPS5 `Attr.cpp:99-109`; Kyty `Pthread.cpp:1314-1330` (EINVAL only for 0).

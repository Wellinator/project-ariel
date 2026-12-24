# Proposal: the payload loader on port 9021 (2026-11-22)

Status: **deferred by the author on 2026-11-22** ("um passo grande e que agrega pouco valor,
documente tudo para que façamos isso futuramente"): nothing here is decided or implemented; the
options and the recommendation stand as written, for the day it is taken up
(`docs/DECISIONS.md`, "Open"; `TODO/part3-title-h-installs.md`, title H). To take it up again: read the facts' sources
at their current commits first (the SDK and the store move), then "To decide". Asked by the author on 2026-11-22, after
title H (the open-source homebrew store) offered its own update on the board and answered "The
update helper couldn't be started. Is the payload loader running?" (run
`20261122-103317-shell-kms`): "write the proposal so that we can update, or use these resources,
in an official way". Part III, title H; `TODO/part3-title-h-installs.md` already names it ("a proposal after the
sockets").

## Why

A homebrew app on a jailbroken PS5 cannot do everything from inside its own process: `/app0` is
read only, its file writes are throttled, and it runs in a sandbox. For those jobs it carries
small helper programs ("payloads") and sends them to the jailbreak's ELF loader, a service on
TCP port 9021 that starts each one as a new process outside the sandbox. Ariel has no such
service, so:

- H cannot update itself (no fallback in its source);
- H's `unregister` and `reclaim` jobs have no fallback either;
- any other homebrew that ships a payload stops at the same place.

The store itself, the catalogue and the installs work today without it.

## Facts

Sources: `github.com/ps5-payload-dev/elfldr` master `569a642` (2026-11-19);
`github.com/ps5-payload-dev/sdk` master `4122b71` (v0.50; H pins v0.42, `4eb7012`);
`github.com/darkxex/ProsperoStore` tag `v1.000.120` (`0e1f031`). All GPL-3.0-or-later; read on
2026-11-22 by a research pass of this session (level 4: what the homebrew console does). The
session itself re-read only the lines marked (s). H's three helper ELFs were read locally
(`readelf`, `strings`; never in the repository).

### The loader (elfldr)

| Fact | Source |
|---|---|
| Listens on `INADDR_ANY:9021`, one connection at a time | `socksrv.c:329-351`, `:404` |
| No header and no length. The first 4 bytes pick the form: a raw ELF (`\x7fELF`), a `file:` or `http(s):` URI line, an HTTP `GET`, a SELF | `socksrv.c:41-46`, `:245` |
| A raw ELF is read up to the end of its section table (and of any section past it), not to the end of the connection. The bytes after it stay in the socket | `elfldr.c:749-816` |
| The socket becomes the payload's stdin, stdout and stderr; the loader then closes its copy. On success it writes nothing; on failure one of three `[elfldr.elf] ...` lines | `elfldr.c:471-483`, `socksrv.c:247-296`, `:350` |
| Each payload is a new process (`rfork_thread`, then `execve` of a system app and the ELF injected by ptrace). `argv[0]` is `payload.elf` for a raw ELF, no other argument, no environment | `elfldr.c:569-596`, `:624`, `socksrv.c:127-131`, `:279-287` |
| The payload gets uid 0 and the root vnode as its root (the loader raises the child's credentials to inject it; the uid is not restored). Its working directory is not set by the loader; `/` is an inference from the loader's own `chdir("/")` | `elfldr.c:410-433`, `:489-506`, `socksrv.c:409-414` |
| The loader maps `PT_LOAD`, applies only `R_X86_64_RELATIVE`, resolves no import and loads no `DT_NEEDED` | `elfldr.c:142-261`, `:205-218` |
| The entry point gets one pointer, a six-field block: a function pointer, two pipe fds, two UDP6 sockets **already overlapped in the kernel** (the kernel read/write primitive), the pipe's kernel address, the kernel's data base, and where to leave the exit code | `elfldr.c:267-344` |

### What a payload built with the payload SDK does before `main`

| Fact | Source |
|---|---|
| `_start` -> `payload_init` -> `payload_run` -> `payload_terminate`; the steps below are not optional | `crt/_start.S:32-37`, `crt/crt.c:50-81`, `:207-236` |
| It takes the function pointer of the block, adds `0xa` and from then on makes every system call by jumping to that address, with FreeBSD / PS5 call numbers ("jump directly to the syscall instruction") | `crt/syscall.c:37-59`, `crt/syscall.h:25-44` |
| `__kernel_init` refuses a negative fd or a zero address, reads the firmware version (syscall 649), picks kernel offsets from a table by firmware (`0x1000000` .. at least `0x8200000`; an unknown one is `-ENOSYS`) and reads kernel memory | `crt/kernel.c:279-299` (s), `:301-581` (cases, s), `:587-600` |
| Kernel memory is read and written through the socket pair and the pipe: `setsockopt(IPV6_PKTINFO)` on the master and the victim socket, then the pipe | `crt/kernel.c:610-667` (s) |
| **Every symbol the crt resolves, for itself and for the program, is read out of kernel memory**: it walks the process's list of loaded libraries and copies each one's symbol and string tables from the kernel, matching by NID | `crt/kernel.h:22-23`, `crt/kernel.c:838-948`, `:1127-1188`, `crt/rtld_sprx.c:251-273`, `:311-334` |
| It writes to the kernel on its own process: capability bits of its credentials and the range of addresses allowed to make system calls | `crt/patch.c:26-101` |
| It loads the program's `DT_NEEDED` itself (`libkernel*.sprx` alias the loaded libkernel; others by `sceKernelLoadStartModule` from `/system/priv/lib`, `/system/common/lib`, `/system_ex/...`, `/user/homebrew/lib`, the working directory) and applies `JMP_SLOT`, `64`, `GLOB_DAT`, `RELATIVE` | `crt/rtld_payload.c:203-311`, `crt/rtld.c:159-252`, `crt/rtld_sprx.c:209-287` |
| `argc`, `argv`, `environ` are the host process's, read through the same kernel lookups | `crt/crt.c:98-114` |

So a payload cannot reach `main` without a working kernel read/write primitive and a kernel
whose structures sit at the offsets of a firmware the SDK knows. Not read: the body of
`__kernel_init` at v0.42 (the version H is built with); the newer steps (the direct map, the
IOMMU scan) may not be in it.

### Title H's helpers

| Fact | Source |
|---|---|
| H opens `<app folder>/self-updater.elf`, connects to `127.0.0.1:9021` (5 s), sends the whole file, and keeps the socket to talk to the helper (30 s per read). Its build checks that the ELF ends exactly at its section table | `src/system/worker_launch.cpp:52-131`, `tools/validate-loader-elf.py:18-19`; the board's log, `launcher-play.log` (the open, the socket `store_worker`, the connect, the error) |
| The four messages: "couldn't be started" (file, socket, connect or send failed), "didn't answer", "refused the update" (the first line is neither `ready` nor `fail`: a loader's error line lands here), "stopped" | `examples/self-update/self_update.c:443-505` |
| The update protocol on that socket, `PSU1`: nine lines from the app (title id, versions, size, SHA-256, names), `ready`, the ZIP in pieces, `p <done> <total>`, `staged`, `apply`, `applying`; then the app closes itself | `examples/self-update/self_update_protocol.h:9-18`, `self_update.c:406-632` |
| The helper's own code is POSIX only: it finds the app by scanning `<drive>/homebrew`, `<drive>/etaHEN/games` and the drives' top level for the title id (`/data`, `/mnt/ext0..1`, `/mnt/usb0..7`; never `/app0` or `/user/app`), stages in `<drive>/self-update/<id>/`, checks size and SHA-256, waits until no `/mnt/sandbox/<id>_*` holds `app0` (up to 120 s), renames each top-level entry aside and the new one in, with rollback; then a notification (`sceKernelSendNotificationRequest`). No kernel function of the SDK in its code | `examples/self-update-helper/main.cpp:26-67`, `updater.cpp:130-661`; locally: 102 imports, all plain names of libc / libkernel / pthread + that one call |
| `store-worker.elf` (`PSW1`: `extract`, `remove`, `store`, `reclaim`, `unregister`) exists because the console throttles an app's own writes to about 2 MB/s. The store does `extract`, `remove`, `store` itself when no worker starts; `unregister` and `reclaim` have no fallback. `unregister` calls `sceAppInstUtilAppUnInstall`, found through the SDK's kernel lookup | `helper/main.cpp:5-10`, `:154-170`, `src/install/worker.hpp:14-60`, `src/install/transaction.cpp:650-651` |
| `lapy.elf` is an elevation daemon (another project's, MIT) that gives a sandboxed app access to `/data` by changing kernel objects. H sends it **only when `/data` cannot be written**. On Ariel `/data` can: the board's log has `elevation status=0 path=existing` | `examples/sandbox-elevation/src/elevation.cpp:124-158`, `:299-352`, `docs/SANDBOX_ELEVATION.md`; `launcher-play.log:600` of the run; its strings read locally |

### Ariel today

| Fact | Source |
|---|---|
| Nothing listens on 9021; H's connect is refused and it reports the first message | the run's log |
| Ariel's loader binds a title's imports by NID to Ariel's own functions; a payload's imports are plain names (their NIDs are the hash of the name, the same table) | `system/ariel-run`, `system/libs/nid_table.c` |
| `sceKernelSendNotificationRequest` exists in Ariel | `system/libs/kernel_sysinfo.c:60-68` |
| Ariel answers library calls, not raw system calls: nothing in `system/` handles a `syscall` instruction made by title code | no `SIGSYS` / syscall-dispatch code in `system/` |
| `/data/homebrew/<id>` is where H's installs live, linked into `/user/app` by the launcher; a title's `/app0` is read only; USB drives are read only | `sdk/PROPOSAL-homebrew-install.md`, `sdk/PROPOSAL-usb-sftp.md` |

## Options

### 1. How a payload runs

| | Option | For | Against |
|---|---|---|---|
| **A** (recommended) | **The payload runs unmodified, through its own crt.** Ariel gives it the six-field block with: a function pointer whose `+0xa` is Ariel's gate for FreeBSD system calls (a call table for the numbers the crt and the helpers use, each bound to the libkernel function Ariel already has; any other number stops the run by name), and a socket pair and pipe on which the gate recognises the SDK's read/write sequence and serves it from **a model of the kernel memory the SDK reads**: the process, its credentials, its list of loaded libraries with their symbol tables (Ariel's own exports, by NID), at the SDK's offsets for the firmware Ariel reports. A read or write outside the model stops the run by name | The title's own code runs, as everywhere else in Ariel: a new version of H's helpers, or another homebrew's payload, needs nothing new if it stays inside the model. No app-specific code. Every value has a source (the SDK's tables) | The largest of the three: a syscall table, the read/write sequence, the model (estimated 6 to 10 sessions). Bound to the SDK's offsets: a payload built with an SDK that reads something else stops (named) until the model follows. Payloads that really change the kernel (Lapy) can never run |
| B | **Ariel answers H's protocols itself.** The listener takes the ELF, recognises `self-updater.elf` / `store-worker.elf` (by SHA-256 or by the first line the app sends, `PSU1` / `PSW1`), never runs it, and a native Ariel service does the job the helper would | Small (about 2 sessions), no kernel model, robust | A compatibility shim for one app: the store's own code is replaced by Ariel's, and Ariel must follow each change of H's protocols by hand. Nothing for any other homebrew. The helper's GPL source cannot be copied into Ariel (MIT): the service is written from the protocol |
| C | Nothing listens. H is updated by replacing its folder over SFTP or from a drive | No work | The store's update button never works; `unregister` / `reclaim` never work |

### 2. Where the loader lives

| | Option | For | Against |
|---|---|---|---|
| **A** (recommended) | **A system service started by the launcher** (`ariel-payloadd`), listening while the launcher runs, each payload a process of its own (`ariel-run --payload`), not a child of the title | The helper must outlive the app: H closes itself and the helper replaces its files afterwards. One connection at a time, one process per payload, as elfldr | One more system process; the launcher's shutdown must end it |
| B | Inside the title's runtime (the connect to 9021 answered in process) | Nothing new to start | The payload dies with the title: the self-update cannot finish |

### 3. Who may reach it

| | Option | For | Against |
|---|---|---|---|
| **A** (recommended) | **Loopback only** (`127.0.0.1:9021`): a running title can send a payload; the network cannot | H and the other apps connect to `127.0.0.1`. elfldr's `INADDR_ANY` lets any machine on the network run code as root on the console: a developer's convenience Ariel covers with SSH | A deviation from the homebrew console (recorded). A developer cannot push a payload from the PC to the port |
| B | `INADDR_ANY`, as elfldr | The same as the homebrew console | Remote code on the board for anyone on the network, beside a default login |

### 4. What a payload may touch

On the PS5 it is root outside every sandbox. On Ariel:

| | Option | For | Against |
|---|---|---|---|
| **A** (recommended) | **The console's tree, never the host's.** Its `/` is Ariel's root (`ARIEL_ROOT`: `/data`, `/user`, `/mnt/usb0..7`, `/system_data`, the system library paths answered as Ariel answers them), with Ariel's own rules: `/data` and `/user` writable, drives read only. No `/app0` (a payload has none on the PS5 either). Nothing of the Linux host outside that tree exists for it | What the helpers need (`/data/homebrew/<id>`, `<drive>/self-update`), nothing more. The same file layer as a title, with another mount table | A payload sees every title's files and saves, as on the homebrew console |
| B | Only the sending title's own folders | Tighter | H's helper scans the drives for the app by title id and stages beside it: it would not find it. Not what the helpers are written for |

### 5. Which payloads

| | Option | For | Against |
|---|---|---|---|
| **A** (recommended) | **Any payload a running title sends, logged** (name, size, SHA-256, the sending title, its exit) in the run's log; a payload that leaves the model stops with its reason, as a title does (`AR-2xx`) | The homebrew console's own rule. H itself shows the user whether a helper is on its catalogue's reviewed list | An app the user installed can run a helper with the whole tree |
| B | Ask the user for each new payload (a system question, by SHA-256, remembered) | The user decides | A screen the UI must design; H's update is a timed conversation (30 s per read) that a question would break unless answered before the helper starts |

## What follows from the recommendation

- **H's self-update**: H sends the helper, Ariel frames it as elfldr does (the end of the section
  table), starts it, and the socket is its stdin / stdout. The helper finds H in
  `/data/homebrew/<id>`, stages in `/data/self-update/<id>/`, waits for H to close, swaps the
  files and notifies. To check, not assumed: its wait reads `/mnt/sandbox/<id>_*` (what Ariel
  answers there while H runs decides whether it waits at all), and after the swap it copies
  `sce_sys` files into `/user/app/<id>/sce_sys`, which on Ariel is a link to the very folder it
  just wrote (a copy of a file onto itself must not empty it: read its copy routine first).
- **The worker**: runs the same way; `unregister` reaches Ariel's `sceAppInstUtilAppUnInstall`
  through the model's symbol tables.
- **Lapy**: never sent on Ariel (`/data` is writable). If a payload of its kind arrives, its
  first kernel write outside the model stops it by name.
- **The notification** a helper sends after the app closed has no title to draw over: it goes
  to the launcher as a system notice (the UI's to lay out; the state from this side).
- **Not a PS5 feature**: a retail console has no such port. This is the homebrew console's way,
  like the install roots (`sdk/PROPOSAL-homebrew-install.md`); recorded as such in
  `docs/PS5-ALIGNMENT.md`, with the loopback deviation.

## Steps and checks (option 1A)

Each step ends with a test and a control; none needs the board until the last.

1. **The listener and the framing** (CPU): `ariel-payloadd` on loopback, the four first-byte
   forms recognised, a raw ELF read to its section table's end, the rest left in the socket; for
   now it answers elfldr's own line `[elfldr.elf] Error spawning payload`. H then says "refused
   the update" instead of "couldn't be started". Test: ELFs with and without trailing bytes;
   control: a reader that takes the whole connection eats the app's first line.
2. **The syscall gate** (CPU): the block's function pointer, the call table for the numbers read
   in the SDK's crt and in the helpers' imports, FreeBSD's error convention. Test: a payload
   built with the SDK (a build-time tool in a container, GPL, not shipped) that only makes
   calls; control: an unlisted number stops by name.
3. **The read/write sequence and the model** (CPU): the SDK's `kernel_copyout` / `copyin` /
   `write` served from the model; the process, credentials and library list at the offsets of
   the firmware Ariel reports; the crt's own patches accepted. Test: the SDK's "hello" reaches
   `main` and prints on the socket; controls: one offset shifted (the crt fails), a read
   outside the model (named stop). Read first: `__kernel_init` at v0.42.
4. **The program's imports** (CPU): `DT_NEEDED` and the symbol tables of Ariel's libraries in
   the model. Test: a payload that calls libc, pthreads and `sceKernelSendNotificationRequest`.
5. **H's self-update, offline**: the real `self-updater.elf` (local, never in the repository)
   against a fake app folder and a script speaking `PSU1`: staged, applied, the files swapped,
   the old ones gone. Controls: a wrong SHA-256 refused by the helper; the app still "running".
6. **The board**, the author: the store's update, from the launcher.
7. **The worker** (`PSW1`), then the image (the service started with the launcher).

## To decide

1. **1A**: payloads run unmodified through their own crt, on a syscall gate and a model of the
   kernel memory the SDK reads? (B: Ariel answers H's two protocols natively, about 2 sessions,
   H only. C: nothing.)
2. **2A**: a system service started by the launcher, one process per payload?
3. **3A**: loopback only (a deviation from elfldr's `INADDR_ANY`)?
4. **4A**: a payload sees the console's whole tree by Ariel's rules, never the host's?
5. **5A**: any payload a running title sends, logged, no question to the user?
6. When: this is not a blocker of the first release unless the author says so (the queue has the
   title copy and the image's update first).

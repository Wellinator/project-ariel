# libkernel files (`system/libs/kernel_file.c`): clean-room specification

Status: written 2026-12-20, step 1 of the clean-room rewrite of the functions of
`system/libs/kernel_file.c` that the license audit of 2026-12-08 rated H or M (row 10). This file
is the only input the implementer needs about them. It holds facts only: what a title sees, each
fact with its source and its evidence rank (`docs/PS5-ALIGNMENT.md`, "ranks"), Ariel's internal
contract, and the tests that stand as requirements. Where no source says how something works
inside, it is marked **implementer's choice**. Nothing here describes how another implementation
is built.

Rank shorthand: **R2** the title's own code; **R3** FreeBSD's source (read for this spec from
`freebsd-src`, branch `stable/11`, the files named); **R6** one emulator alone, restated as a fact
about the console's interface. "Test" names a check in `system/test_*.c` that holds today.

## 0. Rules for the implementer

- Read: this file; the rest of `system/libs/kernel_file.c` after the cut (section 2); Ariel's own
  headers (`system/libs/process.h`, `root_rule.h`, `title_id_rule.h`); `system/libs/kernel_socket.c`
  (`ariel_socket_terminal_error` only); `system/libs/nid_table.c`; `system/test_files.c`,
  `system/test_ksocket.c`, `system/Makefile`; public documents: FreeBSD 11's source and manual
  pages, POSIX, the Linux manual pages (`flock(2)`, `getdents64(2)`, `statvfs(3)`, `fstatat(2)`,
  `lseek(2)`, `proc(5)`).
- Do **not** read: `private/references/` (AnyPS5, Kyty, shadPS4, prosper), `private/license-audit-*`
  (it quotes the old code), the removed code in any form (`git log -p`, `git show`, `git blame`,
  `git diff` of `system/libs/kernel_file.c`, an older checkout, a backup copy), and the following
  notes, which describe the old design: `research/libkernel-spec/files-sce.md` section
  "sceKernelGetdents", `research/libkernel-spec/files-posix.md` the `flock` paragraph,
  `research/libkernel-spec/title-e-lot2.md` section "sceKernelCheckReachability",
  `research/libkernel-spec/batch3.md` the `_fstatfs` and `tcgetattr` bullets, and
  `docs/HISTORY*` entries about these functions. Everything you need from them is restated here.
- The comments that stay in the file after the cut (the file header, the comment above
  `DIRENT_HDR`, the comment above the `ariel_socket_terminal_error` prototype) state facts and
  may be read.
- Where a fact below is cited to AnyPS5 (R6), it is restated so that source is not needed.

## 1. What is rewritten and why

The audit (local, `private/license-audit-20261208/gpl-audit.md` row 10, evidence
`.../evidence/kdirect.md` "kernel_file.c") found these copied or closely paraphrased from AnyPS5
(GPL-2.0-only): the directory listing body and its entry-type helper (H), `flock` and its
shared-lock probe (H), `sceKernelCheckReachability` with its two helpers and AnyPS5's errno table
(H), `_fstatfs` (M-H), the terminal calls (M). Rated low and **not** cut (their constants are
decided in section 4): `to_ps5` (`st_blksize` 0x10000 for directories) and
`sceKernelWriteThrottlingStatus` (`UINT32_MAX`).

## 2. The cut list

Run from the repository root, before opening `kernel_file.c`:

`python -I tools/clean_room_cut.py system/libs/kernel_file.c entry_type do_getdirentries g_flock_lk holds_shared_flock ariel_flock fs_error require_directory sceKernelCheckReachability ariel_fstatfs terminal_error ariel_tcgetattr ariel_tcsetattr --spec research/clean-room/kernel_file.md`

| Name | Kind | Why |
|---|---|---|
| `entry_type` | static function | H; used only by `do_getdirentries` |
| `do_getdirentries` | static function | H; the three listing wrappers stay and call it (section 5) |
| `g_flock_lk` | static variable (a mutex) | used only by `ariel_flock`; its comment block above holds the old design |
| `holds_shared_flock` | static function | H; used only by `ariel_flock` |
| `ariel_flock` | exported (`flock`) | H |
| `fs_error` | static function with AnyPS5's errno table | H; used only by `require_directory` |
| `require_directory` | static function | H; used only by `sceKernelCheckReachability` |
| `sceKernelCheckReachability` | exported | H |
| `ariel_fstatfs` | exported (`_fstatfs`) | M-H |
| `terminal_error` | static function | M |
| `ariel_tcgetattr` | exported (`tcgetattr`) | its only body is a call to `terminal_error` |
| `ariel_tcsetattr` | exported (`tcsetattr`) | M |

Checked 2026-12-20 on a copy of the file in a temporary folder (never on the real file):

- without `g_flock_lk`, the other 11 names: exit 0, 282 lines removed;
- with `g_flock_lk`: exit 1, "0 definitions found". The tool's data-definition match expects `=`
  right after the name, and the file writes `g_flock_lk = ...` with a space. **The main session
  fixes `tools/clean_room_cut.py` (a space between a data name and `=` or `[`) before step 2**;
  the implementer runs the command above unchanged and must see exit 0. If the tool is not fixed,
  the implementer stops and asks; it does not remove that variable or its comment by hand.

Kept (not cut): `struct ps5_statfs` and its `_Static_assert` (an ABI layout, section 3.4), the
`DIRENT_HDR` macro and its comment, the `ariel_socket_terminal_error` prototype, the three listing
wrappers, `sceKernelSync`, `sceKernelWriteThrottlingStatus`, `to_ps5`.

## 3. The functions: what a title sees

Common conventions of the file (Ariel's, see the file header): an `sce*` function answers
`0x80020000 | errno` (as a negative `int`) on failure; a POSIX row answers -1 and stores the
FreeBSD errno in the title's errno cell. Errno values are FreeBSD's (`sys/sys/errno.h`, R3): EPERM 1,
ENOENT 2, EIO 5, EBADF 9, EACCES 13, EFAULT 14, ENOTDIR 20, EINVAL 22, ENOTTY 25,
EAGAIN = EWOULDBLOCK 35, EOPNOTSUPP 45, EADDRNOTAVAIL 49, ENAMETOOLONG 63. A pointer the title
passes that is not mapped is not detected (Ariel's convention; it faults as on the host).

### 3.1 Directory listing: `do_getdirentries` (behind three exports)

Exports that stay and call it (NID rows in `system/libs/nid_table.c` 663-665, all library
`libkernel`):

| NID | Name | Ariel function | Answer form |
|---|---|---|---|
| `taRWhTJFTgE` | `sceKernelGetdirentries` | `sceKernelGetdirentries(int d, char *buf, int nbytes, int64_t *basep)` | sce code |
| `j2AIqSqJP0w` | `sceKernelGetdents` | `sceKernelGetdents(int d, char *buf, int nbytes)` (basep NULL) | sce code |
| `2G6i6hMIUUY` | `getdents` | `ariel_getdents(int d, char *buf, int nbytes)` (basep NULL) | POSIX -1 + errno |

`sceKernelGetdents` is also called inside Ariel by `system/libs/libc_internal.c` (`readdir`, which
reads the records described below).

**The record** (FreeBSD 11 `struct dirent`, `sys/sys/dirent.h`, R3; the same layout in AnyPS5,
R6, and Kyty): `u32 d_fileno` at 0, `u16 d_reclen` at 4, `u8 d_type` at 6, `u8 d_namlen` at 7,
the name from 8, then a NUL. The header is 8 bytes (`DIRENT_HDR`). Record length: FreeBSD's
`GENERIC_DIRSIZ`, the 8-byte header plus `namlen + 1` rounded up to a multiple of 4 (R3:
`_GENERIC_DIRSIZ(dp) = (sizeof(struct dirent) - (MAXNAMLEN+1)) + ((d_namlen+1 + 3) & ~3)`,
`MAXNAMLEN` 255; R6 packs the same way; Kyty writes fixed 512-byte records instead, so which one the
console writes is not measured). Bytes between the NUL and `d_reclen` are zero (Ariel's rule: no
stale bytes in the title's buffer). Examples (test): "." 12, ".." 12, "sub" 12, "slot0.bin" 20.

**Fields.** `d_fileno`: the low 32 bits of the host inode number (Ariel's rule, the same
truncation `stat` applies to `st_ino`, so the two agree). `d_namlen`: the name's length in bytes.
`d_type`: FreeBSD's values (`sys/sys/dirent.h`, R3): DT_UNKNOWN 0, DT_FIFO 1, DT_CHR 2, DT_DIR 4,
DT_BLK 6, DT_REG 8, DT_LNK 10, DT_SOCK 12, DT_WHT 14 (Linux uses the same numbers). The entry's
real type is reported: when the host gives no type for an entry, the type is taken from the entry
itself without following a link (how: implementer's choice). Under `/app0` (a descriptor opened
there, `g_fd_app0[d]` set) a symbolic link is reported as its target's type, because a dump's
files may be links (Ariel's rule, which R6 shares); a link whose target cannot be read stays
DT_LNK. Outside `/app0` a link stays DT_LNK.

**Results.**
- The records of as many entries as fit whole in `nbytes`, in the host's order, "." and ".."
  included (test: four records for a folder holding one file and one folder); the answer is the
  number of bytes written (the sum of `d_reclen`). 0 at the end of the directory.
- The directory's position moves past exactly the entries returned, so the next call continues
  with the first entry that did not fit (FreeBSD `ufs_readdir`, R3: the offset stays on the record
  that did not fit; R6 the same). `sceKernelLseek(d, 0, SEEK_SET)` starts the listing again (test).
- `basep` (may be NULL): receives the directory position from before the call (FreeBSD
  `kern_getdirentries` writes the offset captured before the read, on success, R3). Whether it is
  written on a failure: implementer's choice.
- An error leaves the position unchanged (R3 `ufs_readdir`; R6 the same).

**Errors.**
- The descriptor is not open: EBADF (test "closed folder EBADF"). Not a directory (a file, a pipe):
  EINVAL (FreeBSD: no vnode or `v_type != VDIR`, R3; test "a file, not a folder, EINVAL").
- `nbytes <= 0`: EINVAL (R6; test "zero bytes EINVAL"; for 0 FreeBSD reaches the same answer
  through the next rule).
- The first entry does not fit in `nbytes`: EINVAL (FreeBSD `ufs_readdir`: "uio_resid ==
  startresid" gives EINVAL, R3; test "8-byte buffer EINVAL"). A later entry that does not fit just
  ends the call.
- A name longer than 255 bytes: ENAMETOOLONG when it is the first entry, else the call ends before
  it (R6; not reachable on Linux filesystems whose names are at most 255 bytes).
- `buf` NULL: EFAULT (test "null buffer EFAULT").
- A host failure while reading: its errno through `bsd_errno`.
- **Order between the argument checks and the descriptor checks** (only seen with two faults at
  once, e.g. a NULL buffer on a closed descriptor): FreeBSD checks the descriptor and the
  directory first and faults on the buffer at the copy (R3); R6 checks the buffer and the size
  first. See "To decide" D1. No test pins it.

### 3.2 `flock`: `ariel_flock`

`int ariel_flock(int d, int op)`; NID `9eMlfusH4sU` (`flock`, libkernel, `nid_table.c:2381`); POSIX
row (0, or -1 with the errno). FreeBSD 11 `sys_flock` (`sys/kern/kern_descrip.c`, R3) and
`lf_setlock` (`sys/kern/kern_lockf.c`, R3) are the reference; R6 agrees.

- Operation bits (FreeBSD `sys/sys/fcntl.h`; the same numbers on Linux): LOCK_SH 1, LOCK_EX 2,
  LOCK_NB 4, LOCK_UN 8.
- The descriptor is not open: EBADF 9 (FreeBSD `fget`).
- The descriptor is not a file system object (a pipe, a FIFO, a socket): EOPNOTSUPP 45 (FreeBSD:
  `f_type != DTYPE_VNODE`; test "flock on a pipe: EOPNOTSUPP 45"). These two come before the
  operation is looked at (FreeBSD's order).
- LOCK_UN set: release, whatever else is set (FreeBSD tests LOCK_UN first; test "unlock wins over
  exclusive (8 | 2)"); releasing a lock not held is 0.
- Else LOCK_EX set: exclusive; else LOCK_SH set: shared; else (neither, e.g. `op == 4` or 0): EBADF
  (FreeBSD's own answer; test "flock with no operation: -1, EBADF"). Other bits are ignored.
- The lock belongs to the open file description: two separate opens of one file conflict (test:
  three `sceKernelOpen` of one file), a `dup` shares it.
- Without LOCK_NB a busy lock waits until granted. With LOCK_NB a busy lock answers EWOULDBLOCK 35
  (test "flock upgrade of 1, busy").
- **A failed non-blocking upgrade keeps the shared lock.** On FreeBSD, `lf_setlock` returns EAGAIN
  for a non-waiting request before it would release the caller's shared flock lock (that release
  happens only for a request that is going to sleep). So after a shared lock on a description, a
  LOCK_EX | LOCK_NB on it that fails leaves the shared lock held (test "the failed upgrade kept 1's
  shared lock: 3 exclusive busy"). Linux behaves otherwise: its `flock(2)` page says converting a
  lock is not atomic, the existing lock is removed first, so the host's failed upgrade leaves
  nothing (the test's control proves it). How Ariel gives the FreeBSD result on Linux:
  implementer's choice; it must stay correct when several title threads call `flock` at once.
- Linux's `flock(2)` takes exactly one of LOCK_SH, LOCK_EX, LOCK_UN (plus LOCK_NB) and answers
  EINVAL otherwise (Linux manual page), so a title's combination is reduced to the one operation
  chosen above before the host sees it.
- Any host failure not named above ends the run with a named stop (`ariel_stop`), never a made-up
  code (Ariel's rule, memory "no false-positive stubs"). FreeBSD's wait is interruptible by a
  signal; Ariel's answer for that case is implementer's choice (a stop is acceptable).

### 3.3 `sceKernelCheckReachability`

`int sceKernelCheckReachability(const char *path)`; NID `uWyW3v98sU4` (libkernel,
`nid_table.c:2476`); sce code form. Answers whether a path names something that exists, through
the same resolver `sceKernelStat` uses (`do_stat`: the mount table, `/app0`'s ASCII
case-insensitive match, the `/mnt/sandbox/<own id>_000/app0` alias, an unmounted prefix ENOENT).
Nothing is opened for reading, nothing is created. The behaviour is R6 (AnyPS5, its tests
`GuestFilesystem.cpp` and `GuestKernelAppArchive.cpp`, restated here), checked by Ariel's tests;
no console measurement. The call is a Sony one, not FreeBSD's.

Argument checks, in this order (tests):
1. `path` NULL: EINVAL (test "reach: null EINVAL").
2. `""`: ENOENT (test "reach: \"\" ENOENT").
3. More than 255 bytes: ENAMETOOLONG, before any lookup; 255 bytes is looked up (tests "a path over
   255 bytes ENAMETOOLONG", "255 bytes is the path as stat finds it"). This limit is the call's
   own, lower than `stat`'s 1023 (test control).

Then the path is read with `\` as `/` (Ariel's path rule, file header) and split into names at
`/`. Its **lexical form** is what remains when empty names and "." are dropped and each ".."
removes the name before it (a ".." with no name before it, at the root, is dropped); a relative
path is taken from "/" (Ariel's working directory, `ariel_getcwd` in `libc_stdio.c`). Unlike
`sceKernelStat`, a ".." is applied by name, so `/app0/../app0/<file>` is reachable while
`sceKernelStat` refuses it (tests "reach: /app0/../app0/<file>", "/../app0/<file>" and its
control). The answers:

- **A ".." that removes a name** requires the lexical form of the path before that ".." to be an
  existing directory: missing gives its lookup error (ENOENT), existing but not a directory gives
  ENOTDIR. Checked from left to right, the first failure answers (tests "missing/.. ENOENT",
  "file/.. ENOTDIR", "file/child/../.. ENOTDIR", "folder/.. then a file" 0). Which error codes pass
  through unchanged: see section 4, item C4.
- **A last non-empty name that is "."**, with at least one name in the lexical form: the lexical
  form must be an existing directory, the same answers (test "file/. ENOTDIR").
- **A path ending in `/`, "." or ".."**, with at least one name in the lexical form: if the
  lexical form exists and is not a directory, ENOTDIR (test "file/ ENOTDIR"); if it is missing, the
  next rule answers (test "missing/ ENOENT"); a directory passes (test "folder/" 0).
- **Finally** the lexical form exists: 0; any failure to find it: ENOENT, whatever `stat` would
  say (a file's child: ENOENT where `stat` answers ENOTDIR, test "a file's child ENOENT" and its
  control; an unmounted prefix ENOENT; a file created then unlinked: 0 then ENOENT).

Open, kept from before: an unreadable `path` pointer faults (as in `sceKernelStat`); R6 answers
EFAULT for it.

### 3.4 `_fstatfs`: `ariel_fstatfs`

`int ariel_fstatfs(int d, struct ps5_statfs *buf)`; NID `17Mfe1B3X6U` (`_fstatfs`, libkernel,
`nid_table.c:2351`); POSIX row.

**Layout** (FreeBSD 11 `struct statfs`, `sys/sys/mount.h`, R3; the struct stays in the file, 472
bytes, `_Static_assert`): `f_version u32` 0, `f_type u32` 4, `f_flags u64` 8, `f_bsize u64` 16
("filesystem fragment size"), `f_iosize u64` 24 ("optimal transfer block size"), `f_blocks u64`
32, `f_bfree u64` 40, `f_bavail i64` 48 ("free blocks avail to non-superuser"), `f_files u64` 56,
`f_ffree i64` 64 ("free nodes avail to non-superuser"), `f_syncwrites` 72, `f_asyncwrites` 80,
`f_syncreads` 88, `f_asyncreads` 96 (u64 each), `f_spare[10] u64` 104, `f_namemax u32` 184,
`f_owner u32` 188, `f_fsid i32[2]` 192, `f_charspare[80]` 200, `f_fstypename[16]` 280
(`MFSNAMELEN`), `f_mntfromname[88]` 296, `f_mntonname[88]` 384 (`MNAMELEN`). `STATFS_VERSION`
0x20030518. Mount flags: MNT_RDONLY 0x1, MNT_NOEXEC 0x4, MNT_NOSUID 0x8 (`sys/sys/mount.h`, R3).

**Errors** (FreeBSD `kern_fstatfs` / `getvnode`, `sys/kern/vfs_syscalls.c`, R3):
- not an open descriptor (a negative one included): EBADF 9 (test "fstatfs bad descriptor EBADF");
- no vnode behind it (a pipe, a socket): EINVAL 22 (test "fstatfs a pipe EINVAL"). A named FIFO
  has a vnode on FreeBSD, but Linux's `fstat` cannot tell it from a pipe and Ariel creates no
  FIFOs (no `mkfifo` row in `nid_table.c`): EINVAL for both (implementer's choice to refine);
- `buf` NULL: EFAULT 14, after the descriptor answers (FreeBSD copies out last);
- a host failure reading the filesystem: its errno through `bsd_errno`.
- On any failure `buf` is not written.

**Success** (0): the whole 472 bytes written; every field not named below is 0.
- `f_version` 0x20030518 always (FreeBSD sets it for every filesystem, `kern_do_statfs`; test
  "fstatfs version").
- A **character device** (e.g. `/dev/null`): FreeBSD devfs's answer (`devfs_statfs`,
  `sys/fs/devfs/devfs_vfsops.c`, R3): `f_flags` 0, `f_bsize` 512, `f_iosize` 512 (`DEV_BSIZE`),
  `f_blocks` 2 (its comment: "1K to keep df happy"), `f_bfree`, `f_bavail`, `f_files`, `f_ffree` 0;
  `f_namemax` 255 (`kern_do_statfs` sets `NAME_MAX` before the filesystem's own statfs).
- **Anything else** (files and directories on Ariel's mounts): from the host's `fstatvfs`, by the
  meaning of the fields (FreeBSD's header comments against POSIX `statvfs`): `f_bsize` the
  fragment size (POSIX `f_frsize`, the unit of the block counts), `f_iosize` the preferred block
  size (POSIX `f_bsize`), `f_blocks`, `f_bfree`, `f_bavail` (POSIX's), `f_files`, `f_ffree` (POSIX
  `f_favail`, "available to non-superuser"), `f_namemax` (POSIX's). If the host reports a zero
  fragment size: implementer's choice. `f_flags`: MNT_RDONLY when the host filesystem is read-only
  **or** the descriptor was opened under `/app0` (`g_fd_app0[d]`, Ariel's read-only mount; test
  "fstatfs read only under /app0"), MNT_NOSUID and MNT_NOEXEC from the host's flags. The test asks
  `f_bsize` and `f_blocks` non-zero for an `/app0` file.
- `f_type`, `f_owner`, `f_fsid`, the counters and the three names stay 0 (Ariel's choice: the
  console's type and mount names are not known and the host's would be wrong; FreeBSD fills them
  from the mount; R6 leaves them zero too; test "fstatfs names zero").

### 3.5 `tcgetattr` / `tcsetattr`: `ariel_tcgetattr`, `ariel_tcsetattr` (and `terminal_error`)

`int ariel_tcgetattr(int d, void *attr)`, NID `5kBfZ40bAuk` (`tcgetattr`, `nid_table.c:2405`);
`int ariel_tcsetattr(int d, int action, const void *attr)`, NID `La7xW-jcZwQ` (`tcsetattr`,
`nid_table.c:2464`). Both POSIX rows. The console's titles have no terminal; Ariel has none.
`attr` is never read nor written.

The descriptor's answer (both calls; `terminal_error` was the shared piece, its replacement is
implementer's choice):
- not an open descriptor (negative included): EBADF 9 (FreeBSD `kern_ioctl` looks the descriptor
  up first, R3; tests "tcgetattr bad descriptor EBADF");
- a socket: `ariel_socket_terminal_error(d)` (kernel_socket.c) gives the errno: EADDRNOTAVAIL 49
  for an internet socket, EOPNOTSUPP 45 for a local one (FreeBSD hands an unknown socket ioctl to
  the protocol, `sys/kern/sys_socket.c:240-258`, R3; tests in `test_ksocket.c`); it answers 0 for
  a descriptor that is no socket;
- anything else open (a file, a folder, `/dev/null`): ENOTTY 25 (tests "tcgetattr a file ENOTTY",
  "tcsetattr a file ENOTTY", `test_ksocket` "tcgetattr on /dev/null: ENOTTY 25").

`tcsetattr`, before the descriptor's answer, in this order:
1. `action` with TCSASOFT (0x10) cleared must be TCSANOW 0, TCSADRAIN 1 or TCSAFLUSH 2, else
   EINVAL (FreeBSD libc `lib/libc/gen/termios.c` `tcsetattr`: the switch over `opt & ~TCSASOFT`,
   default EINVAL, R3; test "tcsetattr action 5 EINVAL"); a negative action is EINVAL.
2. `attr` NULL: EFAULT (FreeBSD `sys_ioctl` copies an IOC_IN argument in before `kern_ioctl` looks
   the descriptor up, so EFAULT precedes EBADF, R3; test "tcsetattr null EFAULT" with action 0x10).
   FreeBSD's libc would itself read `*attr` for TCSASOFT and fault; Ariel answers EFAULT (kept).

`tcgetattr` checks no argument: its request is IOC_OUT (no copy in), and nothing is copied out on
an error.

## 4. Constants

| Item | Value | Source | Status |
|---|---|---|---|
| C1 record header, packing | 8 bytes, `namlen + 1` rounded to 4 | FreeBSD `dirent.h` (R3); R6 agrees | sourced |
| C2 character-device statfs | `f_bsize`/`f_iosize` 512, `f_blocks` 2, `f_namemax` 255, the rest 0 | FreeBSD `devfs_statfs` + `kern_do_statfs` (R3) | **re-sourced** (the audit listed it as AnyPS5's own; FreeBSD's devfs gives the same numbers) |
| C3 `STATFS_VERSION`, layout, MNT flags, TCSA values, LOCK bits, DT values, errnos | section 3 | FreeBSD headers (R3) | sourced |
| C4 errno filter in CheckReachability's ".." / "." checks | AnyPS5's list of 15 errnos kept, anything else EIO 5 | AnyPS5's own table (R6, a choice, not a console fact) | **needs a source or Ariel's own choice** |
| C5 CheckReachability length limit | 255 bytes | R6 + Ariel's tests | rank 6, kept |
| C6 directory `st_blksize` (in `to_ps5`, not cut) | 0x10000 | AnyPS5's note says a PS4 Pro reported it for `/app0` and titles size their `getdents` buffer from it (R6 reporting a PS4 measurement) | **needs a source or Ariel's own choice** |
| C7 write-throttling status (not cut) | first word 0xFFFFFFFF, others 0 | AnyPS5's "no throttling" value, unmeasured (R6); title E's call site (R2, `research/libkernel-spec/write-throttling.md`): first word shifted left by 16 is used as a byte count, a failure gives 0x4B000001 | **needs a source or Ariel's own choice** |

Recommendations:
- **C4:** Ariel's own choice: the lookup's errno passes through unchanged. Every errno Ariel's
  `stat` resolver answers is already a FreeBSD errno (`bsd_errno` maps the rest to EIO with a log
  line), so no table is needed. Title-visible change: none for ENOENT / ENOTDIR / EACCES / ELOOP /
  ENAMETOOLONG (all in AnyPS5's list); only an errno outside the list would no longer become EIO.
  Record it in the step's commit.
- **C6:** keep 0x10000, recorded as Ariel's choice backed by a third party's PS4 report (it only
  sizes a title's listing buffer; any value at least as large as one record works); a PS5
  measurement replaces it. Not part of this step's code (`to_ps5` is not cut).
- **C7:** keep 0xFFFFFFFF, recorded as Ariel's own choice "no write budget": by title E's own code
  (R2) any first word at least `0x4B01` gives a byte count at or above its failure value, the same
  tier; 0xFFFFFFFF is the largest 32-bit word. Not part of this step's code.

## 5. Internal contract

- **Names and signatures that must not change:** `ariel_flock`, `ariel_fstatfs`,
  `ariel_tcgetattr`, `ariel_tcsetattr`, `sceKernelCheckReachability` as in section 3 (declared
  `void name(void)` in `nid_table.c` 102-163 / 581 and with the real prototypes in
  `system/test_files.c` 86-96, 164 and `system/test_ksocket.c` 58).
- **`do_getdirentries`**: the kept wrappers call `static int do_getdirentries(int d, char *buf, int
  nbytes, int64_t *basep)`: the byte count (>= 0), or the negative FreeBSD errno; `basep` may be
  NULL. Keep this name and signature (or change the three wrappers with it).
- **Used from elsewhere:** `int ariel_socket_terminal_error(int d)` (`kernel_socket.c:1314`, the
  prototype stays in `kernel_file.c`).
- **What the rest of the file offers** (not cut): `sce_fail(e)` (the sce code), `posix_int(r)`
  (negative errno to -1 + errno cell), `bsd_errno(linux_errno)`, `do_stat(path, struct ps5_stat *)`
  (0 or the negative errno; follows links; the resolver described in 3.3), `normalize`,
  `g_fd_app0[65536]` (non-zero for a descriptor opened under `/app0`; index only `0 <= d < 65536`),
  `DIRENT_HDR`, `NAME_MAX_PS5` 255, `PATH_MAX_PS5` 1024, the `BSD_*` errno macros, `struct ps5_stat`
  (`st_mode` uses the same type bits as Linux), `struct ps5_statfs`. From `process.h`:
  `ariel_stop(const char *why)`, `ariel_thread()`, `ARIEL_CALL(fmt, ...)`, `ARIEL_CALL_HOT(fmt, ...)`.
- **Call logging:** every export starts with `ARIEL_CALL`; `sceKernelCheckReachability` (and the
  listing wrappers, already) with `ARIEL_CALL_HOT`, as titles call it often.
- **Globals and threads:** no `__thread` variables (the loader's only TLS is the title's block;
  `make check` has a TLS rule). State for `flock`, if any, is file-scope static; its locking is
  implementer's choice. The functions are called from any title thread.
- **Build:** `system/Makefile` builds `kernel_file.c` into `ariel-run`, `test_files` (linked with
  `-Wl,--wrap=sync`) and `test_ksocket`; `-Wall -Wextra -Werror`.

## 6. Tests

`system/test_files.c` (audit: clean code) and `system/test_ksocket.c`. All the checks below stand
as requirements, controls included:

- Listing (`test_files.c` ~1048-1108): base 0 at the start; four records packed with the right
  `d_reclen`, `d_namlen` and NUL; slot0.bin DT_REG 8, sub DT_DIR 4 (control: DT_DIR for the file
  must fail); 0 at the end; a 20-byte buffer gives one record per call, four calls then 0; 8-byte
  buffer EINVAL; NULL buffer EFAULT; zero bytes EINVAL; POSIX row 56 bytes, 0 at the end, -1 and
  errno 22 for 8 bytes (control: the sce row gives the code, not -1); closed descriptor EBADF; a
  file EINVAL.
- `flock` (~1153-1178): no operation EBADF; shared twice; failed non-blocking upgrade EWOULDBLOCK
  35; the shared lock kept (3's exclusive busy); unlock wins over exclusive; then 3 exclusive;
  the control that the host itself drops the lock; a pipe EOPNOTSUPP 45.
- `sceKernelCheckReachability` (~1453-1510): every `reach:` check and its three controls.
- `_fstatfs` and the terminal calls (~941-959): version, read-only under `/app0`, block size and
  count non-zero, names zero, bad descriptor EBADF, a pipe EINVAL; tcgetattr ENOTTY / EBADF;
  tcsetattr action 5 EINVAL, NULL EFAULT (action 0x10), a file ENOTTY. `test_ksocket.c` 247, 368,
  381: internet socket 49, local socket 45, `/dev/null` 25.

Pinning AnyPS5-only behaviour: none of the checks above pins a value that section 4 leaves open,
except through C4 (no current test reaches an errno outside AnyPS5's list, so none changes). Outside
this step: `throttle_faults` pins C7's 0xFFFFFFFF (`test_files.c:749-770, 1287-1290`); keep or
rewrite with the C7 decision.

New checks the implementer adds, each with a control that must fail: `_fstatfs` on `/dev/null`
gives the devfs values of C2 (control: 4096 for `f_bsize`); `flock` LOCK_UN of an unheld lock is 0
and a socket EOPNOTSUPP; `tcsetattr` with NULL `attr` on a closed descriptor is EFAULT (FreeBSD's
order; control: EBADF); `sceKernelGetdirentries`' `basep` after a partial read equals the position
before that call (control: the position after it).

## 7. To decide (main session)

- **D1, listing check order.** (a) FreeBSD's (R3): descriptor and directory first (EBADF, EINVAL),
  then size and buffer; (b) R6's: NULL buffer EFAULT and `nbytes <= 0` EINVAL before the
  descriptor. Visible only with two faults at once; no test pins it. Recommendation: (a), since R3
  outranks R6 (`docs/PS5-ALIGNMENT.md`); record the change in the step's commit.
- **C4, C6, C7** above.
- **The tool fix** of section 2 (`g_flock_lk`).

**Decided 2026-12-20 (main session, under the author's "Comece a reescrita, abordagem A"):** D1 (a),
FreeBSD's order; C4 Ariel's own choice, the errno passes through; C6 keep 0x10000 as Ariel's choice;
C7 keep 0xFFFFFFFF as Ariel's choice. The tool accepts `g_flock_lk` since the same day's fix
(whitespace before `=` or `(`); the cut list runs whole (exit 0, 12 names, tried on a copy).

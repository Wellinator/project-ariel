# libkernel spec: files, POSIX-named functions (libScePosix and libkernel)

Part of the libkernel files spec; the index is [files.md](files.md).

## Functions

### close
- **Signature:** `int close(int d)` (AnyPS5 `Stdio.cpp:902`).
- **PS5 (as modelled):** closes a descriptor of any kind (file, directory, socket, kqueue);
  a host standard stream answers EPERM (AnyPS5 `Stdio.cpp:902-923`).
- **Errors:** -1 with errno EPERM (standard stream), EBADF (`Open.cpp:423` for the `sceKernel`
  form).
- **Ariel:** `close(2)` after dropping the side-table entry; 0-2 -> EPERM; other errors translated.
- **Sources:** AnyPS5 `Stdio.cpp:902-923`; Kyty has no `close` for this NID.

### fcntl
- **Signature:** `int fcntl(int fd, int cmd, ...)` (AnyPS5 `core/libs/prx/libkernel/Socket/src/
  Udp.cpp:1377`); the third argument is an `int` or a pointer depending on `cmd`
  (`DescriptorControl.cpp:479-502`).
- **PS5 (as modelled):** FreeBSD commands: `F_DUPFD 0`, `F_GETFD 1`, `F_SETFD 2`, `F_GETFL 3`,
  `F_SETFL 4`, `F_GETOWN 5`, `F_SETOWN 6`, old lock commands 7-9, `F_DUP2FD 10`, `F_GETLK 11`,
  `F_SETLK 12`, `F_SETLKW 13`, `F_SETLK_REMOTE 14`, `F_READAHEAD 15`, `F_RDAHEAD 16`,
  `F_DUPFD_CLOEXEC 17`, `F_DUP2FD_CLOEXEC 18` (`DescriptorControl.cpp:52-70`). `FD_CLOEXEC 1`
  (`:72`). `F_GETFL` returns the access mode plus status bits `O_NONBLOCK 0x4`, `O_APPEND 0x8`,
  `O_ASYNC 0x40`, `O_SYNC 0x80`, `O_DIRECT 0x10000`; `F_SETFL` may change those and the read-ahead
  bit `0x200` (`:75-85,529-537`). Locks use FreeBSD `struct flock`: `i64 l_start`, `i64 l_len`,
  `i32 l_pid`, `i16 l_type` (at 20), `i16 l_whence`, `i32 l_sysid`, 32 bytes, the old form 24
  bytes; `l_type` read 1, unlock 2, write 3; whence 0/1/2 (`:87-113`).
- **Errors:** -1 with errno EBADF (not a descriptor), EINVAL (unknown command,
  `DescriptorControl.cpp:557-558`), EOPNOTSUPP for `F_DUPFD_CLOEXEC` in AnyPS5 (`:512-514`), lock
  errors mapped to EAGAIN 35 / EDEADLK 11 / EINTR / ENOLCK 77 / EOVERFLOW 84 (`:370-377`).
- **Ariel:** `fcntl(2)` with each command number and each flag / lock-type value translated to the
  Linux symbol of the same name; `struct flock` converted both ways; `F_SETLK_REMOTE`,
  `F_READAHEAD`, `F_RDAHEAD`, `F_GETOWN`/`F_SETOWN` log and answer EINVAL until a title needs them.
- **Sources:** AnyPS5 `Udp.cpp:1377-1420`, `DescriptorControl.cpp:52-113,479-559`.
- **Open questions:** AnyPS5 answers EOPNOTSUPP for `F_DUPFD_CLOEXEC` on a file but implements
  `F_DUP2FD_CLOEXEC` as a plain duplicate from 0 (`:512-519`); FreeBSD semantics would duplicate
  with close-on-exec. Which command title B uses is to be logged on the first run.

### mkdir
- **Signature:** `int mkdir(const char* path, uint16_t mode)` (AnyPS5 `Stdio.cpp:1151`).
- **PS5 (as modelled):** resolves the path and creates the directory with the mode; a missing
  parent behind a file component is ENOTDIR (`Stdio.cpp:1151-1167`).
- **Errors:** -1 with errno ENOENT (empty path, `Stdio.cpp:741-744`), EEXIST, ENOTDIR, ENOENT,
  ENAMETOOLONG, ELOOP.
- **Ariel:** `mkdirat(2)` on the resolved path with `mode & 07777`; refused under `/app0`.
- **Sources:** AnyPS5 `Stdio.cpp:1151-1167`, `:454-456` (the Linux call passes the mode).

### open
- **Signature:** `int open(const char* path, int flags, int mode)` (AnyPS5 `Stdio.cpp:1169`).
- **PS5 (as modelled):** the POSIX face of `sceKernelOpen`: same flag check, then the result
  becomes -1 + errno (`Stdio.cpp:1169-1175`).
- **Errors:** as `sceKernelOpen`, through errno.
- **Ariel:** calls Ariel's `sceKernelOpen` and converts the code.
- **Sources:** AnyPS5 `Stdio.cpp:1169-1175`.

### read
- **Signature:** `int64_t read(int d, void* buf, uint64_t nbytes)` (AnyPS5 `Stdio.cpp:1229`).
- **PS5 (as modelled):** `nbytes` above `INT64_MAX` is EINVAL; a null buffer with a non-zero count
  is EFAULT on an open descriptor and EBADF on a closed one; then `sceKernelRead`
  (`Stdio.cpp:1229-1235,574-577,609-611`).
- **Errors:** -1 with errno EINVAL, EFAULT, EBADF, EISDIR (a directory, `Open.cpp:430`), EAGAIN.
- **Ariel:** `read(2)`; errno translated.
- **Sources:** AnyPS5 `Stdio.cpp:1229-1235`. Kyty registers its `read` (stdin only) under the
  `_read` NID, not this one (`LibKernel.cpp:276-283,651`).

### rename
- **Signature:** `int rename(const char* from, const char* to)` (AnyPS5 `Rename.cpp:232`).
- **PS5 (as modelled):** resolves both paths; an empty path is ENOENT; a last component of `.` or
  `..` is EINVAL when its parent is a directory, ENOTDIR otherwise (`RenameDot.hpp:15-32`); a
  missing source behind a file component is ENOTDIR (`Rename.cpp:182-230`).
- **Errors:** -1 with errno ENOENT, ENOTDIR, EINVAL, ENOMEM, and the file-system errors.
- **Ariel:** `renameat(2)` with both paths resolved; refused when either is under `/app0`; a rename
  across two mounts gives Linux EXDEV, passed on as FreeBSD EXDEV 18.
- **Sources:** AnyPS5 `Rename.cpp:182-234`, `RenameDot.hpp:15-32`.

### stat
- **Signature:** `int stat(const char* path, struct stat* sb)` (AnyPS5 `Stdio.cpp:1263`; Kyty
  `LibKernel.cpp:464`).
- **PS5 (as modelled):** null `sb` is EFAULT before the path is read, then `sceKernelStat`
  (AnyPS5 `Stdio.cpp:1263-1269`; Kyty `LibKernel.cpp:464-469`).
- **Errors:** -1 with errno EFAULT, ENOENT, ENOTDIR, ENAMETOOLONG, ELOOP.
- **Ariel:** Ariel's `sceKernelStat`, code -> errno.
- **Sources:** above.

### _close
- **Signature:** `int _close(int d)` (AnyPS5 `Stdio.cpp:925`; Kyty registers its `close` under
  this NID, `LibKernel.cpp:269-274,657`).
- **PS5 (as modelled):** identical to `close` (AnyPS5 `Stdio.cpp:925-927`). This is the one
  `libc.prx` calls (`fclose`).
- **Ariel:** the same function as `close`.
- **Sources:** above.

### _open
- **Signature:** `int _open(const char* path, int flags, ...)` (AnyPS5 `Stdio.cpp:1181`; Kyty
  `open(const char*, int, int)` under this NID, `LibKernel.cpp:264-267,643`).
- **PS5 (as modelled):** the mode argument is read only when `O_CREAT` is set, then as `open`
  (AnyPS5 `Stdio.cpp:1181-1197`). This is `libc.prx`'s `fopen` path.
- **Ariel:** read the third integer register only when `O_CREAT` is set (SysV passes it in a
  register either way), then `open`.
- **Sources:** above.

### _read
- **Signature:** `int64_t _read(int d, void* buf, size_t count)` (AnyPS5 `Stdio.cpp:1237`).
- **PS5 (as modelled):** identical to `read` (`Stdio.cpp:1237-1243`). Kyty's function here reads
  a line from stdin for descriptor 0 only (`LibKernel.cpp:276-283`).
- **Ariel:** the same function as `read`.
- **Sources:** above.

### _write
- **Signature:** `int64_t _write(int d, const void* buf, size_t count)` (AnyPS5
  `Stdio.cpp:1253`; Kyty `write(int, const char*, int64_t)` under this NID,
  `LibKernel.cpp:246-262,654`).
- **PS5 (as modelled):** `count` above `INT64_MAX` is EINVAL; null buffer as in `read`; then
  `sceKernelWrite` (AnyPS5 `Stdio.cpp:1253-1259`). It is the hook `libc.prx`'s `stdout` / `stderr`
  output goes through (AnyPS5 registers it as libc's write hook, `Stdio.cpp:1261`); Kyty prints
  descriptors 0-2 to its console (`LibKernel.cpp:252-261`).
- **Errors:** -1 with errno EINVAL, EFAULT, EBADF, EAGAIN, ENOSPC, EPIPE.
- **libScePosix `write`** (`FN4gaPmuFV8`, 2026-11-08: title A's Il2cppUserAssemblies.prx in
  gameplay): the same function under the POSIX library's NID (the name by `tools/ps5scan names`
  over AnyPS5's libkernel). `test_files`: the bytes; -1 with EFAULT for a null buffer and EBADF
  for a closed descriptor.
- **Ariel:** `write(2)`; descriptors 1 and 2 are the loader's own stdout / stderr, so the title's
  `printf` lands in the run log.
- **Sources:** above.

### lseek
- **Signature:** `int64_t lseek(int d, int64_t offset, int whence)` (AnyPS5 `Stdio.cpp:1145`).
- **PS5 (as modelled):** a closed descriptor is EBADF; `whence` outside 0-2 (`SEEK_SET`,
  `SEEK_CUR`, `SEEK_END`) is EINVAL; then `sceKernelLseek` (`Stdio.cpp:1145-1149`).
- **Errors:** -1 with errno EBADF, EINVAL, ESPIPE (socket, kqueue), EOVERFLOW.
- **Ariel:** `lseek(2)` (whence 0-2 have the same meaning on Linux); others EINVAL without calling
  Linux, so `SEEK_DATA` / `SEEK_HOLE` numbering never matters.
- **Sources:** AnyPS5 `Stdio.cpp:1145-1149`, `Open.cpp:481-498`.

### rmdir
- **Signature:** `int rmdir(const char* path)` (AnyPS5 `Stdio.cpp:1936`).
- **PS5 (as modelled):** `sceKernelRmdir` with the code turned into errno (`Stdio.cpp:1936-1941`).
- **Ariel:** the same function as `sceKernelRmdir`, -1 + errno.
- **Sources:** above.

### unlink
- **Signature:** `int unlink(const char* path)` (AnyPS5 `Stdio.cpp:1284`).
- **PS5 (as modelled):** `sceKernelUnlink` with the code turned into errno (`Stdio.cpp:1284-1289`).
- **Ariel:** shared with `sceKernelUnlink`, -1 + errno.
- **Sources:** above.

## Lot hb4 (2026-11-19): the POSIX file rows of Hb and Hc

Both homebrew apps import these libkernel rows (the coverage table, titles "GD,DK"); each NID is
the hash of its name.

- `ftruncate`, `utimes`, `futimes`: Ariel's POSIX functions already bound in libScePosix; the
  libkernel rows have the same NIDs and functions.
- `truncate`: `sceKernelTruncate`'s checks with -1 and the title's errno (AnyPS5 5e58891
  `Stdio.cpp:2117-2123`).
- `pwrite`: `sceKernelPwrite` with -1 and the errno, as `pread` (AnyPS5 `Stdio.cpp:1291-1300`).
- `sleep`: the whole time, 0 (AnyPS5 `Pthread/Posix/Thread.cpp:522-536`); AnyPS5's is a
  cancellation point, Ariel's is not, as its `usleep`.

Tests in test_files: the POSIX `pwrite` and `truncate` answers, with the control that the sce row
answers the error code, not -1. Not in this lot (logic of their own, next): `flock`, `shm_open`,
libkernel_sys `link` and `symlink`.

`flock` (`9eMlfusH4sU`, added the same day): AnyPS5 5e58891 `Stdio.cpp:1087-1139` with FreeBSD 11
`sys_flock`'s order: LOCK_UN 8 before LOCK_EX 2 before LOCK_SH 1, none of them EBADF; a FIFO or a
socket EOPNOTSUPP (45); LOCK_NB 4 makes a busy lock EWOULDBLOCK (35). A failed non-blocking
upgrade keeps the shared lock as on FreeBSD; Linux drops it, so Ariel takes it back (read from
`/proc/self/fdinfo`, as AnyPS5), transitions serialized. Another host failure stops the run naming
it (AnyPS5 throws). Control: the host's own failed upgrade drops the lock.

Held back, each needing a decision first: libkernel_sys `link` and `symlink` (AnyPS5 makes real
host links; in Ariel a symbolic link written under the title's root could point outside it, so
how the root rule treats link targets comes first), `shm_open` (useful only with shared `mmap`,
which stops the run today).

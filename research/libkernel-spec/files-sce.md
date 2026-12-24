# libkernel spec: files, sceKernel* functions

Part of the libkernel files spec; the index is [files.md](files.md).

## Functions

### sceKernelChmod
- **Signature:** `int sceKernelChmod(const char* path, uint16_t mode)` (AnyPS5 `Stdio.cpp:1947`).
- **PS5 (as modelled):** resolves the path and sets `mode & 07777` (`Stdio.cpp:1947-1956`).
- **Errors:** ENOENT (empty or missing), path-copy errors, others from the host.
- **Ariel:** `fchmodat(2)` with `mode & 07777`; refused under `/app0`.
- **Sources:** above.

### sceKernelClose
- **Signature:** `int sceKernelClose(int d)` (AnyPS5 `File.hpp:20`; Kyty `FileSystem.cpp:393`).
- **PS5 (as modelled):** closes any descriptor kind; standard streams EPERM (AnyPS5
  `Open.cpp:412-427`); Kyty: EPERM below 3, EBADF unknown (`FileSystem.cpp:393-425`).
- **Errors:** `0x80020001` EPERM, `0x80020009` EBADF.
- **Ariel:** `close(2)` as `close`, SCE code.
- **Sources:** above.

### sceKernelDebugWriteCppExceptionInfo
- **Signature:** `int sceKernelDebugWriteCppExceptionInfo(const void* exception, uint64_t
  unknown, const char* typeName, const char* what)` (AnyPS5 `Coredump.cpp:46`).
- **PS5 (as modelled):** called from `libc.prx` for an uncaught C++ exception; AnyPS5 prints the
  object address, type name and `what()` and returns 0 (`Coredump.cpp:46-50`).
- **Errors:** none modelled.
- **Ariel:** print the same three items to stderr (the run log) and return 0. The termination
  itself stays libc's.
- **Sources:** AnyPS5 `Coredump.cpp:46-50`. Not in Kyty.
- **Open questions:** the second argument's meaning is unknown in the source (`unknown`).

### sceKernelFchmod
- **Signature:** `int sceKernelFchmod(int d, uint16_t mode)` (AnyPS5 `Stdio.cpp:1958`).
- **PS5 (as modelled):** sets `mode & 07777` on an open file; sockets and pipes EINVAL
  (`Stdio.cpp:1958-1969`).
- **Errors:** EINVAL, EBADF, EISDIR (virtual directory).
- **Ariel:** `fchmod(2)`; refused for a descriptor opened under `/app0` (side table).
- **Sources:** above.

### sceKernelFstat
- **Signature:** `int sceKernelFstat(int d, struct stat* sb)` (AnyPS5 `Stdio.cpp:1312`; Kyty
  `FileSystem.cpp:755`).
- **PS5 (as modelled):** fills the FreeBSD `struct stat` for a descriptor; AnyPS5 checks the
  descriptor before reporting a null `sb` (`Stdio.cpp:1312-1327`); Kyty: below 3 EPERM, null `sb`
  EFAULT, unknown EBADF (`FileSystem.cpp:755-821`).
- **Errors:** EBADF, EFAULT, EPERM (Kyty only).
- **Ariel:** `fstat(2)` -> conversion of the cross-cutting section; descriptors 0-2 are allowed
  (AnyPS5 answers them).
- **Sources:** above; AnyPS5 `NativeStat.cpp:203-236,262-276`.

### sceKernelFsync
- **Signature:** `int sceKernelFsync(int fd)` (AnyPS5 `Stdio.cpp:1329`).
- **PS5 (as modelled):** `fsync` of a file; sockets and kqueues EINVAL (`Stdio.cpp:1329-1339`).
- **Errors:** EINVAL, EISDIR (virtual directory), host errors.
- **Ariel:** `fsync(2)`.
- **Sources:** above.

### sceKernelFdatasync
- **Signature:** `int sceKernelFdatasync(int fd)` (AnyPS5-6c1efc7 `Stdio.cpp:1341`), NID
  `30Rh4ixbKy4`. Supplied 2026-11-22 at title D's trap (`eboot.bin+0x5f64dde`, one argument, after
  two `sceKernelWrite` calls on a file opened under `/download0`).
- **PS5 (as modelled):** `sceKernelFsync`'s checks, then the host's `fdatasync`; sockets and
  kqueues EINVAL, the host's errno as an SCE code (`Stdio.cpp:1341-1353`). FreeBSD `fdatasync(2)`:
  the file's data and only the metadata needed to read it back.
- **Errors:** EBADF, EINVAL, EISDIR (AnyPS5's virtual directory), host errors.
- **Ariel:** `fdatasync(2)`; Linux answers EINVAL for a socket and EBADF for a closed descriptor
  itself. `test_files`: 0 on an open file, EBADF once closed, with the control that the closed
  descriptor does not answer 0.
- **Sources:** above.

### sceKernelGetdents
- **Signature:** `int sceKernelGetdents(int fd, char* buf, int nbytes)` (AnyPS5 `Stdio.cpp:1549`;
  Kyty `FileSystem.cpp:929`).
- **PS5 (as modelled):** fills `buf` with as many FreeBSD `dirent` records as fit (layout in the
  cross-cutting section) and returns the byte count, 0 at the end; the directory offset advances
  past what was returned. AnyPS5 reads host entries with `getdents64`, re-encodes them, and when the
  next record does not fit seeks the directory back to the last returned entry's `d_off`
  (`Stdio.cpp:1492-1546`); a buffer too small for the first record is EINVAL, a name over 255
  bytes ENAMETOOLONG (`:1525-1529`); a descriptor that is not a directory is EINVAL (`:1507`); null
  `buf` EFAULT, `nbytes <= 0` EINVAL (`:1497-1498`). Kyty returns one 512-byte record per call,
  needs `nbytes >= 512`, and uses a hash of the name as `d_fileno` (`FileSystem.cpp:867-927`).
  The title's `libc.prx` loops over this call itself for its directory iterators
  (`debt/libc.md:347`); titles size the buffer from the directory's `st_blksize`
  (`debt/libkernel.md:196`).
- **Errors:** `0x80020009` EBADF, `0x8002000E` EFAULT, `0x80020016` EINVAL, `0x8002003F`
  ENAMETOOLONG.
- **`getdents`, the POSIX row** (`2G6i6hMIUUY`, added 2026-11-19 for Hb; Hc imports it too): the
  same call, a failure as -1 with the title's errno (AnyPS5 5e58891 `Stdio.cpp:1654-1656`,
  `PosixResult` `:618-620`). Control in test_files: the sce row answers the code, not -1.
- **Ariel:** `getdents64(2)` into a scratch buffer, re-encode each entry (`d_fileno` = low 32 bits
  of `d_ino`, `d_type` from the Linux `DT_*` symbol to the FreeBSD value of the same name, 4 / 8 /
  10, name, NUL, pad to 4), stop at the first record that does not fit and `lseek` the directory to
  the last returned entry's `d_off`. Under `/app0`, a symbolic link is reported as its target's
  type, as AnyPS5 does (`debt/libkernel.md:208`). Class adapt: re-encoding plus the resume offset.
- **Supplied (2026-11-08):** title A lists `/savedata0` with it after mounting its restore-point
  save (`Il2cppUserAssemblies.prx+0x29b031`, `20261108-205547-system-kms`). `kernel_file.c`, with
  `sceKernelGetdirentries` (`taRWhTJFTgE`, Kyty `LibKernel.cpp:514`; the base is the directory
  position before the call) on the same body. The Linux `DT_*` numbers are FreeBSD's, so the type
  is copied. Records packed to 4 as AnyPS5 writes them, not Kyty's 512 (which the console writes
  is not known). `test_files`: four records (`.`, `..`, a file, a folder) with their lengths and
  types, 0 at the end, one record per call with a 20-byte buffer, EINVAL (small buffer, zero
  bytes, a file), EFAULT, EBADF; the control (the file read as a folder) seen. `run-a` headless
  `20261108-210347-system`.
- **Sources:** above.
- **Open questions:** `DT_LNK` = 10 is FreeBSD's value (FreeBSD semantics, not checked in a source;
  AnyPS5 copies the Linux value). Whether `.` and `..` are listed on the PS5 file systems is not in
  the sources (Linux lists them; AnyPS5 passes them through).

### sceKernelLseek
- **Signature:** `int64_t sceKernelLseek(int d, int64_t offset, int whence)` (AnyPS5
  `File.hpp:23`; Kyty `FileSystem.cpp:635`).
- **PS5 (as modelled):** returns the new offset; sockets and kqueues ESPIPE; a directory offset is
  the directory's position; an overflow past `INT64_MAX` is EOVERFLOW (AnyPS5 `Open.cpp:469-498`).
  AnyPS5 throws on `whence` outside 0-2 (`:483-485`); Kyty: EPERM below 3, EBADF unknown, EINVAL
  for a negative result (`FileSystem.cpp:635-696`).
- **Errors:** `0x8002001D` ESPIPE, `0x80020016` EINVAL, `0x80020054` EOVERFLOW, EBADF.
- **Ariel:** `lseek(2)`; `whence` outside 0-2 -> EINVAL (the POSIX face's answer, `Stdio.cpp:1147`).
- **Sources:** above.

### sceKernelPread
- **Signature:** `int64_t sceKernelPread(int d, void *buf, size_t nbytes, int64_t offset)` (AnyPS5
  `File/src/Stdio.cpp:1765`).
- **PS5 (as modelled):** reads at `offset` and leaves the file position alone; a directory EISDIR,
  a negative offset EINVAL and a null buffer with bytes EFAULT (`PositionedArgumentError`), sockets
  refused (`Stdio.cpp:1765-1775`).
- **Ariel (2026-11-08, title A's video player reads its `.mp4` through it):** `pread(2)`; the same
  argument checks; the host answers EISDIR for a directory. `test_files`: the bytes at the offset,
  the position kept, past the end 0, EINVAL, EFAULT; the control (a plain read from the position
  gives other bytes) seen.
- **Sources:** above.

### sceKernelMkdir
- **Signature:** `int sceKernelMkdir(const char* path, uint16_t mode)` (AnyPS5 `Stdio.cpp:1567`;
  Kyty `FileSystem.cpp:936`).
- **PS5 (as modelled):** an existing path is EEXIST, a missing parent ENOENT (ENOTDIR behind a
  file); trailing slashes are ignored; AnyPS5 ignores `mode` here (`Stdio.cpp:1567-1595`); Kyty:
  null path EINVAL, existing EEXIST, failure EIO (`FileSystem.cpp:936-968`).
- **Errors:** `0x80020011` EEXIST, `0x80020002` ENOENT, `0x80020014` ENOTDIR, ENAMETOOLONG, ELOOP,
  EIO.
- **Ariel:** `mkdirat(2)` with `mode & 07777`, refused under `/app0`.
  Implemented 2026-11-07 (`system/libs/kernel_file.c`): the parent opened with
  `openat2(RESOLVE_BENEATH)` on the mount root, then `mkdirat`; a mount root itself is EEXIST.
- **Sources:** above.
- **Open questions:** whether the PS5 honours `mode` (both emulators drop it in this call).

### sceKernelOpen
- **Signature:** `int sceKernelOpen(const char* path, int flags, uint16_t mode)` (AnyPS5
  `File.hpp:19`; Kyty `FileSystem.cpp:273`).
- **PS5 (as modelled):** returns a descriptor. AnyPS5: invalid flag combinations EINVAL first,
  empty path ENOENT, path copied (EFAULT on a bad pointer), resolved through the mounts, `/dev/random`
  and `/dev/urandom` read only, `O_NOFOLLOW` on a link EMLINK, a directory opens read only as a
  directory descriptor, a write open of a directory EISDIR, a missing component behind a file
  ENOTDIR (`Open.cpp:233-332,375-402`). Kyty: null path EINVAL, `O_TRUNC` with read-only EACCES,
  `O_DIRECTORY` on a non-directory ENOTDIR, any open failure EACCES; it stops on `O_APPEND`,
  `O_SYNC`, `O_EXCL`, `O_DSYNC`, `O_DIRECT` (`FileSystem.cpp:273-391`).
- **Errors:** `0x80020016` EINVAL, `0x80020002` ENOENT, `0x8002000E` EFAULT, `0x80020014`
  ENOTDIR, `0x80020015` EISDIR, `0x8002001F` EMLINK, `0x80020011` EEXIST, `0x8002000D` EACCES,
  `0x8002003F` ENAMETOOLONG, `0x8002003E` ELOOP, EMFILE.
- **Ariel:** check the flags (cross-cutting rules), resolve the path, refuse a create / write /
  truncate open under `/app0`, translate the flags, `openat(2)` on the mount root's descriptor,
  record the original flags in the side table, return the Linux descriptor.
- **Sources:** above; AnyPS5 `FileFlags.hpp`.
- **Open questions:** the PS5 answer for a write open under `/app0` (see cross-cutting).

### sceKernelPread
- **Signature:** `int64_t sceKernelPread(int d, void* buf, size_t nbytes, int64_t offset)` (AnyPS5
  `Stdio.cpp:1765`; Kyty `FileSystem.cpp:523`).
- **PS5 (as modelled):** a positioned read that does not move the file offset; a directory is
  EISDIR, a negative offset EINVAL, a non-seekable descriptor ESPIPE, a null buffer with a count
  EFAULT (`Stdio.cpp:565-572,1765-1775`). Kyty seeks and then reads, which moves the offset, and
  stops for counts above `UINT_MAX` (`FileSystem.cpp:523-577`).
- **Errors:** `0x80020015` EISDIR, `0x80020016` EINVAL, `0x8002001D` ESPIPE, `0x8002000E` EFAULT,
  `0x80020009` EBADF.
- **Ariel:** `pread(2)` (AnyPS5's semantics, which are POSIX's).
- **Sources:** above.

### sceKernelPwrite
- **Signature:** `int64_t sceKernelPwrite(int d, const void* buf, size_t nbytes, int64_t offset)`
  (AnyPS5 `Stdio.cpp:1777`; Kyty `FileSystem.cpp:579`).
- **PS5 (as modelled):** the write counterpart of `sceKernelPread`, same checks
  (`Stdio.cpp:1777-1785`; Kyty `FileSystem.cpp:579-633`).
- **Errors:** as `sceKernelPread`, plus ENOSPC.
- **Ariel:** `pwrite(2)`; a descriptor opened under `/app0` cannot be writable, so no extra check.
- **Sources:** above.

### sceKernelRead
- **Signature:** `int64_t sceKernelRead(int d, void* buf, size_t nbytes)` (AnyPS5 `File.hpp:21`;
  Kyty `FileSystem.cpp:427`).
- **PS5 (as modelled):** a directory descriptor EISDIR, a kqueue EOPNOTSUPP, null buffer EFAULT /
  EBADF, short reads as the host gives (AnyPS5 `Open.cpp:429-448`); Kyty: EPERM below 3, EFAULT,
  EBADF, EIO (`FileSystem.cpp:427-473`).
- **Errors:** `0x80020015` EISDIR, `0x8002000E` EFAULT, `0x80020009` EBADF, `0x80020023` EAGAIN,
  `0x80020005` EIO.
- **Ariel:** `read(2)`, SCE code.
- **Sources:** above.

### sceKernelRename
- **Signature:** `int sceKernelRename(const char* from, const char* to)` (AnyPS5 `Stdio.cpp:1886`).
- **PS5 (as modelled):** null `from` EFAULT, then as `rename`, the errno becoming an SCE code
  (`Stdio.cpp:1886-1890`).
- **Errors:** `0x8002000E` EFAULT and those of `rename`.
- **Ariel:** shared with `rename`.
- **Sources:** above.

### sceKernelRmdir
- **Signature:** `int sceKernelRmdir(const char* path)` (AnyPS5 `Stdio.cpp:1892`).
- **PS5 (as modelled):** a last component `.` / `..` is refused as in `rename`; a symbolic link
  ENOTDIR; not a directory ENOTDIR (ENOENT if missing); not empty ENOTEMPTY (`Stdio.cpp:1892-1934`).
- **Errors:** `0x80020002` ENOENT, `0x80020014` ENOTDIR, `0x80020042` ENOTEMPTY, `0x80020016`
  EINVAL, `0x80020005` EIO.
- **Ariel:** `unlinkat(dirfd, name, AT_REMOVEDIR)`; Linux ENOTEMPTY / EEXIST both become FreeBSD
  ENOTEMPTY 66; refused under `/app0`.
- **Sources:** above.

### sceKernelStat
- **Signature:** `int sceKernelStat(const char* path, struct stat* sb)` (AnyPS5 `File.hpp:24`;
  Kyty `FileSystem.cpp:698`).
- **PS5 (as modelled):** follows links; a trailing `/` on a non-directory is ENOTDIR; null `sb`
  EFAULT after the lookup (AnyPS5 `Open.cpp:502-541`). Kyty: null path or `sb` EINVAL, missing
  ENOENT (`FileSystem.cpp:698-753`).
- **Errors:** `0x80020002` ENOENT, `0x80020014` ENOTDIR, `0x8002000E` EFAULT, `0x8002003F`
  ENAMETOOLONG, `0x8002003E` ELOOP.
- **Ariel:** `fstatat(2)` and the conversion; write bits cleared under `/app0`.
- **Sources:** above.

### sceKernelTruncate
- **Signature:** `int sceKernelTruncate(const char* path, int64_t length)` (AnyPS5
  `Stdio.cpp:1986`).
- **PS5 (as modelled):** negative length EINVAL, empty path ENOENT, a directory EISDIR
  (`Stdio.cpp:1986-2014`).
- **Errors:** `0x80020016` EINVAL, `0x80020002` ENOENT, `0x80020015` EISDIR, host errors.
- **Ariel:** `truncate(2)` on the resolved path, refused under `/app0`.
- **Sources:** above.

### sceKernelUnlink
- **Signature:** `int sceKernelUnlink(const char* path)` (AnyPS5 `File.hpp:25`; Kyty
  `FileSystem.cpp:823`).
- **PS5 (as modelled):** a directory is EPERM, a `.` / `..` last component refused, missing ENOENT
  (ENOTDIR behind a file) (AnyPS5 `Open.cpp:556-615`; Kyty `FileSystem.cpp:823-865`, with EIO on
  failure).
- **Errors:** `0x80020001` EPERM, `0x80020002` ENOENT, `0x80020014` ENOTDIR, `0x80020005` EIO.
- **Ariel:** `unlinkat(2)`; Linux EISDIR for a directory becomes EPERM (FreeBSD's answer, as both
  sources give it); refused under `/app0`.
- **Sources:** above.

### sceKernelUtimes
- **Signature:** `int sceKernelUtimes(const char* path, const struct timeval times[2])` with
  `timeval = {int64 tv_sec; int64 tv_usec}` (AnyPS5 `Stdio.cpp:2024`, `SceTypes.hpp:48-51`).
- **PS5 (as modelled):** sets access and modification times; null `times` = now; a `tv_usec`
  outside 0..999999 is EINVAL; an unreadable `times` EFAULT (`Stdio.cpp:1975-1984,2024-2036`).
- **Errors:** `0x8002000E` EFAULT, `0x80020016` EINVAL, `0x80020002` ENOENT.
- **Ariel:** `utimensat(AT_FDCWD-relative, path, {sec, usec * 1000} x2, 0)`, or null for now;
  refused under `/app0`.
- **Sources:** above.

### sceKernelWrite
- **Signature:** `int64_t sceKernelWrite(int d, const void* buf, size_t nbytes)` (AnyPS5
  `File.hpp:22`; Kyty `FileSystem.cpp:475`).
- **PS5 (as modelled):** a virtual directory EISDIR, a kqueue EOPNOTSUPP, null buffer EFAULT /
  EBADF (AnyPS5 `Open.cpp:450-467`); Kyty: EPERM below 3, EFAULT, EBADF, EIO
  (`FileSystem.cpp:475-521`).
- **Errors:** `0x80020015` EISDIR, `0x8002000E` EFAULT, `0x80020009` EBADF, `0x80020023` EAGAIN,
  ENOSPC.
- **Ariel:** `write(2)`, SCE code.
- **Sources:** above.

### sceKernelFtruncate
- **Signature:** `int sceKernelFtruncate(int d, int64_t length)` (AnyPS5 `Stdio.cpp:1141`).
- **PS5 (as modelled):** a directory, a socket or a negative length is EINVAL
  (`Stdio.cpp:1121-1143`).
- **Errors:** `0x80020016` EINVAL, EBADF, host errors.
- **Ariel:** `ftruncate(2)`.
- **Sources:** above.

# libkernel spec: files, summary table and board checks

Part of the libkernel files spec; the index is [files.md](files.md).

## Summary

**Supplied 2026-11-08, ahead of a trap** (the author asked for title A's missing imports as a set
after a stop 15 minutes into play): `sceKernelUnlink` / `unlink`, `sceKernelRmdir` / `rmdir`,
`sceKernelRename` / `rename`, `sceKernelTruncate`, `sceKernelFtruncate` / `ftruncate`,
`sceKernelFsync` / `fsync`, `sceKernelChmod` / `chmod`, `sceKernelFchmod` / `fchmod`,
`sceKernelUtimes` / `utimes`, `futimes`, `sceKernelPwrite`, as the sections below model them
(`kernel_file.c`). The POSIX names `fsync`, `ftruncate`, `chmod`, `fchmod`, `utimes`, `futimes` were
named by hash (`nid_names.tsv`). Ariel's choices where the sources say nothing: every change of the
tree goes through the parent folder opened beneath its mount root (so `..` cannot leave it); under
`/app0` EROFS (as `mkdir`); the mount root itself EBUSY (FreeBSD's answer for a mount point); a
rename between two mounts EXDEV (the mounts share one host file system, the console's do not).
`test_files` 195: each call, its refusals and the files' state after it.

| Function | Library | Used by | Class | Ariel on Linux (one line) |
|---|---|---|---|---|
| close | libScePosix | A, B: exe | host | `close(2)`; 0-2 -> EPERM; -1 + errno |
| fcntl | libScePosix | B: exe | host | `fcntl(2)` with FreeBSD command numbers and flag bits translated |
| mkdir | libScePosix | B: exe | host | `mkdirat(2)` on the resolved path; -1 + errno |
| open | libScePosix | A: exe | host | `sceKernelOpen` logic; -1 + errno |
| read | libScePosix | A: exe | host | `read(2)`; -1 + errno |
| rename | libScePosix | A, B: exe | host | `renameat(2)` on two resolved paths |
| stat | libScePosix | A, B: exe | host | `fstatat(2)` -> FreeBSD `struct stat`; -1 + errno |
| _close | libkernel | A, B: libc | host | same as `close` |
| _open | libkernel | A, B: libc | host | variadic `open`; mode read only with `O_CREAT` |
| _read | libkernel | A, B: libc | host | same as `read` |
| _write | libkernel | A, B: libc | host | `write(2)`; fd 1/2 reach Ariel's stdout/stderr |
| lseek | libkernel | A, B: libc | host | `lseek(2)`, whence 0-2 only |
| rmdir | libkernel | A, B: exe, libc | host | `unlinkat(AT_REMOVEDIR)`; -1 + errno |
| sceKernelAprResolveFilepathsToIdsAndFileSizes | libkernel | A: exe | adapt | resolve paths, keep an id -> (Linux path, size) table |
| sceKernelAprSubmitCommandBufferAndGetResult | libkernel | A: exe | adapt | run the buffer (reads = `pread` into title memory) on an APR queue |
| sceKernelAprWaitCommandBuffer | libkernel | A: exe | adapt | wait for the submission with that id to finish on its queue |
| sceKernelChmod | libkernel | A, B: libc | host | `fchmodat(2)`, mode & 07777 |
| sceKernelClose | libkernel | A, B: exe, libc | host | `close(2)`; SCE code |
| sceKernelDebugWriteCppExceptionInfo | libkernel | A, B: libc | stub | log type and `what()` to stderr, return 0 |
| sceKernelFchmod | libkernel | A: exe | host | `fchmod(2)`, mode & 07777 |
| sceKernelFstat | libkernel | A: exe | host | `fstat(2)` -> FreeBSD `struct stat` |
| sceKernelFsync | libkernel | A: exe | host | `fsync(2)` |
| sceKernelFdatasync | libkernel | D: exe | host | `fdatasync(2)` |
| sceKernelGetdents | libkernel | A, B: exe, libc | adapt | `getdents64(2)` re-encoded as FreeBSD records, resume offset kept |
| sceKernelLseek | libkernel | A: exe | host | `lseek(2)`; SCE code |
| sceKernelMkdir | libkernel | A, B: exe, libc | host | `mkdirat(2)`; SCE code |
| sceKernelOpen | libkernel | A, B: exe, libc | host | resolve, translate flags, `openat(2)` |
| sceKernelPread | libkernel | A: exe | host | `pread(2)` |
| sceKernelPwrite | libkernel | A: exe | host | `pwrite(2)` |
| sceKernelRead | libkernel | A, B: exe | host | `read(2)`; SCE code |
| sceKernelRename | libkernel | A, B: exe, libc | host | `renameat(2)`; SCE code |
| sceKernelRmdir | libkernel | A, B: exe | host | `unlinkat(AT_REMOVEDIR)`; SCE code |
| sceKernelStat | libkernel | A, B: exe, libc | host | `fstatat(2)` -> FreeBSD `struct stat`; SCE code |
| sceKernelTruncate | libkernel | A, B: libc | host | `truncate(2)` |
| sceKernelUnlink | libkernel | A, B: exe, libc | host | `unlinkat(2)`; a directory -> EPERM |
| sceKernelUtimes | libkernel | A, B: exe, libc | host | `utimensat(2)` from two `timeval`s |
| sceKernelWrite | libkernel | A, B: exe | host | `write(2)`; SCE code |
| unlink | libkernel | A, B: exe, libc | host | same as `sceKernelUnlink`; -1 + errno |
| sceKernelFtruncate | libkernel | A: exe | host | `ftruncate(2)` |

Counts: host 33, adapt 4, ariel 0, stub 1, unknown 0 (38 functions).

## Board checks to keep ready

All gfx-ok (no screen, no sudo), run from `ariel-run`'s self-test before a title starts:

1. `static_assert` on the FreeBSD `struct stat` offsets and size 0x78, the `dirent` header 8 bytes,
   `CommandBufferObject` 0x18, `flock` 32 bytes. Control: a field moved by one byte must fail.
2. A round trip on a scratch mount: create, write, `pread`, `stat`, `getdents` with a buffer that
   fits two records (the resume offset must return the third on the next call), rename, unlink.
   Control: a deliberately wrong `d_reclen` rounding must make the third call repeat or skip a name.
3. A write open, `mkdir` and `unlink` under `/app0` must be refused and the dump folder's listing
   must be byte-identical before and after.
4. errno: a failed `open` must leave FreeBSD ENOENT (2) and a failed non-blocking read FreeBSD
   EAGAIN (35) in the title's errno, not Linux's.

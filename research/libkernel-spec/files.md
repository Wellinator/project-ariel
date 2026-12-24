# libkernel spec: files

Scope: the 38 file-system functions the two titles import (POSIX descriptors and paths, their
`sceKernel*` twins, directory listing, and the three APR file-read calls), as the title loader of
`sdk/PROPOSAL-title-loader.md` will have to supply them, modelled on AnyPS5 and Kyty (evidence
level 3, nothing run on a PS5). The document is split by subject; each part stands alone.

- [files-model.md](files-model.md): scope, sources and path legend, and the cross-cutting facts
  (return conventions, errno, descriptors, path model and mounts, open flags, `stat` layout,
  directory records, libScePosix vs libkernel).
- [files-summary.md](files-summary.md): the summary table of the 38 functions (class, Ariel on
  Linux) and the board checks to keep ready.
- [files-posix.md](files-posix.md): the POSIX-named functions (`close`, `fcntl`, `mkdir`, `open`,
  `read`, `rename`, `stat`, `_close`, `_open`, `_read`, `_write`, `lseek`, `rmdir`, `unlink`) and
  "Lot hb4" (2026-11-19: the POSIX file rows of Hb and Hc, `flock`).
- [files-sce.md](files-sce.md): the `sceKernel*` functions (`sceKernelOpen`, `sceKernelRead`,
  `sceKernelGetdents`, `sceKernelStat`, `sceKernelUnlink`, ...).
- [files-apr.md](files-apr.md): the three APR calls (`sceKernelAprResolveFilepathsToIdsAndFileSizes`,
  `sceKernelAprSubmitCommandBufferAndGetResult`, `sceKernelAprWaitCommandBuffer`).

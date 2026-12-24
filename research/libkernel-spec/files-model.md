# libkernel spec: files, scope and cross-cutting facts

Part of the libkernel files spec; the index is [files.md](files.md).

Scope: the 38 file-system functions the two titles import (POSIX descriptors and paths, their
`sceKernel*` twins, directory listing, and the three APR file-read calls), as the title loader of
`sdk/PROPOSAL-title-loader.md` (option 5A, the NID table; option 6, "`/app0` = the dump's folder")
will have to supply them. Sources, both read only and both evidence level 3 per
`docs/PS5-ALIGNMENT.md`: AnyPS5 commit `6c1efc7` (GPL-2.0-only; read as a reference, no code
copied) and Kyty commit `4733b7e`. Nothing here was run on a PS5 or on the board; every behaviour
below is how the emulators model it. Kyty is a PS4 emulator and covers only a subset (open, close,
read, write, pread, pwrite, lseek, stat, fstat, unlink, mkdir, getdents); APR exists only in AnyPS5.

Path legend (relative to each tree's root), used in the citations below:

| Short | Full path |
|---|---|
| AnyPS5 `Stdio.cpp` | `core/libs/prx/libkernel/File/src/Stdio.cpp` |
| AnyPS5 `Open.cpp` | `core/libs/prx/libkernel/File/src/Open.cpp` |
| AnyPS5 `File.hpp` / `FileFlags.hpp` | `core/libs/prx/libkernel/File/include/` |
| AnyPS5 `DescriptorControl.cpp` / `NativeStat.cpp` | `core/libs/prx/libkernel/File/src/` |
| AnyPS5 `KernelErrors.hpp` | `core/libs/prx/libkernel/KernelErrors.hpp` |
| AnyPS5 `SceTypes.hpp` | `core/libs/SceTypes.hpp` |
| AnyPS5 `General.cpp` / `Rename.cpp` / `Process.cpp` | `core/libs/prx/libc/src/` |
| AnyPS5 `RenameDot.hpp` / `FilesystemError.hpp` | `core/libs/prx/libc/include/` |
| AnyPS5 `AppMetadata.cpp` | `core/libs/prx/libkernel/AppMetadata/src/AppMetadata.cpp` |
| AnyPS5 `AppContent Export.cpp` | `core/libs/prx/libSceAppContent/Export.cpp` |
| AnyPS5 `Apr.cpp` / `AprCommandBuffer.hpp` | `core/libs/prx/libkernel/Apr/src/`, `.../Apr/include/` |
| AnyPS5 `Coredump.cpp` | `core/libs/prx/libkernel/System/src/Coredump.cpp` |
| AnyPS5 `ARCHITECTURE.md`, `debt/*.md` | `docs/dev/ARCHITECTURE.md`, `docs/dev/debt/` |
| Kyty `FileSystem.cpp` | `source/emulator/src/Kernel/FileSystem.cpp` |
| Kyty `FileSystem.h` | `source/emulator/include/Emulator/Kernel/FileSystem.h` |
| Kyty `LibKernel.cpp` | `source/emulator/src/Libs/LibKernel.cpp` |
| Kyty `Errno.h` | `source/emulator/include/Emulator/Libs/Errno.h` |

## Cross-cutting facts

- **Two return conventions.** A `sceKernel*` function returns 0 or a non-negative count on
  success and `0x80020000 | errno` on failure, with the errno in **FreeBSD** numbering (AnyPS5
  `KernelErrors.hpp:4-6`; Kyty `Errno.h:197-300` lists the same codes as literals). The POSIX
  names (`open`, `_open`, `read`, `close`, `unlink`, ...) return -1 and store the FreeBSD errno
  in the thread's errno; both sources derive it as the low 16 bits of the `sceKernel*` code
  (AnyPS5 `Stdio.cpp:604-619`; Kyty `Errno.h:11-34,192-195`, where an out-of-range code becomes
  `POSIX_EOTHER` 1062, `Errno.h:184`). Codes this group returns: EPERM `0x80020001`, ENOENT
  `..02`, EIO `..05`, EBADF `..09`, EACCES `..0D`, EFAULT `..0E`, EEXIST `..11`, ENOTDIR `..14`,
  EISDIR `..15`, EINVAL `..16`, ESPIPE `..1D`, EMLINK `..1F`, EAGAIN `..23` (35), EOPNOTSUPP
  `..2D` (45), ELOOP `..3E` (62), ENAMETOOLONG `..3F` (63), ENOTEMPTY `..42` (66), EDQUOT `..45`
  (69), EOVERFLOW `..54` (84), plus EXDEV `..12` (18) and EROFS `..1E` (30) where Ariel proposes
  them (AnyPS5 `KernelErrors.hpp:8-108`, `Stdio.cpp:518-535`; Kyty
  `Errno.h:232,283` for EAGAIN and EOVERFLOW).
- **errno lives behind `__error`.** The title and its `libc.prx` reach errno through libkernel's
  `__error` (NID `9BcDykPmo1I`, imported by both titles, executable and libc). AnyPS5 returns the
  host thread's own `errno` from it and always stores FreeBSD values there (`Process.cpp:244-246`);
  Kyty keeps a separate `thread_local int` (`source/emulator/src/Libs/Errno.cpp:7-12`). Ariel: a
  separate per-thread `int` (Kyty's way), so glibc calls inside Ariel never leave a Linux number in
  the title's errno.
- **errno translation.** Linux errno numbers are not FreeBSD's for every value. AnyPS5 passes host
  values 1-34 through and remaps EAGAIN, EDEADLK, ENAMETOOLONG, ENOTEMPTY, ELOOP, EDQUOT and
  EOVERFLOW by name, everything else to EIO (`Stdio.cpp:579-597`; `Open.cpp:185-210`). Ariel: one
  table keyed by the Linux **symbol** (`ENOENT -> 2`, `EAGAIN -> 35`, `EDEADLK -> 11`, ...), with
  the FreeBSD numbers taken from `KernelErrors.hpp:8-105`; an unmapped Linux errno logs once and
  becomes EIO. No numeric Linux value is written by hand.
- **Descriptors.** Both sources hand the title small integers. AnyPS5 uses the host descriptor
  numbers themselves (`Open.cpp:285,330`); Kyty allocates its own from 3 up and answers EPERM for
  0-2 in every `sceKernel*` call (`FileSystem.cpp:22,399-402,433-436`). Both refuse to close the
  standard streams with EPERM (AnyPS5 `Open.cpp:413`, `Stdio.cpp:903`; Kyty
  `FileSystem.cpp:399-402`). Ariel: Linux descriptors as they are (the PS5's are FreeBSD
  descriptors, kernel integers, so this is the closest), plus a small side table per descriptor
  (open flags as the title gave them, "directory", "under `/app0`") for the cases below that need
  PS5 state; `close` of 0-2 answers EPERM.
- **Path model.** The title sees FreeBSD absolute paths; the emulators map a prefix to a host
  folder:
  - AnyPS5: the guest root `/` is the host working directory (`General.cpp:322-326`), so `/app0`
    is `<cwd>/app0`; `/data` and `/download0` are folders created beside it when the title has
    `param.json` / `param.sfo` (`/download0` only when its download-data size is non-zero)
    (`AppMetadata.cpp:99-122`); `/temp0` is blocked until `sceAppContentTemporaryDataMount2`
    mounts it and blocked again after unmount (`AppContent Export.cpp:28,48-54,234-258`);
    `/download1`, `/download2` are known mount names (`AppContent Export.cpp:70`);
    `/savedata<N>` is aliased to the save folder at mount time (`libSceSaveData.native/Export.cpp:
    1160-1163`); `/mnt/sandbox/<titleId>_000/app0` is an alias of `/app0`
    (`AppMetadata.cpp:62-65,85-97`; `debt/libkernel.md:405`); `/dev/random`, `/dev/urandom` and
    `/dev/null` are special-cased (`core/libs/prx/libc/src/FileAndHeap.cpp:467,473`;
    `Open.cpp:382-388`); `/system/common/cert/CA_LIST.cer` is supplied by a provider
    (`core/libs/prx/libkernel/File/src/SandboxCertificates.cpp:133-135`).
  - AnyPS5 limits: 1023 bytes for a path and 255 for one component, ENAMETOOLONG beyond either
    (`General.cpp:385-400`); relative paths are taken from the current directory (`:406`);
    `\` is read as `/` (`:401`); a component that does not exist exactly is matched ASCII
    case-insensitively, exact names first, an ambiguous match is an error (`General.cpp:277-294`,
    `debt/libc.md:283`, which records titles asking for names that differ in case from the
    dump's; PS5 behaviour unverified).
  - Kyty: a mount table of (host folder, guest prefix) pairs, prefix match on the directory part
    (`FileSystem.cpp:166-227`); the launcher mounts the title folder at `/app0`
    (`source/launcher/src/MainDialog.cpp:272`), save data mounts its own
    (`source/emulator/src/Libs/LibSaveData.cpp:153`).
  - **Ariel**: a fixed mount table built at launch: `/app0` -> the dump's folder (read only, see
    below), `/data`, `/download0`, `/temp0`, `/savedata<N>` -> folders of the system root that
    holds the console's tree (`sdk/PROPOSAL-storage-layout.md`, 2026-11-10: `<root>/data` shared
    by every title, `<root>/user/download/<title id>`, `<root>/user/temp/<title id>`,
    `<root>/user/home/<user %08x>/savedata_prospero/<title id>/<name>`), `/dev/null`,
    `/dev/random`, `/dev/urandom` -> the Linux devices; `/temp0` and `/savedata<N>` answer ENOENT
    until their libraries mount them, as in AnyPS5. Since 2026-11-16 (`sdk/PROPOSAL-install.md`,
    1D, corrected the same day) `/mnt/sandbox/<own title id>_000/app0[/...]` is read as
    `/app0[/...]` with its rules (read only, EROFS for a write): the path is rewritten in
    `normalize()` and in the module loader's `ariel_app0_path()`, so the file calls and
    `sceKernelLoadStartModule` see it the same way; each use is logged with both paths. Exact
    names only, the own id only (param.json's `titleId`), the `app0` part followed by `/` or the
    end. The folders it passes through (`/mnt`, `/mnt/sandbox`, `/mnt/sandbox/<own id>_000`)
    answer `stat` / `lstat` / `access` as read-only folders with `/app0`'s attributes (FreeBSD
    resolves a path only through folders it can look up; their own attributes have no source),
    and `access` W on them is EROFS. Listing, opening or making them, any other name under
    `<own id>_000` and any other id answer ENOENT (no source says what a retail title gets).
    Sources: title H names the form for its own id (rank 4), AnyPS5 aliases it (rank 6). Any other absolute prefix answers ENOENT and is
    logged with its name (the next mount to add). Lookup: exact first, then the case-insensitive
    fallback, logged when it fires. Calls take the resolved Linux path with `openat` & co. on a
    descriptor of each mount root, so `..` cannot climb out of a mount.
  - **Writes under `/app0`**: the proposal forbids writing next to the dump. Ariel refuses any
    create, write-open, rename, unlink, mkdir, rmdir, chmod, truncate or utimes under `/app0`. The
    error code a PS5 returns there is not in the sources. Proposed: EROFS `0x8002001E` (the code
    exists, AnyPS5 `KernelErrors.hpp:37`; that FreeBSD answers a write on a read-only mount with
    it is FreeBSD semantics, not checked in a source).
- **Open flags.** The FreeBSD values, as both sources use them: `O_RDONLY 0`, `O_WRONLY 1`,
  `O_RDWR 2`, `O_ACCMODE 3`, `O_NONBLOCK 0x4`, `O_APPEND 0x8`, `O_FSYNC`/`O_SYNC 0x80`,
  `O_NOFOLLOW 0x100`, `O_CREAT 0x200`, `O_TRUNC 0x400`, `O_EXCL 0x800`, `O_DSYNC 0x1000`,
  `O_DIRECT 0x10000`, `O_DIRECTORY 0x20000` (AnyPS5 `FileFlags.hpp:6-20`; Kyty
  `FileSystem.cpp:290-299`), `O_CLOEXEC 0x100000` (AnyPS5 `DescriptorControl.cpp:73`). The Linux
  bits differ for most of these, so Ariel translates each named bit to the Linux symbol of the same
  name from `<fcntl.h>` (never a numeric copy), keeps the access mode as is (same 0/1/2), maps
  `O_FSYNC`/`O_SYNC` to Linux `O_SYNC` and `O_DSYNC` to `O_DSYNC`, drops `O_DIRECT` with a log
  line (AnyPS5 drops it, `Open.cpp:168-182`; Kyty stops on it, `FileSystem.cpp:301`; Linux
  `O_DIRECT` adds alignment rules the PS5 call does not state), and refuses any unknown bit with
  EINVAL and a log line. Invalid combinations: access mode 3, or `O_CREAT|O_EXCL|O_DIRECTORY`
  together, are EINVAL before any lookup (AnyPS5 `FileFlags.hpp:24-27`, `Open.cpp:376`).
  `O_NOFOLLOW` on a symbolic link is EMLINK on FreeBSD; AnyPS5 checks it itself
  (`Open.cpp:266-269`); Ariel maps Linux's ELOOP answer for that case to EMLINK.
- **stat layout** (FreeBSD amd64, the pre-ino64 `struct stat`; both sources declare the same
  fields, AnyPS5 `SceTypes.hpp:212-230`, Kyty `FileSystem.h:15-36`; Kyty also keeps FreeBSD's two
  zero-width padding bit-fields). Offsets by natural alignment (computed here, not asserted in
  either source; Ariel adds `static_assert`s): `st_dev u32 0x00`, `st_ino u32 0x04`,
  `st_mode u16 0x08`, `st_nlink u16 0x0A`, `st_uid u32 0x0C`, `st_gid u32 0x10`,
  `st_rdev u32 0x14`, `st_atim 0x18`, `st_mtim 0x28`, `st_ctim 0x38` (each `{i64 tv_sec; i64
  tv_nsec}`, AnyPS5 `SceTypes.hpp:43-46`), `st_size i64 0x48`, `st_blocks i64 0x50`,
  `st_blksize u32 0x58`, `st_flags u32 0x5C`, `st_gen u32 0x60`, `st_lspare i32 0x64`,
  `st_birthtim 0x68`; size 0x78. Linux `struct stat` has another order and width, so every stat
  call fills this struct field by field: AnyPS5 truncates `st_dev`, `st_ino`, `st_rdev` to 32 bits
  and `st_nlink` to 16, copies times with nanoseconds, and uses `st_ctim` for `st_birthtim` on
  Linux (`NativeStat.cpp:203-230`); it forces `st_blksize = 0x10000` for every directory, as a PS4
  Pro reported for `/app0`, because titles size their `getdents` buffer from it
  (`NativeStat.cpp:236`; `debt/libkernel.md:196`). The `st_mode` type bits (`0170000` mask,
  `0040000` dir, `0100000` file, `0120000` link) are the same on both systems (AnyPS5
  `Stdio.cpp:1908`, `Open.cpp:507`; Kyty `FileSystem.cpp:728`). Kyty fills mode `0777` plus the
  type and `st_blksize 512` (`FileSystem.cpp:726-752`). Ariel: AnyPS5's conversion; for paths
  under `/app0` it also clears the write bits (0444 files / 0555 directories, the modes AnyPS5
  gives read-only archive entries, `debt/libc.md:347`).
- **Directory records** (`getdents`, FreeBSD `struct dirent`): `u32 d_fileno` at 0, `u16 d_reclen`
  at 4, `u8 d_type` at 6, `u8 d_namlen` at 7, the name from 8, NUL-terminated (AnyPS5
  `Stdio.cpp:1495-1496,1530-1539`; Kyty `FileSystem.cpp:919-924`). AnyPS5 packs records as
  `(8 + namlen + 1)` rounded up to 4 (`Stdio.cpp:1524`); Kyty writes one fixed 512-byte record per
  call (`FileSystem.cpp:920,926`). Names are at most 255 bytes (AnyPS5 `Stdio.cpp:1496`). `d_type`
  values: 4 directory, 8 regular file (Kyty `FileSystem.cpp:921`); AnyPS5 copies the Linux
  `d_type` through, treating `DT_*` as equal on both systems, and cites FreeBSD 11.4
  `sys/dirent.h` for `DT_REG`, `DT_DIR`, `DT_LNK` (`Stdio.cpp:1478-1489,1537`;
  `debt/libkernel.md:210`).
- **libScePosix vs libkernel.** The `libScePosix` imports (`close`, `fcntl`, `mkdir`, `open`,
  `read`, `rename`, `stat`) and the libkernel POSIX names (`_open`, `_read`, `_write`, `_close`,
  `lseek`, `rmdir`, `unlink`) are the same POSIX calls exported under two library names; AnyPS5
  implements each once (`Stdio.cpp:902-927,1145-1289`) and Kyty registers `stat` under its Posix
  library (`LibKernel.cpp:446-475`). Ariel: one function per call, entered in the NID table under
  each NID.
- **Ariel's mapping in one line:** everything here except APR is a direct Linux call (`openat`,
  `read`, `pread`, `fstatat`, `getdents64`, ...) after path resolution, flag and errno
  translation; no file cache, no descriptor emulation. Memory the title passes in is used as it
  is: the title's memory is the process's own (proposal option 4A).

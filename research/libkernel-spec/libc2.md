# Batch "libc 2": libSceLibcInternal for a stub libc.prx, stdio and the rest (2026-11-09)

Scope: `sdk/PROPOSAL-libc-internal.md` step 3 (option A, approved 2026-11-09). The last 51
functions and 1 data object of title H's 158 libSceLibcInternal imports (batch "libc 1",
`libc1.md`, took the other 106): stdio (31), the printf family (9), `strerror` / `strerror_r`,
time (5), `setjmp` / `longjmp`, `exit` / `_Exit` / `atexit` / `__cxa_atexit` / `abort`,
`_init_env`, `getprogname`, `__isthreaded`. Code: `system/libs/libc_stdio.c`; 52 rows in
`nid_table.c` (the names hashed, each found among H's unbound imports). Test:
`system/test_stdio.c`. As in batch 1, the rows are bound only for a stub `libc.prx`; titles A to C
keep the second instance of their own.

## Sources

FreeBSD 11.0 (`release/11.0.0`, level 1 for FreeBSD itself; that the PS5's libc keeps these
layouts is level 3, from H's imports of `__srget` and `__isthreaded`, which only FreeBSD's
headers produce): `include/stdio.h:115-183` (`struct __sFILE`, the `__S` flags), `:478-519` (the
`getc`, `feof`, `ferror`, `clearerr`, `fileno` macros), `lib/libc/stdio/flags.c` (`__sflags`),
`lib/libc/stdio/remove.c`, `sys/x86/include/setjmp.h:37` (`_JBLEN` 12), `lib/libc/amd64/gen/
setjmp.S`, `contrib/tzcode/stdtime/localtime.c:107` (`gmt[] = "UTC"`). AnyPS5 6c1efc7 (level 3,
read, not copied): `core/libs/prx/libc/src/StandardStreams.cpp:88` (`__isthreaded` 1),
`libc/src/Errors.cpp:1-89` (`strerror`), `libc/src/Process.cpp:157-262` (`exit`, `_Exit`,
`abort`, `atexit`), `libc/src/LocaleSupport.cpp:1283` (`_init_env`),
`libSceLibcInternal/Export.cpp:992` (`getprogname`).

## The FILE

| Point | Choice, source |
|---|---|
| Size | 0x1c8 bytes, the size of H's `libc.prx` `_Stdout` (`PROPOSAL-libc-internal.md`, facts) |
| FreeBSD's members | `_p` 0x0, `_r` 0x8, `_w` 0xc, `_flags` 0x10, `_file` 0x12, at FreeBSD's offsets (`stdio.h:116-120`, the members its macros read); the rest of `__sFILE` (0x138 bytes) is present and unused |
| Ariel's part | from 0x138: a check word, the glibc stream, the open list |
| The stream | glibc's `fopencookie` over the title's descriptor; the cookie calls Ariel's libkernel (`ariel_read`, `ariel_write`, `ariel_lseek`, `ariel_close`: `kernel_file.c`), so the title sees its mounts and its errno is set by those calls. glibc does the buffering, the conversions of `vfprintf` and the locking |
| `__isthreaded` | 1 (AnyPS5): FreeBSD's macros then call the functions. Still, `_r` stays 0 so an inline `getc` always calls `__srget` (which puts it back to 0), and `_flags` carries `__SEOF`, `__SERR` and the access bits after every call, so the `feof` / `ferror` / `clearerr` / `fileno` macros read true values even with `__isthreaded` 0 |
| Modes | FreeBSD `__sflags`: `r`, `w`, `a`, `+`, `b` ignored, `x` (with `r` refused, EINVAL), `e` and `v` accepted and ignored; a bad mode EINVAL; created files 0666 |
| Access | a read on a stream without read access, or a write without write access: EBADF and `__SERR` (FreeBSD `__srefill`, `prepwrite`), before glibc sees it |
| Standard streams | three static FILEs on descriptors 0, 1, 2 (FreeBSD's `__sF`), made by the loader for a stub `libc.prx` (`ariel_libc_stdio_init`), aimed at by `__stdinp` / `__stdoutp` / `__stderrp`; stdin fully buffered, stdout line-buffered (Ariel's choice: it is the run's log), stderr unbuffered (FreeBSD `findfp.c`) |
| Other FILEs | in the title's heap (`ariel_heap_malloc`), as FreeBSD's `__sfp` takes its from `malloc` |
| Bad pointer | a pointer that is not an open FILE of Ariel's stops the run naming the call (the heap's rule, `libc1.md`) |

| Function | Behaviour |
|---|---|
| `fopen`, `fdopen` | the mode, then Ariel's `open` (or the given descriptor; its own open flags are not checked against the mode, FreeBSD's `fcntl` check is not reproduced) |
| `fclose` | flushed and closed; the standard descriptors stay open (Ariel's `close` refuses 0 to 2); the FILE's `_flags` 0 |
| `freopen` | the old stream closed, the new path opened into the same FILE; a null path reopens the same descriptor with the new mode. For a standard stream the new descriptor keeps its own number (FreeBSD `dup2`s it onto 0 to 2: not reproduced; the title reaches the stream through the FILE) |
| A free standard stream (added 2026-11-18, Hc) | a standard stream that `fclose` or a failed `freopen` left free (`_flags` 0; FreeBSD `freopen.c:192-198` "set it free") is still a FILE, as FreeBSD's static `__sF` entries are: `fflush` 0 (`fflush.c:75-76`: neither `__SWR` nor `__SRW`), `fclose` EOF and EBADF (`fclose.c:126-129`), `freopen` with a path opens it again (`freopen.c:136-139`; without a path EBADF, Ariel's reading), reads and writes EOF with EBADF and `__SERR` (`__srefill` / `__swsetup`), `feof` / `ferror` / `clearerr` on its flags. Any other call on it stops the run naming the call (no FreeBSD answer read). A heap FILE is freed as before (FreeBSD keeps it in its pool: a call on it after its close is not modelled). Sources: FreeBSD release/11.0.0 `lib/libc/stdio/` |
| `remove` | Ariel's `unlink`, then `rmdir` when that says EISDIR or EPERM (FreeBSD: `lstat`, then one of them) |
| `fgetc`, `getc`, `fgets`, `fread`, `fputc`, `putchar`, `fputs` (0 on success), `puts` (`'\n'` on success), `fwrite`, `vfprintf`, `fprintf`, `printf` | glibc's on the stream, the access checked first |
| `fflush` | NULL flushes every open stream with write access |
| `setvbuf` | glibc's (`_IOFBF` 0, `_IOLBF` 1, `_IONBF` 2 on both) |
| `fseek`, `fseeko`, `ftell`, `ftello` | glibc's; an error glibc raises itself (a bad `whence`) copied to the title's errno |
| `feof`, `ferror`, `clearerr`, `fileno` | from the stream, `_flags` kept in step |
| `__srget` | Ariel's `fgetc`, `_r` back to 0 (`libc_internal.c` calls it; batch 3b's instance hook) |

## The rest

| Function | Behaviour, source |
|---|---|
| `snprintf`, `sprintf`, `vsnprintf`, `vsprintf`, `swprintf` | bound to glibc's own (no FILE, the same ABI) |
| `asprintf`, `vasprintf` | the string in the title's heap; on failure `*out` NULL, -1, ENOMEM (FreeBSD `vasprintf.c`) |
| `sscanf` | glibc's `__isoc99_vsscanf`: C99's `%a` (a float, as FreeBSD's), not glibc's GNU `%as` (an allocation) |
| `strerror`, `strerror_r` | AnyPS5's text (`Errors.cpp`, which differs from FreeBSD 11's `errlst.c`: 0 "No error", 30 "Read-only filesystem", 95 and 96 not named, eight extended numbers, else `error_code=0x%08x`). `strerror` in a per-thread buffer; `strerror_r` compares the length with 23 first: below it, ERANGE and nothing written; from it up, the text cut to fit and 0, and a null buffer stops the run. The title's errno is kept |
| `time`, `strftime` | bound to glibc's own; `struct tm` has the same members and offsets on both (`tm_gmtoff` 40, `tm_zone` 48: a static assert) |
| `localtime`, `gmtime`, `mktime` | glibc's `localtime_r` / `gmtime_r` / `mktime` in the process's zone (the same zone `kernel_tz.c` answers); per-thread result buffers (FreeBSD's when threaded); `gmtime`'s zone "UTC" (FreeBSD; glibc says "GMT"); an overflow EOVERFLOW 84 |
| `setjmp`, `longjmp` | FreeBSD's `setjmp.S` line for line: words 0 the return address, 1 rbx, 2 rsp, 3 rbp, 4 to 7 r12 to r15, 8 the x87 control word and mxcsr, 9 and 10 the signal mask through Ariel's `_sigprocmask` (`kernel_signal.c`); `longjmp(jb, 0)` returns 1; mxcsr's exception flags kept |
| `atexit`, `__cxa_atexit` | kept in one list; `atexit(NULL)` 0 and nothing kept (AnyPS5 `Process.cpp:252`); the dso is not kept (no `__cxa_finalize` is imported) |
| `exit` | the handlers last-registered first (one registered while they run runs too), every stream flushed, then the run ends with the code (`[exit] the title called exit(N)`) |
| `_Exit` | the run ends at once: no handlers, no flush |
| `abort` | the streams flushed (AnyPS5 `Process.cpp:227-238`), the run stopped naming the caller |
| `_init_env` | nothing: AnyPS5 sets up the heap there, Ariel's grows on the first allocation |
| `getprogname` | libkernel's `__progname`, "eboot.bin" (`kernel_process.c`; AnyPS5) |
| `__isthreaded` | an int, 1 |

`exit`'s C name is `ariel_libc_exit` (libkernel's `_exit` already has `ariel_exit`):
`check_nids.py` accepts `ariel_libc_` + the name for that case.

## Not judged

The printf conversions FreeBSD has and glibc lacks, or the reverse (FreeBSD's `%D` / `%O` / `%U`,
glibc's `%m`); the last digits of floating-point output (both round correctly; not compared on
the console); `strftime`'s locale-dependent conversions beyond the C locale; what the console's
libc does when the zone changes while the title runs.

## Checks

`test_stdio`: 106 checks. The layout (`_file` and `_flags` of the standard streams, the access
bits of each mode); write, flush, close, read back (`fprintf`, `fputs`, `fputc`, `fwrite`,
buffering seen on disk, `fgets`, `fgetc`, `getc`, FreeBSD's inline `getc` macro through
`__srget` with `_r` back to 0, `fread`, `fseek` / `ftello`, a short read and `__SEOF`,
`clearerr`, a bad `whence` EINVAL); a write to a read stream (EBADF, `__SERR`, `ferror`); the
modes (a bad one, `rx`, a missing file ENOENT, `wx` EEXIST, append and its `ftell`, `r+b`);
`setvbuf` unbuffered; `fdopen`, `freopen`, `remove` of a file, a directory and a missing path;
`printf` and `puts` on the title's stdout; `asprintf` in the title's heap; `sscanf` `%a`;
`strerror` and `strerror_r` (the cut, ERANGE, errno kept); `gmtime`, `localtime`, `mktime`
normalising, `strftime` in a fixed zone; `setjmp` / `longjmp` (the mask saved and restored, a
volatile local, `longjmp(0)` = 1, four `_sigprocmask` calls); `exit` (the code, the order "BA",
the streams flushed), `_Exit` (the code, nothing flushed), `abort`, a foreign FILE and a null
`strerror_r` buffer stopping the run. Controls, both seen: glibc's `strerror(30)` ("Read-only
file system") fails the console-text check; glibc's `fputc` on a read stream leaves the title's
errno at 0, not EBADF.

Board `20261109-192952-system`: run-a, run-b 45 s exit 0 (unchanged), run-c unchanged
(`sceRtcGetCurrentClockLocalTime`), run-h: eboot.bin 351 import slots from Ariel, no
libSceLibcInternal import left to a trap. H runs its start-up: the stub `libc.prx` notice, its
`atexit` handlers, `freopen` of stdout and stderr to its log file under `/data` with
`setvbuf` and `vfprintf` into it, its log rotation (`rename`), two threads, direct memory, the
heap's first 16 MiB flexible map, its own GL on AGC (`[HUI] gl 4.6 ... renderer="PS5 AGC"`, four
programs built), and stops at libSceAgc `kW3GLb7QfPg` (name not known, `eboot.bin+0x27178a`).

## Lot hb5 (2026-11-19): ungetc, rewind, vsscanf, getcwd (Hb and Hc)

- `ungetc` (`-LFO7jhD5CE`): a free stream EBADF and EOF; a stream not open for reading EOF with no
  flag and no errno (FreeBSD `ungetc.c`; AnyPS5 5e58891 `libc/src/StandardStreams.cpp:255-264`);
  otherwise glibc's pushback on Ariel's FILE, which clears end-of-file as FreeBSD's.
- `rewind` (`3QIPIh-GDjw`): `fseeko` to 0, the errno kept when it succeeds, the error and
  end-of-file flags cleared either way (AnyPS5 `FileAndHeap.cpp:880-884`).
- `vsscanf` (`UTrpOVLcoOA`): `sscanf` with the title's `va_list` (the SysV one on both), the same
  narrow-only check.
- `getcwd` (`DYivN1nO-JQ`): Ariel has no `chdir` and a relative path answers ENOENT, so the
  working directory is the root, where AnyPS5's starts (`General.cpp:328, 982-1001`): "/"; size 0
  EINVAL, too small ERANGE (34), a null buffer one from the title's heap. A `chdir` would come with
  its own row.

Tests in test_stdio; control 5: the host's `getcwd` answers the host's folder, not "/".

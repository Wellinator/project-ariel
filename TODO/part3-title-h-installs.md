# TODO: Part III: title H, installs and its apps

Part of the TODO index: [`TODO.md`](../TODO.md). Part III, title H (open-source homebrew store) first part: installs from H and the three apps H installed (Ha, Hb, Hc, He, Hd, Hf).

  - [~] Title H (open-source homebrew store) in the tests: in the coverage (180 functions + 4 data unbound:
        libkernel 106, Http 20, LibcInternal 16 + 4, Net 10, ...; union of the four 648). Headless
        case `run-h` (`20261109-170530-system`): loads, runs libc's init and stops at its entry's
        first data import, libSceLibcInternal `zqJhBxAKfsc` (`eboot.bin+0xbb8d6`). Its `ET_DYN`
        payload ELFs (`lapy.elf`, `store-worker.elf`, `self-updater.elf`) are not started by the
        PS5's loader: H sends them to the jailbreak's ELF loader on port 9021 ("connecting to
        the loader on port 9021"); they import by plain names and need `libSceLibcInternal.sprx`,
        `libkernel_web.sprx`, `libSceNet.sprx`: a proposal after the sockets (batch 2c)
    - [ ] Later (the author, 2026-11-22: a large step of little value now): the payload loader,
          `sdk/PROPOSAL-payload-loader.md` (written, deferred, nothing decided). Seen on the
          board (`20261122-103317-shell-kms`): H offered its update to 01.000.120, opened
          `/app0/self-updater.elf`, connected to the loader (5 s) and reported "The update helper
          couldn't be started. Is the payload loader running?"; no crash, the store went on and
          installed three apps. Why it is large: every payload built with the payload SDK reads
          and writes kernel memory before its `main` (it finds each function it calls that
          way), so running one needs a gate for its system calls and a model of the kernel
          memory it reads (estimated 6 to 10 sessions); the cheaper way answers H's two
          protocols natively, for H only. Without it: H is updated by replacing its folder in
          `/data/homebrew/<id>` over SFTP or from a drive (not tried), and its `unregister` /
          `reclaim` jobs do not run. Its elevation helper is never sent on Ariel (`/data` is
          writable: `elevation status=0 path=existing` in the same log)
    - [~] Installs from H (`sdk/PROPOSAL-homebrew-install.md`, approved 2026-11-17, 1A-4A;
          supersedes `PROPOSAL-install.md` 2A). H's source (tag `v1.000.116`) showed its "The
          location isn't available" is `transaction.cpp:574`: `/data/homebrew` missing; its worker
          is optional (it unpacks in-process). Step 1 done (CPU): the runtime makes
          `/data/homebrew`; the launcher registers ShadowMountPlus's roots into `/user/app` and reads
          the library again (`register_test.sh` 19/19, controls seen); `libSceAppInstUtil`
          `Initialize` / `AppUnInstall` (`test_appinstutil` 19, controls seen)
      - [x] Amendment 2026-11-18 (A1-A3, CPU): two installs on the board (2026-11-17) were listed
            15 s after H returned, the author saw nothing arrive; the launcher now runs
            ShadowMountPlus's scheduler (inotify, a root scanned 10 s after its latest change, also
            while a title runs; the full resync suspended during a title, run at its end) and
            records an "installed" event in `struct state` (`reg_sched_test`, 3 controls seen)
      - [ ] Step 2, the board headless (`gfx-ok`): `run-h`, `/data/homebrew made` in its log
      - [ ] Step 3, on screen (the author, `launcher-play`): install a small app in H (job line
            `ok=1 ... worker=0`), the log's `[register] installed: <id>` about 10 s after H's
            last write, H still open; leave H: the launcher lists it at once; start it, uninstall it
            in H (`[appinst] ... uninstalled`), the launcher drops it
      - [ ] The "installed" notification drawn (the UI track: `struct state` `installed`,
            `installed_ns`; where, over Home or over a title, is its choice)
      - [ ] Open: the console's answer of `AppUnInstall` for an id not installed (Ariel stops)
    - [~] The three apps H installed (2026-11-18; labels Ha a DOOM port, Hb an Android / iOS app
          loader, Hc an N64 recompilation; `research/libkernel-spec/libc-hb1.md`): each stops at
          its first unbound import, not at an instruction. Unbound Ha 15, Hb 166, Hc 121, union
          198 (Hb and Hc share 97; all three `strncasecmp`, `mbrtowc`, `wcrtomb`)
      - [x] Lot hb1 (CPU): Ha's eight class A (`strncasecmp`, `mbrtowc`, `wcrtomb`, `wcschr`,
            `wmemmove`, `lldiv`, `fscanf`, `setbuf`) on the PS5's 16-bit `wchar_t`;
            test_libc_core 136 + 3 controls, test_stdio 3 controls
      - [x] Board (attended, the author present, 2026-11-18, deployed the 2026-11-18 commit by
            `20261118-203727-system`): Ha headless 20 s with no trap, 1197 flips at 60.1 fps
            (p99 16.67 ms), GPU 0.085 ms a frame, 2319 of 4096 sampled pixels not black; no
            ImeDialog or Http call reached (no button pressed)
      - [x] On screen from the launcher (the author, `20261118-204059-shell-kms`, answer y): Ha
            played 69 s with the pad (119 records with a button held), no trap, closed through Home
            (exit 0); 2408 flips, paced at 35 fps (p50 33.34 ms, two vblanks: the game's own
            35 Hz tic, as the original); 4 command buffers in all (it draws on the CPU)
      - [ ] The same run FAILED the launcher's own check after the return: last menu frame 1271
            of 2764800 pixels wrong (`[ERROR] pixels wrong`, exit 3), 0 wrong samples in its 240
            frames; first seen here (13 earlier exit-0 launcher runs: 0 wrong). Not Ha's picture:
            read the launcher's reference against what it drew after a title without `pic0.png`.
            (`20261118-221934-shell-kms`, 2026-11-18: 2 749 548 wrong, but judged in the runner's forced
            stop at its 300 s timeout, the lease revoked mid-title: not evidence either way)
      - [ ] Ha's `libSceImeDialog` (class C, the author decides the answer); Http and libc NIDs
            not named stay traps
      - [ ] Correction: batches libc 1 and 2 bind `wcslen`, `wmemchr`, `wmemcmp`, `wcsto*`,
            `swprintf` to glibc's 32-bit `wchar_t` (wrong on the PS5's 16 bits)
      - [x] Lot hb2 (CPU, `research/libkernel-spec/threads-hb2.md`): the 27 libkernel POSIX
            thread rows Hc imports (where it stopped, `sem_init`): `pthread_attr_get*` / `set*`
            (scope, stack, inherit, policy, param), `pthread_{get,set}schedparam` in libkernel,
            `sched_get_priority_{min,max}`, `pthread_setcanceltype`, `pthread_condattr_*`,
            `sem_*`; a thread on a title-supplied stack stops the run; test_threads 209 and
            test_sync 151, each with a second control
      - [x] Board (the author present, 2026-11-18, deployed the 2026-11-18 commit by
            `20261118-212845-system`): Hc headless `--until-trap` gets past `sem_init` (4
            semaphores made) and stops at its first thread: `scePthreadCreate` on a
            title-supplied stack of 0x200000 bytes at 0x400004000, inside the direct memory it
            mapped (`ariel_stop`, as designed); 91 functions + 4 data still unbound
      - [x] Threads on a title-supplied stack (`threads-hb2.md` open point 1, approved A, the
            FreeBSD model): the thread runs on the title's buffer, TCB and TLS on a small host
            stack, joiners woken after it leaves the buffer; test_threads 238 with control 3
      - [x] Board (the author present, deployed the 2026-11-18 commit by `20261118-214602-system`): Hc's first
            thread runs on its own 2 MiB stack, its main opens its log (writes under `/app0`
            refused, EROFS) and prints its banner (its name, "1.0.3 for the PS5"); then
            stops in `fflush`: 0x...0a8, an address inside `ariel-run` 0x1c8 below the stream
            `fflush` just accepted, "is not an open FILE of Ariel's libSceLibcInternal"
      - [x] Hc's `fflush` on a FILE Ariel did not know: its stdout, left free by
            `freopen("/app0/<name>.log", "a", stdout)` failing with EROFS; a free standard stream
            now answers as FreeBSD's (`libc2.md`, "A free standard stream"); test_stdio 4 of 4
            controls
      - [x] Board (the author present, deployed the 2026-11-18 commit by `20261118-221913-system`): Hc gets
            past both `fflush` calls and stops at `srand` (libSceLibcInternal `VPbJwTCgME0`, Hc
            only; named in the coverage table, missing from `nid_names.tsv`)
      - [x] Hc's `srand`: the seed becomes the whole 64-bit `rand` state, zero-extended (AnyPS5
            5e58891 `libc/src/Math.cpp:5019-5022`), `nid_names.tsv` rows for `rand` and `srand`;
            test_libc_core 140 with a glibc control
      - [x] Board (the author present, deployed the 2026-11-18 commit by `20261118-223654-system`): Hc gets
            past `srand`, starts SDL (joystick / sensor env, recursive mutexes), creates its audio
            thread "SDLAudioP2" on its own 2 MiB stack; that thread stops at libkernel `sigaddset`
            (`JUimFtKe0Kc`, Hc only) right after `sigemptyset`
      - [x] Hc's `sigaddset` (libkernel; AnyPS5 5e58891 `SignalSets.cpp:46-53`, FreeBSD's 128
            signals in four 32-bit words; test_kbatch3 161 with a glibc control)
      - [x] Board (the author present, deployed the 2026-11-19 commit by `20261119-082610-system`): Hc's audio
            thread blocks SIGHUP, SIGINT, SIGQUIT, SIGPIPE by `sigaddset`; main reads
            `/app0/recompcontrollerdb.txt` (SDL's controller database: fopen, fseeko / ftello,
            fread 20229 bytes, fclose) and stops at libSceLibcInternal `strlcpy`
            (`SfQIZcqvvms`, shared by Hb and Hc)
      - [x] Hc's `strlcpy` with `strlcat` from the same list (AnyPS5 5e58891 `Strings.cpp:696`,
            `StringExtensions.cpp:175`; test_libc_core 148, control: strncpy's cut copy)
      - [x] Board (the author present, deployed the 2026-11-19 commit by `20261119-083251-system`): Hc gets
            past `strlcpy`; reads its settings (`general`, `graphics`, `sound`, `controls`
            `.json` and `.bak` under `/app0`: absent; each `.temp` write refused EROFS), then
            `/app0/<name>.z64` (absent; its `remove` refused EROFS), then libunwind starts
            (`LIBUNWIND_PRINT_*` read), six signals go back to SIG_DFL (6, 11, 10, 4, 8, 12) and it
            calls libkernel `raise` (`0t0-MxQNwK4`, Hc only): reads as an uncaught exception
            ending in `abort`, because the owner's ROM is missing. Not verified by unwinding
      - [ ] Hc needs its owner's ROM in `/app0` (`<name>.z64`), and `/app0` writes for its
            settings: the author decides (where the homebrew loader on a PS5 puts them;
            Ariel keeps `/app0` read-only as the PS5's)
      - [x] libkernel `raise` (Hc; AnyPS5 `Signals.cpp:710-735`): ignored signals 0, SIG_DFL ends
            the run naming it (SIGABRT as abort), blocked / caught stop as not delivered;
            test_kbatch3 175, control: glibc's raise kills by the host signal. Board: not run
            (the author remote); Hc's run should now end at "raise(6): the default action ends
            the process (SIGABRT: abort)" until the ROM is there
      - [x] Hb (the author's call, 2026-11-19, Hc waiting for its ROM): on the 2026-11-19 commit it still
            stops first at libSceLibcInternal `mbtowc` (`6eU9xX9oEdQ`), early in main
      - [x] Hb's `mbtowc`: its own per-thread state (not mbrtowc's), a null source clears it
            and gives 0, the count capped at 3, incomplete or EILSEQ -1 (AnyPS5 5e58891
            `Multibyte.cpp:62-66, 120-122, 148-151`); test_libc_core 160, control: glibc's
            mbtowc in the C locale refuses e-acute
      - [x] Board (the author present, deployed the 2026-11-19 commit by `20261119-090939-system`): Hb gets
            past `mbtowc`; looks for `/app0/game.apk`, `.xapk`, `.apks` and `/app0/games`
            (absent), its `/app0/android.log` refused EROFS; opens two TCP listeners
            (socket, SO_REUSEADDR, bind, listen 4 and 1) and waits in `accept` on a thread on its
            own stack; main reads `DROID_NO_CRASH_HANDLER` and stops at libkernel `sigaltstack`
            (`sHziAegVp74`, Hb only), its crash handler
      - [x] Hb's `sigaltstack`: a per-thread record with FreeBSD 11's answers (kern_sig.c, AnyPS5
            `Signals.cpp:758`), never used: `sigaction` only records handlers and fault delivery
            is still open (the entry below "Raised-exception deferral"); test_kbatch3 168,
            control: Linux forgets a disabled stack. PS5-ALIGNMENT row
      - [x] Board (the author present, deployed the 2026-11-19 commit by `20261119-092328-system`): Hb gets
            past `sigaltstack`, installs handlers for 11, 10, 4, 8, 6 and ignores 13; reads
            `/app0/imports.txt` (474 slot offsets: its 465 GLOB_DAT + 9 JUMP_SLOT) and reports
            "328 of 474 without code"; sends the notification "Android started"; prints its
            banner (Hydroid 0.0.1, live log port 9025, web server 9026); reads
            `/app0/single_game.txt`, opens `/app0/game` (a directory), two `fstat`, and stops at
            libkernel `2G6i6hMIUUY` (no name in the coverage table; Hb and Hc both import it)
      - [x] Hb's `2G6i6hMIUUY` = `getdents` (the hash checked): the POSIX row over Ariel's
            `sceKernelGetdents`, -1 and errno (AnyPS5 `Stdio.cpp:1654`); test_files 323, control:
            the sce row gives the code
      - [x] Board (the author present, deployed the 2026-11-19 commit by `20261119-094629-system`): Hb runs
            with no trap to its own end: it sets core affinity, reserves a 64 KB JIT code cache
            at 0x1000000000, lists `/app0/game` by `getdents` (empty), prints "one-game app:
            com.robtopx.geometryjumplite isn't in /app0/game", "No game file: put the game in
            this app's game folder", tears its objects down and calls `exit`
      - [ ] Hb needs its game file (the APK named in `/app0/single_game.txt`) in `/app0/game`:
            the author supplies it (never in the repo); then run Hb again
      - [ ] Hb calls 328 of its 474 bound import slots "without code" (`memcpy`, `open` among
            them, which Ariel binds): find its test (disassemble the check after the
            `imports.txt` read: an address range? the target's bytes?) and what the console's
            loader gives that Ariel's does not. Not a stop: it runs on
      - [x] Lot hb3, the 18 math rows of Hb and Hc (`research/libkernel-spec/libc-hb3.md`):
            lot libc 1's approved model (the host's libm, the title's errno untouched); AnyPS5's
            msun with `tan(inf)` EDOM and `acos` `_Feraise` recorded, not judged
      - [x] getdents with an 8-byte buffer at the end of a folder answers 0, not EINVAL: as
            AnyPS5 (`Stdio.cpp:1545-1547`: EINVAL only when the first remaining record does not
            fit), no change
      - [x] Lot hb4, the POSIX file rows of Hb and Hc (`files-posix.md`, "Lot hb4"): `pwrite`,
            `truncate`, `sleep`, and the libkernel rows of `ftruncate`, `utimes`, `futimes`;
            test_files 328 with the control that the sce row gives the code
      - [x] `flock` (`files-posix.md`): FreeBSD's order and errors, the shared lock kept after a failed
            non-blocking upgrade (Linux drops it); test_files 338, control: the host drops it
      - [ ] Proposal first (the author decides): libkernel_sys `link` / `symlink` (a link target
            under the title's root may point outside it: how the root rule treats link
            targets) and `shm_open` (needs shared `mmap`, which stops today). Neither app has
            reached them
      - [x] Lot hb5 (`libc2.md`, "Lot hb5"): `ungetc`, `rewind`, `vsscanf`, `getcwd` ("/": no
            `chdir` in Ariel); test_stdio, 5 of 5 controls
      - [x] Lot hb6 (`research/libkernel-spec/libc-hb6.md`): ctype / wctype and the rune data,
            the "C" locale only (AnyPS5 `StdioExtras.cpp:97`): 5 new narrow rows and the 6 old
            glibc ones on one Dinkumware class table (a value outside -128..255 stops the run),
            the 18 wide rows and `btowc` / `wctob` on FreeBSD's `_RuneLocale`, exported with
            `__mb_cur_max` 1 and `__mb_sb_limit` 256 (the four unnamed data NIDs, by hash);
            test_libc_core 237, controls: glibc's `isalpha` bit, glibc's `wctype` handle.
            Board, load only (deployed the 2026-11-19 commit by `20261119-105638-system`, load-a pass; Hb and
            Hc `--load-only`, nothing of them ran): every libSceLibcInternal data import bound;
            unbound left Hb 81 functions + 2 data (libSceNet `in6addr_*`), Hc 32 functions
      - [x] Lot hb7 (`research/libkernel-spec/libc-hb7.md`): the locale group on the same "C"
            model: `setlocale`, `localeconv` (Dinkumware's `lconv`, `decimal_point` at 0x48),
            `strcoll`, `strxfrm`, `wcscmp`, `wcscoll`, `wcsxfrm` (16-bit units), `mbrlen`,
            `mbsrtowcs` (each its own per-thread state), `wcstombs`; test_libc_core 300,
            control 6: glibc's POSIX `lconv`. Board, load only (deployed the 2026-11-19 commit by
            `20261119-123935-system`, load-a pass; Hb and Hc `--load-only`, nothing of them
            ran): the 10 rows bound; unbound left Hb 71 functions + 2 data (libSceNet
            `in6addr_*`), Hc 22 functions
      - [ ] The rest of the 97 shared by Hb and Hc: the `wchar_t` correction above; then Hc's 24, Hb's 71 (with Hb's `pthread_attr_getstack`,
            `pthread_kill`, the timed / try rwlock rows). Hb needs its APK (it ends by itself
            without one), Hc its owner's ROM
    - [ ] Three more apps H installed, and Ha's early exit (the author's play session of
          2026-11-22, run `20261122-103317-shell-kms`, deployed the 2026-11-22 commit + local changes; labels
          Hd a web browser, He a game port, Hf a Java game runner; the log kept locally under
          `private/games/homebrew/`). H itself ran 245 s, installed them and left with exit 0; the
          launcher came back clean after all six launches (slowest 39.9 ms). Each new app stops
          at its first unbound import (AR-201), by design:
      - [ ] He: 17 functions unbound (libSceLibcInternal 11, libkernel 5, libSceSystemService
            1); stopped after 0.48 s at libSceLibcInternal `FM5NPnLqBc8` (`wcscpy` by the local coverage table, which Hb imports too; to be checked by its hash; no name in
            `nid_names.tsv`). Before it, `fopen("DbgLog.txt", "w")`, a relative path, got "no
            mount for this path" (ENOENT): what a title's working directory is on the PS5 is to
            be read in a source
      - [ ] Hd: 89 functions + 4 data unbound (libSceLibcInternal 58 + 1, libkernel 25 + 1,
            libSceImeDialog 6, libSceNet 0 + 2); stopped after 0.66 s at libkernel `JGfTMBOdUJo`
            (no name), right after `sceSysmoduleLoadModule(0xcf)`, an id not in Ariel's table
      - [ ] Hf: 83 functions + 1 data unbound (libSceLibcInternal 41, libkernel 36 + 1,
            libSceVideoOut 4, libSceAudioIn 2); stopped after 0.44 s at libkernel `0vTn5IDMU9A`
            (no name), a listening socket and a thread already made
      - [ ] Ha (ran 69 s on 2026-11-18) left by itself after 1.95 s, `LoadExec("exit")`, no
            Ariel error. Two things in the log, causes not established: (1) at its fourth frame
            the screen went "away" (no flip event in 1002 ms; the title logged "frame 3 never
            completed" and fell back to its CPU scaler; back by a modeset 506 ms later): the
            look of the open follow-up "B's flip events vanish after a launcher commit", not
            shown to be the same; (2) its first pad read had button bit `0x2000` set, and it
            exited: **the author pressed Circle then** (his answer, 2026-11-22), so the exit is
            the title's own and no press leaked from the launcher. Left open: (1) only
      - Hc again stopped for want of its ROM (AR-203, `raise(6)`), as before

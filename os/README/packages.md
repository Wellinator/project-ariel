# ArielOS image: Packages on the image

Part of [the ArielOS image document](../README.md): The libraries and programs the image builds: the launcher's and `ariel-run`'s libraries, the SDK, the launcher, `ariel-run`, the speech engine (eSpeak NG), the licence texts and the About list, SDL's controller database.

## The launcher's libraries (image 0.4)

The launcher (`shell/ariel_launcher`, built on Bazzite) needs `libdrm_amdgpu.so.1`,
`libdrm.so.2` and `libz.so.1` besides glibc's `libm` and `libc` (its NEEDED entries, `TODO/part1-phase6-image.md`,
"Image 0.4"); glibc 2.41 of the toolchain already covers its `GLIBC_2.38`. `arielos_defconfig`
adds Buildroot's own packages: `BR2_PACKAGE_LIBDRM` with only `BR2_PACKAGE_LIBDRM_AMDGPU`
(libdrm 2.4.124, `package/libdrm/Config.in`; the other drivers off, `libpciaccess` not pulled in)
and `BR2_PACKAGE_ZLIB` with the standard provider `BR2_PACKAGE_LIBZLIB` (zlib 1.3.2, the default
of the "zlib variant" choice in `package/zlib/Config.in`).

- The launcher is built today in the `ariel-dev` container with libdrm 2.4.134
  (`shell/README.md` on `main`); the image has 2.4.124. The launcher will be built against the
  image's own copy by the Buildroot toolchain (the next item of 0.4); the SDK's calls are
  checked against the built library in "The SDK on the image's toolchain" (below), the
  launcher's own with item 4b.
- Offline check (`check-image.py`, part of selftest check 10): each library by its soname in
  `/lib` or `/usr/lib` of the initramfs (glibc's default path), its links followed to a regular
  file, which `readelf` reads as an x86-64 shared object whose `SONAME` is that name. Control
  (selftest 12b): the same check with `ARIEL_LIBS_EXTRA=libariel_control.so.9` fails on that
  name only. The 0.4-dev image built before this step fails the check on all three names.
- Built 2026-11-13 (0.4-dev): `/usr/lib/libdrm.so.2.124.0`, `/usr/lib/libdrm_amdgpu.so.1.124.0`,
  `/usr/lib/libz.so.1.3.2`, each with its soname link; `rootfs.cpio` 14.1 MiB; the `.img.xz`
  22,288,608 bytes. `selftest` 0 failures 0 skipped (the image check now 33 checks), `test` 0
  failures.
- Not judged offline: that the libraries load and talk to amdgpu (QEMU has no AMD GPU); that is
  the launcher's first run on the board.
- **SQLite 3.50.4** (`libsqlite3.so.0`; Buildroot's `package/sqlite`, public domain,
  `sqlite.org/copyright.html`, the library only, its options at their defaults), since 2026-12-10:
  the launcher's record of installed titles, as the PS5 keeps its installed-app list in the SQLite
  file `/system_data/priv/mms/app.db` (`research/appdb-spec.md`;
  `TODO/part1-phase7-ui-design-a.md`, "SQLite for the record, later", step 3).
  `BR2_PACKAGE_SQLITE=y` in the defconfig, `sqlite` among the package `ariel-launcher`'s
  dependencies (its `Config.in` selects it). The `ariel-dev` container has Fedora 44's 3.51.x
  (`sqlite-devel`), the same soname. Since step 2 of `sdk/PROPOSAL-appdb.md` the launcher links
  it (`shell/Makefile`, `pkg-config sqlite3`; the package builds through that rule, so its link
  line needs no change) and `check-image.py` holds `libsqlite3.so.0` among the launcher's
  libraries; no image has been built with it yet.

## `ariel-run`'s libraries (image 0.4)

`sdk/PROPOSAL-image-libraries.md`, approved 2026-11-19 (1B, 2, 3, 5; point 4 withdrawn). The
title loader (`system/Makefile`; on the image since queue step 1, below) links FFmpeg and OpenSSL besides libdrm; the image
now carries them, built by the Buildroot toolchain:

- **FFmpeg 8.1.3, the board's version** (`libavcodec` 62.28.103 on both), as the project's own
  package `br2-external/package/ariel-ffmpeg` (Buildroot 2025.02 ships 6.1.5). The tarball's
  signature was checked by hand on 2026-11-19 ("Good signature", FFmpeg's release key `FCF9 86EA
  ... D676 58D8`, the fingerprint ffmpeg.org gives); its SHA-256 is in the package's `.hash`.
  The build is trimmed to the player (`system/libs/avplayer.c:506-508`):
  - LGPL only, shared libraries, no programs, no `avfilter` / `avdevice`, no network or
    hardware acceleration, x86 SIMD on;
  - decoders `h264 hevc vp9 aac opus`, demuxers `mov matroska`, the `file` protocol, `swscale`,
    `swresample`.

  A video needing anything else fails in `sceAvPlayerAddSource` with its codec in the log.
  `avplayer.c` and `test_avplayer.c` compile with `-Werror` against both 6.1.5 and 8.1.3.
- **OpenSSL 3.5.9** (`libssl.so.3`, `libcrypto.so.3`; the `openssl` program off) and
  **ca-certificates** at `/etc/ssl/certs/ca-certificates.crt`, the path `libs/ssl.c` opens, both
  Buildroot's.
- **nghttp2 1.64.0** (`libnghttp2.so.14`; Buildroot's `package/nghttp2`, MIT, the library only),
  since 2026-11-22: the HTTP/2 engine of libSceHttp2's version 3 requests
  (`system/libs/http_xfer.c`; `sdk/PROPOSAL-http2.md`, amendment 2, 2A and its decision 2, a
  shared library in the image). `BR2_PACKAGE_NGHTTP2=y` in the defconfig, `nghttp2` among the
  package `ariel-run`'s dependencies (its `Config.in` selects it). `check-image.py` holds the
  soname with the other libraries and in ariel-run's `NEEDED`. The `ariel-dev` container has
  Fedora 44's 1.68.0, the same soname. Built 2026-11-22 as packages only (`arielos_defconfig`,
  then `nghttp2 ariel-sdk-rebuild ariel-run-rebuild`): `/usr/lib/libnghttp2.so.14.28.3`, 235,608
  bytes before the image's strip; `http_xfer.c` compiles against 1.64.0 with no new warning under
  GCC 14; ariel-run's `NEEDED` gains `libnghttp2.so.14`. Not rerun: `build`, `selftest` and
  `test`, so the image's size, the image check's count (one more library) and the results below
  are still those of the dates they carry.
- **The wall clock.** TLS checks certificate dates. x86 reads the CMOS clock at boot
  (`read_persistent_clock64` -> `mach_get_cmos_time`), so no kernel option is needed. The QEMU
  test judges it (judgement 9, "The offline boot test" ([kernel-image/image-and-boot-test.md](kernel-image/image-and-boot-test.md))).
- **Cost:** `rootfs.cpio` 17.2 MB -> 34.8 MB (33.2 MiB of point 4's 64 MiB), resident in RAM while
  the system runs. FFmpeg is 9.3 MB of it (`libavcodec` 5.8), OpenSSL 7.0 (`libcrypto` 5.9), the
  bundle 1.2 MB. The `.img.xz` is 29,285,548 bytes. Trimming OpenSSL's algorithms is possible later.

Offline checks:
- `check-image.py` (selftest check 10) holds each of the seven new sonames like the launcher's
  three (an x86-64 shared object, `SONAME` matching). The bundle must be PEM certificates only,
  at least 100 of them.
- Controls: 12b (a library no package installs) still fails alone. 12e (new): the image's
  version file in the bundle's place fails the bundle check, and only it.
- QEMU judgement 9: the guest's `date -u +%s` over SSH within 120 s of the container's clock
  (QEMU's RTC is the host's UTC). Control: a boot with `-rtc base=1970-01-01` must be far off.

Result 2026-11-19, without the board:
- build: clean in Ariel's own code; the FFmpeg sources warn under GCC 14 (`-Wstringop-overflow`
  in `aacsbr_template.c`, `-Warray-bounds` in `vlc.c`), upstream's.
- `selftest`: 0 failures, 0 skipped. The image check has 51 checks (was 43): the seven sonames at
  `/usr/lib/libavcodec.so.62.28.103` ... `libcrypto.so.3`, the bundle with 120 certificates; 12b
  and 12e pass.
- `test`: 0 failures, 35 PASS. The clock was 2 s off; the 1970 control was 1,360,664,612 s off.
- `board-plan-smoke`: 0 failures, 16 PASS.

Not judged offline: decoding on the image (with `ariel-run`, the next step), a TLS handshake (the
board, with the network), and whether the board's RTC holds UTC (the next board session: `date -u`
against `hwclock -r` on Bazzite).

## The SDK on the image's toolchain (image 0.4, item 4a)

The package `ariel-sdk` (`br2-external/package/ariel-sdk/`, `BR2_PACKAGE_ARIEL_SDK` in
`arielos_defconfig`) builds `libariel.a` from this tree's `sdk/` with Buildroot's cross compiler,
against the image's own libdrm 2.4.124. `os/build.sh` mounts `sdk/` read only at `/work/sdk`
beside `/work/os`; Buildroot copies the local site into its build directory, so nothing is written
into the tree. `sdk/Makefile` is used as it is on Bazzite, with `CC` and `AR` set to the
toolchain's; its `pkg-config` calls find the staging libdrm through Buildroot's wrapper. The
library and its headers go to staging only (`usr/lib/libariel.a`, `usr/include/ariel/`): a static
library has no place on the target. The package also builds the SDK's board-free test
`test_display_flip`, which is not installed either.

- Selftest check 14 (`image/sdk-test.sh`): every object of `libariel.a` linked with
  `--whole-archive` into a program with an empty `main` against the target's `libdrm_amdgpu`,
  `libdrm`, `libm` and `libc` (an SDK call that libdrm 2.4.124 lacks, the SDK being developed
  against 2.4.134 on Bazzite, is an undefined reference there); each libdrm / libdrm_amdgpu name
  the archive asks for (`nm -u`) looked up among the target `.so` files' defined symbols;
  `test_display_flip` run under the target's own `ld-linux-x86-64.so.2` and libraries (no DRM
  device: it fakes the page flip). Controls: an object calling `amdgpu_ariel_control_absent`
  must fail the link on that name only, and the lookup must report that name missing and only it.
- Result 2026-11-13: 13 objects link; the 19 libdrm_amdgpu and 33 libdrm names are all in the
  image's 2.4.124 (the SDK calls `amdgpu_va_range_alloc`, present there; `amdgpu_va_range_alloc2`
  is only named in a comment of `device.h`); `test_display_flip` 18 checks, 0 bad. The build
  printed no compiler warning.
- Item 4b (`ariel_launcher`, `tests/perf/alu_test`): next section. Not judged offline: the library
  driving the GPU (the board).
- Since 4b every `os/build.sh build` runs `ariel-sdk-rebuild ariel-launcher-rebuild` first:
  Buildroot copies a local site once and again only on `<pkg>-rebuild` (`package/pkg-generic.mk`,
  the rsync stamp removed by `clean-for-rebuild`), so before that a change in `sdk/` after the
  first build would not have reached the image.
- Since 2026-12-01 each local package's build folder is removed first (`<pkg>-dirclean`, in
  `build` and `hot`): the copy is `rsync -au` (`pkg-generic.mk:228`), and `-u` keeps a file
  newer in the build folder than in the tree. Three sources instrumented for a diagnosis directly
  in the volume on 2026-11-30, never committed, rode along that way in every build until then
  (title D's launcher log: 497 MB of `[diag]` lines in 569 MB, and an OOM kill).
- Since 2026-12-18 the three packages built from the tree (`ariel-sdk`, `ariel-launcher`,
  `ariel-run`) copy only the files git does not ignore: `os/build.sh` (`source_lists`, in `build`,
  `hot` and `hot-launcher`) writes `git ls-files -co --exclude-standard` of their folders into
  `os/out/src-lists/`, and each package's `<PKG>_OVERRIDE_SRCDIR_RSYNC_EXCLUSIONS` gives it to the
  rsync (`--files-from ... --from0 --ignore-missing-args`). Before, a `build` beside the system
  check failed with `file has vanished` (rsync exit 24): the check removes and writes its outputs
  in the same folders (seen: `system/.dep/*/*.d`; also `system/.check/` stamps, relinked
  programs, `sdk/build/` objects), all git-ignored. Seen 2026-12-18: the forced check (exit 0) and
  a `build` (exit 0) at once, the packages' folders without `.check/`, `.dep/`, logs or check
  programs; a fix excluding only `.check` still failed on the `.d` files (the race's control).
  Control: `os/build-test.sh` part 7.

## The launcher on the image (image 0.4, item 4b)

The package `ariel-launcher` (`br2-external/package/ariel-launcher/`, `BR2_PACKAGE_ARIEL_LAUNCHER`)
builds, with Buildroot's cross compiler and the repository's own Makefiles, `shell/ariel_launcher`
and its three shaders, the launcher's two titles `tests/graphics/tri_kms` and
`tests/graphics/cube_kms` with their four shaders, and `tests/perf/alu_test` with `alu_aco.asb`
(the clock's proof on the board, plan A5). `os/build.sh` mounts `shell/`, `tests/graphics/`,
`tests/perf/`, `system/libs/` (two headers the launcher includes, `frame_ring.h` and
`root_rule.h`) and `tools/` read only under `/work/tree` at the same paths (only these:
`private/` and `captures/` never reach the builder). The SDK comes from staging (`libariel.a` of
`ariel-sdk`), placed at the tree's `sdk/` where the Makefiles look (`../sdk` from `shell/`,
`../../sdk` from `tests/graphics/` and `tests/perf/`), with `make -o <that name>` keeping their
rule that remakes the SDK from running. Outputs a host build may have left in the tree are
removed before the build, so every program and blob on the image is made by it. (Until
2026-11-18 these folders were `phase7/`, `phase3/` and `phase4/`: `main` renamed them,
`README.md`, "Repository layout"; the image followed in the merge of that day.)

**Where.** Under `/system/ariel/`: `/system` is the console's system mount
(`research/storage-layout-spec.md`, rank 4); the name `ariel` under it is Ariel's (the author,
2026-11-13). Inside, the repository's layout (`shell/`, `tests/graphics/`, `tests/perf/`), because the
programs open their files relative to their working directory: the launcher runs from
`/system/ariel` with no code change. The titles are the image's own
`br2-external/package/ariel-launcher/titles.conf`: the Triangle and the Cube, `audio = 0,3`, and no
`game =` line until `ariel-run` came to the image (2026-11-19, next section: the line is there now).

**The font atlas.** The launcher reads the linear atlas `shell/font/ui.r8`, which on Bazzite
`tools/fontc` makes in `ariel-dev` from Fedora 44's Noto Sans (`tools/fontc/README.md`). The image's
build makes it the same way (the author, 2026-11-13: fontc in the build, not a versioned atlas): the
host package `ariel-font` downloads `google-noto-sans-fonts-20251201-2.fc44.noarch.rpm` from Fedora
44's release tree, checked by SHA-256 (`ariel-font.hash`), takes the payload out with
`rpm-payload.py` (the RPM v4 layout: lead, signature header, main header; no `rpm2cpio` in the
builder), unpacks it with Buildroot's host `zstd` and `cpio`, and keeps the two fonts on the build
host. `fontc` is built with the host's compiler and checks each font against its own SHA-256 pins
(both matched, 2026-11-13); shell's rule then compares the table it made with the versioned
`shell/font/ui.afn`, byte for byte, so the atlas is the one the versioned `ui.atx` was made from.
The same run makes the performance HUD's own atlas `shell/font/hud.r8`, compared the same way with
the versioned `hud.afn` (the launcher refuses to start without it, since `main`'s HUD). Only the
atlases, the tables, the `.atx` and `OFL.txt` go into the image, not the fonts.

- `check-image.py` (selftest check 10): each of the four programs an executable x86-64 ELF under
  `/system/ariel`, its interpreter and every `NEEDED` library in the image (links followed, `lib64`
  included); the 15 data files present (13 until the HUD's `hud.afn` and `hud.r8`, 2026-11-18). Selftest 12c, the control: `ARIEL_NEEDED_EXTRA` adds
  `libariel_control.so.9` to the launcher's `NEEDED` and must fail that check, and only it.
- Selftest check 15 (`image/launcher-test.sh`), from the target's `/system/ariel` under the
  target's loader and libraries, CPU only: `ariel_launcher --dump` draws the first screen's
  reference from the installed files (2 titles, with `--no-games` so that the default folder
  `<root>/user/app`, which the launcher lists since `main`'s 2026-11-17 change, does not change the
  count; a PPM of the size it prints); the host `fontc
  --check` on the installed atlas; `alu_test --check-only` on the installed blob. Controls: a titles
  file with no titles is refused; a blob cut to half is refused (`--check-only` fails,
  `--expect-refusal` passes).
- Result 2026-11-13: the package built with no compiler warning; `/system/ariel` holds 1.9 MiB
  (`ariel_launcher` 178 KiB, `tri_kms`, `cube_kms`, `alu_test`; the atlas 1024x536), `rootfs.cpio`
  15.9 MiB (14.1 before), within the 64 MiB of point 4. Selftest 0 failures, 0 skipped (image check
  42 checks; check 15: `--dump` 2560x1080 with 2 titles, `fontc --check` 757 rectangles, 0
  failures); `os/build.sh test` 0 failures. Image 0.4-dev rebuilt, not written, not booted.
- Result 2026-11-18, after `main`'s new layout was merged (the launcher with its HUD): built
  with no compiler warning; `/system/ariel` 2.3 MiB (`hud.r8` 229,376 bytes); `rootfs.cpio`
  17,170,944 bytes; the `.img.xz` 22,938,296 bytes. Selftest 0 failures, 0 skipped (image check
  43 checks; check 15: `--dump` 2560x1080 with 2 titles under `--no-games`, `fontc --check` 757
  rectangles, 0 failures, both controls refused); `os/build.sh test` 0 failures (33 PASS lines);
  `image/board-plan-smoke.sh` 0 failures (16 PASS). Not written, not booted.
- Not judged offline: the programs on the GPU and the screen (QEMU has no AMD GPU). That is the
  launcher's first run on the board with the author (image 0.4, item 6), the clock state known
  first.

**The system UI's launcher (queue step 5, 2026-11-22).** The UI track landed on `main`
and its launcher reads eleven shader blobs when it starts, not three: the light
shafts, the dust, the eased move and the backdrop's two blur passes joined (`shell/Makefile`
`BLOBS`). The package now builds and installs the eleven from one list (`ARIEL_LAUNCHER_BLOBS`,
all from the versioned ACO outputs of `shell/aco`), and `check-image.py`'s `SYSTEM_FILES` holds
the same names (24 files, was 16). With the old list the launcher would have ended at its
start on the board, three times, and PID 1 given up.
Result, without the board: `build` clean; `selftest` 0 failures, 0 skipped (`check-image.py` 66
checks, the launcher's 5); `test` (`ARIEL_QEMU_TIMEOUT=300`) 0 failures, 83 PASS;
`board-plan-smoke` 0 failures, 21 PASS. `rootfs.cpio` 36,755,968 -> 36,922,880 bytes, `bzImage`
30,536,704; the `.img.xz` 30,316,392 bytes (SHA-256 of the image 2b335b6a...).
**Not judged offline: that the eight new blobs load and draw.** `ariel_launcher --dump` (selftest)
draws on the CPU and reads none of them, and QEMU's launcher ends before them (no GPU): offline
they are only seen present. The board's first boot of this image is their first run from the
image; the same blobs on Bazzite are the `shell` plan's cases.

## `ariel-run` on the image (image 0.4, queue step 1)

The package `ariel-run` (`br2-external/package/ariel-run/`, `BR2_PACKAGE_ARIEL_RUN`) builds the
title loader `system/ariel-run` with Buildroot's cross compiler and `system/Makefile` as it is on
Bazzite, against the staging `libariel.a` of `ariel-sdk`, the image's libdrm, FFmpeg 8.1.3
(`ariel-ffmpeg`) and OpenSSL 3; the Makefile's `pkg-config` calls find their staging `.pc` files
through Buildroot's wrapper. `system/libs/sys_blobs.c` is made in the build by `system/blob2c.py`
from `tests/graphics/tri_vs.asb` and `tri_fs.asb`, which `tests/graphics/Makefile` packs from the
versioned ACO outputs (host Python, no compiler). `os/build.sh` now mounts the whole `system/`
under `/work/tree` (it mounted `system/libs/` for the launcher's headers); `private/` and
`captures/` still never reach the builder. Every `build` runs `ariel-run-dirclean` and
`ariel-run-rebuild` with the other local packages built from the tree.

**Where.** `/system/ariel/system/ariel-run` and `/system/ariel/system/libs/nid_names.tsv`, the
repository's layout beside the launcher. The image's `titles.conf` gains the line Bazzite's
`shell/titles.conf` has, `game = ./system/ariel-run --until-trap --display --names
system/libs/nid_names.tsv`, so each title folder of the launcher's default library
(`<root>/user/app`) is listed and runs ariel-run with its folder as the last argument. The
launcher's package now replaces only its own `shell/` and `tests/` folders at install, so a
reinstall of it no longer removes `system/`. Since queue step 2 the image's `ARIEL_ROOT` is `/`,
so its default library is `/user/app` (below, "Where your games go" ([storage.md](storage.md))).

- `check-image.py` (selftest check 10): ariel-run joins the programs (an x86-64 executable, its
  interpreter and every `NEEDED` library in the image), and its `NEEDED` must carry libdrm,
  libdrm_amdgpu, the five FFmpeg 8.1.3 sonames, `libssl.so.3` and, since 2026-11-22,
  `libnghttp2.so.14`; `nid_names.tsv` joins the data
  files (16). Controls 12f: `ARIEL_NEEDED_PROGRAM=system/ariel-run` with `ARIEL_NEEDED_EXTRA` (a
  library no package installs) must fail ariel-run's check, and only it; `ARIEL_RUN_NEEDED_EXTRA`
  (a library it must link but does not) must fail it too, and only it.
- Selftest check 16 (`image/run-test.sh`), CPU only, in the builder: ariel-run under the target's
  loader and libraries with `LD_BIND_NOW=1` prints its usage line and exits 1 (every library
  loads and defines every name ariel-run takes from it); the build's unstripped ariel-run has one
  TLS symbol, `g_title_tls` (`system/Makefile`'s check); the installed `titles.conf`'s `game =`
  program and `--names` table exist; a fake title folder (an empty `eboot.bin` and a
  `param.json` with a name, made in a temporary directory) in `<ARIEL_ROOT>/user/app` is listed
  by `ariel_launcher --dump` (1 title from the folder, 3 in all). Controls: without `/usr/lib` on
  the library path ariel-run does not load; the launcher fails the TLS check; the same folder with
  the `titles.conf` minus its `game =` line is not listed (the launcher's "not listed" line, 2
  titles).

Result 2026-11-19, without the board:
- build: ariel-run links with `-ldrm -ldrm_amdgpu -lavformat -lavcodec -lswscale -lswresample
  -lavutil -lssl -lcrypto` from staging. GCC 14 gives 4 `-Wmaybe-uninitialized` warnings in Ariel's
  own code (`libs/http.c:242`, `265`, `289`, the `id` out-parameter; `libs/http_xfer.c:141`, `p`),
  not seen on Bazzite's compiler; left as they are, a later fix on `main`.
- Cost: ariel-run 1,652,704 bytes stripped, `nid_names.tsv` 71,054; `rootfs.cpio` 34.8 MB ->
  36,550,656 bytes (34.9 MiB of point 4's 64 MiB); the `.img.xz` 29,958,488 bytes.
- `check-image.py`: 53 checks (was 51); ariel-run's `NEEDED` is libdrm, libdrm_amdgpu, the five
  FFmpeg sonames, `libm`, `libssl.so.3`, `libcrypto.so.3`, `libc`.
- `selftest`: 0 failures, 0 skipped; 12f's two controls fail alone as they must; check 16 7 checks,
  3 of them controls (without `/usr/lib` the first missing library is `libdrm_amdgpu.so.1`; the
  launcher has 0 TLS symbols).
- `test`: 0 failures, 35 PASS. `board-plan-smoke`: 0 failures, 16 PASS.

**The system's fonts and the titles' option files** (2026-12-28). The package also installs `system/title-options/*.json` beside
`ariel-run` and the 12 small Noto files in `/system/ariel/fonts`; the three CJK files go to the image's boot partition
(`ARIEL/fonts/`, `sdk/PROPOSAL-font.md`, Amendment 1). FreeType and the fonts are downloaded once into Buildroot's
download folder (`/dl/ariel-run`) and hashed at every build. `check-image.py` compares each file with the tree's list, on both
sides (controls 12k). Updates: [boot-fonts.md](boot-fonts.md). Measured before the two systems' layout: the resident system 56.6 MiB of its
64, `rootfs.cpio` 77.9 MiB, the `.efi` 43,181,056 bytes, 163,407,360 bytes free on the boot partition, the `.img.xz` 76.7 MB.

Not judged offline: a title running on the image (the GPU and the screen: the board, queue step 6),
decoding and TLS on the image.

## The speech engine: eSpeak NG (TTS step 2, the `os/` part)

`sdk/PROPOSAL-text-to-speech.md`, 1A (approved 2026-11-25): libSceTextToSpeech2 speaks through
eSpeak NG, run as its own process (the text on its stdin, a WAV stream on its stdout). The package
`br2-external/package/ariel-espeak-ng` (`BR2_PACKAGE_ARIEL_ESPEAK_NG`; Buildroot 2025.02 has only
the older `espeak` 1.48.04):

- **Version 1.52.0**, Fedora 44's (`espeak-ng-1.52.0-3.fc44` in `ariel-dev:f44`), from GitHub's
  archive of the tag (the release has no source tarball); its SHA-256 is in the package's `.hash`.
  The proposal read `ee9fa7cc`, 642 commits later; what differs for the runtime is in the
  proposal's "The engine's output" (1.52.0's `--stdin` drops the last byte: end the text with a
  newline).
- **GPL-3.0+**, licence files `COPYING` and `COPYING.UCD` (the `src/ucd-tools` tables), collected
  by `make legal-info`. Nothing in Ariel links to it.
- **Built with upstream's autotools** (autogen.sh's steps, then Buildroot's autoreconf), without
  pcaudiolib, MBROLA, sonic, Klatt or speechPlayer; the library static inside the program. Not
  with its CMake files: `cmake/deps.cmake` fetches sonic from git at configure time.
- **The voice data is compiled by the host package.** Upstream compiles it by running the
  program it just built (`Makefile.am`, `phsource/phonemes.stamp` and `espeak-ng-data/%_dict`),
  which a cross build cannot run, so `host-ariel-espeak-ng` builds the same release for the build
  machine and its `make` compiles the data into `$(HOST_DIR)/share/espeak-ng-data`; the target
  build makes only `src/espeak-ng` and copies the data from there. Both machines are x86-64.
  The image's toolchain has no C++, and automake links the program with libtool's C++ tag
  (`.cpp` sources that are off here): the target links with the C compiler and the CC tag.
- **Trimmed to the runtime's 16 voices** (`ja en-us en fr es es-419 de it nl pt pt-br ru ko sv pl
  tr`, the proposal's table): their 16 voice files, the 13 dictionaries they load (a voice loads
  the dictionary of its first `language` line, `voices.c:548-553`; none names another), the
  phoneme tables and intonations whole, the whole `voices` folder: the variants (`voices/!v`) and
  `voices/mb`, 94 MBROLA voice definitions this build cannot use (`--with-mbrola=no`; dropping
  them is an open item). The full data is 22,234,174
  bytes (117 dictionaries; `ru_dict` 8,538,195 of it, the extended Russian dictionary, kept);
  the trimmed one 10,222,820 bytes in 231 files. Another voice needs its file and dictionary
  added to the package's two lists.

Checks: `check-image.py` holds `/usr/bin/espeak-ng` (x86-64, its interpreter and `NEEDED` in the
image) and the 33 data files of the 16 voices, not empty; selftest control 12h adds `fi_dict` (a
voice not shipped) and must fail that check only. QEMU judgement 19 (`kernel-image/image-and-boot-test.md`) runs the
engine in the booted image.

Cost, measured 2026-12-01 against the build of the same day before it: `rootfs.cpio` 37,699,072 ->
48,375,296 bytes (+10,676,224; 46.1 MiB of point 4's 64 MiB), resident in RAM while the system
runs: the program 469,296 bytes (stripped), the data 10,222,820. The `.efi` (the kernel with its
initramfs) 31,986,688 -> 37,807,104 bytes; the `.img.xz` 31,753,624 -> 37,570,372 bytes; the raw
image's size is fixed (806,375,424). Without the trimming the data alone would be 22.2 MB.

Result 2026-12-01, without the board: `build` clean in the package (upstream's own `-Wunused-result`
warnings in `spect.c`); `check-image.py` 82 PASS, 0 failures, and with `ARIEL_ESPEAK_EXTRA=fi_dict`
only the data check fails; `ariel-espeak-ng-legal-info` collects the tarball, `COPYING` and
`COPYING.UCD` (hashes checked). `test`: 204 PASS, 0 failures (judgement 19: 8 PASS). Not rerun: the
whole `selftest` (its new control 12h was run by hand, as above). Not judged offline: the speech
heard on the board, and the runtime's pipe and mixing (title E's part of step 2).

## The licence texts and the About list (2026-12-19)

`sdk/PROPOSAL-about-data.md` step 1 (1A-4A; 5A below). The image carries the licence texts of what
it ships and the list Settings > System's About page reads (step 2, the launcher's header).

- **Where the texts come from.** `os/build.sh build` runs Buildroot's `make legal-info` before the
  image's `make` ([build.md](build.md), "The licence texts"). `post-build.sh` runs
  `board/arielos/about-licences.sh`, which writes:
  - `/usr/share/licenses/<id>/<file>`: each entry's text, mode 0644. For a Buildroot target package
    (`legal-info/manifest.csv`; host packages are in `host-manifest.csv` and are not read) `<id>` is
    the package and the text its `LICENSE FILES` as legal-info copied them: one file under its own
    name, several joined into `LICENSES.txt`, each after a line `==> <file> <==`. Packages without a
    source are not in the manifest (Buildroot's skeletons; Ariel's local `ariel-init`, `ariel-sdk`,
    `ariel-launcher`, `ariel-run`): Ariel's are the "Ariel" entry.
  - `/usr/share/arielos/about/projects`: the list, one line per entry, UTF-8, fields separated by a
    tab: `NAME<TAB>LICENCE<TAB>PATH`, PATH absolute in the image. Ariel's own entries first, in
    `about-ariel.list`'s order (Ariel itself at the top), then the manifest's packages in its order,
    NAME the package and its version as the manifest gives them (`busybox 1.37.0`, 3A) and LICENCE
    its `LICENSE` column, as written (Buildroot's SPDX-like strings, up to 148 characters:
    util-linux's).
- **Ariel's entries** (2A), `board/arielos/about-ariel.list`: Ariel (`LICENSE`), LibAtrac9, vgmstream's
  ATRAC9 decoder, Noto Sans (`shell/font/OFL.txt`), and the other `THIRD-PARTY.md` rows whose
  files ship. In `ariel-run`: Kyty's register defaults (MIT,
  `system/libs/LICENSE.kyty`, since 2026-12-22; also in `libariel.a`), Chromium's key code tables and
  libopus' surround mappings
  (BSD-3-Clause; the text is the notice inside the source file, cut from its copyright line to the
  end of the comment, as `NOTICE.txt`) and, since 2026-12-22, FreeBSD's error texts (BSD-3-Clause,
  `libc_stdio.c`). In the SDK's `libariel.a`, since 2026-12-22: Mesa's guardband (MIT, `draw.c`) and
  SDL's game controller mappings (Zlib, `pad.c`); their texts are `system/libs/LICENSE.mesa-guardband` and
  `LICENSE.sdl`, copies of the notices at the end of those two files, because the image build does not
  mount `sdk/` under the tree. Since 2026-12-28, also in `ariel-run`: FreeType (`system/libs/LICENSE.freetype`), its
  hash functions, which have a notice of their own (MIT, `LICENSE.freetype-hash`), and the system's fonts
  (`LICENSE.noto-fonts`: Adobe's copyright line for the CJK files, then `OFL.txt` unchanged). Their files are read from
  the packages' site, the tree
  (`/work/tree`; `LICENSE` and `THIRD-PARTY.md` mounted there for this). The list also holds a
  `row` line for every `THIRD-PARTY.md` table row (its first `` `path` ``): shipped with its entry,
  or not shipped with why (among them `clearstate_*.h`: only `tests/graphics/draw_ib_test.c`, not built for
  the image; `stb_truetype.h`: only `fontc`, run on the build host). "Ships in the image" is
  decided by hand there from the packages' recipes; the build fails on a row with no line, so a new
  row cannot be forgotten, but a wrong decision is not detected.
- **Identical texts stored once** (4A): after the copy every file equal to an earlier one becomes
  a hard link (the launcher's `/system/ariel/shell/font/OFL.txt` included); the newc `rootfs.cpio`
  keeps the links (seen: `cpio -itv` lists the second name of each pair with size 0).
- **The build fails** when legal-info is missing, a manifest row is not 7 quoted fields, a target
  package names no licence file or one legal-info did not copy, an Ariel file or notice is missing,
  a `THIRD-PARTY.md` row is undecided, a `row` line matches no `THIRD-PARTY.md` row (stale), or an
  Ariel id is a manifest package's name (one folder under `/usr/share/licenses/`). The old texts
  and list are removed first.
- **5A, the font's licence.** Fedora's `google-noto-sans-fonts` 20251201-2.fc44 (the rpm
  `ariel-font` takes) holds no licence text; its only one, in `google-noto-fonts-common`, is
  `*/LICENSE` of the source archive (the spec's `%license`), the Apache-2.0 `LICENSE` of the
  `notofonts.github.io` site repository, which `tools/fontc/Makefile` copied into `OFL.txt` until
  now. The fonts' OFL-1.1 text is `fonts/LICENSE` of the same archive (Fedora's Source0,
  `notofonts.github.io` at the tag `noto-monthly-release-2025.12.01`): `shell/font/OFL.txt` is now
  that file unchanged (SHA-256 `f2095b08…1bd8`, 4374 bytes), pinned in `tools/fontc/Makefile`
  (`OFLSHA`; `make update` checks it instead of copying).
- **What Buildroot's choices show on the page** (its `<PKG>_LICENSE_FILES`, taken as they are):
  - `libdrm 2.4.124`: the text is `data/meson.build` (`package/libdrm/libdrm.mk:11`), a build file
    whose first 19 lines are Intel's MIT notice, followed by meson code. The MIT notice is what the
    licence asks to be included; the page shows it with the code after it.
  - `gcc-final 13.4.0`: the text is `COPYING.RUNTIME` only (`package/gcc/gcc-final/gcc-final.mk:11`),
    while `/lib/libgcc_s.so.1` ships (145,744 bytes; `GCC_FINAL_LIBS += libgcc_s`, `:138`). The
    exception is "an additional permission under section 7 of the GNU General Public License,
    version 3"; its section 1 lets "a work of Target Code formed by combining the Runtime Library
    with Independent Modules" be conveyed "under terms of your choice", provided all Target Code
    was generated by Eligible Compilation Processes (`COPYING.RUNTIME` 3.1). It does not say
    whether the GPLv3 text must also accompany the separate `libgcc_s.so.1`; that is not settled
    here. The GPLv3 text is in the image anyway: `dosfstools`' and `ariel-espeak-ng`'s `COPYING`
    have the SHA-256 of GCC's own `COPYING3` (`8ceb4b9e…b903`, seen in the legal-info log).
  - `linux-headers 6.18.62`: listed because Buildroot's manifest lists it as a target package; the
    headers are not in the target (no `/usr/include`), only in the toolchain's sysroot. Its entry
    costs no RAM (its text is a link to `linux`'s); nothing is owed for it in the image.
- **The texts' weight.** `ariel-firmware`'s `LICENSES.txt` is 312,152 of the 754,214 bytes:
  almost all is linux-firmware's `WHENCE` (`ARIEL_FIRMWARE_LICENSE_FILES`), which holds every
  driver's entry, for the few lines under "Driver: r8169" (plus `LICENSE.amdgpu`). Cutting it would
  mean a text Buildroot did not collect; noted in `docs/OPTIMIZATION-BACKLOG.md`.
- **Measured 2026-12-19** (0.4-dev): 29 entries (7 Ariel's,
  22 packages); 754,214 bytes of text added (779,043 without the links: the links save 24,829, the
  launcher's OFL.txt and `linux`/`linux-headers`); `rootfs.cpio` with and without the two folders
  (the same tree, `cpio -o -H newc`) 76,980,736 and 76,217,856 bytes: +762,880 bytes in RAM. The
  joined texts hide most shared files: by file, legal-info's texts are 753,319 bytes, 608,574
  distinct (the GPL-2.0, LGPL-2.1 and GPL-3.0 texts of several packages); storing them per file
  would save ~145 KB more but give a package several paths, which one list entry does not have.
- Checks: selftest 26 (`os/image/about-licences-test.sh`): a fake legal-info and the real list,
  with controls (a licence file legal-info did not copy, LibAtrac9's entry removed, an undecided row,
  no legal-info, the links cut); with an image, its target judged against its manifest and a copy
  with busybox's text removed as the judge's control.
- With `ariel-gamecontrollerdb` (below, 2026-12-20): 30 entries (7 Ariel's, 23 packages), 755,218
  bytes of text added (+1,004: its 884-byte `LICENSE` and its line of the list).

## Generic pads' layouts: SDL's controller database (2026-12-20)

`sdk/PROPOSAL-sdl-pads.md`, 2A, step 2. `br2-external/package/ariel-gamecontrollerdb`
(`BR2_PACKAGE_ARIEL_GAMECONTROLLERDB`) gives the input runtime SDL's own mappings of generic USB pads,
read only when a pad it does not know is plugged.

- **The source**: `github.com/mdqinc/SDL_GameControllerDB` at commit
  `3fcd764d7663159540146fc2840e044938581c1e` (2026-12-17, the proposal's count), GitHub's archive of
  the commit (Buildroot's `github` helper; the repository has no releases), its SHA-256 and that of
  `LICENSE` in `ariel-gamecontrollerdb.hash` (calculated 2026-12-20 from the downloaded archive; the
  archive's `LICENSE` and `gamecontrollerdb.txt` have the SHA-256 of the commit's blobs,
  `97f35b30…f127` and `701c4f7e…322a`).
- **Zlib**, licence file `LICENSE` ("Copyright (C) 1997-2025 Sam Lantinga"; the file does not name
  the licence, its words are the zlib licence's), collected by `make legal-info`: the About list
  picks it up from the manifest by itself (`ariel-gamecontrollerdb <commit>`, `Zlib`).
- **Only the Linux USB lines**: those whose GUID's first 16-bit word is the bus 0x0003 (`BUS_USB` of
  `linux/input.h`; the GUID starts `0300`) that carry `platform:Linux,`, unchanged, as
  `/usr/share/arielos/pads/gamecontrollerdb.txt` (mode 0644). Of the file's 2,310 entries (619,151
  bytes) 758 are Linux, 582 of them USB: 159,169 bytes (one of them, PS5 Access Controller
  `054c:0e5f`, carries the name's CRC in its GUID, `0300004b...`: a filter on `03000000` drops it;
  fixed in review, 2026-12-20). The build stops unless the result is 582
  lines (`ARIEL_GAMECONTROLLERDB_LINES`), so a new pin or a changed filter must bring the proposal's
  numbers with it.
- **Cost**: 159,169 bytes of text in the initramfs, resident in RAM while the system runs (~159 KB),
  plus the 884-byte licence text. Not measured as a `rootfs.cpio` difference (no image built for
  this step).

Result 2026-12-20, without the board and without an image build: the package alone built in the
build volume (`make ariel-gamecontrollerdb`): the archive's and `LICENSE`'s hashes checked, 581 lines
and 158,850 bytes installed by the first filter (`03000000`). Its review fix (`0300`), the package
rebuilt alone (`make ariel-gamecontrollerdb-rebuild`): 582 lines and 159,169 bytes installed, the
file's SHA-256 equal to the same filter run on the commit's blob (`d2ec9b2e…968a`); control: the
expected count set to 581 on the command line, the build stops ("582 Linux USB lines, not 581"). `make legal-info` then lists it in `manifest.csv`, and
`about-licences.sh` on the volume's target gives the 30 entries above; selftest 26's test with that
target: 21 checks, 0 failures. Not run: the full image build, `check-image.py`, the boot test.

## The system update's helper: libcurl (2026-12-26, not built yet)

`sdk/PROPOSAL-system-update.md` step 4. The package `ariel-launcher` builds `ariel-system-update`
(`shell/README.md`, "The system update") and installs it beside `ariel_copy`; it links Buildroot's
libcurl 8.22.0 (`libcurl.so.4`, the options in `arielos_defconfig`) and OpenSSL's `libcrypto`.
`check-image.py` holds the library's soname and the program (x86-64, its interpreter and `NEEDED` in
the image). Seen without a build: Buildroot's configuration resolves with every option as written;
libcurl 8.22.0 configured with the package's own options in the `ariel-dev` container, 637,784 bytes
stripped, passes the helper's cases. Not done: the image's `build`, `selftest` and `test`.

# Proposal: `ariel-run`'s libraries on the image (2026-11-19)

Status: **approved 2026-11-19** ("prossiga": the recommended options 1B, 2, 3, 5). **Point 4
corrected before it was built**: the image does read the hardware clock (x86 reads the CMOS clock
at boot without `RTC_HCTOSYS`, see the corrected fact below), so no kernel change; only point 5's
clock judgement, which proves it. The 8.1.3 tarball's signature checked 2026-11-19 (the package's
`.hash`). The `os` track's queue, step 1 (`TODO/part1-phase6-image.md`,
"The library on the image"). Not an SDK header change, but it chooses which FFmpeg the console's
video player runs on and brings the image's first TLS stack, so it is proposed first.

## What is needed

`ariel-run` (`system/Makefile`) links libdrm, libdrm_amdgpu, FFmpeg's `libavformat`, `libavcodec`,
`libswscale`, `libswresample`, `libavutil` (`PKGS`) and OpenSSL (`SSLLIBS`, `libssl.so.3`). The image
has libdrm (step 4b) and none of the rest. libSceSsl also needs a CA bundle at a fixed path and a
correct wall clock. This step puts them on the image, built by Buildroot's toolchain, with a
check-image test and its control. `ariel-run` itself is the next step.

## Facts from the sources (read 2026-11-19)

| Fact | Source |
|---|---|
| Buildroot 2025.02.19 ships **FFmpeg 6.1.5** (sonames: avcodec 60, avformat 60, avutil 58, swscale 7, swresample 4). The default build is LGPL-2.1+ (`--disable-gpl` unless `BR2_PACKAGE_FFMPEG_GPL`) | `package/ffmpeg/ffmpeg.mk`, `ffmpeg.hash` (tarball checked against it); `version_major.h` / `version.h` of the 6.1.5 tarball |
| Buildroot's FFmpeg takes lists of decoders, demuxers, parsers, bsfs and protocols (`BR2_PACKAGE_FFMPEG_DECODERS`... default `"all"`); a list becomes `--disable-decoders --enable-decoder=<x>`... | `package/ffmpeg/Config.in:97-178`, `ffmpeg.mk:138-175` |
| The board runs **FFmpeg 8.1.3** (`libavcodec.so.62`, `libavformat.so.62`), and `system/test_avplayer` (40 checks) was built and passed against it | `sdk/PROPOSAL-avplayer.md` (2026-11-08, read over ssh) |
| The approved image plan already names "later FFmpeg 8.1.x" as one of the project's own pinned packages in `os/br2-external` | `sdk/PROPOSAL-system-image.md`, option 2A |
| `libs/avplayer.c` uses only APIs present since FFmpeg 5.1: `AVChannelLayout`, `swr_alloc_set_opts2`, `av_channel_layout_*`, `sws_getCachedContext`, `avio_alloc_context` with no write callback, `AVFrame` `crop_*`, `ch_layout`. **It compiles with `-Wall -Wextra -Werror` (no deprecation warning) against the 6.1.5 headers**, and so does `test_avplayer.c`; a control with a missing `AVCodecContext` field fails in the same setup | `gcc -fsyntax-only` in `ariel-os-builder:2025.02.19`, 2026-11-19 |
| The decoders the player accepts: H.264, HEVC, VP9, AAC, Opus, all native to FFmpeg (no outside library) | `libs/avplayer.c:506-508` |
| Titles keep their videos as `.mp4` (title A: 27 in `Media/StreamingAssets`) | `sdk/PROPOSAL-avplayer.md` |
| Buildroot 2025.02.19 ships **OpenSSL 3.5.9** (Apache-2.0) and **ca-certificates 20260816+nmu1**, which installs `/etc/ssl/certs/ca-certificates.crt`: the path `libs/ssl.c:72` opens | `package/libopenssl/libopenssl.mk`, `package/ca-certificates/ca-certificates.mk:35-42` |
| `libs/ssl.c` uses OpenSSL ≥ 3.0 API (`SSL_OP_IGNORE_UNEXPECTED_EOF` is 3.0; `SSL_read_ex` 1.1.1) | `libs/ssl.c`; OpenSSL's `CHANGES.md` |
| ~~The image never reads the hardware clock~~ **(corrected 2026-11-19, the same day):** `# CONFIG_RTC_HCTOSYS is not set` (`x86_64_defconfig:225` turns it off) and nothing under `os/` runs `hwclock -s`, **but x86 needs neither**: `timekeeping_init()` reads `read_persistent_clock64()`, which on x86 is `x86_platform.get_wallclock = mach_get_cmos_time` (no-op only when a device tree disables the CMOS). A wrong clock would make every certificate "not yet valid" (`X509_V_ERR_CERT_NOT_YET_VALID`), so it is judged in QEMU (point 5). `ntpd` is off | `kernel/time/timekeeping.c:1765-1768`, `arch/x86/kernel/rtc.c:109-111`, `arch/x86/kernel/x86_init.c:56,149` (6.18.62) |
| Whether the board's RTC holds UTC (Fedora's default) | **not read**; the next board session (`date -u` against `hwclock -r` on Bazzite) |

## Options

### 1. Which FFmpeg

| | Option | For | Against |
|---|---|---|---|
| **A** | **Buildroot's 6.1.5**, trimmed to what the player decodes (point 2) | No package to keep; Buildroot's LTS carries its security fixes; already proven to compile clean | A different major from the board's: decode behaviour measured on 8.1.3 (test_avplayer, the board runs) is not the image's; two FFmpeg majors to keep in mind until the board runs the image only |
| **B** (recommended) | **FFmpeg 8.1.3, the board's version, as the project's own package** `os/br2-external/package/ariel-ffmpeg` (tarball + SHA-256 pinned, signature checked once by hand, as the Buildroot tarball was), the same configure flags as point 2, replacing Buildroot's (`BR2_PACKAGE_FFMPEG` off) | What was tested on the board is what the image runs (rule 7: the numbers carry over); option 2A of the approved image plan already names it; with `--disable-everything` plus a short list the package is small and has no option matrix to copy | A package to bump by hand (the 8.1 branch's point releases); the first build of it is ours to debug |

The PS5 has no FFmpeg (Sony's own decoder); the choice is not about the PS5 model, only about
which tested version the console carries.

### 2. What FFmpeg is built with (either option)

LGPL only (`--disable-gpl`, `--disable-nonfree`), shared libraries, no programs (`ffmpeg`, `ffprobe`,
`ffplay` off), no `avfilter` / `avdevice`, no network, no hardware acceleration (the player decodes
in software, `sdk/PROPOSAL-avplayer.md` A):

- decoders `h264 hevc vp9 aac opus` (`libs/avplayer.c:506-508`);
- demuxers `mov matroska` (`.mp4`, and WebM for VP9 / Opus);
- parsers `h264 hevc vp9 aac opus`;
- protocol `file` (`avformat_open_input` with a path);
- `swscale`, `swresample` on. FFmpeg's configure adds each component's own dependencies
  (`<x>_decoder_select`), so the list stays the player's.

A title whose video needs anything else fails in `sceAvPlayerAddSource` with the existing error
path, and its log names the codec. That is a visible gap, not a silent stub.

### 3. TLS: OpenSSL and the CA bundle

The only option with sources is **Buildroot's `libopenssl` 3.5.9 plus `ca-certificates`**:
- the library is the same one `sdk/PROPOSAL-net.md` 5A chose;
- the bundle is at the same path as the board's Fedora.

The `openssl` program stays off.

### 4. The wall clock (withdrawn: the image already reads the RTC, see the facts)

| | Option | For | Against |
|---|---|---|---|
| ~~A~~ | **`CONFIG_RTC_HCTOSYS=y`** (device `rtc0`) in `os/kernel/arielos.fragment`: the kernel sets the system time from the CMOS clock before init | No init code; the clock is right before the first program runs; `check-config.sh` checks it like the other options | Assumes the RTC holds UTC (the board session confirms it) |
| B | `hwclock -s -u` in the init | Visible in the init script | One more line that can be left out of a future C init |

NTP (time over the network) is a later step: TLS needs only a clock that is roughly right.

### 5. The check

`check-image.py` gains the libraries:
- each soname of the chosen FFmpeg and `libssl.so.3` / `libcrypto.so.3` under `/usr/lib`;
- `/etc/ssl/certs/ca-certificates.crt`, non-empty and starting with `-----BEGIN CERTIFICATE-----`;
- ~~`CONFIG_RTC_HCTOSYS=y` in `check-config.sh`'s fragment check~~ (withdrawn, point 4).

**Controls** (as built: the selftest's existing kinds, which only read the built image):
- a soname no package installs added to the list (`ARIEL_LIBS_EXTRA`, check 12b) must fail, and
  only it;
- the image's version file in the bundle's place (`ARIEL_CA_BUNDLE`, check 12e) must fail the PEM
  check, and only it.

The QEMU boot test (`build.sh test`) gains one judgement: the guest's `date -u +%s` within 120 s
of the host's when QEMU's RTC is the host's clock (as built: a time difference, stricter than the
year first proposed). **Control:** the same test with `-rtc base=1970-01-01` must fail
it.

Not judged here: decoding on the image (the `test_avplayer` clip comes with `ariel-run` in step 2)
and a TLS handshake (the board, with the network).

## Steps and checks

1. FFmpeg (the chosen option, point 2's flags), `libopenssl`, `ca-certificates` in
   `arielos_defconfig` / `os/br2-external`. The build is clean, and the rootfs and image sizes are
   printed against the last build (22.9 MB `.img.xz`, cpio 17.2 MB).
2. ~~`CONFIG_RTC_HCTOSYS=y` in the fragment~~ (withdrawn, point 4).
3. Point 5's checks and controls. `build.sh selftest`, `build.sh test`, `board-plan-fake` stay
   at 0 failures.
4. Documents: `os/README.md` (the libraries, the clock), `TODO.md`, this proposal's status.

## To decide

1. FFmpeg **8.1.3 as the project's own package (B)**, or Buildroot's 6.1.5 (A)?
2. The trimmed, LGPL-only build of point 2?
3. Buildroot's OpenSSL 3.5.9 and `ca-certificates` (point 3)?
4. ~~The clock from the RTC by the kernel~~ (withdrawn: x86 already reads it at boot)?
5. The checks and controls of point 5?

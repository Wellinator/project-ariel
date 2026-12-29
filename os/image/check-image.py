#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Checks a built ArielOS disk image against the design (sdk/PROPOSAL-system-image.md, 3A-6).

    check-image.py IMAGE IMAGES_DIR

IMAGE is the disk image, IMAGES_DIR Buildroot's images directory (bzImage, rootfs.cpio). The
partition table and the FAT boot sector are read here from their specifications (UEFI 2.10,
section 5.3, the GPT header and entries; Microsoft's FAT32 boot sector layout), not by the tool
that wrote them (genimage). The files inside come out with mtools, the ext4 superblock with
dumpe2fs, the initramfs listing with cpio. Prints PASS/FAIL per check; exit 1 on any failure.
Reads only; never writes the image.
"""
import hashlib
import lzma
import os
import re
import struct
import subprocess
import sys
import tempfile
import uuid
import zlib

SECTOR = 512
MIB = 1024 * 1024
ESP_TYPE = "c12a7328-f81f-11d2-ba4b-00a0c93ec93b"     # EFI System Partition (UEFI 2.10, 5.3.3)
LINUX_TYPE = "0fc63daf-8483-4772-8e79-3d69d8477de4"   # Linux filesystem data
# The threshold of point 4: past it, the user space moves to a squashfs beside the kernel. Judged
# on what stays resident after the bring-up (the author, 2026-12-15): the initramfs's unpacked file
# sizes minus amdgpu.ko, which the bring-up deletes once the driver is loaded (step 2w; amdgpu is
# never unloaded). The cpio's own size is reported, not judged.
CPIO_LIMIT = 64 * MIB
# amdgpu.ko's place in the image (lib/modules/<kernel>/modules.dep's line, the path the bring-up
# deletes). ARIEL_RESIDENT_KEEP_KO=1: the control, the module's size not subtracted.
AMDGPU_KO = "drivers/gpu/drm/amd/amdgpu/amdgpu.ko"
# The NIC's firmware: the name r8169 asks for on the board's RTL8168h (FIRMWARE_8168H_2,
# drivers/net/ethernet/realtek/r8169_main.c, 6.18.62; os/kernel/nic-firmware.sh installs it).
# ARIEL_NIC_FW_EXTRA adds paths (comma separated): the selftest's control (12d).
NIC_FW = ["lib/firmware/rtl_nic/rtl8168h-2.fw"] + [
    n for n in os.environ.get("ARIEL_NIC_FW_EXTRA", "").split(",") if n]

failures = 0


def result(ok, text):
    global failures
    print(("PASS " if ok else "FAIL ") + text)
    if not ok:
        failures += 1
    return ok


def run(*cmd):
    return subprocess.run(cmd, capture_output=True, text=True)


def gpt_partitions(f):
    f.seek(SECTOR)
    hdr = f.read(92)
    if hdr[:8] != b"EFI PART":
        return None
    entries_lba, count, size = struct.unpack_from("<QII", hdr, 72)
    f.seek(entries_lba * SECTOR)
    parts = []
    for _ in range(count):
        e = f.read(size)
        if e[:16] == b"\0" * 16:
            continue
        ptype = str(uuid.UUID(bytes_le=e[:16]))
        first, last = struct.unpack_from("<QQ", e, 32)
        parts.append((ptype, first, last))
    return parts


def gunzip_at(data, off):
    try:
        return zlib.decompressobj(31).decompress(memoryview(data)[off:])
    except zlib.error:
        return b""


def cpio_in_kernel(bzimage, cpio):
    """The built-in initramfs, found by content: the bzImage's payload is a gzip stream
    (CONFIG_KERNEL_GZIP) holding vmlinux, which holds the cpio as is or as a gzip stream
    (CONFIG_INITRAMFS_COMPRESSION_*). A kernel built with no initramfs holds neither."""
    with open(bzimage, "rb") as f:
        bz = f.read()
    with open(cpio, "rb") as f:
        want = f.read()
    magic = b"\x1f\x8b\x08"
    off = bz.find(magic)
    while off >= 0:
        vmlinux = gunzip_at(bz, off)
        # The payload is vmlinux as an ELF (arch/x86/boot/compressed/misc.c parse_elf). Found by
        # its ELF magic, not by size: a gzip-compressed initramfs can be larger unpacked than the
        # vmlinux that holds it (74.9 MB cpio in a 70.6 MB vmlinux since amdgpu is a module).
        if vmlinux[:4] == b"\x7fELF":
            if want in vmlinux:
                return True
            o = vmlinux.find(magic)
            while o >= 0:
                if gunzip_at(vmlinux, o)[:len(want)] == want:
                    return True
                o = vmlinux.find(magic, o + 1)
            return False
        off = bz.find(magic, off + 1)
    return False


# The launcher's shared libraries besides glibc's (TODO/part1-phase6-image.md, "Image 0.4": the NEEDED entries of
# shell/ariel_launcher; libsqlite3.so.0 since its app.db, sdk/PROPOSAL-appdb.md step 2, package sqlite,
# os/README/packages.md), then ariel-run's (sdk/PROPOSAL-image-libraries.md): FFmpeg 8.1.3's sonames
# (version_major.h / version.h of the 8.1.3 tarball: avcodec 62, avformat 62, avutil 60, swscale 9,
# swresample 6; package ariel-ffmpeg), OpenSSL 3's (libssl.so.3 for libSceSsl, libcrypto.so.3 it
# needs) and nghttp2's (libnghttp2.so.14 for libSceHttp2's HTTP/2, sdk/PROPOSAL-http2.md amendment
# 2; the soname of Buildroot's 1.64.0 and of Fedora 44's 1.68.0 alike); last, libcurl.so.4 of
# ariel-system-update (sdk/PROPOSAL-system-update.md, step 4; package libcurl). ARIEL_LIBS_EXTRA adds names (comma separated): the selftest's control adds one that no
# package installs, and it must fail.
LIBRARIES = ["libdrm.so.2", "libdrm_amdgpu.so.1", "libz.so.1", "libsqlite3.so.0",
             "libavcodec.so.62", "libavformat.so.62", "libavutil.so.60", "libswscale.so.9",
             "libswresample.so.6", "libssl.so.3", "libcrypto.so.3", "libnghttp2.so.14",
             "libcurl.so.4"]
# The CA bundle libSceSsl loads (system/libs/ssl.c, ariel_ssl_ca_file; package ca-certificates).
# ARIEL_CA_BUNDLE replaces the path: the selftest's control points it at a file that is no bundle.
CA_BUNDLE = os.environ.get("ARIEL_CA_BUNDLE", "etc/ssl/certs/ca-certificates.crt")
LIB_DIRS = ["lib", "usr/lib"]   # glibc's default search path on x86_64 Buildroot (lib64 -> lib)


def resolve(listing, path, hops=8):
    """Follows the symbolic links of the cpio listing to a regular file; None when it ends nowhere."""
    for _ in range(hops):
        mode, link = listing.get(path, ("", ""))
        if mode.startswith("-"):
            return path
        if not mode.startswith("l") or not link.startswith("-> "):
            return None
        target = link[3:]
        path = os.path.normpath(target.lstrip("/") if target.startswith("/")
                                else os.path.join(os.path.dirname(path), target))
    return None


def check_ca_bundle(cpio, listing):
    """The bundle a file (links followed) of PEM certificates only: it starts with a certificate's
    BEGIN line, and BEGIN and END lines pair up, at least 100 of them (Mozilla's set holds ~140)."""
    real = resolve_path(listing, CA_BUNDLE)
    pem = b""
    if real:
        with tempfile.TemporaryDirectory() as tmp:
            subprocess.run(["cpio", "-id", "--quiet", "-F", cpio, real], cwd=tmp)
            with open(os.path.join(tmp, real), "rb") as f:
                pem = f.read()
    begin = pem.count(b"-----BEGIN CERTIFICATE-----")
    end = pem.count(b"-----END CERTIFICATE-----")
    result(pem.startswith(b"-----BEGIN CERTIFICATE-----") and begin == end and begin >= 100,
           f"initramfs: /{CA_BUNDLE} a PEM bundle, {begin} certificates")


def check_libraries(cpio, listing):
    """Each library by its soname in the loader's directories, a regular file at the end of its
    links, an x86-64 ELF shared object whose DT_SONAME is that name (readelf, from the file)."""
    extra = [n for n in os.environ.get("ARIEL_LIBS_EXTRA", "").split(",") if n]
    for name in LIBRARIES + extra:
        where = next((f"{d}/{name}" for d in LIB_DIRS if f"{d}/{name}" in listing), None)
        real = resolve(listing, where) if where else None
        if not real:
            result(False, f"initramfs: {name} in /lib or /usr/lib, a file at the end of its links "
                          f"({where or 'absent'})")
            continue
        with tempfile.TemporaryDirectory() as tmp:
            subprocess.run(["cpio", "-id", "--quiet", "-F", cpio, real], cwd=tmp)
            h = run("readelf", "-h", os.path.join(tmp, real)).stdout
            d = run("readelf", "-d", os.path.join(tmp, real)).stdout
        soname = next((l.rsplit("[", 1)[-1].rstrip("]") for l in d.splitlines()
                       if "(SONAME)" in l), "?")
        ok = "DYN (Shared object file)" in h and "X86-64" in h and soname == name
        result(ok, f"initramfs: {name} -> /{real}, x86-64 shared object, SONAME {soname}")


# The system's programs and their files under /system/ariel (packages ariel-launcher and ariel-run;
# the console's system mount /system, "ariel" under it Ariel's name), in the repository's layout
# because the programs open their files relative to their working directory. ARIEL_NEEDED_EXTRA
# adds a name to one program's NEEDED list, the launcher's unless ARIEL_NEEDED_PROGRAM names
# another: the selftest's controls add one no package installs.
SYSTEM_DIR = "system/ariel"
SYSTEM_PROGRAMS = ["shell/ariel_launcher", "shell/ariel_copy", "shell/ariel_report", "shell/ariel-system-update", "tests/graphics/tri_kms", "tests/graphics/cube_kms",
                   "tests/perf/alu_test", "tests/compute/wgp_health_test", "system/ariel-run"]
# ariel-run linked against the image's own FFmpeg 8.1.3, OpenSSL 3 and nghttp2 (system/Makefile's
# PKGS, SSLLIBS and H2LIBS; the sonames of LIBRARIES above), libdrm and libdrm_amdgpu: each must be
# in its NEEDED, so a loader built against another FFmpeg (another soname), without libSceSsl's
# OpenSSL or without libSceHttp2's nghttp2 fails.
RUN_NEEDED = ["libdrm.so.2", "libdrm_amdgpu.so.1", "libavformat.so.62", "libavcodec.so.62",
              "libswscale.so.9", "libswresample.so.6", "libavutil.so.60", "libssl.so.3",
              "libnghttp2.so.14"] + [
    n for n in os.environ.get("ARIEL_RUN_NEEDED_EXTRA", "").split(",") if n]   # the selftest's control
SYSTEM_FILES = ["system/libs/nid_names.tsv",
                "shell/titles.conf", "shell/ui_vs.asb", "shell/ui_fs.asb", "shell/ui_img_fs.asb",
                "shell/ui_shafts_fs.asb", "shell/ui_dust_vs.asb", "shell/ui_dust_fs.asb",
                "shell/ui_move_vs.asb", "shell/ui_move_fs.asb", "shell/ui_move_img_fs.asb",
                "shell/ui_blur_across.asb", "shell/ui_blur_comp.asb",
                "shell/font/ui.afn", "shell/font/ui.r8", "shell/font/ui.atx", "shell/font/hud.afn",
                "shell/font/hud.r8", "shell/font/OFL.txt",
                "tests/graphics/tri_vs.asb", "tests/graphics/tri_fs.asb", "tests/graphics/cube_vs.asb",
                "tests/graphics/tri_tex_fs.asb", "tests/perf/alu_aco.asb",
                # the WGP health test's blob (the program is in SYSTEM_PROGRAMS); the bring-up's
                # step 3d runs it on a pending map
                # (sdk/PROPOSAL-cu-map-boot.md, "Step 3 as built", point 4)
                "tests/compute/wgp_health_w4_cu.asb"]


# The titles' option files beside ariel-run (docs/TITLE-PATCHES.md) and the system's fonts
# (sdk/PROPOSAL-font.md 1A, Amendments 1 and 2): the small ones in the initramfs, the CJK ones on the boot
# partition with 8 digits of their hash in their names, and the same ones compressed after the kernel in the system file. The expected ones are read from the tree
# itself: every .json of system/title-options, and system/libs/font_files.h. The selftest's
# controls: ARIEL_OPTIONS_EXTRA adds a file's name; ARIEL_FONT_LIST names another list.
TREE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tree")
FONT_LIST = os.environ.get("ARIEL_FONT_LIST", os.path.join(TREE, "system/libs/font_files.h"))


def font_rows():
    """The small fonts and the boot partition's, each {name: SHA-256}."""
    with open(FONT_LIST, encoding="utf-8") as f:
        rows = re.findall(r'F\("([\w-]+)(\.tt[fc])", \d+, "(\w{64})"\)', f.read())
    return ({n + e: h for n, e, h in rows if e == ".ttf"},
            {f"{n}-{h[:8]}{e}": h for n, e, h in rows if e == ".ttc"})


def folder_hashes(path):
    out = {}
    for n in os.listdir(path) if os.path.isdir(path) else []:
        with open(os.path.join(path, n), "rb") as f:
            out[n] = hashlib.sha256(f.read()).hexdigest()
    return out


def check_same(what, got, want):
    """Exactly the files of want, each with its hash: none missing, changed or added."""
    wrong = sorted(n for n in got.keys() | want.keys() if got.get(n) != want.get(n))
    result(bool(want) and not wrong, f"{what}, {len(want)} files, each with its SHA-256"
           + (f"; wrong: {', '.join(wrong)}" if wrong else ""))


def check_options_and_fonts(cpio):
    options = {n: h for n, h in folder_hashes(os.path.join(TREE, "system/title-options")).items() if n.endswith(".json")}
    options.update({n: "" for n in os.environ.get("ARIEL_OPTIONS_EXTRA", "").split(",") if n})
    with tempfile.TemporaryDirectory() as tmp:
        subprocess.run(["cpio", "-id", "--quiet", "-F", cpio, f"{SYSTEM_DIR}/fonts/*",
                        f"{SYSTEM_DIR}/system/title-options/*"], cwd=tmp)
        check_same(f"initramfs: the titles' option files in /{SYSTEM_DIR}/system/title-options",
                   folder_hashes(os.path.join(tmp, SYSTEM_DIR, "system/title-options")), options)
        check_same(f"initramfs: the small fonts in /{SYSTEM_DIR}/fonts",
                   folder_hashes(os.path.join(tmp, SYSTEM_DIR, "fonts")), font_rows()[0])


def check_boot_fonts(image, esp_first):
    with tempfile.TemporaryDirectory() as tmp:
        run("mcopy", "-n", "-s", "-i", f"{image}@@{esp_first * SECTOR}", "::ARIEL/fonts", tmp)
        check_same("boot partition: the CJK fonts in ARIEL/fonts", folder_hashes(os.path.join(tmp, "fonts")), font_rows()[1])


def check_carried_fonts(efi, cpio):
    """The system file: the kernel, whose length its header gives (Documentation/arch/x86/boot.rst: setup_sects at 0x1f1,
    syssize at 0x1f4), then the CJK fonts, each an xz stream on a multiple of 4096 bytes, and nothing after them; the list
    in the initramfs, by which the running system finds them, says the same names, sizes and hashes."""
    with open(efi, "rb") as f:
        data = f.read()
    at = (data[0x1F1] + 1) * 512 + struct.unpack_from("<I", data, 0x1F4)[0] * 16
    kernel, got, rows, names = at, {}, [], list(font_rows()[1])
    while at < len(data):
        at = -(-at // 4096) * 4096
        x = lzma.LZMADecompressor(format=lzma.FORMAT_XZ)
        try:
            font = x.decompress(data[at:])
        except lzma.LZMAError:
            break
        packed = len(data) - at - len(x.unused_data)
        digest = hashlib.sha256(font).hexdigest()
        name = names.pop(0) if names else digest[:12]
        got[name] = digest
        rows.append([digest, name, str(len(font)), str(packed)])
        at += packed
    check_same(f"the system file: the CJK fonts after the kernel's {kernel} bytes, {len(data) - kernel} bytes compressed", got, font_rows()[1])
    out = run("cpio", "-i", "--quiet", "--to-stdout", "-F", cpio, "usr/lib/arielos/boot-fonts.list").stdout
    result(at == len(data) and bool(rows) and [l.split() for l in out.splitlines()] == rows,
           "the system file ends with the last of them, and usr/lib/arielos/boot-fonts.list says the same names, sizes and hashes, in order")


def resolve_path(listing, path, hops=16):
    """resolve() for a path whose directories may be links too (lib64 -> lib on Buildroot)."""
    parts = path.split("/")
    for i in range(1, len(parts)):
        head = "/".join(parts[:i])
        mode, link = listing.get(head, ("", ""))
        if mode.startswith("l") and link.startswith("-> ") and hops > 0:
            target = link[3:]
            base = target.lstrip("/") if target.startswith("/") else \
                os.path.join(os.path.dirname(head), target)
            return resolve_path(listing, os.path.normpath(os.path.join(base, *parts[i:])), hops - 1)
    return resolve(listing, path)


def check_init(cpio, listing):
    """/init is the package ariel-init's program (sdk/PROPOSAL-boot-to-launcher.md 1A), not a
    script: an x86-64 executable whose interpreter and NEEDED libraries are in the image."""
    rel = os.environ.get("ARIEL_INIT_PATH", "init")     # the control: a script in its place
    with tempfile.TemporaryDirectory() as tmp:
        subprocess.run(["cpio", "-id", "--quiet", "-F", cpio, rel], cwd=tmp)
        f = os.path.join(tmp, rel)
        head = open(f, "rb").read(4) if os.path.isfile(f) else b""
        h = run("readelf", "-h", f).stdout if head == b"\x7fELF" else ""
        d = run("readelf", "-d", f).stdout if h else ""
        l = run("readelf", "-l", f).stdout if h else ""
    needed = [x.rsplit("[", 1)[-1].rstrip("]") for x in d.splitlines() if "(NEEDED)" in x]
    interp = next((x.split(":", 1)[1].strip().rstrip("]") for x in l.splitlines()
                   if "Requesting program interpreter" in x), "")
    missing = [n for n in needed if not any(resolve_path(listing, f"{dd}/{n}") for dd in LIB_DIRS)]
    interp_ok = not interp or resolve_path(listing, interp.lstrip("/")) is not None
    result(bool(h) and "X86-64" in h and not missing and interp_ok,
           f"initramfs: /{rel} an x86-64 ELF (PID 1 in C), interpreter {interp or 'none (static)'}, "
           f"NEEDED {', '.join(needed) or 'none'}" + (f"; missing: {', '.join(missing)}" if missing else "")
           + ("" if head == b"\x7fELF" else f"; not an ELF (starts {head!r})"))


def check_system_programs(cpio, listing):
    """Each program an x86-64 executable, its interpreter and every NEEDED library in the image
    (looked up in /lib and /usr/lib, links followed to a file); each data file present."""
    extra = [n for n in os.environ.get("ARIEL_NEEDED_EXTRA", "").split(",") if n]
    extra_for = os.environ.get("ARIEL_NEEDED_PROGRAM", "shell/ariel_launcher")
    for rel in SYSTEM_PROGRAMS:
        path = f"{SYSTEM_DIR}/{rel}"
        mode = listing.get(path, ("",))[0]
        if not result(mode.startswith("-rwxr-xr-x"), f"initramfs: /{path} executable ({mode or 'absent'})"):
            continue
        with tempfile.TemporaryDirectory() as tmp:
            subprocess.run(["cpio", "-id", "--quiet", "-F", cpio, path], cwd=tmp)
            f = os.path.join(tmp, path)
            h = run("readelf", "-h", f).stdout
            d = run("readelf", "-d", f).stdout
            l = run("readelf", "-l", f).stdout
        kind_ok = "X86-64" in h and ("EXEC (Executable file)" in h or "DYN (Position-Independent" in h)
        needed = [x.rsplit("[", 1)[-1].rstrip("]") for x in d.splitlines() if "(NEEDED)" in x]
        if rel == extra_for:
            needed += extra
        interp = next((x.split(":", 1)[1].strip().rstrip("]") for x in l.splitlines()
                       if "Requesting program interpreter" in x), "")
        missing = [n for n in needed
                   if not any(resolve_path(listing, f"{dd}/{n}") for dd in LIB_DIRS)]
        unlinked = [n for n in RUN_NEEDED if n not in needed] if rel == "system/ariel-run" else []
        interp_ok = bool(interp) and resolve_path(listing, interp.lstrip("/")) is not None
        result(bool(kind_ok and needed and not missing and not unlinked and interp_ok),
               f"initramfs: /{path} x86-64 executable, interpreter {interp or '?'}, "
               f"NEEDED {', '.join(needed) or '?'}" + (f"; missing: {', '.join(missing)}" if missing else "")
               + (f"; not linked: {', '.join(unlinked)}" if unlinked else ""))
    absent = [f for f in SYSTEM_FILES if not listing.get(f"{SYSTEM_DIR}/{f}", ("",))[0].startswith("-")]
    result(not absent, f"initramfs: the {len(SYSTEM_FILES)} files of /{SYSTEM_DIR} (NID names, font, "
                       f"shaders, titles.conf)" + (f"; absent: {', '.join(absent)}" if absent else ""))


def check_sftp_server(cpio, listing):
    """SFTP (sdk/PROPOSAL-usb-sftp.md 4A): /usr/libexec/sftp-server, the path dropbear runs, is an
    x86-64 executable whose interpreter and NEEDED libraries are in the image; OpenSSH's server
    and its configuration are not."""
    path = "usr/libexec/sftp-server"
    mode = listing.get(path, ("",))[0]
    if result(mode.startswith("-rwxr-xr-x"), f"initramfs: /{path} executable ({mode or 'absent'})"):
        with tempfile.TemporaryDirectory() as tmp:
            subprocess.run(["cpio", "-id", "--quiet", "-F", cpio, path], cwd=tmp)
            f = os.path.join(tmp, path)
            h = run("readelf", "-h", f).stdout
            d = run("readelf", "-d", f).stdout
            l = run("readelf", "-l", f).stdout
        needed = [x.rsplit("[", 1)[-1].rstrip("]") for x in d.splitlines() if "(NEEDED)" in x]
        interp = next((x.split(":", 1)[1].strip().rstrip("]") for x in l.splitlines()
                       if "Requesting program interpreter" in x), "")
        missing = [n for n in needed if not any(resolve_path(listing, f"{dd}/{n}") for dd in LIB_DIRS)]
        ok = "X86-64" in h and bool(needed) and not missing and bool(interp) and \
            resolve_path(listing, interp.lstrip("/")) is not None
        result(ok, f"initramfs: /{path} x86-64, interpreter {interp or '?'}, NEEDED {', '.join(needed) or '?'}"
                   + (f"; missing: {', '.join(missing)}" if missing else ""))
    left = [p for p in ("usr/sbin/sshd", "usr/libexec/sshd-session", "etc/init.d/S50sshd", "etc/ssh/sshd_config")
            if p in listing]
    result(not left, "initramfs: OpenSSH's server and configuration removed (only sftp-server kept)"
                     + (f"; present: {', '.join(left)}" if left else ""))


# libSceTextToSpeech2's engine (sdk/PROPOSAL-text-to-speech.md, 1A; package ariel-espeak-ng):
# the program, the phoneme data, the dictionaries and the voice files of the 16 voices the runtime
# selects (Amendment 1, "The 17 voices"). The voice files are espeak-ng-data/lang of eSpeak NG
# 1.52.0; a voice loads the dictionary of its first language line (src/libespeak-ng/voices.c:548-553).
# ARIEL_ESPEAK_EXTRA adds paths under the data directory (comma separated): the selftest's control.
ESPEAK = "usr/bin/espeak-ng"
ESPEAK_DATA = "usr/share/espeak-ng-data"
ESPEAK_FILES = ["phondata", "phonindex", "phontab", "intonations"] + [
    f"{d}_dict" for d in ("ja", "en", "fr", "es", "de", "it", "nl", "pt", "ru", "ko", "sv", "pl", "tr")] + [
    f"lang/{v}" for v in ("jpx/ja", "gmw/en-US", "gmw/en", "roa/fr", "roa/es", "roa/es-419", "gmw/de",
                          "roa/it", "gmw/nl", "roa/pt", "roa/pt-BR", "zle/ru", "ko", "gmq/sv", "zlw/pl",
                          "trk/tr")] + [
    n for n in os.environ.get("ARIEL_ESPEAK_EXTRA", "").split(",") if n]


# The installer's and the live layout's tools (sdk/PROPOSAL-ssd-install.md, step 1): each a regular
# executable, never a busybox applet; mkfs.vfat the link dosfstools makes to mkfs.fat
# (package/dosfstools/dosfstools.mk:46-49). The places are where each package installs them
# (e2fsprogs and util-linux in /sbin as sfdisk; exfatprogs, autotools with prefix /usr, in
# /usr/sbin). ARIEL_FORMATTERS_EXTRA adds paths (comma separated): the selftest's control.
FORMATTERS = ["sbin/mke2fs", "sbin/mkfs.fat", "usr/sbin/mkfs.exfat", "sbin/wipefs"] + [
    n for n in os.environ.get("ARIEL_FORMATTERS_EXTRA", "").split(",") if n]


def check_formatters(listing):
    for p in FORMATTERS:
        mode, link = listing.get(p, ("", ""))
        result(mode.startswith("-rwxr-xr-x") and not link,
               f"initramfs: /{p} a program of its own ({(mode or 'absent') + (' ' + link if link else '')})")
    mode, link = listing.get("sbin/mkfs.vfat", ("", ""))
    result(mode.startswith("l") and link == "-> mkfs.fat",
           f"initramfs: /sbin/mkfs.vfat -> mkfs.fat ({(mode or 'absent') + (' ' + link if link else '')})")


def check_espeak(cpio, listing):
    """The speech engine: /usr/bin/espeak-ng an x86-64 executable whose interpreter and NEEDED
    libraries are in the image; each file of its data directory present and not empty."""
    mode = listing.get(ESPEAK, ("",))[0]
    if result(mode.startswith("-rwxr-xr-x"), f"initramfs: /{ESPEAK} executable ({mode or 'absent'})"):
        with tempfile.TemporaryDirectory() as tmp:
            subprocess.run(["cpio", "-id", "--quiet", "-F", cpio, ESPEAK], cwd=tmp)
            f = os.path.join(tmp, ESPEAK)
            h = run("readelf", "-h", f).stdout
            d = run("readelf", "-d", f).stdout
            l = run("readelf", "-l", f).stdout
        needed = [x.rsplit("[", 1)[-1].rstrip("]") for x in d.splitlines() if "(NEEDED)" in x]
        interp = next((x.split(":", 1)[1].strip().rstrip("]") for x in l.splitlines()
                       if "Requesting program interpreter" in x), "")
        missing = [n for n in needed if not any(resolve_path(listing, f"{dd}/{n}") for dd in LIB_DIRS)]
        ok = "X86-64" in h and bool(needed) and not missing and bool(interp) and \
            resolve_path(listing, interp.lstrip("/")) is not None
        result(ok, f"initramfs: /{ESPEAK} x86-64, interpreter {interp or '?'}, NEEDED {', '.join(needed) or '?'}"
                   + (f"; missing: {', '.join(missing)}" if missing else ""))
    sizes = {}
    r = run("cpio", "-itv", "--quiet", "-F", cpio, f"{ESPEAK_DATA}/*")
    for line in r.stdout.splitlines():
        fields = line.split()
        if len(fields) >= 9 and fields[0].startswith("-"):
            sizes[fields[-1]] = int(fields[4])
    absent = [p for p in ESPEAK_FILES if sizes.get(f"{ESPEAK_DATA}/{p}", 0) == 0]
    result(not absent, f"initramfs: /{ESPEAK_DATA}, the {len(ESPEAK_FILES)} files of the 16 voices "
                       f"(phoneme data, dictionaries, voice files; {sum(sizes.values())} bytes in "
                       f"{len(sizes)} files)" + (f"; absent or empty: {', '.join(absent)}" if absent else ""))


# The ESP's room (sdk/PROPOSAL-ssd-install.md, point 1: "the image check fails the build when two
# copies plus the logs no longer fit"): ariel-update holds the running system file and the new one
# (ARIEL/SYSTEM, usr/lib/arielos/system-slots), beside the boot loader, the fonts (ARIEL/fonts, in the image
# already, so not in its free bytes) and the files the system
# writes on the ESP: ARIEL/boot.log, ARIEL/launcher.log and the small switches. ESP_LOG_ROOM is
# their allowance, a choice, not a sourced value (the logs are the bring-up's text plus one dmesg). The free room is read from the FAT32 itself (mdir's free
# bytes) with the image's own files in place. ARIEL_ESP_EXTRA (bytes) adds to the system file's
# size: the selftest's control.
ESP_LOG_ROOM = 16 * MIB


def check_esp_room(image, esp_first, efi_size):
    r = run("minfo", "-i", f"{image}@@{esp_first * SECTOR}", "::")
    m = re.search(r"cluster size:\s*(\d+) sectors", r.stdout)   # mtools 4's minfo line
    spc = int(m.group(1)) if m else 0
    d = run("mdir", "-i", f"{image}@@{esp_first * SECTOR}", "::")
    f = re.search(r"([\d ]+) bytes free", d.stdout)
    free = int(f.group(1).replace(" ", "")) if f else -1
    extra = int(os.environ.get("ARIEL_ESP_EXTRA", "0"))
    efi = efi_size + extra
    cluster = max(spc, 1) * SECTOR
    # the second system, rounded up to whole clusters
    need = -(-efi // cluster) * cluster + ESP_LOG_ROOM
    # the running copy is already on the ESP; with ARIEL_ESP_EXTRA it is that much larger
    need += -(-extra // cluster) * cluster
    result(free >= 0 and spc > 0 and free >= need,
           f"ESP room: {free} bytes free with the image's files, a second system file "
           f"({efi} bytes) + {ESP_LOG_ROOM // MIB} MiB of logs need {need} "
           f"(cluster {cluster} bytes)")


def is_pe(data):
    return len(data) > 64 and data[:2] == b"MZ" and data[struct.unpack_from("<I", data, 60)[0]:][:4] == b"PE\0\0"


def is_kernel(data):
    """A Linux kernel: "HdrS" at 0x202 (Documentation/arch/x86/boot.rst), how the running system tells a
    system file from a boot loader (usr/lib/arielos/system-slots, ss_is_system)."""
    return data[0x202:0x206] == b"HdrS"


# The loader's settings (usr/lib/arielos/boot-loader, bl_conf; why each: research/system-update-loader.md,
# section 1). Written out here again, so that a change there is judged.
LOADER_CONF = ["timeout menu-disabled", "editor no", "auto-entries no", "auto-firmware no", "secure-boot-enroll off"]


def check_boot_files(image, esp_first, images, tmp):
    """The boot partition of sdk/PROPOSAL-system-update.md, point 3: BOOTX64.EFI the boot loader, one
    system in ARIEL/SYSTEM under its version and hash, its entry with no try counter, loader.conf."""
    at = f"{image}@@{esp_first * SECTOR}"

    def take(path):
        out = os.path.join(tmp, "take")
        if os.path.exists(out):
            os.remove(out)
        if run("mcopy", "-n", "-i", at, f"::{path}", out).returncode:
            return None
        with open(out, "rb") as f:
            return f.read()

    def names(folder):
        r = run("mdir", "-b", "-i", at, f"::{folder}")
        return sorted(l.strip().rsplit("/", 1)[-1] for l in r.stdout.splitlines() if l.strip() and not l.endswith("/")) \
            if r.returncode == 0 else []

    with open(os.path.join(images, "boot-loader.efi"), "rb") as f:
        loader = f.read()
    with open(os.path.join(images, "bzImage"), "rb") as f:
        kernel = f.read()
    data = take("EFI/BOOT/BOOTX64.EFI")
    if result(data is not None, "EFI/BOOT/BOOTX64.EFI present on the ESP"):
        result(data == loader, f"BOOTX64.EFI is the built boot loader, byte for byte ({len(data)} bytes)")
        result(is_pe(data) and not is_kernel(data),
               "BOOTX64.EFI has the MZ and PE headers of an EFI application, and is no kernel")
    files = names("ARIEL/SYSTEM")
    short = hashlib.sha256(kernel).hexdigest()[:12]
    ok = len(files) == 1 and re.fullmatch(r"[0-9A-Za-z._-]{1,40}-" + short + r"\.efi", files[0]) is not None
    if not result(ok, f"ARIEL/SYSTEM: one system file, <version>-{short}.efi ({', '.join(files) or 'none'})"):
        return
    name = files[0][:-4]
    data = take(f"ARIEL/SYSTEM/{files[0]}")
    result(data == kernel, "the system file is the built one (bzImage and the fonts after it), byte for byte")
    result(is_pe(data) and is_kernel(data), "the system file has the MZ and PE headers of an EFI application, and HdrS")
    entries = names("loader/entries")
    want = [f"title ArielOS {name[:-13]}", "sort-key arielos", "version 1", f"efi /ARIEL/SYSTEM/{name}.efi",
            f"options ariel.system={name}"]
    got = (take(f"loader/entries/arielos-{name}.conf") or b"").decode("utf-8", "replace").splitlines()
    result(entries == [f"arielos-{name}.conf"] and got == want,
           f"loader/entries: that system's entry alone, with no try counter ({', '.join(entries) or 'none'})"
           + ("" if got == want else f"; its text: {got}"))
    conf = (take("loader/loader.conf") or b"").decode("utf-8", "replace").splitlines()
    result(conf == LOADER_CONF, "loader.conf: no menu, no key, no other entry, no enrolment, no default"
                                + ("" if conf == LOADER_CONF else f"; its text: {conf}"))
    top = run("mdir", "-b", "-i", at, "::loader").stdout.lower()
    result("random-seed" not in top and "keys" not in top, "loader/: no random-seed and no keys (the loader writes neither)")


def check_update_tools(cpio, listing, images):
    """What an update and a new system's start need (sdk/PROPOSAL-system-update.md, point 3): the programs,
    and the boot loader a disk of 0.1.0's layout gets, the image's own."""
    for p in ("usr/bin/ariel-update", "usr/lib/arielos/system-boot"):
        mode = listing.get(p, ("",))[0]
        result(mode.startswith("-rwxr-xr-x"), f"initramfs: /{p} is executable ({mode or 'absent'})")
    for p in ("usr/lib/arielos/system-slots", "usr/lib/arielos/boot-loader"):
        mode = listing.get(p, ("",))[0]
        result(mode.startswith("-"), f"initramfs: /{p} ({mode or 'absent'})")
    rel = "usr/lib/arielos/boot-loader.efi"
    got = b""
    with tempfile.TemporaryDirectory() as tmp:
        subprocess.run(["cpio", "-id", "--quiet", "-F", cpio, rel], cwd=tmp)
        f = os.path.join(tmp, rel)
        if os.path.isfile(f):
            with open(f, "rb") as h:
                got = h.read()
    with open(os.path.join(images, "boot-loader.efi"), "rb") as f:
        result(got == f.read(), f"initramfs: /{rel} is the image's boot loader, byte for byte ({len(got)} bytes)")


def main():
    image, images = sys.argv[1], sys.argv[2]
    name = os.path.basename(image)

    # 1. The image matches the .sha256 written beside it.
    h = hashlib.sha256()
    with open(image, "rb") as f:
        for block in iter(lambda: f.read(MIB), b""):
            h.update(block)
    with open(image + ".sha256") as s:
        want = s.read().split()[0]
    result(h.hexdigest() == want, f"{name}: SHA256 matches {name}.sha256")

    # 2. The partition table: GPT, the ESP first at 1 MiB with 256 MiB (sdk/PROPOSAL-ssd-install.md,
    #    point 1: fixed), the data partition last with 256 MiB (point 5A); ARIEL-GAMES is made by
    #    the first boot (usr/lib/arielos/live-layout), not carried.
    with open(image, "rb") as f:
        f.seek(450)
        mbr_type = f.read(1)
        parts = gpt_partitions(f)
    result(mbr_type == b"\xee", "protective MBR (type 0xEE)")
    if not result(parts is not None and len(parts) == 2, f"GPT with two partitions ({parts})"):
        return
    (t1, f1, l1), (t2, f2, l2) = parts
    result(t1 == ESP_TYPE and f1 * SECTOR == MIB and (l1 - f1 + 1) * SECTOR == 256 * MIB,
           f"partition 1: ESP type, at 1 MiB, 256 MiB ({t1}, LBA {f1}-{l1})")
    result(t2 == LINUX_TYPE and f2 > l1 and (l2 - f2 + 1) * SECTOR == 256 * MIB,
           f"partition 2: Linux data type, after the ESP, 256 MiB ({t2}, LBA {f2}-{l2})")
    size = os.path.getsize(image)
    result(size < 800 * MIB, f"image size {size // MIB} MiB, under 800 MiB")

    # 3. The ESP: FAT32 labelled ARIELBOOT, the boot loader, one system and its entry.
    with open(image, "rb") as f:
        f.seek(f1 * SECTOR)
        boot = f.read(SECTOR)
    label, fstype = boot[71:82].decode("ascii", "replace"), boot[82:90].decode("ascii", "replace")
    result(fstype == "FAT32   " and label.rstrip() == "ARIELBOOT",
           f"ESP boot sector: '{fstype.strip()}', label '{label.strip()}'")
    with tempfile.TemporaryDirectory() as tmp:
        check_boot_files(image, f1, images, tmp)
        r = run("mdir", "-b", "-i", f"{image}@@{f1 * SECTOR}", "::ARIEL")
        result(r.returncode == 0 and "README.TXT" in r.stdout.upper(), "ARIEL/README.txt on the ESP")
        result("AUTHORIZED_KEYS" not in r.stdout.upper(), "no authorized_keys in the image (the user adds it)")
        check_boot_fonts(image, f1)
        check_carried_fonts(os.path.join(images, "bzImage"), os.path.join(images, "rootfs.cpio"))
        check_esp_room(image, f1, os.path.getsize(os.path.join(images, "bzImage")))

        # 4. The data partition: ext4 labelled ARIEL-DATA.
        part = os.path.join(tmp, "data.ext4")
        with open(image, "rb") as f, open(part, "wb") as o:
            f.seek(f2 * SECTOR)
            o.write(f.read((l2 - f2 + 1) * SECTOR))
        r = run("dumpe2fs", "-h", part)
        sb = r.stdout
        result(r.returncode == 0 and "Filesystem volume name:   ARIEL-DATA" in sb and " extent" in sb,
               "partition 2: ext4 (extents), label ARIEL-DATA")
        bsize = next((l.split()[-1] for l in sb.splitlines() if l.startswith("Block size:")), "?")
        result(bsize == "4096" and " 64bit" in sb,
               f"partition 2: 4 KiB blocks and 64bit, made for the grown size (block size {bsize})")

    # 5. The initramfs: inside the kernel, what the init needs, the firmware, root without a
    #    password.
    cpio = os.path.join(images, "rootfs.cpio")
    result(cpio_in_kernel(os.path.join(images, "bzImage"), cpio),
           "bzImage carries rootfs.cpio byte for byte (its payload unpacked, the initramfs found)")
    csize = os.path.getsize(cpio)
    r = run("cpio", "-itv", "--quiet", "-F", cpio)
    listing = {}
    sizes = {}                    # regular files: name -> bytes
    for line in r.stdout.splitlines():
        # mode links user group size|"major, minor" month day time name [-> target]; the names
        # of a Buildroot root file system have no spaces.
        fields = line.split()
        if "->" in fields:
            i = fields.index("->")
            listing[fields[i - 1]] = (fields[0], " ".join(fields[i:]))
        elif fields:
            listing[fields[-1]] = (fields[0], "")
            if fields[0].startswith("-") and fields[4].isdigit():
                sizes[fields[-1]] = int(fields[4])
    # What stays in RAM after the bring-up: every file's bytes (page rounding not counted) minus
    # amdgpu.ko (the bring-up deletes it once the driver is loaded).
    total = sum(sizes.values())
    ko = next((n for n in sizes if n.startswith("lib/modules/") and n.endswith("/" + AMDGPU_KO)), None)
    ko_size = sizes.get(ko, 0) if ko else 0
    keep = os.environ.get("ARIEL_RESIDENT_KEEP_KO") == "1"
    resident = total - (0 if keep else ko_size)
    result(ko is not None and resident <= CPIO_LIMIT,
           f"initramfs resident after the bring-up {resident / MIB:.1f} MiB ({resident} bytes: "
           f"{total} bytes of files{'' if keep else f' minus /{ko} {ko_size}'}), within the "
           f"{CPIO_LIMIT // MIB} MiB of point 4; rootfs.cpio itself {csize / MIB:.1f} MiB"
           + ("" if ko else "; amdgpu.ko not found in the initramfs"))
    need = ["init", "usr/sbin/dropbear", "usr/bin/dropbearkey", "sbin/sfdisk", "sbin/blkid",
            "sbin/blockdev", "sbin/e2fsck", "sbin/resize2fs", "usr/share/udhcpc/default.script",
            "etc/arielos-version", "dev/console", "etc/mdev.conf", "usr/lib/arielos/usb-mount",
            "usr/lib/arielos/find-label", "usr/lib/arielos/ext1-mount",
            "usr/lib/arielos/ext1-write", "usr/lib/arielos/usb-write",
            "usr/lib/arielos/image-mount", "usr/lib/arielos/pkg-mount", "usr/lib/arielos/pkg-check",
            "usr/lib/arielos/bringup", "usr/lib/arielos/wgp-check", "usr/lib/arielos/live-layout",
            "usr/lib/arielos/launcher-stand-in",
            "etc/arielos-login", "usr/lib/arielos/login-hint", "usr/bin/ariel-update", "usr/lib/arielos/boot-fonts"]
    for p in need:
        mode, link = listing.get(p, ("", ""))
        ok = bool(mode) and "busybox" not in link
        result(ok, f"initramfs: /{p} ({mode} {link})".rstrip())
    result(listing.get("init", ("",))[0].startswith("-rwxr-xr-x"), "initramfs: /init is executable")
    result(listing.get("usr/lib/arielos/usb-mount", ("",))[0].startswith("-rwxr-xr-x"),
           "initramfs: /usr/lib/arielos/usb-mount is executable (mdev runs it, sdk/PROPOSAL-usb-sftp.md 2A)")
    result(listing.get("usr/lib/arielos/find-label", ("",))[0].startswith("-rwxr-xr-x"),
           "initramfs: /usr/lib/arielos/find-label is executable (the bring-up's labels, never an NVMe "
           "device, sdk/PROPOSAL-nvme-games.md step 1)")
    result(listing.get("usr/lib/arielos/ext1-mount", ("",))[0].startswith("-rwxr-xr-x"),
           "initramfs: /usr/lib/arielos/ext1-mount is executable (the SSD's games read only at /mnt/ext1, "
           "sdk/PROPOSAL-nvme-games.md step 3)")
    result(listing.get("usr/lib/arielos/ext1-write", ("",))[0].startswith("-rwxr-xr-x"),
           "initramfs: /usr/lib/arielos/ext1-write is executable (ariel_copy's write window on the SSD, "
           "sdk/PROPOSAL-nvme-games.md step 3b)")
    result(listing.get("usr/lib/arielos/usb-write", ("",))[0].startswith("-rwxr-xr-x"),
           "initramfs: /usr/lib/arielos/usb-write is executable (ariel_copy's and ariel_report's write window on a USB drive, "
           "sdk/PROPOSAL-usb-sftp.md Amendment 1)")
    check_update_tools(cpio, listing, images)
    result(listing.get("usr/lib/arielos/bringup", ("",))[0].startswith("-rwxr-xr-x"),
           "initramfs: /usr/lib/arielos/bringup is executable (PID 1 runs it, sdk/PROPOSAL-boot-to-launcher.md 1A)")
    result(listing.get("usr/lib/arielos/launcher-stand-in", ("",))[0].startswith("-rwxr-xr-x"),
           "initramfs: /usr/lib/arielos/launcher-stand-in is executable (the offline test's launcher, boot-to-launcher step 3)")
    check_init(cpio, listing)
    check_libraries(cpio, listing)
    check_ca_bundle(cpio, listing)
    check_system_programs(cpio, listing)
    check_options_and_fonts(cpio)
    check_sftp_server(cpio, listing)
    check_espeak(cpio, listing)
    check_formatters(listing)
    fw =sorted(p for p in listing if p.startswith("lib/firmware/amdgpu/cyan_skillfish"))
    result(len(fw) == 8, f"initramfs: {len(fw)} Cyan Skillfish firmware files (8 expected)")
    # The NIC's: the name r8169 asks for on the board's RTL8168h (os/kernel/nic-firmware.sh).
    for p in NIC_FW:
        mode = listing.get(p, ("", ""))[0]
        result(mode.startswith("-"), f"initramfs: /{p} ({mode or 'absent'})")
    with tempfile.TemporaryDirectory() as tmp:
        subprocess.run(["cpio", "-id", "--quiet", "-F", cpio, "etc/shadow"], cwd=tmp)
        shadow = os.path.join(tmp, "etc", "shadow")
        root = ""
        if os.path.exists(shadow):
            with open(shadow) as s:
                root = next((l for l in s if l.startswith("root:")), "")
    result(root.startswith("root:*:"), f"initramfs: root has no password ({root.strip()[:12]}...)")


if __name__ == "__main__":
    main()
    print(f"check-image: {failures} failure(s)")
    sys.exit(1 if failures else 0)

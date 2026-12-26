# Project Ariel - development image
#
# Use the SAME Fedora version as the BC-250's Bazzite (on the board: `rpm -E %fedora`).
# That way binaries built here run on the host with Bazzite's own glibc/libdrm.
#
#   docker build -t ariel-dev --build-arg FEDORA_VERSION=44 docker/
#   podman build -t ariel-dev --build-arg FEDORA_VERSION=44 docker/   # on the BC-250
#
ARG FEDORA_VERSION=44
FROM registry.fedoraproject.org/fedora:${FEDORA_VERSION}

# A single layer, no weak dependencies, clean cache -> smaller image.
#  - C/C++ toolchain and build systems ...... phases 0-8, AnyPS5 (CMake)
#  - libdrm-devel ........................... SDK (libdrm_amdgpu + KMS)
#  - llvm (with the AMDGPU target) .......... disassembling gfx1013 ISA (llvm-mc/llvm-objdump)
#  - python3 + pyelftools ................... step A (static ELF analysis)
#  - vulkan/spirv/glslang/SDL3 .............. phase 5 (RADV) and AnyPS5
#  - meson/bison/flex/mako .................. phase 2 (building Mesa/ACO)
RUN dnf -y --setopt=install_weak_deps=False install \
        gcc gcc-c++ clang lld llvm make cmake ninja-build meson \
        pkgconf-pkg-config git gdb strace file binutils diffutils \
        libdrm-devel \
        python3 python3-pip python3-pyelftools python3-mako python3-pyyaml \
        bison flex zlib-devel libzstd-devel expat-devel elfutils-libelf-devel \
        vulkan-headers vulkan-loader-devel vulkan-tools \
        spirv-tools spirv-headers-devel glslang \
        SDL3-devel \
    && dnf clean all && rm -rf /var/cache/dnf /var/cache/libdnf5

# FFmpeg's headers for libSceAvPlayer (sdk/PROPOSAL-avplayer.md A): Fedora's ffmpeg-free, the same
# sonames (.so.62) as the board's FFmpeg 8.1.3, which ariel-run links at run time. A layer of its
# own so the one above stays cached.
RUN dnf -y --setopt=install_weak_deps=False install ffmpeg-free-devel ffmpeg-free \
    && dnf clean all && rm -rf /var/cache/dnf /var/cache/libdnf5

# Noto Sans's static Regular and SemiBold: the launcher's two text weights (tools/fontc, DESIGN.md
# Typography). stb_truetype draws only a variable font's default instance, so the 600 weight
# comes from its static file. A layer of its own so the ones above stay cached.
RUN dnf -y --setopt=install_weak_deps=False install google-noto-sans-fonts \
    && dnf clean all && rm -rf /var/cache/dnf /var/cache/libdnf5

# OpenSSL's headers for libSceSsl's TLS (sdk/PROPOSAL-net.md 5A): the same libssl.so.3 /
# libcrypto.so.3 (3.5.9) as the board's openssl-libs, which ariel-run links at run time. A layer of
# its own so the ones above stay cached.
RUN dnf -y --setopt=install_weak_deps=False install openssl-devel \
    && dnf clean all && rm -rf /var/cache/dnf /var/cache/libdnf5

# nghttp2's headers for libSceHttp2's HTTP/2 (sdk/PROPOSAL-http2.md, amendment 2, 2A): the library
# AnyPS5's libSceHttp2 uses, MIT; libnghttp2.so.14, which ariel-run links at run time (the system
# image carries Buildroot's, os/README/packages.md). A layer of its own so the ones above stay cached.
RUN dnf -y --setopt=install_weak_deps=False install libnghttp2-devel \
    && dnf clean all && rm -rf /var/cache/dnf /var/cache/libdnf5

# eSpeak NG, libSceTextToSpeech2's speech engine (sdk/PROPOSAL-text-to-speech.md, 1A): the program
# the runtime starts as its own process (GPL-3.0+, nothing links to it), Fedora 44's 1.52.0, the
# version the system image builds (os/br2-external/package/ariel-espeak-ng). A layer of its own so
# the ones above stay cached.
RUN dnf -y --setopt=install_weak_deps=False install espeak-ng \
    && dnf clean all && rm -rf /var/cache/dnf /var/cache/libdnf5

# SQLite's headers for the launcher's record of installed titles (TODO/part1-phase7-ui-design-a.md,
# "SQLite for the record, later", step 3): the PS5 keeps its installed-app list in the SQLite file
# /system_data/priv/mms/app.db (research/appdb-spec.md). Public domain (sqlite.org/copyright.html);
# Fedora 44's 3.51.x, libsqlite3.so.0, which the launcher will link (the system image carries
# Buildroot's, os/README/packages.md). A layer of its own so the ones above stay cached.
RUN dnf -y --setopt=install_weak_deps=False install sqlite-devel \
    && dnf clean all && rm -rf /var/cache/dnf /var/cache/libdnf5

# libcurl's headers for ariel-system-update (sdk/PROPOSAL-system-update.md, point 4;
# shell/ariel_system_update.c): the curl licence; libcurl.so.4 (the system image carries Buildroot's,
# os/README/packages.md). A layer of its own so the ones above stay cached.
RUN dnf -y --setopt=install_weak_deps=False install libcurl-devel \
    && dnf clean all && rm -rf /var/cache/dnf /var/cache/libdnf5

WORKDIR /work
CMD ["bash"]

# ArielOS builder: the container that builds the system image (sdk/PROPOSAL-system-image.md, 1A).
#
# Built by the wrappers, never by hand:   os/build.ps1 image   |   os/build.sh image
#
# The recipe is Buildroot's own builder container (support/docker/Dockerfile and debian.sources of
# Buildroot 2025.02.19): the same Debian tag and the Debian snapshot archive of that date, so the
# host packages are the ones Buildroot's CI builds with, and they never move. Differences, each for
# a reason:
#  - the base pinned by digest as well as by tag;
#  - no bzr / cvs / mercurial / subversion / flake8 / pytest / qemu-system-arm|misc (Buildroot's
#    own CI tests only; no package of this image downloads with them);
#  - no host tar 1.35 built here: Buildroot builds its own host-tar when the host's is older
#    (support/dependencies/check-host-tar.sh);
#  - added: ovmf + mtools + openssh-client + xz-utils for the offline QEMU test (proposal, 10);
#  - added: exfatprogs + ntfs-3g (mkfs.exfat, mkntfs) for the QEMU test's USB drives
#    (sdk/PROPOSAL-usb-sftp.md, step 2);
#  - added: btrfs-progs (mkfs.btrfs, btrfs inspect-internal) for the QEMU test's stand-in of
#    Bazzite's btrfs volume (sdk/PROPOSAL-nvme-games.md step 3);
#  - the Buildroot release itself, downloaded and checked against the SHA256 of its signed .sign.
#    Signature checked once, 2026-11-10: "Good signature from Arnout Vandecappelle
#    <arnout@rnout.be>", key 18C7 DF28 19C1 733D 822D 599E A500 D6EE 9CB0 E540 (the key named in
#    the .sign file, gitlab.com/-/snippets/4836881).
FROM debian:bookworm-20250203@sha256:4abf773f2a570e6873259c4e3ba16de6c6268fb571fd46ec80be7c67822823b3

ENV DEBIAN_FRONTEND=noninteractive
COPY debian.sources /etc/apt/sources.list.d/debian.sources
RUN rm -f /etc/apt/sources.list.d/debian.sources.dpkg-dist /etc/apt/sources.list \
    && apt-get -o APT::Retries=3 -o APT::Acquire::http::Timeout=60 update -y \
    && apt-get -o APT::Retries=3 -o APT::Acquire::http::Timeout=60 \
        install -y --no-install-recommends \
        bc build-essential ca-certificates cmake cpio curl file g++ git \
        libncurses5-dev locales python3 python3-magic python3-pexpect rsync unzip wget \
        qemu-system-x86 ovmf mtools openssh-client xz-utils exfatprogs ntfs-3g btrfs-progs \
    && apt-get -y autoremove && apt-get -y clean && rm -rf /var/lib/apt/lists/*

# A UTF-8 locale, as Buildroot's recipe (a toolchain with locales needs one).
RUN sed -i 's/# \(en_US.UTF-8\)/\1/' /etc/locale.gen && /usr/sbin/locale-gen

# The Buildroot release. The hash is the one of buildroot-2025.02.19.tar.xz.sign; a wrong value
# must stop the build (os/build.sh selftest passes a wrong one on purpose).
ARG BR_VERSION=2025.02.19
ARG BR_SHA256=e5e58bff1da91f022f60cefdfe280140c08023cd0aeec1e5f6f9da0ea866d69c
RUN curl -sSfL -o /tmp/br.tar.xz "https://buildroot.org/downloads/buildroot-${BR_VERSION}.tar.xz" \
    && echo "${BR_SHA256}  /tmp/br.tar.xz" | sha256sum -c - \
    && mkdir -p /opt/buildroot \
    && tar -xJf /tmp/br.tar.xz -C /opt/buildroot --strip-components=1 \
    && rm /tmp/br.tar.xz \
    && test -f /opt/buildroot/Makefile \
    && echo "${BR_VERSION}" > /opt/buildroot/.ariel-version

# A plain user, its home not writable (catches a
# build writing into $HOME), as Buildroot's recipe. /build and /dl are where the named volumes
# ariel-os-build and ariel-os-dl mount: a fresh named volume takes this ownership.
RUN useradd -ms /bin/bash br-user \
    && mkdir -p /build /dl /out \
    && chown br-user:br-user /build /dl /out \
    && chmod 555 /home/br-user

USER br-user
WORKDIR /home/br-user
ENV HOME=/home/br-user LC_ALL=en_US.UTF-8 BR2_DL_DIR=/dl
CMD ["bash"]

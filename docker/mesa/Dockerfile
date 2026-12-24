# Project Ariel - pinned Mesa build (RADV + ACO + AMDGPU drm-shim), for offline shader compilation
#
# A separate image on top of ariel-dev, so the main development image never changes:
#
#   docker build -t ariel-mesa:26.2.6-f44 docker/mesa/
#
# Why this version: Fedora 44 packages Mesa 26.2.6, so ACO here is the compiler the
# board's RADV uses (to be confirmed on the board: Bazzite may ship its own Mesa build).
# Phase 3 and Phase 5 need that: same shader code as RADV, so comparisons isolate the
# API/driver cost (tests/compute/README.md, compiler decision).
#
# Integrity: the tarball's SHA-512 matches Fedora's dist-git
# (src.fedoraproject.org/rpms/mesa, branch f44, file "sources"); its SHA-256 is pinned here.
#
# What is built:
#   - RADV (vulkan-drivers=amd) with ACO only (no LLVM backend)
#   - libamdgpu_noop_drm_shim.so: a fake amdgpu kernel device, so RADV runs without a GPU
#   - amdgpu_dump_states: dumps a real device's info for a new drm-shim entry. Mesa 26.2.6
#     has CHIP_GFX1013 ("AMD BC-250") but no drm-shim entry for it; the entry comes from
#     running this tool on the board (read-only AMDGPU_INFO queries, no submission).
# No GL, no window system, no video.
ARG BASE=ariel-dev:f44
FROM ${BASE}

ARG MESA_VERSION=26.2.6
ARG MESA_SHA256=b9436b3e1a8be76fbd4823dc884f90596ab7c6ac5e1867a305e66ffccfb31a92

# python3-packaging: Mesa's meson.build checks the mako version with it.
RUN dnf -y --setopt=install_weak_deps=False install python3-packaging \
 && dnf clean all && rm -rf /var/cache/dnf /var/cache/libdnf5

RUN curl -fL -o /tmp/mesa.tar.xz "https://archive.mesa3d.org/mesa-${MESA_VERSION}.tar.xz" \
 && echo "${MESA_SHA256}  /tmp/mesa.tar.xz" | sha256sum -c - \
 && mkdir -p /opt/src && tar xf /tmp/mesa.tar.xz -C /opt/src && rm /tmp/mesa.tar.xz \
 && cd "/opt/src/mesa-${MESA_VERSION}" \
 && meson setup build --prefix=/opt/mesa -Dbuildtype=release \
        -Dvulkan-drivers=amd -Dgallium-drivers= -Dplatforms= -Dvideo-codecs= \
        -Dtools=drm-shim -Dllvm=disabled -Damd-use-llvm=false \
        -Dopengl=false -Dglx=disabled -Degl=disabled -Dgles1=disabled -Dgles2=disabled \
        -Dvulkan-layers= \
 && ninja -C build install \
 && install -D -m 0755 build/src/amd/drm-shim/amdgpu_dump_states /opt/mesa/bin/amdgpu_dump_states

# RADV through the drm-shim (no GPU): select the emulated chip with AMDGPU_GPU_ID.
ENV VK_DRIVER_FILES=/opt/mesa/share/vulkan/icd.d/radeon_icd.x86_64.json \
    ARIEL_DRM_SHIM=/opt/mesa/lib64/libamdgpu_noop_drm_shim.so

# The BC-250's own drm-shim entry (AMDGPU_GPU_ID=gfx1013), from amdgpu_dump_states run on the
# board. A separate layer: only amdgpu_devices.c recompiles, the Mesa build above stays cached.
COPY add_gfx1013.py gfx1013_device.inc /opt/src/ariel/
RUN python3 /opt/src/ariel/add_gfx1013.py "/opt/src/mesa-${MESA_VERSION}/src/amd/common/amdgpu_devices.c" \
        /opt/src/ariel/gfx1013_device.inc \
 && ninja -C "/opt/src/mesa-${MESA_VERSION}/build" install

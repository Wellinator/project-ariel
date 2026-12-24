# ArielOS image: Kernel, image layout, offline boot test, firmware

Part of [the ArielOS image document](../README.md): The pinned kernel and its patches, the disk image and its init steps, the QEMU boot test, the firmware, and the Buildroot release check.

The pinned Linux kernel and the image's kernel patches, the disk image and its init steps, the
offline boot test in QEMU, the amdgpu and NIC firmware, and the Buildroot release check. Split by
subject (`docs/DOC-RULES.md`); the text lives in the parts below.

- [`kernel-image/kernel.md`](kernel-image/kernel.md): "The kernel": Linux 6.18.62 and its hash, the configuration fragment and `check-config.sh`, the NVMe SSD read only, the NIC.
- [`kernel-image/kernel-patches.md`](kernel-image/kernel-patches.md): "The kernel patches (power telemetry, VM unmap sync)": patches 0001-0007, their checks, the patch set's fingerprint and the kernel rebuild.
- [`kernel-image/image-and-boot-test.md`](kernel-image/image-and-boot-test.md): "The image (step 3)" and "The offline boot test (step 4)": the disk layout, the init steps, the QEMU judgements and controls, what QEMU does not prove.
- [`kernel-image/firmware-and-release.md`](kernel-image/firmware-and-release.md): "The firmware" (amdgpu and r8169) and "The Buildroot release check".

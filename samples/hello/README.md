# Phase 0: the console hello world

A C program that talks to the BC-250 GPU without Vulkan:
KMS for the display, libdrm_amdgpu for memory and submission, and a
hand-built PM4 IB.

## What happens on screen

| Step | Who writes | Expected color |
|---|---|---|
| Modeset done | CPU | **red** (2 s) |
| IB executed and fence signaled | GPU, via `DMA_DATA` | **green** (5 s) |
| End | the text console comes back | |

## Why CP DMA (`DMA_DATA`) and not a compute shader

- `DMA_DATA` with `SRC_SEL=DATA` is **a single packet**, executed by the CP itself.
  It needs no shader binary, no `COMPUTE_PGM_*` registers, no descriptors and no
  `DISPATCH`.
- If the screen turns green, all of these are proven: VA mapping, BO residency,
  IB submission on the GFX ring, the fence, L2 write-back and scanout. If it
  fails, the defect is in one of those, not in a shader.
- The compute fill shader is the first step of Phase 2 and will reuse all of this.

**Relation to the PS5:** this is the same model as GNM/AGC. The game writes PM4
dwords into a buffer in its own memory and hands the pointer to the GPU. There
is no API translation and no state validation. The kernel only schedules the IB
and appends the fence.

## Where every value comes from

All values are commented in `pm4.h`. Summary:

| Item | Value | Source |
|---|---|---|
| PKT3 header | `3<<30 \| count<<16 \| op<<8` | kernel `amdgpu/nvd.h` `PACKET3()`; Mesa `sid.h` `PKT3()` |
| `NOP` / `DMA_DATA` | `0x10` / `0x50` | `nvd.h`, `sid.h` |
| `DMA_DATA` fields | `ENGINE[0]`, `DST_SEL[21:20]`, `SRC_SEL[30:29]`, `CP_SYNC[31]`, `BYTE_COUNT[25:0]` | `nvd.h` |
| `DST_SEL=3` (L2), `SRC_SEL=2` (DATA) | | `nvd.h`; used in Mesa `radv_cp_dma.c` |
| L2 on GFX10 | `cp_dma_use_L2 = gfx>=7 && !gfx12` | Mesa `ac_gpu_info.c` |
| IB padding | 8 dwords, `NOP` / `PKT3_NOP_PAD` | Mesa `ac_gpu_info.c`, `radv_amdgpu_cs.c` |
| L2 write-back after the IB | `RELEASE_MEM` with `GCR_GL2_WB` | kernel `gfx_v10_0.c` `gfx_v10_0_ring_emit_fence()` |
| Linear pitch multiple of 256 B | | kernel `amdgpu_display.c` `amdgpu_display_verify_sizes()` |
| Structs and ioctls | | libdrm `amdgpu/amdgpu.h`, `include/uapi/drm/amdgpu_drm.h` |

### What is still uncertain on gfx1013 and how the program tests it

1. **Actual `BYTE_COUNT` width.** `nvd.h` says 26 bits, but we use 1 MiB
   packets, which fit even the older 21-bit field. If the readback fails, the
   program reports which packet holds the first wrong value.
2. ~~**Contiguous VRAM + CPU access.**~~ Resolved on the board: userspace may
   not set `VRAM_CONTIGUOUS` (it is not in `AMDGPU_GEM_CREATE_SETTABLE_MASK`,
   kernel `amdgpu_gem.h`; the ioctl returns `-EINVAL`). The program no longer
   asks for it; the kernel makes the BO contiguous when it pins it for scanout.
3. **Modifiers in the BC-250 display core.** If `AddFB2` with `MOD_LINEAR` is
   rejected, the program retries without a modifier.
4. **Sensors** (`GFX_SCLK`, `GPU_TEMP`). If unsupported, they print `n/a`.
5. **CUs and mask.** The program prints what the kernel reports. We expect
   24 CUs on the stock configuration.

---

## Build (on Bazzite, without touching the base system)

Bazzite is immutable, so build inside a distrobox running **the same Fedora
version** as the host. The binary then runs on the host with the host's own
glibc and libdrm.

```sh
# once
distrobox create -n ariel -i registry.fedoraproject.org/fedora-toolbox:$(rpm -E %fedora)
distrobox enter ariel -- sudo dnf install -y gcc make pkgconf-pkg-config libdrm-devel

# build (the home folder is shared with the container)
cd ~/ariel/samples/hello
distrobox enter ariel -- make
```

To copy from the development PC: `scp -r samples user@bc250:~/ariel/`.

**Alternative with the project container** (same image on the PC and on the board):

```powershell
.\scripts\dev.ps1 make -C samples/hello          # development PC (Docker Desktop)
```
```sh
./scripts/dev.sh make -C samples/hello           # BC-250 (podman; uses the host's Fedora version)
GPU=1 ./scripts/dev.sh samples/hello/ariel_hello --no-kms   # test 1 inside the container
```

The easiest path is the LAN test bench: `ariel run hello` (the sample on screen) or
`ariel test hello` (all three tests; see `tools/README.md`).

## How to run: three tests, in order

Enable SSH first (`sudo systemctl enable --now sshd`) and watch the output from
another machine. The monitor then shows only the result.

### Test 1: GPU only (the graphical session may stay up)

```sh
./ariel_hello --no-kms --dump-ib
```

Uses the render node, which needs no DRM master. Validates allocation, VA, PM4,
submission, fence and readback. **Do not continue if this test fails.**

### Test 2: KMS only (no graphical session)

```sh
sudo systemctl isolate multi-user.target     # stops gamescope/SDDM
sudo ./ariel_hello --cpu-only                # red screen for 5 s
```

### Test 3: full

```sh
sudo ./ariel_hello                           # red for 2 s, then green for 5 s
sudo ./ariel_hello --color 0x2060ff --seconds 10
sudo systemctl isolate graphical.target      # back to normal
```

You can also run from the local TTY (Ctrl+Alt+F3 after the `isolate`). SSH is
better because the text does not compete with the test for the screen.

Exit codes: `0` ok · `1` setup error · `2` fence did not signal (hang) ·
`3` readback mismatch · `4` scanout check failed (KMS shows a framebuffer other than ours).

The scanout check asks KMS (`drmModeGetCrtc`) which framebuffer the CRTC is
showing, right after the modeset and again at the end of the hold. It is an
objective display check that does not depend on someone watching the monitor.

### Expected output (format, not real values)

```
[dev] /dev/dri/card1
[gpu] active_CUs=24  SEs=...  SH/SE=...
[gfx] ip v10.1 rings=0x1 ... -> pad=8 dw
[kms] connector id=.. mode=1920x1080@60
[mem] fb 1920x1080 pitch=7680 size=8294400 VA=0x...
[pm4] IB: 64 dwords (8 DMA_DATA packets ...)
[time] submit (ioctl) = ... ms   submit->fence = ... ms
[ok] readback: 2073600 dwords = 0x0000ff00
```

The full output of tests 1 and 3 confirms the CU count, the GFX IP version,
the video mode and the first latency number.

---

## Debugging guide

### Commands that help with any failure

```sh
sudo dmesg -w                                   # keep running in a second SSH session
echo 0x1e | sudo tee /sys/module/drm/parameters/debug   # verbose KMS log (turn off: echo 0)
journalctl -k -b -1                             # kernel log from the previous boot (after a freeze)
```

### By symptom

| Symptom | Likely cause | What to do |
|---|---|---|
| `no amdgpu node found` | permissions or a different node | `ls -l /dev/dri`; run with `sudo` or join the `render` group; use `--device` |
| `AddFB2` fails with `EINVAL` | pitch, format or modifier | enable `drm.debug=0x1e` and look for `pitch` in `dmesg` |
| `SetCrtc` fails with `EACCES`/`EPERM` | another process is DRM master | `systemctl isolate multi-user.target`; `sudo fuser -v /dev/dri/card*` |
| **black** screen in test 2 | connector or mode | `modetest -M amdgpu -c`; try `modetest -M amdgpu -s <conn>:<mode>` |
| `cs_submit` = `-EINVAL` | malformed IB or BO missing from the list | `dmesg` shows the reason; run with `--dump-ib` and check every header |
| `cs_submit` = `-ECANCELED` | context lost in an earlier reset | restart the program; if it persists, reboot |
| **exit 2**: fence never signals | the GPU hung on the IB | see below |
| `dmesg`: `page fault` / `VM fault` on `gfxhub` | DMA wrote outside the BO | compare the fault address with the fb `VA=`; `DST_ADDR` is wrong |
| **exit 3**: readback mismatch | packet ignored or wrong field | see the packet number in the error; if errors start at an exact multiple of 1 MiB, suspect `BYTE_COUNT` |
| readback OK, screen **red** | data stuck in L2 or a display cache | a coherency sign; next step is an explicit `RELEASE_MEM`/`ACQUIRE_MEM` |
| SSH dies too | whole-system freeze | reboot and run `journalctl -k -b -1` |

### If the GPU hangs (exit 2)

1. **Do not rerun right away.** Read `dmesg` and look for
   `ring gfx_0.0.0 timeout`, `GPU reset begin`, `GPU reset succeeded`.
2. The kernel usually recovers by itself after `amdgpu.lockup_timeout`.
   To force recovery:
   ```sh
   sudo cat /sys/kernel/debug/dri/<N>/amdgpu_gpu_recover
   ```
   `<N>` is the directory under `/sys/kernel/debug/dri/` whose `name` is amdgpu.
3. **State dump:** recent kernels record an amdgpu devcoredump.
   ```sh
   ls /sys/class/devcoredump/ && sudo cat /sys/class/devcoredump/devcd*/data > hang.txt
   ```
4. **umr** (`sudo dnf install umr` in the distrobox, or from source) reads CP
   rings and registers. Options change between versions, so check `umr --help`
   for reading a ring (`gfx_0.0.0`) and waves.
5. Compare the ring read pointer or IB contents with `--dump-ib`. That tells
   you which packet the CP stopped at.

A hang here does not damage the board. Worst case, you reboot.

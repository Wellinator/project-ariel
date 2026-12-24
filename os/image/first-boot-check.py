#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Judge an ArielOS boot log: ARIEL/boot.log from the ESP, or /run/ariel/init.log + dmesg.

    first-boot-check.py --target board|qemu LOG

LOG is what the init writes to ARIEL/boot.log (PID 1, os/init/init.c, and its bring-up script
os/br2-external/board/arielos/rootfs-overlay/usr/lib/arielos/bringup, step 6): its own lines, then "---- kernel log ----" and dmesg. The file is written during the
init's "bootlog" step, so it holds the steps up to "ssh"; "bootlog" and "ready" are judged only
when present (an init.log read over SSH has them).

Judged, both targets:
  1  every init step up to "ssh" is "ok", no step "FAIL" (and "bootlog", "ready" if present)
     ("wgp" since sdk/PROPOSAL-cu-map-boot.md amendment 1: amdgpu loaded by the bring-up;
     "picture" since 2026-12-14: the boot picture before it; "wgpcheck" since 2026-12-15: the WGP
     map's check at the end of the bring-up, sdk/PROPOSAL-cu-map-boot.md "Step 3 as built" point 4)
  2  the kernel is the image's (ARIEL-REPORT: kernel <version> = /etc/arielos-version's kernel,
     given by --kernel, default 6.18.62)
  3  no firmware missing except the allowed names (ALLOWED_FW): the firmware loader's "Direct
     firmware load for X failed" (drivers/base/firmware_loader/main.c), and r8169's "Unable to
     load firmware X (rc)" (r8169_firmware.c: it asks with firmware_request_nowarn(), so the
     loader's own line never appears; the first three board boots showed only r8169's)
  4  no "Oops:", "BUG: " or "Kernel panic - not syncing" in the kernel log
  8  overdrive off: ARIEL-REPORT: ppfeaturemask = the kernel's default 0xfff7bfff (amdgpu_drv.c,
     amdgpu_pp_feature_mask) and no amdgpu "Overdrive is enabled" line (amdgpu_init() prints it,
     with or without a GPU, when bit 0x4000 is set); the clock stage needs no bit on this chip
     (sdk/PROPOSAL-gpu-clock.md, amendment 1)
  9  the GPU clock step (init 3b): "gpuclock ok" on the board; "gpuclock skipped: no amdgpu" on
     QEMU (no AMD device there)
 11  the hardware watchdog armed by PID 1 (init 3a, sdk/PROPOSAL-watchdog.md): "watchdog ok" with
     the board's driver identity "SP5100 TCO timer" (sp5100_tco.c) or QEMU's "i6300ESB timer"
     (i6300esb.c), nowayout 1; a "watchdog test" line (the ESP hook) fails it: an ordinary boot
     must not carry the hook
 12  the sound output step (init 3c, os/init/sound-out.c): "sound ok on: ... card0 IEC958 Playback
     Switch 0..." on the board (the monitor's digital output on); "sound skipped: no sound card"
     on QEMU (no sound device there)
 13  the boot picture (bring-up step 1p, os/init/boot-picture.c): "picture ok <w>x<h>
     simpledrmdrmfb 32 bpp, ..., /dev/tty1 in KD_GRAPHICS" (the firmware's GOP buffer through
     simpledrm's fbdev, drm_fb_helper.c:1709 names it); on the board also the console given back
     once amdgpu has the screen, "ARIEL-REPORT: picture ok /dev/tty1 in KD_TEXT" (QEMU keeps the
     picture: no amdgpu device, judged on the screen by qemu-test.sh judgement 21)
Judged on the board only (QEMU has no amdgpu device):
  5  "Initialized amdgpu ... on minor N" in the kernel log (drivers/gpu/drm/drm_drv.c)
  6  ARIEL-REPORT: dri lists an amdgpu card, "/dev/dri/cardN (amdgpu)"
  7  ARIEL-REPORT: vram_total = the board's carve-out, 512 MiB since 2026-11-25 (bc250memcfg UMA_SIZE 512,
     sdk/PROPOSAL-direct-memory-pool.md S4 test T4; 6144 before, docs/BOARD-FACTS/sound-titles-image.md:
     "VRAM 6144M" on Bazzite; the BIOS UMA setting, so a changed carve-out changes this number)
Reported, not judged: "WARNING: CPU:" lines, the amdgpu display warnings Bazzite's 7.2.11 shows
(7 x "Failed to clear hpd(rx)", 2 x "Fence fallback timer expired on ring sdma0", step 5 survey),
the network interface and its driver line.

Exit 0 when every judgement passes, 1 otherwise, 2 on a usage error.
"""
import re
import sys

STEPS = ["mounts", "powerbutton", "picture", "disk", "grow", "data", "wgp", "usb", "report", "wgpcheck",
         "network", "ssh"]
LATE_STEPS = ["bootlog", "ready"]      # after boot.log is written: judged only if present
# regulatory.db: the wireless regulatory database, asked for by cfg80211 of x86_64_defconfig
# (seen in QEMU, step 4); not an amdgpu blob and not used (no Wi-Fi on the board).
ALLOWED_FW = {"regulatory.db"}
BOARD_VRAM = 512 * 1024 * 1024
BOARD_PCM = "/dev/snd/pcmC0D3p"
# The switch of the monitor's output (Bazzite's "HDMI 0", pcmC0D3p): index 0 of card 0 on the
# board, 2026-11-24 (os/init/sound-out.c).
BOARD_SWITCH = "IEC958 Playback Switch"
WATCHDOG_ID = {"board": "SP5100 TCO timer", "qemu": "i6300ESB timer"}


def main(argv):
    target, kernel, path = None, "6.18.62", None
    args = list(argv)
    while args:
        a = args.pop(0)
        if a == "--target" and args:
            target = args.pop(0)
        elif a == "--kernel" and args:
            kernel = args.pop(0)
        elif path is None and not a.startswith("--"):
            path = a
        else:
            path = None
            break
    if target not in ("board", "qemu") or path is None:
        print(__doc__.split("\n\n")[1].strip(), file=sys.stderr)
        return 2
    text = open(path, "rb").read().decode("utf-8", "replace").replace("\r", "")
    own, _, klog = text.partition("---- kernel log ----")
    fails = 0

    def judge(ok, what):
        nonlocal fails
        print(("PASS " if ok else "FAIL ") + what)
        if not ok:
            fails += 1

    # 1. The init's steps.
    marks = dict(re.findall(r"^ARIEL-INIT: (\S+) (ok|FAIL)\b", own, re.M))
    bad = [m.group(0) for m in re.finditer(r"^ARIEL-INIT: \S+ FAIL.*$", own, re.M)]
    missing = [s for s in STEPS if marks.get(s) != "ok"]
    late = [s for s in LATE_STEPS if s in marks]
    judge(not missing and not bad and all(marks[s] == "ok" for s in late),
          "init steps ok: %s%s" % (" ".join(s for s in STEPS + late if marks.get(s) == "ok"),
                                  "".join("; missing " + s for s in missing)
                                  + "".join("; " + b for b in bad)))

    # 2. The kernel.
    m = re.search(r"^ARIEL-REPORT: kernel (\S+)", own, re.M)
    judge(m is not None and m.group(1) == kernel,
          "kernel %s (expected %s)" % (m.group(1) if m else "not reported", kernel))

    # 3. Firmware the kernel asked for and did not find (the report repeats dmesg's lines).
    asked = set(re.findall(r"Direct firmware load for (\S+) failed", klog or own))
    asked |= set(re.findall(r"Unable to load firmware (\S+) \(-?\d+\)", klog or own))
    judge(not (asked - ALLOWED_FW),
          "no firmware missing%s%s" % (
              "".join("; MISSING " + n for n in sorted(asked - ALLOWED_FW)),
              "".join("; allowed " + n for n in sorted(asked & ALLOWED_FW))))

    # 4. Kernel faults.
    faults = re.findall(r"^.*(?:Oops: |BUG: |Kernel panic - not syncing).*$", klog, re.M)
    judge(klog != "" and not faults,
          "no Oops / BUG / panic in the kernel log" if klog else "no kernel log in the file")
    for f in faults[:5]:
        print("     " + f.strip())

    # 8. Overdrive off: the kernel's default mask, no taint line.
    m = re.search(r"^ARIEL-REPORT: ppfeaturemask (\S+)", own, re.M)
    mask = m.group(1) if m else "not reported"
    od = "Overdrive is enabled" in (klog or own)
    judge(mask == "0xfff7bfff" and not od,
          "amdgpu ppfeaturemask %s (default 0xfff7bfff)%s" % (
              mask, "; 'Overdrive is enabled' line present" if od else ", no 'Overdrive is enabled' line"))

    # 9. The GPU clock step.
    m = re.search(r"^ARIEL-INIT: gpuclock (.*?)(?: \[t=[0-9.]+s\])?$", own, re.M)
    got = m.group(1) if m else "no gpuclock step"
    if target == "board":
        judge(got.startswith("ok "), "gpu clock: " + got)
    else:
        judge(got == "skipped: no amdgpu", "gpu clock: " + got)

    # 12. The sound output step.
    m = re.search(r"^ARIEL-INIT: sound (.*?)(?: \[t=[0-9.]+s\])?$", own, re.M)
    got = m.group(1) if m else "no sound step"
    if target == "board":
        judge(re.match(r"ok on:.* card0 %s 0\b" % BOARD_SWITCH, got) is not None,
              "sound output: %s (expected ok, card0 %s 0 on)" % (got, BOARD_SWITCH))
    else:
        judge(got.startswith("skipped: no sound card"), "sound output: " + got)

    # 11. The hardware watchdog.
    m = re.search(r"^ARIEL-INIT: watchdog (.*?)(?: \[t=[0-9.]+s\])?$", own, re.M)
    got = m.group(1) if m else "no watchdog step"
    hook = re.search(r"^ARIEL-INIT: watchdog test", own, re.M) is not None
    judge(got.startswith("ok %s, " % WATCHDOG_ID[target]) and ", nowayout 1," in got and not hook,
          "watchdog: %s (expected ok %s, nowayout 1)%s"
          % (got, WATCHDOG_ID[target], "; the ESP test hook is on" if hook else ""))

    # 13. The boot picture.
    m = re.search(r"^ARIEL-INIT: picture (.*?)(?: \[t=[0-9.]+s\])?$", own, re.M)
    got = m.group(1) if m else "no picture step"
    drew = re.match(r"ok \d+x\d+ simpledrmdrmfb 32 bpp, .*, /dev/tty1 in KD_GRAPHICS$", got) is not None
    back = re.search(r"^ARIEL-REPORT: picture ok /dev/tty1 in KD_TEXT$", own, re.M) is not None
    if target == "board":
        judge(drew and back, "boot picture: %s; %s" % (
            got, "the console given back (KD_TEXT)" if back else "the console NOT given back (no KD_TEXT line)"))
    else:
        judge(drew and not back, "boot picture: %s%s" % (got, "; given back with no amdgpu" if back else ""))

    if target == "board":
        # 5. amdgpu registered its DRM device.
        m = re.search(r"Initialized amdgpu (\S+) for (\S+) on minor (\d+)", klog)
        judge(m is not None, "amdgpu initialized: %s" % (
            "%s for %s, minor %s" % m.groups() if m else "no 'Initialized amdgpu' line"))
        # 6. The device node.
        m = re.search(r"^ARIEL-REPORT: dri (.*)$", own, re.M)
        dri = m.group(1).strip() if m else "not reported"
        # an amdgpu card (since 2026-12-14 the report names each card's driver: simpledrm's card
        # can be listed too, and alone it is not the GPU)
        judge(re.search(r"/dev/dri/card\d+ \(amdgpu\)", dri) is not None, "dri: " + dri)
        # 7. The carve-out.
        m = re.search(r"^ARIEL-REPORT: vram_total (\d+)", own, re.M)
        judge(m is not None and int(m.group(1)) == BOARD_VRAM, "vram_total %s (expected %d = 512 MiB)"
              % (m.group(1) if m else "not reported", BOARD_VRAM))
        # 10. Sound through the screen.
        m = re.search(r"^ARIEL-REPORT: snd (.*)$", own, re.M)
        snd = m.group(1).strip() if m else "not reported"
        noprobe = "Cannot probe codecs" in klog
        judge(BOARD_PCM in snd.split() and not noprobe, "snd: %s (expected %s)%s"
              % (snd, BOARD_PCM, "; 'Cannot probe codecs' in the kernel log" if noprobe else ""))

    # Reported.
    for name, pat in (("kernel WARNING", r"WARNING: CPU:"),
                      ("Failed to clear hpd(rx) (Bazzite 7.2.11: 7)", r"Failed to clear hpd\(rx\)"),
                      ("Fence fallback timer expired (Bazzite 7.2.11: 2)",
                       r"Fence fallback timer expired")):
        print("INFO %s: %d" % (name, len(re.findall(pat, klog))))
    m = re.search(r"^ARIEL-INIT: network \S+ (.*)$", own, re.M)
    if target == "qemu":
        m = re.search(r"^ARIEL-REPORT: snd (.*)$", own, re.M)
        print("INFO snd: %s" % (m.group(1).strip() if m else "not reported"))
    print("INFO network: %s" % (m.group(1) if m else "not reported"))
    for l in re.findall(r"^.*\br8169\b.*$", klog, re.M)[:3]:
        print("INFO " + l.strip())

    print("first-boot-check (%s): %d failure(s)" % (target, fails))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))

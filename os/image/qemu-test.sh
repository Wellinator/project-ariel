#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# The offline boot test of an ArielOS image: QEMU + OVMF in the builder container
# (sdk/PROPOSAL-system-image.md, point 10). Run by `os/build.sh test`, never by hand on a disk.
#
#   qemu-test.sh IMAGE KERNEL_VERSION
#
# Works on copies in /build/_qtest (the build volume); IMAGE is never written. The copy gets a
# test key in its ESP's ARIEL/authorized_keys (mtools, a file write inside a file) and 1 GiB more
# at its end, then boots from a USB disk on QEMU's xHCI (the board boots from a USB disk), with
# user networking and SSH forwarded to 127.0.0.1:2222 inside this container. QEMU proves no GPU.
#
# Judged: 1) every ARIEL-INIT step ok on the serial line within the timeout; 2) the first boot
# made the live layout (sdk/PROPOSAL-ssd-install.md point 1, usr/lib/arielos/live-layout): the data
# partition grown to 1/16 of the disk (at least 256 MiB, at most 4 GiB; the copy has 4 GiB more, so
# the 1/16 branch is taken) and its ext4 with it, ARIEL-GAMES after it to the disk's end (basic data
# type, its name, exFAT), mounted at /mnt/usb7 read only; 3) SSH with the test key runs
# `cat /proc/version` = KERNEL_VERSION; 4) a second boot does not grow again, the host key kept;
# 5) the ESP's ARIEL/boot.log passes first-boot-check.py --target qemu, and holds the saves after
# the data, network and ssh stages (control: one removed); 6) the udhcpc hook's ARIEL-LEASE line;
# 7) the GPU clock stage skipped ("no amdgpu") and no amdgpu "Overdrive is enabled" line (the
# kernel's default mask, sdk/PROPOSAL-gpu-clock.md amendment 1; control: the line added to the
# boot log fails first-boot-check; the stage's writes are judged by the selftest, check 13);
# 8) the hardware watchdog (sdk/PROPOSAL-watchdog.md): QEMU's i6300esb, its action "debug" (QEMU
# prints "watchdog: timer fired" and the guest goes on), armed by PID 1 with nowayout; a second boot
# kept 100 s past "ready" must not fire it (PID 1 feeds), and a third boot with the ESP's test hook
# ARIEL/watchdog-test must fire it within 120 s of "feeding stopped" (i6300esb's heartbeat
# 30 s; seen firing 30 s after, 2026-11-13). The board's TCO is judged on the board, not here.
# 9) the wall clock (sdk/PROPOSAL-image-libraries.md: TLS checks certificate dates): `date -u +%s`
# over SSH within 120 s of the container's clock, QEMU's CMOS RTC being the host's UTC (-rtc
# base=utc); x86 reads the CMOS clock at boot (read_persistent_clock64 -> mach_get_cmos_time,
# arch/x86/kernel/rtc.c:109, x86_init.c:149, 6.18.62), no RTC_HCTOSYS needed. The 120 s cover the
# RTC's 1 s resolution, the SSH round trip and TCG's pace; the measured difference is printed.
# Control: a fourth boot with the RTC at 1970-01-01 must fail the same judgement.
# 10) the library (TODO "Image 0.4", step 2): an SSH session has ARIEL_ROOT=/, /user/app and
# /data/homebrew are writable, a fake title folder in /user/app is listed by the launcher;
# control: without ARIEL_ROOT the launcher reads /root/ariel-lab/root/user/app, 0 titles.
# 11) USB drives (sdk/PROPOSAL-usb-sftp.md 2A, 3A): at boot the system disk is skipped; FAT32 (in
# an MBR partition), exFAT and NTFS drives hot-added through QEMU's monitor are mounted at
# /mnt/usb0..2 ro,nosuid,nodev, a write refused, and the launcher registers and lists their
# titles; hot-removed, each is detached, its folder gone, the registrations dropped; the drive
# images byte for byte unchanged. Before the hot-removal the exFAT drive is pulled and plugged
# back by software (its USB device's authorized 0 / 1, found from its mount, never the system
# disk's port): detached and its title dropped, then mounted and listed again.
# Controls: an ext4 drive is not mounted; authorized=1 on an authorized drive removes nothing;
# virtio disks never reach usb-mount; the preparation boot's read-write mounts change the images (the hash sees a write).
# 12) SFTP (sdk/PROPOSAL-usb-sftp.md 4A): sftp -b with the test key and scp (its SFTP mode) put a
# file in /user/app through dropbear's sftp-server. Control: the other key is refused.
# 13) the launcher supervised by PID 1 (sdk/PROPOSAL-boot-to-launcher.md 3A, 4A, 5A, 6): boot 1's
# real launcher (no GPU here) exits 1 three times and PID 1 gives up (the marker, SSH still on, its
# log in /run/ariel and on the ESP); boot 2 with ARIEL/launcher-test runs the stand-in: killed with
# SIGKILL it is started again within 2 s, killed twice it is not given up on (the control of the
# 3-in-60-s rule), and poweroff stops it with SIGTERM before the unmount (its "TERM" line in
# ARIEL/launcher.log); every poweroff unmounts cleanly ("unmount ok"). Control: the oldrtc boot with
# ARIEL/no-launcher starts nothing (the skipped marker, no start, no launcher log).
# 14) the power button (sdk/PROPOSAL-boot-to-launcher.md 5A): PID 1 opens the ACPI "Power Button"
# input device(s) with KEY_POWER ("powerbutton ok", a judged step); boot 1 ends by QEMU's monitor
# command system_powerdown (an ACPI power button event): the press marker before the power-off
# line, the clean shutdown, QEMU exits. Control: the same guest left 10 s first with no press
# stays up. Boot 2 still powers off over SSH (busybox poweroff), the other path.
# 15) the default login (etc/arielos-login, user ariel, a public password): with a key on the ESP
# (boot 1) the name answers to the key as uid 0 and the password is refused; a copy with no key
# (boot "nokey") has the ssh step ok naming the login, the password on the screen's line, and the
# password logs in as uid 0. Controls there: a wrong password, and root with that password.
# 16) the board's NVMe SSD (sdk/PROPOSAL-nvme-games.md step 1): an emulated NVMe disk carrying
# ARIELBOOT, ARIEL-DATA and a stand-in for Bazzite's partition beside a first boot; the system takes
# its own USB disk, ARIEL-REPORT names nvme0n1, nothing from /dev/nvme* is mounted, usb-mount
# refuses it, the NVMe image byte for byte unchanged. Control: ARIELBOOT only on the NVMe, the
# disk step fails naming it as refused, nothing mounted, the image unchanged (details at the step).
# Step 3 (the same judgement): the third partition a btrfs volume shaped like Bazzite's (root,
# home, var, compress=zstd:1, written in a preparation boot); its home/ariel shown read only at
# /mnt/ext1 (ro,rescue=nologreplay), a write refused, the NVMe's sectors written 0; boots with no
# ariel folder, two NVMe volumes with home, and the volume on a USB disk show nothing.
# 17) a title copied onto the SSD (sdk/PROPOSAL-nvme-games.md step 3b): ariel_copy's target ext1
# through usr/lib/arielos/ext1-write on copies of 16's stand-ins: the copy lands owned by uid 1000,
# byte for byte, nothing else in the volume changed, features unchanged, read only again after;
# the kernel refuses a remount and a second read-write mount. Controls: a volume with a log to
# replay refused (and step 3 mounts it writing nothing, while without nologreplay it writes), a
# write outside ariel/ not reachable, the guest killed mid-copy leaves only .copy-* (swept), a
# planted feature change fails loudly; volumes a read-write mount would change (no free space
# tree, no zstd, quotas, a btrfs.compression=lzo property on home/ariel; planted: two devices,
# the tree not valid, BIG_METADATA or zstd missing, cache_generation not 0, uuid_tree_generation
# not equal to generation, a paused balance, a replace target) refused before any read-write
# mount; no extended attribute on the copy; the same kill with commit=600 and a file of the
# staging folder fsync'ed in the guest leaves no log with notreelog and a log without it (details
# at the judgement).
# 18) a USB drive written for a copy (sdk/PROPOSAL-usb-sftp.md, Amendment 1): ariel_copy through
# usr/lib/arielos/usb-write on copies of 11's drives: a title moved out to the FAT32 and to the
# exFAT drive and copied back, the files equal, each drive ro again, the record gone and the
# dirty mark clear (in the guest, and on the images after the boot); a 4 GiB file refused for
# FAT32 with no usb-write call; NTFS refused by begin, still ro; a drive pulled mid-copy (authorized
# 0) ends the copy source-gone or io, no rw mount, the record gone. Controls: end with no copy
# open refused; a second begin while the owner lives refused; a killed ariel_copy's copy taken
# over by the next sweep; a device mounted by hand at /mnt/usb5 refused; a FAT32 drive marked
# dirty refused by begin, its image unchanged (details at the judgement).
# 19) the speech engine (sdk/PROPOSAL-text-to-speech.md 1A, package ariel-espeak-ng), in boot 1
# over SSH: `espeak-ng --voices` lists the runtime's 16 voices and `-q -v` takes each; the runtime's
# command line (`--stdout --stdin -b 1 -a 100 -v`) gives for en-us, ja, ru and ko a WAV of PCM
# format 1, 1 channel, 16 bits, 22050 Hz with a data part not silent. Controls: a voice that does
# not exist is not listed, refused, and gives no WAV; the en-us WAV fails a 48000 Hz expectation.
# 20) amdgpu a module (sdk/PROPOSAL-cu-map-boot.md, amendment 1): the bring-up's step 2w loads it
# (judgement 7 reads its ppfeaturemask, so modprobe ran with no AMD device); with no map file on a
# fresh data partition and no mask on the command line, /run/ariel/wgp-source says "fused", the
# map "fused", `modprobe amdgpu ariel_wgp_mask=` (the empty option) and exit 0, the reason "no
# map file", and the "wgp ok" marker says the same; "wgp" is one of judgement 1's steps.
# Control: the same judge on the guest's file with its first line made "not-applied" fails.
# The same step loads amdgpu with ariel_ps5_apertures=1 (sdk/PROPOSAL-ps5-apertures.md, patch
# 0007): /etc/modprobe.d/ariel-ps5-apertures.conf holds the options line, the sysfs parameter
# reads 1 and the wgp marker says "ps5 apertures on". Controls, each must fail: the parameter
# read as 0, the options line with =0, the ps5-apertures-off file present, a marker saying "off".
# The map's check at the end of the bring-up (step 3d, "wgpcheck", one of judgement 1's steps;
# sdk/PROPOSAL-cu-map-boot.md "Step 3 as built" point 4) takes the fused path: `wgp-boot
# factory-record` finds no amdgpu device and records nothing, so the marker says so and
# /system_data/priv/arielos/wgp-health does not exist; the health test and its blob are in the
# image (check-image.py).
# 21) the boot picture (the bring-up's step 1p, os/init/boot-picture.c; "picture" is one of
# judgement 1's steps): boot 1's screen, read by QEMU's monitor (screendump) after the launcher's
# give-up, equals pixel for pixel `boot-picture expect` (the same composition, nothing drawn), and
# on its own holds deep-trench outside the lockup's box, the ink inside, the moon where boot.h puts
# it; the console was not given back (no amdgpu device). Controls: one moon pixel changed, a
# deep-trench screen, a white character cell at the top left: each fails the judge.
# 22) the booted partition (sdk/PROPOSAL-ssd-install.md, "Which disk is the system"; kernel patch
# 0006): boot 1's /proc/cmdline carries ariel.bootpart=<GUID>, partition 1's unique GUID in the
# image's GPT (os/image/part-guid.py), and the disk marker names that rule; the first boot gives
# the disk its own GUIDs (step 2b), so the ESP's PARTUUID read by the guest's blkid is then
# another; boot 2's command line carries the new one, equal to the guest's PARTUUID and to both
# GPT copies, and ARIEL-DATA's GUID is not the image's either.
# Control: the nokey copy's ESP gets another GUID (both arrays and CRCs rewritten) and its command
# line must carry that GUID, not boot 1's.
# 24) the live layout beyond boot 1 (sdk/PROPOSAL-ssd-install.md, step 2): a title written into
# boot 1's ARIEL-GAMES from outside the system (the nokey guest, its partition as a virtio disk: a
# PC's write) is registered from /mnt/usb7 and read in the usb boot, where a write to /mnt/usb7 is
# refused; the nokey copy (the image as written, no room) gets no ARIEL-GAMES ("none") and its
# marker; a first boot cut by ARIEL/layout-test-cut after the table (QEMU exits on the restart)
# leaves the table with partition 3 and no exFAT and no ARIEL/grown, and the next boot finishes it
# (exFAT, the marker, mounted); a disk grown by the system before 2026-12-16 (ARIEL-DATA to the
# end, ARIEL/grown) boots with its GPT (both copies) byte for byte unchanged and no ARIEL-GAMES;
# the cut copy with ARIEL/grown deleted (boot cut3) keeps its ARIEL-GAMES (the exFAT volume serial
# unchanged, "kept: already formatted").
# Control: the cut copy's GPT before and after its two boots differs (the judge sees a change).
# 25) two live disks of one image (sdk/PROPOSAL-ssd-install.md step 2b): a never-booted copy B is
# chosen by ariel.bootpart beside boot 1's disk A (A first on the bus), laid out with its own GUIDs,
# A byte for byte unchanged; control: the same disks with the kernel by -kernel (no
# ariel.bootpart) take the rule by presence and say so; two never-booted copies: one taken and
# laid out, the other unchanged (details at the judgement).
# 26) the error report saved on ARIEL-GAMES (sdk/PROPOSAL-error-reports.md step 3), in boot usbw
# after judgement 18: ariel_report --usb 7 --out-dir /mnt/usb7/ARIEL-REPORTS on a fake failed run
# (a launcher log with a [trap] line, a title folder, a stop dump with a .bin) opens its own
# usb-write window: the zip AR-201_ERPT00001_<UTC>.zip alone in ARIEL-REPORTS, /mnt/usb7 ro and
# clean after; on the host Python's zipfile reads it (testzip, the entries, no .bin, the title id,
# the guest's 10.0.2.15 in no entry); the launcher's scan lists no ARIEL-REPORTS; a second begin
# refused while a held ariel_report owns the window, a killed one's window taken over. Control:
# usb-write with the owner check of before (only ariel_copy alive) takes a living ariel_report's
# window over (details at the judgement).
# 27) a USB drive that does not answer (shell/docs/slow-drives.md): os/image/stuck-drive-test.sh, four
# boots of its own: a restart with /user busy keeps what was written there, with and without a stuck
# drive; ext1-write's end does not wait for one; disk images left mounted do not keep a file system busy.
# 28) the system's fonts and the titles' option files (sdk/PROPOSAL-font.md, Amendment 2): os/image/boot-fonts-test.sh,
# seven boots of its own: the CJK fonts written from the system's own file at the start, cut, with no room, on a drive
# that takes no write; every font opened as libSceFont does; the partition held by a title or another program.
# Controls, each must fail to boot: no disk; BOOTX64.EFI with its MZ zeroed; SSH with a key not
# in authorized_keys; and two of the boot-log checker (the board's GPU judgements, a missing
# amdgpu firmware).
set -uo pipefail
img="$1"
kver="$2"
work=/build/_qtest
# Measured 2026-11-10 under TCG (no KVM in Docker Desktop's VM): ready at about 20 s, so 120 s
# leaves six times that. ARIEL_QEMU_TIMEOUT overrides it.
timeout="${ARIEL_QEMU_TIMEOUT:-120}"
port=2222
# Debian bookworm's ovmf package (dpkg -L ovmf): the 4 MiB pair, no Secure Boot.
code=/usr/share/OVMF/OVMF_CODE_4M.fd
vars=/usr/share/OVMF/OVMF_VARS_4M.fd
steps="mounts powerbutton picture disk grow data wgp usb report wgpcheck network ssh bootlog ready"
bad=0
pass() { echo "PASS $*"; }
fail() { echo "FAIL $*"; bad=$((bad + 1)); }

# TCG with one host thread for all vCPUs. Multi-threaded TCG (QEMU 7.2's default here) panicked
# the kernel in 2 of 14 boots, 2026-11-10, both "Oops: int3" in sched_clock_cpu/sched_clock_tick
# right after "sched_clock: Marking stable", the moment the kernel rewrites that static key's
# code through a temporary int3; single-threaded TCG: 0 of 12. Observed, not root-caused: taken
# for TCG's cross-vCPU self-modifying code, since only the emulator mode changed. The board's
# own boot log is where the same kernel meets real hardware.
accel=tcg,thread=single
cpu=max
if [ -w /dev/kvm ]; then accel=kvm; cpu=host; fi

rm -rf "$work" && mkdir -p "$work" && cd "$work" || exit 2
ssh-keygen -q -t ed25519 -N '' -C ariel-test -f key
ssh-keygen -q -t ed25519 -N '' -C ariel-other -f other
ssh_opts=(-o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o BatchMode=yes
          -o ConnectTimeout=30 -o LogLevel=ERROR -p "$port")

qemu_pid=""
t0=0
extra=()   # more QEMU arguments for the next boot (the USB drives' preparation boot)
boot() {   # $1 name, $2 disk file or empty: QEMU in the background, the serial line in $1.serial,
           # its human monitor on the unix socket $1.mon (hmp)
    local name="$1" disk="$2"
    cp "$vars" "$name.vars"
    local args=(-machine q35 -accel "$accel" -cpu "$cpu" -m 4G -smp 4
                -display none -monitor "unix:$name.mon,server=on,wait=off" -no-reboot
                -drive "if=pflash,format=raw,unit=0,readonly=on,file=$code"
                -drive "if=pflash,format=raw,unit=1,file=$name.vars"
                -device qemu-xhci,id=xhci
                -nic "user,model=virtio-net-pci,hostfwd=tcp:127.0.0.1:$port-:22"
                -device i6300esb -action watchdog=debug
                -rtc "${rtc:-base=utc}"
                -serial "file:$name.serial")
    [ -n "$disk" ] && args+=(-drive "if=none,id=boot,format=raw,file=$disk"
                             -device usb-storage,bus=xhci.0,drive=boot)
    args+=("${extra[@]}")
    qemu-system-x86_64 "${args[@]}" > "$name.qemu" 2>&1 &
    qemu_pid=$!
    t0=$(date +%s)
}
serial() { { tr -d '\r' < "$1.serial"; } 2>/dev/null; }
hmp() {   # $1 name, $2 a command for QEMU's human monitor (its unix socket); its answer printed
    python3 -I - "$1.mon" "$2" <<'PY'
import socket, sys
s = socket.socket(socket.AF_UNIX)
s.connect(sys.argv[1])
s.settimeout(10)
def until_prompt():
    b = b""
    try:
        while not b.endswith(b"(qemu) "):
            c = s.recv(4096)
            if not c:
                break
            b += c
    except socket.timeout:
        pass
    return b.decode(errors="replace")
until_prompt()
s.sendall(sys.argv[2].encode() + b"\n")
print(until_prompt().replace("(qemu) ", "").strip())
PY
}
gssh() { ssh -i key "${ssh_opts[@]}" root@127.0.0.1 "$@"; }
# The image's default login (judgement 15), from the tree's own file: "<user> <password>".
read -r login_user login_pass < /work/os/br2-external/board/arielos/rootfs-overlay/etc/arielos-login
pssh() {   # $1 user, $2 password, then a command: ssh by password only (no key offered, one try),
           # the password given by an askpass program (OpenSSH 8.4+, SSH_ASKPASS_REQUIRE=force)
    local u="$1" p="$2"; shift 2
    printf '#!/bin/sh\necho "%s"\n' "$p" > askpass && chmod 0755 askpass
    SSH_ASKPASS="$PWD/askpass" SSH_ASKPASS_REQUIRE=force ssh -o StrictHostKeyChecking=no \
        -o UserKnownHostsFile=/dev/null -o ConnectTimeout=30 -o LogLevel=ERROR -p "$port" \
        -o PubkeyAuthentication=no -o PreferredAuthentications=password \
        -o NumberOfPasswordPrompts=1 "$u@127.0.0.1" "$@" < /dev/null
}
wait_for() {   # $1 name, $2 regex, $3 seconds: 0 seen, 1 timeout, 2 QEMU gone
    while [ $(( $(date +%s) - t0 )) -lt "$3" ]; do
        serial "$1" | grep -qE "$2" && return 0
        kill -0 "$qemu_pid" 2>/dev/null || return 2
        sleep 1
    done
    return 1
}
stop() {   # kill QEMU (after a judgement that needs no clean shutdown)
    kill "$qemu_pid" 2>/dev/null
    wait "$qemu_pid" 2>/dev/null
}
poweroff() {   # $1 name, $2 "button" or empty: busybox poweroff over SSH (USR2 to the init), or
               # QEMU's system_powerdown (the ACPI power button, judgement 14); QEMU must exit by itself
    local how="over SSH"
    if [ "${2:-}" = button ]; then
        how="by the power button (system_powerdown)"
        # Control: the same guest left 10 s with no press stays up, no power-off line.
        sleep 10
        if kill -0 "$qemu_pid" 2>/dev/null && ! serial "$1" | grep -q "ArielOS: poweroff\|powerbutton pressed"; then
            pass "control: $1 left 10 s with no press stays up (no power-off line)"
        else fail "control: $1 went down with no press: $(serial "$1" | grep 'ArielOS: poweroff\|powerbutton pressed' | tr '\n' ' ')"; fi
        hmp "$1" system_powerdown >/dev/null
    else
        ssh -i key "${ssh_opts[@]}" root@127.0.0.1 poweroff >/dev/null 2>&1
    fi
    local n=0
    while kill -0 "$qemu_pid" 2>/dev/null && [ "$n" -lt 60 ]; do sleep 1; n=$((n + 1)); done
    if kill -0 "$qemu_pid" 2>/dev/null; then
        fail "$1: poweroff $how, QEMU still running after 60 s"; stop
    elif serial "$1" | grep -q "ArielOS: poweroff"; then
        pass "$1: poweroff $how, the init unmounted and QEMU exited"
    else
        fail "$1: QEMU exited without the init's poweroff line"
    fi
    if [ "${2:-}" = button ]; then
        # The press is PID 1's: its marker (the device it read) comes before the power-off line.
        lp="$(serial "$1" | grep -n '^ARIEL-INIT: powerbutton pressed: KEY_POWER on /dev/input/event[0-9]*, power off ' | cut -d: -f1 | head -1)"
        lo="$(serial "$1" | grep -n '^ArielOS: poweroff' | cut -d: -f1 | head -1)"
        if [ -n "$lp" ] && [ -n "$lo" ] && [ "$lp" -lt "$lo" ]; then
            pass "$1: $(serial "$1" | grep -o '^ARIEL-INIT: powerbutton pressed: [^[]*' | cut -c13- | sed 's/ *$//'), before the power-off line"
        else fail "$1: the press: $(serial "$1" | grep '^ARIEL-INIT: powerbutton\|^ArielOS: poweroff' | tr '\n' ' ')"; fi
    fi
    if serial "$1" | grep -q "^ARIEL-INIT: unmount ok "; then
        pass "$1: the shutdown unmounted everything (ARIEL-INIT: unmount ok)"
    else fail "$1: the shutdown's unmount: '$(serial "$1" | grep '^ARIEL-INIT: unmount')'"; fi
    wait "$qemu_pid" 2>/dev/null
}
clock_off() {   # seconds between the guest's UTC clock (over SSH) and this container's; "?" unread
    local g
    g="$(ssh -i key "${ssh_opts[@]}" root@127.0.0.1 date -u +%s 2>/dev/null)"
    if [[ "$g" =~ ^[0-9]+$ ]]; then local d=$(( g - $(date -u +%s) )); echo "${d#-}"; else echo "?"; fi
}
# The launcher's give-up is QEMU's expected end (no GPU: the real launcher exits 1), judged on its
# own (judgement 13); every other FAIL marker counts.
gave_up="ARIEL-INIT: launcher FAIL gave up: 3 ends in 60 s"
fails() { serial "$1" | grep "ARIEL-INIT: .* FAIL" | grep -v "^$gave_up"; }
judge_markers() {   # $1 name: every step ok, none FAIL
    local s missing=""
    for s in $steps; do
        serial "$1" | grep -q "ARIEL-INIT: $s ok" || missing="$missing $s"
    done
    if [ -z "$missing" ] && [ -z "$(fails "$1")" ]; then
        pass "$1: all $(wc -w <<<"$steps") ARIEL-INIT steps ok ($steps)"
    else
        fail "$1: steps not ok:$missing"; fails "$1"
    fi
}
tof() { sed -n 's/.*\[t=\([0-9.]*\)s\]$/\1/p' | head -1; }   # the uptime of a marker line

echo "qemu-test: $accel, -cpu $cpu, timeout ${timeout} s"

# The init's interface choice (usr/lib/arielos/net-pick) on a fake /sys/class/net shaped like
# the board's second boot: eth0 (type 1, a device, no link yet), sit0 (type 776, no device,
# carrier 1), lo (type 772). Control: the 0.1/0.2 rule (the first non-lo with carrier 1) on the
# same tree takes sit0, so the tree reproduces the board's case.
pick=/work/os/br2-external/board/arielos/rootfs-overlay/usr/lib/arielos/net-pick
net=fake-net
mkdir -p "$net/lo" "$net/eth0" "$net/sit0" fake-pci
echo 772 > "$net/lo/type"; echo 1 > "$net/lo/carrier"
echo 1 > "$net/eth0/type"; echo 0 > "$net/eth0/carrier"; ln -s ../../fake-pci "$net/eth0/device"
echo 776 > "$net/sit0/type"; echo 1 > "$net/sit0/carrier"
old_rule() { local i; for i in "$1"/*; do [ "${i##*/}" = lo ] && continue
    [ "$(cat "$i/carrier")" = 1 ] && { echo "${i##*/}"; return; }; done; }
if [ "$(sh "$pick" up "$net")" = eth0 ] && [ -z "$(sh "$pick" carrier "$net")" ]; then
    echo 1 > "$net/eth0/carrier"
    if [ "$(sh "$pick" carrier "$net")" = eth0 ]; then
        pass "net-pick: eth0 only, and only once it has a link (sit0 and lo skipped)"
    else fail "net-pick with eth0's link up: '$(sh "$pick" carrier "$net")'"; fi
    echo 0 > "$net/eth0/carrier"
else fail "net-pick before eth0's link: up '$(sh "$pick" up "$net")', carrier '$(sh "$pick" carrier "$net")'"; fi
if [ "$(old_rule "$net")" = sit0 ]; then
    pass "control: the old rule takes sit0 on the same tree (the board's network FAIL)"
else fail "control: the old rule took '$(old_rule "$net")', the tree does not reproduce the board"; fi

# The test copy.
cp "$img" copy.img
mcopy -i copy.img@@1M key.pub ::ARIEL/authorized_keys || { fail "mcopy of the test key"; exit 1; }
before="$(python3 -I /work/os/image/disk-grown.py copy.img)"
truncate -s +4G copy.img

# The image's GUIDs, which boot 1 replaces (judgement 22): the ESP's and ARIEL-DATA's.
bp_host="$(python3 -I /work/os/image/part-guid.py get copy.img 1 2>&1)"
bp_data="$(python3 -I /work/os/image/part-guid.py get copy.img 2 2>&1)"

# Boot 1: judgements 1, 2 (its marker), 3 and the SSH control.
boot boot1 copy.img
if wait_for boot1 "ARIEL-INIT: ready" "$timeout"; then
    echo "boot1: ARIEL-INIT: ready at $(( $(date +%s) - t0 )) s"
    judge_markers boot1
    # Judgement 13, the real launcher: QEMU has no DRM device, so it exits 1 at once
    # (shell/launcher/launcher.c, ariel_device_open); 3 starts, 2 restarts, then PID 1 gives up.
    t0=$(date +%s); wait_for boot1 "^$gave_up" 120
    if serial boot1 | grep -q "^$gave_up (last: exit 1 after " &&
       [ "$(serial boot1 | grep -c '^ARIEL-INIT: launcher started pid [0-9]* (start [1-3])')" = 3 ] &&
       [ "$(serial boot1 | grep -c '^ARIEL-INIT: launcher ended: exit 1 after [0-9.]* s, started again in 1 s')" = 2 ] &&
       ! serial boot1 | grep -q "(start 4"; then
        pass "boot1: the real launcher (no GPU) exited 1 three times, then: $(serial boot1 | grep -o "^$gave_up.*" | cut -c13- | sed 's/ \[t=.*//')"
    else fail "boot1: the launcher's supervision: $(serial boot1 | grep '^ARIEL-INIT: launcher' | tr '\n' ' ')"; fi
    # the copy (the ESP mounted, written, synced, unmounted) follows the give-up marker: seen 0.2 s later, or after
    # "launcher log waits" when boot-fonts has the partition at that moment (seen 2026-12-28)
    t0=$(date +%s); wait_for boot1 "^ARIEL-INIT: launcher log (ok|FAIL)" 60
    if serial boot1 | grep -q "^ARIEL-INIT: launcher log ok ARIEL/launcher.log (give-up)"; then
        pass "boot1: the launcher's log copied to the ESP at the give-up"
    else fail "boot1: the give-up's log copy: '$(serial boot1 | grep '^ARIEL-INIT: launcher log')'"; fi
    # ariel-logd (sdk/PROPOSAL-launcher-log.md 2A) rotates by size, not per start: the three
    # starts' few lines are all in launcher.log, and there is no launcher.log.1 yet
    out="$(gssh 'grep "^ARIEL-LAUNCHER: start" /run/ariel/launcher.log; [ -e /run/ariel/launcher.log.1 ] && echo "log.1 left"; [ -e /run/ariel/launcher.pid ] && echo "pid file left"' 2>&1)"
    if grep -q "^ARIEL-LAUNCHER: start 1 \[t=" <<<"$out" && grep -q "^ARIEL-LAUNCHER: start 2 \[t=" <<<"$out" &&
       grep -q "^ARIEL-LAUNCHER: start 3 \[t=" <<<"$out" && ! grep -q "log.1 left" <<<"$out" &&
       ! grep -q "pid file left" <<<"$out"; then
        pass "boot1: after the give-up SSH is on; /run/ariel/launcher.log holds starts 1, 2 and 3 (no launcher.log.1), no pid file"
    else fail "boot1: the launcher's logs over SSH: $(tr '\n' ' ' <<<"$out")"; fi
    # The GPU clock stage has no AMD GPU here: it must say so and write nothing. No overdrive bit
    # on the command line: amdgpu's module init prints its line with or without a GPU when set.
    if serial boot1 | grep -q "ARIEL-INIT: gpuclock skipped: no amdgpu"; then
        pass "boot1: ARIEL-INIT: gpuclock skipped: no amdgpu"
    else fail "boot1: gpuclock: '$(serial boot1 | grep 'ARIEL-INIT: gpuclock')'"; fi
    # The sound output stage: QEMU has no sound device, so it must say so.
    if serial boot1 | grep -q "ARIEL-INIT: sound skipped: no sound card"; then
        pass "boot1: ARIEL-INIT: sound skipped: no sound card"
    else fail "boot1: sound: '$(serial boot1 | grep 'ARIEL-INIT: sound')'"; fi
    if serial boot1 | grep -q "ARIEL-INIT: watchdog ok i6300ESB timer, timeout 30 s, nowayout 1, "; then
        pass "boot1: $(serial boot1 | grep -o 'ARIEL-INIT: watchdog ok.*')"
    else fail "boot1: watchdog: '$(serial boot1 | grep 'ARIEL-INIT: watchdog')'"; fi
    if serial boot1 | grep -q "ARIEL-REPORT: ppfeaturemask 0xfff7bfff" &&
       ! serial boot1 | grep -q "Overdrive is enabled"; then
        pass "boot1: amdgpu ppfeaturemask 0xfff7bfff (the default), no 'Overdrive is enabled' line"
    else fail "boot1: mask '$(serial boot1 | grep -o 'ARIEL-REPORT: ppfeaturemask.*')', overdrive line: '$(serial boot1 | grep -o 'Overdrive is enabled.*')'"; fi
    # Judgement 20: amdgpu loaded by the bring-up (step 2w), the fused map recorded.
    wgp_judge() {   # stdin: /run/ariel/wgp-source; 0 when it is a fused boot with no map file
        local t; t="$(cat)"
        [ "$(sed -n 1p <<<"$t")" = fused ] && grep -qx "decided fused" <<<"$t" &&
        grep -qx "masks fused" <<<"$t" && grep -qx "modprobe amdgpu ariel_wgp_mask= exit 0" <<<"$t" &&
        grep -qx "reason no map file: the fused map" <<<"$t"
    }
    ws="$(gssh 'cat /run/ariel/wgp-source; [ -d /sys/module/amdgpu ] && echo "module amdgpu loaded"' 2>&1)"
    if wgp_judge <<<"$ws" && grep -qx "module amdgpu loaded" <<<"$ws" &&
       serial boot1 | grep -q "^ARIEL-INIT: wgp ok fused fused, modprobe amdgpu ariel_wgp_mask= exit 0; no map file"; then
        pass "boot1: amdgpu loaded by the bring-up, /run/ariel/wgp-source: $(head -1 <<<"$ws"), $(grep '^modprobe' <<<"$ws")"
    else fail "boot1: wgp: '$(tr '\n' ' ' <<<"$ws")', marker '$(serial boot1 | grep -o 'ARIEL-INIT: wgp.*')'"; fi
    if ! sed '1s/.*/not-applied/' <<<"$ws" | wgp_judge; then
        pass "control: wgp-source with not-applied fails judgement 20"
    else fail "control: wgp-source with not-applied passes judgement 20"; fi
    # amdgpu.ko out of RAM (the author, 2026-12-15; sdk/PROPOSAL-system-image.md point 4): after
    # ready the module is loaded, its file (modules.dep's path) is gone, a dependency (ttm.ko)
    # stays, and the wgp marker says so. Control: the same judge with the file still there fails.
    ko_judge() {   # stdin: the guest's report below; 0 when the file is gone and the module loaded
        local t; t="$(cat)"
        grep -qx "ko kernel/drivers/gpu/drm/amd/amdgpu/amdgpu.ko" <<<"$t" && grep -qx "ko-file absent" <<<"$t" &&
        grep -qx "module loaded" <<<"$t" && grep -qx "ttm present" <<<"$t"
    }
    kr="$(gssh 'm=/lib/modules/$(uname -r); k=$(sed -n "s|^\([^:]*/amdgpu\.ko\):.*|\1|p" $m/modules.dep)
        echo "ko $k"; if [ -e "$m/$k" ]; then echo "ko-file present"; else echo "ko-file absent"; fi
        [ -d /sys/module/amdgpu ] && echo "module loaded"
        [ -e $m/kernel/drivers/gpu/drm/ttm/ttm.ko ] && echo "ttm present"' 2>&1)"
    if ko_judge <<<"$kr" && serial boot1 | grep -q "^ARIEL-INIT: wgp ok .*; amdgpu.ko removed ([0-9]* bytes, the module stays loaded)"; then
        pass "boot1: amdgpu.ko removed after the load ($(serial boot1 | grep -o 'amdgpu.ko removed ([0-9]* bytes')), the module loaded, ttm.ko kept"
    else fail "boot1: amdgpu.ko: '$(tr '\n' ' ' <<<"$kr")', marker '$(serial boot1 | grep -o 'ARIEL-INIT: wgp .*')'"; fi
    if ! sed 's/^ko-file absent$/ko-file present/' <<<"$kr" | ko_judge; then
        pass "control: amdgpu.ko still in the initramfs fails the judgement"
    else fail "control: amdgpu.ko still in the initramfs passes the judgement"; fi
    # The PS5's flat apertures (sdk/PROPOSAL-ps5-apertures.md, option A; patch 0007): with no
    # ps5-apertures-off file on the fresh data partition, step 2w wrote the modprobe.d line and
    # amdgpu took ariel_ps5_apertures=1 (its parameter in sysfs), and the wgp marker says so.
    # Controls, each must fail: the parameter read as 0, the options line with =0, the
    # ps5-apertures-off file present, a marker saying the apertures are off.
    ap_judge() {   # stdin: the guest's report below; 0 when the line is there and amdgpu took 1
        local t; t="$(cat)"
        grep -qx "conf options amdgpu ariel_ps5_apertures=1" <<<"$t" && grep -qx "param 1" <<<"$t" &&
        grep -qx "off-file absent" <<<"$t"
    }
    ar="$(gssh 'echo "conf $(cat /etc/modprobe.d/ariel-ps5-apertures.conf 2>&1)"
        echo "param $(cat /sys/module/amdgpu/parameters/ariel_ps5_apertures 2>&1)"
        if [ -e /system_data/priv/arielos/ps5-apertures-off ]; then echo "off-file present"; else echo "off-file absent"; fi' 2>&1)"
    ap_marker="^ARIEL-INIT: wgp ok .*; ps5 apertures on, amdgpu.ariel_ps5_apertures=1"
    if ap_judge <<<"$ar" && serial boot1 | grep -q "$ap_marker"; then
        pass "boot1: amdgpu loaded with ariel_ps5_apertures=1 (modprobe.d line, sysfs parameter, wgp marker)"
    else fail "boot1: ps5 apertures: '$(tr '\n' ' ' <<<"$ar")', marker '$(serial boot1 | grep -o 'ARIEL-INIT: wgp .*')'"; fi
    if ! sed 's/^param 1$/param 0/' <<<"$ar" | ap_judge; then
        pass "control: ariel_ps5_apertures read as 0 fails the apertures judgement"
    else fail "control: ariel_ps5_apertures read as 0 passes the apertures judgement"; fi
    if ! sed 's/^conf options amdgpu ariel_ps5_apertures=1$/conf options amdgpu ariel_ps5_apertures=0/' <<<"$ar" | ap_judge; then
        pass "control: a modprobe.d line with ariel_ps5_apertures=0 fails the apertures judgement"
    else fail "control: a modprobe.d line with ariel_ps5_apertures=0 passes the apertures judgement"; fi
    if ! sed 's/^off-file absent$/off-file present/' <<<"$ar" | ap_judge; then
        pass "control: the ps5-apertures-off file present fails the apertures judgement"
    else fail "control: the ps5-apertures-off file present passes the apertures judgement"; fi
    if ! serial boot1 | sed 's/; ps5 apertures on, amdgpu.ariel_ps5_apertures=1/; ps5 apertures off, amdgpu.ariel_ps5_apertures=0/' |
         grep -q "$ap_marker"; then
        pass "control: a wgp marker saying the apertures are off fails the marker judgement"
    else fail "control: a wgp marker saying the apertures are off passes the marker judgement"; fi
    # The check at the end of the bring-up (step 3d) on the fused path with no device.
    wh="$(gssh '[ -e /system_data/priv/arielos/wgp-health ] && echo "wgp-health present" || echo "wgp-health absent"' 2>&1)"
    if serial boot1 | grep -q "^ARIEL-INIT: wgpcheck ok fused: factory-record: no amdgpu device, nothing recorded" &&
       [ "$wh" = "wgp-health absent" ]; then
        pass "boot1: $(serial boot1 | grep -o 'ARIEL-INIT: wgpcheck ok.*recorded'), $wh"
    else fail "boot1: wgpcheck: marker '$(serial boot1 | grep -o 'ARIEL-INIT: wgpcheck.*')', $wh"; fi
    # Control: a factory map recorded on the same boot (the board's line) fails the judge.
    if ! serial boot1 | sed 's/factory-record: no amdgpu device, nothing recorded/factory-record: 0x07,0x07,0x07,0x07 (24 CUs) after a fused boot/' |
         grep -q "^ARIEL-INIT: wgpcheck ok fused: factory-record: no amdgpu device, nothing recorded"; then
        pass "control: a factory map recorded with no device fails the wgpcheck judgement"
    else fail "control: a factory map recorded with no device passes the wgpcheck judgement"; fi
    # Judgement 21: the boot picture (bring-up step 1p, os/init/boot-picture.c) on QEMU's screen,
    # read by QEMU itself (the monitor's screendump of the VGA OVMF's GOP runs on), after the
    # launcher's three starts opened and closed simpledrm's card. Two parts: (a) the screen equals
    # pixel for pixel what boot-picture composes for that mode (`boot-picture expect`: the same
    # code, nothing drawn): the path fbdev -> simpledrm -> the GOP buffer, the format, the pitch,
    # the flush after the program's exit and no console text over it; (b) on its own, from the
    # screen alone and boot.h's numbers restated here: every pixel outside the lockup's box is
    # deep-trench rgb(2, 10, 16), the box holds the ink (#EAF7F5) on 5 % of its pixels or more, and
    # the moon's pixels (#5EE1C9, 50 or more) are centred within 1.5 px of where boot.h puts the
    # moon (58.75, 5.70 units). (b) guards against a picture wrong in the program and its
    # expectation alike.
    pic_judge() {   # $1 the screen (PPM), $2 the expected picture (PPM): one line; 0 when both parts hold
        python3 -I - "$1" "$2" <<'PY'
import math, sys
def ppm(path):
    d = open(path, "rb").read()
    tok, i = [], 0
    while len(tok) < 4:
        while d[i:i + 1].isspace():
            i += 1
        if d[i:i + 1] == b"#":
            while d[i:i + 1] not in (b"\n", b""):
                i += 1
            continue
        j = i
        while not d[j:j + 1].isspace():
            j += 1
        tok.append(d[i:j]); i = j
    assert tok[0] == b"P6" and tok[3] == b"255", tok
    w, h = int(tok[1]), int(tok[2])
    return w, h, d[i + 1:i + 1 + w * h * 3]
sw, sh, s = ppm(sys.argv[1])
ew, eh, e = ppm(sys.argv[2])
ok = True
if (sw, sh) != (ew, eh) or len(s) != len(e):
    diff = "size %dx%d, expected %dx%d" % (sw, sh, ew, eh); ok = False
else:
    n = sum(1 for k in range(0, len(s), 3) if s[k:k + 3] != e[k:k + 3])
    diff = "%d pixels differ from boot-picture's own" % n
    ok = n == 0
w, h = sw, sh
k = h / 1080.0
sc = 360 / 105.5 * k                       # boot.h: BOOT_BOX_H / BOOT_VB_H, at h / 1080
gw = int(1920 * h / 1080)                  # home.h grid_ox
ox = (w - gw) // 2 if w > gw else 0
l, t = 960 * k - 161.5 * sc / 2, 520 * k - 360 * k / 2
x0, y0 = math.floor(l) + ox, math.floor(t)
x1, y1 = math.ceil(l + 161.5 * sc) + ox, math.ceil(t + 105.5 * sc)
deep, ink, moon = b"\x02\x0a\x10", b"\xea\xf7\xf5", b"\x5e\xe1\xc9"
out = inks = 0
mx = my = mn = 0
for y in range(h):
    row = s[y * w * 3:(y + 1) * w * 3]
    for x in range(w):
        p = row[x * 3:x * 3 + 3]
        if not (x0 <= x < x1 and y0 <= y < y1):
            out += p != deep
        elif p == ink:
            inks += 1
        elif p == moon:
            mx += x + 0.5; my += y + 0.5; mn += 1
area = (x1 - x0) * (y1 - y0)
ex, ey = ox + l + (58.75 + 38.75) * sc, t + (5.70 + 24.75) * sc
dm = math.hypot(mx / mn - ex, my / mn - ey) if mn else float("inf")
st = out == 0 and inks >= 0.05 * area and mn >= 50 and dm <= 1.5
print("%dx%d: %s; %d pixels not deep-trench outside the box (%d,%d)-(%d,%d), ink %d of %d, moon %d at %.2f px from boot.h's"
      % (w, h, diff, out, x0, y0, x1, y1, inks, area, mn, dm))
sys.exit(0 if ok and st else 1)
PY
    }
    out=""
    hmp boot1 "screendump $work/boot1-screen.ppm" >/dev/null
    gssh '/usr/lib/arielos/boot-picture expect' > boot1-expect.ppm 2> boot1-expect.err
    if serial boot1 | grep -qE "^ARIEL-INIT: picture ok [0-9]+x[0-9]+ simpledrmdrmfb 32 bpp, .*, /dev/tty1 in KD_GRAPHICS" &&
       ! serial boot1 | grep -q "^ARIEL-REPORT: picture " && out="$(pic_judge boot1-screen.ppm boot1-expect.ppm 2>&1)"; then
        pass "boot1: the boot picture on QEMU's screen: $out; $(serial boot1 | grep -o '^ARIEL-INIT: picture ok [^[]*' | cut -c13- | sed 's/ *$//')"
    else fail "boot1: the boot picture: ${out:-no judge} $(cat boot1-expect.err 2>/dev/null); marker '$(serial boot1 | grep -o 'ARIEL-INIT: picture.*')', $(serial boot1 | grep '^ARIEL-REPORT: picture' | tr '\n' ' ')"; fi
    # Controls, each must fail the judge: (1) one pixel of the moon changed on the screen (part a);
    # (2) a screen of deep-trench only, judged against itself (part b sees the missing lockup); (3)
    # console text over the picture, a white 8 x 16 cell at the top left (fbcon's first character),
    # judged against itself (part b).
    python3 -I - boot1-screen.ppm boot1-expect.ppm <<'PY'
import sys
def split(path):
    d = open(path, "rb").read()
    head = d[:d.index(b"255\n") + 4]
    return head, bytearray(d[len(head):]), int(head.split()[1])
head, s, w = split(sys.argv[1])
_, e, _ = split(sys.argv[2])
moon = bytes((0x5e, 0xe1, 0xc9))
c1 = bytearray(s); k = next(i for i in range(0, len(s), 3) if s[i:i + 3] == moon); c1[k:k + 3] = bytes((2, 10, 16))
open("ctl1.ppm", "wb").write(head + c1)
c2 = bytearray(b"\x02\x0a\x10" * (len(s) // 3))
open("ctl2.ppm", "wb").write(head + c2)
c3 = bytearray(s)
for y in range(16):
    for x in range(8):
        c3[(y * w + x) * 3:(y * w + x) * 3 + 3] = b"\xff\xff\xff"
open("ctl3.ppm", "wb").write(head + c3)
PY
    for c in "1 ctl1.ppm boot1-expect.ppm one moon pixel changed" "2 ctl2.ppm ctl2.ppm deep-trench only" \
             "3 ctl3.ppm ctl3.ppm console text at the top left"; do
        set -- $c
        if ! pic_judge "$2" "$3" > ctl.out 2>&1; then
            pass "control $1: ${*:4} fails judgement 21 ($(cat ctl.out))"
        else fail "control $1: ${*:4} passes judgement 21 ($(cat ctl.out))"; fi
    done
    if serial boot1 | grep -qE "ARIEL-INIT: grow ok /dev/sd[a-z]2: [0-9]+ -> [0-9]+ sectors"; then
        pass "boot1: $(serial boot1 | grep -o 'ARIEL-INIT: grow ok.*')"
    else fail "boot1: the first boot did not grow"; fi
    out="$(ssh -i key "${ssh_opts[@]}" root@127.0.0.1 cat /proc/version 2>&1)"
    if grep -q "^Linux version $kver " <<<"$out"; then
        pass "ssh with the test key: $(cut -c1-40 <<<"$out")..."
    else fail "ssh with the test key: $out"; fi
    out="$(ssh -i other "${ssh_opts[@]}" root@127.0.0.1 cat /proc/version 2>&1)"; rc=$?
    if [ "$rc" -ne 0 ] && grep -q "Permission denied" <<<"$out"; then
        pass "control: ssh with a key not in authorized_keys is refused (rc $rc)"
    else fail "control: ssh with another key: rc $rc, $out"; fi
    # Judgement 22: the EFI stub's ariel.bootpart (kernel patch 0006) chose the system disk, and
    # the first boot gave the disk its own GUIDs (sdk/PROPOSAL-ssd-install.md step 2b,
    # usr/lib/arielos/live-layout ll_new_guids). The GUID on the guest's command line is the
    # image's ESP GUID as this container read the image's GPT before the boot (part-guid.py), the
    # disk marker names that rule, and the ESP's PARTUUID as the guest's util-linux blkid now
    # reads it is another (boot 2 checks that the firmware then gives the new one). Its control is
    # in the nokey boot below (another GUID in the image, that one on the command line).
    out="$(gssh 'tr " " "\n" < /proc/cmdline | sed -n "s/^ariel\.bootpart=//p"; blkid -c /dev/null -s PARTUUID -o value "$(cat /run/ariel/esp-dev)"' 2>&1 | tr '\n' ' ')"
    bp_new="$(cut -d' ' -f2 <<<"$out")"
    if [[ "$bp_host" =~ ^[0-9a-f-]{36}$ ]] && [ "$(cut -d' ' -f1 <<<"$out")" = "$bp_host" ] &&
       [[ "$bp_new" =~ ^[0-9a-f-]{36}$ ]] && [ "$bp_new" != "$bp_host" ] &&
       serial boot1 | grep -qx "ARIEL-SYSTEM-DISK: ariel.bootpart=$bp_host" &&
       serial boot1 | grep -q "^ARIEL-INIT: disk ok /dev/sda: /dev/sda1 /dev/sda2 (system disk: ariel.bootpart=$bp_host) "; then
        pass "boot1: ariel.bootpart=$bp_host (the image's ESP GUID) chose the disk (the marker says so); the ESP's PARTUUID is now $bp_new"
    else fail "boot1: ariel.bootpart and the ESP's PARTUUID (guest) '$out', the image's '$bp_host'; $(serial boot1 | grep '^ARIEL-SYSTEM-DISK\|^ARIEL-INIT: disk' | tr '\n' ' ')"; fi
    # Judgement 23: the installer's tools run in the guest (sdk/PROPOSAL-ssd-install.md, step 1).
    # Each formatter makes its file system on a sparse file in /tmp, the guest's blkid reads its
    # type and label back; wipefs -a leaves the ext4 file with no type. Control: a file never
    # formatted has no type either (blkid rc 2), so "no type" is what a missing format looks like.
    # mkfs.vfat's stderr is shown only when it fails: dosfstools always prints two "Cannot
    # initialize conversion from codepage 850" lines and "Using internal CP850 conversion table"
    # (the image has no glibc gconv modules; seen 2026-12-16), which do not change the result.
    out="$(gssh 'cd /tmp && for t in ext4 vfat exfat zero; do rm -f f.$t; dd if=/dev/zero of=f.$t bs=1M count=0 seek=260 2>/dev/null; done
        mke2fs -q -F -t ext4 -b 4096 -L T-EXT4 f.ext4 && { mkfs.vfat -F 32 -n T-VFAT f.vfat >/dev/null 2>f.err || { cat f.err; false; }; } && mkfs.exfat -L T-EXFAT f.exfat >/dev/null || echo mkfs-failed; rm -f f.err
        for t in ext4 vfat exfat; do echo "$(blkid -o value -s TYPE f.$t):$(blkid -o value -s LABEL f.$t)"; done
        wipefs -a f.ext4 >/dev/null; blkid -o value -s TYPE f.ext4; echo "wiped rc=$?"
        blkid -o value -s TYPE f.zero; echo "zero rc=$?"; rm -f f.ext4 f.vfat f.exfat f.zero' 2>&1 | tr '\n' ' ')"
    if [ "$out" = "ext4:T-EXT4 vfat:T-VFAT exfat:T-EXFAT wiped rc=2 zero rc=2 " ]; then
        pass "boot1: mke2fs, mkfs.vfat -F 32 and mkfs.exfat made their file systems (blkid: $out); wipefs -a erased ext4; control: an unformatted file has no type"
    else fail "boot1: the formatters in the guest: $out"; fi
    # Judgement 23, the image's tar (busybox) for the data backup: as root, a tree with a file
    # owned by 1000:1000 mode 0640, a setuid 4755 file, a 1777 folder, an empty folder, a symbolic
    # link, a hard link and a 120-character name comes back from tar -c / tar -x with the same
    # owners, modes, link targets, link counts and bytes (ls -lnR and md5sum of both trees, the
    # times left out). Control: the same comparison after a chmod in the copy must differ.
    out="$(gssh 'rm -rf /tmp/ta /tmp/tb /tmp/t.tar; mkdir -p /tmp/ta/d/empty /tmp/ta/sticky /tmp/tb && cd /tmp/ta &&
        echo one > d/f640 && chown 1000:1000 d/f640 && chmod 640 d/f640 && echo two > suid && chmod 4755 suid &&
        chmod 1777 sticky && ln -s d/f640 link && ln d/f640 hard && n=$(printf "%0120d" 0) && echo three > "d/$n" &&
        tar -cf /tmp/t.tar . && cd /tmp/tb && tar -xf /tmp/t.tar &&
        a=$(cd /tmp/ta && ls -lnR | sed "s/ [A-Z][a-z][a-z] .[0-9] [0-9:]\{4,5\} / /"; find . -type f | sort | xargs md5sum) &&
        b=$(cd /tmp/tb && ls -lnR | sed "s/ [A-Z][a-z][a-z] .[0-9] [0-9:]\{4,5\} / /"; find . -type f | sort | xargs md5sum) &&
        { [ "$a" = "$b" ] && echo same || echo differ; } && ls -ln /tmp/tb/d/f640 /tmp/tb/link | awk "{print \$1, \$3, \$4}" &&
        chmod 600 /tmp/tb/d/f640 && b=$(cd /tmp/tb && ls -lnR | sed "s/ [A-Z][a-z][a-z] .[0-9] [0-9:]\{4,5\} / /"; find . -type f | sort | xargs md5sum) &&
        { [ "$a" = "$b" ] && echo same || echo differ; }; rm -rf /tmp/ta /tmp/tb /tmp/t.tar' 2>&1 | tr '\n' ' ')"
    if [ "$out" = "same -rw-r----- 1000 1000 lrwxrwxrwx 0 0 differ " ]; then
        pass "boot1: busybox tar keeps owners, modes (setuid, sticky), symbolic and hard links and a 120-character name; control: a chmod in the copy is seen"
    else fail "boot1: busybox tar round trip: $out"; fi
    # Judgement 15, with a key on the ESP: the default login's name answers to the key (uid 0),
    # and its public password is refused (dropbear -s).
    out="$(ssh -i key "${ssh_opts[@]}" "$login_user@127.0.0.1" 'id -u; echo "$HOME"' 2>&1 | tr '\n' ' ')"
    if [ "$out" = "0 /root " ]; then
        pass "boot1: ssh $login_user@ with the test key: uid 0, home /root"
    else fail "boot1: ssh $login_user@ with the test key: $out"; fi
    out="$(pssh "$login_user" "$login_pass" id -u 2>&1)"; rc=$?
    if [ "$rc" -ne 0 ] && grep -q "Permission denied" <<<"$out" &&
       serial boot1 | grep -q "^ARIEL-INIT: ssh ok dropbear on 22, 1 key(s), password logins off "; then
        pass "control: with a key on the ESP the default password is refused (rc $rc, password logins off)"
    else fail "control: the default password with a key on the ESP: rc $rc, $out"; fi
    # Judgement 12: SFTP (sdk/PROPOSAL-usb-sftp.md 4A), dropbear's subsystem running
    # /usr/libexec/sftp-server. OpenSSH's sftp in batch mode puts a file in /user/app with the test
    # key; OpenSSH's scp (SFTP by default since 9.0, as Windows' scp) does the same. Control: the
    # other key is refused and its file never arrives.
    sftp_opts=(-o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o BatchMode=yes
               -o ConnectTimeout=30 -o LogLevel=ERROR -o Port="$port")
    echo "sftp probe $(date -u +%s)" > sftp-probe.txt
    printf 'put sftp-probe.txt /user/app/sftp-probe.txt\n' > sftp-ok.batch
    printf 'put sftp-probe.txt /user/app/sftp-other.txt\n' > sftp-other.batch
    sftp -b sftp-ok.batch -i key "${sftp_opts[@]}" root@127.0.0.1 >sftp-ok.out 2>&1; rc_ok=$?
    scp -i key "${sftp_opts[@]}" sftp-probe.txt root@127.0.0.1:/user/app/scp-probe.txt >scp.out 2>&1; rc_scp=$?
    sftp -b sftp-other.batch -i other "${sftp_opts[@]}" root@127.0.0.1 >sftp-other.out 2>&1; rc_other=$?
    out="$(gssh 'cat /user/app/sftp-probe.txt; echo "--"; cat /user/app/scp-probe.txt; echo "--";
        [ -e /user/app/sftp-other.txt ] && echo "other arrived"; rm -f /user/app/sftp-probe.txt /user/app/scp-probe.txt' 2>&1)"
    want="$(cat sftp-probe.txt)"
    if [ "$rc_ok" = 0 ] && [ "$(sed -n 1p <<<"$out")" = "$want" ]; then
        pass "boot1: sftp with the test key put a file in /user/app (dropbear's sftp-server)"
    else fail "boot1: sftp rc $rc_ok: $(tr '\n' ' ' < sftp-ok.out) / $(tr '\n' ' ' <<<"$out")"; fi
    if [ "$rc_scp" = 0 ] && [ "$(sed -n 3p <<<"$out")" = "$want" ]; then
        pass "boot1: scp in its SFTP mode (OpenSSH's default, as Windows') put a file in /user/app"
    else fail "boot1: scp rc $rc_scp: $(tr '\n' ' ' < scp.out)"; fi
    if [ "$rc_other" != 0 ] && grep -q "Permission denied" sftp-other.out && ! grep -q "other arrived" <<<"$out"; then
        pass "control: sftp with a key not in authorized_keys is refused (rc $rc_other), its file never arrives"
    else fail "control: sftp with another key: rc $rc_other, $(tr '\n' ' ' < sftp-other.out)"; fi
    # Judgement 10: the library on the image (TODO "Image 0.4", step 2). An SSH session has
    # ARIEL_ROOT=/; /user/app and /data/homebrew exist on the data partition; a fake title
    # folder in /user/app is listed by the launcher's default library. Control: the same run
    # without ARIEL_ROOT falls back to $HOME/ariel-lab/root and lists nothing from it.
    lib_run='mkdir -p /user/app/ARIEL0002/sce_sys && : > /user/app/ARIEL0002/eboot.bin &&
        echo "{\"titleId\":\"ARIEL0002\"}" > /user/app/ARIEL0002/sce_sys/param.json &&
        cd /system/ariel && '
    out="$(ssh -i key "${ssh_opts[@]}" root@127.0.0.1 'echo "root=$ARIEL_ROOT";
        for d in /user/app /data/homebrew; do [ -d "$d" ] && [ -w "$d" ] && echo "dir $d"; done' 2>&1)"
    if grep -qx "root=/" <<<"$out" && grep -qx "dir /user/app" <<<"$out" && grep -qx "dir /data/homebrew" <<<"$out"; then
        pass "boot1: an SSH session has ARIEL_ROOT=/, /user/app and /data/homebrew writable"
    else fail "boot1: the library's root and folders: $(tr '\n' ' ' <<<"$out")"; fi
    out="$(ssh -i key "${ssh_opts[@]}" root@127.0.0.1 "$lib_run"'./shell/ariel_launcher --dump /tmp/lib.ppm' 2>&1)"
    if grep -qE '^\[library\] 1 titles from /user/app, ' <<<"$out"; then
        pass "boot1: a fake title folder in /user/app is listed: $(grep -o '^\[library\] 1 titles from /user/app, [^;]*' <<<"$out")"
    else fail "boot1: the fake title in /user/app: $(grep '^\[library\]\|^\[error\]' <<<"$out" | tr '\n' ' ')"; fi
    out="$(ssh -i key "${ssh_opts[@]}" root@127.0.0.1 "$lib_run"'env -u ARIEL_ROOT ./shell/ariel_launcher --dump /tmp/lib.ppm' 2>&1)"
    if grep -qE '^\[library\] 0 titles from /root/ariel-lab/root/user/app, ' <<<"$out"; then
        pass "control: without ARIEL_ROOT the launcher reads /root/ariel-lab/root/user/app (0 titles)"
    else fail "control: the launcher without ARIEL_ROOT: $(grep '^\[library\]\|^\[error\]' <<<"$out" | tr '\n' ' ')"; fi
    ssh -i key "${ssh_opts[@]}" root@127.0.0.1 'rm -rf /user/app/ARIEL0002 /tmp/lib.ppm' >/dev/null 2>&1
    # Judgement 19: libSceTextToSpeech2's engine (sdk/PROPOSAL-text-to-speech.md, 1A and Amendment
    # 1; package ariel-espeak-ng). (a) `espeak-ng --voices` lists each of the runtime's 16 voices,
    # as a voice's language or one of its other languages ("en" is en-gb's "(en 2)", "fr" fr-fr's
    # "(fr 5)"), and `-q -v <voice>` takes each (its voice file and dictionary load); (b) the
    # runtime's command line, `espeak-ng --stdout --stdin -b 1 -a 100 -v <voice>`, gives for one voice
    # of each script (en-us, ja, ru, ko, each with text in its own script) a WAV whose header says
    # PCM format 1, 1 channel, 16 bits, 22050 Hz (src/espeak-ng.c:212-214, :240; speech.c:363 of
    # 1.52.0), and a data part with a sample not zero. The text ends with a newline: 1.52.0's --stdin
    # drops the last byte it reads (src/espeak-ng.c:765, fixed after the release). Controls: a voice
    # name that does not exist fails both, and the header check expecting 48000 Hz fails.
    tts_voices="ja en-us en fr es es-419 de it nl pt pt-br ru ko sv pl tr"
    wav_ok() {   # $1 WAV file, $2 the rate expected: prints the header's fields; 0 when they match
        python3 -I - "$1" "$2" <<'PY'
import struct, sys
d = open(sys.argv[1], "rb").read()
if len(d) < 44 or d[0:4] != b"RIFF" or d[8:12] != b"WAVE" or d[12:16] != b"fmt " or d[36:40] != b"data":
    print("not a 44-byte RIFF/WAVE header with fmt and data, %d bytes, starts %r" % (len(d), d[:16]))
    sys.exit(1)
size, fmt, ch, rate, brate, align, bits = struct.unpack_from("<IHHIIHH", d, 16)
data = d[44:]
loud = any(struct.unpack_from("<%dh" % (len(data) // 2), data[:len(data) // 2 * 2]))
print("format %d, %d channel(s), %d bits, %d Hz, data %d bytes%s"
      % (fmt, ch, bits, rate, len(data), "" if loud else ", all zero"))
ok = (size, fmt, ch, bits, rate, brate, align) == (16, 1, 1, 16, int(sys.argv[2]), int(sys.argv[2]) * 2, 2)
sys.exit(0 if ok and len(data) > 0 and loud else 1)
PY
    }
    out="$(gssh 'espeak-ng --voices; for v in '"$tts_voices"' xx-ariel; do espeak-ng -q -v "$v" hello >/dev/null 2>&1; echo "rc $v $?"; done' 2>&1)"
    missing=""
    for v in $tts_voices; do
        if ! awk -v v="$v" '$2 == v || index($0, "(" v " ") { f = 1 } END { exit !f }' <<<"$(grep -v '^rc ' <<<"$out")" ||
           ! grep -qx "rc $v 0" <<<"$out"; then missing="$missing $v"; fi
    done
    if [ -z "$missing" ] && grep -q "^ *[0-9]* *[a-z]" <<<"$out"; then
        pass "boot1: espeak-ng --voices lists the 16 voices ($(grep -v '^rc ' <<<"$out" | tail -n +2 | wc -l) voices installed) and -v takes each"
    else fail "boot1: espeak-ng voices missing or refused:$missing / $(tr '\n' ' ' <<<"$out" | cut -c1-400)"; fi
    if grep -q "^rc xx-ariel [1-9]" <<<"$out" && ! grep -v '^rc ' <<<"$out" | grep -q "xx-ariel"; then
        pass "control: a voice that does not exist (xx-ariel) is not listed and -v refuses it ($(grep '^rc xx-ariel' <<<"$out"))"
    else fail "control: the voice xx-ariel: $(grep 'xx-ariel' <<<"$out")"; fi
    for vt in "en-us hello" "ja こんにちは" "ru привет" "ko 안녕하세요"; do
        v="${vt%% *}"; t="${vt#* }"
        gssh "printf '%s\n' '$t' | espeak-ng --stdout --stdin -b 1 -a 100 -v $v" > "tts-$v.wav" 2> "tts-$v.err"
        if h="$(wav_ok "tts-$v.wav" 22050)"; then
            pass "boot1: espeak-ng -v $v ('$t'): $h"
        else fail "boot1: espeak-ng -v $v: $h $(tr '\n' ' ' < "tts-$v.err")"; fi
    done
    if h="$(wav_ok tts-en-us.wav 48000)"; then
        fail "control: the en-us WAV passes a 48000 Hz expectation: $h"
    else pass "control: the en-us WAV fails a 48000 Hz expectation ($h)"; fi
    gssh "printf '%s\n' hello | espeak-ng --stdout --stdin -b 1 -a 100 -v xx-ariel" > tts-xx.wav 2> tts-xx.err; rc=$?
    if [ "$rc" -ne 0 ] && ! h="$(wav_ok tts-xx.wav 22050)"; then
        pass "control: -v xx-ariel gives no WAV (rc $rc, $(tr '\n' ' ' < tts-xx.err | sed 's/ *$//'); $h)"
    else fail "control: -v xx-ariel: rc $rc, $h"; fi
    off="$(clock_off)"
    if [ "$off" != "?" ] && [ "$off" -le 120 ]; then
        pass "boot1: the wall clock from the RTC, $off s from the host's (tolerance 120 s)"
    else fail "boot1: the wall clock is $off s from the host's (tolerance 120 s)"; fi
    hostkey1="$(ssh-keyscan -t ed25519 -p "$port" 127.0.0.1 2>/dev/null | awk '{print $3}')"
    # Judgement 14: PID 1 found the ACPI power button, and boot 1 ends by a press of it.
    if serial boot1 | grep -q "^ARIEL-INIT: powerbutton ok Power Button: /dev/input/event[0-9]* "; then
        pass "boot1: $(serial boot1 | grep -o '^ARIEL-INIT: powerbutton ok [^[]*' | cut -c13- | sed 's/ *$//')"
    else fail "boot1: the power button: '$(serial boot1 | grep '^ARIEL-INIT: powerbutton')'"; fi
    poweroff boot1 button
else
    fail "boot1: no 'ARIEL-INIT: ready' in ${timeout} s"; stop
    serial boot1 | grep -E "ARIEL|BdsDxe|Kernel panic" | tail -20
fi

# gpt_sum IMAGE: the SHA-256 of the GPT's two copies (LBA 0-33 and the last 33 sectors).
gpt_sum() {
    local n; n=$(( $(stat -c %s "$1") / 512 ))
    { dd if="$1" bs=512 count=34 status=none; dd if="$1" bs=512 skip=$(( n - 33 )) count=33 status=none; } | sha256sum | cut -c1-64
}
# Judgement 2: the partition table and the file system after the first boot.
after="$(python3 -I /work/os/image/disk-grown.py copy.img)"
after_sum="$(gpt_sum copy.img)"   # boot 2 must leave both GPT copies byte for byte
echo "before: $before"
echo "after:  $after"
dg_re='^disk=[0-9]+ last_usable=[0-9]+ p2_first=[0-9]+ p2_last=[0-9]+ fs_bytes=[0-9]+ p3_first=[0-9]+ p3_last=[0-9]+ p3_type=[0-9a-f-]+ p3_name=[A-Za-z0-9_-]+ p3_fs=[a-z]+$'
grep -qE "$dg_re" <<<"$after" || { fail "disk-grown.py: $after"; exit 1; }
eval "$after"   # disk= last_usable= ... p3_fs=, numbers and plain words only (checked above)
p2_bytes=$(( (p2_last - p2_first + 1) * 512 ))
# The expected layout, worked out here on its own from the proposal's rule (not by live-layout's
# code): GPT's last usable LBA at the disk's new end (the 128-entry backup array and header take
# the last 33 sectors, UEFI 2.10, 5.3.2); ARIEL-DATA 1/16 of the disk in whole MiB, 256 MiB to
# 4 GiB; ARIEL-GAMES from the next sector to the last usable one, basic data type
# (ebd0a0a2-b9e5-4433-87c0-68b6b72699c7, PARTITION_INFORMATION_GPT on learn.microsoft.com).
want_last=$(( disk - 34 ))
want_p2=$(( disk * 512 / 16 / 1048576 ))
[ "$want_p2" -lt 256 ] && want_p2=256
[ "$want_p2" -gt 4096 ] && want_p2=4096
if [ "$last_usable" -eq "$want_last" ] && [ "$p2_bytes" -eq $(( want_p2 * 1048576 )) ] && [ "$want_p2" -gt 256 ]; then
    pass "partition 2 grown to 1/16 of the disk: $want_p2 MiB ($(( disk / 2048 )) MiB disk; the 1/16 branch, above the 256 MiB floor)"
else fail "partition 2: $p2_bytes bytes, expected $want_p2 MiB; last usable $last_usable, expected $want_last"; fi
if [ $(( p2_bytes - fs_bytes )) -ge 0 ] && [ $(( p2_bytes - fs_bytes )) -lt $((1024 * 1024)) ]; then
    pass "ext4 grown with it: $fs_bytes of $p2_bytes bytes (tolerance 1 MiB)"
else fail "ext4: $fs_bytes bytes in a partition of $p2_bytes"; fi
if [ "$p3_first" -eq $(( p2_last + 1 )) ] && [ "$p3_last" -eq "$want_last" ] &&
   [ "$p3_type" = ebd0a0a2-b9e5-4433-87c0-68b6b72699c7 ] && [ "$p3_name" = ARIEL-GAMES ] && [ "$p3_fs" = exfat ]; then
    pass "partition 3 ARIEL-GAMES: LBA $p3_first-$p3_last (to the last usable), basic data type, exFAT"
else fail "partition 3: $p3_first-$p3_last type $p3_type name $p3_name fs $p3_fs (expected from $(( p2_last + 1 )) to $want_last)"; fi
if mtype -i copy.img@@1M ::ARIEL/grown 2>/dev/null | grep -q "^live layout .*, ARIEL-GAMES /dev/sda3 "; then
    pass "ARIEL/grown on the ESP: $(mtype -i copy.img@@1M ::ARIEL/grown | tr -d '\r')"
else fail "ARIEL/grown on the ESP: $(mtype -i copy.img@@1M ::ARIEL/grown 2>&1 | tr -d '\r')"; fi
if serial boot1 | grep -q "^ARIEL-USB: sda3: exfat at /mnt/usb7, read only, the system disk's games partition$" &&
   serial boot1 | grep -qE "^ARIEL-INIT: usb ok mdev -d, system disk /dev/sda, mounted: +/mnt/usb7 exfat +\[t="; then
    pass "boot1: ARIEL-GAMES mounted read only at /mnt/usb7 by usb-mount at boot"
else fail "boot1: ARIEL-GAMES mount: $(serial boot1 | grep '^ARIEL-USB: sda\|^ARIEL-INIT: usb' | tr '\n' ' ')"; fi

# Judgement 5: the boot log the init left on the ESP, read by the same checker the board's first
# boot uses (image/first-boot-check.py). Controls: the board's GPU judgements must fail on QEMU's
# log (no amdgpu device), and an amdgpu firmware failure added to the log must fail.
check="python3 -I /work/os/image/first-boot-check.py"
if mcopy -n -i copy.img@@1M ::ARIEL/boot.log boot1.log 2>/dev/null; then
    if out="$($check --target qemu --kernel "$kver" boot1.log)"; then
        pass "ARIEL/boot.log: first-boot-check --target qemu, 0 failures"
    else fail "ARIEL/boot.log: first-boot-check --target qemu"; echo "$out"; fi
    out="$($check --target board --kernel "$kver" boot1.log)"
    # Since 2026-12-14 QEMU's report lists simpledrm's card0 "(simple-framebuffer)": the board's "dri"
    # judgement wants an amdgpu card; the boot picture's fails too (the console not given back).
    if [ "$(grep -c '^FAIL \(amdgpu initialized\|dri\|boot picture\|vram_total\|gpu clock\|snd\|sound output\|watchdog\)' <<<"$out")" -eq 8 ] \
       && [ "$(grep -c '^FAIL' <<<"$out")" -eq 8 ]; then
        pass "control: --target board fails QEMU's log on the GPU, sound and watchdog (amdgpu, dri: simpledrm's card only, the boot picture's console, vram_total, gpu clock, snd, sound output; watchdog: QEMU's i6300esb is not the board's TCO)"
    else fail "control: --target board on QEMU's log"; echo "$out"; fi
    # The sound output step (judgement 12) both ways: QEMU's "skipped" replaced by the board's
    # line (2026-11-24: card 0, switches 0 and 1) must pass it; the switch left off fails it.
    sed 's|^ARIEL-INIT: sound .*$|ARIEL-INIT: sound ok on: card0 IEC958 Playback Switch 0,1 [t=8.41s]|' \
        boot1.log > boot1-sound.log
    out="$($check --target board --kernel "$kver" boot1-sound.log)"
    if grep -q '^PASS sound output: ok on: card0 IEC958 Playback Switch 0,1' <<<"$out"; then
        pass "control: the board's sound output line passes judgement 12"
    else fail "control: the board's sound output line did not pass"; echo "$out"; fi
    sed 's|^ARIEL-INIT: sound .*$|ARIEL-INIT: sound FAIL card0: IEC958 Playback Switch 0: still 0 after the write [t=8.41s]|' \
        boot1.log > boot1-soundoff.log
    out="$($check --target board --kernel "$kver" boot1-soundoff.log)"
    if grep -q '^FAIL sound output: FAIL card0: ' <<<"$out" && grep -q '^FAIL init steps ok: .*sound' <<<"$out"; then
        pass "control: the switch left off fails judgement 12 and the init steps (judgement 1)"
    else fail "control: the switch left off was not caught"; echo "$out"; fi
    # The sound judgement both ways (QEMU has no sound device): QEMU's report line ("snd none")
    # replaced by the board's playback nodes must pass it, and the 0.3 image's codec failure
    # added to the kernel log must fail it again.
    sed 's|^ARIEL-REPORT: snd .*$|ARIEL-REPORT: snd /dev/snd/pcmC0D3p /dev/snd/pcmC0D7p|' \
        boot1.log > boot1-snd.log
    out="$($check --target board --kernel "$kver" boot1-snd.log)"
    if grep -q '^PASS snd: /dev/snd/pcmC0D3p ' <<<"$out"; then
        pass "control: the board's playback nodes in the report pass the sound judgement"
    else fail "control: the board's playback nodes did not pass"; echo "$out"; fi
    { cat boot1-snd.log
      echo "[ 6.084337] snd_hda_intel 0000:01:00.1: Cannot probe codecs, giving up"
    } > boot1-nocodec.log
    out="$($check --target board --kernel "$kver" boot1-nocodec.log)"
    if grep -q "^FAIL snd: .*'Cannot probe codecs'" <<<"$out"; then
        pass "control: the codec failure in the kernel log fails the sound judgement"
    else fail "control: the codec failure was not caught"; echo "$out"; fi
    { cat boot1.log
      echo "[ 9.000000] amdgpu 0000:01:00.0: Direct firmware load for amdgpu/cyan_skillfish2_ce.bin failed with error -2"
    } > boot1-fw.log
    # The output captured first: under pipefail the checker's exit 1 would fail a pipe into grep.
    out="$($check --target qemu --kernel "$kver" boot1-fw.log)"; rc=$?
    if [ "$rc" -eq 1 ] && grep -q "^FAIL no firmware missing; MISSING amdgpu/" <<<"$out"; then
        pass "control: a missing amdgpu firmware added to the log fails (rc $rc)"
    else fail "control: a missing amdgpu firmware was not caught (rc $rc)"; echo "$out"; fi
    # r8169 asks without the loader's warning and logs its own line (the board's 0.3 boot log,
    # captures/2026-11-13-os-boot3): that line added must fail judgement 3 too.
    { cat boot1.log
      echo "[ 8.261634] r8169 0000:04:00.0: Unable to load firmware rtl_nic/rtl8168h-2.fw (-2)"
    } > boot1-nicfw.log
    out="$($check --target qemu --kernel "$kver" boot1-nicfw.log)"; rc=$?
    if [ "$rc" -eq 1 ] && grep -q "^FAIL no firmware missing; MISSING rtl_nic/rtl8168h-2.fw" <<<"$out"; then
        pass "control: r8169's 'Unable to load firmware' line added to the log fails (rc $rc)"
    else fail "control: r8169's missing firmware was not caught (rc $rc)"; echo "$out"; fi
    # The overdrive bit back (amendment 1's control): amdgpu's line and the mask it gives, added
    # to the log, must fail judgement 8.
    sed -e 's/^ARIEL-REPORT: ppfeaturemask 0xfff7bfff/ARIEL-REPORT: ppfeaturemask 0xfff7ffff/' boot1.log > boot1-od.log
    echo "[ 3.000000] amdgpu: Overdrive is enabled, please disable it before reporting any bugs unrelated to overdrive." >> boot1-od.log
    out="$($check --target qemu --kernel "$kver" boot1-od.log)"; rc=$?
    if [ "$rc" -eq 1 ] && grep -q "^FAIL amdgpu ppfeaturemask 0xfff7ffff .*'Overdrive is enabled' line present" <<<"$out"; then
        pass "control: the overdrive bit's mask and line added to the log fail (rc $rc)"
    else fail "control: the overdrive bit was not caught (rc $rc)"; echo "$out"; fi
    # An ordinary boot must not carry the watchdog's test hook: its line added must fail.
    sed '/^ARIEL-INIT: watchdog ok /a ARIEL-INIT: watchdog test: ARIEL/watchdog-test on the ESP, the feeding stops after ready [t=9.0s]' \
        boot1.log > boot1-hook.log
    out="$($check --target qemu --kernel "$kver" boot1-hook.log)"; rc=$?
    if [ "$rc" -eq 1 ] && grep -q "^FAIL watchdog: .*the ESP test hook is on" <<<"$out"; then
        pass "control: the watchdog's test hook line added to the log fails (rc $rc)"
    else fail "control: the test hook line was not caught (rc $rc)"; echo "$out"; fi
    # The log was saved after each stage, not only at the end (the first board boot left none).
    saved_stages() { local s; for s in data network ssh; do
        grep -q "^ARIEL-LOG: saved after $s \[t=" "$1" || return 1; done; }
    if saved_stages boot1.log; then
        pass "ARIEL/boot.log saved after data, network and ssh: $(grep -c '^ARIEL-LOG: saved' boot1.log) saves"
    else fail "ARIEL/boot.log: a stage's save is missing"; grep "^ARIEL-LOG" boot1.log; fi
    grep -v "^ARIEL-LOG: saved after network" boot1.log > boot1-nosave.log
    if ! saved_stages boot1-nosave.log; then
        pass "control: the log without its network save is caught"
    else fail "control: a missing network save was not caught"; fi
else fail "no ARIEL/boot.log on the ESP"; fi
# The udhcpc hook: QEMU's lease comes within the init's wait, and the hook runs on every "bound",
# late or not. A lease after the wait (the board's case) is not reproduced here.
if serial boot1 | grep -qE "^ARIEL-LEASE: bound [a-z0-9]+ 10\.0\.2\.15 \[t=" \
   && serial boot1 | grep -q "^ArielOS [^ ]*   address 10.0.2.15   ssh $login_user@10.0.2.15$"; then
    pass "udhcpc hook: $(serial boot1 | grep -o '^ARIEL-LEASE: .*')"
else fail "udhcpc hook: no ARIEL-LEASE line for QEMU's 10.0.2.15"; fi

# Judgement 13: the launcher's log PID 1 left on the ESP at boot 1's poweroff (the last two starts).
if mcopy -n -i copy.img@@1M ::ARIEL/launcher.log boot1-launcher.log 2>/dev/null &&
   grep -q "^ArielOS launcher log, saved at the poweroff, 3 start(s) this boot " boot1-launcher.log &&
   grep -q "^ARIEL-LAUNCHER: start 2 " boot1-launcher.log && grep -q "^ARIEL-LAUNCHER: start 3 " boot1-launcher.log; then
    pass "boot1: ARIEL/launcher.log on the ESP: saved at the poweroff, starts 2 and 3 ($(wc -l < boot1-launcher.log) lines)"
else fail "boot1: ARIEL/launcher.log on the ESP: $(head -3 boot1-launcher.log 2>/dev/null | tr '\n' ' ')"; fi

# Boot 2, the same copy: judgement 4, and 13 with the launcher's stand-in (ARIEL/launcher-test).
echo test > launcher-test
mcopy -i copy.img@@1M launcher-test ::ARIEL/launcher-test || fail "mcopy of the launcher test hook"
boot boot2 copy.img
if wait_for boot2 "ARIEL-INIT: ready" "$timeout"; then
    echo "boot2: ARIEL-INIT: ready at $(( $(date +%s) - t0 )) s"
    judge_markers boot2
    # Judgement 22, the second boot: the firmware gives the GUID boot 1 wrote (the command line,
    # the guest's PARTUUID and the image's GPT, both copies read by part-guid.py, agree), the GUIDs
    # are not renewed again (ARIEL/grown), and ARIEL-DATA's GUID is not the image's either.
    out="$(gssh 'tr " " "\n" < /proc/cmdline | sed -n "s/^ariel\.bootpart=//p"; blkid -c /dev/null -s PARTUUID -o value "$(cat /run/ariel/esp-dev)"' 2>&1 | tr '\n' ' ')"
    g1="$(python3 -I /work/os/image/part-guid.py get copy.img 1 2>&1)"; g2="$(python3 -I /work/os/image/part-guid.py get copy.img 2 2>&1)"
    g1b="$(python3 -I /work/os/image/part-guid.py get-backup copy.img 1 2>&1)"
    g2b="$(python3 -I /work/os/image/part-guid.py get-backup copy.img 2 2>&1)"
    if [ -n "${bp_new:-}" ] && [ "$out" = "$bp_new $bp_new " ] && [ "$g1" = "$bp_new" ] && [ "$g1b" = "$g1" ] && [ "$g2b" = "$g2" ] &&
       [[ "$g2" =~ ^[0-9a-f-]{36}$ ]] && [ "$g2" != "$bp_data" ] &&
       serial boot2 | grep -qx "ARIEL-SYSTEM-DISK: ariel.bootpart=$bp_new"; then
        pass "boot2: ariel.bootpart=$bp_new, boot 1's GUID (the guest's PARTUUID and the image's GPT); ARIEL-DATA's $g2, not the image's $bp_data"
    else fail "boot2: ariel.bootpart and PARTUUID '$out', the GPT's '$g1' '$g2' (backup '$g1b' '$g2b'), boot 1's '${bp_new:-}', the image's ARIEL-DATA '$bp_data'"; fi
    started() { serial boot2 | grep "^ARIEL-INIT: launcher started pid [0-9]* (start $1, the stand-in: ARIEL/launcher-test)"; }
    t0=$(date +%s)   # wait_for counts from t0, the boot's start until here
    if wait_for boot2 "launcher started pid [0-9]* \(start 1, the stand-in" 60; then
        pass "boot2: $(started 1 | cut -c13- | sed 's/ \[t=.*//')"
    else fail "boot2: the stand-in did not start: $(serial boot2 | grep '^ARIEL-INIT: launcher' | tr '\n' ' ')"; fi
    # Killed with SIGKILL: PID 1 starts it again 1 s after the end; the proposal's bound is 2 s,
    # read on the guest's own uptime (the end's marker to the next start's).
    gssh 'kill -KILL "$(cat /run/ariel/launcher.pid)"'
    t0=$(date +%s)
    if wait_for boot2 "launcher started pid [0-9]* \(start 2, the stand-in" 30; then
        te="$(serial boot2 | grep '^ARIEL-INIT: launcher ended: signal 9 ' | tof)"
        ts="$(started 2 | tof)"
        d="$(awk -v a="$te" -v b="$ts" 'BEGIN { printf "%.2f", b - a }')"
        if awk -v d="$d" 'BEGIN { exit !(d >= 0.9 && d <= 2.0) }'; then
            pass "boot2: the stand-in killed with SIGKILL was started again $d s after its end (1 s set, 2 s allowed)"
        else fail "boot2: the restart after SIGKILL took $d s (end t=$te, start t=$ts)"; fi
    else fail "boot2: no start 2 after SIGKILL: $(serial boot2 | grep '^ARIEL-INIT: launcher' | tr '\n' ' ')"; fi
    # The control of the give-up rule: a second end within 60 s is still restarted, not given up.
    gssh 'kill -KILL "$(cat /run/ariel/launcher.pid)"'
    t0=$(date +%s)
    wait_for boot2 "launcher started pid [0-9]* \(start 3, the stand-in" 30
    sleep 5
    if [ -n "$(started 3)" ] && ! serial boot2 | grep -q "launcher FAIL"; then
        pass "control: two ends within 60 s are restarted (start 3), not given up"
    else fail "control: after two ends: $(serial boot2 | grep '^ARIEL-INIT: launcher' | tr '\n' ' ')"; fi
    if serial boot2 | grep -q "ARIEL-INIT: grow ok already grown"; then
        pass "boot2: not grown again (ARIEL-INIT: grow ok already grown)"
    else fail "boot2: $(serial boot2 | grep 'ARIEL-INIT: grow')"; fi
    # PID 1 feeds the watchdog: 100 s past "ready" (over three of i6300esb's 30 s heartbeats) QEMU
    # must not have seen it fire. The control is boot 3, the same image with the feeding stopped.
    sleep 100
    if ! grep -q "watchdog: timer fired" boot2.qemu; then
        pass "boot2: 100 s past ready, the watchdog never fired (PID 1 feeds it)"
    else fail "boot2: the watchdog fired while PID 1 should feed it"; fi
    hostkey2="$(ssh-keyscan -t ed25519 -p "$port" 127.0.0.1 2>/dev/null | awk '{print $3}')"
    if [ -n "${hostkey1:-}" ] && [ "$hostkey1" = "$hostkey2" ]; then
        pass "boot2: the same SSH host key (kept on the data partition)"
    else fail "boot2: the host key changed or was not read"; fi
    poweroff boot2
    # The shutdown stopped the stand-in with SIGTERM (it trapped it and exited 0) before the unmount.
    ls_="$(serial boot2 | grep -n '^ARIEL-INIT: launcher stopped: exit 0 after SIGTERM, ' | cut -d: -f1 | head -1)"
    lu="$(serial boot2 | grep -n '^ARIEL-INIT: unmount ok ' | cut -d: -f1 | head -1)"
    if [ -n "$ls_" ] && [ -n "$lu" ] && [ "$ls_" -lt "$lu" ]; then
        pass "boot2: poweroff: $(serial boot2 | grep -o '^ARIEL-INIT: launcher stopped: [^[]*' | cut -c13- | sed 's/ *$//'), before the unmount"
    else fail "boot2: the shutdown's order: $(serial boot2 | grep '^ARIEL-INIT: launcher stopped\|^ARIEL-INIT: unmount\|^ArielOS: poweroff' | tr '\n' ' ')"; fi
    if mcopy -n -i copy.img@@1M ::ARIEL/launcher.log boot2-launcher.log 2>/dev/null &&
       grep -q "^launcher-stand-in: started, pid [0-9]*, in /system/ariel, args: --seconds 0$" boot2-launcher.log &&
       grep -q "^launcher-stand-in: TERM, exiting 0$" boot2-launcher.log &&
       grep -q "^ARIEL-LAUNCHER: start 3, the stand-in " boot2-launcher.log; then
        pass "boot2: ARIEL/launcher.log holds the stand-in's start in /system/ariel with --seconds 0 and its TERM line"
    else fail "boot2: ARIEL/launcher.log: $(tr '\n' ' ' < boot2-launcher.log 2>/dev/null | cut -c1-300)"; fi
else
    fail "boot2: no 'ARIEL-INIT: ready' in ${timeout} s"; stop
fi
rm -f launcher-test
mdel -i copy.img@@1M ::ARIEL/launcher-test || fail "mdel of the launcher test hook"
again="$(python3 -I /work/os/image/disk-grown.py copy.img)"
if [ "$again" = "$after" ] && [ "$(gpt_sum copy.img)" = "$after_sum" ]; then pass "boot2: the partition table (both GPT copies byte for byte) and the ext4 size unchanged"
else fail "boot2 changed the disk: $again"; fi

# Boot 3, the same copy with the ESP's test hook: PID 1 stops feeding after "ready" and the
# watchdog must fire (QEMU's line), within 120 s of the init's "feeding stopped" marker.
echo test > watchdog-test
mcopy -i copy.img@@1M watchdog-test ::ARIEL/watchdog-test || fail "mcopy of the watchdog test hook"
boot boot3 copy.img
if wait_for boot3 "ARIEL-INIT: watchdog test: feeding stopped" "$timeout"; then
    t_stop=$(date +%s)
    n=0
    while ! grep -q "watchdog: timer fired" boot3.qemu && [ "$n" -lt 120 ]; do sleep 1; n=$((n + 1)); done
    if grep -q "watchdog: timer fired" boot3.qemu; then
        pass "boot3: the test hook stopped the feeding and the watchdog fired $(( $(date +%s) - t_stop )) s later"
    else fail "boot3: no 'watchdog: timer fired' within 120 s of the feeding stopped"; fi
    stop
else
    fail "boot3: no 'watchdog test: feeding stopped' in ${timeout} s"; stop
    serial boot3 | grep -E "ARIEL" | tail -5
fi

# Control of judgement 9: the same copy with QEMU's RTC at 1970-01-01, the clock must be far off.
# The same boot is judgement 13's control: ARIEL/no-launcher on the ESP starts no launcher.
rm -f watchdog-test
mdel -i copy.img@@1M ::ARIEL/watchdog-test 2>/dev/null
echo test > no-launcher
mcopy -i copy.img@@1M no-launcher ::ARIEL/no-launcher || fail "mcopy of ARIEL/no-launcher"
rtc=base=1970-01-01T00:00:00 boot oldrtc copy.img
if wait_for oldrtc "ARIEL-INIT: ready" "$timeout"; then
    off="$(clock_off)"
    if [ "$off" != "?" ] && [ "$off" -gt 120 ]; then
        pass "control: the RTC at 1970-01-01 gives a wall clock $off s from the host's (fails judgement 9)"
    else fail "control: the RTC at 1970-01-01, the clock $off s from the host's"; fi
    t0=$(date +%s); wait_for oldrtc "ARIEL-INIT: launcher skipped" 30
    sleep 5
    out="$(gssh 'ls /run/ariel/launcher.log /run/ariel/launcher.pid 2>/dev/null' 2>&1)"
    if serial oldrtc | grep -q "^ARIEL-INIT: launcher skipped: ARIEL/no-launcher " &&
       ! serial oldrtc | grep -q "ARIEL-INIT: launcher started" && [ -z "$out" ]; then
        pass "control: ARIEL/no-launcher starts nothing (the skipped marker, no start, no launcher log or pid file)"
    else fail "control: ARIEL/no-launcher: $(serial oldrtc | grep '^ARIEL-INIT: launcher' | tr '\n' ' ') $out"; fi
    stop
else
    fail "control oldrtc: no 'ARIEL-INIT: ready' in ${timeout} s"; stop
fi

# Judgement 15, no key: a copy of the image as written (no ARIEL/authorized_keys; no launcher,
# for a quiet boot). The ssh step is ok and names the default login, the screen's line gives the
# password, and that password logs in as uid 0. Controls: a wrong password is refused, and root
# with the same password is refused (root has none).
cp "$img" nokey.img
# Judgement 22's control: this copy's ESP gets another unique GUID (both GPT arrays, both CRCs),
# so a constant or wrongly read value on the command line fails below.
bp_ctl=0a1b2c3d-4e5f-4061-8273-8495a6b7c8d9
[ "$(python3 -I /work/os/image/part-guid.py set nokey.img 1 "$bp_ctl" 2>&1)" = "$bp_ctl" ] ||
    fail "control nokey: the ESP's GUID not replaced"
echo test > no-launcher
mcopy -i nokey.img@@1M no-launcher ::ARIEL/no-launcher || fail "mcopy of ARIEL/no-launcher (nokey)"
rm -f no-launcher
# Judgement 24, a PC's write: boot 1's ARIEL-GAMES (copy.img's partition 3, read from judgement
# 2's GPT) given to this guest as a virtio disk (QEMU's raw driver, offset and size): the system
# disk is another, and usb-mount never sees vd* (judgement 11's control), so only the guest's own
# exFAT driver, as a PC's, writes the title.
live_md5=""
extra=(-drive "if=virtio,format=raw,file=copy.img,offset=$(( p3_first * 512 )),size=$(( (p3_last - p3_first + 1) * 512 ))")
boot nokey nokey.img
extra=()
if wait_for nokey "ARIEL-INIT: ready" "$timeout"; then
    if serial nokey | grep -q "^ARIEL-INIT: ssh ok dropbear on 22, no key in ARIEL/authorized_keys: the default login $login_user (password $login_pass) is on " &&
       serial nokey | grep -q "^ArielOS [^ ]*   address 10.0.2.15   ssh $login_user@10.0.2.15   password $login_pass$"; then
        pass "nokey: $(serial nokey | grep -o '^ARIEL-INIT: ssh ok [^[]*' | cut -c13- | sed 's/ *$//'); the screen's line gives the password"
    else fail "nokey: the ssh step or the screen's line: $(serial nokey | grep '^ARIEL-INIT: ssh\|^ArielOS .*address' | tr '\n' ' ')"; fi
    out="$(pssh "$login_user" "$login_pass" 'id -u; echo "$HOME $ARIEL_ROOT"' 2>&1 | tr '\n' ' ')"
    if [ "$out" = "0 /root / " ]; then
        pass "nokey: ssh $login_user@ with the default password: uid 0, home /root, ARIEL_ROOT=/"
    else fail "nokey: ssh $login_user@ with the default password: $out"; fi
    out="$(pssh "$login_user" "not-$login_pass" id -u 2>&1)"; rc=$?
    if [ "$rc" -ne 0 ] && grep -q "Permission denied" <<<"$out"; then
        pass "control: nokey, a wrong password is refused (rc $rc)"
    else fail "control: nokey, a wrong password: rc $rc, $out"; fi
    out="$(pssh root "$login_pass" id -u 2>&1)"; rc=$?
    if [ "$rc" -ne 0 ] && grep -q "Permission denied" <<<"$out"; then
        pass "control: nokey, root with the default password is refused (rc $rc; root has no password)"
    else fail "control: nokey, root with the default password: rc $rc, $out"; fi
    out="$(pssh "$login_user" "$login_pass" 'tr " " "\n" < /proc/cmdline | sed -n "s/^ariel\.bootpart=//p"' 2>&1 | tr '\n' ' ')"
    if [ "$out" = "$bp_ctl " ] && [ "$bp_ctl" != "${bp_host:-}" ]; then
        pass "control: nokey, the ESP's GUID replaced in the image gives ariel.bootpart=$bp_ctl (boot1: ${bp_host:-?})"
    else fail "control: nokey, ariel.bootpart '$out' for an ESP GUID $bp_ctl (boot1: ${bp_host:-?})"; fi
    # Judgement 24: the image as written has no room after ARIEL-DATA: no ARIEL-GAMES, the marker.
    if serial nokey | grep -qE "^ARIEL-INIT: grow ok /dev/sda2: ([0-9]+) -> \1 sectors, none \(only [0-9]+ MiB after ARIEL-DATA\)" &&
       mtype -i nokey.img@@1M ::ARIEL/grown 2>/dev/null | grep -q "^live layout .*, none (only "; then
        pass "nokey: the image as written, no room: $(serial nokey | grep -o '^ARIEL-INIT: grow ok [^[]*' | cut -c13- | sed 's/ *$//'), ARIEL/grown written"
    else fail "nokey: the grow step: $(serial nokey | grep '^ARIEL-INIT: grow' | tr '\n' ' ')"; fi
    out="$(pssh "$login_user" "$login_pass" 'set -e; blkid /dev/vda; mkdir -p /tmp/g; mount -t exfat /dev/vda /tmp/g
        d=/tmp/g/LIVE00001; mkdir -p "$d/sce_sys"
        echo "{\"titleId\":\"LIVE00001\",\"localizedParameters\":{\"defaultLanguage\":\"en-US\",\"en-US\":{\"titleName\":\"Drive LIVE00001\"}}}" > "$d/sce_sys/param.json"
        dd if=/dev/urandom of="$d/eboot.bin" bs=1024 count=64 2>/dev/null
        echo "md5 $(md5sum < "$d/eboot.bin" | cut -c1-32)"; umount /tmp/g; sync; echo written' 2>&1)"
    if grep -q '^/dev/vda: LABEL="ARIEL-GAMES" .*TYPE="exfat"' <<<"$out" && grep -qx written <<<"$out"; then
        live_md5="$(sed -n 's/^md5 //p' <<<"$out")"
        pass "nokey: boot 1's ARIEL-GAMES as a virtio disk (label ARIEL-GAMES, exfat): LIVE00001 written by the guest's exFAT driver (eboot.bin MD5 $live_md5)"
    else fail "nokey: the write into ARIEL-GAMES: $(tr '\n' ' ' <<<"$out" | cut -c1-300)"; fi
    stop
else
    fail "nokey: no 'ARIEL-INIT: ready' in ${timeout} s"; stop
    serial nokey | grep -E "ARIEL-INIT" | tail -12
fi

# Judgement 11: USB drives with games (sdk/PROPOSAL-usb-sftp.md 2A, 3A). Four drive images:
#   fat.img    FAT32 in an MBR partition (Windows' usual layout), the title in homebrew/ (mtools)
#   exfat.img  exFAT on the whole disk, the title at its top level
#   ntfs.img   NTFS on the whole disk, the title in etaHEN/games/
#   ext4.img   ext4 with a title: never mounted (control)
# The exFAT and NTFS titles are written by the guest's own drivers in a preparation boot, the two
# disks on virtio (vd*, which usb-mount never sees: a control too). Then a boot with the four
# hot-added one by one as USB disks through QEMU's monitor, and hot-removed.
rm -f no-launcher
mdel -i copy.img@@1M ::ARIEL/no-launcher || fail "mdel of ARIEL/no-launcher"
title_files() {   # $1 folder, $2 title id: the smallest app folder the launcher takes
    mkdir -p "$1/sce_sys" && : > "$1/eboot.bin" &&
        printf '{"titleId":"%s","localizedParameters":{"defaultLanguage":"en-US","en-US":{"titleName":"Drive %s"}}}\n' \
            "$2" "$2" > "$1/sce_sys/param.json"
}
usb_ok=1
truncate -s 64M fat.img exfat.img ntfs.img
# fat.img: an MBR with one FAT32 LBA partition (type 0x0c) from 1 MiB to the end, then FAT32 in it.
python3 -I - fat.img <<'PY' || usb_ok=0
import struct, sys
with open(sys.argv[1], "r+b") as f:
    f.seek(0, 2)
    sectors = f.tell() // 512
    entry = struct.pack("<B3sB3sII", 0, b"\xfe\xff\xff", 0x0c, b"\xfe\xff\xff", 2048, sectors - 2048)
    f.seek(446)
    f.write(entry + bytes(48) + b"\x55\xaa")
PY
title_files usbf/homebrew/USBF00001 USBF00001
mformat -F -v GAMES -i fat.img@@1M :: && mcopy -s -i fat.img@@1M usbf/homebrew :: || usb_ok=0
mkfs.exfat -L GAMES exfat.img >/dev/null || usb_ok=0
mkntfs -F -Q -q -L GAMES ntfs.img 2>/dev/null || usb_ok=0   # its notes on a file, not a disk
title_files usbe/USBE00001 USBE00001
mkfs.ext4 -q -F -L GAMES -d usbe ext4.img 16M || usb_ok=0
[ "$usb_ok" = 1 ] || fail "usb: the drive images could not be made"
sums() { sha256sum fat.img exfat.img ntfs.img ext4.img | awk '{print $1}' | tr '\n' ' '; }

# The preparation boot: exFAT and NTFS on virtio, the titles written by the guest's drivers.
extra=(-drive "if=virtio,format=raw,file=exfat.img" -drive "if=virtio,format=raw,file=ntfs.img")
sum0="$(sums)"
boot usbprep copy.img
extra=()
if wait_for usbprep "ARIEL-INIT: ready" "$timeout"; then
    out="$(gssh 'mk() { mkdir -p "$1/sce_sys" && : > "$1/eboot.bin" &&
            echo "{\"titleId\":\"$2\",\"localizedParameters\":{\"defaultLanguage\":\"en-US\",\"en-US\":{\"titleName\":\"Drive $2\"}}}" > "$1/sce_sys/param.json"; }
        mkdir -p /tmp/p
        for d in /dev/vd[a-z]; do
            if mount -t exfat "$d" /tmp/p 2>/dev/null; then mk /tmp/p/USBX00001 USBX00001 && echo "wrote exfat $d"; umount /tmp/p
            elif mount -t ntfs3 "$d" /tmp/p 2>/dev/null; then mk /tmp/p/etaHEN/games/USBN00001 USBN00001 && echo "wrote ntfs $d"; umount /tmp/p
            fi
        done
        echo "usb mounts: $(grep -c " /mnt/usb[0-6] " /proc/mounts)"; grep -c "^ARIEL-USB: vd" /run/ariel/init.log' 2>&1)"
    if grep -q "^wrote exfat /dev/vd" <<<"$out" && grep -q "^wrote ntfs /dev/vd" <<<"$out"; then
        pass "usbprep: the exFAT and NTFS titles written by the guest's drivers"
    else fail "usbprep: $(tr '\n' ' ' <<<"$out")"; usb_ok=0; fi
    if grep -qx "usb mounts: 0" <<<"$out" && [ "$(tail -1 <<<"$out")" = 0 ]; then
        pass "control: two virtio disks (vd*) were never handed to usb-mount nor mounted at /mnt/usb0..6 (/mnt/usb7 is the system disk's ARIEL-GAMES)"
    else fail "control: a virtio disk reached usb-mount: $(tr '\n' ' ' <<<"$out")"; fi
    poweroff usbprep
else
    fail "usbprep: no 'ARIEL-INIT: ready' in ${timeout} s"; stop; usb_ok=0
fi
sum1="$(sums)"
# Control of the "nothing written" judgement below: the preparation's read-write mounts changed
# the exFAT and NTFS images, so a hash comparison sees a write.
if [ "$(cut -d' ' -f2,3 <<<"$sum0")" != "$(cut -d' ' -f2,3 <<<"$sum1")" ]; then
    pass "control: the preparation's read-write mounts changed exfat.img and ntfs.img (a write is seen)"
else fail "control: the preparation left exfat.img and ntfs.img unchanged"; fi

# The drives' boot.
boot usb copy.img
if [ "$usb_ok" = 1 ] && wait_for usb "ARIEL-INIT: ready" "$timeout"; then
    t0=$(date +%s); wait_for usb "^$gave_up" 120   # the real launcher's three starts over before any drive comes
    if serial usb | grep -qE "^ARIEL-INIT: usb ok mdev -d, system disk /dev/sda, mounted: +/mnt/usb7 exfat +\[t=" &&
       serial usb | grep -q "^ARIEL-USB: sda1: the system disk (sda), skipped" &&
       serial usb | grep -q "^ARIEL-USB: sda2: the system disk (sda), skipped" &&
       serial usb | grep -q "^ARIEL-USB: sda3: exfat at /mnt/usb7, read only, the system disk's games partition$" &&
       serial usb | grep -q "^ARIEL-USB: sda: a disk with partitions"; then
        pass "usb: at boot mdev saw the system disk: sda, sda1, sda2 skipped, only its ARIEL-GAMES (sda3) mounted, at /mnt/usb7"
    else fail "usb: the boot's drive lines: $(serial usb | grep '^ARIEL-USB\|ARIEL-INIT: usb' | tr '\n' ' ')"; fi
    plug() {   # $1 id, $2 image, $3 regex of the usb-mount line to wait for
        hmp usb "drive_add 0 if=none,id=d$1,format=raw,file=$2" >/dev/null
        hmp usb "device_add usb-storage,bus=xhci.0,drive=d$1,id=u$1" >/dev/null
        t0=$(date +%s)
        wait_for usb "$3" 60
    }
    plug 1 ext4.img "^ARIEL-USB: sd[b-z]: not exFAT, FAT or NTFS, not mounted" \
        && pass "control: the ext4 drive is not mounted: $(serial usb | grep -o 'ARIEL-USB: sd[b-z]: not exFAT.*')" \
        || fail "control: the ext4 drive: $(serial usb | grep '^ARIEL-USB: sd[b-z]' | tr '\n' ' ')"
    plug 2 fat.img "^ARIEL-USB: sd[b-z]1: vfat at /mnt/usb0, read only" \
        && pass "usb: $(serial usb | grep -o 'ARIEL-USB: sd[b-z]1: vfat.*')" \
        || fail "usb: the FAT32 drive: $(serial usb | grep '^ARIEL-USB: sd[b-z]' | tr '\n' ' ')"
    plug 3 exfat.img "^ARIEL-USB: sd[b-z]: exfat at /mnt/usb1, read only" \
        && pass "usb: $(serial usb | grep -o 'ARIEL-USB: sd[b-z]: exfat.*')" \
        || fail "usb: the exFAT drive: $(serial usb | grep '^ARIEL-USB: sd[b-z]' | tr '\n' ' ')"
    plug 4 ntfs.img "^ARIEL-USB: sd[b-z]: ntfs3 at /mnt/usb2, read only" \
        && pass "usb: $(serial usb | grep -o 'ARIEL-USB: sd[b-z]: ntfs3.*')" \
        || fail "usb: the NTFS drive: $(serial usb | grep '^ARIEL-USB: sd[b-z]' | tr '\n' ' ')"
    out="$(gssh 'grep " /mnt/usb" /proc/mounts; for m in 0 1 2 7; do touch /mnt/usb$m/w 2>/dev/null && echo "wrote usb$m"; done
        cd /system/ariel && ./shell/ariel_launcher --dump /tmp/lib.ppm
        echo "link $(readlink /user/app/LIVE00001)"; echo "read $(cat /user/app/LIVE00001/sce_sys/param.json 2>&1)"; echo "eboot $(md5sum < /user/app/LIVE00001/eboot.bin 2>&1 | cut -c1-32)"' 2>&1)"
    if [ "$(grep -cE '^/dev/sd[b-z]1? /mnt/usb[0-2] (vfat|exfat|ntfs3) ro,nosuid,nodev' <<<"$out")" = 3 ] &&
       grep -qE '^/dev/sda3 /mnt/usb7 exfat ro,nosuid,nodev' <<<"$out" &&
       ! grep -q "^wrote usb" <<<"$out" && ! grep -q " /mnt/usb3 " <<<"$out"; then
        pass "usb: three drives mounted ro,nosuid,nodev (vfat, exfat, ntfs3) beside ARIEL-GAMES at /mnt/usb7 (exfat ro,nosuid,nodev); a write to each, ARIEL-GAMES included, refused"
    else fail "usb: the mounts: $(grep '/mnt/usb\|^wrote' <<<"$out" | tr '\n' ' ')"; fi
    # Judgement 24: the title the nokey guest wrote into ARIEL-GAMES from outside the system.
    if grep -qx "link /mnt/usb7/LIVE00001" <<<"$out" &&
       grep -qF "Drive LIVE00001" <<<"$out" && grep -q '^read {"titleId":"LIVE00001"' <<<"$out" &&
       [ -n "${live_md5:-}" ] && grep -qx "eboot $live_md5" <<<"$out"; then
        pass "usb: the title written into ARIEL-GAMES from outside (nokey guest) registered (the link /user/app/LIVE00001 -> /mnt/usb7/LIVE00001, made by the launcher at boot), listed, its param.json read and its eboot.bin equal (MD5 $live_md5)"
    else fail "usb: the ARIEL-GAMES title: $(grep 'LIVE00001\|^read\|^eboot\|^link' <<<"$out" | tr '\n' ' ' | cut -c1-400) (written: ${live_md5:-none})"; fi
    if grep -qF "[register] /mnt/usb0/homebrew/USBF00001 registered as /user/app/USBF00001" <<<"$out" &&
       grep -qF "[register] /mnt/usb1/USBX00001 registered as /user/app/USBX00001" <<<"$out" &&
       grep -qF "[register] /mnt/usb2/etaHEN/games/USBN00001 registered as /user/app/USBN00001" <<<"$out" &&
       grep -qF "Drive USBN00001" <<<"$out" && ! grep -q "USBE00001" <<<"$out"; then
        pass "usb: the launcher registers and lists the three drives' titles (homebrew/, the top level, etaHEN/games/), not the ext4 drive's"
    else fail "usb: the launcher: $(grep '^\[register\]\|^\[library\]' <<<"$out" | tr '\n' ' ')"; fi
    # The pull and plug by software, for the board in safe mode (nobody there to pull a drive):
    # the USB device's "authorized" file, 0 disconnects its interfaces (the block device leaves,
    # the same uevent as a pull), 1 probes them again (drivers/usb/core/sysfs.c authorized_store,
    # usb_deauthorize_device / usb_authorize_device in hub.c). The port is found from the mount:
    # up from the block device to the first folder with idVendor (the USB device, not its
    # interface). Guard: never the system disk's port (on the board the system is a USB drive too).
    count() { serial usb | grep -c "$1"; }
    wait_count() {   # $1 regex, $2 count to reach, $3 seconds
        local n=0; while [ "$(count "$1")" -lt "$2" ] && [ "$n" -lt "$3" ]; do sleep 1; n=$((n + 1)); done
        [ "$(count "$1")" -ge "$2" ]
    }
    usbdev="$(gssh 'up() { p="$(readlink -f "/sys/class/block/$1")"
            while [ -n "$p" ] && [ ! -f "$p/idVendor" ]; do p="${p%/*}"; done; echo "$p"; }
        d="$(grep " /mnt/usb1 " /proc/mounts | cut -d" " -f1)"; u="$(up "${d#/dev/}")"; s="$(up "$(cat /run/ariel/system-disk)")"
        if [ -n "$u" ] && [ "$u" != "$s" ] && [ -f "$u/authorized" ]; then echo "$u"; else echo "refused drive $u system $s"; fi' 2>&1)"
    rm_x='^ARIEL-USB: sd[b-z]: removed, /mnt/usb1 detached'
    add_x='^ARIEL-USB: sd[b-z]: exfat at /mnt/usb1, read only'
    if [[ "$usbdev" == /sys/devices/*/usb[0-9]*/* ]]; then
        pass "usb: the exFAT drive's USB device found from its mount: ${usbdev#/sys/devices/}"
        # Control: 1 on a device already authorized changes nothing, so a removal seen below is
        # the 0's doing and not the wait's.
        gssh "echo 1 > $usbdev/authorized"
        sleep 5
        if [ "$(count "$rm_x")" = 0 ] && gssh 'grep -q " /mnt/usb1 " /proc/mounts'; then
            pass "control: authorized=1 on an authorized drive: no removal, /mnt/usb1 still mounted"
        else fail "control: authorized=1 removed the drive: $(serial usb | grep '^ARIEL-USB: sd[b-z]' | tail -2 | tr '\n' ' ')"; fi
        gssh "echo 0 > $usbdev/authorized"
        out="$(wait_count "$rm_x" 1 60 && gssh 'echo "mounts $(grep -c " /mnt/usb" /proc/mounts) usb1 $(ls -d /mnt/usb1 2>/dev/null | wc -l)"
            cd /system/ariel && ./shell/ariel_launcher --dump /tmp/lib.ppm' 2>&1)"
        if grep -qx "mounts 3 usb1 0" <<<"$out" &&
           grep -q '^\[register\] /user/app/USBX00001: its folder /mnt/usb1/.* is gone (no eboot.bin); registration dropped' <<<"$out" &&
           grep -qF "Drive USBN00001" <<<"$out" && ! grep -qF "Drive USBX00001" <<<"$out"; then
            pass "usb: authorized=0 pulls the exFAT drive by software: /mnt/usb1 detached, its title dropped, the other two drives and ARIEL-GAMES kept"
        else fail "usb: authorized=0: $(head -1 <<<"$out"), $(count "$rm_x") removal lines, $(grep '^\[register\]' <<<"$out" | tr '\n' ' ')"; fi
        gssh "echo 1 > $usbdev/authorized"
        out="$(wait_count "$add_x" 2 60 && gssh 'grep " /mnt/usb1 " /proc/mounts
            cd /system/ariel && ./shell/ariel_launcher --dump /tmp/lib.ppm' 2>&1)"
        if grep -qE '^/dev/sd[b-z] /mnt/usb1 exfat ro,nosuid,nodev' <<<"$out" &&
           grep -qF "[register] /mnt/usb1/USBX00001 registered as /user/app/USBX00001" <<<"$out" &&
           grep -qF "Drive USBX00001" <<<"$out"; then
            pass "usb: authorized=1 plugs it back: $(serial usb | grep -o "$add_x" | tail -1 | cut -c12-), the title registered and listed again"
        else fail "usb: authorized=1: $(count "$add_x") exfat lines, $(grep '/mnt/usb1\|^\[register\]' <<<"$out" | tr '\n' ' ')"; fi
    else fail "usb: the exFAT drive's USB device: $usbdev"; fi
    removed0="$(count '^ARIEL-USB: sd[b-z]1\?: removed, /mnt/usb[0-2] detached')"
    for i in 1 2 3 4; do hmp usb "device_del u$i" >/dev/null; done
    t0=$(date +%s); n=0
    while [ "$(count '^ARIEL-USB: sd[b-z]1\?: removed, /mnt/usb[0-2] detached')" -lt $((removed0 + 3)) ] && [ "$n" -lt 60 ]; do
        sleep 1; n=$((n + 1)); done
    out="$(gssh 'echo "mounts $(grep -c " /mnt/usb[0-6] " /proc/mounts) dirs $(ls -d /mnt/usb[0-6] 2>/dev/null | wc -l) games $(grep -c " /mnt/usb7 exfat " /proc/mounts)"
        cd /system/ariel && ./shell/ariel_launcher --dump /tmp/lib.ppm; rm -f /tmp/lib.ppm' 2>&1)"
    if [ "$(count '^ARIEL-USB: sd[b-z]1\?: removed, /mnt/usb[0-2] detached')" = $((removed0 + 3)) ] &&
       grep -qx "mounts 0 dirs 0 games 1" <<<"$out"; then
        pass "usb: the three drives removed: each detached, no mount or /mnt/usb0..6 folder left, ARIEL-GAMES still at /mnt/usb7"
    else fail "usb: after the removal: $(head -1 <<<"$out"), $(serial usb | grep -c 'removed, /mnt/usb') removal lines"; fi
    if [ "$(grep -c '^\[register\] /user/app/USB[FXN]00001: its folder /mnt/usb[0-2]/.* is gone (no eboot.bin); registration dropped' <<<"$out")" = 3 ] &&
       ! grep -q "Drive USB" <<<"$out"; then
        pass "usb: the launcher drops the three registrations and lists none of the drives' titles"
    else fail "usb: the launcher after the removal: $(grep '^\[register\]\|^\[library\]' <<<"$out" | tr '\n' ' ')"; fi
    poweroff usb
    if [ "$(sums)" = "$sum1" ]; then
        pass "usb: the four drive images unchanged by the boot (read only wrote nothing, FAT32 not marked dirty)"
    else fail "usb: a drive image changed: before $sum1, after $(sums)"; fi
else
    fail "usb: not run (drive images $usb_ok) or no 'ARIEL-INIT: ready' in ${timeout} s"; stop
fi

# Judgement 18: a USB drive written for a copy (sdk/PROPOSAL-usb-sftp.md, Amendment 1, U1A, U2A):
# ariel_copy (/system/ariel/shell/ariel_copy) through usr/lib/arielos/usb-write. Boot "usbw" on the
# same system copy, five drives hot-added through QEMU's monitor, copies of judgement 11's images:
#   w-fat.img    the FAT32 drive (MBR), at /mnt/usb0
#   w-exfat.img  the exFAT drive (USBX00001 from usbprep), at /mnt/usb1
#   w-ntfs.img   the NTFS drive, at /mnt/usb2
#   w-dirty.img  the FAT32 drive with its boot sector's state byte marked dirty on the host (byte 65
#                of the partition, FAT32 since fat_length at byte 22 is 0: include/uapi/linux/
#                msdos_fs.h:108-129, fs/fat/inode.c:1671-1676; FAT_STATE_DIRTY 0x01,
#                msdos_fs.h:88), at /mnt/usb3
#   w-pull.img   the exFAT drive again, at /mnt/usb4, pulled mid-copy
# Titles made by the guest on console storage (random data): ARW00001 (4 files of 2 MiB), ARW00002
# (16 of 1 MiB), ARW00003 (a sparse 4 GiB file), ARW00004 (8 of 2 MiB). The guest's side is the
# script w-guest.sh below. Judged:
#   - ARW00001 moved out to the FAT32 drive and copied back, then the same with the exFAT drive:
#     each end ok, the console folder gone after the move, the files (path, bytes, MD5) equal on
#     the drive and back on the console (control: another title's list differs), the drive ro
#     again in /proc/mounts after each, usb-write's record gone, the boot sector's dirty mark
#     clear (read by the guest with dd iflag=direct), and clear on the host's image after the
#     drives were removed (a removal of a read-only mount writes nothing, judgement 11);
#   - ARW00003 (4 GiB) for the FAT32 drive: too-large-for-fat32, no usb-write call in the init
#     log (control: the moves above added theirs), the drive still ro;
#   - the NTFS drive: usb-write begin refused, ariel_copy's "read-only ntfs3", still ro;
#   - ARW00004 copied slowly (ARIEL_COPY_CTL=slow) to the pulled drive, held (SIGSTOP) once three
#     files are in its staging folder, the drive pulled by software (its USB device's authorized
#     0, judgement 11), the copy let go: it ends source-gone or io, no read-write mount left at
#     /mnt/usb*, usb-write's record gone.
# Controls: "usb-write 0 end" with no copy open refused (exit 1); a second begin while the first
# owner (a held ariel_copy) lives refused, the first copy then ends ok; an ariel_copy killed
# (SIGKILL) mid-copy leaves the record and the drive rw, and the next "ariel_copy sweep" takes the
# copy over (the init log's "owner <pid> gone) closed"), sweeps its staging folder, ro again;
# the FAT32 drive's device mounted by hand at /mnt/usb5 (ro, no usb-mount record) refused by
# begin, and by ariel_copy ("io 0 usb-write 5 begin: exit 1"); the dirty FAT32 drive refused by
# begin ("marked dirty", ariel_copy "io 0 usb-write 3 begin: exit 1"), still ro, its image
# unchanged. The host's mark reader is checked on w-dirty.img and on a copy of w-exfat.img with
# VOLUME_DIRTY (0x0002 of vol_flags at byte 106, fs/exfat/exfat_raw.h:17, 90-103) planted.
cat > w-guest.sh <<'GUEST'
# Judgement 18's guest side (qemu-test.sh): sh /tmp/w.sh <command> [arguments]
U=/usr/lib/arielos/usb-write
C=/system/ariel/shell/ariel_copy
pause() { sleep 0.05 2>/dev/null || sleep 1; }
field() { awk -v m="/mnt/usb$1" -v f="$2" '$2 == m { split($4, o, ","); v = (f == 4) ? o[1] : $f } END { print v }' /proc/mounts; }
case "$1" in
mk)     # $2 title, $3 files, $4 MiB each: a title on console storage
    d="/user/app/$2"; rm -rf "$d"; mkdir -p "$d/sce_sys" "$d/data" || exit 1
    echo "{\"titleId\":\"$2\",\"localizedParameters\":{\"defaultLanguage\":\"en-US\",\"en-US\":{\"titleName\":\"Write $2\"}}}" > "$d/sce_sys/param.json"
    dd if=/dev/urandom of="$d/eboot.bin" bs=1024 count=64 2>/dev/null
    i=0; while [ "$i" -lt "$3" ]; do dd if=/dev/urandom of="$d/data/f$i" bs=1048576 count="$4" 2>/dev/null; i=$((i + 1)); done
    echo "made $2 $(find "$d" -type f | wc -l) files" ;;
lst)    # $2 folder: "path bytes md5" of each file, sorted
    (cd "$2" 2>/dev/null && find . -type f | sort | while read -r f; do echo "$f $(wc -c < "$f") $(md5sum < "$f" | cut -c1-32)"; done) ;;
sig)    # $2 folder: files, bytes, the MD5 of its list
    l="$(sh "$0" lst "$2")"
    echo "$(echo "$l" | grep -c .) $(echo "$l" | awk '{ s += $2 } END { print s + 0 }') $(echo "$l" | md5sum | cut -c1-32)" ;;
state)  # $2 slot: "usb<N> <type> <ro|rw> record <0|1> mark <the dirty mark's byte, hex>"
    dev="$(field "$2" 1)"; type="$(field "$2" 3)"; at=""
    case "$type" in exfat) at=106 ;; vfat) at=65 ;; esac     # the FAT drives here are FAT32
    mark=-; [ -n "$at" ] && mark="$(dd if="$dev" bs=4096 count=1 iflag=direct 2>/dev/null | od -A n -t x1 -j "$at" -N 1 | tr -d ' \n')"
    echo "usb$2 ${type:-none} $(field "$2" 4 | grep . || echo none) record $(ls -d /run/ariel/usb-write 2>/dev/null | wc -l) mark ${mark:-?}" ;;
wl)     # usb-write's lines in the init log
    echo "wlines $(grep -c '^ARIEL-USB: usb-write' /run/ariel/init.log)" ;;
cp)     # ariel_copy's arguments: its lines ("out: ", progress left out), its stderr ("err: "), "rc <code>"
    shift; "$C" "$@" > /tmp/w.out 2> /tmp/w.err < /dev/null; r=$?
    grep -v '^progress ' /tmp/w.out | sed 's/^/out: /'; sed 's/^/err: /' /tmp/w.err; echo "rc $r" ;;
uw)     # usb-write's arguments: its stderr ("uw-err: "), "uw rc <code>"
    shift; "$U" "$@" > /dev/null 2> /tmp/w.err; r=$?; sed 's/^/uw-err: /' /tmp/w.err; echo "uw rc $r" ;;
mv)     # $2 title, $3 slot: moved out to the drive, then copied back to the console
    echo "sig before $(sh "$0" sig "/user/app/$2")"
    sh "$0" cp move "/user/app/$2" "usb$3" | sed 's/^/move /'
    echo "console after move $(ls -d "/user/app/$2" 2>/dev/null | wc -l)"
    echo "sig drive $(sh "$0" sig "/mnt/usb$3/$2")"
    sh "$0" state "$3" | sed 's/^/after move /'
    sh "$0" cp copy "/mnt/usb$3/$2" console | sed 's/^/back /'
    echo "sig back $(sh "$0" sig "/user/app/$2")"
    sh "$0" state "$3" | sed 's/^/after back /'
    echo "sig other $(sh "$0" sig /user/app/ARW00002)" ;;
live)   # $2 title, $3 its slot, $4 the slot of the second begin: the first copy held (SIGSTOP)
        # while its record names it, a second begin asked, then the first let go
    ARIEL_COPY_CTL=slow "$C" copy "/user/app/$2" "usb$3" > /tmp/l.out 2>&1 < /dev/null &
    p=$!; n=0
    # the record is written before the remount: held once both are there (the helper has ended)
    while [ "$n" -lt 1200 ] && { [ "$(cat /run/ariel/usb-write/owner 2>/dev/null)" != "$p" ] || [ "$(field "$3" 4)" != rw ]; }; do pause; n=$((n + 1)); done
    kill -STOP "$p"
    echo "held owner $(cat /run/ariel/usb-write/owner 2>/dev/null) pid $p comm $(cat "/proc/$p/comm") slot $(cat /run/ariel/usb-write/slot 2>/dev/null), $(grep -c '^end ' /tmp/l.out) end lines"
    sh "$0" state "$3" | sed 's/^/held /'
    sh "$0" uw "$4" begin | sed 's/^/second /'
    sh "$0" state "$4" | sed 's/^/second /'
    kill -CONT "$p"; wait "$p"; echo "first rc $?"; grep '^end ' /tmp/l.out | sed 's/^/first /'
    sh "$0" state "$3" | sed 's/^/first /' ;;
dead)   # $2 title, $3 slot: a slow copy killed (SIGKILL) once two files are in its staging folder
    ARIEL_COPY_CTL=slow "$C" copy "/user/app/$2" "usb$3" > /tmp/d.out 2>&1 < /dev/null &
    p=$!; n=0
    while [ "$n" -lt 1200 ] && [ "$(ls "/mnt/usb$3/.copy-$2/data" 2>/dev/null | wc -l)" -lt 2 ]; do pause; n=$((n + 1)); done
    kill -KILL "$p"; wait "$p" 2>/dev/null
    echo "killed $p: owner $(cat /run/ariel/usb-write/owner 2>/dev/null) slot $(cat /run/ariel/usb-write/slot 2>/dev/null), $(grep -c '^end ' /tmp/d.out) end lines, alive $(ls -d "/proc/$p" 2>/dev/null | wc -l)"
    sh "$0" state "$3" | sed 's/^/killed /'
    echo "left $(ls -A "/mnt/usb$3" | tr '\n' ' ')"
    sh "$0" cp sweep | sed 's/^/sweep /'
    grep "^ARIEL-USB: usb-write $3 begin: the copy on /mnt/usb$3 (owner $p gone) closed" /run/ariel/init.log | sed 's/^/taken /'
    sh "$0" state "$3" | sed 's/^/swept /'
    echo "after $(ls -A "/mnt/usb$3" | tr '\n' ' ')" ;;
hand)   # $2 slot of a drive, $3 a free slot: the drive's device mounted by hand at /mnt/usb$3
    dev="$(field "$2" 1)"
    mkdir -p "/mnt/usb$3" && mount -t vfat -o ro,nosuid,nodev,utf8 "$dev" "/mnt/usb$3" || { echo "hand mount failed"; exit 1; }
    awk -v m="/mnt/usb$3" '$2 == m' /proc/mounts | sed 's/^/hand mount /'
    echo "hand records $(grep -l "^$3\$" /run/ariel/usb/sd* 2>/dev/null | wc -l)"
    sh "$0" uw "$3" begin | sed 's/^/hand /'
    sh "$0" cp copy /user/app/ARW00004 "usb$3" | sed 's/^/hand /'
    sh "$0" state "$3" | sed 's/^/hand /'
    echo "hand staging $(ls -A "/mnt/usb$3" | grep -c '^\.copy-\|^ARW00004')"
    umount "/mnt/usb$3"; rmdir "/mnt/usb$3"; echo "hand gone $(grep -c " /mnt/usb$3 " /proc/mounts)" ;;
pull)   # $2 title, $3 slot: a slow copy held once three files are in its staging folder, the
        # drive pulled by software (its USB device's authorized 0), the copy let go
    up() { q="$(readlink -f "/sys/class/block/$1")"; while [ -n "$q" ] && [ ! -f "$q/idVendor" ]; do q="${q%/*}"; done; echo "$q"; }
    d="$(field "$3" 1)"; u="$(up "${d#/dev/}")"; s="$(up "$(cat /run/ariel/system-disk)")"
    if [ -z "$u" ] || [ "$u" = "$s" ] || [ ! -f "$u/authorized" ]; then echo "refused drive $u system $s"; exit 1; fi
    echo "device ${u#/sys/devices/}"
    ARIEL_COPY_CTL=slow "$C" copy "/user/app/$2" "usb$3" > /tmp/p.out 2> /tmp/p.err < /dev/null &
    p=$!; n=0
    while [ "$n" -lt 1200 ] && [ "$(ls "/mnt/usb$3/.copy-$2/data" 2>/dev/null | wc -l)" -lt 3 ]; do pause; n=$((n + 1)); done
    kill -STOP "$p"
    echo "held $(ls "/mnt/usb$3/.copy-$2/data" 2>/dev/null | wc -l) files, $(grep -c '^end ' /tmp/p.out) end lines, $(sh "$0" state "$3")"
    echo 0 > "$u/authorized"
    n=0; while [ "$n" -lt 60 ] && grep -q " /mnt/usb$3 " /proc/mounts; do sleep 1; n=$((n + 1)); done
    echo "pulled: /mnt/usb$3 mounted $(grep -c " /mnt/usb$3 " /proc/mounts) after $n s"
    ( n=0; while [ "$n" -lt 300 ] && [ -d "/proc/$p" ]; do sleep 1; n=$((n + 1)); done
      [ "$n" -ge 300 ] && kill -KILL "$p" ) > /dev/null 2>&1 &
    kill -CONT "$p"; wait "$p"; echo "rc $?"
    grep -v '^progress ' /tmp/p.out | sed 's/^/pull /'; sed 's/^/pull err /' /tmp/p.err
    echo "rw mounts $(awk 'index($2, "/mnt/usb") == 1 { split($4, o, ","); if (o[1] == "rw") print }' /proc/mounts | wc -l)"
    echo "record $(ls -d /run/ariel/usb-write 2>/dev/null | wc -l)"
    grep "^ARIEL-USB: usb-write $3 end: the drive is gone" /run/ariel/init.log | sed 's/^/log /' ;;
esac
GUEST
bsbyte() { od -A n -t x1 -j "$2" -N 1 "$1" | tr -d ' \n'; }   # $1 image, $2 offset: one byte, hex
setbit() {   # $1 image, $2 offset, $3 bits to set
    python3 -I - "$@" <<'PY'
import sys
p, at, bit = sys.argv[1], int(sys.argv[2]), int(sys.argv[3])
with open(p, "r+b") as f:
    f.seek(at)
    b = f.read(1)[0]
    f.seek(at)
    f.write(bytes([b | bit]))
PY
}
fat_bs=1048576   # the FAT32 drive's partition (judgement 11's MBR)
w_ok="$usb_ok"
cp fat.img w-fat.img && cp exfat.img w-exfat.img && cp ntfs.img w-ntfs.img && cp fat.img w-dirty.img &&
    cp exfat.img w-pull.img || w_ok=0
if [ "$(od -A n -t x2 -j $((fat_bs + 22)) -N 2 w-dirty.img | tr -d ' \n')" = 0000 ] &&
   [ $(( 0x$(bsbyte w-dirty.img $((fat_bs + 65))) & 1 )) = 0 ] && setbit w-dirty.img $((fat_bs + 65)) 1 &&
   [ $(( 0x$(bsbyte w-dirty.img $((fat_bs + 65))) & 1 )) = 1 ]; then
    pass "usbw: w-dirty.img planted: FAT32 (fat_length 0), its state byte 65 now $(bsbyte w-dirty.img $((fat_bs + 65))) (FAT_STATE_DIRTY)"
else fail "usbw: the dirty mark could not be planted in w-dirty.img"; w_ok=0; fi
dirty_sum0="$(sha256sum w-dirty.img | cut -d' ' -f1)"
mark_of() {   # $1 slot, $2 the state output: the dirty bit of its mark (FAT32 0x01, exFAT 0x02)
    local m; m="$(grep -o "^usb$1 [a-z0-9]* r[ow] record [01] mark [0-9a-f][0-9a-f]$" <<<"$2" | tail -1)"
    [ -n "$m" ] || { echo "?"; return; }
    case "$m" in *" exfat "*) echo $(( 0x${m##* } & 2 )) ;; *) echo $(( 0x${m##* } & 1 )) ;; esac
}
boot usbw copy.img
if [ "$w_ok" = 1 ] && wait_for usbw "ARIEL-INIT: ready" "$timeout"; then
    t0=$(date +%s); wait_for usbw "^$gave_up" 120   # the real launcher's three starts over first
    wplug() {   # $1 id, $2 image, $3 regex of the usb-mount line
        hmp usbw "drive_add 0 if=none,id=w$1,format=raw,file=$2" >/dev/null
        hmp usbw "device_add usb-storage,bus=xhci.0,drive=w$1,id=uw$1" >/dev/null
        t0=$(date +%s)
        if wait_for usbw "$3" 60; then pass "usbw: $2: $(serial usbw | grep -o "${3#^}.*" | tail -1)"
        else fail "usbw: $2: $(serial usbw | grep '^ARIEL-USB: sd[b-z]' | tail -2 | tr '\n' ' ')"; w_ok=0; fi
    }
    wplug 1 w-fat.img "^ARIEL-USB: sd[b-z]1: vfat at /mnt/usb0, read only"
    wplug 2 w-exfat.img "^ARIEL-USB: sd[b-z]: exfat at /mnt/usb1, read only"
    wplug 3 w-ntfs.img "^ARIEL-USB: sd[b-z]: ntfs3 at /mnt/usb2, read only"
    wplug 4 w-dirty.img "^ARIEL-USB: sd[b-z]1: vfat at /mnt/usb3, read only"
    wplug 5 w-pull.img "^ARIEL-USB: sd[b-z]: exfat at /mnt/usb4, read only"
    for i in $(seq 1 12); do gssh "cat > /tmp/w.sh" < w-guest.sh 2>/dev/null && break; sleep 5; done
    out="$(gssh 'sh /tmp/w.sh mk ARW00001 4 2; sh /tmp/w.sh mk ARW00002 16 1; sh /tmp/w.sh mk ARW00004 8 2
        sh /tmp/w.sh mk ARW00003 0 0 && truncate -s 4294967296 /user/app/ARW00003/big.bin && ls -ls /user/app/ARW00003/big.bin
        sh /tmp/w.sh uw 0 end; sh /tmp/w.sh state 0' 2>&1)"
    if grep -qx "made ARW00001 6 files" <<<"$out" && grep -qx "made ARW00002 18 files" <<<"$out" &&
       grep -qx "made ARW00004 10 files" <<<"$out" && grep -qE "^ *[0-9]+ .* 4294967296 .*big.bin$" <<<"$out"; then
        pass "usbw: titles on console storage: ARW00001 (6 files), ARW00002 (18), ARW00004 (10), ARW00003 with a sparse 4 GiB big.bin ($(sed -n 's/^ *\([0-9]*\) .*big\.bin$/\1/p' <<<"$out") KiB used)"
    else fail "usbw: the titles: $(tr '\n' ';' <<<"$out")"; w_ok=0; fi
    if grep -qx "uw rc 1" <<<"$out" && grep -qx "uw-err: usb-write: no copy is open on /mnt/usb0" <<<"$out" &&
       grep -qE "^usb0 vfat ro record 0 " <<<"$out"; then
        pass "control: usb-write 0 end with no copy open refused (exit 1, '$(grep -o '^uw-err: .*' <<<"$out" | cut -c9-)'), /mnt/usb0 still ro"
    else fail "control: end with no copy open: $(grep '^uw\|^usb0' <<<"$out" | tr '\n' ';')"; fi
    # The moves out and the copies back, FAT32 (slot 0) then exFAT (slot 1).
    for s in "0 vfat FAT32" "1 exfat exFAT"; do
        read -r sn sty snm <<<"$s"
        out="$(gssh "sh /tmp/w.sh mv ARW00001 $sn" 2>&1)"
        before="$(sed -n 's/^sig before //p' <<<"$out")"
        if grep -qx "move rc 0" <<<"$out" && grep -qE "^move out: end ok [0-9]+ 6$" <<<"$out" &&
           grep -qx "console after move 0" <<<"$out" && grep -qx "back rc 0" <<<"$out" &&
           grep -qE "^back out: end ok [0-9]+ 6$" <<<"$out"; then
            pass "usbw: $snm: ARW00001 moved out to /mnt/usb$sn ($(grep -o '^move out: end .*' <<<"$out" | cut -c11-)), the console's folder gone, copied back ($(grep -o '^back out: end .*' <<<"$out" | cut -c11-))"
        else fail "usbw: $snm: the move and the copy back: $(grep -v '^sig\|^after' <<<"$out" | tr '\n' ';')"; fi
        if [[ "$before" == "6 "* ]] && [ "$(sed -n 's/^sig drive //p' <<<"$out")" = "$before" ] &&
           [ "$(sed -n 's/^sig back //p' <<<"$out")" = "$before" ] && [ "$(sed -n 's/^sig other //p' <<<"$out")" != "$before" ]; then
            pass "usbw: $snm: the files equal (path, bytes, MD5) on the drive and back on the console ($(cut -d' ' -f1,2 <<<"$before" | sed 's/ / files, /') bytes); control: another title's list differs"
        else fail "usbw: $snm: the lists: $(grep '^sig' <<<"$out" | tr '\n' ';')"; fi
        if grep -qE "^after move usb$sn $sty ro record 0 mark " <<<"$out" && grep -qE "^after back usb$sn $sty ro record 0 mark " <<<"$out" &&
           [ "$(mark_of "$sn" "$(sed -n 's/^after move //p' <<<"$out")")" = 0 ] && [ "$(mark_of "$sn" "$(sed -n 's/^after back //p' <<<"$out")")" = 0 ]; then
            pass "usbw: $snm: /mnt/usb$sn ro again after the move and after the copy back, usb-write's record gone, the boot sector's dirty mark clear ($(grep -o '^after move .*' <<<"$out" | cut -c12-))"
        else fail "usbw: $snm: after: $(grep '^after' <<<"$out" | tr '\n' ';')"; fi
    done
    # 4 GiB for FAT32.
    out="$(gssh 'sh /tmp/w.sh wl; sh /tmp/w.sh cp copy /user/app/ARW00003 usb0; sh /tmp/w.sh wl; sh /tmp/w.sh state 0
        echo "on drive $(ls -A /mnt/usb0 | grep -c "ARW00003")"' 2>&1)"
    w0="$(grep -m1 -o '^wlines [0-9]*' <<<"$out" | cut -d' ' -f2)"; w1="$(grep -o '^wlines [0-9]*' <<<"$out" | tail -1 | cut -d' ' -f2)"
    if grep -qx "out: end too-large-for-fat32 big.bin" <<<"$out" && grep -qx "rc 1" <<<"$out" &&
       [ -n "$w0" ] && [ "$w0" -ge 4 ] && [ "$w0" = "$w1" ] && grep -qE "^usb0 vfat ro record 0 " <<<"$out" && grep -qx "on drive 0" <<<"$out"; then
        pass "usbw: a 4 GiB file for the FAT32 drive refused (end too-large-for-fat32 big.bin), no usb-write call (its init-log lines stay $w0; control: the moves made them), /mnt/usb0 still ro"
    else fail "usbw: 4 GiB for FAT32: $(tr '\n' ';' <<<"$out")"; fi
    # NTFS.
    out="$(gssh 'sh /tmp/w.sh uw 2 begin; sh /tmp/w.sh cp copy /user/app/ARW00001 usb2; sh /tmp/w.sh state 2' 2>&1)"
    if grep -qx "uw rc 1" <<<"$out" && grep -qx "uw-err: usb-write: /mnt/usb2 is ntfs3: only exFAT and FAT are written" <<<"$out" &&
       grep -qx "out: end read-only ntfs3" <<<"$out" && grep -qE "^usb2 ntfs3 ro record 0 " <<<"$out"; then
        pass "usbw: NTFS: usb-write 2 begin refused ('$(grep -o '^uw-err: .*' <<<"$out" | cut -c20-)'), ariel_copy ends read-only ntfs3, /mnt/usb2 still ro"
    else fail "usbw: NTFS: $(tr '\n' ';' <<<"$out")"; fi
    # Control: a second begin while the first owner lives.
    out="$(gssh 'sh /tmp/w.sh live ARW00002 0 1' 2>&1)"
    p="$(sed -n 's/^held owner \([0-9]*\) pid \1 comm ariel_copy slot 0, 0 end lines$/\1/p' <<<"$out")"
    if [ -n "$p" ] && grep -qE "^held usb0 vfat rw record 1 " <<<"$out" && grep -qx "second uw rc 1" <<<"$out" &&
       grep -qx "second uw-err: usb-write: a copy is already open on /mnt/usb0 (ariel_copy $p)" <<<"$out" &&
       grep -qE "^second usb1 exfat ro record 1 " <<<"$out" && grep -qx "first rc 0" <<<"$out" &&
       grep -qE "^first end ok [0-9]+ 18$" <<<"$out" && grep -qE "^first usb0 vfat ro record 0 " <<<"$out"; then
        pass "control: a second begin (slot 1) while the first owner lives (ariel_copy $p held on /mnt/usb0, rw) refused, /mnt/usb1 still ro; the first copy then ends ok, /mnt/usb0 ro, the record gone"
    else fail "control: the second begin: $(tr '\n' ';' <<<"$out")"; fi
    # Control: a dead owner's open copy taken over (by the next ariel_copy, its sweep).
    out="$(gssh 'sh /tmp/w.sh dead ARW00002 1' 2>&1)"
    p="$(sed -n 's/^killed \([0-9]*\): owner \1 slot 1, 0 end lines, alive 0$/\1/p' <<<"$out")"
    if [ -n "$p" ] && grep -qE "^killed usb1 exfat rw record 1 " <<<"$out" && grep -q "^left .*\.copy-ARW00002 " <<<"$out"; then
        pass "usbw: ariel_copy $p killed (SIGKILL) mid-copy: its record kept, /mnt/usb1 rw, .copy-ARW00002 left"
    else fail "usbw: the killed copy: $(tr '\n' ';' <<<"$out")"; fi
    if [ -n "$p" ] && grep -qx "sweep rc 0" <<<"$out" && grep -qx "sweep out: swept /mnt/usb1/.copy-ARW00002" <<<"$out" &&
       grep -qx "sweep out: end ok 0 0" <<<"$out" && grep -q "^taken ARIEL-USB: usb-write 1 begin: the copy on /mnt/usb1 (owner $p gone) closed" <<<"$out" &&
       grep -qE "^swept usb1 exfat ro record 0 " <<<"$out" && [ "$(mark_of 1 "$(sed -n 's/^swept //p' <<<"$out")")" = 0 ] &&
       ! grep -q "^after .*\.copy-" <<<"$out"; then
        pass "control: the dead owner's copy taken over by ariel_copy sweep ('usb-write 1 begin: the copy on /mnt/usb1 (owner $p gone) closed'), its staging folder swept, ro again, the record gone, the mark clear"
    else fail "control: the take-over: $(grep -v '^killed\|^left' <<<"$out" | tr '\n' ';')"; fi
    # Control: a folder mounted by hand (the FAT32 drive's device at /mnt/usb5).
    out="$(gssh 'sh /tmp/w.sh hand 0 5' 2>&1)"
    if grep -qE "^hand mount /dev/sd[b-z]1 /mnt/usb5 vfat ro," <<<"$out" && grep -qx "hand records 0" <<<"$out" &&
       grep -qx "hand uw rc 1" <<<"$out" && grep -qE "^hand uw-err: usb-write: /mnt/usb5 \(/dev/sd[b-z]1\) is not a drive usb-mount mounted$" <<<"$out" &&
       grep -qx "hand out: end io 0 usb-write 5 begin: exit 1" <<<"$out" && grep -qE "^hand usb5 vfat ro record 0 " <<<"$out" &&
       grep -qx "hand staging 0" <<<"$out" && grep -qx "hand gone 0" <<<"$out"; then
        pass "control: the FAT32 drive's device mounted by hand at /mnt/usb5 (ro, no usb-mount record): begin refused ('$(grep -o '^hand uw-err: .*' <<<"$out" | cut -c25-)'), ariel_copy ends io 0 usb-write 5 begin: exit 1, still ro"
    else fail "control: the hand mount: $(tr '\n' ';' <<<"$out")"; fi
    # Control: the dirty FAT32 drive (U2A).
    out="$(gssh 'sh /tmp/w.sh state 3; sh /tmp/w.sh uw 3 begin; sh /tmp/w.sh cp copy /user/app/ARW00001 usb3; sh /tmp/w.sh state 3
        echo "on drive $(ls -A /mnt/usb3 | grep -c "ARW00001\|^\.copy-")"' 2>&1)"
    if grep -qE "^usb3 vfat ro record 0 mark [0-9a-f]*[13579bdf]$" <<<"$out" && grep -qx "uw rc 1" <<<"$out" &&
       grep -qE "^uw-err: usb-write: /mnt/usb3 \(sd[b-z]1\) is marked dirty: check the drive on a PC first$" <<<"$out" &&
       grep -qx "out: end io 0 usb-write 3 begin: exit 1" <<<"$out" && grep -qE "^err: usb-write: /mnt/usb3 .* is marked dirty" <<<"$out" &&
       grep -qx "rc 1" <<<"$out" && [ "$(grep -cE '^usb3 vfat ro record 0 ' <<<"$out")" = 2 ] && grep -qx "on drive 0" <<<"$out"; then
        pass "control: the FAT32 drive marked dirty refused by begin ('$(grep -o '^uw-err: .*' <<<"$out" | cut -c20-)'), ariel_copy ends io 0 usb-write 3 begin: exit 1, still ro, nothing written"
    else fail "control: the dirty FAT32 drive: $(tr '\n' ';' <<<"$out")"; fi
    # The pull mid-copy.
    out="$(gssh 'sh /tmp/w.sh pull ARW00004 4' 2>&1)"
    if grep -qE "^held [3-9] files, 0 end lines, usb4 exfat rw record 1 " <<<"$out" && grep -qE "^pulled: /mnt/usb4 mounted 0 after [0-9]+ s$" <<<"$out" &&
       grep -qx "rc 1" <<<"$out" && grep -qE "^pull end (source-gone|io [0-9]+ .+)$" <<<"$out" &&
       grep -qx "rw mounts 0" <<<"$out" && grep -qx "record 0" <<<"$out" &&
       grep -q "^log ARIEL-USB: usb-write 4 end: the drive is gone" <<<"$out"; then
        pass "usbw: the exFAT drive pulled mid-copy (authorized 0, $(grep -o '^held [0-9]* files' <<<"$out" | cut -c6-) in staging): the copy ends '$(grep -o '^pull end .*' <<<"$out" | cut -c6-)', no rw mount at /mnt/usb*, the record gone ('usb-write 4 end: the drive is gone')"
    else fail "usbw: the pull mid-copy: $(tr '\n' ';' <<<"$out")"; fi
    # Judgement 26: the error report saved on ARIEL-GAMES (sdk/PROPOSAL-error-reports.md step 3).
    # In the same boot, the drives of judgement 18 still in, every window closed. The guest's side
    # is er-guest.sh below; ariel_report (/system/ariel/shell/ariel_report) opens its own window
    # through usb-write (--usb 7: ARIEL-GAMES, the system disk's games partition at /mnt/usb7), so
    # usb-write records ariel_report as the owner, as it records ariel_copy. A fake failed run:
    # /tmp/er/launcher.log (an older run's line, the offset, then the run: ariel-run's stamp line,
    # its start, a [trap] line, its end), a title folder with sce_sys/param.json and an eboot.bin,
    # a stop dump of the fake pid 64001 (stop.txt, dcb-0.txt, a .bin), and the guest's own
    # /run/ariel/init.log, which holds QEMU's 10.0.2.15 (judgement 6's lease lines). Judged:
    #   - ariel_report --usb 7 --out-dir /mnt/usb7/ARIEL-REPORTS (the launcher's call in step 4) exit
    #     0, "saved <zip> <bytes>"; the zip named AR-201_ERPT00001_<UTC yyyymmdd-hhmmss>.zip in
    #     ARIEL-REPORTS, nothing else there (no tmp); usb-write's begin and end lines in init.log;
    #     /mnt/usb7 ro again, the record gone, exFAT's VOLUME_DIRTY (0x0002 of vol_flags at byte 106,
    #     fs/exfat/exfat_raw.h:17, 90-103) clear (read with dd iflag=direct);
    #   - the zip copied to the host and read by Python's zipfile: testzip clean, the entries exactly
    #     report.txt, run.log, init.log, kernel.log, system.txt, stop/stop.txt, stop/dcb-0.txt under
    #     the zip's own name, no .bin; report.txt names the code and the title id (ERPT00001) and the
    #     param.json's name; run.log holds the [trap] line and not the older run's; 10.0.2.15 in no
    #     entry while the guest's init.log holds it (the privacy pass on a real init.log; "<ip>" in
    #     init.log);
    #   - the launcher's scan (ariel_launcher --dump) lists no ARIEL-REPORTS and makes no
    #     /user/app/ARIEL-REPORTS, while the same scan lists LIVE00001 from the same partition;
    #   - the owner rule: an ariel_report held (SIGSTOP, from a stand-in helper that stops its caller
    #     and then execs the real usb-write, so the record still names ariel_report) inside its window:
    #     a second begin (/mnt/usb0) refused, "a copy is already open on /mnt/usb7 (ariel_report
    #     <pid>)", /mnt/usb0 still ro, /mnt/usb7 rw; let go, it ends saved, ro, clean; held and killed
    #     (SIGKILL), its window is taken over by the next begin ("owner <pid> gone) closed").
    # Control: a copy of usb-write with the owner check of before this step (only ariel_copy alive)
    # takes the window of a held, living ariel_report over: the second begin exits 0 with the
    # take-over line, where the real usb-write refused. The copy differs in that one line.
    cat > er-guest.sh <<'GUEST'
# Judgement 26's guest side (qemu-test.sh): sh /tmp/er.sh <command> [arguments]
U=/usr/lib/arielos/usb-write
R=/system/ariel/shell/ariel_report
D=/mnt/usb7/ARIEL-REPORTS
SD=/system_data/priv/ariel/stop-dumps/64001-20261219T120000Z
pause() { sleep 0.05 2>/dev/null || sleep 1; }
field() { awk -v m="/mnt/usb$1" -v f="$2" '$2 == m { split($4, o, ","); v = (f == 4) ? o[1] : $f } END { print v }' /proc/mounts; }
state() {   # $1 slot: "usb<N> <type> <ro|rw> record <0|1> owner <pid|-> mark <the dirty mark's byte>"
    dev="$(field "$1" 1)"; type="$(field "$1" 3)"; at=""
    case "$type" in exfat) at=106 ;; vfat) at=65 ;; esac     # the FAT drive here is FAT32
    mark=-; [ -n "$at" ] && mark="$(dd if="$dev" bs=4096 count=1 iflag=direct 2>/dev/null | od -A n -t x1 -j "$at" -N 1 | tr -d ' \n')"
    echo "usb$1 ${type:-none} $(field "$1" 4 | grep . || echo none) record $(ls -d /run/ariel/usb-write 2>/dev/null | wc -l) owner $(cat /run/ariel/usb-write/owner 2>/dev/null || echo -) mark ${mark:-?}"
}
rep() {     # ariel_report for the fake run (exec: run it in a subshell), its own options first
    exec "$R" "$@" --usb 7 --out-dir "$D" --code AR-201 --summary "A missing import" --subject "libSceNet sceNetSocket" \
        --detail "[trap] the title called libSceNet:Mv1zUObHvXI sceNetSocket from eboot.bin+0x1234; nothing provides it yet" \
        --title-id ERPT00001 --title-dir /tmp/er/ERPT00001 --log /tmp/er/launcher.log --log-offset "$(cat /tmp/er/offset)" \
        --pid 64001 --ran-from /user/app
}
case "$1" in
mk)     # the fake failed run
    rm -rf /tmp/er "$SD"; mkdir -p /tmp/er/ERPT00001/sce_sys "$SD" || exit 1
    echo '{"titleId":"ERPT00001","contentId":"XX0000-ERPT00001_00-0000000000000000","contentVersion":"01.000.000","localizedParameters":{"defaultLanguage":"en-US","en-US":{"titleName":"Report ERPT00001"}}}' > /tmp/er/ERPT00001/sce_sys/param.json
    dd if=/dev/urandom of=/tmp/er/ERPT00001/eboot.bin bs=1024 count=4 2>/dev/null
    echo "[title] OLD-RUN an older run's line" > /tmp/er/launcher.log
    wc -c < /tmp/er/launcher.log | tr -d ' ' > /tmp/er/offset
    { echo "[ariel] image $(head -n 1 /etc/arielos-commit 2>/dev/null), ariel-run qemu-test"
      echo '[title] Report ERPT00001: starting "ariel-run /user/app/ERPT00001"'
      echo "[trap] the title called libSceNet:Mv1zUObHvXI sceNetSocket from eboot.bin+0x1234; nothing provides it yet (AR-201)"
      echo "[title] Report ERPT00001: ended AR-201"; } >> /tmp/er/launcher.log
    echo "STOP-SAMPLE a fence not signalled in 2 s" > "$SD/stop.txt"
    echo "DCB-SAMPLE load 0 0x100000 64" > "$SD/dcb-0.txt"
    dd if=/dev/urandom of="$SD/dcb-0-100000.bin" bs=1024 count=4 2>/dev/null
    echo "made $(find /tmp/er "$SD" -type f | wc -l) files, offset $(cat /tmp/er/offset)"
    echo "ip in init.log $(grep -c '10\.0\.2\.15' /run/ariel/init.log)"
    echo "reports folder $(ls -d "$D" 2>/dev/null | wc -l)"
    state 7 | sed 's/^/before /' ;;
save)   # the save as the launcher will start it
    ( rep ) > /tmp/er.out 2> /tmp/er.err < /dev/null; r=$?
    sed 's/^/out: /' /tmp/er.out; sed 's/^/err: /' /tmp/er.err; echo "rc $r"
    state 7 | sed 's/^/after /'
    echo "files $(ls -A "$D" | tr '\n' ' ')"
    grep '^ARIEL-USB: usb-write 7 ' /run/ariel/init.log | tail -n 2 | sed 's/^/log /' ;;
old)    # a copy of usb-write with the owner check of before step 3
    sed 's/^\( *\)ariel_copy|ariel_report)$/\1ariel_copy)/' "$U" > /tmp/usb-write-old; chmod 755 /tmp/usb-write-old
    echo "old lines $(wc -l < /tmp/usb-write-old) real $(wc -l < "$U") real-case $(grep -c '^ *ariel_copy|ariel_report)$' "$U") old-case $(grep -c '^ *ariel_copy)$' /tmp/usb-write-old) same $(grep -vxFf "$U" /tmp/usb-write-old | wc -l)" ;;
hold)   # $2 the program of the second begin, $3 live|dead|ctl: an ariel_report held (SIGSTOP) in
        # its window on /mnt/usb7 by a stand-in helper that stops its caller, then execs usb-write
    printf '%s\n' '#!/bin/sh' '[ "$2" = begin ] && kill -STOP "$PPID"' 'exec /usr/lib/arielos/usb-write "$@"' > /tmp/uw-hold
    chmod 755 /tmp/uw-hold
    ( rep --usb-write /tmp/uw-hold ) > /tmp/h.out 2> /tmp/h.err < /dev/null &
    p=$!; n=0
    while [ "$n" -lt 1200 ] && { [ "$(cat /run/ariel/usb-write/owner 2>/dev/null)" != "$p" ] || [ "$(field 7 4)" != rw ] ||
                                  [ "$(awk '{ print $3 }' "/proc/$p/stat" 2>/dev/null)" != T ]; }; do pause; n=$((n + 1)); done
    echo "held owner $(cat /run/ariel/usb-write/owner 2>/dev/null) pid $p comm $(cat "/proc/$p/comm") state $(awk '{ print $3 }' "/proc/$p/stat")"
    state 7 | sed 's/^/held /'
    if [ "$3" = dead ]; then kill -KILL "$p"; wait "$p" 2>/dev/null; echo "killed alive $(ls -d "/proc/$p" 2>/dev/null | wc -l)"; fi
    "$2" 0 begin > /dev/null 2> /tmp/h2.err; r=$?
    sed 's/^/second uw-err: /' /tmp/h2.err; echo "second uw rc $r"
    state 0 | sed 's/^/second /'; state 7 | sed 's/^/second /'
    grep "^ARIEL-USB: usb-write 0 begin: the copy on /mnt/usb7 (owner $p gone) closed" /run/ariel/init.log | sed 's/^/taken /'
    if [ "$r" = 0 ]; then "$2" 0 end > /dev/null 2>&1; echo "second end rc $?"; state 0 | sed 's/^/closed /'; fi
    if [ "$3" = live ]; then
        kill -CONT "$p"; wait "$p"; echo "first rc $?"; sed 's/^/first out: /' /tmp/h.out; sed 's/^/first err: /' /tmp/h.err
    elif [ -d "/proc/$p" ]; then
        kill -KILL "$p"; wait "$p" 2>/dev/null; echo "stopped alive $(ls -d "/proc/$p" 2>/dev/null | wc -l)"
    fi
    state 7 | sed 's/^/end /'; state 0 | sed 's/^/end /'
    echo "end files $(ls -A "$D" | tr '\n' ' ')" ;;
scan)   # the launcher's scan, the folder a title?
    cd /system/ariel && ./shell/ariel_launcher --dump /tmp/er.ppm > /tmp/scan.out 2>&1
    echo "scan reports $(grep -c 'ARIEL-REPORTS' /tmp/scan.out) live $(grep -c 'LIVE00001' /tmp/scan.out) link $(ls -d /user/app/ARIEL-REPORTS 2>/dev/null | wc -l)"
    grep '^\[library\]\|^\[register\]' /tmp/scan.out | sed 's/^/scan /' ;;
clean)
    rm -rf /tmp/er "$SD" /tmp/uw-hold /tmp/usb-write-old /tmp/er.ppm; echo "cleaned $(ls -d /tmp/er "$SD" 2>/dev/null | wc -l)" ;;
esac
GUEST
    for i in $(seq 1 12); do gssh "cat > /tmp/er.sh" < er-guest.sh 2>/dev/null && break; sleep 5; done
    er_mark() {   # $1 a state line: 0 when exFAT's VOLUME_DIRTY is clear
        local m; m="$(sed -n 's/^.* exfat ro record 0 owner - mark \([0-9a-f][0-9a-f]\)$/\1/p' <<<"$1")"
        [ -n "$m" ] && [ $(( 0x$m & 2 )) = 0 ]
    }
    out="$(gssh 'sh /tmp/er.sh mk; sh /tmp/er.sh save' 2>&1)"
    er_ip="$(sed -n 's/^ip in init.log //p' <<<"$out")"
    zname="$(sed -n 's|^out: saved /mnt/usb7/ARIEL-REPORTS/\(AR-201_ERPT00001_[0-9]\{8\}-[0-9]\{6\}\.zip\) [0-9]*$|\1|p' <<<"$out")"
    if grep -qE "^made 7 files, offset [1-9][0-9]*$" <<<"$out" && grep -qx "reports folder 0" <<<"$out" &&
       grep -qE "^before usb7 exfat ro record 0 owner - " <<<"$out"; then
        pass "er: the fake failed run (launcher.log, the run from byte $(sed -n 's/^made 7 files, offset //p' <<<"$out"); a title folder; a stop dump of pid 64001 with a .bin); no ARIEL-REPORTS yet, /mnt/usb7 ro"
    else fail "er: the fake run: $(grep -v '^out\|^err\|^after\|^log\|^files' <<<"$out" | tr '\n' ';')"; fi
    if grep -qx "rc 0" <<<"$out" && [ -n "$zname" ] && grep -qx "files $zname " <<<"$out" && ! grep -q '^err: ' <<<"$out" &&
       grep -qE "^log ARIEL-USB: usb-write 7 begin: exfat /dev/sd[a-z]3 read-write$" <<<"$out" &&
       grep -qE "^log ARIEL-USB: usb-write 7 end: exfat /dev/sd[a-z]3 read only, clean$" <<<"$out"; then
        pass "er: ariel_report --usb 7 --out-dir /mnt/usb7/ARIEL-REPORTS: exit 0, ARIEL-REPORTS made holding only $zname, usb-write 7 begin and end in init.log"
    else fail "er: the save: $(grep '^out\|^err\|^rc\|^files\|^log' <<<"$out" | tr '\n' ';')"; fi
    a7="$(grep '^after usb7 ' <<<"$out" | cut -c7-)"
    if [[ "$a7" == "usb7 exfat ro record 0 owner - mark "* ]] && er_mark "$a7"; then
        pass "er: after the save /mnt/usb7 ro again, usb-write's record gone, VOLUME_DIRTY clear ($a7)"
    else fail "er: after the save: '$a7'"; fi
    rm -f er-report.zip
    if [ -n "$zname" ]; then gssh "cat /mnt/usb7/ARIEL-REPORTS/$zname" > er-report.zip 2>/dev/null; fi
    zout="$(python3 -I - er-report.zip "${zname%.zip}" <<'PY' 2>&1
import sys, zipfile
p, f = sys.argv[1], sys.argv[2]
z = zipfile.ZipFile(p)
bad = z.testzip()
names = sorted(z.namelist())
want = sorted(f + "/" + n for n in ("report.txt", "run.log", "init.log", "kernel.log", "system.txt", "stop/stop.txt", "stop/dcb-0.txt"))
rep = z.read(f + "/report.txt").decode("utf-8", "replace")
run = z.read(f + "/run.log").decode("utf-8", "replace")
init = z.read(f + "/init.log").decode("utf-8", "replace")
ip = [n for n in names if b"10.0.2.15" in z.read(n)]
print("testzip", bad)
print("names", "ok" if names == want else "differ: " + " ".join(names))
print("bin", sum(n.endswith(".bin") for n in names))
print("report", int("code: AR-201" in rep), int("title id: ERPT00001\n" in rep), int("title name: Report ERPT00001" in rep),
      int("stop/: /system_data/priv/ariel/stop-dumps/64001-20261219T120000Z" in rep))
print("run", int("[trap] the title called libSceNet:Mv1zUObHvXI" in run), int("OLD-RUN" in run))
print("ip", len(ip), " ".join(ip))
print("marker", int("<ip>" in init))
print("entries", len(names), "bytes", sum(i.file_size for i in z.infolist()))
PY
)"
    if [ -n "$er_ip" ] && [ "$er_ip" -gt 0 ] && grep -qx "testzip None" <<<"$zout" && grep -qx "names ok" <<<"$zout" &&
       grep -qx "bin 0" <<<"$zout" && grep -qx "report 1 1 1 1" <<<"$zout" && grep -qx "run 1 0" <<<"$zout" &&
       grep -qx "ip 0 " <<<"$zout" && grep -qx "marker 1" <<<"$zout"; then
        pass "er: the zip on the host ($(stat -c %s er-report.zip) bytes): testzip clean, the 7 entries under ${zname%.zip}/, no .bin, report.txt names AR-201, ERPT00001 and its param.json name, run.log the [trap] line and not the older run, 10.0.2.15 in no entry (the guest's init.log holds it $er_ip times; '<ip>' in the zip's init.log)"
    else fail "er: the zip on the host (ip lines in the guest's init.log '$er_ip'): $(tr '\n' ';' <<<"$zout" | cut -c1-600)"; fi
    out="$(gssh 'sh /tmp/er.sh scan' 2>&1)"
    if grep -qE "^scan reports 0 live [1-9][0-9]* link 0$" <<<"$out"; then
        pass "er: the launcher's scan lists no ARIEL-REPORTS and links none into /user/app, while it lists LIVE00001 from the same partition"
    else fail "er: the scan: $(tr '\n' ';' <<<"$out" | cut -c1-500)"; fi
    # The owner rule (U1A with ariel_report): a held, living ariel_report keeps its window.
    out="$(gssh 'sh /tmp/er.sh hold /usr/lib/arielos/usb-write live' 2>&1)"
    p="$(sed -n 's/^held owner \([0-9]*\) pid \1 comm ariel_report state T$/\1/p' <<<"$out")"
    if [ -n "$p" ] && grep -qE "^held usb7 exfat rw record 1 owner $p " <<<"$out" && grep -qx "second uw rc 1" <<<"$out" &&
       grep -qx "second uw-err: usb-write: a copy is already open on /mnt/usb7 (ariel_report $p)" <<<"$out" &&
       grep -qE "^second usb0 vfat ro record 1 owner $p " <<<"$out" && grep -qE "^second usb7 exfat rw record 1 owner $p " <<<"$out" &&
       ! grep -q "^taken " <<<"$out"; then
        pass "er: a second begin (/mnt/usb0) while ariel_report $p is held in its window refused ('a copy is already open on /mnt/usb7 (ariel_report $p)'), /mnt/usb0 still ro, /mnt/usb7 still rw and its record"
    else fail "er: the held ariel_report: $(tr '\n' ';' <<<"$out" | cut -c1-700)"; fi
    e7="$(grep '^end usb7 ' <<<"$out" | cut -c5-)"
    if [ -n "$p" ] && grep -qx "first rc 0" <<<"$out" && grep -qE "^first out: saved /mnt/usb7/ARIEL-REPORTS/AR-201_ERPT00001_[0-9]{8}-[0-9]{6}\.zip [0-9]+$" <<<"$out" &&
       ! grep -q "^first err: " <<<"$out" && [[ "$e7" == "usb7 exfat ro record 0 owner - mark "* ]] && er_mark "$e7"; then
        pass "er: ariel_report $p let go: saved, /mnt/usb7 ro again, the record gone, VOLUME_DIRTY clear"
    else fail "er: the held ariel_report let go: $(grep '^first\|^end' <<<"$out" | tr '\n' ';')"; fi
    out="$(gssh 'sh /tmp/er.sh hold /usr/lib/arielos/usb-write dead' 2>&1)"
    p="$(sed -n 's/^held owner \([0-9]*\) pid \1 comm ariel_report state T$/\1/p' <<<"$out")"
    if [ -n "$p" ] && grep -qx "killed alive 0" <<<"$out" && grep -qx "second uw rc 0" <<<"$out" &&
       grep -q "^taken ARIEL-USB: usb-write 0 begin: the copy on /mnt/usb7 (owner $p gone) closed" <<<"$out" &&
       grep -qE "^second usb0 vfat rw record 1 " <<<"$out" && grep -qx "second end rc 0" <<<"$out" &&
       grep -qE "^end usb7 exfat ro record 0 owner - " <<<"$out" && grep -qE "^end usb0 vfat ro record 0 owner - " <<<"$out" &&
       er_mark "$(grep '^end usb7 ' <<<"$out" | cut -c5-)"; then
        pass "er: an ariel_report killed (SIGKILL) in its window: the next begin takes it over ('owner $p gone) closed'), /mnt/usb7 ro and clean, /mnt/usb0 ro after its end"
    else fail "er: the killed ariel_report: $(tr '\n' ';' <<<"$out" | cut -c1-700)"; fi
    # Control: the owner check of before this step (only ariel_copy alive) takes a living
    # ariel_report's window over.
    out="$(gssh 'sh /tmp/er.sh old; sh /tmp/er.sh hold /tmp/usb-write-old ctl' 2>&1)"
    p="$(sed -n 's/^held owner \([0-9]*\) pid \1 comm ariel_report state T$/\1/p' <<<"$out")"
    ol="$(grep -o '^old lines .*' <<<"$out")"
    if [ -n "$p" ] && [[ "$ol" =~ ^old\ lines\ ([0-9]+)\ real\ ([0-9]+)\ real-case\ 1\ old-case\ 1\ same\ 1$ ]] &&
       [ "${BASH_REMATCH[1]}" = "${BASH_REMATCH[2]}" ] && grep -qE "^held usb7 exfat rw record 1 owner $p " <<<"$out" &&
       grep -qx "second uw rc 0" <<<"$out" && grep -q "^taken ARIEL-USB: usb-write 0 begin: the copy on /mnt/usb7 (owner $p gone) closed" <<<"$out" &&
       grep -qE "^second usb7 exfat ro " <<<"$out" && grep -qx "second end rc 0" <<<"$out" && grep -qx "stopped alive 0" <<<"$out" &&
       grep -qE "^end usb7 exfat ro record 0 owner - " <<<"$out" && grep -qE "^end usb0 vfat ro record 0 owner - " <<<"$out"; then
        pass "control: usb-write with the old owner check (one line: only ariel_copy alive) takes the window of ariel_report $p, alive and held, over ('owner $p gone) closed', /mnt/usb7 made ro under it), where the real one refused"
    else fail "control: the old owner check: $(tr '\n' ';' <<<"$out" | cut -c1-700)"; fi
    out="$(gssh 'sh /tmp/er.sh clean' 2>&1)"
    grep -qx "cleaned 0" <<<"$out" || fail "er: the clean-up: $out"
    # The drives removed (read-only mounts: the removal writes nothing), the titles gone.
    gone0="$(serial usbw | grep -c '^ARIEL-USB: sd[b-z]1\?: removed, /mnt/usb[0-9] detached')"
    for i in 1 2 3 4 5; do hmp usbw "device_del uw$i" >/dev/null; done
    n=0; while [ "$(serial usbw | grep -c '^ARIEL-USB: sd[b-z]1\?: removed, /mnt/usb[0-9] detached')" -lt $((gone0 + 4)) ] && [ "$n" -lt 60 ]; do
        sleep 1; n=$((n + 1)); done
    out="$(gssh 'rm -rf /user/app/ARW0000[1-4]; echo "mounts $(grep -c " /mnt/usb[0-6] " /proc/mounts)"' 2>&1)"
    grep -qx "mounts 0" <<<"$out" || fail "usbw: after the removal: $out"
    poweroff usbw
    m_fat="$(bsbyte w-fat.img $((fat_bs + 65)))"; m_ex="$(bsbyte w-exfat.img 106)"
    cp w-exfat.img w-exdirty.img && setbit w-exdirty.img 106 2
    if [ -n "$m_fat" ] && [ $(( 0x$m_fat & 1 )) = 0 ] && [ -n "$m_ex" ] && [ $(( 0x$m_ex & 2 )) = 0 ] &&
       [ $(( 0x$(bsbyte w-dirty.img $((fat_bs + 65))) & 1 )) = 1 ] && [ $(( 0x$(bsbyte w-exdirty.img 106) & 2 )) = 2 ]; then
        pass "usbw: on the host after the boot: w-fat.img's state byte $m_fat and w-exfat.img's vol_flags $m_ex, no dirty mark; control: the same reader sees w-dirty.img's and a planted VOLUME_DIRTY"
    else fail "usbw: the host's marks: FAT32 '$m_fat', exFAT '$m_ex', w-dirty '$(bsbyte w-dirty.img $((fat_bs + 65)))', planted '$(bsbyte w-exdirty.img 106)'"; fi
    if [ "$(sha256sum w-dirty.img | cut -d' ' -f1)" = "$dirty_sum0" ]; then
        pass "control: w-dirty.img byte for byte unchanged by the boot (never remounted read-write)"
    else fail "control: w-dirty.img changed during the boot"; fi
    echo "note: w-pull.img's vol_flags after the pull: $(bsbyte w-pull.img 106) (the proposal's U3: a pull during a write leaves the mark; not judged)"
else
    fail "usbw: not run (drive images $w_ok) or no 'ARIEL-INIT: ready' in ${timeout} s"; stop
fi

# Judgement 16:the board's NVMe SSD (sdk/PROPOSAL-nvme-games.md steps 1 and 3). An emulated NVMe
# disk (QEMU's -device nvme) whose GPT (os/image/nvme-disk.py) holds FAT labelled ARIELBOOT, ext4
# labelled ARIEL-DATA and, in Bazzite's place, a btrfs volume shaped like Bazzite's.
#
# The stand-ins of Bazzite's volume (step 3): three btrfs volumes labelled bazzite made by the
# builder's mkfs.btrfs (btrfs-progs 6.2, os/docker/Dockerfile), filled in a preparation boot
# "btrfsprep" by the guest's own btrfs driver, mounted read-write with compress=zstd:1 (Bazzite's
# fstab option): the subvolumes root, home and var (made by os/image/btrfs-subvol.c, built static
# here: the image has no btrfs-progs), a 0700 home folder owned by uid 1000, and
#   bza.img  home/ariel/ARLA00001 (sce_sys/param.json, a 1 MiB eboot.bin of zeros), uid 1000
#   bzb.img  no ariel folder
#   bzc.img  home/ariel/ARLC00001
# bza on an emulated NVMe disk in that boot, so its write counter is seen moving (a control), and
# its first boot answer judged: "ext1 none (no btrfs volume with a home subvolume on NVMe:
# nvme0n1)" (the fresh volume has no home). bzb and bzc on virtio. bza is then copied into the
# GPT disk's third partition. Known difference from the board's volume: no block_group_tree
# (btrfs-progs 6.2 cannot make it; the features are printed).
#
# Boot "nvme", a fresh copy (a first boot, so the grow runs) with the NVMe beside it: the system
# takes its own USB disk (disk ok on sda, grown sda2), ARIEL-NVME names both labels as refused on
# nvme0n1, the report names nvme0n1, blkid in the guest does list both partitions with the label
# (the danger is real), btrfs is in /proc/filesystems, usb-mount run by hand on nvme0n1p1 refuses
# it. Step 3: "ARIEL-REPORT: ext1 nvme0n1p3 home/ariel ro"; /mnt/ext1 lists ARLA00001 and its
# compressed files read back; the only NVMe mounts are /run/ariel/ext1-home (btrfs
# ro,nosuid,nodev, rescue=nologreplay, subvol=/home) and /mnt/ext1 (ro,nosuid,nodev, the folder
# /home/ariel of the volume); a write to either is refused (EROFS); the NVMe's sectors written
# (the 7th field of /sys/block/nvme0n1/stat) 0; the NVMe image byte for byte unchanged after the
# poweroff. Controls: btrfsprep's read-write mount line fails the same mount judgement; a write
# to /tmp succeeds; btrfsprep's writes move the NVMe's counter and change the images' hashes.
# Boot "noext": bzb as the NVMe: "ext1 none (no ariel folder in home on nvme0n1)", nothing from
# the NVMe mounted, no /mnt/ext1. Boot "twovol": the GPT disk and bzc as a second NVMe disk:
# "ext1 none (2 btrfs volumes with a home subvolume on NVMe: ...)". Boot "usbbtrfs": bzc on a USB
# disk, no NVMe: "ext1 none (no btrfs file system on an NVMe device)", the sd* volume never used.
# In each, the NVMe counters 0 and the images unchanged.
# Control "nvmeonly": the USB copy's ESP relabelled (mlabel), so ARIELBOOT is only on the NVMe:
# the disk step fails naming nvme0n1p1 as refused, no grow, no ESP save, ext1 left alone ("no
# system disk taken"), nothing from the NVMe mounted, the image unchanged. Without find-label's
# guard blkid's answer would be nvme0n1p1 and the ESP saves (save_log, a read-write mount) would
# write to it; the guards removed are judged by the selftest (check 19,
# os/image/disk-guard-test.sh), not by a second image here.
bt_ok=1
gcc -std=gnu11 -Wall -Wextra -Werror -O2 -static -o btrfs-subvol /work/os/image/btrfs-subvol.c || bt_ok=0
for v in bza bzb bzc; do
    { truncate -s 256M "$v.img" && mkfs.btrfs -q -f -L bazzite "$v.img" >/dev/null; } || bt_ok=0
done
# Judgement 17's refusal stand-ins (step 3b's review), filled in the same boot: bzn without a free
# space tree (mkfs -R ^free-space-tree, filled with space_cache=v1), bzz never mounted with
# compress=zstd (no COMPRESS_ZSTD), bzq with quotas (mkfs -R quota, a quota tree), bzl made like
# bza (home/ariel/ARLL00001) and then given the property btrfs.compression=lzo on home/ariel.
for v in "bzn -R ^free-space-tree" "bzz" "bzq -R quota" "bzl"; do
    set -- $v; n="$1"; shift
    { truncate -s 256M "$n.img" && mkfs.btrfs -q -f -L bazzite "$@" "$n.img" >/dev/null 2>&1; } || bt_ok=0
done
[ "$bt_ok" = 1 ] || fail "btrfs: the stand-in volumes or btrfs-subvol could not be made"
bsums() { sha256sum bza.img bzb.img bzc.img | awk '{print $1}' | tr '\n' ' '; }
written() { set -- $1; echo "$7"; }   # the sectors written of a /sys/block/<disk>/stat line
# A btrfs mount line as step 3 wants it: $1 device, $2 mount point, $3 /proc/mounts text.
ro_line() { grep -qE "^$1 $2 btrfs ro,nosuid,nodev,(.*,)?rescue=nologreplay(,.*)?,subvol=/home( |$)" <<<"$3"; }
bsum0="$(bsums)"
extra=(-drive "if=none,id=bza,format=raw,file=bza.img" -device "nvme,serial=ARIELNVME9,drive=bza"
       -drive "if=virtio,format=raw,file=bzb.img" -drive "if=virtio,format=raw,file=bzc.img"
       -drive "if=virtio,format=raw,file=bzn.img" -drive "if=virtio,format=raw,file=bzz.img"
       -drive "if=virtio,format=raw,file=bzq.img" -drive "if=virtio,format=raw,file=bzl.img")
boot btrfsprep copy.img
extra=()
prep_rw=""
if [ "$bt_ok" = 1 ] && wait_for btrfsprep "ARIEL-INIT: ready" "$timeout"; then
    if serial btrfsprep | grep -qx "ARIEL-REPORT: ext1 none (no btrfs volume with a home subvolume on NVMe: nvme0n1)"; then
        pass "btrfsprep: a fresh btrfs volume on the NVMe: $(serial btrfsprep | grep -o '^ARIEL-REPORT: ext1 .*')"
    else fail "btrfsprep: the ext1 line: '$(serial btrfsprep | grep '^ARIEL-REPORT: ext1')'"; fi
    gssh 'cat > /tmp/btrfs-subvol && chmod 0755 /tmp/btrfs-subvol' < btrfs-subvol || bt_ok=0
    out="$(gssh 'echo "nvme mounts $(grep -c "^/dev/nvme" /proc/mounts)"
        set -- $(cat /sys/block/nvme0n1/stat); echo "nvme written before $7"
        mk() { mkdir -p "$1/sce_sys" && dd if=/dev/zero of="$1/eboot.bin" bs=64k count=16 2>/dev/null &&
            echo "{\"titleId\":\"$2\",\"localizedParameters\":{\"defaultLanguage\":\"en-US\",\"en-US\":{\"titleName\":\"SSD $2\"}}}" > "$1/sce_sys/param.json"; }
        w() {   # $1 device, $2 the title id for home/ariel, or none, $3 the mount options
            mount -t btrfs -o "${3:-compress=zstd:1}" "$1" /tmp/b || return 1
            echo "rwline $(grep " /tmp/b " /proc/mounts)"
            /tmp/btrfs-subvol /tmp/b root home var >/dev/null || return 1
            mkdir -p /tmp/b/root/ostree/deploy /tmp/b/var/lib && mkdir -m 0700 /tmp/b/home/bazzite &&
                chown 1000:1000 /tmp/b/home/bazzite || return 1
            if [ "$2" != none ]; then
                mkdir -p /tmp/b/home/ariel && mk "/tmp/b/home/ariel/$2" "$2" && chown -R 1000:1000 /tmp/b/home/ariel || return 1
            fi
            sync
            echo "features $1 $(ls "/sys/fs/btrfs/$(blkid -s UUID -o value "$1")/features" | tr "\n" " ")"
            umount /tmp/b && echo "wrote $1 $2"
        }
        mkdir -p /tmp/b
        w /dev/nvme0n1 ARLA00001; w /dev/vda none; w /dev/vdb ARLC00001
        w /dev/vdc none space_cache=v1,compress=zstd:1; w /dev/vdd none space_cache=v2; w /dev/vde none
        w /dev/vdf ARLL00001 && mount -t btrfs -o compress=zstd:1 /dev/vdf /tmp/b &&
            setfattr -n btrfs.compression -v lzo /tmp/b/home/ariel && echo "prop $(getfattr -d /tmp/b/home/ariel | grep "^btrfs")" &&
            umount /tmp/b
        set -- $(cat /sys/block/nvme0n1/stat); echo "nvme written after $7"' 2>&1)"
    if grep -qx "wrote /dev/nvme0n1 ARLA00001" <<<"$out" && grep -qx "wrote /dev/vda none" <<<"$out" &&
       grep -qx "wrote /dev/vdb ARLC00001" <<<"$out"; then
        pass "btrfsprep: the three volumes written (root, home, var; home/ariel on bza and bzc), $(grep -m1 '^features /dev/nvme0n1' <<<"$out" | cut -d' ' -f3-)"
    else fail "btrfsprep: $(tr '\n' ' ' <<<"$out")"; bt_ok=0; fi
    if grep -qx "wrote /dev/vdc none" <<<"$out" && grep -qx "wrote /dev/vdd none" <<<"$out" &&
       grep -qx "wrote /dev/vde none" <<<"$out"; then
        pass "btrfsprep: the refusal stand-ins bzn (space_cache=v1), bzz (no compress) and bzq (quotas) written (root, home, var)"
    else fail "btrfsprep: the refusal stand-ins: $(grep '^wrote\|^features /dev/vd[cde]' <<<"$out" | tr '\n' ' ')"; bt_ok=0; fi
    if grep -qx "wrote /dev/vdf ARLL00001" <<<"$out" && grep -qx 'prop btrfs.compression="lzo"' <<<"$out"; then
        pass "btrfsprep: the property stand-in bzl written like bza (home/ariel/ARLL00001), then btrfs.compression=lzo set on home/ariel"
    else fail "btrfsprep: the property stand-in: $(grep '^wrote /dev/vdf\|^prop' <<<"$out" | tr '\n' ' ')"; bt_ok=0; fi
    if grep -q "^features /dev/nvme0n1 .*compress_zstd" <<<"$out"; then
        pass "btrfsprep: compress_zstd among bza's features (mounted with compress=zstd:1)"
    else fail "btrfsprep: no compress_zstd: $(grep '^features' <<<"$out")"; fi
    prep_rw="$(sed -n 's/^rwline //p' <<<"$out" | head -1)"
    nb="$(sed -n 's/^nvme written before //p' <<<"$out")"; na="$(sed -n 's/^nvme written after //p' <<<"$out")"
    if [ "$nb" = 0 ] && grep -qx "nvme mounts 0" <<<"$out" && [ "${na:-0}" -gt 0 ]; then
        pass "control: nvme0n1's sectors written 0 after the boot's probe, $na after the test's read-write writes (the counter sees a write)"
    else fail "control: nvme0n1's counter: before '$nb', after '$na', $(grep '^nvme mounts' <<<"$out")"; fi
    poweroff btrfsprep
else
    fail "btrfsprep: not run (volumes $bt_ok) or no 'ARIEL-INIT: ready' in ${timeout} s"; stop; bt_ok=0
fi
if [ -n "$prep_rw" ] && ! ro_line /dev/nvme0n1 /tmp/b "$prep_rw"; then
    pass "control: the preparation's read-write mount line fails the mount judgement ('$(cut -c1-60 <<<"$prep_rw")...')"
else fail "control: the read-write line '$prep_rw' passes the mount judgement"; fi
bsum1="$(bsums)"
if [ "$(cut -d' ' -f1 <<<"$bsum0")" != "$(cut -d' ' -f1 <<<"$bsum1")" ] && [ "$(cut -d' ' -f3 <<<"$bsum0")" != "$(cut -d' ' -f3 <<<"$bsum1")" ]; then
    pass "control: the preparation's read-write mounts changed bza.img and bzc.img (a write is seen)"
else fail "control: the preparation left the btrfs images unchanged"; fi
nz="$(btrfs inspect-internal dump-tree bza.img 2>/dev/null | grep -c 'extent compression 3 (zstd)')"
if [ "$bt_ok" = 1 ] && [ "${nz:-0}" -gt 0 ]; then
    pass "btrfs: bza.img holds $nz zstd-compressed file extents (btrfs inspect-internal dump-tree)"
else fail "btrfs: no zstd-compressed extent in bza.img ($nz)"; fi
# The refusal stand-ins as made, from their superblocks (dump-super) and bzq's quota tree.
sbf() { btrfs inspect-internal dump-super "$1" 2>/dev/null | awk -v f="$2" '$1 == f { print $2 }'; }
qst="$(btrfs inspect-internal dump-tree -t quota bzq.img 2>/dev/null | grep -c 'QGROUP_STATUS')"
if [ $(( $(sbf bzn.img compat_ro_flags) & 3 )) = 0 ] && [ $(( $(sbf bzz.img incompat_flags) & 0x10 )) = 0 ] &&
   [ $(( $(sbf bzz.img compat_ro_flags) & 3 )) = 3 ] && [ $(( $(sbf bzq.img compat_ro_flags) & 3 )) = 3 ] &&
   [ $(( $(sbf bzq.img incompat_flags) & 0x10 )) = 16 ] && [ "${qst:-0}" -gt 0 ] &&
   [ "$(sbf bzn.img log_root)$(sbf bzz.img log_root)$(sbf bzq.img log_root)" = 000 ]; then
    pass "btrfs: bzn compat_ro_flags $(sbf bzn.img compat_ro_flags) (no free space tree), bzz incompat_flags $(sbf bzz.img incompat_flags) (no COMPRESS_ZSTD 0x10), bzq a quota tree ($qst status item) beside a free space tree and zstd; log_root 0 in all three"
else fail "btrfs: the refusal stand-ins: bzn $(sbf bzn.img compat_ro_flags) bzz $(sbf bzz.img incompat_flags) $(sbf bzz.img compat_ro_flags) bzq $(sbf bzq.img compat_ro_flags) $(sbf bzq.img incompat_flags) quota $qst logs $(sbf bzn.img log_root)$(sbf bzz.img log_root)$(sbf bzq.img log_root)"; fi
# The two generations ext1-write's begin reads (step 3b's second review): as a mount with
# space_cache=v2 leaves them on bza and bzl, and on bzn (filled with space_cache=v1) the v1 cache
# active, the value begin refuses.
gens() { echo "$(sbf "$1" cache_generation) $(sbf "$1" uuid_tree_generation) $(sbf "$1" generation)"; }
read -r ca ua ga <<<"$(gens bza.img)"; read -r cl ul gl <<<"$(gens bzl.img)"; read -r cn _ _ <<<"$(gens bzn.img)"
if [ "$ca" = 0 ] && [ -n "$ga" ] && [ "$ua" = "$ga" ] && [ "$cl" = 0 ] && [ -n "$gl" ] && [ "$ul" = "$gl" ] &&
   [ -n "$cn" ] && [ "$cn" != 0 ]; then
    pass "btrfs: bza and bzl cache_generation 0, uuid_tree_generation equal to generation ($ga, $gl; dump-super); control: bzn (space_cache=v1) cache_generation $cn"
else fail "btrfs: the generations (cache, uuid, generation): bza $(gens bza.img), bzl $(gens bzl.img), bzn $(gens bzn.img)"; fi
if [ $(( $(sbf bzl.img incompat_flags) & 0x8 )) = 8 ] && [ $(( $(sbf bza.img incompat_flags) & 0x8 )) = 0 ]; then
    pass "btrfs: bzl's incompat_flags $(sbf bzl.img incompat_flags) carry COMPRESS_LZO 0x8 since the property was set (props.c:328-330); bza's $(sbf bza.img incompat_flags) do not"
else fail "btrfs: COMPRESS_LZO: bzl $(sbf bzl.img incompat_flags), bza $(sbf bza.img incompat_flags)"; fi

nvme_ok="$bt_ok"
truncate -s $((256 + 50))M nvme.img
python3 -I /work/os/image/nvme-disk.py nvme.img > nvme.layout || nvme_ok=0
read -r _ nf1 nn1 < <(sed -n 1p nvme.layout)
read -r _ nf2 nn2 < <(sed -n 2p nvme.layout)
read -r _ nf3 nn3 < <(sed -n 3p nvme.layout)
mformat -i "nvme.img@@$((nf1 * 512))" -T "$nn1" -h 64 -s 32 -H "$nf1" -v ARIELBOOT :: || nvme_ok=0
mkfs.ext4 -q -F -L ARIEL-DATA -E offset=$((nf2 * 512)) nvme.img $((nn2 / 2))k || nvme_ok=0
# bza in the third partition, which is its size exactly (49 MiB from the start, 1 MiB short of the end).
[ "$nn3" = $((256 * 2048)) ] && [ "$nf3" = $((49 * 2048)) ] || nvme_ok=0
dd if=bza.img of=nvme.img bs=1M seek=49 conv=notrunc status=none || nvme_ok=0
[ "$(stat -c %s nvme.img)" = $((306 * 1024 * 1024)) ] || nvme_ok=0
[ "$nvme_ok" = 1 ] || fail "nvme: the NVMe image could not be made"
nsum0="$(sha256sum nvme.img | cut -d' ' -f1)"
nvme_disk=(-drive "if=none,id=nvm,format=raw,file=nvme.img" -device "nvme,serial=ARIELNVME0,drive=nvm")
cp "$img" nvme-sys.img
echo test > no-launcher
mcopy -i nvme-sys.img@@1M key.pub ::ARIEL/authorized_keys || fail "mcopy of the test key (nvme)"
mcopy -i nvme-sys.img@@1M no-launcher ::ARIEL/no-launcher || fail "mcopy of ARIEL/no-launcher (nvme)"
truncate -s +256M nvme-sys.img
extra=("${nvme_disk[@]}")
boot nvme nvme-sys.img
extra=()
if [ "$nvme_ok" = 1 ] && wait_for nvme "ARIEL-INIT: ready" "$timeout"; then
    echo "nvme: ARIEL-INIT: ready at $(( $(date +%s) - t0 )) s"
    judge_markers nvme
    if serial nvme | grep -q "^ARIEL-INIT: disk ok /dev/sda: /dev/sda1 /dev/sda2 " &&
       serial nvme | grep -qE "^ARIEL-INIT: grow ok /dev/sda2: [0-9]+ -> [0-9]+ sectors"; then
        pass "nvme: the system took its own USB disk beside the NVMe (disk ok /dev/sda, sda2 grown)"
    else fail "nvme: the disk step: $(serial nvme | grep '^ARIEL-INIT: disk\|^ARIEL-INIT: grow' | tr '\n' ' ')"; fi
    if serial nvme | grep -qx "ARIEL-NVME: ARIELBOOT also on NVMe: nvme0n1p1, refused (never the system disk)" &&
       serial nvme | grep -qx "ARIEL-NVME: ARIEL-DATA also on NVMe: nvme0n1p2, refused (never the system disk)"; then
        pass "nvme: both labels on the NVMe refused (ARIEL-NVME lines name nvme0n1p1 and nvme0n1p2)"
    else fail "nvme: the refusal lines: $(serial nvme | grep '^ARIEL-NVME' | tr '\n' ' ')"; fi
    if serial nvme | grep -qx "ARIEL-REPORT: nvme nvme0n1"; then
        pass "nvme: ARIEL-REPORT: nvme nvme0n1"
    else fail "nvme: the report: '$(serial nvme | grep '^ARIEL-REPORT: nvme')'"; fi
    if serial nvme | grep -qx "ARIEL-REPORT: ext1 nvme0n1p3 home/ariel ro"; then
        pass "nvme: ARIEL-REPORT: ext1 nvme0n1p3 home/ariel ro"
    else fail "nvme: the ext1 line: '$(serial nvme | grep '^ARIEL-REPORT: ext1')'"; fi
    out="$(gssh 'echo "labels $(blkid -c /dev/null -t LABEL=ARIEL-DATA -o device | sort | tr "\n" " ")"
        echo "esp-dev $(cat /run/ariel/esp-dev)"
        grep -qw btrfs /proc/filesystems && echo "btrfs in /proc/filesystems"
        echo "ext1 lists $(ls /mnt/ext1 | tr "\n" " ")"
        echo "title $(cat /mnt/ext1/ARLA00001/sce_sys/param.json | grep -o "\"titleId\":\"[A-Z0-9]*\"") eboot $(wc -c < /mnt/ext1/ARLA00001/eboot.bin) $(head -c 1048576 /dev/zero | cmp -s - /mnt/ext1/ARLA00001/eboot.bin && echo zeros)"
        echo "ext1 root $(grep " /mnt/ext1 " /proc/self/mountinfo | cut -d" " -f4)"
        touch /mnt/ext1/w 2>&1 | sed "s/^/ext1 write: /"
        touch /run/ariel/ext1-home/w 2>&1 | sed "s/^/home write: /"
        touch /tmp/ext1-w && echo "tmp write ok"
        ACTION=add MDEV=nvme0n1p1 /usr/lib/arielos/usb-mount
        set -- $(cat /sys/block/nvme0n1/stat); echo "nvme written $7"
        echo "nvme mounts $(grep -c "^/dev/nvme" /proc/mounts)"; grep "^/dev/" /proc/mounts' 2>&1)"
    if grep -qx "labels /dev/nvme0n1p2 /dev/sda2 " <<<"$out"; then
        pass "control: blkid in the guest lists ARIEL-DATA on /dev/nvme0n1p2 and /dev/sda2 (the SSD's label is seen)"
    else fail "control: blkid in the guest: $(grep '^labels' <<<"$out")"; fi
    if grep -qx "btrfs in /proc/filesystems" <<<"$out" && grep -qx "esp-dev /dev/sda1" <<<"$out"; then
        pass "nvme: btrfs in /proc/filesystems; the ESP PID 1 writes to is /dev/sda1"
    else fail "nvme: btrfs or esp-dev: $(tr '\n' ' ' <<<"$out")"; fi
    if grep -qx "ext1 lists ARLA00001 " <<<"$out" && grep -qx 'title "titleId":"ARLA00001" eboot 1048576 zeros' <<<"$out"; then
        pass "nvme: /mnt/ext1 lists ARLA00001; its param.json and its 1 MiB eboot.bin (zstd-compressed) read back whole"
    else fail "nvme: /mnt/ext1: $(grep '^ext1 lists\|^title' <<<"$out" | tr '\n' ' ')"; fi
    mounts="$(grep '^/dev/nvme' <<<"$out")"
    if grep -qx "nvme mounts 2" <<<"$out" && ro_line /dev/nvme0n1p3 /run/ariel/ext1-home "$mounts" &&
       grep -qE "^/dev/nvme0n1p3 /mnt/ext1 btrfs ro,nosuid,nodev," <<<"$mounts" &&
       grep -qx "ext1 root /home/ariel" <<<"$out"; then
        pass "nvme: the only NVMe mounts: /run/ariel/ext1-home ro,nosuid,nodev,rescue=nologreplay,subvol=/home and /mnt/ext1 ro,nosuid,nodev (/home/ariel of the volume)"
    else fail "nvme: the NVMe mounts: $(grep '^nvme mounts\|^ext1 root' <<<"$out" | tr '\n' ' ') $(tr '\n' ' ' <<<"$mounts")"; fi
    if grep -q "^ext1 write: .*Read-only file system" <<<"$out" && grep -q "^home write: .*Read-only file system" <<<"$out" &&
       grep -qx "tmp write ok" <<<"$out"; then
        pass "nvme: a write to /mnt/ext1 and to /run/ariel/ext1-home refused (EROFS); control: the same write to /tmp succeeds"
    else fail "nvme: the writes: $(grep 'write' <<<"$out" | tr '\n' ' ')"; fi
    if grep -qx "nvme written 0" <<<"$out"; then
        pass "nvme: nvme0n1's sectors written 0 with home and /mnt/ext1 mounted and read"
    else fail "nvme: nvme0n1's counter: $(grep '^nvme written' <<<"$out")"; fi
    t0=$(date +%s); wait_for nvme "^ARIEL-USB: nvme0n1p1: " 10
    if serial nvme | grep -qx "ARIEL-USB: nvme0n1p1: an NVMe device, never mounted here"; then
        pass "nvme: usb-mount refuses nvme0n1p1"
    else fail "nvme: usb-mount: $(serial nvme | grep '^ARIEL-USB: nvme')"; fi
    poweroff nvme
else
    fail "nvme: not run (NVMe image $nvme_ok) or no 'ARIEL-INIT: ready' in ${timeout} s"; stop
    serial nvme | grep -E "ARIEL" | tail -12
fi
if [ "$(sha256sum nvme.img | cut -d' ' -f1)" = "$nsum0" ]; then
    pass "nvme: the NVMe image byte for byte unchanged by the boot"
else fail "nvme: the NVMe image changed"; fi

# The boots where nothing is shown (step 3): $1 name, $2 the ext1 line expected (a regex), then
# QEMU's arguments for the disks. Judged: that line, nothing from /dev/nvme* mounted, no
# /mnt/ext1, every NVMe disk's sectors written 0.
ext1_none() {
    local name="$1" want="$2"; shift 2
    extra=("$@")
    boot "$name" nvme-sys.img
    extra=()
    if [ "$nvme_ok" = 1 ] && wait_for "$name" "ARIEL-INIT: ready" "$timeout"; then
        if serial "$name" | grep -qE "^ARIEL-REPORT: ext1 $want$"; then
            pass "$name: $(serial "$name" | grep -o '^ARIEL-REPORT: ext1 .*')"
        else fail "$name: the ext1 line: '$(serial "$name" | grep '^ARIEL-REPORT: ext1')'"; fi
        local o
        o="$(gssh 'echo "nvme mounts $(grep -c "^/dev/nvme" /proc/mounts) btrfs mounts $(grep -c " btrfs " /proc/mounts)"
            [ -e /mnt/ext1 ] && echo "ext1 exists"
            for s in /sys/block/nvme*/stat; do [ -e "$s" ] && { set -- $(cat "$s"); echo "written $s $7"; }; done' 2>&1)"
        if grep -qx "nvme mounts 0 btrfs mounts 0" <<<"$o" && ! grep -q "^ext1 exists" <<<"$o" &&
           ! grep "^written " <<<"$o" | grep -qv " 0$"; then
            pass "$name: no btrfs mount, no /mnt/ext1, sectors written 0 ($(grep -c '^written ' <<<"$o") NVMe disks)"
        else fail "$name: $(tr '\n' ' ' <<<"$o")"; fi
        stop
    else
        fail "$name: not run (NVMe image $nvme_ok) or no 'ARIEL-INIT: ready' in ${timeout} s"; stop
        serial "$name" | grep -E "ARIEL" | tail -12
    fi
}
bsum2="$(bsums)"
ext1_none noext "none \(no ariel folder in home on nvme0n1\)" \
    -drive "if=none,id=bzb,format=raw,file=bzb.img" -device "nvme,serial=ARIELNVME9,drive=bzb"
ext1_none twovol "none \(2 btrfs volumes with a home subvolume on NVMe: (nvme0n1p3 nvme1n1|nvme1n1p3 nvme0n1|nvme0n1 nvme1n1p3|nvme1n1 nvme0n1p3)\)" \
    "${nvme_disk[@]}" -drive "if=none,id=bzc,format=raw,file=bzc.img" -device "nvme,serial=ARIELNVME1,drive=bzc"
ext1_none usbbtrfs "none \(no btrfs file system on an NVMe device\)" \
    -drive "if=none,id=bzc,format=raw,file=bzc.img" -device "usb-storage,bus=xhci.0,drive=bzc"
if [ "$(bsums)" = "$bsum2" ] && [ "$(sha256sum nvme.img | cut -d' ' -f1)" = "$nsum0" ]; then
    pass "noext, twovol, usbbtrfs: bzb.img, bzc.img and the NVMe image byte for byte unchanged"
else fail "noext, twovol, usbbtrfs: an image changed"; fi

# The control: ARIELBOOT only on the NVMe. A fresh copy, its ESP relabelled; no key reaches the
# guest (the ESP is never read), so the default login's password is used for the mounts.
cp "$img" nvmeonly.img
mlabel -i nvmeonly.img@@1M ::NOTARIEL || fail "mlabel of the control's ESP"
extra=("${nvme_disk[@]}")
boot nvmeonly nvmeonly.img
extra=()
if [ "$nvme_ok" = 1 ] && wait_for nvmeonly "ARIEL-INIT: ready" "$timeout"; then
    if serial nvmeonly | grep -q "^ARIEL-INIT: disk FAIL no ARIELBOOT () or no ARIEL-DATA (/dev/sda2) after [0-9]*s; ARIELBOOT only on NVMe: nvme0n1p1, refused; ARIEL-DATA also on NVMe: nvme0n1p2, refused " &&
       serial nvmeonly | grep -qx "ARIEL-NVME: ARIELBOOT only on NVMe: nvme0n1p1, refused (never the system disk)" &&
       ! serial nvmeonly | grep -q "^ARIEL-INIT: grow\|^ARIEL-LOG: saved"; then
        pass "control: ARIELBOOT only on the NVMe: $(serial nvmeonly | grep -o '^ARIEL-INIT: disk FAIL [^[]*' | cut -c13- | sed 's/ *$//'); no grow, no ESP save"
    else fail "control: ARIELBOOT only on the NVMe: $(serial nvmeonly | grep '^ARIEL-INIT: disk\|^ARIEL-NVME\|^ARIEL-INIT: grow\|^ARIEL-LOG' | tr '\n' ' ')"; fi
    if serial nvmeonly | grep -qx "ARIEL-REPORT: ext1 none (no system disk taken: the NVMe SSD is left alone)"; then
        pass "control: nvmeonly: ext1 left alone with no system disk ($(serial nvmeonly | grep -o '^ARIEL-REPORT: ext1 .*'))"
    else fail "control: nvmeonly's ext1 line: '$(serial nvmeonly | grep '^ARIEL-REPORT: ext1')'"; fi
    out="$(pssh "$login_user" "$login_pass" 'echo "nvme mounts $(grep -c "^/dev/nvme" /proc/mounts)"; [ -e /run/ariel/esp-dev ] && echo "esp-dev $(cat /run/ariel/esp-dev)"' 2>&1)"
    if grep -qx "nvme mounts 0" <<<"$out" && ! grep -q "^esp-dev" <<<"$out"; then
        pass "control: nothing from /dev/nvme* in /proc/mounts, no ESP given to PID 1"
    else fail "control: nvmeonly's mounts: $(tr '\n' ' ' <<<"$out")"; fi
    stop
else
    fail "control nvmeonly: not run (NVMe image $nvme_ok) or no 'ARIEL-INIT: ready' in ${timeout} s"; stop
    serial nvmeonly | grep -E "ARIEL" | tail -12
fi
if [ "$(sha256sum nvme.img | cut -d' ' -f1)" = "$nsum0" ]; then
    pass "control: the NVMe image byte for byte unchanged by the nvmeonly boot"
else fail "control: the nvmeonly boot changed the NVMe image"; fi
rm -f no-launcher

# Judgement 17: a title copied onto the SSD (sdk/PROPOSAL-nvme-games.md, Amendment 1, step 3b):
# ariel_copy's target ext1 through usr/lib/arielos/ext1-write on copies of judgement 16's btrfs
# stand-ins; the guest's side is os/image/ext1-guest.sh (copied over SSH). Eight boots of the
# system copy nvme-sys.img (its ESP has ARIEL/no-launcher):
#   e1prep   e-bzb (bzb: home with no ariel folder) as the NVMe, e-bzd (bza) on virtio. Step 3:
#            "ext1 none (no ariel folder ...)". ext1-write begin makes home/ariel (0755, owner
#            1000:1000, the owner of home/bazzite); in the window the only NVMe mounts are the
#            ariel folder read-write at /run/ariel/ext1-rw and read only at /mnt/ext1, both root
#            /home/ariel (control: the same judgement with a mount of the whole home, root
#            /home, added fails), a write to /mnt/ext1 refused, and "ext1-rw/.." is /run's tmpfs,
#            not the volume (a write outside ariel/ through the helper's path is not possible);
#            end gives step 3's state back (now with /mnt/ext1). The kernel's answer: on that
#            read-only state "mount -o remount,rw" and a second read-write mount both fail, the
#            counter unchanged. Control (d): a feature planted in begin's record makes end fail
#            loudly (exit 1, its stderr and an ARIEL-EXT1 line on the serial console), the volume
#            read only again, and the next begin refused until a reboot. The window: skip_balance
#            among the options, /mnt/ext1 moved in read only from /run/ariel/ext1-stage (gone).
#            The refusals no stand-in is made for (step 3b's review), each a control on a copy of
#            ext1-write with one line changed (os/image/ext1-guest.sh plant, fakesys): its
#            superblock block planted with num_devices 2, FREE_SPACE_TREE_VALID, BIG_METADATA or
#            COMPRESS_ZSTD cleared, cache_generation's low byte set (a v1 cache active) or
#            uuid_tree_generation's high byte set (not equal to generation), or its sysfs answers
#            with "balance paused", a devid 0 (a replace target) or a qgroups folder: each refused
#            by name before any mount, the real answers "none - 1" first. Then the dirty stand-in:
#            e-bzd mounted read-write (commit=600), a file written and committed (sync), then
#            overwritten in part and fsync'ed (a log tree), the guest killed; log_root at 0x10060
#            of the image is not 0. Control for e1copy's xattr check: a btrfs.compression property
#            set on a file there is seen by the guest's getfattr -d.
#   e1dirty  e-bzd as the NVMe: step 3 mounts it ("nvme0n1 home/ariel ro") with 0 sectors
#            written and the file as committed, not as logged (no replay; md5); ext1-write begin
#            refuses naming the log, and so does ariel_copy (its "end io 0 ext1-write begin: exit 1"), still 0
#            sectors written. Control (step 3's review): the same ext1-mount with
#            rescue=nologreplay taken out, run by hand, writes (the replay: sectors > 0, the file
#            as logged, log_root 0 after).
#   e1refuse btrfsprep's bzn (no free space tree), bzz (no COMPRESS_ZSTD) and bzq (quotas) as three
#            NVMe disks (step 3: "ext1 none (3 ...)"), each named in turn as the chosen device:
#            ext1-write begin refuses each by name, no NVMe mount left, sectors written 0, the
#            images unchanged.
#   e1prop   bzl (like bza, with btrfs.compression=lzo on home/ariel) as the NVMe: step 3 shows it
#            read only; begin refuses the property, read on that read-only mount, before any
#            read-write mount; mounts and counter unchanged, the image unchanged.
#   e1copy  e-nvme (judgement 16's GPT disk, bza in its third partition) and a FAT32 drive
#            (usbt.img, two titles in homebrew/) hot-added at /mnt/usb0. The kernel's two
#            refusals again; the whole volume listed (every path of every subvolume: mode, uid,
#            gid, size) and its features read before; "ariel_copy copy <USBT00001> ext1": end ok;
#            after it /run/ariel/ext1-home ro,rescue=nologreplay and /mnt/ext1 ro, nothing at
#            ext1-rw, writes refused (EROFS); the title's files equal to the drive's byte for byte
#            (control: another title compared differs), every path of it 1000:1000, no extended
#            attribute on any of them (getfattr -d); the volume's
#            list equal but for home/ariel/USBT00001 (control: with those lines kept the lists
#            differ); features unchanged. Then (c): a slow copy of USBT00002 synced after every
#            chunk (ARIEL_COPY_CTL=slow,sync-every=1: ariel_copy syncs each 64 MiB, so a 3.6 MB
#            copy would leave nothing on disk to sweep) and the guest killed once four of its
#            files are in the staging folder.
#   e1after  the same disks: log_root 0 before the boot (syncfs commits, it writes no log);
#            step 3 shows .copy-USBT00002 beside USBT00001; "ariel_copy sweep" removes it
#            (through the helper), /mnt/ext1 then holds USBT00001 only, read only again; a clean
#            poweroff. On the image after it: zstd-compressed extents more than in bza.img (the
#            copy compressed, btrfs inspect-internal dump-tree) and the superblock's feature
#            flags (dump-super) equal to bza.img's.
#   e1logn   a copy of e1after's disk: the same kill mid-copy (ariel_copy's own budget, no syncfs
#            before it) through a copy of ext1-write whose OPTS keeps notreelog and adds
#            commit=600, a new file in the staging folder fsync'ed in the guest before the kill
#            (dd conv=fsync): log_root 0.
#   e1log    another copy: the same through a copy with notreelog replaced by commit=600
#            (notreelog the only difference from e1logn): log_root non-zero.
e_ok="$nvme_ok"
cp bzb.img e-bzb.img && cp bza.img e-bzd.img && cp nvme.img e-nvme.img || e_ok=0
p3=$((49 * 1048576))                                       # the third partition (judgement 16)
hlog() { od -A n -t x1 -j $(( ${2:-0} + 0x10060 )) -N 8 "$1" | tr -d ' \n'; }   # log_root as stored
zero=0000000000000000
gput() {   # the guest helper copied over; SSH retried for up to 60 s (dropbear may still be starting)
    local i; for i in $(seq 1 12); do gssh "cat > /tmp/g.sh" < /work/os/image/ext1-guest.sh 2>/dev/null && return 0; sleep 5; done; return 1
}
# The window's judgement: $1 the "mount ..." lines of ext1-guest.sh state. Exactly two NVMe
# mounts, both root /home/ariel: ext1-rw read-write, /mnt/ext1 read only.
window_ok() {
    [ "$(grep -c '^mount ' <<<"$1")" = 2 ] && ! grep '^mount ' <<<"$1" | awk '$4 != "/home/ariel"' | grep -q . &&
        grep -qE '^mount /run/ariel/ext1-rw rw,nosuid,nodev,[^ ]* /home/ariel /dev/nvme[^ ]* rw,(.*,)?compress=zstd:1,(.*,)?notreelog,(.*,)?space_cache=v2' <<<"$1" &&
        grep -qE '^mount /run/ariel/ext1-rw .* rw,(.*,)?skip_balance(,|$)' <<<"$1" &&
        grep -qE '^mount /mnt/ext1 ro,nosuid,nodev,[^ ]* /home/ariel ' <<<"$1"
}
# Step 3's state: $1 the state lines, $2 the device. home ro,rescue=nologreplay root /home, the
# view ro root /home/ariel, nothing else.
ro_state() {
    [ "$(grep -c '^mount ' <<<"$1")" = 2 ] &&
        grep -qE "^mount /run/ariel/ext1-home ro,nosuid,nodev,[^ ]* /home /dev/$2 ro,(.*,)?rescue=nologreplay" <<<"$1" &&
        grep -qE "^mount /mnt/ext1 ro,nosuid,nodev,[^ ]* /home/ariel /dev/$2 " <<<"$1"
}
# The USB drive: FAT32 in an MBR partition (judgement 11's layout), two titles in homebrew/.
truncate -s 64M usbt.img
python3 -I - usbt.img <<'PY' || e_ok=0
import struct, sys
with open(sys.argv[1], "r+b") as f:
    f.seek(0, 2)
    sectors = f.tell() // 512
    entry = struct.pack("<B3sB3sII", 0, b"\xfe\xff\xff", 0x0c, b"\xfe\xff\xff", 2048, sectors - 2048)
    f.seek(446)
    f.write(entry + bytes(48) + b"\x55\xaa")
PY
rm -rf usbt && mkdir -p usbt/homebrew
for t in USBT00001 USBT00002; do
    mkdir -p "usbt/homebrew/$t/sce_sys" "usbt/homebrew/$t/data"
    printf '{"titleId":"%s","localizedParameters":{"defaultLanguage":"en-US","en-US":{"titleName":"SSD copy %s"}}}\n' \
        "$t" "$t" > "usbt/homebrew/$t/sce_sys/param.json"
done
head -c 2097152 /dev/zero > usbt/homebrew/USBT00001/eboot.bin                  # compresses
yes "Project Ariel, a title on the SSD" | head -c 1048576 > usbt/homebrew/USBT00001/data/text.bin
head -c 524288 /dev/urandom > usbt/homebrew/USBT00001/data/rand.bin            # does not
echo "code of USBT00002" > usbt/homebrew/USBT00002/eboot.bin
for i in 01 02 03 04 05 06 07 08 09 10 11 12; do head -c 1048576 /dev/urandom > "usbt/homebrew/USBT00002/data/f$i.bin"; done
mformat -F -v GAMES -i usbt.img@@1M :: && mcopy -s -i usbt.img@@1M usbt/homebrew :: || e_ok=0
[ "$e_ok" = 1 ] || fail "ext1: the stand-ins or the drive image could not be made"

# Boot e1prep.
extra=(-drive "if=none,id=eb,format=raw,file=e-bzb.img" -device "nvme,serial=ARIELNVME7,drive=eb"
       -drive "if=virtio,format=raw,file=e-bzd.img")
boot e1prep nvme-sys.img
extra=()
if [ "$e_ok" = 1 ] && wait_for e1prep "ARIEL-INIT: ready" "$timeout"; then
    if serial e1prep | grep -qx "ARIEL-REPORT: ext1 none (no ariel folder in home on nvme0n1)"; then
        pass "e1prep: $(serial e1prep | grep -o '^ARIEL-REPORT: ext1 .*')"
    else fail "e1prep: the ext1 line: '$(serial e1prep | grep '^ARIEL-REPORT: ext1')'"; fi
    gput
    out="$(gssh 'echo "dev $(cat /run/ariel/ext1-device)"
        o="$(/usr/lib/arielos/ext1-write begin 2>&1)"; echo "begin out $o rc $?"
        sh /tmp/g.sh state nvme0n1
        echo "rw $(sh /tmp/g.sh own /run/ariel/ext1-rw)"
        echo "stage $([ -e /run/ariel/ext1-stage ] && echo left || echo gone)"
        touch /mnt/ext1/w 2>&1 | sed "s/^/view write: /"
        touch /run/ariel/ext1-rw/../ext1-outside && [ -f /run/ariel/ext1-outside ] &&
            echo "outside $(awk "\$2 == \"/run\" { print \$3 }" /proc/self/mounts) $(grep -c " /run/ariel " /proc/self/mounts)"
        o="$(/usr/lib/arielos/ext1-write end 2>&1)"; echo "end out $o rc $?"
        sh /tmp/g.sh state nvme0n1 | sed "s/^/after /"
        echo "view $(sh /tmp/g.sh own /mnt/ext1)"
        sh /tmp/g.sh sb nvme0n1' 2>&1)"
    win="$(grep '^mount ' <<<"$out")"
    if grep -qx "dev nvme0n1" <<<"$out" && grep -qx "begin out nvme0n1 home/ariel rw at /run/ariel/ext1-rw, owner 1000:1000 rc 0" <<<"$out" &&
       grep -qx "rw drwxr-xr-x 1000:1000" <<<"$out"; then
        pass "e1prep: ext1-write begin on nvme0n1 made home/ariel (drwxr-xr-x, 1000:1000, the owner of home/bazzite)"
    else fail "e1prep: begin: $(grep '^dev\|^begin\|^rw ' <<<"$out" | tr '\n' ' ')"; fi
    if window_ok "$win" && grep -qx "stage gone" <<<"$out"; then
        pass "e1prep: in the window the only NVMe mounts are home/ariel at /run/ariel/ext1-rw (rw, compress=zstd:1, notreelog, space_cache=v2, skip_balance) and at /mnt/ext1 (ro, moved there from the 0700 /run/ariel/ext1-stage, now gone)"
    else fail "e1prep: the window's mounts: $(tr '\n' ';' <<<"$win") $(grep '^stage' <<<"$out")"; fi
    if ! window_ok "$win
mount /run/ariel/ext1-wtop rw,nosuid,nodev,noatime /home /dev/nvme0n1 rw,compress=zstd:1,notreelog,space_cache=v2"; then
        pass "control: the window's judgement fails with a mount of the whole home (root /home) added"
    else fail "control: the window's judgement passes a mount of the whole home"; fi
    if grep -q "^view write: .*Read-only file system" <<<"$out" && grep -qx "outside tmpfs 0" <<<"$out"; then
        pass "e1prep: in the window a write to /mnt/ext1 refused (EROFS); ext1-rw/.. is /run/ariel on /run's tmpfs (nothing outside ariel/ reachable)"
    else fail "e1prep: the window's writes: $(grep '^view write\|^outside' <<<"$out" | tr '\n' ' ')"; fi
    if grep -qx "end out nvme0n1 home/ariel ro again rc 0" <<<"$out" && ro_state "$(sed -n 's/^after //p' <<<"$out")" nvme0n1 &&
       grep -qx "view drwxr-xr-x 1000:1000" <<<"$out" && grep -qx "log_root $zero" <<<"$out" && grep -qx "magic _BHRfS_M" <<<"$out"; then
        pass "e1prep: ext1-write end: step 3's read-only state, now with /mnt/ext1 (the new folder); magic _BHRfS_M, log_root 0"
    else fail "e1prep: end: $(grep '^end\|^after\|^view\|^magic\|^log_root' <<<"$out" | tr '\n' ' ')"; fi
    out="$(gssh 'sh /tmp/g.sh state nvme0n1 | head -1; sh /tmp/g.sh kernel nvme0n1; sh /tmp/g.sh state nvme0n1 | sed "s/^/after /"' 2>&1)"
    w0="$(sed -n 's/^written //p' <<<"$out")"
    if grep -qE "^remount rc [1-9]" <<<"$out" && grep -qE "^second rc [1-9]" <<<"$out" &&
       ro_state "$(sed -n 's/^after //p' <<<"$out")" nvme0n1 && grep -qx "after written $w0" <<<"$out"; then
        pass "e1prep: the kernel refuses 'remount,rw' and a second read-write mount beside step 3's ($(grep '^remount\|^second\|^kernel' <<<"$out" | cut -c1-80 | tr '\n' ';')), the state and the counter unchanged"
    else fail "e1prep: the kernel's answer: $(tr '\n' ';' <<<"$out")"; fi
    # The refusals that a stand-in cannot be made for here, each a control on a copy of
    # ext1-write fed a planted superblock block or planted sysfs answers (ext1-guest.sh plant,
    # fakesys); the real answers first (they let the begin above through).
    out="$(gssh 'sh /tmp/g.sh state nvme0n1 | head -1; echo "facts $(sh /tmp/g.sh facts nvme0n1)"
        sh /tmp/g.sh plant devices 136 0 2; sh /tmp/g.sh plant novalid 180 253 0
        sh /tmp/g.sh plant nobig 188 223 0; sh /tmp/g.sh plant nozstd 188 239 0
        sh /tmp/g.sh plant cachegen 555 255 1; sh /tmp/g.sh plant uuidgen 570 127 128
        sh /tmp/g.sh fakesys paused exclusive_operation "balance paused"
        sh /tmp/g.sh fakesys replace devinfo/0 dir; sh /tmp/g.sh fakesys quota qgroups dir
        [ -e /run/ariel/ext1-write ] && echo "state left"
        sh /tmp/g.sh state nvme0n1 | sed "s/^/after /"' 2>&1)"
    w0="$(sed -n 's/^written //p' <<<"$out")"
    pl_ok=1
    for c in "devices rc 1 ext1-write: /dev/nvme0n1: num_devices 2 at 0x10088: only a volume of one device is written" \
             "novalid rc 1 ext1-write: /dev/nvme0n1: no valid free space tree (compat_ro_flags 0x1 at 0x100B4, bits 0x3 wanted)" \
             "nobig rc 1 ext1-write: /dev/nvme0n1: incompat_flags 0x[0-9a-f]* at 0x100BC lack 0x20 " \
             "nozstd rc 1 ext1-write: /dev/nvme0n1: incompat_flags 0x[0-9a-f]* at 0x100BC lack 0x10 " \
             "paused rc 1 ext1-write: /dev/nvme0n1: exclusive operation 'balance paused'" \
             "replace rc 1 ext1-write: /dev/nvme0n1: devices '0 1 ' in /tmp/fsys.replace/" \
             "cachegen rc 1 ext1-write: /dev/nvme0n1: cache_generation bytes 01[0-9a-f]* at 0x1022B: a v1 space cache is active" \
             "uuidgen rc 1 ext1-write: /dev/nvme0n1: uuid_tree_generation bytes [0-9a-f]*8[0-9a-f] at 0x10233 differ from generation [0-9a-f]* at 0x10048" \
             "quota rc 1 ext1-write: /dev/nvme0n1: quotas are enabled"; do
        grep -q "^$c" <<<"$out" && grep -qx "${c%% *} changed 1" <<<"$out" || { pl_ok=0; echo "missing: $c"; }
    done
    if grep -qx "facts none - 1 " <<<"$out" && [ "$pl_ok" = 1 ] && ! grep -qx "state left" <<<"$out" &&
       ro_state "$(sed -n 's/^after //p' <<<"$out")" nvme0n1 && grep -qx "after written $w0" <<<"$out"; then
        pass "e1prep: the real sysfs answers 'none - 1' (no exclusive operation, no qgroups, devid 1); controls, each on a copy with one line changed: num_devices 2, FREE_SPACE_TREE_VALID cleared, BIG_METADATA cleared, COMPRESS_ZSTD cleared, cache_generation not 0, uuid_tree_generation not equal to generation, 'balance paused', a devid 0 (a replace target), a qgroups folder: begin refuses each, naming it, before any mount; the state and the counter unchanged"
    else fail "e1prep: the planted refusals: $(tr '\n' ';' <<<"$out")"; fi
    out="$(gssh 'echo "begin rc $(/usr/lib/arielos/ext1-write begin >/dev/null 2>&1; echo $?)"
        echo "$(cat /run/ariel/ext1-write/features)planted" > /run/ariel/ext1-write/features
        err="$(/usr/lib/arielos/ext1-write end 2>&1 >/dev/null)"; echo "end rc $? $err"
        sh /tmp/g.sh state nvme0n1 | sed "s/^/after /"
        o="$(/usr/lib/arielos/ext1-write begin 2>&1)"; echo "again $o rc $?"' 2>&1)"
    if grep -qx "begin rc 0" <<<"$out" && grep -q "^end rc 1 .*ext1-write: FAIL /dev/nvme0n1: the features changed during the copy: before '.*planted'" <<<"$out" &&
       ro_state "$(sed -n 's/^after //p' <<<"$out")" nvme0n1 && serial e1prep | grep -q "ARIEL-EXT1: FAIL /dev/nvme0n1: the features changed" &&
       grep -q "^again ext1-write: an earlier end failed .* rc 1$" <<<"$out"; then
        pass "control: a feature planted in begin's record: end fails loudly (exit 1, stderr, ARIEL-EXT1 on the serial line), read only again, the next begin refused"
    else fail "control: the planted feature: $(tr '\n' ';' <<<"$out") serial: $(serial e1prep | grep 'ARIEL-EXT1' | head -2)"; fi
    out="$(gssh 'mkdir -p /tmp/d && mount -t btrfs -o compress=zstd:1,commit=600 /dev/vda /tmp/d &&
        touch /tmp/d/home/bazzite/prop && setfattr -n btrfs.compression -v zstd /tmp/d/home/bazzite/prop &&
        echo "xattr control $(sh /tmp/g.sh xattrs /tmp/d/home/bazzite/prop) $(getfattr -d /tmp/d/home/bazzite/prop | grep "^btrfs")"
        dd if=/dev/urandom of=/tmp/d/home/bazzite/dirty.bin bs=64k count=4 2>/dev/null && sync &&
        echo "committed $(md5sum < /tmp/d/home/bazzite/dirty.bin | cut -c1-32)" &&
        dd if=/dev/urandom of=/tmp/d/home/bazzite/dirty.bin bs=64k count=2 conv=notrunc,fsync 2>/dev/null && echo "fsynced"
        echo "logged $(md5sum < /tmp/d/home/bazzite/dirty.bin | cut -c1-32)"
        sh /tmp/g.sh sb vda' 2>&1)"
    sum_c="$(sed -n 's/^committed //p' <<<"$out")"; sum_l="$(sed -n 's/^logged //p' <<<"$out")"
    sleep 2
    stop
    if grep -qx fsynced <<<"$out" && [ -n "$sum_c" ] && [ "$sum_c" != "$sum_l" ] && [ "$(hlog e-bzd.img)" != "$zero" ] &&
       ! grep -qx "log_root $zero" <<<"$out"; then
        pass "e1prep: the dirty stand-in: a committed file overwritten and fsync'ed, the guest killed; log_root at 0x10060 of e-bzd.img $(hlog e-bzd.img)"
    else fail "e1prep: the dirty stand-in: $(tr '\n' ' ' <<<"$out") image log_root $(hlog e-bzd.img)"; e_ok=0; fi
    if grep -qE '^xattr control [1-9][0-9]* btrfs.compression="zstd"$' <<<"$out"; then
        pass "control: the guest's getfattr -d sees a btrfs.* property ($(grep -o 'btrfs.compression.*' <<<"$out") set on a file of the scratch volume)"
    else fail "control: getfattr and a btrfs.* property: '$(grep '^xattr' <<<"$out")'"; fi
else
    fail "e1prep: not run (stand-ins $e_ok) or no 'ARIEL-INIT: ready' in ${timeout} s"; stop; e_ok=0
    serial e1prep | grep -E "ARIEL" | tail -12
fi

# Boot e1dirty: the volume with a log to replay as the NVMe.
extra=(-drive "if=none,id=ed,format=raw,file=e-bzd.img" -device "nvme,serial=ARIELNVME8,drive=ed")
boot e1dirty nvme-sys.img
extra=()
if [ "$e_ok" = 1 ] && wait_for e1dirty "ARIEL-INIT: ready" "$timeout"; then
    if serial e1dirty | grep -qx "ARIEL-REPORT: ext1 nvme0n1 home/ariel ro"; then
        pass "e1dirty: step 3 mounts the volume with a log to replay: $(serial e1dirty | grep -o '^ARIEL-REPORT: ext1 .*')"
    else fail "e1dirty: the ext1 line: '$(serial e1dirty | grep '^ARIEL-REPORT: ext1')'"; fi
    gput
    out="$(gssh 'sh /tmp/g.sh state nvme0n1; sh /tmp/g.sh sb nvme0n1
        echo "file $(md5sum < /run/ariel/ext1-home/bazzite/dirty.bin | cut -c1-32)"
        echo "begin rc $(/usr/lib/arielos/ext1-write begin 2>/tmp/e.err >/dev/null; echo $?) $(cat /tmp/e.err)"
        mkdir -p /user/app/DRTY00001/sce_sys && echo x > /user/app/DRTY00001/eboot.bin &&
            echo "{\"titleId\":\"DRTY00001\",\"localizedParameters\":{\"defaultLanguage\":\"en-US\",\"en-US\":{\"titleName\":\"Dirty\"}}}" > /user/app/DRTY00001/sce_sys/param.json
        o="$(/system/ariel/shell/ariel_copy copy /user/app/DRTY00001 ext1 2>/dev/null)"; r=$?; echo "copy $(echo "$o" | tail -1) rc $r"
        rm -rf /user/app/DRTY00001
        sh /tmp/g.sh state nvme0n1 | sed "s/^/after /"' 2>&1)"
    if ro_state "$out" nvme0n1 && grep -qx "written 0" <<<"$out" && grep -qx "file $sum_c" <<<"$out" &&
       ! grep -qx "log_root $zero" <<<"$out"; then
        pass "e1dirty: step 3 read only with nologreplay, 0 sectors written, the file as committed, not as logged ($(grep '^log_root' <<<"$out"))"
    else fail "e1dirty: step 3: $(tr '\n' ';' <<<"$out")"; fi
    if grep -q "^begin rc 1 ext1-write: /dev/nvme0n1 has a log to replay (log_root bytes [0-9a-f]* at 0x10060): Bazzite was not shut down cleanly" <<<"$out" &&
       grep -qx "copy end io 0 ext1-write begin: exit 1 rc 1" <<<"$out" &&
       ro_state "$(sed -n 's/^after //p' <<<"$out")" nvme0n1 && grep -qx "after written 0" <<<"$out"; then
        pass "e1dirty: ext1-write begin refuses the log ('$(grep -o 'has a log to replay[^:]*' <<<"$out")'), ariel_copy ends 'io 0 ext1-write begin: exit 1', still read only, 0 sectors written"
    else fail "e1dirty: the refusal: $(grep '^begin\|^copy\|^after' <<<"$out" | tr '\n' ';')"; fi
    out="$(gssh 'umount /mnt/ext1 && umount /run/ariel/ext1-home &&
        sed "s/^OPTS=ro,rescue=nologreplay,/OPTS=ro,/" /usr/lib/arielos/ext1-mount > /tmp/ext1-mount-replay &&
        echo "changed $(diff /usr/lib/arielos/ext1-mount /tmp/ext1-mount-replay | grep -c "^+OPTS=")"
        echo "mount $(sh /tmp/ext1-mount-replay)"
        sh /tmp/g.sh state nvme0n1 | head -1
        echo "file $(md5sum < /run/ariel/ext1-home/bazzite/dirty.bin | cut -c1-32)"
        sh /tmp/g.sh sb nvme0n1' 2>&1)"
    wr="$(sed -n 's/^written //p' <<<"$out")"
    if grep -qx "changed 1" <<<"$out" && grep -qx "mount nvme0n1 home/ariel ro" <<<"$out" && [ "${wr:-0}" -gt 0 ] &&
       [ -n "$sum_l" ] && grep -qx "file $sum_l" <<<"$out" && grep -qx "log_root $zero" <<<"$out"; then
        pass "control: ext1-mount with rescue=nologreplay taken out replays the log: $wr sectors written, the file as logged, log_root 0"
    else fail "control: ext1-mount without nologreplay: $(tr '\n' ';' <<<"$out")"; fi
    stop
else
    fail "e1dirty: not run (stand-ins $e_ok) or no 'ARIEL-INIT: ready' in ${timeout} s"; stop
    serial e1dirty | grep -E "ARIEL" | tail -12
fi

# Boot e1refuse: the three refusal stand-ins as three NVMe disks (so step 3 shows none of them);
# each named in turn as the chosen device and ext1-write begin run on it.
cp bzn.img e-bzn.img && cp bzz.img e-bzz.img && cp bzq.img e-bzq.img || e_ok=0
rsums() { sha256sum e-bzn.img e-bzz.img e-bzq.img | awk '{print $1}' | tr '\n' ' '; }
rsum0="$(rsums)"
un="$(sbf bzn.img fsid)"; uz="$(sbf bzz.img fsid)"; uq="$(sbf bzq.img fsid)"
extra=(-drive "if=none,id=rn,format=raw,file=e-bzn.img" -device "nvme,serial=ARIELNVMEN,drive=rn"
       -drive "if=none,id=rz,format=raw,file=e-bzz.img" -device "nvme,serial=ARIELNVMEZ,drive=rz"
       -drive "if=none,id=rq,format=raw,file=e-bzq.img" -device "nvme,serial=ARIELNVMEQ,drive=rq")
boot e1refuse nvme-sys.img
extra=()
if [ "$e_ok" = 1 ] && [ -n "$un" ] && wait_for e1refuse "ARIEL-INIT: ready" "$timeout"; then
    gput
    out="$(gssh "sh /tmp/g.sh try $un $uz $uq" 2>&1)"
    if grep -q "^try $un nvme[0-9]n1 rc 1 ext1-write: /dev/nvme[0-9]n1: no valid free space tree (compat_ro_flags 0x0 at 0x100B4, bits 0x3 wanted): space_cache=v2 would build one" <<<"$out"; then
        pass "e1refuse: bzn (no free space tree) refused before any mount: '$(grep -o 'no valid free space tree ([^)]*)' <<<"$out")'"
    else fail "e1refuse: bzn: $(grep "^try $un" <<<"$out")"; fi
    if grep -q "^try $uz nvme[0-9]n1 rc 1 ext1-write: /dev/nvme[0-9]n1: incompat_flags 0x[0-9a-f]* at 0x100BC lack 0x10 " <<<"$out"; then
        pass "e1refuse: bzz (never mounted with zstd) refused before any mount: '$(grep "^try $uz" <<<"$out" | grep -o 'incompat_flags [^(]*')'"
    else fail "e1refuse: bzz: $(grep "^try $uz" <<<"$out")"; fi
    if grep -q "^try $uq nvme[0-9]n1 rc 1 ext1-write: /dev/nvme[0-9]n1: quotas are enabled (/sys/fs/btrfs/$uq/qgroups)" <<<"$out"; then
        pass "e1refuse: bzq (quotas) refused on its read-only mount's sysfs answer (/sys/fs/btrfs/<uuid>/qgroups)"
    else fail "e1refuse: bzq: $(grep "^try $uq" <<<"$out")"; fi
    if [ "$(grep -c '^written nvme[0-9]n1 0$' <<<"$out")" = 3 ] && grep -qx "nvme mounts 0" <<<"$out" &&
       serial e1refuse | grep -q "^ARIEL-REPORT: ext1 none (3 btrfs volumes with a home subvolume on NVMe:"; then
        pass "e1refuse: step 3 showed none of the three ($(serial e1refuse | grep -o '^ARIEL-REPORT: ext1 none (3 [^:]*')); after the three refusals no NVMe mount, each disk's sectors written 0"
    else fail "e1refuse: the state: $(grep '^written\|^nvme mounts' <<<"$out" | tr '\n' ' ') $(serial e1refuse | grep '^ARIEL-REPORT: ext1')"; fi
    poweroff e1refuse
    if [ "$(rsums)" = "$rsum0" ]; then
        pass "e1refuse: the three stand-in images byte for byte unchanged"
    else fail "e1refuse: a stand-in image changed"; fi
else
    fail "e1refuse: not run (stand-ins $e_ok, uuid '$un') or no 'ARIEL-INIT: ready' in ${timeout} s"; stop
    serial e1refuse | grep -E "ARIEL" | tail -12
fi

# Boot e1prop (step 3b's second review): bzl, made like bza but with btrfs.compression=lzo on
# home/ariel, as the NVMe. Step 3 shows it read only; ext1-write begin reads the property on that
# read-only mount and refuses it before any read-write mount; the mounts and the counter as they
# were, the image byte for byte unchanged. (bza, the same volume without the property, is let
# through by the same begin in e1copy.)
cp bzl.img e-bzl.img || e_ok=0
lsum0="$(sha256sum e-bzl.img | cut -d' ' -f1)"
extra=(-drive "if=none,id=lz,format=raw,file=e-bzl.img" -device "nvme,serial=ARIELNVMEL,drive=lz")
boot e1prop nvme-sys.img
extra=()
if [ "$e_ok" = 1 ] && wait_for e1prop "ARIEL-INIT: ready" "$timeout"; then
    gput
    out="$(gssh 'echo "prop $(getfattr -d /mnt/ext1 | grep "^btrfs")"
        o="$(/usr/lib/arielos/ext1-write begin 2>&1)"; echo "begin rc $? $o"
        [ -e /run/ariel/ext1-write ] && echo "state left"
        sh /tmp/g.sh state nvme0n1' 2>&1)"
    if serial e1prop | grep -qx "ARIEL-REPORT: ext1 nvme0n1 home/ariel ro" && grep -qx 'prop btrfs.compression="lzo"' <<<"$out" &&
       grep -qx "begin rc 1 ext1-write: /dev/nvme0n1: a btrfs property on home/ariel: btrfs.compression (getfattr): the copy's new files would inherit it (btrfs.compression=lzo sets COMPRESS_LZO); remove it from Bazzite first" <<<"$out" &&
       ! grep -qx "state left" <<<"$out" && ro_state "$out" nvme0n1 && grep -qx "written 0" <<<"$out"; then
        pass "e1prop: step 3 shows bzl read only (btrfs.compression=\"lzo\" on /mnt/ext1); begin refuses 'a btrfs property on home/ariel: btrfs.compression' before any read-write mount; step 3's mounts as they were, 0 sectors written"
    else fail "e1prop: $(serial e1prop | grep '^ARIEL-REPORT: ext1') $(tr '\n' ';' <<<"$out")"; fi
    poweroff e1prop
    if [ "$(sha256sum e-bzl.img | cut -d' ' -f1)" = "$lsum0" ]; then
        pass "e1prop: the stand-in image byte for byte unchanged"
    else fail "e1prop: the stand-in image changed"; fi
else
    fail "e1prop: not run (stand-ins $e_ok) or no 'ARIEL-INIT: ready' in ${timeout} s"; stop
    serial e1prop | grep -E "ARIEL" | tail -12
fi

# Boot e1copy: the copy from a USB drive onto the SSD.
e_nvme=(-drive "if=none,id=en,format=raw,file=e-nvme.img" -device "nvme,serial=ARIELNVME6,drive=en")
extra=("${e_nvme[@]}")
boot e1copy nvme-sys.img
extra=()
if [ "$e_ok" = 1 ] && wait_for e1copy "ARIEL-INIT: ready" "$timeout"; then
    gput
    out="$(gssh 'sh /tmp/g.sh kernel nvme0n1; sh /tmp/g.sh state nvme0n1
        sh /tmp/g.sh feats nvme0n1p3 | sed "s/^/feats /"; sh /tmp/g.sh list nvme0n1p3 /tmp/before.lst' 2>&1)"
    if grep -qE "^remount rc [1-9]" <<<"$out" && grep -qE "^second rc [1-9]" <<<"$out" && ro_state "$out" nvme0n1p3 &&
       grep -qx "written 0" <<<"$out" && grep -q "^listed [0-9]* paths" <<<"$out"; then
        pass "e1copy: the kernel's two refusals again, step 3's state, 0 sectors written; the volume $(grep -o '^listed [0-9]* paths' <<<"$out")"
    else fail "e1copy: before the copy: $(tr '\n' ';' <<<"$out")"; fi
    feats0="$(sed -n 's/^feats //p' <<<"$out")"
    t0=$(date +%s)
    hmp e1copy "drive_add 0 if=none,id=dt,format=raw,file=usbt.img" >/dev/null
    hmp e1copy "device_add usb-storage,bus=xhci.0,drive=dt,id=ut" >/dev/null
    wait_for e1copy "^ARIEL-USB: sd[b-z]1: vfat at /mnt/usb0, read only" 60 ||
        fail "e1copy: the drive: $(serial e1copy | grep '^ARIEL-USB: sd[b-z]' | tr '\n' ' ')"
    out="$(gssh 'o="$(/system/ariel/shell/ariel_copy copy /mnt/usb0/homebrew/USBT00001 ext1 2>&1)"; echo "rc $?"; echo "$o" | sed "s/^/copy: /"
        sh /tmp/g.sh state nvme0n1
        touch /mnt/ext1/w 2>&1 | sed "s/^/view write: /"; touch /run/ariel/ext1-home/w 2>&1 | sed "s/^/home write: /"
        grep -c " /run/ariel/ext1-rw " /proc/self/mounts | sed "s/^/rw mounts /"
        sh /tmp/g.sh same /mnt/usb0/homebrew/USBT00001 /mnt/ext1/USBT00001
        sh /tmp/g.sh same /mnt/usb0/homebrew/USBT00002 /mnt/ext1/USBT00001 | sed "s/^/control /"
        echo "owners $(sh /tmp/g.sh owners /mnt/ext1/USBT00001)"
        echo "xattrs $(sh /tmp/g.sh xattrs /mnt/ext1/USBT00001) $(find /mnt/ext1/USBT00001 | wc -l)"
        sh /tmp/g.sh feats nvme0n1p3 | sed "s/^/feats /"
        sh /tmp/g.sh list nvme0n1p3 /tmp/after.lst
        grep -v "^./home/ariel/USBT00001" /tmp/before.lst > /tmp/b; grep -v "^./home/ariel/USBT00001" /tmp/after.lst > /tmp/a
        cmp -s /tmp/b /tmp/a && echo "lists equal but the title ($(grep -c "^./home/ariel/USBT00001" /tmp/after.lst) title paths)"
        cmp -s /tmp/before.lst /tmp/after.lst || echo "control lists differ"
        diff /tmp/b /tmp/a | head -5 | sed "s/^/diff /"' 2>&1)"
    if grep -qx "rc 0" <<<"$out" && grep -qE "^copy: end ok 3670[0-9]* 4$" <<<"$out" && grep -qx "copy: state swapping" <<<"$out"; then
        pass "e1copy: ariel_copy copy USBT00001 ext1: $(grep -o '^copy: end .*' <<<"$out" | cut -c7-)"
    else fail "e1copy: the copy: $(grep '^rc\|^copy' <<<"$out" | tr '\n' ';')"; fi
    if ro_state "$out" nvme0n1p3 && grep -q "^view write: .*Read-only file system" <<<"$out" &&
       grep -q "^home write: .*Read-only file system" <<<"$out" && grep -qx "rw mounts 0" <<<"$out"; then
        pass "e1copy: after it /run/ariel/ext1-home ro,rescue=nologreplay and /mnt/ext1 ro again, nothing at ext1-rw, writes refused (EROFS)"
    else fail "e1copy: after the copy: $(grep '^mount\|write\|^rw mounts' <<<"$out" | tr '\n' ';')"; fi
    if grep -qx "compared 4 3670[0-9]*" <<<"$out" && ! grep -q "^differs" <<<"$out" && grep -q "^control differs" <<<"$out"; then
        pass "e1copy: the title's 4 files equal to the drive's byte for byte (control: another title compared differs)"
    else fail "e1copy: the comparison: $(grep 'differs\|compared' <<<"$out" | head -6 | tr '\n' ';')"; fi
    if grep -qx "owners 1000:1000 " <<<"$out"; then
        pass "e1copy: every path of home/ariel/USBT00001 owned by 1000:1000"
    else fail "e1copy: the owners: $(grep '^owners' <<<"$out")"; fi
    if grep -qE "^xattrs 0 [1-9][0-9]*$" <<<"$out"; then
        pass "e1copy: no extended attribute (btrfs.* or any) on the $(grep -o '^xattrs 0 [0-9]*' <<<"$out" | cut -d' ' -f3) paths of the copied title (getfattr -d)"
    else fail "e1copy: extended attributes on the copy: $(grep '^xattrs' <<<"$out")"; fi
    if grep -q "^lists equal but the title ([1-9][0-9]* title paths)" <<<"$out" && grep -qx "control lists differ" <<<"$out"; then
        pass "e1copy: the whole volume's list (paths, modes, owners, sizes) unchanged but home/ariel/USBT00001 ($(grep -o '[0-9]* title paths' <<<"$out")); control: with them kept the lists differ"
    else fail "e1copy: the volume's lists: $(grep '^lists\|^control lists\|^diff' <<<"$out" | tr '\n' ';')"; fi
    feats1="$(sed -n 's/^feats //p' <<<"$out")"
    if [ -n "$feats0" ] && [ "$feats0" = "$feats1" ]; then
        pass "e1copy: the features unchanged ($feats1)"
    else fail "e1copy: the features: before '$feats0', after '$feats1'"; fi
    # Control: a chown that fails at end (the owner in begin's record replaced by a name chown
    # cannot resolve, a new folder in the window) makes end fail loudly (exit 1, the name on
    # stderr, BLOCKED made) and the next begin refused. Then BLOCKED removed by hand and the
    # folder removed through the helper, so (c) and e1after see the volume as before.
    out="$(gssh 'W=/usr/lib/arielos/ext1-write
        $W begin > /dev/null 2>&1; echo "cbegin $?"
        mkdir /run/ariel/ext1-rw/ARLX00009 && echo "cmade"
        echo nosuchuser > /run/ariel/ext1-write/owner
        $W end > /dev/null 2> /tmp/ce.err; echo "cend $?"; sed "s/^/cend-err: /" /tmp/ce.err
        echo "cblocked $(ls /run/ariel/ext1-write.blocked 2>/dev/null | wc -l)"
        $W begin > /dev/null 2> /tmp/cb.err; echo "cagain $?"; sed "s/^/cagain-err: /" /tmp/cb.err
        sh /tmp/g.sh state nvme0n1
        rm -f /run/ariel/ext1-write.blocked
        $W begin > /dev/null 2>&1 && rmdir /run/ariel/ext1-rw/ARLX00009 && $W end > /dev/null 2>&1; echo "ccleaned $?"
        echo "cleft $(ls -A /mnt/ext1 | tr "\n" " ")"' 2>&1)"
    if grep -qx "cbegin 0" <<<"$out" && grep -qx "cmade" <<<"$out" && grep -qx "cend 1" <<<"$out" &&
       grep -q "^cend-err: .*chown -R nosuchuser failed on: ARLX00009" <<<"$out" && grep -qx "cblocked 1" <<<"$out" &&
       grep -qx "cagain 1" <<<"$out" && grep -q "^cagain-err: .*an earlier end failed" <<<"$out" && ro_state "$out" nvme0n1p3; then
        pass "control: a chown that fails at end (owner nosuchuser): end exits 1 ('$(grep -o 'chown -R nosuchuser failed on: [^ ]*' <<<"$out" | head -1)'), BLOCKED made, read only again, the next begin refused ('$(grep -o 'an earlier end failed' <<<"$out" | head -1)')"
    else fail "control: the failed chown at end: $(grep -v '^mount' <<<"$out" | tr '\n' ';')"; fi
    if grep -qx "ccleaned 0" <<<"$out" && grep -qx "cleft ARLA00001 USBT00001 " <<<"$out"; then :
    else fail "e1copy: the control's folder could not be removed: $(grep '^ccleaned\|^cleft' <<<"$out" | tr '\n' ';')"; fi
    # (c): the guest killed in the middle of a copy. The copy is held (SIGSTOP, which it takes
    # as a pause) by a loop in the guest once four of its files are in the staging folder (the
    # first three written and synced: sync-every=1 KiB, a syncfs after every chunk), so the kill
    # comes mid-copy whatever the SSH round trip.
    out="$(gssh 'ARIEL_COPY_CTL=slow,sync-every=1 /system/ariel/shell/ariel_copy copy /mnt/usb0/homebrew/USBT00002 ext1 > /tmp/c2.out 2>&1 < /dev/null &
        p=$!; n=0
        while [ "$n" -lt 1200 ] && [ "$(ls /run/ariel/ext1-rw/.copy-USBT00002/data 2>/dev/null | wc -l)" -lt 4 ]; do
            sleep 0.05 2>/dev/null || sleep 1; n=$((n + 1))
        done
        kill -STOP "$p"
        echo "held $(ls /run/ariel/ext1-rw/.copy-USBT00002/data 2>/dev/null | wc -l) files, $(grep -c "^end " /tmp/c2.out) end lines"' 2>&1)"
    stop
    if grep -qE "^held [4-9] files, 0 end lines$|^held 1[0-2] files, 0 end lines$" <<<"$out"; then
        pass "e1copy: the guest killed mid-copy ($(grep -o '^held .*' <<<"$out" | cut -c6-) of USBT00002 in the staging folder)"
    else fail "e1copy: the kill mid-copy: $(tr '\n' ' ' <<<"$out")"; e_ok=0; fi
else
    fail "e1copy: not run (stand-ins $e_ok) or no 'ARIEL-INIT: ready' in ${timeout} s"; stop; e_ok=0
    serial e1copy | grep -E "ARIEL" | tail -12
fi

# Boot e1after: the next boot after the pulled power, and the sweep.
lr="$(hlog e-nvme.img "$p3")"
if [ "$lr" = "$zero" ]; then
    pass "e1after: log_root 0 after the guest was killed mid-copy (the copy's syncfs commits, no log left)"
else fail "e1after: log_root $lr after the kill"; fi
extra=("${e_nvme[@]}")
boot e1after nvme-sys.img
extra=()
if [ "$e_ok" = 1 ] && wait_for e1after "ARIEL-INIT: ready" "$timeout"; then
    gput
    out="$(gssh 'echo "before $(ls -A /mnt/ext1 | tr "\n" " ")"
        o="$(/system/ariel/shell/ariel_copy sweep 2>&1)"; echo "rc $?"; echo "$o" | sed "s/^/sweep: /"
        echo "after $(ls -A /mnt/ext1 | tr "\n" " ")"
        sh /tmp/g.sh state nvme0n1' 2>&1)"
    if serial e1after | grep -qx "ARIEL-REPORT: ext1 nvme0n1p3 home/ariel ro" && [ "$(grep '^before ' <<<"$out" | grep -oE ' [.]copy-[0-9a-f]{16}[.]mark ' | wc -l)" = 1 ] && [ "$(grep '^before ' <<<"$out" | sed -E 's/ [.]copy-[0-9a-f]{16}[.]mark//')" = "before .copy-USBT00002 ARLA00001 USBT00001 " ]; then   # exactly one mark (ariel_copy.c, the records) beside it
        pass "e1after: step 3 again; /mnt/ext1 holds .copy-USBT00002 beside ARLA00001 and USBT00001 (only the staging folder left of the killed copy)"
    else fail "e1after: before the sweep: $(serial e1after | grep '^ARIEL-REPORT: ext1') $(grep '^before' <<<"$out")"; fi
    if grep -qx "rc 0" <<<"$out" && grep -qx "sweep: swept /run/ariel/ext1-rw/.copy-USBT00002" <<<"$out" &&
       grep -qx "sweep: end ok 0 0" <<<"$out" && grep -qx "after ARLA00001 USBT00001 " <<<"$out" && ro_state "$out" nvme0n1p3; then
        pass "e1after: ariel_copy sweep removed it through the helper ('swept /run/ariel/ext1-rw/.copy-USBT00002'), ARLA00001 and USBT00001 left, read only again"
    else fail "e1after: the sweep: $(tr '\n' ';' <<<"$out")"; fi
    poweroff e1after
else
    fail "e1after: not run (stand-ins $e_ok) or no 'ARIEL-INIT: ready' in ${timeout} s"; stop
    serial e1after | grep -E "ARIEL" | tail -12
fi
dd if=e-nvme.img of=e-p3.img bs=1M skip=49 count=256 status=none
nz1="$(btrfs inspect-internal dump-tree e-p3.img 2>/dev/null | grep -c 'extent compression 3 (zstd)')"
flags() { btrfs inspect-internal dump-super "$1" 2>/dev/null | grep -E '^(compat_flags|compat_ro_flags|incompat_flags)' | awk '{print $1, $2}' | tr '\n' ' '; }
if [ "${nz1:-0}" -gt "${nz:-0}" ] && [ -n "$(flags bza.img)" ] && [ "$(flags e-p3.img)" = "$(flags bza.img)" ]; then
    pass "e1after: the copy compressed ($nz1 zstd extents in the volume, $nz before, dump-tree); feature flags as bza.img's ($(flags e-p3.img))"
else fail "e1after: zstd extents $nz1 (before $nz), flags '$(flags e-p3.img)' vs '$(flags bza.img)'"; fi

# Boots e1logn and e1log: the control of notreelog (step 3b's reviews). Two copies of the volume
# after e1after, the same slow copy of USBT00002 killed mid-copy the same way as in e1copy, each
# through a copy of ext1-write with its OPTS line changed, both with commit=600 (no periodic
# commit in the 10 minutes, so only what an fsync forces reaches the disk), so notreelog is the
# only difference between the two: e1logn keeps notreelog and adds commit=600 (log_root must stay
# 0), e1log has notreelog replaced by commit=600 (log_root must be non-zero). ariel_copy no longer
# fsyncs a file (sdk/PROPOSAL-title-copy.md Amendment 1: a syncfs each 64 MiB, which commits); its
# one fsync on ext1 is the target folder's after the swap. So the fsync whose path notreelog
# decides is made in the guest before the kill: a new 4 KiB file in the staging folder, dd
# conv=fsync (busybox has no "sync FILE": FEATURE_SYNC_FANCY off), with the copy held under
# its own budget (no syncfs yet). e1copy's kill, with OPTS as shipped, is the case judged above.
# $1 the boot, $2 its disk image, $3 the sed expression for OPTS; sets lk_out and lk_lr (log_root).
logkill() {
    lk_out=""; lk_lr=""
    cp e-nvme.img "$2" || e_ok=0
    extra=(-drive "if=none,id=el,format=raw,file=$2" -device "nvme,serial=ARIELNVME5,drive=el")
    boot "$1" nvme-sys.img
    extra=()
    if [ "$e_ok" = 1 ] && wait_for "$1" "ARIEL-INIT: ready" "$timeout"; then
        gput
        hmp "$1" "drive_add 0 if=none,id=dt,format=raw,file=usbt.img" >/dev/null
        hmp "$1" "device_add usb-storage,bus=xhci.0,drive=dt,id=ut" >/dev/null
        # 60 s from the hot-add (wait_for counts from t0): a slow boot (ready at 91 s under a
        # loaded host, 2026-12-14) had used the whole budget before the drive came
        t0=$(date +%s)
        wait_for "$1" "^ARIEL-USB: sd[b-z]1: vfat at /mnt/usb0, read only" 60 ||
            fail "$1: the drive: $(serial "$1" | grep '^ARIEL-USB: sd[b-z]' | tr '\n' ' ')"
        lk_out="$(gssh 'sed "'"$3"'" /usr/lib/arielos/ext1-write > /tmp/ext1-write-log && chmod 0755 /tmp/ext1-write-log
            echo "changed $(diff /usr/lib/arielos/ext1-write /tmp/ext1-write-log | grep -c "^+[^+]") $(grep -c "^OPTS=.*notreelog" /tmp/ext1-write-log)"
            ARIEL_COPY_CTL=slow /system/ariel/shell/ariel_copy --ext1-write /tmp/ext1-write-log copy /mnt/usb0/homebrew/USBT00002 ext1 > /tmp/c3.out 2>&1 < /dev/null &
            p=$!; n=0
            while [ "$n" -lt 1200 ] && [ "$(ls /run/ariel/ext1-rw/.copy-USBT00002/data 2>/dev/null | wc -l)" -lt 4 ]; do
                sleep 0.05 2>/dev/null || sleep 1; n=$((n + 1))
            done
            kill -STOP "$p"
            echo "held $(ls /run/ariel/ext1-rw/.copy-USBT00002/data 2>/dev/null | wc -l) files, $(grep -c "^end " /tmp/c3.out) end lines"
            dd if=/dev/urandom of=/run/ariel/ext1-rw/.copy-USBT00002/fsynced.bin bs=4k count=1 conv=fsync 2>/dev/null && echo "fsynced"
            grep " /run/ariel/ext1-rw " /proc/self/mounts | sed "s/^/rwmount /"' 2>&1)"
        stop
        lk_lr="$(hlog "$2" "$p3")"
        return 0
    fi
    fail "$1: not run (stand-ins $e_ok) or no 'ARIEL-INIT: ready' in ${timeout} s"; stop
    serial "$1" | grep -E "ARIEL" | tail -12
    return 1
}
if logkill e1logn e-logn.img 's/^\(OPTS=.*\),notreelog,/\1,notreelog,commit=600,/'; then
    if grep -qx "changed 1 1" <<<"$lk_out" && grep -qx "fsynced" <<<"$lk_out" && grep -qE "^held ([4-9]|1[0-2]) files, 0 end lines$" <<<"$lk_out" &&
       grep -q "^rwmount .*,notreelog,.*commit=600\|^rwmount .*commit=600,.*notreelog" <<<"$lk_out" && [ "$lk_lr" = "$zero" ]; then
        pass "control: with notreelog and commit=600 (one OPTS line changed) the same kill mid-copy ($(grep -o '^held [0-9]* files' <<<"$lk_out" | cut -c6-)) and a file fsync'ed in the staging folder leaves log_root 0"
    else fail "control: the kill with notreelog and commit=600: $(tr '\n' ';' <<<"$lk_out") log_root $lk_lr"; fi
fi
if logkill e1log e-log.img 's/^\(OPTS=.*\),notreelog,/\1,commit=600,/'; then
    if grep -qx "changed 1 0" <<<"$lk_out" && grep -qx "fsynced" <<<"$lk_out" && grep -qE "^held ([4-9]|1[0-2]) files, 0 end lines$" <<<"$lk_out" &&
       grep -q "^rwmount .*,commit=600" <<<"$lk_out" && ! grep -q "^rwmount .*notreelog" <<<"$lk_out" && [ "$lk_lr" != "$zero" ]; then
        pass "control: with commit=600 and notreelog taken out (the only difference from e1logn) the same kill mid-copy ($(grep -o '^held [0-9]* files' <<<"$lk_out" | cut -c6-)) and the file fsync'ed leaves log_root $lk_lr; with notreelog (e1logn) it was 0"
    else fail "control: the kill without notreelog: $(tr '\n' ';' <<<"$lk_out") log_root $lk_lr"; fi
fi

# Judgement 24, a first boot cut after the table, then finished; an old-layout disk left alone.
# The copy has 4 GiB more, as boot 1's, so the cut boot both grows partition 2 and appends 3.
cp "$img" cut.img && truncate -s +4G cut.img
cut_sum0="$(gpt_sum cut.img)"
echo test > layout-test-cut; echo test > no-launcher-x
{ mcopy -i cut.img@@1M layout-test-cut ::ARIEL/layout-test-cut && mcopy -i cut.img@@1M no-launcher-x ::ARIEL/no-launcher; } ||
    fail "cut: the ESP switches"
rm -f layout-test-cut no-launcher-x
boot cut1 cut.img
wait_for cut1 "ARIEL-INIT: ready" "$timeout"; rc=$?
[ "$rc" = 2 ] || stop
cut1="$(python3 -I /work/os/image/disk-grown.py cut.img)"
if [ "$rc" = 2 ] && serial cut1 | grep -q "^ARIEL-INIT: grow test: ARIEL/layout-test-cut on the ESP" &&
   ! serial cut1 | grep -q "^ARIEL-INIT: data " &&
   grep -q " p3_name=ARIEL-GAMES p3_fs=none$" <<<"$cut1" && ! mtype -i cut.img@@1M ::ARIEL/grown >/dev/null 2>&1; then
    pass "cut1: the restart after the table (QEMU exited): partition 3 in the table, no exFAT in it, no ARIEL/grown, no data step"
else fail "cut1: rc $rc, $(serial cut1 | grep '^ARIEL-INIT: grow\|^ARIEL-INIT: data' | tr '\n' ' ') disk: $cut1"; fi
mdel -i cut.img@@1M ::ARIEL/layout-test-cut || fail "cut: mdel of the switch"
boot cut2 cut.img
if wait_for cut2 "ARIEL-INIT: ready" "$timeout"; then
    stop   # no key on this copy: QEMU is stopped (the layout was synced before "ready")
    cut2="$(python3 -I /work/os/image/disk-grown.py cut.img)"
    if serial cut2 | grep -qE "^ARIEL-INIT: grow ok /dev/sda2: ([0-9]+) -> \1 sectors, ARIEL-GAMES /dev/sda3 [0-9]+ sectors exFAT" &&
       ! serial cut2 | grep -q "^ARIEL-INIT: grow test" &&
       grep -q " p3_name=ARIEL-GAMES p3_fs=exfat$" <<<"$cut2" &&
       [ "$(cut -d' ' -f1-4,6-9 <<<"$cut1")" = "$(cut -d' ' -f1-4,6-9 <<<"$cut2")" ] &&
       mtype -i cut.img@@1M ::ARIEL/grown 2>/dev/null | grep -q "^live layout .*, ARIEL-GAMES /dev/sda3 " &&
       serial cut2 | grep -q "^ARIEL-USB: sda3: exfat at /mnt/usb7, read only, the system disk's games partition$"; then
        pass "cut2: the next boot finished it (table unchanged, ext4 grown, exFAT made, ARIEL/grown, ARIEL-GAMES at /mnt/usb7)"
    else fail "cut2: $(serial cut2 | grep '^ARIEL-INIT: grow\|^ARIEL-USB: sda3' | tr '\n' ' ') disk: $cut2"; fi
else fail "cut2: no 'ARIEL-INIT: ready' in ${timeout} s"; stop; fi
# A laid-out disk whose ARIEL/grown was lost (deleted on a PC): ARIEL-GAMES kept, not formatted
# again (the review of 2026-12-16). Judged by the exFAT's VolumeSerialNumber (boot sector offset
# 100, 4 bytes, the exFAT specification 3.1.11; mkfs.exfat makes a new one each format) and by
# the marker's "kept" (the host test's control kept-ignored shows the format path it guards).
p3s="$(sed -n 's/.* p3_first=\([0-9]*\) .*/\1/p' <<<"$cut2")"
serial_of() { od -A n -t x1 -j $(( ${p3s:-0} * 512 + 100 )) -N 4 cut.img | tr -d ' \n'; }
ser0="$(serial_of)"
mdel -i cut.img@@1M ::ARIEL/grown || fail "cut3: mdel of ARIEL/grown"
boot cut3 cut.img
if wait_for cut3 "ARIEL-INIT: ready" "$timeout"; then
    stop   # no key on this copy (see cut2)
    if [ -n "$p3s" ] && [ -n "$ser0" ] && [ "$(serial_of)" = "$ser0" ] &&
       serial cut3 | grep -q "^ARIEL-INIT: grow ok /dev/sda2: .*(kept: already formatted)" &&
       mtype -i cut.img@@1M ::ARIEL/grown 2>/dev/null | grep -q "(kept: already formatted)" &&
       serial cut3 | grep -q "^ARIEL-USB: sda3: exfat at /mnt/usb7, read only, the system disk's games partition$"; then
        pass "cut3: ARIEL/grown deleted: ARIEL-GAMES kept (volume serial $ser0 unchanged, 'kept: already formatted'), the marker written again, mounted at /mnt/usb7"
    else fail "cut3: serial $ser0 -> $(serial_of), $(serial cut3 | grep '^ARIEL-INIT: grow\|^ARIEL-USB: sda3' | tr '\n' ' ')"; fi
else fail "cut3: no 'ARIEL-INIT: ready' in ${timeout} s"; stop; fi
if [ "$(gpt_sum cut.img)" != "$cut_sum0" ]; then
    pass "control: the GPT sum sees the cut copy's new table (before its first boot / after)"
else fail "control: the cut copy's GPT sum did not change"; fi

# The old layout, as a system before 2026-12-16 left it: ARIEL-DATA grown to the disk's end by the
# old bring-up's own commands (sfdisk --relocate gpt-bak-std, then ", +" on partition 2, here the
# build's host sfdisk on the file), ARIEL/grown on the ESP. Its ext4 is not grown here (resize2fs
# would need the partition as a device); the judge is the table and the file system's size.
hsfdisk="$(dirname "$img")/../host/sbin/sfdisk"
cp "$img" old.img && truncate -s +1G old.img
if "$hsfdisk" --relocate gpt-bak-std old.img >/dev/null 2>&1 && echo ', +' | "$hsfdisk" -N 2 old.img >/dev/null 2>&1; then
    echo "grown 2026-12-01T00:00:00Z: 524288 -> old sectors" > grown-old
    echo test > no-launcher-x
    mcopy -i old.img@@1M grown-old ::ARIEL/grown && mcopy -i old.img@@1M no-launcher-x ::ARIEL/no-launcher || fail "old: the ESP files"
    rm -f grown-old no-launcher-x
    old0="$(python3 -I /work/os/image/disk-grown.py old.img)"; old_sum0="$(gpt_sum old.img)"
    boot old old.img
    if wait_for old "ARIEL-INIT: ready" "$timeout"; then
        stop   # no key on this copy (see cut2)
        old1="$(python3 -I /work/os/image/disk-grown.py old.img)"
        if serial old | grep -q "^ARIEL-INIT: grow ok already grown (ARIEL/grown)" && [ "$(gpt_sum old.img)" = "$old_sum0" ] &&
           [ "$old1" = "$old0" ] && grep -q " p3_first=0 " <<<"$old1" && ! serial old | grep -q "^ARIEL-USB: sda3"; then
            pass "old: a disk grown to its end before the live layout: grow ok already grown, its GPT (both copies) byte for byte, no ARIEL-GAMES, nothing at /mnt/usb7"
        else fail "old: $(serial old | grep '^ARIEL-INIT: grow' | tr '\n' ' ') before: $old0 after: $old1"; fi
    else fail "old: no 'ARIEL-INIT: ready' in ${timeout} s"; stop; fi
else fail "old: the old layout could not be made with $hsfdisk"; fi

# Judgement 25: two live disks of one image (sdk/PROPOSAL-ssd-install.md step 2b). A is copy.img
# (booted above: its own GUIDs since boot 1, laid out); B a fresh copy of the image (the image's
# GUIDs, 2 GiB of room, the test key, no launcher), each on the xHCI, B first on the bus and the
# firmware's first boot entry (bootindex 0), A second. The disks are told apart by size (A has
# 4 GiB more, B 2 GiB). Boot twob: the system disk is B by ariel.bootpart (the image's GUID, on B
# only), the marker says so, B gets its own GUIDs (both GPT copies), A is byte for byte unchanged
# (its partitions only mounted read only as drives), and the rule by presence would have taken A
# (blkid's first ARIELBOOT: seen on 2026-12-18, the guest lists the second disk on the bus first;
# the judge requires it, so the case keeps telling the two rules apart). Control, boot twonobp:
# the same disks, the kernel given by QEMU's -kernel (OVMF loads it from fw_cfg: no Hard Drive
# node in its device path, so patch 0006 adds no ariel.bootpart; no bootindex on the disks, which
# -kernel's own entry would clash with): the rule by presence, its line, and A taken. Boot twofresh: two fresh
# copies C and D (the same GUIDs), D the boot entry: exactly one is taken and laid out (new GUIDs),
# the other byte for byte unchanged; the rule is the presence rule naming both when both were in
# at the first look, else ariel.bootpart (whichever came first): both are printed, either passes.
two_disks() {   # $1 first disk file on the bus, $2 second, $3 1 or 2: which is the firmware's first
                # boot entry (bootindex 0), or empty: no bootindex (a boot by -kernel)
    local b1="" b2=""
    case "${3:-}" in 1) b1=,bootindex=0; b2=,bootindex=1 ;; 2) b1=,bootindex=1; b2=,bootindex=0 ;; esac
    two=(-drive "if=none,id=d1,format=raw,file=$1" -device "usb-storage,bus=xhci.0,drive=d1$b1"
         -drive "if=none,id=d2,format=raw,file=$2" -device "usb-storage,bus=xhci.0,drive=d2$b2")
}
sys_sizes() {   # over SSH: "sys <disk> <sectors>" (the system disk) and "presence <part> <sectors>"
                # (blkid's first ARIELBOOT, the presence rule's pick, and its disk's size)
    gssh 'd="$(cat /run/ariel/system-disk)"; echo "sys $d $(cat /sys/block/$d/size)"
        p="$(blkid -c /dev/null -t LABEL=ARIELBOOT -o device | head -n 1)"; p="${p##*/}"
        q="$(basename "$(readlink -f /sys/class/block/$p/..)")"; echo "presence $p $(cat /sys/block/$q/size)"' 2>&1
}
cp "$img" twob.img
echo test > no-launcher
mcopy -i twob.img@@1M key.pub ::ARIEL/authorized_keys && mcopy -i twob.img@@1M no-launcher ::ARIEL/no-launcher ||
    fail "twob: the ESP files"
truncate -s +2G twob.img
a_size=$(( $(stat -c %s copy.img) / 512 )); b_size=$(( $(stat -c %s twob.img) / 512 ))
a_sum0="$(sha256sum copy.img | cut -d' ' -f1)"
a_g1="$(python3 -I /work/os/image/part-guid.py get copy.img 1 2>&1)"
two_disks twob.img copy.img 1
extra=("${two[@]}")
boot twob ""
extra=()
if wait_for twob "ARIEL-INIT: ready" "$timeout"; then
    out="$(sys_sizes)"
    sys_size="$(sed -n 's/^sys [a-z]* //p' <<<"$out")"
    pr_size="$(sed -n 's/^presence [a-z0-9]* //p' <<<"$out")"
    poweroff twob
    b_g1="$(python3 -I /work/os/image/part-guid.py get twob.img 1 2>&1)"; b_g1b="$(python3 -I /work/os/image/part-guid.py get-backup twob.img 1 2>&1)"
    if [ "$sys_size" = "$b_size" ] && [ "$pr_size" = "$a_size" ] && serial twob | grep -qx "ARIEL-SYSTEM-DISK: ariel.bootpart=$bp_host" &&
       serial twob | grep -q "^ARIEL-INIT: disk ok /dev/sd[a-z]: /dev/sd[a-z]1 /dev/sd[a-z]2 (system disk: ariel.bootpart=$bp_host) " &&
       serial twob | grep -qE "^ARIEL-INIT: grow ok /dev/sd[a-z]2: [0-9]+ -> [0-9]+ sectors, ARIEL-GAMES " &&
       [[ "$b_g1" =~ ^[0-9a-f-]{36}$ ]] && [ "$b_g1" != "$bp_host" ] && [ "$b_g1" != "$a_g1" ] && [ "$b_g1b" = "$b_g1" ]; then
        pass "twob: B (never booted) chosen by ariel.bootpart=$bp_host beside A, where the presence rule would take A ($(sed -n 's/^presence //p' <<<"$out") sectors); laid out, B's ESP GUID now $b_g1 (A's $a_g1)"
    else fail "twob: $(tr '\n' ' ' <<<"$out") B $b_size A $a_size; B's GUID '$b_g1' backup '$b_g1b'; $(serial twob | grep '^ARIEL-SYSTEM-DISK\|^ARIEL-INIT: disk\|^ARIEL-INIT: grow' | tr '\n' ' ')"; fi
    if [ "$(sha256sum copy.img | cut -d' ' -f1)" = "$a_sum0" ]; then
        pass "twob: A, the other Ariel disk, byte for byte unchanged"
    else fail "twob: A changed while B was the system disk"; fi
else fail "twob: no 'ARIEL-INIT: ready' in ${timeout} s"; stop; serial twob | grep -E "ARIEL" | tail -8; fi

# The control: no ariel.bootpart (QEMU's -kernel), the same two disks.
two_disks twob.img copy.img ""
extra=("${two[@]}" -kernel "$(dirname "$img")/bzImage")
boot twonobp ""
extra=()
if wait_for twonobp "ARIEL-INIT: ready" "$timeout"; then
    out="$(sys_sizes)"
    if [ "$(sed -n 's/^sys [a-z]* //p' <<<"$out")" = "$a_size" ] && ! serial twonobp | grep -q "ariel\.bootpart=" &&
       serial twonobp | grep -qx "ARIEL-SYSTEM-DISK: by presence: no ariel.bootpart on the command line" &&
       serial twonobp | grep -q "^ARIEL-INIT: disk ok /dev/sd[a-z]: .* (system disk: by presence: no ariel.bootpart on the command line) "; then
        pass "control: twonobp, no ariel.bootpart (the kernel by -kernel): A taken, not B; $(serial twonobp | grep -o '^ARIEL-INIT: disk ok [^[]*' | cut -c13- | sed 's/ *$//')"
    else fail "control: twonobp: $(tr '\n' ' ' <<<"$out") (A $a_size, B $b_size); $(serial twonobp | grep '^ARIEL-SYSTEM-DISK\|^ARIEL-INIT: disk\|bootpart' | tr '\n' ' ')"; fi
    poweroff twonobp
else fail "control: twonobp: no 'ARIEL-INIT: ready' in ${timeout} s"; stop; serial twonobp | grep -E "ARIEL|ariel" | tail -8; fi

# Two never-booted disks of one image.
for x in c d; do
    cp "$img" "two$x.img"
    mcopy -i "two$x.img@@1M" key.pub ::ARIEL/authorized_keys && mcopy -i "two$x.img@@1M" no-launcher ::ARIEL/no-launcher ||
        fail "two$x: the ESP files"
done
truncate -s +1G twoc.img; truncate -s +3G twod.img
c_sum0="$(sha256sum twoc.img | cut -d' ' -f1)"; d_sum0="$(sha256sum twod.img | cut -d' ' -f1)"
two_disks twoc.img twod.img 2
extra=("${two[@]}")
boot twofresh ""
extra=()
if wait_for twofresh "ARIEL-INIT: ready" "$timeout"; then
    poweroff twofresh
    c_g="$(python3 -I /work/os/image/part-guid.py get twoc.img 1 2>&1)"; d_g="$(python3 -I /work/os/image/part-guid.py get twod.img 1 2>&1)"
    c_same=0; d_same=0
    [ "$(sha256sum twoc.img | cut -d' ' -f1)" = "$c_sum0" ] && c_same=1
    [ "$(sha256sum twod.img | cut -d' ' -f1)" = "$d_sum0" ] && d_same=1
    rule="$(serial twofresh | sed -n 's/^ARIEL-SYSTEM-DISK: //p')"
    if [ $((c_same + d_same)) = 1 ] && { { [ "$c_same" = 1 ] && [ "$c_g" = "$bp_host" ] && [ "$d_g" != "$bp_host" ]; } ||
                                         { [ "$d_same" = 1 ] && [ "$d_g" = "$bp_host" ] && [ "$c_g" != "$bp_host" ]; }; } &&
       { [ "$rule" = "ariel.bootpart=$bp_host" ] ||
         grep -qE "^by presence: ARIELBOOT with PARTUUID $bp_host on several devices: sd[a-z]1 sd[a-z]1$" <<<"$rule"; }; then
        pass "twofresh: one disk taken and given its own GUIDs ($([ "$c_same" = 1 ] && echo "D: $d_g" || echo "C: $c_g")), the other byte for byte unchanged; rule: $rule"
    else fail "twofresh: C unchanged $c_same ($c_g), D unchanged $d_same ($d_g), rule '$rule'"; fi
else fail "twofresh: no 'ARIEL-INIT: ready' in ${timeout} s"; stop; serial twofresh | grep -E "ARIEL" | tail -8; fi
rm -f no-launcher twob.img twoc.img twod.img

# Judgement 27: a USB drive that does not answer, on copies of the image.
out="$(bash "$(dirname "$0")/stuck-drive-test.sh" "$img" 2>&1)" || bad=$((bad+1))
grep '^PASS\|^FAIL' <<<"$out" || fail "stuck-drive-test: $(tail -3 <<<"$out" | tr '\n' ' ')"

# Judgement 28: the fonts and the option files in the running system, and an update that brings the fonts.
out="$(bash "$(dirname "$0")/boot-fonts-test.sh" "$img" 2>&1)" || bad=$((bad+1))
grep '^PASS\|^FAIL' <<<"$out" || fail "boot-fonts-test: $(tail -3 <<<"$out" | tr '\n' ' ')"

# The controls. Each boot ends when OVMF reaches its network boot (observed: it tries the disk,
# then "Start PXE over IPv4"), or at the timeout; the init must never have started.
pxe=">>Start PXE over IPv4"
boot nodisk ""
wait_for nodisk "$pxe|ARIEL-INIT" "$timeout"; stop
if ! serial nodisk | grep -q "ARIEL-INIT\|ArielOS" && serial nodisk | grep -qF "$pxe" \
   && ! serial nodisk | grep -q "USB HARDDRIVE"; then
    pass "control: no disk, no USB disk boot option and no marker (OVMF went on to PXE)"
else fail "control: no disk"; serial nodisk | grep -E "ARIEL|BdsDxe" | tail -5; fi

cp "$img" nomz.img
cp "$(dirname "$img")/bzImage" noMZ.efi
dd if=/dev/zero of=noMZ.efi bs=2 count=1 conv=notrunc status=none
mcopy -o -i nomz.img@@1M noMZ.efi ::EFI/BOOT/BOOTX64.EFI
boot nomz nomz.img
wait_for nomz "$pxe|ARIEL-INIT" "$timeout"; stop
refused="$(serial nomz | grep -o 'BdsDxe: failed to load Boot[0-9A-F]* "UEFI QEMU QEMU USB HARDDRIVE[^"]*".*: Not Found')"
if ! serial nomz | grep -q "ARIEL-INIT\|ArielOS" && [ -n "$refused" ]; then
    pass "control: BOOTX64.EFI with its MZ zeroed, OVMF refuses it ($(cut -c1-60 <<<"$refused")...)"
else fail "control: MZ zeroed"; serial nomz | grep -E "ARIEL|BdsDxe" | tail -5; fi

echo "qemu-test: $bad failure(s)"
[ "$bad" -eq 0 ]

#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# The system's fonts and the titles' option files in the running system, and an update that brings the fonts
# (sdk/PROPOSAL-font.md, Amendment 1; docs/TITLE-PATCHES.md). In QEMU, on a copy of the image, each boot through
# the firmware and the boot partition's own boot loader, the stand-in in the launcher's place (ARIEL/launcher-test):
#
#   boot-fonts-test.sh IMAGE
#
# IMAGE: the disk image, with its bzImage and boot-fonts/ beside it. ariel-run --check-fonts opens each file as
# libSceFont does (system/libs/font_files.c).
#
#   old    the disk as an earlier system left it: two CJK fonts missing, the third with a byte changed; in the guest
#          no boot-fonts, an ariel-update that knows no fonts, and the lock file that 0.1.1 leaves. The check names each of the three and exits 1; the 12 small ones open
#          (the control of "new"). Then what `ariel sync` runs and sends (tools/ariel.py itself), a new system file
#          with it: the three fonts and the system are put in place
#   new    the next boot: the new system file started; 15 of 15 open; the board says all three to `ariel sync`,
#          which then sends none; no mount of the boot partition is left. A check started while the partition is
#          mounted read-write waits and then opens all. While a process holds the partition as a title with a font
#          open does, another check still opens all, an update is refused with the systems untouched, the new
#          system is still marked good, and the shutdown still writes the launcher's log there
# Exit 0: all as said.
set -uo pipefail
img="$(readlink -f "$1")"
images="$(dirname "$img")"; here="$(cd "$(dirname "$0")" && pwd)"
tools="$here/../../tree/tools"
port=2224
timeout="${ARIEL_QEMU_TIMEOUT:-180}"
bad=0
ck() { if [ "$1" = 0 ]; then echo "PASS boot-fonts: $2"; else echo "FAIL boot-fonts: $2"; bad=$((bad + 1)); fi; }
w="$(mktemp -d -p /build)"; cd "$w" || exit 2
qemu_pid=""
trap 'kill -9 $qemu_pid 2>/dev/null; cd /; rm -rf "$w"' EXIT
accel=tcg,thread=single; cpu=max       # os/image/qemu-test.sh says why
[ -w /dev/kvm ] && { accel=kvm; cpu=host; }
ssh-keygen -q -t ed25519 -N '' -C ariel-test -f key
gssh() { ssh -i key -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o BatchMode=yes -o ConnectTimeout=30 \
    -o LogLevel=ERROR -p "$port" root@127.0.0.1 "$@"; }
serial() { { tr -d '\r' < "$1.serial"; } 2>/dev/null; }
boot() {   # $1 name; 0 when the system is ready
    local n="$1" t0
    cp /usr/share/OVMF/OVMF_VARS_4M.fd vars
    qemu-system-x86_64 -machine q35 -accel "$accel" -cpu "$cpu" -m 4G -smp 4 -display none -no-reboot -monitor none \
        -serial "file:$n.serial" -device qemu-xhci,id=xhci -nic "user,model=virtio-net-pci,hostfwd=tcp:127.0.0.1:$port-:22" \
        -drive if=pflash,format=raw,unit=0,readonly=on,file=/usr/share/OVMF/OVMF_CODE_4M.fd \
        -drive if=pflash,format=raw,unit=1,file=vars -device i6300esb -action watchdog=debug \
        -drive if=none,id=boot,format=raw,file=disk.img -device usb-storage,bus=xhci.0,drive=boot > "$n.qemu" 2>&1 &
    qemu_pid=$!
    t0=$SECONDS
    until serial "$n" | grep -q "ARIEL-INIT: ready"; do
        [ $((SECONDS - t0)) -lt "$timeout" ] && kill -0 $qemu_pid 2>/dev/null ||
            { ck 1 "$n: not ready"; serial "$n" | tail -5; cat "$n.qemu"; return 1; }
        sleep 1
    done
}
off() {   # the guest powered off, and QEMU's end
    gssh poweroff > /dev/null 2>&1
    for _ in $(seq 60); do kill -0 $qemu_pid 2>/dev/null || break; sleep 1; done
    kill -9 $qemu_pid 2>/dev/null; wait $qemu_pid 2>/dev/null
}
run=/system/ariel/system/ariel-run

# The new system: the image's own, 512 zero bytes longer (another file with another hash, the same kernel), and beside it what
# os/build.sh leaves in os/out.
mkdir -p out/fonts
{ cat "$images/bzImage"; head -c 512 /dev/zero; } > out/arielos-9.efi
cp "$images"/boot-fonts/* out/fonts/; cp "$images/boot-fonts.sha256" out/arielos-9.fonts
new="$(sha256sum < out/arielos-9.efi | cut -d' ' -f1)"
ariel() {   # tools/ariel.py's own functions: "script", or "send" with the board's lines on stdin
    python3 -I - "$tools" "$1" "$here/../br2-external/board/arielos/rootfs-overlay/usr/lib/arielos/boot-fonts" 3<&0 <<'PY'
import os, sys
from pathlib import Path
sys.path.insert(0, sys.argv[1])
sys.dont_write_bytecode = True
import ariel
ariel.BOOT_FONTS = Path(sys.argv[3])   # os/ is not under the tree in the builder
efi = Path("out/arielos-9.efi")
size, sha = ariel.update_file_facts(efi)
if sys.argv[2] == "script":
    print(ariel.update_remote_script(efi.name, sha, False, size))
else:
    said = os.fdopen(3, encoding="utf-8").read().splitlines()
    sys.stdout.buffer.write(b"go\n" + ariel.update_tar(efi, ariel.boot_fonts(efi), said))
PY
}
script="$(ariel script < /dev/null)"
said() { gssh "$script" <<<"stop" 2>/dev/null; }      # the board's lines before the file, nothing sent

# ---- old
cp --sparse=always "$img" disk.img
echo shown > launcher-test
mcopy -i disk.img@@1M key.pub ::ARIEL/authorized_keys && mcopy -i disk.img@@1M launcher-test ::ARIEL/launcher-test || exit 2
light="$(sed -n 's/.*  \(NotoSansCJK-Light-.*\)/\1/p' out/arielos-9.fonts)"
regular="$(sed -n 's/.*  \(NotoSansCJK-Regular-.*\)/\1/p' out/arielos-9.fonts)"
bold="$(sed -n 's/.*  \(NotoSansCJK-Bold-.*\)/\1/p' out/arielos-9.fonts)"
cp "out/fonts/$bold" damaged; printf 'X' | dd of=damaged bs=1 seek=9000000 conv=notrunc status=none
mdel -i disk.img@@1M "::ARIEL/fonts/$light" "::ARIEL/fonts/$regular" && mcopy -o -i disk.img@@1M damaged "::ARIEL/fonts/$bold" || exit 2
truncate -s +1G disk.img
if boot old; then
    out="$(gssh "$run --check-fonts; echo exit \$?" 2>&1)"
    dev="$(gssh cat /run/ariel/esp-dev)"
    grep -qF "ARIEL/fonts/$light on the boot partition ($dev) cannot be opened: No such file" <<<"$out" &&
        grep -qF "ARIEL/fonts/$regular on the boot partition ($dev) cannot be opened: No such file" <<<"$out" &&
        grep -qF "ARIEL/fonts/$bold on the boot partition ($dev) is damaged: its SHA-256" <<<"$out" &&
        grep -q "12 of the system's 15 font files opened" <<<"$out" && grep -qx "exit 1" <<<"$out"
    ck $? "control: two fonts missing and one damaged: each named, 12 of 15 open, exit 1: $(grep "opened$\|^exit" <<<"$out" | tr '\n' ' ')"
    gssh "cd /system/ariel/system/title-options && sha256sum *" > options 2>&1
    ( cd "$tools/../system/title-options" && sha256sum *.json ) | cmp -s - options
    ck $? "the titles' option files beside ariel-run: $(wc -l < options), the tree's"
    # a system from before the fonts: no boot-fonts, and its part of ariel-update cut out
    out="$(gssh "rm /usr/lib/arielos/boot-fonts; : > /run/ariel/update.lock; sed -i '/^# 1b\\. /,/^# 2\\. /{/^# 2\\. /!d}' /usr/bin/ariel-update; grep -c 'boot-fonts\" ' /usr/bin/ariel-update" 2>&1)"
    [ "$out" = 0 ]; ck $? "the guest made as before the fonts (lines left: $out)"
    said > lines; ariel send < lines > send
    out="$(gssh "$script" < send 2>&1)"
    [ "$(grep -c "fonts: NotoSansCJK-.* written$" <<<"$out")" = 3 ] && grep -q "^ARIEL-UPDATE: done: .*$new" <<<"$out"
    ck $? "ariel sync's script and tar ($(stat -c %s send) bytes): three fonts written, then the system: $(grep -c "written$" <<<"$out") written, $(tail -n 1 <<<"$out" | cut -c1-70)"
    off
fi
mdir -b -i disk.img@@1M ::ARIEL/fonts ::EFI/BOOT | tr '\n' ' '; echo
[ "$(mdir -b -i disk.img@@1M ::ARIEL/fonts ::EFI/BOOT | grep -c .)" = 4 ]; ck $? "the boot partition holds the three fonts and BOOTX64.EFI, no .NEW and no .OLD"
name="9-${new:0:12}"
[ "$(mdir -b -i disk.img@@1M ::ARIEL/SYSTEM | grep -c .)" = 2 ] && mdir -b -i disk.img@@1M ::loader/entries | tr -d '\r' | grep -qF "arielos-$name+3.conf"
ck $? "beside the earlier system the new one, with its three starts"

# ---- new
if boot new; then
    out="$(gssh "$run --check-fonts; echo exit \$?; grep -c \"^\$(cat /run/ariel/esp-dev) \" /proc/mounts" 2>&1)"
    [ "$(grep -c "NotoSansCJK-.* on the boot partition.*: [0-9]* bytes, checked in" <<<"$out")" = 3 ] &&
        grep -q "15 of the system's 15 font files opened" <<<"$out" && grep -qx "exit 0" <<<"$out" && [ "$(tail -n 1 <<<"$out")" = 0 ]
    ck $? "15 of 15 fonts open where libSceFont opens them, no mount left: $(grep "opened$\|^exit" <<<"$out" | tr '\n' ' ')"
    said > lines; ariel send < lines > send
    [ "$(grep -c "font on the boot partition:" lines)" = 3 ] && [ "$(tail -c +4 send | tar -tf - | grep -c '^fonts/')" = 0 ]
    ck $? "the board says its three fonts, ariel sync sends none again"
    # a writer: the partition mounted read-write for 5 s
    out="$(gssh "mkdir -p /tmp/w && mount -t vfat \$(cat /run/ariel/esp-dev) /tmp/w && { (sleep 5; umount /tmp/w) & }
        $run --check-fonts; echo exit \$?" 2>&1)"
    grep -q "is being written: waiting for it" <<<"$out" && grep -qx "exit 0" <<<"$out"
    ck $? "a check during a write waits for it, then opens all: $(grep "waiting\|opened$\|^exit" <<<"$out" | tr '\n' ' ')"
    # a holder, as a title is: the partition read only, a font open, the mount itself detached
    out="$(gssh "mount -t vfat -o ro \$(cat /run/ariel/esp-dev) /tmp/w && setsid sh -c 'exec 3< /tmp/w/ARIEL/fonts/$light; exec sleep 1000' > /dev/null 2>&1 < /dev/null &
        sleep 1; umount -l /tmp/w; $run --check-fonts; echo exit \$?" 2>&1)"
    grep -qx "exit 0" <<<"$out"; ck $? "a second program opens all while the first holds a font"
    printf '\0' >> out/arielos-9.efi; script="$(ariel script < /dev/null)"
    out="$(ariel send < lines | gssh "$script; echo exit \$?" 2>&1; gssh "pidof sleep > /dev/null && echo held")"
    grep -q "^ARIEL-UPDATE: refused: the boot partition .* does not mount (a title that is running may hold it" <<<"$out" &&
        ! grep -q "^ARIEL-UPDATE: done" <<<"$out" && grep -qx held <<<"$out"
    ck $? "an update while a title holds a font is refused, said why: $(grep refused <<<"$out" | cut -c1-90)"
    off
    serial new | grep -q "^ARIEL-INIT: launcher log ok ARIEL/launcher.log (poweroff)"
    ck $? "the launcher's log is written at the shutdown all the same: $(serial new | grep -o 'ARIEL-INIT: launcher log.*' | tail -1)"
    mcopy -o -i disk.img@@1M ::ARIEL/launcher.log log && mcopy -o -i disk.img@@1M "::ARIEL/SYSTEM/$name.efi" efi && grep -q "saved at the poweroff" log &&
        [ "$(sha256sum < efi | cut -d' ' -f1)" = "$new" ]
    ck $? "after it the log is this one, and the system file the one installed"
    entries="$(mdir -b -i disk.img@@1M ::loader/entries | tr -d '\r' | sed 's,.*/,,' | grep -F "$name" | tr '\n' ' ')"
    [ "$entries" = "arielos-$name.conf " ]; ck $? "the new system is marked good, the partition held: $entries"
    dd if=disk.img of=esp.img bs=1M skip=1 count=256 status=none; "$images/../host/sbin/fsck.fat" -n esp.img > fsck.log 2>&1
    ck $? "the boot partition's FAT is clean: $(tail -n 1 fsck.log)"
fi
echo "boot-fonts-test: $bad failure(s)"
[ "$bad" = 0 ]

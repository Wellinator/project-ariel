#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# The CJK fonts that a system file carries, from it to the boot partition at a start (sdk/PROPOSAL-font.md, Amendment 2;
# usr/lib/arielos/boot-fonts), the fonts and the titles' option files in the running system. In QEMU, on a copy of the
# image, each boot through the firmware and the boot partition's own boot loader, the stand-in in the launcher's place
# (ARIEL/launcher-test):
#
#   boot-fonts-test.sh IMAGE [OLD_IMAGE]
#
# IMAGE: the disk image, with its bzImage and boot-fonts/ beside it. ariel-run --check-fonts opens each file as
# libSceFont does (system/libs/font_files.c). ARIEL_FONT_CASES chooses cases ("write cut").
#
#   write     two fonts missing, one short: the launcher starts without waiting, a check started meanwhile waits and then
#             opens 15 of 15, the partition holds the three. Then the partition held: read only by a title, a second
#             check opens all and an update is refused; to write by another program, an update is refused; free again, it
#             is installed
#   new       that new system's start: nothing to write; marked good and the launcher's log written although a title holds
#             the partition; the FAT clean
#   cut       the power cut while the fonts are written: the next start writes them
#   full      no room: 15 of 15 open, from RAM, and it is said
#   readonly  a drive that takes no write: the same
#   broken    the control: the fonts damaged inside the system's file, none on the partition: 12 of 15, each named
#   old       with OLD_IMAGE only (the published 0.1.1): its own ariel-update takes this system file as `ariel sync`
#             sends it (tools/ariel.py); the new system writes the fonts and is marked good, then takes one more system of
#             its size: the boot partition's room with two of them, the fonts and the logs
# Exit 0: all as said.
set -uo pipefail
img="$(readlink -f "$1")"; old="${2:+$(readlink -f "$2")}"
images="$(dirname "$img")"; here="$(cd "$(dirname "$0")" && pwd)"
tools="$here/../../tree/tools"
port=2224
timeout="${ARIEL_QEMU_TIMEOUT:-180}"
bad=0
ck() { if [ "$1" = 0 ]; then echo "PASS boot-fonts: $2"; else echo "FAIL boot-fonts: $2"; bad=$((bad + 1)); fi; }
wanted() { [ -z "${ARIEL_FONT_CASES:-}" ] || [[ " $ARIEL_FONT_CASES " == *" $1 "* ]]; }
w="$(mktemp -d -p /build)"; cd "$w" || exit 2
qemu_pid=""
trap 'kill -9 $qemu_pid 2>/dev/null; cd /; rm -rf "$w"' EXIT
accel=tcg,thread=single; cpu=max       # os/image/qemu-test.sh says why
[ -w /dev/kvm ] && { accel=kvm; cpu=host; }
ssh-keygen -q -t ed25519 -N '' -C ariel-test -f key
gssh() { ssh -i key -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o BatchMode=yes -o ConnectTimeout=30 \
    -o LogLevel=ERROR -p "$port" root@127.0.0.1 "$@"; }
serial() { { tr -d '\r' < "$1.serial"; } 2>/dev/null; }
wait_for() {   # $1 a boot's name, $2 the text on its serial line
    local t0=$SECONDS
    until serial "$1" | grep -q "$2"; do
        [ $((SECONDS - t0)) -lt "$timeout" ] && kill -0 $qemu_pid 2>/dev/null ||
            { ck 1 "$1: no '$2'"; serial "$1" | tail -5; cat "$1.qemu"; return 1; }
        sleep 0.5
    done
}
start() {   # $1 name, $2 the drive's further options
    cp /usr/share/OVMF/OVMF_VARS_4M.fd vars
    qemu-system-x86_64 -machine q35 -accel "$accel" -cpu "$cpu" -m 4G -smp 4 -display none -no-reboot -monitor none \
        -serial "file:$1.serial" -device qemu-xhci,id=xhci -nic "user,model=virtio-net-pci,hostfwd=tcp:127.0.0.1:$port-:22" \
        -drive if=pflash,format=raw,unit=0,readonly=on,file=/usr/share/OVMF/OVMF_CODE_4M.fd \
        -drive if=pflash,format=raw,unit=1,file=vars -device i6300esb -action watchdog=debug \
        -drive "if=none,id=boot,format=raw,file=disk.img${2:-}" -device usb-storage,bus=xhci.0,drive=boot > "$1.qemu" 2>&1 &
    qemu_pid=$!
}
boot() { start "$@"; wait_for "$1" "ARIEL-INIT: ready"; }
off() {   # the guest powered off, and QEMU's end
    gssh poweroff > /dev/null 2>&1
    for _ in $(seq 90); do kill -0 $qemu_pid 2>/dev/null || break; sleep 1; done
    kill -9 $qemu_pid 2>/dev/null; wait $qemu_pid 2>/dev/null
}
esp() { local c="$1"; shift; "$c" -i disk.img@@1M "$@"; }
disk() {   # $1 the image: a disk with this test's key and the stand-in
    rm -f disk.img; cp --sparse=always "$1" disk.img; truncate -s +1G disk.img
    echo shown > launcher-test
    esp mcopy key.pub ::ARIEL/authorized_keys && esp mcopy launcher-test ::ARIEL/launcher-test
}
no_fonts() { esp mdel "::ARIEL/fonts/$light" "::ARIEL/fonts/$regular" "::ARIEL/fonts/$bold"; }
on_esp() {   # exactly the three fonts, each with its hash
    rm -rf got; mkdir got; esp mcopy -s ::ARIEL/fonts got && [ "$(ls got/fonts | wc -l)" = 3 ] && (cd got/fonts && sha256sum -c --quiet "$w/fonts.sha256") 2>&1
}
run=/system/ariel/system/ariel-run
check="$run --check-fonts; echo exit \$?"
short() { grep "opened$\|^exit\|waiting" <<<"$1" | tr '\n' ' '; }
uptime_of() { sed -n "s/.*$2.*\[t=\([0-9.]*\)s\].*/\1/p" <<<"$(serial "$1")" | tail -1; }
fonts_done() { gssh 'n=0; until flock -n /run/ariel/fonts.lock true || [ $n -ge 300 ]; do n=$((n + 1)); sleep 1; done; grep ARIEL-FONTS /run/ariel/init.log'; }

awk '{print $1 "  " $2}' "$images/boot-fonts.list" > fonts.sha256
light="$(sed -n 's/.*  \(NotoSansCJK-Light-.*\)/\1/p' fonts.sha256)"
regular="$(sed -n 's/.*  \(NotoSansCJK-Regular-.*\)/\1/p' fonts.sha256)"
bold="$(sed -n 's/.*  \(NotoSansCJK-Bold-.*\)/\1/p' fonts.sha256)"
# The next system: this one, 512 zero bytes longer (another file with another hash; the kernel and its fonts the same).
mkdir out; { cat "$images/bzImage"; head -c 512 /dev/zero; } > out/arielos-9.efi
new="$(sha256sum < out/arielos-9.efi | cut -d' ' -f1)"; name="9-${new:0:12}"
send() { gssh "cat > /tmp/arielos-9.efi; ariel-update /tmp/arielos-9.efi $new; echo exit \$?; rm /tmp/arielos-9.efi" < out/arielos-9.efi 2>&1; }

if wanted write || wanted new; then
    disk "$img"; head -c 9000000 "$images/boot-fonts/$bold" > cut-font
    esp mdel "::ARIEL/fonts/$light" "::ARIEL/fonts/$regular" && esp mcopy -o cut-font "::ARIEL/fonts/$bold" || exit 2
    if boot write; then
        out="$(gssh "$check" 2>&1)"
        grep -q "the system is writing its fonts on the boot partition: waiting for it" <<<"$out" && grep -q "15 of the system's 15 font files opened" <<<"$out" && grep -qx "exit 0" <<<"$out"
        ck $? "a check started while the fonts are written waits, then opens all: $(short "$out")"
        said="$(fonts_done)"; echo "$said"
        grep -q "ARIEL-FONTS: ok written and read back in .*$light $regular $bold\|ARIEL-FONTS: ok written and read back in" <<<"$said" && gssh "test ! -e /run/ariel/fonts"
        ck $? "the three written by the system itself, no copy in RAM"
        l="$(serial write | grep -n "ARIEL-INIT: launcher started" | cut -d: -f1)"; f="$(serial write | grep -n "ARIEL-FONTS: ok written" | cut -d: -f1)"
        [ -n "$l" ] && [ -n "$f" ] && [ "$l" -lt "$f" ]; ck $? "the launcher was started before they were done (lines $l, $f of the serial log; at $(uptime_of write "launcher started") s)"
        out="$(gssh "$check; grep -c \"^\$(cat /run/ariel/esp-dev) \" /proc/mounts" 2>&1)"
        [ "$(grep -c "NotoSansCJK-.* on the boot partition.*: [0-9]* bytes, checked in" <<<"$out")" = 3 ] && [ "$(tail -n 1 <<<"$out")" = 0 ]
        ck $? "the three open from the boot partition, no mount left: $(short "$out")"
        gssh "cd /system/ariel/system/title-options && sha256sum *" > options 2>&1
        ( cd "$tools/../system/title-options" && sha256sum *.json ) | cmp -s - options
        ck $? "the titles' option files beside ariel-run: $(wc -l < options), the tree's"
        # a holder, as a title is: the partition read only, a font open, the mount itself detached
        gssh "mkdir -p /tmp/w; mount -t vfat -o ro \$(cat /run/ariel/esp-dev) /tmp/w && setsid sh -c 'exec 3< /tmp/w/ARIEL/fonts/$light; exec sleep 1000' > /dev/null 2>&1 < /dev/null &
            sleep 1; umount -l /tmp/w" > /dev/null 2>&1
        out="$(gssh "$check" 2>&1)"
        grep -qx "exit 0" <<<"$out"; ck $? "a second program opens all while the first holds a font"
        out="$(send)"
        grep -q "^ARIEL-UPDATE: refused: the boot partition .* does not mount (a title that is running may hold it" <<<"$out" && grep -qx "exit 1" <<<"$out"
        ck $? "an update while a title holds a font is refused, said why: $(grep refused <<<"$out" | cut -c1-90)"
        gssh "killall sleep; sleep 1; mount -t vfat \$(cat /run/ariel/esp-dev) /tmp/w" 2>/dev/null
        out="$(send)"
        grep -q "^ARIEL-UPDATE: refused: the boot partition .* does not mount to be read (another program" <<<"$out" && grep -qx "exit 1" <<<"$out"
        ck $? "an update beside another program's mount to write is refused: $(grep refused <<<"$out" | cut -c1-110)"
        out="$(gssh "umount /tmp/w"; send)"
        grep -q "^ARIEL-UPDATE: done: $name" <<<"$out"; ck $? "control: free again, it is installed: $(tail -n 2 <<<"$out" | cut -c1-80 | tr '\n' ' ')"
        off
        said="$(on_esp)"; ck $? "the boot partition holds the three, each with its hash, and nothing else $said"
    fi
    if wanted new && boot new; then
        out="$(fonts_done)"
        grep -q "ARIEL-FONTS: ok all 3 are on the boot partition" <<<"$out" && ! grep -q "to be written" <<<"$out"; ck $? "the new system's start: nothing to write"
        gssh "mkdir -p /tmp/w; mount -t vfat -o ro \$(cat /run/ariel/esp-dev) /tmp/w && setsid sh -c 'exec 3< /tmp/w/ARIEL/fonts/$light; exec sleep 1000' > /dev/null 2>&1 < /dev/null &
            sleep 1; umount -l /tmp/w" > /dev/null 2>&1
        wait_for new "is marked good"; ck $? "marked good although a title holds a font"
        off
        serial new | grep -q "^ARIEL-INIT: launcher log ok ARIEL/launcher.log (poweroff)"; ck $? "and the launcher's log written at the shutdown"
        esp mcopy -o ::ARIEL/launcher.log log && esp mcopy -o "::ARIEL/SYSTEM/$name.efi" efi && grep -q "saved at the poweroff" log && [ "$(sha256sum < efi | cut -d' ' -f1)" = "$new" ]
        ck $? "after it the log is this one, and the system file the one installed"
        entries="$(esp mdir -b ::loader/entries | tr -d '\r' | sed 's,.*/,,' | grep -F "$name" | tr '\n' ' ')"
        [ "$entries" = "arielos-$name.conf " ]; ck $? "its entry has no counter: $entries"
        dd if=disk.img of=esp.img bs=1M skip=1 count=256 status=none; "$images/../host/sbin/fsck.fat" -n esp.img > fsck.log 2>&1
        ck $? "the boot partition's FAT is clean: $(tail -n 1 fsck.log)"; rm -f esp.img
    fi
fi

if wanted cut; then
    disk "$img" && no_fonts || exit 2
    if boot cut; then
        for _ in $(seq 240); do out="$(gssh 'ls /run/ariel/update-esp/ARIEL/fonts 2>/dev/null' 2>/dev/null)"; [ "$(grep -c NEW <<<"$out")" -ge 2 ] && break; sleep 0.5; done
        kill -9 $qemu_pid; wait $qemu_pid 2>/dev/null
        out="$(esp mdir -b ::ARIEL/fonts | tr -d '\r' | sed 's,.*/,,' | tr '\n' ' ')"
        [[ "$out" == *.NEW* ]] && [[ "$out" != *"ttc "* ]]; ck $? "the power cut in the middle: no font under its name, left: $out"
        if boot again; then
            out="$(fonts_done)"; grep -q "ARIEL-FONTS: ok written and read back" <<<"$out"; ck $? "the next start writes them"
            off; said="$(on_esp)"; ck $? "the boot partition holds the three and no .NEW $said"
        fi
    fi
fi

in_ram() {   # $1 the case, $2 the reason's text
    local out said; said="$(fonts_done)"; echo "$said"
    grep -q "ARIEL-FONTS: FAIL not on the boot partition: .*$2.*In RAM until the restart" <<<"$said"; ck $? "$1: said, with the reason"
    out="$(gssh "$check; ls /run/ariel/fonts | wc -l" 2>&1)"
    grep -q "15 of the system's 15 font files opened" <<<"$out" && [ "$(grep -c "^\[font\] /run/ariel/fonts/NotoSansCJK-" <<<"$out")" = 3 ] && [ "$(tail -n 1 <<<"$out")" = 3 ]
    ck $? "$1: 15 of 15 open, the three from RAM: $(short "$out")"
    serial "$1" | grep -q "ARIEL-INIT: launcher started"; ck $? "$1: the launcher runs"
}
if wanted full; then
    disk "$img" && no_fonts || exit 2
    free="$(esp mdir :: | tr -d ' \r' | sed -n 's/^\([0-9]*\)bytesfree$/\1/p')"
    head -c $((free - 40000000)) /dev/zero > filler; esp mcopy filler ::filler || exit 2; rm filler
    if boot full; then in_ram full "KiB free, the fonts and the logs need"; off; fi
fi
if wanted readonly; then
    disk "$img" && no_fonts || exit 2
    if boot readonly ",readonly=on"; then in_ram readonly "takes no write"; off; fi
fi
if wanted broken; then
    disk "$img" && no_fonts || exit 2
    sys="$(esp mdir -b ::ARIEL/SYSTEM | tr -d '\r' | sed 's,.*/,,')"
    cp "$images/bzImage" broken.efi; size="$(stat -c %s broken.efi)"
    for at in 2000000 14000000 25000000; do printf 'XXXXXXXX' | dd of=broken.efi bs=1 seek=$((size - at)) conv=notrunc status=none; done
    esp mcopy -o broken.efi "::ARIEL/SYSTEM/$sys" || exit 2; rm broken.efi
    if boot broken; then
        said="$(fonts_done)"; out="$(gssh "$check" 2>&1)"
        [ "$(grep -c "NotoSansCJK-.* on the boot partition (.*) cannot be opened: No such file" <<<"$out")" = 3 ] && grep -q "12 of the system's 15 font files opened" <<<"$out" && grep -qx "exit 1" <<<"$out"
        ck $? "control: the fonts damaged in the system's file: each named, $(short "$out")"
        grep -q "ARIEL-FONTS: FAIL .*Nor in RAM: .*A title that opens one stops" <<<"$said"; ck $? "and said at the start: $(tail -n 1 <<<"$said" | cut -c1-160)"
        off
    fi
fi

if [ -n "$old" ] && wanted old; then
    disk "$old" || exit 2
    cp "$images/bzImage" out/arielos-8.efi; first="$(sha256sum < out/arielos-8.efi | cut -d' ' -f1)"
    script="$(python3 -I -c 'import sys; sys.path.insert(0, sys.argv[1]); sys.dont_write_bytecode = True; import ariel; print(ariel.update_remote_script("arielos-8.efi", sys.argv[2]))' "$tools" "$first")"
    if boot old; then
        echo "old: $(gssh 'cat /etc/arielos-version; ls /usr/lib/arielos/boot-fonts 2>&1' | tr '\n' ' ')"
        out="$({ echo go; cat out/arielos-8.efi; } | gssh "$script" 2>&1)"
        grep -q "^ARIEL-UPDATE: done: 8-${first:0:12}" <<<"$out"; ck $? "its own ariel-update takes the system with its fonts: $(tail -n 1 <<<"$out" | cut -c1-110)"
        off
    fi
    if boot first; then
        out="$(fonts_done)"; echo "$out"; grep -q "ARIEL-FONTS: ok written and read back" <<<"$out"; ck $? "the new system writes the fonts, no network asked"
        wait_for first "is marked good"; ck $? "and is marked good"
        out="$(send)"; grep -q "^ARIEL-UPDATE: done: $name" <<<"$out"; ck $? "it takes one more system of its size: $(tail -n 2 <<<"$out" | cut -c1-110 | tr '\n' ' ')"
        off
        echo "the boot partition then: $(esp mdir -b ::ARIEL/SYSTEM | tr -d '\r' | tr '\n' ' '), $(esp mdir :: | grep 'bytes free' | tr -s ' ')"
    fi
    if boot last; then
        out="$(gssh "$check" 2>&1)"; grep -q "15 of the system's 15" <<<"$out"; ck $? "which starts, 15 of 15: $(short "$out")"; off
        said="$(on_esp)"; ck $? "the boot partition holds the three $said"
    fi
fi
echo "boot-fonts-test: $bad failure(s)"
[ "$bad" = 0 ]

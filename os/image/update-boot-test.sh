#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# The two systems of the boot partition, started for real in QEMU + OVMF
# (sdk/PROPOSAL-system-update.md, point 3 and "From 0.1.0"). Run by `os/build.sh test-update`, through
# update-lanes.sh: one run of this file is one group of cases.
#
#   update-boot-test.sh IMAGE BZIMAGE HOST_SFDISK OLD.img.xz OUT_DIR
#
# IMAGE, BZIMAGE and OLD (the published 0.1.0) are only read; everything runs on copies. In a group, one
# QEMU at a time, one emulated USB disk and one variable store for the whole life of the disk, as on a board.
# The other systems are BZIMAGE with some bytes after its end: the same kernel, another SHA-256.
#
#   1. 0.1.0's own ariel-update puts this build in its place, over SSH; a save, a user's file and a game
#      are planted first and hashed again in every system that follows;
#   2. this build finds itself in BOOTX64.EFI; QEMU killed inside the move leaves it bootable; the next
#      start finishes the move, and the one after comes through the loader;
#   3. a good update: an ariel-update killed at work first (the next one is done), then on trial, marked good
#      once the launcher (the stand-in, which says that its first frame was shown) has been up for 60 s;
#   4. a system that panics (rdinit=/broken on its entry): three starts, then the previous one, which
#      says who failed, and that it left no word; the next restart does not try it again;
#   5. a system whose launcher ends at once (the real one: no GPU here): PID 1 restarts the board three
#      times, then the previous one. Control: the same launcher ending in the good system restarts nothing;
#   6. the safe mode (ARIEL/no-launcher): marked good at the end of the bring-up;
#   7. control: the panicking system without a counter never gives way (4 panics, one more than the tries);
#   8. the variable store: no record of the loader's vendor GUID after all that, "default @saved" (which
#      makes the unpatched loader write one, loader-trial.sh (d)) included. Control: a record given that
#      GUID is seen by the reader;
#   9. a disk of 2026-12-16 or before (boot partition of 512 MiB, no ARIEL-GAMES) with the published 0.1.0 in
#      it, updated by that 0.1.0's own ariel-update, moves too; a save, a user's file and a title in
#      /user/app kept;
#  10. no monitor (three starts; the launcher started again all the time, said once) and a screen the launcher cannot use
#      (one; the launcher off): none restarted by PID 1, the entry back at 3 starts after each; then a monitor that comes
#      late in the same start: with a launcher that fails, the try used after all; with a frame, marked good;
#  11. a launcher that never has a first frame: a restart asked before its 60 s gives the try back; then three
#      starts restarted by PID 1 at 60 s, and the previous system, which says "launcher-hung";
#  12. a restart asked in the first minute with the first frame shown: marked good;
#  13. two entries of one system, as a power cut in "good" or "again" leaves them, for the real loader: a good system
#      starts and the next update removes the second; one on trial that panics gives way after 5 starts at most.
#      Control: with a number used twice (+3 beside +2-1) the loader cannot rename, and it never gives way;
#  14. a launcher that fails, then shows a frame, and a restart asked: not good, the try used; one that shows a frame,
#      ends, and is followed by one that shows none: hung after its 60 s, the earlier frame not counted; a restart
#      asked before the launcher is started: the try used; the previous system then says "unknown".
#  15. a whole update made in the launcher's own screen (update-screen-test.sh, which says how).
# ARIEL_UPDATE_GROUP: 1 (cases 1 to 8, one disk), 10 (10 to 13, one disk), 9, 14 or 15. ARIEL_UPDATE_PORT: the port of
# 127.0.0.1 for the guest's SSH. "RAN n": case n came to its end, passed or not; update-lanes.sh wants one of each.
# Not judged here: the board's firmware, a power cut at every single write (update-test.sh does that on
# a folder), the launcher's real drawing. In 10 to 14 the stand-in plays the launcher, with its exit status and
# its file: that the real one gives them (no connector connected; the first flip) is shell/on_screen_test.c's,
# on a made-up card, and the board's.
set -uo pipefail
img="$1"; new_efi="$2"; hsfdisk="$3"; old_xz="$4"; out="$5"
limit="${ARIEL_QEMU_TIMEOUT:-300}"      # seconds to "ready"; TCG was ready at 20 to 40 s
code=/usr/share/OVMF/OVMF_CODE_4M.fd
vars=/usr/share/OVMF/OVMF_VARS_4M.fd
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
group="${ARIEL_UPDATE_GROUP:?update-lanes.sh runs this file, one group at a time}"
port="${ARIEL_UPDATE_PORT:-2222}"
work="/build/_utest/$group"
[[ " 1 9 10 14 15 " == *" $group "* ]] || { echo "update-boot-test: no group $group"; exit 2; }
rm -rf "$work" && mkdir -p "$work" "$out" && cd "$work" || exit 2
exec > >(tee "$out/test.log") 2>&1
bad=0
pass() { echo "PASS [$(( $(date +%s) - begin )) s] $*"; }
fail() { echo "FAIL [$(( $(date +%s) - begin )) s] $*"; bad=$((bad + 1)); }
begin=$(date +%s)
want() { [ "$group" = "$1" ]; }
ran() { printf 'RAN %s\n' "$@"; }
end() {
    [ -z "$pid" ] || stop
    cp -f ./*.serial ./*.qemu store.txt launcher.log requests.log "$out/" 2>/dev/null
    cd / && rm -rf "$work"
    echo "update-boot-test: group $group, $bad failure(s), $(( $(date +%s) - begin )) s"
    [ "$bad" = 0 ]; exit
}

# --- the disk from outside -------------------------------------------------------------------
sum() { sha256sum "$1" | cut -d' ' -f1; }
espsum() { mtype -i "$1@@1M" "::$2" 2>/dev/null | sha256sum | cut -d' ' -f1; }
names() { mdir -b -i "$1@@1M" "::$2" 2>/dev/null | sed 's,.*/,,' | tr -d '\r' | grep . | sort | paste -sd' ' -; }
short() { sum "$1" | cut -c1-12; }

# --- QEMU -------------------------------------------------------------------------------------
pid=""; ser=""; disk=""; from=0
boot() {   # $1 name, $2 disk, $3 variable store. No -no-reboot: a restart goes through the firmware
    ser="$1.serial"; disk="$2"; from=0; : > "$ser"
    qemu-system-x86_64 -machine q35 -accel tcg,thread=single -cpu max -m 4G -smp 4 -display none \
        -monitor none -drive "if=pflash,format=raw,unit=0,readonly=on,file=$code" \
        -drive "if=pflash,format=raw,unit=1,file=$3" -device qemu-xhci,id=xhci \
        -nic "user,model=virtio-net-pci,hostfwd=tcp:127.0.0.1:$port-:22" \
        -device i6300esb -action watchdog=debug -rtc base=utc -serial "file:$ser" \
        -drive "if=none,id=boot,format=raw,file=$2" -device usb-storage,bus=xhci.0,drive=boot \
        > "$1.qemu" 2>&1 &
    pid=$!
}
stop() { kill -9 "$pid" 2>/dev/null; wait "$pid" 2>/dev/null; pid=""; }
text() { tail -c "+$((from + 1))" "$ser" | tr -d '\r'; }       # the serial line since mark
mark() { from=$(stat -c %s "$ser"); }
count() { text | grep -acE "$1"; }
seen() {   # $1 regex, $2 how many, $3 seconds
    local t; t=$(date +%s)
    while [ $(( $(date +%s) - t )) -lt "$3" ]; do
        [ "$(count "$1")" -ge "$2" ] && return 0
        kill -0 "$pid" 2>/dev/null || return 2
        sleep 1
    done
    return 1
}
started() { text | grep -a 'Command line:' | sed -n 's/.*ariel\.system=\([^ ]*\).*/\1/p; t; s/.*/none/p' | paste -sd' ' -; }
ready='^ARIEL-INIT: ready'
panic='Kernel panic - not syncing'
gaveup='^ARIEL-INIT: launcher FAIL gave up'
ssh-keygen -q -t ed25519 -N '' -C ariel-test -f key
g() {
    ssh -i key -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o BatchMode=yes \
        -o ConnectTimeout=${patience:-30} -o LogLevel=ERROR -p "$port" root@127.0.0.1 "$@"
}
# The system looks at its fonts on the boot partition at every start, and writes them at the first on a disk without them
# (usr/lib/arielos/boot-fonts): meanwhile a second mount of another kind, and an update, are refused.
fonts_end() { g '[ ! -e /run/ariel/fonts.lock ] || flock /run/ariel/fonts.lock true'; }
onesp() { fonts_end; g "mkdir -p /run/t && mount -t vfat \$(cat /run/ariel/esp-dev) /run/t && { cd /run/t; $1; }; r=\$?; cd /; sync -f /run/t; umount /run/t; exit \$r"; }
send() { g "cat > /tmp/$2" < "$1"; }      # a file into the guest's RAM
restart() { mark; g reboot > /dev/null 2>&1; }
update() {   # $1 file, $2 its version, $3 "--reboot" or empty: prints ariel-update's lines
    send "$1" "arielos-$2.efi" || return 1
    fonts_end
    mark
    g "ariel-update $3 /tmp/arielos-$2.efi $(sum "$1")" 2>&1 | tee update.out | sed 's/^/     guest: /'
    grep -q '^ARIEL-UPDATE: done: ' update.out
}
plant='cat /system_data/ariel-test-save /user/ariel-test-file /mnt/usb7/ariel-test-game/data.bin | sha256sum | cut -c1-64'
kept() {
    local h; h="$(g "$plant" 2>/dev/null)"
    [ "$h" = "$planted" ] && pass "$1: the planted save, user file and game unchanged" || fail "$1: the planted files hash to '$h', not $planted"
}
sow() {   # $1 case: a save, a user's file and a game planted in the guest, $planted their hash
    g 'set -e; mount -o remount,rw /mnt/usb7; mkdir -p /mnt/usb7/ariel-test-game
       dd if=/dev/urandom of=/mnt/usb7/ariel-test-game/data.bin bs=1M count=8 2>/dev/null
       dd if=/dev/urandom of=/system_data/ariel-test-save bs=1k count=300 2>/dev/null
       dd if=/dev/urandom of=/user/ariel-test-file bs=1k count=700 2>/dev/null
       sync; mount -o remount,ro /mnt/usb7' || fail "$1: the save, the file and the game could not be planted"
    planted="$(g "$plant")"
    [ "${#planted}" = 64 ] && [ "$planted" != "$(sha256sum < empty | cut -d' ' -f1)" ] &&
        pass "$1: $(g cat /etc/arielos-version) runs; a save, a user's file and a game planted (${planted:0:12})" || fail "$1: planted: '$planted'"
}
returned() {   # $1 case, $2 version, $3 name, $4 why
    local r; r="$(g cat /run/ariel/system-returned 2>/dev/null | paste -sd' ' -)"
    [ "$r" = "version=$2 system=$3 why=$4" ] && pass "$1: /run/ariel/system-returned: $r" || fail "$1: system-returned '$r', expected version=$2 system=$3 why=$4"
}

cat > store.py <<'PY'
# The records of the variable area (EDK2 MdeModulePkg/Include/Guid/VariableFormat.h, as loader-trial.sh),
# deleted ones too. argv[2] "plant": BootOrder's record gets the loader's vendor GUID (the control).
import struct, sys, uuid
b = bytearray(open(sys.argv[1], "rb").read())
assert b[40:44] == b"_FVH", "no firmware volume"
p = struct.unpack_from("<H", b, 48)[0]
size = struct.unpack_from("<I", b, p + 16)[0]
end, p = p + size, p + 28
loader = uuid.UUID("4a67b082-0a4c-41cf-b6c7-440b29bb8c4f")
while p + 60 <= end and b[p:p + 2] == b"\xaa\x55":
    n, d = struct.unpack_from("<II", b, p + 36)
    name = bytes(b[p + 60:p + 60 + n]).decode("utf-16-le").rstrip("\0")
    if len(sys.argv) > 2 and name == "BootOrder":
        b[p + 44:p + 60] = loader.bytes_le
    g = uuid.UUID(bytes_le=bytes(b[p + 44:p + 60]))
    print("LOADER" if g == loader else "other", name, g)
    p = (p + 60 + n + d + 3) & ~3
PY

# --- the files --------------------------------------------------------------------------------
v="$(sed -n 's/.*arielos-\(.*\)\.img$/\1/p' <<<"$img")"
cp "$new_efi" a.efi
{ cat a.efi; printf 'ariel-test-B\0\0\0\0'; } > b.efi
{ cat a.efi; printf 'ariel-test-C\0\0\0\0'; } > c.efi
{ cat a.efi; printf 'ariel-test-D\0\0\0\0'; } > d.efi
A="$v-$(short a.efi)"; B="9.0.1-$(short b.efi)"; C="9.0.2-$(short c.efi)"; D="9.0.3-$(short d.efi)"
echo "update-boot-test: $img; systems: $A, $B, $C, $D"
mcopy -n -i "$img@@1M" ::EFI/BOOT/BOOTX64.EFI loader.efi || { fail "no BOOTX64.EFI in the image"; end; }
loader="$(sum loader.efi)"
[ "$(names "$img" ARIEL/SYSTEM)" = "$A.efi" ] && [ "$(espsum "$img" "ARIEL/SYSTEM/$A.efi")" = "$(sum a.efi)" ] &&
    pass "the image holds $A.efi, this build's bzImage, behind the loader" || fail "the image's ARIEL/SYSTEM: $(names "$img" ARIEL/SYSTEM)"
: > empty
if want 1; then
xz -dc "$old_xz" > m.img && truncate -s +1G m.img || { fail "$old_xz does not unpack"; end; }
mcopy -i m.img@@1M key.pub ::ARIEL/authorized_keys && mcopy -i m.img@@1M empty ::ARIEL/launcher-test || { fail "the ESP files"; end; }
old_sum="$(espsum m.img EFI/BOOT/BOOTX64.EFI)"
cp "$vars" m.vars

# --- 1. the published 0.1.0 updates itself to this build --------------------------------------
boot m1 m.img m.vars
seen "$ready" 1 "$limit" || { fail "1: 0.1.0 is not ready"; end; }
v_old="$(g cat /etc/arielos-version)"
sow 1
if update a.efi "$v" --reboot && seen "$ready" 1 "$limit"; then
    n="$(g cat /etc/arielos-commit /etc/arielos-version 2>/dev/null | paste -sd' ' -)"
    [ "$(started)" = none ] && [ "$(count 'ARIEL-SYSTEM: BOOTX64.EFI is the system itself')" -ge 1 ] &&
        pass "1: $v_old's own ariel-update put this build in BOOTX64.EFI and it started ($n), to be moved" ||
        fail "1: started '$(started)', $(text | grep -a 'ARIEL-SYSTEM' | paste -sd'|' -)"
else fail "1: the update from $v_old"; end; fi
kept 1
ran 1

# --- 2. the move, cut, then done ---------------------------------------------------------------
t=$(date +%s); cut=0
while [ $(( $(date +%s) - t )) -lt 300 ]; do
    if [ -n "$(names m.img ARIEL/SYSTEM)" ]; then stop; cut=1; break; fi
    sleep 0.1
done
[ -z "$pid" ] || stop
now="$(espsum m.img EFI/BOOT/BOOTX64.EFI)"
echo "INFO 2: at the cut: ARIEL/SYSTEM '$(names m.img ARIEL/SYSTEM)', EFI/BOOT '$(names m.img EFI/BOOT)', entries '$(names m.img loader/entries)'"
[ "$cut" = 1 ] && [ "$now" = "$(sum a.efi)" ] && [ "$now" != "$old_sum" ] &&
    pass "2: QEMU killed inside the move: BOOTX64.EFI is still this build" || fail "2: cut $cut, BOOTX64.EFI ${now:0:12}"
boot m2 m.img m.vars
seen '^ARIEL-SYSTEM: moved: ' 1 $((limit + 120)) || { fail "2: not moved after the cut: $(text | grep -a 'ARIEL-SYSTEM' | paste -sd'|' -)"; end; }
seen '^ARIEL-INIT: system ok settled' 1 30 || fail "2: PID 1 does not say it is settled"
[ "$(espsum m.img EFI/BOOT/BOOTX64.EFI)" = "$loader" ] && [ "$(names m.img EFI/BOOT)" = BOOTX64.EFI ] &&
    [ "$(names m.img ARIEL/SYSTEM)" = "$A.efi" ] && [ "$(espsum m.img "ARIEL/SYSTEM/$A.efi")" = "$(sum a.efi)" ] &&
    [ "$(names m.img loader/entries)" = "arielos-$A.conf" ] &&
    pass "2: the start after the cut moved it: the loader in BOOTX64.EFI, $A its one system, no counter" ||
    fail "2: EFI/BOOT '$(names m.img EFI/BOOT)', SYSTEM '$(names m.img ARIEL/SYSTEM)', entries '$(names m.img loader/entries)'"
restart
seen "$ready" 1 "$limit" && [ "$(started)" = "$A" ] && [ "$(count "ARIEL-SYSTEM: $A runs\$")" -ge 1 ] &&
    pass "2: the next start came through the loader: ariel.system=$A" || fail "2: started '$(started)'"
kept 2
ran 2

# --- 3. a good update --------------------------------------------------------------------------
# An ariel-update killed (-9) while it copies: its lock and its mount must not stop the next one.
send b.efi arielos-9.0.1.efi
k="$(g 'ariel-update /tmp/arielos-9.0.1.efi '"$(sum b.efi)"' > /dev/null 2>&1 & p=$!
   n=0; until ls /run/ariel/update-esp/ARIEL/SYSTEM/9.0.1-* > /dev/null 2>&1 || [ $n -ge 600 ]; do n=$((n + 1)); usleep 50000; done
   kill -9 $p && echo killed; grep -c " /run/ariel/update-esp " /proc/mounts
   n=0; until flock -n /run/ariel/update.lock true || [ $n -ge 120 ]; do n=$((n + 1)); sleep 1; done; echo free' 2>&1 | paste -sd' ' -)"
[ "$k" = "killed 1 free" ] && pass "3: an ariel-update killed inside its copy left the partition mounted; the lock went with its last process" || fail "3: the killed ariel-update: '$k'"
update b.efi 9.0.1 --reboot || { fail "3: ariel-update"; end; }
seen "$ready" 1 "$limit" && [ "$(started)" = "$B" ] && [ "$(names m.img loader/entries)" = "arielos-$A.conf arielos-$B+2-1.conf" ] &&
    pass "3: $B starts first, on trial: $(names m.img loader/entries)" || fail "3: started '$(started)', $(names m.img loader/entries)"
up0=$(date +%s)
seen "^ARIEL-SYSTEM: $B is marked good" 1 240 && seen '^ARIEL-INIT: system ok settled' 1 30 &&
    [ "$(names m.img loader/entries)" = "arielos-$A.conf arielos-$B.conf" ] &&
    pass "3: marked good $(( $(date +%s) - up0 )) s after ready: $(names m.img loader/entries)" || fail "3: not marked good: $(names m.img loader/entries)"
kept 3
ran 3

# --- 4. a system that panics -------------------------------------------------------------------
update c.efi 9.0.2 "" || { fail "4: ariel-update"; end; }
[ "$(names m.img ARIEL/SYSTEM)" = "$B.efi $C.efi" ] && pass "4: $C took $A's place, the running $B stays" || fail "4: $(names m.img ARIEL/SYSTEM)"
onesp "sed -i 's,^options .*,& rdinit=/broken,' 'loader/entries/arielos-$C+3.conf'" || fail "4: the entry could not be broken"
restart
# No init ran, so no watchdog is armed: only CONFIG_PANIC_TIMEOUT restarts it. Its "Rebooting in 10 seconds"
# never reaches the serial line of this PREEMPT_RT kernel (seen 2026-12-26), so the value is check-config.sh's.
seen "$ready" 1 $((limit * 2)); r=$?
[ $r = 0 ] && [ "$(count "$panic")" = 3 ] && [ "$(started)" = "$C $C $C $B" ] &&
    [ "$(names m.img loader/entries)" = "arielos-$B.conf arielos-$C+0-3.conf" ] &&
    pass "4: three panics, each restarted by the kernel itself, then $B: $(names m.img loader/entries)" ||
    fail "4: rc $r, $(count "$panic") panics, started '$(started)', $(names m.img loader/entries)"
returned 4 9.0.2 "$C" no-start
[ "$(espsum m.img "ARIEL/SYSTEM/$B.efi")" = "$(sum b.efi)" ] && pass "4: $B's file unchanged" || fail "4: $B's file changed"
restart
seen "$ready" 1 "$limit" && [ "$(started)" = "$B" ] && [ "$(count "$panic")" = 0 ] &&
    pass "4: the next restart starts $B again, the failed one is not tried" || fail "4: started '$(started)'"
kept 4
ran 4

# --- 5. a system whose launcher never comes up -------------------------------------------------
onesp "rm ARIEL/launcher-test" || fail "5: ARIEL/launcher-test"
update d.efi 9.0.3 --reboot || { fail "5: ariel-update"; end; }
seen "$ready" 4 $((limit * 3)); r=$?
seen "$gaveup" 4 120 || r=5
[ $r = 0 ] && [ "$(started)" = "$D $D $D $B" ] && [ "$(count '^ArielOS: this new system never brought its launcher up')" = 3 ] &&
    [ "$(count "$panic")" = 0 ] && [ "$(names m.img loader/entries)" = "arielos-$B.conf arielos-$D+0-3.conf" ] &&
    pass "5: the launcher gave up in $D and PID 1 restarted the board, three times; then $B" ||
    fail "5: rc $r, started '$(started)', $(names m.img loader/entries)"
returned 5 9.0.3 "$D" launcher-ended
# Longer than any of the three restarts above took after its give-up (they follow it at once).
sleep 45
[ "$(count 'Command line:')" = 4 ] && g true && pass "5: control: the same launcher gave up in $B, a good system: no restart in 45 s, SSH answers" ||
    fail "5: control: $(count 'Command line:') starts, started '$(started)'"
kept 5
ran 5

# --- 6. the safe mode ---------------------------------------------------------------------------
onesp ": > ARIEL/no-launcher" || fail "6: ARIEL/no-launcher"
update d.efi 9.0.3 --reboot || { fail "6: ariel-update (a system that used its starts is installed again)"; end; }
seen "^ARIEL-SYSTEM: $D is marked good" 1 "$limit" && [ "$(started)" = "$D" ] && [ "$(count 'launcher skipped: ARIEL/no-launcher')" -ge 1 ] &&
    seen '^ARIEL-INIT: system ok settled' 1 30 && [ "$(names m.img loader/entries)" = "arielos-$B.conf arielos-$D.conf" ] &&
    pass "6: with ARIEL/no-launcher $D is marked good at the end of the bring-up" || fail "6: started '$(started)', $(names m.img loader/entries)"
kept 6
ran 6

# --- 7. control: no counter; 8. the store --------------------------------------------------------
onesp "sed -i 's,^options .*,& rdinit=/broken,' 'loader/entries/arielos-$D.conf' && echo 'default @saved' >> loader/loader.conf" || fail "7: the entry could not be broken"
restart
seen "$panic" 4 $((limit * 2)); r=$?; stop
[ $r = 0 ] && [[ "$(started)" != *"$B"* ]] && [ "$(names m.img loader/entries)" = "arielos-$B.conf arielos-$D.conf" ] &&
    pass "7: control: without a counter the panicking $D starts again and again (4 panics), $B never" || fail "7: rc $r, started '$(started)'"
python3 -I store.py m.vars > store.txt
grep -q '^other BootOrder ' store.txt && ! grep -q '^LOADER' store.txt &&
    pass "8: the variable store: $(wc -l < store.txt) records, none of the loader's, 'default @saved' included" || fail "8: $(grep -c '^LOADER' store.txt) records of the loader's: $(grep '^LOADER' store.txt | paste -sd'|' -)"
python3 -I store.py m.vars plant > planted.txt && grep -q '^LOADER BootOrder ' planted.txt &&
    pass "8: control: a record with the loader's GUID is seen" || fail "8: control: the reader does not see it"
ran 7 8
rm -f m.img
fi

if want 9; then
# --- 9. the layout of 2026-12-16 and before: a boot partition of 512 MiB, ARIEL-DATA to the end ---
# The table by the published image's own (type, name), the sizes as they were; ARIEL/grown present, so nothing
# is laid out. Its BOOTX64.EFI and its ARIEL-DATA are the published 0.1.0's.
xz -dc "$old_xz" > old.img && mcopy -n -i old.img@@1M ::EFI/BOOT/BOOTX64.EFI old.efi || { fail "9: $old_xz"; end; }
"$hsfdisk" -d old.img > gpt.txt || fail "9: the image's table cannot be read"
field() { sed -n "s/^[^ ]*img$1 .*$2=\([^,]*\).*/\1/p" gpt.txt | tr -d ' "'; }
p2_start="$(field 2 start)"; p2_size="$(field 2 size)"
truncate -s 1100M w.img
printf 'label: gpt\nstart=2048, size=1048576, type=%s, name=ARIELBOOT\nstart=1050624, size=%s, type=%s, name=ARIEL-DATA\n' \
    "$(field 1 type)" "$p2_size" "$(field 2 type)" | "$hsfdisk" w.img > /dev/null || fail "9: sfdisk"
truncate -s 512M p1.img && "${hsfdisk%/*}/mkfs.fat" -F 32 -n ARIELBOOT p1.img > /dev/null || { fail "9: mkfs.fat"; end; }
mmd -i p1.img ::EFI ::EFI/BOOT ::ARIEL && mcopy -i p1.img old.efi ::EFI/BOOT/BOOTX64.EFI &&
    mcopy -i p1.img empty ::ARIEL/no-launcher && mcopy -i p1.img key.pub ::ARIEL/authorized_keys || fail "9: the ESP files"
echo "grown 2026-12-01T00:00:00Z: 524288 -> old sectors" > grown; mcopy -i p1.img grown ::ARIEL/grown || fail "9: ARIEL/grown"
dd if=p1.img of=w.img bs=1M seek=1 conv=notrunc,sparse 2>/dev/null
dd if=old.img of=w.img bs=512 skip="$p2_start" count="$p2_size" seek=1050624 conv=notrunc,sparse 2>/dev/null
rm -f p1.img old.img
cp "$vars" w.vars
boot w1 w.img w.vars
seen "$ready" 1 "$limit" || { fail "9: 0.1.0 is not ready"; end; }
g 'set -e; mkdir -p /user/app/PPSA00001
   dd if=/dev/urandom of=/user/app/PPSA00001/eboot.bin bs=1M count=4 2>/dev/null
   dd if=/dev/urandom of=/system_data/ariel-test-save bs=1k count=300 2>/dev/null
   dd if=/dev/urandom of=/user/ariel-test-file bs=1k count=700 2>/dev/null; sync' || fail "9: the files could not be planted"
plant='cat /system_data/ariel-test-save /user/ariel-test-file /user/app/PPSA00001/eboot.bin | sha256sum | cut -c1-64'
planted="$(g "$plant")"
[ "$(started)" = none ] && [ "${#planted}" = 64 ] && [ "$planted" != "$(sha256sum < empty | cut -d' ' -f1)" ] &&
    pass "9: $(g cat /etc/arielos-version) runs from a boot partition of 512 MiB; a save, a user's file and a title planted (${planted:0:12})" || fail "9: planted: '$planted'"
update a.efi "$v" --reboot || { fail "9: the update from 0.1.0"; end; }
seen '^ARIEL-SYSTEM: moved: ' 1 $((limit + 60)) && seen "$ready" 1 60 && seen '^ARIEL-INIT: system ok settled' 1 30 || fail "9: not moved: $(text | grep -a 'ARIEL-SYSTEM\|ARIEL-INIT: .*FAIL' | paste -sd'|' -)"
restart
seen "$ready" 1 "$limit" && [ "$(started)" = "$A" ] && [ "$(espsum w.img EFI/BOOT/BOOTX64.EFI)" = "$loader" ] &&
    [ "$(names w.img loader/entries)" = "arielos-$A.conf" ] &&
    pass "9: a disk with a boot partition of 512 MiB moved and starts through the loader" || fail "9: started '$(started)', $(names w.img loader/entries)"
kept 9
ran 9
stop; rm -f w.img
fi

# --- 10. to 12. a trial with no monitor, with no first frame, and cut short by the user -----------------
play() { onesp "echo $1 > ARIEL/launcher-test" || { fail "$1: ARIEL/launcher-test"; return 1; }; }    # what the stand-in does from the next start on
played() {   # $1 what the stand-in does: t.img, a new disk of this build, and its variable store
    cp "$img" t.img && truncate -s +1G t.img && cp "$vars" t.vars && echo "$1" > play.txt &&
        mcopy -i t.img@@1M key.pub ::ARIEL/authorized_keys && mcopy -i t.img@@1M play.txt ::ARIEL/launcher-test
}
if want 10; then
played no-monitor || { fail "10: the disk"; end; }
boot t1 t.img t.vars
tries() { g 'cat /run/ariel/launcher.log* | grep -c "^ARIEL-LAUNCHER: start "'; }       # the launcher's starts in this boot
waits='^ARIEL-INIT: launcher waits: no monitor connected'
seen "$ready" 1 "$limit" && seen "$waits" 1 60; r=$?; sleep 30; k="$(tries)"
[ $r = 0 ] && [ "${k:-0}" -ge 5 ] && [ "$(count "$waits")" = 1 ] && [ "$(count "$gaveup")" = 0 ] && [ "$(started)" = "$A" ] && [ "$(names t.img loader/entries)" = "arielos-$A.conf" ] &&
    pass "10: control: $A, a good system, with no monitor: $k starts of the launcher, said once, no give-up, nothing counted" || fail "10: $A: rc $r, '$k' starts, started '$(started)', $(names t.img loader/entries)"
update b.efi 9.0.1 --reboot || { fail "10: ariel-update"; end; }
said="$waits"
for n in 1 2 3 4; do
    # 20 s more than the verdict: a restart by PID 1 would follow it at once
    seen "^ARIEL-SYSTEM: $B stays on trial" 1 "$limit" && seen '^ARIEL-INIT: system ok no evidence' 1 30; r=$?; sleep 20
    [ $r = 0 ] && [ "$(started)" = "$B" ] && [ "$(count "$said")" = 1 ] && k="$(tries)" && { [ $n = 4 ] || [ "$k" -ge 6 ]; } &&
        [ "$(names t.img loader/entries)" = "arielos-$A.conf arielos-$B+3-$n.conf" ] && [ "$(names t.img ARIEL/SYSTEM)" = "$A.efi $B.efi" ] &&
        pass "10: start $n, '$said': $k starts of the launcher, no restart in 20 s, SSH answers, the try given back once: arielos-$B+3-$n.conf" ||
        fail "10: start $n: rc $r, started '$(started)', $(names t.img loader/entries), $(names t.img ARIEL/SYSTEM)"
    [ $n = 3 ] && play bad-screen && said='launcher skipped: a screen the launcher cannot use'
    [ $n = 4 ] && play no-monitor
    restart
done
# What the stand-in does from its next start in this same boot: the monitor that comes late.
now() { g "echo $1 > /run/ariel/launcher-test" || fail "$1: /run/ariel/launcher-test"; }
seen "^ARIEL-SYSTEM: $B stays on trial" 1 "$limit" && seen '^ARIEL-INIT: system ok no evidence' 1 30 && now ends
seen "^ARIEL-SYSTEM: $B failed this start: launcher-ended" 1 60 && seen "^ARIEL-SYSTEM: $B stays on trial" 2 "$limit" && seen '^ARIEL-INIT: system ok no evidence' 2 30; r=$?
# +3-5 at the failure, taken back to +2-5; the loader makes it +1-6, given back +2-6 (+3-6: the failure cost nothing)
[ $r = 0 ] && [ "$(started)" = "$B $B" ] && [ "$(names t.img loader/entries)" = "arielos-$A.conf arielos-$B+2-6.conf" ] &&
    pass "10: start 5, a late monitor and a launcher that fails: restarted, the try used: arielos-$B+2-6.conf" || fail "10: start 5: rc $r, started '$(started)', $(names t.img loader/entries)"
now screen
seen "^ARIEL-SYSTEM: $B is marked good" 1 120 && seen '^ARIEL-INIT: launcher ok pid .*a monitor is there' 1 5 && [ "$(started)" = "$B $B" ] && [ "$(names t.img loader/entries)" = "arielos-$A.conf arielos-$B.conf" ] &&
    pass "10: start 6, a late monitor and a frame: marked good in the same start" || fail "10: start 6: started '$(started)', $(names t.img loader/entries)"
seen '^ARIEL-INIT: system ok settled' 1 30 || fail "10: PID 1 does not say it is settled"
ran 10

play no-frame
update c.efi 9.0.2 --reboot || { fail "11: ariel-update"; end; }
seen '^ARIEL-INIT: launcher started' 1 "$limit" && [ "$(started)" = "$C" ] && [ "$(names t.img loader/entries)" = "arielos-$B.conf arielos-$C+2-1.conf" ] || fail "11: started '$(started)', $(names t.img loader/entries)"
g reboot > /dev/null 2>&1       # no mark: the same start's lines are read
seen "^ARIEL-SYSTEM: $C stays on trial" 1 60 && seen '^ARIEL-INIT: launcher started' 2 "$limit" && [ "$(names t.img loader/entries)" = "arielos-$B.conf arielos-$C+2-2.conf" ] &&
    [ "$(count 'launcher FAIL hung')" = 0 ] && pass "11: a restart asked before any frame and before 60 s: the try given back, the next start leaves 2 again" ||
    fail "11: the restart: started '$(started)', $(names t.img loader/entries), $(count 'launcher FAIL hung') hung"
seen "$ready" 5 $((limit * 4)); r=$?
[ $r = 0 ] && [ "$(started)" = "$C $C $C $C $B" ] && [ "$(count '^ARIEL-INIT: launcher FAIL hung: no first frame 60 s after its start')" = 3 ] && [ "$(count "$panic")" = 0 ] &&
    [ "$(names t.img loader/entries)" = "arielos-$B.conf arielos-$C+0-4.conf" ] &&
    pass "11: no first frame in 60 s: PID 1 restarted the board, three times; then $B" || fail "11: rc $r, started '$(started)', $(names t.img loader/entries)"
returned 11 9.0.2 "$C" launcher-hung
ran 11

play screen
update d.efi 9.0.3 --reboot || { fail "12: ariel-update"; end; }
seen '^ARIEL-INIT: launcher started' 1 "$limit" && [ "$(started)" = "$D" ] || fail "12: started '$(started)'"
sleep 3; t=$(date +%s); g reboot > /dev/null 2>&1
seen "^ARIEL-SYSTEM: $D is marked good" 1 45 && [ "$(names t.img loader/entries)" = "arielos-$B.conf arielos-$D.conf" ] &&
    pass "12: a restart asked with the first frame shown: marked good $(( $(date +%s) - t )) s later" || fail "12: $(names t.img loader/entries)"
seen "$ready" 2 "$limit" && [ "$(started)" = "$D $D" ] && [ "$(count "ARIEL-SYSTEM: $D runs\$")" -ge 1 ] && pass "12: and it starts again, a good system" || fail "12: then started '$(started)'"
ran 12

# --- 13. two entries of one system -----------------------------------------------------------------------
dup() { onesp "cp 'loader/entries/arielos-$1.conf' 'loader/entries/arielos-$2.conf'" || fail "13: the second entry $2"; }
dup "$D" "$D+2-1"
restart
seen "$ready" 1 "$limit" && [ "$(started)" = "$D" ] && [ "$(count "ARIEL-SYSTEM: $D runs\$")" -ge 1 ] && g '[ ! -e /run/ariel/system-pending ]' &&
    pass "13: a good system's two entries: it starts and is a good one: $(names t.img loader/entries)" || fail "13: started '$(started)', $(names t.img loader/entries), $(text | grep -a 'ARIEL-SYSTEM' | paste -sd'|' -)"
update b.efi 9.0.1 "" || { fail "13: ariel-update"; end; }
[ "$(names t.img loader/entries)" = "arielos-$B+3.conf arielos-$D.conf" ] && pass "13: the next update removed the second one: $(names t.img loader/entries)" || fail "13: $(names t.img loader/entries)"
onesp "cd loader/entries && sed -i 's,^options .*,& rdinit=/broken,' 'arielos-$B+3.conf' && cp 'arielos-$B+3.conf' 'arielos-$B+3-1.conf' && mv 'arielos-$B+3.conf' 'arielos-$B+2-1.conf'" || fail "13: the entries"
echo "INFO 13: a try given back and cut: $(names t.img loader/entries)"
restart
seen "$ready" 1 $((limit * 3)); r=$?
[ $r = 0 ] && [ "$(count "$panic")" = 5 ] && [ "$(started)" = "$B $B $B $B $B $D" ] &&
    pass "13: a panicking system with two entries: five starts, then $D: $(names t.img loader/entries)" || fail "13: rc $r, $(count "$panic") panics, started '$(started)', $(names t.img loader/entries)"
returned 13 9.0.1 "$B" no-start
onesp "cd loader/entries && cp 'arielos-$B+0-4.conf' 'arielos-$B+3.conf' && cp 'arielos-$B+0-4.conf' 'arielos-$B+2-1.conf' && rm 'arielos-$B+0-3.conf' 'arielos-$B+0-4.conf'" || fail "13: control: the entries"
restart
seen "$panic" 7 $((limit * 3)); r=$?; stop
[ $r = 0 ] && [[ "$(started)" != *"$D"* ]] && [ "$(names t.img loader/entries)" = "arielos-$B+2-1.conf arielos-$B+3.conf arielos-$D.conf" ] &&
    pass "13: control: +3 beside +2-1: 7 panics, nothing counted, $D never" || fail "13: control: rc $r, started '$(started)', $(names t.img loader/entries)"
ran 13
rm -f t.img
fi

if want 14; then
# --- 14. a failure before a frame, a frame before a failure, a restart before the launcher -----------------
played screen || { fail "14: the disk"; end; }
boot t2 t.img t.vars
seen "$ready" 1 "$limit" && [ "$(started)" = "$A" ] || { fail "14: started '$(started)'"; end; }
play end-frame
update c.efi 9.0.2 --reboot || { fail "14: ariel-update"; end; }
seen '^ARIEL-INIT: launcher started pid [0-9]* .start 2' 1 $((limit * 2)) || fail "14: no second launcher"
sleep 3
shown="$(g 'p="$(cat /run/ariel/launcher.pid)" && [ -n "$p" ] && [ "$(cat /run/ariel/launcher-shown)" = "$p" ] && echo shown')"
play frame-end
g reboot > /dev/null 2>&1
seen "^ARIEL-SYSTEM: $C failed this start: launcher-ended" 1 60 && [ "$shown" = shown ] && [ "$(count "ARIEL-SYSTEM: $C is marked good")" = 0 ] &&
    pass "14: the launcher failed once, the next one showed a frame, a restart asked: the try used, launcher-ended" || fail "14: '$shown', $(text | grep -a 'ARIEL-SYSTEM\|ARIEL-INIT: system' | paste -sd'|' -)"
seen '^ARIEL-INIT: launcher started pid [0-9]* .start 2' 2 $((limit * 2)) && play no-frame || fail "14: no second launcher"      # for the start after this one
seen '^ARIEL-INIT: launcher FAIL hung: no first frame 60 s' 1 120 && [ "$(started)" = "$C $C" ] && seen "^ARIEL-SYSTEM: $C failed this start: launcher-hung" 1 60 &&
    pass "14: a launcher that showed a frame and ended, then one that showed none: hung, the earlier frame not counted" || fail "14: started '$(started)', $(text | grep -a 'ARIEL-SYSTEM' | paste -sd'|' -)"
# The last try. SSH answers some 3 s before the launcher starts; a restart that comes later gives the try back
# and is asked again at the next start.
early=0
for n in 1 2 3 4; do
    seen 'Command line:' $((n + 2)) "$limit" && seen '^ARIEL-INIT: network ok' $((n + 2)) "$limit" || break
    t=$(date +%s)
    until patience=3 g reboot > /dev/null 2>&1 || [ $(( $(date +%s) - t )) -gt "$limit" ]; do sleep 0.1; done
    seen '^ARIEL-INIT: system ok ' $((n + 2)) 120
    [ "$(count '^ARIEL-INIT: system ok recorded: a restart before the launcher')" = 1 ] && { early=1; break; }
done
[ $early = 1 ] && [ "$(count "^ARIEL-SYSTEM: $C stays on trial, and this start counts")" = 1 ] &&
    pass "14: a restart asked before the launcher was started: the try used" || fail "14: no restart came before the launcher: started '$(started)', $(text | grep -a 'ARIEL-INIT: system' | paste -sd'|' -)"
seen "$ready" $(( $(count "$ready") + 1 )) "$limit"
[ "$(started | grep -o '[^ ]*$')" = "$A" ] && returned 14 9.0.2 "$C" unknown || fail "14: then started '$(started)', $(names t.img loader/entries)"
ran 14
fi

if want 15; then
. "$here/update-screen-test.sh"
fi
end

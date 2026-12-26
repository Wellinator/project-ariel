#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# A trial, not a check of the build: systemd-boot in front of two copies of an ArielOS system file,
# in QEMU + OVMF (sdk/PROPOSAL-system-update.md, step 1; the facts: research/system-update-loader.md).
#
#   loader-trial.sh IMAGE.img.xz SYSTEMD-BOOTX64.EFI OUT_DIR
#
# Runs inside the builder container (ariel-os-builder), the tree's os/ at /work/os; works in /tmp on
# copies, IMAGE is only read. OUT_DIR gets each boot's serial log, the variable lists and trial.log.
#
# The systems are the image's own system file (BOOTX64.EFI), copied twice. The broken one is
# either "stops early": the same kernel with "rdinit=/broken panic=1" on its entry's options line
# (no init, the kernel panics and restarts by itself), or "does not load": its MZ zeroed.
# Each case has its own disk copy; the variable store is kept across the boots of a case, as a
# board's flash is.
set -uo pipefail
xz_img="$1"; loader="$2"; out="$3"
os=/work/os
code=/usr/share/OVMF/OVMF_CODE_4M.fd
vars=/usr/share/OVMF/OVMF_VARS_4M.fd
port=2222
work=/tmp/loader-trial
rm -rf "$work" && mkdir -p "$work" "$out" && cd "$work" || exit 2
exec > >(tee "$out/trial.log") 2>&1
bad=0
pass() { echo "PASS $*"; }
fail() { echo "FAIL $*"; bad=$((bad + 1)); }
esp() { echo "$1@@1M"; }                       # mtools' name of a disk copy's ESP
guid() { python3 -I "$os/image/part-guid.py" get "$1" 1 | tr 'A-F' 'a-f'; }
entries() { mdir -b -i "$(esp "$1")" ::loader/entries | sed 's,.*/,,' | tr -d '\r' | sort | tr '\n' ' '; }

# Every record of the store's variable area, deleted ones too, so that a write counts even when it
# replaces a value: EDK2's AUTHENTICATED_VARIABLE_HEADER (MdeModulePkg/Include/Guid/
# VariableFormat.h: 0x55AA, state, attributes, ..., name and data sizes, vendor GUID; 60 bytes).
cat > store.py <<'PY'
import hashlib, struct, sys, uuid
b = open(sys.argv[1], "rb").read()
assert b[40:44] == b"_FVH", "no firmware volume"
p = struct.unpack_from("<H", b, 48)[0]
size = struct.unpack_from("<I", b, p + 16)[0]
end, p = p + size, p + 28
while p + 60 <= end and b[p:p + 2] == b"\xaa\x55":
    state, attr = b[p + 2], struct.unpack_from("<I", b, p + 4)[0]
    n, d = struct.unpack_from("<II", b, p + 36)
    g = uuid.UUID(bytes_le=b[p + 44:p + 60])
    name = b[p + 60:p + 60 + n].decode("utf-16-le").rstrip("\0")
    data = b[p + 60 + n:p + 60 + n + d]
    print("%06x" % p, name, g, "attr=%x" % attr, "live" if state in (0x3F, 0x3E) else "old",
          "size=%d" % d, hashlib.sha256(data).hexdigest()[:12])
    p = (p + 60 + n + d + 3) & ~3
PY
written() {   # $1 store before, $2 after: the names of the records added, with their counts
    { echo none; python3 -I store.py "$1" | cut -d' ' -f1; } | sort > w1   # never empty, for NR == FNR
    python3 -I store.py "$2" | sort | awk 'NR == FNR { s[$1]; next } !($1 in s) { print $2 }' w1 - |
        sort | uniq -c | awk '{ printf "%s x%s ", $2, $1 }'
}

pid=""; t0=0
boot() {   # $1 name, $2 disk, $3 variable store (written). The same devices in every boot: a network
           # card in one boot only moved the USB controller's PCI address, and OVMF then took its
           # shell before the disk (seen 2026-12-26)
    qemu-system-x86_64 -machine q35 -accel tcg,thread=single -cpu max -m 4G -smp 4 -display none \
        -monitor none -drive "if=pflash,format=raw,unit=0,readonly=on,file=$code" \
        -drive "if=pflash,format=raw,unit=1,file=$3" -device qemu-xhci,id=xhci \
        -nic "user,model=virtio-net-pci,hostfwd=tcp:127.0.0.1:$port-:22" \
        -device i6300esb -action watchdog=debug -rtc base=utc -serial "file:$1.serial" \
        -drive "if=none,id=boot,format=raw,file=$2" -device usb-storage,bus=xhci.0,drive=boot \
        > "$1.qemu" 2>&1 &
    pid=$!; t0=$(date +%s)
}
count() { { tr -d '\r' < "$1.serial"; } 2>/dev/null | grep -acE "$2"; }
seen() {   # $1 name, $2 regex, $3 how many, $4 seconds: 0 when that many lines were seen
    while [ $(( $(date +%s) - t0 )) -lt "$4" ]; do
        [ "$(count "$1" "$2")" -ge "$3" ] && return 0
        kill -0 "$pid" 2>/dev/null || return 2
        sleep 1
    done
    return 1
}
stop() { kill "$pid" 2>/dev/null; wait "$pid" 2>/dev/null; sync; cp -f "$1.serial" "$1.qemu" "$out/"; }
cmdlines() { tr -d '\r' < "$1.serial" | grep -a 'Command line:' | grep -oE 'ariel\.(system|bootpart)=[^ ]*' | paste -sd' ' -; }
ready='ARIEL-INIT: ready'
panic='Kernel panic - not syncing'

# --- the disks -------------------------------------------------------------------------------
xz -dc "$xz_img" > direct.img || exit 2
ssh-keygen -q -t ed25519 -N '' -C ariel-test -f key
: > empty
e="$(esp direct.img)"
mcopy -i "$e" key.pub ::ARIEL/authorized_keys && mcopy -i "$e" empty ::ARIEL/no-launcher || exit 2
mcopy -n -i "$e" ::EFI/BOOT/BOOTX64.EFI system.efi || exit 2
objdump -h system.efi | grep -q '\.osrel' && fail "the system file has .osrel" ||
    pass "the system file has no .osrel section (not a type #2 entry)"
cp direct.img base.img
e="$(esp base.img)"
mcopy -o -i "$e" "$loader" ::EFI/BOOT/BOOTX64.EFI || exit 2
mmd -i "$e" ::ARIEL/SYSTEM ::loader ::loader/entries || exit 2
mcopy -i "$e" system.efi ::ARIEL/SYSTEM/old.efi && mcopy -i "$e" system.efi ::ARIEL/SYSTEM/new.efi || exit 2
printf 'timeout menu-disabled\neditor no\nauto-entries no\nauto-firmware no\nsecure-boot-enroll off\n' > loader.conf
mcopy -i "$e" loader.conf ::loader/loader.conf || exit 2
entry() {   # $1 disk, $2 entry file name, $3 version, $4 system file, $5 more options
    printf 'title ArielOS %s\nsort-key arielos\nversion %s\nefi /ARIEL/SYSTEM/%s\noptions ariel.system=%s%s\n' \
        "$3" "$3" "$4" "$3" "${5:+ $5}" > conf
    mcopy -o -i "$(esp "$1")" conf "::loader/entries/$2"
}
disk() { cp --sparse=always base.img "$1"; }

# --- (d) the store: what the firmware writes by itself, the image booted with no loader --------
cp "$vars" settled.vars
boot direct0 direct.img settled.vars; seen direct0 "$ready" 1 240 || fail "direct0: not ready"; stop direct0
echo "INFO first boot ever, no loader: written $(written "$vars" settled.vars)"
cp settled.vars direct1.vars
boot direct1 direct.img direct1.vars; seen direct1 "$ready" 1 240 || fail "direct1: not ready"; stop direct1
base_w="$(written settled.vars direct1.vars)"
for f in settled direct1; do python3 -I store.py "$f.vars" > "$out/$f.vars.txt"; done
rm -f direct.img   # one case's disk at a time: the copies sit in the VM's memory cache
echo "INFO a later boot, no loader: written ${base_w:-nothing}"
only_base() {   # $1 case, $2 before, $3 after: only names the firmware writes with no loader either
    local w extra; w="$(written "$2" "$3")"
    python3 -I store.py "$3" > "$out/$3.txt"
    extra="$(tr ' ' '\n' <<<"$w" | grep -v '^x[0-9]*$' | grep . | grep -vxF "$(tr ' ' '\n' <<<"$base_w" | grep -v '^x[0-9]*$' | grep .)")"
    if [ -z "$extra" ]; then pass "(d) $1: non-volatile writes: ${w:-none}(no name the firmware does not write by itself)"
    else fail "(d) $1: non-volatile writes: $w"; fi
}

# --- (a) it boots, ariel.bootpart is the ESP; a counted good system, marked good from inside -----
disk a.img
entry a.img arielos-0.1.0.conf 0.1.0 old.efi
g1="$(guid a.img)"; cp settled.vars a.vars
boot a1 a.img a.vars
seen a1 "$ready" 1 240 && pass "(a) a1: the loader starts the system, ready" || fail "(a) a1: not ready"
stop a1
[ "$(cmdlines a1)" = "ariel.system=0.1.0 ariel.bootpart=$g1" ] &&
    pass "(a) a1: command line: $(cmdlines a1), the image's ESP GUID" || fail "(a) a1: '$(cmdlines a1)', ESP $g1"
only_base "a1" settled.vars a.vars
entry a.img arielos-0.1.1+3.conf 0.1.1 new.efi
g2="$(guid a.img)"; cp a.vars a2.before
[ "$g1" != "$g2" ] && echo "INFO the first boot gave the ESP its own GUID: $g2"
boot a2 a.img a.vars
if seen a2 "$ready" 1 240; then
    [ "$(cmdlines a2)" = "ariel.system=0.1.1 ariel.bootpart=$g2" ] &&
        pass "(a) a2: the newer entry first: $(cmdlines a2), the ESP's GUID now" || fail "(a) a2: '$(cmdlines a2)', ESP $g2"
    printf '%s\n' 'set -e' 'd=$(cat /run/ariel/esp-dev); mkdir -p /run/trial; mount -t vfat $d /run/trial' \
        'echo "guest PARTUUID: $(blkid $d | grep -o "PARTUUID=[^ ]*")"' 'cd /run/trial/loader/entries; ls' \
        'mv arielos-0.1.1+2-1.conf arielos-0.1.1.conf; sync; cd /; umount /run/trial; echo marked' > good.sh
    ssh -i key -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o BatchMode=yes -o LogLevel=ERROR \
        -o ConnectTimeout=30 -p "$port" root@127.0.0.1 sh -s < good.sh > good.out 2>&1
    sed 's/^/     guest: /' good.out
    grep -q '^marked' good.out && pass "(a) a2: the running system took the counter off its entry's name" || fail "(a) a2: not marked"
    grep -qi "$g2" good.out && pass "(a) a2: the guest's blkid gives the same PARTUUID" || fail "(a) a2: PARTUUID differs"
else fail "(a) a2: not ready"; fi
stop a2
boot a3 a.img a.vars
seen a3 "$ready" 1 240 && [[ "$(cmdlines a3)" == ariel.system=0.1.1\ * ]] && [ "$(entries a.img)" = "arielos-0.1.0.conf arielos-0.1.1.conf " ] &&
    pass "(a) a3: the marked system starts again, no counter back: $(entries a.img)" || fail "(a) a3: '$(cmdlines a3)' $(entries a.img)"
stop a3
only_base "a2 + a3" a2.before a.vars
rm -f a.img

# --- (b) a new system that stops early, +3: one power-on, the kernel's panic restarts it ---------
stops='rdinit=/broken panic=1'
disk b.img; entry b.img arielos-0.1.0.conf 0.1.0 old.efi; entry b.img arielos-0.1.1+3.conf 0.1.1 new.efi "$stops"
cp settled.vars b.vars
boot b1 b.img b.vars
seen b1 "$ready" 1 480; r=$?; s=$(( $(date +%s) - t0 )); stop b1
n="$(count b1 "$panic")"; order="$(cmdlines b1 | grep -o 'system=[^ ]*' | tr '\n' ' ')"
[ $r = 0 ] && [ "$n" = 3 ] && [ "$order" = "system=0.1.1 system=0.1.1 system=0.1.1 system=0.1.0 " ] &&
    [ "$(entries b.img)" = "arielos-0.1.0.conf arielos-0.1.1+0-3.conf " ] &&
    pass "(b) stops early, +3: $n panics, then the previous system ready, $s s, one power-on: $order; $(entries b.img)" ||
    fail "(b) stops early: rc $r, $n panics, $order; $(entries b.img)"
only_base "b1 (4 starts)" settled.vars b.vars
rm -f b.img

# --- (b) a new system whose file does not load, +3: the counter after each power-on ---------------
{ printf '\0\0'; tail -c +3 system.efi; } > nomz.efi
unloaded() {   # $1 name, $2 disk, $3 store: a power-on; prints the loader's error, and what follows in 30 s
    boot "$1" "$2" "$3"
    seen "$1" 'Error loading' 1 120; local r=$?
    t0=$(date +%s); seen "$1" 'Linux version' 1 30 && echo "INFO $1: a system started in the same power-on"
    stop "$1"
    echo "INFO $1: $(tr -d '\r' < "$1.serial" | grep -aoE 'Error loading.*' | head -1 | cut -c1-90) | $(tr -d '\r' < "$1.serial" | grep -aoE 'BdsDxe: [^[:cntrl:]]*' | tail -1 | cut -c1-110)"
    return $r
}
disk f.img; mcopy -o -i "$(esp f.img)" nomz.efi ::ARIEL/SYSTEM/new.efi
entry f.img arielos-0.1.0.conf 0.1.0 old.efi; entry f.img arielos-0.1.1+3.conf 0.1.1 new.efi
cp settled.vars f.vars; names=""
for i in 1 2 3; do
    unloaded "f$i" f.img f.vars || fail "(b) f$i: no loader error"
    [ "$(count "f$i" 'Linux version')" = 0 ] || fail "(b) f$i: a system started"
    names="$names$(entries f.img | grep -o '0.1.1[^ ]*') "
done
boot f4 f.img f.vars
seen f4 "$ready" 1 240 && [[ "$(cmdlines f4)" == ariel.system=0.1.0\ * ]] && [ "$names" = "0.1.1+2-1.conf 0.1.1+1-2.conf 0.1.1+0-3.conf " ] &&
    pass "(b) does not load, +3: $names; the 4th power-on starts 0.1.0. Nothing starts in a failed power-on" ||
    fail "(b) does not load: $names; f4 '$(cmdlines f4)'"
stop f4
only_base "f1-f4" settled.vars f.vars
rm -f f.img

# --- (c) controls: no counter; and a counter that cannot be written -------------------------------
stays() {   # $1 name, $2 disk, $3 label: 5 panics (more than the 3 tries), the previous system never
    local before; before="$(entries "$2")"; cp settled.vars "$1.vars"
    boot "$1" "$2" "$1.vars"; seen "$1" "$panic" 5 480; local r=$?; stop "$1"
    [ $r = 0 ] && ! cmdlines "$1" | grep -q 'system=0.1.0' && [ "$(count "$1" "$ready")" = 0 ] &&
        pass "$3: 5 panics, 0.1.0 never started; $before-> $(entries "$2")" || fail "$3: rc $r, $(cmdlines "$1"); $(entries "$2")"
    rm -f "$2"
}
disk c.img; entry c.img arielos-0.1.0.conf 0.1.0 old.efi; entry c.img arielos-0.1.1.conf 0.1.1 new.efi "$stops"
stays c1 c.img "(c) control, no counter"
disk r.img; entry r.img arielos-0.1.0.conf 0.1.0 old.efi; entry r.img arielos-0.1.1+3.conf 0.1.1 new.efi "$stops"
mattrib +r -i "$(esp r.img)" ::loader/entries/arielos-0.1.1+3.conf
stays r1 r.img "the rename refused (the entry read only)"
tr -d '\r' < r1.serial | grep -aoE '(Error opening boot entry|Failed to rename).*' | head -1 | cut -c1-120 | sed 's/^/INFO r1: /'
disk z.img; entry z.img arielos-0.1.0+0-3.conf 0.1.0 old.efi; entry z.img arielos-0.1.1+0-3.conf 0.1.1 new.efi "$stops"
stays z1 z.img "every entry bad"

# --- (d) control: the reader sees a write the loader does make (default @saved) -------------------
disk s.img; entry s.img arielos-0.1.0.conf 0.1.0 old.efi
printf 'default @saved\n' | cat loader.conf - > saved.conf; mcopy -o -i "$(esp s.img)" saved.conf ::loader/loader.conf
cp settled.vars s.vars
boot s1 s.img s.vars; seen s1 "$ready" 1 240 || fail "s1: not ready"; stop s1
w="$(written settled.vars s.vars)"
grep -q LoaderEntryLastBooted <<<"$w" && pass "(d) control: with 'default @saved' the store shows: $w" || fail "(d) control: $w"
python3 -I store.py s.vars > "$out/s.vars.txt"
echo "loader-trial: $bad failed"
[ "$bad" = 0 ]

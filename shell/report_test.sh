#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Project Ariel - ariel_report on a fake console tree (sdk/PROPOSAL-error-reports.md, steps 1-3 and 4a), CPU only.
#   bash report_test.sh          (make -C shell check)
# The tree: R/etc/arielos-commit, R/proc (uptime, meminfo, mounts, input devices), R/run/ariel
# (launcher.log and .1, init.log with ARIEL-REPORT lines, the clock pair), R/dev/kmsg as a file of
# kmsg records, R/mnt/esp/ARIEL/boot.log, two cards' hwmon (an Intel one and the AMD one),
# R/system_data/priv/ariel/stop-dumps (two dumps of the pid, one of another), a title folder with
# param.json and eboot.bin. Every zip is read back by Python's zipfile (testzip, the names, the
# sizes) and walked by hand (each local header, the central directory and its end record, the
# offsets); `unzip -t` too when the image has it (ariel-dev:f44 has none: said, Python only).
# Judged: the report's fields; run.log from the offset with the cap (the old run's lines not in
# it, ariel-run's build found though its line was cut), its rotation (.1 from the offset then the
# current log, byte for byte) and a start lost to two rotations; init.log and kernel.log at their
# cap, the kmsg records in dmesg's form, the continuation lines dropped; the ESP boot.log's kernel
# part when there is no /dev/kmsg, and kernel.log left out (said) with neither; system.txt (the
# AMD card's temperature, not the Intel's); stop/: the newest dump of the pid, stop.txt and
# dcb-*.txt only, the 16 MiB cap; a failure after the tmp was written (the rename refused) and one
# before it (no folder) leave no tmp and exit 1 with one stderr line; usage errors exit 2.
# The zip's names (APPNOTE 4.4.17.1 and the writer's rule, zipw.h): a folder from --out with a
# backslash, '.', '..', a leading '.', a control character, ':' or a Windows-refused character exits
# 2; a title id is never refused: with "..\", "/", a control character, dots only, none or 70 bytes
# --out-dir makes a valid zip named from its safe form, report.txt holding the id as given (and no
# "as given" line for a plain id); the writer itself (ARIEL_REPORT_TEST_NAME, the test build) refuses a leading
# '/', a backslash, '.', '..', an empty part and a control character with exit 1; neither leaves a
# zip or a tmp. A /dev/kmsg of 3 MiB with no newline is cut at the 1 MiB cap. The stop dumps' folders
# are named as agc_dump.c names them (<pid>-YYYYMMDDTHHMMSSZ[-k]); the newest of two at the same
# second (the -k one) is picked. The hand walk compares every field of each local header with the
# central one and the DOS date and time with the run's UTC (within 5 minutes).
# Controls (ariel_report_ctl, ARIEL_REPORT_TEST_FAULT): crc, cdir, ldate (the local date one day on),
# month (every header's month one on), cap, bin; each must make the reading fail its own check
# ("[bad] <kind>"), and the same build with no fault must pass; a good name through
# ARIEL_REPORT_TEST_NAME is taken (the hook's control).
# The privacy pass (step 2, case 9): a second small tree whose init.log, /dev/kmsg, input devices,
# run log and stop dump hold samples of each rule (ipv4, ipv6, mac, uniq, serial, pass, key) and
# negatives (a kernel version, times, an uptime, PCI and HID addresses, "Bad::Fade", GPU addresses,
# a module+offset, the title id; the run log and the stop dump byte for byte). Each rule's group
# judged with the image's build; each control no<rule> (ariel_report_ctl) must fail its own group
# and leave every other group, the negatives' included, clean. Case 10: files whose every line
# grows when redacted meet their caps (the cut after the pass), cut at a line's start; control
# precut (the cut before the pass) must pass them. Case 11 (step 3): the drive's write window
# (--usb N, --usb-write P) through a stand-in helper: begin before anything is made, end once every
# file is closed, the caller ariel_report; a begin refused, a failure after begin, an end refused;
# control openend (the zip held open across end) seen by the helper. The real usb-write is judged
# by the image's QEMU test (os/image/qemu-test.sh, judgement 26). Cases 12-16 (step 4a, the folder
# under R/mnt/usb7 as --usb 7 needs): a SIGTERM inside the window (end called, no tmp; control
# oldsig), the sweep of stale report tmps with other files kept (control nosweep), the newest
# 20 by the name's stamp and suffix (controls mtime and namesort; the save never pruned: nokeep), a name taken in the same second
# ("-2"; control nosuffix), --usb's folder check (control nousbcheck).
# Not judged: the fsyncs (of the zip and its folder) have no cheap test here; read in the code only.
set -u
here="$(cd "$(dirname "$0")" && pwd)"
bin="$here/ariel_report"; ctl="$here/ariel_report_ctl"
for b in "$bin" "$ctl"; do [ -x "$b" ] || { echo "FAIL report: $b missing (make ariel_report ariel_report_ctl)"; exit 1; }; done
bad=0; n=0
pass() { n=$((n + 1)); }
fail() { echo "FAIL report: $*"; bad=$((bad + 1)); }
check() { if [ "$2" = ok ]; then pass; else fail "$1"; [ -n "${3:-}" ] && echo "$3" | tail -8; fi; }

T="$(mktemp -d)"; trap 'rm -rf "$T"' EXIT
R="$T/root"; OUT="$T/out"; mkdir -p "$OUT"
mkdir -p "$R/etc" "$R/proc/bus/input" "$R/run/ariel" "$R/dev" "$R/mnt/esp/ARIEL" \
    "$R/sys/class/drm/card0/device/hwmon/hwmon1" "$R/sys/class/drm/card1/device/hwmon/hwmon3" \
    "$R/system_data/priv/ariel/stop-dumps" "$R/user/app/PPSA00001/sce_sys"
echo "abc1234-dirty" > "$R/etc/arielos-commit"
echo "1234.56 4000.00" > "$R/proc/uptime"
printf 'MemTotal:       14000000 kB\nMemFree:         9000000 kB\n' > "$R/proc/meminfo"
printf '/dev/sda2 / ext4 rw 0 0\n/dev/sdb1 /mnt/usb0 exfat ro 0 0\n' > "$R/proc/mounts"
printf 'I: Bus=0003 Vendor=054c Product=0ce6 Version=0111\nN: Name="Sony Interactive Entertainment Wireless Controller"\nH: Handlers=event5 js0\n\n' > "$R/proc/bus/input/devices"
echo 0x8086 > "$R/sys/class/drm/card0/device/vendor"; echo 99000 > "$R/sys/class/drm/card0/device/hwmon/hwmon1/temp1_input"
echo 0x1002 > "$R/sys/class/drm/card1/device/vendor"; echo 45000 > "$R/sys/class/drm/card1/device/hwmon/hwmon3/temp1_input"
echo "1500 1000" > "$R/run/ariel/gpu-clock-pair"
TD="$R/user/app/PPSA00001"
echo "the title's code" > "$TD/eboot.bin"
printf '{"titleId":"PPSA00001","contentId":"XX0000-PPSA00001_00-0000000000000000","contentVersion":"01.000.000","localizedParameters":{"defaultLanguage":"en-US","en-US":{"titleName":"Test Title"}}}\n' > "$TD/sce_sys/param.json"

# init.log: 1.5 MiB (past its 1 MiB cap), ARIEL-REPORT lines at the start
{ echo "ARIEL-INIT: start [t=1.0s]"; echo "ARIEL-REPORT: kernel 6.18.62"; echo "ARIEL-REPORT: MemTotal: 14000000 kB"
  echo "a line that only names ARIEL-REPORT without the colon"
  yes "ARIEL-INIT: a filler line of the init log [t=2.0s]" | head -c 1572864; echo; echo "INIT-LAST-LINE"; } > "$R/run/ariel/init.log"
# R/dev/kmsg: ~1.3 MiB of records (past 1 MiB), a continuation line each 100
awk 'BEGIN { for (i = 1; i <= 20000; i++) { printf "6,%d,%d,-;kernel line %d of the sample filler text\n", i, i * 1000 + 100, i;
             if (i % 100 == 0) print " SUBSYSTEM=usb" } print "6,20001,123456789,-;KMSG-LAST" }' > "$R/dev/kmsg"
{ echo "ARIEL-INIT: boot"; echo "---- kernel log ----"; echo "[    0.000000] ESP-KERNEL-FIRST"; echo "[    9.000000] ESP-KERNEL-LAST"; } > "$R/mnt/esp/ARIEL/boot.log"
# launcher.log: an older run's 100 KiB, then this run (its stamp line first) past the 8 MiB cap
L="$R/run/ariel/launcher.log"
yes "[title] OLD-RUN a line of an earlier run" | head -c 102400 > "$L"
off=$(stat -c %s "$L")
{ echo "[ariel] image abc1234-dirty, ariel-run def5678"
  yes "[ariel] a filler line of this run's log, long enough" | head -c 9437184; echo; echo "RUN-LAST-LINE"; } >> "$L"
# the stop dumps, named as agc_dump.c:1298-1301 names them: the newest of pid 4242 is the "-1" one
# made in the same second as another (taken); an older one, a name of another form, pid 42420's and
# 4243's are not
SD="$R/system_data/priv/ariel/stop-dumps"
mkdir -p "$SD/4242-20261219T120000Z-1" "$SD/4242-20261219T120000Z" "$SD/4242-20261218T090000Z" \
    "$SD/4242-zzzz" "$SD/42420-20261220T000000Z" "$SD/4243-20261219T130000Z"
D="$SD/4242-20261219T120000Z-1"
echo "SAME-SECOND" > "$SD/4242-20261219T120000Z/stop.txt"; echo "NOT-A-DUMP-NAME" > "$SD/4242-zzzz/stop.txt"
echo "PID-42420" > "$SD/42420-20261220T000000Z/stop.txt"
printf 'Ariel stop dump (agc_dump.c ariel_agc_stop_dump): fence; graphics queue buffer #7\nimage abc1234-dirty, ariel-run def5678\n' > "$D/stop.txt"
printf 'code 0xb048 12 0x100000 256\nib 40 0x200000 64 call\n' > "$D/dcb-7.txt"
printf 'load sh 3 0x300000 4\n' > "$D/dcb-q1-2.txt"
head -c 4096 /dev/urandom > "$D/dcb-7.bin"; head -c 256 /dev/urandom > "$D/dcb-7-0x100000.bin"
echo "OLDER-DUMP" > "$SD/4242-20261218T090000Z/stop.txt"; echo "OTHER-PID" > "$SD/4243-20261219T130000Z/stop.txt"
ln -s /etc/passwd "$D/dcb-9.txt"       # a link: never followed

F=AR-201_PPSA00001_20261219-120000
NAMES="$F/report.txt,$F/run.log,$F/init.log,$F/kernel.log,$F/system.txt,$F/stop/stop.txt,$F/stop/dcb-7.txt,$F/stop/dcb-q1-2.txt"
have_unzip=0; command -v unzip > /dev/null && have_unzip=1

# verify ZIP NAMES [has=file|text] [not=file|text] [eqf=file|path]...: "[bad] <kind> ..." per failure
verify() {
    python3 -I - "$@" <<'PY'
import datetime, struct, sys, zipfile, zlib
now = datetime.datetime.now(datetime.timezone.utc)
zp, names = sys.argv[1], [x for x in sys.argv[2].split(",") if x]
bad = []
def b(kind, msg): bad.append(f"[bad] {kind} {msg}")
raw = open(zp, "rb").read()
# the structure by hand: APPNOTE 4.3.16, 4.3.12, 4.3.7
e = len(raw) - 22
if e < 0 or raw[e:e + 4] != b"PK\x05\x06":
    b("struct", "no end of central directory record at the end")
else:
    _, d0, d1, n0, n1, cds, cdo, cl = struct.unpack("<IHHHHIIH", raw[e:e + 22])
    if cdo + cds != e or d0 or d1 or n0 != n1 or cl:
        b("struct", f"end record: offset {cdo} + size {cds} != its position {e}, or disks/counts/comment wrong")
    p = cdo
    for i in range(n1):
        if raw[p:p + 4] != b"PK\x01\x02":
            b("struct", f"central header {i} at {p}: no signature"); break
        f = struct.unpack("<IHHHHHHIIIHHHHHII", raw[p:p + 46])
        crc, cs, us, nl, xl, kl, lo = f[7], f[8], f[9], f[10], f[11], f[12], f[16]
        name = raw[p + 46:p + 46 + nl]
        if f[4] != 8 or f[2] != 20 or f[1] != 20 or f[3] & ~(1 << 11) or f[13] or f[14] or f[15]:
            b("struct", f"{name}: method {f[4]} / version needed {f[2]} / made by {f[1]} / flags {f[3]:#x} / disk, attributes")
        try:   # 4.4.6, the MS-DOS date and time: the run's UTC
            dt = datetime.datetime(1980 + (f[6] >> 9), f[6] >> 5 & 15, f[6] & 31, f[5] >> 11, f[5] >> 5 & 63,
                                   (f[5] & 31) * 2, tzinfo=datetime.timezone.utc)
            if abs((dt - now).total_seconds()) > 300:
                b("time", f"{name}: {dt.isoformat()} is not the run's time {now.isoformat()}")
        except ValueError as x:
            b("time", f"{name}: no date: {x}")
        if raw[lo:lo + 4] != b"PK\x03\x04":
            b("struct", f"{name}: no local header at {lo}")
        else:
            l = struct.unpack("<IHHHHHIIIHH", raw[lo:lo + 30])
            # every field the local header shares with the central one (4.3.7 against 4.3.12)
            if (l[1:9] != (f[2], f[3], f[4], f[5], f[6], crc, cs, us) or l[9] != nl or
                    raw[lo + 30:lo + 30 + l[9]] != name or l[10]):
                b("struct", f"{name}: the local header {l[1:11]} differs from the central one {f[2:11]}")
            else:
                data = zlib.decompress(raw[lo + 30 + l[9]:lo + 30 + l[9] + cs], -15)
                if len(data) != us:
                    b("struct", f"{name}: {len(data)} bytes inflated, {us} said")
                if zlib.crc32(data) != crc:
                    b("crc", f"{name}: stored {crc:#x}, the data's {zlib.crc32(data):#x}")
        p += 46 + nl + xl + kl
files = {}
try:
    z = zipfile.ZipFile(zp)
    t = z.testzip()
    if t is not None:
        b("crc", f"testzip: {t}")
    for i in z.infolist():
        files[i.filename] = z.read(i)
except Exception as x:
    b("crc" if "CRC" in str(x) else "struct", f"zipfile: {x}")
got = sorted(files)
if files and got != sorted(names):
    b("names", f"{got} != {sorted(names)}")
for k in got:
    if k.endswith(".bin") or k.endswith("eboot.bin"):
        b("bin", f"{k} in the zip")
caps = {"run.log": 8 << 20, "init.log": 1 << 20, "kernel.log": 1 << 20, "system.txt": 1100 << 10}
for k, v in files.items():
    c = caps.get(k.split("/", 1)[-1])
    if c and len(v) > c:
        b("cap", f"{k}: {len(v)} bytes, the cap {c}")
stop = sum(len(v) for k, v in files.items() if "/stop/" in k)
if stop > 16 << 20:
    b("cap", f"stop/: {stop} bytes, the cap {16 << 20}")
nchk = 0
for a in sys.argv[3:]:
    kind, rest = a.split("=", 1)
    f, text = rest.split("|", 1)
    nchk += 1
    data = files.get(f)
    if data is None:
        b("content", f"{a}: {f} not in the zip"); continue
    if kind == "has" and text.encode() not in data:
        b("content", f"{f} lacks {text!r}")
    elif kind == "not" and text.encode() in data:
        b("content", f"{f} holds {text!r}")
    elif kind == "eqf" and data != open(text, "rb").read():
        b("content", f"{f} differs from {text}")
    elif kind == "max" and len(data) > int(text):
        b("content", f"{f}: {len(data)} bytes > {text}")
for x in bad:
    print(x)
print(f"[{'bad' if bad else 'ok'}] read back: {len(files)} files, {nchk} content checks, {len(bad)} failure(s)")
sys.exit(1 if bad else 0)
PY
}
vclean() { [ "$vr" = 0 ] && ! echo "$v" | grep -q '^\[bad\]'; }
unz() { [ $have_unzip = 1 ] || return 0; unzip -tq "$1" > /dev/null 2>&1; }

run() { "$@" > "$T/stdout" 2> "$T/stderr"; rc=$?; }
common=(--root "$R" --code AR-201 --summary "A missing import" --subject "libSceNet sceNetSocket"
        --detail "[trap] the title called libSceNet:abc sceNetSocket from eboot.bin+0x1234; nothing provides it yet"
        --title-id PPSA00001 --title-dir "$TD" --ran-from /mnt/usb0)

# 1. The full report: every file, every cap, the stop dump.
Z="$OUT/$F.zip"
run "$bin" "${common[@]}" --out "$Z" --log-offset "$off" --pid 4242
check "full: exit 0, 'saved <out> <bytes>', no stderr, no tmp" \
    "$([ $rc = 0 ] && grep -qx "saved $Z $(stat -c %s "$Z")" "$T/stdout" && [ ! -s "$T/stderr" ] && [ ! -e "$Z.tmp" ] && echo ok)" "$(cat "$T/stderr")"
v="$(verify "$Z" "$NAMES" \
    "has=$F/report.txt|code: AR-201" "has=$F/report.txt|summary: A missing import" \
    "has=$F/report.txt|subject: libSceNet sceNetSocket" "has=$F/report.txt|detail: [trap] the title called libSceNet:abc" \
    "has=$F/report.txt|title id: PPSA00001" "has=$F/report.txt|title name: Test Title" \
    "has=$F/report.txt|title version: 01.000.000" "has=$F/report.txt|content id: XX0000-PPSA00001_00-0000000000000000" \
    "has=$F/report.txt|ran from: /mnt/usb0" "has=$F/report.txt|image commit: abc1234-dirty" \
    "has=$F/report.txt|ariel-run build: def5678" "has=$F/report.txt|the run's image: abc1234-dirty" \
    "has=$F/report.txt|board uptime: 1234.56 s" "has=$F/report.txt|saved at: 20" \
    "has=$F/report.txt|run.log: $L from byte $off" "has=$F/report.txt|kernel.log: /dev/kmsg, the first" \
    "has=$F/report.txt|stop/: /system_data/priv/ariel/stop-dumps/4242-20261219T120000Z-1: 3 file(s)" \
    "has=$F/report.txt|2 .bin file(s)" "has=$F/report.txt|dcb-9.txt (not a regular file)" \
    "has=$F/run.log|RUN-LAST-LINE" "has=$F/run.log|[ariel_report] the first" "not=$F/run.log|OLD-RUN" \
    "has=$F/init.log|INIT-LAST-LINE" "has=$F/init.log|[ariel_report] the first" \
    "has=$F/kernel.log|[  123.456789] KMSG-LAST" "not=$F/kernel.log|SUBSYSTEM=" "not=$F/kernel.log|6,20001," \
    "has=$F/system.txt|ARIEL-REPORT: kernel 6.18.62" "not=$F/system.txt|without the colon" \
    "has=$F/system.txt|MemTotal:       14000000 kB" "has=$F/system.txt|temperature: 45.000 C (/sys/class/drm/card1/device/hwmon/hwmon3/temp1_input)" \
    "not=$F/system.txt|99.000" "has=$F/system.txt|clock set: 1500 1000" "has=$F/system.txt|/dev/sdb1 /mnt/usb0 exfat" \
    "has=$F/system.txt|Sony Interactive Entertainment Wireless Controller" \
    "has=$F/stop/stop.txt|graphics queue buffer #7" "eqf=$F/stop/dcb-7.txt|$D/dcb-7.txt" "not=$F/stop/stop.txt|OLDER-DUMP" "not=$F/stop/stop.txt|SAME-SECOND" "not=$F/stop/stop.txt|PID-42420" "not=$F/stop/stop.txt|NOT-A-DUMP-NAME" \
    "max=$F/run.log|$((8 << 20))" "max=$F/init.log|$((1 << 20))" "max=$F/kernel.log|$((1 << 20))" 2>&1)"; vr=$?
check "full: read back (zipfile, the structure, the names, the caps, report.txt's fields)" "$([ $vr = 0 ] && echo ok)" "$v"
echo "$v" | tail -1
check "full: run.log and init.log hold close to their caps (the cut keeps the tail, not less)" \
    "$(python3 -I -c 'import sys, zipfile; z = zipfile.ZipFile(sys.argv[1]); f = sys.argv[2]
sys.exit(0 if z.getinfo(f + "/run.log").file_size > (8 << 20) - 256 and z.getinfo(f + "/init.log").file_size > (1 << 20) - 256 else 1)' "$Z" "$F" && echo ok)"
cp "$Z" "$T/full.zip"
if [ $have_unzip = 1 ]; then check "full: unzip -t" "$(unz "$Z" && echo ok)"; else echo "[note] report: no unzip in this image: Python's zipfile and the hand walk only"; fi
[ -n "${REPORT_TEST_KEEP:-}" ] && cp "$Z" "$REPORT_TEST_KEEP/"

# 2. A rotation during the run: .1 from the offset, then the current log, byte for byte; the
#    ESP's boot.log as the kernel log with no /dev/kmsg; no --pid.
L1="$T/rot/launcher.log"; mkdir -p "$T/rot"
{ yes "[title] OLD-RUN before the rotation" | head -c 5000; } > "$L1.1"
roff=$(stat -c %s "$L1.1")
{ echo "[ariel] image abc1234-dirty, ariel-run rot9999"; echo "ROT-PART the run before the rotation"; } >> "$L1.1"
echo "AFTER-ROT the run after it" > "$L1"
tail -c +$((roff + 1)) "$L1.1" > "$T/rot.exp"; cat "$L1" >> "$T/rot.exp"
mv "$R/dev/kmsg" "$T/kmsg.saved"
Z2="$OUT/AR-301_PPSA00001_20261219-120001.zip"; F2=AR-301_PPSA00001_20261219-120001
run "$bin" --root "$R" --out "$Z2" --code AR-301 --title-id PPSA00001 --log "$L1" --log-offset "$roff"
v="$(verify "$Z2" "$F2/report.txt,$F2/run.log,$F2/init.log,$F2/kernel.log,$F2/system.txt" \
    "eqf=$F2/run.log|$T/rot.exp" "has=$F2/report.txt|run.log: rotated during the run: $L1.1 from byte $roff" \
    "has=$F2/report.txt|ariel-run build: rot9999" "has=$F2/report.txt|param.json: no title folder given" \
    "has=$F2/report.txt|ran from: not given" "has=$F2/report.txt|stop/: no --pid given" \
    "has=$F2/report.txt|the kernel log part of the ESP's ARIEL/boot.log" \
    "has=$F2/kernel.log|ESP-KERNEL-FIRST" "has=$F2/kernel.log|ESP-KERNEL-LAST" "not=$F2/kernel.log|ARIEL-INIT: boot" 2>&1)"; vr=$?
check "rotation: exit 0, run.log = .1 from the offset + the current log, the ESP's kernel log" "$([ $rc = 0 ] && vclean && echo ok)" "$v$(cat "$T/stderr")"

# 3. Two rotations (the offset past both files): the whole current log, said; no kernel log at all.
mv "$R/mnt/esp/ARIEL/boot.log" "$T/boot.saved"
Z3="$OUT/AR-304_PPSA00001_20261219-120002.zip"; F3=AR-304_PPSA00001_20261219-120002
run "$bin" --root "$R" --out "$Z3" --code AR-304 --title-id PPSA00001 --log "$L1" --log-offset 999999 --pid 4243
v="$(verify "$Z3" "$F3/report.txt,$F3/run.log,$F3/init.log,$F3/system.txt,$F3/stop/stop.txt" \
    "eqf=$F3/run.log|$L1" "has=$F3/report.txt|the run's start is gone" \
    "has=$F3/report.txt|ariel-run build: no \"[ariel] image\" line" \
    "has=$F3/report.txt|kernel.log: left out: /dev/kmsg not read" "has=$F3/stop/stop.txt|OTHER-PID" 2>&1)"; vr=$?
check "two rotations: the whole current log, the start said lost, kernel.log left out and said" "$([ $rc = 0 ] && vclean && echo ok)" "$v$(cat "$T/stderr")"
mv "$T/kmsg.saved" "$R/dev/kmsg"; mv "$T/boot.saved" "$R/mnt/esp/ARIEL/boot.log"

# 4. The stop dump's 16 MiB cap: two 10 MiB dcb texts, the second left out and named.
D5="$SD/5555-20261219T120000Z"; mkdir -p "$D5"
echo "stop of 5555" > "$D5/stop.txt"
yes "code 0xb048 12 0x100000 256" | head -c 10485760 > "$D5/dcb-1.txt"
yes "load sh 3 0x300000 4" | head -c 10485760 > "$D5/dcb-2.txt"
Z4="$OUT/AR-305_PPSA00001_20261219-120003.zip"; F4=AR-305_PPSA00001_20261219-120003
run "$bin" "${common[@]}" --code AR-305 --out "$Z4" --log-offset "$off" --pid 5555
v="$(verify "$Z4" "$F4/report.txt,$F4/run.log,$F4/init.log,$F4/kernel.log,$F4/system.txt,$F4/stop/stop.txt,$F4/stop/dcb-1.txt" \
    "has=$F4/report.txt|left out: dcb-2.txt (10485760 bytes, past the cap)" 2>&1)"; vr=$?
check "stop cap: the files past 16 MiB left out and named" "$([ $rc = 0 ] && vclean && echo ok)" "$v$(cat "$T/stderr")"

# 5. Failures: the rename refused (a folder holds the name: after the tmp was written), no folder
#    for --out (before), and an unwritable folder when not root; usage errors.
mkdir -p "$OUT/taken.zip/x"
run "$bin" "${common[@]}" --out "$OUT/taken.zip" --log-offset "$off"
check "rename refused: exit 1, one stderr line, no tmp, the folder kept" \
    "$([ $rc = 1 ] && [ "$(wc -l < "$T/stderr")" = 1 ] && grep -q '^ariel_report: rename' "$T/stderr" && [ ! -e "$OUT/taken.zip.tmp" ] && [ -d "$OUT/taken.zip/x" ] && echo ok)" "$(cat "$T/stderr")"
run "$bin" "${common[@]}" --out "$T/none/x.zip"
check "no folder: exit 1, one stderr line, nothing made" \
    "$([ $rc = 1 ] && [ "$(wc -l < "$T/stderr")" = 1 ] && [ ! -e "$T/none" ] && echo ok)" "$(cat "$T/stderr")"
if [ "$(id -u)" != 0 ]; then
    mkdir -p "$T/ro"; chmod 0555 "$T/ro"
    run "$bin" "${common[@]}" --out "$T/ro/x.zip"
    check "unwritable folder: exit 1, no tmp" "$([ $rc = 1 ] && [ -z "$(ls -A "$T/ro")" ] && echo ok)" "$(cat "$T/stderr")"
    chmod 0755 "$T/ro"
else
    echo "[note] report: run as root: the unwritable folder's case is not judged here (the rename and no-folder cases are)"
fi
for args in "--out $OUT/u.zip --title-id PPSA00001" "--out $OUT/u.zip --code AR-1 --title-id PPSA00001" \
            "--out $OUT/u.txt --code AR-201 --title-id PPSA00001" "--out-dir $OUT --out $OUT/u.zip --code AR-201 --title-id PPSA00001" \
            "--out $OUT/u.zip --code AR-201 --title-id PPSA00001 --pid -3" "--out $OUT/u.zip --code AR-201 --title-id PPSA00001 extra"; do
    run "$bin" --root "$R" $args
    check "usage: exit 2 for: $args" "$([ $rc = 2 ] && [ ! -e "$OUT/u.zip" ] && [ ! -e "$OUT/u.zip.tmp" ] && echo ok)" "$(cat "$T/stderr")"
done

# 6. The zip's names. The folder from --out and the title id: exit 2, nothing written.
N="$T/names"; mkdir -p "$N"
tab="$(printf '\t')"
for base in ".." ".x" 'a\b' "a${tab}b" "a:b" "a?b" "a*b" 'a"b'; do
    run "$bin" "${common[@]}" --out "$N/$base.zip"
    check "the folder '$base' from --out: exit 2, one stderr line, nothing in the folder" \
        "$([ $rc = 2 ] && [ "$(wc -l < "$T/stderr")" = 1 ] && [ -z "$(ls -A "$N")" ] && echo ok)" "$(cat "$T/stderr")"
done
# The title id is never refused (it is how a problem is replicated): --out-dir names the zip from its
# safe form ([A-Za-z0-9_-], '_' for any other byte; "" or dots only: unknown-title; 63 bytes), and
# report.txt holds the id as given (control characters as \xNN) when it differs.
long="$(printf 'P%.0s' $(seq 70))"; long63="$(printf 'P%.0s' $(seq 63))"
i=0
for c in '..\evil|___evil|..\evil' 'a/b|a_b|a/b' "a${tab}b|a_b|a\\x09b" '...|unknown-title|...' \
         '|unknown-title|' "$long|$long63|$long" 'PPSA00001|PPSA00001|-'; do
    tid="${c%%|*}"; rest="${c#*|}"; safe="${rest%%|*}"; given="${rest#*|}"
    i=$((i + 1)); dir="$T/ids/$i"; mkdir -p "$dir"
    run "$bin" --root "$R" --code AR-201 --title-id "$tid" --out-dir "$dir"
    z="$(ls "$dir")"; zb="${z%.zip}"
    if [ "$given" = - ]; then g="not=$zb/report.txt|title id (as given)"; else g="has=$zb/report.txt|title id (as given): $given"$'\n'; fi
    v="$(verify "$dir/$z" "$zb/report.txt,$zb/run.log,$zb/init.log,$zb/kernel.log,$zb/system.txt" \
        "has=$zb/report.txt|title id: $safe"$'\n' "$g" 2>&1)"; vr=$?
    check "the title id '$tid': exit 0, one zip named AR-201_${safe}_<UTC>.zip, the safe id and the id as given in report.txt" \
        "$([ $rc = 0 ] && [ "$(ls "$dir" | wc -l)" = 1 ] && [[ "$z" =~ ^AR-201_${safe}_[0-9]{8}-[0-9]{6}\.zip$ ]] && vclean && echo ok)" "$z $v$(cat "$T/stderr")"
done
# The writer's own rule (zipw.h zipw_name_bad), through the test build: exit 1, no zip, no tmp.
nl="$(printf 'x/a\nb')"
for name in "/abs.txt" 'x\y.txt' "x/../y.txt" "../y.txt" "./y.txt" "x/./y" "x//y" "x/" "$nl" "C:/x.txt" ""; do
    run env ARIEL_REPORT_TEST_NAME="$name" "$ctl" --root "$R" --code AR-201 --title-id PPSA00001 --out "$N/AR-201_w_1.zip"
    check "the writer refuses the name '$name': exit 1, one stderr line, no zip, no tmp" \
        "$([ $rc = 1 ] && [ "$(wc -l < "$T/stderr")" = 1 ] && grep -q 'a name refused\|a bad name length' "$T/stderr" && [ -z "$(ls -A "$N")" ] && echo ok)" "$(cat "$T/stderr")"
done
run env ARIEL_REPORT_TEST_NAME="x/ok.txt" "$ctl" --root "$R" --code AR-201 --title-id PPSA00001 --out "$N/AR-201_w_1.zip"
check "the hook's control: a good name is taken (exit 0, x/ok.txt in the zip)" \
    "$([ $rc = 0 ] && python3 -I -c 'import sys, zipfile; sys.exit(0 if "x/ok.txt" in zipfile.ZipFile(sys.argv[1]).namelist() else 1)' "$N/AR-201_w_1.zip" && echo ok)" "$(cat "$T/stderr")"
rm -f "$N/AR-201_w_1.zip"

# 7. A /dev/kmsg of 3 MiB with no newline: kernel.log cut at its cap, the cut said.
mv "$R/dev/kmsg" "$T/kmsg.saved"
head -c 3145728 /dev/zero | tr '\0' a > "$R/dev/kmsg"
Z7="$OUT/AR-201_PPSA00001_20261219-120007.zip"; F7=AR-201_PPSA00001_20261219-120007
run "$bin" "${common[@]}" --out "$Z7" --log-offset "$off"
v="$(verify "$Z7" "$F7/report.txt,$F7/run.log,$F7/init.log,$F7/kernel.log,$F7/system.txt" \
    "has=$F7/kernel.log|[ariel_report] the first" "max=$F7/kernel.log|$((1 << 20))" \
    "has=$F7/report.txt|kernel.log: /dev/kmsg, the first" 2>&1)"; vr=$?
check "kmsg with no newline: exit 0, kernel.log at most 1 MiB with the cut said" "$([ $rc = 0 ] && vclean && echo ok)" "$v$(cat "$T/stderr")"
mv "$T/kmsg.saved" "$R/dev/kmsg"

# 8. The controls: the test build with no fault passes; each fault fails its own check.
Zc="$OUT/$F.zip"
run "$ctl" "${common[@]}" --out "$Zc" --log-offset "$off" --pid 4242
v="$(verify "$Zc" "$NAMES" 2>&1)"; vr=$?
check "control build, no fault: read back clean" "$([ $rc = 0 ] && vclean && echo ok)" "$v"
nctl=0
for m in crc:crc cdir:struct ldate:struct month:time cap:cap bin:bin; do
    fault=${m%%:*}; kind=${m#*:}; nctl=$((nctl + 1))
    run env ARIEL_REPORT_TEST_FAULT=$fault "$ctl" "${common[@]}" --out "$Zc" --log-offset "$off" --pid 4242
    v="$(verify "$Zc" "$NAMES" 2>&1)"; vr=$?
    seen=$(echo "$v" | grep -c "^\[bad\] $kind ")
    if [ $rc = 0 ] && [ $vr != 0 ] && [ "$seen" -gt 0 ]; then
        pass; echo "[ok] report control $fault: $seen '[bad] $kind' check(s), failed as it must"
    else
        fail "control $fault: not seen (exit $rc, the reading's $vr, $seen '[bad] $kind')"; echo "$v" | tail -6
    fi
    if [ $have_unzip = 1 ] && { [ $fault = crc ] || [ $fault = cdir ]; }; then
        check "control $fault: unzip -t fails too" "$(unz "$Zc" || echo ok)"
    fi
done
check "the image's build refuses no fault variable and ignores it (no control compiled in)" \
    "$(ARIEL_REPORT_TEST_FAULT=bin "$bin" "${common[@]}" --out "$OUT/plain.zip" --log-offset "$off" --pid 4242 > /dev/null 2>&1 &&
       verify "$OUT/plain.zip" "${NAMES//$F/plain}" > /dev/null 2>&1 && echo ok)"

# 9. The privacy pass (step 2, option 5A): a small tree whose files hold one sample of each rule
#    and the negatives, in the forms the image writes (bringup, login-hint, ariel-lease) or, where
#    the repository holds no sample, the upstream programs' forms (busybox udhcpc, the kernel's USB
#    and input lines, dropbearkey: see ariel_report.c's privacy_pass). Each rule's checks pass with
#    the image's build; each control (ariel_report_ctl, ARIEL_REPORT_TEST_FAULT=no<rule>) must fail
#    that rule's checks and pass every other group's, the negatives' included.
P="$T/priv"; PD="$P/system_data/priv/ariel/stop-dumps/77-20261219T120000Z"
mkdir -p "$P/run/ariel" "$P/dev" "$P/proc/bus/input" "$PD"
printf '%s\n' "udhcpc: started, v1.37.0" "udhcpc: broadcasting select for 192.168.1.50, server 192.168.1.1" \
    "udhcpc: lease of 192.168.1.50 obtained from 192.168.1.1, lease time 86400" "adding dns 192.168.1.1" \
    "ARIEL-INIT: network ok eth0 192.168.1.50 [t=7.25s]" \
    "Generating 256 bit ed25519 key, this may take a while..." "Public key portion is:" \
    "ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAIJkqTestTestTestTestTestTestTestTestTestTestTe root@arielos" \
    "Fingerprint: SHA256:Zm9vYmFyZm9vYmFyZm9vYmFyZm9vYmFyZm9vYmFyZm8" \
    "ARIEL-INIT: ssh ok dropbear on 22, no key in ARIEL/authorized_keys: the default login ariel (password ariel) is on [t=8.10s]" \
    "ArielOS 0.4-dev   address 192.168.1.50   ssh ariel@192.168.1.50   password ariel" \
    "ARIEL-LEASE: bound eth0 10.0.0.7 [t=31.02s]" \
    "ARIEL-INIT: ssh ok dropbear on 22, 1 key(s), password logins off [t=8.10s]" \
    "ARIEL-REPORT: kernel 6.18.62" "version 0.4.0.1 and v0.4.0.1 and 1.2.3.4.5 and 999.1.1.1" \
    "at 12:34:56 on 2026-12-19 uptime 1234.56" \
    "ether:aa:bb:cc:dd:ee:ff" "addr:fe80::1" "inet6 addr:2001:db8::5/64" "src.192.168.1.5 ip_192.168.1.6" \
    "AA-BB-CC-DD-EE-01 and aa-bb-cc-dd-ee-02" "peer 2001:db8::7:51413 up" \
    "ssh-rsa AAAAB3NzaC1yc2EAAAADAQABAAABAQTestTest test@pc" \
    "chain aa:bb:cc:dd:ee:ff:00 and aa-bb-cc-dd-ee-ff-00 end" > "$P/run/ariel/init.log"
printf '%s\n' "6,1,1000000,-;usb 1-2: SerialNumber: 0123456789ABCDEF" \
    "6,2,2000000,-;r8169 0000:02:00.0 eth0: RTL8168h/8111h, 00:e0:4c:68:00:01, XID 541, IRQ 47" \
    "6,3,3000000,-;IPv6: eth0: address fe80::2e0:4cff:fe68:1 and 2001:db8:0:0:1:2:3:4 and ::ffff:192.168.1.50 and fe80::1%eth0/64" \
    "6,4,4000000,-;amdgpu 0000:03:00.0: amdgpu: SMU is initialized at 12:34:56" \
    "6,5,5000000,-;input: Sony Interactive Entertainment Wireless Controller as /devices/pci0000:00/0000:00:08.1/0000:04:00.3/usb1/1-2/1-2:1.3/0003:054C:0CE6.0001/input/input5" \
    "6,6,6000000,-;Bluetooth: hci0: bdaddr A4:AE:12:34:56:77" \
    "6,7,7000000,-;Linux version 6.18.62 (root@build) [drm] Initialized amdgpu 3.64.0 Bad::Fade" > "$P/dev/kmsg"
printf '%s\n' "I: Bus=0003 Vendor=054c Product=0ce6 Version=8111" "N: Name=\"Sony Interactive Entertainment DualSense Wireless Controller\"" \
    "P: Phys=usb-0000:04:00.3-2/input3" \
    "S: Sysfs=/devices/pci0000:00/0000:00:08.1/0000:04:00.3/usb1/1-2/1-2:1.3/0003:054C:0CE6.0001/input/input5" \
    "U: Uniq=1a2b3c4d5e6f" "" "I: Bus=0005 Vendor=054c Product=0ce6 Version=8100" "N: Name=\"Wireless Controller\"" \
    "P: Phys=a4:ae:12:34:56:79" "U: Uniq=a4:ae:12:34:56:78" "" "N: Name=\"Power Button\"" "U: Uniq=" > "$P/proc/bus/input/devices"
printf '%s\n' "[ariel] image abc1234-dirty, ariel-run def5678" "[title] Test Title: starting \"ariel-run /mnt/usb0/PPSA01234-app\"" \
    "[trap] the title called libSceNet:Mv1zUObHvXI sceNetSocket from eboot.bin+0x1234; nothing provides it yet (AR-201)" \
    "[fault] SIGSEGV at eboot.bin+0x5a10, address 0x7f12345678, in main" > "$P/run/ariel/launcher.log"
printf '%s\n' "Ariel stop dump (agc_dump.c ariel_agc_stop_dump): fence; graphics queue buffer #1" \
    "buffer 1: graphics queue #1, 256 dwords at 0x100000, 1 wait(s)" \
    "buffer 1: wait at dword 12 on 0x200000 (now 0x1, holds): function 3, reference 0x1" > "$PD/stop.txt"
printf '%s\n' "code 0xb048 12 0x300000 256" "ib 40 0x200000 64 call" "load sh 3 0x300000 4" "args 7 0x400000 16 window" > "$PD/dcb-1.txt"
F9=AR-301_PPSA01234_20261219-120009; Z9="$OUT/$F9.zip"
N9="$F9/report.txt,$F9/run.log,$F9/init.log,$F9/kernel.log,$F9/system.txt,$F9/stop/stop.txt,$F9/stop/dcb-1.txt"
I9="$F9/init.log"; K9="$F9/kernel.log"; S9="$F9/system.txt"; e=$'\n'
g_ipv4=("has=$I9|udhcpc: broadcasting select for <ip>, server <ip>$e" "has=$I9|udhcpc: lease of <ip> obtained from <ip>, lease time 86400$e"
        "has=$I9|adding dns <ip>$e" "has=$I9|ARIEL-INIT: network ok eth0 <ip> [t=7.25s]$e"
        "has=$I9|ArielOS 0.4-dev   address <ip>   ssh ariel@<ip>   password" "has=$I9|ARIEL-LEASE: bound eth0 <ip> [t=31.02s]$e"
        "has=$I9|version <ip> and v0.4.0.1 and 1.2.3.4.5 and 999.1.1.1$e" "has=$I9|${e}src.<ip> ip_<ip>$e"
        "not=$I9|192.168." "not=$I9|10.0.0.7")
g_ipv6=("has=$K9|IPv6: eth0: address <ip> and <ip> and <ip> and <ip>/64$e" "not=$K9|fe80" "not=$K9|2001:db8" "not=$K9|ffff"
        "has=$I9|${e}addr:<ip>$e" "has=$I9|${e}inet6 addr:<ip>/64$e" "has=$I9|${e}peer <ip>:51413 up$e"
        "not=$I9|fe80" "not=$I9|2001:db8")
g_mac=("has=$K9|r8169 0000:02:00.0 eth0: RTL8168h/8111h, <mac>, XID 541, IRQ 47$e" "has=$K9|Bluetooth: hci0: bdaddr <mac>$e"
       "has=$S9|P: Phys=<mac>$e" "not=$K9|00:e0:4c" "not=$K9|A4:AE" "not=$S9|a4:ae:12:34:56:79"
       "has=$I9|${e}ether:<mac>$e" "has=$I9|$e<mac> and <mac>$e" "not=$I9|ee:ff$e" "not=$I9|EE-01")
g_uniq=("has=$S9|U: Uniq=<removed>$e" "not=$S9|1a2b3c4d5e6f")
g_serial=("has=$K9|usb 1-2: SerialNumber: <serial>$e" "not=$K9|0123456789ABCDEF")
g_pass=("has=$I9|the default login ariel (password <removed>) is on [t=8.10s]$e" "has=$I9|   password <removed>$e"
        "not=$I9|password ariel")
g_key=("has=$I9|Generating 256 bit ed25519 key, this may take a while...$e<removed>$e<removed>$e<removed>${e}ARIEL-INIT: ssh ok dropbear on 22, no key"
       "not=$I9|AAAAC3Nza" "not=$I9|SHA256:" "not=$I9|root@arielos"
       "has=$I9|51413 up$e<removed>${e}chain" "not=$I9|AAAAB3Nza" "not=$I9|test@pc")
# the negatives: unchanged (a kernel version, times, an uptime, PCI and HID addresses, a C++ name, the
# stop dump's GPU addresses, a module+offset, the title id); a MAC as Uniq is "<mac>" by either rule
g_neg=("has=$I9|ARIEL-REPORT: kernel 6.18.62$e" "has=$I9|at 12:34:56 on 2026-12-19 uptime 1234.56$e"
       "has=$I9|1 key(s), password logins off [t=8.10s]$e" "has=$S9|ARIEL-REPORT: kernel 6.18.62$e"
       "has=$I9|${e}chain aa:bb:cc:dd:ee:ff:00 and aa-bb-cc-dd-ee-ff-00 end$e"
       "has=$K9|amdgpu 0000:03:00.0: amdgpu: SMU is initialized at 12:34:56$e"
       "has=$K9|input: Sony Interactive Entertainment Wireless Controller as /devices/pci0000:00/0000:00:08.1/0000:04:00.3/usb1/1-2/1-2:1.3/0003:054C:0CE6.0001/input/input5$e"
       "has=$K9|Linux version 6.18.62 (root@build) [drm] Initialized amdgpu 3.64.0 Bad::Fade$e"
       "has=$S9|I: Bus=0003 Vendor=054c Product=0ce6 Version=8111$e" "has=$S9|P: Phys=usb-0000:04:00.3-2/input3$e"
       "has=$S9|S: Sysfs=/devices/pci0000:00/0000:00:08.1/0000:04:00.3/usb1/1-2/1-2:1.3/0003:054C:0CE6.0001/input/input5$e"
       "has=$S9|U: Uniq=<mac>$e" "has=$S9|U: Uniq=$e" "eqf=$F9/run.log|$P/run/ariel/launcher.log"
       "eqf=$F9/stop/stop.txt|$PD/stop.txt" "eqf=$F9/stop/dcb-1.txt|$PD/dcb-1.txt"
       "has=$F9/report.txt|title id: PPSA01234$e" "has=$F9/report.txt|detail: [fault] SIGSEGV at eboot.bin+0x5a10, address 0x7f12345678, in main$e")
groups="ipv4 ipv6 mac uniq serial pass key neg"
pv() { local -n g="g_$1"; verify "$Z9" "$N9" "${g[@]}" 2>&1; }
priv_run() { run env ${1:+ARIEL_REPORT_TEST_FAULT=$1} "$2" --root "$P" --out "$Z9" --code AR-301 --title-id PPSA01234 --pid 77 \
    --detail "[fault] SIGSEGV at eboot.bin+0x5a10, address 0x7f12345678, in main"; }
priv_run "" "$bin"
check "privacy: the image's build, exit 0" "$([ $rc = 0 ] && echo ok)" "$(cat "$T/stderr")"
for g in $groups; do
    v="$(pv $g)"; vr=$?
    check "privacy: rule $g, its samples as expected (the image's build)" "$(vclean && echo ok)" "$v"
done
npriv=0
for r in ipv4 ipv6 mac uniq serial pass key; do
    npriv=$((npriv + 1))
    priv_run "no$r" "$ctl"
    v="$(pv $r)"; vr=$?; seen=$(echo "$v" | grep -c '^\[bad\] content ')
    others=ok
    for g in $groups; do
        [ $g = $r ] && continue
        w="$(pv $g)" || { others="$g failed: $(echo "$w" | head -3)"; break; }
    done
    if [ $rc = 0 ] && [ $vr != 0 ] && [ "$seen" -gt 0 ] && [ "$others" = ok ]; then
        pass; echo "[ok] report control no$r: $seen '[bad] content' check(s) of rule $r, the other groups clean"
    else
        fail "control no$r: not seen alone (exit $rc, rule $r's reading $vr, $seen bad; others: $others)"; echo "$v" | tail -6
    fi
done

# 10. The caps after the pass: files whose every line grows when redacted ("::1" to "<ip>", 25%;
#     a one-byte Uniq to "<removed>", 18 bytes for 10) each meet their cap, cut at a line's start
#     (no marker split: every line after the cut marker is a whole one). Control: precut (the cut
#     before the pass, step 1's order) must pass the caps.
Q="$T/grow"; mkdir -p "$Q/run/ariel" "$Q/dev" "$Q/proc/bus/input"
{ yes "::1" | head -n 400000; echo "Q-LAST"; } > "$Q/run/ariel/init.log"
{ yes "::1" | head -n 2600000; echo "Q-LAST"; } > "$Q/run/ariel/launcher.log"
awk 'BEGIN { for (i = 1; i <= 120000; i++) printf "6,%d,%d,-;::1\n", i, i; print "6,120001,1,-;Q-LAST" }' > "$Q/dev/kmsg"
{ yes "U: Uniq=a" | head -n 30000; echo "N: Name=Q-LAST"; } > "$Q/proc/bus/input/devices"
F10=AR-201_PPSA01234_20261219-120010; Z10="$OUT/$F10.zip"
N10="$F10/report.txt,$F10/run.log,$F10/init.log,$F10/kernel.log,$F10/system.txt"
g_grow=("max=$F10/run.log|$((8 << 20))" "max=$F10/init.log|$((1 << 20))" "max=$F10/kernel.log|$((1 << 20))"
        "max=$F10/system.txt|$(((256 << 10) + 4096))" "has=$F10/run.log|[ariel_report] the first" "has=$F10/init.log|${e}Q-LAST$e"
        "has=$F10/kernel.log|] Q-LAST$e" "has=$F10/system.txt|[ariel_report] cut at" "not=$F10/init.log|::1"
        "has=$F10/report.txt|init.log: /run/ariel/init.log, the first")
whole_lines() {     # every line after the cut marker is whole: "<ip>" or the last line
    python3 -I -c 'import sys, zipfile
z = zipfile.ZipFile(sys.argv[1]); f = sys.argv[2]
ok = lambda l: l in ("<ip>", "Q-LAST") or l.endswith("] <ip>") or l.endswith("] Q-LAST")
bad = [n for n in ("run.log", "init.log", "kernel.log") if not all(ok(l) for l in z.read(f + "/" + n).decode().splitlines()[1:])]
sys.exit(1 if bad else 0)' "$1" "$2"; }
run "$bin" --root "$Q" --out "$Z10" --code AR-201 --title-id PPSA01234
v="$(verify "$Z10" "$N10" "${g_grow[@]}" 2>&1)"; vr=$?
check "caps after the pass: run.log, init.log, kernel.log and a system.txt part of growing lines meet their caps, cut at a line's start" \
    "$([ $rc = 0 ] && vclean && whole_lines "$Z10" "$F10" && echo ok)" "$v$(cat "$T/stderr")"
run env ARIEL_REPORT_TEST_FAULT=precut "$ctl" --root "$Q" --out "$Z10" --code AR-201 --title-id PPSA01234
v="$(verify "$Z10" "$N10" "${g_grow[@]:0:4}" 2>&1)"; vr=$?; seen=$(echo "$v" | grep -c 'bytes > ')
npriv=$((npriv + 1))
if [ $rc = 0 ] && [ $vr != 0 ] && [ "$seen" = 4 ]; then
    pass; echo "[ok] report control precut: $seen file(s) past their caps, failed as it must"
else
    fail "control precut: not seen (exit $rc, the reading's $vr, $seen of 4 files past their caps)"; echo "$v" | tail -6
fi

# 11. The drive's write window (step 3): --usb N calls --usb-write's program "N begin" before
#     anything is made and "N end" once every file is closed. A stand-in helper records each call,
#     the caller's comm (usb-write records its $PPID as the owner), and at end the folder's files and
#     the caller's descriptors open on it. Judged: begin then end, the caller ariel_report, the
#     folder made, at end the zip there, no tmp, no descriptor on the folder, "saved" after; a begin
#     refused: exit 1, its line, no end, nothing made; a failure after begin (the rename refused):
#     the tmp removed, then end; an end refused: exit 1, its line, no "saved". Control openend
#     (ariel_report_ctl: the zip held open for writing across end) must be seen by the helper.
UW="$T/uw"; UL="$T/uw.log"
printf '%s\n' '#!/bin/sh' 'echo "call $1 $2 comm $(cat /proc/$PPID/comm)" >> "$UW_LOG"' \
    'if [ "$2" = end ]; then echo "at end: $(ls -A "$UW_DIR" 2>/dev/null | tr "\n" " ")" >> "$UW_LOG"' \
    '  echo "open: $(ls -l /proc/$PPID/fd 2>/dev/null | grep -c -- "-> $UW_DIR/")" >> "$UW_LOG"; fi' \
    'case "$2" in begin) exit "${UW_BEGIN:-0}" ;; *) exit "${UW_END:-0}" ;; esac' > "$UW"
chmod +x "$UW"
WD="$R/mnt/usb7/ARIEL-REPORTS"; mkdir -p "$R/mnt/usb7"     # --usb 7: the folder under R/mnt/usb7 (step 4a)
uwrun() { rm -f "$UL"; : > "$UL"; run env UW_LOG="$UL" UW_DIR="$WD" "$@"; }
uwargs=(--root "$R" --code AR-201 --title-id PPSA00001 --usb 7 --usb-write "$UW")
uwrun "$bin" "${uwargs[@]}" --out-dir "$WD"
zw="$(ls "$WD" 2>/dev/null | grep -E '^AR-201_PPSA00001_[0-9]{8}-[0-9]{6}\.zip$' | head -1)"
check "window: begin then end by ariel_report, the folder made, at end the zip there, no tmp, no descriptor on the folder, saved after" \
    "$([ $rc = 0 ] && [ -n "$zw" ] && [ "$(grep -c '^call ' "$UL")" = 2 ] && [ "$(sed -n 1p "$UL")" = "call 7 begin comm ariel_report" ] &&
       [ "$(sed -n 2p "$UL")" = "call 7 end comm ariel_report" ] && [ "$(sed -n 3p "$UL")" = "at end: $zw " ] &&
       [ "$(sed -n 4p "$UL")" = "open: 0" ] && grep -qx "saved $WD/$zw $(stat -c %s "$WD/$zw")" "$T/stdout" && [ ! -s "$T/stderr" ] && echo ok)" \
    "$(cat "$UL" "$T/stderr")"
rm -rf "$WD"
uwrun env UW_BEGIN=1 "$bin" "${uwargs[@]}" --out-dir "$WD"
check "window: a begin refused: exit 1, its one line, no end, nothing made" \
    "$([ $rc = 1 ] && [ "$(cat "$UL")" = "call 7 begin comm ariel_report" ] && [ "$(cat "$T/stderr")" = "ariel_report: usb-write 7 begin: exit 1" ] &&
       [ ! -e "$WD" ] && [ ! -s "$T/stdout" ] && echo ok)" "$(cat "$UL" "$T/stderr")"
mkdir -p "$WD/taken.zip/x"
uwrun "$bin" "${uwargs[@]}" --out "$WD/taken.zip"
check "window: the rename refused after begin: exit 1, the tmp removed before end, end called" \
    "$([ $rc = 1 ] && [ "$(grep -c '^call ' "$UL")" = 2 ] && [ "$(sed -n 2p "$UL")" = "call 7 end comm ariel_report" ] &&
       [ "$(sed -n 3p "$UL")" = "at end: taken.zip " ] && [ "$(sed -n 4p "$UL")" = "open: 0" ] && grep -q '^ariel_report: rename' "$T/stderr" &&
       [ "$(wc -l < "$T/stderr")" = 1 ] && echo ok)" "$(cat "$UL" "$T/stderr")"
rm -rf "$WD"
uwrun env UW_END=3 "$bin" "${uwargs[@]}" --out-dir "$WD"
check "window: an end refused: exit 1, its line naming the zip, no saved line" \
    "$([ $rc = 1 ] && [ "$(grep -c '^call ' "$UL")" = 2 ] && grep -qE "^ariel_report: usb-write 7 end: exit 3 \($WD/AR-201_PPSA00001_[0-9-]*\.zip may be on the drive\)$" "$T/stderr" &&
       [ ! -s "$T/stdout" ] && echo ok)" "$(cat "$UL" "$T/stderr")"
rm -rf "$WD"
uwrun env ARIEL_REPORT_TEST_FAULT=openend "$ctl" "${uwargs[@]}" --out-dir "$WD"
nctl=$((nctl + 1))
if [ $rc = 0 ] && [ "$(sed -n 4p "$UL")" = "open: 1" ]; then
    pass; echo "[ok] report control openend: the zip open for writing at end seen by the helper"
else
    fail "control openend: not seen (exit $rc; $(tr '\n' ';' < "$UL"))"
fi

# 12. Step 4a: a signal inside the window. The run is sent SIGTERM while its tmp is on the drive
#     (the folder polled for "*.zip.tmp"); judged: exit 1, "cancelled (signal 15)" on stderr, begin
#     then end (the helper's log), at end no tmp in the folder, after it no tmp and no zip.
#     Control oldsig (step 3's handler: exit at once) leaves end uncalled.
SG="$R/mnt/usb7/sig"
sig_run() {     # $1 the build, $2 a fault or ""; sets rc and sig_seen
    rm -rf "$SG"; : > "$UL"
    env ${2:+ARIEL_REPORT_TEST_FAULT=$2} UW_LOG="$UL" UW_DIR="$SG" "$1" --root "$R" --code AR-201 --title-id PPSA00001 \
        --usb 7 --usb-write "$UW" --out-dir "$SG" --log-offset "$off" --pid 4242 > "$T/stdout" 2> "$T/stderr" &
    local p=$! stop=$((SECONDS + 30))
    sig_seen=0
    while [ $SECONDS -lt $stop ]; do
        if compgen -G "$SG/*.zip.tmp" > /dev/null; then kill -TERM $p; sig_seen=1; break; fi
        kill -0 $p 2> /dev/null || break
    done
    wait $p; rc=$?
}
sig_ok() {
    [ $rc = 1 ] && [ $sig_seen = 1 ] && grep -q '^ariel_report: cancelled (signal 15): nothing saved$' "$T/stderr" &&
    [ "$(grep '^call ' "$UL" | cut -d' ' -f1-3 | tr '\n' ';')" = "call 7 begin;call 7 end;" ] &&
    grep -q '^at end:' "$UL" && ! grep '^at end:' "$UL" | grep -q '\.tmp' &&
    [ -z "$(ls -A "$SG" | grep -E '\.zip(\.tmp)?$')" ] && [ ! -s "$T/stdout" ]
}
sig_run "$bin" ""
check "signal in the window: exit 1, cancelled said, begin then end, no tmp at end, no tmp and no zip after" \
    "$(sig_ok && echo ok)" "rc $rc seen $sig_seen; $(cat "$UL" "$T/stderr"; ls -A "$SG")"
sig_run "$ctl" oldsig
nctl=$((nctl + 1))
if [ $sig_seen = 1 ] && ! sig_ok; then
    pass; echo "[ok] report control oldsig: the window left open (exit $rc, helper calls: $(grep -c '^call ' "$UL")), failed as it must"
else
    fail "control oldsig: not seen (exit $rc, signal sent $sig_seen; $(tr '\n' ';' < "$UL"))"
fi

# 13. Step 4a: the sweep. Inside the window, before writing, the folder's regular files named as a
#     report's tmp ("<report name>.tmp", a suffixed one too) are removed; any other file stays: a
#     user's backup.zip.tmp and other.zip.tmp, a short stamp, ".tmp.txt", a dot file, a folder of a
#     tmp's name. Control nosweep leaves the stale tmps.
SW="$R/mnt/usb7/sweep"
sw_foreign="$(printf '%s\n' .hidden.zip.tmp backup.zip.tmp other.zip.tmp AR-201_PPSA00001_20200101-000003.zip.tmp AR-201_P_20200101-000000.zip.tmp.txt \
    AR-201_P_2020010-1000000.zip.tmp AR-201_PPSA00001_20200101-000004.zip.tmp keep.tmp keep.zip keep.zip.tmp.txt notes.txt | sort)"
sw_setup() {
    rm -rf "$SW"; mkdir -p "$SW/AR-201_PPSA00001_20200101-000003.zip.tmp"     # a folder of a tmp's name: kept
    for f in AR-201_PPSA00001_20200101-000000.zip.tmp AR-305_A_B-1_20200101-000001-2.zip.tmp; do echo stale > "$SW/$f"; done
    for f in .hidden.zip.tmp backup.zip.tmp other.zip.tmp AR-201_P_20200101-000000.zip.tmp.txt AR-201_P_2020010-1000000.zip.tmp \
             keep.tmp keep.zip keep.zip.tmp.txt notes.txt; do echo mine > "$SW/$f"; done
    ln -s notes.txt "$SW/AR-201_PPSA00001_20200101-000004.zip.tmp"     # a link of a tmp's name: kept
}
sw_ok() {
    local z; z="$(sed -n 's|^saved \(.*\) [0-9]*$|\1|p' "$T/stdout")"
    [ $rc = 0 ] && [ -f "$z" ] && [ "$(dirname "$z")" = "$SW" ] &&
    [ "$(ls -A "$SW" | grep -vx "$(basename "$z")" | sort)" = "$sw_foreign" ] && [ "$(cat "$SW/notes.txt")" = mine ]
}
sw_setup; uwrun "$bin" "${uwargs[@]}" --out-dir "$SW" --log-offset "$off"
check "sweep: the stale report tmps (<report name>.tmp) gone, every other file kept (backup.zip.tmp, other.zip.tmp), the zip saved" "$(sw_ok && echo ok)" "$(ls -A "$SW"; cat "$T/stdout" "$T/stderr")"
sw_setup; uwrun env ARIEL_REPORT_TEST_FAULT=nosweep "$ctl" "${uwargs[@]}" --out-dir "$SW" --log-offset "$off"
nctl=$((nctl + 1))
if [ $rc = 0 ] && ! sw_ok; then pass; echo "[ok] report control nosweep: the stale tmps left, failed as it must"
else fail "control nosweep: not seen (exit $rc)"; fi

# 14. Step 4a: the newest 20. 21 reports in the folder's name form (the oldest two: a stamp without
#     a suffix and its "-1"; "-2" and "-10" of the same second kept; ids holding '_' and "-1"), whose
#     mtimes run against their stamps, plus foreign files (wrong code, empty id, lower case, "-0",
#     "-01", a short stamp, ".ZIP", '.' in the id, ".zip.bak", a folder and a link of a report's name,
#     all older by name): the save makes 22, so exactly the 2 oldest by the name's stamp go and every
#     foreign file stays. Controls: mtime and namesort (the age by mtime, by the name's bytes).
PR="$R/mnt/usb7/prune"
pr_old="AR-201_PPSA00001_20200101-000000.zip AR-201_PPSA00001_20200101-000000-1.zip"
pr_kept="AR-201_PPSA00001_20200101-000000-2.zip AR-201_PPSA00001_20200101-000000-10.zip"
for i in $(seq 1 17); do
    id=$([ $((i % 2)) = 1 ] && echo "A_B-1" || echo "unknown-title"); sfx=$([ $i = 5 ] && echo "-3" || true)
    pr_kept="$pr_kept AR-305_${id}_202101$(printf %02d $i)-000000$sfx.zip"
done
pr_foreign="AR-2010_PPSA00001_19990101-000000.zip AR-201__19990101-000000.zip ar-201_P_19990101-000000.zip
AR-201_P_19990101-000000-0.zip AR-201_P_19990101-000000-01.zip AR-201_P_1999010-1000000.zip AR-201_P_19990101-000000.ZIP
AR-201_P.Q_19990101-000000.zip AR-201_P_19990101-000000.zip.bak notes.txt AR-201_P_19990101-000001.zip AR-201_P_19990101-000002.zip"
pr_setup() {
    rm -rf "$PR"; mkdir -p "$PR"
    local t=$(($(date +%s) - 100000)) j=0
    for f in $pr_old $pr_kept; do j=$((j + 1)); echo "report $f" > "$PR/$f"; touch -d "@$((t - j))" "$PR/$f"; done   # older stamp, newer mtime
    for f in $pr_foreign; do echo "mine $f" > "$PR/$f"; touch -d "@$((t - 1000))" "$PR/$f"; done
    rm "$PR/AR-201_P_19990101-000001.zip" "$PR/AR-201_P_19990101-000002.zip"
    mkdir "$PR/AR-201_P_19990101-000001.zip"; ln -s notes.txt "$PR/AR-201_P_19990101-000002.zip"
}
pr_ok() {
    local z; z="$(sed -n 's|^saved \(.*\) [0-9]*$|\1|p' "$T/stdout")"
    [ $rc = 0 ] && [ -f "$z" ] && [ "$(dirname "$z")" = "$PR" ] &&
    [ "$(ls -A "$PR" | grep -vx "$(basename "$z")" | sort)" = "$(printf '%s\n' $pr_kept $pr_foreign | sort)" ]
}
pr_setup; uwrun "$bin" "${uwargs[@]}" --out-dir "$PR" --log-offset "$off"
check "newest 20: of 22 reports the 2 oldest by the name's stamp gone (-2 and -10 kept), the save kept, every foreign file kept" \
    "$(pr_ok && echo ok)" "$(ls -A "$PR" | tr '\n' ' '; cat "$T/stderr")"
for c in mtime namesort; do
    pr_setup; uwrun env ARIEL_REPORT_TEST_FAULT=$c "$ctl" "${uwargs[@]}" --out-dir "$PR" --log-offset "$off"
    nctl=$((nctl + 1))
    if [ $rc = 0 ] && ! pr_ok; then
        pass; echo "[ok] report control $c: removed $(printf '%s\n' $pr_old $pr_kept | while read -r f; do [ -e "$PR/$f" ] || printf '%s ' "$f"; done)instead, failed as it must"
    else fail "control $c: not seen (exit $rc)"; fi
done
# 14b. The save just made is never pruned: 21 reports stamped in 2099 (a clock set back makes the
#      save the oldest): the save makes 22, so 2 go: the save is skipped and the two oldest 2099
#      ones are removed; the folder holds 20 reports, the save among them. Control nokeep (the
#      guard off) prunes the save itself.
FU="$R/mnt/usb7/future"
fu_setup() { rm -rf "$FU"; mkdir -p "$FU"; for i in $(seq 1 21); do echo future > "$FU/AR-201_PPSA00001_209901$(printf %02d $i)-000000.zip"; done; }
fu_ok() {
    local z; z="$(sed -n 's|^saved \(.*\) [0-9]*$|\1|p' "$T/stdout")"
    [ $rc = 0 ] && [ -f "$z" ] && [ "$(dirname "$z")" = "$FU" ] && [ "$(ls -A "$FU" | wc -l)" = 20 ] &&
    [ "$(ls -A "$FU" | grep -c '_2099')" = 19 ] && [ ! -e "$FU/AR-201_PPSA00001_20990101-000000.zip" ] &&
    [ ! -e "$FU/AR-201_PPSA00001_20990102-000000.zip" ]
}
fu_setup; uwrun "$bin" "${uwargs[@]}" --out-dir "$FU" --log-offset "$off"
check "newest 20: 21 reports of 2099, the save (the oldest by stamp) kept, the two oldest of 2099 removed, 20 in all" \
    "$(fu_ok && echo ok)" "$(ls -A "$FU" | tr '\n' ' '; cat "$T/stdout" "$T/stderr")"
fu_setup; uwrun env ARIEL_REPORT_TEST_FAULT=nokeep "$ctl" "${uwargs[@]}" --out-dir "$FU" --log-offset "$off"
nctl=$((nctl + 1))
if [ $rc = 0 ] && ! fu_ok; then pass; echo "[ok] report control nokeep: the save itself pruned ($(ls -A "$FU" | grep -vc '_2099') new file(s) left), failed as it must"
else fail "control nokeep: not seen (exit $rc)"; fi

# 15. Step 4a: two saves in one UTC second. Placeholders "<stamp>.zip" and "<stamp>-1.zip" for each
#     second from now to now + 5: the run (inside those seconds) saves "<stamp>-2.zip", a zip whose
#     folder carries the suffix; every placeholder unchanged. Control nosuffix replaces one.
SS="$R/mnt/usb7/same"
ss_setup() {
    rm -rf "$SS"; mkdir -p "$SS"
    local t=$(date -u +%s)
    for s in 0 1 2 3 4 5; do
        st=$(date -u -d "@$((t + s))" +%Y%m%d-%H%M%S)
        echo "placeholder" > "$SS/AR-201_PPSA00001_$st.zip"; echo "placeholder" > "$SS/AR-201_PPSA00001_$st-1.zip"
    done
}
ss_ok() {
    local z b; z="$(sed -n 's|^saved \(.*\) [0-9]*$|\1|p' "$T/stdout")"; b="$(basename "$z" .zip)"
    [ $rc = 0 ] && [[ "$b" =~ ^AR-201_PPSA00001_[0-9]{8}-[0-9]{6}-2$ ]] && [ -e "$SS/${b%-2}.zip" ] &&
    [ "$(ls -A "$SS" | wc -l)" = 13 ] && [ "$(grep -lxs placeholder "$SS"/*.zip | wc -l)" = 12 ] &&
    verify "$z" "$b/report.txt,$b/run.log,$b/init.log,$b/kernel.log,$b/system.txt" > /dev/null 2>&1
}
ss_setup; uwrun "$bin" "${uwargs[@]}" --out-dir "$SS" --log-offset "$off"
check "same second: the third save of a second is <stamp>-2.zip (its folder too), the two before it unchanged" \
    "$(ss_ok && echo ok)" "$(ls -A "$SS" | tr '\n' ' '; cat "$T/stdout" "$T/stderr")"
ss_setup; uwrun env ARIEL_REPORT_TEST_FAULT=nosuffix "$ctl" "${uwargs[@]}" --out-dir "$SS" --log-offset "$off"
nctl=$((nctl + 1))
if [ $rc = 0 ] && ! ss_ok; then pass; echo "[ok] report control nosuffix: a placeholder replaced, failed as it must"
else fail "control nosuffix: not seen (exit $rc)"; fi

# 16. Step 4a: --usb N refuses (exit 2, one stderr line, no helper call, nothing written) a folder
#     not under R/mnt/usb<N>: outside the root, another drive, a link out of the drive, ".." to
#     another drive (not made yet: its parent judged), /mnt/usb70 (a prefix), a parent that does not
#     exist. A link that stays on the drive is taken. Control nousbcheck writes through the link out.
EL="$OUT/elsewhere"; mkdir -p "$EL" "$R/mnt/usb6" "$R/mnt/usb70" "$R/mnt/usb7/real"
ln -sfn "$EL" "$R/mnt/usb7/lnk"; ln -sfn "$R/mnt/usb7/real" "$R/mnt/usb7/lnk2"
for a in "--out-dir|$EL" "--out-dir|$R/mnt/usb6/ARIEL-REPORTS" "--out-dir|$R/mnt/usb7/lnk" "--out-dir|$R/mnt/usb7/../usb6/NEW" \
         "--out|$R/mnt/usb70/AR-201_x_1.zip" "--out-dir|$R/mnt/usb7/no/such"; do
    uwrun "$bin" "${uwargs[@]}" "${a%%|*}" "${a#*|}"
    check "--usb 7 refuses ${a#*|}: exit 2, one stderr line, no helper call, nothing written" \
        "$([ $rc = 2 ] && [ ! -s "$UL" ] && [ "$(wc -l < "$T/stderr")" = 1 ] && grep -q '^ariel_report: --usb 7: the zip.s folder .* refused: ' "$T/stderr" &&
           [ -z "$(ls -A "$EL")$(ls -A "$R/mnt/usb6")$(ls -A "$R/mnt/usb70")" ] && [ ! -e "$R/mnt/usb7/no" ] && echo ok)" "$(cat "$UL" "$T/stderr")"
done
uwrun "$bin" "${uwargs[@]}" --out-dir "$R/mnt/usb7/lnk2"
check "--usb 7 takes a link that stays on the drive: exit 0, the zip in its target" \
    "$([ $rc = 0 ] && [ "$(ls "$R/mnt/usb7/real" | grep -c '^AR-201_PPSA00001_.*\.zip$')" = 1 ] && echo ok)" "$(cat "$T/stderr")"
uwrun env ARIEL_REPORT_TEST_FAULT=nousbcheck "$ctl" "${uwargs[@]}" --out-dir "$R/mnt/usb7/lnk"
nctl=$((nctl + 1))
if [ $rc = 0 ] && [ -n "$(ls -A "$EL")" ]; then pass; echo "[ok] report control nousbcheck: the zip written out of the drive, failed as it must"
else fail "control nousbcheck: not seen (exit $rc)"; fi
rm -rf "$EL"/*

if [ $bad = 0 ]; then echo "[ok] report: $n checks, $nctl fault controls and $npriv privacy controls seen"; exit 0; fi
echo "[FAIL] report: $bad of $((n + bad)) checks failed"; exit 1

#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Project Ariel - a fake ssh / scp for os/board-plan.sh's smoke test (os/image/board-plan-smoke.sh).
# The board is a state file: $ARIEL_PLAN_DIR/fake.state = bazzite | image (the image in the safe
# mode, ARIEL/no-launcher) | launch (the image's normal boot, the launcher supervised) | hook (the
# image booted with the watchdog hook); $ARIEL_PLAN_DIR/fake.bootstatus = what Bazzite's
# watchdog0 reads.
# Scenario ARIEL_PLAN_FAKE: pass | calib-off (the calibration out of 1 %) | no-clock (the init
# log without "gpuclock ok") | no-reset (the hook boot gets bootstatus 0 on Bazzite) | gave-up
# (the normal boot's launcher ended three times and PID 1 gave up).
# Answers are canned; nothing here reaches a network.
d="$ARIEL_PLAN_DIR"; sc="$ARIEL_PLAN_FAKE"
[ "${1:-}" = scp ] && exit 0
state="$(cat "$d/fake.state")"
while [ $# -gt 0 ]; do
    case "$1" in
        -i|-o|-p|-P) shift 2 ;;
        -t|-tt) shift ;;
        *) break ;;
    esac
done
target="$1"; shift
cmd="$*"
step=""
body=""
case "$cmd" in "sh -s"|"python3 -I -") body="$(cat)"; step="$(sed -n 's/^# step://p' <<<"$body" | head -1)" ;; esac

case "$target" in ariel@*) image=1 ;; *) image=0 ;; esac   # the image's default user
if [ "$image" = 0 ]; then                           # Bazzite
    [ "$state" = bazzite ] || exit 255
    case "$cmd" in
        "uname -r") echo 7.2.11-ogc4.1.fc44.x86_64 ;;
        "python3 -I -") echo "check W: 20 pairs, 20 same (fake)" ;;
        *bootstatus\ \$\(cat*) echo "/sys/class/watchdog/watchdog0 SP5100 TCO timer bootstatus $(cat "$d/fake.bootstatus")" ;;
        *watchdog0/bootstatus*) cat "$d/fake.bootstatus" ;;
        "mkdir -p /tmp/ariel-b2") ;;
        *smu_mailbox_read.py*)
            echo "MP1 11.0.8 base 0x16000; amdgpu_regs /sys/kernel/debug/dri/0; msg/arg/resp at 0x58a08/0x58a48/0x58a68 (pm_pg_lock)"
            echo "before: C2PMSG_66 0x00000016, C2PMSG_82 0x00000000, C2PMSG_90 0x00000001"
            echo "probe only: nothing written"; echo "ARIEL-PLAN: probe exit 0" ;;
        *) echo "fake bazzite: unknown command: $cmd" >&2; exit 127 ;;
    esac
    exit 0
fi

[ "$state" = image ] || [ "$state" = hook ] || [ "$state" = launch ] || exit 255   # ArielOS
case "$step:$cmd" in
    "mode:"*)
        if [ "$state" = launch ]; then echo "ARIEL-INIT: launcher started pid 412 (start 1) [t=14.02s]"
        else echo "ARIEL-INIT: launcher skipped: ARIEL/no-launcher [t=13.90s]"; fi ;;
    "item6:"*)
        echo "ARIEL-INIT: launcher started pid 412 (start 1) [t=14.02s]"
        if [ "$sc" = gave-up ]; then
            echo "ARIEL-INIT: launcher ended: exit 1 after 0.7 s, started again in 1 s [t=14.80s]"
            echo "ARIEL-INIT: launcher FAIL gave up: 3 ends in 60 s (last: exit 1 after 0.7 s) [t=18.40s]"
            echo "ARIEL-PLAN: errors 1"
        else
            echo "ARIEL-PLAN: launcher alive pid 412"; echo "ARIEL-PLAN: errors 0"
        fi ;;
    "safe:"*) echo "ARIEL-PLAN: safe $(sed -n 's/.*ARIEL-PLAN: safe \(on\|off\) exit.*/\1/p' <<<"$body" | head -1) exit 0" ;;
    ":uname -r") echo 6.18.62 ;;
    ":true")
        n=$(( $(cat "$d/fake.true" 2>/dev/null || echo 0) + 1 )); echo $n > "$d/fake.true"
        if [ "$state" = hook ] && [ $n -ge 3 ]; then      # the watchdog fires: Bazzite comes up
            echo bazzite > "$d/fake.state"
            [ "$sc" = no-reset ] && echo 0 > "$d/fake.bootstatus" || echo 32 > "$d/fake.bootstatus"
        fi ;;
    ":cat /run/ariel/init.log"*)
        cat <<EOF
ARIEL-INIT: mounts ok [t=6.69s]
ARIEL-INIT: picture ok 1920x1080 simpledrmdrmfb 32 bpp, the lockup 552x360 at (684, 340), /dev/tty1 in KD_GRAPHICS [t=6.75s]
ARIEL-INIT: disk ok /dev/sda: /dev/sda1 /dev/sda2 [t=7.83s]
ARIEL-INIT: grow ok already grown (ARIEL/grown) [t=7.85s]
ARIEL-INIT: data ok /dev/sda2 at /mnt/ariel [t=8.15s]
ARIEL-INIT: wgp ok fused fused, modprobe amdgpu ariel_wgp_mask= exit 0; no map file [t=9.80s]
ARIEL-REPORT: picture ok /dev/tty1 in KD_TEXT
ARIEL-INIT: usb ok mdev -d, system disk /dev/sda, mounted: none [t=8.17s]
ARIEL-REPORT: kernel 6.18.62
ARIEL-REPORT: vram_total 536870912 (/sys/class/drm/card0/device/mem_info_vram_total)
ARIEL-REPORT: dri /dev/dri/card0 (amdgpu)
ARIEL-REPORT: ppfeaturemask 0xfff7bfff
ARIEL-REPORT: snd /dev/snd/pcmC0D3p /dev/snd/pcmC0D7p
ARIEL-INIT: report ok [t=8.25s]
ARIEL-INIT: watchdog ok SP5100 TCO timer, timeout 60 s, nowayout 1, bootstatus 0 (/dev/watchdog0) [t=8.30s]
ARIEL-INIT: powerbutton ok Power Button: /dev/input/event0 (fake/button/input0) [t=8.30s]
EOF
        [ "$sc" = no-clock ] || echo "ARIEL-INIT: gpuclock ok card0: vc 0 1000 1000 ok, c ok; read back OD_VDDC 1000 mV [t=8.40s]"
        echo "ARIEL-INIT: sound ok on: card0 IEC958 Playback Switch 0,1 [t=8.41s]"
        echo "ARIEL-INIT: wgpcheck ok fused: factory-record: 0x07,0x07,0x07,0x07 (24 CUs) after a fused boot [t=8.45s]"
        cat <<EOF
ARIEL-INIT: network ok eth0 192.0.2.10 [t=12.52s]
ARIEL-INIT: ssh ok dropbear on 22, 2 key(s), password logins off [t=13.80s]
ARIEL-INIT: bootlog ok ARIEL/boot.log [t=13.87s]
ARIEL-INIT: ready ok [t=13.88s]
---- kernel log ----
[    5.100000] [drm] Initialized amdgpu 3.64.0 for 0000:01:00.0 on minor 0
EOF
        ;;
    "a5:"*)
        echo "== pp_od_clk_voltage before"; echo "OD_VDDC:"; echo "0: 1000mV *"
        [ "$sc" = calib-off ] && echo "ARIEL-PLAN: calib exit 6" || echo "ARIEL-PLAN: calib exit 0"
        echo "ARIEL-PLAN: control exit 6" ;;
    "arm:"*) echo "-rwxr-xr-x 1 root root 0 watchdog-test"; echo "ARIEL-PLAN: arm exit 0" ;;
    ":reboot") echo bazzite > "$d/fake.state"; echo 0 > "$d/fake.bootstatus" ;;
    "hookboot:"*)
        echo "ARIEL-INIT: watchdog ok SP5100 TCO timer, timeout 60 s, nowayout 1, bootstatus 0 (/dev/watchdog0) [t=8.30s]"
        echo "ARIEL-INIT: watchdog test: ARIEL/watchdog-test on the ESP, the feeding stops after ready [t=8.31s]"
        echo "ARIEL-PLAN: ready 13.88"; echo "ARIEL-PLAN: uptime 20.00"; echo "ARIEL-PLAN: unhook exit 0" ;;
    *) echo "fake image: unknown command: $step:$cmd" >&2; exit 127 ;;
esac
exit 0

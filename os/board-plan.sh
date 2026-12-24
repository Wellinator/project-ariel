#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Project Ariel - the image 0.4 board session, one plan (os/README/board.md, "The board session").
#
#   bash os/board-plan.sh <stage>        (Git Bash on the PC, the author's own window)
#
# Stages, in order; each says what the author does next:
#   bazzite-pre    Bazzite, read only, no sudo: the watchdog's bootstatus (baseline) and
#                  tools/smu_metrics_check.py at idle (plan B1)
#   image          the pendrive booted (0.4-dev): first-boot-check (judgements 1-12), then by the
#                  boot's mode (PID 1 starts the launcher itself since 2026-11-21):
#                  - the launcher at power on (the normal boot): item 6, the supervised launcher
#                    judged where it runs (started once, alive, no [error] in its log) and a
#                    visual question. No second launcher is started (the first holds the screen),
#                    and no calibration (the launcher's drawing would share the GPU with it);
#                  - the safe mode (ARIEL/no-launcher, stage safe-on): plan A5 (the calibration
#                    kernel against R and its R / 2 control, hwmon sampled), then the watchdog
#                    hook put on the ESP and a plain reboot: Bazzite's bootstatus must read 0
#   safe-on        the image booted: ARIEL/no-launcher put on the ESP over SSH (the next boots of
#                  the pendrive start no launcher); safe-off removes it
#   image-hook     the pendrive booted again with the hook: the hook marker, the hook and
#                  ARIEL/no-launcher removed by the image itself (the next boot is a normal
#                  one), SSH lost within the timeout, then Bazzite's bootstatus 32
#   bazzite-after  Bazzite, sudo (a password in this window): tools/smu_mailbox_read.py --probe
#                  (plan B3's first step; reads three registers, writes nothing)
#
# The author is at the board for the whole session (the image runs GPU work; nobody else can
# reset the board). Results: captures/<date>-os-board/ (local, not versioned).
#
# Settings: .env (ARIEL_BC_HOST, ARIEL_BC_USER, ARIEL_BC_PORT, ARIEL_BC_KEY): ARIEL_ENV=<path>,
# else this folder's, else the main worktree's. The image answers on the same address with another host key: its own
# known_hosts file in the results folder (never ~/.ssh/known_hosts).
# Smoke test: ARIEL_PLAN_FAKE=<scenario> runs every stage against os/image/board-plan-fake.sh.
set -u
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/.." && pwd)"
# python on the PC (Windows), python3 where only that name exists (Fedora, the dev container)
PY="${PYTHON:-$(command -v python || command -v python3)}"
[ -n "$PY" ] || { echo "board-plan: no python or python3 in PATH (PYTHON=<path> names one)" >&2; exit 2; }

R_US=18181.4                 # tests/perf/README/timestamps-telemetry-clock.md: the locked 1000 MHz reference
R_HALF_US=9090.7             # R / 2, the 2000 MHz state: the control must exit 6
CALIB="./tests/perf/alu_test --blob tests/perf/alu_aco.asb --arith split --groups 4096 --iters 4096"
WD_TIMEOUT=60                # sp5100_tco's default heartbeat, read on Bazzite 2026-11-13
WAIT_BOOT=${ARIEL_PLAN_WAIT:-300}

case "${1:-}" in
    bazzite-pre|image|safe-on|safe-off|image-hook|bazzite-after) ;;
    *) sed -n '3,34p' "$0"; exit 2 ;;
esac

# .env: ARIEL_ENV, else this folder's, else the main worktree's (the tracks share one board)
env_file="${ARIEL_ENV:-$root/.env}"
if [ ! -f "$env_file" ]; then
    main_wt="$(git -C "$root" worktree list --porcelain 2>/dev/null | sed -n '1s/^worktree //p')"
    [ -n "$main_wt" ] && [ -f "$main_wt/.env" ] && env_file="$main_wt/.env"
fi
if [ -z "${ARIEL_PLAN_FAKE:-}" ]; then
    [ -f "$env_file" ] || { echo "no .env at $env_file (set ARIEL_ENV)"; exit 2; }
    # shellcheck disable=SC1090
    eval "$(grep -E '^ARIEL_BC_(HOST|USER|PORT|KEY)=' "$env_file" | tr -d '\r')"
fi
host="${ARIEL_BC_HOST:-bc250}"
key="${ARIEL_BC_KEY:-}"; key="${key/#\~/$HOME}"
out="${ARIEL_PLAN_DIR:-$root/captures/$(date +%Y-%m-%d)-os-board}"
mkdir -p "$out"
sum="$out/summary.txt"

ssh_bin=(ssh); scp_bin=(scp)
if [ -n "${ARIEL_PLAN_FAKE:-}" ]; then
    ssh_bin=(bash "$here/image/board-plan-fake.sh"); scp_bin=(bash "$here/image/board-plan-fake.sh" scp)
fi
keyopt=(); [ -n "$key" ] && keyopt=(-i "$key")
bz_opts=("${keyopt[@]}" -o BatchMode=yes -o ConnectTimeout=5)
scp_opts=("${keyopt[@]}" -o BatchMode=yes -o ConnectTimeout=5)
[ -n "${ARIEL_BC_PORT:-}" ] && { bz_opts+=(-p "$ARIEL_BC_PORT"); scp_opts+=(-P "$ARIEL_BC_PORT"); }
bz_target="${ARIEL_BC_USER:+$ARIEL_BC_USER@}$host"
# The image's login (os/README/boot-system.md, "Logging in"): the default user, by the .env key when the
# pendrive's ARIEL/authorized_keys holds it, else by the image's public default password, given
# by an askpass program (OpenSSH 8.4+, SSH_ASKPASS_REQUIRE=force: never a prompt in this window).
read -r im_user im_pass < "$root/os/br2-external/board/arielos/rootfs-overlay/etc/arielos-login"
printf '#!/bin/sh\necho "%s"\n' "$im_pass" > "$out/askpass.sh" && chmod 0755 "$out/askpass.sh"
im_opts=("${keyopt[@]}" -o ConnectTimeout=5 -o NumberOfPasswordPrompts=1
         -o PreferredAuthentications=publickey,password
         -o UserKnownHostsFile="$out/known_hosts.image" -o StrictHostKeyChecking=accept-new)

bz()  { "${ssh_bin[@]}" "${bz_opts[@]}" "$bz_target" "$@"; }        # Bazzite
im()  { SSH_ASKPASS="$out/askpass.sh" SSH_ASKPASS_REQUIRE=force \
        "${ssh_bin[@]}" "${im_opts[@]}" "$im_user@$host" "$@"; }                # ArielOS
fails=0
judge() {   # judge NAME ok|fail DETAIL
    local tag=PASS; [ "$2" = ok ] || { tag=FAIL; fails=$((fails + 1)); }
    printf '%s %s: %s\n' "$tag" "$1" "$3" | tee -a "$sum"
}
ask() {     # ask QUESTION -> 0 on y
    [ -n "${ARIEL_PLAN_FAKE:-}" ] && { echo "$1 [fake: ${ARIEL_PLAN_ANSWER:-y}]"; [ "${ARIEL_PLAN_ANSWER:-y}" = y ]; return; }
    local a; read -r -p "$1 [y/n] " a; [ "$a" = y ]
}
which_os() {   # the kernel that answers on the address: image / bazzite / none
    # Bazzite first, through ~/.ssh/known_hosts: when the image answers its key does not match
    # and ssh refuses. Asking as root@ first would store Bazzite's key as the image's.
    local r
    if r="$(bz uname -r 2>/dev/null)" && [ -n "$r" ]; then echo bazzite; return; fi
    if r="$(im uname -r 2>/dev/null)" && [ "${r#6.18.}" != "$r" ]; then echo image; return; fi
    echo none
}
wait_for() {   # wait_for image|bazzite SECONDS
    local end=$((SECONDS + $2))
    while [ "$SECONDS" -lt "$end" ]; do
        [ "$(which_os)" = "$1" ] && return 0
        sleep "${ARIEL_PLAN_STEP:-5}"
    done
    [ "$(which_os)" = "$1" ]
}
bootstatus() { bz 'cat /sys/class/watchdog/watchdog0/bootstatus' 2>/dev/null | tr -d '\r'; }

stage_bazzite_pre() {
    [ "$(which_os)" = bazzite ] || { echo "Bazzite does not answer on $host"; return 2; }
    bz 'uname -r; for w in /sys/class/watchdog/watchdog*; do echo "$w $(cat $w/identity) bootstatus $(cat $w/bootstatus)"; done' \
        | tee "$out/bazzite-pre.txt"
    echo "== smu_metrics_check (read only, idle)" | tee -a "$out/bazzite-pre.txt"
    bz 'python3 -I -' < "$root/tools/smu_metrics_check.py" 2>&1 | tee -a "$out/bazzite-pre.txt"
    local rc=${PIPESTATUS[0]}
    judge "B1 metrics check ran" "$([ "$rc" = 0 ] && echo ok)" "output in bazzite-pre.txt (read by the session, not judged here)"
    cat <<EOF

Next: restart the board and pick the USB disk (UEFI entry) in the firmware's boot menu.
When the screen shows "ArielOS ... address", run: bash os/board-plan.sh image
EOF
}

stage_image() {
    echo "waiting for the image on $host (up to $WAIT_BOOT s)"
    wait_for image "$WAIT_BOOT" || { judge "image answers" fail "no 6.18 kernel on $host"; return 1; }
    im 'cat /run/ariel/init.log; echo "---- kernel log ----"; dmesg' > "$out/first-boot.log"
    "$PY" -I "$root/os/image/first-boot-check.py" --target board "$out/first-boot.log" | tee "$out/first-boot-check.txt"
    local rc=${PIPESTATUS[0]}
    judge "first-boot-check (judgements 1-12)" "$([ "$rc" = 0 ] && echo ok)" "first-boot-check.txt"

    # The boot's mode, from PID 1's own line (it comes after "ready": waited for up to 30 s).
    local mode="" end=$((SECONDS + 30))
    while [ -z "$mode" ] && [ "$SECONDS" -lt "$end" ]; do
        mode="$(im "sh -s" 2>/dev/null <<'EOF'
# step:mode
grep '^ARIEL-INIT: launcher' /run/ariel/init.log | head -1
EOF
)"
        [ -n "$mode" ] || sleep "${ARIEL_PLAN_STEP:-2}"
    done
    case "$mode" in
        *"launcher skipped"*) echo "the safe mode (ARIEL/no-launcher): A5 and the watchdog hook" ;;
        *"launcher started"*) stage_item6; return ;;
        *) judge "the boot's mode" fail "no 'ARIEL-INIT: launcher' line in 30 s"; return 1 ;;
    esac

    # A5 needs the clock state known and the safety net armed, else no GPU work at all
    if ! grep -q 'ARIEL-INIT: gpuclock ok' "$out/first-boot.log" || ! grep -q 'ARIEL-INIT: watchdog ok' "$out/first-boot.log"; then
        judge "A5 preconditions" fail "no 'gpuclock ok' or no 'watchdog ok': no GPU work on this boot"
        return 1
    fi
    ask "A5: the author is at the board; run the calibration kernel on the image now?" || { judge "A5" fail "not run (author)"; return 1; }
    im "sh -s" > "$out/a5.txt" 2>&1 <<EOF
# step:a5
cd /system/ariel || exit 9
hw=\$(ls -d /sys/class/drm/card*/device/hwmon/hwmon* | head -1)
echo "== pp_od_clk_voltage before"; cat /sys/class/drm/card*/device/pp_od_clk_voltage
( while :; do t=\$(cut -d' ' -f1 /proc/uptime)
    for f in power1_input power1_average temp1_input in0_input freq1_input; do
      [ -r \$hw/\$f ] && printf '%s %s=%s ' \$t \$f \$(cat \$hw/\$f); done; echo; sleep 1; done ) > /tmp/a5-hwmon.txt &
sampler=\$!
sleep 2
$CALIB --reps 60 --expect-us $R_US --tolerance 1; echo "ARIEL-PLAN: calib exit \$?"
$CALIB --reps 10 --expect-us $R_HALF_US --tolerance 1; echo "ARIEL-PLAN: control exit \$?"
sleep 2; kill \$sampler
echo "== pp_od_clk_voltage after"; cat /sys/class/drm/card*/device/pp_od_clk_voltage
echo "== hwmon (uptime, every 1 s)"; cat /tmp/a5-hwmon.txt
EOF
    local c k
    c="$(sed -n 's/^ARIEL-PLAN: calib exit //p' "$out/a5.txt")"
    k="$(sed -n 's/^ARIEL-PLAN: control exit //p' "$out/a5.txt")"
    judge "A5 calib (every repetition within 1 % of R = $R_US us)" "$([ "$c" = 0 ] && echo ok)" "exit ${c:-none}"
    judge "A5 control (R / 2 must exit 6)" "$([ "$k" = 6 ] && echo ok)" "exit ${k:-none}"
    if [ "$c" != 0 ] || [ "$k" != 6 ]; then
        echo "The clock is not the known 1000 MHz. Reboot back to Bazzite: ssh ... reboot"; return 1
    fi

    ask "Watchdog: put the hook on the ESP and reboot the image now (the control reboot)?" || return 0
    im "sh -s" > "$out/hook-arm.txt" 2>&1 <<'EOF'
# step:arm
esp=$(/usr/lib/arielos/find-label ARIELBOOT) && mkdir -p /mnt/plan && mount -t vfat "$esp" /mnt/plan &&
  touch /mnt/plan/ARIEL/watchdog-test && sync && ls -l /mnt/plan/ARIEL/watchdog-test; r=$?
umount /mnt/plan; echo "ARIEL-PLAN: arm exit $r"
EOF
    judge "hook put on the ESP" "$(grep -q 'ARIEL-PLAN: arm exit 0' "$out/hook-arm.txt" && echo ok)" "hook-arm.txt"
    im reboot >/dev/null 2>&1
    echo "plain reboot sent; the firmware's order boots Bazzite (up to $WAIT_BOOT s)"
    wait_for bazzite "$WAIT_BOOT" || { judge "Bazzite after a plain reboot" fail "no answer"; return 1; }
    local b; b="$(bootstatus)"
    judge "control: bootstatus after a plain reboot = 0" "$([ "$b" = 0 ] && echo ok)" "bootstatus ${b:-unread}"
    cat <<EOF

Next: restart the board and pick the USB disk again. Run at once: bash os/board-plan.sh image-hook
The image stops feeding the watchdog at "ready" and must reset by itself within $WD_TIMEOUT s.
EOF
}

# Item 6, the launcher at power on: PID 1 started it and holds it (os/README/boot-system.md, "The launcher at
# power on"); judged where it runs, nothing started here.
stage_item6() {
    im "sh -s" > "$out/launcher.txt" 2>&1 <<'EOF'
# step:item6
grep '^ARIEL-INIT: launcher' /run/ariel/init.log
p=$(cat /run/ariel/launcher.pid 2>/dev/null)
[ -n "$p" ] && kill -0 "$p" 2>/dev/null && echo "ARIEL-PLAN: launcher alive pid $p"
echo "ARIEL-PLAN: errors $(grep -c '^\[error\]' /run/ariel/launcher.log 2>/dev/null)"
echo "== launcher.log (the last 40 lines)"; tail -40 /run/ariel/launcher.log
EOF
    local n e
    n="$(grep -c '^ARIEL-INIT: launcher started pid' "$out/launcher.txt")"
    e="$(sed -n 's/^ARIEL-PLAN: errors //p' "$out/launcher.txt")"
    judge "item 6 started once by PID 1, never ended" \
        "$([ "$n" = 1 ] && ! grep -q '^ARIEL-INIT: launcher \(ended\|FAIL\)' "$out/launcher.txt" && echo ok)" \
        "$n start(s); $(grep -c '^ARIEL-INIT: launcher \(ended\|FAIL\)' "$out/launcher.txt") end / FAIL line(s), launcher.txt"
    judge "item 6 the launcher is alive" "$(grep -q '^ARIEL-PLAN: launcher alive pid' "$out/launcher.txt" && echo ok)" "launcher.txt"
    judge "item 6 no [error] in its log" "$([ "$e" = 0 ] && echo ok)" "${e:-log unread} [error] line(s)"
    if ask "The monitor on the board: the launcher's Home has been on the screen since power on (nobody started it), the focus moves with the pad, clean text, no flicker?"; then
        judge "item 6 the author's look" ok "as described"
    else
        judge "item 6 the author's look" fail "describe what you saw in the session"
    fi
    cat <<EOF

Next, for plan A5 and the watchdog (they need the safe mode): bash os/board-plan.sh safe-on,
restart the board, pick the USB disk again, then: bash os/board-plan.sh image
EOF
}

stage_safe() {   # $1 on|off: ARIEL/no-launcher on the ESP, over SSH
    [ "$(which_os)" = image ] || { echo "the image does not answer on $host"; return 2; }
    im "sh -s" > "$out/safe-$1.txt" 2>&1 <<EOF
# step:safe
esp=\$(/usr/lib/arielos/find-label ARIELBOOT) && mkdir -p /mnt/plan && mount -t vfat "\$esp" /mnt/plan && {
  if [ $1 = on ]; then touch /mnt/plan/ARIEL/no-launcher && sync && [ -e /mnt/plan/ARIEL/no-launcher ]
  else rm -f /mnt/plan/ARIEL/no-launcher && sync && ! [ -e /mnt/plan/ARIEL/no-launcher ]; fi; }; r=\$?
umount /mnt/plan; echo "ARIEL-PLAN: safe $1 exit \$r"
EOF
    judge "ARIEL/no-launcher $1 (the next boots of the pendrive)" \
        "$(grep -q "ARIEL-PLAN: safe $1 exit 0" "$out/safe-$1.txt" && echo ok)" "safe-$1.txt"
    echo; echo "Next: restart the board (ssh ... reboot goes to Bazzite) and pick the USB disk again."
}

stage_image_hook() {
    echo "waiting for the image on $host (up to $WAIT_BOOT s)"
    wait_for image "$WAIT_BOOT" || { judge "image answers (hook boot)" fail "no answer"; return 1; }
    im "sh -s" > "$out/hook-boot.txt" 2>&1 <<'EOF'
# step:hookboot
grep 'watchdog' /run/ariel/init.log
echo "ARIEL-PLAN: ready $(sed -n 's/.*ARIEL-INIT: ready.*\[t=\([0-9.]*\)s\].*/\1/p' /run/ariel/init.log)"
echo "ARIEL-PLAN: uptime $(cut -d' ' -f1 /proc/uptime)"
esp=$(/usr/lib/arielos/find-label ARIELBOOT) && mkdir -p /mnt/plan && mount -t vfat "$esp" /mnt/plan &&
  rm -f /mnt/plan/ARIEL/watchdog-test /mnt/plan/ARIEL/no-launcher && sync &&
  ! [ -e /mnt/plan/ARIEL/watchdog-test ] && ! [ -e /mnt/plan/ARIEL/no-launcher ]; r=$?
umount /mnt/plan; echo "ARIEL-PLAN: unhook exit $r"
EOF
    local t0=$SECONDS ready up
    judge "hook marker in the init log" "$(grep -q 'watchdog test:' "$out/hook-boot.txt" && echo ok)" "hook-boot.txt"
    judge "hook removed by the image (the next boot is a normal one)" "$(grep -q 'ARIEL-PLAN: unhook exit 0' "$out/hook-boot.txt" && echo ok)" "hook-boot.txt"
    ready="$(sed -n 's/^ARIEL-PLAN: ready //p' "$out/hook-boot.txt")"
    up="$(sed -n 's/^ARIEL-PLAN: uptime //p' "$out/hook-boot.txt")"
    while im true >/dev/null 2>&1; do sleep "${ARIEL_PLAN_STEP:-2}"; [ $((SECONDS - t0)) -gt "$WAIT_BOOT" ] && break; done
    local lost; lost="$(awk -v r="$ready" -v u="$up" -v e=$((SECONDS - t0)) 'BEGIN{printf "%.0f", u - r + e}')"
    # The last feed is at "ready"; the timer fires WD_TIMEOUT s later. Tolerance 15 s: the 2 s
    # poll, the 5 s connect timeout of the failing ssh, and the clock of one feed before ready.
    judge "SSH lost within $WD_TIMEOUT + 15 s of ready" "$([ -n "$ready" ] && [ "$lost" -le $((WD_TIMEOUT + 15)) ] && echo ok)" "about $lost s after ready"
    echo "waiting for Bazzite (the firmware's order after the reset)"
    wait_for bazzite "$WAIT_BOOT" || { judge "Bazzite after the watchdog reset" fail "no answer"; return 1; }
    local b; b="$(bootstatus)"
    judge "bootstatus after the hook = 32 (WDIOF_CARDRESET)" "$([ "$b" = 32 ] && echo ok)" "bootstatus ${b:-unread}"
    echo; echo "Next (sudo, this window): bash os/board-plan.sh bazzite-after"
}

stage_bazzite_after() {
    [ "$(which_os)" = bazzite ] || { echo "Bazzite does not answer on $host"; return 2; }
    bz 'mkdir -p /tmp/ariel-b2' && "${scp_bin[@]}" "${scp_opts[@]}" "$root/tools/smu_mailbox_read.py" "$bz_target:/tmp/ariel-b2/" >/dev/null
    local tty=-t; [ -n "${ARIEL_PLAN_FAKE:-}" ] && tty=
    "${ssh_bin[@]}" $tty "${bz_opts[@]/BatchMode=yes/BatchMode=no}" "$bz_target" \
        'sudo python3 -I /tmp/ariel-b2/smu_mailbox_read.py --probe; echo "ARIEL-PLAN: probe exit $?"; rm -rf /tmp/ariel-b2' \
        2>&1 | tr -d '\r' | tee "$out/b3-probe.txt"
    local m s
    m="$(sed -n 's/.*C2PMSG_66 0x\([0-9a-f]*\).*/\1/p' "$out/b3-probe.txt")"
    s="$(sed -n 's/.*C2PMSG_90 0x\([0-9a-f]*\).*/\1/p' "$out/b3-probe.txt")"
    judge "B3 probe ran" "$(grep -q 'ARIEL-PLAN: probe exit 0' "$out/b3-probe.txt" && echo ok)" "b3-probe.txt"
    judge "B3 probe: C2PMSG_90 a known status" "$([ -n "$s" ] && case $((16#$s)) in 1|251|252|253|254|255) echo ok;; esac)" "0x${s:-unread}"
    judge "B3 probe: C2PMSG_66 a message index below 0x3E" "$([ -n "$m" ] && [ $((16#$m)) -lt 62 ] && [ $((16#$m)) -gt 0 ] && echo ok)" "0x${m:-unread}"
}

case "${1:-}" in
    bazzite-pre)   stage_bazzite_pre ;;
    image)         stage_image ;;
    safe-on)       stage_safe on ;;
    safe-off)      stage_safe off ;;
    image-hook)    stage_image_hook ;;
    bazzite-after) stage_bazzite_after ;;
esac
r=$?
echo "== $1: $fails failure(s); results in $out"
[ "$fails" = 0 ] && exit "$r"
exit 1

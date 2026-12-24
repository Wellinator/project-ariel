#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - two read-only checks of the SMU metrics on the board (gpu-clock plan B1).

  python3 -I tools/smu_metrics_check.py [--card N] [--pairs P] [--trials T]
  python3 -I tools/smu_metrics_check.py --selftest

Read only: sysfs files of the amdgpu card (gpu_metrics, hwmon), no root, no writes. Each read of
gpu_metrics or of a hwmon power / temperature file makes the driver send one
TransferTableSmu2Dram to the firmware (the driver's own lock, the driver's own message), which is
what every hwmon reader does. Sources: research/bc250-power-management.md, "The metrics layout
(B1)".

Check W (wrap): the firmware's CurrentSocketPower is a uint32 in mW (SmuMetricsTable_t,
smu11_driver_if_cyan_skillfish.h); gpu_metrics_v2_2.average_socket_power is a uint16
(kgd_pp_interface.h) and cyan_skillfish_get_gpu_metrics() assigns it with no scaling. Hypothesis:
the gpu_metrics value is the power in mW modulo 65536. Each pair reads gpu_metrics (which bypasses
the driver's 1 ms metrics cache) and then power1_input (Current.CurrentSocketPower through the
same cache, so normally the same transfer). The hwmon value is predicted from the gpu_metrics
value v with this kernel's conversion for every candidate v + 65536 k; a pair is
  same   when k = 0 matches exactly,
  wrap   when some k >= 1 matches exactly and k = 0 does not,
  other  when nothing matches (a second transfer came in between, e.g. the governor's).
Judged only with the socket above 65.535 W (a GPU load run by someone else at the same time):
the hypothesis holds if the pairs there are "wrap" and none "same". At idle (about 50 W on
Bazzite) every pair should be "same": that is the control that the pairing reads one transfer.

Check A (the Average window): hypothesis: the firmware's Average half is accumulated since the
previous TransferTableSmu2Dram, so a transfer made shortly after another one returns 0 there
(docs/BOARD-FACTS/machine-and-clock.md, "power1_average reads 0 right after a gpu_metrics read"). Each trial waits
60 ms, reads temp1_input (transfer T0), waits g ms, then
  variant M: reads gpu_metrics (a forced transfer T1, window g) and power1_average at once;
  variant H: reads power1_average alone (a transfer T1 only when g is past the 1 ms cache).
The window hypothesis predicts zeros in M for small g including g = 0, and zeros in H only for g
past the cache but short; "gpu_metrics is special" predicts no zeros in H at any g. Control: at
g = 50 ms both variants must be non-zero, or the sensor reads nothing and no verdict is given.
"""
import argparse
import glob
import os
import struct
import sys
import time

GM_SIZE = 128
OFF_SOCKET = 40          # average_socket_power: header 4, temps 2+2+16+4, activity 4, u64 at 32
GAPS_MS = (0, 2, 3, 5, 10, 20, 50)


def hwmon_from_mw(mw, kernel):
    """The power*_input / power1_average value (uW) the driver prints for mW, per kernel.

    v6.18.62: cyan_skillfish_get_smu_metrics_data() returns (mW << 8) / 1000 and amdgpu_pm.c
    prints power_2_mwatt(q) * 1000, power_2_mwatt(q) = (q >> 8) * 1000 + (q & 0xff).
    v7.2.11: the metrics data returns mW and amdgpu_hwmon_get_power() prints q * 1000.
    """
    if kernel == '6.18':
        q = ((mw << 8) // 1000) & 0xffffffff
        return ((q >> 8) * 1000 + (q & 0xff)) * 1000
    if kernel == '7.2':
        return mw * 1000
    raise ValueError(kernel)


def classify(v, hw_uw, kernel, kmax=4):
    if hwmon_from_mw(v, kernel) == hw_uw:
        return 'same'
    for k in range(1, kmax + 1):
        if hwmon_from_mw(v + 65536 * k, kernel) == hw_uw:
            return 'wrap'
    return 'other'


def kernel_of(release):
    for k in ('6.18', '7.2'):
        if release.startswith(k + '.'):
            return k
    return None


def selftest():
    fails = 0

    def check(name, got, want):
        nonlocal fails
        ok = got == want
        fails += not ok
        print('%s %s: %r (want %r)' % ('PASS' if ok else 'FAIL', name, got, want))

    # The offset of average_socket_power from the struct's own order (tools/gpu_metrics.py FMT).
    fmt = '<HBB2H8H2H2HQ4H'
    check('offset of average_socket_power', struct.calcsize(fmt) - 8, OFF_SOCKET)
    for kern in ('6.18', '7.2'):
        for mw in (50123, 118000):
            hw = hwmon_from_mw(mw, kern)
            want = 'same' if mw < 65536 else 'wrap'
            check('%s %d mW as gpu_metrics stores it' % (kern, mw), classify(mw & 0xffff, hw, kern), want)
        # Control: an untruncated value above 65535 cannot exist in a uint16; a reading of the
        # full value against a different hwmon value must be "other", not "wrap".
        check('%s control: unrelated pair' % kern, classify(1234, hwmon_from_mw(118000, kern), kern), 'other')
        # Control: the check sees the defect, a full-width store would read "same".
        check('%s control: no truncation' % kern, classify(118000, hwmon_from_mw(118000, kern), kern), 'same')
    check('6.18 conversion of 50 W', hwmon_from_mw(50000, '6.18'), 50000000)
    check('6.18 conversion of 50.5 W (fraction misscaled)', hwmon_from_mw(50500, '6.18'), 50128000)
    print('selftest: %d failure(s)' % fails)
    return 1 if fails else 0


def read_int(path):
    with open(path) as f:
        return int(f.read().strip())


def read_gm(path):
    with open(path, 'rb') as f:
        b = f.read()
    if len(b) < GM_SIZE or struct.unpack_from('<HBB', b, 0) != (GM_SIZE, 2, 2):
        raise SystemExit('gpu_metrics: not v2.2 (%d bytes): stop' % len(b))
    return struct.unpack_from('<H', b, OFF_SOCKET)[0]


def spin(ms):
    end = time.perf_counter() + ms / 1000.0
    while time.perf_counter() < end:
        pass


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--card', type=int, default=None)
    ap.add_argument('--pairs', type=int, default=200)
    ap.add_argument('--trials', type=int, default=30)
    ap.add_argument('--selftest', action='store_true')
    a = ap.parse_args()
    if a.selftest:
        return selftest()

    rel = os.uname().release
    kern = kernel_of(rel)
    if kern is None:
        print('kernel %s: conversion not read for this version (6.18 / 7.2 only): stop' % rel)
        return 2
    cards = [a.card] if a.card is not None else range(8)
    dev = None
    for n in cards:
        d = '/sys/class/drm/card%d/device' % n
        if os.path.exists(d + '/gpu_metrics'):
            dev = d
            break
    if dev is None:
        print('no card with gpu_metrics: stop')
        return 2
    hw = (glob.glob(dev + '/hwmon/hwmon*') or [None])[0]
    if hw is None:
        print('no hwmon: stop')
        return 2
    gm = dev + '/gpu_metrics'
    print('kernel %s (conversion %s), %s, %s' % (rel, kern, gm, hw))

    # Check W.
    counts = {}
    hi = {'same': 0, 'wrap': 0, 'other': 0}
    for _ in range(a.pairs):
        spin(15)
        v = read_gm(gm)
        p = read_int(hw + '/power1_input')
        c = classify(v, p, kern)
        counts[c] = counts.get(c, 0) + 1
        if p > hwmon_from_mw(65535, kern):
            hi[c] += 1
    print('W: %d pairs: %s; of them with power1_input above 65.535 W: %s' % (a.pairs, counts, hi))
    n_hi = sum(hi.values())
    if n_hi == 0:
        print('W: no pair above 65.535 W: the wrap is not judged (idle); control: all pairs "same" = %s'
              % ('yes' if counts.get('same', 0) == a.pairs else 'NO'))
    else:
        print('W: above 65.535 W: hypothesis %s' % ('HOLDS' if hi['wrap'] and not hi['same'] else 'NOT shown'))

    # Check A.
    print('A: g_ms  M_zero/T  H_zero/T')
    res = {}
    for g in GAPS_MS:
        zm = zh = 0
        for _ in range(a.trials):
            spin(60)
            read_int(hw + '/temp1_input')
            spin(g)
            read_gm(gm)
            zm += read_int(hw + '/power1_average') == 0
            spin(60)
            read_int(hw + '/temp1_input')
            spin(g)
            zh += read_int(hw + '/power1_average') == 0
        res[g] = (zm, zh)
        print('A: %4d  %3d/%d  %3d/%d' % (g, zm, a.trials, zh, a.trials))
    zm50, zh50 = res[50]
    if zm50 or zh50:
        print('A: control failed: zeros at g = 50 ms: no verdict')
    else:
        print('A: control ok (no zeros at 50 ms); H zeros anywhere: %s'
              % ('yes (window hypothesis)' if any(res[g][1] for g in GAPS_MS) else 'no'))
    return 0


if __name__ == '__main__':
    sys.exit(main())

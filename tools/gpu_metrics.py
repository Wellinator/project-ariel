#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - sample the GPU's telemetry on the board (Phase 4 survey).

  python3 -I tools/gpu_metrics.py [--seconds S] [--period-ms P] [--card N]

Prints one line per sample, then a summary per field (min / median / max):
  - /sys/class/drm/card<N>/device/gpu_metrics, decoded as struct gpu_metrics_v2_2
    (Linux drivers/gpu/drm/amd/include/kgd_pp_interface.h; the header must read size 128,
    format 2, content 2, or the script stops). On this chip the SMU driver fills it in
    drivers/gpu/drm/amd/pm/swsmu/smu11/cyan_skillfish_ppt.c cyan_skillfish_get_gpu_metrics():
      average_gfxclk_frequency <- Average.GfxclkFrequency
      current_gfxclk           <- Current.GfxclkFrequency (the same source as hwmon freq1_input
                                  and pp_dpm_sclk's current line: not a clock reading on this
                                  board, docs/BOARD-FACTS/machine-and-clock.md "GPU clock")
      temperature_gfx / _soc   <- Current.GfxTemperature / SocTemperature (centi-degrees C:
                                  the driver's hwmon path divides by 100)
  - hwmon of the same card: temp1_input (edge, m°C), power1_average / power1_input (µW, PPT),
    freq1_input (Hz).
Fields reading 0xffff are not filled by the driver and are left out.
"""
import argparse
import glob
import statistics
import struct
import sys
import time

FMT = '<HBB2H8H2H2HQ4H8H6H6H8H2HIH3HQ'
NAMES = (['size', 'frev', 'crev', 't_gfx', 't_soc'] + ['t_core%d' % i for i in range(8)] +
         ['t_l3_0', 't_l3_1', 'gfx_act', 'mm_act', 'sys_ns', 'p_socket', 'p_cpu', 'p_soc', 'p_gfx'] +
         ['p_core%d' % i for i in range(8)] +
         ['avg_gfxclk', 'avg_socclk', 'avg_uclk', 'avg_fclk', 'avg_vclk', 'avg_dclk',
          'cur_gfxclk', 'cur_socclk', 'cur_uclk', 'cur_fclk', 'cur_vclk', 'cur_dclk'] +
         ['cur_core%d' % i for i in range(8)] +
         ['cur_l3_0', 'cur_l3_1', 'throttle', 'fan', 'pad0', 'pad1', 'pad2', 'indep_throttle'])
SHOW = ['avg_gfxclk', 'cur_gfxclk', 't_gfx', 't_soc', 'p_socket', 'p_soc', 'p_gfx', 'throttle',
        'hw_temp_mC', 'hw_ppt_avg_uW', 'hw_ppt_uW', 'hw_freq_Hz']


def read_int(path):
    try:
        with open(path) as f:
            return int(f.read().strip())
    except (OSError, ValueError):
        return None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--seconds', type=float, default=10.0)
    ap.add_argument('--period-ms', type=float, default=100.0)
    ap.add_argument('--card', type=int, default=1)
    a = ap.parse_args()
    assert struct.calcsize(FMT) == 128
    dev = '/sys/class/drm/card%d/device' % a.card
    hw = (glob.glob(dev + '/hwmon/hwmon*') or [None])[0]
    rows = []
    t0 = time.monotonic()
    print('t_s ' + ' '.join(SHOW), flush=True)
    while time.monotonic() - t0 < a.seconds:
        with open(dev + '/gpu_metrics', 'rb') as f:
            b = f.read()
        d = dict(zip(NAMES, struct.unpack(FMT, b[:128])))
        if (d['size'], d['frev'], d['crev']) != (128, 2, 2):
            print('gpu_metrics: header %d/%d/%d, not v2.2: stop' % (d['size'], d['frev'], d['crev']))
            return 1
        if hw:
            d['hw_temp_mC'] = read_int(hw + '/temp1_input')
            d['hw_ppt_avg_uW'] = read_int(hw + '/power1_average')
            d['hw_ppt_uW'] = read_int(hw + '/power1_input')
            d['hw_freq_Hz'] = read_int(hw + '/freq1_input')
        t = time.monotonic() - t0
        rows.append(d)
        print('%.2f ' % t + ' '.join(str(d.get(k)) for k in SHOW), flush=True)
        time.sleep(a.period_ms / 1000.0)
    print('summary over %d samples (min / median / max):' % len(rows))
    for k in SHOW:
        v = [r.get(k) for r in rows if r.get(k) is not None and r.get(k) != 0xffff]
        if v:
            print('  %-14s %s / %s / %s' % (k, min(v), statistics.median(v), max(v)))
    return 0


if __name__ == '__main__':
    sys.exit(main())

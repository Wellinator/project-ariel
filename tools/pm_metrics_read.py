#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - read the firmware's whole metrics table from pm_metrics (power track, S6).

  python3 -I tools/pm_metrics_read.py [PATH]
  python3 -I tools/pm_metrics_read.py --selftest

Read only. PATH is a pm_metrics file or a saved copy of one; with no PATH the first
/sys/class/drm/card*/device/pm_metrics is read. The file exists only on a kernel with
os/br2-external/patches/linux/0001-drm-amd-pm-cyan_skillfish-add-get_pm_metrics.patch
(sdk/PROPOSAL-power-telemetry.md, 1A). No root is needed. Each read of the sysfs file makes the
driver fetch the table from the firmware (TransferTableSmu2Dram, bypassing the driver's 1 ms
cache), which may close the firmware's Average window for every other reader
(research/bc250-power-management.md, "Readings (H)").

Layout (Linux v6.18.62, drivers/gpu/drm/amd/):
  struct amdgpu_pmmetrics_header, include/kgd_pp_interface.h lines 1596-1602, 16 bytes:
    uint16_t structure_size, uint16_t pad, uint32_t mp1_ip_discovery_version,
    uint32_t pmfw_version, uint32_t pmmetrics_version
  then the raw SmuMetrics_t, pm/swsmu/inc/pmfw_if/smu11_driver_if_cyan_skillfish.h lines 39-77,
  244 bytes: SmuMetricsTable_t Current (116 bytes) at 0, Average at 116, then uint32_t
  SampleStartTime at 232, SampleStopTime at 236, Accnt at 240. Units are the header's comments;
  the three window words carry none there, so they are printed raw.
The patch fills the header as smu_v13_0_6_get_pm_metrics() does: structure_size = 16 + 244 = 260,
mp1_ip_discovery_version = amdgpu_ip_version(adev, MP1_HWIP, 0) = IP_VERSION(11, 0, 8) on this
chip (amdgpu/amdgpu.h lines 804-806 and 1325-1332: major << 24 | minor << 16 | rev << 8,
variant and subrevision masked off; pm/swsmu/amdgpu_smu.c line 750), pmmetrics_version = the
table's version, which cyan_skillfish_tables_init() never sets (0). The machine is little-endian.

Refused, with exit 2: a file shorter than the header or than structure_size ("short"), an MP1
version other than 11.0.8 ("ip": another chip, whose table this layout does not describe, or a
byte-swapped header), a structure_size other than 260 ("size"), bytes past structure_size
("length").
"""
import argparse
import glob
import struct
import sys

HEADER_FMT = '<HHIII'
HEADER_SIZE = 16
TABLE_SIZE = 244
STRUCTURE_SIZE = HEADER_SIZE + TABLE_SIZE
MP1_CYAN_SKILLFISH = (11 << 24) | (0 << 16) | (8 << 8)   # IP_VERSION(11, 0, 8)

# SmuMetricsTable_t, in order: (name, count, struct code, unit).
HALF_FIELDS = (
    ('CoreFrequency', 6, 'H', 'MHz'),
    ('CorePower', 6, 'I', 'mW'),
    ('CoreTemperature', 6, 'H', 'centi-C'),
    ('L3Frequency', 2, 'H', 'MHz'),
    ('L3Temperature', 2, 'H', 'centi-C'),
    ('C0Residency', 6, 'H', '%'),
    ('GfxclkFrequency', 1, 'H', 'MHz'),
    ('GfxTemperature', 1, 'H', 'centi-C'),
    ('SocclkFrequency', 1, 'H', 'MHz'),
    ('VclkFrequency', 1, 'H', 'MHz'),
    ('DclkFrequency', 1, 'H', 'MHz'),
    ('MemclkFrequency', 1, 'H', 'MHz'),
    ('Voltage', 2, 'I', 'mV [VDDCR_VDD, VDDCR_GFX]'),
    ('Current', 2, 'I', 'mA [VDDCR_VDD, VDDCR_GFX]'),
    ('Power', 2, 'I', 'mW [VDDCR_VDD, VDDCR_GFX]'),
    ('CurrentSocketPower', 1, 'I', 'mW'),
    ('SocTemperature', 1, 'H', 'centi-C'),
    ('EdgeTemperature', 1, 'H', '(no unit in the header)'),
    ('ThrottlerStatus', 1, 'H', '(no unit in the header)'),
    ('Spare', 1, 'H', ''),
)
HALF_FMT = '<' + ''.join('%d%s' % (n, c) for _, n, c, _ in HALF_FIELDS)
HALF_SIZE = 116
OFF_AVERAGE = 116
OFF_WINDOW = 232            # SampleStartTime, SampleStopTime, Accnt
OFF_POWER = 96              # in each half
OFF_SOCKET = 104            # in each half


class Refused(Exception):
    def __init__(self, reason, text):
        Exception.__init__(self, text)
        self.reason = reason


def offset_of(name):
    off = 0
    for n, cnt, code, _ in HALF_FIELDS:
        if n == name:
            return off
        off += cnt * struct.calcsize('<' + code)
    raise KeyError(name)


def parse_half(b):
    vals = struct.unpack_from(HALF_FMT, b, 0)
    out, i = {}, 0
    for name, cnt, _, _ in HALF_FIELDS:
        out[name] = list(vals[i:i + cnt]) if cnt > 1 else vals[i]
        i += cnt
    return out


def parse(blob):
    """The header and the table of one pm_metrics read, or Refused."""
    if len(blob) < HEADER_SIZE:
        raise Refused('short', 'short: %d bytes, less than the %d-byte header' % (len(blob), HEADER_SIZE))
    size, pad, ip, pmfw, ver = struct.unpack_from(HEADER_FMT, blob, 0)
    if ip != MP1_CYAN_SKILLFISH:
        raise Refused('ip', 'ip: mp1_ip_discovery_version 0x%08x, not IP_VERSION(11, 0, 8) 0x%08x '
                      '(another chip, or a byte-swapped header)' % (ip, MP1_CYAN_SKILLFISH))
    if size != STRUCTURE_SIZE:
        raise Refused('size', 'size: structure_size %d, not %d (16 + sizeof(SmuMetrics_t) 244)'
                      % (size, STRUCTURE_SIZE))
    if len(blob) < size:
        raise Refused('short', 'short: %d bytes, structure_size %d' % (len(blob), size))
    if len(blob) > size:
        raise Refused('length', 'length: %d bytes, more than structure_size %d' % (len(blob), size))
    t = blob[HEADER_SIZE:HEADER_SIZE + TABLE_SIZE]
    start, stop, accnt = struct.unpack_from('<3I', t, OFF_WINDOW)
    return {
        'header': {'structure_size': size, 'pad': pad, 'mp1_ip_discovery_version': ip,
                   'pmfw_version': pmfw, 'pmmetrics_version': ver},
        'Current': parse_half(t[0:HALF_SIZE]),
        'Average': parse_half(t[OFF_AVERAGE:OFF_AVERAGE + HALF_SIZE]),
        'SampleStartTime': start, 'SampleStopTime': stop, 'Accnt': accnt,
    }


def ipv(v):
    return '%d.%d.%d' % (v >> 24, (v >> 16) & 0xff, (v >> 8) & 0xff)


def show(m, src):
    h = m['header']
    print('%s: structure_size %d, pad %d, mp1 %s (0x%08x), pmfw_version 0x%08x, pmmetrics_version %d'
          % (src, h['structure_size'], h['pad'], ipv(h['mp1_ip_discovery_version']),
             h['mp1_ip_discovery_version'], h['pmfw_version'], h['pmmetrics_version']))
    print('%-20s %-34s %-34s %s' % ('field', 'Current', 'Average', 'unit'))
    for name, _, _, unit in HALF_FIELDS:
        c, a = m['Current'][name], m['Average'][name]
        fc = ' '.join(str(x) for x in c) if isinstance(c, list) else str(c)
        fa = ' '.join(str(x) for x in a) if isinstance(a, list) else str(a)
        print('%-20s %-34s %-34s %s' % (name, fc, fa, unit))
    print('SampleStartTime %d  SampleStopTime %d  (stop - start %d)  Accnt %d  (raw; no unit in the header)'
          % (m['SampleStartTime'], m['SampleStopTime'],
             (m['SampleStopTime'] - m['SampleStartTime']) & 0xffffffff, m['Accnt']))


def synth(size=STRUCTURE_SIZE, ip=MP1_CYAN_SKILLFISH, swap=False, extra=0):
    """A pm_metrics blob: each half's fields numbered, the window words set."""
    halves = []
    for base in (1000, 2000):
        vals, k = [], 0
        for _, cnt, code, _ in HALF_FIELDS:
            for _ in range(cnt):
                vals.append(base + k)
                k += 1
        halves.append(struct.pack(HALF_FMT, *vals))
    table = halves[0] + halves[1] + struct.pack('<3I', 70000, 70250, 25)
    hdr = struct.pack('>HHIII' if swap else HEADER_FMT, size, 0, ip, 0x12345678, 0)   # pmfw_version: synthetic
    return hdr + table + b'\0' * extra


def selftest():
    fails = 0

    def check(name, got, want):
        nonlocal fails
        ok = got == want
        fails += not ok
        print('%s %s: %r (want %r)' % ('PASS' if ok else 'FAIL', name, got, want))

    def reason(blob):
        try:
            parse(blob)
            return 'accepted'
        except Refused as e:
            return e.reason
        except Exception as e:      # a parse that runs past its checks
            return 'crash: %s' % type(e).__name__

    # The layout against the offsets read with gcc on the kernel's header (2026-11-27).
    check('sizeof(SmuMetricsTable_t)', struct.calcsize(HALF_FMT), HALF_SIZE)
    check('offset of Power', offset_of('Power'), OFF_POWER)
    check('offset of CurrentSocketPower', offset_of('CurrentSocketPower'), OFF_SOCKET)
    check('sizeof(SmuMetrics_t)', 2 * HALF_SIZE + 12, TABLE_SIZE)
    check('sizeof(amdgpu_pmmetrics_header)', struct.calcsize(HEADER_FMT), HEADER_SIZE)

    # A good blob, and the parse against bytes poked at the stated offsets (not through HALF_FMT).
    b = bytearray(synth())
    struct.pack_into('<I', b, HEADER_SIZE + OFF_POWER + 4, 123456)                  # Current.Power[1]
    struct.pack_into('<I', b, HEADER_SIZE + OFF_AVERAGE + OFF_SOCKET, 654321)       # Average socket
    struct.pack_into('<I', b, HEADER_SIZE + 240, 77)                                # Accnt
    m = parse(bytes(b))
    check('good blob: structure_size', m['header']['structure_size'], 260)
    check('good blob: Current.Power[1] at 96 + 4', m['Current']['Power'][1], 123456)
    check('good blob: Average.CurrentSocketPower at 116 + 104', m['Average']['CurrentSocketPower'], 654321)
    check('good blob: Accnt at 240', m['Accnt'], 77)
    check('good blob: SampleStartTime, SampleStopTime', (m['SampleStartTime'], m['SampleStopTime']), (70000, 70250))
    check('good blob: Average.GfxclkFrequency numbered', m['Average']['GfxclkFrequency'], 2000 + 28)
    check('good blob: Spare is the last field of a half', m['Current']['Spare'], 1000 + 44)

    # Controls: each must be refused for its own reason.
    check('control: short file (200 of 260 bytes)', reason(synth()[:200]), 'short')
    check('control: short header (10 bytes)', reason(synth()[:10]), 'short')
    check('control: wrong size (structure_size 256, 4 bytes fewer)', reason(synth(size=256)[:256]), 'size')
    check('control: wrong size (structure_size 264, 4 bytes more)', reason(synth(size=264, extra=4)), 'size')
    check('control: byte-swapped header', reason(synth(swap=True)), 'ip')
    check('control: another chip (MP1 13.0.6)', reason(synth(ip=(13 << 24) | (6 << 8))), 'ip')
    check('control: bytes past structure_size', reason(synth(extra=4)), 'length')
    print('selftest: %d failure(s)' % fails)
    return 1 if fails else 0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('path', nargs='?')
    ap.add_argument('--selftest', action='store_true')
    a = ap.parse_args()
    if a.selftest:
        return selftest()
    path = a.path
    if path is None:
        found = sorted(glob.glob('/sys/class/drm/card*/device/pm_metrics'))
        if not found:
            print('no /sys/class/drm/card*/device/pm_metrics (a kernel without the patch, or no '
                  'amdgpu with power management): stop')
            return 2
        path = found[0]
    with open(path, 'rb') as f:
        blob = f.read(4097)
    try:
        m = parse(blob)
    except Refused as e:
        print('%s: refused, %s' % (path, e))
        return 2
    show(m, path)
    return 0


if __name__ == '__main__':
    sys.exit(main())

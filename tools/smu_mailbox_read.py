#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - read-only SMU messages through the driver's own mailbox (gpu-clock plan B2 / U9).

  sudo python3 -I tools/smu_mailbox_read.py --probe [--card N]
  sudo python3 -I tools/smu_mailbox_read.py --author-present [--card N] [--msg 0x37 ...]
  python3 -I tools/smu_mailbox_read.py --selftest

NEVER RUN UNATTENDED. A message is three register writes to the mailbox the amdgpu driver uses
for every SMU message (MP1_SMN_C2PMSG_66 / 82 / 90), outside the driver's message_lock. Board
plan B3 only, the author present, after A5. Sources: research/bc250-power-management.md, "The
mailbox read tool (B2)".

The messages, from the kernel's smu_v11_8_ppsmc.h (v6.18.62): QueryGfxclk 0xF, GetGfxFrequency
0x37, GetGfxVid 0x38. Only these three are ever sent, with argument 0 (the argument the community
governor sends for them; their argument formats are not in the kernel). Nothing that sets state.

Access path: amdgpu's debugfs file amdgpu_regs (amdgpu_debugfs.c): the file position is the MMIO
byte offset, bit 23 makes each access take adev->pm.mutex (pm_pg_lock). The registers are
SOC15_REG_OFFSET(MP1, 0, mmMP1_SMN_C2PMSG_n): the MP1 instance 0 segment 0 base (dwords) from the
kernel's own IP discovery (sysfs ip_discovery/die/0/MP1/0/base_addr) plus 0x282 / 0x292 / 0x29a
(mp_11_0_offset.h, BASE_IDX 0); byte offset = 4 x that. Not the community's route (host bridge
config 0xB8 / 0xBC): v6.18 and v7.2 reserve the host bridge's whole config space for the kernel
(amd_node.c) and a user write there taints the kernel (pci-sysfs.c, TAINT_USER).

One transaction, in the kernel's order (smu_cmn.c, smu_cmn_send_smc_msg_with_param):
  read C2PMSG_90; 0 = a message in flight: refuse (the kernel would wait; this tool does not)
  write C2PMSG_90 = 0, C2PMSG_82 = 0, C2PMSG_66 = id
  poll C2PMSG_90 until non-zero, at most 2 s (the kernel: usec_timeout 100000 x 20 x 1 us)
  read C2PMSG_82 = the result (smu_cmn_read_arg)
Status codes from smu_cmn.c: 1 OK, 0xFF failed, 0xFE unknown, 0xFD bad prerequisite, 0xFC busy.
Any status other than OK, or no answer, stops the run: nothing more is sent.
"""
import argparse
import glob
import os
import sys
import tempfile
import time

# Kernel facts (v6.18.62; same in v7.2.11 where noted in the research file)
MSG = {0x0F: 'QueryGfxclk', 0x37: 'GetGfxFrequency', 0x38: 'GetGfxVid'}   # smu_v11_8_ppsmc.h
C2PMSG_66, C2PMSG_82, C2PMSG_90 = 0x0282, 0x0292, 0x029a                  # mp_11_0_offset.h
PM_PG_LOCK = 1 << 23                                                      # amdgpu_debugfs.c
STATUS = {0x01: 'OK', 0xFF: 'CMD_FAIL (EIO)', 0xFE: 'CMD_UNKNOWN (EOPNOTSUPP)',
          0xFD: 'CMD_BAD_PREREQ (EINVAL)', 0xFC: 'BUSY_OTHER (EBUSY)',
          0xFB: 'DEBUG_END (EREMOTEIO)'}                                  # smu_cmn.c
TIMEOUT_S = 2.0
MP1_VERSION = (11, 0, 8)     # the BC-250's MP1 (research file, "Review of the plan")
# Known SMU users that would send messages during the transaction (process names). Not complete:
# any program reading gpu_metrics or an amdgpu hwmon power/temperature file is one.
READERS = ('oberon-governor', 'oberon', 'cyan-skillfish-governor', 'cyan-skillfish-g',
           'amdgpu_top', 'sensors', 'lact', 'lactd', 'coolercontrold', 'nvtop', 'radeontop',
           'mangohud', 'gpu_metrics.py', 'smu_metrics_check.py')


class Refused(Exception):
    pass


def vid_to_mv(vid):
    """SVI2 voltage code to mV: (6200 - vid x 25) / VOLTAGE_SCALE 4 (powerplay smu_helper.c
    convert_to_vddc, hwmgr.h). Whether GetGfxVid returns an SVI2 code is a board question."""
    return (6200 - vid * 25) / 4


def reg_offsets(mp1_base):
    """Byte positions in amdgpu_regs, pm_pg_lock set, for (msg, arg, resp)."""
    return tuple(PM_PG_LOCK | ((mp1_base + r) * 4) for r in (C2PMSG_66, C2PMSG_82, C2PMSG_90))


def parse_lockdown(text):
    """'[none] integrity confidentiality' -> 'none'."""
    for w in text.split():
        if w.startswith('[') and w.endswith(']'):
            return w[1:-1]
    return None


def find_readers(proc='/proc'):
    hits = []
    for d in glob.glob(os.path.join(proc, '[0-9]*')):
        if os.path.basename(d) == str(os.getpid()):
            continue
        names = []
        try:
            with open(os.path.join(d, 'comm')) as f:
                names.append(f.read().strip())
            with open(os.path.join(d, 'cmdline'), 'rb') as f:
                names += [os.path.basename(a.decode('utf-8', 'replace'))
                          for a in f.read().split(b'\0')[:2] if a]
        except OSError:
            continue
        for n in names:
            if n in READERS:
                hits.append('%s (pid %s)' % (n, os.path.basename(d)))
                break
    return hits


def mp1_from_discovery(dev_dir):
    """(base0, (major, minor, revision)) of MP1 instance 0 from the kernel's IP discovery."""
    ip = os.path.join(dev_dir, 'ip_discovery', 'die', '0', 'MP1', '0')
    try:
        with open(os.path.join(ip, 'base_addr')) as f:
            base = int(f.read().split()[0], 16)
        ver = []
        for k in ('major', 'minor', 'revision'):
            with open(os.path.join(ip, k)) as f:
                ver.append(int(f.read().strip(), 0))
    except (OSError, ValueError, IndexError) as e:
        raise Refused('no MP1 in %s (%s)' % (ip, e))
    return base, tuple(ver)


def find_debugfs(dbg_root, pci_slot):
    """The dri debugfs directory whose 'name' names this PCI device and that has amdgpu_regs."""
    for d in sorted(glob.glob(os.path.join(dbg_root, 'dri', '*'))):
        try:
            with open(os.path.join(d, 'name')) as f:
                name = f.read()
        except OSError:
            continue
        if ('dev=%s' % pci_slot) in name and os.path.exists(os.path.join(d, 'amdgpu_regs')):
            return d
    raise Refused('no dri debugfs entry with amdgpu_regs for %s under %s' % (pci_slot, dbg_root))


class DebugfsRegs:
    """amdgpu_regs: 4-byte pread / pwrite at the register's byte offset (the kernel's own path)."""

    def __init__(self, path):
        self.fd = os.open(path, os.O_RDWR)

    def read(self, pos):
        return int.from_bytes(os.pread(self.fd, 4, pos), 'little')

    def write(self, pos, value):
        if os.pwrite(self.fd, value.to_bytes(4, 'little'), pos) != 4:
            raise OSError('short write at 0x%x' % pos)


class Mailbox:
    def __init__(self, regs, mp1_base, timeout_s=TIMEOUT_S, clock=time.monotonic):
        self.regs = regs
        self.msg, self.arg, self.resp = reg_offsets(mp1_base)
        self.timeout_s = timeout_s
        self.clock = clock

    def snapshot(self):
        return {'C2PMSG_66': self.regs.read(self.msg), 'C2PMSG_82': self.regs.read(self.arg),
                'C2PMSG_90': self.regs.read(self.resp)}

    def send(self, msg_id):
        """One transaction. Returns (status, result, us). Raises Refused before any write."""
        if msg_id not in MSG:
            raise Refused('message 0x%02x is not one of the read messages %s' %
                          (msg_id, ', '.join('0x%02x' % m for m in sorted(MSG))))
        if self.regs.read(self.resp) == 0:
            raise Refused('C2PMSG_90 = 0 before sending: a message is in flight')
        t0 = self.clock()
        self.regs.write(self.resp, 0)
        self.regs.write(self.arg, 0)
        self.regs.write(self.msg, msg_id)
        while True:
            status = self.regs.read(self.resp)
            if status != 0:
                break
            if self.clock() - t0 > self.timeout_s:
                return None, None, int((self.clock() - t0) * 1e6)
        us = int((self.clock() - t0) * 1e6)
        return status, self.regs.read(self.arg), us


def describe(msg_id, value):
    if msg_id == 0x37:
        return '%d (the community reads it as MHz; to judge against the calibration kernel)' % value
    if msg_id == 0x38:
        return '%d = 0x%x (if an SVI2 code: %.2f mV)' % (value, value, vid_to_mv(value))
    return '%d = 0x%x' % (value, value)


def preflight(a, proc='/proc'):
    """Every refusal before the debugfs file is opened. Returns (debugfs dir, MP1 base)."""
    if not a.selftest and os.geteuid() != 0:
        raise Refused('needs root (debugfs)')
    try:
        with open('/sys/kernel/security/lockdown') as f:
            mode = parse_lockdown(f.read())
        if mode not in (None, 'none'):
            raise Refused('kernel lockdown is "%s": debugfs writes are blocked' % mode)
    except FileNotFoundError:
        pass
    readers = find_readers(proc)
    if readers and not a.probe:
        raise Refused('SMU users alive: %s; stop them first' % ', '.join(readers))
    if readers:
        print('SMU users alive (probe reads only, so not refused): %s' % ', '.join(readers))
    dev = os.path.realpath('/sys/class/drm/card%d/device' % a.card)
    try:
        with open(os.path.join(dev, 'vendor')) as f:
            vendor = f.read().strip()
    except OSError:
        raise Refused('no /sys/class/drm/card%d' % a.card)
    if vendor != '0x1002':
        raise Refused('card%d is not an AMD device' % a.card)
    base, ver = mp1_from_discovery(dev)
    if ver != MP1_VERSION:
        raise Refused('MP1 %d.%d.%d, this tool knows only %d.%d.%d' % (ver + MP1_VERSION))
    return find_debugfs(a.debugfs, os.path.basename(dev)), base, ver


def read_taint():
    with open('/proc/sys/kernel/tainted') as f:
        return int(f.read())


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--card', type=int, default=0)
    ap.add_argument('--debugfs', default='/sys/kernel/debug')
    ap.add_argument('--probe', action='store_true', help='read the three registers only')
    ap.add_argument('--author-present', action='store_true')
    ap.add_argument('--msg', type=lambda s: int(s, 0), action='append')
    ap.add_argument('--selftest', action='store_true')
    a = ap.parse_args()
    if a.selftest:
        return selftest()
    if not a.probe and not a.author_present:
        print('refused: sending a message needs --author-present (never unattended); '
              '--probe only reads the registers')
        return 2
    try:
        dbg, base, ver = preflight(a)
    except Refused as e:
        print('refused:', e)
        return 2
    mb = Mailbox(DebugfsRegs(os.path.join(dbg, 'amdgpu_regs')), base)
    print('MP1 %d.%d.%d base 0x%x; amdgpu_regs %s; msg/arg/resp at 0x%x/0x%x/0x%x (pm_pg_lock)'
          % (ver + (base, dbg) + tuple(p & ~PM_PG_LOCK for p in reg_offsets(base))))
    taint0 = read_taint()
    snap = mb.snapshot()
    print('before: ' + ', '.join('%s 0x%08x' % kv for kv in snap.items()))
    if snap['C2PMSG_90'] not in STATUS:
        print('warning: C2PMSG_90 is not a known status: the offsets may not be the mailbox')
    if a.probe:
        print('probe only: nothing written')
        return 0
    fails = 0
    for m in a.msg or (0x37, 0x0F, 0x38):
        try:
            status, value, us = mb.send(m)
        except Refused as e:
            print('refused:', e)
            return 2
        if status is None:
            print('0x%02x %s: NO ANSWER after %d us. Stopped. The driver\'s next message will wait '
                  'on this one; check journalctl -k, reboot if the SMU is reported hung' %
                  (m, MSG[m], us))
            return 1
        name = STATUS.get(status, 'unexpected 0x%x' % status)
        if status != 1:
            print('0x%02x %s: status %s after %d us. Stopped.' % (m, MSG[m], name, us))
            return 1
        print('0x%02x %s: OK in %d us, result %s' % (m, MSG[m], us, describe(m, value)))
    taint1 = read_taint()
    print('kernel taint %d -> %d%s' % (taint0, taint1, '' if taint0 == taint1 else '  CHANGED'))
    return 0


# ---------------------------------------------------------------- selftest (no hardware)

class FakeFirmware:
    """Registers by byte offset; answers a message after `delay` polls of the response register."""

    def __init__(self, base, answers, resp0=1, delay=3):
        self.msg, self.arg, self.resp = reg_offsets(base)
        self.r = {self.msg: 0x16, self.arg: 0, self.resp: resp0}
        self.answers, self.delay, self.log, self.pending = answers, delay, [], None

    def read(self, pos):
        self.log.append(('r', pos))
        if pos == self.resp and self.pending is not None:
            self.pending[0] -= 1
            if self.pending[0] <= 0:
                st, val = self.answers.get(self.pending[1], (0xFE, 0))
                if st is not None:
                    self.r[self.arg], self.r[self.resp] = val, st
                    self.pending = None
        return self.r.get(pos, 0)

    def write(self, pos, v):
        self.log.append(('w', pos, v))
        self.r[pos] = v
        if pos == self.msg:
            self.pending = [self.delay, v]


def selftest():
    fails = 0

    def check(name, got, want):
        nonlocal fails
        ok = got == want
        fails += not ok
        print('%s %s: %r (want %r)' % ('PASS' if ok else 'FAIL', name, got, want))

    base = 0x16000   # an example base only (navi1x MP1 seg 0); the board's comes from discovery
    m, g, r = reg_offsets(base)
    check('offsets = (base + 0x282/0x292/0x29a) x 4 | bit 23',
          (m, g, r), (0x800000 | 0x58A08, 0x800000 | 0x58A48, 0x800000 | 0x58A68))
    check('the low SMN bits match queue 0 of the community (0xA08/0xA48/0xA68)',
          tuple((p & 0xFFF) for p in (m, g, r)), (0xA08, 0xA48, 0xA68))

    fw = FakeFirmware(base, {0x37: (1, 1000)})
    st, val, _ = Mailbox(fw, base).send(0x37)
    check('OK transaction returns status and result', (st, val), (1, 1000))
    writes = [e[1:] for e in fw.log if e[0] == 'w']
    check('write order = the kernel\'s: resp 0, arg 0, msg id', writes, [(r, 0), (g, 0), (m, 0x37)])
    check('the first access is the in-flight read of the response', fw.log[0], ('r', r))

    # control: a mutant that writes the message first is seen by the order check
    fw2 = FakeFirmware(base, {0x37: (1, 1000)})
    fw2.write(m, 0x37); fw2.write(r, 0); fw2.write(g, 0)
    check('control: a wrong order is not the kernel\'s',
          [e[1:] for e in fw2.log if e[0] == 'w'] == [(r, 0), (g, 0), (m, 0x37)], False)

    fw = FakeFirmware(base, {}, resp0=0)
    try:
        Mailbox(fw, base).send(0x37)
        check('in flight (resp 0) is refused', 'sent', 'refused')
    except Refused:
        check('in flight (resp 0) is refused', 'refused', 'refused')
    check('refused before any write', [e for e in fw.log if e[0] == 'w'], [])

    for bad in (0x39, 0x0E, 0x3B):
        fw = FakeFirmware(base, {})
        try:
            Mailbox(fw, base).send(bad)
            check('message 0x%02x (sets state) is refused' % bad, 'sent', 'refused')
        except Refused:
            check('message 0x%02x (sets state) is refused' % bad, 'refused', 'refused')
        check('0x%02x: no register touched' % bad, fw.log, [])

    fw = FakeFirmware(base, {0x37: (None, 0)})
    t = [0.0]

    def clock():
        t[0] += 0.5
        return t[0]
    st, val, us = Mailbox(fw, base, clock=clock).send(0x37)
    check('no answer -> None after the timeout', (st, val), (None, None))
    check('no answer: one message sent only', sum(1 for e in fw.log if e[0] == 'w' and e[1] == m), 1)

    fw = FakeFirmware(base, {0x0F: (0xFE, 0)})
    st, _, _ = Mailbox(fw, base).send(0x0F)
    check('unknown command status is returned', STATUS.get(st), 'CMD_UNKNOWN (EOPNOTSUPP)')

    check('SVI2: code 88 = 1000 mV', vid_to_mv(88), 1000.0)
    check('SVI2: code 0 = 1550 mV', vid_to_mv(0), 1550.0)
    check('lockdown none', parse_lockdown('[none] integrity confidentiality'), 'none')
    check('lockdown integrity', parse_lockdown('none [integrity] confidentiality'), 'integrity')

    with tempfile.TemporaryDirectory() as tmp:
        def proc(pid, comm, cmd):
            d = os.path.join(tmp, 'proc', str(pid))
            os.makedirs(d)
            with open(os.path.join(d, 'comm'), 'w') as f:
                f.write(comm + '\n')
            with open(os.path.join(d, 'cmdline'), 'wb') as f:
                f.write(cmd.encode() + b'\0')
        proc(10, 'bash', '/bin/bash')
        proc(11, 'python3', '/usr/bin/python3\0tools/x.py')
        check('clean /proc: no readers', find_readers(os.path.join(tmp, 'proc')), [])
        proc(12, 'oberon-governor', '/usr/bin/oberon-governor')
        check('control: oberon-governor found', find_readers(os.path.join(tmp, 'proc')),
              ['oberon-governor (pid 12)'])

        dev = os.path.join(tmp, 'dev')
        ip = os.path.join(dev, 'ip_discovery', 'die', '0', 'MP1', '0')
        os.makedirs(ip)
        for k, v in (('base_addr', '0x00016000\n0x0243FC00\n'), ('major', '11'), ('minor', '0'),
                     ('revision', '8')):
            with open(os.path.join(ip, k), 'w') as f:
                f.write(v)
        check('discovery: base 0 and version', mp1_from_discovery(dev), (0x16000, (11, 0, 8)))
        try:
            mp1_from_discovery(os.path.join(tmp, 'nodev'))
            check('control: no discovery is refused', 'ok', 'refused')
        except Refused:
            check('control: no discovery is refused', 'refused', 'refused')

        for name, slot in (('0', 'amdgpu dev=0000:03:00.0 unique=0000:03:00.0'),
                           ('1', 'amdgpu dev=0000:01:00.0 unique=0000:01:00.0'),
                           ('128', 'amdgpu dev=0000:01:00.0 unique=0000:01:00.0')):
            d = os.path.join(tmp, 'dbg', 'dri', name)
            os.makedirs(d)
            with open(os.path.join(d, 'name'), 'w') as f:
                f.write(slot + '\n')
        open(os.path.join(tmp, 'dbg', 'dri', '1', 'amdgpu_regs'), 'w').close()
        open(os.path.join(tmp, 'dbg', 'dri', '0', 'amdgpu_regs'), 'w').close()
        check('debugfs: the entry naming the device with amdgpu_regs',
              os.path.basename(find_debugfs(os.path.join(tmp, 'dbg'), '0000:01:00.0')), '1')
        try:
            find_debugfs(os.path.join(tmp, 'dbg'), '0000:05:00.0')
            check('control: an absent device is refused', 'found', 'refused')
        except Refused:
            check('control: an absent device is refused', 'refused', 'refused')

    print('selftest: %d failure(s)' % fails)
    return 1 if fails else 0


if __name__ == '__main__':
    sys.exit(main())

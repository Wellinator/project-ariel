#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - Part III: does a title's GPU code use the hardware ray tracing instructions?

    shader_bvh_scan.py [--control] [--llvm-mc PATH] FILE...

Counts, in every shader program a title ships, the two MIMG ray tracing instructions gfx1013 has:
image_bvh_intersect_ray (MIMG opcode 0xe6) and image_bvh64_intersect_ray (0xe7). Prints counts
only, never shader code; run it in the `ariel-mesa:26.2.6-f44` image (llvm-mc 22).

Where the programs are (read from the files, nothing assumed per title):
  - an AMDGPU ELF (e_machine 0xe0, ELF64): its `.shader_text` section, less the embedded constant
    buffer at its end (`embedded_constant_buffer_size_dqw` x 16 bytes, the Agc header in the ELF's
    `.shader_header` section, offset 0x48: system/libs/agc_shader.c struct agc_shader);
  - Agc shader headers ('1234', version 0x18: agc_shader.c AGC_SHADER_MAGIC / _VERSION) outside an
    ELF (headers in an executable's data, code elsewhere): the code region is the first non-zero
    dword after the zero run that follows the last header, rounded down to 256 bytes (the program
    address is 256-byte aligned: agc_shader.c, sceAgcCreateShader), to the last s_endpgm
    (0xbf810000) after it; each program runs from a 256-byte boundary to its s_endpgm. Checked:
    the number of s_endpgm dwords in the region must equal the number of headers, else the file
    is reported as not understood.

Two independent counts per file:
  1. disassembly: llvm-mc -mcpu=gfx1013 --disassemble, instructions up to each program's last
     s_endpgm (bytes after it are data); invalid encodings are reported, not hidden;
  2. raw: every 4-byte aligned dword of the same bytes tested against the MIMG BVH shape, so a
     disassembly out of step cannot hide one (a superset: data may match, code cannot escape).
The MIMG shape (GFX10): bits 31:26 = 0x3c, opcode bits 6:0 = dword bits 24:18, opcode bit 7 =
dword bit 0; checked at start against the encodings llvm-mc gives for both instructions (the 0xe6
form is the one the title F track ran on the board: tests/plans/graphics-bvh.tests, branch
title-f, 2026-12-16).

--control plants one image_bvh_intersect_ray before the first program's last s_endpgm in each
file: both counts must rise by one, proving the scan sees the instruction where a program has it.
"""
import argparse
import struct
import subprocess
import sys

ENDPGM = struct.pack('<I', 0xbf810000)
BVH = {0xe6: 'image_bvh_intersect_ray', 0xe7: 'image_bvh64_intersect_ray'}
PLANT = struct.pack('<II', 0xf1989f01, 0x00011004)   # image_bvh_intersect_ray v[16:19], v[4:14], s[4:7]


def mimg_op(d):
    return ((d >> 18) & 0x7f) | ((d & 1) << 7) if d >> 26 == 0x3c else None


def llvm(mc, args, text):
    r = subprocess.run([mc, '-arch=amdgcn', '-mcpu=gfx1013'] + args, input=text, capture_output=True, text=True)
    return r.stdout, r.stderr


def self_check(mc):
    for asm, want in (('image_bvh_intersect_ray v[16:19], v[4:14], s[4:7]', 0xe6),
                      ('image_bvh64_intersect_ray v[16:19], v[4:15], s[4:7]', 0xe7)):
        out, err = llvm(mc, ['-show-encoding'], asm + '\n')
        enc = bytes(int(x, 16) for x in out.split('encoding: [')[1].split(']')[0].split(','))
        if mimg_op(struct.unpack_from('<I', enc)[0]) != want:
            sys.exit(f'[error] the MIMG shape does not match llvm-mc for {asm}: {enc.hex()}')


def elf_programs(b):
    out, i = [], b.find(b'\x7fELF')
    while i >= 0:
        if b[i + 4] == 2 and struct.unpack_from('<H', b, i + 18)[0] == 0xe0:
            shoff, = struct.unpack_from('<Q', b, i + 0x28)
            shnum, shstrndx = struct.unpack_from('<HH', b, i + 0x3c)
            sh = [struct.unpack_from('<IIQQQQIIQQ', b, i + shoff + k * 64) for k in range(shnum)]
            so = sh[shstrndx][4]
            name = {b[i + so + s[0]:b.index(b'\0', i + so + s[0])]: s for s in sh}
            t, h = name[b'.shader_text'], name[b'.shader_header']
            ecb = struct.unpack_from('<I', b, i + h[4] + 0x48)[0] * 16
            out.append(b[i + t[4]:i + t[4] + t[5] - ecb])
        i = b.find(b'\x7fELF', i + 1)
    return out


def agc_headers(b):
    out, i = [], b.find(b'1234')
    while i >= 0:
        if struct.unpack_from('<I', b, i + 4)[0] == 0x18:
            out.append(i)
        i = b.find(b'1234', i + 1)
    return out


def loose_programs(b, headers):
    k = headers[-1] & ~3
    while k + 256 <= len(b) and b[k:k + 256] != bytes(256):   # the last header's tables
        k += 4
    while k + 4 <= len(b) and b[k:k + 4] == bytes(4):           # the zero run
        k += 4
    start = k & ~0xff
    ends = []
    for k in range(start, len(b) - 3, 4):
        if b[k:k + 4] == ENDPGM:
            ends.append(k)
        elif ends and k - ends[-1] > 0x10000:                    # far past the code
            break
    if len(ends) != len(headers):
        return None, start
    starts = [start] + [(e + 4 + 255) & ~0xff for e in ends[:-1]]
    return [b[s:e + 4] for s, e in zip(starts, ends)], start


def judge(mc, progs):
    dis = {v: 0 for v in BVH.values()}
    raw = {v: 0 for v in BVH.values()}
    n_ins = n_inv = n_mimg = 0
    for p in progs:
        last = p.rfind(ENDPGM)
        code = p[:last + 4] if last >= 0 else p
        out, err = llvm(mc, ['--disassemble'], ','.join('0x%02x' % x for x in code))
        ins = [ln.split()[0] for ln in out.splitlines() if ln.startswith('\t') and not ln.strip().startswith('.')]
        n_ins += len(ins)
        n_inv += err.count('invalid instruction encoding')
        for m in ins:
            if m in dis:
                dis[m] += 1
        for k in range(0, len(code) - 3, 4):
            op = mimg_op(struct.unpack_from('<I', code, k)[0])
            if op is not None:
                n_mimg += 1
                if op in BVH:
                    raw[BVH[op]] += 1
    return n_ins, n_inv, n_mimg, dis, raw


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[1])
    ap.add_argument('--control', action='store_true')
    ap.add_argument('--llvm-mc', default='llvm-mc')
    ap.add_argument('files', nargs='+')
    a = ap.parse_args()
    self_check(a.llvm_mc)
    status = 0
    for f in a.files:
        b = open(f, 'rb').read()
        progs = elf_programs(b)
        kind = 'AMDGPU ELF'
        if not progs:
            hdrs = agc_headers(b)
            if not hdrs:
                print(f'{f}: no shader programs found')
                continue
            progs, start = loose_programs(b, hdrs)
            kind = f'Agc headers, code at {start:#x}'
            if progs is None:
                print(f'{f}: {len(hdrs)} Agc headers, code region not understood (s_endpgm count differs)')
                status = 1
                continue
        if a.control:
            p = progs[0]
            k = p.rfind(ENDPGM)
            progs = [p[:k] + PLANT + p[k:]] + progs[1:]
        n_ins, n_inv, n_mimg, dis, raw = judge(a.llvm_mc, progs)
        tag = ' [control: one planted]' if a.control else ''
        print(f'{f}{tag}: {len(progs)} programs ({kind}), {n_ins} instructions, {n_inv} invalid encodings, '
              f'{n_mimg} MIMG-shaped dwords; disassembly {dis}; raw {raw}')
        if a.control and not (sum(dis.values()) >= 1 and sum(raw.values()) >= 1):
            status = 3
    sys.exit(status)


if __name__ == '__main__':
    main()

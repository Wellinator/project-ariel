#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - Part II, step A: static analysis of a PS5 executable the author owns.

    ps5scan.py imports  EBOOT                  modules, libraries, imported symbols per library
    ps5scan.py shaders  FILE [--extract DIR]   the AGC shader headers in FILE and their code
    ps5scan.py names    EBOOT --candidates PATH... [--lib NAME]... [--tsv FILE [--append]]
                                               resolve imported NIDs from candidate names

Prints counts only, never game content. --extract writes each shader's code (and its header block)
to DIR, which must be under the repository's private/ (PROJECT.md, Part II limits).

Formats (sources, evidence level 3 unless marked "observed"):
- The SELF container: Kyty 4733b7e source/emulator/src/Loader/Elf.cpp (load_self, LoadSegment): a
  32-byte header (u16 header size at 12, u16 meta size at 14, u64 file size at 16, u16 segment
  count at 24, u16 flags at 26), 32-byte segment entries (u64 properties, offset, compressed size,
  uncompressed size); an entry with properties bit 0x800 holds the bytes of ELF program header
  (properties >> 20) & 0xfff. Kyty checks the PS4 magic 4f 15 3d 1d; the PS5 file has 54 14 f5 ee
  with the same layout (observed). Only plaintext segments are read (compressed size ==
  uncompressed size, as Kyty requires); anything else is refused.
- The dynamic section: standard DT_STRTAB / DT_SYMTAB / DT_STRSZ, plus the SCE tags of Kyty's
  Elf.h (DT_OS_NEEDED_MODULE_1 0x61000045, DT_OS_IMPORT_LIB_1 0x61000049, DT_OS_SYMTABSZ
  0x6100003f); a module or library value is name offset (bits 31:0) and id (bits 63:48), Kyty
  RuntimeLinker.cpp get_dyn_modules / get_dyn_libs; an imported symbol's name is
  "<NID>#<library id>#<module id>", the ids in Kyty's encode_id_64 alphabet.
- The NID: AnyPS5 6c1efc7 core/libs/nid/src/NidCompute.cpp (ComputeNid): SHA-1 of the symbol name
  followed by the 16-byte suffix 51 8d 64 a6 35 de d8 c1 e6 b0 39 b1 c3 e5 52 30, the first 8
  digest bytes reversed, base64 (alphabet above) of those 64 bits, 11 characters. A name can only
  be checked, not read back: `names` hashes every identifier found in the candidate files.
- The AGC shader header: AnyPS5 6c1efc7 core/libs/SceShaders.hpp (struct Shader) and
  ShaderRegistry.cpp (file_header 0x34333231 "1234", version 0x18). In the file its pointer
  fields hold offsets relative to the field itself (observed: specials at +0x28 holds 0x38, the
  table right after the 0x60-byte struct). The code pointer is 0 in the file (observed); the code
  of a run of contiguous headers follows the run, each shader at the next 256-byte boundary,
  shader_size bytes long: the program, then a footer that starts with "sl00" (observed). A header on
  its own (not in a run) has its blob, program then footer, in the shader_size bytes right before it
  (observed: the footer runs up to the header).
"""
import argparse
import collections
import hashlib
import os
import re
import struct
import subprocess
import sys

SELF_MAGIC = {b'\x54\x14\xf5\xee': 'PS5', b'\x4f\x15\x3d\x1d': 'PS4'}
DT_STRTAB, DT_STRSZ, DT_SYMTAB = 5, 0xa, 6
DT_NEEDED_MODULE_1, DT_IMPORT_LIB_1, DT_SYMTABSZ = 0x61000045, 0x61000049, 0x6100003f
ID_ALPHABET = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+-'
SHADER_SIG = b'1234\x18\x00\x00\x00'
# struct Shader, x86-64 natural alignment (every field falls on its own size): 0x5d bytes used
SHADER_FMT = '<II7QIIIIIHHHBBB'
SHADER_FIELDS = ('file_header version user_data code cx_registers sh_registers specials input_semantics '
                 'output_semantics header_size shader_size ecb_size_dqw target num_input_semantics scratch_dw '
                 'num_output_semantics special_sizes type num_cx num_sh').split()
SHADER_PTR_AT = {'user_data': 0x08, 'code': 0x10, 'cx_registers': 0x18, 'sh_registers': 0x20, 'specials': 0x28}
FOOTER = b'sl00'
S_ENDPGM = struct.pack('<I', 0xbf810000)   # SOPP s_endpgm (LLVM AMDGPU, GFX10)
SH_BASE = 0x2c00                            # SH register space in dwords (Mesa sid.h SI_SH_REG_OFFSET 0xB000 / 4)
SH_NAMES = {0x207: 'COMPUTE_NUM_THREAD_X', 0x208: 'COMPUTE_NUM_THREAD_Y', 0x209: 'COMPUTE_NUM_THREAD_Z',
            0x20c: 'COMPUTE_PGM_LO', 0x20d: 'COMPUTE_PGM_HI', 0x212: 'COMPUTE_PGM_RSRC1',
            0x213: 'COMPUTE_PGM_RSRC2', 0x228: 'COMPUTE_PGM_RSRC3', 0x22a: 'COMPUTE_SHADER_CHKSUM'}  # Mesa gfx10.json


# encode_id() below follows encode_id_64() of Kyty, github.com/InoriRus/Kyty, commit 4733b7e,
# source/emulator/src/Loader/RuntimeLinker.cpp, under this licence:
#
# MIT License
#
# Copyright (c) 2021 InoriRus
#
# Permission is hereby granted, free of charge, to any person obtaining a copy
# of this software and associated documentation files (the "Software"), to deal
# in the Software without restriction, including without limitation the rights
# to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
# copies of the Software, and to permit persons to whom the Software is
# furnished to do so, subject to the following conditions:
#
# The above copyright notice and this permission notice shall be included in all
# copies or substantial portions of the Software.
#
# THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
# IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
# FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
# AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
# LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
# OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
# SOFTWARE.
def encode_id(v):
    """Kyty RuntimeLinker.cpp encode_id_64"""
    if v < 0x40:
        return ID_ALPHABET[v]
    if v < 0x1000:
        return ID_ALPHABET[(v >> 6) & 0x3f] + ID_ALPHABET[v & 0x3f]
    return ID_ALPHABET[(v >> 12) & 0x3f] + ID_ALPHABET[(v >> 6) & 0x3f] + ID_ALPHABET[v & 0x3f]


class Elf:
    """the ELF inside a SELF (or a bare ELF): program headers and the bytes behind them"""

    def __init__(self, data):
        self.data = data
        self.kind = SELF_MAGIC.get(data[:4])
        self.segs = []
        if self.kind:
            n, = struct.unpack_from('<H', data, 24)
            self.segs = [struct.unpack_from('<QQQQ', data, 32 + 32 * k) for k in range(n)]
            self.e = 32 + 32 * n
        else:
            self.e = 0
        if data[self.e:self.e + 4] != b'\x7fELF':
            raise ValueError('no ELF header where the SELF puts it')
        phoff, = struct.unpack_from('<Q', data, self.e + 0x20)
        phnum, = struct.unpack_from('<H', data, self.e + 0x38)
        self.ph = [struct.unpack_from('<IIQQQQQQ', data, self.e + phoff + 56 * k) for k in range(phnum)]

    def seg(self, pid):
        """(file offset in this file, bytes) of program header pid, or None"""
        if not self.kind:
            h = self.ph[pid]
            return h[2], self.data[h[2]:h[2] + h[5]]
        for prop, off, csz, usz in self.segs:
            if prop & 0x800 and (prop >> 20) & 0xfff == pid:
                if csz != usz:
                    raise ValueError(f'segment {pid} is not plaintext (compressed {csz:#x}, size {usz:#x}): refused')
                return off, self.data[off:off + csz]
        return None

    def vbytes(self, va, size):
        for pid, h in enumerate(self.ph):
            if h[0] == 1 and h[3] <= va < h[3] + h[5]:
                s = self.seg(pid)
                if s:
                    return s[1][va - h[3]:va - h[3] + size]
        raise ValueError(f'address {va:#x} is in no loaded segment')

    def dynamic(self):
        dh = [h for h in self.ph if h[0] == 2]
        if not dh:
            raise ValueError('no PT_DYNAMIC')
        raw = self.vbytes(dh[0][3], dh[0][5])
        return [struct.unpack_from('<qQ', raw, 16 * k) for k in range(len(raw) // 16)]


def cmd_imports(a):
    elf = Elf(open(a.file, 'rb').read())
    dyn = elf.dynamic()
    d = {t: v for t, v in dyn}
    strtab = elf.vbytes(d[DT_STRTAB], d[DT_STRSZ])

    def s(o):
        return strtab[o:strtab.index(b'\0', o)].decode()

    mods = {encode_id(v >> 48): s(v & 0xffffffff) for t, v in dyn if t == DT_NEEDED_MODULE_1}
    libs = {encode_id(v >> 48): s(v & 0xffffffff) for t, v in dyn if t == DT_IMPORT_LIB_1}
    symtab = elf.vbytes(d[DT_SYMTAB], d[DT_SYMTABSZ])
    per = collections.Counter()
    unresolved = 0
    for k in range(1, len(symtab) // 24):
        nm, info, _, shndx = struct.unpack_from('<IBBH', symtab, 24 * k)
        parts = s(nm).split('#')
        if shndx != 0 or len(parts) != 3:
            continue
        lib = libs.get(parts[1])
        if lib is None:
            unresolved += 1
        per[lib or '?'] += 1
    print(f'[elf] {elf.kind or "bare"} container, {len(elf.ph)} program headers')
    print(f'[imports] {len(mods)} modules, {len(libs)} libraries, {sum(per.values())} imported symbols '
          f'({unresolved} with an unknown library id)')
    for lib, n in per.most_common():
        print(f'  {n:5d}  {lib}')
    return 0


def shader_headers(data):
    out, i = [], data.find(SHADER_SIG)
    while i >= 0:
        out.append((i, dict(zip(SHADER_FIELDS, struct.unpack_from(SHADER_FMT, data, i)))))
        i = data.find(SHADER_SIG, i + 1)
    return out


def table(data, off, field, count, size):
    rel, = struct.unpack_from('<Q', data, off + SHADER_PTR_AT[field])
    at = off + SHADER_PTR_AT[field] + rel
    return data[at:at + count * size]


def locate_code(data, hdrs):
    """{header offset: code file offset} for runs of contiguous headers whose code follows the run"""
    code = {}
    k = 0
    while k < len(hdrs):
        j = k
        while j + 1 < len(hdrs) and hdrs[j + 1][0] == hdrs[j][0] + hdrs[j][1]['header_size']:
            j += 1
        run = hdrs[k:j + 1]
        p = (run[-1][0] + run[-1][1]['header_size'])
        while p < len(data) and data[p] == 0:
            p += 1
        # the first program starts at the first non-zero byte after the run; the next ones at
        # 256-byte steps from it (aligned in the loaded image, not in the file: observed)
        anchor, q = p, 0
        placed = {}
        for off, h in run:
            p = anchor + q
            blob = data[p:p + h['shader_size']]
            m = blob.find(FOOTER)
            if m <= 0 or blob.rfind(S_ENDPGM, 0, m) < 0:
                placed = None
                break
            placed[off] = (p, m)
            q = (q + h['shader_size'] + 0xff) & ~0xff
        if placed:
            code.update(placed)
        k = j + 1
    # a header on its own: its blob (program, then the sl00 footer) ends where the header starts
    # (observed: shader_size bytes before the header, the footer running up to it)
    for off, h in hdrs:
        if off in code or off < h['shader_size']:
            continue
        p = off - h['shader_size']
        blob = data[p:off]
        m = blob.find(FOOTER)
        if m > 0 and blob.rfind(S_ENDPGM, 0, m) >= 0 and blob[:4] != b'\0\0\0\0':
            code[off] = (p, m)
    return code


def disasm_rate(blobs, mcpu='gfx1013'):
    """each program wrapped in an object file (llvm-mc .incbin) and disassembled by llvm-objdump,
    which prints a word it cannot decode as `.long`. Returns (words, invalid words, invalid words
    after the program's last s_endpgm: data, not code)."""
    import tempfile
    total = bad = data = 0
    with tempfile.TemporaryDirectory() as t:
        for blob in blobs:
            open(os.path.join(t, 'p.bin'), 'wb').write(blob)
            open(os.path.join(t, 'p.s'), 'w').write('.text\n.incbin "p.bin"\n')
            subprocess.run(['llvm-mc', '-triple=amdgcn--amdpal', f'-mcpu={mcpu}', '-filetype=obj', 'p.s', '-o', 'p.o'],
                           cwd=t, check=True)
            out = subprocess.run(['llvm-objdump', '-d', f'--mcpu={mcpu}', '--no-show-raw-insn', 'p.o'], cwd=t,
                                 capture_output=True, text=True, check=True).stdout.splitlines()
            end = max([k for k, l in enumerate(out) if 's_endpgm' in l] or [len(out)])
            for k, l in enumerate(out):
                if l.strip().startswith('.long'):
                    bad += 1
                    data += k > end
            total += len(blob) // 4
    return total, bad, data


def cmd_shaders(a):
    data = open(a.file, 'rb').read()
    try:
        elf = Elf(data)
        segs = [elf.seg(i) for i in range(len(elf.ph))]
        print(f'[elf] {elf.kind or "bare"} container')
    except ValueError:
        segs = None
    hdrs = shader_headers(data)
    print(f'[shaders] {len(hdrs)} AGC shader headers ("1234", version 0x18)')
    by_type = collections.Counter(h['type'] for _, h in hdrs)
    print('  by type: ' + ', '.join(f'{t}: {n}' for t, n in sorted(by_type.items())))
    code = locate_code(data, hdrs)
    print(f'[code] {len(code)} of {len(hdrs)} headers matched to their code (runs, then headers on their own); '
          f'{len(hdrs) - len(code)} not located')
    sh = collections.Counter()
    for off, h in hdrs:
        if off in code:
            for k in range(h['num_sh']):
                r, _ = struct.unpack_from('<II', table(data, off, 'sh_registers', h['num_sh'], 8), 8 * k)
                sh[SH_NAMES.get(r, f'SH {(SH_BASE + r) * 4:#x}')] += 1
    print('  SH registers in the matched headers: ' + ', '.join(f'{n} x{c}' for n, c in sorted(sh.items())))
    sizes = sorted(m for p, m in code.values())
    if sizes:
        print(f'  program bytes (before the footer): min {sizes[0]}, p50 {sizes[len(sizes) // 2]}, max {sizes[-1]}, '
              f'total {sum(sizes)}')
    if a.disasm and code:
        total, bad, after = disasm_rate([data[p:p + m] for p, m in code.values()])
        print(f'[decode] gfx1013 (llvm-objdump): {total} words, {bad} not decoded '
              f'({100 * (1 - bad / total if total else 0):.3f} % decode): {after} after the last s_endpgm '
              f'(data), {bad - after} inside the code')
    if a.extract:
        root = os.path.realpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'private'))
        dst = os.path.realpath(a.extract)
        if os.path.commonpath([root, dst]) != root:
            print(f'[error] --extract must be under {root}')
            return 1
        os.makedirs(dst, exist_ok=True)
        for k, (off, h) in enumerate(hdrs):
            if off not in code:
                continue
            p, m = code[off]
            base = os.path.join(dst, f'{k:04d}-t{h["type"]}')
            open(base + '.hdr', 'wb').write(data[off:off + h['header_size']])
            open(base + '.code', 'wb').write(data[p:p + m])
        print(f'[extract] {len(code)} shaders written under private/')
    return 0


NID_SUFFIX = bytes.fromhex('518d64a635ded8c1e6b039b1c3e55230')


def nid(name):
    """AnyPS5 6c1efc7 NidCompute.cpp ComputeNid"""
    v = int.from_bytes(hashlib.sha1(name.encode() + NID_SUFFIX).digest()[:8], 'little')
    return ''.join(ID_ALPHABET[(v >> (58 - 6 * k)) & 0x3f] for k in range(10)) + ID_ALPHABET[(v << 2) & 0x3f]


def imported(file):
    """[(nid, library name)] of the imported symbols"""
    elf = Elf(open(file, 'rb').read())
    dyn = elf.dynamic()
    d = {t: v for t, v in dyn}
    strtab = elf.vbytes(d[DT_STRTAB], d[DT_STRSZ])

    def s(o):
        return strtab[o:strtab.index(b'\0', o)].decode()

    libs = {encode_id(v >> 48): s(v & 0xffffffff) for t, v in dyn if t == DT_IMPORT_LIB_1}
    symtab = elf.vbytes(d[DT_SYMTAB], d[DT_SYMTABSZ])
    out = []
    for k in range(1, len(symtab) // 24):
        nm, info, _, shndx = struct.unpack_from('<IBBH', symtab, 24 * k)
        parts = s(nm).split('#')
        if shndx == 0 and len(parts) == 3:
            out.append((parts[0], libs.get(parts[1], '?')))
    return out


def cmd_names(a):
    ident = re.compile(rb'[A-Za-z_][A-Za-z0-9_]{2,}')
    names, nfiles = set(), 0
    for root in a.candidates:
        walk = [(root, [], [''])] if os.path.isfile(root) else os.walk(root)
        for d, _, fs in walk:
            for f in fs:
                path = os.path.join(d, f) if f else d
                try:
                    names.update(ident.findall(open(path, 'rb').read()))
                    nfiles += 1
                except OSError:
                    pass
    table_ = {}
    for n in names:
        table_.setdefault(nid(n.decode()), n.decode())
    imp = imported(a.file)
    per = collections.defaultdict(lambda: [0, 0])
    found = collections.defaultdict(list)
    for x, lib in imp:
        per[lib][0] += 1
        if x in table_:
            per[lib][1] += 1
            found[lib].append(table_[x])
    print(f'[names] {len(names)} candidate identifiers from {nfiles} files; {len(imp)} imported symbols, '
          f'{sum(v[1] for v in per.values())} resolved')
    for lib, (n, r) in sorted(per.items(), key=lambda kv: -kv[1][0]):
        if not a.lib or lib in a.lib:
            print(f'  {r:5d} of {n:5d}  {lib}')
    if a.tsv:
        rows = sorted({(lib, x, table_[x]) for x, lib in imp if x in table_})
        mode = 'a' if a.append else 'w'
        with open(a.tsv, mode, encoding='utf-8', newline='\n') as f:
            for lib, x, n in rows:
                f.write(f'{x}\t{lib}\t{n}\n')
        print(f'[tsv] {len(rows)} (NID, library, name) rows {"appended to" if a.append else "written to"} {a.tsv}')
    for lib in a.lib or []:
        print(f'[{lib}] resolved:')
        for n in sorted(found[lib]):
            print(f'  {n}')
    return 0


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    sp = ap.add_subparsers(dest='cmd', required=True)
    p = sp.add_parser('imports')
    p.add_argument('file')
    p = sp.add_parser('shaders')
    p.add_argument('file')
    p.add_argument('--disasm', action='store_true', help='decode every program with llvm-mc (gfx1013)')
    p.add_argument('--extract', metavar='DIR')
    p = sp.add_parser('names')
    p.add_argument('file')
    p.add_argument('--candidates', nargs='+', required=True, metavar='PATH',
                   help='files or directories; every identifier in them is a candidate name')
    p.add_argument('--lib', action='append', help='only this library; also list its resolved names')
    p.add_argument('--tsv', metavar='FILE', help='write NID<TAB>library<TAB>name for every resolved import')
    p.add_argument('--append', action='store_true', help='append to --tsv instead of replacing it')
    a = ap.parse_args()
    return {'imports': cmd_imports, 'shaders': cmd_shaders, 'names': cmd_names}[a.cmd](a)


if __name__ == '__main__':
    sys.exit(main())

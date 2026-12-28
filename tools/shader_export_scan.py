#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - Part III: can a title's pixel shader end a wave without its last export?

    shader_export_scan.py [--part I/N] [--detail] [--save DIR] FILE...
    shader_export_scan.py --control

On the BC-250 a pixel shader wave that reaches s_endpgm with no export, while its state asks for one,
freezes the board (docs/BOARD-FACTS/hardware-ngg-cp-shaders.md, 2026-11-15). This reads every AGC
shader in the files, walks the control flow of each program and asks: does every path from the entry
to an s_endpgm pass an export with DONE? Run it in `ariel-dev:f44` (llvm-mc, llvm-objdump 22);
--part I/N (from 1) takes one program in N, to run parts side by side. Prints no shader code
except, with --detail, the branches of a flagged path (then the output belongs in private/).

The stage is the header's `type` byte (0x5a; system/libs/agc_shader.c: 0 compute, 1 pixel, 2 geometry,
3 hull, 4 / 5 their front halves, 6 / 7 their back halves, 8 fetch), never a guess from the code.
The code of a header is `.shader_text` of the AMDGPU ELF the header sits in, else the program whose
footer carries the header's checksum: the blob ends with "barefoot", a checksum, and 36 more bytes, and
the header writes the same checksum as the second value of its SPI_SHADER_PGM_CHKSUM_* /
COMPUTE_SHADER_CHKSUM pair; the program starts shader_size bytes before the blob's end (observed; the
scan checks it on every AMDGPU ELF in the files, where the answer is known). A header with no such
program, or with two that differ, is counted, not hidden.

The rule, and what it rests on:
  - an EXP instruction (bits 31:26 = 0x3e) has DONE at bit 11 and VM at bit 12, target at bits 9:4,
    9 = null (LLVM 22 SIInstrFormats / EXPInstructions.td, class EXPe; checked at start against llvm-mc);
  - `exp null ... done vm` counts: it is what LLVM (SILateBranchLowering.cpp generateEndPgm) and ACO
    (aco_lower_to_hw_instr.cpp, the discard early-exit block) make when no lane is left, and it is
    exact on the board;
  - an export with DONE and no component enabled (`exp mrt4 off, off, off, off done compr vm`) counts the
    same: the console's compiler makes that one, not `exp null`, on its no-lane paths (note
    `empty-done`). Measured on the board on 2026-12-26 (tests/plans/graphics-nolane.tests);
  - EXEC does not matter: an export with EXEC 0 is still sent (that same null export runs with
    EXEC 0). What matters is only whether the path executes it. So both sides of every conditional
    branch are taken as possible, s_cbranch_execz included, and nothing is assumed about values: a
    path that cannot happen is flagged too, for a person to read;
  - no message stands for the export: s_sendmsg has none for a pixel shader's end below GFX11 but
    the ordered-pixel one, which releases an interlock, not export memory;
  - with SPI_SHADER_COL_FORMAT and SPI_SHADER_Z_FORMAT both 0 the hardware skips export instructions
    and a program may have none (Mesa radv_pipeline_graphics.c, radv_needs_null_export_workaround):
    such a program without the export is `no-memory`, not flagged. The formats are the header's own
    context registers: the title can still write others.
Results of a pixel shader:
  clean      every path passes a DONE export, and it is the path's last export
  flagged    a path reaches s_endpgm with no DONE export
  order      no such path, but one exports again after DONE, or no export of the path has VM: not
             known to hang, not what a compiler makes; read it
  no-memory  as flagged, with both formats 0
  unknown    a path meets s_setpc / s_swappc / s_call / s_rfe / s_trap / s_sethalt, an encoding llvm
             does not know, a branch into the middle of an instruction, or the end of the bytes
An MIMG word with opcode 0xa0 is unknown to llvm; the board runs it as image_sample 0x20
(BOARD-FACTS, 2026-12-11), so its opcode bit 7 is cleared before the disassembly, where llvm refused
the word on a path, and only there. In the same way a v_mov_b32 in SDWA form with ABS or NEG on its
source, which llvm refuses (it knows no float modifier on that move), has those two bits cleared: the
form is two dwords whatever the bits say (src0 = 0xf9), so the instruction's length is not a guess.

The other stages are walked too, for `unknown`, and every program is listed for what BOARD-FACTS
ties to a hang: FLAT instructions (the apertures), DB_SHADER_CONTROL with RE_Z (Z_ORDER 2), BVH and
MIMG 0xa0 (both measured safe), a geometry program with a path without its DONE position or
primitive export.

--control: hand-made programs with known answers go through the same walk; exit 1 on any difference.
"""
import argparse
import collections
import hashlib
import os
import re
import struct
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), 'ps5scan'))
import ps5scan  # noqa: E402

STAGE = ['compute', 'pixel', 'geometry', 'hull', 'geometry-front', 'hull-front', 'geometry-back', 'hull-back', 'fetch']
COMPUTE, PIXEL, GEOMETRY = 0, 1, 2
# context registers, dword offsets from 0x28000 (Mesa src/amd/registers/gfx10.json)
Z_FORMAT, COL_FORMAT, DB_SHADER_CONTROL = 0x1c4, 0x1c5, 0x203
# SOPP conditional branches (LLVM SOPInstructions.td, GFX10)
COND = ('s_cbranch_scc0', 's_cbranch_scc1', 's_cbranch_vccz', 's_cbranch_vccnz', 's_cbranch_execz', 's_cbranch_execnz',
        's_cbranch_cdbgsys', 's_cbranch_cdbguser', 's_cbranch_cdbgsys_or_user', 's_cbranch_cdbgsys_and_user',
        's_subvector_loop_begin', 's_subvector_loop_end')
ENDS = ('s_endpgm', 's_endpgm_saved', 's_endpgm_ordered_ps_done')
STOPS = ('s_setpc_b64', 's_swappc_b64', 's_call_b64', 's_rfe_b64', 's_trap', 's_sethalt', 's_code_end')
NONE, OPEN, DONE, AFTER = 'none', 'export without done', 'done', 'export after done'
LINE = re.compile(r'^\t(\S+)(.*?)// ([0-9A-F]+):')


def run(args, cwd):
    return subprocess.run(args, cwd=cwd, capture_output=True, text=True, check=True).stdout


def disassemble(codes):
    """[{byte offset: (mnemonic, operands)}] of the programs, all in one object file"""
    with tempfile.TemporaryDirectory() as t:
        with open(os.path.join(t, 'p.bin'), 'wb') as f:
            at = []
            for c in codes:
                at.append(f.tell())
                f.write(c)
        open(os.path.join(t, 'p.s'), 'w').write('.text\n' + ''.join(
            f'p{k}:\n.incbin "p.bin",{a},{len(c)}\n' for k, (a, c) in enumerate(zip(at, codes))))
        run(['llvm-mc', '-triple=amdgcn--amdpal', '-mcpu=gfx1013', '-filetype=obj', 'p.s', '-o', 'p.o'], t)
        text = run(['llvm-objdump', '-d', '--mcpu=gfx1013', 'p.o'], t)
    out, k = [{} for _ in codes], -1
    for ln in text.splitlines():
        m = LINE.match(ln)
        if m:
            out[k][int(m[3], 16) - at[k]] = (m[1], m[2].strip())
        elif re.match(r'^[0-9a-f]+ <p\d+>:', ln):
            k = int(ln[ln.index('<p') + 2:ln.index('>')])
    return out


def word(code, at):
    return struct.unpack_from('<I', code, at)[0]


def target(code, at):
    return at + 4 + 4 * struct.unpack_from('<h', code, at)[0]


def exp_step(state, w):
    """state: (exports so far, one of them had VM)"""
    what, vm = state
    return AFTER if what in (DONE, AFTER) else DONE if w >> 11 & 1 else OPEN, vm or bool(w >> 12 & 1)


def llvm_gap(code, at):
    """(byte, mask to keep, name) that turns a word llvm refuses into the one it knows, or None"""
    w = word(code, at)
    if w & 0xfdfc0001 == 0xf0800001:                              # MIMG, opcode 0xa0
        return at, 0xfe, 'mimg-a0'
    if w & 0xfe01ffff == 0x7e0002f9 and at + 8 <= len(code) and code[at + 6] & 0x30:   # VOP1 v_mov_b32, SDWA
        return at + 6, 0xcf, 'mov-sdwa-modifier'
    return None


def walk(code, ins, step=exp_step, start=(NONE, False)):
    """(ends, unknowns, reached, parent): ends = {(offset, state)}, unknowns = {(offset, why)}"""
    order = sorted(ins)
    after = dict(zip(order, order[1:] + [len(code)]))
    todo, parent = [(0, start)], {(0, start): None}
    ends, unknown = [], []
    while todo:
        node = todo.pop()
        at, state = node
        if at not in ins:
            unknown.append((node, 'end of the bytes' if at >= len(code) or at < 0 else 'not an instruction start'))
            continue
        mn, _ = ins[at]
        if mn in ENDS:
            ends.append(node)
            continue
        if mn == '.long' or mn in STOPS:
            unknown.append((node, 'encoding' if mn == '.long' else mn))
            continue
        if mn == 's_branch':
            nxt = [target(code, at)]
        elif mn in COND:
            nxt = [after[at], target(code, at)]
        elif mn.startswith(('s_cbranch', 's_subvector')):
            unknown.append((node, mn))
            continue
        else:
            nxt = [after[at]]
        if word(code, at) >> 26 == 0x3e:
            state = step(state, word(code, at))
        for n in nxt:
            if (n, state) not in parent:
                parent[(n, state)] = node
                todo.append((n, state))
    return ends, unknown, {a for a, _ in parent}, parent


def branches(code, ins, parent, node):
    """the conditional branches of one path to node, in order"""
    path = []
    while node:
        path.append(node[0])
        node = parent[node]
    path.reverse()
    return [f'{a:#x} {ins[a][0]} {"taken" if b == target(code, a) else "not taken"}'
            for a, b in zip(path, path[1:]) if ins[a][0] in COND] + [f'end {path[-1]:#x}']


def analyse(progs):
    """progs: [(code, type, cx)] -> [(code as walked, ins, result dict)]"""
    codes = [c for c, _, _ in progs]
    patched = [set() for _ in codes]
    ins = disassemble(codes)
    pending = range(len(codes))
    for _ in range(256):                         # the encodings llvm refuses, where a path meets them
        again = []
        for k in pending:
            fix = {llvm_gap(codes[k], n[0]) for n, why in walk(codes[k], ins[k])[1] if why == 'encoding'} - {None}
            if fix:
                b = bytearray(codes[k])
                for a, keep, name in fix:
                    b[a] &= keep
                    patched[k].add(name)
                codes[k] = bytes(b)
                again.append(k)
        if not again:
            break
        for k, d in zip(again, disassemble([codes[k] for k in again])):
            ins[k] = d
        pending = again
    return [judge(codes[k], t, cx, ins[k], patched[k]) for k, (_, t, cx) in enumerate(progs)]


def judge(code, stage, cx, ins, patched):
    ends, unknown, reached, parent = walk(code, ins)
    mns = collections.Counter(ins[a][0] for a in reached if a in ins)
    r = {'notes': sorted(patched), 'path': [], 'why': sorted({w for _, w in unknown}), 'ends': len({a for a, _ in ends}),
         'exp': collections.Counter(), 'execz': mns['s_cbranch_execz'] + mns['s_cbranch_execnz'],
         'cond': sum(mns[c] for c in COND)}
    for a in reached:
        if a in ins and word(code, a) >> 26 == 0x3e:
            w = word(code, a)
            tgt = w >> 4 & 0x3f
            r['exp'][tgt] += 1
            if stage == PIXEL and w >> 11 & 1:
                if tgt != 9 and w & 15 == 0:
                    r['notes'].append('empty-done')
                if tgt < 8 and COL_FORMAT in cx and cx[COL_FORMAT] >> 4 * tgt & 15 == 0 or \
                        tgt == 8 and cx.get(Z_FORMAT, 1) == 0:
                    r['notes'].append('done to a target whose format is 0')
    r['notes'] = sorted(set(r['notes']))
    for name, hit in (('flat', any(m.startswith(('flat_', 'scratch_')) for m in mns)),
                      ('bvh', any(m.startswith('image_bvh') for m in mns)),
                      ('re-z', stage == PIXEL and cx.get(DB_SHADER_CONTROL, 0) >> 4 & 3 == 2)):
        if hit:
            r['notes'].append(name)
    bad = [n for n in ends if n[1][0] in (NONE, OPEN)]
    odd = [n for n in ends if n[1][0] == AFTER or not n[1][1]]
    if stage == PIXEL:
        off = COL_FORMAT in cx and cx[COL_FORMAT] == 0 and cx.get(Z_FORMAT) == 0
        r['result'] = ('no-memory' if off else 'flagged') if bad else 'unknown' if unknown or not ends else \
            'order' if odd else 'clean'
        n = (bad or [u for u, _ in unknown] or odd or [None])[0]
        if n and r['result'] != 'clean':
            r['path'] = [n[1][0] + (', vm' if n[1][1] else ', no vm')] + branches(code, ins, parent, n)
    else:
        r['result'] = 'unknown' if unknown or not ends else 'walked'
        if stage == GEOMETRY:
            # position targets 12-15, primitive 20 (Mesa V_008DFC_SQ_EXP_POS / _PRIM)
            for name, lo, hi in (('position', 12, 15), ('primitive', 20, 20)):
                e = walk(code, ins, lambda s, w: DONE if s == DONE or (lo <= w >> 4 & 63 <= hi and w >> 11 & 1) else s, NONE)[0]
                if any(s == NONE for _, s in e):
                    r['notes'].append(f'path without a DONE {name} export')
    return r


def gpu_elfs(b):
    """[(start, end, text offset, text size, header offset)] of the AMDGPU ELFs"""
    out, i = [], b.find(b'\x7fELF\x02')
    while i >= 0:
        if struct.unpack_from('<H', b, i + 18)[0] == 0xe0:
            shoff, = struct.unpack_from('<Q', b, i + 0x28)
            shnum, shx = struct.unpack_from('<HH', b, i + 0x3c)
            sh = [struct.unpack_from('<IIQQQQIIQQ', b, i + shoff + k * 64) for k in range(shnum)]
            so = i + sh[shx][4]
            name = {b[so + s[0]:b.index(b'\0', so + s[0])]: s for s in sh}
            t, h = name.get(b'.shader_text'), name.get(b'.shader_header')
            if t and h:
                out.append((i, i + shoff + shnum * 64, i + t[4], t[5], i + h[4]))
        i = b.find(b'\x7fELF\x02', i + 1)
    return out


TAIL = b'barefoot'


def checksum(b, off, h):
    """the second value of the SH register the header writes twice, or None"""
    t = ps5scan.table(b, off, 'sh_registers', h['num_sh'], 8)
    first = set()
    for r, v in struct.iter_unpack('<II', t[:len(t) & ~7]):
        if r in first:
            return v
        first.add(r)
    return None


def tails(b):
    """{checksum: [end of the blob]}"""
    out, i = collections.defaultdict(list), b.find(TAIL)
    while i >= 0 and i + 48 <= len(b):
        out[word(b, i + 8)].append(i + 48)
        i = b.find(TAIL, i + 1)
    return out


def program(b, start, size):
    """the blob without its footer"""
    m = b.rfind(ps5scan.FOOTER, start, start + size)
    return b[start:start + (m - start & ~3)] if m > start else None


def programs(b):
    """[(header offset, type, code, cx registers)], headers without code, [ELF headers, checksum right, checksum wrong]"""
    elfs = {e[4]: e for e in gpu_elfs(b)}
    ends = tails(b)
    out, lost, agree = [], collections.Counter(), [0, 0, 0]
    for off, h in ps5scan.shader_headers(b):
        if h['type'] >= len(STAGE):
            lost[f'type {h["type"]}'] += 1
            continue
        size = h['shader_size']
        starts = [e - size for e in ends.get(checksum(b, off, h), ()) if e >= size]
        if off in elfs:
            start = elfs[off][2]
            agree[0] += 1
            agree[1] += start in starts
            agree[2] += bool(starts) and start not in starts
            code = program(b, start, elfs[off][3])
        else:
            blobs = {program(b, x, size) for x in starts} - {None}
            code = blobs.pop() if len(blobs) == 1 else None
        if code is None:
            lost[STAGE[h['type']]] += 1
            continue
        t = ps5scan.table(b, off, 'cx_registers', h['num_cx'], 8) if h['num_cx'] else b''
        out.append((off, h['type'], code, dict(struct.iter_unpack('<II', t[:len(t) & ~7]))))
    return out, lost, agree


CONTROLS = [   # (name, assembly, expected result, context registers other than the usual)
    ('a kill that branches over the only export (the board froze on this)', 's_cbranch_execz E\nexp mrt0 v0, v1, v2, v3 done vm\nE: s_endpgm', 'flagged', {}),
    ('the same with a null export on that path', 's_cbranch_execz E\nexp mrt0 v0, v1, v2, v3 done vm\ns_endpgm\nE: exp null off, off, off, off done vm\ns_endpgm', 'clean', {}),
    ('straight code, one export', 'exp mrt0 v0, v1, v2, v3 done vm\ns_endpgm', 'clean', {}),
    ('no export at all', 's_nop 0\ns_endpgm', 'flagged', {}),
    ('an export without done', 'exp mrt0 v0, v1, v2, v3 vm\ns_endpgm', 'flagged', {}),
    ('two targets, done on the last', 'exp mrt0 v0, v1, v2, v3 vm\nexp mrt1 v0, v1, v2, v3 done vm\ns_endpgm', 'clean', {}),
    ('a loop around the kill, the skip behind it', 'L: s_cbranch_scc1 E\ns_cbranch_vccnz L\nexp mrt0 v0, v1, v2, v3 done vm\nE: s_endpgm', 'flagged', {}),
    ('a skip, both formats 0', 's_cbranch_execz E\nexp mrt0 v0, v1, v2, v3 done vm\nE: s_endpgm', 'no-memory', {COL_FORMAT: 0}),
    ('a jump to a register', 's_setpc_b64 s[0:1]\nexp mrt0 v0, v1, v2, v3 done vm\ns_endpgm', 'unknown', {}),
    ('an unknown encoding', '.long 0xf7ffffff\nexp mrt0 v0, v1, v2, v3 done vm\ns_endpgm', 'unknown', {}),
    ('MIMG 0xa0, then the export', '.long 0xf0800f09, 0x00820000\nexp mrt0 v0, v1, v2, v3 done vm\ns_endpgm', 'clean', {}),
    ('v_mov_b32 SDWA with ABS, then no export', '.long 0x7e0a02f9, 0x00260606\ns_endpgm', 'flagged', {}),
    ('v_mov_b32 SDWA with ABS, then the export', '.long 0x7e0a02f9, 0x00260606\nexp mrt0 v0, v1, v2, v3 done vm\ns_endpgm', 'clean', {}),
    ('two targets, VM on the first only', 'exp mrt1 v0, v1, v2, v3 vm\nexp mrt0 v0, v1, v2, v3 done\ns_endpgm', 'clean', {}),
    ('no VM at all', 'exp mrt0 v0, v1, v2, v3 done\ns_endpgm', 'order', {}),
    ('MIMG 0xa0, then no export', '.long 0xf0800f09, 0x00820000\ns_endpgm', 'flagged', {}),
    ('an export after done', 'exp mrt0 v0, v1, v2, v3 done vm\nexp mrt1 v0, v1, v2, v3 done vm\ns_endpgm', 'order', {}),
]


def assemble(text):
    with tempfile.TemporaryDirectory() as t:
        open(os.path.join(t, 'a.s'), 'w').write('.text\n' + text + '\n')
        run(['llvm-mc', '-triple=amdgcn--amdpal', '-mcpu=gfx1013', '-filetype=obj', 'a.s', '-o', 'a.o'], t)
        run(['llvm-objcopy', '-O', 'binary', '-j', '.text', 'a.o', 'a.bin'], t)
        return open(os.path.join(t, 'a.bin'), 'rb').read()


def control():
    bad = 0
    progs = [(assemble(a), PIXEL, {COL_FORMAT: 4, Z_FORMAT: 0, **cx}) for _, a, _, cx in CONTROLS]
    for (name, _, want, _), r in zip(CONTROLS, analyse(progs)):
        ok = r['result'] == want
        bad += not ok
        print(f'[{"ok" if ok else "FAIL"}] {name}: {r["result"]}' + ('' if ok else f', expected {want}'))
    print(f'[control] {len(CONTROLS) - bad} of {len(CONTROLS)} as expected')
    return bad


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[1])
    ap.add_argument('--control', action='store_true')
    ap.add_argument('--part', default='1/1')
    ap.add_argument('--detail', action='store_true')
    ap.add_argument('--save', help='write each pixel program that is not clean here (under private/ only)')
    ap.add_argument('files', nargs='*')
    a = ap.parse_args()
    if struct.unpack('<I', assemble('exp null off, off, off, off done vm')[:4])[0] != 0xf8001890:
        sys.exit('[error] the EXP encoding does not match llvm-mc')
    if a.control:
        sys.exit(1 if control() else 0)
    if a.save and 'private' not in os.path.abspath(a.save).replace('\\', '/').split('/'):
        sys.exit('[error] --save must be under private/')
    part, parts = (int(x) for x in a.part.split('/'))
    seen, nhdr = {}, collections.Counter()
    lost, agree = collections.Counter(), [0, 0, 0]
    for f in a.files:
        with open(f, 'rb') as fh:
            found, missing, same = programs(fh.read())
        lost += missing
        agree = [x + y for x, y in zip(agree, same)]
        for off, t, code, cx in found:
            nhdr[STAGE[t]] += 1
            seen.setdefault((t, code, tuple(sorted(cx.items()))), []).append((os.path.basename(f), off))
    keys = sorted(seen, key=lambda k: hashlib.sha1(k[1]).digest())[part - 1::parts]
    count, notes = collections.Counter(), collections.Counter()
    exits, headers = collections.Counter(), collections.Counter()
    results = []
    for k in range(0, len(keys), 256):
        results += analyse([(c, t, dict(cx)) for t, c, cx in keys[k:k + 256]])
    for key, r in zip(keys, results):
        t, code, cx = key
        st, cxd = STAGE[t], dict(cx)
        count[st, r['result']] += 1
        headers[st, r['result']] += len(seen[key])
        for n in r['notes']:
            notes[st, n] += 1
        if t == PIXEL:
            exits['several s_endpgm' if r['ends'] > 1 else 'one s_endpgm'] += 1
            exits['with a null export' if r['exp'][9] else 'without a null export'] += 1
            exits['with a branch on EXEC'] += r['execz'] > 0
            exits['with any conditional branch'] += r['cond'] > 0
            exits['KILL_ENABLE set'] += cxd.get(DB_SHADER_CONTROL, 0) >> 6 & 1
            exits['both formats 0'] += cxd.get(COL_FORMAT) == 0 and cxd.get(Z_FORMAT) == 0
        if r['result'] not in ('clean', 'walked') or (a.detail and r['notes']):
            h = hashlib.sha1(code).hexdigest()[:12]
            f, off = seen[key][0]
            print(f'  {r["result"]} {st} {h} ({len(seen[key])} headers, first {f}+{off:#x}, {len(code)} bytes) COL_FORMAT '
                  f'{cxd.get(COL_FORMAT, 0):#x} Z_FORMAT {cxd.get(Z_FORMAT, 0):#x} DB_SHADER_CONTROL '
                  f'{cxd.get(DB_SHADER_CONTROL, 0):#x} {r["why"] or ""} {r["notes"] or ""}')
            if a.detail and r['path']:
                print('     path, export state ' + '; '.join(r['path']))
            if a.save and r['result'] not in ('clean', 'walked'):
                os.makedirs(a.save, exist_ok=True)
                open(os.path.join(a.save, f'{h}-t{t}.code'), 'wb').write(code)
    print(f'[headers] with code: {dict(nhdr)}; code not found: {dict(lost)}; checksum rule '
          f'on {agree[0]} headers in ELFs: {agree[1]} right, {agree[2]} wrong, the rest no answer')
    print(f'[part {part}/{parts}] {len(keys)} unique programs (code, stage and context registers)')
    for (st, res), n in sorted(count.items()):
        print(f'[result] {st} {res}: {n} programs, {headers[st, res]} headers')
    for (st, note), n in sorted(notes.items()):
        print(f'[note] {st} {note}: {n} programs')
    if exits:
        print('[pixel] ' + ', '.join(f'{k}: {v}' for k, v in sorted(exits.items())))
    sys.exit(1 if any(res in ('flagged', 'unknown') for (st, res) in count if st == 'pixel') else 0)


if __name__ == '__main__':
    main()

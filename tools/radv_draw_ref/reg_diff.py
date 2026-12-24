#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - register state difference between two RADV draw references.

    reg_diff.py PREFIX_A PREFIX_B [--gfx10-json PATH] [--draw N] [--draw-b M]

Each PREFIX names a pair PREFIX_preamble.hex + PREFIX_main.hex (ib_extract.py's output). Both
IBs are walked as type-3 packets and every SET_CONTEXT_REG / SET_SH_REG / SET_UCONFIG_REG(_INDEX)
write is replayed in order, up to the N-th DRAW_INDEX_AUTO / DRAW_INDEX_2 of the main IB (default
the first). The registers whose last written value differs at that point are printed, decoded
field by field with gfx10.json (only the fields that differ). Then the sequence of the other
packets (opcodes) is compared, so an extra flush, event or draw shows up too.

Packets and register spaces (linux drivers/gpu/drm/amd/amdgpu/nvd.h; mesa ac_cmdbuf.h
__ac_cmdbuf_set_reg_seq(): the offset dword is (reg - base) >> 2 | index << 28):
  SET_CONTEXT_REG 0x69 base 0x28000, SET_SH_REG 0x76 base 0xB000, SET_SH_REG_INDEX 0x9B,
  SET_UCONFIG_REG 0x79 / SET_UCONFIG_REG_INDEX 0x7A base 0x30000; DRAW_INDEX_AUTO 0x2D,
  DRAW_INDEX_2 0x27.
A register never written by either IB is not reported (both keep the kernel's clear state).
Exit 0 always (it reports; the decision is the caller's).
"""
import json
import sys

SPACES = {0x69: 0x28000, 0x76: 0xB000, 0x9B: 0xB000, 0x79: 0x30000, 0x7A: 0x30000}
DRAWS = {0x2D, 0x27}


def load(prefix):
    out = []
    for kind in ('preamble', 'main'):
        with open(f'{prefix}_{kind}.hex', encoding='utf-8') as f:
            out.append((kind, [int(x, 16) for x in f.read().split()]))
    return out


def replay(prefix, draw_n):
    regs, others, draws = {}, [], 0
    for kind, dw in load(prefix):
        i = 0
        while i < len(dw):
            h = dw[i]
            if h >> 30 != 3:
                sys.exit(f'[error] {prefix} {kind}: dword {i} = 0x{h:08x} is not a type-3 header')
            cnt = (h >> 16) & 0x3FFF
            op = (h >> 8) & 0xFF
            body = dw[i + 1:i + 2 + cnt]
            if op in SPACES:
                base = SPACES[op] + ((body[0] & 0xFFFF) << 2)
                for k, v in enumerate(body[1:]):
                    regs[base + 4 * k] = v
            elif kind == 'main' and op in DRAWS:
                draws += 1
                others.append(f'{kind}:0x{op:02x}')
                if draws == draw_n:
                    return regs, others
            else:
                others.append(f'{kind}:0x{op:02x}')
            i += 2 + cnt
    if draws < draw_n:
        sys.exit(f'[error] {prefix}: {draws} draws, asked for draw {draw_n}')
    return regs, others


def gfx10(path):
    j = json.load(open(path, encoding='utf-8'))
    names, types = {}, {}
    for r in j['register_mappings']:
        if r['map'].get('to') == 'mm' and 'gfx10' in r.get('chips', ['gfx10']):
            names.setdefault(r['map']['at'], (r['name'], r.get('type_ref')))
    return names, j.get('register_types', {}), j.get('enums', {})


def fields(tname, rtypes, enums, a, b):
    t = rtypes.get(tname) if tname else None
    if not t:
        return ''
    out = []
    for f in t.get('fields', []):
        lo, hi = f['bits']
        m = (1 << (hi - lo + 1)) - 1
        va, vb = (a >> lo) & m, (b >> lo) & m
        if va == vb:
            continue

        def show(v):
            e = enums.get(f.get('enum_ref', ''), {}).get('entries', [])
            for ent in e:
                if ent['value'] == v:
                    return f'{v} ({ent["name"]})'
            return str(v)
        out.append(f'{f["name"]} {show(va)} -> {show(vb)}')
    return '; '.join(out)


def main():
    args = sys.argv[1:]
    js, draw_n, draw_b = None, 1, None
    if '--gfx10-json' in args:
        k = args.index('--gfx10-json')
        js = args[k + 1]
        del args[k:k + 2]
    if '--draw' in args:
        k = args.index('--draw')
        draw_n = int(args[k + 1])
        del args[k:k + 2]
    # --draw-b M: B's M-th draw instead of its N-th (a reference whose clears are draws against one
    # whose clears are dispatches: tools/radv-compare/radv_ref, the matched and as-shipped configurations)
    if '--draw-b' in args:
        k = args.index('--draw-b')
        draw_b = int(args[k + 1])
        del args[k:k + 2]
    if draw_b is None:
        draw_b = draw_n
    if len(args) != 2:
        sys.exit(__doc__)
    ra, oa = replay(args[0], draw_n)
    rb, ob = replay(args[1], draw_b)
    names, rtypes, enums = gfx10(js) if js else ({}, {}, {})
    diff = sorted(a for a in set(ra) | set(rb) if ra.get(a) != rb.get(a))
    at = f'draw {draw_n}' if draw_b == draw_n else f'draw {draw_n} of A and draw {draw_b} of B'
    print(f'# {args[0]} -> {args[1]}: {len(diff)} registers differ at {at}')
    for a in diff:
        name, tname = names.get(a, (f'0x{a:05x}', None))
        va, vb = ra.get(a), rb.get(a)
        sa = 'unset' if va is None else f'0x{va:08x}'
        sb = 'unset' if vb is None else f'0x{vb:08x}'
        fd = fields(tname, rtypes, enums, va or 0, vb or 0) if va is not None and vb is not None else ''
        print(f'{name:36s} 0x{a:05x}  {sa} -> {sb}' + (f'   {fd}' if fd else ''))
    if oa != ob:
        print(f'# other packets differ: {len(oa)} vs {len(ob)}')
        print('  A: ' + ' '.join(oa))
        print('  B: ' + ' '.join(ob))
    else:
        print(f'# other packets: the same {len(oa)} (opcode sequence)')


if __name__ == '__main__':
    main()

#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Test of the options written into a title's modules in memory (system/loader/option_load.c).

  title_option_load_test.py PROGRAM ARIEL_RUN  PROGRAM: system/test_option_load; ARIEL_RUN: system/ariel-run, for its
                                               arguments and its log (--load-only: nothing runs)
  title_option_load_test.py --mutant N PROGRAM built with OPTION_LOAD_MUTATION N: exactly MUTANTS[N] must fail

Made-up titles in a temporary folder. Each case says which bytes of which module must differ from the plain
load, and what the option's line must say; tools/title_options.py must refuse the same writes. Each case also gives the
program a memory file as the launcher does (ARIEL_OPTION_FD, option_file.h) and compares the codes there with the lines."""
import contextlib
import ctypes
import hashlib
import io
import json
import os
import re
import struct
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.dont_write_bytecode = True
import title_options as t  # noqa: E402

TITLE = 'PPSA00000'
# the made-up module: code 0x0 to 0x200, data 0x4000 to 0x4100 (0x200 in memory), the tables from 0x8000
SYM, STR, RELA, JMPREL, DYN, END = 0x8000, 0x8030, 0x8060, 0x8090, 0x80a8, 0x8158
SLOTS = 0x4010, 0x4020, 0x4030      # two RELATIVE, one JUMP_SLOT


def make_module(seed=0, executable=True, size=0x100, slots=SLOTS[:2]):
    """size: the data's bytes in the file; slots: the RELATIVE relocations."""
    SYM = (0x4000 + size + 0x100 + 0x3fff) & ~0x3fff
    STR, RELA = SYM + 0x30, SYM + 0x60
    JMPREL = RELA + 24 * len(slots)
    DYN, END = JMPREL + 24, JMPREL + 24 + 0xb0
    code = bytes((i * 7 + seed) & 0xff for i in range(0x200))
    data = bytearray((i * 5 + seed) & 0xff for i in range(size))
    data[0x80:0x8c] = struct.pack('<QI', 0x40, 0x4942524f)          # the process parameters module_check reads
    strings = b'\0AAAAAAAAAAA#A#A\0libMadeUp\0'
    tables = bytes(24) + struct.pack('<IBBHQQ', 1, 0x12, 0, 0, 0, 0) + strings.ljust(RELA - STR, b'\0')
    tables += b''.join(struct.pack('<QQq', at, 8, 0x10 * (i % 16 + 1)) for i, at in enumerate(slots))
    tables += struct.pack('<QQq', SLOTS[2], 1 << 32 | 7, 0)
    for tag, v in ((5, STR), (10, len(strings)), (6, SYM), (0x6100003f, 48), (7, RELA), (8, 24 * len(slots)), (0x17, JMPREL), (2, 24),
                   (0x61000049, strings.index(b'lib')), (0, 0), (0, 0)):
        tables += struct.pack('<QQ', tag, v)
    assert len(tables) == END - SYM
    ph = [(1, 5, 0x4000, 0, 0, 0x200, 0x200, 0x4000), (1, 6, 0x8000, 0x4000, 0x4000, size, size + 0x100, 0x4000),
          (1, 4, SYM + 0x4000, SYM, SYM, len(tables), len(tables), 0x4000), (2, 4, DYN + 0x4000, DYN, DYN, END - DYN, END - DYN, 8),
          (0x61000001, 4, 0x8080, 0x4080, 0x4080, 0x40, 0x40, 8)]
    head = b'\x7fELF\x02\x01\x01' + bytes(9) + struct.pack('<HHIQQQIHHHHHH', 0xfe10 if executable else 0xfe18, 62, 1, 0,
                                                        64, 0, 0, 64, 56, len(ph), 0, 0, 0)
    head += b''.join(struct.pack('<IIQQQQQQ', *p) for p in ph)
    return head.ljust(0x4000, b'\0') + code.ljust(0x4000, b'\0') + bytes(data).ljust(SYM - 0x4000, b'\0') + tables


MODULES = {'eboot.bin': make_module(), 'sce_module/a.prx': make_module(1, False), 'sce_module/libc.prx': make_module(2, False),
           'later/plug.prx': make_module(3, False)}
HASHES = {m: hashlib.sha256(d).hexdigest() for m, d in MODULES.items()}


def w(at, data='a5', module='eboot.bin'):
    return {'module': module, 'at': hex(at), 'bytes': data}


def option(oid, *writes, **more):
    o = {'id': oid, 'name': 'x', 'about': 'x', 'kind': 'speed', 'applies': 'start', 'default': 'off',
         'choices': [{'id': 'off', 'name': 'Off', 'set': None},
                     {'id': 'on', 'name': 'On', 'was': ['yes'], 'set': {'n': 0x11223344}}], 'writes': list(writes)}
    o.update(more)
    return o


def value(at):
    return {'module': 'eboot.bin', 'at': hex(at), 'value': 'n', 'as': 'u32'}


A = 'sce_module/a.prx'
OPTIONS = [
    option('good', w(0x10, 'a5a5'), value(0x20), w(0x40f8, '5a' * 8), was=['old-good']),
    option('two', w(0x30), w(0x40, module=A), w(0x44, module='sce_module/libc.prx')),
    option('outside', w(0x50), w(0x1ff, 'a5a5')),
    option('bss', w(0x51), w(0x4100)),
    option('second-fails', w(0x52), w(0x4200, module=A)),
    option('reloc', w(0x53), w(SLOTS[0] + 7)),
    option('reloc-before', w(SLOTS[1] - 1, 'a5a5')),
    option('jmprel', w(SLOTS[2])),
    option('reloc-near', w(SLOTS[0] - 1), w(SLOTS[0] + 8)),
    option('sym', w(SYM)), option('str', w(STR + 1)), option('rela', w(RELA + 8)), option('jmp-table', w(JMPREL + 23)),
    option('dyn', w(END - 1)),
    option('same-1', w(0x60, 'a5a5')), option('same-2', w(0x61, 'a5a5')),
    ]
# the process parameters: 0x4080 to 0x40c0
PARAMS = [option('params-first', w(0x407f, 'a5a5')), option('params-magic', w(0x4088)), option('params-last', w(0x40bf)),
          option('params-near', w(0x407f), w(0x40c0))]
LIVE = option('live', w(0x4040), applies='live')
LATE = option('late', w(0x54), w(0x10, module='later/plug.prx'))


def tree(options, hashes=HASHES, game=None, **more):
    f = {'format': 1, 'revision': 7, 'title': TITLE, 'versions': [{'modules': hashes, 'options': options}]}
    if game:
        f['versions'][0]['game'] = game
    f.update(more)
    return f


GOOD = {'eboot.bin': '10=a5 11=a5 20=44 21=33 22=22 23=11 ' + ' '.join(f'{0x40f8 + i:x}=5a' for i in range(8))}
LEFT = {'outside': 'outside-module', 'bss': 'outside-module', 'second-fails': 'outside-module', 'reloc': 'relocation',
        'reloc-before': 'relocation', 'jmprel': 'relocation', 'sym': 'loader-table', 'str': 'loader-table',
        'rela': 'loader-table', 'jmp-table': 'loader-table', 'dyn': 'loader-table',
        'params-first': 'loader-table', 'params-magic': 'loader-table', 'params-last': 'loader-table'}
NOT_TESTED = 'not applied: this version of the title was not tested (SHA-256 of '

# "game": an option for the title's version, one for another, one that does not say
GAME = [OPTIONS[0], option('for-this', w(0x70), game=['1.5 - 1.6']), option('for-other', w(0x71), game=['1.7 - 2.0'])]
OTHER_GAME = 'not applied: game-version: '
# title folder -> the rest of its param.json
VERSIONS = {
    'at-1.6': ', "contentVersion": "01.006.000"',
    'at-short': ', "contentVersion": "1.6"',
    'at-number': ', "contentVersion": 1.6',
    'at-nested': ', "x": {"contentVersion": "01.006.000"}',
}

# param.json as its bytes, read by the loader and by the checker -> what the loader says when it takes no version from it
WHOLE = b'{"titleId": "' + TITLE.encode() + b'", "contentVersion": "01.006.000"%s}'
NO_JSON = 'param.json cannot be read as JSON: '
PARAM_JSON = {
    'param-bom': (b'\xef\xbb\xbf' + WHOLE % b'', None),
    'param-not-utf8': (WHOLE % b', "x": "\xe9\xff"', None),
    'param-nan': (WHOLE % b', "x": NaN', NO_JSON + 'not a value at byte '),
    'param-32-levels': (WHOLE % (b', "x": ' + b'[' * 31 + b']' * 31), None),
    'param-33-levels': (WHOLE % (b', "x": ' + b'[' * 32 + b']' * 32), NO_JSON + 'values nested deeper than 32 levels'),
    'param-comma': (WHOLE % b',', NO_JSON),
    'param-longest': (WHOLE % (b' ' * (t.MAX_PARAM - len(WHOLE % b''))), None),
    'param-too-long': (WHOLE % (b' ' * (t.MAX_PARAM + 1 - len(WHOLE % b''))), 'param.json is more than 65535 bytes'),
    'param-nul': ((WHOLE % b'').replace(b'6.000', b'6.000\\u0000zz'), "the title's contentVersion has a NUL character"),
    'param-nul-last': ((WHOLE % b'').replace(b'6.000', b'6.000\\u0000'), "the title's contentVersion has a NUL character"),
}

# param.json's titleId, as its bytes -> what the lines say of it
IDS = {
    'id-newline': (TITLE + '\n[option] forged=on: applied, 9 write(s)', f'"{TITLE}?[option] forged=on: applied, 9 write(s)" is not a title id'),
    'id-control': ('PPSA0\x1b[2J0', '"PPSA0?[2J0" is not a title id'),
    'id-lower': (TITLE.lower(), '"ppsa00000" is not a title id'),
    'id-long': (TITLE + '0', '"PPSA000000" is not a title id'),
    'id-none': ('', "the title's folder gives no title id"),
}
FORGED = 'good=\n[option] forged=on: applied'
# what a line says -> its code in the launcher's memory file; "<name>: " is the code of that name (option_file.c k_name)
SAYS = {'this title has no such option': 'no-option', 'the option has no such value': 'pick', 'it is the default': 'is-default',
        'the option is given twice': 'twice', 'an option that changes while': 'live-later', 'this version of the title was not': 'not-tested',
        'there is no option file': 'no-file', f'the option file of {TITLE} cannot be read': 'file-read', "the title's folder gives no title id": 'title-id', "the title's modules are": 'too-late'}
# the cases with another title folder or another argument of the program
FOLDER = {k: k for k in IDS}
FIRST = {'linked': ['--linked'], 'protected': ['--protected'], 'linked-protected': ['--linked', '--protected']}

# name: (the option files' folder, the arguments, what must differ, the lines' texts)
CASES = {
    'applied': ('files', ['good=on'], GOOD, ['good=on: applied, 3 write(s); PPSA00000.json revision 7']),
    'old-names': ('files', ['old-good=yes'], GOOD, ['old-good=yes: applied, 3 write(s)']),
    'two-modules': ('files', ['two=on'], {'eboot.bin': '30=a5', 'a.prx': '40=a5', 'libc.prx': '44=a5'}, ['two=on: applied, 3 write(s)']),
    'beside-a-relocation': ('files', ['reloc-near=on'], {'eboot.bin': '400f=a5 4018=a5'}, ['reloc-near=on: applied']),
    'default': ('files', ['good=off'], {}, ['good=off: not applied: it is the default']),
    'same-byte': ('files', ['same-1=on', 'same-2=on', 'reloc-near=on'], {'eboot.bin': '400f=a5 4018=a5'},
                  ['same-1=on: not applied: options-overlap', 'same-2=on: not applied: options-overlap', 'reloc-near=on: applied']),
    'twice': ('files', ['good=on', 'old-good=off'], {}, ['good=on: not applied: the option is given twice',
                                                         'old-good=off: not applied: the option is given twice']),
    'twice-default-first': ('files', ['good=off', 'old-good=on'], {}, ['good=off: not applied: the option is given twice',
                                                                       'old-good=on: not applied: the option is given twice']),
    'unknown-option': ('files', ['other=on', 'good=on'], GOOD, ['other=on: not applied: this title has no such option']),
    'unknown-value': ('files', ['good=huge'], {}, ['good=huge: not applied: the option has no such value']),
    'malformed': ('files', ['good', '=on', 'good='], {}, ['good: not applied: it is not', '=on: not applied: it is not',
                                                          'good=: not applied: it is not']),
    'live': ('live', ['live=on', 'good=on'], GOOD, ['live=on: not applied: an option that changes while the title runs']),
    'late-module': ('live', ['late=on', 'good=on'], GOOD, ['late=on: not applied: late-module']),
    'other-hash': ('hash', ['good=on'], {}, ['good=on: ' + NOT_TESTED + 'eboot.bin: ' + HASHES['eboot.bin']]),
    'other-hash-later': ('hash-later', ['good=on'], {}, ['good=on: ' + NOT_TESTED + 'later/plug.prx: ' + HASHES['later/plug.prx']]),
    'module-missing': ('missing', ['good=on'], {}, ['good=on: ' + NOT_TESTED + 'sce_module/none.prx: not readable']),
    'no-file': ('none', ['good=on'], {}, ['good=on: not applied: there is no option file for PPSA00000']),
    'bad-file': ('bad', ['good=on'], {}, ['good=on: not applied: the option file of PPSA00000 is refused: format: format 2']),
    'file-unreadable': ('unreadable', ['good=on'], {}, ['good=on: not applied: the option file of PPSA00000 cannot be read']),
    'beside-the-parameters': ('params', ['params-near=on'], {'eboot.bin': '407f=a5 40c0=a5'}, ['params-near=on: applied']),
    'linked': ('files', ['good=on'], {}, ["good=on: not applied: the title's modules are already relocated"]),
    'protected': ('files', ['good=on'], {}, ["good=on: not applied: the title's modules are already protected"]),
    'linked-protected': ('files', ['good=on'], {}, ["good=on: not applied: the title's modules are already protected"]),
    'long-argument': ('files', ['good=' + 'x' * 200], {},
                      ['good=' + 'x' * 55 + '... (cut, 205 characters): not applied: the option has no such value']),
    'argument-newline': ('files', [FORGED], {}, ['good=?[option] forged=on: applied: not applied: the option has no such value']),
}
CASES.update({
    'game-option': ('game', ['good=on', 'for-this=on', 'for-other=on', 'for-other-too=on'], {'eboot.bin': GOOD['eboot.bin'].replace(' 40f8', ' 70=a5 40f8')},
                    ['good=on: applied', 'for-this=on: applied, 1 write(s)', 'for-other-too=on: not applied: this title has no such option',
                     f'for-other=on: {OTHER_GAME}option for-other is for other versions of the title: the title is 01.006.000; PPSA00000.json']),
    'game-entry': ('game-entry', ['good=on', 'for-other=on'], GOOD, ['good=on: applied, 3 write(s)', f'for-other=on: {OTHER_GAME}option for-other']),
    'game-entry-other': ('game-entry-other', ['good=on'], {},
                         [f"good=on: {OTHER_GAME}the file's version 1 is for other versions of the title: the title is 01.006.000"]),
    'game-other-hash': ('game-other-hash', ['good=on'], {}, ['good=on: ' + NOT_TESTED + 'eboot.bin: ' + HASHES['eboot.bin']]),
    'game-none': ('game', ['good=on', 'for-this=on'], GOOD, ['good=on: applied', f'for-this=on: {OTHER_GAME}option for-this is for other '
                                                            'versions of the title: the title gives no version']),
    'game-short': ('game-entry', ['good=on'], {}, [f"good=on: {OTHER_GAME}the file's version 1 is for other versions of the title: the "
                                                   'title\'s "1.6" is not NN.NNN.NNN']),
    'game-number': ('game-entry', ['good=on'], {}, [f'good=on: {OTHER_GAME}']),
    'game-nested': ('game-entry', ['good=on'], {}, [f'good=on: {OTHER_GAME}']),
    'second-executable': ('sets', ['two=on'], {'eboot.bin': '30=a5', 'a.prx': '40=a5', 'libc.prx': '44=a5'}, ['two=on: applied, 3 write(s)']),
    'sets-other-modules': ('sets-other', ['good=on'], GOOD, ['good=on: applied, 3 write(s)']),
    'game-other-executable': ('two-games', ['good=on', 'newer=on'], GOOD,
                              ['good=on: applied, 3 write(s)', f'newer=on: {OTHER_GAME}option newer']),
    'over-the-limit': ('over', ['good=on'], {}, ['good=on: not applied: the option file of PPSA00000 is refused: size: more than 16777216 bytes']),
})
FOLDER.update({k: 'at-1.6' for k in ('game-option', 'game-entry', 'game-entry-other', 'game-other-hash')})
FOLDER['game-other-executable'] = 'at-1.6'
FOLDER.update({k: k for k in PARAM_JSON})
CASES.update({k: ('game-entry', ['good=on'], {}, [f"good=on: {OTHER_GAME}the file's version 1 is for other versions of the title: {why}"]) if why
              else ('game-entry', ['good=on'], GOOD, ['good=on: applied, 3 write(s)']) for k, (_, why) in PARAM_JSON.items()})
FOLDER.update({'game-short': 'at-short', 'game-number': 'at-number', 'game-nested': 'at-nested'})
CASES.update({k: ('files', ['good=on'], {}, ['good=on: not applied: ' + why]) for k, (_, why) in IDS.items()})
CASES.update({k: ('params' if k.startswith('params') else 'files', [k + '=on', 'good=on'], GOOD, [f'{k}=on: not applied: {why}: option {k}: ', 'good=on: applied'])
              for k, why in LEFT.items()})
MUTANTS = {1: {'reloc', 'reloc-before', 'jmprel'}, 2: {'other-hash', 'other-hash-later', 'module-missing', 'game-other-hash'},
           3: set(LEFT) | {'late-module', 'same-byte'}, 4: set(FIRST),
           5: set(IDS) - {'id-none'} | {'argument-newline'}, 6: {'params-first', 'params-magic', 'params-last'},
           7: {'game-other-hash'}, 8: {k for k in CASES if k.startswith('game-')} - {'game-other-hash'} | {k for k, (_, why) in PARAM_JSON.items() if why},
           9: {'sets-other-modules'}, 10: {'param-nul', 'param-nul-last'},
           11: {'param-nan', 'param-33-levels', 'param-comma', 'param-too-long'}, 12: set(CASES),
           13: {'no-file', 'file-unreadable', 'bad-file', 'over-the-limit'} | set(IDS) | set(FIRST)}
MUTANTS[14] = {k for k, (_, _, _, texts) in CASES.items() if any(': not applied: ' in x for x in texts)} - {'malformed'}
# 15 and 16 are seen by strangers()
MUTANTS.update({15: {'fd-disk', 'fd-tmpfs', 'fd-other-memfd', 'fd-pipe'}, 16: {'fd-tmpfs', 'fd-other-memfd'}})
NO_HASH = {'default', 'unknown-value', 'malformed', 'no-file', 'file-unreadable', 'bad-file', 'over-the-limit', 'long-argument', 'argument-newline'} | set(IDS) | set(FIRST)


def make_title(folder, name, tid, modules=MODULES, more=''):
    title = os.path.join(folder, name)
    for m, d in modules.items():
        path = os.path.join(title, *m.split('/'))
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, 'wb') as f:
            f.write(d)
    os.mkdir(os.path.join(title, 'sce_sys'))
    # the id's bytes as they are: json.dump would escape a newline
    with open(os.path.join(title, 'sce_sys', 'param.json'), 'w', newline='\n') as f:
        f.write('{"titleId": "' + tid + '"' + more + '}')


def make(folder):
    make_title(folder, 'title', TITLE)
    for name, (tid, _) in IDS.items():
        make_title(folder, name, tid)
    for name, more in VERSIONS.items():
        make_title(folder, name, TITLE, more=more)
    for name, (text, _) in PARAM_JSON.items():
        make_title(folder, name, TITLE)
        with open(os.path.join(folder, name, 'sce_sys', 'param.json'), 'wb') as f:
            f.write(text)
    files = {'files': tree(OPTIONS), 'live': tree([OPTIONS[0], LIVE, LATE]), 'none': None,
             'params': tree([OPTIONS[0]] + PARAMS), 'bad': tree(OPTIONS, format=2),
             'hash': tree(OPTIONS, dict(HASHES, **{'eboot.bin': '1' * 64})),
             'hash-later': tree(OPTIONS, dict(HASHES, **{'later/plug.prx': '1' * 64})),
             'game': tree(GAME), 'over': tree(OPTIONS),
             'game-entry': tree(GAME, game=['1.2.x', '1.5 - 2.0']), 'game-entry-other': tree(GAME[:1], game=['1.7 - 2.0']),
             'game-other-hash': tree(GAME[:1], dict(HASHES, **{'eboot.bin': '1' * 64}), game=['1.6']),
             'sets': tree(OPTIONS, [dict(HASHES, **{'eboot.bin': '1' * 64}), HASHES]),
             # two executables that ship other modules: only the second set is this title's
             'sets-other': tree(OPTIONS[:1], [{'eboot.bin': '1' * 64}, {m: HASHES[m] for m in ('eboot.bin', A)}]),
             # an option for the other executable, on a relocation of this one
             'two-games': tree([OPTIONS[0], option('newer', w(SLOTS[0]), game=['2.0'])], [HASHES, dict(HASHES, **{'eboot.bin': '1' * 64})]),
             'missing': tree(OPTIONS, dict(HASHES, **{'sce_module/none.prx': '1' * 64}))}
    for name, f in files.items():
        os.mkdir(os.path.join(folder, name))
        if f:
            with open(os.path.join(folder, name, TITLE + '.json'), 'w') as h:
                json.dump(f, h)
    os.makedirs(os.path.join(folder, 'unreadable', TITLE + '.json'))     # not a file: EINVAL, for root too
    os.truncate(os.path.join(folder, 'over', TITLE + '.json'), t.MAX_FILE + 1)


def code_names():
    """enum optf_code's names in its order, from option_file.c's table (it is written in that order)."""
    root = os.path.join(HERE, '..', 'system', 'loader')
    with open(os.path.join(root, 'option_file.h')) as f:
        body = re.sub(r'/\*.*?\*/', '', re.search(r'enum optf_code \{(.*?)\};', f.read(), re.S).group(1), flags=re.S)
    with open(os.path.join(root, 'option_file.c')) as f:
        table = dict(re.findall(r'^\t\[(OPTF_\w+)\] = "([^"]+)",$', f.read(), re.M))
    return [table[x] for x in re.findall(r'OPTF_\w+', body) if x != 'OPTF_CODES']


CODES = code_names()


def answer_of(given):
    """The text the launcher must get for these [option] lines."""
    out = []
    for x in given:
        oid, says = re.match(r'\[option\] ([a-z0-9-]{1,31})=(?!:).*?: (not applied: .*|applied, \d.*)', x).groups() if '=' in x and re.match(
            r'\[option\] [a-z0-9-]{1,31}=(?!:)', x) else (None, None)
        if not oid:
            continue
        name = 'ok'
        if says.startswith('not applied: '):
            says = says[len('not applied: '):]
            says = re.sub(r'^the option file of \S+ is refused: ', '', says)
            name = next((c for s, c in SAYS.items() if says.startswith(s)), says.split(': ')[0])
            if '" is not a title id' in says:
                name = 'title-id'
        out.append(f'{oid} {CODES.index(name)}\n')
    return ''.join(out) + f'# {len(out)} {len(CODES)}\n' if given else ''


def with_answer(command, **more):
    """The command run with a memory file as the launcher gives it, and what is in it after."""
    fd = os.memfd_create('ariel-options', os.MFD_CLOEXEC)
    try:
        r = subprocess.run(command, capture_output=True, text=True, timeout=60, pass_fds=(fd,), env=dict(os.environ, ARIEL_OPTION_FD=str(fd)), **more)
        return r, os.pread(fd, 1 << 20, 0).decode(), os.lseek(fd, 0, os.SEEK_CUR)
    finally:
        os.close(fd)


def run_case(program, folder, name):
    """What is wrong with one case, or None."""
    files, args, want, texts = CASES[name]
    r, told, place = with_answer([program, *FIRST.get(name, []), os.path.join(folder, files),
                                  os.path.join(folder, FOLDER.get(name, 'title'))] + args)
    out, _, note = r.stdout.partition('note:\n')
    lines = [x for x in out.splitlines() if x.startswith('[option] ')]
    given = [x for x in lines if not x.startswith('[option] SHA-256 of ') and not x.endswith(': not hashed')]
    changed = dict(re.findall(r'^changed (\S+) \d+ ?(.*)$', out, re.M))
    if r.returncode or 'libSceLibcInternal=libc.prx' not in changed:
        return f'exit {r.returncode}: {r.stdout[-300:]}{r.stderr[-300:]}'
    if {m: c for m, c in changed.items() if c} != want:
        return f'the memory differs in {changed}, wanted {want}'
    if '\nlost 0\n' not in out:
        return 'the relocations wrote over an option'
    if len(given) != len(args) or any(not any(x.startswith('[option] ' + s) for x in given) for s in texts):
        return f'lines {given}, wanted {texts}'
    if note.splitlines() != given:
        return f'the note {note!r}'
    if (len(lines) == len(given)) != (name in NO_HASH):
        return 'hashed, or not, when it should not'
    if '\nleft 0 0\n' not in out or place:
        return "the launcher's descriptor is left to the title, or its place moved"
    if told != answer_of(given):
        return f'the launcher is told {told!r}, wanted {answer_of(given)!r}'
    return None


def strangers(program, folder):
    """ARIEL_OPTION_FD names an open descriptor that is not the launcher's memory file: what is wrong, by its name."""
    command = [program, os.path.join(folder, 'files'), os.path.join(folder, 'title'), 'good=on']
    none = subprocess.run(command, capture_output=True, text=True, timeout=60)
    wrong = {}
    with tempfile.TemporaryDirectory(dir='/dev/shm') as shm:        # a tmpfs on every Linux system the test runs on
        for name in ('fd-disk', 'fd-tmpfs', 'fd-other-memfd', 'fd-pipe'):
            end = None
            if name == 'fd-pipe':
                end, fd = os.pipe()
            elif name == 'fd-other-memfd':
                fd = os.memfd_create('ariel-perf')
            else:
                fd = os.open(os.path.join(folder if name == 'fd-disk' else shm, 'stranger'), os.O_RDWR | os.O_CREAT, 0o600)
            if not end:
                os.write(fd, b'mine')
            r = subprocess.run(command, capture_output=True, text=True, timeout=60, pass_fds=(fd,), env=dict(os.environ, ARIEL_OPTION_FD=str(fd)))
            if end:
                os.set_blocking(end, False)
                try:
                    kept = os.read(end, 99) == b'mine'
                except BlockingIOError:
                    kept = True
                os.close(end)
            else:
                kept = os.pread(fd, 99, 0) == b'mine'
            os.close(fd)
            said = f'[option] ARIEL_OPTION_FD={fd} is not the launcher\'s memory file: the launcher is not told\n'
            # left 1 0: the descriptor is somebody's and stays, the variable goes
            rest = re.sub(r'in [0-9.]+ ms', '', none.stdout).replace('\nleft 0 0\n', '\nleft 1 0\n')
            if r.returncode or not kept or r.stdout.count(said) != 1 or re.sub(r'in [0-9.]+ ms', '', r.stdout.replace(said, '')) != rest:
                wrong[name] = f'exit {r.returncode}, the file {"as it was" if kept else "written"}: {r.stdout[:300]!r}'
    return wrong


def log_kept(runner, folder):
    """ariel-run --log with a stale ARIEL_OPTION_FD: whatever number it opens for its own output is not written over. How
    many numbers were wrong."""
    bad = 0
    log, out = os.path.join(folder, 'run.log'), os.path.join(folder, 'run.out')
    for fd in range(3, 13):
        with open(out, 'wb') as f:
            r = subprocess.run([runner, '--load-only', '--log', log, '--title-option-dir', os.path.join(folder, 'files'), '--title-option', 'good=on',
                                os.path.join(folder, 'title')], stdout=f, stderr=subprocess.STDOUT, timeout=60, env=dict(os.environ, ARIEL_OPTION_FD=str(fd)))
        with open(log) as f, open(out) as g:
            text, shown = f.read(), g.read()
        ok = r.returncode == 0 and shown.startswith('[status] the full log is ') and f'ARIEL_OPTION_FD={fd} is not the launcher' in text
        ok = ok and '[option] good=on: applied' in text and '# 1 ' not in shown
        if not ok:
            print(f'[bad] ariel-run --log, ARIEL_OPTION_FD={fd}: exit {r.returncode}, {shown[:200]!r}')
        bad += not ok
    return bad


def answers(program, runner, folder):
    """The memory file's other cases: none, one that is not the launcher's, one with no option asked for; and through ariel-run."""
    bad = 0

    def need(what, ok, *say):
        nonlocal bad
        if not ok:
            print(f'[bad] the answer, {what}: {say}')
            bad += 1
    where = [os.path.join(folder, 'files'), os.path.join(folder, 'title')]
    for args in (['good=on', 'reloc=on'], []):
        def plain(env):
            r = subprocess.run([program, *where, *args], capture_output=True, text=True, timeout=60, env=dict(os.environ, **env))
            return r.returncode, re.sub(r'in [0-9.]+ ms', '', r.stdout)
        with_fd, told, _ = with_answer([program, *where, *args])
        none = plain({})
        need('the same output with the descriptor and without', none == (0, re.sub(r'in [0-9.]+ ms', '', with_fd.stdout)), none, with_fd.stdout)
        need('no option asked for: nothing written', bool(told) == bool(args), told)
        for v in ('', '1', '99', '7x', '-3', '99999999999999999999', '9\n[option] forged'):
            code, out = plain({'ARIEL_OPTION_FD': v})
            said = [x for x in out.splitlines() if x.startswith('[option] ARIEL_OPTION_FD=')]
            rest = ''.join(x for x in out.splitlines(True) if not x.startswith('[option] ARIEL_OPTION_FD='))
            need(f'{v!r}: said, and nothing else changes', code == 0 and len(said) == 1 and rest == none[1], out)
    r, told, _ = with_answer([runner, '--load-only', '--title-option-dir', where[0], '--title-option', 'good=on', '--title-option',
                              'reloc=on', '--title-option', 'BAD=on', where[1]])
    need('ariel-run', r.returncode == 0 and told == f"good 0\nreloc {CODES.index('relocation')}\n# 2 {len(CODES)}\n", told, r.stdout[-500:])
    for name, why in strangers(program, folder).items():
        need(name, False, why)
    bad += log_kept(runner, folder)
    os.mkdir(os.path.join(folder, 'broken'))
    r, told, _ = with_answer([runner, '--load-only', '--title-option', 'good=on', os.path.join(folder, 'broken')])
    need('a title that ends before', r.returncode == 1 and told == '', told)
    print(f'[option-load] the launcher\'s memory file: {len(CASES)} answers in the cases above, 18 more runs, 4 with the descriptor of another file, 10 with --log, {bad} bad')
    return bad


def checker(folder):
    """tools/title_options.py check --title-dir refuses what the loader leaves out, with the same name."""
    bad = 0
    every = {o['id']: (o, LEFT.get(o['id'])) for o in OPTIONS + PARAMS}
    every['late'] = LATE, 'late-module'
    path = os.path.join(folder, 'one.json')
    for oid, (o, why) in every.items():
        with open(path, 'w') as f:
            json.dump(tree([o]), f)
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            code = t.main(['check', path, '--title-dir', os.path.join(folder, 'title')])
        if code != (1 if why else 0) or (why and f'refused {why}: option {oid}' not in out.getvalue()):
            print(f'[bad] title_options.py check, {oid}: exit {code}, {out.getvalue()!r}, wanted {why}')
            bad += 1
    print(f'[option-load] title_options.py check: {len(every)} options judged as the loader does, {bad} bad')
    return bad


def old_content_version(folder):
    """A control: Python's own JSON and UTF-8 rules, not the loader's."""
    try:
        with open(os.path.join(folder, 'sce_sys', 'param.json'), 'rb') as f:
            text = json.loads(f.read().decode()).get('contentVersion')
    except ValueError:
        text = None
    return text, 'control'


def checker_games(folder):
    """The checker takes the version from param.json where the loader does, and names an option for another one."""
    def wrong():
        out = set()
        for name, (_, why) in list(PARAM_JSON.items()) + [('game-other-executable', (None, None))]:
            path = os.path.join(folder, CASES[name][0], TITLE + '.json')
            said = io.StringIO()
            with contextlib.redirect_stdout(said):
                code = t.main(['check', path, '--title-dir', os.path.join(folder, FOLDER[name])])
            # the reader's own words after "as JSON: " are Python's
            text = f'refused game-version: version 1 is for other versions of the title: {why[:len(NO_JSON)]}' if why else 'ok ' + TITLE
            if why and 'NUL' in why:
                text = "refused game-version: version 1 is for other versions of the title: the title is '01.006.000\\x00"
            if code != (1 if why else 0) or text not in said.getvalue():
                out.add(name)
                found[name] = f'exit {code}, {said.getvalue()[-300:]!r}'
        return out
    found = {}
    bad = wrong()
    for name in sorted(bad):
        print(f'[bad] title_options.py check, {name}: {found[name]}')
    keep = t.content_version
    t.content_version = old_content_version
    seen = wrong()
    t.content_version = keep
    want = {'param-bom', 'param-not-utf8', 'param-nan', 'param-33-levels'}
    if not want <= seen:
        print(f'[bad] the control with Python\'s own rules: seen in {sorted(seen)}, wanted {sorted(want)}')
    print(f"[option-load] title_options.py check: {len(PARAM_JSON)} param.json and an option for the other executable judged as the loader "
          f"does, {len(bad)} bad; the control with Python's own rules is seen in {len(want & seen)} of {len(want)}")
    return len(bad) + (not want <= seen)


def opens(folder, run):
    """run() and how many times a file of folder was opened meanwhile (inotify(7): IN_OPEN 0x20, IN_NONBLOCK 0o4000)."""
    libc = ctypes.CDLL(None, use_errno=True)
    fd = libc.inotify_init1(0o4000)
    if fd < 0 or libc.inotify_add_watch(fd, folder.encode(), 0x20) < 0:
        raise OSError(ctypes.get_errno(), 'inotify')
    try:
        r = run()
        try:
            data = os.read(fd, 65536)
        except BlockingIOError:
            data = b''
    finally:
        os.close(fd)
    n = at = 0
    while at < len(data):
        n += 1
        at += 16 + struct.unpack_from('<I', data, at + 12)[0]
    return r, n


def ariel_run(program, folder):
    bad = 0
    files = os.path.join(folder, 'files')

    def go(*args):
        return opens(files, lambda: subprocess.run([program, '--load-only', '--title-option-dir', files, *args,
                                                    os.path.join(folder, 'title')], capture_output=True, text=True, timeout=60))

    def need(what, ok, r):
        nonlocal bad
        if not ok:
            print(f'[bad] ariel-run, {what}: exit {r.returncode}\n{r.stdout[-1500:]}{r.stderr[-500:]}')
            bad += 1
    r, n = go()
    need('no option: no line, the file never opened', r.returncode == 0 and '[option]' not in r.stdout and n == 0, r)
    r, n = go('--title-option', 'good=on', '--title-option', 'reloc=on')
    order = [r.stdout.find(x) for x in ('[title] ', '[option] SHA-256 of 4 module(s), ', '[option] good=on: applied, 3 write(s)',
                                        '[option] reloc=on: not applied: relocation: ', '[reloc] ', '[ok] loaded')]
    need('two options: after the load, before the relocations', r.returncode == 0 and -1 not in order and
         order == sorted(order) and n > 0, r)
    print(''.join(f'    {x}\n' for x in r.stdout.splitlines() if x.startswith('[option]')), end='')
    r = subprocess.run([program, '--load-only', '--title-option', 'good=on', os.path.join(folder, 'title')],
                       capture_output=True, text=True, timeout=60)
    need("the program's own folder: no file for the made-up title",
         r.returncode == 0 and '[option] good=on: not applied: there is no option file for PPSA00000' in r.stdout, r)
    r = subprocess.run([program, '--coverage', '--title-option', 'good=on', os.path.join(folder, 'title')],
                       capture_output=True, text=True, timeout=60)
    need('--coverage takes no option', r.returncode == 1 and 'usage' in r.stderr, r)
    r = subprocess.run([program, '--coverage', '--title-option-dir', files, os.path.join(folder, 'title')],
                       capture_output=True, text=True, timeout=60)
    need('--coverage takes no folder of option files', r.returncode == 1 and 'usage' in r.stderr, r)
    # a title the load check refuses (another magic): main's exit 3 repeats the lines, after the check's
    eboot = bytearray(MODULES['eboot.bin'])
    eboot[0x8088] ^= 0xff
    make_title(folder, 'refused', TITLE, dict(MODULES, **{'eboot.bin': bytes(eboot)}))
    r = subprocess.run([program, '--load-only', '--title-option-dir', files, '--title-option', 'good=on',
                        os.path.join(folder, 'refused')], capture_output=True, text=True, timeout=60)
    line = '[option] good=on: ' + NOT_TESTED + 'eboot.bin: '
    need("exit 3: the option's line again at the end", r.returncode == 3 and r.stdout.count(line) == 2 and
         r.stdout.rfind(line) > r.stdout.find('[fail] 1 check(s) failed') > 0, r)
    print(f'[option-load] ariel-run on the CPU: 6 runs, {bad} bad')
    return bad


BIG_OPTIONS, BIG_WRITES, BIG_LIMIT = 5000, 20, 10       # seconds, loose


def big(program, runner, folder):
    """5000 options of 20 writes, all on the command line, in a module with 200000 relocations."""
    first, step = 0x5000, 16
    size = first - 0x4000 + 2 * step * BIG_OPTIONS * BIG_WRITES
    module = make_module(9, True, size, [first + step * k + 8 for k in range(2 * BIG_OPTIONS * BIG_WRITES)])
    options = [option(f'patch-{i}', *(w(first + step * (i * BIG_WRITES + k), 'a5a5') for k in range(BIG_WRITES)))
               for i in range(BIG_OPTIONS)]
    options[7]['writes'][3]['at'] = hex(first + 8)                              # a relocation
    options[-1]['writes'][0]['at'] = options[1]['writes'][5]['at']              # two options on one byte
    left = {7: 'relocation', 1: 'options-overlap', BIG_OPTIONS - 1: 'options-overlap'}
    make_title(folder, 'big', TITLE, {'eboot.bin': module})
    os.mkdir(os.path.join(folder, 'big-files'))
    path = os.path.join(folder, 'big-files', TITLE + '.json')
    with open(path, 'w') as f:
        json.dump(tree(options, {'eboot.bin': hashlib.sha256(module).hexdigest()}), f, separators=(',', ':'))
    plain = make_module(9, True, size, [])      # the data as the file has it
    changed = sum(plain[0x4000 + int(x['at'], 16) + b] != 0xa5 for i, o in enumerate(options) if i not in left
                  for x in o['writes'] for b in range(2))
    args = [f'patch-{i}=on' for i in range(BIG_OPTIONS)]
    want = [f'[option] patch-{i}=on: ' + (f'not applied: {left[i]}: ' if i in left else f'applied, {BIG_WRITES} write(s); ')
            for i in range(BIG_OPTIONS)]
    folders = os.path.join(folder, 'big-files'), os.path.join(folder, 'big')
    bad = 0
    for what, command in (
            ('test_option_load', [program, '--count', *folders, *args]),
            ('ariel-run', [runner, '--load-only', '--title-option-dir', folders[0], *(x for a in args for x in ('--title-option', a)),
                           folders[1]])):
        t0 = time.monotonic()
        r = subprocess.run(command, capture_output=True, text=True, timeout=60)
        took = time.monotonic() - t0
        out, _, note = r.stdout.partition('note:\n')
        lines = [x for x in out.splitlines() if x.startswith('[option] patch-')]
        ok = r.returncode == 0 and len(lines) == len(want) and all(x.startswith(y) for x, y in zip(lines, want))
        if what == 'test_option_load':
            ok = ok and note.splitlines() == lines and f'changed eboot.bin {changed}\n' in out and '\nlost 0\n' in out
        ok = ok and took < BIG_LIMIT
        bad += not ok
        print(f"{'' if ok else '[bad] '}[option-load] {what}: {BIG_OPTIONS} options of {BIG_WRITES} writes, {os.path.getsize(path)} bytes, "
              f"{2 * BIG_OPTIONS * BIG_WRITES} relocations: {took:.2f} s in all (at most {BIG_LIMIT}), a line for each"
              f"{'' if ok else f'; exit {r.returncode}, {len(lines)} lines {r.stdout[-300:]} {r.stderr[-300:]}'}")
    return bad


def main(argv):
    mutant = int(argv[1]) if argv[:1] == ['--mutant'] else 0
    program = os.path.abspath(argv[2 if mutant else 0])
    with tempfile.TemporaryDirectory(prefix='option-load-') as folder:
        make(folder)
        failed = {}
        for name in CASES:
            why = run_case(program, folder, name)
            if why:
                failed[name] = why
        if mutant:
            failed.update(strangers(program, folder))
            if set(failed) != MUTANTS[mutant]:
                print(f'[bad] option_load.c mutation {mutant}: fails {sorted(failed)}, wanted {sorted(MUTANTS[mutant])}')
                return 1
            name = sorted(failed)[0]
            print(f'[option-load] mutation {mutant}: fails {len(failed)} cases, all its own ({name}: {failed[name][:120]})')
            return 0
        for name, why in failed.items():
            print(f'[bad] {name}: {why}')
        print(f'[option-load] {len(CASES)} loads compared byte for byte with the plain one, {len(failed)} bad')
        runner = os.path.abspath(argv[1])
        return 1 if len(failed) + checker(folder) + checker_games(folder) + ariel_run(runner, folder) + answers(program, runner, folder) + big(program, runner, folder) else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

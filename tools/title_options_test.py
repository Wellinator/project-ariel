#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Test of the option files' two readers: system/loader/option_file.c and tools/title_options.py.

  title_options_test.py PROGRAM             PROGRAM: system/test_title_options
  title_options_test.py --mutant N PROGRAM  built with TITLE_OPTIONS_MUTATION N: exactly the cases of
                                            MUTANTS[N] must fail

Each case is a made-up file, made here from a good one; what it must give is written by hand: the name of
the refusal, or lines of the output (all the writes of every pick). Both readers must give that,
and the same output line by line. Then the checker's own part (a made-up title's folder, migrate) and the
files that ship (system/title-options/), without the title. Titles' ids and hashes here are made up.

Two more: made-up small files with writes, ranges and versions at random, judged here by comparing each with each; and
a file of 5000 options with 20 writes each, all chosen, and one of 40000 versions with one eboot.bin, within a time
that such a comparison passes many times."""
import copy
import glob
import hashlib
import io
import json
import os
import random
import re
import struct
import subprocess
import sys
import tempfile
import time
import types
from contextlib import redirect_stdout
from fnmatch import fnmatchcase

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.dont_write_bytecode = True
import title_option_load_test as loader  # noqa: E402
import title_options as t  # noqa: E402

SHIPPED = os.path.join(HERE, '..', 'system', 'title-options')
H1, H2, H3 = '1' * 64, '2' * 64, '3' * 64


def option(oid='size', at=0x100, **more):
    o = {'id': oid, 'name': 'Size', 'about': 'Fewer pixels.', 'kind': 'speed', 'applies': 'start',
         'default': 'original',
         'choices': [{'id': 'original', 'name': 'Original', 'set': None},
                     {'id': 'small', 'name': 'Small', 'was': ['tiny'], 'set': {'w': 1920, 'h': 1080}}],
         'writes': [{'module': 'eboot.bin', 'at': hex(at), 'bytes': '00fF'},
                    {'module': 'eboot.bin', 'at': hex(at + 2), 'value': 'w', 'as': 'u32'},
                    {'module': 'eboot.bin', 'at': hex(at + 6), 'value': 'h', 'as': 'u16'}]}
    o.update(more)
    return o


def scale(**more):
    o = option('scale', 0x200, default=100, range={'min': 50, 'max': 100, 'step': 25},
               writes=[{'module': 'eboot.bin', 'at': '0x200', 'as': 'u16',
                        'value': {'of': 2160, 'percent': True, 'multiple': 16}}])
    del o['choices']
    o.update(more)
    return o


def live(**more):
    o = option('blur', 0x300, applies='live', kind='picture',
               choices=[{'id': 'on', 'name': 'On', 'set': None}, {'id': 'off', 'name': 'Off', 'set': {}}],
               default='on', writes=[{'module': 'eboot.bin', 'at': '0x300', 'bytes': '00000000'}])
    o.update(more)
    return o


def base(*options):
    return {'format': 1, 'revision': 3, 'title': 'PPSA00000',
            'versions': [{'modules': {'eboot.bin': H1}, 'options': list(options) or [option()]}]}


CASES = []      # (name, text, expected, questions)


def case(name, tree, expected, *questions):
    text = tree if isinstance(tree, bytes) else json.dumps(tree).encode()
    CASES.append((name, text, expected, questions))


def edit(where, value, tree=None):
    """The good file with one member set (value) or removed (KeyError)."""
    tree = copy.deepcopy(tree or base())
    at = tree
    for k in where[:-1]:
        at = at[k]
    if value is KeyError:
        del at[where[-1]]
    else:
        at[where[-1]] = value
    return tree


V = ('versions', 0)
O = V + ('options', 0)
C = O + ('choices', 1)
W = O + ('writes', 1)


def with_was(i, was):
    o = option()
    o['choices'][i]['was'] = was
    return base(o)


def typed(kind, number):
    """One value of one type, its number written as given."""
    o = option(writes=[{'module': 'eboot.bin', 'at': '0x100', 'value': 'w', 'as': kind}])
    return json.dumps(base(o)).replace('1920', number).encode()


def ranged(kind, value, **more):
    return base(scale(writes=[{'module': 'eboot.bin', 'at': '0x200', 'as': kind, 'value': value}], **more))


def good_cases():
    text = json.dumps(base())
    small = 'v0 size speed start small: eboot.bin@100=00ff eboot.bin@102=80070000 eboot.bin@106=3804'
    case('good', base(), ['ok PPSA00000 r3', 'v0 size speed start original: none', small])
    case('all-keys', edit(('notes',), 'x', edit(V + ('notes',), 'x', edit(O + ('notes',), 'x', edit(
        C + ('notes',), 'x', edit(W + ('notes',), 'x', edit(
            O + ('tested',), {'date': '2026-12-27', 'ariel': '0.0.0'})))))), [small])
    case('escaped-name', edit(O + ('name',), 'Resolu\u00e7\u00e3o'), [small])
    case('u8', typed('u8', '255'), ['v0 size speed start small: eboot.bin@100=ff'])
    case('u16', typed('u16', '65535'), ['v0 size speed start small: eboot.bin@100=ffff'])
    case('u32', typed('u32', '4294967295'), ['v0 size speed start small: eboot.bin@100=ffffffff'])
    case('f32', typed('f32', '-0.75'), ['v0 size speed start small: eboot.bin@100=000040bf'])
    case('f32-exponent', typed('f32', '1.5e1'), ['v0 size speed start small: eboot.bin@100=00007041'])
    case('f32-zero', typed('f32', '0.0e5'), ['v0 size speed start small: eboot.bin@100=00000000'])
    # 2160 * 75 % = 1620 = 101.25 * 16: 1616; 2160 * 50 % = 1080 = 67.5 * 16: a half up, 1088
    case('range', base(scale()), ['v0 scale speed start 50: eboot.bin@200=4004',
                                  'v0 scale speed start 75: eboot.bin@200=5006', 'v0 scale speed start 100: none'])
    case('range-f32', ranged('f32', {'of': 1, 'percent': True}), ['v0 scale speed start 75: eboot.bin@200=0000403f'])
    case('range-f32-multiple', ranged('f32', {'of': 3, 'multiple': 100}),       # 225: 200
         ['v0 scale speed start 75: eboot.bin@200=00004843'])
    case('range-plain', ranged('u32', {'of': 3}), ['v0 scale speed start 75: eboot.bin@200=e1000000'])
    case('range-whole', ranged('u8', {'of': 3, 'percent': True}),               # 2.25 and 1.5: 2 and 2
         ['v0 scale speed start 50: eboot.bin@200=02', 'v0 scale speed start 75: eboot.bin@200=02'])
    case('live', base(live()), ['v0 blur picture live off: eboot.bin@300=00000000', 'v0 blur picture live on: none'])

    eboot = f'hash eboot.bin {H1}', 'range eboot.bin 0x0 0x1000 -x', 'range eboot.bin 0x2000 0x1000 w-'
    two = base()
    two['versions'].append({'modules': {'eboot.bin': H2, 'sce_module/a.prx': H3}, 'options': [option(at=0x800)]})
    case('version-second', two, ['version 1', 'writes: eboot.bin@800=00ff eboot.bin@802=80070000 eboot.bin@806=3804'],
         f'hash eboot.bin {H2}', f'hash sce_module/a.prx {H3}', 'range eboot.bin 0x0 0x1000 -x', 'use size small')
    case('version-half', two, ['version none'], f'hash eboot.bin {H2}', 'use size small')
    case('version-other', base(), ['version none'], f'hash eboot.bin {H2}', *eboot[1:], 'use size small')
    case('choice', base(), ['size small: pick 1', 'writes: eboot.bin@100=00ff eboot.bin@102=80070000 eboot.bin@106=3804'],
         *eboot, 'use size small')
    case('choice-default', base(), ['size original: pick 0', 'writes: none'], *eboot, 'use size original')
    case('choice-gone', base(), ['size huge: no choice, the default', 'writes: none'], *eboot, 'use size huge')
    case('option-gone', base(), ['other: no option', 'writes: none'], *eboot, 'use other small')
    case('was', base(option(was=['old-size'])),
         ['size tiny: pick 1', 'writes: eboot.bin@100=00ff eboot.bin@102=80070000 eboot.bin@106=3804'],
         *eboot, 'use old-size tiny')
    case('range-choice', base(scale()), ['scale 75: pick 75', 'writes: eboot.bin@200=5006'], *eboot, 'use scale 75')
    for bad in ('74', '075', '125', '75x', '4294967371'):
        case(f'range-choice-{bad}', base(scale()), [f'scale {bad}: no choice, the default', 'writes: none'],
             *eboot, f'use scale {bad}')

    # one option left out, the others whole
    case('outside-gap', base(option(at=0xffd), scale()), ['left out size: outside-module', 'writes: eboot.bin@200=5006'],
         *eboot, 'use size small', 'use scale 75')
    case('outside-other-module', base(option()), ['left out size: outside-module', 'writes: none'],
         f'hash eboot.bin {H1}', 'range other.prx 0x0 0x1000 wx', 'use size small')
    case('inside-to-the-end', base(option(at=0xff8)), ['writes: eboot.bin@ff8=00ff eboot.bin@ffa=80070000 eboot.bin@ffe=3804'],
         *eboot, 'use size small')
    case('outside-default', base(option(at=0x9000)), ['writes: none'], *eboot, 'use size original')
    case('live-code', base(live()), ['left out blur: live-segment', 'writes: none'], *eboot, 'use blur off')
    case('live-code-writable', base(live()), ['left out blur: live-segment', 'writes: none'],
         eboot[0], 'range eboot.bin 0x0 0x1000 wx', 'use blur off')
    case('live-read-only', base(live()), ['left out blur: live-segment', 'writes: none'],
         eboot[0], 'range eboot.bin 0x0 0x1000 --', 'use blur off')
    for why in ('relocation', 'loader-table'):
        for name, at, left in (('first', 0x107, True), ('last', 0x0f9, True), ('before', 0x0f8, False), ('after', 0x108, False)):
            case(f'closed-{why}-{name}', base(), [f'left out size: {why}', 'writes: none'] if left else ['size small: pick 1'] + [
                 'writes: eboot.bin@100=00ff eboot.bin@102=80070000 eboot.bin@106=3804'],
                 *eboot, f'closed eboot.bin {at:#x} 0x8 {why}', 'use size small')
    case('closed-late-module', base(option(), scale()), ['left out size: late-module', 'left out scale: late-module', 'writes: none'],
         *eboot, 'closed eboot.bin 0x0 0xffffffffffffffff late-module', 'use size small', 'use scale 75')
    case('closed-default', base(), ['writes: none'], *eboot, 'closed eboot.bin 0x100 0x8 relocation', 'use size original')
    case('closed-other-module', base(), ['writes: eboot.bin@100=00ff eboot.bin@102=80070000 eboot.bin@106=3804'],
         *eboot, 'closed other.prx 0x100 0x8 relocation', 'use size small')
    data = live(writes=[{'module': 'eboot.bin', 'at': '0x2004', 'bytes': '01020304'}])
    case('live-data', base(data), ['writes: eboot.bin@2004=01020304'], *eboot, 'use blur off')
    case('options-overlap', base(option(), option('other', 0x107), option('third', 0x400)),
         ['left out size: options-overlap', 'left out other: options-overlap',
          'writes: eboot.bin@400=00ff eboot.bin@402=80070000 eboot.bin@406=3804'],
         *eboot, 'use size small', 'use other small', 'use third small')
    case('options-overlap-one-off', base(option(), option('other', 0x107)),
         ['writes: eboot.bin@107=00ff eboot.bin@109=80070000 eboot.bin@10d=3804'],
         *eboot, 'use size original', 'use other small')
    case('options-touching', base(option(), option('other', 0x108)),
         ['writes: eboot.bin@100=00ff eboot.bin@102=80070000 eboot.bin@106=3804 '
          'eboot.bin@108=00ff eboot.bin@10a=80070000 eboot.bin@10e=3804'], *eboot, 'use size small', 'use other small')
    case('pick', base(), ['left out size: pick', 'writes: none'], *eboot, 'raw size 2')
    case('pick-range', base(scale()), ['left out scale: pick', 'writes: none'], *eboot, 'raw scale 60')
    case('spaces', text.replace(', ', ' ,\r\n\t').encode(), [small])


def game_file(entry, one=None, **more):
    """The good file for these versions of the title: of its entry, of its option."""
    tree = base(option(**({} if one is None else {'game': one})))
    if entry is not None:
        tree['versions'][0]['game'] = entry
    tree['versions'][0].update(more)
    return tree


def game_cases():
    """"game", the sets of modules, "category"."""
    taken = 'size small: pick 1'
    ask = f'hash eboot.bin {H1}', 'range eboot.bin 0x0 0x1000 -x'

    def at(name, tree, version, ok, *want):
        left = 'left out all: game-version' if 'game' in tree['versions'][0] else 'left out size: game-version'
        case(f'game-{name}', tree, [*want, taken if ok else left], *ask, f'game {version}', 'use size small')

    at('one', game_file(['1.6']), '01.006.000', True, 'v0 game 1006000-1006000')
    at('one-zeros', game_file(['01.006.000']), '01.006.000', True, 'v0 game 1006000-1006000')
    at('one-patch', game_file(['1.6']), '01.006.001', False)
    at('one-is-not-tenths', game_file(['1.6']), '01.600.000', False)
    at('major', game_file(['2']), '02.000.000', True, 'v0 game 2000000-2000000')
    at('zero', game_file(['0.0.0']), '00.000.000', True, 'v0 game 0-0')
    at('last', game_file(['99.999.999']), '99.999.999', True)
    ends = game_file(['1.13 - 2.0'])
    at('end-first', ends, '01.013.000', True, 'v0 game 1013000-2000000')
    at('end-last', ends, '02.000.000', True)
    at('end-before', ends, '01.012.999', False)
    at('end-after', ends, '02.000.001', False)          # "2.0" is 2.0.0 at a range's end too
    at('end-inside', ends, '01.999.999', True)
    at('any', game_file(['1.2.x']), '01.002.500', True, 'v0 game 1002000-1002999')
    at('any-first', game_file(['1.2.x']), '01.002.000', True)
    at('any-last', game_file(['1.2.x']), '01.002.999', True)
    at('any-after', game_file(['1.2.x']), '01.003.000', False)
    at('any-minor', game_file(['1.x']), '01.200.000', True, 'v0 game 1000000-1999999')
    at('text-inside', game_file(['1.2 - 1.12']), '01.006.000', True)            # as text 1.12 is before 1.2 and 1.6
    at('text-outside', game_file(['1.1 - 1.2']), '01.012.000', False)           # as text 1.12 is between them
    at('list', game_file(['1.6', '1.13 - 2.0', '1.2.x', '1.0']), '01.002.007', True,
       'v0 game 1000000-1000000 1002000-1002999 1006000-1006000 1013000-2000000')
    at('list-gap', game_file(['1.6', '1.13 - 2.0', '1.2.x', '1.0']), '01.007.000', False)
    at('joined', game_file(['1.3 - 1.4', '1.2.x']), '01.003.000', True, 'v0 game 1002000-1004000')
    at('option', game_file(None, ['1.6']), '01.006.000', True, 'v0 size game 1006000-1006000')
    at('option-other', game_file(None, ['1.6']), '01.007.000', False)
    at('not-given', game_file(None), '07.000.000', True)
    at('not-given-none', game_file(None), 'none', True)
    for i, v in enumerate(('none', '1.6', '01.006', '01.006.0000', '1.006.0000', '01.006.00x', '01-006-000', '001.06.000')):
        at(f'version-bad-{i}', game_file(['1.x', '0.x']), v, False)
    two = base(option(game=['1.0']), option('other', 0x400, game=['1.2 - 1.4', '1.1.5']), option('third', 0x800))
    two['versions'][0]['game'] = ['1.0 - 1.1.999', '1.2 - 2.0']
    case('game-narrow', two, ['v0 game 1000000-2000000', 'left out size: game-version', 'other small: pick 1', 'third small: pick 1',
         'writes: eboot.bin@400=00ff eboot.bin@402=80070000 eboot.bin@406=3804 '
         'eboot.bin@800=00ff eboot.bin@802=80070000 eboot.bin@806=3804'],
         *ask, 'game 01.002.000', 'use size small', 'use other small', 'use third small')
    case('game-same-byte', base(option(game=['1.0']), option('other', game=['1.1'])),   # never active together
         ['left out size: game-version', 'other small: pick 1', 'writes: eboot.bin@100=00ff eboot.bin@102=80070000 eboot.bin@106=3804'],
         *ask, 'game 01.001.000', 'use size small', 'use other small')
    case('hash-not-game', game_file(['1.6']), ['version none'], f'hash eboot.bin {H2}', ask[1], 'game 01.006.000', 'use size small')

    for i, x in enumerate(('', 'x', 'x.1', '1.', '.1', '1.2.', '1.2.3.4', '1.2.3.x', '1.x.x', '1.x.3', '1.X', '1.*', '100', '1.1000',
                           '1.2.1000', 'v1.2', '1.2 ', ' 1.2', '1,2', '1.2-1.3', '1.2 -1.3', '1.2  - 1.3', '1.2 - ', ' - 1.2',
                           '1.2 - 1.3 - 1.4', '1.2.x - 1.4', '1.2 - 1.4.x', '-1', '1.2\0', '\u0661.2', '1.2\n')):
        case(f'game-bad-{i}', game_file([x]), 'game')
    case('game-bad-option', game_file(None, ['1.2', 'all']), 'game')
    for i, x in enumerate(('2.0 - 1.13', '1.12 - 1.2', '1.2 - 1.2', '1.2 - 1.2.0')):
        case(f'game-range-{i}', game_file([x]), 'game-range')
    for i, x in enumerate((['1.2', '1.2'], ['1.2', '01.002.000'], ['1.0 - 2.0', '1.5'], ['1.5', '1.0 - 2.0'], ['1.x', '1.2.x'],
                           ['1.0 - 1.5', '1.5 - 2.0'], ['1.0 - 1.5', '1.3 - 2.0'], ['1.2.x', '1.0', '1.2.999'])):
        case(f'game-overlap-{i}', game_file(x), 'game-overlap')
    case('game-overlap-option', game_file(None, ['1.2', '1.2']), 'game-overlap')
    for i, x in enumerate((['2.0'], ['1.0 - 1.6'], ['0.9 - 1.0'], ['1.x'], ['1.0', '1.5.1'], ['0.1'])):
        case(f'game-outside-{i}', game_file(['1.0 - 1.5'], x), 'game-outside')
    case('game-empty', game_file([]), 'count')
    case('game-empty-option', game_file(None, []), 'count')
    case('game-type', game_file('1.2'), 'wrong-type')
    case('game-type-item', game_file([1.2]), 'wrong-type')
    case('game-type-null', edit(V + ('game',), None), 'wrong-type')

    # several executables for one entry
    small = 'writes: eboot.bin@100=00ff eboot.bin@102=80070000 eboot.bin@106=3804'
    sets = edit(V + ('modules',), [{'eboot.bin': H1, 'a.prx': H1}, {'a.prx': H2, 'eboot.bin': H1}, {'eboot.bin': H3}])
    for name, have, want in (('first', (H1, H1), ['version 0', small]), ('second', (H1, H2), ['version 0', small]),
                             ('third', (H3, H1), ['version 0', small]), ('mixed', (H2, H2), ['version none']),
                             ('half', (H1, H3), ['version none'])):
        case(f'sets-{name}', sets, want, f'hash eboot.bin {have[0]}', f'hash a.prx {have[1]}', ask[1], 'use size small')
    case('sets-one', edit(V + ('modules',), [{'eboot.bin': H1}]), ['version 0', small], *ask, 'use size small')
    case('sets-none', edit(V + ('modules',), []), 'count')
    case('sets-empty', edit(V + ('modules',), [{'eboot.bin': H1}, {}]), 'count')
    case('sets-type', edit(V + ('modules',), [{'eboot.bin': H1}, H2]), 'wrong-type')
    case('sets-hash', edit(V + ('modules',), [{'eboot.bin': H1}, {'eboot.bin': '2'}]), 'hash')
    prx = option(writes=[{'module': 'a.prx', 'at': '0x0', 'bytes': '00'}])
    case('sets-module-not-in-all', edit(V + ('options',), [prx], sets), 'module-unknown')
    case('sets-module-in-all', edit(V + ('options',), [prx], edit(V + ('modules',), sets['versions'][0]['modules'][:2])),
         ['v0 size speed start small: a.prx@0=00'])
    case('version-duplicate-set-twice', edit(V + ('modules',), [{'eboot.bin': H1}, {'eboot.bin': H1}]), 'version-duplicate')
    case('version-duplicate-set-inside', edit(V + ('modules',), [{'eboot.bin': H1}, {'eboot.bin': H1, 'a.prx': H1}]),
         'version-duplicate')
    other = {'modules': [{'eboot.bin': H2}, {'eboot.bin': H1, 'a.prx': H2}], 'options': [option()]}
    case('version-duplicate-second-sets', edit(('versions',), sets['versions'] + [other]), 'version-duplicate')
    # "game" does not tell two entries with one executable apart
    case('version-duplicate-other-game', edit(('versions',), [dict(base()['versions'][0], game=[g]) for g in ('1.0', '1.1')]),
         'version-duplicate')

    case('category', edit(O + ('category',), 'Shadows'), ['v0 size category Shadows'])
    case('category-most', edit(O + ('category',), 'x' * 63), ['v0 size category ' + 'x' * 63])
    case('category-order', base(option(category='B'), option('two', 0x400), option('three', 0x800, category='A')),
         ['v0 size category B', 'v0 three category A'])
    case('category-long', edit(O + ('category',), 'x' * 64), 'text')
    case('category-empty', edit(O + ('category',), ''), 'text')
    case('category-line', edit(O + ('category',), 'a\nb'), 'text')
    case('category-type', edit(O + ('category',), ['Shadows']), 'wrong-type')
    case('category-null', edit(O + ('category',), None), 'wrong-type')
    case('unknown-key-category-version', edit(V + ('category',), 'Shadows'), 'unknown-key')


def bad_cases():
    text = json.dumps(base())
    case('size-empty', b'', 'size')
    case('size-over', text.encode() + b' ' * (t.MAX_FILE + 1 - len(text)), 'size')
    case('size-most', text.encode() + b' ' * (t.MAX_FILE - len(text)), ['ok PPSA00000 r3'])
    case('ascii', text.replace('Fewer', 'F\u00e9wer').encode(), 'ascii')
    case('ascii-bom', b'\xef\xbb\xbf' + text.encode(), 'ascii')
    case('json-cut', text[:-1].encode(), 'json')
    case('json-after', text.encode() + b'x', 'json')
    case('json-comma', text.replace('}]', '},]').encode(), 'json')
    case('json-nan', typed('f32', 'NaN'), 'json')
    case('json-zero', typed('u32', '01920'), 'json')
    case('json-surrogate', text.replace('Fewer', '\\ud800').encode(), 'json')
    case('json-deep', b'[' * 32 + b'1' + b']' * 32, 'json')
    case('json-deepest', b'[' * 31 + b'1' + b']' * 31, 'wrong-type')
    case('json-very-deep', b'[' * 60000, 'json')
    case('duplicate-key', text.replace('"revision": 3', '"revision": 3, "revision": 4').encode(), 'duplicate-key')
    case('duplicate-key-module', text.replace('"eboot.bin": "', f'"eboot.bin": "{H2}", "eboot.bin": "').encode(),
         'duplicate-key')
    case('duplicate-key-escaped', text.replace('"revision": 3', '"revision": 3, "revisio\\u006e": 4').encode(),
         'duplicate-key')
    case('format-newer', edit(('format',), 2), 'format')
    case('format-newer-other-keys', edit(('later',), 1, edit(('format',), 2)), 'format')
    case('format-zero', edit(('format',), 0), 'format')
    case('format-fraction', text.replace('"format": 1', '"format": 1.0').encode(), 'format')
    case('format-text', edit(('format',), '1'), 'wrong-type')
    case('format-missing', edit(('format',), KeyError), 'missing-key')

    objects = {'file': (), 'version': V, 'option': O, 'choice': C, 'write': W}
    for name, where in objects.items():
        case(f'unknown-key-{name}', edit(where + ('extra',), 1), 'unknown-key')
        case(f'notes-type-{name}', edit(where + ('notes',), 1), 'wrong-type')
        if where:
            case(f'not-an-object-{name}', edit(where, []), 'wrong-type')
    case('unknown-operation', edit(W + ('add',), 4), 'unknown-key')
    case('unknown-key-range', edit(O + ('range', 'extra'), 1, base(scale())), 'unknown-key')
    case('unknown-key-product', edit(O + ('writes', 0, 'value', 'plus'), 1, base(scale())), 'unknown-key')
    case('unknown-key-tested', edit(O + ('tested',), {'date': 'x', 'ariel': 'x', 'by': 'x'}), 'unknown-key')
    for where in (('revision',), ('title',), ('versions',), V + ('modules',), V + ('options',), O + ('id',), O + ('name',),
                  O + ('about',), O + ('kind',), O + ('applies',), O + ('default',), O + ('writes',), C + ('id',),
                  C + ('name',), C + ('set',), W + ('module',), W + ('at',)):
        case('missing-' + '-'.join(map(str, where)), edit(where, KeyError), 'missing-key')
        case('type-' + '-'.join(map(str, where)), edit(where, True), 'wrong-type')
    for k in ('min', 'max', 'step'):
        case(f'missing-range-{k}', edit(O + ('range', k), KeyError, base(scale())), 'missing-key')
    case('missing-of', ranged('u32', {'percent': True}), 'missing-key')
    case('missing-tested', edit(O + ('tested',), {'date': 'x'}), 'missing-key')

    case('text-empty', edit(O + ('name',), ''), 'text')
    case('text-control', edit(O + ('about',), 'a\nb'), 'text')
    case('text-nul', edit(O + ('about',), 'a\0b'), 'text')
    case('text-name-long', edit(O + ('name',), 'x' * 64), 'text')
    case('text-name-most', edit(O + ('name',), 'x' * 63), ['ok PPSA00000 r3'])
    case('text-name-bytes', edit(O + ('name',), '\u00e7' * 32), 'text')
    case('text-long', edit(O + ('about',), 'x' * 1024), 'text')

    case('count-versions-none', edit(('versions',), []), 'count')
    many = [{'modules': {'eboot.bin': '%064x' % i}, 'options': [option()]} for i in range(300)]
    case('many-versions', edit(('versions',), many), ['v0 size speed start original: none', 'v299 size speed start original: none'])
    case('version-duplicate-far', edit(('versions',), many + many[:1]), 'version-duplicate')
    case('version-duplicate-other-module', edit(('versions',), many + [{'modules': {'a.prx': H1}, 'options': [
        option(writes=[{'module': 'a.prx', 'at': '0x0', 'bytes': '00'}])]}]),
         'version-duplicate')
    case('count-modules-none', edit(V + ('modules',), {}), 'count')
    case('count-modules', edit(V + ('modules',), {f'm{i}': H1 for i in range(9)}), 'count')
    case('count-options-none', edit(V + ('options',), []), 'count')
    many = [option(f'o{i}', 0x100 * i) for i in range(300)]
    case('many-options', base(*many), ['v0 o299 speed start small: eboot.bin@12b00=00ff eboot.bin@12b02=80070000 eboot.bin@12b06=3804'])
    case('duplicate-option-far', base(*many, option('last', 0x100 * 300, was=['o0'])), 'duplicate-id')
    case('count-choices-one', edit(O + ('choices',), option()['choices'][:1]), 'count')
    case('count-choices', edit(O + ('choices',), option()['choices'] + [
        {'id': f'c{i}', 'name': 'x', 'set': None} for i in range(31)]), 'count')
    case('count-writes-none', edit(O + ('writes',), []), 'count')
    many = [{'module': 'eboot.bin', 'at': hex(2 * i), 'bytes': '0000'} for i in range(300)]
    case('many-writes', edit(O + ('writes',), many), ['ok PPSA00000 r3'])
    case('overlap-far', edit(O + ('writes',), many + [{'module': 'eboot.bin', 'at': '0x1', 'bytes': '00'}]), 'overlap')
    case('count-values', edit(C + ('set',), {f'v{i}': 1 for i in range(17)}), 'count')
    case('count-was', with_was(1, [f'w{i}' for i in range(9)]), 'count')

    for name, r in (('zero', '0'), ('negative', '-1'), ('fraction', '1.5'), ('big', '4294967296')):
        case(f'revision-{name}', text.replace('"revision": 3', f'"revision": {r}').encode(), 'revision')
    for name, i in (('short', 'PPSA0000'), ('long', 'PPSA000000'), ('path', '../A00000'), ('lower', 'ppsa00000')):
        case(f'title-{name}', edit(('title',), i), 'title')
    for i, m in enumerate(('/eboot.bin', '../eboot.bin', 'a/../b', 'a//b', './a', 'a/', '', 'a b', 'a\0b', 'x' * 128)):
        case(f'module-path-{i}', edit(V + ('modules',), {m: H1}), 'module-path')
    for name, h in (('short', '1' * 63), ('upper', 'A' * 64), ('text', 'g' * 64)):
        case(f'hash-{name}', edit(V + ('modules', 'eboot.bin'), h), 'hash')
    case('hash-type', edit(V + ('modules', 'eboot.bin'), 1), 'wrong-type')
    one = base()['versions'][0]
    case('version-duplicate', edit(('versions',), [one, one]), 'version-duplicate')
    case('version-duplicate-more', edit(('versions',), [one, {'modules': {'eboot.bin': H1, 'a.prx': H2}, 'options': [option()]}]),
         'version-duplicate')

    for name, i in (('upper', 'Size'), ('space', 'a b'), ('underscore', 'flip_rate_cap'), ('long', 'x' * 32), ('nul', 'a\0')):
        case(f'id-option-{name}', edit(O + ('id',), i), 'text' if name == 'nul' else 'id')
    case('id-choice', edit(C + ('id',), 'a b'), 'id')
    case('id-was', with_was(1, ['a b']), 'id')
    case('count-was-first', with_was(1, ['a b'] + [f'w{i}' for i in range(8)]), 'count')
    case('id-was-type', with_was(1, [1]), 'wrong-type')
    case('id-value', edit(C + ('set',), {'w': 1, 'h': 1, 'W': 1}), 'id')
    case('duplicate-option', base(option(), option(at=0x400)), 'duplicate-id')
    case('duplicate-choice', edit(C + ('id',), 'original'), 'duplicate-id')
    case('was-is-an-option', base(option(), option('other', 0x400, was=['size'])), 'duplicate-id')
    case('was-is-a-later-option', base(option(was=['other']), option('other', 0x400)), 'duplicate-id')
    case('was-twice', base(option(was=['old']), option('other', 0x400, was=['old'])), 'duplicate-id')
    case('was-itself', base(option(was=['size'])), 'duplicate-id')
    case('was-is-a-choice', with_was(0, ['small']), 'duplicate-id')
    case('was-choice-twice', with_was(1, ['a', 'a']), 'duplicate-id')

    case('kind', edit(O + ('kind',), 'cheat'), 'kind')
    case('applies', edit(O + ('applies',), 'now'), 'applies')
    case('choices-and-range', edit(O + ('range',), {'min': 1, 'max': 2, 'step': 1}), 'choices-or-range')
    case('no-choices', edit(O + ('choices',), KeyError), 'choices-or-range')
    for name, r in (('back', (100, 50, 25)), ('one', (50, 50, 1)), ('step', (50, 100, 30)), ('step-zero', (50, 100, 0)),
                    ('fraction', (0.5, 1, 1)), ('negative', (-50, 100, 25)), ('big', (0, 100001, 100001)),
                    ('steps', (0, 256, 1))):
        case(f'range-{name}', base(scale(range=dict(zip(('min', 'max', 'step'), r)))), 'range')
    case('range-most-steps', ranged('u32', {'of': 1}, range={'min': 0, 'max': 255, 'step': 1}),
         ['v0 scale speed start 255: eboot.bin@200=ff000000', 'v0 scale speed start 0: eboot.bin@200=00000000'])
    case('default-unknown', edit(O + ('default',), 'huge'), 'default')
    case('default-was', edit(O + ('default',), 'tiny'), 'default')
    case('default-writes', edit(O + ('default',), 'small'), 'default')
    case('default-number', edit(O + ('default',), 0), 'default')
    case('default-range-between', base(scale(default=60)), 'default')
    case('default-range-outside', base(scale(default=125)), 'default')
    case('default-range-text', base(scale(default='100')), 'default')

    case('write-both', edit(W + ('bytes',), '00'), 'write-form')
    case('write-neither', edit(W + ('value',), KeyError, edit(W + ('as',), KeyError)), 'write-form')
    case('write-no-type', edit(W + ('as',), KeyError), 'write-form')
    case('write-bytes-typed', edit(O + ('writes', 0, 'as'), 'u8'), 'write-form')
    case('module-unknown', edit(W + ('module',), 'other.prx'), 'module-unknown')
    for i, a in enumerate(('1234', '0x', '0X12', '0x12g', '0x11112222333344445', '0xffffffffffffffff', '-0x1', '0x1 ')):
        case(f'at-{i}', edit(W + ('at',), a), 'at')
    for i, b in enumerate(('0', '0g', '00 00', '0x00', '00' * 65)):
        case(f'bytes-{i}', edit(O + ('writes', 0, 'bytes'), b), 'bytes')
    case('bytes-most', edit(O + ('writes',), [{'module': 'eboot.bin', 'at': '0x0', 'bytes': 'ab' * 64}]),
         ['v0 size speed start small: eboot.bin@0=' + 'ab' * 64])
    case('as', edit(W + ('as',), 'u64'), 'as')
    case('value-form-choice', edit(W + ('value',), {'of': 1}), 'value-form')
    case('value-form-range', ranged('u32', 'w'), 'value-form')
    for i, q in enumerate(({'of': 0}, {'of': 1.5}, {'of': 1, 'multiple': 0}, {'of': 1 << 32}, {'of': 1, 'multiple': 1 << 32})):
        case(f'product-{i}', ranged('u32', q), 'product')
    case('product-percent', ranged('u32', {'of': 1, 'percent': 1}), 'wrong-type')
    case('value-missing', edit(C + ('set',), {'w': 1}), 'value-missing')
    case('value-type', edit(C + ('set', 'w'), '1920'), 'wrong-type')
    for kind, n in (('u8', '256'), ('u16', '65536'), ('u32', '4294967296'), ('u32', '99999999999999999999999'),
                    ('u32', '-1'), ('u32', '1920.0'), ('u32', '1e3'), ('f32', '3.5e38'), ('f32', '1e999'), ('f32', '-1e999'),
                    ('f32', '1e-60'), ('f32', '1e-999')):
        case(f'value-fit-{kind}-{n}', typed(kind, n), 'value-fit')
    case('value-fit-range', ranged('u8', {'of': 5}), 'value-fit')
    # 50 * 1 to the nearest 1000: 0; a value that is 0 by itself is taken (range-most-steps)
    for kind in ('u32', 'f32'):
        case(f'product-zero-{kind}', ranged(kind, {'of': 1, 'multiple': 1000}), 'value-fit')
    case('overlap', edit(W + ('at',), '0x101'), 'overlap')
    case('overlap-inside', edit(O + ('writes', 2, 'at'), '0x103'), 'overlap')
    case('live-size', edit(O + ('writes', 0, 'bytes'), '000000', base(live())), 'live-size')
    case('live-size-8', edit(O + ('writes', 0, 'bytes'), '00' * 8, base(live())), 'live-size')
    case('live-align', edit(O + ('writes', 0, 'at'), '0x302', base(live())), 'live-align')


def make_self(magic=b'\x54\x14\xf5\xee', packed=False, missing=False):
    """A made-up module: code at 0x0 (0x100 bytes), data at 0x4000 (0x80 of 0x200 in the file)."""
    code, data = bytes(range(256)), bytes(range(128, 256))
    load = [(1, 5, 0x4000, 0, 0, 0x100, 0x100, 0x4000), (1, 6, 0x8000, 0x4000, 0x4000, 0x80, 0x200, 0x4000),
            (2, 6, 0, 0x4100, 0x4100, 0, 16, 8)]        # an empty dynamic section
    ehdr = b'\x7fELF\x02\x01\x01' + bytes(9) + struct.pack('<HHIQQQIHHHHHH', 0xfe10, 62, 1, 0, 64, 0, 0, 64, 56, len(load), 0, 0, 0)
    head = ehdr + b''.join(struct.pack('<IIQQQQQQ', *p) for p in load)
    if magic is None:
        return head.ljust(0x4000, b'\0') + code.ljust(0x4000, b'\0') + data
    # three entries: one without the bytes of a segment (no 0x800), then the data's, then the code's
    at = 32 + 3 * 32 + len(head)
    segs = [(0x110004, at, 4, 4), (0x100800 if not missing else 0x700800, at + 4, 0x80, 0x81 if packed else 0x80),
            (0x800, at + 4 + 0x80, 0x100, 0x100)]
    return (magic + bytes(20) + struct.pack('<H', 3) + bytes(6) + b''.join(struct.pack('<4Q', *s) for s in segs) + head +
            b'\xee' * 4 + data + code)


MODULES = {'self': (make_self(), True), 'self-ps4': (make_self(b'\x4f\x15\x3d\x1d'), True), 'elf': (make_self(None), True),
           'packed': (make_self(packed=True), False), 'missing': (make_self(missing=True), False),
           'short': (make_self()[:0x180], False), 'text': (b'x' * 200, False)}


def image_cases(folder):
    data = live(writes=[{'module': 'eboot.bin', 'at': '0x407c', 'bytes': '01020304'}])
    for name, (module, good) in MODULES.items():
        path = os.path.join(folder, name + '.mod').replace('\\', '/')
        with open(path, 'wb') as f:
            f.write(module)
        for what, o, use, want in (
                ('code', option(at=0xf8), 'size small', 'writes: eboot.bin@f8=00ff eboot.bin@fa=80070000 eboot.bin@fe=3804'),
                ('code-end', option(at=0xf9), 'size small', 'left out size: outside-module'),
                ('data', data, 'blur off', 'writes: eboot.bin@407c=01020304'),
                ('not-in-the-file', option(at=0x4080), 'size small', 'left out size: outside-module'),
                ('live-in-code', live(writes=[{'module': 'eboot.bin', 'at': '0x10', 'bytes': '00'}]), 'blur off',
                 'left out blur: live-segment')):
            case(f'image-{name}-{what}', base(o), [want if good else 'module refused'],
                 f'hash eboot.bin {H1}', f'image eboot.bin {path}', f'use {use}')


# ---- the two readers ----

def patches(ws):
    return ''.join(f' {m}@{at:x}={b.hex()}' for _, m, at, b in ws) or ' none'


def python_side(text, questions):
    try:
        f = t.parse(text)
    except t.Refused as e:
        return ['refused ' + e.name]
    out = [f"ok {f['title']} r{f['revision']}"]
    for i, v in enumerate(f['versions']):
        everywhere = [(m, 0, 1 << 64, True, False) for m in v['sets'][0]]
        if v['game']:
            out.append(f"v{i} game" + ''.join(f' {a}-{b}' for a, b in v['game']))
        for o in v['options']:
            if o['category']:
                out.append(f"v{i} {o['id']} category {o['category']}")
            if o['game']:
                out.append(f"v{i} {o['id']} game" + ''.join(f' {a}-{b}' for a, b in o['game']))
            for p in t.picks(o):
                name = p if o['range'] else o['choices'][p]['id']
                out.append(f"v{i} {o['id']} {o['kind']} {'live' if o['live'] else 'start'} {name}:" +
                           patches(t.chosen_writes([(o, p)], everywhere)[1]))
    have, ranges, closed, use, game = {}, [], [], [], None
    for q in questions:
        w = q.split(' ')
        if w[0] == 'hash':
            have[w[1]] = w[2]
        elif w[0] == 'game':
            game = t.game_number(w[1])
        elif w[0] == 'range':
            ranges.append((w[1], int(w[2], 16), int(w[3], 16), 'w' in w[4], 'x' in w[4]))
        elif w[0] == 'closed':
            closed.append((w[1], int(w[2], 16), int(w[3], 16), w[4]))
        elif w[0] == 'image':
            try:
                with open(w[2], 'rb') as h:
                    ranges += t.image_ranges(w[1], h.read())[0]
            except t.Refused:
                return out + ['module refused']
        else:
            use.append(w)
    if not questions:
        return out
    v = t.find_version(f, have)
    if not v:
        return out + ['version none']
    out.append(f"version {f['versions'].index(v)}")
    if not t.fits(v, None, game):
        return out + ['left out all: game-version']
    chosen = []
    for how, oid, stored in use:
        o = t.find_option(v, oid)
        if not o:
            out.append(f'{oid}: no option')
            continue
        if not t.fits(v, o, game):
            out.append(f"left out {o['id']}: game-version")
            continue
        p = int(stored) if how == 'raw' else t.find_pick(o, stored)
        if how == 'use':
            out.append(f"{o['id']} {stored}: " + ('no choice, the default' if p is None else f'pick {p}'))
        chosen.append((o, o['default'] if p is None else p))
    refused, ws = t.chosen_writes(chosen, ranges, closed)
    out += [f"left out {o['id']}: {r}" for (o, _), r in zip(chosen, refused) if r]
    return out + ['writes:' + patches(ws)]


def c_side(program, folder, cases, limit=60):
    listed = []
    for i, (_, text, _, questions) in enumerate(cases):
        name = os.path.join(folder, f'{i}.json').replace('\\', '/')
        with open(name, 'wb') as f:
            f.write(text)
        if questions:
            with open(name + '.ask', 'w', newline='\n') as f:
                f.write('\n'.join(questions + ('go',)) + '\n')
        listed.append(name + (f' {name}.ask' if questions else ''))
    with open(os.path.join(folder, 'list'), 'w', newline='\n') as f:
        f.write('\n'.join(listed) + '\n')
    r = subprocess.run([program, os.path.join(folder, 'list')], capture_output=True, text=True, timeout=limit)
    parts = [p.splitlines()[1:] for p in ('\n' + r.stdout).split('\n== ')[1:]]
    if r.returncode or len(parts) != len(cases):
        print(f'[bad] {program}: exit {r.returncode}, {len(parts)} of {len(cases)} cases\n{r.stderr[-2000:]}')
        sys.exit(1)
    return parts


def judge(expected, got):
    if isinstance(expected, str):
        return got == ['refused ' + expected]
    return all(e in got for e in expected)


# TITLE_OPTIONS_MUTATION -> the cases it breaks: a name or a pattern; ...: others too
MUTANTS = {
    1: ('unknown-*',),
    2: ('value-fit-u8-256', 'value-fit-u16-65536', 'value-fit-u32-4294967296', 'value-fit-range'),
    3: ('overlap*',),
    4: ('options-overlap',),
    5: ('was',),
    6: ('version-second', 'version-half', 'version-other', 'hash-not-game', 'sets-mixed', 'sets-half'),
    7: ('good', 'f32', 'range', ...),
    8: ('outside-gap', 'outside-other-module', 'image-self*-code-end', 'image-self*-not-in-the-file',
        'image-elf-code-end', 'image-elf-not-in-the-file'),
    9: ('live-code*', 'live-read-only', 'image-self*-live-in-code', 'image-elf-live-in-code'),
    10: ('format-newer*', 'format-zero', 'format-fraction'),
    11: ('live-align',),
    12: ('range', 'range-f32-multiple', 'range-whole', 'range-choice*', 'outside-gap', 'closed-late-module', 'pick-range'),
    13: ('duplicate-option*', 'duplicate-choice', 'was-*'),
    14: ('closed-*-first', 'closed-*-last', 'closed-late-module'),
    15: ('product-zero-*',),
    17: ('game-end-last', 'game-any-last'),
    18: ('game-end-first', 'game-any-first', 'game-narrow'),
    19: ('game-one-patch', 'game-one-is-not-tenths', 'game-end-before', 'game-end-after', 'game-any-after', 'game-text-outside',
         'game-list-gap', 'game-option-other', 'game-version-bad-*', 'game-narrow', 'game-same-byte'),
    20: ('game-text-inside', 'game-text-outside', ...),
    21: ('sets-second', 'sets-third'),
}


# the mutants the random files must see too
RANDOM_SEES = {3, 4, 6, 8, 9, 14, 21}


def meets(m, at, n, row):
    return m == row[0] and at < row[1] + row[2] and row[1] < at + n


def random_file(rnd):
    """A small file, its questions, and what both readers must give, each thing compared with each."""
    names, order = ('eboot.bin', 'a.prx', 'b.prx'), ('late-module', 'relocation', 'loader-table')
    versions = []
    for _ in range(rnd.choice((1, 1, 1, 2, 3, 5))):
        sets = [{m: str(rnd.randint(1, 4)) * 64 for m in rnd.sample(names, rnd.randint(1, 3))} for _ in range(rnd.choice((1, 1, 2)))]
        if not set(sets[0]).intersection(*sets):
            sets = sets[:1]
        mods = set(sets[0]).intersection(*sets)
        options = []
        for i in range(rnd.randint(1, 6)):
            on = rnd.random() < 0.3
            ws, at = [], rnd.randint(0, 60)
            for _ in range(rnd.randint(1, 4)):
                n = rnd.choice((1, 2, 4) if on else (1, 2, 3, 8, 20))
                at += -at % n if on else 0
                ws.append({'module': rnd.choice(sorted(mods)), 'at': hex(at), 'bytes': '%02x' % rnd.randint(0, 255) * n})
                at += rnd.choice((n, n, n, n + 3, n + 3, n + 9, n + 9, n + 40, n + 40, n - 1))
            rnd.shuffle(ws)
            options.append(live(id=f'o{i}', applies='live' if on else 'start', writes=ws))
        versions.append({'modules': sets if len(sets) > 1 or rnd.random() < 0.2 else sets[0], 'options': options})
    tree = dict(base(), versions=versions)

    def place(o):
        return [(w['module'], int(w['at'], 16), len(w['bytes']) // 2, w['bytes']) for w in o['writes']]
    if any(meets(*a[:3], b) for v in versions for o in v['options'] for i, a in enumerate(place(o)) for b in place(o)[:i]):
        return tree, 'overlap', ()
    sets = [(k, s) for k, v in enumerate(versions) for s in (v['modules'] if isinstance(v['modules'], list) else [v['modules']])]
    if any(all(s.get(m, h) == h for m, h in u.items()) for i, (_, s) in enumerate(sets) for _, u in sets[:i]):
        return tree, 'version-duplicate', ()
    k, modules = rnd.choice(sets)
    v = versions[k]
    segs = [(m, rnd.randint(0, 90), rnd.randint(1, 150), rnd.random() < 0.7, rnd.random() < 0.3) for m in names
            for _ in range(rnd.randint(1, 3))] + [(m, 0, 400, True, False) for m in names if rnd.random() < 0.6]
    shut = [(rnd.choice(names), rnd.randint(0, 200), rnd.choice((1, 8, 30)), rnd.choice(order)) for _ in range(rnd.randint(0, 8))]
    ask = [f'hash {m} {h}' for m, h in modules.items()]
    ask += [f"range {m} {at:#x} {n:#x} {'w' if w else '-'}{'x' if x else '-'}" for m, at, n, w, x in segs]
    ask += [f'closed {m} {at:#x} {n:#x} {why}' for m, at, n, why in shut]
    chosen = [(o['id'], o, rnd.random() < 0.8) for o in v['options']]
    ask += [f"use {i} {'off' if on else 'on'}" for i, _, on in chosen]
    left = {}
    for i, o, on in chosen:
        for m, at, n, _ in place(o) if on else ():
            why = next((c for c in order if any(s[3] == c and meets(m, at, n, s) for s in shut)), None)
            inside = [s for s in segs if s[0] == m and s[1] <= at and at + n <= s[1] + s[2]]
            if not why and not inside:
                why = 'outside-module'
            if not why and o['applies'] == 'live' and (any(s[4] and meets(m, at, n, s) for s in segs) or not any(s[3] for s in inside)):
                why = 'live-segment'
            if why:
                left[i] = why
                break
    fit = [(i, o) for i, o, on in chosen if on and i not in left]
    for i, o in fit:
        if any(meets(*a[:3], b) for j, q in fit if j != i for a in place(o) for b in place(q)):
            left[i] = 'options-overlap'
    out = [f'version {k}'] + [f"{i} {'off' if on else 'on'}: pick {int(on)}" for i, _, on in chosen]
    out += [f'left out {i}: {left[i]}' for i, _, _ in chosen if i in left]
    made = ''.join(f' {m}@{at:x}={data}' for i, o in fit if i not in left for m, at, _, data in place(o))
    return tree, out + ['writes:' + (made or ' none')], tuple(ask)


def random_cases(program, folder, mutant):
    rnd = random.Random(20261227)
    cases = [(f'random-{i}', json.dumps(tree).encode(), want, ask) for i, (tree, want, ask) in
             enumerate(random_file(rnd) for _ in range(600))]
    seen, bad = {}, []
    for (name, text, want, ask), got in zip(cases, c_side(program, folder, cases)):
        mine = python_side(text, ask)
        for side, lines in ('title_options.py', mine), ('option_file.c', got):
            if (lines != ['refused ' + want]) if isinstance(want, str) else (lines[-len(want):] != want):
                bad.append(name)
                if not mutant:
                    print(f'[bad] {name}: {side} gives {lines[-9:]}, wanted {want}')
        for w in [want] if isinstance(want, str) else [x.split(': ')[1] for x in want if x.startswith('left out')] or ['whole']:
            seen[w] = seen.get(w, 0) + 1
    if mutant:
        if not bad:
            print(f'[bad] option_file.c mutation {mutant}: the random files do not see it')
        return not bad
    rare = [w for w in ('overlap', 'version-duplicate', 'whole', 'options-overlap', *t.Ranges.CLOSED, 'outside-module', 'live-segment')
            if seen.get(w, 0) < 10]
    print(f"[title-options] {len(cases)} random files, against each-with-each: {len(bad)} bad ({', '.join(f'{k} {n}' for k, n in sorted(seen.items()))})")
    if rare:
        print(f'[bad] fewer than 10 of {rare}')
    return len(bad) + len(rare)


# ---- a file far larger than a real one ----

BIG_OPTIONS, BIG_WRITES, BIG_CLOSED = 5000, 20, 100000
BIG_VERSIONS = 40000
BIG_LIMIT = {'c': 6, 'python': 45}      # seconds, loose: several times what they take


def big_file():
    """5000 options of 20 writes, every one chosen, between 100000 relocations; three are left out."""
    options = []
    for i in range(BIG_OPTIONS):
        at = 0x1000 + i * BIG_WRITES * 16
        o = option(f'o{i}', at, was=[f'old{i}'])
        o['writes'] += [{'module': 'eboot.bin', 'at': hex(at + 16 * k), 'bytes': 'a5a5'} for k in range(1, BIG_WRITES - 2)]
        options.append(o)
    options[7]['writes'][-1]['at'] = hex(0x1000 + 16 * 500 + 8)                 # a relocation
    options[BIG_OPTIONS - 1]['writes'][-1]['at'] = options[1]['writes'][5]['at']
    ask = [f'hash eboot.bin {H1}', 'range eboot.bin 0x0 0x4000000 wx']
    ask += [f'closed eboot.bin {0x1000 + 16 * k + 8:#x} 0x8 relocation' for k in range(BIG_CLOSED)]
    ask += [f'use o{i} small' for i in range(BIG_OPTIONS)]
    text = json.dumps(base(*options), separators=(',', ':')).encode()
    return text, tuple(ask)


def big_versions(program, folder, slow):
    """40000 versions with one eboot.bin, told apart by their second module; the same with one of them twice."""
    one = option('o', name='x', about='x', default='a', writes=[{'module': 'eboot.bin', 'at': '0x0', 'bytes': '00'}],
                 choices=[{'id': 'a', 'name': 'x', 'set': None}, {'id': 'b', 'name': 'x', 'set': {}}])
    many = [{'modules': {'eboot.bin': H1, 'a.prx': '%064x' % i}, 'options': [one]} for i in range(BIG_VERSIONS)]
    good, twice = (json.dumps(edit(('versions',), v, base()), separators=(',', ':')).encode() for v in (many, many + many[5:6]))
    cases = [('good', good, [], (f'hash eboot.bin {H1}', f"hash a.prx {'%064x' % (BIG_VERSIONS - 1)}")), ('twice', twice, [], ())]
    try:
        t0 = time.monotonic()
        c = c_side(program, folder, cases, BIG_LIMIT['c'])
        t1 = time.monotonic()
    except subprocess.TimeoutExpired:
        print(f"{'' if slow else '[bad] '}[title-options] {'mutation 16: ' if slow else ''}{BIG_VERSIONS} versions are not done in "
              f"{BIG_LIMIT['c']} s{', as it must' if slow else ''}")
        return 0 if slow else 1
    if slow:
        print(f"[bad] mutation 16 judges {BIG_VERSIONS} versions within {BIG_LIMIT['c']} s")
        return 1
    mine = [python_side(x[1], x[3]) for x in cases]
    t2 = time.monotonic()
    ok = c == mine and f'version {BIG_VERSIONS - 1}' in c[0] and c[1] == ['refused version-duplicate'] and t2 - t1 < BIG_LIMIT['python']
    print(f"{'' if ok else '[bad] '}[title-options] {BIG_VERSIONS} versions with one eboot.bin, {len(good)} bytes, read twice, once with a "
          f"version given twice: option_file.c {t1 - t0:.2f} s (at most {BIG_LIMIT['c']}), title_options.py {t2 - t1:.2f} s "
          f"(at most {BIG_LIMIT['python']})")
    return 0 if ok else 1


def big(program, folder, slow):
    text, ask = big_file()
    if slow:                    # the control: each write against each must pass the C reader's time
        try:
            c_side(program, folder, [('big', text, [], ask)], BIG_LIMIT['c'])
        except subprocess.TimeoutExpired:
            print(f"[title-options] mutation 16: the large file is not done in {BIG_LIMIT['c']} s, as it must")
            return 0
        print(f"[bad] mutation 16 judges the large file within {BIG_LIMIT['c']} s")
        return 1
    t0 = time.monotonic()
    c = c_side(program, folder, [('big', text, [], ask)])[0]
    t1 = time.monotonic()
    mine = python_side(text, ask)
    t2 = time.monotonic()
    left = [x for x in c if x.startswith('left out')]
    ok = left == ['left out o1: options-overlap', 'left out o7: relocation', f'left out o{BIG_OPTIONS - 1}: options-overlap']
    ok = ok and c == mine and c[-1].count('@') == (BIG_OPTIONS - 3) * BIG_WRITES
    in_time = t1 - t0 < BIG_LIMIT['c'] and t2 - t1 < BIG_LIMIT['python']
    print(f"{'' if ok and in_time else '[bad] '}[title-options] {BIG_OPTIONS} options of {BIG_WRITES} writes, {len(text)} bytes, "
          f"{BIG_CLOSED} relocations, all chosen: option_file.c {t1 - t0:.2f} s (at most {BIG_LIMIT['c']}), title_options.py "
          f"{t2 - t1:.2f} s (at most {BIG_LIMIT['python']}), {'the same' if c == mine else 'NOT the same'} {len(c)} lines")
    return 0 if ok and in_time else 1


# the names no reader of a file gives: the loader's reasons for an option asked for (option_file.h, "the loader's own")
LOADER_ONLY = {'file-read', 'is-default', 'live-later', 'no-file', 'no-option', 'not-tested', 'title-id', 'too-late', 'twice'}


def names_wrong(names, seen, given):
    """The names of the table that no case here gives, or that are not in it: every one but LOADER_ONLY's, and those must be in
    the table, have no case here and be given by a case of the loader's test."""
    return (names - LOADER_ONLY) ^ seen | LOADER_ONLY - names | LOADER_ONLY - given


def every_name():
    """Every error name of option_file.c is what some case must give (but "memory"), here or in title_option_load_test.py."""
    with open(os.path.join(HERE, '..', 'system', 'loader', 'option_file.c'), encoding='ascii') as f:
        names = set(re.findall(r'\[OPTF_[A-Z_]+\] = "([a-z-]+)"', f.read())) - {'ok', 'memory'}
    seen = {c[2] for c in CASES if isinstance(c[2], str)}
    seen |= {line.split(': ')[1] for c in CASES if not isinstance(c[2], str) for line in c[2] if line.startswith('left out')}
    texts = [x for case in loader.CASES.values() for x in case[3]]
    given = {name for says, name in loader.SAYS.items() if any(f': not applied: {says}' in x for x in texts)}
    wrong = names_wrong(names, seen, given)
    if wrong:
        print(f'[bad] error names without a case, or not in option_file.c: {sorted(wrong)}')
        return 1
    # controls: a name without its case is seen, the parser's and the loader's; and one the table lost, one that is no longer the loader's own
    for what, got, want in (('hash', names_wrong(names, seen - {'hash'}, given), {'hash'}), ('new', names_wrong(names | {'new'}, seen, given), {'new'}),
                            ('twice', names_wrong(names, seen, given - {'twice'}), {'twice'}),
                            ('no-file', names_wrong(names - {'no-file'}, seen, given), {'no-file'}),
                            ('too-late', names_wrong(names, seen | {'too-late'}, given), {'too-late'})):
        if got != want:
            print(f'[bad] the control of the names, {what}: {sorted(got)}')
            return 1
    print(f'[title-options] {len(names)} error names, each with its case ({len(LOADER_ONLY)} the loader\'s, in its test); 5 controls seen')
    return 0


def run_cases(program, folder):
    """The names of the cases where the C reader gives something else than written here."""
    failed = []
    for (name, text, expected, questions), got in zip(CASES, c_side(program, folder, CASES)):
        mine = python_side(text, questions)
        if not judge(expected, mine):
            print(f'[bad] {name}: title_options.py gives {mine}, wanted {expected}')
            failed.append(name)
        elif not judge(expected, got) or got != mine:
            failed.append(name)
            if '--mutant' not in sys.argv:
                print(f'[bad] {name}: option_file.c gives {got}, wanted {expected}; title_options.py {mine}')
    return failed


# ---- the checker's own part ----

def command(*args):
    out = io.StringIO()
    with redirect_stdout(out):
        code = t.main(list(args))
    return code, out.getvalue()


def broken_checker(good, broken):
    """title_options.py with one piece of its text changed: a control."""
    with open(t.__file__, encoding='ascii') as f:
        text = f.read()
    if text.count(good) != 1:
        raise SystemExit(f'[bad] the control has no place in title_options.py: {good!r}')
    m = types.ModuleType('title_options_broken')
    exec(compile(text.replace(good, broken), 'title_options_broken', 'exec'), m.__dict__)
    return m


def checker_cases(folder):
    title = os.path.join(folder, 'title')
    os.mkdir(title)
    module = make_self()
    with open(os.path.join(title, 'eboot.bin'), 'wb') as f:
        f.write(module)
    os.mkdir(os.path.join(title, 'sce_sys'))
    with open(os.path.join(title, 'sce_sys', 'param.json'), 'w') as f:
        json.dump({'nested': {'contentVersion': '02.000.000'}, 'contentVersion': '01.006.000'}, f)
    sha = hashlib.sha256(module).hexdigest()
    done = []

    def check(what, tree, code, *texts, args=('--title-dir', title), name='made-up.json'):
        path = os.path.join(folder, name)
        with open(path, 'w', newline='\n') as f:
            json.dump(tree, f)
        got = command('check', path, *args)
        done.append(what)
        if got[0] != code or any(x not in got[1] for x in texts):
            print(f'[bad] check, {what}: {got}, wanted {code} {texts}')
            return 1
        return 0

    def real(*o):
        return edit(V + ('modules', 'eboot.bin'), sha, base(*o))

    data = live(writes=[{'module': 'eboot.bin', 'at': '0x4010', 'bytes': '01020304'}])
    bad = check('the bytes there now', real(option(at=0x10), data), 0, '0x10: now 1011; small 00ff',
                '0x12: now 12131415; small 80070000', '0x4010: now 90919293; off 01020304', 'ok PPSA00000 revision 3')
    bad += check('another hash', base(), 1, 'refused hash:')
    bad += check('no module', real(), 1, 'refused hash:', args=('--title-dir', folder))
    bad += check('outside the segment', real(option(at=0xff)), 1, 'refused outside-module: option size')
    bad += check('live in code', real(live(writes=[{'module': 'eboot.bin', 'at': '0x10', 'bytes': '00'}])), 1,
                 'refused live-segment: option blur')
    bad += check('for this version', edit(V + ('game',), ['1.6'], real(option(at=0x10))), 0, 'ok PPSA00000')
    bad += check('for other versions', edit(V + ('game',), ['2.0'], real(option(at=0x10))), 1,
                 "refused game-version: version 1 is for other versions of the title: the title is '01.006.000'")
    bad += check('an option for other versions', real(option(at=0x10, game=['2.0'])), 0, 'option size: game-version: not applied')
    # an entry of two executables, the option for the other one with a write that is bad in this one
    other = edit(V + ('modules',), [{'eboot.bin': sha}, {'eboot.bin': H1}], real(option(at=0x10), option('newer', at=0xff, game=['2.0'])))
    texts = 'size (', "option newer: game-version: not applied, for other versions of the title: the title is '01.006.000'", 'ok PPSA00000'
    bad += check('an option for the other executable, bad in this one', other, 0, *texts)
    out = io.StringIO()
    with redirect_stdout(out):
        code = broken_checker('            continue        # its writes', '            pass            # its writes').main(
            ['check', os.path.join(folder, 'made-up.json'), '--title-dir', title])
    if code != 1 or 'refused outside-module: option newer' not in out.getvalue():
        print(f'[bad] the control that judges the other version\'s option: {code}, {out.getvalue()!r}')
        bad += 1
    else:
        print("[title-options] control: a checker that judges another version's option is seen (refused outside-module)")
    bad += check('the second executable', edit(V + ('modules',), [{'eboot.bin': H1}, {'eboot.bin': sha}], real(option(at=0x10))), 0,
                 'version 1 of 1: the hash of eboot.bin matches')
    bad += check('two options on one byte', real(option(at=0x10), option('other', at=0x12)), 0, 'note: version 1: size and other')
    bad += check('the file of another title', base(), 1, 'refused title:', args=(), name='PPSA00001.json')
    bad += check('its own name', base(), 0, 'ok PPSA00000', args=(), name='PPSA00000.json')

    # migrate: nothing to do at the current format, whatever the text looks like; steps with a made-up table
    path = os.path.join(folder, 'm.json')

    def migrate(what, text, code, after):
        with open(path, 'wb') as f:
            f.write(text)
        os.utime(path, (1, 1))
        got = command('migrate', path)
        with open(path, 'rb') as f:
            now = f.read()
        done.append(what)
        if got[0] != code or (after(now) if callable(after) else now != text or os.stat(path).st_mtime != 1):
            print(f'[bad] migrate, {what}: {got}')
            return 1
        return 0

    odd = json.dumps(base(), indent=7).encode()
    bad += migrate('a current file', odd, 0, None)
    bad += migrate('a newer file', odd.replace(b'"format": 1', b'"format": 2'), 1, None)
    keep = t.FORMAT, t.STEPS
    try:
        def one(f):
            f['title'] = f.pop('id')
            return f

        def two(f):
            f['revision'] += 1
            return f
        t.FORMAT, t.STEPS = 3, {1: one, 2: two}
        old = base()
        old['id'] = old.pop('title')
        old = json.dumps(old).encode()

        def wrong(now):
            f = json.loads(now)
            return (f['format'], f['revision'], f['title'], 'id' in f) != (3, 4, 'PPSA00000', False)
        bad += migrate('two steps', old, 0, wrong)
        t.STEPS = {1: one}
        bad += migrate('a step missing', old, 1, None)
        t.STEPS = {1: two, 2: two}
        bad += migrate('a step that leaves a bad file', old, 1, None)
    finally:
        t.FORMAT, t.STEPS = keep
    print(f'[title-options] checker: {len(done)} runs, {bad} bad')
    return bad


def untested(f):
    """The options of a file that say no test: such a file is not shipped."""
    return [o['id'] for v in f['versions'] for o in v['options'] if not o['tested']]


def shipped(program, folder):
    bad, cases = 0, []
    tested = edit(O + ('tested',), {'date': 'x', 'ariel': 'x'})
    if untested(t.parse(json.dumps(base()).encode())) != ['size'] or untested(t.parse(json.dumps(tested).encode())):
        print('[bad] the check of "tested" does not see an option without it')
        bad += 1
    files = sorted(glob.glob(os.path.join(SHIPPED, '*')))
    if not files:
        print('[bad] no file in system/title-options')
        return 1
    for path in files:
        code, out = command('check', path)
        stem, ext = os.path.splitext(os.path.basename(path))
        if code or ext != '.json' or not t.TITLE.fullmatch(stem):
            print(f'[bad] {path}: {out}')
            bad += 1
        with open(path, 'rb') as f:
            cases.append((path, f.read(), [], ()))
        if not code and untested(t.parse(cases[-1][1])):
            print(f'[bad] {path}: no "tested" in {untested(t.parse(cases[-1][1]))}')
            bad += 1
    for (path, text, _, _), got in zip(cases, c_side(program, folder, cases)):
        if got != python_side(text, ()) or not got[0].startswith('ok '):
            print(f'[bad] {path}: option_file.c gives {got}')
            bad += 1
    print(f'[title-options] shipped: {len(files)} files, {bad} bad')
    return bad


def main(argv):
    mutant = int(argv[1]) if argv[:1] == ['--mutant'] else 0
    program = os.path.abspath(argv[-1])
    with tempfile.TemporaryDirectory(prefix='title-options-') as folder:
        if mutant == 16:
            return big(program, folder, True) + big_versions(program, folder, True)
        good_cases()
        game_cases()
        image_cases(folder)
        bad_cases()
        failed = run_cases(program, folder)
        if mutant:
            want = [c[0] for c in CASES if any(w is not ... and fnmatchcase(c[0], w) for w in MUTANTS[mutant])]
            if not want or (not set(want) <= set(failed) if ... in MUTANTS[mutant] else failed != want):
                print(f'[bad] option_file.c mutation {mutant}: fails {failed}, wanted {want}')
                return 1
            if mutant in RANDOM_SEES and random_cases(program, folder, mutant):
                return 1
            print(f'[title-options] mutation {mutant}: fails {len(failed)} cases, all its own ({failed[0]})')
            return 0
        names = [c[2] for c in CASES if isinstance(c[2], str)]
        print(f'[title-options] {len(CASES)} files read by both: {len(names)} refused ({len(set(names))} names), '
              f'{len(CASES) - len(names)} taken; {len(failed)} bad')
        bad = len(failed) + every_name() + checker_cases(folder) + shipped(program, folder)
        bad += random_cases(program, folder, 0) + big(program, folder, False)
        bad += big_versions(program, folder, False)
        return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

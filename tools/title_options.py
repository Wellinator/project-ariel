#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - the checker of the titles' option files (sdk/PROPOSAL-title-speed-options.md).

  title_options.py check FILE [--title-dir DIR]
      the rules of system/loader/option_file.h, with the same error names. With the title's folder also:
      the modules' SHA-256, each write inside a file-backed segment of a module loaded at the title's start,
      not on a relocation, on the loader's tables or on the process parameters, a live one in a writable
      segment without code. It then prints the bytes that are there now: they are the title's, for the screen
      only, never for the repository. An entry whose "game" does not take the title's contentVersion is refused;
      such an option is only named, since it may be for another version of the title.
  title_options.py migrate FILE...
      raises each file to the current format, one step per number (STEPS); a file already there is not
      written.

Exit 0 ok, 1 refused (a line "refused <name>: <why>"), 2 wrong arguments."""
import argparse
import bisect
import hashlib
import itertools
import json
import math
import os
import re
import struct
import sys

FORMAT = 1
# format N -> a function that takes the parsed file of format N and returns it as format N + 1
STEPS = {}

# the limits of system/loader/option_file.h; versions, options and writes have none
MAX_FILE = 16 << 20
MAX_DEPTH = 32          # system/libs/json_read.c
MAX_MODULES, MAX_CHOICES, MAX_VALUES, MAX_WAS, MAX_BYTES = 8, 32, 16, 8, 64
MAX_NAME, MAX_TEXT, MAX_PATH = 63, 1023, 127
MAX_RANGE, MAX_STEPS = 100000, 256
U32 = 0xffffffff

ID = re.compile(r'[a-z0-9-]{1,31}')
TITLE = re.compile(r'[A-Z]{4}[0-9]{5}')
HASH = re.compile(r'[0-9a-f]{64}')
# what the loader has in memory before the title runs (system/loader/ariel_run.c)
AT_START = re.compile(r'eboot\.bin|sce_module/[^/]+\.s?prx')
PART = re.compile(r'[A-Za-z0-9._-]+')
AT = re.compile(r'0x[0-9a-fA-F]{1,16}')
NUMBER = r'([0-9]{1,2})(?:\.([0-9]{1,3}))?(?:\.([0-9]{1,3}))?'
GAME = re.compile(f'{NUMBER}(?: - {NUMBER})?')
GAME_ANY = re.compile(r'([0-9]{1,2})(?:\.([0-9]{1,3}))?\.x')
CONTENT_VERSION = re.compile(r'([0-9]{2})\.([0-9]{3})\.([0-9]{3})')
MAX_PARAM = 65535       # system/libs/title_id_rule.h ARIEL_PARAM_JSON_MAX, without its NUL
TYPES = {'u8': 1, 'u16': 2, 'u32': 4, 'f32': 4}


class Refused(Exception):
    def __init__(self, name, why):
        super().__init__(f'{name}: {why}')
        self.name = name


class Num(str):
    """A JSON number, kept as the file writes it."""


class Obj(list):
    """A JSON object as its (name, value) pairs: a name given twice stays visible."""

    def get(self, name):
        return next((v for k, v in self if k == name), None)


def not_json(word):
    raise ValueError(f'{word} is not JSON')


def walk(v, depth=0):
    if depth >= MAX_DEPTH:
        raise Refused('json', f'values nested deeper than {MAX_DEPTH} levels')
    texts = [v] if isinstance(v, str) else [k for k, _ in v] if isinstance(v, Obj) else []
    for t in texts:
        if any(0xD800 <= ord(c) < 0xE000 for c in t):
            raise Refused('json', 'a surrogate alone')
    if isinstance(v, list):
        for x in v:
            walk(x[1] if isinstance(v, Obj) else x, depth + 1)


def check_keys(v):
    if isinstance(v, Obj):
        seen = set()
        for k, _ in v:
            if k in seen:
                raise Refused('duplicate-key', repr(k))
            seen.add(k)
    if isinstance(v, list):
        for x in v:
            check_keys(x[1] if isinstance(v, Obj) else x)


def shape(v, what, keys):
    """keys: name -> (types, needed[, a text's most bytes]); the members in the order of keys, None when absent."""
    if not isinstance(v, Obj):
        raise Refused('wrong-type', f'{what} is not an object')
    for k, x in v:
        if k not in keys:
            raise Refused('unknown-key', f'{k!r} in {what}')
        if type(x) not in keys[k][0]:
            raise Refused('wrong-type', f'{k!r} in {what}')
        if type(x) is str:
            most = keys[k][2] if len(keys[k]) > 2 else MAX_TEXT
            if not 1 <= len(x.encode()) <= most or any(ord(c) < 0x20 or ord(c) == 0x7f for c in x):
                raise Refused('text', f'{k!r} in {what}: 1 to {most} bytes, no control character')
    for k, rule in keys.items():
        if rule[1] and v.get(k) is None and k not in [n for n, _ in v]:
            raise Refused('missing-key', f'{k!r} in {what}')
    return [v.get(k) for k in keys]


NULL = type(None)
TEXT, TEXT_OR_NOT, LIST = ((str,), True), ((str,), False), ((list,), True)
NAME = ((str,), True, MAX_NAME)


def count(v, what, lo, hi=None):
    if len(v) < lo or (hi is not None and len(v) > hi):
        raise Refused('count', f'{len(v)} {what} ({f"at least {lo}" if hi is None else f"{lo} to {hi}"})')
    return v


def whole(v, lo, hi):
    """Decimal digits only, lo to hi; else None."""
    if type(v) is not Num or not re.fullmatch('[0-9]+', v) or len(v) > 20 or not lo <= int(v) <= hi:
        return None
    return int(v)


def read_id(v):
    if type(v) is not str:
        raise Refused('wrong-type', 'an id is not text')
    if not ID.fullmatch(v):
        raise Refused('id', repr(v))
    return v


def read_was(v):
    return [read_id(x) for x in count(v or [], 'old ids', 0, MAX_WAS)]


def check_ids(items, what):
    """Every id, now or before -> its item."""
    seen = {}
    for x in items:
        for i in [x['id']] + x['was']:
            if i in seen:
                raise Refused('duplicate-id', f'the {what} {i!r}')
            seen[i] = x
    return seen


def number(parts):
    """1.2.3 as 1002003; a missing number is 0."""
    a, b, c = (int(x or 0) for x in parts)
    return a * 1000000 + b * 1000 + c


def game_number(text):
    """param.json's contentVersion as a number, None when there is none or it is not NN.NNN.NNN."""
    m = CONTENT_VERSION.fullmatch(text) if type(text) is str else None
    return m and number(m.groups())


def read_game(v, entry=None):
    """The title's versions of a "game" list as sorted (from, to), both included; None: not given. entry: the
    list of the option's entry, which must hold each item. The rules: option_file.h."""
    def held(lo, hi):
        i = bisect.bisect_right(entry, (lo, U32))
        return i and hi <= entry[i - 1][1]

    if v is None:
        return None
    items = []
    for x in count(v, 'items in "game"', 1):
        if type(x) is not str:
            raise Refused('wrong-type', 'an item of "game" is not text')
        one, any_ = GAME.fullmatch(x), GAME_ANY.fullmatch(x)
        if one:
            lo = hi = number(one.groups()[:3])
            if one[4] is not None:
                hi = number(one.groups()[3:])
                if hi <= lo:
                    raise Refused('game-range', f'{x!r} does not go up')
        elif any_:
            lo = number(any_.groups() + (0,))
            hi = lo + (1000000 if any_[2] is None else 1000) - 1
        else:
            raise Refused('game', f'{x!r}: not "1.12", "1.13 - 2.0" or "1.2.x"')
        if entry is not None and not held(lo, hi):
            raise Refused('game-outside', f"{x!r} is not inside the version's own \"game\"")
        items.append((lo, hi))
    items.sort()
    joined = items[:1]
    for (_, b), (lo, hi) in zip(items, items[1:]):
        if lo <= b:
            raise Refused('game-overlap', f'{lo // 1000000}.{lo // 1000 % 1000}.{lo % 1000} is in two items')
        if lo == b + 1:
            joined[-1] = joined[-1][0], hi
        else:
            joined.append((lo, hi))
    return joined


def fits(v, o, game):
    """"game" lets this version of the title have the entry and, unless None, its option."""
    return all(x is None or x['game'] is None or (game is not None and any(a <= game <= b for a, b in x['game']))
               for x in (v, o))


def path_ok(s):
    return len(s) <= MAX_PATH and all(PART.fullmatch(p) and p not in ('.', '..') for p in s.split('/'))


def to_bytes(v, kind):
    """A whole number, a float, or a number's text in its type; None when it does not fit."""
    if kind == 'f32':
        f = float(v)
        try:
            b = struct.pack('<f', f)
        except OverflowError:
            return None
        got = struct.unpack('<f', b)[0]
        tiny = got == 0 and isinstance(v, Num) and re.search('[1-9]', re.split('[eE]', v)[0])
        return None if tiny or not math.isfinite(got) else b
    n = whole(v, 0, U32) if isinstance(v, Num) else v
    size = TYPES[kind]
    return None if n is None or n >= 1 << (8 * size) else n.to_bytes(size, 'little')


def product(p, value):
    """of * value (/ 100), to the nearest multiple, a half up; f32 without a multiple keeps the quotient."""
    num, den = p['of'] * value, 100 if p['percent'] else 1
    if p['kind'] == 'f32' and not p['multiple']:
        return num / den
    m = p['multiple'] or 1
    r = (2 * num + den * m) // (2 * den * m) * m
    return None if num and not r else r


def write_bytes(o, w, pick):
    if w['bytes'] is not None:
        return w['bytes']
    if o['range']:
        v = product(w, pick)
        return None if v is None else to_bytes(v, w['kind'])
    return to_bytes(o['choices'][pick]['set'][w['value']], w['kind'])


def picks(o):
    return range(o['min'], o['max'] + 1, o['step']) if o['range'] else range(len(o['choices']))


def writes_at(o, pick):
    return pick != o['default'] and (o['range'] or o['choices'][pick]['set'] is not None)


def spans(options):
    """Every write of (key, option) pairs as (module, address, end, key, the write's index), by address."""
    return sorted((w['module'], w['at'], w['at'] + w['len'], k, i) for k, o in options for i, w in enumerate(o['writes']))


def clashes(options):
    """The key of every option with a write that meets one of another -> that other's key. By address: of the
    writes before one only the furthest end of another option counts, of those after it only the nearest."""
    s = spans(options)
    found = {}
    module, best, second = None, (0, None), (0, None)       # the furthest (end, key), and another key's
    for m, at, end, k, _ in s:
        if m != module:
            module, best, second = m, (0, None), (0, None)
        other = second if best[1] == k else best
        if other[0] > at:
            found.setdefault(k, other[1])
        if best[1] == k:
            best = max(best[0], end), k
        elif end > best[0]:
            best, second = (end, k), best
        elif end > second[0]:
            second = end, k
    after = None
    for i in range(len(s) - 1, -1, -1):
        m, _, end, k, _ = s[i]
        if i + 1 < len(s) and s[i + 1][3] != k:
            after = s[i + 1]
        if after and after[0] == m and after[1] < end:
            found.setdefault(k, after[3])
    return found


def read_choice(v):
    cid, name, values, was, _ = shape(v, 'a choice', {
        'id': TEXT, 'name': NAME, 'set': ((NULL, Obj), True), 'was': ((list,), False), 'notes': TEXT_OR_NOT})
    c = {'id': read_id(cid), 'was': read_was(was), 'name': name, 'set': None}
    if values is not None:
        for k, x in count(values, 'values in a set', 0, MAX_VALUES):
            if not ID.fullmatch(k):
                raise Refused('id', f'the value {k!r}')
            if type(x) is not Num:
                raise Refused('wrong-type', f'the value {k!r} is not a number')
        c['set'] = dict(values)
    return c


def read_write(v, modules, o):
    module, at, fixed, value, kind, _ = shape(v, 'a write', {
        'module': TEXT, 'at': TEXT, 'bytes': TEXT_OR_NOT, 'value': ((str, Obj), False), 'as': TEXT_OR_NOT,
        'notes': TEXT_OR_NOT})
    if (fixed is None) == (value is None) or (value is None) != (kind is None):
        raise Refused('write-form', 'a write has "bytes", or "value" and "as"')
    if module not in modules:
        raise Refused('module-unknown', f"{module!r} is not a module of the version, in each of its sets")
    if not AT.fullmatch(at) or int(at, 16) > (1 << 64) - 1 - MAX_BYTES:
        raise Refused('at', repr(at))
    w = {'module': module, 'at': int(at, 16), 'bytes': None, 'value': value, 'kind': kind}
    if fixed is not None:
        if not re.fullmatch('([0-9a-fA-F]{2}){1,%d}' % MAX_BYTES, fixed):
            raise Refused('bytes', f'at {at}: not 1 to {MAX_BYTES} bytes in hexadecimal')
        w['bytes'] = bytes.fromhex(fixed)
        w['len'] = len(w['bytes'])
    else:
        if kind not in TYPES:
            raise Refused('as', repr(kind))
        w['len'] = TYPES[kind]
        if isinstance(value, Obj) != o['range']:
            raise Refused('value-form', "a range's value is a product, a choice's value is a name")
        if o['range']:
            of, percent, multiple = shape(value, 'a product', {
                'of': ((Num,), True), 'percent': ((bool,), False), 'multiple': ((Num,), False)})
            w.update(of=whole(of, 1, U32), percent=bool(percent), multiple=multiple and whole(multiple, 1, U32))
            if w['of'] is None or (multiple is not None and w['multiple'] is None):
                raise Refused('product', '"of" and "multiple" are whole numbers from 1 to 2^32 - 1')
    if o['live'] and w['len'] not in (1, 2, 4):
        raise Refused('live-size', f"a live write of {w['len']} bytes at {at}")
    if o['live'] and w['at'] % w['len']:
        raise Refused('live-align', f"a live write of {w['len']} bytes at {at}")
    return w


def read_option(v, modules, entry_game):
    oid, name, about, kind, applies, default, writes, choices, rng, tested, was, _, category, game = shape(v, 'an option', {
        'id': TEXT, 'name': NAME, 'about': TEXT, 'kind': TEXT, 'applies': TEXT, 'default': ((str, Num), True),
        'writes': LIST, 'choices': ((list,), False), 'range': ((Obj,), False), 'tested': ((Obj,), False),
        'was': ((list,), False), 'notes': TEXT_OR_NOT, 'category': ((str,), False, MAX_NAME), 'game': ((list,), False)})
    o = {'id': read_id(oid), 'was': read_was(was), 'name': name, 'about': about, 'kind': kind,
         'live': applies == 'live', 'range': rng is not None, 'tested': tested, 'category': category,
         'game': read_game(game, entry_game)}
    if kind not in ('speed', 'picture'):
        raise Refused('kind', repr(kind))
    if applies not in ('start', 'live'):
        raise Refused('applies', repr(applies))
    if tested is not None:
        shape(tested, '"tested"', {'date': TEXT, 'ariel': TEXT})
    if (choices is None) == (rng is None):
        raise Refused('choices-or-range', 'an option has "choices" or "range"')
    if rng is not None:
        lo, hi, step = shape(rng, 'a range', {k: ((Num,), True) for k in ('min', 'max', 'step')})
        lo, hi, step = whole(lo, 0, MAX_RANGE), whole(hi, 0, MAX_RANGE), whole(step, 1, MAX_RANGE)
        if None in (lo, hi, step) or lo >= hi or (hi - lo) % step or (hi - lo) // step >= MAX_STEPS:
            raise Refused('range', f'whole numbers up to {MAX_RANGE}, min below max, a whole number of steps, '
                          f'{MAX_STEPS} values at most')
        o.update(min=lo, max=hi, step=step, default=whole(default, lo, hi))
        if o['default'] is None or (o['default'] - lo) % step:
            raise Refused('default', 'the default is not a value of the range')
    else:
        o['choices'] = [read_choice(c) for c in count(choices, 'choices', 2, MAX_CHOICES)]
        check_ids(o['choices'], 'choice')
        o['default'] = next((i for i, c in enumerate(o['choices'])
                             if type(default) is str and c['id'] == default and c['set'] is None), None)
        if o['default'] is None:
            raise Refused('default', 'the default is not a choice with "set": null')
    o['writes'] = [read_write(w, modules, o) for w in count(writes, 'writes', 1)]
    s = spans([(0, o)])         # by address, two writes that meet have two neighbours that meet
    for a, b in zip(s, s[1:]):
        if a[0] == b[0] and b[1] < a[2]:
            raise Refused('overlap', f'writes {a[4] + 1} and {b[4] + 1} of {oid}')
    for pick in picks(o):
        if not writes_at(o, pick):
            continue
        for i, w in enumerate(o['writes']):
            if not o['range'] and w['bytes'] is None and w['value'] not in o['choices'][pick]['set']:
                raise Refused('value-missing', f"the choice {o['choices'][pick]['id']!r} sets no {w['value']!r}")
            if write_bytes(o, w, pick) is None:
                raise Refused('value-fit', f'option {oid}, write {i + 1}, pick {pick}')
    return o


def read_set(v):
    if not isinstance(v, Obj):
        raise Refused('wrong-type', 'a set of modules is not an object')
    for name, sha in count(v, 'modules', 1, MAX_MODULES):
        if not path_ok(name):
            raise Refused('module-path', repr(name))
        if type(sha) is not str:
            raise Refused('wrong-type', f'the hash of {name} is not text')
        if not HASH.fullmatch(sha):
            raise Refused('hash', f'{name}: not 64 lower-case hexadecimal digits')
    return dict(v)


def read_version(v):
    modules, options, _, game = shape(v, 'a version', {
        'modules': ((Obj, list), True), 'options': LIST, 'notes': TEXT_OR_NOT, 'game': ((list,), False)})
    sets = [read_set(s) for s in ([modules] if isinstance(modules, Obj) else count(modules, 'sets of modules', 1))]
    game = read_game(game)
    common = set(sets[0]).intersection(*sets[1:])       # a write's module is in every set
    options = [read_option(o, common, game) for o in count(options, 'options', 1)]
    return {'sets': sets, 'game': game, 'options': options, 'ids': check_ids(options, 'option')}


def check_versions(versions):
    """No two sets for the same modules: two can match together unless a module both name has two hashes. Those that
    name the same modules are looked up whole; two lists of names, by the names both have."""
    lists = {}
    for i, v in enumerate(versions):
        for s in v['sets']:
            names = tuple(sorted(s))
            same, key = lists.setdefault(names, {}), tuple(s[m] for m in names)
            if key in same:
                raise Refused('version-duplicate', f'the same modules could match versions {same[key] + 1} and {i + 1}')
            same[key] = i
    for (a, left), (b, right) in itertools.combinations(lists.items(), 2):
        both = [(a.index(m), b.index(m)) for m in a if m in b]
        found = {tuple(key[k] for k, _ in both): i for key, i in left.items()}
        for key, i in right.items():
            j = found.get(tuple(key[k] for _, k in both))
            if j is not None:
                raise Refused('version-duplicate', f'the same modules could match versions {j + 1} and {i + 1}')


def load(data):
    """The text of a file as a tree of Obj, list, str, Num, bool and None."""
    if not 1 <= len(data) <= MAX_FILE:
        raise Refused('size', f'{len(data)} bytes (1 to {MAX_FILE})')
    if not data.isascii():
        raise Refused('ascii', 'the text is not ASCII')
    try:
        tree = json.loads(data.decode('ascii'), object_pairs_hook=Obj, parse_int=Num, parse_float=Num,
                          parse_constant=not_json)
    except (ValueError, RecursionError) as e:
        raise Refused('json', str(e) or type(e).__name__)
    walk(tree)
    check_keys(tree)
    return tree


def parse(data, title=None):
    """One file's bytes by every rule the file alone can show; title: the id it must be for."""
    tree = load(data)
    if isinstance(tree, Obj) and type(tree.get('format')) is Num and whole(tree.get('format'), FORMAT, FORMAT) is None:
        raise Refused('format', f"format {tree.get('format')}, this checker reads {FORMAT}")
    _, revision, tid, versions, _ = shape(tree, 'the file', {
        'format': ((Num,), True), 'revision': ((Num,), True), 'title': TEXT, 'versions': LIST, 'notes': TEXT_OR_NOT})
    f = {'title': tid, 'revision': whole(revision, 1, U32), 'versions': []}
    if f['revision'] is None:
        raise Refused('revision', f'{revision} is not a whole number from 1')
    if not TITLE.fullmatch(tid) or title not in (None, tid):
        raise Refused('title', f'{tid!r}' + (f', wanted {title}' if title else ' is not a title id'))
    f['versions'] = [read_version(v) for v in count(versions, 'versions', 1)]
    check_versions(f['versions'])
    return f


def matches(modules, have):
    return all(have.get(m) == h for m, h in modules.items())


def find_version(f, have):
    """The version with a set whose every module is in have (name -> SHA-256) with the same hash, or None; "game" is
    not looked at (fits)."""
    return next((v for v in f['versions'] if any(matches(s, have) for s in v['sets'])), None)


def find_option(v, oid):
    return v['ids'].get(oid)


def find_pick(o, stored):
    """A stored choice as a pick (a choice's index, a range's value), or None."""
    if o['range']:
        return int(stored) if re.fullmatch('0|[1-9][0-9]{0,5}', stored) and int(stored) in picks(o) else None
    return next((i for i, c in enumerate(o['choices']) if stored == c['id'] or stored in c['was']), None)


class Ranges:
    """Where a write may be. ranges: (module, address, size, write, exec) of the file-backed bytes; closed: (module,
    address, size, the error's name) of the bytes no option may write, the first name of CLOSED counts. Kept by module
    and kind as sorted starts, each with the furthest end so far."""
    CLOSED = 'late-module', 'relocation', 'loader-table'

    def __init__(self, ranges, closed=()):
        rows = [(m, at, n, why) for m, at, n, why in closed]
        for m, at, n, write, code in ranges:
            rows += [(m, at, n, k) for k, on in (('segment', True), ('writable', write), ('code', code)) if on]
        self.kinds = {}
        for m, at, n, kind in sorted(rows):
            starts, ends = self.kinds.setdefault((m, kind), ([], []))
            starts.append(at)
            ends.append(max(at + n, ends[-1] if ends else 0))

    def reach(self, module, kind, before):
        """The furthest end of the ranges that start before this address; 0 for none."""
        starts, ends = self.kinds.get((module, kind), ((), ()))
        i = bisect.bisect_left(starts, before)
        return ends[i - 1] if i else 0

    def error(self, o):
        """The first bad write of an option as (the error's name, the write), or None."""
        for w in o['writes']:
            m, at, end = w['module'], w['at'], w['at'] + w['len']
            why = next((c for c in self.CLOSED if self.reach(m, c, end) > at), None)
            if why:
                return why, w
            if self.reach(m, 'segment', at + 1) < end:
                return 'outside-module', w
            if o['live'] and (self.reach(m, 'code', end) > at or self.reach(m, 'writable', at + 1) < end):
                return 'live-segment', w
        return None


def chosen_writes(chosen, ranges, closed=()):
    """chosen: (option, pick) pairs of one version. The refusal's name or None for each, and the writes
    (index of its option, module, address, bytes); an option is whole or left out."""
    refused = []
    where = Ranges(ranges, closed)
    for o, pick in chosen:
        bad = None
        if pick not in picks(o):
            bad = ('pick', None)
        elif writes_at(o, pick):
            bad = where.error(o)
        refused.append(bad and bad[0])
    active = [i for i, (o, pick) in enumerate(chosen) if not refused[i] and writes_at(o, pick)]
    for i in clashes((i, chosen[i][0]) for i in active):
        refused[i] = 'options-overlap'
    return refused, [(i, w['module'], w['at'], write_bytes(chosen[i][0], w, chosen[i][1]))
                     for i in active if not refused[i] for w in chosen[i][0]['writes']]


# ---- the title's own modules, read as system/loader/image.c reads them ----

PF_X, PF_W, PT_LOAD, PT_DYNAMIC, PT_SCE_PROCPARAM = 1, 2, 1, 2, 0x61000001
PROCPARAM_MIN = 0x40    # the least size system/loader/module.c takes
# the dynamic tags system/loader/module.c reads (elf.h; 0x6100003f: module.h)
DT_PLTRELSZ, DT_STRTAB, DT_SYMTAB, DT_RELA, DT_RELASZ, DT_STRSZ, DT_JMPREL, DT_OS_SYMTABSZ = 2, 5, 6, 7, 8, 10, 23, 0x6100003f


def image_ranges(name, data):
    """The file-backed bytes of each PT_LOAD: [(module, p_vaddr, p_filesz, write, exec)], [offset in data]; and
    PT_DYNAMIC's (address, size), then each PT_SCE_PROCPARAM's."""
    def bad(why):
        raise Refused('module', f'{name}: {why}')
    segs, ehdr = None, 0
    if data[:4] in (b'\x54\x14\xf5\xee', b'\x4f\x15\x3d\x1d'):
        n = struct.unpack_from('<H', data, 24)[0] if len(data) >= 26 else 0
        ehdr = 32 + 32 * n
        if ehdr > len(data):
            bad('a short segment table')
        segs = [struct.unpack_from('<4Q', data, 32 + 32 * i) for i in range(n)]
    if ehdr + 64 > len(data) or data[ehdr:ehdr + 4] != b'\x7fELF':
        bad('no ELF header')
    machine, phoff, phentsize, phnum = (struct.unpack_from(f, data, ehdr + o)[0]
                                        for f, o in (('<H', 18), ('<Q', 32), ('<H', 54), ('<H', 56)))
    if data[ehdr + 4] != 2 or machine != 62 or phentsize != 56 or ehdr + phoff + phnum * 56 > len(data):
        bad('not an x86-64 ELF64 with a readable program header table')
    ranges, places, dynamic, params = [], [], None, []
    for i in range(phnum):
        kind, flags, off, vaddr, _, filesz, memsz, _ = struct.unpack_from('<IIQQQQQQ', data, ehdr + phoff + 56 * i)
        if kind == PT_DYNAMIC:
            dynamic = vaddr, memsz
        if kind == PT_SCE_PROCPARAM:
            params.append((vaddr, max(memsz, PROCPARAM_MIN)))
        if kind != PT_LOAD or not filesz:
            continue
        if segs is None:
            if off + filesz > len(data):
                bad(f'PT_LOAD {i} is outside the file')
        else:
            s = next((s for s in segs if s[0] & 0x800 and (s[0] >> 20) & 0xfff == i), None)
            if not s:
                bad(f'PT_LOAD {i} has no bytes in the file')
            if s[2] != s[3] or s[1] + s[2] > len(data) or s[2] < filesz:
                bad(f'PT_LOAD {i} is not plaintext')
            off = s[1]
        ranges.append((name, vaddr, filesz, bool(flags & PF_W), bool(flags & PF_X)))
        places.append(off)
    if not dynamic:
        bad('no dynamic section')
    return ranges, places, [dynamic] + params


def closed_ranges(name, data):
    """What no option may write in a module: [(module, address, size, the error's name)]."""
    ranges, places, ((at, size), *params) = image_ranges(name, data)

    def read(lo, n):
        """n bytes of the loaded image; 0 where the file has none."""
        out = bytearray(n)
        for (_, a, have, _, _), p in zip(ranges, places):
            b, e = max(lo, a), min(lo + n, a + have)
            if b < e:
                out[b - lo:e - lo] = data[p + b - a:p + e - a]
        return out

    tag = {}
    for t, v in struct.iter_unpack('<QQ', read(at, size // 16 * 16)):
        if not t:
            break
        tag[t] = v
    tables = [(at, size)] + [(tag.get(a, 0), tag.get(n, 0)) for a, n in (
        (DT_SYMTAB, DT_OS_SYMTABSZ), (DT_STRTAB, DT_STRSZ), (DT_RELA, DT_RELASZ), (DT_JMPREL, DT_PLTRELSZ))]
    end = max(a + n for _, a, n, _, _ in ranges)
    if any(n > end for _, n in tables):
        raise Refused('module', f'{name}: a dynamic table is larger than the module')
    slots = [(name, r[0], 8, 'relocation') for a, n in tables[3:] for r in struct.iter_unpack('<QQQ', read(a, n // 24 * 24))]
    return slots + [(name, a, n, 'loader-table') for a, n in tables + params if n]


def content_version(folder):
    """The title's contentVersion as param.json has it, or None; and what to say of it. The file is read by the rule of
    system/libs/json_read.c: a byte order mark is skipped, and a text's bytes are not judged as UTF-8."""
    try:
        with open(os.path.join(folder, 'sce_sys', 'param.json'), 'rb') as h:
            data = h.read(MAX_PARAM + 1)
    except OSError as e:
        return None, f'param.json cannot be read: {e.strerror}'
    if len(data) > MAX_PARAM:
        return None, f'param.json is more than {MAX_PARAM} bytes'
    try:
        # latin-1: each byte is one character, none is refused
        tree = json.loads(data.removeprefix(b'\xef\xbb\xbf').decode('latin-1'), object_pairs_hook=Obj, parse_int=Num,
                          parse_float=Num, parse_constant=not_json)
        walk(tree)
    except (ValueError, RecursionError, Refused) as e:
        return None, f'param.json cannot be read as JSON: {e}'
    text = tree.get('contentVersion') if isinstance(tree, Obj) else None
    if type(text) is not str:
        return None, 'the title gives no version'
    return text, f'the title is {ascii(text)}'


def check_title(f, folder):
    """The version for the title's modules in folder, its writes judged against them; prints a row per write."""
    names = sorted({m for v in f['versions'] for s in v['sets'] for m in s})
    data = {}
    for m in names:
        path = os.path.join(folder, *m.split('/'))
        if os.path.isfile(path):
            with open(path, 'rb') as h:
                data[m] = h.read()
    have = {m: hashlib.sha256(d).hexdigest() for m, d in data.items()}
    v = find_version(f, have)
    if not v:
        raise Refused('hash', f'no version of the file is for the modules in {folder}')
    modules = next(s for s in v['sets'] if matches(s, have))
    n = f['versions'].index(v) + 1
    print(f"version {n} of {len(f['versions'])}: the hash of {', '.join(modules)} matches")
    text, says = content_version(folder)
    game = game_number(text)
    if not fits(v, None, game):
        raise Refused('game-version', f"version {n} is for other versions of the title: {says}")
    ranges, places, closed = [], [], []
    for m in modules:
        r, p, _ = image_ranges(m, data[m])
        ranges += r
        places += p
        if not AT_START.fullmatch(m):
            closed.append((m, 0, 1 << 64, 'late-module'))
        elif any(w['module'] == m for o in v['options'] for w in o['writes']):
            closed += closed_ranges(m, data[m])
    where = Ranges(ranges, closed)
    for o in v['options']:
        if not fits(v, o, game):
            print(f"option {o['id']}: game-version: not applied, for other versions of the title: {says}")
            continue        # its writes are for another executable: the loader does not judge them either
        bad = where.error(o)
        if bad:
            raise Refused(bad[0], f"option {o['id']}: {bad[1]['module']} 0x{bad[1]['at']:x}, {bad[1]['len']} bytes")
        print(f"option {o['id']} ({o['kind']}, {'live' if o['live'] else 'start'}): {len(o['writes'])} writes")
        ends = [p for p in picks(o) if writes_at(o, p)]
        if o['range']:
            ends = sorted({ends[0], ends[-1]})
        for w in o['writes']:
            at = next(p + w['at'] - r[1] for r, p in zip(ranges, places)
                      if r[0] == w['module'] and r[1] <= w['at'] and w['at'] + w['len'] <= r[1] + r[2])
            new = ', '.join(f"{o['choices'][p]['id'] if not o['range'] else p} {write_bytes(o, w, p).hex()}" for p in ends)
            print(f"  {w['module']} 0x{w['at']:x}: now {data[w['module']][at:at + w['len']].hex()}; {new}")
    return v


def cmd_check(path, folder):
    with open(path, 'rb') as h:
        data = h.read()
    # a file named by a title id is that title's
    stem = os.path.splitext(os.path.basename(path))[0]
    f = parse(data, stem if TITLE.fullmatch(stem) else None)
    for i, v in enumerate(f['versions']):
        # one line for each option that shares a byte, with one other: not every pair
        for a, c in sorted({tuple(sorted(x)) for x in clashes(enumerate(v['options'])).items()}):
            print(f"note: version {i + 1}: {v['options'][a]['id']} and {v['options'][c]['id']} write one byte: "
                  'refused when both are chosen')
    if folder:
        check_title(f, folder)
    print(f"ok {f['title']} revision {f['revision']}: {len(f['versions'])} versions, "
          f"{sum(len(v['options']) for v in f['versions'])} options")


def migrate(data):
    """The file's bytes at the current format; the same bytes when they already are."""
    load(data)
    tree = json.loads(data)
    now = tree.get('format') if isinstance(tree, dict) else None
    if type(now) is not int or not 1 <= now <= FORMAT:
        raise Refused('format', f'{now!r} is not a format from 1 to {FORMAT}')
    if now == FORMAT:
        return data
    while now < FORMAT:
        if now not in STEPS:
            raise Refused('format', f'no step from {now} to {now + 1}')
        tree = STEPS[now](tree)
        now += 1
        tree['format'] = now
    out = (json.dumps(tree, indent=2) + '\n').encode('ascii')
    parse(out)          # a step that leaves a bad file writes nothing
    return out


def cmd_migrate(paths):
    # every file is judged before the first is written
    new = []
    for path in paths:
        with open(path, 'rb') as h:
            data = h.read()
        try:
            new.append((path, data, migrate(data)))
        except Refused as e:
            raise Refused(e.name, f"{path}: {str(e).split(': ', 1)[1]}")
    for path, old, data in new:
        if data == old:
            print(f'{path}: already format {FORMAT}')
            continue
        with open(path + '.tmp', 'wb') as h:
            h.write(data)
        os.replace(path + '.tmp', path)
        print(f'{path}: now format {FORMAT}')


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest='cmd', required=True)
    c = sub.add_parser('check')
    c.add_argument('file')
    c.add_argument('--title-dir')
    m = sub.add_parser('migrate')
    m.add_argument('file', nargs='+')
    a = ap.parse_args(argv)
    try:
        if a.cmd == 'check':
            cmd_check(a.file, a.title_dir)
        else:
            cmd_migrate(a.file)
    except (Refused, OSError) as e:
        print(f'refused {e}')
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

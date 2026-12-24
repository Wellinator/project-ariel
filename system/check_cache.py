#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - the check cache's helper (system/check_cache.mk). Run from system/.

  deps <dir> <dry.txt> <name>...      from `make -n`'s expanded recipes: <dir>/recipe/<name>.sh,
                                      <dir>/recipe/<name>.inputs (the sorted input list) and
                                      <dir>/deps.mk (each written only when it changed)
  toolchain <dir> <cc>                <dir>/toolchain, the container's fingerprint (written only
                                      when it changed)
  summary <dir> <name>...             counts the groups that ran, were cached, failed, did not run
  verify <Makefile> <deps.mk> <name>... every test, script and mutant a group's recipe names (read
                                      from the Makefile's own text) is among its prerequisites,
                                      and every group's rule has the begin and end lines
Exit 0 ok, 1 a problem (printed as [bad] lines)."""
import os
import re
import sys

MARK = re.compile(r'^: check-group (\S+) in:(.*?) out:(.*?);')
TOKEN = re.compile(r'[^\s;|&<>()\'"=`]+')
REDIRECT = re.compile(r'>>?\s*([^\s;|&<>()]+)')
STRING = re.compile(r'"((?:[^"\\\n]|\\.)*)"')
INCLUDE = re.compile(r'^\s*#\s*include\s+"([^"]+)"', re.M)
MUTANT = re.compile(r'(_sig)?_m\d+$')


def write_if_changed(path, text):
    try:
        with open(path, encoding='utf-8') as f:
            if f.read() == text:
                return
    except FileNotFoundError:
        pass
    with open(path + '.tmp', 'w', encoding='utf-8', newline='\n') as f:
        f.write(text)
    os.replace(path + '.tmp', path)


def split_dry(path):
    """The dry run's output cut at each group's marker line: {name: (in, out, text)}."""
    groups, cur = {}, None
    with open(path, encoding='utf-8', errors='replace') as f:
        for line in f:
            m = MARK.match(line.rstrip('\n'))
            if m:
                cur = m.group(1)
                groups[cur] = [m.group(2).split(), m.group(3).split(), [line]]
            elif cur:
                groups[cur][2].append(line)
    return groups


_LISTING = {}
_NAMED = {}


def listing(d):
    """A directory's entries, read once ({name: a regular file}): a stat per token on the
    Windows-mounted tree took 35 s for the whole check."""
    if d not in _LISTING:
        try:
            _LISTING[d] = {e.name: e.is_file() for e in os.scandir(d or '.')}
        except OSError:
            _LISTING[d] = {}
    return _LISTING[d]


def isfile(path):
    d, b = os.path.split(os.path.normpath(path))
    return listing(d).get(b, False)


def starting_with(prefix):
    d, b = os.path.split(prefix)
    return [os.path.join(d, n) for n in listing(d) if n.startswith(b)]


def is_input(path, outs):
    p = os.path.normpath(path)
    if p == os.path.join('.check', 'deps.mk'):   # written right after, also on the first run
        return True
    return (not os.path.isabs(p) and isfile(p) and not p.endswith('.log')
            and p not in outs and (not p.startswith('.check' + os.sep) or p == os.path.join('.check', 'deps.mk')))


def strings_named(src):
    """Files a C source (and the headers it includes) names in a string: the fixtures it opens."""
    if src in _NAMED:
        return _NAMED[src]
    _NAMED[src] = set()
    if not isfile(src):
        return _NAMED[src]
    text = open(src, encoding='utf-8', errors='replace').read()
    found = set()
    for s in STRING.findall(text):
        if s and not s.startswith('/') and ('.' in s or '/' in s) and '%' not in s and isfile(s):
            found.add(os.path.normpath(s))
    for h in INCLUDE.findall(text):
        for d in ('', os.path.dirname(src), 'libs', 'loader'):
            if isfile(os.path.join(d, h)):
                found |= strings_named(os.path.normpath(os.path.join(d, h)))
                break
    _NAMED[src] = found
    return found


def inputs_of(text, ins, outs):
    outs = set(os.path.normpath(o) for o in outs)
    body = [l for l in text if not l.lstrip().startswith('#')]
    for l in body:
        outs |= set(os.path.normpath(o) for o in REDIRECT.findall(l) if '$' not in o)
    found = set()
    for l in body:
        for t in TOKEN.findall(l):
            t = t[2:] if t.startswith('./') else t
            if '$' in t:
                prefix = t.split('$', 1)[0]
                if len(prefix) < 3 or prefix.endswith('/'):
                    continue
                found |= set(os.path.normpath(p) for p in starting_with(prefix) if is_input(p, outs))
            elif is_input(t, outs):
                found.add(os.path.normpath(t))
    for i in ins:
        if not isfile(i):
            print(f'[bad] check cache: a declared input does not exist: {i}')
            sys.exit(1)
        found.add(os.path.normpath(i))
    # a mutant built by its test's rule: the test is the target make remakes, so it is listed too;
    # a test's own source names the fixtures it opens
    for f in list(found):
        stem = MUTANT.sub('', f)
        if stem != f and isfile(stem):
            found.add(stem)
    for f in list(found):
        if '.' not in os.path.basename(f):
            found |= set(p for p in strings_named(MUTANT.sub('', f) + '.c') if is_input(p, outs))
    return found


def cmd_deps(d, dry, names):
    groups = split_dry(dry)
    missing = [n for n in names if n not in groups]
    if missing:
        print('[bad] check cache: no check-group marker in the dry run for: ' + ' '.join(missing))
        return 1
    os.makedirs(os.path.join(d, 'recipe'), exist_ok=True)
    lines = ['# made by check_cache.py deps from the expanded recipes; not edited by hand\n']
    for n in names:
        ins, outs, text = groups[n]
        recipe = os.path.join(d, 'recipe', n + '.sh')
        write_if_changed(recipe, ''.join(text))
        deps = sorted(inputs_of(text, ins, outs))
        # the input list itself: an input deleted or renamed leaves the list, not a newer file
        listed = os.path.join(d, 'recipe', n + '.inputs')
        write_if_changed(listed, ''.join(p + '\n' for p in deps))
        lines.append(f'{d}/{n}.ok: {recipe} {listed} {d}/toolchain ' + ' '.join(deps) + '\n')
    write_if_changed(os.path.join(d, 'deps.mk'), ''.join(lines))
    return 0


TOOL_COMMANDS = (('--version',), ('ldd', '--version'), ('make', '--version'), ('pkg-config', '--version'))
TOOL_FILES = ('/etc/os-release', '/etc/ssl/certs/ca-bundle.crt', '/etc/ssl/certs/ca-certificates.crt',
              '/etc/resolv.conf')
RPMDB = '/var/lib/rpm/rpmdb.sqlite'


def cmd_toolchain(d, cc):
    """<dir>/toolchain: what the container gives every group, rewritten only when it changed (a
    prerequisite of every stamp). The image's id is not visible inside it, so: the compiler's,
    glibc's, make's, pkg-config's and this python's versions, the package database's size and time
    (any package installed or updated), and the hash of the OS release, CA bundle and resolver."""
    import hashlib
    import subprocess
    out = [f'python {sys.version.split()[0]}']
    for c in TOOL_COMMANDS:
        argv = cc.split() + list(c) if c[0].startswith('-') else list(c)
        try:
            r = subprocess.run(argv, capture_output=True, text=True, timeout=30)
            first = (r.stdout or r.stderr).splitlines()[:1]
            out.append(f'{" ".join(argv)}: ' + (first[0] if first else f'exit {r.returncode}'))
        except (OSError, subprocess.TimeoutExpired) as e:
            out.append(f'{" ".join(argv)}: {type(e).__name__}')
    try:
        st = os.stat(RPMDB)
        out.append(f'{RPMDB}: {st.st_size} bytes, mtime {st.st_mtime_ns}')
    except OSError:
        out.append(f'{RPMDB}: missing')
    for p in TOOL_FILES:
        try:
            with open(p, 'rb') as f:
                out.append(f'{p}: sha256 {hashlib.sha256(f.read()).hexdigest()}')
        except OSError:
            out.append(f'{p}: missing')
    os.makedirs(d, exist_ok=True)
    write_if_changed(os.path.join(d, 'toolchain'), '\n'.join(out) + '\n')
    return 0


def cmd_summary(d, names):
    s = os.path.join(d, 'session')
    ran = [n for n in names if os.path.exists(os.path.join(s, n + '.ran'))]
    cached = [n for n in names if n not in ran and os.path.exists(os.path.join(s, n + '.cached'))]
    failed = [n for n in names if n not in ran and os.path.exists(os.path.join(s, n + '.started'))]
    notrun = [n for n in names if n not in ran and n not in cached and n not in failed]
    print(f'[check] {len(names)} groups: ran {len(ran)}, cached {len(cached)}, failed {len(failed)}, '
          f'not run {len(notrun)}')
    if ran:
        print('[check] ran: ' + ' '.join(ran))
    if failed:
        print('[check] failed: ' + ' '.join(failed))
    if notrun:
        print('[check] not run: ' + ' '.join(notrun))
    return 0


RULE = re.compile(r'^\.check/([a-z0-9-]+)\.ok:\s*$')
# a name after ./, python3 or bash; a path that starts with ../ is taken whole, wherever it stands
NAMED = re.compile(r'(?:(?<!\.)\./|python3 (?:-\S+ )*|bash |(?=\.\./))'
                   r'((?:\.\./)+[A-Za-z0-9_.$/-]+|[A-Za-z0-9_][A-Za-z0-9_.$-]*)')
CASE_CALL = re.compile(r'\$\(call CASE_ONLY,([^,]+),')


def cmd_verify(makefile, depsmk, names):
    rules, cur = {}, None
    for line in open(makefile, encoding='utf-8'):
        line = line.rstrip('\n')
        m = RULE.match(line)
        if m:
            cur = m.group(1)
            rules[cur] = []
        elif cur and line.startswith('\t'):
            rules[cur].append(line[1:])
        elif cur and line.strip() and not line.startswith('\t'):
            cur = None
    deps = {}
    if not os.path.isfile(depsmk):
        print(f'[bad] check cache: {depsmk} is missing (made by `make check`)')
        return 1
    for line in open(depsmk, encoding='utf-8'):
        m = re.match(r'^\S*/([a-z0-9-]+)\.ok:(.*)$', line)
        if m:
            deps[m.group(1)] = set(os.path.normpath(p) for p in m.group(2).split())
    bad = 0
    for n in names:
        r = rules.get(n)
        if r is None:
            print(f'[bad] check-{n}: no .check/{n}.ok rule holds its recipe')
            bad += 1
            continue
        if not r or r[0].strip() != '@$(check_begin)' or r[-1].strip() != '@$(check_end)':
            print(f'[bad] check-{n}: the recipe does not start with @$(check_begin) and end with @$(check_end)')
            bad += 1
        have = deps.get(n)
        if have is None:
            print(f'[bad] check-{n}: no line in {depsmk}')
            bad += 1
            continue
        named = set()
        for l in r:
            if l.lstrip().startswith('@#'):
                continue
            l = CASE_CALL.sub(lambda m: './' + m.group(1) + ' ', l)
            named |= set(NAMED.findall(l))
        for t in sorted(named):
            t = t.rstrip('.')
            if t.endswith('.log'):
                continue
            if '$' in t:
                prefix = t.split('$', 1)[0]
                if not prefix:
                    continue
                if not any(p.startswith(prefix) for p in have):
                    print(f'[bad] check-{n}: nothing named {prefix}* among its prerequisites ({t} in the recipe)')
                    bad += 1
            elif os.path.normpath(t) not in have:
                print(f'[bad] check-{n}: {t} is named in the recipe but not among its prerequisites')
                bad += 1
    if bad:
        return 1
    print(f'[check-cache] {len(names)} groups: every test, script and mutant a recipe names is a prerequisite')
    return 0


def main(argv):
    if len(argv) >= 3 and argv[1] == 'deps':
        return cmd_deps(argv[2], argv[3], argv[4:])
    if len(argv) == 4 and argv[1] == 'toolchain':
        return cmd_toolchain(argv[2], argv[3])
    if len(argv) >= 3 and argv[1] == 'summary':
        return cmd_summary(argv[2], argv[3:])
    if len(argv) >= 4 and argv[1] == 'verify':
        return cmd_verify(argv[2], argv[3], argv[4:])
    print(__doc__)
    return 2


if __name__ == '__main__':
    sys.exit(main(sys.argv))

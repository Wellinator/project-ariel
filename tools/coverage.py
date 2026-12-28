#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - Part III: import coverage across titles, before play.

    coverage.py [--ariel-run PATH] [--names TSV] [--candidates PATH]... [--add-names] [--tsv FILE]
                [--dlsym LOG]... LABEL=TITLE_DIR...

For each title, `ariel-run --coverage TITLE_DIR` links the executable and every module the title
ships (the ones it loads later too) as the loader links them, and lists each import nothing
provides (a module of the title, then Ariel's libraries). This script joins the titles: one row per
library with its class, the count per title and in all of them, and how many of those functions
have a known name.

Names: system/libs/nid_names.tsv first (library and NID, then the NID in any library: the NID is a
hash of the name alone, tools/ps5scan/ps5scan.py nid()); then, with --candidates, every identifier
in those files or directories is hashed (ps5scan.py names) and a match names the NID.

Classes (docs/DECISIONS.md 2026-11-09, the author's decision on import coverage): a library's
default class; single functions of a library may move when the table is reviewed.
  A  pure behaviour: implemented for real
  B  offline / no device: the console's answer in that state (the NP and mouse pattern)
  C  needs the system UI (dialogs): a deterministic answer first; the author decides
  D  a heavy data path (audio / video decode, fonts): one proposal each
  ?  not classified yet

--dlsym LOG: the distinct sceKernelDlsym names a run's log shows as not exported ("[load] dlsym").

Prints counts and function names only, never game content; LABEL is what the table shows (A, B,
C), never a title's ID. --tsv writes every row (label set, library, NID, name, kind, modules): keep
it under private/.
"""
import argparse
import collections
import os
import re
import subprocess
import sys

sys.dont_write_bytecode = True   # never leave a .pyc next to tools/ps5scan
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), 'ps5scan'))
from ps5scan import nid  # noqa: E402

CLASS = {
    # A: pure behaviour
    'libkernel': 'A', 'libScePosix': 'A', 'libSceLibcInternal': 'A', 'libSceLibcInternalExt': 'A',
    'libSceAgc': 'A', 'libSceAgcDriver': 'A', 'libSceVideoOut': 'A', 'libSceSystemService': 'A',
    'libSceJson2': 'A', 'libSceRtc': 'A', 'libScePad': 'A', 'libSceAudioOut2': 'A', 'libSceAmpr': 'A',
    'libSceRazorCpu': 'A', 'libSceCoredump': 'A', 'ulobjmgr': 'A', 'libSceSaveData_native': 'A',
    'libSceUserService': 'A', 'libSceAppContent': 'A', 'libSceConvertKeycode': 'A',
    'libkernel_write_throttling': 'A', 'libSceSystemGesture': 'A', 'libSceFiber': 'A', 'libSceCes': 'A',
    'libSceJobManager': 'A',
    # B: offline / no device
    'libSceNet': 'B', 'libSceNetCtl': 'B', 'libSceHttp': 'B', 'libSceHttp2': 'B', 'libSceSsl': 'B',
    'libSceNpAuth': 'B', 'libSceNpCommerce': 'B', 'libSceNpUtility': 'B', 'libSceNpWebApi2': 'B',
    'libSceNpManager': 'B', 'libSceNpTrophy2': 'B', 'libSceShare': 'B', 'libSceGameLiveStreaming': 'B',
    'libSceVoiceQoS': 'B', 'libScePlayGo': 'B', 'libSceAudioIn': 'B',
    'libSceHmd2': 'B', 'libSceVrTracker2': 'B', 'libSceSharePlay': 'B', 'libSceContentExport': 'B',
    'libSceNpSessionSignaling': 'B', 'libSceKeyboard': 'B', 'libSceRudp': 'B',
    # C: system UI
    'libSceErrorDialog': 'C', 'libSceImeDialog': 'C', 'libSceMsgDialog.native': 'C',
    'libScePlayerInvitationDialog': 'C', 'libSceSaveDataDialog.native': 'C', 'libSceSigninDialog': 'C',
    'libSceVrSetupDialog': 'C', 'libSceWebBrowserDialog': 'C', 'libScePlayGoDialog': 'C',
    # D: heavy data path
    'libSceAjm': 'D', 'libSceAudiodec': 'D', 'libSceAvPlayer': 'D', 'libSceVideodec2': 'D',
    'libSceFont': 'D', 'libSceFontFt': 'D', 'libSceJpegDec': 'D', 'libSceNgs2': 'D', 'libSceAcm': 'D',
}

UNBOUND = re.compile(r'^\[unbound\] (func|data) (\S+) (\S+) slots=(\d+) by=(.*)$')
DLSYM = re.compile(r'\[load\] dlsym \S+ "([^"]*)" \(NID (\S+)\): not exported')


def run_coverage(ariel_run, label, root):
    out = subprocess.run([ariel_run, '--coverage', root], capture_output=True, text=True)
    if out.returncode:
        sys.exit(f'[error] {label}: ariel-run --coverage exit {out.returncode}\n{out.stderr}')
    rows = []
    for line in out.stdout.splitlines():
        m = UNBOUND.match(line)
        if m:
            kind, lib, x, slots, by = m.groups()
            rows.append((kind, lib, x, int(slots), by.split(',') if by else []))
    return rows


def load_names(tsv):
    by_pair, by_nid = {}, {}
    with open(tsv, encoding='utf-8') as f:
        for line in f:
            p = line.rstrip('\r\n').split('\t')
            if len(p) == 3:
                by_pair[(p[1], p[0])] = p[2]
                by_nid.setdefault(p[0], p[2])
    return by_pair, by_nid


POSTFIX = re.compile(r'(?<=.)_nid_(?:postfix|disambig[0-9]+)$')


def candidate_names(paths, wanted):
    ident = re.compile(rb'[A-Za-z_][A-Za-z0-9_]{2,}')
    found = {}
    for root in paths:
        walk = [(os.path.dirname(root), [], [os.path.basename(root)])] if os.path.isfile(root) else os.walk(root)
        for d, _, fs in walk:
            for f in fs:
                try:
                    data = open(os.path.join(d, f), 'rb').read()
                except OSError:
                    continue
                for n in set(ident.findall(data)):
                    # AnyPS5 marks some of its functions with a suffix after the console's name
                    # (core/libs/nid/include/nid/NidPatcherUtils.hpp: _nid_postfix,
                    # _nid_disambig<N>): the NID is the hash of the name before it
                    s = POSTFIX.sub('', n.decode())
                    h = nid(s)
                    if h in wanted and h not in found:
                        found[h] = s
    return found


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    repo = os.path.dirname(here)
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('titles', nargs='*', metavar='LABEL=TITLE_DIR')
    ap.add_argument('--ariel-run', default=os.path.join(repo, 'system', 'ariel-run'))
    ap.add_argument('--names', default=os.path.join(repo, 'system', 'libs', 'nid_names.tsv'))
    ap.add_argument('--candidates', action='append', default=[], metavar='PATH')
    ap.add_argument('--tsv', metavar='FILE')
    ap.add_argument('--add-names', action='store_true',
                    help='append the names --candidates found to the --names file (NID, library, name)')
    ap.add_argument('--dlsym', action='append', default=[], metavar='LOG')
    a = ap.parse_args()

    for log in a.dlsym:
        seen = collections.Counter()
        with open(log, encoding='utf-8', errors='replace') as f:
            for line in f:
                m = DLSYM.search(line)
                if m:
                    seen[(m.group(1), m.group(2))] += 1
        print(f'[dlsym] {os.path.basename(log)}: {sum(seen.values())} failed calls, {len(seen)} distinct names')
        for (name, x), k in sorted(seen.items(), key=lambda kv: (-kv[1], kv[0])):
            print(f'  {k:4d}  {name} ({x})')

    labels, imp = [], {}     # (kind, lib, nid) -> {label: (slots, modules)}
    for t in a.titles:
        label, _, root = t.partition('=')
        labels.append(label)
        for kind, lib, x, slots, by in run_coverage(a.ariel_run, label, root):
            imp.setdefault((kind, lib, x), {})[label] = (slots, by)
    if not labels:
        return 0

    by_pair, by_nid = load_names(a.names)
    name = {}
    for kind, lib, x in imp:
        n = by_pair.get((lib, x)) or by_nid.get(x)
        if n:
            name[(lib, x)] = n
    if a.candidates:
        missing = {x for (_, lib, x) in imp if (lib, x) not in name}
        found = candidate_names(a.candidates, missing)
        added = sorted({(x, lib, found[x]) for kind, lib, x in imp if (lib, x) not in name and x in found})
        for x, lib, n in added:
            name[(lib, x)] = n
        print(f'[names] {len(added)} more named from the candidates')
        if a.add_names and added:
            with open(a.names, 'a', encoding='utf-8', newline='\n') as f:
                for row in added:
                    f.write('\t'.join(row) + '\n')
            print(f'[names] {len(added)} rows appended to {a.names}')

    libs = collections.defaultdict(lambda: {'n': collections.Counter(), 'all': 0, 'named': 0, 'data': 0})
    for (kind, lib, x), per in imp.items():
        r = libs[lib]
        if kind == 'data':
            r['data'] += 1
            continue
        r['all'] += 1
        r['named'] += (lib, x) in name
        for label in per:
            r['n'][label] += 1

    head = '  '.join(f'{lb:>4}' for lb in labels)
    print(f'[coverage] functions nothing provides, by library (union = in any title; named = of the union)')
    print(f'  class  {head}  union  named  data  library')
    tot = collections.Counter()
    by_class = collections.defaultdict(collections.Counter)
    for lib in sorted(libs, key=lambda lb: (CLASS.get(lb, '?'), -libs[lb]['all'], lb)):
        r = libs[lib]
        c = CLASS.get(lib, '?')
        cols = '  '.join(f'{r["n"][lb]:4d}' for lb in labels)
        print(f'  {c:>5}  {cols}  {r["all"]:5d}  {r["named"]:5d}  {r["data"]:4d}  {lib}')
        for lb in labels:
            by_class[c][lb] += r['n'][lb]
        by_class[c]['union'] += r['all']
        tot['union'] += r['all']
        tot['named'] += r['named']
        tot['data'] += r['data']
        for lb in labels:
            tot[lb] += r['n'][lb]
    cols = '  '.join(f'{tot[lb]:4d}' for lb in labels)
    print(f'  {"all":>5}  {cols}  {tot["union"]:5d}  {tot["named"]:5d}  {tot["data"]:4d}')
    print('[coverage] by class:')
    for c in sorted(by_class):
        cols = '  '.join(f'{by_class[c][lb]:4d}' for lb in labels)
        print(f'  {c:>5}  {cols}  {by_class[c]["union"]:5d}')

    if a.tsv:
        with open(a.tsv, 'w', encoding='utf-8', newline='\n') as f:
            f.write('class\tlibrary\tnid\tname\tkind\ttitles\tslots\tmodules\n')
            for (kind, lib, x), per in sorted(imp.items(), key=lambda kv: (kv[0][1], name.get((kv[0][1], kv[0][2]), '~'), kv[0][2])):
                mods = sorted({m for s, by in per.values() for m in by})
                f.write(f'{CLASS.get(lib, "?")}\t{lib}\t{x}\t{name.get((lib, x), "")}\t{kind}\t'
                        f'{",".join(lb for lb in labels if lb in per)}\t{sum(s for s, _ in per.values())}\t{",".join(mods)}\n')
        print(f'[tsv] {len(imp)} rows written to {a.tsv}')
    return 0


if __name__ == '__main__':
    sys.exit(main())

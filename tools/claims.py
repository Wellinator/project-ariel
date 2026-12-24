#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - Part III: which track is implementing which library, across the worktrees.

    claims.py list
    claims.py claim LIBRARY [--nids NID,NID...] [--note TEXT] [--track NAME]
    claims.py release LIBRARY [--commit HASH] [--track NAME]
    claims.py check COVERAGE_TSV [--track NAME]

Two tracks work on missing imports at once (docs/WORKFLOW/parallel-tracks.md, "Parallel tracks"). A versioned
file cannot say who is working on what: each worktree has its own copy and sees the other's only
after a merge. The claims live in private/coverage/claims.tsv instead: private/ is one folder
shared by every worktree (a junction), outside git.

Only "being implemented" is recorded here. The other two states have their own sources and are
not copied: implemented = system/libs/nid_table.c on main; missing = what `ariel-run --coverage`
lists (tools/coverage.py --tsv).

  claim    reserves a library (every function, or the NIDs given) for the track. Refused, exit 1,
           when another track holds an overlapping claim. The same track claiming again adds NIDs.
  release  the lot landed on main: the row becomes "landed" with the commit, and is kept.
  check    reads a coverage TSV and says, per library, how many missing functions are free, held
           by this track, or held by another track (those are not to be started).
  list     every row; a claim older than STALE_DAYS days is marked: ask the author, never take it.

--track defaults to the current git branch. --file (or ARIEL_CLAIMS) names another claims file.
"""
import argparse
import datetime
import os
import subprocess
import sys
import time

STALE_DAYS = 3
COLS = ['library', 'nids', 'track', 'date', 'state', 'commit', 'note']
ALL = '*'


def repo_root():
    return os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def current_track():
    out = subprocess.run(['git', '-C', repo_root(), 'rev-parse', '--abbrev-ref', 'HEAD'],
                         capture_output=True, text=True)
    name = out.stdout.strip()
    if out.returncode != 0 or not name or name == 'HEAD':
        sys.exit('claims: no branch name here; pass --track')
    return name


def load(path):
    rows = []
    if not os.path.exists(path):
        return rows
    with open(path, encoding='utf-8', newline='') as f:
        for n, line in enumerate(f):
            line = line.rstrip('\r\n')
            if n == 0 or not line:
                continue
            cells = line.split('\t')
            cells += [''] * (len(COLS) - len(cells))
            rows.append(dict(zip(COLS, cells)))
    return rows


def save(path, rows):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    tmp = path + '.tmp'
    with open(tmp, 'w', encoding='utf-8', newline='\n') as f:
        f.write('\t'.join(COLS) + '\n')
        for r in rows:
            f.write('\t'.join(r[c] for c in COLS) + '\n')
    os.replace(tmp, path)


class Lock:
    """One writer at a time: an exclusive lock file next to the claims file."""

    def __init__(self, path):
        self.path = path + '.lock'

    def __enter__(self):
        os.makedirs(os.path.dirname(self.path), exist_ok=True)
        for _ in range(100):
            try:
                os.close(os.open(self.path, os.O_CREAT | os.O_EXCL | os.O_WRONLY))
                return self
            except FileExistsError:
                time.sleep(0.1)
        sys.exit('claims: %s is held; if no other session is writing, delete it' % self.path)

    def __exit__(self, *exc):
        os.remove(self.path)


def nid_set(cell):
    return None if cell == ALL else set(x for x in cell.split(',') if x)


def overlaps(a, b):
    """Two NID cells of the same library: '*' overlaps everything."""
    sa, sb = nid_set(a), nid_set(b)
    if sa is None or sb is None:
        return True
    return bool(sa & sb)


def holder(rows, library, nid):
    """The track implementing this function now, or None."""
    for r in rows:
        if r['library'] == library and r['state'] == 'implementing':
            s = nid_set(r['nids'])
            if s is None or nid in s:
                return r['track']
    return None


def age_days(r, today):
    try:
        return (today - datetime.date.fromisoformat(r['date'])).days
    except ValueError:
        return 0


def cmd_list(a, rows):
    today = datetime.date.today()
    if not rows:
        print('claims: none (%s)' % a.file)
        return 0
    for r in rows:
        mark = ''
        if r['state'] == 'implementing' and age_days(r, today) > STALE_DAYS:
            mark = '  STALE (%d days): ask the author, do not take it' % age_days(r, today)
        n = 'all' if r['nids'] == ALL else '%d NIDs' % len(nid_set(r['nids']))
        print('%-12s %-10s %s  %-32s %-8s %s %s%s' % (r['state'], r['track'], r['date'],
              r['library'], n, r['commit'], r['note'], mark))
    return 0


def cmd_claim(a, rows):
    nids = ALL if not a.nids else ','.join(sorted(set(a.nids.split(','))))
    mine = None
    for r in rows:
        if r['library'] != a.library or r['state'] != 'implementing':
            continue
        if r['track'] == a.track:
            mine = r
        elif overlaps(r['nids'], nids) and os.environ.get('ARIEL_CLAIMS_CTL') != 'no-overlap':
            print('claims: REFUSED: %s is being implemented by track %s since %s (%s)' %
                  (a.library, r['track'], r['date'], 'all of it' if r['nids'] == ALL else r['nids']))
            return 1
    if mine:
        if mine['nids'] != ALL:
            mine['nids'] = ALL if nids == ALL else ','.join(sorted(nid_set(mine['nids']) | nid_set(nids)))
        if a.note:
            mine['note'] = a.note
    else:
        rows.append({'library': a.library, 'nids': nids, 'track': a.track,
                     'date': datetime.date.today().isoformat(), 'state': 'implementing',
                     'commit': '', 'note': a.note or ''})
    save(a.file, rows)
    print('claims: %s claimed by %s (%s)' % (a.library, a.track, 'all' if nids == ALL else nids))
    return 0


def cmd_release(a, rows):
    for r in rows:
        if r['library'] == a.library and r['track'] == a.track and r['state'] == 'implementing':
            r['state'] = 'landed'
            r['commit'] = a.commit or ''
            r['date'] = datetime.date.today().isoformat()
            save(a.file, rows)
            print('claims: %s released by %s (landed %s)' % (a.library, a.track, r['commit']))
            return 0
    print('claims: %s has no open claim by %s' % (a.library, a.track))
    return 1


def cmd_check(a, rows):
    per = {}
    with open(a.tsv, encoding='utf-8', newline='') as f:
        head = f.readline().rstrip('\r\n').split('\t')
        li, ni = head.index('library'), head.index('nid')
        for line in f:
            cells = line.rstrip('\r\n').split('\t')
            if len(cells) <= max(li, ni):
                continue
            h = holder(rows, cells[li], cells[ni])
            key = 'free' if h is None else 'mine' if h == a.track else h
            per.setdefault(cells[li], {}).setdefault(key, 0)
            per[cells[li]][key] += 1
    total = {}
    print('%-34s %5s %5s  %s' % ('library', 'free', 'mine', 'held by another track'))
    for lib in sorted(per):
        c = per[lib]
        other = ', '.join('%s %d' % (k, v) for k, v in sorted(c.items()) if k not in ('free', 'mine'))
        print('%-34s %5d %5d  %s' % (lib, c.get('free', 0), c.get('mine', 0), other))
        for k, v in c.items():
            total[k if k in ('free', 'mine') else 'other'] = total.get(k if k in ('free', 'mine') else 'other', 0) + v
    print('%-34s %5d %5d  %d' % ('all', total.get('free', 0), total.get('mine', 0), total.get('other', 0)))
    return 0


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--file', default=os.environ.get('ARIEL_CLAIMS') or
                    os.path.join(repo_root(), 'private', 'coverage', 'claims.tsv'))
    sub = ap.add_subparsers(dest='cmd', required=True)
    sub.add_parser('list')
    p = sub.add_parser('claim')
    p.add_argument('library')
    p.add_argument('--nids')
    p.add_argument('--note')
    p.add_argument('--track')
    p = sub.add_parser('release')
    p.add_argument('library')
    p.add_argument('--commit')
    p.add_argument('--track')
    p = sub.add_parser('check')
    p.add_argument('tsv')
    p.add_argument('--track')
    a = ap.parse_args()
    if a.cmd != 'list' and not a.track:
        a.track = current_track()
    if a.cmd in ('claim', 'release'):
        with Lock(a.file):
            return {'claim': cmd_claim, 'release': cmd_release}[a.cmd](a, load(a.file))
    return {'list': cmd_list, 'check': cmd_check}[a.cmd](a, load(a.file))


if __name__ == '__main__':
    sys.exit(main())

#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Test, end to end, of what a title's start says of its Patches (system/loader/option_file.h, ARIEL_OPTION_FD).

  title_option_answer_test.py TITLE_TUNE_TEST ARIEL_RUN

The launcher's own code (shell/title_tune_test --start: its look, its words, its memory file, its fork) starts the real
ariel-run on a made-up title (--load-only: nothing of the title runs) and says what each row's "last" became. The option
files are beside ariel-run, where both sides look for them on their own."""
import hashlib
import json
import os
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.dont_write_bytecode = True
import title_option_load_test as m  # noqa: E402

LIVE = dict(m.LIVE, id='at-once')
OPTIONS = [m.OPTIONS[0], m.option('reloc', m.w(m.SLOTS[0])), m.option('same-1', m.w(0x60)), m.option('same-2', m.w(0x60)),
           m.option('untouched', m.w(0x70)), LIVE]
ALL = {'good': 'on', 'reloc': 'on', 'same-1': 'on', 'same-2': 'on', 'at-once': 'on'}
RUN = '%s/sys/ariel-run --load-only'
OTHER = bytearray(m.MODULES['eboot.bin'])
OTHER[0x4000] ^= 1
JUDGED = {'good': 'ok', 'reloc': 'relocation', 'same-1': 'options-overlap', 'same-2': 'options-overlap', 'untouched': 'unknown',
          'at-once': 'live-later'}


def every(name):
    return {k: name if k in ALL else 'unknown' for k in JUDGED}


# name: (the stored choices, --early, the command, what each row's last start says)
CASES = {
    'judged': (ALL, False, RUN, JUDGED),
    'before-the-look': (ALL, True, RUN, JUDGED),
    'an-old-name': ({'old-good': 'yes'}, True, RUN, dict(every('unknown'), good='ok')),
    'nothing-chosen': ({}, False, RUN, every('unknown')),
    # the title changes between the look and the start: the runtime's word is the last
    'other-executable': (ALL, False, '%s/sys/swap', every('not-tested')),
    'file-gone': (ALL, False, '%s/sys/no-file', every('no-file')),
    'file-damaged': (ALL, False, '%s/sys/bad-file', every('format')),
    'ends-before': (ALL, False, '%s/sys/no-title', every('unknown')),
    'not-a-runtime': (ALL, False, '/bin/false', every('unknown')),
}
SCRIPTS = {'swap': 'cp "$R/other" "$T/eboot.bin"', 'no-file': 'mv "$F" "$F.away"', 'bad-file': 'sed -i \'s/"format": 1/"format": 2/\' "$F"',
           'no-title': 'rm "$T/eboot.bin"'}


def run(program, runner, name):
    stored, early, command, want = CASES[name]
    with tempfile.TemporaryDirectory(prefix='option-answer-') as root:
        os.makedirs(os.path.join(root, 'user', 'app'))
        os.makedirs(os.path.join(root, 'sys', 'title-options'))
        os.makedirs(os.path.join(root, 'system_data', 'priv', 'mms'))
        m.make_title(os.path.join(root, 'user', 'app'), m.TITLE, m.TITLE)
        shutil.copy(runner, os.path.join(root, 'sys', 'ariel-run'))
        path = os.path.join(root, 'sys', 'title-options', m.TITLE + '.json')
        with open(path, 'w') as f:
            json.dump(m.tree(OPTIONS), f)
        with open(os.path.join(root, 'other'), 'wb') as f:
            f.write(OTHER)
        for script, line in SCRIPTS.items():
            with open(os.path.join(root, 'sys', script), 'w', newline='\n') as f:
                f.write(f'#!/bin/sh\nR="{root}"; T="$R/user/app/{m.TITLE}"; F="{path}"\n{line}\nexec "$R/sys/ariel-run" --load-only "$@"\n')
            os.chmod(os.path.join(root, 'sys', script), 0o755)
        with open(os.path.join(root, 'system_data', 'priv', 'mms', 'ariel-title-options'), 'w', newline='\n') as f:
            f.writelines(f'{m.TITLE} {k} {v}\n' for k, v in stored.items())
        # /bin/false has no option files beside it: the launcher's side needs the real program's folder
        word = command % root if '%s' in command else command
        if name == 'not-a-runtime':
            shutil.copy('/bin/false', os.path.join(root, 'sys', 'false'))
            word = os.path.join(root, 'sys', 'false')
        r = subprocess.run([program, '--start', *(['--early'] if early else []), root, m.TITLE, word], capture_output=True, text=True, timeout=60)
    got = {x.split()[1]: x.split('last=')[1] for x in r.stdout.splitlines() if x.startswith('row ')}
    told = [x for x in r.stdout.splitlines() if x.startswith('[option] ') and 'applied' in x]
    ok = r.returncode == 0 and got == want
    print(f"{'    ' if ok else '[bad] '}{name}: " + ', '.join(f'{k} {v}' for k, v in got.items()))
    if not ok:
        print(f'wanted {want}\nexit {r.returncode}\n{r.stdout[-3000:]}{r.stderr[-1000:]}')
    # the log's lines and the launcher's answer are of the same options
    if ok and name in ('judged', 'before-the-look') and len(told) != 2 * len(ALL) and len(told) != len(ALL):
        print(f'[bad] {name}: {len(told)} lines in the log')
        ok = False
    return ok


def main(argv):
    program, runner = map(os.path.abspath, argv)
    assert hashlib.sha256(bytes(OTHER)).hexdigest() != m.HASHES['eboot.bin']
    bad = sum(not run(program, runner, name) for name in CASES)
    print(f'[option-answer] {len(CASES)} starts of a real ariel-run by the launcher\'s code, {bad} bad')
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

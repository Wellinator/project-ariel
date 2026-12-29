#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Download files pinned by their SHA-256. A file already there and right is not fetched again; a
file whose hash differs is never put in place, and the run fails naming it.

  fetch_pinned.py URLS SHA256 OUT     one file, from the first of the URLs (one argument, spaces) that has it
  fetch_pinned.py --fonts LIST DIR    the system's fonts of system/libs/font_files.h, into DIR

Used by system/fonts.mk (FreeType's source and the Noto files of libSceFont). Nothing it fetches is versioned.
"""
import hashlib
import http.client
import os
import re
import sys
import urllib.request

NOTO = ('https://raw.githubusercontent.com/notofonts/notofonts.github.io/'
        'a58e44862e6921e1d01c0b32360fb54a4d2cfd45/fonts/{family}/hinted/ttf/{name}')
CJK = 'https://raw.githubusercontent.com/notofonts/noto-cjk/523d033d6cb47f4a80c58a35753646f5c3608a78/Sans/OTC/{name}'


def fetch(url, sha, out):
    if os.path.exists(out) and hashlib.sha256(open(out, 'rb').read()).hexdigest() == sha:
        return
    os.makedirs(os.path.dirname(out) or '.', exist_ok=True)
    for u in url.split():
        try:
            with urllib.request.urlopen(u, timeout=60) as r:
                data = r.read()
        except (OSError, http.client.HTTPException) as e:       # the second: a body cut short
            print(f'fetch_pinned: {u}: {e!r}', file=sys.stderr)
            continue
        got = hashlib.sha256(data).hexdigest()
        if got == sha:
            break
        print(f'fetch_pinned: {u}: SHA-256 {got}, not {sha}: not kept', file=sys.stderr)
    else:
        sys.exit(f'fetch_pinned: {out}: not fetched')
    with open(out + '.tmp', 'wb') as f:
        f.write(data)
    os.replace(out + '.tmp', out)
    print(f'fetch_pinned: {out}: {len(data)} bytes')


def main():
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    if sys.argv[1] != '--fonts':
        fetch(*sys.argv[1:])
        return
    rows = re.findall(r'F\("([\w.-]+)", \d+, "([0-9a-f]{64})"\)', open(sys.argv[2], encoding='utf-8').read())
    if not rows:
        sys.exit(f'fetch_pinned: no fonts in {sys.argv[2]}')
    for name, sha in rows:
        fetch((CJK if 'CJK' in name else NOTO).format(family=name.split('-')[0], name=name), sha, os.path.join(sys.argv[3], name))


if __name__ == '__main__':
    main()

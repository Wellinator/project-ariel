#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""The launcher's file calls, locks and waits for a process, by function, against the list of shell/docs/slow-drives.md: a new one fails until it is put
on a job (launcher/slow_io.h) or listed there with why the menu thread may make it.

    python3 -I shell/menu_calls.py            the check, then its controls
    python3 -I shell/menu_calls.py --list     what is found, as the table wants it

Read from the text (no compiler): comments and strings taken out, each call of a name below with the function it is in.
launcher.c and every header of launcher/ it includes, directly or not. A call through a pointer or a macro is not seen:
slow_drive_test sees the calls that are made.
"""
import re
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
DOC = HERE / "docs" / "slow-drives.md"
# the calls that look at a path or at an open file system, and this project's functions that do
CALLS = """open openat opendir fopen freopen stat lstat fstatat statx statfs statvfs access faccessat realpath readlink
 readlinkat nftw ftw scandir glob mkdir rmdir unlink unlinkat remove rename renameat symlink link utimensat truncate chdir chown lchown
 mount umount umount2 sync syncfs inotify_add_watch pthread_join waitpid waitpid_waits pthread_mutex_lock dlopen""".split()
OURS = """copy_place_of copy_mount_of place_moved lib_scan lib_scan_keep lib_signature lib_signature_keep lib_file_at lib_read
 lib_load_cover reg_scan reg_scan_root reg_scan_root_only reg_prune reg_one reg_app reg_is_file reg_is_dir reg_watch_sync reg_watch_drain
 reg_live_init reg_live_step usb_reg_step ariel_title_id_dir copy_ask_check copy_quest_turn copy_quest_same
 copy_target_mount backdrop_load backdrop_get dirsize_walk dirsize_walk_until dmg_walk dmg_one dmg_below dmg_name_of""".split()
# a waitpid without WNOHANG has a name of its own: it waits for the process, so for the drive the process waits for
WAITS = re.compile(r"\bwaitpid(?=\s*\((?![^;]*\bWNOHANG\b))")
NAME = re.compile(r"(?<![\w.>])(" + "|".join(sorted(CALLS + OURS, key=len, reverse=True)) + r")\s*\(")


def bare(text):
    """comments, strings and characters blanked, the lines kept"""
    def blank(m):
        return re.sub(r"[^\n]", " ", m.group(0))
    return re.sub(r'/\*.*?\*/|//[^\n]*|"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'', blank, text, flags=re.S)


def calls(text):
    """[(function, call)] in order; a function begins at a line that is not indented and ends at a '}' in column 1"""
    out, fn = [], None
    lines = [l for l in WAITS.sub("waitpid_waits", bare(text)).split("\n") if not l.startswith("#")]
    for i, l in enumerate(lines):
        if l[:1] not in ("", " ", "\t", "{", "}"):
            head = l
            for more in lines[i + 1:i + 6]:         # a definition's '{' comes before any ';'
                if "{" in head or ";" in head:
                    break
                head += " " + more
            m = re.match(r"[\w\s*]*?\b(\w+)\s*\([^;{]*\)\s*\{", head)
            if m:
                fn = m.group(1)
                if l.count("{") and l.rstrip().endswith("}"):      # on one line
                    out += [(fn, c) for c in NAME.findall(l[l.index("{"):])]
                    fn = None
                continue
        if fn:
            out += [(fn, c) for c in NAME.findall(l)]
        if l.startswith("}"):
            fn = None
    return out


def files(root):
    seen, todo = {}, ["launcher.c"]
    while todo:
        f = todo.pop()
        p = root / f
        if f in seen or not p.is_file():
            continue
        seen[f] = p.read_text(encoding="utf-8")
        todo += re.findall(r'^#include "(\w+\.h)"', seen[f], re.M)
    return seen


def found(texts):
    out = {}
    for f, t in sorted(texts.items()):
        for fn, c in calls(t):
            out.setdefault((f, fn), []).append(c)
    return {k: " ".join(sorted(set(v))) + ("" if len(set(v)) == len(v) else f" ({len(v)})") for k, v in out.items()}


def listed(text):
    """the rows "| `file` | `function` | `calls` | why |" of the document"""
    return {(m[0], m[1]): m[2] for m in re.findall(r"^\| `([\w.]+)` \| `(\w+)` \| `([^`]+)` \| [^|]*\w[^|]* \|$", text, re.M)}


def wrong(texts, doc):
    a, b = found(texts), listed(doc)
    return [f"{f} {fn}: {a.get((f, fn), 'none')} here, {b.get((f, fn), 'not listed')} in {DOC.name}"
            for f, fn in sorted(set(a) | set(b)) if a.get((f, fn)) != b.get((f, fn))]


def main():
    texts = files(HERE / "launcher")
    if "--list" in sys.argv:
        for (f, fn), c in found(texts).items():
            print(f"| `{f}` | `{fn}` | `{c}` | |")
        return 0
    doc = DOC.read_text(encoding="utf-8")
    bad = wrong(texts, doc)
    for b in bad:
        print("[bad] menu calls:", b)
    print(f"[{'bad' if bad else 'ok'}] menu calls: {len(found(texts))} functions with file calls in {len(texts)} files, all listed"
          if not bad else f"[bad] menu calls: {len(bad)} not as listed")
    # controls: each puts a call back on the menu's thread
    copy_turn = "static void copy_turn(struct state *st, const struct title *titles, int nt)\n{\n"
    puts = [("a stat of a title in the copy's turn", copy_turn,
             "\tstruct stat s;\n\tstat(titles[0].dir, &s);\n"),
            ("a place looked at in the question's turn", "static void quest_turn(struct state *st, const struct title *titles, int nt)\n{\n",
             "\tstruct copy_place p;\n\tcopy_place_of(titles[0].dir, &p);\n"),
            ("a lock taken in the copy's turn", copy_turn, "\tpthread_mutex_lock(&g_gclk_mu);\n"),
            ("a helper waited for in the copy's turn", copy_turn, "\twaitpid(-1, NULL, 0);\n"),
            ("the drives' room asked in storage_refresh", "static void storage_refresh(void)\n{\n", "\tstruct statvfs v;\n\tstatvfs(\"/mnt/usb0\", &v);\n")]
    for what, at, add in puts:
        t = dict(texts)
        ok = t["launcher.c"].count(at) == 1
        t["launcher.c"] = t["launcher.c"].replace(at, at + add)
        seen = ok and len(wrong(t, doc)) == len(bad) + 1
        print(f"[{'ok' if seen else 'bad'}] menu calls control: {what}: {'seen' if seen else 'NOT SEEN'}")
        bad += [] if seen else [what]
    # the last one: a reap that does not wait (WNOHANG) made one that does
    t = dict(texts)
    t["title.h"] = t["title.h"].replace("waitpid(r->pid, &st, WNOHANG)", "waitpid(r->pid, &st, 0)")
    seen = any("title_poll: waitpid_waits" in w for w in wrong(t, doc))
    print(f"[{'ok' if seen else 'bad'}] menu calls control: the title's reap without WNOHANG: {'seen' if seen else 'NOT SEEN'}")
    bad += [] if seen else ["WNOHANG"]
    return bool(bad)


if __name__ == "__main__":
    sys.exit(main())

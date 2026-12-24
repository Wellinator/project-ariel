#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - power track S7: every stated run of perf-char deploys on ArielOS (offline).

    python3 -I char_deploy.py PLAN.tests             each stated run: no refusal, nothing run unshipped
    python3 -I char_deploy.py --controls PLAN.tests  each control below must be refused

On ArielOS `ariel test` builds and ships only what the selected cases' command lines name
(tools/ariel.py): os_refusal (no kms, sudo, bash, python3), os_build_targets (every ./<path> is a
program of the plan's area, built by its Makefile; anything else refused) and os_data_files (every
word under tests/, os/, tools/, ... is a file of this tree, shipped; a missing one refused). A script
or program that runs or reads a repository file its case does not name finds nothing on the board
(run 20261130-161404-perf-char, pc-once-grbm: `sh: can't open 'tests/perf/char_fdinfo.sh'`).

For each run the plan's header states (`#   run <id>: python tools/ariel.py test <plan> ...`, both
branch variants of runs 1-4 included), with tools/ariel.py's own functions (imported: its top level
only defines names; main() runs under __main__ alone):
  1. os_refusal is None; os_build_targets and os_data_files raise nothing;
  2. every command is walked (split at && || ; | &): each simple command's first word, after `!`
     and NAME=VALUE words, is a ./program among the build targets, a script run by `sh` or sourced
     by `.` among the shipped files, a program of the image (IMAGE_FILES, each with its source), or
     a busybox applet the commands use (APPLETS); `sh tests/perf/char_case.sh` is walked into: its
     first three arguments are what it runs (FDINFO by sh, SAMPLER and PAIRS as programs, its usage
     line) and its CMD after `--` is walked like any command;
  3. every build target is a program some command runs (a sourced file named ./x would be built,
     and the image build's readelf check refuses a non-ELF);
  4. no script run by sh names a repository path of its own outside comments (it would run or read
     a file no case names);
  5. a program's default input files are named on its command line (DEFAULT_READS); an image file a
     program is given (an absolute path) is one of IMAGE_FILES.
tests/perf/char_states.env is written by run 0c and committed before run 1 (the plan's header, run
0c's note): until then os_data_files refuses the runs that source it (1-A .. 4-B) by its name. That
refusal, and only it, is replaced by a stand-in for the check while the file is missing (said in the
output); every other word of those runs is checked against the tree.

--controls: the same check on the plan text turned back, one defect at a time, to the form before
this check (the case lines of 2026-11-30), then all at once (that text is the old one, line for line): the
helpers dropped from char_case.sh's arguments; `. ./tests/perf/char_states.env`;
`./system/ariel-run ... --names system/libs/nid_names.tsv`; overdraw without --vs / --ps. And a
script that names a path of its own (rule 4). Each must be refused.
Exit 0 every run deploys (or every control refused); 1 a run would not (or a control passed);
3 usage or no stated run.
"""
import os
import re
import shlex
import sys
from pathlib import Path

HERE = os.path.dirname(os.path.abspath(__file__))
TOOLS = os.path.normpath(os.path.join(HERE, "..", "..", "tools"))
sys.path.insert(0, TOOLS)
import ariel                                      # noqa: E402  tools/ariel.py: definitions only

RUN_RE = re.compile(r"^#\s+run\s+(\S+):\s+python\s+tools/ariel\.py\s+test\s+(\S+)\s+(.+?)\s*$")
STATES = "tests/perf/char_states.env"
CHAR_CASE = "tests/perf/char_case.sh"
SEPS = {"&&", "||", ";", "|", "&"}
# busybox applets and shell words the commands run (ArielOS's busybox, os/README/board.md)
APPLETS = {"[", "grep", "kill", "sleep", "cat"}
# the image's own files a command may name by absolute path, each with where the image installs it
IMAGE_FILES = {
    "/system/ariel/system/ariel-run":
        "os/br2-external/package/ariel-run/ariel-run.mk, ARIEL_RUN_INSTALL_TARGET_CMDS",
    "/system/ariel/system/libs/nid_names.tsv":
        "os/br2-external/package/ariel-run/ariel-run.mk, ARIEL_RUN_INSTALL_TARGET_CMDS",
}
# a program's input files read from a default repository path unless named (each its source line)
DEFAULT_READS = {
    "tests/perf/overdraw": (("--vs", "overdraw.c: vs_path = \"tests/perf/tri_vs.asb\""),
                            ("--ps", "overdraw.c: ps_path = \"tests/perf/tri_fs.asb\"")),
}
REPO_PATH = re.compile(r"(?<![\w/.$-])(?:\./)?(?:tests|os|tools|samples|shell|system)/[\w./-]+")


class Fake:
    """ariel.ROOT for os_data_files with char_states.env standing in while it is not committed."""
    def __init__(self, root, missing):
        self.root, self.missing = root, missing

    def __truediv__(self, w):
        return Path(os.path.abspath(__file__)) if w == STATES and w in self.missing else self.root / w


def stated_runs(text, plan):
    return [(rid, rest.split()) for rid, p, rest in
            (m.groups() for m in map(RUN_RE.match, text.splitlines()) if m) if p == plan]


def segments(cmd):
    lx = shlex.shlex(cmd, posix=True, punctuation_chars="&|;")
    lx.whitespace_split = True
    seg = []
    for t in lx:
        if t in SEPS:
            if seg:
                yield seg
            seg = []
        else:
            seg.append(t)
    if seg:
        yield seg


def script_paths(rel):
    """Repository paths a script names outside its comments (rule 4)."""
    out = []
    for ln in (ariel.ROOT / rel).read_text(encoding="utf-8").splitlines():
        code = ln.split("#", 1)[0] if not ln.lstrip().startswith("#!") else ""
        out += REPO_PATH.findall(code)
    return out


def walk(words, area, targets, files, ran, errs, case, script_text=None):
    while words and (words[0] == "!" or re.match(r"^[A-Za-z_][A-Za-z0-9_]*=", words[0])):
        words = words[1:]
    if not words:
        return
    w, args = words[0], words[1:]
    if w in ("sh", "."):
        if not args:
            errs.append(f"{case}: `{w}` with no file")
            return
        s = args[0]
        if s not in files:
            errs.append(f"{case}: {w} {s}: not among the shipped files")
            return
        if w == "sh":
            own = script_text(s) if script_text else script_paths(s)
            if own:
                errs.append(f"{case}: {s} names repository paths of its own: {', '.join(sorted(set(own)))}")
        if w == "sh" and s == CHAR_CASE:
            a = args[1:]
            if len(a) < 6 or "--" not in a:
                errs.append(f"{case}: char_case.sh: not FDINFO SAMPLER PAIRS NAME SECONDS ... -- CMD")
                return
            walk(["sh", a[0]], area, targets, files, ran, errs, case + " (char_case FDINFO)", script_text)
            walk([a[1]], area, targets, files, ran, errs, case + " (char_case SAMPLER)", script_text)
            walk([a[2]], area, targets, files, ran, errs, case + " (char_case PAIRS)", script_text)
            walk(a[a.index("--") + 1:], area, targets, files, ran, errs, case, script_text)
        return
    if w.startswith("./"):
        p = w[2:]
        if not p.startswith(area + "/") or p[len(area) + 1:] not in targets:
            errs.append(f"{case}: runs {w}, not among the build targets")
            return
        ran.add(p[len(area) + 1:])
        for opt, src in DEFAULT_READS.get(p, ()):
            if opt not in args or args.index(opt) + 1 >= len(args) or args[args.index(opt) + 1] not in files:
                errs.append(f"{case}: {w} reads a default file unless {opt} names a shipped one ({src})")
    elif w.startswith("/"):
        if w not in IMAGE_FILES:
            errs.append(f"{case}: runs {w}, not a file of the image this check knows")
            return
    elif w not in APPLETS:
        errs.append(f"{case}: runs {w}: not a program, a shipped script, an image file or a known applet")
        return
    for a in args:
        if a.startswith("/system/") and a not in IMAGE_FILES:
            errs.append(f"{case}: names {a}, not a file of the image this check knows")


def check_text(text, plan, out=print, script_text=None):
    runs = stated_runs(text, plan)
    if not runs:
        out(f"no stated run of {plan}")
        return 3
    real_root = ariel.ROOT
    missing = [STATES] if not (real_root / STATES).is_file() else []
    if missing:
        out(f"note: {STATES} is not in the tree yet (run 0c writes it, committed before run 1): "
            "a stand-in for os_data_files' file test only")
    bad = 0
    for rid, names in runs:
        errs = []
        try:
            why = ariel.os_refusal(plan, text, names)
            if why:
                raise ariel.Fail(why, 3)
            area, targets = ariel.os_build_targets(plan, text, names)
            ariel.ROOT = Fake(real_root, missing)
            try:
                files = ariel.os_data_files(plan, text, names)
            finally:
                ariel.ROOT = real_root
        except ariel.Fail as e:
            out(f"FAIL run {rid}: refused by tools/ariel.py: {e}")
            bad += 1
            continue
        ran = set()
        for name, _, _, cmd, _ in ariel.selected_cases(text, names):
            for seg in segments(cmd):
                walk(seg, area, targets, set(files), ran, errs, name, script_text)
        errs += [f"build target {t}: no command runs it as a program" for t in targets if t not in ran]
        if errs:
            bad += 1
            for e in dict.fromkeys(errs):
                out(f"FAIL run {rid}: {e}")
        else:
            stood = [f for f in files if f in missing]
            out(f"ok: run {rid}: {len(names)} cases, {len(targets)} programs built ({' '.join(targets)}), "
                f"{len(files)} files shipped{' (' + STATES + ' stood in)' if stood else ''}")
    return 1 if bad else 0


def old_form(text, which):
    """The plan's case lines turned back to the form before this check, one defect (or all)."""
    L = []
    for ln in text.split("\n"):
        if ln.startswith("#") or "|" not in ln:
            L.append(ln)
            continue
        if which in ("helpers", "all"):
            ln = ln.replace("sh tests/perf/char_case.sh tests/perf/char_fdinfo.sh ./tests/perf/pc_sample "
                            "./tests/perf/pm_sample ", "sh tests/perf/char_case.sh ")
        if which in ("states", "all"):
            ln = ln.replace(f". {STATES} &&", f". ./{STATES} &&")
        if which in ("ariel-run", "all"):
            ln = ln.replace("/system/ariel/system/ariel-run", "./system/ariel-run").replace(
                "--names /system/ariel/system/libs/nid_names.tsv", "--names system/libs/nid_names.tsv")
        if which in ("overdraw", "all"):
            ln = ln.replace(" --vs tests/perf/tri_vs.asb --ps tests/perf/tri_fs.asb", "")
        L.append(ln)
    return "\n".join(L)


def controls(text, plan):
    quiet = lambda *a: None
    bad = 0
    for which in ("helpers", "states", "ariel-run", "overdraw", "all"):
        t = old_form(text, which)
        if t == text:
            print(f"FAIL control {which}: the plan has no line it changes")
            bad += 1
        elif check_text(t, plan, out=quiet) != 1:
            print(f"FAIL control {which}: the plan turned back was accepted")
            bad += 1
        else:
            print(f"control: {which} turned back: refused")
    # rule 4: char_case.sh as it was (its own `sh tests/perf/char_fdinfo.sh`) must be seen
    hidden = lambda s: (REPO_PATH.findall('sh tests/perf/char_fdinfo.sh "$D/$name.fd0"')
                        if s == CHAR_CASE else script_paths(s))
    if check_text(text, plan, out=quiet, script_text=hidden) != 1:
        print("FAIL control script-path: a char_case.sh naming tests/perf/char_fdinfo.sh itself was accepted")
        bad += 1
    else:
        print("control: a char_case.sh naming tests/perf/char_fdinfo.sh itself: refused")
    return 1 if bad else 0


def main(argv):
    ctl = argv[:1] == ["--controls"]
    if ctl:
        argv = argv[1:]
    if len(argv) != 1 or not argv[0].endswith(".tests"):
        print(__doc__)
        return 3
    path = argv[0]
    plan = os.path.basename(path)[:-len(".tests")]
    text = open(path, encoding="utf-8").read()
    return controls(text, plan) if ctl else check_text(text, plan)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))

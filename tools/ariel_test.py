#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""CPU tests of tools/ariel.py (no board, no container): settings, the board's address, plan
classes, the run shortcuts, JUnit, exit codes, arguments. Each check that decides something has
a control that must come out the other way. Exit 0 when every check passes.

    python3 tools/ariel_test.py
"""

import contextlib
import hashlib
import io
import json
import os
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile
import xml.etree.ElementTree as ET
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ariel  # noqa: E402

FAILED = []


def check(cond, what):
    print(f"[{'ok' if cond else 'FAIL'}] {what}")
    if not cond:
        FAILED.append(what)


def parse(argv):
    """parse_args, (None, exit code) when argparse refuses."""
    try:
        with contextlib.redirect_stderr(io.StringIO()), contextlib.redirect_stdout(io.StringIO()):
            return ariel.build_parser().parse_args(argv), None
    except SystemExit as e:
        return None, e.code


def test_env():
    with tempfile.TemporaryDirectory() as d:
        Path(d, ".env").write_text("# comment\nA=1\nB = \"two words\"\nC='x'\nD=\nE=file\nnot a line\n",
                                   encoding="utf-8")
        e = {"E": "process"}
        check(ariel.load_env(d, e), ".env: read when present")
        check(e.get("A") == "1" and e.get("B") == "two words" and e.get("C") == "x",
              ".env: values, quotes removed")
        check(e.get("E") == "process", ".env: a variable already set wins over the file")
        check(ariel.env("D", e) is None, ".env: an empty value counts as not set")
        check(not ariel.load_env(Path(d, "none"), {}), ".env: absent -> False (control)")
        e2 = {}
        check(ariel.load_first_env([Path(d, "none"), Path(d)], e2) == Path(d) and e2.get("A") == "1",
              ".env: a folder with none takes the first other folder's")
        check(ariel.load_first_env([Path(d, "none")], {}) is None, ".env: none anywhere -> None (control)")


def test_target():
    t, src, opts = ariel.resolve_target(None, {"ARIEL_BC_HOST": "10.0.0.7", "ARIEL_BC_USER": "u"})
    check(t == "u@10.0.0.7" and src == "ARIEL_BC_HOST", "board: user@host from ARIEL_BC_*")
    t, src, _ = ariel.resolve_target("me@1.2.3.4", {"ARIEL_BC_HOST": "10.0.0.7"})
    check(t == "me@1.2.3.4" and src == "--board", "board: --board wins over ARIEL_BC_HOST")
    t, _, opts = ariel.resolve_target(None, {})
    check(t == "bc250" and "Port=22" not in " ".join(opts), "board: the ssh alias when nothing is set")
    _, _, opts = ariel.resolve_target(None, {"ARIEL_BC_HOST": "h", "ARIEL_BC_PORT": "2222",
                                             "ARIEL_BC_KEY": "k"})
    check("Port=2222" in opts and "IdentityFile=k" in opts and "IdentitiesOnly=yes" in opts,
          "board: port and key as -o options (ssh and scp)")
    _, _, a = ariel.resolve_target(None, {"ARIEL_BC_HOST": "10.0.0.7", "ARIEL_BC_USER": "ariel"})
    _, _, b = ariel.resolve_target(None, {"ARIEL_BC_HOST": "10.0.0.7", "ARIEL_BC_USER": "u"})
    check("HostKeyAlias=10.0.0.7.ariel" in a and "HostKeyAlias=10.0.0.7.u" in b,
          "board: one host key entry per user@host (two systems on one address)")
    check(not any(o.startswith("HostKeyAlias=") for o in ariel.resolve_target(None, {})[2]),
          "board: no alias for the ssh config alias (its own HostName rules)")


def test_plan_classes():
    gfx = "# a plan\nx | gfx-ok | 10 | ./prog --seconds 3 |\n"
    check(ariel.plan_needs_you(gfx) is None, "class: a gfx-ok plan with no sudo runs on its own")
    check(ariel.plan_needs_you(gfx + "y | kms | 10 | ./prog |\n") is not None,
          "class: one kms line -> needs you (control)")
    check(ariel.plan_needs_you(gfx + "y | gfx-ok | 10 | sudo ./prog |\n") is not None,
          "class: a sudo command -> needs you")
    check(ariel.plan_needs_you(gfx + "y | gfx-ok | 10 | ./a && sudo ./b |\n") is not None,
          "class: sudo after && -> needs you")
    check(ariel.plan_needs_you(gfx + "y | gfx-ok | 10 | grep sudoers /etc/x |\n") is None,
          "class: the word 'sudoers' is not sudo (control)")
    check(ariel.plan_needs_you("#!clock 1000\n" + gfx) is not None, "class: #!clock -> needs you")
    r = ariel.plan_needs_you("#!attended the author listens\n" + gfx)
    check(r is not None and "listens" in r, "class: #!attended -> needs you, with its reason")
    check(ariel.plan_needs_you("#!attendedx\n" + gfx) is None, "class: only the word 'attended' counts (control)")
    check(ariel.plan_needs_you("# sudo in a comment\n" + gfx) is None,
          "class: sudo in a comment does not count (control)")
    real = {n: ariel.plan_needs_you(ariel.plan_path(n).read_text(encoding="utf-8"))
            for n in ("core", "core-kms", "perf-clock", "graphics", "system", "system-cq", "system-kfd",
                      "shell-audio", "shell-pad")}
    check(real["core"] is None and real["graphics"] is None, "class: the real core and graphics run on their own")
    check(real["core-kms"] is not None and real["perf-clock"] is not None,
          "class: the real core-kms and perf-clock need you")
    check(all(real[n] for n in ("system", "system-cq", "system-kfd", "shell-audio", "shell-pad")),
          "class: the titles, the compute queues, KFD, audio and pad plans need you (#!attended)")
    check(ariel.plan_summary("# Format: x\n# The first line.\n") == "The first line.",
          "listing: the plan's first comment line, the format line skipped")


def test_tables():
    for what, (plan, case, _) in ariel.RUN_SHORTCUTS.items():
        p = ariel.plan_path(plan)
        cases = [c[0] for c in ariel.parse_plan(p.read_text(encoding="utf-8"))[0]] if p.is_file() else []
        check(case in cases, f"run '{what or '(none)'}': plan {plan} has the case {case}")
    for area, d in ariel.PLAN_DIRS.items():
        check((ariel.ROOT / d / "Makefile").is_file(), f"area {area}: {d}/Makefile exists")
    for d in ariel.BUILD_ALL:
        check((ariel.ROOT / d / "Makefile").is_file(), f"build all: {d}/Makefile exists")
    missing = [n for n in ariel.plan_names() if not (ariel.ROOT / ariel.plan_area_dir(n)).is_dir()]
    check(not missing, f"every plan's area folder exists {missing or ''}")
    check(ariel.plan_area_dir("graphics-kms") == "tests/graphics" and ariel.plan_area_dir("system-kfd") == "system",
          "area: <area>-<variant> -> the area's folder, an unlisted area -> its own folder")


def test_junit():
    s = {"run_id": "r1", "phase": "core", "duration_s": "12",
         "tests": [{"name": "a", "status": "PASS", "exit": "0", "duration_s": "1.5"},
                   {"name": "b", "status": "FAIL", "exit": "3", "meaning": "readback", "duration_s": "2"},
                   {"name": "c", "status": "TIMEOUT", "exit": "124", "duration_s": "9"},
                   {"name": "d", "status": "UNVERIFIED", "exit": "0", "duration_s": "1"},
                   {"name": "e", "status": "SKIP", "exit": "-", "duration_s": "0"}]}
    x = ET.fromstring(ariel.junit_xml(s))
    check(x.get("tests") == "5" and x.get("failures") == "2" and x.get("skipped") == "2",
          "junit: 5 cases, FAIL and TIMEOUT failures, UNVERIFIED and SKIP skipped")
    by = {tc.get("name"): tc for tc in x.iter("testcase")}
    check(by["a"].find("failure") is None and by["a"].find("skipped") is None, "junit: PASS has no child")
    check("readback" in by["b"].find("failure").get("message"), "junit: a failure carries the exit meaning")
    check(by["d"].find("skipped") is not None, "junit: UNVERIFIED is not a pass")
    check(ariel.overall_exit("PASS") == 0 and ariel.overall_exit("PARTIAL") == 0
          and ariel.overall_exit("INFO") == 0, "exit: PASS, PARTIAL, INFO -> 0")
    check(ariel.overall_exit("FAIL") == 1 and ariel.overall_exit(None) == 1, "exit: FAIL or nothing -> 1 (control)")


def test_args():
    a, _ = parse(["--board", "x@y", "status"])
    check(a and a.board == "x@y" and a.command == "status", "args: --board before the command is kept")
    a, _ = parse(["status", "--board", "x@y", "--wait"])
    check(a and a.board == "x@y" and a.wait, "args: --board after the command")
    a, _ = parse(["test", "graphics", "cube-kms", "tri-kms", "--no-upload"])
    check(a and a.plan == "graphics" and a.cases == ["cube-kms", "tri-kms"] and a.no_upload,
          "args: test <plan> <case> <case> --no-upload")
    a, _ = parse(["dev", "make", "-C", "sdk", "check"])
    check(a and a.dev_cmd == ["make", "-C", "sdk", "check"] and a.command == "dev",
          "args: dev passes the command untouched")
    a, _ = parse(["run"])
    check(a and a.what == "", "args: run with no argument is the console")
    _, code = parse(["fetch"])
    check(code == 2, "args: an unknown command exits 2 (control)")
    out = io.StringIO()
    with contextlib.redirect_stdout(out), contextlib.redirect_stderr(io.StringIO()):
        rc = ariel.main(["--ci", "run", "nothing-called-this"])
    check(rc == ariel.EXIT_USAGE, "run: an unknown name exits 2 and lists the names")
    with contextlib.redirect_stdout(io.StringIO()):
        rc = ariel.main(["--ci", "test", "no-such-plan"])
    check(rc == ariel.EXIT_USAGE, "test: an unknown plan exits 2")
    with contextlib.redirect_stdout(io.StringIO()):
        rc = ariel.main(["--ci", "test", "core", "no-such-case"])
    check(rc == ariel.EXIT_USAGE, "test: an unknown case exits 2, before any SSH")
    with contextlib.redirect_stdout(io.StringIO()):
        rc = ariel.main(["--ci", "test", "core-kms"])
    check(rc == ariel.EXIT_USAGE, "ci: a plan that needs the author is refused, before any SSH")
    with contextlib.redirect_stdout(io.StringIO()):
        rc = ariel.main(["--ci", "run", "demo"])
    check(rc == ariel.EXIT_USAGE, "ci: run is refused")
    out = io.StringIO()
    with contextlib.redirect_stdout(out):
        rc = ariel.main(["--no-color", "test"])
    text = out.getvalue()
    check(rc == 0 and "Runs on its own" in text and "Needs you" in text
          and text.index("core-kms") > text.index("Needs you") > text.index(" core "),
          "test with no plan: the two lists, core-kms under 'needs you'")


def fails(fn, *a, **kw):
    """The Fail a call raises, None when it does not."""
    try:
        fn(*a, **kw)
    except ariel.Fail as e:
        return e
    return None


def on_fake_tree(script, places):
    """A board script with its folders ('/tmp/', '/etc/', ...) moved to a fake tree's, every one in a
    single pass: on Linux the fake tree is itself under /tmp, so a second replace over the first
    one's result would change the paths it has just written."""
    return re.sub("|".join(re.escape(k) for k in places), lambda m: places[m.group(0)], script)


def test_on_fake_tree():
    """on_fake_tree with a fake tree under /tmp, as on Linux, whatever the host's own temp folder."""
    places = {"/etc/": "/tmp/t1/etc/", "/tmp/": "/tmp/t1/tmp/"}
    s = "cat /etc/a > /tmp/b"
    check(on_fake_tree(s, places) == "cat /tmp/t1/etc/a > /tmp/t1/tmp/b",
          "fake tree: a tree under /tmp keeps its own paths")
    chained = s
    for k, v in places.items():
        chained = chained.replace(k, v)
    check(chained == "cat /tmp/t1/tmp/t1/etc/a > /tmp/t1/tmp/b",
          "fake tree: one replace after the other breaks them (control)")


def test_hot():
    """ariel hot's board script, run by a real sh on a fake /system/ariel/system and /tmp."""
    sha = "0123456789abcdef" * 4
    s = ariel.hot_remote_script([sha, sha])
    check('"' not in s and "'" not in s, "hot: no quote character in the board's script")
    check('"' not in ariel.hot_remote_script(None) and "'" not in ariel.hot_remote_script(None),
          "hot: no quote character in the restore script")
    check(fails(ariel.hot_remote_script, [sha]) is not None
          and fails(ariel.hot_remote_script, [sha, sha.upper()]) is not None,
          "hot: a wrong number of hashes or one not lower-case hex: refused (control)")
    sh = shutil.which("sh")
    if not sh or not shutil.which("sha256sum") or not shutil.which("tar"):
        print("SKIP hot: no sh, sha256sum or tar here (the script's run is not judged)")
        return
    with tempfile.TemporaryDirectory() as d:
        root = Path(d)
        sysd, libs, tmp, fake = root / "sys", root / "sys" / "libs", root / "tmp", root / "bin"
        for p in (libs, tmp, fake):
            p.mkdir(parents=True)
        (sysd / "ariel-run").write_bytes(b"image run")
        (libs / "nid_names.tsv").write_bytes(b"image names")
        new = [("ariel-run", b"new run", hashlib.sha256(b"new run").hexdigest()),
               ("nid_names.tsv", b"new names", hashlib.sha256(b"new names").hexdigest())]
        optd = sysd / "title-options"
        opt = lambda name, data: (f"title-options/{name}.json", data, hashlib.sha256(data).hexdigest())
        options = lambda: {f.name: f.read_bytes() for f in optd.iterdir()} if optd.is_dir() else None

        def run(script, stdin=b"", running=False, broken=()):
            """the script on the fake tree; 'broken': commands replaced by one that fails"""
            script = on_fake_tree(script, {"/system/ariel/system": sysd.as_posix(), "/tmp/": tmp.as_posix() + "/"})
            for p in fake.iterdir():
                p.unlink()
            for name, code in [("pidof", 0 if running else 1)] + [(b, 1) for b in broken]:
                (fake / name).write_text("#!/bin/sh\nexit %d\n" % code, newline="\n")
                (fake / name).chmod(0o755)
            envp = dict(os.environ, PATH=fake.as_posix() + os.pathsep + os.environ.get("PATH", ""))
            r = subprocess.run([sh, "-c", script], input=stdin, capture_output=True, env=envp)
            return r.returncode, r.stdout.decode()

        swap = lambda files, c="abc1234": ariel.hot_remote_script([s for _, _, s in files], c)
        shas = [s for _, _, s in new]
        tar = ariel.hot_tar(new)
        rc, out = run(swap(new), tar, running=True)
        check(rc == ariel.HOT_TITLE_RUNNING and (sysd / "ariel-run").read_bytes() == b"image run",
              "hot: a title running: exit 92, nothing swapped (control)")
        bad = [new[0][2], "f" * 64]
        rc, out = run(ariel.hot_remote_script(bad, "abc1234"), tar)
        check(rc == 1 and "arrived with SHA-256" in out and (sysd / "ariel-run").read_bytes() == b"image run"
              and not (sysd / ".hot-new").exists() and not ariel.hot_verdict(rc, out.splitlines(), bad)[0],
              "hot: a file whose hash is not the build's: exit 1, nothing swapped, not ok (control)")
        rc, out = run(swap(new), tar, broken=("mv",))
        check(rc != 0 and "done:" not in out and (sysd / "ariel-run").read_bytes() == b"image run"
              and not ariel.hot_verdict(rc, out.splitlines(), shas)[0],
              "hot: a failing mv stops the script before any done, not ok (control)")
        shutil.rmtree(tmp / "ariel-hot-orig", ignore_errors=True)
        rc, out = run(swap(new), tar)
        ok, _ = ariel.hot_verdict(rc, out.splitlines(), shas)
        check(rc == 0 and ok and "ARIEL-HOT: done: abc1234" in out and (sysd / "ariel-run").read_bytes() == b"new run"
              and (libs / "nid_names.tsv").read_bytes() == b"new names" and not (sysd / ".hot-new").exists(),
              "hot: both files swapped, the board says done with the commit, the hashes in place match")
        check((tmp / "ariel-hot-orig" / "ariel-run").read_bytes() == b"image run"
              and (tmp / "ariel-hot-orig" / "nid_names.tsv").read_bytes() == b"image names"
              and not (tmp / "ariel-hot-orig.tmp").exists(),
              "hot: the image's files kept whole before the first swap")
        new2 = [("ariel-run", b"newer", hashlib.sha256(b"newer").hexdigest()), new[1]]
        rc, out = run(swap(new2, "def5678-dirty"), ariel.hot_tar(new2))
        check(rc == 0 and (sysd / "ariel-run").read_bytes() == b"newer"
              and "swapped in before: abc1234" in out
              and (tmp / "ariel-hot-orig" / "ariel-run").read_bytes() == b"image run",
              "hot: a second swap names the first one's commit and keeps the image's files")
        check(not ariel.hot_verdict(0, out.splitlines(), shas)[0],
              "hot: done, but a file in place not hashing to what was sent: not ok (control)")
        rc, out = run(ariel.hot_remote_script(None), broken=("cp",))
        check(rc != 0 and (tmp / "ariel-hot-orig" / "ariel-run").read_bytes() == b"image run"
              and (sysd / "ariel-run").read_bytes() == b"newer" and not ariel.hot_verdict(rc, out.splitlines())[0],
              "hot: a failing restore keeps the image's files in their copy, not ok (control)")
        rc, out = run(ariel.hot_remote_script(None))
        check(rc == 0 and ariel.hot_verdict(rc, out.splitlines())[0] and (sysd / "ariel-run").read_bytes() == b"image run"
              and (libs / "nid_names.tsv").read_bytes() == b"image names" and not (tmp / "ariel-hot-orig").exists()
              and not (tmp / "ariel-hot-commit").exists(),
              "hot: --restore puts the image's files back and forgets the swap")
        rc, out = run(ariel.hot_remote_script(None))
        check(rc == 0 and "nothing to restore" in out and ariel.hot_verdict(rc, out.splitlines())[0],
              "hot: --restore with nothing swapped says so")

        # the titles' option files: a set swapped and restored with the program, whatever the image had
        def swap_opts(files, **kw):
            names, hashes = [n for n, _, _ in files[2:]], [s for _, _, s in files]
            rc, out = run(ariel.hot_remote_script(hashes, "abc1234", names), ariel.hot_tar(files), **kw)
            return rc, out, ariel.hot_verdict(rc, out.splitlines(), hashes, names)[0]
        one, two = new + [opt("PPSA00001", b"{1}"), opt("PPSA00002", b"{2}")], new2 + [opt("PPSA00003", b"{3}")]
        rc, out, ok = swap_opts(one)
        check(rc == 0 and ok and options() == {"PPSA00001.json": b"{1}", "PPSA00002.json": b"{2}"},
              "hot: an image with no option files gets the build's, their hashes in place said")
        rc, out = run(ariel.hot_remote_script(None))
        check(rc == 0 and ariel.hot_verdict(rc, out.splitlines())[0] and options() is None
              and (sysd / "ariel-run").read_bytes() == b"image run",
              "hot: --restore takes the option files away again when the image had none")
        optd.mkdir()
        (optd / "PPSA00009.json").write_bytes(b"{image}")
        rc, out, ok = swap_opts(one)
        rc2, out2, ok2 = swap_opts(two)
        check(ok and ok2 and options() == {"PPSA00003.json": b"{3}"} and (sysd / "ariel-run").read_bytes() == b"newer",
              "hot: a second swap leaves only its own option files")
        (optd / "PPSA00001.json").write_bytes(b"{1}")
        left = out2.splitlines() + [f"ARIEL-HOT: in place: title-options/PPSA00001.json {one[2][2]}"]
        check(not ariel.hot_verdict(0, left, [s for _, _, s in two], [two[2][0]])[0],
              "hot: an option file of another build left in place: not ok (control)")
        rc, out = run(ariel.hot_remote_script(None))
        check(rc == 0 and options() == {"PPSA00009.json": b"{image}"} and not (tmp / "ariel-hot-orig").exists()
              and not [p for p in sysd.iterdir() if p.name.startswith("title-options.")],
              "hot: --restore puts the image's own option files back, nothing left beside them")
        # a copy of the image's files made by an older tool: no option folder in it, and what the image had is not known
        for name, had in (("the image's", b"{image}"), ("a build's", b"{3}")):
            for p in optd.iterdir():
                p.unlink()
            (optd / "PPSA00009.json").write_bytes(had)
            orig = tmp / "ariel-hot-orig"
            shutil.rmtree(orig, ignore_errors=True)
            orig.mkdir()
            (orig / "ariel-run").write_bytes(b"image run")
            (orig / "nid_names.tsv").write_bytes(b"image names")
            (sysd / "ariel-run").write_bytes(b"new run")
            rc, out = run(ariel.hot_remote_script(None))
            ok, what = ariel.hot_verdict(rc, out.splitlines())
            check(rc == 0 and ok and "NOT the option files" in what and options() == {"PPSA00009.json": had}
                  and (sysd / "ariel-run").read_bytes() == b"image run" and ariel.HOT_RESTORED not in out.splitlines(),
                  f"hot: --restore from an older tool's copy leaves {name} option files alone and says so")
        rc, out, ok = swap_opts(one)
        rc2, out2 = run(ariel.hot_remote_script(None))
        check(ok and "NOT the option files" in ariel.hot_verdict(rc2, out2.splitlines())[1] and options() is not None,
              "hot: after it a new swap does not take that folder for the image's")
        s, orig = ariel.hot_remote_script(None), f"{ariel.HOT_ORIG}/{ariel.HOT_OPTIONS}"
        there = f"{ariel.HOT_BOARD_DIR}/{ariel.HOT_OPTIONS}.hot"
        cut = s.replace(f"if [ -d {orig} ]", "if true").replace(f"cp -rp {orig} {there}", f"mkdir {there}")
        rc, out = run(cut)
        check(s.count(f"if [ -d {orig} ]") == 2 and f"cp -rp {orig}" not in cut and rc == 0 and options() is None,
              "hot: without that question the restore loses the folder (control)")
        shutil.rmtree(optd, ignore_errors=True)
        optd.mkdir()
        (optd / "PPSA00009.json").write_bytes(b"{image}")
        (sysd / "ariel-run").write_bytes(b"image run")
        shutil.rmtree(tmp / "ariel-hot-orig", ignore_errors=True)
        bad = one[:3] + [(one[3][0], b"{2}", "f" * 64)]
        rc, out, ok = swap_opts(bad)
        check(rc == 1 and not ok and options() == {"PPSA00009.json": b"{image}"} and (sysd / "ariel-run").read_bytes() == b"image run",
              "hot: one option file with a wrong hash: nothing swapped, the program neither (control)")
        check(fails(ariel.hot_remote_script, shas + [sha], "abc1234", ["title-options/../x.json"]) is not None,
              "hot: an option file's name that leaves the folder: refused (control)")
        shutil.rmtree(tmp / "ariel-hot-orig", ignore_errors=True)
        (sysd / "ariel-run").unlink()
        rc, out = run(swap(new), tar)
        check(rc == ariel.HOT_NOT_ARIELOS and not ariel.hot_verdict(rc, out.splitlines(), shas)[0],
              "hot: no ariel-run in its folder (not ArielOS): exit 93, not ok")
        (sysd / "ariel-run").write_bytes(b"image run")
        check(not ariel.hot_verdict(255, [], shas)[0] and not ariel.hot_verdict(0, [], shas)[0],
              "hot: no SSH session, or exit 0 with no closing line: not ok (control)")
        check(fails(ariel.hot_remote_script, shas, "a b") is not None,
              "hot: a commit name with a space: refused (control)")

        hd = root / "hot"
        hd.mkdir()
        for name, data, _ in new:
            (hd / name).write_bytes(data)
        (hd / "SHA256SUMS").write_text("".join(f"{s}  {n}\n" for n, _, s in new), encoding="utf-8")
        check("no option file" in str(fails(ariel.hot_files, hd)), "hot: a build with no option file: refused (control)")
        (hd / "title-options").mkdir()
        (hd / "title-options" / "PPSA00001.json").write_bytes(b"{1}")
        with open(hd / "SHA256SUMS", "a", encoding="utf-8") as f:
            f.write(f"{one[2][2]}  {one[2][0]}\n")
        check([(f[0], f[2]) for f in ariel.hot_files(hd)] == [(n, s) for n, _, s in one[:3]],
              "hot: the build's files and every option file it listed read with their hashes")
        listed = (hd / "SHA256SUMS").read_text(encoding="utf-8")
        for odd in ("PPSA00002.v2.json", "PPSA 00002.json"):
            (hd / "title-options" / odd).write_bytes(b"{2}")
            (hd / "SHA256SUMS").write_text(listed + f"{one[3][2]}  title-options/{odd}\n", encoding="utf-8")
            check(odd in str(fails(ariel.hot_files, hd)), f"hot: an option file named '{odd}' is refused by name, not left out (control)")
        (hd / "SHA256SUMS").write_text(listed, encoding="utf-8")
        (hd / "ariel-run").write_bytes(b"changed")
        check(fails(ariel.hot_files, hd) is not None, "hot: a file changed after its build: refused (control)")


def test_status_stamps():
    """ariel status's commits: the board's part run by a real sh on a fake /etc, /tmp and home, then
    parsed; a stamp removed between two runs must show none, not the earlier value (control)."""
    s = ariel.status_stamp_script()
    check('"' not in s and "'" not in s, "status: no quote character in the board's stamp script")
    sh = shutil.which("sh")
    if not sh or not shutil.which("head"):
        print("SKIP status: no sh or head here (the script's run is not judged)")
        return
    with tempfile.TemporaryDirectory() as d:
        root = Path(d)
        etc, tmp, home = root / "etc", root / "tmp", root / "home"
        for p in (etc, tmp, home / "ariel-lab" / "src"):
            p.mkdir(parents=True)

        def run():
            script = on_fake_tree(s, {"/etc/": etc.as_posix() + "/", "/tmp/": tmp.as_posix() + "/"})
            r = subprocess.run([sh, "-c", script], capture_output=True, cwd=str(home))
            kv = dict(l.split("=", 1) for l in r.stdout.decode().splitlines() if "=" in l)
            return dict(ariel.status_stamps(kv))

        (etc / "arielos-commit").write_text("0a1b2c3d-dirty\n", newline="\n")
        (tmp / "ariel-hot-commit").write_text("abc1234\n", newline="\n")
        (tmp / "ariel-hot-launcher-commit").write_text("def5678\n", newline="\n")
        (home / "ariel-lab" / "src" / ".ariel-commit").write_text("0123abc @ 2026-12-17T10:00:00 from PC\n", newline="\n")
        got = run()
        check(got == {"Image": "0a1b2c3d-dirty", "ariel hot": "abc1234", "Launcher swap": "def5678",
                      "ariel-lab": "0123abc @ 2026-12-17T10:00:00 from PC"},
              f"status: the image's, ariel hot's, the launcher swap's and ariel-lab's commits together ({got})")
        (tmp / "ariel-hot-commit").unlink()
        (etc / "arielos-commit").unlink()
        got = run()
        check(got["ariel hot"].startswith("none") and got["Image"].startswith("none")
              and "abc1234" not in got["ariel hot"] and got["Launcher swap"] == "def5678",
              f"status: a stamp removed shows none, not the earlier value (control) ({got})")
        (etc / "arielos-commit").write_text("a b;rm\n", newline="\n")
        (tmp / "ariel-hot-launcher-commit").write_text("\n", newline="\n")
        got = run()
        check(got["Image"].startswith("unreadable") and got["Launcher swap"].startswith("none"),
              f"status: a stamp that is not a commit name is said unreadable, an empty one none (control) ({got})")
    check(dict(ariel.status_stamps({}))["ariel-lab"].startswith("none"),
          "status: no stamp lines at all (an older board): every row none")


def test_hot_launcher():
    """ariel hot --launcher's board script, run by a real sh on a fake /system/ariel/shell, /tmp,
    /run/ariel and /proc, with PID 1 simulated by shell functions in place of kill and sleep."""
    sha = "0123456789abcdef" * 4
    for s in (ariel.hot_launcher_script(sha), ariel.hot_launcher_script(None)):
        check('"' not in s and "'" not in s, "hot-launcher: no quote character in the board's script")
        check(ariel.HOT_ORIG not in s and ariel.HOT_STAMP not in s and "/system/ariel/system" not in s,
              "hot-launcher: the script never names ariel-run's swap state")
    for s in (ariel.hot_remote_script([sha, sha]), ariel.hot_remote_script(None)):
        check(ariel.HOT_L_ORIG not in s and ariel.HOT_L_STAMP not in s and ariel.HOT_LAUNCHER not in s,
              "hot-launcher: ariel-run's script never names the launcher's swap state")
    check(fails(ariel.hot_launcher_script, sha.upper()) is not None
          and fails(ariel.hot_launcher_script, sha[:-1]) is not None
          and fails(ariel.hot_launcher_script, sha, "a b") is not None,
          "hot-launcher: a hash not 64 lower-case hex, a commit with a space: refused (control)")
    a, _ = parse(["hot", "--launcher", "--restore"])
    b, _ = parse(["hot"])
    check(a is not None and a.launcher and a.restore and b is not None and not b.launcher,
          "hot-launcher: --launcher parsed with --restore; plain hot is ariel-run's (control)")
    sh = shutil.which("sh")
    if not sh or not shutil.which("sha256sum"):
        print("SKIP hot-launcher: no sh or sha256sum here (the script's run is not judged)")
        return
    image, new = b"image launcher", b"new launcher"
    new_sha = hashlib.sha256(new).hexdigest()
    with tempfile.TemporaryDirectory() as d:
        root = Path(d)
        shelld, tmp, run_d, proc, sim, fake = (root / "shell", root / "tmp", root / "run", root / "proc",
                                               root / "sim", root / "bin")
        L = shelld / "ariel_launcher"

        def fresh(swapped=False):
            """the board as booted (or after a first swap): the launcher pid 1111 running"""
            for p in (shelld, tmp, run_d, proc, sim):
                shutil.rmtree(p, ignore_errors=True)
            for p in (shelld, tmp, run_d, proc, sim / "alive", fake):
                p.mkdir(parents=True, exist_ok=True)
            L.write_bytes(image)
            (run_d / "launcher.pid").write_text("1111\n", newline="\n")
            (sim / "alive" / "1111").touch()
            # ariel-run's own swap state, which a launcher swap or restore must leave alone
            (tmp / "ariel-hot-orig").mkdir()
            (tmp / "ariel-hot-orig" / "ariel-run").write_bytes(b"image run")
            (tmp / "ariel-hot-commit").write_text("run123\n", newline="\n")

        # PID 1 simulated: SIGTERM ends a pid (unless sim/ignore) and unlinks the pid file; the next
        # sleep starts pid 4242 from the file in place (sim/stale: the image's bytes instead), unless
        # sim/norestart (PID 1's give-up line in its log); sim/crash ends 4242 at the sleep after.
        S = sim.as_posix()
        prelude = "\n".join([
            "kill() {",
            "  if [ $1 = -0 ]; then [ -f %s/alive/$2 ]; return; fi" % S,
            "  if [ -f %s/ignore ]; then return 0; fi" % S,
            "  rm -f %s/alive/$2 %s/launcher.pid; touch %s/ended" % (S, run_d.as_posix(), S),
            "}",
            "sleep() {",
            "  if [ -f %s/started ] && [ -f %s/crash ]; then rm -f %s/alive/4242; fi" % (S, S, S),
            "  if [ -f %s/ended ] && [ ! -f %s/started ]; then" % (S, S),
            "    if [ -f %s/norestart ]; then" % S,
            "      echo ARIEL-INIT: launcher FAIL gave up: 3 ends in 60 s >> %s/init.log; return 0; fi" % run_d.as_posix(),
            "    mkdir -p %s/4242; touch %s/started %s/alive/4242" % (proc.as_posix(), S, S),
            "    if [ -f %s/stale ]; then printf image > %s/4242/exe; else cp %s %s/4242/exe; fi"
            % (S, proc.as_posix(), L.as_posix(), proc.as_posix()),
            "    echo 4242 > %s/launcher.pid" % run_d.as_posix(),
            "  fi",
            "}", ""])

        def run(script, stdin=b"", running=False, flags=()):
            script = on_fake_tree(script, {"/system/ariel/shell": shelld.as_posix(), "/tmp/": tmp.as_posix() + "/",
                                           "/run/ariel/": run_d.as_posix() + "/", "/proc/": proc.as_posix() + "/"})
            for p in fake.iterdir():
                p.unlink()
            (fake / "pidof").write_text("#!/bin/sh\nexit %d\n" % (0 if running else 1), newline="\n")
            (fake / "pidof").chmod(0o755)
            for fl in flags:
                (sim / fl).touch()
            envp = dict(os.environ, PATH=fake.as_posix() + os.pathsep + os.environ.get("PATH", ""))
            r = subprocess.run([sh, "-c", prelude + script], input=stdin, capture_output=True, env=envp)
            return r.returncode, r.stdout.decode()

        swap = ariel.hot_launcher_script(new_sha, "abc1234")
        restore = ariel.hot_launcher_script(None)
        verdict = lambda rc, out, s=new_sha: ariel.hot_launcher_verdict(rc, out.splitlines(), s)
        run_state_kept = lambda: ((tmp / "ariel-hot-orig" / "ariel-run").read_bytes() == b"image run"
                                  and (tmp / "ariel-hot-commit").is_file())

        fresh()
        rc, out = run(swap, new, running=True)
        check(rc == ariel.HOT_TITLE_RUNNING and L.read_bytes() == image and (sim / "alive" / "1111").exists()
              and not verdict(rc, out)[0], "hot-launcher: a title running: exit 92, nothing swapped or ended (control)")
        fresh()
        (run_d / "launcher.pid").unlink()
        rc, out = run(swap, new)
        check(rc == ariel.HOT_NO_LAUNCHER and L.read_bytes() == image and not verdict(rc, out)[0],
              "hot-launcher: no launcher running: exit 94, nothing swapped")
        fresh()
        (run_d / "launcher-test").touch()
        rc, out = run(swap, new)
        check(rc == ariel.HOT_NO_LAUNCHER and L.read_bytes() == image,
              "hot-launcher: the test stand-in in the launcher's place: exit 94, nothing swapped")
        fresh()
        bad = "f" * 64
        rc, out = run(ariel.hot_launcher_script(bad, "abc1234"), new)
        check(rc == 1 and "arrived with SHA-256" in out and L.read_bytes() == image
              and not (shelld / ".hot-new").exists() and (sim / "alive" / "1111").exists()
              and not verdict(rc, out, bad)[0],
              "hot-launcher: a file whose hash is not the build's: exit 1, nothing swapped or ended, not ok (control)")
        fresh()
        rc, out = run(swap, new, flags=("norestart",))
        ok, what = verdict(rc, out)
        check(rc == ariel.HOT_NO_RESTART and "no new launcher" in out and "gave up" in out and not ok
              and "--restore" in what and "reboot" in what,
              "hot-launcher: no new pid after the end: exit 95, PID 1's give-up line shown, not ok, how to restore (control)")
        fresh()
        rc, out = run(swap, new, flags=("crash",))
        check(rc == ariel.HOT_NO_RESTART and "ended within" in out and not verdict(rc, out)[0],
              "hot-launcher: the new launcher ends right after its start: exit 95, not ok (control)")
        fresh()
        rc, out = run(swap, new, flags=("ignore",))
        check(rc == ariel.HOT_NO_RESTART and "did not end" in out and not verdict(rc, out)[0],
              "hot-launcher: the old launcher not ending after SIGTERM: exit 95, not ok (control)")
        fresh()
        rc, out = run(swap, new, flags=("stale",))
        check(rc == 0 and not verdict(rc, out)[0],
              "hot-launcher: exit 0 but the running binary is not the file in place: not ok (control)")
        fresh()
        rc, out = run(swap, new)
        ok, what = verdict(rc, out)
        check(rc == 0 and ok and "pid 4242" in what and L.read_bytes() == new
              and not (sim / "alive" / "1111").exists() and not (shelld / ".hot-new").exists()
              and "ARIEL-HOT: done: abc1234" in out,
              "hot-launcher: swapped, the old pid ended, a new pid runs the file sent, the board says done")
        check((tmp / "ariel-hot-launcher-orig" / "ariel_launcher").read_bytes() == image
              and not (tmp / "ariel-hot-launcher-orig.tmp").exists()
              and (tmp / "ariel-hot-launcher-commit").read_text().strip() == "abc1234" and run_state_kept(),
              "hot-launcher: the image's launcher kept whole, the commit stamped, ariel-run's swap state untouched")
        check(not ariel.hot_launcher_verdict(0, out.splitlines(), "e" * 64)[0],
              "hot-launcher: done, but the file in place not hashing to what was sent: not ok (control)")
        check(not ariel.hot_launcher_verdict(0, [l for l in out.splitlines() if "running:" not in l], new_sha)[0],
              "hot-launcher: no running line: not ok (control)")
        # a second swap from the state the first left: PID 1's next pid is 4242 again, so it is the old one now
        (sim / "started").unlink()
        newer = b"newer launcher"
        shutil.rmtree(proc / "4242")
        (run_d / "launcher.pid").write_text("1111\n", newline="\n")
        (sim / "alive" / "4242").unlink()
        (sim / "alive" / "1111").touch()
        (sim / "ended").unlink()
        rc, out = run(ariel.hot_launcher_script(hashlib.sha256(newer).hexdigest(), "def5678-dirty"), newer)
        check(rc == 0 and L.read_bytes() == newer and "launcher swapped in before: abc1234" in out
              and (tmp / "ariel-hot-launcher-orig" / "ariel_launcher").read_bytes() == image
              and verdict(rc, out, hashlib.sha256(newer).hexdigest())[0],
              "hot-launcher: a second swap names the first one's commit and keeps the image's launcher")
        (sim / "started").unlink()
        shutil.rmtree(proc / "4242")
        (run_d / "launcher.pid").write_text("1111\n", newline="\n")
        (sim / "alive" / "4242").unlink()
        (sim / "alive" / "1111").touch()
        (sim / "ended").unlink()
        rc, out = run(restore)
        ok, what = ariel.hot_launcher_verdict(rc, out.splitlines())
        check(rc == 0 and ok and "restored" in what and L.read_bytes() == image
              and (proc / "4242" / "exe").read_bytes() == image
              and not (tmp / "ariel-hot-launcher-orig").exists() and not (tmp / "ariel-hot-launcher-commit").exists()
              and run_state_kept(),
              "hot-launcher: --restore puts the image's launcher back, restarts it, forgets the swap, ariel-run's state untouched")
        fresh()
        rc, out = run(restore)
        check(rc == 0 and "nothing to restore" in out and ariel.hot_launcher_verdict(rc, out.splitlines())[0]
              and (sim / "alive" / "1111").exists(),
              "hot-launcher: --restore with nothing swapped says so and ends nothing")
        check(not ariel.hot_launcher_verdict(255, [])[0] and not ariel.hot_launcher_verdict(0, [], new_sha)[0],
              "hot-launcher: no SSH session, or exit 0 with no closing line: not ok (control)")

        hd = root / "hot"
        hd.mkdir()
        (hd / "ariel_launcher").write_bytes(new)
        (hd / "SHA256SUMS").write_text(f"{new_sha}  ariel_launcher\n", encoding="utf-8")
        check([f[2] for f in ariel.hot_files(hd, ("ariel_launcher",))] == [new_sha],
              "hot-launcher: the build's file read with its hash")
        check(fails(ariel.hot_files, hd) is not None,
              "hot-launcher: the launcher's folder read as ariel-run's (no ariel-run in it): refused (control)")
        (hd / "ariel_launcher").write_bytes(b"changed")
        check(fails(ariel.hot_files, hd, ("ariel_launcher",)) is not None,
              "hot-launcher: a file changed after its build: refused (control)")


def test_update():
    # the image's address: Bazzite's host, the image's user, that user@host's host key entry
    e = {"ARIEL_BC_HOST": "10.0.0.7", "ARIEL_BC_USER": "bazzite-user", "ARIEL_BC_KEY": "k"}
    t, opts = ariel.image_target(None, e, user="ariel")
    check(t == "ariel@10.0.0.7", "update: the image's user on ARIEL_BC_HOST, not ARIEL_BC_USER")
    check("HostKeyAlias=10.0.0.7.ariel" in opts and "StrictHostKeyChecking=accept-new" in opts
          and "IdentityFile=k" in opts and "BatchMode=yes" not in opts
          and not any(o.startswith("UserKnownHostsFile") for o in opts),
          "update: the host key entry of ariel@host, as ariel test on ArielOS; the .env key; a password allowed")
    check(not any("bazzite-user" in o for o in opts),
          "update: no option of Bazzite's user (its host key alias) (control)")
    t, opts = ariel.image_target("root@1.2.3.4", e, batch=True)
    check(t == "root@1.2.3.4" and "BatchMode=yes" in opts, "update: --board user@host as given; --ci never asks")
    check(ariel.image_target("1.2.3.4", e)[0] == "ariel@1.2.3.4", "update: --board host gets the image's user")
    login = ariel.os_login()
    check(len(login) == 2 and all(login), "update: the default login read from etc/arielos-login")

    sha = "0123456789abcdef" * 4
    s = ariel.update_remote_script("arielos-0.4-dev.efi", sha)
    check(s.index("command -v ariel-update") < s.index("cat > /tmp/arielos-0.4-dev.efi")
          < s.index(f"ariel-update /tmp/arielos-0.4-dev.efi {sha}") < s.index("exit $rc"),
          "update: the board's script checks for ariel-update, takes the file, runs it, keeps its exit code")
    check("--reboot" not in s and "--reboot /tmp/" in ariel.update_remote_script("a.efi", sha, True),
          "update: --reboot only when asked")
    check('"' not in s and "'" not in s, "update: no quote character in the board's script")
    check(fails(ariel.update_remote_script, "a.efi; reboot", sha) is not None
          and fails(ariel.update_remote_script, "a.efi", sha.upper()) is not None
          and fails(ariel.update_remote_script, "a.efi", sha[:-1]) is not None,
          "update: a name with shell characters, a hash not 64 lower-case hex digits: refused (control)")

    with tempfile.TemporaryDirectory() as d:
        # a git repository for the forward check: A (tag t1) -> B on main, C on a side branch off A
        def git(*a):
            return subprocess.run(["git", "-C", d, "-c", "user.name=t", "-c", "user.email=t@t",
                                   "-c", "commit.gpgsign=false", "-c", "tag.gpgsign=false",
                                   "-c", f"core.hooksPath={Path(d, 'no-hooks').as_posix()}", *a],
                                  capture_output=True, text=True, check=True).stdout.strip()
        git("init", "-q")
        git("checkout", "-q", "-b", "main")
        git("commit", "-q", "--allow-empty", "-m", "A")
        git("tag", "-a", "t1", "-m", "t1")                # annotated: describe ignores a light tag
        A = git("rev-parse", "--short=9", "HEAD")
        git("commit", "-q", "--allow-empty", "-m", "B")
        B = git("describe", "--always", "--dirty")        # t1-1-g<hash>
        git("checkout", "-q", "-b", "side", A)
        git("commit", "-q", "--allow-empty", "-m", "C")
        C = git("rev-parse", "--short=9", "HEAD")
        git("checkout", "-q", "main")
        check(re.fullmatch(r"t1-1-g[0-9a-f]+", B) is not None, f"update: the test repository's describe name ({B})")
        # a tag whose own name ends in -g<hex> is that tag, not a hash (the review of the 2026-12-17 commit); the
        # control: the hash part alone names some other object or none, never A
        git("tag", "rel-gabc1", A)
        A_full = git("rev-parse", f"{A}^{{commit}}")
        check(ariel.describe_to_commit("rel-gabc1", d) == (A_full, None),
              "forward: a tag named like a describe suffix (rel-gabc1) resolves to its own commit")
        check(ariel.describe_to_commit("abc1", d)[0] != A_full,
              "forward: control, the -g part alone (abc1) does not name the tag's commit")

        body = b"MZ" + bytes(range(256)) * 5000          # crosses the 1 MiB read block
        good = Path(d, "arielos-9.9.efi")
        good.write_bytes(body)
        good_stamp = good.with_suffix(".commit")
        good_stamp.write_text(B + "\n", encoding="utf-8")
        want = hashlib.sha256(body).hexdigest()
        side = Path(d, "arielos-9.9.efi.sha256")
        check(ariel.update_file_facts(good) == (len(body), want), "update: the file's size and SHA-256")
        side.write_text(f"{want.upper()}  arielos-9.9.efi\n", encoding="utf-8")
        check(ariel.update_file_facts(good) == (len(body), want), "update: the build's .sha256 agrees")
        side.write_text(f"{'0' * 64}  arielos-9.9.efi\n", encoding="utf-8")
        f = fails(ariel.update_file_facts, good)
        check(f is not None and f.code == ariel.EXIT_USAGE,
              "update: a file that does not match its .sha256 is refused, exit 2 (control)")
        side.unlink()
        img = Path(d, "arielos-9.9.img")
        img.write_bytes(b"\0\0" + body)
        f = fails(ariel.update_file_facts, img)
        check(f is not None and f.code == ariel.EXIT_USAGE, "update: a file with no MZ is refused here (control)")
        check(fails(ariel.update_file_facts, Path(d, "none.efi")) is not None, "update: a missing file is refused")

        # the command end to end, ssh replaced: what is run, what is on its stdin, the exit codes.
        # The fake ssh prints the board script's ready line (unless told not to), collects its
        # stdin and notes a byte written before that line was read.
        seen = {}
        ready_line = b"ARIEL-UPDATE: the running system is 0.4-dev\n"
        real_popen = ariel.subprocess.Popen

        class FakeOut:
            def __init__(self, lines):
                self.lines, self.read = list(lines), []

            def readline(self):
                if not self.lines:
                    return b""
                self.read.append(self.lines.pop(0))
                return self.read[-1]

        class FakeIn:
            def __init__(self, out):
                self.out, self.buf = out, bytearray()

            def write(self, b):
                if ready_line not in self.out.read:
                    seen["early"] = True
                self.buf += b

            def close(self):
                # the go/stop line the board's script reads first, then the file
                buf = bytes(self.buf)
                for word in (b"go\n", b"stop\n"):
                    if buf.startswith(word):
                        seen["word"], buf = word.strip().decode(), buf[len(word):]
                seen["sha"] = hashlib.sha256(buf).hexdigest()
                seen["bytes"] = len(buf)

        class FakeSsh:
            def __init__(self):
                said = seen.get("said", [b"ARIEL-UPDATE: done: BOOTX64.EFI is now ...\n"])
                board = seen.get("board", f"{ariel.BOARD_COMMIT_LINE} {A}\n".encode())
                self.stdout = FakeOut([] if seen.get("silent") else [board, ready_line, *said])
                self.stdin = FakeIn(self.stdout)

            def wait(self):
                return seen["rc"]

        def fake_popen(argv, *a, **kw):
            if argv[0] != "ssh":                   # git worktree list and the like run for real
                return real_popen(argv, *a, **kw)
            seen["argv"] = argv
            return FakeSsh()

        def fake_build(argv, log, live):
            seen["build"] = argv
            if not seen["build_rc"]:
                out = ariel.OS_DIR / "out"
                out.mkdir(parents=True, exist_ok=True)
                (out / f"arielos-{version}.efi").write_bytes(body)
                (out / f"arielos-{version}.commit").write_text(B + "\n", encoding="utf-8")
            return seen["build_rc"]

        def run(rc, cmd, *extra, silent=False, build_rc=0, said=None, board=None):
            seen.clear()
            seen.update(rc=rc, silent=silent, build_rc=build_rc)
            if said is not None:
                seen["said"] = said
            if board is not None:
                seen["board"] = board
            out = io.StringIO()
            with contextlib.redirect_stdout(out), contextlib.redirect_stderr(io.StringIO()):
                r = ariel.main(["--ci", "--board", "1.2.3.4", cmd, *extra])
            seen["out"] = out.getvalue()
            return r

        version = ariel.OS_VERSION_FILE.read_text(encoding="utf-8").strip()
        saved = (ariel.CAPTURES, ariel.OS_DIR, ariel.git_bash, ariel.run_build)
        ariel.subprocess.Popen, ariel.CAPTURES = fake_popen, Path(d, "captures")
        ariel.OS_DIR, ariel.git_bash, ariel.run_build = Path(d, "os"), (lambda: "bash"), fake_build
        try:
            rc = run(0, "sync", str(good))
            check(rc == ariel.EXIT_OK and seen["argv"][0] == "ssh" and seen["argv"][-2].endswith("@1.2.3.4")
                  and seen["sha"] == want
                  and seen["argv"][-1] == ariel.update_remote_script("arielos-9.9.efi", want),
                  "sync: one ssh to the image, the file on its stdin byte for byte, the script with its hash")
            check(str(good) in seen["out"] and f"{len(body)} bytes" in seen["out"] and want in seen["out"],
                  "sync: the file's path, size and SHA-256 printed before sending")
            check("early" not in seen, "sync: no byte written to ssh before the board's ready line")
            check("build" not in seen, "sync: no build")
            rc = run(0, "sync", str(good), "--reboot")
            check(rc == ariel.EXIT_OK and "--reboot /tmp/" in seen["argv"][-1], "sync: --reboot reaches ariel-update")
            check(run(1, "sync", str(good), said=[b"ARIEL-UPDATE: refused: ...\n"]) == ariel.EXIT_FAIL
                  and "the old system is in place" in seen["out"],
                  "sync: ariel-update's refusal exits 1, the old system in place (control)")
            check(run(ariel.UPDATE_NO_ROOM, "sync", str(good), said=[]) == ariel.EXIT_FAIL
                  and "/tmp" in seen["out"] and "the old system is in place" in seen["out"],
                  "sync: the board's /tmp not taking the file (exit 91) exits 1, the old system in place")
            check(run(ariel.UPDATE_NOT_ARIELOS, "sync", str(good), silent=True) == ariel.EXIT_FAIL
                  and not seen.get("bytes") and "Nothing was sent" in seen["out"],
                  "sync: a board with no ariel-update (Bazzite) exits 1, nothing sent, said so (control)")
            check(run(127, "sync", str(good), silent=True) == ariel.EXIT_FAIL
                  and "did not start" in seen["out"] and "refused" not in seen["out"],
                  "sync: a failure before the board's script started is not called a refusal")
            check(run(255, "sync", str(good), "--reboot") == ariel.EXIT_OK,
                  "sync --reboot: 'done:' then ssh cut by the reboot (255) is a swap")
            check(run(255, "sync", str(good)) == ariel.EXIT_OK and "swap was made" in seen["out"],
                  "sync: 'done:' then 255 with no --reboot is a swap (done is said after the swap's sync)")
            check(run(255, "sync", str(good), said=[]) == ariel.EXIT_DROPPED
                  and "not known" in seen["out"],
                  "sync: the session lost after the ready line exits 4, state unknown (control)")
            check(run(0, "sync", str(good), said=[b"ARIEL-UPDATE: nothing to do: ...\n"]) == ariel.EXIT_OK
                  and "nothing to do" in seen["out"] and "updated" not in seen["out"],
                  "sync: ariel-update's 'nothing to do' is reported as such, not as an update")
            check(run(0, "sync", str(good), said=[]) == ariel.EXIT_FAIL,
                  "sync: exit 0 with neither 'done' nor 'nothing to do' is not a success (control)")
            check(run(255, "sync", str(good), silent=True) == ariel.EXIT_OFFLINE and "argv" in seen
                  and not seen.get("bytes") and "early" not in seen,
                  "sync: ssh gone (255) before the ready line exits 3, nothing written (control)")
            check(run(0, "sync", str(good), silent=True) == ariel.EXIT_FAIL and not seen.get("bytes"),
                  "sync: ssh ended with 0 before the ready line is not an update (control)")
            seen.clear()
            FakeIn(FakeOut([ready_line])).write(b"x")
            check("early" in seen, "sync: the fake ssh sees a byte written before the ready line (control)")
            check(run(0, "sync", str(img)) == ariel.EXIT_USAGE and "argv" not in seen,
                  "sync: a file with no MZ exits 2 before any SSH (control)")
            check(parse(["sync", "--build"])[1] == 2 and parse(["sync", str(good), "--build"])[1] == 2,
                  "sync: --build is no option (usage error)")

            # update: the build of this folder, then sync of the file it made
            os_out = ariel.OS_DIR / "out" / f"arielos-{version}.efi"
            rc = run(0, "update")
            check(rc == ariel.EXIT_OK and seen["build"][1:] == [str(ariel.OS_DIR / "build.sh"), "build"]
                  and seen["sha"] == want
                  and seen["argv"][-1] == ariel.update_remote_script(os_out.name, want),
                  f"update: builds, then sends this folder's os/out/arielos-{version}.efi")
            os_out.unlink()
            check(run(0, "update", build_rc=1) == ariel.EXIT_FAIL and "build" in seen and "argv" not in seen,
                  "update: a failed build exits 1, ssh never started (control)")
            check(parse(["update", str(good)])[1] == 2, "update: takes no file (usage error)")
            check(parse(["update", "--build"])[1] == 2, "update: --build is gone (usage error)")
            real_tree = ariel.tree_commit
            try:
                ariel.tree_commit = lambda root: B + "-dirty"
                check(run(0, "update") == ariel.EXIT_FAIL and "build" not in seen and "argv" not in seen
                      and "uncommitted" in seen["out"],
                      "forward: update from a -dirty folder is refused before the build")
                check(run(0, "update", "--force") == ariel.EXIT_OK and "build" in seen and seen.get("word") == "go",
                      "forward: update --force from a -dirty folder builds and sends (control)")
            finally:
                ariel.tree_commit = real_tree
            (ariel.OS_DIR / "out" / f"arielos-{version}.efi").unlink()

            # the board only moves forward: the board's commit (its script's first line) against the
            # image's stamp, in the repository holding the image (A -> B on main, C off A)
            line = lambda c: f"{ariel.BOARD_COMMIT_LINE} {c}\n".encode()
            sent = lambda: seen.get("word") == "go" and seen.get("sha") == want

            def fw(board, stamp, *extra):
                if stamp is None:
                    good_stamp.unlink(missing_ok=True)
                else:
                    good_stamp.write_text(stamp + "\n", encoding="utf-8")
                return run(0, "sync", str(good), *extra, board=board)

            check(fw(line(A), B) == ariel.EXIT_OK and sent() and f"contains the board's {A}" in seen["out"],
                  "forward: B over A (newer on the same line) is installed")
            check(fw(line(A), A) == ariel.EXIT_OK and sent(), "forward: A over A (the same commit, a re-sync) is installed")
            check(fw(line("t1"), B) == ariel.EXIT_OK and sent(), "forward: a board stamped with a bare tag name resolves")
            check(fw(line(B + "-dirty"), B) == ariel.EXIT_OK and sent(),
                  "forward: a -dirty board stamp is judged by its base commit")
            Bh = git("log", "-1", "--format=%h", B.rsplit("-g", 1)[1])
            refusals = (("A over B (older)", line(B), A, f"lacks 1 commit(s) the board ran that landed on main (it is older than them, or on a branch without them): {Bh} B"),
                        ("C over B (another branch)", line(B), C, f"lacks 1 commit(s) the board ran that landed on main (it is older than them, or on a branch without them): {Bh} B"),
                        ("a -dirty image", line(A), B + "-dirty", "uncommitted changes"),
                        ("an image with no stamp", line(A), None, "no commit stamp"),
                        ("an image stamp with no commit name", line(A), "a b;c", "holds no commit name"),
                        ("a board commit unknown to the repository", line("0123456789abc"), B,
                         f"0123456789abc is no commit known to the repository at {good.resolve().parent} (the board's "
                         "commit: from another copy, or from a history that was restarted; if this image is really "
                         "the newer one, use --force, otherwise update this copy first)"),
                        ("a board stamp with no commit name", line("x;y"), B, "holds no commit name"),
                        ("a board that did not say its commit", b"ARIEL-UPDATE: (an older script)\n", B, "did not say its commit"))
            for what, board, stamp, why in refusals:
                rc = fw(board, stamp)
                check(rc == ariel.EXIT_FAIL and seen.get("word") == "stop" and not seen.get("bytes")
                      and why in seen["out"] and "--force" in seen["out"] and "build from current main" in seen["out"]
                      and "the board has" in seen["out"] and "the image has" in seen["out"],
                      f"forward: {what} is refused, 'stop' written, nothing sent, said why and how to proceed")
                check(fw(board, stamp, "--force") == ariel.EXIT_OK and sent()
                      and len([l for l in seen["out"].splitlines() if "--force:" in l]) == 1,
                      f"forward: {what} with --force is installed, the override said in one line")
            # git fails only for the board's commit (the image's resolves first): that says nothing about
            # where the commit came from, so no advice; the control: git running, the commit unknown
            real_run = subprocess.run

            def no_git_for_board(cmd, *a, **k):
                if cmd[0] == "git" and any("0123456789abc" in c for c in cmd):
                    raise OSError("no git")
                return real_run(cmd, *a, **k)
            try:
                subprocess.run = no_git_for_board
                why, dropped = ariel.forward_refusal("0123456789abc", B, d)
            finally:
                subprocess.run = real_run
            check(why == "git could not run (no git)" and dropped is None,
                  "forward: git that cannot run for the board's commit refuses, no advice on a restarted history")
            why, dropped = ariel.forward_refusal("0123456789abc", B, d)
            check("history that was restarted" in why and "use --force" in why and dropped is None,
                  "forward: control, the same commit with git running is unknown and gets the advice")
            real_refusal = ariel.forward_refusal
            try:
                ariel.forward_refusal = lambda board, image, repo: (None, [])
                for what, board, stamp, why in refusals[:-1]:
                    check(fw(board, stamp) == ariel.EXIT_OK and sent(),
                          f"forward: control, {what} with the check disabled is installed")
            finally:
                ariel.forward_refusal = real_refusal
            rc = fw(ariel.BOARD_COMMIT_NONE.encode() + b"\n", B)
            check(rc == ariel.EXIT_OK and sent() and "no commit stamp" in seen["out"]
                  and f"installing {B}" in seen["out"],
                  "forward: a board with no stamp (an image before step A) is accepted with a warning naming the image")
            rc = fw(ariel.BOARD_COMMIT_NONE.encode() + b"\n", B + "-dirty")
            check(rc == ariel.EXIT_FAIL and seen.get("word") == "stop",
                  "forward: a board with no stamp still refuses a -dirty image")
            # a board/<date> batch: M merges main's B and a track's D1, D2 (off B); the board ran M.
            # What must never be lost is what landed on main: while D1, D2 are not on main (the
            # track's test failed, or it has not landed yet), main's B goes back over M, the two
            # dropped with a warning; once they landed (main's merge L), B is refused, L installed.
            Bfull = git("rev-parse", B.rsplit("-g", 1)[1])
            git("checkout", "-q", "-b", "track", Bfull)
            git("commit", "-q", "--allow-empty", "-m", "D1")
            git("commit", "-q", "--allow-empty", "-m", "D2")
            D1, D2 = git("log", "-1", "--format=%h", "HEAD~1"), git("log", "-1", "--format=%h", "HEAD")
            git("checkout", "-q", "-b", "board-batch", A)
            git("merge", "-q", "--no-ff", "-m", "M", Bfull)
            git("merge", "-q", "--no-ff", "-m", "M2", "track")
            M = git("rev-parse", "--short=9", "HEAD")
            git("checkout", "-q", "main")
            dropped_said = lambda: [l for l in seen["out"].splitlines()
                                    if "the board drops 2 commit(s) that never landed on main" in l
                                    and f"{D1} D1" in l and f"{D2} D2" in l and f"installing {B}" in l]
            rc = fw(line(M), B)
            check(rc == ariel.EXIT_OK and sent() and len(dropped_said()) == 1 and "--force" not in seen["out"],
                  "forward: the batch's merge on the board, its track not on main, then main's B is installed "
                  "with no --force, one warning naming D1, D2 as dropped")
            check(fw(line(B), B) == ariel.EXIT_OK and sent() and "drops" not in seen["out"],
                  "forward: nothing dropped, no drop warning (control)")
            real_landed = ariel.landed_on_main
            try:
                ariel.landed_on_main = lambda repo, commits: (set(commits), None)
                rc = fw(line(M), B)
                check(rc == ariel.EXIT_FAIL and seen.get("word") == "stop" and not seen.get("bytes")
                      and "lacks 2 commit(s) the board ran that landed on main" in seen["out"],
                      "forward: control, the same with every commit treated as landed is refused")
            finally:
                ariel.landed_on_main = real_landed
            git("merge", "-q", "--no-ff", "-m", "L", "track")
            L = git("describe", "--always", "--dirty")
            check(fw(line(M), L) == ariel.EXIT_OK and sent() and "drops" not in seen["out"],
                  "forward: the batch's merge on the board, then main with the track landed, is installed")
            # the 2026-12-16 case: the board ran fixes D1, D2 that later landed on main; an older main
            # image (B, built before the landing) would lose them
            rc = fw(line(M), B)
            check(rc == ariel.EXIT_FAIL and seen.get("word") == "stop" and not seen.get("bytes")
                  and "lacks 2 commit(s) the board ran that landed on main" in seen["out"]
                  and f"{D1} D1" in seen["out"] and f"{D2} D2" in seen["out"],
                  "forward: fixes the board ran that landed on main, then an older main image, is refused naming D1, D2")
            try:
                ariel.landed_on_main = lambda repo, commits: (set(), None)
                check(fw(line(M), B) == ariel.EXIT_OK and sent(),
                      "forward: control, the same with nothing treated as landed is installed")
            finally:
                ariel.landed_on_main = real_landed
            real_refusal = ariel.forward_refusal
            try:
                ariel.forward_refusal = lambda board, image, repo: (None, [])
                check(fw(line(M), B) == ariel.EXIT_OK and sent(),
                      "forward: control, the older main image with the check disabled is installed")
            finally:
                ariel.forward_refusal = real_refusal
            # no main branch: there is no way to tell what landed, so a lacking image is refused
            git("branch", "-m", "main", "trunk")
            try:
                rc = fw(line(M), B)
                check(rc == ariel.EXIT_FAIL and seen.get("word") == "stop" and not seen.get("bytes")
                      and "has no main branch" in seen["out"] and "lacks 2 commit(s)" in seen["out"],
                      "forward: a repository with no main branch refuses an image lacking the board's commits, said why")
                check(fw(line(A), B) == ariel.EXIT_OK and sent(),
                      "forward: with no main branch, an image holding the board's commit is still installed (control)")
            finally:
                git("branch", "-m", "trunk", "main")
            for i in range(6):
                git("checkout", "-q", "track")
                git("commit", "-q", "--allow-empty", "-m", f"E{i}")
            git("checkout", "-q", "main")
            why, dropped = ariel.forward_refusal(git("rev-parse", "track"), L, d)
            shown = ariel.shown_commits(dropped or [])
            check(why is None and len(dropped) == 6 and shown.count("; ") == 5 and "and 1 more" in shown,
                  f"forward: six commits that never landed are dropped, at most 5 listed, the rest counted ({shown})")
            git("merge", "-q", "--no-ff", "-m", "L2", "track")
            why, dropped = ariel.forward_refusal(git("rev-parse", "track"), L, d)
            check(why is not None and "lacks 6 commit(s)" in why and why.count("; ") == 5 and "and 1 more" in why,
                  f"forward: at most 5 landed commits listed in a refusal, the rest counted ({why})")
            good_stamp.write_text(B + "\n", encoding="utf-8")
            check(parse(["sync", "--force"])[0].force and not parse(["sync"])[0].force
                  and parse(["update", "--force"])[0].force, "args: sync and update take --force")

            # no argument: the last system built, in this folder or another worktree
            a_root, b_root, c_root = Path(d, "a"), Path(d, "b"), Path(d, "c")
            for r in (a_root, b_root):
                (r / "os" / "out").mkdir(parents=True)
            old = a_root / "os" / "out" / "arielos-0.1.efi"
            new = b_root / "os" / "out" / "arielos-0.2.efi"
            old.write_bytes(b"MZold")
            new.write_bytes(body)
            new.with_suffix(".commit").write_text(B + "\n", encoding="utf-8")
            (b_root / "os" / "out" / "arielos-0.3.img").write_bytes(b"newer, not a system file")
            os.utime(old, (1000000, 1000000))
            os.utime(new, (2000000, 2000000))
            check(ariel.latest_system_file([a_root, b_root, c_root]) == new,
                  "update: the newest arielos-*.efi of the folders, a folder with no os/out skipped")
            os.utime(old, (3000000, 3000000))
            check(ariel.latest_system_file([a_root, b_root]) == old,
                  "update: the write time decides, not the name or the folder order (control)")
            check(ariel.latest_system_file([c_root]) is None, "update: no system built gives None")
            os.utime(old, (1000000, 1000000))
            real_roots = ariel.worktree_roots
            try:
                ariel.worktree_roots = lambda: [a_root, b_root]
                rc = run(0, "sync")
                check(rc == ariel.EXIT_OK and seen.get("sha") == want and "build" not in seen
                      and seen["argv"][-1] == ariel.update_remote_script("arielos-0.2.efi", want),
                      "sync: no argument sends the last system built, with no build")
                rc = run(0, "sync", board=f"{ariel.BOARD_COMMIT_LINE} {L}\n".encode())
                check(rc == ariel.EXIT_FAIL and seen.get("word") == "stop" and not seen.get("bytes")
                      and "arielos-0.2.efi" in seen["out"],
                      "forward: sync with no argument goes through the check (main's L on the board, B newest: refused)")
                ariel.worktree_roots = lambda: [c_root]
                check(run(0, "sync") == ariel.EXIT_USAGE and "argv" not in seen,
                      "sync: no system built exits 2 before any SSH (control)")
            finally:
                ariel.worktree_roots = real_roots
        finally:
            ariel.subprocess.Popen = real_popen
            ariel.CAPTURES, ariel.OS_DIR, ariel.git_bash, ariel.run_build = saved
    roots = ariel.worktree_roots()
    check(roots[0] == ariel.ROOT and len(set(r.resolve() for r in roots)) == len(roots),
          "update: this folder first among the worktrees, none twice")
    a, _ = parse(["sync"])
    check(a and a.file is None and not a.reboot, "args: sync with no argument: the last system built, no reboot")
    a, _ = parse(["update", "--reboot"])
    check(a and a.reboot and not hasattr(a, "file") and not hasattr(a, "build"),
          "args: update takes --reboot and nothing else")


def test_update_script_sh():
    """ariel sync's board script run by a real sh on a fake /etc and /tmp, ariel-update replaced by
    one that keeps the file it got: the board's commit line first, 'go' then the file arrives whole,
    'stop' (or nothing) ends it with exit 94 and no file. Git Bash's sh, not the board's busybox."""
    sh = shutil.which("sh")
    if not sh or not shutil.which("head") or not shutil.which("cat"):
        print("SKIP update script: no sh, head or cat here (its run is not judged)")
        return
    sha = "0123456789abcdef" * 4
    body = bytes(range(256)) * 300 + b"\ngo\nstop\n"
    with tempfile.TemporaryDirectory() as d:
        root = Path(d)
        etc, tmp, fake, got = root / "etc", root / "tmp", root / "bin", root / "got"
        for p in (etc, tmp, fake):
            p.mkdir()
        (fake / "ariel-update").write_text(f"#!/bin/sh\ncp \"$1\" {got.as_posix()}\necho ARIEL-UPDATE: done: $2\n",
                                           newline="\n")
        (fake / "ariel-update").chmod(0o755)
        envp = dict(os.environ, PATH=fake.as_posix() + os.pathsep + os.environ.get("PATH", ""))
        script = on_fake_tree(ariel.update_remote_script("arielos-9.efi", sha),
                              {"/etc/": etc.as_posix() + "/", "/tmp/": tmp.as_posix() + "/"})

        def run(stdin):
            got.unlink(missing_ok=True)
            r = subprocess.run([sh, "-c", script], input=stdin, capture_output=True, env=envp)
            return r.returncode, r.stdout.decode().splitlines()

        (etc / "arielos-commit").write_text("t1-1-gabc1234\n", newline="\n")
        rc, out = run(b"go\n" + body)
        check(rc == 0 and out[0] == f"{ariel.BOARD_COMMIT_LINE} t1-1-gabc1234"
              and out[1].startswith("ARIEL-UPDATE: the running system is")
              and got.is_file() and got.read_bytes() == body and not (tmp / "arielos-9.efi").exists(),
              "update script: the board's commit, the ready line, then after 'go' the file whole to ariel-update")
        rc, out = run(b"stop\n" + body)
        check(rc == ariel.UPDATE_STOPPED and not got.exists() and not (tmp / "arielos-9.efi").exists(),
              "update script: 'stop' ends it with exit 94, nothing kept (control)")
        rc, out = run(b"")
        check(rc == ariel.UPDATE_STOPPED and not got.exists(), "update script: stdin closed with no word ends it, exit 94")
        rc, out = run(body)
        check(rc == ariel.UPDATE_STOPPED and not got.exists(), "update script: the file with no 'go' first is not taken")
        (etc / "arielos-commit").unlink()
        rc, out = run(b"go\n" + body)
        check(rc == 0 and out[0] == ariel.BOARD_COMMIT_NONE and ariel.board_commit_said(out) == (False, None),
              "update script: a board with no stamp says so")
    check(ariel.board_commit_said([f"{ariel.BOARD_COMMIT_LINE} abc"]) == (True, "abc")
          and ariel.board_commit_said([f"{ariel.BOARD_COMMIT_LINE}"]) == (True, "")
          and ariel.board_commit_said(["x"]) == (True, None), "update: the board's commit line parsed")


def test_update_fonts():
    """ariel sync with a list of fonts beside the system file: what is sent, and the board's script run by a
    real sh with the image's own boot-fonts, on a fake board whose mount is a link to a folder."""
    sha256 = lambda b: hashlib.sha256(b).hexdigest()
    sh = shutil.which("sh")
    with tempfile.TemporaryDirectory() as d:
        root = Path(d)
        out, etc, run, tmp, lib, fake, esp = (root / n for n in ("out", "etc", "run", "tmp", "lib", "bin", "esp"))
        for p in (out / "fonts", etc, run, tmp, lib, fake, esp / "ARIEL" / "fonts"):
            p.mkdir(parents=True)
        efi = out / "arielos-9.efi"
        efi.write_bytes(b"MZ new system")
        check(ariel.boot_fonts(efi) == [], "fonts: a system file with no list beside it has none")
        fonts = {"A-Light-11111111.ttc": b"light" * 99, "A-Bold-22222222.ttc": b"bold" * 99}
        for n, b in fonts.items():
            (out / "fonts" / n).write_bytes(b)
        lst = out / "arielos-9.fonts"
        lst.write_text("".join(f"{sha256(b)}  {n}\n" for n, b in fonts.items()), newline="\n")
        rows = ariel.boot_fonts(efi)
        check(rows == [(n, sha256(b)) for n, b in fonts.items()], "fonts: the list beside the system file read")
        names = lambda said: tarfile.open(fileobj=io.BytesIO(ariel.update_tar(efi, rows, said))).getnames()
        always = ["arielos-9.efi", "arielos-9.fonts", "boot-fonts"]
        say = lambda n, b: f"{ariel.BOOT_FONT_LINE} {sha256(b)} {n}"
        check(names([]) == always + [f"fonts/{n}" for n in fonts], "fonts: a board that says none gets all")
        check(names([say(n, b) for n, b in fonts.items()]) == always, "fonts: a board that has them gets none again")
        check(names([say("A-Light-11111111.ttc", fonts["A-Light-11111111.ttc"]), say("A-Bold-22222222.ttc", b"damaged")])
              == always + ["fonts/A-Bold-22222222.ttc"], "fonts: one with another hash on the board is sent (control)")
        (out / "fonts" / "A-Bold-22222222.ttc").write_bytes(b"x")
        check(fails(ariel.update_tar, efi, rows, []) is not None, "fonts: a file that is not the one listed is refused here (control)")
        (out / "fonts" / "A-Bold-22222222.ttc").write_bytes(fonts["A-Bold-22222222.ttc"])
        script = ariel.update_remote_script("arielos-9.efi", sha256(efi.read_bytes()), False, efi.stat().st_size)
        check('"' not in script and "'" not in script, "fonts: no quote character in the board's script")
        if not sh or not shutil.which("sha256sum") or not shutil.which("tar"):
            print("SKIP fonts: no sh, sha256sum or tar here (the script's run is not judged)")
            return
        (run / "esp-dev").write_text("/dev/fake\n", newline="\n")
        prog = {"mount": f'eval "m=\\${{$#}}"; [ -e {root.as_posix()}/busy ] && exit 1; rmdir "$m"; cp -r {esp.as_posix()} "$m"\n',
                "umount": f'rm -rf {esp.as_posix()}; cp -r "$1" {esp.as_posix()}; rm -rf "$1"; mkdir "$1"\n',
                "ariel-update": f'cp "$1" {root.as_posix()}/got; echo ARIEL-UPDATE: done: $2\n', "sync": "exit 0\n"}
        for n, body in prog.items():
            (fake / n).write_text("#!/bin/sh\n" + body, newline="\n")
            (fake / n).chmod(0o755)
        places = {k: v.as_posix() + "/" for k, v in (("/etc/", etc), ("/run/ariel/", run), ("/tmp/", tmp), ("/usr/lib/arielos/", lib))}
        script = on_fake_tree(script, places)
        # the program sent, moved to the fake tree; a file is no block device here
        board_bf = on_fake_tree(ariel.BOOT_FONTS.read_text(encoding="utf-8"), places).replace("[ -b ", "[ -n ")
        envp = dict(os.environ, PATH=fake.as_posix() + os.pathsep + os.environ.get("PATH", ""))
        real_bf, ariel.BOOT_FONTS = ariel.BOOT_FONTS, root / "boot-fonts"
        ariel.BOOT_FONTS.write_text(board_bf, encoding="utf-8", newline="\n")
        try:
            def go(said=()):
                (root / "got").unlink(missing_ok=True)
                r = subprocess.run([sh, "-c", script], input=b"go\n" + ariel.update_tar(efi, rows, said), capture_output=True, env=envp)
                return r.returncode, r.stdout.decode().splitlines()
            on_esp = lambda: {f.name: f.read_bytes() for f in (esp / "ARIEL" / "fonts").iterdir()}
            (esp / "ARIEL" / "fonts" / "A-Bold-22222222.ttc").write_bytes(b"damaged")
            rc, said = go()
            check(rc == 0 and on_esp() == fonts and (root / "got").read_bytes() == efi.read_bytes()
                  and not (tmp / "ariel-update.d").exists(),
                  "fonts: a board older than boot-fonts: the one sent writes them, then its own ariel-update runs")
            check(say("A-Bold-22222222.ttc", b"damaged") in said and said.index(say("A-Bold-22222222.ttc", b"damaged"))
                  < next(i for i, l in enumerate(said) if l.startswith("ARIEL-UPDATE: the running system is")),
                  "fonts: the board says what it holds before the ready line")
            rc, said = go([say(n, b) for n, b in fonts.items()])
            check(rc == 0 and (root / "got").exists() and any("all 2 are on the boot partition" in l for l in said),
                  "fonts: nothing sent for a board that has them, the system replaced")
            if shutil.which("flock"):       # a board of 0.1.1: the two systems' lock is a file that stays
                (lib / "system-slots").write_text("")
                (run / "update.lock").write_text("")
                (esp / "ARIEL" / "fonts" / "A-Bold-22222222.ttc").unlink()
                rc, said = go()
                check(rc == 0 and on_esp() == fonts and (root / "got").exists() and (run / "update.lock").is_file(),
                      "fonts: a board of 0.1.1, its lock file there: written, not refused by it")
                (lib / "system-slots").unlink()
                (run / "update.lock").unlink()
            else:
                print("SKIP fonts: no flock here (a board of 0.1.1 is not judged)")
            (esp / "ARIEL" / "fonts" / "A-Light-11111111.ttc").unlink()
            rc, said = go([say(n, b) for n, b in fonts.items()])
            check(rc == 1 and not (root / "got").exists() and not (tmp / "ariel-update.d").exists(),
                  "fonts: a font missing and not sent: refused, the system not replaced (control)")
            # the session dropped while the board reads its fonts: the last hash ends with the signal of a closed pipe
            real_sum = Path(shutil.which("sha256sum")).as_posix()
            (fake / "sha256sum").write_text(f'#!/bin/sh\n"{real_sum}" "$@"\n[ -e {root.as_posix()}/drop ] && kill -PIPE $(cat {root.as_posix()}/drop)\nexit 0\n',
                                            newline="\n")
            (fake / "sha256sum").chmod(0o755)
            look = run / "fonts-look"
            def dropped(text):
                r = subprocess.run([sh, "-c", f"echo $$ > {root.as_posix()}/drop; {text}"], input=b"", capture_output=True, env=envp)
                (root / "drop").unlink()
                left = (look / "ARIEL").exists()
                shutil.rmtree(look, ignore_errors=True)
                return r.returncode, left
            traps = [p for p in script.split("; ") if p.startswith("trap look_end")]
            check(dropped(script) == (1, False), "fonts: the session dropped while the board looks: its mount is removed")
            rc, left = dropped(script.replace(traps[0], "true"))
            check(len(traps) == 1 and rc != 0 and left, "fonts: without the trap the mount stays (control)")
            (fake / "sha256sum").unlink()
            (root / "busy").write_text("")
            check(go()[0] == 1 and not (root / "got").exists(),
                  "fonts: a boot partition that does not mount: refused, the system not replaced (control)")
        finally:
            ariel.BOOT_FONTS = real_bf


def test_progress():
    P = ariel.Progress
    check(P.bar_text(0, 30_500_000, 0) == "[..........]   0%  0.0 / 30.5 MB  0.0 MB/s", "progress: the bar at 0 %")
    check(P.bar_text(12_810_000, 30_500_000, 4.13) == "[####......]  42%  12.8 / 30.5 MB  3.1 MB/s",
          "progress: the bar at 42 %")
    check(P.bar_text(30_500_000, 30_500_000, 5) == "[##########] 100%  30.5 / 30.5 MB  6.1 MB/s",
          "progress: the bar at 100 %")
    s = io.StringIO()
    p = P(100, live=False, stream=s)
    for done in (0, 10, 30, 30, 60, 99, 100, 100):
        p.advance(done)
    p.finish()
    lines = s.getvalue().splitlines()
    check(len(lines) == 4 and "\r" not in s.getvalue()
          and [ln.split("]")[1].split("%")[0].strip() for ln in lines] == ["30", "60", "99", "100"],
          "progress: not a terminal, one line at each of 25/50/75/100 %, once each, no redraw")
    s = io.StringIO()
    p = P(100, live=True, stream=s)
    p.advance(50, force=True)
    p.advance(100)
    p.finish()
    out = s.getvalue()
    check("\r" in out and out.endswith("\n") and out.count("\n") == 1 and "[##########] 100%" in out,
          "progress: a terminal redraws in place, the last line ends with a newline (control)")
    t = P.spin_text(1, 187, ">>> busybox 1.36.1 Building", 21)
    check(t == "/ 03:07  >>> busybox", "progress: spinner, mm:ss, the last '>>> ' line cut to the width")


def test_build_runner():
    # run_build with a real child process standing in for os/build.sh: the log, the pass-through,
    # the exit code, the tail on a failure
    lines = [f"line {i}" for i in range(40)] + [">>> busybox 1.36.1 Building", "last"]
    prog = "import sys\nfor l in sys.argv[2:]: print(l, flush=True)\nsys.exit(int(sys.argv[1]))"
    with tempfile.TemporaryDirectory() as d:
        log = Path(d, "sub", "os-build.log")
        out, err = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            rc = ariel.run_build([sys.executable, "-I", "-c", prog, "0", *lines], log, live=False)
        check(rc == 0 and log.read_text(encoding="utf-8").splitlines() == lines,
              "build: every line in the log, the folder made")
        check(all(l in out.getvalue() for l in lines) and "\r" not in err.getvalue(),
              "build: not a terminal, the lines pass through, no redraw")
        Path(log).write_text("stale\n", encoding="utf-8")
        out = io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(io.StringIO()):
            rc = ariel.run_build([sys.executable, "-I", "-c", prog, "3", *lines], log, live=True)
        text = log.read_text(encoding="utf-8")
        shown = out.getvalue()
        check(rc == 3 and "stale" not in text, "build: its exit code kept, the log written anew")
        check("line 11" not in shown and "line 12" in shown and "last" in shown,
              "build: a failure in a terminal shows the log's last 30 lines, no more (control)")


def test_arielos():
    """The board booted in ArielOS: the system read, the refusals, what is built and deployed,
    the run's dispatch, the report made on the PC. The runner itself: ariel-run-os-test.sh."""
    sysread = ariel.parse_board_system
    check(sysread("id=buildroot\narielos=1\n") == "arielos", "system: ID=buildroot + /etc/arielos-login -> arielos")
    check(sysread("id=bazzite\narielos=0\n") == "bazzite" and sysread("") == "bazzite",
          "system: anything else -> the Bazzite path (control)")
    try:
        sysread("id=buildroot\narielos=0\n")
        check(False, "system: a Buildroot without /etc/arielos-login is refused")
    except ariel.Fail as e:
        check(e.code == ariel.EXIT_USAGE, "system: a Buildroot without /etc/arielos-login is refused")

    ctx = ariel.plan_path("core-ctxstate").read_text(encoding="utf-8")
    check(ariel.os_refusal("core-ctxstate", ctx, ["readback"]) is None and
          ariel.os_refusal("core-ctxstate", ctx, []) is None, "ArielOS: core-ctxstate is not refused")
    mixed = "a | gfx-ok | 5 | ./tests/core/x |\nb | kms | 5 | ./tests/core/y |\n"
    r = ariel.os_refusal("p", mixed, [])
    check(r and "case b" in r and "kms" in r, "ArielOS: a kms case is refused by name")
    check(ariel.os_refusal("p", mixed, ["a"]) is None, "ArielOS: a kms case not selected does not refuse (control)")
    check("sudo" in (ariel.os_refusal("p", "a | gfx-ok | 5 | ./x && sudo ./y |\n", []) or ""),
          "ArielOS: a sudo command is refused")
    check("#!clock" in (ariel.os_refusal("p", "#!clock 900\n" + mixed, ["a"]) or ""), "ArielOS: #!clock is refused")
    check("bash" in (ariel.os_refusal("p", "a | gfx-ok | 5 | bash tools/x.sh |\n", []) or ""),
          "ArielOS: a bash command is refused")

    check(ariel.os_build_targets("core-ctxstate", ctx, ["readback"]) == ("tests/core", ["ctxstate_probe"]),
          "ArielOS build: core-ctxstate readback -> tests/core, ctxstate_probe")
    for bad in ("a | gfx-ok | 5 | ./system/ariel-run |\n", "a | gfx-ok | 5 | echo hi |\n"):
        try:
            ariel.os_build_targets("core-x", bad, [])
            check(False, f"ArielOS build: refused: {bad.strip()}")
        except ariel.Fail:
            check(True, f"ArielOS build: refused: {bad.strip()}")
    s = ariel.os_build_script("tests/core", ["ctxstate_probe"])
    def src_only_read(script):
        """every /src in the script is the source of a copy into /tmp/ariel-os-build/ or a file
        test of one: with those two forms taken out, no /src is left"""
        rest = re.sub(r"cp -a /src/\S+ /tmp/ariel-os-build/(?:(?!\.\.)[^\s;&|<>])*", "", script)
        rest = re.sub(r"\[ !? ?-f /src/\S+ \]", "", rest)
        return "/src" not in rest
    check("make -B -C /tmp/ariel-os-build/tests/core CC=x86_64-buildroot-linux-gnu-gcc" in s
          and "rm -rf /tmp/ariel-os-build/sdk/build" in s and src_only_read(s),
          "ArielOS build: out of tree (the tree only copied from), every target remade, cross gcc")
    # controls: a write into /src beside an allowed copy, on its line or its own, is seen
    for bad in ("touch /src/x", "cp /tmp/x /src/x", "make -C /src/tests", "cd /src && make", 'cp -a /tmp/x "/src/y"'):
        check(not src_only_read(s.replace("cp -a /src/sdk ", f"{bad}; cp -a /src/sdk ", 1)),
              f"ArielOS build: control, '{bad}' beside the copy is seen")
    # controls: a write glued to an allowed copy's target, or a target that climbs out, is seen
    m = re.search(r"cp -a /src/sdk /tmp/ariel-os-build/\S*", s)
    for bad in (";>/src/x", "/../../src/y"):
        check(m is not None and not src_only_read(s.replace(m.group(0), m.group(0) + bad, 1)),
              f"ArielOS build: control, '{bad}' glued to the copy's target is seen")
    check("readelf -V" in s and "GLIBC_2" in s, "ArielOS build: the glibc symbol versions are checked")
    s2 = ariel.os_build_script("tests/perf", ["overdraw"])
    check("cp -a /src/tests/. /tmp/ariel-os-build/tests/" in s2 and "make -B -C /tmp/ariel-os-build/tests/perf " in s2,
          "ArielOS build: the area's whole top-level folder copied (overdraw includes ../graphics/blend_ref.h)")
    # every "../../X" file an area's Makefile names outside the copied folders is copied (tex_test's
    # tools/texc/tex_pattern.h, scanout's system/libs/fps_overlay.c / .h), and the script stays
    # read-only on /src; control: the same script without those copies misses them
    for area in sorted({str(p.parent.relative_to(ariel.ROOT)).replace("\\", "/")
                        for p in [*ariel.ROOT.glob("tests/*/Makefile"), ariel.ROOT / "system" / "Makefile",
                                  ariel.ROOT / "shell" / "Makefile"] if p.is_file()}):
        sa = ariel.os_build_script(area, ["x"])
        need = ariel.os_outside_files(area)
        miss = [f for f in need if f"cp -a /src/{f} /tmp/ariel-os-build/{f}" not in sa]
        check(not miss and src_only_read(sa), f"ArielOS build: {area}: the {len(need)} file(s) its Makefile "
              f"names outside the copied folders are copied{': missing ' + ', '.join(miss) if miss else ''}")
    for area, f in (("tests/graphics", "tools/texc/tex_pattern.h"), ("tests/agc", "system/libs/fps_overlay.c")):
        check(f in ariel.os_outside_files(area), f"ArielOS build: {area} needs {f} (found by the Makefile scan)")
        cut = ariel.os_build_script(area, ["x"]).replace(f"cp -a /src/{f} /tmp/ariel-os-build/{f}", "true", 1)
        miss = [g for g in ariel.os_outside_files(area) if f"cp -a /src/{g} /tmp/ariel-os-build/{g}" not in cut]
        check(miss == [f], f"ArielOS build: control, {area} without the copy of {f} is seen as missing")
    a = ariel.Ariel(ariel.build_parser().parse_args(["--ci", "test", "core-ctxstate"]))
    seen = []
    a.image_exists = lambda image: True
    a.volume_exists = lambda volume: volume != "ariel-os-build-missing"
    a.engine = lambda: "docker"
    real_run, real_vol = ariel.subprocess.run, ariel.os_build_volume
    ariel.subprocess.run = lambda args, **kw: seen.append(args) or subprocess.CompletedProcess(args, 0, b"tar")
    ariel.os_build_volume = lambda: "ariel-os-build-fake"
    try:
        with contextlib.redirect_stdout(io.StringIO()):
            a.build_os("core-ctxstate", ctx, ["readback"])
        mounts = [seen[0][i + 1] for i, x in enumerate(seen[0]) if x == "-v"] if seen else []
        check(mounts == ["ariel-os-build-fake:/build:ro", f"{ariel.ROOT}:/src:ro"],
              "ArielOS build: this worktree's build volume (os/build.sh volume-name) and the tree, "
              "mounted read only")
        # Control: a worktree whose volume does not exist is refused before any container runs
        # (every worktree read main's volume until 2026-12-17).
        seen.clear()
        ariel.os_build_volume = lambda: "ariel-os-build-missing"
        with contextlib.redirect_stdout(io.StringIO()):
            e = fails(a.build_os, "core-ctxstate", ctx, ["readback"])
        check(e is not None and "ariel-os-build-missing" in str(e) and not seen,
              "ArielOS build: control, a worktree without its build volume is refused, nothing run")
    finally:
        ariel.subprocess.run, ariel.os_build_volume = real_run, real_vol

    with tempfile.TemporaryDirectory() as d:
        bt = io.BytesIO()
        with tarfile.open(fileobj=bt, mode="w") as t:
            info = tarfile.TarInfo("tests/core/ctxstate_probe")
            info.size, info.mode = 4, 0o755
            t.addfile(info, io.BytesIO(b"\x7fELF"))
        ariel.os_upload_tgz(bt.getvalue(), "core-ctxstate", "c @ t\n", Path(d, "u.tgz"))
        with tarfile.open(Path(d, "u.tgz")) as t:
            m = {x.name: x for x in t.getmembers()}
        check(sorted(m) == ["./.ariel-commit", "./tests/core/ctxstate_probe", "./tests/plans/core-ctxstate.tests",
                            "./tools/remote/ariel-run-os.sh"], "ArielOS deploy: only the program, the plan, the runner, the stamp")
        check(m["./tests/core/ctxstate_probe"].mode == 0o755 and m["./tools/remote/ariel-run-os.sh"].mode == 0o755,
              "ArielOS deploy: the program and the runner executable")

    # the data files a case names (blobs, pair files, a script run by sh) go with the programs
    dp = ("a | gfx-ok | 5 | ./tests/perf/clk_test --blob tests/perf/aco/alu_aco.json --csv \"$ARIEL_TESTS_DIR/x.csv\" |\n"
          "b | gfx-ok | 5 | ARIEL_GPU_CEIL=2000 sh tools/remote/ariel-run-os.sh tests/perf/aco/alu_aco.json |\n"
          "c | gfx-ok | 5 | ./tests/perf/clk_test --blob tests/perf/no_such.asb |\n")
    check(ariel.os_data_files("perf-x", dp, ["a", "b"]) == ["tests/perf/aco/alu_aco.json", "tools/remote/ariel-run-os.sh"],
          "ArielOS deploy: the repository files the cases name, once each; no ./program, no $VAR path")
    try:
        ariel.os_data_files("perf-x", dp, ["c"])
        check(False, "ArielOS deploy: a named file missing from the tree is refused (control)")
    except ariel.Fail as e:
        check("tests/perf/no_such.asb" in str(e), "ArielOS deploy: a named file missing from the tree is refused (control)")
    with tempfile.TemporaryDirectory() as d:
        ariel.os_upload_tgz(bt.getvalue(), "core-ctxstate", "c @ t\n", Path(d, "v.tgz"), ["tests/perf/aco/alu_aco.json"])
        with tarfile.open(Path(d, "v.tgz")) as t:
            m = {x.name: x for x in t.getmembers()}
        check("./tests/perf/aco/alu_aco.json" in m and m["./tests/perf/aco/alu_aco.json"].mode == 0o644
              , "ArielOS deploy: a data file shipped, mode 644")

    # the dispatch: ArielOS -> build_os, upload_os, sh ariel-run-os.sh; Bazzite -> today's path
    for system, plan, cases in (("arielos", "core-ctxstate", ["readback"]), ("bazzite", "core-ctxstate", ["readback"]),
                                ("arielos", "core-kms", [])):
        a = ariel.Ariel(ariel.build_parser().parse_args(["--ci", "test", plan, *cases]))
        calls = []
        a.ci = False
        a.require_online = lambda: None
        a.remote_out = lambda cmd: (0, "id=buildroot\narielos=1" if system == "arielos" else "id=bazzite\narielos=0")
        a.build_dirs = lambda dirs, ask_board=True: calls.append("build_dirs")
        a.upload = lambda: calls.append("upload")
        a.build_os = lambda p, t, c: calls.append("build_os") or b""
        a.upload_os = lambda p, tar, data=(): calls.append("upload_os")
        a.remote_tty = lambda cmd: calls.append(re.sub(r" --lead \d+", "", cmd)) or 0   # ARIEL_KMS_LEAD (.env)
        a.fetch = lambda run_id=None: calls.append("fetch") or 0
        try:
            with contextlib.redirect_stdout(io.StringIO()):
                rc = a.run_plan(plan, cases)
        except ariel.Fail as e:
            rc = e.code
        if system == "bazzite":
            check(calls[:2] == ["build_dirs", "upload"] and calls[2].startswith("bash ariel-lab/src/tools/remote/ariel-run.sh "),
                  "dispatch: Bazzite keeps ariel-dev, the whole tree and ariel-run.sh (control)")
        elif plan == "core-kms":
            check(rc == ariel.EXIT_USAGE and calls == [], "dispatch: ArielOS refuses a kms plan before any build")
        else:
            check(calls == ["build_os", "upload_os",
                            "sh ariel-lab/src/tools/remote/ariel-run-os.sh core-ctxstate --only readback", "fetch"],
                  "dispatch: ArielOS -> build_os, upload_os, sh ariel-run-os.sh, fetch")

    # the report of an ArielOS run, made on the PC
    with tempfile.TemporaryDirectory() as d:
        run = Path(d, "20261123-000000-p")
        (run / "tests").mkdir(parents=True)
        (run / "meta.env").write_text("run_id=20261123-000000-p\nphase=p\ncommit=c\nsystem=arielos\n", encoding="utf-8")
        (run / "results.tsv").write_text("a\tgfx-ok\tTIMEOUT\t124\t40.1\t\t\t./x\n", encoding="utf-8")
        (run / "exitcodes.txt").write_text("124 = runner timeout\n", encoding="utf-8")
        (run / "tests" / "a.dmesg").write_text("[ 9.0] amdgpu 0000:01:00.0: ring gfx timeout\n", encoding="utf-8")
        check(ariel.needs_pc_report(run), "report: an ArielOS run without summary.json is made on the PC")
        rc = subprocess.call([sys.executable, "-I", "-B", str(ariel.ROOT / "tools" / "remote" / "ariel-report.py"),
                              str(run)], stdout=subprocess.DEVNULL)
        sm = json.loads((run / "summary.json").read_text(encoding="utf-8")) if (run / "summary.json").is_file() else {}
        t = (sm.get("tests") or [{}])[0]
        check(rc == 0 and t.get("status") == "TIMEOUT" and t.get("exit") == "124" and t.get("meaning") == "runner timeout",
              "report: ariel-report.py reads the ArielOS run (status, exit, meaning)")
        check(not ariel.needs_pc_report(run), "report: once made, not made again (control)")
        (run / "summary.json").unlink()
        (run / "meta.env").write_text("run_id=r\nphase=p\n", encoding="utf-8")
        check(not ariel.needs_pc_report(run), "report: a Bazzite run is not made on the PC (control)")


def test_os_volume():
    """ariel names the worktree's ArielOS build volume by asking os/build.sh (volume-name), where
    the rule lives (its cases and controls: os/build-test.sh)."""
    bash = ariel.git_bash()
    check(bool(bash), "ArielOS volume: a bash to run os/build.sh")
    if not bash:
        return
    said = subprocess.run([bash, str(ariel.OS_DIR / "build.sh"), "volume-name"], stdout=subprocess.PIPE,
                          text=True).stdout.strip()
    check(bool(said) and ariel.os_build_volume() == said,
          f"ArielOS volume: this worktree's is the one os/build.sh names ({said})")
    os.environ["ARIEL_OS_BUILD_VOLUME"] = "ariel-os-build-envtest"
    try:
        check(ariel.os_build_volume() == "ariel-os-build-envtest",
              "ArielOS volume: ARIEL_OS_BUILD_VOLUME reaches build.sh's rule")
    finally:
        del os.environ["ARIEL_OS_BUILD_VOLUME"]
    saved = ariel.OS_DIR
    with tempfile.TemporaryDirectory() as d:
        try:
            ariel.OS_DIR = Path(d)
            for body, want, what in (
                    ('echo "ariel-os-build-from-$1"', "ariel-os-build-from-volume-name", "the name build.sh prints"),
                    ("echo 'not a volume!'", None, "control: a name Docker refuses fails"),
                    ("exit 1", None, "control: build.sh failing fails")):
                with open(Path(d, "build.sh"), "w", encoding="utf-8", newline="") as f:
                    f.write(body + chr(10))
                if want:
                    check(ariel.os_build_volume() == want, f"ArielOS volume: {what}")
                else:
                    check(fails(ariel.os_build_volume) is not None, f"ArielOS volume: {what}")
        finally:
            ariel.OS_DIR = saved


def test_log():
    """ariel log: the default file under private/logs/, --out as given, the arguments."""
    from datetime import datetime
    p = ariel.log_out_path(now=datetime(2026, 12, 2, 13, 4, 5))
    check(p == ariel.ROOT / "private" / "logs" / "board-20261202-130405.log",
          "log: the default file is private/logs/board-YYYYMMDD-HHMMSS.log")
    check((ariel.ROOT / "private") in p.parents, "log: the default never leaves private/")
    check(ariel.log_out_path("x/y.log") == Path("x/y.log"), "log: --out is taken as given (control)")
    a, code = parse(["log"])
    check(code is None and a.command == "log" and a.out is None, "log: 'ariel log' parses, no --out")
    a, code = parse(["log", "--out", "f.log"])
    check(code is None and a.out == "f.log", "log: --out FILE parses")
    _, code = parse(["log", "f.log"])
    check(code is not None, "log: a bare path is refused, only --out writes elsewhere (control)")
    v = ariel.log_verdict
    check(v(0, False, b"L1 a\nL2 b\n")[0], "log: the stream ended by the board is a success")
    check(not v(0, False, b"L1 a\n[log] replaced by a new client\n")[0],
          "log: replaced by a new client is a failure (control)")
    check(not v(0, False, b"L1 a\n\n[log] replaced by a new client\n")[0],
          "log: replaced after a cut line is a failure too")
    check(not v(ariel.LOGCAT_NO_SERVER, False, b"")[0] and not v(255, False, b"")[0] and not v(7, False, b"")[0],
          "log: ariel-logcat's connect failure, no SSH, any other exit: failures")
    check(v(255, True, b"")[0], "log: Ctrl+C is a success whatever ssh's exit")


def test_off():
    """ariel off: busybox poweroff as the image's login over SSH (ArielOS: no sudo, no systemctl),
    then the board must stop answering."""
    user, _ = ariel.os_login()

    def run_off(replies):
        """cmd_off against a fake ssh: replies[i] is (exit, stdout) of the i-th ssh; past the list
        the board no longer answers. Returns (the remote commands, the targets, exit or Fail)."""
        seen, targets = [], []

        def fake_run(argv, **kw):
            seen.append(argv[-1])
            targets.append(argv[-2])
            rc, out = replies[len(seen) - 1] if len(seen) <= len(replies) else (255, "")
            return subprocess.CompletedProcess(argv, rc, out, "")
        a = ariel.Ariel(ariel.build_parser().parse_args(["--ci", "off", "--board", "10.0.0.9"]))
        clock = [1000.0]                    # a fake clock: each sleep moves it
        real_run, real_sleep, real_time = ariel.subprocess.run, ariel.time.sleep, ariel.time.time
        ariel.subprocess.run = fake_run
        ariel.time.sleep = lambda s: clock.__setitem__(0, clock[0] + s)
        ariel.time.time = lambda: clock[0]
        try:
            with contextlib.redirect_stdout(io.StringIO()):
                try:
                    res = a.cmd_off()
                except ariel.Fail as e:
                    res = e
        finally:
            ariel.subprocess.run, ariel.time.sleep, ariel.time.time = real_run, real_sleep, real_time
        return seen, targets, res

    seen, targets, res = run_off([(0, "ok"), (0, "")])
    check(res == ariel.EXIT_OK and seen == ["echo ok", "poweroff", "echo ok"],
          "off: the board answers, poweroff is sent, then it stops answering: success")
    check(set(targets) == {f"{user}@10.0.0.9"}, "off: as the image's login (etc/arielos-login)")
    check(not any("sudo" in c or "systemctl" in c for c in seen), "off: no sudo, no systemctl (ArielOS)")
    seen, _, res = run_off([(0, "ok"), (255, "")])
    check(res == ariel.EXIT_OK and seen[1] == "poweroff", "off: ssh cut by the board's own shutdown (255) is fine")
    # controls: each failure is seen
    seen, _, res = run_off([])
    check(isinstance(res, ariel.Fail) and seen == ["echo ok"], "off: control, a board that does not answer: "
          "refused, nothing sent")
    seen, _, res = run_off([(0, "ok"), (127, "")])
    check(isinstance(res, ariel.Fail) and seen == ["echo ok", "poweroff"],
          "off: control, poweroff failing (exit 127) is a failure")
    _, _, res = run_off([(0, "ok"), (0, "")] + [(0, "ok")] * 30)
    check(isinstance(res, ariel.Fail), "off: control, a board still answering after 60 s is a failure")


def test_frame():
    sock = "/tmp/ariel-ctl-4242/sock"
    good = "ok /tmp/ariel-ctl-4242/frame-3.bin 1920 1080 tiled 1920 0x8000000022000000 8847360 61234 copy_ms=4.125"
    f = ariel.parse_frame_reply(good, sock)
    check(f["path"] == "/tmp/ariel-ctl-4242/frame-3.bin" and f["name"] == "frame-3" and f["w"] == 1920 and
          f["h"] == 1080 and f["layout"] == "tiled" and f["pitch"] == 1920 and f["pf"] == "0x8000000022000000" and
          f["bytes"] == 8847360 and f["ms"] == 61234 and f["copy_ms"] == "4.125", "frame: the reply's fields")
    # controls: each must be refused
    for what, reply, s in (
            ("another run's directory", good.replace("ctl-4242/frame", "ctl-4243/frame"), sock),
            ("a path outside the run's directory", good.replace("/tmp/ariel-ctl-4242/frame-3.bin", "/etc/passwd"), sock),
            ("a name other than frame-<n>.bin", good.replace("frame-3.bin", "frame-3.bin;rm"), sock),
            ("an error reply", "error frame-2 still pending (no flip sampled since it was asked)", sock),
            ("no reply", "", sock),
            ("a field missing", good.replace(" copy_ms=4.125", ""), sock),
            ("a bad layout", good.replace(" tiled ", " swizzled "), sock),
            ("not a socket of a run", good, "/tmp/x/sock")):
        check(fails(ariel.parse_frame_reply, reply, s), f"frame: {what} refused")
    a, code = parse(["frame", sock])
    check(code is None and a.command == "frame" and a.scale == "480x270" and a.run is None and
          a.runner == ariel.FRAME_RUNNER_DEFAULT and a.note == "", "frame: arguments and defaults")
    a, code = parse(["frame", sock, "--note", "press up: focus to the first entry"])
    check(code is None and a.note == "press up: focus to the first entry", "frame: --note")
    # route.txt's line: the status's fields, the note, one line whatever the note holds
    line = ariel.route_line(f, "frame-3.png", "ok t=7.1 flips=187 opens=7110", "press up\nthen\rcross")
    check(line == "frame-3.png  t=61.2s copy=4.125ms  t=7.1 flips=187 opens=7110  | press up then cross\n",
          "frame: route.txt line")
    check(ariel.route_line(f, "frame-3.png", "", "").endswith("(status: no answer)\n"),
          "frame: route.txt line with no status answer")

    def rotate_ok(rotate):
        """the oldest folders go, the current, the newest 4, files and links stay"""
        with tempfile.TemporaryDirectory() as d:
            base = Path(d)
            for i in range(7):
                (base / f"run{i}").mkdir()
                ariel.nav_mark(base / f"run{i}")
            (base / "run0" / "frame-1.png").write_bytes(b"x")
            # older than every run: another worktree's run, and a folder without the mark
            for name, mark in (("other0", "D:/elsewhere/Project Ariel-title-f\n"), ("hand0", None)):
                (base / name).mkdir()
                if mark:
                    (base / name / ariel.NAV_OWNER).write_text(mark, encoding="utf-8")
                os.utime(base / name, (10, 10))
            for i in range(7):                  # after the file: writing in a folder moves its mtime
                os.utime(base / f"run{i}", (1000 + i, 1000 + i))
            (base / "loose.txt").write_text("x")
            outside = Path(d + "-out")
            outside.mkdir()
            try:
                linked = True
                try:
                    (base / "link").symlink_to(outside, target_is_directory=True)
                    os.utime(base / "link", (1, 1), follow_symlinks=False)
                except (OSError, NotImplementedError):
                    # no symlink right on this host (Windows without developer mode): a junction,
                    # which needs no right and is what private/ itself is
                    linked = (os.name == "nt" and subprocess.run(
                        ["cmd", "/c", "mklink", "/J", str(base / "link"), str(outside)],
                        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode == 0)
                links_seen.append(linked)
                gone = rotate(base, "run6")
                left = sorted(p.name for p in base.iterdir())
                want = sorted(["run2", "run3", "run4", "run5", "run6", "other0", "hand0", "loose.txt"] +
                              (["link"] if linked else []))
                return sorted(gone) == ["run0", "run1"] and left == want and outside.is_dir()
            finally:
                shutil.rmtree(outside, ignore_errors=True)
    links_seen = []
    check(rotate_ok(ariel.nav_rotate), "frame: the last 5 runs kept, the oldest deleted; files, links, another "
          "worktree's run and an unmarked folder left")
    check(links_seen == [True], "frame: the rotation's case had a link (a symlink, or a junction on Windows)")

    def any_owner(base, cur, keep=5):
        """the control: the rotation before 2026-12-18, every real folder counted whoever made it"""
        runs = sorted((x for x in base.iterdir() if x.name != cur and x.is_dir() and not x.is_symlink()
                       and not x.is_junction()), key=lambda x: (x.stat().st_mtime, x.name))
        gone = runs[:max(0, len(runs) - (keep - 1))]
        for x in gone:
            shutil.rmtree(x)
        return [x.name for x in gone]
    check(not rotate_ok(any_owner), "frame: control, a rotation that deletes another worktree's run, is seen")
    check(not rotate_ok(lambda base, cur, keep=5: ariel.nav_rotate(base, cur, keep, owner="D:/elsewhere/Project Ariel-title-f")),
          "frame: control, the rotation as another worktree, is seen")

    def follows_links(base, cur, keep=5):
        """the control: the rotation, then every link followed and its folder deleted"""
        gone = ariel.nav_rotate(base, cur, keep)
        for x in list(base.iterdir()):
            if x.is_symlink() or x.is_junction():
                shutil.rmtree(x.resolve())
                os.rmdir(x) if x.is_junction() else x.unlink()
        return gone
    check(not rotate_ok(follows_links), "frame: control, a rotation that follows a link and deletes its folder, is seen")
    # controls: a rotation that deletes nothing, or the newest, must be seen
    check(not rotate_ok(lambda base, cur, keep=5: []), "frame: control, nothing deleted, is seen")
    check(not rotate_ok(lambda base, cur, keep=5: ariel.nav_rotate(base, cur, keep=6)),
          "frame: control, 6 kept, is seen")

    def newest_first(base, cur, keep=5):
        runs = sorted((x for x in base.iterdir() if x.is_dir() and not x.is_symlink() and not x.is_junction()
                       and x.name != cur),
                      key=lambda x: -x.stat().st_mtime)
        for x in runs[:2]:
            shutil.rmtree(x)
        return [x.name for x in runs[:2]]
    check(not rotate_ok(newest_first), "frame: control, the newest deleted, is seen")
    check(ariel.nav_rotate(Path(tempfile.gettempdir()) / "ariel-no-such-nav-dir", "r") == [],
          "frame: no nav folder yet, nothing to rotate")


def test_frames():
    """`ariel frames`: the --pad-script directory's listing and each frame-<n>.txt line"""
    pairs, other = ariel.frames_listing(["frame-10.txt", "frame-2.bin", "frame-10.bin", "frame-2.txt", ""])
    check(pairs == ["frame-2", "frame-10"] and other == [], "frames: the pairs, in frame order")
    pairs, other = ariel.frames_listing(["frame-1.bin", "frame-1.txt", "frame-2.bin", "notes", "frame-3.png"])
    check(pairs == ["frame-1"] and sorted(other) == ["frame-2.bin", "frame-3.png", "notes"],
          "frames: an unpaired frame and other files named")
    # control: a listing that takes the lone .bin as a pair must be seen
    check(not (["frame-1", "frame-2"] == ariel.frames_listing(["frame-1.bin", "frame-1.txt", "frame-2.bin"])[0]),
          "frames: control, a .bin without its .txt is not a pair")
    line = "frame-3.bin 1920 1080 tiled 1920 0x8000000022000000 8847360 61234"
    f = ariel.parse_frame_txt(line, "frame-3")
    check(f["name"] == "frame-3" and f["w"] == 1920 and f["h"] == 1080 and f["layout"] == "tiled" and
          f["pitch"] == 1920 and f["pf"] == "0x8000000022000000" and f["bytes"] == 8847360 and f["ms"] == 61234,
          "frames: the .txt line's fields")
    check(ariel.parse_frame_txt("frame-1.bin 64 64 linear 64 0 16384 5", "frame-1")["pf"] == "0",
          "frames: a pixel format 0 (printed %#x) taken")
    for what, ln, name in (("another frame's line", line, "frame-4"),
                           ("a field missing", line.rsplit(" ", 1)[0], "frame-3"),
                           ("a bad layout", line.replace(" tiled ", " swizzled "), "frame-3"),
                           ("a bad pixel format", line.replace("0x8000000022000000", "8000;rm"), "frame-3"),
                           ("the channel's reply instead", "ok /tmp/ariel-ctl-1/" + line, "frame-3"),
                           ("an empty file", "", "frame-3")):
        check(fails(ariel.parse_frame_txt, ln, name), f"frames: {what} refused")
    for d, ok in (("/tmp/ariel-script-4242/", True), ("/tmp/ariel-script-4242", True),
                  ("/tmp/ariel-ctl-4242/", False), ("/tmp/ariel-script-4242/../x", False), ("/tmp/ariel-script-/", False),
                  ("/tmp/ariel-script-1;rm -rf ~", False)):
        check(bool(ariel.FRAMES_DIR_RE.fullmatch(d)) == ok, f"frames: directory {d!r} {'taken' if ok else 'refused'}")
    a, code = parse(["frames", "/tmp/ariel-script-4242/"])
    check(code is None and a.command == "frames" and a.dir == "/tmp/ariel-script-4242/" and a.scale == "480x270" and
          a.run is None, "frames: arguments and defaults")
    a, code = parse(["frames", "/tmp/ariel-script-4242", "--run", "nav12", "--scale", "960x540"])
    check(code is None and a.run == "nav12" and a.scale == "960x540", "frames: --run and --scale")


def main():
    for t in (test_frame, test_frames, test_env, test_target, test_plan_classes, test_tables, test_junit, test_args, test_arielos,
              test_update, test_update_script_sh, test_update_fonts, test_on_fake_tree, test_hot, test_status_stamps, test_hot_launcher, test_os_volume, test_log, test_off, test_progress, test_build_runner):
        t()
    if FAILED:
        print(f"[FAIL] ariel_test: {len(FAILED)} check(s) failed")
        return 1
    print("[ok] ariel_test: every check passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
